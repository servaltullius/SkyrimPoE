#include "test_harness.h"

#include "core/CycloneState.h"
#include "core/DataPack.h"
#include "core/EnergyShield.h"
#include "core/SkillSystem.h"
#include "core/StatEngine.h"

#include <filesystem>
#include <limits>

using namespace SkyrimPoE::Core;

namespace
{
    DataPack LoadStage2Pack()
    {
        DataPack pack;
        std::string err;
        const std::filesystem::path packPath = std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen0" / "core.json";
        if (!pack.LoadFromFile(packPath, &err)) {
            throw std::runtime_error("Failed to load core.json: " + err);
        }
        return pack;
    }
}

POE_TEST("CycloneState: start magicka check, pending start shortfall, single-cycle cost, outro no-cost/no-hit, stagger")
{
    CycloneStateMachine sm;

    // 1. 시작 이벤트에서 매지카 부족 -> false(원래 강공격 통과, 결정 97, 122)
    POE_CHECK(!sm.TryBeginFromPowerAttack(true, false, true, 5.0, 10.0));
    POE_CHECK(!sm.IsActive());

    // 프렌지 양보 중 -> false(결정 63)
    POE_CHECK(!sm.TryBeginFromPowerAttack(true, true, true, 50.0, 10.0));
    POE_CHECK(!sm.IsActive());

    // 2. 시작 승인 뒤 첫 주 갱신 시점에 매지카 부족 -> OAR 켜지 않고 종료, 유료 타격 0회(결정 128)
    POE_CHECK(sm.TryBeginFromPowerAttack(true, false, true, 20.0, 10.0));
    POE_CHECK(sm.Phase() == CyclonePhase::PendingStart);
    CycloneTickInput in;
    in.deltaSec = 0.016;
    in.buttonHeld = true;
    in.playerAllowed = true;
    in.weaponSpeed = 1.0;
    in.poeAttackSpeedMult = 3.0;  // 3 hits/s -> period = 0.3333s
    in.currentMagicka = 5.0;      // 부족!
    in.cycleMagickaCost = 10.0;
    const auto failStart = sm.Tick(in);
    POE_CHECK(!failStart.startOar);
    POE_CHECK(!failStart.consumeMagicka);
    POE_CHECK(!failStart.areaHits);
    POE_CHECK(failStart.ended);
    POE_CHECK(!sm.IsActive());

    // 3. 정확히 1회분 매지카 -> 첫 주 갱신에 1회 차감 + OAR 시작, 반 주기(0.167s) 뒤 첫 타격(결정 128)
    POE_CHECK(sm.TryBeginFromPowerAttack(true, false, true, 10.0, 10.0));
    in.currentMagicka = 10.0;
    const auto startOut = sm.Tick(in);
    POE_CHECK(startOut.startOar);
    POE_CHECK(startOut.consumeMagicka);
    POE_CHECK_NEAR(startOut.magickaToConsume, 10.0, 1e-9);
    POE_CHECK(!startOut.areaHits);
    POE_CHECK(sm.Phase() == CyclonePhase::Channeling);

    // 반 주기 경과 -> 첫 타격 발생, 아직 두 번째 비용 시점 전
    in.currentMagicka = 0.0;  // 1회분 소비 완료
    in.deltaSec = 0.10;
    const auto mid1 = sm.Tick(in);
    POE_CHECK(!mid1.areaHits);
    const auto mid2 = sm.Tick(in);  // 누적 0.20s > 0.1667s -> 첫 타격!
    POE_CHECK(mid2.areaHits);
    POE_CHECK(!mid2.consumeMagicka);

    // 4. 약한 경직(<= 0.5)은 삼키고, 큰 경직(> 0.5)은 즉시 종료 후 통과(결정 56, 150 ③)
    const auto lightStagger = sm.OnStaggerStart(0.5, 0.5);
    POE_CHECK(lightStagger.swallowEvent && !lightStagger.abortedChannel);
    POE_CHECK(sm.IsActive());

    const auto heavyStagger = sm.OnStaggerStart(0.75, 0.5);
    POE_CHECK(!heavyStagger.swallowEvent && heavyStagger.abortedChannel);
    POE_CHECK(!sm.IsActive());

    // 5. 버튼 뗌 + 최소 시간 경과 -> Outro 진입, Outro 동안 무비용·무타격(결정 150 ②)
    POE_CHECK(sm.TryBeginFromPowerAttack(true, false, true, 100.0, 10.0));
    in.currentMagicka = 100.0;
    in.minChannelSec = 0.15;
    in.outroSec = 0.12;
    in.buttonHeld = true;
    (void)sm.Tick(in);  // PendingStart -> Channeling
    in.deltaSec = 0.08;
    (void)sm.Tick(in);  // elapsed 0.08
    (void)sm.Tick(in);  // elapsed 0.16 >= minChannelSec
    in.buttonHeld = false;
    in.deltaSec = 0.05;
    const auto toOutro = sm.Tick(in);
    POE_CHECK(sm.Phase() == CyclonePhase::Outro);
    POE_CHECK(!toOutro.consumeMagicka && !toOutro.areaHits);

    const auto inOutro1 = sm.Tick(in);
    POE_CHECK(!inOutro1.consumeMagicka && !inOutro1.areaHits);
    in.deltaSec = 0.10;
    const auto endOutro = sm.Tick(in);
    POE_CHECK(!endOutro.consumeMagicka && !endOutro.areaHits);
    POE_CHECK(endOutro.stopOar && endOutro.ended && !sm.IsActive());

    // 이벤트 이름 판별
    POE_CHECK(CycloneStateMachine::IsAttackStartEvent("attackStart"));
    POE_CHECK(CycloneStateMachine::IsAttackStartEvent("attackPowerStartForward"));
    POE_CHECK(!CycloneStateMachine::IsAttackStartEvent("attackStop"));
    POE_CHECK(CycloneStateMachine::IsPowerAttackStartEvent("attackPowerStartForward"));
    POE_CHECK(!CycloneStateMachine::IsPowerAttackStartEvent("attackStart"));
    POE_CHECK(!CycloneStateMachine::IsPowerAttackStartEvent("blockStart"));
    POE_CHECK(CycloneStateMachine::IsStaggerStartEvent("staggerStart"));
    POE_CHECK(CycloneStateMachine::IsStaggerStartEvent("StaggerStart"));
    POE_CHECK(CycloneStateMachine::IsStaggerStartEvent("StaggerPlayer"));  // 플레이어의 비틀거림은 이 이름으로 온다
    POE_CHECK(!CycloneStateMachine::IsStaggerStartEvent("staggerStop"));
}

