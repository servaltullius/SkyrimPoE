#include "test_harness.h"
#include "core/AilmentSystem.h"
#include "core/DamageConversion.h"
#include <filesystem>

using namespace SkyrimPoE::Core;

POE_TEST("P3b2 equipped body armour supplies physical thorns and an unequipped body supplies none")
{
    DataPack pack;
    std::string error;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json", &error));
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->passives.poe2 = true;
    auto& body = input->equippedGear[static_cast<std::size_t>(EquipSlot::Body)];
    body.occupied = true;
    body.baseArmour = 200;
    body.stats.localFlatArmour = 50;
    body.stats.localIncArmourPct = 20;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Gain Physical Thorns damage equal to 10% of Item Armour on Equipped Body Armour", input->passives));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("20% increased Thorns damage", input->passives));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Body Armour grants 100% increased Thorns damage", input->passives));
    StatEngine engine;
    engine.SetLayer1(*input);
    Config config;
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    POE_CHECK_NEAR(engine.GetSnapshot()->physicalThorns, 66.0, 1e-9);
    POE_CHECK(engine.GetSnapshot()->openingThornsExtra == 0);
    input->passives.choiceRules = true;
    input->passives.openingBlowDamageIncPct = 48;
    engine.SetLayer1(*input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    POE_CHECK_NEAR(engine.GetSnapshot()->physicalThorns, 66.0, 1e-9);
    POE_CHECK_NEAR(engine.GetSnapshot()->openingThornsExtra, 30.0 * 0.48, 1e-9);
    body.occupied = false;
    engine.SetLayer1(*input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    POE_CHECK(engine.GetSnapshot()->physicalThorns == 0);
    POE_CHECK(engine.GetSnapshot()->openingThornsExtra == 0);
}

POE_TEST("P3b2 stun threshold avoidance uses life units and the recent hit cap expires")
{
    StatSnapshot snapshot;
    snapshot.poeMaxLife = 200;
    for (const double low : {0.0, 150.0, 200.0}) {
        snapshot.stunThreshold = low;
        POE_CHECK(snapshot.StaggerAvoidance() == 0);
    }
    snapshot.stunThreshold = 300;
    POE_CHECK_NEAR(snapshot.StaggerAvoidance(), 1.0 / 3, 1e-12);
    PassiveStatTotals passives;
    POE_CHECK(PassiveStatParser::ParsePoe2Line(
        "10% increased Stun Threshold for each time you've been Hit by an Enemy Recently, up to 100%", passives));
    const auto& [predicate, bonus] = *passives.conditional->groups.begin();
    PassiveEventHistory history;
    for (int i = 0; i < 12; ++i) history.Record(PassiveCondition::IncomingHit);
    POE_CHECK(history.Advance(0).PlayerStacks(predicate) * bonus.stunThresholdIncPct == 100.0);
    POE_CHECK(history.Advance(kRecentlySeconds).PlayerStacks(predicate) == 0.0);
    POE_CHECK(PassiveStatParser::ParsePoe2Line("+3 to Stun Threshold per Strength", passives));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("40% increased Ailment and Stun Threshold while Surrounded", passives));
    const auto& surrounded = passives.conditional->groups.at({PassiveCondition::Surrounded});
    POE_CHECK(surrounded.stunThresholdIncPct == 40 && surrounded.ailmentThresholdIncPct == 40);
}

