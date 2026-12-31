#include "test_harness.h"

#include "core/BowGemStats.h"
#include "core/Config.h"
#include "core/DataPack.h"
#include "core/EnergyShield.h"
#include "core/GemForms.h"
#include "core/GemTransaction.h"
#include "core/SpiritSkills.h"
#include "core/StatEngine.h"
#include "core/WeaponClass.h"

#include <limits>
#include <memory>

using namespace SkyrimPoE::Core;

POE_TEST("Skill hand requirements follow the weapon being used and both members of a paired attack")
{
    auto stats = std::make_unique<StatSnapshot>();
    for (const bool main : { false, true }) for (const bool off : { false, true }) {
        stats->gearSlotReqFailed[static_cast<std::size_t>(EquipSlot::MainHand)] = main;
        stats->gearSlotReqFailed[static_cast<std::size_t>(EquipSlot::OffHand)] = off;
        POE_CHECK(stats->AttackHandsReady(false, false) == !main);
        POE_CHECK(stats->AttackHandsReady(true, false) == !off);
        POE_CHECK(stats->AttackHandsReady(false, true) == (!main && !off));
        POE_CHECK(stats->AttackHandsReady(true, true) == (!main && !off));
    }
}

POE_TEST("Ancestral Call belongs to the skill instance and grants no extra pair during the Avatar")
{
    AncestralGate a;
    POE_CHECK(!a.Take(0, 3, true) && !a.Take(1, 0, false));
    POE_CHECK(a.Take(1, 3, false) && !a.Take(1, 3, false));
    a.Advance(-1);
    a.Advance(std::numeric_limits<double>::quiet_NaN());
    a.Advance(2.999);
    POE_CHECK(!a.Take(1, 3, false));
    POE_CHECK(a.Take(1, 3, true));
    POE_CHECK(!a.Take(1, 3, false));
    a.Advance(0.001);
    POE_CHECK(a.Take(1, 3, false));
    POE_CHECK(a.Take(2, 3, false));
    POE_CHECK(a.Take(2, 0, true));
    POE_CHECK(!a.Take(1, 3, false) && !a.Take(2, 3, false));
    POE_CHECK_NEAR(a.Remaining(1), 3, 1e-9);
    a.Advance(3);
    POE_CHECK(a.Take(2, 3, false) && a.Take(1, 3, false));
}

POE_TEST("Scavenged Plating grants 1 2 5 or 10 and refreshes only replaced fragments")
{
    SpiritSkills skills;
    auto& p = skills.plating;
    p = { 8, 10, 8, 4, 43, 64 };
    PlatingStacks armour;
    armour.Gain(p, MonsterRarity::Normal, false);
    POE_CHECK(armour.Count() == 1);
    armour.Gain(p, MonsterRarity::Magic, false);
    POE_CHECK(armour.Count() == 3);
    armour.Advance(2, p);
    armour.Gain(p, MonsterRarity::Rare, false);
    POE_CHECK(armour.Count() == 8);
    armour.Advance(6, p);
    POE_CHECK(armour.Count() == 5);
    armour.Gain(p, MonsterRarity::Normal, true);
    POE_CHECK(armour.Count() == 10);
    POE_CHECK_NEAR(skills.ArmourFactor(20), 1.4, 1e-9);
    POE_CHECK_NEAR(skills.AdditionalThorns(10), 535.0, 1e-9);
    armour.Advance(7, p);
    armour.Gain(p, MonsterRarity::Normal, false);
    armour.Advance(1, p);
    POE_CHECK(armour.Count() == 1);
    ++p.instance;
    armour.Advance(0, p);
    POE_CHECK(!armour.Count() && armour.Owner() == p.instance);
    armour.Gain(p, MonsterRarity::Normal, true);
    armour.Advance(0, {});
    POE_CHECK(!armour.Count() && !armour.Owner());
}

