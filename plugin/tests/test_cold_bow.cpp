#include "test_harness.h"

#include "core/BowShotState.h"
#include "core/ColdBow.h"
#include "core/PowerSkills.h"
#include "core/StatEngine.h"

#include <limits>

using namespace SkyrimPoE::Core;

namespace
{
    constexpr SnipeStats kTiming{0.3, 0.3, {4.0, 250.0, 0.0}, {4.8, 300.0, 1.0}};
    constexpr FreezingMarkSkill kCold{8, 10, 30, 25};
    constexpr double kInvalid = std::numeric_limits<double>::quiet_NaN();

    BowShotSnapshot Snipe(bool perfect = true)
    {
        BowShotSnapshot shot;
        shot.input = {0, InputSource::Assigned, InputDisabledReason::None, "gem.Snipe", 7};
        shot.weaponId = 12;
        shot.ammoId = 13;
        shot.gemStats = BowGemStats{.effect = BowGemEffect::Snipe, .snipe = kTiming, .manaPerMinute = 526};
        shot.perfectSnipe = perfect;
        shot.cost = {9, 0};
        return shot;
    }
}

POE_TEST("Cold bow: the two marks share capacity and consume only on their own trigger")
{
    BowMarks marks;
    POE_CHECK(marks.Apply(3, 8, 20, 2));
    POE_CHECK(marks.Apply(4, 8, 0, 2, kCold));
    POE_CHECK(marks.CritBonusPct(4) == 0 && marks.CritBonusPct(3) == 20);
    POE_CHECK(!marks.ConsumeCrit(4) && !marks.ConsumeFreeze(3, {}));
    const auto hit = marks.BeforeFreeze(4);
    POE_CHECK(hit.serial && hit.morePct == 25);
    POE_CHECK_NEAR(hit.CombinedMore(50), 87.5, 1e-9);
    POE_CHECK(marks.ConsumeFreeze(4, hit) && !marks.ConsumeFreeze(4, hit));
    POE_CHECK(marks.ColdGainPct() == 30 && marks.All().size() == 1);
    POE_CHECK(marks.ConsumeCrit(3) && !marks.ConsumeCrit(3));
    POE_CHECK(marks.Apply(4, 8, 0, 2, kCold) && marks.ColdGainPct() == 30);
    POE_CHECK(!marks.ConsumeFreeze(4, hit));
    POE_CHECK(!marks.Apply(5, kInvalid, 20, 2) && marks.ColdGainPct() == 30);
    POE_CHECK(marks.Apply(5, 8, 20, 2) && marks.ColdGainPct() == 0);
    POE_CHECK(marks.Apply(6, 8, 20, 2) && !marks.BeforeFreeze(4).serial);
    POE_CHECK(marks.All().size() == 2 && marks.All().front().actor == 5);
    POE_CHECK(marks.Apply(5, 8, 0, 1, kCold) && !marks.ConsumeCrit(5) && !marks.ConsumeCrit(6));
    POE_CHECK(marks.Apply(5, 8, 25, 1) && !marks.BeforeFreeze(5).serial && marks.ConsumeCrit(5));
}

POE_TEST("Cold bow: timed mark, dead target, replacement and buff expiration are independent")
{
    BowMarks marks;
    POE_CHECK(marks.Apply(1, 8, 0, 1, kCold));
    const auto stale = marks.BeforeFreeze(1);
    marks.Advance(8);
    POE_CHECK(!marks.ConsumeFreeze(1, stale) && marks.ColdGainPct() == 0);
    POE_CHECK(marks.Apply(1, 8, 0, 1, kCold));
    marks.Remove(1);
    POE_CHECK(!marks.BeforeFreeze(1).serial);
    POE_CHECK(marks.Apply(1, 8, 0, 1, kCold));
    marks.Advance(7);
    POE_CHECK(marks.ConsumeFreeze(1, marks.BeforeFreeze(1)));
    marks.Remove(1);
    marks.Advance(9.5);
    POE_CHECK(marks.ColdGainPct() == 30);
    marks.Advance(0.5);
    POE_CHECK(marks.ColdGainPct() == 0);
    POE_CHECK(marks.Apply(1, 8, 0, 1, kCold));
    POE_CHECK(marks.ConsumeFreeze(1, marks.BeforeFreeze(1)));
    POE_CHECK(marks.Apply(2, 8, 0, 1, kCold) && marks.ColdGainPct() == 0);
}

