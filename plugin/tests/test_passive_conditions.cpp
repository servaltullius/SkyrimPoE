#include "test_harness.h"

#include "core/AilmentSystem.h"
#include "core/BowShotState.h"
#include "core/DamageConversion.h"
#include "core/RulesPack.h"
#include "core/EnergyShield.h"
#include "core/StatEngine.h"
#include "core/PeriodicGlory.h"
#include "core/MonsterModSystem.h"

#include <cmath>
#include <filesystem>

using namespace SkyrimPoE::Core;

namespace
{
    using PC = PassiveCondition;

    const DataPack& PassiveTestPack()
    {
        static const auto pack = [] {
            DataPack data;
            std::string error;
            if (!data.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json", &error))
                throw std::runtime_error(error);
            return data;
        }();
        return pack;
    }

    void Add(PassiveStatTotals& totals, std::string_view line)
    {
        if (!PassiveStatParser::ParsePoe2Line(line, totals))
            SkyrimPoE::Tests::Fail("ParsePoe2Line", __FILE__, __LINE__, std::string(line));
    }
}

POE_TEST("1.0 critical bonus uses pre-hit bleed, stagger or heavy stun, and the inclusive enemy life threshold")
{
    PassiveStatTotals legacy, p;
    legacy.poe2 = p.poe2 = p.choiceRules = true;
    for (auto line : {"15% increased Critical Damage Bonus against Stunned Enemies",
                      "30% increased Critical Damage Bonus against Bleeding Enemies",
                      "50% increased Critical Damage Bonus against Enemies that are on Low Life"}) {
        POE_CHECK(!PassiveStatParser::ParsePoe2Line(line, legacy));
        PassiveStatTotals node;
        node.choiceRules = true;
        Add(node, line);
        p.Merge(node);
    }
    POE_CHECK(!p.globalCritBonusIncPct && !p.incGlobalDamagePct && !p.incGlobalCritChancePct);
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("25% increased Critical Damage Bonus against High Alert Enemies", p));
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("15% increased Critical Damage Bonus against Poisoned Enemies", p));

    // 100% base bonus, 20% unconditional increase, 30% less bonus. No second base critical.
    const auto bonus = TargetCriticalBonus::From(p, 100, 20, 0.7);
    AilmentSystem system;
    const auto damage = [&](unsigned actor, bool stagger, double life) {
        const auto lifeFlags = TargetLifeFlags(life, 100, 0.35);
        return 184 * bonus.Factor(stagger, lifeFlags, system.GetState(actor));
    };
    POE_CHECK_NEAR(damage(1, false, 35.01), 184, 1e-9);
    POE_CHECK_NEAR(damage(1, false, 35.0), 219, 1e-9);
    POE_CHECK_NEAR(damage(1, true, 36), 194.5, 1e-9);
    HitAilmentInput in;
    in.physHitPoe = 100;
    in.heavyStunHitPoe = 1000;
    in.bleedChancePct = 100;
    in.bleedRoll01 = 0;
    const double first = damage(1, false, 36);
    const auto applied = system.ApplyHitAilmentsAt(1, in, 0, false);
    POE_CHECK(applied.appliedBleed && applied.appliedHeavyStun);
    POE_CHECK_NEAR(first, 184, 1e-9);
    POE_CHECK_NEAR(damage(1, false, 36), 215.5, 1e-9);
    POE_CHECK_NEAR(damage(1, true, 35), 250.5, 1e-9);
    POE_CHECK_NEAR(damage(2, false, 36), 184, 1e-9);
    system.ClearAilment(1, AilmentKind::Bleed);
    POE_CHECK_NEAR(damage(1, false, 35), 229.5, 1e-9);
    (void)system.TickActorAt(1, 60, false);
    POE_CHECK_NEAR(damage(1, false, 36), 184, 1e-9);
    const auto clamped = TargetCriticalBonus::From(p, 100, -120);
    POE_CHECK_NEAR(clamped.Factor(true, {}, nullptr), 1, 1e-9);
    POE_CHECK_NEAR(clamped.Factor(false, TargetLifeFlags(35, 100, 0.35), nullptr), 1.30, 1e-9);
    p.elementalOverload = true;
    POE_CHECK(!TargetCriticalBonus::From(p, 100, 0).Active());
    p.elementalOverload = false;
    p.resoluteTechnique = true;
    POE_CHECK(!TargetCriticalBonus::From(p, 100, 0).Active());
    p.resoluteTechnique = p.choiceRules = false;
    POE_CHECK(!TargetCriticalBonus::From(p, 100, 0).Active());
}

POE_TEST("1.0 Sundering boosts existing break, then only critical hits while that target is fully broken")
{
    constexpr auto line = "40% increased Critical Damage Bonus against Enemies with Fully Broken Armour";
    PassiveStatTotals legacy, p;
    legacy.poe2 = true;
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(line, legacy));
    p.choiceRules = p.poe2 = true;
    Add(p, "Critical Hits Break 25% increased Armour");
    Add(p, line);
    POE_CHECK(p.critBonusVsFullyBrokenPct == 40 && !p.globalCritBonusIncPct && !p.armourBreakHitPct);
    POE_CHECK(p.ArmourBreakIncrease(false, false) == 0 && p.ArmourBreakIncrease(false, true) == 25);
    const auto bonus = TargetCriticalBonus::From(p, 100, 0);
    EnemyArmourBreaks breaks;
    const auto observe = [&](unsigned actor, unsigned generation) {
        PassiveObservations target;
        target.Set(PC::TargetFullyBroken, breaks.IsFullyBroken(actor, generation));
        return target;
    };
    const auto damage = [&](const PassiveObservations& target, bool crit) {
        DamagePacket hit, ailments;
        const double base = crit ? 200.0 : 100.0;
        hit.byType[0] = { base, base };
        ailments = hit;
        (void)ApplyTargetCritical(hit, ailments, crit ? bonus : TargetCriticalBonus{}, false, target.flags, nullptr);
        POE_CHECK_NEAR(ailments.TotalAverage(), hit.TotalAverage(), 1e-9);
        return hit.TotalAverage();
    };
    const double threshold = EnemyArmourBreakThreshold(60);
    const double amount = threshold * 0.4 * (1 + p.ArmourBreakIncrease(false, true) / 100.0);
    POE_CHECK(!breaks.Accumulate(1, 1, threshold, amount, p));
    const auto before = observe(1, 1);
    POE_CHECK(breaks.Accumulate(1, 1, threshold, amount, p));
    POE_CHECK_NEAR(damage(before, true), 200, 1e-9);  // The crit that completed the break.
    POE_CHECK_NEAR(damage(observe(1, 1), true), 240, 1e-9);
    POE_CHECK_NEAR(damage(observe(1, 1), false), 100, 1e-9);
    POE_CHECK_NEAR(damage(observe(2, 1), true), 200, 1e-9);
    POE_CHECK_NEAR(damage(observe(1, 2), true), 200, 1e-9);

    // Both increases apply to the bonus only. The target's physical damage taken is a separate step.
    Add(p, "50% increased Critical Damage Bonus against Enemies that are on Low Life");
    const auto combined = TargetCriticalBonus::From(p, 100, 20, 0.7);
    auto low = observe(1, 1);
    low.Set(PC::TargetLow, true);
    POE_CHECK_NEAR(184 * combined.Factor(false, low.flags, nullptr), 247, 1e-9);
    const auto taken = ActiveRuleValues().armour.brokenEnemyHitDamageTakenPercent;
    POE_CHECK_NEAR(breaks.ApplyToDamage(1, 1, damage(low, true), 1.0, false), 240 * (1 + taken / 100), 1e-9);
    POE_CHECK_NEAR(breaks.ApplyToDamage(1, 1, damage(low, true), 0.0, false), 240, 1e-9);

    // A regular hit-only modifier and the critical correction must share the same target flags.
    Add(p, "20% increased Damage with Hits against Enemies with Fully Broken Armour");
    TargetAilmentHitDamage mods;
    mods.conditional = p.conditional;
    mods.basis.byType[0] = {200, 200};
    DamagePacket hit = mods.basis, ailments;
    POE_CHECK(ResolveTargetAilmentHit(hit, mods, nullptr, ailments, low));
    POE_CHECK(ApplyTargetCritical(hit, ailments, bonus, false, low.flags, nullptr));
    POE_CHECK_NEAR(hit.TotalAverage(), 288, 1e-9);
    POE_CHECK_NEAR(ailments.TotalAverage(), 240, 1e-9);

    const auto duration = ActiveRuleValues().armour.brokenEnemyDurationSeconds;
    breaks.Advance(duration - 0.5, 1);
    POE_CHECK_NEAR(damage(observe(1, 1), true), 240, 1e-9);
    breaks.Advance(0.5, 1);
    POE_CHECK_NEAR(damage(observe(1, 1), true), 200, 1e-9);
    breaks.ApplyFullyBroken(1, 1);
    breaks.Remove(1);
    POE_CHECK_NEAR(damage(observe(1, 1), true), 200, 1e-9);
}

