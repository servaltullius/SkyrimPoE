"""Extract the optional local 1.0 tree dataset. Never write to the base snapshot.

Run once with python tools/compiler/extract_tree_game10.py, then run the preview.
Use --progression-only to extend a verified 12-file tree snapshot in place.
The game paths, CLI and schema are explicit inputs. Only the pinned versions
are accepted. The preview itself never launches the extractor.
"""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory


DEFAULT_GAME = Path("G:/poe/ggpk/out-1.0")
DEFAULT_EXTRA = DEFAULT_GAME.with_name("out-1.0-tree")
DEFAULT_CLIENT = Path("F:/Kakaogames/Path of Exile2/Content.ggpk")
DEFAULT_TOOL = Path("G:/poe/ggpk/target/release/poe_data_tools.exe")
DEFAULT_SCHEMA = Path("G:/poe/ggpk/dl/schema-poe2-1.0.min.json")
TAG = "poe2_production/tags/1.0.0"
TOOL_SHA = "a14ba67cbc89b9538686119816f9ed0eb8558c309c18669951e13e75b8c6e7fb"
SCHEMA_SHA = "80aa7225c0a2d38b08867b482b159f5a787aa55d73005282fba0d1ba9b3f75d1"
# Verified against the independent 1.0.0 table audit. Unlisted tables must
# come from the base extract-manifest.json, including both language variants.
TABLES = {
    "skillgems": "8a89d75ac0e4bfed1896a69ae5b1e2d91b301b5607ef02e9f4d13dc0aa34e2f9",
    "gemeffects": "c4941e35f5f1b135b9fbe8210a26b3911ad75f1e5e00740bff2c64393b5bd4d0",
    "grantedeffects": "ad734a062ae8d388aa8e3ead3d8f3ad8d9432cd85edaffda056e8c4217dba2a0",
    "grantedeffectsperlevel": "63f594ad5faac8671cea88b214ce228afac6bf108b1e1c11e177048aa6493c3f",
    "grantedeffectstatsets": "f6d40a3434af8ad9d7f449ea9d2df8b4cd71345ea937524c64e6be1d9d2926a9",
    "grantedeffectstatsetsperlevel": "8427199fe39b7ae7d4f5d616fff17fd3e5120c1aba4df7a12e14a745f0bc622d",
    "passivekeystonelist": "d372104cca7669055ed026209aa66b23b3dad9c7b1e2db9f3405c4f916f3fe3b",
    "korean/passivekeystonelist": "3d7999219115ef6f4a63fb4fe42a9d71d68e2dae735656eebeb862df6e63e3c4",
    "passiveskillvariants": "5d4877178648ca518b4b86bc3fa390536245b331a4a87ffea2cbbd247fc3e897",
    "passiveskillvarianttypes": "891c588c799ba19c0826d2d7252a07c9498231b5d94c1b44676fd3befb9015da",
}
CSD = {
    "passive_skill_stat_descriptions.csd": "df74f9d720d71c2efa5def38f8467c442710fdd481096647dd6aacbd9025b291",
    "passive_skill_variant_stat_descriptions.csd": "8daa0a415ad9e75ac52ab26fc4cb9252d7955eb7dbdd6d353bd1ff79a032d5ec",
}
FILES = {**{f"tables/data/balance/{key}.datc64.json": value for key, value in TABLES.items()}, **CSD}
# Keep the original snapshot and its manifest byte-for-byte reproducible.
PROGRESSION = {
    "itemexperiencetypes": "d88dc8ae05df14d82fe2ed696dc2fd8c63d850e4ccd7026c240422b67382f53f",
    "itemexperienceperlevel": "eb575305b46f8c3872f18aef41cff15f042e9f16152c55ba9c7de46e214c78f6",
    "grantedskillsocketnumbers": "f1191d72d52a681d6a367c2611ef37f550cdc36e20ed8f1e15275764f828ccd6",
    "costtypes": "52a9e39ed418f402bcb3d2ff75d1d60ab562b6bd111d31adfef22d1c4b2e572d",
}
PROGRESSION_FILES = {f"tables/data/balance/{key}.datc64.json": value for key, value in PROGRESSION.items()}
ALL_FILES = {**FILES, **{"progression/" + key: value for key, value in PROGRESSION_FILES.items()}}
MANIFEST = "tree-inputs.json"


