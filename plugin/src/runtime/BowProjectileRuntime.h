#pragma once

#include "core/BowShotState.h"

namespace SkyrimPoE::Runtime::BowProjectileRuntime
{
    void ApplySpeedMultiplier(RE::Projectile& projectile, float multiplier);
    // B 복귀 시점. 이 발사에 속한 자료만 복사한다.
    [[nodiscard]] Core::BowArrowFlight CaptureFirst(std::uint64_t shotId, const Core::BowShotSnapshot& shot,
        const RE::Projectile::LaunchData& data, RE::Projectile& projectile);
    // 맞은 지점에서 direction으로 나아가 그 액터의 몸을 벗어난 지점.
    [[nodiscard]] RE::NiPoint3 ExitPoint(RE::Actor* actor, const RE::NiPoint3& hit, const RE::NiPoint3& direction);
    // 주 갱신 전용. 파생 화살은 원래 발사의 예산과 소유권을 이어받는다.
    void LaunchVolley(std::uint64_t shotId, const Core::BowShotSnapshot& shot, const Core::BowArrowFlight& primary);
    // 되풀이한 공격. 가운데 화살까지 모두 새로 쏘고, 그사이 플레이어가 움직인 만큼 발사점을 옮긴다.
    unsigned LaunchRepeat(std::uint64_t shotId, const Core::BowShotSnapshot& shot, const Core::BowArrowFlight& primary,
        const RE::NiPoint3& moved);
    [[nodiscard]] bool Relaunch(const Core::BowArrowHit& hit, RE::Actor* hitActor, const RE::NiPoint3& hitPosition,
        const RE::NiPoint3& impactDirection);
    void RetryPastActor(const Core::BowArrowHit& hit, RE::Actor* hitActor, const RE::NiPoint3& hitPosition,
        const RE::NiPoint3& impactDirection);
    void RestoreShooters();   // 주 갱신: 엔진 첫 비행 갱신을 지난 화살만 복원한다.
    void Reset();
}
