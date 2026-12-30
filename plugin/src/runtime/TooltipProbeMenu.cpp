#include "PCH.h"
#include "runtime/TooltipProbe.h"

#include "runtime/EquipmentSync.h"
#include "runtime/GemInventory.h"
#include "runtime/FormIds.h"
#include "core/SkyUiTooltip.h"
#include "core/GridInventory.h"
#include "runtime/ItemTracker.h"
#include "runtime/MainUpdateHook.h"
#include "runtime/UiHost.h"

namespace SkyrimPoE::Runtime::TooltipProbe
{
    namespace
    {
        using json = nlohmann::json;
        using Core::TooltipProbe::PixelRect;
        constexpr std::array kMenuNames{ RE::InventoryMenu::MENU_NAME, RE::ContainerMenu::MENU_NAME,
            RE::BarterMenu::MENU_NAME, RE::GiftMenu::MENU_NAME };
        constexpr const char* kLists = "_root.Menu_mc.inventoryLists";
        constexpr const char* kMarker = "_skyrimPoEProbeIndex";
        constexpr std::array kCardPaths{ "_root.Menu_mc.itemCard",
            "_root.Menu_mc.itemCardFadeHolder.ItemCard_mc", "_root.ItemCardFadeHolder_mc.ItemCard_mc",
            "_root.Menu_mc.ItemCardFadeHolder_mc.ItemCard_mc" };

        struct MenuRead
        {
            RE::GPtr<RE::IMenu> menu;
            RE::GFxMovieView* movie = nullptr;
            RE::ItemList* list = nullptr;
        };

        MenuRead OpenMenuRead(Menu kind)
        {
            MenuRead result;
            auto* ui = RE::UI::GetSingleton();
            if (!ui || !ui->IsMenuOpen(MenuName(kind))) return result;
            result.menu = ui->GetMenu(MenuName(kind));
            if (!result.menu || !result.menu->uiMovie) return result;
            result.movie = result.menu->uiMovie.get();
            switch (kind) {
            case Menu::Inventory: result.list = static_cast<RE::InventoryMenu*>(result.menu.get())->GetRuntimeData().itemList; break;
            case Menu::Container: result.list = static_cast<RE::ContainerMenu*>(result.menu.get())->GetRuntimeData().itemList; break;
            case Menu::Barter: result.list = static_cast<RE::BarterMenu*>(result.menu.get())->GetRuntimeData().itemList; break;
            case Menu::Gift: result.list = static_cast<RE::GiftMenu*>(result.menu.get())->GetRuntimeData().itemList; break;
            }
            return result;
        }

        RE::GFxValue Variable(RE::GFxMovieView& movie, const char* path)
        {
            RE::GFxValue value;
            movie.GetVariable(&value, path);
            return value;
        }

        RE::GFxValue Member(const RE::GFxValue& object, const char* name)
        {
            RE::GFxValue value;
            if (object.IsObject() || object.IsDisplayObject() || object.IsArray()) object.GetMember(name, &value);
            return value;
        }

        std::optional<double> Number(const RE::GFxValue& value)
        {
            if (value.IsNumber() && std::isfinite(value.GetNumber())) return value.GetNumber();
            return std::nullopt;
        }

        json Scalar(const RE::GFxValue& value)
        {
            if (const auto number = Number(value)) return *number;
            if (value.IsBool()) return value.GetBool();
            if (value.IsString() && value.GetString()) return value.GetString();
            return nullptr;
        }

        json Handle(RE::RefHandle handle)
        {
            RE::NiPointer<RE::TESObjectREFR> ref;
            RE::LookupReferenceByHandle(handle, ref);
            return { { "handle", handle }, { "form", ref ? ref->GetFormID() : 0 } };
        }