POE_TEST("CycloneState: high attack speed phase stability, out_of_magicka during minChannel, gamePaused/disallowed stop")
{
    CycloneStateMachine sm;
    CycloneTickInput in;
    in.buttonHeld = true;
    in.playerAllowed = true;
    in.weaponSpeed = 1.0;
    in.poeAttackSpeedMult = 20.0;  // period = 0.05s (최대 공속)
    in.currentMagicka = 100.0;
    in.cycleMagickaCost = 10.0;
    in.minChannelSec = 0.6;

    POE_CHECK(sm.TryBeginFromPowerAttack(true, false, true, 100.0, 10.0));
    in.deltaSec = 0.01;
    POE_CHECK(sm.Tick(in).startOar);

    // 고공속 + 프레임 지연(dt = 0.08 >= period 0.05) 반복 시에도 매 틱 비용과 타격이 1:1 위상을 유지해야 한다
    int hits = 0;
    int costs = 1;  // 시작 1회
    in.deltaSec = 0.08;
    for (int i = 0; i < 4; ++i) {
        const auto out = sm.Tick(in);
        hits += out.areaHits;
        if (out.consumeMagicka) ++costs;
    }
    POE_CHECK(hits == 4);
    POE_CHECK(costs == 5);

    // minChannelSec 미달 중 마나 고갈 -> 즉시 종료(결정 97)
    in.currentMagicka = 2.0;
    const auto oom = sm.Tick(in);
    POE_CHECK(oom.ended && oom.stopOar && oom.endReason == "out_of_magicka");
    POE_CHECK(!sm.IsActive());

    // gamePaused 즉시 종료(결정 150 ④)
    POE_CHECK(sm.TryBeginFromPowerAttack(true, false, true, 100.0, 10.0));
    in.currentMagicka = 100.0;
    in.deltaSec = 0.01;
    (void)sm.Tick(in);
    in.gamePaused = true;
    const auto pausedOut = sm.Tick(in);
    POE_CHECK(pausedOut.ended && pausedOut.stopOar && !sm.IsActive());
}

