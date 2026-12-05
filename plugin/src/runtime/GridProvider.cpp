#include "PCH.h"
#include "RE/S/SendHUDMessage.h"
#include "runtime/GridProvider.h"

#include "core/Gen1DropForms.h"
#include "core/ItemTooltipLines.h"
#include "core/UncutGems.h"
#include "runtime/CraftingRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FormIds.h"
#include "runtime/GemInventory.h"
#include "runtime/ItemTracker.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModState.h"
#include "runtime/NativeSpellRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/UniqueIdUtil.h"

namespace SkyrimPoE::Runtime::GridProvider
{
    using namespace Core::Grid;
    namespace
    {
        Session live;
        const HostServices* detectedHost{};
        const HostServices* services{};
        const Core::Gen1ItemPack* items{};
        const Core::DataPack* gems{};
        Core::StatEngine* stats{};
        std::atomic<bool> dirty{true};
        std::atomic<std::uint64_t> world{1};
        std::atomic<bool> hostPresent{};
        bool providerEnabled{};
        std::string gearKeyName;
        std::atomic<std::uint32_t> playerOwner{}, partnerOwner{}, merchantContainerOwner{};
        std::atomic<bool> worldReady{};

        Core::InventoryItemKey BagKey(const ItemKey& k) { return {k.owner, k.uid}; }

        std::optional<std::unordered_set<std::string>> NativeTypes(std::string_view id)
        {
            if (auto desc = NativeSpellRuntime::DescribeBindingId(id)) return Core::InferNativeSpellSkillTypes(*desc);
            return {};
        }

        struct InventoryTile
        {
            Tile tile;
            RE::TESBoundObject* object;
            bool unambiguous;
            std::optional<Core::GemInstance> skill;
        };

