#pragma once

#include "core/CommandQueue.h"
#include "core/DataPack.h"
#include "core/SkillSystem.h"
#include "core/StatEngine.h"
#include "core/Types.h"

#include <cstdint>

namespace SkyrimPoE::Runtime
{
    // 5단계(결정 88~91, 163, 프로토타입 10 검증):
    // - SPOE_ProxySpell_1..9 / SPOE_ProxyPower_1..9 레코드 동기화(중복 이름 [칸 N] 접미사, OnRevert 일괄 초기화)
    // - RE::VTABLE_ActorMagicCaster[0] CheckCast(0x0A) + SpellCast(0x09) 체인 훅(DMMF 공존)
    // - 멀티스레드 안전 CheckCast 관문 허가 플래그 -> SpellCast에서 CommandQueue 주 갱신 이연 실행
    // - Molten Shell 가드 버프 틱·만료/파괴 반사 화염 폭발·StatEngine Layer2 동기화
    class ProxySpellRuntime
    {
    public:
        // 시험 진단용: 플레이어의 CheckCast·SpellCast 판정을 기록한다(AutoTest만 켬).
        static void SetCastTraceForTest(bool enabled);

        // 시험 진단용(W8): ExecuteHandCastSlot이 DLL에서 직접 매지카를 차감한 횟수와 마지막 금액.
        struct MagickaChargeDiagnostics
        {
            std::uint64_t chargeCount = 0;
            double lastChargedAmount = 0.0;
            std::uint8_t lastChargedSlot = 0;
        };
        [[nodiscard]] static MagickaChargeDiagnostics GetMagickaChargeDiagnostics() noexcept;

        // 대리 주문·파워 가운데 GetCostliestEffectItem()이 null인 수를 기록한다(다른 모드 호환 진단).
        static void EnsureProxyCostliestEffects();
        [[nodiscard]] static bool HooksInstalled() noexcept;

        static bool Install(
            Core::CommandQueue* queue,
            Core::StatEngine* statEngine,
            Core::SkillSystem* skillSystem,
            const Core::DataPack* dataPack,
            const Core::Config* config);

        // 주 갱신 스레드 전용: 현재 PersistentState 슬롯(0..8)과 StatSnapshot을 18개 대리 레코드에 반영
        static void SyncProxySpellsFromState();
        // 이 젬이 칸의 대리 파워(포효 키)를 쓰는지(Core::PowerKindOf). UI 표시와 대리 파워 동기화가 같은 기준을 쓴다.
        // 이 파워가 맡은 칸. 우리 파워가 아니면 값이 없다.
        [[nodiscard]] static std::optional<std::uint8_t> PowerSlotOf(const RE::TESForm* power) noexcept;
        // 포효 키에 장착하지 않고 칸의 파워를 쓴다(결정 595). 장착해서 쓸 때와 같은 것을 확인하고, 쓸 수 없으면 까닭을 알린다. 주 갱신 스레드 전용.
        static bool UsePowerSlot(std::uint8_t slotIndex);
        [[nodiscard]] static std::string GemName(std::string_view gemId);
        [[nodiscard]] static bool UsesPowerProxy(const Core::SkillEffectDefinition& def, std::uint32_t gemGeneration) noexcept;
        // 6단계 안전 제거 정리용: 플레이어에게 부여된 대리 주문·파워 18종 일괄 제거
        static void RemoveAllProxySpells(RE::PlayerCharacter* player);

        // 주 갱신 스레드 틱: Molten Shell 가드 버프 타이머·만료 폭발·Layer2 방어도 동기화
        static void Tick(double deltaSec, bool gamePaused);

        // AutoTest F5 및 내부 공용 직접 시전/가드 발동 헬퍼(주 갱신 스레드 전용)
        static bool ExecuteHandCastSlot(
            std::uint8_t slotIndex,
            const RE::NiPoint3* capturedOrigin = nullptr,
            const RE::NiPoint3* capturedDir = nullptr,
            bool dualCast = false,
            std::uint8_t castHands = 0);
        static bool ExecuteGuardPowerSlot(std::uint8_t slotIndex);
        // 깃발·징표·공물(결정 549). 대상이 있을 때만 비용을 내고 재사용 대기를 시작한다.
        static bool ExecuteSkillPowerSlot(std::uint8_t slotIndex, const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir);

        [[nodiscard]] static std::uint64_t HandCastCount() noexcept;
        [[nodiscard]] static std::uint64_t DualCastCountForTest() noexcept;
        [[nodiscard]] static std::uint64_t GuardActivationCount() noexcept;
        [[nodiscard]] static std::uint64_t PowerUseCountForTest(std::uint8_t slot) noexcept;
        [[nodiscard]] static std::uint64_t HandCastsForTest(std::uint8_t slot, std::uint64_t instance) noexcept;
        // 집중형(Concentration) 대리 주문의 슬롯별 실효 시전 간격(초, baseCast / castSpeedMult).
        [[nodiscard]] static double EffectiveCastIntervalSec(std::uint8_t slotIndex) noexcept;
        static void ResetOnRevert();
    };
}
