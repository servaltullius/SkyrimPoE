#include "test_harness.h"

#include "core/ChayulaFlames.h"
#include "core/MonsterModSystem.h"
#include "core/TimedRecovery.h"
#include "core/StatEngine.h"

#include <filesystem>

namespace
{
    using namespace SkyrimPoE::Core;

    GrantedSkillPlan BreachPlan()
    {
        GrantedSkillPlan plan;
        plan.id = ChayulaRules::kSkill;
        plan.activation = "persistent";
        plan.level = 20;
        plan.enabled = true;
        plan.sources.push_back(ChayulaRules::kSource);
        auto& set = plan.statSets.emplace_back();
        set.id = plan.id;
        set.stats = {
            { "skill_desired_amount_override", 1 }, { "breach_flame_mana_leech_%", 20 },
            { "breach_flame_life_leech_%", 20 }, { "breach_flame_chaos_addition_%", 7 },
            { "breach_flame_spawn_radius", 35 }, { "base_remnant_duration_ms", 25000 },
            { "breach_walk_base_visibility_range", 50 }, { "breach_flame_spawn_rate_ms", 1210 },
            { "remnant_effect_+%", 50 }
        };
        return plan;
    }

    StatSnapshot BreachStats()
    {
        StatSnapshot stats;
        stats.gemGeneration = 1;
        stats.passiveAilments.choiceRules = stats.poe2Passives = true;
        stats.grantedSkills.push_back(BreachPlan());
        return stats;
    }
}

POE_TEST("Flame leech takes the stronger rate for one second per resource. Recoup stays independent")
{
    using enum RecoveryResource;
    TimedRecovery pool;
    constexpr RecoveryAmounts cap{ 20, 20, 10 };
    pool.AddLeech(Life, 10, 100, 1);
    pool.AddRecoup(Life, 5, 1);
    pool.AddFlame(Life, 40);
    pool.AddFlame(Mana, 20);
    double life{};
    auto step = pool.Advance(0.5, cap, &life);
    POE_CHECK_NEAR(life, 20, 1e-9);
    POE_CHECK_NEAR(step[0], 22.5, 1e-9);
    POE_CHECK_NEAR(step[1], 10, 1e-9);
    pool.AddFlame(Life, 30);
    pool.StopLeech(Mana);
    POE_CHECK(!pool.IsLeeching(Mana));
    step = pool.Advance(1.5, cap, &life);
    POE_CHECK_NEAR(life, 36, 1e-9);
    POE_CHECK_NEAR(step[0], 38.5, 1e-9);
    POE_CHECK(step[1] == 0);
    pool.AddFlame(Life, 28);
    pool.AddFlame(Life, 40);
    pool.AddFlame(Life, 40);
    POE_CHECK_NEAR(pool.Advance(0.25, cap)[0], 10, 1e-9);
    pool.ClearFlames();
    POE_CHECK_NEAR(pool.Advance(0.25, cap)[0], 0.5, 1e-9);
    pool.StopLeech(Life);
    POE_CHECK(!pool.Active());
}

POE_TEST("Waking Dream verifies the grant and Lucid Dreaming applies both common modifiers once")
{
    auto stats = BreachStats();
    auto rules = ChayulaRules::FromSnapshot(stats);
    POE_CHECK(rules && rules->enabled && rules->period == 1.21 && rules->lifetime == 25 &&
        rules->radiusMetres == 3.5 && rules->revealMetres == 5 && rules->rangeMetres == 1);
    POE_CHECK(rules->Draw(0) == FlameColour::Red && rules->Draw(0.45) == FlameColour::Blue &&
        rules->Draw(0.98) == FlameColour::Purple && rules->extraChaosPct == 10 && rules->leechPct == 30);
    auto& p = stats.passiveAilments;
    p.remnantEffectIncPct = p.remnantRangeIncPct = 50;
    p.purpleFlamesOnly = true;
    rules = ChayulaRules::FromSnapshot(stats);
    POE_CHECK(rules && rules->Draw(0) == FlameColour::Purple && rules->extraChaosPct == 14 &&
        rules->leechPct == 40 && rules->rangeMetres == 1.5);
    p.redFlamesOnly = true;
    POE_CHECK(!ChayulaRules::FromSnapshot(stats));
    p.purpleFlamesOnly = false;
    stats.grantedSkills.front().sources.front().effectId = 56331;
    POE_CHECK(!ChayulaRules::FromSnapshot(stats));
}

