"""Compile the client 1.0 skills that equipment text refers to: War Banner, Sniper's Mark, Soul Offering, Fragmentation Rounds.

Each row of GEMS pins the identity, skill types, and constants the runtime was written for. A later client that
changes one of them stops the compiler, and the values that grow with the gem level are read from the client tables.
"""

from __future__ import annotations

from dataclasses import dataclass, field
import math

import preview_gems_poe2 as review
from rain_game10 import gem_progression


@dataclass(frozen=True)
class StatSet:
    id: str
    constants: dict
    implicit: tuple = ()  # required flags. The client may list more
    stats: tuple = ()     # one value per gem level
    index: int = 1
    label: str = ""
    flags: tuple = ()
    multiplier: bool = False
    own_multiplier: bool = False  # an additional set that replaces the damage multiplier of the effect
    ignored: tuple = ()   # stats of the first set that this one must not inherit


@dataclass(frozen=True)
class Effect:
    id: str
    active: str
    name: str
    name_ko: str
    cast_ms: int
    types: frozenset
    sets: tuple
    quality: tuple = ()
    alt_quality: tuple = ()
    mana: bool = False
    cooldown_ms: int = 0
    reservation: int = 0
    weapons: tuple = ()


@dataclass(frozen=True)
class Gem:
    content_id: str
    item: str
    variant: str
    name: str
    name_ko: str
    colour: int
    tier: int
    minimum: int
    attributes: tuple  # strength, dexterity, intelligence
    tags: tuple
    tag_string: str
    shape: str
    input: str
    gem_type: str
    help_ko: str
    quality_ko: str
    effects: tuple
    references: tuple = field(default=())  # (effect, condition, active skill)
    set_conditions: dict = field(default_factory=dict)  # when a second stat set applies


MOVING = {
    "movement_speed_+%_final_while_performing_action": -70,
    "movement_speed_acceleration_+%_per_second_while_performing_action": 160,
    "movement_speed_while_performing_action_locked_duration_%": 50,
}

WAR_BANNER = Gem(
    "gem.WarBanner", "Metadata/Items/Gem/SkillGemWarBanner", "WarBanner", "War Banner", "전쟁 깃발",
    4, 4, 11, (50, 50, 0),
    ("strength", "dexterity", "grants_active_skill", "banner", "buff", "persistent", "area", "aura", "duration", "conditional"),
    "Banner, Buff, Persistent, AoE, Aura, Duration, Conditional", "S8", "power", "Buff",
    ("켜 두면 공격이 적에게 맞을 때마다 영광이 쌓입니다. 영광 {active_skill_requires_X_glory}이 모이면 포효 키로 "
     "곁에 깃발을 {base_skill_effect_duration/1000}초 동안 세웁니다. 깃발의 반경 "
     "{active_skill_base_area_of_effect_radius/10}m 안에서는 공격 피해가 "
     "{base_skill_buff_attack_damage_+%_final_to_apply}% 증폭되고, 정확도가 "
     "{base_skill_buff_banner_accuracy_+%_to_apply}%, 공격 속도가 "
     "{base_skill_buff_banner_attack_speed_+%_to_apply}% 증가합니다. 동료는 공격 피해만 증폭됩니다."),
    "정신력 예약 효율이 {base_reservation_efficiency_+%}% 증가합니다.",
    (Effect("WarBannerReservationPlayer", "war_banner_reservation", "War Banner", "전쟁 깃발", 1000,
            frozenset(("OngoingSkill", "HasReservation", "Buff", "Persistent", "Area", "Duration", "Banner")),
            (StatSet("WarBannerReservationPlayer", {}, ("base_deal_no_damage",)),),
            (("base_reservation_efficiency_+%", .5, ()),), (("active_skill_area_of_effect_+%_final", 1.5, ()),),
            reservation=30),
     Effect("WarBannerPlayer", "war_banner", "War Banner", "전쟁 깃발", 500,
            frozenset(("Banner", "Area", "Duration", "UsableWhileMoving", "Buff", "Aura", "HasUsageCondition",
                       "UsableWhileShapeshifted", "CanGainGlory")),
            (StatSet("WarBannerPlayer", {
                "active_skill_requires_X_glory": 100, "active_skill_generates_mp_%_glory_per_attack_hit": 100,
                "glory_generated_from_unique_monsters_+%_final": -50},
                ("base_deal_no_damage", "active_skill_can_generate_glory_even_if_an_instance_of_this_skill_is_active"),
                ("base_skill_effect_duration", "base_skill_buff_attack_damage_+%_final_to_apply",
                 "base_skill_buff_banner_accuracy_+%_to_apply", "base_skill_buff_banner_attack_speed_+%_to_apply",
                 "active_skill_base_area_of_effect_radius"), label="Banner", flags=("area",)),))),
    references=(("WarBannerPlayer", "Plant the banner at maximum Glory", "war_banner"),))