        using GearMeta = std::array<EquippedSlotMeta, Core::kEquipSlotCount>;
        void Describe(InventoryTile& entry, const Core::StatSnapshot& stat, const GearMeta& meta, bool buildTooltip)
        {
            auto& tile = entry.tile;
            auto* obj = entry.object;
            const auto local = FormIds::ResolveLocalFormIdIfOurs(tile.key.base);
            Core::ItemTooltip tip;
            if (buildTooltip) tip.name = obj->GetName() ? obj->GetName() : "";
            const auto currency = std::ranges::find(Core::CurrencyForms::kForms, local, &Core::CurrencyForms::CurrencyForm::localFormId);
            if (currency != Core::CurrencyForms::kForms.end()) {
                const auto* def = items->FindCurrency(currency->contentId);
                if (!def) return;
                tile.contentId = def->id;
                tile.role = CurrencyRole(def->action);
                tip.currency = def->action;
            } else if (local == FormIds::kUniqueSealedToken) {
                tile.role = Role::Token;
                tip.uniqueToken = true;
            } else if (auto token = FormIds::DecodeSealedTokenLocalFormId(local)) {
                tile.role = Role::Token;
                tip.token = Core::ItemTooltip::Token{token->slotGroup, token->tier, token->rarity};
            } else if (auto form = Core::GemForms::FindPhysical(local)) {
                tile.contentId = Core::GemForms::InventoryId(1, *form);
                const auto* def = gems->FindGem(tile.contentId, 1);
                if (!def) return;
                if (def->kind == Core::GemKind::Support) tile.role = Role::Support;
                if (tile.key.uid && entry.unambiguous) {
                    entry.skill = GemInventory::PeekTrackedBagGem(BagKey(tile.key));
                    if (entry.skill && entry.skill->gemId != tile.contentId) entry.skill.reset();
                }
                if (!entry.skill) {
                    if (tile.key.uid) entry.unambiguous = false;
                } else {
                    const auto& gem = *entry.skill;
                    tile.instance = gem.instanceId;
                    tip.gemLevel = gem.level;
                    if (def->kind != Core::GemKind::Support) {
                        tile.role = Role::Skill;
                        tile.overlay.count = std::min(gem.socketCount, static_cast<std::uint8_t>(kMaxBadges));
                        tip.socketCount = tile.overlay.count;
                        for (unsigned i = 0; i < tile.overlay.count && i < gem.socketedGems.size(); ++i) {
                            auto& badge = tile.overlay.badges[i];
                            const auto& child = gem.socketedGems[i];
                            badge.state = kBadgeFilled;
                            if (!buildTooltip) continue;
                            auto* icon = FormIds::Lookup<RE::TESObjectMISC>(Core::GemForms::ActiveForm(1, child.gemId));
                            if (icon) badge.iconId = icon->GetFormID();
                            if (icon && icon->GetName()) tip.socketedNames.emplace_back(icon->GetName());
                            else if (const auto* data = gems->FindGem(child.gemId, 1)) tip.socketedNames.emplace_back(data->name);
                            else if (auto native = NativeSpellRuntime::DescribeBindingId(child.gemId)) tip.socketedNames.emplace_back(native->displayName);
                        }
                    }
                }
            } else if (auto uncut = Core::UncutGemSpecFromLocalFormId(local)) {
                tip.uncutLevel = uncut->level;
            } else if (auto id = Core::Gen1CharmIdFromLocalFormId(local)) {
                const auto* charm = items->FindCharm(*id);
                if (!charm) return;
                tip.charm = charm;
            } else if (auto category = EquipmentSync::ClassifyGen1Equipment(obj)) {
                auto record = tile.key.uid ? ItemTracker::FindGen1ByKey(BagKey(tile.key), tile.key.base) : std::nullopt;
                if (!record && category->family == Core::Gen1ItemFamily::Jewel) {
                    tile.role = Role::UnidentifiedJewel;
                    tip.unidentifiedJewel = true;
                } else {
                    tile.role = Role::Gear;
                    if (record) tile.instance = EquipmentFingerprint(*record);
                    if (!buildTooltip) return;
                    tip.tracked = record.has_value();
                    tip.equipment = record ? Core::BuildGen1EquipmentPayload(*items, *record)
                        : Core::BuildGen1EquipmentPayload(*items, *category, stat.exileLevel);
                    if (!tip.equipment) tip.untrackedEquipment = !record;
                    if (record) {
                        if (!tip.equipment) return;
                        const auto& req = tip.equipment->at("requirements");
                        tip.requirementsMet = stat.exileLevel >= req.value("level", 0u) && stat.str >= req.value("str", 0u) &&
                            stat.dex >= req.value("dex", 0u) && stat.intel >= req.value("int", 0u);
                        for (std::size_t i = 0; i < meta.size(); ++i) {
                            if (meta[i].occupied && meta[i].key == BagKey(tile.key) && meta[i].baseFormId == tile.key.base)
                                tip.requirementsMet = !stat.gearSlotReqFailed[i];
                        }
                        tile.overlay.count = 1;
                        tile.overlay.badges[0].tintRGBA = Core::ItemRarityColor(tip.equipment->at("rarity").get<std::string>());
                        if (category->family == Core::Gen1ItemFamily::Belt)
                            tip.charmSlots = record->charmSlots;
                    }
                }
            } else return;
            if (buildTooltip) tile.lines = Core::BuildItemTooltipLines(tip, gearKeyName);
        }

