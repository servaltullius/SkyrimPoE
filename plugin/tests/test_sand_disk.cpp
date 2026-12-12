#include "test_harness.h"

#include "core/AilmentSystem.h"
#include "core/DamageConversion.h"
#include "core/PassiveStatParser.h"
#include "core/SandDisk.h"
#include "core/StatEngine.h"

#include <limits>

namespace
{
    using namespace SkyrimPoE::Core;

    // 1.0.0 GrantedEffectStatSets and GrantedEffectStatSetsPerLevel, WeaponmasterEncrustSandDiskPlayer.
    GrantedSkillPlan SandPlan()
    {
        GrantedSkillPlan plan;
        plan.id = "SandDiskPlayer";
        plan.activation = "builtIn";
        plan.sources.push_back({ 30726, 52303 });
        auto& set = plan.statSets.emplace_back();
        set.id = "WeaponmasterEncrustSandDiskPlayer";
        set.baseMultiplier = -8000;
        set.stats = {
            { "weaponmaster_trigger_sand_disk_on_heavy_stun_%_chance", 100 },
            { "active_skill_base_area_of_effect_radius", 15 }, { "base_skill_effect_duration", 1400 },
            { "sand_disk_final_area_of_effect_+%_final", 150 }, { "sand_disk_hit_frequency_ms", 150 },
            { "sand_disk_base_number_of_disks_to_create", 1 }, { "is_area_damage", 1 },
            { "is_sand_disk_stat_set", 1 }, { "triggerable_in_any_set", 1 },
            { "sand_disks_do_not_move", 1 }, { "cannot_stun", 1 }
        };
        return plan;
    }
}

POE_TEST("Sand Disk area adds to common area only for the disk and leaves movement unsupported")
{
    StatSnapshot snapshot;
    snapshot.grantedSkills.push_back(SandPlan());
    snapshot.gemGeneration = 1;
    snapshot.poe2Passives = true;
    auto& p = snapshot.passiveAilments;
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("Sand Disks have 20% reduced Area of Effect", p));
    p.choiceRules = true;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Sand Disks have 6% increased Area of Effect", p));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Sand Disks have 16.5% reduced Area of Effect", p));
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("Sand Disks have 44 reduced Area of Effect", p));
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("Sand Disks have 12% reduced Area Damage", p));
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("30% reduced Sand Disk Travel Distance", p));
    POE_CHECK(PassiveStatParser::IsPoe2Drawback("30% reduced Sand Disk Travel Distance"));
    POE_CHECK(!PassiveStatParser::IsPoe2Drawback("20% increased Sand Disk Travel Distance"));
    POE_CHECK(PassiveStatParser::IsPoe2Drawback("Sand Disks have 16.5% reduced Area of Effect"));
    POE_CHECK_NEAR(p.sandDiskAreaIncPct, -10.5, 1e-8);
    snapshot.grantedAreaMultiplier = 1.105;
    const auto disk = SandDisk::FromSnapshot(snapshot);
    POE_CHECK(disk);
    POE_CHECK_NEAR(disk->areaMultiplier, 1.0, 1e-8);
    POE_CHECK_NEAR(disk->RadiusSkyrim(0), 150.0, 1e-8);
    POE_CHECK_NEAR(snapshot.grantedAreaMultiplier, 1.105, 1e-8);
    p.sandDiskAreaIncPct = -125.0;
    POE_CHECK(!SandDisk::FromSnapshot(snapshot));
}

POE_TEST("Sand of the Dunes requires its actual 1.0 choice and stops on refund")
{
    StatSnapshot snapshot;
    snapshot.grantedSkills.push_back(SandPlan());
    POE_CHECK(!SandDisk::FromSnapshot(snapshot));
    snapshot.gemGeneration = 1;
    snapshot.poe2Passives = true;
    POE_CHECK(!SandDisk::FromSnapshot(snapshot));
    snapshot.passiveAilments.choiceRules = true;
    POE_CHECK(SandDisk::FromSnapshot(snapshot));
    auto& plan = snapshot.grantedSkills.front();
    plan.sources.front().effectId = 49529;
    POE_CHECK(!SandDisk::FromSnapshot(snapshot));
    plan.sources.front().effectId = 52303;
    plan.reason = "deferred";
    POE_CHECK(!SandDisk::FromSnapshot(snapshot));
    plan.reason.clear();
    POE_CHECK(SandDisk::FromSnapshot(snapshot));
    snapshot.grantedSkills.clear();
    POE_CHECK(!SandDisk::FromSnapshot(snapshot));
}

POE_TEST("Sand of the Dunes refuses incomplete or incompatible plans")
{
    auto plan = SandPlan();
    const auto& stats = plan.statSets.front().stats;
    for (const auto& [name, value] : stats) {
        auto broken = plan;
        broken.statSets.front().stats.erase(name);
        POE_CHECK(!SandDisk::FromPlan(broken, 1, 1));
        broken.statSets.front().stats[name] = value + 1;
        POE_CHECK(!SandDisk::FromPlan(broken, 1, 1));
    }
    plan.cooldownMs = 1;
    POE_CHECK(!SandDisk::FromPlan(plan, 1, 1));
    plan.cooldownMs = 0;
    plan.reservation = 1;
    POE_CHECK(!SandDisk::FromPlan(plan, 1, 1));
    plan.reservation = 0;
    plan.costs.push_back({ "Mana", 1 });
    POE_CHECK(!SandDisk::FromPlan(plan, 1, 1));
    POE_CHECK(!SandDisk::FromPlan(SandPlan(), 0, 1));
    POE_CHECK(!SandDisk::FromPlan(SandPlan(), 1, std::numeric_limits<double>::infinity()));
}

