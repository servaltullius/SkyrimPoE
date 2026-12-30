"""Inspect safe-uninstall output and prepare item-name AutoTest saves."""

from __future__ import annotations

import argparse
import json
import math
import os
from pathlib import Path
import re
import struct
import sys
import tempfile

from cosave_fixture import (
    Chunk, MAX_SAVE_RECORD_BYTES, SPOE_UID, atomic_copy_file, atomic_write_bytes,
    decode_genr, find_single_spoe, fourcc, format_fourcc, parse_cosave, validate_stem,
)

ITEM, GEAR, GKEY, CORE, GENR = map(fourcc, ("ITEM", "GEAR", "GKEY", "CORE", "GENR"))
VERSIONS = {ITEM: 4, GEAR: 4, GKEY: 3, CORE: 4}
MAX_SAVE_STRING_BYTES = 256
CONTENT_ID = re.compile(r"[a-z]+\.[A-Za-z0-9_][A-Za-z0-9_.]*")


class Record:
    """Walk a record at its actual field boundaries and remember the name spans."""

    def __init__(self, payload: bytes):
        if len(payload) > MAX_SAVE_RECORD_BYTES:
            raise ValueError("Record exceeds the size limit")
        self.payload = payload
        self.offset = 0
        self.cuts: list[tuple[int, int]] = []
        self.applied_names: list[str] = []

    def take(self, size: int) -> bytes:
        end = self.offset + size
        if end > len(self.payload):
            raise ValueError(f"Truncated record at byte {self.offset}")
        value = self.payload[self.offset:end]
        self.offset = end
        return value

    def fields(self, layout: str) -> tuple:
        fmt = struct.Struct("<" + layout)
        return fmt.unpack(self.take(fmt.size))

    def count(self, limit: int) -> int:
        count, = self.fields("I")
        if count > limit:
            raise ValueError(f"Count {count} exceeds {limit}")
        return count

    def string(self, limit: int = 64) -> str:
        return self.take(self.count(limit)).decode("utf-8")

    def content_id(self, prefix: str) -> str:
        value = self.string()
        if not value.startswith(prefix + ".") or not CONTENT_ID.fullmatch(value) or value.endswith("."):
            raise ValueError(f"Invalid {prefix} content ID")
        return value

    def name(self, *, applied: bool = False) -> str:
        start = self.offset
        value = self.string(256)
        if any(ord(char) < 32 or ord(char) == 127 for char in value):
            raise ValueError("Control character in item name")
        self.cuts.append((start, self.offset))
        if applied:
            self.applied_names.append(value)
        return value

    def values(self, limit: int) -> None:
        count = self.count(limit)
        if not all(math.isfinite(value) for value, in struct.iter_unpack("<d", self.take(count * 8))):
            raise ValueError("Non-finite item value")

    def item(self, *, names: bool, jewel: bool = False) -> None:
        self.content_id("base")
        kind, rarity, level = self.fields("BBI")
        unique = self.string()
        if kind > 1 or (jewel and kind != 1) or rarity > 3 or not level or bool(unique) != (rarity == 3):
            raise ValueError("Invalid item header")
        if unique and (not CONTENT_ID.fullmatch(unique) or not unique.startswith("unique.") or unique.endswith(".")):
            raise ValueError("Invalid unique ID")
        self.values(16)
        sides = [0, 0]
        affixes = set()
        for _ in range(self.count(16)):
            affix = self.content_id("affix")
            side, = self.fields("B")
            if side > 1 or affix in affixes:
                raise ValueError("Invalid or duplicate affix")
            sides[side] += 1
            affixes.add(affix)
            self.values(32)
        cap = (0, 1, 2 if kind else 3, 16)[rarity]
        charms, = self.fields("B")
        if max(sides) > cap or charms > 3 or (kind and charms):
            raise ValueError("Invalid affix or charm count")
        if names and self.name() and rarity != 2:
            raise ValueError("Non-rare item has a rare name")

    def gem(self, depth: int = 0) -> None:
        if depth > 4:
            raise ValueError("Gem tree exceeds maximum depth")
        self.take(8)
        if not self.string(MAX_SAVE_STRING_BYTES):
            raise ValueError("Empty gem ID")
        level, _, xp, sockets = self.fields("BBQB")
        if not 1 <= level <= 20 or xp or sockets > 5:
            raise ValueError("Invalid generation-one gem")
        for _ in range(self.count(sockets)):
            self.gem(depth + 1)

    def end(self) -> None:
        if self.offset != len(self.payload):
            raise ValueError("Unexpected trailing record bytes")

    def stripped(self) -> bytes:
        parts = []
        offset = 0
        for start, end in self.cuts:
            parts.append(self.payload[offset:start])
            offset = end
        parts.append(self.payload[offset:])
        return b"".join(parts)


