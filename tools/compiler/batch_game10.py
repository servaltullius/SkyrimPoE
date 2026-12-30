"""Compile the 1.0.1 sword, bow, spell, persistent, warcry and support additions."""

from __future__ import annotations

import hashlib
import json

import preview_gems_poe2 as review
from quality_game10 import client_quality, runtime_quality
from rain_game10 import gem_progression

# Content order also determines the development form allocation. Names of client
# items, variants and effects are not interchangeable (notably SwordEviscerate).
ITEM_IDS = {
    "gem.FreezingMark": "Metadata/Items/Gem/SkillGemFreezingMark",
    "gem.Snipe": "Metadata/Items/Gem/SkillGemSnipe",
    "gem.Engage": "Metadata/Items/Gems/SkillGemEngage",
    "gem.Eviscerate": "Metadata/Items/Gems/SkillGemEviscerate",
    "gem.Sandblast": "Metadata/Items/Gems/SkillGemSandblast",
    "gem.FrostBomb": "Metadata/Items/Gems/SkillGemFrostBomb",
    "gem.ElementalWeakness": "Metadata/Items/Gem/SkillGemElementalWeakness",
    "gem.WindDancer": "Metadata/Items/Gem/SkillGemWindDancer",
    "gem.GhostDance": "Metadata/Items/Gems/SkillGemGhostDance",
    "gem.InfernalCry": "Metadata/Items/Gems/SkillGemInfernalCry",
    "gem.WhispersOfTheDamned": "Metadata/Items/Gems/SkillGemWhispersOfTheDamned",
    "sup.MagnifiedArea2": "Metadata/Items/Gems/SupportGemMagnifiedEffectTwo",
    "sup.ProlongedDuration2": "Metadata/Items/Gems/SupportGemPersistenceTwo",
    "sup.CooldownRecovery2": "Metadata/Items/Gems/SupportGemIngenuityTwo",
    "sup.RapidAttacks2": "Metadata/Items/Gems/SupportGemMartialTempoTwo",
    "sup.ElementalArmament2": "Metadata/Items/Gems/SupportGemPrimalArmamentTwo",
    "sup.CloseCombat2": "Metadata/Items/Gems/SupportGemCloseCombatTwo",
}
CONTENT_IDS = tuple(ITEM_IDS)

# Explicit mappings reviewed against 1.0.1-world activeskillweaponrequirement,
# supportgems and supportgemfamily. Keep the normal game + tree build inputs.
WEAPONS = {
    None: (),
    "Bow": ("Bow",),
    "Any Sword": ("One Hand Sword", "Two Hand Sword"),
    "Any Martial Weapon": (
        "One Hand Sword", "Two Hand Sword", "One Hand Axe", "Two Hand Axe", "One Hand Mace", "Two Hand Mace",
        "Warstaff", "Claw", "Dagger", "Spear", "Bow", "Flail", "Crossbow", "Talisman", "TrapTool"),
}
FAMILIES = {
    "sup.MagnifiedArea2": "Increased Area of Effect",
    "sup.ProlongedDuration2": "Prolonged Duration",
    "sup.CooldownRecovery2": "Cooldown Recovery",
    "sup.RapidAttacks2": "Rapid Attacks",
    "sup.ElementalArmament2": "Elemental Armament",
    "sup.CloseCombat2": "Close Combat",
}
CONTROLS = {
    "S3": "proxySpell", "S4": "normalAttack", "S5": "powerAttack", "S7": "bowRelease",
    "S8": "none", "S11": "none", "S13": "power",
}

