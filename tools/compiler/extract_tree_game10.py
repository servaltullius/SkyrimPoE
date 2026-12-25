"""Extract the optional local tree dataset of the pinned client. Never write to the base snapshot.

Run once with python tools/compiler/extract_tree_game10.py, then run the preview.
Use --progression-only to extend a verified tree snapshot in place.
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
import sys
from tempfile import TemporaryDirectory

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "poe2"))

from client_version import CLIENT_GAME, CLIENT_TAG, CLIENT_VERSION


DEFAULT_GAME = CLIENT_GAME
DEFAULT_EXTRA = DEFAULT_GAME.with_name(f"{DEFAULT_GAME.name}-tree")
DEFAULT_CLIENT = Path("F:/Kakaogames/Path of Exile2/Content.ggpk")
DEFAULT_TOOL = Path("G:/poe-build/ggpk/target/release/poe_data_tools.exe")
DEFAULT_SCHEMA = Path("G:/poe/ggpk/dl/schema-poe2-1.0.min.json")
TOOL_SHA = "5616bd42f1495a72e67d62c6e82f26bbbef9042d826da403dfcd6e15d5cb6d33"
SCHEMA_SHA = "80aa7225c0a2d38b08867b482b159f5a787aa55d73005282fba0d1ba9b3f75d1"
# Verified against the independent 1.0.1 table audit. Unlisted tables must
# come from the base extract-manifest.json, including both language variants.
TABLES = {
    "skillgems": "0f4ce8c9da0b06d5028663707a34258ca7cdda6613792ab0302b0c853bd7ad06",
    "gemeffects": "b987e520fe8d9e7aef8ac9fda89b9b607a101ceb52f8a441423358ef56f1748f",
    "grantedeffects": "31965171064a78a858ba6af8aa7485d8618399a5dc8e8b4b7d258a5f89d1abde",
    "grantedeffectsperlevel": "485da08dfd028899fa4ced3eb7029fa8c5eda64caaae2a82091b4d812af6cc8a",
    "grantedeffectstatsets": "d2bc7d745f445e975ed3f58787cb46719c007083413d4831aeb2dd8e64777647",
    "grantedeffectstatsetsperlevel": "5de8f4a8bda69bfedd922e6defeb0d16e761c28192f60f0533bba6573f058c2f",
    "passivekeystonelist": "d372104cca7669055ed026209aa66b23b3dad9c7b1e2db9f3405c4f916f3fe3b",
    "korean/passivekeystonelist": "3d7999219115ef6f4a63fb4fe42a9d71d68e2dae735656eebeb862df6e63e3c4",
    "passiveskillvariants": "5ceaf6dcdc402608bf2b4e76b77c8b101d088b1129c819c713512ba7b6c9297c",
    "passiveskillvarianttypes": "8e543f58d7cbdf6c0a0171609209b346c44ffda32648804d22db8268cd50f64a",
}
# Files read as they are, by their folder in the client.
RAW = {
    "passiveskillgraph.psg": "metadata",
    "passive_skill_stat_descriptions.csd": "data/statdescriptions",
    "passive_skill_variant_stat_descriptions.csd": "data/statdescriptions",
}
RAW_FILES = {
    "passiveskillgraph.psg": "7a3e60d189c1a56f545c07f85758fdfcace5929b73530898b942cc7053dbf152",
    "passive_skill_stat_descriptions.csd": "ec2edc59f28e8e41a6c20ee57b3177ea1dbaa6e11b7a4283a5fb66ce7695e585",
    "passive_skill_variant_stat_descriptions.csd": "8daa0a415ad9e75ac52ab26fc4cb9252d7955eb7dbdd6d353bd1ff79a032d5ec",
}
FILES = {**{f"tables/data/balance/{key}.datc64.json": value for key, value in TABLES.items()}, **RAW_FILES}
# Keep the original snapshot and its manifest byte-for-byte reproducible.
PROGRESSION = {
    "itemexperiencetypes": "d88dc8ae05df14d82fe2ed696dc2fd8c63d850e4ccd7026c240422b67382f53f",
    "itemexperienceperlevel": "eb575305b46f8c3872f18aef41cff15f042e9f16152c55ba9c7de46e214c78f6",
    "grantedskillsocketnumbers": "f1191d72d52a681d6a367c2611ef37f550cdc36e20ed8f1e15275764f828ccd6",
    "costtypes": "52a9e39ed418f402bcb3d2ff75d1d60ab562b6bd111d31adfef22d1c4b2e572d",
    "grantedeffectqualitystats": "967cff08a454e0f2497bfdef2402efcbcd493ae361dcea776c5813a59bbdc2dd",
}
PROGRESSION_FILES = {f"tables/data/balance/{key}.datc64.json": value for key, value in PROGRESSION.items()}
ALL_FILES = {**FILES, **{"progression/" + key: value for key, value in PROGRESSION_FILES.items()}}
MANIFEST = "tree-inputs.json"


def digest(path: Path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def fingerprint(base, files=FILES):
    if (base["tag"] != CLIENT_TAG or base["tool"]["sha256"] != TOOL_SHA or
            base["schema"]["sha256"] != SCHEMA_SHA or base["missingFiles"] or base.get("schemaErrors")):
        raise ValueError("Expected complete pinned PoE2 base tables")
    return {"version": 1, "tag": CLIENT_TAG, "tool": TOOL_SHA, "schema": SCHEMA_SHA, "files": files,
            "ggpk": {key: base["ggpk"][key] for key in ("sizeBytes", "modifiedUtc")}}


def verify_dataset(path: Path, base: dict, files: dict) -> None:
    if not (path / MANIFEST).is_file():
        flag = " --progression-only" if files is PROGRESSION_FILES else ""
        raise ValueError(f"Missing tree dataset at {path}. Run tools/compiler/extract_tree_game10.py{flag} first")
    if json.loads((path / MANIFEST).read_bytes()) != fingerprint(base, files):
        raise ValueError(f"Inconsistent tree dataset manifest at {path}")
    for name, expected in files.items():
        if digest(path / name) != expected:
            raise ValueError(f"Tree input SHA-256 mismatch: {name}")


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
                raise ValueError("Failed to decode one or more client tables")
            if files is FILES:
                for name, source in RAW.items():
                    raw = subprocess.run([*cli, "cat", f"{source}/{name}"], **run).stdout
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
    mode.add_argument("--progression-only", action="store_true", help="Append only the skill progression and gem quality tables")
    args = parser.parse_args()
    try:
        if args.check:
            verify_extra(args.out, json.loads((args.game / "extract-manifest.json").read_bytes()))
        else:
            extract_extra(args.game, args.out, args.ggpk, args.tool, args.schema, progression_only=args.progression_only)
        print(f"Verified {len(ALL_FILES)} pinned {CLIENT_VERSION} inputs in {args.out}")
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"Tree dataset failed: {error}\n")


if __name__ == "__main__":
    main()