POE_TEST("Cold bow: full draw opens once, pauses do not advance, cancellation and world changes discard it")
{
    using P = SnipeDraw::Phase;
    SnipeDraw draw;
    const auto start = [&] {
        POE_CHECK(!draw.Observe(P::Drawing, 12, 3, 1.0));
        POE_CHECK(!draw.Observe(P::Drawing, 12, 3, 1.2));
        POE_CHECK(draw.Observe(P::Full, 12, 3, 1.8));
        POE_CHECK(!draw.Observe(P::Full, 12, 3, 1.8));
    };
    start();
    POE_CHECK(!draw.Observe(P::Releasing, 12, 3, 2.099));
    POE_CHECK(!draw.Observe(P::Releasing, 12, 3, 2.12));
    const auto release = draw.Release(12, 3, 2.15);
    POE_CHECK(release.Perfect(kTiming));
    POE_CHECK_NEAR(release.drawnSec, 1.099, 1e-9);
    POE_CHECK(!draw.Release(12, 3, 2.15).Perfect(kTiming));
    start();
    POE_CHECK(!draw.Release(12, 3, 2.1).Perfect(kTiming));
    start();
    POE_CHECK(!draw.Release(12, 4, 1.81).Perfect(kTiming));
    start();
    POE_CHECK(!draw.Release(11, 3, 1.81).Perfect(kTiming));
    start();
    POE_CHECK(!draw.Observe(P::Idle, 0, 3, 1.81));
    POE_CHECK(!draw.Release(12, 3, 1.82).Perfect(kTiming));
    draw.Observe(P::Drawing, 12, 3, 0);
    draw.Observe(P::Full, 12, 3, 0.25);
    POE_CHECK(!draw.Release(12, 3, 0.299).Perfect(kTiming));
    draw.Observe(P::Drawing, 12, 3, 0);
    POE_CHECK(!draw.Release(12, 3, 0.8).Perfect(kTiming));
    POE_CHECK(!(SnipeRelease{1, kInvalid, true}.Perfect(kTiming)));
}

POE_TEST("Cold bow: only confirmed shots pay and empower once, only a direct first impact consumes Freeze")
{
    static unsigned calls;
    calls = 0;
    const auto take = [] { ++calls; return WarcryEmpowerment{0, 15}; };
    BowShotState shots;
    shots.PublishResources(8, 100);
    POE_CHECK(!shots.Begin(Snipe(), 0));
    shots.PublishResources(100, 100);
    const auto cancelled = shots.Begin(Snipe(), 0);
    POE_CHECK(cancelled && !shots.AttachArrow(cancelled, 0, {}, 0, take));
    shots.FinishLaunch(cancelled);
    POE_CHECK(shots.TakeCommittedCost().magicka == 0 && calls == 0);
    const auto id = shots.Begin(Snipe(), 0);
    POE_CHECK(shots.AttachArrow(id, 1, {}, 0, take));
    POE_CHECK(!shots.AttachArrow(id, 1, {}, 0, take));
    POE_CHECK(shots.AttachArrow(id, 2, {.kind = BowFlightKind::Volley}, 0, take));
    POE_CHECK(shots.AttachArrow(id, 3, {.kind = BowFlightKind::Volley}, 0, take));
    POE_CHECK(calls == 1 && shots.TakeCommittedCost().magicka == 9 && shots.TakeCommittedCost().magicka == 0);
    POE_CHECK(!shots.TakeActorHit(1, 1, 20, false, true, true));
    const auto contact = shots.InspectContact(1, 1, 20, false, true, true);
    POE_CHECK(contact && !contact->applyEffects && !contact->canConsumeFreeze);
    const auto direct = shots.TakeActorHit(1, 1, 20, false, true);
    POE_CHECK(direct && direct->canConsumeFreeze && direct->shot->empowerment && direct->shot->empowerment->chaosPct == 15);
    POE_CHECK(!shots.TakeActorHit(1, 1, 20, false, true) && !shots.TakeTerrainImpact(1, 1));
    const auto other = shots.TakeActorHit(2, 1, 20, false, true);
    POE_CHECK(other && other->applyEffects && !other->canConsumeFreeze);
    const auto ground = shots.TakeTerrainImpact(3, 1);
    POE_CHECK(ground && ground->applyEffects && !ground->canConsumeFreeze && !shots.TakeTerrainImpact(3, 1));
    const auto delayed = shots.TakeActorHit(3, 1, 21, false, true);
    POE_CHECK(delayed && !delayed->applyEffects && !delayed->canConsumeFreeze);
    const auto repeat = shots.Begin(RepeatedBowShot(*direct->shot, 1.0), 1);
    POE_CHECK(shots.AttachArrow(repeat, 4, {}, 1, take) && calls == 1);
    POE_CHECK(shots.TakeCommittedCost().magicka == 0 && shots.FindShot(repeat, 1)->empowerment->chaosPct == 15);
    shots.Reset();
    POE_CHECK(!shots.TakeActorHit(4, 1, 20, false, true) && !shots.FindShot(id, 1));
}

