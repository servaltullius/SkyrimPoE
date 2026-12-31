#include "test_harness.h"
#include "core/AilmentSystem.h"
#include "core/BloodLoss.h"
#include "core/CommandQueue.h"
#include "core/Config.h"
#include "core/NativeHitOrder.h"
#include "core/DamageConversion.h"
#include "core/PeriodicGlory.h"
#include "core/PowerSkills.h"
#include "core/RulesPack.h"
#include "core/SpiritSkills.h"
#include "core/SwordActions.h"

#include <limits>
#include <memory>
#include <thread>

using namespace SkyrimPoE::Core;
namespace Sword = SkyrimPoE::Core::SwordSkills;

POE_TEST("Rending Dash only consumes accumulated blood and the remaining life loss is frame independent")
{
    Sword::ActionData data;
    data.lossPct = 35;
    data.lossPerSecondPct = 10;
    data.killCharges = { 1, 2, 3 };
    BloodLossPool pool;
    const BloodLossRules none;
    POE_CHECK(pool.Record(none, 100, 80, 100, 1, false, false) == 0 && pool.Amount() == 0);
    POE_CHECK(pool.Record(none, 80, 60, 100, 1, true, false) == 0 && pool.Amount() == 20);
    const auto spent = pool.Consume(none, 20, 60, 100);
    POE_CHECK(spent.consumed == 20 && spent.leech == 0 && pool.Amount() == 0);
    auto loss = Sword::DashLoss::From(data, spent.consumed, 100);
    POE_CHECK(loss.remaining == 2 && loss.amount == 7);
    POE_CHECK(loss.Advance(-1) == 0 && loss.Advance(0.5) == 1.75);
    POE_CHECK(loss.Advance(10) == 5.25 && loss.Advance(0.01) == 0);
    const BloodLossRules arena{ 20, 15, 35 };
    POE_CHECK(pool.Record(arena, 100, 50, 100, 1, false, false) == 0);
    const auto healed = pool.Consume(arena, 20, 95, 100);
    POE_CHECK(healed.consumed == 5 && healed.leech == 0.75);
    POE_CHECK(pool.Consume(arena, 20, 95, 100).consumed == 0);
    POE_CHECK(Sword::CullThreshold(MonsterRarity::Normal, false) == 0.35);
    POE_CHECK(Sword::CullThreshold(MonsterRarity::Magic, false) == 0.20);
    POE_CHECK(Sword::CullThreshold(MonsterRarity::Rare, false) == 0.10);
    POE_CHECK(Sword::CullThreshold(MonsterRarity::Rare, true) == 0.05);
    POE_CHECK(Sword::DashCharges(data, MonsterRarity::Normal, false) == 1);
    POE_CHECK(Sword::DashCharges(data, MonsterRarity::Magic, false) == 1);
    POE_CHECK(Sword::DashCharges(data, MonsterRarity::Rare, false) == 2);
    POE_CHECK(Sword::DashCharges(data, MonsterRarity::Rare, true) == 3);
}

POE_TEST("Sword powers take as long as the swing they stand for")
{
    Sword::ActionData data;
    data.addedTime = 0.5;
    POE_CHECK_NEAR(data.UseSeconds(1.0, 0.9), 1.5 / 0.9, 1e-12);  // 피 묻은 칼날, 초당 1회 무기
    POE_CHECK_NEAR(data.UseSeconds(2.0, 1.8), 1.0 / 1.8, 1e-12);
    data.addedTime = 0;
    POE_CHECK(data.UseSeconds(0, 1) == 1 && data.UseSeconds(1, 0) == 1);
    POE_CHECK(data.UseSeconds(100, 100) == 0.08 && data.UseSeconds(0.01, 1) == 5);
}

POE_TEST("Wind blades cap at ten, reset the fuse together, release once and keep the strongest")
{
    Sword::WindBlades blades;
    blades.Add(100, 9);
    POE_CHECK(blades.Advance(1.5) == 0);
    blades.Add(200, 1);
    blades.Add(1, 1);
    POE_CHECK(blades.Advance(1.5) == 0);
    POE_CHECK(blades.Advance(0.5) == 220);
    POE_CHECK(blades.Release(300) == 0);
    blades.Add(100, 1);
    blades.Add(std::numeric_limits<double>::infinity(), 1);
    POE_CHECK(blades.Release(300) == 80 && blades.Advance(3) == 0);
}