POE_TEST("SkillSystem (CoC): round-robin 2 spells, insufficient magicka keeps cursor/cd, depth-1 guard, own cd max")
{
    const DataPack pack = LoadStage2Pack();
    Config cfg;
    cfg.enforceGemRequirements = false;  // Lv10 Scion 기본 스탯으로 CoC 순환·쿨다운 규칙 독립 검증
    StatEngine engine;

    Layer1Input l1;
    l1.exileLevel = 10;
    l1.className = "Scion";
    l1.slots[0].slotIndex = 0;
    l1.slots[0].occupied = true;
    l1.slots[0].gem = GemInstance{ 100, "Cyclone", 1, 0, 0, 3, {} };

    l1.slots[1].slotIndex = 1;
    l1.slots[1].occupied = true;
    l1.slots[1].linkedAttackSlot = 0;
    l1.slots[1].gem = GemInstance{
        200, "SupportCastOnCriticalStrike", 1, 0, 0, 3,
        {
            GemInstance{ 301, "IceNova", 1, 0, 0, 3, {} },
            GemInstance{ 302, "ShockNova", 1, 0, 0, 3, {} },
        }
    };

    engine.SetLayer1(l1);
    POE_CHECK(engine.RebuildIfDirty(pack, cfg));
    const auto snap = engine.GetSnapshot();

    SkillSystem sys;
    // 1. 적 2명 동시 치명타 -> 주문 2개(IceNova, ShockNova) 각각 1회 순환 발동
    const auto cast1 = sys.TryTriggerOnCrit(0, *snap, l1.slots, 200.0, 100.0, pack, cfg);
    POE_CHECK(cast1.has_value());
    POE_CHECK(cast1->gemId == "IceNova");
    POE_CHECK(cast1->skyrimHitDamage > 0.0);
    POE_CHECK(cast1->skyrimMagickaCost > 0.0);
    POE_CHECK_NEAR(sys.RemainingCooldown(301), 0.15, 1e-6);
    POE_CHECK(sys.RoundRobinCursor(200) == 1);

    const auto cast2 = sys.TryTriggerOnCrit(0, *snap, l1.slots, 200.0, 100.0, pack, cfg);
    POE_CHECK(cast2.has_value());
    POE_CHECK(cast2->gemId == "ShockNova");
    POE_CHECK_NEAR(sys.RemainingCooldown(302), 0.15, 1e-6);
    POE_CHECK(sys.RoundRobinCursor(200) == 0);

    // 둘 다 쿨다운 중이면 3번째 치명타는 발동 안 함
    POE_CHECK(!sys.TryTriggerOnCrit(0, *snap, l1.slots, 200.0, 100.0, pack, cfg).has_value());

    // 2. 쿨다운 회복 후 매지카 부족 -> 다음 싼 주문으로 건너뛰지 않고 폐기, 순환 차례(0) 유지, 쿨다운 미소모(결정 126, 127)
    sys.TickCooldowns(0.20, false);
    POE_CHECK_NEAR(sys.RemainingCooldown(301), 0.0, 1e-9);
    StatSnapshot expensiveFirst = *snap;
    expensiveFirst.triggeredSpellStats[301].poeManaCost = 40.0;  // 비싼 주문
    expensiveFirst.triggeredSpellStats[302].poeManaCost = 1.0;   // 싼 주문
    const auto noMana = sys.TryTriggerOnCrit(0, expensiveFirst, l1.slots, 20.0, 100.0, pack, cfg);
    POE_CHECK(!noMana.has_value());
    POE_CHECK(sys.RoundRobinCursor(200) == 0);
    POE_CHECK_NEAR(sys.RemainingCooldown(301), 0.0, 1e-9);
    POE_CHECK_NEAR(sys.RemainingCooldown(302), 0.0, 1e-9);

    // 3. 발동 주문 min~max 피해 롤 및 주문 치명타 배율 적용 검증
    bool isCrit = false;
    const double nonCritDmg = SkillSystem::RollTriggeredSpellSkyrimDamage(*cast1, pack, cfg, 0.5, 0.99, isCrit);
    POE_CHECK(!isCrit && nonCritDmg > 0.0);
    const double critDmg = SkillSystem::RollTriggeredSpellSkyrimDamage(*cast1, pack, cfg, 0.5, 0.001, isCrit);
    POE_CHECK(isCrit);
    POE_CHECK_NEAR(critDmg, nonCritDmg * 2.0, 1e-6);

    // 4. 깊이 1 가드(결정 103): 트리거 실행 중 추가 발동 차단
    sys.EnterTriggerDepth();
    POE_CHECK(!sys.TryTriggerOnCrit(0, *snap, l1.slots, 200.0, 100.0, pack, cfg).has_value());
    sys.ExitTriggerDepth();

    // 5. 자체 쿨다운 2.5초 주문 -> max(0.15, 2.5) = 2.5 적용
    StatSnapshot customSnap = *snap;
    customSnap.triggeredSpellStats[301].cooldownSec = 2.5;
    const auto longCdCast = sys.TryTriggerOnCrit(0, customSnap, l1.slots, 200.0, 100.0, pack, cfg);
    POE_CHECK(longCdCast.has_value());
    POE_CHECK_NEAR(longCdCast->cooldownAppliedSec, 2.5, 1e-6);
    POE_CHECK_NEAR(sys.RemainingCooldown(301), 2.5, 1e-6);
}

