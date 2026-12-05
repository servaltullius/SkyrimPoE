import json

import pytest

from formid_ledger import DEFAULT_LEDGER, ROOT, read_json
from gen_item_form_tables import OUTPUT, collect, render


KEPT_CHARMS = {"charm.Ruby": 0x8A2, "charm.Sapphire": 0x8A3, "charm.Topaz": 0x8A4, "charm.Amethyst": 0x8A5}
# P5-4 새 호신부 8종(결정 354·387), houseCARL이 0x921부터 차례로 준 번호.
NEW_CHARMS = ("Antidote", "Dousing", "Golden", "Grounding", "Silver", "Staunching", "Stone", "Thawing")
RETIRED_EDITOR_IDS = ("SPOE_Charm_Purifying", "SPOE_Charm_Bastion", "SPOE_Belt_Leather", "SPOE_Belt_Heavy",
                      "SPOE_Belt_Chain", "SPOE_Belt_Rustic", "SPOE_Belt_Stygian")


def test_tables_cover_the_gen1_pack_charms_and_belts():
    pack = read_json(ROOT / "data/packs/gen1/items.json")
    tables = collect()
    expected_charms = dict(KEPT_CHARMS) | {f"charm.{name}": 0x921 + index for index, name in enumerate(NEW_CHARMS)}
    assert tables["charm"] == expected_charms
    assert tables["charm"].keys() == {charm["id"] for charm in pack["charms"]}
    belts = sorted(base["id"] for base in pack["bases"] if base["family"] == "Belt")
    assert tables["belt"] == {base_id: 0x929 + index for index, base_id in enumerate(belts)}
    assert render() == OUTPUT.read_bytes()


def test_jewel_table_matches_pack_and_excludes_all_legacy_forms():
    pack = read_json(ROOT / "data/packs/gen1/items.json")
    jewels = collect()["jewel"]
    assert jewels == {"base.Ruby": 0x945, "base.Emerald": 0x946, "base.Sapphire": 0x947}
    assert jewels.keys() == {base["id"] for base in pack["bases"] if base["family"] == "Jewel"}
    assert not set(range(0x89F, 0x8A2)).intersection(jewels.values())


def test_retired_gen0_charm_and_belt_forms_stay_out_of_the_tables():
    entries = {entry["editorId"]: entry for entry in read_json(DEFAULT_LEDGER)["entries"]}
    generated = render().decode()
    for editor_id in RETIRED_EDITOR_IDS:
        entry = entries[editor_id]
        assert (entry["status"], entry["retiredGeneration"], entry["contentId"]) == ("retired", 1, None)
        assert f"0x{int(entry['formId'], 16):06X}" not in generated


@pytest.mark.parametrize(("editor_id", "content_id", "message"), [
    ("SPOE_Charm_Golden", "charm.Bad Id", "Invalid charm form"),
    ("SPOE_Charm_Golden", "charm.Ruby", "Duplicate charm contentId"),
    ("SPOE_BeltG1_Wide", "base.Wide_Boots", "Invalid belt form"),
    ("SPOE_BeltG1_Wide", "base.Heavy_Belt", "Duplicate belt contentId"),
    ("SPOE_Orb_Regal", "charm.Regal", "Charm contentId on a different category"),
])
def test_invalid_or_duplicate_content_ids_are_rejected(tmp_path, editor_id, content_id, message):
    ledger = read_json(DEFAULT_LEDGER)
    entry = next(entry for entry in ledger["entries"] if entry["editorId"] == editor_id)
    entry["contentId"] = content_id
    path = tmp_path / "ledger.json"
    path.write_text(json.dumps(ledger), encoding="utf-8")
    with pytest.raises(ValueError, match=message):
        render(path)
