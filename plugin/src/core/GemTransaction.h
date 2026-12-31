#pragma once

#include "core/DataPack.h"
#include "core/GemForms.h"
#include "core/NativeBinding.h"
#include "core/Types.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace SkyrimPoE::Core
{
    // 메타 젬에 담긴 원본 주문의 스킬 타입을 연결 키로 조회한다.
    using NativeSpellTypesLookup = std::function<std::optional<std::unordered_set<std::string>>(std::string_view bindingId)>;

    // GemTransaction이 엔진/모의 인벤토리와 통신하기 위한 추상 인터페이스(단위 테스트 가능)
    class IGemInventoryAdapter
    {
    public:
        virtual ~IGemInventoryAdapter() = default;

        // 추적 중인 젬(key.IsValid())을 실물에서 꺼내기 전에 장부에서 조회한다(읽기 전용).
        // 기본 구현은 std::nullopt(추적 조회 미지원/미존재)를 반환한다.
        [[nodiscard]] virtual std::optional<GemInstance> PeekTrackedGem(const InventoryItemKey& /*key*/) const
        {
            return std::nullopt;
        }

        // 추적 중인 데이터 젬(key.IsValid()) 또는 순정 젬(fallbackGemId) 1개를 인벤토리에서 제거하고 인스턴스를 돌려준다.
        virtual std::optional<GemInstance> TakeGem(
            const InventoryItemKey& key,
            std::string_view fallbackGemId,
            std::uint8_t defaultSockets,
            std::uint64_t& nextInstanceId) = 0;

        // 젬 count개를 돌려줄 번호가 남아 있는지. 새 젬을 꺼낸 뒤에 모자란 것을 알면 그 젬을 되돌릴 곳도 없다.
        [[nodiscard]] virtual bool CanReturnGems(std::size_t /*count*/) const { return true; }

        // 데이터 젬(레벨·보조·담긴 주문 보존)을 ExtraUniqueID와 함께 인벤토리로 반환한다.
        virtual std::optional<InventoryItemKey> ReturnGem(GemInstance gem) = 0;
    };

    struct GemTransactionResult
    {
        bool ok = false;
        std::string message;
        std::optional<InventoryItemKey> returnedKey;
        // 네이티브 슬롯의 다중 보조 젬 반환 도중 일부만 인벤토리에 들어간 채 중단된 경우 true.
        // 호출자는 실패 시에도 이미 반환된 보조 젬이 슬롯 사본에서 제거된 상태를 저장해야 복제를 막는다.
        bool partialSlotMutation = false;
    };

    // 세대 1 메타 젬 한 묶음 소켓(결정 269) 안의 보조 젬 적용 대상 판정 결과
    struct MetaSocketSupportStatus
    {
        bool appliesToMeta = false;
        std::vector<std::size_t> appliedSpellSocketIndices;
        bool hasTarget = false;
        std::string statusReason;  // hasTarget ? "" : "적용 대상 없음"
    };

    // 메타 칸에 스카이림 원본 주문 하나를 담을 수 있는지(P4b-3 작업 순서 6, 결정 299·305)
    struct MetaNativeSpellCheck
    {
        bool ok = false;
        std::string reason;  // ok ? "" : 사용자에게 보일 사유
    };

    // 세대 1 칸 루트 소켓에 보조 젬을 꽂을 수 있는지(결정 308: 선택 창의 '넣을 수 없음 + 사유'). SocketSubGem과 같은 규칙이다.
    struct SupportSlotCheck
    {
        bool ok = false;
        std::string reason;  // ok ? "" : 사용자에게 보일 사유
    };

    // 결정 59, 105~108, 131, 132, 137(마), 145, 269~271:
    // 주 갱신 한 틱 안에서 확인 → 인벤토리 제거/반환 → 슬롯 갱신 → 실패 시 롤백을 원자적으로 수행한다.
    class GemTransaction
    {
    public:
        // 결정 270: 세대 1 새 젬은 2칸, 세대 0은 INI StarterSockets 유지.
        [[nodiscard]] static constexpr std::uint8_t DefaultStarterSockets(
            std::uint32_t generation, std::uint8_t legacyStarterSockets = 3) noexcept
        {
            return GemForms::DefaultStarterSockets(generation, legacyStarterSockets);
        }

        // 세대 0은 오라·전령 소켓 0칸, 세대 1은 모든 메인 장착 젬(오라·전령 포함)이 소켓을 가진다(결정 270).
        [[nodiscard]] static constexpr bool SupportsSubSockets(
            GemKind kind, std::uint32_t generation = 0) noexcept
        {
            if (IsAttackGemKind(kind) ||
                kind == GemKind::Trigger ||
                kind == GemKind::Spell ||
                kind == GemKind::Guard ||
                kind == GemKind::Power) {
                return true;
            }
            if (generation >= 1 && (kind == GemKind::Aura || kind == GemKind::Herald)) {
                return true;
            }
            return false;
        }

        // 세대 1 메타 젬의 숨은 보조 효과(additionalEffects 중 isSupport == true)를 찾는다.
        [[nodiscard]] static const AdditionalSkillEffectDefinition* FindMetaHiddenSupport(
            const SkillEffectDefinition& metaDef) noexcept;

        // 메타 젬의 숨은 보조(require/exclude)가 원본 주문의 스킬 타입과 호환되는지 판정한다.
        [[nodiscard]] static bool CanMetaSocketNativeSpell(
            const SkillEffectDefinition& metaDef,
            const std::unordered_set<std::string>& nativeSpellTypes) noexcept;

        // 세대 1 메타 젬 안의 supportSocketIndex 소켓(보조 젬)이 메타 젬 자신 또는 담긴 주문에 적용되는지 판정한다.
        [[nodiscard]] static MetaSocketSupportStatus EvaluateMetaSocketSupport(
            const GemInstance& metaGem,
            std::size_t supportSocketIndex,
            const DataPack& pack,
            std::uint32_t generation = 1,
            const NativeSpellTypesLookup& nativeMetaChildTypes = {});

        // 메인 스킬 칸(0..8)에 젬 장착(이미 차 있으면 기존 젬 반환)
        static GemTransactionResult EquipSkillGem(
            std::array<SkillSlot, kSkillSlotCount>& slots,
            std::uint64_t& nextInstanceId,
            std::uint8_t slotIndex,
            const InventoryItemKey& itemKey,
            std::string_view gemId,
            std::uint8_t defaultSockets,
            const DataPack& pack,
            IGemInventoryAdapter& inventory,
            std::uint32_t generation = 0,
            const GemReadyCheck& readyOverride = {});

        // 방향 C(결정 296): 스카이림 원본 주문("spell:Plugin|Hex")을 메인 스킬 칸(0..8)에 직접 바인딩한다.
        // 기존 칸에 있던 PoE 젬 또는 네이티브 바인딩 안의 보조 젬은 모두 인벤토리로 안전 반환한다.
        static GemTransactionResult BindNativeSkill(
            std::array<SkillSlot, kSkillSlotCount>& slots,
            std::uint64_t& nextInstanceId,
            std::uint8_t slotIndex,
            std::string_view bindingId,
            std::uint8_t defaultSockets,
            IGemInventoryAdapter& inventory);

        // 세대 1 원본 일반 공격·강공격을 연결한다. 같은 공격을 여러 칸에서 사용할 수 있다.
        // generation이 1이 아니면 거절하고, 소켓은 2칸 미만이면 2칸으로 올린다(5칸 초과는 거절).
        static GemTransactionResult BindNativeAttack(
            std::array<SkillSlot, kSkillSlotCount>& slots,
            std::uint64_t& nextInstanceId,
            std::uint8_t slotIndex,
            std::string_view bindingId,
            std::uint8_t defaultSockets,
            IGemInventoryAdapter& inventory,
            std::uint32_t generation);

        // 세대 1 메타 젬의 빈 소켓에 스카이림 원본 주문을 연결한다.
        static GemTransactionResult BindNativeSpellInMeta(
            std::array<SkillSlot, kSkillSlotCount>& slots,
            std::uint64_t& nextInstanceId,
            std::uint8_t slotIndex,
            std::string_view bindingId,
            const std::unordered_set<std::string>& nativeSpellTypes,
            const DataPack& pack,
            std::uint32_t generation = 1,
            const GemReadyCheck& readyOverride = {});

        // 메타 칸 slot에 원본 주문 desc를 담을 수 있는지 판정한다. 피커 행 직렬화와 UI 연산(bindNativeSpellInMeta)이 같이 쓴다.
        // 칸·세대·메타 젬 준비·메타 젬 종류·바인딩 키·집중 주문·확인 전 전달 방식(결정 305)·숨은 보조 필터를 본다.
        // 남은 소켓 수는 보지 않는다(칸 단위로 UI가 보이고, 거래가 다시 확인한다).
        [[nodiscard]] static MetaNativeSpellCheck EvaluateNativeSpellForMetaSlot(
            const SkillSlot& slot,
            const NativeSpellDescriptor& desc,
            const DataPack& pack,
            std::uint32_t generation = 1,
            const GemReadyCheck& readyOverride = {});

        // EvaluateNativeSpellForMetaSlot을 통과한 원본 주문만 BindNativeSpellInMeta로 연결한다(UI 연산 경로).
        static GemTransactionResult BindNativeSpellDescriptorInMeta(
            std::array<SkillSlot, kSkillSlotCount>& slots,
            std::uint64_t& nextInstanceId,
            std::uint8_t slotIndex,
            const NativeSpellDescriptor& desc,
            const DataPack& pack,
            std::uint32_t generation = 1,
            const GemReadyCheck& readyOverride = {});

        // 세대 1 메타 젬 직속 소켓에 이 종류의 젬을 넣을 수 없는 사유. 보조 젬이면 빈 값(결정 269·299).
        [[nodiscard]] static std::string_view Gen1MetaChildGemBlockReason(GemKind kind) noexcept;

        // 메인 스킬 칸(0..8)의 젬 탈착(보조 젬·발동 안 주문/보조 함께 보관해 인벤토리로 반환)
        static GemTransactionResult UnequipSkillGem(
            std::array<SkillSlot, kSkillSlotCount>& slots,
            std::uint8_t slotIndex,
            IGemInventoryAdapter& inventory);

        // 보조 젬부터 처리한다. 반환하거나 돌려줄 수 없는 젬은 콜러가 true, 재시도할 젬은 false를 반환한다.
        static void ReturnSlottedGemsForUninstall(
            std::array<SkillSlot, kSkillSlotCount>& slots, const std::function<bool(const GemInstance&)>& returnOrDiscard);

        // 세대 1 칸 루트 소켓에 supportGemId를 꽂을 수 있는지 판정한다(인벤토리는 건드리지 않음). SocketSubGem의 세대 1 경로와
        // 선택 창 직렬화가 같이 쓴다. checkSocketCapacity가 거짓이면 남은 소켓 수는 보지 않는다(선택 창은 빈 소켓을 눌러 열림).
        // 원본 주문은 nativeTargetTypes를 받고, 원본 공격의 유형은 연결 키로 추론한다.
        [[nodiscard]] static SupportSlotCheck EvaluateSupportForSlot(
            const SkillSlot& slot,
            std::string_view supportGemId,
            const DataPack& pack,
            std::uint32_t generation,
            bool checkSocketCapacity,
            const GemReadyCheck& readyOverride = {},
            const std::unordered_set<std::string>* nativeTargetTypes = nullptr,
            const NativeSpellTypesLookup& nativeMetaChildTypes = {});

        // 소켓 장착:
        // - 세대 0: triggeredSpellIndex < 0이면 루트 젬 소켓(일반 스킬=보조, 발동=주문), >= 0이면 발동 안 주문의 소켓(보조)
        // - 세대 1: 루트(triggeredSpellIndex < 0)에 보조를 장착한다. 메타 안 원본 주문은 BindNativeSpellInMeta로 연결한다.
        static GemTransactionResult SocketSubGem(
            std::array<SkillSlot, kSkillSlotCount>& slots,
            std::uint64_t& nextInstanceId,
            std::uint8_t slotIndex,
            std::int32_t triggeredSpellIndex,
            const InventoryItemKey& itemKey,
            std::string_view gemId,
            std::uint8_t defaultSockets,
            const DataPack& pack,
            IGemInventoryAdapter& inventory,
            std::uint32_t generation = 0,
            const GemReadyCheck& readyOverride = {},
            const std::unordered_set<std::string>* nativeTargetTypes = nullptr,
            const NativeSpellTypesLookup& nativeMetaChildTypes = {});

        // 소켓 탈착: 보조 젬 또는 발동/메타 안 주문 젬을 인벤토리로 반환(세대 1에서 triggeredSpellIndex >= 0은 거절).
        // 메타 안 스카이림 원본 주문은 실물이 없어 반환 없이 연결만 풀고, 이때 returnedKey는 비어 있다.
        // instanceId를 주면 소켓 번호 대신 그 젬을 찾는다. 앞선 명령으로 번호가 밀렸어도 화면에서 고른 젬만 빠진다.
        static GemTransactionResult UnsocketSubGem(
            std::array<SkillSlot, kSkillSlotCount>& slots,
            std::uint8_t slotIndex,
            std::int32_t triggeredSpellIndex,
            std::size_t socketIndex,
            IGemInventoryAdapter& inventory,
            std::uint32_t generation = 0,
            std::uint64_t instanceId = 0);

        // 발동 젬의 연결 공격 칸 변경(세대 0 전용, 결정 100·131; 세대 1에서는 항상 거절, 결정 269·274)
        static GemTransactionResult LinkTriggerAttack(
            std::array<SkillSlot, kSkillSlotCount>& slots,
            std::uint8_t triggerSlotIndex,
            std::int8_t attackSlotIndex,
            const DataPack& pack,
            std::uint32_t generation = 0);
    };

    // 세대 1 쥬얼러 오브(결정 270, P5 계획 4.7). 하위·상위·완벽은 보조 소켓을 3·4·5칸으로 만든다(줄이지 않음).
    enum class Gen1JewellerResult : std::uint8_t
    {
        Applied, AlreadyAtLeast, SupportGem, InsideMeta, ItemGranted, UnknownGem, InvalidCurrency
    };

    struct Gen1JewellerTarget
    {
        GemKind kind = GemKind::Unknown;  // 스카이림 원본 주문은 Spell로 넘긴다
        bool insideMeta = false;          // 소켓에 담긴 스킬 젬·원본 주문
        bool itemGranted = false;         // 아이템이 주는 스킬(소켓 수가 스킬 레벨로 정해짐)

        // The transaction writes the root count only. A child must always be
        // removed first, including a mark in a Power rather than a Trigger.
        [[nodiscard]] static constexpr Gen1JewellerTarget Socketed(GemKind child) noexcept
        {
            return { .kind = child, .insideMeta = child != GemKind::Support };
        }
    };

    // 판정 순서: 화폐 값 → 아이템 부여 → 메타에 담김 → 보조 → 모르는 젬 → 이미 그 수 이상. dryRun이면 젬을 바꾸지 않는다.
    [[nodiscard]] Gen1JewellerResult ApplyGen1Jeweller(
        GemInstance& gem, const Gen1JewellerTarget& target, std::uint8_t targetSockets, bool dryRun = false) noexcept;
    [[nodiscard]] std::string_view Gen1JewellerResultText(Gen1JewellerResult result) noexcept;
}
