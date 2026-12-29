#include "test_harness.h"

#include "core/FragmentShot.h"

#include <cmath>
#include <limits>
#include <numbers>

using namespace SkyrimPoE::Core;

namespace
{
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

    std::shared_ptr<const BowShotSnapshot> FragmentationShot()
    {
        BowShotSnapshot shot{ .weaponId = 91, .ammoId = 92, .attackDamageMult = 0.5, .cost = { .magicka = 10.0 } };
        shot.gemStats = BowGemStats{ .effect = BowGemEffect::Fragments, .attackDamageMult = 0.5, .count = 10 };
        shot.gemStats->fragments = FragmentStats{ .pierce = 2, .speedVariation = 0.6, .shatterDamageMult = 4.0, .shatterRadiusSkyrim = 200.0 };
        shot.fragments = 10;
        return std::make_shared<const BowShotSnapshot>(std::move(shot));
    }

    Fragment Shoot(std::uint8_t pierce, double reach = 1000.0)
    {
        Fragment fragment{ .shotId = 1, .shot = FragmentationShot(), .at = { 0, 0, 60 }, .direction = { 0, 1, 0 }, .speed = 6000.0, .reach = reach };
        fragment.flight.remainingPierce = pierce;
        fragment.flight.source.weaponDamage = 40.0f;
        return fragment;
    }

    FragmentTarget Enemy(std::uint32_t id, double distance, double side = 0.0)
    {
        return { .id = id, .body = { { side, distance, 0 }, 24, 120 }, .hostile = true };
    }

    double NeverPierce() { return 100.0; }

    BowArrowHit HitOf(const Fragment& fragment, std::uint64_t shotId = 1)
    {
        return { .shotId = shotId, .shot = fragment.shot, .flight = fragment.flight, .applyEffects = true };
    }
}

POE_TEST("Fragments hit every body on their line in order even when one update carries them past all of them")
{
    // 뒤쪽 적을 먼저 넣어도 가까운 적부터 맞고, 관통 두 번이면 세 번째 적에서 멈춘다.
    const std::vector targets{ Enemy(4, 800), Enemy(2, 300), Enemy(1, 100), Enemy(3, 500), Enemy(9, 300, 90) };
    auto fragment = Shoot(2);
    std::vector<FragmentContact> contacts;
    POE_CHECK(!AdvanceFragment(fragment, 1.0, targets, NeverPierce, contacts));
    POE_CHECK(contacts.size() == 3);
    for (std::size_t i = 0; i < contacts.size(); ++i) {
        POE_CHECK(contacts[i].target == i + 1 && contacts[i].flight.piercedEnemies == i && !contacts[i].branch);
    }
    POE_CHECK_NEAR(contacts[2].flight.travel.Total(), 500.0, 1e-6);
}

POE_TEST("A fragment stops at the wall and counts each enemy once over many updates")
{
    const std::vector targets{ Enemy(1, 100), Enemy(2, 700) };
    auto fragment = Shoot(5, 400.0);
    std::vector<FragmentContact> contacts;
    int updates = 0;
    while (AdvanceFragment(fragment, 1.0 / 240.0, targets, NeverPierce, contacts)) POE_CHECK(++updates < 100);
    POE_CHECK(contacts.size() == 1 && contacts[0].target == 1);
    POE_CHECK_NEAR(fragment.at.y, 400.0, 1e-6);
    POE_CHECK(!AdvanceFragment(fragment, 1.0, targets, NeverPierce, contacts));
    auto still = Shoot(1);
    POE_CHECK(!AdvanceFragment(still, 0.0, targets, NeverPierce, contacts) && !AdvanceFragment(still, kNaN, targets, NeverPierce, contacts));
}

POE_TEST("Fragments pass bystanders unless the bolt was aimed at them")
{
    auto bystander = Enemy(1, 100);
    bystander.hostile = false;
    const std::vector targets{ bystander, Enemy(2, 300) };
    std::vector<FragmentContact> contacts;
    auto passing = Shoot(0);
    (void)AdvanceFragment(passing, 1.0, targets, NeverPierce, contacts);
    POE_CHECK(contacts.size() == 1 && contacts[0].target == 2);
    contacts.clear();
    auto aimed = Shoot(0);
    aimed.aimed = 1;
    (void)AdvanceFragment(aimed, 1.0, targets, NeverPierce, contacts);
    POE_CHECK(contacts.size() == 1 && contacts[0].target == 1);
}

