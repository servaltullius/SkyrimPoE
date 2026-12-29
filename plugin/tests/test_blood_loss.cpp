#include "test_harness.h"

#include "core/BloodLoss.h"
#include "core/MonsterModSystem.h"
#include "core/StatEngine.h"

#include <limits>

namespace
{
    using namespace SkyrimPoE::Core;

    GrantedSkillPlan ArenaBlood(std::uint8_t level = 1)
    {
        GrantedSkillPlan plan;
        plan.id = "WeaponmasterBloodLossReservationPlayer";
        plan.level = level;
        plan.activation = "persistent";
        plan.sources.push_back({ 30726, 49529 });
        auto& set = plan.statSets.emplace_back();
        set.id = plan.id;
        set.stats = {
            { "skill_grants_%_of_physical_hit_damage_you_deal_causes_additional_blood_loss", 20 },
            { "skill_desired_amount_override", 1 },
            { "skill_grants_leech_life_equal_to_%_blood_loss_consumed", 10.0 + (level + 1) / 2 },
            { "skill_grants_leech_%_blood_loss_of_target_on_kill", 25.0 + level / 2 }
        };
        return plan;
    }
}

POE_TEST("Blood of the Arena requires an enabled 1.0 Pit Fighter grant")
{
    StatSnapshot stats;
    auto& plan = stats.grantedSkills.emplace_back(ArenaBlood());
    POE_CHECK(BloodLossRules::FromPlan(plan));
    plan.enabled = true;
    POE_CHECK(!BloodLossRules::FromSnapshot(stats));
    stats.gemGeneration = 1;
    stats.poe2Passives = true;
    POE_CHECK(!BloodLossRules::FromSnapshot(stats));
    stats.passiveAilments.choiceRules = true;
    POE_CHECK(BloodLossRules::FromSnapshot(stats));
    plan.enabled = false;
    POE_CHECK(!BloodLossRules::FromSnapshot(stats));
    plan.enabled = true;
    plan.reason = "deferred";
    POE_CHECK(!BloodLossRules::FromSnapshot(stats));
    plan.reason.clear();
    plan.sources.front().effectId = 52303;
    POE_CHECK(!BloodLossRules::FromSnapshot(stats));
    plan.sources.front() = { 30726, 49529 };
    POE_CHECK(BloodLossRules::FromSnapshot(stats));
    stats.grantedSkills.clear();
    POE_CHECK(!BloodLossRules::FromSnapshot(stats));
}

POE_TEST("Blood of the Arena validates every stat and never waives costs or restrictions")
{
    const auto plan = ArenaBlood(20);
    for (const auto& [name, value] : plan.statSets.front().stats) {
        auto changed = plan;
        changed.statSets.front().stats.erase(name);
        POE_CHECK(!BloodLossRules::FromPlan(changed));
        changed.statSets.front().stats[name] = value + 1;
        POE_CHECK(!BloodLossRules::FromPlan(changed));
    }
    auto changed = plan;
    changed.activation = "builtIn";
    POE_CHECK(!BloodLossRules::FromPlan(changed));
    changed = plan;
    changed.reservation = 1;
    POE_CHECK(!BloodLossRules::FromPlan(changed));
    changed = plan;
    changed.weaponRequirement = "Sword";
    POE_CHECK(!BloodLossRules::FromPlan(changed));
    changed = plan;
    changed.costs.push_back({ "Mana", 5 });
    POE_CHECK(!BloodLossRules::FromPlan(changed));
    POE_CHECK(!BloodLossRules::FromPlan(ArenaBlood(0)));
    POE_CHECK(!BloodLossRules::FromPlan(ArenaBlood(41)));
    const auto first = BloodLossRules::FromPlan(ArenaBlood()).value();
    const auto twentieth = BloodLossRules::FromPlan(plan).value();
    const auto last = BloodLossRules::FromPlan(ArenaBlood(40)).value();
    POE_CHECK(first.physicalHitPct == 20 && first.consumedLeechPct == 11 && first.killingBlowLeechPct == 25);
    POE_CHECK(twentieth.consumedLeechPct == 20 && twentieth.killingBlowLeechPct == 35);
    POE_CHECK(last.consumedLeechPct == 30 && last.killingBlowLeechPct == 45);
}

