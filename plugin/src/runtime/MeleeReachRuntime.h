#pragma once

#include <cstdint>

namespace SkyrimPoE::Core
{
    class StatEngine;
}

// 근접 타격 범위를 늘리는 무기(결정 549). 엔진이 거리로 표적을 고르는 자리에서는 그 거리를 늘린다.
// Precision은 무기 충돌체로 직접 판정하므로, 충돌체 끝에서 늘어난 구간이 쓸고 간 적을 따로 때린다.
namespace SkyrimPoE::Runtime::MeleeReachRuntime
{
    void Install(Core::StatEngine* engine);
    // 주 갱신 스레드에서 게임이 멈추지 않은 동안 부른다.
    [[nodiscard]] bool HasActiveCollision();
    void Tick();
    void Reset();

    // 게임 시험용. 늘어난 구간이 때린 수, 그 뒤 Precision이 같은 휘두르기에서 다시 때리려다 막힌 수, 마지막 충돌체의 길이와 반지름.
    struct Counts
    {
        std::uint64_t extended = 0;
        std::uint64_t blockedRepeats = 0;
        float capsuleLength = 0.0f;
        float capsuleRadius = 0.0f;
        bool precision = false;
    };
    [[nodiscard]] Counts GetCounts();
}