POE_TEST("Fork and chain leave from the enemy that was hit and end the parent fragment")
{
    const std::vector targets{ Enemy(1, 100), Enemy(2, 300) };
    for (const bool fork : { true, false }) {
        auto fragment = Shoot(0);
        fragment.flight.canFork = fork;
        fragment.flight.remainingChain = 1;
        std::vector<FragmentContact> contacts;
        POE_CHECK(!AdvanceFragment(fragment, 1.0, targets, NeverPierce, contacts));
        POE_CHECK(contacts.size() == 1 && contacts[0].branch);
        POE_CHECK(contacts[0].branch->kind == (fork ? BowFlightKind::Fork : BowFlightKind::Chain));
        POE_CHECK(contacts[0].branch->alreadyHit == std::vector<std::uint32_t>{ 1 } && !contacts[0].flight.forked);
    }
}

POE_TEST("Fragments of one shot merge into a single hit per enemy inside the window")
{
    const auto fragment = Shoot(0);
    const auto hit = HitOf(fragment);
    const double one = BowRecordedDamage(hit, 1.0);
    POE_CHECK_NEAR(one, 20.0, 1e-9);
    FragmentMerge merge;
    for (int i = 0; i < 4; ++i) merge.Add(hit, 7, i == 3, 1.0 + i * 0.01);
    merge.Add(hit, 8, false, 1.0);
    merge.Add(HitOf(fragment, 2), 7, false, 1.0);
    POE_CHECK(merge.TakeDue(1.0 + FragmentMerge::kWindowSec * 0.5).empty());
    const auto due = merge.TakeDue(1.0 + FragmentMerge::kWindowSec * 1.5);
    POE_CHECK(due.size() == 3);
    const auto same = std::ranges::find_if(due, [](const auto& m) { return m.hit.shotId == 1 && m.target == 7; });
    POE_CHECK(same != due.end() && same->count == 4 && same->aimed);
    POE_CHECK_NEAR(same->damage, one * 4, 1e-9);
    POE_CHECK_NEAR(same->hitDamage, one * 4, 1e-9);
    POE_CHECK(merge.TakeDue(100.0).empty());

    // 창이 지난 뒤에 닿은 파편은 따로 맞는다.
    merge.Add(hit, 7, false, 2.0);
    merge.Add(hit, 7, false, 2.0 + FragmentMerge::kWindowSec * 1.5);
    POE_CHECK(merge.TakeDue(3.0).size() == 2);
    merge.Add(hit, 0, false, 4.0);
    auto empty = hit;
    empty.shot = nullptr;
    merge.Add(empty, 7, false, 4.0);
    POE_CHECK(merge.TakeDue(5.0).empty());
}

POE_TEST("Merged fragments report the enemies they pierced, weighted by the damage each one brings")
{
    auto shot = std::make_shared<BowShotSnapshot>(*FragmentationShot());
    shot->supports.afterChainDamageMult = 1.5;
    auto fresh = Shoot(2);
    fresh.shot = shot;
    auto pierced = fresh;
    pierced.flight.piercedEnemies = 2;
    FragmentMerge merge;
    merge.Add(HitOf(fresh), 7, false, 0.0);
    merge.Add(HitOf(pierced), 7, false, 0.0);
    merge.Add(HitOf(pierced), 8, false, 0.0);
    pierced.flight.kind = BowFlightKind::Chain;
    merge.Add(HitOf(fresh), 9, false, 0.0);
    merge.Add(HitOf(pierced), 9, false, 0.0);
    const auto due = merge.TakeDue(1.0);
    POE_CHECK(due.size() == 3);
    for (const auto& hit : due)
        POE_CHECK_NEAR(hit.piercedEnemies, hit.target == 7 ? 1.0 : hit.target == 8 ? 2.0 : 2.0 * 1.5 / 2.5, 1e-9);
}