        std::vector<InventoryTile> Collect(RE::TESObjectREFR* owner, RE::PlayerCharacter* player,
            const Core::StatSnapshot& stat, const GearMeta& meta, const DropQuery* only = nullptr)
        {
            std::vector<InventoryTile> rows;
            if (!owner) return rows;
            for (auto& [obj, data] : owner->GetInventory([&](RE::TESBoundObject& form) {
                return !only || form.GetFormID() == only->dragged.base || form.GetFormID() == only->target.base;
            })) {
                if (!obj || data.first <= 0 || !data.second) continue;
                int plain = data.first;
                const auto first = rows.size();
                auto append = [&](std::uint16_t uid, int count, bool safe) {
                    InventoryTile row{{}, obj, safe, {}};
                    row.tile.key = {owner->GetFormID(), obj->GetFormID(), uid};
                    row.tile.count = count;
                    Describe(row, stat, meta, !only);
                    if (row.tile.role != Role::Other || !row.tile.lines.empty()) rows.push_back(std::move(row));
                };
                int numbered = 0;
                int unnumberedLists = 0;
                if (data.second->extraLists) {
                    for (auto* xl : *data.second->extraLists) {
                        if (!xl) continue;
                        const int count = std::max<int>(1, xl->GetCount());
                        plain -= count;
                        const auto* id = xl->GetByType<RE::ExtraUniqueID>();
                        if (id && id->uniqueID) {
                            numbered += count;
                            append(id->uniqueID, count, id->baseID == owner->GetFormID() && count == 1);
                        } else {
                            ++unnumberedLists;
                        }
                    }
                }
                // Two different unnumbered lists (or a list and a plain stack) have
                // the same ABI key. Keep their role so an ambiguous drop is blocked.
                if (const int zeroCount = data.first - numbered; zeroCount > 0) {
                    const bool uniquePool = unnumberedLists == 0 || (unnumberedLists == 1 && plain == 0);
                    append(0, zeroCount, uniquePool);
                }
                for (auto i = first; i < rows.size(); ++i) {
                    auto& row = rows[i];
                    const auto role = row.tile.role;
                    // Currency and sealed token transactions debit by form. All units
                    // of the form must belong to the same identifiable pool.
                    if (role == Role::Currency || role == Role::Wisdom || role == Role::Token ||
                        (!row.tile.key.uid && (role == Role::UnidentifiedJewel || role == Role::Support)))
                        row.unambiguous &= row.tile.count == data.first;
                    if (role == Role::UnidentifiedJewel && row.tile.key.uid) row.unambiguous = false;
                    if (role == Role::Support && !row.tile.key.uid && row.unambiguous && owner == player)
                        row.unambiguous = UniqueIdUtil::CountRemovablePlainItems(player, row.object) > 0;
                    if (row.tile.key.uid && std::count_if(rows.begin() + first, rows.end(), [&](const auto& other) {
                        return other.tile.key.uid == row.tile.key.uid;
                    }) != 1) row.unambiguous = false;
                }
            }
            return rows;
        }

        bool CanUse(RE::PlayerCharacter* player, const InventoryTile& source, const InventoryTile& target)
        {
            if (!source.unambiguous || !target.unambiguous || source.tile.key.owner != player->GetFormID() ||
                target.tile.key.owner != player->GetFormID()) return false;
            const auto& key = target.tile.key;
            if (source.tile.role == Role::Currency && target.tile.role == Role::Gear)
                return CraftingRuntime::ApplyGen1CurrencyToItem(source.tile.contentId, key.base, key.uid, false, true).ok;
            if (source.tile.role == Role::Wisdom && target.tile.role == Role::UnidentifiedJewel)
                return !key.uid && IdentifyJewelDisabledReason(player, key.base).empty();
            if (source.tile.role == Role::Wisdom && target.tile.role == Role::Token) {
                auto local = FormIds::ResolveLocalFormIdIfOurs(key.base);
                auto tk = FormIds::DecodeSealedTokenLocalFormId(local);
                return tk && CraftingRuntime::IdentifyTokenDisabledReason(player,
                    {local, tk->tier, tk->rarity, tk->slotGroup, false, target.tile.count}).empty();
            }
            if (source.tile.role == Role::Support && target.tile.role == Role::Skill && target.skill) {
                Core::SkillSlot slot{0, true, *target.skill};
                return Core::GemTransaction::EvaluateSupportForSlot(slot, source.tile.contentId, *gems, 1, true,
                    {}, nullptr, NativeTypes).ok;
            }
            return false;
        }

