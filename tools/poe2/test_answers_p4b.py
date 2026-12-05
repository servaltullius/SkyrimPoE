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
        "buffs",
        "uncutGems",
        "archmage",
        "spellHit",
        "supportEffect",
        "supportApplied",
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
            if group == "buffs":
                assert prov["grade"] in {"pob", "rule", "decision"}
            elif group == "metaEnergy" and "ailmentThresholdPoe" in entry["input"]:
                assert prov["grade"] == "wiki"
            elif group == "metaEnergy" and "chargeTimesSeconds" in entry["input"]:
                assert prov["grade"] == "rule"
            else:
                assert prov["grade"] in {"pob", "gameData", "project"}
            assert prov.get("references") or prov.get("decisions")
            for ref in prov.get("references", ()):
                assert isinstance(ref["file"], str) and ref["file"]
                assert isinstance(ref["line"], int) and ref["line"] >= 1
                assert isinstance(ref["endLine"], int) and ref["endLine"] >= ref["line"]

    # Case counts per group
    assert len(answers["requirements"]) == 28 * 20 + 26 * 1
    assert len(answers["supportCompatibility"]) == 26 * 28 + 2
    assert len(answers["gemFamilyConflicts"]) == 1
    assert len(answers["costs"]) == 28 * 4 + 26 + 5 * 2
    assert len(answers["spirit"]) == 12 * 2 + 1 + 3
    assert len(answers["metaEnergy"]) == 2 * 20 + 4 * 2 * 2 + 4 + 2 + 8 + 6
    assert len(answers["buffs"]) == 3 * 20 + 2 + 2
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

    # Gem family conflicts between grades
    fam = index_group(answers, "gemFamilyConflicts")["support-family-conflicts"]["expected"]
    assert fam["conflictPairs"] == [
        ["sup.Multishot1", "sup.Multishot2"], ["sup.Pierce1", "sup.Pierce2"],
        ["sup.Aftershock1", "sup.Aftershock2"], ["sup.RapidCasting1", "sup.RapidCasting2"],
        ["sup.EnduringImpact1", "sup.EnduringImpact2"],
    ]
    assert fam["hasConflicts"] is True
    assert fam["distinctFamilyCount"] == 21
    assert len(fam["familiesBySupport"]) == 26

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
    assert "gem.ChargeRegulation" in spirit14 and "gem.ChargeRegulation" not in spirit13
    assert "gem.Archmage" in spirit14
    assert "gem.CastOnCriticalStrike" in spirit14
    assert "gem.CastOnElementalAilment" in spirit14
    assert len(spirit13) == 8 and len(spirit14) == 12
    assert "gem.Cyclone" in uncut["uncut-skill-lv1"]["expected"]["engravableGemIds"]
    assert "gem.Spark" in uncut["uncut-skill-lv1"]["expected"]["engravableGemIds"]
    assert "gem.Fireball" not in uncut["uncut-skill-lv1"]["expected"]["engravableGemIds"]
    assert "sup.HeavySwing" not in uncut["uncut-support-lv3"]["expected"]["engravableGemIds"]
    assert "sup.HeavySwing" in uncut["uncut-support-lv4"]["expected"]["engravableGemIds"]


