"""The offline gem trial only applies verified values the Skyrim schema can read."""

from copy import deepcopy
import hashlib
import json
import re
from pathlib import Path

import pytest

import compile_gems_game10 as compiler
from client_version import CLIENT_VERSION


@pytest.fixture(scope="module")
def candidate():
    review = compiler.review
    if not (review.DEFAULT_GAME / "extract-manifest.json").is_file() or not review.DEFAULT_EXTRA.is_dir():
        pytest.skip("Local 1.0 client snapshots unavailable")
    return compiler.build_trial()


def stats(gem, level):
    effect = gem["effects"][0]
    stat_set = effect["statSets"][0]
    return dict(zip(stat_set["stats"], stat_set["levels"][str(level)]["values"]))


def test_trial_metadata_ids_and_deferred_effects(candidate):
    source = compiler.review.gems.PACK_PATH
    baseline = compiler.review.read(source)
    meta = candidate["meta"]
    assert (meta["gameVersion"], meta["clientVersion"], meta["playable"]) == ("1.0-preview", CLIENT_VERSION, False)
    assert meta["baselinePackSha256"] == hashlib.sha256(source.read_bytes()).hexdigest()
    before, after = baseline["gems"], candidate["gems"]
    added = {"gem.RainOfArrows", "gem.HailstormRounds", "gem.SiphonElements", "gem.Snap",
             "gem.WarBanner", "gem.SnipersMark", "gem.SoulOffering", "gem.FragmentationRounds"}
    added.update(compiler.batch_game10.CONTENT_IDS)
    added.update(compiler.popular_game10.CATALOG)
    assert before.keys() | added == after.keys() and len(after) == 143
    assert meta["trialAddedGems"] == sorted(added)
    assert {k for k in before if before[k] != after[k]} | added == set(meta["trialApplied"])
    # Every active gem has its client quality; the infusion and quality help reach the rest.
    assert {key for key in after if key.startswith("gem.")} <= set(meta["trialApplied"])
    for key in ("gem.Archmage", "gem.PoisonBurstArrow", "sup.PinpointCritical"):
        assert {k: v for k, v in after[key].items() if k != "qualityHelpKo"} == before[key]
        assert key in meta["trialDeferred"]
    for key in ("gem.Arc", "gem.BallLightning", "gem.Fireball"):
        if key != "gem.Fireball":  # the client raises the damage of its burst and bolts with the first set
            assert before[key]["effects"][0]["statSets"][1:] == after[key]["effects"][0]["statSets"][1:]
        assert before[key]["effects"][0]["levels"] == after[key]["effects"][0]["levels"]


def test_help_mentions_infusions_only_where_the_client_spell_consumes_one(candidate):
    baseline = compiler.review.read(compiler.review.gems.PACK_PATH)["gems"]
    consumes = {key for key, gem in baseline.items()
                if any("nfus" in json.dumps([s.get("constantStats", []), s["stats"]]) for e in gem["effects"] for s in e["statSets"])}
    assert consumes | {"gem.Spark"} == compiler.INFUSION_HELP.keys()  # Spark only names it in the stat set condition
    for key, text in compiler.INFUSION_HELP.items():
        assert candidate["gems"][key]["helpKo"] == baseline[key]["helpKo"] + text
        assert baseline[key]["nameKo"] in candidate["gems"]["gem.SiphonElements"]["helpKo"]


def test_plague_spreads_each_poison_to_the_client_number_of_enemies(candidate):
    before = compiler.review.read(compiler.review.gems.PACK_PATH)["gems"]["gem.HeraldOfPlague"]
    gem = candidate["gems"]["gem.HeraldOfPlague"]
    stat_set, = gem["effects"][0]["statSets"]
    slot = stat_set["stats"].index(compiler.PLAGUE_ENEMIES)
    counts = {int(level): row["values"][slot] for level, row in stat_set["levels"].items()}
    assert [counts[level] for level in (1, 8, 9, 16, 17, 20, 40)] == [3, 3, 4, 4, 5, 5, 7]
    for level, row in before["effects"][0]["statSets"][0]["levels"].items():
        assert stat_set["levels"][level]["values"][:2] == row["values"]
    assert "{" + compiler.PLAGUE_ENEMIES + "}명" in gem["helpKo"]


def test_snap_has_one_stat_set_per_consumed_ailment(candidate):
    gem = candidate["gems"]["gem.Snap"]
    assert (gem["nameKo"], gem["defaultInput"], gem["ready"], gem["source"]["Tier"]) == ("돌발", "proxySpell", True, 3)
    assert gem["attributeMultipliers"] == {"reqStr": 0, "reqDex": 0, "reqInt": 100}
    effect, = gem["effects"]
    assert (effect["grantedEffectId"], effect["color"], effect["support"]) == ("SnapPlayer", 3, False)
    cold, lightning, fire = effect["statSets"]
    for level, requirement, mana, damage in [("1", 7, 8, ((14, 21), (1, 15), (6, 8))),
                                             ("20", 90, 89, ((473, 709), (27, 512), (192, 288)))]:
        row = effect["levels"][level]
        assert (row["levelRequirement"], row["cost"]) == (requirement, {"Mana": mana})
        for stat_set, expected in zip((cold, lightning, fire), damage, strict=True):
            assert tuple(stat_set["levels"][level]["values"][:2]) == expected
    constants = dict(cold["constantStats"])
    assert constants["active_skill_base_area_of_effect_radius"] == 16
    assert constants["snap_maximum_proliferation_depth"] == 2
    for stat_set in (cold, lightning, fire):
        assert {"never_freeze", "never_shock", "never_ignite"} <= set(stat_set["stats"])
    # The client gives 0.5% per 1% quality, so 20% quality leaves a second remnant 10% of the time.
    assert effect["qualityStats"] == [["chance_%_to_spawn_another_infusion_remnant", .5, []]]
    assert "{chance_%_to_spawn_another_infusion_remnant}%" in gem["qualityHelpKo"] and "품질" not in gem["helpKo"]
    # Only the cold burst can come from a Frostbolt.
    second = "active_skill_base_secondary_area_of_effect_radius"
    assert [second in dict(s["constantStats"]) for s in (cold, lightning, fire)] == [True, False, False]


def test_siphon_elements_leaves_infusions_on_each_elemental_ailment(candidate):
    gem = candidate["gems"]["gem.SiphonElements"]
    assert (gem["nameKo"], gem["shape"], gem["defaultInput"], gem["ready"]) == ("원소 착취", "S8", "none", True)
    assert gem["source"]["Tier"] == 8 and gem["attributeMultipliers"] == {"reqStr": 0, "reqDex": 0, "reqInt": 100}
    # A persistent buff has the same fields as the ones that already ship.
    assert gem.keys() == candidate["gems"]["gem.ChargeRegulation"].keys()
    effect, = gem["effects"]
    assert (effect["grantedEffectId"], effect["color"], effect["support"]) == ("SiphonElementsPlayer", 3, False)
    stat_set, = effect["statSets"]
    assert set(dict(stat_set["constantStats"]).values()) == {5} and len(stat_set["constantStats"]) == 3
    # PoB 0.25.0 lists the same landmarks; the candidate uses client rows.
    for level, requirement, intelligence, pickup in [("1", 27, 50, 0), ("20", 90, 157, 38), ("21", 90, 157, 40)]:
        row = effect["levels"][level]
        assert (row["levelRequirement"], row["spiritReservationFlat"]) == (requirement, 30)
        assert row["requirements"] == {"reqStr": 0, "reqDex": 0, "reqInt": intelligence}
        assert stat_set["levels"][level]["values"] == [pickup]


@pytest.mark.parametrize(("table", "field", "value"), [
    ("grantedeffectsperlevel", "Reservation", 0), ("grantedeffectstatsetsperlevel", "AdditionalStatsValues", [-1]),
])
def test_siphon_elements_rejects_changed_client_levels(candidate, table, field, value):
    review = compiler.review
    tables, hashes = review.read_indexed_tables(review.DEFAULT_GAME, review.DEFAULT_EXTRA)
    owner = "GrantedEffect" if table == "grantedeffectsperlevel" else "StatSet"
    tables[table] = [dict(row, **{field: value}) if (row[owner] or {}).get("Id") == "SiphonElementsPlayer" else row
                     for row in tables[table]]
    with pytest.raises(ValueError, match="Siphon Elements client level"):
        compiler.siphon_game10.build_siphon_elements(tables, review.DEFAULT_GAME, review.DEFAULT_EXTRA, hashes)


