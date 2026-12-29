#pragma once

#include "core/AllyPassives.h"
#include "core/Charges.h"
#include "core/Types.h"

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <compare>
#include <cstdint>
#include <limits>
#include <map>
#include <deque>
#include <string>

namespace SkyrimPoE::Core
{
    enum class PassiveCondition : std::uint8_t
    {
        Kill, Hit, IncomingHit, Crit, NonCrit, MeleeHit, StunEnemy, Stunned, Trigger,
        IgniteEnemy, ShockEnemy, ChillEnemy, Attacked, Cast, ShieldBlock, RechargeStart, PinEnemy, Block,
        ConsumedEndurance, ConsumedFrenzy, ConsumedPower, GainedPower, Deflect, CollectedRemnant, KilledBleeding, TwoHandStun, InflictedDamaging, ConsumedInfusion, ProjectileAttackHit, EventCount,
        FullLife, LowLife, FullMana, LowMana, FullEs, HasEs, Bleeding, Shocked, Ignited,
        Chilled, Frozen, Sprinting, Shield, Channel, LowEs, DamagingAilment, Herald, ArcaneSurge, Onslaught, DualWield, Companion, Ally, RareNearby, SingleRareNearby, Surrounded, Leeching, LeechingLife,
        TargetLow, TargetFull, TargetRare, TargetUnique, TargetChilled, TargetShocked, TargetIgnited, TargetFrozen, TargetBleeding,
        TargetPoisoned, TargetDistance, TargetHeavyStunned, TargetBlinded, TargetDazed, TargetHindered, TargetMaimed, TargetPinned, TargetIncision, TargetImmobilised, TargetUndead, TargetDemon, TargetHumanoid, TargetBeast,
        TargetFullyBroken, TargetOpeningBlow, PerStrength, PerDexterity, PerIntelligence, PerLowestAttribute, PerMaxMana, PerMaxLife, PerCurrentLife, DifferentSpells, DifferentNonInstantSpells, RecentIgnitedEnemies, RecentFrozenEnemies, RecentBlocks, RecentStuns, RecentIncomingHits, RecentEnduranceConsumed, RecentPinnedEnemies, BlindedNearby, RecentKills, PerRage, Count
    };

    enum class DistanceFilter : std::uint8_t { None, Within, Further };
    struct PassivePredicate
    {
        PassiveCondition kind;
        double threshold = 0;  // 사건의 시간 창(초) 또는 비례 스탯의 단위
        bool negate = false;
        DistanceFilter distance{};
        auto operator<=>(const PassivePredicate&) const = default;
    };

    using PassiveFlags = std::bitset<static_cast<std::size_t>(PassiveCondition::Count)>;
    [[nodiscard]] inline bool IsOpening(const PassiveFlags& flags) noexcept
    {
        return flags[static_cast<std::size_t>(PassiveCondition::TargetOpeningBlow)];
    }
    struct PassiveObservations
    {
        PassiveFlags flags;
        double targetDistanceMetres = std::numeric_limits<double>::quiet_NaN();
        double currentLife = 0;
        AllyObservations allies{};
        unsigned differentSpells = 0;
        unsigned nonInstantSpells = 0, ignitedEnemies = 0, frozenEnemies = 0;
        unsigned recentStuns = 0, recentHits = 0;
        unsigned recentBlocks = 0;
        unsigned recentEnduranceConsumed = 0;
        unsigned pinnedEnemies = 0, blindedEnemies = 0, recentKills = 0;
        std::array<double, static_cast<std::size_t>(PassiveCondition::EventCount)> ages;
        PassiveObservations() { ages.fill(std::numeric_limits<double>::infinity()); }

