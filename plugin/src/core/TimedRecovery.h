#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <queue>

namespace SkyrimPoE::Core
{
    enum class RecoveryResource { Life, Mana, EnergyShield, Count };
    using RecoveryAmounts = std::array<double, static_cast<std::size_t>(RecoveryResource::Count)>;

    // PoB 0.23.1 Modules/CalcDefence.lua: regular and prevented-physical-damage recoup.
    inline constexpr double kRecoupSeconds = 8.0;
    inline constexpr double kPreventedPhysicalRecoupSeconds = 4.0;
    // PoB Modules/CalcSetup.lua Max*LeechInstance and Max*LeechRate; Modules/Data.lua LeechRateBase.
    inline constexpr double kLeechMaxInstanceFraction = 0.10;
    inline constexpr double kLeechInstanceRate = 0.02;
    inline constexpr RecoveryAmounts kLeechMaximumRate{ 0.20, 0.20, 0.10 };

    class TimedRecovery
    {
    public:
        void AddRecoup(RecoveryResource resource, double amount, double seconds)
        {
            recoup_[static_cast<std::size_t>(resource)].Add(amount, seconds);
        }

        void AddLeech(RecoveryResource resource, double amount, double maximum, double rateMultiplier)
        {
            if (!std::isfinite(maximum) || maximum <= 0.0 || rateMultiplier <= 0.0) return;
            const double baseRate = maximum * kLeechInstanceRate;
            const double instance = std::min(amount, maximum * kLeechMaxInstanceFraction);
            // CalcOffence.lua getLeechInstances uses the base rate for duration.
            leech_[static_cast<std::size_t>(resource)].Add(instance * rateMultiplier, instance / baseRate);
        }

        [[nodiscard]] RecoveryAmounts Advance(double seconds, const RecoveryAmounts& leechCaps)
        {
            RecoveryAmounts recovered{};
            if (!std::isfinite(seconds) || seconds <= 0.0) return recovered;
            for (std::size_t i = 0; i < recovered.size(); ++i) {
                recovered[i] = recoup_[i].Advance(seconds) + leech_[i].Advance(seconds, leechCaps[i]);
            }
            return recovered;
        }

        [[nodiscard]] bool IsLeeching(RecoveryResource resource) const noexcept
        {
            return leech_[static_cast<std::size_t>(resource)].rate > 0.0;
        }

        [[nodiscard]] bool Active() const noexcept
        {
            for (std::size_t i = 0; i < recoup_.size(); ++i) {
                if (recoup_[i].rate > 0.0 || leech_[i].rate > 0.0) return true;
            }
            return false;
        }

        void StopLeech(RecoveryResource resource)
        {
            leech_[static_cast<std::size_t>(resource)] = {};
        }

    private:
        // Contributions are summed when added. Each update visits only events that expire within it.
        struct Timeline
        {
            struct Expiry
            {
                double time;
                double rate;
                bool operator<(const Expiry& other) const noexcept { return time > other.time; }
            };
            double time{};
            double rate{};
            std::priority_queue<Expiry> expirations;

            void Add(double amount, double seconds)
            {
                if (!std::isfinite(amount) || !std::isfinite(seconds) || amount <= 0.0 || seconds <= 0.0) return;
                const double contribution = amount / seconds;
                expirations.push({ time + seconds, contribution });
                rate += contribution;
            }

            [[nodiscard]] double Advance(double seconds, double cap = std::numeric_limits<double>::infinity())
            {
                const double end = time + seconds;
                double recovered = 0.0;
                while (!expirations.empty() && expirations.top().time <= end) {
                    const auto expired = expirations.top();
                    expirations.pop();
                    recovered += std::min(rate, cap) * (expired.time - time);
                    time = expired.time;
                    rate = expirations.empty() ? 0.0 : std::max(0.0, rate - expired.rate);
                }
                recovered += std::min(rate, cap) * (end - time);
                time = end;
                return recovered;
            }
        };

        std::array<Timeline, static_cast<std::size_t>(RecoveryResource::Count)> recoup_;
        std::array<Timeline, static_cast<std::size_t>(RecoveryResource::Count)> leech_;
    };
}
