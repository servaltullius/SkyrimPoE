#include "test_harness.h"

#include "core/AilmentSystem.h"
#include "core/Config.h"
#include "core/CrushSkills.h"
#include "core/DamageConversion.h"
#include "core/DataPack.h"
#include "core/PowerSkills.h"
#include "core/RulesPack.h"
#include "core/SaveRecordFormat.h"
#include "core/StatEngine.h"
#include "core/WeaponPassives.h"

#include <array>
#include <limits>
#include <memory>

using namespace SkyrimPoE::Core;
namespace Crush = SkyrimPoE::Core::CrushSkills;

POE_TEST("Crush equipment distinguishes a warhammer from the axe sharing its engine type")
{
    using W = SkyrimWeaponKind;
    using K = Crush::Kind;
    const WeaponClassification mace{ W::OneHandMace }, axe{ W::TwoHandAxe }, hammer{ W::TwoHandAxe, true };
    const WeaponClassification sword{ W::OneHandSword }, bow{ W::Bow };
    for (const auto kind : { K::Sunder, K::Earthshatter, K::LeapSlam, K::ArmourBreaker, K::ForgeHammer }) {
        POE_CHECK(Crush::Compatible(kind, mace, {}, true, 0));
        POE_CHECK(Crush::Compatible(kind, hammer, {}, false, 0));
        POE_CHECK(Crush::Compatible(kind, mace, mace, false, 0));
        POE_CHECK(!Crush::Compatible(kind, axe, {}, false, 0));
        POE_CHECK(!Crush::Compatible(kind, mace, sword, false, 0));
        POE_CHECK(!Crush::Compatible(kind, sword, mace, false, 0));
        POE_CHECK(!Crush::Compatible(kind, bow, {}, false, 0));
    }
    POE_CHECK(!Crush::Compatible(K::ResonatingShield, mace, {}, true, 0));
    POE_CHECK(!Crush::Compatible(K::ResonatingShield, mace, {}, false, 100));
    POE_CHECK(!Crush::Compatible(K::ResonatingShield, {}, {}, true, 100));
    POE_CHECK(Crush::Compatible(K::ResonatingShield, sword, {}, true, 100));
    POE_CHECK(Crush::Compatible(K::MagmaBarrier, {}, {}, true, 0));
    POE_CHECK(!Crush::Compatible(K::MagmaBarrier, hammer, {}, true, 100));
    POE_CHECK(!Crush::Compatible(K::MagmaBarrier, sword, {}, false, 200));
    POE_CHECK(!Crush::Compatible(K::MagmaBarrier, sword, mace, true, 200));
    POE_CHECK(!Crush::Compatible(K::Sunder, hammer, {}, true, 100));
    POE_CHECK(!Crush::Compatible(K::Sunder, mace, { W::Staff }, false, 0));
}

POE_TEST("Ancestral Boost resolves one strike or slam per use even when support, tree and cry overlap")
{
    using K = Crush::Kind;
    using A = Crush::Ancestral;
    for (const bool granted : { false, true }) {
        for (const bool avatar : { false, true }) {
            const bool boosted = granted || avatar;
            for (const auto kind : { K::Sunder, K::Earthshatter, K::LeapSlam, K::ForgeHammer }) {
                const auto slam = A::ForUse(kind, granted, avatar);
                POE_CHECK(slam.boosted == boosted && slam.avatarFire == avatar && !slam.echoes);
                POE_CHECK_NEAR(slam.damage, boosted ? 1.3 : 1.0, 1e-8);
            }
            const auto strike = A::ForUse(K::ArmourBreaker, granted, avatar);
            POE_CHECK(strike.boosted == boosted && strike.avatarFire == avatar);
            POE_CHECK(strike.damage == 1 && strike.echoes == (boosted ? 2u : 0u));
            POE_CHECK_NEAR(strike.damage * (1 + strike.echoes * A::kEchoDamage), boosted ? 2 : 1, 1e-8);
            for (const auto kind : { K::ResonatingShield, K::MagmaBarrier, K::ForgeHammer }) {
                const auto other = A::ForUse(kind, granted, avatar, kind == K::ForgeHammer);
                POE_CHECK(!other.boosted && !other.avatarFire && !other.echoes && other.damage == 1);
            }
        }
    }
    WeaponPassives nodes;
    nodes.ancestralEverySecond = nodes.directionalAftershocks = 1;
    SlamSequence counter;
    // Fissures count towards the second slam but cannot spend the third non-fissure slam.
    for (const auto kind : { K::LeapSlam, K::Sunder, K::LeapSlam, K::Earthshatter, K::ForgeHammer }) {
        const auto boost = counter.Use(nodes, 5, true, Crush::CreatesFissure(kind));
        POE_CHECK(boost.ancestral == (kind == K::Sunder || kind == K::Earthshatter));
        POE_CHECK(!boost.aftershocks);
    }
    const auto third = counter.Use(nodes, 5, true, Crush::CreatesFissure(K::LeapSlam));
    POE_CHECK(third.ancestral && third.aftershocks);
}