        bool Matches(PassivePredicate predicate) const noexcept
        {
            const auto index = static_cast<std::size_t>(predicate.kind);
            bool active = index < ages.size() ? ages[index] < predicate.threshold : flags[index];
            if (predicate.distance == DistanceFilter::Within) active &= targetDistanceMetres <= predicate.threshold;
            if (predicate.distance == DistanceFilter::Further) active &= targetDistanceMetres > predicate.threshold;
            return active != predicate.negate;
        }
        double PlayerStacks(PassivePredicate predicate) const noexcept
        {
            if (predicate.kind == PassiveCondition::PerCurrentLife)
                return std::floor(currentLife / predicate.threshold);
            if (predicate.kind == PassiveCondition::RecentStuns) return recentStuns;
            if (predicate.kind == PassiveCondition::RecentIncomingHits) return std::min<double>(recentHits, predicate.threshold);
            if (predicate.kind == PassiveCondition::RecentBlocks) return recentBlocks;
            if (predicate.kind == PassiveCondition::RecentEnduranceConsumed) return recentEnduranceConsumed;
            if (predicate.kind == PassiveCondition::RecentPinnedEnemies) return pinnedEnemies;
            if (predicate.kind == PassiveCondition::BlindedNearby) return blindedEnemies;
            if (predicate.kind == PassiveCondition::RecentKills) return std::min<double>(recentKills, predicate.threshold);
            if (predicate.kind == PassiveCondition::DifferentSpells) return differentSpells;
            if (predicate.kind == PassiveCondition::DifferentNonInstantSpells) return nonInstantSpells;
            if (predicate.kind == PassiveCondition::RecentIgnitedEnemies) return std::min(10u, ignitedEnemies);
            if (predicate.kind == PassiveCondition::RecentFrozenEnemies) return std::min(5u, frozenEnemies);
            return predicate.kind < PassiveCondition::TargetLow && Matches(predicate) ? 1.0 : 0.0;
        }
        void Set(PassiveCondition kind, bool active) { flags.set(static_cast<std::size_t>(kind), active); }
    };

    // PoB 0.23.1 Data/Misc.lua (base_presence_radius, BaseRequiredEnemiesToBeConsideredSurrounded)
    // and Modules/Data.lua (SurroundedRadiusBase). Radius is in tenths of a metre.
    inline constexpr double kPresenceRadiusBase = 40.0;
    inline constexpr double kSurroundedRadiusBase = 30.0;
    inline constexpr unsigned kSurroundedMinimum = 5;
    // PoB Modules/Data.lua LowPoolThreshold. Game KeywordPopups Recently defines a four-second window.
    inline constexpr double kLowPoolFraction = 0.35;
    inline constexpr double kBlockCountWindow = 10.0;
    inline constexpr double kDifferentSpellWindow = 8.0;
    inline constexpr double kPinnedEnemyWindow = 8.0;
    inline constexpr double kRecentlySeconds = 4.0;
    inline constexpr double kPainAttunementSeconds = 8.0;
    // PoB CalcDefence.lua (Arcane Surge), CalcPerform.lua (Onslaught), and the base buff durations.
    inline constexpr double kArcaneSurgeCastSpeedPct = 15.0;
    inline constexpr double kArcaneSurgeRegenPct = 20.0;
    inline constexpr double kArcaneSurgeSeconds = 4.0;
    inline constexpr double kOnslaughtSkillSpeedPct = 20.0;
    inline constexpr double kOnslaughtMovementSpeedPct = 10.0;
    inline constexpr double kOnslaughtSeconds = 4.0;
    class PassiveEventHistory
    {
    public:
        struct Deflection
        {
            bool deflected;
            bool grantFrenzy;
        };

        // #25284. Only an actual deflection resets the four-second window.
        // Call once per hit after evasion/block, never for recurring damage.
        [[nodiscard]] Deflection ResolveDeflection(bool natural, bool feint) noexcept
        {
            auto& age = observations_.ages[static_cast<std::size_t>(PassiveCondition::Deflect)];
            const bool first = feint && age >= kRecentlySeconds;
            if (first || natural) age = 0.0;
            return { first || natural, first };
        }

        // A proxy cast runs after the frame delta was sampled but before Advance.
        // Only the newest power consumption matters for this time window.
        void RecordProxyPowerConsumption() noexcept { proxyPowerConsumed_ = true; }

