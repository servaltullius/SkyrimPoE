#pragma once

#include "core/ElementalInfusions.h"

#include <cstdint>
#include <optional>

namespace SkyrimPoE::Core { struct StatSnapshot; class StatEngine; }

// 원소 주입(PoE2 1.0): 상태 이상이 남긴 잔류물을 걸어가 주우면 얻고, 주문이 시전·폭발마다 하나씩 소모한다.
namespace SkyrimPoE::Runtime::InfusionRuntime
{
    void Initialize(Core::StatEngine* engine);
    void Reset();
    void Update(double seconds);
    // 플레이어의 적중이나 지대가 적을 점화·동결·감전시킨 순간. 원소 착취가 켜져 있으면 확률로 잔류물을 남긴다.
    void OnAilments(RE::Actor* target, const Core::StatSnapshot& stats, bool ignited, bool frozen, bool shocked,
        std::uint64_t generation);
    // 스킬이 확정으로 남기는 잔류물(돌발). 원소 착취의 확률과 상관없이 count개를 만든다.
    void LeaveRemnants(Core::InfusionKind created, std::uint8_t count, const RE::NiPoint3& position,
        std::uint64_t generation, bool infinitePickup = false, double extraChancePct = 0.0, double rangeIncPct = 0.0);
    // 원하는 종류를 하나 소모하고 실제로 낸 종류를 돌려준다. skillKeepPct는 그 스킬만의 소모하지 않을 확률이다.
    [[nodiscard]] std::optional<Core::InfusionKind> Consume(Core::InfusionKind wanted, double skillKeepPct, std::uint64_t generation);
    // 지금 Consume하면 낼 것이 있는지
    [[nodiscard]] bool Holds(Core::InfusionKind wanted);
    // 화면 표시용 보유 수
    [[nodiscard]] Core::PerInfusion<std::uint8_t> Counts();
}
