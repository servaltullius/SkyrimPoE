#include "test_harness.h"

#include "core/AilmentSystem.h"
#include "core/ArrowRain.h"
#include "core/BowShotState.h"
#include "core/DamageConversion.h"
#include "core/DataPack.h"
#include "core/FragmentShot.h"
#include "core/NativeBinding.h"
#include "core/PassiveStatParser.h"
#include "core/StatEngine.h"
#include "core/WeaponPassives.h"

#include <filesystem>

using namespace SkyrimPoE::Core;

namespace
{
    PassiveStatTotals ParseWeaponRows(std::initializer_list<std::string_view> rows)
    {
        PassiveStatTotals result;
        result.choiceRules = result.poe2 = true;
        for (auto row : rows) POE_CHECK(PassiveStatParser::ParsePoe2Line(row, result));
        return result;
    }
}

POE_TEST("Weapon passives: simultaneous engine spell missiles keep independent one-use fork rolls")
{
    NativeSpellForks rolls;
    // First cast misses the fork roll. A second hand sees both zero-age shots.
    POE_CHECK(rolls.Claim(41, 0.0f, true, false));
    POE_CHECK(!rolls.Claim(41, 0.0f, true, true));
    POE_CHECK(!rolls.Claim(42, 0.0f, false, true));
    POE_CHECK(rolls.Claim(42, 0.0f, true, true));
    POE_CHECK(rolls.Take(42) && !rolls.Take(42) && !rolls.Take(41));
    POE_CHECK(!rolls.Claim(42, 0.0f, true, true));
    // A failed launch must not use the previous frame's missile, even in
    // the 1 ms window used by power-charge transfer.
    POE_CHECK(!rolls.Claim(43, 0.0005f, true, true));
    POE_CHECK(!rolls.Claim(0, 0.0f, true, true));
    POE_CHECK(!rolls.Take(43));
    rolls.Clear();
    POE_CHECK(rolls.Claim(41, 0.0f, true, true) && rolls.Take(41));
}

POE_TEST("Weapon passives: each swing queues one splash and excludes all direct contacts even after queueing")
{
    WeaponPassives nodes;
    nodes.strikeSplash = 1;
    for (const bool queueBeforeB : {false, true}) {
        for (const unsigned stacks : {0u, 2u}) {
            StrikeSplash right(7), left(7);
            POE_CHECK(!right.Observe(0, 7) && !right.Observe(101, 6));
            POE_CHECK(right.Observe(101, 7) && left.Observe(101, 7));
            POE_CHECK(!right.Queue(101, 8) && !right.Queue(102, 7));
            if (queueBeforeB) {
                POE_CHECK(right.Queue(101, 7));
                POE_CHECK(!right.Finish(true));  // next frame, same Precision swing
            }
            POE_CHECK(!right.Observe(102, 7) && !right.Observe(101, 7));
            if (!queueBeforeB) POE_CHECK(right.Queue(101, 7));
            POE_CHECK(!right.Queue(101, 7) && !right.Queue(102, 7));
            POE_CHECK(right.Finish(false) && !right.Finish(false));
            double damage = 0;
            for (const auto id : {101u, 102u, 103u, 103u}) {
                if (!right.TakeSecondary(id)) continue;
                POE_CHECK(id == 103);
                damage += 100 * nodes.StrikeSplashMultiplier(true, stacks);
            }
            POE_CHECK(damage == (stacks ? 100.0 : 50.0));
            POE_CHECK(!right.Observe(104, 7));
            POE_CHECK(left.Queue(101, 7) && left.Finish(false) && left.TakeSecondary(102));
            StrikeSplash next(7);
            POE_CHECK(next.Observe(101, 7) && next.Queue(101, 7));
        }
    }
}

