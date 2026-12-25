"""Offline checks for the client-first 1.0 gem review."""

import hashlib
import json
import subprocess

import pytest

import preview_gems_poe2 as review


@pytest.fixture(scope="module")
def client_report():
    if not (review.DEFAULT_GAME / "extract-manifest.json").is_file() or not review.DEFAULT_EXTRA.is_dir():
        pytest.skip("Local client snapshots unavailable")
    return review.build_client_review()


def test_client_gem_identity_keeps_distinct_item_ids_for_shared_effect(client_report):
    assert client_report["playable"] is False
    assert client_report["pobComparison"] is None
    rows = client_report["gems"]
    assert set(rows) == set(review.read(review.gems.PACK_PATH)["gems"])
    assert len({row["clientIdentity"]["gameId"] for row in rows.values()}) == len(rows) == 54
    assert client_report["summary"]["changedIdentity"] == [
        "gem.Cyclone", "sup.ColdPenetration", "sup.FirePenetration1", "sup.LightningPenetration",
    ]
    for element, suffix in (("Fire", "1"), ("Cold", ""), ("Lightning", "")):
        row = rows[f"sup.{element}Penetration{suffix}"]
        assert row["clientIdentity"] == {
            "gameId": f"Metadata/Items/Gems/SupportGem{element}Penetration",
            "variantId": "ElementalPenetrationSupport",
            "grantedEffectId": "SupportElementalPenetrationPlayer",
        }
        effect = row["effects"]["SupportElementalPenetrationPlayer"]
        assert effect["allowedSkillTypes"] == ["Hit"]
        assert {"fire", "cold", "lightning"} <= set(row["gemTags"])
    assert set(rows["gem.CastOnCriticalStrike"]["effects"]) == {
        "MetaCastOnCritPlayer", "SupportMetaCastOnCritPlayer",
    }


def test_client_cyclone_uses_forward_reference_and_keeps_second_row(client_report):
    case = client_report["cases"]["cyclone"]
    sword, axe = case["activeSkillRows"]
    assert sword["id"] == "cyclone" and sword["weaponRequirement"] == "Dual or Two Hand Swords"
    assert axe["id"] == "cyclone_channelled" and axe["weaponRequirement"] == "Any Axe"
    assert sword["effectBackReference"] == axe["effectBackReference"] == "CyclonePlayer"
    assert "InteractsWithElementalGround" in sword["skillTypes"] and "InteractsWithElementalGround" not in axe["skillTypes"]
    stats = case["statSets"]
    assert {key: row["rawBaseMultiplier"] for key, row in stats.items()} == {
        "CyclonePlayer": {1: -7700, 20: -2800},
        "CycloneSandPlayer": {1: -9000, 20: -6900},
        "CycloneBloodPlayer": {1: -3000, 20: 11800},
    }
    base = stats["CyclonePlayer"]["constantStats"]
    sand = stats["CycloneSandPlayer"]["constantStats"]
    blood = stats["CycloneBloodPlayer"]["constantStats"]
    assert [row["value"] for row in base] == [-40, 6000, 333, 135, 1, -35, 50, 600]
    assert {"id": "cyclone_sand_coating_disk_frequency_ms", "value": 333} in base
    assert {"id": "sand_disk_hit_frequency_ms", "value": 150} in sand
    assert {"id": "cyclone_blood_coating_wave_frequency_ms", "value": 620} in blood
    assert case["costTypes"]["ManaPerMinute"]["Divisor"] == 60
    costs = client_report["gems"]["gem.Cyclone"]["effects"]["CyclonePlayer"]["costLevels"]
    assert costs[1]["cost"] == {"ManaPerMinute": 438}
    assert costs[20]["cost"] == {"ManaPerMinute": 2957}


def test_client_cost_evidence_does_not_assume_modifier_order(client_report):
    archmage = client_report["cases"]["archmage"]
    assert (archmage["additionalManaPerMyriadByLevel"][1], archmage["additionalManaPerMyriadByLevel"][20]) == (800, 610)
    assert "support multiplier order" in archmage["unverified"]
    effects = client_report["gems"]
    spark = effects["gem.Spark"]["effects"]["SparkPlayer"]
    unleash = effects["sup.Unleash"]["effects"]["SupportUnleashPlayer"]
    assert (spark["costLevels"][1]["cost"], spark["costLevels"][20]["cost"]) == ({"Mana": 5}, {"Mana": 56})
    assert unleash["costLevels"][1]["costMultiplierPercent"] == 150
    assert spark["activeSkillTypeChangesFromPlayable"] == {
        "added": ["ConsumesInfusion", "Hit"], "removed": ["Damage", "Mineable", "Trappable"],
    }
    assert client_report["summary"]["changedCostRows"] == ["gem.Cyclone"]
    assert client_report["summary"]["zeroOnlyCostShapeChanges"] == ["gem.IronWard"]
    assert client_report["summary"]["costLevelCoverageChanges"] == {
        "clientOnlyLevels": ["gem.Cyclone", "sup.PinpointCritical"],
        "packOnlyLevels": [],
    }
    assert effects["gem.Cyclone"]["effects"]["CyclonePlayer"]["costLevelCoverageFromPlayable"] == {
        "clientOnlyLevels": list(range(21, 41)), "packOnlyLevels": [],
    }
    assert effects["sup.PinpointCritical"]["effects"]["SupportPinpointCriticalPlayer"][
        "costLevelCoverageFromPlayable"] == {"clientOnlyLevels": [2, 3], "packOnlyLevels": []}


