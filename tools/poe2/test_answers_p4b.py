"""Verify P4b independent reference answers against hand calculations, reproducibility, and source errors."""
from __future__ import annotations

import json
from pathlib import Path
import subprocess
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import answers_p4b as p4b


SCRIPT = Path(__file__).with_name("answers_p4b.py").resolve()
HAS_SOURCES = p4b.DEFAULT_POB.is_dir() and (p4b.DEFAULT_GAME_TABLES / "data/balance").is_dir()


def run_cli(*args: str | Path) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, "-I", str(SCRIPT), *map(str, args)],
        cwd=p4b.ROOT,
        text=True,
        encoding="utf-8",
        errors="replace",
        capture_output=True,
        timeout=120,
    )


def index_group(answers: dict, group: str) -> dict[str, dict]:
    return {entry["id"]: entry for entry in answers[group]}


def test_hand_calculated_cases_and_schema():
    answers = json.loads(p4b.DEFAULT_OUT.read_bytes())
    expected_groups = (
        "requirements",
        "supportCompatibility",
        "gemFamilyConflicts",
        "costs",
        "spirit",
        "metaEnergy",
        "uncutGems",
        "archmage",
    )
    assert tuple(answers) == expected_groups

    seen_ids: set[str] = set()
    for group in expected_groups:
        assert answers[group], f"그룹 {group}이 비어 있습니다"
        for entry in answers[group]:
            assert set(entry) == {"id", "input", "expected", "tolerance", "provenance"}
            assert entry["id"] not in seen_ids, f"중복 ID: {entry['id']}"
            seen_ids.add(entry["id"])
            prov = entry["provenance"]
            assert prov["grade"] in {"pob", "gameData", "project"}
            assert prov.get("references") or prov.get("decisions")
            for ref in prov.get("references", ()):
                assert isinstance(ref["file"], str) and ref["file"]
                assert isinstance(ref["line"], int) and ref["line"] >= 1
                assert isinstance(ref["endLine"], int) and ref["endLine"] >= ref["line"]

    # Case counts per group
    assert len(answers["requirements"]) == 24 * 20 + 19 * 1
    assert len(answers["supportCompatibility"]) == 19 * 24 + 2
    assert len(answers["gemFamilyConflicts"]) == 1
    assert len(answers["costs"]) == 24 * 4 + 19 + 5 * 2
    assert len(answers["spirit"]) == 9 * 2 + 1 + 3
    assert len(answers["metaEnergy"]) == 2 * 20 + 4 * 2 * 2 + 4 + 2
    assert len(answers["uncutGems"]) == 20 + 5 + 17

    # Hand-calculated requirements: Spark & Cyclone & support
    req = index_group(answers, "requirements")
    assert req["req-gem.Spark-lv1"]["expected"] == {
        "levelRequirement": 0, "reqStr": 0, "reqDex": 0, "reqInt": 0,
    }
    assert req["req-gem.Spark-lv2"]["expected"] == {
        "levelRequirement": 3, "reqStr": 0, "reqDex": 0, "reqInt": 9,
    }
    assert req["req-gem.Spark-lv5"]["expected"] == {
        "levelRequirement": 14, "reqStr": 0, "reqDex": 0, "reqInt": 28,
    }
    assert req["req-gem.Spark-lv20"]["expected"] == {
        "levelRequirement": 90, "reqStr": 0, "reqDex": 0, "reqInt": 157,
    }
    assert req["req-gem.Cyclone-lv1"]["expected"] == {
        "levelRequirement": 0, "reqStr": 0, "reqDex": 0, "reqInt": 0,
    }
    assert req["req-gem.Cyclone-lv2"]["expected"] == {
        "levelRequirement": 3, "reqStr": 0, "reqDex": 0, "reqInt": 0,
    }
    assert req["req-gem.Cyclone-lv3"]["expected"] == {
        "levelRequirement": 6, "reqStr": 8, "reqDex": 10, "reqInt": 0,
    }
    assert req["req-gem.Cyclone-lv20"]["expected"] == {
        "levelRequirement": 90, "reqStr": 71, "reqDex": 101, "reqInt": 0,
    }
    assert req["req-gem.Cyclone-lv20"]["provenance"]["grade"] == "project"
    assert 271 in req["req-gem.Cyclone-lv20"]["provenance"]["decisions"]
    assert req["req-sup.SpellEcho-lv1"]["expected"] == {
        "levelRequirement": 0, "reqStr": 0, "reqDex": 0, "reqInt": 0,
    }

    # Support compatibility & meta eligible spells
    compat = index_group(answers, "supportCompatibility")
    assert compat["compat-sup.SpellEcho-gem.IceNova"]["expected"] == {"compatible": True}
    assert compat["compat-sup.SpellEcho-gem.Spark"]["expected"] == {"compatible": False}
    assert compat["compat-sup.Unleash-gem.Spark"]["expected"] == {"compatible": True}
    assert compat["compat-sup.DeadlyHerald-gem.HeraldOfIce"]["expected"] == {"compatible": True}
    assert compat["compat-sup.DeadlyHerald-gem.Spark"]["expected"] == {"compatible": False}
    assert compat["compat-sup.HeavySwing-gem.Cyclone"]["expected"] == {"compatible": True}
    assert compat["compat-sup.HeavySwing-gem.Cyclone"]["provenance"]["grade"] == "project"
    assert compat["compat-sup.HeavySwing-gem.Spark"]["expected"] == {"compatible": False}
    expected_meta_spells = [
        "gem.Arc", "gem.BallLightning", "gem.Fireball",
        "gem.FrostBolt", "gem.FrostDarts", "gem.IceNova", "gem.Spark",
    ]
    assert compat["meta-eligible-gem.CastOnCriticalStrike"]["expected"] == {
        "eligibleSpellIds": expected_meta_spells,
    }
    assert compat["meta-eligible-gem.CastOnElementalAilment"]["expected"] == {
        "eligibleSpellIds": expected_meta_spells,
    }

    # Gem family conflicts (none among the 19 supports)
    fam = index_group(answers, "gemFamilyConflicts")["support-family-conflicts"]["expected"]
    assert fam["conflictPairs"] == []
    assert fam["hasConflicts"] is False
    assert fam["distinctFamilyCount"] == 19
    assert len(fam["familiesBySupport"]) == 19

    # Costs & multipliers
    costs = index_group(answers, "costs")
    assert costs["mana-cost-gem.Spark-lv1"]["expected"] == {"manaCost": 5}
    assert costs["mana-cost-gem.Spark-lv5"]["expected"] == {"manaCost": 10}
    assert costs["mana-cost-gem.Spark-lv10"]["expected"] == {"manaCost": 19}
    assert costs["mana-cost-gem.Spark-lv20"]["expected"] == {"manaCost": 56}
    assert costs["cost-mult-sup.SpellEcho"]["expected"] == {
        "manaMultiplierPercent": 50, "costMultiplier": 1.5,
    }
    assert costs["cost-mult-sup.Fork"]["expected"] == {
        "manaMultiplierPercent": 10, "costMultiplier": 1.1,
    }
    assert costs["cost-mult-sup.Chain1"]["expected"] == {
        "manaMultiplierPercent": 0, "costMultiplier": 1,
    }
    assert costs["cost-combo-ice-nova-spell-echo-lv20"]["expected"] == {
        "baseManaCost": 74, "costMultiplier": 1.5, "rawManaCost": 111, "finalManaCost": 111,
    }
    assert costs["cost-combo-ice-nova-spell-echo-magnified-area-lv20"]["expected"] == {
        "baseManaCost": 74, "costMultiplier": 1.95, "rawManaCost": 144.3, "finalManaCost": 144,
    }
    assert costs["cost-combo-fireball-chain-fork-lv20"]["expected"] == {
        "baseManaCost": 104, "costMultiplier": 1.1, "rawManaCost": 114.4, "finalManaCost": 114,
    }
    assert costs["cost-combo-arc-controlled-destruction-lv20"]["expected"] == {
        "baseManaCost": 81, "costMultiplier": 1, "rawManaCost": 81, "finalManaCost": 81,
    }
    assert costs["cost-combo-spark-unleash-lightning-penetration-lv20"]["expected"] == {
        "baseManaCost": 56, "costMultiplier": 1.8, "rawManaCost": 100.8, "finalManaCost": 100,
    }

    # Spirit reservations
    spirit = index_group(answers, "spirit")
    assert spirit["spirit-gem.CastOnCriticalStrike-lv1"]["expected"] == {"spiritReservationFlat": 100}
    assert spirit["spirit-gem.CastOnCriticalStrike-lv20"]["expected"] == {"spiritReservationFlat": 100}
    assert spirit["spirit-support-sup.DeadlyHerald"]["expected"] == {"extraSpiritFlat": 20}
    assert spirit["spirit-combo-herald-deadly-herald"]["expected"] == {"totalSpiritReserved": 50}
    assert spirit["spirit-combo-iron-ward-arctic-armour"]["expected"] == {"totalSpiritReserved": 60}
    assert spirit["spirit-combo-coc"]["expected"] == {"totalSpiritReserved": 100}

    # Meta energy
    meta = index_group(answers, "metaEnergy")
    assert meta["meta-energy-gen-gem.CastOnCriticalStrike-lv1"]["expected"] == {
        "energyGeneratedIncreasedPercent": 0,
    }
    assert meta["meta-energy-gen-gem.CastOnCriticalStrike-lv20"]["expected"] == {
        "energyGeneratedIncreasedPercent": 57,
    }
    assert meta["meta-energy-gen-gem.CastOnElementalAilment-lv1"]["expected"] == {
        "energyGeneratedIncreasedPercent": 0,
    }
    assert meta["meta-energy-gen-gem.CastOnElementalAilment-lv20"]["expected"] == {
        "energyGeneratedIncreasedPercent": 57,
    }
    assert meta["meta-gain-crit-lv1-power1"]["expected"]["energyGained"] == 1
    assert meta["meta-gain-crit-lv1-power20"]["expected"]["energyGained"] == 20
    assert meta["meta-gain-crit-lv20-power1"]["expected"]["energyGained"] == 1.57
    assert meta["meta-gain-crit-lv20-power20"]["expected"]["energyGained"] == 31.4
    assert meta["meta-gain-ignite-lv1-power1"]["expected"]["energyGained"] == 1
    assert meta["meta-gain-shock-lv1-power1"]["expected"]["energyGained"] == 1
    assert meta["meta-gain-freeze-lv1-power1"]["expected"]["energyGained"] == 10
    assert meta["meta-gain-freeze-lv1-power20"]["expected"]["energyGained"] == 200
    assert meta["meta-gain-freeze-lv20-power1"]["expected"]["energyGained"] == 15.7
    assert meta["meta-gain-freeze-lv20-power20"]["expected"]["energyGained"] == 314
    assert meta["meta-max-energy-spark"]["expected"] == {
        "totalCastTimeSeconds": 0.7, "msPerEnergy": 10, "maxEnergy": 70,
    }
    assert meta["meta-max-energy-spark-frost-darts"]["expected"] == {
        "totalCastTimeSeconds": 1.5, "msPerEnergy": 10, "maxEnergy": 150,
    }
    assert meta["meta-damage-mod-gem.CastOnCriticalStrike"]["expected"] == {
        "damageMorePercent": -20, "damageMultiplier": 0.8,
    }
    assert meta["meta-damage-mod-gem.CastOnElementalAilment"]["expected"] == {
        "damageMorePercent": 0, "damageMultiplier": 1,
    }

    # Uncut gems: Spirit 13/14 boundary for Archmage, Skill lv1 includes Cyclone, Support lv3/4 boundary
    uncut = index_group(answers, "uncutGems")
    spirit13 = uncut["uncut-spirit-lv13"]["expected"]["engravableGemIds"]
    spirit14 = uncut["uncut-spirit-lv14"]["expected"]["engravableGemIds"]
    assert "gem.Archmage" not in spirit13
    assert "gem.CastOnCriticalStrike" not in spirit13
    assert "gem.CastOnElementalAilment" not in spirit13
    assert "gem.Archmage" in spirit14
    assert "gem.CastOnCriticalStrike" in spirit14
    assert "gem.CastOnElementalAilment" in spirit14
    assert len(spirit13) == 6 and len(spirit14) == 9
    assert "gem.Cyclone" in uncut["uncut-skill-lv1"]["expected"]["engravableGemIds"]
    assert "gem.Spark" in uncut["uncut-skill-lv1"]["expected"]["engravableGemIds"]
    assert "gem.Fireball" not in uncut["uncut-skill-lv1"]["expected"]["engravableGemIds"]
    assert "sup.HeavySwing" not in uncut["uncut-support-lv3"]["expected"]["engravableGemIds"]
    assert "sup.HeavySwing" in uncut["uncut-support-lv4"]["expected"]["engravableGemIds"]


