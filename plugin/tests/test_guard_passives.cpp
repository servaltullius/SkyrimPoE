#include "test_harness.h"

#include "core/GuardPassives.h"
#include "core/AilmentSystem.h"
#include "core/DamageConversion.h"
#include "core/StatEngine.h"
#include "core/MonsterModSystem.h"
#include "core/PassiveStatParser.h"

#include <limits>

using namespace SkyrimPoE::Core;

POE_TEST("1.0 guard lines have isolated triggers and descriptions")
{
    PassiveStatTotals a{}, b{};
    POE_CHECK(!ParseGuardPassive("decimating strike", a, false));
    a.choiceRules = b.choiceRules = true;
    POE_CHECK(!ParseGuardPassive("decimating strike", a, true));
    POE_CHECK(ParseGuardPassive("decimating strike", a, false));
    POE_CHECK(ParseGuardPassive("10% reduced effect of curses on you", a, false));
    POE_CHECK(ParseGuardPassive("15% reduced effect of curses on you", b, false));
    POE_CHECK(!ParseGuardPassive("15% reduced effect of curses on allies", b, false));
    POE_CHECK(ParseGuardPassive("50% chance to avoid being stunned while channelling", a, false));
    POE_CHECK(ParseGuardPassive("25% increased mana cost efficiency of channelling skills", b, false));
    POE_CHECK(ParseGuardPassive("20% increased damage with hits against unique enemies", b, false));
    POE_CHECK(ParseGuardPassive("recover 3% of maximum life on killing a bleeding enemy", a, false));
    POE_CHECK(ParseGuardPassive("gain 3 rage when you kill a bleeding enemy", b, false));
    a.Merge(b);
    const auto& g = a.guardNodes;
    POE_CHECK(g.curseReductionPct == 25);
    POE_CHECK(g.channelStunAvoidPct == 50);
    POE_CHECK(g.channelManaEfficiencyPct == 25);
    POE_CHECK(a.conditional && a.conditional->needsTargetTraits && a.conditional->hasTargetDamage);
    POE_CHECK(a.conditional->groups.at({ PassiveCondition::TargetUnique }).hitDamageIncPct == 20);
    POE_CHECK(g.bleedingKillLifePct == 3);
    POE_CHECK(g.bleedingKillRage == 3);
    POE_CHECK(g.CullAmount(500, true, -1.0) == 25);
    POE_CHECK(g.CullAmount(500, true, 1.5) == 150);
    POE_CHECK(g.CullAmount(500, false, 0.5) == 0);
    POE_CHECK(g.CullAmount(500, true, std::numeric_limits<double>::quiet_NaN()) == 0);
    std::map<std::string, double> stats;
    g.Describe(stats);
    POE_CHECK(stats.at("guard.curseReductionPct") == 25);
    POE_CHECK(stats.at("guard.decimate") == 1);
    POE_CHECK(!stats.contains("guard.manaBeforeLife"));
}

POE_TEST("Unique hit bonus is additive and does not reach ordinary rare targets or the ailment basis")
{
    StatSnapshot stats;
    stats.poe2Passives = stats.passiveAilments.poe2 = stats.passiveAilments.choiceRules = true;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("20% increased damage with Hits against Unique enemies", stats.passiveAilments));
    stats.nativeHits.attackIncPct.fill(100);
    stats.nativeHits.spellIncPct.fill(100);
    for (const bool attack : { true, false }) {
        for (const bool unique : { true, false }) {
            DamagePacket hit, ailments;
            hit.byType[static_cast<std::size_t>(DamageType::Physical)] = { 100, 100 };
            TargetAilmentHitDamage mods;
            ApplyNativeHitBonuses(hit, stats, { .attack = attack }, false, false, mods);
            POE_CHECK_NEAR(hit.TotalAverage(), 200, 1e-10);
            PassiveObservations observed;
            observed.Set(PassiveCondition::TargetRare, true);
            observed.Set(PassiveCondition::TargetUnique, unique);
            (void)ResolveTargetAilmentHit(hit, mods, nullptr, ailments, observed);
            POE_CHECK_NEAR(hit.TotalAverage(), unique ? 220 : 200, 1e-10);
            POE_CHECK_NEAR(ailments.TotalAverage(), 200, 1e-10);
        }
    }
    MonsterProfile monster;
    MonsterHitResistance defence;
    defence.poe2 = true;
    // An unlinked weapon bypasses ApplyNativeHitBonuses under decision 410.
    POE_CHECK_NEAR(MonsterModSystem::ApplyPlayerHitToMonster(monster, 100, DamageType::Physical,
        false, defence).remainingHealthDamage, 100, 1e-10);
}