POE_TEST("EnergyShieldPool: difficulty absorb, 4s recharge delay, chaos ES loss restarts recharge, pause freezes tick")
{
    EnergyShieldPool pool;
    pool.Configure();
    pool.ResetFull(100.0);

    // 전설(diff=3.0) 원시 20 -> 유효 60 흡수 -> ES 40 남음, 잔여 0
    const auto r1 = pool.AbsorbDamage(20.0, 3.0, false);
    POE_CHECK_NEAR(r1.absorbedEffectiveDamage, 60.0, 1e-9);
    POE_CHECK_NEAR(r1.remainingRawDamage, 0.0, 1e-9);
    POE_CHECK_NEAR(pool.Snapshot().current, 40.0, 1e-9);

    // 일시정지 중에는 재충전 지연이 흐르지 않음
    pool.Tick(5.0, true);
    POE_CHECK_NEAR(pool.Snapshot().current, 40.0, 1e-9);

    // 3.5초 경과 -> 아직 지연(4.0s) 미만이라 미재충전
    pool.Tick(3.5, false);
    POE_CHECK_NEAR(pool.Snapshot().current, 40.0, 1e-9);

    // 카오스 유효 피해 30 중 20을 ES 40으로 흡수한다. ES가 줄어 재충전 타이머가 리셋된다.
    const auto chaos = pool.AbsorbDamage(10.0, 3.0, true);
    POE_CHECK_NEAR(chaos.remainingRawDamage, 10.0 / 3.0, 1e-9);
    POE_CHECK_NEAR(pool.Snapshot().current, 0.0, 1e-9);
    pool.Tick(3.5, false);
    POE_CHECK_NEAR(pool.Snapshot().current, 0.0, 1e-9);

    // 추가 0.5초(합 4.0초) + 1.0초 -> ES 12.5 회복
    pool.Tick(0.5, false);
    pool.Tick(1.0, false);
    POE_CHECK_NEAR(pool.Snapshot().current, 12.5, 1e-6);
}

