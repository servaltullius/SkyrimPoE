#pragma once

#include "core/CommandQueue.h"
#include "core/DataPack.h"
#include "core/FieldSpells.h"
#include "core/NativeBinding.h"
#include "core/SkillSystem.h"
#include "core/SoundCues.h"
#include "core/StatEngine.h"
#include "core/Linger.h"
#include "core/StormCharge.h"
#include "core/Types.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core { enum class TotemKind : std::uint8_t; struct BowArrowHit; struct BowShardGroup; }

namespace SkyrimPoE::Runtime
{
    // 5단계(결정 55, 111, 163, 프로토타입 6 검증):
    // - RE::VTABLE_MissileProjectile[0] vtable 0xBD (AddImpact) 체인 훅
    // - -a_velocity 부호 반전, 원자적 단회 적중 가드, CommandQueue 주 갱신 이연 실행
    // - 관통·분기·연쇄·아군 통과(결정 111) 전 경로 shooter=hitActor + clearance + lift 재발사
    // - Arc 즉발 연쇄, SpellEcho 0.18초 반복 시전, HeraldOfIce/HeraldOfAsh 처치 폭발
    // - P4b-2: 세대 1 주문은 생성 표의 실행 방식(S1 투사체·S2 연쇄·S3 노바)과 콘텐츠 ID → 투사체 폼 표로 실행하고,
    //   계산 엔진의 피해원(주 피해·충돌 폭발·지형 폭발·냉각/동결 적중)과 보조 효과를 적중에 반영한다(Core::Gen1SpellDelivery).
    class ProjectileRuntime
    {
    public:
        // Main thread only. A missing floor must not grant a ground effect.
        // from에서 direction(길이 1)으로 첫 벽이나 땅까지의 거리. 막히지 않으면 reach다. 액터와 바닥에 떨어진 물건은 지나간다.
        [[nodiscard]] static float WallDistance(RE::PlayerCharacter* player, const RE::NiPoint3& from, const RE::NiPoint3& direction, float reach);
        // 두 점 사이를 막는 것의 이름. 막는 것이 없으면 빈 문자열
        [[nodiscard]] static std::string WallBetween(RE::PlayerCharacter* player, const RE::NiPoint3& from, const RE::NiPoint3& to);
        [[nodiscard]] static float GroundZ(RE::PlayerCharacter* player, const RE::NiPoint3& position);
        static bool Install(
            Core::CommandQueue* queue,
            Core::StatEngine* statEngine,
            Core::SkillSystem* skillSystem,
            const Core::DataPack* dataPack,
            const Core::Config* config);

        static void InstallNativePierceTracking();
        struct NativeImpact
        {
            unsigned piercedEnemies = 0;
            double chainHitFactor = 1.0;
            Core::NativeTempest tempest{};
        };
        [[nodiscard]] static NativeImpact CurrentNativeImpact(const RE::MagicItem* spell) noexcept;

        [[nodiscard]] static bool HasSpellDelivery(std::uint32_t generation, std::string_view gemId) noexcept;
        // 주 갱신에서 실제 냉기 투사체를 쏜다. 맞은 액터를 발사자로 써서 자신과 곧바로 충돌하지 않게 한다.
        static bool LaunchBowIceShard(const Core::BowArrowHit& parent, const std::shared_ptr<Core::BowShardGroup>& group, RE::Actor* hitActor,
            const RE::NiPoint3& origin, const RE::NiPoint3& direction, double speedMult, double skyrimDamage);
        [[nodiscard]] static bool FindTotemGround(const RE::NiPoint3& origin, const RE::NiPoint3& direction,
            float range, RE::NiPoint3& result);
        // 설치할 수 없으면 플레이어에게 보일 까닭을, 되면 빈 문자열을 돌려준다. skipLoose가 false이면 바닥에 떨어진 물건도 막힌 것으로 본다.
        [[nodiscard]] static std::string_view TotemGroundProblem(RE::PlayerCharacter* player, const RE::NiPoint3& point,
            RE::FormID replacing, bool skipLoose = true);
        // 이동 스킬이 내려설 수 있는 자리인가. 사이에 선 적과 바닥에 떨어진 물건은 지나간다. 길 위의 벽은 부르는 쪽이 몸 높이마다 따로 본다.
        [[nodiscard]] static bool CanLand(RE::PlayerCharacter* player, const RE::NiPoint3& point);
        [[nodiscard]] static RE::NiPoint3 TotemAimPoint(RE::Actor* target);
        [[nodiscard]] static RE::NiPointer<RE::Actor> TraceTotemShot(const RE::NiPoint3& from,
            const RE::NiPoint3& unitDir, float range, RE::NiPoint3& end);
        [[nodiscard]] static bool HasTotemSight(const RE::NiPoint3& from, const RE::NiPoint3& to,
            RE::Actor* allowed, RE::NiPoint3& contact);
        static void DrawTotemShot(const RE::NiPoint3& from, const RE::NiPoint3& to, Core::TotemKind kind);