POE_TEST("hit armour is recomputed from the unspent shield, range and mark")
{
    GuardPassives g{};
    POE_CHECK(g.PhysicalArmour(300, 100, 100) == 300);
    g.physicalEnergyShieldPct = 60;
    g.distanceAccuracyPenalty = 10;
    g.armourDefensePct = 100;
    g.distantArmourPct = 50;
    g.markedAccuracyReductionPct = 10;
    POE_CHECK(g.PhysicalArmour(300, 100, 6) == 720);
    POE_CHECK(g.PhysicalArmour(300, 100, 6.001) == 1080);
    POE_CHECK(g.PhysicalArmour(300, 0, 7) == 900);
    POE_CHECK(g.PhysicalArmour(300, -10, 1) == 600);
    POE_CHECK(g.AttackAccuracy(3.999, false) == 1.0);
    POE_CHECK(g.AttackAccuracy(4, false) == 0.9);
    POE_CHECK(g.AttackAccuracy(7.99, true) == 0.8);
    POE_CHECK(g.AttackAccuracy(12, false) == 0.7);
    POE_CHECK(g.AttackAccuracy(120, true) == 0.6);
    POE_CHECK(g.AttackAccuracy(std::numeric_limits<double>::quiet_NaN(), false) == 1.0);
}

POE_TEST("mana before life is a strict hit-only comparison, and explosions do not multiply twice")
{
    PassiveStatTotals parsed{};
    parsed.choiceRules = true;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("15% less maximum Life", parsed));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("15% less maximum Mana", parsed));
    POE_CHECK_NEAR(parsed.moreLifeMult, 0.85, 1e-9);
    POE_CHECK_NEAR(parsed.moreManaMult, 0.85, 1e-9);
    GuardPassives g{};
    POE_CHECK(g.ManaShare(0.4, 101, 100, true) == 0.4);
    g.manaBeforeLife = true;
    POE_CHECK(g.ManaShare(0.4, 101, 100, true) == 1.0);
    POE_CHECK(g.ManaShare(0.4, 100, 100, true) == 0.4);
    POE_CHECK(g.ManaShare(0.4, 99, 100, true) == 0.4);
    POE_CHECK(g.ManaShare(0.4, 101, 100, false) == 0.4);
    POE_CHECK(g.ManaShare(0.0, 101, 0, true) == 0.0);
    g.explosionChancePct = 10;
    POE_CHECK(g.ExplosionChance(true) == 10);
    g.doubleExplosionChance = 1;
    POE_CHECK(g.ExplosionChance(false) == 10);
    POE_CHECK(g.ExplosionChance(true) == 20);
}

POE_TEST("recent elemental hits refresh and expire independently")
{
    RecentElements recent;
    recent.Record(DamageType::Physical);
    recent.Record(DamageType::Chaos);
    POE_CHECK(recent.Mask() == 0);
    recent.Record(DamageType::Fire);
    POE_CHECK(recent.Mask() == 1);
    recent.Advance(1);
    recent.Record(DamageType::Cold);
    recent.Advance(1);
    recent.Record(DamageType::Lightning);
    POE_CHECK(recent.Mask() == 7);
    recent.Advance(2);
    POE_CHECK(recent.Mask() == 6);
    recent.Record(DamageType::Lightning);
    recent.Advance(-1);
    recent.Advance(std::numeric_limits<double>::infinity());
    POE_CHECK(recent.Mask() == 6);
    recent.Advance(1);
    POE_CHECK(recent.Mask() == 4);
    recent.Advance(3);
    POE_CHECK(recent.Mask() == 0);
}
