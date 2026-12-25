"""Migrate 1.0 fixed effects with verified display or runtime mappings."""

from __future__ import annotations

from compile_items_poe2 import stat_line
from preview_items_poe2 import implicit_ids


BELT_LINES = {
    "BeltImplicitFlaskLifeRecovery1": ("flask_life_to_recover_+%", "#% increased Life Recovery from Flasks"),
    "BeltImplicitFlaskManaRecovery1": ("flask_mana_to_recover_+%", "#% increased Mana Recovery from Flasks"),
    "BeltImplicitFlaskPassiveChargeGain1": (
        "generate_x_charges_for_any_flask_per_minute", "Flasks gain # charges per Second"),
}

GLOBAL_LINES = {
    "CrossbowImplicitCooldownRecovery1": (
        "Crossbow", "cooldownRecoveryIncPct", "base_cooldown_speed_+%",
        "#% increased Cooldown Recovery Rate", "재사용 대기시간 회복 속도 {0}% 증가"),
    "BodyArmourImplicitCooldownRecovery1": (
        "Body", "cooldownRecoveryIncPct", "base_cooldown_speed_+%",
        "#% increased Cooldown Recovery Rate", "재사용 대기시간 회복 속도 {0}% 증가"),
    "BodyArmourImplicitDeflection1": (
        "Body", "evasionAsDeflectionPct", "base_deflection_rating_%_of_evasion_rating",
        "Gain Deflection Rating equal to #% of Evasion Rating", "회피의 {0}%와 동일한 튕겨내기 평점 획득"),
    "BodyArmourImplicitArmourBasedOnEvasion1": (
        "Body", "evasionAsExtraArmourPct", "evasion_rating_%_to_gain_as_armour",
        "Gain #% of Evasion Rating as extra Armour", "회피의 {0}%를 추가 방어도로 획득"),
    "BodyArmourImplicitArcaneSurgeEffect1": (
        "Body", "arcaneSurgeEffectIncPct", "arcane_surge_effect_on_self_+%",
        "#% increased effect of Arcane Surge on you", "플레이어에게 적용되는 비전 쇄도 효과 {0}% 증가"),
    "BodyArmourImplicitCharmEffect1": (
        "Body", "charmEffectIncPct", "charm_effect_+%",
        "Charms applied to you have #% increased Effect", "자신에게 적용된 호신부의 효과 {0}% 증가"),
    "BodyArmourImplicitImmuneToBleed1": (
        "Body", "bleedImmune", "immune_to_bleeding", "You are Immune to Bleeding", "출혈에 면역"),
    "BowImplicitMaximumPoisonStacks1": (
        "Bow", "additionalPoisonStacks", "number_of_additional_poison_stacks",
        "Targets can be affected by +# of your Poisons at the same time",
        "대상이 동시에 영향을 받을 수 있는 플레이어의 중독 효과 개수 +{0}"),
}

TRIAL_ARMOUR_BREAK = {
    "MaceImplicitLocalArmourBreakOnHit1": ("base.Brigand_Mace", "FourOneHandMace7", [15, 25]),
    "MaceImplicitLocalArmourBreakOnHit2": ("base.Marauding_Mace", "FourOneHandMace7Endgame", [150, 250]),
}

TRIAL_NEW_ROLLED_LINES = {
    "CrossbowImplicitMovementSpeedPenalty1": (
        "Crossbow", "global", "skillMovementPenaltyReductionPct",
        "movement_speed_penalty_+%_while_performing_action", [-15, -10],
        "#% reduced Movement Speed Penalty from using Skills while moving",
        "이동 중 스킬 사용 시 적용되는 이동 속도 페널티 {0}% 감소"),
    "BodyArmourImplicitInspiring1": (
        "Body", "local", "local.allyArmourPct", "local_%_of_item_armour_granted_to_allies_in_presence", [10, 15],
        "Grants #% of this item's Armour to Allies in your Presence",
        "이 아이템의 방어도의 {0}%가 접근해 있는 동료들에게 부여됨"),
    "MaceImplicitEmpoweredAttacksAftershockChance1": (
        "OneHandMelee", "global", "empoweredSlamAftershockChancePct",
        "empowered_slam_aftershock_chance_%", [20, 25],
        "#% Surpassing chance for Empowered Slams to cause an Aftershock",
        "강화된 강타가 {0}%의 초과 확률로 여진 유발"),
    "MaceImplicitSunderArmourChance1": (
        "OneHandMelee", "local", "local.sunderChancePct", "local_chance_%_to_inflict_sundered_armour_on_hit", [15, 20],
        "#% chance to Sunder Fully Broken Armour on hit", "명중 시 {0}%의 확률로 완전히 파괴된 방어구를 산산조각 냄"),
}