POE_TEST("Shock and Awe stores three bolts and spends Glory only on the equipped instance")
{
    Sword::BoltPool bolts;
    POE_CHECK(bolts.Take() && bolts.Take() && bolts.Take() && !bolts.Take());
    bolts.Advance(0.09, 0.1);
    POE_CHECK(!bolts.Take());
    bolts.Advance(0.21, 0.1);
    POE_CHECK(bolts.available == 3 && bolts.elapsed == 0);
    auto stats = std::make_unique<StatSnapshot>();
    stats->passiveAilments.choiceRules = true;
    auto& slot = stats->slotStats[0];
    slot.gemInstanceId = 42;
    slot.gemId = "gem.ShockAndAwe";
    slot.gloryCost = 50;
    PeriodicGlory pool;
    for (unsigned i = 1; i <= 9; ++i) POE_CHECK(pool.Gain(*stats, 42, 5, i) == 1);
    POE_CHECK(!pool.TrySpend(*stats, 42) && pool.Current(42) == 45);
    POE_CHECK(pool.Gain(*stats, 42, 5, 10) == 1 && pool.TrySpend(*stats, 42, 100, true));
    POE_CHECK(pool.Gain(*stats, 42, 5, 11) == 0 && pool.Current(42) == 0);
    pool.EndEffect(42);
    POE_CHECK(pool.Gain(*stats, 42, 5, 12) == 1 && pool.Current(42) == 5);
}

POE_TEST("Slicing Winds stacks on refresh and Echoing Strikes expires or spends once")
{
    Sword::Empowerment buff;
    Sword::ActionData data;
    data.kind = Sword::Action::Winds;
    data.duration = 6;
    buff.Activate(data, 0);
    POE_CHECK(!buff.stacks);
    buff.Activate(data, 2);
    POE_CHECK(buff.Advance(5));
    buff.Activate(data, 1);
    POE_CHECK(buff.remaining == 13 && buff.stacks == 3);
    POE_CHECK(!buff.Advance(13) && !buff.stacks);
    data.kind = Sword::Action::Echo;
    data.duration = 10;
    data.count = data.perCharge = 1;
    buff.Activate(data, 3);
    POE_CHECK(buff.Advance(9) && buff.TakeEchoes() == 4);
    POE_CHECK(buff.TakeEchoes() == 0);
    buff.Activate(data, 1);
    POE_CHECK(!buff.Advance(10) && buff.TakeEchoes() == 0);
}

POE_TEST("Engage pays for one ancestral pair with an engine dual hit or a supplementary blade")
{
    AncestralGate gate;
    for (const bool enginePair : { false, true }) {
        Sword::SwingHistory history;
        const auto start = history.Begin(false, false, enginePair);
        Sword::AncestralEchoes thrust{ gate.Take(7, 3.0, false) };
        POE_CHECK(!thrust.Take(0));
        const unsigned first = thrust.Take(1);
        const bool extra = start.AddOtherBlade(42, false);
        POE_CHECK(extra != enginePair && !start.AddOtherBlade(42, true));
        const unsigned other = extra ? thrust.Take(1) : 0;
        POE_CHECK(first == 2 && other == 0);
        POE_CHECK_NEAR((first + other) * Sword::AncestralEchoes::damage, 1.0, 1e-10);
        Sword::AncestralEchoes normal{ gate.Take(7, 3.0, false) };
        POE_CHECK(!normal.Take(1));
        Sword::AncestralEchoes cry{ gate.Take(7, 3.0, true) };
        POE_CHECK(cry.Take(1) == 2 && !cry.Take(1));
        gate.Advance(3.0);
    }
    // A missed primary can leave the pair for the confirmed second hand.
    Sword::AncestralEchoes fallback{ gate.Take(7, 3.0, true) };
    POE_CHECK(fallback.Pending(1) && fallback.Take(1) == 2 && !fallback.Pending(1));
}

POE_TEST("Ancestral repeats follow slashes and ignore victim count and paired whirl contacts")
{
    Sword::ActionData skill;
    skill.kind = Sword::Action::Gladiator;
    for (unsigned victims : { 1u, 5u }) {
        Sword::AncestralEchoes whirl{ true };
        unsigned hits{}, echoes{};
        for (unsigned i = 0; i < skill.StrikeHits(true); ++i) {
            for (unsigned v = 0; v < victims; ++v) {
                ++hits;
                echoes += whirl.Take(skill.StrikePortion(i));
            }
        }
        POE_CHECK(hits == 2 * victims && echoes == 2);
    }
    skill.kind = Sword::Action::Bloodied;
    skill.extraHandHits = 1;
    for (const bool paired : { false, true }) {
        Sword::AncestralEchoes slashes{ true };
        unsigned echoes{};
        for (unsigned i = 0; i < skill.StrikeHits(paired); ++i) {
            const auto portion = skill.StrikePortion(i);
            echoes += slashes.Take(portion);
            POE_CHECK(!slashes.Take(portion) && !slashes.Take(1));
        }
        POE_CHECK(echoes == (paired ? 6u : 4u));
    }
}

