import struct

import pytest

import cosave_fixture as cf
from prepare_choice_input import first_install_cosave, prepare
from check_choice_trial import check_trial, read_tree


ID = "0123456789abcdef"
GRANT = struct.pack("<III", 1, 30726, 49529)
TREE = (struct.pack("<IIB", 1, 0xffffffff, 1) + cf._write_str("cls.Duelist") +
        cf._write_str("asc.MasteratArms") + struct.pack("<8I", 2, 30726, 45394, 0, 0, 0, 0, 15) + GRANT)


def fake(extra=False, build=ID, version="1.0-preview", grant=GRANT):
    chunks = [cf.Chunk(cf.fourcc("TREE"), 3, TREE),
              cf.Chunk(cf.fourcc("GRNT"), 1, grant),
              cf.Chunk(cf.TAG_GENR, 1, cf.encode_genr(cf.GenrRecord("poe2", 1, version, build, "0.1.0")))]
    if extra:
        chunks.append(chunks[1])
    return cf.CosaveFile(1, 0, 0, [cf.PluginBlock(cf.SPOE_UID, len(chunks), b"", chunks)]).encode()


def test_choice_inspector_checks_route_and_active_source():
    assert check_trial(fake(), ID)["TREE v3"]["choices"] == [(30726, 49529)]
    for data in (fake(extra=True), fake(version="0.5"), fake(build=ID[::-1]), fake(grant=GRANT[:-1])):
        with pytest.raises(ValueError):
            check_trial(data, ID)
    for n in range(len(TREE)):
        with pytest.raises(ValueError):
            read_tree(TREE[:n])
    for body in (TREE + b"x", TREE[:-1] + b"x", TREE.replace(b"Duelist", b"Warrior")):
        with pytest.raises(ValueError):
            read_tree(body)


def test_first_install_input_preserves_other_plugin_bytes_and_leaves_source_untouched(tmp_path):
    old = cf.parse_cosave(fake(version="0.5"))
    peers = [cf.PluginBlock(cf.fourcc(code), 1, bytes([index]) * 20)
             for index, code in enumerate(["ABCD", "DCBA"])]
    old.plugins = [peers[0], old.plugins[0], peers[1]]
    before = old.encode()
    expected = cf.CosaveFile(1, 0, 0, peers).encode()
    assert first_install_cosave(before) == expected
    (tmp_path / "p4b_save.ess").write_bytes(b"original")
    (tmp_path / "p4b_save.skse").write_bytes(before)
    output = tmp_path / "stage"
    for name in ("..", "p3_input_", "p3_input_test", "p4b_save", "p3_input_00.ess"):
        with pytest.raises(ValueError):
            prepare(tmp_path, output, name)
    with pytest.raises(ValueError):
        prepare(tmp_path, tmp_path, "p3_input_01")
    prepare(tmp_path, output, "p3_input_01")
    assert (output / "p3_input_01.ess").read_bytes() == b"original"
    assert (output / "p3_input_01.skse").read_bytes() == expected
    with pytest.raises(FileExistsError):
        prepare(tmp_path, output, "p3_input_01")
    assert (tmp_path / "p4b_save.skse").read_bytes() == before
    for bad in (fake(), expected, before[:-1], fake(version="0.5")):
        with pytest.raises(ValueError):
            first_install_cosave(bad)