        static void DrawArcBolt(const RE::NiPoint3& from, const RE::NiPoint3& to);
        // 하늘에서 at 아래의 바닥으로 내리꽂히는 번개와 천둥. 착탄 연출은 radius(스카이림 단위)에 맞춘다. 주 갱신 스레드에서만 부른다.
        static void DrawSkyBolt(const RE::NiPoint3& at, float radius);
        // 박힌 화살이 번개를 부르는 동안 갱신마다 부른다. id는 화살마다 다르다. 주 갱신 스레드에서만 부른다.
        static void DrawStormCharge(std::uint64_t id, const RE::NiPoint3& at, const Core::StormCharge& charge);
        static void EndStormCharge(std::uint64_t id);
        // at에서 독이 터지고 그 아래 바닥으로 radius(스카이림 단위)까지 퍼진다. 주 갱신 스레드에서만 부른다.
        // 냉기가 at에 닿은 뒤 그 아래 바닥에 남는 것. 크러스트는 언 땅의 얼음판이 깨져 들리고, 덩어리는 얼어 있던 몸이 깨져 떨어진다.
        // direction은 날아온 방향이고 없어도 된다. 아래에 바닥이 없으면 그리지 않는다. 주 갱신 스레드에서만 부른다.
        enum class FrostFloor : std::uint8_t { Crust, Rubble };
        static void DrawFrostFloor(FrostFloor kind, const RE::NiPoint3& at, const RE::NiPoint3& direction, float radius);
        static void DrawPoisonBurst(const RE::NiPoint3& at, float radius);
        // 원소와 독 화살이 at에 맞는 순간. 날아온 길의 자취와, 몸에 맞았으면(onBody) 그 자리의 섬광이나 서리를 그린다. 주 갱신 스레드에서만 부른다.
        static void DrawBowHit(const Core::BowArrowHit& hit, const RE::NiPoint3& at, const RE::NiPoint3& direction, bool onBody);
        // at에서 반경 radius(스카이림 단위)로 터진 뒤에 남는 것을 그린다. 폭발 연출은 부르는 쪽이 따로 그린다.
        // 같은 자리의 앞선 여운이 아직 뚜렷하면 그리지 않는다. 주 갱신 스레드에서만 부른다.
        static void DrawLinger(Core::LingerKind kind, const RE::NiPoint3& at, float radius);
        // corpse의 발밑에서 나온 독 줄기가 target에게 번진다. 주 갱신 스레드에서만 부른다.
        static void DrawPlagueStream(const RE::NiPoint3& corpse, const RE::Actor& target);

        // 투사체를 하나라도 더 쏠 수 있는지. 추적 한도가 차면 거짓이다.
        [[nodiscard]] static bool HasProjectileRoom() noexcept;
        // Main thread: launch the projectile, nova or chain delivery for a ready spell. False when nothing was launched.
        [[nodiscard]] static bool HitFieldTarget(const Core::TriggeredSpellCast& cast, RE::Actor* target);
        static bool LaunchSpellDelivery(
            const Core::TriggeredSpellCast& cast,
            const RE::NiPoint3& aimOrigin,
            const RE::NiPoint3& aimDir);

        // 방향 C(결정 296): 바인딩된 스카이림 원본 주문의 BGSProjectile 그대로 다중 투사체/메아리/촉발 발사.
        // skipCenterShot=true이면 원본 0번 발은 엔진이 쐈으므로 좌우 추가 탄(±s, ±2s...)만 발사한다.
        // sealRepeat=true(촉발 반복)이면 반복 피해 배율을 투사체 power로 싣는다(결정 297).
        // metaFired=true(P4b-3 메타 발동)이면 시전 출처를 즉시(kInstant)로 적어, 피해 경로가 스킬 칸 배율 대신 메타 연결의 배율을 쓰고
        // 발동된 적중이 메타 에너지를 만들지 않게 한다(재발사도 이어받음).
        static void LaunchNativeSpellVolley(
            RE::SpellItem* spell,
            const Core::NativeSpellAugmentStats& aug,
            const RE::NiPoint3& aimOrigin,
            const RE::NiPoint3& aimDir,
            std::uint8_t count,
            bool skipCenterShot,
            bool sealRepeat,
            float basePower = 1.0f,
            bool metaFired = false,
            Core::NativeTempest tempest = {});