def read_record(chunk: Chunk, *, legacy: bool = False) -> tuple[Record, int]:
    tag = chunk.chunk_type
    names = not legacy
    record = Record(chunk.payload)
    if tag in (ITEM, GKEY):
        if tag == ITEM and record.fields("B") != (0,):
            raise ValueError("Invalid generation-one starter currency flag")
        count = record.count(8192 if tag == ITEM else 1024)
        keys = set()
        for _ in range(count):
            owner, uid, world = record.fields("IHB")
            # 주인을 찾지 못한 장비는 주인 0으로 저장되고 그런 장비끼리는 번호가 같을 수 있다(결정 569).
            lost_owner = tag == ITEM and not owner
            if not (owner or lost_owner) or not uid or world > 1 or (not lost_owner and (owner, uid) in keys):
                raise ValueError("Invalid or duplicate inventory key")
            keys.add((owner, uid))
            if tag == ITEM:
                plugin = record.string(1020)
                local, = record.fields("I")
                if not plugin or not 0 < local <= 0xFFFFFF:
                    raise ValueError("Invalid Skyrim base form")
                record.item(names=names)
            else:
                record.gem()
            if names:
                record.name(applied=True)
    elif tag == GEAR:
        for _ in range(2):
            owner, uid, base = record.fields("IHI")
            # 주인이나 기본형을 찾지 못한 칸은 그 값만 0이다(결정 569).
            if not uid and (owner or base):
                raise ValueError("Invalid virtual gear slot")
        charms, = record.fields("B")
        slots = set()
        for _ in range(charms):
            slot, = record.fields("B")
            record.content_id("charm")
            charges, = record.fields("d")
            if slot >= 3 or slot in slots or not math.isfinite(charges) or charges < 0:
                raise ValueError("Invalid charm slot")
            slots.add(slot)
        record.take(4)  # tree generation
        count = record.count(64)
        nodes = set()
        for _ in range(count):
            node, = record.fields("I")
            if not node or node in nodes:
                raise ValueError("Invalid or duplicate jewel node")
            nodes.add(node)
            record.item(names=names, jewel=True)
    else:
        record.take(16)  # exile level, XP, passive points
        record.string(MAX_SAVE_STRING_BYTES)
        if record.fields("B")[0] > 1:
            raise ValueError("Invalid starter gem flag")
        record.take(24)  # next gem ID, health and magicka deltas
        if record.fields("I") != (9,):
            raise ValueError("Expected nine skill slots")
        count = 0
        for _ in range(9):
            occupied, linked = record.fields("Bb")
            if occupied > 1 or linked != -1:
                raise ValueError("Invalid skill slot")
            if occupied:
                record.gem()
                count += 1
        if any(value >= 9 and value != 255 for value in record.take(7)):
            raise ValueError("Invalid input assignment")
    record.end()
    return record, count


def inspect(data: bytes, *, legacy: bool = False):
    cosave = parse_cosave(data)
    _, block = find_single_spoe(cosave, "AutoTest")
    decoded = {}
    for tag, version in (VERSIONS | {GENR: 1}).items():
        expected = version - int(legacy and tag in (ITEM, GEAR, GKEY))
        matches = [chunk for chunk in block.chunks if chunk.chunk_type == tag]
        if len(matches) != 1 or matches[0].version != expected:
            raise ValueError(f"Expected exactly one {format_fourcc(tag)} v{expected} record")
        chunk = matches[0]
        if tag == GENR:
            if decode_genr(chunk).content_generation != 1:
                raise ValueError("Expected a generation-one save")
        else:
            try:
                decoded[tag] = read_record(chunk, legacy=legacy)
            except ValueError as exc:
                raise ValueError(f"{format_fourcc(tag)}: {exc}") from exc
    return cosave, block, decoded


def downgrade(data: bytes) -> bytes:
    cosave, block, decoded = inspect(data)
    block.chunks = [
        Chunk(chunk.chunk_type, chunk.version - 1, decoded[chunk.chunk_type][0].stripped())
        if chunk.chunk_type in (ITEM, GEAR, GKEY) else chunk
        for chunk in block.chunks
    ]
    result = cosave.encode()
    inspect(result, legacy=True)
    return result