def test_formula_and_rpn_helpers():
    assert p4b.pob_round(2.5) == 3
    assert p4b.pob_round(-2.5) == -2
    assert p4b.gem_stat_requirement(0, 100, False) == 0
    assert p4b.gem_stat_requirement(3, 100, False) == 9
    assert p4b.gem_stat_requirement(14, 100, False) == 28
    assert p4b.gem_stat_requirement(90, 100, False) == 157
    assert p4b.gem_stat_requirement(90, 100, True) == 0
    assert p4b.gem_stat_requirement(90, 0, False) == 0

    # RPN evaluation including Unleash's HasSeals AND NOT SupportedByUnleash
    unleash_exc = ["Triggered", "HasSeals", "SupportedByUnleash", "NOT", "AND"]
    assert p4b.does_type_expression_match(unleash_exc, {"Spell"}) is False
    assert p4b.does_type_expression_match(unleash_exc, {"Spell", "HasSeals"}) is True
    assert p4b.does_type_expression_match(unleash_exc, {"Spell", "HasSeals", "SupportedByUnleash"}) is False
    assert p4b.does_type_expression_match(unleash_exc, {"Spell", "Triggered"}) is True

    # Two-pass addSkillTypes evaluation
    active = {"skillTypes": {"Spell", "Unleashable"}, "cannotBeSupported": False}
    unleash = {
        "requireSkillTypes": ["Unleashable", "Spell", "AND"],
        "excludeSkillTypes": unleash_exc,
        "addSkillTypes": ["HasSeals", "SupportedByUnleash"],
    }
    assert p4b.evaluate_support_group(active, [unleash]) == [True]
    assert p4b.can_granted_effect_support_active_skill(unleash, {**active, "cannotBeSupported": True}) is False