        json Partner(Menu kind, RE::IMenu& menu)
        {
            switch (kind) {
            case Menu::Container:
                return { { "target", Handle(RE::ContainerMenu::GetTargetRefHandle()) },
                    { "mode", static_cast<unsigned>(RE::ContainerMenu::GetContainerMode()) } };
            case Menu::Barter: {
                auto handle = RE::BarterMenu::GetTargetRefHandle();
                RE::NiPointer<RE::TESObjectREFR> ref;
                RE::LookupReferenceByHandle(handle, ref);
                auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                auto* faction = actor ? actor->GetVendorFaction() : nullptr;
                // NG v16.4.0 GetVendorFaction() returns its pre-calculation local pointer when vendorFaction starts null.
                if (actor && !faction) faction = actor->GetActorRuntimeData().vendorFaction;
                auto* chest = faction ? faction->vendorData.merchantContainer : nullptr;
                return { { "target", { { "handle", handle }, { "form", ref ? ref->GetFormID() : 0 } } },
                    { "merchantFaction", faction ? faction->GetFormID() : 0 },
                    { "merchantChest", chest ? chest->GetFormID() : 0 } };
            }
            case Menu::Gift:
                return { { "gifter", Handle(RE::GiftMenu::GetGifterRefHandle()) },
                    { "receiver", Handle(RE::GiftMenu::GetReceiverRefHandle()) },
                    { "playerGifting", static_cast<RE::GiftMenu&>(menu).IsPlayerGifting() } };
            default: return nullptr;
            }
        }

        json ListEntry(RE::ItemList::Item* row, std::size_t index, std::string_view menu, RE::FormID playerForm,
                       RE::FormID merchantChestForm, bool diagnostic)
        {
            auto* entry = row ? row->data.objDesc : nullptr;
            if (!entry || !entry->object) return { { "index", index }, { "error", "entry" } };
            const auto base = entry->object->GetFormID();
            const auto owner = Handle(row->data.owner);
            const auto ownerForm = owner.at("form").get<RE::FormID>();
            const auto holder = Core::SkyTooltip::RowHolder(menu, ownerForm, playerForm, merchantChestForm);
            const char* name = row->data.GetName();
            auto extras = json::array();
            if (entry->extraLists) {
                for (const auto* list : *entry->extraLists) {
                    if (!list) continue;
                    auto* uid = list->GetByType<RE::ExtraUniqueID>();
                    auto* display = list->GetByType<RE::ExtraTextDisplayData>();
                    json extra{ { "uid", uid ? uid->uniqueID : 0 }, { "baseID", uid ? uid->baseID : 0 },
                        { "count", list->GetCount() }, { "worn", list->HasType(RE::ExtraDataType::kWorn) },
                        { "wornLeft", list->HasType(RE::ExtraDataType::kWornLeft) },
                        { "temperHealth", EquipmentSync::TemperHealth(list) },
                        { "displayName", display && !display->displayName.empty() } };
                    if (uid) {
                        const Core::InventoryItemKey key{ holder, uid->uniqueID };
                        const Core::InventoryItemKey extraKey{ uid->baseID, uid->uniqueID };
                        if (diagnostic) {
                            extra["key"] = { { "owner", holder }, { "uid", uid->uniqueID }, { "base", base } };
                            extra["baseKey"] = { { "owner", uid->baseID }, { "uid", uid->uniqueID }, { "base", base } };
                        }
                        const auto describe = [base,diagnostic](const Core::InventoryItemKey& candidate) {
                            json gear, gem;
                            if (const auto record = ItemTracker::FindGen1ByKey(candidate, base)) {
                                gear = {{"fingerprint",Core::Grid::EquipmentFingerprint(*record)}};
                                if (diagnostic) {
                                    auto affixes = json::array();
                                    for (const auto& affix : record->affixes) {
                                        affixes.push_back({{"id",affix.affixId},{"values",affix.values},{"type",static_cast<unsigned>(affix.type)}});
                                    }
                                    gear.update(json{{"baseId",record->baseId},{"rarity",static_cast<unsigned>(record->rarity)},
                                        {"itemLevel",record->itemLevel},{"implicit",record->implicitValues},{"affixes",affixes}});
                                }
                            }
                            if (const auto record = GemInventory::PeekTrackedBagGem(candidate)) {
                                auto sockets = json::array();
                                for (const auto& gemInSocket : record->socketedGems) sockets.push_back(gemInSocket.gemId);
                                gem = { { "id", record->gemId }, { "instance", record->instanceId }, { "level", record->level },
                                    { "socketCount", record->socketCount }, { "socketed", sockets } };
                            }
                            return json{ { "itemTracker", gear }, { "gemInventory", gem } };
                        };
                        extra["ledger"] = describe(key);
                        const auto& ledger = extra["ledger"];
                        extra["baseMatches"] = true;
                        if (!ledger["gemInventory"].is_null()) {
                            const auto local = FormIds::ResolveLocalFormIdIfOurs(base);
                            extra["baseMatches"] = Core::SkyTooltip::MatchesGemForm(local,
                                ledger["gemInventory"]["id"].get<std::string>());
                        } else if (ledger["itemTracker"].is_null() && ItemTracker::FindGen1ByKey(key)) {
                            extra["baseMatches"] = false;
                        }
                        // Keep diagnostic comparisons against both the raw row handle and the resolved holder key.
                        if (diagnostic && (extraKey != key || uid->baseID != ownerForm))
                            extra["baseLedger"] = extraKey == key ? ledger : describe(extraKey);
                    }
                    extras.push_back(std::move(extra));
                }
            }
            return { { "index", index }, { "form", base }, { "name", name ? name : "" },
                { "quest", entry->IsQuestObject() }, { "count", row->data.GetCount() }, { "owner", owner },
                { "holder", holder }, { "extras", std::move(extras) } };
        }

