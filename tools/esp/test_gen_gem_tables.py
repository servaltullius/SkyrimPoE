import json
import pytest

from formid_ledger import DEFAULT_GEM_BUNDLE, DEFAULT_GEN0_LEDGER, DEFAULT_LEDGER
from gen_gem_tables import OUTPUT, render



def test_generated_gem_header_is_current():
    assert OUTPUT.read_bytes() == render()


def test_current_header_preserves_pre_g1_gems_and_only_adds_later_forms(tmp_path):
    frozen = json.loads(DEFAULT_GEN0_LEDGER.read_bytes())
    frozen_ids = {row["contentId"] for row in frozen["entries"] if row["category"] == "gem"}
    frozen_bundle = [row for row in json.loads(DEFAULT_GEM_BUNDLE.read_bytes()) if row["contentId"] in frozen_ids]
    path = tmp_path / "gem-bundle.json"
    path.write_text(json.dumps(frozen_bundle, ensure_ascii=False), encoding="utf-8")
    before = render(DEFAULT_GEN0_LEDGER, path).decode("utf-8").splitlines()
    after = render().decode("utf-8").splitlines()
    assert len(frozen_bundle) == 43

    new_forms = {
        "0x00093A": ("sup.Multishot2", "S11"),
        "0x00093B": ("sup.Pierce2", "S11"),
        "0x00093C": ("sup.Aftershock2", "S11"),
        "0x00093D": ("sup.RapidCasting2", "S11"),
        "0x00093E": ("gem.StormcallerArrow", "S7"),
        "0x00093F": ("sup.Poison1", "S11"),
        "0x000940": ("gem.HeraldOfPlague", "S9"),
        "0x000941": ("sup.EnduringImpact1", "S11"),
        "0x000942": ("sup.EnduringImpact2", "S11"),
        "0x000943": ("gem.CombatFrenzy", "S8"),
        "0x000944": ("gem.ChargeRegulation", "S8"),
    }
    new_rows = [line for line in after if any(form in line for form in new_forms)]
    assert len(new_rows) == 2 * len(new_forms)
    for form, (content_id, execution) in new_forms.items():
        assert f'        {{ {form}, GemFormStatus::Staged, "", "{content_id}" }},' in new_rows
        assert any(line.startswith(f'        {{ "{content_id}", {form}, ') and
                   line.endswith(f'GemExecution::{execution} }},') for line in new_rows)

    old_rows = [line for line in after if line not in new_rows]
    allowed_differences = {
        ('    inline constexpr std::array<GemForm, 62> kPhysicalForms = {{',
         '    inline constexpr std::array<GemForm, 73> kPhysicalForms = {{'),
        ('    inline constexpr std::array<ContentGemKey, 43> kContentKeys = {{',
         '    inline constexpr std::array<ContentGemKey, 54> kContentKeys = {{'),
        ('    inline constexpr std::optional<std::uint32_t> kGenerationGlobal = std::nullopt;',
         '    inline constexpr std::optional<std::uint32_t> kGenerationGlobal = 0x0008E2;'),
    }
    assert len(before) == len(old_rows)
    assert {(old, new) for old, new in zip(before, old_rows) if old != new} == allowed_differences


@pytest.mark.parametrize("editor_id,status,retired", [
    ("SPOE_Gem_ShockNova", "active", None),   # 묶음에서 빠졌는데 폐기되지 않음
    ("SPOE_Gem_Spark", "retired", 1),         # 묶음에 있는데 폐기됨
])
def test_rejects_ledger_status_that_disagrees_with_the_bundle(tmp_path, editor_id, status, retired):
    ledger = json.loads(DEFAULT_LEDGER.read_text(encoding="utf-8"))
    entry = next(row for row in ledger["entries"] if row["editorId"] == editor_id)
    entry.update(status=status, retiredGeneration=retired)
    path = tmp_path / "ledger.json"
    path.write_text(json.dumps(ledger, ensure_ascii=False), encoding="utf-8")
    with pytest.raises(ValueError, match=f"장부 상태가 젬 묶음과 맞지 않음: {editor_id}"):
        render(path)