POE_TEST("Cold bow: imperfect hits do not explode, terrain and frozen explosions each scale once")
{
    BowShotState shots;
    shots.PublishResources(100, 100);
    auto id = shots.Begin(Snipe(false), 0);
    POE_CHECK(shots.AttachArrow(id, 1, {}, 0));
    POE_CHECK(!shots.TakeTerrainImpact(1, 0));
    const auto early = shots.TakeActorHit(1, 0, 8, false, true);
    POE_CHECK(early && !early->canConsumeFreeze && !PlanSnipeExplosion(*early, 10, 1));
    auto shot = Snipe();
    shot.supports.areaDamageMult = 1.5;
    id = shots.Begin(shot, 0);
    POE_CHECK(shots.AttachArrow(id, 2, {}, 0));
    auto hit = shots.TakeActorHit(2, 0, 8, false, true);
    POE_CHECK(hit && hit->canConsumeFreeze);
    const auto plain = PlanSnipeExplosion(*hit, 10, 1.2);
    POE_CHECK(plain && plain->damage == 60 && plain->radiusSkyrim == 300 && plain->coldFraction == 0);
    hit->consumedFreeze = true;
    const auto icy = PlanSnipeExplosion(*hit, 10, 1.2);
    POE_CHECK(icy && icy->damage == 72 && icy->radiusSkyrim == 360 && icy->coldFraction == 1);
    auto gem = *shot.gemStats;
    gem.effectElementFraction = icy->coldFraction;
    POE_CHECK(BowSecondaryHitPacket(gem, 72, {}).byType[static_cast<std::size_t>(DamageType::Cold)].Average() == 72);
    POE_CHECK(BowSecondaryHitPacket(gem, 72, {.dealNoElemental = true}).TotalAverage() == 0);
    POE_CHECK(!PlanSnipeExplosion(*hit, kInvalid, 1) && !PlanSnipeExplosion(*hit, 10, 0));
}

POE_TEST("Cold bow: channel rate uses per-minute rounding, support speed, flat cost and channel efficiency")
{
    auto stats = std::make_unique<StatSnapshot>();
    stats->poeMaxMana = stats->expectedPoeMana = 100;
    const auto gem = *Snipe().gemStats;
    POE_CHECK_NEAR(BowSkillResourceCost(gem, {}, *stats, 100, 100, 1.5).magicka, 526 * 1.5 / 60, 1e-9);
    stats->flatManaCostDelta = -1;
    stats->passiveAilments.guardNodes.channelManaEfficiencyPct = 25;
    const NativeAttackAugmentStats aug{.attackSpeedMult = 1.2, .costMult = 1.25};
    POE_CHECK_NEAR(BowSkillResourceCost(gem, aug, *stats, 100, 100, 2).magicka, (657 / 1.25 - 60) * 2.4 / 60, 1e-9);
    stats->passiveAilments.channellingSpeedIncPct = 50;
    POE_CHECK_NEAR(BowSkillResourceCost(gem, aug, *stats, 100, 100, 2).magicka, (657 / 1.25 - 60) * 3.6 / 60, 1e-9);
    stats->bloodMagic = true;
    stats->poeMaxLife = 100;
    const auto cost = BowSkillResourceCost(gem, {}, *stats, 100, 100, 1);
    POE_CHECK(cost.magicka == 0 && cost.health > 0);
}