POE_TEST("Weapon passives: failed delivery does not start or refresh non-instant history")
{
    PassiveEventHistory history;
    const auto cast = [&](bool choice, double seconds, bool delivered) {
        const bool defer = DeferProxySpellRecord(choice, seconds);
        if (!defer) history.RecordSpell("spell");
        if (delivered && defer) history.RecordSpell("spell", true);
    };
    cast(true, 0.4, false);
    POE_CHECK(history.Advance(0).nonInstantSpells == 0);
    cast(true, 0.4, true);
    POE_CHECK(history.Advance(7).nonInstantSpells == 1);
    cast(true, 0.4, false);
    POE_CHECK(history.Advance(1).nonInstantSpells == 0);
    cast(false, 0.4, false);
    auto observed = history.Advance(0);
    POE_CHECK(observed.differentSpells == 1 && observed.nonInstantSpells == 0);
    cast(true, 0, true);
    POE_CHECK(history.Advance(0).nonInstantSpells == 0);
}

POE_TEST("Weapon passives: fragment bolts inherit one roll through pierce, rain and support do not roll")
{
    BowShotSnapshot shot;
    shot.fragments = 10;
    shot.supports.pierceCount = 1;
    int rolls = 0;
    const auto roll = [&] { ++rolls; return 24.99; };
    shot.RollPassiveFork(25, roll);
    POE_CHECK(shot.MarksOnly() && rolls == 1);
    const auto bolt = InitialBowFlight(shot, 1.0f);
    const std::vector<FragmentTarget> targets{
        { .id = 1, .body = { { 0, 100, 0 }, 24, 120 }, .hostile = true },
        { .id = 2, .body = { { 0, 300, 0 }, 24, 120 }, .hostile = true }
    };
    const auto snapshot = std::make_shared<const BowShotSnapshot>(shot);
    for (unsigned i = 1; i < shot.fragments; ++i) {
        Fragment piece{ .shotId = 1, .shot = snapshot, .flight = bolt, .at = {0, 0, 60},
            .direction = {0, 1, 0}, .speed = 6000.0, .reach = 1000.0 };
        std::vector<FragmentContact> contacts;
        POE_CHECK(!AdvanceFragment(piece, 1.0, targets, [] { return 100.0; }, contacts));
        POE_CHECK(contacts.size() == 2 && contacts.back().branch);
        POE_CHECK(contacts.back().branch->kind == BowFlightKind::Fork && !contacts.back().branch->canFork);
    }
    shot.RollPassiveFork(25, roll);
    shot = {};
    shot.rain = std::make_shared<RainRelease>();
    shot.RollPassiveFork(25, roll);
    POE_CHECK(rolls == 1 && !shot.supports.forkEnabled);
    shot.rain.reset();
    shot.RollPassiveFork(25, [] { return 25.0; });
    POE_CHECK(!shot.supports.forkEnabled);
}

POE_TEST("Weapon passives: successful direct launches only once, independently of binding or probe")
{
    DirectShotToken first{true};
    POE_CHECK(!first.Claim(false, true, true));    // cancelled
    POE_CHECK(!first.Claim(true, false, true));    // another weapon or actor
    POE_CHECK(!first.Claim(true, true, false));    // nested engine launch
    POE_CHECK(first.Claim(true, true, true));     // ordinary or linked primary
    POE_CHECK(!first.Claim(true, true, true));    // volley
    DirectShotToken child;
    POE_CHECK(!child.Claim(true, true, true));    // fork, repeat, retry
    DirectShotToken fallback{true};
    POE_CHECK(fallback.Claim(true, true, true));   // skill failed but the engine fired
}