def verify_uninstall(data: bytes) -> None:
    _, _, decoded = inspect(data)
    for tag in (ITEM, GKEY):
        record, count = decoded[tag]
        if not count:
            raise ValueError(f"{format_fourcc(tag)} has no tracked entries")
        if any(record.applied_names):
            raise ValueError(f"{format_fourcc(tag)} still contains applied names")
    for tag in (GEAR, CORE):
        if decoded[tag][1]:
            raise ValueError(f"{format_fourcc(tag)} still contains socketed jewels or equipped gems")


def strip_spoe(data: bytes) -> bytes:
    verify_uninstall(data)
    cosave = parse_cosave(data)
    other_plugins = [plugin for plugin in cosave.plugins if plugin.uid != SPOE_UID]
    cosave.plugins = other_plugins
    result = cosave.encode()
    result_plugins = parse_cosave(result).plugins
    if any(plugin.uid == SPOE_UID for plugin in result_plugins) or result_plugins != other_plugins:
        raise ValueError("The stripped cosave did not preserve the non-SPOE plugin blocks")
    return result


def make_uninstall_fixture(saves: Path, stem: str, out_stem: str, expect: Path) -> None:
    if "p4b_save" in (stem.casefold(), out_stem.casefold()):
        raise ValueError("Strip-spoe requires non-baseline input and output slots")
    if out_stem != stem + "_nospoe":
        raise ValueError("--out-stem must be --stem followed by _nospoe")
    expectation = json.loads(expect.read_text(encoding="utf-8"))
    if not isinstance(expectation, dict) or expectation.get("mode") != "names-uninstall" or expectation.get("save") != stem:
        raise ValueError("Expectation does not identify this names-uninstall-write slot")

    src_ess = saves / (stem + ".ess")
    out_ess = saves / (out_stem + ".ess")
    out_skse = saves / (out_stem + ".skse")
    if any(path.exists() or path.is_symlink() for path in (out_ess, out_skse)):
        raise ValueError("The output .ess or .skse fixture already exists")
    if not src_ess.is_file():
        raise ValueError("The expected .ess fixture is missing")
    result = strip_spoe((saves / (stem + ".skse")).read_bytes())
    atomic_copy_file(src_ess, out_ess)
    try:
        atomic_write_bytes(out_skse, result)
    except BaseException:
        out_ess.unlink(missing_ok=True)
        raise


def replace_fixture(path: Path, original: bytes, result: bytes) -> None:
    fd, temp_name = tempfile.mkstemp(prefix=".names_cosave_", dir=path.parent)
    temp = Path(temp_name)
    try:
        with os.fdopen(fd, "wb") as stream:
            stream.write(result)
            stream.flush()
            os.fsync(stream.fileno())
        if path.read_bytes() != original:
            raise ValueError("The fixture changed during conversion")
        os.replace(temp, path)
    finally:
        temp.unlink(missing_ok=True)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("downgrade", "verify-uninstall", "verify-current", "strip-spoe"))
    parser.add_argument("--saves", type=Path, required=True)
    parser.add_argument("--stem", required=True)
    parser.add_argument("--expect", type=Path, help="Expectation JSON published by the matching AutoTest write mode")
    parser.add_argument("--out-stem", help="Destination save stem for strip-spoe")
    args = parser.parse_args(argv)
    try:
        stem = validate_stem(args.stem, "--stem")
        if args.command == "strip-spoe":
            if args.out_stem is None or args.expect is None:
                raise ValueError("Strip-spoe requires --out-stem and --expect")
            out_stem = validate_stem(args.out_stem, "--out-stem")
            make_uninstall_fixture(args.saves, stem, out_stem, args.expect)
            print(f"PASS strip-spoe: {out_stem}")
            return 0
        if args.out_stem is not None:
            raise ValueError("--out-stem is only valid for strip-spoe")
        path = args.saves / (stem + ".skse")
        if args.command == "downgrade":
            if stem.casefold() == "p4b_save" or not args.expect:
                raise ValueError("Downgrade requires a non-baseline names-legacy-write fixture and --expect")
            expectation = json.loads(args.expect.read_text(encoding="utf-8"))
            source = expectation.get("save") if isinstance(expectation, dict) else None
            if not isinstance(source, str) or expectation.get("mode") != "names-legacy" or source.casefold() != stem.casefold():
                raise ValueError("Expectation does not identify this names-legacy-write slot")
            if not (args.saves / (stem + ".ess")).is_file():
                raise ValueError("The expected .ess fixture is missing")
        data = path.read_bytes()
        if args.command == "downgrade":
            replace_fixture(path, data, downgrade(data))
        elif args.command == "verify-uninstall":
            verify_uninstall(data)
        else:
            inspect(data)
        print(f"PASS {args.command}: {stem}")
        return 0
    except (OSError, ValueError, TypeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
