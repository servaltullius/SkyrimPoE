"""Synthetic definition files for art_reference.py. No client file or quote from one is used here."""
from __future__ import annotations

import json
import re
import struct

import pytest

import art_reference as art


@pytest.fixture
def client(tmp_path):
    def build(**files):
        for name, content in files.items():
            path = tmp_path / name.replace("__", "/").replace("_dot_", ".")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content if isinstance(content, bytes) else content.encode("utf-16-le"))
        return art.Client(tmp_path)
    return build


OLD_BLOCK = """2
{
\tring
\tcolour 80ff0000 0000ff00
\tparticle_duration 0.5
\tparticle_duration_variance 0.1
\temitter_duration 2
\tparticles_per_second 1 4
\tis_infinite 0
\tscale_V2 2 0 1 Linear 1 3 Linear
\t"Metadata/made_up.mat"
}
"""
NEW_JSON = json.dumps({"gpu_emitters": [{
    "update_material": "", "interval": {"min_start": 0.1, "max_start": 0.1}, "particle_duration_min": 0.25,
    "particle_duration_max": 0.75, "particles_count": 12, "is_continuous": False}]})


@pytest.mark.parametrize("data", [
    b"\xff\xfe" + "값 a".encode("utf-16-le"), "a 값".encode("utf-16-le"), "a 값".encode(), b"\xef\xbb\xbf" + "a 값".encode()])
def test_text_decodes_in_every_client_encoding(data):
    assert "값" in art.decode(data) and "a" in art.decode(data)


def test_older_block_reads_versioned_fields_hex_colour_and_count(client):
    layer, = art.particles(client(old_dot_pet=OLD_BLOCK), "old.pet")
    assert layer["layer"] == "made_up"
    assert layer["life"] == [0.4, 0.6]
    assert layer["count"] == 2  # one a second for two seconds
    assert layer["look"]["scale"] == "0:1 1:3"
    assert layer["look"]["colour.R"] == "0:1 1:0"
    assert layer["look"]["colour.A"] == "0:0.502 1:0"


def test_newer_json_and_mixed_files_keep_every_layer(client):
    files = client(new_dot_pet=NEW_JSON, both_dot_pet=OLD_BLOCK + NEW_JSON)
    new, = art.particles(files, "new.pet")
    assert (new["delay"], new["life"], new["count"]) == ([0.1, 0.1], [0.25, 0.75], 12)
    assert [layer["count"] for layer in art.particles(files, "both.pet")] == [2, 12]


@pytest.mark.parametrize(("tokens", "channel", "expected"), [
    (["2", "2", "0", "1", "5", '"Linear"', "1", "2", "6", '"Linear"'], 1, [(0, 5), (1, 6)]),
    (["2", "0", "1", "Linear", "0.5", "4", "Linear"], 0, [(0, 1), (0.5, 4)]),
    (["1", "2", "3"], 0, [(0, 1), (0.5, 2), (1, 3)]),
    ([], 0, None)])
def test_older_curve_shapes(tokens, channel, expected):
    assert art.old_curve(tokens, channel) == expected


def animated(events):
    return "SoundEvents\n{\n\tanimations = '" + json.dumps([{"name": "hit", "events": events}, {"name": "idle"}]) + "'\n}\n"


def test_animated_object_is_followed_once_and_missing_files_are_named(client):
    files = client(
        root_dot_ao=animated([{"type": "x", "time": 0.25, "filename": "Metadata/child.ao"}]) + 'x = "Metadata/gone.pet"\n',
        metadata__child_dot_ao=animated([{"time": 0, "filename": "Audio/made up"}]) + 'x = "Metadata/child.ao"\n')
    entries = art.describe(files, "root.ao")
    assert [entry["file"] for entry in entries] == ["root.ao", "Metadata/child.ao", "Metadata/gone.pet"]
    assert entries[0]["events"] == [
        {"animation": "hit", "time": 0.25, "kind": "SoundEvents", "filename": "Metadata/child.ao"}]
    assert files.missing == ["Metadata/gone.pet"]


def fsb(names, rate_code=8, frames=44100, extra_rate=None):
    more = extra_rate is not None
    header = b"".join(struct.pack("<Q", frames << 34 | 1 << 5 | rate_code << 1 | more)
                      + (struct.pack("<II", 2 << 25 | 4 << 1, extra_rate) if more else b"") for _ in names)
    table, text = b"", b""
    for name in names:
        table += struct.pack("<I", 4 * len(names) + len(text))
        text += name.encode() + b"\0"
    return (b"FSB5" + struct.pack("<6I", 1, len(names), len(header), len(table + text), 8, 0) + bytes(32)
            + header + table + text + bytes(8))


def test_bank_header_gives_names_and_lengths_of_every_block():
    samples = art.bank_samples(b"RIFFxxxx" + fsb(["Hit_01", "Hit_02"]) + fsb(["Slow"], extra_rate=22050))
    assert [(s["name"], s["seconds"], s["channels"]) for s in samples] == [
        ("Hit_01", 1.0, 2), ("Hit_02", 1.0, 2), ("Slow", 2.0, 2)]


def test_notes_cannot_be_written_inside_the_repository(tmp_path, capsys):
    with pytest.raises(SystemExit):
        art.main(["gem.IceNova", "--raw", str(tmp_path), "--out", str(art.ROOT / "docs" / "notes")])
    assert "outside this repository" in capsys.readouterr().err
    assert not (art.ROOT / "docs" / "notes").exists()


def test_run_reports_missing_files_and_writes_notes(tmp_path, capsys):
    raw, out = tmp_path / "raw", tmp_path / "out"
    raw.mkdir()
    assert art.main(["gem.IceNova", "--raw", str(raw), "--audio", str(raw), "--out", str(out)]) == 1
    assert "gem.IceNova: missing" in capsys.readouterr().err
    assert (out / "gem.IceNova.txt").is_file()


def test_seed_list_covers_every_active_gem_and_holds_only_paths():
    seeds = json.loads(art.SEEDS.read_text(encoding="utf-8"))
    pack = json.loads((art.ROOT / "data/packs/gen1/gems.json").read_text(encoding="utf-8"))["gems"]
    active = {key for key, gem in pack.items() if gem.get("gemType") != "Support"}
    assert active <= set(seeds["skills"])
    for key, seed in seeds["skills"].items():
        assert set(seed) == {"parts", "timelines", "banks"}, key
        paths = [path for part in seed["parts"].values() for path in part]
        assert paths and all(path.lower().endswith(art.FOLLOWED) for path in paths), key
        assert len(paths) == len({path.lower() for path in paths}), key
        assert all(re.fullmatch(r"\w+", bank) for bank in seed["banks"]), key