POE_TEST("Weapon passives: second and third slam count uses, not targets; reset across generations")
{
    PassiveStatTotals old;
    POE_CHECK(!ParseWeaponPassive("strikes deal splash damage", old, false));
    auto p = ParseWeaponRows({
        "Strikes deal Splash Damage",
        "Every second Slam Skill you use yourself is Ancestrally Boosted",
        "Every Third Slam skill that doesn't create Fissures which you use yourself causes 3 additional Aftershocks ahead and to each side of the initial area",
        "30% increased Area of Effect of Ancestrally Boosted Attacks",
        "Slam Skills have 8% increased Area of Effect"
    });
    POE_CHECK(!ParseWeaponPassive("strikes deal splash damage", p, true));
    POE_CHECK(!ParseWeaponPassive("strikes deal splash damage on minion hit", p, false));
    auto small = ParseWeaponRows({"4% increased Area of Effect of Ancestrally Boosted Attacks",
        "Ancestrally Boosted Attacks deal 8% increased Damage"});
    p.Merge(small);
    p.Merge(small);
    POE_CHECK(p.weaponNodes.strikeSplash == 1);
    POE_CHECK(p.weaponNodes.StrikeSplashMultiplier(false, 0) == 0.0);
    POE_CHECK(p.weaponNodes.StrikeSplashMultiplier(true, 0) == 0.5);
    POE_CHECK(p.weaponNodes.StrikeSplashMultiplier(true, 2) == 1.0);
    POE_CHECK(p.weaponNodes.StrikeSplashMultiplier(false, 2) == 1.0);
    POE_CHECK(p.weaponNodes.SlamArea(false) == 8);
    POE_CHECK(p.weaponNodes.SlamArea(true) == 46);
    POE_CHECK(PassiveStatParser::Describe(p).at("weaponNodes.ancestralDamagePct") == 16);
    SlamSequence sequence;
    for (unsigned n = 1; n <= 6; ++n) {
        const auto ignored = sequence.Use(p.weaponNodes, 1, false);
        POE_CHECK(!ignored.ancestral && !ignored.aftershocks);
        const auto slam = sequence.Use(p.weaponNodes, 1, true);
        POE_CHECK(slam.ancestral == (n % 2 == 0));
        POE_CHECK(slam.aftershocks == (n % 3 == 0));
    }
    (void)sequence.Use(p.weaponNodes, 1, true);
    const auto clean = sequence.Use(p.weaponNodes, 2, true);
    POE_CHECK(!clean.ancestral && !clean.aftershocks);
    // Two fissures advance the boost but never the three non-fissure uses.
    POE_CHECK(sequence.Use(p.weaponNodes, 2, true, true).ancestral);
    POE_CHECK(!sequence.Use(p.weaponNodes, 2, true, true).aftershocks);
    const auto second = sequence.Use(p.weaponNodes, 2, true);
    POE_CHECK(second.ancestral && !second.aftershocks);
    POE_CHECK(sequence.Use(p.weaponNodes, 2, true).aftershocks);
    std::optional<double> shared;
    POE_CHECK(!SlamSequence::TryBoost(shared, 0.0, 0.0));
    POE_CHECK(SlamSequence::TryBoost(shared, 0.0, 6.0));
    POE_CHECK(!SlamSequence::TryBoost(shared, 5.999, 6.0));
    POE_CHECK(!SlamSequence::TryBoost(shared, 6.0, 0.0));
    POE_CHECK(SlamSequence::TryBoost(shared, 6.0, 6.0));
}

POE_TEST("Weapon passives: melee, projectile, charge and non-instant spell histories stay distinct")
{
    using PC = PassiveCondition;
    auto p = ParseWeaponRows({
        "15% increased Melee Damage if you've dealt a Projectile Attack Hit in the past eight seconds",
        "+0.4 metres to Melee Strike Range if you've dealt a Projectile Attack Hit in the past eight seconds",
        "Projectiles have 25% chance to Fork if you've dealt a Melee Hit in the past eight seconds",
        "Gain 5 Rage on Melee Hit if you've spent a Frenzy Charge Recently",
        "12% increased Attack Damage for each different Non-Instant Spell you've used in the past 8 seconds",
        "+0.1 metres to Melee Strike Range with Swords", "+0.3 metres to Melee Strike Range with Two Handed Weapons"
    });
    PassiveEventHistory history;
    history.Record(PC::ProjectileAttackHit);
    history.Record(PC::ConsumedFrenzy);
    history.RecordSpell("a", true);
    history.RecordSpell("a", true);
    history.RecordSpell("b");
    history.RecordSpell("c", true);
    const auto observe = [&](double seconds) {
        auto v = p;
        const auto observed = history.Advance(seconds);
        for (const auto& [condition, bonus] : p.conditional->groups) {
            if (condition.kind == PC::DifferentNonInstantSpells)
                v.AddScaled(condition.kind, bonus, observed.PlayerStacks(condition));
            else if (observed.Matches(condition)) v.Merge(bonus);
        }
        return v;
    };
    const auto active = observe(0);
    POE_CHECK(active.incAttackDamagePct == 24);
    POE_CHECK(active.incMeleeDamagePct == 15);
    POE_CHECK_NEAR(active.weaponNodes.AddedRange(true, true), 0.8, 1e-8);
    POE_CHECK(active.weaponNodes.forkChancePct == 0);
    POE_CHECK(active.ragePerMeleeHit == 5);
    const auto half = observe(4);
    POE_CHECK(half.ragePerMeleeHit == 0 && half.weaponNodes.frenzyRageSource > 0);
    history.Record(PC::MeleeHit);
    const auto ended = observe(4);
    POE_CHECK(ended.incAttackDamagePct == 0 && ended.incMeleeDamagePct == 0);
    POE_CHECK_NEAR(ended.weaponNodes.AddedRange(true, false), 0.1, 1e-8);
    POE_CHECK_NEAR(ended.weaponNodes.AddedRange(false, true), 0.3, 1e-8);
    POE_CHECK(ended.weaponNodes.AddedRange(false, false) == 0 && ended.weaponNodes.forkChancePct == 25);
    POE_CHECK(observe(4).weaponNodes.forkChancePct == 0);
}