POE_TEST("Forge Hammer converts only the remaining physical damage and adds its boosted increase once")
{
    constexpr auto phys = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
    WeaponPassives nodes;
    nodes.ancestralDamagePct = 8;
    for (const auto fraction : { 0.3, 0.7 }) {
        for (const bool avatar : { false, true }) {
            DamagePacket raw;
            raw.byType[phys] = { 100, 200 };
            raw.byType[fire] = { 10, 20 };
            Crush::ConvertFire(raw, fraction);
            SupportDamage support;
            support.linkedDamageIncPct = 17;
            const auto boost = Crush::Ancestral::ForUse(Crush::Kind::ForgeHammer, true, avatar);
            boost.ApplySpecial(raw, support, nodes);
            POE_CHECK_NEAR(raw.byType[phys].min, avatar ? 0 : 100 * (1 - fraction), 1e-8);
            POE_CHECK_NEAR(raw.byType[fire].max, avatar ? 220 : 20 + 200 * fraction, 1e-8);
            POE_CHECK_NEAR(raw.TotalAverage(), 165, 1e-8);
            POE_CHECK(support.linkedDamageIncPct == 25);
        }
    }
}

POE_TEST("Sunder areas reset the emission cap but do not repeat victims or hit the emitter")
{
    Crush::Wave wave;
    POE_CHECK(!wave.Touch(0));
    POE_CHECK(wave.Touch(10));
    POE_CHECK(!wave.Shock(10, 10));
    POE_CHECK(wave.Shock(10, 11));
    POE_CHECK(!wave.Shock(12, 11));
    for (int i = 0; i < 7; ++i) POE_CHECK(wave.Emit(7));
    POE_CHECK(!wave.Emit(7));
    wave.Step();
    POE_CHECK(wave.Emit(7));
    POE_CHECK(!wave.Touch(10));
    POE_CHECK(wave.Touch(11));
    POE_CHECK(wave.Shock(12, 10));
}

POE_TEST("Full armour break is consumed once, never on a partial break or a different generation")
{
    EnemyArmourBreaks breaks;
    PassiveStatTotals p;
    p.choiceRules = true;
    p.armourBreakHitPct = 20;
    SkillAilmentModifiers mods;
    mods.weaponArmourBreak = 30;
    POE_CHECK_NEAR(mods.HitArmourBreak(p, true, 100), 50, 1e-9);
    mods.cannotBreakArmour = true;
    POE_CHECK(mods.HitArmourBreak(p, true, 100) == 0);
    breaks.Clear(5);
    POE_CHECK(!breaks.Accumulate(77, 5, 100, 60, p));
    POE_CHECK(!breaks.ConsumeFullyBroken(77, 5));
    POE_CHECK(breaks.Accumulate(77, 5, 100, 40, p));
    POE_CHECK(breaks.TrySunder(77, 5, 100, 0));
    POE_CHECK(!breaks.ConsumeFullyBroken(77, 4));
    POE_CHECK(!breaks.ConsumeFullyBroken(77, 6));
    POE_CHECK(!breaks.ConsumeFullyBroken(78, 5));
    POE_CHECK(breaks.IsFullyBroken(77, 5));
    POE_CHECK(breaks.ConsumeFullyBroken(77, 5));
    POE_CHECK(!breaks.IsFullyBroken(77, 5));
    POE_CHECK(!breaks.ConsumeFullyBroken(77, 5));
    breaks.ApplyFullyBroken(77, 5);
    breaks.Advance(1000, 5);
    POE_CHECK(!breaks.ConsumeFullyBroken(77, 5));
}

