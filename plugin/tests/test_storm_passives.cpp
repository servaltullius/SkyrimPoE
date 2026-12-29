#include "test_harness.h"

#include "core/AilmentSystem.h"
#include "core/MonsterModSystem.h"
#include "core/RulesPack.h"
#include "core/StatEngine.h"
#include "core/StormPassives.h"
#include "core/Totems.h"

#include <algorithm>
#include <array>
#include <initializer_list>
#include <vector>

using namespace SkyrimPoE::Core;

namespace
{
    // Text from the development tree, independently of the parser's lookup table.
    const std::map<int, std::vector<std::string>> stormNodes{
        { 261, { "40% increased Duration of Poisons you inflict against Slowed Enemies" } },
        { 2814, { "4% increased Area of Effect for Attacks per Enemy you've Ignited in the past 8 seconds, up to 40%" } },
        { 2857, { "Targets can be affected by two of your Shocks at the same time", "25% less Magnitude of Shock you inflict" } },
        { 3698, { "Enemies in Jagged Ground you create take 10% increased Damage" } },
        { 5108, { "Attacks with One-Handed Weapons have 15% increased Chance to inflict Ailments" } },
        { 5332, { "Gain immunity to an Elemental Ailment if you have more socketed Support Gems of one colour than any other:", "Red: Ignite", "Green: Shock", "Blue: Chill" } },
        { 6655, { "Attack Hits Aggravate any Bleeding on targets which is older than 4 seconds" } },
        { 8273, { "25% chance on Consuming a Shock on an Enemy to reapply it" } },
        { 11578, { "Shocking Hits have a 50% chance to also Shock enemies in a 1.5 metre radius" } },
        { 12611, { "20% increased Damage for each type of Elemental Ailment on Enemy" } },
        { 13673, { "25% increased Chill Duration on Enemies" } },
        { 14515, { "15% increased Magnitude of Jagged Ground you create" } },
        { 15839, { "10% increased duration of Ailments on Beasts" } },
        { 15986, { "20% reduced Poison Duration", "Targets can be affected by +1 of your Poisons at the same time" } },
        { 17330, { "20% chance for Bleeding to be Aggravated when Inflicted against Enemies on Jagged Ground", "40% increased Jagged Ground Duration" } },
        { 21744, { "15% increased Magnitude of Jagged Ground you create" } },
        { 29074, { "Double the number of your Poisons that targets can be affected by at the same time", "50% less Poison Duration" } },
        { 32858, { "35% increased Magnitude of Ignite against Poisoned enemies" } },
        { 33137, { "10% increased Jagged Ground Duration" } },
        { 36894, { "10% increased Jagged Ground Duration" } },
        { 38329, { "20% reduced Freeze Duration on Enemies", "Enemies Frozen by you take 20% increased Cold Damage" } },
        { 38628, { "10% increased Poison Duration for each Poison you have inflicted Recently, up to a maximum of 100%" } },
        { 39640, { "All Damage from Hits Contributes to Chill Magnitude", "All Damage from Hits Contributes to Shock Chance" } },
        { 42959, { "60% increased Magnitude of Poison you inflict on targets that are not Poisoned" } },
        { 43139, { "20% increased Damage for each type of Elemental Ailment on Enemy" } },
        { 43778, { "10% increased Jagged Ground Duration" } },
        { 44746, { "40% more Immobilisation buildup" } },
        { 47733, { "Attacks with One-Handed Weapons have 15% increased Chance to inflict Ailments" } },
        { 48925, { "8% increased Skill Effect Duration per Enemy you've Frozen in the past 8 seconds, up to 40%" } },
        { 61927, { "15% increased Magnitude of Jagged Ground you create" } },
        { 61938, { "15% increased Magnitude of Jagged Ground you create" } },
        { 61985, { "Targets can be affected by two of your Chills at the same time", "Your Chills can Slow targets by up to a maximum of 35%", "25% less Magnitude of Chill you inflict" } },
        { 63759, { "Targets can be affected by +1 of your Poisons at the same time", "20% reduced Magnitude of Poison you inflict" } },
    };

    PassiveStatTotals StormStats(std::initializer_list<int> ids)
    {
        PassiveStatTotals p;
        p.poe2 = p.choiceRules = true;
        for (auto id : ids) {
            const auto& lines = stormNodes.at(id);
            POE_CHECK(ValidStormNode(lines, false, id));
            POE_CHECK(!PassiveStatParser::LeavesOnlyPoe2Drawbacks(lines, true));
            for (const auto& line : lines) POE_CHECK(PassiveStatParser::ParsePoe2Line(line, p));
        }
        return p;
    }