SNIPERS_MARK = Gem(
    "gem.SnipersMark", "Metadata/Items/Gems/SkillGemSnipersMark", "SnipersMark", "Sniper's Mark", "저격수의 징표",
    2, 7, 23, (0, 100, 0), ("dexterity", "grants_active_skill", "mark", "duration"), "Mark, Duration", "S13", "power", "Mark",
    ("겨눈 적에게 {base_skill_effect_duration/1000}초 동안 징표를 겁니다. 그 적이 다음에 받는 치명타는 징표를 소모해 "
     "치명타 피해가 {enemy_additional_critical_strike_multiplier_against_self}%p 늘어나고 격분 충전을 1개 줍니다. "
     "희귀한 적은 2개, 우두머리와 용은 3개를 줍니다. 징표는 한 번에 적 하나에만 걸립니다."),
    "징표가 더하는 치명타 피해가 {enemy_additional_critical_strike_multiplier_against_self}%p 늘어납니다.",
    (Effect("SnipersMarkPlayer", "snipers_mark", "Sniper's Mark", "저격수의 징표", 500,
            frozenset(("Totemable", "Multicastable", "Triggerable", "Duration", "UsableWhileMoving", "GeneratesCharges",
                       "Mark", "Cooldown", "Limit", "UsableWhileMounted")),
            (StatSet("SnipersMarkPlayer", {
                "base_skill_effect_duration": 8000, "number_of_marks_allowed_per_type": 1,
                "skill_specific_stat_description_mode": 1, **MOVING},
                ("base_deal_no_damage",), ("enemy_additional_critical_strike_multiplier_against_self",)),),
            (("enemy_additional_critical_strike_multiplier_against_self", .75, ()),),
            (("gem_quality_marked_enemy_damage_dealt_+%_final", -.5, ()),),
            mana=True, cooldown_ms=6000),))

SOUL_OFFERING = Gem(
    "gem.SoulOffering", "Metadata/Items/Gem/SkillGemSoulOffering", "SoulOffering", "Soul Offering", "영혼 공물",
    3, 13, 53, (0, 0, 100), ("intelligence", "grants_active_skill", "minion", "buff", "duration"),
    "Minion, Buff, Duration", "S13", "power", "Offering",
    ("겨눈 자신의 소환수를 뼈 가시로 꿰어 {base_skill_effect_duration/1000}초 동안 제자리에 묶습니다. "
     "그동안 플레이어의 주문 피해가 {power_offering_buff_spell_damage_+%}% 증가합니다. "
     "소환수가 죽거나 사라지면 효과가 곧바로 끝납니다. 공물은 하나만 유지됩니다."),
    "공물이 {base_skill_effect_duration}ms 더 오래갑니다.",
    (Effect("SoulOfferingPlayer", "soul_offering", "Soul Offering", "영혼 공물", 1000,
            frozenset(("Offering", "Minion", "Duration", "UsableWhileMoving", "Triggerable", "CreatesMinion", "Limit", "Buff")),
            (StatSet("SoulOfferingPlayer", {
                "base_number_of_power_offerings_allowed": 1, "base_skill_effect_duration": 6000, **MOVING},
                ("display_statset_no_hit_damage",), ("power_offering_buff_spell_damage_+%",)),),
            (("base_skill_effect_duration", 50, ()),), (("power_offering_buff_spell_damage_+%", 1, ()),), mana=True),))

