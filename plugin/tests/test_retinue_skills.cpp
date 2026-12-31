#include "test_harness.h"
#include "core/AilmentSystem.h"
#include "core/RulesPack.h"
#include "core/DataPack.h"
#include "core/ColdBow.h"
#include "core/SkillSystem.h"
#include "core/RetinueSkills.h"

#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace SkyrimPoE::Core;
namespace R = SkyrimPoE::Core::Retinue;

POE_TEST("Swarm poison shares the stack cap but keeps its owner through replacement and spread")
{
    const auto ratio = ActiveRuleValues().poison.damagePercentPerMinute / 6000.0;
    AilmentSystem dots;
    POE_CHECK(!dots.ApplyMinionPoisonAt(0, 90, 2, 0, false));
    POE_CHECK(!dots.ApplyMinionPoisonAt(1, 0, 2, 0, false));
    POE_CHECK(!dots.ApplyMinionPoisonAt(1, 90, 2, std::numeric_limits<double>::infinity(), false));
    POE_CHECK(dots.ApplyPoisonWithoutHitAt(1, 60, 2, {}, 0, 0, false));
    POE_CHECK(dots.ApplyMinionPoisonAt(1, 90, 0.25, 0, false));
    const auto spread = dots.CapturePoisonsForSpread(1, 0, false);
    POE_CHECK(spread.size() == 2 && spread.front().minionPoison && !spread.back().minionPoison);
    POE_CHECK(dots.ApplySpreadPoisonAt(2, spread.front(), 0, 1, 0, 0, false));
    const auto next = dots.TickActorAt(2, 0.25, false);
    POE_CHECK_NEAR(next.minionPoisonPoe, 90 * ratio * .25, 1e-9);
    POE_CHECK(next.chaosPoeDamage == 0 && next.minionPoisonPoe == next.TotalPoe());
    // The winning poison changes owner halfway through this tick.
    const auto split = dots.TickActorAt(1, 0.50, false);
    POE_CHECK_NEAR(split.minionPoisonPoe, 90 * ratio * .25, 1e-9);
    POE_CHECK_NEAR(split.chaosPoeDamage, 60 * ratio * .25, 1e-9);
    POE_CHECK_NEAR(split.TotalPoe(), 150 * ratio * .25, 1e-9);
    POE_CHECK(dots.TickActorAt(1, .5, false).TotalPoe() == 0);
    // A minion attack must not reset the active extra-stack bonus to zero.
    POE_CHECK(dots.ApplyPoisonWithoutHitAt(3, 75, 2, {}, 0, 0, false, 1));
    POE_CHECK(dots.ApplyMinionPoisonAt(3, 50, 2, 0, false));
    POE_CHECK(dots.GetState(3) && dots.GetState(3)->activePoisonCount == 2);
    const auto simultaneous = dots.TickActorAt(3, .25, false);
    POE_CHECK_NEAR(simultaneous.chaosPoeDamage, 75 * ratio * .25, 1e-9);
    POE_CHECK_NEAR(simultaneous.minionPoisonPoe, 50 * ratio * .25, 1e-9);
}

POE_TEST("Minion interception is directional, excludes swarms, and consumes the shield before life")
{
    POE_CHECK(!R::Interception(R::Kind::Swarm, 60, 0, 0, 100));
    POE_CHECK(!R::Interception(R::Kind::Mage, 101, 0, 0, 100));
    POE_CHECK(!R::Interception(R::Kind::Wolf, -1, 0, 0, 100));
    POE_CHECK(!R::Interception(R::Kind::Spike, 50, 21, 0, 100));
    POE_CHECK(!R::Interception(R::Kind::Mage, 50, 0, 100, 100));
    POE_CHECK(R::Interception(R::Kind::Wolf, 50, 0, 0, 100) == .5);
    R::Health h{ 70, 30 };
    POE_CHECK(!h.Hit(std::numeric_limits<double>::quiet_NaN()));
    POE_CHECK(h.Hit(10) && h.shield == 20 && h.life == 70);
    POE_CHECK(h.Hit(21) && h.shield == 0 && h.life == 69);
    R::Skill mage;
    mage.kind = R::Kind::Mage;
    mage.life = 70;
    mage.shield = 30;
    mage.reviveSec = 8;
    h.Recover(mage, 7.75);
    POE_CHECK(h.life == 69 && h.shield == 0);
    h.Recover(mage, .25);
    POE_CHECK(h.life == 70 && h.shield > 0);
    POE_CHECK(h.Hit(150) && !h.Alive() && !h.Hit(1));
    h.Recover(mage, 15);
    POE_CHECK(!h.Alive());
}

