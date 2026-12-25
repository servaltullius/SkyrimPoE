"""Compile the client 1.0 Rain of Arrows gem for the development pack."""

from __future__ import annotations

import math

import preview_gems_poe2 as review


CONTENT_ID = "gem.RainOfArrows"
ITEM_ID = "Metadata/Items/Gems/SkillGemRainOfArrows"
VARIANT_ID = "RainOfArrows"
EFFECT_ID = "RainOfArrowsPlayer"
ACTIVE_ID = "rain_of_arrows_new"
PROGRESSION_ID = "PoE2GemProgressionRegular"
PROJECTILES = "base_number_of_projectiles"
ACTIVE_TYPES = frozenset((
    "Attack", "Hit", "RangedAttack", "Rain", "Area", "ProjectileSpeed", "ProjectileNumber",
    "ConsumesCharges", "UsableWhileMoving", "SkillConsumesFrenzyChargesOnUse",
    "ProjectileNoCollision", "Sustained", "Bow", "GroundTargetedProjectile", "MirageArcherCanUse",
))
CONSTANTS = {
    "active_skill_base_area_of_effect_radius": 36,
    "active_skill_base_secondary_area_of_effect_radius": 7,
    "rain_of_arrows_projectile_count_multiplier_per_frenzy_charge": 150,
    "movement_speed_+%_final_while_performing_action": -70,
    "movement_speed_acceleration_+%_per_second_while_performing_action": 160,
    "movement_speed_while_performing_action_locked_duration_%": 50,
    "base_number_of_arrow_rains_allowed": 1,
    "rain_of_arrows_delay_per_arrow": 80,
    "rain_hit_delay_ms": 120,
    "skill_specific_stat_description_mode": 1,
    "rain_of_arrows_target_delay_ms": 1200,
}


def gem_progression(extra, hashes):
    path = "progression/" + review.table_path("itemexperienceperlevel")
    digest = review.ALL_FILES[path]
    rows = review.checked_rows(extra, path, digest)
    hashes[path] = digest
    curve = review.index_levels(rows, "ItemExperienceType", "ItemCurrentLevel", {PROGRESSION_ID})[PROGRESSION_ID]
    if set(curve) != set(range(1, 21)):
        raise ValueError("Unexpected natural gem progression")
    return {level: row["Level"] for level, row in curve.items()}


def translated_name(game, hashes):
    paths = {review.table_path(table) for table in ("korean/baseitemtypes", "korean/activeskills")}
    manifest = review.read_game_manifest(game, paths, required=True)
    names = []
    for table, identifier, field in (("baseitemtypes", ITEM_ID, "Name"), ("activeskills", ACTIVE_ID, "DisplayedName")):
        path = review.table_path(f"korean/{table}")
        digest = manifest["files"][path]
        rows = review.checked_rows(game, path, digest)
        hashes[path] = digest
        names.append(review.by_key(rows, "Id", {identifier})[identifier][field])
    if names != ["화살비", "화살비"]:
        raise ValueError("Rain of Arrows Korean client names differ")
    return names[0]