POE_TEST("Sunder duration scales only the current refresh, not subsequent weapon procs")
{
    EnemyArmourBreaks breaks;
    const auto base = ActiveRuleValues().armour.brokenEnemyDurationSeconds;
    PassiveStatTotals passives;
    passives.armourBreakDurationIncPct = 50;
    breaks.Clear(5);
    for (const auto id : { 1u, 2u, 3u }) POE_CHECK(breaks.Accumulate(id, 5, 100, 100, passives));
    POE_CHECK(!breaks.TrySunder(1, 5, 100, 0, std::numeric_limits<double>::infinity()));
    POE_CHECK(!breaks.TrySunder(1, 5, 100, 0, 0));
    POE_CHECK(breaks.TrySunder(1, 5, 100, 0, 1.35));
    POE_CHECK(breaks.TrySunder(2, 5, 100, 0, 1.35));
    POE_CHECK(breaks.TrySunder(2, 5, 100, 0));  // local weapon property
    POE_CHECK(breaks.TrySunder(3, 5, 100, 0, 1.35));
    POE_CHECK(breaks.TrySunder(3, 5, 100, 0, 1.35));  // no exponential growth
    breaks.Advance(1.6 * base, 5);
    POE_CHECK(breaks.IsFullyBroken(1, 5) && !breaks.IsFullyBroken(2, 5) && breaks.IsFullyBroken(3, 5));
    breaks.Advance(0.5 * base, 5);
    POE_CHECK(!breaks.IsFullyBroken(1, 5) && !breaks.IsFullyBroken(3, 5));
}

POE_TEST("Magma stores one imbuement and never transfers it to a different gem or shield")
{
    Crush::Imbuement lava;
    lava.Advance(9, 100, 2, 4);
    lava.Advance(9, 100, 0.5, 2);
    POE_CHECK_NEAR(lava.fraction, 0.75, 1e-9);
    POE_CHECK(!lava.Consume(9, 100, true));
    lava.Advance(9, 100, 20, 2);
    POE_CHECK(!lava.Consume(9, 100, false));
    POE_CHECK(!lava.Consume(8, 100, true));
    POE_CHECK(!lava.Consume(9, 101, true));
    POE_CHECK(lava.Consume(9, 100, true));
    POE_CHECK(!lava.Consume(9, 100, true));
    lava.Advance(9, 100, 4, 4);
    lava.Advance(9, 101, 0.1, 4);
    POE_CHECK(!lava.Consume(9, 101, true));
    lava.Advance(9, 101, 4, 4);
    lava.Advance(10, 101, 0.1, 4);
    POE_CHECK(!lava.Consume(10, 101, true));
    lava.Advance(0, 0, 1, 4);
    POE_CHECK(lava.gem == 0 && lava.fraction == 0);
}

