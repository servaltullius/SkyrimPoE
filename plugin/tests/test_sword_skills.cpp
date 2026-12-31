#include "test_harness.h"
#include "core/Config.h"
#include "core/DataPack.h"
#include "core/InputAssignment.h"
#include "core/PeriodicGlory.h"
#include "core/SaveRecordFormat.h"
#include "core/SwordSkills.h"

#include <limits>
#include <memory>

using namespace SkyrimPoE::Core;
namespace Sword = SkyrimPoE::Core::SwordSkills;

POE_TEST("Engage consumes only a live two-second parry and never pays twice for one swing")
{
    const Sword::Blade sword{ { SkyrimWeaponKind::OneHandSword }, 100 };
    Sword::Parry a, b;
    a.Apply(6, sword);
    b.Apply(7, sword);
    POE_CHECK(a.Active(7.999));
    POE_CHECK(a.Multiplier(8, sword) == 1.0);
    POE_CHECK(!a.Consume(8, sword));
    POE_CHECK(b.Consume(8, sword));
    POE_CHECK(!b.Consume(8.1, sword));
    a.Apply(8, sword);
    a.Apply(8.75, sword);
    POE_CHECK(a.Consume(10.5, sword));
    Sword::Swing attack;
    POE_CHECK(!attack.Try(0, 0, sword, 0));
    attack.Start(3, 4, sword, 1);
    POE_CHECK(!attack.Try(4, 4, sword, 1));
    POE_CHECK(attack.Try(3, 4, sword, 1));
    POE_CHECK(!attack.Try(3, 5, sword, 1));
    attack.Start(3, 5, sword, 2);
    POE_CHECK(!attack.Try(3, 8, sword, 2));
    attack.Start(3, 9, sword, 3);
    POE_CHECK(attack.Try(3, 9, sword, 3));
}

POE_TEST("Engage checks the weapon at block and counter while the parry belongs to its target")
{
    using Kind = SkyrimWeaponKind;
    const Sword::Blade sword{ { Kind::OneHandSword }, 100 };
    const Sword::Blade greatsword{ { Kind::TwoHandSword }, 101 };
    POE_CHECK(sword.PairedForm(greatsword) == 0);
    POE_CHECK(greatsword.PairedForm(sword) == 0);
    POE_CHECK(sword.PairedForm(sword) == sword.form);  // Two copies of the same base form.
    const Sword::Blade invalid[] = {
        { { Kind::OneHandMace }, 102 }, { { Kind::NotAWeapon }, 0 }, { { Kind::HandToHand }, 0 },
        { { Kind::OneHandDagger }, 103 }, { { Kind::OneHandAxe }, 104 }, { { Kind::Bow }, 105 },
        { { Kind::TwoHandAxe, true }, 106 }, { { Kind::OneHandSword, true }, 100 }, { { Kind::TwoHandSword }, 0 }
    };
    for (auto wrong : invalid) {
        POE_CHECK(sword.PairedForm(wrong) == 0);
        Sword::Parry mark;
        mark.Apply(5, wrong);
        POE_CHECK(!mark.Active(5.5));
        POE_CHECK(mark.Multiplier(5.5, sword) == 1.0);
        POE_CHECK(!mark.Consume(5.5, sword));
        mark.Apply(6, sword);
        POE_CHECK(mark.Multiplier(6.5, wrong) == 1.0);
        POE_CHECK(!mark.Consume(6.5, wrong));
        POE_CHECK(mark.Multiplier(6.5, greatsword) == 1.5);
        mark.Apply(7, wrong);
        POE_CHECK(!mark.Active(8));  // A non-sword block cannot refresh a real mark.
        mark.Apply(8, greatsword);
        POE_CHECK(mark.Consume(9, sword));
        Sword::Swing attack;
        attack.Start(3, 5, wrong, 1);
        POE_CHECK(!attack.Try(3, 5, sword, 1));
        attack.Start(3, 6, sword, 2);
        POE_CHECK(!attack.Try(3, 6, wrong, 2));
    }
}

