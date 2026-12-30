"""Give every active gem of the 1.0 trial its client quality effect and the Korean text that names it."""

from __future__ import annotations

from client_version import CLIENT_VERSION
import preview_gems_poe2 as review


QUALITY_SOURCE = f"PoE2 client {CLIENT_VERSION} data/balance/grantedeffectqualitystats.datc64"
# The rows of that table whose values differ from the 0.5 gem pack, keyed by the pack's granted effect.
# check_quality compares every active gem with the pinned client, so a later client stops the compiler here. Each entry is [stat, value per 1%, stat sets counted from 0];
# no stat set means all of them. The second list is the client's alternative quality, which the runtime does not use.
CLIENT_ROWS = {
    "SparkPlayer": ([["base_projectile_speed_+%", 1.5, []]], [["base_number_of_projectiles", .15, []]]),
    "FrostboltPlayer": ([["active_skill_projectile_damage_+%_final_if_pierced_enemy", 1, []]],
                        [["spell_skill_%_chance_to_fire_8_additional_projectiles_in_nova", .5, [0]]]),
    "FrostDartsPlayer": ([["spell_skills_fire_2_additional_projectiles_final_chance_%", .5, [0]]],
                         [["number_of_additional_forks_base", .05, [0]]]),
    "BallLightningPlayer": ([["active_skill_base_area_of_effect_radius", .2, [0]]],
                            [["spell_skill_%_chance_to_fire_8_additional_projectiles_in_nova", .5, [0]]]),
    "ArcPlayer": ([["number_of_chains", .1, [0]]],
                  [["active_skill_projectile_damage_+%_final_for_each_remaining_chain", .1, []]]),
    "IceNovaPlayer": ([["active_skill_damage_+%_final_vs_chilled_enemies", 1, []]],
                      [["chance_to_not_consume_infusion_%", 1, []]]),
    "BoneshatterPlayer": ([["active_skill_physical_damage_+%_final", 1, []]],
                          [["active_skill_area_of_effect_+%_final", 1, [1]]]),
    "RollingSlamPlayer": ([["active_skill_stun_threshold_+%_while_performing_action", 5, [0, 1, 2]]],
                          [["active_skill_area_of_effect_+%_final", 1, []]]),
    "IceShotPlayer": ([["active_skill_chill_effect_+%_final", 1.5, []]],
                      [["movement_speed_penalty_+%_while_performing_action", -1, []]]),
    "ArcticArmourPlayer": ([["maximum_number_of_arctic_armour_stationary_stacks", .05, []]],
                           [["arctic_armour_armour_granted_+%_per_stage", .25, []]]),
    "HeraldOfAshPlayer": ([["herald_of_ash_%_overkill_damage_as_fire_attack_damage", .25, [1]]],
                          [["herald_of_ash_fire_damage_+%", 1, []]]),
    "MetaCastOnCritPlayer": ([["base_reservation_efficiency_+%", .5, []]],
                             [["cast_on_crit_global_critical_hit_chance_granted_+%", .5, []]]),
    "Cyclone": ([["movement_speed_penalty_+%_while_performing_action", -1, []]],
                [["active_skill_area_of_effect_+%_final", 1, []]]),
}

# The pack borrows the PoE1 skill, so its granted effect is not the client's.
CLIENT_EFFECTS = {"Cyclone": "CyclonePlayer"}