    HitAilmentInput StormHit(const PassiveStatTotals& p)
    {
        HitAilmentInput h;
        h.storm = &p.storm;
        h.modifiers = p.ailments;
        h.targetPoiseThresholdPoe = 10000;
        h.additionalPoisonStacks = p.storm.ExtraPoisons(p.additionalPoisonStacks);
        return h;
    }
}

POE_TEST("Storm choice nodes parse as complete bundles and do not activate in 0.5")
{
    for (const auto& [id, lines] : stormNodes) {
        const auto p = StormStats({ id });
        POE_CHECK(!PassiveStatParser::Describe(p).empty());
        if (lines.size() == 1) continue;
        for (std::size_t n = 0; n < lines.size(); ++n) {
            auto partial = lines;
            partial.erase(partial.begin() + n);
            POE_CHECK(!ValidStormNode(partial, false, id));
            auto changed = lines;
            changed[n] += " when stunned";
            POE_CHECK(!ValidStormNode(changed, false, id));
        }
    }
    POE_CHECK(!ValidStormNode(stormNodes.at(15986), false, 63759));
    POE_CHECK(!ValidStormNode(stormNodes.at(63759), false, 15986));
    PassiveStatTotals old;
    old.poe2 = true;
    for (auto id : { 61985, 2857, 39640, 29074, 5332 })
        for (const auto& line : stormNodes.at(id)) POE_CHECK(!PassiveStatParser::ParsePoe2Line(line, old));
    POE_CHECK(!old.storm.HeavySnows());
    auto a = StormStats({ 33137, 44746, 12611 });
    a.Merge(StormStats({ 17330, 61985, 2857 }));
    POE_CHECK(a.storm.jaggedDuration == 50 && a.storm.jaggedBleedChance == 20);
    POE_CHECK(a.storm.HeavySnows() && a.storm.StrikeTwice() && a.storm.moreBuildup);
}

POE_TEST("Heavy Snows checks the unrounded reduced magnitude before the per-layer cap")
{
    const auto p = StormStats({ 13673, 61985 });
    auto h = StormHit(p);
    AilmentSystem s;
    h.coldHitPoe = 39.9;
    POE_CHECK(!s.ApplyHitAilmentsAt(1, h, 0, false).appliedChill);
    h.coldHitPoe = 40;
    POE_CHECK(s.ApplyHitAilmentsAt(1, h, 0, false).appliedChill);
    POE_CHECK_NEAR(s.ChillSlowRatio(1), 0.30, 1e-12);
    POE_CHECK_NEAR(s.GetState(1)->chillRemaining, 10.0, 1e-12);
    s.ApplyHitAilmentsAt(1, h, 0, false);
    POE_CHECK_NEAR(s.ChillSlowRatio(1), 0.60, 1e-12);
    h.coldHitPoe = 48;
    s.ApplyHitAilmentsAt(2, h, 0, false);
    POE_CHECK_NEAR(s.ChillSlowRatio(2), 0.35, 1e-12);
    s.ApplyHitAilmentsAt(2, h, 0, false);
    POE_CHECK_NEAR(s.ChillSlowRatio(2), 0.70, 1e-12);
    POE_CHECK_NEAR(s.ChillSlowRatio(1), 0.60, 1e-12);
    h.coldHitPoe = 20;
    h.skill.chillEffectMorePct = 100;
    s.ApplyHitAilmentsAt(3, h, 0, false);
    POE_CHECK_NEAR(s.ChillSlowRatio(3), 0.30, 1e-12);
    const auto baseline = StormStats({ 13673 });
    h = StormHit(baseline);
    h.coldHitPoe = 100;
    s.ApplyHitAilmentsAt(4, h, 0, false);
    s.ApplyHitAilmentsAt(4, h, 0, false);
    POE_CHECK_NEAR(s.ChillSlowRatio(4), 0.50, 1e-12);
    POE_CHECK_NEAR(s.GetState(4)->chillRemaining, 10, 1e-12);
}