POE_TEST("A sword swing requires the original form and attack order even within the same tick")
{
    const Sword::Blade sword{ { SkyrimWeaponKind::OneHandSword }, 100 };
    const Sword::Blade other{ { SkyrimWeaponKind::OneHandSword }, 101 };
    Sword::Swing attack;
    POE_CHECK(sword.PairedForm(other) == other.form);
    attack.Start(7, 4, sword, 12);
    POE_CHECK(!attack.Try(7, 4, other, 12));
    attack.Start(7, 4, sword, 13);
    POE_CHECK(!attack.Try(7, 4, sword, 12));
    POE_CHECK(attack.Try(7, 4, sword, 13));
    POE_CHECK(!attack.Try(7, 4, sword, 13));
    POE_CHECK(Sword::Direct(Sword::Delivery::Direct));
    POE_CHECK(!Sword::Direct(Sword::Delivery::Pursuit));
    POE_CHECK(!Sword::Direct(Sword::Delivery::Area));
}

POE_TEST("A late first power hit survives the next normal start, but cannot steal a newer hit's charges")
{
    const Sword::Blade sword{ { SkyrimWeaponKind::OneHandSword }, 100 };
    for (bool left : { false, true }) {
        for (bool nextLeft : { false, true }) {
            Sword::SwingHistory attacks;
            auto origin = attacks.Begin(left, true, false);
            attacks.Arm(origin, 31, 8.0, sword);
            const auto next = attacks.Begin(nextLeft, false, false);
            attacks.Arm(next, 32, 8.1, sword);
            const auto late = attacks.Pending(left, true, 8.2);
            POE_CHECK(late && late->order == origin.order && late->revision == next.order);
            POE_CHECK(attacks.Try(*late, 31, 8.2, sword) && attacks.CanCommit(*late));
            POE_CHECK(attacks.Commit(*late) && !attacks.Commit(*late));
            POE_CHECK(!attacks.Pending(left, true, 8.3));
            const auto newer = attacks.Pending(nextLeft, false, 8.3);
            POE_CHECK(newer && attacks.Try(*newer, 32, 8.3, sword) && attacks.Commit(*newer));

            // Even an arm that finishes after the next start must not overwrite a newer payment.
            origin = attacks.Begin(left, true, false);
            const auto hitFirst = attacks.Begin(nextLeft, false, false);
            attacks.Arm(origin, 31, 10.0, sword);
            attacks.Arm(hitFirst, 32, 10.0, sword);
            const auto old = attacks.Pending(left, true, 10.0);
            POE_CHECK(old && attacks.Try(*old, 31, 10.0, sword));
            POE_CHECK(attacks.Try(hitFirst, 32, 10.0, sword) && attacks.Commit(hitFirst));
            POE_CHECK(!attacks.CanCommit(*old) && !attacks.Commit(*old));
        }
    }
}

POE_TEST("Sword starts invalidate promotions, replacement, reentry, expiry and reset without spending")
{
    const Sword::Blade sword{ { SkyrimWeaponKind::OneHandSword }, 100 };
    Sword::SwingHistory attacks;
    const auto initial = attacks.Begin(false, false, false);
    const auto promoted = attacks.Begin(false, true, false);
    attacks.Arm(initial, 33, 1.0, sword);
    POE_CHECK(!attacks.Pending(false, false, 1.0));
    const auto same = attacks.Begin(false, true, false);
    attacks.Arm(promoted, 31, 1.0, sword);
    POE_CHECK(!attacks.Pending(false, true, 1.0));
    attacks.Arm(same, 31, 1.0, sword);
    POE_CHECK(!attacks.Try(promoted, 31, 1.0, sword));
    POE_CHECK(attacks.Try(same, 31, 1.0, sword));
    const auto interrupted = attacks.Begin(true, true, false);  // graph reentry while checking a landing
    POE_CHECK(!attacks.CanCommit(same) && !attacks.Commit(same));
    attacks.Arm(interrupted, 31, 2.0, sword);
    POE_CHECK(attacks.Pending(true, true, 4.99) && !attacks.Pending(true, true, 5.0));
    POE_CHECK(!attacks.Try(interrupted, 31, 5.0, sword));
    const auto newer = attacks.Begin(false, true, false);
    attacks.Arm(newer, 31, 6.0, sword);
    POE_CHECK(attacks.Try(newer, 31, 6.0, sword));
    attacks.Reset();
    POE_CHECK(!attacks.Commit(newer) && !attacks.Pending(false, true, 6.0));
    const auto after = attacks.Begin(false, true, false);
    attacks.Arm(newer, 31, 6.0, sword);
    POE_CHECK(!attacks.Pending(false, true, 6.0) && after.order > newer.order);
}