POE_TEST("1.0 Spark, Cyclone and bound spells retain the attacker's critical terms across distinct targets")
{
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->slots[0] = { .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Spark" } };
    input->slots[1] = { .slotIndex = 1, .occupied = true, .gem = { .instanceId = 2, .gemId = "gem.Cyclone" } };
    input->enforceGemReadiness = false;
    auto& p = input->passives;
    p.poe2 = p.choiceRules = true;
    p.globalCritBonusIncPct = 20;
    p.spellCritBonusIncPct = 10;
    p.attackCritBonusIncPct = 5;
    Add(p, "30% increased Critical Damage Bonus against Bleeding Enemies");
    Add(p, "50% increased Damage with Hits against Bleeding Enemies");
    StatEngine engine;
    Config config;
    config.enforceGemRequirements = false;
    const auto& pack = PassiveTestPack();
    engine.SetLayer1(*input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto snap = engine.GetSnapshot();
    SkillSystem skills;
    const auto cast = skills.TryBuildHandCastSpell(0, *snap, input->slots, 100, 100, pack, config);
    POE_CHECK(cast && !cast->gen1.sources.empty());
    const auto source = Gen1SourceHitCast(*cast, cast->gen1.sources.front());
    POE_CHECK_NEAR(source.critMultiplierPct, 230, 1e-9);
    ActorAilmentState bleeding;
    bleeding.bleedRemaining = 1;
    POE_CHECK_NEAR(source.targetCritical.Factor(false, {}, &bleeding) * source.critMultiplierPct, 260, 1e-9);
    POE_CHECK_NEAR(source.targetCritical.Factor(false, {}, nullptr), 1, 1e-9);
    const auto& cyclone = snap->slotStats[1];
    POE_CHECK_NEAR(cyclone.targetCritical.Factor(false, {}, &bleeding) * cyclone.critMultiplierPct, 255, 1e-9);

    // The same rolled spell can hit multiple targets. Only the critical roll may take the extra bonus.
    for (const bool crit : {false, true}) {
        bool rolled = false;
        const auto dealt = SkillSystem::RollTriggeredSpellSkyrimDamage(source, pack, config, 0.5, crit ? 0 : 1, rolled);
        POE_CHECK(dealt > 0 && rolled == crit);
        auto modifiers = source.targetAilmentHitDamage;
        const auto mult = rolled ? source.critMultiplierPct / 100 : 1.0;
        auto hit = RollSpellDamagePacket(source.poeBaseHitDamage, 0.5, mult);
        modifiers.basis = RollSpellDamagePacket(modifiers.basis, 0.5, mult);
        DamagePacket ailments;
        POE_CHECK(ResolveTargetAilmentHit(hit, modifiers, &bleeding, ailments));
        const auto base = source.poeBaseHitDamage.TotalAverage();
        POE_CHECK(ApplyTargetCritical(hit, ailments, rolled ? source.targetCritical : TargetCriticalBonus{},
            false, {}, &bleeding) == crit);
        POE_CHECK_NEAR(hit.TotalAverage(), base * 1.5 * (crit ? 2.6 : 1), 1e-8);
        POE_CHECK_NEAR(ailments.TotalAverage(), base * (crit ? 2.6 : 1), 1e-8);
    }
    NativeSpellAugmentStats native;
    native.critDamageBonusPct = 70;
    const auto normal = ResolveNativeSpellCritical(native, snap.get());
    const auto bound = NativeSpellTargetCritical(native, *snap);
    POE_CHECK_NEAR((100 + normal.bonusPct) * bound.Factor(false, {}, &bleeding), 212, 1e-9);
    native.cannotCrit = true;
    POE_CHECK(!NativeSpellTargetCritical(native, *snap).Active());
    p.critBonusVsBleedingPct = 0;
    engine.SetLayer1(*input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    POE_CHECK(!engine.GetSnapshot()->slotStats[0].targetCritical.Active());
    POE_CHECK_NEAR(source.targetCritical.Factor(false, {}, &bleeding), 260.0 / 230, 1e-9);
}

POE_TEST("1.0 bow uses one critical roll, including the engine override and support's less modifier")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.baseWeaponCritChancePct = 10;
    auto& p = input.passives;
    p.poe2 = p.choiceRules = true;
    p.attackCritBonusIncPct = 20;
    p.weapons[static_cast<std::size_t>(PassiveWeapon::Bow)].critBonusIncPct = 10;
    Add(p, "50% increased Critical Damage Bonus against Enemies that are on Low Life");
    auto& main = input.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
    main.isWeapon = main.isTwoHanded = main.occupied = true;
    input.mainWeaponTag = "Bow";
    StatEngine engine;
    const auto& pack = PassiveTestPack();
    engine.SetLayer1(input);
    POE_CHECK(engine.RebuildIfDirty(pack, {}));
    BowShotSnapshot shot;
    shot.stats = engine.GetSnapshot();
    shot.gemStats = ResolveBowGemStats(pack, "gem.IceShot", 1);
    shot.supports.critBonusMult = 0.7;
    shot.criticalHit = ResolveBowCriticalHit(shot, 0);
    const auto low = TargetLifeFlags(35, 100, 0.35);
    const auto gem = BowImpactCritical(shot, false);
    POE_CHECK(gem.critical);
    POE_CHECK_NEAR(gem.damageMult, 1.91, 1e-9);
    POE_CHECK_NEAR(gem.damageMult * gem.targetBonus.Factor(false, low, nullptr), 2.26, 1e-9);
    POE_CHECK_NEAR(gem.targetBonus.Factor(false, {}, nullptr), 1, 1e-9);
    const auto engineCrit = BowImpactCritical(shot, true);
    POE_CHECK(engineCrit.critical && engineCrit.damageMult == 1);
    POE_CHECK_NEAR(210 * engineCrit.targetBonus.Factor(false, low, nullptr), 260, 1e-9);
    POE_CHECK_NEAR(200 * EngineWeaponTargetCritical(*shot.stats, false).Factor(false, low, nullptr), 250, 1e-9);
    POE_CHECK(!ResolveBowCriticalHit(shot, 100).targetBonus.Active());
}

POE_TEST("P3b event windows expire at the boundary and new casts refresh only their own spell")
{
    PassiveEventHistory history;
    for (unsigned index = 0; index < static_cast<unsigned>(PC::EventCount); ++index) {
        const auto event = static_cast<PC>(index);
        const PassivePredicate recent{event, kRecentlySeconds};
        POE_CHECK(!history.Advance(0).Matches(recent));
        history.Record(event);
        POE_CHECK(history.Advance(0).Matches(recent));
        POE_CHECK(history.Advance(3.75).Matches(recent));
        const auto expired = history.Advance(0.25);
        POE_CHECK(!expired.Matches(recent));
        POE_CHECK(expired.Matches({event, kRecentlySeconds, true}));
    }
    history.RecordSpell("first");
    history.RecordBlock(false);
    POE_CHECK(!history.Advance(1).Matches({PC::ShieldBlock, 4}));
    history.RecordSpell("second");
    history.RecordBlock(true);
    auto observed = history.Advance(3);
    POE_CHECK(observed.Matches({PC::ShieldBlock, 4}));
    POE_CHECK(observed.recentBlocks == 2 && observed.differentSpells == 2);
    history.RecordSpell("first");
    observed = history.Advance(5);
    POE_CHECK(observed.recentBlocks == 2 && observed.differentSpells == 1);
    observed = history.Advance(1);
    POE_CHECK(observed.recentBlocks == 1 && observed.differentSpells == 1);
    POE_CHECK(history.Advance(2).differentSpells == 0);
    POE_CHECK(history.Advance(0).recentBlocks == 0);
}

POE_TEST("P3b player and target flags change independently and radius follows PoB rounding")
{
    PassiveObservations obs;
    for (unsigned i = static_cast<unsigned>(PC::FullLife); i < static_cast<unsigned>(PC::PerStrength); ++i) {
        const auto kind = static_cast<PC>(i);
        POE_CHECK(!obs.Matches({kind}));
        obs.Set(kind, true);
        POE_CHECK(obs.Matches({kind}));
        POE_CHECK(!obs.Matches({kind, 0, true}));
        obs.Set(kind, false);
        POE_CHECK(obs.flags.none());
    }
    POE_CHECK_NEAR(PassiveRadius(kPresenceRadiusBase, 0, 10), 400, 0);
    POE_CHECK_NEAR(PassiveRadius(kPresenceRadiusBase, 25, 10), 440, 0);
    POE_CHECK_NEAR(PassiveRadius(kSurroundedRadiusBase, 0, 10), 300, 0);
}

POE_TEST("P3b damage crit speed evasion armour and ES recharge use the published snapshot")
{
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->enforceGemReadiness = false;
    input->armour = input->evasion = input->flatEnergyShield = 100.0;
    input->slots[0] = {.slotIndex = 0, .occupied = true, .gem = {.instanceId = 1, .gemId = "gem.Spark", .level = 1}};
    auto& p = input->passives;
    p.poe2 = true;
    Add(p, "10% increased Damage while holding a Shield");
    Add(p, "20% increased Damage if you have been Hit Recently");
    Add(p, "30% reduced Evasion Rating if you have been Hit Recently");
    Add(p, "40% increased Armour if you have been Hit Recently");
    Add(p, "25% increased Critical Hit Chance while holding a Shield");
    Add(p, "6% increased Cast Speed for each different Spell you've Cast in the last eight seconds");
    Add(p, "40% more Energy Shield Recharge Rate while on Low Energy Shield");
    Add(p, "20% more Energy Shield Recharge Rate while on Low Energy Shield");
    Add(p, "10% increased Damage taken while on Low Life");
    Add(p, "3% increased Movement Speed for each time you've Blocked in the past 10 seconds");
    Config config;
    config.enforceGemRequirements = false;
    auto engine = std::make_unique<StatEngine>();
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), config));
    const auto base = engine->GetSnapshot();
    PassiveEventHistory history;
    history.Record(PC::IncomingHit);
    history.RecordBlock(false);
    history.RecordSpell("spark");
    history.RecordSpell("arc");
    auto obs = history.Advance(0);
    obs.Set(PC::Shield, true);
    obs.Set(PC::LowEs, true);
    obs.Set(PC::LowLife, true);
    engine->SetPassiveConditions(obs);
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), config));
    const auto buff = engine->GetSnapshot();
    const auto& before = base->slotStats[0];
    const auto& after = buff->slotStats[0];
    POE_CHECK(before.baseHitDamage.TotalAverage() > 0);
    POE_CHECK_NEAR(after.baseHitDamage.TotalAverage(), before.baseHitDamage.TotalAverage() * 1.30, 1e-6);
    POE_CHECK_NEAR(after.EffectiveCritChancePct(), before.EffectiveCritChancePct() * 1.25, 1e-6);
    POE_CHECK_NEAR(after.castSpeedMult, before.castSpeedMult * 1.12, 1e-6);
    POE_CHECK_NEAR(buff->armour, base->armour * 1.4, 1e-6);
    POE_CHECK_NEAR(buff->evasion, base->evasion * 0.7, 1e-6);
    POE_CHECK_NEAR(buff->esRechargeRateMult, base->esRechargeRateMult * 1.4 * 1.2, 1e-6);
    POE_CHECK_NEAR(buff->incMovementSpeedPct, base->incMovementSpeedPct + 3, 1e-6);
    POE_CHECK_NEAR(buff->passiveAilments.DamageTakenFactor(), 1.1, 1e-6);
    obs.ages[static_cast<std::size_t>(PC::IncomingHit)] = 3.99;
    engine->SetPassiveConditions(obs);
    POE_CHECK(!engine->RebuildIfDirty(PassiveTestPack(), config));
    engine->SetPassiveConditions(history.Advance(10));
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), config));
    const auto restored = engine->GetSnapshot();
    POE_CHECK_NEAR(restored->armour, base->armour, 1e-6);
    POE_CHECK_NEAR(restored->slotStats[0].baseHitDamage.TotalAverage(), before.baseHitDamage.TotalAverage(), 1e-6);
}

