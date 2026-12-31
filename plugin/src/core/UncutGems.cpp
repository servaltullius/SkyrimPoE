#include "core/UncutGems.h"
#include "core/NativeBinding.h"
#include "runtime/UncutFormTables.generated.h"

#include <algorithm>
#include <format>

namespace SkyrimPoE::Core
{
    namespace
    {
        GemForms::GemUse EvaluateGen1GemUse(std::string_view gemId, const GemReadyCheck& readyOverride)
        {
            if (!readyOverride) {
                return GemForms::ClassifyUse(1, gemId);
            }
            return GemForms::ClassifyUseWithReady(
                1,
                gemId,
                [&](std::string_view id, bool) { return readyOverride(id); });
        }

        std::optional<std::uint8_t> ParseStrictPositiveUint8(std::string_view text) noexcept
        {
            if (text.empty() || text.size() > 3) {
                return std::nullopt;
            }
            if (text[0] == '0') {
                return std::nullopt;
            }
            std::uint32_t value = 0;
            for (const char ch : text) {
                if (ch < '0' || ch > '9') {
                    return std::nullopt;
                }
                value = value * 10u + static_cast<std::uint32_t>(ch - '0');
                if (value > 255u) {
                    return std::nullopt;
                }
            }
            return static_cast<std::uint8_t>(value);
        }

        struct ResolvedUpgradeTarget
        {
            bool ok = false;
            std::string errorMessage;
            std::string gemId;
            std::uint8_t currentLevel = 1;
        };

        ResolvedUpgradeTarget ResolveUpgradeTarget(
            const std::array<SkillSlot, kSkillSlotCount>& slots,
            const GemUpgradeTarget& target,
            const DataPack& pack,
            const IUncutGemInventoryAdapter& adapter)
        {
            switch (target.kind) {
            case GemUpgradeTargetKind::SlottedGem: {
                if (target.slotIndex >= kSkillSlotCount || !slots[target.slotIndex].occupied) {
                    return { false, "레벨을 올릴 대상 젬을 찾지 못했습니다.", {}, 0 };
                }
                const auto& gem = slots[target.slotIndex].gem;
                return { true, {}, gem.gemId, gem.level };
            }
            case GemUpgradeTargetKind::MetaSocketedGem: {
                if (target.slotIndex >= kSkillSlotCount || !slots[target.slotIndex].occupied) {
                    return { false, "레벨을 올릴 대상 젬을 찾지 못했습니다.", {}, 0 };
                }
                const auto& root = slots[target.slotIndex].gem;
                const auto* rootDef = pack.FindGem(root.gemId, 1);
                if (!rootDef || target.socketIndex >= root.socketedGems.size()) {
                    return { false, "레벨을 올릴 대상 젬을 찾지 못했습니다.", {}, 0 };
                }
                const auto& child = root.socketedGems[target.socketIndex];
                // A held mark belongs to a Power. Use the socket rule here too, while
                // keeping the ordinary trigger path (including old saves) intact.
                const bool supported = GemForms::HoldsSkillGem(root.gemId)
                    ? pack.CanTriggerSocketSpell(root.gemId, child.gemId, 1)
                    : rootDef->kind == GemKind::Trigger;
                if (!supported) {
                    return { false, "이 소켓에서 레벨을 올릴 수 없는 젬입니다.", {}, 0 };
                }
                if (IsNativeBindingId(child.gemId)) {
                    return { false, "스카이림 원본 주문은 레벨이 없습니다.", {}, 0 };
                }
                return { true, {}, child.gemId, child.level };
            }
            case GemUpgradeTargetKind::TrackedBagGem: {
                if (!target.itemKey.IsValid()) {
                    return { false, "레벨을 올릴 대상 젬을 찾지 못했습니다.", {}, 0 };
                }
                const auto tracked = adapter.FindTrackedGem(target.itemKey);
                if (!tracked) {
                    return { false, "레벨을 올릴 대상 젬을 찾지 못했습니다.", {}, 0 };
                }
                return { true, {}, tracked->gemId, tracked->level };
            }
            case GemUpgradeTargetKind::PlainBagGem: {
                if (target.gemId.empty()) {
                    return { false, "레벨을 올릴 대상 젬을 찾지 못했습니다.", {}, 0 };
                }
                return { true, {}, target.gemId, 1 };
            }
            }
            return { false, "레벨을 올릴 대상 젬을 찾지 못했습니다.", {}, 0 };
        }

