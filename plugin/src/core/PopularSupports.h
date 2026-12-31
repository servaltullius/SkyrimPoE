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

    // Raw arrows and light attacks have no resource payment. Heavy attacks use stamina,
    // while S7 attack gems keep their own mana or life cost even on the same weapon.
    [[nodiscard]] constexpr std::string_view NativeAttackSupportBlock(
        std::string_view attack, std::string_view support) noexcept
    {
        if (support != "sup.Efficiency2") return {};
        if (attack == "attack:MeleeStrike") return "원본 일반 공격에는 줄일 기력 비용이 없습니다.";
        if (attack == "attack:Bow") return "원본 활·석궁 사격에는 줄일 발사 비용이 없습니다.";
        return {};
    }

    // The native spell path can adjust magnitude and cost, but the engine
    // keeps its original explosion radius. Leave older support saves intact.
    [[nodiscard]] constexpr std::string_view NativeSpellSupportBlock(std::string_view support) noexcept
    {
        return support == "sup.MagnifiedArea2" ? "스카이림 원본 주문의 효과 범위는 변경할 수 없습니다." : "";
    }
}
