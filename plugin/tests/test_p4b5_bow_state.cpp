#include "test_harness.h"

#include "core/BowShotState.h"
#include "core/BowEnchantmentHits.h"

#include <limits>

namespace
{
    using namespace SkyrimPoE::Core;

    BowShotSnapshot IceShot()
    {
        BowShotSnapshot shot{
            .input = { std::uint8_t{ 2 }, InputSource::Assigned, InputDisabledReason::None, "gem.IceShot", 735 },
            .level = 7, .weaponId = 91, .ammoId = 92, .attackDamageMult = 1.75, .cost = { .magicka = 10.0 }
        };
        shot.gemStats = BowGemStats{ .effect = BowGemEffect::IceShards };
        shot.supports.physicalDamageMult = 1.25;
        return shot;
    }
}

POE_TEST("1.0 Projectile travel survives forks and chains without counting engine samples twice")
{
    BowArrowFlight first;
    first.canFork = true;
    first.remainingChain = 1;
    first.FinishSegment({300, 0, 0}, 360.0);
    auto left = NextBowFlight(first, 7, 100.0);
    auto right = NextBowFlight(first, 7, 100.0);
    POE_CHECK(left && right && left->kind == BowFlightKind::Fork);
    left->travel.Relaunch(10.0);
    left->source.origin = {300, 10, 0};
    left->FinishSegment({300, 180, 0}, 140);
    POE_CHECK(left->travel.Total() == 540 && right->travel.Total() == 360);
    auto chain = NextBowFlight(*left, 8, 100.0);
    POE_CHECK(chain && chain->kind == BowFlightKind::Chain);
    chain->travel.Relaunch(0.0);
    chain->source.origin = {300, 180, 0};
    chain->FinishSegment({0, 0, 0}, 350);
    POE_CHECK(chain->travel.Total() == 890);
    POE_CHECK_NEAR(ProjectileHitFactor(ProjectileProximity::FarShot, chain->travel.Total()), 1.2, 1e-9);
    ProjectileTravel spark;
    spark.Advance(200, 150);
    spark.Advance(200, 420);
    spark.Advance(50, 420);
    spark.Relaunch(25);
    spark.Advance(50, -1);
    POE_CHECK(spark.Total() == 525.0);
}

POE_TEST("P4b5 missed and airborne arrows never claim a melee enchantment and crossbows keep the original path")
{
    using Status = BowEnchantmentHits::Status;
    BowEnchantmentHits hits;
    const auto apply = [](double, double) {};
    constexpr std::uint32_t bow = 3, crossbow = 7, enchant = 4, target = 10, other = 11;
    hits.Launch(1, SkyrimWeaponKind::Bow, bow, enchant, 0, 60.0, 25.0);
    hits.OtherWeaponHit(target);
    POE_CHECK(hits.Effect(target, 0, enchant, DamageType::Cold, 0, 0.01, apply).status == Status::Unrelated);

    hits.Launch(2, SkyrimWeaponKind::Crossbow, crossbow, enchant, 0, 60.0, 50.0);
    POE_CHECK(!hits.Contact(2, target, crossbow, enchant, 0, 0.02));
    POE_CHECK(!hits.Hit(2, target, crossbow, 0, 0.02, 13.0, {}));
    POE_CHECK(hits.Effect(target, crossbow, enchant, DamageType::Lightning, 0, 0.03, apply).status == Status::Unrelated);

    // 다중 사격에서 첫 화살만 맞았다. 날아가는 측면 화살, 다른 표적에 맞은 화살은 이 적중을 가로채지 않는다.
    hits.Launch(5, SkyrimWeaponKind::Bow, bow, enchant, 0, 60.0, 25.0);
    hits.Launch(6, SkyrimWeaponKind::Bow, bow, enchant, 0, 60.0, 25.0);
    POE_CHECK(hits.Contact(1, target, bow, enchant, 0, 0.04));
    POE_CHECK(hits.Hit(1, target, bow, 0, 0.04, 17.0, {}));
    POE_CHECK(hits.Contact(6, other, bow, enchant, 0, 0.05));
    const auto match = hits.Effect(target, 0, enchant, DamageType::Cold, 0, 0.06, apply);
    POE_CHECK(match.arrow == 1 && match.status == Status::Matched && match.delivery.weaponDamage == 17.0);
    // 같은 표적에 근접이나 석궁이 나중에 맞으면 효과가 무기를 생략해도 원래 경로가 그 적중을 받는다.
    hits.OtherWeaponHit(target);
    POE_CHECK(hits.Effect(target, 0, enchant, DamageType::Lightning, 0, 0.07, apply).status == Status::Unrelated);
    POE_CHECK(hits.Effect(other, 0, enchant, DamageType::Cold, 0, 0.07, apply).arrow == 6);
    hits.OtherWeaponHit(other);
    const auto prior = hits.Hit(6, other, bow, 0, 0.08, 23.0, {});
    POE_CHECK(prior && (*prior)[0].weaponDamage == 23.0);
    POE_CHECK(hits.Effect(other, 0, enchant, DamageType::Lightning, 0, 0.09, apply).status == Status::Unrelated);
}