        UncutGemEligibility ValidateUpgradeTargetAndSpec(
            const std::array<SkillSlot, kSkillSlotCount>& slots,
            UncutGemSpec uncut,
            const GemUpgradeTarget& target,
            const DataPack& pack,
            const IUncutGemInventoryAdapter& adapter,
            const GemReadyCheck& readyOverride,
            std::string& outGemId,
            std::uint8_t& outCurrentLevel)
        {
            if (!IsValidUncutGemSpec(uncut)) {
                return { false, "올바르지 않은 미가공 젬입니다." };
            }
            if (uncut.kind == UncutGemKind::Support) {
                return { false, "보조 젬은 레벨을 올릴 수 없습니다." };
            }

            const auto resolved = ResolveUpgradeTarget(slots, target, pack, adapter);
            if (!resolved.ok) {
                return { false, resolved.errorMessage };
            }
            outGemId = resolved.gemId;
            outCurrentLevel = resolved.currentLevel;

            const auto use = EvaluateGen1GemUse(outGemId, readyOverride);
            if (use.reason == GemForms::GemUseReason::Legacy) {
                return { false, std::string(GemForms::UseReasonText(use.reason)) };
            }
            if (!use.recognized) {
                return { false, "알 수 없는 젬입니다." };
            }

            const auto* def = pack.FindGem(outGemId, 1);
            if (!def) {
                return { false, "알 수 없는 젬입니다." };
            }

            const auto gemKind = ClassifyGemUncutKind(*def);
            if (!gemKind) {
                return { false, "레벨을 올릴 수 없는 젬입니다." };
            }
            if (*gemKind == UncutGemKind::Support) {
                return { false, "보조 젬은 레벨을 올릴 수 없습니다." };
            }
            if (*gemKind != uncut.kind) {
                return { false, "미가공 젬의 종류가 대상 젬과 맞지 않습니다." };
            }
            if (use.reason == GemForms::GemUseReason::NotReady) {
                return { false, "아직 구현 안 된 젬은 레벨을 올릴 수 없습니다." };
            }
            if (uncut.level > def->naturalMaxLevel) {
                return { false, "젬의 최대 레벨을 넘길 수 없습니다." };
            }
            if (uncut.level <= outCurrentLevel) {
                return { false, "미가공 젬의 레벨이 대상 젬보다 높아야 합니다." };
            }

            if (target.kind == GemUpgradeTargetKind::PlainBagGem) {
                if (adapter.CountPlainGem(outGemId) <= 0 || adapter.CountGemForm(outGemId) <= 0) {
                    return { false, "가방에 대상 젬이 없습니다." };
                }
            }
            if (adapter.CountUncutGem(uncut) <= 0) {
                return { false, "가방에 해당 미가공 젬이 없습니다." };
            }

            return { true, {} };
        }

        std::optional<InventoryItemKey> VerifyTrackedGemInLedger(
            const IUncutGemInventoryAdapter& adapter,
            std::uint64_t expectedInstanceId,
            std::string_view expectedGemId,
            std::uint8_t expectedLevel)
        {
            const auto key = adapter.FindTrackedKeyByInstanceId(expectedInstanceId);
            if (!key || !key->IsValid()) {
                return std::nullopt;
            }
            const auto entry = adapter.FindTrackedGem(*key);
            if (!entry ||
                entry->instanceId != expectedInstanceId ||
                entry->gemId != expectedGemId ||
                entry->level != expectedLevel) {
                return std::nullopt;
            }
            return key;
        }
    }

    bool IsValidUncutGemSpec(UncutGemSpec spec) noexcept
    {
        switch (spec.kind) {
        case UncutGemKind::Skill:
            return spec.level >= kMinUncutSkillLevel && spec.level <= kMaxUncutSkillLevel;
        case UncutGemKind::Support:
            return spec.level >= kMinUncutSupportLevel && spec.level <= kMaxUncutSupportLevel;
        case UncutGemKind::Spirit:
            return spec.level >= kMinUncutSpiritLevel && spec.level <= kMaxUncutSpiritLevel;
        }
        return false;
    }

    std::optional<UncutGemSpec> ParseUncutContentId(std::string_view contentId) noexcept
    {
        constexpr std::string_view kSkillPrefix = "uncut.Skill";
        constexpr std::string_view kSupportPrefix = "uncut.Support";
        constexpr std::string_view kSpiritPrefix = "uncut.Spirit";

        UncutGemSpec spec{};
        std::string_view numPart;
        if (contentId.starts_with(kSkillPrefix)) {
            spec.kind = UncutGemKind::Skill;
            numPart = contentId.substr(kSkillPrefix.size());
        } else if (contentId.starts_with(kSupportPrefix)) {
            spec.kind = UncutGemKind::Support;
            numPart = contentId.substr(kSupportPrefix.size());
        } else if (contentId.starts_with(kSpiritPrefix)) {
            spec.kind = UncutGemKind::Spirit;
            numPart = contentId.substr(kSpiritPrefix.size());
        } else {
            return std::nullopt;
        }

        const auto parsedLevel = ParseStrictPositiveUint8(numPart);
        if (!parsedLevel) {
            return std::nullopt;
        }
        spec.level = *parsedLevel;
        return IsValidUncutGemSpec(spec) ? std::optional<UncutGemSpec>{ spec } : std::nullopt;
    }