@pytest.mark.skipif(not HAS_SOURCES, reason="PoB-PoE2 0.23.1 또는 PoE2 게임 표 폴더가 없습니다.")
def test_reproducibility_check_cli():
    result = run_cli("--pob", p4b.DEFAULT_POB, "--game-tables", p4b.DEFAULT_GAME_TABLES, "--check")
    assert result.returncode == 0, result.stderr

    # Also verify passing the balance directory directly works.
    balance_dir = p4b.DEFAULT_GAME_TABLES / "data/balance"
    result_balance = run_cli("--pob", p4b.DEFAULT_POB, "--game-tables", balance_dir, "--check")
    assert result_balance.returncode == 0, result_balance.stderr


@pytest.mark.skipif(not HAS_SOURCES, reason="PoB-PoE2 0.23.1 또는 PoE2 게임 표 폴더가 없습니다.")
def test_check_fails_when_artifact_differs(tmp_path):
    stale = tmp_path / "p4b.json"
    stale.write_text('{"stale": true}\n', encoding="utf-8")
    result = run_cli(
        "--pob", p4b.DEFAULT_POB, "--game-tables", p4b.DEFAULT_GAME_TABLES, "--out", stale, "--check"
    )
    assert result.returncode != 0
    assert "일치하지 않습니다" in result.stderr


