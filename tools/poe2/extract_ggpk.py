"""Extract the game inputs recorded by the packs into a fresh GGPK snapshot."""

from __future__ import annotations

import argparse
from datetime import datetime, timezone
import os
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys

if __package__ in ("", None):
    sys.path.insert(0, str(Path(__file__).resolve().parent))

from diffinputs import (
    EXTRACT_MANIFEST, EXTRACT_MANIFEST_FORMAT, TABLE_SUFFIX, read_inputs, route_input, sha256, table_virtual_path,
)
from extract import json_bytes, write_atomic


DEFAULT_TOOL = Path("G:/poe/ggpk/target/release/poe_data_tools.exe")
BASELINE_GAME = Path("G:/poe/ggpk/out")
DEFAULT_CLIENT = Path("F:/Kakaogames/Path of Exile2")
TAG_PATTERN = r"poe2_production/tags/[0-9A-Za-z._-]+"
CSD_VIRTUAL_PATH = "data/statdescriptions/stat_descriptions.csd"
SCHEMA_ERROR = re.compile(r'Error applying schema for "([^"]+)"')


def without_extended_prefix(path: str) -> str:
    if path[:8].casefold() == "\\\\?\\unc\\":
        return "\\\\" + path[8:]
    if path.startswith("\\\\?\\") and path[5:7] == ":\\":
        return path[4:]
    return path


def real_path(path: Path) -> Path:
    if os.name != "nt":
        return path.resolve()
    path = Path(os.path.abspath(without_extended_prefix(str(path))))
    missing = []
    while True:
        try:
            parent = Path(without_extended_prefix(str(path.resolve(strict=True))))
        except FileNotFoundError:
            if path == path.parent:
                raise
            missing.append(path.name)
            path = path.parent
        else:
            return parent.joinpath(*reversed(missing))


def validate_output(out: Path, ggpk: Path) -> Path:
    out = real_path(out)
    protected = (BASELINE_GAME, DEFAULT_CLIENT, ggpk.parent, real_path(ggpk).parent)
    if any(out.is_relative_to(real_path(path)) for path in protected):
        raise ValueError(f"protected output path: {out}")
    for ancestor in (out, *out.parents):
        if any((ancestor / name).is_file() for name in (EXTRACT_MANIFEST, "dat-manifest.json")):
            raise ValueError(f"protected output path: {out} (snapshot: {ancestor})")
    if out.exists() and (not out.is_dir() or any(out.iterdir())):
        raise ValueError(f"output must be a new or empty directory: {out}")
    return out


def client_tag(client: Path) -> str:
    pattern = re.compile(TAG_PATTERN.encode("ascii"))
    tag = None
    with (client / "logs/LatestClient.txt").open("rb") as log:
        for line in log:
            for match in pattern.finditer(line):
                tag = match[0].decode("ascii")
    if tag is None:
        raise ValueError("no client patch tag in LatestClient.txt; supply a verified --tag")
    return tag


def requested_game_files(pack_paths: list[Path], old_raw: Path) -> dict[str, PurePosixPath]:
    _, paths = read_inputs(pack_paths, old_raw)
    requested = {}
    for logical in paths:
        route = route_input(logical)
        if route is None or route[0] != "game":
            continue
        relative = route[1]
        virtual = table_virtual_path(relative) if relative.name.endswith(TABLE_SUFFIX) else CSD_VIRTUAL_PATH
        requested[virtual] = relative
    if not requested:
        raise ValueError("the compiled packs do not name any game inputs")
    return dict(sorted(requested.items()))