def test_active_gem_quality_matches_the_pob_reference(candidate):
    from extract import assignments
    from luadata import parse

    skills = Path("G:/poe/PathOfBuilding-PoE2-0.26.0/src/Data/Skills")
    if not skills.is_dir():
        pytest.skip("Local PoB 0.26.0 reference unavailable")
    blocks = {}
    for name in ("act_str.lua", "act_dex.lua", "act_int.lua", "other.lua"):
        for part in (skills / name).read_text(encoding="utf-8-sig").split('\nskills["')[1:]:
            effect, body = part.split('"]', 1)
            blocks[effect] = f'skills["{effect}"]' + body.partition("\n}")[0] + "\n}\n"
    compared = 0
    for key, gem in candidate["gems"].items():
        for effect in gem["effects"]:
            if not key.startswith("gem.") or effect.get("support"):
                continue
            # The pack borrows the PoE1 Cyclone, so its granted effect is not the client's.
            source = "CyclonePlayer" if key == "gem.Cyclone" else effect["grantedEffectId"]
            if source == "CommandSkeletalStormMagePlayer":
                assert source not in blocks and effect["qualityStats"] == effect["altQualityStats"] == []
                continue
            exported, = assignments(parse(blocks[source], source), Path(source), "skills")
            reference = compiler.review.gems.compile_effect(exported, gem["attributeMultipliers"])
            for field in ("qualityStats", "altQualityStats"):
                rows = [[sorted(row) if isinstance(row, list) else row for row in line] for line in reference[field]]
                if source == "SnipePlayer" and field == "qualityStats":
                    assert effect["source"]["clientQualityStats"] == rows == [
                        ["active_skill_base_area_of_effect_radius", .2, [1, 2, 3]]]
                    rows = [["active_skill_base_area_of_effect_radius", .2, [1, 2]]]
                if source == "LivingBombPlayer" and field == "qualityStats":
                    # The pinned 1.0.1 client changed ignite chance to ignite effect.
                    assert rows == [["active_skill_ignite_chance_+%_final", 1, []]]
                    rows = [["active_skill_ignite_effect_+%_final", 1.5, []]]
                assert sorted(effect[field]) == sorted(rows), (key, field)
            compared += bool(effect["qualityStats"])
    assert compared == 114


def test_quality_that_the_client_changed_stops_the_compiler(candidate):
    review = compiler.review
    tables, _ = review.read_indexed_tables(review.DEFAULT_GAME, review.DEFAULT_EXTRA)
    rows = tables["grantedeffectqualitystats"]
    compiler.quality_game10.check_quality(candidate["gems"], rows)
    # Cyclone checks that the borrowed PoE1 effect is compared with the client's own.
    for effect_id, field in (("SparkPlayer", "StatsValuesPermille"), ("CyclonePlayer", "AltStatValuesPermille")):
        changed = [{**row, field: [value + 1 for value in row[field]]}
                   if row["GrantedEffect"]["Id"] == effect_id else row for row in rows]
        assert changed != rows
        with pytest.raises(ValueError, match=effect_id):
            compiler.quality_game10.check_quality(candidate["gems"], changed)
        with pytest.raises(ValueError, match=effect_id):
            compiler.quality_game10.check_quality(
                candidate["gems"], [row for row in rows if row["GrantedEffect"]["Id"] != effect_id])


def test_every_playable_active_gem_explains_its_quality(candidate):
    silent = {key for key, gem in candidate["gems"].items()
              if key.startswith("gem.") and gem["ready"] and "qualityHelpKo" not in gem}
    assert silent == {"gem.Cyclone"}  # Skyrim movement keeps its speed while spinning, so there is no penalty to lower
    baseline = compiler.review.read(compiler.review.gems.PACK_PATH)["gems"]
    assert all("qualityHelpKo" not in gem for gem in baseline.values())


def test_rain_of_arrows_uses_the_client_variant_and_effect_curve(candidate):
    gem = candidate["gems"]["gem.RainOfArrows"]
    assert (gem["nameKo"], gem["shape"], gem["defaultInput"], gem["ready"]) == ("화살비", "S7", "bowRelease", True)
    assert gem["source"]["Tier"] == 9 and gem["attributeMultipliers"] == {"reqStr": 0, "reqDex": 100, "reqInt": 0}
    assert (gem["naturalMaxLevel"], gem["calculationLevelCount"]) == (20, 40)
    effect, = gem["effects"]
    assert (effect["grantedEffectId"], effect["color"], effect["weaponTypes"]) == ("RainOfArrowsPlayer", 2, ["Bow"])
    assert {"Rain", "Attack", "Hit", "Area", "ProjectileNumber", "ProjectileNoCollision"} <= set(effect["skillTypes"])
    assert {"Projectile", "Triggerable", "Repeatable", "Barrageable"}.isdisjoint(effect["skillTypes"])
    stat_set, = effect["statSets"]
    assert stat_set["index"] == 1 and stat_set["statDescriptionScope"] == "rain_of_arrows_new"
    constants = dict(stat_set["constantStats"])
    assert constants["active_skill_base_area_of_effect_radius"] == 36
    assert constants["active_skill_base_secondary_area_of_effect_radius"] == 7
    assert constants["rain_of_arrows_projectile_count_multiplier_per_frenzy_charge"] == 150
    assert [constants[k] for k in ("rain_of_arrows_delay_per_arrow", "rain_hit_delay_ms",
                                   "rain_of_arrows_target_delay_ms", "base_number_of_arrow_rains_allowed")] == [80, 120, 1200, 1]
    # Independently match the level landmarks in PoB 0.26.0; the candidate uses client rows.
    for level, mana, multi, requirement, dexterity, arrows in [
        ("1", 15, .5, 32, 58, 30), ("9", 40, .93, 32, 58, 34), ("20", 103, 1.81, 90, 157, 39),
    ]:
        row = effect["levels"][level]
        assert row == {"attackSpeedMultiplier": -20, "baseMultiplier": multi, "levelRequirement": requirement,
                       "cost": {"Mana": mana}, "requirements": {"reqStr": 0, "reqDex": dexterity, "reqInt": 0}}
        assert stat_set["levels"][level]["values"] == [arrows]
    assert effect["levels"]["40"]["cost"] == {"Mana": 404}
    assert effect["levels"]["40"]["baseMultiplier"] == 6.58


def test_rain_of_arrows_client_curve_matches_pob_reference(candidate):
    from extract import assignments
    from luadata import parse

    review = compiler.review
    path = Path("Data/Skills/act_dex.lua")
    source = Path("G:/poe/PathOfBuilding-PoE2-0.26.0/src") / path
    if not source.is_file():
        pytest.skip("Local PoB 0.26.0 reference unavailable")
    marker = 'skills["RainOfArrowsPlayer"] = {'
    block = source.read_text(encoding="utf-8-sig").split(marker, 1)[1].split("\n}\n", 1)[0]
    exported, = assignments(parse(marker + block + "\n}\n", str(path)), path, "skills")
    gem = candidate["gems"]["gem.RainOfArrows"]
    reference = review.gems.compile_effect(exported, gem["attributeMultipliers"])
    effect, = gem["effects"]
    assert set(effect["skillTypes"]) == set(reference["skillTypes"])
    for key in ("weaponTypes", "qualityStats", "altQualityStats"):
        assert effect[key] == reference[key]
    stat_set, = effect["statSets"]
    source_set, = reference["statSets"]
    assert stat_set["constantStats"] == source_set["constantStats"]
    assert stat_set["stats"] == source_set["stats"]
    for level, row in reference["levels"].items():
        actual = effect["levels"][level]
        for key in ("attackSpeedMultiplier", "baseMultiplier", "cost"):
            assert actual[key] == row[key]
        assert actual["levelRequirement"] == max(32, row["levelRequirement"])
        assert stat_set["levels"][level]["values"] == source_set["levels"][level]["values"]


@pytest.mark.parametrize(("table", "selector", "field", "replacement", "error"), [
    ("activeskills", lambda row: row["Id"] == "rain_of_arrows_new",
     "ActiveSkillTypes", {"Ids": ["Attack", "Projectile"]}, "client identity"),
    ("grantedeffectstatsets", lambda row: row["Id"] == "RainOfArrowsPlayer",
     "ConstantStatsValues", [36, 7, 100, -70, 160, 50, 1, 80, 120, 1, 1200], "client stat set"),
    ("grantedeffectsperlevel", lambda row: (row["GrantedEffect"] or {}).get("Id") == "RainOfArrowsPlayer"
     and row["Level"] == 1, "CostAmounts", [0], "client level 1"),
])
def test_rain_of_arrows_rejects_changed_client_contract(candidate, table, selector, field, replacement, error):
    review = compiler.review
    tables, hashes = review.read_indexed_tables(review.DEFAULT_GAME, review.DEFAULT_EXTRA)
    tables[table] = [dict(row, **{field: replacement}) if selector(row) else row for row in tables[table]]
    with pytest.raises(ValueError, match=error):
        compiler.rain_game10.build_rain_of_arrows(tables, review.DEFAULT_GAME, review.DEFAULT_EXTRA, hashes)


