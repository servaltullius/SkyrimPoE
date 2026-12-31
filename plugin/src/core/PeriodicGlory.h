#pragma once

#include "core/PowerSkills.h"
#include "core/StatEngine.h"

#include <deque>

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
        [[nodiscard]] static double Capacity(const StatSnapshot& stats, double cost) noexcept
        {
            const auto& p = stats.passiveAilments;
            return p.choiceRules && p.allies.doubleGloryCapacity > 0.0 ? 2.0 * cost : cost;
        }

        void Advance(const StatSnapshot& stats, double dt, unsigned rareNearby = 0)
        {
            Refresh(stats);
            if (!(dt > 0.0) || !std::isfinite(dt)) return;
            rageRemaining_ = std::max(0.0, rageRemaining_ - dt);
            for (auto& use : uses_) use.remaining -= dt;
            while (!uses_.empty() && uses_.front().remaining <= 0.0) uses_.pop_front();

            const auto& a = stats.passiveAilments.allies;
            for (auto& entry : entries_) {
                if (!entry.id) continue;
                std::erase_if(entry.enemyCooldowns, [dt](const auto& enemy) { return enemy.second <= dt; });
                for (auto& [enemy, remaining] : entry.enemyCooldowns) remaining -= dt;

                // Keep the three clocks independent. For a batched update the largest gap between
                // credits is 2 s, below the decay grace. Only the two outer intervals can decay.
                double first = dt, sinceLast = dt, total = 0.0;
                const auto tick = [&](double& elapsed, double period, double amount) {
                    if (!(amount > 0.0) || !std::isfinite(amount)) { elapsed = 0.0; return; }
                    const double until = period - elapsed;
                    if (dt < until) { elapsed += dt; return; }
                    elapsed = std::fmod(dt - until, period);
                    first = std::min(first, until);
                    sinceLast = std::min(sinceLast, elapsed);
                    total += amount * (1.0 + std::floor((dt - until) / period));
                };
                tick(entry.periodicElapsed, kPeriodicSeconds, stats.passiveAilments.periodicGlory);
                tick(entry.nearbyElapsed, kPeriodicSeconds, rareNearby * a.gloryPerRare);
                tick(entry.bannerElapsed, 1.0, entry.banner ? a.bannerGloryPerSecond : 0.0);
                if (!(total > 0.0) || IsGainBlocked(entry)) {
                    Decay(entry, dt);
                    continue;
                }
                Decay(entry, first);
                Credit(entry, total * GenerationMultiplier(stats, entry.banner));
                Decay(entry, sinceLast);
            }
        }

        void Observe(AllyObservations& obs) const noexcept
        {
            obs.usedGloryWithin20s = rageRemaining_ > 0.0;
            obs.gloryUses = static_cast<unsigned>(uses_.size());
            obs.gloryConsumed = 0.0;
            for (const auto& use : uses_) obs.gloryConsumed += use.spent;
        }

        // A zero skill ID broadcasts a gear event to all eligible skills. A zero
        // enemy ID represents a non-targeted event and has no per-enemy cooldown.
        [[nodiscard]] std::size_t Gain(const StatSnapshot& stats, std::uint64_t gemInstanceId,
            double amount, std::uint32_t enemyId = 0, GlorySource source = GlorySource::Skill,
            const StatSnapshot* atEvent = nullptr)
        {
            // A delayed hit carries its launch modifiers, never an old inventory, cap or passive timer.
            Refresh(stats);
            if (!(amount > 0.0) || !std::isfinite(amount)) return 0;
            std::size_t recipients = 0;
            const auto action = static_cast<std::uint64_t>(source) << 32 | enemyId;
            for (auto& entry : entries_) {
                if (!entry.id || (gemInstanceId && entry.id != gemInstanceId) || IsGainBlocked(entry)) continue;
                if (enemyId && !entry.enemyCooldowns.try_emplace(action, kEnemyCooldownSeconds).second) continue;
                Credit(entry, amount * GenerationMultiplier(atEvent ? *atEvent : stats, entry.banner));
                ++recipients;
            }
            return recipients;
        }

        [[nodiscard]] bool TrySpend(const StatSnapshot& stats, std::uint64_t gemInstanceId, double rollPct = 100.0,
            bool beginEffect = false, bool retainFortyPercent = false)
        {
            Refresh(stats);
            if (!gemInstanceId) return false;
            const auto entry = std::ranges::find(entries_, gemInstanceId, &Entry::id);
            if (entry == entries_.end() || entry->current < entry->cost) return false;
            const auto& a = stats.passiveAilments.allies;
            const double spent = rollPct >= 0.0 && rollPct < a.keepGloryPct ? 0.0 :
                entry->cost * (retainFortyPercent ? 0.60 : 1.0);
            entry->current -= spent;
            if (beginEffect) activeSkills_.insert_or_assign(gemInstanceId, ActiveSkill{ entry->skill, entry->banner });
            if (a.rageAfterGlory > 0.0) rageRemaining_ = 20.0;
            if (a.penetrationPerUsePct > 0.0 || a.attackPerGloryPct > 0.0)
                uses_.push_back({ 6.0, spent });
            return true;
        }

        // Expiry is a return of the original requirement, not a generation event.
        void RefundBanner(const StatSnapshot& stats, std::uint64_t id, double originalCost)
        {
            Refresh(stats);
            const double amount = originalCost * stats.passiveAilments.allies.bannerRefundPct / 100.0;
            if (!id || !(amount > 0.0) || !std::isfinite(amount)) return;
            const auto entry = std::ranges::find(entries_, id, &Entry::id);
            if (entry != entries_.end() && entry->banner) Credit(*entry, amount);
        }

        // The caller reports whether any effects from this gem instance are
        // still active, including after the gem is moved or removed.
        void SetActive(const StatSnapshot& stats, std::uint64_t gemInstanceId, bool active, bool isBanner = false)
        {
            Refresh(stats);
            if (!gemInstanceId) return;
            if (!active) {
                EndEffect(gemInstanceId);
                return;
            }
            const auto entry = std::ranges::find(entries_, gemInstanceId, &Entry::id);
            if (entry != entries_.end())
                activeSkills_.insert_or_assign(gemInstanceId, ActiveSkill{ entry->skill, isBanner });
        }

        // The launching snapshot may no longer be equipped. Ending a disk must not
        // use that snapshot to replace the current inventory or its Glory balances.
        void EndEffect(std::uint64_t gemInstanceId) { activeSkills_.erase(gemInstanceId); }

        // 지난번 뒤로 어떤 스킬이 한 번 더 쓸 수 있을 만큼 찼는가. 알리면 지운다.
        [[nodiscard]] bool TakeReady() noexcept { return std::exchange(ready_, false); }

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
            double cost{}, capacity{}, current{}, periodicElapsed{}, sinceGain{};
            double nearbyElapsed{}, bannerElapsed{};
            bool banner{};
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
            const auto& a = stats.passiveAilments.allies;
            if (!a.rageAfterGlory) rageRemaining_ = 0.0;
            if (!a.penetrationPerUsePct && !a.attackPerGloryPct) uses_.clear();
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
                entry.banner = PowerKindOf(skill.gemId) == PowerKind::Banner;
                entry.capacity = Capacity(stats, entry.cost);
                entry.current = std::min(entry.current, entry.capacity);
            }
            entries_ = std::move(next);
        }

        static double GenerationMultiplier(const StatSnapshot& stats, bool banner) noexcept
        {
            const auto& a = stats.passiveAilments.allies;
            return std::max(0.0, 1.0 + (a.gloryIncPct + stats.totemBonuses.gloryIncPct +
                (banner ? a.bannerGloryIncPct : 0.0)) / 100.0);
        }

        [[nodiscard]] bool IsGainBlocked(const Entry& entry) const
        {
            return std::ranges::any_of(activeSkills_, [&](const auto& active) {
                const auto& [id, skill] = active;
                return !skill.banner && (id == entry.id || (!entry.skill.empty() && entry.skill == skill.skill));
            });
        }

        void Credit(Entry& entry, double amount) noexcept
        {
            // A valid generation event keeps a full balance from decaying.
            const double uses = std::floor(entry.current / entry.cost);
            entry.current = std::min(entry.capacity, entry.current + amount);
            ready_ |= std::floor(entry.current / entry.cost) > uses;
            entry.sinceGain = 0.0;
        }

        static void Decay(Entry& entry, double elapsed) noexcept
        {
            const double graceRemaining = kDecayGraceSeconds - entry.sinceGain;
            entry.current = std::max(0.0, entry.current - std::max(0.0, elapsed - graceRemaining) * kDecayPerSecond);
            entry.sinceGain = std::min(kDecayGraceSeconds, entry.sinceGain + elapsed);
        }

        struct Use { double remaining, spent; };
        std::deque<Use> uses_;
        double rageRemaining_{};
        bool ready_{};
        std::array<Entry, kSkillSlotCount> entries_{};
        std::unordered_map<std::uint64_t, ActiveSkill> activeSkills_;
    };
}
