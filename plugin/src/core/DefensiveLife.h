#pragma once

#include "core/TimedRecovery.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace SkyrimPoE::Core
{
    // Skyrim health points after difficulty, ES and MoM. This is a life change,
    // never a second hit. Keep outstanding loss when the source node is refunded.
    class DelayedLifeLoss
    {
    public:
        [[nodiscard]] double Split(double loss, std::uint16_t rage, bool hit)
        {
            if (!hit || rage == 0 || !std::isfinite(loss) || loss <= 0.0) return loss;
            const double deferred = loss * std::min(0.50, 0.005 * rage);
            timeline_.Add(deferred, 4.0);
            return loss - deferred;
        }

        [[nodiscard]] double Advance(double seconds) { return timeline_.Advance(seconds); }
        [[nodiscard]] bool Active() const noexcept { return timeline_.rate > 0.0; }

    private:
        TimedRecovery::Timeline timeline_;
    };

    // #14514. Skyrim clamps RestoreActorValue at maximum. Keep only the excess in
    // a separate pool, in Skyrim points. Do not change the permanent AV or maximum.
    class LifeOverflow
    {
    public:
        [[nodiscard]] static double LeechAmount(double amount, bool fullAtHit) noexcept
        {
            return fullAtHit ? amount * 0.20 : amount;
        }

        [[nodiscard]] double Current(double maximum) const noexcept
        {
            return maximum > 0.0 && std::isfinite(maximum) ? std::min(extra_, 0.50 * maximum) : 0.0;
        }

        [[nodiscard]] bool Full(double health, double maximum) const noexcept
        {
            return maximum > 0.0 && health >= maximum && Current(maximum) >= 0.50 * maximum;
        }

        // Recover native life first. Only the leech component of the excess is
        // eligible, even if independent recovery sources coincide in a single tick.
        [[nodiscard]] double Recover(double health, double maximum, double all, double leech) noexcept
        {
            if (!std::isfinite(maximum) || maximum <= 0.0 || !std::isfinite(health) || health <= 0.0 ||
                !std::isfinite(all) || all < 0.0 || !std::isfinite(leech) || leech < 0.0) return 0.0;
            const double missing = std::max(0.0, maximum - health);
            const double transfer = std::min(missing, Current(maximum));
            const double native = std::min(all, missing - transfer);
            extra_ = std::min(0.50 * maximum, Current(maximum) - transfer + std::min(leech, all - native));
            return transfer + native;
        }

        // Includes life costs and DoTs, neither of which can generate delayed loss.
        [[nodiscard]] double Spend(double amount, double maximum) noexcept
        {
            if (!std::isfinite(amount) || amount <= 0.0) return amount;
            const double available = Current(maximum);
            const double paid = std::min(amount, available);
            extra_ = available - paid;
            return amount - paid;
        }

        [[nodiscard]] bool Active() const noexcept { return extra_ > 0.0; }

    private:
        double extra_{};
    };
}
