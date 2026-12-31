#include "core/FieldSpells.h"

#include "core/NativeBinding.h"
#include "core/PassiveConditions.h"
#include "core/SkillSystem.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    std::optional<FieldSpell> ReadFieldSpell(const DataPack& pack, const GemInstance& gem,
        const StatSnapshot& stats, const ComputedSkillStats& slot)
    {
        FieldSpell s;
        s.kind = FieldKindOf(gem.gemId);
        if (s.kind == FieldKind::None || stats.gemGeneration != 1 || !gem.instanceId ||
            slot.gemInstanceId != gem.instanceId || slot.gemId != gem.gemId || !gem.level || gem.level > kMaxGemLevel) return {};
        const auto* def = pack.FindGem(gem.gemId, 1, stats.SkillQuality(gem.quality));
        if (!def) return {};
        const auto level = def->CalculationLevel(gem.level, stats.requiredAttributeSkillLevels);
        const auto* row = def->GetCalculationRow(level);
        if (!row) return {};
        const auto value = [row](const char* key) { return row->GetStat(key); };
        const auto count = [&value](const char* key) {
            const auto v = value(key);
            return std::isfinite(v) ? static_cast<unsigned>(std::clamp(v, 0.0, 255.0)) : 0u;
        };
        const auto durationScale = stats.skillDurationMultiplier * slot.supportDamage.durationMult;
        const double area = slot.areaMult * kPoe2ToSkyrimDistanceScale;
        const auto* primary = slot.FindDamageSource(1);
        if (IsPlacedSpell(s.kind) && !primary) return {};
        s.radius = primary && primary->radiusSkyrim > 0 ? primary->radiusSkyrim :
            value("active_skill_base_area_of_effect_radius") * area;
        s.secondaryRadius = value("active_skill_base_secondary_area_of_effect_radius") * area;
        s.duration = value("base_skill_effect_duration") * durationScale / 1000.0;
        s.secondaryDuration = value("base_secondary_skill_effect_duration") * durationScale / 1000.0;
        const auto dot = [&](const char* key, DamageType type) {
            if (stats.passiveAilments.cannotDealDamageOverTime || !primary ||
                (type == DamageType::Chaos && slot.dealNoChaos)) return 0.0;
            NativeHitKind kind;
            kind.area = primary->isAreaDamage;
            kind.triggered = slot.isTriggered;
            kind.supportDamage = slot.supportDamage;
            const auto inc = stats.nativeHits.IncreasedPct(kind);
            return value(key) / 60.0 * primary->exactDamageMoreMult *
                std::max(0.0, 1.0 + inc[static_cast<std::size_t>(type)] / 100.0);
        };
        switch (s.kind) {
        case FieldKind::Contagion:
            s.dotPerSec = dot("base_chaos_damage_to_deal_per_minute", DamageType::Chaos);
            s.decayPerSec = value("base_decay_to_inflict_per_minute") / 60.0;
            s.extraTargets = count("contagion_number_of_additional_targets");
            s.poisonTargets = count("skill_spreads_each_poison_X_times_across_available_targets_when_spreading_poisons");
            s.spreadMorePct = value("contagion_spread_magnitude_+%_final");
            s.spreadCapPct = value("contagion_maximum_spread_magnitude_+%_final");
            break;
        case FieldKind::Tornado:
            s.dotPerSec = dot("base_physical_damage_to_deal_per_minute", DamageType::Physical);
            if (!slot.dealNoElemental)
                s.elementalPerSec = value("active_skill_base_elemental_damage_to_deal_per_minute") / 60.0 * primary->exactDamageMoreMult;
            s.period = value("tornado_pull_interval_ms") / 1000.0;
            s.pullPct = value("tornado_pull_strength_%");
            s.slowPct = value("tornado_slow_%_at_max_range");
            s.movePct = value("tornado_movement_speed_+%_final");
            s.failedPullCooldown = value("tornado_failled_pull_cooldown_ms") / 1000.0;
            s.limit = count("number_of_tornados_allowed");
            break;
        case FieldKind::Comet:
            s.delay = value("comet_fall_time_ms") / 1000.0;
            s.duration = s.delay;
            s.backstepRange = value("range_backflip_conditional_distance") * kPoe2ToSkyrimDistanceScale;
            s.extraEchoPct = value("base_spell_%_chance_to_echo");
            break;
        case FieldKind::Entangle: {
            s.period = value("entangle_apply_vines_every_X_ms") / 1000.0;
            s.limit = count("base_number_of_entangle_roots_allowed");
            s.overgrownRatePct = value("entangle_duration_speed_+%_when_wet");
            s.extraFissurePct = value("skill_additional_fissure_chance_%");
            const auto* vine = def->FindStatSet(2);
            if (!vine) return {};
            const auto v = [vine, level](const char* k) { return vine->GetEffectiveStat(level, k); };
            s.vineDuration = v("entangle_vine_duration_ms") * durationScale / 1000.0;
            s.vineSlowPct = -v("entangle_base_movement_speed_+%_final_per_applied_stack");
            s.vines = static_cast<unsigned>(std::clamp(v("entangle_vines_maximum_number_of_vines_allowed"), 0.0, 12.0));
            s.extraVines = static_cast<unsigned>(std::clamp(v("entangle_vines_additional_number_of_vines_allowed_when_wet"), 0.0, 12.0));
            if (!s.vines || !(s.vineDuration > 0)) return {};
            break;
        }
        case FieldKind::Orb:
            s.period = value("orb_of_storms_base_bolt_frequency_ms") / 1000.0;
            s.limit = count("orb_of_storms_base_maximum_number_of_orbs");
            s.strikes = count("orb_of_storms_maximum_number_of_hits");
            s.chainRange = value("arc_chain_distance") * kPoe2ToSkyrimDistanceScale;
            s.nearFraction = value("orb_of_storms_minimum_placement_range_%") / 100.0;
            s.farFraction = value("orb_of_storms_maximum_placement_range_%") / 100.0;
            if (!s.strikes || !(s.farFraction >= s.nearFraction && s.nearFraction >= 0)) return {};
            break;
        case FieldKind::Wall:
            if (const auto* lightning = def->FindStatSet(2))
                s.secondaryRadius = lightning->GetEffectiveStat(level, "active_skill_base_secondary_area_of_effect_radius") * area;
            s.delay = value("wall_expand_delay_ms") / 1000.0;
            s.wallLength = value("wall_maximum_length") * kPoe2ToSkyrimDistanceScale;
            s.crystalLife = value("frost_wall_maximum_life");
            s.earlyDamagePct = value("ice_crystals_damage_+%_final_for_first_500_ms_when_not_killed_by_self");
            if (!(s.wallLength > 0 && s.crystalLife > 0)) return {};
            break;
        case FieldKind::Thunderstorm: {
            s.period = value("lightning_storm_hit_frequency_ms") / 1000.0;
            s.variance = value("lightning_storm_hit_frequency_variance_ms") / 1000.0;
            s.prevention = value("lightning_storm_hit_prevention_duration_ms") / 1000.0;
            s.limit = count("lightning_storm_max_number_of_storms");
            s.maxTargetLevel = count("thunderstorm_wet_debuff_cannot_apply_to_targets_above_level");
            const auto magnitude = 1 + value("active_skill_drenched_magnitude_+%_final") / 100.0;
            s.shockMorePct = value("thunderstorm_wet_debuff_shock_chance_on_+%_final") * magnitude;
            s.freezeMorePct = value("thunderstorm_wet_debuff_hit_damage_freeze_multiplier_+%_final") * magnitude;
            break;
        }
        case FieldKind::LivingBomb:
            s.limit = count("living_bomb_base_number_of_bombs_allowed");
            s.thresholdPct = value("living_bomb_damage_threshold_%_of_ailment_threshold");
            s.igniteMorePct = value("active_skill_ignite_effect_+%_final");
            if (!(s.thresholdPct > 0)) return {};
            break;
        case FieldKind::Firestorm:
            s.limit = count("firestorm_max_number_of_storms");
            s.period = value("fire_storm_fireball_delay_ms") / 1000.0;
            s.delay = value("rain_hit_delay_ms") / 1000.0;
            s.firstFall = value("firestorm_fall_time_ms") / 1000.0;
            s.fireRadiusBonus = value("firestorm_secondary_radius_+_if_consumed_fire_infusion") * area;
            s.fireFrequencyPct = value("firestorm_bolt_frequency_+%_if_consumed_fire_infusion");
            s.fireDamagePct = value("firestorm_damage_+%_final_if_consumed_fire_infusion");
            break;
        case FieldKind::Tempest:
            s.radius = value("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
            s.manaPercentPerMinute = slot.manaPercentPerMinute;
            s.lifePercentPerMinute = slot.lifePercentPerMinute;
            s.drainAddedPct = value("mana_tempest_mana_cost_%_to_add_to_cost_per_second");
            s.lightningGainPct = value("non_skill_base_all_damage_%_to_gain_as_lightning_with_spells_from_buff");
            s.linger = value("mana_tempest_effects_linger_X_ms") / 1000.0;
            s.splits = count("mana_tempest_empowered_spells_split_to_X_additional_targets");
            if (!(row->manaPercentPerMinute > 0 && s.lightningGainPct > 0)) return {};
            break;
        case FieldKind::Blasphemy: {
            const auto* effect = def->FindAdditionalEffect("SupportBlasphemyPlayer");
            const auto* curse = effect ? effect->GetLevel(level) : nullptr;
            if (!curse) return {};
            s.curseFactor = 1 + curse->GetStat("support_blasphemy_curse_effect_+%_final") / 100.0;
            s.radius = curse->GetStat("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
            if (!(s.curseFactor > 0 && s.radius > 0)) return {};
            break;
        }
        case FieldKind::Withering:
            s.period = value("skill_withering_presence_frequency_ms") / 1000.0;
            s.radius = PassiveRadius(kPresenceRadiusBase, stats.passiveAilments.presenceAreaIncPct, kPoe2ToSkyrimDistanceScale);
            break;
        case FieldKind::Conflux:
            s.confluxMorePct = value("skill_elemental_conflux_active_element_damage_+%_final");
            break;
        default: return {};
        }
        if (s.kind != FieldKind::Conflux && !(s.radius > 0)) return {};
        if (s.kind != FieldKind::Blasphemy && s.kind != FieldKind::Tempest && !(s.duration > 0)) return {};
        if ((s.kind == FieldKind::Withering || s.kind == FieldKind::Entangle || s.kind == FieldKind::Tornado ||
                s.kind == FieldKind::Firestorm || s.kind == FieldKind::Thunderstorm || s.kind == FieldKind::Orb) &&
            !(s.period > 0)) return {};
        if (!s.limit || !std::isfinite(s.radius + s.period + s.duration + s.secondaryRadius + s.dotPerSec)) return {};
        return s;
    }

    double WallShove(double across, double seconds) noexcept
    {
        constexpr double kClear = 58, kMiddle = -25, kSpeed = 420;  // 벽 두께의 절반에 몸의 반지름을 더한 거리
        if (!std::isfinite(across) || std::abs(across) >= kClear || !(seconds > 0)) return 0;
        const double left = (across < kMiddle ? -kClear : kClear) - across;
        return std::clamp(left, -kSpeed * seconds, kSpeed * seconds);
    }

    bool CrossesCrystal(const std::array<double, 3>& from, const std::array<double, 3>& to) noexcept
    {
        constexpr std::array low{ -35.0, -35.0, 0.0 };
        constexpr std::array high{ 35.0, 35.0, 105.0 };
        double enter = 0, leave = 1;
        for (std::size_t i = 0; i < from.size(); ++i) {
            const auto delta = to[i] - from[i];
            if (!std::isfinite(delta)) return false;
            if (std::abs(delta) < 1e-8) {
                if (from[i] < low[i] || from[i] > high[i]) return false;
                continue;
            }
            const auto a = (low[i] - from[i]) / delta;
            const auto b = (high[i] - from[i]) / delta;
            enter = std::max(enter, std::min(a, b));
            leave = std::min(leave, std::max(a, b));
            if (enter > leave) return false;
        }
        return true;
    }

    double FieldSpell::SpreadMultiplier(unsigned hops) const noexcept
    {
        return 1.0 + std::min(spreadCapPct, spreadMorePct * hops) / 100.0;
    }

    double FieldSpell::CrystalMultiplier(double elapsed, bool destroyedByCaster) const noexcept
    {
        if (!CrystalActive(elapsed)) return 0;
        return !destroyedByCaster && elapsed < delay + 0.5 ? std::max(0.0, 1 + earlyDamagePct / 100.0) : 1.0;
    }

    bool Contagion::Reapply(const FieldSpell& incoming, unsigned depth) noexcept
    {
        if (!(incoming.duration > 0) || !std::isfinite(incoming.duration + incoming.dotPerSec + incoming.decayPerSec))
            return false;
        if (remaining > 0 && Magnitude() > incoming.dotPerSec * incoming.SpreadMultiplier(depth)) return false;
        if (remaining <= 0) decay = 0;  // 만료된 자식 효과의 부패는 다음 감염으로 넘기지 않는다.
        // 이미 누적된 피해와 부패는 갱신 직전의 배율로 보존한다.
        rules = incoming;
        hops = depth;
        remaining = rules.duration;
        return true;
    }

    double Contagion::DecayFraction() const noexcept
    {
        const auto amount = rules.decayPerSec * rules.duration;
        if (!(remaining > 0 && decay > 0 && amount > 0) || !std::isfinite(decay + amount)) return 0;
        return std::min(1.0, decay / amount);
    }

    bool Contagion::Advance(double seconds, double interval) noexcept
    {
        if (!(remaining > 0 && seconds > 0 && interval > 0) || !std::isfinite(seconds + interval)) return false;
        const double active = std::min(seconds, remaining);
        remaining -= active;
        unspent += active;
        pendingDamage += Magnitude() * active;
        decay += rules.decayPerSec * active;
        if (unspent < interval && remaining > 0) return false;
        unspent = 0;
        return true;
    }

    double FieldSpell::StormInterval(bool fire, double varianceRoll) const noexcept
    {
        return std::max(0.01, (period + std::clamp(varianceRoll, -1.0, 1.0) * variance) /
            (fire ? std::max(0.01, 1.0 + fireFrequencyPct / 100.0) : 1.0));
    }

    void WitherStacks::Advance(double elapsed) noexcept
    {
        if (elapsed > 0) for (auto& t : time) t = std::max(0.0, t - elapsed);
    }

    void WitherStacks::Apply(double duration) noexcept
    {
        if (std::isfinite(duration) && duration > 0) {
            auto oldest = std::ranges::min_element(time);
            *oldest = std::max(*oldest, duration);
        }
    }

    unsigned WitherStacks::Count() const noexcept
    {
        return static_cast<unsigned>(std::ranges::count_if(time, [](double t) { return t > 0; }));
    }

    double WitherStacks::TakenPct(double magnitudeIncPct, double existingPct) const noexcept
    {
        const double per = std::floor(5.0 * std::max(0.0, 1 + magnitudeIncPct / 100.0));
        return std::max(existingPct, std::min(10.0 * per, existingPct + Count() * per));
    }

    double FieldClock::Advance(double dt, double duration) noexcept
    {
        if (!(dt > 0) || !std::isfinite(dt) || elapsed >= duration) return 0;
        const auto before = elapsed;
        elapsed = std::min(duration, elapsed + dt);
        return elapsed - before;
    }

    bool FieldClock::Due(double interval, double duration) noexcept
    {
        if (!(interval > 0) || next >= duration || elapsed + 1e-9 < next) return false;
        next += interval;
        ++fired;
        return true;
    }

    void TempestCost::Add(double paidMana, double drainPct) noexcept
    {
        if (paidMana > 0 && drainPct > 0 && std::isfinite(paidMana * drainPct))
            additionalPerSecond += paidMana * drainPct / 100.0;
    }

    TempestCost::Payment TempestCost::Settle(const StatSnapshot& stats, const ComputedSkillStats& slot,
        double baseMagicka, double maxHealth, double availableMana, double availableLife, double seconds) const noexcept
    {
        if (!(seconds >= 0) || !std::isfinite(seconds)) return {};
        const Payment stopped{ .expiredFor = seconds };
        const double mana = slot.manaPercentPerMinute;
        const double life = slot.lifePercentPerMinute;
        if (stats.gemGeneration != 1 || FieldKindOf(slot.gemId) != FieldKind::Tempest ||
            !(mana >= 0 && life >= 0 && additionalPerSecond >= 0) ||
            !std::isfinite(mana + life + additionalPerSecond + availableMana + availableLife) ||
            ((mana > 0 || additionalPerSecond > 0 || life == 0) &&
                (stats.bloodMagic || !(stats.poeMaxMana > 0 && baseMagicka > 0 && availableMana > 0))) ||
            (life > 0 && !(stats.poeMaxLife > 0 && maxHealth > 0 && availableLife > 1))) return stopped;

        // 비율은 각각 자기 최대치에 적용한다. 추가 소모량은 이미 환산한 실제 지불 매지카다.
        const auto rate = ConvertSkillResourceCost(
            { stats.poeMaxMana * mana / 6000.0, stats.poeMaxLife * life / 6000.0 }, stats, baseMagicka, maxHealth);
        const double perMana = rate.magicka + additionalPerSecond;
        const double perLife = rate.health;
        if ((mana > 0 && !(rate.magicka > 0)) || (life > 0 && !(perLife > 0)) ||
            !std::isfinite(perMana + perLife)) return stopped;
        // 양쪽 비용을 같은 시간만큼만 낸다. 프레임 중간에 끝나면 남은 시간만큼 잔효와 재사용 대기도 경과한다.
        const double lifeBudget = std::max(0.0, availableLife - 1.0);
        double paid = seconds;
        if (perMana > 0) paid = std::min(paid, availableMana / perMana);
        if (perLife > 0) paid = std::min(paid, lifeBudget / perLife);
        const bool active = (perMana == 0 || availableMana > perMana * seconds) &&
            (perLife == 0 || lifeBudget > perLife * seconds);
        return { std::min(std::max(0.0, availableMana), perMana * paid), std::min(lifeBudget, perLife * paid),
            seconds - paid, active };
    }

    double NativeFieldCast::PaidMana(bool bound, bool manual, bool fireAndForget,
        double base, double dual, double support) noexcept
    {
        if (!bound || !manual || !fireAndForget || !(base > 0 && dual > 0 && support > 0) ||
            !std::isfinite(support)) return 0;
        const auto paid = base * dual * NativeHandCostMultiplier(support, fireAndForget);
        return std::isfinite(paid) ? paid : 0;
    }

    bool NativeFieldCast::Take(std::uint64_t current, std::uint64_t scene, std::uint64_t instance) noexcept
    {
        if (consumed || !(mana > 0) || !instance || bonus.binding != instance || bonus.generation != current ||
            bonus.epoch != scene) return false;
        const bool pending = orb || tempest || bonus.lightningPct > 0;
        if (!pending) return false;
        consumed = true;
        return true;
    }

    void AddTempestLightning(DamagePacket& hit, double lightningGainPct) noexcept
    {
        if (!(lightningGainPct > 0) || !std::isfinite(lightningGainPct)) return;
        DamageRange extra{};
        for (const auto& part : hit.byType) {
            extra.min += part.min * lightningGainPct / 100.0;
            extra.max += part.max * lightningGainPct / 100.0;
        }
        auto& lightning = hit.byType[static_cast<std::size_t>(DamageType::Lightning)];
        lightning.min += extra.min;
        lightning.max += extra.max;
    }

    void EmpowerWithTempest(TriggeredSpellCast& cast, double lightningGainPct, unsigned splits) noexcept
    {
        if (!(cast.skyrimMagickaCost > 0) || !cast.gen1.active) return;
        cast.gen1.tempestSplits = static_cast<std::uint8_t>(std::min(8u, splits));
        if (!(lightningGainPct > 0)) return;
        const auto gain = [lightningGainPct](DamagePacket& hit) { AddTempestLightning(hit, lightningGainPct); };
        gain(cast.poeBaseHitDamage);
        gain(cast.targetAilmentHitDamage.basis);
        const auto apply = [&](Gen1CastSource& src) {
            gain(src.hitDamage);
            gain(src.repeatHitDamage);
            gain(src.targetAilmentHitDamage.basis);
        };
        for (auto& src : cast.gen1.sources) apply(src);
        if (cast.gen1.infusion) for (auto& src : cast.gen1.infusion->sources) apply(src);
    }
}