POE_TEST("Paired sword contacts use the native other hand once and keep single-hand graph fallback")
{
    const Sword::Blade sword{ { SkyrimWeaponKind::OneHandSword }, 100 };
    for (bool power : { false, true }) {
        Sword::SwingHistory attacks;
        const auto old = attacks.Begin(true, power, false);
        attacks.Arm(old, 31, 3.0, sword);
        const auto pair = attacks.Begin(false, power, true);
        attacks.Arm(pair, 31, 3.1, sword);
        POE_CHECK(!attacks.Pending(true, power, 3.2));
        const auto hit = attacks.Pending(false, power, 3.2);
        POE_CHECK(hit && !hit->AddOtherBlade(101, false) && !hit->AddOtherBlade(100, true));
        POE_CHECK(attacks.Try(*hit, 31, 3.2, sword) && attacks.Commit(*hit));
        POE_CHECK(!attacks.Pending(false, power, 3.3));
        const auto single = attacks.Begin(false, power, false);
        POE_CHECK(single.AddOtherBlade(101, false) && !single.AddOtherBlade(101, true));
        POE_CHECK(!single.AddOtherBlade(0, false));
    }
}

POE_TEST("Sandblast blocks hits, gear and passive Glory through its last pulse but not a banner")
{
    auto stats = std::make_unique<StatSnapshot>();
    stats->passiveAilments.choiceRules = true;
    stats->passiveAilments.periodicGlory = 10;
    stats->passiveAilments.allies.doubleGloryCapacity = 1;
    for (unsigned i = 0; i < 3; ++i) {
        auto& skill = stats->slotStats[i];
        skill.gemInstanceId = 21 + i;
        skill.gemId = i == 2 ? "gem.WarBanner" : "gem.Sandblast";
        skill.gloryCost = 100;
    }
    PeriodicGlory pool;
    POE_CHECK(!pool.TrySpend(*stats, 21, 100, true));
    POE_CHECK(pool.Gain(*stats, 21, 200) == 1);
    POE_CHECK(pool.TrySpend(*stats, 21, 100, true) && pool.Current(21) == 100);
    POE_CHECK(pool.TrySpend(*stats, 21) && pool.Current(21) == 0);  // paid extension
    pool.SetActive(*stats, 23, true, true);
    POE_CHECK(pool.Gain(*stats, 21, 20, 100) == 0);
    POE_CHECK(pool.Gain(*stats, 22, 20, 101) == 0);
    POE_CHECK(pool.Gain(*stats, 0, 5, 102, GlorySource::Struck) == 1);
    pool.Advance(*stats, 2);
    POE_CHECK(pool.Current(21) == 0 && pool.Current(22) == 0 && pool.Current(23) == 15);
    stats->slotStats[0].gemInstanceId = 24;
    POE_CHECK(pool.Gain(*stats, 24, 10, 103) == 0);  // changed inventory, same skill
    pool.EndEffect(21);
    POE_CHECK(pool.Gain(*stats, 24, 10, 103) == 1 && pool.Current(24) == 10);
    POE_CHECK(pool.Current(23) == 15 && pool.Current(21) == 0);
}