        CraftActionResult Execute(RE::PlayerCharacter* player, const InventoryTile& source, const InventoryTile& target)
        {
            const auto& key = target.tile.key;
            if (source.tile.role == Role::Currency)
                return CraftingRuntime::ApplyGen1CurrencyToItem(source.tile.contentId, key.base, key.uid, false, false);
            if (target.tile.role == Role::UnidentifiedJewel) return CraftingRuntime::IdentifyJewel(key.base);
            if (target.tile.role == Role::Token) {
                auto tk = FormIds::DecodeSealedTokenLocalFormId(FormIds::ResolveLocalFormIdIfOurs(key.base));
                if (!tk) return {false, "감정할 봉인 토큰을 찾지 못했습니다."};
                return CraftingRuntime::IdentifyToken(tk->tier, tk->rarity, tk->slotGroup);
            }
            CraftActionResult result{false, SaveLoad::kGearPending};
            SaveLoad::RunSerializedTransaction([&] {
                result.message = "대상 젬이 바뀌어 보조 젬을 장착하지 않았습니다.";
                auto root = GemInventory::PeekPlayerTrackedGem(player, BagKey(key));
                if (!root || root->instanceId != target.tile.instance) return;
                Core::SkillSlot slot{0, true, std::move(*root)};
                const auto check = Core::GemTransaction::EvaluateSupportForSlot(slot, source.tile.contentId, *gems,
                    1, true, {}, nullptr, NativeTypes);
                if (!check.ok) {
                    result.message = check.reason;
                    return;
                }
                CraftActionResult success{true, "보조 젬을 장착했습니다."};
                CraftActionResult returned{false, "장착에 실패해 보조 젬을 가방에 돌려놓았습니다."};
                CraftActionResult lost{false, std::format("보조 젬 {}을(를) 가방에서 꺼냈지만 장착하거나 반환하지 못했습니다.",
                    source.tile.contentId)};
                PlayerGemAdapter adapter(player);
                auto nextId = SaveLoad::GetStateCopy().nextGemInstanceId;
                auto taken = adapter.TakeGem(BagKey(source.tile.key), source.tile.contentId, 0, nextId);
                if (!taken) {
                    result.message = "가방에서 보조 젬을 꺼내지 못했습니다.";
                    return;
                }
                try {
                    SaveLoad::UpdateState([&](auto& s){ s.nextGemInstanceId = nextId; });
                    if (GemInventory::SocketIntoBagGem(BagKey(key), slot.gem.instanceId, *taken, slot.gem.socketCount)) {
                        result = std::move(success);
                        return;
                    }
                } catch (...) {
                    SKSE::log::error("Grid Inventory: socket write failed for bag gem instance {}.", slot.gem.instanceId);
                }
                try {
                    if (adapter.ReturnGem(*taken)) {
                        result = std::move(returned);
                        return;
                    }
                } catch (...) {
                    SKSE::log::error("Grid Inventory: support return threw for instance {}.", taken->instanceId);
                }
                SKSE::log::error("Grid Inventory: support {} (instance {}) was removed from player inventory but could not be "
                    "socketed in {} (instance {}) or returned.", taken->gemId, taken->instanceId, slot.gem.gemId, slot.gem.instanceId);
                result = std::move(lost);
            }, true);
            return result;
        }

        void RegisterProvider()
        {
            if (services || !detectedHost || !providerEnabled) return;
            auto provider = live.Provider();
            const bool sent = SKSE::GetMessagingInterface()->Dispatch(
                kMsgRegisterProvider, &provider, sizeof(provider), kHostPluginName);
            if (sent) services = detectedHost;
            SKSE::log::info("Grid Inventory: provider registration dispatched={}", sent);
        }

        void OnMessage(SKSE::MessagingInterface::Message* msg)
        {
            if (!msg || msg->type != kMsgHostReady || !msg->sender || std::strcmp(msg->sender, kHostPluginName) != 0) return;
            hostPresent.store(true);
            HandleHostMessage(msg->sender, msg->type, msg->data, msg->dataLen, [&](const HostServices& host) {
                detectedHost = &host;
                RegisterProvider();
                return true;
            });
        }
    }