POE_TEST("P3b scaled stats consume completed pools and invalidate at whole unit boundaries")
{
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->passives.poe2 = true;
    auto engine = std::make_unique<StatEngine>();
    Config config;
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), config));
    const auto base = engine->GetSnapshot();
    auto& p = input->passives;
    Add(p, "+1 to maximum Life per 2 Dexterity");
    Add(p, "+1 to maximum Energy Shield per 8 maximum Life");
    Add(p, "+1 to maximum Mana per 6 maximum Life");
    Add(p, "+1 to maximum Spirit per 25 maximum Life");
    Add(p, "1% increased Critical Damage Bonus per 50 current Life");
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("+1 to maximum Life per 8 maximum Life", p));
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("1% increased Skill Speed per 5 Dexterity", p));
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), config));
    const auto scaled = engine->GetSnapshot();
    POE_CHECK_NEAR(scaled->poeMaxLife, base->poeMaxLife + std::floor(base->dex / 2.0), 1e-6);
    POE_CHECK_NEAR(scaled->poeMaxEnergyShield, base->poeMaxEnergyShield + std::floor(scaled->poeMaxLife / 8), 1e-6);
    POE_CHECK_NEAR(scaled->poeMaxMana, base->poeMaxMana + std::floor(scaled->poeMaxLife / 6), 1e-6);
    POE_CHECK_NEAR(scaled->maxSpirit, base->maxSpirit + std::floor(scaled->poeMaxLife / 25), 1e-6);
    PassiveObservations obs;
    obs.currentLife = 99;
    engine->SetPassiveConditions(obs);
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), config));
    POE_CHECK_NEAR(engine->GetSnapshot()->passiveAilments.globalCritBonusIncPct, 1, 0);
    obs.currentLife = 60;
    engine->SetPassiveConditions(obs);
    POE_CHECK(!engine->RebuildIfDirty(PassiveTestPack(), config));
    obs.currentLife = 100;
    engine->SetPassiveConditions(obs);
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), config));
    POE_CHECK_NEAR(engine->GetSnapshot()->passiveAilments.globalCritBonusIncPct, 2, 0);
}

POE_TEST("P3b target damage uses pre-hit life and keeps hit-only increases out of ailment damage")
{
    PassiveStatTotals p;
    Add(p, "30% increased Damage with Hits against Enemies that are on Low Life");
    Add(p, "20% increased Damage against Shocked Enemies");
    TargetAilmentHitDamage mods;
    mods.conditional = p.conditional;
    mods.basis.byType[0] = {100, 100};
    ActorAilmentState shocked;
    shocked.shockRemaining = 1;
    for (const auto hp : {100, 36, 35, 1}) {
        PassiveObservations target;
        target.flags = TargetLifeFlags(hp, 100, 0.35);
        POE_CHECK(target.Matches({PC::TargetFull}) == (hp == 100));
        DamagePacket packet = mods.basis, ailment;
        POE_CHECK(ResolveTargetAilmentHit(packet, mods, &shocked, ailment, target));
        POE_CHECK_NEAR(packet.TotalAverage(), hp <= 35 ? 150 : 120, 1e-6);
        POE_CHECK_NEAR(ailment.TotalAverage(), 120, 1e-6);
    }
    POE_CHECK(TargetLifeFlags(0, 0, 0.35).none());
}