POE_TEST("P4b5 bow enchantments use the latest matching contact even on the same tick and consume each element once")
{
    using Status = BowEnchantmentHits::Status;
    BowEnchantmentHits hits;
    const auto apply = [](double, double) {};
    constexpr std::uint32_t target = 10, weapon = 3, enchant = 4;
    constexpr std::uint64_t epoch = 12;
    hits.Launch(9, SkyrimWeaponKind::Bow, weapon, enchant, epoch, 60.0, 0.0);
    hits.Launch(1, SkyrimWeaponKind::Bow, weapon, enchant, epoch, 60.0, 30.0);
    POE_CHECK(hits.Contact(9, target, weapon, enchant, epoch, 1.0));
    POE_CHECK(hits.Contact(1, target, weapon, enchant, epoch, 1.0));
    POE_CHECK(hits.Hit(9, target, weapon, epoch, 1.0, 41.0, {}));
    POE_CHECK(hits.Effect(target, weapon + 1, enchant, DamageType::Lightning, epoch, 1.0, apply).status == Status::Unrelated);
    POE_CHECK(hits.Effect(target, weapon, enchant + 1, DamageType::Lightning, epoch, 1.0, apply).status == Status::Unrelated);
    POE_CHECK(hits.Effect(target, 0, enchant, DamageType::Lightning, epoch, 1.0, apply).status == Status::WaitingForHit);
    POE_CHECK(!hits.Hit(1, target + 1, weapon, epoch, 1.01, 99.0, {}));
    POE_CHECK(!hits.Hit(1, target, weapon, epoch + 1, 1.01, 99.0, {}));
    const auto delivery = hits.Hit(1, target, weapon, epoch, 1.01, 19.0, {.cold=true});
    POE_CHECK(delivery && (*delivery)[1].apply && (*delivery)[1].weaponDamage == 19.0 && (*delivery)[1].projectileChance == 30.0);
    POE_CHECK(hits.Effect(target, 0, enchant, DamageType::Cold, epoch, 1.02, apply).status == Status::Covered);
    POE_CHECK(hits.Effect(target, 0, enchant, DamageType::Lightning, epoch, 1.03, apply).status == Status::Duplicate);
    POE_CHECK(hits.Effect(target, 0, enchant, DamageType::Lightning, epoch, 1.0 + BowEnchantmentHits::kWindowSec + 0.01, apply).status == Status::Unrelated);
    hits.Expire(1.04, epoch + 1);
    POE_CHECK(hits.Effect(target, 0, enchant, DamageType::Cold, epoch, 1.04, apply).status == Status::Unrelated);
}

POE_TEST("P4b5 enchantment shock uses each arrow's projectile chance at release independently of slot assignment")
{
    BowEnchantmentHits hits;
    AilmentSystem ailments;
    constexpr std::uint32_t weapon = 3, enchant = 4;
    const auto shoot = [&](std::uint32_t arrow, double launchChance) {
        const auto target = arrow + 10;
        hits.Launch(arrow, SkyrimWeaponKind::Bow, weapon, enchant, 1, 60.0, launchChance);
        // 적중의 sourceRef가 C보다 먼저 온 경우도 이 대상에 실제로 맞은 증거가 된다.
        POE_CHECK(hits.Hit(arrow, target, weapon, 1, 1.0, 25.0, {}));
        POE_CHECK(hits.Contact(arrow, target, weapon, enchant, 1, 1.01));
        bool shocked{};
        const auto effect = hits.Effect(target, 0, enchant, DamageType::Lightning, 1, 1.02, [&](double damage, double chance) {
            HitAilmentInput input;
            input.skill = kWeaponElementModifiers;
            input.targetAilmentThresholdPoe = 100.0;
            input.lightningHitPoe = damage;
            input.ailmentChanceIncPct = chance;
            input.shockRoll01 = 0.30;  // 결정 400의 감전 확률 보정 후 18.75%, 발사 시 +100%면 37.5%
            shocked = ailments.ApplyHitAilmentsAt(target, input, 1.02, false).appliedShock;
        });
        POE_CHECK(effect.status == BowEnchantmentHits::Status::Matched);
        effect.delivery.apply(effect.delivery.weaponDamage, effect.delivery.projectileChance);
        return shocked;
    };
    POE_CHECK(!shoot(1, 0.0));
    POE_CHECK(shoot(2, 100.0));
}

