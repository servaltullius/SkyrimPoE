#pragma once

#include <map>
#include <string>
#include <string_view>

namespace SkyrimPoE::Core
{
    struct PassiveStatTotals;

    // The same 1.0 ownership rule applies to nearby allies, damage and Soul Offering.
    [[nodiscard]] constexpr bool IsOwnedMinion(bool summoned, bool reanimated, bool controlledByPlayer) noexcept
    {
        return controlledByPlayer && (summoned || reanimated);
    }

    // Only discrete changes cross the stat layer. Clocks remain in the runtime that owns the event.
    struct AllyObservations
    {
        unsigned nearbyMinions{};
        unsigned gloryUses{};
        double gloryConsumed{};
        bool usedGloryWithin20s{}, hidden{}, usedMarkRecently{}, hitRecently{};
        bool operator==(const AllyObservations&) const = default;
    };

    struct AllyPassives
    {
        double minionDamageIncPct{}, companionDamageIncPct{};
        double minionDamageOnRecentHitPct{}, companionDamageVsImmobilisedPct{};
        double attackPerMinionPct{};
        double bannerDurationIncPct{}, bannerAreaIncPct{}, bannerLingerSeconds{};
        double bannerLifePct{}, bannerManaPct{}, bannerCleanse{}, bannerRefundPct{};
        double markDurationIncPct{}, markManaEfficiencyPct{}, markMovementPct{}, offeringDurationIncPct{};
        double stealthManaRegenPct{}, stealthMovementPct{}, stealthRechargeSeconds{}, warcryCleanse{};
        double gloryIncPct{}, bannerGloryIncPct{}, bannerGloryPerSecond{}, gloryPerRare{};
        double doubleGloryCapacity{}, keepGloryPct{}, attackPerGloryPct{}, penetrationPerUsePct{}, rageAfterGlory{};

        void Merge(const AllyPassives& other) noexcept;
        void Describe(std::map<std::string, double>& out) const;
        [[nodiscard]] bool UsesStealth() const noexcept;
        [[nodiscard]] bool UsesObservations() const noexcept;
    };

    [[nodiscard]] double BannerLingerRemaining(double current, double allowed, bool inside, double dt) noexcept;
    [[nodiscard]] bool ParseAllyPassive(std::string_view line, PassiveStatTotals& out, bool keystone);
    void ApplyAllyObservations(PassiveStatTotals& p, const AllyObservations& observations) noexcept;
    [[nodiscard]] double AllyDamageIncrease(const PassiveStatTotals& p, bool ownSummon, bool follower,
        bool inPresence, bool immobilised) noexcept;
}