POE_TEST("Heavy Snows applies the same threshold to chilled ground and never counts a ground pulse as a cold hit")
{
    const auto base = StormStats({13673});
    const auto snow = StormStats({13673, 61985});
    AilmentSystem s;
    auto h = StormHit(base);
    h.skill.chilledGroundSeconds = 1;
    POE_CHECK(s.ApplyHitAilmentsAt(1, h, 0, false).appliedChill);
    POE_CHECK_NEAR(s.ChillSlowRatio(1), 0.30, 1e-12);
    POE_CHECK_NEAR(s.GetState(1)->chillRemaining, 1.25, 1e-12);

    h = StormHit(snow);
    h.skill.chilledGroundSeconds = 1;
    POE_CHECK(!s.ApplyHitAilmentsAt(2, h, 0, false).appliedChill);
    POE_CHECK(s.ChillSlowRatio(2) == 0);
    h.coldHitPoe = 48;
    h.ailmentMagnitudeIncPct = 33;  // 30 * 1.33 * 0.75 = 29.925
    POE_CHECK(!s.ApplyHitAilmentsAt(2, h, 0, false).appliedChill);
    h.ailmentMagnitudeIncPct = 34;
    POE_CHECK(s.ApplyHitAilmentsAt(2, h, 0, false).appliedChill);
    POE_CHECK_NEAR(s.ChillSlowRatio(2), 0.3015, 1e-12);
    POE_CHECK_NEAR(s.GetState(2)->chillRemaining, 1.25, 1e-12);
    h.skill.chilledGroundSeconds = 0;
    h.ailmentMagnitudeIncPct = 0;
    POE_CHECK(s.ApplyHitAilmentsAt(2, h, 0, false).appliedChill);
    POE_CHECK_NEAR(s.ChillSlowRatio(2), 0.6515, 1e-12);
    h.skill.chilledGroundSeconds = 1;
    POE_CHECK(!s.ApplyHitAilmentsAt(2, h, 0, false).appliedChill);
    POE_CHECK_NEAR(s.ChillSlowRatio(2), 0.6515, 1e-12);
}

POE_TEST("Heavy Snows retains weaker chills across expiry and applies the target grade only once")
{
    const auto p = StormStats({ 61985 });
    auto h = StormHit(p);
    AilmentSystem s;
    const auto add = [&](double raw, double duration) {
        h.coldHitPoe = raw;
        h.modifiers[static_cast<std::size_t>(AilmentKind::Chill)].durationIncPct = duration;
        s.ApplyHitAilmentsAt(1, h, 0, false);
    };
    add(40, 0);
    add(48, -75);
    add(32 / 0.75, -50);
    POE_CHECK_NEAR(s.ChillSlowRatio(1), 0.67, 1e-12);
    s.AdvanceActorTo(1, 2, false);
    POE_CHECK_NEAR(s.ChillSlowRatio(1), 0.62, 1e-12);
    s.AdvanceActorTo(1, 4, false);
    POE_CHECK_NEAR(s.ChillSlowRatio(1), 0.30, 1e-12);
    s.AdvanceActorTo(1, 8, false);
    POE_CHECK(s.ChillSlowRatio(1) == 0);
    const double expected[]{ 0.70, 0.595, 0.49, 0.35, 0.35 };
    for (unsigned index = 0; index < 5; ++index) {
        const unsigned id = index + 2;
        h.targetRarity = index == 0 ? MonsterRarity::Normal : index == 1 ? MonsterRarity::Magic : MonsterRarity::Rare;
        h.isBossOrDragon = index == 3;
        h.isMapBoss = index == 4;
        h.coldHitPoe = 48;
        s.ApplyHitAilmentsAt(id, h, 0, false);
        s.ApplyHitAilmentsAt(id, h, 0, false);
        POE_CHECK_NEAR(s.ChillSlowRatio(id), expected[index], 1e-12);
    }
}

