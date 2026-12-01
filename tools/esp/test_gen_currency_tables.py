import json
import re

import pytest

from formid_ledger import DEFAULT_GEN0_LEDGER, DEFAULT_LEDGER, ROOT, read_json
from gen_currency_tables import OUTPUT, render


RETAINED_NAMES = ("Wisdom", "Transmutation", "Augmentation", "Regal", "Alchemy", "Chaos", "Exalted", "Divine", "Regret")
# P5-2 화폐 15종(결정 350·367), houseCARL이 0x912부터 차례로 준 번호.
NEW_NAMES = (
    "Transmutation2", "Transmutation3", "Augmentation2", "Augmentation3", "Regal2", "Regal3", "Chaos2", "Chaos3",
    "Exalted2", "Exalted3", "Annulment", "Chance", "LesserJeweller", "GreaterJeweller", "PerfectJeweller",
)
RETIRED_EDITOR_IDS = ("SPOE_Orb_Alteration", "SPOE_Orb_Scouring", "SPOE_Orb_Jeweller")


def test_currency_forms_keep_gen0_ids_add_the_new_forms_and_cover_the_gen1_pack():
    gen0 = {entry["editorId"]: entry["formId"] for entry in read_json(DEFAULT_GEN0_LEDGER)["entries"]}
    expected = {f"currency.{name}": gen0[f"SPOE_Orb_{name}"] for name in RETAINED_NAMES}
    expected |= {f"currency.{name}": f"0x{0x912 + index:06X}" for index, name in enumerate(NEW_NAMES)}
    generated = render()
    assert generated == OUTPUT.read_bytes()
    assert dict(re.findall(r'\{ "(currency\.[^"]+)", (0x[0-9A-F]{6}) \}', generated.decode())) == expected
    pack = read_json(ROOT / "data/packs/gen1/items.json")
    assert expected.keys() == {currency["id"] for currency in pack["currencies"]}


def test_retired_currency_forms_have_no_content_id_and_stay_out_of_the_table():
    entries = {entry["editorId"]: entry for entry in read_json(DEFAULT_LEDGER)["entries"]}
    for editor_id in RETIRED_EDITOR_IDS:
        entry = entries[editor_id]
        assert (entry["status"], entry["retiredGeneration"], entry["contentId"]) == ("retired", 1, None)
        assert entry["formId"] not in render().decode()


@pytest.mark.parametrize("content_id", ["currency.Bad Id", "currency.Wisdom", "gem.Other"])
def test_invalid_or_duplicate_currency_content_id_is_rejected(tmp_path, content_id):
    ledger = read_json(DEFAULT_LEDGER)
    entry = next(entry for entry in ledger["entries"] if entry["editorId"] == "SPOE_Orb_Regal")
    entry["contentId"] = content_id
    path = tmp_path / "ledger.json"
    path.write_text(json.dumps(ledger), encoding="utf-8")
    with pytest.raises(ValueError, match=r"Invalid currency form|Duplicate currency contentId"):
        render(path)
