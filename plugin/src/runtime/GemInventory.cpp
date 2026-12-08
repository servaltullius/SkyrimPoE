#include "PCH.h"
#include "runtime/GemInventory.h"
#include "runtime/GridProvider.h"
#include "runtime/ItemDisplayNameRuntime.h"
#include "runtime/FormIds.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModState.h"
#include "runtime/SaveLoad.h"
#include "runtime/UniqueIdUtil.h"
#include "core/SaveRecordFormat.h"
#include "core/WorldStampLink.h"

#include <algorithm>
#include <atomic>
#include <limits>
#include <unordered_map>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        // 세대 1 시작 지급 함수가 불린 횟수(시험 진단용: 정리 뒤 초기화가 다시 주지 않는지 본다).
        std::atomic<std::uint64_t> g_starterGrantCalls{ 0 };
    }

    namespace
    {
        namespace WorldStampLink = Core::WorldStampLink;

        // 검수 C2: UniqueIdUtil 공용 비중복 대역 사용(젬 바닥 스탬프 0x7F00..0xBFFF)
        constexpr std::uint16_t kInventoryUidMin = UniqueIdUtil::kInventoryUidMin;
        constexpr std::uint16_t kInventoryUidMax = UniqueIdUtil::kInventoryUidMax;
        constexpr std::uint16_t kWorldStampMin = UniqueIdUtil::kGemWorldStampMin;
        constexpr std::uint16_t kWorldStampMax = UniqueIdUtil::kGemWorldStampMax;
        constexpr WorldStampLink::StampBand kGemStampBand{ kWorldStampMin, kWorldStampMax };

        std::mutex g_mutex;
        std::vector<TrackedGemEntry> g_entries;
        std::uint16_t g_nextWorldStamp = kWorldStampMin;

        // kDataLoaded에 구축한 뒤 세이브 로드와 이벤트에서 읽기만 한다.
        using GemFormCache = std::unordered_map<RE::FormID, const Core::GemForms::GemForm*>;
        const GemFormCache* g_physicalForms = nullptr;

        Core::CommandQueue* g_queue = nullptr;
        // 결정 235: 가방에 젬이 들어올 때의 일반 젬 바꾸기 예약을, 대기 중인 것 하나로 합친다(여러 개를 한꺼번에 옮길 때).
        // 값은 대기 중인 예약의 큐 세대 + 1이고 0이면 대기 없음. 작업이 시작되면 지우므로 그 뒤의 유입은 다시 예약된다.
        // 로드로 큐 세대가 바뀌어 예약이 버려져도 새 세대의 예약은 막히지 않는다.
        std::atomic<std::uint64_t> g_orphanNormalizeQueuedFor{ 0 };
        bool g_installed = false;

        [[nodiscard]] const GemFormCache& BuildGemFormCache()
        {
            static const auto forms = [] {
                GemFormCache cache;
                for (const auto& entry : Core::GemForms::kPhysicalForms) {
                    if (auto* misc = FormIds::Lookup<RE::TESObjectMISC>(entry.localFormId); misc && misc->GetFormID() != 0) {
                        cache.emplace(misc->GetFormID(), &entry);
                    }
                }
                return cache;
            }();
            return forms;
        }

        [[nodiscard]] RE::FormID CachedFormIdForGem(std::uint32_t generation, std::string_view gemId) noexcept
        {
            const auto localId = Core::GemForms::RecoveryForm(generation, gemId);
            if (localId == 0 || !g_physicalForms) return 0;
            for (const auto& [fullId, entry] : *g_physicalForms) {
                if (entry->localFormId == localId) return fullId;
            }
            return 0;
        }

        [[nodiscard]] std::string_view GemIdForForm(RE::FormID fullFormId) noexcept
        {
            if (!g_physicalForms) return {};
            const auto it = g_physicalForms->find(fullFormId);
            if (it == g_physicalForms->end()) return {};
            return Core::GemForms::InventoryId(SaveLoad::WorldGemGeneration(), *it->second);
        }

        [[nodiscard]] RE::ExtraDataList* CreateGameExtraDataList()
        {
            return UniqueIdUtil::CreateGameExtraDataList();
        }

        // 공용 할당기 위임(엔진 + GemInventory + ItemTracker UID 모두 회피, 검수 C2·C-7: 고갈 시 0 반환)
        [[nodiscard]] std::uint16_t NextFreeInventoryUniqueId(RE::TESObjectREFR* owner)
        {
            return UniqueIdUtil::AllocateInventoryUniqueId(owner);
        }

        // g_mutex가 잡힌 상태에서 호출: 바닥 스탬프 대역([0x7F00, 0xBFFF])에서 미사용 번호를 할당한다(고갈 시 0).
        [[nodiscard]] std::uint16_t AllocateWorldStampLocked()
        {
            std::unordered_set<std::uint16_t> used;
            for (const auto& e : g_entries) {
                if (e.isWorld && kGemStampBand.Contains(e.key.uniqueId)) {
                    used.insert(e.key.uniqueId);
                }
            }
            const std::uint32_t span = static_cast<std::uint32_t>(kWorldStampMax - kWorldStampMin + 1);
            for (std::uint32_t offset = 0; offset < span; ++offset) {
                const auto candidate = static_cast<std::uint16_t>(
                    kWorldStampMin + ((static_cast<std::uint32_t>(g_nextWorldStamp - kWorldStampMin) + offset) % span));
                if (!used.contains(candidate)) {
                    g_nextWorldStamp = (candidate == kWorldStampMax)
                        ? kWorldStampMin
                        : static_cast<std::uint16_t>(candidate + 1);
                    return candidate;
                }
            }
            SKSE::log::error("GemInventory: world stamp range [0x{:04X}..0x{:04X}] exhausted; refusing duplicate stamp.",
                kWorldStampMin, kWorldStampMax);
            return 0;
        }

        [[nodiscard]] RE::ExtraDataList* FindExtraListByUniqueId(
            RE::TESObjectREFR* owner,
            RE::TESBoundObject* baseObj,
            const Core::InventoryItemKey& key)
        {
            if (!owner || !baseObj || !key.IsValid()) {
                return nullptr;
            }
            auto* changes = owner->GetInventoryChanges(true);
            if (!changes || !changes->entryList) {
                return nullptr;
            }
            for (auto* entry : *changes->entryList) {
                if (!entry || entry->object != baseObj || !entry->extraLists) {
                    continue;
                }
                for (auto* extra : *entry->extraLists) {
                    if (!extra) continue;
                    const auto* unique = extra->GetByType<RE::ExtraUniqueID>();
                    if (unique && unique->baseID == key.ownerFormId && unique->uniqueID == key.uniqueId) {
                        return extra;
                    }
                }
            }
            return nullptr;
        }

        [[nodiscard]] std::int32_t CountPlainItems(RE::TESObjectREFR* owner, RE::TESBoundObject* baseObj)
        {
            if (!owner || !baseObj) {
                return 0;
            }
            auto* changes = owner->GetInventoryChanges(true);
            if (!changes || !changes->entryList) {
                return 0;
            }
            for (auto* entry : *changes->entryList) {
                if (!entry || entry->object != baseObj) {
                    continue;
                }
                std::int32_t markedCount = 0;
                if (entry->extraLists) {
                    for (auto* extra : *entry->extraLists) {
                        if (extra && extra->HasType<RE::ExtraUniqueID>()) {
                            markedCount += extra->GetCount();
                        }
                    }
                }
                return entry->countDelta - markedCount;
            }
            return 0;
        }

        void RemoveUnnumberedGem(RE::PlayerCharacter* player, RE::TESObjectMISC* misc, std::int32_t unnumberedCount)
        {
            const auto total = player->GetItemCount(misc);
            if (total == unnumberedCount) {
                UniqueIdUtil::RemovePlainItem(player, misc, 1);
                return;
            }

            // In a mixed stack the shared helper can fall back to an untracked UID.
            auto* changes = player->GetInventoryChanges(true);
            if (!changes || !changes->entryList) return;
            for (auto* entry : *changes->entryList) {
                if (!entry || entry->object != misc || !entry->extraLists) continue;
                std::int32_t listed = 0;
                RE::ExtraDataList* unnumbered = nullptr;
                for (auto* extra : *entry->extraLists) {
                    if (!extra) continue;
                    listed += std::max<std::int32_t>(1, extra->GetCount());
                    if (!unnumbered && !extra->HasType<RE::ExtraUniqueID>() &&
                        !UniqueIdUtil::IsProtectedExtraList(extra)) {
                        unnumbered = extra;
                    }
                }
                if (listed < total) {
                    UniqueIdUtil::RemovePlainItem(player, misc, 1);
                } else if (unnumbered) {
                    player->RemoveItem(misc, 1, RE::ITEM_REMOVE_REASON::kRemove, unnumbered, nullptr);
                }
                return;
            }
        }

        // 결정 123 + C-1 보완 스탬프 재검증(뮤텍스 밖에서 호출):
        // 1) 장부에서 해당 인스턴스가 아직 (refFormId, stampUid) 바닥 상태인지 확인
        // 2) 바닥 참조가 살아 있고 실제 베이스가 expectedGemId와 일치하는지 확인
        // 3) 이미 다른 유효 스탬프를 단 참조는 덮어쓰지 않음(Codex A2·B2)
        // priorKey: 버린 이벤트의 직전 키(oldBaseID, oldUniqueID). 바닥 참조에 이미 붙은 번호가 이 키와 정확히 같을 때만
        // "이 물건 자신의 옛 스탬프"로 보고 바꿔 쓴다(Codex 교차 검토 2026-11-21 지적 1).
        bool TryStampDroppedWorldRef(
            RE::FormID refFormId,
            std::uint64_t instanceId,
            std::uint16_t stampUid,
            const std::string& expectedGemId,
            Core::InventoryItemKey priorKey,
            std::uint64_t generation)
        {
            if (refFormId == 0 || !kGemStampBand.Contains(stampUid) || expectedGemId.empty()) {
                return false;
            }
            bool named = false;
            {
                std::scoped_lock lock(g_mutex);
                bool stillExpected = false;
                for (const auto& entry : g_entries) {
                    if (entry.gem.instanceId == instanceId &&
                        WorldStampLink::MatchesWorldEntry(entry.key, entry.isWorld, refFormId, stampUid, kGemStampBand)) {
                        stillExpected = true;
                        named = !entry.appliedName.empty();
                        break;
                    }
                }
                if (!stillExpected) {
                    return true;  // 이미 주워졌거나 이동·소멸됨: 보완 예약 불필요
                }
            }

            auto* form = RE::TESForm::LookupByID(refFormId);
            auto* refr = form ? form->As<RE::TESObjectREFR>() : nullptr;
            if (!refr || refr->IsDeleted() || refr->IsDisabled()) {
                return false;
            }
            const auto* base = refr->GetBaseObject();
            if (!base || GemIdForForm(base->GetFormID()) != expectedGemId) {
                SKSE::log::warn("GemInventory: world ref {:08X} base mismatch for expected gem '{}'; skipping stamp {:04X}.",
                    refFormId, expectedGemId, stampUid);
                return true;  // 잘못된 참조에 덮어쓰지 않고 종료
            }

            if (auto* existing = refr->extraList.GetByType<RE::ExtraUniqueID>()) {
                if (existing->uniqueID != 0 && !(existing->baseID == refFormId && existing->uniqueID == stampUid)) {
                    // 자동 시험(2026-11-21) 실측: 같은 물건을 다시 버리면 엔진이 바닥 참조 FormID를 다시 쓰고 그 위에 이 젬의
                    // 예전 스탬프를 남긴다(직전 키였던 경우와, 이미 플레이어 키로 이어진 뒤인데도 그 전 스탬프가 남은 경우 모두 관측).
                    // 바꿔 쓰는 것은 다음 둘 중 하나일 때뿐이고, 그 밖의 번호(다른 모드·다른 참조·다른 추적 젬)는 거부한다.
                    //  - 이번 버리기 이벤트의 직전 키(priorKey)와 같다.
                    //  - 같은 참조(baseID == refFormId)에 붙은 젬 스탬프 대역 번호이고, 장부의 다른 젬이 그 키를 쓰지 않는다.
                    const Core::InventoryItemKey existingKey{ existing->baseID, existing->uniqueID };
                    bool ownStale = priorKey.IsValid() && existingKey == priorKey;
                    if (!ownStale && existing->baseID == refFormId && kGemStampBand.Contains(existing->uniqueID)) {
                        std::scoped_lock lock(g_mutex);
                        ownStale = std::none_of(g_entries.begin(), g_entries.end(), [&](const TrackedGemEntry& e) {
                            return e.gem.instanceId != instanceId && e.key == existingKey;
                        });
                    }
                    if (!ownStale) {
                        SKSE::log::warn("GemInventory: world ref {:08X} already carries foreign key {:08X}:{:04X}; refusing overwrite with {:04X}.",
                            refFormId, existing->baseID, existing->uniqueID, stampUid);
                        return true;
                    }
                    SKSE::log::info("GemInventory: replacing this gem's previous stamp {:08X}:{:04X} on world ref {:08X} with {:04X}.",
                        existing->baseID, existing->uniqueID, refFormId, stampUid);
                }
                existing->baseID = refFormId;
                existing->uniqueID = stampUid;
            } else {
                refr->extraList.Add(new RE::ExtraUniqueID(refFormId, stampUid));
            }
            if (named && g_queue) {
                ItemDisplayNameRuntime::ScheduleDroppedName(*g_queue, generation, ItemDisplayNameRuntime::Kind::Gem,
                    { refFormId, stampUid });
            }
            return true;
        }

        // 주 갱신 스레드 전용(계약: g_txMutex 미보유 상태에서만 호출, 결정 59·123·C-1):
        // owner 인벤토리에서 (바닥 참조, 스탬프) 묶음이 정확히 일치하고 젬 종류도 같은 추적 젬을 찾아
        // SaveLoad::RunSerializedTransaction 안에서 owner의 새 인벤토리 번호로 다시 잇는다.
        // 잠금 순서: g_txMutex → 후보 수집(g_mutex) → 묶음 탐색·번호 할당(g_mutex 밖) → 키 커밋(g_mutex) → 묶음 고쳐 쓰기(g_mutex 밖).
        std::size_t RelinkPickedUpGemsIn(
            RE::TESObjectREFR* owner,
            std::uint16_t onlyStamp,
            bool postLoadOwnerNormalized = false)
        {
            if (!owner) {
                return 0;
            }
            const RE::FormID ownerId = owner->GetFormID();
            if (ownerId == 0) {
                return 0;
            }

            // 빠른 탈출: 대상 바닥 후보가 전혀 없으면 g_txMutex 및 인벤토리 스캔을 생략한다.
            {
                std::scoped_lock lock(g_mutex);
                bool hasCandidate = false;
                for (const auto& e : g_entries) {
                    if (e.isWorld && e.key.IsValid() && kGemStampBand.Contains(e.key.uniqueId) &&
                        (onlyStamp == 0 || e.key.uniqueId == onlyStamp)) {
                        hasCandidate = true;
                        break;
                    }
                }
                if (!hasCandidate) {
                    return 0;
                }
            }

            std::size_t linked = 0;
            SaveLoad::RunSerializedTransaction([&]() {
                std::vector<WorldStampLink::WorldLinkCandidate> candidates;
                std::vector<Core::InventoryItemKey> heldKeys;  // 재검수 R-4: 이 소유자의 인벤토리 항목이 이미 쓰는 키
                {
                    std::scoped_lock lock(g_mutex);
                    for (const auto& e : g_entries) {
                        if (e.isWorld && e.key.IsValid() && kGemStampBand.Contains(e.key.uniqueId) &&
                            (onlyStamp == 0 || e.key.uniqueId == onlyStamp)) {
                            candidates.push_back(WorldStampLink::WorldLinkCandidate{ e.gem.instanceId, e.key, e.gem.gemId });
                        } else if (!e.isWorld && e.key.ownerFormId == ownerId) {
                            heldKeys.push_back(e.key);
                        }
                    }
                }
                if (candidates.empty()) {
                    return;
                }

                auto* changes = owner->GetInventoryChanges(true);
                if (!changes || !changes->entryList) {
                    return;
                }

                std::vector<RE::ExtraDataList*> extraPtrs;
                std::vector<WorldStampLink::ObservedInventoryExtra> observed;
                for (auto* entry : *changes->entryList) {
                    if (!entry || !entry->object || !entry->extraLists) {
                        continue;
                    }
                    const auto gemId = GemIdForForm(entry->object->GetFormID());
                    if (gemId.empty()) {
                        continue;
                    }
                    for (auto* extra : *entry->extraLists) {
                        if (!extra) {
                            continue;
                        }
                        const auto* unique = extra->GetByType<RE::ExtraUniqueID>();
                        if (!unique) {
                            continue;
                        }
                        const std::size_t idx = extraPtrs.size();
                        extraPtrs.push_back(extra);
                        observed.push_back(WorldStampLink::ObservedInventoryExtra{
                            idx,
                            Core::InventoryItemKey{ unique->baseID, unique->uniqueID },
                            std::string(gemId),
                            extra->GetCount()
                        });
                    }
                }

                const auto plan = WorldStampLink::PlanRelinks(
                    candidates, observed, kGemStampBand, postLoadOwnerNormalized ? ownerId : 0u, heldKeys);
                for (const std::size_t idx : plan.heldCountGtOne) {
                    const auto& obs = observed[idx];
                    SKSE::log::warn("GemInventory: holding relink for gem '{}' {:08X}:{:04X} because extra count is {} (> 1).",
                        obs.kindId, obs.extraKey.ownerFormId, obs.extraKey.uniqueId, obs.count);
                }
                for (const std::size_t idx : plan.heldAmbiguous) {
                    const auto& obs = observed[idx];
                    SKSE::log::warn("GemInventory: holding relink for gem '{}' {:08X}:{:04X} due to duplicate/ambiguous matches.",
                        obs.kindId, obs.extraKey.ownerFormId, obs.extraKey.uniqueId);
                }

                // 재검수 R-5: 적용 순서는 WorldStampLink::ExecuteRelinks 한곳에 두고(단위 테스트도 같은 함수를 씀),
                // 여기서는 엔진 묶음과 젬 장부 접근만 제공한다.
                class GemRelinkExecutor final : public WorldStampLink::IRelinkExecutor
                {
                public:
                    GemRelinkExecutor(RE::TESObjectREFR* a_owner, std::vector<RE::ExtraDataList*>& a_extras) :
                        owner_(a_owner), extras_(a_extras)
                    {}

                    std::optional<Core::InventoryItemKey> ReadExtraKey(std::size_t i) override
                    {
                        auto* extra = (i < extras_.size()) ? extras_[i] : nullptr;
                        const auto* unique = extra ? extra->GetByType<RE::ExtraUniqueID>() : nullptr;
                        if (!unique) {
                            return std::nullopt;
                        }
                        return Core::InventoryItemKey{ unique->baseID, unique->uniqueID };
                    }
                    std::int32_t ExtraCount(std::size_t i) override
                    {
                        auto* extra = (i < extras_.size()) ? extras_[i] : nullptr;
                        return extra ? extra->GetCount() : 0;
                    }
                    std::uint16_t AllocateInventoryUid() override { return NextFreeInventoryUniqueId(owner_); }
                    bool CommitLedger(const WorldStampLink::PlannedRelink& p, const Core::InventoryItemKey& newKey) override
                    {
                        std::scoped_lock lock(g_mutex);
                        for (auto& e : g_entries) {
                            if (e.gem.instanceId == p.instanceId) {
                                return WorldStampLink::CommitRelink(e.key, e.isWorld, p.worldKey, newKey);
                            }
                        }
                        return false;
                    }
                    void RevertLedger(const WorldStampLink::PlannedRelink& p, const Core::InventoryItemKey& newKey) override
                    {
                        std::scoped_lock lock(g_mutex);
                        for (auto& e : g_entries) {
                            if (e.gem.instanceId == p.instanceId && !e.isWorld && e.key == newKey) {
                                e.key = p.worldKey;
                                e.isWorld = true;
                                break;
                            }
                        }
                    }
                    bool WriteExtraKey(std::size_t i, const Core::InventoryItemKey& expectedKey,
                        const Core::InventoryItemKey& newKey) override
                    {
                        auto* extra = (i < extras_.size()) ? extras_[i] : nullptr;
                        auto* unique = extra ? extra->GetByType<RE::ExtraUniqueID>() : nullptr;
                        if (!unique || unique->baseID != expectedKey.ownerFormId || unique->uniqueID != expectedKey.uniqueId) {
                            return false;
                        }
                        unique->baseID = newKey.ownerFormId;
                        unique->uniqueID = newKey.uniqueId;
                        return true;
                    }
                    void OnAllocateFailed(const WorldStampLink::PlannedRelink& p) override
                    {
                        SKSE::log::error("GemInventory: unable to allocate inventory UID while relinking gem instance {}.", p.instanceId);
                    }
                    void OnExtraChangedBeforeRewrite(const WorldStampLink::PlannedRelink& p) override
                    {
                        SKSE::log::warn("GemInventory: extra key changed before rewrite for gem instance {}; reverted ledger key.",
                            p.instanceId);
                    }
                    void OnLinked(const WorldStampLink::PlannedRelink& p, const Core::InventoryItemKey& newKey) override
                    {
                        const auto* player = RE::PlayerCharacter::GetSingleton();
                        if (g_queue && player && newKey.ownerFormId == player->GetFormID()) {
                            const auto entry = GemInventory::FindTrackedGemNameEntry(newKey);
                            if (entry && entry->appliedName.empty()) {
                                ItemDisplayNameRuntime::Schedule(*g_queue, g_queue->CurrentGeneration(Core::CommandQueue::Kind::Tracking),
                                    ItemDisplayNameRuntime::Kind::Gem, newKey);
                            }
                        }
                        // 재검수 R-4: 정확 대조(바닥 참조:스탬프)인지 로드 직후 소유자 정규화 대조인지 남긴다.
                        // 젬의 정규화는 2026-11-21 자동 시험(G2)에서 owner-normalized로 확인됐다. 아이템은 exact만 관측됐다.
                        SKSE::log::info("GemInventory: relinked picked-up gem instance {} {:08X}:{:04X} -> {:08X}:{:04X} (match={}, observed {:08X}:{:04X}).",
                            p.instanceId, p.worldKey.ownerFormId, p.worldKey.uniqueId, newKey.ownerFormId, newKey.uniqueId,
                            p.observedExtraKey == p.worldKey ? "exact" : "owner-normalized",
                            p.observedExtraKey.ownerFormId, p.observedExtraKey.uniqueId);
                    }

                private:
                    RE::TESObjectREFR* owner_;
                    std::vector<RE::ExtraDataList*>& extras_;
                };
                GemRelinkExecutor exec(owner, extraPtrs);
                linked = WorldStampLink::ExecuteRelinks(plan, ownerId, exec);
            });

            return linked;
        }

        // 주 갱신 스레드: 컨테이너 변경 이벤트로 예약된 줍기 1건을 잇는다(결정 123).
        void RelinkPickedUpGemOnMainUpdate(RE::FormID newOwnerFormId, std::uint16_t stamp)
        {
            auto* ownerForm = RE::TESForm::LookupByID(newOwnerFormId);
            auto* newOwner = ownerForm ? ownerForm->As<RE::TESObjectREFR>() : nullptr;
            if (newOwner && RelinkPickedUpGemsIn(newOwner, stamp) > 0) {
                return;
            }

            bool stillWorld = false;
            {
                std::scoped_lock lock(g_mutex);
                for (const auto& e : g_entries) {
                    if (e.isWorld && e.key.uniqueId == stamp) {
                        stillWorld = true;
                        break;
                    }
                }
            }
            if (stillWorld) {
                SKSE::log::warn(
                    "GemInventory: picked-up gem stamp {:04X} not relinked in container {:08X}{}; "
                    "will retry on next player inventory scan or load.",
                    stamp, newOwnerFormId, newOwner ? "" : " (reference unavailable)");
            }
        }

        class UniqueIdEventSink final : public RE::BSTEventSink<RE::TESUniqueIDChangeEvent>
        {
        public:
            static UniqueIdEventSink& Get()
            {
                static UniqueIdEventSink instance;
                return instance;
            }

            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESUniqueIDChangeEvent* event,
                RE::BSTEventSource<RE::TESUniqueIDChangeEvent>*) override
            {
                const auto generation = g_queue ? g_queue->CurrentGeneration(Core::CommandQueue::Kind::Tracking) : 0;
                // 무효한 이전 키(0:0)는 추적 대상이 아니므로 즉시 무시해 무관한 아이템 탈취를 막는다.
                if (!ModState::AllowsGameplay() || !event || event->oldBaseID == 0 || event->oldUniqueID == 0) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                // 소유자 없이 UID만 있는 비정상 이벤트는 무시한다.
                if (event->newBaseID == 0 && event->newUniqueID != 0) {
                    return RE::BSEventNotifyControl::kContinue;
                }

                std::uint64_t droppedInstanceId = 0;
                RE::FormID droppedRefId = 0;
                std::uint16_t stampUid = 0;
                std::string droppedGemId;
                Core::InventoryItemKey nameKey;
                const auto* player = RE::PlayerCharacter::GetSingleton();
                const auto playerId = player ? player->GetFormID() : 0;
                const Core::InventoryItemKey priorKey{ event->oldBaseID, event->oldUniqueID };

                {
                    std::scoped_lock lock(g_mutex);
                    if (g_queue && generation != g_queue->CurrentGeneration(Core::CommandQueue::Kind::Tracking)) {
                        return RE::BSEventNotifyControl::kContinue;
                    }
                    for (auto it = g_entries.begin(); it != g_entries.end(); ++it) {
                        if (it->key.ownerFormId == event->oldBaseID &&
                            it->key.uniqueId == event->oldUniqueID) {
                            // C-35: event->objectID가 채워져 있고 베이스 캐시가 있으면 일치하는 젬만 처리(엔진 조회 없음)
                            if (event->objectID != 0 && it->baseFormId != 0 && it->baseFormId != event->objectID) {
                                continue;
                            }
                            // 아이템 소멸/삭제(newBaseID == 0 && newUniqueID == 0) 시 좀비 엔트리를 남기지 않고 제거한다.
                            if (event->newBaseID == 0 && event->newUniqueID == 0) {
                                g_entries.erase(it);
                                return RE::BSEventNotifyControl::kContinue;
                            }

                            if (WorldStampLink::NeedsWorldStamp(event->newBaseID, event->newUniqueID)) {
                                // C-1 §2.2: 직전 키가 바닥 키였어도(다시 잇기 전 재드랍) 새 스탬프를 즉시 할당·선기록한다.
                                stampUid = AllocateWorldStampLocked();
                                it->key.ownerFormId = event->newBaseID;
                                it->key.uniqueId = stampUid;
                                it->isWorld = true;
                                if (stampUid != 0) {
                                    droppedInstanceId = it->gem.instanceId;
                                    droppedRefId = event->newBaseID;
                                    droppedGemId = it->gem.gemId;
                                }
                            } else {
                                it->key.ownerFormId = event->newBaseID;
                                it->key.uniqueId = event->newUniqueID;
                                it->isWorld = false;
                                if (event->newBaseID == playerId && it->appliedName.empty()) nameKey = it->key;
                            }
                            break;
                        }
                    }
                }

                // 결정 123: 버릴 때 바닥 참조 번호 남기기는 결정 119의 예외로 이벤트 안에서(뮤텍스 해제 후) 즉시 수행한다.
                // 참조가 아직 조회되지 않을 때만 주 갱신 큐로 1회 보완을 예약한다.
                if (droppedInstanceId != 0 && droppedRefId != 0 && stampUid != 0) {
                    if (!TryStampDroppedWorldRef(droppedRefId, droppedInstanceId, stampUid, droppedGemId, priorKey, generation) && g_queue) {
                        g_queue->EnqueueForGeneration(generation, Core::CommandQueue::Kind::Tracking, [droppedRefId, droppedInstanceId, stampUid, droppedGemId, priorKey, generation]() {
                            (void)TryStampDroppedWorldRef(droppedRefId, droppedInstanceId, stampUid, droppedGemId, priorKey, generation);
                        });
                    }
                }

                if (g_queue && nameKey.IsValid()) {
                    ItemDisplayNameRuntime::Schedule(*g_queue, generation, ItemDisplayNameRuntime::Kind::Gem, nameKey);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            UniqueIdEventSink() = default;
        };

        // 결정 235: 세대 1 이상에서 번호 붙은 젬이 플레이어 가방에 들어오면 주 갱신에서 고아 번호를 일반 젬으로 바꾼다.
        // 다시 잇기 예약보다 뒤에 넣어(같은 큐, 들어간 순서대로 실행) 세대 1 추적 젬이 먼저 장부에 이어지게 한다.
        void ScheduleOrphanNormalization(std::uint64_t generation)
        {
            const std::uint64_t marker = generation + 1;
            if (!g_queue || g_orphanNormalizeQueuedFor.exchange(marker, std::memory_order_acq_rel) == marker) {
                return;
            }
            try {
                g_queue->EnqueueForGeneration(generation, Core::CommandQueue::Kind::Tracking, [marker]() {
                    auto expected = marker;
                    (void)g_orphanNormalizeQueuedFor.compare_exchange_strong(expected, 0, std::memory_order_acq_rel);
                    (void)GemInventory::NormalizeOrphanGems(RE::PlayerCharacter::GetSingleton());
                });
            } catch (...) {
                // 넣지 못했으면 표식을 지워 다음 유입이 다시 예약하게 한다.
                auto expected = marker;
                (void)g_orphanNormalizeQueuedFor.compare_exchange_strong(expected, 0, std::memory_order_acq_rel);
            }
        }

        // 결정 59·123·C-1: 바닥에서 주운 스탬프 젬을 감지해 다시 잇기를 주 갱신 큐로 예약한다.
        class ContainerChangedEventSink final : public RE::BSTEventSink<RE::TESContainerChangedEvent>
        {
        public:
            static ContainerChangedEventSink& Get()
            {
                static ContainerChangedEventSink instance;
                return instance;
            }

            RE::BSEventNotifyControl ProcessEvent(
                const RE::TESContainerChangedEvent* event,
                RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
            {
                const auto generation = g_queue ? g_queue->CurrentGeneration(Core::CommandQueue::Kind::Tracking) : 0;
                if (!ModState::AllowsGameplay() || !event || !g_queue) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const auto gemId = GemIdForForm(event->baseObj);
                if (gemId.empty()) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                // 결정 235: 세대 1 이상에서 젬이 플레이어 가방에 들어오면 고아 번호 검사를 예약한다. 이벤트의 고유 ID 칸이 0이어도
                // 실물에는 번호가 붙어 있을 수 있어(프로토타입 5 관찰) 칸 값으로 거르지 않는다. 이벤트 스레드에서는 플레이어
                // 객체를 건드리지 않고 고정 참조 ID와만 비교한다.
                const bool numberedIntoPlayer = event->newContainer == Core::SaveRecord::kPlayerRefFormId &&
                    event->itemCount > 0 && SaveLoad::WorldGemGeneration() >= 1;
                if (!WorldStampLink::IsStampedWorldPickup(
                        event->oldContainer, event->newContainer, event->uniqueID, event->itemCount, kGemStampBand)) {
                    if (numberedIntoPlayer) {
                        ScheduleOrphanNormalization(generation);
                    }
                    return RE::BSEventNotifyControl::kContinue;
                }

                bool tracked = false;
                {
                    std::scoped_lock lock(g_mutex);
                    for (const auto& e : g_entries) {
                        if (WorldStampLink::MatchesPickupEvent(
                                e.key, e.isWorld, e.gem.gemId, event->uniqueID, gemId, kGemStampBand)) {
                            tracked = true;
                            break;
                        }
                    }
                }
                if (tracked) {
                    const RE::FormID newOwner = event->newContainer;
                    const std::uint16_t stamp = event->uniqueID;
                    g_queue->EnqueueForGeneration(generation, Core::CommandQueue::Kind::Tracking, [newOwner, stamp]() {
                        RelinkPickedUpGemOnMainUpdate(newOwner, stamp);
                    });
                }
                if (numberedIntoPlayer) {
                    ScheduleOrphanNormalization(generation);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            ContainerChangedEventSink() = default;
        };
    }

    bool GemInventory::Install(Core::CommandQueue* queue)
    {
        if (g_installed) {
            return true;
        }
        g_queue = queue;
        g_physicalForms = &BuildGemFormCache();

        auto* holder = RE::ScriptEventSourceHolder::GetSingleton();
        if (!holder) {
            SKSE::log::error("GemInventory: ScriptEventSourceHolder unavailable.");
            return false;
        }
        holder->AddEventSink<RE::TESUniqueIDChangeEvent>(&UniqueIdEventSink::Get());
        holder->AddEventSink<RE::TESContainerChangedEvent>(&ContainerChangedEventSink::Get());
        UniqueIdUtil::RegisterUsedInventoryUidCollector([](std::unordered_set<std::uint16_t>& used) {
            std::scoped_lock lock(g_mutex);
            for (const auto& e : g_entries) {
                if (!e.isWorld && e.key.uniqueId >= kInventoryUidMin && e.key.uniqueId <= kInventoryUidMax) {
                    used.insert(e.key.uniqueId);
                }
            }
        });
        UniqueIdUtil::RegisterTrackedKeyChecker([](RE::FormID ownerId, std::uint16_t uid) {
            std::scoped_lock lock(g_mutex);
            for (const auto& e : g_entries) {
                if (e.key.ownerFormId == ownerId && e.key.uniqueId == uid) {
                    return true;
                }
            }
            return false;
        });
        g_installed = true;
        SKSE::log::info("GemInventory: TESUniqueIDChangeEvent + TESContainerChangedEvent sinks registered (cached {} gem forms).",
            g_physicalForms->size());
        return true;
    }

    std::uint64_t GemInventory::StarterGrantCallCount() noexcept
    {
        return g_starterGrantCalls.load(std::memory_order_relaxed);
    }

    std::size_t GemInventory::GiveStarterGems(RE::PlayerCharacter* player)
    {
        if (!player) {
            return 0;
        }
        std::size_t added = 0;
        const auto forms = Core::GemForms::StarterForms(SaveLoad::WorldGemGeneration());
        for (const auto& entry : forms) {
            auto* misc = FormIds::Lookup<RE::TESObjectMISC>(entry.localFormId);
            if (!misc) {
                SKSE::log::warn("GemInventory: starter gem form '{}' (0x{:06X}) missing from {}.",
                    entry.gemId, entry.localFormId, FormIds::kPluginName);
                continue;
            }
            player->AddObjectToContainer(misc, nullptr, 1, nullptr);
            ++added;
        }
        SKSE::log::info("GemInventory: gave {}/{} starter gems to player.", added, forms.size());
        return added;
    }

    std::size_t GemInventory::GiveStage5StarterGems(RE::PlayerCharacter* player)
    {
        if (!player) {
            return 0;
        }
        std::size_t added = 0;
        const auto forms = Core::GemForms::StarterForms(SaveLoad::WorldGemGeneration(), true);
        for (const auto& entry : forms) {
            auto* misc = FormIds::Lookup<RE::TESObjectMISC>(entry.localFormId);
            if (!misc) {
                SKSE::log::warn("GemInventory: stage5 gem form '{}' (0x{:06X}) missing from {}.",
                    entry.gemId, entry.localFormId, FormIds::kPluginName);
                continue;
            }
            player->AddObjectToContainer(misc, nullptr, 1, nullptr);
            ++added;
        }
        SKSE::log::info("GemInventory: gave {}/{} stage5 starter gems to player.", added, forms.size());
        return added;
    }

    Core::GemForms::StarterGrantReport GemInventory::GrantGenerationOneStarter(
        RE::PlayerCharacter* player,
        std::uint32_t generation,
        bool giveStarterGemsConfig,
        std::vector<std::string>& grantedIds)
    {
        g_starterGrantCalls.fetch_add(1, std::memory_order_relaxed);
        using Core::GemForms::StarterGrantStatus;
        const auto readyItems = Core::GemForms::ReadyStarterContent(generation);
        auto report = Core::GemForms::ApplyStarterGrant(
            generation,
            readyItems,
            giveStarterGemsConfig,
            grantedIds,
            [player, generation](const Core::GemForms::StarterContentItem& item) -> std::optional<std::int32_t> {
                if (!player) {
                    SKSE::log::warn("GemInventory: 플레이어 참조가 없어 세대 {} 시작 젬 '{}'을(를) 지급하지 못했습니다.",
                        generation, item.contentId);
                    return std::nullopt;
                }
                auto* misc = FormIds::Lookup<RE::TESObjectMISC>(item.localFormId);
                if (!misc) {
                    SKSE::log::warn("GemInventory: {}에서 세대 {} 시작 젬 '{}' (0x{:06X}) 폼을 찾지 못했습니다.",
                        FormIds::kPluginName, generation, item.contentId, item.localFormId);
                    return std::nullopt;
                }
                try {
                    const auto before = player->GetItemCount(misc);
                    player->AddObjectToContainer(misc, nullptr, 1, nullptr);
                    const auto after = player->GetItemCount(misc);
                    const auto delta64 = static_cast<std::int64_t>(after) - static_cast<std::int64_t>(before);
                    if (delta64 != 1) {
                        SKSE::log::warn(
                            "GemInventory: 세대 {} 시작 젬 '{}' (0x{:06X}) 지급 후 수량 증분이 1이 아닙니다(전={}, 후={}, 증분={}). {}",
                            generation, item.contentId, item.localFormId, before, after, delta64,
                            delta64 >= 1 ? "들어갔으므로 기록합니다." : "기록하지 않습니다.");
                    }
                    const auto clamped = std::clamp<std::int64_t>(
                        delta64,
                        std::numeric_limits<std::int32_t>::min(),
                        std::numeric_limits<std::int32_t>::max());
                    return static_cast<std::int32_t>(clamped);
                } catch (...) {
                    SKSE::log::warn("GemInventory: 세대 {} 시작 젬 '{}' (0x{:06X}) 지급 중 예외가 발생했습니다. 기록하지 않습니다.",
                        generation, item.contentId, item.localFormId);
                    return std::nullopt;
                }
            });

        if (report.entries.empty()) {
            return report;
        }

        const auto joinByStatus = [&report](StarterGrantStatus status) {
            std::string out;
            for (const auto& entry : report.entries) {
                if (entry.status != status) {
                    continue;
                }
                if (!out.empty()) {
                    out += ", ";
                }
                out += entry.contentId;
            }
            return out;
        };

        if (!giveStarterGemsConfig) {
            SKSE::log::info("GemInventory: 세대 {} 시작 젬 지급을 설정(GiveStarterGems=false)으로 건너뛰었습니다(대상 {}개: [{}]).",
                generation, report.DisabledCount(), joinByStatus(StarterGrantStatus::DisabledByConfig));
            return report;
        }

        const auto grantedCount = report.GrantedCount();
        const auto failedCount = report.FailedCount();
        if (failedCount > 0) {
            SKSE::log::warn("GemInventory: 세대 {} 시작 젬 지급 일부 실패 — 지급 {}개 [{}], 실패 {}개 [{}].",
                generation,
                grantedCount, joinByStatus(StarterGrantStatus::Granted),
                failedCount, joinByStatus(StarterGrantStatus::Failed));
        } else {
            SKSE::log::info("GemInventory: 세대 {} 시작 젬 지급 완료 — {}개 [{}].",
                generation, grantedCount, joinByStatus(StarterGrantStatus::Granted));
        }
        return report;
    }

    std::size_t GemInventory::RelinkPickedUpGems(RE::TESObjectREFR* owner, bool postLoadOwnerNormalized)
    {
        return RelinkPickedUpGemsIn(owner, 0, postLoadOwnerNormalized);
    }

    PlayerGemInventorySnapshot GemInventory::ListPlayerGems(RE::PlayerCharacter* player)
    {
        PlayerGemInventorySnapshot snap;
        if (!player) {
            return snap;
        }
        const auto playerId = player->GetFormID();

        const auto gemGeneration = SaveLoad::WorldGemGeneration();
        // 1. 플레이어 인벤토리에 실제로 존재하는 추적 데이터 젬 수집
        std::vector<TrackedGemEntry> candidates;
        {
            std::scoped_lock lock(g_mutex);
            for (const auto& entry : g_entries) {
                if (!entry.isWorld && entry.key.ownerFormId == playerId && entry.key.IsValid()) {
                    candidates.push_back(entry);
                }
            }
        }
        for (auto& cand : candidates) {
            const auto localId = Core::GemForms::RecoveryForm(gemGeneration, cand.gem.gemId);
            auto* misc = localId ? FormIds::Lookup<RE::TESObjectMISC>(localId) : nullptr;
            if (misc && FindExtraListByUniqueId(player, misc, cand.key) != nullptr) {
                snap.trackedGems.push_back(std::move(cand));
            }
        }

        // 2. 순정 젬(ExtraUniqueID 없는 겹침 아이템) 수량 집계
        for (const auto& entry : Core::GemForms::kPhysicalForms) {
            const auto id = Core::GemForms::InventoryId(gemGeneration, entry);
            if (id.empty()) continue;
            auto* misc = FormIds::Lookup<RE::TESObjectMISC>(entry.localFormId);
            if (!misc) {
                continue;
            }
            const auto count = CountPlainItems(player, misc);
            if (count > 0) {
                snap.plainStacks.push_back(PlayerGemInventorySnapshot::PlainStack{
                    std::string(id),
                    count
                });
            }
        }
        return snap;
    }

    std::size_t GemInventory::NormalizeOrphanGems(RE::PlayerCharacter* player)
    {
        const auto generation = SaveLoad::WorldGemGeneration();
        // 예약 뒤 같은 큐 세대 안에서 보존 모드나 안전 제거 정리로 바뀌었으면 가방을 건드리지 않는다.
        if (!player || generation < 1 || !ModState::AllowsGameplay() || MapDeviceRuntime::IsUninstallCleanupActive()) {
            return 0;
        }
        auto* changes = player->GetInventoryChanges(true);
        if (!changes || !changes->entryList) {
            return 0;
        }

        struct NumberedStack
        {
            RE::TESBoundObject* object = nullptr;
            Core::InventoryItemKey key;
        };
        std::vector<NumberedStack> stacks;
        std::vector<WorldStampLink::ObservedInventoryExtra> observed;
        for (auto* entry : *changes->entryList) {
            if (!entry || !entry->object || !entry->extraLists) {
                continue;
            }
            const auto gemId = GemIdForForm(entry->object->GetFormID());
            if (gemId.empty()) {
                continue;
            }
            for (auto* extra : *entry->extraLists) {
                const auto* unique = extra ? extra->GetByType<RE::ExtraUniqueID>() : nullptr;
                if (!unique) {
                    continue;
                }
                const Core::InventoryItemKey key{ unique->baseID, unique->uniqueID };
                observed.push_back(WorldStampLink::ObservedInventoryExtra{ stacks.size(), key, std::string(gemId), extra->GetCount() });
                stacks.push_back(NumberedStack{ entry->object, key });
            }
        }
        if (observed.empty()) {
            return 0;
        }
        std::vector<Core::InventoryItemKey> ledgerKeys;
        {
            std::scoped_lock lock(g_mutex);
            ledgerKeys.reserve(g_entries.size());
            for (const auto& e : g_entries) {
                ledgerKeys.push_back(e.key);
            }
        }

        std::size_t converted = 0;
        for (const auto index : WorldStampLink::PlanOrphanNormalization(generation, observed, ledgerKeys)) {
            const auto& stack = stacks[index];
            // 앞의 꺼내기·넣기가 목록을 바꿨을 수 있어 묶음을 번호로 다시 찾는다.
            auto* extra = FindExtraListByUniqueId(player, stack.object, stack.key);
            const auto count = extra ? extra->GetCount() : 0;
            if (count <= 0) {
                continue;
            }
            // 성공은 엔진이 돌려주지 않으므로(AddObjectToContainer는 void) 수량으로 확인한다: 실제로 빠진 수만큼만 다시 넣고,
            // 일반 수량이 실제로 는 만큼만 바꾼 것으로 센다.
            const auto totalBefore = player->GetItemCount(stack.object);
            const auto plainBefore = CountPlainItems(player, stack.object);
            player->RemoveItem(stack.object, count, RE::ITEM_REMOVE_REASON::kRemove, extra, nullptr);
            const auto removed = totalBefore - player->GetItemCount(stack.object);
            if (removed <= 0) {
                SKSE::log::error("GemInventory: orphan gem {:08X} {:08X}:{:04X} was not removed; left as is.",
                    stack.object->GetFormID(), stack.key.ownerFormId, stack.key.uniqueId);
                continue;
            }
            player->AddObjectToContainer(stack.object, nullptr, removed, nullptr);
            const auto totalAfter = player->GetItemCount(stack.object);
            const auto plainGained = CountPlainItems(player, stack.object) - plainBefore;
            if (totalAfter != totalBefore || plainGained != removed) {
                SKSE::log::error("GemInventory: orphan gem {:08X} ('{}') made plain only partly: removed {} of {}, total {} -> {}, plain +{}.",
                    stack.object->GetFormID(), observed[index].kindId, removed, count, totalBefore, totalAfter, plainGained);
            }
            const auto gained = std::clamp(plainGained, 0, removed);
            SKSE::log::info("GemInventory: made {} orphan gem(s) {:08X} ('{}', old key {:08X}:{:04X}) plain (decision 235).",
                gained, stack.object->GetFormID(), observed[index].kindId, stack.key.ownerFormId, stack.key.uniqueId);
            converted += static_cast<std::size_t>(gained);
        }
        return converted;
    }

    std::optional<Core::InventoryItemKey> GemInventory::ReturnGemToPlayerInventory(
        RE::PlayerCharacter* player,
        Core::GemInstance gem,
        bool recovering)
    {
        if (!player) {
            return std::nullopt;
        }
        const auto gemGeneration = SaveLoad::WorldGemGeneration();
        const auto localId = recovering ? Core::GemForms::RecoveryForm(gemGeneration, gem.gemId)
                                        : Core::GemForms::ActiveForm(gemGeneration, gem.gemId);
        if (localId == 0) {
            SKSE::log::error("GemInventory: unknown gemId '{}'.", gem.gemId);
            return std::nullopt;
        }
        auto* misc = FormIds::Lookup<RE::TESObjectMISC>(localId);
        if (!misc) {
            SKSE::log::error("GemInventory: MISC form 0x{:06X} for '{}' not found.", localId, gem.gemId);
            return std::nullopt;
        }

        const auto ownerId = player->GetFormID();
        const auto uid = NextFreeInventoryUniqueId(player);
        if (uid == 0) {
            SKSE::log::error("GemInventory: failed to allocate inventory UID for '{}'.", gem.gemId);
            return std::nullopt;
        }

        auto* extra = CreateGameExtraDataList();
        if (!extra) {
            SKSE::log::error("GemInventory: failed to allocate ExtraDataList for '{}'.", gem.gemId);
            return std::nullopt;
        }
        extra->Add(new RE::ExtraUniqueID(ownerId, uid));

        const std::uint64_t instanceId = gem.instanceId;
        const RE::FormID baseFormId = misc->GetFormID();
        Core::InventoryItemKey key{ ownerId, uid };
        {
            std::scoped_lock lock(g_mutex);
            g_entries.push_back(TrackedGemEntry{ key, false, std::move(gem), baseFormId });
        }

        try {
            player->AddObjectToContainer(misc, extra, 1, nullptr);
        } catch (...) {
            SKSE::log::error("GemInventory: return callback failed for instance {}. Checking the inventory.", instanceId);
        }

        // AddObjectToContainer 도중 동기 이벤트로 키가 갱신됐을 수 있으므로 최신 키를 조회하고
        // 인벤토리 실물 ExtraDataList 존재 여부를 확인한다(M-5, C-5 일관성).
        Core::InventoryItemKey finalKey = key;
        {
            std::scoped_lock lock(g_mutex);
            for (const auto& entry : g_entries) {
                if (entry.gem.instanceId == instanceId) {
                    finalKey = entry.key;
                    break;
                }
            }
        }
        if (!finalKey.IsValid() || FindExtraListByUniqueId(player, misc, finalKey) == nullptr) {
            SKSE::log::error("GemInventory: returned gem instance {} not found in player inventory after AddObjectToContainer; rolling back ledger entry.",
                instanceId);
            std::scoped_lock lock(g_mutex);
            std::erase_if(g_entries, [instanceId](const TrackedGemEntry& e) {
                return e.gem.instanceId == instanceId;
            });
            return std::nullopt;
        }
        if (gemGeneration >= 1 && !recovering && !MapDeviceRuntime::IsUninstallCleanupActive()) {
            ItemDisplayNameRuntime::RefreshGem(player, finalKey);
        }
        return finalKey;
    }

    std::optional<Core::GemInstance> GemInventory::TakeGemFromPlayerInventory(
        RE::PlayerCharacter* player,
        const Core::InventoryItemKey& key,
        std::string_view fallbackGemId,
        std::uint8_t defaultSockets,
        std::uint64_t& nextInstanceId)
    {
        if (!player) {
            return std::nullopt;
        }

        const auto gemGeneration = SaveLoad::WorldGemGeneration();
        // 1. 추적 중인 데이터 젬 회수 시도
        if (key.IsValid()) {
            std::optional<TrackedGemEntry> found;
            {
                std::scoped_lock lock(g_mutex);
                for (const auto& entry : g_entries) {
                    if (!entry.isWorld && entry.key == key) {
                        found = entry;
                        break;
                    }
                }
            }
            if (found) {
                if (gemGeneration != 0 && found->gem.gemId != fallbackGemId) return std::nullopt;
                const auto localId = Core::GemForms::ActiveForm(gemGeneration, found->gem.gemId);
                auto* misc = localId ? FormIds::Lookup<RE::TESObjectMISC>(localId) : nullptr;
                auto* extra = FindExtraListByUniqueId(player, misc, key);
                if (misc && extra) {
                    const std::uint64_t targetInstanceId = found->gem.instanceId;
                    const auto before = player->GetItemCount(misc);
                    const auto removed = [&] {
                        return player->GetItemCount(misc) == before - 1 && !FindExtraListByUniqueId(player, misc, key);
                    };
                    try {
                        player->RemoveItem(misc, 1, RE::ITEM_REMOVE_REASON::kRemove, extra, nullptr);
                    } catch (...) {
                        if (!removed()) throw;
                        SKSE::log::error("GemInventory: removal callback failed after debiting instance {}.", targetInstanceId);
                    }
                    if (!removed()) return std::nullopt;
                    // RemoveItem 중 동기 이벤트로 키가 바뀌었더라도 불변 instanceId로 확실히 제거한다.
                    std::scoped_lock lock(g_mutex);
                    std::erase_if(g_entries, [&](const TrackedGemEntry& e) {
                        return e.gem.instanceId == targetInstanceId;
                    });
                    return std::move(found->gem);
                }
            }
            // 결정 137(마): 추적 데이터 젬 키가 명시된 요청이 실패했을 때 순정 젬 스택으로 폴백하지 않는다.
            return std::nullopt;
        }

        // 2. 순정 젬(미장착 겹침 아이템) 1개 소비 후 새 인스턴스 부여(결정 105)
        if (!fallbackGemId.empty()) {
            const auto localId = Core::GemForms::ActiveForm(gemGeneration, fallbackGemId);
            auto* misc = localId ? FormIds::Lookup<RE::TESObjectMISC>(localId) : nullptr;
            const auto before = CountPlainItems(player, misc);
            if (before > 0 && UniqueIdUtil::CountRemovablePlainItems(player, misc) > 0) {
                Core::GemInstance fresh;
                fresh.gemId = std::string(fallbackGemId);
                fresh.socketCount = defaultSockets;
                try {
                    RemoveUnnumberedGem(player, misc, before);
                } catch (...) {
                    // An engine callback can fail after the debit. Check the unnumbered count.
                    if (CountPlainItems(player, misc) != before - 1) throw;
                    SKSE::log::error("GemInventory: removal callback failed after debiting {}.", fallbackGemId);
                }
                if (CountPlainItems(player, misc) != before - 1) return std::nullopt;
                fresh.instanceId = nextInstanceId++;
                return fresh;
            }
        }

        return std::nullopt;
    }

    namespace
    {
        // 플레이어 가방에 실물이 있는 추적 젬의 장부 항목(사본)을 찾는다. 판정은 TakeGemFromPlayerInventory와 같다.
        [[nodiscard]] std::optional<TrackedGemEntry> FindPlayerTrackedEntry(
            RE::PlayerCharacter* player, const Core::InventoryItemKey& key)
        {
            if (!player || !key.IsValid() || key.ownerFormId != player->GetFormID()) {
                return std::nullopt;
            }
            std::optional<TrackedGemEntry> found;
            {
                std::scoped_lock lock(g_mutex);
                for (const auto& entry : g_entries) {
                    if (!entry.isWorld && entry.key == key) {
                        found = entry;
                        break;
                    }
                }
            }
            if (!found) {
                return std::nullopt;
            }
            const auto localId = Core::GemForms::ActiveForm(SaveLoad::WorldGemGeneration(), found->gem.gemId);
            auto* misc = localId ? FormIds::Lookup<RE::TESObjectMISC>(localId) : nullptr;
            if (!misc || FindExtraListByUniqueId(player, misc, key) == nullptr) {
                return std::nullopt;
            }
            return found;
        }
    }

    std::optional<Core::GemInstance> GemInventory::PeekPlayerTrackedGem(
        RE::PlayerCharacter* player, const Core::InventoryItemKey& key)
    {
        auto entry = FindPlayerTrackedEntry(player, key);
        if (!entry) {
            return std::nullopt;
        }
        return std::move(entry->gem);
    }

    std::optional<Core::GemInstance> GemInventory::PeekTrackedBagGem(const Core::InventoryItemKey& key)
    {
        if (!key.IsValid()) return std::nullopt;
        std::scoped_lock lock(g_mutex);
        for (const auto& entry : g_entries) {
            if (!entry.isWorld && entry.key == key) return entry.gem;
        }
        return std::nullopt;
    }

    std::optional<Core::InventoryItemKey> GemInventory::FindPlayerTrackedKeyByInstanceId(
        RE::PlayerCharacter* player, std::uint64_t instanceId)
    {
        if (!player || instanceId == 0) {
            return std::nullopt;
        }
        std::optional<Core::InventoryItemKey> key;
        {
            std::scoped_lock lock(g_mutex);
            for (const auto& entry : g_entries) {
                if (!entry.isWorld && entry.gem.instanceId == instanceId) {
                    key = entry.key;
                    break;
                }
            }
        }
        if (!key || !FindPlayerTrackedEntry(player, *key)) {
            return std::nullopt;
        }
        return key;
    }

    bool GemInventory::SetPlayerTrackedGemLevel(
        RE::PlayerCharacter* player, const Core::InventoryItemKey& key, std::uint8_t level)
    {
        const auto entry = FindPlayerTrackedEntry(player, key);
        if (!entry) {
            return false;
        }
        Core::InventoryItemKey currentKey;
        {
            // 확인과 바꾸기 사이에 이벤트가 키를 바꿨을 수 있으므로 불변 instanceId로 찾고, 이름은 지금 키로 맞춘다.
            std::scoped_lock lock(g_mutex);
            const auto current = std::ranges::find_if(g_entries, [&](const auto& candidate) {
                return !candidate.isWorld && candidate.gem.instanceId == entry->gem.instanceId;
            });
            if (current == g_entries.end()) return false;
            current->gem.level = level;
            current->gem.xp = 0;  // 칸·메타 소켓 대상과 같게(세대 1 젬 경험치 없음, 결정 268)
            currentKey = current->key;
        }
        ItemDisplayNameRuntime::RefreshGem(player, currentKey);
        GridProvider::Invalidate();
        return true;
    }

    bool GemInventory::SetPlayerTrackedGemSockets(
        RE::PlayerCharacter* player, const Core::InventoryItemKey& key, std::uint8_t sockets)
    {
        const auto entry = FindPlayerTrackedEntry(player, key);
        if (!entry) {
            return false;
        }
        Core::InventoryItemKey currentKey;
        {
            // 레벨 변경과 같이 불변 instanceId로 찾는다.
            std::scoped_lock lock(g_mutex);
            const auto current = std::ranges::find_if(g_entries, [&](const auto& candidate) {
                return !candidate.isWorld && candidate.gem.instanceId == entry->gem.instanceId;
            });
            if (current == g_entries.end()) return false;
            current->gem.socketCount = sockets;
            currentKey = current->key;
        }
        ItemDisplayNameRuntime::RefreshGem(player, currentKey);
        GridProvider::Invalidate();
        return true;
    }

    bool GemInventory::SocketIntoBagGem(const Core::InventoryItemKey& key, std::uint64_t instanceId,
        const Core::GemInstance& child, std::uint8_t maxSockets)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || key.ownerFormId != player->GetFormID()) return false;
        Core::InventoryItemKey currentKey;
        {
            std::scoped_lock lock(g_mutex);
            const auto current = std::ranges::find_if(g_entries, [&](const auto& candidate) {
                return !candidate.isWorld && candidate.key.ownerFormId == key.ownerFormId && candidate.gem.instanceId == instanceId;
            });
            if (current == g_entries.end()) return false;
            auto& gem = current->gem;
            if (gem.socketedGems.size() >= std::min(gem.socketCount, maxSockets)) return false;
            gem.socketedGems.push_back(child);
            auto& added = gem.socketedGems.back();
            added.level = 1;
            added.xp = 0;
            added.socketCount = 0;
            currentKey = current->key;
        }
        ItemDisplayNameRuntime::RefreshGem(player, currentKey);
        GridProvider::Invalidate();
        return true;
    }

    namespace
    {
        auto FindMatchingGemNameEntryLocked(const TrackedGemEntry& expected)
        {
            return std::ranges::find_if(g_entries, [&](const auto& entry) {
                return entry.key == expected.key && entry.isWorld == expected.isWorld &&
                    entry.baseFormId == expected.baseFormId && entry.gem.instanceId == expected.gem.instanceId &&
                    entry.gem.gemId == expected.gem.gemId && entry.gem.level == expected.gem.level &&
                    entry.appliedName == expected.appliedName;
            });
        }
    }

    std::optional<TrackedGemEntry> GemInventory::FindTrackedGemNameEntry(const Core::InventoryItemKey& key, bool isWorld)
    {
        std::scoped_lock lock(g_mutex);
        const auto it = std::ranges::find_if(g_entries, [&](const auto& entry) {
            return entry.isWorld == isWorld && entry.key == key;
        });
        return it != g_entries.end() ? std::optional{ *it } : std::nullopt;
    }

    bool GemInventory::MatchesTrackedGemNameEntry(const TrackedGemEntry& expected)
    {
        std::scoped_lock lock(g_mutex);
        return FindMatchingGemNameEntryLocked(expected) != g_entries.end();
    }

    void GemInventory::SetTrackedGemAppliedName(const Core::InventoryItemKey& key, const TrackedGemEntry& expected, std::string name)
    {
        std::scoped_lock lock(g_mutex);
        const auto it = FindMatchingGemNameEntryLocked(expected);
        if (it != g_entries.end() && it->key == key) it->appliedName = std::move(name);
    }

    std::vector<TrackedGemEntry> GemInventory::TakeSnapshotForSave()
    {
        std::scoped_lock lock(g_mutex);
        return g_entries;
    }

    void GemInventory::RestoreFromSave(std::vector<TrackedGemEntry> entries, std::uint32_t generation)
    {
        // C-35: OnLoad(엔진 호출 금지)에서도 읽기 전용 폼 캐시만으로 baseFormId를 채운다.
        for (auto& entry : entries) {
            if (entry.baseFormId == 0) {
                entry.baseFormId = CachedFormIdForGem(generation, entry.gem.gemId);
            }
        }

        std::scoped_lock lock(g_mutex);
        g_entries = std::move(entries);
        // 복원된 바닥 스탬프와 충돌하지 않도록 g_nextWorldStamp를 최댓값 다음으로 전진한다.
        std::uint16_t maxWorld = 0;
        for (const auto& entry : g_entries) {
            if (entry.isWorld && kGemStampBand.Contains(entry.key.uniqueId)) {
                if (entry.key.uniqueId > maxWorld) {
                    maxWorld = entry.key.uniqueId;
                }
            }
        }
        g_nextWorldStamp = (maxWorld >= kWorldStampMin && maxWorld < kWorldStampMax)
            ? static_cast<std::uint16_t>(maxWorld + 1)
            : kWorldStampMin;
    }

    void GemInventory::Clear()
    {
        std::scoped_lock lock(g_mutex);
        g_entries.clear();
        g_nextWorldStamp = kWorldStampMin;
    }

    std::size_t GemInventory::CountTracked()
    {
        std::scoped_lock lock(g_mutex);
        return g_entries.size();
    }
}