POE_TEST("Merged damage keeps the after-chain bonus out of the ailment basis")
{
    auto shot = std::make_shared<BowShotSnapshot>(*FragmentationShot());
    shot->supports.afterChainDamageMult = 1.5;
    auto fragment = Shoot(0);
    fragment.shot = shot;
    fragment.flight.kind = BowFlightKind::Chain;
    FragmentMerge merge;
    merge.Add(HitOf(fragment), 7, false, 0.0);
    const auto due = merge.TakeDue(1.0);
    POE_CHECK(due.size() == 1 && due[0].damage > 0.0);
    POE_CHECK_NEAR(due[0].hitDamage, due[0].damage * 1.5, 1e-9);
}

POE_TEST("Fragment scatter keeps a unit direction inside three deviations")
{
    const auto straight = ScatterFragment({ 0, 1, 0 }, 0, 0);
    POE_CHECK_NEAR(straight.y, 1.0, 1e-9);
    for (const double normal : { -100.0, -1.0, 0.5, 2.0, 100.0, kNaN }) {
        const auto d = ScatterFragment({ 0.6, 0.8, 0 }, normal, normal);
        POE_CHECK_NEAR(std::hypot(d.x, d.y, d.z), 1.0, 1e-9);
        const double degrees = std::acos(std::clamp(d.x * 0.6 + d.y * 0.8, -1.0, 1.0)) * 180.0 / std::numbers::pi;
        POE_CHECK(degrees < 24.6 && std::abs(std::asin(d.z)) * 180.0 / std::numbers::pi < 4.6);
    }
}

POE_TEST("The freeze shatter uses its own multiplier and none of the projectile bonuses")
{
    auto fragment = Shoot(0);
    fragment.flight.forked = true;
    fragment.flight.piercedEnemies = 2;
    fragment.flight.kind = BowFlightKind::Chain;
    const auto hit = HitOf(fragment);
    const auto burst = FreezeShatterHit(hit);
    POE_CHECK(burst.shot->gemStats->effect == BowGemEffect::FreezeShatter && burst.shot->gemStats->radiusSkyrim == 200.0);
    POE_CHECK(burst.shot->gemStats->effectElementFraction == 1.0 && !burst.flight.forked && burst.flight.piercedEnemies == 0);
    POE_CHECK_NEAR(BowRecordedDamage(burst, 1.0) / BowRecordedDamage(HitOf(Shoot(0)), 1.0), 8.0, 1e-9);
    // 원래 발사의 기록은 바뀌지 않는다.
    POE_CHECK(hit.shot->gemStats->effect == BowGemEffect::Fragments && hit.shot->attackDamageMult == 0.5);
}

POE_TEST("Projectile range and repeated bow attacks change only what the item says")
{
    POE_CHECK(ArrowRange(0) == 0.0f && ArrowRange(kNaN) == 0.0f);
    POE_CHECK_NEAR(ArrowRange(-50), kArrowReach / 2, 1e-3);
    POE_CHECK(ArrowRange(-100) > 0.0f && ArrowRange(-500) == ArrowRange(-100));

    BowShotSnapshot shot = *FragmentationShot();
    shot.repeats = true;
    shot.criticalHit = { true, 2.0, {} };
    const auto again = RepeatedBowShot(shot, 100.0);
    POE_CHECK(!again.repeats && again.cost.magicka == 0.0 && again.cost.health == 0.0);
    POE_CHECK(again.fragments == shot.fragments && again.attackDamageMult == shot.attackDamageMult && !again.criticalHit.critical);
    POE_CHECK(shot.repeats && shot.cost.magicka == 10.0);
}

POE_TEST("A bow attack repeats at the rolled chance unless it cannot repeat or rains arrows")
{
    BowShotSnapshot shot = *FragmentationShot();
    for (const double chance : { 20.0, 25.0 }) {
        POE_CHECK(RepeatsBowAttack(shot, true, chance, 0.0) && RepeatsBowAttack(shot, true, chance, std::nextafter(chance, 0.0)));
        POE_CHECK(!RepeatsBowAttack(shot, true, chance, chance) && !RepeatsBowAttack(shot, true, chance, 99.999));
        POE_CHECK(!RepeatsBowAttack(shot, false, chance, 0.0));
        unsigned repeats = 0;
        for (unsigned i = 0; i < 1000; ++i) repeats += RepeatsBowAttack(shot, true, chance, i * 0.1);
        POE_CHECK(repeats == static_cast<unsigned>(chance * 10.0));
    }
    shot.rain = std::make_shared<RainRelease>();
    POE_CHECK(!RepeatsBowAttack(shot, true, 25.0, 0.0));
}
