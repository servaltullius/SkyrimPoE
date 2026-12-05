"""Serve the existing tree UI with a local pack and a simulated bridge."""

import argparse
import json
import re
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlsplit


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
UI = ROOT / "ui"
PACKS = {"poe1": "gen0/tree.json", "poe2": "gen1/tree.json"}
JS_TYPE = "text/javascript; charset=utf-8"

GEMS2 = {
    "sup.Multishot2", "sup.Pierce2", "sup.Aftershock2", "sup.RapidCasting2",
    "gem.StormcallerArrow", "sup.Poison1", "gem.HeraldOfPlague",
}


def skill_gems():
    """Render level-one bow and decision 408 gems from the plugin's pack."""
    gems = json.loads((ROOT / "data/packs/gen1/gems.json").read_bytes())["gems"]
    result = []
    for gem in gems.values():
        content_id = gem["contentId"]
        shape = gem["shape"]
        if shape != "S7" and content_id not in GEMS2 and content_id != "sup.DeadlyHerald":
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

        help_text = re.sub(r"\{([^{}]+)\}", expand, gem.get("helpKo", ""))
        if level.get("costMultiplier", 1) > 1:
            help_text += f" 비용 ×{level['costMultiplier']:g}."
        if shape == "S11" and level.get("spiritReservationFlat", 0):
            help_text += f" 정신력 예약 +{level['spiritReservationFlat']}."
        result.append({
            "gemId": content_id, "name": gem["nameKo"], "help": help_text,
            "kind": {"S7": "attack_bow", "S9": "herald", "S11": "support"}[shape],
            "gemFamily": gem["source"].get("gemFamily"), "decision408": content_id in GEMS2,
            "hitDamageMult": values["@bowAttack"] / 100, "magickaCost": values["@mana"],
            "costMult": level.get("costMultiplier", 1),
            "projectileDamageMult": 1 + values.get("support_multiple_damage_+%_final", 0) / 100,
            "skillSpeedMult": 1 + values.get("support_scattershot_skill_speed_+%_final", 0) / 100,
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


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8000)
    args = parser.parse_args()

    html = (UI / "index.html").read_text(encoding="utf-8").replace(
        '<script src="app.js"></script>',
        '<script src="preview.js"></script>\n  <script src="skill-gems-preview.js"></script>\n  <script src="skills-preview.js"></script>\n'
        '  <script src="gear-preview.js"></script>\n  <script src="maps-preview.js"></script>\n  <script src="app.js"></script>',
    )
    assets = {
        "/skill-gems-preview.js": (JS_TYPE, ("window.POE_SKILL_GEMS = " + json.dumps(skill_gems()) + ";").encode("utf-8")),
        "/style.css": ("text/css; charset=utf-8", (UI / "style.css").read_bytes()),
        **{f"/{name}.js": (JS_TYPE, (HERE / f"{name}.js").read_bytes())
           for name in ("preview", "skills-preview", "maps-preview")},
        "/gear-preview.js": (JS_TYPE, ("window.POE_PREVIEW_JEWELS = " + json.dumps(preview_jewels()) + ";\n").encode()
                             + (HERE / "gear-preview.js").read_bytes()),
        **{f"/{name}.js": (JS_TYPE, (UI / f"{name}.js").read_bytes())
           for name in ("app", "tree", "gear", "maps", "hud")},
        # 결정 311: HUD 뷰 페이지는 따로 본다(/hud.html, 값은 비어 있음).
        "/hud.html": ("text/html; charset=utf-8", (UI / "hud.html").read_bytes()),
        **{f"/img/{png.name}": ("image/png", png.read_bytes()) for png in sorted((UI / "img").glob("*.png"))},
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
            game = parse_qs(url.query).get("game", ["poe2"])[0]
            if url.path in ("/", "/index.html", "/tree-data.js") and game not in PACKS:
                self.send_error(400, "game must be poe1 or poe2")
                return
            if url.path in ("/", "/index.html"):
                content_type = "text/html; charset=utf-8"
                body = html.replace('src="tree-data.js"', f'src="tree-data.js?game={game}"').encode("utf-8")
            elif url.path == "/tree-data.js":
                content_type, body = JS_TYPE, tree_scripts[game]
            elif url.path == "/favicon.ico":
                self.send_response(204)
                self.end_headers()
                return
            elif url.path in assets:
                content_type, body = assets[url.path]
            else:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            if send_body:
                self.wfile.write(body)

    with ThreadingHTTPServer(("127.0.0.1", args.port), PreviewHandler) as server:
        print(f"http://127.0.0.1:{server.server_port}/?game=poe2", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
