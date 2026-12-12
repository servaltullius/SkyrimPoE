#pragma once

#include "core/GrantedSkills.h"

#include <optional>

namespace SkyrimPoE::Core
{
    struct StatSnapshot;
    struct DamagePacket;

    struct BladePillarRules
    {
        static constexpr GrantedSkillSource kSource{ 30726, 19496 };
        static constexpr std::string_view kSkill = "WeaponmasterTriggeredBladePillarPlayer";
        static constexpr unsigned kBaseLimit = 10;
        static constexpr unsigned kUses = 5;
        static constexpr unsigned kBurstLimit = 5;
        static constexpr unsigned kTargets = 3;
        double eruptionMultiplier{}, zapMultiplier{};
        double eruptionRadius{}, zapRadius{};
        double durationMs{}, chargeMs{}, frequencyMs{}, recoveryMs{};
        unsigned activeLimit = kBaseLimit;

        [[nodiscard]] static unsigned ActiveLimit(double bonus) noexcept;

        [[nodiscard]] static std::optional<BladePillarRules> FromPlan(const GrantedSkillPlan& plan,
            double area, double duration, double cooldownRate) noexcept;
        [[nodiscard]] static std::optional<BladePillarRules> FromSnapshot(const StatSnapshot& stats) noexcept;
        [[nodiscard]] static unsigned Count(double slamRadiusSkyrim) noexcept;
        static void ConvertZap(DamagePacket& damage) noexcept;
    };

    // One stored use per blade, including simultaneous eruptions. Recover sequentially.
    struct BladePillarUses
    {
        unsigned available = BladePillarRules::kUses;
        double partial{};
        [[nodiscard]] unsigned Spend(double slamRadiusSkyrim) noexcept;
        void Advance(double dtMs, double recoveryMs) noexcept;
    };

    struct BladePillarTime
    {
        double ageMs{}, chargedUntilMs{}, nextZapMs{};
        void Charge(const BladePillarRules& rules) noexcept;
        [[nodiscard]] unsigned Advance(double dtMs, const BladePillarRules& rules) noexcept;
    };
}