        void Record(PassiveCondition event)
        {
            observations_.ages[static_cast<std::size_t>(event)] = 0;
            if (event == PassiveCondition::IncomingHit) hitTimes_.push_back(now_);
            if (event == PassiveCondition::Kill) killTimes_.push_back(now_);
            if (event == PassiveCondition::Stunned) stunTimes_.push_back(now_);
            if (event == PassiveCondition::ConsumedEndurance) enduranceTimes_.push_back(now_);
        }
        void RecordPin(std::uint32_t actor)
        {
            Record(PassiveCondition::PinEnemy);
            pinTimes_[actor] = now_;
        }
        void RecordStormAilments(std::uint32_t actor, bool ignite, bool freeze)
        {
            if (ignite) igniteTimes_[actor] = now_;
            if (freeze) freezeTimes_[actor] = now_;
        }
        void RecordSpell(std::string id, bool nonInstant = false)
        {
            Record(PassiveCondition::Cast);
            if (nonInstant) nonInstantTimes_[id] = now_;
            castTimes_[std::move(id)] = now_;
        }
        void RecordIncomingHit(bool grantsPainAttunement)
        {
            Record(PassiveCondition::IncomingHit);
            // A qualifying hit refreshes one window. Healing or a later ordinary hit does not end it.
            if (grantsPainAttunement) painAttunementRemaining_ = kPainAttunementSeconds;
        }
        [[nodiscard]] bool PainAttunementActive() const noexcept { return painAttunementRemaining_ > 0.0; }
        void RecordBlock(bool shieldRaised)
        {
            Record(PassiveCondition::Block);
            if (shieldRaised) Record(PassiveCondition::ShieldBlock);
            blockTimes_.push_back(now_);
        }
        void GrantArcaneSurge() noexcept { arcaneSurgeRemaining_ = kArcaneSurgeSeconds; }
        void GrantOnslaught() noexcept { onslaughtRemaining_ = kOnslaughtSeconds; }
        PassiveObservations Advance(double seconds, double buffExpirySlowerPct = 0.0, bool keepPainAttunement = true,
            const PerCharge<unsigned>& consumed = {})
        {
            now_ += seconds;
            painAttunementRemaining_ = keepPainAttunement ? std::max(0.0, painAttunementRemaining_ - seconds) : 0.0;
            const double buffElapsed = seconds * std::max(0.0, 1.0 - buffExpirySlowerPct / 100.0);
            arcaneSurgeRemaining_ = std::max(0.0, arcaneSurgeRemaining_ - buffElapsed);
            onslaughtRemaining_ = std::max(0.0, onslaughtRemaining_ - buffElapsed);
            observations_.Set(PassiveCondition::ArcaneSurge, arcaneSurgeRemaining_ > 0.0);
            observations_.Set(PassiveCondition::Onslaught, onslaughtRemaining_ > 0.0);
            for (auto& age : observations_.ages) age += seconds;
            if (proxyPowerConsumed_) {
                Record(PassiveCondition::ConsumedPower);
                proxyPowerConsumed_ = false;
            }
            // 이번 갱신 끝에 소모한 충전은 나이 0으로 같은 갱신의 관측값에 포함한다.
            using PC = PassiveCondition;
            constexpr PerCharge<PC> events{ PC::ConsumedEndurance, PC::ConsumedFrenzy, PC::ConsumedPower };
            for (std::size_t i = 0; i < consumed.size(); ++i)
                for (unsigned n = 0; n < consumed[i]; ++n) Record(events[i]);

            std::erase_if(castTimes_, [&](const auto& cast) { return now_ - cast.second >= kDifferentSpellWindow; });
            std::erase_if(pinTimes_, [&](const auto& pin) { return now_ - pin.second >= kPinnedEnemyWindow; });
            while (!killTimes_.empty() && now_ - killTimes_.front() >= kRecentlySeconds) killTimes_.pop_front();
            const auto expired = [this](const auto& entry) { return now_ - entry.second >= 8.0; };
            std::erase_if(igniteTimes_, expired);
            std::erase_if(freezeTimes_, expired);
            std::erase_if(nonInstantTimes_, expired);
            observations_.nonInstantSpells = static_cast<unsigned>(nonInstantTimes_.size());
            observations_.ignitedEnemies = static_cast<unsigned>(igniteTimes_.size());
            observations_.frozenEnemies = static_cast<unsigned>(freezeTimes_.size());
            observations_.pinnedEnemies = static_cast<unsigned>(pinTimes_.size());
            observations_.recentKills = static_cast<unsigned>(killTimes_.size());
            while (!blockTimes_.empty() && now_ - blockTimes_.front() >= kBlockCountWindow) blockTimes_.pop_front();
            while (!stunTimes_.empty() && now_ - stunTimes_.front() >= kRecentlySeconds) stunTimes_.pop_front();
            while (!hitTimes_.empty() && now_ - hitTimes_.front() >= kRecentlySeconds) hitTimes_.pop_front();
            while (!enduranceTimes_.empty() && now_ - enduranceTimes_.front() >= kRecentlySeconds) enduranceTimes_.pop_front();
            observations_.recentEnduranceConsumed = static_cast<unsigned>(enduranceTimes_.size());
            observations_.recentStuns = static_cast<unsigned>(stunTimes_.size());
            observations_.recentHits = static_cast<unsigned>(hitTimes_.size());
            observations_.differentSpells = static_cast<unsigned>(castTimes_.size());
            observations_.recentBlocks = static_cast<unsigned>(blockTimes_.size());
            return observations_;
        }
    private:
        double now_ = 0;
        double arcaneSurgeRemaining_ = 0.0;
        double onslaughtRemaining_ = 0.0;
        double painAttunementRemaining_ = 0.0;
        bool proxyPowerConsumed_ = false;
        PassiveObservations observations_;
        std::map<std::string, double> castTimes_;
        std::map<std::string, double> nonInstantTimes_;
        std::map<std::uint32_t, double> pinTimes_, igniteTimes_, freezeTimes_;
        std::deque<double> killTimes_;
        std::deque<double> blockTimes_, stunTimes_, hitTimes_, enduranceTimes_;
    };