def test_hailstorm_rounds_uses_one_gem_for_distinct_ammo_and_attack_effects(candidate):
    gem = candidate["gems"]["gem.HailstormRounds"]
    assert (gem["nameKo"], gem["shape"], gem["defaultInput"], gem["ready"]) == ("우박폭풍 탄환", "S7", "bowRelease", True)
    assert (gem["naturalMaxLevel"], gem["calculationLevelCount"], gem["source"]["Tier"]) == (20, 40, 11)
    assert gem["attributeMultipliers"] == {"reqStr": 50, "reqDex": 50, "reqInt": 0}
    assert gem["grantedEffectDisplayOrder"] == [1, 0]
    ammo, attack = gem["effects"]
    assert (ammo["grantedEffectId"], attack["grantedEffectId"]) == ("HailstormRoundsAmmoPlayer", "HailstormRoundsPlayer")
    assert ammo["weaponTypes"] == attack["weaponTypes"] == ["Crossbow"]
    assert ammo["color"] == attack["color"] == 4
    assert "CrossbowAmmoSkill" in ammo["skillTypes"] and "Rain" not in ammo["skillTypes"]
    assert {"Attack", "CrossbowSkill", "Hit", "Rain", "Cold", "ProjectileNumber"} <= set(attack["skillTypes"])
    assert "CrossbowAmmoSkill" not in attack["skillTypes"]
    ammo_set, = ammo["statSets"]
    attack_set, = attack["statSets"]
    assert (ammo_set["index"], attack_set["index"]) == (1, 2)
    assert {"active_skill_cannot_manually_reload", "crossbow_ammo_skill_passively_reloads_incrementally",
            "base_deal_no_damage"} <= set(ammo_set["stats"])
    assert dict(ammo_set["constantStats"])["active_skill_reload_speed_+%_final"] == 150
    assert ammo["qualityStats"] == [["base_number_of_crossbow_bolts", .25, []]]
    constants = dict(attack_set["constantStats"])
    assert [constants[key] for key in ("active_skill_base_physical_damage_%_to_convert_to_cold",
                                       "active_skill_base_area_of_effect_radius",
                                       "active_skill_base_secondary_area_of_effect_radius",
                                       "siege_cascade_fall_time_ms", "rain_hit_delay_ms")] == [80, 10, 40, 300, 200]
    for level, mana, mult, bolts, ailment in [
        ("1", 24, .63, 32, 100), ("9", 63, 1.18, 38, 124), ("20", 163, 2.28, 50, 157),
        ("40", 638, 8.29, 78, 202),
    ]:
        assert "cost" not in ammo["levels"][level] and "baseMultiplier" not in ammo["levels"][level]
        row = attack["levels"][level]
        assert (row["cost"], row["baseMultiplier"], row["attackSpeedMultiplier"]) == ({"Mana": mana}, mult, -45)
        assert ammo_set["levels"][level]["values"] == [bolts]
        assert attack_set["levels"][level]["values"] == [ailment, ailment]
    assert ammo["levels"]["11"]["levelRequirement"] == attack["levels"]["11"]["levelRequirement"] == 42
    assert ammo["levels"]["11"]["requirements"] == {"reqStr": 42, "reqDex": 42, "reqInt": 0}


def test_hailstorm_rounds_client_effects_match_pob_curves_and_quality(candidate):
    from extract import assignments
    from luadata import parse

    path = Path("Data/Skills/act_str.lua")
    source = Path("G:/poe/PathOfBuilding-PoE2-0.26.0/src") / path
    if not source.is_file():
        pytest.skip("Local PoB 0.26.0 reference unavailable")
    lua = source.read_text(encoding="utf-8-sig")
    gem = candidate["gems"]["gem.HailstormRounds"]
    for effect in gem["effects"]:
        marker = f'skills["{effect["grantedEffectId"]}"] = {{'
        block = lua.split(marker, 1)[1].split("\n}\n", 1)[0]
        exported, = assignments(parse(marker + block + "\n}\n", str(path)), path, "skills")
        reference = compiler.review.gems.compile_effect(exported, gem["attributeMultipliers"])
        for key in ("skillTypes", "weaponTypes", "qualityStats", "altQualityStats"):
            assert effect[key] == reference[key]
        stat_set, = effect["statSets"]
        source_set, = reference["statSets"]
        assert stat_set["constantStats"] == source_set["constantStats"]
        assert stat_set["stats"] == source_set["stats"]
        assert len(reference["levels"]) == len(effect["levels"]) == 40
        for level, row in reference["levels"].items():
            for key in ("baseMultiplier", "attackSpeedMultiplier", "cost"):
                assert effect["levels"][level].get(key) == row.get(key)
            assert stat_set["levels"][level]["values"] == source_set["levels"][level]["values"]


def test_hailstorm_rounds_rejects_moving_attack_cost_to_ammunition(candidate):
    review = compiler.review
    tables, hashes = review.read_indexed_tables(review.DEFAULT_GAME, review.DEFAULT_EXTRA)
    tables["grantedeffectsperlevel"] = [
        dict(row, CostAmounts=[24]) if (row["GrantedEffect"] or {}).get("Id") == "HailstormRoundsAmmoPlayer"
        and row["Level"] == 1 else row for row in tables["grantedeffectsperlevel"]
    ]
    with pytest.raises(ValueError, match="level 1: HailstormRoundsAmmoPlayer"):
        compiler.hail_game10.build_hailstorm_rounds(tables, review.DEFAULT_GAME, review.DEFAULT_EXTRA, hashes)


EQUIPMENT_SKILLS = {
    "gem.WarBanner": ("전쟁 깃발", "S8", "power", 4, "act_str.lua"),
    "gem.SnipersMark": ("저격수의 징표", "S13", "power", 7, "act_dex.lua"),
    "gem.SoulOffering": ("영혼 공물", "S13", "power", 13, "act_int.lua"),
    "gem.FragmentationRounds": ("파편 탄환", "S7", "bowRelease", 1, "act_str.lua"),
}


def named(stat_set, level):
    return dict(stat_set.get("constantStats", [])) | dict(zip(stat_set["stats"], stat_set["levels"][str(level)]["values"]))


def test_equipment_skills_carry_the_client_values_the_runtime_reads(candidate):
    gems = candidate["gems"]
    for key, (name, shape, control, tier, _) in EQUIPMENT_SKILLS.items():
        gem = gems[key]
        assert (gem["nameKo"], gem["shape"], gem["defaultInput"], gem["ready"], gem["source"]["Tier"]) == (name, shape, control, True, tier)
        assert (gem["naturalMaxLevel"], gem["calculationLevelCount"]) == (20, 40)
        for text in (gem["helpKo"], gem["qualityHelpKo"]):
            known = {stat for e in gem["effects"] for s in e["statSets"] for stat in named(s, 1)}
            known |= {row[0] for e in gem["effects"] for row in e["qualityStats"]}
            assert {part.split("/")[0] for part in re.findall(r"{([^}]+)}", text)} <= known

    reservation, banner = gems["gem.WarBanner"]["effects"]
    assert {row["spiritReservationFlat"] for row in reservation["levels"].values()} == {30}
    planted = named(banner["statSets"][0], 20)
    assert [planted[k] for k in ("active_skill_requires_X_glory", "base_skill_effect_duration",
                                 "base_skill_buff_attack_damage_+%_final_to_apply")] == [100, 10_000, 25]

    mark, = gems["gem.SnipersMark"]["effects"]
    assert (mark["levels"]["1"]["cost"], mark["levels"]["1"]["cooldown"]) == ({"Mana": 18}, 6)
    assert [named(mark["statSets"][0], n)["enemy_additional_critical_strike_multiplier_against_self"] for n in (1, 10, 20)] == [20, 47, 77]

    offering, = gems["gem.SoulOffering"]["effects"]
    assert [named(offering["statSets"][0], n)["power_offering_buff_spell_damage_+%"] for n in (1, 10, 20)] == [20, 47, 77]

    ammo, shot = gems["gem.FragmentationRounds"]["effects"]
    fragments, shatter = shot["statSets"]
    assert "cost" not in ammo["levels"]["1"] and shot["levels"]["1"]["cost"] == {"Mana": 6}
    assert named(ammo["statSets"][0], 1)["base_number_of_crossbow_bolts"] == 1
    assert [named(fragments, n)["base_number_of_projectiles"] for n in (1, 20)] == [10, 10]
    assert "Merging" in shot["skillTypes"] and "never_freeze" in fragments["stats"]
    assert (shatter["index"], named(shatter, 1)["active_skill_base_area_of_effect_radius"]) == (3, 20)
    for number, (hit, burst) in {"1": (.2, 3.5), "10": (.4, 7.19), "20": (.72, 14.29)}.items():
        assert shot["levels"][number]["baseMultiplier"] == fragments["levels"][number]["baseMultiplier"] == hit
        assert shatter["levels"][number]["baseMultiplier"] == burst


