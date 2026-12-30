#include "test_harness.h"

#include "core/BowExpansion.h"
#include "core/BowShotState.h"
#include "core/FragmentShot.h"
#include "core/PowerSkills.h"
#include "core/RulesPack.h"

using namespace SkyrimPoE::Core;

namespace
{
    BowShotSnapshot GroundShot()
    {
        BowShotSnapshot shot;
        shot.input = {0, InputSource::Assigned, InputDisabledReason::None, "gem.GasArrow", 42};
        shot.weaponId = 1;
        shot.ammoId = 2;
        shot.cost = {9, 0};
        shot.gemStats = BowGemStats{.effect = BowGemEffect::GasArrow, .field = BowFieldStats{.duration = 4}, .repeatable = true};
        return shot;
    }
}

POE_TEST("Bow fields claim each projectile only once, even if terrain and actor hooks both fire")
{
    BowShotState state;
    state.PublishResources(20, 40);
    const auto shot = GroundShot();
    POE_CHECK(shot.MarksOnly() && !shot.rain && !shot.fragments);
    const auto id = state.Begin(shot, 0);
    POE_CHECK(id && state.AttachArrow(id, 10, {}, 0));
    POE_CHECK(state.AttachArrow(id, 11, {}, 0));
    const auto ground = state.TakeTerrainImpact(10, 0);
    POE_CHECK(ground && ground->applyEffects && !state.TakeTerrainImpact(10, 0));
    const auto duplicate = state.TakeActorHit(10, 0, 22, false, true);
    POE_CHECK(duplicate && duplicate->suppressed && !duplicate->applyEffects);
    const auto actor = state.TakeActorHit(11, 0, 22, false, true);
    POE_CHECK(actor && actor->applyEffects && !state.TakeTerrainImpact(11, 0));
    POE_CHECK(state.TakeCommittedCost().magicka == 9 && state.TakeCommittedCost().magicka == 0);
    state.Reset();
    POE_CHECK(!state.TakeTerrainImpact(11, 0));
}

POE_TEST("Prepared bow consumes once on launch and repeats share the per-target ice claim")
{
    BowPreparation pool;
    pool.barrage = {.attacks = 1, .repeats = 5, .duration = 5, .repeatMult = 0.55};
    pool.ice = {.attacks = 4, .duration = 20};
    POE_CHECK(!pool.Take(false, false).ice && pool.barrage.attacks == 1);
    auto use = pool.Take(true, false);
    POE_CHECK(use.repeats == 5 && use.ice && pool.ice.attacks == 3 && !pool.barrage.attacks);
    auto shot = GroundShot();
    shot.prepared = std::make_shared<BowUse>(std::move(use));
    auto repeat = RepeatedBowShot(shot, 100);
    POE_CHECK(repeat.repeatedShot && !repeat.repeats && repeat.cost.magicka == 0);
    POE_CHECK(!shot.prepared->Claim(0) && shot.prepared->Claim(7) && !repeat.prepared->Claim(7));
    POE_CHECK(repeat.prepared->Claim(8) && pool.Take(true, false).Claim(7));
    POE_CHECK(!pool.Take(true, true).ice && pool.ice.attacks == 2);
    pool.Advance(20);
    POE_CHECK(!pool.Take(true, false).ice);

    static int prepared;
    prepared = 0;
    const auto callback = +[](BowShotSnapshot& s) { ++prepared; s.gemStats->extraColdConversion = 1; return true; };
    BowShotState state;
    state.PublishResources(10, 10);
    const auto failed = state.Begin(shot, 0);
    POE_CHECK(!state.AttachArrow(failed, 0, {}, 0, nullptr, callback));
    state.FinishLaunch(failed);
    POE_CHECK(prepared == 0);
    const auto ok = state.Begin(shot, 0);
    POE_CHECK(state.AttachArrow(ok, 4, {}, 0, nullptr, callback));
    POE_CHECK(state.AttachArrow(ok, 5, {}, 0, nullptr, callback));
    const auto copy = state.Begin(repeat, 0);
    POE_CHECK(state.AttachArrow(copy, 6, {}, 0, nullptr, callback));
    POE_CHECK(prepared == 1 && state.FindShot(ok, 0)->gemStats->extraColdConversion == 1);
}

POE_TEST("Tornado uses the first segment intersection and cannot intercept its own children or chained arrows")
{
    const std::array<float, 3> from{}, to{100, 0, 0}, at{50, 0, 0};
    POE_CHECK_NEAR(TornadoEntry(from, to, at, 10).value(), 0.4, 1e-9);
    POE_CHECK(!TornadoEntry(from, from, at, 10) && !TornadoEntry(from, to, {-2, 0, 0}, 10));
    POE_CHECK(!TornadoEntry(from, to, {111, 0, 0}, 10) && !TornadoEntry(from, to, {50, 11, 0}, 10));
    POE_CHECK_NEAR(TornadoEntry(from, to, {50, 10, 0}, 10).value(), 0.5, 1e-9);
    const auto capture = +[](std::uint64_t, const BowShotSnapshot&, const BowArrowFlight&, const std::array<float, 3>&) { return true; };
    BowShotState state;
    state.PublishResources(100, 10);
    auto shot = GroundShot();
    auto id = state.Begin(shot, 0);
    POE_CHECK(state.AttachArrow(id, 10, {}, 0) && state.Intercept(10, 0, at, capture));
    POE_CHECK(!state.Intercept(10, 0, at, capture) && !state.TakeTerrainImpact(10, 0));
    POE_CHECK(state.TakeActorHit(10, 0, 1, false, true)->suppressed);
    POE_CHECK(state.AttachArrow(id, 11, {.kind = BowFlightKind::Chain}, 0) && !state.Intercept(11, 0, at, capture));
    shot.tornadoCopy = true;
    id = state.Begin(shot, 0);
    POE_CHECK(state.AttachArrow(id, 12, {}, 0) && !state.Intercept(12, 0, at, capture));
    state.Reset();
    POE_CHECK(!state.Intercept(10, 0, at, capture));
}