POE_TEST("Flame generation, red and blue rewards, and purple per-stack rounding, expiry and cap")
{
    auto r = *ChayulaRules::FromSnapshot(BreachStats());
    ChayulaFlames pool;
    POE_CHECK(pool.Advance(r, 1.2) == 0 && pool.Advance(r, 0.011) == 1);
    POE_CHECK(pool.Advance(r, 2.42) == 2);
    r.twiceChance = 15;
    auto reward = pool.Collect(r, FlameColour::Red, 14.999);
    POE_CHECK(reward.lifePct == 60 && reward.manaPct == 0 && !reward.stacks);
    reward = pool.Collect(r, FlameColour::Blue, 15);
    POE_CHECK(reward.manaPct == 30 && reward.lifePct == 0 && !reward.stacks);
    r.colour = FlameColour::Purple;
    POE_CHECK(pool.Collect(r, FlameColour::Blue, 0).manaPct == 0);
    POE_CHECK(pool.Collect(r, FlameColour::Purple, 0).stacks == 2);
    POE_CHECK(pool.Count() == 2 && pool.ExtraChaosPct() == 20);
    (void)pool.Advance(r, 1);
    for (int i = 0; i < 9; ++i) POE_CHECK(pool.Collect(r, FlameColour::Purple, 50).stacks == 1);
    POE_CHECK(pool.Count() == 10 && pool.ExtraChaosPct() == 100);
    (void)pool.Advance(r, 7.01);
    POE_CHECK(pool.Count() == 9 && pool.ExtraChaosPct() == 90);
    (void)pool.Advance(r, 1);
    POE_CHECK(pool.Count() == 0 && pool.ExtraChaosPct() == 0);
    (void)pool.Collect(r, FlameColour::Purple, 1);
    r.enabled = false;
    POE_CHECK(pool.Advance(r, 1) == 0 && pool.Count() == 0);
    POE_CHECK(pool.Collect(r, FlameColour::Purple, 1).stacks == 0);
}

POE_TEST("A live purple buff adds chaos once per source and disappears on disable or non-purple selection")
{
    DataPack pack;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
    Config cfg;
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->passives.choiceRules = input->passives.poe2 = true;
    input->exileLevel = 90;
    input->grantedSkills.push_back(BreachPlan());
    input->slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Spark", .level = 20 } };
    input->enforceGemReadiness = false;
    cfg.enforceGemRequirements = false;
    auto engine = std::make_unique<StatEngine>();
    const auto build = [&] {
        engine->SetLayer1(*input);
        POE_CHECK(engine->RebuildIfDirty(pack, cfg));
        return engine->GetSnapshot();
    };
    const auto before = build();
    engine->SetPurpleFlames(2, 28);
    const auto after = build();
    POE_CHECK(before->flameChaosPct == 0 && after->flameChaosPct == 28 && after->flameStacks == 2);
    for (const auto& row : after->passiveAilments.extraDamage.gain)
        POE_CHECK(row[static_cast<std::size_t>(DamageType::Chaos)] == 28);
    input->passives.redFlamesOnly = true;
    POE_CHECK(build()->flameChaosPct == 0);
    input->passives.redFlamesOnly = false;
    input->grantedSkills.front().enabled = false;
    POE_CHECK(build()->flameChaosPct == 0);
    input->grantedSkills.clear();
    POE_CHECK(build()->flameChaosPct == 0);
}

POE_TEST("Leyline increases hit and damage over time on PoE2 only, while Withering Disintegration still blocks DoT")
{
    MonsterHitResistance res;
    res.leylineMorePct = 29;
    auto factor = [&] { return MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Physical, res); };
    POE_CHECK(factor() == 1);
    res.poe2 = true;
    POE_CHECK_NEAR(factor(), 1.29, 1e-9);
    res.isDamageOverTime = true;
    POE_CHECK_NEAR(factor(), 1.29, 1e-9);
    res.witheringDisintegration = true;
    POE_CHECK(factor() == 0);
}