@pytest.mark.parametrize("key", EQUIPMENT_SKILLS)
def test_equipment_skills_match_the_pob_reference(candidate, key):
    from extract import assignments
    from luadata import parse

    path = Path("Data/Skills") / EQUIPMENT_SKILLS[key][-1]
    source = Path("G:/poe/PathOfBuilding-PoE2-0.26.0/src") / path
    if not source.is_file():
        pytest.skip("Local PoB 0.26.0 reference unavailable")
    lua, gem = source.read_text(encoding="utf-8-sig"), candidate["gems"][key]
    for effect in gem["effects"]:
        marker = f'skills["{effect["grantedEffectId"]}"] = {{'
        block = lua.split(marker, 1)[1].split("\n}\n", 1)[0]
        exported, = assignments(parse(marker + block + "\n}\n", str(path)), path, "skills")
        reference = compiler.review.gems.compile_effect(exported, gem["attributeMultipliers"])
        assert set(effect["skillTypes"]) == set(reference["skillTypes"]) and effect["weaponTypes"] == reference["weaponTypes"]
        for level, row in reference["levels"].items():
            for field, omitted in (("baseMultiplier", 1), ("cooldown", None), ("spiritReservationFlat", None)):
                assert effect["levels"][level].get(field, omitted) == row.get(field, omitted), (level, field)
            if effect["grantedEffectId"] != "FragmentationRoundsPlayer":
                assert effect["levels"][level].get("cost") == row.get("cost"), level
        if effect["grantedEffectId"] == "FragmentationRoundsPlayer":  # PoB still has the 1.0.0 cost, which 1.0.1 lowered
            assert [(effect["levels"][n]["cost"]["Mana"], reference["levels"][n]["cost"]["Mana"]) for n in ("1", "10", "20")] == [
                (6, 6), (18, 20), (42, 47)]
        pinned = compiler.equipment_skills_game10.GEMS[key].effects[gem["effects"].index(effect)]
        for row, ours, theirs in zip(pinned.sets, effect["statSets"], reference["statSets"], strict=True):
            for level in reference["levels"]:
                expected = named(theirs, level)
                # PoB copies the first set into the additional ones without the ignored stats. The client lists the difference.
                actual = named(effect["statSets"][0], level) | dict.fromkeys(row.ignored, 0) | named(ours, level)
                assert {k: actual[k] for k in expected} == expected, (ours["index"], level)


@pytest.mark.parametrize(("key", "table", "owner", "field", "value"), [
    ("gem.WarBanner", "grantedeffectsperlevel", "WarBannerReservationPlayer", "Reservation", 0),
    ("gem.SnipersMark", "grantedeffectsperlevel", "SnipersMarkPlayer", "Cooldown", 0),
    ("gem.SoulOffering", "grantedeffectstatsetsperlevel", "SoulOfferingPlayer", "AdditionalStatsValues", [-1]),
    ("gem.FragmentationRounds", "grantedeffectsperlevel", "FragmentationRoundsAmmoPlayer", "CostAmounts", [6]),
])
def test_equipment_skills_reject_a_changed_client(candidate, key, table, owner, field, value):
    review, skills = compiler.review, compiler.equipment_skills_game10
    tables, hashes = review.read_indexed_tables(review.DEFAULT_GAME, review.DEFAULT_EXTRA)
    column = "GrantedEffect" if table == "grantedeffectsperlevel" else "StatSet"
    tables[table] = [dict(row, **{field: value}) if (row[column] or {}).get("Id") == owner else row for row in tables[table]]
    with pytest.raises(ValueError, match=owner):
        skills.build_gem(skills.GEMS[key], tables, review.DEFAULT_GAME, review.DEFAULT_EXTRA, hashes)


def test_trial_resolved_damage_named_stats_and_speed(candidate):
    gems = candidate["gems"]
    for key, element, expected in (
        ("gem.Arc", "lightning", (31, 585)),
        ("gem.BallLightning", "lightning", (6, 119)),
        ("gem.Fireball", "fire", (266, 399)),
    ):
        row = stats(gems[key], 20)
        assert tuple(row[f"spell_{bound}_base_{element}_damage"] for bound in ("minimum", "maximum")) == expected
    assert stats(gems["gem.LightningArrow"], 19)["lightning_arrow_maximum_number_of_extra_targets"] == 3
    assert stats(gems["gem.LightningArrow"], 20)["lightning_arrow_maximum_number_of_extra_targets"] == 4
    assert stats(gems["gem.ChargeRegulation"], 20)["charge_mastery_skill_speed_+%_with_frenzy_charges"] == 19
    assert gems["gem.IceShot"]["source"]["Tier"] == 5
    for key in compiler.ATTACK_SPEED:
        levels = gems[key]["effects"][0]["levels"]
        assert {row["attackSpeedMultiplier"] for row in levels.values()} == {
            -10 if key == "gem.StormcallerArrow" else 0,
        }
    arctic = dict(gems["gem.ArcticArmour"]["effects"][0]["statSets"][0]["constantStats"])
    assert arctic["active_skill_chill_effect_+%_final"] == 300
    assert arctic["active_skill_hit_damage_freeze_multiplier_+%_final"] == 200


def test_later_stat_sets_use_the_client_damage(candidate):
    """The explosion inherits the ball's damage; the firebolts drop it and bring their own (client 1.0.1)."""
    _, explosion, firebolts = candidate["gems"]["gem.Fireball"]["effects"][0]["statSets"]
    low, high = "spell_minimum_base_fire_damage", "spell_maximum_base_fire_damage"
    for level, expected in (("1", (9, 13)), ("20", (266, 399))):
        for stat_set in (explosion, firebolts):
            values = stat_set["levels"][level]["values"]
            total = [sum(values[i] for i, name in enumerate(stat_set["stats"]) if name == stat) for stat in (low, high)]
            assert tuple(total) == expected, (stat_set["label"], level)
    _, burst, ground = candidate["gems"]["gem.BallLightning"]["effects"][0]["statSets"]
    for stat_set, expected in ((burst, [0, 0, 570, 856]), (ground, [0, 0, 744, 1116])):
        assert stat_set["levels"]["20"]["values"][:4] == expected


def test_rejects_unowned_or_non_damage_stats_and_fixed_attack_time():
    target = {"stats": ["min", "max"], "levels": {"1": {"values": [1, 2]}}}
    client = {"GrantedEffects": {"Ids": ["Other"]}, "FloatStats": {"Ids": ["min", "max"]},
              "BaseResolvedValues": [3, 4], "InterpolationBases": {"Ids": ["DamageValue", "DamageValue"]}}
    with pytest.raises(ValueError, match="stat-set owner"):
        compiler.apply_level_stats(target, {1: client}, "Effect", ("min", "max"), resolved=True)
    client["GrantedEffects"]["Ids"] = ["Effect"]
    client["InterpolationBases"]["Ids"][0] = "Cost"
    with pytest.raises(ValueError, match="base damage unit"):
        compiler.apply_level_stats(target, {1: client}, "Effect", ("min", "max"), resolved=True)
    packed = {"effects": [{"grantedEffectId": "Effect", "statSets": [{"index": 1}],
                           "levels": {"1": {"attackSpeedMultiplier": -20}}}]}
    source = {"clientIdentity": {}, "playableIdentity": {}, "effects": {"Effect": {"statSetIds": ["Effect"]}}}
    with pytest.raises(ValueError, match="attack timing"):
        compiler.apply_attack_speed(packed, source, "Effect", {1: {"AttackTime": 500, "AttackSpeedMultiplier": 0}})


def test_ash_activation_and_burst_are_separate(candidate):
    effect = candidate["gems"]["gem.HeraldOfAsh"]["effects"][0]
    activation, burst = effect["statSets"]
    assert "Attack" in effect["skillTypes"] and "Hit" in effect["skillTypes"]
    assert activation["stats"] == ["base_deal_no_damage"]
    assert "always_ignite" in burst["stats"]
    assert burst["stats"][0] == compiler.ASH_DAMAGE
    assert len(burst["levels"]) == 40
    assert [burst["levels"][level]["values"] for level in ("1", "20")] == [[30], [49]]


def test_elemental_penetration_shared_family_and_cost(candidate):
    for key in ("sup.ColdPenetration", "sup.FirePenetration1", "sup.LightningPenetration"):
        gem = candidate["gems"][key]
        effect = gem["effects"][0]
        assert gem["nameKo"] == "원소 관통" and gem["source"]["gemFamily"] == gem["name"]
        assert effect["gemFamily"] == ["ElementalPenetrationSupport"]
        assert effect["color"] == 3 and effect["levels"]["1"]["costMultiplier"] == 1.2
        assert effect["statSets"][0]["constantStats"] == [[compiler.ELEMENTAL, 30]]
        assert gem["source"]["Tier"] == (2 if key == "sup.ColdPenetration" else 0)
        assert gem["source"]["gameId"].endswith("SupportGemElementalPenetration") == (key == "sup.ColdPenetration")
    before = compiler.review.read(compiler.review.gems.PACK_PATH)["gems"]
    assert before["sup.ColdPenetration"]["effects"][0]["color"] == 3