def test_cost_coverage_keeps_missing_levels_even_when_overlap_is_equal():
    row = {"cost": {"Mana": 5}, "costMultiplierPercent": 100,
           "reservation": 0, "reservationMultiplierPercent": 100}
    costs = {1: row, 3: row}
    packed = {"levels": {"1": {"cost": {"Mana": 5}}, "2": {"cost": {"Mana": 7}}}}
    assert review.costs_against_pack(costs, packed) == {
        "changes": {}, "zeroOnlyCostShapeChanges": [], "clientOnlyLevels": [3], "packOnlyLevels": [2],
    }


def test_optional_pob_compares_against_frozen_client_rows(client_report):
    if not (review.POB_026.parent / "manifest.xml").is_file():
        pytest.skip("Local PoB 0.26.0 checkout unavailable")
    result = review.compare_pob_026(client_report["gems"], review.POB_026)
    assert all(r["identityMatches"] for r in result["gems"].values())
    costs = result["gems"]["gem.Cyclone"]["effectCosts"]["CyclonePlayer"]
    assert costs == {"changes": {}, "pobOnlyLevels": [], "clientOnlyLevels": []}
    assert result["archmageCostMapping"] == "ManaCostBase"
    assert result["ballLightningGroundFakeHit"] is True


def test_rejects_tampered_table_duplicate_level_and_misaligned_cost_column(tmp_path):
    path = tmp_path / "rows.json"
    path.write_bytes(b'[]')
    expected = hashlib.sha256(b'[]').hexdigest()
    assert review.checked_rows(tmp_path, path.name, expected) == []
    path.write_bytes(b'[{}]')
    with pytest.raises(ValueError, match="Unverified game input"):
        review.checked_rows(tmp_path, path.name, expected)
    level = {"GrantedEffect": {"Id": "Test"}, "Level": 1, "CostAmounts": [3]}
    with pytest.raises(ValueError, match="Duplicate client level"):
        review.index_levels([level, level], "GrantedEffect", "Level", {"Test"})
    with pytest.raises(ValueError, match="Invalid client cost columns"):
        review.client_costs({"Id": "Test", "CostTypes": {"Ids": ["Mana", "Life"]}}, {1: level})

def test_primary_support_types_in_native_runtime(client_report, tmp_path, cpp_tests):
    # The 0.5 runtime currently implements the explosion as burning damage.
    # A successful type check alone must not enable the new combinations.
    ash = client_report["cases"]["heraldOfAsh"]
    assert "base_deal_no_damage" in ash["activationImplicitStats"]
    assert "always_ignite" in ash["explosionImplicitStats"]
    damage = ash["overkillAsFireAttackPercentByLevel"]
    assert (damage[1], damage[20]) == (30, 49)
    source = tmp_path / "client-gems.json"
    source.write_text(json.dumps(client_report), encoding="utf-8")
    command = [cpp_tests, "--compare-support-types", source]
    result = json.loads(subprocess.check_output(command))
    assert result == {
        "playable": False, "pairs": 26 * 28, "removed": [],
        "added": [["sup." + key, "gem.HeraldOfAsh"] for key in (
            "ColdPenetration", "EnduringImpact1", "EnduringImpact2", "FirePenetration1",
            "LightningPenetration", "PinpointCritical", "Poison1")],
    }
    changed = json.loads(source.read_bytes())
    changed["gems"]["gem.HeraldOfAsh"]["playableIdentity"]["variantId"] = "WrongGem"
    source.write_text(json.dumps(changed), encoding="utf-8")
    rejected = subprocess.run(command, capture_output=True)
    assert rejected.returncode == 1 and b"previous.at(field)" in rejected.stderr


def test_client_stat_evidence_is_scoped_to_the_same_effect(client_report):
    evidence = client_report["requiredStatEvidence"]
    assert evidence["summary"] == {"directKey": 200, "derivedFlag": 53, "noDirectKey": 18}
    rows = evidence["records"]
    assert len(rows) == 271
    assert any(r["contentId"] == "gem.Spark" and r["key"] == "base_spell_cast_time_ms"
               and r["clientStatSets"] == {"SparkColdInfusedPlayer": ["constant"]} for r in rows)
    assert len({r["contentId"] for r in rows if r["status"] == "noDirectKey"}) == 12
    assert any(r["contentId"] == "gem.Spark" and r["key"] == "spell_minimum_base_lightning_damage"
               and r["clientStatSets"] == {"SparkPlayer": ["FloatStats"], "SparkColdInfusedPlayer": ["FloatStats"]} for r in rows)
    assert any(r["contentId"] == "gem.HeraldOfAsh" and r["key"] == "base_skill_effect_duration"
               and r["status"] == "noDirectKey" for r in rows)
    sets = evidence["clientStatSets"]
    assert sets["SupportChainPlayer"]["constants"]["support_chain_hit_damage_+%_final_after_chaining"] == -30
    assert sets["SupportElementalPenetrationPlayer"]["constants"] == {"base_penetrate_elemental_resistances_%": 30}
    assert sets["SupportBrutalityPlayer"]["constants"]["non_skill_base_all_damage_%_to_gain_as_physical"] == 25


def test_cost_shape_ignores_only_zero_amounts():
    delta = {"cost": {"playable": {"Mana": 5}, "client": {"Mana": 5, "Life": 0}}}
    assert review.zero_only_cost_delta(delta)
    delta["cost"]["client"]["Mana"] = 6
    assert not review.zero_only_cost_delta(delta)