POE_TEST("Bow feedback observes only attached arrows and real hits, not retries, predictions or blocked contacts")
{
    BowShotState state;
    BowShotSnapshot shot;
    shot.input = { std::uint8_t{ 3 }, InputSource::Default, InputDisabledReason::None, "attack:Bow", 31 };
    shot.weaponId = 101;
    shot.supports.additionalProjectiles = 2;
    shot.supports.supportRows = { { 0, "sup.Multishot1", true, {} }, { 1, "sup.Pierce1", true, {} } };
    const auto id = state.Begin(shot, 0.0);
    POE_CHECK(id && !state.LatestReport().shotId && !state.AttachArrow(id, 0, {}, 0.1));
    POE_CHECK(state.AttachArrow(id, 11, {}, 0.1));
    POE_CHECK(state.LatestReport().volleyPending);
    BowArrowFlight arrow;
    arrow.kind = BowFlightKind::Volley;
    POE_CHECK(state.AttachArrow(id, 12, arrow, 0.2));
    POE_CHECK(!state.AttachArrow(id, 12, arrow, 0.2) && !state.AttachArrow(id, 0, arrow, 0.2));
    state.FinishVolley(id, 0.2);
    auto report = state.LatestReport();
    POE_CHECK(report.primary == 1 && report.extra == 1 && report.plannedExtra == 2 && !report.volleyPending);
    POE_CHECK(report.multishot && report.pierce && report.slot == 3 && report.binding == 31);
    POE_CHECK(!state.TakeActorHit(11, 0.3, 400, false, true, true));
    POE_CHECK(state.InspectContact(12, 0.3, 401, false, false)->suppressed);
    POE_CHECK(state.LatestReport().hits == 0);
    POE_CHECK(state.TakeActorHit(11, 0.4, 400, false, true));
    POE_CHECK(!state.TakeActorHit(11, 0.4, 400, false, true));
    arrow.kind = BowFlightKind::Pierce;
    POE_CHECK(state.AttachArrow(id, 13, arrow, 0.5));
    arrow.retriedBody = true;
    POE_CHECK(state.AttachArrow(id, 14, arrow, 0.6));
    POE_CHECK(state.LatestReport().hits == 1 && state.LatestReport().pierces == 1);
    POE_CHECK(state.TakeCommittedCost().magicka == 0.0);
    shot.weaponId = 201;
    shot.input.instanceId = 32;
    shot.supports = {};
    const auto newer = state.Begin(shot, 0.7);
    POE_CHECK(state.AttachArrow(newer, 15, {}, 0.7));
    POE_CHECK(state.TakeActorHit(14, 0.8, 402, false, true));
    POE_CHECK(state.LatestReport(31).hits == 2 && state.LatestReport(31).pierce);
    POE_CHECK(state.LatestReport().shotId == newer && state.LatestReport().hits == 0 && !state.LatestReport().pierce);
    for (unsigned i = 0; i < 12; ++i) {
        const auto next = state.Begin(shot, 1.0);
        POE_CHECK(state.AttachArrow(next, 100 + i, {}, 1.0));
    }
    POE_CHECK(!state.LatestReport(31).shotId);
    state.Reset();
    POE_CHECK(!state.LatestReport().shotId && !state.AttachArrow(newer, 16, {}, 1.1));
}

POE_TEST("P4b5 bow overlapping releases reserve once, payment follows first successful launch")
{
    BowShotState state;
    state.PublishResources(20.0, 100.0);
    const auto first = state.Begin(IceShot(), 0.0);
    const auto second = state.Begin(IceShot(), 0.1);
    POE_CHECK(first && second && first != second);
    POE_CHECK(!state.Begin(IceShot(), 0.2));
    POE_CHECK(state.TakeCommittedCost().magicka == 0.0);
    POE_CHECK(!state.AttachArrow(first, 0, {}, 0.2));
    state.FinishLaunch(first);
    POE_CHECK(!state.FindShot(first, 0.2));
    POE_CHECK(!state.AttachArrow(first, 18, {}, 0.2));
    POE_CHECK(state.AvailableResources().magicka == 10.0);
    POE_CHECK(state.AttachArrow(second, 20, {}, 0.3));
    state.FinishLaunch(second);
    POE_CHECK(state.AttachArrow(second, 21, {}, 0.3));
    state.PublishResources(20.0, 100.0);
    const auto third = state.Begin(IceShot(), 0.4);
    POE_CHECK(third && !state.Begin(IceShot(), 0.4));
    POE_CHECK(state.TakeCommittedCost().magicka == 10.0);
    POE_CHECK(state.TakeCommittedCost().magicka == 0.0);
    POE_CHECK(state.AvailableResources().magicka == 0.0);
    state.PublishResources(10.0, 100.0);
    POE_CHECK(!state.Begin(IceShot(), 0.5));
    POE_CHECK(state.AttachArrow(third, 22, {}, 0.5));
    POE_CHECK(state.TakeCommittedCost().magicka == 10.0);
    POE_CHECK(state.AvailableResources().magicka == 0.0);
}

