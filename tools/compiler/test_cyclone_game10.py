"""Verify the offline Cyclone fixture against the pinned 1.0 client tables."""

from copy import deepcopy

import pytest

import cyclone_game10 as cyclone


@pytest.fixture(scope="module")
def source():
    game, extra = cyclone.review.DEFAULT_GAME, cyclone.review.DEFAULT_EXTRA
    if not (game / "extract-manifest.json").is_file() or not extra.is_dir():
        pytest.skip("Local 1.0 client snapshots unavailable")
    return cyclone.review.read_indexed_tables(game, extra)[0]


def test_client_cyclone_rate_and_stance_evidence(source):
    fixture = cyclone.build_cyclone_trial()
    assert fixture["playable"] is False and fixture["secondsPerCostUnit"] == 60
    assert fixture["costType"] == "ManaPerMinute"
    costs = fixture["costPerMinuteByLevel"]
    assert set(costs) == {str(level) for level in range(1, 41)}
    assert (costs["1"], costs["20"], costs["40"]) == (438, 2957, 11528)
    assert all(type(value) is int for value in costs.values())
    assert fixture["rawAttackTimingByLevel"]["20"] == {"attackTime": 0, "attackSpeedMultiplier": 230}

    first, second = fixture["activeSkillRows"]
    assert (first["id"], first["weaponRequirement"]) == ("cyclone", "Dual or Two Hand Swords")
    assert (second["id"], second["weaponRequirement"]) == ("cyclone_channelled", "Any Axe")
    assert first["effectBackReference"] == second["effectBackReference"] == "CyclonePlayer"
    sets = fixture["statSets"]
    assert [(stats["label"], stats["rawBaseMultiplierByLevel"]["1"], stats["rawBaseMultiplierByLevel"]["20"])
            for stats in sets.values()] == [(None, -7700, -2800), ("SandEnhanced", -9000, -6900),
                                            ("BloodEnhanced", -3000, 11800)]
    assert all(stats["rawBaseMultiplierByLevel"].keys() == costs.keys() for stats in sets.values())
    assert "attack_speed_modifiers_apply_to_over_time_cost" in sets["CyclonePlayer"]["implicitStats"]
    assert sets["CycloneSandPlayer"]["constantStats"]["sand_disk_hit_frequency_ms"] == 150
    assert sets["CycloneBloodPlayer"]["constantStats"]["cyclone_blood_coating_wave_frequency_ms"] == 620


def test_rejects_misaligned_cost_unit_and_missing_cost_level(source):
    effect = cyclone.anchored_effect(source)
    wrong_units = [dict(row, Divisor=1) if row["Id"] == "ManaPerMinute" else row for row in source["costtypes"]]
    with pytest.raises(ValueError, match="mana cost unit"):
        cyclone.cost_evidence({**source, "costtypes": wrong_units}, effect)

    missing_level = [row for row in source["grantedeffectsperlevel"]
                     if (row["GrantedEffect"] or {}).get("Id") != "CyclonePlayer" or row["Level"] != 2]
    with pytest.raises(ValueError, match="Missing intermediate Cyclone cost levels"):
        cyclone.cost_evidence({**source, "grantedeffectsperlevel": missing_level}, effect)


def test_uses_forward_effect_links_and_rejects_an_unowned_stance(source):
    modified = deepcopy(cyclone.anchored_effect(source))
    modified["ActiveSkill"]["Id"] = "cyclone_channelled"
    effects = [modified if row["Id"] == "CyclonePlayer" else row for row in source["grantedeffects"]]
    with pytest.raises(ValueError, match="active skill or stance links"):
        cyclone.anchored_effect({**source, "grantedeffects": effects})

    rows = [dict(row, GrantedEffects={"Ids": ["CycloneRogueExile"]})
            if (row["StatSet"] or {}).get("Id") == "CycloneSandPlayer" and row["GemLevel"] == 20 else row
            for row in source["grantedeffectstatsetsperlevel"]]
    with pytest.raises(ValueError, match="CycloneSandPlayer/20"):
        cyclone.stance_evidence({**source, "grantedeffectstatsetsperlevel": rows}, {str(i) for i in range(1, 41)})
