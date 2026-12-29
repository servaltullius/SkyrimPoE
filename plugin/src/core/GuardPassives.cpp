#include "core/GuardPassives.h"
#include "core/PassiveStatParser.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace SkyrimPoE::Core
{
    namespace
    {
        using P = GuardPassives;
        struct Line
        {
            std::string_view text;
            double P::* field;
            double amount;
        };

        // These are 1.0-only selectors. A changed unit or trigger must not degrade to a global stat.
        constexpr Line rules[] {
            { "60% of evasion rating also grants elemental damage reduction", &P::elementalEvasionPct, 60 },
            { "10% reduced effect of curses on you", &P::curseReductionPct, 10 },
            { "15% reduced effect of curses on you", &P::curseReductionPct, 15 },
            { "50% chance to avoid being stunned while channelling", &P::channelStunAvoidPct, 50 },
            { "25% increased mana cost efficiency of channelling skills", &P::channelManaEfficiencyPct, 25 },
            { "defend with 200% of armour", &P::armourDefensePct, 100 },
            { "enemies have an accuracy penalty against you based on distance", &P::distanceAccuracyPenalty, 10 },
            { "chance is doubled against undead and demons", &P::doubleExplosionChance, 1 },
            { "+2% to maximum resistances of each elemental damage type you have been hit with recently", &P::recentElementMaxPct, 2 },
            { "60% of your current energy shield is added to your armour for determining your physical damage reduction from armour", &P::physicalEnergyShieldPct, 60 },
            { "recover 3% of maximum life on killing a bleeding enemy", &P::bleedingKillLifePct, 3 },
            { "gain 3 rage when you kill a bleeding enemy", &P::bleedingKillRage, 3 },
            { "enemies you mark have 10% reduced accuracy rating", &P::markedAccuracyReductionPct, 10 },
            { "enemies you mark take 10% increased damage", &P::markedTakenPct, 10 },
            { "defend with 150% of armour against hits from enemies that are further than 6m away", &P::distantArmourPct, 50 }
        };
        struct Field { std::string_view name; double P::* member; };
        constexpr Field fields[] {
            { "curseReductionPct", &P::curseReductionPct },
            { "channelStunAvoidPct", &P::channelStunAvoidPct },
            { "channelManaEfficiencyPct", &P::channelManaEfficiencyPct },
            { "elementalEvasionPct", &P::elementalEvasionPct },
            { "physicalEnergyShieldPct", &P::physicalEnergyShieldPct },
            { "armourDefensePct", &P::armourDefensePct },
            { "distantArmourPct", &P::distantArmourPct },
            { "distanceAccuracyPenalty", &P::distanceAccuracyPenalty },
            { "markedAccuracyReductionPct", &P::markedAccuracyReductionPct },
            { "markedTakenPct", &P::markedTakenPct },
            { "explosionChancePct", &P::explosionChancePct },
            { "explosionLifePct", &P::explosionLifePct },
            { "doubleExplosionChance", &P::doubleExplosionChance },
            { "bleedingKillLifePct", &P::bleedingKillLifePct },
            { "bleedingKillRage", &P::bleedingKillRage },
            { "recentElementMaxPct", &P::recentElementMaxPct },
        };
        constexpr std::string_view manaFirst = "hit damage is taken from mana before life if your current mana is higher than your current life";
        constexpr std::string_view explosion = "10% chance for enemies you kill to explode, dealing 100% of their maximum life as physical damage";
    }

    bool ParseGuardPassive(std::string_view line, PassiveStatTotals& out, bool keystone)
    {
        if (keystone || !out.choiceRules) return false;
        auto& g = out.guardNodes;
        for (const auto& rule : rules) {
            if (rule.text == line) {
                g.*rule.field += rule.amount;
                return true;
            }
        }
        if (line == "20% increased damage with hits against unique enemies") {
            // Add to the pre-increase hit basis. Ailments and unlinked weapons
            // do not pass through this conditional hit modifier.
            auto groups = out.conditional ? std::make_shared<ConditionalPassives>(*out.conditional) :
                std::make_shared<ConditionalPassives>();
            groups->groups[{ PassiveCondition::TargetUnique }].hitDamageIncPct += 20;
            groups->needsTargetTraits = groups->hasTargetDamage = true;
            out.conditional = std::move(groups);
            return true;
        }
        if (line == manaFirst) g.manaBeforeLife = true;
        else if (line == "15% less maximum life") out.moreLifeMult *= 0.85;
        else if (line == "15% less maximum mana") out.moreManaMult *= 0.85;
        else if (line == "decimating strike") g.decimate = true;
        else if (line == explosion) {
            g.explosionChancePct += 10;
            g.explosionLifePct += 100;
        } else return false;
        return true;
    }

    void GuardPassives::Merge(const GuardPassives& source) noexcept
    {
        for (const auto& field : fields) this->*field.member += source.*field.member;
        manaBeforeLife |= source.manaBeforeLife;
        decimate |= source.decimate;
    }

    void GuardPassives::Describe(std::map<std::string, double>& result) const
    {
        for (const auto& field : fields)
            if (const auto value = this->*field.member; value != 0.0)
                result.emplace(std::string("guard.") + std::string(field.name), value);
        if (manaBeforeLife) result.emplace("guard.manaBeforeLife", 1.0);
        if (decimate) result.emplace("guard.decimate", 1.0);
    }

    double GuardPassives::AttackAccuracy(double metres, bool marked) const noexcept
    {
        const auto steps = std::isfinite(metres) ? std::clamp(std::floor(metres / 4.0), 0.0, 3.0) : 0.0;
        return std::max(0.0, 1.0 - (steps * distanceAccuracyPenalty +
            (marked ? markedAccuracyReductionPct : 0.0)) / 100.0);
    }

    double GuardPassives::PhysicalArmour(double armour, double energyShield, double metres) const noexcept
    {
        const double base = armour + std::max(0.0, energyShield) * physicalEnergyShieldPct / 100.0;
        return base * (1.0 + armourDefensePct / 100.0) *
            (1.0 + (std::isfinite(metres) && metres > 6.0 ? distantArmourPct : 0.0) / 100.0);
    }

    double GuardPassives::ManaShare(double ordinary, double available, double health, bool hit) const noexcept
    {
        return hit && manaBeforeLife && health > 0.0 && available > health ? 1.0 : ordinary;
    }

    double GuardPassives::ExplosionChance(bool undeadOrDemon) const noexcept
    {
        return explosionChancePct * (undeadOrDemon && doubleExplosionChance > 0.0 ? 2.0 : 1.0);
    }

    double GuardPassives::CullAmount(double currentLife, bool opening, double roll) const noexcept
    {
        if (!decimate || !opening || !(currentLife > 0.0) || !std::isfinite(roll)) return 0.0;
        return currentLife * (0.05 + 0.25 * std::clamp(roll, 0.0, 1.0));
    }

    void RecentElements::Record(DamageType element) noexcept
    {
        if (element >= DamageType::Fire && element <= DamageType::Lightning)
            remaining[static_cast<unsigned>(element) - static_cast<unsigned>(DamageType::Fire)] = 4.0;
    }

    unsigned RecentElements::Mask() const noexcept
    {
        unsigned mask{};
        for (unsigned i = 0; i < remaining.size(); ++i) if (remaining[i] > 0.0) mask |= 1u << i;
        return mask;
    }

    void RecentElements::Advance(double seconds) noexcept
    {
        if (std::isfinite(seconds) && seconds > 0.0)
            for (auto& t : remaining) t = std::max(0.0, t - seconds);
    }
}