POE_TEST("P3b ES recharge emits one start per interrupted sequence and recovery respects the cap")
{
    EnergyShieldPool es;
    es.Configure();
    es.ResetFull(100);
    (void)es.AbsorbDamage(50, 1, false);
    const double delay = es.Snapshot().rechargeDelay;
    POE_CHECK(!es.Tick(delay + 1, true));
    POE_CHECK(!es.Tick(delay, false));
    POE_CHECK(es.Tick(0.125, false));
    POE_CHECK(!es.Tick(0.125, false));
    (void)es.AbsorbDamage(10, 1, false);
    POE_CHECK(es.Tick(delay + 0.125, false));
    es.Recover(100);
    POE_CHECK_NEAR(es.Snapshot().current, 100, 1e-6);
    POE_CHECK(!es.Tick(1, false));
}

POE_TEST("P3b conditional ailment chance reads the same life sample as damage and observes earlier ailments only")
{
    PassiveStatTotals totals;
    Add(totals, "20% chance to Poison against Enemies that are on Full Life");
    Add(totals, "10% chance to Poison against Enemies that are not Poisoned");
    PassiveObservations atHit;
    atHit.flags = TargetLifeFlags(100, 100, kLowPoolFraction);
    HitAilmentInput hit;
    hit.poisonChancePct = 5;
    ApplyTargetAilmentChance(hit, *totals.conditional, atHit, nullptr);
    POE_CHECK_NEAR(hit.poisonChancePct, 35, 1e-6);
    ActorAilmentState poisoned;
    poisoned.activePoisonCount = 1;
    HitAilmentInput next;
    atHit.flags = TargetLifeFlags(90, 100, kLowPoolFraction);
    ApplyTargetAilmentChance(next, *totals.conditional, atHit, &poisoned);
    POE_CHECK_NEAR(next.poisonChancePct, 0, 1e-6);
}

POE_TEST("P3b stagger recovery and ES restart honor their own duration rather than Recently")
{
    PassiveStatTotals totals;
    Add(totals, "Regenerate 3% of maximum Life over 1 second when Stunned");
    Add(totals, "50% increased Evasion Rating if Energy Shield Recharge has started in the past 2 seconds");
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("Regenerate 3% of extra Mana of maximum Life over 1 second when Stunned", totals));
    PassiveEventHistory history;
    history.Record(PC::Stunned);
    history.Record(PC::RechargeStart);
    for (int seconds = 0; seconds <= 2; ++seconds) {
        const auto now = history.Advance(seconds == 0 ? 0 : 1);
        PassiveStatTotals active;
        for (const auto& [condition, bonus] : totals.conditional->groups)
            if (now.Matches(condition)) active.Merge(bonus);
        POE_CHECK_NEAR(active.percentLifeRegen, seconds == 0 ? 3 : 0, 0);
        POE_CHECK_NEAR(active.incEvasionPct, seconds < 2 ? 50 : 0, 0);
    }
}

POE_TEST("P3 1.0 Crusade choices distinguish exactly one rare enemy from surrounded and refresh both multipliers")
{
    for (const bool justice : {false, true}) {
        auto input = std::make_unique<Layer1Input>();
        input->gemGeneration = 1;
        auto& p = input->passives;
        p.poe2 = true;
        const auto attack = justice ? "15% more Damage while a single Rare or Unique enemy is in your Presence" :
            "15% more Damage while Surrounded";
        const auto defense = justice ? "15% less Damage taken while Surrounded" :
            "15% less Damage taken while a single Rare or Unique enemy is in your Presence";
        POE_CHECK(!PassiveStatParser::ParsePoe2Line(attack, p) && !PassiveStatParser::ParsePoe2Line(defense, p));
        p.choiceRules = true;
        Add(p, "Skills which require Glory generate 3 Glory every 2 seconds");
        Add(p, attack);
        Add(p, defense);
        p.incDamageTakenPct = 10.0;
        Config config;
        auto engine = std::make_unique<StatEngine>();
        engine->SetLayer1(*input);
        for (const auto rare : {0, 1, 2, 1, 0}) {
            for (const auto close : {4, 5}) {
                NearbyPassives scan{400.0, 300.0};
                scan.ObserveEnemy(401.0, true);
                for (int i = 0; i < rare; ++i) scan.ObserveEnemy(400.0, true);
                for (int i = 0; i < close; ++i) scan.ObserveEnemy(300.0, false);
                PassiveObservations obs;
                scan.Apply(obs);
                POE_CHECK(obs.Matches({PC::SingleRareNearby}) == (rare == 1));
                POE_CHECK(obs.Matches({PC::RareNearby}) == (rare > 0));
                engine->SetPassiveConditions(obs);
                (void)engine->RebuildIfDirty(PassiveTestPack(), config);
                const auto stats = engine->GetSnapshot();
                const auto& applied = stats->passiveAilments;
                POE_CHECK_NEAR(applied.periodicGlory, 3.0, 1.e-6);
                const bool damage = justice ? rare == 1 : close >= 5;
                const bool protection = justice ? close >= 5 : rare == 1;
                POE_CHECK(applied.crusadeDamage == damage);
                POE_CHECK_NEAR(applied.DamageTakenFactor(), 1.10 * (protection ? 0.85 : 1.0), 1.e-6);
                MonsterHitResistance mods;
                mods.poe2 = mods.painAttunementActive = true;
                mods.crusadeDamage = applied.crusadeDamage;
                for (const bool dot : {false, true}) {
                    mods.isDamageOverTime = dot;
                    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Physical, mods),
                        1.20 * (damage ? 1.15 : 1.0), 1.e-6);
                }
            }
        }
    }
}

POE_TEST("P3 1.0 periodic Glory belongs to eligible gem instances and has no inactive or duplicate income")
{
    auto stats = std::make_unique<StatSnapshot>();
    auto& p = stats->passiveAilments;
    p.choiceRules = true;
    p.periodicGlory = 3;
    PeriodicGlory balances;
    auto& slots = stats->slotStats;
    slots[0].gemInstanceId = 1;
    slots[0].gloryCost = 20;
    slots[1].gemInstanceId = 2;
    slots[1].gloryCost = 100;
    slots[2].gemInstanceId = 3;
    slots[3] = slots[0];
    balances.Advance(*stats, 1.75);
    balances.Advance(*stats, 0.0);
    POE_CHECK(balances.Current(1) == 0);
    balances.Advance(*stats, 0.25);
    POE_CHECK(balances.Current(1) == 3 && balances.Current(2) == 3 && balances.Current(3) == 0);
    std::swap(slots[0], slots[1]);
    slots[3] = {};
    balances.Advance(*stats, 12.5);
    POE_CHECK(balances.Current(1) == 20 && balances.Current(2) == 21);
    p.periodicGlory += 1;
    slots[1].gemInstanceId = 4;
    balances.Advance(*stats, 1.5);
    POE_CHECK(balances.Current(1) == 0 && balances.Current(2) == 25 && balances.Current(4) == 0);
    p.periodicGlory = 0;
    balances.Advance(*stats, 0);
    POE_CHECK(balances.Current(2) == 25);
}

POE_TEST("1.0 Glory events deduplicate slots and rate-limit each enemy separately per skill instance")
{
    auto stats = std::make_unique<StatSnapshot>();
    stats->passiveAilments.choiceRules = true;
    auto& slots = stats->slotStats;
    slots[0].gemInstanceId = 1;
    slots[0].gloryCost = 10;
    slots[1] = slots[0];
    slots[2].gemInstanceId = 2;
    slots[2].gloryCost = 20;
    slots[3].gemInstanceId = 3;
    PeriodicGlory balances;

    POE_CHECK(balances.Gain(*stats, 1, 3, 101) == 1);
    POE_CHECK(balances.Gain(*stats, 0, 4, 101) == 1);
    POE_CHECK(balances.Current(1) == 3 && balances.Current(2) == 4 && balances.Current(3) == 0);
    POE_CHECK(balances.Gain(*stats, 0, 2, 102) == 2);
    POE_CHECK(balances.Gain(*stats, 0, 0, 103) == 0);
    POE_CHECK(balances.Gain(*stats, 0, std::numeric_limits<double>::infinity(), 103) == 0);
    balances.Advance(*stats, 0.25);
    POE_CHECK(balances.Gain(*stats, 0, 10, 101) == 0);
    balances.Advance(*stats, 0.25);
    POE_CHECK(balances.Gain(*stats, 1, 10, 101) == 1);
    POE_CHECK(balances.Current(1) == 10 && balances.Current(2) == 6);
    POE_CHECK(!balances.TrySpend(*stats, 2) && balances.Current(2) == 6);
    POE_CHECK(balances.TrySpend(*stats, 1) && balances.Current(1) == 0);
    POE_CHECK(!balances.TrySpend(*stats, 1) && !balances.TrySpend(*stats, 0));
    POE_CHECK(balances.Gain(*stats, 1, 10, 101) == 0);
    POE_CHECK(balances.Gain(*stats, 2, 20) == 1 && balances.TrySpend(*stats, 2));

    // Hits taken: once per 0.5 s from one enemy, once from each of two, and never at the cost of striking back.
    PeriodicGlory struck;
    const auto hitBy = [&](std::uint32_t enemy) { return struck.Gain(*stats, 1, 1, enemy, GlorySource::Struck); };
    POE_CHECK(hitBy(101) == 1 && hitBy(101) == 0);
    struck.Advance(*stats, 0.2);
    POE_CHECK(hitBy(101) == 0 && hitBy(102) == 1);
    POE_CHECK(struck.Gain(*stats, 1, 5, 101) == 1 && struck.Current(1) == 7);
    struck.Advance(*stats, 0.3);
    POE_CHECK(hitBy(101) == 1 && hitBy(102) == 0 && struck.Current(1) == 8);
}

