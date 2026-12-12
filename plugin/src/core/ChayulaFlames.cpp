#include "core/ChayulaFlames.h"

#include "core/StatEngine.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    std::optional<ChayulaRules> ChayulaRules::FromPlan(const GrantedSkillPlan& plan) noexcept
    {
        if (!plan.Ready() || plan.id != kSkill || plan.activation != "persistent" ||
            plan.level < 1 || plan.level > 40 || plan.sources.size() != 1 || plan.sources.front() != kSource ||
            plan.castTimeMs || plan.cooldownMs || plan.storedUses || plan.reservation ||
            !plan.costs.empty() || !plan.additional.empty() || !plan.weaponRequirement.empty() ||
            plan.statSets.size() != 1) return {};
        const auto& set = plan.statSets.front();
        if (set.id != kSkill || set.baseMultiplier || set.attackCritChance || set.spellCritChance ||
            set.stats.size() != 9 || set.Stat("skill_desired_amount_override") != 1 ||
            set.Stat("breach_flame_life_leech_%") != 20 || set.Stat("breach_flame_mana_leech_%") != 20 ||
            set.Stat("breach_flame_chaos_addition_%") != 7 || set.Stat("breach_flame_spawn_radius") != 35 ||
            set.Stat("breach_walk_base_visibility_range") != 50 || set.Stat("base_remnant_duration_ms") != 25000) return {};
        ChayulaRules rules;
        rules.enabled = plan.enabled;
        rules.lifetime = set.Stat("base_remnant_duration_ms") / 1000.0;
        rules.period = set.Stat("breach_flame_spawn_rate_ms") / 1000.0;
        rules.radiusMetres = set.Stat("breach_flame_spawn_radius") / 10.0;
        rules.revealMetres = set.Stat("breach_walk_base_visibility_range") / 10.0;
        rules.rangeMetres = 1.0;
        rules.effectIncPct = set.Stat("remnant_effect_+%");
        if (!(rules.period >= 1.06 && rules.period <= 1.4) || !set.Has("remnant_effect_+%") ||
            !(rules.effectIncPct >= 0 && rules.effectIncPct <= 90)) return {};
        rules.leechPct = set.Stat("breach_flame_life_leech_%");
        rules.extraChaosPct = set.Stat("breach_flame_chaos_addition_%");
        return rules;
    }

    FlameColour ChayulaRules::Selected(const PassiveStatTotals& p) noexcept
    {
        return p.redFlamesOnly ? FlameColour::Red : p.blueFlamesOnly ? FlameColour::Blue :
            p.purpleFlamesOnly ? FlameColour::Purple : FlameColour::Any;
    }

    std::optional<ChayulaRules> ChayulaRules::FromSnapshot(const StatSnapshot& stats) noexcept
    {
        const auto& p = stats.passiveAilments;
        if (!p.choiceRules || !stats.poe2Passives || stats.gemGeneration != 1 ||
            p.redFlamesOnly + p.purpleFlamesOnly + p.blueFlamesOnly > 1) return {};
        const auto* plan = FindGrantedSkill(stats.grantedSkills, kSkill);
        if (!plan) return {};
        auto rules = FromPlan(*plan);
        if (!rules) return {};
        rules->colour = Selected(p);
        rules->rangeMetres *= std::max(0.0, 1.0 + p.remnantRangeIncPct / 100.0);
        rules->extraChance = p.remnantExtraChancePct;
        rules->twiceChance = p.remnantDoubleChancePct;
        rules->effectIncPct += p.remnantEffectIncPct;
        const double effect = std::max(0.0, 1.0 + rules->effectIncPct / 100.0);
        rules->leechPct = std::floor(rules->leechPct * effect);
        // PoB 0.25.0 CalcPerform.lua purpleFlameChaosGainPerFlame floors before summing stacks.
        rules->extraChaosPct = std::floor(rules->extraChaosPct * effect);
        return rules;
    }

    FlameColour ChayulaRules::Draw(double uniform) const noexcept
    {
        if (colour != FlameColour::Any) return colour;
        // 1.0 provides no colour weights in the resolved skill rows.
        return uniform < 1.0 / 3.0 ? FlameColour::Red : uniform < 2.0 / 3.0 ? FlameColour::Blue : FlameColour::Purple;
    }

    unsigned ChayulaFlames::Advance(const ChayulaRules& rules, double seconds) noexcept
    {
        if (!rules.enabled) {
            *this = {};
            return 0;
        }
        if (!(seconds > 0) || !std::isfinite(seconds) || !(rules.period >= 1)) return 0;
        time_ += seconds;
        while (count_ && stacks_[0].until <= time_) {
            std::move(stacks_.begin() + 1, stacks_.begin() + count_, stacks_.begin());
            --count_;
        }
        progress_ += seconds;
        // Do not emit already-expired flames after a long suspension.
        const auto due = std::min(std::ceil(rules.lifetime / rules.period), std::floor(progress_ / rules.period));
        progress_ = std::fmod(progress_, rules.period);
        return static_cast<unsigned>(std::max(0.0, due));
    }

    ChayulaFlames::Reward ChayulaFlames::Collect(const ChayulaRules& rules, FlameColour colour, double roll) noexcept
    {
        Reward reward;
        if (!rules.enabled || colour == FlameColour::Any || (rules.colour != FlameColour::Any && colour != rules.colour) ||
            !(roll >= 0 && roll < 100)) return reward;
        const unsigned count = roll < rules.twiceChance ? 2 : 1;
        if (colour == FlameColour::Red) reward.lifePct = rules.leechPct * count;
        else if (colour == FlameColour::Blue) reward.manaPct = rules.leechPct * count;
        else if (colour == FlameColour::Purple) {
            for (unsigned i = 0; i < count; ++i) {
                if (count_ == stacks_.size()) {
                    std::move(stacks_.begin() + 1, stacks_.end(), stacks_.begin());
                    --count_;
                }
                stacks_[count_++] = { time_ + 8.0, rules.extraChaosPct };
            }
            reward.stacks = count;
        }
        return reward;
    }

    double ChayulaFlames::ExtraChaosPct() const noexcept
    {
        double total = 0.0;
        for (std::size_t i = 0; i < count_; ++i) total += stacks_[i].amount;
        return total;
    }
}