# Active rows have a quality line. For supports the second text is the short
# socket preview. GemHelp expands stat names from the selected level at runtime.
HELP = {
    "gem.FreezingMark": ("S13", "Mark",
        "겨눈 적에게 {base_skill_effect_duration/1000}초 동안 징표를 찍습니다. 그 적을 명중시키면 동결 축적이 "
        "{freezing_mark_hit_damage_freeze_multiplier_+%_final}% 증폭됩니다. 동결되면 징표를 소모해 "
        "{base_secondary_skill_effect_duration/1000}초 동안 피해의 {freezing_mark_damage_buff_damage_%_to_gain_as_cold}%를 "
        "냉기 피해로 추가합니다. 다른 적에게 징표를 찍으면 이 효과가 사라집니다.",
        "동결 축적이 {freezing_mark_hit_damage_freeze_multiplier_+%_final}% 더 증폭됩니다."),
    "gem.Snipe": ("S7", "Attack",
        "활시위를 당겨 집중한 뒤 놓으면 무기 피해의 {@attack}%로 화살을 쏩니다. 완벽한 타이밍에 놓으면 "
        "명중한 곳에서 폭발합니다. 화살에 직접 맞은 적의 동결을 소모하면 더 큰 냉기 폭발을 일으킵니다.",
        "두 폭발의 반경이 {active_skill_base_area_of_effect_radius/10}m 넓어집니다."),
    "gem.Engage": ("S4", "Attack",
        "검으로 앞을 찔러 무기 피해의 {@attack}%로 타격하고 밀어냅니다. 기절 축적이 "
        "{active_skill_hit_damage_stun_multiplier_+%_final}% 증폭됩니다. 흘려보낸 적을 맞히면 그 효과를 소모해 "
        "반경 {active_skill_base_area_of_effect_radius/10}m에 폭발을 일으키고 격분 충전을 "
        "{consume_parry_debuff_on_hit_to_gain_X_frenzy_charges}개 얻습니다.",
        "폭발 반경이 {active_skill_base_area_of_effect_radius/10}m 넓어집니다."),
    "gem.Eviscerate": ("S5", "Attack",
        "검 강공격으로 격분 충전을 소모해 반경 {eviscerate_base_zone_radius/10}m 안의 적들에게 순간이동합니다. "
        "충전 하나당 {eviscerate_number_of_flickers_per_frenzy_charges_consumed}번씩 무기 피해의 {@attack}%로 "
        "타격합니다. 적을 처치하면 타격 횟수가 늘고 범위가 넓어집니다.",
        "충전 하나당 {eviscerate_number_of_flickers_per_frenzy_charges_consumed}번 더 타격합니다(20%마다 1번)."),
    "gem.Sandblast": ("S13", "Attack",
        "공격을 명중시켜 영광을 {active_skill_requires_X_glory} 모은 뒤 검으로 모래 원반을 만듭니다. "
        "원반은 {base_skill_effect_duration/1000}초 동안 자신을 따라다니며 {sand_disk_hit_frequency_ms/1000}초마다 "
        "반경 {active_skill_base_area_of_effect_radius/10}m 안의 적들을 타격합니다. 새 원반을 만들면 지속시간이 늘어납니다.",
        "원반이 {base_skill_effect_duration/1000}초 더 오래갑니다."),
    "gem.FrostBomb": ("S3", "Spell",
        "서리 보주가 맥동할 때마다 주변 적에게 원소 노출을 겁니다. 노출은 {active_skill_all_elemental_exposure_magnitude}%에서 "
        "시작해 최대 {active_skill_all_elemental_exposure_compounding_magnitude_cap}%까지 강해집니다. "
        "{base_skill_detonation_time/1000}초 후 보주가 폭발해 냉기 피해 {spell_minimum_base_cold_damage}~"
        "{spell_maximum_base_cold_damage}을 주고 냉기 주입을 남깁니다.",
        "원소 노출의 최대치가 {active_skill_all_elemental_exposure_compounding_magnitude_cap}%p 늘어납니다."),
    "gem.ElementalWeakness": ("S3", "Spell",
        "{curse_delay_duration_ms/1000}초 후 반경 {active_skill_base_area_of_effect_radius/10}m 안의 적들에게 "
        "저주를 겁니다. {base_skill_effect_duration/1000}초 동안 모든 원소 저항을 "
        "{-base_skill_buff_all_elements_resistance_%_to_apply}%p 낮춥니다.",
        "저주 효과가 {curse_effect_+%}% 증가합니다."),
    "gem.WindDancer": ("S8", "Buff",
        "켜 두면 {wind_dancer_stages_gained_every_x_ms/1000}초마다 최대 {wind_dancer_maximum_number_of_stages}단계까지 "
        "쌓입니다. 단계마다 회피가 {wind_dancer_evasion_rating_+%_final_per_stage}% 증폭됩니다. 적에게 명중당하면 "
        "모든 단계를 소모해 강풍의 힘으로 주변 적을 타격하고 밀어냅니다.",
        "강풍의 힘 반경이 {active_skill_base_area_of_effect_radius/10}m 넓어집니다."),
    "gem.GhostDance": ("S8", "Buff",
        "켜 두면 {base_cooldown_modifiable_repeat_interval_ms/1000}초마다 유령 연막을 하나씩 최대 "
        "{ghost_dance_max_stacks}개까지 얻습니다. 피격 시 하나를 잃습니다. 최근에 연막을 잃었다면 매초 회피의 "
        "{skill_base_ghost_dance_grants_%_evasion_as_es_regeneration_per_minute_if_have_lost_ghost_dance_shroud_recently/60}%만큼 "
        "에너지 보호막을 재생합니다.",
        "정신력 예약 효율이 {base_reservation_efficiency_+%}% 증가합니다."),
    "gem.InfernalCry": ("S13", "Warcry",
        "반경 {active_skill_base_area_of_effect_radius/10}m 안에 적이 있으면 다음 근접 공격을 강화해 "
        "피해의 {infernal_cry_exerted_attack_all_damage_%_to_gain_as_fire_%}%를 화염 피해로 추가합니다. "
        "함성에 걸린 적은 {base_skill_effect_duration/1000}초 안에 죽으면 폭발합니다. 인내 충전을 소모해 재사용 대기시간을 무시할 수 있습니다.",
        "피해의 {infernal_cry_exerted_attack_all_damage_%_to_gain_as_fire_%}%를 화염 피해로 더 얻습니다."),
    "gem.WhispersOfTheDamned": ("S13", "Warcry",
        "반경 {active_skill_base_area_of_effect_radius/10}m 안에 있는 적들을 {base_skill_effect_duration/1000}초 동안 연결합니다. "
        "한 적이 카오스 피해를 받으면 다른 적들도 그 일부만큼 생명력을 잃습니다. 다음 공격은 피해의 "
        "{dark_whispers_cry_gain_all_damage_%_as_chaos}%를 카오스 피해로 추가합니다.",
        "피해의 {dark_whispers_cry_gain_all_damage_%_as_chaos}%를 카오스 피해로 더 얻습니다."),
    "sup.MagnifiedArea2": ("S11", "Support",
        "범위가 있는 스킬의 효과 범위가 {base_skill_area_of_effect_+%}% 증가합니다.",
        "효과 범위 +{base_skill_area_of_effect_+%}%"),
    "sup.ProlongedDuration2": ("S11", "Support",
        "지속시간이 있는 스킬의 효과 지속시간이 {support_more_duration_skill_effect_duration_+%_final}% 증폭됩니다.",
        "지속시간 {support_more_duration_skill_effect_duration_+%_final}% 증폭"),
    "sup.CooldownRecovery2": ("S11", "Support",
        "재사용 대기시간 회복 속도가 {support_cooldown_reduction_cooldown_recovery_+%}% 증가합니다.",
        "재사용 대기시간 회복 속도 +{support_cooldown_reduction_cooldown_recovery_+%}%"),
    "sup.RapidAttacks2": ("S11", "Support",
        "공격 속도가 {attack_speed_+%}% 증가합니다. 전령과 공격 시간이 없는 스킬에는 적용되지 않습니다.",
        "공격 속도 +{attack_speed_+%}%"),
    "sup.ElementalArmament2": ("S11", "Support",
        "명중하는 공격 스킬의 원소 피해가 {support_attack_skills_elemental_damage_+%_final}% 증폭됩니다.",
        "공격 원소 피해 {support_attack_skills_elemental_damage_+%_final}% 증폭"),
    "sup.CloseCombat2": ("S11", "Support",
        "적이 가까울수록 공격 피해가 최대 {support_close_combat_attack_damage_+%_final_from_distance}% 증폭됩니다. "
        "1m 이내에서 가장 강하며 3.5m부터는 증폭되지 않습니다.",
        "근거리 공격 피해 최대 {support_close_combat_attack_damage_+%_final_from_distance}% 증폭"),
}

