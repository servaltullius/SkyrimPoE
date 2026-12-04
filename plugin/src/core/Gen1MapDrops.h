#pragma once

#include "core/Types.h"

#include <cstdint>
#include <random>

namespace SkyrimPoE::Core
{
    struct Gen1MapDropContext
    {
        bool inMap = false;
        bool isArena = false;
        std::uint8_t tier = 0;
        std::uint32_t effectiveMonsterLevel = 0;
        bool isBoss = false;  // 지도에서는 회차에 등록된 보스
        bool isDragon = false;
        MonsterRarity rarity = MonsterRarity::Normal;
        bool rewardEligible = false;
        double waystoneDropMultiplier = 1.0;
    };

    // 티어 0은 드롭 없음. 한 번의 추첨에서 어느 쪽이 나와도 최대 한 장이다.
    struct WaystoneRoll
    {
        double chance = 0.0;
        std::uint8_t successTier = 0;
        std::uint8_t fallbackTier = 0;
    };

    [[nodiscard]] WaystoneRoll Gen1WaystoneRoll(const Gen1MapDropContext& context) noexcept;
    [[nodiscard]] std::uint8_t RollGen1Waystone(const Gen1MapDropContext& context, std::mt19937_64& rng);
    struct Gen1MapRewards
    {
        std::uint8_t waystoneTier = 0;
        bool tribute = false;
    };

    // 일반 드롭을 할 수 없으면 가방에 지급할 보스 확정 웨이스톤과 첫 확정 공물만 남는다.
    [[nodiscard]] Gen1MapRewards RollGen1MapRewards(const Gen1MapDropContext& context,
        double tributeChance, bool ordinaryDropsAvailable, std::mt19937_64& rng);
    [[nodiscard]] double Gen1TributeChance(const Gen1MapDropContext& context,
        bool firstT11TributeGiven, std::uint32_t milestonesMask) noexcept;
}
