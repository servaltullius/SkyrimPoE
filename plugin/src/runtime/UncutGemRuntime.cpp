#include "PCH.h"
#include "runtime/UncutGemRuntime.h"

#include "runtime/FormIds.h"
#include "runtime/GemInventory.h"
#include "runtime/ModState.h"
#include "runtime/SaveLoad.h"
#include "runtime/UniqueIdUtil.h"

#include "core/GemForms.h"

#include <algorithm>
#include <array>
#include <unordered_map>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        // 42폼의 MISC 포인터. 폼은 데이터 로드 뒤 바뀌지 않으므로 모두 찾았을 때만 한 번 만들어 둔다
        // (패널을 그릴 때마다 생성 표를 다시 해석하지 않게).
        [[nodiscard]] const std::array<RE::TESObjectMISC*, Core::kUncutGemSpecCount>& UncutFormTable()
        {
            static std::array<RE::TESObjectMISC*, Core::kUncutGemSpecCount> cached{};
            static bool complete = false;
            if (!complete) {
                const auto& specs = Core::AllUncutGemSpecs();
                bool all = true;
                for (std::size_t i = 0; i < specs.size(); ++i) {
                    const auto localId = Core::UncutGemLocalFormId(specs[i]);
                    cached[i] = localId ? FormIds::Lookup<RE::TESObjectMISC>(*localId) : nullptr;
                    all = all && cached[i] != nullptr;
                }
                complete = all;
            }
            return cached;
        }

        [[nodiscard]] RE::TESObjectMISC* UncutForm(Core::UncutGemSpec spec)
        {
            const auto& specs = Core::AllUncutGemSpecs();
            const auto it = std::ranges::find(specs, spec);
            return it == specs.end() ? nullptr : UncutFormTable()[static_cast<std::size_t>(it - specs.begin())];
        }

        [[nodiscard]] RE::TESObjectMISC* GemForm(std::string_view gemId)
        {
            const auto localId = Core::GemForms::ActiveForm(SaveLoad::WorldGemGeneration(), gemId);
            return localId ? FormIds::Lookup<RE::TESObjectMISC>(localId) : nullptr;
        }

        // 그 폼의 전체 수량(번호 붙은 것 포함). 플레이어 기본 컨테이너 수량 + 인벤토리 변경분.
        [[nodiscard]] std::int32_t CountAllItems(RE::TESObjectREFR* owner, RE::TESBoundObject* baseObj)
        {
            if (!owner || !baseObj) {
                return 0;
            }
            std::int32_t total = 0;
            if (const auto* baseForm = owner->GetBaseObject()) {
                if (const auto* container = baseForm->As<RE::TESContainer>()) {
                    total = container->GetObjectCount(baseObj);
                }
            }
            if (auto* changes = owner->GetInventoryChanges(true); changes && changes->entryList) {
                for (auto* entry : *changes->entryList) {
                    if (entry && entry->object == baseObj) {
                        total += entry->countDelta;
                        break;
                    }
                }
            }
            return std::max<std::int32_t>(0, total);
        }

        // 일반 젬과 미가공 젬의 "꺼낼 수 있는 수"와 "꺼내기"는 같은 규칙(UniqueIdUtil)을 쓴다.
        // 그래야 core의 수량 판정(꺼낸 뒤 1 줄었는가)이 실제 제거와 어긋나지 않는다.
        class PlayerUncutGemAdapter final : public Core::IUncutGemInventoryAdapter
        {
        public:
            explicit PlayerUncutGemAdapter(RE::PlayerCharacter* player) noexcept
                : player_(player)
            {
            }

            std::int32_t CountUncutGem(Core::UncutGemSpec uncut) const override
            {
                return UniqueIdUtil::CountRemovablePlainItems(player_, UncutForm(uncut));
            }

            std::int32_t CountGemForm(std::string_view gemId) const override
            {
                return CountAllItems(player_, GemForm(gemId));
            }

            std::int32_t CountPlainGem(std::string_view gemId) const override
            {
                return UniqueIdUtil::CountRemovablePlainItems(player_, GemForm(gemId));
            }

            void RemoveUncutGem(Core::UncutGemSpec uncut) override
            {
                if (auto* form = UncutForm(uncut)) {
                    (void)UniqueIdUtil::RemovePlainItem(player_, form, 1);
                }
            }

            void AddUncutGem(Core::UncutGemSpec uncut) override
            {
                if (auto* form = UncutForm(uncut); form && player_) {
                    player_->AddObjectToContainer(form, nullptr, 1, nullptr);
                }
            }

            void RemovePlainGem(std::string_view gemId) override
            {
                if (auto* form = GemForm(gemId)) {
                    (void)UniqueIdUtil::RemovePlainItem(player_, form, 1);
                }
            }

            void AddPlainGem(std::string_view gemId) override
            {
                if (auto* form = GemForm(gemId); form && player_) {
                    player_->AddObjectToContainer(form, nullptr, 1, nullptr);
                }
            }

            void AddTrackedGem(Core::GemInstance gem) override
            {
                (void)GemInventory::ReturnGemToPlayerInventory(player_, std::move(gem));
            }

            std::optional<Core::GemInstance> FindTrackedGem(const Core::InventoryItemKey& key) const override
            {
                return GemInventory::PeekPlayerTrackedGem(player_, key);
            }

            std::optional<Core::InventoryItemKey> FindTrackedKeyByInstanceId(std::uint64_t instanceId) const override
            {
                return GemInventory::FindPlayerTrackedKeyByInstanceId(player_, instanceId);
            }

            void SetTrackedGemLevel(const Core::InventoryItemKey& key, std::uint8_t newLevel) override
            {
                (void)GemInventory::SetPlayerTrackedGemLevel(player_, key, newLevel);
            }

        private:
            RE::PlayerCharacter* player_ = nullptr;
        };

        void LogFailure(std::string_view action, const Core::UncutGemTransactionResult& result)
        {
            const auto& d = result.diagnostics;
            if (d.rollbackFailed) {
                SKSE::log::error(
                    "UncutGemRuntime: {} rollback failed ({} -> {}): uncut {}->{}, target form {}->{}, refunded={}, {}",
                    action, d.uncutContentId, d.targetGemId, d.uncutBefore, d.uncutAfter,
                    d.targetFormBefore, d.targetFormAfter, d.uncutRefunded, d.detail);
            } else if (d.rollbackAttempted) {
                SKSE::log::warn(
                    "UncutGemRuntime: {} rolled back ({} -> {}): uncut {}->{}, target form {}->{}, refunded={}, {}",
                    action, d.uncutContentId, d.targetGemId, d.uncutBefore, d.uncutAfter,
                    d.targetFormBefore, d.targetFormAfter, d.uncutRefunded, d.detail);
            }
        }
    }

    std::vector<UncutGemStack> UncutGemRuntime::ListPlayerUncutGems(RE::PlayerCharacter* player)
    {
        std::vector<UncutGemStack> stacks;
        if (!player) {
            return stacks;
        }
        // 인벤토리를 한 번 훑어 가방에 있는 미가공 젬 폼만 골라 센다(없는 41폼마다 전체를 다시 훑지 않음).
        const auto& specs = Core::AllUncutGemSpecs();
        const auto& forms = UncutFormTable();
        std::unordered_map<const RE::TESBoundObject*, std::size_t> indexByForm;
        for (std::size_t i = 0; i < forms.size(); ++i) {
            if (forms[i]) {
                indexByForm.emplace(forms[i], i);
            }
        }
        std::vector<std::size_t> present;
        if (auto* changes = player->GetInventoryChanges(true); changes && changes->entryList) {
            for (auto* entry : *changes->entryList) {
                if (!entry || !entry->object) {
                    continue;
                }
                if (const auto it = indexByForm.find(entry->object); it != indexByForm.end()) {
                    present.push_back(it->second);
                }
            }
        }
        std::ranges::sort(present);
        for (const auto i : present) {
            auto* form = forms[i];
            const auto count = UniqueIdUtil::CountRemovablePlainItems(player, form);
            if (count <= 0) {
                continue;
            }
            const char* formName = form->GetName();
            stacks.push_back(UncutGemStack{
                specs[i],
                Core::FormatUncutContentId(specs[i]),
                formName && *formName ? std::string(formName) : Core::FormatUncutContentId(specs[i]),
                count });
        }
        return stacks;
    }

    std::int32_t UncutGemRuntime::GiveUncutGems(RE::PlayerCharacter* player, Core::UncutGemSpec spec, std::int32_t count)
    {
        auto* form = UncutForm(spec);
        if (!player || !form || count <= 0) {
            return 0;
        }
        const auto before = CountAllItems(player, form);
        player->AddObjectToContainer(form, nullptr, count, nullptr);
        return CountAllItems(player, form) - before;
    }

    Core::UncutGemEligibility UncutGemRuntime::CanLevelUp(
        RE::PlayerCharacter* player,
        const std::array<Core::SkillSlot, Core::kSkillSlotCount>& slots,
        Core::UncutGemSpec spec,
        const Core::GemUpgradeTarget& target,
        const Core::DataPack& pack)
    {
        const PlayerUncutGemAdapter adapter(player);
        return Core::UncutGems::CanLevelUpGem(slots, spec, target, pack, adapter);
    }

    Core::UncutGemTransactionResult UncutGemRuntime::Engrave(
        RE::PlayerCharacter* player, Core::UncutGemSpec spec, std::string_view gemId, const Core::DataPack& pack)
    {
        Core::UncutGemTransactionResult result;
        if (!player) {
            result.message = "지금은 변경할 수 없습니다.";
            return result;
        }
        if (SaveLoad::WorldGemGeneration() < 1 || !ModState::AllowsGameplay()) {
            result.message = "미가공 젬은 세대 1 세계에서 게임을 진행하는 중에만 쓸 수 있습니다.";
            return result;
        }
        SaveLoad::RunSerializedTransaction([&]() {
            PersistentState st = SaveLoad::GetStateCopy();
            PlayerUncutGemAdapter adapter(player);
            result = Core::UncutGems::Engrave(st.nextGemInstanceId, spec, gemId, pack, adapter);
            SaveLoad::UpdateState([&](PersistentState& cur) {
                cur.nextGemInstanceId = std::max(cur.nextGemInstanceId, st.nextGemInstanceId);
            });
        });
        if (!result.ok) {
            LogFailure("engrave", result);
        } else {
            SKSE::log::info("UncutGemRuntime: engraved {} with {} (level {}, tracked={}).",
                gemId, Core::FormatUncutContentId(spec), result.resultingLevel, result.createdTracked);
        }
        return result;
    }

    Core::UncutGemTransactionResult UncutGemRuntime::LevelUp(
        RE::PlayerCharacter* player, Core::UncutGemSpec spec, const Core::GemUpgradeTarget& target,
        const Core::DataPack& pack)
    {
        Core::UncutGemTransactionResult result;
        if (!player) {
            result.message = "지금은 변경할 수 없습니다.";
            return result;
        }
        if (SaveLoad::WorldGemGeneration() < 1 || !ModState::AllowsGameplay()) {
            result.message = "미가공 젬은 세대 1 세계에서 게임을 진행하는 중에만 쓸 수 있습니다.";
            return result;
        }
        SaveLoad::RunSerializedTransaction([&]() {
            PersistentState st = SaveLoad::GetStateCopy();
            PlayerUncutGemAdapter adapter(player);
            result = Core::UncutGems::LevelUp(st.slots, st.nextGemInstanceId, spec, target, pack, adapter);
            SaveLoad::UpdateState([&](PersistentState& cur) {
                if (result.ok) {
                    cur.slots = st.slots;
                }
                cur.nextGemInstanceId = std::max(cur.nextGemInstanceId, st.nextGemInstanceId);
            });
        });
        if (!result.ok) {
            LogFailure("level up", result);
        } else {
            SKSE::log::info("UncutGemRuntime: raised {} to level {} with {}.",
                result.diagnostics.targetGemId, result.resultingLevel, Core::FormatUncutContentId(spec));
        }
        return result;
    }
}
