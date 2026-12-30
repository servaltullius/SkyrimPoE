import json
import struct

import pytest

import names_cosave as names
from cosave_fixture import Chunk, CosaveFile, GenrRecord, PluginBlock, SPOE_UID, encode_genr, fourcc, parse_cosave


def string(value):
    raw = value.encode("utf-8")
    return struct.pack("<I", len(raw)) + raw


def item(kind, rarity):
    return (
        string("base.Test") + struct.pack("<BBI", kind, rarity, 20) + string("")
        + struct.pack("<Id", 1, 5.0)
        + struct.pack("<I", 1) + string("affix.Test") + bytes([0])
        + struct.pack("<IdB", 1, 12.5, 0)
    )


def bag_item(uid, kind, rarity, owner=20):
    return struct.pack("<IHB", owner, uid, 0) + string("Skyrim.esm") + struct.pack("<I", 0x13986) + item(kind, rarity)


def gem(instance, key, children=()):
    return (
        struct.pack("<Q", instance) + string(key)
        + struct.pack("<BBQBI", 2, 0, 0, len(children), len(children)) + b"".join(children)
    )


def records(*, applied="", socket=False, equipped=False):
    gear_head = bytes(21) + struct.pack("<II", 1, int(socket))
    jewel = struct.pack("<I", 12345) + item(1, 2)
    core = bytes(16) + string("") + bytes(25) + struct.pack("<I", 9)
    skill = gem(1, "gem.Spark", (gem(2, "sup.Fork"),))
    return [
        Chunk(names.GENR, 1, encode_genr(GenrRecord("poe2", 1, "0.5", "fixture", "1"))),
        Chunk(names.ITEM, 4, bytes([0]) + struct.pack("<I", 2)
              + bag_item(101, 0, 1) + string("") + string(applied)
              + bag_item(102, 0, 2) + string("희귀 이름") + string(applied)),
        Chunk(names.GEAR, 4, gear_head + (jewel + string("루비 이름") if socket else b"")),
        Chunk(names.GKEY, 3, struct.pack("<IIHB", 1, 20, 103, 0) + skill + string(applied)),
        Chunk(names.CORE, 4, core + (b"\x01\xff" + skill if equipped else b"\x00\xff") + b"\x00\xff" * 8 + b"\xff" * 7),
        Chunk(fourcc("STRT"), 1, struct.pack("<I", 0)),
    ]


def cosave(chunks):
    return CosaveFile(1, 2, 3, [
        PluginBlock(fourcc("OTHR"), 1, b"opaque other plugin"),
        PluginBlock(SPOE_UID, len(chunks), b"", chunks),
    ]).encode()


def test_items_with_a_lost_owner_may_share_a_number():
    def body(first_owner, second_owner):
        return (
            bytes([0]) + struct.pack("<I", 2)
            + bag_item(7, 0, 1, first_owner) + string("") + string("")
            + bag_item(7, 0, 1, second_owner) + string("") + string("")
        )

    for owners in ((0, 0), (0, 0x05000800)):
        assert names.read_record(Chunk(names.ITEM, 4, body(*owners)))[1] == 2
    with pytest.raises(ValueError, match="duplicate"):
        names.read_record(Chunk(names.ITEM, 4, body(20, 20)))


@pytest.mark.parametrize("slot", [(0, 9, 0), (20, 9, 0), (0, 9, 0x01000812)])
def test_virtual_gear_slot_may_lose_its_owner_or_base(slot):
    tail = bytes(1) + struct.pack("<II", 1, 0)
    for slots in ((slot, (0, 0, 0)), ((0, 0, 0), slot)):
        body = b"".join(struct.pack("<IHI", *one) for one in slots) + tail
        assert names.read_record(Chunk(names.GEAR, 4, body))[1] == 0


@pytest.mark.parametrize("slot", [(20, 0, 0), (0, 0, 0x01000812)])
def test_virtual_gear_slot_needs_a_number(slot):
    body = struct.pack("<IHI", *slot) + bytes(11) + struct.pack("<II", 1, 0)
    with pytest.raises(ValueError, match="virtual gear slot"):
        names.read_record(Chunk(names.GEAR, 4, body))


