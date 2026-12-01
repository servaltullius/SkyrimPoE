import json
import re

import pytest

from formid_ledger import DEFAULT_GEN0_LEDGER, DEFAULT_LEDGER, ROOT, read_json
from gen_currency_tables import OUTPUT, render


def test_currency_forms_match_the_frozen_gen0_form_ids_and_the_gen1_pack():
    currency_names = {
        "Wisdom", "Transmutation", "Augmentation", "Regal", "Alchemy", "Chaos", "Exalted", "Divine", "Regret"
    }
    gen0 = {entry["editorId"]: entry["formId"] for entry in read_json(DEFAULT_GEN0_LEDGER)["entries"]}
    expected = {f"currency.{name}": gen0[f"SPOE_Orb_{name}"] for name in currency_names}
    generated = render()
    assert generated == OUTPUT.read_bytes()
    assert dict(re.findall(r'\{ "(currency\.[^"]+)", (0x[0-9A-F]{6}) \}', generated.decode())) == expected
    pack = read_json(ROOT / "data/packs/gen1/items.json")
    assert expected.keys() <= {currency["id"] for currency in pack["currencies"]}


@pytest.mark.parametrize("content_id", ["currency.Bad Id", "currency.Wisdom", "gem.Other"])
def test_invalid_or_duplicate_currency_content_id_is_rejected(tmp_path, content_id):
    ledger = read_json(DEFAULT_LEDGER)
    entry = next(entry for entry in ledger["entries"] if entry["editorId"] == "SPOE_Orb_Regal")
    entry["contentId"] = content_id
    path = tmp_path / "ledger.json"
    path.write_text(json.dumps(ledger), encoding="utf-8")
    with pytest.raises(ValueError, match=r"Invalid currency form|Duplicate currency contentId"):
        render(path)
