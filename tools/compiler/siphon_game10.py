"""Compile the client 1.0 Siphon Elements gem for the development pack."""

from __future__ import annotations

import math

import preview_gems_poe2 as review
from rain_game10 import gem_progression


CONTENT_ID = "gem.SiphonElements"
ITEM_ID = "Metadata/Items/Gem/SkillGemSiphonElements"
VARIANT_ID = "SiphonElements"
EFFECT_ID = "SiphonElementsPlayer"
ACTIVE_ID = "siphon_elements"
PICKUP_RANGE = "remnant_pickup_range_+%"
CONSTANTS = {
    "infusion_remnants_%_chance_to_spawn_cold_infusion_on_freezing_an_enemy": 5,
    "infusion_remnants_%_chance_to_spawn_fire_infusion_on_igniting_an_enemy": 5,
    "infusion_remnants_%_chance_to_spawn_lightning_infusion_on_shocking_an_enemy": 5,
}
ACTIVE_TYPES = frozenset((
    "Buff", "HasReservation", "TotemCastsAlone", "OngoingSkill", "Persistent", "GeneratesRemnants",
    "GeneratesInfusion", "Fire", "Cold", "Lightning", "AttackInPlace",
))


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
    if names != ["원소 착취", "원소 착취"]:
        raise ValueError("Siphon Elements Korean client names differ")
    return names[0]