def test_client_resource_projection_updates_both_runtime_multiplier_fields():
    client = {"cost": {"Mana": 8}, "reservation": 0, "costMultiplierPercent": 100,
              "reservationMultiplierPercent": 100}
    spell = {"cost": {"Mana": 5}}
    compiler.apply_resource_level(spell, client, False, "spell/1")
    assert spell == {"cost": {"Mana": 8}}
    support = {"manaMultiplier": 50, "costMultiplier": 1.5, "spiritReservationFlat": 20}
    client.update(cost={}, reservation=15, costMultiplierPercent=120)
    compiler.apply_resource_level(support, client, True, "support/1")
    assert support == {"manaMultiplier": 20, "costMultiplier": 1.2, "spiritReservationFlat": 15}


@pytest.mark.parametrize(("override", "message"), [
    ({"cost": {"ManaPerMinute": 438}}, "resource unit"),
    ({"cost": {"Mana": True}}, "resource unit"),
    ({"reservation": 10}, "reservation"),
    ({"reservationMultiplierPercent": 90}, "reservation"),
    ({"costMultiplierPercent": 110}, "cost multiplier"),
])
def test_client_resource_projection_rejects_unhandled_sources(override, message):
    source = {"cost": {}, "reservation": 0, "costMultiplierPercent": 100,
              "reservationMultiplierPercent": 100, **override}
    target = {"cost": {"Mana": 5}}
    with pytest.raises(ValueError, match=message):
        compiler.apply_resource_level(target, source, False, "spell/1")
    assert target == {"cost": {"Mana": 5}}


def test_client_resources_preserve_verified_archmage_rates_and_skip_unowned_levels(candidate):
    meta = candidate["meta"]
    assert meta["trialResources"] == {
        "verifiedRuntimeRows": 1226,
        "clientOnlyLevels": {"SupportPinpointCriticalPlayer": [2, 3]},
        "archmageRates": {"gainAsLightningPer100Mana": 4,
                          "additionalManaPerMyriad": {"1": 800, "20": 610, "40": 410}},
        "pinpointCritical": {
            "clientExperienceType": "GemProgressionSingleLevel",
            "clientCraftingTier": 0,
            "trialCraftingTier": 2,
            "clientStatLevels": [1],
            "clientCostLevels": [1, 2, 3],
            "constantStats": compiler.PINPOINT_CRIT_STATS,
            "acquisition": "Existing Skyrim tier-2 support engraving; 1.0 replacement acquisition unverified",
        },
    }
    assert meta["trialApplied"]["gem.IronWard"] == {"changedResourceRows": {"IronWardNovaPlayer": 40}, "qualityHelp": True}
    gems = candidate["gems"]
    spark, = gems["gem.Spark"]["effects"]
    assert [spark["levels"][level]["cost"]["Mana"] for level in ("1", "20")] == [5, 56]
    assert gems["gem.Archmage"]["effects"][0]["levels"]["1"]["spiritReservationFlat"] == 100
    assert gems["sup.DeadlyHerald"]["effects"][0]["levels"]["1"]["spiritReservationFlat"] == 20
    nova = next(r for r in gems["gem.IronWard"]["effects"] if r["grantedEffectId"] == "IronWardNovaPlayer")
    assert all("cost" not in row for row in nova["levels"].values())


def test_chain_uses_client_followup_penalty_and_keeps_existing_eligibility(candidate):
    baseline = compiler.review.read(compiler.review.gems.PACK_PATH)["gems"]["sup.Chain1"]
    gem = candidate["gems"]["sup.Chain1"]
    old, = baseline["effects"]
    effect, = gem["effects"]
    assert candidate["meta"]["trialApplied"]["sup.Chain1"] == {
        "effect": "SupportChainPlayer",
        "constantStats": {"number_of_chains": 1, compiler.CHAIN_FOLLOWUP_PENALTY: -30},
    }
    assert effect["statSets"][0]["constantStats"] == [
        ["number_of_chains", 1], [compiler.CHAIN_FOLLOWUP_PENALTY, -30],
    ]
    assert dict(old["statSets"][0]["constantStats"])[compiler.CHAIN_BASELINE_PENALTY] == -30
    assert "연쇄 후 명중 피해" in gem["helpKo"]
    assert all(effect[key] == old[key] for key in (
        "grantedEffectId", "requireSkillTypes", "excludeSkillTypes", "addSkillTypes", "levels",
    ))


def test_pinpoint_has_one_stat_level_despite_three_client_cost_rows(candidate):
    gem = candidate["gems"]["sup.PinpointCritical"]
    effect, = gem["effects"]
    stat_set, = effect["statSets"]
    assert gem["source"]["Tier"] == 2
    assert gem["naturalMaxLevel"] == gem["calculationLevelCount"] == 1
    assert effect["levels"].keys() == stat_set["levels"].keys() == {"1"}
    assert dict(stat_set["constantStats"]) == compiler.PINPOINT_CRIT_STATS


def test_brutality_preserves_hit_and_pure_damage_over_time_eligibility(candidate):
    key = "sup.Brutality1"
    gem = candidate["gems"][key]
    effect, = gem["effects"]
    stat_set, = effect["statSets"]
    expected = {compiler.BRUTALITY_GAIN: 25, compiler.BRUTALITY_ELEMENTAL: -50}
    assert dict(stat_set["constantStats"]) == expected
    assert stat_set["stats"] == [] and "statMap" not in stat_set
    assert set(effect["requireSkillTypes"]) == {"Attack", "Damage", "DamageOverTime", "CrossbowAmmoSkill"}
    assert candidate["meta"]["trialApplied"][key]["clientSkillTypes"] == ["Hit", "DamageOverTime"]
    assert not effect["excludeSkillTypes"] and not effect["addSkillTypes"]
    assert "추가 획득" in gem["helpKo"] and "원소 피해가" in gem["helpKo"]
    assert "카오스" not in gem["helpKo"]


def test_brutality_rejects_a_client_variant_without_the_damage_over_time_gate():
    effect_id = "SupportBrutalityPlayer"
    gem = compiler.review.read(compiler.review.gems.PACK_PATH)["gems"]["sup.Brutality1"]
    owned = {"activeSkill": None, "isSupport": True, "supportsGemsOnly": False, "statSetIds": [effect_id],
             "allowedSkillTypes": ["Hit"], "excludedSkillTypes": [], "addedSkillTypes": []}
    client = {"clientIdentity": {}, "playableIdentity": {}, "effects": {effect_id: owned}}
    client_set = {"Id": effect_id, "ImplicitStats": [], "ConstantStatsValues": [25, -50],
                  "ConstantStats": {"Ids": [compiler.BRUTALITY_GAIN, compiler.BRUTALITY_ELEMENTAL]}}
    with pytest.raises(ValueError, match="support eligibility"):
        compiler.apply_brutality_support(gem, client, client_set)
    owned["allowedSkillTypes"].append("DamageOverTime")
    client_set["ImplicitStats"] = {"Ids": ["deal_no_elemental_damage"]}
    with pytest.raises(ValueError, match="gain and elemental"):
        compiler.apply_brutality_support(gem, client, client_set)


def test_chain_rejects_changed_client_gate_or_unconditional_client_penalty():
    effect_id = "SupportChainPlayer"
    gem = compiler.review.read(compiler.review.gems.PACK_PATH)["gems"]["sup.Chain1"]
    source = {"activeSkill": None, "isSupport": True, "supportsGemsOnly": False, "statSetIds": [effect_id],
              "allowedSkillTypes": ["Chains", "Projectile"], "excludedSkillTypes": ["CannotChain"], "addedSkillTypes": []}
    client = {"clientIdentity": {}, "playableIdentity": {}, "effects": {effect_id: source}}
    client_set = {"Id": effect_id, "ImplicitStats": [],
                  "ConstantStats": {"Ids": ["number_of_chains", compiler.CHAIN_FOLLOWUP_PENALTY]},
                  "ConstantStatsValues": [1, -30]}
    with pytest.raises(ValueError, match="support eligibility"):
        compiler.apply_chain_support(gem, client, client_set)
    source["excludedSkillTypes"].append("ProjectileNoCollision")
    client_set["ConstantStats"]["Ids"][1] = compiler.CHAIN_BASELINE_PENALTY
    with pytest.raises(ValueError, match="follow-up stats"):
        compiler.apply_chain_support(gem, client, client_set)