TRIAL_LITERAL_LINES = {
    "MaceImplicitGloryOnKill1": (
        "OneHandMelee", None, "gain_X_glory_when_an_enemy_is_killed", [1, 1],
        "Generate 1 Glory when you kill an enemy", "적 처치 시 영광 1 생성"),
    "BowImplicitRainSkillArrows1": (
        "Bow", "local.bowRainIncreasedPct", "bow_rain_skills_number_of_arrows_+%", [50, 50],
        "Bow Rain Skills fire 50% increased number of Projectiles", "활 비 스킬이 발사하는 투사체 개수 50% 증가"),
    "CrossbowImplicitRainSkillAdditionalProjectile1": (
        "Crossbow", "local.rainAdditionalCount", "rain_skills_fire_X_additional_projectiles", [1, 1],
        "Rain Skills fire an additional Projectile", "비 스킬이 투사체 1개 추가 발사"),
    "BodyArmourImplicitIntimidateWhenHit1": (
        "Body", "intimidateWhenHitSeconds", "intimidate_enemies_for_X_seconds_when_they_hit_you", [4, 4],
        "Intimidate Enemies for 4 seconds when they Hit you", "적에게 명중당할 시 해당 적을 4초간 위협"),
    "MaceImplicitSlamJaggedGroundChance1": (
        "OneHandMelee", "slamJaggedGroundChancePct", "slams_create_jagged_ground_chance_%", [25, 25],
        "25% chance for Slam Skills to create Jagged Ground", "강타 스킬이 25% 확률로 요철 지대 생성"),
    "BodyArmourImplicitTemporaryMinionLimit1": (
        "Body", None, "temporary_minion_limit_+", [1, 2],
        "Temporary Minion Skills have +(1-2) to Limit of Minions summoned", "일시적 소환수 스킬의 소환수 제한 +(1-2)"),
    "BodyArmourImplicitAccuracyEqualToIntelligence": (
        "Body", None, "gain_accuracy_rating_equal_to_intelligence", [1, 1],
        "Gain Accuracy Rating equal to your Intelligence", "지능과 동일한 정확도 획득"),
    "CrossbowImplicitAdditionalPierce1": (
        "Crossbow", "local.boltPierceCount", "crossbow_bolt_additional_number_of_targets_to_pierce", [1, 1],
        "Bolts Pierce 1 additional target", "볼트가 추가 대상 1마리 관통"),
    "BodyArmourImplicitMaximumInfusions1": (
        "Body", "maxElementalInfusions", "additional_maximum_infusion_stacks", [1, 1],
        "+1 to maximum number of Elemental Infusions", "원소 주입 수치 최대치 +1"),
    "BodyArmourImplicitBannerEffect1": (
        "Body", None, "banner_aura_effect_+%", [12, 20],
        "Banner Skills have (12-20)% increased Aura Magnitudes", "깃발 스킬의 오라 강도 (12-20)% 증가"),
    "BodyArmourImplicitUnaffectedByCurses1": (
        "Body", None, "immune_to_curses", [1, 1], "Immune to Curses", "저주에 면역"),
}

