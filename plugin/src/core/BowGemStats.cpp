#include "core/BowGemStats.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SkyrimPoE::Core
{
    std::optional<BowGemStats> ResolveBowGemStats(const DataPack& pack, const std::string& gemId, std::uint8_t level,
        const std::array<int, 3>& bonuses)
    {
        if (pack.Generation() != 1 || level == 0 || level > kMaxGemLevel) return std::nullopt;
        const auto* def = pack.FindGem(gemId, 1);
        if (!def) return std::nullopt;
        level = def->CalculationLevel(level, bonuses);
        const auto* row = def->GetCalculationRow(level);
        const auto* primary = def->FindStatSet(1);
        const auto* secondary = def->FindStatSet(2);
        if (!row || !primary || !secondary) return std::nullopt;

        BowGemStats stats{};
        stats.attackDamageMult = row->baseMultiplier;
        stats.attackSpeedMult = 1.0 + row->attackSpeedMultiplier / 100.0;
        stats.manaCost = row->manaCost;
        const auto first = [&](const std::string& key) { return primary->GetEffectiveStat(level, key); };
        const auto second = [&](const std::string& key) { return secondary->GetEffectiveStat(level, key); };
        if (gemId == "gem.LightningArrow") {
            stats.effect = BowGemEffect::LightningBeams;
            stats.primaryElementFraction = first("active_skill_base_physical_damage_%_to_convert_to_lightning") / 100.0;
            stats.effectElementFraction = second("active_skill_base_physical_damage_%_to_convert_to_lightning") / 100.0;
            stats.count = static_cast<unsigned>(first("lightning_arrow_maximum_number_of_extra_targets"));
            stats.beamChains = static_cast<unsigned>(second("number_of_chains"));
            stats.arrowCannotChain = first("base_projectiles_cannot_chain") != 0.0;
            stats.radiusSkyrim = first("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
        } else if (gemId == "gem.IceShot") {
            stats.effect = BowGemEffect::IceShards;
            stats.primaryElementFraction = first("active_skill_base_physical_damage_%_to_convert_to_cold") / 100.0;
            stats.effectElementFraction = second("active_skill_base_physical_damage_%_to_convert_to_cold") / 100.0;
            stats.primaryAilments.chillEffectMorePct = first("active_skill_chill_effect_+%_final");
            stats.primaryAilments.freezeBuildupMorePct = first("active_skill_hit_damage_freeze_multiplier_+%_final");
            stats.radiusSkyrim = second("projectile_spread_radius") * kPoe2ToSkyrimDistanceScale;
            stats.count = static_cast<unsigned>(second("base_number_of_projectiles"));
            // PoB의 원뿔 설명과 원시 300에 따른 해석: 0.1도 단위의 전체 펼침각 30도(게임 대조 대상).
            constexpr double kDegreesPerSpreadUnit = 0.1;
            stats.shardSpreadRadians = second("total_projectile_spread_angle_override") * kDegreesPerSpreadUnit * std::numbers::pi / 180.0;
            stats.shardSpeedVariation = second("active_skill_projectile_speed_+%_variation_final") / 100.0;
        } else if (gemId == "gem.PoisonBurstArrow") {
            stats.effect = BowGemEffect::PoisonBurst;
            stats.radiusSkyrim = second("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
            stats.poisonDurationSec = second("base_skill_effect_duration") / 1000.0;
        } else if (gemId == "gem.StormcallerArrow") {
            const auto* boltLevel = secondary->GetLevel(level);
            if (!boltLevel || !boltLevel->baseMultiplier || row->baseMultiplier <= 0.0) return std::nullopt;
            stats.effect = BowGemEffect::StormcallerBolt;
            stats.primaryElementFraction = first("active_skill_base_physical_damage_%_to_convert_to_lightning") / 100.0;
            stats.effectElementFraction = second("active_skill_base_physical_damage_%_to_convert_to_lightning") / 100.0;
            stats.radiusSkyrim = second("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
            StormcallerBoltStats bolt;
            bolt.delaySec = first("base_skill_effect_duration") / 1000.0;
            bolt.attackDamageMult = *boltLevel->baseMultiplier;
            bolt.shockRadiusSkyrim = second("active_skill_base_secondary_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
            bolt.ailments.shockChanceMorePct = second("active_skill_shock_chance_+%_final");
            bolt.ailments.shockDamageMorePct = second("active_skill_shock_as_though_damage_+%_final");
            stats.stormcallerBolt = bolt;
        } else {
            return std::nullopt;
        }
        return stats;
    }

    SkillResourceCost BowSkillResourceCost(const BowGemStats& gem, const NativeAttackAugmentStats& supports,
        const StatSnapshot& stats, double baseMaxMagicka, double maxHealth) noexcept
    {
        const double supportMult = PobFloorSupportManaMultiplier(supports.costMult);
        const auto poe = ComputePoe2SkillCosts(gem.manaCost * supportMult, stats.flatManaCostDelta,
            stats.passiveAilments, true, false, stats.bloodMagic, stats.phylacteryWithoutEnergyShield);
        return ConvertSkillResourceCost(poe, stats, baseMaxMagicka, maxHealth);
    }

    namespace
    {
        DamagePacket BowDamage(const BowGemStats& stats, double damage, double fraction, bool allowElement) noexcept
        {
            DamagePacket packet;
            if (!std::isfinite(damage) || !(damage > 0.0)) return packet;
            const double elemental = damage * std::clamp(fraction, 0.0, 1.0);
            const double physical = damage - elemental;
            packet.byType[static_cast<std::size_t>(DamageType::Physical)] = { physical, physical };
            if (allowElement && elemental > 0.0) {
                const auto element = stats.effect == BowGemEffect::IceShards ? DamageType::Cold : DamageType::Lightning;
                packet.byType[static_cast<std::size_t>(element)] = { elemental, elemental };
            }
            return packet;
        }
    }

    DamagePacket BowPrimaryAilmentPacket(const BowGemStats& stats, double damage, const NativeAttackAugmentStats& supports) noexcept
    {
        return BowDamage(stats, damage, supports.dealNoElemental ? 0.0 : stats.primaryElementFraction, true);
    }

    DamagePacket BowSecondaryHitPacket(const BowGemStats& stats, double damage, const NativeAttackAugmentStats& supports) noexcept
    {
        return BowDamage(stats, damage, stats.effectElementFraction, !supports.dealNoElemental);
    }

    double IceShardYaw(const BowGemStats& stats, unsigned index, unsigned count) noexcept
    {
        return count > 1 ? stats.shardSpreadRadians * (static_cast<double>(index) / (count - 1) - 0.5) : 0.0;
    }
}
