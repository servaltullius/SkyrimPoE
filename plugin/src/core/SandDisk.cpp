#include "core/SandDisk.h"

#include "core/Gen1SpellDelivery.h"
#include "core/StatEngine.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace SkyrimPoE::Core
{
    std::optional<SandDisk> SandDisk::FromPlan(const GrantedSkillPlan& plan,
        double area, double duration) noexcept
    {
        // Only the stationary, free, inbuilt trigger from Formative Years. Never substitute a
        // moving sword stance disk, or silently waive a cost/cooldown introduced by another plan.
        if (!plan.Ready() || plan.id != kSkill || plan.activation != "builtIn" ||
            plan.level < 1 || plan.level > 40 || plan.sources.size() != 1 || plan.sources.front() != kSource ||
            plan.cooldownMs || plan.storedUses || plan.reservation || !plan.costs.empty() ||
            !plan.weaponRequirement.empty() || !plan.additional.empty() || plan.statSets.size() != 1) return {};
        const auto& set = plan.statSets.front();
        if (set.id != "WeaponmasterEncrustSandDiskPlayer" || set.spellCritChance || set.attackCritChance ||
            set.stats.size() != 11 ||
            set.Stat("weaponmaster_trigger_sand_disk_on_heavy_stun_%_chance") != 100 ||
            set.Stat("sand_disk_base_number_of_disks_to_create") != 1 ||
            set.Stat("is_area_damage") != 1 || set.Stat("is_sand_disk_stat_set") != 1 ||
            set.Stat("triggerable_in_any_set") != 1 || set.Stat("sand_disks_do_not_move") != 1 ||
            set.Stat("cannot_stun") != 1) return {};
        SandDisk disk;
        disk.attackMultiplier = 1.0 + set.baseMultiplier / 10000.0;
        disk.areaMultiplier = area;
        disk.baseRadius = set.Stat("active_skill_base_area_of_effect_radius");
        disk.finalMoreAreaPct = set.Stat("sand_disk_final_area_of_effect_+%_final");
        disk.baseDurationMs = set.Stat("base_skill_effect_duration");
        disk.durationMs = disk.baseDurationMs * duration;
        disk.intervalMs = set.Stat("sand_disk_hit_frequency_ms");
        if (disk.baseRadius != 15 || disk.finalMoreAreaPct != 150 || disk.baseDurationMs != 1400 ||
            disk.intervalMs != 150 || set.baseMultiplier < -8000 || set.baseMultiplier > 3200 ||
            !std::isfinite(disk.durationMs) || disk.durationMs <= 0.0 ||
            disk.durationMs > std::numeric_limits<std::uint32_t>::max() ||
            !std::isfinite(area) || area <= 0.0 || !std::isfinite(disk.RadiusSkyrim(disk.baseDurationMs))) return {};
        return disk;
    }

    std::optional<SandDisk> SandDisk::FromSnapshot(const StatSnapshot& stats) noexcept
    {
        if (stats.gemGeneration != 1 || !stats.poe2Passives || !stats.passiveAilments.choiceRules) return {};
        const auto* plan = FindGrantedSkill(stats.grantedSkills, kSkill);
        if (!plan) return {};
        // Increased and reduced area share a sum. The disk modifier never affects other attacks.
        const double area = stats.grantedAreaMultiplier + stats.passiveAilments.sandDiskAreaIncPct / 100.0;
        return FromPlan(*plan, area, stats.grantedDurationMultiplier);
    }

    double SandDisk::RadiusSkyrim(double ageMs) const noexcept
    {
        if (baseDurationMs <= 0.0 || !std::isfinite(ageMs)) return 0.0;
        // skill_stat_descriptions.csd:63718. Assume linear growth of *area* over the base duration.
        const double progress = std::clamp(ageMs / baseDurationMs, 0.0, 1.0);
        const double area = areaMultiplier * (1.0 + progress * finalMoreAreaPct / 100.0);
        return PobCalcRadius(baseRadius, area) * kPoe2ToSkyrimDistanceScale;
    }

    SandDisk::Pulses SandDisk::Advance(double seconds) noexcept
    {
        if (Expired() || intervalMs <= 0.0 || !std::isfinite(seconds) || seconds <= 0.0) return {};
        // Like other sustained hits, the first pulse follows a full interval. Discard excessive
        // catch-up after a stall without repeating those pulses on the next frame.
        const auto completed = [&] {
            return static_cast<std::uint32_t>(std::floor((elapsedMs + 1e-7) / intervalMs));
        };
        const auto before = completed();
        elapsedMs = std::min(durationMs, elapsedMs + seconds * 1000.0);
        const auto after = completed();
        const auto count = std::min(after - before, kGen1MaxPulsesPerStep);
        return { after - count + 1, count };
    }

    SandDiskAttack RollSandDiskAttack(const SandDisk& disk, const StatSnapshot& stats,
        double damageRoll01, double criticalRoll01) noexcept
    {
        return RollGrantedAttack(disk.attackMultiplier, stats, damageRoll01, criticalRoll01);
    }
}