def test_old_payload_and_other_plugin_round_trip():
    current = records(applied="스킬 젬: 전기불꽃 Lv.2", socket=True, equipped=True)
    before = cosave(current)
    converted = names.downgrade(before)
    assert names.downgrade(before) == converted
    file, block, decoded = names.inspect(converted, legacy=True)
    assert file.encode() == converted
    assert file.plugins[0].raw_body == b"opaque other plugin"
    assert block.chunks[0] == current[0]
    assert block.chunks[4:] == current[4:]
    assert block.chunks[1] == Chunk(names.ITEM, 3, b"\x00\x02\x00\x00\x00" + bag_item(101, 0, 1) + bag_item(102, 0, 2))
    assert block.chunks[2] == Chunk(names.GEAR, 3, bytes(21) + struct.pack("<III", 1, 1, 12345) + item(1, 2))
    assert block.chunks[3] == Chunk(names.GKEY, 2, struct.pack("<IIHB", 1, 20, 103, 0)
                                   + gem(1, "gem.Spark", (gem(2, "sup.Fork"),)))
    assert decoded[names.GEAR][1] == 1
    with pytest.raises(ValueError, match="ITEM v4"):
        names.downgrade(converted)


def test_items_and_gear_match_cpp_item_level_and_utf8_layout():
    # WriteGen1ItemsRecord / WriteGen1GearRecord share WriteItem:
    # string baseId, u8 class, u8 rarity, u32 level, string uniqueId,
    # u32 implicit count, u32 affix count, u8 charm slots, UTF-8 rare name.
    item_prefix = b"\x09\x00\x00\x00base.Test"
    level_and_empty_fields = b"\x04\x03\x02\x01" + bytes(13)
    equipment = item_prefix + b"\x00\x02" + level_and_empty_fields
    jewel = item_prefix + b"\x01\x02" + level_and_empty_fields
    rare_name = string("비취 광채")
    applied = string("비취 광채 · 단검")
    inventory = struct.pack("<BIIHB", 0, 1, 20, 10, 0) + string("Skyrim.esm") + struct.pack("<I", 0x13986)
    socket = bytes(21) + struct.pack("<III", 1, 1, 12345)
    chunks = records()
    chunks[1] = Chunk(names.ITEM, 4, inventory + equipment + rare_name + applied)
    chunks[2] = Chunk(names.GEAR, 4, socket + jewel + rare_name)
    _, _, current = names.inspect(cosave(chunks))
    assert current[names.ITEM][0].applied_names == ["비취 광채 · 단검"]
    _, block, _ = names.inspect(names.downgrade(cosave(chunks)), legacy=True)
    assert block.chunks[1] == Chunk(names.ITEM, 3, inventory + equipment)
    assert block.chunks[2] == Chunk(names.GEAR, 3, socket + jewel)


@pytest.mark.parametrize("damage", ["gem-key", "class-name", "linked"])
def test_gem_and_core_limits_match_cpp_reader(damage):
    chunks = records()
    bag = chunks[3]
    core = chunks[4]
    if damage == "gem-key":
        bag.payload = bag.payload[:11] + gem(1, "gem." + "A" * 253) + string("")
    elif damage == "class-name":
        core.payload = core.payload[:16] + string("A" * 257) + core.payload[20:]
    else:
        first_slot = 16 + 4 + 25 + 4
        core.payload = core.payload[:first_slot + 1] + b"\x00" + core.payload[first_slot + 2:]
    with pytest.raises(ValueError, match="GKEY" if damage == "gem-key" else "CORE"):
        names.inspect(cosave(chunks))


@pytest.mark.parametrize("damage", ["truncated-file", "duplicate", "wrong-version", "bad-utf8", "control", "trailing", "length"])
def test_downgrade_rejects_corruption(damage):
    chunks = records(socket=True)
    gem_keys = chunks[3]
    if damage == "truncated-file":
        data = cosave(chunks)[:-1]
    else:
        if damage == "duplicate":
            chunks.append(gem_keys)
        elif damage == "wrong-version":
            gem_keys.version = 2
        elif damage == "bad-utf8":
            gem_keys.payload = gem_keys.payload[:-4] + struct.pack("<I", 1) + b"\xff"
        elif damage == "control":
            gem_keys.payload = gem_keys.payload[:-4] + string("bad\0name")
        elif damage == "trailing":
            gem_keys.payload += b"\x00"
        else:
            gem_keys.payload = gem_keys.payload[:-4] + struct.pack("<I", 257)
        data = cosave(chunks)
    with pytest.raises(ValueError):
        names.downgrade(data)