POE_TEST("Weapon passives: melee distance includes two metres and excludes ailment basis")
{
    StatSnapshot snap;
    snap.poe2Passives = true;
    snap.passiveAilments = ParseWeaponRows({
        "40% increased Melee Damage with Hits on targets within 2 metres",
        "15% increased Melee Damage with Hits on targets within 2 metres"
    });
    const auto check = [&](bool melee, double metres, double expected) {
        DamagePacket damage, ailments;
        damage.byType[static_cast<std::size_t>(DamageType::Physical)] = {100, 100};
        TargetAilmentHitDamage target;
        ApplyNativeHitBonuses(damage, snap, {.attack = true, .melee = melee}, false, false, target);
        PassiveObservations observed;
        observed.Set(PassiveCondition::TargetDistance, true);
        observed.targetDistanceMetres = metres;
        (void)ResolveTargetAilmentHit(damage, target, nullptr, ailments, observed);
        POE_CHECK_NEAR(damage.TotalAverage(), expected, 1e-6);
        POE_CHECK_NEAR(ailments.TotalAverage(), 100, 1e-6);
    };
    check(true, 2.0, 155);
    check(true, 2.001, 100);
    check(false, 1.0, 100);
}

POE_TEST("Weapon passives: aftershocks test each new victim against the attacker and add distance before clamping")
{
    StatSnapshot snap;
    snap.poe2Passives = true;
    snap.passiveAilments = ParseWeaponRows({
        "15% increased Melee Damage with Hits on targets within 2 metres",
        "15% increased Melee Damage with Hits on targets within 2 metres",
        "40% increased Melee Damage with Hits on targets within 2 metres"
    });
    snap.passiveAilments.openingBlowDamageIncPct = 48;
    constexpr auto physical = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
    snap.nativeHits.attackIncPct[physical] = 50;
    snap.nativeHits.attackIncPct[fire] = 100;
    const NativeHitKind slam{.attack = true, .melee = true, .area = true};
    DamagePacket before;
    before.byType[physical] = {100, 100};
    before.byType[fire] = {50, 50};
    TargetAilmentHitDamage hit;
    ApplyNativeHitBonuses(before, snap, slam, false, false, hit);
    const auto distance = MeleeDistanceDamage::From(hit);
    POE_CHECK(distance.Active());
    POE_CHECK_NEAR(before.TotalAverage(), 250, 1e-6);
    for (const double metres : {2.001, 2.0, 0.5, 3.0}) {
        for (const bool opening : {false, true}) {
            auto delayed = before;
            const bool close = distance.Apply(delayed, metres, opening);
            POE_CHECK(close == (metres <= 2.0));
            const auto amount = delayed.TotalAverage() + (!close && opening ? hit.AftershockOpeningExtra() : 0.0);
            auto direct = before;
            DamagePacket ailments;
            PassiveObservations victim;
            victim.Set(PassiveCondition::TargetDistance, true);
            victim.targetDistanceMetres = metres;
            victim.Set(PassiveCondition::TargetOpeningBlow, opening);
            (void)ResolveTargetAilmentHit(direct, hit, nullptr, ailments, victim);
            POE_CHECK_NEAR(amount, direct.TotalAverage(), 1e-6);
            POE_CHECK_NEAR(ailments.TotalAverage(), 250, 1e-6);
            if (close) {
                POE_CHECK_NEAR(delayed.byType[physical].Average(), opening ? 268 : 220, 1e-6);
                POE_CHECK_NEAR(delayed.byType[fire].Average(), opening ? 159 : 135, 1e-6);
            }
        }
    }
    snap.nativeHits.attackIncPct[physical] = -180;
    before = {};
    before.byType[physical] = {100, 100};
    ApplyNativeHitBonuses(before, snap, slam, false, false, hit);
    POE_CHECK(before.TotalAverage() == 0 && hit.AftershockOpeningExtra() == 0);
    POE_CHECK(MeleeDistanceDamage::From(hit).Apply(before, 2.0, true));
    POE_CHECK_NEAR(before.TotalAverage(), 38, 1e-6);
}