def test_cyclone_uses_the_client_damage_speed_and_cost_at_existing_runtime_levels(candidate):
    key = "gem.Cyclone"
    baseline = compiler.review.read(compiler.review.gems.PACK_PATH)["gems"][key]
    trial = deepcopy(candidate["gems"][key])
    evidence = candidate["meta"]["cyclone"]
    base_active, other_active = evidence["activeSkillRows"]
    assert (base_active["id"], base_active["weaponRequirement"]) == ("cyclone", "Dual or Two Hand Swords")
    assert (other_active["id"], other_active["weaponRequirement"]) == ("cyclone_channelled", "Any Axe")
    assert base_active["effectBackReference"] == other_active["effectBackReference"] == "CyclonePlayer"
    assert set(evidence["statSets"]) == {"CyclonePlayer", "CycloneSandPlayer", "CycloneBloodPlayer"}
    assert candidate["meta"]["trialApplied"][key] == {
        "effect": "CyclonePlayer", "costType": "ManaPerMinute",
        "dualWield": {compiler.CYCLONE_DUAL_SPEED: -35, compiler.CYCLONE_BOTH_WEAPONS: 1},
        "levelFields": ["attackSpeedMultiplier", "baseMultiplier", "damageEffectiveness"],
        "runtimeLevels": list(range(1, 21)),
        "sourceOnlyLevels": list(range(21, 41)), "qualityStatsSource": compiler.quality_game10.QUALITY_SOURCE,
    }
    for key in ("qualityStats", "altQualityStats"):
        del trial["effects"][0][key]
    assert [evidence["costPerMinuteByLevel"][level] for level in ("1", "20", "40")] == [438, 2957, 11528]
    effect, = trial["effects"]
    stat_set, = effect["statSets"]
    assert [effect["levels"][level]["baseMultiplier"] for level in ("1", "10", "20")] == [0.23, 0.44, 0.72]
    damage = evidence["statSets"]["CyclonePlayer"]["rawBaseMultiplierByLevel"]
    for level, row in effect["levels"].items():
        old = baseline["effects"][0]["levels"][level]
        assert row["cost"].pop("ManaPerMinute") == evidence["costPerMinuteByLevel"][level]
        assert row["baseMultiplier"] == row["damageEffectiveness"] == pytest.approx(1 + damage[level] / 10000)
        assert row["attackSpeedMultiplier"] == 230
        row.update({key: old[key] for key in ("attackSpeedMultiplier", "baseMultiplier", "damageEffectiveness")})
        assert stat_set["levels"][level]["values"][-2:] == [-35, 1]
        del stat_set["levels"][level]["values"][-2:]
    assert stat_set["stats"][-2:] == [compiler.CYCLONE_DUAL_SPEED, compiler.CYCLONE_BOTH_WEAPONS]
    del stat_set["stats"][-2:]
    assert "{@attack}%" in trial["helpKo"] and "{@attackSpeed}%" in trial["helpKo"]
    trial["helpKo"] = baseline["helpKo"]
    assert trial == baseline


@pytest.mark.parametrize(("change", "message"), [
    (lambda e: e.update(secondsPerCostUnit=1), "resource binding"),
    (lambda e: e["costPerMinuteByLevel"].pop("20"), "Missing client"),
    (lambda e: e["costPerMinuteByLevel"].update({"20": 0}), "Unexpected Cyclone mana rate"),
    (lambda e: e["costPerMinuteByLevel"].update({"20": True}), "Unexpected Cyclone mana rate"),
    (lambda e: e["statSets"]["CyclonePlayer"]["rawBaseMultiplierByLevel"].pop("20"), "Missing client"),
    (lambda e: e["statSets"]["CyclonePlayer"]["rawBaseMultiplierByLevel"].update({"20": -10000}), "Unexpected Cyclone damage"),
    (lambda e: e["rawAttackTimingByLevel"]["20"].update(attackSpeedMultiplier=-100), "Unexpected Cyclone damage"),
    (lambda e: e["statSets"]["CyclonePlayer"]["constantStats"].pop(compiler.CYCLONE_DUAL_SPEED), "dual wielding"),
    (lambda e: e["statSets"]["CyclonePlayer"]["implicitStats"].remove(compiler.CYCLONE_BOTH_WEAPONS), "dual wielding"),
])
def test_cyclone_rejects_unmapped_client_rows_without_altering_existing_rows(candidate, change, message):
    gem = compiler.review.read(compiler.review.gems.PACK_PATH)["gems"]["gem.Cyclone"]
    unchanged = deepcopy(gem)
    evidence = deepcopy(candidate["meta"]["cyclone"])
    change(evidence)
    with pytest.raises(ValueError, match=message):
        compiler.apply_cyclone_levels(gem, evidence)
    assert gem == unchanged


def test_enduring_impact_uses_monster_power(candidate):
    for tier, chance in ((1, 10), (2, 15)):
        gem = candidate["gems"][f"sup.EnduringImpact{tier}"]
        effect, = gem["effects"]
        assert effect["statSets"][0]["constantStats"] == [[compiler.STUN_POWER, chance]]
        assert effect["addSkillTypes"] == ["GeneratesCharges"]
        assert f"{chance // 5}개" in gem["helpKo"]


def test_every_support_has_a_short_effect_with_known_figures(candidate):
    """보조 젬 목록의 짧은 효과 글이 1.0 수치로 모두 채워지는지 본다. 자료에 없는 토큰은 화면에 그대로 나온다."""
    supports = {key: gem for key, gem in candidate["gems"].items() if gem["shape"] == "S11" and gem["ready"]}
    assert supports
    for key, gem in supports.items():
        level = gem["effects"][0]["levels"]["1"]
        known = {"@spirit"} if level.get("spiritReservationFlat") else set()
        for effect in gem["effects"]:
            for stat_set in effect["statSets"]:
                known |= {name for name, _ in stat_set.get("constantStats", [])} | set(stat_set["stats"])
        tokens = {token.removeprefix("-").partition("/")[0] for token in re.findall(r"\{([^{}]+)\}", gem["effectKo"])}
        assert tokens <= known, (key, tokens - known)


def test_batch_identity_levels_and_help(candidate):
    expected = {
        # English, Korean, shape, colour, engraving tier, minimum, effect set counts
        "gem.FreezingMark": ("Freezing Mark", "동결의 징표", "S13", 4, 7, 23, [1]),
        "gem.Snipe": ("Snipe", "저격", "S7", 2, 3, 7, [3]),
        "gem.Engage": ("Engage", "교전", "S4", 4, 1, 1, [2]),
        "gem.Eviscerate": ("Eviscerate", "내장 적출", "S5", 4, 11, 42, [1]),
        "gem.Sandblast": ("Sandblast", "모래돌풍", "S13", 4, 13, 53, [2]),
        "gem.FrostBomb": ("Frost Bomb", "서리 폭탄", "S3", 3, 1, 1, [1]),
        "gem.ElementalWeakness": ("Elemental Weakness", "원소 약화", "S3", 3, 7, 23, [1]),
        "gem.WindDancer": ("Wind Dancer", "바람의 무희", "S8", 2, 4, 11, [1, 1]),
        "gem.GhostDance": ("Ghost Dance", "혼의 춤", "S8", 4, 4, 11, [1]),
        "gem.InfernalCry": ("Infernal Cry", "지옥불 함성", "S13", 1, 3, 7, [1, 1]),
        "gem.WhispersOfTheDamned": ("Whispers of the Damned", "저주받은 자의 속삭임", "S13", 4, 5, 15, [1]),
        "sup.MagnifiedArea2": ("Magnified Area II", "범위 확대 II", "S11", 3, 3, 1, [1]),
        "sup.ProlongedDuration2": ("Prolonged Duration II", "지속시간 연장 II", "S11", 1, 3, 1, [1]),
        "sup.CooldownRecovery2": ("Cooldown Recovery II", "재사용 대기시간 회복 II", "S11", 2, 4, 1, [1]),
        "sup.RapidAttacks2": ("Rapid Attacks II", "빠른 공격 II", "S11", 2, 4, 1, [1]),
        "sup.ElementalArmament2": ("Elemental Armament II", "원소 병기 II", "S11", 1, 2, 1, [1]),
        "sup.CloseCombat2": ("Close Combat II", "근접 전투 II", "S11", 2, 5, 1, [1]),
    }
    assert tuple(expected) == compiler.batch_game10.CONTENT_IDS

    def tokens(text):
        return {s.removeprefix("-").partition("/")[0] for s in re.findall(r"{([^{}]+)}", text)}

    for key, identity in expected.items():
        gem = candidate["gems"][key]
        primary = gem["effects"][0]
        support = key.startswith("sup.")
        assert (gem["name"], gem["nameKo"], gem["shape"], primary["color"], gem["source"]["Tier"],
                primary["levels"]["1"]["levelRequirement"], [len(e["statSets"]) for e in gem["effects"]]) == identity
        assert (gem["naturalMaxLevel"], gem["calculationLevelCount"]) == ((1, 1) if support else (20, 40))
        assert gem["ready"] and gem["contentId"] == key
        assert len(gem["references"]) == sum(identity[-1]) - 1 and all(r["condition"] for r in gem["references"])
        for effect in gem["effects"]:
            assert effect["support"] == support
            assert set(effect["levels"]) == {str(i + 1) for i in range(gem["calculationLevelCount"])}
            for stat_set in effect["statSets"]:
                assert stat_set["levels"].keys() == effect["levels"].keys()
            for row in effect["levels"].values():
                if "baseMultiplier" in row:
                    assert row["damageEffectiveness"] == row["baseMultiplier"]
            for _, _, targets in effect["qualityStats"]:
                assert set(targets) <= set(range(len(effect["statSets"])))
        # GemHelp.cpp expands normal tokens only from the primary effect.
        known = {n for s in primary["statSets"] for n in named(s, 1)}
        if primary["levels"]["1"].get("baseMultiplier"):
            known.add("@attack")
        assert tokens(gem["helpKo"]) <= known
        if not support:
            quality = {row[0] for effect in gem["effects"] for row in effect["qualityStats"]}
            assert tokens(gem["qualityHelpKo"]) == quality and quality