POE_TEST("Grenade charge refill is sequential and preserves fractional reload time")
{
    GrenadeCharges oil;
    POE_CHECK(oil.Available() && !oil.Spend(0) && oil.Spend(4));
    oil.Advance(1);
    POE_CHECK(oil.Spend(4) && oil.Spend(4) && !oil.Available() && !oil.Spend(4));
    oil.Advance(3);
    POE_CHECK(oil.Available() && oil.missing == 2 && oil.remaining == 4);
    oil.Advance(6.5);
    POE_CHECK(oil.missing == 1 && oil.remaining == 1.5);
    oil.Advance(80);
    POE_CHECK(!oil.missing && !oil.remaining);
    POE_CHECK(oil.SpendVolley(2, 4) == 2 && oil.SpendVolley(4, 4) == 1);
    POE_CHECK(!oil.Available() && !oil.SpendVolley(1, 4));
    oil.Advance(4);
    POE_CHECK(oil.SpendVolley(3, 4) == 1 && oil.remaining == 4);
}

POE_TEST("Projected Mirage needs a fresh sprint with the same equipped weapon and reserved skill")
{
    MirageTrigger trigger;
    const MirageStats link{6, 10, 0.7};
    POE_CHECK(!trigger.Step(1, 4, true, 0, link));
    POE_CHECK(!trigger.Step(1, 4, false, 1, link) && trigger.Step(1, 4, true, 1, link));
    POE_CHECK(trigger.remaining == 6 && trigger.cooldown == 10);
    POE_CHECK(!trigger.Step(1, 4, true, 2, link));
    POE_CHECK(!trigger.Step(1, 5, false, 1, link) && !trigger.remaining);
    POE_CHECK(!trigger.Step(1, 5, true, 1, link));
    POE_CHECK(!trigger.Step(0, 0, false, 7, link) && !trigger.Step(2, 5, true, 1, link));
    POE_CHECK(!trigger.Step(2, 5, false, 0, link) && trigger.Step(2, 5, true, 0, link));
    POE_CHECK(!trigger.Step(2, 5, true, 20, link) && !trigger.remaining);
}

POE_TEST("Sprinting away from any enemy keeps the mirage and its cooldown for the next fight")
{
    MirageTrigger trigger;
    const MirageStats link{6, 10, 0.7};
    POE_CHECK(!trigger.Step(1, 4, false, 0, link, false));
    POE_CHECK(!trigger.Step(1, 4, true, 0, link, false) && !trigger.cooldown && !trigger.remaining);
    POE_CHECK(!trigger.Step(1, 4, true, 1, link, true));  // 달리던 중에 적을 만난 것은 새 질주가 아니다
    POE_CHECK(!trigger.Step(1, 4, false, 0, link, false) && trigger.Step(1, 4, true, 0, link, true));
    POE_CHECK(trigger.cooldown == 10);
}

POE_TEST("A jump keeps the mirage standing and does not swallow the next sprint")
{
    MirageTrigger trigger;
    const MirageStats link{6, 10, 0.7};
    POE_CHECK(!trigger.Step(1, 4, false, 0, link) && trigger.Step(1, 4, true, 0, link));
    trigger.Wait(1, 4, true, 2);
    POE_CHECK(trigger.source == 1 && trigger.remaining == 4 && trigger.cooldown == 8);
    POE_CHECK(!trigger.Step(1, 4, true, 8, link) && !trigger.cooldown);  // 뛰어오른 채 이어진 질주는 새 질주가 아니다
    trigger.Wait(1, 4, false, 1);
    POE_CHECK(!trigger.Step(1, 4, false, 0, link) && trigger.Step(1, 4, true, 0, link));
    trigger.Wait(1, 5, false, 1);  // 공중에서 무기를 바꾸면 끝난다
    POE_CHECK(!trigger.remaining && trigger.cooldown == 9);
}

POE_TEST("Gas necrotic poison has one independent slot and never spreads")
{
    AilmentSystem ailments;
    const auto apply = [&](double base, double duration, bool gas) {
        return ailments.ApplyPoisonWithoutHitAt(1, base, duration, {}, 0, 0, false, 0, nullptr, false, gas);
    };
    POE_CHECK(apply(10, 3, false) && apply(100, 1, true) && apply(50, 3, true));
    POE_CHECK(ailments.GetState(1) && ailments.GetState(1)->activePoisonCount == 2);
    POE_CHECK(ailments.CapturePoisonsForSpread(1, 0, false).size() == 1);
    const auto k = ActiveRuleValues().poison.damagePercentPerMinute / 6000.0;
    POE_CHECK_NEAR(ailments.TickActorAt(1, 2, false).chaosPoeDamage, 170 * k, 1e-8);
    ailments.ClearAilment(1, AilmentKind::Poison);
    POE_CHECK(!ailments.GetState(1) || !ailments.GetState(1)->activePoisonCount);
    POE_CHECK(ailments.TickActorAt(1, 3, false).chaosPoeDamage == 0);
}

