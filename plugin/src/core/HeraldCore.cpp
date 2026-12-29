#include "core/HeraldCore.h"

#include "core/DataPack.h"
#include "core/StatEngine.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    double HeraldIncreasePct(DamageType element, const StatSnapshot& stats, const SupportDamage& support, bool connected) noexcept
    {
        const auto& p = stats.passiveAilments;
        // 전령별 원소 증가는 연결한 공격의 합에 이미 들어 있다.
        const double own = connected
            ? stats.nativeHits.IncreasedPct({ .attack = true, .area = true })[static_cast<std::size_t>(element)]
            : element == DamageType::Cold ? p.heraldIceColdDamageIncPct
            : element == DamageType::Fire ? p.heraldAshFireDamageIncPct : p.heraldThunderLightningDamageIncPct;
        return p.heraldDamageIncPct + support.linkedDamageIncPct + own;
    }

    double HeraldCritChancePct(const StatSnapshot& stats, const ComputedSkillStats* slot) noexcept
    {
        const auto& p = stats.passiveAilments;
        if (stats.resoluteTechnique || !(p.heraldBaseCritPct > 0.0)) return 0.0;
        const double increased = p.incGlobalCritChancePct + (slot ? slot->supportDamage.linkedCritIncPct : 0.0);
        return p.heraldBaseCritPct * (1.0 + increased / 100.0) * (slot ? slot->critChanceMoreMult : 1.0);
    }

    DamagePacket HeraldAttackDamage(DamageType element, double base, double elementalFactor,
        double critFactor, const StatSnapshot& stats, const SupportDamage& support, bool connected, bool opening) noexcept
    {
        DamagePacket packet;
        if (stats.passiveAilments.dealOnlyFire && element != DamageType::Fire) return packet;
        const double elemental = base * elementalFactor * support.elementalMult;
        packet.byType[static_cast<std::size_t>(element)] = { elemental, elemental };
        const auto& p = stats.passiveAilments;
        if (support.gainAsPhysicalPct > 0.0 && !p.dealOnlyFire) {
            const double attack = connected ? stats.nativeHits.IncreasedPct({ .attack = true, .area = true })[
                static_cast<std::size_t>(DamageType::Physical)] : 0.0;
            const auto increase = p.heraldDamageIncPct + support.linkedDamageIncPct + attack + (connected && opening ? p.OpeningBlowIncrease() : 0.0);
            const double physical = base * (support.gainAsPhysicalPct / 100.0) * critFactor * std::max(0.0, 1.0 + increase / 100.0);
            packet.byType[static_cast<std::size_t>(DamageType::Physical)] = { physical, physical };
        }
        return packet;
    }

    namespace
    {
        constexpr std::uint32_t kHeraldGeneration = 1;
        constexpr std::uint32_t kActivationStatSet = 1;
        constexpr std::uint32_t kProcStatSet = 2;

        const SkillEffectDefinition* FindActiveHerald(
            const DataPack& pack, const char* gemId, std::optional<int> level, std::uint8_t quality)
        {
            if (!level || *level < 1 || *level > static_cast<int>(kMaxGemLevel)) {
                return nullptr;
            }
            return pack.FindGem(gemId, kHeraldGeneration, quality);
        }

        double DeadlyHeraldMultiplier(bool supported, const DataPack& pack)
        {
            if (supported) {
                const auto* def = pack.FindGem("sup.DeadlyHerald", kHeraldGeneration);
                if (const auto* level = def ? def->GetLevel(1) : nullptr) {
                    return 1.0 + level->GetStat("support_deadly_heralds_damage_+%_final") / 100.0;
                }
            }
            return 1.0;
        }

        std::optional<HeraldHit> ReadHeraldHit(const SkillStatSetDefinition& proc, std::uint8_t level,
            const char* conversionStat, double damageMultiplier)
        {
            const auto* row = proc.GetLevel(level);
            if (!row || !row->baseMultiplier) {
                return std::nullopt;
            }
            return HeraldHit{ *row->baseMultiplier,
                proc.GetEffectiveStat(level, "active_skill_base_area_of_effect_radius"),
                proc.GetEffectiveStat(level, conversionStat), damageMultiplier };
        }
    }

    double HeraldRadius(const StatSnapshot* stats, double radius, HeraldEffect effect) noexcept
    {
        if (!stats) return radius;
        double inc = stats->passiveAilments.heraldAreaIncPct;
        // Plague is a spread distance, not an Area skill.
        if (effect == HeraldEffect::Ash) inc += stats->globalAreaIncPct;
        return inc == 0.0 ? radius : PassiveRadius(radius, inc, 1.0);
    }

    std::uint64_t HeraldSource(const GemInstance& gem) noexcept
    {
        const auto mix = [](std::uint64_t seed, std::uint64_t value) {
            return (seed ^ value) * 0x100000001B3ull;
        };
        auto source = mix(0xCBF29CE484222325ull, gem.instanceId);
        for (const auto& support : gem.socketedGems) source = mix(source, support.instanceId);
        return source ? source : 1;
    }

    HeraldKillResult EvaluateHeraldKill(const KillEvent& event, const ActiveHeralds& active, const DataPack& pack)
    {
        HeraldKillResult out;
        if (event.victimPoisoned && (event.source != KillSource::Other || event.playerFinalBlow)) {
            if (const auto* plague = FindActiveHerald(pack, "gem.HeraldOfPlague", active.plagueLevel, active.plagueQuality)) {
                const auto level = plague->CalculationLevel(
                    static_cast<std::uint8_t>(*active.plagueLevel), active.requiredAttributeSkillLevels);
                if (const auto* activation = plague->FindStatSet(kActivationStatSet)) {
                    const double radius = activation->GetEffectiveStat(level, "herald_of_agony_poison_spread_on_kill_radius_base_magnitude_to_grant");
                    const double hinderChance = activation->GetEffectiveStat(level, "hinder_chance_%_on_spreading_poioson");
                    const double enemies = activation->GetEffectiveStat(level,
                        "skill_spreads_each_poison_X_times_across_available_targets_when_spreading_poisons");
                    if (radius > 0.0 && enemies >= 0.0 && enemies <= 100.0)
                        out.plague = HeraldPoisonSpread{ radius, hinderChance, static_cast<unsigned>(enemies) };
                }
            }
        }
        const bool weaponHit = event.source == KillSource::WeaponHit;
        if (!weaponHit && event.source != KillSource::SecondaryAttack) return out;

        if (weaponHit && event.victimFrozen) {
            if (const auto* ice = FindActiveHerald(pack, "gem.HeraldOfIce", active.iceLevel, active.iceQuality)) {
                if (const auto* proc = ice->FindStatSet(kProcStatSet)) {
                    out.ice = ReadHeraldHit(*proc, ice->CalculationLevel(
                    static_cast<std::uint8_t>(*active.iceLevel), active.requiredAttributeSkillLevels),
                        "active_skill_base_physical_damage_%_to_convert_to_cold", DeadlyHeraldMultiplier(active.iceDeadly, pack));
                }
            }
        }

        if (const auto* ash = FindActiveHerald(pack, "gem.HeraldOfAsh", active.ashLevel, active.ashQuality)) {
            const auto level = ash->CalculationLevel(
                    static_cast<std::uint8_t>(*active.ashLevel), active.requiredAttributeSkillLevels);
            const auto* activation = ash->FindStatSet(kActivationStatSet);
            const auto* proc = ash->FindStatSet(kProcStatSet);
            if (activation && activation->GetLevel(level) && proc && proc->GetLevel(level) &&
                std::isfinite(event.victimMaxLife) && event.victimMaxLife > 0.0) {
                const auto threshold = activation->GetEffectiveStat(level, "herald_of_ash_overkill_threshold_%");
                const double overkill = std::max(event.killingBlowDamage - event.lifeBeforeBlow, 0.0);
                if (threshold > 0.0 && std::isfinite(overkill) && overkill >= event.victimMaxLife * (threshold / 100.0)) {
                    const double fire = proc->GetEffectiveStat(level,
                        "herald_of_ash_%_overkill_damage_as_fire_attack_damage");
                    if (fire > 0 && proc->GetEffectiveStat(level, "always_ignite") > 0) {
                        out.ashAttack = HeraldKillResult::AshAttack{
                            overkill * (fire / 100.0) * DeadlyHeraldMultiplier(active.ashDeadly, pack),
                            proc->GetEffectiveStat(level, "active_skill_base_area_of_effect_radius") };
                    } else if (weaponHit) {
                        const auto perMinute = proc->GetEffectiveStat(level, "herald_of_ash_burning_%_overkill_damage_per_minute");
                        // PoB herald_of_ash.lua:82,99 converts percent per minute to percent per second.
                        out.ash = HeraldIgnite{ overkill, overkill * (perMinute / 6000.0),
                            proc->GetEffectiveStat(level, "base_skill_effect_duration") / 1000.0,
                            proc->GetEffectiveStat(level, "active_skill_base_area_of_effect_radius"),
                            DeadlyHeraldMultiplier(active.ashDeadly, pack) };
                    }
                }
            }
        }

        if (weaponHit && event.victimShocked) {
            if (const auto* thunder = FindActiveHerald(pack, "gem.HeraldOfThunder", active.thunderLevel, active.thunderQuality)) {
                const auto level = thunder->CalculationLevel(
                    static_cast<std::uint8_t>(*active.thunderLevel), active.requiredAttributeSkillLevels);
                const auto* activation = thunder->FindStatSet(kActivationStatSet);
                const auto* proc = thunder->FindStatSet(kProcStatSet);
                if (activation && proc) {
                    const auto hit = ReadHeraldHit(*proc, level, "active_skill_base_physical_damage_%_to_convert_to_lightning",
                        DeadlyHeraldMultiplier(active.thunderDeadly, pack));
                    const auto maxHits = static_cast<int>(activation->GetEffectiveStat(level, "herald_of_thunder_storm_max_hits"));
                    if (hit && maxHits > 0) {
                        out.thunder = ThunderSetup{ maxHits, *hit };
                    }
                }
            }
        }
        return out;
    }

    void ThunderState::OnKill(const HeraldKillResult& result, std::uint64_t source) noexcept
    {
        if (result.thunder) {
            pending_ = *result.thunder;
            source_ = source;
        }
    }

    void ThunderState::KeepOnly(std::uint64_t source) noexcept
    {
        if (source_ != source) Reset();
    }

    std::optional<HeraldHit> ThunderState::OnWeaponHit(KillSource source) noexcept
    {
        if (source != KillSource::WeaponHit || pending_.maxHits <= 0) {
            return std::nullopt;
        }
        --pending_.maxHits;
        return pending_.hit;
    }

    void ThunderState::Reset() noexcept
    {
        pending_ = {};
        source_ = 0;
    }
}
