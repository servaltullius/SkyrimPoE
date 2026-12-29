#pragma once

#include "core/GrantedSkills.h"

#include <optional>

namespace SkyrimPoE::Core
{
    struct StatSnapshot;

    struct RunicWardRules
    {
        static constexpr GrantedSkillSource kLeylines{ 15622, 53147 };
        static constexpr GrantedSkillSource kRemnants{ 15622, 51605 };
        static constexpr std::string_view kLeylineSkill = "AscendancyLeylinesPlayer";
        static constexpr std::string_view kRemnantSkill = "AscendancyMetaRemnantsOfKalguurPlayer";

        GrantedSkillSource source;
        bool enabled{};
        double drainPerSecond{};
        double damageMorePct{};
        double radiusMetres{};
        double revealMetres{};
        double density{};
        double minimumSeparation{};
        double returnSeconds{};
        double onKillPct{};
        double onImmobilisePct{};
        double cooldownSeconds{};
        double durationSeconds{};
        double recovery{};

        [[nodiscard]] static std::optional<RunicWardRules> FromPlan(const GrantedSkillPlan& plan) noexcept;
        [[nodiscard]] static std::optional<RunicWardRules> FromSnapshot(const StatSnapshot& stats) noexcept;
        [[nodiscard]] static double Maximum(double armour, double evasion, double shield, double increase) noexcept;
    };

    // The client specifies reveal radius, density and spacing, not a Skyrim world generator.
    struct LeylineSite
    {
        int x{};
        int y{};
        double east{};
        double north{};
    };
    [[nodiscard]] std::vector<LeylineSite> NearbyLeylines(const RunicWardRules& rules,
        std::uint32_t world, double eastMetres, double northMetres);

    // All internal quantities are PoE points. Recalculating maximum or toggling a skill never refills Ward.
    class RunicWard
    {
    public:
        void SetMaximum(double maximum) noexcept;
        [[nodiscard]] double Amount() const noexcept { return amount_; }
        [[nodiscard]] double Maximum() const noexcept { return maximum_; }
        // 남을 생명이 deathLine 이하가 되는 피해만 막고, 다 막으면 그 선 위에 PoE 생명 1을 남긴다.
        [[nodiscard]] double Protect(double life, double damage, double deathLine = 0.0) noexcept;
        void Recover(double amount) noexcept;
        // Returns true when an active Leyline is exhausted.
        [[nodiscard]] bool Advance(double seconds, double drainPerSecond = 0.0) noexcept;
        [[nodiscard]] bool TrySpawn(const RunicWardRules& rules, bool onKill, double roll) noexcept;
    private:
        double maximum_{};
        double amount_{};
        double cooldown_{};
    };
}
