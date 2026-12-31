"""Korean gem descriptions with tokens resolved by the in-game gem help formatter."""

COOLDOWN = "재사용 대기시간 회복 속도가 {base_cooldown_speed_+%}% 증가합니다."
RADIUS = "반경이 {active_skill_base_area_of_effect_radius/10}m 늘어납니다."
DURATION = "지속시간이 {base_skill_effect_duration/1000}초 늘어납니다."
RESERVATION = "점유 효율이 {base_reservation_efficiency_+%}% 증가합니다."
PROJECTILES = "투사체가 {base_number_of_projectiles}개 늘어납니다."

HELP = {
    "gem.Shroud": (
        "앞으로 질주하며 은신하고 제자리에 음영을 남깁니다. 음영 주위의 적에게 피해를 주고 실명시킵니다.",
        "음영의 최대 생명력이 {shade_maximum_life_+%}% 증가합니다."),
    "gem.Despair": (
        "{curse_delay_duration_ms/1000}초 후 범위 내 적을 저주해 카오스 저항을 "
        "{-base_skill_buff_chaos_damage_resistance_%_to_apply}% 낮춥니다.",
        "저주 효과가 {curse_effect_+%}% 증가합니다."),
    "gem.HeraldOfBlood": (
        "출혈 효과가 {herald_of_blood_bleeding_effect_granted_+%}% 증가합니다. 혈액상실 상태의 적을 처치하면 "
        "누적 혈액상실에 비례해 주변에 물리 피해를 줍니다.",
        "누적 혈액상실의 {skill_herald_bleeding_enemies_explode_for_%_blood_loss_as_unscalable_physical_damage}%를 추가 피해로 줍니다."),
    "gem.RendingDash": (
        "적을 가로질러 질주하며 바람 칼날을 터뜨리고 혈액상실을 소모해 추가 피해를 줍니다. "
        "생명력이 낮은 적을 마무리하고 처치 시 격분 충전을 얻습니다.", RADIUS),
    "gem.Eclipse": (
        "어둠으로 영광을 {active_skill_requires_X_glory} 모아 일식을 엽니다. 어둠이 다할 때까지 "
        "음영이 사라지지 않고 단검 공격을 은신 공격으로 취급합니다.",
        "{chance_to_retain_40%_of_glory_on_use_%}% 확률로 사용한 영광의 40%를 남깁니다."),
    "gem.ShockAndAwe": (
        "감전으로 영광을 {active_skill_requires_X_glory} 모아 검에 번개를 두릅니다. "
        "공격에 번개 피해를 더하고 근접 명중 시 충전된 볼트를 발사합니다.", DURATION),
    "gem.WhirlingBlades": (
        "회전하며 나아가 단검 {base_number_of_projectiles}개로 주변을 꿰뚫습니다. "
        "매복하면 소모한 어둠에 따라 단검을 더 던집니다.", PROJECTILES),
    "gem.LeapSlam": (
        "최대 6m 앞 평지에 착지하며 반경 {active_skill_base_area_of_effect_radius/10}m 내의 적을 밀어냅니다. "
        "완전히 파괴된 방어구를 소모해 기절을 더 쌓습니다.",
        "방어구가 완전히 파괴된 적에게 주는 피해가 {active_skill_damage_+%_final_vs_fully_broken_armour}% 증폭됩니다."),
    "gem.RavenousSwarm": (
        "적이 접근하면 최대 {ravenous_swarm_maximum_swarm_count}개의 곤충 무리가 적을 추적합니다. "
        "명중하면 중독시키고 방어구를 {apply_X_armour_break_on_hit} 파괴합니다.", RADIUS),
    "gem.GasArrow": (
        "착탄 지점에 {base_skill_effect_duration/1000}초 동안 퍼지는 가스로 적을 중독시킵니다. "
        "기폭 스킬로 구름을 폭발시켜 화염 피해를 줍니다.", RADIUS),
    "gem.Intimidate": (
        "주변의 적을 {warcry_intimidate_for_ms/1000}초 동안 위협합니다. 강화된 근접 공격이 명중하면 충격파가 나갑니다. "
        "인내 충전으로 재사용 대기시간을 무시합니다.", RADIUS),
    "gem.Barrage": (
        "다음 반복 가능한 활 공격을 {empower_barrage_base_number_of_barrage_repeats}회 반복합니다. "
        "소모한 격분 충전마다 반복 횟수가 늘어납니다.",
        "반복 투사체의 피해 감폭 수치가 {-empower_barrage_damage_-%_final_with_repeated_projectiles}%p 줄어듭니다."),
    "gem.Sunder": (
        "땅을 내리쳐 전방에 {sunder_wave_max_steps}단계로 균열을 일으킵니다. 맞은 적들이 충격파를 내뿜고, "
        "이미 방어구가 완전히 파괴된 적은 물리 피해를 더 받습니다.",
        "거리에 따른 정확도 불이익이 {-accuracy_range_penalty_+%}% 감소합니다."),
    "gem.AncestralCry": (
        "점화로 영광을 {active_skill_requires_X_glory} 모아 카옴의 화신이 됩니다. "
        "이동 시 화산 걸음을 발동하고 근접 타격과 강타를 강화합니다.",
        "소모하는 인내 충전마다 지속시간 증폭 수치가 {ancestral_cry_duration_+%_final_per_removable_endurance_charge}%p 늘어납니다."),
    "gem.SlicingWinds": (
        "격분 충전을 모두 소모해 검에 바람을 두릅니다. 검으로 공격하면 바람 칼날을 붙이고 물리 파장을 일으킵니다. "
        "다시 사용하면 효과가 강해지고 길어집니다.",
        "지속시간이 {skill_effect_duration_+%}% 증가합니다."),
    "gem.Tornado": (
        "{base_skill_effect_duration/1000}초 동안 적을 빨아들여 지속 물리 피해를 줍니다. "
        "원소 지대와 겹치면 해당 원소의 디버프와 피해를 더합니다.", DURATION),
    "gem.BladeOfNight": (
        "단검을 휘둘러 명중한 적에게 어둠의 장악을 발동합니다. 매복 시 적에게 질주해 넓게 벱니다.",
        "피해의 {active_skill_base_all_damage_%_to_gain_as_chaos}%를 추가 카오스 피해로 얻습니다."),
    "gem.Comet": (
        "얼음 혜성을 떨어뜨려 냉기 피해를 줍니다. 화염 주입을 소모하면 범위가 넓어지고 화염 피해를 더합니다.",
        "{base_spell_%_chance_to_echo}% 확률로 주문이 메아리칩니다."),
    "gem.OilGrenade": (
        "유탄이 적에게 충돌하거나 {base_skill_detonation_time/1000}초가 지나면 기름을 뿌립니다. "
        "기폭 스킬이나 점화 지대로 기름에 불을 붙일 수 있습니다.", COOLDOWN),
    "gem.PainOffering": (
        "살아 있는 해골 폭풍 마법사를 가시로 꿰어 주변 소환수의 공격·시전 속도를 {pain_offering_attack_and_cast_speed_+%}%, "
        "피해를 {pain_offering_damage_+%}% 높입니다. 가시가 사라지면 효과도 끝납니다.", RADIUS),
    "gem.Contagion": (
        "{base_skill_effect_duration/1000}초 동안 지속 카오스 피해를 줍니다. 대상이 죽으면 전염과 저주, "
        "다른 지속 카오스 피해가 주변으로 퍼집니다.",
        "전염의 대상이 {contagion_number_of_additional_targets}명 늘어납니다."),
    "gem.Earthshatter": (
        "땅을 강타해 균열 끝에 흙 기둥을 세웁니다. 기둥은 최대 {spike_slam_max_spikes}개까지 남고 "
        "함성이 닿거나 4m 안에서 용언을 사용하면 터집니다.",
        "기둥 하나당 피해가 {earthshatter_damage_+%_final_per_spike}% 증폭됩니다."),
    "gem.ShadowAssault": (
        "세 번 연속으로 타격합니다. 마지막 타격으로 음영을 불러 적을 관통하고, 매복하면 즉시 마지막 타격을 가합니다.",
        "음영의 지속시간이 {shade_duration_+%}% 증가합니다."),
    "gem.EtherealKnives": (
        "뒤로 뛰며 부채꼴로 단검을 던져 적을 꿰뚫습니다. 은신 중에는 직접 피해 대신 강한 영체 꿰뚫기를 부여합니다.", PROJECTILES),
    "gem.IncendiaryShot": (
        "날아가면서 갈라지는 화염 볼트를 장전합니다. 파편은 적과 그 뒤쪽 부채꼴 범위에 피해를 주고 점화합니다.",
        "명중한 파편 하나당 점화 지속시간이 {ignite_duration_+%_per_shotgun_pellet_hit}% 증가합니다."),
    "gem.ResonatingShield": (
        "방어도가 있는 방패와 한손 근접 무기를 듭니다. 사용 후 1.5초 안에 방어를 누르고 있는 동안 "
        "공격을 막으며 충격파로 방어구를 {apply_X_armour_break_on_hit} 파괴합니다.",
        "방어구 파괴량이 {armour_break_amount_+%}% 증가합니다."),
    "gem.Entangle": (
        "뿌리가 땅을 가르며 전진합니다. {base_skill_effect_duration/1000}초 동안 균열에서 덩굴이 뻗어 "
        "주변 적에게 피해를 주고 느려지게 합니다.",
        "{skill_additional_fissure_chance_%}% 확률로 균열이 하나 더 생깁니다."),
    "gem.Pounce": (
        "맨손이나 근접 무기로 최대 4m를 도약해 맞은 적 중 가장 희귀한 적에게 포식자의 징표를 겁니다. "
        "대상이 죽으면 늑대를 부릅니다. 징표 젬을 담으면 그 젬이 자체 비용과 재사용 대기시간으로 대신 발동합니다.",
        "포식자의 징표로 받는 피해 증가량이 근처 적마다 {skill_wolf_mark_damage_taken_+%_per_nearby_enemy}%p, "
        "최대치는 {skill_wolf_mark_damage_taken_+%_cap}%p 늘어납니다."),
    "gem.OrbOfStorms": (
        "최대 {base_skill_effect_duration/1000}초 동안 적에게 연쇄 번개를 쏘는 보주를 만듭니다. "
        "지속시간이 끝나거나 타격 횟수를 소진하면 번개 주입 잔류물이 남습니다.",
        "번개가 {number_of_chains}회 더 연쇄됩니다."),
    "gem.FrostWall": (
        "얼음 결정으로 길을 막습니다. 결정이 깨지면 냉기 폭발을 일으키고, 번개 주입을 소모하면 번개 폭발을 더합니다.", COOLDOWN),
    "gem.GladiatorsProwess": (
        "양손의 검을 휘둘러 흘려보낸 적에게 선혈의 폭발을 일으키거나 기절 준비가 된 적을 강력 기절시킵니다. "
        "공격 직후 방어를 유지하면 준비 태세가 이어집니다.",
        "출혈 효과가 {active_skill_bleeding_effect_+%_final}%, 기절 축적이 "
        "{active_skill_hit_damage_stun_multiplier_+%_final}% 증폭됩니다."),
    "gem.IceTippedArrows": (
        "다음 활 공격 {shearing_bolts_number_of_empowered_attacks}회의 물리 피해를 냉기로 전환하고, "
        "명중하면 얼음 파편을 발사합니다. 격분 충전으로 재사용 대기시간을 무시합니다.", COOLDOWN),
    "gem.EchoingStrikes": (
        "격분 충전을 모두 소모해 다음 타격을 강화합니다. 잔상이 다른 위치에서 같은 타격을 반복합니다.", COOLDOWN),
    "gem.Thunderstorm": (
        "{base_skill_effect_duration/1000}초 동안 벼락과 폭우를 부릅니다. 젖은 적은 감전과 동결에 취약해지고 식물은 과성장합니다.",
        "흠뻑 젖음 효과가 {active_skill_drenched_magnitude_+%_final}% 증폭됩니다."),
    "gem.BladeConduit": (
        "검으로 번개를 끌어와 주위를 폭발시키고 {base_skill_effect_duration/1000}초 동안 감전 지대를 남깁니다.", COOLDOWN),
    "gem.SkeletalStormMage": (
        "활성화한 칸마다 연쇄 번개를 쓰는 해골 마법사를 하나씩 소환합니다. 부활 대기시간은 최대 {minion_revival_time_ms/1000}초입니다. "
        "명령을 내리면 살아 있는 마법사가 해골 사체에 벼락을 떨어뜨립니다.",
        "소환수가 최대 생명력의 {minion_maximum_life_%_to_gain_as_maximum_energy_shield}%를 에너지 보호막으로 얻습니다."),
    "gem.LivingBomb": (
        "적에게 화염의 씨앗을 심습니다. 대상이 충분한 피해를 받거나 죽으면 폭발하고 화염 주입 잔류물이 남습니다.",
        "점화 효과가 {active_skill_ignite_effect_+%_final}% 증폭됩니다."),
    "gem.BladeVortex": (
        "집중 유지 중 무기를 주위로 돌리며 적에게서 꿰뚫기를 뽑아 칼날로 만듭니다. "
        "다시 사용하면 집중을 멈춥니다. 뽑아낸 칼날은 정해진 횟수를 명중할 때까지 남습니다.",
        "칼날 하나가 {blade_vortex_maximum_number_of_hits_per_blade}회 더 명중합니다."),
    "gem.Earthrend": (
        "검으로 땅을 갈라 균열 끝에 칼날을 솟구치게 합니다. 준비 태세에서는 균열을 따라 칼날이 차례로 솟아납니다.",
        "효과 범위가 {base_skill_area_of_effect_+%}% 증가하고 칼날 반경이 {active_skill_base_area_of_effect_radius/10}m 늘어납니다."),
    "gem.Firestorm": (
        "목표 지점에 {base_skill_effect_duration/1000}초 동안 화염을 퍼붓습니다. 화염 주입으로 범위를 넓히고 "
        "냉기와 번개 주입으로 각각 얼음과 벼락을 더합니다.", RADIUS),
    "gem.ForgeHammer": (
        "불타는 망치를 던져 땅에 박습니다. 다시 사용하면 망치를 회수하고 대기시간을 초기화합니다. "
        "망치 4m 안에서 함성이나 용언을 사용하면 망치가 깨지며 용암 균열이 생깁니다.", COOLDOWN),
    "gem.TornadoShot": (
        "착탄 지점에 지속 물리 피해를 주는 회오리를 만듭니다. 회오리에 쏜 화살과 석궁 볼트를 복제해 사방으로 날립니다.",
        "복제한 투사체의 피해 감폭 수치가 {tornado_shot_projectile_damage_+%_final}%p 줄어듭니다."),
    "gem.BloodiedBlade": (
        "전방을 두 번 벱니다. 흘려보낸 적에게 선혈의 폭발을 일으키며 격분 충전을 소모하면 맞은 적마다 폭발합니다. "
        "공격 직후 방어를 유지하면 준비 태세가 이어집니다.",
        "출혈 효과가 {active_skill_bleeding_effect_+%_final}% 증폭됩니다."),
    "gem.ArmourBreaker": (
        "적을 세게 후려쳐 밀어내고 방어구를 {apply_X_armour_break_on_hit} 파괴합니다.",
        "방어구 파괴량이 {armour_breaker_armour_break_amount_+%_final}% 증폭됩니다."),
    "gem.ManaTempest": (
        "폭풍 안에서 마나를 쓰는 주문에 피해의 {non_skill_base_all_damage_%_to_gain_as_lightning_with_spells_from_buff}%를 "
        "번개 피해로 더합니다. 마나를 쓸수록 유지 비용이 커집니다.",
        "폭풍이 끝난 뒤 강화 효과가 {mana_tempest_effects_linger_X_ms/1000}초 더 지속됩니다."),
    "gem.Berserk": (
        "격노 효과가 {skill_base_rage_effect_+%_to_apply}% 증가합니다. 격노가 줄지 않는 동안에는 생명력을 잃습니다.",
        "격노 효과가 {skill_base_rage_effect_+%_to_apply}% 더 증가합니다."),
    "gem.Blasphemy": (
        "장착한 저주를 주변 적에게 적용하는 오라로 바꿉니다. 저주마다 정신력을 "
        "{blasphemy_base_spirit_reservation_per_socketed_curse} 점유합니다.", RESERVATION),
    "gem.ManaRemnants": (
        "원소 상태 이상에 걸린 적에게 치명타를 가하거나 처치하면 마나 잔류물이 생길 수 있습니다. "
        "획득 시 마나가 {mana_remnants_mana_gain_per_globe} 회복되며 최대치를 넘을 수 있습니다.",
        "잔류물 하나당 마나를 {mana_remnants_mana_gain_per_globe} 더 얻습니다."),
    "gem.ScavengedPlating": (
        "적의 방어구를 완전히 파괴하면 판금을 주워 최대 {scavenged_plating_maximum_stacks_display}회 중첩합니다. "
        "중첩마다 방어도와 가시 피해가 늘어납니다.", DURATION),
    "gem.WitheringPresence": (
        "근처의 적에게 {skill_withering_presence_frequency_ms/1000}초마다 위축을 걸어 "
        "{base_skill_effect_duration/1000}초 동안 지속 피해를 더 받게 합니다.", DURATION),
    "gem.OverwhelmingPresence": (
        "오라 범위 내 적의 기절 한계치를 {-skill_overwhelming_pressure_aura_enemy_stun_threshold_+%_final}%, "
        "원소 상태 이상 한계치를 {-skill_overwhelming_pressure_aura_enemy_ailment_threshold_+%_final}% 낮춥니다.",
        "오라 효과가 {aura_effect_+%}% 증가합니다."),
    "gem.EternalRage": (
        "활성화한 동안 분당 격노를 {ceaseless_rage_base_rage_regeneration_per_minute} 재생합니다.",
        "분당 격노를 {ceaseless_rage_base_rage_regeneration_per_minute} 더 재생합니다."),
    "gem.Convalescence": (
        "사용하면 에너지 보호막이 즉시 재충전되고 잠시 재충전이 끊기지 않습니다. 보호막이 가득 차면 효과가 끝납니다.", DURATION),
    "gem.DefianceBanner": (
        "공격으로 영광을 모아 깃발을 꽂습니다. 범위 안에서 내 방어도, 회피, 이동 속도가 증가합니다. "
        "동료에게 공유한 방어도와 무리·늑대·해골의 이동 속도도 증가합니다.", RESERVATION),
    "gem.ProjectedMirage": (
        "담은 공격에 맞는 활이나 석궁을 꺼내고 적 근처에서 질주를 시작하면 신기루가 공격합니다. "
        "발사할 때 담은 공격의 비용을 냅니다.", DURATION),
    "gem.DreadBanner": (
        "공격으로 영광을 모아 깃발을 꽂습니다. 범위 안에서 내 원소 상태 이상 한계치와 원소 저항 최대치가 증가합니다.", RESERVATION),
    "gem.MagmaBarrier": (
        "막기 확률이 {skill_igneous_shield_grants_block_chance_+%}% 증가하고 방패에 용암이 찹니다. "
        "방패를 들어 막으면 용암을 뿌리고 인내 충전을 얻습니다.",
        "막기 확률이 {skill_igneous_shield_grants_block_chance_+%}% 더 증가합니다."),
    "gem.ElementalConflux": (
        "{base_skill_effect_duration/1000}초마다 무작위로 고른 원소의 피해가 "
        "{skill_elemental_conflux_active_element_damage_+%_final}% 증폭됩니다. 같은 원소가 다시 선택될 수 있습니다.",
        "선택된 원소의 피해 증폭 수치가 {skill_elemental_conflux_active_element_damage_+%_final}%p 늘어납니다."),
    "gem.GrimBargain": (
        "최근 치명타를 명중시켰다면 어둠을 재생하고, 스킬 사용 시 소모한 것으로 간주하는 어둠이 늘어납니다.",
        "소모한 것으로 간주하는 어둠이 {skill_buff_grants_skills_count_as_consuming_darkness_amount_+%}% 더 늘어납니다."),
    "sup.Efficiency2": (
        "지속형이 아닌 스킬의 비용을 {-support_inspiration_cost_+%_final}% 감폭합니다.", "비용 {-support_inspiration_cost_+%_final}% 감폭"),
    "sup.Rage3": (
        "근접 명중 시 격노를 {gain_x_rage_on_melee_hit} 얻고, 격노가 최대치 미만이면 공격 속도가 "
        "{support_rage_attack_speed_+%_while_not_at_maximum_rage}% 증가합니다.",
        "명중 시 격노 {gain_x_rage_on_melee_hit}, 최대 미만일 때 공격 속도 "
        "{support_rage_attack_speed_+%_while_not_at_maximum_rage}% 증가"),
    "sup.HarmonicRemnants2": (
        "보조 대상 스킬로 만든 잔류물의 획득 범위가 {remnant_pickup_range_+%}% 증가합니다.", "잔류물 획득 범위 {remnant_pickup_range_+%}% 증가"),
    "sup.AbundantRemnants2": (
        "잔류물을 만드는 스킬이 {chance_%_to_create_additional_remnant}% 확률로 하나를 더 만듭니다.", "추가 잔류물 생성 확률 {chance_%_to_create_additional_remnant}%"),
    "sup.AncestralCall2": (
        "{ancestral_call_spirit_strike_interval_ms/1000}초마다 타격 스킬을 선대의 힘으로 강화합니다.", "{ancestral_call_spirit_strike_interval_ms/1000}초마다 타격 강화"),
}