POE_TEST("Mana Remnants separates the critical gate from kill rolls and local pickup modifiers")
{
    ManaRemnantGate gate;
    SpiritSkills::Remnant p{ 1, 281, 8, 2, 25 };
    POE_CHECK(!gate.OnCritical(p, false));
    POE_CHECK(gate.OnCritical(p, true));
    POE_CHECK(!gate.OnCritical(p, true));
    POE_CHECK(!gate.OnKill(p, false, 0.0) && !gate.OnKill(p, true, 25.0));
    POE_CHECK(gate.OnKill(p, true, 24.99));
    gate.Advance(1.999);
    POE_CHECK(!gate.OnCritical(p, true));
    gate.Advance(.001);
    POE_CHECK(gate.OnCritical(p, true));
    auto replacement = p;
    replacement.instance = 2;
    POE_CHECK(gate.OnCritical(replacement, true));
    POE_CHECK(!gate.OnCritical(p, true));
    POE_CHECK(ManaRemnantGate::HasOwner(1, 1));
    POE_CHECK(!ManaRemnantGate::HasOwner(1, 2) && !ManaRemnantGate::HasOwner(0, 0));
    POE_CHECK(ManaRemnantGate::CanRestore(1, 1, false));
    POE_CHECK(!ManaRemnantGate::CanRestore(1, 2, false));
    POE_CHECK(!ManaRemnantGate::CanRestore(0, 0, false));
    POE_CHECK(!ManaRemnantGate::CanRestore(1, 1, true));
    gate.Advance(2);
    POE_CHECK(gate.OnCritical(p, true));
    POE_CHECK(!gate.OnCritical({}, true));
    POE_CHECK(RemnantCount(0, 35, 34.999) == 2 && RemnantCount(0, 35, 35) == 1);
    POE_CHECK(RemnantCount(15, 35, 47) == 2 && RemnantCount(15, 0, 47) == 1);
    POE_CHECK(RemnantCount(90, 35, 99.999) == 2);
    POE_CHECK_NEAR(RemnantReach(100, 20, 60), 180.0, 1e-9);
    POE_CHECK_NEAR(RemnantReach(100, 20, 0), 120.0, 1e-9);
}

POE_TEST("Berserk uses only whole stacks and the protected part of a frame")
{
    const RageParameters values{ 30, 4.0, 5.0, 0.0 };
    RagePool rage;
    rage.GainFromHit(5.0, false, values);
    rage.GainFromHit(5.0, false, values);
    POE_CHECK(rage.Current() == 5);
    POE_CHECK_NEAR(rage.ProtectedStackSeconds(5.0, values), 20.0, 1e-9);
    POE_CHECK(rage.Advance(4.2, values) == 4);
    POE_CHECK_NEAR(rage.ProtectedStackSeconds(1.0, values), 0.0, 1e-9);
    rage.DelayLoss(values);
    auto regen = values;
    regen.regenerationPerSecond = 2.0;
    POE_CHECK_NEAR(rage.ProtectedStackSeconds(1, regen), 4.5, 1e-9);
    POE_CHECK(rage.Advance(1, regen) == 6);
    rage.GainFromEvent(24, regen);
    POE_CHECK_NEAR(rage.ProtectedStackSeconds(1, regen), 30.0, 1e-9);
    regen.lossPerSecond = 0;
    POE_CHECK_NEAR(rage.ProtectedStackSeconds(5, regen), 150.0, 1e-9);
}

POE_TEST("Convalescence forces recharge immediately and never carries protection after full shield or reset")
{
    EnergyShieldPool pool;
    pool.Configure();
    pool.ResetFull(500);
    POE_CHECK(!pool.BeginConvalescence(3.0));
    (void)pool.AbsorbDamage(200, 1, false);
    POE_CHECK(!pool.BeginConvalescence(0) && pool.BeginConvalescence(1.0));
    POE_CHECK(!pool.BeginConvalescence(1.0));
    POE_CHECK(!pool.Tick(2.0, true) && pool.Convalescing());
    POE_CHECK(pool.Tick(0.25, false));
    const auto charged = pool.Snapshot();
    POE_CHECK(charged.current > 300);
    (void)pool.AbsorbDamage(80, 1, false);
    POE_CHECK(!pool.Tick(0.25, false));
    POE_CHECK(pool.Snapshot().current > charged.current - 80);
    (void)pool.Tick(0.5, false);
    POE_CHECK(!pool.Convalescing());
    (void)pool.AbsorbDamage(40, 1, false);
    POE_CHECK(!pool.Tick(0.1, false) && pool.Snapshot().timeSinceLastHit < 0.11);
    POE_CHECK(pool.BeginConvalescence(4));
    pool.Recover(500);
    POE_CHECK(!pool.Convalescing());
    (void)pool.AbsorbDamage(30, 1, false);
    POE_CHECK(pool.BeginConvalescence(1));
    pool.Clear();
    POE_CHECK(!pool.Convalescing());
    pool.Configure(1, 1, false);
    pool.ResetFull(500);
    (void)pool.AbsorbDamage(200, 1, false);
    POE_CHECK(!pool.BeginConvalescence(5));
}

