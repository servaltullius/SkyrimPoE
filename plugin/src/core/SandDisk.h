#pragma once

#include "core/GrantedSkills.h"
#include "core/Types.h"

#include <optional>

namespace SkyrimPoE::Core
{
    struct StatSnapshot;

    struct SandDisk
    {
        static constexpr std::string_view kSkill = "SandDiskPlayer";
        static constexpr GrantedSkillSource kSource{ 30726, 52303 };

        double attackMultiplier{};
        double areaMultiplier{};
        double baseRadius{};
        double finalMoreAreaPct{};
        double baseDurationMs{};
        double durationMs{};
        double intervalMs{};
        double elapsedMs{};

        [[nodiscard]] static std::optional<SandDisk> FromPlan(const GrantedSkillPlan& plan,
            double areaMultiplier, double durationMultiplier) noexcept;
        [[nodiscard]] static std::optional<SandDisk> FromSnapshot(const StatSnapshot& stats) noexcept;
        [[nodiscard]] double RadiusSkyrim(double ageMs) const noexcept;
        [[nodiscard]] bool Expired() const noexcept { return elapsedMs >= durationMs; }

        struct Pulses
        {
            std::uint32_t first = 0;  // 1부터 시작하는 타격 번호
            std::uint32_t count = 0;
        };
        [[nodiscard]] Pulses Advance(double seconds) noexcept;
    };

    using SandDiskAttack = GrantedAttackRoll;

    [[nodiscard]] SandDiskAttack RollSandDiskAttack(const SandDisk& disk, const StatSnapshot& stats,
        double damageRoll01, double criticalRoll01) noexcept;
}