POE_TEST("P4b5 bow disabled inputs and resource failures fall through without spending")
{
    BowShotState state;
    state.PublishResources(9.0, 100.0);
    POE_CHECK(!state.Begin(IceShot(), 1.0));
    auto shot = IceShot();
    shot.cost.magicka = 0.0;
    for (const auto reason : { InputDisabledReason::WeaponMismatch, InputDisabledReason::RequirementNotMet,
                               InputDisabledReason::NotReady }) {
        shot.input.disabledReason = reason;
        POE_CHECK(!state.Begin(shot, 1.0));
    }
    shot.input.disabledReason = InputDisabledReason::None;
    shot.input.slotIndex.reset();
    POE_CHECK(!state.Begin(shot, 1.0));
    POE_CHECK(state.AvailableResources().magicka == 9.0 && !state.TakeActorHit(91, 1.0, 91, false, true));
    shot = IceShot();
    shot.cost.magicka = std::numeric_limits<double>::quiet_NaN();
    POE_CHECK(!state.Begin(shot, 1.0));
    shot.input.gemId = "attack:Bow";
    shot.cost.magicka = 0.0;
    state.PublishResources(0.0, 100.0);
    auto native = state.Begin(shot, 1.0);
    POE_CHECK(native && state.AttachArrow(native, 40, {}, 1.0));
    POE_CHECK(state.TakeCommittedCost().magicka == 0.0);
}

POE_TEST("P4b5 outside magicka spending cancels only unaffordable bow releases in fire order")
{
    BowShotState state;
    state.PublishResources(29.0, 100.0);
    auto skill = IceShot();
    skill.cost.magicka = 9.0;
    const auto first = state.Begin(skill, 0.0);
    skill.cost.magicka = 12.0;
    const auto second = state.Begin(skill, 0.1);
    skill.cost.magicka = 8.0;
    const auto third = state.Begin(skill, 0.2);
    POE_CHECK(first && second && third);
    // 작업 스레드 B의 복귀 순서는 A 발사 번호와 다를 수 있다.
    POE_CHECK(state.AttachArrow(second, 2, {}, 0.2) && state.AttachArrow(second, 22, {}, 0.2));
    POE_CHECK(state.AttachArrow(third, 3, {}, 0.2) && state.AttachArrow(first, 1, {}, 0.2));
    // 주 틱 전 별개 주문이 9 매지카를 썼다. 9 + 8만 완납, 가운데 12는 수금과 효과 모두 없음.
    state.PublishResources(20.0, 100.0);
    POE_CHECK(state.TakeCommittedCost().magicka == 17.0);
    POE_CHECK(state.AvailableResources().magicka == 3.0 && state.TakeCommittedCost().magicka == 0.0);
    POE_CHECK(state.TracksArrow(1, 0.3) && state.TracksArrow(3, 0.3));
    POE_CHECK(!state.FindShot(second, 0.3) && !state.TracksArrow(2, 0.3) && !state.TracksArrow(22, 0.3));
    POE_CHECK(!state.TakeActorHit(2, 0.3, 91, false, true) && !state.TakeTerrainImpact(22, 0.3));
    POE_CHECK(!state.AttachArrow(second, 23, {}, 0.3));

    // 이미 완납한 화살은 이후 잔액이 0이 되어도 계속 난다.
    state.PublishResources(0.0, 100.0);
    POE_CHECK(state.TakeCommittedCost().magicka == 0.0 && state.TakeActorHit(1, 0.4, 91, false, true) && state.TakeActorHit(3, 0.4, 91, false, true));
}

POE_TEST("P4b5 an earlier pending bow launch keeps priority until it succeeds or is cancelled")
{
    BowShotState state;
    state.PublishResources(20.0, 100.0);
    const auto pending = state.Begin(IceShot(), 0.0);
    const auto later = state.Begin(IceShot(), 0.1);
    POE_CHECK(pending && later && state.AttachArrow(later, 2, {}, 0.1));
    state.PublishResources(15.0, 100.0);
    POE_CHECK(state.TakeCommittedCost().magicka == 0.0 && state.AvailableResources().magicka == 5.0);
    POE_CHECK(state.FindShot(pending, 0.2) && !state.FindShot(later, 0.2));
    state.FinishLaunch(pending);
    POE_CHECK(state.AvailableResources().magicka == 15.0);
    const auto next = state.Begin(IceShot(), 0.3);
    POE_CHECK(state.AttachArrow(next, 2, {}, 0.3));
    state.PublishResources(5.0, 100.0);
    POE_CHECK(state.TakeCommittedCost().magicka == 0.0 && state.AvailableResources().magicka == 5.0);
    POE_CHECK(!state.TracksArrow(2, 0.4));
}

