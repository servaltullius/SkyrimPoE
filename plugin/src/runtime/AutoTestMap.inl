// AutoTest.cpp의 기존 H 이동·타격 도구와 보호된 세이브 세션을 사용한다.
enum class MapCheck {
    Setup,
    Death,
    T10,
    T11,
    Arena,
    FreeEntry,
    Reload,
    Physical,
    Magic,
    External,
    Fall,
    Exit,
    Recovery,
    ForcedExit,
    Drops,
    ArenaLeave
};
constexpr double kFallSettleSec = 5.0;
constexpr std::uint64_t kMagicRecastFrames = 30;
constexpr std::array kMapChecks{"M0_Gen1MapSetup",
                                "H4_DeathSpendsOneRevive",
                                "H5a_T10NoTribute",
                                "H5b_FirstT11Tribute",
                                "H6_T11TributeArenaClear",
                                "H15_FreeEntryAndReviveExhaustion",
                                "H17_LastReviveSaveLoadDeath",
                                "H19_PhysicalLethalBurst",
                                "H20_MagicLethalBurst",
                                "H21_OtherDeathMod",
                                "H27_FallKeepsRun",
                                "H29_OnlyArenaRefusesExitZone",
                                "M1_BossHealedAndContributionCleared",
                                "M2_ForcedMapExit",
                                "M3_GuaranteedWaystonesAndArenaExclusion",
                                "M4_LeaveArenaEndsRun"};
static_assert(kMapChecks.size() == static_cast<std::size_t>(MapCheck::ArenaLeave) + 1);

enum class MapStep {
    Open,
    Enter,
    Fall,
    Exit,
    Reenter,
    RequestReentry,
    Recovered,
    Burst,
    BurstReturn,
    Spend,
    Spent,
    SaveZero,
    ReloadZero,
    ZeroExit,
    ZeroOutside,
    FinalDeath,
    FinalReturn,
    Kill,
    Reward,
    ClearedReentry,
    T11Returned,
    Closed,
    ArenaExitHold,
    LeftArena
};
struct MapScene {
    MapStep step = MapStep::Open;
    MapStep afterReentry = MapStep::Enter;
    Clock::time_point since{};
    std::array<bool, kMapChecks.size()> checked{};
    std::optional<bool> godBefore, interceptBefore, dropsBefore;
    std::uint8_t tier = 1;
    std::uint64_t id = 0, requests = 0, clamps = 0, repeats = 0, saveSequence = 0, magicCastFrame = 0;
    RE::FormID bossId = 0;
    std::uint8_t beforeDeath = 0;
    std::size_t recoveries = 0, exitCount = 0;
    unsigned launched = 0;
    bool recovering = false, forced = false, returnedForFree = false, magic = false, sent = false;
    bool normalExitAllowed = false, normalExitAtZero = false, arenaHoldObserved = false, leftArenaTrial = false;
    bool arena = false, arenaPhase2 = false, arenaPhase3 = false;
    bool dropCountsOk = true;
    std::int32_t earnedTributes = 0, beforeLeaveTributes = 0;
    std::optional<HTributeCounts> tribute;
    std::array<std::int32_t, Core::kMaxMapTier> stones{};
    Clock::time_point firstHit{}, nextHit{};
};
MapScene g_mapScene;