def test_p4b3_meta_energy_and_buff_hand_calculations():
    answers = json.loads(p4b.DEFAULT_OUT.read_bytes())
    meta = index_group(answers, "metaEnergy")
    critical = meta["meta-gain-ratio-crit-lv20-power20"]
    assert critical["expected"]["energyGained"] == 62.8  # 20 * 200 / 100 * 1.57
    assert critical["provenance"]["grade"] == "wiki"
    assert critical["provenance"]["url"] == "https://www.poe2wiki.net/wiki/Cast_on_Critical"
    assert 304 in critical["provenance"]["decisions"]
    assert meta["meta-gain-ratio-ignite-lv20-power1"]["expected"]["energyGained"] == 3.925
    assert meta["meta-gain-ratio-crit-lv1-power20"]["expected"]["energyGained"] == 0
    native = meta["meta-max-native-energy-mixed"]
    assert native["expected"]["maxEnergy"] == 230  # 65 + 15 + 50 + 100
    assert native["provenance"]["grade"] == "rule"

    buffs = index_group(answers, "buffs")
    assert buffs["buff-values-gem.IronWard-lv1"]["expected"] == {
        "maxStoredDamagePoe": 65, "gainsPercent": 100, "areaMorePercentPerChargePercent": 2,
    }
    assert buffs["buff-iron-ward-release-lv20"]["expected"] == {
        "damagePoe": 22886, "chargePercent": 100, "areaMultiplier": 3,
    }
    arctic = buffs["buff-values-gem.ArcticArmour-lv1"]["expected"]
    assert (arctic["stageIntervalMs"], arctic["maxStages"], arctic["cooldownSeconds"]) == (1250, 2, 0.25)
    burst = buffs["buff-arctic-armour-burst-lv20"]
    assert burst["expected"] == {"minColdDamagePoe": 505, "maxColdDamagePoe": 760}
    assert burst["provenance"]["grade"] == "decision"
    assert 306 in burst["provenance"]["decisions"]
    assert buffs["buff-values-gem.TimeOfNeed-lv20"]["expected"] == {
        "intervalMs": 8100, "lifePerActivationPoe": 628,
    }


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