POE_TEST("CycloneState: both resource costs are approved together at start and renewal")
{
    CycloneStateMachine cyclone;
    POE_CHECK(!cyclone.TryBeginFromPowerAttack(true, false, true, 50.0, 10.0, 20.0, 20.0));
    POE_CHECK(!cyclone.TryBeginFromPowerAttack(true, false, true, 9.0, 10.0, 50.0, 20.0));
    POE_CHECK(cyclone.TryBeginFromPowerAttack(true, false, true, 10.0, 10.0, 21.0, 20.0));

    CycloneTickInput input;
    input.currentMagicka = 10.0;
    input.cycleMagickaCost = 10.0;
    input.currentHealth = 20.0;
    input.cycleHealthCost = 20.0;
    input.buttonHeld = true;
    input.poeAttackSpeedMult = 20.0;
    input.deltaSec = 0.1;
    const auto rejected = cyclone.Tick(input);
    POE_CHECK(rejected.ended && !rejected.startOar && !rejected.consumeMagicka);
    POE_CHECK_NEAR(rejected.healthToConsume, 0.0, 1e-9);

    input.currentHealth = 21.0;
    POE_CHECK(cyclone.TryBeginFromPowerAttack(true, false, true, 10.0, 10.0, 21.0, 20.0));
    const auto started = cyclone.Tick(input);
    POE_CHECK(started.startOar && started.consumeMagicka);
    POE_CHECK_NEAR(started.magickaToConsume, 10.0, 1e-9);
    POE_CHECK_NEAR(started.healthToConsume, 20.0, 1e-9);

    input.currentMagicka = 0.0;
    const auto renewal = cyclone.Tick(input);
    POE_CHECK(renewal.ended && renewal.areaHits && !renewal.consumeMagicka);
    POE_CHECK_NEAR(renewal.healthToConsume, 0.0, 1e-9);
}

POE_TEST("SkillSystem: hand cast checks life and dual-cast mana before advancing cooldown")
{
    const auto pack = LoadStage2Pack();
    const Config config;
    StatSnapshot snapshot;
    snapshot.poe2Passives = true;
    snapshot.poeMaxMana = 200.0;
    snapshot.expectedPoeMana = 100.0;
    snapshot.poeMaxLife = 60.0;
    auto& stats = snapshot.slotStats[0];
    stats.gemId = "Fireball";
    stats.kind = GemKind::Spell;
    stats.poeManaCost = 8.0;
    stats.poeLifeCost = 6.0;
    stats.cooldownSec = 0.5;
    std::array<SkillSlot, kSkillSlotCount> slots;
    slots[0].occupied = true;
    slots[0].gem = GemInstance{ 1, "Fireball", 1 };

    SkillSystem skills;
    POE_CHECK(!skills.TryBuildHandCastSpell(0, snapshot, slots, 20.0, 100.0, pack, config, 12.5, 120.0, 2.5));
    POE_CHECK(!skills.TryBuildHandCastSpell(0, snapshot, slots, 19.0, 100.0, pack, config, 13.0, 120.0, 2.5));
    POE_CHECK_NEAR(skills.RemainingCooldown(1), 0.0, 1e-9);
    const auto cast = skills.TryBuildHandCastSpell(0, snapshot, slots, 20.0, 100.0, pack, config, 13.0, 120.0, 2.5);
    POE_CHECK(cast && cast->usesHealthCost);
    POE_CHECK_NEAR(cast->skyrimMagickaCost, 20.0, 1e-9);
    POE_CHECK_NEAR(cast->skyrimHealthCost, 12.0, 1e-9);
    POE_CHECK_NEAR(skills.RemainingCooldown(1), 0.5, 1e-9);
}

