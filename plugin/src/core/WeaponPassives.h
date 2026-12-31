#pragma once

#include "core/NativeHitOrder.h"
#include "core/Types.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>

namespace SkyrimPoE::Core
{
    struct PassiveStatTotals;
    struct TargetAilmentHitDamage;

    // A delayed hit can reach a different victim. Carry only the 2 m melee
    // increase, computed on each damage type before target-specific bonuses.
    struct MeleeDistanceDamage
    {
        DamageTypeValues normal{}, opening{};
        double withinMetres{};
        [[nodiscard]] static MeleeDistanceDamage From(const TargetAilmentHitDamage& hit) noexcept;
        [[nodiscard]] bool Active() const noexcept { return withinMetres > 0.0; }
        // For a close victim the delta includes opening damage, summed before
        // clamping. A distant victim retains the existing opening calculation.
        [[nodiscard]] bool Apply(DamagePacket& packet, double metres, bool openingBlow) const noexcept;
    };

    // Keep even failed rolls and consumed handles reserved. Otherwise another
    // cast in the same engine update can take the same missile a second time.
    class NativeSpellForks
    {
    public:
        bool Claim(std::uint32_t handle, float age, bool sameCaster, bool enabled);
        bool Take(std::uint32_t handle) noexcept;
        void Clear() noexcept { shots_.clear(); }

    private:
        struct Shot { std::uint32_t handle; bool enabled; };
        std::deque<Shot> shots_;
    };

    // One per hand and accepted strike. A queued splash still needs the rest of
    // the swing's direct targets, including Precision contacts in later frames.
    class StrikeSplash
    {
    public:
        explicit StrikeSplash(std::uint64_t generation) noexcept : generation_(generation) {}
        StrikeSplash(std::uint64_t generation, bool mayEcho) :
            generation_(generation), order_(mayEcho ? NativeHitOrder::Track() : NativeHitOrder{}) {}

        // A native strike does not need a sword skill. Its direct hits can be
        // delivered by either hand, even if the swing originates off-thread.
        [[nodiscard]] const NativeHitOrder& Order() const noexcept { return order_; }

        bool Observe(std::uint32_t actor, std::uint64_t generation)
        {
            if (!actor || generation != generation_ || finished_) return false;
            excluded_.insert(actor);
            if (primary_) return false;
            primary_ = actor;
            return true;
        }
        bool Queue(std::uint32_t actor, std::uint64_t generation) noexcept
        {
            if (!actor || actor != primary_ || generation != generation_ || queued_) return false;
            queued_ = true;
            return true;
        }
        bool Finish(bool stillSwinging) noexcept
        {
            if (!queued_ || finished_ || stillSwinging) return false;
            finished_ = true;
            return true;
        }
        bool TakeSecondary(std::uint32_t actor)
        {
            return finished_ && actor && excluded_.insert(actor).second;
        }

    private:
        std::unordered_set<std::uint32_t> excluded_;
        std::uint64_t generation_{};
        std::uint32_t primary_{};
        bool queued_{}, finished_{};
        NativeHitOrder order_;
    };

    // 0.5 records the attempt. For a 1.0 non-instant spell only the delivery
    // result can distinguish a cast from an engine launch with no projectile.
    [[nodiscard]] constexpr bool DeferProxySpellRecord(bool choiceRules, double castSeconds) noexcept
    {
        return choiceRules && castSeconds > 0.0;
    }

    // Direct player actions only. Conditional rows are folded into the current
    // snapshot by PassiveStatTotals, so a missile keeps its launch-time rolls.
    struct WeaponPassives
    {
        double strikeSplash{}, ancestralEverySecond{}, directionalAftershocks{};
        double slamAreaPct{}, ancestralAreaPct{}, ancestralDamagePct{};
        double swordRangeMetres{}, twoHandRangeMetres{}, strikeRangeMetres{};
        double forkChancePct{}, cascadeChancePct{}, extraRepeatChancePct{}, sealFrequencyPct{};
        double frenzyDoubleChancePct{}, frenzyFirePct{}, frenzyColdPct{}, frenzyLightningPct{};
        double spellBaseCritPct{}, frenzyRageSource{}, meleeHitIncPct{};

        struct Repeats { bool echo{}, repeat{}; };
        template <typename Roll>
        [[nodiscard]] Repeats RollRepeats(bool cascadable, bool repeatable, Roll&& roll) const
        {
            return { cascadable && cascadeChancePct > 0 && roll() < cascadeChancePct,
                repeatable && extraRepeatChancePct > 0 && roll() < extraRepeatChancePct };
        }

        void Merge(const WeaponPassives& source);
        void Describe(std::map<std::string, double>& out) const;
        [[nodiscard]] double SpellBaseCrit(double base) const noexcept
        {
            return spellBaseCritPct > 0.0 ? spellBaseCritPct : base;
        }
        [[nodiscard]] double SealInterval(double base) const noexcept
        {
            return base / std::max(0.1, 1.0 + sealFrequencyPct / 100.0);
        }
        [[nodiscard]] double AddedRange(bool sword, bool twoHandMelee) const noexcept
        {
            return strikeRangeMetres + (sword ? swordRangeMetres : 0) + (twoHandMelee ? twoHandRangeMetres : 0);
        }
        [[nodiscard]] double StrikeSplashMultiplier(bool linkedStrike, unsigned reckoning) const noexcept
        {
            if (reckoning) return 1.0;
            return linkedStrike && strikeSplash > 0.0 ? 0.5 : 0.0;
        }
        [[nodiscard]] double SlamArea(bool ancestral) const noexcept
        {
            return slamAreaPct + (ancestral ? ancestralAreaPct : 0);
        }
    };

    [[nodiscard]] bool ParseWeaponPassive(std::string_view line, PassiveStatTotals& out, bool keystone);

    // Count activations once, before per-target processing. Missing an enemy
    // counts as a use, but an unaffordable skill and its follow-ups do not.
    struct SlamSequence
    {
        struct Result { bool ancestral{}, aftershocks{}; };
        std::uint64_t generation{};
        unsigned boost{}, wave{};

        // Native and gem slams share one Fist of War interval across weapon swaps.
        // Reset on world reset. Clearing passive counters must not refresh it.
        static bool TryBoost(std::optional<double>& last, double now, double interval) noexcept
        {
            if (!(interval > 0.0) || (last && now - *last < interval)) return false;
            last = now;
            return true;
        }

        Result Use(const WeaponPassives& p, std::uint64_t current, bool eligible, bool fissure = false) noexcept
        {
            if (generation != current) *this = {current};
            if (!p.ancestralEverySecond) boost = 0;
            if (!p.directionalAftershocks) wave = 0;
            if (!eligible) return {};
            return { p.ancestralEverySecond && (boost = (boost + 1) % 2) == 0,
                p.directionalAftershocks && !fissure && (wave = (wave + 1) % 3) == 0 };
        }
    };

    // Fire may launch more than one projectile. Only a successful primary
    // launch consumes this token. Never use the probe's optional session ID.
    struct DirectShotToken
    {
        bool eligible{}, sent{};
        bool Claim(bool launchedArrow, bool sameSource, bool current) noexcept
        {
            if (!eligible || sent || !launchedArrow || !sameSource || !current) return false;
            sent = true;
            return true;
        }
    };
}