def build_rain_of_arrows(tables, game, extra, hashes):
    base = review.by_key(tables["baseitemtypes"], "Id", {ITEM_ID})[ITEM_ID]
    rows = [{"item": row["BaseItemType"]["Id"], **row} for row in tables["skillgems"]
            if (row["BaseItemType"] or {}).get("Id") == ITEM_ID]
    skill_gem = review.by_key(rows, "item", {ITEM_ID})[ITEM_ID]
    variant = review.by_key(tables["gemeffects"], "Id", {VARIANT_ID})[VARIANT_ID]
    granted = review.by_key(tables["grantedeffects"], "Id", {EFFECT_ID})[EFFECT_ID]
    active = review.by_key(tables["activeskills"], "Id", {ACTIVE_ID})[ACTIVE_ID]
    source_set = review.by_key(tables["grantedeffectstatsets"], "Id", {EFFECT_ID})[EFFECT_ID]

    name = base["Name"]
    attributes = {f"req{alias}": skill_gem[f"{attribute}RequirementPercent"]
                  for alias, attribute in (("Str", "Strength"), ("Dex", "Dexterity"), ("Int", "Intelligence"))}
    tier, minimum = skill_gem["CraftingLevel"], skill_gem["MinLevelReq"]
    tags = review.ref_ids(variant, "GemTags")
    types = review.ref_ids(active, "ActiveSkillTypes")
    if (name != "Rain of Arrows" or active["DisplayedName"] != name
            or base["ItemClass"]["Id"] != "Active Skill Gem"
            or not (base["DropLevel"] == minimum == 32) or tier != 9
            or skill_gem["GemType"]["Id"] != "ACTIVE" or skill_gem["GemColour"] != 2
            or skill_gem["ItemExperienceType"]["Id"] != PROGRESSION_ID
            or attributes != {"reqStr": 0, "reqDex": 100, "reqInt": 0}
            or review.ref_ids(skill_gem, "GemEffects") != [VARIANT_ID]
            or variant["GrantedEffect"]["Id"] != EFFECT_ID or variant["AdditionalGrantedEffects"]
            or tags != ["dexterity", "grants_active_skill", "attack", "projectile", "area", "sustained"]
            or granted["ActiveSkill"]["Id"] != ACTIVE_ID or granted["StatSet"]["Id"] != EFFECT_ID
            or granted["AdditionalStatSets"] or granted["IsSupport"]
            or granted["CastTime"] != 1000 or review.ref_ids(granted, "CostTypes") != ["Mana"]
            or active["WeaponRequirements"]["Id"] != "Bow" or not active["IsManuallyCasted"]
            or len(types) != len(ACTIVE_TYPES) or set(types) != ACTIVE_TYPES):
        raise ValueError("Unexpected Rain of Arrows client identity or skill definition")

    const_keys = review.ref_ids(source_set, "ConstantStats")
    constants = list(zip(const_keys, source_set["ConstantStatsValues"], strict=True))
    implicit = review.ref_ids(source_set, "ImplicitStats")
    if (len(const_keys) != len(CONSTANTS) or dict(constants) != CONSTANTS
            or len(implicit) != len(set(implicit))
            or not {"base_is_projectile", "is_area_damage"}.issubset(implicit)
            or source_set["UseSetAttackMulti"] or source_set["BaseEffectiveness"] != 0
            or not math.isfinite(source_set["IncrementalEffectiveness"])):
        raise ValueError("Unexpected Rain of Arrows client stat set")

    raw_levels = review.index_levels(tables["grantedeffectsperlevel"], "GrantedEffect", "Level", {EFFECT_ID})[EFFECT_ID]
    raw_stats = review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", {EFFECT_ID})[EFFECT_ID]
    progression = gem_progression(extra, hashes)
    if set(raw_levels) != set(raw_stats) or set(raw_levels) != set(range(1, 41)):
        raise ValueError("Unexpected Rain of Arrows client calculation levels")
    levels, stat_levels = {}, {}
    for number, row in sorted(raw_levels.items()):
        values = raw_stats[number]
        cost = row["CostAmounts"]
        projectiles = values["AdditionalStatsValues"]
        multi = values["BaseMultiplier"]
        if (len(cost) != 1 or type(cost[0]) is not int or cost[0] <= 0
                or row["AttackTime"] != 0 or row["AttackSpeedMultiplier"] != -20 or row["Reservation"] != 0
                or review.ref_ids(values, "GrantedEffects") != [EFFECT_ID]
                or review.ref_ids(values, "AdditionalStats") != [PROJECTILES]
                or review.ref_ids(values, "StatInterpolations") != ["CONSTANT"] or values["FloatStats"]
                or len(projectiles) != 1 or type(projectiles[0]) is not int or projectiles[0] <= 0
                or values["ActorLevel"] != row["ActorLevel"] or not math.isfinite(values["ActorLevel"])
                or type(multi) is not int or multi <= -10_000):
            raise ValueError(f"Unexpected Rain of Arrows client level {number}")
        requirement = max(minimum, progression[min(number, max(progression))])
        levels[str(number)] = {
            "attackSpeedMultiplier": row["AttackSpeedMultiplier"],
            "baseMultiplier": (10_000 + multi) / 10_000,
            "levelRequirement": requirement,
            "cost": {"Mana": cost[0]},
            "requirements": {key: review.gems.gem_requirement(requirement, value, False)
                             for key, value in attributes.items()},
        }
        stat_levels[str(number)] = {"actorLevel": values["ActorLevel"], "values": projectiles,
                                    "statInterpolation": [1]}

    name_ko = translated_name(game, hashes)
    return {
        "name": name, "nameKo": name_ko, "contentId": CONTENT_ID, "shape": "S7",
        "displayGrade": "None", "defaultInput": "bowRelease", "ready": True, "gemType": "Attack",
        "source": {"file": review.table_path("skillgems"), "key": ITEM_ID, "gameId": ITEM_ID,
                   "variantId": VARIANT_ID, "grantedEffectId": EFFECT_ID, "Tier": tier, "gemFamily": None},
        "tags": tags, "tagString": "Projectile, AoE, Sustained",
        "attributeMultipliers": attributes, "naturalMaxLevel": len(progression), "calculationLevelCount": len(levels),
        "references": [], "missingInSource": [],
        "helpKo": ("활로 화살 {base_number_of_projectiles}발을 퍼부어 대상 지역에 떨어뜨립니다. "
                   "각 화살은 무기 피해의 {@bowAttack}%를 줍니다. 화살비 반경 "
                   "{active_skill_base_area_of_effect_radius/10}m, 화살 한 발의 명중 반경 "
                   "{active_skill_base_secondary_area_of_effect_radius/10}m. 격분 충전을 소모하면 "
                   "발사체 개수가 {rain_of_arrows_projectile_count_multiplier_per_frenzy_charge}% 증폭됩니다. "
                   "기본 PoE 마나 {@mana}."),
        "qualityHelpKo": "화살이 {rain_of_arrows_arrow_speed_+%}% 빨리 떨어집니다.",
        "effects": [{
            "name": name, "baseTypeName": name, "color": skill_gem["GemColour"], "skillTypes": types,
            "weaponTypes": ["Bow"], "castTime": granted["CastTime"] / 1000,
            "qualityStats": [["rain_of_arrows_arrow_speed_+%", 1, []]],
            "altQualityStats": [["active_skill_damage_+%_final", 1, []]],
            "requireSkillTypes": [], "excludeSkillTypes": [], "addSkillTypes": [],
            "grantedEffectId": EFFECT_ID, "source": {"file": review.table_path("grantedeffects"), "key": EFFECT_ID},
            "support": False, "levels": levels, "statSets": [{
                "index": 1, "label": name, "baseEffectiveness": source_set["BaseEffectiveness"],
                "incrementalEffectiveness": source_set["IncrementalEffectiveness"],
                "statDescriptionScope": ACTIVE_ID, "baseFlags": {"attack": True, "projectile": True, "area": True},
                "constantStats": [list(pair) for pair in constants],
                "stats": [PROJECTILES, *implicit], "levels": stat_levels,
            }],
        }],
    }