POE_TEST("Eviscerate counts native first hit once and extends final hits by victim rarity")
{
    const Sword::Eviscerate skill{ .attack = 0.65, .radius = 60, .radiusPerKill = 10, .radiusCap = 100,
        .morePerStrike = 5, .speed = 5.8, .minimum = 1, .perCharge = 3, .extra = { 1, 2, 3 } };
    Sword::Sequence seq;
    POE_CHECK(!seq.Start(skill, 0, 1));
    POE_CHECK(!seq.Start(skill, 1, 0));
    POE_CHECK(!seq.Start(skill, 1, std::numeric_limits<double>::max()));
    POE_CHECK(!seq.Start(skill, 1, std::numeric_limits<double>::quiet_NaN()));
    POE_CHECK(seq.Start(skill, 1, 1.4));
    POE_CHECK(seq.strikes == 1 && seq.remaining == 2 && seq.Radius() == 60);
    POE_CHECK_NEAR(seq.NextDamage(), 1.05, 1e-10);
    POE_CHECK(!seq.Due(0.1));
    POE_CHECK(seq.Due(0.024));
    seq.Strike();
    POE_CHECK(!seq.Due(0));
    POE_CHECK(seq.Due(15));
    seq.Strike();
    POE_CHECK(seq.strikes == 3 && !seq.remaining);
    POE_CHECK(!seq.Due(10));
    seq.Kill(MonsterRarity::Magic, false);
    POE_CHECK(seq.remaining == 2 && seq.Radius() == 66);
    seq.Kill(MonsterRarity::Rare, false);
    seq.Kill(MonsterRarity::Normal, true);
    POE_CHECK(seq.remaining == 8);
    for (unsigned i = 0; i < 10; ++i) seq.Kill(MonsterRarity::Normal, false);
    POE_CHECK(seq.remaining == 18 && seq.Radius() == 120);
    POE_CHECK(seq.Start(skill, 3, 1));
    POE_CHECK(seq.remaining == 8 && seq.strikes == 1 && seq.kills == 0);
}

POE_TEST("Eviscerate crosses a hillside but rejects unmeasured floor or a ledge")
{
    double height = 0;
    for (int i = 0; i < 20; ++i, height += 9) POE_CHECK(Sword::Walkable(height + 9, height));
    POE_CHECK(Sword::Walkable(-16, 0) && !Sword::Walkable(-17, 0));
    POE_CHECK(!Sword::Walkable(std::numeric_limits<double>::quiet_NaN(), 0));
    POE_CHECK(!Sword::Walkable(0, std::numeric_limits<double>::infinity()));
}

POE_TEST("Sandblast grows by new disk radius without resetting ticks or extending forever")
{
    Sword::Sandblast s;
    s.disk.baseRadius = 30;
    s.disk.areaMultiplier = 1;
    s.disk.intervalMs = 150;
    s.disk.baseDurationMs = s.disk.durationMs = s.initialMs = 10000;
    s.perMetre = 0.1;
    s.cap = 1;
    POE_CHECK(s.disk.Advance(0.149).count == 0);
    POE_CHECK(!s.Extend(0));
    POE_CHECK(!s.Extend(std::numeric_limits<double>::infinity()));
    POE_CHECK(s.Extend(30) && s.disk.durationMs == 13000);
    POE_CHECK(s.disk.Advance(0.001).count == 1);
    POE_CHECK(s.Extend(20) && s.disk.durationMs == 15000);
    POE_CHECK(s.Extend(90) && s.disk.durationMs == 20000);
    POE_CHECK(!s.Extend(10));
    unsigned hits = 1;
    while (!s.disk.Expired()) hits += s.disk.Advance(0.1).count;
    POE_CHECK(hits == 133 && !s.Extend(20));
    POE_CHECK(s.disk.RadiusSkyrim(19000) == 300);
}

