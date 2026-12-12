#pragma once

#include "core/GrantedSkills.h"

#include <array>
#include <optional>

namespace SkyrimPoE::Core
{
    struct StatSnapshot;
    struct PassiveStatTotals;
    enum class FlameColour : std::uint8_t { Any, Red, Blue, Purple };

    struct ChayulaRules
    {
        static constexpr GrantedSkillSource kSource{ 50098, 50098 };
        static constexpr std::string_view kSkill = "IntoTheBreachPlayer";
        bool enabled{};
        FlameColour colour{};
        double period{};
        double lifetime{};
        double radiusMetres{};
        double revealMetres{};
        double rangeMetres{};
        double leechPct{};
        double extraChaosPct{};
        double effectIncPct{};
        double extraChance{};
        double twiceChance{};

        [[nodiscard]] static std::optional<ChayulaRules> FromPlan(const GrantedSkillPlan& plan) noexcept;
        [[nodiscard]] static std::optional<ChayulaRules> FromSnapshot(const StatSnapshot& stats) noexcept;
        [[nodiscard]] static FlameColour Selected(const PassiveStatTotals& passives) noexcept;
        [[nodiscard]] FlameColour Draw(double uniform) const noexcept;
    };

    // Single use on collection. Each purple stack has its own expiry and the oldest is replaced first.
    class ChayulaFlames
    {
    public:
        struct Reward { double lifePct{}, manaPct{}; unsigned stacks{}; };
        [[nodiscard]] unsigned Advance(const ChayulaRules& rules, double seconds) noexcept;
        [[nodiscard]] Reward Collect(const ChayulaRules& rules, FlameColour colour, double roll) noexcept;
        [[nodiscard]] std::size_t Count() const noexcept { return count_; }
        [[nodiscard]] double ExtraChaosPct() const noexcept;
    private:
        struct Stack { double until{}, amount{}; };
        std::array<Stack, 10> stacks_{};
        std::size_t count_{};
        double time_{};
        double progress_{};
    };
}