# Source: the 1.0 Mods rows and the English/Korean stat_descriptions.csd.
# Each entry locks the entire source stat list before adding the visible literals.
TRIAL_NEW_LITERAL_LINES = {
    "CrossbowImplicitFireDamageAndIgniteDuration1": (
        "Crossbow", [("local_weapon_implicit_hidden_%_base_damage_is_fire", [35, 35]),
                     ("local_blackfire_implicit_ignite_duration_+%_final", [20, 20])],
        [("20% more Ignite duration", "점화 지속시간 20% 증폭")]),
    "CrossbowImplicitAdditionalAmmo1": (
        "Crossbow", [("base_number_of_crossbow_bolts", [1, 1])],
        [("Loads an additional bolt", "볼트 1개 추가 장전")]),
    "BodyArmourImplicitCannotBeLightStunned1": (
        "Body", [("cannot_be_light_stunned", [1, 1])],
        [("Cannot be Light Stunned", "약한 기절 불가")]),
    "CrossbowImplicitAimedShot1": (
        "Crossbow", [("critical_strike_chance_+%_from_far_combat_distance", [100, 100])],
        [("Aimed Shot", "조준 사격")]),
    "BowImplicitMaximumQualityReducedRange1": (
        "Bow", [("projectile_attack_range_+%", [-50, -50]), ("local_maximum_quality_+", [20, 20])],
        [("50% reduced Projectile Range", "투사체 사거리 50% 감소"),
         ("+20% to Maximum Quality", "최대 퀄리티 +20%")]),
    "CrossbowImplicitMergingDoubleProjectiles1": (
        "Crossbow", [("merging_skills_%_chance_to_fire_doubled_amount_of_projectiles", [15, 20])],
        [("(15-20)% chance to double Projectiles of Merging Skills",
          "(15-20)% 확률로 합쳐지는 스킬의 투사체 2배")]),
    "MaceImplicitReckoning1": (
        "OneHandMelee", [("gain_X_reckoning_when_hit", [1, 1])],
        [("Gain 1 Reckoning when Hit by an Enemy", "적에게 명중당하면 역습 1 획득")]),
    "BodyArmourImplicitIgnorePenalty1": (
        "Body", [("ignore_armour_movement_penalties", [1, 1])],
        [("Ignore all Movement Penalties from Armour", "방어구의 모든 이동 페널티 무시")]),
    "BodyArmourImplicitGloryWhenHit1": (
        "Body", [("gain_X_glory_when_hit_by_an_enemy", [1, 1])],
        [("Generate 1 Glory when Hit by an Enemy", "적에게 명중당할 시 영광 1 생성")]),
    "BodyArmourImplicitGloryOnWarcry1": (
        "Body", [("glory_skills_generate_X_glory_when_you_warcry", [3, 5])],
        [("Skills generate (3-5) Glory when you Warcry", "함성 사용 시 스킬이 영광 (3-5) 생성")]),
    "BowImplicitRepeatChance1": (
        "Bow", [("repeatable_attacks_repeat_chance_%", [20, 25])],
        [("Repeatable Attacks have (20-25)% chance to Repeat an additional time",
          "반복 가능 공격이 (20-25)% 확률로 1회 추가로 반복")]),
    "BodyArmourImplicitOfferingEffect1": (
        "Body", [("offering_spells_effect_+%", [20, 30])],
        [("Offering Skills have (20-30)% increased Buff effect", "공물 스킬의 버프 효과 (20-30)% 증가")]),
    "BowImplicitMarkLimit1": (
        "Bow", [("number_of_marks_allowed_per_type", [1, 1])],
        [("Mark Skills have +1 to Limit", "징표 스킬 제한 +1")]),
    "MaceImplicitHolyflameBoost1": (
        "OneHandMelee", [("local_weapon_implicit_strikes_are_holyflame_boosted_once_every_x_ms", [8000, 8000])],
        [("Your Strikes are Holyflame Boosted once every 8 seconds",
          "8초에 1번씩 플레이어의 타격이 신성 화염의 힘으로 증폭됨")]),
    "MaceImplicitWeaponRange1": (
        "OneHandMelee", [("local_+%_weapon_range", [25, 25])],
        [("25% increased Melee Strike Range with this weapon", "이 무기 사용 시 근접 타격 범위 25% 증가")]),
    "BodyArmourImplicitMarkEffect1": (
        "Body", [("mark_effect_+%", [15, 20])],
        [("(15-20)% increased Effect of your Mark Skills", "플레이어의 징표 스킬의 효과 (15-20)% 증가")]),
    "BodyArmourImplictTailwindOnStealth1": (
        "Body", [("gain_X_tailwind_stacks_when_entering_stealth", [1, 1])],
        [("Gain 1 Tailwind when you enter Stealth", "은신 돌입 시 순풍 1 획득")]),
}