// 두 1.0.1 검증 경로에서 실제로 읽은 개발판 팩을 넘긴다. 일반 회귀 팩에는 두 젬이 없다.
void CheckDevColdBow(const DataPack& pack)
{
    POE_CHECK(PowerKindOf("gem.FreezingMark") == PowerKind::FreezingMark && PowerCostsMana(PowerKind::FreezingMark));
    POE_CHECK(!ReadFreezingMarkSkill(pack, 0) && !ReadFreezingMarkSkill(pack, 21));
    POE_CHECK(!ResolveBowGemStats(pack, "gem.Snipe", 0) && !ResolveBowGemStats(pack, "gem.Snipe", 21));
    const auto mark = ReadFreezingMarkSkill(pack, 1);
    POE_CHECK(mark && mark->durationSec == 8 && mark->buffDurationSec == 10 &&
        mark->gainColdPct == 30 && mark->freezeMorePct == 25);
    POE_CHECK(ReadFreezingMarkSkill(pack, 20, {}, 20).value().freezeMorePct == 55);
    SkillLevelBonuses cold;
    cold.cold = 20;
    POE_CHECK(ReadFreezingMarkSkill(pack, 20, cold).value().freezeMorePct == 45);
    for (std::uint8_t level = 1; level <= 20; ++level) {
        const auto snipe = ResolveBowGemStats(pack, "gem.Snipe", level);
        POE_CHECK(snipe && snipe->effect == BowGemEffect::Snipe && snipe->snipe &&
            snipe->primaryAilments.neverFreeze && !snipe->effectAilments.neverFreeze &&
            !snipe->UsesCrossbow() && !snipe->IsRain() && snipe->snipe->minimumSec == 0.3 &&
            snipe->snipe->windowSec == 0.3 && snipe->snipe->frozen.attackDamageMult > snipe->snipe->normal.attackDamageMult);
        POE_CHECK_NEAR(snipe->attackSpeedMult, 0.45, 1e-9);
    }
    const auto first = ResolveBowGemStats(pack, "gem.Snipe", 1).value();
    const auto high = ResolveBowGemStats(pack, "gem.Snipe", 20, {}, 20).value();
    const auto boosted = ResolveBowGemStats(pack, "gem.Snipe", 20, cold).value();
    POE_CHECK(first.manaPerMinute == 526 && high.manaPerMinute == 3557 && boosted.manaPerMinute == 13866);
    POE_CHECK_NEAR(first.attackDamageMult, 1, 1e-9);
    POE_CHECK_NEAR(first.snipe->normal.attackDamageMult, 4, 1e-9);
    POE_CHECK_NEAR(first.snipe->frozen.attackDamageMult, 4.8, 1e-9);
    POE_CHECK_NEAR(high.attackDamageMult, 3.12, 1e-9);
    POE_CHECK_NEAR(high.snipe->normal.attackDamageMult, 14.49, 1e-9);
    POE_CHECK_NEAR(high.snipe->frozen.attackDamageMult, 23.37, 1e-9);
    POE_CHECK_NEAR(boosted.snipe->frozen.attackDamageMult, 157.22, 1e-9);
    POE_CHECK(first.snipe->normal.radiusSkyrim == 250 && high.snipe->normal.radiusSkyrim == 290);
    POE_CHECK(first.snipe->frozen.radiusSkyrim == 300 && high.snipe->frozen.radiusSkyrim == 340);

    std::array<SkillSlot, kSkillSlotCount> slots{};
    slots[1] = {.occupied = true, .gem = {.instanceId = 11, .gemId = "gem.Snipe"}};
    auto keys = MakeEmptyInputAssignments();
    const auto input = [&](bool bolt, bool sneak, const InputReadinessCheck& ready = {}) {
        return ResolveBowRelease(keys, slots, bolt, sneak, ready, pack);
    };
    POE_CHECK(input(false, false).slotIndex == 1 && input(false, true).slotIndex == 1);
    POE_CHECK(input(true, true).disabledReason == InputDisabledReason::WeaponMismatch);
    slots[0] = {.occupied = true, .gem = {.instanceId = 10, .gemId = "gem.IceShot"}};
    slots[2] = {.occupied = true, .gem = {.instanceId = 12, .gemId = "gem.FragmentationRounds"}};
    POE_CHECK(input(false, false).slotIndex == 0 && input(false, true).instanceId == 11);
    POE_CHECK(input(true, false).slotIndex == 2 && input(true, true).slotIndex == 2);
    constexpr auto release = SkillInputSlot::BowRelease;
    POE_CHECK(AssignInput(keys, slots, release, 0, {}, &pack).ok);
    const auto original = keys;
    POE_CHECK(input(false, true).slotIndex == 1 && input(false, false).slotIndex == 0 && keys == original);
    const auto unready = [](const SkillSlot& slot) {
        return slot.gem.instanceId == 11 ? InputReadiness::RequirementNotMet : InputReadiness::Ready;
    };
    POE_CHECK(input(false, true, unready).slotIndex == 0);
    POE_CHECK(AssignInput(keys, slots, release, 2, {}, &pack).ok);
    POE_CHECK(input(false, true).disabledReason == InputDisabledReason::WeaponMismatch);
    POE_CHECK(AssignInput(keys, slots, release, 1, {}, &pack).ok);
    POE_CHECK(input(false, true).slotIndex == 1 && input(false, false).slotIndex == 1);
    POE_CHECK(input(false, true, unready).disabledReason == InputDisabledReason::RequirementNotMet);
    // 저격을 포효 조합에 두면 은신해도 저절로 나가지 않는다. 조합을 눌러 지정했을 때만 나간다(결정 595·596).
    POE_CHECK(AssignInput(keys, slots, release, 0, {}, &pack).ok && AssignInput(keys, slots, SkillInputSlot::ComboLeft, 1, {}, &pack).ok);
    POE_CHECK(input(false, true).slotIndex == 0 && input(false, false).slotIndex == 0);
    keys[static_cast<std::size_t>(release)] = 1;
    POE_CHECK(input(false, false).slotIndex == 1);
    keys = original;
    slots[1].gem.socketedGems.push_back({.instanceId = 13, .gemId = "sup.MagnifiedArea2"});
    slots[1].gem.socketedGems.push_back({.instanceId = 14, .gemId = "sup.Multishot1"});
    const auto supports = ComputeNativeAttackAugment(slots[1], pack, 1);
    POE_CHECK(supports.supportRows.size() == 2 && supports.supportRows[0].applied && supports.supportRows[1].applied);
    POE_CHECK(supports.areaMult > 1 && supports.additionalProjectiles > 0);

    // 화살비를 선택하고 저격을 따로 끼웠을 때 모션은 발사할 칸을 따른다.
    slots[0].gem.gemId = "gem.RainOfArrows";
    slots[2].gem.gemId = "gem.HailstormRounds";
    keys = MakeEmptyInputAssignments();
    const auto motion = [&](bool bolt, bool sneak, const InputReadinessCheck& ready = {}) {
        return RainMotionSlot(keys, slots, bolt, sneak, ready, pack);
    };
    POE_CHECK(motion(false, false) == 0 && !motion(false, true) && input(false, true).slotIndex == 1);
    POE_CHECK(motion(false, true, unready) == 0 && input(false, true, unready).slotIndex == 0);
    POE_CHECK(motion(true, true) == 2 && motion(true, false) == 2);
    POE_CHECK(AssignInput(keys, slots, release, 0, {}, &pack).ok);
    POE_CHECK(motion(false, false) == 0 && !motion(false, true) && !motion(true, true));
    const auto rainBlocked = [](const SkillSlot& slot) {
        return slot.gem.instanceId == 10 ? InputReadiness::NotReady : InputReadiness::Ready;
    };
    POE_CHECK(!motion(false, false, rainBlocked) && !motion(false, true, rainBlocked));
    POE_CHECK(input(false, true, rainBlocked).disabledReason == InputDisabledReason::NotReady);
    POE_CHECK(AssignInput(keys, slots, release, 2, {}, &pack).ok);
    POE_CHECK(motion(true, true) == 2 && !motion(false, true));
    POE_CHECK(AssignInput(keys, slots, release, 1, {}, &pack).ok);
    POE_CHECK(!motion(false, true) && !motion(false, false) && !motion(true, true));
}
