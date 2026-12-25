#pragma once

#include "core/BowShotState.h"

namespace SkyrimPoE::Runtime::BowGemRuntime
{
    // 주 갱신에서만 호출한다. directTarget이 없으면 지형 충돌이다.
    void ApplyImpact(const Core::BowArrowHit& hit, RE::Actor* directTarget, const RE::NiPoint3& point,
        const RE::NiPoint3& direction, double scaledSkyrimDamage, const Core::DataPack& pack,
        const Core::StatSnapshot& snapshot);
    void ApplyShardHit(const Core::BowShotSnapshot& shot, RE::Actor* target, double scaledSkyrimDamage, const Core::BowCriticalHit& critical,
        const Core::DataPack& pack, const Core::StatSnapshot& snapshot, double distance);
    void TickStormcallerBolts(RE::PlayerCharacter* player, double deltaSec, const Core::DataPack& pack);
    void ResetStormcallerBolts();

    struct BowGemEffectCount
    {
        unsigned lightningHits = 0;
        unsigned shardsLaunched = 0;
        unsigned shardHits = 0;
        unsigned poisonApplications = 0;
        unsigned shardDirections = 0;
        double shardSpreadDeg = 0.0;
        unsigned stormcallerBolts = 0;
        unsigned stormcallerHits = 0;
        unsigned stormcallerShocksSpread = 0;
        unsigned rainArrows = 0;  // 떨어진 화살비·우박
        unsigned rainArrowsDrawn = 0;
    };
    [[nodiscard]] BowGemEffectCount Counts() noexcept;
    bool RecordShardDirection(const std::shared_ptr<Core::BowShardGroup>& group, const RE::NiPoint3& displacement) noexcept;
}