POE_TEST("PoE2 1.0 Sand in the Eyes mirrors only a successful hostile blind and refreshes without stacking")
{
    constexpr std::string_view text = "Blind you inflict with Hits against Enemies is also applied to You";
    PassiveStatTotals p;
    POE_CHECK(PassiveStatParser::IsPoe2Drawback(text));
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(text, p));
    p.choiceRules = true;
    POE_CHECK(PassiveStatParser::ParsePoe2Line(text, p));
    p.blindChancePct = 25;
    p.blindDurationIncPct = 50;
    p.blindEffectIncPct = 25;
    AilmentSystem system;
    HitAilmentInput hit;
    hit.physHitPoe = 20;
    hit.debuffPassives = &p;
    hit.blindRoll = 0.2;
    POE_CHECK(system.ApplyHitAilmentsAt(1, hit, 0, false).sharedBlind.Factor() == 1.0);
    hit.targetIsEnemy = true;
    hit.blindRoll = 0.8;
    POE_CHECK(system.ApplyHitAilmentsAt(1, hit, 1, false).sharedBlind.Factor() == 1.0);
    hit.blindRoll = 0.2;
    auto self = system.ApplyHitAilmentsAt(1, hit, 2, false).sharedBlind;
    POE_CHECK(self.seconds == 6 && self.Factor() == 0.75);
    POE_CHECK(self.Factor() == system.GetState(1)->debuffs.AccuracyFactor());
    self.Advance(5);
    POE_CHECK(self.seconds == 1 && self.Factor() == 0.75);
    hit.attackHit = true;
    self = system.ApplyHitAilmentsAt(1, hit, 7, false).sharedBlind;
    POE_CHECK(self.seconds == 6 && self.Factor() == 0.75);
    self.Advance(6);
    POE_CHECK(self.Factor() == 1);
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Cannot be Blinded while on Full Life", p));
    hit.playerOnFullLife = true;
    POE_CHECK(system.ApplyHitAilmentsAt(3, hit, 8, false).sharedBlind.seconds == 0);
    POE_CHECK(system.GetState(3)->debuffs.AccuracyFactor() == 0.75);
    hit.playerOnFullLife = false;
    POE_CHECK(system.ApplyHitAilmentsAt(4, hit, 9, false).sharedBlind.seconds == 6);
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Cannot be Blinded", p));
    POE_CHECK(system.ApplyHitAilmentsAt(5, hit, 10, false).sharedBlind.seconds == 0);
    p.blindImmune = false;
    p.shareBlindOnHit = false;
    POE_CHECK(system.ApplyHitAilmentsAt(2, hit, 14, false).sharedBlind.Factor() == 1);
    POE_CHECK(system.GetState(2)->debuffs.AccuracyFactor() == 0.75);
}

POE_TEST("P3b2 daze increases subsequent stun buildup, blind expires, and bleeding consumes incision")
{
    AilmentSystem system;
    PassiveStatTotals p;
    p.dazeChancePct = p.blindChancePct = p.incisionChancePct = p.attackMaimChancePct = 100;
    HitAilmentInput hit;
    hit.targetPoiseThresholdPoe = 1000;
    hit.heavyStunHitPoe = 10;
    hit.physHitPoe = 10;
    hit.debuffPassives = &p;
    hit.attackHit = true;
    hit.maimChancePct = p.attackMaimChancePct;
    hit.dazeChancePct = p.dazeChancePct;
    hit.bleedRoll01 = 1;
    const auto first = system.ApplyHitAilmentsAt(1, hit, 0, false);
    POE_CHECK(first.appliedMovementSlow && !first.appliedBleed);
    const auto index = static_cast<std::size_t>(PoiseKind::HeavyStun);
    const auto before = *system.GetState(1);
    POE_CHECK(before.debuffs.incision == 1 && before.debuffs.AccuracyFactor() == 0.8);
    hit.bleedRoll01 = 0.05;
    POE_CHECK(system.ApplyHitAilmentsAt(1, hit, 0, false).appliedBleed);
    const auto after = *system.GetState(1);
    POE_CHECK(after.debuffs.incision == 0);
    POE_CHECK_NEAR(after.poise[index].ratio, before.poise[index].ratio * 2.5, 1e-10);
    system.AdvanceActorTo(1, 4, false);
    const auto mid = *system.GetState(1);
    POE_CHECK(mid.debuffs.AccuracyFactor() == 1 && mid.debuffs.maimSeconds == 0 && mid.debuffs.dazeSeconds == 4);
    system.AdvanceActorTo(1, 8, false);
    POE_CHECK(!system.GetState(1) || !system.GetState(1)->debuffs.Active());
}

