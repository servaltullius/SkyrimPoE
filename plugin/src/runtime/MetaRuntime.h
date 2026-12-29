#pragma once

#include "core/CommandQueue.h"
#include "core/Config.h"
#include "core/DataPack.h"
#include "core/NativeBinding.h"
#include "core/StatEngine.h"
#include "core/Types.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace SkyrimPoE::Runtime
{
    // P4b-3 세대 1 메타 젬(치명타 시 시전·원소 상태 이상 시 시전) 런타임(계획 12.3, 결정 299~305).
    // - 에너지 사건(치명타·점화·감전·동결)은 어느 스레드에서든 쌓고, 주 갱신 Tick에서 처리한다.
    // - 담긴 원본 주문은 칸 내용이 바뀌거나 스탯 사본이 바뀌면 다시 계획한다(보조 배율, 발동 수단, 비용).
    // - 최대 에너지에 닿으면 담긴 주문을 소켓 순서대로 함께 발동한다. 매지카가 모자란 주문만 빠진다(결정 302).
    // - 메타가 쏜 적중은 시전 출처가 즉시(kInstant)라 에너지를 만들지 않는다(깊이 1 차단).
    class MetaRuntime
    {
    public:
        static void Initialize(
            Core::CommandQueue* queue,
            Core::StatEngine* statEngine,
            const Core::DataPack* dataPack,
            const Core::Config* config);

        // 임의 스레드. damage는 PoE 단위 적중 피해. vanillaRaw면 스카이림 원시 피해로 받고 처리할 때 PoE로 환산한다.
        static void ReportCrit(RE::Actor* target, double damage, bool vanillaRaw);
        // 임의 스레드. 걸린 원소 상태 이상(동결은 새로 시작한 것만).
        static void ReportAilments(RE::Actor* target, bool ignite, double igniteTotalPoe, bool shock, bool freeze);

        // 주 갱신 스레드
        static void Tick(double deltaSec, bool gamePaused);
        static void ResetOnRevert();

        // 피해 훅(임의 스레드): 메타가 방금 발동한 이 주문(또는 그 파생 주문)의 보조 계산. 없으면 빈 값.
        [[nodiscard]] static std::optional<Core::NativeSpellAugmentStats> FindMetaFiredAug(const RE::MagicItem* spell);

        struct ChildView
        {
            std::size_t socketIndex = 0;
            std::string bindingId;
            bool valid = false;
            std::string reason;        // 무효 사유(UI·시험 로그)
            double chargeSeconds = 0.0;
            double damageScale = 1.0;  // 보조 피해 배율 × 메타 피해 감소
            double manaCostMult = 1.0;
        };
        struct SlotView
        {
            bool isMeta = false;
            bool active = false;
            std::string gemId;
            std::string gemSignature;  // 이 값을 계산한 때의 메타 젬과 담긴 것(Core::MakeMetaEnergySignature)
            double energy = 0.0;       // 표시용(0.01 내림)
            double maxEnergy = 0.0;
            std::uint32_t triggers = 0;
            std::uint32_t skippedForMagicka = 0;
            bool valuesLoaded = false;  // 팩에서 메타 수치를 읽었는지(거짓이면 에너지·발동이 없다, UI 오류 표시)
            std::vector<ChildView> children;
        };
        [[nodiscard]] static std::array<SlotView, Core::kSkillSlotCount> GetSlotViews();

        // 시험 세션 전용: 준비 안 된(ready=false) 메타 젬도 켜진 것으로 본다(AutoTest meta). 세션이 끝나면 끈다.
        static void SetTestAllowUnready(bool allow) noexcept;
    };
}