POE_TEST("Stationary storm mages occupy distinct attack lines instead of the player's endpoint")
{
    using F = R::MageFormation;
    const auto left = F::Post(2, 0);
    const auto right = F::Post(1, 0);
    POE_CHECK(F::Clear(left.forward, left.side, 0));
    POE_CHECK(F::Clear(right.forward, right.side, 0));
    POE_CHECK(F::Clear(right.forward - left.forward, right.side - left.side, 0));
    POE_CHECK(!F::Clear(0, 0, 2));
    POE_CHECK(!F::Clear(63, 0, 0) && F::Clear(64, 0, 0));
    POE_CHECK(!F::Clear(88, 44, std::numeric_limits<float>::quiet_NaN()));
    const auto guards = [](F::Offset post, double side) {
        const double length = std::hypot(190., side);
        const auto along = length - (190 * post.forward + side * post.side) / length;
        const auto across = (side * post.forward - 190 * post.side) / length;
        return R::Interception(R::Kind::Mage, along, across, 0, length).has_value();
    };
    POE_CHECK(!guards({}, 95));
    POE_CHECK(guards(left, -95) && !guards(left, 95));
    POE_CHECK(guards(right, 95) && !guards(right, -95));
}

POE_TEST("Blocked flanks leave straight corridor options and a crowded formation can spread farther")
{
    using F = R::MageFormation;
    const auto straight = F::Post(1, 2);
    const auto behind = F::Post(1, 3);
    POE_CHECK(straight.side == 0 && straight.forward > 0);
    POE_CHECK(behind.side == 0 && behind.forward < 0);
    POE_CHECK(F::Post(1, F::kCount).side == F::Post(1, 0).side);
    std::vector<F::Offset> occupied;
    for (unsigned id = 1; id <= 9; ++id) {
        for (unsigned i = 0; i < F::kCount; ++i) {
            const auto post = F::Post(id, i);
            if (!F::Clear(post.forward, post.side, 0)) continue;
            bool available = true;
            for (const auto other : occupied)
                if (!F::Clear(post.forward - other.forward, post.side - other.side, 0)) available = false;
            if (!available) continue;
            occupied.push_back(post);
            break;
        }
        POE_CHECK(occupied.size() == id);
    }
}

POE_TEST("Skeletal revival shares a capped timer and resets the divisor when the wave revives")
{
    R::Revivals clock;
    POE_CHECK(!clock.Advance(100));
    clock.Lost(8);
    POE_CHECK(clock.remaining == 8 && !clock.Advance(6));
    clock.Lost(8);
    POE_CHECK(clock.remaining == 6);
    clock.Lost(8);
    POE_CHECK(clock.remaining == 8);
    POE_CHECK(!clock.Advance(7.9) && clock.Advance(.11));
    POE_CHECK(!clock.deaths && !clock.Advance(8));
    clock.Lost(8);
    POE_CHECK(clock.remaining == 8);
}

POE_TEST("A sacrificed mage waits out its shared revival after disabling and enabling its reservation")
{
    R::Revivals wave;
    wave.Lost(8, 12);
    POE_CHECK(!wave.Advance(3) && wave.Waiting(12) && !wave.Waiting(13));
    wave.Lost(8, 12);
    POE_CHECK(wave.remaining == 5 && wave.deaths == 1);
    wave.Lost(8, 13);
    POE_CHECK(wave.remaining == 8 && wave.Waiting(13));
    POE_CHECK(wave.Advance(8) && !wave.Waiting(12) && !wave.Waiting(13));
    wave.Lost(8, 12);
    POE_CHECK(wave.deaths == 1 && wave.remaining == 8);
}

POE_TEST("Pounce locks both equipment instances, not just the alternating base weapon")
{
    R::Hands paid{};
    paid.forms = { 20, 20 };
    paid.keys[0] = { 0x14, 1 };
    paid.keys[1] = { 0x14, 2 };
    R::Hands now = paid;
    POE_CHECK(now == paid);
    now.keys[1].uniqueId = 3;
    POE_CHECK(now != paid);
    now = paid;
    now.keys[0].uniqueId = 4;
    POE_CHECK(now != paid);
    now = paid;
    now.forms[0] = 21;
    POE_CHECK(now != paid);
    now = {};
    POE_CHECK(now == R::Hands{});
}