POE_TEST("Weapon passives: melee totems use their own range without inheriting opening damage")
{
    StatSnapshot snap;
    snap.poe2Passives = true;
    snap.passiveAilments = ParseWeaponRows({"40% increased Melee Damage with Hits on targets within 2 metres"});
    snap.passiveAilments.openingBlowDamageIncPct = 48;
    const auto check = [&](bool melee, bool projectile, double metres, double expected) {
        DamagePacket packet;
        packet.byType[static_cast<std::size_t>(DamageType::Physical)] = {100, 100};
        NativeHitKind attack{.attack = true, .melee = melee, .projectile = projectile, .area = true};
        attack.totemDamageIncPct = 50;
        TargetAilmentHitDamage conditions;
        ApplyNativeHitBonuses(packet, snap, attack, false, false, conditions);
        const auto distance = MeleeDistanceDamage::From(conditions);
        POE_CHECK(distance.Apply(packet, metres, false) == (melee && metres <= 2.0));
        POE_CHECK_NEAR(packet.TotalAverage(), expected, 1e-6);
    };
    check(true, false, 2.0, 190);
    check(true, false, 2.001, 150);
    check(false, true, 1, 150);
    check(false, false, 1, 150);
}

POE_TEST("Weapon passives: Frenzy doubles only additional arrows; elemental gains do not compound")
{
    ArrowRainInput input;
    input.baseArrows = 10;
    input.doubleFrenzyBenefit = true;
    POE_CHECK(MakeArrowRainPlan(input)->arrowCount == 10);
    input.consumedFrenzy = true;
    POE_CHECK(MakeArrowRainPlan(input)->arrowCount == 40);
    input.doubleFrenzyBenefit = false;
    POE_CHECK(MakeArrowRainPlan(input)->arrowCount == 25);
    StatSnapshot snap;
    snap.poe2Passives = true;
    snap.passiveAilments = ParseWeaponRows({
        "Benefits from consuming Frenzy Charges for your Skills have 50% chance to be doubled",
        "Skills that have consumed a Frenzy Charge Gain 15% of Damage as Extra Fire Damage",
        "Skills that have consumed a Frenzy Charge Gain 15% of Damage as Extra Cold Damage",
        "Skills that have consumed a Frenzy Charge Gain 15% of Damage as Extra Lightning Damage"
    });
    const auto& p = snap.passiveAilments.weaponNodes;
    POE_CHECK(p.frenzyDoubleChancePct == 50);
    NativeHitKind shot{.attack = true, .projectile = true};
    shot.supportDamage.frenzyFirePct = p.frenzyFirePct;
    shot.supportDamage.frenzyColdPct = p.frenzyColdPct;
    shot.supportDamage.frenzyLightningPct = p.frenzyLightningPct;
    DamagePacket damage;
    damage.byType[static_cast<std::size_t>(DamageType::Physical)] = {100, 100};
    TargetAilmentHitDamage target;
    ApplyNativeHitBonuses(damage, snap, shot, false, false, target);
    POE_CHECK_NEAR(damage.TotalAverage(), 145, 1e-6);
}