FRAGMENTS = "FragmentationRoundsPlayer"
SHATTER = "FragmentationRoundsFreezeShatterPlayer"
FRAGMENTATION_ROUNDS = Gem(
    "gem.FragmentationRounds", "Metadata/Items/Gem/SkillGemFragmentationRounds", "FragmentationRounds",
    "Fragmentation Rounds", "파편 탄환", 4, 1, 1, (50, 50, 0),
    ("strength", "dexterity", "grants_active_skill", "attack", "ammunition", "projectile", "area", "payoff", "merging"),
    "Ammunition, Projectile, AoE, Payoff, Merging", "S7", "bowRelease", "Attack",
    ("석궁을 쏘면 볼트가 관통하는 파편 {base_number_of_projectiles}개로 흩어집니다. 같은 적에게 동시에 맞은 파편은 "
     "한 번의 적중으로 합쳐집니다. 동결된 적에게 맞으면 동결을 소모하고 반경 "
     "{active_skill_base_area_of_effect_radius/10}m에 얼음 파편이 터집니다."),
    "파편이 {base_number_of_projectiles}개 늘어납니다(10%마다 1개).",
    (Effect("FragmentationRoundsAmmoPlayer", "fragmentation_rounds_ammo", "Load Fragmentation Rounds", "파편 탄환 장전", 800,
            frozenset(("CrossbowAmmoSkill", "ReservesManually", "Attack", "Hit", "UsableWhileMoving", "DoesNotBreakStealth")),
            (StatSet("FragmentationRoundsAmmoPlayer", {
                "base_number_of_crossbow_bolts": 1, "action_allowed_queue_time_override_ms": 1000},
                ("base_deal_no_damage",), label="Ammunition"),),
            (("dummy_stat_display_nothing", 0, ()),), (("active_skill_reload_speed_+%_final", 5, ()),),
            weapons=("Crossbow",)),
     Effect(FRAGMENTS, "fragmentation_rounds", "Fragmentation Rounds", "파편 탄환", 1000,
            frozenset(("Attack", "Hit", "RangedAttack", "Projectile", "ProjectilesFromUser", "CrossbowSkill", "Totemable",
                       "UsableWhileMoving", "SkillConsumesFreeze", "Area", "MirageArcherCanUse", "Merging")),
            (StatSet(FRAGMENTS, {
                "projectiles_normal_distribution_height_mean": 3, "projectiles_normal_distribution_height_standard_deviation": 20,
                "projectiles_normal_distribution_spread_standard_deviation": 8,
                "action_required_target_facing_angle_tolerance_degrees": 90, "base_number_of_projectiles": 10,
                "projectile_distance_variance": 10, "active_skill_projectile_speed_+%_variation_final": 60,
                "active_skill_hit_damage_stun_multiplier_+%_final": 0, "enemy_phys_reduction_%_penalty_vs_hit": 0,
                "base_knockback_distance": 100, **MOVING},
                ("base_is_projectile", "projectiles_can_shotgun", "never_freeze"),
                ("projectile_base_number_of_targets_to_pierce",), index=2, label="Fragments",
                flags=("attack", "projectile"), multiplier=True),
             StatSet(SHATTER, {
                 "active_skill_base_area_of_effect_radius": 20, "skill_specific_stat_description_mode": 1,
                 "active_skill_base_physical_damage_%_to_convert_to_cold": 100},
                 ("is_area_damage", "projectiles_are_not_fired"), index=3, label="Freeze Shatter",
                 flags=("attack", "area"), multiplier=True, own_multiplier=True,
                 ignored=("base_number_of_projectiles", "disable_visual_hit_effect", "base_knockback_distance",
                          "projectile_base_number_of_targets_to_pierce", "projectiles_can_shotgun"))),
            (("base_number_of_projectiles", .1, ()),), (),
            mana=True, weapons=("Crossbow",))),
    references=((FRAGMENTS, "Fire the loaded bolt as fragments", "fragmentation_rounds"),),
    set_conditions={SHATTER: "Hitting a Frozen enemy consumes the Freeze"})

GEMS = {gem.content_id: gem for gem in (WAR_BANNER, SNIPERS_MARK, SOUL_OFFERING, FRAGMENTATION_ROUNDS)}


def check_korean_names(gem, game, hashes):
    paths = {review.table_path(f"korean/{table}") for table in ("baseitemtypes", "activeskills")}
    manifest = review.read_game_manifest(game, paths, required=True)
    wanted = {"baseitemtypes": ("Name", {gem.item: gem.name_ko}),
              "activeskills": ("DisplayedName", {effect.active: effect.name_ko for effect in gem.effects})}
    for table, (column, names) in wanted.items():
        path = review.table_path(f"korean/{table}")
        hashes[path] = manifest["files"][path]
        rows = review.by_key(review.checked_rows(game, path, hashes[path]), "Id", set(names))
        if {key: rows[key][column] for key in names} != names:
            raise ValueError(f"{gem.name} Korean client names differ")