POE_TEST("Incendiary fragment count increases ignite duration, faster burning compresses the same total")
{
    AilmentSystem ailments;
    HitAilmentInput input;
    input.fireHitPoe = 100;
    input.skill.alwaysIgnite = true;
    POE_CHECK(ailments.ApplyHitAilmentsAt(1, input, 0, false).appliedIgnite);
    const auto first = *ailments.GetState(1);
    input.skill.igniteDurationMult = 1.6;
    input.skill.igniteDurationIncPct = 30;
    input.skill.igniteFasterMult = 3;
    POE_CHECK(ailments.ApplyHitAilmentsAt(2, input, 0, false).appliedIgnite);
    const auto second = *ailments.GetState(2);
    POE_CHECK_NEAR(second.igniteDps, first.igniteDps * 3, 1e-8);
    POE_CHECK_NEAR(second.igniteRemaining, first.igniteRemaining * 1.6 * 1.3 / 3, 1e-8);
}

POE_TEST("Only funded player grenades consume cooldowns, including concurrent launches")
{
    static GrenadeCharges charges;
    charges = {};
    const auto commit = +[](BowShotSnapshot& s) {
        const auto used = charges.SpendVolley(1u + s.supports.additionalProjectiles, 4);
        if (!used) return false;
        s.supports.additionalProjectiles = static_cast<std::uint8_t>(used - 1);
        return true;
    };
    auto shot = GroundShot();
    shot.input.gemId = "gem.OilGrenade";
    shot.gemStats->effect = BowGemEffect::OilGrenade;
    shot.supports.additionalProjectiles = 4;
    BowShotState state;
    state.PublishResources(100, 10);
    const auto failed = state.Begin(shot, 0);
    state.FinishLaunch(failed);
    POE_CHECK(state.TakeCommittedCost(nullptr, commit).magicka == 0 && !charges.missing);
    const auto poor = state.Begin(shot, 0);
    POE_CHECK(state.AttachArrow(poor, 1, {}, 0));
    state.PublishResources(1, 10);
    POE_CHECK(state.TakeCommittedCost(nullptr, commit).magicka == 0 && !charges.missing);
    state.PublishResources(100, 10);
    const auto first = state.Begin(shot, 0);
    const auto next = state.Begin(shot, 0);
    POE_CHECK(state.AttachArrow(next, 2, {}, 0) && state.AttachArrow(first, 3, {}, 0));
    POE_CHECK(state.TakeCommittedCost(nullptr, commit).magicka == 9 && charges.missing == 3);
    POE_CHECK(state.FindShot(first, 0)->supports.additionalProjectiles == 2 && !state.FindShot(next, 0));
    shot.repeatedShot = shot.mirage = true;
    const auto mirrored = state.Begin(shot, 0);
    POE_CHECK(state.AttachArrow(mirrored, 4, {}, 0));
    const auto mirroredCost = state.PayMirage(mirrored);
    POE_CHECK(mirroredCost && mirroredCost->magicka == 9 && state.FindShot(mirrored, 0));
    POE_CHECK(state.TakeCommittedCost(nullptr, commit).magicka == 0 && charges.missing == 3);
}

POE_TEST("Mirage must pay for its central projectile before any extra arrow, never falling back to native")
{
    auto stats = std::make_shared<StatSnapshot>();
    stats->gemGeneration = 1;
    stats->poe2Passives = true;
    BowShotState state;
    auto shot = GroundShot();
    shot.stats = stats;
    shot.cost = {9, 4};
    shot.repeatedShot = shot.mirage = true;
    shot.supports.additionalProjectiles = 2;
    state.PublishResources(20, 10);
    const auto failed = state.Begin(shot, 0);
    POE_CHECK(failed && !state.PayMirage(failed) && !state.AttachArrow(failed, 0, {}, 0));
    state.FinishLaunch(failed);
    POE_CHECK(state.AvailableResources().magicka == 20 && !state.FindShot(failed, 0));

    for (int i = 0; i < 3; ++i) {
        state.PublishResources(20, 10);
        const auto id = state.Begin(shot, 0);
        POE_CHECK(id && state.AttachArrow(id, 100, {}, 0));
        if (i < 2) {
            state.PublishResources(i == 0 ? 8 : 9, i == 1 ? 4 : 10);
            POE_CHECK(!state.PayMirage(id));
        } else {
            // An interrupted launch cannot be charged by a later player tick.
            POE_CHECK(state.TakeCommittedCost().magicka == 0);
        }
        POE_CHECK(!state.FindShot(id, 0) && !state.TracksArrow(100, 0));
        POE_CHECK(!state.AttachArrow(id, 101, {}, 0));
    }
    state.PublishResources(9, 5);
    shot.rain = std::make_shared<RainRelease>();
    const auto rain = state.Begin(shot, 0);
    POE_CHECK(rain && state.AttachArrow(rain, 100, {}, 0) && !shot.rain->paid);
    const auto payment = state.PayMirage(rain);
    POE_CHECK(payment && payment->magicka == 9 && payment->health == 4 && shot.rain->paid);
    POE_CHECK(!state.PayMirage(rain) && state.AvailableResources().magicka == 0);
    POE_CHECK(state.AvailableResources().health == 1 && state.TakeCommittedCost().magicka == 0);

    // The ordinary release still keeps the original engine arrow (decision 341).
    state.PublishResources(10, 10);
    shot.rain.reset();
    shot.mirage = shot.repeatedShot = false;
    const auto manual = state.Begin(shot, 0);
    POE_CHECK(manual && state.AttachArrow(manual, 102, {}, 0));
    state.PublishResources(0, 10);
    POE_CHECK(state.TakeCommittedCost().magicka == 0);
    const auto plain = state.FindShot(manual, 0);
    POE_CHECK(plain && plain->nativeShot && !plain->CanPrepare() && !plain->supports.additionalProjectiles);
}

