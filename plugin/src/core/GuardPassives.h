#pragma once

#include "core/Types.h"

#include <array>
#include <map>
#include <span>
#include <string>
#include <string_view>

namespace SkyrimPoE::Core
{
    struct PassiveStatTotals;

    struct GuardPassives
    {
        double curseReductionPct{};
        double channelStunAvoidPct{}, channelManaEfficiencyPct{};
        double elementalEvasionPct{}, physicalEnergyShieldPct{};
        double armourDefensePct{}, distantArmourPct{}, distanceAccuracyPenalty{};
        double markedAccuracyReductionPct{}, markedTakenPct{};
        double explosionChancePct{}, explosionLifePct{}, doubleExplosionChance{};
        double bleedingKillLifePct{}, bleedingKillRage{}, recentElementMaxPct{};
        bool manaBeforeLife{}, decimate{};

        void Merge(const GuardPassives& source) noexcept;
        void Describe(std::map<std::string, double>& result) const;
        [[nodiscard]] double AttackAccuracy(double metres, bool marked) const noexcept;
        [[nodiscard]] double PhysicalArmour(double armour, double energyShield, double metres) const noexcept;
        [[nodiscard]] double ManaShare(double ordinary, double available, double health, bool hit) const noexcept;
        [[nodiscard]] double ExplosionChance(bool undeadOrDemon) const noexcept;
        [[nodiscard]] double CullAmount(double currentLife, bool opening, double roll) const noexcept;
    };

    bool ParseGuardPassive(std::string_view line, PassiveStatTotals& out, bool keystone);

    // Each element owns its own four-second window. The hit that starts it uses the previous cap.
    struct RecentElements
    {
        std::array<double, 3> remaining{};
        void Record(DamageType element) noexcept;
        [[nodiscard]] unsigned Mask() const noexcept;
        void Advance(double seconds) noexcept;
    };
}