    std::string FormatUncutContentId(UncutGemSpec spec)
    {
        if (!IsValidUncutGemSpec(spec)) {
            return {};
        }
        switch (spec.kind) {
        case UncutGemKind::Skill:
            return std::format("uncut.Skill{}", spec.level);
        case UncutGemKind::Support:
            return std::format("uncut.Support{}", spec.level);
        case UncutGemKind::Spirit:
            return std::format("uncut.Spirit{}", spec.level);
        }
        return {};
    }

    const std::array<UncutGemSpec, kUncutGemSpecCount>& AllUncutGemSpecs() noexcept
    {
        static const auto kAll = [] {
            std::array<UncutGemSpec, kUncutGemSpecCount> out{};
            std::size_t idx = 0;
            for (std::uint8_t lv = kMinUncutSkillLevel; lv <= kMaxUncutSkillLevel; ++lv) {
                out[idx++] = UncutGemSpec{ UncutGemKind::Skill, lv };
            }
            for (std::uint8_t lv = kMinUncutSupportLevel; lv <= kMaxUncutSupportLevel; ++lv) {
                out[idx++] = UncutGemSpec{ UncutGemKind::Support, lv };
            }
            for (std::uint8_t lv = kMinUncutSpiritLevel; lv <= kMaxUncutSpiritLevel; ++lv) {
                out[idx++] = UncutGemSpec{ UncutGemKind::Spirit, lv };
            }
            return out;
        }();
        return kAll;
    }

    std::optional<std::uint32_t> UncutGemLocalFormId(UncutGemSpec spec) noexcept
    {
        if (!IsValidUncutGemSpec(spec)) {
            return std::nullopt;
        }
        for (const auto& entry : UncutForms::kForms) {
            const auto parsed = ParseUncutContentId(entry.contentId);
            if (parsed && *parsed == spec) {
                return entry.localFormId;
            }
        }
        return std::nullopt;
    }

    std::optional<UncutGemSpec> UncutGemSpecFromLocalFormId(std::uint32_t localFormId) noexcept
    {
        for (const auto& entry : UncutForms::kForms) {
            if (entry.localFormId == localFormId) {
                return ParseUncutContentId(entry.contentId);
            }
        }
        return std::nullopt;
    }

    std::optional<UncutGemKind> ClassifyGemUncutKind(const SkillEffectDefinition& def) noexcept
    {
        if (def.isSupport || def.kind == GemKind::Support) {
            return UncutGemKind::Support;
        }
        if (def.kind == GemKind::Unknown) {
            return std::nullopt;
        }
        const bool hasReservationType = def.skillTypes.contains("HasReservation");
        std::uint32_t spiritCostLv1 = def.spiritCost;
        if (const auto* lv1 = def.GetLevel(1); lv1 && lv1->spiritCost.has_value()) {
            spiritCostLv1 = *lv1->spiritCost;
        }
        const auto* level = def.GetLevel(1);
        const bool perCurse = level && level->GetStat("blasphemy_base_spirit_reservation_per_socketed_curse") > 0;
        if (hasReservationType && (spiritCostLv1 > 0 || perCurse)) {
            return UncutGemKind::Spirit;
        }
        return UncutGemKind::Skill;
    }

    UncutGemEligibility UncutGems::CanEngraveGem(
        UncutGemSpec uncut,
        std::string_view targetGemId,
        const DataPack& pack,
        const GemReadyCheck& readyOverride)
    {
        if (!IsValidUncutGemSpec(uncut)) {
            return { false, "올바르지 않은 미가공 젬입니다." };
        }
        const auto use = EvaluateGen1GemUse(targetGemId, readyOverride);
        if (use.reason == GemForms::GemUseReason::Legacy) {
            return { false, std::string(GemForms::UseReasonText(use.reason)) };
        }
        if (!use.recognized) {
            return { false, "알 수 없는 젬입니다." };
        }
        const auto* def = pack.FindGem(std::string(targetGemId), 1);
        if (!def) {
            return { false, "알 수 없는 젬입니다." };
        }
        const auto gemKind = ClassifyGemUncutKind(*def);
        if (!gemKind || *gemKind != uncut.kind) {
            return { false, "이 종류의 미가공 젬으로는 새길 수 없는 젬입니다." };
        }
        if (use.reason == GemForms::GemUseReason::NotReady) {
            return { false, "아직 구현 안 된 젬은 새길 수 없습니다." };
        }
        if (def->craftingTier == 0) {
            return { false, "미가공 젬으로 새길 수 없는 젬입니다." };
        }
        if (def->craftingTier > uncut.level) {
            return { false, "미가공 젬의 등급이 모자랍니다." };
        }
        return { true, {} };
    }

