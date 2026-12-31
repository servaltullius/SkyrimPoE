#include "test_harness.h"

#include "core/Config.h"
#include "core/EnergyShield.h"
#include "core/EvasiveBuffs.h"
#include "core/GemForms.h"
#include "core/StatEngine.h"

#include <limits>
#include <memory>

using namespace SkyrimPoE::Core;

namespace
{
    EvasiveBuff Wind()
    {
        EvasiveBuff wind;
        wind.key.instance = 11;
        wind.maxStages = 3;
        wind.intervalSec = 1.5;
        wind.evasionMorePct = 10;
        wind.cooldownSec = 0.25;
        wind.attackMultiplier = 0.20;
        wind.radiusPoe = 16;
        wind.damagePerStagePct = 50;
        wind.areaPerStagePct = 100;
        wind.knockbackPerStagePct = 25;
        return wind;
    }

    EvasiveBuff Ghost()
    {
        EvasiveBuff ghost;
        ghost.key.instance = 12;
        ghost.maxStages = 3;
        ghost.intervalSec = 12;
        ghost.esPerMinutePct = 120;
        return ghost;
    }
}

POE_TEST("Wind Dancer takes every existing stage once and does not bank time while full")
{
    const auto wind = Wind();
    EvasiveBuffState state;
    state.Sync(&wind);
    POE_CHECK(!state.Consume(wind));
    (void)state.Advance(wind, 1.499, 100);
    POE_CHECK(state.Stages() == 0);  // 회복 속도는 반격 재사용에만 적용한다.
    (void)state.Advance(wind, .001, 100);
    POE_CHECK(state.Stages() == 1);
    POE_CHECK_NEAR(wind.EvasionMultiplier(state.Stages()), 1.1, 1e-12);
    POE_CHECK_NEAR(wind.Gale(1).attackMultiplier, .3, 1e-12);
    POE_CHECK_NEAR(wind.Gale(1).radiusPoe, 16 * std::sqrt(2.0), 1e-12);
    (void)state.Advance(wind, 1000, 0);
    POE_CHECK(state.Stages() == 3 && state.NextSec() == 0);
    const auto gale = wind.Gale(state.Stages());
    POE_CHECK_NEAR(wind.EvasionMultiplier(state.Stages()), 1.3, 1e-12);
    POE_CHECK_NEAR(gale.attackMultiplier, .5, 1e-12);
    POE_CHECK(gale.radiusPoe == 32 && gale.knockbackMultiplier == 1.75);
    POE_CHECK(state.Consume(wind) && !state.Consume(wind));
    POE_CHECK(state.Stages() == 0 && state.Activations() == 1);
    POE_CHECK(wind.Gale(0).attackMultiplier == 0 && wind.Gale(4).attackMultiplier == 0);
    (void)state.Advance(wind, 1.49, 0);
    POE_CHECK(state.Stages() == 0);
    POE_CHECK_NEAR(state.NextSec(), .01, 1e-10);
    (void)state.Advance(wind, .01, 0);
    POE_CHECK(state.Consume(wind));
}

POE_TEST("Gale and shroud recovery are independent of frame boundaries")
{
    auto wind = Wind();
    EvasiveBuffState state;
    state.Sync(&wind);
    POE_CHECK_NEAR(state.MeanEvasionMultiplier(wind, 4), (1.5 + 1.5 * 1.1 + 1.2) / 4, 1e-10);
    (void)state.Advance(wind, 1.4, 0);
    POE_CHECK_NEAR(state.MeanEvasionMultiplier(wind, .2), 1.05, 1e-10);
    (void)state.Advance(wind, .1, 0);
    POE_CHECK(state.Consume(wind));
    // 단계를 다시 얻어도 독립적인 반격 재사용 대기가 남아 있으면 소모하지 않는다.
    wind.intervalSec = .05;
    (void)state.Advance(wind, .10, 100);
    POE_CHECK(state.Stages() == 2 && !state.Consume(wind));
    (void)state.Advance(wind, .025, 100);
    POE_CHECK(state.Consume(wind));
}

POE_TEST("Incoming magic consumes once per multi-effect impact, preserving repeated spells and separate casters")
{
    using namespace std::chrono_literals;
    EvasiveMagicHits hits;
    const auto t = EvasiveMagicHits::Clock::time_point{};
    POE_CHECK(hits.First(1, 2, 3, t));
    POE_CHECK(hits.First(1, 2, 3, t + 1ms));
    POE_CHECK(!hits.First(1, 2, 4, t + 2ms));
    POE_CHECK(!hits.First(1, 2, 4, t + 3ms));
    POE_CHECK(hits.First(10, 2, 4, t + 4ms));
    POE_CHECK(hits.First(1, 20, 4, t + 5ms));
    POE_CHECK(!hits.First(1, 2, 5, t + 150ms));
    POE_CHECK(hits.First(1, 2, 6, t + 152ms));
    hits = {};
    POE_CHECK(hits.First(1, 2, 7, t + 153ms));
    POE_CHECK(hits.First(1, 0, 7, t + 154ms));
}