        json Members(const RE::GFxValue& object, std::initializer_list<const char*> names)
        {
            auto result = json::object();
            for (const auto* name : names) result[name] = Scalar(Member(object, name));
            return result;
        }

        json Visibility(const RE::GFxValue& object)
        {
            auto parents = json::array();
            auto clip = object;
            while (clip.IsDisplayObject() && parents.size() < 24) {
                parents.push_back(Members(clip, { "_name", "_target", "_visible", "_alpha" }));
                auto parent = Member(clip, "_parent");
                if (parent == clip) break;
                clip = std::move(parent);
            }
            return parents;
        }

        bool Visible(const json& parents)
        {
            return !parents.empty() && std::ranges::none_of(parents, [](const json& node) {
                return node["_visible"] == false || (node["_alpha"].is_number() && node["_alpha"].get<double>() <= 0);
            });
        }

        json Rect(PixelRect rect) { return { rect.left, rect.top, rect.right, rect.bottom }; }
        json Rect(const RE::GRectF& rect) { return Rect(PixelRect{ rect.left, rect.top, rect.right, rect.bottom }); }

        std::optional<PixelRect> Bounds(RE::GFxValue& clip, const RE::GFxValue& relative)
        {
            RE::GFxValue result;
            if (!relative.IsDisplayObject() || !clip.Invoke("getBounds", &result, &relative, 1)) return std::nullopt;
            const auto x0 = Number(Member(result, "xMin"));
            const auto y0 = Number(Member(result, "yMin"));
            const auto x1 = Number(Member(result, "xMax"));
            const auto y1 = Number(Member(result, "yMax"));
            if (!x0 || !y0 || !x1 || !y1) return std::nullopt;
            return PixelRect{ *x0, *y0, *x1, *y1 };
        }

        struct Geometry
        {
            RE::GFxMovieView& movie;
            RE::GFxValue stage = Variable(movie, "_root");
            double scaleX = 0;
            double scaleY = 0;

            bool diagnostic = true;