POE_TEST("P4b5 an enhanced hit before settlement keeps effects and pays remaining resources once")
{
    BowShotState state;
    auto gem = IceShot();
    gem.cost.health = 4.0;
    state.PublishResources(20.0, 10.0);
    const auto unhit = state.Begin(gem, 0.0);
    const auto applied = state.Begin(gem, 0.0);
    POE_CHECK(applied && unhit && state.AttachArrow(applied, 1, {}, 0.0) && state.AttachArrow(unhit, 2, {}, 0.0));
    POE_CHECK(state.TakeActorHit(1, 0.1, 42, false, true));
    state.PublishResources(7.0, 3.0);
    const auto debit = state.TakeCommittedCost();
    POE_CHECK(debit.magicka == 7.0 && debit.health == 2.0);
    POE_CHECK(state.AvailableResources().magicka == 0.0 && state.AvailableResources().health == 1.0);
    POE_CHECK(state.FindShot(applied, 0.2) && !state.FindShot(unhit, 0.2));
    POE_CHECK(!state.TakeActorHit(2, 0.2, 42, false, true) && !state.TakeActorHit(1, 0.2, 42, false, true));
    state.PublishResources(20.0, 10.0);
    POE_CHECK(state.TakeCommittedCost().magicka == 0.0 && state.TakeCommittedCost().health == 0.0);
    const auto pending = state.Begin(gem, 0.3);
    const auto fast = state.Begin(gem, 0.3);
    POE_CHECK(pending && fast && state.AttachArrow(fast, 3, {}, 0.3));
    POE_CHECK(state.TakeActorHit(3, 0.3, 42, false, true));
    state.PublishResources(11.0, 6.0);
    const auto next = state.TakeCommittedCost();
    POE_CHECK(next.magicka == 10.0 && next.health == 4.0 && !state.FindShot(pending, 0.3));
}

POE_TEST("P4b5 only lightning consumes a terrain impact before an actor hit")
{
    for (const auto id : { "attack:Bow", "gem.IceShot", "gem.PoisonBurstArrow", "gem.LightningArrow" }) {
        BowShotState state;
        state.PublishResources(20.0, 100.0);
        auto shot = IceShot();
        shot.input.gemId = id;
        const bool lightning = shot.input.gemId == "gem.LightningArrow";
        if (lightning) shot.gemStats->effect = BowGemEffect::LightningBeams;
        if (shot.input.gemId == "gem.PoisonBurstArrow") shot.gemStats->effect = BowGemEffect::PoisonBurst;
        if (shot.input.gemId == "attack:Bow") shot.gemStats.reset();
        const auto n = state.Begin(shot, 0.0);
        POE_CHECK(state.AttachArrow(n, 1, {}, 0.0));
        const auto terrain = state.TakeTerrainImpact(1, 0.0);
        POE_CHECK(static_cast<bool>(terrain) == lightning);
        POE_CHECK(!state.TakeTerrainImpact(1, 0.0));
        const auto actor = state.TakeActorHit(1, 0.0, 42, false, true);
        POE_CHECK(actor && actor->applyEffects != lightning);
        POE_CHECK(!state.TakeActorHit(1, 0.0, 42, false, true));
        if (lightning) {
            POE_CHECK(state.AttachArrow(n, 2, {.alreadyHit = {42}, .kind = BowFlightKind::Pierce}, 0.0));
            POE_CHECK(state.TakeTerrainImpact(2, 0.0));
            const auto contact = state.InspectContact(2, 0.0, 42, false, true);
            POE_CHECK(contact && contact->suppressed && !contact->retryPastActor);
            const auto duplicate = state.TakeActorHit(2, 0.0, 42, false, true);
            POE_CHECK(duplicate && duplicate->suppressed);
        }
    }
}

POE_TEST("P4b5 inadmissible secondary contacts cannot protect the cost or consume the next impact")
{
    BowShotState state;
    state.PublishResources(20.0, 100.0);
    const auto shot = state.Begin(IceShot(), 0.0);
    POE_CHECK(state.AttachArrow(shot, 1, { .alreadyHit = {42}, .kind = BowFlightKind::Pierce }, 0.0));
    POE_CHECK(!state.InspectContact(2, 0.0, 43, true, false));
    const auto observed = state.InspectContact(1, 0.0, 45, false, true);
    POE_CHECK(observed && !observed->applyEffects && !observed->suppressed && !observed->retryPastActor);
    for (auto contact : { state.TakeActorHit(1, 0.0, 42, false, true), state.TakeActorHit(1, 0.0, 43, true, false),
             state.TakeActorHit(1, 0.0, 44, false, false) }) {
        POE_CHECK(contact && !contact->applyEffects);
    }
    state.PublishResources(0.0, 100.0);
    POE_CHECK(state.TakeCommittedCost().magicka == 0.0 && !state.FindShot(shot, 0.0));
    POE_CHECK(!state.TakeActorHit(1, 0.0, 45, false, true));
}

