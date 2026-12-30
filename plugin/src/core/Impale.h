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

    // The 1.0 cap is shared between ordinary and spectral impales. Keep the
    // 0.5 spell path on its original limit and insertion/extraction order.
    inline constexpr std::size_t kDevelopmentImpales = 20;

    struct Impale
    {
        double damage{};
        bool spectral{};

        bool operator<(const Impale& other) const noexcept { return damage < other.damage; }
    };

    class EnemyImpales
    {
    public:
        void ApplySpellHit(std::uint32_t actor, std::uint64_t generation, double physicalDamage,
            double magnitudeIncPct, double chancePct, double rollPct)
        {
            const double stored = physicalDamage * kImpaleStoredFraction * std::max(0.0, 1.0 + magnitudeIncPct / 100.0);
            if (!actor || !std::isfinite(stored) || stored <= 0.0 || !(rollPct < chancePct)) return;
            (void)Store(actor, generation, { stored, false }, kMaximumImpales);
        }

        [[nodiscard]] bool ApplyDagger(std::uint32_t actor, std::uint64_t generation, double physicalDamage,
            double magnitudeMorePct, bool spectral)
        {
            const double stored = physicalDamage * kImpaleStoredFraction * (1.0 + magnitudeMorePct / 100.0);
            if (!actor || !std::isfinite(stored) || physicalDamage <= 0.0 || stored <= 0.0) return false;
            return Store(actor, generation, { stored, spectral }, kDevelopmentImpales);
        }

        [[nodiscard]] bool Contains(std::uint32_t actor, std::uint64_t generation) const
        {
            std::scoped_lock lock(mutex_);
            return generation == generation_ && targets_.contains(actor);
        }

        // Move the remaining stacks before AilmentRuntime removes the dead actor.
        // Never keep a dead actor in the live hit table.
        [[nodiscard]] std::vector<Impale> TakeCorpse(std::uint32_t actor, std::uint64_t generation)
        {
            std::scoped_lock lock(mutex_);
            if (generation != generation_) return {};
            const auto target = targets_.find(actor);
            if (target == targets_.end()) return {};
            std::vector<Impale> result(target->second.begin(), target->second.end());
            targets_.erase(target);
            if (targets_.empty()) active_.store(false, std::memory_order_release);
            return result;
        }

        [[nodiscard]] bool Active() const noexcept { return active_.load(std::memory_order_acquire); }

        [[nodiscard]] double Extract(std::uint32_t actor, std::uint64_t generation)
        {
            return ExtractTyped(actor, generation).damage;
        }

        [[nodiscard]] Impale ExtractTyped(std::uint32_t actor, std::uint64_t generation)
        {
            std::scoped_lock lock(mutex_);
            if (generation != generation_) return {};
            const auto target = targets_.find(actor);
            if (target == targets_.end()) return {};
            auto& stored = target->second;
            const auto strongest = std::prev(stored.end());
            const auto extracted = *strongest;
            stored.erase(strongest);
            if (stored.empty()) targets_.erase(target);
            if (targets_.empty()) active_.store(false, std::memory_order_release);
            return extracted;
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
        bool Store(std::uint32_t actor, std::uint64_t generation, Impale entry, std::size_t limit)
        {
            std::scoped_lock lock(mutex_);
            if (generation < generation_) return false;
            if (generation != generation_) {
                targets_.clear();
                generation_ = generation;
            }
            auto& impales = targets_[actor];
            while (impales.size() > limit) impales.erase(impales.begin());
            if (impales.size() == limit) {
                if (entry.damage <= impales.begin()->damage) return false;
                impales.erase(impales.begin());
            }
            impales.insert(entry);
            active_.store(true, std::memory_order_release);
            return true;
        }

        mutable std::mutex mutex_;
        std::atomic_bool active_ = false;
        std::uint64_t generation_ = 0;
        std::unordered_map<std::uint32_t, std::multiset<Impale>> targets_;
    };

    inline EnemyImpales& ActiveEnemyImpales()
    {
        static EnemyImpales state;
        return state;
    }
}