POE_TEST("SkillSystem: triggered spell and guard power charge both resources together")
{
    const auto pack = LoadStage2Pack();
    Config config;
    config.enforceGemRequirements = false;
    Layer1Input layer;
    layer.slots[0].occupied = true;
    layer.slots[0].gem = GemInstance{ 1, "Cyclone", 1 };
    layer.slots[1].occupied = true;
    layer.slots[1].linkedAttackSlot = 0;
    layer.slots[1].gem = GemInstance{ 2, "SupportCastOnCriticalStrike", 1, 0, 0, 3,
        { GemInstance{ 3, "IceNova", 1 }, GemInstance{ 4, "ShockNova", 1 } } };
    layer.slots[2].occupied = true;
    layer.slots[2].gem = GemInstance{ 5, "MoltenShell", 1 };
    StatEngine engine;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    auto snapshot = *engine.GetSnapshot();
    snapshot.poe2Passives = true;
    snapshot.poeMaxMana = 200.0;
    snapshot.expectedPoeMana = 100.0;
    snapshot.poeMaxLife = 60.0;
    auto& triggered = snapshot.triggeredSpellStats.at(3);
    auto& guard = snapshot.slotStats[2];
    triggered.poeManaCost = guard.poeManaCost = 8.0;
    triggered.poeLifeCost = guard.poeLifeCost = 6.0;

    SkillSystem skills;
    POE_CHECK(!skills.TryTriggerOnCrit(0, snapshot, layer.slots, 7.0, 100.0, pack, config, 13.0, 120.0));
    POE_CHECK(!skills.TryTriggerOnCrit(0, snapshot, layer.slots, 8.0, 100.0, pack, config, 12.0, 120.0));
    POE_CHECK(skills.RoundRobinCursor(2) == 0);
    POE_CHECK_NEAR(skills.RemainingCooldown(3), 0.0, 1e-9);
    const auto cast = skills.TryTriggerOnCrit(0, snapshot, layer.slots, 8.0, 100.0, pack, config, 13.0, 120.0);
    POE_CHECK(cast && cast->spellInstanceId == 3);
    POE_CHECK_NEAR(cast->skyrimMagickaCost, 8.0, 1e-9);
    POE_CHECK_NEAR(cast->skyrimHealthCost, 12.0, 1e-9);
    POE_CHECK(skills.RoundRobinCursor(2) == 1);

    POE_CHECK(!skills.TryActivateMoltenShell(2, snapshot, layer.slots, 8.0, 100.0, 120.0, pack, config, 12.0, 120.0).ok);
    POE_CHECK(!skills.TryActivateMoltenShell(2, snapshot, layer.slots, 7.0, 100.0, 120.0, pack, config, 13.0, 120.0).ok);
    POE_CHECK(!skills.GuardSnapshot().active);
    const auto activation =
        skills.TryActivateMoltenShell(2, snapshot, layer.slots, 8.0, 100.0, 120.0, pack, config, 13.0, 120.0);
    POE_CHECK(activation.ok && skills.GuardSnapshot().active);
    POE_CHECK_NEAR(activation.skyrimMagickaCost, 8.0, 1e-9);
    POE_CHECK_NEAR(activation.skyrimHealthCost, 12.0, 1e-9);
}

