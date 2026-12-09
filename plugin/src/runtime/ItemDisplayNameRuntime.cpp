#include "PCH.h"
#include "runtime/ItemDisplayNameRuntime.h"

#include "core/Gen1ItemPack.h"
#include "core/GemForms.h"
#include "core/ItemDisplayName.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FormIds.h"
#include "runtime/GemInventory.h"
#include "runtime/GridProvider.h"
#include "runtime/ItemTracker.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModState.h"
#include "runtime/SaveLoad.h"

#include <mutex>
#include <set>
#include <tuple>

namespace SkyrimPoE::Runtime::ItemDisplayNameRuntime
{
    namespace
    {
        const Core::DataPack* g_gems = nullptr;

        std::mutex g_pendingMutex;
        std::set<std::tuple<Kind, RE::FormID, std::uint16_t>> g_pending;
        std::uint64_t g_pendingGeneration = 0;

        bool NameMenusOpen()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && (ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) ||
                ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME) || ui->IsMenuOpen(RE::BarterMenu::MENU_NAME) ||
                ui->IsMenuOpen(RE::GiftMenu::MENU_NAME));
        }

        bool CanRefresh()
        {
            return ModState::AllowsGameplay() && SaveLoad::WorldGemGeneration() >= 1 &&
                !MapDeviceRuntime::IsUninstallCleanupActive();
        }

        bool HasKey(const RE::ExtraDataList& extra, const Core::InventoryItemKey& key)
        {
            const auto* uid = extra.GetByType<RE::ExtraUniqueID>();
            return uid && uid->baseID == key.ownerFormId && uid->uniqueID == key.uniqueId;
        }

        RE::ExtraDataList* VerifiedExtra(RE::TESObjectREFR& owner, RE::TESBoundObject& base,
            const Core::InventoryItemKey& key, bool isWorld)
        {
            if (!key.IsValid() || owner.IsDeleted() || owner.GetFormID() != key.ownerFormId) return nullptr;
            if (isWorld) {
                auto& extra = owner.extraList;
                return owner.GetBaseObject() == &base && extra.GetCount() == 1 && HasKey(extra, key) ? &extra : nullptr;
            }
            auto* extra = ItemTracker::FindExtraListByKey(&owner, &base, key);
            if (!extra || extra->GetCount() != 1 || !HasKey(*extra, key)) return nullptr;
            auto* changes = owner.GetInventoryChanges(true);
            if (!changes || !changes->entryList) return nullptr;
            std::size_t matches = 0;
            for (const auto* entry : *changes->entryList) {
                if (!entry || !entry->extraLists) continue;
                for (const auto* list : *entry->extraLists) {
                    if (list && HasKey(*list, key) && ++matches > 1) return nullptr;
                }
            }
            return matches == 1 ? extra : nullptr;
        }

        // The marker-free core of the base form's name: what our names are composed from and compared against.
        std::string_view BaseName(RE::TESBoundObject& base)
        {
            const auto* name = base.GetName();
            return name ? Core::BaseNameCore(name) : std::string_view{};
        }

        Core::NameOwnershipInput ReadName(RE::ExtraDataList& extra, std::string_view base, std::string_view applied)
        {
            auto* handle = extra.GetByType<RE::ExtraReferenceHandle>();
            const auto original = handle ? handle->GetOriginalReference() : nullptr;
            Core::NameOwnershipInput input{ .baseFormName = base, .appliedName = applied };
            if (original && !original->IsDeleted() && original->extraList.HasType<RE::ExtraTextDisplayData>()) {
                input.hasShadowingOriginalRefName = true;
                return input;
            }
            const auto* text = extra.GetByType<RE::ExtraTextDisplayData>();
            if (text) {
                input.hasDisplayNameText = text->displayNameText != nullptr;
                input.hasOwnerQuest = text->ownerQuest != nullptr;
                if (!input.hasDisplayNameText && !input.hasOwnerQuest && text->IsPlayerSet()) {
                    input.isPlayerSet = true;
                    input.displayName = text->displayName;
                    input.customNameLength = text->customNameLength;
                }
            }
            return input;
        }

        // An engaged result is the new ledger value. A disengaged result keeps the old value.
        std::optional<std::string> ApplyName(RE::TESObjectREFR& owner, RE::ExtraDataList& extra,
            const Core::NameOwnershipInput& input, std::string_view target, bool isWorld, bool uninstall)
        {
            const bool allowed = uninstall ? Core::CanStripNameForUninstall(input) : Core::CanOverwriteName(input);
            if (!allowed) {
                if (!uninstall && Core::ShouldReleaseNameOwnership(input)) return std::string{};
                return std::nullopt;
            }
            const bool restore = target.empty();
            if (restore && input.appliedName.empty()) return std::nullopt;
            if (restore && !input.isPlayerSet) return std::string{};

            const auto previous = Core::ExtractCustomBaseName(input.displayName, input.isPlayerSet, input.customNameLength);
            const auto slices = Core::SplitCalamityMarkers(previous);
            if (restore && slices.leading.empty() && slices.trailing.empty()) {
                if (!extra.RemoveByType(RE::ExtraDataType::kTextDisplayData)) return std::nullopt;
                if (isWorld) owner.AddChange(RE::TESObjectREFR::ChangeFlags::kItemExtraData);
                return std::string{};
            }

            auto core = Core::FitDisplayNameCore(slices, restore ? input.baseFormName : target);
            if (core.empty() || !Core::IsValidUtf8DisplayName(core)) return std::nullopt;
            const auto name = Core::ReattachCalamityMarkers(slices, core);
            // A matching existing name needs no write, and could already belong to someone else.
            if (!restore && Core::SameDisplayName(previous, name)) return std::nullopt;

            extra.SetOverrideName(name.c_str());
            const auto* text = extra.GetByType<RE::ExtraTextDisplayData>();
            // The string pool may store an earlier spelling that differs only in ASCII case; that is still our name.
            if (!text || !text->IsPlayerSet() || !Core::SameDisplayName(std::string_view(text->displayName), name) ||
                text->customNameLength != name.size()) {
                return std::nullopt;
            }
            if (isWorld) owner.AddChange(RE::TESObjectREFR::ChangeFlags::kItemExtraData);
            if (restore) core.clear();
            return core;
        }

        RE::TESObjectREFR* LiveOwner(const Core::InventoryItemKey& key, bool isWorld)
        {
            auto* owner = RE::TESForm::LookupByID<RE::TESObjectREFR>(key.ownerFormId);
            if (!owner || owner->IsDeleted()) return nullptr;
            if (isWorld) return owner->IsDisabled() ? nullptr : owner;
            if (owner == RE::PlayerCharacter::GetSingleton() || owner->IsPersistent()) return owner;
            const auto* cell = owner->GetParentCell();
            return cell && cell->IsAttached() ? owner : nullptr;
        }

        void DrainNames(Core::CommandQueue& queue, std::uint64_t generation)
        {
            decltype(g_pending) pending;
            const bool defer = CanRefresh() && NameMenusOpen();
            {
                std::scoped_lock lock(g_pendingMutex);
                if (g_pendingGeneration != generation || g_pending.empty()) return;
                if (defer) {
                    queue.EnqueueForGeneration(generation, Core::CommandQueue::Kind::Tracking,
                        [&queue, generation] { DrainNames(queue, generation); });
                    return;
                }
                pending.swap(g_pending);
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !CanRefresh()) return;
            const auto playerId = player->GetFormID();
            SaveLoad::RunSerializedTransaction([&] {
                if (queue.CurrentGeneration(Core::CommandQueue::Kind::Tracking) != generation) return;
                for (const auto& [kind, owner, uid] : pending) {
                    if (owner != playerId) continue;
                    const Core::InventoryItemKey key{ playerId, uid };
                    if (kind == Kind::Equipment) {
                        const auto entry = ItemTracker::FindGen1NameEntry(key);
                        if (entry && entry->appliedName.empty()) RefreshEquipment(player, key);
                    } else {
                        const auto entry = GemInventory::FindTrackedGemNameEntry(key);
                        if (entry && entry->appliedName.empty()) RefreshGem(player, key);
                    }
                }
            });
        }
    }

    void Initialize(const Core::DataPack* gems)
    {
        g_gems = gems;
    }

    void ResetWorld()
    {
        std::scoped_lock lock(g_pendingMutex);
        g_pending.clear();
        g_pendingGeneration = 0;
    }

    void Schedule(Core::CommandQueue& queue, std::uint64_t generation, Kind kind, Core::InventoryItemKey key) noexcept
    {
        try {
            if (!key.IsValid() || !CanRefresh()) return;
            std::scoped_lock lock(g_pendingMutex);
            if (queue.CurrentGeneration(Core::CommandQueue::Kind::Tracking) != generation) return;
            if (g_pendingGeneration != generation) {
                g_pending.clear();
                g_pendingGeneration = generation;
            }
            if (g_pending.empty()) {
                queue.EnqueueForGeneration(generation, Core::CommandQueue::Kind::Tracking,
                    [&queue, generation] { DrainNames(queue, generation); });
            }
            g_pending.emplace(kind, key.ownerFormId, key.uniqueId);
        } catch (const std::exception& error) {
            SKSE::log::warn("ItemDisplayName: could not schedule inventory refresh: {}", error.what());
        }
    }

    void RefreshEquipment(RE::PlayerCharacter* player, const Core::InventoryItemKey& key) noexcept
    {
        try {
            const auto* pack = EquipmentSync::Gen1Items();
            if (!player || !pack || !CanRefresh()) return;
            auto entry = ItemTracker::FindGen1NameEntry(key);
            if (!entry) return;
            auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(entry->record.baseFormId);
            auto* extra = base ? VerifiedExtra(*player, *base, key, false) : nullptr;
            if (!extra || !ItemTracker::MatchesGen1NameEntry(*entry)) return;

            auto& item = *entry->gen1Record;
            bool rareUpdated = false;
            if (item.rarity == Core::Gen1Rarity::Rare && item.rareName.empty()) {
                if (const auto* definition = pack->FindBase(item.baseId)) {
                    static std::mt19937_64 rareNameRng{ std::random_device{}() };
                    auto rare = Core::RollGen1RareName(*pack, *definition, rareNameRng);
                    if (!rare.empty() && ItemTracker::SetGen1RareName(*entry, rare)) {
                        item.rareName = std::move(rare);
                        rareUpdated = true;
                    }
                }
            }
            const auto input = ReadName(*extra, BaseName(*base), entry->appliedName);
            const auto target = Core::Gen1EquipmentDisplayName(*pack, item, input.baseFormName);
            if (!ItemTracker::MatchesGen1NameEntry(*entry)) {
                if (rareUpdated) GridProvider::Invalidate();
                return;
            }
            if (auto name = ApplyName(*player, *extra, input, target, false, false)) {
                ItemTracker::SetGen1AppliedName(key, *entry, std::move(*name));
                GridProvider::Invalidate();
            } else if (rareUpdated) {
                GridProvider::Invalidate();
            }
        } catch (const std::exception& error) {
            SKSE::log::warn("ItemDisplayName: equipment refresh failed: {}", error.what());
        }
    }

    void ScheduleDroppedName(Core::CommandQueue& queue, std::uint64_t generation, Kind kind, Core::InventoryItemKey key) noexcept
    {
        try {
            if (!CanRefresh() || !key.IsValid()) return;
            // The engine copies the inventory name to the dropped reference. Mark the
            // extra-data change on the main thread so that copy can survive a save.
            queue.EnqueueForGeneration(generation, Core::CommandQueue::Kind::Tracking, [kind, key] {
                if (!CanRefresh()) return;
                auto* owner = LiveOwner(key, true);
                if (!owner) return;
                RE::FormID baseId = 0;
                std::string applied;
                if (kind == Kind::Equipment) {
                    if (const auto entry = ItemTracker::FindGen1NameEntry(key, true)) {
                        baseId = entry->record.baseFormId;
                        applied = entry->appliedName;
                    }
                } else if (const auto entry = GemInventory::FindTrackedGemNameEntry(key, true)) {
                    baseId = entry->baseFormId;
                    applied = entry->appliedName;
                }
                if (applied.empty()) return;
                auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(baseId);
                auto* extra = base ? VerifiedExtra(*owner, *base, key, true) : nullptr;
                if (extra && Core::CanStripNameForUninstall(ReadName(*extra, BaseName(*base), applied))) {
                    owner->AddChange(RE::TESObjectREFR::ChangeFlags::kItemExtraData);
                }
            });
        } catch (const std::exception& error) {
            SKSE::log::warn("ItemDisplayName: could not schedule dropped name persistence: {}", error.what());
        }
    }

    void RefreshGem(RE::PlayerCharacter* player, const Core::InventoryItemKey& key) noexcept
    {
        try {
            if (!player || !g_gems || !CanRefresh()) return;
            const auto entry = GemInventory::FindTrackedGemNameEntry(key);
            if (!entry) return;
            const auto generation = SaveLoad::WorldGemGeneration();
            const auto localId = Core::GemForms::ActiveForm(generation, entry->gem.gemId);
            const auto* definition = g_gems->FindGem(entry->gem.gemId, generation);
            auto* base = localId ? FormIds::Lookup<RE::TESObjectMISC>(localId) : nullptr;
            if (!base || !definition || base->GetFormID() != entry->baseFormId) return;
            const auto target = Core::Gen1GemDisplayName(BaseName(*base), generation, definition->kind,
                entry->gem.level, false, false);
            if (target.empty() && entry->appliedName.empty()) return;
            auto* extra = VerifiedExtra(*player, *base, key, false);
            if (!extra || !GemInventory::MatchesTrackedGemNameEntry(*entry)) return;
            const auto input = ReadName(*extra, BaseName(*base), entry->appliedName);
            if (auto name = ApplyName(*player, *extra, input, target, false, false)) {
                GemInventory::SetTrackedGemAppliedName(key, *entry, std::move(*name));
                GridProvider::Invalidate();
            }
        } catch (const std::exception& error) {
            SKSE::log::warn("ItemDisplayName: gem refresh failed: {}", error.what());
        }
    }

    void RefreshPlayerInventory(RE::PlayerCharacter* player)
    {
        if (!player || !CanRefresh()) return;
        const auto owner = player->GetFormID();
        for (const auto& entry : ItemTracker::TakeSnapshotForSave()) {
            if (entry.gen1Record && !entry.isWorld && entry.key.ownerFormId == owner) RefreshEquipment(player, entry.key);
        }
        for (const auto& entry : GemInventory::TakeSnapshotForSave()) {
            if (!entry.isWorld && entry.key.ownerFormId == owner) RefreshGem(player, entry.key);
        }
    }

    std::size_t StripForUninstall()
    {
        if (SaveLoad::WorldGemGeneration() < 1) return 0;
        const auto strip = [](const auto& entry, RE::FormID baseId, auto matches, auto set) {
            try {
                auto* owner = LiveOwner(entry.key, entry.isWorld);
                auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(baseId);
                auto* extra = owner && base ? VerifiedExtra(*owner, *base, entry.key, entry.isWorld) : nullptr;
                if (!extra || !matches(entry)) return false;
                const auto input = ReadName(*extra, BaseName(*base), entry.appliedName);
                if (!ApplyName(*owner, *extra, input, {}, entry.isWorld, true)) return false;
                set(entry.key, entry, {});
                return true;
            } catch (const std::exception& error) {
                SKSE::log::warn("ItemDisplayName: uninstall name cleanup failed: {}", error.what());
                return false;
            }
        };
        std::size_t remaining = 0;
        for (const auto& entry : ItemTracker::TakeSnapshotForSave()) {
            if (entry.gen1Record && !entry.appliedName.empty() && !strip(entry, entry.record.baseFormId,
                    ItemTracker::MatchesGen1NameEntry, ItemTracker::SetGen1AppliedName)) ++remaining;
        }
        for (const auto& entry : GemInventory::TakeSnapshotForSave()) {
            if (!entry.appliedName.empty() && !strip(entry, entry.baseFormId,
                    GemInventory::MatchesTrackedGemNameEntry, GemInventory::SetTrackedGemAppliedName)) ++remaining;
        }
        GridProvider::Invalidate();
        return remaining;
    }
}