def digest(path: Path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def fingerprint(base, files=FILES):
    if (base["tag"] != TAG or base["tool"]["sha256"] != TOOL_SHA or
            base["schema"]["sha256"] != SCHEMA_SHA or base["missingFiles"] or base.get("schemaErrors")):
        raise ValueError("Expected complete pinned PoE2 1.0.0 base tables")
    return {"version": 1, "tag": TAG, "tool": TOOL_SHA, "schema": SCHEMA_SHA, "files": files,
            "ggpk": {key: base["ggpk"][key] for key in ("sizeBytes", "modifiedUtc")}}


def verify_dataset(path: Path, base: dict, files: dict) -> None:
    if not (path / MANIFEST).is_file():
        flag = " --progression-only" if files is PROGRESSION_FILES else ""
        raise ValueError(f"Missing tree dataset at {path}. Run tools/compiler/extract_tree_game10.py{flag} first")
    if json.loads((path / MANIFEST).read_bytes()) != fingerprint(base, files):
        raise ValueError(f"Inconsistent tree dataset manifest at {path}")
    for name, expected in files.items():
        if digest(path / name) != expected:
            raise ValueError(f"1.0.0 tree input SHA-256 mismatch: {name}")


def verify_extra(path: Path, base: dict) -> None:
    verify_dataset(path, base, FILES)
    verify_dataset(path / "progression", base, PROGRESSION_FILES)


def extract_extra(game: Path, out: Path, client: Path, tool: Path, schema: Path, *, progression_only=False):
    base = json.loads((game / "extract-manifest.json").read_bytes())
    manifest = fingerprint(base)
    if digest(tool) != TOOL_SHA or digest(schema) != SCHEMA_SHA:
        raise ValueError("Expected pinned extractor and schema")
    dest = out / "progression" if progression_only else out
    if dest.exists() or dest.is_symlink() or out.is_symlink() or any(out.resolve().is_relative_to(p.resolve()) for p in (
            game, game.parent / "out", game.parent / "out-0.5.5h", game.parent / "dat-0.5.5h",
            client.parent, Path(__file__).resolve().parents[2])):
        raise ValueError("Select a new directory outside game, snapshot and repository roots")
    if progression_only:
        verify_dataset(out, base, FILES)

    def check_client():
        info = client.stat()
        if manifest["ggpk"] != {"sizeBytes": info.st_size,
                               "modifiedUtc": datetime.fromtimestamp(info.st_mtime, timezone.utc).isoformat()}:
            raise ValueError("Client archive differs from the pinned base snapshot")

    check_client()
    with TemporaryDirectory(dir=out.parent, prefix="tree-game10-") as temp:
        stage = Path(temp) / "dataset"
        stage.mkdir()
        cli = [tool.resolve(), "--patch", "2", "--ggpk", client.resolve()]
        run = dict(cwd=temp, capture_output=True, check=True, env={**os.environ, "RUST_LOG": "poe_data_tools=info"})
        groups = [(stage, PROGRESSION, PROGRESSION_FILES)] if progression_only else [
            (stage, TABLES, FILES), (stage / "progression", PROGRESSION, PROGRESSION_FILES)]
        for folder, tables, files in groups:
            folder.mkdir(exist_ok=True)
            result = subprocess.run([*cli, "dump-tables", "--mode", "json", "--schema", schema.resolve(),
                                     folder.resolve() / "tables", *(f"data/balance/{k}.datc64" for k in tables)], **run)
            if re.search(rb"Error applying schema|Failed to extract file|\bERROR\b", result.stderr + result.stdout):
                raise ValueError("Failed to decode one or more 1.0.0 tables")
            if files is FILES:
                for name in CSD:
                    raw = subprocess.run([*cli, "cat", f"data/statdescriptions/{name}"], **run).stdout
                    (folder / name).write_bytes(raw)
            (folder / MANIFEST).write_text(json.dumps(fingerprint(base, files), indent=2) + "\n", encoding="utf-8")
        check_client()
        current = json.loads((game / "extract-manifest.json").read_bytes())
        if progression_only:
            verify_dataset(out, current, FILES)
            verify_dataset(stage, current, PROGRESSION_FILES)
        else:
            verify_extra(stage, current)
        stage.rename(dest)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=DEFAULT_GAME)
    parser.add_argument("--out", type=Path, default=DEFAULT_EXTRA)
    parser.add_argument("--ggpk", type=Path, default=DEFAULT_CLIENT)
    parser.add_argument("--tool", type=Path, default=DEFAULT_TOOL)
    parser.add_argument("--schema", type=Path, default=DEFAULT_SCHEMA)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true")
    mode.add_argument("--progression-only", action="store_true", help="Append only the four skill progression tables")
    args = parser.parse_args()
    try:
        if args.check:
            verify_extra(args.out, json.loads((args.game / "extract-manifest.json").read_bytes()))
        else:
            extract_extra(args.game, args.out, args.ggpk, args.tool, args.schema, progression_only=args.progression_only)
        print(f"Verified {len(ALL_FILES)} pinned 1.0.0 inputs in {args.out}")
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Tree dataset failed: {error}\n")


if __name__ == "__main__":
    main()
