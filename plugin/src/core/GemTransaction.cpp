#include "core/GemTransaction.h"
#include "core/HeldSkillSupport.h"
#include "core/GemForms.h"
#include "core/NativeBinding.h"
#include "core/PopularSupports.h"

#include <algorithm>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace SkyrimPoE::Core
{
    namespace
    {
        GemForms::GemUse EvaluateGemUse(
            std::uint32_t generation,
            std::string_view gemId,
            const GemReadyCheck& readyOverride)
        {
            if (!readyOverride) {
                return GemForms::ClassifyUse(generation, gemId);
            }
            return GemForms::ClassifyUseWithReady(
                generation,
                gemId,
                [&](std::string_view id, bool) { return readyOverride(id); });
        }

        bool HasDuplicateGemId(const std::vector<GemInstance>& list, std::string_view gemId) noexcept
        {
            for (const auto& g : list) {
                if (g.gemId == gemId) {
                    return true;
                }
            }
            return false;
        }

        // 결정 271: 세대 1은 한 스킬(또는 메타 젬) 안에 같은 gemFamily 보조를 하나만 허용한다.
        bool HasDuplicateSupportFamily(
            const std::vector<GemInstance>& list,
            const SkillEffectDefinition& candidateDef,
            const DataPack& pack,
            std::uint32_t generation)
        {
            for (const auto& existing : list) {
                if (existing.gemId == candidateDef.id) {
                    return true;
                }
                if (candidateDef.gemFamily.empty()) {
                    continue;
                }
                if (const auto* existingDef = pack.FindGem(existing.gemId, generation);
                    existingDef && existingDef->isSupport && existingDef->gemFamily == candidateDef.gemFamily) {
                    return true;
                }
            }
            return false;
        }

        std::unordered_set<std::string> CollectAddedSkillTypes(
            const GemInstance& parentGem,
            const DataPack& pack,
            std::uint32_t generation,
            const SkillEffectDefinition* triggerParentDef = nullptr,
            const AdditionalSkillEffectDefinition* hiddenMetaSupport = nullptr,
            std::optional<std::size_t> skipSocketIndex = std::nullopt)
        {
            std::unordered_set<std::string> extra;
            if (triggerParentDef) {
                for (const auto& t : triggerParentDef->triggeredAddSkillTypes) {
                    extra.insert(t);
                }
            }
            if (hiddenMetaSupport) {
                for (const auto& t : hiddenMetaSupport->addSkillTypes) {
                    extra.insert(t);
                }
            }
            for (std::size_t i = 0; i < parentGem.socketedGems.size(); ++i) {
                if (skipSocketIndex && *skipSocketIndex == i) {
                    continue;
                }
                const auto& sub = parentGem.socketedGems[i];
                if (const auto* def = pack.FindGem(sub.gemId, generation); def && def->isSupport) {
                    for (const auto& t : def->addSkillTypes) {
                        extra.insert(t);
                    }
                }
            }
            return extra;
        }

        MetaSocketSupportStatus EvaluateMetaSupportForId(
            const GemInstance& metaGem,
            const SkillEffectDefinition& metaDef,
            const std::string& supportGemId,
            std::optional<std::size_t> skipSocketIndex,
            const DataPack& pack,
            std::uint32_t generation,
            const NativeSpellTypesLookup& nativeMetaChildTypes)
        {
            MetaSocketSupportStatus status;
            if (metaDef.kind != GemKind::Trigger && !(generation == 1 && GemForms::HoldsSkillGem(metaDef.id))) {
                return status;
            }
            const auto* hiddenSupport = GemTransaction::FindMetaHiddenSupport(metaDef);
            auto extraForMeta = CollectAddedSkillTypes(
                metaGem, pack, generation, nullptr, nullptr, skipSocketIndex);
            AddInnateMarkDuration(metaGem, pack, generation, extraForMeta);
            const auto extraForSpells = CollectAddedSkillTypes(
                metaGem, pack, generation, nullptr, hiddenSupport, skipSocketIndex);
            const auto* spellExtraTypes = extraForSpells.empty() ? nullptr : &extraForSpells;

            status.appliesToMeta = pack.CanSupportApply(
                supportGemId,
                metaDef.id,
                extraForMeta.empty() ? nullptr : &extraForMeta,
                generation);

            for (std::size_t i = 0; i < metaGem.socketedGems.size(); ++i) {
                if (skipSocketIndex && *skipSocketIndex == i) {
                    continue;
                }
                const auto& child = metaGem.socketedGems[i];
                if (generation >= 1 && IsNativeSpellId(child.gemId)) {
                    if (nativeMetaChildTypes && NativeSpellSupportBlock(supportGemId).empty()) {
                        const auto types = nativeMetaChildTypes(child.gemId);
                        if (types && pack.CanSupportApplyToTypes(supportGemId, *types, spellExtraTypes, generation)) {
                            status.appliedSpellSocketIndices.push_back(i);
                        }
                    }
                    continue;
                }
                const auto* childDef = pack.FindGem(child.gemId, generation);
                if (!childDef || childDef->isSupport || childDef->kind == GemKind::Trigger) {
                    continue;
                }
                if (pack.CanSupportApply(
                        supportGemId,
                        childDef->id,
                        spellExtraTypes,
                        generation)) {
                    status.appliedSpellSocketIndices.push_back(i);
                }
            }

            status.hasTarget = status.appliesToMeta || !status.appliedSpellSocketIndices.empty();
            if (!status.hasTarget) {
                status.statusReason = "적용 대상 없음";
            }
            return status;
        }

        [[nodiscard]] bool IsMainSlotEquipable(GemKind kind) noexcept
        {
            return IsAttackGemKind(kind) ||
                   kind == GemKind::Trigger ||
                   kind == GemKind::Spell ||
                   kind == GemKind::Aura ||
                   kind == GemKind::Herald ||
                   kind == GemKind::Guard ||
                   kind == GemKind::Power;
        }

        void UnlinkTriggersPointingTo(std::array<SkillSlot, kSkillSlotCount>& slots, std::uint8_t attackSlotIndex) noexcept
        {
            for (auto& slot : slots) {
                if (slot.occupied && slot.linkedAttackSlot == static_cast<std::int8_t>(attackSlotIndex)) {
                    slot.linkedAttackSlot = -1;
                }
            }
        }

        void ClearSkillSlot(std::array<SkillSlot, kSkillSlotCount>& slots, std::uint8_t slotIndex)
        {
            UnlinkTriggersPointingTo(slots, slotIndex);
            auto& slot = slots[slotIndex];
            slot.occupied = false;
            slot.gem = GemInstance{};
            slot.linkedAttackSlot = -1;
        }

        bool ReturnGemTree(GemInstance& gem, const std::function<bool(const GemInstance&)>& returnOrDiscard)
        {
            for (auto it = gem.socketedGems.begin(); it != gem.socketedGems.end();) {
                if (ReturnGemTree(*it, returnOrDiscard)) {
                    it = gem.socketedGems.erase(it);
                } else {
                    ++it;
                }
            }
            if (IsNativeBindingId(gem.gemId)) {
                return gem.socketedGems.empty();
            }
            return gem.socketedGems.empty() && returnOrDiscard(gem);
        }

        bool ReturnNativeSlotChildren(GemInstance& nativeSlotGem, IGemInventoryAdapter& inventory,
            std::optional<InventoryItemKey>& lastReturnedKey, bool& anyReturned,
            std::vector<std::pair<InventoryItemKey, std::string>>* returned = nullptr)
        {
            anyReturned = false;
            for (auto it = nativeSlotGem.socketedGems.begin(); it != nativeSlotGem.socketedGems.end();) {
                GemInstance copy = *it;
                auto key = inventory.ReturnGem(std::move(copy));
                if (!key) {
                    return false;
                }
                anyReturned = true;
                lastReturnedKey = key;
                if (returned) returned->emplace_back(*key, it->gemId);
                it = nativeSlotGem.socketedGems.erase(it);
            }
            return true;
        }

        GemTransactionResult ReplaceWithNativeBinding(
            std::array<SkillSlot, kSkillSlotCount>& slots,
            std::uint64_t& nextInstanceId, std::uint8_t slotIndex, std::string_view bindingId,
            std::uint8_t socketCount, IGemInventoryAdapter& inventory, const char* successMessage)
        {
            GemInstance bound{};
            bound.gemId = bindingId;
            bound.level = 1;
            bound.socketCount = socketCount;

            auto& slot = slots[slotIndex];
            std::optional<InventoryItemKey> returnedKey;
            if (slot.occupied) {
                if (IsNativeBindingId(slot.gem.gemId)) {
                    bool anyReturned = false;
                    if (!ReturnNativeSlotChildren(slot.gem, inventory, returnedKey, anyReturned)) {
                        return { false, "기존 칸의 보조 젬을 인벤토리로 반환하지 못했습니다.", returnedKey, anyReturned };
                    }
                } else {
                    returnedKey = inventory.ReturnGem(slot.gem);
                    if (!returnedKey) {
                        return { false, "기존 젬을 인벤토리로 반환하지 못해 연결을 취소했습니다.", std::nullopt };
                    }
                }
                UnlinkTriggersPointingTo(slots, slotIndex);
            }

            bound.instanceId = nextInstanceId++;
            slot.slotIndex = slotIndex;
            slot.occupied = true;
            slot.gem = std::move(bound);
            slot.linkedAttackSlot = -1;
            return { true, successMessage, returnedKey };
        }
    }

    const AdditionalSkillEffectDefinition* GemTransaction::FindMetaHiddenSupport(
        const SkillEffectDefinition& metaDef) noexcept
    {
        for (const auto& eff : metaDef.additionalEffects) {
            if (eff.isSupport) {
                return &eff;
            }
        }
        return nullptr;
    }

    bool GemTransaction::CanMetaSocketNativeSpell(
        const SkillEffectDefinition& metaDef,
        const std::unordered_set<std::string>& nativeSpellTypes) noexcept
    {
        if (metaDef.kind != GemKind::Trigger || GemForms::HoldsSkillGem(metaDef.id)) {
            return false;
        }
        const auto* hiddenSupport = FindMetaHiddenSupport(metaDef);
        if (!hiddenSupport) {
            return false;
        }
        if (!hiddenSupport->requireSkillTypes.empty() &&
            !DoesTypeExpressionMatch(hiddenSupport->requireSkillTypes, nativeSpellTypes)) {
            return false;
        }
        if (!hiddenSupport->excludeSkillTypes.empty() &&
            DoesTypeExpressionMatch(hiddenSupport->excludeSkillTypes, nativeSpellTypes)) {
            return false;
        }
        return true;
    }

    MetaSocketSupportStatus GemTransaction::EvaluateMetaSocketSupport(
        const GemInstance& metaGem,
        std::size_t supportSocketIndex,
        const DataPack& pack,
        std::uint32_t generation,
        const NativeSpellTypesLookup& nativeMetaChildTypes)
    {
        if (supportSocketIndex >= metaGem.socketedGems.size()) {
            return {};
        }
        const auto* metaDef = pack.FindGem(metaGem.gemId, generation);
        if (!metaDef || (metaDef->kind != GemKind::Trigger && !(generation == 1 && GemForms::HoldsSkillGem(metaDef->id)))) {
            return {};
        }
        const auto& supInst = metaGem.socketedGems[supportSocketIndex];
        const auto* supDef = pack.FindGem(supInst.gemId, generation);
        if (!supDef || !supDef->isSupport) {
            return {};
        }
        return EvaluateMetaSupportForId(
            metaGem, *metaDef, supDef->id, supportSocketIndex, pack, generation, nativeMetaChildTypes);
    }

    GemTransactionResult GemTransaction::EquipSkillGem(
        std::array<SkillSlot, kSkillSlotCount>& slots,
        std::uint64_t& nextInstanceId,
        std::uint8_t slotIndex,
        const InventoryItemKey& itemKey,
        std::string_view gemId,
        std::uint8_t defaultSockets,
        const DataPack& pack,
        IGemInventoryAdapter& inventory,
        std::uint32_t generation,
        const GemReadyCheck& readyOverride)
    {
        if (slotIndex >= kSkillSlotCount) {
            return { false, "잘못된 스킬 칸 번호입니다.", std::nullopt };
        }
        if (generation != 0) {
            const auto use = EvaluateGemUse(generation, gemId, readyOverride);
            if (!use.equip && use.reason != GemForms::GemUseReason::Available) {
                return { false, std::string(GemForms::UseReasonText(use.reason)), std::nullopt };
            }
        }
        const auto* def = pack.FindGem(std::string(gemId), generation);
        if (!def) {
            return { false, "알 수 없는 젬입니다.", std::nullopt };
        }
        if (!IsMainSlotEquipable(def->kind)) {
            return { false, "보조 젬은 스킬 젬 소켓에만 장착할 수 있습니다.", std::nullopt };
        }

        const auto& previous = slots[slotIndex];
        const std::size_t returning = !previous.occupied ? 0 :
            IsNativeBindingId(previous.gem.gemId) ? previous.gem.socketedGems.size() : 1;
        if (returning != 0 && !inventory.CanReturnGems(returning)) {
            return { false, "가방이 가득 차 기존 젬을 돌려놓을 수 없습니다. 장비나 젬을 정리한 뒤 다시 장착하세요.", std::nullopt };
        }

        constexpr auto kMismatch = "인벤토리 젬 정보가 요청과 일치하지 않거나 장착할 수 없는 종류입니다.";
        if (itemKey.IsValid()) {
            const auto peeked = inventory.PeekTrackedGem(itemKey);
            if (peeked && peeked->gemId != def->id) return { false, kMismatch, std::nullopt };
        }

        // 기존 젬을 먼저 돌려놓고 새 젬을 꺼낸다. 새 젬을 먼저 꺼내면 되돌리기까지 실패했을 때 둘 곳이 없다.
        // 이 순서에서는 어느 단계가 실패해도 모든 젬이 칸이나 가방에 남는다.
        auto& slot = slots[slotIndex];
        std::optional<InventoryItemKey> returnedKey;
        std::vector<std::pair<InventoryItemKey, std::string>> returnedChildren;
        const bool native = slot.occupied && IsNativeBindingId(slot.gem.gemId);
        if (native) {
            bool anyReturned = false;
            if (!ReturnNativeSlotChildren(slot.gem, inventory, returnedKey, anyReturned, &returnedChildren)) {
                return { false, "기존 칸의 보조 젬을 인벤토리로 반환하지 못해 장착을 취소했습니다.", returnedKey, anyReturned };
            }
        } else if (slot.occupied) {
            returnedKey = inventory.ReturnGem(slot.gem);
            if (!returnedKey) {
                return { false, "기존 젬을 인벤토리로 반환하지 못해 장착을 취소했습니다.", std::nullopt };
            }
        }

        const std::uint8_t sockets = SupportsSubSockets(def->kind, generation)
            ? static_cast<std::uint8_t>(std::min<std::uint32_t>(defaultSockets, kMaxGemSockets))
            : static_cast<std::uint8_t>(0);
        auto taken = inventory.TakeGem(itemKey, gemId, sockets, nextInstanceId);
        // 회수된 데이터 젬의 실제 ID와 종류를 다시 검증(위조/불일치 요청 방어)
        const auto* takenDef = taken ? pack.FindGem(taken->gemId, generation) : nullptr;
        if (!takenDef || taken->gemId != def->id || !IsMainSlotEquipable(takenDef->kind)) {
            std::string message = taken ? kMismatch : "인벤토리에 해당 젬이 남아 있지 않습니다.";
            if (taken) (void)inventory.ReturnGem(std::move(*taken));
            // 돌려놓은 젬을 다시 끼운다. 꺼내지 못한 것은 가방에 남긴다.
            bool restored = true;
            if (native) {
                for (const auto& [key, id] : returnedChildren) {
                    if (auto child = inventory.TakeGem(key, id, 0, nextInstanceId)) slot.gem.socketedGems.push_back(std::move(*child));
                    else restored = false;
                }
            } else if (returnedKey) {
                const auto id = slot.gem.gemId;
                const auto count = slot.gem.socketCount;
                if (auto old = inventory.TakeGem(*returnedKey, id, count, nextInstanceId)) {
                    slot.gem = std::move(*old);
                } else {
                    restored = false;
                    slot = SkillSlot{ .slotIndex = slotIndex };
                    UnlinkTriggersPointingTo(slots, slotIndex);
                }
            }
            if (restored) return { false, std::move(message), std::nullopt };
            return { false, message + " 끼워 둔 젬은 가방에 돌려놓았습니다.", returnedKey, true };
        }
        if (!SupportsSubSockets(takenDef->kind, generation)) {
            taken->socketCount = 0;
        }
        if (slot.occupied) UnlinkTriggersPointingTo(slots, slotIndex);

        slot.slotIndex = slotIndex;
        slot.occupied = true;
        slot.gem = std::move(*taken);
        slot.linkedAttackSlot = -1;
        return { true, "스킬 젬을 장착했습니다.", returnedKey };
    }

    GemTransactionResult GemTransaction::BindNativeSkill(
        std::array<SkillSlot, kSkillSlotCount>& slots,
        std::uint64_t& nextInstanceId,
        std::uint8_t slotIndex,
        std::string_view bindingId,
        std::uint8_t defaultSockets,
        IGemInventoryAdapter& inventory)
    {
        if (slotIndex >= kSkillSlotCount) {
            return { false, "잘못된 스킬 칸 번호입니다.", std::nullopt };
        }
        if (!ParseSpellBindingId(bindingId).has_value()) {
            return { false, "올바르지 않은 스카이림 주문 바인딩 키입니다.", std::nullopt };
        }
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (i != slotIndex && slots[i].occupied && slots[i].gem.gemId == bindingId) {
                return { false, "이미 다른 스킬 칸에 연결된 주문입니다.", std::nullopt };
            }
        }

        const auto socketCount = static_cast<std::uint8_t>(std::clamp<std::uint32_t>(defaultSockets, 2, kMaxGemSockets));
        return ReplaceWithNativeBinding(slots, nextInstanceId, slotIndex, bindingId, socketCount,
            inventory, "스카이림 주문을 스킬 칸에 연결했습니다.");
    }

    GemTransactionResult GemTransaction::BindNativeAttack(
        std::array<SkillSlot, kSkillSlotCount>& slots,
        std::uint64_t& nextInstanceId,
        std::uint8_t slotIndex,
        std::string_view bindingId,
        std::uint8_t defaultSockets,
        IGemInventoryAdapter& inventory,
        std::uint32_t generation)
    {
        // 원본 공격 키는 세대 1 CORE에서만 저장된다(P0 계약 4.1). 다른 세대에서 연결하면 저장 때 CORE 쓰기가 실패한다.
        if (generation != 1) {
            return { false, "스카이림 공격 연결은 세대 1에서만 쓸 수 있습니다.", std::nullopt };
        }
        if (slotIndex >= kSkillSlotCount) {
            return { false, "잘못된 스킬 칸 번호입니다.", std::nullopt };
        }
        if (!IsNativeAttackId(bindingId)) {
            return { false, "올바르지 않은 스카이림 공격 바인딩 키입니다.", std::nullopt };
        }
        if (defaultSockets > kMaxGemSockets) {
            return { false, "보조 소켓 수가 범위를 벗어났습니다.", std::nullopt };
        }
        // 새 연결은 보조 소켓 2칸부터(결정 270, P0 계약 4.1). 원본 주문 연결과 같은 하한.
        const auto socketCount = std::max<std::uint8_t>(defaultSockets, 2);
        return ReplaceWithNativeBinding(slots, nextInstanceId, slotIndex, bindingId, socketCount,
            inventory, "스카이림 공격을 스킬 칸에 연결했습니다.");
    }

    GemTransactionResult GemTransaction::BindNativeSpellInMeta(
        std::array<SkillSlot, kSkillSlotCount>& slots,
        std::uint64_t& nextInstanceId,
        std::uint8_t slotIndex,
        std::string_view bindingId,
        const std::unordered_set<std::string>& nativeSpellTypes,
        const DataPack& pack,
        std::uint32_t generation,
        const GemReadyCheck& readyOverride)
    {
        if (generation == 0) {
            return { false, "세대 0에서는 메타 젬에 스카이림 원본 주문을 연결할 수 없습니다.", std::nullopt };
        }
        if (slotIndex >= kSkillSlotCount || !slots[slotIndex].occupied) {
            return { false, "대상 스킬 칸이 비어 있습니다.", std::nullopt };
        }
        auto& root = slots[slotIndex].gem;
        const auto use = EvaluateGemUse(generation, root.gemId, readyOverride);
        if (!use.equip) {
            return { false, std::string(GemForms::UseReasonText(use.reason)), std::nullopt };
        }
        const auto* metaDef = pack.FindGem(root.gemId, generation);
        if (!metaDef || metaDef->kind != GemKind::Trigger) {
            return { false, "스카이림 원본 주문을 담을 메타 젬이 필요합니다.", std::nullopt };
        }
        if (!ParseSpellBindingId(bindingId).has_value()) {
            return { false, "올바르지 않은 스카이림 주문 바인딩 키입니다.", std::nullopt };
        }
        if (root.socketedGems.size() >= root.socketCount) {
            return { false, "남은 보조 소켓이 없습니다.", std::nullopt };
        }
        if (!CanMetaSocketNativeSpell(*metaDef, nativeSpellTypes)) {
            return { false, "이 메타 젬에 담을 수 없는 스카이림 원본 주문입니다.", std::nullopt };
        }

        root.socketedGems.push_back(GemInstance{
            .instanceId = nextInstanceId,
            .gemId = std::string(bindingId),
            .level = 1,
            .quality = 0,
            .xp = 0,
            .socketCount = 0
        });
        ++nextInstanceId;
        return { true, "메타 젬에 스카이림 원본 주문을 연결했습니다.", std::nullopt };
    }

    MetaNativeSpellCheck GemTransaction::EvaluateNativeSpellForMetaSlot(
        const SkillSlot& slot,
        const NativeSpellDescriptor& desc,
        const DataPack& pack,
        std::uint32_t generation,
        const GemReadyCheck& readyOverride)
    {
        if (generation == 0) {
            return { false, "세대 0에서는 메타 젬에 스카이림 원본 주문을 연결할 수 없습니다." };
        }
        if (!slot.occupied) {
            return { false, "대상 스킬 칸이 비어 있습니다." };
        }
        const auto use = EvaluateGemUse(generation, slot.gem.gemId, readyOverride);
        if (!use.equip) {
            return { false, std::string(GemForms::UseReasonText(use.reason)) };
        }
        const auto* metaDef = pack.FindGem(slot.gem.gemId, generation);
        if (!metaDef || metaDef->kind != GemKind::Trigger) {
            return { false, "스카이림 원본 주문을 담을 메타 젬이 필요합니다." };
        }
        if (!ParseSpellBindingId(desc.bindingId).has_value()) {
            return { false, "올바르지 않은 스카이림 주문 바인딩 키입니다." };
        }
        // 집중 주문은 Triggerable이 없어 숨은 보조 필터에서도 걸리지만, 사유를 따로 보인다.
        if (!desc.isRepeatable) {
            return { false, "집중 주문은 메타 젬에 담을 수 없습니다." };
        }
        if (ClassifyNativeMetaDelivery(desc) == NativeMetaDelivery::Unverified) {
            return { false, "땅을 겨누거나 대상을 지정하는 주문, 접촉 주문, 망토 주문은 아직 메타 젬에 담을 수 없습니다." };
        }
        if (!CanMetaSocketNativeSpell(*metaDef, InferNativeSpellSkillTypes(desc))) {
            return { false, "이 메타 젬에 담을 수 없는 스카이림 원본 주문입니다." };
        }
        return { true, {} };
    }

    GemTransactionResult GemTransaction::BindNativeSpellDescriptorInMeta(
        std::array<SkillSlot, kSkillSlotCount>& slots,
        std::uint64_t& nextInstanceId,
        std::uint8_t slotIndex,
        const NativeSpellDescriptor& desc,
        const DataPack& pack,
        std::uint32_t generation,
        const GemReadyCheck& readyOverride)
    {
        if (slotIndex >= kSkillSlotCount) {
            return { false, "잘못된 스킬 칸 번호입니다.", std::nullopt };
        }
        const auto check = EvaluateNativeSpellForMetaSlot(slots[slotIndex], desc, pack, generation, readyOverride);
        if (!check.ok) {
            return { false, check.reason, std::nullopt };
        }
        return BindNativeSpellInMeta(slots, nextInstanceId, slotIndex, desc.bindingId,
            InferNativeSpellSkillTypes(desc), pack, generation, readyOverride);
    }

    std::string_view GemTransaction::Gen1MetaChildGemBlockReason(GemKind kind) noexcept
    {
        switch (kind) {
        case GemKind::Support:
            return {};
        case GemKind::Trigger:
            return "메타 젬 안에는 다른 메타 젬을 장착할 수 없습니다.";
        case GemKind::Spell:
            return "메타 젬에는 스카이림 원본 주문만 담을 수 있습니다.";
        default:
            return "이 메타 젬에 담을 수 없는 스킬 젬입니다.";
        }
    }

    GemTransactionResult GemTransaction::UnequipSkillGem(
        std::array<SkillSlot, kSkillSlotCount>& slots,
        std::uint8_t slotIndex,
        IGemInventoryAdapter& inventory)
    {
        if (slotIndex >= kSkillSlotCount) {
            return { false, "잘못된 스킬 칸 번호입니다.", std::nullopt };
        }
        auto& slot = slots[slotIndex];
        if (!slot.occupied) {
            return { false, "비어 있는 스킬 칸입니다.", std::nullopt };
        }

        if (IsNativeBindingId(slot.gem.gemId)) {
            std::optional<InventoryItemKey> lastKey;
            bool anyReturned = false;
            if (!ReturnNativeSlotChildren(slot.gem, inventory, lastKey, anyReturned)) {
                return { false, "보조 젬을 인벤토리로 반환하지 못했습니다.", lastKey, anyReturned };
            }
            const bool attack = IsNativeAttackId(slot.gem.gemId);
            ClearSkillSlot(slots, slotIndex);
            return { true, attack ? "스카이림 공격 연결을 해제했습니다." : "스카이림 주문 연결을 해제했습니다.", lastKey };
        }

        // 결정 106, 107, 145: 장착된 보조 젬·발동 안 주문/보조를 그대로 보존해 인벤토리로 반환
        GemInstance copyForReturn = slot.gem;
        auto key = inventory.ReturnGem(std::move(copyForReturn));
        if (!key) {
            return { false, "인벤토리로 젬을 반환하지 못했습니다.", std::nullopt };
        }

        ClearSkillSlot(slots, slotIndex);
        return { true, "스킬 젬을 해제해 인벤토리에 보관했습니다.", key };
    }

    void GemTransaction::ReturnSlottedGemsForUninstall(
        std::array<SkillSlot, kSkillSlotCount>& slots, const std::function<bool(const GemInstance&)>& returnOrDiscard)
    {
        for (std::uint8_t index = 0; index < slots.size(); ++index) {
            auto& slot = slots[index];
            if (slot.occupied && ReturnGemTree(slot.gem, returnOrDiscard)) {
                ClearSkillSlot(slots, index);
            }
        }
    }

    SupportSlotCheck GemTransaction::EvaluateSupportForSlot(
        const SkillSlot& slot,
        std::string_view supportGemId,
        const DataPack& pack,
        std::uint32_t generation,
        bool checkSocketCapacity,
        const GemReadyCheck& readyOverride,
        const std::unordered_set<std::string>* nativeTargetTypes,
        const NativeSpellTypesLookup& nativeMetaChildTypes)
    {
        if (generation == 0) {
            return { false, "세대 1 세계에서만 이 판정을 씁니다." };
        }
        const auto use = EvaluateGemUse(generation, supportGemId, readyOverride);
        if (!use.socket) {
            return { false, std::string(GemForms::UseReasonText(use.reason)) };
        }
        if (!slot.occupied) {
            return { false, "대상 스킬 칸이 비어 있습니다." };
        }
        const auto& rootGem = slot.gem;

        // 스카이림 원본 주문·공격 바인딩 칸(결정 296·321).
        if (IsNativeBindingId(rootGem.gemId)) {
            if (checkSocketCapacity && rootGem.socketedGems.size() >= rootGem.socketCount) {
                return { false, "남은 보조 소켓이 없습니다." };
            }
            const auto* subDef = pack.FindGem(std::string(supportGemId), generation);
            if (!subDef || subDef->kind != GemKind::Support) {
                return { false, "스카이림 원본 스킬 소켓에는 보조 젬만 장착할 수 있습니다." };
            }
            if (HasDuplicateSupportFamily(rootGem.socketedGems, *subDef, pack, generation)) {
                return { false, "같은 계열의 보조 젬이 이미 있습니다." };
            }
            const auto extraTypes = CollectAddedSkillTypes(rootGem, pack, generation);
            std::unordered_set<std::string> attackTypes;
            if (const auto attack = ParseAttackBindingId(rootGem.gemId)) {
                if (const auto reason = NativeAttackSupportBlock(rootGem.gemId, subDef->id); !reason.empty())
                    return { false, std::string(reason) };
                attackTypes = InferNativeAttackSkillTypes(*attack);
                if (RequiresAttackHit(subDef->id)) attackTypes.insert("Hit");
                nativeTargetTypes = &attackTypes;
            } else if (const auto reason = NativeSpellSupportBlock(subDef->id); !reason.empty()) {
                return { false, std::string(reason) };
            }
            if (!nativeTargetTypes ||
                !pack.CanSupportApplyToTypes(subDef->id, *nativeTargetTypes, extraTypes.empty() ? nullptr : &extraTypes, generation)) {
                return { false, "대상 스카이림 원본 스킬과 호환되지 않는 보조 젬입니다." };
            }
            return { true, {} };
        }

        const auto rootUse = EvaluateGemUse(generation, rootGem.gemId, readyOverride);
        if (!rootUse.equip) {
            return { false, std::string(GemForms::UseReasonText(rootUse.reason)) };
        }
        const auto* rootDef = pack.FindGem(rootGem.gemId, generation);
        if (!rootDef) {
            return { false, "대상 스킬 젬 정보를 찾지 못했습니다." };
        }
        // 세대 1 규칙(결정 269·270·271): 메타 젬 직속 소켓은 원본 주문과 보조 젬이 함께 쓰고, 같은 계열 보조는 하나만.
        if (!SupportsSubSockets(rootDef->kind, generation)) {
            return { false, "보조 소켓을 가질 수 없는 젬입니다." };
        }
        if (checkSocketCapacity && rootGem.socketedGems.size() >= rootGem.socketCount) {
            return { false, "남은 보조 소켓이 없습니다." };
        }
        const auto* subDef = pack.FindGem(std::string(supportGemId), generation);
        if (!subDef) {
            return { false, "알 수 없는 젬입니다." };
        }
        if (GemForms::HoldsSkillGem(rootDef->id) && !subDef->isSupport) {
            if (!pack.CanTriggerSocketSpell(rootDef->id, subDef->id, generation))
                return { false, rootDef->id == "gem.Pounce" ? "저격수의 징표 또는 동결의 징표만 담을 수 있습니다." :
                    rootDef->id == "gem.Blasphemy" ? "절망 또는 원소 약화만 담을 수 있습니다." :
                    "신기루가 쓸 수 있는 활·석궁 공격 젬만 담을 수 있습니다." };
            const bool taken = std::ranges::any_of(rootGem.socketedGems, [&](const auto& item) {
                return GemForms::AllowedMetaSkill(rootDef->id, item.gemId);
            });
            return taken ? SupportSlotCheck{ false, "담긴 스킬 젬을 먼저 빼세요." } : SupportSlotCheck{ true, {} };
        }
        if (rootDef->kind == GemKind::Trigger) {
            if (const auto blocked = Gen1MetaChildGemBlockReason(subDef->kind); !blocked.empty()) {
                return { false, std::string(blocked) };
            }
        } else if (subDef->kind != GemKind::Support) {
            return { false, "이 소켓에는 보조 젬만 장착할 수 있습니다." };
        }
        if (HasDuplicateSupportFamily(rootGem.socketedGems, *subDef, pack, generation)) {
            return { false, "같은 계열의 보조 젬이 이미 있습니다." };
        }
        // Pounce is a power with a held mark. Duration can support the mark even
        // though the leap itself has no duration. Do not permit native spells here.
        if (rootDef->kind == GemKind::Trigger || (generation == 1 && GemForms::HoldsSkillGem(rootDef->id))) {
            const auto status = EvaluateMetaSupportForId(
                rootGem, *rootDef, subDef->id, std::nullopt, pack, generation, nativeMetaChildTypes);
            if (!status.hasTarget) {
                return { false, "보조 젬을 장착할 수 없습니다(적용 대상 없음)." };
            }
        } else {
            const auto extraTypes = CollectAddedSkillTypes(rootGem, pack, generation);
            if (!pack.CanSupportApply(subDef->id, rootDef->id, extraTypes.empty() ? nullptr : &extraTypes, generation)) {
                return { false, "대상 스킬과 호환되지 않는 보조 젬입니다." };
            }
        }
        return { true, {} };
    }

    GemTransactionResult GemTransaction::SocketSubGem(
        std::array<SkillSlot, kSkillSlotCount>& slots,
        std::uint64_t& nextInstanceId,
        std::uint8_t slotIndex,
        std::int32_t triggeredSpellIndex,
        const InventoryItemKey& itemKey,
        std::string_view gemId,
        std::uint8_t defaultSockets,
        const DataPack& pack,
        IGemInventoryAdapter& inventory,
        std::uint32_t generation,
        const GemReadyCheck& readyOverride,
        const std::unordered_set<std::string>* nativeTargetTypes,
        const NativeSpellTypesLookup& nativeMetaChildTypes)
    {
        if (generation != 0) {
            const auto use = EvaluateGemUse(generation, gemId, readyOverride);
            if (!use.socket) {
                return { false, std::string(GemForms::UseReasonText(use.reason)), std::nullopt };
            }
        }
        if (slotIndex >= kSkillSlotCount || !slots[slotIndex].occupied) {
            return { false, "대상 스킬 칸이 비어 있습니다.", std::nullopt };
        }

        auto& rootGem = slots[slotIndex].gem;
        // 스카이림 원본 주문·공격 바인딩 슬롯에 PoE2 보조 젬 장착.
        if (IsNativeBindingId(rootGem.gemId)) {
            if (generation == 0 || triggeredSpellIndex >= 0) {
                return { false, "이 소켓에는 보조 젬을 장착할 수 없습니다.", std::nullopt };
            }
            // 판정은 선택 창과 같은 함수로 한다(결정 308).
            if (const auto check = EvaluateSupportForSlot(slots[slotIndex], gemId, pack, generation, true,
                    readyOverride, nativeTargetTypes, nativeMetaChildTypes); !check.ok) {
                return { false, check.reason, std::nullopt };
            }
            const auto* subDef = pack.FindGem(std::string(gemId), generation);
            auto taken = inventory.TakeGem(itemKey, gemId, 0, nextInstanceId);
            if (!taken) {
                return { false, "인벤토리에 해당 보조 젬이 남아 있지 않습니다.", std::nullopt };
            }
            const auto* takenDef = pack.FindGem(taken->gemId, generation);
            const bool isNativeAttack = IsNativeAttackId(rootGem.gemId);
            if (!takenDef || taken->gemId != subDef->id || takenDef->kind != GemKind::Support ||
                (isNativeAttack && !taken->socketedGems.empty())) {
                (void)inventory.ReturnGem(std::move(*taken));
                return { false, "인벤토리 보조 젬 정보가 요청과 일치하지 않습니다.", std::nullopt };
            }
            taken->socketCount = 0;
            if (isNativeAttack) {
                taken->level = 1;
                taken->xp = 0;
            }
            rootGem.socketedGems.push_back(std::move(*taken));
            return { true, "스카이림 원본 스킬에 보조 젬을 장착했습니다.", std::nullopt };
        }

        if (generation != 0) {
            const auto use = EvaluateGemUse(generation, rootGem.gemId, readyOverride);
            if (!use.equip) {
                return { false, std::string(GemForms::UseReasonText(use.reason)), std::nullopt };
            }
        }
        const auto* rootDef = pack.FindGem(rootGem.gemId, generation);
        if (!rootDef) {
            return { false, "대상 스킬 젬 정보를 찾지 못했습니다.", std::nullopt };
        }

        // 세대 1 규칙(결정 269·270·271):
        // - 담긴 주문의 자식 소켓(triggeredSpellIndex >= 0)은 거절
        // - 메타 젬(Trigger)의 직속 소켓은 원본 주문과 보조 젬이 함께 사용
        // - 같은 계열(gemFamily) 보조 중복 거절
        // - 오라·전령도 소켓을 가짐
        if (generation >= 1) {
            if (triggeredSpellIndex >= 0) {
                return { false, "메타 젬에 담긴 주문 젬의 자체 소켓에는 젬을 장착할 수 없습니다.", std::nullopt };
            }
            // 판정은 선택 창과 같은 함수로 한다(결정 308).
            if (const auto check = EvaluateSupportForSlot(slots[slotIndex], gemId, pack, generation, true,
                    readyOverride, nativeTargetTypes, nativeMetaChildTypes); !check.ok) {
                return { false, check.reason, std::nullopt };
            }
            const auto* subDef = pack.FindGem(std::string(gemId), generation);

            const bool child = GemForms::AllowedMetaSkill(rootGem.gemId, gemId);
            if (child && itemKey.IsValid()) {
                const auto tracked = inventory.PeekTrackedGem(itemKey);
                if (!tracked || tracked->gemId != gemId || !tracked->instanceId)
                    return { false, "가방의 스킬 젬이 바뀌었습니다.", std::nullopt };
                if (!tracked->socketedGems.empty()) return { false, "담을 스킬 젬의 보조를 먼저 빼세요.", std::nullopt };
            }
            auto taken = inventory.TakeGem(itemKey, gemId, child ? DefaultStarterSockets(generation, defaultSockets) : 0, nextInstanceId);
            if (!taken) {
                return { false, "인벤토리에 해당 젬이 남아 있지 않습니다.", std::nullopt };
            }
            if (taken->gemId != subDef->id || (child && (!taken->instanceId || !taken->socketedGems.empty()))) {
                (void)inventory.ReturnGem(std::move(*taken));
                return { false, "인벤토리 젬 정보가 요청과 일치하지 않아 취소했습니다.", std::nullopt };
            }
            if (child) {
                // A socketed skill keeps its experience, quality and upgradeable sockets on removal.
                rootGem.socketedGems.push_back(std::move(*taken));
                return { true, "스킬 젬을 담았습니다.", std::nullopt };
            }
            taken->level = 1;
            taken->xp = 0;
            taken->socketCount = 0;

            rootGem.socketedGems.push_back(std::move(*taken));
            return { true, "보조 젬을 장착했습니다.", std::nullopt };
        }

        // 세대 0 규칙(기존 동작 유지)
        GemInstance* targetParent = nullptr;
        const SkillEffectDefinition* targetParentDef = nullptr;
        bool expectingSpell = false;
        const SkillEffectDefinition* triggerParentDef = nullptr;

        if (triggeredSpellIndex < 0) {
            if (!SupportsSubSockets(rootDef->kind, 0)) {
                return { false, "오라·전령 젬에는 보조 소켓을 장착할 수 없습니다.", std::nullopt };
            }
            targetParent = &rootGem;
            targetParentDef = rootDef;
            expectingSpell = (rootDef->kind == GemKind::Trigger);
        } else {
            if (rootDef->kind != GemKind::Trigger ||
                static_cast<std::size_t>(triggeredSpellIndex) >= rootGem.socketedGems.size()) {
                return { false, "발동 젬 안의 주문 젬을 찾지 못했습니다.", std::nullopt };
            }
            targetParent = &rootGem.socketedGems[static_cast<std::size_t>(triggeredSpellIndex)];
            targetParentDef = pack.FindGem(targetParent->gemId, generation);
            if (!targetParentDef) {
                return { false, "주문 젬 정보를 찾지 못했습니다.", std::nullopt };
            }
            expectingSpell = false;
            triggerParentDef = rootDef;
        }

        if (targetParent->socketedGems.size() >= targetParent->socketCount) {
            return { false, "남은 보조 소켓이 없습니다.", std::nullopt };
        }

        const auto* subDef = pack.FindGem(std::string(gemId), generation);
        if (!subDef) {
            return { false, "알 수 없는 젬입니다.", std::nullopt };
        }

        if (expectingSpell) {
            if (!pack.CanTriggerSocketSpell(targetParentDef->id, subDef->id, generation)) {
                return { false, "이 발동 젬에 담을 수 없는 주문 젬입니다.", std::nullopt };
            }
        } else {
            if (subDef->kind != GemKind::Support) {
                return { false, "이 소켓에는 보조 젬만 장착할 수 있습니다.", std::nullopt };
            }
            if (HasDuplicateGemId(targetParent->socketedGems, subDef->id)) {
                return { false, "같은 종류의 보조 젬은 하나만 장착할 수 있습니다.", std::nullopt };
            }
            const auto extraTypes = CollectAddedSkillTypes(*targetParent, pack, generation, triggerParentDef);
            if (!pack.CanSupportApply(subDef->id, targetParentDef->id, extraTypes.empty() ? nullptr : &extraTypes, generation)) {
                return { false, "대상 스킬과 호환되지 않는 보조 젬입니다.", std::nullopt };
            }
        }

        // 인벤토리에서 1개 회수(주문 젬이면 defaultSockets, 보조 젬이면 0소켓)
        const std::uint8_t childSockets = expectingSpell
            ? static_cast<std::uint8_t>(std::min<std::uint32_t>(defaultSockets, kMaxGemSockets))
            : 0;
        auto taken = inventory.TakeGem(itemKey, gemId, childSockets, nextInstanceId);
        if (!taken) {
            return { false, "인벤토리에 해당 젬이 남아 있지 않습니다.", std::nullopt };
        }

        // 회수된 데이터 젬 ID 재검증(불일치 시 롤백)
        if (taken->gemId != subDef->id) {
            (void)inventory.ReturnGem(std::move(*taken));
            return { false, "인벤토리 젬 정보가 요청과 일치하지 않아 취소했습니다.", std::nullopt };
        }

        targetParent->socketedGems.push_back(std::move(*taken));
        return { true, expectingSpell ? "발동 주문을 장착했습니다." : "보조 젬을 장착했습니다.", std::nullopt };
    }

    GemTransactionResult GemTransaction::UnsocketSubGem(
        std::array<SkillSlot, kSkillSlotCount>& slots,
        std::uint8_t slotIndex,
        std::int32_t triggeredSpellIndex,
        std::size_t socketIndex,
        IGemInventoryAdapter& inventory,
        std::uint32_t generation,
        std::uint64_t instanceId)
    {
        if (generation >= 1 && triggeredSpellIndex >= 0) {
            return { false, "메타 젬에 담긴 주문 젬의 자체 소켓에는 접근할 수 없습니다.", std::nullopt };
        }
        if (slotIndex >= kSkillSlotCount || !slots[slotIndex].occupied) {
            return { false, "대상 스킬 칸이 비어 있습니다.", std::nullopt };
        }

        auto& rootGem = slots[slotIndex].gem;
        GemInstance* targetParent = nullptr;
        if (triggeredSpellIndex < 0) {
            targetParent = &rootGem;
        } else {
            if (static_cast<std::size_t>(triggeredSpellIndex) >= rootGem.socketedGems.size()) {
                return { false, "발동 젬 안의 주문 젬을 찾지 못했습니다.", std::nullopt };
            }
            targetParent = &rootGem.socketedGems[static_cast<std::size_t>(triggeredSpellIndex)];
        }

        auto& children = targetParent->socketedGems;
        if (instanceId != 0) {
            const auto it = std::ranges::find(children, instanceId, &GemInstance::instanceId);
            if (it == children.end()) {
                return { false, "이미 뺀 젬입니다.", std::nullopt };
            }
            socketIndex = static_cast<std::size_t>(it - children.begin());
        }
        if (socketIndex >= children.size()) {
            return { false, "잘못된 소켓 번호입니다.", std::nullopt };
        }

        if (IsNativeBindingId(children[socketIndex].gemId)) {
            children.erase(children.begin() + static_cast<std::ptrdiff_t>(socketIndex));
            return { true, "메타 젬의 스카이림 원본 주문 연결을 해제했습니다.", std::nullopt };
        }

        GemInstance copyForReturn = children[socketIndex];
        auto key = inventory.ReturnGem(std::move(copyForReturn));
        if (!key) {
            return { false, "인벤토리로 젬을 반환하지 못했습니다.", std::nullopt };
        }

        children.erase(children.begin() + static_cast<std::ptrdiff_t>(socketIndex));
        return { true, "소켓 젬을 해제해 인벤토리에 보관했습니다.", key };
    }

    GemTransactionResult GemTransaction::LinkTriggerAttack(
        std::array<SkillSlot, kSkillSlotCount>& slots,
        std::uint8_t triggerSlotIndex,
        std::int8_t attackSlotIndex,
        const DataPack& pack,
        std::uint32_t generation)
    {
        if (generation != 0) {
            if (triggerSlotIndex < kSkillSlotCount && slots[triggerSlotIndex].occupied) {
                const auto use = GemForms::ClassifyUse(generation, slots[triggerSlotIndex].gem.gemId);
                if (use.reason == GemForms::GemUseReason::Legacy) {
                    return { false, std::string(GemForms::UseReasonText(use.reason)), std::nullopt };
                }
            }
            return { false, "세대 1 메타 젬은 공격 칸에 연결할 수 없습니다.", std::nullopt };
        }

        if (triggerSlotIndex >= kSkillSlotCount || !slots[triggerSlotIndex].occupied) {
            return { false, "발동 젬 칸이 비어 있습니다.", std::nullopt };
        }
        auto& trigSlot = slots[triggerSlotIndex];
        const auto* trigDef = pack.FindGem(trigSlot.gem.gemId, generation);
        if (!trigDef || trigDef->kind != GemKind::Trigger) {
            return { false, "발동 젬이 아닌 칸입니다.", std::nullopt };
        }

        if (attackSlotIndex < 0) {
            trigSlot.linkedAttackSlot = -1;
            return { true, "공격 연결을 해제했습니다.", std::nullopt };
        }

        const auto atkIdx = static_cast<std::size_t>(attackSlotIndex);
        if (atkIdx >= kSkillSlotCount || atkIdx == triggerSlotIndex || !slots[atkIdx].occupied) {
            return { false, "연결할 공격 스킬 칸이 유효하지 않습니다.", std::nullopt };
        }
        if (!pack.CanTriggerLinkAttack(trigSlot.gem.gemId, slots[atkIdx].gem.gemId, generation)) {
            return { false, "이 발동 젬과 호환되지 않는 공격 스킬입니다.", std::nullopt };
        }

        // 결정 131: 공격 1칸에는 발동 젬 1개만 연결 허용
        for (std::size_t i = 0; i < kSkillSlotCount; ++i) {
            if (i != triggerSlotIndex && slots[i].occupied && slots[i].linkedAttackSlot == attackSlotIndex) {
                return { false, "해당 공격 칸에는 이미 다른 발동 젬이 연결되어 있습니다.", std::nullopt };
            }
        }

        trigSlot.linkedAttackSlot = attackSlotIndex;
        return { true, "발동 젬을 공격 칸에 연결했습니다.", std::nullopt };
    }

    Gen1JewellerResult ApplyGen1Jeweller(
        GemInstance& gem, const Gen1JewellerTarget& target, std::uint8_t targetSockets, bool dryRun) noexcept
    {
        if (targetSockets < 3 || targetSockets > kMaxGemSockets) {
            return Gen1JewellerResult::InvalidCurrency;
        }
        if (target.itemGranted) {
            return Gen1JewellerResult::ItemGranted;
        }
        if (target.insideMeta) {
            return Gen1JewellerResult::InsideMeta;
        }
        if (target.kind == GemKind::Support) {
            return Gen1JewellerResult::SupportGem;
        }
        if (target.kind == GemKind::Unknown) {
            return Gen1JewellerResult::UnknownGem;
        }
        if (gem.socketCount >= targetSockets) {
            return Gen1JewellerResult::AlreadyAtLeast;
        }
        if (!dryRun) {
            gem.socketCount = targetSockets;
        }
        return Gen1JewellerResult::Applied;
    }

    std::string_view Gen1JewellerResultText(Gen1JewellerResult result) noexcept
    {
        switch (result) {
        case Gen1JewellerResult::Applied:         return "젬의 보조 소켓을 늘렸습니다.";
        case Gen1JewellerResult::AlreadyAtLeast:  return "이미 이 오브가 만드는 소켓 수 이상인 젬입니다.";
        case Gen1JewellerResult::SupportGem:      return "보조 젬에는 쥬얼러 오브를 쓸 수 없습니다.";
        case Gen1JewellerResult::InsideMeta:      return "소켓에 담긴 스킬에는 쥬얼러 오브를 쓸 수 없습니다.";
        case Gen1JewellerResult::ItemGranted:     return "아이템이 주는 스킬은 소켓 수가 스킬 레벨로 정해집니다.";
        case Gen1JewellerResult::UnknownGem:      return "쥬얼러 오브를 쓸 수 있는 스킬 젬이 아닙니다.";
        case Gen1JewellerResult::InvalidCurrency: return "쥬얼러 오브가 아닙니다.";
        }
        return "쥬얼러 오브를 쓸 수 없습니다.";
    }
}