POE_TEST("Sword ancestral spirits prefer other enemies even after the primary moves or dies")
{
    using Echoes = Sword::AncestralEchoes;
    for (std::size_t count = 1; count <= 5; ++count) {
        // primary == count represents a dead or ineligible original victim.
        for (std::size_t primary = 0; primary <= count; ++primary) {
            const auto first = Echoes::TargetIndex(0, primary, count);
            const auto second = Echoes::TargetIndex(1, primary, count);
            POE_CHECK(first < count && second < count);
            if (count == 1) POE_CHECK(first == 0 && second == 0);
            else POE_CHECK(first != primary && first != second);
            if (count >= 3) POE_CHECK(second != primary);
            if (primary == count && count > 1) POE_CHECK(first == 0 && second == 1);
        }
    }
}

POE_TEST("Only the armed paired Engage may replace a pending left echo with the confirmed main hit")
{
    using enum Sword::EchoChoice;
    using enum Sword::EchoRole;
    const Sword::Blade sword{ { SkyrimWeaponKind::OneHandSword }, 100 };
    Sword::SwingHistory history;
    const auto pair = history.Begin(false, false, true);
    POE_CHECK(!history.Pending(false, false, 1));
    POE_CHECK(Sword::ChooseEcho(0, 0, 0, Ordinary, true) == Skip);
    POE_CHECK(Sword::ChooseEcho(12, 0, 0, Ordinary, true) == Emit);
    history.Arm(pair, 99, 1, sword);
    auto pending = history.Pending(false, false, 1);
    POE_CHECK(pending && pending->enginePair && !history.Pending(true, false, 1));
    const auto swing = pair.order;
    POE_CHECK(Sword::ChooseEcho(swing, 0, 0, PairedLeft, true) == Reserve);
    POE_CHECK(Sword::ChooseEcho(swing, swing, swing, PairedLeft, true) == Skip);
    POE_CHECK(Sword::ChooseEcho(swing + 1, swing, swing, EngageMain, false) == Skip);
    POE_CHECK(Sword::ChooseEcho(swing, swing, swing, Ordinary, false) == Skip);
    POE_CHECK(history.Try(pair, 99, 1, sword) && history.Commit(pair));
    POE_CHECK(Sword::ChooseEcho(swing, swing, swing, EngageMain, false) == Replace);
    POE_CHECK(Sword::ChooseEcho(swing, swing, swing, EngageMain, true) == Replace);
    POE_CHECK(Sword::ChooseEcho(swing, swing, 0, EngageMain, true) == Skip);
    // Opposite callback order, no second spend even after a buff refresh.
    POE_CHECK(Sword::ChooseEcho(swing, 0, 0, EngageMain, true) == Emit);
    POE_CHECK(Sword::ChooseEcho(swing, swing, 0, Ordinary, true) == Skip);
    // A failed payment closes the reservation without committing. A miss
    // closes it at the original graph deadline and cannot fabricate a hit.
    const auto unpaid = history.Begin(false, false, true);
    history.Arm(unpaid, 99, 5, sword);
    POE_CHECK(history.Try(unpaid, 99, 5.1, sword) && !history.Pending(false, false, 5.1));
    const auto miss = history.Begin(false, false, true);
    history.Arm(miss, 99, 6, sword);
    POE_CHECK(history.Pending(false, false, 8.99) && !history.Pending(false, false, 9));
    const auto solo = history.Begin(true, false, false);
    history.Arm(solo, 99, 10, sword);
    POE_CHECK(history.Pending(true, false, 10) && !history.Pending(false, false, 10));
}