POE_TEST("Weapon passives: independent echo and repeat rolls; seal frequency and flat spell base")
{
    StatSnapshot snap;
    snap.poe2Passives = true;
    snap.passiveAilments = ParseWeaponRows({
        "Cascadable Spells have 20% chance to Echo",
        "Repeatable Spells have 20% chance to Repeat an additional time",
        "Sealed Skills have 25% increased Seal gain frequency",
        "Sealed Skills have 10% increased Seal gain frequency",
        "Base Critical Hit Chance for Spells is 15%"
    });
    const auto& p = snap.passiveAilments.weaponNodes;
    POE_CHECK_NEAR(p.SealInterval(1.35), 1.0, 1e-6);
    int rolls = 0;
    const auto result = p.RollRepeats(true, true, [&] { return ++rolls == 1 ? 19.99 : 20.0; });
    POE_CHECK(result.echo && !result.repeat && rolls == 2);
    const auto triggered = p.RollRepeats(false, false, [&] { ++rolls; return 0.0; });
    POE_CHECK(!triggered.echo && !triggered.repeat && rolls == 2);
    const auto both = p.RollRepeats(true, true, [] { return 0.0; });
    POE_CHECK(both.echo && both.repeat);
    const auto second = p.RollRepeats(false, true, [] { return 0.0; });
    POE_CHECK(!second.echo && second.repeat);
    NativeSpellAugmentStats aug;
    aug.critChancePct = 8;  // Pinpoint x1.6 on a 5% base
    snap.nativeHits.spellCritChanceIncPct = 50;
    POE_CHECK_NEAR(ResolveNativeSpellCritical(aug, &snap).chancePct, 36, 1e-6);
    aug.cannotCrit = true;
    POE_CHECK(ResolveNativeSpellCritical(aug, &snap).chancePct == 0);
}

POE_TEST("Weapon passives: linked colours add to existing increases and two-hand crit applies once")
{
    DataPack pack;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
    StatSnapshot snap;
    snap.poe2Passives = true;
    snap.passiveAilments = ParseWeaponRows({
        "Skills deal 20% increased Damage per Connected Red Support Gem",
        "Skills have 6% increased Skill Speed per Connected Green Support Gem",
        "Skills have 20% increased Critical Hit Chance per Connected Blue Support Gem",
        "+30% to Critical Damage Bonus with Two Handed Melee Weapons"
    });
    SkillSlot slot;
    slot.occupied = true;
    slot.gem.socketedGems = { { .gemId = "sup.Fork" }, { .gemId = "sup.HeavySwing" }, { .gemId = "sup.SpellEcho" } };
    snap.nativeHits.attackSpeedIncPct = 35;
    snap.nativeHits.meleeSpeedIncPct = 15;
    NativeAttackAugmentStats aug;
    ApplyLinkedAttackBonuses(aug, slot, pack, snap, true);
    POE_CHECK_NEAR(aug.attackSpeedMult * snap.nativeHits.AttackSpeedFactor(true), 1.56, 1e-8);
    POE_CHECK(aug.supportDamage.linkedCritIncPct == 20);
    DamagePacket damage;
    damage.byType[static_cast<std::size_t>(DamageType::Physical)] = {100, 100};
    TargetAilmentHitDamage target;
    snap.nativeHits.meleeIncPct = 50;
    ApplyNativeHitBonuses(damage, snap, {.attack = true, .melee = true, .supportDamage = aug.supportDamage}, false, false, target);
    POE_CHECK_NEAR(damage.TotalAverage(), 170, 1e-6);
    snap.bowWeaponBaseCritChancePct = 5;
    const auto one = NativeWeaponCritical(snap, {}, nullptr, 0, 0, false);
    const auto two = NativeWeaponCritical(snap, {}, nullptr, 0, aug.supportDamage.linkedCritIncPct, true);
    POE_CHECK_NEAR(two.chancePct - one.chancePct, 1, 1e-8);
    POE_CHECK_NEAR(two.addedDamageMult - one.addedDamageMult, 0.3, 1e-8);
}