POE_TEST("1.0 Glory loses only time beyond the grace period and pauses decay on a new gain")
{
    auto stats = std::make_unique<StatSnapshot>();
    stats->passiveAilments.choiceRules = true;
    auto& slot = stats->slotStats[0];
    slot.gemInstanceId = 1;
    slot.gloryCost = 20;
    PeriodicGlory batched;
    PeriodicGlory stepped;

    POE_CHECK(batched.Gain(*stats, 0, 20, 101) == 1 && stepped.Gain(*stats, 0, 20, 101) == 1);
    batched.Advance(*stats, 15.125);
    stepped.Advance(*stats, 14.75);
    POE_CHECK(stepped.Current(1) == 20);
    stepped.Advance(*stats, 0.25);
    POE_CHECK(stepped.Current(1) == 20);
    stepped.Advance(*stats, 0.125);
    POE_CHECK(batched.Current(1) == 19.75 && stepped.Current(1) == batched.Current(1));

    POE_CHECK(batched.Gain(*stats, 1, 1) == 1);
    batched.Advance(*stats, 15.5);
    POE_CHECK(batched.Current(1) == 19);
    batched.Advance(*stats, 100);
    POE_CHECK(batched.Current(1) == 0);
}

POE_TEST("1.0 Glory blocks all copies of an active non-Banner skill and keeps Banner generation")
{
    auto stats = std::make_unique<StatSnapshot>();
    stats->passiveAilments.choiceRules = true;
    auto& slots = stats->slotStats;
    slots[0].gemInstanceId = 1;
    slots[0].gemId = "gem.SlamWithGlory";
    slots[0].gloryCost = 10;
    slots[1] = slots[0];
    slots[1].gemInstanceId = 2;
    slots[2].gemInstanceId = 3;
    slots[2].gemId = "gem.BannerWithGlory";
    slots[2].gloryCost = 20;
    PeriodicGlory balances;
    POE_CHECK(balances.Gain(*stats, 1, 10) == 1 && balances.TrySpend(*stats, 1));
    balances.SetActive(*stats, 1, true);
    balances.SetActive(*stats, 3, true, true);
    POE_CHECK(balances.Gain(*stats, 0, 3, 101) == 1);
    POE_CHECK(balances.Current(1) == 0 && balances.Current(2) == 0 && balances.Current(3) == 3);
    stats->passiveAilments.periodicGlory = 2;
    balances.Advance(*stats, 2.0);
    POE_CHECK(balances.Current(1) == 0 && balances.Current(2) == 0 && balances.Current(3) == 5);

    slots[0] = {};
    POE_CHECK(balances.Gain(*stats, 2, 3, 101) == 0);
    balances.SetActive(*stats, 1, false);
    POE_CHECK(balances.Gain(*stats, 2, 3, 101) == 1);
    POE_CHECK(balances.Current(1) == 0 && balances.Current(2) == 3);
    slots[1].gemInstanceId = 4;
    POE_CHECK(balances.Gain(*stats, 4, 5, 101) == 1);
    POE_CHECK(balances.Current(2) == 0 && balances.Current(4) == 5);
    stats->passiveAilments.choiceRules = false;
    POE_CHECK(balances.Gain(*stats, 0, 10) == 0 && balances.Current(3) == 0 && balances.Current(4) == 0);
}

POE_TEST("P3b a summon is an ally, a companion is a follower, and surrounded requires five enemies inside its own radius")
{
    NearbyPassives scan{400, 300};
    PassiveObservations obs;
    scan.ObserveAlly(400, true, true);
    scan.ObserveAlly(401, true, false);
    scan.ObserveEnemy(401, true);
    for (int i = 0; i < 4; ++i) scan.ObserveEnemy(300, false);
    scan.ObserveEnemy(301, false);
    scan.Apply(obs);
    POE_CHECK(obs.Matches({PC::Ally}) && !obs.Matches({PC::Companion}));
    POE_CHECK(scan.hostiles == 5 && !obs.Matches({PC::Surrounded}) && !obs.Matches({PC::RareNearby}));
    scan.ObserveAlly(400, true, false);
    scan.ObserveEnemy(400, true);
    scan.ObserveEnemy(300, false);
    scan.Apply(obs);
    POE_CHECK(obs.Matches({PC::Companion}) && obs.Matches({PC::RareNearby}) && obs.Matches({PC::Surrounded}));
    NearbyPassives{400, 300}.Apply(obs);
    POE_CHECK(obs.flags.none());
}

POE_TEST("P3b full, low, and empty resource predicates switch at their inclusive boundaries")
{
    PassiveObservations obs;
    SetResourceConditions(obs, 100, 100, false, 100, 100);
    POE_CHECK(obs.Matches({PC::FullMana}) && obs.Matches({PC::FullEs}) && obs.Matches({PC::HasEs}));
    SetResourceConditions(obs, 35.01, 100, false, 35.01, 100);
    POE_CHECK(!obs.Matches({PC::LowMana}) && !obs.Matches({PC::LowEs}));
    POE_CHECK(!obs.Matches({PC::FullMana}) && !obs.Matches({PC::FullEs}));
    SetResourceConditions(obs, 35, 100, false, 35, 100);
    POE_CHECK(obs.Matches({PC::LowMana}) && obs.Matches({PC::LowEs}) && obs.Matches({PC::HasEs}));
    SetResourceConditions(obs, 100, 100, true, 0, 0);
    POE_CHECK(obs.Matches({PC::LowMana}) && !obs.Matches({PC::FullMana}));
    POE_CHECK(!obs.Matches({PC::FullEs}) && !obs.Matches({PC::LowEs}) && !obs.Matches({PC::HasEs}));
}

POE_TEST("1.0 Opening critical bonus and life gain independently request pre-hit life")
{
    StatSnapshot stats;
    auto& p = stats.passiveAilments;
    p.poe2 = true;
    const auto critical = "Opening Blows have 30% increased Critical Damage Bonus";
    const auto life = "Gain 10 Life on dealing an Opening Blow";
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(critical, p));
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(life, p));
    p.choiceRules = true;
    Add(p, critical);
    Add(p, critical);
    Add(p, "Opening Blows have 45% increased Critical Damage Bonus");
    const auto bonus = TargetCriticalBonus::From(p, 100, 20);
    TargetAilmentHitDamage mods;
    POE_CHECK(!mods.NeedsOpening(0) && mods.NeedsOpening(bonus.openingPct));
    PassiveObservations target;
    POE_CHECK(bonus.Factor(false, target.flags, nullptr) == 1);
    target.Set(PC::TargetOpeningBlow, true);
    POE_CHECK_NEAR(220 * bonus.Factor(false, target.flags, nullptr), 325.0, 1e-9);
    Add(p, life);
    DamagePacket hit;
    hit.byType[0] = {100, 100};
    ApplyNativeHitBonuses(hit, stats, {.attack = true}, false, false, mods);
    POE_CHECK(mods.NeedsOpening(0) && mods.openingLife == 10 && hit.TotalAverage() == 100);
    p.choiceRules = false;
    POE_CHECK(!TargetCriticalBonus::From(p, 100, 0).Active() && p.OpeningLifeGain() == 0);
}