CONDITIONS = {
    "SnipeExplosionPlayer": "Release with Perfect Timing",
    "SnipeFrozenExplosionPlayer": "Consume Freeze with a perfectly timed direct hit",
    "EngageShockwavePlayer": "Hit a Parried enemy",
    "SandblastSandDiskPlayer": "Create a Sand Disk at maximum Glory",
    "TriggeredWindDancerPlayer": "An enemy hits you while you have stages",
    "InfernalCryCorpseExplosionPlayer": "An unstable enemy dies",
}

# Pin the selected 1.0.1 records, including every level. An updated manifest or a
# changed in-memory row must not silently change the reviewed mechanics or UI.
REVIEWED = {
    "gem.FreezingMark": "8dd02146927ac5cde2d4440465af48f1834fbd06de3f5f15fa96cdf5c788322e",
    "gem.Snipe": "42e231f86c6a39481b2a62ffaebd6618b6b3110aaec8b10066f331f5b4f55b5b",
    "gem.Engage": "8c6761e0fb4102d62c3d01e236deba8b2064be0efac870b0b97a2307c70192ef",
    "gem.Eviscerate": "c47a74930b999124b0c542cf2395adc812249ab8bf5eaaad2e8ed38d50c29d0a",
    "gem.Sandblast": "6fd9c10119dcc93020212186a82cb0f3fa2dc91687c900d7a73507075493a364",
    "gem.FrostBomb": "23de3e4cd2b770bd08ec4e285cd45d767ee994452dc6a81e9b54245c7ed466ae",
    "gem.ElementalWeakness": "3b1c06ee62cfaf492f5e274c72163459b10880da79a55c936eeaf259b13f6909",
    "gem.WindDancer": "598dd8969c4edad25910acfbdb036b1bd810e9fe4a1c9cf88d71372c21507bb1",
    "gem.GhostDance": "a4088f6bbda2bab3964b4741b50a1b17774bfb136514d232151b859a19325ba2",
    "gem.InfernalCry": "becbf88db6ba0fe60972385295d005ab6bfae85f24b6366791824f0b5421c1ee",
    "gem.WhispersOfTheDamned": "d350d08a6bf67f7be8176936f912a0d8014b4cf05843556137b4dec41bbf35a2",
    "sup.MagnifiedArea2": "faed973f0e290bbcf647032fc795f650dfb95752fc0e3a1b27ac81426f229795",
    "sup.ProlongedDuration2": "80269532795a04ad7b5706465effbc6f76b2904992e855460f6cd19e7bfcecbd",
    "sup.CooldownRecovery2": "108d7922855733724036bb8976015046a0bfc5df2ea7e3de424521ddb19dd726",
    "sup.RapidAttacks2": "e188a89a6a7e1f58c110bd284d7319adbb4fdd6119e92ec23f3ef0d3209f3391",
    "sup.ElementalArmament2": "074a06225670059e4b113852116931369d5d626f751bac4f3d912d3359b02efe",
    "sup.CloseCombat2": "4d649939543af51897d12696327a2b4581d1eb0877a61cc3bb6d5c90340c2b55"
}