POE_TEST("Predator, freezing and sniper marks replace the same victim even when no enemies are nearby")
{
    BowMarks marks;
    POE_CHECK(marks.Apply(10, 8, 45, 2));
    POE_CHECK(marks.Apply(11, 8, 0, 2, FreezingMarkSkill{ 8, 4, 50, 30 }));
    const auto pending = marks.BeforeFreeze(11);
    POE_CHECK(pending.serial != 0);
    R::PredatorMark wolf{ 11, 101, 2, 8, 0 };
    wolf.ReplaceBowMark(marks);
    POE_CHECK(!marks.ConsumeFreeze(11, pending) && marks.CritBonusPct(10) == 45);
    POE_CHECK(wolf.Matches(11) && !wolf.Matches(10) && wolf.taken == 0);
    wolf.ReplacedBy(10);
    POE_CHECK(wolf.Matches(11));
    POE_CHECK(marks.Apply(11, 8, 45, 2));
    wolf.ReplacedBy(11);
    POE_CHECK(!wolf.Matches(11) && !wolf.wolves && !wolf.gem);
    wolf = { 10, 102, 1, 8, 4 };
    wolf.ReplaceBowMark(marks);
    POE_CHECK(!marks.ConsumeCrit(10) && marks.ConsumeCrit(11));
}

POE_TEST("Pounce resolves one mark at contact and does not fall back or spend on rejected attempts")
{
    using R::MarkAction;
    const SkillResourceCost cost{ 12, 3 };
    const auto rejected = [&](bool hit, unsigned socket, bool eligible, double cooldown, double mana, double life) {
        R::MarkTrigger trigger{ 20 };
        POE_CHECK(trigger.Resolve(hit, socket, eligible, cooldown, cost, mana, life) == MarkAction::None);
        POE_CHECK(trigger.Resolve(true, 20, true, 0, cost, 20, 10) == MarkAction::None);
    };
    rejected(false, 20, true, 0, 12, 4);
    rejected(true, 0, true, 0, 12, 4);
    rejected(true, 21, true, 0, 12, 4);
    rejected(true, 20, false, 0, 12, 4);
    rejected(true, 20, true, 0.01, 12, 4);
    rejected(true, 20, true, 0, 11, 4);
    rejected(true, 20, true, 0, 12, 3);
    R::MarkTrigger paid{ 20 }, free{}, added{};
    POE_CHECK(paid.Resolve(true, 20, true, 0, cost, 12, 4) == MarkAction::Socket);
    POE_CHECK(paid.Resolve(true, 20, true, 0, cost, 12, 4) == MarkAction::None);
    POE_CHECK(free.Resolve(true, 0, true, 0, {}, 0, 1) == MarkAction::Predator);
    POE_CHECK(added.Resolve(true, 20, true, 0, cost, 100, 50) == MarkAction::None);
}

