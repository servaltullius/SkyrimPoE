"""Compile the client 1.0 Snap gem for the development pack."""

from __future__ import annotations

import math

import preview_gems_poe2 as review
from rain_game10 import PROGRESSION_ID, gem_progression


CONTENT_ID = "gem.Snap"
ITEM_ID = "Metadata/Items/Gem/SkillGemColdSnap"
VARIANT_ID = "Snap"
EFFECT_ID = "SnapPlayer"
ACTIVE_ID = "snap"
CRITICAL = "base_spell_critical_strike_chance"
SECOND_RADIUS = "active_skill_base_secondary_area_of_effect_radius"
# One stat set per element. The runtime picks it by the ailment it consumes; the cold set also serves Frostbolts.
STAT_SETS = (
    ("SnapColdPlayer", "Cold", "cold", None),
    ("SnapLightningPlayer", "Lightning", "lightning", "When consuming Shock"),
    ("SnapFirePlayer", "Fire", "fire", "When consuming Ignite"),
)
ACTIVE_TYPES = frozenset((
    "Spell", "Hit", "Area", "Totemable", "Multicastable", "Triggerable", "Cold", "Fire", "Lightning", "Cascadable",
    "AreaSpell", "SkillConsumesFreeze", "SkillConsumesIgnite", "SkillConsumesShock", "UsableWhileMoving",
    "Unleashable", "GeneratesRemnants", "GeneratesInfusion",
))
CONSTANTS = {
    "active_skill_base_area_of_effect_radius": 16,
    SECOND_RADIUS: 32,
    "movement_speed_+%_final_while_performing_action": -70,
    "movement_speed_acceleration_+%_per_second_while_performing_action": 160,
    "movement_speed_while_performing_action_locked_duration_%": 50,
    "snap_proliferation_base_delay_ms": 50,
    "snap_proliferation_delay_range_ms": 200,
    "snap_maximum_proliferation_depth": 2,
}
IMPLICIT = {"can_perform_skill_while_moving", "is_area_damage", "skill_is_infusion_skill", "never_freeze",
            "never_shock", "never_ignite", "base_skill_show_average_damage_instead_of_dps"}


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
    if names != ["돌발", "돌발"]:
        raise ValueError("Snap Korean client names differ")
    return names[0]