TRIAL_NEW_LITERAL_LINE_KEYS = {
    "BodyArmourImplicitIgnorePenalty1": ("ignoreArmourMovementPenalties",),
    "MaceImplicitHolyflameBoost1": ("local.holyflame",),
    "BodyArmourImplicitCannotBeLightStunned1": ("avoidLightStun",),
    "CrossbowImplicitAimedShot1": ("local.aimedShot",),
    "CrossbowImplicitAdditionalAmmo1": ("local.additionalBolts",),
    "CrossbowImplicitFireDamageAndIgniteDuration1": ("local.blackfire",),
    "MaceImplicitReckoning1": ("reckoningWhenHit",),
}

TRIAL_FIXED_EFFECTS = (TRIAL_ARMOUR_BREAK.keys() | TRIAL_LITERAL_LINES.keys()
                       | TRIAL_NEW_LITERAL_LINES.keys() | TRIAL_NEW_ROLLED_LINES.keys())

FRESH_REPLACEMENTS = {
    "MaceImplicitGloryOnKill1": (
        "MaceImplicitAlwaysHit1", "local_always_hit", None, "Always Hits", False),
    "BowImplicitRainSkillArrows1": (
        "BowImplicitProjectileAttackRange1", "projectile_attack_range_+%", None, "#% reduced Projectile Range", True),
    "CrossbowImplicitRainSkillAdditionalProjectile1": (
        "CrossbowImplicitAdditionalAmmo1", "base_number_of_crossbow_bolts", None, "Loads an additional bolt", False),
    "BodyArmourImplicitArcaneSurgeEffect1": (
        "BodyArmourImplicitEnergyShieldRate1", "energy_shield_recharge_rate_+%", "incEsRechargeRatePct",
        "#% increased Energy Shield Recharge Rate", False),
    "BodyArmourImplicitCharmEffect1": (
        "BodyArmourImplicitSlowPotency1", "base_slow_potency_+%", "incomingSlowPotencyRedPct",
        "#% reduced Slowing Potency of Debuffs on You", True),
    "BodyArmourImplicitImmuneToBleed1": (
        "BodyArmourImplicitIncreasedAilmentThreshold1", "ailment_threshold_+%", "elementalAilmentThresholdIncPct",
        "#% increased Elemental Ailment Threshold", False),
    "BodyArmourImplicitIntimidateWhenHit1": (
        "BodyArmourImplicitIncreasedStunThreshold1", "stun_threshold_+%", "stunThresholdIncPct",
        "#% increased Stun Threshold", False),
    "MaceImplicitSlamJaggedGroundChance1": (
        "MaceImplicitLocalDazeBuildup1", "local_weapon_daze_chance_%", "dazeChancePct",
        "#% chance to Daze on Hit", False),
    "BodyArmourImplicitTemporaryMinionLimit1": (
        "BodyArmourImplicitIncreasedSpirit1", "base_spirit_from_equipment", "flatSpirit", "+# to Spirit", False),
    "BodyArmourImplicitAccuracyEqualToIntelligence": (
        "BodyArmourImplicitChaosResistance1", "base_chaos_damage_resistance_%", "chaosResist",
        "+#% to Chaos Resistance", False),
    "CrossbowImplicitAdditionalPierce1": (
        "CrossbowImplicitChanceToPierce1", "base_chance_to_pierce_%", "projectilePierceChancePct",
        "#% chance to Pierce an Enemy", False),
    "BodyArmourImplicitMaximumInfusions1": (
        "BodyArmourImplicitManaRegeneration1", "mana_regeneration_rate_+%", "incManaRegenPct",
        "#% increased Mana Regeneration Rate", False),
    "BodyArmourImplicitBannerEffect1": (
        "BodyArmourImplicitIncreasedLife1", "base_maximum_life", "flatLife", "+# to maximum Life", False),
    "BodyArmourImplicitUnaffectedByCurses1": (
        "BodyArmourImplicitMaximumElementalResistance1", "additional_maximum_all_elemental_resistances_%",
        "maxColdResistBonus,maxFireResistBonus,maxLightningResistBonus", "+#% to all Maximum Elemental Resistances", False),
}