POE_TEST("P4b5 requires all four bow hooks and accepts the shared magicka tolerance")
{
    for (unsigned mask = 0; mask < 16; ++mask) {
        POE_CHECK(BowHooksAvailable(mask & 1, mask & 2, mask & 4, mask & 8) == (mask == 15));
    }
    BowShotState state;
    state.PublishResources(9.9999995, 1.0);
    auto shot = IceShot();
    POE_CHECK(shot.cost.CanPayMagicka(9.9999995));
    const auto id = state.Begin(shot, 0.0);
    POE_CHECK(id && state.AttachArrow(id, 1, {}, 0.0));
    POE_CHECK(state.TakeCommittedCost().magicka == 9.9999995 && state.AvailableResources().magicka == 0.0);
}

POE_TEST("P4b5 each follow-up scales the first real engine HitData in either contact order")
{
    for (const auto kind : { BowFlightKind::Pierce, BowFlightKind::Fork, BowFlightKind::Chain }) {
        for (const bool engineFirst : {false, true}) {
            BowShotState state;
            state.PublishResources(10.0, 100.0);
            auto shot = IceShot();
            shot.supports.piercedEnemyDamageMult = 0.80;
            shot.supports.forkedDamageMult = 0.70;
            if (kind == BowFlightKind::Chain) shot.supports.hitDamageMult = 0.70;
            shot.criticalHit = {true, 1.5};
            const auto id = state.Begin(shot, 0.0);
            BowArrowFlight flight;
            flight.kind = kind;
            flight.piercedEnemies = kind == BowFlightKind::Pierce;
            flight.forked = kind == BowFlightKind::Fork;
            flight.source.weaponDamage = 40.0f;
            flight.power = 0.5f;
            flight.alreadyHit = {7};
            POE_CHECK(state.AttachArrow(id, 45, flight, 0.0));
            POE_CHECK(state.OwnsChild(id, 45, 0.1) && !state.OwnsChild(id + 1, 45, 0.1));
            const auto inspect = [&] {
                const auto contact = state.InspectContact(45, 0.1, 8, false, true);
                return contact && !contact->suppressed && !contact->applyEffects && !contact->retryPastActor;
            };
            if (!engineFirst) POE_CHECK(inspect());
            POE_CHECK(!state.TakeActorHit(45, 0.1, 8, false, true, true));
            const auto hit = state.TakeActorHit(45, 0.1, 8, false, true);
            POE_CHECK(hit && !hit->suppressed && hit->applyEffects);
            // 방어·막기·엔진 치명타가 반영된 HitData. 발사 시의 40 × 0.5로 대체하거나 젬 치명을 겹치지 않는다.
            constexpr double engineHit = 13.75;
            const auto critical = BowImpactCritical(*hit->shot, true);
            const double expected = engineHit * 1.75 * 1.25 * (kind == BowFlightKind::Pierce ? 0.8 : 0.7);
            POE_CHECK(critical.critical && critical.damageMult == 1.0);
            POE_CHECK_NEAR(engineHit * BowHitScale(*hit, critical.damageMult), expected, 1e-9);
            POE_CHECK(inspect() && !state.TakeActorHit(45, 0.2, 8, false, true));
            const auto oldTarget = state.TakeActorHit(45, 0.2, 7, false, true);
            POE_CHECK(oldTarget && oldTarget->suppressed && !oldTarget->applyEffects);
            state.PublishResources(3.0, 100.0);
            POE_CHECK(state.TakeCommittedCost().magicka == 3.0 && state.FindShot(id, 0.2));
        }
    }
}