            void ReadViewport(json& data)
            {
                RE::GViewport viewport;
                movie.GetViewport(&viewport);
                REX::W32::DXGI_SWAP_CHAIN_DESC backbuffer{};
                if (const auto* renderer = RE::BSGraphics::Renderer::GetRendererDataSingleton()) {
                    if (auto* swapChain = renderer->renderWindows[0].swapChain) swapChain->GetDesc(&backbuffer);
                }
                const auto width = backbuffer.bufferDesc.width;
                const auto height = backbuffer.bufferDesc.height;
                if (viewport.bufferWidth > 0) scaleX = static_cast<double>(width) / viewport.bufferWidth;
                if (viewport.bufferHeight > 0) scaleY = static_cast<double>(height) / viewport.bufferHeight;
                if (!diagnostic) {
                    data["viewport"] = {{"backbuffer",{width,height}},{"toBackbuffer",{scaleX,scaleY}}};
                    return;
                }
                data["viewport"] = { { "buffer", { viewport.bufferWidth, viewport.bufferHeight } },
                    { "region", { viewport.left, viewport.top, viewport.width, viewport.height } },
                    { "scissor", { viewport.scissorLeft, viewport.scissorTop, viewport.scissorWidth, viewport.scissorHeight } },
                    { "flags", viewport.flags.underlying() }, { "scale", viewport.scale }, { "aspect", viewport.aspectRatio },
                    { "visible", Rect(movie.GetVisibleFrameRect()) }, { "safe", Rect(movie.GetSafeRect()) },
                    { "scaleMode", static_cast<unsigned>(movie.GetViewScaleMode()) },
                    { "alignment", static_cast<unsigned>(movie.GetViewAlignment()) },
                    { "backbuffer", { width, height } }, { "toBackbuffer", { scaleX, scaleY } } };
            }

            void Candidate(json& data, const char* path, RE::GFxValue clip, std::optional<PixelRect>& choice)
            {
                json candidate{ { "path", path }, { "found", clip.IsDisplayObject() } };
                if (clip.IsDisplayObject()) {
                    auto parents = Visibility(clip);
                    const bool visible = Visible(parents);
                    candidate["parents"] = std::move(parents);
                    candidate["visible"] = visible;
                    const auto local = diagnostic ? Bounds(clip, clip) : std::nullopt;
                    const auto root = Bounds(clip, stage);
                    if (local) candidate["local"] = Rect(*local);
                    const auto target = diagnostic ? Member(clip, "_target") : RE::GFxValue{};
                    // 엔진의 TranslateToScreen·TranslateLocalToScreen은 사용자 행렬을 확인 없이 곱한다. nullptr을 넘기면 튕긴다(2026-12-07 실측).
                    RE::GMatrix2D identity;
                    if (local && target.IsString()) {
                        const RE::GPointF min(static_cast<float>(local->left), static_cast<float>(local->top));
                        const RE::GPointF max(static_cast<float>(local->right), static_cast<float>(local->bottom));
                        RE::GPointF screenMin;
                        RE::GPointF screenMax;
                        if (movie.TranslateLocalToScreen(target.GetString(), min, &screenMin, &identity) &&
                            movie.TranslateLocalToScreen(target.GetString(), max, &screenMax, &identity)) {
                            candidate["localToScreen"] = { screenMin.x, screenMin.y, screenMax.x, screenMax.y };
                        }
                    }
                    if (root) {
                        candidate["root"] = Rect(*root);
                        const auto screen = movie.TranslateToScreen(RE::GRectF(static_cast<float>(root->left),
                            static_cast<float>(root->top), static_cast<float>(root->right), static_cast<float>(root->bottom)), &identity);
                        candidate["screen"] = Rect(screen);
                        const auto pixels = Core::TooltipProbe::ToBackbuffer(
                            { screen.left, screen.top, screen.right, screen.bottom }, scaleX, scaleY);
                        if (pixels) {
                            candidate["pixels"] = Rect(*pixels);
                            if (!choice && visible && pixels->right > pixels->left && pixels->bottom > pixels->top) choice = pixels;
                        }
                    }
                }
                data.push_back(std::move(candidate));
            }
        };

        std::optional<PixelRect> CursorPoint(Geometry& geometry, json* data)
        {
            const auto x = Number(Member(geometry.stage, "_xmouse"));
            const auto y = Number(Member(geometry.stage, "_ymouse"));
            if (!x || !y) return {};
            if (data) (*data)["root"] = { *x, *y };
            RE::GMatrix2D identity;
            const auto screen = geometry.movie.TranslateToScreen(RE::GPointF(static_cast<float>(*x), static_cast<float>(*y)), &identity);
            if (data) (*data)["screen"] = { screen.x, screen.y };
            return Core::TooltipProbe::ToBackbuffer(
                { screen.x, screen.y, screen.x, screen.y }, geometry.scaleX, geometry.scaleY);
        }

