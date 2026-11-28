import json
import pytest

from formid_ledger import DEFAULT_LEDGER
from gen_uncut_tables import OUTPUT, render


def test_generated_uncut_header_is_current():
    assert OUTPUT.read_bytes() == render()


def test_rejects_missing_uncut_entry(tmp_path):
    ledger = json.loads(DEFAULT_LEDGER.read_text(encoding="utf-8"))
    ledger["entries"] = [row for row in ledger["entries"] if row["contentId"] != "uncut.Spirit4"]
    path = tmp_path / "ledger.json"
    path.write_text(json.dumps(ledger, ensure_ascii=False), encoding="utf-8")
    with pytest.raises(ValueError, match=r"uncut 항목 누락.*uncut\.Spirit4"):
        render(path)


@pytest.mark.parametrize("bad_id", ["uncut.Spirit3", "uncut.Skill01", "uncut.Support6", "gem.Spark"])
def test_rejects_altered_uncut_content_id(tmp_path, bad_id):
    ledger = json.loads(DEFAULT_LEDGER.read_text(encoding="utf-8"))
    entry = next(row for row in ledger["entries"] if row["editorId"] == "SPOE_Uncut_Skill1")
    entry["contentId"] = bad_id
    path = tmp_path / "ledger.json"
    path.write_text(json.dumps(ledger, ensure_ascii=False), encoding="utf-8")
    with pytest.raises(ValueError, match="uncut contentId 오류: SPOE_Uncut_Skill1"):
        render(path)
