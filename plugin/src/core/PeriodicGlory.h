#pragma once

#include "core/StatEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace SkyrimPoE::Core
{
    // #52121. This handles generation from passives only. The current pack has
    // no active_skill_requires_X_glory and therefore creates no such balances.
    class PeriodicGlory
    {
    public:
        void Advance(const StatSnapshot& stats, double dt)
        {
            const double amount = stats.passiveAilments.periodicGlory;
            if (!stats.passiveAilments.choiceRules || !(amount > 0.0) || !std::isfinite(amount)) {
                if (count_) *this = {};
                return;
            }
            if (!(dt > 0.0) || !std::isfinite(dt)) return;
            std::array<Entry, kSkillSlotCount> next{};
            std::size_t count = 0;
            for (const auto& skill : stats.slotStats) {
                const auto id = skill.gemInstanceId;
                if (!id || !(skill.gloryCost > 0.0) || !std::isfinite(skill.gloryCost) ||
                    std::ranges::find(next, id, &Entry::id) != next.end()) continue;
                auto& slot = next[count++];
                if (const auto prev = std::ranges::find(entries_, id, &Entry::id); prev != entries_.end()) slot = *prev;
                slot.id = id;
                slot.elapsed += dt;
                const auto intervals = std::floor(slot.elapsed / 2.0);
                slot.elapsed = std::fmod(slot.elapsed, 2.0);
                slot.current = std::min(skill.gloryCost, slot.current + intervals * amount);
            }
            count_ = count;
            entries_ = next;
        }

        [[nodiscard]] double Current(std::uint64_t id) const noexcept
        {
            const auto it = std::ranges::find(entries_, id, &Entry::id);
            return id != 0 && it != entries_.end() ? it->current : 0.0;
        }

    private:
        struct Entry
        {
            std::uint64_t id{};
            double current{}, elapsed{};
        };
        std::array<Entry, kSkillSlotCount> entries_{};
        std::size_t count_{};
    };
}