POE_TEST("Pounce rolls once at purchase and shares an ancestral boost between cry and Fist")
{
    auto stats = std::make_unique<StatSnapshot>();
    auto& slot = stats->slotStats[0];
    slot.areaOfEffectMod = 1.75;
    slot.ancestralAreaOfEffectMod = 2;
    auto& p = stats->passiveAilments;
    p.choiceRules = true;
    p.aftershockChancePct = 15;
    p.maceAftershockChancePct = 30;
    p.empoweredSlamAftershockChancePct = 25;
    const R::SlamSupports fist{ 35, 45, 6, 1.3, 25 };
    // Cooldown and tree state come from the same shared sequence as native Slams.
    const auto overlap = R::Slam::Resolve(fist, *stats, { true, true }, true, true, true, 4.99);
    POE_CHECK(overlap.echoes == 2 && overlap.directional);
    POE_CHECK_NEAR(overlap.damage, 1.3, 1e-9);
    POE_CHECK(overlap.boosted && overlap.avatarFire && overlap.Radius(20, slot) == 28);
    const auto empty = R::Slam::Resolve({}, *stats, {}, false, false, false, 15);
    POE_CHECK(empty.damage == 1 && !empty.boosted && empty.Radius(20, slot) == 26 && !empty.echoes);
    const auto early = R::Slam::Resolve(fist, *stats, {}, false, false, false, 50);
    POE_CHECK(early.damage == 1 && !early.boosted && !early.avatarFire && !early.echoes);
    const auto cry = R::Slam::Resolve(fist, *stats, {}, false, true, false, 74.99);
    POE_CHECK(cry.damage == overlap.damage && cry.avatarFire && cry.Radius(20, slot) == 28 && cry.echoes == 1);
    const auto renewed = R::Slam::Resolve(fist, *stats, { true, false }, true, false, false, 5);
    POE_CHECK(renewed.echoes == 1 && renewed.damage == overlap.damage && !renewed.avatarFire && renewed.Radius(20, slot) == 28);
    const auto empowered = R::Slam::Resolve({}, *stats, {}, false, false, true, 39.99);
    POE_CHECK(empowered.echoes == 1 && empowered.damage == 1 && !empowered.boosted && empowered.Radius(20, slot) == 26);
    const auto tree = R::Slam::Resolve({}, *stats, { true, false }, false, false, false, 39.99);
    POE_CHECK(tree.damage == 1.3 && !tree.avatarFire && tree.echoes == 1 && !tree.directional);
    const auto wave = R::Slam::Resolve({}, *stats, { false, true }, false, false, false, 99);
    POE_CHECK(wave.directional && !wave.echoes && !wave.boosted && !wave.avatarFire);
    constexpr auto offsets = R::Slam::kDirections;
    POE_CHECK(offsets.size() == 3 && offsets[0].forward == 28 && offsets[0].side == 0);
    POE_CHECK(offsets[1].forward == 0 && offsets[1].side == 28 && offsets[2].forward == 0 && offsets[2].side == -28);
    p.choiceRules = false;
    POE_CHECK(!R::Slam::Resolve({}, *stats, {}, false, false, true, 39.99).echoes);
}