        // 주 갱신 스레드: 플레이어가 방금 쏜 이 주문의 엔진 투사체(DLL이 쏜 발 제외) 가운데 가장 어린 발의 power.
        // 없으면 fallback. 이중 시전 power(설계-현황 4장: 2.5)를 추가 발·반복 발에 이어 주는 데 쓴다.
        // maxAgeSec 안의 발만 본다. scale이 1이 아니면 그 발의 power에 곱하고, 곱한 값(못 찾으면 fallback × scale)을 돌려준다.
        // 시전 직후(엔진이 막 쏜 발이 아직 한 번도 갱신되지 않았을 때)는 kJustLaunchedShotSec를 준다. 이때는 발을 쏜 시전 훅의
        // 스레드에서 불러도 된다(목록은 잠금 안에서 복사하고, 고르는 발은 그 스레드가 방금 만든 것).
        static constexpr float kFreshEngineShotSec = 0.5f;
        static constexpr float kJustLaunchedShotSec = 0.001f;
        struct RecentEngineShot
        {
            float power = 1.0f;
            bool found = false;
        };
        struct NativeFork
        {
            RE::MagicSystem::CastingSource source;
            bool enabled;
            Core::NativeTempest tempest{};
        };
        [[nodiscard]] static RecentEngineShot FindRecentEngineSpellShot(
            const RE::SpellItem* spell, float fallback, float scale = 1.0f, float maxAgeSec = kFreshEngineShotSec,
            std::optional<NativeFork> forkAtCast = std::nullopt);

        // 주 갱신 스레드 전용: 플레이어 시선/손 기준 발사 원점·방향 산출 헬퍼
        static void ComputePlayerAim(
            RE::PlayerCharacter* player,
            RE::NiPoint3& outOrigin,
            RE::NiPoint3& outDir) noexcept;

        // 겨눈 곳에 돌발이 터뜨릴 대상(원소 상태 이상에 걸린 적, 플레이어의 서리 구체)이 있는지. 비용을 내기 전에 본다.
        [[nodiscard]] static bool HasBlastTarget(const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir);
        // 대상 하나를 고르는 스킬이 겨눈 액터. 적은 조준선 둘레에 있어야 하고 벽 뒤는 고르지 않는다.
        // 자신의 소환수는 겨눈 것이 없으면 가장 가까운 것을 고른다. 주 갱신 스레드에서만 부른다.
        enum class AimedAt { Enemy, OwnMinion };
        [[nodiscard]] static bool IsOfferingTarget(RE::PlayerCharacter* player, RE::Actor* actor, bool choiceRules);
        // Only a physical ray hit can initiate combat. Aim assistance is hostile-only.
        [[nodiscard]] static RE::NiPointer<RE::Actor> FindDirectAim(const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir);
        [[nodiscard]] static RE::NiPointer<RE::Actor> FindAimed(AimedAt kind, const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir);

        // 주 갱신 스레드 틱: SpellEcho 예약 반복 시전 + 8초 초과 만료 투사체 정리.
        // 세대 1(P4b-2): 투사체 수명·사거리 끝 처리, 주기 적중, 얼음 덩이 착지, 봉인 누적, 메아리·봉인 반복.
        // 범위 피해는 CommandQueue로 넘겨 주 갱신 예산(MainUpdateBudgetMs) 안에서 실행한다.
        static void Tick(double deltaSec, bool gamePaused);

        // DeathListener 호출: 얼음의 전령·재의 전령 처치 폭발
        static void TriggerHeraldOfIceBurst(const RE::NiPoint3& origin, const Core::StatSnapshot& snap);
        static void TriggerHeraldOfAshBurst(const RE::NiPoint3& origin, double overkillSkyrimDmg, const Core::StatSnapshot& snap);

        // 진단·AutoTest F5 카운터
        [[nodiscard]] static std::uint64_t TotalLaunchedCount() noexcept;
        [[nodiscard]] static std::uint64_t TotalImpactCount() noexcept;
        [[nodiscard]] static std::uint64_t TotalRelaunchCount() noexcept;

