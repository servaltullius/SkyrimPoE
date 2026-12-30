#pragma once

#include "core/BowShotState.h"

namespace SkyrimPoE::Runtime::ColdBowRuntime
{
    struct DrawState
    {
        Core::SnipeDraw::Phase phase = Core::SnipeDraw::Phase::Idle;
        RE::FormID weapon{};
    };
    DrawState ReadDraw(RE::PlayerCharacter* player);
    [[nodiscard]] std::uint64_t ExplosionsForTest() noexcept;
    void SignalFullDraw(RE::PlayerCharacter* player, const Core::DataPack& pack, const Core::StatSnapshot& stats);
    void Explode(const Core::BowArrowHit& hit, RE::Actor* target, const RE::NiPoint3& point,
        double directDamage, const Core::DataPack& pack);
}
