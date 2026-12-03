"""Validate the P4b-5 oracle and its independently reproducible PoB source."""
import json
from pathlib import Path
import subprocess
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import answers_p4b5 as p4b5


def test_p4b5_gem_levels_supports_and_poison_formula():
    answers = json.loads(p4b5.DEFAULT_OUT.read_bytes())
    assert {key: len(rows) for key, rows in answers.items()} == {"bowGem": 60, "bowSupport": 9, "poison": 1}
    rows = {row["id"]: row for group in answers.values() for row in group}
    assert len(rows) == 70
    for row in rows.values():
        refs = row["provenance"]["references"]
        assert refs and all(0 < ref["line"] <= ref["endLine"] for ref in refs)

    gems = {(row["input"]["gemId"], row["input"]["level"]): row["expected"] for row in answers["bowGem"]}
    for gem, first_cost, last_cost, first_mult, last_mult in (
        ("gem.LightningArrow", 6, 40, 0.8, 2.5),
        ("gem.IceShot", 6, 40, 0.95, 3.44),
        ("gem.PoisonBurstArrow", 5, 38, 0.88, 2.74),
    ):
        levels = [gems[gem, level] for level in range(1, 21)]
        assert [levels[0]["manaCost"], levels[-1]["manaCost"]] == [first_cost, last_cost]
        assert [levels[0]["attackDamageMult"], levels[-1]["attackDamageMult"]] == [first_mult, last_mult]
        assert all(lhs["attackDamageMult"] <= rhs["attackDamageMult"] for lhs, rhs in zip(levels, levels[1:]))
    assert gems["gem.LightningArrow", 1]["additionalTargets"] == 2
    assert gems["gem.LightningArrow", 20]["additionalTargets"] == 4
    assert gems["gem.IceShot", 1]["shards"] == 8
    assert gems["gem.IceShot", 20]["shards"] == 11
    assert gems["gem.PoisonBurstArrow", 1]["radius"] == 15
    assert gems["gem.PoisonBurstArrow", 20]["radius"] == 24
    for level in range(1, 21):
        lightning, ice, poison = [gems[gem, level] for gem in p4b5.GEMS]
        for row, speed in ((lightning, 0.9), (ice, 0.9), (poison, 1.0)):
            assert row["engineHitDamageMult"] == pytest.approx(row["attackDamageMult"] * speed)
        assert lightning["arrowCannotChain"] and lightning["beamChainCount"] == 2
        assert lightning["radius"] == 32 and ice["spreadRadius"] == 45
        assert lightning["physicalConversionPct"] == ice["physicalConversionPct"] == 80
        assert lightning["effectConversionPct"] == ice["effectConversionPct"] == 100
        assert ice["chillEffectMult"] == 1.5 and ice["freezeBuildupMult"] == 1.25
        assert poison["poisonsWithoutHit"] and poison["noHitDamage"] and poison["durationSec"] == 3

    support = {row["input"]["gemId"]: row["expected"] for row in answers["bowSupport"]}
    assert support["sup.Brutality1"]["physicalDamageMult"] == 1.25
    assert support["sup.Multishot1"]["additionalProjectiles"] == 2 and support["sup.Multishot1"]["hitDamageMult"] == 0.65
    assert support["sup.Chain1"]["chainCount"] == 1 and support["sup.Chain1"]["hitDamageMult"] == 0.7
    assert support["sup.Pierce1"]["pierceChancePct"] == 100 and support["sup.Pierce1"]["piercedEnemyDamageMult"] == 0.8
    assert support["sup.Fork"]["forkEnabled"] and support["sup.Fork"]["forkedDamageMult"] == 0.7
    assert support["sup.PinpointCritical"]["critChanceMult"] == 1.6 and support["sup.PinpointCritical"]["critBonusMult"] == 0.7
    for gem in ("sup.FirePenetration1", "sup.ColdPenetration", "sup.LightningPenetration"):
        assert support[gem]["costMult"] == 1.2 and support[gem]["penetrationPct"] == 30
    assert answers["poison"][0]["expected"] == {
        "sourceTypes": ["Physical", "Chaos"], "damagePerSecondRatio": 0.2, "baseDps": 20.0, "chancePct": 100,
    }


@pytest.mark.skipif(not p4b5.DEFAULT_POB.is_dir(), reason="PoB 0.23.1 is a local source.")
def test_p4b5_regenerated_bytes_match():
    result = subprocess.run([sys.executable, "-I", str(Path(p4b5.__file__).resolve()), "--check"],
                            capture_output=True, text=True, encoding="utf-8", timeout=120)
    assert result.returncode == 0, result.stderr