void MapResult(MapCheck id, bool pass, std::string detail) {
    const auto index = static_cast<std::size_t>(id);
    if (!std::exchange(g_mapScene.checked[index], true))
        Check(kMapChecks[index], pass, detail);
}
int MapExpectedChecks() {
    return static_cast<int>(kMapChecks.size());
}
void FinishMapScenes(const std::string &reason) {
    auto &scene = g_mapScene;
    scene.step = MapStep::Closed;
    if (scene.godBefore)
        SetPlayerGodModeFlag(*scene.godBefore);
    if (scene.interceptBefore)
        std::atomic_ref(g_config->mapDeathInterceptEnabled).store(*scene.interceptBefore);
    if (scene.dropsBefore)
        g_config->enableLootDrops = *scene.dropsBefore;
    for (std::size_t i = 0; i < kMapChecks.size(); ++i) {
        MapResult(static_cast<MapCheck>(i), false, std::format("미실행. {}", reason));
    }
}
void MapNext(MapStep step) {
    g_mapScene.step = step;
    g_mapScene.since = Clock::now();
    g_mapScene.sent = false;
}
bool BeginMapScenes(RE::PlayerCharacter *player) {
    g_mapScene = {};
    auto &scene = g_mapScene;
    const auto load = SaveLoad::GetLastLoadDiagnostics();
    const auto features = Core::ActiveContentFeatures();
    const bool input = load.decision && load.decision->disposition == Core::SaveDisposition::Normal &&
                       load.collectionComplete && ModState::AllowsGameplay() && Core::ActiveContentGeneration() == 1;
    if (!input || !features.mapEntry || !features.mapDrops || !MapPackRuntime::UnavailableReason().empty() || !g_config ||
        !g_treeData || !g_statEngine || !g_queue || !g_killTracker || MapDeviceRuntime::IsActiveMapRun() ||
        MapDeviceRuntime::GetTravelStatus(player).inPackCell) {
        FinishAndScheduleQuit(std::format("입력 세이브·팩·초기 회차 확인. Normal={}, 지도 입장/드롭={}/{}, 팩 오류='{}'.",
                                          input, features.mapEntry, features.mapDrops, MapPackRuntime::UnavailableReason()));
        return false;
    }
    // 입력 세이브를 건드리지 않고 이 시험 월드에만 이정표와 첫 T11 보상 전 상태를 준비한다.
    SaveLoad::UpdateState([](PersistentState &state) {
        if (!state.tree.classSelected)
            (void)Core::PassiveTree::SelectClass(*g_treeData, state.tree, "cls.Warrior");
        state.tree.ascendancyMilestonesBitmask =
            (state.tree.ascendancyMilestonesBitmask | Core::kArena4PrerequisiteMask) & ~Core::kArena4MilestoneBit;
        state.atlas = {};
    });
    SaveLoad::SyncStateToStatEngine();
    const auto state = SaveLoad::GetStateCopy();
    const bool setup = state.tree.classSelected && !features.monsterPromotion && !features.starterCurrency;
    MapResult(MapCheck::Setup, setup,
              std::format("save='{}', class='{}', milestones={:X}, promotion={}, starterCurrency={}.", g_cfg.baselineSave,
                          state.tree.classContentId, state.tree.ascendancyMilestonesBitmask, features.monsterPromotion,
                          features.starterCurrency));
    if (!setup) {
        FinishAndScheduleQuit("지도 시험의 클래스·세대 게이트 준비 실패.");
        return false;
    }
    scene.godBefore = RE::PlayerCharacter::IsGodMode();
    SetPlayerGodModeFlag(true);
    scene.interceptBefore = std::atomic_ref(g_config->mapDeathInterceptEnabled).exchange(true);
    scene.dropsBefore = std::exchange(g_config->enableLootDrops, true);
    MapNext(MapStep::Open);
    return true;
}

// 시체 전리품이 바닥으로 옮겨지기도 하므로 세 보관 장소의 실제 수량을 함께 센다.
auto CountMapStones(RE::PlayerCharacter *player, RE::Actor *boss = nullptr, RE::TESObjectCELL *cell = nullptr) {
    std::array<std::int32_t, Core::kMaxMapTier> result{};
    std::map<RE::TESBoundObject *, std::size_t> tiers;
    for (std::size_t i = 0; i < FormIds::kMapItemForms.size(); ++i) {
        if (auto *item = FormIds::Lookup<RE::TESObjectMISC>(FormIds::kMapItemForms[i]))
            tiers.emplace(item, i);
    }
    for (auto *ref : {static_cast<RE::TESObjectREFR *>(player), static_cast<RE::TESObjectREFR *>(boss)}) {
        if (!ref) continue;
        for (const auto &[base, count] : ref->GetInventoryCounts()) {
            if (const auto tier = tiers.find(base); tier != tiers.end())
                result[tier->second] += count;
        }
    }
    if (!cell) return result;
    cell->ForEachReference([&](RE::TESObjectREFR *ref) {
        if (ref && !ref->IsDisabled() && !ref->IsDeleted()) {
            if (const auto tier = tiers.find(ref->GetBaseObject()); tier != tiers.end()) {
                result[tier->second] += std::max(1, static_cast<int>(ref->extraList.GetCount()));
            }
        }
        return RE::BSContainer::ForEachResult::kContinue;
    });
    return result;
}

// 타격을 보내기 전에 다음 프레임 주입을 예약한다. 치명타가 귀환을 예약해도 다음 타격은 이동 전에 한 번 더 엔진을 거친다.
void InjectMapHitNextFrame() {
    auto &scene = g_mapScene;
    if (!g_session.active || scene.step != MapStep::BurstReturn ||
        (std::chrono::duration<double>(Clock::now() - scene.firstHit).count() >= kMapBossKillWaitSec &&
         !MapDeviceRuntime::IsDeathEscapeInFlight())) return;
    auto *player = RE::PlayerCharacter::GetSingleton();
    auto *boss = RE::TESForm::LookupByID<RE::Actor>(scene.bossId);
    if (!player || player->IsDead() || !boss || !boss->Is3DLoaded() ||
        !MapDeviceRuntime::IsRunActive(scene.id) || player->GetParentCell() != boss->GetParentCell() ||
        !MapDeviceRuntime::IsPlayerInActiveMapCell()) return;
    g_queue->Enqueue(InjectMapHitNextFrame);
    if (scene.magic) {
        // 엔진은 같은 주문을 다시 걸 때 앞선 효과를 지우므로, 지속 피해가 돌 시간을 둔다.
        const auto frame = MainUpdateHook::EngineFrameCount();
        if (scene.launched != 0 && frame < scene.magicCastFrame + kMagicRecastFrames)
            return;
        scene.magicCastFrame = frame;
        scene.launched += ApplyHMagicHit(boss, player);
    } else {
        SkillExecution::DealWeaponHit(boss, player, false);
        ++scene.launched;
    }
    LogInfo(std::format("{} 주입 #{} frame={} requests={} clamp={} repeat={}.",
        scene.magic ? "H20" : "H19", scene.launched, MainUpdateHook::EngineFrameCount(),
        MapDeviceRuntime::GetDeathEscapeRequestCount() - scene.requests,
        CombatHooks::GetMapDeathDamageClampCount(scene.magic) - scene.clamps,
        CombatHooks::GetMapDeathRepeatClampCount(scene.magic) - scene.repeats));
}