    std::vector<std::string> UncutGems::ListEngravableGems(
        UncutGemSpec uncut,
        const DataPack& pack,
        bool readyOnly,
        const GemReadyCheck& readyOverride)
    {
        std::vector<std::string> ids;
        if (!IsValidUncutGemSpec(uncut)) {
            return ids;
        }
        for (const auto& entry : GemForms::kKnownContent) {
            const auto* def = pack.FindGem(std::string(entry.contentId), 1);
            if (!def) {
                continue;
            }
            const auto gemKind = ClassifyGemUncutKind(*def);
            if (!gemKind || *gemKind != uncut.kind) {
                continue;
            }
            if (def->craftingTier == 0 || def->craftingTier > uncut.level) {
                continue;
            }
            if (readyOnly) {
                const auto use = EvaluateGen1GemUse(entry.contentId, readyOverride);
                if (use.reason != GemForms::GemUseReason::Available) {
                    continue;
                }
            }
            ids.emplace_back(entry.contentId);
        }
        std::ranges::sort(ids);
        return ids;
    }

    UncutGemEligibility UncutGems::CanLevelUpGem(
        const std::array<SkillSlot, kSkillSlotCount>& slots,
        UncutGemSpec uncut,
        const GemUpgradeTarget& target,
        const DataPack& pack,
        const IUncutGemInventoryAdapter& adapter,
        const GemReadyCheck& readyOverride)
    {
        std::string targetGemId;
        std::uint8_t currentLevel = 1;
        return ValidateUpgradeTargetAndSpec(
            slots, uncut, target, pack, adapter, readyOverride, targetGemId, currentLevel);
    }

