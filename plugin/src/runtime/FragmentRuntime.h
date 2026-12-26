#pragma once

#include "core/FragmentShot.h"

namespace SkyrimPoE::Runtime::FragmentRuntime
{
    // 모두 주 갱신에서 부른다. Reset만 어느 스레드에서나 부를 수 있다.
    // 볼트가 나간 뒤 한 번. 엔진이 쏜 볼트를 뺀 나머지 파편을 띄운다.
    void Launch(std::uint64_t shotId, const std::shared_ptr<const Core::BowShotSnapshot>& shot, const Core::BowArrowFlight& bolt);
    // 파편 하나가 적에게 닿았다. 같은 적에게 함께 닿은 파편을 모아 한 번에 때린다. aimed는 엔진 볼트처럼 곧장 겨눈 상대다.
    void Land(const Core::BowArrowHit& hit, RE::FormID target, bool aimed);
    void Tick(RE::PlayerCharacter* player, double deltaSec, const Core::DataPack& pack);
    void Reset();

    // 게임 시험에서 읽는 누계
    struct Counts
    {
        unsigned launched = 0;  // 엔진 볼트를 뺀 파편
        unsigned landed = 0;    // 닿은 파편
        unsigned hits = 0;      // 합친 뒤의 적중
        unsigned largest = 0;   // 한 번에 합쳐진 가장 많은 파편
        unsigned shatters = 0;
        unsigned shatterHits = 0;
    };
    [[nodiscard]] Counts GetCounts();
}
