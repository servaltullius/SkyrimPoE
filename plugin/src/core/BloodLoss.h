#pragma once

#include "core/GrantedSkills.h"

#include <optional>

namespace SkyrimPoE::Core
{
    struct StatSnapshot;

    struct BloodLossRules
    {
        static constexpr std::string_view kSkill = "WeaponmasterBloodLossReservationPlayer";
        static constexpr GrantedSkillSource kSource{ 30726, 49529 };

        double physicalHitPct{};
        double consumedLeechPct{};
        double killingBlowLeechPct{};

        [[nodiscard]] static std::optional<BloodLossRules> FromPlan(const GrantedSkillPlan& plan) noexcept;
        [[nodiscard]] static std::optional<BloodLossRules> FromSnapshot(const StatSnapshot& stats) noexcept;
    };

    // Every quantity in a pool is measured in actual target health, including the result.
    // The caller converts the resulting leech to player PoE units just once.
    class BloodLossPool
    {
    public:
        struct Consumption
        {
            double consumed{};
            double leech{};
        };

        [[nodiscard]] double Amount() const noexcept { return amount_; }
        void Clamp(double life, double maximum) noexcept;
        [[nodiscard]] double Record(const BloodLossRules& rules, double before, double after, double maximum,
            double physicalFraction, bool damageOverTime, bool killed) noexcept;
        // For an explicit consumer only. Blood of the Arena never consumes Blood Loss by itself.
        [[nodiscard]] Consumption Consume(const BloodLossRules& rules, double requested, double life,
            double maximum) noexcept;

    private:
        double amount_{};
    };
}