def index_sources(tables, game, hashes, item_ids=ITEM_IDS):
    items = set(item_ids.values())
    skills = review.by_key([dict(row, item=row["BaseItemType"]["Id"]) for row in tables["skillgems"]
                            if (row["BaseItemType"] or {}).get("Id") in items], "item", items)
    variants = {key for row in skills.values() for key in review.ref_ids(row, "GemEffects")}
    sources = {"skillgems": skills}
    for table, selected in (("baseitemtypes", items), ("gemeffects", variants)):
        sources[table] = review.by_key(tables[table], "Id", selected)
    effects = set()
    for key in variants:
        variant = sources["gemeffects"][key]
        effects.add(variant["GrantedEffect"]["Id"])
        effects.update(review.ref_ids(variant, "AdditionalGrantedEffects"))
    granted = sources["grantedeffects"] = review.by_key(tables["grantedeffects"], "Id", effects)
    active = {granted[key]["ActiveSkill"]["Id"] for key in effects if granted[key]["ActiveSkill"]}
    sets = {stat for key in effects for stat in [granted[key]["StatSet"]["Id"],
                                                *review.ref_ids(granted[key], "AdditionalStatSets")]}
    sources["activeskills"] = review.by_key(tables["activeskills"], "Id", active)
    sources["grantedeffectstatsets"] = review.by_key(tables["grantedeffectstatsets"], "Id", sets)
    sources["levels"] = review.index_levels(tables["grantedeffectsperlevel"], "GrantedEffect", "Level", effects)
    sources["stats"] = review.index_levels(tables["grantedeffectstatsetsperlevel"], "StatSet", "GemLevel", sets)
    sources["quality"] = review.by_key([dict(row, effect=row["GrantedEffect"]["Id"])
                                        for row in tables["grantedeffectqualitystats"]], "effect", effects)
    korean = {review.table_path("korean/" + name): (name, selected)
              for name, selected in (("baseitemtypes", items), ("activeskills", active))}
    manifest = review.read_game_manifest(game, set(korean), required=True)
    for path, (name, selected) in korean.items():
        hashes[path] = manifest["files"][path]
        sources[name + "_ko"] = review.by_key(review.checked_rows(game, path, hashes[path]), "Id", selected)
    return sources


