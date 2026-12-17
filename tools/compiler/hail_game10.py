"""Compile the two client 1.0 effects of Hailstorm Rounds into one gem."""

from __future__ import annotations

import math

import preview_gems_poe2 as review
from rain_game10 import PROGRESSION_ID, gem_progression


CONTENT_ID = "gem.HailstormRounds"
ITEM_ID = "Metadata/Items/Gem/SkillGemHailstormRounds"
VARIANT_ID = "HailstormRounds"
AMMO_EFFECT = "HailstormRoundsAmmoPlayer"
ATTACK_EFFECT = "HailstormRoundsPlayer"
AMMO_ACTIVE = "hailstorm_rounds_ammo"
ATTACK_ACTIVE = "hailstorm_rounds"
EFFECT_IDS = {AMMO_EFFECT, ATTACK_EFFECT}
AMMO_STATS = ("base_number_of_crossbow_bolts",)
ATTACK_STATS = ("active_skill_hit_damage_freeze_multiplier_+%_final", "active_skill_chill_effect_+%_final")
AMMO_TYPES = {
    "CrossbowAmmoSkill", "ReservesManually", "Attack", "Hit", "UsableWhileMoving",
    "MirageArcherCanUse", "DoesNotBreakStealth",
}
ATTACK_TYPES = {
    "Attack", "Hit", "RangedAttack", "Area", "ProjectileNumber", "ProjectileSpeed",
    "CrossbowSkill", "Totemable", "Cold", "Sustained", "UsableWhileMoving",
    "ProjectileNoCollision", "Rain", "MirageArcherCanUse",
}
AMMO_CONSTANTS = {
    "action_allowed_queue_time_override_ms": 1000, "active_skill_reload_speed_+%_final": 150,
}
ATTACK_CONSTANTS = {
    "action_required_target_facing_angle_tolerance_degrees": 90,
    "base_number_of_projectiles": 1,
    "siege_cascade_fall_time_ms": 300,
    "active_skill_base_physical_damage_%_to_convert_to_cold": 80,
    "movement_speed_+%_final_while_performing_action": -70,
    "movement_speed_acceleration_+%_per_second_while_performing_action": 160,
    "movement_speed_while_performing_action_locked_duration_%": 50,
    "active_skill_base_area_of_effect_radius": 10,
    "active_skill_base_secondary_area_of_effect_radius": 40,
    "rain_hit_delay_ms": 200,
}
# The 1.0 client extracts do not include GrantedEffectQualityStats. These
# entries come from the pinned reference in PoB 0.26.0, Data/Skills/act_str.lua.
QUALITY_SOURCE = "PoE2 PoB 0.26.0 Data/Skills/act_str.lua"


def korean_names(game, hashes):
    base_path, active_path = (review.table_path(f"korean/{table}") for table in ("baseitemtypes", "activeskills"))
    manifest = review.read_game_manifest(game, {base_path, active_path}, required=True)
    base, active = (review.checked_rows(game, path, manifest["files"][path]) for path in (base_path, active_path))
    hashes.update({path: manifest["files"][path] for path in (base_path, active_path)})
    item = review.by_key(base, "Id", {ITEM_ID})[ITEM_ID]["Name"]
    acts = review.by_key(active, "Id", {AMMO_ACTIVE, ATTACK_ACTIVE})
    ammo, attack = (acts[key]["DisplayedName"] for key in (AMMO_ACTIVE, ATTACK_ACTIVE))
    if (item, ammo, attack) != ("우박폭풍 탄환", "우박폭풍 탄환 장전", "우박폭풍 탄환"):
        raise ValueError("Hailstorm Rounds Korean client names differ")
    return item, ammo