@pytest.mark.parametrize("kwargs, message", [
    ({}, ""),
    ({"applied": "남은 이름"}, "ITEM"),
    ({"socket": True}, "GEAR"),
    ({"equipped": True}, "CORE"),
])
def test_verify_uninstall(kwargs, message):
    if message:
        with pytest.raises(ValueError, match=message):
            names.verify_uninstall(cosave(records(**kwargs)))
    else:
        names.verify_uninstall(cosave(records()))


@pytest.mark.parametrize("index, tag, payload", [
    (1, "ITEM", bytes(5)),
    (3, "GKEY", bytes(4)),
])
def test_verify_uninstall_rejects_empty_ledgers(index, tag, payload):
    chunks = records()
    chunks[index].payload = payload
    with pytest.raises(ValueError, match=f"{tag} has no tracked entries"):
        names.verify_uninstall(cosave(chunks))


def test_cli_checks_gkey_and_changes_only_the_expected_fixture(tmp_path):
    expectation = tmp_path / "expect.json"
    baseline = tmp_path / "p4b_save.skse"
    actual = tmp_path / "fixture.skse"
    ess = tmp_path / "fixture.ess"
    data = cosave(records(applied="기록 이름", socket=True))
    baseline.write_bytes(data)
    actual.write_bytes(data)
    ess.write_bytes(b"unchanged ESS")
    expectation.write_text(json.dumps({"mode": "names-legacy", "save": "p4b_save"}), encoding="utf-8")
    args = ["downgrade", "--saves", str(tmp_path), "--expect", str(expectation), "--stem"]
    assert names.main(args + ["p4b_save"]) == 2
    assert names.main(args + ["fixture"]) == 2
    assert actual.read_bytes() == data
    expectation.write_text(json.dumps({"mode": "names-legacy", "save": "fixture"}), encoding="utf-8")
    assert names.main(args + ["fixture"]) == 0
    assert actual.read_bytes() == names.downgrade(data)
    assert baseline.read_bytes() == data
    assert ess.read_bytes() == b"unchanged ESS"
    chunks = records()
    chunks[3].payload = chunks[3].payload[:-4] + string("젬 이름")
    with pytest.raises(ValueError, match="GKEY"):
        names.verify_uninstall(cosave(chunks))


def test_strip_spoe_preserves_other_plugin_blocks_byte_for_byte():
    # Include the SPOE UID inside an opaque payload and keep blocks on both sides of SPOE.
    other_uid = fourcc("OTHR")
    body = struct.pack("<I", SPOE_UID) + b"\x00\xff"
    first = struct.pack("<III", other_uid, 1, len(body)) + body
    last = struct.pack("<III", other_uid, 0, 0)
    chunks = records()
    spoe = PluginBlock(SPOE_UID, len(chunks), b"", chunks).encode()
    header = struct.pack("<IIII", 0x45534B53, 1, 2, 3)

    stripped = names.strip_spoe(header + struct.pack("<I", 3) + first + spoe + last)

    assert stripped == header + struct.pack("<I", 2) + first + last
    assert all(block.uid != SPOE_UID for block in parse_cosave(stripped).plugins)
    assert names.strip_spoe(header + struct.pack("<I", 1) + spoe) == header + bytes(4)


@pytest.mark.parametrize("kwargs, message", [
    ({"applied": "남은 이름"}, "ITEM still contains applied names"),
    ({"equipped": True}, "CORE still contains socketed jewels or equipped gems"),
    ({"socket": True}, "GEAR still contains socketed jewels or equipped gems"),
])
def test_strip_spoe_rejects_incomplete_cleanup(kwargs, message):
    with pytest.raises(ValueError, match=message):
        names.strip_spoe(cosave(records(**kwargs)))