def test_p4b2_spell_hit_group_hand_calculations_and_provenance():
    answers = json.loads(p4b.DEFAULT_OUT.read_bytes())
    rows = answers["spellHit"]
    assert len(rows) == 9 * 5

    for entry in rows:
        refs = entry["provenance"].get("references", [])
        assert refs, f"원문 위치가 비어 있습니다: {entry['id']}"

    sh = index_group(answers, "spellHit")

    # Fireball Projectile (statSet 1) vs Explosion (statSet 2)
    fb_proj_1 = sh["spell-hit-gem.Fireball-ss1-projectile-lv1"]["expected"]
    assert fb_proj_1 == {
        "fireDamageMin": 8,
        "fireDamageMax": 12,
        "baseCritChancePercent": 7,
        "castTimeSeconds": 1.2,
        "projectileCount": 1,
        "maxRangePoe": 120,
        "maxRangeSkyrim": 1200,
    }
    assert "baseRadiusPoe" not in fb_proj_1
    assert "isAreaDamage" not in fb_proj_1

    fb_exp_1 = sh["spell-hit-gem.Fireball-ss2-explosion-lv1"]
    assert fb_exp_1["expected"] == {
        "fireDamageMin": 8,
        "fireDamageMax": 12,
        "baseCritChancePercent": 7,
        "castTimeSeconds": 1.2,
        "projectileCount": 1,
        "isAreaDamage": True,
        "baseRadiusPoe": 17,
        "baseRadiusSkyrim": 170,
        "maxRangePoe": 120,
        "maxRangeSkyrim": 1200,
    }
    assert 284 in fb_exp_1["provenance"]["decisions"]
    assert sh["spell-hit-gem.Fireball-ss2-explosion-lv20"]["expected"]["fireDamageMin"] == 224
    assert sh["spell-hit-gem.Fireball-ss2-explosion-lv20"]["expected"]["fireDamageMax"] == 336

    # FrostBolt Projectile (statSet 1) vs Terrain Explosion (statSet 2, duplicate stat sum)
    frost_p1 = sh["spell-hit-gem.FrostBolt-ss1-projectile-lv1"]["expected"]
    assert frost_p1["coldDamageMin"] == 5 and frost_p1["coldDamageMax"] == 8
    assert frost_p1["alwaysPierce"] is True
    assert frost_p1["durationMs"] == 4000
    assert frost_p1["chillEffectMorePercent"] == 100
    assert sh["spell-hit-gem.FrostBolt-ss1-projectile-lv20"]["expected"]["chillEffectMorePercent"] == 195

    frost_e1 = sh["spell-hit-gem.FrostBolt-ss2-explosion-lv1"]["expected"]
    assert frost_e1["coldDamageMin"] == 9 and frost_e1["coldDamageMax"] == 13
    assert frost_e1["isAreaDamage"] is True
    assert frost_e1["baseRadiusPoe"] == 24 and frost_e1["baseRadiusSkyrim"] == 240
    assert "alwaysPierce" not in frost_e1
    assert sh["spell-hit-gem.FrostBolt-ss2-explosion-lv20"]["expected"]["coldDamageMin"] == 230
    assert sh["spell-hit-gem.FrostBolt-ss2-explosion-lv20"]["expected"]["coldDamageMax"] == 344

    # FrostDarts Projectile (statSet 1) & Ice Chunk Mortar (statSet 3)
    fd_p1 = sh["spell-hit-gem.FrostDarts-ss1-projectile-lv1"]["expected"]
    assert fd_p1["coldDamageMin"] == 2 and fd_p1["coldDamageMax"] == 3
    assert fd_p1["projectileCount"] == 3
    assert fd_p1["neverFreezeOrChill"] is True
    assert fd_p1["baseCritChancePercent"] == 13

    fd_c1 = sh["spell-hit-gem.FrostDarts-ss3-ice-chunk-lv1"]
    assert fd_c1["expected"] == {
        "coldDamageMin": 2,
        "coldDamageMax": 3,
        "baseCritChancePercent": 13,
        "castTimeSeconds": 0.8,
        "projectileCount": 2,
        "isAreaDamage": True,
        "baseRadiusPoe": 8,
        "baseRadiusSkyrim": 80,
        "mortarMinDistancePoe": 5,
        "mortarMinDistanceSkyrim": 50,
        "mortarMaxDistancePoe": 17,
        "mortarMaxDistanceSkyrim": 170,
        "neverFreezeOrChill": True,
        "randomProjectileDirection": True,
        "numberOfProjectilesCannotBeModified": True,
    }
    assert fd_c1["provenance"]["grade"] == "gameData"
    assert fd_c1["provenance"].get("note")

    # BallLightning
    bl_1 = sh["spell-hit-gem.BallLightning-ss1-ball-lightning-lv1"]["expected"]
    assert bl_1["lightningDamageMin"] == 1 and bl_1["lightningDamageMax"] == 4
    assert bl_1["baseRadiusPoe"] == 18 and bl_1["baseRadiusSkyrim"] == 180
    assert bl_1["hitFrequencyMs"] == 200
    assert bl_1["shockChanceMorePercent"] == 375
    assert sh["spell-hit-gem.BallLightning-ss1-ball-lightning-lv20"]["expected"]["lightningDamageMax"] == 105

    # Arc chains scaling across levels 1, 5, 10, 15, 20
    assert [sh[f"spell-hit-gem.Arc-ss1-arc-lv{lv}"]["expected"]["chainCount"] for lv in (1, 5, 10, 15, 20)] == [
        5, 6, 7, 8, 9,
    ]
    assert sh["spell-hit-gem.Arc-ss1-arc-lv1"]["expected"]["lightningDamageMax"] == 13
    assert sh["spell-hit-gem.Arc-ss1-arc-lv20"]["expected"]["lightningDamageMin"] == 20
    assert sh["spell-hit-gem.Arc-ss1-arc-lv20"]["expected"]["lightningDamageMax"] == 386
    assert sh["spell-hit-gem.Arc-ss1-arc-lv1"]["expected"]["shockEffectIncreasedPercent"] == 50

    # IceNova (not a projectile, knockback + freeze/chill + AoE)
    in_1 = sh["spell-hit-gem.IceNova-ss1-ice-nova-lv1"]["expected"]
    assert "projectileCount" not in in_1
    assert in_1["baseRadiusPoe"] == 32 and in_1["baseRadiusSkyrim"] == 320
    assert in_1["durationMs"] == 8000
    assert in_1["globalKnockback"] is True
    assert in_1["knockbackMorePercentAtMinDistance"] == 50
    assert in_1["knockbackMorePercentAtMaxDistance"] == -90
    assert in_1["knockbackDistanceLimitPoe"] == 20 and in_1["knockbackDistanceLimitSkyrim"] == 200
    assert sh["spell-hit-gem.IceNova-ss1-ice-nova-lv20"]["expected"]["freezeBuildupMorePercent"] == 157