def raw_range(mod, stat, *, negative=False):
    if ((mod["Stat1"] or {}).get("Id") != stat or any(mod[f"Stat{i}"] for i in range(2, 9))
            or any(mod[field] for field in ("Tags", "GrantedEffectsPerLevel", "GenerationWeight_Values"))):
        return None
    values = mod["Stat1Value"]
    if len(values) != 2 or any(type(value) is not int for value in values) or values[0] > values[1]:
        return None
    if negative:
        return [-values[1], -values[0]] if values[1] < 0 else None
    if values[0] <= 0:
        return None
    return values


def render(template, bounds):
    low, high = bounds
    span = str(low) if low == high else f"({low}-{high})"
    return stat_line(template.replace("#", span, 1))


def migrate_belt(row, mod, old_mod, name):
    stat, template = BELT_LINES[name]
    old_values, new_values = raw_range(old_mod, stat), raw_range(mod, stat)
    if old_values is None or new_values is None or old_values == new_values:
        return None
    if stat == "generate_x_charges_for_any_flask_per_minute":
        # CSD renders this stat per second with at most two decimal places.
        # The line remains display-only, and preserving its units keeps old rolls readable.
        old_values = [round(value / 60, 2) for value in old_values]
        new_values = [round(value / 60, 2) for value in new_values]
    lines = row["implicitLines"]
    flask, slots = ([line for line in lines if line["template"] == template],
                    [line for line in lines if line.get("statKey") == "item.charmSlots"])
    if (len(lines) != 2 or len(flask) != 1 or len(slots) != 1 or flask[0].get("statKey")
            or flask[0]["ranges"] != [old_values] or slots[0]["ranges"] != [row["charmSlots"]]):
        return None
    return {"implicitLines": [{**line, **render(template, new_values)} if line is flask[0] else dict(line)
                              for line in lines]}


def matches_replacement(row, old_ids, old_mods, replacement):
    old_mod, old_stat, old_key, old_template, negative = replacement
    lines = row["implicitLines"]
    if old_ids != [old_mod] or len(lines) != 1:
        return False
    line = lines[0]
    bounds = raw_range(old_mods[old_mod], old_stat, negative=negative)
    if old_key is None and "statKey" in line:
        return False
    if "#" not in old_template and bounds != [1, 1]:
        return False
    return (bounds is not None and line.get("statKey") == old_key and line["scope"] == "global"
            and line["template"] == old_template and line["ranges"] == ([bounds] if "#" in old_template else []))


def literal_line(english, korean, stat_key=None):
    if not stat_key:
        # The Korean equipment card and tooltip append their own inactive label.
        english += " [Inactive]"
    scope = "local" if stat_key and stat_key.startswith("local.") else "global"
    line = {"ranges": [], "scope": scope, "template": english, "templateKo": korean, "text": english}
    if stat_key:
        line["statKey"] = stat_key
    return line


def matches_literal_source(mod, expected):
    if any(mod[field] for field in ("Tags", "GrantedEffectsPerLevel", "GenerationWeight_Values")):
        return False
    stats = [(mod[f"Stat{i}"]["Id"], mod[f"Stat{i}Value"]) for i in range(1, 9) if mod[f"Stat{i}"]]
    return stats == expected