def selected_rows(key, sources, item_ids=ITEM_IDS):
    item = item_ids[key]
    skill = sources["skillgems"][item]
    variant_id, = review.ref_ids(skill, "GemEffects")
    variant = sources["gemeffects"][variant_id]
    effects = {}
    for effect_id in [variant["GrantedEffect"]["Id"], *review.ref_ids(variant, "AdditionalGrantedEffects")]:
        granted = sources["grantedeffects"][effect_id]
        active = (granted["ActiveSkill"] or {}).get("Id")
        effects[effect_id] = {
            "granted": granted, "active": sources["activeskills"].get(active),
            "activeKo": sources["activeskills_ko"].get(active),
            "quality": sources["quality"].get(effect_id), "levels": sources["levels"][effect_id],
            "sets": {s: (sources["grantedeffectstatsets"][s], sources["stats"][s])
                     for s in [granted["StatSet"]["Id"], *review.ref_ids(granted, "AdditionalStatSets")]},
        }
    return {"base": sources["baseitemtypes"][item], "baseKo": sources["baseitemtypes_ko"][item],
            "skill": skill, "variant": variant, "effects": effects}


def fingerprint(rows):
    return hashlib.sha256(json.dumps(rows, sort_keys=True, separators=(",", ":"), allow_nan=False).encode()).hexdigest()


def compile_set(index, effect, set_id, types, name):
    source, stats = effect["sets"][set_id]
    base = next(iter(effect["sets"].values()))[0]
    inherited = [base] if index > 1 else []
    ignored = set(review.ref_ids(source, "IgnoredStats"))
    constants, implicit = [], []
    for row in [*inherited, source]:
        constants.extend([stat, value] for stat, value in zip(review.ref_ids(row, "ConstantStats"),
                         row["ConstantStatsValues"], strict=True) if row is source or stat not in ignored)
        implicit.extend(stat for stat in review.ref_ids(row, "ImplicitStats") if row is source or stat not in ignored)
    # All variable stats on the primary set of a multi-set gem are either
    # explicitly ignored by the secondary set (Engage) or absent.
    first = next(iter(effect["sets"].values()))[1][1]
    if inherited and (set(review.ref_ids(first, "AdditionalStats") + review.ref_ids(first, "FloatStats")) - ignored):
        raise ValueError(f"Review inherited client level stats: {set_id}")
    float_names = review.ref_ids(stats[1], "FloatStats")
    extras = review.ref_ids(stats[1], "AdditionalStats")
    if set(stats) != set(effect["levels"]) or source["UseSetAttackMulti"] != bool(inherited):
        raise ValueError(f"Unexpected stat set levels or attack multiplier: {set_id}")
    levels = {}
    for number, row in sorted(stats.items()):
        # Use the already resolved client damage instead of interpolating it twice.
        values = row["BaseResolvedValues"] + row["AdditionalStatsValues"]
        if (review.ref_ids(row, "FloatStats") != float_names or review.ref_ids(row, "AdditionalStats") != extras
                or review.ref_ids(row, "InterpolationBases") != ["DamageValue"] * len(float_names)
                or review.ref_ids(row, "StatInterpolations") != ["EXPONENTIAL"] * len(float_names) + ["CONSTANT"] * len(extras)
                or len(values) != len(float_names) + len(extras) or row["ActorLevel"] != effect["levels"][number]["ActorLevel"]
                or effect["granted"]["Id"] not in review.ref_ids(row, "GrantedEffects")):
            raise ValueError(f"Unexpected client stats: {set_id}/{number}")
        level = {"actorLevel": row["ActorLevel"], "values": values, "statInterpolation": [1] * len(values)}
        if "Attack" in types and "base_deal_no_damage" not in implicit:
            level["baseMultiplier"] = (10_000 + row["BaseMultiplier"]) / 10_000
        if row["SpellCritChance"]:
            level["critChance"] = row["SpellCritChance"] / 100
        levels[str(number)] = level
    flags = {flag.lower(): True for flag in ("Attack", "Melee", "Projectile", "Spell") if flag in types}
    if "is_area_damage" in implicit or ("Area" in types and "Projectile" not in types):
        flags["area"] = True
    active = effect["active"] or {}
    scope = active.get("Id", "gem_stat_descriptions")
    if active.get("StatDescription", "").endswith("/statset_0.csd"):
        scope += f"_statset_{index - 1}"
    return {
        "index": index, "label": (source["Label"] or {}).get("Id", name), "levels": levels,
        "baseEffectiveness": source["BaseEffectiveness"], "incrementalEffectiveness": source["IncrementalEffectiveness"],
        "damageIncrementalEffectiveness": source["DamageIncrementalEffectiveness"],
        "statDescriptionScope": scope,
        "baseFlags": flags, "constantStats": constants, "stats": [*float_names, *extras, *implicit],
    }


