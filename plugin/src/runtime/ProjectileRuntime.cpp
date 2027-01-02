#include "PCH.h"
#include "core/TotemCommands.h"
#include "runtime/BladePillarRuntime.h"
#include "runtime/BlastLight.h"
#include "core/BuffShow.h"
#include "core/DamageConversion.h"
#include "core/ProjectileStats.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/TotemRuntime.h"
#include "runtime/Addresses.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/BowExpansionRuntime.h"
#include "runtime/BowGemRuntime.h"
#include "runtime/CameraShake.h"
#include "runtime/CastShow.h"
#include "runtime/CombatHooks.h"
#include "runtime/FormIds.h"
#include "runtime/InfusionRuntime.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/NativeSpellRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/ElementalFieldRuntime.h"
#include "runtime/FieldScene.h"
#include "runtime/FieldSpellRuntime.h"
#include "runtime/HitImpact.h"
#include "runtime/SoundEffects.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <iterator>
#include <mutex>
#include <numbers>
#include <optional>
#include <random>
#include <ranges>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace SkyrimPoE::Runtime
{
    AilmentRuntime::SpellHit RollSpellHit(const Core::TriggeredSpellCast& cast,
        double damageRoll01, double critRoll01, double damageMultiplier,
        Core::TargetAilmentHitDamage& targetHit) noexcept;
    bool DealSpellHit(RE::Actor* target, const AilmentRuntime::SpellHit& hit,
        Core::DamageType dominantType, bool isDirectHit, const Core::TargetAilmentHitDamage& targetHit);
    std::size_t ExecuteSpellNova(const RE::NiPoint3& origin, float radius, const AilmentRuntime::SpellHit& hit,
        RE::FormID vfxId, Core::DamageType dominantType, const Core::TargetAilmentHitDamage& targetHit);

    namespace
    {
        using namespace ProjectileGeometry;
        using Clock = std::chrono::steady_clock;

        constexpr std::size_t kMaxTrackedShots = 256;
        constexpr std::uint8_t kMaxGeneration = 6;
        constexpr std::uint8_t kMaxAllyPassHops = 4;
        constexpr float kRelaunchLift = 35.0f;
        constexpr float kBaseNovaRadius = 350.0f;
        constexpr float kFireballSplashRadius = 210.0f;
        constexpr float kArcInitialRange = 1600.0f;
        // 세대 1 조준형 노바(얼음 폭발) 최대 사거리(화염구 사거리 120×10과 같은 1200 단위, 약 17m)
        constexpr float kGen1AimedNovaMaxRange = 1200.0f;
        // 비일시정지 시간 기준 투사체 추적 상한(C-26). 세대 1은 재발사를 넘어 센다.
        constexpr double kShotTrackingTtlSec = 8.0;
        // 세대 1 관통 투사체(모든 적 관통·주기 적중)의 재발사 상한(재발사 폭주 방지)
        constexpr std::uint8_t kMaxPassThroughGeneration = 32;
        // 관통 투사체가 아닌 세대 1 투사체가 시체를 지나갈 수 있는 횟수(관통 투사체는 kMaxPassThroughGeneration)
        constexpr std::uint8_t kMaxGen1CorpsePasses = 8;
        constexpr std::size_t kMaxPendingRepeats = 16;
        constexpr std::size_t kMaxPendingGen1Areas = 64;
        // 얼음 덩이 연출 투사체의 발사 높이(맞은 적의 발밑 기준)

        // P4b-2: 예약 때의 플레이어 위치 세계(실내는 셀, 실외는 월드스페이스). 실행 때 다르면 옛 좌표로 실행하지 않는다.
        struct Gen1WorldStamp
        {
            RE::FormID cell = 0;
            RE::FormID worldspace = 0;
            bool exterior = false;
        };

        // P4b-2: 세대 1 투사체 상태(재발사 때 그대로 넘겨 수명·사거리·주기 타이머가 관통마다 초기화되지 않게 한다)
        struct Gen1ShotState
        {
            bool active = false;
            Core::Gen1ProjectilePlan plan{};
            Core::Gen1PierceBudget pierce{};
            bool forked = false;
            bool split = false;
            double lifetimeRemainingSec = 0.0;  // plan.lifetimeSec > 0일 때만 씀
            double rangeRemainingSkyrim = 0.0;  // plan.maxRangeSkyrim > 0일 때만 씀
            double totalElapsedSec = 0.0;       // 재발사를 넘어 센 추적 시간(kShotTrackingTtlSec)
            double pulseAccumMs = 0.0;
            RE::NiPoint3 lastPos{};
            Core::ProjectileTravel travel;
            // 이번 발사(재발사 포함)의 원점·방향. 세대 1 투사체 폼은 중력 0이라 발사 방향이 곧 진행 방향이다.
            RE::NiPoint3 segmentOrigin{};
            RE::NiPoint3 launchDir{};
            // 엔진이 센 이 투사체의 생존 시간(초). 수명·주기 타이머를 게임 시간으로 진행하는 데 쓴다.
            double lastLivingSec = 0.0;
            // 첫 발사 때의 세계. 충돌·끝 처리 때 플레이어가 다른 세계로 옮겼으면 옛 좌표로 피해를 주지 않는다.
            Gen1WorldStamp world{};
            // 시체 통과 횟수(아군 통과와 따로 센다)
            std::uint8_t corpsePasses = 0;
            // PoE식 Spark 지그재그 주행·벽 반사 상태(AutoTest 표적 지정 시 false로 직선 유지)
            bool sparkErratic = false;
            double sparkTurnTimerSec = 0.0;
            std::uint8_t sparkWallBounces = 0;
            // 주입을 소모한 구형 번개: 지금까지 느려진 배율(재발사가 이어받음)과 다음 점화 지대까지의 시간
            double speedFactor = 1.0;
            double groundAccumMs = 0.0;
            // 한 번에 쏜 것들(갈라지고 튄 것까지)이 함께 쓰는 맞은 적 목록. 없으면 투사체마다 따로 센다.
            std::shared_ptr<std::vector<RE::FormID>> volleyHits;
        };

        constexpr std::uint8_t kMaxSparkWallBounces = 8;
        constexpr double kSparkTurnIntervalMinSec = 0.14;
        constexpr double kSparkTurnIntervalSpanSec = 0.12;
        constexpr float kSparkTurnAngleMinRad = 0.55f;
        constexpr float kSparkTurnAngleSpanRad = 0.45f;

        struct TrackedShot
        {
            std::uint64_t shotId = 0;
            RE::FormID projLocalId = 0;
            RE::ProjectileHandle handle{};
            Core::TriggeredSpellCast cast{};
            std::uint8_t remainingPierce = 0;
            std::uint8_t remainingChain = 0;
            bool canFork = false;
            bool alwaysPierce = false;
            std::uint8_t generation = 0;
            std::uint8_t allyPassHops = 0;
            bool isAimedPrimary = true;
            std::vector<RE::FormID> alreadyHit;
            double elapsedUnpausedSec = 0.0;
            bool impacted = false;
            Gen1ShotState gen1{};
            std::uint64_t bowShardShotId = 0;
            std::shared_ptr<Core::BowShardGroup> bowShardGroup;
            Core::BowShardLimits bowShardLimits;
            Core::BowCriticalHit bowShardCritical;
            bool sampleBowShardDirection = false;
        };

        struct PendingRepeatCast
        {
            Core::TriggeredSpellCast cast{};
            double remainingSec = 0.18;
            // 세대 1 메아리: 시전 때의 조준·중심을 그대로 쓴다(봉인 반복과 세대 0 반복은 실행 때 다시 조준).
            bool hasFixedAim = false;
            RE::NiPoint3 origin{};
            RE::NiPoint3 dir{};
            RE::NiPoint3 center{};
            // 세대 1 반복: 예약 때의 세계(다르면 버림)
            bool checkWorld = false;
            Gen1WorldStamp world{};
        };

        // 세대 1 지연 범위 피해(얼음 덩이 착지)
        struct PendingGen1Area
        {
            Core::TriggeredSpellCast cast{};
            std::size_t sourceIndex = 0;
            RE::NiPoint3 point{};
            double remainingSec = 0.0;
            Gen1WorldStamp world{};
            // 얼음 덩이 연출 투사체(SPOE_Proj_IceChunk). 폭발 없는 Lobber라 착지한 채 몇 분 남았다(2026-12-02 사용자 발견).
            // 피해를 처리하는 착지 시각에 함께 지운다. 연출 없이 예약한 범위(주기 적중 등)는 비어 있다.
            RE::ProjectileHandle chunk{};
            // 적에게 박힌 투사체의 폭발: 터질 때 그 적이 있는 자리에서 터지고 얼음 덩이를 이만큼 만든다.
            RE::ActorHandle lodgedIn{};
            std::uint8_t chunksAfter = 0;
        };
        // 돌발이 번진 폭발. 기다리는 동안 그 적을 따라간다.
        struct PendingAilmentBlast
        {
            Core::TriggeredSpellCast cast{};
            Core::AilmentKind consumed{};
            RE::ActorHandle host{};
            RE::NiPoint3 point{};
            double remainingSec = 0.0;
            std::uint8_t depth = 1;
            Gen1WorldStamp world{};
        };
        // 적에게서 적에게로 건너가는 중인 연쇄 번개. 한 번에 다 치지 않고 한 칸씩 친다.
        struct ArcRun
        {
            struct Head  // 줄기의 끝. 폭풍 갈래를 쓰면 여럿이다
            {
                RE::NiPoint3 at{};
                double length = 0.0;  // 시전자부터 지나온 거리
            };
            Core::TriggeredSpellCast cast{};
            RE::NiPoint3 aim{};
            std::vector<Head> heads;
            std::vector<RE::FormID> struck;
            unsigned chains = 0;
            unsigned hop = 0;  // 다음에 칠 칸. 0은 조준한 적
            double remainingSec = 0.0;
            double intervalSec = 0.0;
            std::uint64_t generation = 0;
            Gen1WorldStamp world{};
            std::optional<FieldScene> split;  // 첫 적에서 갈라진 뒤에는 그 장면 안에서만 이어진다
        };
        // 서리 화살침이 박힌 뒤 터질 때까지. 표에 값이 없다(결정 506 잠정).
        constexpr double kLodgedExplosionDelaySec = 0.5;

        Core::CommandQueue* g_queue = nullptr;
        Core::StatEngine* g_statEngine = nullptr;
        Core::SkillSystem* g_skillSystem = nullptr;
        const Core::DataPack* g_dataPack = nullptr;
        const Core::Config* g_config = nullptr;

        // 방향 C(결정 296): 바인딩된 스카이림 원본 주문 투사체(원본 0번 발·다중 투사체·관통·갈래·연쇄) 추적 상태
        struct TrackedNativeShot
        {
            bool metaFired = false;  // P4b-3: 재발사가 시전 출처를 이어받는다
            Core::NativeTempest tempest{};
            std::uint64_t shotId = 0;
            RE::SpellItem* spell = nullptr;
            RE::ProjectileHandle handle{};
            std::uint8_t remainingPierce = 0;
            double pierceChancePct = 0.0;
            bool canFork = false;
            std::uint8_t remainingChain = 0;
            std::uint8_t generation = 0;
            std::vector<RE::FormID> alreadyHit;
            double elapsedUnpausedSec = 0.0;
            bool impacted = false;
            // 결정 297: 이 투사체가 받는 적중 배율의 근거(power로 실어 보냄). 갈래 투사체는 관통 뒤를 물려받지 않는다.
            bool forked = false;
            unsigned piercedEnemies = 0;
            bool sealRepeat = false;
            // 처음 쏜 때(엔진 0번 발이면 그 발을 잡은 때)의 칸 배율과, 엔진이 준 기본 power(이중 시전 등). 재발사가 이어받는다.
            double afterChainMult = 1.0;
            double chainHitFactor = 1.0;
            double forkedMult = 1.0;
            double piercedMult = 1.0;
            double repeatMult = 1.0;
            float basePower = 1.0f;
            // 재발사 진행 방향(우리가 쏜 발은 발사 방향, 엔진 0번 발은 비워 두고 AddImpact 속도 방향을 씀).
            RE::NiPoint3 launchDir{};
            // 재발사 발은 맞은 적을 발사자로 쏘고, 첫 갱신으로 그 적을 벗어난 뒤 Tick에서 발사자를 플레이어로 되돌린다.
            bool restoreShooter = false;
            RE::NiPoint3 launchOrigin{};
        };

        std::mutex g_shotMutex;
        std::unordered_map<std::uint32_t, std::uint64_t> g_handleToShotId;
        std::unordered_map<std::uint64_t, TrackedShot> g_shots;
        std::unordered_map<std::uint32_t, std::uint64_t> g_nativeHandleToShotId;
        std::unordered_map<std::uint64_t, TrackedNativeShot> g_nativeShots;
        // AddImpact retires the flight before ProcessImpacts applies its spell. Keep the prior
        // pierces with the same bounded, versioned handle used for duplicate impact suppression.
        std::unordered_map<std::uint32_t, ProjectileRuntime::NativeImpact> g_nativeImpactedHandles;
        std::deque<std::uint32_t> g_nativeImpactedOrder;
        // Store the launch-time fork roll for engine-owned missiles. A bounded
        // list avoids retaining handles for shots that leave the world.
        Core::NativeSpellForks g_nativeForks;
        // 엔진 발은 DLL 발사 표에 없다. 갈래와 같은 수명 0·손·핸들 판정으로만 강화 기록을 남긴다.
        std::deque<std::pair<std::uint32_t, Core::NativeTempest>> g_nativeTempests;

        Core::NativeTempest NativeTempestLocked(std::uint32_t handle)
        {
            for (const auto& [key, bonus] : g_nativeTempests)
                if (key == handle) return bonus;
            return {};
        }

        bool MarkNativeHandleImpactedLocked(std::uint32_t handleVal, ProjectileRuntime::NativeImpact impact = {})
        {
            const auto [it, inserted] = g_nativeImpactedHandles.emplace(handleVal, impact);
            if (!inserted) {
                return false;
            }
            g_nativeImpactedOrder.push_back(handleVal);
            while (g_nativeImpactedOrder.size() > 512) {
                g_nativeImpactedHandles.erase(g_nativeImpactedOrder.front());
                g_nativeImpactedOrder.pop_front();
            }
            return true;
        }
        std::vector<PendingRepeatCast> g_pendingRepeats;
        std::vector<PendingGen1Area> g_pendingGen1Areas;
        std::vector<PendingAilmentBlast> g_pendingBlasts;
        std::vector<ArcRun> g_arcRuns;
        Core::LingerField g_lingering;  // 주 갱신 스레드에서만 쓴다
        // 세대 1 봉인(Unleash) 상태: 젬 인스턴스 ID별
        std::unordered_map<std::uint64_t, Core::Gen1SealState> g_seals;
        std::uint64_t g_nextShotId = 1;

        std::atomic<std::uint64_t> g_totalLaunched{ 0 };
        std::atomic<std::uint64_t> g_totalImpacts{ 0 };
        std::atomic<std::uint64_t> g_totalRelaunches{ 0 };
        RE::FormID g_testHitTarget = 0;
        std::atomic<RE::FormID> g_testHitTargetAtomic{ 0 };
        ProjectileRuntime::TestHitResult g_testHitResult;
        // 시험 표적이 지정된 동안만 남기는 세대 1 진단 로그의 남은 줄 수(SetHitTargetForTest가 채움)
        std::uint32_t g_gen1TraceBudget = 0;
        bool g_gen1Watch = false;
        std::vector<std::string> g_gen1Watched;
        constexpr std::uint32_t kGen1TraceLinesPerTest = 400;
        bool g_hookInstalled = false;

        std::mt19937_64& ProjRng()
        {
            static std::mt19937_64 rng(static_cast<std::uint64_t>(
                Clock::now().time_since_epoch().count()) ^ 0x99887766ULL);
            return rng;
        }

        AilmentRuntime::SpellHit RollProjectileSpellHit(const Core::TriggeredSpellCast& cast,
            double damageMult, Core::TargetAilmentHitDamage& targetHit)
        {
            if (const int forced = CombatHooks::GetTestCritOverride(); forced >= 0) {
                if (forced == 1 && cast.effectiveCritChancePct <= 0.0) {
                    auto forcedCast = cast;
                    forcedCast.effectiveCritChancePct = 100.0;
                    return RollSpellHit(forcedCast, 0.5, 0.0, damageMult, targetHit);
                }
                return RollSpellHit(cast, 0.5, forced == 1 ? 0.0 : 1.0, damageMult, targetHit);
            }
            std::uniform_real_distribution<double> u01(0.0, 1.0);
            return RollSpellHit(cast, u01(ProjRng()), u01(ProjRng()), damageMult, targetHit);
        }

        float ActorHorizontalClearance(RE::Actor* actor) noexcept
        {
            if (!actor) return 60.0f;
            const auto lo = actor->GetBoundMin();
            const auto hi = actor->GetBoundMax();
            const float r = std::clamp(std::max(hi.x - lo.x, hi.y - lo.y) * 0.5f, 20.0f, 110.0f);
            return r * 2.0f + 30.0f;
        }

        Gen1WorldStamp CurrentGen1WorldStamp() noexcept
        {
            Gen1WorldStamp stamp;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player ? player->GetParentCell() : nullptr;
            if (!cell) {
                return stamp;
            }
            stamp.cell = cell->GetFormID();
            stamp.exterior = cell->IsExteriorCell();
            const auto* worldspace = player->GetWorldspace();
            stamp.worldspace = worldspace ? worldspace->GetFormID() : 0;
            return stamp;
        }

        // 실외끼리는 같은 월드스페이스면 같은 세계(걸어서 셀이 바뀌어도 좌표가 이어진다), 그 밖에는 같은 셀이어야 한다.
        bool IsSameGen1World(const Gen1WorldStamp& stamp) noexcept
        {
            const auto current = CurrentGen1WorldStamp();
            if (stamp.cell == 0 || current.cell == 0) {
                return false;
            }
            if (stamp.exterior && current.exterior) {
                return stamp.worldspace != 0 && stamp.worldspace == current.worldspace;
            }
            return stamp.cell == current.cell;
        }

        // 세대 1 재발사 원점의 기준점: 이번 발사의 탄도(원점 + 방향 직선) 위에서 충돌 지점에 가장 가까운 점.
        // 매 재발사마다 높이를 올리지 않고 원래 탄도 높이를 유지한다(세대 0은 kRelaunchLift를 그대로 쓴다).
        RE::NiPoint3 Gen1TrajectoryPoint(const Gen1ShotState& state, const RE::NiPoint3& location) noexcept
        {
            const auto& d = state.launchDir;
            if (VecLen(d) < 0.5f) {
                return location;
            }
            const auto rel = location - state.segmentOrigin;
            const float t = std::max(0.0f, rel.x * d.x + rel.y * d.y + rel.z * d.z);
            return state.segmentOrigin + d * t;
        }

        // ---- P4b-2 진단: 시험 표적이 지정된 동안 정해진 줄 수까지 남긴다. 시험이 g_gen1Watch를 켜면 시험이 읽을 줄도 모은다 ----
        template <class... Args>
        void TraceGen1(std::format_string<Args...> fmt, Args&&... args)
        {
            std::string line;
            {
                std::scoped_lock lk(g_shotMutex);
                const bool logged = g_testHitTarget != 0 && g_gen1TraceBudget != 0;
                if (!logged && !g_gen1Watch) return;
                if (logged) --g_gen1TraceBudget;
                line = std::format(fmt, std::forward<Args>(args)...);
                if (g_gen1Watch) g_gen1Watched.push_back(line);
            }
            SKSE::log::info("Gen1Trace: {}", line);
        }

        std::string DescribeGen1Ref(RE::TESObjectREFR* ref, RE::PlayerCharacter* player)
        {
            if (!ref) {
                return "none";
            }
            const auto* base = ref->GetBaseObject();
            auto* actor = ref->As<RE::Actor>();
            std::string out = std::format("{:08X}(base {:08X}, type {})", ref->GetFormID(), base ? base->GetFormID() : 0u,
                static_cast<unsigned>(ref->GetFormType()));
            if (actor) {
                out += std::format(" actor dead={} ally={} hostile={} ghost={} disabled={}", actor->IsDead(),
                    player ? SkillExecution::IsAllyOfPlayer(player, actor) : false,
                    player ? actor->IsHostileToActor(player) : false, actor->IsGhost(), actor->IsDisabled());
            }
            if (player) {
                const auto d = ref->GetPosition() - player->GetPosition();
                out += std::format(" fromPlayer={:.0f}", std::sqrt(d.x * d.x + d.y * d.y));
            }
            return out;
        }

        Core::DamageType DominantDamageTypeOf(const Core::DamagePacket& pkt) noexcept
        {
            Core::DamageType best = Core::DamageType::Physical;
            double bestVal = -1.0;
            for (std::size_t i = 0; i < static_cast<std::size_t>(Core::DamageType::Count); ++i) {
                const double avg = pkt.byType[i].Average();
                if (avg > bestVal) {
                    bestVal = avg;
                    best = static_cast<Core::DamageType>(i);
                }
            }
            return best;
        }

        RE::FormID ProjectileLocalIdForGem(std::uint32_t generation, std::string_view gemId) noexcept
        {
            // 세대 1은 콘텐츠 ID → 투사체 폼 표(FormIds::kGen1SpellProjectiles), 세대 0은 기존 이름 분기 그대로.
            if (generation != 0) return generation == 1 ? FormIds::Gen1SpellProjectileFor(gemId) : 0;
            if (gemId == "Fireball") return FormIds::kProjFireball;
            if (gemId == "FreezingPulse") return FormIds::kProjFreezingPulse;
            if (gemId == "Spark") return FormIds::kProjSpark;
            // C-25: 알 수 없는 투사체 젬은 Fireball로 무음 대체하지 않고 0 반환
            return 0;
        }

        // TrueDirectionalMovement 2.2.6의 투사체 타겟 락온 훅(BSJobs 병렬 워커에서 호출)은
        // shooter == Player이고 desiredTarget이 비어 있을 때 DirectionalMovementHandler::_projectileTargets
        // (std::unordered_map)에 락 없이 emplace/rehash를 수행해 Spark·FrostDarts 같은 동시 다발 투사체에서
        // 버킷 자가 순환 무한루프(프리징)를 일으키고 산개 각도도 덮어쓴다.
        // SkyrimSE 1.6.1170의 MissileProjectile(alwaysHit=false, kUnk10=false, ShouldUseDesiredTarget=false)은
        // desiredTarget을 갱신에 쓰지 않으므로, 발사 직후 유효한 핸들(player)을 채워 TDM 개입을 막는다.
        void SuppressTdmTargetLockOverride(const RE::ProjectileHandle& handle, RE::PlayerCharacter* player)
        {
            if (!handle || !player) {
                return;
            }
            if (auto projPtr = handle.get()) {
                auto& rt = projPtr->GetProjectileRuntimeData();
                if (!rt.desiredTarget) {
                    rt.desiredTarget = player->CreateRefHandle();
                }
            }
        }

        bool LaunchSingleMissile(
            RE::FormID projLocalId,
            const RE::NiPoint3& origin,
            const RE::NiPoint3& dir,
            RE::Actor* shooter,
            const Core::TriggeredSpellCast& cast,
            std::uint8_t remPierce,
            std::uint8_t remChain,
            bool canFork,
            bool alwaysPierce,
            std::uint8_t generation,
            std::uint8_t allyPassHops,
            bool isAimedPrimary,
            std::vector<RE::FormID> alreadyHit,
            const Gen1ShotState* gen1State = nullptr, const Core::BowArrowHit* bowParent = nullptr,
            const std::shared_ptr<Core::BowShardGroup>& bowShardGroup = {})
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* baseProj = (projLocalId != 0) ? FormIds::Lookup<RE::BGSProjectile>(projLocalId) : nullptr;
            if (!player || !baseProj) {
                return false;
            }
            {
                std::scoped_lock lk(g_shotMutex);
                if (g_shots.size() >= kMaxTrackedShots) {
                    return false;
                }
            }

            const auto ndir = NormalizeVec(dir);
            const RE::Projectile::ProjectileRot angles{
                -std::asin(std::clamp(ndir.z, -1.0f, 1.0f)),
                std::atan2(ndir.x, ndir.y)
            };
            auto* const effectiveShooter = shooter ? shooter : player;
            RE::ProjectileHandle handle{};
            RE::Projectile::LaunchData data(baseProj, effectiveShooter, origin, angles);
            data.useOrigin = true;
            data.autoAim = false;
            // AE 1.6.1170 copies launch power to the projectile. Without a MagicItem,
            // MissileProjectile and GrenadeProjectile use that value in GetPowerSpeedMult.
            data.power *= static_cast<float>(cast.projectileSpeedMult * (gen1State ? gen1State->speedFactor : 1.0));
            RE::Projectile::Launch(&handle, data);
            if (!handle) {
                return false;
            }
            if (effectiveShooter == player) {
                SuppressTdmTargetLockOverride(handle, player);
            }

            TrackedShot shot{};
            shot.projLocalId = projLocalId;
            shot.handle = handle;
            shot.cast = cast;
            shot.remainingPierce = remPierce;
            shot.remainingChain = remChain;
            shot.canFork = canFork;
            shot.alwaysPierce = alwaysPierce;
            shot.generation = generation;
            shot.allyPassHops = allyPassHops;
            shot.isAimedPrimary = isAimedPrimary;
            shot.alreadyHit = std::move(alreadyHit);
            shot.elapsedUnpausedSec = 0.0;
            if (bowParent) {
                shot.bowShardShotId = bowParent->shotId;
                shot.bowShardGroup = bowShardGroup;
                shot.bowShardCritical = bowParent->criticalHit;
                shot.sampleBowShardDirection = SaveLoad::IsTestSessionOpen();
                shot.gen1.segmentOrigin = origin;
                shot.gen1.lastPos = origin;
                shot.gen1.world = CurrentGen1WorldStamp();
                const auto projectile = handle.get();
                if (!projectile) return false;
                auto& runtime = projectile->GetProjectileRuntimeData();
                runtime.range = static_cast<float>(bowParent->shot->gemStats->radiusSkyrim);
                runtime.power = data.power;
                const double speed = projectile->GetSpeed();
                const double lifetime = speed > 0.0 ? runtime.range / speed : kShotTrackingTtlSec;
                shot.bowShardLimits = { runtime.range, std::min(lifetime, kShotTrackingTtlSec) };
                shot.gen1.rangeRemainingSkyrim = runtime.range;
            }
            if (gen1State) {
                shot.gen1 = *gen1State;
                shot.gen1.active = true;
                shot.gen1.lastPos = origin;
                shot.gen1.segmentOrigin = origin;
                shot.gen1.launchDir = ndir;
                shot.gen1.lastLivingSec = 0.0;
            }
            const bool traceLaunch = shot.gen1.active;
            const auto shooterId = shooter ? shooter->GetFormID() : 0u;
            std::uint64_t launchedId = 0;
            const unsigned corpsePasses = shot.gen1.corpsePasses;

            {
                std::scoped_lock lk(g_shotMutex);
                shot.shotId = launchedId = g_nextShotId++;
                g_handleToShotId[handle.native_handle()] = shot.shotId;
                if (g_testHitTarget && shot.gen1.active && generation == 0 && allyPassHops == 0 && shot.gen1.corpsePasses == 0) {
                    ++g_testHitResult.launched;
                }
                g_shots[shot.shotId] = std::move(shot);
            }
            if (traceLaunch) {
                TraceGen1("launch {} shot={} form={:06X} gen={} hops={} corpses={} aimed={} shooter={:08X} origin=({:.0f},{:.0f},{:.0f}) dir=({:.3f},{:.3f},{:.3f})",
                    cast.gemId, launchedId, projLocalId, generation, allyPassHops, corpsePasses, isAimedPrimary, shooterId, origin.x, origin.y, origin.z,
                    ndir.x, ndir.y, ndir.z);
            }
            g_totalLaunched.fetch_add(1, std::memory_order_relaxed);
            if (generation > 0) {
                g_totalRelaunches.fetch_add(1, std::memory_order_relaxed);
            }
            return true;
        }

        // ---- P4b-2: 세대 1 피해원 적중 ----

        // 한 번 재생하는 모델은 모양이 정해져 있다. 부를 때마다 황금각만큼 돌려 연달아 나와도 같은 모양이 이어지지 않게 한다.
        RE::NiPoint3 NextModelFacing()
        {
            constexpr float kGoldenAngle = 2.39996f;
            static float turn = 0.0f;
            turn = std::fmod(turn + kGoldenAngle, 2.0f * std::numbers::pi_v<float>);
            return { std::sin(turn), std::cos(turn), 0.0f };
        }

        // 화염구의 폭발은 늘 카메라를 보는 낱장 그림이라 돌려도 같아 보인다. 그래서 터질 때마다 다음 모양을 쓴다.
        // 연기(DrawLinger)는 따로 띄우지만 방금 터진 불과 한 폭발이라 같은 모양을 쓴다.
        std::size_t g_fireballBlast = 0;

        bool IsFireball(std::string_view gemId) noexcept { return FormIds::Gen1SpellProjectileFor(gemId) == FormIds::kProjFireball; }

        // 화염구가 손을 떠나는 순간. 손에 모인 불과 발밑의 불길은 준비하는 동안 CastShow가 그린다.
        void DrawFireballCast(const RE::NiPoint3& hand, const RE::NiPoint3& dir)
        {
            if (g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) return;
            ModelEffects::Play(ModelEffects::kFireballHand, hand, CastShow::InFirstPerson() ? 0.5f : 1.0f, Core::kFireballHandSec, dir);
        }

        // 화염 화살이 몸이나 벽에 부딪힌 자리
        void DrawFireboltHit(const RE::NiPoint3& at, const RE::NiPoint3& dir)
        {
            if (g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) return;
            ModelEffects::Play(ModelEffects::kFireboltHit, at, 1.0f, Core::kFireboltHitSec, dir);
            SoundEffects::Play(SoundEffects::SoundCue::FireboltHit, at);
        }

        // 아무것도 맞히지 못한 화염구가 사거리 끝에서 꺼진다.
        void DrawFireballFizzle(const RE::NiPoint3& at, const RE::NiPoint3& dir)
        {
            if (g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) return;
            ModelEffects::Play(ModelEffects::kFireballFizzle, at, 1.0f, Core::kFireballFizzleSec, dir);
            SoundEffects::Play(SoundEffects::SoundCue::FireballFizzle, at);
        }

        // 범위·폭발 연출은 피해원의 주 피해 유형으로 고른다(젬 이름을 보지 않음).
        RE::FormID VfxForDamageType(Core::DamageType type) noexcept
        {
            switch (type) {
            case Core::DamageType::Fire: return FormIds::kVfxFireBurst;
            case Core::DamageType::Cold: return FormIds::kVfxIceNova;
            case Core::DamageType::Lightning: return FormIds::kVfxShockNova;
            default: return 0;
            }
        }

        [[nodiscard]] const Core::Gen1CastSource* Gen1SourceAt(const Core::TriggeredSpellCast& cast, int index) noexcept
        {
            return index >= 0 && static_cast<std::size_t>(index) < cast.gen1.sources.size()
                ? &cast.gen1.sources[static_cast<std::size_t>(index)] : nullptr;
        }

        struct Gen1RolledHit
        {
            AilmentRuntime::SpellHit hit;
            Core::TargetAilmentHitDamage targetHit;
            Core::DamageType domType = Core::DamageType::Physical;
            Core::DamageSourceRole role = Core::DamageSourceRole::Primary;
        };

        // 피해원 하나를 굴린다. damageMult는 적중 시점 배율(분기·관통 뒤, 아크 남은 연쇄).
        Gen1RolledHit RollGen1Hit(const Core::TriggeredSpellCast& cast, const Core::Gen1CastSource& source,
            double damageMult, double chainTravelSkyrim = -1.0, bool arcHop = false)
        {
            const auto view = Core::Gen1SourceHitCast(cast, source);
            Gen1RolledHit out;
            out.hit = RollProjectileSpellHit(view, damageMult, out.targetHit);
            if (source.isProjectile) {
                // Target-dependent damage can be re-evaluated at impact. Keep both hit scales
                // in sync while leaving the ailment and conditional source packets unchanged.
                out.hit.projectileHitFactor = Core::ProjectileHitFactor(cast.gen1.projectileProximity,
                    chainTravelSkyrim >= 0.0 ? chainTravelSkyrim : cast.gen1.projectileTravelSkyrim);
            }
            // Only the hit is reduced. Leave the packet used for ailments unchanged.
            out.hit.projectileHitFactor *= cast.gen1.ChainHitFactor(arcHop);
            out.hit.skyrimDamage *= out.hit.projectileHitFactor;
            out.hit.skyrimDamagePerPoe *= out.hit.projectileHitFactor;
            out.hit.poeDamage.skillAilments = source.ailments;
            out.hit.poeDamage.skillAilments.projectile = source.isProjectile;
            out.hit.poeDamage.skillPenetrationPct = cast.gen1.penetrationPct;
            out.domType = DominantDamageTypeOf(source.hitDamage);
            out.role = source.role;
            return out;
        }

        struct Gen1DealResult
        {
            bool dealt = false;
            bool watched = false;  // 시험 지정 표적
            double hpLost = 0.0;
        };

        // 굴린 적중을 대상 하나에 적용하고, 시험 표적이 지정돼 있으면 젬·역할별로 기록한다.
        Gen1DealResult DealGen1RolledHit(RE::Actor* target, const Gen1RolledHit& rolled, bool isDirectHit, std::string_view gemId)
        {
            Gen1DealResult out;
            RE::FormID testTarget = 0;
            {
                std::scoped_lock lk(g_shotMutex);
                testTarget = g_testHitTarget;
            }
            out.watched = testTarget != 0 && target && target->GetFormID() == testTarget;
            auto* values = out.watched ? target->AsActorValueOwner() : nullptr;
            const double hpBefore = values ? values->GetActorValue(RE::ActorValue::kHealth) : 0.0;
            out.dealt = DealSpellHit(target, rolled.hit, rolled.domType, isDirectHit, rolled.targetHit);
            if (out.dealt && values) {
                out.hpLost = hpBefore - values->GetActorValue(RE::ActorValue::kHealth);
            }
            if (testTarget != 0 && out.dealt) {
                std::scoped_lock lk(g_shotMutex);
                if (g_testHitTarget == testTarget) {
                    auto& rows = g_testHitResult.gen1Hits;
                    auto it = std::ranges::find_if(rows, [&](const auto& row) { return row.gemId == gemId && row.role == rolled.role; });
                    if (it == rows.end()) {
                        rows.push_back({ std::string(gemId), rolled.role });
                        it = std::prev(rows.end());
                    }
                    it->minSkyrimDamage = it->hits == 0 ? rolled.hit.skyrimDamage : std::min(it->minSkyrimDamage, rolled.hit.skyrimDamage);
                    it->maxSkyrimDamage = it->hits == 0 ? rolled.hit.skyrimDamage : std::max(it->maxSkyrimDamage, rolled.hit.skyrimDamage);
                    ++it->hits;
                    if (const auto id = target->GetFormID();
                        it->actorIds.size() < 16 && std::ranges::find(it->actorIds, id) == it->actorIds.end()) {
                        it->actorIds.push_back(id);
                    }
                    it->crits += rolled.hit.isCrit ? 1u : 0u;
                    it->skyrimDamage += rolled.hit.skyrimDamage;
                    if (out.watched) {
                        if (it->targetHits == 0) {
                            it->firstTargetHpLost = out.hpLost;
                        }
                        ++it->targetHits;
                        it->targetHpLost += out.hpLost;
                    }
                }
            }
            return out;
        }

        void CountGen1ForTest(unsigned ProjectileRuntime::TestHitResult::*counter, unsigned amount = 1)
        {
            std::scoped_lock lk(g_shotMutex);
            if (g_testHitTarget != 0) {
                g_testHitResult.*counter += amount;
            }
        }

        struct Gen1AreaOutcome
        {
            std::size_t hits = 0;
            bool elementalCrit = false;
            std::vector<RE::NiPointer<RE::Actor>> landed;
        };

        // 중심 반경 안의 적대 대상에게 피해원 하나를 적용한다(한 번 굴린 적중을 모두에게, 세대 0 노바와 같은 규칙).
        // directTarget: 조준형 노바에서 크로스헤어가 직접 짚은 살아 있는 비아군 표적. 아직 비적대여도 선제 직격(isDirectHit=true) 허용.
        Gen1AreaOutcome ExecuteGen1Area(const Core::TriggeredSpellCast& cast, const Core::Gen1CastSource& source,
            const RE::NiPoint3& center, float radius, RE::FormID vfxId, double damageMult,
            RE::NiPointer<RE::Actor> directTarget = {}, const FieldScene* fieldScene = nullptr,
            Core::StormTargetWindow* rain = nullptr, const RE::NiPoint3& travel = {})
        {
            Gen1AreaOutcome out;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded() || player->IsDead()) {
                return out;
            }
            // 투사체는 공중에서 터진다. 바닥에 까는 얼음 파동을 그 높이에 두면 허공에 뜨므로, 공중에는 눈과 김을, 그 아래 바닥에는 깨진 얼음판을 그린다.
            constexpr float kAboveFloor = 24.0f;
            const bool frost = vfxId == FormIds::kVfxIceNova && cast.gemId != "gem.IceNova" && std::isfinite(radius) && radius > 0.0f &&
                g_testHitTargetAtomic.load(std::memory_order_acquire) == 0;
            const bool airborne = frost && (cast.gemId == "gem.FrostBolt" || center.z - ProjectileRuntime::GroundZ(player, center) > kAboveFloor);
            if (vfxId == FormIds::kVfxFireBurst && IsFireball(cast.gemId) && std::isfinite(radius) && radius > 0.0f &&
                g_testHitTargetAtomic.load(std::memory_order_acquire) == 0) {
                // 모델을 바로 띄워 부딪힌 순간과 불덩이 사이가 비지 않게 한다.
                g_fireballBlast = (g_fireballBlast + 1) % std::size(ModelEffects::kFireballBlasts);
                ModelEffects::Play(ModelEffects::kFireballBlasts[g_fireballBlast].burst, center, radius / ModelEffects::kModelRadius, Core::kFireballBurstSec, NextModelFacing());
                BlastLight::Flash(center + RE::NiPoint3{ 0.0f, 0.0f, 0.4f * radius }, 10.0f * radius);
                if (SoundEffects::Has(SoundEffects::SoundCue::FireballBurst)) {
                    SoundEffects::Play(SoundEffects::SoundCue::FireballBurst, center);
                    SoundEffects::Play(SoundEffects::SoundCue::FireballBoom, center);
                } else {
                    SkillExecution::SpawnHarmlessVfx(center, vfxId, {}, 0.2f, 1.15f, 0.08f);  // 소리만 얻을 만큼 작게 겹친다
                }
            } else if (airborne) {
                const auto from = center - player->GetPosition();
                ModelEffects::Play(ModelEffects::kFrostBurst, center, 0.6f * radius / ModelEffects::kModelRadius, Core::kFrostBurstSec, NextModelFacing());
                ProjectileRuntime::DrawFrostFloor(ProjectileRuntime::FrostFloor::Crust, center, from, radius);
                SkillExecution::SpawnHarmlessVfx(center, vfxId, {}, 0.2f, 1.15f);  // 소리와 빛만 얻을 만큼 작게 겹친다
            } else {
                // 화염 폭풍은 1초에 다섯 번 넘게 터진다. 폭발마다 긴 소리가 겹치면 굉음 하나로 뭉치고, 모두 빼면 불덩이가 가볍게 들린다.
                SkillExecution::SpawnAreaVfx(center, vfxId, radius, rain ? 0.9f : 0.0f);
            }
            if (!std::isfinite(radius) || radius <= 0.0f) {
                return out;
            }
            // 피해가 다른 원소로 바뀌어 폭발의 색이 달라졌으면 원래 원소의 여운을 남기지 않는다.
            if (const auto linger = Core::LingerOf(cast.gemId); linger &&
                vfxId == VfxForDamageType(*linger == Core::LingerKind::Ice || *linger == Core::LingerKind::Frost ? Core::DamageType::Cold : Core::DamageType::Fire)) {
                ProjectileRuntime::DrawLinger(*linger, center, radius);
            }
            if (cast.gemId == "gem.IceNova") CameraShake::Play(Core::ShakeKind::IceNova, center);
            std::optional<HitImpact::Blast> blast;
            if (IsFireball(cast.gemId)) blast.emplace(center, travel);
            const auto rolled = RollGen1Hit(cast, source, damageMult);
            FieldSpellRuntime::ContactArea(cast, center, radius, rolled.hit.poeDamage.TotalAverage());
            if (rolled.hit.poeDamage.byType[static_cast<std::size_t>(Core::DamageType::Fire)].Average() > 0)
                BowExpansionRuntime::IgniteArea(center, radius, fieldScene ? fieldScene->generation : CombatHooks::CombatGeneration());
            const bool elementalCrit = rolled.hit.isCrit && Core::HasElementalHitDamage(rolled.hit.poeDamage);
            std::string victims;
            bool directAlreadyTried = false;
            const RE::FormID directId = directTarget ? directTarget->GetFormID() : 0u;
            // 지면 주문은 파동과 같은 월드·지도 소유 검사를 거치며 조준 직격 예외를 쓰지 않는다.
            auto targets = fieldScene ? fieldScene->Collect(center, radius) :
                SkillExecution::CollectHostileTargets(player, center, radius);
            for (auto& victim : targets) {
                if (!victim) continue;
                if (fieldScene) {
                    if (*fieldScene != FieldScene::Current()) break;
                    if (!fieldScene->Eligible(victim.get())) continue;
                }
                if (directId != 0 && victim->GetFormID() == directId) {
                    directAlreadyTried = true;
                }
                if (rain && !rain->Ready(victim->GetFormID())) continue;
                const bool dealt = DealGen1RolledHit(victim.get(), rolled, false, cast.gemId).dealt;
                if (rain && dealt) rain->Record(victim->GetFormID());
                victims += std::format(" {:08X}{}", victim->GetFormID(), dealt ? "" : "(not dealt)");
                if (dealt) {
                    ++out.hits;
                    out.elementalCrit |= elementalCrit;
                    out.landed.push_back(std::move(victim));
                }
            }
            if (!fieldScene && directTarget && !directAlreadyTried) {
                if (std::abs(directTarget->GetPositionZ() - center.z) <= SkillExecution::kVerticalHeightLimit &&
                    ProjectileGeometry::DistanceToBody(center, directTarget.get()) <= radius) {
                    const bool dealt = DealGen1RolledHit(directTarget.get(), rolled, true, cast.gemId).dealt;
                    victims += std::format(" {:08X}(direct{})", directId, dealt ? "" : " not dealt");
                    if (dealt) {
                        ++out.hits;
                        out.elementalCrit |= elementalCrit;
                        out.landed.push_back(std::move(directTarget));
                    }
                }
            }
            const auto fromPlayer = center - player->GetPosition();
            TraceGen1("area {} role={} center=({:.0f},{:.0f},{:.0f}) fromPlayer={:.0f} radius={:.0f} hits={} targets:{}",
                cast.gemId, static_cast<unsigned>(source.role), center.x, center.y, center.z,
                std::sqrt(fromPlayer.x * fromPlayer.x + fromPlayer.y * fromPlayer.y), radius, out.hits,
                victims.empty() ? std::string(" none") : victims);
            return out;
        }

        // 충돌·지형·사거리 끝 폭발: 피해원 반경과 피해 유형 연출로 범위 피해
        bool ExplodeGen1Source(const Core::TriggeredSpellCast& cast, int sourceIndex, const RE::NiPoint3& at, double damageMult,
            const RE::NiPoint3& travel = {})
        {
            const auto* src = Gen1SourceAt(cast, sourceIndex);
            if (!src) {
                return false;
            }
            const auto outcome = ExecuteGen1Area(cast, *src, at, static_cast<float>(src->radiusSkyrim),
                VfxForDamageType(DominantDamageTypeOf(src->hitDamage)), damageMult, {}, nullptr, nullptr, travel);
            return outcome.elementalCrit;
        }

        // 결정 286 [잠정] 밀치기: 엔진 AIProcess::KnockExplosion(CommonLibSSE-NG AIProcess.h, ID 38858/39895)으로 중심에서 밀어낸다.
        // 보스·용은 밀지 않는다(쓰러뜨림 연출이 보스전을 깨지 않게, 잠정 판단).
        // 조준점 중심 노바에서 대상이 중심과 정확히 겹쳐 있으면 시전 방향 뒤쪽에서 밀어 바깥쪽으로 튕기게 한다.
        void ApplyGen1Knockback(RE::Actor* target, const RE::NiPoint3& center, const Core::Gen1CastSource& source,
            const RE::NiPoint3& fallbackPushDir)
        {
            if (!target || target->IsDead() || target->IsDeleted() || target->IsDisabled() || !target->Is3DLoaded() ||
                target->IsInKillMove() || target->IsInRagdollState() || SkillExecution::IsBossOrDragon(target)) {
                return;
            }
            const auto delta = target->GetPosition() - center;
            const double distance = std::sqrt(static_cast<double>(delta.x) * delta.x + static_cast<double>(delta.y) * delta.y);
            const double magnitude = Core::Gen1KnockbackMagnitude(source, distance);
            if (magnitude <= 0.0) {
                return;
            }
            auto* process = target->GetActorRuntimeData().currentProcess;
            if (!process) {
                return;
            }
            RE::NiPoint3 pushCenter = center;
            if (distance < 5.0) {
                const RE::NiPoint3 flat{ fallbackPushDir.x, fallbackPushDir.y, 0.0f };
                const auto pushDir = VecLen(flat) > 0.1f ? NormalizeVec(flat) : RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
                pushCenter = center - pushDir * 20.0f;
            }
            process->KnockExplosion(target, pushCenter, static_cast<float>(magnitude));
            CountGen1ForTest(&ProjectileRuntime::TestHitResult::gen1Knockbacks);
        }

        // 그룹 번호가 없는 광선은 엔진의 충돌 표를 거치지 않고 모든 층에 부딪힌다(AE ID 78553). 지나갈 층은 여기에 모두 적어야 한다.
        bool IsAimRayIgnorableLayer(RE::COL_LAYER layer) noexcept
        {
            // 47~54번은 이름이 헤더에 없다. 죽은 액터 구역, 낙하 함정, 길 막음 상자(L_NAVCUT), 작은 벌레, 주문·액터·함정 감지처럼
            // 모두 보이지 않거나 몸을 막지 않는 층이다. 길 막음 상자는 울타리와 계단 둘레에 흔하다.
            if (const auto index = static_cast<int>(layer); index >= 47 && index <= 54) return true;
            switch (layer) {
            case RE::COL_LAYER::kTrigger:
            case RE::COL_LAYER::kNonCollidable:
            case RE::COL_LAYER::kCloudTrap:
            case RE::COL_LAYER::kWater:
            case RE::COL_LAYER::kPortal:
            case RE::COL_LAYER::kAcousticSpace:
            case RE::COL_LAYER::kActorZone:
            case RE::COL_LAYER::kProjectileZone:
            case RE::COL_LAYER::kGasTrap:
            case RE::COL_LAYER::kAvoidBox:
            case RE::COL_LAYER::kCameraSphere:
            case RE::COL_LAYER::kDoorDetection:
            case RE::COL_LAYER::kConeProjectile:
            case RE::COL_LAYER::kCameraPick:
            case RE::COL_LAYER::kProjectile:
            case RE::COL_LAYER::kSpell:  // 충돌층을 정하지 않은 투사체의 기본값(AE ID 17136). 빠지면 전기불꽃이 제 몸을 바닥으로 읽고 계속 떠오른다.
            case RE::COL_LAYER::kSpellExplosion:
                return true;
            default:
                return false;
            }
        }

        // 바닥에 떨어진 무기와 화살, 시체 조각처럼 발에 차이는 물건인가. 통이나 수레 같은 큰 물건은 아니다.
        bool IsLooseObject(RE::COL_LAYER layer, const RE::TESObjectREFR* ref)
        {
            switch (layer) {
            case RE::COL_LAYER::kWeapon:
            case RE::COL_LAYER::kBiped:
            case RE::COL_LAYER::kBipedNoCC:
            case RE::COL_LAYER::kDeadBip:
            case RE::COL_LAYER::kDebrisSmall:
            case RE::COL_LAYER::kDebrisLarge:
            case RE::COL_LAYER::kShellCasting:
                return true;
            case RE::COL_LAYER::kClutter: {
                const auto* base = ref ? ref->GetBaseObject() : nullptr;
                if (!base) return false;
                // 쏘아서 꽂힌 화살은 탄약이 아니라 투사체 폼이고, 화살대가 길어 아래의 크기 판정에도 걸리지 않는다.
                if (base->IsInventoryObject() || base->Is(RE::FormType::Projectile)) return true;
                constexpr float kSmallObject = 48.0f;
                const auto size = ref->GetBoundMax() - ref->GetBoundMin();
                return std::max({ size.x, size.y, size.z }) <= kSmallObject;
            }
            default:
                return false;
            }
        }

        struct AimRayHit
        {
            float normalZ{};
            bool hit = false;
            RE::NiPoint3 position{};
            RE::NiPointer<RE::Actor> hitActor;
            RE::COL_LAYER layer = RE::COL_LAYER::kUnidentified;
            RE::FormID base = 0;
        };

        // 엔진 Havok 광선 검사(bhkWorld::PickObject, kProjectile): 플레이어 자신·아군·시체·투명 층을 건너뛰고 첫 충돌 지점을 찾는다.
        // skipLoose이면 바닥에 떨어진 물건도 건너뛴다. 바닥에 닿아 있는 물건 너머의 땅을 놓치지 않게 조금씩 나아간다.
        AimRayHit CastWorldAimRay(RE::PlayerCharacter* player, RE::NiPoint3 from, const RE::NiPoint3& to, bool skipAllies, bool skipActors = false, RE::FormID ignored = 0, bool skipLoose = false)
        {
            AimRayHit out;
            auto* cell = player ? player->GetParentCell() : nullptr;
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            const auto total = to - from;
            const float length = VecLen(total);
            if (!world || !(length > 1.0f)) {
                return out;
            }
            const auto dir = total / length;
            const float scale = RE::bhkWorld::GetWorldScale();
            float travelled = 0.0f;
            const int attempts = skipLoose ? 64 : 16;
            for (int attempt = 0; attempt < attempts && travelled + 1.0f < length; ++attempt) {
                RE::bhkPickData pick;
                pick.rayInput.from = RE::hkVector4(from * scale);
                pick.rayInput.to = RE::hkVector4(to * scale);
                pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kProjectile);
                bool hasHit = false;
                float hitFraction = 1.0f;
                RE::TESObjectREFR* ref = nullptr;
                RE::COL_LAYER layer = RE::COL_LAYER::kUnidentified;
                {
                    RE::BSReadLockGuard lock(world->worldLock);
                    world->PickObject(pick);
                    hasHit = pick.rayOutput.HasHit();
                    if (hasHit) {
                        hitFraction = pick.rayOutput.hitFraction;
                        const auto* collidable = pick.rayOutput.rootCollidable;
                        ref = collidable ? RE::TESHavokUtilities::FindCollidableRef(*collidable) : nullptr;
                        layer = collidable ? collidable->GetCollisionLayer() : RE::COL_LAYER::kUnidentified;
                    }
                }
                if (!hasHit) {
                    return out;
                }
                const float remLen = VecLen(to - from);
                const float hitAt = hitFraction * remLen;
                auto* hitActor = ref ? ref->As<RE::Actor>() : nullptr;
                const bool passable = ref == player || IsAimRayIgnorableLayer(layer) ||
                    (hitActor && (skipActors || hitActor->IsDead() || (ignored && hitActor->GetFormID() == ignored))) ||
                    (skipAllies && hitActor && SkillExecution::IsAllyOfPlayer(player, hitActor)) ||
                    (skipLoose && !hitActor && IsLooseObject(layer, ref));
                if (!passable) {
                    out.normalZ = pick.rayOutput.normal.quad.m128_f32[2];
                    out.hit = true;
                    out.position = from + dir * hitAt;
                    out.hitActor = RE::NiPointer<RE::Actor>{ hitActor };
                    out.layer = layer;
                    out.base = ref && ref->GetBaseObject() ? ref->GetBaseObject()->GetFormID() : 0;
                    return out;
                }
                const float advance = hitAt + (skipLoose ? 0.25f : hitActor ? 12.0f : 5.0f);
                travelled += advance;
                from = from + dir * advance;
            }
            return out;
        }

        // Spark 지면 추종용 하향 Havok 광선: 모든 액터와 투명 충돌층, 떨어진 물건을 건너뛰고 실제 지형·바닥 높이를 읽어 hoverHeight만큼 띄운 Z를 반환한다.
        float SampleTerrainHoverZ(RE::PlayerCharacter* player, const RE::NiPoint3& pos, float fallbackZ, float hoverHeight = 26.0f)
        {
            auto* cell = player ? player->GetParentCell() : nullptr;
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (!world) {
                return fallbackZ;
            }
            RE::NiPoint3 from{ pos.x, pos.y, pos.z + 48.0f };
            const RE::NiPoint3 to{ pos.x, pos.y, pos.z - 220.0f };
            const float scale = RE::bhkWorld::GetWorldScale();
            for (int attempt = 0; attempt < 64 && from.z - to.z > 2.0f; ++attempt) {
                RE::bhkPickData pick;
                pick.rayInput.from = RE::hkVector4(from * scale);
                pick.rayInput.to = RE::hkVector4(to * scale);
                pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kProjectile);
                bool hasHit = false;
                float hitFraction = 1.0f;
                RE::TESObjectREFR* ref = nullptr;
                RE::COL_LAYER layer = RE::COL_LAYER::kUnidentified;
                {
                    RE::BSReadLockGuard lock(world->worldLock);
                    world->PickObject(pick);
                    hasHit = pick.rayOutput.HasHit();
                    if (hasHit) {
                        hitFraction = pick.rayOutput.hitFraction;
                        const auto* collidable = pick.rayOutput.rootCollidable;
                        ref = collidable ? RE::TESHavokUtilities::FindCollidableRef(*collidable) : nullptr;
                        layer = collidable ? collidable->GetCollisionLayer() : RE::COL_LAYER::kUnidentified;
                    }
                }
                if (!hasHit) {
                    return fallbackZ;
                }
                const float hitZ = from.z + (to.z - from.z) * hitFraction;
                const bool isActor = ref && ref->As<RE::Actor>() != nullptr;
                if (!isActor && !IsAimRayIgnorableLayer(layer) && !IsLooseObject(layer, ref)) {
                    return hitZ + hoverHeight;
                }
                from.z = hitZ - 0.25f;  // 적의 발이나 바닥에 놓인 물건을 크게 건너뛰면 그 밑의 땅까지 지나친다
            }
            return fallbackZ;
        }

        struct AimedNovaTarget
        {
            RE::NiPoint3 center{};
            RE::NiPointer<RE::Actor> aimedActor;
        };

        // 자동으로 끌어당겨 고를 대상의 조준 점수(작을수록 좋음). 조준점 반경 360u 안이거나 조준선(측면 200u, 전방 40~1400u)에 있어야 한다.
        std::optional<float> AimSnapScore(const RE::NiPoint3& pos, const RE::NiPoint3& aimOrigin, const RE::NiPoint3& ndir,
            const RE::NiPoint3& center)
        {
            const float distToCenter = VecLen(pos - center);
            if (distToCenter <= 360.0f) return distToCenter;
            const auto rel = pos - aimOrigin;
            const float along = rel.x * ndir.x + rel.y * ndir.y + rel.z * ndir.z;
            const float perp = VecLen(rel - ndir * along);
            if (along >= 40.0f && along <= 1400.0f && perp <= 200.0f) return perp + along * 0.15f;
            return std::nullopt;
        }

        // 조준점 중심 노바(얼음 폭발) 좌표 계산(B안):
        // 1) 비행 중인 플레이어의 서리 구체(FrostBolt)가 조준점(반경 360u) 또는 조준선(측면 200u, 전방 40~1400u)에 있으면
        //    PoE2 시너지대로 그 서리 구체 위치에서 폭발한다(서리 구체는 유지).
        // 2) 그렇지 않으면 조준선 광선으로 최대 사거리 안의 적·지형을 찾고, 허공이면 사거리 끝 바닥에 놓는다.
        struct AimedFrostBolt
        {
            RE::ProjectileHandle handle{};
            RE::NiPoint3 at{};
            float score = 0.0f;
        };

        std::optional<AimedFrostBolt> FindAimedFrostBolt(
            const RE::NiPoint3& aimOrigin,
            const RE::NiPoint3& aimDir,
            const RE::NiPoint3& fallbackCenter)
        {
            if (g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) {
                return std::nullopt;
            }
            std::vector<RE::ProjectileHandle> boltHandles;
            {
                std::scoped_lock lk(g_shotMutex);
                for (const auto& [id, shot] : g_shots) {
                    if (shot.gen1.active && !shot.impacted && shot.projLocalId == FormIds::kProjFrostBolt &&
                        IsSameGen1World(shot.gen1.world)) {
                        boltHandles.push_back(shot.handle);
                    }
                }
            }
            if (boltHandles.empty()) {
                return std::nullopt;
            }
            const auto ndir = NormalizeVec(aimDir);
            std::optional<AimedFrostBolt> best;
            for (const auto& h : boltHandles) {
                auto proj = h.get();
                if (!proj || proj->IsDeleted() ||
                    proj->GetProjectileRuntimeData().flags.any(RE::Projectile::Flags::kDestroyed)) {
                    continue;
                }
                const auto pos = proj->GetPosition();
                if (const auto score = AimSnapScore(pos, aimOrigin, ndir, fallbackCenter); score && (!best || *score < best->score)) {
                    best = AimedFrostBolt{ h, pos, *score };
                }
            }
            return best;
        }

        // 조준선이 처음 닿는 적이나 지형. 허공이면 사거리 끝의 바닥이다.
        AimedNovaTarget ResolveAimPoint(RE::PlayerCharacter* player, const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
        {
            const auto ndir = NormalizeVec(aimDir);
            const auto rayStart = aimOrigin - ndir * 24.0f;
            const auto farPoint = aimOrigin + ndir * kGen1AimedNovaMaxRange;
            const auto hit = CastWorldAimRay(player, rayStart, farPoint, true);
            AimedNovaTarget resolved{};
            if (hit.hit) {
                if (hit.hitActor && !hit.hitActor->IsDead()) {
                    resolved = { hit.hitActor->GetPosition(), hit.hitActor };
                } else {
                    resolved = { hit.position, {} };
                }
            } else {
                const auto downFrom = farPoint + RE::NiPoint3{ 0.0f, 0.0f, 120.0f };
                const auto downTo = farPoint - RE::NiPoint3{ 0.0f, 0.0f, 450.0f };
                const auto floorHit = CastWorldAimRay(player, downFrom, downTo, true);
                resolved = { floorHit.hit ? floorHit.position : farPoint, {} };
            }
            return resolved;
        }

        AimedNovaTarget ResolveAimedNovaCenter(RE::PlayerCharacter* player, const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
        {
            auto resolved = ResolveAimPoint(player, aimOrigin, aimDir);
            if (const auto bolt = FindAimedFrostBolt(aimOrigin, aimDir, resolved.center)) {
                return { bolt->at, {} };
            }
            return resolved;
        }

        // 지대를 놓을 바닥. 아래에 지형을 찾지 못하면 준 자리를 그대로 쓴다.
        RE::NiPoint3 OnGround(RE::NiPoint3 point)
        {
            if (const float z = ProjectileRuntime::GroundZ(RE::PlayerCharacter::GetSingleton(), point); std::isfinite(z)) point.z = z;
            return point;
        }

        // S3: 조준점(또는 발동 지점·고정 중심) 기준 범위. 반경은 주 피해원 radiusSkyrim(보조 반영, 메아리 반복은 메아리 반경).
        bool ExecuteGen1Nova(const Core::TriggeredSpellCast& cast, const RE::NiPoint3& center, const RE::NiPoint3& aimDir,
            RE::NiPointer<RE::Actor> aimedActor = {}, const FieldScene* fieldScene = nullptr,
            Core::StormTargetWindow* rain = nullptr)
        {
            if (fieldScene && *fieldScene != FieldScene::Current()) return false;
            const auto* src = Core::FindGen1Source(cast.gen1, Core::DamageSourceRole::Primary);
            if (!src || !(src->radiusSkyrim > 0.0)) {
                SKSE::log::warn("ProjectileRuntime: generation-one nova '{}' has no primary radius.", cast.gemId);
                return false;
            }
            const auto outcome = ExecuteGen1Area(cast, *src, center, static_cast<float>(src->radiusSkyrim),
                VfxForDamageType(DominantDamageTypeOf(src->hitDamage)), 1.0, std::move(aimedActor), fieldScene, rain);
            if (fieldScene && *fieldScene != FieldScene::Current()) return false;
            if (src->globalKnockback) {
                for (const auto& victim : outcome.landed) {
                    ApplyGen1Knockback(victim.get(), center, *src, aimDir);
                }
            }
            if (src->leavesChilledGround) {
                AilmentRuntime::CreateChilledGround(OnGround(center), static_cast<float>(src->radiusSkyrim),
                    static_cast<double>(src->durationMs) / 1000.0, CombatHooks::CombatGeneration());
            }
            if (outcome.elementalCrit) {
                CombatHooks::NotifyPlayerElementalCrit();
            }
            if (fieldScene && Core::IsPlacedSpell(Core::FieldKindOf(cast.gemId))) return outcome.hits != 0;
            return true;
        }

        // 냉각·동결 적중 피해원: 맞은 적 둘레의 착지점으로 얼음 덩이를 날리고(포물선 투사체는 연출),
        // 추정 비행 시간 뒤 착지점에서 범위 피해를 준다(Lobber 충돌은 AddImpact 훅을 타지 않아 착지 순간을 알 수 없음).
        void SpawnGen1MortarChunks(const Core::TriggeredSpellCast& cast, int sourceIndex, const RE::NiPoint3& from,
            const RE::NiPoint3& travelDir, std::uint8_t count)
        {
            const auto* src = Gen1SourceAt(cast, sourceIndex);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!src || !player || count == 0) {
                return;
            }
            auto* chunkForm = FormIds::Lookup<RE::BGSProjectile>(FormIds::kProjGen1MortarChunk);
            const double formSpeed = chunkForm ? static_cast<double>(chunkForm->data.speed) : 0.0;
            std::uniform_real_distribution<double> u01(0.0, 1.0);
            // 무작위 방향이 아니면 다트의 진행 방향으로 떨어뜨린다.
            double fixedAngle01 = std::atan2(static_cast<double>(travelDir.y), static_cast<double>(travelDir.x)) /
                (2.0 * std::numbers::pi);
            if (fixedAngle01 < 0.0) fixedAngle01 += 1.0;
            for (std::uint8_t i = 0; i < count; ++i) {
                const double angleRoll = src->randomProjectileDirection ? u01(ProjRng()) : fixedAngle01;
                const auto landing = Core::Gen1MortarLandingFor(src->mortarMinDistanceSkyrim, src->mortarMaxDistanceSkyrim,
                    angleRoll, u01(ProjRng()), Core::kGen1MortarGravityUnitsPerSec2);
                const RE::NiPoint3 point{ from.x + static_cast<float>(landing.offsetX),
                    from.y + static_cast<float>(landing.offsetY), from.z };
                {
                    // 범위를 예약하지 못하면 연출 투사체만 남으므로(지울 시각이 없음) 쏘지도 않는다.
                    std::scoped_lock lk(g_shotMutex);
                    if (g_pendingGen1Areas.size() >= kMaxPendingGen1Areas) {
                        continue;
                    }
                }
                RE::ProjectileHandle chunkHandle{};
                if (chunkForm) {
                    const auto horizontal = NormalizeVec(RE::NiPoint3{ static_cast<float>(landing.offsetX),
                        static_cast<float>(landing.offsetY), 0.0f });
                    const float c = static_cast<float>(std::cos(Core::kGen1MortarLaunchPitchRad));
                    const float s = static_cast<float>(std::sin(Core::kGen1MortarLaunchPitchRad));
                    const RE::NiPoint3 dir{ horizontal.x * c, horizontal.y * c, s };
                    RE::NiPoint3 origin = from;
                    // 발사 높이를 올리지 않아야 착지 거리 계산(같은 높이)과 맞는다.
                    const RE::Projectile::ProjectileRot angles{ -std::asin(std::clamp(dir.z, -1.0f, 1.0f)), std::atan2(dir.x, dir.y) };
                    RE::Projectile::LaunchData data(chunkForm, player, origin, angles);
                    data.useOrigin = true;
                    data.autoAim = false;
                    // 폼 속도에 곱하는 배율로 탄도 속력을 맞춰, 연출이 피해 지점(point)에 떨어지게 한다.
                    if (formSpeed > 1e-3 && landing.launchSpeed > 0.0) {
                        data.power = static_cast<float>(landing.launchSpeed / formSpeed);
                    }
                    RE::Projectile::Launch(&chunkHandle, data);
                    SuppressTdmTargetLockOverride(chunkHandle, player);
                }
                std::scoped_lock lk(g_shotMutex);
                if (g_pendingGen1Areas.size() < kMaxPendingGen1Areas) {
                    g_pendingGen1Areas.push_back(PendingGen1Area{ cast, static_cast<std::size_t>(sourceIndex), point, landing.flightSec,
                        CurrentGen1WorldStamp(), chunkHandle });
                    // A new projectile follows the simulated 45-degree arc, not the parent path.
                    g_pendingGen1Areas.back().cast.gen1.projectileTravelSkyrim = landing.ArcLength();
                    g_pendingGen1Areas.back().cast.gen1.piercedEnemies = 0;
                    g_pendingGen1Areas.back().cast.gen1.chained = false;
                    if (g_testHitTarget != 0) {
                        ++g_testHitResult.gen1IceChunks;
                    }
                }
            }
        }

        // 검수 M7: Arc 전용 3D 구형 탐색(hop 0 직격은 비적대 선제공격·고도차 150u 초과 허용, 연쇄 hop>=1은 적대만)
        [[nodiscard]] std::vector<RE::NiPointer<RE::Actor>> CollectArcCandidates3D(
            RE::PlayerCharacter* player,
            const RE::NiPoint3& origin,
            float radius,
            bool isDirectHit)
        {
            std::vector<RE::NiPointer<RE::Actor>> out;
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!player || !lists || radius <= 0.0f) {
                return out;
            }
            const float radiusSq = radius * radius;
            for (const auto& handle : lists->highActorHandles) {
                auto ptr = handle.get();
                auto* actor = ptr.get();
                if (!actor || !SkillExecution::CanDamageTarget(player, actor, isDirectHit)) {
                    continue;
                }
                const auto d = ActorAimCenter(actor) - origin;
                if ((d.x * d.x + d.y * d.y + d.z * d.z) <= radiusSq) {
                    out.push_back(std::move(ptr));
                }
            }
            return out;
        }

        // 돌발이 터뜨릴 대상: 원소 상태 이상에 걸린 적 하나이거나 플레이어의 서리 구체 하나(enemy가 비어 있음)
        struct BlastTarget
        {
            RE::NiPointer<RE::Actor> enemy;
            Core::AilmentKind ailment = Core::AilmentKind::Freeze;
            RE::ProjectileHandle frostbolt{};
            RE::NiPoint3 at{};
        };

        // near를 주면(발동·메아리 반복) 조준 대신 그 자리 둘레에서 찾는다.
        std::optional<BlastTarget> FindBlastTarget(RE::PlayerCharacter* player, const RE::NiPoint3& aimOrigin,
            const RE::NiPoint3& aimDir, const RE::NiPoint3* spot)
        {
            const auto ndir = NormalizeVec(aimDir);
            const auto aim = spot ? AimedNovaTarget{ *spot, {} } : ResolveAimPoint(player, aimOrigin, aimDir);
            if (aim.aimedActor) {
                if (const auto kind = AilmentRuntime::ConsumableAilment(aim.aimedActor->GetFormID())) {
                    return BlastTarget{ aim.aimedActor, *kind, {}, aim.center };
                }
            }
            std::optional<BlastTarget> best;
            float bestScore = std::numeric_limits<float>::max();
            const auto searchFrom = spot ? *spot : aimOrigin;
            for (auto& enemy : CollectArcCandidates3D(player, searchFrom, spot ? 360.0f : 1400.0f, false)) {
                const auto kind = AilmentRuntime::ConsumableAilment(enemy->GetFormID());
                if (!kind) continue;
                const auto at = enemy->GetPosition();
                const auto body = ActorAimCenter(enemy.get());
                const auto score = spot ? std::optional(VecLen(at - *spot)) : AimSnapScore(body, aimOrigin, ndir, aim.center);
                if (!score || *score >= bestScore) continue;
                if (!spot) {
                    const auto sight = CastWorldAimRay(player, aimOrigin, body, true);
                    if (sight.hit && !sight.hitActor && VecLen(body - sight.position) > 60.0f) continue;  // 벽 뒤
                }
                bestScore = *score;
                best = BlastTarget{ std::move(enemy), *kind, {}, at };
            }
            if (const auto bolt = FindAimedFrostBolt(searchFrom, aimDir, aim.center); bolt && bolt->score < bestScore) {
                best = BlastTarget{ {}, Core::AilmentKind::Freeze, bolt->handle, bolt->at };
            }
            return best;
        }

        void PlayBlastModel(Core::AilmentKind consumed, const RE::NiPoint3& at, float radius)
        {
            const auto [model, sound] = consumed == Core::AilmentKind::Freeze ? std::pair{ ModelEffects::kSnapCold, FormIds::kVfxIceNova }
                : consumed == Core::AilmentKind::Shock ? std::pair{ ModelEffects::kSnapLightning, FormIds::kVfxShockNova }
                : std::pair{ ModelEffects::kSnapFire, FormIds::kVfxFireBurst };
            ModelEffects::Play(model, at, radius / ModelEffects::kModelRadius, 1.3f);
            // 모델에는 소리와 빛이 없다. 기존 폭발 연출을 작게 겹쳐 그 둘을 얻는다.
            SkillExecution::SpawnHarmlessVfx(at, sound, RE::NiPoint3{}, 0.2f, 1.15f);
        }

        // 두 점을 잇는 번개 줄기. 200유닛짜리 모델을 이어 붙이고, 토막마다 모양을 바꾸고 줄기를 축으로 아무렇게나 돌려 같은 무늬가 보이지 않게 한다.
        void SpawnArcBoltBetween(
            RE::PlayerCharacter* player,
            const RE::NiPoint3& from,
            const RE::NiPoint3& to,
            bool surge = false)  // 번개 주입을 쓴 줄기
        {
            if (!player || g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) {
                return;
            }
            const auto delta = to - from;
            const float dist = VecLen(delta);
            if (dist < 16.0f) {
                return;
            }
            SoundEffects::Play(SoundEffects::SoundCue::Beam, to);
            constexpr float kModelLength = 200.0f, kBoltSec = 0.42f;  // 다음 칸이 칠 때 앞의 줄기는 이미 가늘어져 있다
            const int segments = std::clamp(static_cast<int>(std::ceil(dist / 260.0f)), 1, 6);
            const std::span<const char* const> shapes = surge ? std::span<const char* const>{ ModelEffects::kArcSurge } : ModelEffects::kArcBolt;
            std::uniform_int_distribution<std::size_t> shape(0, shapes.size() - 1);
            std::uniform_real_distribution<float> turn(0.0f, 2.0f * std::numbers::pi_v<float>);
            const auto step = delta / static_cast<float>(segments);
            for (int i = 0; i < segments; ++i) {
                const auto start = from + step * static_cast<float>(i);
                ModelEffects::PlayAlong(shapes[shape(ProjRng())], start, start + step, kModelLength, kBoltSec, turn(ProjRng()));
            }
        }

        // 연쇄 번개를 맞은 몸. 모델에는 소리와 빛이 없어 기존 번개 폭발을 작게 겹친다.
        void DrawArcHit(const RE::NiPoint3& at, float scale = 1.0f, float soundGapSec = 0.0f)
        {
            if (g_testHitTargetAtomic.load(std::memory_order_acquire) == 0)
                ModelEffects::Play(ModelEffects::kArcHit, at, scale, Core::kArcHitSec, NextModelFacing());
            SkillExecution::SpawnHarmlessVfx(at, FormIds::kVfxShockNova, RE::NiPoint3{}, 0.25f, 0.80f, soundGapSec);
        }

        // Split은 첫 충돌에서 한 번만 판정하고 이미 맞힌 대상과 겹치지 않게 6m 안에서 고른다.
        auto SplitTargets(const FieldScene& scene, const RE::NiPoint3& at, const std::vector<RE::FormID>& hit)
        {
            constexpr float radius = 600.0f;
            auto targets = scene.Collect(at, radius);
            const auto range = [&](const auto& actor) { return VecLen(ActorAimCenter(actor.get()) - at); };
            std::erase_if(targets, [&](const auto& actor) {
                return std::ranges::find(hit, actor->GetFormID()) != hit.end() || range(actor) > radius || range(actor) < 1;
            });
            std::ranges::sort(targets, {}, range);
            return targets;
        }

        // 줄기 하나가 한 적을 친다. 번개는 그 줄기의 끝에서 적의 몸으로 건너가고, 다음 칸은 거기서 이어진다.
        void StrikeArc(RE::PlayerCharacter* player, ArcRun& run, std::size_t head, RE::Actor* target)
        {
            const auto& cast = run.cast;
            const auto to = ActorAimCenter(target);
            const auto from = std::exchange(run.heads[head].at, to);
            // 연쇄 번개의 주 피해는 투사체다. 지나온 거리는 플레이어 쪽으로 되돌아오는 칸까지 모두 센다.
            const double length = run.heads[head].length += VecLen(to - from);
            run.struck.push_back(target->GetFormID());
            SpawnArcBoltBetween(player, from, to, cast.gen1.infused.has_value());
            DrawArcHit(to, target->GetScale());
            const HitImpact::Contact contact{ *target, to };

            // 갈라진 줄기는 새로 시작하는 연쇄다. 갈라진 자리의 첫 적은 연쇄 적중이 아니지만 직접 조준한 적도 아니다.
            const unsigned step = run.split ? run.hop - 1 : run.hop;
            const double more = 1.0 + (run.chains - step) * (cast.arcRemainingChainMorePct / 100.0);
            const bool aimed = run.hop == 0;
            bool elementalCrit = false;
            // P4b-2: 세대 1은 주 피해원(연쇄 수·피해·감전 효과·관통)으로 굴린다.
            if (const auto* primary = cast.gen1.active ? Core::FindGen1Source(cast.gen1, Core::DamageSourceRole::Primary) : nullptr) {
                BladePillarRuntime::OnLightningBeam(from, to);
                const auto rolled = RollGen1Hit(cast, *primary, more, length, step != 0);
                const bool dealt = DealGen1RolledHit(target, rolled, aimed, cast.gemId).dealt;
                TraceGen1("arc {} hop {}/{} head {} target {} dealt={}", cast.gemId, run.hop, run.chains, head, DescribeGen1Ref(target, player), dealt);
                elementalCrit = dealt && rolled.hit.isCrit && Core::HasElementalHitDamage(rolled.hit.poeDamage);
            } else {
                Core::TargetAilmentHitDamage targetHit;
                const auto hit = RollProjectileSpellHit(cast, more, targetHit);
                elementalCrit = DealSpellHit(target, hit, DominantDamageTypeOf(cast.poeBaseHitDamage), aimed, targetHit) &&
                    hit.isCrit && Core::HasElementalHitDamage(hit.poeDamage);
            }
            if (elementalCrit) CombatHooks::NotifyPlayerElementalCrit();
        }

        // 한 칸을 마치고 다음 칸을 준비한다. 더 이어질 칸이 없으면 거짓이다.
        bool AdvanceArcHop(ArcRun& run)
        {
            const bool splits = run.hop == 0 && run.cast.gen1.active && run.cast.gen1.tempestSplits;
            if (splits) {
                run.split = FieldScene::Current();
                if (!run.split) return false;
                run.heads.assign(static_cast<std::size_t>(run.cast.gen1.tempestSplits) + 1, run.heads.front());
            }
            ++run.hop;
            return run.hop <= run.chains + (run.split ? 1u : 0u);
        }

        // 예약한 다음 칸. 그 순간에 살아 있는 가장 가까운 새 적을 고른다. 끝났으면 거짓이다.
        bool StepArc(RE::PlayerCharacter* player, ArcRun& run)
        {
            const auto usable = [&] {
                return player->Is3DLoaded() && !player->IsDead() && run.generation == CombatHooks::CombatGeneration() && IsSameGen1World(run.world) &&
                    (!run.split || FieldScene::Current() == run.split);
            };
            const auto isNew = [&](const RE::Actor& actor) { return std::ranges::find(run.struck, actor.GetFormID()) == run.struck.end(); };
            const auto nearest = [&](const RE::NiPoint3& at, auto&& pool) {
                RE::NiPointer<RE::Actor> found;
                auto best = kChainSearchRadius;
                for (const auto& actor : pool) {
                    if (!actor || !isNew(*actor)) continue;
                    if (const auto range = VecLen(ActorAimCenter(actor.get()) - at); range < best) best = range, found = actor;
                }
                return found;
            };
            const bool splitting = run.split && run.hop == 1;
            std::vector<RE::NiPointer<RE::Actor>> branches;
            if (usable() && splitting) branches = SplitTargets(*run.split, run.heads.front().at, run.struck);
            bool any = false;
            std::vector<std::size_t> ended;
            for (std::size_t i = 0; i < run.heads.size(); ++i) {
                if (!usable()) return false;  // 앞의 적중이 전투나 장면을 끝냈을 수 있다
                const auto at = run.heads[i].at;
                RE::NiPointer<RE::Actor> target;
                if (splitting) {
                    if (i < branches.size()) target = branches[i];
                    if (target && !run.split->Eligible(target.get())) target.reset();
                } else {
                    target = run.split ? nearest(at, run.split->Collect(at, kChainSearchRadius)) : nearest(at, CollectArcCandidates3D(player, at, kChainSearchRadius, false));
                }
                if (target) {
                    StrikeArc(player, run, i, target.get());
                    any = true;
                    continue;
                }
                if (splitting) {  // 칠 적이 없는 갈래는 허공으로 튄다
                    std::uniform_real_distribution<float> turn(0.0f, 2.0f * std::numbers::pi_v<float>);
                    SpawnArcBoltBetween(player, at, at + RotateYaw(run.aim, turn(ProjRng())) * 280.0f, run.cast.gen1.infused.has_value());
                }
                ended.push_back(i);
            }
            for (const auto i : ended | std::views::reverse) run.heads.erase(run.heads.begin() + static_cast<std::ptrdiff_t>(i));
            return any && AdvanceArcHop(run);
        }

        void TickArcs(double deltaSec)
        {
            std::vector<ArcRun> runs;
            {
                std::scoped_lock lk(g_shotMutex);
                runs.swap(g_arcRuns);
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (runs.empty() || !player || MapDeviceRuntime::IsUninstallCleanupActive()) return;
            std::erase_if(runs, [&](ArcRun& run) {
                // 화면이 느려도 칸을 거르지 않는다. 밀린 칸은 같은 프레임에 이어서 친다.
                for (run.remainingSec -= deltaSec; run.remainingSec <= 0.0; run.remainingSec += run.intervalSec)
                    if (!StepArc(player, run)) return true;
                return false;
            });
            std::scoped_lock lk(g_shotMutex);  // 적중이 새 연쇄 번개를 부르면 그 사이에 줄에 들어와 있다
            g_arcRuns.insert(g_arcRuns.end(), std::make_move_iterator(runs.begin()), std::make_move_iterator(runs.end()));
        }

        void ExecuteArcInstantChain(
            RE::PlayerCharacter* player,
            const Core::TriggeredSpellCast& cast,
            const RE::NiPoint3& aimOrigin,
            const RE::NiPoint3& aimDir)
        {
            if (!player || !g_dataPack || !g_config) return;
            const auto ndir = NormalizeVec(aimDir);
            const bool surge = cast.gen1.infused.has_value();
            const auto directPool = CollectArcCandidates3D(player, aimOrigin, kArcInitialRange, true);
            if (directPool.empty()) {
                const auto missPoint = aimOrigin + ndir * 280.0f;
                SpawnArcBoltBetween(player, aimOrigin, missPoint, surge);
                DrawArcHit(missPoint, 0.7f);
                return;
            }

            // 조준선과 가장 잘 맞는 첫 표적 선택(전방 원뿔 내 비적대 선제공격·고도차 포함 허용)
            RE::NiPointer<RE::Actor> firstTarget;
            double bestScore = -1e9;
            for (const auto& h : directPool) {
                if (!h) continue;
                const auto toTarget = ActorAimCenter(h.get()) - aimOrigin;
                const float dist = VecLen(toTarget);
                if (dist < 1.0f || dist > kArcInitialRange) continue;
                const auto dirTo = NormalizeVec(toTarget);
                const float dot = dirTo.x * ndir.x + dirTo.y * ndir.y + dirTo.z * ndir.z;
                const bool hostile = h->IsHostileToActor(player);
                // 비적대 대상은 명확한 정면 조준(dot >= 0.85, 약 31° 원뿔)일 때만 선제공격 허용
                const float minDot = hostile ? 0.15f : 0.85f;
                if (dot < minDot) continue;
                const double score = static_cast<double>(dot) * 1000.0 - static_cast<double>(dist) * 0.35 + (hostile ? 80.0 : 0.0);
                if (score > bestScore) {
                    bestScore = score;
                    firstTarget = h;
                }
            }
            if (!firstTarget) {
                // 전방 원뿔 밖이면 가장 가까운 적대 대상만 폴백(비적대 오폭 방지)
                float minDist = kArcInitialRange;
                for (const auto& h : directPool) {
                    if (!h || !h->IsHostileToActor(player)) continue;
                    const float d = VecLen(ActorAimCenter(h.get()) - aimOrigin);
                    if (d < minDist) {
                        minDist = d;
                        firstTarget = h;
                    }
                }
            }
            if (!firstTarget) {
                const auto missPoint = aimOrigin + ndir * 280.0f;
                SpawnArcBoltBetween(player, aimOrigin, missPoint, surge);
                DrawArcHit(missPoint, 0.7f);
                return;
            }

            std::uniform_real_distribution<double> u01(0.0, 1.0);
            ArcRun run;
            run.cast = cast;
            run.aim = ndir;
            run.heads.push_back({ aimOrigin, 0.0 });
            run.chains = Core::RollCastChainCount(cast.chainCount, cast.additionalChainChancePct, [&] { return u01(ProjRng()); });
            run.intervalSec = Core::ArcHopInterval(run.chains);
            run.remainingSec = run.intervalSec;
            run.generation = CombatHooks::CombatGeneration();
            run.world = CurrentGen1WorldStamp();
            StrikeArc(player, run, 0, firstTarget.get());
            if (!AdvanceArcHop(run)) return;
            std::scoped_lock lk(g_shotMutex);
            if (g_arcRuns.size() < kMaxPendingGen1Areas) g_arcRuns.push_back(std::move(run));
        }

        // 투사체가 폭발한 자리에서 원형으로 새로 쏘는 투사체의 출발 조건
        struct Gen1Burst
        {
            RE::Actor* emitter = nullptr;  // 부딪힌 적. 새 투사체가 그 몸에 걸리지 않게 발사자로 둔다.
        };
        bool LaunchGen1Projectiles(const Core::TriggeredSpellCast& cast, const RE::NiPoint3& aimOrigin,
            const RE::NiPoint3& aimDir, const Gen1Burst* burst = nullptr);

        // 화염구: 폭발이 화염 주입을 소모하면 그 자리에서 화염 화살을 원형으로 쏜다.
        void LaunchInfusedFirebolts(const Core::TriggeredSpellCast& cast, const RE::NiPoint3& at, const RE::NiPoint3& travelDir,
            RE::Actor* hitActor)
        {
            const auto& infusion = cast.gen1.infusion;
            if (!infusion || !infusion->ConsumedByExplosion() ||
                !InfusionRuntime::Consume(infusion->kind, infusion->keepChancePct, CombatHooks::CombatGeneration())) {
                return;
            }
            const auto bolts = Core::MakeInfusedFirebolts(cast);
            if (!bolts) {
                return;
            }
            const Gen1Burst burst{ hitActor };
            // 벽·바닥에 닿은 폭발은 면에서 조금 떼어 놓아야 새 투사체가 그 면에 바로 부딪히지 않는다.
            const auto origin = (hitActor ? at : at - travelDir * 24.0f) + RE::NiPoint3{ 0.0f, 0.0f, hitActor ? 0.0f : 24.0f };
            if (LaunchGen1Projectiles(*bolts, origin, travelDir, &burst)) SoundEffects::Play(SoundEffects::SoundCue::FireboltFlight, origin);
        }

        // 세대 1 투사체가 사거리·수명 끝에 닿았을 때. 소멸 폭발만 터진다. 부딪혀야 터지는 것은 꺼지고 피해가 없다.
        void FinishGen1Shot(const Core::TriggeredSpellCast& cast, const Gen1ShotState& state, const RE::NiPoint3& at)
        {
            CountGen1ForTest(&ProjectileRuntime::TestHitResult::gen1Expired);
            const double mult = Core::Gen1HitDamageMultiplier(cast.gen1, state.forked);
            if (state.plan.impactExplosion >= 0) DrawFireballFizzle(at, state.launchDir);
            if (ExplodeGen1Source(cast, state.plan.dissipationExplosion, at, mult)) {
                CombatHooks::NotifyPlayerElementalCrit();
            }
        }

        // 주 피해원 투사체의 충돌 결과와 지정 표적 적중을 기존 시험 필드(Spark 시험이 읽음)에 기록한다.
        void RecordGen1PrimaryImpact(RE::Actor* hitActor)
        {
            std::scoped_lock lk(g_shotMutex);
            if (g_testHitTarget == 0) {
                return;
            }
            if (!hitActor) {
                ++g_testHitResult.nonActorImpacts;
            } else if (hitActor->GetFormID() == g_testHitTarget) {
                ++g_testHitResult.targetImpacts;
            } else {
                ++g_testHitResult.otherActorImpacts;
            }
        }

        void RecordGen1PrimaryTargetHit(const Gen1RolledHit& rolled, const Gen1DealResult& result)
        {
            if (!result.watched) {
                return;
            }
            std::scoped_lock lk(g_shotMutex);
            if (g_testHitTarget == 0) {
                return;
            }
            g_testHitResult.lastTargetSkyrimDamage = rolled.hit.skyrimDamage;
            if (!result.dealt) {
                ++g_testHitResult.targetDealFailures;
                return;
            }
            if (g_testHitResult.hits == 0) {
                g_testHitResult.firstHpLost = result.hpLost;
            }
            ++g_testHitResult.hits;
            g_testHitResult.crit |= rolled.hit.isCrit;
        }

        // P4b-2: 세대 1 투사체 충돌. 주 피해원 직접 적중, 충돌·지형 폭발, 얼음 덩이, 관통 > 분기 > 연쇄 재발사.
        // 주기 적중 투사체(구형 번개)와 이미 맞힌 적은 피해 없이 지나가고, 지형에 닿으면 끝난다.
        void ResolveGen1Impact(TrackedShot shot, RE::ObjectRefHandle hitHandle, RE::NiPoint3 location,
            RE::NiPoint3 backwardVel, float engineDistance)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto& cast = shot.cast;
            Gen1ShotState state = shot.gen1;
            const auto& plan = state.plan;
            const auto* primary = Gen1SourceAt(cast, plan.primary);
            if (!player || !primary) {
                return;
            }

            // 충돌이 확정된 투사체 참조는 주 스레드에서 즉시 정리해 지형·몸체에 60초간 박히는 현상(FrostDarts 등)을 막는다.
            if (auto impactedProj = shot.handle.get(); impactedProj && !impactedProj->IsDeleted() &&
                !impactedProj->GetProjectileRuntimeData().flags.any(RE::Projectile::Flags::kDestroyed)) {
                impactedProj->Kill();
            }

            // 충돌 처리가 예약된 사이 플레이어가 다른 세계로 옮겼으면 옛 좌표로 피해·재발사를 하지 않는다.
            if (!IsSameGen1World(state.world)) {
                TraceGen1("impact {} shot={} dropped: world changed", cast.gemId, shot.shotId);
                return;
            }

            auto refPtr = hitHandle.get();
            auto* ref = refPtr.get();
            auto* hitActor = ref ? ref->As<RE::Actor>() : nullptr;
            RecordGen1PrimaryImpact(hitActor);

            // 진행 방향은 발사 방향을 쓴다(세대 1 폼은 중력 0이라 직선). AddImpact의 속도 인자는 진단에만 남긴다.
            const auto velocityDir = NormalizeVec(RE::NiPoint3{ -backwardVel.x, -backwardVel.y, -backwardVel.z });
            const auto travelDir = VecLen(state.launchDir) > 0.5f ? state.launchDir : velocityDir;
            {
                const auto fromSegment = location - state.segmentOrigin;
                TraceGen1("impact {} shot={} gen={} hops={} hit={} at=({:.0f},{:.0f},{:.0f}) segmentDist={:.0f} "
                          "velocityDot={:.3f} pierceLeft={} always={}",
                    cast.gemId, shot.shotId, shot.generation, shot.allyPassHops, DescribeGen1Ref(ref, player),
                    location.x, location.y, location.z, VecLen(fromSegment),
                    velocityDir.x * travelDir.x + velocityDir.y * travelDir.y + velocityDir.z * travelDir.z,
                    state.pierce.guaranteed, state.pierce.alwaysPierce);
            }
            const auto finalStep = VecLen(location - state.lastPos);
            if (!plan.pulsesInArea && FieldSpellRuntime::HasWalls())
                FieldSpellRuntime::ProjectilePath(shot.shotId, state.lastPos, location, primary->hitDamage.TotalAverage() *
                    Core::Gen1HitDamageMultiplier(cast.gen1, state.forked));
            state.travel.Advance(finalStep, engineDistance);
            shot.cast.gen1.projectileTravelSkyrim = state.travel.Total();
            if (plan.maxRangeSkyrim > 0.0) {
                // 지난 갱신과 이번 충돌 사이에 사거리를 넘었으면 부딪히기 전에 끝난 것이다.
                if (const auto over = Core::Gen1RangeOvershoot(state.rangeRemainingSkyrim, finalStep); over > 0.0) {
                    TraceGen1("end {} shot={} reason=range before impact, over={:.0f}", cast.gemId, shot.shotId, over);
                    FinishGen1Shot(cast, state, location - travelDir * static_cast<float>(over));
                    return;
                }
                state.rangeRemainingSkyrim -= finalStep;
            }
            state.lastPos = location;
            const std::uint8_t generationCap = plan.passesThroughEnemies ? kMaxPassThroughGeneration : kMaxGeneration;
            const bool firebolt = plan.impactExplosion < 0 && IsFireball(cast.gemId);

            // 재발사 기준점: 이번 탄도 위의 충돌 지점(높이를 누적해 올리지 않음)
            const auto trajectoryPoint = Gen1TrajectoryPoint(state, location);
            // finishIfOutOfRange: 피해 없이 지나가는 통과(아군·시체·이미 맞힌 적)만 사거리가 다하면 그 자리에서 끝 폭발한다.
            // 적중 뒤의 관통·분기·연쇄 재발사는 이미 이 자리에서 적중·충돌 폭발이 났으므로, 사거리가 다하면 조용히 버린다.
            const auto relaunch = [&](RE::NiPoint3 origin, const RE::NiPoint3& dir, RE::Actor* shooter,
                                      std::uint8_t remainingChain, bool canFork, std::uint8_t generation,
                                      std::uint8_t allyPassHops, bool isAimedPrimary, std::vector<RE::FormID> hitList,
                                      Gen1ShotState next, bool finishIfOutOfRange) {
                next.travel.Relaunch(VecLen(origin - location));
                if (plan.maxRangeSkyrim > 0.0) {
                    next.rangeRemainingSkyrim -= VecLen(origin - location);
                    if (next.rangeRemainingSkyrim <= 0.0) {
                        if (finishIfOutOfRange) {
                            FinishGen1Shot(cast, next, origin);
                        }
                        return;
                    }
                }
                LaunchSingleMissile(shot.projLocalId, origin, dir, shooter, cast, 0, remainingChain, canFork, false,
                    generation, allyPassHops, isAimedPrimary, std::move(hitList), &next);
            };
            const auto passThrough = [&](RE::Actor* actor, std::uint8_t generation, std::uint8_t allyPassHops, Gen1ShotState next) {
                const float clearance = Gen1PassClearance(actor);
                const auto nextOrigin = trajectoryPoint + travelDir * clearance;
                relaunch(nextOrigin, travelDir, actor, shot.remainingChain, shot.canFork, generation, allyPassHops,
                    shot.isAimedPrimary, std::move(shot.alreadyHit), next, true);
            };

            if (hitActor && !hitActor->IsDead()) {
                // 결정 111(C-21): 아군·비조준 비적대 통과(세대 0과 같은 규칙)
                const bool isAlly = SkillExecution::IsAllyOfPlayer(player, hitActor);
                const bool isIndirectNonHostile = (shot.generation > 0 || !shot.isAimedPrimary) && !hitActor->IsHostileToActor(player);
                if (isAlly || isIndirectNonHostile) {
                    if (shot.allyPassHops < kMaxAllyPassHops && shot.generation < generationCap) {
                        passThrough(hitActor, shot.generation, static_cast<std::uint8_t>(shot.allyPassHops + 1), state);
                    }
                    return;
                }
                // 적과 충돌하지 않는 주기 적중 투사체, 또는 이미 맞힌 적: 피해 없이 지나간다.
                const auto hitBefore = [id = hitActor->GetFormID()](const auto& list) { return std::ranges::find(list, id) != list.end(); };
                const bool alreadyHit = hitBefore(shot.alreadyHit) || (state.volleyHits && hitBefore(*state.volleyHits));
                if (plan.pulsesInArea || alreadyHit) {
                    if (plan.pulsesInArea && shot.generation < generationCap) {
                        passThrough(hitActor, static_cast<std::uint8_t>(shot.generation + 1), shot.allyPassHops, state);
                    } else if (!plan.pulsesInArea && shot.allyPassHops < kMaxAllyPassHops && shot.generation < generationCap) {
                        passThrough(hitActor, shot.generation, static_cast<std::uint8_t>(shot.allyPassHops + 1), state);
                    }
                    return;
                }
            }

            // 시체: PoE에는 시체 충돌이 없으므로 모든 세대 1 투사체가 피해 없이 지나간다.
            // 횟수는 아군 통과와 따로 센다. 관통 투사체는 살아 있는 적과 같은 상한, 그 밖은 kMaxGen1CorpsePasses.
            // 상한에 닿으면 그 자리에서 끝난다.
            if (hitActor && hitActor->IsDead()) {
                const std::uint8_t corpseCap = plan.passesThroughEnemies ? kMaxPassThroughGeneration : kMaxGen1CorpsePasses;
                if (state.corpsePasses < corpseCap) {
                    CountGen1ForTest(&ProjectileRuntime::TestHitResult::gen1CorpsePasses);
                    auto next = state;
                    ++next.corpsePasses;
                    passThrough(hitActor, shot.generation, shot.allyPassHops, next);
                } else {
                    FinishGen1Shot(cast, state, location);
                }
                return;
            }

            const double hitMult = Core::Gen1HitDamageMultiplier(cast.gen1, state.forked);
            bool elementalCrit = false;

            if (!hitActor) {
                // PoE식 Spark 지형·벽 반사: 남은 수명이 있고 반사 상한 이내면 반대 반구 무작위 각도로 튕긴다.
                if (state.sparkErratic && state.sparkWallBounces < kMaxSparkWallBounces && state.lifetimeRemainingSec > 0.12) {
                    std::uniform_real_distribution<double> u01(0.0, 1.0);
                    RE::NiPoint3 horizBack{ -travelDir.x, -travelDir.y, 0.0f };
                    if (VecLen(horizBack) < 0.05f) {
                        const float ang = static_cast<float>(u01(ProjRng()) * 2.0 * std::numbers::pi);
                        horizBack = RE::NiPoint3{ std::sin(ang), std::cos(ang), 0.0f };
                    } else {
                        horizBack = NormalizeVec(horizBack);
                    }
                    const float jitter = static_cast<float>((u01(ProjRng()) - 0.5) * 2.26); // ±65°
                    RE::NiPoint3 bounceDir = RotateYaw(horizBack, jitter);
                    bounceDir.z = 0.0f;
                    bounceDir = NormalizeVec(bounceDir);
                    RE::NiPoint3 bounceOrigin{
                        location.x - travelDir.x * 20.0f,
                        location.y - travelDir.y * 20.0f,
                        location.z
                    };
                    bounceOrigin.z = SampleTerrainHoverZ(player, bounceOrigin, player->GetPosition().z + 26.0f, 26.0f);
                    auto next = state;
                    ++next.sparkWallBounces;
                    next.sparkTurnTimerSec = kSparkTurnIntervalMinSec + u01(ProjRng()) * kSparkTurnIntervalSpanSec;
                    relaunch(bounceOrigin, bounceDir, player, shot.remainingChain, shot.canFork,
                        shot.generation, shot.allyPassHops, false, std::move(shot.alreadyHit), next, false);
                    return;
                }
                // 지형·사물 충돌: 지형 폭발·충돌 폭발 피해원. 관통·주기 투사체도 지형에서는 끝난다.
                elementalCrit |= ExplodeGen1Source(cast, plan.terrainExplosion, location, hitMult);
                elementalCrit |= ExplodeGen1Source(cast, plan.impactExplosion, location, hitMult, travelDir);
                elementalCrit |= ExplodeGen1Source(cast, plan.dissipationExplosion, location, hitMult);
                LaunchInfusedFirebolts(cast, location, travelDir, nullptr);
                if (firebolt) DrawFireboltHit(location, travelDir);
                if (elementalCrit) {
                    CombatHooks::NotifyPlayerElementalCrit();
                }
                return;
            }

            // 냉각·동결 여부는 이번 적중을 적용하기 전에 읽는다.
            const bool chilledBefore = plan.chilledHitChunks >= 0 && AilmentRuntime::IsChilledOrFrozen(hitActor->GetFormID());
            const auto actorPos = hitActor->GetPosition();
            if (state.volleyHits) state.volleyHits->push_back(hitActor->GetFormID());
            const auto rolled = RollGen1Hit(cast, *primary, hitMult);
            const auto dealt = [&] {
                const HitImpact::Contact contact{ *hitActor, location };
                return DealGen1RolledHit(hitActor, rolled, shot.generation == 0 && shot.isAimedPrimary, cast.gemId);
            }();
            RecordGen1PrimaryTargetHit(rolled, dealt);
            TraceGen1("direct {} shot={} target={:08X} dealt={} damage={:.3f} canFork={} chainLeft={}", cast.gemId, shot.shotId,
                hitActor->GetFormID(), dealt.dealt, rolled.hit.skyrimDamage, shot.canFork, shot.remainingChain);
            if (dealt.dealt && rolled.hit.isCrit && Core::HasElementalHitDamage(rolled.hit.poeDamage)) {
                elementalCrit = true;
            }
            // 충돌 폭발은 직접 맞은 적도 포함한다(PoE2 화염구: 투사체 적중과 폭발이 따로 맞음, 가정).
            elementalCrit |= ExplodeGen1Source(cast, plan.impactExplosion, location, hitMult, travelDir);
            LaunchInfusedFirebolts(cast, location, travelDir, hitActor);
            // 충돌 폭발이 없는 투사체(서리 구체 관통, 서리 화살침 직격, 전기불꽃 적중)에도 소형 원소 타격 연출을 띄운다.
            if (dealt.dealt && plan.impactExplosion < 0 && g_testHitTargetAtomic.load(std::memory_order_acquire) == 0) {
                constexpr float kColdHitRadius = 62.0f;  // 한 발이 얼리는 바닥. 사람의 두 다리를 두른다
                if (rolled.domType == Core::DamageType::Cold) {
                    ModelEffects::Play(ModelEffects::kDartPuff, location, 1.0f, Core::kDartPuffSec, travelDir);
                    ProjectileRuntime::DrawFrostFloor(ProjectileRuntime::FrostFloor::Crust, location, travelDir, kColdHitRadius);
                    SoundEffects::Play(Core::SoundCue::FrostHit, location);
                } else if (firebolt && rolled.domType == Core::DamageType::Fire) {
                    DrawFireboltHit(location, travelDir);
                } else if (const auto hitVfx = VfxForDamageType(rolled.domType); hitVfx != 0) {
                    SkillExecution::SpawnHarmlessVfx(location, hitVfx, RE::NiPoint3{}, 0.26f, 0.45f);
                }
            }
            if (chilledBefore) {
                SpawnGen1MortarChunks(cast, plan.chilledHitChunks, actorPos, travelDir,
                    cast.gen1.sources[static_cast<std::size_t>(plan.chilledHitChunks)].projectileCount);
            }
            if (elementalCrit) {
                CombatHooks::NotifyPlayerElementalCrit();
            }

            if (plan.lodgedExplosion >= 0) {
                // 주입을 소모한 서리 화살침은 맞은 적에게 박혀 멈추고 잠시 뒤 터진다. 관통·분기·연쇄하지 않는다(결정 506 잠정).
                PendingGen1Area lodged{ cast, static_cast<std::size_t>(plan.lodgedExplosion), actorPos, kLodgedExplosionDelaySec, state.world };
                lodged.lodgedIn = hitActor->GetHandle();
                SoundEffects::Play(SoundEffects::SoundCue::DartCharge, actorPos);
                lodged.chunksAfter = cast.gen1.infused ? cast.gen1.infused->lodgedExplosionChunks : 0;
                std::scoped_lock lk(g_shotMutex);
                if (g_pendingGen1Areas.size() < kMaxPendingGen1Areas) {
                    g_pendingGen1Areas.push_back(std::move(lodged));
                }
                return;
            }

            if (shot.generation >= generationCap) {
                return;
            }

            auto nextHitList = std::move(shot.alreadyHit);
            nextHitList.push_back(hitActor->GetFormID());
            const float clearance = Gen1PassClearance(hitActor);
            std::uniform_real_distribution<double> u01(0.0, 1.0);
            const auto roll = [&] { return u01(ProjRng()); };
            const auto nextGeneration = static_cast<std::uint8_t>(shot.generation + 1);
            // 분기·연쇄로 다시 나간 투사체는 남은 확정 관통을 잃는다(세대 0 규칙). 적중마다 굴리는 패시브 확률만 남긴다.
            auto redirected = state;
            redirected.pierce.alwaysPierce = false;
            redirected.pierce.guaranteed = 0;
            redirected.pierce.oneTimeChancePct = 0.0;

            if (cast.gen1.tempestSplits && !state.split) {
                const auto scene = FieldScene::Current();
                if (!scene) return;
                const auto targets = SplitTargets(*scene, trajectoryPoint, nextHitList);
                state.split = true;
                for (std::size_t i = 0; i <= cast.gen1.tempestSplits; ++i) {
                    const auto dir = i < targets.size() ? NormalizeVec(ActorAimCenter(targets[i].get()) - trajectoryPoint) :
                        RotateYaw(travelDir, static_cast<float>(roll() * 2.0 * std::numbers::pi));
                    relaunch(trajectoryPoint + dir * clearance, dir, hitActor, shot.remainingChain, shot.canFork, nextGeneration,
                        shot.allyPassHops, false, nextHitList, state, false);
                }
                return;
            }
            // 관통 > 분기 > 연쇄(세대 0과 같은 순서)
            if (Core::RollGen1Pierce(state.pierce, roll)) {
                CountGen1ForTest(&ProjectileRuntime::TestHitResult::gen1Pierces);
                // The direct hit and its explosion use the incoming count. Only the continuing shot gains one.
                ++shot.cast.gen1.piercedEnemies;
                const auto nextOrigin = trajectoryPoint + travelDir * clearance;
                relaunch(nextOrigin, travelDir, hitActor, shot.remainingChain, shot.canFork, nextGeneration,
                    shot.allyPassHops, false, std::move(nextHitList), state, false);
            } else if (shot.canFork) {
                auto next = redirected;
                next.forked = true;
                shot.cast.gen1.piercedEnemies = 0;
                const auto forkCount = Core::RollForkedProjectileCount(cast.additionalForkProjectileChancePct, roll);
                CountGen1ForTest(&ProjectileRuntime::TestHitResult::gen1Forks, forkCount);
                for (std::uint8_t i = 0; i < forkCount; ++i) {
                    const auto forkDir = RotateYaw(travelDir, kForkYaws[i]);
                    const auto nextOrigin = trajectoryPoint + forkDir * clearance;
                    relaunch(nextOrigin, forkDir, hitActor, shot.remainingChain, false, nextGeneration,
                        shot.allyPassHops, false, nextHitList, next, false);
                }
            } else if (shot.remainingChain > 0) {
                const auto nearby = SkillExecution::CollectHostileTargets(player, location, kChainSearchRadius);
                RE::Actor* bestChainTarget = nullptr;
                float bestDist = kChainSearchRadius;
                for (const auto& cand : nearby) {
                    if (!cand) continue;
                    if (std::ranges::find(nextHitList, cand->GetFormID()) != nextHitList.end()) continue;
                    if (state.volleyHits && std::ranges::find(*state.volleyHits, cand->GetFormID()) != state.volleyHits->end()) continue;
                    const float d = VecLen(ActorAimCenter(cand.get()) - location);
                    if (d < bestDist) {
                        bestDist = d;
                        bestChainTarget = cand.get();
                    }
                }
                if (bestChainTarget) {
                    shot.cast.gen1.chained = true;
                    CountGen1ForTest(&ProjectileRuntime::TestHitResult::gen1Chains);
                    const auto chainDir = NormalizeVec(ActorAimCenter(bestChainTarget) - trajectoryPoint);
                    const auto nextOrigin = trajectoryPoint + chainDir * clearance;
                    relaunch(nextOrigin, chainDir, hitActor, static_cast<std::uint8_t>(shot.remainingChain - 1), false,
                        nextGeneration, shot.allyPassHops, false, std::move(nextHitList), redirected, false);
                }
            }
        }

        void ResolveImpactOnMainThread(
            std::uint64_t shotId,
            RE::ObjectRefHandle hitHandle,
            RE::NiPoint3 location,
            RE::NiPoint3 backwardVel, float impactDistance, float impactAge)
        {
            TrackedShot shot{};
            {
                std::scoped_lock lk(g_shotMutex);
                const auto it = g_shots.find(shotId);
                if (it == g_shots.end()) {
                    return;
                }
                shot = std::move(it->second);
                g_handleToShotId.erase(shot.handle.native_handle());
                g_shots.erase(it);
            }

            if (!g_dataPack || !g_config) {
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->IsDead()) {
                return;
            }
            if (shot.bowShardShotId) {
                if (shot.sampleBowShardDirection) {
                    // 나오자마자 부딪힌 파편은 충돌점이 시작점 뒤로 찍힐 수 있어, 충돌 순간의 진행 방향으로 잰다.
                    constexpr float kSampleTravel = 100.0f;
                    const float length = backwardVel.Length();
                    BowGemRuntime::RecordShardDirection(shot.bowShardGroup,
                        length > 0.0f ? backwardVel * (-kSampleTravel / length) : location - shot.gen1.segmentOrigin);
                }
                const double sampledDistance = shot.bowShardLimits.range - shot.gen1.rangeRemainingSkyrim +
                    location.GetDistance(shot.gen1.lastPos);
                const double distance = std::max<double>(sampledDistance, impactDistance);
                const double age = std::isfinite(impactAge) && impactAge >= 0.0f ? impactAge : shot.elapsedUnpausedSec;
                if (auto proj = shot.handle.get(); proj && !proj->IsDeleted() &&
                    !proj->GetProjectileRuntimeData().flags.any(RE::Projectile::Flags::kDestroyed)) {
                    proj->Kill();
                }
                const auto ref = hitHandle.get();
                auto* hitActor = ref ? ref->As<RE::Actor>() : nullptr;
                if (shot.sampleBowShardDirection) {
                    const auto* base = ref ? ref->GetBaseObject() : nullptr;
                    SKSE::log::info("BowShard 충돌 {:08X}(기본 {:08X} 종류 {}) 거리 {:.1f} 시간 {:.3f}초 속도 {:.1f} 시작점에서 ({:.1f},{:.1f},{:.1f})",
                        ref ? ref->GetFormID() : 0, base ? base->GetFormID() : 0, base ? static_cast<int>(base->GetFormType()) : -1,
                        distance, age, backwardVel.Length(), location.x - shot.gen1.segmentOrigin.x,
                        location.y - shot.gen1.segmentOrigin.y, location.z - shot.gen1.segmentOrigin.z);
                }
                const auto parent = BowCombatRuntime::Find(shot.bowShardShotId);
                if (parent && parent->stats && hitActor && IsSameGen1World(shot.gen1.world) &&
                    !shot.bowShardLimits.Exceeded(distance, age) && SkillExecution::CanDamageTarget(player, hitActor, false) &&
                    shot.bowShardGroup->Claim(hitActor->GetFormID())) {
                    BowGemRuntime::ApplyShardHit(*parent, hitActor, shot.cast.skyrimHitDamage, shot.bowShardCritical, *g_dataPack, *parent->stats, distance);
                }
                return;
            }
            if (shot.gen1.active) {
                ResolveGen1Impact(std::move(shot), hitHandle, location, backwardVel, impactDistance);
                return;
            }

            auto refPtr = hitHandle.get();
            auto* ref = refPtr.get();
            auto* hitActor = ref ? ref->As<RE::Actor>() : nullptr;

            // 프로토타입 6 핵심 규약: AddImpact 3번째 인자는 진행 방향 반대 벡터이므로 반드시 부호 반전!
            const auto travelDir = NormalizeVec(RE::NiPoint3{ -backwardVel.x, -backwardVel.y, -backwardVel.z });

            // 결정 111(C-21): 아군·비조준(GMP 옆 탄·재발사) 비적대 통과 — 피해 0, 관통/분기/연쇄 미소모
            if (hitActor && !hitActor->IsDead()) {
                const bool isAlly = SkillExecution::IsAllyOfPlayer(player, hitActor);
                const bool isIndirectNonHostile = (shot.generation > 0 || !shot.isAimedPrimary) && !hitActor->IsHostileToActor(player);
                if (isAlly || isIndirectNonHostile) {
                    if (shot.allyPassHops < kMaxAllyPassHops && shot.generation < kMaxGeneration) {
                        const float clearance = ActorHorizontalClearance(hitActor);
                        auto nextOrigin = location + travelDir * clearance;
                        nextOrigin.z += kRelaunchLift * 0.4f;
                        LaunchSingleMissile(
                            shot.projLocalId, nextOrigin, travelDir, hitActor, shot.cast,
                            shot.remainingPierce, shot.remainingChain, shot.canFork, shot.alwaysPierce,
                            shot.generation, static_cast<std::uint8_t>(shot.allyPassHops + 1),
                            shot.isAimedPrimary,
                            std::move(shot.alreadyHit));
                    }
                    return;
                }
            }

            // 이미 맞힌 대상이면 중복 피해 차단
            if (hitActor && std::find(shot.alreadyHit.begin(), shot.alreadyHit.end(), hitActor->GetFormID()) != shot.alreadyHit.end()) {
                return;
            }

            Core::TargetAilmentHitDamage targetHit;
            const auto hit = RollProjectileSpellHit(shot.cast, 1.0, targetHit);
            const auto domType = DominantDamageTypeOf(shot.cast.poeBaseHitDamage);
            const bool elementalCrit = hit.isCrit && Core::HasElementalHitDamage(hit.poeDamage);
            bool anyElemCritHit = false;

            // 화염구 적중 시 지형·적 모두 소형 화염 폭발 연출 + 범위 스플래시
            if (shot.cast.gemId == "Fireball") {
                const float splashRadius = static_cast<float>(kFireballSplashRadius * std::clamp(shot.cast.areaMult, 0.5, 2.5));
                SkillExecution::SpawnAreaVfx(location, FormIds::kVfxFireBurst, splashRadius);
                ProjectileRuntime::DrawLinger(Core::LingerKind::Fire, location, splashRadius);
                const auto splashTargets = SkillExecution::CollectHostileTargets(player, location, splashRadius);
                for (const auto& st : splashTargets) {
                    if (!st || (hitActor && st.get() == hitActor)) continue;
                    if (DealSpellHit(st.get(), hit, domType, false, targetHit) && elementalCrit) {
                        anyElemCritHit = true;
                    }
                }
            }

            if (!hitActor || hitActor->IsDead()) {
                if (anyElemCritHit) {
                    CombatHooks::NotifyPlayerElementalCrit();
                }
                return;
            }

            const HitImpact::Contact contact{ *hitActor, location };
            const bool dealt = DealSpellHit(hitActor, hit, domType, shot.generation == 0 && shot.isAimedPrimary, targetHit);
            if (dealt && elementalCrit) {
                anyElemCritHit = true;
            }
            if (anyElemCritHit) {
                CombatHooks::NotifyPlayerElementalCrit();
            }

            if (shot.generation >= kMaxGeneration) {
                return;
            }

            auto nextHitList = std::move(shot.alreadyHit);
            nextHitList.push_back(hitActor->GetFormID());
            const float clearance = ActorHorizontalClearance(hitActor);

            // PoE1 재발사 우선순위: 관통(Pierce) > 분기(Fork) > 연쇄(Chain)
            // 프로토타입 6 3차 검증: 모든 재발사에 shooter = hitActor + clearance + lift 적용!
            std::uniform_real_distribution<double> u01(0.0, 1.0);
            const auto roll = [&] { return u01(ProjRng()); };
            const auto pierce = Core::RollProjectilePierce(shot.remainingPierce, shot.alwaysPierce,
                shot.cast.projectilePierceChancePct, roll);
            if (pierce.pierced) {
                auto nextOrigin = location + travelDir * clearance;
                nextOrigin.z += kRelaunchLift * 0.35f;
                LaunchSingleMissile(
                    shot.projLocalId, nextOrigin, travelDir, hitActor, shot.cast,
                    pierce.remainingPierces, shot.remainingChain, shot.canFork, shot.alwaysPierce,
                    static_cast<std::uint8_t>(shot.generation + 1), shot.allyPassHops,
                    false,
                    std::move(nextHitList));
            } else if (shot.canFork) {
                const auto forkCount = Core::RollForkedProjectileCount(shot.cast.additionalForkProjectileChancePct, roll);
                for (std::uint8_t i = 0; i < forkCount; ++i) {
                    const auto forkDir = RotateYaw(travelDir, kForkYaws[i]);
                    auto nextOrigin = location + forkDir * clearance;
                    nextOrigin.z += kRelaunchLift;
                    LaunchSingleMissile(
                        shot.projLocalId, nextOrigin, forkDir, hitActor, shot.cast,
                        0, shot.remainingChain, false, false,
                        static_cast<std::uint8_t>(shot.generation + 1), shot.allyPassHops,
                        false,
                        nextHitList);
                }
            } else if (shot.remainingChain > 0) {
                const auto nearby = SkillExecution::CollectHostileTargets(player, location, kChainSearchRadius);
                RE::Actor* bestChainTarget = nullptr;
                float bestDist = kChainSearchRadius;
                for (const auto& cand : nearby) {
                    if (!cand) continue;
                    if (std::find(nextHitList.begin(), nextHitList.end(), cand->GetFormID()) != nextHitList.end()) continue;
                    const float d = VecLen(ActorAimCenter(cand.get()) - location);
                    if (d < bestDist) {
                        bestDist = d;
                        bestChainTarget = cand.get();
                    }
                }
                if (bestChainTarget) {
                    const auto aimPt = ActorAimCenter(bestChainTarget);
                    const auto chainDir = NormalizeVec(aimPt - location);
                    auto nextOrigin = location + chainDir * clearance;
                    nextOrigin.z += kRelaunchLift;
                    LaunchSingleMissile(
                        shot.projLocalId, nextOrigin, chainDir, hitActor, shot.cast,
                        0, static_cast<std::uint8_t>(shot.remainingChain - 1), false, false,
                        static_cast<std::uint8_t>(shot.generation + 1), shot.allyPassHops,
                        false,
                        std::move(nextHitList));
                }
            }
        }

        // 방향 C(결정 296): 바인딩된 스카이림 원본 주문의 BGSProjectile 그대로 발사하고 관통·갈래·연쇄 상태를 추적한다.
        struct NativeShotFlags
        {
            bool forked = false;
            unsigned piercedEnemies = 0;
            bool sealRepeat = false;
            bool metaFired = false;  // P4b-3: 메타가 발동한 발(시전 출처 kInstant)
        };

        struct NativeShotMults
        {
            double forked = 1.0;
            double pierced = 1.0;
            double repeat = 1.0;
            float basePower = 1.0f;

            double afterChain = 1.0;
            double chainHitFactor = 1.0;

            Core::NativeTempest tempest{};

            [[nodiscard]] static NativeShotMults From(const Core::NativeSpellAugmentStats& aug, float basePower) noexcept
            {
                return aug.valid ? NativeShotMults{ aug.forkedDamageMult, aug.piercedEnemyDamageMult, aug.repeatDamageMult, basePower, aug.afterChainDamageMult }
                                 : NativeShotMults{ 1.0, 1.0, 1.0, basePower };
            }
        };

        float SanePower(float power) noexcept
        {
            return (std::isfinite(power) && power > 0.0f) ? power : 1.0f;
        }

        // 결정 297 진단: 원본 주문 복제 투사체가 무엇에 부딪혔는지(실기 확인·시험 실패 원인용, 세션 처음 60건만).
        std::atomic<std::uint32_t> g_nativeImpactLogCount{ 0 };
        void LogNativeImpact(const RE::SpellItem* spell, const RE::TESObjectREFR* ref, bool isActor, bool ally, bool dead,
            std::uint8_t generation, const NativeShotFlags& flags, float velocityDot, const RE::NiPoint3& at)
        {
            if (g_nativeImpactLogCount.fetch_add(1, std::memory_order_relaxed) >= 60) {
                return;
            }
            const auto pos = ref ? ref->GetPosition() : RE::NiPoint3{};
            SKSE::log::info("NativeSpellRuntime: spell {:08X} impact ref {:08X} (actor={}, ally={}, dead={}) gen={} forked={} piercedEnemies={} sealRepeat={} velocityDot={:.3f} at=({:.0f},{:.0f},{:.0f}) refPos=({:.0f},{:.0f},{:.0f}).",
                spell ? spell->GetFormID() : 0u, ref ? ref->GetFormID() : 0u, isActor, ally, dead, generation,
                flags.forked, flags.piercedEnemies, flags.sealRepeat, velocityDot, at.x, at.y, at.z, pos.x, pos.y, pos.z);
        }


        // 결정 297 진단: 원본 주문 재발사·반복에 실은 power. 실기 확인 때 근거가 남도록 세션 처음 40발만 적는다.
        std::atomic<std::uint32_t> g_nativeScaleLogCount{ 0 };
        void LogNativeShotScale(const RE::SpellItem* spell, const NativeShotFlags& flags, float power)
        {
            if (g_nativeScaleLogCount.fetch_add(1, std::memory_order_relaxed) >= 40) {
                return;
            }
            SKSE::log::info("NativeSpellRuntime: spell {:08X} relaunch power {:.3f} (forked={}, piercedEnemies={}, sealRepeat={}).",
                spell ? spell->GetFormID() : 0u, power, flags.forked, flags.piercedEnemies, flags.sealRepeat);
        }

        bool LaunchSingleNativeSpellMissile(
            RE::SpellItem* spell,
            const RE::NiPoint3& origin,
            const RE::NiPoint3& dir,
            RE::PlayerCharacter* player,
            std::uint8_t remPierce,
            double pierceChancePct,
            bool canFork,
            std::uint8_t remChain,
            std::uint8_t generation,
            std::vector<RE::FormID> alreadyHit,
            NativeShotFlags flags = {},
            NativeShotMults mults = {},
            RE::Actor* passThrough = nullptr,
            std::optional<float> powerOverride = std::nullopt)
        {
            if (!spell || !player) {
                return false;
            }
            // 결정 297: 원본 주문 피해는 엔진이 매기므로 PoE 적중 배율을 투사체 power로 싣는다
            // (AutoTest NVP1·NVP2: power가 직격·폭발·화상 틱에 그대로 곱해짐). 기본 power(엔진 0번 발의 이중 시전 등)를 이어받는다.
            mults.basePower = SanePower(mults.basePower);
            float power = mults.basePower;
            if (powerOverride) {
                power = SanePower(*powerOverride);
            } else if (flags.forked || flags.piercedEnemies || flags.sealRepeat) {
                power = mults.basePower * static_cast<float>(Core::NativeShotDamageScale(
                    mults.forked, mults.pierced, mults.repeat, flags.forked, flags.piercedEnemies != 0, flags.sealRepeat));
                LogNativeShotScale(spell, flags, power);
            }
            const auto* avEff = spell->GetAVEffect();
            if (!avEff || !avEff->data.projectileBase) {
                return false;
            }
            {
                std::scoped_lock lk(g_shotMutex);
                if (g_nativeShots.size() >= kMaxTrackedShots) {
                    return false;
                }
            }
            const auto ndir = NormalizeVec(dir);
            const RE::Projectile::ProjectileRot angles{
                -std::asin(std::clamp(ndir.z, -1.0f, 1.0f)),
                std::atan2(ndir.x, ndir.y)
            };
            RE::ProjectileHandle handle{};
            // 재발사(관통·갈래·연쇄)는 맞은 적을 발사자로 쏜다(결정 297 관통 재적중). 플레이어로 쏘면 맞은 적 너머에서 쏴도
            // 새 발이 첫 갱신에 같은 적의 앞면을 다시 맞혔다(AutoTest NVR4, 충돌 좌표가 첫 충돌과 같음). 세대 1이 맞은 적을
            // 발사자로 쓰는 것과 같은 이유다. 발사자는 새 발이 그 적을 벗어난 뒤(Tick, 첫 갱신 뒤) 플레이어로 되돌려
            // 다음 적의 피해·PoE 보정·처치 기록이 플레이어 것으로 남게 한다(AddImpact 직전에 되돌리면 늦었음).
            // 엔진은 새 투사체의 첫 갱신에서 '발사자 위치 → 발사 지점'을 충돌 검사한다(2026-11-30 AutoTest: 표적 너머 100·300에서
            // 바깥으로 쏜 플레이어 발이 첫 갱신에 표적 앞면을 맞힘). 그래서 플레이어를 발사자로 두면 맞은 적을 다시 맞힌다.
            // 알려진 한계(결정 298, 사용자 확정): 되돌리기 전, 첫 갱신 안(약 50ms, 시작 지점에서 약 41 단위)에 다음 적을 맞히면 그 적중은 맞은 적이
            // 발사자인 채로 처리되어 플레이어 피해가 되지 않는다(같은 편이면 피해가 아예 없음으로 보임, 추정).
            RE::Actor* launchShooter = passThrough ? passThrough : static_cast<RE::Actor*>(player);
            RE::Projectile::LaunchData data(launchShooter, origin, angles, spell);
            data.useOrigin = true;
            data.autoAim = false;
            data.power = power;
            if (flags.metaFired) {
                data.castingSource = RE::MagicSystem::CastingSource::kInstant;
            }
            RE::Projectile::Launch(&handle, data);
            if (!handle) {
                return false;
            }
            if (!passThrough) {
                SuppressTdmTargetLockOverride(handle, player);  // TDM 훅은 발사자가 플레이어일 때만 개입(되돌릴 때 다시 부름)
            }

            TrackedNativeShot shot{};
            shot.spell = spell;
            shot.handle = handle;
            shot.remainingPierce = remPierce;
            shot.pierceChancePct = pierceChancePct;
            shot.canFork = canFork;
            shot.remainingChain = remChain;
            shot.generation = generation;
            shot.alreadyHit = std::move(alreadyHit);
            shot.elapsedUnpausedSec = 0.0;
            shot.forked = flags.forked;
            shot.piercedEnemies = flags.piercedEnemies;
            shot.sealRepeat = flags.sealRepeat;
            shot.metaFired = flags.metaFired;
            shot.tempest = mults.tempest;
            shot.afterChainMult = mults.afterChain;
            shot.chainHitFactor = mults.chainHitFactor;
            shot.forkedMult = mults.forked;
            shot.piercedMult = mults.pierced;
            shot.repeatMult = mults.repeat;
            shot.basePower = mults.basePower;
            shot.launchDir = ndir;
            shot.restoreShooter = passThrough != nullptr;
            shot.launchOrigin = origin;
            {
                std::scoped_lock lk(g_shotMutex);
                shot.shotId = g_nextShotId++;
                g_nativeHandleToShotId[handle.native_handle()] = shot.shotId;
                g_nativeShots[shot.shotId] = std::move(shot);
            }
            g_totalLaunched.fetch_add(1, std::memory_order_relaxed);
            if (generation > 0) {
                g_totalRelaunches.fetch_add(1, std::memory_order_relaxed);
            }
            return true;
        }

        void ResolveNativeSpellImpactOnMainThread(
            TrackedNativeShot shot,
            RE::ObjectRefHandle hitHandle,
            RE::NiPoint3 location,
            RE::NiPoint3 backwardVel)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->IsDead() || !shot.spell || shot.generation >= kMaxGeneration) {
                return;
            }
            auto refPtr = hitHandle.get();
            auto* ref = refPtr.get();
            auto* hitActor = ref ? ref->As<RE::Actor>() : nullptr;
            const bool hitAlly = hitActor && SkillExecution::IsAllyOfPlayer(player, hitActor);
            {
                const auto vDir = NormalizeVec(RE::NiPoint3{ -backwardVel.x, -backwardVel.y, -backwardVel.z });
                const auto lDir = NormalizeVec(shot.launchDir);
                LogNativeImpact(shot.spell, ref, hitActor != nullptr, hitAlly, hitActor && hitActor->IsDead(), shot.generation,
                    NativeShotFlags{ shot.forked, shot.piercedEnemies, shot.sealRepeat, shot.metaFired },
                    vDir.x * lDir.x + vDir.y * lDir.y + vDir.z * lDir.z, location);
            }
            if (!hitActor || hitActor->IsDead() || hitAlly) {
                return;
            }
            NativeShotMults mults{ shot.forkedMult, shot.piercedMult, shot.repeatMult, shot.basePower, shot.afterChainMult,
                shot.chainHitFactor, shot.tempest };
            if (std::ranges::find(shot.alreadyHit, hitActor->GetFormID()) != shot.alreadyHit.end()) {
                return;
            }

            const auto velocityDir = NormalizeVec(RE::NiPoint3{ -backwardVel.x, -backwardVel.y, -backwardVel.z });
            const auto travelDir = VecLen(shot.launchDir) > 0.5f ? NormalizeVec(shot.launchDir) : velocityDir;
            auto nextHitList = std::move(shot.alreadyHit);
            nextHitList.push_back(hitActor->GetFormID());
            const float clearance = Gen1PassClearance(hitActor) + kNativeRelaunchMargin;
            const auto nextGen = static_cast<std::uint8_t>(shot.generation + 1);

            std::uniform_real_distribution<double> u01(0.0, 1.0);
            if (shot.tempest.splits && !shot.metaFired) {
                const auto bound = NativeSpellRuntime::FindBoundSpell(shot.spell);
                const auto scene = FieldScene::Current();
                if (scene && bound && bound->aug.valid && FieldSpellRuntime::ValidNative(shot.tempest, bound->gemInstanceId) &&
                    scene->Eligible(hitActor)) {
                    const auto targets = SplitTargets(*scene, location, nextHitList);
                    // 스킬 젬처럼 첫 적중에서만 분할한다. 그 뒤에는 각 발이 관통·갈래·연쇄를 이어받는다.
                    mults.tempest.splits = 0;
                    for (std::size_t i = 0; i <= shot.tempest.splits; ++i) {
                        const auto dir = i < targets.size() ? NormalizeVec(ActorAimCenter(targets[i].get()) - location) :
                            RotateYaw(travelDir, static_cast<float>(u01(ProjRng()) * 2.0 * std::numbers::pi));
                        LaunchSingleNativeSpellMissile(shot.spell, location + dir * clearance, dir, player,
                            shot.remainingPierce, shot.pierceChancePct, shot.canFork, shot.remainingChain, nextGen, nextHitList,
                            NativeShotFlags{ shot.forked, shot.piercedEnemies, shot.sealRepeat, false }, mults, hitActor);
                    }
                    return;
                }
            }
            bool didPierce = false;
            std::uint8_t nextPierce = shot.remainingPierce;
            double nextPierceChance = shot.pierceChancePct;
            if (nextPierce > 0) {
                didPierce = true;
                --nextPierce;
            } else if (nextPierceChance > 0.0 && u01(ProjRng()) * 100.0 < nextPierceChance) {
                didPierce = true;
                nextPierceChance = 0.0;
            }

            // PoE2 우선순위: 관통 > 갈래 > 연쇄 (원본 스카이림 주문의 BGSProjectile 그대로 재발사)
            if (didPierce) {
                // 관통한 발은 맞은 적의 몸 너머(진행 방향 + 몸 너비)에서 다시 나간다. 원본 주문은 피해를 엔진이 매기므로 세대 1처럼
                // 발사자를 맞은 적으로 바꿔 충돌을 피할 수 없다(발사자가 플레이어여야 PoE 보정·처치 기록이 붙음).
                const auto nextOrigin = location + travelDir * clearance;
                if (g_nativeImpactLogCount.load(std::memory_order_relaxed) < 60) {
                    const auto a = hitActor->GetPosition();
                    SKSE::log::info("NativeSpellRuntime: pierce relaunch at=({:.0f},{:.0f},{:.0f}) actor=({:.0f},{:.0f},{:.0f}) origin=({:.0f},{:.0f},{:.0f}) dir=({:.3f},{:.3f},{:.3f}) clearance={:.0f}.",
                        location.x, location.y, location.z, a.x, a.y, a.z, nextOrigin.x, nextOrigin.y, nextOrigin.z,
                        travelDir.x, travelDir.y, travelDir.z, clearance);
                }
                LaunchSingleNativeSpellMissile(shot.spell, nextOrigin, travelDir, player,
                    nextPierce, nextPierceChance, shot.canFork, shot.remainingChain, nextGen, std::move(nextHitList),
                    NativeShotFlags{ shot.forked, shot.piercedEnemies + 1, shot.sealRepeat, shot.metaFired }, mults, hitActor);
            } else if (shot.canFork) {
                constexpr std::array yawOffsets{ -kForkAngleRad, kForkAngleRad };
                for (const float off : yawOffsets) {
                    const auto forkDir = RotateYaw(travelDir, off);
                    const auto nextOrigin = location + forkDir * clearance;
                    LaunchSingleNativeSpellMissile(shot.spell, nextOrigin, forkDir, player,
                        0, 0.0, false, shot.remainingChain, nextGen, nextHitList,
                        NativeShotFlags{ true, 0, shot.sealRepeat, shot.metaFired }, mults, hitActor);
                }
            } else if (shot.remainingChain > 0) {
                const auto nearby = SkillExecution::CollectHostileTargets(player, location, kChainSearchRadius);
                RE::Actor* bestTarget = nullptr;
                float bestDist = kChainSearchRadius;
                for (const auto& cand : nearby) {
                    if (!cand) continue;
                    if (std::ranges::find(nextHitList, cand->GetFormID()) != nextHitList.end()) continue;
                    const float d = VecLen(ActorAimCenter(cand.get()) - location);
                    if (d < bestDist) {
                        bestDist = d;
                        bestTarget = cand.get();
                    }
                }
                if (bestTarget) {
                    const auto chainDir = NormalizeVec(ActorAimCenter(bestTarget) - location);
                    const auto nextOrigin = location + chainDir * clearance;
                    // Only the synchronous hit is reduced. Engine power would also scale later damage ticks.
                    auto chained = mults;
                    chained.chainHitFactor = mults.afterChain;
                    LaunchSingleNativeSpellMissile(shot.spell, nextOrigin, chainDir, player,
                        0, 0.0, false, static_cast<std::uint8_t>(shot.remainingChain - 1), nextGen, std::move(nextHitList),
                        NativeShotFlags{ shot.forked, shot.piercedEnemies, shot.sealRepeat, shot.metaFired }, chained, hitActor);
                }
            }
        }

        struct NativeShooterRestore
        {
            std::uint64_t shotId = 0;
            RE::ProjectileHandle handle{};
            RE::NiPoint3 launchOrigin{};
        };

        // 재발사 발이 발사 지점에서 움직였으면(엔진 첫 갱신을 지남) 발사자와 공격 원인을 플레이어로 되돌린다. 주 갱신 스레드.
        void RestoreNativeRelaunchShooters(const std::vector<NativeShooterRestore>& candidates)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || candidates.empty()) {
                return;
            }
            constexpr float kMovedEnough = 4.0f;
            for (const auto& c : candidates) {
                const auto proj = c.handle.get();
                if (!proj) {
                    continue;
                }
                if (proj->GetPosition().GetDistance(c.launchOrigin) < kMovedEnough) {
                    continue;  // 아직 첫 갱신 전
                }
                // TDM 2.2.6 훅은 '발사자=플레이어, desiredTarget 비어 있음'일 때 락 없이 맵을 고친다(결정 291).
                // 그 상태가 한순간도 없도록 desiredTarget을 먼저 채우고 발사자를 바꾼다(2026-11-30 검수).
                SuppressTdmTargetLockOverride(c.handle, player);
                auto& rt = proj->GetProjectileRuntimeData();
                rt.shooter = player->GetHandle();
                if (auto* cause = player->GetActorCause()) {
                    rt.actorCause.reset(cause);  // 공격 원인(어그로·범죄 판정)도 플레이어로
                }
                {
                    std::scoped_lock lk(g_shotMutex);
                    if (const auto it = g_nativeShots.find(c.shotId); it != g_nativeShots.end()) {
                        it->second.restoreShooter = false;
                    }
                }
                if (g_nativeImpactLogCount.load(std::memory_order_relaxed) < 60) {
                    SKSE::log::info("NativeSpellRuntime: relaunch shot {} shooter restored to player after {:.0f} units.",
                        c.shotId, proj->GetPosition().GetDistance(c.launchOrigin));
                }
            }
        }

        struct MissileAddImpactHook
        {
            static constexpr std::size_t kIndex = 0xBD;

            static RE::Projectile::ImpactData* Thunk(
                RE::MissileProjectile* self,
                RE::TESObjectREFR* hitRef,
                const RE::NiPoint3& location,
                const RE::NiPoint3& velocity,
                RE::hkpCollidable* collidable,
                std::int32_t arg6,
                std::uint32_t arg7)
            {
                const auto generation = g_queue ? g_queue->CurrentGeneration() : 0;
                auto* result = original(self, hitRef, location, velocity, collidable, arg6, arg7);
                if (!self || !g_queue || MapDeviceRuntime::IsUninstallCleanupActive()) {
                    return result;
                }

                const auto handleVal = self->GetHandle().native_handle();
                std::uint64_t matchedShotId = 0;
                {
                    std::scoped_lock lk(g_shotMutex);
                    if (generation != g_queue->CurrentGeneration()) {
                        return result;
                    }
                    const auto hitIt = g_handleToShotId.find(handleVal);
                    if (hitIt != g_handleToShotId.end()) {
                        const auto shotIt = g_shots.find(hitIt->second);
                        if (shotIt != g_shots.end() && !shotIt->second.impacted) {
                            shotIt->second.impacted = true;
                            matchedShotId = shotIt->second.shotId;
                        }
                    }
                }

                if (matchedShotId != 0) {
                    g_totalImpacts.fetch_add(1, std::memory_order_relaxed);
                    const RE::ObjectRefHandle refHandle = hitRef ? hitRef->GetHandle() : RE::ObjectRefHandle{};
                    const RE::NiPoint3 locCopy = location;
                    const RE::NiPoint3 velCopy = velocity;
                    const auto& runtime = self->GetProjectileRuntimeData();
                    const float impactDistance = runtime.distanceMoved;
                    const float impactAge = runtime.livingTime;
                    g_queue->EnqueueForGeneration(generation, [matchedShotId, refHandle, locCopy, velCopy, impactDistance, impactAge]() {
                        if (!MapDeviceRuntime::IsUninstallCleanupActive()) {
                            ResolveImpactOnMainThread(matchedShotId, refHandle, locCopy, velCopy, impactDistance, impactAge);
                        }
                    });
                } else {
                    // 방향 C(결정 296): 바인딩된 스카이림 원본 주문 투사체(엔진 원본 0번 발 및 복제 발 모두) 관통·갈래·연쇄 처리
                    std::optional<TrackedNativeShot> nativeShot;
                    bool alreadyProcessed = false;
                    {
                        std::scoped_lock lk(g_shotMutex);
                        if (generation != g_queue->CurrentGeneration()) {
                            return result;
                        }
                        if (const auto nit = g_nativeHandleToShotId.find(handleVal); nit != g_nativeHandleToShotId.end()) {
                            // 검수: 추적 투사체도 g_nativeImpactedHandles에 즉시 등록해 중복 AddImpact 시 generation=0 재생성을 원천 차단한다.
                            const auto sit = g_nativeShots.find(nit->second);
                            (void)MarkNativeHandleImpactedLocked(handleVal,
                                sit != g_nativeShots.end() ? ProjectileRuntime::NativeImpact{ sit->second.piercedEnemies,
                                    sit->second.chainHitFactor, sit->second.tempest } : ProjectileRuntime::NativeImpact{});
                            if (sit != g_nativeShots.end() && !sit->second.impacted) {
                                sit->second.impacted = true;
                                nativeShot = std::move(sit->second);
                                g_nativeShots.erase(sit);
                            }
                            g_nativeHandleToShotId.erase(nit);
                            alreadyProcessed = true;
                        } else if (g_nativeImpactedHandles.contains(handleVal)) {
                            alreadyProcessed = true;
                        }
                    }

                    if (!alreadyProcessed && hitRef) {
                        const auto& rt = self->GetProjectileRuntimeData();
                        auto* player = RE::PlayerCharacter::GetSingleton();
                        if (player && rt.spell && rt.shooter.get().get() == player) {
                            if (const auto bound = NativeSpellRuntime::FindBoundSpell(rt.spell);
                                bound && bound->aug.valid && bound->spell) {
                                bool passiveFork = false, claimed = false;
                                Core::NativeTempest tempest;
                                {
                                    // A competing impact must not take the stored roll
                                    // separately from the one callback that owns this hit.
                                    std::scoped_lock lk(g_shotMutex);
                                    if (generation != g_queue->CurrentGeneration()) return result;
                                    passiveFork = g_nativeForks.Take(handleVal);
                                    tempest = NativeTempestLocked(handleVal);
                                    if (tempest.binding || passiveFork || bound->aug.pierceCount > 0 || bound->aug.pierceChancePct > 0.0 ||
                                        bound->aug.forkEnabled || bound->aug.chainCount > 0)
                                        claimed = MarkNativeHandleImpactedLocked(handleVal, { 0, 1.0, tempest });
                                }
                                if (claimed) {
                                    TrackedNativeShot fresh{};
                                    fresh.spell = bound->spell;
                                    fresh.tempest = tempest;
                                    fresh.handle = self;
                                    fresh.remainingPierce = bound->aug.pierceCount;
                                    fresh.pierceChancePct = bound->aug.pierceChancePct;
                                    fresh.canFork = passiveFork || bound->aug.forkEnabled;
                                    fresh.remainingChain = bound->aug.chainCount;
                                    fresh.generation = 0;
                                    // 엔진이 쏜 0번 발: 잡은 때의 칸 배율과 그 발의 power(이중 시전 등)를 재발사가 이어받는다.
                                    const auto m = NativeShotMults::From(bound->aug, SanePower(rt.power));
                                    fresh.afterChainMult = m.afterChain;
                                    fresh.forkedMult = m.forked;
                                    fresh.piercedMult = m.pierced;
                                    fresh.repeatMult = m.repeat;
                                    fresh.basePower = m.basePower;
                                    // 진행 방향은 AddImpact 속도 인자를 쓴다(launchDir 비움). AutoTest에서 우리 발의 속도 방향과 발사 방향의
                                    // 내적이 늘 1.000이었다.
                                    nativeShot = std::move(fresh);
                                }
                            }
                        }
                    }

                    if (nativeShot.has_value()) {
                        const RE::ObjectRefHandle refHandle = hitRef ? hitRef->GetHandle() : RE::ObjectRefHandle{};
                        const RE::NiPoint3 locCopy = location;
                        const RE::NiPoint3 velCopy = velocity;
                        g_queue->EnqueueForGeneration(generation, [shot = std::move(*nativeShot), refHandle, locCopy, velCopy]() mutable {
                            if (!MapDeviceRuntime::IsUninstallCleanupActive()) {
                                ResolveNativeSpellImpactOnMainThread(std::move(shot), refHandle, locCopy, velCopy);
                            }
                        });
                    }
                }
                return result;
            }

            static inline REL::Relocation<decltype(Thunk)> original;
        };

        // ActiveEffect has no projectile handle. Associate synchronous direct damage only, never
        // a later tick or a different missile of the same spell. Nested impacts restore the outer one.
        struct MissileProcessImpactsHook
        {
            static inline thread_local RE::MissileProjectile* current = nullptr;

            static bool Thunk(RE::MissileProjectile* self)
            {
                struct Restore
                {
                    RE::MissileProjectile* previous;
                    ~Restore() { current = previous; }
                } restore{ current };
                current = self;
                return original(self);
            }

            static inline REL::Relocation<decltype(Thunk)> original;
        };

        template <class Base, class Result, class... Args>
        auto MemberFnToThunk(Result (Base::*)(Args...)) -> Result (*)(Base*, Args...);
        static_assert(std::is_same_v<decltype(&MissileAddImpactHook::Thunk), decltype(MemberFnToThunk(&RE::MissileProjectile::AddImpact))>);
        static_assert(std::is_same_v<decltype(&MissileProcessImpactsHook::Thunk),
            decltype(MemberFnToThunk(&RE::MissileProjectile::ProcessImpacts))>);
    }


    bool ProjectileRuntime::FindTotemGround(const RE::NiPoint3& origin, const RE::NiPoint3& direction,
                         float range, RE::NiPoint3& result)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !(range > 0.0f) || !std::isfinite(range)) return false;
        const auto length = direction.Length();
        if (!(length > 0.0001f) || !std::isfinite(length)) return false;
        // Aim can originate at a third-person camera. Limit the final distance
        // from the player and also test the player's own unobstructed line.
        const auto distance = range + origin.GetDistance(player->GetPosition());
        const auto ray = CastWorldAimRay(player, origin, origin + direction * (distance / length), true, false, 0, true);
        if (!ray.hit || ray.hitActor || !(ray.normalZ >= 0.7071f) ||
            !(ray.position.GetDistance(player->GetPosition()) <= range)) return false;
        result = ray.position + RE::NiPoint3{0, 0, 2};
        return true;  // Check the footprint after the ledger has identified any replacement.
    }

    namespace
    {
    // passBodies면 플레이어와 자리 사이에 선 액터를 막힌 것으로 보지 않는다. 자리에 겹쳐 선 액터는 언제나 막는다.
    std::string_view GroundProblem(RE::PlayerCharacter* player, const RE::NiPoint3& point,
        RE::FormID replacing, bool skipLoose, bool passBodies)
    {
        constexpr std::string_view kNear = POE_MOD_TITLE ": 너무 가까운 자리에는 토템을 설치할 수 없습니다.";
        constexpr std::string_view kBlocked = POE_MOD_TITLE ": 토템을 설치할 자리가 막혀 있습니다. 빈 땅을 겨누세요.";
        constexpr std::string_view kUneven = POE_MOD_TITLE ": 토템은 평평한 땅에만 설치할 수 있습니다.";
        const auto refuse = [](std::string_view why, const char* check, const AimRayHit& ray) {
            SKSE::log::info("TotemGround: {} 검사에서 막힘(층 {}, 물건 {:08X}, 기울기 {:.2f}).", check, static_cast<int>(ray.layer), ray.base, ray.normalZ);
            return why;
        };
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!player || !lists) return kBlocked;
        const auto up = RE::NiPoint3{0, 0, 1};
        const auto start = player->GetPosition() + up * 54.0f;
        const auto eye = point + up * 36.0f;
        const auto cast = [&](const RE::NiPoint3& from, const RE::NiPoint3& to, bool skipActors = false, bool skipAllies = false) {
            return CastWorldAimRay(player, from, to, skipAllies, skipActors, replacing, skipLoose);
        };
        if (player->GetPosition().GetDistance(point) < Core::kTotemRadius + 24.0f) return kNear;
        for (const auto& handle : lists->highActorHandles) {
            const auto actor = handle.get();
            if (!actor || actor->GetFormID() == replacing || actor->IsDisabled() || actor->IsDead()) continue;
            if (ProjectileGeometry::DistanceToBody(eye, actor.get()) < Core::kTotemRadius) return kBlocked;
        }
        const auto sight = cast(start, eye, passBodies, true);  // 앞에 선 내 소환수 너머에도 설치할 수 있다
        if (sight.hit && sight.position.GetDistance(eye) > 2.0f) return refuse(kBlocked, "시야", sight);
        const auto floor = cast(eye, point - up * 10.0f);
        if (!floor.hit || floor.hitActor || !(floor.normalZ >= 0.7071f) ||
            !(floor.position.GetDistance(point) <= 6.0f)) return refuse(kUneven, "바닥", floor);
        const auto overhead = cast(point + up * 4.0f, point + up * 76.0f);
        if (overhead.hit) return refuse(kBlocked, "머리 위", overhead);
        for (unsigned i = 0; i < 8; ++i) {
            const auto angle = static_cast<float>(i) * 0.7853981634f;
            const auto edge = eye + RE::NiPoint3{std::cos(angle), std::sin(angle), 0} * Core::kTotemRadius;
            if (const auto side = cast(eye, edge); side.hit) return refuse(kBlocked, "둘레", side);
            const auto foot = cast(edge, edge - up * 56.0f);
            if (!foot.hit || foot.hitActor || !(foot.normalZ >= 0.7071f) || std::abs(foot.position.z - point.z) > 18.0f)
                return refuse(kUneven, "발밑", foot);
        }
        return {};
    }
    }

    std::string_view ProjectileRuntime::TotemGroundProblem(RE::PlayerCharacter* player, const RE::NiPoint3& point,
        RE::FormID replacing, bool skipLoose)
    {
        return GroundProblem(player, point, replacing, skipLoose, false);
    }

    bool ProjectileRuntime::CanLand(RE::PlayerCharacter* player, const RE::NiPoint3& point)
    {
        return GroundProblem(player, point, 0, true, true).empty();
    }

    RE::NiPoint3 ProjectileRuntime::TotemAimPoint(RE::Actor* target)
    {
        return ProjectileGeometry::ActorAimCenter(target);
    }

    RE::NiPointer<RE::Actor> ProjectileRuntime::TraceTotemShot(const RE::NiPoint3& from, const RE::NiPoint3& unitDir,
                                           float range, RE::NiPoint3& end)
    {
        end = from + unitDir * range;
        auto ray = CastWorldAimRay(RE::PlayerCharacter::GetSingleton(), from, end, true);
        if (ray.hit) end = ray.position;
        return ray.hitActor;
    }

    bool ProjectileRuntime::HasTotemSight(const RE::NiPoint3& from, const RE::NiPoint3& to,
                       RE::Actor* allowed, RE::NiPoint3& contact)
    {
        const auto ray = CastWorldAimRay(RE::PlayerCharacter::GetSingleton(), from, to, true);
        contact = ray.hit ? ray.position : to;
        return !ray.hit || (allowed && ray.hitActor.get() == allowed) ||
            (!ray.hitActor && contact.GetDistance(to) <= 1.0f);
    }

    void ProjectileRuntime::DrawTotemShot(const RE::NiPoint3& from, const RE::NiPoint3& to, Core::TotemKind kind)
    {
        using K = Core::TotemKind;
        using namespace ModelEffects;
        if (Core::IsBallista(kind)) {
            // 쏘는 자리는 쇠뇌 몸 한가운데라 그대로 두면 불꽃이 몸에 가린다. 활 앞으로 내민다.
            constexpr float kBowAhead = 40.0f;
            auto ahead = to - from;
            const float reach = ahead.Unitize();
            Play(kBoltLaunch, from + ahead * std::min(kBowAhead, reach * 0.5f), 1.5f, Core::kBoltLaunchSec, ahead);
            SoundEffects::Play(Core::SoundCue::FragmentShot, from);
        }
        switch (kind) {
        case K::Mortar:
            Play(kFireSmoke, to, 0.65f, 0.8f);
            Play(kFireEmbers, to, 0.50f, 0.65f);
            break;
        case K::Shockwave:
            Play(kSlamAfter, to, 0.75f, 0.90f);
            break;
        case K::Warrior:
            Play(kSlamAfter, to, 0.36f, 0.55f);
            break;
        case K::Effigy:
            Play(kPoisonBurst, to, 0.65f, 0.75f);
            break;
        case K::Spell:
            DrawArcBolt(from, to);
            break;
        default:
            PlayAlong(kBoltStreak, from, to, kModelRadius, Core::kBoltStreakSec, 0.0f);
            Play(kLodgedDart, to, kind == K::Siege ? 1.25f : 0.8f, 0.70f, to - from);
            Play(kBoltImpact, to, 0.25f, 0.28f);
            break;
        }
    }

    void ProjectileRuntime::DrawArcBolt(const RE::NiPoint3& from, const RE::NiPoint3& to)
    {
        SpawnArcBoltBetween(RE::PlayerCharacter::GetSingleton(), from, to);
    }

    void ProjectileRuntime::DrawSkyBolt(const RE::NiPoint3& at, float radius)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) return;
        auto ground = at;
        if (const float z = GroundZ(player, at); std::isfinite(z)) ground.z = z;

        const auto facing = NextModelFacing();
        constexpr float kStrokeSec = 0.5f, kImpactSec = 1.2f;
        // 좁은 범위에는 가는 줄기를 쓴다. 천둥의 전령은 코앞의 적에게 연달아 떨어진다.
        const float strokeScale = std::clamp(radius / 200.0f, 0.6f, 1.0f);
        if (ModelEffects::Play(ModelEffects::kSkyBolt, ground, strokeScale, kStrokeSec, facing)) {
            ModelEffects::Play(ModelEffects::kBoltImpact, ground, radius / ModelEffects::kModelRadius, kImpactSec, facing);
        } else {
            constexpr float kPlainHeight = 200.0f;
            SkillExecution::SpawnHarmlessVfx(ground + RE::NiPoint3{ 0.0f, 0.0f, kPlainHeight }, FormIds::kVfxArcBolt,
                RE::NiPoint3{ std::numbers::pi_v<float> * 0.5f, 0.0f, 0.0f }, 1.0f, 0.55f);
        }
        // 모델에는 빛이 없다. 기존 번개 폭발을 작게 겹쳐 둘레를 비춘다.
        SkillExecution::SpawnHarmlessVfx(ground, FormIds::kVfxShockNova, {}, 0.2f, 0.8f);
        SoundEffects::Play(SoundEffects::SoundCue::Thunder, ground);
    }

    void ProjectileRuntime::DrawStormCharge(std::uint64_t id, const RE::NiPoint3& at, const Core::StormCharge& charge)
    {
        if (g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) return;
        ModelEffects::Hold(ModelEffects::Owner::StormSpark, id, ModelEffects::kStormSpark, at, charge.SparkScale());
        if (charge.Swelling()) ModelEffects::Hold(ModelEffects::Owner::StormCharge, id, ModelEffects::kStormCharge, at, 1.0f);
    }

    void ProjectileRuntime::EndStormCharge(std::uint64_t id)
    {
        ModelEffects::Drop(ModelEffects::Owner::StormSpark, id);
        ModelEffects::Drop(ModelEffects::Owner::StormCharge, id);
    }

    void ProjectileRuntime::DrawFrostFloor(FrostFloor kind, const RE::NiPoint3& at, const RE::NiPoint3& direction, float radius)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !(radius > 0.0f) || g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) return;
        const float z = GroundZ(player, at);
        constexpr float kReach = 230.0f;  // 나는 용이나 절벽 밖처럼 바닥이 멀면 얼 자리가 없다
        if (!std::isfinite(z) || at.z - z > kReach) return;
        const bool rubble = kind == FrostFloor::Rubble;
        if (!g_lingering.Admit(rubble ? Core::LingerKind::IceRubble : Core::LingerKind::FrostCrust, at.x, at.y, z, radius)) return;
        const RE::NiPoint3 flat{ direction.x, direction.y, 0.0f };
        ModelEffects::Play(rubble ? ModelEffects::kIceRubble : ModelEffects::kFrostCrust, { at.x, at.y, z },
            std::min(radius / ModelEffects::kModelRadius, 1.6f), rubble ? Core::kIceRubbleSec : Core::kFrostCrustSec,
            VecLen(flat) > 0.05f ? NormalizeVec(flat) : NextModelFacing());
    }

    void ProjectileRuntime::DrawPoisonBurst(const RE::NiPoint3& at, float radius)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) return;
        const auto facing = NextModelFacing();
        constexpr float kBurstSec = 1.3f, kRingSec = 1.4f;
        // 몸통 높이의 폭발은 반경이 커져도 화면을 다 덮지 않게 덜 키운다. 피해 범위는 바닥의 고리가 보여 준다.
        const float burstScale = std::clamp(radius / 150.0f, 0.6f, 1.4f);
        if (ModelEffects::Play(ModelEffects::kPoisonBurst, at, burstScale, kBurstSec, facing)) {
            // 나는 용처럼 아래에 바닥이 없으면 고리는 그리지 않는다.
            if (const float z = GroundZ(player, at); std::isfinite(z)) {
                ModelEffects::Play(ModelEffects::kPoisonRing, { at.x, at.y, z }, radius / ModelEffects::kModelRadius, kRingSec, facing);
            }
        } else {
            constexpr float kPlainModelRadius = 140.0f;  // 여진의 지면 연출
            SkillExecution::SpawnHarmlessVfx(at, FormIds::kVfxSlamBurst, {}, radius / kPlainModelRadius);
        }
        SoundEffects::Play(SoundEffects::SoundCue::PoisonBurst, at);
    }

    void ProjectileRuntime::DrawLinger(Core::LingerKind kind, const RE::NiPoint3& at, float radius)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) return;
        if (!g_lingering.Admit(kind, at.x, at.y, at.z, radius)) return;
        const auto facing = NextModelFacing();
        const float scale = radius / ModelEffects::kModelRadius;
        if (kind == Core::LingerKind::Frost) {
            // 찬 구름은 무거워 바닥에 깔린다. 바닥이 가까우면 그 위로 내린다.
            auto low = at;
            if (const float z = GroundZ(player, at); std::isfinite(z) && at.z - z < 2.0f * radius) low.z = std::min(at.z, z + 0.35f * radius);
            ModelEffects::Play(ModelEffects::kFrostAfter, low, scale, Core::kFrostAfterSec, facing);
            return;
        }
        if (kind == Core::LingerKind::Fire) ModelEffects::Play(ModelEffects::kFireSmoke, at, scale, Core::kFireSmokeSec, facing);
        if (kind == Core::LingerKind::Fireball)
            ModelEffects::Play(ModelEffects::kFireballBlasts[g_fireballBlast].smoke, at, scale, Core::kFireSmokeSec, facing);

        // 폭발이 닿지 않는 바닥에는 자국을 남기지 않는다. 번개는 언제나 바닥까지 내려온다(DrawSkyBolt).
        const float z = GroundZ(player, at);
        if (!std::isfinite(z) || (kind != Core::LingerKind::Storm && at.z - z > radius)) return;
        constexpr float kStep = 80.0f, kProbeLift = 40.0f;  // 40도 오르막에서도 바닥 위에서 재기 시작한다
        const auto floor = [&](float x, float y) { return GroundZ(player, { at.x + x, at.y + y, z + kProbeLift }); };
        const auto up = Core::FloorNormalOf(z, floor(kStep, 0.0f), floor(-kStep, 0.0f), floor(0.0f, kStep), floor(0.0f, -kStep), kStep);
        const auto onFloor = [&](const char* model, float seconds) { ModelEffects::Play(model, { at.x, at.y, z }, scale, seconds, facing, up); };
        switch (kind) {
        case Core::LingerKind::Ice: onFloor(ModelEffects::kIceAfter, Core::kIceAfterSec); break;
        case Core::LingerKind::Fire: onFloor(ModelEffects::kFireEmbers, Core::kFireEmbersSec); break;
        case Core::LingerKind::Fireball: onFloor(ModelEffects::kFireballEmbers, Core::kFireEmbersSec); break;
        case Core::LingerKind::Slam: onFloor(ModelEffects::kSlamAfter, Core::kSlamAfterSec); break;
        case Core::LingerKind::Storm: onFloor(ModelEffects::kStormScar, Core::kStormScarSec); break;
        case Core::LingerKind::HeraldIce: onFloor(ModelEffects::kHeraldIce, Core::kHeraldIceSec); break;
        case Core::LingerKind::HeraldAsh: onFloor(ModelEffects::kHeraldAsh, Core::kHeraldAshSec); break;
        case Core::LingerKind::Frost:
        case Core::LingerKind::Plague:
        case Core::LingerKind::FrostCrust:
        case Core::LingerKind::IceRubble: break;  // 바닥에 남기지 않거나 제 함수가 그린다
        }
    }

    void ProjectileRuntime::DrawBowHit(const Core::BowArrowHit& hit, const RE::NiPoint3& at, const RE::NiPoint3& direction, bool onBody)
    {
        if (g_testHitTargetAtomic.load(std::memory_order_acquire) != 0 || !hit.shot || !hit.shot->gemStats) return;
        using enum Core::BowGemEffect;
        const auto effect = hit.shot->gemStats->effect;
        const char* streak = effect == LightningBeams || effect == StormcallerBolt ? ModelEffects::kArrowStreakLightning :
            effect == IceShards || effect == Snipe ? ModelEffects::kArrowStreakCold :
            effect == PoisonBurst ? ModelEffects::kArrowStreakPoison : nullptr;
        if (!streak) return;
        constexpr double kShortest = 60.0, kLongest = 520.0;  // 코앞에서 맞으면 자취가 몸에 묻히고, 길면 화면을 가로지른다
        const auto way = NormalizeVec(direction) * static_cast<float>(std::min(hit.flight.travel.Leg(), kLongest));
        const auto reach = Core::ReachTo(way.x, way.y, way.z);
        if (reach && reach->length >= kShortest) {
            const auto facing = RE::NiPoint3{ static_cast<float>(reach->x), static_cast<float>(reach->y), 0.0f };
            ModelEffects::Play(streak, at - way, static_cast<float>(reach->length) / ModelEffects::kModelRadius,
                Core::kArrowStreakSec, facing, reach->up);
        }
        if (!onBody) return;
        if (effect == LightningBeams) DrawArcHit(at, 0.7f);
        else if (effect == IceShards) {
            ModelEffects::Play(ModelEffects::kIcePuff, at, 0.75f, Core::kIcePuffSec, direction);
            DrawFrostFloor(FrostFloor::Crust, at, direction, 75.0f);
        }
    }

    void ProjectileRuntime::DrawPlagueStream(const RE::NiPoint3& corpse, const RE::Actor& target)
    {
        if (g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) return;
        const auto feet = target.GetPosition();
        // 여러 시체에서 한 적에게 한꺼번에 번져도 줄기는 하나만 그린다.
        constexpr float kBodyWidth = 60.0f, kCorpseHeight = 30.0f;
        if (!g_lingering.Admit(Core::LingerKind::Plague, feet.x, feet.y, feet.z, kBodyWidth)) return;
        const auto from = corpse + RE::NiPoint3{ 0.0f, 0.0f, kCorpseHeight };
        const auto chest = ModelEffects::BodyCenter(target);
        if (const auto reach = Core::ReachTo(chest.x - from.x, chest.y - from.y, chest.z - from.z)) {
            ModelEffects::Play(ModelEffects::kPlagueStream, from, static_cast<float>(reach->length) / ModelEffects::kModelRadius, Core::kPlagueStreamSec,
                { static_cast<float>(reach->x), static_cast<float>(reach->y), 0.0f }, reach->up);
        }
        ModelEffects::Play(ModelEffects::kPlagueSplash, chest, target.GetScale(), Core::kPlagueSplashSec, NextModelFacing());
    }

    bool ProjectileRuntime::LaunchBowIceShard(const Core::BowArrowHit& parent,
        const std::shared_ptr<Core::BowShardGroup>& group, RE::Actor* hitActor, const RE::NiPoint3& origin,
        const RE::NiPoint3& direction, double speedMult, double skyrimDamage)
    {
        if (!parent.shot || !parent.shot->gemStats || !group || !hitActor || !g_queue) return false;
        Core::TriggeredSpellCast cast;
        cast.projectileSpeedMult = speedMult;
        cast.skyrimHitDamage = skyrimDamage;
        return LaunchSingleMissile(FormIds::kProjFrostDarts, origin, direction, hitActor, cast, 0, 0, false, false,
            0, 0, false, {}, nullptr, &parent, group);
    }

    float ProjectileRuntime::GroundZ(RE::PlayerCharacter* player, const RE::NiPoint3& position)
    {
        return SampleTerrainHoverZ(player, position, std::numeric_limits<float>::quiet_NaN(), 0.0f);
    }

    float ProjectileRuntime::WallDistance(RE::PlayerCharacter* player, const RE::NiPoint3& from, const RE::NiPoint3& direction, float reach)
    {
        const auto hit = CastWorldAimRay(player, from, from + direction * reach, false, true, 0, true);
        return hit.hit ? std::min(reach, hit.position.GetDistance(from)) : reach;
    }

    std::string ProjectileRuntime::WallBetween(RE::PlayerCharacter* player, const RE::NiPoint3& from, const RE::NiPoint3& to)
    {
        const auto hit = CastWorldAimRay(player, from, to, false, true, 0, true);
        if (!hit.hit) return {};
        return std::format("층 {}, 물건 {:08X}, 거리 {:.0f}", static_cast<int>(hit.layer), hit.base, hit.position.GetDistance(from));
    }

    void ProjectileRuntime::InstallNativePierceTracking()
    {
        using Hook = MissileProcessImpactsHook;
        if (Hook::original.address()) return;
        if (REL::Module::get().version() != Addresses::kSupportedAeVersion) {
            SKSE::log::warn("Native spell pierce bonus and after-chain hit modifier disabled on unverified runtime.");
            return;
        }
        REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_MissileProjectile[0] };
        constexpr auto slot = Addresses::kMissileProcessImpactsSlot;
        if (reinterpret_cast<const std::uintptr_t*>(vtable.address())[slot] !=
            REL::ID(Addresses::kAeMissileProcessImpactsId).address()) {
            SKSE::log::warn("Native spell pierce bonus and after-chain hit modifier disabled: MissileProjectile::ProcessImpacts already modified.");
            return;
        }
        Hook::original = vtable.write_vfunc(slot, Hook::Thunk);
        SKSE::log::info("ProjectileRuntime: installed native spell pierce and chain tracking for choice rules.");
    }

    ProjectileRuntime::NativeImpact ProjectileRuntime::CurrentNativeImpact(const RE::MagicItem* spell) noexcept
    {
        auto* missile = MissileProcessImpactsHook::current;
        if (!spell || !missile || missile->GetProjectileRuntimeData().spell != spell) return {};
        const auto handle = missile->GetHandle().native_handle();
        std::scoped_lock lk(g_shotMutex);
        if (const auto active = g_nativeHandleToShotId.find(handle); active != g_nativeHandleToShotId.end()) {
            const auto shot = g_nativeShots.find(active->second);
            return shot != g_nativeShots.end() ? NativeImpact{ shot->second.piercedEnemies, shot->second.chainHitFactor,
                shot->second.tempest } : NativeImpact{};
        }
        const auto hit = g_nativeImpactedHandles.find(handle);
        return hit != g_nativeImpactedHandles.end() ? hit->second : NativeImpact{ 0, 1.0, NativeTempestLocked(handle) };
    }

    bool ProjectileRuntime::Install(
        Core::CommandQueue* queue,
        Core::StatEngine* statEngine,
        Core::SkillSystem* skillSystem,
        const Core::DataPack* dataPack,
        const Core::Config* config)
    {
        g_queue = queue;
        g_statEngine = statEngine;
        g_skillSystem = skillSystem;
        g_dataPack = dataPack;
        g_config = config;

        if (!g_hookInstalled) {
            REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_MissileProjectile[0] };
            MissileAddImpactHook::original = vtable.write_vfunc(MissileAddImpactHook::kIndex, MissileAddImpactHook::Thunk);
            g_hookInstalled = true;
            SKSE::log::info("ProjectileRuntime: installed MissileProjectile::AddImpact (0xBD) hook.");
        }
        return true;
    }

    void ProjectileRuntime::ComputePlayerAim(
        RE::PlayerCharacter* player,
        RE::NiPoint3& outOrigin,
        RE::NiPoint3& outDir) noexcept
    {
        if (!player) {
            outOrigin = {};
            outDir = { 0.0f, 1.0f, 0.0f };
            return;
        }
        const bool useTestActorAngles = g_testHitTargetAtomic.load(std::memory_order_acquire) != 0;
        const auto playerPos = player->GetPosition();
        // 일반 플레이는 실제 가슴 높이(서기 88u, 은신 68u)에서 발사해 적 머리 위를 스치는 미스를 줄인다(AutoTest는 기존 110u 유지).
        const float chestHeight = useTestActorAngles ? 110.0f : (player->IsSneaking() ? 68.0f : 88.0f);
        const RE::NiPoint3 chestPos{ playerPos.x, playerPos.y, playerPos.z + chestHeight };

        // 일반 플레이(1인칭 또는 자유 공전이 꺼진 3인칭): 카메라 중심선(크로스헤어) 광선으로 실제 조준점을 구해
        // 3인칭 시점 오차·몸통 각도 불일치를 해소한다. 자유 카메라(tfc)·자동 관전·3인칭 자유 공전·AutoTest는 액터 각도로 폴백한다.
        if (!useTestActorAngles) {
            auto* camera = RE::PlayerCamera::GetSingleton();
            const bool canUseCrosshairCamera = camera && camera->cameraRoot &&
                (camera->IsInFirstPerson() ||
                 (camera->IsInThirdPerson() &&
                  (!camera->currentState ||
                   !static_cast<const RE::ThirdPersonState*>(camera->currentState.get())->freeRotationEnabled)));
            if (canUseCrosshairCamera) {
                const auto& world = camera->cameraRoot->world;
                const auto camPos = world.translate;
                const auto rawCamDir = world.rotate.GetVectorY();
                if (std::isfinite(camPos.x) && std::isfinite(camPos.y) && std::isfinite(camPos.z) &&
                    std::isfinite(rawCamDir.x) && std::isfinite(rawCamDir.y) && std::isfinite(rawCamDir.z) &&
                    VecLen(rawCamDir) > 0.5f) {
                    const auto camDir = NormalizeVec(rawCamDir);
                    const auto camToChest = chestPos - camPos;
                    const float chestAlong = camToChest.x * camDir.x + camToChest.y * camDir.y + camToChest.z * camDir.z;
                    const float startDist = std::max(0.0f, chestAlong + 16.0f);
                    const auto rayFrom = camPos + camDir * startDist;
                    const auto rayTo = camPos + camDir * (startDist + 4096.0f);
                    const auto hit = CastWorldAimRay(player, rayFrom, rayTo, true);
                    const auto aimPoint = hit.hit ? hit.position : rayTo;
                    const float aimDistFromChest = VecLen(aimPoint - chestPos);
                    const float originOffset = (aimDistFromChest < 68.0f) ? 24.0f : 48.0f;
                    outOrigin = chestPos + camDir * originOffset;
                    const auto toAim = aimPoint - outOrigin;
                    if (VecLen(toAim) > 10.0f) {
                        const auto aimedDir = NormalizeVec(toAim);
                        const float dot = aimedDir.x * camDir.x + aimedDir.y * camDir.y + aimedDir.z * camDir.z;
                        outDir = (dot > 0.25f) ? aimedDir : camDir;
                    } else {
                        outDir = camDir;
                    }
                    return;
                }
            }
        }

        const float pitch = player->GetAngleX();
        const float yaw = player->GetAngleZ();
        const float cosP = std::cos(pitch);
        outDir = NormalizeVec(RE::NiPoint3{
            std::sin(yaw) * cosP,
            std::cos(yaw) * cosP,
            -std::sin(pitch)
        });
        outOrigin = chestPos + outDir * 48.0f;
    }

    bool ProjectileRuntime::HasSpellDelivery(std::uint32_t generation, std::string_view gemId) noexcept
    {
        if (generation != 0) {
            // 세대 1: 생성 표의 실행 방식(S1·S2·S3)으로 고르고, 투사체(S1)는 콘텐츠 ID → 투사체 폼 표에 있어야 한다.
            if (generation != 1) {
                return false;
            }
            switch (Core::Gen1DeliveryForContent(gemId)) {
            case Core::Gen1DeliveryKind::Projectile: return FormIds::Gen1SpellProjectileFor(gemId) != 0;
            case Core::Gen1DeliveryKind::InstantChain:
            case Core::Gen1DeliveryKind::Nova: return true;
            default: return false;
            }
        }
        return ProjectileLocalIdForGem(generation, gemId) != 0 ||
            gemId == "IceNova" || gemId == "ShockNova" || gemId == "Arc";
    }

    namespace
    {
        // S1: 세대 1 투사체 발사(부채꼴 규칙은 세대 0과 같음). 수명·사거리·주기 적중·관통 예산은 Gen1ShotState에 싣는다.
        // burst가 있으면 시전자가 아니라 폭발 자리에서 나가는 투사체다.
        bool LaunchGen1Projectiles(const Core::TriggeredSpellCast& cast, const RE::NiPoint3& aimOrigin,
            const RE::NiPoint3& forward, const Gen1Burst* burst)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* entry = FormIds::FindGen1SpellProjectile(cast.gemId);
            RE::FormID projLocalId = entry ? entry->projectile : 0;
            const auto plan = Core::MakeGen1ProjectilePlan(cast.gen1);
            const auto* primary = Gen1SourceAt(cast, plan.primary);
            if (!player || projLocalId == 0 || !primary) {
                SKSE::log::warn("ProjectileRuntime: generation-one projectile '{}' has no projectile form or primary source.", cast.gemId);
                return false;
            }
            if (!FormIds::Lookup<RE::BGSProjectile>(projLocalId)) {
                SKSE::log::warn("ProjectileRuntime: projectile form 0x{:06X} for '{}' is missing.", projLocalId, cast.gemId);
                return false;
            }
            const auto variant = burst ? entry->burstProjectile :
                cast.gen1.infusion && cast.gen1.infusion->ConsumedByExplosion() && InfusionRuntime::Holds(cast.gen1.infusion->kind) ? entry->infusedProjectile : 0;
            if (variant != 0 && FormIds::Lookup<RE::BGSProjectile>(variant)) projLocalId = variant;

            Gen1ShotState state;
            state.active = true;
            state.plan = plan;
            state.pierce = Core::MakeGen1PierceBudget(*primary, cast.gen1.supportPierceChancePct, cast.projectilePierceChancePct);
            state.lifetimeRemainingSec = plan.lifetimeSec;
            state.rangeRemainingSkyrim = plan.maxRangeSkyrim;
            state.world = CurrentGen1WorldStamp();
            if (entry->oneHitPerVolley) state.volleyHits = std::make_shared<std::vector<RE::FormID>>();

            std::uniform_real_distribution<double> u01(0.0, 1.0);
            const auto roll = [&] { return u01(ProjRng()); };
            const auto count = primary->numberOfProjectilesCannotBeModified
                ? std::clamp<std::uint8_t>(primary->projectileCount, 1, Core::kMaxCastProjectiles)
                : Core::RollCastProjectileCount(cast.projectileCount, cast.additionalProjectileChancePct,
                    cast.additionalSpellProjectilesChancePct, roll);
            const auto chains = Core::RollCastChainCount(cast.chainCount, cast.additionalChainChancePct, roll);
            const bool isSparkErratic = (projLocalId == FormIds::kProjSpark &&
                g_testHitTargetAtomic.load(std::memory_order_acquire) == 0);
            const bool isFrostDartsConverge = (projLocalId == FormIds::kProjFrostDarts &&
                g_testHitTargetAtomic.load(std::memory_order_acquire) == 0);
            // 원형 발사는 위아래로 기울이지 않고 수평으로 돌린다.
            RE::NiPoint3 aimDir = forward;
            if (primary->projectilesNova) {
                aimDir.z = 0.0f;
                aimDir = VecLen(aimDir) > 0.05f ? NormalizeVec(aimDir) : RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
            }
            RE::NiPoint3 sparkLaunchOrigin = aimOrigin;
            if (isSparkErratic) {
                sparkLaunchOrigin.z = SampleTerrainHoverZ(player, aimOrigin, player->GetPosition().z + 26.0f, 26.0f);
            }
            // PoE2 서리 화살침: 시전자 좌우에서 3발이 떠 조준 표적(적 중심 또는 조준점)으로 수렴한다.
            RE::NiPoint3 convergeTarget{};
            RE::NiPoint3 rightHoriz{ 1.0f, 0.0f, 0.0f };
            if (isFrostDartsConverge) {
                const auto ndir = NormalizeVec(aimDir);
                const auto hit = CastWorldAimRay(player, aimOrigin, aimOrigin + ndir * 1600.0f, true);
                if (hit.hit && hit.hitActor && !hit.hitActor->IsDead()) {
                    convergeTarget = ActorAimCenter(hit.hitActor.get());
                } else if (hit.hit) {
                    convergeTarget = hit.position;
                } else {
                    convergeTarget = aimOrigin + ndir * 700.0f;
                }
                const RE::NiPoint3 rawRight{ ndir.y, -ndir.x, 0.0f };
                rightHoriz = VecLen(rawRight) > 0.05f ? NormalizeVec(rawRight) : RE::NiPoint3{ 1.0f, 0.0f, 0.0f };
            }
            unsigned launched = 0;
            for (std::uint8_t i = 0; i < count; ++i) {
                const int ring = (static_cast<int>(i) + 1) / 2;
                const float side = (i % 2 == 1) ? -1.0f : 1.0f;
                float yawOff = primary->projectilesNova ? static_cast<float>(Core::Gen1NovaYaw(i, count))
                    : side * static_cast<float>(ring) * entry->spreadStepRad;
                auto shotState = state;
                RE::NiPoint3 dir = RotateYaw(aimDir, yawOff);
                RE::NiPoint3 launchOrigin = aimOrigin;
                if (isSparkErratic) {
                    yawOff += static_cast<float>((roll() - 0.5) * 0.24);
                    dir = RotateYaw(aimDir, yawOff);
                    dir.z = 0.0f;
                    dir = NormalizeVec(dir);
                    launchOrigin = sparkLaunchOrigin;
                    shotState.sparkErratic = true;
                    shotState.sparkTurnTimerSec = 0.08 + roll() * 0.14;
                } else if (isFrostDartsConverge) {
                    const float sideOff = (i == 0) ? 0.0f : side * static_cast<float>(ring) * 18.0f;
                    const float zOff = (i == 0) ? 10.0f : ((ring % 2 == 1) ? 4.0f : -4.0f);
                    launchOrigin = RE::NiPoint3{
                        aimOrigin.x + rightHoriz.x * sideOff,
                        aimOrigin.y + rightHoriz.y * sideOff,
                        aimOrigin.z + zOff
                    };
                    const auto toTarget = convergeTarget - launchOrigin;
                    if (VecLen(toTarget) > 32.0f) {
                        const float tinyJitter = static_cast<float>((roll() - 0.5) * 0.024);
                        dir = RotateYaw(NormalizeVec(toTarget), tinyJitter);
                    } else {
                        dir = aimDir;
                    }
                }
                auto* shooter = burst && burst->emitter ? burst->emitter : player;
                if (shooter != player) {
                    // 폭발이 쏜 것 가운데 앞으로 나가는 하나는 부딪힌 적을 다시 맞힌다. 나머지는 그 몸 밖에서 떠난다.
                    constexpr float kRunUp = 40.0f;
                    if (i == 0) shooter = player;
                    const float ahead = i == 0 ? -kRunUp : Gen1PassClearance(burst->emitter);
                    launchOrigin += dir * ahead;
                    shotState.rangeRemainingSkyrim -= ahead;  // 사거리는 터진 자리부터 센다
                }
                launched += LaunchSingleMissile(projLocalId, launchOrigin, dir, shooter, cast, 0,
                    chains, cast.forkEnabled, false, 0, 0, i == 0 && !burst, {}, &shotState) ? 1u : 0u;
            }
            if (launched < count) {
                SKSE::log::warn("ProjectileRuntime: '{}' launched {} of {} projectiles.", cast.gemId, launched, count);
            }
            return launched > 0;
        }

        // 소모한 상태 이상 하나로 터진다. 반경 안에서 같은 상태 이상에 걸린 적은 그 상태 이상을 내고 잠시 뒤 따라 터진다.
        // depth는 처음 폭발이 1이다. host는 이번에 터지는 적이다(이미 소모함).
        void ExecuteAilmentBlast(RE::PlayerCharacter* player, const Core::TriggeredSpellCast& cast, Core::AilmentKind consumed,
            RE::NiPointer<RE::Actor> host, const RE::NiPoint3& point, std::uint8_t depth)
        {
            const auto* src = Core::FindBlastSource(cast.gen1, consumed);
            if (!src || !cast.gen1.ailmentBlast) return;
            const auto& rules = *cast.gen1.ailmentBlast;
            const auto radius = static_cast<float>(src->radiusSkyrim);
            // 이 폭발로 죽는 적에게서도 번지므로 피해를 주기 전에 고른다.
            std::vector<RE::NiPointer<RE::Actor>> carriers;
            if (Core::BlastSpreads(rules, depth)) {
                for (auto& enemy : SkillExecution::CollectHostileTargets(player, point, radius)) {
                    if (enemy && enemy != host && AilmentRuntime::HasElementalAilment(enemy->GetFormID(), consumed)) {
                        carriers.push_back(std::move(enemy));
                    }
                }
            }
            PlayBlastModel(consumed, point, radius);
            const auto outcome = ExecuteGen1Area(cast, *src, point, radius, 0, 1.0, std::move(host));
            if (outcome.elementalCrit) {
                CombatHooks::NotifyPlayerElementalCrit();
            }
            std::uniform_real_distribution<double> u01(0.0, 1.0);
            for (const auto& enemy : carriers) {
                if (!enemy->IsDead() && !AilmentRuntime::ConsumeAilment(enemy.get(), consumed)) continue;
                std::scoped_lock lk(g_shotMutex);
                if (g_pendingBlasts.size() >= kMaxPendingGen1Areas) break;
                g_pendingBlasts.push_back({ cast, consumed, enemy->GetHandle(), enemy->GetPosition(),
                    Core::BlastSpreadDelay(rules, u01(ProjRng())), static_cast<std::uint8_t>(depth + 1), CurrentGen1WorldStamp() });
            }
        }

        // 돌발 한 번. 터뜨릴 대상이 없거나 그사이 사라졌으면 거짓이다. 처음 폭발만 주입 잔류물을 남긴다.
        bool ExecuteGen1Blast(RE::PlayerCharacter* player, const Core::TriggeredSpellCast& cast, const BlastTarget& target)
        {
            using Ailment = Core::AilmentKind;
            if (!cast.gen1.ailmentBlast) return false;
            const auto& rules = *cast.gen1.ailmentBlast;
            const auto generation = CombatHooks::CombatGeneration();
            const auto leaveRemnants = [&](Core::InfusionKind kind) {
                std::uniform_real_distribution<double> u01(0.0, 1.0);
                InfusionRuntime::LeaveRemnants(kind, Core::BlastRemnants(rules, u01(ProjRng())), target.at, generation,
                    false, cast.gen1.additionalRemnantChancePct, cast.gen1.remnantPickupRangeIncPct);
            };
            if (target.enemy) {
                if (!AilmentRuntime::ConsumeAilment(target.enemy.get(), target.ailment)) return false;
                SoundEffects::Play(SoundEffects::SoundCue::Snap, target.at);
                ExecuteAilmentBlast(player, cast, target.ailment, target.enemy, target.at, 1);
                leaveRemnants(target.ailment == Ailment::Freeze ? Core::InfusionKind::Cold
                    : target.ailment == Ailment::Shock ? Core::InfusionKind::Lightning : Core::InfusionKind::Fire);
                return true;
            }
            const auto projectile = target.frostbolt.get();
            const auto* src = Core::FindBlastSource(cast.gen1, Ailment::Freeze);
            if (!projectile || !src) return false;
            {
                std::scoped_lock lk(g_shotMutex);
                const auto handle = g_handleToShotId.find(target.frostbolt.native_handle());
                if (handle == g_handleToShotId.end()) return false;
                g_shots.erase(handle->second);
                g_handleToShotId.erase(handle);
            }
            projectile->Kill();
            const auto radius = static_cast<float>(rules.frostboltRadiusSkyrim);
            SoundEffects::Play(SoundEffects::SoundCue::Snap, target.at);
            PlayBlastModel(Ailment::Freeze, target.at, radius);
            const auto outcome = ExecuteGen1Area(cast, *src, target.at, radius, 0, 1.0);
            if (outcome.elementalCrit) {
                CombatHooks::NotifyPlayerElementalCrit();
            }
            leaveRemnants(Core::InfusionKind::Cold);
            return true;
        }

        // 시전할 때 소모하는 주입이 있으면 하나 쓰고 그 효과를 얹은 시전을 돌려준다. 없으면 보통 시전이다.
        Core::TriggeredSpellCast SpendInfusionForCast(Core::TriggeredSpellCast cast)
        {
            const auto& infusion = cast.gen1.infusion;
            if (!infusion || infusion->ConsumedByExplosion()) {
                return cast;
            }
            if (InfusionRuntime::Consume(infusion->kind, infusion->keepChancePct, CombatHooks::CombatGeneration())) {
                Core::ApplyInfusion(cast);
            } else {
                cast.gen1.infusion.reset();
            }
            return cast;
        }

        // 주문이 손을 떠나는 소리. 비행·폭발 소리는 투사체와 폭발 폼이 내고, 돌발은 터지는 자리에서 튕기는 소리를 따로 낸다.
        void PlayCastSound(const Core::TriggeredSpellCast& cast, Core::Gen1DeliveryKind delivery, const RE::NiPoint3& hand,
            const RE::NiPoint3& center)
        {
            using enum SoundEffects::SoundCue;
            const auto* source = Core::FindGen1Source(cast.gen1, Core::DamageSourceRole::Primary);
            if (!source || cast.gen1.ailmentBlast) return;
            if (cast.isHandCast && cast.gen1.repeatKind == Core::Gen1RepeatKind::None && CastShow::Sounds(cast.gemId)) return;
            switch (DominantDamageTypeOf(source->hitDamage)) {
            case Core::DamageType::Fire: SoundEffects::Play(IsFireball(cast.gemId) ? FireballCast : CastFire, hand); break;
            case Core::DamageType::Lightning: SoundEffects::Play(CastLightning, hand); break;
            case Core::DamageType::Cold:
                if (delivery == Core::Gen1DeliveryKind::Nova) SoundEffects::Play(NovaCold, center);
                else SoundEffects::Play(ProjectileLocalIdForGem(SaveLoad::WorldGemGeneration(), cast.gemId) == FormIds::kProjFrostDarts ?
                    CastDarts : CastCold, hand);
                break;
            default: break;
            }
        }

        // 가슴 앞에서 조준하던 길을 시전한 손에서 같은 조준점으로 가는 길로 바꾼다.
        // 코앞을 겨눴거나, 손이 벽에 묻혔거나, 손에서 가는 길만 막혔으면 그대로 둔다. 맞을 것이 맞지 않게 되면 안 된다.
        void AimFromHand(RE::PlayerCharacter* player, std::uint8_t hands, RE::NiPoint3& origin, RE::NiPoint3& dir)
        {
            constexpr float kReach = 4096.0f, kArmLength = 140.0f, kTooClose = 150.0f, kSlack = 40.0f;
            if (hands == 0 || g_testHitTargetAtomic.load(std::memory_order_acquire) != 0) return;
            const auto palm = CastShow::PalmOf(*player, hands);
            if (!palm) return;
            const auto hand = *palm;
            const auto feet = player->GetPosition();
            const RE::NiPoint3 chest{ feet.x, feet.y, origin.z };
            if (!(VecLen(hand - chest) < kArmLength)) return;
            const auto aimed = CastWorldAimRay(player, origin, origin + dir * kReach, true);
            const auto target = aimed.hit ? aimed.position : origin + dir * kReach;
            if (VecLen(target - hand) < kTooClose || CastWorldAimRay(player, chest, hand, true, true).hit) return;
            const auto clear = CastWorldAimRay(player, hand, target, true);
            if (clear.hit && VecLen(clear.position - target) > kSlack) return;
            // 1인칭의 손은 눈앞에 있다. 거기서 바로 떠나면 불덩이가 화면을 덮으므로 팔 길이만큼 앞에서 시작한다.
            constexpr float kPastPalm = 12.0f, kPastEyes = 70.0f;
            dir = NormalizeVec(target - hand);
            origin = hand + dir * (CastShow::InFirstPerson() ? kPastEyes : kPastPalm);
        }

        // 세대 1 시전 하나를 실행 방식대로 전달하고, 첫 시전이면 메아리·봉인 반복을 예약한다.
        // fixedCenter: 메아리 반복이 쓰는 시전 때의 중심(없으면 손 시전 노바는 조준점, 그 밖의 손 시전은 플레이어 위치, 발동은 조준 원점).
        bool LaunchGen1Delivery(Core::TriggeredSpellCast cast, const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir,
            const RE::NiPoint3* fixedCenter)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->IsDead()) {
                return false;
            }
            {
                std::scoped_lock lk(g_shotMutex);
                if (g_testHitTarget != 0) {
                    cast.effectiveCritChancePct = 0.0;
                    for (auto& src : cast.gen1.sources) {
                        src.effectiveCritChancePct = 0.0;
                    }
                    // 게임 안 시험은 주입이 없는 값을 기대한다. 시험 중에 우연히 주운 주입을 쓰지 않는다.
                    cast.gen1.infusion.reset();
                }
            }
            const auto deliveryKind = Core::Gen1DeliveryForContent(cast.gemId);
            if (deliveryKind == Core::Gen1DeliveryKind::Projectile && !ProjectileRuntime::HasProjectileRoom()) {
                return false;  // 주입을 쓰기 전에 막는다
            }
            // 메아리와 봉인 반복은 저마다 주입을 따로 소모하므로, 예약에는 소모하기 전의 cast를 쓴다.
            const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            const auto& nodes = stats ? stats->passiveAilments.weaponNodes : Core::WeaponPassives{};
            if (!cast.isHandCast && stats && cast.gen1.repeatKind == Core::Gen1RepeatKind::None) {
                const auto it = stats->triggeredSpellStats.find(cast.spellInstanceId);
                if (it != stats->triggeredSpellStats.end() && it->second.gemId == cast.gemId)
                    FieldSpellRuntime::Empower(cast, it->second);
            }
            const auto rollNode = [] { return std::uniform_real_distribution<double>(0.0, 100.0)(ProjRng()); };
            if (deliveryKind == Core::Gen1DeliveryKind::Projectile && !cast.forkEnabled &&
                nodes.forkChancePct > 0 && cast.gen1.repeatKind == Core::Gen1RepeatKind::None)
                cast.forkEnabled = rollNode() < nodes.forkChancePct;
            const auto live = (cast.gemId == "gem.Firestorm" || cast.gemId == "gem.FrostWall") ?
                cast : SpendInfusionForCast(cast);
            RE::NiPoint3 center{};
            RE::NiPointer<RE::Actor> aimedNovaActor;
            std::optional<BlastTarget> blast;
            if (cast.gen1.ailmentBlast) {
                blast = FindBlastTarget(player, aimOrigin, aimDir, fixedCenter ? fixedCenter : cast.isHandCast ? nullptr : &aimOrigin);
                if (!blast) {
                    return false;
                }
                center = blast->at;
            } else if (fixedCenter) {
                center = *fixedCenter;
            } else if (!cast.isHandCast) {
                center = aimOrigin;
            } else if (Core::IsElementalField(live.gemId)) {
                // 지면 주문은 조준한 적·지형 아래에 설치한다. 비행 중인 서리 구체를 따라가지 않는다.
                center = OnGround(ResolveAimPoint(player, aimOrigin, aimDir).center);
            } else if (deliveryKind == Core::Gen1DeliveryKind::Nova) {
                // 손 시전 노바(얼음 폭발): PoE처럼 플레이어 발밑이 아니라 조준점(적·지형)에서 폭발한다.
                auto resolved = ResolveAimedNovaCenter(player, aimOrigin, aimDir);
                center = resolved.center;
                aimedNovaActor = std::move(resolved.aimedActor);
            } else {
                center = player->GetPosition();
            }
            TraceGen1("cast {} repeat={} hand={} player=({:.0f},{:.0f},{:.0f}) aimOrigin=({:.0f},{:.0f},{:.0f}) aimDir=({:.3f},{:.3f},{:.3f})",
                cast.gemId, static_cast<unsigned>(cast.gen1.repeatKind), cast.isHandCast, player->GetPosition().x,
                player->GetPosition().y, player->GetPosition().z, aimOrigin.x, aimOrigin.y, aimOrigin.z, aimDir.x, aimDir.y, aimDir.z);
            bool executed = false;
            auto muzzle = aimOrigin;
            auto path = aimDir;
            if (const auto* entry = FormIds::FindGen1SpellProjectile(live.gemId); entry && entry->fromHand)
                AimFromHand(player, live.castHands, muzzle, path);
            switch (deliveryKind) {
            case Core::Gen1DeliveryKind::Nova:
                if (Core::IsElementalField(live.gemId)) {
                    // Capture the cast and ground position. The target can move or die before detonation.
                    executed = ElementalFieldRuntime::Cast(live, center,
                        [](const Core::TriggeredSpellCast& snapshot, const RE::NiPoint3& at, const FieldScene& scene,
                            Core::StormTargetWindow* rain) {
                            return ExecuteGen1Nova(snapshot, at, RE::NiPoint3{}, {}, &scene, rain);
                        }, aimOrigin, aimDir);
                } else {
                    executed = blast ? ExecuteGen1Blast(player, live, *blast)
                                     : ExecuteGen1Nova(live, center, aimDir, std::move(aimedNovaActor));
                }
                break;
            case Core::Gen1DeliveryKind::InstantChain:
                ExecuteArcInstantChain(player, live, aimOrigin, aimDir);
                executed = true;
                break;
            case Core::Gen1DeliveryKind::Projectile:
                executed = LaunchGen1Projectiles(live, muzzle, path);
                break;
            default:
                break;
            }
            if (!executed) {
                return false;
            }
            if (live.gen1.repeatKind == Core::Gen1RepeatKind::None)
                ElementalFieldRuntime::OnSpellCast(live, aimOrigin, center);
            if (!Core::IsElementalField(live.gemId)) PlayCastSound(live, deliveryKind, aimOrigin, center);
            if (live.isHandCast && IsFireball(live.gemId)) DrawFireballCast(muzzle, path);
            {
                std::scoped_lock lk(g_shotMutex);
                if (g_testHitTarget != 0) {
                    ++g_testHitResult.gen1Casts;
                    g_testHitResult.gen1EchoRepeats += cast.gen1.repeatKind == Core::Gen1RepeatKind::Echo ? 1u : 0u;
                    g_testHitResult.gen1SealRepeats += cast.gen1.repeatKind == Core::Gen1RepeatKind::Seal ? 1u : 0u;
                }
            }
            // 반복은 다시 메아리치거나 봉인을 깨지 않는다.
            if (cast.gen1.repeatKind != Core::Gen1RepeatKind::None) {
                return true;
            }

            const auto* gem = cast.isHandCast && g_dataPack ? g_dataPack->FindGem(cast.gemId, 1) : nullptr;
            const auto extra = nodes.RollRepeats(gem && gem->skillTypes.contains("Cascadable"),
                gem && gem->repeatable, rollNode);
            std::scoped_lock lk(g_shotMutex);
            std::uint32_t sealRepeats = 0;
            if (cast.isHandCast && cast.gen1.isSealedSkill) {
                if (const auto it = g_seals.find(cast.spellInstanceId); it != g_seals.end()) {
                    sealRepeats = Core::Gen1SealRepeatCount(it->second.BreakAll(), cast.gen1.repeatsPerBrokenSeal);
                }
            }
            const auto steps = Core::PlanGen1Repeats(static_cast<std::uint8_t>(cast.gen1.echoCascades + extra.echo),
                sealRepeats + extra.repeat);
            for (const auto& step : steps) {
                if (g_pendingRepeats.size() >= kMaxPendingRepeats) {
                    break;
                }
                PendingRepeatCast pending{ cast, step.delaySec };
                pending.cast.gen1.repeatKind = step.kind;
                pending.checkWorld = true;
                pending.world = CurrentGen1WorldStamp();
                if (step.kind == Core::Gen1RepeatKind::Echo) {
                    Core::ApplyGen1EchoRadius(pending.cast.gen1);
                    pending.hasFixedAim = true;
                    pending.origin = aimOrigin;
                    pending.dir = aimDir;
                    pending.center = center;
                } else if (!(extra.repeat && &step == &steps.back())) {
                    // A passive extra repeat spends no seal and carries no Unleash damage penalty.
                    Core::ApplyGen1RepeatDamage(pending.cast.gen1);
                }
                g_pendingRepeats.push_back(std::move(pending));
            }
            return true;
        }

        // 세대 1 전달 조건(세대·준비·실행 수단·피해원)을 확인하고 전달한다.
        bool LaunchGen1Checked(std::uint32_t generation, const Core::TriggeredSpellCast& cast,
            const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir, const RE::NiPoint3* fixedCenter)
        {
            if (!Core::GemForms::AllowsExecution(generation, cast.gemId) ||
                !ProjectileRuntime::HasSpellDelivery(generation, cast.gemId)) {
                return false;
            }
            if (!cast.gen1.active) {
                SKSE::log::warn("ProjectileRuntime: generation-one spell '{}' has no damage sources; skipping.", cast.gemId);
                return false;
            }
            return LaunchGen1Delivery(cast, aimOrigin, aimDir, fixedCenter);
        }
    }

    RE::NiPointer<RE::Actor> ProjectileRuntime::FindDirectAim(const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded() || !(VecLen(aimDir) > 1e-4f)) return {};
        const auto ndir = NormalizeVec(aimDir);
        const auto direct = CastWorldAimRay(player, aimOrigin - ndir * 24.0f, aimOrigin + ndir * 1400.0f, true);
        if (!direct.hitActor || !SkillExecution::CanDamageTarget(player, direct.hitActor.get(), true)) return {};
        return direct.hitActor;
    }

    bool ProjectileRuntime::IsOfferingTarget(RE::PlayerCharacter* player, RE::Actor* actor, bool choiceRules)
    {
        if (!player || !actor || actor == player || TotemRuntime::IsTotem(actor) || actor->IsDead() ||
            !actor->Is3DLoaded() || actor->IsDisabled() || actor->IsDeleted()) return false;
        if (!choiceRules)
            return actor->IsSummonedByPlayer() || (actor->IsCommandedActor() && actor->GetCommandingActor().get() == player);
        const auto* state = actor->AsActorState();
        return Core::IsOwnedMinion(actor->IsSummoned(), state && state->IsReanimated(),
            actor->GetCommandingActor().get() == player);
    }

    RE::NiPointer<RE::Actor> ProjectileRuntime::FindAimed(AimedAt kind, const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
    {
        constexpr float kReach = 1400.0f;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto* lists = RE::ProcessLists::GetSingleton();
        if (!player || !lists) return {};
        const bool enemy = kind == AimedAt::Enemy;
        const auto stats = !enemy && g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        if (!enemy && !stats) return {};
        const auto eligible = [&](RE::Actor* actor) {
            if (enemy) return SkillExecution::CanDamageTarget(player, actor, false);
            return IsOfferingTarget(player, actor, stats->passiveAilments.choiceRules);
        };
        const auto ndir = NormalizeVec(aimDir);
        const auto direct = CastWorldAimRay(player, aimOrigin - ndir * 24.0f, aimOrigin + ndir * kReach, enemy);
        if (direct.hitActor && eligible(direct.hitActor.get())) return direct.hitActor;
        const auto center = direct.hit ? direct.position : aimOrigin + ndir * kReach;

        RE::NiPointer<RE::Actor> best;
        float bestScore = std::numeric_limits<float>::max();
        for (const auto& handle : lists->highActorHandles) {
            const auto actor = handle.get();
            if (!actor || !eligible(actor.get())) continue;
            const auto body = ActorAimCenter(actor.get());
            const float away = VecLen(body - aimOrigin);
            if (away > kReach) continue;
            const auto score = AimSnapScore(body, aimOrigin, ndir, center);
            if (!score || *score >= bestScore) continue;
            const auto sight = CastWorldAimRay(player, aimOrigin, body, true, !enemy);  // 소환수는 적의 몸 너머로도 고른다
            if (sight.hit && !sight.hitActor && VecLen(body - sight.position) > 60.0f) continue;  // 벽 뒤
            bestScore = *score;
            best = actor;
        }
        return best;
    }

    bool ProjectileRuntime::HasBlastTarget(const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        return player && player->Is3DLoaded() && FindBlastTarget(player, aimOrigin, aimDir, nullptr).has_value();
    }

    bool ProjectileRuntime::HasProjectileRoom() noexcept
    {
        std::scoped_lock lk(g_shotMutex);
        return g_shots.size() < kMaxTrackedShots;
    }

    bool ProjectileRuntime::HitFieldTarget(const Core::TriggeredSpellCast& cast, RE::Actor* target)
    {
        const auto* primary = Core::FindGen1Source(cast.gen1, Core::DamageSourceRole::Primary);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !target || !primary || !cast.gen1.active || target == player || target->IsDead() ||
            target->IsDisabled() || target->IsGhost() || !target->IsHostileToActor(player) ||
            SkillExecution::IsAllyOfPlayer(player, target)) return false;
        const auto rolled = RollGen1Hit(cast, *primary, 1.0);
        const auto result = DealGen1RolledHit(target, rolled, false, cast.gemId);
        RecordGen1PrimaryTargetHit(rolled, result);
        if (result.dealt && rolled.hit.isCrit && Core::HasElementalHitDamage(rolled.hit.poeDamage))
            CombatHooks::NotifyPlayerElementalCrit();
        return result.dealt;
    }

    bool ProjectileRuntime::LaunchSpellDelivery(
        const Core::TriggeredSpellCast& cast,
        const RE::NiPoint3& aimOrigin,
        const RE::NiPoint3& aimDir)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead() || !g_dataPack || !g_config) {
            return false;
        }

        const auto generation = SaveLoad::WorldGemGeneration();
        if (generation != 0) {
            return LaunchGen1Checked(generation, cast, aimOrigin, aimDir, nullptr);
        }

        // SpellEcho 손 시전 반복 예약(1회 반복 시 0.18초 뒤 재실행)
        if (cast.isHandCast && cast.spellRepeatCount > 0) {
            Core::TriggeredSpellCast repeatCast = cast;
            repeatCast.spellRepeatCount = static_cast<std::uint8_t>(cast.spellRepeatCount - 1);
            std::scoped_lock lk(g_shotMutex);
            if (g_pendingRepeats.size() < 16) {
                g_pendingRepeats.push_back(PendingRepeatCast{ std::move(repeatCast), 0.18 });
            }
        }

        // 1) 범위 노바 주문(IceNova / ShockNova)
        if (cast.gemId == "IceNova" || cast.gemId == "ShockNova") {
            Core::TargetAilmentHitDamage targetHit;
            const auto hit = RollProjectileSpellHit(cast, 1.0, targetHit);
            const RE::FormID vfxId = (cast.gemId == "ShockNova") ? FormIds::kVfxShockNova : FormIds::kVfxIceNova;
            const float radius = static_cast<float>(kBaseNovaRadius * std::clamp(cast.areaMult, 0.5, 2.5));
            const auto domType = DominantDamageTypeOf(cast.poeBaseHitDamage);
            const auto center = cast.isHandCast ? player->GetPosition() : aimOrigin;
            const auto hits = ExecuteSpellNova(center, radius, hit, vfxId, domType, targetHit);
            if (const auto linger = Core::LingerOf(cast.gemId)) DrawLinger(*linger, center, radius);
            if (cast.gemId == "IceNova") CameraShake::Play(Core::ShakeKind::IceNova, center);
            if (hits > 0 && hit.isCrit && Core::HasElementalHitDamage(hit.poeDamage)) {
                CombatHooks::NotifyPlayerElementalCrit();
            }
            return true;
        }

        // 2) 연쇄 번개(Arc): 즉발 표적 타격 + 연쇄
        if (cast.gemId == "Arc") {
            ExecuteArcInstantChain(player, cast, aimOrigin, aimDir);
            return true;
        }

        // 3) 투사체 주문(Fireball / FreezingPulse / Spark): 부채꼴 다중 발사
        const RE::FormID projLocalId = ProjectileLocalIdForGem(generation, cast.gemId);
        if (projLocalId == 0) {
            SKSE::log::warn("ProjectileRuntime: unsupported projectile gemId '{}' — skipping launch.", cast.gemId);
            return false;
        }
        std::uniform_real_distribution<double> u01(0.0, 1.0);
        const auto roll = [&] { return u01(ProjRng()); };
        const auto count = Core::RollCastProjectileCount(cast.projectileCount, cast.additionalProjectileChancePct,
            cast.additionalSpellProjectilesChancePct, roll);
        const auto chains = Core::RollCastChainCount(cast.chainCount, cast.additionalChainChancePct, roll);
        const float spreadStepRad = (projLocalId == FormIds::kProjSpark) ? 0.24f : 0.12f;
        // 결정 111(C-21, 재검수 R-8): 첫 발(i == 0)은 언제나 조준선 그대로 날아가는 조준탄이고, 나머지는 그 양옆으로
        // 0, -s, +s, -2s, +2s ... 순서로 벌린다. 홀수 발수는 예전과 같은 대칭 부채꼴이 되고, 짝수 발수도
        // 조준탄이 정확히 하나 있게 된다(예전 판정 |yaw| < 0.08은 Spark 짝수 발수에서 조준탄 0개, 간격 0.12 짝수에서 2개였음).
        for (std::uint8_t i = 0; i < count; ++i) {
            const int ring = (static_cast<int>(i) + 1) / 2;
            const float side = (i % 2 == 1) ? -1.0f : 1.0f;
            const float yawOff = side * static_cast<float>(ring) * spreadStepRad;
            const auto dir = RotateYaw(aimDir, yawOff);
            const bool isAimedPrimary = (i == 0);
            LaunchSingleMissile(
                projLocalId, aimOrigin, dir, player, cast,
                cast.pierceCount, chains, cast.forkEnabled, cast.alwaysPierce,
                0, 0, isAimedPrimary, {});
        }
        return true;
    }

    void ProjectileRuntime::LaunchNativeSpellVolley(
        RE::SpellItem* spell,
        const Core::NativeSpellAugmentStats& aug,
        const RE::NiPoint3& aimOrigin,
        const RE::NiPoint3& aimDir,
        std::uint8_t count,
        bool skipCenterShot,
        bool sealRepeat,
        float basePower,
        bool metaFired,
        Core::NativeTempest tempest)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead() || !spell || count == 0) {
            return;
        }
        const int startIdx = skipCenterShot ? 1 : 0;
        const int endIdx = startIdx + static_cast<int>(count);
        auto mults = NativeShotMults::From(aug, SanePower(basePower));
        if (!metaFired) mults.tempest = tempest;
        for (int i = startIdx; i < endIdx; ++i) {
            const int ring = (i + 1) / 2;
            const float side = (i % 2 == 1) ? -1.0f : 1.0f;
            const float yawOff = (i == 0) ? 0.0f : side * static_cast<float>(ring) * kSpreadStepRad;
            const auto dir = RotateYaw(aimDir, yawOff);
            (void)LaunchSingleNativeSpellMissile(
                spell, aimOrigin, dir, player,
                aug.pierceCount, aug.pierceChancePct, aug.forkEnabled, aug.chainCount,
                0, {}, NativeShotFlags{ false, 0, sealRepeat, metaFired }, mults);
        }
    }

    namespace
    {
        // 세대 1 범위 피해를 주 갱신 예약 큐로 넘긴다(DrainFrame 예산 안에서 실행).
        // world: 범위 좌표가 속한 세계(예약 때의 플레이어 세계). 실행 때 다르면 버린다.
        void EnqueueGen1Area(Core::TriggeredSpellCast cast, std::size_t sourceIndex, RE::NiPoint3 at, std::uint32_t repeats,
            double damageMult, RE::FormID vfxId, bool countPulse, Gen1WorldStamp world)
        {
            if (!g_queue || repeats == 0) {
                return;
            }
            g_queue->EnqueueForGeneration(g_queue->CurrentGeneration(),
                [cast = std::move(cast), sourceIndex, at, repeats, damageMult, vfxId, countPulse, world]() {
                    if (MapDeviceRuntime::IsUninstallCleanupActive() || sourceIndex >= cast.gen1.sources.size()) {
                        return;
                    }
                    if (!IsSameGen1World(world)) {
                        TraceGen1("area {} dropped: world changed", cast.gemId);
                        return;
                    }
                    const auto& src = cast.gen1.sources[sourceIndex];
                    bool elementalCrit = false;
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    const bool drawPulseBolts = countPulse && player &&
                        g_testHitTargetAtomic.load(std::memory_order_acquire) == 0;
                    for (std::uint32_t i = 0; i < repeats; ++i) {
                        const auto outcome = ExecuteGen1Area(cast, src, at, static_cast<float>(src.radiusSkyrim), vfxId, damageMult);
                        elementalCrit |= outcome.elementalCrit;
                        if (countPulse && cast.gemId == "gem.BallLightning") {
                            for (const auto& target : outcome.landed) {
                                if (target) BladePillarRuntime::OnLightningBeam(at, ActorAimCenter(target.get()));
                            }
                        }
                        // PoE2 구형 번개 주기 방전: 구체에서 적중한 주변 적들에게 3D 번개 줄기 + 소형 감전 임팩트를 그린다.
                        if (drawPulseBolts && i == 0 && !outcome.landed.empty()) {
                            std::size_t drawn = 0;
                            for (const auto& victim : outcome.landed) {
                                if (!victim || drawn >= 6) break;
                                const auto targetCenter = ActorAimCenter(victim.get());
                                SpawnArcBoltBetween(player, at, targetCenter);
                                // 0.15초마다 방전한다. 줄기 소리에 폭발 소리까지 번갈아 나면 총을 쏘는 것처럼 들려서 폭발은 드물게 울린다.
                                DrawArcHit(targetCenter, 0.6f * victim->GetScale(), 0.6f);
                                ++drawn;
                            }
                        }
                    }
                    if (countPulse) {
                        CountGen1ForTest(&ProjectileRuntime::TestHitResult::gen1Pulses, repeats);
                    }
                    if (elementalCrit) {
                        CombatHooks::NotifyPlayerElementalCrit();
                    }
                });
        }

        struct Gen1Probe
        {
            std::uint64_t shotId = 0;
            RE::ProjectileHandle handle{};
            RE::NiPointer<RE::Projectile> projectile;
            RE::NiPoint3 position{};
            double livingSec = -1.0;       // 엔진 livingTime(읽지 못하면 음수)
            double distanceMoved = -1.0;   // 엔진 distanceMoved
        };

        struct Gen1Ending
        {
            Core::TriggeredSpellCast cast{};
            Gen1ShotState state{};
            RE::NiPoint3 at{};
            RE::NiPointer<RE::Projectile> projectile;
            bool engineRemoved = false;  // 사거리·수명 끝이 아니라 엔진이 투사체를 없앰(셀 이동·엔진 사거리 등)
        };

        // 주입을 소모한 투사체에 덧씌우는 모델. 없으면 nullptr.
        const char* InfusedShellModel(const TrackedShot& shot) noexcept
        {
            if (!shot.cast.gen1.infused) return nullptr;
            if (shot.cast.gemId == "gem.Spark") return ModelEffects::kInfusedSpark;
            return shot.gen1.plan.pathGround >= 0 ? ModelEffects::kInfusedBall : nullptr;
        }

        // 세대 1 투사체의 수명·사거리·주기 적중을 진행한다. 엔진 호출(핸들 조회·Kill)은 g_shotMutex 밖에서 한다.
        void TickGen1Shots(double deltaSec, std::vector<Gen1Probe>& probes)
        {
            if (probes.empty()) {
                return;
            }
            for (auto& probe : probes) {
                auto projectile = probe.handle.get();
                if (projectile && !projectile->IsDeleted() &&
                    !projectile->GetProjectileRuntimeData().flags.any(RE::Projectile::Flags::kDestroyed)) {
                    const auto& runtime = projectile->GetProjectileRuntimeData();
                    probe.position = projectile->GetPosition();
                    if (std::isfinite(runtime.livingTime) && runtime.livingTime >= 0.0f) {
                        probe.livingSec = runtime.livingTime;
                    }
                    if (std::isfinite(runtime.distanceMoved) && runtime.distanceMoved >= 0.0f) {
                        probe.distanceMoved = runtime.distanceMoved;
                    }
                    probe.projectile = std::move(projectile);
                }
            }

            struct Pulse
            {
                Core::TriggeredSpellCast cast;
                std::size_t sourceIndex = 0;
                RE::NiPoint3 at{};
                std::uint32_t count = 0;
                double damageMult = 1.0;
                Gen1WorldStamp world{};
            };
            struct SparkSteer
            {
                RE::NiPointer<RE::Projectile> projectile;
                RE::NiPoint3 newDir{};
                RE::NiPoint3 pos{};
            };
            struct InfusedShell
            {
                std::uint64_t shotId = 0;
                const char* model = nullptr;
                RE::NiPoint3 at{};
            };
            struct PathGround
            {
                RE::NiPoint3 at{};
                float radius = 0.0f;
                double seconds = 0.0;
                Core::DamagePacket asThough;
                bool handCast = false;
                Gen1WorldStamp world;
            };
            std::vector<Pulse> pulses;
            std::vector<PathGround> pathGrounds;
            std::vector<std::pair<RE::NiPointer<RE::Projectile>, float>> speedSteps;
            std::vector<SparkSteer> sparkSteers;
            std::vector<InfusedShell> shells;
            std::vector<std::pair<RE::NiPointer<RE::Projectile>, float>> tails;
            std::vector<Gen1Ending> endings;
            std::vector<RE::NiPointer<RE::Projectile>> expiredShards;
            struct WallPath
            {
                std::uint64_t shot;
                RE::NiPoint3 from, to;
                double damage;
                Gen1WorldStamp world;
            };
            const bool walls = FieldSpellRuntime::HasWalls();
            std::vector<WallPath> paths;
            std::vector<std::string> traces;
            std::uniform_real_distribution<double> u01(0.0, 1.0);
            {
                std::scoped_lock lk(g_shotMutex);
                for (auto& probe : probes) {
                    const auto it = g_shots.find(probe.shotId);
                    if (it == g_shots.end() || it->second.impacted) {
                        continue;
                    }
                    auto& shot = it->second;
                    auto& st = shot.gen1;
                    if (shot.bowShardShotId) {
                        if (probe.projectile && shot.sampleBowShardDirection &&
                            BowGemRuntime::RecordShardDirection(shot.bowShardGroup, probe.position - st.segmentOrigin)) {
                            shot.sampleBowShardDirection = false;
                        }
                        st.rangeRemainingSkyrim -= probe.position.GetDistance(st.lastPos);
                        st.lastPos = probe.position;
                        const double distance = std::max(probe.distanceMoved, shot.bowShardLimits.range - st.rangeRemainingSkyrim);
                        const double age = probe.livingSec >= 0.0 ? probe.livingSec : shot.elapsedUnpausedSec;
                        if (!probe.projectile || shot.elapsedUnpausedSec > kShotTrackingTtlSec || shot.bowShardLimits.Exceeded(distance, age)) {
                            if (probe.projectile) expiredShards.push_back(std::move(probe.projectile));
                            g_handleToShotId.erase(shot.handle.native_handle());
                            g_shots.erase(it);
                        }
                        continue;
                    }
                    st.totalElapsedSec += deltaSec;
                    // 수명·주기 타이머는 투사체가 스스로 센 게임 시간(livingTime)으로 진행한다. 게임 시간이 실제 시간보다
                    // 느리게 흐를 때(프레임 시간 상한) 실제 시간으로 세면 투사체가 덜 날아간 채 수명이 끝난다.
                    // 엔진 값을 못 읽거나 앞뒤가 맞지 않으면 실제 시간 간격을 쓴다.
                    // 유효한 livingTime을 읽을 때마다 기준을 갱신하고, 간격이 비정상(음수·0.5초 초과)인 틱만 실제 시간을 쓴다.
                    // 재발사된 새 투사체는 LaunchSingleMissile이 기준을 0으로 되돌린다.
                    double stepSec = deltaSec;
                    if (probe.livingSec >= 0.0) {
                        const double livingStep = probe.livingSec - st.lastLivingSec;
                        if (livingStep >= 0.0 && livingStep <= 0.5) {
                            stepSec = livingStep;
                        }
                        st.lastLivingSec = probe.livingSec;
                    }
                    const char* endReason = probe.projectile ? nullptr : "projectile gone";
                    RE::NiPoint3 at = probe.projectile ? probe.position : st.lastPos;
                    if (!endReason) {
                        if (g_testHitTarget != 0 && shot.isAimedPrimary && shot.generation == 0 && shot.allyPassHops == 0 &&
                            st.corpsePasses == 0) {
                            // 투사체 속도 관찰(C14): 첫 세대 조준탄이 이번 갱신에 지나간 거리와 시간(실제 시간), 엔진 값
                            g_testHitResult.gen1PrimaryTravelSkyrim += VecLen(probe.position - st.lastPos);
                            g_testHitResult.gen1PrimaryTravelSec += deltaSec;
                            if (probe.livingSec >= 0.0 && probe.distanceMoved >= 0.0) {
                                g_testHitResult.gen1PrimaryEngineDistance = probe.distanceMoved;
                                g_testHitResult.gen1PrimaryEngineLivingSec = probe.livingSec;
                            }
                        }
                        const auto travelled = VecLen(probe.position - st.lastPos);
                        if (walls && !st.plan.pulsesInArea && travelled > 0) {
                            if (const auto* primary = Gen1SourceAt(shot.cast, st.plan.primary))
                                paths.push_back({ shot.shotId, st.lastPos, probe.position, primary->hitDamage.TotalAverage() *
                                    Core::Gen1HitDamageMultiplier(shot.cast.gen1, st.forked), st.world });
                        }
                        st.travel.Advance(travelled, probe.distanceMoved);
                        shot.cast.gen1.projectileTravelSkyrim = st.travel.Total();
                        if (st.plan.maxRangeSkyrim > 0.0) {
                            st.rangeRemainingSkyrim -= travelled;
                            if (st.rangeRemainingSkyrim <= 0.0) endReason = "range";
                        }
                        st.lastPos = probe.position;
                        if (st.plan.lifetimeSec > 0.0) {
                            st.lifetimeRemainingSec -= stepSec;
                            if (!endReason && st.lifetimeRemainingSec <= 0.0) endReason = "lifetime";
                        }
                        if (!endReason && st.totalElapsedSec > kShotTrackingTtlSec) endReason = "tracking limit";
                    }
                    const bool ended = endReason != nullptr;
                    if (ended) {
                        traces.push_back(std::format("end {} shot={} reason={} at=({:.0f},{:.0f},{:.0f}) segmentDist={:.0f} living={:.2f}",
                            shot.cast.gemId, shot.shotId, endReason, at.x, at.y, at.z, VecLen(at - st.segmentOrigin), probe.livingSec));
                    }
                    if (!ended && st.sparkErratic && probe.projectile) {
                        st.sparkTurnTimerSec -= stepSec;
                        RE::NiPoint3 nextDir = st.launchDir;
                        if (st.sparkTurnTimerSec <= 0.0) {
                            st.sparkTurnTimerSec = kSparkTurnIntervalMinSec + u01(ProjRng()) * kSparkTurnIntervalSpanSec;
                            const float sign = (u01(ProjRng()) < 0.5) ? -1.0f : 1.0f;
                            const float turnRad = sign * (kSparkTurnAngleMinRad + static_cast<float>(u01(ProjRng())) * kSparkTurnAngleSpanRad);
                            RE::NiPoint3 horiz{ st.launchDir.x, st.launchDir.y, 0.0f };
                            nextDir = NormalizeVec(RotateYaw(NormalizeVec(horiz), turnRad));
                            st.launchDir = nextDir;
                        }
                        sparkSteers.push_back({ probe.projectile, nextDir, probe.position });
                    }
                    if (!ended && st.plan.pulsesInArea && st.plan.primary >= 0) {
                        const auto& primary = shot.cast.gen1.sources[static_cast<std::size_t>(st.plan.primary)];
                        const auto step = Core::AdvanceGen1Pulse(st.pulseAccumMs, stepSec * 1000.0, primary.hitFrequencyMs);
                        st.pulseAccumMs = step.remainderMs;
                        if (step.pulses > 0) {
                            pulses.push_back({ shot.cast, static_cast<std::size_t>(st.plan.primary), at, step.pulses,
                                Core::Gen1HitDamageMultiplier(shot.cast.gen1, st.forked), st.world });
                        }
                    }
                    if (!ended && probe.projectile && IsFireball(shot.cast.gemId) && st.plan.impactExplosion >= 0) {
                        tails.emplace_back(probe.projectile, VecLen(probe.position - st.segmentOrigin));
                    }
                    if (const auto* model = InfusedShellModel(shot); model && !ended) {
                        shells.push_back({ shot.shotId, model, at });
                    }
                    if (!ended && shot.cast.gen1.infused) {
                        const auto& infused = *shot.cast.gen1.infused;
                        if (infused.speedChangePctPerSecond != 0.0) {
                            const double factor = Core::Gen1SpeedStepFactor(infused.speedChangePctPerSecond, stepSec);
                            st.speedFactor *= factor;
                            speedSteps.emplace_back(probe.projectile, static_cast<float>(factor));
                        }
                        if (st.plan.pathGround >= 0 && infused.pathGroundIntervalSec > 0.0) {
                            const auto step = Core::AdvanceGen1Pulse(st.groundAccumMs, stepSec * 1000.0,
                                static_cast<std::uint32_t>(std::lround(infused.pathGroundIntervalSec * 1000.0)), 1);
                            st.groundAccumMs = step.remainderMs;
                            if (step.pulses > 0) {
                                const auto& ground = shot.cast.gen1.sources[static_cast<std::size_t>(st.plan.pathGround)];
                                pathGrounds.push_back({ at, static_cast<float>(ground.radiusSkyrim),
                                    static_cast<double>(ground.durationMs) / 1000.0, ground.hitDamage, shot.cast.isHandCast, st.world });
                            }
                        }
                    }
                    if (ended) {
                        const bool engineRemoved = !probe.projectile;
                        endings.push_back({ std::move(shot.cast), st, at, std::move(probe.projectile), engineRemoved });
                        g_handleToShotId.erase(shot.handle.native_handle());
                        g_shots.erase(it);
                    }
                }
            }

            for (const auto& line : traces) {
                TraceGen1("{}", line);
            }
            for (const auto& projectile : expiredShards) projectile->Kill();
            for (const auto& path : paths)
                if (IsSameGen1World(path.world)) FieldSpellRuntime::ProjectilePath(path.shot, path.from, path.to, path.damage);
            auto* playerForGround = sparkSteers.empty() ? nullptr : RE::PlayerCharacter::GetSingleton();
            for (auto& steer : sparkSteers) {
                if (!steer.projectile) {
                    continue;
                }
                RE::NiPoint3 dir = steer.newDir;
                if (playerForGround) {
                    const float targetZ = SampleTerrainHoverZ(playerForGround, steer.pos, steer.pos.z, 26.0f);
                    const float dz = targetZ - steer.pos.z;
                    // 바닥 위 26u 높이를 부드럽게 따라가도록 경사 피치를 보정(언덕·계단 추종, 과도한 수직 튐 제한)
                    dir.z = std::clamp(dz / 110.0f, -0.45f, 0.45f);
                    dir = NormalizeVec(dir);
                }
                auto& rt = steer.projectile->GetProjectileRuntimeData();
                const float spd = std::max(VecLen(rt.linearVelocity), 800.0f);
                rt.linearVelocity = dir * spd;
                rt.velocity = rt.linearVelocity;
                steer.projectile->data.angle.x = -std::asin(std::clamp(dir.z, -1.0f, 1.0f));
                steer.projectile->data.angle.z = std::atan2(dir.x, dir.y);
            }
            // 화염구의 불길과 꼬리는 날아간 만큼만 편다. 처음부터 다 펴면 시전자의 등 뒤로 뻗는다.
            for (const auto& [projectile, flown] : tails) {
                auto* model = projectile->Get3D();
                if (!model) continue;
                for (const auto& [name, length] : { std::pair{ "FireballBodyNode", Core::kFireballBody }, { "FireballTrailNode", Core::kFireballTrail } })
                    if (auto* part = model->GetObjectByName(name)) part->local.scale = std::clamp(flown / length, 0.1f, 1.0f);
            }
            // 터지거나 멎은 것의 모형을 바로 치운다. 그대로 두면 마지막 자리의 허공에 0.4초 떠 있다.
            static std::vector<std::uint64_t> flying;  // 주 갱신에서만 쓴다
            for (const auto id : flying)
                if (std::ranges::find(shells, id, [](const auto& shell) { return shell.shotId; }) == shells.end())
                    ModelEffects::Drop(ModelEffects::Owner::Projectile, id);
            flying.clear();
            for (const auto& shell : shells) {
                ModelEffects::Hold(ModelEffects::Owner::Projectile, shell.shotId, shell.model, shell.at, 1.0f);
                flying.push_back(shell.shotId);
            }
            for (const auto& [projectile, factor] : speedSteps) {
                auto& rt = projectile->GetProjectileRuntimeData();
                rt.linearVelocity *= factor;
                rt.velocity = rt.linearVelocity;
            }
            for (const auto& ground : pathGrounds) {
                if (!IsSameGen1World(ground.world)) continue;  // 문을 지난 뒤에도 남은 투사체의 좌표는 이전 장소의 것이다
                // 메타가 발동한 시전의 지대는 메타 에너지를 다시 만들지 않는다(적중과 같은 깊이 1 제한).
                AilmentRuntime::CreateIgnitedGround(OnGround(ground.at), ground.radius, ground.seconds, ground.asThough,
                    ground.handCast, CombatHooks::CombatGeneration());
            }
            for (auto& pulse : pulses) {
                // 주기 적중은 투사체 연출로 보이므로 범위 연출을 따로 띄우지 않는다.
                EnqueueGen1Area(std::move(pulse.cast), pulse.sourceIndex, pulse.at, pulse.count, pulse.damageMult, 0, true, pulse.world);
            }
            for (auto& ending : endings) {
                if (ending.projectile) {
                    ending.projectile->Kill();
                }
                // 엔진이 투사체를 없앤 경우(셀 이동 등)와 끝 처리가 예약된 사이에는 플레이어 세계가 바뀌었을 수 있다.
                // 발사 때의 세계와 다르면 옛 좌표로 끝 폭발을 하지 않는다(만료 기록만 남김).
                if (ending.engineRemoved && !IsSameGen1World(ending.state.world)) {
                    TraceGen1("end {} dropped: projectile gone after world change", ending.cast.gemId);
                    CountGen1ForTest(&ProjectileRuntime::TestHitResult::gen1Expired);
                    continue;
                }
                if (g_queue) {
                    g_queue->EnqueueForGeneration(g_queue->CurrentGeneration(),
                        [cast = std::move(ending.cast), state = ending.state, at = ending.at]() {
                            if (MapDeviceRuntime::IsUninstallCleanupActive()) {
                                return;
                            }
                            if (!IsSameGen1World(state.world)) {
                                TraceGen1("end {} dropped: world changed", cast.gemId);
                                CountGen1ForTest(&ProjectileRuntime::TestHitResult::gen1Expired);
                                return;
                            }
                            FinishGen1Shot(cast, state, at);
                        });
                }
            }
        }

        // 봉인(Unleash): 장착된 세대 1 봉인 스킬마다 시간에 따라 봉인을 쌓는다(일시정지 중 정지).
        void TickGen1Seals(double deltaSec)
        {
            const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            std::scoped_lock lk(g_shotMutex);
            if (!snap || snap->gemGeneration == 0) {
                g_seals.clear();
                return;
            }
            std::vector<std::uint64_t> live;
            for (const auto& stats : snap->slotStats) {
                if (stats.isSealedSkill && stats.gemInstanceId != 0) {
                    g_seals[stats.gemInstanceId].Advance(deltaSec,
                        snap->passiveAilments.weaponNodes.SealInterval(stats.sealGainIntervalSec), stats.maxSeals);
                    live.push_back(stats.gemInstanceId);
                }
            }
            std::erase_if(g_seals, [&](const auto& entry) { return std::ranges::find(live, entry.first) == live.end(); });
        }
    }

    void ProjectileRuntime::Tick(double deltaSec, bool gamePaused)
    {
        if (gamePaused || !std::isfinite(deltaSec) || deltaSec <= 0.0) {
            return;
        }

        g_lingering.Advance(deltaSec);

        // 1) SpellEcho 지연 반복 시전 처리 + 비일시정지 시간 기준 투사체 TTL(C-26)
        std::vector<PendingRepeatCast> readyRepeats;
        std::vector<PendingGen1Area> readyAreas;
        std::vector<PendingAilmentBlast> readyBlasts;
        std::vector<RE::ActorHandle> lodgedHosts;
        std::vector<Gen1Probe> gen1Probes;
        std::vector<NativeShooterRestore> nativeShooterRestores;
        {
            std::scoped_lock lk(g_shotMutex);
            for (auto it = g_pendingRepeats.begin(); it != g_pendingRepeats.end();) {
                it->remainingSec -= deltaSec;
                if (it->remainingSec <= 0.0) {
                    readyRepeats.push_back(std::move(*it));
                    it = g_pendingRepeats.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = g_pendingGen1Areas.begin(); it != g_pendingGen1Areas.end();) {
                it->remainingSec -= deltaSec;
                if (it->remainingSec <= 0.0) {
                    readyAreas.push_back(std::move(*it));
                    it = g_pendingGen1Areas.erase(it);
                } else {
                    if (it->lodgedIn) lodgedHosts.push_back(it->lodgedIn);
                    ++it;
                }
            }
            for (auto it = g_pendingBlasts.begin(); it != g_pendingBlasts.end();) {
                it->remainingSec -= deltaSec;
                if (it->remainingSec <= 0.0) {
                    readyBlasts.push_back(std::move(*it));
                    it = g_pendingBlasts.erase(it);
                } else {
                    ++it;
                }
            }
            // 2) 비일시정지 8초 초과 미적중/만료 투사체 메모리 정리(C-26). 세대 1은 3)에서 끝 처리(소멸·폭발)를 한다.
            for (auto it = g_shots.begin(); it != g_shots.end();) {
                it->second.elapsedUnpausedSec += deltaSec;
                if ((it->second.gen1.active || it->second.bowShardShotId) && !it->second.impacted) {
                    gen1Probes.push_back({ it->first, it->second.handle });
                    ++it;
                } else if (it->second.elapsedUnpausedSec > kShotTrackingTtlSec) {
                    // 세대 0 투사체, 또는 충돌 처리가 버려진(정리 중 등) 세대 1 항목
                    g_handleToShotId.erase(it->second.handle.native_handle());
                    it = g_shots.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = g_nativeShots.begin(); it != g_nativeShots.end();) {
                it->second.elapsedUnpausedSec += deltaSec;
                if (it->second.elapsedUnpausedSec > kShotTrackingTtlSec) {
                    g_nativeHandleToShotId.erase(it->second.handle.native_handle());
                    it = g_nativeShots.erase(it);
                } else {
                    if (it->second.restoreShooter && !it->second.impacted) {
                        nativeShooterRestores.push_back({ it->first, it->second.handle, it->second.launchOrigin });
                    }
                    ++it;
                }
            }
        }
        RestoreNativeRelaunchShooters(nativeShooterRestores);
        // 한 적에게 여러 발이 박혀도 연출은 하나다.
        for (const auto& handle : lodgedHosts) {
            if (const auto host = handle.get(); host && host->Is3DLoaded()) {
                ModelEffects::Hold(ModelEffects::Owner::Lodged, host->GetFormID(), ModelEffects::kLodgedDart, ActorAimCenter(host.get()), 1.0f);
            }
        }

        // 3) 세대 1: 투사체 수명·사거리·주기 적중, 얼음 덩이 착지, 봉인 누적
        TickGen1Shots(deltaSec, gen1Probes);
        for (auto& area : readyAreas) {
            // 착지한 연출 투사체는 세계가 바뀌었어도 지운다(남아 있으면 바닥에 몇 분 머문다).
            if (auto chunk = area.chunk.get(); chunk && !chunk->IsDeleted() &&
                !chunk->GetProjectileRuntimeData().flags.any(RE::Projectile::Flags::kDestroyed)) {
                chunk->Kill();
            }
            // 얼음 덩이 착지: 예약 뒤 다른 세계로 옮겼으면 버린다(EnqueueGen1Area가 실행 때 한 번 더 본다).
            if (area.sourceIndex < area.cast.gen1.sources.size() && IsSameGen1World(area.world)) {
                const auto vfxId = VfxForDamageType(DominantDamageTypeOf(area.cast.gen1.sources[area.sourceIndex].hitDamage));
                if (const auto host = area.lodgedIn.get(); host && host->Is3DLoaded()) {
                    area.point = host->GetPosition();
                }
                if (area.chunksAfter > 0) {
                    SpawnGen1MortarChunks(area.cast, Core::MakeGen1ProjectilePlan(area.cast.gen1).chilledHitChunks, area.point,
                        RE::NiPoint3{ 1.0f, 0.0f, 0.0f }, area.chunksAfter);
                }
                EnqueueGen1Area(std::move(area.cast), area.sourceIndex, area.point, 1, 1.0, vfxId, false, area.world);
            }
        }
        if (auto* player = RE::PlayerCharacter::GetSingleton(); player && !readyBlasts.empty() && g_queue) {
            for (auto& ready : readyBlasts) {
                g_queue->EnqueueForGeneration(g_queue->CurrentGeneration(), [ready = std::move(ready)]() {
                    auto* source = RE::PlayerCharacter::GetSingleton();
                    if (!source || source->IsDead() || MapDeviceRuntime::IsUninstallCleanupActive() || !IsSameGen1World(ready.world)) {
                        return;
                    }
                    auto host = ready.host.get();
                    const auto point = host && host->Is3DLoaded() ? host->GetPosition() : ready.point;
                    ExecuteAilmentBlast(source, ready.cast, ready.consumed, std::move(host), point, ready.depth);
                });
            }
        }
        TickArcs(deltaSec);
        TickGen1Seals(deltaSec);

        if (!readyRepeats.empty()) {
            // 검수 M9: SpellEcho 지연 반복 실행 전 플레이어 행동 가능 상태 및 해당 주문 젬 장착 유지 검증
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* controls = RE::ControlMap::GetSingleton();
            const auto* actorState = player ? player->AsActorState() : nullptr;
            const bool canRepeatCast = player && player->Is3DLoaded() && !player->IsDead() &&
                !player->IsInKillMove() && !player->IsInRagdollState() &&
                (!actorState || (!actorState->IsStaggered() && !actorState->IsSwimming() && !actorState->IsBleedingOut())) &&
                (!controls || controls->IsFightingControlsEnabled());
            if (canRepeatCast) {
                const auto savedState = SaveLoad::GetStateCopy();
                RE::NiPoint3 origin{}, dir{};
                ComputePlayerAim(player, origin, dir);
                const auto generation = SaveLoad::WorldGemGeneration();
                for (const auto& rep : readyRepeats) {
                    bool stillEquipped = false;
                    for (const auto& sl : savedState.slots) {
                        if (sl.occupied && sl.gem.instanceId == rep.cast.spellInstanceId) {
                            stillEquipped = true;
                            break;
                        }
                    }
                    if (!stillEquipped) {
                        continue;
                    }
                    if (rep.cast.gen1.active && generation != 0) {
                        // 세대 1 반복: 예약 뒤 다른 세계로 옮겼으면 버린다(메아리의 고정 조준은 옛 좌표).
                        if (rep.checkWorld && !IsSameGen1World(rep.world)) {
                            TraceGen1("repeat {} dropped: world changed", rep.cast.gemId);
                            continue;
                        }
                        // 세대 1: 메아리는 시전 때의 조준·중심, 봉인 반복은 지금 조준
                        (void)LaunchGen1Checked(generation, rep.cast, rep.hasFixedAim ? rep.origin : origin,
                            rep.hasFixedAim ? rep.dir : dir, rep.hasFixedAim ? &rep.center : nullptr);
                    } else {
                        (void)LaunchSpellDelivery(rep.cast, origin, dir);
                    }
                }
            }
        }
    }

    void ProjectileRuntime::TriggerHeraldOfIceBurst(const RE::NiPoint3& origin, const Core::StatSnapshot& snap)
    {
        if (!snap.heraldOfIceActive || !g_dataPack || !g_config) {
            return;
        }
        const double avgPoe = 0.5 * (snap.heraldOfIceExplosionMin + snap.heraldOfIceExplosionMax);
        Core::DamagePacket damage;
        damage.byType[static_cast<std::size_t>(Core::DamageType::Cold)] = { avgPoe, avgPoe };
        if (snap.poe2Passives) {
            Core::ConvertGlobalHitDamage(damage, snap.passiveAilments, false);
            if (snap.passiveAilments.dealOnlyFire) Core::RestrictToFire(damage);
        }
        const double skDmg = Core::ConvertOffenseHit(damage.TotalAverage(), snap.exileLevel, *g_dataPack, *g_config);
        (void)SkillExecution::ExecuteAoESpell(origin, 260.0f, skDmg, FormIds::kVfxIceNova, DominantDamageTypeOf(damage));
    }

    void ProjectileRuntime::TriggerHeraldOfAshBurst(
        const RE::NiPoint3& origin,
        double overkillSkyrimDmg,
        const Core::StatSnapshot& snap)
    {
        if (!snap.heraldOfAshActive || !g_dataPack || !g_config) {
            return;
        }
        const double burnFactor = std::clamp(snap.heraldOfAshOverkillPct / 100.0, 0.15, 1.5);
        const double burstDmg = std::max(5.0, overkillSkyrimDmg * burnFactor);
        (void)SkillExecution::ExecuteAoESpell(origin, 260.0f, burstDmg, FormIds::kVfxFireBurst, Core::DamageType::Fire);
    }

    std::uint64_t ProjectileRuntime::TotalLaunchedCount() noexcept
    {
        return g_totalLaunched.load(std::memory_order_relaxed);
    }

    std::uint64_t ProjectileRuntime::TotalImpactCount() noexcept
    {
        return g_totalImpacts.load(std::memory_order_relaxed);
    }

    std::uint64_t ProjectileRuntime::TotalRelaunchCount() noexcept
    {
        return g_totalRelaunches.load(std::memory_order_relaxed);
    }

    ProjectileRuntime::RecentEngineShot ProjectileRuntime::FindRecentEngineSpellShot(
        const RE::SpellItem* spell, float fallback, float scale, float maxAgeSec, std::optional<NativeFork> forkAtCast)
    {
        auto* mgr = RE::Projectile::Manager::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!mgr || !player || !spell) {
            return { fallback * scale, false };
        }
        std::unordered_set<std::uint32_t> ours;
        {
            std::scoped_lock lk(g_shotMutex);
            for (const auto& [handleVal, shotId] : g_nativeHandleToShotId) {
                ours.insert(handleVal);
            }
        }
        // 목록은 잠금 안에서 손잡이만 복사하고, 손잡이 해석은 잠금 밖에서 한다(손잡이 관리자 잠금과 겹치지 않게).
        std::vector<RE::ProjectileHandle> handles;
        {
            RE::BSSpinLockGuard guard(mgr->projectileLock);
            for (const auto* list : { &mgr->unlimited, &mgr->limited, &mgr->pending }) {
                for (const auto& h : *list) {
                    handles.push_back(h);
                }
            }
        }
        float best = fallback;
        float bestAge = std::numeric_limits<float>::max();
        RE::NiPointer<RE::Projectile> newest;
        // 동일 손의 같은 주문이 한 갱신 안에 여러 발을 만들면 어느 발이 유료 시전인지 추정하지 않는다.
        // 기존 갈래 판정은 유지한다. 광선의 power 보정도 유일한 후보일 때만 허용한다.
        if (forkAtCast && (forkAtCast->tempest.binding || scale != 1.0f)) {
            std::uint32_t candidate{};
            for (const auto& h : handles) {
                const auto key = h.native_handle();
                if (!key || key == candidate || ours.contains(key)) continue;
                const auto proj = h.get();
                if (!proj) continue;
                const auto& rt = proj->GetProjectileRuntimeData();
                if (rt.spell != spell || rt.shooter.get().get() != player ||
                    rt.castingSource != forkAtCast->source || rt.livingTime != 0.0f) continue;
                if (candidate) {
                    if (scale != 1.0f) return { fallback, false };
                    forkAtCast->tempest = {};
                    break;
                }
                candidate = key;
            }
        }
        for (const auto& h : handles) {
            if (ours.contains(h.native_handle())) {
                continue;
            }
            const auto proj = h.get();
            if (!proj) {
                continue;
            }
            const auto& rt = proj->GetProjectileRuntimeData();
            // 앞선 시전에서 아직 날아가는 발은 이번 시전의 발이 아니다.
            if (rt.spell != spell || rt.shooter.get().get() != player || !(rt.livingTime <= maxAgeSec)) {
                continue;
            }
            if (forkAtCast) {
                // Fire launches before SpellCast. Only the originating hand's
                // unadvanced missile is eligible, never a previous frame's shot.
                // Claim under the impact lock, then keep looking on a duplicate.
                const auto key = h.native_handle();
                std::scoped_lock lk(g_shotMutex);
                if (g_nativeImpactedHandles.contains(key) || g_nativeHandleToShotId.contains(key) ||
                    g_handleToShotId.contains(key) || !g_nativeForks.Claim(key, rt.livingTime,
                        rt.castingSource == forkAtCast->source, forkAtCast->enabled)) continue;
                if (forkAtCast->tempest.binding) {
                    if (g_nativeTempests.size() >= 512) g_nativeTempests.pop_front();
                    g_nativeTempests.emplace_back(key, forkAtCast->tempest);
                }
                best = SanePower(rt.power);
                newest = proj;
                break;
            }
            if (rt.livingTime < bestAge) {
                bestAge = rt.livingTime;
                best = SanePower(rt.power);
                newest = proj;
            }
        }
        if (newest && scale != 1.0f) {
            newest->GetProjectileRuntimeData().power = best * scale;
        }
        return { best * scale, newest != nullptr };
    }

    bool ProjectileRuntime::LaunchNativeSpellForTest(
        RE::SpellItem* spell, const RE::NiPoint3& origin, const RE::NiPoint3& dir, float power)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !spell || !std::isfinite(power) || power <= 0.0f) {
            return false;
        }
        return LaunchSingleNativeSpellMissile(spell, origin, dir, player, 0, 0.0, false, 0, 0, {}, {}, {}, nullptr, power);
    }

    void ProjectileRuntime::SetHitTargetForTest(RE::FormID actorId)
    {
        std::scoped_lock lock(g_shotMutex);
        g_testHitTarget = actorId;
        g_testHitTargetAtomic.store(actorId, std::memory_order_release);
        g_testHitResult = {};
        g_gen1TraceBudget = actorId != 0 ? kGen1TraceLinesPerTest : 0;
        if (actorId != 0) {
            SKSE::log::info("Gen1Trace: test target {:08X} set (trace up to {} lines).", actorId, kGen1TraceLinesPerTest);
        }
    }

    std::vector<std::string> ProjectileRuntime::WatchGen1ForTest(bool on)
    {
        std::scoped_lock lock(g_shotMutex);
        g_gen1Watch = on;
        return std::exchange(g_gen1Watched, {});
    }

    ProjectileRuntime::TestHitResult ProjectileRuntime::GetHitForTest()
    {
        std::scoped_lock lock(g_shotMutex);
        return g_testHitResult;
    }

    void ProjectileRuntime::ForgetBowShards()
    {
        std::scoped_lock lock(g_shotMutex);
        std::erase_if(g_shots, [](const auto& entry) {
            const auto& shot = entry.second;
            if (!shot.bowShardShotId) return false;
            g_handleToShotId.erase(shot.handle.native_handle());
            return true;
        });
    }

    void ProjectileRuntime::ResetOnRevert()
    {
        std::scoped_lock lk(g_shotMutex);
        g_handleToShotId.clear();
        g_shots.clear();
        g_nativeHandleToShotId.clear();
        g_nativeShots.clear();
        g_nativeForks.Clear();
        g_nativeTempests.clear();
        g_nativeImpactedHandles.clear();
        g_nativeImpactedOrder.clear();
        g_pendingRepeats.clear();
        g_pendingGen1Areas.clear();
        g_pendingBlasts.clear();
        g_arcRuns.clear();
        g_lingering.Clear();
        g_seals.clear();
        g_nextShotId = 1;
        g_testHitTarget = 0;
        g_testHitTargetAtomic.store(0, std::memory_order_release);
        g_testHitResult = {};
        g_gen1TraceBudget = 0;
        g_gen1Watch = false;
        g_gen1Watched.clear();
    }
}