def build_siphon_elements(tables, game, extra, hashes):
    base = review.by_key(tables["baseitemtypes"], "Id", {ITEM_ID})[ITEM_ID]
    skill_gem, = [row for row in tables["skillgems"] if (row["BaseItemType"] or {}).get("Id") == ITEM_ID]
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
    if (name != "Siphon Elements" or active["DisplayedName"] != name
            or base["ItemClass"]["Id"] != "Active Skill Gem"
            or not (base["DropLevel"] == minimum == 27) or tier != 8
            or skill_gem["GemType"]["Id"] != "ACTIVE" or skill_gem["GemColour"] != 3
            or attributes != {"reqStr": 0, "reqDex": 0, "reqInt": 100}
            or review.ref_ids(skill_gem, "GemEffects") != [VARIANT_ID]
            or variant["GrantedEffect"]["Id"] != EFFECT_ID or variant["AdditionalGrantedEffects"]
            or tags != ["intelligence", "grants_active_skill", "buff", "persistent", "lightning", "cold", "fire", "remnant"]
            or granted["ActiveSkill"]["Id"] != ACTIVE_ID or granted["StatSet"]["Id"] != EFFECT_ID
            or granted["AdditionalStatSets"] or granted["IsSupport"]
            or granted["CastTime"] != 0 or review.ref_ids(granted, "CostTypes")
            or active["WeaponRequirements"] is not None or active["IsManuallyCasted"]
            or len(types) != len(ACTIVE_TYPES) or set(types) != ACTIVE_TYPES):
        raise ValueError("Unexpected Siphon Elements client identity or skill definition")

    constants = list(zip(review.ref_ids(source_set, "ConstantStats"), source_set["ConstantStatsValues"], strict=True))
    if (len(constants) != len(CONSTANTS) or dict(constants) != CONSTANTS
            or review.ref_ids(source_set, "ImplicitStats") != ["base_deal_no_damage"]
            or source_set["UseSetAttackMulti"] or not math.isfinite(source_set["IncrementalEffectiveness"])):
        raise ValueError("Unexpected Siphon Elements client stat set")

    raw_levels = review.index_levels(tables["grantedeffectsperlevel"], "GrantedEffect", "Level", {EFFECT_ID})[EFFECT_ID]
    raw_stats = review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", {EFFECT_ID})[EFFECT_ID]
    progression = gem_progression(extra, hashes)
    if set(raw_levels) != set(raw_stats) or set(raw_levels) != set(range(1, 41)):
        raise ValueError("Unexpected Siphon Elements client calculation levels")
    levels, stat_levels = {}, {}
    for number, row in sorted(raw_levels.items()):
        values = raw_stats[number]
        pickup = values["AdditionalStatsValues"]
        spirit = row["Reservation"]
        if (row["CostAmounts"] or type(spirit) is not int or spirit <= 0 or row["ReservationMultiplier"] != 100
                or row["Cooldown"] != 0
                or review.ref_ids(values, "GrantedEffects") != [EFFECT_ID]
                or review.ref_ids(values, "AdditionalStats") != [PICKUP_RANGE]
                or review.ref_ids(values, "StatInterpolations") != ["CONSTANT"] or values["FloatStats"]
                or len(pickup) != 1 or type(pickup[0]) is not int or pickup[0] < 0
                or values["ActorLevel"] != row["ActorLevel"] or not math.isfinite(values["ActorLevel"])):
            raise ValueError(f"Unexpected Siphon Elements client level {number}")
        requirement = max(minimum, progression[min(number, max(progression))])
        levels[str(number)] = {
            "levelRequirement": requirement,
            "spiritReservationFlat": spirit,
            "requirements": {key: review.gems.gem_requirement(requirement, value, False)
                             for key, value in attributes.items()},
        }
        stat_levels[str(number)] = {"actorLevel": values["ActorLevel"], "values": pickup, "statInterpolation": [1]}

    return {
        "name": name, "nameKo": translated_name(game, hashes), "contentId": CONTENT_ID, "shape": "S8",
        "displayGrade": None, "defaultInput": "none", "ready": True, "gemType": "Buff",
        "source": {"file": review.table_path("skillgems"), "key": ITEM_ID, "gameId": ITEM_ID,
                   "variantId": VARIANT_ID, "grantedEffectId": EFFECT_ID, "Tier": tier, "gemFamily": None},
        "tags": tags, "tagString": "Persistent, Lightning, Cold, Fire, Remnant",
        "attributeMultipliers": attributes, "naturalMaxLevel": len(progression), "calculationLevelCount": len(levels),
        "references": [], "missingInSource": [],
        "helpKo": ("켜 두면 적을 점화·동결·감전시킬 때 "
                   "{infusion_remnants_%_chance_to_spawn_fire_infusion_on_igniting_an_enemy}% 확률로 "
                   "화염·냉기·번개 주입 잔류물이 떨어집니다. 가까이 가면 주입을 얻고, 주입은 20초 동안 "
                   "종류별로 3개까지 쌓입니다. 연쇄 번개·전기불꽃·화염구·얼음 폭발·서리 화살침·구형 번개가 "
                   "주입을 하나씩 소모해 강해집니다. 잔류물을 줍는 범위가 {remnant_pickup_range_+%}% 넓어집니다."),
        "qualityHelpKo": f"잔류물이 떨어질 확률이 {{{next(iter(CONSTANTS))}}}% 높아집니다.",
        "effects": [{
            "name": name, "baseTypeName": name, "color": skill_gem["GemColour"], "skillTypes": types,
            "weaponTypes": [], "castTime": granted["CastTime"] / 1000,
            "requireSkillTypes": [], "excludeSkillTypes": [], "addSkillTypes": [],
            "grantedEffectId": EFFECT_ID, "source": {"file": review.table_path("grantedeffects"), "key": EFFECT_ID},
            "qualityStats": [[stat, .1, []] for stat in sorted(CONSTANTS)],
            "altQualityStats": [[PICKUP_RANGE, 1.5, []]],
            "support": False, "levels": levels, "statSets": [{
                "index": 1, "label": name, "incrementalEffectiveness": source_set["IncrementalEffectiveness"],
                "statDescriptionScope": ACTIVE_ID, "baseFlags": [],
                "constantStats": [list(pair) for pair in constants],
                "stats": [PICKUP_RANGE, "base_deal_no_damage"], "levels": stat_levels,
            }],
        }],
    }