def test_p4b2_support_effect_group_hand_calculations_and_provenance():
    answers = json.loads(p4b.DEFAULT_OUT.read_bytes())
    rows = answers["supportEffect"]
    assert len(rows) == 14

    for entry in rows:
        assert entry["provenance"]["grade"] == "pob"
        assert entry["provenance"].get("references")
        # Cost multipliers belong in costs, not repeated here
        assert "costMultiplier" not in entry["expected"]
        assert "manaMultiplierPercent" not in entry["expected"]

    se = index_group(answers, "supportEffect")
    assert se["support-effect-sup.Fork-lv1"]["expected"] == {
        "projectilesFork": True,
        "forkedProjectileDamageMorePercent": -30,
        "forkedProjectileDamageMultiplier": 0.7,
    }
    assert se["support-effect-sup.Chain1-lv1"]["expected"] == {
        "additionalChains": 1,
        "hitDamageMorePercent": -30,
        "hitDamageMultiplier": 0.7,
    }
    assert se["support-effect-sup.Pierce1-lv1"]["expected"] == {
        "pierceChancePercent": 100,
        "pierceCount": 1,
        "piercedEnemyDamageMorePercent": -20,
        "piercedEnemyDamageMultiplier": 0.8,
    }
    assert se["support-effect-sup.Multishot1-lv1"]["expected"] == {
        "additionalProjectiles": 2,
        "damageMorePercent": -35,
        "damageMultiplier": 0.65,
        "skillSpeedMorePercent": -20,
        "skillSpeedMultiplier": 0.8,
    }
    assert se["support-effect-sup.SpellEcho-lv1"]["expected"] == {
        "echoCascades": 1,
        "echoedAreaOfEffectIncreasedPercent": 40,
        "castSpeedMorePercent": -30,
        "castSpeedMultiplier": 0.7,
    }
    assert se["support-effect-sup.Unleash-lv1"]["expected"] == {
        "isSealedSkill": True,
        "maxSeals": 2,
        "sealGainIntervalPercentOfCastTime": 200,
        "repeatsPerBrokenSeal": 1,
        "repeatUseDamageMorePercent": -50,
        "repeatUseDamageMultiplier": 0.5,
    }
    assert se["support-effect-sup.ControlledDestruction-lv1"]["expected"] == {
        "cannotCrit": True,
        "spellHitDamageMorePercent": 25,
        "spellHitDamageMultiplier": 1.25,
    }
    assert se["support-effect-sup.MagnifiedArea1-lv1"]["expected"] == {
        "areaOfEffectIncreasedPercent": 35,
        "areaDamageMorePercent": 0,
        "areaDamageMultiplier": 1,
    }
    assert se["support-effect-sup.ConcentratedArea-lv1"]["expected"] == {
        "areaOfEffectMorePercent": -50,
        "areaOfEffectMultiplier": 0.5,
        "areaDamageMorePercent": 30,
        "areaDamageMultiplier": 1.3,
    }
    assert se["support-effect-sup.PinpointCritical-lv1"]["expected"] == {
        "critChanceMorePercent": 60,
        "critChanceMultiplier": 1.6,
        "critDamageBonusMorePercent": -30,
        "critDamageBonusMultiplier": 0.7,
    }
    assert se["support-effect-sup.FirePenetration1-lv1"]["expected"] == {"firePenetrationPercent": 30}
    assert se["support-effect-sup.ColdPenetration-lv1"]["expected"] == {"coldPenetrationPercent": 30}
    assert se["support-effect-sup.LightningPenetration-lv1"]["expected"] == {"lightningPenetrationPercent": 30}
    assert se["support-effect-sup.RapidCasting1-lv1"]["expected"] == {"castSpeedIncreasedPercent": 15}


