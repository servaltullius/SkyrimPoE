#pragma once

#include "core/CommandQueue.h"
#include "core/CycloneState.h"
#include "core/DataPack.h"
#include "core/SkillSystem.h"
#include "core/StatEngine.h"
#include "core/Types.h"

#include <optional>

namespace SkyrimPoE::Runtime
{
    struct CycloneTelemetry
    {
        std::uint64_t areaHitTicks = 0;
        std::uint64_t dealDamageHits = 0;
        std::uint64_t critHits = 0;
        std::uint64_t cocTriggers = 0;
        std::uint64_t cocExecutions = 0;
        std::uint64_t cocTargetsHit = 0;
        std::uint64_t staggersSwallowed = 0;
        std::uint64_t staggersAborted = 0;
        std::uint64_t resumed = 0;        // 비틀거림이 끝나 엔진을 기다리지 않고 다시 시작한 회전의 수
        std::uint64_t staminaWaived = 0;  // 지구력이 0이라 막힐 강공격을 회오리바람으로 받은 수
        std::uint64_t menuStops = 0;      // 게임을 멈추는 창이 떠서 끝난 회전의 수
        std::uint64_t poseFollowed = 0;   // 자세 클립을 몸이 돈 각도에 맞춘 수
        double healthDealt = 0.0;         // 타격마다 줄어든 생명의 합
    };

    // 결정 48~51, 54, 56, 63, 97~103, 121, 122, 126~132, 145, 150:
    // 사이클론 입력 가로채기(NotifyAnimationGraph), 프렌지 양보, OAR Variable09,
    // NPC 노드 회전, 범위 근접 타격(DealDamage), 치명타 시 시전(CoC) 발동 연결.
    class CycloneRuntime
    {
    public:
        [[nodiscard]] static double CurrentRateMultiplier(const Core::ComputedSkillStats& stats);
        static bool Install(
            Core::CommandQueue* queue,
            Core::StatEngine* statEngine,
            Core::SkillSystem* skillSystem,
            const Core::DataPack* dataPack,
            const Core::Config* config);

        // 주 갱신 스레드 프레임 콜백에서 호출
        static void Tick(double deltaSec, bool gamePaused);

        // 메뉴/로드/외부 사유로 즉시 종료(주 갱신 스레드)
        static void StopNowOnMainThread(RE::PlayerCharacter* player);

        [[nodiscard]] static bool IsActive() noexcept;
        // 몸을 돌리는 중이거나 멈춘 몸을 아직 되돌리지 못했다. 다른 동작은 그동안 몸을 건드리지 않는다(주 갱신 스레드).
        [[nodiscard]] static bool HoldsBody() noexcept;
        // 이 손의 공격 버튼이 지금 눌려 있는가. 메뉴가 게임을 멈추면 놓은 것으로 친다.
        [[nodiscard]] static bool AttackButtonHeld(bool left);
        [[nodiscard]] static bool IsYieldingToFrenzy() noexcept;
        [[nodiscard]] static CycloneTelemetry GetTelemetry() noexcept;

        // 자동 시험용(주 갱신 스레드 전용): 실제 NotifyAnimationGraph 훅 경로를 통해 채널링 시작·유지·해제
        static void ForceRefreshYieldCheckOnMainThread(RE::PlayerCharacter* player);
        static bool TryStartForAutoTest(RE::PlayerCharacter* player);
        static void SetAutoTestHeld(bool held);
        static void SetAutoTestLunge(bool keep);  // true면 공격 동작의 돌진을 붙들지 않는다(견줄 때만)
        static void SetAutoTestResume(bool off);  // true면 비틀거림을 보지 않고 엔진이 강공격을 시도할 때만 시작한다(견줄 때만)
        static void SetAutoTestElement(std::optional<Core::DamageType> element);  // 무기의 원소 피해와 상관없이 이 원소의 궤적을 보인다
    };
}