    GridInvAPI::Provider Session::Provider()
    {
        return {sizeof(GridInvAPI::Provider), kABIVersion, "SkyrimPoE", this,
            [](void* self, const ItemKey* key, Overlay* out) {
                if (!key || !key->uid || !out) return false;
                return static_cast<Session*>(self)->snapshots_.Read([&](const Snapshot* view) {
                    auto* t = view && view->session == world.load() ? view->Find(*key) : nullptr;
                    if (!t || !t->overlay.count) return false;
                    *out = t->overlay;
                    return true;
                });
            },
            [](void* self, const ItemKey* key, TooltipLine* out, std::uint32_t capacity) -> std::uint32_t {
                if (!key || !out || !capacity) return 0;
                return static_cast<Session*>(self)->snapshots_.Read([&](const Snapshot* view) -> std::uint32_t {
                    auto* t = view && view->session == world.load() ? view->Find(*key) : nullptr;
                    if (!t) return 0;
                    const auto n = std::min<std::size_t>(capacity, t->lines.size());
                    std::copy_n(t->lines.begin(), n, out);
                    return static_cast<std::uint32_t>(n);
                });
            },
            [](void* self, const DropQuery* q) -> std::uint32_t {
                if (!q) return kDropReject;
                auto& session = *static_cast<Session*>(self);
                return session.snapshots_.Read([&](const Snapshot* view){
                    return Offer(view && view->session == world.load() ? view : nullptr, *q, session.queue_);
                });
            }};
    }

    void Session::Update(const HostServices& host, bool changed, CraftActionResult* executed)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        const bool ready = worldReady.load() && items && player && SaveLoad::WorldGemGeneration() == 1 &&
            ModState::AllowsGameplay() && !MapDeviceRuntime::IsUninstallCleanupArmed();
        const bool open = ready && host.IsMenuOpen();
        const auto kind = open ? host.PartnerKind() : 0;
        const auto partner = open ? host.PartnerRef() : 0;
        const auto currentWorld = world.load();
        const bool sessionChanged = ready != ready_ || open != open_ || partner != partner_ ||
            kind != kind_ || world_ != currentWorld;
        const bool wasOpen = open_;
        ready_ = ready;
        open_ = open;
        kind_ = kind;
        partner_ = partner;
        world_ = currentWorld;
        if (this == &live && sessionChanged) {
            playerOwner.store(open ? player->GetFormID() : 0);
            partnerOwner.store(partner);
            merchantContainerOwner.store(0);
        }