POE_TEST("P4b5 a body retry retires its old handle and secondary protections use current hostility")
{
    BowShotState state;
    state.PublishResources(10.0, 100.0);
    const auto id = state.Begin(IceShot(), 0.0);
    BowArrowFlight flight;
    flight.kind = BowFlightKind::Pierce;
    flight.alreadyHit = {11};
    POE_CHECK(state.AttachArrow(id, 1, flight, 0.0));
    const auto repeatedHit = state.TakeActorHit(1, 0.1, 11, false, true);
    POE_CHECK(repeatedHit && repeatedHit->suppressed && !repeatedHit->retryPastActor);
    const auto body = state.InspectContact(1, 0.1, 11, false, true);
    POE_CHECK(body && body->suppressed && !body->applyEffects && body->retryPastActor);
    const auto repeatedContact = state.InspectContact(1, 0.2, 11, false, true);
    POE_CHECK(repeatedContact && repeatedContact->suppressed && !repeatedContact->retryPastActor);
    const auto retired = state.TakeActorHit(1, 0.2, 12, false, true);
    POE_CHECK(retired && retired->suppressed && !retired->applyEffects);
    const auto retry = RetryBowFlightPastActor(body->flight, 11);
    POE_CHECK(retry && state.AttachArrow(id, 2, *retry, 0.2));
    const auto blockedAgain = state.InspectContact(2, 0.2, 11, false, true);
    POE_CHECK(blockedAgain && blockedAgain->suppressed && !blockedAgain->retryPastActor);
    POE_CHECK(state.AttachArrow(id, 3, flight, 0.2));
    const auto observed = state.InspectContact(3, 0.2, 12, false, true);
    POE_CHECK(observed && !observed->suppressed && !observed->applyEffects);
    const auto bystander = state.TakeActorHit(3, 0.2, 12, false, false);
    POE_CHECK(bystander && bystander->suppressed && !bystander->applyEffects);
    const auto player = state.TakeActorHit(3, 0.2, 13, true, true, true);
    POE_CHECK(player && player->suppressed && !player->applyEffects);
    const auto neutralContact = state.InspectContact(3, 0.2, 12, false, false);
    POE_CHECK(neutralContact && neutralContact->suppressed && !neutralContact->retryPastActor);
    const auto hostileAfterContact = state.TakeActorHit(3, 0.2, 12, false, true);
    POE_CHECK(hostileAfterContact && hostileAfterContact->suppressed && !hostileAfterContact->applyEffects);
    state.PublishResources(0.0, 100.0);
    POE_CHECK(state.TakeCommittedCost().magicka == 0.0 && !state.FindShot(id, 0.3));

    for (const auto native : { BowFlightKind::Primary, BowFlightKind::Volley }) {
        state.PublishResources(10.0, 100.0);
        const auto shot = state.Begin(IceShot(), 0.4);
        POE_CHECK(state.AttachArrow(shot, 3, {.kind = native}, 0.4));
        POE_CHECK(!state.OwnsChild(shot, 3, 0.4));
        const auto nativeContact = state.InspectContact(3, 0.5, 12, false, true);
        POE_CHECK(nativeContact && !nativeContact->applyEffects && !nativeContact->suppressed);
        POE_CHECK(!state.TakeActorHit(3, 0.5, 12, false, true, true));
        const auto hit = state.TakeActorHit(3, 0.5, 12, false, true);
        POE_CHECK(hit && !hit->suppressed && hit->applyEffects);
        POE_CHECK(!state.TakeActorHit(3, 0.6, 12, false, true));
        state.Reset();
    }
}

POE_TEST("P4b5 bow freezes the launch snapshot and gives each arrow one hit and one effect")
{
    BowShotState state;
    state.PublishResources(30.0, 100.0);
    auto loadout = IceShot();
    loadout.criticalHit = { true, 1.5 };
    const auto id = state.Begin(loadout, 1.0);
    const auto firstShot = state.FindShot(id, 1.0);
    loadout.weaponId = 67;
    loadout.input = { std::uint8_t{ 1 }, InputSource::Assigned, InputDisabledReason::None, "attack:Bow", 123 };
    loadout.level = 1;
    loadout.supports.physicalDamageMult = 1.0;
    loadout.cost.magicka = 0.0;
    loadout.criticalHit = {};
    const auto laterShot = state.Begin(loadout, 2.0);
    POE_CHECK(laterShot != id);

    BowArrowFlight initial{ .power = 0.6f, .remainingChain = 1 };
    POE_CHECK(state.AttachArrow(id, 40, initial, 2.0));
    auto actor = state.TakeActorHit(40, 3.0, 91, false, true);
    POE_CHECK(actor && actor->applyEffects && actor->shot == firstShot && actor->shotId == id);
    POE_CHECK(actor->shot->level == 7 && actor->shot->weaponId == 91 && actor->shot->ammoId == 92);
    POE_CHECK(actor->shot->input.slotIndex == 2 && actor->shot->input.gemId == "gem.IceShot");
    POE_CHECK(actor->shot->input.instanceId == 735 && actor->shot->cost.magicka == 10.0);
    POE_CHECK(actor->shot->supports.physicalDamageMult == 1.25 && actor->shot->attackDamageMult == 1.75);
    POE_CHECK(actor->shot->criticalHit.critical && actor->shot->criticalHit.damageMult == 1.5);
    POE_CHECK(actor->flight.power == 0.6f && actor->flight.remainingChain == 1);
    POE_CHECK(!state.TakeActorHit(40, 3.0, 91, false, true) && !state.TakeTerrainImpact(40, 3.0) && state.TracksArrow(40, 3.0));
    POE_CHECK(!state.AttachArrow(id, 40, initial, 3.0) && !state.TakeActorHit(40, 3.0, 91, false, true));

    auto child = actor->flight;
    --child.remainingChain;
    child.alreadyHit.push_back(99);
    POE_CHECK(state.AttachArrow(id, 41, child, 4.0));
    POE_CHECK(!state.TakeTerrainImpact(41, 5.0));
    auto terrain = state.TakeActorHit(41, 5.0, 101, false, true);
    POE_CHECK(terrain && terrain->shot == firstShot && terrain->applyEffects);
    POE_CHECK(terrain->shot->criticalHit.critical && terrain->shot->criticalHit.damageMult == 1.5);
    POE_CHECK(terrain->flight.alreadyHit == child.alreadyHit && terrain->flight.remainingChain == 0);
    POE_CHECK(!state.TakeTerrainImpact(41, 5.0));
    actor = state.TakeActorHit(41, 5.0, 91, false, true);
    POE_CHECK(!actor);
    POE_CHECK(state.TakeCommittedCost().magicka == 10.0);
}