def compile_effect(key, rows, effect, requirements, attributes):
    granted, active = effect["granted"], effect["active"]
    effect_id, support = granted["Id"], granted["IsSupport"]
    name = active["DisplayedName"] if active else rows["base"]["Name"]
    types = list(review.ref_ids(active, "ActiveSkillTypes")) if active else []
    if "Hit" in types:
        types.append("Damage")  # 0.5 support expressions use this name for a client Hit.
    sets = [compile_set(index, effect, s, types, name) for index, s in enumerate(effect["sets"], 1)]
    if set(effect["levels"]) != set(requirements) or support != (key in FAMILIES):
        raise ValueError(f"Unexpected calculation levels or support type: {effect_id}")
    requirement = ((active or {}).get("WeaponRequirements") or {}).get("Id")
    family = [FAMILIES[key].title().replace(" ", "")] if support else []
    return pack_effect(rows, effect, requirements, attributes, name, types, sets, WEAPONS[requirement], family)


def pack_effect(rows, effect, requirements, attributes, name, types, sets, weapons, family):
    granted = effect["granted"]
    effect_id, support = granted["Id"], granted["IsSupport"]
    levels = {}
    for number, row in sorted(effect["levels"].items()):
        required = requirements[number]
        level = {"levelRequirement": required,
                 "requirements": {k: review.gems.gem_requirement(required, v, support) for k, v in attributes.items()}}
        cost = dict(zip(review.ref_ids(granted, "CostTypes"), row["CostAmounts"], strict=True))
        if cost:
            level["cost"] = cost
        if support:
            level.update(manaMultiplier=row["CostMultiplier"] - 100, costMultiplier=row["CostMultiplier"] / 100)
        if row["Reservation"]:
            level["spiritReservationFlat"] = row["Reservation"]
        if row["Cooldown"]:
            level.update(cooldown=row["Cooldown"] / 1000, storedUses=row["StoredUses"])
        if row["AttackSpeedMultiplier"]:
            level["attackSpeedMultiplier"] = row["AttackSpeedMultiplier"]
        primary = sets[0]["levels"][str(number)]
        level.update({k: primary[k] for k in ("baseMultiplier", "critChance") if k in primary})
        # CalcOffence.lua multiplies base and added attack damage together.
        # StatEngine reads the two coefficients separately.
        if "baseMultiplier" in primary:
            level["damageEffectiveness"] = primary["baseMultiplier"]
        levels[str(number)] = level
    quality, alt = [], []
    if source := effect["quality"]:
        quality = client_quality(source, "Stats", "StatsValuesPermille", "ApplyToStatSets")
        alt = client_quality(source, "AltStats", "AltStatValuesPermille", "AltApplyToStatSets")
    result = {
        "grantedEffectId": effect_id, "name": name, "baseTypeName": name, "color": rows["skill"]["GemColour"],
        "skillTypes": types, "weaponTypes": list(weapons),
        "castTime": granted["CastTime"] / 1000, "qualityStats": runtime_quality(effect_id, quality, len(sets)),
        "altQualityStats": alt, "requireSkillTypes": review.ref_ids(granted, "AllowedActiveSkillTypes"),
        "excludeSkillTypes": review.ref_ids(granted, "ExcludedActiveSkillTypes"),
        "addSkillTypes": review.ref_ids(granted, "AddedActiveSkillTypes"),
        "source": {"file": review.table_path("grantedeffects"), "key": effect_id},
        "support": support, "levels": levels, "statSets": sets,
    }
    if result["qualityStats"] != quality:
        result["source"]["clientQualityStats"] = quality
    if support:
        result.update(gemFamily=family, ignoreMinionTypes=granted["IgnoreMinionTypes"])
    return result