POE_TEST("1.0 Pin uses converted damage once and routes its extra through physical scaling and restrictions")
{
    StatSnapshot stats;
    auto& p = stats.passiveAilments;
    p.poe2 = p.choiceRules = true;
    Add(p, "Gain 15% of Damage as Extra Physical Damage against Pinned Enemies");
    stats.nativeHits.attackIncPct[0] = 100.0;
    ActorAilmentState state;
    state.poise[static_cast<std::size_t>(PoiseKind::Pin)].activeRemaining = 1.0;
    const auto check = [&](bool pin, bool noElemental, double expected) {
        DamagePacket hit, ailments;
        hit.byType[0] = {60, 60};
        hit.byType[static_cast<std::size_t>(DamageType::Fire)] = {40, 40};
        TargetAilmentHitDamage mods;
        ApplyNativeHitBonuses(hit, stats, {.attack = true}, false, false, mods);
        FilterDamagePacket(hit, noElemental, false);
        (void)ResolveTargetAilmentHit(hit, mods, pin ? &state : nullptr, ailments);
        POE_CHECK_NEAR(hit.TotalAverage(), expected, 1e-9);
        POE_CHECK_NEAR(ailments.TotalAverage(), expected, 1e-9);
        POE_CHECK(!ResolveTargetAilmentExtra(hit, false, false, false, false, false, true));
    };
    check(false, false, 160);
    check(true, false, 190);
    check(true, true, 150);
    p.dealOnlyFire = true;
    check(true, false, 40);
}

POE_TEST("1.0 Intimidate begins on immobilisation, does not extend on ordinary hits and adds to damage taken")
{
    PassiveStatTotals p;
    const auto text = "Enemies are Intimidated for 4 seconds when you Immobilise them";
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(text, p));
    p.choiceRules = p.poe2 = true;
    Add(p, text);
    Add(p, text);
    HitAilmentInput hit;
    hit.targetPoiseThresholdPoe = 100;
    hit.pinHitPoe = 500;
    hit.debuffPassives = &p;
    AilmentSystem system;
    POE_CHECK(system.ApplyHitAilmentsAt(1, hit, 1, false).appliedPin);
    POE_CHECK(system.GetState(1)->debuffs.IntimidatePct() == 0);
    hit.targetIsEnemy = true;
    POE_CHECK(system.ApplyHitAilmentsAt(2, hit, 1, false).appliedPin);
    const auto& debuffs = system.GetState(2)->debuffs;
    POE_CHECK(debuffs.intimidateSeconds == 4 && debuffs.IntimidatePct() == 10);
    MonsterHitResistance resistance;
    resistance.poe2 = true;
    resistance.shockTakenIncPct = 20;
    resistance.intimidateTakenPct = debuffs.IntimidatePct();
    resistance.armourBreakHitDamageTakenPct[0] = 15;
    POE_CHECK_NEAR(1.2 * MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Physical, resistance), 1.45, 1e-9);
    resistance.isDamageOverTime = true;
    POE_CHECK_NEAR(1.2 * MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Physical, resistance), 1.30, 1e-9);
    hit.pinHitPoe = 0;
    POE_CHECK(!system.ApplyHitAilmentsAt(2, hit, 3, false).appliedPin);
    POE_CHECK(system.GetState(2)->debuffs.intimidateSeconds == 2);
    system.AdvanceActorTo(2, 5, false);
    POE_CHECK(!system.GetState(2) || system.GetState(2)->debuffs.IntimidatePct() == 0);
}

POE_TEST("1.0 local Armour Break adds once to melee hits before increases and rarity")
{
    PassiveStatTotals p;
    p.armourBreakHitPct = 10;
    SkillAilmentModifiers hit;
    hit.weaponArmourBreak = 25;
    POE_CHECK(hit.HitArmourBreak(p, true, 100) == 10);
    p.choiceRules = true;
    POE_CHECK(hit.HitArmourBreak(p, true, 100) == 35);
    hit.damageDealtPoe = 50;
    POE_CHECK(hit.HitArmourBreak(p, true, 100) == 30);
    POE_CHECK(hit.HitArmourBreak(p, false, 100) == 5);
    for (bool* exclude : {&hit.projectile, &hit.nonWeaponNonMelee, &hit.skipHeavyStun}) {
        *exclude = true;
        POE_CHECK(hit.HitArmourBreak(p, true, 100) == 5);
        *exclude = false;
    }
    p.armourBreakHitPct = 0;
    POE_CHECK(hit.HitArmourBreak(p, true, 100) == 25);
}

POE_TEST("1.0 Conqueror Plate refreshes a single Intimidate only on the attacker")
{
    AilmentSystem system;
    PassiveStatTotals gear;
    gear.intimidateWhenHitSeconds = 4;
    system.IntimidateWhenHit(42, 1, gear, false);
    POE_CHECK(!system.GetState(42));
    gear.choiceRules = true;
    system.IntimidateWhenHit(0, 1, gear, false);
    POE_CHECK(!system.GetState(0));
    system.IntimidateWhenHit(42, 1, gear, false);
    POE_CHECK(system.GetState(42)->debuffs.IntimidatePct() == 10);
    system.IntimidateWhenHit(42, 3, gear, true);
    POE_CHECK(system.GetState(42)->debuffs.intimidateSeconds == 4);
    gear.intimidateWhenHitSeconds = 0;
    system.IntimidateWhenHit(42, 5, gear, false);
    system.AdvanceActorTo(42, 6.75, false);
    POE_CHECK(system.GetState(42)->debuffs.intimidateSeconds == 0.25);
    system.AdvanceActorTo(42, 7, false);
    POE_CHECK(!system.GetState(42) || system.GetState(42)->debuffs.IntimidatePct() == 0);
}

POE_TEST("1.0 active block checks a successful block with a raised shield")
{
    PassiveStatTotals p;
    const auto line = "25% increased Chance to Block if you've Blocked a Hit with a Blocking Skill Recently";
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(line, p));
    p.choiceRules = p.poe2 = true;
    Add(p, line);
    const PassivePredicate condition{PC::ShieldBlock, kRecentlySeconds};
    POE_CHECK(p.conditional->groups.at(condition).incBlockChancePct == 25);
    PassiveEventHistory history;
    history.RecordBlock(false);
    POE_CHECK(!history.Advance(0).Matches(condition));
    history.RecordBlock(true);
    POE_CHECK(history.Advance(3.9).Matches(condition));
    POE_CHECK(!history.Advance(0.2).Matches(condition));
}

