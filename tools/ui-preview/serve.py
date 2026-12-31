"""Serve the existing tree UI with a local pack and a simulated bridge."""

import argparse
import json
import re
import socket
from functools import lru_cache
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
UI = ROOT / "ui"
PACKS = {"poe1": "gen0/tree.json", "poe2": "gen1/tree.json"}
PREVIEW_GAME = "poe2-preview"
PREVIEW_TREE = ROOT / "data/poe2/raw/tree-1.0-preview-pob-0.25.0/source.json"
JS_TYPE = "text/javascript; charset=utf-8"

GEMS2 = {
    "sup.Multishot2", "sup.Pierce2", "sup.Aftershock2", "sup.RapidCasting2",
    "gem.StormcallerArrow", "sup.Poison1", "gem.HeraldOfPlague",
}


@lru_cache(maxsize=1)
def preview_tree_script(path):
    """Read only the 1.0 tree. Never expose the raw comparison tables or use a release pack as a fallback."""
    tree = json.loads(path.read_bytes())["tree"]
    meta = tree["meta"]
    nodes = tree["nodes"]
    # The first experimental 1.0 export had overlapping clickable hint nodes.
    # Reject it even though the schema identifier is the same.
    if (meta["schema"] != "skyrimpoe.treePreview" or meta["gameVersion"] != "1.0-preview"
            or meta["contentGeneration"] != 1 or not tree["classes"] or not tree["visualEdges"]
            or not any(node.get("choiceEffects") for node in nodes)
            or not any(node.get("requiresChoice") for node in nodes)
            or sum(node.get("choiceHintFor") == 635 for node in nodes) != 4):
        raise ValueError("Expected a current 1.0 preview")
    return ("window.POE_TREE = " + json.dumps(tree, ensure_ascii=False, separators=(",", ":")) + ";\n").encode()


def skill_gems():
    """Render level-one support, starter, bow and decision 408 gems from the plugin's pack."""
    gems = json.loads((ROOT / "data/packs/gen1/gems.json").read_bytes())["gems"]
    result = []
    for gem in gems.values():
        content_id = gem["contentId"]
        shape = gem["shape"]
        if shape not in ("S7", "S11") and content_id not in GEMS2 and content_id != "gem.Spark":
            continue
        effect = gem["effects"][0]
        level = effect["levels"]["1"]
        base_multiplier = level.get("baseMultiplier", 0)
        values = {"@attack": base_multiplier * 100, "@mana": level.get("cost", {}).get("Mana", 0)}
        values["@bowAttack"] = base_multiplier * (100 + level.get("attackSpeedMultiplier", 0))
        for stat_set in effect["statSets"]:
            entries = {}
            for key, value in stat_set.get("constantStats", []):
                entries[key] = entries.get(key, 0) + value
            for key, value in zip(stat_set["stats"], stat_set["levels"]["1"]["values"]):
                entries[key] = entries.get(key, 0) + value
            for key, value in entries.items():
                values.setdefault(key, value)

        def expand(match):
            key, _, divisor = match[1].partition("/")
            sign = -1 if key.startswith("-") else 1
            return f"{sign * values[key.removeprefix('-')] / float(divisor or 1):g}"

        values["@spirit"] = level.get("spiritReservationFlat", 0)
        help_text, effect_text = (re.sub(r"\{([^{}]+)\}", expand, gem.get(key, "")) for key in ("helpKo", "effectKo"))
        if level.get("costMultiplier", 1) > 1:
            help_text += f" 비용 ×{level['costMultiplier']:g}."
        if shape == "S11" and level.get("spiritReservationFlat", 0):
            help_text += f" 정신력 예약 +{level['spiritReservationFlat']}."
        result.append({
            "gemId": content_id, "name": gem["nameKo"], "help": help_text, "effect": effect_text,
            "kind": {"S1": "spell", "S7": "attack_bow", "S9": "herald", "S11": "support"}[shape],
            "gemFamily": gem["source"].get("gemFamily"), "decision408": content_id in GEMS2,
            "hitDamageMult": values["@bowAttack"] / 100, "magickaCost": values["@mana"],
            "costMult": level.get("costMultiplier", 1),
            "projectileDamageMult": 1 + values.get("support_multiple_damage_+%_final", 0) / 100,
            "skillSpeedMult": 1 + values.get("support_scattershot_skill_speed_+%_final", 0) / 100,
            "extraArrows": values.get("number_of_additional_projectiles", 0),
            "piercedMult": 1 + values.get("support_pierce_projectile_damage_+%_final_if_pierced_enemy", 0) / 100,
            "spirit": level.get("spiritReservationFlat", 0), "socketCount": 0 if shape == "S11" else 2,
        })
    return result


