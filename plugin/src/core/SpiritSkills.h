#pragma once

#include "core/Types.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace SkyrimPoE::Core
{
    struct GemLevelData;

    // Each numeric source belongs to the single, paid reservation selected by StatEngine.
    // No runtime actor pointer is retained between hits.
    struct SpiritSkills
    {
        struct Remnant
        {
            std::uint64_t instance{};
            double mana{}, seconds{}, critInterval{}, killChancePct{};
            double extraChancePct{}, rangeIncPct{};
        } remnant;
        struct Plating
        {
            std::uint64_t instance{};
            unsigned maximum{};
            double seconds{}, armourMorePerStack{}, thornsMin{}, thornsMax{};
        } plating;
        struct Recovery
        {
            std::uint64_t instance{};
            double seconds{};
        } recovery;
        double rageEffectPct{}, lifeLossPerMinutePerRagePct{}, ragePerSecond{};
        double ailmentFactor{ 1.0 }, stunFactor{ 1.0 }, presenceRange{};
        double siphonExtraChancePct{}, siphonRangeIncPct{};
        double bannerDefences{ 1.0 }, bannerAilmentThreshold{ 1.0 }, bannerResistPct{};

        void Revise(std::string_view id, std::uint64_t instance, const GemLevelData& row, double auraIncPct);
        [[nodiscard]] double AdditionalThorns(unsigned n) const noexcept
        {
            return std::min(n, plating.maximum) * (plating.thornsMin + plating.thornsMax) * 0.5;
        }
        [[nodiscard]] double ArmourFactor(unsigned n) const noexcept
        {
            return 1.0 + std::min(n, plating.maximum) * plating.armourMorePerStack / 100.0;
        }
    };

    inline constexpr double kRagePreviewLossDelay = 4.0;
    inline constexpr double kRagePreviewLossPerSecond = 5.0;
    inline constexpr unsigned kPlatingLimit = 10;

    // Each fragment expires independently. At the limit a fresh fragment replaces
    // only the oldest one. Taking off the gem also clears fragments from that copy.
    class PlatingStacks
    {
    public:
        void Advance(double seconds, const SpiritSkills::Plating& source) noexcept;
        void Gain(const SpiritSkills::Plating& source, MonsterRarity rarity, bool unique) noexcept;
        [[nodiscard]] unsigned Count() const noexcept;
        [[nodiscard]] std::uint64_t Owner() const noexcept { return owner_; }

    private:
        std::uint64_t owner_{};
        std::array<double, kPlatingLimit> seconds_{};
    };

    // This gate belongs to one equipped skill. Additional hits of the same action
    // inherit its result. A warcry can grant the same boost, never another pair of echoes.
    // Key by instance, not by current slot. An unequip must not erase a running
    // interval. Reserve space for several full bars without allocating on a hit.
    class SkillIntervals
    {
    public:
        void Advance(double dt) noexcept;
        [[nodiscard]] double Remaining(std::uint64_t gem) const noexcept;
        [[nodiscard]] bool Begin(std::uint64_t gem, double seconds) noexcept;

    private:
        struct Entry { std::uint64_t gem{}; double seconds{}; };
        std::array<Entry, 4 * kSkillSlotCount> active_{};
        std::size_t size_{};
    };

    struct AncestralGate : SkillIntervals
    {
        [[nodiscard]] bool Take(std::uint64_t gem, double interval, bool warcry) noexcept
        {
            return gem && (warcry || Begin(gem, interval));
        }
    };

    struct ManaRemnantGate : SkillIntervals
    {
        // Blood Magic removes the mana pool, not the "collected a remnant" event.
        [[nodiscard]] static bool HasOwner(std::uint64_t gem, std::uint64_t active) noexcept
        {
            return gem && gem == active;
        }
        [[nodiscard]] static bool CanRestore(std::uint64_t gem, std::uint64_t active, bool bloodMagic) noexcept
        {
            return HasOwner(gem, active) && !bloodMagic;
        }
        [[nodiscard]] bool OnCritical(const SpiritSkills::Remnant& rule, bool elemental) noexcept;
        [[nodiscard]] static bool OnKill(const SpiritSkills::Remnant& rule, bool elemental, double rollPct) noexcept;
    };

    // Local support modifiers are stored on the drop, so changing skill between
    // creation and pickup never transfers the support to an unrelated remnant.
    [[nodiscard]] inline unsigned RemnantCount(double global, double local, double roll) noexcept
    {
        return 1u + static_cast<unsigned>(roll >= 0.0 && roll < std::clamp(global + local, 0.0, 100.0));
    }
    [[nodiscard]] inline double RemnantReach(double metre, double global, double local) noexcept
    {
        return metre * std::max(0.0, 1.0 + (global + local) * 0.01);
    }
}