def test_fails_cleanly_on_missing_sources(tmp_path):
    missing_pob = tmp_path / "no-pob"
    missing_tables = tmp_path / "no-tables"
    result = run_cli("--pob", missing_pob, "--game-tables", missing_tables)
    assert result.returncode != 0
    assert "PoB-PoE2" in result.stderr

    fake_pob = tmp_path / "pob"
    fake_pob.mkdir()
    (fake_pob / "manifest.xml").write_text('<Manifest><Version number="0.22.0"/></Manifest>', encoding="utf-8")
    fake_tables = tmp_path / "tables"
    fake_tables.mkdir()
    result_ver = run_cli("--pob", fake_pob, "--game-tables", fake_tables)
    assert result_ver.returncode != 0
    assert "0.23.1" in result_ver.stderr

    # Valid version, missing Lua modules
    (fake_pob / "manifest.xml").write_text('<Manifest><Version number="0.23.1"/></Manifest>', encoding="utf-8")
    result_missing_lua = run_cli("--pob", fake_pob, "--game-tables", fake_tables)
    assert result_missing_lua.returncode != 0
    assert "CalcTools.lua" in result_missing_lua.stderr

    # Missing game table helper check
    with pytest.raises(FileNotFoundError, match="uncutgems.datc64.json"):
        p4b.resolve_balance_file(fake_tables, p4b.UNCUT_TABLE)

    # Divergent active levelRequirement curve fails cleanly
    with pytest.raises(ValueError, match="일치하지 않습니다"):
        p4b.validate_common_active_curve(
            {(0, 3): ["gem.Spark"], (0, 4): ["gem.Fireball"]},
            expected_count=2,
        )