    UncutGemTransactionResult UncutGems::Engrave(
        std::uint64_t& nextInstanceId,
        UncutGemSpec uncut,
        std::string_view targetGemId,
        const DataPack& pack,
        IUncutGemInventoryAdapter& adapter,
        const GemReadyCheck& readyOverride)
    {
        UncutGemTransactionResult result;
        result.diagnostics.uncutContentId = FormatUncutContentId(uncut);
        result.diagnostics.targetGemId = std::string(targetGemId);

        // 1단계: 장부·수량만 보고 거절할 것을 실물 조작 전에 거절한다.
        const auto eligibility = CanEngraveGem(uncut, targetGemId, pack, readyOverride);
        if (!eligibility.ok) {
            result.message = eligibility.message;
            return result;
        }

        const std::int32_t uncutBefore = adapter.CountUncutGem(uncut);
        const std::int32_t targetBefore = adapter.CountGemForm(targetGemId);
        result.diagnostics.uncutBefore = uncutBefore;
        result.diagnostics.uncutAfter = uncutBefore;
        result.diagnostics.targetFormBefore = targetBefore;
        result.diagnostics.targetFormAfter = targetBefore;

        if (uncutBefore <= 0) {
            result.message = "가방에 해당 미가공 젬이 없습니다.";
            return result;
        }

        // 2단계: 미가공 젬 1개를 꺼내고 그 폼 수량이 1 줄었는지 확인한다.
        adapter.RemoveUncutGem(uncut);
        const std::int32_t uncutAfterRemove = adapter.CountUncutGem(uncut);
        result.diagnostics.uncutAfter = uncutAfterRemove;
        if (uncutAfterRemove != uncutBefore - 1) {
            result.diagnostics.detail = std::format(
                "uncut({}) count did not decrease by 1: before={}, after={}; target({}) count={}",
                result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove,
                targetGemId, targetBefore);
            result.message = "미가공 젬을 가방에서 꺼내지 못했습니다.";
            return result;
        }

        // 3단계: 결과 만들기
        // - 보조 또는 레벨 1 스킬·Spirit -> 데이터 없는 실물(결정 106, 계획 4.3)
        // - 레벨 2 이상 스킬·Spirit -> 추적 젬(새 인스턴스 ID, 소켓 2칸)
        const bool createTracked = (uncut.kind != UncutGemKind::Support) && (uncut.level >= 2);
        const std::uint8_t resultingLevel = (uncut.kind == UncutGemKind::Support) ? 1 : uncut.level;

        if (!createTracked) {
            adapter.AddPlainGem(targetGemId);
            const std::int32_t targetAfterAdd = adapter.CountGemForm(targetGemId);
            result.diagnostics.targetFormAfter = targetAfterAdd;
            if (targetAfterAdd == targetBefore + 1) {
                result.ok = true;
                result.createdTracked = false;
                result.resultingLevel = resultingLevel;
                result.message = "젬을 새겼습니다.";
                return result;
            }

            // 4단계: 실물을 넣지 못했으면 미가공 젬을 돌려준다.
            result.diagnostics.rollbackAttempted = true;
            adapter.AddUncutGem(uncut);
            const std::int32_t uncutAfterRollback = adapter.CountUncutGem(uncut);
            result.diagnostics.uncutAfter = uncutAfterRollback;
            result.diagnostics.uncutRefunded = (uncutAfterRollback == uncutBefore);
            if (!result.diagnostics.uncutRefunded) {
                // 6단계: 되돌리기 실패 진단 기록
                result.diagnostics.rollbackFailed = true;
                result.diagnostics.detail = std::format(
                    "engrave plain add failed and uncut rollback failed: uncut({}) {} -> {} -> {}, target({}) {} -> {}",
                    result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                    targetGemId, targetBefore, targetAfterAdd);
                result.message = "젬을 가방에 넣지 못했고 미가공 젬 복구에도 실패했습니다.";
            } else {
                result.diagnostics.detail = std::format(
                    "engrave plain add failed (rolled back): uncut({}) {} -> {} -> {}, target({}) {} -> {}",
                    result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                    targetGemId, targetBefore, targetAfterAdd);
                result.message = "새긴 젬을 가방에 넣지 못해 취소했습니다.";
            }
            return result;
        }

        const std::uint64_t newInstanceId = nextInstanceId++;
        GemInstance created;
        created.instanceId = newInstanceId;
        created.gemId = std::string(targetGemId);
        created.level = resultingLevel;
        created.quality = 0;
        created.xp = 0;
        created.socketCount = GemForms::kGen1StarterSockets;

        adapter.AddTrackedGem(created);
        const std::int32_t targetAfterAdd = adapter.CountGemForm(targetGemId);
        result.diagnostics.targetFormAfter = targetAfterAdd;

        if (targetAfterAdd != targetBefore + 1) {
            // 4단계: 실물을 넣지 못했으면 미가공 젬을 돌려준다.
            result.diagnostics.rollbackAttempted = true;
            adapter.AddUncutGem(uncut);
            const std::int32_t uncutAfterRollback = adapter.CountUncutGem(uncut);
            result.diagnostics.uncutAfter = uncutAfterRollback;
            result.diagnostics.uncutRefunded = (uncutAfterRollback == uncutBefore);
            if (!result.diagnostics.uncutRefunded) {
                result.diagnostics.rollbackFailed = true;
                result.diagnostics.detail = std::format(
                    "engrave tracked add failed and uncut rollback failed: uncut({}) {} -> {} -> {}, target({}) {} -> {}",
                    result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                    targetGemId, targetBefore, targetAfterAdd);
                result.message = "젬을 가방에 넣지 못했고 미가공 젬 복구에도 실패했습니다.";
            } else {
                result.diagnostics.detail = std::format(
                    "engrave tracked add failed (rolled back): uncut({}) {} -> {} -> {}, target({}) {} -> {}",
                    result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                    targetGemId, targetBefore, targetAfterAdd);
                result.message = "새긴 젬을 가방에 넣지 못해 취소했습니다.";
            }
            return result;
        }

        const auto verifiedKey = VerifyTrackedGemInLedger(adapter, newInstanceId, targetGemId, resultingLevel);
        if (verifiedKey) {
            result.ok = true;
            result.createdTracked = true;
            result.trackedKey = verifiedKey;
            result.createdInstanceId = newInstanceId;
            result.resultingLevel = resultingLevel;
            result.message = "젬을 새겼습니다.";
            return result;
        }

        // 5단계: 수량은 +1 늘었는데 장부에서 번호를 못 찾았으면 넣은 실물을 다시 꺼내 감소 확인 뒤 미가공 젬을 돌려준다.
        // 다시 꺼내지 못하면 미가공 젬을 돌려주지 않는다(복제보다 레벨 손실을 고름).
        result.diagnostics.rollbackAttempted = true;
        adapter.RemovePlainGem(targetGemId);
        const std::int32_t targetAfterUndo = adapter.CountGemForm(targetGemId);
        result.diagnostics.targetFormAfter = targetAfterUndo;

        if (targetAfterUndo != targetBefore) {
            result.diagnostics.rollbackFailed = true;
            result.diagnostics.uncutRefunded = false;
            result.diagnostics.detail = std::format(
                "engrave tracked id missing and undo remove failed (uncut kept consumed to prevent duplication): "
                "uncut({}) {} -> {}, target({}) {} -> {} -> {}",
                result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove,
                targetGemId, targetBefore, targetAfterAdd, targetAfterUndo);
            result.message = "새긴 젬의 번호를 찾지 못했고 회수에도 실패했습니다. 복제를 막기 위해 미가공 젬은 돌려주지 않았습니다.";
            return result;
        }

        adapter.AddUncutGem(uncut);
        const std::int32_t uncutAfterRollback = adapter.CountUncutGem(uncut);
        result.diagnostics.uncutAfter = uncutAfterRollback;
        result.diagnostics.uncutRefunded = (uncutAfterRollback == uncutBefore);
        if (!result.diagnostics.uncutRefunded) {
            result.diagnostics.rollbackFailed = true;
            result.diagnostics.detail = std::format(
                "engrave tracked id missing; target removed but uncut refund failed: "
                "uncut({}) {} -> {} -> {}, target({}) {} -> {} -> {}",
                result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                targetGemId, targetBefore, targetAfterAdd, targetAfterUndo);
            result.message = "새긴 젬을 회수했으나 미가공 젬 복구에 실패했습니다.";
        } else {
            result.diagnostics.detail = std::format(
                "engrave tracked id missing (rolled back): uncut({}) {} -> {} -> {}, target({}) {} -> {} -> {}",
                result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                targetGemId, targetBefore, targetAfterAdd, targetAfterUndo);
            result.message = "새긴 젬을 장부에 등록하지 못해 취소했습니다.";
        }
        return result;
    }

