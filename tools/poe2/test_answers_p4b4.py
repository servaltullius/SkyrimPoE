"""Check the independent P4b-4 reference cases and their reproducibility."""
import json
from pathlib import Path
import subprocess
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import answers_p4b4 as p4b4


def test_p4b4_reference_values_and_sources():
    answers = json.loads(p4b4.DEFAULT_OUT.read_bytes())
    assert {group: len(rows) for group, rows in answers.items()} == {
        "herald": 12, "meleeSupport": 5, "nativeAttackCompat": 12,
    }
    rows = {row["id"]: row for group in answers.values() for row in group}
    assert len(rows) == 29

    for row in rows.values():
        refs = row["provenance"]["references"]
        assert refs and all(0 < ref["line"] <= ref["endLine"] for ref in refs)
    expected = {key: row["expected"] for key, row in rows.items()}
    assert expected["herald-ice-1"] == {
        "radius": 16, "attackDamageMultiplier": 0.7, "physicalConversionPct": 100,
    }
    assert expected["herald-ice-20"]["attackDamageMultiplier"] == 2.86
    assert expected["herald-ash-1"]["overkillDamagePerMinutePct"] == 1000
    ash20 = expected["herald-ash-20"]
    assert ash20["overkillDamagePerMinutePct"] == 1380
    assert ash20["overkillDamagePerSecondPct"] == 23
    assert ash20["baseIgniteDamagePerSecondRatio"] == 0.23
    assert ash20["overkillThresholdPct"] == 20
    assert ash20["durationSec"] == 3
    assert expected["herald-thunder-1"]["maxHits"] == 2
    assert expected["herald-thunder-20"]["maxHits"] == 3
    assert expected["herald-thunder-20"]["attackDamageMultiplier"] == 1.22

    assert expected["melee-sup.Brutality1"]["physicalDamageMult"] == 1.25
    assert expected["melee-sup.Brutality1"]["costMult"] == 1.2
    assert expected["melee-sup.HeavySwing"]["attackSpeedMult"] == 0.9
    assert expected["melee-sup.Aftershock1"]["aftershockChancePct"] == 25
    boost = expected["melee-sup.FistOfWar1"]
    assert boost["costMult"] == 1.5
    assert boost["ancestralBoostIntervalSec"] == 6
    assert boost["ancestralBoostDamageMult"] == 1.3
    assert boost["ancestralBoostAreaIncPct"] == 25
    assert boost["ancestralBoostAdditionalStrikeTargets"] == 2
    assert expected["melee-sup.DeadlyHerald"]["spiritAddition"] == 20
    assert not expected["attack:MeleeStrike-sup.Aftershock1"]["compatible"]
    assert expected["attack:MeleeSlam-sup.Aftershock1"]["compatible"]
    assert not expected["attack:MeleeSlam-sup.Fork"]["compatible"]


@pytest.mark.skipif(not p4b4.DEFAULT_POB.is_dir(), reason="The PoB 0.23.1 source is local.")
def test_p4b4_regenerated_bytes_match():
    script = Path(p4b4.__file__).resolve()
    result = subprocess.run([sys.executable, "-I", str(script), "--check"],
                            capture_output=True, text=True, encoding="utf-8", timeout=120)
    assert result.returncode == 0, result.stderr
