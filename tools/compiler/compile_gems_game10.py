"""Build the offline 1.0 gem trial on the existing Skyrim runtime schema."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path

import preview_gems_poe2 as review
from client_version import CLIENT_VERSION, TRIAL_BUILD
import batch_game10
import popular_game10
import equipment_skills_game10
import hail_game10
import quality_game10
import rain_game10
import siphon_game10
import snap_game10
from cyclone_game10 import build_cyclone_trial


OUTPUT = TRIAL_BUILD / "trial-gems.json"
TRIAL_VERSION = "1.0-preview"
# Same skill, stat set, stat ID and unit on each side. Read already-resolved
# client damage. Later stat sets follow apply_inherited_damage.
BASE_DAMAGE = {
    "gem.Arc": ("ArcPlayer", "lightning"),
    "gem.BallLightning": ("BallLightningPlayer", "lightning"),
    "gem.Fireball": ("FireballPlayer", "fire"),
}
ADDITIONAL_STATS = {
    "gem.ChargeRegulation": ("ChargeRegulationPlayer", "charge_mastery_skill_speed_+%_with_frenzy_charges"),
    "gem.LightningArrow": ("LightningArrowPlayer", "lightning_arrow_maximum_number_of_extra_targets"),
}
ATTACK_SPEED = {
    "gem.Boneshatter": "BoneshatterPlayer",
    "gem.Earthquake": "EarthquakePlayer",
    "gem.LightningArrow": "LightningArrowPlayer",
    "gem.MoltenBlast": "MoltenBlastPlayer",
    "gem.StormcallerArrow": "StormcallerArrowPlayer",
}
CONSTANT_STATS = {
    "gem.ArcticArmour": ("ArcticArmourPlayer", ("active_skill_chill_effect_+%_final",
                                                "active_skill_hit_damage_freeze_multiplier_+%_final")),
    "gem.BallLightning": ("BallLightningPlayer", ("active_skill_shock_chance_+%_final",)),
    "sup.ControlledDestruction": ("SupportControlledDestructionPlayer",
                                  ("support_controlled_destruction_spell_damage_+%_final",)),
}
DEFERRED = {
    "gem.Cyclone": "The client weapon restrictions, movement penalty and Sand/Blood stance behavior need separate runtime mapping.",
    "gem.Archmage": "The runtime applies bonus mana after supports. The client stat gives the rate without aggregation order.",
    "gem.Boneshatter": "Per-target endurance charge generation needs its own runtime hook.",
    "gem.PoisonBurstArrow": "The client stat describes the cloud; the Skyrim path uses it for poison duration.",
    "gem.Earthquake": "Detonation and terrain mechanics are outside the attack speed update.",
    "gem.MoltenBlast": "Ignite-based armour break and dual-wield behavior need separate verification.",
    "sup.PinpointCritical": "The client has no engraving tier. The trial keeps Skyrim's tier-2 acquisition until a replacement is verified.",
}


# Consuming an infusion changes these spells. Only 1.0 has a gem that creates infusions, so only its help mentions them.
INFUSION_HELP = {
    "gem.Arc": " 번개 주입을 하나 소모하면 피해가 {arc_damage_+%_final_from_infusion_consumption}% 증폭되고 "
               "{arc_chains_gained_from_infusion_consumption}번 더 옮겨 갑니다.",
    "gem.Spark": " 냉기 주입을 하나 소모하면 냉기 피해를 더한 불꽃을 더 많이, 사방으로 뿌립니다.",
    "gem.Fireball": " 한 번에 여러 발을 쏘면 같은 적에게는 하나만 부딪힙니다. 폭발할 때 화염 주입을 하나 소모하면 그 자리에서 화염 화살을 사방으로 쏩니다.",
    "gem.FrostDarts": " 냉기 주입을 하나 소모하면 화살침이 적에게 박혔다가 터지며 얼음 덩이를 흩뿌립니다.",
    "gem.BallLightning": " 화염 주입을 하나 소모하면 구체가 점점 느려지며 지나간 자리에 점화 지대를 남기고, 사라질 때 폭발합니다.",
    "gem.IceNova": " 냉기 주입을 하나 소모하면 범위가 넓어지고 적을 냉각하는 얼음 지대를 남깁니다.",
}


def named_values(row, names, values):
    keys = review.ref_ids(row, names)
    if len(keys) != len(set(keys)):
        raise ValueError(f"Duplicate client stat in {names}")
    return dict(zip(keys, row[values], strict=True))


def require_numeric(value, stat):
    if type(value) not in (int, float):
        raise ValueError(f"Expected a numeric value for {stat}")
    return value


def apply_level_stats(target, source, effect_id, stat_names, *, resolved):
    slots = {stat: target["stats"].index(stat) for stat in stat_names if target["stats"].count(stat) == 1}
    if slots.keys() != set(stat_names):
        raise ValueError(f"Review baseline stat ownership: {effect_id}")
    levels_changed = 0
    for level, row in target["levels"].items():
        client = source[int(level)]
        if effect_id not in review.ref_ids(client, "GrantedEffects"):
            raise ValueError(f"Unexpected client stat-set owner: {effect_id}/{level}")
        if resolved:
            values = named_values(client, "FloatStats", "BaseResolvedValues")
            bases = dict(zip(review.ref_ids(client, "FloatStats"),
                             review.ref_ids(client, "InterpolationBases"), strict=True))
            if any(bases[stat] != "DamageValue" for stat in slots):
                raise ValueError(f"Unexpected client base damage unit: {effect_id}/{level}")
        else:
            values = named_values(client, "AdditionalStats", "AdditionalStatsValues")
        changed = False
        for stat, slot in slots.items():
            old = require_numeric(row["values"][slot], stat)
            value = require_numeric(values[stat], stat)
            if resolved and (value < 0 or values[stat_names[0]] > values[stat_names[1]]):
                raise ValueError(f"Invalid client damage range: {effect_id}/{level}")
            changed |= old != value
            row["values"][slot] = value
        levels_changed += changed
    return levels_changed


def level_damage(row, set_id, level):
    bases = dict(zip(review.ref_ids(row, "FloatStats"), review.ref_ids(row, "InterpolationBases"), strict=True))
    values = named_values(row, "FloatStats", "BaseResolvedValues")
    if row["StatSet"]["Id"] != set_id:
        raise ValueError(f"Unexpected client stat set: {set_id}/{level}")
    return {stat: require_numeric(value, stat) for stat, value in values.items() if bases[stat] == "DamageValue"}


def apply_inherited_damage(packed, client, levels, sets):
    """Give every later stat set the client's base damage.

    A later set starts from the first set's value, or from nothing when its IgnoredStats name the stat, and adds its
    own. The pack keeps the two parts as separate entries of the same stat, in that order.
    """
    effect = packed["effects"][0]
    main_id, *later = client["effects"][effect["grantedEffectId"]]["statSetIds"]
    if len(later) != len(effect["statSets"]) - 1:
        raise ValueError(f"Review the later stat sets: {main_id}")
    changes = {}
    for set_id, target in zip(later, effect["statSets"][1:], strict=True):
        ignored = set(review.ref_ids(sets[set_id], "IgnoredStats"))
        changed = 0
        for level, row in target["levels"].items():
            main = level_damage(levels[main_id][int(level)], main_id, level)
            own = level_damage(levels[set_id][int(level)], set_id, level)
            before = list(row["values"])
            for stat in main.keys() | own.keys():
                parts = ([0 if stat in ignored else main[stat]] if stat in main else []) + ([own[stat]] if stat in own else [])
                slots = [i for i, name in enumerate(target["stats"]) if name == stat]
                if len(slots) != len(parts):
                    raise ValueError(f"Review the inherited damage of {set_id}/{level}: {stat}")
                for slot, value in zip(slots, parts, strict=True):
                    row["values"][slot] = value
            changed += before != row["values"]
        changes[set_id] = changed
    return changes


def apply_constants(target, source, stat_names):
    values = named_values(source, "ConstantStats", "ConstantStatsValues")
    stats = target["constantStats"]
    baseline_stats = [pair[0] for pair in stats]
    if any(baseline_stats.count(stat) != 1 for stat in stat_names):
        raise ValueError(f"Review baseline constant stat ownership: {source['Id']}")
    changes = {}
    for pair in stats:
        stat, old = pair
        if stat in stat_names:
            value = require_numeric(values[stat], stat)
            if old != value:
                pair[1] = value
                changes[stat] = [old, value]
    return changes


def main_stat_set(packed, client, effect_id):
    effect = packed["effects"][0]
    client_ids = client["effects"][effect_id]["statSetIds"]
    if (effect["grantedEffectId"] != effect_id or client["clientIdentity"] != client["playableIdentity"]
            or not client_ids or client_ids[0] != effect_id or effect["statSets"][0]["index"] != 1):
        raise ValueError(f"Unexpected primary stat set: {effect_id}")
    return effect["statSets"][0]


def apply_attack_speed(packed, client, effect_id, levels):
    main_stat_set(packed, client, effect_id)
    changes = 0
    for level, row in packed["effects"][0]["levels"].items():
        raw = levels[int(level)]
        percent = raw["AttackSpeedMultiplier"]
        if raw["AttackTime"] != 0 or type(percent) is not int or percent <= -100:
            raise ValueError(f"Unexpected client attack timing: {effect_id}/{level}")
        changes += row["attackSpeedMultiplier"] != percent
        row["attackSpeedMultiplier"] = percent
    return changes


PENETRATION = ("sup.FirePenetration1", "sup.ColdPenetration", "sup.LightningPenetration")
ELEMENTAL = "base_penetrate_elemental_resistances_%"
ASH_DAMAGE = "herald_of_ash_%_overkill_damage_as_fire_attack_damage"
ARCHMAGE_GAIN = "archmage_all_damage_%_to_gain_as_lightning_to_grant_to_non_channelling_spells_per_100_max_mana"
CHAIN_BASELINE_PENALTY = "support_chain_hit_damage_+%_final"
CHAIN_FOLLOWUP_PENALTY = "support_chain_hit_damage_+%_final_after_chaining"
PLAGUE_ENEMIES = "skill_spreads_each_poison_X_times_across_available_targets_when_spreading_poisons"
CYCLONE_DUAL_SPEED = "active_skill_attack_speed_+%_final_while_dual_wielding"
CYCLONE_BOTH_WEAPONS = "display_skill_hits_with_both_weapons_when_dual_wielding"


def apply_hit_effects(gems, catalog, tables, game, hashes):
    applied = {}
    pen_id = "SupportElementalPenetrationPlayer"
    ash_id = "HeraldOfAshPlayer"
    burst_id = "HeraldOfAshOnKillPlayer"
    sets = review.by_key(tables["grantedeffectstatsets"], "Id", {pen_id, ash_id, burst_id})
    path = review.table_path("korean/baseitemtypes")
    hashes[path] = review.read_game_manifest(game, {path}, required=True)["files"][path]
    canonical = "Metadata/Items/Gems/SupportGemElementalPenetration"
    ids = {catalog[key]["clientIdentity"]["gameId"] for key in PENETRATION}
    names = review.by_key(review.checked_rows(game, path, hashes[path]), "Id", ids | {canonical})
    variants = review.by_key([{"item": row["BaseItemType"]["Id"], **row} for row in tables["skillgems"]
                              if row["BaseItemType"]], "item", ids | {canonical})
    for item in sorted(ids | {canonical}):
        row = variants[item]
        if (row["CraftingLevel"] != (2 if item == canonical else 0)
                or review.ref_ids(row, "GemEffects") != ["ElementalPenetrationSupport"]
                or row["IntelligenceRequirementPercent"] != 100 or row["GemColour"] != 3
                or names[item]["Name"] != names[canonical]["Name"]):
            raise ValueError(f"Review elemental penetration crafting identity: {item}")
    constants = named_values(sets[pen_id], "ConstantStats", "ConstantStatsValues")
    if constants != {ELEMENTAL: 30}:
        raise ValueError("Review elemental penetration units")
    # The current native hit classifier uses Damage (spells) and Attack (weapon hits).
    # Keep its expression only when it matches every adopted client active, including Ash.
    ash = gems["gem.HeraldOfAsh"]
    effect = ash["effects"][0]
    client = catalog["gem.HeraldOfAsh"]["effects"][ash_id]
    if client["statSetIds"] != [ash_id, burst_id] or effect["grantedEffectId"] != ash_id:
        raise ValueError("Unexpected Herald of Ash owner")
    effect["skillTypes"] = client["activeSkill"]["skillTypes"]
    activation, burst = effect["statSets"]
    if [activation["index"], burst["index"]] != [1, 2]:
        raise ValueError("Unexpected Herald of Ash stat set order")
    for target, name in ((activation, ash_id), (burst, burst_id)):
        raw = sets[name]
        target["constantStats"] = [list(pair) for pair in named_values(
            raw, "ConstantStats", "ConstantStatsValues").items()]
        target["stats"] = review.ref_ids(raw, "ImplicitStats")
    if "base_deal_no_damage" not in activation["stats"] or "always_ignite" not in burst["stats"]:
        raise ValueError("Review activation and on-kill damage flags")
    burst["stats"].insert(0, ASH_DAMAGE)
    levels = review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", {burst_id})
    for level, row in burst["levels"].items():
        source = levels[burst_id][int(level)]
        if ash_id not in review.ref_ids(source, "GrantedEffects"):
            raise ValueError("Wrong Herald explosion owner")
        percent = named_values(source, "AdditionalStats", "AdditionalStatsValues")[ASH_DAMAGE]
        if not 0 < percent <= 100:
            raise ValueError("Review overkill percentage")
        row["values"] = [percent]
    ash["helpKo"] = ("전령이 아닌 공격으로 적 최대 생명력의 {herald_of_ash_overkill_threshold_%}% 이상 초과 피해를 주어 처치하면 "
                     "주변에 초과 피해의 {" + ASH_DAMAGE + "}%를 화염 공격 피해로 주고 점화합니다.")
    applied["gem.HeraldOfAsh"] = {"trigger": burst_id, "levels": len(burst["levels"])}
    hit_types = ["Damage", "Attack", "CrossbowAmmoSkill"]
    for key, entry in catalog.items():
        if not key.startswith("gem."):
            continue
        primary = gems[key]["effects"][0]
        active = entry["effects"][entry["clientIdentity"]["grantedEffectId"]]["activeSkill"]
        if bool(set(primary["skillTypes"]).intersection(hit_types)) != ("Hit" in active["skillTypes"]):
            raise ValueError(f"Review Hit translation: {key}")
    for key in PENETRATION:
        entry = catalog[key]
        identity = entry["clientIdentity"]
        gem = gems[key]
        primary, = gem["effects"]
        info = entry["effects"][pen_id]
        if (identity["gameId"] != gem["source"]["gameId"] or identity["grantedEffectId"] != pen_id
                or identity["variantId"] != "ElementalPenetrationSupport" or info["statSetIds"] != [pen_id]
                or info["allowedSkillTypes"] != ["Hit"] or info["excludedSkillTypes"] or info["addedSkillTypes"]
                or info["costChangesFromPlayable"] or not info["isSupport"] or info["supportsGemsOnly"]
                or entry["attributeRequirementPercent"] != {"Strength": 0, "Dexterity": 0, "Intelligence": 100}):
            raise ValueError(f"Review common penetration support: {key}")
        name = entry["name"]
        gem.update(name=name, nameKo=names[identity["gameId"]]["Name"], tags=entry["gemTags"],
                   displayGrade="", tagString="Lightning, Cold, Fire",
                   attributeMultipliers={"reqStr": 0, "reqDex": 0, "reqInt": 100},
                   helpKo="명중 시 적의 화염·냉기·번개 저항을 {" + ELEMENTAL + "}% 관통합니다.",
                   effectKo="원소 저항 {" + ELEMENTAL + "}% 관통")
        gem["source"].update(identity, gemFamily=name)
        primary.update(name=name, grantedEffectId=pen_id, color=3, gemFamily=[identity["variantId"]],
                       requireSkillTypes=hit_types, excludeSkillTypes=[], addSkillTypes=[])
        stat_set, = primary["statSets"]
        stat_set.update(label=name, constantStats=[[ELEMENTAL, constants[ELEMENTAL]]])
        # Preserve all inventory IDs. Only the existing blue form represents the craftable variant.
        representative = key == "sup.ColdPenetration"
        source_id = canonical if representative else identity["gameId"]
        gem["source"].update(gameId=source_id, Tier=variants[source_id]["CraftingLevel"])
        applied[key] = {"effect": pen_id, "clientType": "Hit", "runtimeTypes": hit_types,
                        "previousGameId": identity["gameId"], "craftingSource": source_id}
    return applied


def apply_resource_level(row, client, support, owner):
    cost = client["cost"]
    mana = cost.get("Mana", 0)
    reservation = client["reservation"]
    multiplier = client["costMultiplierPercent"]
    if (cost.keys() - {"Mana"} or row.get("cost", {}).keys() - {"Mana"}
            or type(mana) is not int or mana < 0):
        raise ValueError(f"Unsupported client resource unit: {owner}")
    if (type(reservation) is not int or not 0 <= reservation < 2**32
            or client["reservationMultiplierPercent"] != 100
            or (reservation and "spiritReservationFlat" not in row)):
        raise ValueError(f"Unmapped client reservation: {owner}")
    if type(multiplier) is not int or multiplier <= 0 or (not support and multiplier != 100):
        raise ValueError(f"Unsupported client cost multiplier: {owner}")
    if cost:
        row["cost"] = cost.copy()
    else:
        row.pop("cost", None)
    if "spiritReservationFlat" in row:
        row["spiritReservationFlat"] = reservation
    if support:
        if multiplier != 100 or "manaMultiplier" in row:
            row["manaMultiplier"] = multiplier - 100
        row["costMultiplier"] = multiplier / 100


def apply_resources(gems, catalog, action):
    verified = 0
    extra_levels = {}
    for key, gem in gems.items():
        if key == "gem.Cyclone":
            continue
        for effect in gem["effects"]:
            effect_id = effect["grantedEffectId"]
            client = catalog[key]["effects"][effect_id]
            if client["isSupport"] != effect["support"]:
                raise ValueError(f"Client effect support classification differs: {key}/{effect_id}")
            source = client["costLevels"]
            baseline_levels = {int(level) for level in effect["levels"]}
            if baseline_levels - source.keys():
                raise ValueError(f"Missing client resource rows: {key}/{effect_id}")
            if client_only := sorted(source.keys() - baseline_levels):
                extra_levels[effect_id] = client_only
            changes = 0
            for level, row in effect["levels"].items():
                old = row.copy()
                apply_resource_level(row, source[int(level)], effect["support"], f"{key}/{effect_id}/{level}")
                changes += old != row
                verified += 1
            if changes:
                action.setdefault(key, {}).setdefault("changedResourceRows", {})[effect_id] = changes
    return {"verifiedRuntimeRows": verified, "clientOnlyLevels": extra_levels}


def apply_archmage_rates(gems, catalog, tables, action):
    key, effect_id = "gem.Archmage", "ArchmagePlayer"
    target = main_stat_set(gems[key], catalog[key], effect_id)
    sets = review.by_key(tables["grantedeffectstatsets"], "Id", {effect_id})
    source = review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", {effect_id})
    constants = apply_constants(target, sets[effect_id], (ARCHMAGE_GAIN,))
    rates = apply_level_stats(target, source[effect_id], effect_id, (review.ARCHMAGE,), resolved=False)
    if constants or rates:
        action[key] = {"changedRateRows": rates, "constantStats": constants}
    offset = target["stats"].index(review.ARCHMAGE)
    return {"gainAsLightningPer100Mana": dict(target["constantStats"])[ARCHMAGE_GAIN],
            "additionalManaPerMyriad": {level: target["levels"][level]["values"][offset] for level in ("1", "20", "40")}}


STUN_POWER = "surpassing_chance_x%_to_gain_endurance_charge_per_monster_power_on_heavy_stun"


def apply_enduring_impact(gems, catalog, tables):
    applied = {}
    for tier, suffix, chance in ((1, "One", 10), (2, "Two", 15)):
        key = f"sup.EnduringImpact{tier}"
        effect_id = "SupportHeavyStunEndurancePlayer" + suffix
        target = main_stat_set(gems[key], catalog[key], effect_id)
        effect, = gems[key]["effects"]
        source = catalog[key]["effects"][effect_id]
        row = review.by_key(tables["grantedeffectstatsets"], "Id", {effect_id})[effect_id]
        constants = named_values(row, "ConstantStats", "ConstantStatsValues")
        # apply_hit_effects has verified the native Hit expression over the whole catalog.
        if (not source["isSupport"] or source["supportsGemsOnly"] or source["allowedSkillTypes"] != ["Hit"]
                or source["excludedSkillTypes"] or source["addedSkillTypes"] != ["GeneratesCharges"]
                or set(effect["requireSkillTypes"]) != {"Damage", "Attack", "CrossbowAmmoSkill"}
                or effect["excludeSkillTypes"] or target["stats"] or review.ref_ids(row, "ImplicitStats")
                or constants != {STUN_POWER: chance}):
            raise ValueError(f"Review heavy stun power rules: {key}")
        target["constantStats"] = [[STUN_POWER, chance]]
        effect["addSkillTypes"] = source["addedSkillTypes"]
        gems[key]["helpKo"] = ("강한 기절을 일으키면 적 위력 1당 {" + STUN_POWER +
                               "}% 확률로 인내 충전을 얻습니다. 보스를 강하게 기절시키면 " + str(chance // 5) + "개를 얻습니다.")
        gems[key]["effectKo"] = "강한 기절에 인내 충전, 위력 1당 {" + STUN_POWER + "}%"
        applied[key] = {"effect": effect_id, "constantStats": constants}
    return applied


def apply_chain_support(gem, client, client_set):
    effect_id = "SupportChainPlayer"
    target = main_stat_set(gem, client, effect_id)
    effect, = gem["effects"]
    source = client["effects"][effect_id]
    if (source["statSetIds"] != [effect_id] or not source["isSupport"] or not effect["support"]
            or source["activeSkill"] is not None or source["supportsGemsOnly"]
            or source["allowedSkillTypes"] != ["Chains", "Projectile"]
            or effect["requireSkillTypes"] != source["allowedSkillTypes"]
            or effect["excludeSkillTypes"] != source["excludedSkillTypes"]
            or effect["addSkillTypes"] != source["addedSkillTypes"]):
        raise ValueError("Review Chain support eligibility")
    constants = named_values(client_set, "ConstantStats", "ConstantStatsValues")
    if (client_set["Id"] != effect_id or review.ref_ids(client_set, "ImplicitStats")
            or target["stats"]
            or target["constantStats"] != [["number_of_chains", 1], [CHAIN_BASELINE_PENALTY, -30]]
            or constants != {"number_of_chains": 1, CHAIN_FOLLOWUP_PENALTY: -30}):
        raise ValueError("Review Chain support follow-up stats")
    target["constantStats"] = [list(pair) for pair in constants.items()]
    gem["helpKo"] = ("투사체가 {number_of_chains}번 더 연쇄합니다. "
                     "연쇄 후 명중 피해가 {-" + CHAIN_FOLLOWUP_PENALTY + "}% 감소합니다.")
    gem["effectKo"] = "{number_of_chains}번 연쇄, 연쇄 뒤 피해 {" + CHAIN_FOLLOWUP_PENALTY + "}%"
    return {"effect": effect_id, "constantStats": constants}


PINPOINT_CRIT_STATS = {
    "support_pinpoint_critical_strike_chance_+%_final": 60,
    "support_pinpoint_critical_strike_multiplier_+%_final": -30,
}
BRUTALITY_GAIN = "non_skill_base_all_damage_%_to_gain_as_physical"
BRUTALITY_ELEMENTAL = "support_steel_infusion_elemental_damage_+%_final"


def pinpoint_acquisition_evidence(gem, client, tables):
    effect_id = "SupportPinpointCriticalPlayer"
    target = main_stat_set(gem, client, effect_id)
    effect, = gem["effects"]
    identity = client["clientIdentity"]
    owned = client["effects"][effect_id]
    game_id = identity["gameId"]
    skill, = [row for row in tables["skillgems"] if (row["BaseItemType"] or {}).get("Id") == game_id]
    raw = review.by_key(tables["grantedeffectstatsets"], "Id", {effect_id})[effect_id]
    stat_levels = review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel",
                                      {effect_id})[effect_id]
    experience = (skill["ItemExperienceType"] or {}).get("Id")
    if (experience != "GemProgressionSingleLevel" or skill["CraftingLevel"] != 0 or skill["CraftingTypes"]
            or review.ref_ids(skill, "GemEffects") != [identity["variantId"]]
            or gem["naturalMaxLevel"] != 1 or gem["calculationLevelCount"] != 1
            or effect["levels"].keys() != {"1"} or target["levels"].keys() != {"1"}
            or stat_levels.keys() != {1} or owned["costLevels"].keys() != {1, 2, 3}
            or review.ref_ids(stat_levels[1], "GrantedEffects") != [effect_id]
            or any(review.ref_ids(stat_levels[1], field) for field in ("AdditionalStats", "FloatStats"))
            or named_values(raw, "ConstantStats", "ConstantStatsValues") != PINPOINT_CRIT_STATS
            or dict(target["constantStats"]) != PINPOINT_CRIT_STATS
            or gem["source"]["Tier"] != 2):
        raise ValueError("Review the Pinpoint Critical level or acquisition mapping")
    return {"clientExperienceType": experience, "clientCraftingTier": skill["CraftingLevel"],
            "trialCraftingTier": gem["source"]["Tier"], "clientStatLevels": sorted(stat_levels),
            "clientCostLevels": sorted(owned["costLevels"]), "constantStats": PINPOINT_CRIT_STATS,
            "acquisition": "Existing Skyrim tier-2 support engraving; 1.0 replacement acquisition unverified"}


def apply_brutality_support(gem, client, client_set):
    effect_id = "SupportBrutalityPlayer"
    target = main_stat_set(gem, client, effect_id)
    effect, = gem["effects"]
    owned = client["effects"][effect_id]
    constants = named_values(client_set, "ConstantStats", "ConstantStatsValues")
    # apply_hit_effects checks that the existing Hit expression matches the client
    # actives. The additional standalone damage-over-time gate is still present.
    runtime_types = ["Damage", "Attack", "DamageOverTime", "CrossbowAmmoSkill"]
    if (owned["statSetIds"] != [effect_id] or not owned["isSupport"] or owned["supportsGemsOnly"]
            or owned["activeSkill"] is not None or owned["excludedSkillTypes"] or owned["addedSkillTypes"]
            or owned["allowedSkillTypes"] != ["Hit", "DamageOverTime"]
            or effect["requireSkillTypes"] != runtime_types or effect["excludeSkillTypes"] or effect["addSkillTypes"]):
        raise ValueError("Review Brutality support eligibility")
    if (client_set["Id"] != effect_id or review.ref_ids(client_set, "ImplicitStats")
            or constants != {BRUTALITY_GAIN: 25, BRUTALITY_ELEMENTAL: -50}
            or target["constantStats"] != [["support_brutality_physical_damage_+%_final", 25]]
            or target["stats"] != ["deal_no_elemental_damage", "base_deal_no_chaos_damage"]
            or any(row["values"] for row in target["levels"].values())):
        raise ValueError("Review Brutality gain and elemental damage stats")
    target["constantStats"] = [list(pair) for pair in constants.items()]
    target["stats"] = []
    target.pop("statMap", None)
    gem["helpKo"] = ("피해의 {" + BRUTALITY_GAIN + "}%를 물리 피해로 추가 획득합니다. "
                     "원소 피해가 {-" + BRUTALITY_ELEMENTAL + "}% 감소합니다.")
    gem["effectKo"] = "물리 추가 피해 {" + BRUTALITY_GAIN + "}%, 원소 피해 {" + BRUTALITY_ELEMENTAL + "}%"
    return {"effect": effect_id, "clientSkillTypes": owned["allowedSkillTypes"],
            "runtimeSkillTypes": runtime_types, "constantStats": constants}


def apply_plague_spread(gem, client, levels):
    """Since 1.0.1 each Poison spreads to a limited number of enemies."""
    effect_id = "HeraldOfPlaguePlayer"
    target = main_stat_set(gem, client, effect_id)
    kept = target["stats"][:2]
    if kept != ["herald_of_agony_poison_spread_on_kill_radius_base_magnitude_to_grant",
                "hinder_chance_%_on_spreading_poioson"] or PLAGUE_ENEMIES in target["stats"]:
        raise ValueError("Review the Herald of Plague baseline stats")
    changed = apply_level_stats(target, levels, effect_id, tuple(kept), resolved=False)
    enemies = {}
    for level, row in target["levels"].items():
        values = named_values(levels[int(level)], "AdditionalStats", "AdditionalStatsValues")
        if values.keys() != {*kept, PLAGUE_ENEMIES} or len(row["values"]) != 2 or values[PLAGUE_ENEMIES] < 1:
            raise ValueError(f"Review the Herald of Plague stats at level {level}")
        enemies[level] = values[PLAGUE_ENEMIES]
        row["values"].append(values[PLAGUE_ENEMIES])
        row["statInterpolation"].append(1)
    target["stats"].insert(2, PLAGUE_ENEMIES)
    gem["helpKo"] = ("켜 둔 동안 중독된 적을 처치하면, 그 적에게 걸린 중독이 하나마다 반경 "
                     "{herald_of_agony_poison_spread_on_kill_radius_base_magnitude_to_grant/10}m 안의 가까운 적 "
                     "{" + PLAGUE_ENEMIES + "}명에게 퍼집니다. 전파된 적은 "
                     "{hinder_chance_%_on_spreading_poioson}% 확률로 이동이 느려집니다.")
    return {"changedStatLevels": changed, "enemiesPerPoison": enemies}


def apply_cyclone_levels(gem, evidence):
    """Give the borrowed skill the client's damage, attack speed, cost and dual wielding rule."""
    effect, = gem["effects"]
    stat_set, = effect["statSets"]
    cost_type = "ManaPerMinute"
    client = evidence["statSets"]["CyclonePlayer"]
    if (gem.get("borrowedFrom") != "poe1-3.30" or effect["grantedEffectId"] != "Cyclone"
            or effect.get("kind") != "attack_channel" or effect["support"]
            or evidence["grantedEffectId"] != "CyclonePlayer" or evidence["costType"] != cost_type
            or evidence["secondsPerCostUnit"] != 60):
        raise ValueError("Unexpected Cyclone resource binding")
    dual_wield = {CYCLONE_DUAL_SPEED: client["constantStats"].get(CYCLONE_DUAL_SPEED),
                  CYCLONE_BOTH_WEAPONS: int(CYCLONE_BOTH_WEAPONS in client["implicitStats"])}
    speed = dual_wield[CYCLONE_DUAL_SPEED]
    if type(speed) is not int or not -100 < speed < 0 or not dual_wield[CYCLONE_BOTH_WEAPONS]:
        raise ValueError("Review the Cyclone dual wielding rule")
    native_rates = evidence["costPerMinuteByLevel"]
    timing = evidence["rawAttackTimingByLevel"]
    damage = client["rawBaseMultiplierByLevel"]
    levels = effect["levels"]
    if not levels.keys() <= native_rates.keys() & timing.keys() & damage.keys():
        raise ValueError("Missing client Cyclone mana rate, attack speed or damage for a runtime level")
    for level, row in levels.items():
        rate = native_rates[level]
        if type(rate) is not int or not 0 < rate <= 0xFFFFFFFF or row.get("cost", {}).keys() != {"Mana"}:
            raise ValueError(f"Unexpected Cyclone mana rate: {level}")
        if (type(damage[level]) is not int or damage[level] <= -10000
                or type(timing[level]["attackSpeedMultiplier"]) is not int
                or timing[level]["attackSpeedMultiplier"] <= -100):
            raise ValueError(f"Unexpected Cyclone damage or attack speed: {level}")
        # The compiled rows already hold the constants, so new stats go into the rows as well.
        if (row["baseMultiplier"] != row["damageEffectiveness"] or not stat_set.get("levelValuesIncludeConstants")
                or dual_wield.keys() & set(stat_set["stats"])
                or len(stat_set["levels"][level]["values"]) != len(stat_set["stats"])):
            raise ValueError(f"Review the borrowed Cyclone row: {level}")
    for level, row in levels.items():
        row["cost"][cost_type] = native_rates[level]
        row["attackSpeedMultiplier"] = float(timing[level]["attackSpeedMultiplier"])
        # Added damage is scaled by the same multiplier (PoB Modules/CalcOffence.lua, baseMultiplier).
        row["baseMultiplier"] = row["damageEffectiveness"] = round(1 + damage[level] / 10000, 4)
        stat_set["levels"][level]["values"].extend(map(float, dual_wield.values()))
    stat_set["stats"].extend(dual_wield)
    gem["helpKo"] = ("강공격을 누르고 있는 동안 돌면서 주변 적을 계속 벱니다. 무기 피해의 {@attack}%로 때리고 "
                     "공격 속도는 무기의 {@attackSpeed}%입니다. 한손 무기는 공격 속도가 {-" + CYCLONE_DUAL_SPEED + "}% "
                     "감폭되는 대신, 하나만 들면 그만큼 세게 때리고 쌍수로 들면 두 무기가 따로 때립니다. 근접 무기가 필요합니다.")
    return {"effect": evidence["grantedEffectId"], "costType": cost_type, "dualWield": dual_wield,
            "levelFields": ["attackSpeedMultiplier", "baseMultiplier", "damageEffectiveness"],
            "runtimeLevels": sorted(map(int, levels)), "sourceOnlyLevels": sorted(map(int, native_rates.keys() - levels.keys()))}