        void Cursor(json& data, Geometry& geometry, const std::optional<PixelRect>& row)
        {
            if (auto* cursor = RE::MenuCursor::GetSingleton()) {
                const auto& rd = cursor->GetRuntimeData();
                data["engine"] = { { "position", { rd.cursorPosX, rd.cursorPosY } },
                    { "safeZone", { rd.safeZoneX, rd.safeZoneY } }, { "screen", { rd.screenWidthX, rd.screenWidthY } },
                    { "showCount", rd.showCursorCount } };
            }
            const auto point = CursorPoint(geometry,&data);
            if (point) {
                data["pixels"] = { point->left, point->top };
                data["overRow"] = row && point->left >= row->left && point->left <= row->right &&
                    point->top >= row->top && point->top <= row->bottom;
            }
        }

        bool ModalSignals(RE::GFxValue card, json& fields)
        {
            auto quantity = Member(card, "QuantitySlider_mc");
            if (!quantity.IsDisplayObject()) quantity = Member(card, "quantitySlider");
            const auto confirm = Member(card, "ButtonRect_mc");
            fields["quantity"] = Visibility(quantity);
            fields["confirmButtons"] = Visibility(confirm);
            fields["card"] = Members(card, { "_currentframe", "_currentlabel", "_visible", "_alpha" });
            const auto handler = Member(card, "InputHandler");
            const auto quantityHandler = Member(card, "HandleQuantityMenuInput");
            const auto confirmHandler = Member(card, "HandleConfirmMessageInput");
            const bool knownHandler = !handler.IsUndefined() && !handler.IsNull();
            fields["hasInputHandler"] = knownHandler;
            const auto quantityAlpha = Number(Member(quantity, "_alpha"));
            fields["quantityOpen"] = Visible(fields["quantity"]) &&
                ((knownHandler && handler == quantityHandler) || (quantityAlpha && *quantityAlpha == 100));
            fields["confirmOpen"] = Visible(fields["confirmButtons"]) &&
                ((knownHandler && handler == confirmHandler) || fields["card"]["_currentlabel"] == "ConfirmMessage");
            return fields["quantityOpen"] == true || fields["confirmOpen"] == true;
        }

        void MarkRows(RE::ItemList& list, const RE::GFxValue& entry, json& data, bool ready)
        {
            data["before"] = Scalar(Member(entry, kMarker));
            unsigned changed = 0;
            unsigned failed = 0;
            if (ready) {
                for (std::uint32_t i = 0; i < list.items.size(); ++i) {
                    auto* row = list.items[i];
                    if (!row || !row->obj.IsObject()) { ++failed; continue; }
                    const auto expected = static_cast<double>(i);
                    if (Number(Member(row->obj, kMarker)) == expected) continue;
                    if (row->obj.SetMember(kMarker, RE::GFxValue(expected))) ++changed;
                    else ++failed;
                }
            }
            data["written"] = changed;
            data["failed"] = failed;
            data["after"] = Scalar(Member(entry, kMarker));
        }
    }

    std::string_view MenuName(Menu menu) noexcept { return kMenuNames[static_cast<std::size_t>(menu)]; }

    nlohmann::json MenuStack()
    {
        std::vector<std::string> stack;
        if (auto* ui = RE::UI::GetSingleton()) {
            const RE::BSSpinLockGuard lock(ui->processMessagesLock);
            for (auto i = ui->menuStack.size(); i > 0; --i) {
                const auto* current = ui->menuStack[i - 1].get();
                if (!current) continue;
                const auto match = std::ranges::find_if(ui->menuMap, [current](const auto& pair) {
                    return pair.second.menu.get() == current;
                });
                stack.push_back(match == ui->menuMap.end() ? "<unknown>" : match->first.c_str());
            }
        }
        return json(stack);
    }