void CheckDevRetinueSkills(const SkyrimPoE::Core::DataPack& pack)
{
    Config config;
    config.enforceGemRequirements = false;
    auto input = std::make_unique<Layer1Input>();
    auto engine = std::make_unique<StatEngine>();
    input->exileLevel = 95;
    input->gemGeneration = 1;
    input->passives.poe2 = input->passives.choiceRules = true;
    auto& slot = input->slots.front();
    slot = { .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Pounce", .level = 1, .socketCount = 3 } };
    slot.gem.socketedGems.push_back({ .instanceId = 2, .gemId = "gem.SnipersMark", .level = 1, .socketCount = 2 });
    const auto rebuild = [&] {
        engine->SetLayer1(*input);
        POE_CHECK(engine->RebuildIfDirty(pack, config));
        return engine->GetSnapshot();
    };
    const auto paid = rebuild();
    const auto& child = paid->triggeredSpellStats.at(2);
    POE_CHECK(child.isTriggered && child.poeManaCost == 18 && child.cooldownSec == 6);
    POE_CHECK(paid->slotStats[0].poeManaCost == 15 && paid->slotStats[0].cooldownSec == 6);
    slot.gem.socketedGems.push_back({ .instanceId = 3, .gemId = "sup.Efficiency2", .level = 1 });
    const auto cheap = rebuild();
    POE_CHECK(cheap->slotStats[0].poeManaCost < paid->slotStats[0].poeManaCost);
    POE_CHECK(cheap->triggeredSpellStats.at(2).poeManaCost < child.poeManaCost);
    slot.gem.socketedGems.front().instanceId = 4;
    slot.gem.socketedGems.front().gemId = "gem.FreezingMark";
    const auto replacement = rebuild();
    POE_CHECK(!replacement->triggeredSpellStats.contains(2));
    POE_CHECK(replacement->triggeredSpellStats.at(4).cooldownSec == 0.5);
    SkillSystem cooldowns;
    cooldowns.StartCooldown(1, paid->slotStats[0].cooldownSec);
    POE_CHECK(cooldowns.RemainingCooldown(2) == 0);
    cooldowns.TickCooldowns(0.15, false);
    cooldowns.StartCooldown(2, child.cooldownSec);
    POE_CHECK(cooldowns.RemainingCooldown(2) == 6 && cooldowns.RemainingCooldown(1) < 6);
    POE_CHECK(cooldowns.RemainingCooldown(4) == 0);

    slot.gem.socketedGems = { { .instanceId = 5, .gemId = "sup.Aftershock1" },
        { .instanceId = 6, .gemId = "sup.Aftershock2" }, { .instanceId = 7, .gemId = "sup.FistOfWar1" } };
    for (const auto* support : { "sup.Aftershock1", "sup.Aftershock2", "sup.FistOfWar1" })
        POE_CHECK(pack.CanSupportApply(support, slot.gem.gemId, nullptr, 1));
    // A malformed duplicate must not inflate the chance. A socket outside the limit is inactive.
    const auto first = R::SlamSupports::Read(slot, pack, paid.get());
    POE_CHECK(first.aftershockPct == 25 && first.boostInterval == 6);
    POE_CHECK(first.boostDamage == 1.3 && first.boostAreaIncPct == 25);
    slot.gem.socketCount = 2;
    slot.gem.socketedGems.front().level = 0;
    const auto second = R::SlamSupports::Read(slot, pack, paid.get());
    POE_CHECK(second.aftershockPct == 35 && !second.boostInterval && second.boostDamage == 1);
    slot.gem.socketCount = 3;
    slot.gem.socketedGems.front() = { .instanceId = 8, .gemId = "sup.MagnifiedArea2" };
    const auto linked = R::SlamSupports::Read(slot, pack, paid.get());
    POE_CHECK(linked.areaIncPct == 45 && linked.aftershockPct == 35 && linked.boostInterval == 6);
    auto novice = std::make_unique<StatSnapshot>();
    novice->exileLevel = 0;
    POE_CHECK(R::SlamSupports::Read(slot, pack, novice.get()).areaIncPct == 0);
    POE_CHECK(R::SlamSupports::Read(slot, pack, nullptr).areaIncPct == 45);
    input->passives.incAreaOfEffectPct = 10;
    input->passives.attackAreaIncPct = 20;
    input->passives.weaponNodes.slamAreaPct = 15;
    input->passives.weaponNodes.ancestralAreaPct = 30;
    input->passives.aftershockAreaIncPct = 45;
    const auto boosted = rebuild();
    POE_CHECK(boosted->slotStats[0].poeManaCost > paid->slotStats[0].poeManaCost);
    POE_CHECK_NEAR(boosted->slotStats[0].areaOfEffectMod, 1.90, 1e-9);
    POE_CHECK_NEAR(boosted->slotStats[0].ancestralAreaOfEffectMod, 2.45, 1e-9);
    POE_CHECK_NEAR(boosted->slotStats[0].AftershockAreaMod(false), 2.35, 1e-9);
    POE_CHECK_NEAR(boosted->slotStats[0].AftershockAreaMod(true), 2.90, 1e-9);
    input->passives.incAreaOfEffectPct = input->passives.attackAreaIncPct = 0;
    input->passives.aftershockAreaIncPct = 0;
    input->passives.weaponNodes.slamAreaPct = input->passives.weaponNodes.ancestralAreaPct = 0;
    slot.gem.socketedGems.clear();
    const auto bare = R::SlamSupports::Read(slot, pack, paid.get());
    POE_CHECK(!bare.aftershockPct && !bare.boostInterval && !bare.areaIncPct);
    const auto frozen = R::Slam::Resolve(linked, *boosted, { true, false }, false, false, false, 30);
    POE_CHECK(frozen.echoes == 1 && frozen.damage == 1.3 && frozen.boosted && !frozen.avatarFire);
    POE_CHECK(frozen.Radius(20, boosted->slotStats[0]) == 31);
    POE_CHECK(frozen.Radius(20, boosted->slotStats[0], true) == 34);
    // A cry converts a boosted slam, Fist by itself does not. The 30% more multiplier is outside the hit basis.
    const auto& active = boosted->slotStats[0];
    const auto strike = active.AttackDamage(frozen.boosted, frozen.avatarFire);
    const auto cry = active.AttackDamage(true, true);
    constexpr auto phys = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
    POE_CHECK(strike.damage.byType[phys].Average() > 0 && strike.damage.byType[fire].Average() == 0);
    POE_CHECK(cry.damage.byType[phys].Average() == 0 && cry.damage.byType[fire].Average() > 0);
    POE_CHECK_NEAR(strike.damage.TotalAverage(), active.baseHitDamage.TotalAverage(), 1e-9);
    POE_CHECK(R::Slam::Resolve(first, *paid, {}, false, false, false, 30).echoes == 0);
    slot.gem.gemId = "gem.SkeletalStormMage";
    slot.gem.socketedGems.push_back({ .instanceId = 5, .gemId = "sup.Aftershock1" });
    POE_CHECK(!R::SlamSupports::Read(slot, pack, paid.get()).aftershockPct);
    slot.gem.socketedGems.front() = { .instanceId = 9, .gemId = "sup.ConcentratedArea" };
    const auto stormStats = rebuild();
    const auto area = stormStats->slotStats[0].supportAreaDamageMult;
    POE_CHECK_NEAR(area, 1.3, 1e-9);
    POE_CHECK_NEAR(stormStats->slotStats[0].areaOfEffectMod, .5, 1e-9);

    const auto read = [&](std::string_view key, std::uint8_t level, std::uint8_t quality = 0) {
        const auto* def = pack.FindGem(std::string(key), 1, quality);
        POE_CHECK(def);
        auto data = R::Skill::Read(*def, level);
        POE_CHECK(data.has_value());
        return data.value();
    };
    for (auto id : { R::kSwarm, R::kMage, R::kOffering, R::kPounce }) {
        for (std::uint8_t level = 1; level <= 40; ++level) {
            const auto base = read(id, level);
            POE_CHECK(base.life > 0 && base.limit >= 1);
        }
    }
    auto swarm = read(R::kSwarm, 20, 20);
    POE_CHECK(swarm.limit == 5 && swarm.radius == 50 && swarm.interval == .5 && swarm.armourBreak == 127);
    POE_CHECK(swarm.attack.Roll(0, 1) == 119 && swarm.attack.Roll(1, 1) == 222);
    POE_CHECK(std::abs(swarm.attack.Roll(1, 0) - 222 * 1.7) < .001);
    const auto wolf = read(R::kPounce, 20, 20);
    POE_CHECK(wolf.limit == 6 && wolf.extraRare == 0 && wolf.extraUnique == 1);
    POE_CHECK(wolf.MarkIncrease(0) == 0 && wolf.MarkIncrease(2) == 8 && wolf.MarkIncrease(100) == 60);
    POE_CHECK(wolf.leapCooldown == 7 && wolf.leapRadius == 10 && wolf.duration == 8);
    POE_CHECK(wolf.PounceTime(1, 1) == 1.35 && wolf.PounceTime(2, 10) == .5);
    POE_CHECK(wolf.PounceTime(0, 1) == 0 && wolf.PounceTime(1, 0) == 0);
    auto mage = read(R::kMage, 20, 20);
    POE_CHECK(mage.life == 1319 && std::abs(mage.shield - 1319 * .35) < .001);
    POE_CHECK(mage.attack.low == 21 && mage.attack.high == 408 && mage.attack.seconds == 1.25);
    POE_CHECK(mage.RollHit(R::CompanionHit::Basic, 0, 1, area) == mage.attack.low);
    POE_CHECK_NEAR(mage.RollHit(R::CompanionHit::Storm, 0, 1, area), mage.storm.low * 1.3, 1e-9);
    POE_CHECK(wolf.RollHit(R::CompanionHit::Basic, 1, 1, area) == wolf.attack.high);
    POE_CHECK_NEAR(wolf.RollHit(R::CompanionHit::Leap, 1, 1, area), wolf.attack.high * 1.3, 1e-9);
    POE_CHECK(mage.chains == 2 && mage.chainDistance == 35 && mage.shockMore == 100);
    POE_CHECK(mage.storm.low == 551 && mage.storm.high == 3121 && mage.storm.seconds == 2);
    POE_CHECK(mage.stormCooldown == 5 && mage.stormDuration == 6 && mage.stormRadius == 20);
    auto spike = read(R::kOffering, 20, 20);
    POE_CHECK(spike.life == 448 && spike.speedInc == 29 && spike.damageInc == 58 && spike.radius == 84);
    auto missing = *pack.FindGem("gem.Pounce", 1);
    missing.additionalEffects.clear();
    POE_CHECK(!R::Skill::Read(missing, 20));
}