POE_TEST("Ghost Dance loses one shroud, renews a single recent period and clips the last frame")
{
    auto ghost = Ghost();
    EvasiveBuffState state;
    state.Sync(&ghost);
    POE_CHECK(state.Advance(ghost, 5, 100) == 0 && state.Stages() == 0);
    POE_CHECK_NEAR(state.NextSec(), 1, 1e-12);
    POE_CHECK(state.Advance(ghost, 1, 100) == 0 && state.Stages() == 1);
    POE_CHECK(state.Advance(ghost, 24, 0) == 0 && state.Stages() == 3);
    EnergyShieldPool pool;
    pool.ResetFull(100);
    const auto absorbed = pool.AbsorbDamage(120, 1, false);
    POE_CHECK(absorbed.remainingRawDamage == 20 && pool.Snapshot().current == 0);
    POE_CHECK(state.Consume(ghost) && state.Stages() == 2);
    POE_CHECK(pool.Snapshot().current == 0 && state.RegenRemaining() == 4);
    // 현재 회피 1,000, 원작 최대 ES 200, 스카이림 최대 ES 100.
    pool.Recover(state.Advance(ghost, 2.0, 0) * 1000 * .5);
    POE_CHECK_NEAR(pool.Snapshot().current, 20, 1e-10);
    POE_CHECK(state.Consume(ghost) && state.Stages() == 1 && state.RegenRemaining() == 4);
    pool.Recover(state.Advance(ghost, 3.75, 0) * 1000 * .5);
    pool.Recover(state.Advance(ghost, 1.0, 0) * 500 * .5);
    POE_CHECK_NEAR(pool.Snapshot().current, 58.75, 1e-10);
    POE_CHECK(state.Advance(ghost, 1, 0) == 0 && state.RegenRemaining() == 0);
    POE_CHECK(state.Consume(ghost) && !state.Consume(ghost) && state.Activations() == 3);
    POE_CHECK_NEAR(state.Advance(ghost, 100, 0), .08, 1e-10);
    POE_CHECK(state.Stages() == 3);
}

POE_TEST("A gem replacement, changed support, removal or generation reset drops saved progress")
{
    auto buff = Ghost();
    EvasiveBuffState state;
    state.Sync(&buff);
    (void)state.Advance(buff, 36, 0);
    POE_CHECK(state.Consume(buff));
    state.Sync(&buff);
    POE_CHECK(state.Stages() == 2 && state.RegenRemaining() == 4);
    for (const auto bad : { -1.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN() })
        POE_CHECK(state.Advance(buff, bad, 0) == 0 && state.RegenRemaining() == 4);
    auto other = buff;
    ++other.key.instance;
    POE_CHECK(!state.Consume(other));
    state.Sync(&other);
    POE_CHECK(!state.Stages() && !state.RegenRemaining() && !state.Activations());
    (void)state.Advance(other, 15, 0);
    other.key.signature = "new support";
    state.Sync(&other);
    POE_CHECK(!state.Stages());
    (void)state.Advance(other, 36, 0);
    state.Sync(nullptr);
    POE_CHECK(!state.Consume(other) && !state.Stages());
    state.Sync(&other);
    POE_CHECK(!state.Stages());
}