POE_TEST("P3b2 target extra damage respects its element, pre-hit state, and fire-only restriction")
{
    PassiveStatTotals p;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Gain 25% of Physical Damage as Extra Fire Damage against Heavy Stunned Enemies", p));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Gain 12% of Physical Damage as Extra Cold Damage against Dazed Enemies", p));
    DamagePacket packet;
    packet.byType[0] = {100, 100};
    DamageTypeValues one;
    one.fill(1);
    ConvertPassiveHitDamage(packet, p, false, p.extraDamage, {}, one, false);
    auto active = packet;
    POE_CHECK(!ResolveTargetAilmentExtra(packet, false, false, false));
    POE_CHECK(packet.TotalAverage() == 100);
    auto fire = active;
    RestrictToFire(fire);
    POE_CHECK(ResolveTargetAilmentExtra(fire, false, false, false, true, true) && fire.TotalAverage() == 25);
    POE_CHECK(ResolveTargetAilmentExtra(active, false, false, false, true, true) && active.TotalAverage() == 137);
}

POE_TEST("P3b2 a mace bonus checks both the weapon and the prior heavy stun")
{
    PassiveStatTotals passives;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("20% more Damage against Heavy Stunned Enemies with Maces", passives));
    const auto damage = [&](bool stunned, bool mace) {
        ActorAilmentState state;
        state.poise[static_cast<std::size_t>(PoiseKind::HeavyStun)].activeRemaining = stunned ? 1.0 : 0.0;
        TargetAilmentHitDamage modifiers;
        modifiers.conditional = passives.conditional;
        modifiers.isMace = mace;
        modifiers.basis.byType[0] = {100, 100};
        auto hit = modifiers.basis;
        DamagePacket ailments;
        (void)ResolveTargetAilmentHit(hit, modifiers, &state, ailments, {});
        return hit.TotalAverage();
    };
    POE_CHECK_NEAR(damage(true, true), 120.0, 1e-9);
    POE_CHECK(damage(true, false) == 100 && damage(false, true) == 100);
}

POE_TEST("P3b2 delayed updates preserve only the remaining maim after pin expires")
{
    PassiveStatTotals passives;
    passives.maimAfterUnpinSeconds = 4;
    HitAilmentInput hit;
    hit.targetPoiseThresholdPoe = 100;
    hit.pinHitPoe = 500;
    hit.debuffPassives = &passives;
    AilmentSystem system;
    POE_CHECK(system.ApplyHitAilmentsAt(42, hit, 1, false).appliedPin);
    const auto& pin = system.GetState(42)->poise[static_cast<std::size_t>(PoiseKind::Pin)];
    const double pinEnd = 1 + pin.activeRemaining;
    system.AdvanceActorTo(42, pinEnd + 1.5, false);
    POE_CHECK_NEAR(system.GetState(42)->debuffs.maimSeconds, 2.5, 1e-9);
    system.AdvanceActorTo(42, pinEnd + 4, false);
    POE_CHECK(!system.GetState(42) || !system.GetState(42)->debuffs.Active());
}

POE_TEST("P3b2 Withered on entry does not refresh an active stack")
{
    AilmentSystem system;
    PassiveStatTotals p;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Unwithered enemies are Withered for 8 seconds when they enter your Presence", p));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("20% increased Withered Magnitude", p));
    system.WitherOnEntry(42, 1, p, false);
    system.AdvanceActorTo(42, 4, false);
    system.WitherOnEntry(42, 4, p, false);
    const auto active = *system.GetState(42);
    POE_CHECK(active.debuffs.witherSeconds == 5 && active.debuffs.chaosTakenPct == 6);
    system.AdvanceActorTo(42, 9, false);
    POE_CHECK(!system.GetState(42));
}

POE_TEST("P3b2 Maim on a newly tracked enemy starts at the current combat time")
{
    AilmentSystem ailments;
    ailments.ApplyMaim(42, 10.0, false);
    (void)ailments.TickActorAt(42, 10.25, false);
    const auto* state = ailments.GetState(42);
    POE_CHECK(state);
    POE_CHECK_NEAR(state->debuffs.maimSeconds, 3.75, 1e-9);
    (void)ailments.TickActorAt(42, 14.0, false);
    POE_CHECK(!ailments.GetState(42));
}