def preview_jewels():
    pack = json.loads((ROOT / "data/packs/gen1/items.json").read_bytes())
    forms = json.loads((ROOT / "esp/formid-ledger.json").read_bytes())["entries"]
    form_ids = {r["contentId"]: int(r["formId"], 16) for r in forms
                if r["category"] == "jewel" and r["status"] == "active" and r["introducedGeneration"] == 1}
    result = []
    for base in pack["bases"]:
        if base["family"] != "Jewel":
            continue
        pool = []
        for mod in pack["affixes"]:
            if mod["domain"] != "jewel" or not mod["rollable"] or len(mod["lines"]) != 1:
                continue
            weight = next((w for tag, w in zip(mod["weightKey"], mod["weightVal"]) if tag in base["tags"]), 0)
            line = mod["lines"][0]
            if not weight or not line.get("templateKo") or len(line["ranges"]) != 1:
                continue
            low, high = line["ranges"][0]
            pool.append({"type": mod["type"], "affixId": mod["id"], "group": mod["group"],
                         "templateKo": line["templateKo"], "low": low, "high": high})
        result.append({"baseId": base["id"], "name": base["nameKo"], "formId": form_ids[base["id"]],
                       "level": base["dropLevel"], "pool": pool})
    return sorted(result, key=lambda base: base["formId"])


# Chromium blocks these non-system ports even on loopback (Fetch, port blocking).
# The OS sometimes assigns one to --port 0. Keep the accepted socket bound.
_BROWSER_BLOCKED_PORTS = {
    1719, 1720, 1723, 2049, 3659, 4045, 5060, 5061, 6000, 6566,
    *range(6665, 6670), 6697, 10080,
}