POE_TEST("Sand Disk pulses once per 150 ms and grows in area over 1400 ms of base duration")
{
    auto plan = SandPlan();
    auto disk = SandDisk::FromPlan(plan, 1, 1).value();
    POE_CHECK_NEAR(disk.RadiusSkyrim(0), 150.0, 1e-8);
    POE_CHECK_NEAR(disk.RadiusSkyrim(700), 190.0, 1e-8);
    POE_CHECK_NEAR(disk.RadiusSkyrim(1400), 230.0, 1e-8);
    POE_CHECK(!disk.Advance(0.149).count);
    auto pulse = disk.Advance(0.001);
    POE_CHECK(pulse.first == 1 && pulse.count == 1);
    POE_CHECK(!disk.Advance(-1.0).count && !disk.Advance(0.0).count);
    std::uint32_t count = 1;
    for (int i = 0; i < 5; ++i) {
        pulse = disk.Advance(0.25);
        POE_CHECK(pulse.first == count + 1);
        count += pulse.count;
    }
    POE_CHECK(count == 9 && disk.Expired() && disk.Advance(0.25).count == 0);
    auto extended = SandDisk::FromPlan(plan, 4, 2).value();
    POE_CHECK_NEAR(extended.RadiusSkyrim(0), 300.0, 1e-8);
    POE_CHECK_NEAR(extended.RadiusSkyrim(1400), 470.0, 1e-8);
    POE_CHECK_NEAR(extended.RadiusSkyrim(2800), extended.RadiusSkyrim(1400), 1e-8);
    count = 0;
    for (int i = 0; i < 28; ++i) count += extended.Advance(0.1).count;
    POE_CHECK(count == 18 && extended.Expired());
}

POE_TEST("Sand Disk rolls the granted attack independently of the original stun hit and attack speed")
{
    auto plan = SandPlan();
    StatSnapshot stats;
    const auto physical = static_cast<std::size_t>(DamageType::Physical);
    stats.grantedAttackBase.byType[physical] = { 80.0, 120.0 };
    stats.grantedAttackCritChancePct = 25;
    stats.grantedAttackCritMultiplier = 2;
    stats.nativeHits.attackSpeedIncPct = 100;
    const auto level1 = SandDisk::FromPlan(plan, 1, 1).value();
    POE_CHECK_NEAR(RollSandDiskAttack(level1, stats, 0.5, 0.25).base.TotalAverage(), 20.0, 1e-8);
    plan.level = 20;
    plan.statSets.front().baseMultiplier = -4200;
    const auto level20 = SandDisk::FromPlan(plan, 1, 1).value();
    stats.rage = 10;
    auto hit = RollSandDiskAttack(level20, stats, 0.5, 0.24);
    POE_CHECK(hit.critical);
    POE_CHECK_NEAR(hit.base.TotalAverage(), 58.0 * 1.1 * 2, 1e-8);
    stats.nativeHits.attackIncPct[physical] = 10;
    stats.nativeHits.attackAreaIncPct = 20;
    stats.nativeHits.meleeIncPct = stats.nativeHits.projectileIncPct = stats.nativeHits.triggeredSpellIncPct = 50;
    TargetAilmentHitDamage conditions;
    ApplyNativeHitBonuses(hit.base, stats, { .attack = true, .area = true, .triggered = true }, false, false, conditions);
    POE_CHECK_NEAR(hit.base.TotalAverage(), 58.0 * 1.1 * 2 * 1.3, 1e-8);
    plan.level = 40;
    plan.statSets.front().baseMultiplier = 3200;
    stats.resoluteTechnique = true;
    const auto high = RollSandDiskAttack(SandDisk::FromPlan(plan, 1, 1).value(), stats, 0.5, 0);
    POE_CHECK(!high.critical);
    POE_CHECK_NEAR(high.base.TotalAverage(), 132.0 * 1.1, 1e-8);
}

POE_TEST("A real heavy stun triggers once and Sand Disk cannot chain stuns or suppress other ailments")
{
    AilmentSystem system;
    HitAilmentInput hit;
    hit.heavyStunHitPoe = 1000.0;
    hit.targetPoiseThresholdPoe = 100.0;
    POE_CHECK(system.ApplyHitAilmentsAt(1, hit, 1.0, false).appliedHeavyStun);
    POE_CHECK(!system.ApplyHitAilmentsAt(1, hit, 1.1, false).appliedHeavyStun);
    hit.skill.cannotStun = true;
    hit.physHitPoe = 1000;
    hit.bleedChancePct = 100;
    const auto disk = system.ApplyHitAilmentsAt(2, hit, 1.15, false);
    POE_CHECK(disk.appliedBleed && !disk.appliedHeavyStun);
    const auto* state = system.GetState(2);
    POE_CHECK(state && state->poise[static_cast<std::size_t>(PoiseKind::HeavyStun)].ratio == 0.0);
}
