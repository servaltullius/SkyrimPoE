"""Build a new first-install fixture from a known-good 0.5 test pair, outside the live profile."""

import argparse
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from cosave_fixture import (TAG_GENR, atomic_copy_file, atomic_write_bytes, decode_genr,
                            find_single_spoe, parse_cosave)


def first_install_cosave(data: bytes) -> bytes:
    save = parse_cosave(data)
    idx, plugin = find_single_spoe(save, "0.5 input")
    generations = [decode_genr(c) for c in plugin.chunks if c.chunk_type == TAG_GENR]
    if len(generations) != 1 or save.encode() != data:
        raise ValueError("Input must have one GENR and round-trip without changes")
    gen = generations[0]
    if (gen.game, gen.content_generation, gen.game_version) != ("poe2", 1, "0.5"):
        raise ValueError("Expected a PoE2 0.5 test save")
    del save.plugins[idx]
    if not save.plugins:
        raise ValueError("No other plugin records to exercise the SKSE load callback")
    result = save.encode()
    if parse_cosave(result) != save:
        raise ValueError("Could not preserve other plugin blocks")
    return result


def prepare(source_dir: Path, output_dir: Path, name: str) -> None:
    if not re.fullmatch(r"p3_input_[0-9]+", name):
        raise ValueError("Use a new p3_input_<digits> name")
    if source_dir.resolve() == output_dir.resolve():
        raise ValueError("Write staging files outside the source profile")
    ess = source_dir / "p4b_save.ess"
    if not ess.is_file() or ess.stat().st_size == 0:
        raise ValueError("Missing test ESS")
    data = first_install_cosave((source_dir / "p4b_save.skse").read_bytes())
    output_dir.mkdir(exist_ok=False, parents=True)
    atomic_copy_file(ess, output_dir / f"{name}.ess")
    atomic_write_bytes(output_dir / f"{name}.skse", data)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--source-dir", type=Path, required=True)
    p.add_argument("--output-dir", type=Path, required=True)
    p.add_argument("--name", required=True)
    args = p.parse_args()
    prepare(args.source_dir, args.output_dir, args.name)
