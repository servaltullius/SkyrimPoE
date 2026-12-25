"""Prepare only the three extra files for the temporary, protected choice probe."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools" / "package"), str(ROOT / "tools" / "poe2")]
import stamp
from client_version import CLIENT_VERSION

SOURCE = ROOT / "data/poe2/raw/tree-1.0-preview-pob-0.25.0/source.json"
RUNNER = ROOT / "tools/ui-preview/test-choice-ingame.js"


def make_files(source, original: bytes, runner: bytes, base_id: str) -> tuple[str, dict[str, bytes]]:
    tree = source["tree"]
    meta = tree["meta"]
    expected = {"schema": "skyrimpoe.treePreview", "schemaVersion": 2, "game": "poe2",
                "contentGeneration": 1, "gameVersion": "1.0-preview", "gameDataVersion": CLIENT_VERSION,
                "pobVersion": "0.25.0", "nodeCount": 5002}
    if not re.fullmatch(r"[0-9a-f]{16}", base_id):
        raise ValueError("Unexpected base build ID")
    if ("buildId" in meta or len(tree["nodes"]) != expected["nodeCount"] or
            any(meta.get(key) != value for key, value in expected.items())):
        raise ValueError("Unexpected choice trial tree")
    if (not runner.strip() or original.count(b'src="tree-data.js"') != 1 or original.count(b"</body>") != 1
            or b"test-choice-ingame.js" in original or b"tree-choices.js" in original):
        raise ValueError("Unexpected base panel")
    page = original.replace(b'src="tree-data.js"', b'src="tree-choices.js"').replace(
        b"</body>", b'  <script src="test-choice-ingame.js"></script>' + b"\n</body>")
    raw = json.dumps(tree, ensure_ascii=False, separators=(",", ":"), allow_nan=False).encode()
    build_id = hashlib.sha256(b"\n".join([base_id.encode(), raw, page, runner])).hexdigest()[:16]
    wrapper = (b"window.POE_TREE = " + raw + b';\nwindow.POE_TREE.meta.buildId = "' +
               build_id.encode() + b'";\n')
    return build_id, {"index-choices.html": page, "tree-choices.js": wrapper, "test-choice-ingame.js": runner}


def prepare(package: Path, tests: Path, output: Path) -> str:
    source = SOURCE.resolve(strict=True)
    package = package.resolve(strict=True)
    target = output.resolve()
    if (target.exists() or target.is_relative_to(package) or target.is_relative_to(ROOT) or
            target.is_relative_to(Path("G:/TAKEALOOK").resolve())):
        raise ValueError("Use a new staging directory outside the game, package and repository")
    manifest = package / stamp.MANIFEST
    base, entries, checked_manifest = stamp.read_manifest(manifest)
    problems = stamp.verify(package)
    if problems:
        raise ValueError("\n".join(problems))
    if (base["game"], base["contentGeneration"], base["gameVersion"]) != ("poe2", 1, "0.5"):
        raise ValueError("Only the verified gen1 0.5 package can host this probe")
    index = f"{stamp.UI_DIR}/index.html"
    original = (package / index).read_bytes()
    if hashlib.sha256(original).hexdigest() != entries[index]["sha256"]:
        raise ValueError("Base panel changed during verification")
    raw = source.read_bytes()
    runner = RUNNER.read_bytes()
    subprocess.run([tests.resolve(strict=True), "--check-choice-tree", source], check=True)
    if raw != source.read_bytes() or runner != RUNNER.read_bytes():
        raise ValueError("Choice trial inputs changed during verification")
    if stamp.verify(package) or checked_manifest != manifest.read_bytes():
        raise ValueError("Base package changed during verification")
    build_id, files = make_files(json.loads(raw), original, runner, base["buildId"])
    panel = target / stamp.UI_DIR
    target.mkdir(parents=True, exist_ok=False)
    panel.mkdir(parents=True)
    for name, data in files.items():
        with (panel / name).open("xb") as dest:
            dest.write(data)
    return build_id


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--package", type=Path, required=True)
    parser.add_argument("--tests", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    print("Temporary choice trial", prepare(args.package, args.tests, args.output))
