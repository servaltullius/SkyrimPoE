#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <deque>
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

        void AddLeech(RecoveryResource resource, double amount, double maximum, double rateMultiplier, double fasterPct = 0.0)
        {
            if (!std::isfinite(maximum) || maximum <= 0.0 || rateMultiplier <= 0.0) return;
            const double baseRate = maximum * kLeechInstanceRate;
            const double instance = std::min(amount, maximum * kLeechMaxInstanceFraction);
            // CalcOffence.lua getLeechInstances uses the base rate for duration.
            leech_[static_cast<std::size_t>(resource)].Add(instance * rateMultiplier,
                instance / (baseRate * std::max(0.01, 1.0 + fasterPct / 100.0)));
        }

        // 1.0 KeywordPopups Leech and FlamesOfChayula: a flame grants leech of the specified
        // pool percentage over one second. It is independent of hit size and monster resistance.
        void AddFlame(RecoveryResource resource, double amount)
        {
            if (!(amount > 0) || !std::isfinite(amount) ||
                (resource != RecoveryResource::Life && resource != RecoveryResource::Mana)) return;
            auto& entries = flames_[static_cast<std::size_t>(resource)];
            // New equal or stronger instances also end no earlier. The front is the strongest live one.
            while (!entries.empty() && entries.back().rate <= amount) entries.pop_back();
            entries.push_back({ 1.0, amount });
        }

        void ClearFlames() noexcept
        {
            for (auto& entries : flames_) entries.clear();
        }

        // Keep the life-leech contribution separate for Overflow. Instant recovery,
        // regeneration and recoup must never fill the pool above maximum Life.
        [[nodiscard]] RecoveryAmounts Advance(double seconds, const RecoveryAmounts& leechCaps,
            double* lifeLeech = nullptr)
        {
            if (lifeLeech) *lifeLeech = 0.0;
            RecoveryAmounts recovered{};
            if (!std::isfinite(seconds) || seconds <= 0.0) return recovered;
            for (std::size_t i = 0; i < recovered.size(); ++i) {
                double remaining = seconds;
                double leeched = 0.0;
                auto& pool = leech_[i];
                auto& entries = flames_[i];
                while (remaining > 0 && !entries.empty()) {
                    const auto& flame = entries.front();
                    // Split at either kind of expiry so normal recovery resumes in the same frame.
                    const double dt = std::min(remaining, flame.time);
                    const double base = pool.Advance(dt, leechCaps[i], flame.rate);
                    leeched += base;
                    remaining -= dt;
                    for (auto& e : entries) e.time -= dt;
                    while (!entries.empty() && entries.front().time <= 0) entries.pop_front();
                }
                if (remaining > 0) leeched += pool.Advance(remaining, leechCaps[i]);
                if (lifeLeech && i == static_cast<std::size_t>(RecoveryResource::Life)) *lifeLeech = leeched;
                recovered[i] = recoup_[i].Advance(seconds) + leeched;
            }
            return recovered;
        }

        [[nodiscard]] bool IsLeeching(RecoveryResource resource) const noexcept
        {
            const auto i = static_cast<std::size_t>(resource);
            return leech_[i].rate > 0.0 || !flames_[i].empty();
        }

        [[nodiscard]] bool Active() const noexcept
        {
            for (std::size_t i = 0; i < recoup_.size(); ++i) {
                if (recoup_[i].rate > 0.0 || leech_[i].rate > 0.0 || !flames_[i].empty()) return true;
            }
            return false;
        }

        void StopLeech(RecoveryResource resource)
        {
            leech_[static_cast<std::size_t>(resource)] = {};
            flames_[static_cast<std::size_t>(resource)].clear();
        }

        // Contributions are summed when added. Each update visits only events that expire within it.
        // #60964 uses the same independent expiries for loss, apart from all recovery.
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
                if (!std::isfinite(contribution) || contribution <= 0.0) return;
                expirations.push({ time + seconds, contribution });
                rate += contribution;
            }

            [[nodiscard]] double Advance(double seconds, double cap = std::numeric_limits<double>::infinity(), double flame = 0.0)
            {
                if (!std::isfinite(seconds) || seconds <= 0.0) return 0.0;
                const double end = time + seconds;
                double recovered = 0.0;
                while (!expirations.empty() && expirations.top().time <= end) {
                    const auto expired = expirations.top();
                    expirations.pop();
                    recovered += std::max(flame, std::min(rate, cap)) * (expired.time - time);
                    time = expired.time;
                    rate = expirations.empty() ? 0.0 : std::max(0.0, rate - expired.rate);
                }
                recovered += std::max(flame, std::min(rate, cap)) * (end - time);
                time = end;
                return recovered;
            }
        };

    private:
        std::array<Timeline, static_cast<std::size_t>(RecoveryResource::Count)> recoup_;
        std::array<Timeline, static_cast<std::size_t>(RecoveryResource::Count)> leech_;
        std::array<std::deque<Timeline::Expiry>, static_cast<std::size_t>(RecoveryResource::Count)> flames_;
    };
}