POE_TEST("Strike Twice and Shaper of Storms count each element once without enabling freeze")
{
    AilmentSystem s;
    const auto p = StormStats({ 2857, 39640, 8273, 11578 });
    auto h = StormHit(p);
    h.physHitPoe = 20;
    h.chaosHitPoe = 10;
    h.fireHitPoe = 10;
    h.starforgeShock = h.chaosContributesToShock = h.chaosContributesToIgnite = true;
    h.shockRoll01 = 0.11;
    POE_CHECK(!s.ApplyHitAilmentsAt(1, h, 0, false).appliedShock);
    h.shockRoll01 = 0.09;
    auto applied = s.ApplyHitAilmentsAt(1, h, 1, false);
    POE_CHECK(applied.appliedShock && !applied.appliedFreeze);
    POE_CHECK_NEAR(s.ChillSlowRatio(1), 0.40, 1e-12);
    POE_CHECK_NEAR(s.ShockDamageMultiplier(1), 1.15, 1e-12);
    s.ApplyHitAilmentsAt(1, h, 2, false);
    POE_CHECK_NEAR(s.ShockDamageMultiplier(1), 1.30, 1e-12);
    POE_CHECK_NEAR(s.ChillSlowRatio(1), 0.40, 1e-12);
    POE_CHECK(s.ApplySpreadShockAt(2, applied.shock, 2, false));
    POE_CHECK_NEAR(s.ShockDamageMultiplier(2), 1.15, 1e-12);
    s.AdvanceActorTo(1, 9, false);
    POE_CHECK_NEAR(s.ShockDamageMultiplier(1), 1.15, 1e-12);
    POE_CHECK(s.ConsumeAilment(1, AilmentKind::Shock, 9, false, false, true));
    s.AdvanceActorTo(1, 10, false);
    POE_CHECK_NEAR(s.ShockDamageMultiplier(1), 1.15, 1e-12);
    POE_CHECK(s.ConsumeAilment(1, AilmentKind::Shock, 10, false, false));
    POE_CHECK_NEAR(s.ShockDamageMultiplier(1), 1.0, 1e-12);
    h.skill.neverShock = h.skill.neverFreezeOrChill = true;
    const auto blocked = s.ApplyHitAilmentsAt(3, h, 0, false);
    POE_CHECK(!blocked.appliedChill && !blocked.appliedShock);
    h.skill = {};
    h.skill.ignitedGround = true;
    const auto ground = s.ApplyHitAilmentsAt(4, h, 0, false);
    POE_CHECK(!ground.appliedChill && !ground.appliedShock);
}

POE_TEST("Storm poison limits, first application, recent stacks, spread and cleanup")
{
    const auto p = StormStats({ 15986, 63759, 29074, 42959, 38628, 261 });
    const auto extra = p.storm.ExtraPoisons(p.additionalPoisonStacks);
    POE_CHECK(extra == 5);
    const auto poison = static_cast<std::size_t>(AilmentKind::Poison);
    AilmentSystem system;
    auto poisonAt = [&](unsigned id, double now) {
        POE_CHECK(system.ApplyPoisonWithoutHitAt(id, 100, 4, p.ailments[poison], 0, now, false, extra, &p.storm, true));
    };
    poisonAt(1, 0);
    auto first = system.CapturePoisonsForSpread(1, 0, false);
    POE_CHECK(first.size() == 1);
    POE_CHECK_NEAR(first.front().originalDuration, 2.4, 1e-12); // (100 - 20 + 40)% of 4, then halved
    POE_CHECK_NEAR(first.front().magnitude, 28, 1e-12); // 20 DPS at -20% + 60%
    poisonAt(1, 0);
    auto two = system.CapturePoisonsForSpread(1, 0, false);
    POE_CHECK(two.size() == 2);
    POE_CHECK_NEAR(two.back().magnitude, 16, 1e-12);
    POE_CHECK_NEAR(two.back().originalDuration, 2.6, 1e-12);
    POE_CHECK(system.ApplySpreadPoisonAt(2, first.front(), 0, 0, 0, 0, false, extra));
    auto spread = system.CapturePoisonsForSpread(2, 0, false);
    POE_CHECK(!spread.empty());
    POE_CHECK_NEAR(spread.front().remaining, 2.4, 1e-12);
    for (int i = 0; i < 10; ++i) poisonAt(1, 0);
    POE_CHECK(system.GetState(1)->activePoisonCount == 6);
    poisonAt(3, 0);
    POE_CHECK_NEAR(system.CapturePoisonsForSpread(3, 0, false).at(0).remaining, 4.4, 1e-12);
    poisonAt(4, 4);
    POE_CHECK_NEAR(system.CapturePoisonsForSpread(4, 4, false).at(0).remaining, 2.4, 1e-12);
    system.ClearAll();
    poisonAt(5, 4);
    POE_CHECK_NEAR(system.CapturePoisonsForSpread(5, 4, false).at(0).remaining, 2.4, 1e-12);
}

POE_TEST("Storm bleeding uses existing wounds strictly older than four seconds or the ground roll")
{
    const auto p = StormStats({ 6655, 17330 });
    AilmentSystem a;
    auto h = StormHit(p);
    h.attackHit = true;
    h.physHitPoe = 100;
    h.bleedChancePct = 100;
    h.bleedBaseDuration = 8;
    POE_CHECK(a.ApplyHitAilmentsAt(1, h, 0, false).appliedBleed);
    h.jaggedGround = true;
    h.jaggedBleedRoll = 0.19;
    a.ApplyHitAilmentsAt(2, h, 0, false);
    POE_CHECK(a.GetState(2)->bleedAggravated);
    h.jaggedBleedRoll = 0.20;
    a.ApplyHitAilmentsAt(3, h, 0, false);
    POE_CHECK(!a.GetState(3)->bleedAggravated);
    h.bleedChancePct = 0;
    a.ApplyHitAilmentsAt(1, h, 4, false);
    POE_CHECK(!a.GetState(1)->bleedAggravated);
    h.attackHit = false;
    a.ApplyHitAilmentsAt(1, h, 4.01, false);
    POE_CHECK(!a.GetState(1)->bleedAggravated);
    h.attackHit = true;
    a.ApplyHitAilmentsAt(1, h, 4.02, false);
    POE_CHECK(a.GetState(1)->bleedAggravated);
}