void CheckDevSwordSkills(const SkyrimPoE::Core::DataPack& pack)
{
    const auto* engage = pack.FindGem("gem.Engage", 1);
    const auto* eviscerate = pack.FindGem("gem.Eviscerate", 1);
    const auto* sandblast = pack.FindGem("gem.Sandblast", 1);
    POE_CHECK(engage && eviscerate && sandblast);
    for (const auto* gem : { engage, eviscerate, sandblast }) {
        POE_CHECK(MeetsWeaponRequirement(gem->weaponTypes, PoeWeaponTypes(SkyrimWeaponKind::OneHandSword, false)));
        POE_CHECK(MeetsWeaponRequirement(gem->weaponTypes, PoeWeaponTypes(SkyrimWeaponKind::TwoHandSword, false)));
        POE_CHECK(!MeetsWeaponRequirement(gem->weaponTypes, PoeWeaponTypes(SkyrimWeaponKind::OneHandDagger, false)));
    }
    for (std::uint8_t level = 1; level <= 20; ++level) {
        const auto thrust = Sword::Engage::Read(*engage, level);
        const auto combo = Sword::Eviscerate::Read(*eviscerate, level);
        const auto disk = Sword::Sandblast::Read(*sandblast, level, 1, 1);
        POE_CHECK(thrust && combo && disk);
        POE_CHECK(thrust->radius == 20 && thrust->stunMore == 100 && thrust->push == 3);
        POE_CHECK_NEAR(thrust->dualDamage, 0.65, 1e-8);
        POE_CHECK_NEAR(thrust->dualPush, 0.5, 1e-8);
        POE_CHECK(combo->radius == 60 && combo->perCharge == 3 && combo->minimum == 1);
        POE_CHECK(combo->radiusPerKill == 10 && combo->radiusCap == 100 && combo->morePerStrike == 5);
        POE_CHECK_NEAR(combo->speed, 5.8, 1e-8);
        POE_CHECK(combo->extra[0] == 1 && combo->extra[1] == 2 && combo->extra[2] == 3);
        POE_CHECK(disk->disk.intervalMs == 150 && disk->disk.durationMs == 10000 && disk->disk.baseRadius == 30);
        POE_CHECK(disk->cost == 100 && disk->Glory(MonsterRarity::Normal, false) == 1);
        POE_CHECK(disk->Glory(MonsterRarity::Magic, false) == 2 && disk->Glory(MonsterRarity::Rare, false) == 5);
        POE_CHECK(disk->Glory(MonsterRarity::Rare, true) == 10);
        if (level == 1 || level == 20) {
            POE_CHECK_NEAR(thrust->attack, level == 1 ? 0.6 : 1.87, 1e-9);
            POE_CHECK_NEAR(thrust->explosion, level == 1 ? 0.9 : 3.67, 1e-9);
            POE_CHECK(thrust->charges == (level == 1 ? 1u : 3u));
            POE_CHECK_NEAR(combo->attack, level == 1 ? 0.65 : 2.65, 1e-9);
            POE_CHECK_NEAR(disk->disk.attackMultiplier, level == 1 ? 0.1 : 0.36, 1e-9);
        }
    }
    const auto q1 = Sword::Engage::Read(*pack.FindGem("gem.Engage", 1, 20), 20);
    const auto q2 = Sword::Eviscerate::Read(*pack.FindGem("gem.Eviscerate", 1, 20), 20);
    const auto q3 = Sword::Sandblast::Read(*pack.FindGem("gem.Sandblast", 1, 20), 20, 1, 1.5);
    POE_CHECK(q1 && q1->radius == 24 && q1->charges == 3);
    POE_CHECK(q2 && q2->perCharge == 4);
    POE_CHECK(q3 && q3->initialMs == 19500);

    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->passives.poe2 = true;
    input->passives.choiceRules = true;
    input->mainWeaponTag = "OneHandSword";
    input->equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)] =
        { .occupied = true, .isWeapon = true, .baseWeaponPhysMin = 10, .baseWeaponPhysMax = 30, .baseWeaponAttackRate = 1 };
    input->slots[0] = { .occupied = true, .gem = { .instanceId = 11, .gemId = "gem.Engage", .level = 1 } };
    input->slots[1] = { .occupied = true, .gem = { .instanceId = 12, .gemId = "gem.Eviscerate", .level = 1 } };
    input->slots[2] = { .occupied = true, .gem = { .instanceId = 13, .gemId = "gem.Sandblast", .level = 1 } };
    const auto resolve = [&](SkillInputSlot src, SkyrimWeaponKind kind) {
        return ResolveInput(MakeEmptyInputAssignments(), input->slots, src, { kind }, {}, pack);
    };
    POE_CHECK(resolve(SkillInputSlot::NormalAttack, SkyrimWeaponKind::OneHandSword).slotIndex == 0);
    POE_CHECK(resolve(SkillInputSlot::PowerAttack, SkyrimWeaponKind::TwoHandSword).slotIndex == 1);
    POE_CHECK(resolve(SkillInputSlot::ShoutKey, SkyrimWeaponKind::OneHandSword).slotIndex == 2);
    POE_CHECK(resolve(SkillInputSlot::NormalAttack, SkyrimWeaponKind::Bow).disabledReason == InputDisabledReason::WeaponMismatch);
    POE_CHECK(resolve(SkillInputSlot::NormalAttack, SkyrimWeaponKind::OneHandMace).disabledReason == InputDisabledReason::WeaponMismatch);
    POE_CHECK(resolve(SkillInputSlot::PowerAttack, SkyrimWeaponKind::OneHandMace).disabledReason == InputDisabledReason::WeaponMismatch);
    {
        auto slots = input->slots;
        slots[3] = { .occupied = true, .gem = { .instanceId = 14, .gemId = "attack:MeleeStrike", .level = 1 } };
        slots[4] = { .occupied = true, .gem = { .instanceId = 15, .gemId = "attack:MeleeSlam", .level = 1 } };
        auto assignments = MakeEmptyInputAssignments();
        const auto pick = [&](SkillInputSlot key, SkyrimWeaponKind weapon) {
            return ResolveInput(assignments, slots, key, { weapon }, {}, pack);
        };
        POE_CHECK(pick(SkillInputSlot::NormalAttack, SkyrimWeaponKind::OneHandSword).slotIndex == 0);
        POE_CHECK(pick(SkillInputSlot::PowerAttack, SkyrimWeaponKind::OneHandSword).slotIndex == 1);
        POE_CHECK(pick(SkillInputSlot::NormalAttack, SkyrimWeaponKind::OneHandDagger).slotIndex == 3);
        POE_CHECK(pick(SkillInputSlot::PowerAttack, SkyrimWeaponKind::OneHandMace).slotIndex == 4);
        POE_CHECK(AssignInput(assignments, slots, SkillInputSlot::NormalAttack, 0, {}, &pack).ok);
        POE_CHECK(pick(SkillInputSlot::NormalAttack, SkyrimWeaponKind::OneHandMace).disabledReason ==
            InputDisabledReason::WeaponMismatch);
        POE_CHECK(!SaveRecord::CanAssignGemToInput(SkillInputSlot::ShoutKey, "gem.WindDancer", &pack));
        POE_CHECK(SaveRecord::CanAssignGemToInput(SkillInputSlot::ShoutKey, "gem.WarBanner", &pack));
    }

    Config config;
    config.enforceGemRequirements = false;
    auto engine = std::make_unique<StatEngine>();
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    const auto snap = engine->GetSnapshot();
    for (unsigned i = 0; i < 3; ++i) POE_CHECK(snap->slotStats[i].baseHitDamage.TotalAverage() > 0);
    POE_CHECK_NEAR(snap->slotStats[0].poeManaCost, 10, 1e-8);
    POE_CHECK_NEAR(snap->slotStats[1].poeManaCost, 12, 1e-8);
    POE_CHECK_NEAR(snap->slotStats[2].poeManaCost, 8, 1e-8);
    POE_CHECK(snap->slotStats[2].gloryCost == 100);
    PeriodicGlory pool;
    POE_CHECK(!pool.TrySpend(*snap, 13));
    POE_CHECK(pool.Gain(*snap, 13, 10, 99) == 1);
    POE_CHECK(pool.Gain(*snap, 13, 10, 99) == 0);
    pool.Advance(*snap, 0.5);
    POE_CHECK(pool.Gain(*snap, 13, 90, 99) == 1);
    POE_CHECK(pool.TrySpend(*snap, 13));
    POE_CHECK(!pool.TrySpend(*snap, 13));
}
