#include "core/StormPassives.h"

#include "core/PassiveStatParser.h"
#include "core/RulesPack.h"

#include <algorithm>
#include <limits>
#include <memory>

namespace SkyrimPoE::Core
{
    namespace
    {
        using S = StormPassives;
        using PC = PassiveCondition;
        constexpr std::string_view allChill = "all damage from hits contributes to chill magnitude";
        constexpr std::string_view allShock = "all damage from hits contributes to shock chance";
        constexpr std::string_view jaggedLong = "40% increased jagged ground duration";
        constexpr std::string_view jaggedBleed = "20% chance for bleeding to be aggravated when inflicted against enemies on jagged ground";
        constexpr std::string_view poisonSlot = "targets can be affected by +1 of your poisons at the same time";
        constexpr std::string_view poisonShort = "20% reduced poison duration";
        constexpr std::string_view poisonWeak = "20% reduced magnitude of poison you inflict";
        constexpr std::string_view frozenTaken = "enemies frozen by you take 20% increased cold damage";
        constexpr std::string_view freezeShort = "20% reduced freeze duration on enemies";
        struct Part
        {
            std::string_view text;
            std::uint8_t S::* field;
            std::uint8_t bit;
        };
        constexpr Part parts[]{
            { "targets can be affected by two of your chills at the same time", &S::chill, 1 },
            { "your chills can slow targets by up to a maximum of 35%", &S::chill, 2 },
            { "25% less magnitude of chill you inflict", &S::chill, 4 },
            { "targets can be affected by two of your shocks at the same time", &S::shock, 1 },
            { "25% less magnitude of shock you inflict", &S::shock, 2 },
            { "double the number of your poisons that targets can be affected by at the same time", &S::poison, 1 },
            { "50% less poison duration", &S::poison, 2 },
            { "gain immunity to an elemental ailment if you have more socketed support gems of one colour than any other:", &S::colour, 1 },
            { "red: ignite", &S::colour, 2 },
            { "green: shock", &S::colour, 4 },
            { "blue: chill", &S::colour, 8 }
        };

        struct Scalar
        {
            std::string_view text;
            double S::* field;
            double value;
            const char* name;
        };
        constexpr Scalar scalars[]{
            { "40% increased duration of poisons you inflict against slowed enemies", &S::poisonDurationVsSlowed, 40, "poisonDurationVsSlowed" },
            { "60% increased magnitude of poison you inflict on targets that are not poisoned", &S::firstPoisonMagnitude, 60, "firstPoisonMagnitude" },
            { "10% increased poison duration for each poison you have inflicted recently, up to a maximum of 100%", &S::poisonDurationPerRecent, 10, "poisonDurationPerRecent" },
            { "35% increased magnitude of ignite against poisoned enemies", &S::igniteAgainstPoisoned, 35, "igniteAgainstPoisoned" },
            { "attacks with one-handed weapons have 15% increased chance to inflict ailments", &S::oneHandChance, 15, "oneHandChance" },
            { "10% increased duration of ailments on beasts", &S::beastDuration, 10, "beastDuration" },
            { "10% increased jagged ground duration", &S::jaggedDuration, 10, "jaggedDuration" },
            { "15% increased magnitude of jagged ground you create", &S::jaggedMagnitude, 15, "jaggedMagnitude" },
            { jaggedBleed, &S::jaggedBleedChance, 20, "jaggedBleedChance" },
            { "enemies in jagged ground you create take 10% increased damage", &S::jaggedTaken, 10, "jaggedTaken" },
            { frozenTaken, &S::frozenColdTaken, 20, "frozenColdTaken" },
            { "25% chance on consuming a shock on an enemy to reapply it", &S::reapplyShock, 25, "reapplyShock" },
            { "shocking hits have a 50% chance to also shock enemies in a 1.5 metre radius", &S::spreadShock, 50, "spreadShock" }
        };

        bool ParsePart(std::string_view line, S& s)
        {
            for (const auto& part : parts) {
                if (line != part.text) continue;
                s.*part.field |= part.bit;
                return true;
            }
            return false;
        }
    }