POE_TEST("1.0 combat windows count distinct pins and capped kills, refreshing and expiring independently")
{
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->evasion = 100;
    auto& p = input->passives;
    p.poe2 = true;
    for (const auto* line : {
        "30% increased Damage if you've killed a Bleeding Enemy Recently",
        "20% increased Area of Effect if you've Stunned an Enemy with a Two Handed Melee Weapon Recently",
        "16% increased Damage if you've inflicted a Damaging Ailment in the past 8 seconds",
        "10% increased Critical Damage Bonus for each Enemy you've Pinned in the past 8 seconds",
        "5% increased Physical Damage per Blinded Enemy in your Presence",
        "2% increased Attack Speed with Swords per Enemy killed Recently, up to a maximum of 20%",
        "Sword Skills have 3% increased Area of Effect per Enemy killed Recently, up to a maximum of 30%",
        "Enemies Blinded by you have 30% reduced Critical Hit Chance",
        "You have Stolen Sight while a Blinded enemy is in your Presence",
        "Leech Mana 8% faster" }) {
        POE_CHECK(!PassiveStatParser::ParsePoe2Line(line, p));
        p.choiceRules = true;
        Add(p, line);
        p.choiceRules = false;
    }
    p.choiceRules = true;
    p.blindEffectIncPct = 50;
    POE_CHECK(p.manaLeechFasterPct == 8);
    PassiveStatTotals scaled;
    scaled.choiceRules = true;
    Add(scaled, "4% increased Attack Speed with Swords per Enemy killed Recently, up to a maximum of 18%");
    PassiveObservations count;
    count.recentKills = 5;
    const auto& [predicate, bonus] = *scaled.conditional->groups.begin();
    POE_CHECK(scaled.AddScaled(predicate.kind, bonus, count.PlayerStacks(predicate)));
    POE_CHECK(scaled.swordSpeedIncPct == 18);
    MonsterOutgoingModifier mods;
    mods.critChanceIncPct = -p.blindEnemyCritReductionPct;
    POE_CHECK_NEAR(mods.DeadlyCritChance(), 0.14, 1e-9);
    mods.critChanceIncPct = -120;
    POE_CHECK(mods.DeadlyCritChance() == 0);
    auto engine = std::make_unique<StatEngine>();
    engine->SetLayer1(*input);
    Config cfg;
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), cfg));
    const auto base = engine->GetSnapshot();
    PassiveEventHistory history;
    history.RecordPin(1);
    history.RecordPin(2);
    history.Record(PC::InflictedDamaging);
    history.Record(PC::TwoHandStun);
    history.Record(PC::KilledBleeding);
    for (int i = 0; i < 12; ++i) history.Record(PC::Kill);
    (void)history.Advance(2);
    history.RecordPin(2);
    auto obs = history.Advance(0);
    POE_CHECK(obs.PlayerStacks({PC::BlindedNearby}) == 0);
    POE_CHECK(base->passiveAilments.incPhysicalDamagePct == 0);
    obs.blindedEnemies = 2;
    POE_CHECK(obs.PlayerStacks({PC::BlindedNearby}) == 2);
    engine->SetPassiveConditions(obs);
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), cfg));
    const auto active = engine->GetSnapshot();
    const auto& a = active->passiveAilments;
    POE_CHECK(a.incGlobalDamagePct == 46 && a.incAreaOfEffectPct == 20);
    POE_CHECK(a.globalCritBonusIncPct == 20 && a.incPhysicalDamagePct == 10);
    POE_CHECK(a.swordAreaIncPct == 30 && a.weapons[static_cast<std::size_t>(PassiveWeapon::Sword)].speedIncPct == 20);
    POE_CHECK(a.weapons[static_cast<std::size_t>(PassiveWeapon::Axe)].speedIncPct == 0);
    POE_CHECK(a.incGlobalCritChancePct == 45);
    POE_CHECK_NEAR(active->evasion, base->evasion * 1.30, 1e-6);
    engine->SetPassiveConditions(history.Advance(2));
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), cfg));
    const auto expired = engine->GetSnapshot();
    const auto& b = expired->passiveAilments;
    POE_CHECK(b.incGlobalDamagePct == 16 && b.incAreaOfEffectPct == 0 && b.swordAreaIncPct == 0);
    POE_CHECK(b.incGlobalCritChancePct == 0 && b.globalCritBonusIncPct == 20);
    engine->SetPassiveConditions(history.Advance(4));
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), cfg));
    const auto last = engine->GetSnapshot();
    POE_CHECK(last->passiveAilments.incGlobalDamagePct == 0 && last->passiveAilments.globalCritBonusIncPct == 10);
    POE_CHECK(history.Advance(2).pinnedEnemies == 0);
    for (std::uint32_t id = 1; id <= 6; ++id) history.RecordPin(id);
    engine->SetPassiveConditions(history.Advance(0));
    POE_CHECK(engine->RebuildIfDirty(PassiveTestPack(), cfg));
    POE_CHECK(engine->GetSnapshot()->passiveAilments.globalCritBonusIncPct == 50);
}

POE_TEST("1.0 Opening Blows use inclusive pre-hit life per target, including promoted bosses")
{
    using enum MonsterRarity;
    const auto check = [](MonsterRarity rarity, bool boss, double threshold) {
        POE_CHECK(IsOpeningBlow(240, 240, rarity, boss));
        POE_CHECK(IsOpeningBlow(threshold, 240, rarity, boss));
        POE_CHECK(!IsOpeningBlow(std::nextafter(threshold, 0.0), 240, rarity, boss));
        // Healing above the threshold can qualify another hit on the same enemy.
        POE_CHECK(IsOpeningBlow(threshold + 1, 240, rarity, boss));
    };
    check(Normal, false, 156);
    check(Magic, false, 192);
    check(Rare, false, 216);
    for (auto rank : {Normal, Magic, Rare}) check(rank, true, 228);
    POE_CHECK(!IsOpeningBlow(1, 0, Normal, false));
    POE_CHECK(!IsOpeningBlow(1, -1, Normal, false));
    POE_CHECK(!IsOpeningBlow(std::numeric_limits<double>::infinity(), 100, Normal, false));
    POE_CHECK(!IsOpeningBlow(50, std::numeric_limits<double>::quiet_NaN(), Normal, false));
}

POE_TEST("1.0 Opening Blows add to hit increases before the clamp, never to the ailment basis")
{
    constexpr auto line = "Opening Blows deal 24% increased Damage";
    StatSnapshot stats;
    auto& p = stats.passiveAilments;
    p.poe2 = true;
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(line, p));
    p.choiceRules = true;
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("Opening Blows have 30% increased Critical Hit Chance", p));
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("Opening Blows deal 24% increased Damage over Time", p));
    PassiveStatTotals node;
    node.poe2 = node.choiceRules = true;
    Add(node, line);
    p.Merge(node);
    p.Merge(node);
    POE_CHECK(p.OpeningBlowIncrease() == 48 && p.incGlobalDamagePct == 0);
    stats.nativeHits.attackIncPct.fill(50);
    stats.nativeHits.spellIncPct.fill(50);
    const auto check = [&](NativeHitKind kind, bool opening, double expected, double expectedAilment) {
        DamagePacket hit, ailments;
        hit.byType[0] = {100, 100};
        TargetAilmentHitDamage mods;
        ApplyNativeHitBonuses(hit, stats, kind, false, false, mods);
        PassiveObservations target;
        target.Set(PC::TargetOpeningBlow, opening);
        (void)ResolveTargetAilmentHit(hit, mods, nullptr, ailments, target);
        POE_CHECK_NEAR(hit.TotalAverage(), expected, 1e-9);
        POE_CHECK_NEAR(ailments.TotalAverage(), expectedAilment, 1e-9);
        return mods.AftershockOpeningExtra();
    };
    const NativeHitKind slam{.attack = true, .melee = true, .area = true};
    POE_CHECK_NEAR(check(slam, true, 198, 150), 48, 1e-9);
    POE_CHECK_NEAR(check(slam, false, 150, 150), 48, 1e-9);
    POE_CHECK(check({.area = true}, true, 198, 150) == 0);
    p.projectileHitDamagePerPiercePct = 20;
    for (bool attack : {false, true}) {
        const NativeHitKind pierced{.attack = attack, .projectile = true, .piercedEnemies = 2};
        check(pierced, true, 238, 150);
        check(pierced, false, 190, 150);
    }
    p.choiceRules = false;
    check(slam, true, 150, 150);
    p.choiceRules = true;
    p.poe2 = false;
    check(slam, true, 150, 150);
    p.poe2 = true;
    stats.nativeHits.attackIncPct.fill(-120);
    POE_CHECK_NEAR(check(slam, true, 28, 0), 28, 1e-9);
    check(slam, false, 0, 0);
}

POE_TEST("1.0 native projectile hits: prior pierces stack additively without increasing ailments")
{
    constexpr auto small = "Projectiles deal 5% increased Damage with Hits for each time they have Pierced";
    constexpr auto notable = "Projectiles deal 15% increased Damage with Hits for each time they have Pierced";
    StatSnapshot stats;
    auto& p = stats.passiveAilments;
    p.poe2 = true;
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(small, p));
    p.choiceRules = true;
    Add(p, small);
    Add(p, notable);
    POE_CHECK_NEAR(p.projectileHitDamagePerPiercePct, 20.0, 1e-12);
    stats.nativeHits.projectileIncPct = 50;
    const auto check = [&](NativeHitKind kind, double expected, double expectedAilment) {
        DamagePacket hit, ailments;
        const double base = kind.piercedEnemies ? 80 : 100;
        hit.byType[0] = {base, base};
        TargetAilmentHitDamage mods;
        ApplyNativeHitBonuses(hit, stats, kind, false, false, mods);
        (void)ResolveTargetAilmentHit(hit, mods, nullptr, ailments);
        POE_CHECK_NEAR(hit.TotalAverage(), expected, 1e-9);
        POE_CHECK_NEAR(ailments.TotalAverage(), expectedAilment, 1e-9);
    };
    for (bool attack : {false, true}) {
        check({.attack = attack, .projectile = true}, 150, 150);
        check({.attack = attack, .projectile = true, .piercedEnemies = 1}, 136, 120);
        check({.attack = attack, .projectile = true, .piercedEnemies = 2}, 152, 120);
        check({.attack = attack, .piercedEnemies = 2}, 80, 80);
    }
    p.choiceRules = false;
    check({.projectile = true, .piercedEnemies = 2}, 120, 120);
    p.choiceRules = true;
    p.poe2 = false;
    check({.projectile = true, .piercedEnemies = 2}, 120, 120);
}

