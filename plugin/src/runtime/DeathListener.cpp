#include "PCH.h"
#include "runtime/SpiritRuntime.h"
#include "runtime/RetinueRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/RunicWardRuntime.h"
#include "runtime/Gen1CharmRuntime.h"
#include "runtime/NativeAttackRuntime.h"
#include "runtime/DeathListener.h"
#include "runtime/DaggerSkillRuntime.h"
#include "runtime/FormIds.h"
#include "runtime/TotemRuntime.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/MapPackRuntime.h"
#include "runtime/ModState.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillBuffRuntime.h"
#include "runtime/SkillExecution.h"
#include "runtime/ElementalFieldRuntime.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/SwordSkillRuntime.h"
#include "runtime/UiBridge.h"
#include "runtime/WorldDropTracker.h"

#include "core/ContentFeatures.h"
#include "core/MapSystem.h"
#include "core/Config.h"
#include "core/RulesPack.h"

#include <cmath>
#include <mutex>
#include <random>
#include <unordered_map>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        // Skyrim.esm 표준 키워드: ActorTypeDragon (0x00035D59)
        constexpr RE::FormID kActorTypeDragonKeywordId = 0x00035D59;

        Core::KillTracker* g_killTracker = nullptr;
        Core::CommandQueue* g_queue = nullptr;
        const Core::Config* g_config = nullptr;
        Core::StatEngine* g_statEngine = nullptr;
        Core::CharmSystem* g_charmSystem = nullptr;
        RE::BGSKeyword* g_dragonKeyword = nullptr;
        bool g_installed = false;
        std::atomic<std::uint64_t> g_charmRechargeGateRejections{ 0 };

        [[nodiscard]] bool IsDragonActor(const RE::Actor* actor)
        {
            // U3 확정(2026-11-20): 전 모듈 단일 보스·드래곤 판정(SkillExecution 공용 헬퍼)
            return SkillExecution::IsDragonActor(actor) || (actor && g_dragonKeyword && actor->HasKeyword(g_dragonKeyword));
        }

        [[nodiscard]] bool HasLocationBossRefType(const RE::Actor* actor)
        {
            return SkillExecution::HasLocationBossRefType(actor);
        }

        [[nodiscard]] bool IsBossActor(const RE::Actor* actor)
        {
            // U3 확정: 일반 고유 NPC(IsUnique)는 보스로 오판하지 않고 LocTypeBoss 참조 타입만 보스로 판정
            return SkillExecution::HasLocationBossRefType(actor);
        }

        // Death-start can precede the reward claim by several seconds. Store the pre-cleanup
        // bleed and the impact location, never an actor pointer or a timer that survives load.
        struct DirectKill
        {
            std::uint64_t generation{}, run{};
            std::uint32_t life{};
            RE::FormID place{};
            RE::NiPoint3 origin{};
            double explosionDamage{};
            bool bleeding{}, fromExplosion{}, byTotem{};
        };

        std::mutex g_directKillMutex;
        std::unordered_map<RE::FormID, DirectKill> g_directKills;

        RE::FormID PlaceOf(const RE::Actor* actor)
        {
            const auto* world = actor ? actor->GetWorldspace() : nullptr;
            const auto* cell = actor ? actor->GetParentCell() : nullptr;
            return world ? world->GetFormID() : cell ? cell->GetFormID() : 0;
        }

        bool WasBleeding(RE::FormID id)
        {
            const auto state = AilmentRuntime::GetStateCopy(id);
            return (state && state->bleedRemaining > 0.0) || AilmentRuntime::IsApplyingBleed(id);
        }

        DirectKill CaptureDirectKill(RE::Actor* actor, std::uint64_t generation, std::uint32_t life,
            bool bleeding, bool fromExplosion)
        {
            const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            if (!stats || !stats->passiveAilments.choiceRules) return {};
            const auto& g = stats->passiveAilments.guardNodes;
            DirectKill hit;
            hit.bleeding = bleeding && g.bleedingKillLifePct > 0.0 && g.bleedingKillRage > 0.0;
            if (g.explosionChancePct > 0.0 && g.explosionLifePct > 0.0 && !fromExplosion) {
                const bool special = actor->HasKeywordString("ActorTypeUndead") || actor->HasKeywordString("ActorTypeDaedra");
                thread_local std::mt19937 rng(std::random_device{}());
                if (std::uniform_real_distribution<double>(0.0, 100.0)(rng) < g.ExplosionChance(special)) {
                    const double maximum = actor->GetActorValueMax(RE::ActorValue::kHealth);
                    if (std::isfinite(maximum) && maximum > 0.0) hit.explosionDamage = maximum * g.explosionLifePct / 100.0;
                }
            }
            if (!hit.bleeding && !hit.explosionDamage) return {};
            hit.generation = generation;
            hit.run = MapDeviceRuntime::GetActiveRunId();
            hit.life = life;
            hit.origin = actor->GetPosition();
            hit.place = PlaceOf(actor);
            return hit;
        }

        DirectKill TakeDirectKill(RE::FormID id)
        {
            std::scoped_lock lock(g_directKillMutex);
            auto entry = g_directKills.extract(id);
            return entry.empty() ? DirectKill{} : entry.mapped();
        }

        void ApplyDirectKill(const DirectKill& hit, RE::FormID victimId, const Core::StatSnapshot& stats)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!hit.place || hit.generation != CombatHooks::CombatGeneration() || !player || player->IsDead() ||
                !stats.passiveAilments.choiceRules || PlaceOf(player) != hit.place ||
                hit.run != MapDeviceRuntime::GetActiveRunId()) return;
            const auto claimed = g_killTracker->GetActorRecordSnapshot(victimId);
            if (!claimed.rewardClaimed || claimed.lifeGeneration != hit.life) return;
            const auto& g = stats.passiveAilments.guardNodes;
            if (hit.bleeding && g.bleedingKillLifePct > 0.0 && g.bleedingKillRage > 0.0) {
                PassiveRuntime::QueueInstantRecovery(stats.poeMaxLife * g.bleedingKillLifePct / 100.0, 0.0, hit.generation);
                PassiveRuntime::GainRage(stats, g.bleedingKillRage, hit.generation);
            }
            if (!(hit.explosionDamage > 0.0) || !(g.explosionChancePct > 0.0) || !(g.explosionLifePct > 0.0)) return;
            constexpr float radius = static_cast<float>(40 * Core::kPoe2ToSkyrimDistanceScale);
            SkillExecution::SpawnHarmlessVfx(hit.origin, FormIds::kVfxSlamBurst, {}, radius / 140.0f);
            for (const auto& other : SkillExecution::CollectHostileTargets(player, hit.origin, radius)) {
                if (!other || other->GetFormID() == victimId || PlaceOf(other.get()) != hit.place ||
                    TotemRuntime::IsTotem(other.get())) continue;
                if (hit.generation != CombatHooks::CombatGeneration() || MapDeviceRuntime::IsUninstallCleanupActive() ||
                    hit.run != MapDeviceRuntime::GetActiveRunId()) break;
                // A death can arrive inside DoDamage or after its return. Never hold the lock
                // across the engine call. A real pending kill (e.g. a bleed) replaces the marker.
                const auto id = other->GetFormID();
                {
                    DirectKill marker;
                    marker.generation = hit.generation;
                    marker.fromExplosion = true;
                    std::scoped_lock lock(g_directKillMutex);
                    auto [entry, inserted] = g_directKills.try_emplace(id, marker);
                    if (!inserted) {
                        if (entry->second.generation == hit.generation) continue;
                        entry->second = marker;
                    }
                }
                const bool dealt = SkillExecution::DealDirectSkillDamage(
                    other.get(), hit.explosionDamage, Core::DamageType::Physical, false);
                if (!dealt || !other->IsDead()) {
                    std::scoped_lock lock(g_directKillMutex);
                    if (const auto it = g_directKills.find(id); it != g_directKills.end() &&
                        it->second.fromExplosion && it->second.generation == hit.generation)
                        g_directKills.erase(it);
                }
            }
        }

        class DeathEventSink final : public RE::BSTEventSink<RE::TESDeathEvent>
        {
        public:
            static DeathEventSink& Get()
            {
                static DeathEventSink instance;
                return instance;
            }

            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESDeathEvent* event,
                RE::BSTEventSource<RE::TESDeathEvent>*) override
            {
                if (!event || !event->actorDying || !g_killTracker) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const auto generation = g_queue ? g_queue->CurrentGeneration() : 0;
                if (MapDeviceRuntime::IsUninstallCleanupActive()) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                auto* actor = event->actorDying->As<RE::Actor>();
                if (!actor || actor->IsPlayerRef() || TotemRuntime::IsTotem(actor)) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                const auto actorId = actor->GetFormID();
                auto* killer = event->actorKiller ? event->actorKiller->As<RE::Actor>() : nullptr;
                // A grace shot can outlive its turret. In that case DoDamage has a null
                // source, and the damage scope is the only evidence remaining at death start.
                const bool byTotem = RetinueRuntime::IsDealingDamage() || TotemRuntime::IsDealingDamage() || (killer && TotemRuntime::IsTotem(killer));
                const bool killedByPlayer = !byTotem && killer && killer->IsPlayerRef();
                const auto notifyDeath = [&] {
                    if (generation != CombatHooks::CombatGeneration() || SaveLoad::WorldGemGeneration() != 1) return;
                    SpiritRuntime::OnDeath(actor, killedByPlayer, generation);
                    RetinueRuntime::OnDeath(actor, generation);
                    ElementalFieldRuntime::OnDeath(actor, generation);
                    WarcryRuntime::OnDeath(actor, generation);
                    DaggerSkillRuntime::OnDeath(actor, killedByPlayer, generation);
                    if (killedByPlayer) SwordSkillRuntime::OnKill(actorId, generation, actor);
                };
                if (!event->dead) {
                    // 결정 179 개정: 지도·결투장 보스의 처치 판정은 치명타(사망 시작) 시점 기준이다.
                    {
                        const auto* startPlayer = RE::PlayerCharacter::GetSingleton();
                        const auto* startCell = startPlayer ? startPlayer->GetParentCell() : nullptr;
                        MapDeviceRuntime::NoteMapBossDeathStart(actorId, startCell ? startCell->GetFormID() : 0);
                    }
                    // 결정 114, 115: 사망 시작(dead=false) 시 소환/되살림/지배 상태 고정.
                    // 듀얼 SE+AE 안전 규칙: IsReanimated()는 반드시 AsActorState()를 거쳐 호출한다.
                    const auto* actorState = actor->AsActorState();
                    const bool isSummoned = actor->IsSummoned();
                    const bool isReanimated = actorState ? actorState->IsReanimated() : false;
                    const bool isCommanded = actor->IsCommandedActor();
                    const bool firstDeath = !g_killTracker->GetActorRecordSnapshot(actorId).deathStarted;
                    g_killTracker->OnDeathStart(actorId, isSummoned, isReanimated, isCommanded);
                    // 세대 1 전령은 죽는 동작을 기다리지 않고 결정타 순간에 발동한다. 자격은 처치 보상과 같은 기록(첫 적중 때 적대, 소환·되살림
                    // 제외)과 회차 상태로 본다.
                    // 결정타를 플레이어가 넣었을 때만(동료·환경이 마무리한 처치는 아님, 결정 323).
                    if (firstDeath) notifyDeath();
                    auto effects = NativeAttackRuntime::PrepareKillEffects(actor, firstDeath && killedByPlayer);
                    const auto record = g_killTracker->GetActorRecordSnapshot(actorId);
                    if (firstDeath && byTotem && !record.rewardClaimed) {
                        DirectKill marker;
                        marker.generation = generation;
                        marker.life = record.lifeGeneration;
                        marker.byTotem = true;
                        std::scoped_lock lock(g_directKillMutex);
                        g_directKills.insert_or_assign(actorId, marker);
                    }
                    if (firstDeath && killedByPlayer && record.wasHostileOnFirstHit && !record.deathExcluded && !record.rewardClaimed) {
                        PassiveRuntime::Record(Core::PassiveCondition::Kill, generation);
                        const bool bleeding = WasBleeding(actorId);
                        if (bleeding) PassiveRuntime::Record(Core::PassiveCondition::KilledBleeding, generation);
                        const auto marker = TakeDirectKill(actorId);
                        const auto hit = CaptureDirectKill(actor, generation, record.lifeGeneration, bleeding,
                            marker.fromExplosion && marker.generation == generation);
                        if (hit.place) {
                            std::scoped_lock lock(g_directKillMutex);
                            g_directKills.insert_or_assign(actorId, hit);
                        }
                        SkillBuffRuntime::OnKill(generation);
                        RunicWardRuntime::OnEnemy(actor, true, generation);
                        const auto runId = MapDeviceRuntime::GetActiveRunId();
                        if (effects && g_queue && (runId == 0 || MapDeviceRuntime::IsRunRewardable(runId))) {
                            g_queue->EnqueueForGeneration(generation, [effects = std::move(effects)]() {
                                if (!MapDeviceRuntime::IsUninstallCleanupActive()) {
                                    effects();
                                }
                            });
                        }
                    }
                    return RE::BSEventNotifyControl::kContinue;
                }

                auto directKill = TakeDirectKill(actorId);
                // 결정 114, 137(가): 사망 확정(dead=true) 시 보상 1회 지급.
                if (!g_config || !g_queue) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                auto* player = RE::PlayerCharacter::GetSingleton();
                const auto* playerCell = player ? player->GetParentCell() : nullptr;
                const std::uint32_t enemyLvl = actor->GetLevel();
                const std::uint32_t playerLvl = player ? player->GetLevel() : 1;
                const bool isDragon = IsDragonActor(actor);
                // 결정 116, 170 U-4: 사망 확정 때 희생자의 회차와 보상 조건을 함께 캡처한다.
                const auto confirmed = MapDeviceRuntime::ConfirmMapKill(actorId, playerCell ? playerCell->GetFormID() : 0);
                if (!confirmed) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const auto& mapKill = *confirmed;
                const bool isBoss = IsBossActor(actor) || mapKill.isBoss;
                const bool victimInMap = mapKill.runId != 0 || MapPackRuntime::OwnsCell(actor->GetParentCell());
                // 검수 M5 + 6단계: 이정표 보스 카운트는 오픈월드 바닐라 LocTypeBoss만 인정(동적 지도/결투장 보스는 아틀라스·4차 전용)
                const bool isMilestoneBoss = !isDragon && mapKill.runId == 0 && HasLocationBossRefType(actor);

                const auto* actorState = actor->AsActorState();
                const bool fallbackExcluded = actor->IsSummoned() ||
                    (actorState ? actorState->IsReanimated() : false) ||
                    actor->IsCommandedActor();

                const auto stateCopy = SaveLoad::GetStateCopy();
                // 지도 보스는 보상 자격 판정의 입력을 진단 로그로 남긴다. 청구 표시가 바뀌기 전에 기록을 떠 둔다.
                const bool logMapBossEligibility = mapKill.runId != 0 && mapKill.isBoss;
                const auto recordBeforeClaim = g_killTracker->GetActorRecordSnapshot(actorId);
                if (!recordBeforeClaim.deathStarted && !recordBeforeClaim.rewardClaimed) notifyDeath();
                const bool fromExplosion = directKill.fromExplosion && directKill.generation == generation;
                if (directKill.life != recordBeforeClaim.lifeGeneration || directKill.generation != generation)
                    directKill = {};
                // Confirmation can arrive after the damage scope has ended and the actor
                // has retired. Preserve attribution across that gap, independent of XP/loot.
                directKill.byTotem |= byTotem;
                const auto reward = g_killTracker->OnDeathConfirm(
                    actorId,
                    enemyLvl,
                    playerLvl,
                    isBoss,
                    isDragon,
                    stateCopy.exileLevel,
                    *g_config,
                    fallbackExcluded,
                    mapKill.rewardMonsterLevel,
                    SaveLoad::WorldGemGeneration());

                // 결정 119: 원시 Actor* 대신 ActorHandle을 캡처해 주 갱신에서 유효성 재확인
                const RE::ActorHandle corpseHandle = actor->GetHandle();

                // 검수 M5 & 4단계 검수 M2: reward.awarded가 참이면 XP가 0(유배자 Lv.100 등)이어도
                // 1~3차 보스 이정표 및 전리품 드랍 판정을 항상 수행한다.
                // 결정 176 ④: 허가 없이 회차 셀에 있거나 실패한 회차의 액터는 경험치·드랍·클리어를 주지 않는다.
                const bool mapRewardEligible = Core::MapSystem::IsMapKillRewardEligible(
                    reward.awarded, mapKill.rewardBlocked, mapKill.runFailed);
                const bool killRewardEligible = mapKill.arenaBossDeath
                    ? Core::MapSystem::IsArena4ClearEligible(mapRewardEligible, *mapKill.arenaBossDeath)
                    : mapRewardEligible;
                if (logMapBossEligibility) {
                    const auto& rec = recordBeforeClaim;
                    SKSE::log::info(
                        "DeathListener: map boss {:08X} run {} eligibility={} (awarded={}, contributed={}, "
                        "record[found={}, life={}, firstHostility={}, hostileOnFirstHit={}, contributed={}, deathStarted={}, "
                        "excluded={}, directHit={}, claimedBefore={}], fallbackExcluded={}, hostileNow={}, "
                        "rewardBlocked={} [playerCell={:08X}, permitted={:08X}, inActiveCell={}], runFailed={}, "
                        "judgedAtDeathStart={}, arena={}).",
                        actorId, mapKill.runId, killRewardEligible, reward.awarded, reward.playerContributed,
                        rec.found, rec.lifeGeneration, rec.firstHostilityRecorded, rec.wasHostileOnFirstHit,
                        rec.playerContributed, rec.deathStarted, rec.deathExcluded, rec.directHitActive, rec.rewardClaimed,
                        fallbackExcluded, player && actor->IsHostileToActor(player),
                        mapKill.rewardBlocked, mapKill.playerCellId, mapKill.permittedCellId, mapKill.playerInActiveCell,
                        mapKill.runFailed, mapKill.judgedAtDeathStart,
                        mapKill.arenaBossDeath
                            ? std::format("phase={}, invulnerable={}",
                                  static_cast<unsigned>(mapKill.arenaBossDeath->completedPhase),
                                  mapKill.arenaBossDeath->invulnerable)
                            : std::string("none"));
                }
                if (!killRewardEligible) {
                    const auto eligibility = reward.playerContributed ? MapKillReward::Ineligible : MapKillReward::NoPlayerContribution;
                    g_queue->EnqueueForGeneration(generation, [actorId, corpseHandle, runId = mapKill.runId, eligibility]() {
                        if (MapDeviceRuntime::IsUninstallCleanupActive()) {
                            return;
                        }
                        if (MapDeviceRuntime::IsRunActive(runId)) {
                            MapDeviceRuntime::OnActorKilled(actorId, runId, eligibility);
                        }
                        MonsterRuntime::OnActorReset(actorId);
                        auto corpsePtr = corpseHandle.get();
                        AilmentRuntime::OnActorKilled(actorId, corpsePtr.get(), false);
                    });
                    return RE::BSEventNotifyControl::kContinue;
                }
                // In a direct death with no start notification there was no earlier roll.
                if (!recordBeforeClaim.deathStarted && killedByPlayer && !directKill.byTotem)
                    directKill = CaptureDirectKill(actor, generation, recordBeforeClaim.lifeGeneration,
                        WasBleeding(actorId), fromExplosion);
                const bool hasXp = (reward.exileXpGained > 0 || reward.gemXpGained > 0);

                // 상태 갱신·드랍 판정·참 충전·전령 폭발·헤드헌터·스탯 재빌드·HUD 알림은 주 갱신 스레드 예약 큐로 넘긴다(결정 119).
                g_queue->EnqueueForGeneration(generation, [actorId, reward, hasXp, isBoss, isDragon, isMilestoneBoss, corpseHandle, mapKill, victimInMap, directKill]() {
                    if (!g_config || MapDeviceRuntime::IsUninstallCleanupActive()) {
                        return;
                    }
                    const auto currentRunId = MapDeviceRuntime::GetActiveRunId();
                    const bool activeRun = mapKill.runId != 0 && mapKill.runId == currentRunId;
                    const auto atlasTierMaskBeforeBoss = activeRun && mapKill.isBoss && mapKill.dropMapTier != 0
                        ? SaveLoad::GetStateCopy().atlas.completedTierMask : std::uint16_t{ 0 };
                    // 드랍이나 전령 등 후속 처치 효과가 실패해도 보스의 사망은 회차에 반영한다.
                    if (activeRun) {
                        MapDeviceRuntime::OnActorKilled(actorId, mapKill.runId, MapKillReward::Eligible);
                    }
                    auto corpsePtr = corpseHandle.get();
                    auto* victim = corpsePtr.get();
                    const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;

                    // 종료된 회차의 시체도 승격·상태이상·SpeedMult를 여기서 정리한다.
                    // 결정 179 개정: 치명타가 회차 실패보다 먼저였던 보스는 그 뒤 실패했어도 처치 효과와 드랍을 준다.
                    // 일반 몬스터는 쓰는 시점마다 회차 실패를 다시 본다(그 사이 치명타 훅이 실패를 표시할 수 있음).
                    const auto runRewardableNow = [&mapKill]() {
                        return mapKill.runId == 0 || (mapKill.judgedAtDeathStart
                            ? MapDeviceRuntime::IsRunActive(mapKill.runId)
                            : MapDeviceRuntime::IsRunRewardable(mapKill.runId));
                    };
                    const bool allowKillEffects = runRewardableNow();
                    // Direct hits record their confirmed ailment result before the queue runs.
                    // Read it before OnActorKilled clears the victim and propagates Ignite/Shock.
                    const bool wasChilledOrFrozen = allowKillEffects && AilmentRuntime::IsChilledOrFrozen(actorId);
                    const auto killedProf = MonsterRuntime::OnMonsterKilled(actorId, allowKillEffects && snap && snap->headhunter);
                    AilmentRuntime::OnActorKilled(actorId, victim, allowKillEffects && snap && snap->berekProlif);

                    if (mapKill.runId != 0 && !activeRun && currentRunId != 0) {
                        return;
                    }
                    // 5단계(결정 163, 164): 전령 폭발과 참 충전
                    if (allowKillEffects) {
                        if (!directKill.byTotem && snap && snap->poe2Passives) {
                            if (directKill.place && directKill.run == mapKill.runId)
                                ApplyDirectKill(directKill, actorId, *snap);
                            const auto& passives = snap->passiveAilments;
                            auto* player = RE::PlayerCharacter::GetSingleton();
                            auto* values = player && !player->IsDead() ? player->AsActorValueOwner() : nullptr;
                            if (values) {
                                const double maxLife = values->GetPermanentActorValue(RE::ActorValue::kHealth);
                                const double life = maxLife * (passives.lifeRecoveryOnKillPct / 100.0 +
                                    passives.lifeOnKill / std::max(1.0, snap->poeMaxLife));
                                const double mana = snap->poeMaxMana > 0.0
                                    ? values->GetPermanentActorValue(RE::ActorValue::kMagicka) *
                                        (passives.manaRecoveryOnKillPct / 100.0 + passives.manaOnKill / snap->poeMaxMana)
                                    : 0.0;
                                if (life > 0.0) values->RestoreActorValue(RE::ActorValue::kHealth, static_cast<float>(life));
                                if (mana > 0.0) values->RestoreActorValue(RE::ActorValue::kMagicka, static_cast<float>(mana));
                            }
                        }
                        // 세대 1 전령은 사망 시작에서 이미 발동했다(NativeAttackRuntime::PrepareKillEffects).
                        if (victim && snap && SaveLoad::WorldGemGeneration() == 0) {
                            if (snap->heraldOfIceActive && wasChilledOrFrozen) {
                                ProjectileRuntime::TriggerHeraldOfIceBurst(victim->GetPosition(), *snap);
                            }
                            if (snap->heraldOfAshActive) {
                                double overkillEst = 25.0;
                                if (auto* av = victim->AsActorValueOwner()) {
                                    const double curHp = static_cast<double>(av->GetActorValue(RE::ActorValue::kHealth));
                                    const double maxHp = std::max(1.0, static_cast<double>(av->GetPermanentActorValue(RE::ActorValue::kHealth)));
                                    overkillEst = (curHp < 0.0) ? std::max(-curHp, maxHp * 0.20) : (maxHp * 0.20);
                                }
                                ProjectileRuntime::TriggerHeraldOfAshBurst(victim->GetPosition(), overkillEst, *snap);
                            }
                        }

                        if (g_charmSystem) {
                            if (Core::ActiveContentFeatures().charms) {
                                g_charmSystem->OnKillRecharge(killedProf.rarity, isBoss, isDragon);
                                SaveLoad::PersistCharmSlotsFromSystem();
                            } else {
                                g_charmRechargeGateRejections.fetch_add(1, std::memory_order_relaxed);
                            }
                        }
                    }

                    Core::ExileLevelUpResult exileRes;
                    Core::GemLevelUpSummary gemRes;
                    std::uint32_t unlockedTier = 0;
                    std::uint32_t spiritGained = 0;
                    std::uint32_t bossCountAfter = 0;
                    std::uint32_t dragonCountAfter = 0;

                    if (hasXp || isDragon || isMilestoneBoss) {
                        SaveLoad::UpdateState([&](PersistentState& st) {
                            if (hasXp) {
                                exileRes = Core::KillTracker::ApplyExileXp(
                                    st.exileLevel,
                                    st.exileXp,
                                    st.unallocatedPassivePoints,
                                    reward.exileXpGained,
                                    *g_config);
                                gemRes = Core::KillTracker::ApplyGemXpToSlots(
                                    st.slots, reward.gemXpGained, SaveLoad::WorldGemGeneration());
                            }
                            if (isDragon) {
                                ++st.tree.dragonKillCount;
                            } else if (isMilestoneBoss) {
                                ++st.tree.bossKillCount;
                            }
                            bossCountAfter = st.tree.bossKillCount;
                            dragonCountAfter = st.tree.dragonKillCount;

                            const std::uint32_t prevMask = st.tree.ascendancyMilestonesBitmask;
                            if ((st.tree.dragonKillCount >= 1 || st.tree.bossKillCount >= 5) && (prevMask & 0x1u) == 0) {
                                st.tree.ascendancyMilestonesBitmask |= 0x1u;
                                unlockedTier = std::max(unlockedTier, 1u);
                            }
                            if ((st.tree.dragonKillCount >= 3 || st.tree.bossKillCount >= 15) && (prevMask & 0x2u) == 0) {
                                st.tree.ascendancyMilestonesBitmask |= 0x2u;
                                unlockedTier = std::max(unlockedTier, 2u);
                            }
                            if ((st.tree.dragonKillCount >= 6 || st.tree.bossKillCount >= 30) && (prevMask & 0x4u) == 0) {
                                st.tree.ascendancyMilestonesBitmask |= 0x4u;
                                unlockedTier = std::max(unlockedTier, 3u);
                            }
                            if (unlockedTier > 0) {
                                const auto& rules = Core::ActiveRuleValues();
                                spiritGained = Core::ComputeSpirit(st.tree.ascendancyMilestonesBitmask, rules, g_config) -
                                    Core::ComputeSpirit(prevMask, rules, g_config);
                            }
                        });
                    }

                    // 4~6단계(결정 16, 157~159, 164, 166): 지도·아틀라스 IIQ/IIR 반영 시체/바닥 드랍 + 지도/결투장 보스 처치 처리
                    if (runRewardableNow()) {
                        const bool gen1Maps = Core::ActiveContentGeneration() == 1;
                        double mapIiq = mapKill.bonusIiqPct;
                        double mapIir = mapKill.bonusIirPct + (snap ? snap->itemRarityPct : 0.0);
                        if (Gen1CharmRuntime::System()) {
                            // 세대 1의 고유급은 드롭 표와 같은 보스·용 판정으로 본다.
                            if (killedProf.rarity >= Core::MonsterRarity::Rare || isBoss || isDragon) {
                                Gen1CharmRuntime::TryTrigger(Core::Gen1CharmTrigger::RareOrUniqueKill);
                            }
                            // 스냅샷에 들어간 이전 호신부 수치를 현재 수치로 교체해 중복 적용을 막는다.
                            mapIir += Gen1CharmRuntime::ActiveBonuses().itemRarityPct -
                                (snap ? snap->gen1CharmItemRarityPct : 0.0);
                        }
                        const Core::Gen1MapDropContext dropSource{
                            .inMap = victimInMap,
                            .isArena = mapKill.isArena4,
                            .tier = mapKill.dropMapTier,
                            .effectiveMonsterLevel = reward.effectiveMonsterLevel,
                            .isBoss = victimInMap ? mapKill.isBoss : isBoss,
                            .isDragon = isDragon,
                            .rarity = killedProf.rarity,
                            .rewardEligible = true,  // 기여·사망 순서 판정과 주 스레드 회차 재검사를 통과
                        };
                        // 귀환이 이미 접수됐다면 종료 청소 전에 보스 전리품을 가방으로 보낸다.
                        const bool deliverToPlayer = mapKill.isBoss && (gen1Maps ? MapDeviceRuntime::IsReturningFromRun(mapKill.runId) :
                            MapDeviceRuntime::IsDeathEscapeInFlight());
                        const auto awardDrops = [&]() {
                            const auto curSt = SaveLoad::GetStateCopy();
                            if (!gen1Maps && dropSource.tier != 0) {
                                const auto mask = mapKill.isBoss ? atlasTierMaskBeforeBoss : curSt.atlas.completedTierMask;
                                mapIiq += Core::MapSystem::AtlasBonusIiqPct(mask);
                                mapIir += Core::MapSystem::AtlasBonusIirPct(mask);
                            }
                            const double tributeChance = gen1Maps
                                ? Core::Gen1TributeChance(dropSource, curSt.atlas.firstT11TributeGiven, curSt.tree.ascendancyMilestonesBitmask)
                                : static_cast<double>(Core::MapSystem::ShouldGuaranteeFirstTribute(
                                    activeRun, mapKill.isBoss, mapKill.rewardBlocked, mapKill.dropMapTier, curSt.atlas.firstTributeGiven));
                            const bool tributeCreated = WorldDropTracker::OnKillAwarded(
                                corpseHandle, dropSource, isBoss, mapIiq, mapIir, tributeChance, deliverToPlayer);
                            if (tributeChance == 1.0 && tributeCreated) {
                                SaveLoad::UpdateState([gen1Maps](PersistentState& st) {
                                    if (gen1Maps) {
                                        st.atlas.firstT11TributeGiven = true;
                                    } else {
                                        st.atlas.firstTributeGiven = true;
                                    }
                                });
                                RE::SendHUDMessage::ShowHUDMessage("[" POE_MOD_TITLE "] 4차 전직의 공물을 획득했습니다!");
                            }
                        };
                        if (gen1Maps && mapKill.isBoss) {
                            // 세이브 스냅샷은 실물과 ATLS 비트가 모두 반영된 뒤에만 캡처한다.
                            SaveLoad::RunSerializedTransaction(awardDrops);
                        } else {
                            awardDrops();
                        }
                    }
                    // 세대 1 황금 호신부는 이번 처치의 충전을 받기 전에 발동하고 드롭을 판정한다.
                    if (allowKillEffects) {
                        Gen1CharmRuntime::RechargeOnKill(killedProf.rarity, isBoss, isDragon);
                    }
                    // 보스 이정표의 최대 정신력 보상을 즉시 반영한다.
                    if (exileRes.levelsGained > 0 && SaveLoad::WorldGemGeneration() != 0) {
                        EquipmentSync::RefreshFromPlayerNow();
                    }
                    if (exileRes.levelsGained > 0 || gemRes.gemLevelsGained > 0 || unlockedTier > 0) {
                        SaveLoad::SyncStateToStatEngine();
                    }

                    if (exileRes.levelsGained > 0) {
                        if (!UiBridge::CanDrawHud()) {
                            const auto msg = std::format("[" POE_MOD_TITLE "] 유배자 레벨 {} 달성!", exileRes.newLevel);
                            RE::SendHUDMessage::ShowHUDMessage(msg.c_str());
                        }
                        SKSE::log::info("DeathListener: Exile leveled up to {} (+{} lvl, +{} XP, M_eff={}, mult={:.2f}).",
                            exileRes.newLevel, exileRes.levelsGained, reward.exileXpGained,
                            reward.effectiveMonsterLevel, reward.xpMultiplier);
                    }
                    if (gemRes.gemLevelsGained > 0) {
                        const auto msg = std::format("[" POE_MOD_TITLE "] 장착 젬 {}개 레벨 상승!", gemRes.gemLevelsGained);
                        RE::SendHUDMessage::ShowHUDMessage(msg.c_str());
                        SKSE::log::info("DeathListener: {} equipped gem level-up(s) (+{} gem XP).",
                            gemRes.gemLevelsGained, reward.gemXpGained);
                    }
                    if (unlockedTier > 0) {
                        const auto msg = std::format("[" POE_MOD_TITLE "] {}차 보스 이정표 달성! 전직 포인트 +2, 패시브 +2, 최대 정신력 +{}!", unlockedTier, spiritGained);
                        RE::SendHUDMessage::ShowHUDMessage(msg.c_str());
                        SKSE::log::info("DeathListener: Ascendancy milestone tier {} unlocked (dragons={}, bosses={}).",
                            unlockedTier, dragonCountAfter, bossCountAfter);
                    }
                });

                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            DeathEventSink() = default;
        };

        class ResetEventSink final : public RE::BSTEventSink<RE::TESResetEvent>
        {
        public:
            static ResetEventSink& Get()
            {
                static ResetEventSink instance;
                return instance;
            }

            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESResetEvent* event,
                RE::BSTEventSource<RE::TESResetEvent>*) override
            {
                if (ModState::AllowsGameplay() && event && event->object) {
                    const auto generation = g_queue ? g_queue->CurrentGeneration(Core::CommandQueue::Kind::Tracking) : 0;
                    const auto id = event->object->GetFormID();
                    if (auto* reset = event->object->As<RE::Actor>(); reset && TotemRuntime::IsTotem(reset))
                        return RE::BSEventNotifyControl::kContinue;
                    TakeDirectKill(id);
                    MapDeviceRuntime::ClearMapBossDeathStart(id);
                    if (g_killTracker) {
                        g_killTracker->OnActorReset(id);
                    }
                    if (g_queue) {
                        // 검수 Major 1: MonsterRuntime::OnActorReset도 Hasted SpeedMult 원복(엔진 API)을 수행하므로 주 갱신 큐로 이연
                        g_queue->EnqueueForGeneration(generation, Core::CommandQueue::Kind::Tracking, [id]() {
                            MonsterRuntime::OnActorReset(id);
                            AilmentRuntime::OnActorReset(id);
                            // 재검수 R-9: 리셋으로 엔진이 임시 수정치를 지웠으므로 맡겨 둔 원복(위 두 호출이 맡긴 것 포함)을 버린다.
                            SaveLoad::ForgetSpeedRevert(id);
                        });
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            ResetEventSink() = default;
        };
    }

    void DeathListener::ForgetKillRecords(std::span<const RE::FormID> actorIds)
    {
        if (!g_killTracker) {
            return;
        }
        for (const auto id : actorIds) {
            TakeDirectKill(id);
            g_killTracker->OnActorReset(id);
        }
    }

    bool DeathListener::Install(
        Core::KillTracker* killTracker,
        Core::CommandQueue* commandQueue,
        const Core::Config* config,
        Core::StatEngine* statEngine,
        Core::CharmSystem* charmSystem)
    {
        if (g_installed) {
            return true;
        }
        g_killTracker = killTracker;
        g_queue = commandQueue;
        g_config = config;
        g_statEngine = statEngine;
        g_charmSystem = charmSystem;
        g_dragonKeyword = RE::TESForm::LookupByID<RE::BGSKeyword>(kActorTypeDragonKeywordId);

        auto* holder = RE::ScriptEventSourceHolder::GetSingleton();
        if (!holder) {
            SKSE::log::error("DeathListener: ScriptEventSourceHolder unavailable.");
            return false;
        }
        holder->AddEventSink<RE::TESDeathEvent>(&DeathEventSink::Get());
        holder->AddEventSink<RE::TESResetEvent>(&ResetEventSink::Get());

        SaveLoad::AddRevertCallback([]() {
            if (g_killTracker) {
                g_killTracker->ClearOnRevert();
                std::scoped_lock lock(g_directKillMutex);
                g_directKills.clear();
            }
        });

        g_installed = true;
        SKSE::log::info("DeathListener: TESDeathEvent & TESResetEvent sinks registered.");
        return true;
    }

    DeathListener::GateStats DeathListener::GetGateStatsForTest() noexcept
    {
        return { g_charmRechargeGateRejections.load(std::memory_order_relaxed) };
    }
}