    bool ValidStormNode(std::span<const std::string> lines, bool keystone, std::uint32_t node)
    {
        S s;
        bool slot{}, shortPoison{}, weakPoison{}, otherSlot{}, frozen{}, freezeCost{}, longGround{}, aggravate{};
        for (auto line : lines) {
            for (auto& c : line) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 'a' - 'A');
            const auto first = line.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) continue;
            const std::string_view text = std::string_view(line).substr(first, line.find_last_not_of(" \t\r\n") - first + 1);
            ParsePart(text, s);
            slot |= text == poisonSlot;
            shortPoison |= text == poisonShort;
            weakPoison |= text == poisonWeak;
            s.allChill |= text == allChill;
            s.allShock |= text == allShock;
            longGround |= text == jaggedLong;
            aggravate |= text == jaggedBleed;
            // #18378 also grants a poison slot, alongside two weapon bonuses.
            otherSlot |= text == "repeatable attacks have 20% chance to repeat an additional time";
            frozen |= text == frozenTaken;
            freezeCost |= text == freezeShort;
        }
        const bool pair = !keystone && lines.size() == 2;
        switch (node) {
        case 2857: return pair && s.StrikeTwice();
        case 5332: return !keystone && lines.size() == 4 && s.colour == 15;
        case 15986: return pair && slot && shortPoison;
        case 17330: return pair && longGround && aggravate;
        case 29074: return pair && s.DoublePoison();
        case 38329: return pair && frozen && freezeCost;
        case 39640: return pair && s.allChill && s.allShock;
        case 61985: return !keystone && lines.size() == 3 && s.HeavySnows();
        case 63759: return pair && slot && weakPoison;
        default: break;
        }
        if (keystone) return true;
        const bool cost = shortPoison || weakPoison;
        return (!s.chill || s.HeavySnows()) && (!s.shock || s.StrikeTwice()) &&
            (!s.poison || s.DoublePoison()) && (!s.colour || s.colour == 15) &&
            (!slot || cost || otherSlot) && (!cost || slot) && frozen == freezeCost;
    }

    bool ParseStormPassive(std::string_view line, PassiveStatTotals& out, bool keystone)
    {
        if (!out.choiceRules || keystone) return false;
        auto& s = out.storm;
        if (ParsePart(line, s)) return true;
        for (const auto& stat : scalars) {
            if (line != stat.text) continue;
            s.*stat.field += stat.value;
            return true;
        }
        if (line == poisonSlot) ++out.additionalPoisonStacks;
        else if (line == allChill) s.allChill = true;
        else if (line == allShock) s.allShock = true;
        else if (line == jaggedLong) s.jaggedDuration += 40;
        else if (line == "attack hits aggravate any bleeding on targets which is older than 4 seconds") s.oldBleeds = true;
        else if (line == "40% more immobilisation buildup") s.moreBuildup = true;
        else {
            const bool perElement = line == "20% increased damage for each type of elemental ailment on enemy";
            const bool ignites = line == "4% increased area of effect for attacks per enemy you've ignited in the past 8 seconds, up to 40%";
            const bool freezes = line == "8% increased skill effect duration per enemy you've frozen in the past 8 seconds, up to 40%";
            if (!perElement && !ignites && !freezes) return false;
            auto c = out.conditional ? std::make_shared<ConditionalPassives>(*out.conditional) : std::make_shared<ConditionalPassives>();
            if (perElement) {
                for (auto kind : { PC::TargetIgnited, PC::TargetFrozen, PC::TargetChilled, PC::TargetShocked })
                    c->groups[{ kind }].incGlobalDamagePct += 20;
                c->hasTargetDamage = true;
            } else if (ignites) c->groups[{ PC::RecentIgnitedEnemies, 8.0 }].attackAreaIncPct += 4;
            else c->groups[{ PC::RecentFrozenEnemies, 8.0 }].skillDurationIncPct += 8;
            out.conditional = std::move(c);
        }
        return true;
    }

    bool StormPassives::Immune(AilmentKind kind) const noexcept
    {
        return colour == 15 && ((dominantSupportColour == 1 && kind == AilmentKind::Ignite) ||
            (dominantSupportColour == 2 && kind == AilmentKind::Shock) ||
            (dominantSupportColour == 3 && kind == AilmentKind::Chill));
    }

    std::uint32_t StormPassives::ExtraPoisons(double bonus) const noexcept
    {
        const auto n = bonus > 0 ? std::min(bonus, static_cast<double>(std::numeric_limits<std::uint32_t>::max())) : 0.0;
        return static_cast<std::uint32_t>(std::min(DoublePoison() ? 2 * n + ActiveRuleValues().poison.baseMaxStacks : n,
            static_cast<double>(std::numeric_limits<std::uint32_t>::max())));
    }

    void StormPassives::Merge(const StormPassives& b) noexcept
    {
        chill |= b.chill;
        shock |= b.shock;
        poison |= b.poison;
        colour |= b.colour;
        allChill |= b.allChill;
        allShock |= b.allShock;
        oldBleeds |= b.oldBleeds;
        moreBuildup |= b.moreBuildup;
        incomingChillDurationRedPct += b.incomingChillDurationRedPct;
        for (const auto& stat : scalars) this->*stat.field += b.*stat.field;
    }

    void StormPassives::Describe(std::map<std::string, double>& values) const
    {
        for (const auto& stat : scalars) if (this->*stat.field) values.emplace(stat.name, this->*stat.field);
        if (chill) values.emplace("heavySnowsParts", chill);
        if (shock) values.emplace("strikeTwiceParts", shock);
        if (poison) values.emplace("doublePoisonParts", poison);
        if (colour) values.emplace("colourImmunityParts", colour);
        if (allChill) values.emplace("allDamageChills", 1);
        if (allShock) values.emplace("allDamageShocks", 1);
        if (oldBleeds) values.emplace("aggravateOldBleeds", 1);
        if (moreBuildup) values.emplace("immobilisationMorePct", 40);
        if (incomingChillDurationRedPct) values.emplace("incomingChillDurationRedPct", incomingChillDurationRedPct);
    }
}
