#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <utility>

namespace SkyrimPoE::Core
{
    // One balance per equipped weapon instance and ammunition skill instance. The
    // caller supplies the final reload time and records only confirmed primary shots.
    class CrossbowMagazine
    {
    public:
        struct Status
        {
            std::uint32_t loaded = 0;
            std::uint32_t capacity = 0;
            double reloadRemaining = 0.0;

            [[nodiscard]] bool CanFire() const noexcept
            {
                return loaded > 0 && reloadRemaining == 0.0;
            }
        };

        [[nodiscard]] bool Select(std::uint64_t weaponInstance, std::uint64_t ammoSkillInstance,
            std::uint32_t baseBolts, std::uint32_t additionalBolts, double reloadSeconds)
        {
            if (!weaponInstance || !ammoSkillInstance || !baseBolts ||
                additionalBolts > std::numeric_limits<std::uint32_t>::max() - baseBolts ||
                !std::isfinite(reloadSeconds) || reloadSeconds <= 0.0) {
                return false;
            }

            const Key key{ weaponInstance, ammoSkillInstance };
            const auto capacity = baseBolts + additionalBolts;
            auto& entry = entries_.try_emplace(key, Entry{ { capacity, capacity, 0.0 }, reloadSeconds }).first->second;
            entry.reloadSeconds = reloadSeconds;
            entry.status.loaded = std::min(entry.status.loaded, capacity);
            entry.status.capacity = capacity;
            if (entry.status.loaded == capacity) entry.status.reloadRemaining = 0.0;
            if (active_ != key) {
                Deactivate();
                active_ = key;
                // A partial magazine can be used right away. An empty one begins
                // an active reload if it did not spend a full reload time inactive.
                entry.status.reloadRemaining = entry.status.loaded == 0 ? reloadSeconds : 0.0;
            }
            return true;
        }

        void Deactivate() noexcept
        {
            if (auto* entry = Active()) {
                // The passive reload interval starts when the skill is deactivated.
                entry->status.reloadRemaining =
                    entry->status.loaded < entry->status.capacity ? entry->reloadSeconds : 0.0;
            }
            active_.reset();
        }

        [[nodiscard]] Status Current() const noexcept
        {
            const auto* entry = Active();
            return entry ? entry->status : Status{};
        }

        // A panel read must not select ammunition or interrupt another weapon's passive reload.
        [[nodiscard]] Status Inspect(std::uint64_t weapon, std::uint64_t skill, std::uint32_t capacity) const noexcept
        {
            if (!weapon || !skill || !capacity) return {};
            const Key key{weapon, skill};
            const auto it = entries_.find(key);
            if (it == entries_.end()) return {capacity, capacity, 0};
            auto status = it->second.status;
            status.capacity = capacity;
            status.loaded = std::min(status.loaded, capacity);
            if (status.loaded == capacity || (status.loaded && active_ != key)) status.reloadRemaining = 0;
            return status;
        }

        [[nodiscard]] bool Fire() noexcept
        {
            auto* entry = Active();
            if (!entry || !entry->status.CanFire()) return false;
            if (--entry->status.loaded == 0) entry->status.reloadRemaining = entry->reloadSeconds;
            return true;
        }

        [[nodiscard]] bool Reload() noexcept
        {
            auto* entry = Active();
            if (!entry || entry->status.loaded == entry->status.capacity || entry->status.reloadRemaining > 0.0)
                return false;
            entry->status.reloadRemaining = entry->reloadSeconds;
            return true;
        }

        void Advance(double unpausedSeconds) noexcept
        {
            if (!std::isfinite(unpausedSeconds) || unpausedSeconds <= 0.0) return;
            for (auto& [key, entry] : entries_) {
                auto& state = entry.status;
                if (state.reloadRemaining <= 0.0) continue;
                state.reloadRemaining = std::max(0.0, state.reloadRemaining - unpausedSeconds);
                if (state.reloadRemaining == 0.0) state.loaded = state.capacity;
            }
        }

        void Reset() noexcept
        {
            active_.reset();
            entries_.clear();
        }

    private:
        using Key = std::pair<std::uint64_t, std::uint64_t>;

        struct Entry
        {
            Status status;
            double reloadSeconds;
        };

        [[nodiscard]] const Entry* Active() const noexcept
        {
            if (!active_) return nullptr;
            const auto entry = entries_.find(*active_);
            return entry == entries_.end() ? nullptr : &entry->second;
        }

        [[nodiscard]] Entry* Active() noexcept
        {
            if (!active_) return nullptr;
            const auto entry = entries_.find(*active_);
            return entry == entries_.end() ? nullptr : &entry->second;
        }

        std::map<Key, Entry> entries_;
        std::optional<Key> active_;
    };
}