def compile_effect(granted, active, source, raw_levels, raw_stats, required_levels, attributes, *, ammo):
    effect_id = AMMO_EFFECT if ammo else ATTACK_EFFECT
    active_id = AMMO_ACTIVE if ammo else ATTACK_ACTIVE
    expected_types = AMMO_TYPES if ammo else ATTACK_TYPES
    expected_constants = AMMO_CONSTANTS if ammo else ATTACK_CONSTANTS
    stat_names = AMMO_STATS if ammo else ATTACK_STATS
    skill_types = review.ref_ids(active, "ActiveSkillTypes")
    if (granted["ActiveSkill"]["Id"] != active_id or granted["StatSet"]["Id"] != effect_id
            or granted["AdditionalStatSets"] or granted["IsSupport"] or granted["CastTime"] != 1000
            or review.ref_ids(granted, "CostTypes") != ([] if ammo else ["Mana"])
            or active["WeaponRequirements"]["Id"] != "Crossbow" or active["IsManuallyCasted"] != ammo
            or len(skill_types) != len(expected_types) or set(skill_types) != expected_types):
        raise ValueError(f"Unexpected Hailstorm Rounds client effect: {effect_id}")

    constant_names = review.ref_ids(source, "ConstantStats")
    constants = list(zip(constant_names, source["ConstantStatsValues"], strict=True))
    implicit = review.ref_ids(source, "ImplicitStats")
    required_flags = ({"active_skill_cannot_manually_reload", "base_deal_no_damage",
                       "crossbow_ammo_skill_passively_reloads_incrementally"} if ammo
                      else {"base_is_projectile", "is_area_damage"})
    if (len(constant_names) != len(expected_constants) or dict(constants) != expected_constants
            or len(implicit) != len(set(implicit)) or not required_flags.issubset(implicit)
            or source["UseSetAttackMulti"] or source["BaseEffectiveness"] != 1
            or not math.isfinite(source["IncrementalEffectiveness"])):
        raise ValueError(f"Unexpected Hailstorm Rounds client stat set: {effect_id}")

    if set(raw_levels) != set(raw_stats) or set(raw_levels) != set(range(1, 41)):
        raise ValueError(f"Unexpected Hailstorm Rounds calculation levels: {effect_id}")
    levels, stat_levels = {}, {}
    for number, row in sorted(raw_levels.items()):
        stats = raw_stats[number]
        values = stats["AdditionalStatsValues"]
        cost = row["CostAmounts"]
        multiplier = stats["BaseMultiplier"]
        speed = row["AttackSpeedMultiplier"]
        valid_cost = cost == [] if ammo else len(cost) == 1 and type(cost[0]) is int and cost[0] > 0
        if (not valid_cost or row["AttackTime"] != 0 or row["Reservation"] != 0
                or speed != (0 if ammo else -45) or type(multiplier) is not int or multiplier <= -10_000
                or (ammo and multiplier != 0)
                or review.ref_ids(stats, "GrantedEffects") != [effect_id]
                or tuple(review.ref_ids(stats, "AdditionalStats")) != stat_names or stats["FloatStats"]
                or review.ref_ids(stats, "StatInterpolations") != ["CONSTANT"] * len(stat_names)
                or len(values) != len(stat_names) or any(type(value) is not int or value <= 0 for value in values)
                or stats["ActorLevel"] != row["ActorLevel"] or not math.isfinite(stats["ActorLevel"])):
            raise ValueError(f"Unexpected Hailstorm Rounds level {number}: {effect_id}")
        requirement = required_levels[number]
        level = {"levelRequirement": requirement,
                 "requirements": {key: review.gems.gem_requirement(requirement, value, False)
                                  for key, value in attributes.items()}}
        if not ammo:
            level.update(attackSpeedMultiplier=speed, baseMultiplier=(10_000 + multiplier) / 10_000,
                         cost={"Mana": cost[0]})
        levels[str(number)] = level
        stat_levels[str(number)] = {"actorLevel": stats["ActorLevel"], "values": values,
                                    "statInterpolation": [1] * len(stat_names)}

    return {
        "name": active["DisplayedName"], "baseTypeName": active["DisplayedName"],
        "color": 4, "skillTypes": skill_types, "weaponTypes": ["Crossbow"],
        "castTime": granted["CastTime"] / 1000,
        "qualityStats": [["base_number_of_crossbow_bolts", .25, []]] if ammo
                        else [["dummy_stat_display_nothing", .001, []]],
        "altQualityStats": [] if ammo else [["active_skill_freeze_duration_+%_final", 2, []]],
        "requireSkillTypes": [], "excludeSkillTypes": [], "addSkillTypes": [],
        "grantedEffectId": effect_id, "source": {"file": review.table_path("grantedeffects"), "key": effect_id},
        "support": False, "levels": levels, "statSets": [{
            "index": 1 if ammo else 2, "label": "Ammunition" if ammo else "Impact",
            "baseEffectiveness": source["BaseEffectiveness"],
            "incrementalEffectiveness": source["IncrementalEffectiveness"],
            "statDescriptionScope": active_id,
            "baseFlags": {} if ammo else {"attack": True, "projectile": True, "area": True},
            "constantStats": [list(pair) for pair in constants],
            "stats": [*stat_names, *implicit], "levels": stat_levels,
        }],
    }