def test_batch_independent_effects_costs_and_inheritance(candidate):
    gems = candidate["gems"]

    def primary(name):
        return gems["gem." + name]["effects"][0]

    mark = primary("FreezingMark")
    assert mark["levels"]["1"]["cooldown"] == .5
    assert [named(mark["statSets"][0], n)["freezing_mark_hit_damage_freeze_multiplier_+%_final"]
            for n in (1, 20, 40)] == [25, 35, 45]
    shot = primary("Snipe")
    arrow, explosion, frozen = shot["statSets"]
    for n, rate, multipliers in (("1", 526, [1, 4, 4.8]), ("20", 3557, [3.12, 14.49, 23.37]),
                                 ("40", 13866, [8.28, 52.62, 157.22])):
        assert shot["levels"][n]["cost"] == {"ManaPerMinute": rate}
        assert shot["levels"][n]["attackSpeedMultiplier"] == -55
        assert [s["levels"][n]["baseMultiplier"] for s in shot["statSets"]] == multipliers
    radius = "active_skill_base_area_of_effect_radius"
    assert [named(s, 1).get(radius) for s in (arrow, explosion, frozen)] == [None, 25, 30]
    assert shot["qualityStats"] == [[radius, .2, [1, 2]]]
    assert shot["source"]["clientQualityStats"] == [[radius, .2, [1, 2, 3]]]
    assert "base_minimum_channel_time_ms" not in named(explosion, 1)
    assert named(frozen, 1)["active_skill_base_physical_damage_%_to_convert_to_cold"] == 100
    strike, wave = primary("Engage")["statSets"]
    assert [s["levels"]["20"]["baseMultiplier"] for s in (strike, wave)] == [1.87, 3.67]
    assert "global_knockback" in strike["stats"] and "global_knockback" not in wave["stats"]
    assert "consume_parry_debuff_on_hit_to_gain_X_frenzy_charges" not in wave["stats"]
    assert named(wave, 1)["active_skill_hit_damage_stun_multiplier_+%_final"] == 100
    assert primary("Eviscerate")["levels"]["20"]["baseMultiplier"] == 2.65
    glory, disk = primary("Sandblast")["statSets"]
    assert "base_deal_no_damage" in glory["stats"] and "base_deal_no_damage" not in disk["stats"]
    assert disk["levels"]["20"]["baseMultiplier"] == .36
    bomb = primary("FrostBomb")["statSets"][0]
    assert bomb["levels"]["20"]["values"] == [238, 358, 7, 100]
    assert dict(bomb["constantStats"])[radius] == 24 and bomb["levels"]["20"]["critChance"] == 13
    assert primary("ElementalWeakness")["statSets"][0]["levels"]["20"]["values"] == [9000, 31, -59, 0]
    wind, gale = gems["gem.WindDancer"]["effects"]
    assert wind["levels"]["20"]["spiritReservationFlat"] == 30 and not wind["qualityStats"]
    assert gale["grantedEffectId"] == "TriggeredWindDancerPlayer" and gale["qualityStats"] == [[radius, .2, []]]
    assert gale["levels"]["20"]["baseMultiplier"] == .82 and gale["levels"]["20"]["cooldown"] == .25
    assert primary("GhostDance")["statSets"][0]["levels"]["20"]["values"] == [10100]
    cry, corpse = gems["gem.InfernalCry"]["effects"]
    assert cry["levels"]["20"]["cooldown"] == 8 and corpse["grantedEffectId"] == "InfernalCryCorpseExplosionPlayer"
    assert corpse["levels"]["20"]["baseMultiplier"] == 1.81 and "cost" not in corpse["levels"]["20"]
    assert primary("WhispersOfTheDamned")["statSets"][0]["levels"]["20"]["values"] == [49, 8000]


def test_batch_support_gates_families_and_costs(candidate):
    gems = candidate["gems"]
    for key, types, excluded, stat, amount, multiplier in (
        ("MagnifiedArea2", ["Area", "MinionsCanExplode"], [], "base_skill_area_of_effect_+%", 45, 130),
        ("ProlongedDuration2", ["Duration"], [], "support_more_duration_skill_effect_duration_+%_final", 35, 120),
        ("CooldownRecovery2", ["Cooldown", "AffectedByCooldownRate"], [],
         "support_cooldown_reduction_cooldown_recovery_+%", 40, 130),
        ("RapidAttacks2", ["Attack"], ["Herald", "NoAttackOrCastTime"], "attack_speed_+%", 20, 100),
        ("ElementalArmament2", ["Attack", "Hit", "AND"], [], "support_attack_skills_elemental_damage_+%_final", 25, 120),
        ("CloseCombat2", ["Attack", "Hit", "AND"], [], "support_close_combat_attack_damage_+%_final_from_distance", 30, 120),
    ):
        gem = gems["sup." + key]
        effect, = gem["effects"]
        assert gem["displayGrade"] == "II" and gem["source"]["gemFamily"]
        assert effect["requireSkillTypes"] == types and effect["excludeSkillTypes"] == excluded
        assert effect["statSets"][0]["constantStats"] == [[stat, amount]]
        assert effect["levels"]["1"]["costMultiplier"] == multiplier / 100
        assert effect["levels"]["1"]["manaMultiplier"] == multiplier - 100
    assert gems["sup.MagnifiedArea2"]["source"]["gemFamily"] == gems["sup.MagnifiedArea1"]["source"]["gemFamily"]


def test_batch_world_weapon_and_support_identity(candidate):
    world = compiler.review.DEFAULT_GAME.with_name(f"out-{CLIENT_VERSION}-world")
    if not world.is_dir():
        pytest.skip("Optional local 1.0.1 world snapshot unavailable")

    def table(name):
        return json.loads((world / compiler.review.table_path(name)).read_bytes())

    weapons = table("activeskillweaponrequirement")
    for key, expected in compiler.batch_game10.WEAPONS.items():
        if key:
            row, = [row for row in weapons if row["Id"] == key]
            assert tuple(v["Id"] for v in row["WieldableClasses"]["Ids"]) == expected
    families, supports = table("supportgemfamily"), table("supportgems")
    for key in compiler.batch_game10.FAMILIES:
        gem = candidate["gems"][key]
        row, = [row for row in supports if row["SkillGem"]["Id"]["Id"] == gem["source"]["gameId"]]
        assert row["Family"]["Ids"] == gem["effects"][0]["gemFamily"]
        family, = [f for f in families if f["Id"] in row["Family"]["Ids"]]
        assert family["Text"] == gem["source"]["gemFamily"]


def test_batch_rejects_changed_inputs(candidate):
    batch, review = compiler.batch_game10, compiler.review
    tables, hashes = review.read_indexed_tables(review.DEFAULT_GAME, review.DEFAULT_EXTRA)
    sources = batch.index_sources(tables, review.DEFAULT_GAME, hashes)
    progression = batch.gem_progression(review.DEFAULT_EXTRA, hashes)
    for key, path, replacement in (
        ("gem.FreezingMark", ("baseKo", "Name"), "징표"),
        ("gem.Snipe", ("effects", "SnipePlayer", "quality", "ApplyToStatSets"), [1, 2]),
        ("gem.Engage", ("effects", "EngagePlayer", "sets", "EngageShockwavePlayer", 0, "IgnoredStats"), []),
        ("gem.FrostBomb", ("effects", "FrostBombPlayer", "sets", "FrostBombPlayer", 1, 39, "BaseResolvedValues"), [1, 1]),
        ("gem.WindDancer", ("effects", "TriggeredWindDancerPlayer", "levels", 30, "Cooldown"), 100),
        ("gem.InfernalCry", ("variant", "AdditionalGrantedEffects"), []),
        ("sup.RapidAttacks2", ("effects", "SupportRapidAttacksPlayerTwo", "granted", "ExcludedActiveSkillTypes"), []),
        ("sup.CloseCombat2", ("effects", "SupportCloseCombatPlayerTwo", "levels", 1, "CostMultiplier"), 121),
    ):
        rows = deepcopy(batch.selected_rows(key, sources))
        assert batch.compile_gem(key, rows, progression) == candidate["gems"][key]
        target = rows
        for field in path[:-1]:
            target = target[field]
        target[path[-1]] = replacement
        with pytest.raises(ValueError, match=key):
            batch.compile_gem(key, rows, progression)


