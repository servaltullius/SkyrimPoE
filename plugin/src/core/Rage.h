#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace SkyrimPoE::Core
{
    // PoB 0.23.1: Data/Misc.lua BaseMaximumRage; Modules/CalcPerform.lua Rage.
    inline constexpr double kBaseMaximumRage = 30.0;
    inline constexpr double kBaseRageLossDelay = 2.0;
    inline constexpr double kBaseRageLossPerSecond = 10.0;
    // Game KeywordPopups: Rage limits gains from hits to one per half second.
    inline constexpr double kRageHitInterval = 0.5;

    struct RageParameters
    {
        std::uint16_t maximum{};
        double lossDelay{};
        double lossPerSecond{};
        double regenerationPerSecond{};
    };

    class RagePool
    {
    public:
        void DelayLoss(const RageParameters& rules) noexcept
        {
            grace_ = rules.lossDelay;
            decayProgress_ = 0.0;
        }

        [[nodiscard]] std::uint16_t Current() const noexcept { return static_cast<std::uint16_t>(rage_); }

        // Placement and kills are not hits. Never roll the hit-only fill chance or start its half-second cooldown.
        void GainFromEvent(double amount, const RageParameters& rules) noexcept
        {
            if (amount > 0.0 && std::isfinite(amount) && rules.maximum > 0) {
                rage_ = std::min<double>(rules.maximum, rage_ + amount);
                DelayLoss(rules);
            }
        }

        void GainFromHit(double amount, bool fill, const RageParameters& rules) noexcept
        {
            if (amount <= 0 || rules.maximum == 0 || untilNextHit_ > 0) return;
            rage_ = fill ? rules.maximum : std::min<double>(rules.maximum, rage_ + amount);
            untilNextHit_ = kRageHitInterval;
            DelayLoss(rules);
        }

        [[nodiscard]] std::uint16_t Advance(double seconds, const RageParameters& rules) noexcept
        {
            if (rules.maximum == 0) {
                *this = {};
                return 0;
            }
            if (std::isfinite(seconds) && seconds > 0) {
                untilNextHit_ = std::max(0.0, untilNextHit_ - seconds);
                const double protectedTime = std::min(grace_, seconds);
                grace_ -= protectedTime;
                rage_ = std::min<double>(rules.maximum, rage_ + protectedTime * rules.regenerationPerSecond);
                const double unprotectedTime = seconds - protectedTime;
                decayProgress_ += unprotectedTime * rules.lossPerSecond;
                const double stacksLost = std::floor(decayProgress_);
                decayProgress_ -= stacksLost;
                rage_ += unprotectedTime * rules.regenerationPerSecond - stacksLost;
            }
            rage_ = std::clamp(rage_, 0.0, static_cast<double>(rules.maximum));
            return static_cast<std::uint16_t>(rage_);
        }

    private:
        double rage_{};
        double grace_{};
        double decayProgress_{};
        double untilNextHit_{};
    };
}
