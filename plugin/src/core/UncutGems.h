#pragma once

#include "core/DataPack.h"
#include "core/GemForms.h"
#include "core/GemTransaction.h"
#include "core/Types.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core
{
    // 결정 268, P0 계약 5.1: 미가공 젬 3종(42폼)
    // - Skill:   uncut.Skill1   .. uncut.Skill20   (20)
    // - Support: uncut.Support1 .. uncut.Support5  (5)
    // - Spirit:  uncut.Spirit4  .. uncut.Spirit20  (17)
    enum class UncutGemKind : std::uint8_t
    {
        Skill = 0,
        Support = 1,
        Spirit = 2
    };

    inline constexpr std::uint8_t kMinUncutSkillLevel = 1;
    inline constexpr std::uint8_t kMaxUncutSkillLevel = 20;
    inline constexpr std::uint8_t kMinUncutSupportLevel = 1;
    inline constexpr std::uint8_t kMaxUncutSupportLevel = 5;
    inline constexpr std::uint8_t kMinUncutSpiritLevel = 4;
    inline constexpr std::uint8_t kMaxUncutSpiritLevel = 20;
    inline constexpr std::size_t kUncutGemSpecCount = 42;

    struct UncutGemSpec
    {
        UncutGemKind kind = UncutGemKind::Skill;
        std::uint8_t level = 1;

        [[nodiscard]] bool operator==(const UncutGemSpec&) const noexcept = default;
    };

    [[nodiscard]] bool IsValidUncutGemSpec(UncutGemSpec spec) noexcept;
    [[nodiscard]] std::optional<UncutGemSpec> ParseUncutContentId(std::string_view contentId) noexcept;
    [[nodiscard]] std::string FormatUncutContentId(UncutGemSpec spec);
    [[nodiscard]] const std::array<UncutGemSpec, kUncutGemSpecCount>& AllUncutGemSpecs() noexcept;
    [[nodiscard]] std::optional<std::uint32_t> UncutGemLocalFormId(UncutGemSpec spec) noexcept;
    [[nodiscard]] std::optional<UncutGemSpec> UncutGemSpecFromLocalFormId(std::uint32_t localFormId) noexcept;

    // 결정 268, 계획 4.3:
    // - 보조 젬 -> Support
    // - HasReservation 유형이고 예약 값 > 0 -> Spirit (전령·버프·메타)
    // - 그 외 액티브(예약 값 0인 사이클론 포함) -> Skill
    [[nodiscard]] std::optional<UncutGemKind> ClassifyGemUncutKind(const SkillEffectDefinition& def) noexcept;

    enum class GemUpgradeTargetKind : std::uint8_t
    {
        SlottedGem = 0,       // 메인 스킬 칸의 젬 (slotIndex)
        MetaSocketedGem = 1,  // 칸의 메타 젬에 담긴 주문 젬 (slotIndex, socketIndex)
        TrackedBagGem = 2,    // 가방의 추적 젬 (itemKey)
        PlainBagGem = 3       // 가방의 데이터 없는 레벨 1 젬 (gemId)
    };

    struct GemUpgradeTarget
    {
        GemUpgradeTargetKind kind = GemUpgradeTargetKind::SlottedGem;
        std::uint8_t slotIndex = 0;
        std::size_t socketIndex = 0;
        InventoryItemKey itemKey;
        std::string gemId;
    };

    // 계획 4.3: 미가공 젬 거래용 어댑터.
    // 실물 조작 함수는 반환값을 주지 않으며, 거래 성공·실패는 오직 폼별 수량 변화와 장부 조회로만 판정한다.
    class IUncutGemInventoryAdapter
    {
    public:
        virtual ~IUncutGemInventoryAdapter() = default;

        // 폼별 실물 수량 조회
        [[nodiscard]] virtual std::int32_t CountUncutGem(UncutGemSpec uncut) const = 0;
        [[nodiscard]] virtual std::int32_t CountGemForm(std::string_view gemId) const = 0;
        [[nodiscard]] virtual std::int32_t CountPlainGem(std::string_view gemId) const = 0;

        // 미가공 젬 1개 꺼내기·돌려주기
        virtual void RemoveUncutGem(UncutGemSpec uncut) = 0;
        virtual void AddUncutGem(UncutGemSpec uncut) = 0;

        // 데이터 없는(비추적) 젬 실물 1개 꺼내기·넣기
        virtual void RemovePlainGem(std::string_view gemId) = 0;
        virtual void AddPlainGem(std::string_view gemId) = 0;

        // 추적 젬 실물 1개 넣기 (성공 여부는 CountGemForm +1 및 FindTrackedKeyByInstanceId 로 확인)
        virtual void AddTrackedGem(GemInstance gem) = 0;

        // 장부 조회 및 장부 레벨 변경(실물 이동 없음)
        [[nodiscard]] virtual std::optional<GemInstance> FindTrackedGem(const InventoryItemKey& key) const = 0;
        [[nodiscard]] virtual std::optional<InventoryItemKey> FindTrackedKeyByInstanceId(std::uint64_t instanceId) const = 0;
        virtual void SetTrackedGemLevel(const InventoryItemKey& key, std::uint8_t newLevel) = 0;
    };

    struct UncutGemEligibility
    {
        bool ok = false;
        std::string message;
    };

    struct UncutGemDiagnostics
    {
        std::string uncutContentId;
        std::string targetGemId;
        std::int32_t uncutBefore = 0;
        std::int32_t uncutAfter = 0;
        std::int32_t targetFormBefore = 0;
        std::int32_t targetFormAfter = 0;
        bool rollbackAttempted = false;
        bool rollbackFailed = false;
        bool uncutRefunded = false;
        std::string detail;
    };

    struct UncutGemTransactionResult
    {
        bool ok = false;
        std::string message;
        bool createdTracked = false;
        std::optional<InventoryItemKey> trackedKey;
        std::uint64_t createdInstanceId = 0;
        std::uint8_t resultingLevel = 0;
        UncutGemDiagnostics diagnostics;
    };

    // 결정 268, 계획 4.3: 세대 1 미가공 젬 새기기·레벨 올리기 규칙 및 원자적 거래
    class UncutGems
    {
    public:
        // 미가공 젬으로 targetGemId를 새길 수 있는지 판정(장부·카탈로그만 조회).
        [[nodiscard]] static UncutGemEligibility CanEngraveGem(
            UncutGemSpec uncut,
            std::string_view targetGemId,
            const DataPack& pack,
            const GemReadyCheck& readyOverride = {});

        // 미가공 젬으로 새길 수 있는 젬 콘텐츠 ID 목록(정렬됨).
        // readyOnly=true(기본)이면 ready 젬만, false이면 카탈로그 전체(종류 + 0 < craftingTier <= level)를 반환한다.
        [[nodiscard]] static std::vector<std::string> ListEngravableGems(
            UncutGemSpec uncut,
            const DataPack& pack,
            bool readyOnly = true,
            const GemReadyCheck& readyOverride = {});

        // 미가공 젬으로 대상 젬의 레벨을 올릴 수 있는지 사전 판정(장부·수량만 조회, Tier·요구치는 보지 않음).
        [[nodiscard]] static UncutGemEligibility CanLevelUpGem(
            const std::array<SkillSlot, kSkillSlotCount>& slots,
            UncutGemSpec uncut,
            const GemUpgradeTarget& target,
            const DataPack& pack,
            const IUncutGemInventoryAdapter& adapter,
            const GemReadyCheck& readyOverride = {});

        // 새기기 거래(계획 4.3 1~6단계)
        [[nodiscard]] static UncutGemTransactionResult Engrave(
            std::uint64_t& nextInstanceId,
            UncutGemSpec uncut,
            std::string_view targetGemId,
            const DataPack& pack,
            IUncutGemInventoryAdapter& adapter,
            const GemReadyCheck& readyOverride = {});

        // 레벨 올리기 거래(계획 4.3 1~6단계)
        [[nodiscard]] static UncutGemTransactionResult LevelUp(
            std::array<SkillSlot, kSkillSlotCount>& slots,
            std::uint64_t& nextInstanceId,
            UncutGemSpec uncut,
            const GemUpgradeTarget& target,
            const DataPack& pack,
            IUncutGemInventoryAdapter& adapter,
            const GemReadyCheck& readyOverride = {});
    };
}