POE_TEST("Storm immobilisation scales four buildups without granting a new source")
{
    const auto p = StormStats({ 44746, 38329, 3698 });
    AilmentSystem a;
    auto h = StormHit(p);
    h.coldHitPoe = h.electrocuteHitPoe = h.heavyStunHitPoe = h.pinHitPoe = 20;
    h.freezeBuildupIncPct = h.stunBuildupIncPct = 20;
    a.ApplyHitAilmentsAt(1, h, 0, false);
    h.storm = nullptr;
    a.ApplyHitAilmentsAt(2, h, 0, false);
    POE_CHECK(a.GetState(1) && a.GetState(2));
    for (auto k : { PoiseKind::Freeze, PoiseKind::Electrocute, PoiseKind::HeavyStun, PoiseKind::Pin }) {
        const auto i = static_cast<std::size_t>(k);
        const auto base = a.GetState(2)->poise[i].ratio;
        POE_CHECK(base > 0);
        POE_CHECK_NEAR(a.GetState(1)->poise[i].ratio, base * 1.4, 1e-12);
    }
    h.storm = &p.storm;
    h.targetPoiseThresholdPoe = 100;
    h.coldHitPoe = 500;
    h.pinHitPoe = h.electrocuteHitPoe = h.heavyStunHitPoe = 0;
    auto applied = a.ApplyHitAilmentsAt(3, h, 1, false);
    POE_CHECK(applied.appliedFreeze && !applied.appliedPin && !applied.appliedElectrocute && !applied.appliedHeavyStun);
    POE_CHECK_NEAR(a.GetState(3)->poise[static_cast<std::size_t>(PoiseKind::Freeze)].activeRemaining, 3.2, 1e-12);
    MonsterHitResistance r;
    r.poe2 = true;
    r.coldTakenIncPct = p.storm.frozenColdTaken;
    r.jaggedTakenIncPct = p.storm.jaggedTaken;
    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Cold, r), 1.30, 1e-12);
    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Fire, r), 1.10, 1e-12);
}

POE_TEST("Storm history expires per enemy and counts ailment types rather than layers")
{
    const auto p = StormStats({ 2814, 48925, 12611, 43139 });
    PassiveEventHistory history;
    for (unsigned i = 1; i <= 12; ++i) history.RecordStormAilments(i, true, true);
    const auto recent = history.Advance(1);
    PassiveStatTotals sum;
    for (const auto& [condition, bonus] : p.conditional->groups) {
        if (condition.kind == PassiveCondition::RecentIgnitedEnemies || condition.kind == PassiveCondition::RecentFrozenEnemies)
            POE_CHECK(sum.AddScaled(condition.kind, bonus, recent.PlayerStacks(condition)));
    }
    POE_CHECK(sum.attackAreaIncPct == 40 && sum.skillDurationIncPct == 40);
    history.RecordStormAilments(1, false, true);
    history.RecordStormAilments(1, false, true);
    const auto expired = history.Advance(7);
    POE_CHECK(expired.frozenEnemies == 1 && expired.ignitedEnemies == 0);
    ActorAilmentState target;
    target.igniteRemaining = target.chillRemaining = target.shockRemaining = 1;
    target.poise[static_cast<std::size_t>(PoiseKind::Freeze)].activeRemaining = 1;
    TargetAilmentHitDamage mods;
    mods.conditional = p.conditional;
    mods.basis.byType[0] = { 100, 100 };
    DamagePacket damage = mods.basis, ailments;
    POE_CHECK(ResolveTargetAilmentHit(damage, mods, &target, ailments));
    POE_CHECK_NEAR(damage.TotalAverage(), 260, 1e-12);
    POE_CHECK_NEAR(ailments.TotalAverage(), 260, 1e-12);
}