    UncutGemTransactionResult UncutGems::LevelUp(
        std::array<SkillSlot, kSkillSlotCount>& slots,
        std::uint64_t& nextInstanceId,
        UncutGemSpec uncut,
        const GemUpgradeTarget& target,
        const DataPack& pack,
        IUncutGemInventoryAdapter& adapter,
        const GemReadyCheck& readyOverride)
    {
        UncutGemTransactionResult result;
        result.diagnostics.uncutContentId = FormatUncutContentId(uncut);

        // 1단계: 장부·수량만 보고 거절할 것을 실물 조작 전에 거절한다.
        std::string targetGemId;
        std::uint8_t currentLevel = 1;
        const auto eligibility = ValidateUpgradeTargetAndSpec(
            slots, uncut, target, pack, adapter, readyOverride, targetGemId, currentLevel);
        result.diagnostics.targetGemId = targetGemId;
        if (!eligibility.ok) {
            result.message = eligibility.message;
            return result;
        }

        const std::int32_t uncutBefore = adapter.CountUncutGem(uncut);
        const std::int32_t targetFormBefore = adapter.CountGemForm(targetGemId);
        const std::int32_t plainBefore =
            (target.kind == GemUpgradeTargetKind::PlainBagGem) ? adapter.CountPlainGem(targetGemId) : 0;
        result.diagnostics.uncutBefore = uncutBefore;
        result.diagnostics.uncutAfter = uncutBefore;
        result.diagnostics.targetFormBefore = targetFormBefore;
        result.diagnostics.targetFormAfter = targetFormBefore;

        // 2단계: 미가공 젬 1개를 꺼내고 그 폼 수량이 1 줄었는지 확인한다.
        adapter.RemoveUncutGem(uncut);
        const std::int32_t uncutAfterRemove = adapter.CountUncutGem(uncut);
        result.diagnostics.uncutAfter = uncutAfterRemove;
        if (uncutAfterRemove != uncutBefore - 1) {
            result.diagnostics.detail = std::format(
                "uncut({}) count did not decrease by 1: before={}, after={}; target({}) count={}",
                result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove,
                targetGemId, targetFormBefore);
            result.message = "미가공 젬을 가방에서 꺼내지 못했습니다.";
            return result;
        }

        // 3단계: 결과 만들기
        switch (target.kind) {
        case GemUpgradeTargetKind::SlottedGem: {
            auto& gem = slots[target.slotIndex].gem;
            gem.level = uncut.level;
            gem.xp = 0;
            result.ok = true;
            result.resultingLevel = gem.level;
            result.message = "젬 레벨을 올렸습니다.";
            return result;
        }
        case GemUpgradeTargetKind::MetaSocketedGem: {
            auto& gem = slots[target.slotIndex].gem.socketedGems[target.socketIndex];
            gem.level = uncut.level;
            gem.xp = 0;
            result.ok = true;
            result.resultingLevel = gem.level;
            result.message = GemForms::HoldsSkillGem(slots[target.slotIndex].gem.gemId)
                ? "소켓에 담긴 스킬 젬 레벨을 올렸습니다." : "메타 젬에 담긴 주문 젬 레벨을 올렸습니다.";
            return result;
        }
        case GemUpgradeTargetKind::TrackedBagGem: {
            // 실물을 움직이지 않고 장부 레벨만 바꾼다(계획 4.3).
            adapter.SetTrackedGemLevel(target.itemKey, uncut.level);
            const auto after = adapter.FindTrackedGem(target.itemKey);
            if (after && after->level == uncut.level) {
                result.ok = true;
                result.trackedKey = target.itemKey;
                result.resultingLevel = after->level;
                result.message = "가방의 젬 레벨을 올렸습니다.";
                return result;
            }
            // 장부 갱신 실패 시 미가공 젬 되돌리기
            result.diagnostics.rollbackAttempted = true;
            adapter.AddUncutGem(uncut);
            const std::int32_t uncutAfterRollback = adapter.CountUncutGem(uncut);
            result.diagnostics.uncutAfter = uncutAfterRollback;
            result.diagnostics.uncutRefunded = (uncutAfterRollback == uncutBefore);
            if (!result.diagnostics.uncutRefunded) {
                result.diagnostics.rollbackFailed = true;
                result.diagnostics.detail = std::format(
                    "tracked bag level update failed and uncut rollback failed: uncut({}) {} -> {} -> {}, target({}) count={}",
                    result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                    targetGemId, targetFormBefore);
                result.message = "가방 젬 레벨 변경과 미가공 젬 복구에 모두 실패했습니다.";
            } else {
                result.diagnostics.detail = std::format(
                    "tracked bag level update failed (rolled back): uncut({}) {} -> {} -> {}, target({}) count={}",
                    result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                    targetGemId, targetFormBefore);
                result.message = "가방의 젬 레벨을 바꾸지 못해 취소했습니다.";
            }
            return result;
        }
        case GemUpgradeTargetKind::PlainBagGem: {
            // 레벨 1 데이터 없는 젬 더미에서 1개를 꺼내 추적 젬(소켓 2칸, 레벨 N)으로 다시 넣는다.
            adapter.RemovePlainGem(targetGemId);
            const std::int32_t targetAfterTake = adapter.CountGemForm(targetGemId);
            const std::int32_t plainAfterTake = adapter.CountPlainGem(targetGemId);
            result.diagnostics.targetFormAfter = targetAfterTake;
            if (targetAfterTake != targetFormBefore - 1 || plainAfterTake != plainBefore - 1) {
                result.diagnostics.rollbackAttempted = true;
                adapter.AddUncutGem(uncut);
                const std::int32_t uncutAfterRollback = adapter.CountUncutGem(uncut);
                result.diagnostics.uncutAfter = uncutAfterRollback;
                result.diagnostics.uncutRefunded = (uncutAfterRollback == uncutBefore);
                if (!result.diagnostics.uncutRefunded) {
                    result.diagnostics.rollbackFailed = true;
                    result.diagnostics.detail = std::format(
                        "plain bag gem take failed and uncut rollback failed: uncut({}) {} -> {} -> {}, "
                        "target({}) form {} -> {}, plain {} -> {}",
                        result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                        targetGemId, targetFormBefore, targetAfterTake, plainBefore, plainAfterTake);
                    result.message = "대상 젬을 꺼내지 못했고 미가공 젬 복구에도 실패했습니다.";
                } else {
                    result.diagnostics.detail = std::format(
                        "plain bag gem take failed (rolled back): uncut({}) {} -> {} -> {}, "
                        "target({}) form {} -> {}, plain {} -> {}",
                        result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                        targetGemId, targetFormBefore, targetAfterTake, plainBefore, plainAfterTake);
                    result.message = "가방에서 대상 젬을 꺼내지 못해 취소했습니다.";
                }
                return result;
            }

            const std::uint64_t newInstanceId = nextInstanceId++;
            GemInstance upgraded;
            upgraded.instanceId = newInstanceId;
            upgraded.gemId = targetGemId;
            upgraded.level = uncut.level;
            upgraded.quality = 0;
            upgraded.xp = 0;
            upgraded.socketCount = GemForms::kGen1StarterSockets;

            adapter.AddTrackedGem(upgraded);
            const std::int32_t targetAfterAdd = adapter.CountGemForm(targetGemId);
            result.diagnostics.targetFormAfter = targetAfterAdd;

            if (targetAfterAdd != targetAfterTake + 1) {
                // 4단계: 실물을 넣지 못했으면 꺼낸 레벨 1 젬과 미가공 젬을 모두 되돌린다.
                result.diagnostics.rollbackAttempted = true;
                adapter.AddPlainGem(targetGemId);
                const std::int32_t targetAfterRestore = adapter.CountGemForm(targetGemId);
                result.diagnostics.targetFormAfter = targetAfterRestore;

                adapter.AddUncutGem(uncut);
                const std::int32_t uncutAfterRollback = adapter.CountUncutGem(uncut);
                result.diagnostics.uncutAfter = uncutAfterRollback;

                const bool gemRestored = (targetAfterRestore == targetFormBefore);
                result.diagnostics.uncutRefunded = (uncutAfterRollback == uncutBefore);
                if (!gemRestored || !result.diagnostics.uncutRefunded) {
                    result.diagnostics.rollbackFailed = true;
                    result.diagnostics.detail = std::format(
                        "plain bag upgrade add failed and rollback incomplete: uncut({}) {} -> {} -> {}, "
                        "target({}) {} -> {} -> {} -> {}",
                        result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                        targetGemId, targetFormBefore, targetAfterTake, targetAfterAdd, targetAfterRestore);
                    result.message = "레벨을 올린 젬을 가방에 넣지 못했고 되돌리기에도 실패했습니다.";
                } else {
                    result.diagnostics.detail = std::format(
                        "plain bag upgrade add failed (rolled back): uncut({}) {} -> {} -> {}, "
                        "target({}) {} -> {} -> {} -> {}",
                        result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                        targetGemId, targetFormBefore, targetAfterTake, targetAfterAdd, targetAfterRestore);
                    result.message = "레벨을 올린 젬을 가방에 넣지 못해 취소했습니다.";
                }
                return result;
            }

            const auto verifiedKey = VerifyTrackedGemInLedger(adapter, newInstanceId, targetGemId, uncut.level);
            if (verifiedKey) {
                result.ok = true;
                result.createdTracked = true;
                result.trackedKey = verifiedKey;
                result.createdInstanceId = newInstanceId;
                result.resultingLevel = uncut.level;
                result.message = "가방의 젬 레벨을 올렸습니다.";
                return result;
            }

            // 5단계: 수량은 늘었는데 번호를 못 찾았으면 넣은 실물을 다시 꺼내 감소 확인 뒤
            // 꺼낸 레벨 1 젬과 미가공 젬을 돌려준다. 다시 꺼내지 못하면 미가공 젬을 돌려주지 않는다(복제 방지).
            result.diagnostics.rollbackAttempted = true;
            adapter.RemovePlainGem(targetGemId);
            const std::int32_t targetAfterUndo = adapter.CountGemForm(targetGemId);
            result.diagnostics.targetFormAfter = targetAfterUndo;

            if (targetAfterUndo != targetAfterTake) {
                result.diagnostics.rollbackFailed = true;
                result.diagnostics.uncutRefunded = false;
                result.diagnostics.detail = std::format(
                    "plain bag upgrade tracked id missing and undo remove failed (uncut kept consumed): "
                    "uncut({}) {} -> {}, target({}) {} -> {} -> {} -> {}",
                    result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove,
                    targetGemId, targetFormBefore, targetAfterTake, targetAfterAdd, targetAfterUndo);
                result.message = "레벨을 올린 젬의 번호를 찾지 못했고 회수에도 실패했습니다. 복제를 막기 위해 미가공 젬은 돌려주지 않았습니다.";
                return result;
            }

            adapter.AddPlainGem(targetGemId);
            const std::int32_t targetAfterRestore = adapter.CountGemForm(targetGemId);
            result.diagnostics.targetFormAfter = targetAfterRestore;

            adapter.AddUncutGem(uncut);
            const std::int32_t uncutAfterRollback = adapter.CountUncutGem(uncut);
            result.diagnostics.uncutAfter = uncutAfterRollback;

            const bool gemRestored = (targetAfterRestore == targetFormBefore);
            result.diagnostics.uncutRefunded = (uncutAfterRollback == uncutBefore);
            if (!gemRestored || !result.diagnostics.uncutRefunded) {
                result.diagnostics.rollbackFailed = true;
                result.diagnostics.detail = std::format(
                    "plain bag upgrade tracked id missing; undo succeeded but restore failed: "
                    "uncut({}) {} -> {} -> {}, target({}) {} -> {} -> {} -> {} -> {}",
                    result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                    targetGemId, targetFormBefore, targetAfterTake, targetAfterAdd, targetAfterUndo, targetAfterRestore);
                result.message = "레벨을 올린 젬을 회수했으나 원래 상태 복구에 실패했습니다.";
            } else {
                result.diagnostics.detail = std::format(
                    "plain bag upgrade tracked id missing (rolled back): "
                    "uncut({}) {} -> {} -> {}, target({}) {} -> {} -> {} -> {} -> {}",
                    result.diagnostics.uncutContentId, uncutBefore, uncutAfterRemove, uncutAfterRollback,
                    targetGemId, targetFormBefore, targetAfterTake, targetAfterAdd, targetAfterUndo, targetAfterRestore);
                result.message = "레벨을 올린 젬을 장부에 등록하지 못해 취소했습니다.";
            }
            return result;
        }
        }
        return result;
    }
}
