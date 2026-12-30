#pragma once

#include <string_view>

namespace SkyrimPoE::Core
{
    // The client requires both Attack and Hit. Older Skyrim attack records
    // and the three built-in weapon bindings predate the separate Hit tag.
    [[nodiscard]] constexpr bool RequiresAttackHit(std::string_view support) noexcept
    {
        return support == "sup.ElementalArmament2" || support == "sup.CloseCombat2";
    }

    [[nodiscard]] double CloseCombatFactor(double maximumPct, double metres) noexcept;

    // The native spell path can adjust magnitude and cost, but the engine
    // keeps its original explosion radius. Leave older support saves intact.
    [[nodiscard]] constexpr std::string_view NativeSpellSupportBlock(std::string_view support) noexcept
    {
        return support == "sup.MagnifiedArea2" ? "스카이림 원본 주문의 효과 범위는 변경할 수 없습니다." : "";
    }
}
