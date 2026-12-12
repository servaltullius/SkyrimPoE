"""Read a completed P3 trial cosave. Never opens a file for writing."""

import argparse
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cosave_fixture import decode_genr, find_single_spoe, fourcc, parse_cosave


def read_tree(payload: bytes):
    pos = 0

    def read(fmt):
        nonlocal pos
        fmt = "<" + fmt
        size = struct.calcsize(fmt)
        if pos + size > len(payload):
            raise ValueError("Truncated TREE")
        values = struct.unpack_from(fmt, payload, pos)
        pos += size
        return values

    def count():
        n, = read("I")
        if n > 4096:
            raise ValueError("Excessive TREE count")
        return n

    def string():
        return read(f"{count()}s")[0].decode()

    if read("IIB") != (1, 0xffffffff, 1):
        raise ValueError("Expected generation 1 with class selected")
    cls, asc = string(), string()
    allocated = list(read(f"{count()}I"))
    attrs = [read("II") for _ in range(count())]
    mastery = [read("II") for _ in range(count())]
    _, _, milestones = read("III")
    choices = [read("II") for _ in range(count())]
    if (pos != len(payload) or milestones != 15 or attrs or mastery or allocated != sorted(set(allocated))
            or cls != "cls.Duelist" or asc != "asc.MasteratArms" or allocated != [30726, 45394]
            or choices != [(30726, 49529)]):
        raise ValueError("Unexpected TREE trial state")
    return {"class": cls, "ascendancy": asc, "allocated": allocated, "choices": choices}


def check_trial(data: bytes, expected_id: str):
    _, block = find_single_spoe(parse_cosave(data), "choices")

    def chunk(tag, version):
        found = [c for c in block.chunks if c.chunk_type == fourcc(tag)]
        if len(found) != 1 or found[0].version != version:
            raise ValueError(f"Expected one {tag} v{version}")
        return found[0]

    gen = decode_genr(chunk("GENR", 1))
    if ((gen.game, gen.content_generation, gen.game_version) != ("poe2", 1, "1.0-preview")
            or gen.build_id != expected_id):
        raise ValueError("Unexpected GENR")
    tree = read_tree(chunk("TREE", 3).payload)
    if chunk("GRNT", 1).payload != struct.pack("<III", 1, 30726, 49529):
        raise ValueError("Unexpected GRNT")
    return {"buildId": gen.build_id, "gameVersion": gen.game_version, "TREE v3": tree, "GRNT v1": [(30726, 49529)]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cosave", type=Path)
    parser.add_argument("--build-id", required=True)
    args = parser.parse_args()
    print(check_trial(args.cosave.read_bytes(), args.build_id))
