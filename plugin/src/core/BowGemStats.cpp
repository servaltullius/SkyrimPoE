#include "core/BowGemStats.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SkyrimPoE::Core
{
    std::optional<BowGemStats> ResolveBowGemStats(const DataPack& pack, const std::string& gemId, std::uint8_t level,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        if (pack.Generation() != 1 || level == 0 || level > kMaxGemLevel) return std::nullopt;
        const auto* def = pack.FindGem(gemId, 1, quality);
        if (!def) return std::nullopt;
        level = def->CalculationLevel(level, bonuses);
        const auto* row = def->GetCalculationRow(level);
        const auto* primary = def->FindStatSet(1);
        const auto* secondary = def->FindStatSet(2);
        if (gemId == "gem.HailstormRounds") {
            const auto* attack = def->FindAdditionalEffect("HailstormRoundsPlayer");
            if (!attack || !attack->levels.contains(level)) return std::nullopt;
            row = &attack->levels.at(level);
            secondary = attack->FindStatSet(2);
        }
        const SkillStatSetDefinition* shatter = nullptr;
        if (gemId == "gem.FragmentationRounds") {
            const auto* attack = def->FindAdditionalEffect("FragmentationRoundsPlayer");
            if (!attack || !attack->levels.contains(level)) return std::nullopt;
            row = &attack->levels.at(level);
            secondary = attack->FindStatSet(2);
            shatter = attack->FindStatSet(3);
        }
        if (!row || !primary || (!secondary && gemId != "gem.RainOfArrows")) return std::nullopt;

        BowGemStats stats{};
        stats.attackDamageMult = row->baseMultiplier;
        stats.attackSpeedMult = 1.0 + row->attackSpeedMultiplier / 100.0;
        stats.manaCost = row->manaCost;
        const auto first = [&](const std::string& key) { return primary->GetEffectiveStat(level, key); };
        const auto second = [&](const std::string& key) { return secondary->GetEffectiveStat(level, key); };
        if (gemId == "gem.Snipe") {
            const auto* icy = def->FindStatSet(3);
            const auto* normalRow = secondary->GetLevel(level);
            const auto* icyRow = icy ? icy->GetLevel(level) : nullptr;
            if (!normalRow || !icyRow || !(normalRow->baseMultiplier.value_or(0) > 0.0) ||
                !(icyRow->baseMultiplier.value_or(0) > 0.0) || !row->manaCostPerMinute ||
                !(stats.attackDamageMult > 0) || !(stats.attackSpeedMult > 0) ||
                first("base_minimum_channel_time_ms") != 300 || first("perfect_strike_timing_window_base_ms") != 300 ||
                icy->GetEffectiveStat(level, "active_skill_base_physical_damage_%_to_convert_to_cold") != 100) return {};
            const auto radius = second("active_skill_base_area_of_effect_radius");
            const auto frozenRadius = icy->GetEffectiveStat(level, "active_skill_base_area_of_effect_radius");
            if (!(radius > 0) || !(frozenRadius > radius)) return {};
            stats.effect = BowGemEffect::Snipe;
            stats.manaPerMinute = row->manaCostPerMinute;
            stats.manaCost = stats.manaPerMinute / 60.0;
            stats.primaryAilments.neverFreeze = true;  // SnipePlayer implicit. 두 폭발에는 이 제한이 없다.
            stats.radiusSkyrim = radius * kPoe2ToSkyrimDistanceScale;
            stats.snipe = SnipeStats{
                first("base_minimum_channel_time_ms") / 1000.0, first("perfect_strike_timing_window_base_ms") / 1000.0,
                {*normalRow->baseMultiplier, stats.radiusSkyrim, 0.0},
                {*icyRow->baseMultiplier, frozenRadius * kPoe2ToSkyrimDistanceScale, 1.0} };
        } else if (gemId == "gem.HailstormRounds") {
            const auto cap = first("base_number_of_crossbow_bolts");
            if (cap < 32 || cap > 78 + def->QualityStat("base_number_of_crossbow_bolts", quality) || cap != std::floor(cap) || first("active_skill_reload_speed_+%_final") != 150 ||
                second("base_number_of_projectiles") != 1 || second("siege_cascade_fall_time_ms") != 300 ||
                second("active_skill_base_area_of_effect_radius") != 10 || second("active_skill_base_secondary_area_of_effect_radius") != 40 ||
                second("active_skill_base_physical_damage_%_to_convert_to_cold") != 80 || second("rain_hit_delay_ms") != 200 ||
                !(stats.manaCost > 0 && stats.attackDamageMult > 0 && row->attackSpeedMultiplier == -45)) return std::nullopt;
            stats.effect = BowGemEffect::Hailstorm;
            stats.count = static_cast<unsigned>(cap);
            stats.effectElementFraction = 0.8;
            stats.radiusSkyrim = 40 * kPoe2ToSkyrimDistanceScale;
            stats.effectAilments.chillEffectMorePct = second("active_skill_chill_effect_+%_final");
            stats.effectAilments.freezeBuildupMorePct = second("active_skill_hit_damage_freeze_multiplier_+%_final");
            stats.arrowCannotChain = true;
        } else if (gemId == "gem.FragmentationRounds") {
            const auto* burst = shatter ? shatter->GetLevel(level) : nullptr;
            const auto count = std::floor(second("base_number_of_projectiles"));
            const auto pierce = second("projectile_base_number_of_targets_to_pierce");
            if (!burst || !burst->baseMultiplier || !(*burst->baseMultiplier > 0) || !(stats.attackDamageMult > 0) ||
                first("base_number_of_crossbow_bolts") != 1 || count < 1 || count > 64 || pierce < 0 || pierce != std::floor(pierce) ||
                shatter->GetEffectiveStat(level, "active_skill_base_physical_damage_%_to_convert_to_cold") != 100) return std::nullopt;
            stats.effect = BowGemEffect::Fragments;
            stats.count = static_cast<unsigned>(count);
            stats.fragments = FragmentStats{ .pierce = static_cast<unsigned>(pierce),
                .speedVariation = second("active_skill_projectile_speed_+%_variation_final") / 100.0,
                .shatterDamageMult = *burst->baseMultiplier,
                .shatterRadiusSkyrim = shatter->GetEffectiveStat(level, "active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale };
            stats.effectAilments.neverFreeze = second("never_freeze") != 0;
        } else if (gemId == "gem.RainOfArrows") {
            const auto count = first("base_number_of_projectiles");
            if (count < 30 || count > 49 || count != std::floor(count) ||
                first("active_skill_base_area_of_effect_radius") != 36 ||
                first("active_skill_base_secondary_area_of_effect_radius") != 7 ||
                first("rain_of_arrows_projectile_count_multiplier_per_frenzy_charge") != 150 ||
                first("rain_of_arrows_delay_per_arrow") != 80 || first("rain_hit_delay_ms") != 120 ||
                first("rain_of_arrows_target_delay_ms") != 1200 || first("base_number_of_arrow_rains_allowed") != 1)
                return std::nullopt;
            stats.effect = BowGemEffect::ArrowRain;
            stats.count = static_cast<unsigned>(count);
            stats.radiusSkyrim = 36 * kPoe2ToSkyrimDistanceScale;
            stats.arrowSpeedIncPct = first("rain_of_arrows_arrow_speed_+%");
            stats.arrowCannotChain = true;
        } else if (gemId == "gem.LightningArrow") {
            stats.effect = BowGemEffect::LightningBeams;
            stats.primaryElementFraction = first("active_skill_base_physical_damage_%_to_convert_to_lightning") / 100.0;
            stats.effectElementFraction = second("active_skill_base_physical_damage_%_to_convert_to_lightning") / 100.0;
            stats.count = static_cast<unsigned>(first("lightning_arrow_maximum_number_of_extra_targets"));
            stats.beamChains = static_cast<unsigned>(second("number_of_chains"));
            stats.arrowCannotChain = first("base_projectiles_cannot_chain") != 0.0;
            stats.primaryAilments.shockChanceMorePct = first("active_skill_shock_chance_+%_final");
            stats.effectAilments.shockChanceMorePct = second("active_skill_shock_chance_+%_final");
            stats.radiusSkyrim = first("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
        } else if (gemId == "gem.IceShot") {
            stats.effect = BowGemEffect::IceShards;
            stats.primaryElementFraction = first("active_skill_base_physical_damage_%_to_convert_to_cold") / 100.0;
            stats.effectElementFraction = second("active_skill_base_physical_damage_%_to_convert_to_cold") / 100.0;
            stats.primaryAilments.chillEffectMorePct = first("active_skill_chill_effect_+%_final");
            stats.primaryAilments.freezeBuildupMorePct = first("active_skill_hit_damage_freeze_multiplier_+%_final");
            stats.effectAilments.chillEffectMorePct = second("active_skill_chill_effect_+%_final");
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
            stats.primaryAilments.poisonEffectMorePct = first("active_skill_poison_effect_+%_final");
            stats.effectAilments.poisonEffectMorePct = second("active_skill_poison_effect_+%_final");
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
            stats.primaryAilments.shockDurationIncPct = first("shock_duration_+%");
            stats.effectAilments.shockDurationIncPct = second("shock_duration_+%");
            stats.effectAilments.shockChanceMorePct = second("active_skill_shock_chance_+%_final");
            stats.effectAilments.shockDamageMorePct = second("active_skill_shock_as_though_damage_+%_final");
            stats.stormcallerBolt = bolt;
        } else {
            return std::nullopt;
        }
        return stats;
    }

    double SnipeChannelSpeedRatio(const NativeAttackAugmentStats& supports, const StatSnapshot& stats) noexcept
    {
        const auto& local = supports.supportDamage;
        const double increased = stats.NativeHits(false).attackSpeedIncPct + local.linkedSpeedIncPct + local.attackSpeedIncPct;
        return std::max(0.1, 1.0 + (increased + stats.passiveAilments.channellingSpeedIncPct) / 100.0) /
            std::max(0.1, 1.0 + increased / 100.0);
    }

    SkillResourceCost BowSkillResourceCost(const BowGemStats& gem, const NativeAttackAugmentStats& supports,
        const StatSnapshot& stats, double baseMaxMagicka, double maxHealth, double channelSeconds) noexcept
    {
        const double supportMult = PobFloorSupportManaMultiplier(supports.costMult);
        if (gem.snipe) {
            // ManaPerMinute: 분당 단위에서 반올림한 뒤, 실제로 당긴 시간만 한 번 계산한다.
            auto rate = ComputePoe2SkillCosts(gem.manaPerMinute * supportMult, stats.flatManaCostDelta * 60.0,
                stats.passiveAilments, true, false, stats.bloodMagic, stats.phylacteryWithoutEnergyShield, false, true);
            // attack_speed_modifiers_apply_to_over_time_cost. 젬 자체의 기본 속도(-55%)는 제외한다.
            const auto speed = supports.attackSpeedMult * stats.NativeHits(false).AttackSpeedFactor(false) *
                SnipeChannelSpeedRatio(supports, stats);
            const auto time = std::max(gem.snipe->minimumSec, channelSeconds) * speed / 60.0;
            return ConvertSkillResourceCost({rate.mana * time, rate.life * time}, stats, baseMaxMagicka, maxHealth);
        }
        const auto poe = ComputePoe2SkillCosts(gem.manaCost * supportMult, stats.flatManaCostDelta,
            stats.passiveAilments, true, false, stats.bloodMagic, stats.phylacteryWithoutEnergyShield);
        return ConvertSkillResourceCost(poe, stats, baseMaxMagicka, maxHealth);
    }

    namespace
    {
        DamagePacket BowDamage(const BowGemStats& stats, double damage, double fraction, bool allowElement,
            const WeaponHitScale& weapon) noexcept
        {
            auto packet = weapon.Split(damage);
            const auto set = [&](DamageType type, double value) { packet.byType[static_cast<std::size_t>(type)] = { value, value }; };
            const double whole = packet.byType[static_cast<std::size_t>(DamageType::Physical)].Average();
            const double elemental = whole * std::clamp(fraction, 0.0, 1.0);
            set(DamageType::Physical, whole - elemental);
            if (!allowElement) {
                for (const auto type : { DamageType::Fire, DamageType::Cold, DamageType::Lightning }) set(type, 0.0);
            } else if (elemental > 0.0) {
                const auto element = stats.IsHail() || stats.effect == BowGemEffect::IceShards ||
                    stats.effect == BowGemEffect::Snipe || stats.effect == BowGemEffect::FreezeShatter ? DamageType::Cold : DamageType::Lightning;
                set(element, packet.byType[static_cast<std::size_t>(element)].Average() + elemental);
            }
            return packet;
        }
    }

    DamagePacket BowPrimaryAilmentPacket(const BowGemStats& stats, double damage, const NativeAttackAugmentStats& supports,
        const WeaponHitScale& weapon) noexcept
    {
        return BowDamage(stats, damage, supports.dealNoElemental ? 0.0 : stats.primaryElementFraction, true, weapon);
    }

    DamagePacket BowPrimaryHitPacket(DamagePacket hit, const DamagePacket& base, const DamagePacket& weapon) noexcept
    {
        auto& physical = hit.byType[static_cast<std::size_t>(DamageType::Physical)];
        for (std::size_t i = 1; i < hit.byType.size(); ++i) {
            const double total = base.byType[i].Average();
            const double converted = total - weapon.byType[i].Average();
            if (!(converted > 0.0)) continue;
            auto& part = hit.byType[i];
            const DamageRange moved{ part.min * converted / total, part.max * converted / total };
            physical.min += moved.min;
            physical.max += moved.max;
            part.min -= moved.min;
            part.max -= moved.max;
        }
        return hit;
    }

    DamagePacket BowSecondaryHitPacket(const BowGemStats& stats, double damage, const NativeAttackAugmentStats& supports,
        const WeaponHitScale& weapon) noexcept
    {
        return BowDamage(stats, damage, stats.effectElementFraction, !supports.dealNoElemental, weapon);
    }

    double IceShardYaw(const BowGemStats& stats, unsigned index, unsigned count) noexcept
    {
        return count > 1 ? stats.shardSpreadRadians * (static_cast<double>(index) / (count - 1) - 0.5) : 0.0;
    }
}
