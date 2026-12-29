#pragma once

#include "core/Types.h"

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>

namespace SkyrimPoE::Core
{
    struct PassiveStatTotals;

    // These masks describe one node, not independent bonuses. Do not grant a
    // second stack if its magnitude penalty or cap was not understood.
    struct StormPassives
    {
        std::uint8_t chill{}, shock{}, poison{}, colour{};
        bool allChill{}, allShock{}, oldBleeds{}, moreBuildup{};
        bool mainOneHanded{}, offOneHanded{};
        std::uint8_t dominantSupportColour{};
        double incomingChillDurationRedPct{};
        double poisonDurationVsSlowed{}, firstPoisonMagnitude{}, poisonDurationPerRecent{};
        double igniteAgainstPoisoned{}, oneHandChance{}, beastDuration{};
        double jaggedDuration{}, jaggedMagnitude{}, jaggedBleedChance{}, jaggedTaken{}, frozenColdTaken{};
        double reapplyShock{}, spreadShock{};

        [[nodiscard]] bool HeavySnows() const noexcept { return chill == 7; }
        [[nodiscard]] bool StrikeTwice() const noexcept { return shock == 3; }
        [[nodiscard]] bool DoublePoison() const noexcept { return poison == 3; }
        [[nodiscard]] bool Immune(AilmentKind kind) const noexcept;
        [[nodiscard]] std::uint32_t ExtraPoisons(double bonus) const noexcept;
        void Merge(const StormPassives& other) noexcept;
        void Describe(std::map<std::string, double>& values) const;
    };

    bool ParseStormPassive(std::string_view line, PassiveStatTotals& out, bool keystone);
    bool ValidStormNode(std::span<const std::string> lines, bool keystone, std::uint32_t node = 0);
}
