#pragma once

#include "core/SpiritSkills.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace SkyrimPoE::Core
{
    // The native binding has no SkillEffectDefinition. It uses the same timing
    // rule as a gem, with separate instance timers and the accepted swing identity.
    struct NativeStrikeBoost
    {
        static constexpr unsigned echoCount = 2;
        static constexpr double echoDamage = 0.5;
        AncestralGate gate{};
        std::uint64_t generation{};

        [[nodiscard]] double Remaining(std::uint64_t epoch, std::uint64_t instance) const noexcept
        {
            return epoch == generation && instance ? gate.Remaining(instance) : 0.0;
        }

        bool Take(std::uint64_t epoch, std::uint64_t instance, double interval, bool cry) noexcept
        {
            if (generation != epoch) {
                generation = epoch;
                gate = {};
            }
            return gate.Take(instance, interval, cry);
        }
    };

    // A simultaneous strike can report either weapon first. Only share
    // the main action while the two hands still reference that same swing.
    struct NativePair
    {
        std::uint32_t leftWeapon{};
        std::uint64_t generation{};

        [[nodiscard]] bool SharesMain(bool choiceRules, bool left, std::uint32_t weapon,
            std::uint64_t epoch, bool sameSwing) const noexcept
        {
            return choiceRules && left && sameSwing && leftWeapon && weapon == leftWeapon && epoch == generation;
        }
    };

    struct NativePowerRefund
    {
        // Evidence from P4b R0: the debit is on the swing -> hit frame.
        // A later drop during follow-through may be caused by another action.
        bool swing{};

        [[nodiscard]] double AtContact(double before, double after, double multiplier,
            double knownCost, bool sameAttack) const noexcept
        {
            if (!swing || !sameAttack || !(multiplier >= 0 && multiplier < 1) ||
                !(before > 0 && after >= 0 && before > after) || !std::isfinite(before + after)) return 0;
            const double paid = before - after;
            if (paid < 0.5) return 0;
            // A zero stamina bar only proves how much was paid, not the full
            // cost. A previously measured full cost supplies the missing bound.
            if (!after && !(knownCost > 0 && std::isfinite(knownCost))) return 0;
            const double cost = after ? paid : std::max(paid, knownCost);
            return std::clamp(paid - cost * multiplier, 0.0, paid);
        }
    };
}