def test_archmage_group_hand_calculations_and_provenance():
    answers = json.loads(p4b.DEFAULT_OUT.read_bytes())
    archmage_rows = answers["archmage"]
    assert len(archmage_rows) == 20 + 10 + 8 + 6 + 5
    for entry in archmage_rows:
        refs = entry["provenance"].get("references", [])
        assert refs, f"원문 위치가 비어 있습니다: {entry['id']}"
        for item in refs:
            assert isinstance(item["file"], str) and item["file"]
            assert isinstance(item["line"], int) and item["line"] >= 1
            assert isinstance(item["endLine"], int) and item["endLine"] >= item["line"]

    arch = index_group(answers, "archmage")
    assert arch["archmage-level-1"]["expected"] == {
        "manaCostPermyriad": 800,
        "manaCostPercent": 8,
        "gainAsLightningPercentPer100MaxMana": 4,
        "spiritReservationFlat": 100,
        "dealNoDamage": True,
    }
    assert arch["archmage-level-20"]["expected"] == {
        "manaCostPermyriad": 610,
        "manaCostPercent": 6.1,
        "gainAsLightningPercentPer100MaxMana": 4,
        "spiritReservationFlat": 100,
        "dealNoDamage": True,
    }

    # Scaling: PercentStat ceil & PerStat floor
    assert arch["archmage-scaling-lv1-mana0"]["expected"]["additionalManaCostNoMult"] == 0
    assert arch["archmage-scaling-lv1-mana0"]["expected"]["gainAsLightningPercent"] == 0
    assert arch["archmage-scaling-lv1-mana99"]["expected"]["additionalManaCostNoMult"] == 8
    assert arch["archmage-scaling-lv1-mana99"]["expected"]["gainAsLightningPercent"] == 0
    assert arch["archmage-scaling-lv1-mana100"]["expected"]["additionalManaCostNoMult"] == 8
    assert arch["archmage-scaling-lv1-mana100"]["expected"]["gainAsLightningPercent"] == 4
    assert arch["archmage-scaling-lv1-mana250"]["expected"]["additionalManaCostNoMult"] == 20
    assert arch["archmage-scaling-lv1-mana250"]["expected"]["gainAsLightningPercent"] == 8
    assert arch["archmage-scaling-lv1-mana1234"]["expected"]["additionalManaCostNoMult"] == 99
    assert arch["archmage-scaling-lv1-mana1234"]["expected"]["gainAsLightningPercent"] == 48
    assert arch["archmage-scaling-lv20-mana99"]["expected"]["additionalManaCostNoMult"] == 7
    assert arch["archmage-scaling-lv20-mana100"]["expected"]["additionalManaCostNoMult"] == 7
    assert arch["archmage-scaling-lv20-mana250"]["expected"]["additionalManaCostNoMult"] == 16
    assert arch["archmage-scaling-lv20-mana1234"]["expected"]["additionalManaCostNoMult"] == 76

    # Spark cost: NoMult unaffected by Unleash (x1.5)
    assert arch["archmage-spark-cost-sparkLv1-archLv1-mana250-bare"]["expected"]["finalManaCost"] == 25
    assert arch["archmage-spark-cost-sparkLv1-archLv1-mana250-unleash"]["expected"]["finalManaCost"] == 27
    assert arch["archmage-spark-cost-sparkLv20-archLv20-mana250-bare"]["expected"]["finalManaCost"] == 72
    assert arch["archmage-spark-cost-sparkLv20-archLv20-mana250-unleash"]["expected"]["finalManaCost"] == 100

    # Spark damage: gain as extra lightning applies to Lightning base damage too
    assert arch["archmage-spark-damage-sparkLv1-mana100"]["expected"]["summedLightningMinBase"] == 1.04
    assert arch["archmage-spark-damage-sparkLv1-mana100"]["expected"]["summedLightningMaxBase"] == 10.4
    assert arch["archmage-spark-damage-sparkLv20-mana1234"]["expected"]["summedLightningMinBase"] == 16.28
    assert arch["archmage-spark-damage-sparkLv20-mana1234"]["expected"]["summedLightningMaxBase"] == 319.68
    assert arch["archmage-spark-damage-sparkLv20-mana1234"]["expected"]["pobRoundedHitLightningMin"] == 16
    assert arch["archmage-spark-damage-sparkLv20-mana1234"]["expected"]["pobRoundedHitLightningMax"] == 320

    # Negative cases
    assert arch["archmage-negative-attack-boneshatter"]["expected"]["archmageApplied"] is False
    assert arch["archmage-negative-channel-cyclone"]["expected"]["archmageApplied"] is False
    assert arch["archmage-negative-archmage-off"]["expected"]["archmageApplied"] is False
    assert arch["archmage-negative-insufficient-spirit"]["expected"]["archmageReserved"] is False
    assert arch["archmage-negative-self-no-damage"]["expected"]["dealNoDamage"] is True
    assert arch["archmage-negative-self-no-damage"]["expected"]["hitDamageTotal"] == 0


@pytest.mark.skipif(not HAS_SOURCES, reason="PoB-PoE2 0.23.1 또는 PoE2 게임 표 폴더가 없습니다.")
def test_archmage_regenerated_bytes_match_checked_in_file():
    generated = p4b.json_bytes(
        p4b.generate_answers(p4b.DEFAULT_POB, p4b.DEFAULT_GAME_TABLES), indent=2
    )
    assert generated == p4b.DEFAULT_OUT.read_bytes()