POE_TEST("Bow preparations include bound and unbound basic arrows but exclude crossbows and repeats")
{
    static BowPreparation power;
    const auto prepare = +[](BowShotSnapshot& shot) { return shot.ApplyPrepared(power); };
    auto stats = std::make_shared<StatSnapshot>();
    stats->gemGeneration = 1;
    stats->poe2Passives = true;
    BowShotState state;
    for (bool bound : {false, true}) {
        power.barrage = {.attacks = 1, .repeats = 2, .duration = 5, .repeatMult = 0.55};
        power.ice = {.attacks = 4, .duration = 20, .convert = 1};
        const auto bolt = state.BeginNative(1, 2, stats, 0);
        POE_CHECK(state.AttachArrow(bolt, 70, {}, 0, nullptr, prepare));
        POE_CHECK(!state.FindShot(bolt, 0)->prepared && power.ice.attacks == 4 && power.barrage.attacks == 1);
        auto linked = GroundShot();
        linked.input.gemId = "attack:Bow";
        linked.cost = {};
        linked.stats = stats;
        linked.gemStats.reset();
        linked.releaseGeneration = 42;
        linked.releaseRun = 13;
        const auto id = bound ? state.Begin(linked, 0) : state.BeginNative(1, 2, stats, 0, false, true, 42, 13);
        POE_CHECK(id && state.FindShot(id, 0)->CanPrepare());
        POE_CHECK(state.AttachArrow(id, 71, {}, 0, nullptr, prepare));
        POE_CHECK(state.AttachArrow(id, 72, {}, 0, nullptr, prepare));
        const auto first = state.FindShot(id, 0);
        POE_CHECK(first && first->nativeShot != bound && !first->gemStats && first->prepared);
        POE_CHECK(first->releaseGeneration == 42 && first->releaseRun == 13);
        POE_CHECK(first->prepared->repeats == 2 && first->prepared->repeatMult == 0.55);
        POE_CHECK(first->WeaponPacket({}, 80).byType[static_cast<unsigned>(DamageType::Cold)].Average() == 80);
        auto repeat = RepeatedBowShot(*first, 100);
        POE_CHECK(!repeat.CanPrepare() && repeat.prepared == first->prepared && !repeat.cost.magicka);
        const auto extra = state.Begin(repeat, 0);
        POE_CHECK(extra && state.AttachArrow(extra, 73, {}, 0, nullptr, prepare));
        POE_CHECK(!power.barrage.attacks && power.ice.attacks == 3);
        linked.rain = std::make_shared<RainRelease>();
        POE_CHECK(!linked.CanPrepare());
        linked.rain.reset();
        linked.gemStats = BowGemStats{.effect = BowGemEffect::Hailstorm, .repeatable = true};
        POE_CHECK(!linked.CanPrepare());
        linked.gemStats = BowGemStats{.effect = BowGemEffect::OilGrenade, .repeatable = true};
        POE_CHECK(!linked.CanPrepare());
        state.Reset();
    }
}

POE_TEST("Changing world keeps charges and cooldown but requires a fresh mirage trigger")
{
    BowResources resources;
    resources.Enter({11, 7});
    POE_CHECK(resources.grenades[12].SpendVolley(3, 4) == 3);
    resources.power.ice.attacks = 2;
    resources.triggerCooldown = 0.4;
    resources.Enter({11, 7});
    POE_CHECK(!resources.grenades[12].Available() && resources.triggerCooldown == 0.4 && resources.power.ice.attacks == 2);
    resources.Enter({11, 8});
    POE_CHECK(resources.grenades.empty() && !resources.power.ice.attacks && !resources.triggerCooldown);
    POE_CHECK(resources.grenades[12].Spend(4));
    resources.Enter({12, 8});
    POE_CHECK(resources.grenades.empty());

    MirageTrigger clock;
    const MirageStats data{6, 10, 0.7};
    POE_CHECK(!clock.Step(1, 2, false, 1, data) && clock.Step(1, 2, true, 1, data));
    clock.LeaveWorld(true);
    POE_CHECK(!clock.remaining && clock.cooldown == 10 && !clock.source);
    POE_CHECK(!clock.Step(1, 2, true, 1, data) && clock.cooldown == 9);
    POE_CHECK(!clock.Step(1, 2, false, 1, data) && !clock.Step(1, 2, true, 1, data));
    clock.LeaveWorld(false);
    POE_CHECK(!clock.remaining && !clock.cooldown);
}

POE_TEST("Weapon granted crossbow shot can enter a tornado without a gem or stale item mods")
{
    auto stats = std::make_shared<StatSnapshot>();
    stats->gemGeneration = 1;
    stats->poe2Passives = true;
    auto& local = stats->weaponLocal[static_cast<std::size_t>(AttackHand::Main)];
    local.pierceBolt = local.aimedShot = local.blackfire = true;
    BowShotState state;
    const auto native = state.BeginNative(11, 12, stats, 0, false);
    const auto shot = state.FindShot(native, 0);
    POE_CHECK(shot && shot->nativeShot && !shot->input.slotIndex && !shot->gemStats && !shot->supports.pierceCount);
    POE_CHECK(!shot->weapon.aimedShot && !shot->weapon.blackfire && shot->cost.magicka == 0);
    POE_CHECK(state.AttachArrow(native, 13, {}, 0));
    const auto capture = +[](std::uint64_t, const BowShotSnapshot& s, const BowArrowFlight&,
        const std::array<float, 3>&) { return s.nativeShot; };
    POE_CHECK(state.Intercept(13, 0, {}, capture) && !state.Intercept(13, 0, {}, capture));
    POE_CHECK(state.TakeCommittedCost().magicka == 0);
    const auto mapped = state.FindShot(state.BeginNative(11, 12, stats, 0), 0);
    POE_CHECK(mapped && mapped->weapon.aimedShot && mapped->weapon.blackfire && mapped->supports.pierceCount == 1);
}

