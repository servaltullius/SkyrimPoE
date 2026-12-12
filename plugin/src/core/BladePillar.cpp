#include "core/BladePillar.h"
#include "core/StatEngine.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <limits>

namespace SkyrimPoE::Core
{
    std::optional<BladePillarRules> BladePillarRules::FromPlan(const GrantedSkillPlan& plan,
        double area, double duration, double cooldownRate) noexcept
    {
        if (!plan.Ready() || plan.id != kSkill || plan.activation != "builtIn" ||
            plan.level < 1 || plan.level > 40 || plan.sources.size() != 1 || plan.sources.front() != kSource ||
            plan.cooldownMs != 500 || plan.storedUses != kUses || plan.reservation || !plan.costs.empty() ||
            plan.weaponRequirement != "Any Martial Weapon and Unarmed" || !plan.additional.empty() ||
            plan.statSets.size() != 2 || !std::isfinite(area) || area <= 0.0 ||
            !std::isfinite(duration) || duration <= 0.0 || !std::isfinite(cooldownRate) || cooldownRate <= 0.0) return {};
        const auto& first = plan.statSets[0];
        const auto& second = plan.statSets[1];
        if (first.id != kSkill || second.id != "TriggeredBladePillarZapPlayer" ||
            first.attackCritChance || first.spellCritChance || second.attackCritChance || second.spellCritChance ||
            first.stats.size() != 10 || second.stats.size() != 6 ||
            first.Stat("base_skill_effect_duration") != 8000 || first.Stat("base_secondary_skill_effect_duration") != 4000 ||
            first.Stat("active_skill_base_area_of_effect_radius") != 10 ||
            first.Stat("base_maximum_number_of_blade_pillars_allowed") != kBaseLimit ||
            first.Stat("skill_specific_stat_description_mode") != 1 || first.Stat("is_area_damage") != 1 ||
            first.Stat("triggerable_in_any_set") != 1 || first.Stat("display_statset_hide_usage_stats") != 1 ||
            first.Stat("is_buried_blade_stat_set") != 1 || first.Stat("weaponmaster_trigger_buried_blade_on_slam") != 1 ||
            second.Stat("blade_pillar_number_of_beams_to_create") != kTargets ||
            second.Stat("active_skill_base_area_of_effect_radius") != 35 ||
            second.Stat("active_skill_base_physical_damage_%_to_convert_to_lightning") != 100 ||
            second.Stat("blade_pillar_beam_frequency_ms") != 800 ||
            second.Stat("is_source_of_chaining_lightning_damage") != 1 || second.Stat("attack_is_not_melee_override") != 1) return {};
        BladePillarRules rules{
            1.0 + first.baseMultiplier / 10000.0, 1.0 + second.baseMultiplier / 10000.0,
            PobCalcRadius(10.0, area) * kPoe2ToSkyrimDistanceScale,
            PobCalcRadius(35.0, area) * kPoe2ToSkyrimDistanceScale,
            8000.0 * duration, 4000.0 * duration, 800.0, plan.cooldownMs / cooldownRate
        };
        if (!(rules.eruptionMultiplier > 0.0) || !(rules.zapMultiplier > 0.0) || !(rules.eruptionRadius > 0.0) ||
            !std::isfinite(rules.zapRadius) || !std::isfinite(rules.durationMs) ||
            !(rules.recoveryMs > 0.0) || !std::isfinite(rules.recoveryMs)) return {};
        return rules;
    }

    unsigned BladePillarRules::ActiveLimit(double bonus) noexcept
    {
        if (!std::isfinite(bonus) || bonus < 0 || bonus > std::numeric_limits<unsigned>::max() - kBaseLimit)
            return kBaseLimit;
        return kBaseLimit + static_cast<unsigned>(bonus);
    }

    std::optional<BladePillarRules> BladePillarRules::FromSnapshot(const StatSnapshot& stats) noexcept
    {
        if (stats.gemGeneration != 1 || !stats.poe2Passives || !stats.passiveAilments.choiceRules) return {};
        const auto* plan = FindGrantedSkill(stats.grantedSkills, kSkill);
        if (!plan || !plan->enabled) return {};
        auto rules = FromPlan(*plan, stats.AttackAreaMultiplier(), stats.grantedDurationMultiplier,
            std::max(0.1, 1.0 + stats.passiveAilments.cooldownRecoveryIncPct / 100.0));
        if (rules) rules->activeLimit = ActiveLimit(stats.passiveAilments.buriedBladeLimitBonus);
        return rules;
    }

    unsigned BladePillarRules::Count(double slamRadiusSkyrim) noexcept
    {
        if (!std::isfinite(slamRadiusSkyrim) || slamRadiusSkyrim <= 0.0) return 0;
        // 1.0.0 Weaponmaster statset_0.csd:36. The raw area is 250 square decimetres.
        const double r = slamRadiusSkyrim / kPoe2ToSkyrimDistanceScale;
        return static_cast<unsigned>(std::min<double>(kBurstLimit, std::numbers::pi * r * r / 250.0));
    }

    void BladePillarRules::ConvertZap(DamagePacket& damage) noexcept
    {
        auto& phys = damage.byType[static_cast<std::size_t>(DamageType::Physical)];
        auto& lightning = damage.byType[static_cast<std::size_t>(DamageType::Lightning)];
        lightning.min += phys.min;
        lightning.max += phys.max;
        phys = {};
    }

    unsigned BladePillarUses::Spend(double slamRadiusSkyrim) noexcept
    {
        const auto used = std::min(available, BladePillarRules::Count(slamRadiusSkyrim));
        available -= used;
        return used;
    }

    void BladePillarUses::Advance(double dtMs, double recoveryMs) noexcept
    {
        if (!std::isfinite(dtMs) || dtMs <= 0 || !std::isfinite(recoveryMs) || recoveryMs <= 0 ||
            available == BladePillarRules::kUses) return;
        partial += dtMs / recoveryMs;
        const auto gain = static_cast<unsigned>(std::min<double>(BladePillarRules::kUses - available, partial));
        available += gain;
        partial = available == BladePillarRules::kUses ? 0.0 : partial - gain;
    }

    void BladePillarTime::Charge(const BladePillarRules& rules) noexcept
    {
        if (ageMs >= rules.durationMs) return;
        if (ageMs >= chargedUntilMs) nextZapMs = ageMs + rules.frequencyMs;
        chargedUntilMs = std::min(rules.durationMs, ageMs + rules.chargeMs);
    }

    unsigned BladePillarTime::Advance(double dtMs, const BladePillarRules& rules) noexcept
    {
        if (!std::isfinite(dtMs) || dtMs <= 0.0 || ageMs >= rules.durationMs) return 0;
        ageMs = std::min(rules.durationMs, ageMs + dtMs);
        const double stop = std::min(ageMs, chargedUntilMs);
        if (nextZapMs <= 0 || stop < nextZapMs || rules.frequencyMs <= 0) return 0;
        const double count = 1.0 + std::floor((stop - nextZapMs) / rules.frequencyMs);
        nextZapMs += count * rules.frequencyMs;
        return static_cast<unsigned>(std::min(count, 5.0));
    }
}