def test_p4b2_support_applied_compatibility_and_hand_calculations():
    answers = json.loads(p4b.DEFAULT_OUT.read_bytes())
    rows = answers["supportApplied"]
    assert len(rows) == 27

    compat = index_group(answers, "supportCompatibility")
    families_by_sup = index_group(answers, "gemFamilyConflicts")["support-family-conflicts"]["expected"][
        "familiesBySupport"
    ]

    # Every supportApplied combo must be compatible and free of gemFamily conflicts.
    for entry in rows:
        active_id = entry["input"]["activeId"]
        support_ids = entry["input"]["supportIds"]
        assert support_ids, f"보조가 비어 있습니다: {entry['id']}"
        seen_families: set[str] = set()
        for sid in support_ids:
            compat_key = f"compat-{sid}-{active_id}"
            assert compat[compat_key]["expected"]["compatible"] is True, (
                f"호환되지 않는 조합이 supportApplied에 포함됨: {entry['id']} ({sid} -> {active_id})"
            )
            fam = families_by_sup[sid]
            assert fam not in seen_families, f"같은 계열 보조 중복: {entry['id']} ({fam})"
            seen_families.add(fam)
        assert entry["provenance"].get("references")

    sa = index_group(answers, "supportApplied")

    # MagnifiedArea1 + ConcentratedArea combined (PoB calcRadius & round(round(inc*more,10),2))
    fb_aoe = sa["support-applied-fireball-explosion-magnified-concentrated-lv20"]["expected"]
    assert fb_aoe["exactAreaOfEffectMod"] == 0.675
    assert fb_aoe["areaOfEffectMod"] == 0.68
    assert fb_aoe["radiusPoe"] == 13 and fb_aoe["radiusSkyrim"] == 130
    assert fb_aoe["damageMoreMultiplier"] == 1.3
    assert fb_aoe["pobRoundedFireDamageMin"] == 291 and fb_aoe["pobRoundedFireDamageMax"] == 437

    in_aoe = sa["support-applied-ice-nova-magnified-concentrated-lv20"]["expected"]
    assert in_aoe["areaOfEffectMod"] == 0.68
    assert in_aoe["radiusPoe"] == 26 and in_aoe["radiusSkyrim"] == 260

    # ConcentratedArea applies only to Area damage (Fireball Explosion yes, Projectile no)
    assert sa["support-applied-fireball-projectile-concentrated-area-lv20"]["expected"]["damageMoreMultiplier"] == 1
    # 결정 289: 서리 화살 투사체는 is_area_damage가 없어도 baseFlags.area라 ModFlag.Area(PoB CalcActiveSkill skillFlags.area).
    fbolt_ca = sa["support-applied-frost-bolt-projectile-concentrated-area-lv20"]
    assert fbolt_ca["expected"]["damageMoreMultiplier"] == 1.3
    assert fbolt_ca["expected"]["baseColdDamageMin"] == 144 and fbolt_ca["expected"]["baseColdDamageMax"] == 216
    assert fbolt_ca["expected"]["coldDamageMin"] == 187.2 and fbolt_ca["expected"]["coldDamageMax"] == 280.8
    assert fbolt_ca["expected"]["pobRoundedColdDamageMin"] == 187 and fbolt_ca["expected"]["pobRoundedColdDamageMax"] == 281
    area_refs = [r for r in fbolt_ca["provenance"]["references"]
                 if r["file"] == "Modules/CalcActiveSkill.lua" and r.get("endLine") == r["line"] + 1]
    assert area_refs, "서리 화살 범위 판정의 근거(skillFlags.area → ModFlag.Area) 참조가 없습니다"
    fbolt_hit = index_group(answers, "spellHit")["spell-hit-gem.FrostBolt-ss1-projectile-lv1"]
    assert fbolt_hit["expected"]["isAreaDamage"] is True
    assert any(r in fbolt_hit["provenance"]["references"] for r in area_refs)
    if p4b.DEFAULT_POB.is_dir():
        calc_active = (p4b.DEFAULT_POB / "Modules/CalcActiveSkill.lua").read_text(encoding="utf-8").splitlines()
        line = area_refs[0]["line"]
        assert calc_active[line - 1].strip() == "if skillFlags.area then"
        assert "ModFlag.Area" in calc_active[line]
    fb_cc = sa["support-applied-fireball-explosion-concentrated-controlled-destruction-lv20"]["expected"]
    assert fb_cc["radiusPoe"] == 11 and fb_cc["radiusSkyrim"] == 110
    assert fb_cc["exactDamageMoreMultiplier"] == 1.625
    assert fb_cc["damageMoreMultiplier"] == 1.63
    assert fb_cc["cannotCrit"] is True

    # Fork, Chain1, Pierce1, Multishot1
    assert sa["support-applied-fireball-projectile-fork-lv20"]["expected"]["projectilesFork"] is True
    assert sa["support-applied-fireball-projectile-fork-lv20"]["expected"]["forkedProjectileDamageMultiplier"] == 0.7
    assert sa["support-applied-arc-chain-lv20"]["expected"]["chainCount"] == 10
    assert sa["support-applied-arc-chain-lv20"]["expected"]["damageMoreMultiplier"] == 0.7
    assert sa["support-applied-fireball-projectile-chain-lv20"]["expected"]["chainCount"] == 1
    assert sa["support-applied-frost-darts-projectile-pierce-lv20"]["expected"]["pierceCount"] == 1
    assert sa["support-applied-frost-darts-projectile-pierce-lv20"]["expected"]["piercedEnemyDamageMultiplier"] == 0.8
    assert sa["support-applied-frost-bolt-projectile-pierce-lv20"]["expected"]["alwaysPierce"] is True
    assert sa["support-applied-frost-bolt-projectile-pierce-lv20"]["expected"]["pierceCount"] == 100
    assert sa["support-applied-frost-darts-projectile-multishot-lv20"]["expected"]["projectileCount"] == 5
    assert sa["support-applied-frost-darts-projectile-multishot-lv20"]["expected"]["castTimeSeconds"] == 1
    assert sa["support-applied-frost-darts-ice-chunk-multishot-lv20"]["expected"]["projectileCount"] == 2
    assert sa["support-applied-frost-darts-ice-chunk-multishot-lv20"]["provenance"]["grade"] == "gameData"

    # Multi-MORE damage + cast time exactness
    fb_mc = sa["support-applied-fireball-projectile-multishot-controlled-destruction-lv20"]["expected"]
    assert fb_mc["projectileCount"] == 3
    assert fb_mc["castTimeSeconds"] == 1.5
    assert fb_mc["exactDamageMoreMultiplier"] == 0.8125
    assert fb_mc["damageMoreMultiplier"] == 0.81

    # Spell Echo on IceNova (Cascadable)
    echo = sa["support-applied-ice-nova-spell-echo-lv20"]["expected"]
    assert echo["echoCascades"] == 1 and echo["totalRepeats"] == 2
    assert echo["radiusPoe"] == 32 and echo["radiusSkyrim"] == 320
    assert echo["echoedRadiusPoe"] == 37 and echo["echoedRadiusSkyrim"] == 370
    assert echo["castSpeedMod"] == 0.7
    assert echo["castTimeSeconds"] == pytest.approx(1.0 / 0.7, abs=1e-9)

    echo_rc = sa["support-applied-ice-nova-spell-echo-rapid-casting-lv20"]["expected"]
    assert echo_rc["exactCastSpeedMod"] == 0.805
    assert echo_rc["castSpeedMod"] == 0.81

    # Unleash
    arc_u = sa["support-applied-arc-unleash-lv20"]["expected"]
    assert arc_u["isSealedSkill"] is True and arc_u["maxSeals"] == 2
    assert arc_u["sealGainIntervalSeconds"] == 2.2
    assert arc_u["timeToMaxSealsSeconds"] == 4.4
    assert arc_u["repeatLightningDamageMin"] == 10 and arc_u["repeatLightningDamageMax"] == 193

    # 봉인 간격은 기본 시전 시간 기준(PoB CalcOffence.lua:1142 grantedEffect.castTime): 빠른 시전이 시전 시간만 줄이고 간격은 그대로.
    fb_u = sa["support-applied-fireball-projectile-unleash-lv20"]["expected"]
    fb_ur = sa["support-applied-fireball-projectile-unleash-rapid-casting-lv20"]["expected"]
    assert fb_ur["castSpeedMod"] == 1.15
    assert fb_ur["castTimeSeconds"] == pytest.approx(1.2 / 1.15, abs=1e-12)
    assert fb_ur["sealGainIntervalSeconds"] == fb_u["sealGainIntervalSeconds"] == 2.4
    assert fb_ur["timeToMaxSealsSeconds"] == fb_u["timeToMaxSealsSeconds"] == 4.8

    # Pinpoint Critical & Penetration & Rapid Casting
    pc = sa["support-applied-frost-darts-projectile-pinpoint-critical-lv20"]["expected"]
    assert pc["effectiveCritChancePercent"] == 20.8
    assert pc["effectiveCritDamageBonusPercent"] == 70
    assert pc["effectiveCritMultiplier"] == 1.7

    for key, pen_field in (
        ("support-applied-fireball-projectile-fire-penetration-lv20", "firePenetrationPercent"),
        ("support-applied-frost-bolt-projectile-cold-penetration-lv20", "coldPenetrationPercent"),
        ("support-applied-arc-lightning-penetration-lv20", "lightningPenetrationPercent"),
    ):
        pen_exp = sa[key]["expected"]
        assert pen_exp[pen_field] == 30
        assert pen_exp["effectiveEnemyResistAt50"] == 20
        assert pen_exp["effectiveEnemyResistAt20"] == 0
        assert pen_exp["effectiveEnemyResistAt0"] == 0

    assert sa["support-applied-ball-lightning-rapid-casting-lv20"]["expected"]["castSpeedMod"] == 1.15
    assert sa["support-applied-fireball-projectile-rapid-casting-multishot-lv20"]["expected"]["castSpeedMod"] == 0.92


