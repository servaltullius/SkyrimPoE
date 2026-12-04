#include "core/Gen1MapDrops.h"

#include "core/MapSystem.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    namespace
    {
        constexpr std::uint8_t kTributeMinTier = 11;
        constexpr double kRepeatTributeChance = 0.50;
        constexpr std::uint32_t kOpenWorldMinLevel = 58;
        constexpr double kOpenWorldBossChance = 0.35;
        constexpr double kOpenWorldRareChance = 0.12;
        constexpr double kFirstRareChance = 0.08;
        constexpr double kLastRareChance = 0.04;
        constexpr double kRareChanceCap = 0.25;
        constexpr double kFirstUpgradeChance = 0.60;
        constexpr double kLastUpgradeChance = 0.15;
        constexpr double kUpgradeChanceCap = 0.90;
    }

    WaystoneRoll Gen1WaystoneRoll(const Gen1MapDropContext& context) noexcept
    {
        if (!context.rewardEligible || context.isArena) {
            return {};
        }
        if (!context.inMap) {
            if (context.effectiveMonsterLevel < kOpenWorldMinLevel) {
                return {};
            }
            if (context.isBoss || context.isDragon) {
                return { kOpenWorldBossChance, kMinMapTier, 0 };
            }
            if (context.rarity == MonsterRarity::Rare) {
                return { kOpenWorldRareChance, kMinMapTier, 0 };
            }
            return {};
        }

        const auto tier = context.tier;
        if (tier < kMinMapTier || tier > kMaxMapTier) {
            return {};
        }
        const double multiplier = std::isfinite(context.waystoneDropMultiplier)
            ? std::max(0.0, context.waystoneDropMultiplier) : 1.0;
        if (context.isBoss) {
            if (tier == kMaxMapTier) {
                return { 0.0, tier, tier };
            }
            const double progress = static_cast<double>(tier - kMinMapTier) / (kMaxMapTier - 1 - kMinMapTier);
            const double chance = std::lerp(kFirstUpgradeChance, kLastUpgradeChance, progress);
            return { std::min(kUpgradeChanceCap, chance * multiplier), static_cast<std::uint8_t>(tier + 1), tier };
        }
        if (context.rarity == MonsterRarity::Rare) {
            const double progress = static_cast<double>(tier - kMinMapTier) / (kMaxMapTier - kMinMapTier);
            const double chance = std::lerp(kFirstRareChance, kLastRareChance, progress);
            return { std::min(kRareChanceCap, chance * multiplier), tier, 0 };
        }
        return {};
    }

    std::uint8_t RollGen1Waystone(const Gen1MapDropContext& context, std::mt19937_64& rng)
    {
        const auto roll = Gen1WaystoneRoll(context);
        if (roll.chance == 0.0) {
            return roll.fallbackTier;
        }
        return std::uniform_real_distribution<double>{}(rng) < roll.chance ? roll.successTier : roll.fallbackTier;
    }

    Gen1MapRewards RollGen1MapRewards(const Gen1MapDropContext& context, double tributeChance,
        bool ordinaryDropsAvailable, std::mt19937_64& rng)
    {
        Gen1MapRewards rewards;
        if (!context.rewardEligible || context.isArena) {
            return rewards;
        }
        if (ordinaryDropsAvailable || (context.inMap && context.isBoss)) {
            rewards.waystoneTier = RollGen1Waystone(context, rng);
        }
        rewards.tribute = tributeChance == 1.0 ||
            (ordinaryDropsAvailable && tributeChance > 0.0 && std::uniform_real_distribution<double>{}(rng) < tributeChance);
        return rewards;
    }

    double Gen1TributeChance(const Gen1MapDropContext& context, bool firstT11TributeGiven,
        std::uint32_t milestonesMask) noexcept
    {
        if (!context.rewardEligible || !context.inMap || context.isArena || !context.isBoss ||
            context.tier < kTributeMinTier || context.tier > kMaxMapTier) {
            return 0.0;
        }
        if (!firstT11TributeGiven && (milestonesMask & kArena4MilestoneBit) == 0) {
            return 1.0;
        }
        return kRepeatTributeChance;
    }
}