POE_TEST("Hammer recall, shatter and expiry are mutually exclusive")
{
    using End = Crush::HammerEnd;
    Crush::Hammer h{ 11, 12 };
    POE_CHECK(h.Recallable(11, 11.999));
    POE_CHECK(!h.Recallable(10, 11.999));
    POE_CHECK(!h.Recallable(11, 12));
    POE_CHECK(h.Finish(2, false, false) == End::None);
    POE_CHECK(h.Finish(2, true, false) == End::Recall);
    POE_CHECK(h.Finish(2, false, true) == End::None);
    h = { 11, 12 };
    POE_CHECK(h.Finish(2, false, true) == End::Shatter);
    POE_CHECK(h.Finish(2, true, false) == End::None);
    h = { 11, 12 };
    POE_CHECK(h.Finish(12, true, true) == End::Expire);
    for (double conversion : { 0.3, 0.7 }) {
        DamagePacket hit;
        hit.byType[static_cast<std::size_t>(DamageType::Physical)] = { 80, 120 };
        hit.byType[static_cast<std::size_t>(DamageType::Fire)] = { 5, 15 };
        Crush::ConvertFire(hit, conversion);
        POE_CHECK_NEAR(hit.TotalAverage(), 110, 1e-9);
        POE_CHECK_NEAR(hit.byType[static_cast<std::size_t>(DamageType::Fire)].Average(), 10 + 100 * conversion, 1e-9);
    }
}

POE_TEST("Fissure propagation follows connected paths and observes each individual cooldown and height")
{
    std::array<Crush::Trace, 5> traces{};
    for (std::size_t i = 0; i < traces.size(); ++i) {
        traces[i] = { { { static_cast<double>(i) * 20, 0, 0 } }, 10, 8, 0 };
    }
    traces[3].path[0].z = 100;
    POE_CHECK(Crush::Propagate(traces, {}, 5, 0).size() == 3);
    POE_CHECK(Crush::Propagate(traces, {}, 5, 0.49).empty());
    POE_CHECK(Crush::Propagate(traces, {}, 5, 0.5).size() == 3);
    traces[1].until = 1;
    POE_CHECK(Crush::Propagate(traces, {}, 5, 1).size() == 1);
    POE_CHECK(Crush::Propagate(traces, {}, 5, 8).empty());
    POE_CHECK(Crush::LeapSample(0, 28, 48));
    POE_CHECK(!Crush::LeapSample(0, 30, 49));
    POE_CHECK(!Crush::LeapSample(0, 0, -21));
    POE_CHECK(!Crush::LeapSample(0, 0, std::numeric_limits<double>::quiet_NaN()));
}