POE_TEST("Storm immunity excludes ties and blue cannot confer freeze immunity")
{
    auto p = StormStats({ 5332 });
    for (auto kind : { AilmentKind::Ignite, AilmentKind::Shock, AilmentKind::Chill }) POE_CHECK(!p.storm.Immune(kind));
    p.storm.dominantSupportColour = 1;
    POE_CHECK(p.storm.Immune(AilmentKind::Ignite) && !p.storm.Immune(AilmentKind::Shock));
    p.storm.dominantSupportColour = 2;
    POE_CHECK(p.storm.Immune(AilmentKind::Shock) && !p.storm.Immune(AilmentKind::Ignite));
    p.storm.dominantSupportColour = 3;
    POE_CHECK(p.storm.Immune(AilmentKind::Chill) && !p.storm.Immune(AilmentKind::Freeze));
}

POE_TEST("Totem buildup applies immobilisation once and never grants player ailments or extra sources")
{
    auto p = StormStats({ 44746, 39640, 61985, 2857, 6655 });
    TotemShot shot{};
    shot.immobilisationIncPct = 20;
    shot.stunIncPct = 30;
    auto tower = TotemBuildupInput(DamageType::Cold, 30, shot, &p.storm);
    tower.targetPoiseThresholdPoe = 10000;
    AilmentSystem a;
    auto baseline = TotemBuildupInput(DamageType::Cold, 30, {}, nullptr);
    baseline.targetPoiseThresholdPoe = 10000;
    a.ApplyHitAilmentsAt(1, baseline, 0, false);
    const auto res = a.ApplyHitAilmentsAt(2, tower, 0, false);
    POE_CHECK(!res.appliedChill && !res.appliedShock && !res.appliedPin && !res.appliedElectrocute);
    const auto ratio = [&](unsigned id, PoiseKind kind) {
        return a.GetState(id)->poise[static_cast<std::size_t>(kind)].ratio;
    };
    POE_CHECK(a.GetState(1) && a.GetState(2));
    POE_CHECK_NEAR(ratio(2, PoiseKind::Freeze), ratio(1, PoiseKind::Freeze) * 1.2 * 1.4, 1e-12);
    POE_CHECK_NEAR(ratio(2, PoiseKind::HeavyStun), ratio(1, PoiseKind::HeavyStun) * 1.5 * 1.4, 1e-12);
    POE_CHECK(ratio(2, PoiseKind::Pin) == 0 && ratio(2, PoiseKind::Electrocute) == 0);
    const auto frozen = a.ApplyHitAilmentsAt(3, TotemBuildupInput(DamageType::Cold, 500, shot, &p.storm), 0, false);
    POE_CHECK(frozen.appliedFreeze && a.GetState(3)->Immobilised() && !a.GetState(3)->FrozenByPlayer());
    auto native = StormHit(p);
    native.targetPoiseThresholdPoe = 100;
    native.coldHitPoe = 500;
    a.ApplyHitAilmentsAt(3, native, 1, false);
    POE_CHECK(!a.GetState(3)->FrozenByPlayer());
    a.ApplyHitAilmentsAt(3, native, 6, false);
    POE_CHECK(a.GetState(3)->FrozenByPlayer());
    const auto lightning = a.ApplyHitAilmentsAt(4, TotemBuildupInput(DamageType::Lightning, 500, shot, &p.storm), 0, false);
    POE_CHECK(!lightning.appliedElectrocute && !lightning.appliedFreeze && !lightning.appliedShock);
    shot.damageOverTime = true;
    a.ApplyHitAilmentsAt(5, TotemBuildupInput(DamageType::Cold, 500, shot, &p.storm), 0, false);
    POE_CHECK(!a.GetState(5));
}

POE_TEST("Marks share the shock bucket and personal Embankment effects exclude tower hits")
{
    PassiveStatTotals p;
    p.poe2 = p.choiceRules = true;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Enemies you Mark take 10% increased Damage", p));
    MonsterHitResistance r;
    r.poe2 = true;
    r.shockTakenIncPct = 20;
    r.markedTakenIncPct = p.guardNodes.markedTakenPct;
    r.immobilisedMorePct = 25;
    r.dotIncPct = 40;
    const auto damage = [&] {
        MonsterProfile enemy;
        // The caller has already included 20% shock.
        return MonsterModSystem::ApplyPlayerHitToMonster(enemy, 120, DamageType::Cold, false, r).remainingHealthDamage;
    };
    POE_CHECK_NEAR(damage(), 130 * 1.25, 1e-10);
    r.isDamageOverTime = true;
    POE_CHECK_NEAR(damage(), 130 * 1.40 * 1.25, 1e-10);
    r.fromTotem = true;
    POE_CHECK_NEAR(damage(), 130, 1e-10);
    r.isDamageOverTime = false;
    POE_CHECK_NEAR(damage(), 130, 1e-10);
    r.markedTakenIncPct = 0;
    POE_CHECK_NEAR(damage(), 120, 1e-10);
    r.poe2 = r.fromTotem = false;
    POE_CHECK_NEAR(damage(), 120, 1e-10);
}

