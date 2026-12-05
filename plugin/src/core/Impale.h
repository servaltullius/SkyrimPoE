#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <mutex>
#include <set>
#include <unordered_map>
#include <vector>

namespace SkyrimPoE::Core
{
    // PoB 0.23.1 Data/Misc.lua: ImpalePercentage and ImpaleMaximumStacks.
    inline constexpr double kImpaleStoredFraction = 0.30;
    inline constexpr std::size_t kMaximumImpales = 60;

    class EnemyImpales
    {
    public:
        void ApplySpellHit(std::uint32_t actor, std::uint64_t generation, double physicalDamage,
            double magnitudeIncPct, double chancePct, double rollPct)
        {
            const double stored = physicalDamage * kImpaleStoredFraction * std::max(0.0, 1.0 + magnitudeIncPct / 100.0);
            if (!actor || !std::isfinite(stored) || stored <= 0.0 || !(rollPct < chancePct)) return;
            std::scoped_lock lock(mutex_);
            if (generation < generation_) return;
            if (generation != generation_) {
                targets_.clear();
                generation_ = generation;
            }
            auto& impales = targets_[actor];
            if (impales.size() == kMaximumImpales) {
                if (stored <= *impales.begin()) return;
                impales.erase(impales.begin());
            }
            impales.insert(stored);
            active_.store(true, std::memory_order_release);
        }

        [[nodiscard]] bool Active() const noexcept { return active_.load(std::memory_order_acquire); }

        [[nodiscard]] double Extract(std::uint32_t actor, std::uint64_t generation)
        {
            std::scoped_lock lock(mutex_);
            if (generation != generation_) return 0.0;
            const auto target = targets_.find(actor);
            if (target == targets_.end()) return 0.0;
            auto& stored = target->second;
            const auto strongest = std::prev(stored.end());
            const double physical = *strongest;
            stored.erase(strongest);
            if (stored.empty()) targets_.erase(target);
            if (targets_.empty()) active_.store(false, std::memory_order_release);
            return physical;
        }

        void Remove(std::uint32_t actor)
        {
            std::scoped_lock lock(mutex_);
            targets_.erase(actor);
            if (targets_.empty()) active_.store(false, std::memory_order_release);
        }

        [[nodiscard]] std::vector<std::uint32_t> ActorIds() const
        {
            std::scoped_lock lock(mutex_);
            std::vector<std::uint32_t> ids;
            ids.reserve(targets_.size());
            for (const auto& [id, _] : targets_) ids.push_back(id);
            return ids;
        }

        void Clear(std::uint64_t generation)
        {
            std::scoped_lock lock(mutex_);
            generation_ = generation;
            targets_.clear();
            active_.store(false, std::memory_order_release);
        }

    private:
        mutable std::mutex mutex_;
        std::atomic_bool active_ = false;
        std::uint64_t generation_ = 0;
        std::unordered_map<std::uint32_t, std::multiset<double>> targets_;
    };

    inline EnemyImpales& ActiveEnemyImpales()
    {
        static EnemyImpales state;
        return state;
    }
}