        const bool inventoryChanged = changed;
        std::shared_ptr<const Core::StatSnapshot> stat;
        try {
            if (open && !SaveLoad::HasPendingGen1Equipment()) stat = stats->GetSnapshot();
            Request request;
            bool ranTransaction = false;
            while (queue_.Pop(request)) {
                changed = true;
                CraftActionResult result{false, "인벤토리가 바뀌어 놓기를 취소했습니다."};
                if (stat && drops_ && !inventoryChanged && !sessionChanged &&
                    request.revision == revision_ && request.session == world_ &&
                    kind != kPartnerMerchant && kind != kPartnerPickpocket) {
                    try {
                        const auto pair = Collect(player, player, *stat, {}, &request.query);
                        const auto find = [&](const ItemKey& key) {
                            return std::ranges::find_if(pair, [&](const InventoryTile& row) {
                                return Identity(row.tile.key) == Identity(key);
                            });
                        };
                        const auto src = find(request.query.dragged);
                        const auto dst = find(request.query.target);
                        if (src != pair.end() && dst != pair.end() && request.Matches(src->tile, dst->tile) &&
                            request.query.draggedCount > 0 && request.query.draggedCount <= src->tile.count &&
                            CanUse(player, *src, *dst) &&
                            (dst->tile.role != Role::Skill || EmptyBadgeAt(dst->tile.overlay, request.query.badgeIndex)) &&
                            (this != &live || !dirty.load())) {
                            ranTransaction = true;
                            result = Execute(player, *src, *dst);
                        }
                    } catch (const std::exception& e) {
                        SKSE::log::error("Grid Inventory: transaction failed: {}", e.what());
                        result = {false, "놓기 거래를 끝내지 못했습니다. 가방을 다시 확인하세요."};
                    } catch (...) {
                        SKSE::log::error("Grid Inventory: transaction failed with an unknown exception.");
                        result = {false, "놓기 거래를 끝내지 못했습니다. 가방을 다시 확인하세요."};
                    }
                }
                if (ready) RE::SendHUDMessage::ShowHUDMessage(result.message.c_str());
                if (!result.ok) SKSE::log::info("Grid Inventory: {}", result.message);
                if (executed) *executed = std::move(result);
            }

            if (!open) {
                if (wasOpen) {
                    ++revision_;
                    publishedStat_.reset();
                    snapshots_.Publish(nullptr);
                }
                return;
            }
            // The normal stat rebuild precedes Grid's tick. A transaction may have
            // changed the equipment layer since then, so read both layers again.
            if (ranTransaction) stat = SaveLoad::RebuildStatSnapshot();
            if (!changed && !sessionChanged && stat == publishedStat_) return;
            ++revision_;
            if (!stat) {
                snapshots_.Publish(nullptr);
                publishedStat_.reset();
                host.RequestRebuild();
                return;
            }

            // This scan includes changes that cancelled a request or came from
            // a transaction. Events during the scan still set dirty.
            if (this == &live) dirty.exchange(false);
            const auto start = std::chrono::steady_clock::now();
            const auto meta = EquipmentSync::GetCurrentGearMeta();
            auto rows = Collect(player, player, *stat, meta);
            auto next = std::make_unique<Snapshot>();
            next->player = player->GetFormID();
            next->revision = revision_;
            next->session = world_;
            next->partnerKind = kind;
            next->drops = drops_;
            const auto previewStart = std::chrono::steady_clock::now();
            if (next->drops && kind != kPartnerMerchant && kind != kPartnerPickpocket) {
                std::vector<const InventoryTile*> sources;
                std::vector<ItemKey> gearTargets;
                std::vector<std::string_view> currencies;
                for (const auto& row : rows) {
                    if (!row.unambiguous) continue;
                    const auto role = row.tile.role;
                    if (role == Role::Gear) gearTargets.push_back(row.tile.key);
                    if (role == Role::Currency || role == Role::Wisdom || role == Role::Support) sources.push_back(&row);
                    if (role == Role::Currency && std::ranges::find(currencies, row.tile.contentId) == currencies.end())
                        currencies.emplace_back(row.tile.contentId);
                }
                const auto previews = PreviewGearCurrencies(player, gearTargets, currencies);
                std::size_t gearIndex = 0;
                for (auto& dst : rows) {
                    if (!dst.unambiguous) continue;
                    const auto role = dst.tile.role;
                    if (role != Role::Gear && role != Role::Token && role != Role::UnidentifiedJewel && role != Role::Skill) continue;
                    const auto gearCurrencies = role == Role::Gear
                        ? std::span<const std::string_view>(previews[gearIndex++]) : std::span<const std::string_view>{};
                    for (const auto* src : sources) {
                        const bool allowed = src->tile.role == Role::Currency
                            ? std::ranges::find(gearCurrencies, src->tile.contentId) != gearCurrencies.end()
                            : CanUse(player, *src, dst);
                        if (allowed) dst.tile.allowedSources.push_back(src->tile.key);
                    }
                    std::ranges::sort(dst.tile.allowedSources, {}, Identity);
                }
            }
            const auto previewEnd = std::chrono::steady_clock::now();

            const auto appendOwner = [&](RE::TESObjectREFR* owner) {
                if (!owner || owner == player) return;
                auto other = Collect(owner, player, *stat, meta);
                rows.insert(rows.end(), std::make_move_iterator(other.begin()), std::make_move_iterator(other.end()));
            };
            auto* other = partner ? RE::TESForm::LookupByID<RE::TESObjectREFR>(partner) : nullptr;
            appendOwner(other);
            if (kind == kPartnerMerchant && other) {
                if (auto* actor = other->As<RE::Actor>()) {
                    if (auto* faction = actor->GetVendorFaction()) {
                        auto* chest = faction->vendorData.merchantContainer;
                        if (chest && chest != other) {
                            if (this == &live) merchantContainerOwner.store(chest->GetFormID());
                            appendOwner(chest);
                        }
                    }
                }
            }
            next->tiles.reserve(rows.size());
            for (auto& row : rows) {
                row.tile.safeToDrop = row.unambiguous;
                next->tiles.push_back(std::move(row.tile));
            }
            snapshots_.Publish(std::move(next));
            publishedStat_ = stat;
            host.RequestRebuild();
            using Millis = std::chrono::duration<double, std::milli>;
            const auto ms = Millis(std::chrono::steady_clock::now() - start).count();
            spdlog::log(ms > 5.0 ? spdlog::level::info : spdlog::level::debug,
                "Grid Inventory: snapshot {} ({} tiles, {:.2f} ms, previews {:.2f} ms)",
                revision_, rows.size(), ms, Millis(previewEnd - previewStart).count());
        } catch (const std::exception& e) {
            SKSE::log::error("Grid Inventory: snapshot generation failed: {}", e.what());
            ++revision_;
            snapshots_.Publish(nullptr);
            publishedStat_ = std::move(stat);
        } catch (...) {
            SKSE::log::error("Grid Inventory: snapshot generation failed with an unknown exception.");
            ++revision_;
            snapshots_.Publish(nullptr);
            publishedStat_ = std::move(stat);
        }
    }

    void Listen(const SKSE::MessagingInterface* messaging)
    {
        if (!messaging->RegisterListener(nullptr, OnMessage)) SKSE::log::warn("Grid Inventory: listener registration failed.");
    }
    void Initialize(const Core::Gen1ItemPack* pack, const Core::DataPack* data, Core::StatEngine* engine,
        bool enabled, bool drops, std::uint32_t gearKey)
    {
        items = pack;
        gems = data;
        stats = engine;
        if (gearKey) {
            // Skyrim uses DirectInput scan codes; the high bit denotes an extended key.
            // Windows names Num Lock with the extended bit and Pause without it.
            if (gearKey == 0x45 || gearKey == 0xC5) gearKey ^= 0x80;
            const auto scan = ((gearKey & 0x7f) << 16) | ((gearKey & 0x80) << 17);
            wchar_t label[64]{};
            const auto length = REX::W32::GetKeyNameTextW(static_cast<std::int32_t>(scan), label, std::size(label));
            if (length > 0) gearKeyName = SKSE::stl::utf16_to_utf8(std::wstring_view(label, length)).value_or("");
        }
        live.SetDropsEnabled(drops);
        providerEnabled = enabled && pack;
        RegisterProvider();
    }
    void Invalidate() noexcept { dirty.store(true); }
    void InventoryChanged(std::uint32_t a, std::uint32_t b) noexcept
    {
        const auto relevant = [&](std::uint32_t owner){ return owner && (owner == a || owner == b); };
        if (relevant(playerOwner.load()) || relevant(partnerOwner.load()) || relevant(merchantContainerOwner.load())) Invalidate();
    }
    void WorldReady() noexcept { worldReady.store(true); Invalidate(); }
    void ResetWorld() noexcept { worldReady.store(false); ++world; Invalidate(); }
    bool UsesEngineRings() noexcept { return hostPresent.load(); }
    void Tick() { if (services) live.Update(*services, dirty.exchange(false)); }
}