POE_TEST("P4b5 bow timeout, handle reuse and revert discard stale arrows and reservations")
{
    BowShotState state;
    state.PublishResources(30.0, 100.0);
    const auto old = state.Begin(IceShot(), 0.0);
    POE_CHECK(state.AttachArrow(old, 40, {}, 0.0));
    POE_CHECK(state.AttachArrow(old, 41, {}, 1.0));
    const auto previousEpoch = state.Epoch();
    state.ForgetUnbound(41, previousEpoch);
    POE_CHECK(!state.TakeActorHit(41, 2.0, 91, false, true));

    const auto unused = state.Begin(IceShot(), 0.0);
    const auto newer = state.Begin(IceShot(), 1.0);
    POE_CHECK(unused && newer && state.AttachArrow(newer, 40, {}, 2.0));
    auto hit = state.TakeActorHit(40, 2.0, 91, false, true);
    POE_CHECK(hit && hit->shotId == newer);
    const auto expires = BowShotState::kLifetimeSec;
    POE_CHECK(!state.FindShot(old, expires) && !state.AttachArrow(old, 42, {}, expires));
    state.Expire(expires);
    POE_CHECK(state.AvailableResources().magicka == 10.0 && state.FindShot(newer, expires));
    POE_CHECK(state.TakeCommittedCost().magicka == 20.0);

    state.Reset();
    POE_CHECK(!state.FindShot(newer, 0.0) && !state.TakeTerrainImpact(40, 0.0) && !state.TracksArrow(40, 0.0));
    POE_CHECK(!state.AvailableResources().magicka && !state.TakeCommittedCost().magicka);
    state.PublishResources(10.0, 100.0);
    const auto fresh = state.Begin(IceShot(), 0.0);
    POE_CHECK(fresh && fresh != old && state.AttachArrow(fresh, 40, {}, 0.0));
    POE_CHECK(!state.AttachArrow(old, 40, {}, 0.0));
    state.ForgetUnbound(40, previousEpoch);
    const auto newHit = state.TakeActorHit(40, 0.0, 91, false, true);
    POE_CHECK(newHit && newHit->shotId == fresh);
    state.Reset();
    POE_CHECK(!state.TakeCommittedCost().magicka);
}

POE_TEST("P4b5 bow cost uses attack efficiency, fixed changes, Skyrim pools and Blood Magic")
{
    BowGemStats gem{ .effect = BowGemEffect::IceShards, .manaCost = 12.0 };
    NativeAttackAugmentStats supports;
    supports.costMult = 1.25;
    StatSnapshot stats;
    stats.poe2Passives = true;
    stats.poeMaxMana = 150.0;
    stats.expectedPoeMana = 100.0;
    stats.poeMaxLife = 320.0;
    stats.flatManaCostDelta = -2.0;
    stats.passiveAilments.attackCostEfficiencyPct = 50.0;
    // 12 × 1.25 / 1.5 − 2 = 8 PoE 마나, 바닐라 최대 매지카 200에선 16.
    const auto standard = BowSkillResourceCost(gem, supports, stats, 200.0, 160.0);
    POE_CHECK_NEAR(standard.magicka, 16.0, 1e-9);
    POE_CHECK(standard.health == 0.0);
    stats.bloodMagic = true;
    stats.poeMaxMana = 0.0;
    const auto life = BowSkillResourceCost(gem, supports, stats, 200.0, 160.0);
    POE_CHECK(life.magicka == 0.0);
    POE_CHECK_NEAR(life.health, 5.0, 1e-9);
    POE_CHECK(!life.CanPayHealth(5.0) && life.CanPayHealth(6.0));
}
