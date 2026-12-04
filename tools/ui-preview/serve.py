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

def bow_gems():
    """Render the three preview gems at level one from the same pack as the plugin."""
    gems = json.loads((ROOT / "data/packs/gen1/gems.json").read_bytes())["gems"]
    result = []
    for gem in gems.values():
        if gem["shape"] != "S7":
            continue
        effect = gem["effects"][0]
        level = effect["levels"]["1"]
        values = {"@attack": level["baseMultiplier"] * 100, "@mana": level["cost"]["Mana"]}
        values["@bowAttack"] = level["baseMultiplier"] * (100 + level.get("attackSpeedMultiplier", 0))
        for stat_set in effect["statSets"]:
            entries = dict(stat_set.get("constantStats", []))
            for key, value in zip(stat_set["stats"], stat_set["levels"]["1"]["values"]):
                entries[key] = entries.get(key, 0) + value
            for key, value in entries.items():
                values.setdefault(key, value)

        def expand(match):
            key, _, divisor = match[1].partition("/")
            return f"{values[key] / float(divisor or 1):g}"

        result.append({"gemId": gem["contentId"], "name": gem["nameKo"], "kind": "attack_bow",
                       "help": re.sub(r"\{([^{}]+)\}", expand, gem.get("helpKo", "")),
                       "hitDamageMult": values["@bowAttack"] / 100, "magickaCost": values["@mana"], "socketCount": 2})
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8000)
    args = parser.parse_args()

    html = (UI / "index.html").read_text(encoding="utf-8").replace(
        '<script src="app.js"></script>',
        '<script src="preview.js"></script>\n  <script src="bow-preview.js"></script>\n  <script src="skills-preview.js"></script>\n'
        '  <script src="gear-preview.js"></script>\n  <script src="maps-preview.js"></script>\n  <script src="app.js"></script>',
    )
    assets = {
        "/bow-preview.js": (JS_TYPE, ("window.POE_BOW_GEMS = " + json.dumps(bow_gems()) + ";").encode("utf-8")),
        "/style.css": ("text/css; charset=utf-8", (UI / "style.css").read_bytes()),
        **{f"/{name}.js": (JS_TYPE, (HERE / f"{name}.js").read_bytes())
           for name in ("preview", "skills-preview", "gear-preview", "maps-preview")},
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