@pytest.mark.parametrize("index, tag, payload", [(1, "ITEM", bytes(5)), (3, "GKEY", bytes(4))])
def test_strip_spoe_rejects_empty_ledgers(index, tag, payload):
    chunks = records()
    chunks[index].payload = payload
    with pytest.raises(ValueError, match=f"{tag} has no tracked entries"):
        names.strip_spoe(cosave(chunks))


@pytest.fixture
def uninstall_fixture(tmp_path):
    source = "제거_픽스처"
    ess = b"unchanged ESS"
    skse = cosave(records())
    (tmp_path / (source + ".ess")).write_bytes(ess)
    (tmp_path / (source + ".skse")).write_bytes(skse)
    expect = tmp_path / "expect.json"
    expect.write_text(json.dumps({"mode": "names-uninstall", "save": source}), encoding="utf-8")
    return source, ess, skse, expect


def strip_args(saves, expect, source, output):
    return ["strip-spoe", "--saves", str(saves), "--expect", str(expect),
            "--stem", source, "--out-stem", output]


def test_strip_spoe_cli_copies_ess_and_strips_cosave(tmp_path, uninstall_fixture):
    source, ess, skse, expect = uninstall_fixture
    output = source + "_nospoe"
    assert names.main(strip_args(tmp_path, expect, source + ".ess", output + ".skse")) == 0
    assert (tmp_path / (output + ".ess")).read_bytes() == ess
    assert (tmp_path / (output + ".skse")).read_bytes() == names.strip_spoe(skse)
    assert (tmp_path / (source + ".ess")).read_bytes() == ess
    assert (tmp_path / (source + ".skse")).read_bytes() == skse


@pytest.mark.parametrize("extension, missing", [(".ess", ".skse"), (".skse", ".ess")])
def test_strip_spoe_cli_refuses_existing_outputs(tmp_path, uninstall_fixture, extension, missing):
    source, _, _, expect = uninstall_fixture
    output = source + "_nospoe"
    existing = tmp_path / (output + extension)
    existing.write_bytes(b"already exists")
    assert names.main(strip_args(tmp_path, expect, source, output)) == 2
    assert existing.read_bytes() == b"already exists"
    assert not (tmp_path / (output + missing)).exists()


@pytest.mark.parametrize("source, output, message", [
    ("P4B_SAVE", "P4B_SAVE_nospoe", "non-baseline"),
    ("제거_픽스처", "P4B_SAVE.ess", "non-baseline"),
    ("제거_픽스처", "제거_픽스처_noskse", "followed by _nospoe"),
    ("제거_픽스처", "other_nospoe", "followed by _nospoe"),
    ("../fixture", "fixture_nospoe", "--stem"),
    ("제거_픽스처", "../제거_픽스처_nospoe", "--out-stem"),
])
def test_strip_spoe_cli_rejects_invalid_stems(tmp_path, uninstall_fixture, capsys, source, output, message):
    _, _, _, expect = uninstall_fixture
    before = set(tmp_path.iterdir())
    assert names.main(strip_args(tmp_path, expect, source, output)) == 2
    assert message in capsys.readouterr().err
    assert set(tmp_path.iterdir()) == before


@pytest.mark.parametrize("expectation", [
    {"mode": "names-legacy", "save": "제거_픽스처"},
    {"mode": "names-uninstall", "save": "other"},
    [],
])
def test_strip_spoe_cli_rejects_wrong_expectation(tmp_path, uninstall_fixture, expectation):
    source, _, _, expect = uninstall_fixture
    expect.write_text(json.dumps(expectation), encoding="utf-8")
    output = source + "_nospoe"
    assert names.main(strip_args(tmp_path, expect, source, output)) == 2
    assert not (tmp_path / (output + ".ess")).exists()
    assert not (tmp_path / (output + ".skse")).exists()


def test_strip_spoe_cli_rolls_back_ess_if_cosave_write_fails(tmp_path, uninstall_fixture, monkeypatch):
    source, _, _, expect = uninstall_fixture
    output = source + "_nospoe"
    before = set(tmp_path.iterdir())

    def fail_write(path, data):
        assert (tmp_path / (output + ".ess")).is_file()
        raise OSError("simulated write failure")

    monkeypatch.setattr(names, "atomic_write_bytes", fail_write)
    assert names.main(strip_args(tmp_path, expect, source, output)) == 2
    assert set(tmp_path.iterdir()) == before