POE_TEST("Incendiary loads settle once after launch, not once per fragment or failed trigger")
{
    auto shot = GroundShot();
    shot.input.gemId = "gem.IncendiaryShot";
    shot.gemStats = BowGemStats{.effect = BowGemEffect::IncendiaryShot, .fragments = FragmentStats{}};
    shot.fragments = 10;
    shot.weapon.additionalBolts = 1;
    shot.weapon.reloadMs = 1000;
    shot.magazineWeapon = 41;
    BowShotState state;
    state.PublishResources(100, 20);
    bool pending{};
    POE_CHECK(!state.MagazineStatus(0, 42, 2, pending).capacity && !pending);
    POE_CHECK(state.MagazineStatus(41, 42, 2, pending).loaded == 2 && !pending);
    const auto failed = state.Begin(shot, 0);
    POE_CHECK(failed && !state.Begin(shot, 0));
    POE_CHECK(state.MagazineStatus(41, 42, 2, pending).loaded == 2 && pending);
    POE_CHECK(state.MagazineStatus(41, 99, 1, pending).loaded == 1 && !pending);
    state.FinishLaunch(failed);
    POE_CHECK(state.MagazineStatus(41, 42, 2, pending).loaded == 2 && !pending);
    const auto unpaid = state.Begin(shot, 0);
    POE_CHECK(unpaid && state.AttachArrow(unpaid, 8, {}, 0));
    POE_CHECK(state.TakeActorHit(8, 0, 29, false, true)->applyEffects);
    state.PublishResources(2, 20);
    POE_CHECK(state.TakeCommittedCost().magicka == 0 && !state.FindShot(unpaid, 0));
    state.PublishResources(100, 20);
    for (unsigned i = 0; i < 2; ++i) {
        const auto id = state.Begin(shot, 0);
        POE_CHECK(id && state.AttachArrow(id, 10 + i, {}, 0));
        POE_CHECK(state.AttachArrow(id, 20 + i, {}, 0));
        state.FinishLaunch(id);
        POE_CHECK(state.TakeCommittedCost().magicka == 9 && state.TakeCommittedCost().magicka == 0);
    }
    POE_CHECK(!state.Begin(shot, 0));
    auto clone = shot;
    clone.mirage = clone.repeatedShot = true;
    const auto mirrored = state.Begin(clone, 0);
    POE_CHECK(mirrored && state.AttachArrow(mirrored, 60, {}, 0));
    const auto debit = state.PayMirage(mirrored);
    POE_CHECK(debit && debit->magicka == 9 && state.TakeCommittedCost().magicka == 0);
    state.AdvanceReload(0.75);
    const auto loading = state.MagazineStatus(41, 42, 2, pending);
    POE_CHECK(loading.loaded == 0 && loading.reloadRemaining == 0.25 && !pending);
    POE_CHECK(state.MagazineStatus(42, 42, 2, pending).loaded == 2);
    POE_CHECK(state.MagazineStatus(41, 99, 2, pending).CanFire());
    POE_CHECK(!state.Begin(shot, 0));
    state.AdvanceReload(0.25);
    const auto fresh = state.Begin(shot, 1);
    POE_CHECK(fresh);
    state.Reset();
    state.PublishResources(100, 20);
    POE_CHECK(!state.FindShot(fresh, 1) && state.Begin(shot, 1));
}

POE_TEST("Incendiary cone uses just the terminal pellets, independent of collision order")
{
    auto shot = std::make_shared<BowShotSnapshot>();
    shot->gemStats = BowGemStats{.effect = BowGemEffect::IncendiaryShot, .fragments = FragmentStats{},
        .pelletDurationMore = 30, .pelletDurationInc = 15};
    for (const bool firstContinues : {false, true}) {
        FragmentMerge merge;
        BowArrowHit hit{.shotId = 10, .shot = shot, .flight = {}, .applyEffects = true};
        hit.flight.source.weaponDamage = 10;
        hit.flight.source.direction = {0, 1, 0};
        hit.flight.remainingChain = 1;
        hit.continued = firstContinues;
        merge.Add(hit, 1, true, 0);
        hit.continued = !firstContinues;
        merge.Add(hit, 1, true, 0.01);
        const auto due = merge.TakeDue(0.1);
        POE_CHECK(due.size() == 1);
        const auto& merged = due.front();
        POE_CHECK(merged.count == 2 && merged.damage == 20);
        POE_CHECK(merged.cone.count == 1 && merged.cone.damage == 10 && merged.cone.hitDamage == 10);
        POE_CHECK(merged.cone.x == 0 && merged.cone.y == 10);
        auto gem = *shot->gemStats;
        gem.SetPellets(merged.count, false);
        POE_CHECK(!gem.coneImpact && gem.effectAilments.igniteDurationIncPct == 30);
        POE_CHECK_NEAR(gem.effectAilments.igniteDurationMult, 1.6, 1e-8);
        gem.SetPellets(merged.cone.count, true);
        POE_CHECK(gem.coneImpact && gem.effectAilments.igniteDurationIncPct == 15);
        POE_CHECK_NEAR(gem.effectAilments.igniteDurationMult, 1.3, 1e-8);
    }
    POE_CHECK(ScatterFragment({0, 1, 0}, 1, 0, 9).x > ScatterFragment({0, 1, 0}, 1, 0).x);
    shot->mirage = true;
    shot->attackDamageMult = 0.35;
    shot->gemStats->attackDamageMult = 0.5;
    shot->gemStats->attackSpeedMult = 0.4;
    shot->gemStats->effect = BowGemEffect::Fragments;
    shot->gemStats->fragments->shatterDamageMult = 4;
    const auto shatter = FreezeShatterHit({.shotId = 11, .shot = shot, .flight = {}, .applyEffects = true});
    POE_CHECK_NEAR(shatter.shot->attackDamageMult, 2.8, 1e-8);
}