def compile_gem(key, rows, progression):
    if fingerprint(rows) != REVIEWED[key]:
        raise ValueError(f"Review changed 1.0.1 client gem: {key}")
    shape, kind, help_ko, detail = HELP[key]
    skill, variant = rows["skill"], rows["variant"]
    support = key in FAMILIES
    attrs = {alias: skill[field + "RequirementPercent"] for alias, field in
             (("reqStr", "Strength"), ("reqDex", "Dexterity"), ("reqInt", "Intelligence"))}
    maximum = 1 if support else max(progression)
    requirements = {1: skill["MinLevelReq"]} if support else {
        i: max(skill["MinLevelReq"], progression[min(i, maximum)]) for i in range(1, 41)}
    effects = [compile_effect(key, rows, e, requirements, attrs) for e in rows["effects"].values()]
    tags = review.ref_ids(variant, "GemTags")
    references = []
    source = {"file": review.table_path("activeskills"), "field": "Description",
              "key": next(iter(rows["effects"].values()))["active"]["Id"]} if not support else None
    for i, (effect_id, effect) in enumerate(rows["effects"].items()):
        if i:
            references.append({"field": f"additionalGrantedEffectId{i}", "ref": effect_id,
                               "where": review.table_path("gemeffects"), "grantedEffectId": effect_id,
                               "condition": CONDITIONS[effect_id], "conditionSource": source})
        for j, set_id in enumerate(list(effect["sets"])[1:], 1):
            references.append({"field": f"additionalStatSet{j}", "ref": set_id, "statSet": j + 1,
                               "where": review.table_path("grantedeffects"), "grantedEffectId": effect_id,
                               "condition": CONDITIONS[set_id], "conditionSource": source})
    hidden = {"grants_active_skill", "support", "strength", "dexterity", "intelligence", kind.lower()}
    return {
        "name": rows["base"]["Name"], "nameKo": rows["baseKo"]["Name"], "contentId": key, "shape": shape,
        "displayGrade": "II" if support else None, "defaultInput": CONTROLS[shape], "ready": True, "gemType": kind,
        "source": {"file": review.table_path("skillgems"), "key": ITEM_IDS[key], "gameId": ITEM_IDS[key],
                   "variantId": variant["Id"], "grantedEffectId": variant["GrantedEffect"]["Id"],
                   "Tier": skill["CraftingLevel"], "gemFamily": FAMILIES.get(key)},
        "tags": tags, "tagString": ", ".join("AoE" if t == "area" else t.title() for t in tags if t not in hidden),
        "attributeMultipliers": attrs, "naturalMaxLevel": maximum, "calculationLevelCount": len(requirements),
        "references": references, "missingInSource": [], "helpKo": help_ko,
        ("effectKo" if support else "qualityHelpKo"): detail, "effects": effects,
    }


def build_all(tables, game, extra, hashes):
    sources = index_sources(tables, game, hashes)
    progression = gem_progression(extra, hashes)
    return {key: compile_gem(key, selected_rows(key, sources), progression) for key in CONTENT_IDS}
