#pragma once

#include "core/StatEngine.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>

namespace SkyrimPoE::Core
{
    // The Glory keyword limits a skill to one gain per monster every 0.5 s. Hitting a monster and being hit by it
    // are different actions, so each has its own limit. Otherwise armour that pays Glory when the player is hit
    // would cancel the larger Glory of striking back.
    enum class GlorySource : std::uint8_t { Skill, Struck };

    // 1.0 KeywordPopups.Glory and passive #52121. Event callers decide which
    // skills earned Glory and supply the awarded amount (including monster Power).
    class PeriodicGlory
    {
    public:
        void Advance(const StatSnapshot& stats, double dt)
        {
            Refresh(stats);
            if (!(dt > 0.0) || !std::isfinite(dt)) return;
            const double amount = stats.passiveAilments.periodicGlory;
            for (auto& entry : entries_) {
                if (!entry.id) continue;
                std::erase_if(entry.enemyCooldowns, [dt](const auto& enemy) { return enemy.second <= dt; });
                for (auto& [enemy, remaining] : entry.enemyCooldowns) remaining -= dt;
                if (!(amount > 0.0) || !std::isfinite(amount)) {
                    entry.periodicElapsed = 0.0;
                    Decay(entry, dt);
                    continue;
                }

                const double untilTick = kPeriodicSeconds - entry.periodicElapsed;
                if (dt < untilTick) {
                    entry.periodicElapsed += dt;
                    Decay(entry, dt);
                    continue;
                }
                const double afterFirstTick = dt - untilTick;
                entry.periodicElapsed = std::fmod(afterFirstTick, kPeriodicSeconds);
                if (IsGainBlocked(entry)) {
                    Decay(entry, dt);
                    continue;
                }

                // Decay before the first tick. Subsequent ticks are closer together
                // than the decay grace, even when several ticks are batched.
                Decay(entry, untilTick);
                Credit(entry, (1.0 + std::floor(afterFirstTick / kPeriodicSeconds)) * amount);
                Decay(entry, entry.periodicElapsed);
            }
        }

        // A zero skill ID broadcasts a gear event to all eligible skills. A zero
        // enemy ID represents a non-targeted event and has no per-enemy cooldown.
        [[nodiscard]] std::size_t Gain(const StatSnapshot& stats, std::uint64_t gemInstanceId,
            double amount, std::uint32_t enemyId = 0, GlorySource source = GlorySource::Skill)
        {
            Refresh(stats);
            if (!(amount > 0.0) || !std::isfinite(amount)) return 0;
            std::size_t recipients = 0;
            const auto action = static_cast<std::uint64_t>(source) << 32 | enemyId;
            for (auto& entry : entries_) {
                if (!entry.id || (gemInstanceId && entry.id != gemInstanceId) || IsGainBlocked(entry)) continue;
                if (enemyId && !entry.enemyCooldowns.try_emplace(action, kEnemyCooldownSeconds).second) continue;
                Credit(entry, amount);
                ++recipients;
            }
            return recipients;
        }

        [[nodiscard]] bool TrySpend(const StatSnapshot& stats, std::uint64_t gemInstanceId)
        {
            Refresh(stats);
            if (!gemInstanceId) return false;
            const auto entry = std::ranges::find(entries_, gemInstanceId, &Entry::id);
            if (entry == entries_.end() || entry->current < entry->cost) return false;
            entry->current -= entry->cost;
            return true;
        }

        // The caller reports whether any effects from this gem instance are
        // still active, including after the gem is moved or removed.
        void SetActive(const StatSnapshot& stats, std::uint64_t gemInstanceId, bool active, bool isBanner = false)
        {
            Refresh(stats);
            if (!gemInstanceId) return;
            if (!active) {
                activeSkills_.erase(gemInstanceId);
                return;
            }
            const auto entry = std::ranges::find(entries_, gemInstanceId, &Entry::id);
            if (entry != entries_.end())
                activeSkills_.insert_or_assign(gemInstanceId, ActiveSkill{ entry->skill, isBanner });
        }

        [[nodiscard]] double Current(std::uint64_t id) const noexcept
        {
            const auto it = std::ranges::find(entries_, id, &Entry::id);
            return id != 0 && it != entries_.end() ? it->current : 0.0;
        }

    private:
        static constexpr double kPeriodicSeconds = 2.0;
        static constexpr double kEnemyCooldownSeconds = 0.5;
        static constexpr double kDecayGraceSeconds = 15.0;
        static constexpr double kDecayPerSecond = 2.0;

        struct Entry
        {
            std::uint64_t id{};
            std::string skill;
            double cost{}, current{}, periodicElapsed{}, sinceGain{};
            std::unordered_map<std::uint64_t, double> enemyCooldowns;  // source and enemy → seconds left
        };

        struct ActiveSkill
        {
            std::string skill;
            bool banner = false;
        };

        void Refresh(const StatSnapshot& stats)
        {
            if (!stats.passiveAilments.choiceRules) {
                *this = {};
                return;
            }
            std::array<Entry, kSkillSlotCount> next{};
            std::size_t count = 0;
            for (const auto& skill : stats.slotStats) {
                const auto id = skill.gemInstanceId;
                if (!id || !(skill.gloryCost > 0.0) || !std::isfinite(skill.gloryCost) ||
                    std::ranges::find(next, id, &Entry::id) != next.end()) continue;
                auto& entry = next[count++];
                const auto old = std::ranges::find(entries_, id, &Entry::id);
                if (old != entries_.end() && old->skill == skill.gemId) {
                    entry = std::move(*old);
                } else {
                    entry.id = id;
                    entry.skill = skill.gemId;
                }
                entry.cost = skill.gloryCost;
                entry.current = std::min(entry.current, entry.cost);
            }
            entries_ = std::move(next);
        }

        [[nodiscard]] bool IsGainBlocked(const Entry& entry) const
        {
            return std::ranges::any_of(activeSkills_, [&](const auto& active) {
                const auto& [id, skill] = active;
                return !skill.banner && (id == entry.id || (!entry.skill.empty() && entry.skill == skill.skill));
            });
        }

        static void Credit(Entry& entry, double amount) noexcept
        {
            // A valid generation event keeps a full balance from decaying.
            entry.current = std::min(entry.cost, entry.current + amount);
            entry.sinceGain = 0.0;
        }

        static void Decay(Entry& entry, double elapsed) noexcept
        {
            const double graceRemaining = kDecayGraceSeconds - entry.sinceGain;
            entry.current = std::max(0.0, entry.current - std::max(0.0, elapsed - graceRemaining) * kDecayPerSecond);
            entry.sinceGain = std::min(kDecayGraceSeconds, entry.sinceGain + elapsed);
        }

        std::array<Entry, kSkillSlotCount> entries_{};
        std::unordered_map<std::uint64_t, ActiveSkill> activeSkills_;
    };
}