POE_TEST("A frame budget cannot move a sword repeat ahead of the native hit that ignites the target")
{
    struct Result { unsigned echoes{}; double hit{}; };
    const auto run = [](bool busy) {
        CommandQueue queue;
        auto order = NativeHitOrder::Track();
        POE_CHECK(order.Ready());
        ActorAilmentState state;
        auto ticket = order.WaitForAilments();
        const auto followUp = order;
        POE_CHECK(!followUp.Ready());
        if (busy) {
            queue.Enqueue([] { std::this_thread::sleep_for(std::chrono::milliseconds(5)); });
        }
        queue.EnqueueForGeneration(queue.CurrentGeneration(), [&, pending = std::move(ticket)] {
            (void)pending;
            state.igniteRemaining = 1.0;
        });
        Result result;
        auto tick = [&] {
            if (!followUp.Ready() || result.echoes) return;
            ++result.echoes;
            DamagePacket packet, ailments;
            packet.byType[static_cast<std::size_t>(DamageType::Physical)] = { 100, 100 };
            TargetAilmentHitDamage conditions;
            conditions.basis = packet;
            conditions.againstIgnitedPct = 40;
            PassiveObservations target;
            (void)ResolveTargetAilmentHit(packet, conditions, &state, ailments, target);
            result.hit = packet.TotalAverage();
        };
        const auto first = queue.DrainFrame(busy ? 1.0 : 0.0);
        tick();
        POE_CHECK(first.executed == 1 && first.failed == 0);
        POE_CHECK(first.deferredByBudget == (busy ? 1u : 0u));
        POE_CHECK(result.echoes == (busy ? 0u : 1u));
        POE_CHECK(NativeHitOrder{}.Ready());  // Unrelated attacks need no wait.
        (void)queue.DrainFrame(0);
        tick();
        tick();
        return result;
    };
    for (bool busy : { false, true }) {
        const auto result = run(busy);
        POE_CHECK(result.echoes == 1);
        POE_CHECK_NEAR(result.hit, 140, 1e-8);
    }
    NativeSwingOrders orders;
    auto pair = orders.For(57, true, true);
    auto left = pair.WaitForAilments();
    const auto fallback = pair;
    const auto owner = orders.For(57, false, true);
    auto right = owner.WaitForAilments();
    left.reset();
    POE_CHECK(!fallback.Ready() && !owner.Ready());
    bool oldRan = false;
    CommandQueue queue;
    const auto scene = queue.CurrentGeneration();
    queue.EnqueueForGeneration(scene, [&, pending = std::move(right)] { (void)pending; oldRan = true; });
    queue.BumpGenerationAndClear();
    POE_CHECK(pair.Ready() && !oldRan && queue.CurrentGeneration() != scene);
}

POE_TEST("A paired sword contact, its other blade and its enchantment settle before secondary damage")
{
    for (bool leftFirst : { false, true }) {
        for (bool budget : { false, true }) {
            CommandQueue queue;
            NativeSwingOrders orders;
            auto first = orders.For(1, leftFirst, true);
            const auto contact = first;
            constexpr unsigned bothHandsAndCold = 7;
            unsigned applied{}, seen{}, count{};
            auto post = [&](const NativeHitOrder& order, unsigned bit) {
                queue.Enqueue([&, task = order.WaitForAilments(), bit] {
                    (void)task;
                    applied |= bit;
                    if (budget) std::this_thread::sleep_for(std::chrono::milliseconds(5));
                });
            };
            auto resolve = [&] {
                if (contact.Ready() && !count) {
                    ++count;
                    seen = applied;
                }
            };
            post(first, 1);  // primary
            auto other = orders.For(1, !leftFirst, false);  // no remaining echo charge
            post(other, 2);
            post(first, 4);  // cold enchantment matched to the native element hit
            POE_CHECK(!contact.Ready() && !other.Ready());
            POE_CHECK(!orders.For(2, leftFirst, false).Tracked());
            auto next = orders.For(3, !leftFirst, true);
            auto later = next.WaitForAilments();
            for (unsigned i = 0; i < 3; ++i) {
                auto batch = queue.DrainFrame(budget ? 1.0 : 0.0);
                POE_CHECK(batch.failed == 0);
                resolve();
                if (budget && i < 2) POE_CHECK(count == 0);
            }
            POE_CHECK(seen == bothHandsAndCold && count == 1);
            POE_CHECK(contact.Ready() && !next.Ready());
            later.reset();
            POE_CHECK(next.Ready());
        }
    }
    NativeSwingOrders orders;
    const auto held = orders.For(44, false, true);
    auto weapon = held.WaitForAilments();
    weapon.reset();
    POE_CHECK(held.Ready());
    auto lightning = orders.For(44, true, false).WaitForAilments();
    POE_CHECK(!held.Ready());  // paired task after primary drained but before repeat
    const auto copy = lightning;
    lightning.reset();
    POE_CHECK(!held.Ready() && copy);
    POE_CHECK(NativeHitOrder{}.WaitForAilments() == nullptr);
    auto unknown = orders.For(0, false, true).WaitForAilments();
    POE_CHECK(unknown && orders.For(0, false, true).Ready());
}

