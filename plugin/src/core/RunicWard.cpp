#include "core/RunicWard.h"

#include "core/StatEngine.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    std::optional<RunicWardRules> RunicWardRules::FromPlan(const GrantedSkillPlan& plan) noexcept
    {
        if (!plan.Ready() || plan.activation != "persistent" || plan.level < 1 || plan.level > 40 ||
            plan.sources.size() != 1 || plan.castTimeMs != 1000 || plan.cooldownMs || plan.storedUses ||
            plan.reservation || !plan.costs.empty() || !plan.additional.empty() ||
            !plan.weaponRequirement.empty() || plan.statSets.size() != 1) return {};
        const auto& set = plan.statSets.front();
        if (set.id != plan.id || set.baseMultiplier || set.attackCritChance || set.spellCritChance ||
            set.Stat("skill_desired_amount_override") != 1 ||
            set.Stat("skill_is_infilitrator_stolen_kalguuran_skill") != 1) return {};

        RunicWardRules out{ plan.sources.front(), plan.enabled };
        if (plan.id == kLeylineSkill && out.source == kLeylines) {
            if (set.stats.size() != 11 || set.Stat("base_deal_no_damage") != 1 ||
                set.Stat("display_statset_hide_usage_stats") != 1) return {};
            out.drainPerSecond = set.Stat("skill_leylines_ward_degeneration_per_minute") / 60.0;
            out.damageMorePct = set.Stat("skill_leylines_damage_+%_final");
            out.radiusMetres = set.Stat("active_skill_base_area_of_effect_radius") / 10.0;
            out.revealMetres = set.Stat("skill_leylines_reveal_radius") / 10.0;
            out.density = set.Stat("skill_leylines_density_per_myriad") / 10000.0;
            out.minimumSeparation = set.Stat("skill_leylines_minimum_distance_between_leyline_ground_units") / 10.0;
            out.returnSeconds = set.Stat("skill_leylines_respawn_time_ms") / 1000.0;
            if (!(out.drainPerSecond > 0 && std::isfinite(out.drainPerSecond)) || out.damageMorePct != 9 + plan.level ||
                out.radiusMetres != 1.6 || out.revealMetres != 15 || out.density != 0.006 ||
                out.minimumSeparation != 2 || out.returnSeconds != 8) return {};
        } else if (plan.id == kRemnantSkill && out.source == kRemnants) {
            if (set.stats.size() != 8 || set.Stat("base_deal_no_damage_over_time") != 1) return {};
            out.onKillPct = set.Stat("ward_remnants_chance_to_spawn_orb_on_killing_enemy_%");
            out.onImmobilisePct = set.Stat("ward_remnants_chance_to_spawn_remnant_on_immobilise_%");
            out.cooldownSeconds = set.Stat("ward_remnants_spawn_remnant_on_immobilise_cooldown_ms") / 1000.0;
            out.durationSeconds = set.Stat("base_remnant_duration_ms") / 1000.0;
            out.recovery = set.Stat("ward_remnants_gain_per_globe");
            if (out.onKillPct != 25 || out.onImmobilisePct != 50 || out.cooldownSeconds != 3 ||
                out.durationSeconds != 8 || !(out.recovery > 0 && std::isfinite(out.recovery))) return {};
        } else return {};
        return out;
    }

    std::optional<RunicWardRules> RunicWardRules::FromSnapshot(const StatSnapshot& stats) noexcept
    {
        if (stats.gemGeneration != 1 || !stats.poe2Passives || !stats.passiveAilments.choiceRules) return {};
        for (const auto& plan : stats.grantedSkills) {
            if (plan.id == kLeylineSkill || plan.id == kRemnantSkill) return FromPlan(plan);
        }
        return {};
    }

    double RunicWardRules::Maximum(double armour, double evasion, double shield, double increase) noexcept
    {
        if (!std::isfinite(armour + evasion + shield) || !std::isfinite(increase)) return 0;
        const auto base = std::floor((std::max(armour, 0.0) + std::max(evasion, 0.0)) / 5.0) +
            2.0 * std::floor(std::max(shield, 0.0) / 5.0);
        return std::round(base * std::max(0.0, 1.0 + increase / 100.0));
    }

    std::vector<LeylineSite> NearbyLeylines(const RunicWardRules& rules,
        std::uint32_t world, double eastMetres, double northMetres)
    {
        if (!rules.enabled || rules.source != RunicWardRules::kLeylines || !world ||
            !(rules.density > 0 && rules.density <= 1) || !(rules.revealMetres > 0 && rules.revealMetres <= 100) ||
            !(std::abs(eastMetres) < 1e8 && std::abs(northMetres) < 1e8)) return {};
        // One stable point per square. Jitter never enters the separation margin of a neighbouring square.
        const double spacing = std::max(rules.minimumSeparation, 1.0 / std::sqrt(rules.density));
        const double range = spacing - rules.minimumSeparation;
        const auto offset = [&](std::uint32_t seed) {
            seed ^= seed >> 16;
            seed *= 0x7feb352du;
            seed ^= seed >> 15;
            seed *= 0x846ca68bu;
            seed ^= seed >> 16;
            return rules.minimumSeparation * 0.5 + range * (seed / 4294967296.0);
        };
        const double radius = rules.revealMetres;
        std::vector<LeylineSite> result;
        for (int x = static_cast<int>(std::floor((eastMetres - radius) / spacing)); x * spacing <= eastMetres + radius; ++x) {
            for (int y = static_cast<int>(std::floor((northMetres - radius) / spacing)); y * spacing <= northMetres + radius; ++y) {
                const auto seed = world ^ (static_cast<std::uint32_t>(x) * 0x9e3779b1u) ^
                    (static_cast<std::uint32_t>(y) * 0x85ebca77u);
                const double east = x * spacing + offset(seed);
                const double north = y * spacing + offset(seed ^ 0x37cb7eb5u);
                if (std::hypot(east - eastMetres, north - northMetres) <= radius)
                    result.push_back({ x, y, east, north });
            }
        }
        return result;
    }

    void RunicWard::SetMaximum(double maximum) noexcept
    {
        maximum_ = std::isfinite(maximum) ? std::max(maximum, 0.0) : 0.0;
        amount_ = std::min(amount_, 1.5 * maximum_);
    }

    double RunicWard::Protect(double life, double damage, double deathLine) noexcept
    {
        const double fatal = std::max(0.0, life - std::max(0.0, deathLine));
        // PoE 단위로 바꾸는 반올림 때문에 꼭 사망선까지 떨어뜨리는 피해가 빠져나가거나, 꼭 맞는 수호가 모자란 것으로 읽히지 않게 한다.
        const double rounding = life * 1e-9;
        if (amount_ <= 0 || life <= 0 || !(damage > 0) || damage < fatal - rounding || !std::isfinite(life) || !std::isfinite(damage)) return damage;
        const double allowed = std::max(0.0, fatal - 1.0);
        const double cost = damage - allowed;
        if (amount_ < cost - rounding) {
            const auto remaining = damage - amount_;
            amount_ = 0;
            // A fractional remainder cannot leave the character alive when the pool was insufficient.
            return std::max(fatal, remaining);
        }
        amount_ = std::max(0.0, amount_ - cost);
        return allowed;
    }

    void RunicWard::Recover(double amount) noexcept
    {
        if (amount > 0 && std::isfinite(amount)) amount_ = std::min(amount_ + amount, 1.5 * maximum_);
    }

    bool RunicWard::Advance(double seconds, double drainPerSecond) noexcept
    {
        if (!(seconds > 0) || !std::isfinite(seconds)) return false;
        cooldown_ = std::max(0.0, cooldown_ - seconds);
        if (drainPerSecond > 0) {
            amount_ = std::max(0.0, amount_ - seconds * drainPerSecond);
            return amount_ == 0;
        }
        if (amount_ < maximum_) amount_ = std::min(maximum_, amount_ + seconds * 0.05 * maximum_);
        return false;
    }

    bool RunicWard::TrySpawn(const RunicWardRules& rules, bool onKill, double roll) noexcept
    {
        if (!rules.enabled || rules.source != RunicWardRules::kRemnants || (!onKill && cooldown_ > 0) ||
            !(roll >= 0 && roll < (onKill ? rules.onKillPct : rules.onImmobilisePct))) return false;
        if (!onKill) cooldown_ = rules.cooldownSeconds;
        return true;
    }
}