void TickMapScenes(RE::PlayerCharacter *player) {
    using Step = MapStep;
    auto &scene = g_mapScene;
    const auto now = Clock::now();
    const auto elapsed = std::chrono::duration<double>(now - scene.since).count();
    const auto run = MapDeviceRuntime::GetActiveMapStateCopy();
    const auto travel = MapDeviceRuntime::GetTravelStatus(player);
    const bool inside = !travel.kind && MapDeviceRuntime::IsPlayerInActiveMapCell();
    const bool outside = !travel.kind && !travel.inPackCell;
    auto *boss = RE::TESForm::LookupByID<RE::Actor>(run.bossRefFormId);
    const auto *dungeon = MapPackRuntime::Manifest().ForRun(run);
    const auto *forms = MapPackRuntime::FindForms(dungeon);
    const auto fail = [&](std::string_view why) {
        FinishAndScheduleQuit(std::format("map 단계 {}, 원인 후보 {}. run={} T{} R{} inside={} pending={} boss={:08X}.",
                                          static_cast<int>(scene.step), why, run.runId, run.tier, run.revivesRemaining,
                                          inside, travel.kind.has_value(), run.bossRefFormId));
    };
    if (elapsed > kMapEntryWaitSec) {
        fail("엔진 이동·보스·저장 신호 시간 초과");
        return;
    }
    if (scene.step != Step::Burst && scene.step != Step::BurstReturn && scene.step != Step::ReloadZero)
        SetPlayerGodModeFlag(true);
    const auto reenter = [&](Step next) {
        scene.afterReentry = next;
        MapNext(Step::RequestReentry);
    };
    const auto lethal = [&]() {
        scene.beforeDeath = run.revivesRemaining;
        scene.requests = MapDeviceRuntime::GetDeathEscapeRequestCount();
        return MapDeviceRuntime::TryInterceptLethalHitFromHook(1, 1, g_queue->CurrentGeneration(), run.bossRefFormId);
    };
    switch (scene.step) {
    case Step::RequestReentry: {
        if (!outside || MapDeviceRuntime::IsDeathEscapeInFlight()) break;
        if (player->IsInCombat()) {
            StopPlayerCombatAndAlarms(player);
            break;
        }
        const auto action = MapDeviceRuntime::ReenterActiveMap(player);
        if (action.ok) MapNext(scene.afterReentry);
        else fail(action.message);
        break;
    }
    case Step::Open: {
        if (!outside || run.active)
            break;
        player->StopCombat();
        const auto action = scene.arena ? MapDeviceRuntime::OpenArena4(player) : OpenHMap(player, scene.tier, false);
        if (!action.ok) {
            fail(action.message);
            break;
        }
        MapNext(Step::Enter);
        break;
    }
    case Step::Enter:
        if (!inside || !boss || !forms || !dungeon)
            break;
        if (run.failed || run.revivesRemaining != (scene.arena ? 0 : 5)) {
            fail("초기 부활 횟수");
            break;
        }
        scene.id = run.runId;
        scene.bossId = run.bossRefFormId;
        if (scene.arena) {
            if (scene.leftArenaTrial) {
                // 요청이 없는 셀 이탈도 단판을 닫는다.
                if (!MoveToHOrigin(player, kHOutdoorStartMarker)) {
                    fail("강제 셀 이탈 배치");
                    break;
                }
                MapNext(Step::LeftArena);
                break;
            }
            if (MapDeviceRuntime::CountPlayerTributes(player) != scene.earnedTributes - 1) {
                fail("T11 공물 소비");
                break;
            }
            if (dungeon->autoExits.empty()) {
                fail("결투장 자동 출구 없음");
                break;
            }
            const auto &p = dungeon->autoExits.front().position;
            scene.exitCount = MapDeviceRuntime::GetExitZoneTravelCount();
            scene.arenaHoldObserved =
                MapDeviceRuntime::ExitZoneReturnRefusal().has_value() && !MapDeviceRuntime::ReenterActiveMap(player).ok;
            player->SetPosition({p[0], p[1], p[2]}, true);
            MapNext(Step::ArenaExitHold);
        } else if (scene.tier == Core::kMinMapTier) {
            std::atomic_ref(g_config->mapDeathInterceptEnabled).store(false);
            const auto count = MapDeviceRuntime::GetDeathEscapeRequestCount();
            const bool caught =
                MapDeviceRuntime::TryInterceptLethalHitFromHook(1, 1, g_queue->CurrentGeneration(), scene.bossId);
            std::atomic_ref(g_config->mapDeathInterceptEnabled).store(true);
            MapResult(MapCheck::External,
                      !caught && count == MapDeviceRuntime::GetDeathEscapeRequestCount() &&
                          MapDeviceRuntime::GetActiveMapStateCopy().revivesRemaining == run.revivesRemaining,
                      std::format("가로채기 끔, accepted={}, R={}, requests={}.", caught, run.revivesRemaining, count));
            if (!forms->entryMarker) {
                fail("낙하 탐침 입구 마커");
                break;
            }
            auto below = forms->entryMarker->GetPosition();
            constexpr float probeDepth = 256.0f;
            below.z = static_cast<float>(dungeon->navmeshMinZ - MapDeviceRuntime::GetFallMargin() - probeDepth);
            scene.recoveries = MapDeviceRuntime::GetFallRecoveryCount();
            if (!MapDeviceRuntime::MovePlayerToSpace(player, forms->cell, forms->entryMarker->GetWorldspace(), below,
                                                     forms->entryMarker->GetAngle())) {
                fail("낙하 탐침 이동");
                break;
            }
            MapNext(Step::Fall);
        } else
            MapNext(Step::Kill);
        break;
    case Step::Fall: {
        // 입구로 되돌아와 안정된 뒤에만 판정한다. 입구 이동이 실패해 대체 귀환하는 경로는 일반 귀환과 같다.
        const bool recovered = MapDeviceRuntime::GetFallRecoveryCount() != scene.recoveries && inside && dungeon &&
                               player->GetPosition().z > dungeon->navmeshMinZ - MapDeviceRuntime::GetFallMargin();
        if (!recovered || elapsed < kFallSettleSec)
            break;
        const auto *faction = FormIds::Lookup<RE::TESFaction>(FormIds::kMapDeathRulesFaction);
        const bool inDeathRulesFaction = faction && player->IsInFaction(faction);
        MapResult(MapCheck::Fall,
                  run.active && run.runId == scene.id && run.revivesRemaining == 5 && !run.bossRecoveryPending && inDeathRulesFaction,
                  std::format("입구 복귀 뒤 회차={}, R={}, 보스 회복 대기={}, 사망 규칙 세력 소속={}.", run.runId,
                              run.revivesRemaining, run.bossRecoveryPending, inDeathRulesFaction));
        MapNext(Step::Exit);
        break;
    }
    case Step::Exit:
        if (!inside || !boss || !dungeon)
            break;
        if (!boss->Is3DLoaded()) {
            player->MoveTo(boss);
            break;
        }
        // 플레이어 기여와 실제 손실을 남긴 뒤 같은 보스가 회복되는지 재입장 직후 확인한다.
        if (!scene.recovering) {
            auto *values = boss->AsActorValueOwner();
            const auto hit = std::max(1.0, static_cast<double>(values->GetActorValue(RE::ActorValue::kHealth)) * 0.2);
            (void)SkillExecution::DealDirectSkillDamage(boss, hit, Core::DamageType::Physical, true, true);
            if (boss->IsDead()) {
                fail("회복 탐침이 보스를 처치함");
                break;
            }
            if (!g_killTracker->GetActorRecordSnapshot(scene.bossId).playerContributed || BossHealthRatio(boss) >= 1.0)
                break;
            // 정상 귀환과 재입장이 끝날 때까지 자연 만료되지 않는 시험 감전.
            AilmentRuntime::ForceShockForTest(scene.bossId, 2 * kMapEntryWaitSec);
            if (AilmentRuntime::ShockDamageMultiplier(scene.bossId) <= 1.0) {
                fail("회복 전 감전 부여");
                break;
            }
            scene.recovering = true;
        }
        scene.normalExitAllowed = !MapDeviceRuntime::ExitZoneReturnRefusal();
        if (!scene.sent) {
            if (dungeon->autoExits.empty()) {
                const auto result = MapDeviceRuntime::ReturnPortal(player);
                if (!result.ok) {
                    fail(result.message);
                    break;
                }
            } else {
                const auto &p = dungeon->autoExits.front().position;
                player->SetPosition({p[0], p[1], p[2]}, true);
            }
            scene.sent = true;
        }
        MapNext(Step::Reenter);
        break;
    case Step::Reenter:
        if (!outside || MapDeviceRuntime::IsDeathEscapeInFlight())
            break;
        if (!run.active || run.runId != scene.id || !run.bossRecoveryPending || run.revivesRemaining != 5) {
            fail("무료 귀환과 보스 회복 대기");
            break;
        }
        reenter(Step::Recovered);
        break;
    case Step::Recovered: {
        if (!inside || !boss || run.bossRecoveryPending)
            break;
        const auto profile = MonsterRuntime::GetProfileCopy(run.bossRefFormId);
        const bool healed = BossHealthRatio(boss) >= 0.99 && (!profile || profile->currentEsSkyrim >= profile->maxEsSkyrim);
        if (!scene.forced) {
            MapResult(MapCheck::Recovery,
                      healed && run.bossRefFormId == scene.bossId && AilmentRuntime::ShockDamageMultiplier(scene.bossId) == 1.0 &&
                          !g_killTracker->GetActorRecordSnapshot(scene.bossId).playerContributed,
                      std::format("같은 보스={}, HP 비율={:.3f}, 감전 배율={}, 기여={}, R={}.", run.bossRefFormId == scene.bossId,
                                  BossHealthRatio(boss), AilmentRuntime::ShockDamageMultiplier(scene.bossId),
                                  g_killTracker->GetActorRecordSnapshot(scene.bossId).playerContributed,
                                  run.revivesRemaining));
            scene.returnedForFree = run.runId == scene.id && run.revivesRemaining == 5;
            scene.forced = true;
            if (!MoveToHOrigin(player, kHOutdoorStartMarker)) {
                fail("강제 이탈 요청");
                break;
            }
            MapNext(Step::Reenter);
        } else {
            if (!run.active || run.runId != scene.id || run.revivesRemaining != 5) {
                fail("보스 생존 중 강제 이탈 후 재입장·부활 잔량");
                break;
            }
            MapNext(Step::Burst);
        }
        break;
    }
    case Step::Burst: {
        if (!inside || !boss)
            break;
        if (!boss->Is3DLoaded() || player->GetPosition().GetDistance(boss->GetPosition()) > kTestIsolationRadius / 2) {
            player->MoveTo(boss);
            break;
        }
        if (HHasOtherNearbyHostile(player, boss)) {
            MapResult(scene.magic ? MapCheck::Magic : MapCheck::Physical, false,
                      "타격 미주입. 보스 외 적이 탐침 반경에 있어 실제 공격자를 구분할 수 없습니다.");
            if (scene.magic)
                MapNext(Step::Spend);
            else {
                scene.magic = true;
                MapNext(Step::Burst);
            }
            break;
        }
        if (!scene.sent) {
            boss->StartCombat(player);
            scene.sent = true;
        }
        const auto target = boss->GetActorRuntimeData().currentCombatTarget.get();
        if ((!target || target.get() != player) && elapsed < kHBurstReadyWaitSec)
            break;
        auto *values = player->AsActorValueOwner();
        if (!values) {
            fail("플레이어 체력 조회");
            break;
        }
        SetPlayerGodModeFlag(false);
        if (g_esPool)
            g_esPool->Clear();
        if (g_skillSystem)
            (void)g_skillSystem->TickGuardShield(kHOriginWaitSec, false);
        const auto hp = values->GetActorValue(RE::ActorValue::kHealth);
        if (hp > kHContractLowHealth)
            values->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, kHContractLowHealth - hp);
        scene.beforeDeath = run.revivesRemaining;
        scene.requests = MapDeviceRuntime::GetDeathEscapeRequestCount();
        scene.clamps = CombatHooks::GetMapDeathDamageClampCount(scene.magic);
        scene.repeats = CombatHooks::GetMapDeathRepeatClampCount(scene.magic);
        scene.firstHit = Clock::now();
        scene.launched = 0;
        MapNext(Step::BurstReturn);
        InjectMapHitNextFrame();
        break;
    }
    case Step::BurstReturn: {
        const auto request = MapDeviceRuntime::GetLastDeathEscapeRequest();
        if (!outside && elapsed < kMapBossKillWaitSec) break;
        if (MapDeviceRuntime::IsDeathEscapeInFlight() || (!outside && !inside))
            break;
        SetPlayerGodModeFlag(true);
            if (scene.magic) {
            // 남은 독이 다음 단계의 사망 횟수에 섞이지 않게 한다.
            auto *spell = RE::TESForm::LookupByID<RE::SpellItem>(kSprigganPoisonClawId);
            auto caster = boss ? boss->GetHandle() : RE::ActorHandle{};
            if (spell)
                player->AsMagicTarget()->DispelEffect(spell, caster);
        }
        const auto clamps = CombatHooks::GetMapDeathDamageClampCount(scene.magic) - scene.clamps;
        const auto repeats = CombatHooks::GetMapDeathRepeatClampCount(scene.magic) - scene.repeats;
        const bool accepted = request.count == scene.requests + 1 && request.attackerId == scene.bossId && request.acceptedAt >= scene.firstHit;
        const bool once = outside && run.runId == scene.id && !run.failed && run.revivesRemaining + 1 == scene.beforeDeath;
        MapResult(scene.magic ? MapCheck::Magic : MapCheck::Physical,
                  accepted && once && clamps > repeats && repeats > 0,
                  std::format("주입={}, clamp={}, repeat={}, 접수={}, R={}->{}, 후보={}.",
                      scene.launched, clamps, repeats, request.count - scene.requests, scene.beforeDeath, run.revivesRemaining,
                      !clamps ? "타격이 훅에 닿지 않음(다른 사망 대체 모드, 회피·막기)" :
                      !accepted ? "공격자 또는 중복 접수" : !once ? "귀환·차감 상태" :
                      !repeats ? "접수 후 셀을 떠나기 전 추가 실타격 미관측" : "없음"));
        if (scene.magic) {
            if (inside)
                MapNext(Step::Spend);
            else
                reenter(Step::Spend);
        } else {
            scene.magic = true;
            if (inside)
                MapNext(Step::Burst);
            else
                reenter(Step::Burst);
        }
        break;
    }
    case Step::Spend:
        if (!inside || !run.bossRefFormId || !run.revivesRemaining)
            break;
        if (!lethal()) {
            fail("사망 접수 거절");
            break;
        }
        MapNext(Step::Spent);
        break;
    case Step::Spent:
        if (!outside || MapDeviceRuntime::IsDeathEscapeInFlight())
            break;
        if (!run.active || run.runId != scene.id || run.revivesRemaining + 1 != scene.beforeDeath ||
            MapDeviceRuntime::GetDeathEscapeRequestCount() != scene.requests + 1 || !HAtSavedReturn(player, run)) {
            fail("사망 후 원위치·잔량·단일 접수");
            break;
        }
        MapResult(MapCheck::Death, true,
                  std::format("사망 귀환, R={}->{}, 요청 1회.", scene.beforeDeath, run.revivesRemaining));
        if (run.revivesRemaining)
            reenter(Step::Spend);
        else {
            MapResult(MapCheck::FreeEntry, scene.returnedForFree && !run.failed,
                      "정상 귀환·재입장 뒤 부활 5회 유지, 마지막 부활 차감 후 회차 유지.");
            MapNext(Step::SaveZero);
        }
        break;
    case Step::SaveZero: {
        if (!scene.sent) {
            if (player->IsInCombat()) {
                StopPlayerCombatAndAlarms(player);
                break;
            }
            const auto *manager = RE::BGSSaveLoadManager::GetSingleton();
            if (!manager || manager->GetRuntimeData().thread.isBusy)
                break;
            scene.saveSequence = SaveLoad::GetLastSaveDiagnostics().sequence;
            if (!RequestSessionSave(g_cfg.EffectiveOutSave())) {
                fail("R0 출력 슬롯 저장 요청");
                break;
            }
            scene.sent = true;
        }
        const auto &files = g_session.pendingSaveFiles;
        if (SaveLoad::GetLastSaveDiagnostics().sequence == scene.saveSequence || !files ||
            !SaveFileUpdated(files->ess, files->essBefore, g_session.pendingSaveRequestedAt) ||
            !SaveFileUpdated(files->cosave, files->cosaveBefore, g_session.pendingSaveRequestedAt))
            break;
        if (!RequestLoadSave(g_cfg.EffectiveOutSave())) {
            fail("R0 출력 슬롯 로드 요청");
            break;
        }
        MapNext(Step::ReloadZero);
        break;
    }
    case Step::ReloadZero: {
        {
            std::scoped_lock lock(g_msgMutex);
            if (!g_postLoadSignaled || !g_postLoadSucceeded)
                break;
        }
        if (!outside || !run.active)
            break;
        const auto versions = SaveLoad::GetLoadedMapRecordVersions();
        if (!run.bossRecoveryPending || run.runId != scene.id || run.revivesRemaining != 0 || versions.maps != 4 || versions.atlas != 2) {
            fail(std::format("R0 체크포인트 복원 불일치. 회복 대기={}, MAPS v{}, ATLS v{}",
                             run.bossRecoveryPending, versions.maps, versions.atlas));
            break;
        }
        BlockSessionManualSaves(*player);
        reenter(Step::ZeroExit);
        break;
    }
    case Step::ZeroExit: {
        if (!inside || !dungeon || !boss || boss->IsDead() || run.bossRecoveryPending)
            break;
        if (dungeon->autoExits.empty()) {
            fail("R0 일반 지도에 자동 출구 없음");
            break;
        }
        scene.normalExitAtZero =
            run.runId == scene.id && run.revivesRemaining == 0 && !MapDeviceRuntime::ExitZoneReturnRefusal();
        scene.exitCount = MapDeviceRuntime::GetExitZoneTravelCount();
        const auto &p = dungeon->autoExits.front().position;
        player->SetPosition({p[0], p[1], p[2]}, true);
        MapNext(Step::ZeroOutside);
        break;
    }
    case Step::ZeroOutside:
        if (!outside)
            break;
        scene.normalExitAtZero &= run.active && !run.failed && run.runId == scene.id && run.revivesRemaining == 0 &&
                                  MapDeviceRuntime::GetExitZoneTravelCount() > scene.exitCount;
        reenter(Step::FinalDeath);
        break;
    case Step::FinalDeath:
        if (!inside || run.bossRecoveryPending)
            break;
        if (run.revivesRemaining || !lethal()) {
            fail("R0 재입장 후 마지막 사망");
            break;
        }
        MapNext(Step::FinalReturn);
        break;
    case Step::FinalReturn:
        if (!outside || run.active || MapDeviceRuntime::IsDeathEscapeInFlight())
            break;
        MapResult(MapCheck::Reload, MapDeviceRuntime::GetDeathEscapeRequestCount() == scene.requests + 1,
                  "MAPS v4 R0과 회복 대기 복원, 무료 재입장 후 다음 사망에서 회차 종료.");
        scene.tier = 10;
        MapNext(Step::Open);
        break;
    case Step::ArenaExitHold:
        if (elapsed < kHExitZoneHoldSec)
            break;
        MapResult(MapCheck::Exit,
                  scene.normalExitAllowed && scene.normalExitAtZero && scene.arenaHoldObserved && inside &&
                      run.runId == scene.id && MapDeviceRuntime::GetExitZoneTravelCount() == scene.exitCount,
                  std::format("일반 R5 허용={}, R0 출구 귀환 및 재입장={}, 결투장 거절={}, 출구 이동 증가={}.",
                              scene.normalExitAllowed, scene.normalExitAtZero, scene.arenaHoldObserved,
                              MapDeviceRuntime::GetExitZoneTravelCount() - scene.exitCount));
        if (boss)
            player->MoveTo(boss); // 거절된 출구 구역을 벗어나야 처치 후 같은 출구에 다시 들어갈 수 있다.
        MapNext(Step::Kill);
        break;
    case Step::Kill: {
        if (!inside || !boss || !forms || !forms->cell || !forms->cell->IsAttached() || boss->GetParentCell() != forms->cell)
            break;
        if (!boss->Is3DLoaded()) {
            player->MoveTo(boss);
            break;
        }
        scene.tribute = CountMapBossTributes(player, boss, forms->cell);
        if (!scene.tribute) {
            fail("공물 실물 기준");
            break;
        }
        scene.stones = !scene.arena && scene.tier == 11 ? CountMapStones(player) : CountMapStones(player, boss, forms->cell);
        scene.nextHit = now;
        MapNext(Step::Reward);
        break;
    }
    case Step::Reward: {
        if (!boss || !forms || !forms->cell || !forms->cell->IsAttached() || boss->GetParentCell() != forms->cell) {
            fail("처치 보상 관찰 중 보스·부착 셀 참조 유실");
            break;
        }
        const bool testDyingReturn = !scene.arena && scene.tier == 11;
        if (!run.bossKilled) {
            if (now >= scene.nextHit && !boss->IsDead()) {
                if (scene.arena) {
                    const auto phase = MapDeviceRuntime::GetArena4BossPhaseStatusForAutoTest(scene.bossId);
                    scene.arenaPhase2 |= phase.completed == 2;
                    scene.arenaPhase3 |= phase.completed == 3;
                    if (phase.invulnerable) break;
                }
                (void)SkillExecution::DealDirectSkillDamage(boss, kHMapBossHitDamage, Core::DamageType::Physical, true, true);
                scene.nextHit = now + std::chrono::milliseconds(250);
            }
            if (testDyingReturn && (boss->IsDead() || MapDeviceRuntime::GetMapKillContext(scene.bossId, forms->cellId).judgedAtDeathStart)) {
                const auto action = MapDeviceRuntime::ReturnPortal(player);
                if (!action.ok) fail(action.message);
                else MapNext(Step::T11Returned);
            }
            break;
        }
        if (testDyingReturn) {
            fail("T11 사망 시작과 처치 확정 사이에 귀환을 접수하지 못함");
            break;
        }
        const auto state = SaveLoad::GetStateCopy();
        const auto trib = CountMapBossTributes(player, boss, forms->cell);
        if (!trib) {
            fail("처치 후 공물 실물 조회");
            break;
        }
        const auto after = CountMapStones(player, boss, forms->cell);
        int total = 0, allowed = 0;
        for (std::size_t i = 0; i < after.size(); ++i) {
            const auto delta = after[i] - scene.stones[i];
            total += delta;
            if (i + 1 == scene.tier || i == scene.tier)
                allowed += delta;
        }
        if (!scene.arena && total == 0 && elapsed < kMapBossKillWaitSec)
            break;
        scene.dropCountsOk &= scene.arena ? (total == 0) : (total == 1 && allowed == 1);
        const auto delta = trib->Total() - scene.tribute->Total();
        const bool cleared = state.atlas.completedTierMask & (1u << (scene.tier - 1u));
        if (scene.arena) {
            MapResult(MapCheck::Arena,
                      scene.arenaPhase2 && scene.arenaPhase3 &&
                          (state.tree.ascendancyMilestonesBitmask & Core::kArena4MilestoneBit),
                      std::format("T11 실물 공물로 입장, 2·3단계={}/{}, 이정표={:X}.", scene.arenaPhase2, scene.arenaPhase3,
                                  state.tree.ascendancyMilestonesBitmask));
            MapResult(MapCheck::Drops, scene.dropCountsOk,
                      std::format("T10·T11 보스 같은/상위 티어 한 장씩, 결투장 수량 변화={}.", total));
            if (!dungeon || dungeon->autoExits.empty() || MapDeviceRuntime::ExitZoneReturnRefusal()) {
                fail("보스 처치 후 출구 귀환");
                break;
            }
            const auto &p = dungeon->autoExits.front().position;
            player->SetPosition({p[0], p[1], p[2]}, true);
            MapNext(Step::Closed);
        } else if (scene.tier == 10) {
            MapResult(MapCheck::T10, cleared && !state.atlas.firstT11TributeGiven && delta == 0,
                      std::format("T10 첫 클리어={}, 공물 변화={}, 웨이스톤 변화={}.", cleared, delta, total));
            if (!MoveToHOrigin(player, kHOutdoorStartMarker)) fail("처치 후 강제 이탈 배치");
            else reenter(Step::ClearedReentry);
        }
        break;
    }
    case Step::ClearedReentry: {
        if (!inside || !forms || !boss) break;
        const auto loot = CountMapStones(player, boss, forms->cell);
        const auto gained = (loot[scene.tier - 1] - scene.stones[scene.tier - 1]) + (loot[scene.tier] - scene.stones[scene.tier]);
        const bool preserved = run.runId == scene.id && run.bossKilled && !run.endRequested && gained == 1;
        MapResult(MapCheck::ForcedExit, preserved, std::format("T1 생존 중 무료 재입장, T10 처치 후 재입장 id={}, 웨이스톤 변화={}.", run.runId, gained));
        if (!preserved) {
            fail("T10 강제 이탈 후 회차·보스·확정 드롭 복구");
            break;
        }
        const auto action = MapDeviceRuntime::ReturnPortal(player);
        if (!action.ok) fail(action.message);
        else MapNext(Step::Closed);
        break;
    }
    case Step::T11Returned: {
        if (!outside || run.active) break;
        const auto atlas = SaveLoad::GetStateCopy().atlas;
        const auto bag = CountMapStones(player);
        int total = 0;
        for (std::size_t i = 0; i < bag.size(); ++i) total += bag[i] - scene.stones[i];
        const auto allowed = (bag[scene.tier - 1] - scene.stones[scene.tier - 1]) + (bag[scene.tier] - scene.stones[scene.tier]);
        scene.dropCountsOk &= total == 1 && allowed == 1;
        scene.earnedTributes = MapDeviceRuntime::CountPlayerTributes(player);
        const auto tributeDelta = scene.earnedTributes - scene.tribute->bag;
        MapResult(MapCheck::T11, (atlas.completedTierMask & (1u << (scene.tier - 1))) && atlas.firstT11TributeGiven &&
                      tributeDelta == 1 && total == 1 && allowed == 1,
                  std::format("보스 사망 중 지도 탭 귀환. 가방 공물 +{}, 웨이스톤 +{} (T11·12 +{}), 지급 기록={}.",
                              tributeDelta, total, allowed, atlas.firstT11TributeGiven));
        MapNext(Step::Closed);
        break;
    }
    case Step::Closed:
        if (!outside || run.active)
            break;
        if (scene.arena) {
            auto *tribute = FormIds::Lookup<RE::TESObjectMISC>(FormIds::kAscendancy4Tribute);
            if (!tribute) {
                fail("강제 이탈 시험 공물 폼");
                break;
            }
            player->AddObjectToContainer(tribute, nullptr, 1, nullptr);
            scene.beforeLeaveTributes = MapDeviceRuntime::CountPlayerTributes(player);
            SaveLoad::UpdateState(
                [](PersistentState &state) { state.tree.ascendancyMilestonesBitmask &= ~Core::kArena4MilestoneBit; });
            scene.leftArenaTrial = true;
        } else if (scene.tier == 10)
            scene.tier = 11;
        else
            scene.arena = true;
        MapNext(Step::Open);
        break;
    case Step::LeftArena:
        if (!outside || run.active)
            break;
        {
            const auto after = MapDeviceRuntime::CountPlayerTributes(player);
            const auto reason = MapDeviceRuntime::GetLastEndReason();
            const bool rejected = !MapDeviceRuntime::ReenterActiveMap(player).ok;
            const auto *faction = FormIds::Lookup<RE::TESFaction>(FormIds::kMapDeathRulesFaction);
            const bool leftDeathRulesFaction = faction && !player->IsInFaction(faction);
            MapResult(MapCheck::ArenaLeave,
                      rejected && after + 1 == scene.beforeLeaveTributes && reason.find("실패") != std::string::npos && leftDeathRulesFaction,
                      std::format("결투장 강제 이탈 후 재입장 거절={}, 공물={}->{}, 종료 사유='{}', 사망 규칙 세력에서 빠짐={}.",
                                  rejected, scene.beforeLeaveTributes, after, reason, leftDeathRulesFaction));
        }
        g_session.completedNormally = true;
        FinishAndScheduleQuit("세대 1 지도 시험 종료.");
        break;
    }
}