POE_TEST("Each sword echo rechecks life, distance and ailments without turning hit-only bonuses into bleed or ignite")
{
    constexpr auto phys = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
    Sword::EchoBasis basis;
    basis.beforeTarget.byType[phys] = { 80, 120 };
    basis.beforeTarget.byType[fire] = { 40, 60 };
    basis.conditions.basis = basis.beforeTarget;
    basis.conditions.openingBlowDamageIncPct = 40;
    basis.conditions.openingLife = 13;
    basis.conditions.againstChilledMorePct = 50;
    basis.conditions.againstIgnitedPct = 20;
    basis.support.closeCombatPct = 25;
    struct Result { double hit, bleed, ignite, life; };
    const auto repeat = [&](double current, double metres, const ActorAilmentState* state) {
        PassiveObservations victim;
        victim.Set(PassiveCondition::TargetOpeningBlow,
            IsOpeningBlow(current, 100, MonsterRarity::Normal, false));
        auto damage = basis.beforeTarget;
        DamagePacket ailments;
        (void)ResolveTargetAilmentHit(damage, basis.conditions, state, ailments, victim);
        (void)ApplyTargetCritical(damage, ailments, basis.critical, false, victim.flags, state);
        basis.Finish(damage, ailments, metres, Sword::AncestralEchoes::damage, false);
        return Result{ damage.TotalAverage(), ailments.byType[phys].Average(),
            ailments.byType[fire].Average(), basis.OpeningLife(victim.flags) };
    };
    for (const auto first : { 100.0, 40.0 }) {
        const auto a = repeat(first, 4, nullptr);
        const auto b = repeat(140 - first, 4, nullptr);
        POE_CHECK_NEAR(a.hit, first == 100 ? 105 : 75, 1e-8);
        POE_CHECK_NEAR(b.hit, first == 100 ? 75 : 105, 1e-8);
        POE_CHECK(a.bleed == 50 && b.bleed == 50 && a.ignite == 25 && b.ignite == 25);
        POE_CHECK((a.life == 13) == (first == 100) && a.life + b.life == 13);
    }
    const auto same = repeat(65, 1, nullptr);
    const auto next = repeat(64.9, 1, nullptr);
    POE_CHECK_NEAR(same.hit, 105 * 1.25, 1e-8);
    POE_CHECK_NEAR(next.hit, 75 * 1.25, 1e-8);
    POE_CHECK(same.life == 13 && next.life == 0 && same.bleed == 62.5 && next.ignite == 31.25);
    ActorAilmentState afflicted;
    afflicted.chillRemaining = afflicted.igniteRemaining = 1;
    const auto chilled = repeat(40, 4, &afflicted);
    POE_CHECK_NEAR(chilled.hit, 75 * 1.2 * 1.5, 1e-8);
    POE_CHECK(chilled.bleed == 50 && chilled.ignite == 25 && repeat(40, 4, nullptr).hit == 75);
    basis.critical.baseBonusPct = 100;
    basis.critical.openingPct = 50;
    basis.hitScale = 2;
    basis.rolls.emplace().fill(0.25);
    const auto critical = repeat(100, 4, nullptr);
    POE_CHECK_NEAR(critical.hit, 135 * 1.4 * 1.25, 1e-8);
    POE_CHECK_NEAR(critical.bleed, 90 * 0.5 * 1.25, 1e-8);
    POE_CHECK_NEAR(critical.ignite, 45 * 0.5 * 1.25, 1e-8);
    POE_CHECK_NEAR(repeat(40, 4, nullptr).hit, 135, 1e-8);
}

POE_TEST("Avatar conversion precedes Heavy Swing and an echo never reapplies either multiplier")
{
    constexpr auto phys = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
    auto stats = std::make_unique<StatSnapshot>();
    stats->passiveAilments.poe2 = stats->passiveAilments.choiceRules = true;
    for (const auto avatar : { false, true }) {
        Sword::EchoBasis basis;
        basis.beforeTarget.byType[phys] = { 100, 100 };
        if (avatar) ConvertCombust(basis.beforeTarget, 0, 0);
        ApplyNativeHitBonuses(basis.beforeTarget, *stats,
            { .attack = true, .melee = true, .area = true, .warcry = { 20, 0 }, .physicalMore = 1.4 },
            false, false, basis.conditions);
        auto damage = basis.beforeTarget;
        auto ailments = damage;
        basis.Finish(damage, ailments, 4, 0.5, false);
        POE_CHECK_NEAR(damage.byType[phys].Average(), avatar ? 0 : 70, 1e-8);
        POE_CHECK_NEAR(damage.byType[fire].Average(), avatar ? 60 : 10, 1e-8);
        basis.checkParry = true;
        auto marked = basis.beforeTarget;
        auto markedAilments = marked;
        basis.Finish(marked, markedAilments, 4, 0.5, true);
        POE_CHECK_NEAR(marked.TotalAverage(), damage.TotalAverage() * 1.5, 1e-8);
        POE_CHECK_NEAR(markedAilments.TotalAverage(), ailments.TotalAverage(), 1e-8);
    }
}