    [[nodiscard]] inline bool AtOrBelowFraction(double current, double maximum, double fraction) noexcept
    {
        // Compare ratios so an inclusive boundary such as 63/180 is not rounded down by multiplication.
        return maximum > 0 ? current / maximum <= fraction : current <= maximum * fraction;
    }

    inline void SetResourceConditions(PassiveObservations& obs, double mana, double maxMana, bool bloodMagic,
        double es, double maxEs)
    {
        using enum PassiveCondition;
        obs.Set(FullMana, maxMana > 0 && mana >= maxMana && !bloodMagic);
        obs.Set(LowMana, bloodMagic || AtOrBelowFraction(mana, maxMana, kLowPoolFraction));
        obs.Set(LowEs, maxEs > 0 && AtOrBelowFraction(es, maxEs, kLowPoolFraction));
        obs.Set(FullEs, maxEs > 0 && es >= maxEs);
        obs.Set(HasEs, es > 0);
    }

    struct NearbyPassives
    {
        double presenceRadius;
        double surroundedRadius;
        unsigned hostiles = 0, surroundingEnemies = 0;
        bool companion = false, ally = false, rareEnemy = false;
        unsigned rareEnemies = 0;

        void ObserveAlly(double distance, bool follower, bool summon)
        {
            if (distance <= presenceRadius) {
                companion |= follower && !summon;
                ally |= follower || summon;
            }
        }
        void ObserveEnemy(double distance, bool rare)
        {
            if (distance > std::max(presenceRadius, surroundedRadius)) return;
            ++hostiles;
            surroundingEnemies += distance <= surroundedRadius;
            if (rare && distance <= presenceRadius) {
                rareEnemy = true;
                ++rareEnemies;
            }
        }
        void Apply(PassiveObservations& obs) const
        {
            using enum PassiveCondition;
            obs.Set(Companion, companion);
            obs.Set(Ally, ally);
            obs.Set(RareNearby, rareEnemy);
            obs.Set(SingleRareNearby, rareEnemies == 1);
            obs.Set(Surrounded, surroundingEnemies >= kSurroundedMinimum);
        }
    };

    // 1.0 KeywordPopups.OpeningBlow. Evaluate each hit before life loss, including the boundary.
    // Bosses and dragons use the unique threshold even if also promoted to magic or rare.
    [[nodiscard]] inline bool IsOpeningBlow(double current, double maximum, MonsterRarity rarity, bool bossOrDragon) noexcept
    {
        if (!(maximum > 0.0) || !std::isfinite(maximum) || !std::isfinite(current)) return false;
        const int percent = bossOrDragon ? 95 : rarity == MonsterRarity::Rare ? 90 : rarity == MonsterRarity::Magic ? 80 : 65;
        return current * 100.0 >= maximum * percent;
    }

    inline PassiveFlags TargetLifeFlags(double current, double maximum, double lowFraction)
    {
        PassiveObservations obs;
        obs.Set(PassiveCondition::TargetLow, maximum > 0 && AtOrBelowFraction(current, maximum, lowFraction));
        obs.Set(PassiveCondition::TargetFull, maximum > 0 && current >= maximum);
        return obs.flags;
    }

    // PoB CalcPerform.calcBuffRadius floors in tenths of a metre, after scaling the area.
    inline double PassiveRadius(double baseDecimetres, double areaPercent, double unitsPerDecimetre)
    {
        return std::floor(baseDecimetres * std::sqrt(std::max(0.0, 1.0 + areaPercent / 100.0))) *
            unitsPerDecimetre;
    }
}