POE_TEST("Close Combat measures each hit and poison victim from the clone, even after the player moves")
{
    const std::array<float, 3> player{900, 0, 0}, archer{0, 0, 0};
    SupportDamage support;
    support.closeCombatPct = 30;
    const auto factor = [&](const std::array<float, 3>& target) {
        return support.CloseCombatMultiplier(CloseCombatDistanceMetres(support, player, target));
    };
    POE_CHECK_NEAR(factor({900, 0, 100}), 1.3, 1e-9);
    POE_CHECK_NEAR(factor({0, 0, 100}), 1.0, 1e-9);
    support.closeCombatOrigin = archer;
    POE_CHECK_NEAR(factor({900, 0, 100}), 1.0, 1e-9);
    POE_CHECK_NEAR(factor({0, 0, 100}), 1.3, 1e-9);
    POE_CHECK_NEAR(factor({135, 180, 0}), 1.15, 1e-9);
    POE_CHECK_NEAR(factor({0, 350, 0}), 1.0, 1e-9);
}

namespace
{
    void CheckBowSupportCosts(const DataPack& pack)
    {
        auto snapshot = std::make_unique<StatSnapshot>();
        snapshot->gemGeneration = 1;
        snapshot->poeMaxMana = snapshot->expectedPoeMana = snapshot->poeMaxLife = 100;
        const auto check = [&](const char* id, bool clone, const char* extra, double seconds,
                               double ordinaryFactor, double expected) {
            SkillSlot slot{.occupied = true, .gem = {.instanceId = 41, .gemId = id}};
            slot.gem.socketedGems.push_back({.instanceId = 42, .gemId = "sup.Efficiency2"});
            if (extra) slot.gem.socketedGems.push_back({.instanceId = 43, .gemId = extra});
            const auto aug = clone ? MirageAttackSupports(slot, pack, *snapshot, false) :
                ComputeNativeAttackAugment(slot, pack, 1, {}, nullptr, false);
            POE_CHECK(aug.supportRows.size() == slot.gem.socketedGems.size());
            POE_CHECK(std::ranges::all_of(aug.supportRows, &NativeSupportEvalRow::applied));
            POE_CHECK_NEAR(aug.costMult, ordinaryFactor, 1e-9);
            POE_CHECK_NEAR(aug.supportDamage.finalCostFactor, 0.6, 1e-9);
            const auto skill = ResolveBowGemStats(pack, id, 1).value();
            for (const bool life : {false, true}) {
                snapshot->bloodMagic = life;
                if (clone) POE_CHECK_NEAR(seconds, skill.MinimumDraw(), 1e-8);
                const auto cost = BowSkillResourceCost(skill, aug, *snapshot, 100, 100, clone ? skill.MinimumDraw() : seconds);
                POE_CHECK_NEAR(cost.magicka, life ? 0 : expected, 1e-9);
                POE_CHECK_NEAR(cost.health, life ? expected : 0, 1e-9);
            }
        };
        for (const bool clone : {false, true}) {
            check("gem.GasArrow", clone, nullptr, 1, 1, 6); // ceil(9 * 0.6)
            check("gem.GasArrow", clone, "sup.MagnifiedArea2", 1, 1.3, 7); // ceil(floor(9 * 1.3) * 0.6)
            check("gem.IncendiaryShot", clone, nullptr, 1, 1, 3);
            check("gem.HailstormRounds", clone, nullptr, 1, 1, 15);
            const double channel = clone ? 0.3 : 1.5;
            check("gem.Snipe", clone, nullptr, channel, 1, 316 * channel / 60); // ceil(526 * 0.6)
        }
        for (const auto* area : {"sup.MagnifiedArea1", "sup.MagnifiedArea2", "sup.ConcentratedArea"}) {
            SkillSlot snipe{.occupied = true, .gem = {.instanceId = 1, .gemId = "gem.Snipe"}};
            snipe.gem.socketedGems.push_back({.instanceId = 2, .gemId = area});
            const auto manual = ComputeNativeAttackAugment(snipe, pack);
            const auto clone = ComputeNativeAttackAugment(snipe, pack, 1, {}, nullptr, true);
            POE_CHECK(manual.supportRows.size() == 1 && manual.supportRows.front().applied && manual.areaMult != 1);
            POE_CHECK(clone.supportRows.size() == 1 && !clone.supportRows.front().applied);
            POE_CHECK(clone.costMult == 1 && clone.areaMult == 1 && clone.areaDamageMult == 1);
        }
    }
}