POE_TEST("Sword echoes keep the originating hand, support, and rally token, not the spent buff's stats")
{
    auto stats = std::make_shared<StatSnapshot>();
    SkillAilmentModifiers mods;
    mods.hand = AttackHand::Off;
    mods.rageMeleeHit = true;
    mods.rageSupport = 5;
    mods.cannotPoison = true;
    mods.weaponArmourBreak = 12;
    mods.damageDealtPoe = 99;
    DamageTypeValues pen{};
    pen[static_cast<std::size_t>(DamageType::Fire)] = 18;
    WarcryEmpowerment bonus{ 15, 9, 27 };
    const auto saved = Sword::EchoOrigin::Capture(stats, mods, bonus, &pen, 4, true);
    bonus = {};
    mods = {};
    pen.fill(0);
    POE_CHECK(saved.stats == stats && saved.native && saved.igniteChancePct == 4);
    POE_CHECK(saved.modifiers.hand == AttackHand::Off && saved.modifiers.rageMeleeHit && saved.modifiers.rageSupport == 5);
    POE_CHECK(saved.modifiers.cannotPoison && saved.modifiers.weaponArmourBreak == 12);
    POE_CHECK(!saved.modifiers.damageDealtPoe && saved.warcry.rallyAction == 27);
    POE_CHECK(saved.penetration && (*saved.penetration)[static_cast<std::size_t>(DamageType::Fire)] == 18);
    const auto skill = Sword::EchoOrigin::Capture(stats, mods, bonus, nullptr, 0, false);
    POE_CHECK(!skill.native && !skill.penetration && !skill.warcry.rallyAction);
    POE_CHECK(skill.modifiers.hand == AttackHand::Main && !skill.modifiers.rageSupport);
    POE_CHECK(Sword::CanEcho(false, nullptr) && !Sword::CanEcho(true, nullptr));
}

POE_TEST("Existing hits retain ordinary bleed and stun; restrictions and crushing apply to one skill only")
{
    AilmentSystem system;
    HitAilmentInput hit;
    hit.physHitPoe = 100;
    hit.bleedChancePct = 100;
    hit.bleedRoll01 = 0;
    POE_CHECK(hit.skill.IsNeutral() && system.ApplyHitAilments(1, hit).appliedBleed);
    const auto ordinary = system.GetState(1)->bleedDps;
    hit.skill.cannotBleed = true;
    POE_CHECK(!hit.skill.IsNeutral() && !system.ApplyHitAilments(2, hit).appliedBleed);
    hit.skill.cannotBleed = false;
    hit.skill.bleedMorePct = 20;
    POE_CHECK(system.ApplyHitAilments(3, hit).appliedBleed);
    POE_CHECK_NEAR(system.GetState(3)->bleedDps, ordinary * 1.2, 1e-8);
    hit.skill = {};
    hit.targetBleedImmune = true;
    const auto& rules = ActiveRuleValues();
    hit.heavyStunHitPoe = 45 * rules.poise.ThresholdMultiplier(MonsterRarity::Normal, false, false) /
        rules.heavyStun.damageScale;
    POE_CHECK(!system.ApplyHitAilments(4, hit).appliedHeavyStun);
    POE_CHECK(!system.ApplyHitAilments(5, hit).appliedHeavyStun);
    hit.heavyStunHitPoe = 0.01;
    hit.skill.crushAtRatio = Sword::PrimedThreshold(MonsterRarity::Magic, false);
    POE_CHECK(!system.ApplyHitAilments(4, hit).appliedHeavyStun);
    hit.skill.crushAtRatio = Sword::PrimedThreshold(MonsterRarity::Normal, false);
    POE_CHECK(system.ApplyHitAilments(4, hit).appliedHeavyStun);
    hit.skill = {};
    POE_CHECK(!system.ApplyHitAilments(5, hit).appliedHeavyStun);
    POE_CHECK(Sword::PrimedThreshold(MonsterRarity::Rare, false) == 0.6);
    POE_CHECK(Sword::PrimedThreshold(MonsterRarity::Rare, true) == 0.7);
    POE_CHECK(Sword::ActionOf("gem.Engage") == Sword::Action::None);
    POE_CHECK(Sword::ActionOf("gem.Cyclone") == Sword::Action::None);
    POE_CHECK(Sword::ActionOf("gem.HeraldOfIce") == Sword::Action::None);
}