def build_hailstorm_rounds(tables, game, extra, hashes):
    base = review.by_key(tables["baseitemtypes"], "Id", {ITEM_ID})[ITEM_ID]
    rows = [{"item": row["BaseItemType"]["Id"], **row} for row in tables["skillgems"]
            if (row["BaseItemType"] or {}).get("Id") == ITEM_ID]
    skill_gem = review.by_key(rows, "item", {ITEM_ID})[ITEM_ID]
    variant = review.by_key(tables["gemeffects"], "Id", {VARIANT_ID})[VARIANT_ID]
    name = base["Name"]
    attributes = {f"req{alias}": skill_gem[f"{attribute}RequirementPercent"]
                  for alias, attribute in (("Str", "Strength"), ("Dex", "Dexterity"), ("Int", "Intelligence"))}
    minimum, tier = skill_gem["MinLevelReq"], skill_gem["CraftingLevel"]
    tags = review.ref_ids(variant, "GemTags")
    display_order = variant["GrantedEffectDisplayOrder"]
    if (name != "Hailstorm Rounds" or base["ItemClass"]["Id"] != "Active Skill Gem"
            or not (base["DropLevel"] == minimum == 42) or tier != 11
            or skill_gem["GemType"]["Id"] != "ACTIVE" or skill_gem["GemColour"] != 4
            or skill_gem["ItemExperienceType"]["Id"] != PROGRESSION_ID
            or attributes != {"reqStr": 50, "reqDex": 50, "reqInt": 0}
            or review.ref_ids(skill_gem, "GemEffects") != [VARIANT_ID]
            or variant["GrantedEffect"]["Id"] != AMMO_EFFECT
            or review.ref_ids(variant, "AdditionalGrantedEffects") != [ATTACK_EFFECT] or display_order != [1, 0]
            or tags != ["strength", "dexterity", "grants_active_skill", "attack", "ammunition",
                        "projectile", "area", "sustained", "cold"]):
        raise ValueError("Unexpected Hailstorm Rounds client gem identity")

    granted = review.by_key(tables["grantedeffects"], "Id", EFFECT_IDS)
    sets = review.by_key(tables["grantedeffectstatsets"], "Id", EFFECT_IDS)
    active = review.by_key(tables["activeskills"], "Id", {AMMO_ACTIVE, ATTACK_ACTIVE})
    raw_levels = review.index_levels(tables["grantedeffectsperlevel"], "GrantedEffect", "Level", EFFECT_IDS)
    raw_stats = review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", EFFECT_IDS)
    progression = gem_progression(extra, hashes)
    max_level = max(progression)
    required_levels = {number: max(minimum, progression[min(number, max_level)]) for number in range(1, 41)}
    effects = [
        compile_effect(granted[key], active[active_key], sets[key], raw_levels[key], raw_stats[key],
                       required_levels, attributes, ammo=ammo)
        for key, active_key, ammo in ((AMMO_EFFECT, AMMO_ACTIVE, True), (ATTACK_EFFECT, ATTACK_ACTIVE, False))
    ]
    name_ko, ammo_ko = korean_names(game, hashes)
    return {
        "name": name, "nameKo": name_ko, "contentId": CONTENT_ID, "shape": "S7",
        "displayGrade": "None", "defaultInput": "bowRelease", "ready": True, "gemType": "Attack",
        "source": {"file": review.table_path("skillgems"), "key": ITEM_ID, "gameId": ITEM_ID,
                   "variantId": VARIANT_ID, "grantedEffectId": AMMO_EFFECT, "Tier": tier, "gemFamily": None},
        "tags": tags, "tagString": "Ammunition, Projectile, AoE, Sustained, Cold",
        "attributeMultipliers": attributes, "naturalMaxLevel": max_level, "calculationLevelCount": len(required_levels),
        "grantedEffectDisplayOrder": display_order,
        "references": [{"field": "additionalGrantedEffectId1", "ref": ATTACK_EFFECT,
                        "where": review.table_path("gemeffects"), "grantedEffectId": ATTACK_EFFECT,
                        "condition": "Fire all loaded Hailstorm bolts",
                        "conditionSource": {"file": review.table_path("activeskills"), "key": ATTACK_ACTIVE,
                                            "field": "ShortDescription"}}],
        "missingInSource": [],
        "helpKo": (f"{ammo_ko}: 얼음 볼트를 최대 {{base_number_of_crossbow_bolts}}발까지 비축합니다. "
                   "장전한 볼트를 한꺼번에 발사하여 대상 지역에 비처럼 쏟아붓습니다."),
        "effects": effects,
    }
