#include "core/AllyPassives.h"
#include "core/PassiveStatParser.h"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace SkyrimPoE::Core
{
    namespace
    {
        // One entry per stored value. Numeric passives accept a rank, but durations and caps in the
        // suffix are part of the behaviour and must match exactly.
        struct Rule
        {
            const char* name;
            double AllyPassives::*field;
            std::string_view prefix, suffix;
            double fixed{};
        };

#define ALLY(field, ...) { #field, &AllyPassives::field, __VA_ARGS__ }
        constexpr Rule rules[] = {
            ALLY(minionDamageIncPct, "minions deal ", "% increased damage"),
            ALLY(companionDamageIncPct, "companions deal ", "% increased damage"),
            ALLY(minionDamageOnRecentHitPct, "minions deal ", "% increased damage if you've hit recently"),
            ALLY(companionDamageVsImmobilisedPct, "companions deal ", "% increased damage against immobilised enemies"),
            ALLY(attackPerMinionPct, "", "% increased attack damage for each minion in your presence, up to a maximum of 80%"),
            ALLY(bannerDurationIncPct, "banner skills have ", "% increased duration"),
            ALLY(bannerAreaIncPct, "banner skills have ", "% increased area of effect"),
            ALLY(bannerLingerSeconds, "banner buffs linger on you for ", " seconds after you leave the area"),
            ALLY(bannerLifePct, "recover ", "% of maximum life when you place a banner"),
            ALLY(bannerManaPct, "recover ", "% of maximum mana when you place a banner"),
            ALLY(bannerCleanse, "remove all damaging ailments on you when you place a banner", "", 1),
            ALLY(bannerRefundPct, "when a banner expires, recover ", "% of the glory required for that banner"),
            ALLY(markDurationIncPct, "mark skills have ", "% increased skill effect duration"),
            ALLY(markManaEfficiencyPct, "", "% increased mana cost efficiency of marks"),
            ALLY(markMovementPct, "", "% increased movement speed if you've used a mark recently"),
            ALLY(offeringDurationIncPct, "offering skills have ", "% increased duration"),
            ALLY(stealthManaRegenPct, "", "% increased mana regeneration rate while in stealth"),
            ALLY(stealthMovementPct, "", "% increased movement speed while in stealth"),
            ALLY(stealthRechargeSeconds, "-1 second to energy shield recharge delay when you enter stealth", "", 1),
            ALLY(warcryCleanse, "remove ignite when you warcry", "", 1),
            ALLY(gloryIncPct, "", "% increased glory generation"),
            ALLY(bannerGloryIncPct, "", "% increased glory generation for banner skills"),
            ALLY(bannerGloryPerSecond, "banners gain ", " glory per second"),
            ALLY(gloryPerRare, "skills gain ", " glory every 2 seconds for each rare or unique monster in your presence"),
            ALLY(doubleGloryCapacity, "skills can store up to double their maximum glory", "", 1),
            ALLY(keepGloryPct, "skills have a ", "% chance to not consume glory"),
            ALLY(attackPerGloryPct, "consuming glory grants you ", "% increased attack damage per glory consumed for 6 seconds, up to 60%"),
            ALLY(penetrationPerUsePct, "damage penetrates ", "% elemental resistances for each time you've used a skill that requires glory in the past 6 seconds"),
            ALLY(rageAfterGlory, "+", " maximum rage if you've used a skill that requires glory in the past 20 seconds"),
        };
#undef ALLY

        [[nodiscard]] bool ParseValue(std::string_view line, std::string_view prefix, std::string_view suffix, double& value)
        {
            if (!line.starts_with(prefix) || !line.ends_with(suffix) || line.size() <= prefix.size() + suffix.size()) return false;
            const char* begin = line.data() + prefix.size();
            const char* end = line.data() + line.size() - suffix.size();
            const auto parsed = std::from_chars(begin, end, value, std::chars_format::fixed);
            return parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(value) && value > 0;
        }
    }

    void AllyPassives::Merge(const AllyPassives& other) noexcept
    {
        for (const auto& rule : rules) this->*rule.field += other.*rule.field;
    }

    void AllyPassives::Describe(std::map<std::string, double>& out) const
    {
        for (const auto& rule : rules)
            if (const double value = this->*rule.field; value != 0)
                out.emplace(std::string("allies.") + rule.name, value);
    }

    bool AllyPassives::UsesStealth() const noexcept
    {
        return stealthMovementPct || stealthManaRegenPct || stealthRechargeSeconds;
    }

    bool AllyPassives::UsesObservations() const noexcept
    {
        return UsesStealth() || markMovementPct || minionDamageOnRecentHitPct || attackPerMinionPct ||
            gloryPerRare || rageAfterGlory || penetrationPerUsePct || attackPerGloryPct;
    }

    double BannerLingerRemaining(double current, double allowed, bool inside, double dt) noexcept
    {
        return inside ? allowed : std::max(0.0, std::min(current, allowed) - dt);
    }

    bool ParseAllyPassive(std::string_view line, PassiveStatTotals& out, bool keystone)
    {
        if (keystone || !out.choiceRules) return false;
        for (const auto& rule : rules) {
            double value = rule.fixed;
            if (value ? line == rule.prefix : ParseValue(line, rule.prefix, rule.suffix, value)) {
                out.allies.*rule.field += value;
                return true;
            }
        }
        // Equipment and the tree feed the same downstream effects.
        double value{};
        if (ParseValue(line, "", "% increased effect of your mark skills", value))
            out.markEffectIncPct += value;
        else if (ParseValue(line, "banner skills have ", "% increased aura magnitudes", value))
            out.bannerAuraMagnitudeIncPct += value;
        else if (ParseValue(line, "offering skills have ", "% increased buff effect", value))
            out.offeringEffectIncPct += value;
        else if (line == "temporary minion skills have +2 to limit of minions summoned")
            out.temporaryMinionLimit += 2;
        else return false;
        return true;
    }

    void ApplyAllyObservations(PassiveStatTotals& p, const AllyObservations& obs) noexcept
    {
        if (!p.choiceRules) return;
        auto& a = p.allies;
        if (obs.hitRecently) a.minionDamageIncPct += a.minionDamageOnRecentHitPct;
        p.incAttackDamagePct += std::min(80.0, a.attackPerMinionPct * obs.nearbyMinions) +
            std::min(60.0, a.attackPerGloryPct * obs.gloryConsumed);
        if (obs.usedGloryWithin20s) p.maximumRageBonus += a.rageAfterGlory;
        for (const auto type : { DamageType::Fire, DamageType::Cold, DamageType::Lightning })
            p.penetrationPct[static_cast<std::size_t>(type)] += a.penetrationPerUsePct * obs.gloryUses;
        if (obs.usedMarkRecently) p.incMovementSpeedPct += a.markMovementPct;
        if (obs.hidden) {
            p.incManaRegenPct += a.stealthManaRegenPct;
            p.incMovementSpeedPct += a.stealthMovementPct;
        }
    }

    double AllyDamageIncrease(const PassiveStatTotals& p, bool ownSummon, bool follower,
        bool inPresence, bool immobilised) noexcept
    {
        if (!ownSummon && !follower) return 0.0;
        const auto& a = p.allies;
        const double presence = inPresence ? p.allyPresenceDamageIncPct : 0.0;
        if (!p.choiceRules) return presence;
        return presence + (ownSummon ? a.minionDamageIncPct :
            a.companionDamageIncPct + (immobilised ? a.companionDamageVsImmobilisedPct : 0.0));
    }
}