    void Record(const nlohmann::json& data)
    {
        SKSE::log::info("[tooltipprobe] {}", data.dump(-1, ' ', false, json::error_handler_t::replace));
    }

    std::optional<std::pair<double,double>> CurrentCursor(Menu menu, double scaleX, double scaleY)
    {
        auto read = OpenMenuRead(menu);
        if (!read.movie || !read.list || !read.list->root.IsDisplayObject()) return {};
        Geometry geometry{*read.movie};
        geometry.scaleX = scaleX;
        geometry.scaleY = scaleY;
        if (const auto point = CursorPoint(geometry,nullptr)) return std::pair{point->left,point->top};
        return {};
    }

    Sample Capture(Menu kind, bool allRows, bool diagnostic)
    {
        Sample result;
        auto& data = result.data;
        const auto* main = RE::Main::GetSingleton();
        const auto menuName = MenuName(kind);
        data = { { "kind", "sample" }, { "menu", menuName }, { "thread", REX::W32::GetCurrentThreadId() },
            { "mainThread", main ? main->threadID : 0 }, { "frame", MainUpdateHook::EngineFrameCount() },
            { "hook", "beforeMainUpdate" } };
        auto read = OpenMenuRead(kind);
        if (!read.menu) { data["error"] = "menu"; return result; }
        if (!read.movie) { data["error"] = "movie"; return result; }
        if (!read.list || !read.list->root.IsDisplayObject()) { data["error"] = "listRoot"; return result; }
        auto& list = *read.list;
        auto& root = list.root;
        const auto index = Number(Member(root, "selectedIndex"));
        const auto validIndex = index && *index >= 0 && *index < list.items.size() && std::trunc(*index) == *index;
        auto* selected = validIndex ? list.GetSelectedItem() : nullptr;
        result.ready = !list.updatePending;
        result.selected = selected && selected->data.objDesc && selected->data.objDesc->object;
        data["items"] = list.items.size();
        data["updatePending"] = list.updatePending;
        if (diagnostic || kind == Menu::Barter) data["partner"] = Partner(kind, *read.menu);
        if (diagnostic) data["menuStack"] = MenuStack();
        const auto merchantChestForm = kind == Menu::Barter ? data.at("partner").at("merchantChest").get<RE::FormID>() : 0;
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const auto playerForm = player ? player->GetFormID() : 0;
        data["selectedIndex"] = index ? json(*index) : json();
        auto entry = Member(root, "selectedEntry");
        data["selectedEntry"] = Members(entry, { "text", "count", "formId", "itemId", "filterFlag", "equipState", "clipIndex", "enabled" });
        const auto inventoryLists = Variable(*read.movie, kLists);
        data["hasEntry"] = entry.IsObject();
        const auto filter = Member(Member(inventoryLists, "_nameFilter"), "filterText");
        const auto searchField = Member(Member(inventoryLists, "searchWidget"), "textField");
        data["searching"] = (filter.IsString() && filter.GetString() && *filter.GetString()) ||
            Scalar(Member(searchField, "type")) == "input";
        if (diagnostic) {
            const auto categories = Member(inventoryLists, "categoryList");
            data["category"] = Members(categories, { "selectedIndex", "dividerIndex", "activeSegment", "disableInput" });
            data["category"]["entry"] = Members(Member(categories, "selectedEntry"), { "text", "flag" });
            data["tab"] = Members(Member(inventoryLists, "tabBar"), { "activeTab" });
            data["sort"] = Members(Member(root, "layout"), { "activeColumnIndex", "activeColumnState", "layoutUpdateCount" });
        }
        MarkRows(list, entry, data["marker"], diagnostic && result.ready);
        bool matched = false;
        if (selected && result.ready && entry.IsObject() && selected->obj.IsObject()) {
            // Separate GFx wrappers may refer to the same ActionScript object. A stale
            // index on a previous row cannot pass both reads of this transient marker.
            const bool same = selected->obj == entry;
            const bool witnessed = same || (selected->obj.SetMember(kMarker, RE::GFxValue(-1.0)) &&
                                             Number(Member(entry, kMarker)) == -1.0);
            if (!same || Number(Member(selected->obj, kMarker)) != index)
                selected->obj.SetMember(kMarker, RE::GFxValue(*index));
            data["marker"]["after"] = Scalar(Member(entry, kMarker));
            matched = witnessed && data["marker"]["after"] == data["selectedIndex"];
        }
        data["marker"]["match"] = matched;
        const auto ledgerAt = std::chrono::steady_clock::now();
        if (result.selected)
            data["row"] = ListEntry(selected, static_cast<std::size_t>(*index), menuName, playerForm,
                                    merchantChestForm, diagnostic);
        else data["error"] = list.updatePending ? "updatePending" : !selected ? "selection" : "entry";
        result.ledgerMs = std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-ledgerAt).count();
        if (allRows && result.ready) {
            auto rows = json::array();
            for (std::uint32_t i = 0; i < list.items.size(); ++i)
                rows.push_back(ListEntry(list.items[i], i, menuName, playerForm, merchantChestForm, true));
            data["rows"] = std::move(rows);
        }