POE_TEST("Decimation bypasses leech and ES accounting while respecting the arena health floor")
{
    PassiveStatTotals p;
    p.poe2 = p.choiceRules = true;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Decimating Strike", p));
    MonsterProfile target;
    target.maxEsSkyrim = target.currentEsSkyrim = 10;
    MonsterHitResistance resistance;
    resistance.poe2 = true;
    auto hit = MonsterModSystem::ApplyPlayerHitToMonster(target, 20, DamageType::Physical, false, resistance);
    POE_CHECK(hit.absorbedByEs == 10 && hit.remainingHealthDamage == 10);
    const double difficulty = 0.5;
    hit.decimation = p.guardNodes.CullAmount(100, IsOpeningBlow(100, 100, MonsterRarity::Normal, false), 1) / difficulty;
    POE_CHECK_NEAR(hit.EngineDamage() * difficulty, 35, 1e-10);
    POE_CHECK_NEAR(hit.HitLoss(35, difficulty), 5, 1e-10);
    POE_CHECK_NEAR(hit.PhysicalDealt(), 20, 1e-10);
    hit.ClampHealthDamage(15);
    POE_CHECK(hit.remainingHealthDamage == 10 && hit.decimation == 5 && hit.PhysicalDealt() == 20);
    hit.ClampHealthDamage(7);
    POE_CHECK(hit.remainingHealthDamage == 7 && hit.decimation == 0 && hit.PhysicalDealt() == 17);
    hit.ClampHealthDamage(0);
    POE_CHECK(hit.EngineDamage() == 0 && hit.PhysicalDealt() == 10);
    POE_CHECK(p.guardNodes.CullAmount(64, IsOpeningBlow(64, 100, MonsterRarity::Normal, false), 0.5) == 0);
}

POE_TEST("A poison tests slow before a simultaneous chill, and ignite tests poison before the hit")
{
    auto p = StormStats({ 261, 32858 });
    auto h = StormHit(p);
    h.physHitPoe = h.fireHitPoe = h.coldHitPoe = 100;
    h.poisonChancePct = 100;
    h.skill.alwaysIgnite = true;
    AilmentSystem s;
    const auto first = s.ApplyHitAilmentsAt(1, h, 0, false);
    POE_CHECK(first.appliedChill && first.appliedIgnite && first.appliedPoison);
    const auto base = s.GetState(1)->igniteDps;
    const auto duration = ActiveRuleValues().poison.durationSeconds;
    POE_CHECK_NEAR(s.CapturePoisonsForSpread(1, 0, false).at(0).remaining, duration, 1e-12);
    s.ApplyHitAilmentsAt(1, h, 0, false);
    POE_CHECK_NEAR(s.GetState(1)->igniteDps, base * 1.35, 1e-12);
    const auto poisons = s.CapturePoisonsForSpread(1, 0, false);
    POE_CHECK(std::ranges::any_of(poisons, [duration](const auto& poison) {
        return std::abs(poison.remaining - duration * 1.4) < 1e-12;
    }));
}

POE_TEST("Blue support immunity keeps freeze but cancels chill and all pending stamina loss")
{
    auto p = StormStats({ 5332 });
    PlayerColdState cold;
    cold.ApplyCold(AilmentKind::Freeze, 2, 0.5, false);
    cold.AdvanceCold(0.5);
    POE_CHECK(cold.freezeRemainingSec == 1.5 && cold.chillRemainingSec == 1.5);
    POE_CHECK(cold.pendingStaminaDrain == 1.5);
    p.storm.dominantSupportColour = 3;
    cold.ApplyCold(AilmentKind::Freeze, 2, 0.5, p.storm.Immune(AilmentKind::Chill));
    POE_CHECK(cold.freezeRemainingSec == 2 && cold.chillRemainingSec == 0);
    cold.AdvanceCold(0.5);
    POE_CHECK(cold.pendingStaminaDrain == 0 && cold.freezeRemainingSec == 1.5);
    cold.ApplyCold(AilmentKind::Chill, 5, 1, p.storm.Immune(AilmentKind::Chill));
    POE_CHECK(cold.freezeRemainingSec == 1.5 && cold.chillRemainingSec == 0);
    p.storm.dominantSupportColour = 0;
    cold.ApplyCold(AilmentKind::Chill, 5, 1, p.storm.Immune(AilmentKind::Chill));
    cold.AdvanceCold(0.5);
    POE_CHECK(cold.pendingStaminaDrain == 3 && cold.freezeRemainingSec == 1);
    cold.ClearChill();
    POE_CHECK(cold.freezeRemainingSec == 1 && cold.chillRemainingSec == 0 && cold.pendingStaminaDrain == 0);
}