// Called from both --check-client-trial and --check-dev-package with the real 1.0.1 rows.
void CheckDevEvasiveBuffs(const DataPack& pack)
{
    const std::string windId(kWindDancerId), ghostId(kGhostDanceId);
    const auto* wind = pack.FindGem(windId, 1);
    const auto* ghost = pack.FindGem(ghostId, 1);
    POE_CHECK(wind && ghost && wind->kind == GemKind::Aura && ghost->kind == GemKind::Aura);
    POE_CHECK(!pack.FindGem(windId, 0) && !pack.FindGem(ghostId, 0));
    POE_CHECK(GemForms::AllowsExecution(1, windId) && GemForms::AllowsExecution(1, ghostId));
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->exileLevel = 80;
    input->evasion = 1000;
    input->passives.poe2 = input->passives.choiceRules = true;
    input->passives.evasionAsDeflectionPct = 10;
    input->passives.flatSpirit = 100;
    input->mainHandPoeTypes = PoeWeaponTypes(SkyrimWeaponKind::Bow, false);
    input->slots[0] = { .occupied = true, .gem = { .instanceId = 11, .gemId = windId } };
    input->slots[1] = { .slotIndex = 1, .occupied = true, .gem = { .instanceId = 12, .gemId = ghostId } };
    input->activeAuraMask = 3;
    Config config;
    config.enforceGemRequirements = false;
    config.spiritBase = 0;
    StatEngine engine;
    const auto recalc = [&]() {
        engine.SetLayer1(*input);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        return engine.GetSnapshot();
    };
    const auto first = recalc();
    POE_CHECK(first->reservedSpirit == 60 && first->windDancer && first->ghostDance);
    POE_CHECK(first->windDancer->intervalSec == 1.5 && first->ghostDance->intervalSec == 12);
    POE_CHECK(first->windDancer->cooldownSec == .25 && first->windDancer->Gale(3).radiusPoe == 32);
    POE_CHECK_NEAR(first->windDancer->Gale(3).attackMultiplier, .5, 1e-9);
    POE_CHECK(first->grantedAttackBase.TotalAverage() > 0 && first->grantedSkills.empty());
    POE_CHECK(first->ghostDance->esPerMinutePct == 120 && first->ghostDance->maxStages == 3);
    engine.SetWindDancer({ first->windDancer->key, 3 });
    const auto staged = recalc();
    POE_CHECK_NEAR(staged->evasion, first->evasion * 1.3, 1e-8);
    POE_CHECK_NEAR(staged->deflectionRating - first->deflectionRating, first->evasion * .03, 1e-8);
    engine.SetWindDancer({ first->windDancer->key, 3 });
    POE_CHECK(!engine.RebuildIfDirty(pack, config));
    input->passives.ironReflexes = true;
    const auto converted = recalc();
    POE_CHECK(converted->windDancer && !converted->evasion);
    input->passives.ironReflexes = false;
    input->passives.flatSpirit = 59;
    const auto tight = recalc();
    POE_CHECK(tight->windDancer && !tight->ghostDance && tight->reservedSpirit == 30 && tight->requestedSpirit == 60);
    input->passives.flatSpirit = 29;
    const auto insufficient = recalc();
    POE_CHECK(!insufficient->windDancer && !insufficient->ghostDance && insufficient->reservedSpirit == 0);
    POE_CHECK(insufficient->windEvasionMultiplier == 1.0);
    input->passives.flatSpirit = 100;
    input->slots[0].gem.level = input->slots[1].gem.level = 20;
    input->slots[0].gem.quality = input->slots[1].gem.quality = 14;
    input->passives.allSkillQuality = 6;
    const auto level20 = recalc();
    POE_CHECK(level20->reservedSpirit == 55 && level20->windDancer && level20->ghostDance);
    POE_CHECK(level20->windDancer->intervalSec == 1.12 && level20->ghostDance->intervalSec == 10.1);
    POE_CHECK(level20->windDancer->Gale(3).radiusPoe == 40 && level20->windEvasionMultiplier == 1.0);
    POE_CHECK_NEAR(level20->windDancer->Gale(3).attackMultiplier, 2.05, 1e-9);
    input->passives.requiredAttributeSkillLevels = { 0, 20, 0 };
    const auto boosted = recalc();
    POE_CHECK(boosted->windDancer && boosted->ghostDance);
    POE_CHECK(boosted->windDancer->intervalSec == .82 && boosted->ghostDance->intervalSec == 8.1);
    POE_CHECK_NEAR(boosted->windDancer->attackMultiplier, 3.62, 1e-9);
    input->slots[2] = { .slotIndex = 2, .occupied = true, .gem = { .instanceId = 13, .gemId = windId } };
    input->activeAuraMask = 7;
    const auto duplicate = recalc();
    POE_CHECK(duplicate->effectiveActiveAuraMask == 3 && duplicate->reservedSpirit == 55);
    input->mainHandPoeTypes = PoeWeaponTypes(SkyrimWeaponKind::Staff, false);
    const auto staff = recalc();
    POE_CHECK(!staff->windDancer && staff->ghostDance && staff->reservedSpirit == 25);
    input->activeAuraMask = 0;
    const auto off = recalc();
    POE_CHECK(!off->windDancer && !off->ghostDance && !off->reservedSpirit);
    auto broken = *wind;
    broken.additionalEffects.front().levels.erase(20);
    POE_CHECK(!ReadEvasiveBuff(broken, input->slots[0].gem, 0, 20, 0));
}