def compile_set(gem, stat_set, source, raw_stats, actor_levels, granted):
    constants = list(zip(review.ref_ids(source, "ConstantStats"), source["ConstantStatsValues"], strict=True))
    implicit = review.ref_ids(source, "ImplicitStats")
    if (len(constants) != len(stat_set.constants) or dict(constants) != stat_set.constants
            or len(implicit) != len(set(implicit)) or not set(stat_set.implicit).issubset(implicit)
            or set(review.ref_ids(source, "IgnoredStats")) != set(stat_set.ignored)
            or source["UseSetAttackMulti"] != stat_set.own_multiplier or not math.isfinite(source["IncrementalEffectiveness"])):
        raise ValueError(f"Unexpected {gem.name} client stat set: {stat_set.id}")
    levels = {}
    for number, stats in sorted(raw_stats.items()):
        values, multiplier = stats["AdditionalStatsValues"], stats["BaseMultiplier"]
        if (granted not in review.ref_ids(stats, "GrantedEffects") or stats["FloatStats"]
                or tuple(review.ref_ids(stats, "AdditionalStats")) != stat_set.stats
                or review.ref_ids(stats, "StatInterpolations") != ["CONSTANT"] * len(stat_set.stats)
                or len(values) != len(stat_set.stats) or any(type(value) is not int or value <= 0 for value in values)
                or type(multiplier) is not int or multiplier <= -10_000 or (multiplier and not stat_set.multiplier)
                or stats["ActorLevel"] != actor_levels[number]):
            raise ValueError(f"Unexpected {gem.name} level {number}: {stat_set.id}")
        level = {"actorLevel": stats["ActorLevel"], "values": values, "statInterpolation": [1] * len(values)}
        if stat_set.multiplier:
            level["baseMultiplier"] = (10_000 + multiplier) / 10_000
        levels[str(number)] = level
    return {
        "index": stat_set.index, "label": stat_set.label or gem.name,
        "baseEffectiveness": source["BaseEffectiveness"], "incrementalEffectiveness": source["IncrementalEffectiveness"],
        "statDescriptionScope": granted, "baseFlags": {flag: True for flag in stat_set.flags},
        "constantStats": [list(pair) for pair in constants],
        "stats": [*stat_set.stats, *implicit], "levels": levels,
    }


def compile_effect(gem, effect, rows, required_levels, attributes):
    granted, active = rows["granted"][effect.id], rows["active"][effect.active]
    types = review.ref_ids(active, "ActiveSkillTypes")
    weapon = active["WeaponRequirements"]
    if (granted["ActiveSkill"]["Id"] != effect.active or granted["StatSet"]["Id"] != effect.sets[0].id
            or review.ref_ids(granted, "AdditionalStatSets") != [row.id for row in effect.sets[1:]]
            or granted["IsSupport"] or granted["CastTime"] != effect.cast_ms
            or review.ref_ids(granted, "CostTypes") != (["Mana"] if effect.mana else [])
            or active["DisplayedName"] != effect.name or ([weapon["Id"]] if weapon else []) != list(effect.weapons)
            or len(types) != len(effect.types) or set(types) != effect.types):
        raise ValueError(f"Unexpected {gem.name} client effect: {effect.id}")

    raw_levels = rows["levels"][effect.id]
    if set(raw_levels) != set(range(1, 41)) or any(set(rows["stats"][row.id]) != set(raw_levels) for row in effect.sets):
        raise ValueError(f"Unexpected {gem.name} calculation levels: {effect.id}")
    sets = [compile_set(gem, row, rows["sets"][row.id], rows["stats"][row.id],
                        {number: level["ActorLevel"] for number, level in raw_levels.items()}, effect.id)
            for row in effect.sets]
    levels = {}
    for number, row in sorted(raw_levels.items()):
        cost = row["CostAmounts"]
        valid_cost = len(cost) == 1 and type(cost[0]) is int and cost[0] > 0 if effect.mana else not cost
        if (not valid_cost or row["AttackTime"] != 0 or row["AttackSpeedMultiplier"] != 0
                or row["Cooldown"] != effect.cooldown_ms or row["StoredUses"] != (1 if effect.cooldown_ms else 0)
                or row["Reservation"] != effect.reservation or row["ReservationMultiplier"] != 100):
            raise ValueError(f"Unexpected {gem.name} level {number}: {effect.id}")
        requirement = required_levels[number]
        level = {"levelRequirement": requirement,
                 "requirements": {key: review.gems.gem_requirement(requirement, value, False)
                                  for key, value in attributes.items()}}
        if effect.mana:
            level["cost"] = {"Mana": cost[0]}
        if effect.cooldown_ms:
            level.update(cooldown=effect.cooldown_ms / 1000, storedUses=1)
        if effect.reservation:
            level["spiritReservationFlat"] = effect.reservation
        if effect.sets[0].multiplier:
            level["baseMultiplier"] = sets[0]["levels"][str(number)]["baseMultiplier"]
        levels[str(number)] = level
    return {
        "name": effect.name, "baseTypeName": effect.name, "color": gem.colour, "skillTypes": types,
        "weaponTypes": list(effect.weapons), "castTime": effect.cast_ms / 1000,
        "qualityStats": [[stat, value, list(chosen)] for stat, value, chosen in effect.quality],
        "altQualityStats": [[stat, value, list(chosen)] for stat, value, chosen in effect.alt_quality],
        "requireSkillTypes": [], "excludeSkillTypes": [], "addSkillTypes": [],
        "grantedEffectId": effect.id, "source": {"file": review.table_path("grantedeffects"), "key": effect.id},
        "support": False, "levels": levels, "statSets": sets,
    }


