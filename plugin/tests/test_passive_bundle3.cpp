#include "test_harness.h"
#include "core/DamageConversion.h"
#include "core/Impale.h"
#include "core/MonsterModSystem.h"
#include "core/RulesPack.h"
#include "core/TimedRecovery.h"
#include "runtime/AutoTest.h"

#include <filesystem>
#include <sstream>

using namespace SkyrimPoE::Core;

POE_TEST("P3b3 armour break accumulates by target, expires, and only amplifies selected hit types")
{
    PassiveStatTotals stats;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("20% increased Armour Break Duration", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("50% increased effect of Fully Broken Armour", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Fully Broken Armour you inflict also increases Fire Damage Taken from Hits", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("20% increased Damage against Enemies with Fully Broken Armour", stats));
    POE_CHECK_NEAR(stats.conditional->groups.at({PassiveCondition::TargetFullyBroken}).incGlobalDamagePct, 20, 1e-9);
    const double duration = ActiveRuleValues().armour.brokenEnemyDurationSeconds * 1.2;
    const double armour = EnemyArmourBreakThreshold(60);
    POE_CHECK_NEAR(armour, 1500.0, 1e-9);

    EnemyArmourBreaks breaks;
    POE_CHECK(!breaks.Accumulate(1, 1, armour, armour / 2, stats));
    POE_CHECK(!breaks.Accumulate(2, 1, armour, armour / 2, stats));
    breaks.Advance(duration / 2, 1);
    POE_CHECK(breaks.Accumulate(1, 1, armour, armour / 2, stats));
    POE_CHECK(!breaks.IsFullyBroken(2, 1));
    POE_CHECK_NEAR(breaks.DamageTakenMultiplier(1, 1, DamageType::Physical, false), 1.3, 1e-9);
    POE_CHECK_NEAR(breaks.DamageTakenMultiplier(1, 1, DamageType::Fire, false), 1.3, 1e-9);
    POE_CHECK_NEAR(breaks.DamageTakenMultiplier(1, 1, DamageType::Cold, false), 1.0, 1e-9);
    POE_CHECK_NEAR(breaks.DamageTakenMultiplier(1, 1, DamageType::Fire, true), 1.0, 1e-9);

    MonsterHitResistance resistance;
    resistance.poe2 = true;
    resistance.armourBreakHitDamageTakenPct = breaks.HitDamageTakenPercent(1, 1);
    MonsterProfile monster;
    auto hit = MonsterModSystem::ApplyPlayerHitToMonster(monster, 100.0, DamageType::Fire, false, resistance);
    POE_CHECK_NEAR(hit.remainingHealthDamage, 130.0, 1e-9);
    resistance.physicalTakenIncPct = 10.0;
    hit = MonsterModSystem::ApplyPlayerHitToMonster(monster, 100.0, DamageType::Physical, false, resistance);
    POE_CHECK_NEAR(hit.remainingHealthDamage, 140.0, 1e-9);

    breaks.Advance(duration / 2 + 0.1, 1);
    POE_CHECK(!breaks.Accumulate(2, 1, armour, armour / 2, stats));
    POE_CHECK(!breaks.Accumulate(1, 1, armour, armour, stats));
    breaks.Advance(duration / 2, 1);
    POE_CHECK(!breaks.IsFullyBroken(1, 1));
    POE_CHECK(breaks.Accumulate(1, 1, armour, armour, stats));
    breaks.Remove(1);
    POE_CHECK(!breaks.IsFullyBroken(1, 1));
    POE_CHECK(breaks.Accumulate(1, 1, armour, armour, stats));
    breaks.Advance(0, 2);
    POE_CHECK(!breaks.IsFullyBroken(1, 2));
    POE_CHECK(!breaks.Accumulate(1, 1, armour, armour, stats));
}

POE_TEST("P3b3 Rage coalesces hit gains, pauses loss, and publishes changed integer stacks")
{
    RagePool rage;
    RageParameters rules{ 30, 2.0, 10.0, 0.0 };
    rage.GainFromHit(8, false, rules);
    rage.GainFromHit(8, true, rules);
    POE_CHECK(rage.Advance(0.5, rules) == 8);
    rage.GainFromHit(2, true, rules);
    POE_CHECK(rage.Advance(1.5, rules) == 30);
    rage.DelayLoss(rules);
    POE_CHECK(rage.Advance(2.25, rules) == 28);
    POE_CHECK(rage.Advance(0.0, rules) == 28);
    POE_CHECK(rage.Advance(3.0, rules) == 0);

    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->passives.poe2 = true;
    input->wieldingAxe = true;
    for (const auto* line : { "Gain 1 Rage on Melee Hit", "+4 to Maximum Rage", "+10 to Maximum Rage while wielding an Axe",
        "Every Rage also grants 2% increased Stun Threshold", "Every 2 Rage also grants 1% more Spell damage",
        "Every 10 Rage also grants 12% increased Physical Damage" }) {
        POE_CHECK(PassiveStatParser::ParsePoe2Line(line, input->passives));
    }
    POE_CHECK(PassiveStatParser::IsPoe2Drawback("Skills have +5 to Rage cost"));
    DataPack pack;
    std::string error;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json", &error));
    Config config;
    StatEngine engine;
    engine.SetLayer1(*input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    POE_CHECK(engine.GetSnapshot()->rageParameters.maximum == 44);
    const double baseThreshold = engine.GetSnapshot()->stunThreshold;
    engine.SetRage(11);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto snapshot = engine.GetSnapshot();
    POE_CHECK_NEAR(snapshot->stunThreshold, baseThreshold * 1.22, 1e-9);
    POE_CHECK_NEAR(snapshot->passiveAilments.incPhysicalDamagePct, 12.0, 1e-9);
    POE_CHECK_NEAR(snapshot->passiveAilments.rageSpellDamageMorePct, 5.0, 1e-9);
    engine.SetRage(11);
    POE_CHECK(!engine.RebuildIfDirty(pack, config));
}

POE_TEST("P3b3 separate leech and recoup pools honor hit caps, elapsed time, and overlapping instances")
{
    PassiveStatTotals stats;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("6% of Spell Damage Leeched as Life", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("10% of Damage Taken Recouped as Life, Mana and Energy Shield", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("20% increased Damage while Leeching Life", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("10% of Damage taken Recouped as Life while Channelling", stats));
    POE_CHECK_NEAR(stats.spellLifeLeechPct, 6.0, 1e-9);
    POE_CHECK_NEAR(stats.shieldRecoupPct, 10.0, 1e-9);
    POE_CHECK_NEAR(stats.conditional->groups.at({PassiveCondition::Channel}).lifeRecoupPct, 10.0, 1e-9);

    using enum RecoveryResource;
    TimedRecovery recovery;
    for (int i = 0; i < 20; ++i) recovery.AddLeech(Life, 80.0, 100.0, 1.0);
    recovery.AddRecoup(Life, 16.0, kRecoupSeconds);
    recovery.AddRecoup(Mana, 24.0, kRecoupSeconds);
    recovery.AddRecoup(EnergyShield, 8.0, kRecoupSeconds);
    const RecoveryAmounts caps{ 20.0, 20.0, 10.0 };
    POE_CHECK(recovery.IsLeeching(Life));
    POE_CHECK_NEAR(recovery.Advance(0.0, caps)[0], 0.0, 1e-9);
    const auto elapsed = recovery.Advance(6.0, caps);
    POE_CHECK_NEAR(elapsed[0], 112.0, 1e-9);  // five seconds at capped leech, six recoup
    POE_CHECK_NEAR(elapsed[1], 18.0, 1e-9);
    POE_CHECK_NEAR(elapsed[2], 6.0, 1e-9);
    POE_CHECK(!recovery.IsLeeching(Life));
    POE_CHECK_NEAR(recovery.Advance(2.0, caps)[0], 4.0, 1e-9);
    POE_CHECK(!recovery.Active());

    recovery.AddLeech(Life, 8.0, 100.0, 0.5);
    POE_CHECK_NEAR(recovery.Advance(1.0, caps)[0], 1.0, 1e-9);
    recovery.StopLeech(Life);
    POE_CHECK(!recovery.Active());
}

POE_TEST("P3b3 the strongest spell impale is extracted once per attack and only for its target")
{
    PassiveStatTotals stats;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("20% chance to Impale on Spell Hit", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("50% increased Magnitude of Impales inflicted with Spells", stats));
    EnemyImpales impales;
    impales.ApplySpellHit(42, 1, 100.0, stats.spellImpaleMagnitudeIncPct, stats.spellImpaleChancePct, 20.0);
    POE_CHECK(!impales.Active());
    impales.ApplySpellHit(42, 1, 100.0, stats.spellImpaleMagnitudeIncPct, stats.spellImpaleChancePct, 0.0);
    impales.ApplySpellHit(42, 1, 200.0, 0.0, stats.spellImpaleChancePct, 0.0);
    POE_CHECK_NEAR(impales.Extract(41, 1), 0.0, 1e-9);
    POE_CHECK_NEAR(impales.Extract(42, 2), 0.0, 1e-9);
    POE_CHECK_NEAR(impales.Extract(42, 1), 60.0, 1e-9);
    POE_CHECK_NEAR(impales.Extract(42, 1), 45.0, 1e-9);
    POE_CHECK_NEAR(impales.Extract(42, 1), 0.0, 1e-9);
    POE_CHECK(!impales.Active());
}

POE_TEST("P3b3 AutoTest marker selects the protected p4b_save input")
{
    using SkyrimPoE::Runtime::AutoTestMarker::ParseMarker;
    std::istringstream valid("only=passive3\nquit=true\n");
    const auto parsed = ParseMarker(valid);
    POE_CHECK(parsed && parsed->UsesTestSession() && parsed->passive3Only && parsed->passiveOnly && !parsed->passive2Only);
    POE_CHECK(parsed->baselineSave == "p4b_save");
    std::istringstream different("only=passive3\nsave=another\nquit=true\n");
    POE_CHECK(!ParseMarker(different));
    std::istringstream mixed("only=passive3\nonly=passive2\nquit=true\n");
    POE_CHECK(!ParseMarker(mixed));
}

POE_TEST("P3b3 Shock adds to Armour Break and Wither in the same damage taken bucket")
{
    MonsterProfile target;
    MonsterHitResistance resistance;
    resistance.poe2 = true;
    resistance.armourBreakHitDamageTakenPct[static_cast<std::size_t>(DamageType::Physical)] = 20.0;
    resistance.chaosTakenIncPct = 20.0;
    for (const auto type : { DamageType::Physical, DamageType::Chaos }) {
        POE_CHECK_NEAR(MonsterModSystem::ApplyPlayerHitToMonster(target, 100.0, type, false, resistance).remainingHealthDamage, 120.0, 1e-9);
    }
    resistance.shockTakenIncPct = 20.0;
    for (const auto type : { DamageType::Physical, DamageType::Chaos }) {
        POE_CHECK_NEAR(MonsterModSystem::ApplyPlayerHitToMonster(target, 120.0, type, false, resistance).remainingHealthDamage, 140.0, 1e-9);
    }
    POE_CHECK_NEAR(MonsterModSystem::ApplyPlayerHitToMonster(target, 120.0, DamageType::Cold, false, resistance).remainingHealthDamage, 120.0, 1e-9);
    resistance.isDamageOverTime = true;
    POE_CHECK_NEAR(MonsterModSystem::ApplyPlayerHitToMonster(target, 120.0, DamageType::Physical, false, resistance).remainingHealthDamage, 120.0, 1e-9);
    POE_CHECK_NEAR(MonsterModSystem::ApplyPlayerHitToMonster(target, 120.0, DamageType::Chaos, false, resistance).remainingHealthDamage, 140.0, 1e-9);
    resistance.poe2 = false;
    POE_CHECK_NEAR(MonsterModSystem::ApplyPlayerHitToMonster(target, 120.0, DamageType::Chaos, false, resistance).remainingHealthDamage, 120.0, 1e-9);
}

POE_TEST("P3b3 resetting combat tables rejects old writes even before the first new hit")
{
    PassiveStatTotals stats;
    EnemyArmourBreaks breaks;
    EnemyImpales impales;
    constexpr auto actor = 42u;
    constexpr auto oldGeneration = 11u;
    constexpr auto newGeneration = 12u;
    POE_CHECK(breaks.Accumulate(actor, oldGeneration, 100.0, 100.0, stats));
    impales.ApplySpellHit(actor, oldGeneration, 100.0, 0.0, 100.0, 0.0);
    breaks.Clear(newGeneration);
    impales.Clear(newGeneration);
    POE_CHECK(!breaks.Accumulate(actor, oldGeneration, 100.0, 100.0, stats));
    impales.ApplySpellHit(actor, oldGeneration, 100.0, 0.0, 100.0, 0.0);
    POE_CHECK(!impales.Active());
    POE_CHECK(breaks.Accumulate(actor, newGeneration, 100.0, 100.0, stats));
    impales.ApplySpellHit(actor, newGeneration, 100.0, 0.0, 100.0, 0.0);
    POE_CHECK_NEAR(impales.Extract(actor, newGeneration), 30.0, 1e-9);
}