        // 세대 1 주문 적중 기록 한 줄: 젬 콘텐츠 ID × 피해원 역할
        struct Gen1RoleHits
        {
            std::string gemId;
            Core::DamageSourceRole role = Core::DamageSourceRole::Primary;
            unsigned hits = 0;            // 피해가 들어간 적중 수(모든 대상)
            unsigned crits = 0;
            double skyrimDamage = 0.0;    // 계산된 스카이림 피해 합(모든 대상, 저항·난이도 적용 전)
            unsigned targetHits = 0;      // 지정 표적에 들어간 적중 수
            double targetHpLost = 0.0;    // 지정 표적의 실제 생명력 감소 합
            // spells 시험: 지정 표적의 첫 적중 생명력 감소(상태 이상 전), 모든 대상 적중의 계산 피해 최소·최대
            double firstTargetHpLost = 0.0;
            double minSkyrimDamage = 0.0;
            double maxSkyrimDamage = 0.0;
            // 피해가 들어간 대상의 FormID(중복 없이, 최대 16개). 지정 표적 밖의 대상이 누구였는지 진단한다.
            std::vector<std::uint32_t> actorIds;
        };

        // Main-thread diagnostics for generation-one spell game tests (SetHitTargetForTest로 켜고 끔).
        // 시험 표적이 지정된 동안 세대 1 주문은 치명타가 나지 않는다(피해 범위 판정용, 기존 Spark 계측과 같은 규칙).
        struct TestHitResult
        {
            // 주 피해원 투사체(첫 세대·조준 발사) 기준. 기존 Spark 시험이 읽는 필드라 의미를 유지한다.
            unsigned launched = 0;
            unsigned hits = 0;
            double firstHpLost = 0.0;
            bool crit = false;
            // 진단: 피해 적용 전 충돌 결과(표적·다른 액터·지형)와 표적 피해 적용 실패 수, 마지막 표적 피해 계산값.
            unsigned targetImpacts = 0;
            unsigned otherActorImpacts = 0;
            unsigned nonActorImpacts = 0;
            unsigned targetDealFailures = 0;
            double lastTargetSkyrimDamage = 0.0;

            // P4b-2: 세대 1 주문 전체(투사체·노바·연쇄·폭발·주기 적중·얼음 덩이)
            std::vector<Gen1RoleHits> gen1Hits;
            unsigned gen1Casts = 0;        // 실행된 세대 1 시전(반복 포함)
            unsigned gen1EchoRepeats = 0;  // 실행된 메아리 반복
            unsigned gen1SealRepeats = 0;  // 실행된 봉인 반복
            unsigned gen1Pulses = 0;       // 구형 번개 주기 적중(범위 실행 수)
            unsigned gen1IceChunks = 0;    // 예약된 얼음 덩이
            unsigned gen1Knockbacks = 0;   // 밀치기 요청 수
            unsigned gen1Expired = 0;      // 사거리·수명 끝에서 끝난 투사체
            unsigned gen1Forks = 0;        // 분기로 새로 나간 투사체
            unsigned gen1Chains = 0;       // 투사체 연쇄로 새로 나간 투사체
            unsigned gen1Pierces = 0;      // 관통으로 다시 나간 투사체(적 관통 재발사)
            // 투사체 속도 관찰(판정 아님): 첫 세대 조준탄이 추적되는 동안 지나간 거리와 시간의 합
            double gen1PrimaryTravelSkyrim = 0.0;
            double gen1PrimaryTravelSec = 0.0;
            // 같은 조준탄을 엔진 값으로 본 것: 투사체가 스스로 센 이동 거리(distanceMoved)와 생존 시간(livingTime).
            // 위의 값은 주 갱신의 실제 시간(steady clock)으로 재서, 게임 시간이 실제 시간보다 느리게 흐르면 속도가 낮게 나온다.
            double gen1PrimaryEngineDistance = 0.0;
            double gen1PrimaryEngineLivingSec = 0.0;
            unsigned gen1CorpsePasses = 0;  // 시체를 지나간 재발사(세대 1 투사체는 시체와 충돌하지 않음)

            [[nodiscard]] const Gen1RoleHits* FindGen1(std::string_view gemId, Core::DamageSourceRole role) const noexcept
            {
                for (const auto& row : gen1Hits) {
                    if (row.gemId == gemId && row.role == role) {
                        return &row;
                    }
                }
                return nullptr;
            }
        };
        static void SetHitTargetForTest(RE::FormID actorId);
        [[nodiscard]] static TestHitResult GetHitForTest();
        // 세대 1 시전의 기록(발사, 충돌, 직격, 폭발, 끝)을 모으기 시작하거나 그만둔다. 그동안 모은 줄을 돌려준다.
        static std::vector<std::string> WatchGen1ForTest(bool on);
        // 자동 시험 전용(주 갱신 스레드): 스카이림 원본 주문 투사체를 원점·방향·power로 한 발 쏜다(결정 297 배율 전달 확인).
        static bool LaunchNativeSpellForTest(RE::SpellItem* spell, const RE::NiPoint3& origin, const RE::NiPoint3& dir, float power);
        static void ForgetBowShards();
        static void ResetOnRevert();
    };
}