def test_p4b2_formula_helpers():
    assert p4b.pob_round_dec(0.675, 2) == 0.68
    assert p4b.pob_round_dec(0.8125, 2) == 0.81
    assert p4b.pob_round_dec(1.625, 2) == 1.63
    assert p4b.pob_calc_radius(17, 0.68) == 13
    assert p4b.pob_calc_radius(32, 1.35) == 37
    assert p4b.pob_calc_radius(32, 1.40) == 37
    assert p4b.pob_calc_radius(18, 0.50) == 12
    assert p4b.pob_penetration_effective_resist(50, 30) == 20
    assert p4b.pob_penetration_effective_resist(20, 30) == 0
    assert p4b.pob_penetration_effective_resist(0, 30) == 0


@pytest.mark.skipif(not HAS_SOURCES, reason="PoB-PoE2 0.23.1 또는 PoE2 게임 표 폴더가 없습니다.")
def test_p4b2_double_regeneration_is_byte_deterministic(tmp_path):
    out1 = tmp_path / "run1.json"
    out2 = tmp_path / "run2.json"
    r1 = run_cli("--pob", p4b.DEFAULT_POB, "--game-tables", p4b.DEFAULT_GAME_TABLES, "--out", out1)
    r2 = run_cli("--pob", p4b.DEFAULT_POB, "--game-tables", p4b.DEFAULT_GAME_TABLES, "--out", out2)
    assert r1.returncode == 0, r1.stderr
    assert r2.returncode == 0, r2.stderr
    b1 = out1.read_bytes()
    b2 = out2.read_bytes()
    assert b1 == b2
    assert b1 == p4b.DEFAULT_OUT.read_bytes()