def build_trial(game=review.DEFAULT_GAME, extra=review.DEFAULT_EXTRA):
    baseline = review.gems.PACK_PATH.read_bytes()
    pack = json.loads(baseline)
    metadata = pack["meta"]
    if (metadata["schema"], metadata["gameVersion"], metadata["contentGeneration"]) != ("skyrimpoe.gems", "0.5", 1):
        raise ValueError("Expected the 0.5 generation-1 gem pack")
    gems = pack["gems"]
    tables, hashes = review.read_indexed_tables(game, extra)
    catalog, _ = review.client_catalog(gems, tables)
    action = {}
    damage_set_ids = {set_id for key, (effect_id, _) in BASE_DAMAGE.items()
                      for set_id in catalog[key]["effects"][effect_id]["statSetIds"]}
    damage_sets = review.by_key(tables["grantedeffectstatsets"], "Id", damage_set_ids)
    stat_set_ids = damage_set_ids | {row[0] for row in ADDITIONAL_STATS.values()}
    client_levels = review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", stat_set_ids)
    for key, (effect_id, element) in BASE_DAMAGE.items():
        target = main_stat_set(gems[key], catalog[key], effect_id)
        stats = tuple(f"spell_{bound}_base_{element}_damage" for bound in ("minimum", "maximum"))
        action[key] = {"changedBaseDamageLevels": apply_level_stats(
            target, client_levels[effect_id], effect_id, stats, resolved=True),
            "changedInheritedDamageLevels": apply_inherited_damage(gems[key], catalog[key], client_levels, damage_sets)}
    for key, (effect_id, stat) in ADDITIONAL_STATS.items():
        target = main_stat_set(gems[key], catalog[key], effect_id)
        action[key] = {"changedStatLevels": apply_level_stats(
            target, client_levels[effect_id], effect_id, (stat,), resolved=False)}
    speeds = review.index_levels(tables["grantedeffectsperlevel"], "GrantedEffect", "Level", set(ATTACK_SPEED.values()))
    for key, effect_id in ATTACK_SPEED.items():
        action.setdefault(key, {})["changedAttackSpeedLevels"] = apply_attack_speed(
            gems[key], catalog[key], effect_id, speeds[effect_id])
    constants = review.by_key(tables["grantedeffectstatsets"], "Id", {row[0] for row in CONSTANT_STATS.values()})
    for key, (effect_id, stats) in CONSTANT_STATS.items():
        target = main_stat_set(gems[key], catalog[key], effect_id)
        action.setdefault(key, {})["constantStats"] = apply_constants(target, constants[effect_id], stats)

    # CraftingLevel has the same meaning as the active gem's runtime Tier.
    key = "gem.IceShot"
    source, client = gems[key]["source"], catalog[key]
    tier = client["craftingLevel"]
    if client["clientIdentity"] != client["playableIdentity"] or type(tier) is not int or tier < 1:
        raise ValueError("Review Ice Shot crafting tier")
    action[key] = {"craftingTier": [source["Tier"], tier]}
    source["Tier"] = tier

    action.update(apply_hit_effects(gems, catalog, tables, game, hashes))
    action.update(apply_enduring_impact(gems, catalog, tables))
    chain_key = "sup.Chain1"
    chain_set = review.by_key(tables["grantedeffectstatsets"], "Id", {"SupportChainPlayer"})["SupportChainPlayer"]
    action[chain_key] = apply_chain_support(gems[chain_key], catalog[chain_key], chain_set)
    resources = apply_resources(gems, catalog, action)
    resources["archmageRates"] = apply_archmage_rates(gems, catalog, tables, action)
    pinpoint = "sup.PinpointCritical"
    resources["pinpointCritical"] = pinpoint_acquisition_evidence(gems[pinpoint], catalog[pinpoint], tables)
    brutality = "sup.Brutality1"
    brutality_set = review.by_key(tables["grantedeffectstatsets"], "Id", {"SupportBrutalityPlayer"})["SupportBrutalityPlayer"]
    action[brutality] = apply_brutality_support(gems[brutality], catalog[brutality], brutality_set)
    plague = "gem.HeraldOfPlague"
    action[plague] = apply_plague_spread(gems[plague], catalog[plague], review.index_levels(
        tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", {"HeraldOfPlaguePlayer"})["HeraldOfPlaguePlayer"])
    cyclone = build_cyclone_trial(game, extra)
    if "attack_speed_modifiers_apply_to_over_time_cost" not in cyclone["statSets"]["CyclonePlayer"]["implicitStats"]:
        raise ValueError("Missing Cyclone attack speed scaling for channel costs")
    cyclone_key = "gem.Cyclone"
    action[cyclone_key] = apply_cyclone_levels(gems[cyclone_key], cyclone)
    added = {
        hail_game10.CONTENT_ID: hail_game10.build_hailstorm_rounds(tables, game, extra, hashes),
        rain_game10.CONTENT_ID: rain_game10.build_rain_of_arrows(tables, game, extra, hashes),
        siphon_game10.CONTENT_ID: siphon_game10.build_siphon_elements(tables, game, extra, hashes),
        snap_game10.CONTENT_ID: snap_game10.build_snap(tables, game, extra, hashes),
        **equipment_skills_game10.build_all(tables, game, extra, hashes),
    }
    additions = batch_game10.build_all(tables, game, extra, hashes)
    if added.keys() & additions.keys():
        raise ValueError("Duplicate 1.0 gem additions")
    added.update(additions)
    popular = popular_game10.build_all(tables, game, extra, hashes)
    if added.keys() & popular.keys():
        raise ValueError("Duplicate 1.0 popular gem additions")
    added.update(popular)
    if added.keys() & gems.keys():
        raise ValueError("New 1.0 gem already exists in the 0.5 gem pack")
    gems.update(added)
    for key, gem in added.items():
        action[key] = {
            "added": True, "grantedEffectId": gem["source"]["grantedEffectId"],
            "craftingTier": gem["source"]["Tier"], "minimumLevel": gem["effects"][0]["levels"]["1"]["levelRequirement"],
            "naturalMaxLevel": gem["naturalMaxLevel"], "calculationLevelCount": gem["calculationLevelCount"],
        }
    for key, text in INFUSION_HELP.items():
        if not gems[key]["helpKo"].endswith("."):
            raise ValueError(f"Review the help text of {key}")
        gems[key]["helpKo"] += text
        action.setdefault(key, {})["infusionHelp"] = True
    for key, gem in added.items():
        if extra_effects := [effect["grantedEffectId"] for effect in gem["effects"][1:]]:
            action[key].update(additionalGrantedEffectIds=extra_effects)
    for key in added:
        if not added[key]["effects"][0]["support"]:
            action[key]["qualityStatsSource"] = quality_game10.QUALITY_SOURCE
    quality_game10.apply_quality(gems, action)
    quality_game10.check_quality(gems, tables["grantedeffectqualitystats"])
    for gem in gems.values():
        review.gems.validate_gem_levels_and_interpolation(gem)
    metadata.update({
        "gameVersion": TRIAL_VERSION, "clientVersion": CLIENT_VERSION, "playable": False,
        "extractorVersion": "compile_gems_game10/1",
        "baselinePackSha256": hashlib.sha256(baseline).hexdigest(),
        "clientSourceSha256": hashes,
        "trialApplied": action,
        "trialAddedGems": sorted(added),
        "trialResources": resources,
        "cyclone": cyclone,
        "trialDeferred": DEFERRED,
        "trialBaselineFields": [
            "Skill-type support expressions, borrowed skill mechanics, and effect ownership",
            "Damage effectiveness and stats without a verified runtime mapping",
            "Existing gem level coverage, unsupported resource formulas, and ability requirements",
        ],
    })
    return pack


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", type=Path, default=review.DEFAULT_GAME)
    parser.add_argument("--extra", type=Path, default=review.DEFAULT_EXTRA)
    parser.add_argument("--out", type=Path, default=OUTPUT)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args()
    try:
        report = build_trial(args.game, args.extra)
        data = review.json_bytes(report)
        output = args.out
        if output.resolve() != output.parent.resolve() / output.name:
            raise ValueError("Refusing a redirected trial pack")
        if args.check:
            if output.read_bytes() != data:
                raise ValueError("Trial gems differ from the freshly built candidate")
        else:
            review.write_atomic(output, data)
        print("Verified" if args.check else "Wrote", output, sorted(report["meta"]["trialApplied"]))
    except (OSError, KeyError, ValueError, IndexError) as error:
        parser.exit(1, f"Trial gems failed: {error}\n")


if __name__ == "__main__":
    main()