void CheckDevSwordActions(const SkyrimPoE::Core::DataPack& pack)
{
    const auto* conditional = pack.FindGem("gem.Eviscerate", 1);
    const auto* engage = pack.FindGem("gem.Engage", 1);
    const auto* sand = pack.FindGem("gem.Sandblast", 1);
    const auto* dashSkill = pack.FindGem("gem.RendingDash", 1);
    POE_CHECK(conditional && engage && sand && dashSkill);
    POE_CHECK(!Sword::CanEcho(true, conditional) && !Sword::CanEcho(false, conditional));
    POE_CHECK(!Sword::CanEcho(false, sand) && !Sword::CanEcho(false, dashSkill));
    POE_CHECK(Sword::CanEcho(false, engage));
    const auto* ancestral = pack.FindGem("sup.AncestralCall2", 1);
    POE_CHECK(ancestral && ancestral->GetLevel(1));
    POE_CHECK(ancestral->GetLevel(1)->GetStat("ancestral_call_spirit_strike_interval_ms") == 3000);
    POE_CHECK_NEAR(ancestral->GetLevel(1)->costMultiplier, 1.2, 1e-10);
    POE_CHECK(pack.CanSupportApply("sup.AncestralCall2", "gem.Engage", nullptr, 1));
    for (const auto* id : { "gem.Eviscerate", "gem.Sandblast", "gem.RendingDash" })
        POE_CHECK(!pack.CanSupportApply("sup.AncestralCall2", id, nullptr, 1));
    for (const auto* id : { "gem.GladiatorsProwess", "gem.BloodiedBlade" }) {
        const auto* skill = pack.FindGem(id, 1);
        POE_CHECK(skill && Sword::CanEcho(true, skill));
        POE_CHECK(pack.CanSupportApply("sup.AncestralCall2", id, nullptr, 1));
        for (const auto& effect : skill->statSets)
            POE_CHECK(effect.baseFlags.contains("melee") && effect.baseFlags.contains("area"));
    }
    for (std::size_t i = 1; i < Sword::kActions.size(); ++i) {
        const auto id = std::string(Sword::kActions[i]);
        const auto* gem = pack.FindGem(id, 1);
        POE_CHECK(gem);
        POE_CHECK(!Sword::ActionData::Read(*gem, 0, 1.0, 1.0));
        POE_CHECK(!Sword::ActionData::Read(*gem, 41, 1.0, 1.0));
        const auto kind = Sword::ActionOf(id);
        POE_CHECK(PowerKindOf(id) == (kind == Sword::Action::Herald ? PowerKind::None : PowerKind::SwordAction));
        for (std::uint8_t level = 1; level <= 40; ++level) {
            const auto data = Sword::ActionData::Read(*gem, level, 1.0, 1.0);
            POE_CHECK(data && data->kind == kind);
        }
    }
    const auto read = [&](const char* id, std::uint8_t level, std::uint8_t quality = 0) {
        const auto* gem = pack.FindGem(id, 1, quality);
        POE_CHECK(gem);
        const auto result = Sword::ActionData::Read(*gem, level, 1.0, 1.0);
        POE_CHECK(result);
        return *result;
    };
    const auto dash = read("gem.RendingDash", 20, 20);
    POE_CHECK(dash.radius == 16 && dash.range == 90 && dash.windMorePct == 375 && dash.lossPct == 50);
    const auto shock = read("gem.ShockAndAwe", 20, 20);
    POE_CHECK(shock.duration == 13 && shock.glory == 50 && shock.gloryGain == 5 && shock.chains == 3);
    POE_CHECK(shock.minimum == 2 && shock.maximum == 47 && shock.attack == 0.94);
    POE_CHECK(read("gem.ShockAndAwe", 1).maximum == 7 && read("gem.ShockAndAwe", 3).maximum == 10);
    const auto herald = read("gem.HeraldOfBlood", 20, 20);
    POE_CHECK(herald.bleedMore == 26 && herald.lossPct == 19 && herald.minimum == 107 && herald.maximum == 160);
    POE_CHECK(herald.critChance == 5);
    const auto* deadly = pack.FindGem("sup.DeadlyHerald", 1);
    POE_CHECK(deadly && deadly->GetLevel(1));
    SupportDamage support;
    POE_CHECK(support.deadlyHeraldMult == 1);
    support.Include(*deadly->GetLevel(1));
    POE_CHECK_NEAR(support.deadlyHeraldMult, 1.30, 1e-10);
    const auto gladiator = read("gem.GladiatorsProwess", 20, 20);
    POE_CHECK(gladiator.disk.intervalMs == 150 && gladiator.count == 3 && gladiator.disk.durationMs == 1400);
    POE_CHECK(gladiator.stunMore == 15 && gladiator.bleedMore == 10);
    POE_CHECK(gladiator.StrikeHits(true) == 2 && gladiator.StrikePortion(0) == gladiator.StrikePortion(1));
    const auto fissure = read("gem.Earthrend", 20);
    POE_CHECK(fissure.limit == 12 && fissure.interval == 0.8 && fissure.count == 3);
    POE_CHECK(fissure.pillarDamage == 0.78 && fissure.zapDamage == 0.43);
    POE_CHECK(read("gem.BladeConduit", 20).duration == 4);
    POE_CHECK(read("gem.EchoingStrikes", 20).duration == 10);
    POE_CHECK_NEAR(read("gem.SlicingWinds", 20, 20).duration, 7.2, 1e-8);
    const auto slashes = read("gem.BloodiedBlade", 20, 20);
    POE_CHECK(slashes.bleedMore == 20 && slashes.StrikeHits(false) == 2 && slashes.StrikeHits(true) == 3);

    // The boosted precomputed packet (off hand, shockwave) should match an
    // ordinary +8% increase, including its gained fire. No second multiplier.
    Config config;
    config.enforceGemRequirements = false;
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->exileLevel = 95;
    auto& p = input->passives;
    p.poe2 = p.choiceRules = true;
    p.incAttackDamagePct = 60;
    p.incAreaOfEffectPct = 40;
    p.weaponNodes.ancestralAreaPct = 30;
    p.weaponNodes.ancestralDamagePct = 8;
    input->mainWeaponTag = "OneHandSword";
    input->equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)] =
        { .occupied = true, .isWeapon = true, .baseWeaponPhysMin = 10, .baseWeaponPhysMax = 30, .baseWeaponAttackRate = 1 };
    auto& slot = input->slots[0];
    slot = { .occupied = true, .gem = { .instanceId = 71, .gemId = "gem.Engage", .level = 1, .socketCount = 2 } };
    slot.gem.socketedGems.push_back({ .instanceId = 72, .gemId = "sup.AncestralCall2", .level = 1 });
    input->slots[1] = { .occupied = true, .gem = { .instanceId = 73, .gemId = "gem.Eviscerate", .level = 1 } };
    input->slots[2] = { .occupied = true, .gem = { .instanceId = 74, .gemId = "gem.Sandblast", .level = 1 } };
    auto engine = std::make_unique<StatEngine>();
    const auto rebuild = [&]() {
        engine->SetLayer1(*input);
        POE_CHECK(engine->RebuildIfDirty(pack, config));
        return engine->GetSnapshot();
    };
    const auto first = rebuild();
    const auto& attack = first->slotStats[0];
    POE_CHECK(attack.supportDamage.ancestralStrikeIntervalSec == 3);
    POE_CHECK_NEAR(attack.poeManaCost, 12.0, 1e-8);
    POE_CHECK_NEAR(attack.areaOfEffectMod, 1.40, 1e-8);
    POE_CHECK_NEAR(attack.ancestralAreaOfEffectMod, 1.70, 1e-8);
    const auto resolve = [](const ComputedSkillStats& skill, bool boosted, bool avatar) {
        auto [damage, conditions, gain] = skill.AttackDamage(boosted, avatar);
        gain.Apply({ 15, 10 }, damage, conditions);
        return damage;
    };
    const auto regular = resolve(attack, false, false);
    const auto boosted = resolve(attack, true, false);
    const auto avatar = resolve(attack, false, true);
    constexpr auto physical = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
    POE_CHECK(regular.byType[physical].Average() > 0 && boosted.TotalAverage() > regular.TotalAverage());
    POE_CHECK(avatar.byType[physical].Average() == 0 && avatar.byType[fire].Average() > regular.byType[fire].Average());
    for (unsigned i : { 1u, 2u }) {
        const auto& conditionalStrike = first->slotStats[i];
        POE_CHECK(conditionalStrike.supportDamage.ancestralStrikeIntervalSec == 0);
        POE_CHECK_NEAR(conditionalStrike.ancestralAreaOfEffectMod, 1.70, 1e-8);
        const auto converted = resolve(conditionalStrike, true, true);
        POE_CHECK(converted.byType[physical].Average() == 0 && converted.byType[fire].Average() > 0);
    }
    p.incAttackDamagePct += p.weaponNodes.ancestralDamagePct;
    p.weaponNodes.ancestralDamagePct = 0;
    const auto reference = rebuild();
    const auto explicitIncrease = resolve(reference->slotStats[0], false, false);
    for (std::size_t i = 0; i < boosted.byType.size(); ++i)
        POE_CHECK_NEAR(boosted.byType[i].Average(), explicitIncrease.byType[i].Average(), 1e-8);
}