def bind_preview(server_type, handler, port):
    for _ in range(16):
        server = server_type(("127.0.0.1", port), handler)
        if port or (server.server_port >= 1024 and server.server_port not in _BROWSER_BLOCKED_PORTS):
            return server
        server.server_close()
    raise OSError("No browser-compatible loopback port was assigned")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument("--preview-tree", type=Path, default=PREVIEW_TREE,
                        help="Local 1.0 source.json for ?game=poe2-preview only")
    args = parser.parse_args()

    page = (UI / "index.html").read_text(encoding="utf-8")
    html = page.replace(
        '<script src="app.js"></script>',
        '<script src="hud-preview.js"></script>\n  <script src="preview.js"></script>\n  <script src="skill-gems-preview.js"></script>\n  <script src="skills-preview.js"></script>\n'
        '  <script src="gear-preview.js"></script>\n  <script src="maps-preview.js"></script>\n  <script src="app.js"></script>',
    )
    preview_html = page.replace('<script src="app.js"></script>',
                                '<script src="hud-preview.js"></script>\n  <script src="preview.js"></script>\n'
                                '  <script src="app.js"></script>')
    assets = {
        "/skill-gems-preview.js": (JS_TYPE, ("window.POE_SKILL_GEMS = " + json.dumps(skill_gems()) + ";").encode("utf-8")),
        "/style.css": ("text/css; charset=utf-8", (UI / "style.css").read_bytes()),
        **{f"/{name}.js": (JS_TYPE, (HERE / f"{name}.js").read_bytes())
           for name in ("preview", "skills-preview", "maps-preview")},
        "/gear-preview.js": (JS_TYPE, ("window.POE_PREVIEW_JEWELS = " + json.dumps(preview_jewels()) + ";\n").encode()
                             + (HERE / "gear-preview.js").read_bytes()),
        **{f"/{name}.js": (JS_TYPE, (UI / f"{name}.js").read_bytes())
           for name in ("app", "tree", "gear", "maps", "hud", "hud-pieces", "layout", "gem-art")},
        "/hud-preview.js": (JS_TYPE, b"window.POE_HUD_LAYOUT = " + (HERE / "hud-layout.json").read_bytes() + b";\n"
                            + (HERE / "hud-preview.js").read_bytes()),
        # 결정 311: HUD 뷰 페이지는 따로 본다(/hud.html?state=fight).
        "/hud.html": ("text/html; charset=utf-8", (UI / "hud.html").read_text(encoding="utf-8").replace(
            "</body>", '  <script src="hud-preview.js"></script>\n</body>').encode("utf-8")),
        **{f"/{png.relative_to(UI).as_posix()}": ("image/png", png.read_bytes()) for png in sorted((UI / "img").rglob("*.png"))},
    }
    tree_scripts = {
        game: b"window.POE_TREE = " + (ROOT / "data" / "packs" / pack).read_bytes() + b";\n"
        for game, pack in PACKS.items()
    }

    class PreviewHandler(BaseHTTPRequestHandler):
        def do_GET(self):
            self.serve_asset(send_body=True)

        def do_HEAD(self):
            self.serve_asset(send_body=False)

        def serve_asset(self, send_body):
            url = urlsplit(self.path)
            query = parse_qs(url.query)
            game = query.get("game", ["poe2"])[0]
            status = 200
            if url.path in ("/", "/index.html", "/tree-data.js"):
                if game == PREVIEW_GAME:
                    if query.get("panel", ["tree"])[0] != "tree":
                        self.send_error(400, "poe2-preview only supports the tree panel")
                        return
                    try:
                        script = preview_tree_script(args.preview_tree)
                    except (OSError, ValueError, KeyError, TypeError, AttributeError) as exc:
                        status = 404 if isinstance(exc, FileNotFoundError) else 422
                        reason = "파일이 없습니다" if status == 404 else "파일을 읽을 수 없거나 형식이 맞지 않습니다"
                        body = (f"PoE2 1.0 트리 비교본 source.json {reason}.\n"
                                "tools/ui-preview/README.md의 1.0 트리 비교 절차로 비교본을 생성하거나 "
                                "--preview-tree 옵션으로 최신 source.json을 지정해 서버를 다시 실행하세요.\n"
                                "기본 PoE2 0.5 트리는 /?game=poe2 에서 열 수 있습니다.\n").encode()
                        content_type = "text/plain; charset=utf-8"
                elif game in PACKS:
                    script = tree_scripts[game]
                else:
                    self.send_error(400, "game must be poe1, poe2 or poe2-preview")
                    return
                if status == 200:
                    if url.path == "/tree-data.js":
                        content_type, body = JS_TYPE, script
                    else:
                        content_type = "text/html; charset=utf-8"
                        template = preview_html if game == PREVIEW_GAME else html
                        body = template.replace('src="tree-data.js"', f'src="tree-data.js?game={game}"').encode()
            elif url.path == "/favicon.ico":
                self.send_response(204)
                self.end_headers()
                return
            elif url.path in assets:
                content_type, body = assets[url.path]
            else:
                self.send_error(404)
                return
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            if send_body:
                self.wfile.write(body)

    # Edge opens parallel connections for the panel scripts on each navigation.
    # The default queue of five can reject a script before it reaches do_GET.
    class PreviewServer(ThreadingHTTPServer):
        request_queue_size = socket.SOMAXCONN

    with bind_preview(PreviewServer, PreviewHandler, args.port) as server:
        print(f"http://127.0.0.1:{server.server_port}/?game=poe2", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
