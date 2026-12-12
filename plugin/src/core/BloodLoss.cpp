#include "core/BloodLoss.h"

#include "core/StatEngine.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    std::optional<BloodLossRules> BloodLossRules::FromPlan(const GrantedSkillPlan& plan) noexcept
    {
        if (!plan.Ready() || plan.id != kSkill || plan.activation != "persistent" ||
            plan.level < 1 || plan.level > 40 || plan.sources.size() != 1 || plan.sources.front() != kSource ||
            plan.castTimeMs || plan.cooldownMs || plan.storedUses || plan.reservation ||
            !plan.costs.empty() || !plan.additional.empty() || !plan.weaponRequirement.empty() ||
            plan.statSets.size() != 1) return {};
        const auto& set = plan.statSets.front();
        if (set.id != kSkill || set.baseMultiplier || set.attackCritChance || set.spellCritChance ||
            set.stats.size() != 4 || set.Stat("skill_desired_amount_override") != 1) return {};
        BloodLossRules rules{
            set.Stat("skill_grants_%_of_physical_hit_damage_you_deal_causes_additional_blood_loss"),
            set.Stat("skill_grants_leech_life_equal_to_%_blood_loss_consumed"),
            set.Stat("skill_grants_leech_%_blood_loss_of_target_on_kill")
        };
        // Validate the 1.0 level rows; the second and third stats advance on alternating levels.
        if (rules.physicalHitPct != 20 || rules.consumedLeechPct != 10 + (plan.level + 1) / 2 ||
            rules.killingBlowLeechPct != 25 + plan.level / 2) return {};
        return rules;
    }

    std::optional<BloodLossRules> BloodLossRules::FromSnapshot(const StatSnapshot& stats) noexcept
    {
        if (stats.gemGeneration != 1 || !stats.poe2Passives || !stats.passiveAilments.choiceRules) return {};
        const auto* plan = FindGrantedSkill(stats.grantedSkills, kSkill);
        if (!plan || !plan->enabled) return {};
        return FromPlan(*plan);
    }

    void BloodLossPool::Clamp(double life, double maximum) noexcept
    {
        if (std::isfinite(life) && std::isfinite(maximum) && maximum > 0.0)
            amount_ = std::min(amount_, maximum - std::clamp(life, 0.0, maximum));
        else
            amount_ = 0.0;
    }

    double BloodLossPool::Record(const BloodLossRules& rules, double before, double after, double maximum,
        double physicalFraction, bool damageOverTime, bool killed) noexcept
    {
        if (!std::isfinite(before) || !std::isfinite(after) || !std::isfinite(maximum) ||
            before <= 0.0 || maximum <= 0.0) {
            amount_ = 0.0;
            return 0.0;
        }
        Clamp(before, maximum);  // Healing between samples cannot be undone by the next hit.
        const double loss = std::clamp(before - std::max(0.0, after), 0.0, before);
        if (std::isfinite(physicalFraction) && physicalFraction > 0.0 && physicalFraction <= 1.0)
            amount_ += loss * physicalFraction * (damageOverTime ? 1.0 : rules.physicalHitPct / 100.0);
        Clamp(after, maximum);
        if (!killed && after > 0.0) return 0.0;

        // Assume accumulation precedes the Killing Blow check on the same hit. Even an elemental
        // hit can kill, but a lethal bleed never qualifies (1.0 KeywordPopups.KillingBlow).
        const double leech = killed && !damageOverTime && after <= 0.0 ?
            amount_ * (rules.killingBlowLeechPct / 100.0) : 0.0;
        amount_ = 0.0;
        return leech;
    }

    BloodLossPool::Consumption BloodLossPool::Consume(const BloodLossRules& rules, double requested,
        double life, double maximum) noexcept
    {
        Clamp(life, maximum);
        if (life <= 0.0) {
            amount_ = 0.0;
            return {};
        }
        if (!std::isfinite(requested) || requested <= 0.0) return {};
        const double consumed = std::min(amount_, requested);
        amount_ -= consumed;
        return { consumed, consumed * (rules.consumedLeechPct / 100.0) };
    }
}