def extract_ggpk(*, tool: Path, ggpk: Path, schema: Path, out: Path, pack_paths: list[Path],
                 old_raw: Path, tag: str | None = None) -> dict:
    out = validate_output(out, ggpk)
    tool, ggpk, schema = (path.resolve(strict=True) for path in (tool, ggpk, schema))
    initial = ggpk.stat()
    tag = tag if tag is not None else client_tag(ggpk.parent)
    if not re.fullmatch(TAG_PATTERN, tag):
        raise ValueError("expected --tag in the form poe2_production/tags/<version>")
    requested = requested_game_files(pack_paths, old_raw)
    manifest = {
        "format": EXTRACT_MANIFEST_FORMAT,
        "tool": {"path": str(tool), "sha256": sha256(tool)},
        "schema": {"path": str(schema), "sha256": sha256(schema)},
        "ggpk": {"path": str(ggpk), "sizeBytes": initial.st_size,
                 "modifiedUtc": datetime.fromtimestamp(initial.st_mtime, timezone.utc).isoformat()},
        "tag": tag,
        "files": {},
        "missingFiles": [],
        "datFiles": {},
        "schemaErrors": {},
    }
    # The CLI takes the major game version with --ggpk. The manifest records the exact local tag.
    command = [str(tool), "--patch", "2", "--ggpk", str(ggpk)]
    out.mkdir(parents=True, exist_ok=True)
    reservation = out / ".extracting"
    with reservation.open("xb"):
        pass
    try:
        if any(path != reservation for path in out.iterdir()):
            raise ValueError(f"output must be a new or empty directory: {out}")
        # Match the index without case. GGPK lookups and dump-tables use lowercase paths.
        listing = subprocess.run([*command, "list", "**"], cwd=out, check=True,
                                 stdout=subprocess.PIPE, encoding="utf-8")
        wanted = {virtual.casefold(): virtual for virtual in requested}
        present = {}
        for actual in listing.stdout.splitlines():
            if (virtual := wanted.get(actual.casefold())) is None:
                continue
            if virtual in present and present[virtual] != actual:
                raise ValueError(f"ambiguous GGPK path: {present[virtual]} / {actual}")
            present[virtual] = actual
        tables = [path.lower() for path in requested if path in present and path.endswith(".datc64")]
        if tables:
            dumped = subprocess.run([*command, "dump-tables", "--mode", "json", "--schema", str(schema),
                                     str(out / "tables"), *tables], cwd=out, check=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8",
                                    env={**os.environ, "RUST_LOG": "poe_data_tools=info"})
            failures = []
            for line in dumped.stdout.splitlines():
                if "Failed to extract file " in line:
                    failures.append(line)
                if match := SCHEMA_ERROR.search(line):
                    table = match[1].casefold()
                    manifest["schemaErrors"].setdefault(table, []).append(line)
            if failures:
                raise ValueError("\n".join(failures))
        for virtual, relative in requested.items():
            if virtual not in present:
                manifest["missingFiles"].append(relative.as_posix())
                continue
            request = virtual.lower()
            file = out / relative
            if relative.name.endswith(TABLE_SUFFIX):
                dumped_file = out / "tables" / f"{request}.json"
                if dumped_file != file and dumped_file.is_file():
                    file.parent.mkdir(parents=True, exist_ok=True)
                    dumped_file.replace(file)
                raw = out / "dat" / virtual
                raw.parent.mkdir(parents=True, exist_ok=True)
                with raw.open("xb") as stream:
                    subprocess.run([*command, "cat", request], cwd=out, check=True, stdout=stream)
                if not raw.stat().st_size:
                    raise ValueError(f"GGPK table has no original bytes: {request}")
                manifest["datFiles"][virtual] = sha256(raw)
            else:
                with file.open("xb") as stream:
                    subprocess.run([*command, "cat", request], cwd=out, check=True, stdout=stream)
            if not file.is_file() or not file.stat().st_size:
                raise ValueError(f"GGPK input was listed but could not be extracted: {virtual}")
            manifest["files"][relative.as_posix()] = sha256(file)
        final = ggpk.stat()
        if (initial.st_size, initial.st_mtime_ns) != (final.st_size, final.st_mtime_ns):
            raise ValueError("Content.ggpk changed during extraction")
        write_atomic(out / EXTRACT_MANIFEST, json_bytes(manifest, indent=2))
    finally:
        reservation.unlink()
    return manifest


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tool", type=Path, default=DEFAULT_TOOL)
    parser.add_argument("--ggpk", type=Path, default=DEFAULT_CLIENT / "Content.ggpk")
    parser.add_argument("--schema", type=Path, required=True)
    parser.add_argument("--tag", help="Verified client tag. Defaults to the last tag in logs/LatestClient.txt.")
    parser.add_argument("--old-raw", type=Path, required=True)
    parser.add_argument("--packs", type=Path, action="append", required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args(argv)
    try:
        manifest = extract_ggpk(tool=args.tool, ggpk=args.ggpk, schema=args.schema, out=args.out,
                                pack_paths=args.packs, old_raw=args.old_raw, tag=args.tag)
    except (OSError, ValueError, KeyError, TypeError, subprocess.CalledProcessError) as error:
        parser.exit(1, f"extract_ggpk: {error}\n")
    print(f"{manifest['tag']}: extracted={len(manifest['files'])} dat={len(manifest['datFiles'])} "
          f"missing={len(manifest['missingFiles'])} schemaErrors={len(manifest['schemaErrors'])}")
    for path in manifest["missingFiles"]:
        print(f"missing: {path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