def build_snap(tables, game, extra, hashes):
    set_ids = [row[0] for row in STAT_SETS]
    base = review.by_key(tables["baseitemtypes"], "Id", {ITEM_ID})[ITEM_ID]
    skill_gem, = [row for row in tables["skillgems"] if (row["BaseItemType"] or {}).get("Id") == ITEM_ID]
    variant = review.by_key(tables["gemeffects"], "Id", {VARIANT_ID})[VARIANT_ID]
    granted = review.by_key(tables["grantedeffects"], "Id", {EFFECT_ID})[EFFECT_ID]
    active = review.by_key(tables["activeskills"], "Id", {ACTIVE_ID})[ACTIVE_ID]
    sources = review.by_key(tables["grantedeffectstatsets"], "Id", set(set_ids))

    name = base["Name"]
    attributes = {f"req{alias}": skill_gem[f"{attribute}RequirementPercent"]
                  for alias, attribute in (("Str", "Strength"), ("Dex", "Dexterity"), ("Int", "Intelligence"))}
    tier, minimum = skill_gem["CraftingLevel"], skill_gem["MinLevelReq"]
    tags = review.ref_ids(variant, "GemTags")
    types = review.ref_ids(active, "ActiveSkillTypes")
    if (name != "Snap" or active["DisplayedName"] != name
            or base["ItemClass"]["Id"] != "Active Skill Gem"
            or not (base["DropLevel"] == minimum == 7) or tier != 3
            or skill_gem["GemType"]["Id"] != "ACTIVE" or skill_gem["GemColour"] != 3
            or skill_gem["ItemExperienceType"]["Id"] != PROGRESSION_ID
            or attributes != {"reqStr": 0, "reqDex": 0, "reqInt": 100}
            or review.ref_ids(skill_gem, "GemEffects") != [VARIANT_ID]
            or variant["GrantedEffect"]["Id"] != EFFECT_ID or variant["AdditionalGrantedEffects"]
            or tags != ["intelligence", "grants_active_skill", "spell", "area", "lightning", "cold", "fire", "payoff",
                        "remnant", "repeatable"]
            or granted["ActiveSkill"]["Id"] != ACTIVE_ID or granted["StatSet"]["Id"] != set_ids[0]
            or review.ref_ids(granted, "AdditionalStatSets") != set_ids[1:] or granted["IsSupport"]
            or granted["CastTime"] != 750 or review.ref_ids(granted, "CostTypes") != ["Mana"]
            or active["WeaponRequirements"] is not None or not active["IsManuallyCasted"]
            or len(types) != len(ACTIVE_TYPES) or set(types) != ACTIVE_TYPES):
        raise ValueError("Unexpected Snap client identity or skill definition")

    main = sources[set_ids[0]]
    constants = dict(zip(review.ref_ids(main, "ConstantStats"), main["ConstantStatsValues"], strict=True))
    implicit = review.ref_ids(main, "ImplicitStats")
    if (constants != CONSTANTS or len(main["ConstantStatsValues"]) != len(CONSTANTS)
            or len(implicit) != len(IMPLICIT) or set(implicit) != IMPLICIT or review.ref_ids(main, "IgnoredStats")):
        raise ValueError("Unexpected Snap client stat set")
    for set_id in set_ids[1:]:
        # The other elements inherit the main set except for its damage and the Frostbolt radius.
        ignored = set(review.ref_ids(sources[set_id], "IgnoredStats"))
        if (sources[set_id]["ConstantStatsValues"] or review.ref_ids(sources[set_id], "ImplicitStats")
                or not {SECOND_RADIUS, CRITICAL, "spell_minimum_base_cold_damage",
                        "spell_maximum_base_cold_damage"} <= ignored
                or ignored & (IMPLICIT | (CONSTANTS.keys() - {SECOND_RADIUS}))):
            raise ValueError(f"Unexpected Snap inherited stats: {set_id}")

    raw_levels = review.index_levels(tables["grantedeffectsperlevel"], "GrantedEffect", "Level", {EFFECT_ID})[EFFECT_ID]
    raw_stats = review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", set(set_ids))
    progression = gem_progression(extra, hashes)
    if any(set(rows) != set(range(1, 41)) for rows in (raw_levels, *raw_stats.values())):
        raise ValueError("Unexpected Snap client calculation levels")
    levels = {}
    stat_levels = {set_id: {} for set_id in set_ids}
    for number, row in sorted(raw_levels.items()):
        cost = row["CostAmounts"]
        if (len(cost) != 1 or type(cost[0]) is not int or cost[0] <= 0 or row["Reservation"] or row["Cooldown"]
                or row["StoredUses"] or not math.isfinite(row["ActorLevel"])):
            raise ValueError(f"Unexpected Snap client level {number}")
        criticals = {}
        for set_id, _, element, _ in STAT_SETS:
            values = raw_stats[set_id][number]
            damage = values["BaseResolvedValues"]
            stats = [f"spell_{bound}_base_{element}_damage" for bound in ("minimum", "maximum")]
            # The other elements write their critical chance as a difference from the main set.
            criticals[set_id] = (values["SpellCritChance"] + (0 if set_id == set_ids[0] else
                                 raw_stats[set_ids[0]][number]["SpellCritChance"])) / 100
            if (review.ref_ids(values, "GrantedEffects") != [EFFECT_ID] or review.ref_ids(values, "FloatStats") != stats
                    or review.ref_ids(values, "InterpolationBases") != ["DamageValue"] * 2
                    or values["AdditionalStatsValues"] or len(damage) != 2
                    or any(type(value) is not int for value in damage) or not 0 < damage[0] <= damage[1]
                    or not 0 < criticals[set_id] <= 100 or values["ActorLevel"] != row["ActorLevel"]):
                raise ValueError(f"Unexpected Snap client level {number}")
            stat_levels[set_id][str(number)] = {"actorLevel": values["ActorLevel"], "values": damage,
                                                "critChance": criticals[set_id], "statInterpolation": [1, 1]}
        requirement = max(minimum, progression[min(number, max(progression))])
        levels[str(number)] = {
            "critChance": criticals[set_ids[0]],
            "levelRequirement": requirement,
            "cost": {"Mana": cost[0]},
            "requirements": {key: review.gems.gem_requirement(requirement, value, False)
                             for key, value in attributes.items()},
        }

    set_path = review.table_path("grantedeffectstatsets")
    return {
        "name": name, "nameKo": translated_name(game, hashes), "contentId": CONTENT_ID, "shape": "S3",
        "displayGrade": None, "defaultInput": "proxySpell", "ready": True, "gemType": "Spell",
        "source": {"file": review.table_path("skillgems"), "key": ITEM_ID, "gameId": ITEM_ID,
                   "variantId": VARIANT_ID, "grantedEffectId": EFFECT_ID, "Tier": tier, "gemFamily": None},
        "tags": tags, "tagString": "AoE, Lightning, Cold, Fire, Payoff, Remnant, Repeatable",
        "attributeMultipliers": attributes, "naturalMaxLevel": len(progression), "calculationLevelCount": len(levels),
        "references": [{"field": f"additionalStatSet{index - 1}", "ref": set_id, "where": f"{set_path} {set_id}",
                        "condition": condition,
                        "conditionSource": {"file": review.table_path("activeskills"), "key": ACTIVE_ID,
                                            "field": "Description"},
                        "grantedEffectId": EFFECT_ID, "statSet": index}
                       for index, (set_id, _, _, condition) in enumerate(STAT_SETS, 1) if condition],
        "missingInSource": [],
        "helpKo": ("동결·감전·점화된 적을 겨누면 그 상태 이상을 소모해 반경 "
                   "{active_skill_base_area_of_effect_radius/10}m에 같은 원소의 폭발을 일으키고 주입 잔류물을 "
                   "남깁니다. 폭발에 맞은 적이 같은 상태 이상이면 그 적에게서도 한 번 더 터집니다. 날아가는 서리 "
                   "구체를 겨누면 구체를 반경 {active_skill_base_secondary_area_of_effect_radius/10}m로 터뜨립니다. "
                   "겨눌 대상이 없으면 시전되지 않습니다."),
        "qualityHelpKo": "{chance_%_to_spawn_another_infusion_remnant}% 확률로 주입 잔류물을 하나 더 남깁니다.",
        "effects": [{
            "name": name, "baseTypeName": name, "color": skill_gem["GemColour"],
            # Supports in the pack name the client type Hit "Damage".
            "skillTypes": [*types, "Damage"],
            "weaponTypes": [], "castTime": granted["CastTime"] / 1000,
            "qualityStats": [["chance_%_to_spawn_another_infusion_remnant", .5, []]],
            "altQualityStats": [["active_skill_area_of_effect_+%_final", 1, []]],
            "requireSkillTypes": [], "excludeSkillTypes": [], "addSkillTypes": [],
            "grantedEffectId": EFFECT_ID, "source": {"file": review.table_path("grantedeffects"), "key": EFFECT_ID},
            "support": False, "levels": levels, "statSets": [{
                "index": index, "label": label,
                "baseEffectiveness": sources[set_id]["BaseEffectiveness"],
                "incrementalEffectiveness": sources[set_id]["IncrementalEffectiveness"],
                "damageIncrementalEffectiveness": sources[set_id]["DamageIncrementalEffectiveness"],
                "statDescriptionScope": ACTIVE_ID, "baseFlags": {"spell": True, "area": True},
                "constantStats": [[stat, value] for stat, value in constants.items()
                                  if index == 1 or stat != SECOND_RADIUS],
                "stats": [f"spell_minimum_base_{element}_damage", f"spell_maximum_base_{element}_damage", *implicit],
                "levels": stat_levels[set_id],
            } for index, (set_id, label, element, _) in enumerate(STAT_SETS, 1)],
        }],
    }