        Geometry geometry{ *read.movie };
        geometry.diagnostic = diagnostic;
        geometry.ReadViewport(data);
        auto& cards = data["cardCandidates"] = json::array();
        auto& lists = data["listCandidates"] = json::array();
        auto& rows = data["rowCandidates"] = json::array();
        auto& modals = data["modalCandidates"] = json::object();
        for (const auto* path : kCardPaths) {
            const auto card = Variable(*read.movie, path);
            geometry.Candidate(cards, path, card, result.rectangles[0]);
            if (card.IsDisplayObject()) result.modal |= ModalSignals(card, modals[path]);
            if (!diagnostic && result.rectangles[0]) break;
        }
        std::optional<PixelRect> panel;
        if (diagnostic) {
            for (const auto* path : { "_root.Menu_mc.inventoryLists.panelContainer", kLists })
                geometry.Candidate(lists, path, Variable(*read.movie, path), panel);
        }
        geometry.Candidate(lists, "ItemList.root", root, result.rectangles[1]);
        auto clip = Member(root, "selectedClip");
        geometry.Candidate(rows, "selectedClip", clip, result.rectangles[2]);
        if (const auto clipIndex = Number(Member(entry, "clipIndex")); !result.rectangles[2] && clipIndex && *clipIndex >= 0) {
            RE::GFxValue byIndex;
            const RE::GFxValue argument(*clipIndex);
            root.Invoke("getClipByIndex", &byIndex, &argument, 1);
            geometry.Candidate(rows, "getClipByIndex(selectedEntry.clipIndex)", byIndex, result.rectangles[2]);
        }
        if (allRows) {
            const auto count = Number(Member(Member(root, "_entryClipManager"), "clipCount"));
            data["clipCount"] = count ? json(*count) : json();
            auto clips = json::array();
            for (int i = 0; count && i < *count && i < 1024; ++i) {
                const RE::GFxValue argument(static_cast<double>(i));
                RE::GFxValue listClip;
                root.Invoke("getClipByIndex", &listClip, &argument, 1);
                auto fields = Members(listClip, { "itemIndex", "_name" });
                fields["clip"] = i;
                fields["visible"] = Visible(Visibility(listClip));
                clips.push_back(std::move(fields));
            }
            data["clips"] = std::move(clips);
        }
        Cursor(data["cursor"], geometry, result.rectangles[2]);
        data["isMouseDrivenNav"] = Scalar(Member(root, "isMouseDrivenNav"));
        data["modal"] = result.modal;
        return result;
    }

    std::optional<int> FindRow(const Sample& sample, const Core::InventoryItemKey& key, std::uint32_t base)
    {
        if (!sample.data.contains("rows")) return std::nullopt;
        for (const auto& row : sample.data.at("rows")) {
            if (!row.contains("extras") || row.at("form") != base) continue;
            for (const auto& extra : row.at("extras")) {
                if (extra.at("uid") == key.uniqueId && (extra.at("baseID") == key.ownerFormId ||
                        row.at("owner").at("form") == key.ownerFormId)) return row.at("index").get<int>();
            }
        }
        return std::nullopt;
    }

    bool Select(Menu kind, int index)
    {
        auto read = OpenMenuRead(kind);
        if (!read.list || !read.list->root.IsDisplayObject() || read.list->updatePending ||
            index < 0 || static_cast<std::size_t>(index) >= read.list->items.size()) return false;
        auto& root = read.list->root;
        const RE::GFxValue value(static_cast<double>(index));
        // BasicList exposes an AS property setter. ScrollingList's internal method is the fallback.
        if (root.SetMember("selectedIndex", value) && Number(Member(root, "selectedIndex")) == index) return true;
        return root.Invoke("doSetSelectedIndex", std::array{ value, RE::GFxValue(1.0) }) &&
            Number(Member(root, "selectedIndex")) == index;
    }

    bool ChangeList(Menu kind, ListAction action)
    {
        auto read = OpenMenuRead(kind);
        if (!read.movie || !read.list || !read.list->root.IsDisplayObject() || read.list->updatePending) return false;
        auto lists = Variable(*read.movie, kLists);
        if (!lists.IsDisplayObject()) return false;
        if (action == ListAction::SwitchSide) {
            auto tabs = Member(lists, "tabBar");
            const auto before = Number(Member(tabs, "activeTab"));
            return tabs.IsDisplayObject() && tabs.Invoke("tabToggle") &&
                (!before || Number(Member(tabs, "activeTab")) != before);
        }
        if (action == ListAction::Category) {
            auto categories = Member(lists, "categoryList");
            const auto index = Number(Member(categories, "selectedIndex"));
            if (!categories.IsDisplayObject() || !index) return false;
            return categories.SetMember("selectedIndex", RE::GFxValue(*index + 1)) &&
                Number(Member(categories, "selectedIndex")) != index;
        }
        auto layout = Member(read.list->root, "layout");
        if (!layout.IsObject()) return false;
        const auto active = Number(Member(layout, "activeColumnIndex"));
        const auto count = Number(Member(layout, "columnCount"));
        if (!active || !count || *count < 2) return false;
        if (action == ListAction::Reverse) {
            const auto state = Number(Member(layout, "activeColumnState"));
            return layout.Invoke("selectColumn", std::array{ RE::GFxValue(*active) }) &&
                (!state || Number(Member(layout, "activeColumnState")) != state);
        }
        for (int offset = 1; offset < *count && offset < 64; ++offset) {
            const auto column = std::fmod(*active + offset, *count);
            if (layout.Invoke("selectColumn", std::array{ RE::GFxValue(column) }) &&
                Number(Member(layout, "activeColumnIndex")) != active) return true;
        }
        return false;
    }

    bool TryQuantityMenu(Menu menu, int count)
    {
        const auto read = OpenMenuRead(menu);
        if (!read.movie || count < 2) return false;
        for (const auto* path : kCardPaths) {
            auto card = Variable(*read.movie, path);
            if (card.IsDisplayObject() && Visible(Visibility(card)) &&
                card.Invoke("ShowQuantityMenu", std::array{ RE::GFxValue(static_cast<double>(count)) })) return true;
        }
        return false;
    }

    bool SetConfirmation(Menu menu, bool open)
    {
        const auto read = OpenMenuRead(menu);
        if (!read.movie) return false;
        for (const auto* path : kCardPaths) {
            auto card = Variable(*read.movie,path);
            if (!card.IsDisplayObject() || !Visible(Visibility(card))) continue;
            if (open) return card.Invoke("ShowConfirmMessage",std::array{RE::GFxValue("툴팁 표시 시험")});
            return card.Invoke("HideConfirmMessage");
        }
        return false;
    }

    bool CloseQuantityMenu(Menu menu)
    {
        const auto read = OpenMenuRead(menu);
        if (!read.movie) return false;
        for (const auto* path : kCardPaths) {
            auto card = Variable(*read.movie, path);
            if (card.IsDisplayObject() && card.Invoke("HideQuantityMenu", std::array{ RE::GFxValue(true) })) return true;
        }
        return false;
    }
}