POE_TEST("Blood Loss tracks actual physical health damage after resistance and ES")
{
    const auto rules = BloodLossRules::FromPlan(ArenaBlood()).value();
    MonsterProfile target;
    MonsterHitResistance resist;
    resist.poe2 = true;
    resist.mapElementalPct = 50;
    DamagePacket hit;
    hit.byType[static_cast<std::size_t>(DamageType::Physical)] = { 60, 60 };
    hit.byType[static_cast<std::size_t>(DamageType::Fire)] = { 40, 40 };
    resist.hitTypes = &hit;
    target.currentEsSkyrim = 10;
    const auto mixed = MonsterModSystem::ApplyPlayerHitToMonster(target, 100, DamageType::Fire, false, resist);
    POE_CHECK_NEAR(mixed.remainingHealthDamage, 70, 1e-8);
    POE_CHECK_NEAR(mixed.physicalHealthDamage, 60, 1e-8);
    POE_CHECK_NEAR(mixed.PhysicalDealt(), 60, 1e-8);  // 화염 저항이 화염만 줄인다. 흡수는 물리 60을 센다
    BloodLossPool pool;
    // The engine accepted only 35 health damage. The 30 physical damage produces 6 Blood Loss.
    POE_CHECK(!pool.Record(rules, 100, 65, 100,
        mixed.physicalHealthDamage / mixed.remainingHealthDamage, false, false));
    POE_CHECK_NEAR(pool.Amount(), 6, 1e-8);
    target.currentEsSkyrim = 90;
    const auto shield = MonsterModSystem::ApplyPlayerHitToMonster(target, 100, DamageType::Physical, false, resist);
    POE_CHECK(shield.hadAnyImpact && !shield.remainingHealthDamage && !shield.physicalHealthDamage);
    POE_CHECK_NEAR(shield.absorbedByEs, 80, 1e-8);
    POE_CHECK_NEAR(shield.PhysicalDealt(), 60, 1e-8);  // 실드가 막은 물리 피해도 흡수에 센다
    POE_CHECK(!pool.Record(rules, 65, 65, 100, 1, false, false));
    POE_CHECK_NEAR(pool.Amount(), 6, 1e-8);
    resist.hitTypes = nullptr;
    resist.isDamageOverTime = true;
    const auto bleed = MonsterModSystem::ApplyPlayerHitToMonster(target, 10, DamageType::Physical, true, resist);
    POE_CHECK_NEAR(bleed.physicalHealthDamage, 10, 1e-8);
    POE_CHECK(!pool.Record(rules, 65, 55, 100, 1, true, false));
    POE_CHECK(!pool.Record(rules, 55, 45, 100, 0, true, false));
    POE_CHECK_NEAR(pool.Amount(), 16, 1e-8);
}

POE_TEST("Blood Loss shrinks on healing, cannot return on a later hit or transfer between actors")
{
    const auto rules = BloodLossRules::FromPlan(ArenaBlood()).value();
    BloodLossPool first;
    BloodLossPool second;
    POE_CHECK(!first.Record(rules, 100, 30, 100, 1, true, false));
    POE_CHECK_NEAR(first.Amount(), 70, 1e-8);
    first.Clamp(80, 100);
    POE_CHECK_NEAR(first.Amount(), 20, 1e-8);
    POE_CHECK(!first.Record(rules, 95, 45, 100, 1, false, false));
    POE_CHECK_NEAR(first.Amount(), 15, 1e-8);
    POE_CHECK(!second.Record(rules, 100, 0, 100, 0, false, true));
    first.Clamp(45, 50);
    POE_CHECK_NEAR(first.Amount(), 5, 1e-8);
    first.Clamp(50, 50);
    POE_CHECK(!first.Amount());
    POE_CHECK(!first.Record(rules, 100, 30, 100, 1, true, false));
    first.Clamp(std::numeric_limits<double>::quiet_NaN(), 100);
    POE_CHECK(!first.Amount());
}

POE_TEST("Only the actual Killing Blow leeches, after adding its own physical damage and excluding overkill")
{
    const auto rules = BloodLossRules::FromPlan(ArenaBlood()).value();
    BloodLossPool pool;
    POE_CHECK(!pool.Record(rules, 100, 40, 100, 1, true, false));
    POE_CHECK_NEAR(pool.Record(rules, 40, -500, 100, 1, false, true), (60 + 8) * 0.25, 1e-8);
    POE_CHECK(!pool.Amount());
    POE_CHECK(!pool.Record(rules, 0, -500, 100, 1, false, true));
    // A physical weapon hit then a lethal elemental enchantment. Each HP interval only once.
    POE_CHECK(!pool.Record(rules, 100, 20, 100, 1, false, false));
    POE_CHECK_NEAR(pool.Record(rules, 20, 0, 100, 0, false, true), 4, 1e-8);
    POE_CHECK(!pool.Record(rules, 100, 20, 100, 1, false, false));
    POE_CHECK(!pool.Record(rules, 20, 0, 100, 1, true, true));
    POE_CHECK(!pool.Amount());
    POE_CHECK(!pool.Record(rules, 100, 0, 100, 1, false, false));  // Not dead (e.g. protected).
    POE_CHECK(!pool.Record(rules, 100, 10, 100, 1, false, true));  // No observed zero life.
    POE_CHECK(!pool.Amount());
}

POE_TEST("Blood Loss consumption is explicit and leeches only what the consumer used")
{
    const auto rules = BloodLossRules::FromPlan(ArenaBlood(20)).value();
    BloodLossPool pool;
    POE_CHECK(!pool.Record(rules, 100, 20, 100, 1, true, false));
    POE_CHECK(!pool.Consume(rules, -10, 20, 100).leech);
    POE_CHECK(!pool.Consume(rules, std::numeric_limits<double>::infinity(), 20, 100).leech);
    POE_CHECK_NEAR(pool.Amount(), 80, 1e-8);
    const auto used = pool.Consume(rules, 20, 20, 100);
    POE_CHECK_NEAR(used.consumed, 20, 1e-8);
    POE_CHECK_NEAR(used.leech, 4, 1e-8);
    const auto rest = pool.Consume(rules, 500, 65, 100);
    POE_CHECK_NEAR(rest.consumed, 35, 1e-8);
    POE_CHECK_NEAR(rest.leech, 7, 1e-8);
    POE_CHECK(!pool.Amount());
    POE_CHECK(!pool.Record(rules, 65, 0, 100, 0, false, true));
}
