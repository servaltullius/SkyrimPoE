#include "test_harness.h"

#include "core/BowShotState.h"
#include "core/GearCombat.h"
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

POE_TEST("Rain cannot consume Frenzy or start unpaid on a point-blank collision before settlement")
{
    for (bool terrain : {false, true}) {
        auto shot = IceShot();
        shot.input.gemId = "gem.RainOfArrows";
        shot.gemStats->effect = BowGemEffect::ArrowRain;
        shot.rain = std::make_shared<RainRelease>();
        BowShotState shots;
        shots.PublishResources(10, 100);
        const auto id = shots.Begin(shot, 0);
        POE_CHECK(id && shots.AttachArrow(id, 7, {}, 0));
        shots.FinishLaunch(id);
        const auto hit = terrain ? shots.TakeTerrainImpact(7, 0) : shots.TakeActorHit(7, 0, 42, false, true);
        POE_CHECK(hit && hit->applyEffects);
        shots.PublishResources(0, 1);
        std::vector<std::shared_ptr<const BowShotSnapshot>> paid;
        POE_CHECK(shots.TakeCommittedCost(&paid).magicka == 0);
        POE_CHECK(paid.empty() && !shots.FindShot(id, 0));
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

POE_TEST("1.0 bow chain support changes only the hit after a chain and never stacks across hops")
{
    const auto shot = std::make_shared<BowShotSnapshot>(IceShot());
    shot->supports.hitDamageMult = 0.90;
    shot->supports.piercedEnemyDamageMult = 0.80;
    shot->supports.forkedDamageMult = 0.75;
    shot->supports.afterChainDamageMult = 0.70;
    BowArrowFlight first{ .remainingPierce = 1, .remainingChain = 2, .canFork = true };
    const auto scale = shot->attackDamageMult * shot->supports.physicalDamageMult * shot->supports.hitDamageMult;
    const auto check = [&](const BowArrowFlight& flight, double basis, double hitMult) {
        const BowArrowHit hit{ .shot = shot, .flight = flight };
        POE_CHECK_NEAR(BowHitScale(hit, 1.0), basis, 1e-9);
        POE_CHECK_NEAR(BowAfterChainDamageMult(hit), hitMult, 1e-9);
    };
    check(first, scale, 1.0);
    auto volley = first;
    volley.kind = BowFlightKind::Volley;
    check(volley, scale, 1.0);
    const auto pierce = NextBowFlight(first, 7, 100.0);
    POE_CHECK(pierce && pierce->kind == BowFlightKind::Pierce);
    check(*pierce, scale * 0.80, 1.0);
    const auto fork = NextBowFlight(*pierce, 8, 100.0);
    POE_CHECK(fork && fork->kind == BowFlightKind::Fork);
    check(*fork, scale * 0.75, 1.0);
    const auto firstChain = NextBowFlight(*fork, 9, 100.0);
    POE_CHECK(firstChain && firstChain->kind == BowFlightKind::Chain);
    check(*firstChain, scale * 0.75, 0.70);
    const auto secondChain = NextBowFlight(*firstChain, 10, 100.0);
    POE_CHECK(secondChain && secondChain->kind == BowFlightKind::Chain);
    check(*secondChain, scale * 0.75, 0.70);
    const auto retry = RetryBowFlightPastActor(*secondChain, 10);
    POE_CHECK(retry);
    check(*retry, scale * 0.75, 0.70);

    // The legacy hit-wide value is independent of the new, neutral-by-default multiplier.
    shot->supports.hitDamageMult = 0.70;
    shot->supports.afterChainDamageMult = NativeAttackAugmentStats{}.afterChainDamageMult;
    const auto legacyScale = shot->attackDamageMult * shot->supports.physicalDamageMult * 0.70;
    check(first, legacyScale, 1.0);
    check(*secondChain, legacyScale * 0.75, 1.0);
}

POE_TEST("1.0 Lightning Arrow beam roots and later hops use the same non-stacking chain rule")
{
    const auto shot = std::make_shared<BowShotSnapshot>(IceShot());
    shot->gemStats->effect = BowGemEffect::LightningBeams;
    shot->supports.afterChainDamageMult = 0.70;
    BowArrowHit hit{ .shot = shot };
    POE_CHECK(BowAfterChainDamageMult(hit, 0) == 1.0);
    POE_CHECK_NEAR(BowAfterChainDamageMult(hit, 1), 0.70, 1e-9);
    POE_CHECK_NEAR(BowAfterChainDamageMult(hit, 4), 0.70, 1e-9);
    hit.flight.kind = BowFlightKind::Chain;
    POE_CHECK_NEAR(BowAfterChainDamageMult(hit, 0), 0.70, 1e-9);
    POE_CHECK_NEAR(BowAfterChainDamageMult(hit, 4), 0.70, 1e-9);
    shot->supports.afterChainDamageMult = NativeAttackAugmentStats{}.afterChainDamageMult;
    POE_CHECK(BowAfterChainDamageMult(hit, 4) == 1.0);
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

POE_TEST("An enchantment judges only the part of the hit the weapon mods have not judged")
{
    using Status = BowEnchantmentHits::Status;
    constexpr std::uint32_t target = 10, weapon = 3, enchant = 4;
    DamagePacket packet;
    packet.byType[static_cast<std::size_t>(DamageType::Physical)] = { 60, 60 };
    packet.byType[static_cast<std::size_t>(DamageType::Cold)] = { 20, 20 };
    packet.byType[static_cast<std::size_t>(DamageType::Fire)] = { 20, 20 };
    const auto share = WeaponAilmentElements::ShareOf(packet);
    POE_CHECK_NEAR(share.Left(DamageType::Cold), 0.8, 1e-9);
    POE_CHECK(share.Left(DamageType::Lightning) == 1.0 && !share.Includes(DamageType::Cold));
    POE_CHECK(WeaponAilmentElements::ShareOf({}).Left(DamageType::Cold) == 1.0);
    POE_CHECK(WeaponAilmentElements::FromHit(packet).Includes(DamageType::Cold));
    for (const bool effectFirst : { false, true }) {
        BowEnchantmentHits hits;
        double judged = 0.0;
        const auto apply = [&](double damage, double) { judged += damage; };
        hits.Launch(1, SkyrimWeaponKind::Bow, weapon, enchant, 1, 60.0, 0.0);
        POE_CHECK(hits.Contact(1, target, weapon, enchant, 1, 1.0));
        const auto run = [&](const BowEnchantmentHits::Delivery& delivery) {
            if (delivery.apply) delivery.apply(delivery.weaponDamage, delivery.projectileChance);
        };
        if (effectFirst) {
            POE_CHECK(hits.Effect(target, 0, enchant, DamageType::Cold, 1, 1.0, apply).status == Status::WaitingForHit);
            const auto late = hits.Hit(1, target, weapon, 1, 1.01, 50.0, share);
            POE_CHECK(late);
            for (const auto& delivery : *late) run(delivery);
        } else {
            POE_CHECK(hits.Hit(1, target, weapon, 1, 1.0, 50.0, share));
            run(hits.Effect(target, 0, enchant, DamageType::Cold, 1, 1.01, apply).delivery);
        }
        POE_CHECK_NEAR(judged, 40.0, 1e-9);
    }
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

POE_TEST("1.0 aimed bolts capture distance scaling without gaining pierce or bow supports")
{
    BowShotState state;
    auto stats = std::make_shared<StatSnapshot>();
    stats->gemGeneration = 1;
    stats->poe2Passives = true;
    stats->passiveAilments.bowExtraPierce = 3;
    stats->weaponLocal[static_cast<std::size_t>(AttackHand::Main)].aimedShot = true;
    const auto shot = state.FindShot(state.BeginNative(1, 2, stats, 0), 0);
    POE_CHECK(shot && shot->nativeShot && !shot->supports.pierceCount && !shot->input.slotIndex);
    POE_CHECK(ProjectileDistanceScale(350) == 0 && ProjectileDistanceScale(525) == 0.5);
    POE_CHECK(ProjectileDistanceScale(700) == 1 && ProjectileDistanceScale(900) == 1);
    POE_CHECK(!ProjectileDistanceScale(-1) && !ProjectileDistanceScale(std::numeric_limits<double>::infinity()));
}

POE_TEST("1.0 jagged ground ends at four seconds and never compounds its own slowdown")
{
    JaggedGroundTime ground;
    for (int i = 0; i < 39; ++i) POE_CHECK(ground.Advance(0.1));
    POE_CHECK(!ground.Advance(0.1));
    POE_CHECK(GroundSpeedDelta(0, 120, 0) == -48);
    POE_CHECK(GroundSpeedDelta(-36, 72, -48) == -48);
    POE_CHECK(GroundSpeedDelta(-95, 72, -48) == -95);
    POE_CHECK(GroundSpeedDelta(-120, 0, -120) == -120);
}

POE_TEST("1.0 reckoning caps at ten and is spent once even when a strike misses")
{
    Reckoning buff;
    buff.Gain(1, 7);
    buff.Gain(2, 7);
    POE_CHECK(buff.UseStrike(7) == 3 && buff.UseStrike(7) == 0);
    for (int i = 0; i < 13; ++i) buff.Gain(1, 7);
    POE_CHECK(buff.UseStrike(7) == 10);
    buff.Gain(1, 7);
    POE_CHECK(!buff.UseStrike(8));
    buff.Gain(2, 8);
    POE_CHECK(buff.UseStrike(8) == 2);
}

POE_TEST("1.0 attackStart converted into a power attack or cyclone returns unspent reckoning once")
{
    Reckoning buff;
    buff.Gain(2, 3);
    auto held = buff.UseStrike(3);
    buff.Gain(1, 3);
    buff.ConvertToPower(held, 3, 3);
    buff.ConvertToPower(held, 3, 3);
    POE_CHECK(!held && buff.UseStrike(3) == 3);
    held = 4;
    buff.ConvertToPower(held, 3, 4);
    POE_CHECK(!held && !buff.UseStrike(4));
}

POE_TEST("1.0 reckoning groups distinct spell effects but counts repeated hits and different enemies")
{
    IncomingSpellHits hits;
    POE_CHECK(hits.First(1, 2, 3, 1));
    POE_CHECK(!hits.First(1, 2, 4, 1.01));
    POE_CHECK(hits.First(1, 2, 3, 1.02));
    POE_CHECK(hits.First(2, 2, 4, 1.03));
    POE_CHECK(hits.First(1, 2, 4, 1.25));
}

POE_TEST("1.0 bolt pierces one target without bow input, supports, cost or bow report")
{
    BowShotState state;
    auto stats = std::make_shared<StatSnapshot>();
    stats->gemGeneration = 1;
    auto& local = stats->weaponLocal[static_cast<std::size_t>(AttackHand::Main)];
    local.pierceBolt = true;
    POE_CHECK(!state.BeginNative(1, 2, stats, 0));
    stats->poe2Passives = true;
    stats->passiveAilments.bowExtraPierce = 4;
    stats->passiveAilments.bowExtraArrowChancePct = 100;
    POE_CHECK(!state.BeginNative(0, 2, stats, 0) && !state.BeginNative(1, 0, stats, 0));
    local.pierceBolt = false;
    const auto plain = state.FindShot(state.BeginNative(1, 2, stats, 0), 0);
    POE_CHECK(plain && plain->nativeShot && !plain->supports.pierceCount && !plain->supports.additionalProjectiles);
    local.pierceBolt = true;
    const auto id = state.BeginNative(1, 2, stats, 0);
    const auto shot = state.FindShot(id, 0);
    POE_CHECK(shot && shot->nativeShot && !shot->input.slotIndex && !shot->gemStats && !state.Begin(*shot, 0));
    POE_CHECK(shot->supports.pierceCount == 1 && !shot->supports.additionalProjectiles &&
        !shot->supports.chainCount && !shot->supports.pierceChancePct && !shot->supports.forkEnabled);
    BowArrowFlight flight;
    flight.remainingPierce = shot->supports.pierceCount;
    POE_CHECK(state.AttachArrow(id, 11, flight, 0));
    state.FinishLaunch(id);
    POE_CHECK(!state.TakeActorHit(11, 0.1, 41, false, true, true));
    const auto first = state.TakeActorHit(11, 0.1, 41, false, true);
    POE_CHECK(first && first->applyEffects && !state.TakeActorHit(11, 0.1, 41, false, true));
    const auto next = NextBowFlight(first->flight, 41, 0);
    POE_CHECK(next && !next->remainingPierce && state.AttachArrow(id, 12, *next, 0.2));
    POE_CHECK(state.AttachArrow(id, 13, *next, 0.2));
    POE_CHECK(state.InspectContact(13, 0.21, 42, false, true, false)->suppressed);
    POE_CHECK(state.TakeActorHit(13, 0.22, 42, false, true, true)->suppressed);
    POE_CHECK(state.TakeActorHit(13, 0.23, 42, false, true)->suppressed);
    POE_CHECK(state.AttachArrow(id, 14, *next, 0.2));
    const auto repeated = state.InspectContact(14, 0.24, 41, false, true, false);
    POE_CHECK(repeated && repeated->suppressed && repeated->retryPastActor);
    POE_CHECK(!state.InspectContact(12, 0.25, 42, false, true, true)->suppressed);
    const auto second = state.TakeActorHit(12, 0.3, 42, false, true);
    POE_CHECK(second && !second->suppressed && !NextBowFlight(second->flight, 42, 0));
    const auto cost = state.TakeCommittedCost();
    POE_CHECK(!cost.health && !cost.magicka && !state.LatestReport().shotId);
    state.Reset();
    POE_CHECK(!state.FindShot(id, 0.4));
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

POE_TEST("A gem arrow that cannot be paid for flies on as a plain arrow with its weapon's mods")
{
    auto stats = std::make_shared<StatSnapshot>();
    stats->gemGeneration = 1;
    stats->poe2Passives = true;
    WeaponLocalStats bow;
    bow.hit.byType[0] = 2.0;
    auto skill = IceShot();
    skill.stats = stats;
    skill.weapon = bow;
    skill.weaponHit = bow.hit;
    skill.cost.magicka = 12.0;
    skill.supports.additionalProjectiles = 2;
    for (const bool cancel : { false, true }) {
        BowShotState state;
        state.PublishResources(20.0, 100.0);
        const auto id = state.Begin(skill, 0.0);
        BowArrowFlight flight;
        flight.remainingPierce = flight.remainingChain = 2;
        flight.pierceChancePct = 50.0;
        flight.canFork = true;
        POE_CHECK(id && state.AttachArrow(id, 1, flight, 0.0) && state.AttachArrow(id, 2, flight, 0.0));
        if (cancel) state.CancelUnpaid(id);
        else state.PublishResources(5.0, 100.0);  // 쏜 뒤에 다른 주문이 매지카를 썼다
        POE_CHECK(state.TakeCommittedCost().magicka == 0.0);
        const auto shot = state.FindShot(id, 0.1);
        POE_CHECK(shot && shot->nativeShot && !shot->gemStats && !shot->supports.additionalProjectiles);
        const auto hit = state.TakeActorHit(1, 0.1, 91, false, true);
        POE_CHECK(hit && hit->flight.remainingPierce == 0 && hit->flight.remainingChain == 0 &&
            hit->flight.pierceChancePct == 0.0 && !hit->flight.canFork);
        POE_CHECK_NEAR(hit->shot->weaponHit.Damage(), 2.0, 1e-9);
        POE_CHECK(!state.TakeTerrainImpact(2, 0.1));
        // 뒤에 매지카가 차도 그 발사의 비용을 다시 받지 않는다.
        state.PublishResources(100.0, 100.0);
        POE_CHECK(state.TakeCommittedCost().magicka == 0.0);
    }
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

#include "core/CrossbowMagazine.h"

POE_TEST("1.0 crossbow additional bolt extends one magazine and depletion starts automatic reload")
{
    CrossbowMagazine magazine;
    POE_CHECK(magazine.Select(10, 21, 2, 1, 1.0));
    POE_CHECK(magazine.Current().capacity == 3 && magazine.Current().loaded == 3);
    POE_CHECK(magazine.Fire() && magazine.Fire());
    POE_CHECK(magazine.Current().loaded == 1 && magazine.Current().CanFire());
    POE_CHECK(magazine.Fire());
    POE_CHECK(magazine.Current().loaded == 0 && magazine.Current().reloadRemaining == 1.0);
    magazine.Advance(0.75);
    POE_CHECK(!magazine.Fire() && !magazine.Reload());
    magazine.Advance(0.25);
    POE_CHECK(magazine.Current().loaded == 3 && magazine.Current().CanFire());

    POE_CHECK(magazine.Select(10, 21, 2, 0, 1.0));
    POE_CHECK(magazine.Current().capacity == 2 && magazine.Current().loaded == 2);
    POE_CHECK(magazine.Select(10, 21, 2, 1, 1.0));
    POE_CHECK(magazine.Current().capacity == 3 && magazine.Current().loaded == 2);
    POE_CHECK(magazine.Reload());
    magazine.Advance(1.0);
    POE_CHECK(magazine.Current().loaded == 3);
}

POE_TEST("1.0 crossbow manual reload blocks firing and repeated input keeps the existing deadline")
{
    CrossbowMagazine magazine;
    POE_CHECK(magazine.Select(10, 21, 3, 0, 2.0));
    POE_CHECK(!magazine.Reload() && magazine.Fire() && magazine.Reload());
    magazine.Advance(0.5);
    POE_CHECK(magazine.Current().loaded == 2 && !magazine.Current().CanFire());
    POE_CHECK(!magazine.Reload() && !magazine.Fire());
    POE_CHECK(magazine.Select(10, 21, 3, 0, 1.0));
    POE_CHECK(magazine.Current().reloadRemaining == 1.5);
    magazine.Advance(1.5);
    POE_CHECK(magazine.Current().loaded == 3 && magazine.Current().CanFire());

    POE_CHECK(magazine.Fire() && magazine.Reload());
    POE_CHECK(magazine.Current().reloadRemaining == 1.0);
}

POE_TEST("1.0 crossbow inactive ammunition refills after one uninterrupted reload time")
{
    CrossbowMagazine magazine;
    POE_CHECK(magazine.Select(10, 21, 3, 0, 2.0));
    POE_CHECK(magazine.Fire());
    POE_CHECK(magazine.Select(10, 22, 1, 1, 1.0));
    POE_CHECK(magazine.Fire());
    magazine.Advance(1.0);
    POE_CHECK(magazine.Select(10, 21, 3, 0, 2.0));
    POE_CHECK(magazine.Current().loaded == 2 && magazine.Current().CanFire());
    POE_CHECK(magazine.Select(10, 22, 1, 1, 1.0));
    POE_CHECK(magazine.Current().loaded == 1);
    magazine.Advance(1.0);
    POE_CHECK(magazine.Select(10, 21, 3, 0, 2.0));
    POE_CHECK(magazine.Current().loaded == 2);
    magazine.Advance(1.0);
    POE_CHECK(magazine.Select(10, 22, 1, 1, 1.0));
    POE_CHECK(magazine.Current().loaded == 2 && magazine.Fire() && magazine.Fire());
    magazine.Advance(2.0);
    POE_CHECK(magazine.Select(10, 21, 3, 0, 2.0));
    POE_CHECK(magazine.Current().loaded == 3);
}

POE_TEST("1.0 crossbow weapon identities, deactivation and reset isolate ammunition")
{
    CrossbowMagazine magazine;
    POE_CHECK(!magazine.Fire() && !magazine.Reload());
    POE_CHECK(!magazine.Select(0, 21, 1, 1, 1.0));
    POE_CHECK(!magazine.Select(10, 0, 1, 1, 1.0));
    POE_CHECK(!magazine.Select(10, 21, 0, 1, 1.0));
    POE_CHECK(!magazine.Select(10, 21, std::numeric_limits<std::uint32_t>::max(), 1, 1.0));
    POE_CHECK(!magazine.Select(10, 21, 1, 1, std::numeric_limits<double>::infinity()));
    POE_CHECK(magazine.Select(10, 21, 1, 1, 2.0) && magazine.Fire() && magazine.Fire());
    POE_CHECK(!magazine.Select(11, 21, 1, 0, -1.0));
    POE_CHECK(magazine.Current().capacity == 2 && magazine.Current().reloadRemaining == 2.0);
    POE_CHECK(magazine.Select(11, 21, 1, 0, 2.0));
    POE_CHECK(magazine.Current().loaded == 1 && magazine.Current().capacity == 1);
    magazine.Advance(std::numeric_limits<double>::quiet_NaN());
    magazine.Advance(-2.0);
    POE_CHECK(magazine.Select(10, 21, 1, 1, 2.0));
    POE_CHECK(!magazine.Current().CanFire() && magazine.Current().reloadRemaining == 2.0);
    magazine.Deactivate();
    POE_CHECK(!magazine.Current().CanFire() && !magazine.Fire() && !magazine.Reload());
    magazine.Advance(2.0);
    POE_CHECK(magazine.Select(10, 21, 1, 1, 2.0));
    POE_CHECK(magazine.Current().loaded == 2 && magazine.Fire());
    magazine.Reset();
    POE_CHECK(magazine.Current().capacity == 0 && !magazine.Fire());
    POE_CHECK(magazine.Select(10, 21, 1, 1, 2.0));
    POE_CHECK(magazine.Current().loaded == 2 && magazine.Current().CanFire());
}

#include "core/HailReserve.h"
#include "core/ArrowRain.h"

POE_TEST("Hailstorm banks only whole bolts and spends a confirmed release once")
{
    HailReserve bank;
    HailSource src{11, 3, 4, 8, {12, 7}, 51, 600};
    bank.Advance(src, 0.239);
    POE_CHECK(!bank.Available(src) && !bank.Reserve(1));
    bank.Advance(src, 0.001);
    POE_CHECK(bank.Reserve(2) == 1 && !bank.Reserve(3));
    bank.Settle(false);
    POE_CHECK(bank.Ready() == 1);
    bank.Advance(src, 0.12);
    POE_CHECK(bank.Reserve(4) == 1);
    bank.Settle(true);
    bank.Settle(true);
    POE_CHECK(!bank.Ready());
    bank.Advance(src, 0.12);
    POE_CHECK(bank.Ready() == 1);
    bank.Advance(src, 100);
    POE_CHECK(bank.Ready() == 51 && bank.Reserve(5) == 51);
    bank.Settle(false);
    src.capacity = 50;
    bank.Advance(src, 0);
    POE_CHECK(bank.Ready() == 50);
    src.capacity = 49;
    POE_CHECK(bank.Available(src) && bank.Reserve(8) == 49);
    src.capacity = 52;
    src.reloadMs = 800;
    POE_CHECK(src.SameOrigin(bank.Source()) && !bank.Available(src));
    bank.Settle(true);
    bank.Advance(src, 0.32);
    POE_CHECK(bank.Ready() == 1 && bank.Reserve(9) == 1);
    ++src.key.uniqueId;
    bank.Advance(src, 0);
    POE_CHECK(!bank.Ready() && !bank.Pending());
    bank.Advance(src, 10);
    ++src.gem;
    bank.Advance(src, 0);
    POE_CHECK(!bank.Ready());
    bank.Advance(src, 10);
    ++src.generation;
    bank.Advance(src, 0);
    POE_CHECK(!bank.Ready());
}

POE_TEST("Hailstorm consumes all stored bolts and spreads outward without normal projectile cap")
{
    for (auto ms : {600u, 800u, 1000u}) {
        HailReserve bank;
        HailSource src{74, 5, 1, 17, {}, 50, ms};
        bank.Advance(src, ms / 2500.0 * 50);
        POE_CHECK(bank.Ready() == 50);
        const auto plan = MakeHailPlan({0, 0}, bank.Reserve(2), 1, 1);
        POE_CHECK(plan && plan->arrowCount == 51 && plan->minimumTargetHitIntervalSec == 0.2);
        const auto first = plan->ImpactAt(0, 0.9, 0);
        const auto last = plan->ImpactAt(50, 0, 0);
        POE_CHECK(first && first->position.x == 0 && first->offsetSec == 0.3);
        POE_CHECK(last && last->position.x == plan->rainRadiusSkyrim);
        POE_CHECK_NEAR(last->offsetSec, 5.3, 1e-8);
        POE_CHECK(!plan->ImpactAt(51, 0, 0));
        POE_CHECK(plan->fallSec > 0.0 && plan->fallSec <= plan->firstImpactDelaySec);
        bank.Settle(true);
        POE_CHECK(!bank.Ready());
    }
    POE_CHECK(!MakeHailPlan({}, 0, 1, 1));
}