void CheckDevSpiritSkills(const SkyrimPoE::Core::DataPack& pack)
{
    Config config;
    config.enforceGemRequirements = false;
    auto input = std::make_unique<Layer1Input>();
    auto engine = std::make_unique<StatEngine>();
    input->gemGeneration = 1;
    input->exileLevel = 95;
    input->passives.poe2 = input->passives.choiceRules = true;
    input->passives.flatSpirit = 900;
    input->armour = 100;
    unsigned next = 1;
    const auto equip = [&](unsigned index, const char* id, std::initializer_list<const char*> links = {}) {
        auto& slot = input->slots[index];
        slot = { .occupied = true, .gem = { .instanceId = next++, .gemId = id, .level = 20, .socketCount = 5 } };
        for (auto link : links) {
            const bool support = std::string_view(link).starts_with("sup.");
            slot.gem.socketedGems.push_back({ .instanceId = next++, .gemId = link,
                .level = static_cast<std::uint8_t>(support ? 1 : 20), .socketCount = static_cast<std::uint8_t>(support ? 0 : 2) });
        }
    };
    const auto rebuild = [&](std::uint16_t mask, std::uint16_t rage = 5) {
        input->activeAuraMask = mask;
        engine->SetLayer1(*input);
        engine->SetRage(rage);
        POE_CHECK(engine->RebuildIfDirty(pack, config));
        return engine->GetSnapshot();
    };
    equip(0, "gem.Berserk");
    equip(1, "gem.EternalRage");
    equip(2, "gem.OverwhelmingPresence");
    equip(3, "gem.ManaRemnants", { "sup.AbundantRemnants2", "sup.HarmonicRemnants2" });
    equip(4, "gem.ScavengedPlating");
    equip(5, "gem.Convalescence");
    equip(6, "gem.SkeletalStormMage");
    equip(7, "gem.ArmourBreaker", { "sup.Rage3", "sup.Efficiency2" });
    equip(8, "gem.FrostWall");
    const auto a = rebuild(0x7F);
    POE_CHECK(a->reservedSpirit == 289 && a->effectiveActiveAuraMask == 0x7F);
    POE_CHECK(a->spirit.rageEffectPct == 59 && a->spirit.lifeLossPerMinutePerRagePct == 6);
    POE_CHECK_NEAR(a->RageDamageFactor(), 1.0795, 1e-9);
    POE_CHECK(a->spirit.ragePerSecond == 5);
    POE_CHECK_NEAR(a->spirit.stunFactor, 0.75, 1e-9);
    POE_CHECK_NEAR(a->spirit.ailmentFactor, 0.76, 1e-9);
    const auto& r = a->spirit.remnant;
    POE_CHECK(r.instance == input->slots[3].gem.instanceId && r.mana == 281);
    POE_CHECK(r.killChancePct == 25 && r.critInterval == 2 && r.seconds == 8);
    POE_CHECK(r.extraChancePct == 35 && r.rangeIncPct == 60);
    POE_CHECK(a->spirit.plating.seconds == 8 && a->spirit.plating.maximum == 10);
    POE_CHECK_NEAR(a->spirit.ArmourFactor(20), 1.4, 1e-9);
    POE_CHECK_NEAR(a->spirit.AdditionalThorns(10), 535, 1e-9);
    POE_CHECK_NEAR(a->spirit.recovery.seconds, 3.95, 1e-9);
    POE_CHECK(a->slotStats[5].poeManaCost == 20 && a->slotStats[5].cooldownSec == 30);
    POE_CHECK(a->slotStats[6].poeManaCost == 155 && a->slotStats[6].cooldownSec == 5);
    POE_CHECK_NEAR(a->slotStats[7].poeManaCost, 23.0, 1e-6);
    POE_CHECK(a->slotStats[7].supportDamage.rageMeleeHit == 5);
    POE_CHECK(a->slotStats[7].supportDamage.attackSpeedIncPct == 10);
    POE_CHECK(a->slotStats[8].cooldownSec == 3);
    for (auto& slot : input->slots) slot.gem.quality = 20;
    const auto q = rebuild(0x7F, 1000);
    POE_CHECK(q->spirit.rageEffectPct == 69 && q->spirit.ragePerSecond == 5.5);
    POE_CHECK_NEAR(q->spirit.stunFactor, 0.7125, 1e-9);
    POE_CHECK_NEAR(q->spirit.ailmentFactor, 0.724, 1e-9);
    POE_CHECK(q->spirit.remnant.mana == 321 && q->spirit.plating.seconds == 10);
    POE_CHECK_NEAR(q->spirit.recovery.seconds, 4.45, 1e-9);
    POE_CHECK(q->slotStats[7].supportDamage.attackSpeedIncPct == 0);
    POE_CHECK_NEAR(q->slotStats[8].cooldownSec, 2.5, 1e-9);
    const auto off = rebuild(0);
    POE_CHECK(off->reservedSpirit == 0 && off->effectiveActiveAuraMask == 0);
    POE_CHECK(!off->spirit.remnant.instance && !off->spirit.plating.instance && !off->spirit.recovery.instance);
    POE_CHECK(off->spirit.rageEffectPct == 0 && off->spirit.ragePerSecond == 0);
    POE_CHECK(off->spirit.ailmentFactor == 1 && off->spirit.stunFactor == 1);
    for (const auto* curse : { "gem.Despair", "gem.ElementalWeakness" }) {
        equip(0, "gem.Blasphemy", { curse });
        for (const auto* inactive : { "sup.Efficiency2", "sup.RapidCasting1", "sup.RapidCasting2", "sup.ProlongedDuration2" }) {
            POE_CHECK(pack.CanSupportApply(inactive, curse, nullptr, 1));
            POE_CHECK(!GemTransaction::EvaluateSupportForSlot(input->slots[0], inactive, pack, 1, true).ok);
        }
        POE_CHECK(GemTransaction::EvaluateSupportForSlot(input->slots[0], "sup.MagnifiedArea2", pack, 1, true).ok);
    }
    POE_CHECK(!pack.CanSupportApply("sup.ProlongedDuration2", "gem.RavenousSwarm", nullptr, 1));
    POE_CHECK(pack.CanSupportApply("sup.CooldownRecovery2", "gem.RavenousSwarm", nullptr, 1));
    equip(0, "gem.Blasphemy", { "gem.Despair" });
    equip(1, "gem.ProjectedMirage", { "gem.GasArrow" });
    equip(2, "gem.Pounce");
    auto& leap = input->slots[2];
    constexpr auto duration = "sup.ProlongedDuration2";
    POE_CHECK(GemTransaction::EvaluateSupportForSlot(leap, duration, pack, 1, true).ok);
    equip(2, "gem.Pounce", { duration });
    const auto predator = rebuild(0);
    POE_CHECK_NEAR(predator->slotStats[2].supportDamage.durationMult, 1.35, 1e-9);
    POE_CHECK(predator->slotStats[2].poeManaCost == 122 && predator->triggeredSpellStats.empty());
    equip(2, "gem.Pounce", { "gem.SnipersMark" });
    POE_CHECK(GemTransaction::EvaluateSupportForSlot(leap, duration, pack, 1, true).ok);
    equip(2, "gem.Pounce", { "gem.SnipersMark", duration });
    const auto applicable = GemTransaction::EvaluateMetaSocketSupport(leap.gem, 1, pack, 1);
    POE_CHECK(applicable.hasTarget && !applicable.appliesToMeta && applicable.appliedSpellSocketIndices.size() == 1);
    POE_CHECK(applicable.appliedSpellSocketIndices.front() == 0);
    POE_CHECK(!GemTransaction::EvaluateSupportForSlot(leap, duration, pack, 1, true).ok);
    equip(7, "gem.ArmourBreaker", { "sup.AncestralCall2" });
    const auto held = rebuild(3);
    POE_CHECK(!pack.CanTriggerLinkAttack("gem.Blasphemy", "gem.ArmourBreaker", 1));
    POE_CHECK(!pack.CanTriggerLinkAttack("gem.ProjectedMirage", "gem.GasArrow", 1));
    POE_CHECK(held->slotStats[0].spiritCost == 60 && held->slotStats[1].spiritCost == 60);
    POE_CHECK(held->slotStats[7].supportDamage.ancestralStrikeIntervalSec == 3);
    const auto& mark = held->triggeredSpellStats.at(leap.gem.socketedGems.front().instanceId);
    POE_CHECK_NEAR(mark.supportDamage.durationMult, 1.35, 1e-9);
    POE_CHECK_NEAR(held->slotStats[2].supportDamage.durationMult, 1.0, 1e-9);
    POE_CHECK(mark.poeManaCost == 94 && held->slotStats[2].poeManaCost == 102);
    auto orphan = leap.gem;
    orphan.socketedGems.erase(orphan.socketedGems.begin());
    const auto innate = GemTransaction::EvaluateMetaSocketSupport(orphan, 0, pack, 1);
    POE_CHECK(innate.hasTarget && innate.appliesToMeta && innate.appliedSpellSocketIndices.empty());
    for (unsigned i = 0; i < 3; ++i) {
        const auto& child = input->slots[i].gem.socketedGems.at(0);
        const auto& skills = held->triggeredSpellStats;
        POE_CHECK(skills.contains(child.instanceId));
        POE_CHECK(skills.at(child.instanceId).gemId == child.gemId);
        POE_CHECK(skills.at(child.instanceId).isTriggered && skills.at(child.instanceId).level == 20);
    }
    for (const bool bolts : { false, true }) {
        auto& child = input->slots[1].gem.socketedGems[0];
        child.gemId = bolts ? "gem.OilGrenade" : "gem.GasArrow";
        const auto matching = bolts ? SkyrimWeaponKind::Crossbow : SkyrimWeaponKind::Bow;
        const auto wrong = bolts ? SkyrimWeaponKind::Bow : SkyrimWeaponKind::Crossbow;
        input->mainHandPoeTypes = PoeWeaponTypes(wrong);
        const auto blocked = rebuild(2);
        POE_CHECK(blocked->reservedSpirit == 0 && blocked->requestedSpirit == 60);
        POE_CHECK(!blocked->slotStats[1].auraActive && (blocked->weaponBlockedAuraMask & 2));
        POE_CHECK(!blocked->triggeredSpellStats.contains(child.instanceId));
        POE_CHECK(!MirageAttackSlot(input->slots[1].gem, 1, pack, *blocked, false));
        const auto preview = engine->PreviewSpiritToggle(1, 2, pack, config);
        POE_CHECK(preview.weaponBlocked && !preview.missingLinkedSkill);
        input->mainHandPoeTypes = PoeWeaponTypes(matching);
        const auto restored = rebuild(2);
        POE_CHECK(restored->reservedSpirit == 60 && restored->requestedSpirit == 60);
        POE_CHECK(restored->slotStats[1].auraActive && !(restored->weaponBlockedAuraMask & 2));
        POE_CHECK(restored->triggeredSpellStats.at(child.instanceId).gemId == child.gemId);
        const auto& source = input->slots[1].gem;
        const auto attack = MirageAttackSlot(source, 1, pack, *restored, false);
        POE_CHECK(attack && attack->gem.gemId == child.gemId && attack->gem.instanceId == child.instanceId);
        POE_CHECK(!MirageAttackSlot(source, 0, pack, *restored, false));
        auto stale = source;
        ++stale.socketedGems.front().instanceId;
        POE_CHECK(!MirageAttackSlot(stale, 1, pack, *restored, false));
        stale = source;
        ++stale.instanceId;
        POE_CHECK(!MirageAttackSlot(stale, 1, pack, *restored, false));
    }
    input->mainHandPoeTypes.reset();
    POE_CHECK(!pack.CanSupportApply("sup.Poison1", "gem.PoisonBurstArrow", nullptr, 1));
    POE_CHECK(pack.CanSupportApply("sup.Poison1", "gem.IceShot", nullptr, 1));
    for (const auto* speed : { "sup.RapidCasting1", "sup.RapidCasting2" }) {
        POE_CHECK(!pack.CanSupportApply(speed, "gem.Barrage", nullptr, 1));
        POE_CHECK(!pack.CanSupportApply(speed, "gem.IceTippedArrows", nullptr, 1));
        POE_CHECK(pack.CanSupportApply(speed, "gem.Spark", nullptr, 1));
    }
    for (const auto* ground : { "gem.OilGrenade", "gem.GasArrow" }) {
        equip(1, "gem.ProjectedMirage", { ground });
        for (const auto* redirect : { "sup.Pierce1", "sup.Pierce2", "sup.Fork", "sup.Chain1" }) {
            POE_CHECK(!pack.CanSupportApply(redirect, ground, nullptr, 1));
            POE_CHECK(!GemTransaction::EvaluateSupportForSlot(input->slots[1], redirect, pack, 1, true).ok);
        }
        POE_CHECK(GemTransaction::EvaluateSupportForSlot(input->slots[1], "sup.MagnifiedArea1", pack, 1, true).ok);
    }
    equip(1, "gem.ProjectedMirage", { "gem.Snipe" });
    for (const auto* area : { "sup.MagnifiedArea1", "sup.MagnifiedArea2", "sup.ConcentratedArea" }) {
        POE_CHECK(pack.CanSupportApply(area, "gem.Snipe", nullptr, 1));
        POE_CHECK(!GemTransaction::EvaluateSupportForSlot(input->slots[1], area, pack, 1, true).ok);
    }
    equip(1, "gem.ProjectedMirage", { "gem.IceShot", duration, "sup.CooldownRecovery2" });
    const auto& mirage = input->slots[1].gem;
    for (unsigned i = 1; i < 3; ++i) {
        const auto applied = GemTransaction::EvaluateMetaSocketSupport(mirage, i, pack, 1);
        POE_CHECK(applied.appliesToMeta && applied.appliedSpellSocketIndices.empty());
    }
    const auto illusion = rebuild(2);
    const auto& ice = illusion->triggeredSpellStats.at(mirage.socketedGems[0].instanceId);
    const auto cloned = MirageAttackSlot(mirage, 1, pack, *illusion, false);
    POE_CHECK(cloned && cloned->gem.socketedGems.size() == 2);
    POE_CHECK(cloned->gem.socketedGems[0].gemId == duration && cloned->gem.socketedGems[1].gemId == "sup.CooldownRecovery2");
    POE_CHECK_NEAR(illusion->slotStats[1].supportDamage.durationMult, 1.35, 1e-9);
    POE_CHECK(illusion->slotStats[1].supportDamage.cooldownRecoveryIncPct == 40);
    POE_CHECK(ice.supportDamage.durationMult == 1 && !ice.supportDamage.cooldownRecoveryIncPct);
    equip(1, "gem.ProjectedMirage", { "gem.GasArrow" });
    equip(6, "gem.BladeOfNight", { "sup.HarmonicRemnants2", "sup.AbundantRemnants2" });
    const auto blade = rebuild(0);
    POE_CHECK(blade->slotStats[6].supportDamage.remnantPickupRangeIncPct == 60);
    POE_CHECK(blade->slotStats[6].supportDamage.additionalRemnantChancePct == 35);
    input->slots[0].gem.quality = 20;
    const auto onlyCurse = rebuild(1);
    POE_CHECK(onlyCurse->slotStats[0].spiritCost == 55);
    POE_CHECK(!onlyCurse->triggeredSpellStats.contains(input->slots[1].gem.socketedGems[0].instanceId));
    input->slots[0].gem.socketedGems.clear();
    const auto empty = rebuild(1);
    POE_CHECK(empty->slotStats[0].spiritCost == 0 && empty->reservedSpirit == 0);
    POE_CHECK(!empty->slotStats[0].auraActive && !(empty->effectiveActiveAuraMask & 1));
    POE_CHECK(engine->PreviewSpiritToggle(0, 1, pack, config).missingLinkedSkill);
    // A tampered or outdated save must not let an incompatible linked skill run.
    input->slots[2].gem.socketedGems[0].gemId = "gem.Despair";
    const auto invalid = rebuild(0);
    POE_CHECK(invalid->triggeredSpellStats.empty());
    equip(8, "gem.ManaTempest", { "sup.Efficiency2" });
    const auto tempest = rebuild(0);
    POE_CHECK(tempest->slotStats[8].manaPercentPerMinute == 36 && !tempest->slotStats[8].lifePercentPerMinute);
    input->bloodMagic = true;
    const auto life = rebuild(0);
    POE_CHECK(!life->slotStats[8].manaPercentPerMinute && life->slotStats[8].lifePercentPerMinute == 36);
    POE_CHECK(!life->slotStats[7].poeManaCost && life->slotStats[7].poeLifeCost == 45);

    // Reserving the skill still enables collection passives. Blood Magic never converts a mana pickup into life.
    const auto sample = input->slots[3].gem.instanceId;
    const auto dry = rebuild(8);
    POE_CHECK(dry->bloodMagic && dry->poeMaxMana == 0 && dry->slotStats[3].auraActive);
    POE_CHECK(ManaRemnantGate::HasOwner(sample, dry->spirit.remnant.instance));
    POE_CHECK(!ManaRemnantGate::CanRestore(sample, dry->spirit.remnant.instance, dry->bloodMagic));
    input->bloodMagic = false;
    const auto wet = rebuild(8);
    POE_CHECK(!wet->bloodMagic && wet->poeMaxMana > 0 && wet->reservedSpirit == dry->reservedSpirit);
    POE_CHECK(ManaRemnantGate::CanRestore(sample, wet->spirit.remnant.instance, wet->bloodMagic));
    POE_CHECK(!ManaRemnantGate::HasOwner(sample, rebuild(0)->spirit.remnant.instance));

    // A conditional Strike still benefits from the avatar. It cannot receive
    // two additional spirit strikes. A melee channel is neither a Strike nor a Slam.
    input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->exileLevel = 95;
    auto& p = input->passives;
    p.poe2 = p.choiceRules = true;
    input->mainWeaponTag = "OneHandSword";
    input->baseWeaponPhysicalMin = 20;
    input->baseWeaponPhysicalMax = 40;
    p.incAttackDamagePct = 60;
    p.attackAreaIncPct = 40;
    p.weaponNodes.ancestralDamagePct = 8;
    p.weaponNodes.ancestralAreaPct = p.weaponNodes.slamAreaPct = 8;
    p.aftershockAreaIncPct = 20;
    equip(0, "gem.Eviscerate");
    equip(1, "gem.LeapSlam");
    equip(2, "gem.ResonatingShield");
    equip(3, "gem.Tornado");
    const auto variants = rebuild(0, 0);
    const auto& conditional = variants->slotStats[0];
    const auto& boostedLeap = variants->slotStats[1];
    const auto plain = conditional.AttackDamage(false, false);
    const auto boosted = conditional.AttackDamage(true, false);
    const auto fire = conditional.AttackDamage(false, true);
    const auto physId = static_cast<std::size_t>(DamageType::Physical);
    const auto fireId = static_cast<std::size_t>(DamageType::Fire);
    POE_CHECK(plain.damage.byType[physId].Average() > 0 && !plain.damage.byType[fireId].max);
    POE_CHECK_NEAR(boosted.damage.TotalAverage(), plain.damage.TotalAverage() * 1.68 / 1.60, 1e-9);
    POE_CHECK(!fire.damage.byType[physId].max && !fire.conditions.basis.byType[physId].max);
    POE_CHECK_NEAR(fire.damage.byType[fireId].Average(), boosted.damage.byType[physId].Average(), 1e-9);
    POE_CHECK_NEAR(conditional.areaOfEffectMod, 1.40, 1e-9);
    POE_CHECK_NEAR(conditional.ancestralAreaOfEffectMod, 1.48, 1e-9);
    POE_CHECK_NEAR(boostedLeap.areaOfEffectMod, 1.48, 1e-9);
    POE_CHECK_NEAR(boostedLeap.ancestralAreaOfEffectMod, 1.81, 1e-9);
    POE_CHECK_NEAR(boostedLeap.AftershockAreaMod(true), 2.01, 1e-9);
    POE_CHECK_NEAR(boostedLeap.AftershockAreaMod(false), 1.68, 1e-9);
    for (auto i : { 2, 3 }) {
        const auto& untouched = variants->slotStats[i];
        POE_CHECK(!untouched.avatarHit && !untouched.ancestralHit);
        POE_CHECK(untouched.areaOfEffectMod == untouched.ancestralAreaOfEffectMod);
    }
    p.weaponNodes = {};
    const auto without = rebuild(0, 0);
    POE_CHECK(!without->slotStats[0].ancestralHit && without->slotStats[0].avatarHit);
    POE_CHECK_NEAR(without->slotStats[0].AttackDamage(true, false).damage.TotalAverage(),
        plain.damage.TotalAverage(), 1e-9);
    POE_CHECK_NEAR(conditional.AttackDamage(true, false).damage.TotalAverage(), boosted.damage.TotalAverage(), 1e-9);
}