def test_popular_identity_help_references_and_curves(candidate):
    popular = compiler.popular_game10
    assert len(popular.CATALOG) == 64 and popular.CATALOG.keys() == popular.HELP.keys()
    assert {k for k in candidate["meta"]["clientSourceSha256"] if k.startswith("world/")} == {
        "world/" + compiler.review.table_path(name) for name in popular.world_data.WORLD}

    def tokens(text):
        return {s.removeprefix("-").partition("/")[0] for s in re.findall(r"{([^{}]+)}", text)}

    for key, entry in popular.CATALOG.items():
        gem = candidate["gems"][key]
        assert (gem["name"], gem["nameKo"], gem["shape"], gem["defaultInput"]) == (
            entry.name, entry.korean, entry.shape, entry.control)
        assert tuple(e["grantedEffectId"] for e in gem["effects"]) == entry.effects
        assert gem["source"]["gameId"] == entry.item
        count = 1 if key.startswith("sup.") else 40
        assert len(gem["references"]) == sum(len(e["statSets"]) for e in gem["effects"]) - 1
        assert all(r["condition"] and r["conditionSource"]["key"] for r in gem["references"])
        for effect in gem["effects"]:
            assert effect["color"] == entry.colour
            assert set(effect["levels"]) == {str(n) for n in range(1, count + 1)}
            for s in effect["statSets"]:
                assert s["levels"].keys() == effect["levels"].keys()
                known = [k for k, v in s["constantStats"]] + s["stats"]
                assert len(known) == len(set(known))
                assert len({len(row["values"]) for row in s["levels"].values()}) == 1
                for row in s["levels"].values():
                    assert row["statInterpolation"] == [1] * len(row["values"])
        assert gem["helpKo"] and "품질" not in gem["helpKo"]
        known = {stat for s in gem["effects"][0]["statSets"] for stat in named(s, 1)}
        assert tokens(gem["helpKo"]) <= known
        if key.startswith("gem."):
            quality = {v[0] for e in gem["effects"] for v in e["qualityStats"] if v[0] != "dummy_stat_display_nothing"}
            assert quality and tokens(gem["qualityHelpKo"]) == quality
        else:
            assert tokens(gem["effectKo"]) and gem["displayGrade"] == ("III" if key == "sup.Rage3" else "II")


def test_popular_stat_overrides_level_switches_and_resource_units(candidate):
    gems = candidate["gems"]

    def first(key):
        return gems["gem." + key]["effects"][0]

    shock = first("ShockAndAwe")["statSets"][0]
    assert shock["levels"]["1"]["values"] == [1, 7, 0, 0]
    assert shock["levels"]["20"]["values"] == [0, 0, 2, 47]
    for s in first("BloodiedBlade")["statSets"]:
        assert named(s, 7)["stun_threshold_+%_while_channelling"] > 0
        assert named(s, 8)["stun_threshold_+%_while_channelling"] == 0
    radius = "active_skill_base_area_of_effect_radius"
    fissure = named(first("ForgeHammer")["statSets"][1], 20)
    assert fissure["active_skill_base_physical_damage_%_to_convert_to_fire"] == 70
    assert (fissure[radius], fissure["base_skill_effect_duration"]) == (10, 8000)
    assert named(first("Earthshatter")["statSets"][1], 20)[radius] == 10
    assert [s["levels"]["1"]["critChance"] for s in first("Firestorm")["statSets"]] == [7, 12, 9]
    assert [s["levels"]["1"]["critChance"] for s in first("FrostWall")["statSets"]] == [11, 9]
    assert first("ManaTempest")["levels"]["20"]["cost"] == {"ManaPercentPerMinute": 60}
    assert first("ResonatingShield")["levels"]["1"]["cost"] == {"ManaPerMinute": 417}
    assert named(first("ResonatingShield")["statSets"][0], 1)["base_attack_time_ms"] == 800
    assert named(first("LeapSlam")["statSets"][0], 1)["additional_weapon_base_attack_time_ms"] == 650
    ammo, hit = gems["gem.IncendiaryShot"]["effects"]
    assert "cost" not in ammo["levels"]["1"] and hit["levels"]["1"]["cost"] == {"Mana": 5}
    assert [s["index"] for s in hit["statSets"]] == [2, 3]
    assert hit["levels"]["1"]["damageEffectiveness"] == hit["levels"]["1"]["baseMultiplier"] == .11
    assert first("OilGrenade")["levels"]["1"]["storedUses"] == 3
    assert first("OilGrenade")["levels"]["1"]["cooldown"] == 4
    assert first("GladiatorsProwess")["weaponRequirement"] == "Dual Swords"
    assert first("GladiatorsProwess")["weaponTypes"] == ["One Hand Sword", "Two Hand Sword"]
    assert gems["gem.ProjectedMirage"]["effects"][1]["weaponTypes"] == ["Bow", "Spear", "Crossbow"]
    assert gems["sup.AncestralCall2"]["effects"][0]["levels"]["1"]["costMultiplier"] == 1.2
    assert gems["sup.AbundantRemnants2"]["effects"][0]["gemFamily"] == ["AdditionalRemnants"]
    assert gems["sup.Efficiency2"]["effects"][0]["excludeSkillTypes"] == ["Persistent"]


def test_popular_companions_match_monster_level_40(candidate):
    gems = candidate["gems"]

    def stats_at_20(key, index):
        return named(gems["gem." + key]["effects"][index]["statSets"][0], 20)

    wolf = stats_at_20("Pounce", 3)
    swarm = stats_at_20("RavenousSwarm", 0)
    mage, command = (stats_at_20("SkeletalStormMage", i) for i in range(2))
    assert all(s["minion_level"] == 40 for s in (wolf, swarm, mage, command))
    assert [s["minion_maximum_life"] for s in (wolf, swarm, mage)] == [2739, 1743, 1319]
    assert (wolf["minion_attack_time_ms"], wolf["wolf_leap_cooldown_ms"]) == (800, 7000)
    assert (swarm["minion_minimum_physical_damage"], swarm["minion_maximum_physical_damage"]) == (119, 222)
    assert (swarm["apply_X_armour_break_on_hit"], swarm["global_poison_on_hit"]) == (127, 1)
    for s, low, high, cast in [(mage, 21, 408, 1250), (command, 551, 3121, 2000)]:
        assert (s["spell_minimum_base_lightning_damage"], s["spell_maximum_base_lightning_damage"]) == (low, high)
        assert s["minion_cast_time_ms"] == cast
    assert mage["number_of_chains"] == 2 and command["minion_cooldown_ms"] == 5000


def test_popular_rejects_changed_client_identity_and_shared_quality(candidate):
    popular, batch, review = compiler.popular_game10, compiler.batch_game10, compiler.review
    tables, hashes = review.read_indexed_tables(review.DEFAULT_GAME, review.DEFAULT_EXTRA)
    sources = batch.index_sources(tables, review.DEFAULT_GAME, hashes, popular.ITEM_IDS)
    for key, path, replacement in (
        ("gem.Tornado", ("baseKo", "Name"), ""),
        ("gem.Firestorm", ("effects", "FirestormPlayer", "sets", "FirestormColdInfusionPlayer", 0, "IgnoredStats"), []),
        ("gem.ShockAndAwe", ("effects", "ShockAndAwePlayer", "sets", "ShockAndAwePlayer", 1, 3, "BaseResolvedValues"), [1, 1]),
        ("gem.Pounce", ("variant", "AdditionalGrantedEffects"), []),
        ("sup.Efficiency2", ("effects", "SupportEfficiencyPlayerTwo", "granted", "ExcludedActiveSkillTypes"), []),
    ):
        rows = deepcopy(batch.selected_rows(key, sources, popular.ITEM_IDS))
        target = rows
        for field in path[:-1]:
            target = target[field]
        target[path[-1]] = replacement
        with pytest.raises(ValueError, match=key):
            popular.compile_gem(key, rows, {}, {}, {})
    for key in ("gem.GladiatorsProwess", "gem.BloodiedBlade"):
        gem = deepcopy(candidate["gems"][key])
        gem["effects"][1]["qualityStats"] = [["unexpected", 1, []]]
        with pytest.raises(ValueError, match="ReadiedStancePlayer"):
            compiler.quality_game10.check_quality({**candidate["gems"], key: gem}, tables["grantedeffectqualitystats"])