RESERVATION_HELP = "정신력 예약 효율이 {base_reservation_efficiency_+%}% 증가합니다."
TWO_PROJECTILES_HELP = "{spell_skills_fire_2_additional_projectiles_final_chance_%}% 확률로 2발을 더 쏩니다."
# Shown after the gem help once the gem has quality. The gems that 1.0 adds carry their own text.
HELP = {
    "gem.Spark": "불꽃이 {base_projectile_speed_+%}% 빨라집니다.",
    "gem.Fireball": TWO_PROJECTILES_HELP,
    "gem.FrostBolt": "적을 꿰뚫은 뒤의 구체 피해가 {active_skill_projectile_damage_+%_final_if_pierced_enemy}% 증폭됩니다.",
    "gem.FrostDarts": TWO_PROJECTILES_HELP,
    "gem.BallLightning": "피해를 주는 반경이 {active_skill_base_area_of_effect_radius/10}m 넓어집니다.",
    "gem.Arc": "{number_of_chains}번 더 옮겨 갑니다(10%마다 1번).",
    "gem.IceNova": "냉각된 적에게 주는 적중 피해가 {active_skill_damage_+%_final_vs_chilled_enemies}% 증폭됩니다.",
    "gem.LightningArrow": "감전 확률이 {active_skill_shock_chance_+%_final}% 증폭됩니다.",
    "gem.IceShot": "화살과 파편의 냉각 효과가 {active_skill_chill_effect_+%_final}% 더해집니다.",
    "gem.PoisonBurstArrow": "중독 피해가 {active_skill_poison_effect_+%_final}% 증폭됩니다.",
    "gem.StormcallerArrow": "감전이 {shock_duration_+%}% 오래갑니다.",
    "gem.Archmage": RESERVATION_HELP,
    "gem.IronWard": "터뜨릴 때 기절 누적이 {active_skill_hit_damage_stun_multiplier_+%_final}% 더해집니다.",
    "gem.ArcticArmour": "최대 단계가 {maximum_number_of_arctic_armour_stationary_stacks}단계 늘어납니다(20%마다 1단계).",
    "gem.TimeOfNeed": "회복하는 PoE 생명력이 {skill_time_of_need_gain_x_life} 늘어납니다.",
    "gem.HeraldOfIce": "폭발 반경이 {active_skill_base_area_of_effect_radius/10}m 넓어집니다.",
    "gem.HeraldOfAsh": "초과 피해의 {herald_of_ash_%_overkill_damage_as_fire_attack_damage}%를 더 줍니다.",
    "gem.HeraldOfThunder": "번개가 {herald_of_thunder_storm_max_hits}번 더 떨어집니다(10%마다 1번).",
    "gem.HeraldOfPlague": "이동을 늦출 확률이 {hinder_chance_%_on_spreading_poioson}%가 됩니다.",
    "gem.CastOnCriticalStrike": RESERVATION_HELP,
    "gem.CastOnElementalAilment": "에너지를 {energy_generated_+%}% 더 모읍니다.",
    "gem.CombatFrenzy": "{chance_to_gain_1_more_charge_%}% 확률로 격분 충전을 하나 더 얻습니다.",
    "gem.ChargeRegulation": "충전을 소모하는 간격이 {consume_frenzy_power_and_endurance_charge_every_x_ms/1000}초 길어집니다.",
}


def apply_quality(gems, action):
    owners = {effect["grantedEffectId"]: (key, effect) for key, gem in gems.items() for effect in gem["effects"]}
    for effect_id, (stats, alternative) in CLIENT_ROWS.items():
        key, effect = owners[effect_id]
        if effect.get("qualityStats") == stats and effect.get("altQualityStats") == alternative:
            raise ValueError(f"The gem pack already has the client quality of {effect_id}")
        effect.update(qualityStats=[list(row) for row in stats], altQualityStats=[list(row) for row in alternative])
        action.setdefault(key, {})["qualityStatsSource"] = QUALITY_SOURCE
    for key, text in HELP.items():
        gem = gems[key]
        stats = {row[0] for effect in gem["effects"] for row in effect.get("qualityStats", [])}
        if not gem["ready"] or "qualityHelpKo" in gem or not any("{" + stat in text for stat in stats):
            raise ValueError(f"Review the quality text of {key}")
        gem["qualityHelpKo"] = text
        action.setdefault(key, {})["qualityHelp"] = True


def client_quality(row, stats, values, stat_sets):
    names = review.ref_ids(row, stats)
    return [[name, value / 1000, row[stat_sets]] for name, value in zip(names, row[values], strict=True)]


def runtime_quality(effect_id, stats, count):
    # The 1.0.1 Snipe row names a fourth set that does not exist. Sets are
    # zero-based. Both explosions (1, 2) have radii, the arrow (0) has none.
    if effect_id == "SnipePlayer":
        if count != 3 or stats != [["active_skill_base_area_of_effect_radius", .2, [1, 2, 3]]]:
            raise ValueError(f"Review client quality targets: {effect_id}")
        return [[stats[0][0], stats[0][1], [1, 2]]]
    return stats


def check_quality(gems, rows):
    """Every active gem must have the quality of the pinned client."""
    # ReadiedStancePlayer is shared by two gems. Validate both owners.
    owners = [(CLIENT_EFFECTS.get(effect["grantedEffectId"], effect["grantedEffectId"]), key, effect)
              for key, gem in gems.items() if key.startswith("gem.")
              for effect in gem["effects"] if not effect.get("support")]
    client = review.by_key([{**row, "Id": row["GrantedEffect"]["Id"]} for row in rows], "Id",
                           {effect_id for effect_id, _, _ in owners})
    for effect_id, key, effect in owners:
        expected = [], []
        if row := client.get(effect_id):
            if row["AddTypes"] or row["AddMinionTypes"]:
                raise ValueError(f"The client quality of {key} also adds skill types: {effect_id}")
            expected = (client_quality(row, "Stats", "StatsValuesPermille", "ApplyToStatSets"),
                        client_quality(row, "AltStats", "AltStatValuesPermille", "AltApplyToStatSets"))
        if effect_id == "SnipePlayer":
            if effect["source"].get("clientQualityStats") != expected[0]:
                raise ValueError(f"Client quality provenance differs: {effect_id}")
            expected = runtime_quality(effect_id, expected[0], len(effect["statSets"])), expected[1]
        if (effect["qualityStats"], effect["altQualityStats"]) != expected:
            raise ValueError(f"The quality of {key} differs from the client: {effect_id}, {expected}")