void CheckDevBowExpansion(const DataPack& pack)
{
    CheckBowSupportCosts(pack);
    POE_CHECK(PowerKindOf("gem.Barrage") == PowerKind::Barrage && PowerCostsMana(PowerKind::Barrage));
    POE_CHECK(PowerKindOf("gem.IceTippedArrows") == PowerKind::IceTippedArrows && PowerCostsMana(PowerKind::IceTippedArrows));
    for (const auto* id : {"gem.GasArrow", "gem.OilGrenade", "gem.TornadoShot", "gem.IncendiaryShot"}) {
        POE_CHECK(!ResolveBowGemStats(pack, id, 0) && !ResolveBowGemStats(pack, id, 21));
        POE_CHECK(pack.CanTriggerSocketSpell("gem.ProjectedMirage", id, 1));
        for (std::uint8_t level = 1; level <= 20; ++level) {
            const auto gem = ResolveBowGemStats(pack, id, level);
            POE_CHECK(gem && gem->manaCost > 0 && gem->DamageAtEngineSpeed() > 0 && gem->radiusSkyrim > 0);
            POE_CHECK(gem->UsesCrossbow() == pack.FiresBolts(id));
            POE_CHECK(BowGemUsesTerrainImpact(gem->effect) && (gem->field || gem->fragments));
        }
    }
    POE_CHECK(!pack.CanTriggerSocketSpell("gem.ProjectedMirage", "gem.Barrage", 1));
    POE_CHECK(!pack.CanTriggerSocketSpell("gem.ProjectedMirage", "gem.IceTippedArrows", 1));
    auto gas = ResolveBowGemStats(pack, "gem.GasArrow", 1).value();
    POE_CHECK(gas.repeatable && gas.radiusSkyrim == 180 && gas.field->duration == 4);
    POE_CHECK_NEAR(gas.attackDamageMult, 0.3, 1e-8);
    POE_CHECK_NEAR(gas.field->gasDamage, 1.6, 1e-8);
    POE_CHECK_NEAR(gas.field->explosionDamage, 1.8, 1e-8);
    POE_CHECK_NEAR(gas.field->RadiusFactor(2), 1.4, 1e-8);
    POE_CHECK_NEAR(gas.field->RadiusFactor(5), 1.8, 1e-8);
    const auto high = ResolveBowGemStats(pack, "gem.GasArrow", 20, {}, 20).value();
    POE_CHECK(high.radiusSkyrim == 220);
    POE_CHECK_NEAR(high.field->gasDamage, 7.79, 1e-8);
    POE_CHECK_NEAR(high.field->explosionDamage, 8.76, 1e-8);
    SkillLevelBonuses chaos;
    chaos.chaos = 20;
    POE_CHECK_NEAR(ResolveBowGemStats(pack, "gem.GasArrow", 20, chaos).value().field->gasDamage, 52.41, 1e-8);
    const auto oil = ResolveBowGemStats(pack, "gem.OilGrenade", 20, {}, 20).value();
    POE_CHECK(oil.UsesCrossbow() && oil.radiusSkyrim == 260 && oil.field->duration == 6 &&
        oil.field->fuse == 1.6 && oil.field->slow == 0.4 && oil.field->exposure == 30 && oil.field->igniteMult == 1.5);
    POE_CHECK_NEAR(oil.field->Recharge(), 4 / 1.2, 1e-8);
    POE_CHECK_NEAR(oil.field->Recharge(40), 4 / 1.6, 1e-8);
    const auto fire = ResolveBowGemStats(pack, "gem.IncendiaryShot", 1, {}, 20).value();
    POE_CHECK(fire.fragments && !fire.IsRain() && fire.count == 10 && fire.manaCost == 5 && fire.radiusSkyrim == 200);
    POE_CHECK(fire.pelletDurationInc == 15 && fire.pelletDurationMore == 30 && fire.effectAilments.igniteChanceMorePct == 300);
    POE_CHECK_NEAR(fire.attackDamageMult, 0.11, 1e-8);
    POE_CHECK(fire.fragments->yawDeviation == 9);
    const auto* fireSet = pack.FindGem("gem.IncendiaryShot", 1)->FindAdditionalEffect("IncendiaryShotPlayer")->FindStatSet(2);
    POE_CHECK(fireSet && fireSet->GetEffectiveStat(1, "consume_X_heat_on_skill_use") == 5 &&
        fireSet->GetEffectiveStat(1, "ignite_effect_+%_final_if_heat_is_consumed") == 100);
    POE_CHECK(!pack.FindGem("gem.PlayerDefaultCrossbow", 1));
    const auto packet = BowSecondaryHitPacket(fire, 100, {});
    POE_CHECK_NEAR(packet.byType[static_cast<unsigned>(DamageType::Fire)].Average(), 80, 1e-8);
    POE_CHECK_NEAR(packet.byType[static_cast<unsigned>(DamageType::Physical)].Average(), 20, 1e-8);
    const auto wind = ResolveBowGemStats(pack, "gem.TornadoShot", 20, {}, 20).value();
    POE_CHECK(wind.repeatable && wind.radiusSkyrim == 100 && wind.field->captureRadius == 300 &&
        wind.field->copies == 3 && wind.field->duration == 15 && wind.field->maxCaptures == 8 && wind.field->limit == 1);
    POE_CHECK_NEAR(wind.field->physicalPerSecond, 12522.0 / 60.0, 1e-8);
    POE_CHECK_NEAR(wind.field->copyMult, 0.74, 1e-8);

    GemInstance item{.instanceId = 1, .gemId = "gem.IceTippedArrows", .level = 20};
    const auto ice = ReadPreparedBow(pack, item, {}, 20).value();
    POE_CHECK(ice.duration == 20 && ice.attacks == 4 && ice.fragments == 5 && ice.detonation == 2.5 && ice.radius == 180);
    POE_CHECK_NEAR(ice.damage, 1.87, 1e-8);
    auto lightning = ResolveBowGemStats(pack, "gem.LightningArrow", 1).value();
    lightning.extraColdConversion = ice.convert;
    const auto cold = BowPrimaryAilmentPacket(lightning, 100, {});
    POE_CHECK_NEAR(cold.byType[static_cast<unsigned>(DamageType::Cold)].Average(), 100 * (1 - lightning.primaryElementFraction), 1e-8);
    POE_CHECK_NEAR(cold.byType[static_cast<unsigned>(DamageType::Lightning)].Average(), 100 * lightning.primaryElementFraction, 1e-8);
    POE_CHECK_NEAR(cold.TotalAverage(), 100, 1e-8);
    BowShotSnapshot prepared;
    prepared.gemStats = lightning;
    constexpr auto phys = static_cast<unsigned>(DamageType::Physical);
    constexpr auto frost = static_cast<unsigned>(DamageType::Cold);
    constexpr auto lightningType = static_cast<unsigned>(DamageType::Lightning);
    const auto hit = BowPrimaryHitPacket(cold, cold, prepared.WeaponPacket({}, 100));
    POE_CHECK_NEAR(hit.byType[phys].Average(), 100 * lightning.primaryElementFraction, 1e-8);
    POE_CHECK_NEAR(hit.byType[frost].Average(), cold.byType[frost].Average(), 1e-8);
    POE_CHECK_NEAR(hit.byType[lightningType].Average(), 0, 1e-8);
    POE_CHECK_NEAR(hit.TotalAverage(), 100, 1e-8);

    // A native cold component and the buff stay cold even when the gem also converts to cold.
    WeaponHitScale mixed;
    mixed.byType[frost] = 1;
    prepared.gemStats->effect = BowGemEffect::IceShards;
    prepared.gemStats->primaryElementFraction = 0.6;
    prepared.gemStats->extraColdConversion = 0.5;
    const auto base = BowPrimaryAilmentPacket(*prepared.gemStats, 200, {}, mixed);
    auto scaled = base;
    scaled.byType[frost] = {360, 360};
    const auto restored = BowPrimaryHitPacket(scaled, base, prepared.WeaponPacket(mixed, 200));
    POE_CHECK_NEAR(restored.byType[frost].Average(), 240, 1e-8);
    POE_CHECK_NEAR(restored.byType[phys].Average(), 140, 1e-8);
    POE_CHECK_NEAR(restored.TotalAverage(), scaled.TotalAverage(), 1e-8);
    prepared.supports.dealNoElemental = true;
    POE_CHECK(prepared.WeaponPacket({}, 100).byType[phys].Average() == 100);
    prepared.supports.dealNoElemental = false;
    prepared.gemStats->extraColdConversion = 0;
    const auto plain = BowPrimaryAilmentPacket(*prepared.gemStats, 100, {});
    POE_CHECK_NEAR(BowPrimaryHitPacket(plain, plain, prepared.WeaponPacket({}, 100)).byType[phys].Average(), 100, 1e-8);
    item.gemId = "gem.Barrage";
    const auto barrage = ReadPreparedBow(pack, item, {}, 20).value();
    POE_CHECK(barrage.duration == 5 && barrage.repeats == 2 && barrage.perFrenzy == 1);
    POE_CHECK_NEAR(barrage.repeatMult, 0.55, 1e-8);
    POE_CHECK_NEAR(barrage.Cooldown(2, 1), 4.1, 1e-8);
    POE_CHECK(barrage.Cooldown(2, 0.1) == 2 && barrage.Cooldown(2, 10) == 30);
    item.gemId = "gem.ProjectedMirage";
    const auto mirage = ReadMirageStats(pack, item, {}, 20).value();
    POE_CHECK(mirage.duration == 7 && mirage.cooldown == 10);
    POE_CHECK_NEAR(mirage.damageMult, 0.7, 1e-8);
    item.level = 0;
    POE_CHECK(!ReadMirageStats(pack, item, {}, 20));

    std::array<SkillSlot, kSkillSlotCount> slots{};
    slots[0] = {.occupied = true, .gem = {.instanceId = 1, .gemId = "gem.GasArrow"}};
    slots[1] = {.occupied = true, .gem = {.instanceId = 2, .gemId = "gem.TornadoShot"}};
    slots[2] = {.occupied = true, .gem = {.instanceId = 3, .gemId = "gem.IncendiaryShot"}};
    slots[3] = {.occupied = true, .gem = {.instanceId = 4, .gemId = "gem.OilGrenade"}};
    auto keys = MakeEmptyInputAssignments();
    const auto resolve = [&](bool bolt, bool sneak, const InputReadinessCheck& ready = {}) {
        return ResolveBowRelease(keys, slots, bolt, sneak, ready, pack);
    };
    POE_CHECK(resolve(false, false).slotIndex == 0 && resolve(false, true).slotIndex == 1);
    POE_CHECK(resolve(true, false).slotIndex == 2 && resolve(true, true).slotIndex == 3);
    const auto empty = [](const SkillSlot& slot) {
        return slot.gem.gemId == "gem.OilGrenade" ? InputReadiness::NotReady : InputReadiness::Ready;
    };
    POE_CHECK(resolve(true, true, empty).slotIndex == 2);
    slots[4] = {.occupied = true, .gem = {.instanceId = 5, .gemId = "gem.Snipe"}};
    POE_CHECK(resolve(false, true).slotIndex == 4);
    POE_CHECK(AssignInput(keys, slots, SkillInputSlot::BowRelease, 2, {}, &pack).ok);
    POE_CHECK(AssignInput(keys, slots, SkillInputSlot::BowRelease, 3, {}, &pack).ok);
    POE_CHECK(resolve(true, false).slotIndex == 3 && resolve(true, true).slotIndex == 2);
    POE_CHECK(AssignInput(keys, slots, SkillInputSlot::BowRelease, 2, {}, &pack).ok);
    const auto saved = keys;
    POE_CHECK(resolve(false, true).disabledReason == InputDisabledReason::WeaponMismatch);
    POE_CHECK(resolve(true, true).slotIndex == 3 && saved == keys);
    slots[0].gem.socketedGems.push_back({.instanceId = 6, .gemId = "sup.MagnifiedArea2"});
    slots[0].gem.socketedGems.push_back({.instanceId = 7, .gemId = "sup.Multishot1"});
    const auto supports = ComputeNativeAttackAugment(slots[0], pack, 1);
    POE_CHECK(supports.areaMult > 1 && supports.additionalProjectiles > 0);
}