POE_TEST("Cyclone rate keeps paid hits across slow frames, speed changes and insufficient resources")
{
    CycloneTickInput in;
    in.buttonHeld = true;
    in.timeBasedCost = true;
    in.poeAttackSpeedMult = 20;
    in.cycleMagickaCost = 2;
    in.currentMagicka = 1000;
    for (int fps : {4, 10, 24, 60, 144}) {
        CycloneStateMachine channel;
        POE_CHECK(channel.TryBeginFromPowerAttack(true, false, true, 1000, 2));
        POE_CHECK(channel.Tick(in).magickaToConsume == 2);
        in.deltaSec = 1.0 / fps;
        int hits = 0;
        double consumed = 0;
        for (int frame = 0; frame < fps; ++frame) {
            const auto out = channel.Tick(in);
            hits += out.areaHits;
            consumed += out.magickaToConsume;
        }
        POE_CHECK(hits == 20 && consumed == 40);
    }
    for (int fps : {4, 10, 24, 60, 144}) {
        CycloneStateMachine early;
        POE_CHECK(early.TryBeginFromPowerAttack(true, false, true, 1000, 2));
        in.deltaSec = 1.0 / fps;
        double paid = early.Tick(in).magickaToConsume;
        in.buttonHeld = false;
        int hits = 0;
        for (int i = 0; i < fps && early.Phase() == CyclonePhase::Channeling; ++i) {
            const auto tick = early.Tick(in);
            paid += tick.magickaToConsume;
            hits += tick.areaHits;
        }
        POE_CHECK(hits == 12 && paid == 24);
        POE_CHECK(early.Phase() == CyclonePhase::Outro);
        in.buttonHeld = true;
    }
    CycloneStateMachine changing;
    POE_CHECK(changing.TryBeginFromPowerAttack(true, false, true, 1000, 2));
    POE_CHECK(changing.Tick(in).startOar);
    in.deltaSec = 0.04;
    POE_CHECK(changing.Tick(in).areaHits == 1);
    in.poeAttackSpeedMult = 5;
    in.deltaSec = 0.08;
    const auto slower = changing.Tick(in);
    POE_CHECK(slower.magickaToConsume == 2 && slower.areaHits == 0);
    in.deltaSec = 0.03;
    POE_CHECK(changing.Tick(in).areaHits == 1);
    for (bool blood : {false, true}) {
        CycloneStateMachine poor;
        POE_CHECK(poor.TryBeginFromPowerAttack(true, false, true, 1000, 2));
        in.poeAttackSpeedMult = 20;
        in.currentHealth = 100;
        in.currentMagicka = 100;
        in.cycleHealthCost = blood ? 2 : 0;
        in.cycleMagickaCost = blood ? 0 : 2;
        POE_CHECK(poor.Tick(in).startOar);
        in.deltaSec = 0.25;
        in.currentMagicka = 2;
        in.currentHealth = 3;
        const auto last = poor.Tick(in);
        POE_CHECK(last.ended && last.areaHits == 2);
        POE_CHECK(last.magickaToConsume == in.cycleMagickaCost && last.healthToConsume == in.cycleHealthCost);
    }
}

POE_TEST("Cyclone channel bounds invalid speeds, stalled frames and sub-hit taps")
{
    for (const double speed : {0.0, -1.0, std::numeric_limits<double>::quiet_NaN(),
             std::numeric_limits<double>::infinity()}) {
        POE_CHECK_NEAR(CycloneStateMachine::ComputeCyclePeriod(speed, speed), 1.0 / 3.0, 1e-9);
    }
    CycloneStateMachine channel;
    CycloneTickInput in;
    in.buttonHeld = in.timeBasedCost = true;
    in.deltaSec = 0.5;
    in.currentMagicka = 10;
    in.cycleMagickaCost = 1;
    in.poeAttackSpeedMult = 20;
    POE_CHECK(channel.TryBeginFromPowerAttack(true, false, true, 10, 1));
    POE_CHECK(channel.Tick(in).magickaToConsume == 1);
    const auto stalled = channel.Tick(in);
    POE_CHECK(stalled.areaHits == 5 && stalled.magickaToConsume == 5);
    POE_CHECK_NEAR(channel.ElapsedSec(), 0.25, 1e-9);
    POE_CHECK(channel.ForceStop());
    in.minChannelSec = 0.01;
    in.buttonHeld = false;
    POE_CHECK(channel.TryBeginFromPowerAttack(true, false, true, 10, 1));
    POE_CHECK(channel.Tick(in).magickaToConsume == 1);
    const auto tap = channel.Tick(in);
    POE_CHECK(!tap.areaHits && !tap.consumeMagicka && channel.Phase() == CyclonePhase::Outro);
}