POE_TEST("P3b4 projectile distance is hit-only and changes at the exact thresholds")
{
    PassiveStatTotals totals;
    Add(totals, "Projectiles deal 15% increased Damage with Hits against Enemies further than 6m");
    Add(totals, "Projectiles deal 25% increased Damage with Hits against Enemies within 2m");
    PassiveObservations target;
    target.Set(PC::TargetDistance, true);
    TargetAilmentHitDamage modifiers;
    modifiers.conditional = totals.conditional;
    modifiers.isProjectile = true;
    modifiers.basis.byType[0] = {10, 10};
    DamagePacket ailments;
    for (const auto [metres, expected] : {std::pair{2.0, 12.5}, {6.0, 10.0}}) {
        target.targetDistanceMetres = metres;
        auto hit = modifiers.basis;
        (void)ResolveTargetAilmentHit(hit, modifiers, nullptr, ailments, target);
        POE_CHECK_NEAR(hit.TotalAverage(), expected, 1e-9);
    }
    target.targetDistanceMetres = 6.01;
    auto packet = modifiers.basis;
    POE_CHECK(ResolveTargetAilmentHit(packet, modifiers, nullptr, ailments, target));
    POE_CHECK_NEAR(packet.TotalAverage(), 11.5, 1e-9);
    POE_CHECK_NEAR(ailments.TotalAverage(), 10.0, 1e-9);
    modifiers.isProjectile = false;
    packet = modifiers.basis;
    POE_CHECK(!ResolveTargetAilmentHit(packet, modifiers, nullptr, ailments, target));
    POE_CHECK_NEAR(packet.TotalAverage(), 10.0, 1e-9);
}

POE_TEST("P3b4 Arcane Surge and Onslaught expire independently and cannot be revived by slower expiry")
{
    PassiveEventHistory history;
    history.GrantArcaneSurge();
    POE_CHECK(history.Advance(2.0).Matches({PC::ArcaneSurge}));
    history.GrantOnslaught();
    const auto halfway = history.Advance(4.0, 50.0);
    POE_CHECK(!halfway.Matches({PC::ArcaneSurge}));
    POE_CHECK(halfway.Matches({PC::Onslaught}));
    POE_CHECK(!history.Advance(2.0).Matches({PC::Onslaught}));
    POE_CHECK(!history.Advance(1.0, 100.0).Matches({PC::ArcaneSurge}));
}

POE_TEST("Low target life includes 63 of 180 for the critical damage bonus")
{
    PassiveStatTotals p;
    p.choiceRules = p.poe2 = true;
    p.critBonusVsLowLifePct = 50;
    const auto bonus = TargetCriticalBonus::From(p, 100, 0);
    const auto damage = [&](double life) {
        return 200 * bonus.Factor(false, TargetLifeFlags(life, 180, ActiveRuleValues().lowLifeFraction), nullptr);
    };
    POE_CHECK_NEAR(damage(std::nextafter(63.0f, 62.0f)), 250, 1e-9);
    POE_CHECK(AtOrBelowFraction(35, 100, 0.35));
    POE_CHECK(!AtOrBelowFraction(std::nextafter(35.0f, 36.0f), 100, 0.35));
    POE_CHECK_NEAR(damage(63), 250, 1e-9);
    POE_CHECK_NEAR(damage(std::nextafter(63.0f, 64.0f)), 200, 1e-9);
    POE_CHECK(TargetLifeFlags(90, 180, 0.5)[static_cast<std::size_t>(PC::TargetLow)]);
}

POE_TEST("Player low life includes 63 of 180")
{
    StatSnapshot stats;
    stats.poe2Passives = true;
    POE_CHECK(GetPlayerLifeConditions(63, 200, 180, stats).lowLife);
    POE_CHECK(!GetPlayerLifeConditions(std::nextafter(63.0f, 64.0f), 200, 180, stats).lowLife);
}

POE_TEST("Low mana and low energy shield include 63 of 180")
{
    PassiveObservations obs;
    SetResourceConditions(obs, 63, 180, false, 63, 180);
    POE_CHECK(obs.Matches({PC::LowMana}) && obs.Matches({PC::LowEs}));
    SetResourceConditions(obs, std::nextafter(63.0f, 64.0f), 180, false, std::nextafter(63.0f, 64.0f), 180);
    POE_CHECK(!obs.Matches({PC::LowMana}) && !obs.Matches({PC::LowEs}));
}

POE_TEST("1.0 infusion passives reach the infusion rules and the recent-consumption condition")
{
    PassiveStatTotals p;
    p.poe2 = p.choiceRules = true;
    for (const auto line : { "10% increased Elemental Infusion duration",
             "5% chance when collecting an Elemental Infusion to gain an additional Elemental Infusion of the same type",
             "Skills have 5% chance to not remove Elemental Infusions but still count as consuming them",
             "+1 to maximum Fire Infusions", "+1 to maximum number of Elemental Infusions",
             "Gain a Power Charge when you consume an Elemental Infusion",
             "When collecting an Elemental Infusion, gain another different Elemental Infusion" }) {
        PassiveStatTotals node;
        node.poe2 = node.choiceRules = true;
        Add(node, line);
        p.Merge(node);
    }
    for (const auto line : { "Create Lightning Infusion Remnants instead of Fire",
             "Create Cold Infusion Remnants instead of Lightning", "Create Fire Infusion Remnants instead of Cold" })
        POE_CHECK(PassiveStatParser::ParsePoe2Effect(line, p, true));
    Layer1Input input;
    input.gemGeneration = 1;
    input.passives = p;
    StatEngine engine;
    engine.SetLayer1(input);
    POE_CHECK(engine.RebuildIfDirty(PassiveTestPack(), Config{}));
    const auto& rules = engine.GetSnapshot()->infusionRules;
    POE_CHECK(rules.Maximum(InfusionKind::Fire) == 5 && rules.Maximum(InfusionKind::Cold) == 4);
    POE_CHECK(rules.Maximum(InfusionKind::Lightning) == 4 && rules.Maximum(InfusionKind::Verisium) == 5);
    POE_CHECK(rules.durationIncPct == 10.0 && rules.duplicateChancePct == 5.0 && rules.keepChancePct == 5.0);
    POE_CHECK(rules.powerChargeOnConsume && rules.gainsDifferentKind && rules.equilibrium);
    // 원소 착취를 켜지 않으면 상태 이상이 잔류물을 남기지 않는다.
    POE_CHECK(rules.remnantChancePct == (std::array<double, 3>{}));

    // 비슷하지만 뜻이 다른 문구는 받지 않는다.
    for (const auto line : { "10% chance to not remove Elemental Infusions but still count as consuming them",
             "+1.5 to maximum Fire Infusions", "10% reduced Elemental Infusion duration", "+1 to maximum Chaos Infusions" })
        POE_CHECK(!PassiveStatParser::ParsePoe2Line(line, p));

    // "최근 소모했다면" 증가는 소모하고 4초 동안만 붙는다.
    PassiveStatTotals recent, legacy;
    recent.poe2 = recent.choiceRules = legacy.poe2 = true;
    constexpr std::string_view spell = "15% increased Spell Damage if you have consumed an Elemental Infusion Recently";
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(spell, legacy));
    Add(recent, spell);
    POE_CHECK(recent.incSpellDamagePct == 0.0 && recent.conditional && !recent.conditional->groups.empty());
}