void CheckDevCrushSkills(const SkyrimPoE::Core::DataPack& pack)
{
    using K = Crush::Kind;
    const std::array ids{ "gem.Sunder", "gem.Earthshatter", "gem.LeapSlam", "gem.ArmourBreaker",
        "gem.ResonatingShield", "gem.ForgeHammer", "gem.MagmaBarrier" };
    const auto read = [&](const char* name, std::uint8_t level, std::uint8_t quality = 0) {
        const auto* gem = pack.FindGem(name, 1, quality);
        POE_CHECK(gem);
        const auto data = Crush::Skill::Read(*gem, level);
        POE_CHECK(data && data->kind == Crush::Identify(name));
        return *data;
    };
    for (const auto* id : ids) {
        for (std::uint8_t level = 1; level <= 40; ++level) {
            const auto data = read(id, level);
            POE_CHECK(data.attack > 0);
            POE_CHECK(data.Time(1, 1) > 0);
        }
        const auto* gem = pack.FindGem(id, 1);
        const auto kind = Crush::Identify(id);
        POE_CHECK(gem->skillTypes.contains("Slam") == Crush::IsSlam(kind));
        POE_CHECK(gem->skillTypes.contains("CreatesFissure") == Crush::CreatesFissure(kind));
        POE_CHECK(gem->skillTypes.contains("Strike") == (kind == K::ArmourBreaker));
        POE_CHECK(pack.CanSupportApply("sup.FistOfWar1", id, nullptr, 1) == Crush::IsSlam(kind));
        POE_CHECK(pack.CanSupportApply("sup.AncestralCall2", id, nullptr, 1) == (kind == K::ArmourBreaker));
        POE_CHECK(!Crush::Skill::Read(*gem, 0));
        POE_CHECK(!Crush::Skill::Read(*gem, 41));
        const bool active = Crush::Identify(id) != K::MagmaBarrier;
        POE_CHECK((PowerKindOf(id) == PowerKind::Crush) == active);
        POE_CHECK(SaveRecord::CanAssignGemToInput(SkillInputSlot::ShoutKey, id, &pack) == active);
    }
    const auto sunder = read(ids[0], 20, 20);
    POE_CHECK_NEAR(sunder.attack, 6.53, 1e-8);
    POE_CHECK_NEAR(sunder.secondary, 2.65, 1e-8);
    POE_CHECK(sunder.limit == 7 && sunder.count == 5 && sunder.secondaryRadius == 12);
    POE_CHECK(sunder.WaveLength(0) == 9 && sunder.WaveLength(4) == 17 && sunder.WaveLength(5) == 0);
    POE_CHECK(sunder.WaveReach(1) == 65 && sunder.WaveReach(1.65) == 81);
    POE_CHECK_NEAR(sunder.accuracyPenalty, 0.5, 1e-8);
    const auto earth = read(ids[1], 20, 20);
    POE_CHECK(earth.limit == 9 && earth.duration == 8 && earth.secondaryRadius == 10);
    POE_CHECK_NEAR(earth.SpikeMultiplier(11), 1.54, 1e-8);
    POE_CHECK_NEAR(earth.secondary, 5.07, 1e-8);
    const auto leap = read(ids[2], 20, 20);
    POE_CHECK(leap.radius == 25 && leap.payOffDamage == 20);
    POE_CHECK_NEAR(leap.Time(1, 1, 1), 2.15, 1e-8);
    POE_CHECK_NEAR(leap.Time(1, 10, 0), 0.65, 1e-8);
    POE_CHECK_NEAR(leap.StunBonus(true), 1028, 1e-8);
    POE_CHECK_NEAR(read(ids[3], 20, 20).armourBreak, 4918 * 1.2, 1e-8);
    const auto guard = read(ids[4], 20, 20);
    POE_CHECK(guard.radius == 23 && guard.armourBreak == 1537 && guard.breakIncrease == 20);
    POE_CHECK_NEAR(guard.Time(0, 2), 0.4, 1e-8);
    POE_CHECK_NEAR(guard.shield.Damage(30, 100).max, 169, 1e-8);
    const auto forge = read(ids[5], 20, 20);
    POE_CHECK(forge.duration == 12 && forge.count == 5 && forge.limit == 10 && forge.fissureDuration == 8);
    POE_CHECK_NEAR(forge.recall, 3.27, 1e-8);
    POE_CHECK_NEAR(forge.recoveryIncrease, 10, 1e-8);
    POE_CHECK_NEAR(forge.fire, 0.3, 1e-8);
    POE_CHECK_NEAR(forge.fissureFire, 0.7, 1e-8);
    POE_CHECK_NEAR(forge.aftershock, 0.6, 1e-8);
    const auto magma = read(ids[6], 20, 20);
    POE_CHECK(magma.shield.blockInc == 30 && magma.shield.cycle == 4);
    POE_CHECK_NEAR(magma.attack, 6.94, 1e-8);
    POE_CHECK_NEAR(magma.shield.Damage(14, 14).max, 155, 1e-8);
    POE_CHECK_NEAR(magma.shield.Damage(15, 15).max, 169, 1e-8);
    POE_CHECK(magma.shield.InCone(10, 0));
    POE_CHECK(!magma.shield.InCone(-1, 1));
    POE_CHECK(!magma.shield.InCone(0, 10));

    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->passives.poe2 = input->passives.choiceRules = true;
    input->mainWeaponTag = "OneHandMace";
    input->equippedGear[0] = { .occupied = true, .isWeapon = true, .baseWeaponPhysMin = 20,
        .baseWeaponPhysMax = 30, .baseWeaponAttackRate = 1 };
    input->equippedGear[1] = { .occupied = true, .baseArmour = 30, .baseEvasion = 45 };
    for (std::size_t i = 0; i < ids.size(); ++i)
        input->slots[i] = { .occupied = true, .gem = { .instanceId = 21 + i, .gemId = ids[i], .level = 1 } };
    input->activeAuraMask = 1u << 6;
    Config config;
    config.spiritBase = 100;
    config.enforceGemRequirements = false;
    auto engine = std::make_unique<StatEngine>();
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    const auto snap = engine->GetSnapshot();
    POE_CHECK(snap->slotStats[4].CostPerSecond());
    POE_CHECK_NEAR(snap->slotStats[4].poeManaCost, 417.0 / 60, 1e-8);
    POE_CHECK(snap->localShieldArmour == 30 && snap->localShieldEvasion == 45);
    POE_CHECK(snap->slotStats[6].auraActive && snap->reservedSpirit == 30);
    for (std::size_t i = 0; i < 4; ++i) POE_CHECK(snap->slotStats[i].baseHitDamage.TotalAverage() > 0);
    const auto breaker = read(ids[3], 1);
    const auto contact = breaker.Contact(snap->slotStats[3].areaOfEffectMod, {}, false);
    POE_CHECK(contact.reach == 17 && contact.splashMult == 0 && contact.splashRadius == 0);
    auto& ancestral = input->passives.weaponNodes;
    ancestral.slamAreaPct = 10;
    ancestral.ancestralAreaPct = 30;
    ancestral.ancestralDamagePct = 8;
    input->passives.aftershockAreaIncPct = 20;
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    const auto boosted = engine->GetSnapshot();
    for (const auto i : { 0u, 1u, 2u, 5u }) {
        auto linkedSlam = input->slots[i];
        linkedSlam.gem.socketCount = 1;
        linkedSlam.gem.socketedGems = { { .instanceId = 81, .gemId = "sup.Aftershock1", .level = 1 },
            { .instanceId = 82, .gemId = "sup.FistOfWar1", .level = 1 } };
        const auto first = Crush::SlamSupports::Read(linkedSlam, pack, nullptr);
        POE_CHECK(first.aftershockChancePct == 25 && !first.ancestralBoostIntervalSec);
        linkedSlam.gem.socketCount = 2;
        const auto second = Crush::SlamSupports::Read(linkedSlam, pack, nullptr);
        POE_CHECK(second.aftershockChancePct == 25 && second.ancestralBoostIntervalSec == 6);
        const auto& slam = boosted->slotStats[i];
        POE_CHECK_NEAR(slam.areaOfEffectMod, 1.1, 1e-8);
        POE_CHECK_NEAR(slam.ancestralAreaOfEffectMod, 1.65, 1e-8);
        POE_CHECK_NEAR(slam.AftershockAreaMod(false), 1.3, 1e-8);
        POE_CHECK_NEAR(slam.AftershockAreaMod(true), 1.85, 1e-8);
    }
    const auto& strike = boosted->slotStats[3];
    POE_CHECK_NEAR(strike.areaOfEffectMod, 1, 1e-8);
    POE_CHECK_NEAR(strike.ancestralAreaOfEffectMod, 1.3, 1e-8);
    POE_CHECK(breaker.Contact(strike.ancestralAreaOfEffectMod, ancestral, false).reach == 19);
    for (const auto i : { 0u, 1u, 2u, 3u }) {
        const auto& skill = boosted->slotStats[i];
        const auto original = snap->slotStats[i].baseHitDamage.TotalAverage();
        POE_CHECK_NEAR(skill.AttackDamage(false, false).damage.TotalAverage(), original, 1e-8);
        POE_CHECK(skill.AttackDamage(true, false).damage.TotalAverage() > original);
        const auto packet = skill.AttackDamage(true, true);
        POE_CHECK(packet.damage.byType[static_cast<std::size_t>(DamageType::Physical)].max == 0);
        POE_CHECK(packet.damage.byType[static_cast<std::size_t>(DamageType::Fire)].min > 0);
    }
    const auto& shieldSkill = boosted->slotStats[4];
    POE_CHECK_NEAR(shieldSkill.ancestralAreaOfEffectMod, shieldSkill.areaOfEffectMod, 1e-8);
    ancestral = {};
    input->passives.aftershockAreaIncPct = 0;
    const auto link = [&](std::size_t index, const char* id) {
        auto& gem = input->slots[index].gem;
        gem.socketCount = 2;
        gem.socketedGems.push_back({ .instanceId = 100 + index, .gemId = id, .level = 1 });
    };
    link(0, "sup.ProlongedDuration2");
    link(3, "sup.MagnifiedArea2");
    input->passives.skillDurationIncPct = 20;
    auto& mace = input->passives.weapons[static_cast<std::size_t>(PassiveWeapon::Mace)];
    mace.damageIncPct = mace.speedIncPct = mace.critChanceIncPct = mace.critBonusIncPct = 80;
    input->equippedGear[0].baseWeaponCritChancePct = 9;
    input->equippedGear[0].stats.localIncAttackSpeedPct = 50;
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    const auto linked = engine->GetSnapshot();
    POE_CHECK_NEAR(linked->skillDurationMultiplier * linked->slotStats[0].supportDamage.durationMult, 1.62, 1e-8);
    WeaponPassives nodes;
    nodes.strikeSplash = 1;
    const auto enlarged = breaker.Contact(linked->slotStats[3].areaOfEffectMod, nodes, false);
    POE_CHECK(enlarged.reach == 20 && enlarged.splashRadius == 18 && enlarged.splashMult == 0.5);
    nodes.twoHandRangeMetres = 0.5;
    POE_CHECK(breaker.Contact(1, nodes, false).reach == 17 && breaker.Contact(1, nodes, true).reach == 22);
    POE_CHECK(sunder.Contact(1, nodes, true).reach == 0);
    POE_CHECK(linked->slotStats[3].attackSpeedMult > snap->slotStats[3].attackSpeedMult);
    for (const auto i : { 4u, 6u }) {
        const auto& shield = linked->slotStats[i];
        POE_CHECK_NEAR(shield.EffectiveCritChancePct(), 5.0, 1e-8);
        POE_CHECK_NEAR(shield.critMultiplierPct, snap->slotStats[i].critMultiplierPct, 1e-8);
        POE_CHECK_NEAR(shield.attackSpeedMult, snap->slotStats[i].attackSpeedMult, 1e-8);
        POE_CHECK_NEAR(shield.baseHitDamage.TotalAverage(), snap->slotStats[i].baseHitDamage.TotalAverage(), 1e-8);
    }
    const auto hit = [](const StatSnapshot& stats, bool shield) {
        DamagePacket packet;
        packet.byType[0] = { 10, 10 };
        TargetAilmentHitDamage target;
        ApplyNativeHitBonuses(packet, stats, { .attack = true, .melee = true, .area = true,
            .offHand = true, .shieldAttack = shield }, false, false, target);
        return packet.TotalAverage();
    };
    POE_CHECK_NEAR(hit(*linked, true), hit(*snap, true), 1e-8);
    POE_CHECK_NEAR(hit(*linked, false) - hit(*snap, false), 8.0, 1e-8);
    input->passives.shieldAttackDamageIncPct = 25;
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    POE_CHECK_NEAR(hit(*engine->GetSnapshot(), true) - hit(*linked, true), 2.5, 1e-8);
    input->equippedGear[1] = {};
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    const auto bare = engine->GetSnapshot();
    POE_CHECK(!bare->slotStats[6].auraActive && bare->reservedSpirit == 0);
    POE_CHECK(bare->localShieldArmour == 0 && bare->localShieldEvasion == 0);
    POE_CHECK(bare->grantedAttackBase.TotalAverage() > 0);
}