def migrate_implicit(row, before, after, old_mods, new_mods, *, fresh_trial=False):
    """Return an applicable runtime-row patch, or leave an unresolved effect pending."""
    if before["Id"] != after["Id"]:
        raise ValueError(f"Mismatched client bases for fixed effect migration: {row['id']}")
    old_ids, new_ids = implicit_ids(before), implicit_ids(after)
    if len(new_ids) != 1:
        return None
    mod_id = new_ids[0]
    if row["family"] == "Belt" and old_ids == new_ids and mod_id in BELT_LINES:
        return migrate_belt(row, new_mods[mod_id], old_mods[mod_id], mod_id)
    if mod_id == "BowImplicitMaximumPoisonStacks1" and not fresh_trial:
        return None

    if mod_id in TRIAL_ARMOUR_BREAK:
        base_id, game_id, expected = TRIAL_ARMOUR_BREAK[mod_id]
        if (not fresh_trial or old_ids or row["implicitLines"] or row["family"] != "OneHandMelee"
                or row["id"] != base_id or after["Id"].split("/")[-1] != game_id
                or raw_range(new_mods[mod_id], "local_apply_X_armour_break_on_hit") != expected):
            return None
        return {"implicitLines": [{**render("Break # Armour on Hit", expected), "scope": "local",
                                   "statKey": "local.flatArmourBreak", "templateKo": "명중 시 방어구 {0} 파괴"}]}

    if mod_id in TRIAL_LITERAL_LINES:
        if not fresh_trial or not matches_replacement(row, old_ids, old_mods, FRESH_REPLACEMENTS[mod_id]):
            return None
        family, stat_key, stat, expected, english, korean = TRIAL_LITERAL_LINES[mod_id]
        if row["family"] != family or raw_range(new_mods[mod_id], stat) != expected:
            return None
        return {"implicitLines": [literal_line(english, korean, stat_key)]}

    if mod_id in TRIAL_NEW_LITERAL_LINES:
        family, stats, descriptions = TRIAL_NEW_LITERAL_LINES[mod_id]
        if (not fresh_trial or old_ids or row["implicitLines"] or row["family"] != family
                or not matches_literal_source(new_mods[mod_id], stats)):
            return None
        stat_keys = TRIAL_NEW_LITERAL_LINE_KEYS.get(mod_id, (None,) * len(descriptions))
        return {"implicitLines": [literal_line(english, korean, stat_key)
                                   for (english, korean), stat_key in zip(descriptions, stat_keys, strict=True)]}

    if mod_id in TRIAL_NEW_ROLLED_LINES:
        family, scope, stat_key, stat, expected, english, korean = TRIAL_NEW_ROLLED_LINES[mod_id]
        reduction = expected[1] < 0
        bounds = [-value for value in reversed(expected)] if reduction else expected
        if (not fresh_trial or old_ids or row["implicitLines"] or row["family"] != family
                or raw_range(new_mods[mod_id], stat, negative=reduction) != bounds):
            return None
        return {"implicitLines": [{**render(english, bounds), "scope": scope, "statKey": stat_key,
                                   "templateKo": korean}]}

    if mod_id not in GLOBAL_LINES:
        return None
    if old_ids or row["implicitLines"]:
        replacement = FRESH_REPLACEMENTS.get(mod_id)
        # A single saved value has no stat identity. Only a separate fresh trial may change it.
        if not fresh_trial or replacement is None or not matches_replacement(row, old_ids, old_mods, replacement):
            return None
    family, stat_key, stat, template, korean = GLOBAL_LINES[mod_id]
    bounds = raw_range(new_mods[mod_id], stat)
    if row["family"] != family or bounds is None:
        return None
    if "#" not in template and bounds != [1, 1]:
        return None
    return {"implicitLines": [{**render(template, bounds), "scope": "global", "statKey": stat_key,
                              "templateKo": korean}]}


def pending_implicit_evidence(row, before, after, old_mods, new_mods):
    """Record pending client data for review without creating any item lines."""
    if before["Id"] != after["Id"]:
        raise ValueError(f"Mismatched client bases for fixed effect evidence: {row['id']}")

    def records(base, mods):
        effects = []
        for mod_id in implicit_ids(base):
            mod = mods[mod_id]
            stats = [{"id": mod[f"Stat{i}"]["Id"], "range": list(mod[f"Stat{i}Value"])}
                     for i in range(1, 9) if mod[f"Stat{i}"]]
            effects.append({"modId": mod_id, "stats": stats, "tags": mod["Tags"],
                            "grantedEffectsPerLevel": mod["GrantedEffectsPerLevel"]})
        return effects

    return {"gameId": before["Id"], "runtimeStatus": "deferred", "before": records(before, old_mods),
            "client": records(after, new_mods),
            "baselinePackStatKeys": [line["statKey"] for line in row["implicitLines"] if line.get("statKey")]}