POE_TEST("Refund permanently retires both extra layers, including captured and proliferated shocks")
{
    const auto p = StormStats({ 61985, 2857 });
    auto h = StormHit(p);
    h.coldHitPoe = 48;
    h.lightningHitPoe = 100;
    h.shockChancePct = 100;
    AilmentSystem a;
    const auto captured = a.ApplyHitAilmentsAt(1, h, 0, false).shock;
    a.ApplyHitAilmentsAt(1, h, 0, false);
    h.targetRarity = MonsterRarity::Rare;
    a.ApplyHitAilmentsAt(2, h, 0, false);
    a.ApplyHitAilmentsAt(2, h, 0, false);
    const auto before = *a.GetState(1);
    POE_CHECK_NEAR(a.ChillSlowRatio(1), 0.70, 1e-12);
    POE_CHECK_NEAR(a.ShockDamageMultiplier(1), 1.30, 1e-12);
    POE_CHECK(a.RefreshStormLayers(nullptr));
    POE_CHECK_NEAR(a.ChillSlowRatio(1), 0.35, 1e-12);
    POE_CHECK_NEAR(a.ChillSlowRatio(2), 0.245, 1e-12);
    POE_CHECK_NEAR(a.ShockDamageMultiplier(1), 1.15, 1e-12);
    POE_CHECK(!a.RefreshStormLayers(nullptr));
    POE_CHECK(!a.RefreshStormLayers(&p.storm));
    a.ApplySpreadShockAt(1, captured, 0, false);
    a.ProliferateIgniteAndShock(1, 0, 0, before.strongestShock, before.shockRemaining, false,
        0, false, false, before.layeredShock, before.shockEpoch);
    h.targetRarity = MonsterRarity::Normal;
    a.ApplyHitAilmentsAt(1, h, 0, false);
    POE_CHECK_NEAR(a.ChillSlowRatio(1), 0.35, 1e-12);
    POE_CHECK_NEAR(a.ShockDamageMultiplier(1), 1.15, 1e-12);
    a.ApplyHitAilmentsAt(1, h, 0, false);
    POE_CHECK_NEAR(a.ChillSlowRatio(1), 0.70, 1e-12);
    POE_CHECK_NEAR(a.ShockDamageMultiplier(1), 1.30, 1e-12);
    // No intermediate tick: a hit itself must also observe a refund.
    h.storm = nullptr;
    a.ApplyHitAilmentsAt(1, h, 1, false);
    POE_CHECK_NEAR(a.ChillSlowRatio(1), 0.48, 1e-12);
    POE_CHECK_NEAR(a.ShockDamageMultiplier(1), 1.20, 1e-12);
    POE_CHECK_NEAR(a.ChillSlowRatio(2), 0.245, 1e-12);
}

POE_TEST("Pin slows an enemy for later poisons without granting the bonus on the pinning hit")
{
    const auto p = StormStats({ 261 });
    auto h = StormHit(p);
    h.targetPoiseThresholdPoe = 100;
    h.pinHitPoe = 50;
    h.physHitPoe = 50;
    h.poisonChancePct = 100;
    AilmentSystem a;
    auto first = a.ApplyHitAilmentsAt(1, h, 0, false);
    POE_CHECK(first.appliedPin && first.appliedPoison);
    POE_CHECK_NEAR(a.CapturePoisonsForSpread(1, 0, false).at(0).remaining, ActiveRuleValues().poison.durationSeconds, 1e-12);
    a.ClearAilment(1, AilmentKind::Poison);
    POE_CHECK(a.ApplyPoisonWithoutHitAt(1, 50, 4, {}, 0, 1, false, 0, &p.storm));
    POE_CHECK_NEAR(a.CapturePoisonsForSpread(1, 1, false).at(0).remaining, 5.6, 1e-12);
    a.ClearAilment(1, AilmentKind::Poison);
    POE_CHECK(a.ApplyPoisonWithoutHitAt(1, 50, 4, {}, 0, 3, false, 0, &p.storm));
    POE_CHECK_NEAR(a.CapturePoisonsForSpread(1, 3, false).at(0).remaining, 4, 1e-12);
}