def build_gem(gem, tables, game, extra, hashes):
    base = review.by_key(tables["baseitemtypes"], "Id", {gem.item})[gem.item]
    skill_gem, = [row for row in tables["skillgems"] if (row["BaseItemType"] or {}).get("Id") == gem.item]
    variant = review.by_key(tables["gemeffects"], "Id", {gem.variant})[gem.variant]
    keys = ("Strength", "Dexterity", "Intelligence")
    if (base["Name"] != gem.name or base["ItemClass"]["Id"] != "Active Skill Gem"
            or not (base["DropLevel"] == skill_gem["MinLevelReq"] == gem.minimum) or skill_gem["CraftingLevel"] != gem.tier
            or skill_gem["GemType"]["Id"] != "ACTIVE" or skill_gem["GemColour"] != gem.colour
            or tuple(skill_gem[f"{key}RequirementPercent"] for key in keys) != gem.attributes
            or review.ref_ids(skill_gem, "GemEffects") != [gem.variant]
            or variant["GrantedEffect"]["Id"] != gem.effects[0].id
            or review.ref_ids(variant, "AdditionalGrantedEffects") != [effect.id for effect in gem.effects[1:]]
            or tuple(review.ref_ids(variant, "GemTags")) != gem.tags):
        raise ValueError(f"Unexpected {gem.name} client gem identity")
    check_korean_names(gem, game, hashes)

    effect_ids = {effect.id for effect in gem.effects}
    set_ids = {row.id for effect in gem.effects for row in effect.sets}
    rows = {
        "granted": review.by_key(tables["grantedeffects"], "Id", effect_ids),
        "active": review.by_key(tables["activeskills"], "Id", {effect.active for effect in gem.effects}),
        "sets": review.by_key(tables["grantedeffectstatsets"], "Id", set_ids),
        "levels": review.index_levels(tables["grantedeffectsperlevel"], "GrantedEffect", "Level", effect_ids),
        "stats": review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", set_ids),
    }
    progression = gem_progression(extra, hashes)
    maximum = max(progression)
    required_levels = {number: max(gem.minimum, progression[min(number, maximum)]) for number in range(1, 41)}
    attributes = dict(zip(("reqStr", "reqDex", "reqInt"), gem.attributes))
    description = {"file": review.table_path("activeskills"), "field": "ShortDescription"}
    references = [{"field": f"additionalGrantedEffectId{index}", "ref": effect, "where": review.table_path("gemeffects"),
                   "grantedEffectId": effect, "condition": condition, "conditionSource": {**description, "key": active}}
                  for index, (effect, condition, active) in enumerate(gem.references, 1)]
    references += [{"field": f"additionalStatSet{number}", "ref": row.id, "where": review.table_path("grantedeffects"),
                    "grantedEffectId": effect.id, "statSet": row.index, "condition": gem.set_conditions[row.id],
                    "conditionSource": {**description, "key": effect.active}}
                   for effect in gem.effects for number, row in enumerate(effect.sets[1:], 1)]
    return {
        "name": gem.name, "nameKo": gem.name_ko, "contentId": gem.content_id, "shape": gem.shape,
        "displayGrade": None, "defaultInput": gem.input, "ready": True, "gemType": gem.gem_type,
        "source": {"file": review.table_path("skillgems"), "key": gem.item, "gameId": gem.item, "variantId": gem.variant,
                   "grantedEffectId": gem.effects[0].id, "Tier": gem.tier, "gemFamily": None},
        "tags": list(gem.tags), "tagString": gem.tag_string, "attributeMultipliers": attributes,
        "naturalMaxLevel": maximum, "calculationLevelCount": len(required_levels),
        "references": references, "missingInSource": [], "helpKo": gem.help_ko, "qualityHelpKo": gem.quality_ko,
        "effects": [compile_effect(gem, effect, rows, required_levels, attributes) for effect in gem.effects],
    }


def build_all(tables, game, extra, hashes):
    return {key: build_gem(gem, tables, game, extra, hashes) for key, gem in GEMS.items()}
