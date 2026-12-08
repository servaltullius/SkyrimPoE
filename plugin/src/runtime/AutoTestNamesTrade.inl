        struct NamesTradePiece
        {
            NamesProbeItem item;
            std::optional<Core::Gen1ItemRecord> gear;
            std::uint64_t gem = 0;
        };

        enum class NamesTradeAction { Check, Transfer };
        struct NamesTradeTask
        {
            Tip::Menu menu;
            int side;
            std::size_t piece;
            NamesTradeAction action;
        };

        constexpr std::array kNamesTradeTasks{
            NamesTradeTask{ Tip::Menu::Barter, 1, 0, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Barter, 1, 2, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Barter, 1, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, 0, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, 1, 1, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Barter, 1, 2, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, 0, 2, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Container, 1, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Container, 1, 2, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Container, 0, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Container, 0, 2, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Inventory, 1, 1, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Inventory, 1, 2, NamesTradeAction::Check }
        };

        struct NamesTradeScene
        {
            enum class Step { Travel, Prepare, Menus, DeferPrepare, DeferOpen, DeferWait, DeferClosed, Drop, Pickup,
                GemPrepare, GemDrop, GemPickup };
            Step step = Step::Travel;
            Clock::time_point since;
            Clock::time_point switchedAt;
            std::array<NamesTradePiece, 3> pieces;
            std::array<NamesTradePiece, 2> deferred;
            NamesTradePiece picked;
            // Floor gems run one at a time: [0] keeps its applied name, [1] is dropped unnamed.
            std::array<NamesTradePiece, 2> floorGems;
            std::size_t floorGem = 0;
            RE::ObjectRefHandle chest, floor;
            std::optional<Tip::Menu> open;
            std::size_t task = 0;
            bool transferring = false;
            bool rowsConfirmed = false;
            int sourceCount = 0;
            int targetCount = 0;
            int playerGold = 0;
            std::uint64_t frame = 0;
        } g_namesTrade;

        constexpr RE::FormID kNamesMerchant = 0x0001A672;  // Belethor's placed reference
        constexpr RE::FormID kNamesMerchantFaction = 0x0009CAF5;
        constexpr RE::FormID kNamesMerchantChest = 0x0009CAF9;

        void NamesTradeStep(NamesTradeScene::Step step)
        {
            g_namesTrade.step = step;
            g_namesTrade.since = Clock::now();
            g_namesTrade.frame = MainUpdateHook::EngineFrameCount();
        }

        bool NamesTradeGear(RE::PlayerCharacter& player, NamesTradePiece& piece, RE::TESBoundObject* base,
            Core::Gen1Rarity rarity, unsigned seed, bool named)
        {
            const auto given = NamesGiveGear(player, base, rarity, seed, named);
            if (!given) return false;
            piece.item = NamesFixture(*given);
            const auto entry = ItemTracker::FindGen1NameEntry(piece.item.key);
            if (!entry) return false;
            piece.gear = entry->gen1Record;
            return !named || NamesNamedFixture(player, piece.item);
        }

        bool NamesTradeGem(RE::PlayerCharacter& player, NamesTradePiece& piece)
        {
            const auto gem = NamesNewGem(player, kProbeSpark, 2, false, &piece.item);
            if (!gem || !NamesGemMatches(player, piece.item, 2)) return false;
            piece.gem = gem->instanceId;
            return true;
        }

        std::optional<Core::InventoryItemKey> NamesDestination(const NamesTradePiece& piece, RE::TESObjectREFR& owner)
        {
            const auto form = piece.item.base->GetFormID();
            const auto ownerId = owner.GetFormID();
            std::optional<Core::InventoryItemKey> key;
            if (piece.gear) {
                for (const auto& entry : ItemTracker::TakeSnapshotForSave()) {
                    if (entry.isWorld || entry.key.ownerFormId != ownerId || entry.record.baseFormId != form ||
                        entry.gen1Record != piece.gear) continue;
                    if (key) return {};
                    key = entry.key;
                }
            } else {
                for (const auto& entry : GemInventory::TakeSnapshotForSave()) {
                    if (entry.isWorld || entry.key.ownerFormId != ownerId || entry.baseFormId != form ||
                        entry.gem.instanceId != piece.gem) continue;
                    if (key) return {};
                    key = entry.key;
                }
            }
            return key;
        }

        bool NamesTradeLedger(const NamesTradePiece& piece, RE::TESObjectREFR& owner)
        {
            if (!piece.gear) {
                const auto entry = GemInventory::FindTrackedGemNameEntry(piece.item.key);
                return entry && entry->gem.instanceId == piece.gem && NamesGemMatches(owner, piece.item, 2);
            }
            const auto entry = ItemTracker::FindGen1NameEntry(piece.item.key);
            return entry && entry->gen1Record == piece.gear && entry->appliedName == piece.item.name &&
                NamesNamedFixture(owner, piece.item);
        }

        bool NamesTradeMove(NamesTradePiece& piece, RE::TESObjectREFR& from, RE::TESObjectREFR& to)
        {
            const auto key = NamesDestination(piece, to);
            if (!key || NamesExtra(from, piece.item) || (piece.gear ?
                    ItemTracker::FindGen1NameEntry(piece.item.key).has_value() :
                    GemInventory::FindTrackedGemNameEntry(piece.item.key).has_value())) return false;
            const auto old = piece.item.key;
            piece.item.key = *key;
            NamesObserve("item moved", { { "base", piece.item.base->GetFormID() }, { "name", piece.item.name },
                { "before", {old.ownerFormId, old.uniqueId} }, { "after", {key->ownerFormId, key->uniqueId} } });
            return true;
        }

        void CloseNamesTradeMenu(Tip::Menu menu)
        {
            if (auto* queue = RE::UIMessageQueue::GetSingleton())
                queue->AddMessage(RE::BSFixedString(Tip::MenuName(menu)), RE::UI_MESSAGE_TYPE::kForceHide, nullptr);
        }

        bool NamesTradeMenu(RE::UI& ui, Tip::Menu menu, RE::Actor& vendor, RE::TESObjectREFR& chest)
        {
            auto& scene = g_namesTrade;
            if (scene.open && *scene.open != menu) {
                if (ui.IsMenuOpen(Tip::MenuName(*scene.open))) {
                    CloseNamesTradeMenu(*scene.open);
                    return false;
                }
                scene.open.reset();
            }
            if (!scene.open) {
                scene.open = menu;
                switch (menu) {
                case Tip::Menu::Barter: RE::BarterMenu::OpenMenu(&vendor); break;
                case Tip::Menu::Container: RE::ContainerMenu::OpenMenu(&chest, RE::ContainerMenu::ContainerMode::kLoot); break;
                case Tip::Menu::Inventory:
                    if (auto* queue = RE::UIMessageQueue::GetSingleton())
                        queue->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                    break;
                default: break;
                }
                return false;
            }
            return ui.IsMenuOpen(Tip::MenuName(menu));
        }

        bool NamesTradePage(const Tip::Sample& sample, const NamesTradePiece& piece, int index, bool owned)
        {
            const auto& item = piece.item;
            const auto& row = sample.data.at("row");
            if (row.at("holder") != item.key.ownerFormId || row.at("count") != 1 ||
                sample.data.at("selectedEntry").at("text") != item.name ||
                sample.data.at("marker").at("match") != true) return false;
            const auto applied = SkyUiTooltip::Applied();
            if (!applied.is_object() || applied.at("row") != index || applied.at("form") != item.base->GetFormID() ||
                applied.at("holder") != item.key.ownerFormId || applied.at("visible") != true) return false;
            const auto& text = applied.at("text").get_ref<const std::string&>();
            const auto footer = Core::SkyTooltip::Footer(owned, !piece.gear, false, SkyUiTooltip::GearKey());
            if (!text.starts_with(item.name + "\n") || (!footer.empty() && !text.ends_with(footer))) return false;
            if (!piece.gear) return text.contains("\n젬 레벨 2\n") && text.contains("\n보조 소켓 2칸\n");
            const auto* pack = EquipmentSync::Gen1Items();
            const auto payload = pack ? Core::BuildGen1EquipmentPayload(*pack, *piece.gear) : std::nullopt;
            if (!payload || !text.starts_with(item.name + "\n" + payload->at("name").get<std::string>() + "\n"))
                return false;
            for (const auto& affix : payload->at("affixes")) {
                auto option = affix.value("textKo", std::string{});
                if (option.empty()) option = affix.value("text", std::string{});
                if (option.empty() || !text.contains(option)) return false;
            }
            return !payload->at("affixes").empty();
        }

        bool NamesTradeTransfer(RE::UI& ui, Tip::Menu menu)
        {
            if (menu == Tip::Menu::Barter) {
                const auto view = ui.GetMenu<RE::BarterMenu>();
                // SkyUI's sale/buy callback passes the current selected item and quantity to ItemSelect.
                return view && view->GetRuntimeData().root.IsObject() &&
                    view->GetRuntimeData().root.Invoke("doTransaction", std::array{ RE::GFxValue(1.0) });
            }
            const auto view = ui.GetMenu<RE::ContainerMenu>();
            return view && view->GetRuntimeData().root.IsObject() &&
                view->GetRuntimeData().root.Invoke("startItemTransfer");
        }

        void TickNamesTradeMenus(RE::PlayerCharacter& player, RE::UI& ui, RE::Actor& vendor,
            RE::TESObjectREFR& vendorChest, RE::TESObjectREFR& chest)
        {
            auto& scene = g_namesTrade;
            if (scene.task == kNamesTradeTasks.size()) {
                if (scene.open && ui.IsMenuOpen(Tip::MenuName(*scene.open))) {
                    CloseNamesTradeMenu(*scene.open);
                    return;
                }
                scene.open.reset();
                NamesTradeStep(NamesTradeScene::Step::DeferPrepare);
                return;
            }
            const auto& task = kNamesTradeTasks[scene.task];
            auto& piece = scene.pieces[task.piece];
            auto& partner = task.menu == Tip::Menu::Barter ? vendorChest : chest;
            auto& from = task.side == 1 ? static_cast<RE::TESObjectREFR&>(player) : partner;
            auto& to = task.side == 1 ? partner : static_cast<RE::TESObjectREFR&>(player);
            if (!NamesTradeMenu(ui, task.menu, vendor, chest)) return;
            auto* gold = task.menu == Tip::Menu::Barter ? RE::TESForm::LookupByID<RE::TESObjectMISC>(0x0000000F) : nullptr;
            if (scene.transferring) {
                if (NamesItemCount(to, piece.item.base) != scene.targetCount + 1) return;
                const bool otherOk = NamesTradeLedger(scene.pieces[0], player);
                const bool goldOk = !gold || (task.side == 1 ? player.GetItemCount(gold) > scene.playerGold :
                    player.GetItemCount(gold) < scene.playerGold);
                if (!otherOk || !goldOk || NamesItemCount(from, piece.item.base) != scene.sourceCount - 1) {
                    FinishAndScheduleQuit("거래 수량·골드 또는 같은 기본형 비선택품 불일치.");
                    return;
                }
                if (!NamesTradeMove(piece, from, to)) return;
                if (!NamesTradeLedger(piece, to)) {
                    FinishAndScheduleQuit("선택한 UID의 이동 후 이름 또는 추적 기록 불일치.");
                    return;
                }
                scene.transferring = false;
                ++scene.task;
                NamesTradeStep(NamesTradeScene::Step::Menus);
                return;
            }
            const auto sample = Tip::Capture(task.menu, true);
            if (!sample.ready || sample.modal) return;
            if (task.menu == Tip::Menu::Barter &&
                (sample.data.at("partner").at("target").at("form") != vendor.GetFormID() ||
                    sample.data.at("partner").at("merchantChest") != vendorChest.GetFormID())) return;
            if (task.menu == Tip::Menu::Container && sample.data.at("partner").at("target").at("form") != chest.GetFormID())
                return;
            if (task.menu != Tip::Menu::Inventory) {
                const auto& side = task.menu == Tip::Menu::Barter ? sample.data.at("tab").at("activeTab") :
                    sample.data.at("category").at("activeSegment");
                if (!side.is_number()) return;
                if (side != task.side) {
                    const auto now = Clock::now();
                    if (now - scene.switchedAt >= std::chrono::milliseconds(400)) {
                        scene.switchedAt = now;
                        (void)Tip::ChangeList(task.menu, Tip::ListAction::SwitchSide);
                    }
                    return;
                }
            }
            if (!scene.rowsConfirmed) {
                const auto a = NamesProbeRow(sample, scene.pieces[0].item);
                const auto b = NamesProbeRow(sample, scene.pieces[1].item);
                const auto gem = NamesProbeRow(sample, scene.pieces[2].item);
                if (!a || !b || !gem || a == b || a == gem || b == gem) return;
                scene.rowsConfirmed = true;
                NamesObserve("barter sell rows", { { "magic", *a }, { "rare", *b }, { "gem", *gem } });
            }
            const auto index = NamesProbeRow(sample, piece.item);
            if (!index) return;
            if (!sample.selected || sample.data.at("selectedIndex") != *index) {
                (void)Tip::Select(task.menu, *index);
                return;
            }
            if (!NamesTradePage(sample, piece, *index, &from == &player) || !NamesTradeLedger(piece, from)) return;
            NamesObserve("trade selection", { { "menu", Tip::MenuName(task.menu) }, { "side", task.side },
                { "item", NamesIdentity(piece.item) }, { "text", SkyUiTooltip::Applied().at("text") } });
            if (task.action == NamesTradeAction::Transfer) {
                scene.sourceCount = NamesItemCount(from, piece.item.base);
                scene.targetCount = NamesItemCount(to, piece.item.base);
                if (gold) scene.playerGold = player.GetItemCount(gold);
                if (!NamesTradeTransfer(ui, task.menu)) {
                    FinishAndScheduleQuit("선택한 줄의 SkyUI 거래 호출 실패.");
                    return;
                }
                scene.transferring = true;
            } else {
                ++scene.task;
            }
            NamesTradeStep(NamesTradeScene::Step::Menus);
        }

        bool NamesUnapplied(RE::TESObjectREFR& owner, const NamesTradePiece& piece)
        {
            const auto* extra = NamesExtra(owner, piece.item);
            if (!extra || extra->HasType<RE::ExtraTextDisplayData>()) return false;
            if (piece.gear) {
                const auto entry = ItemTracker::FindGen1NameEntry(piece.item.key);
                return entry && entry->gen1Record == piece.gear && entry->appliedName.empty();
            }
            const auto entry = GemInventory::FindTrackedGemNameEntry(piece.item.key);
            return entry && entry->gem.instanceId == piece.gem && entry->appliedName.empty();
        }

        bool NamesDeferredFixture(RE::PlayerCharacter& player, RE::TESObjectREFR& chest)
        {
            auto& scene = g_namesTrade;
            auto& gear = scene.deferred[0];
            auto& gem = scene.deferred[1];
            if (!NamesTradeGear(player, gear, scene.pieces[0].item.base, Core::Gen1Rarity::Magic, 442, false) ||
                !NamesTradeGem(player, gem)) return false;
            for (auto& piece : scene.deferred) {
                auto* extra = NamesExtra(player, piece.item);
                if (!extra) return false;
                player.RemoveItem(piece.item.base, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, extra, &chest);
            }
            return true;
        }

        bool NamesWaitDeferred(RE::PlayerCharacter& player, RE::TESObjectREFR& chest)
        {
            for (auto& piece : g_namesTrade.deferred) {
                if (piece.item.key.ownerFormId != player.GetFormID()) continue;
                if (!NamesTradeMove(piece, player, chest)) return false;
                if (piece.gear) {
                    if (!NamesUnapplied(chest, piece)) return false;
                } else {
                    const auto gem = GemInventory::FindTrackedGemNameEntry(piece.item.key);
                    auto* extra = NamesExtra(chest, piece.item);
                    if (!gem || !extra || !extra->RemoveByType(RE::ExtraDataType::kTextDisplayData)) return false;
                    GemInventory::SetTrackedGemAppliedName(piece.item.key, *gem, {});
                }
            }
            return std::ranges::all_of(g_namesTrade.deferred, [&](const auto& piece) { return NamesUnapplied(chest, piece); });
        }

        bool NamesRefreshObserved(RE::PlayerCharacter& player, NamesTradePiece& piece)
        {
            if (!piece.gear) return NamesGemMatches(player, piece.item, 2);
            const CraftActionResult result{ .ok = true, .resultBaseFormId = piece.item.base->GetFormID(), .resultKey = piece.item.key };
            return CheckNamedGear(player, result, piece.gear->rarity).has_value();
        }

        bool NamesFloorGemFixture(RE::PlayerCharacter& player, NamesTradePiece& piece, bool named)
        {
            if (!NamesTradeGem(player, piece)) return false;
            if (named) return true;
            const auto gem = GemInventory::FindTrackedGemNameEntry(piece.item.key);
            auto* extra = NamesExtra(player, piece.item);
            if (!gem || !extra || !extra->RemoveByType(RE::ExtraDataType::kTextDisplayData)) return false;
            GemInventory::SetTrackedGemAppliedName(piece.item.key, *gem, {});
            return NamesUnapplied(player, piece);
        }

        bool NamesFloorGemState(RE::TESObjectREFR& floor, const NamesTradePiece& piece, const TrackedGemEntry& entry, bool named)
        {
            if (entry.gem.instanceId != piece.gem) return false;
            if (!named) return entry.appliedName.empty() && !floor.extraList.HasType<RE::ExtraTextDisplayData>();
            // The engine copies the inventory name onto the dropped reference; the ledger keeps the same applied name.
            return entry.appliedName == piece.item.name && floor.extraList.HasType<RE::ExtraTextDisplayData>() &&
                NamesString(floor.extraList.GetDisplayName(piece.item.base)) == piece.item.name;
        }

        void TickNamesTrade(RE::PlayerCharacter& player, RE::UI& ui)
        {
            auto& scene = g_namesTrade;
            using enum NamesTradeScene::Step;
            auto* vendor = RE::TESForm::LookupByID<RE::Actor>(kNamesMerchant);
            auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(kNamesMerchantFaction);
            auto* vendorChest = faction ? faction->vendorData.merchantContainer : nullptr;
            if (!vendor || vendor->IsDeleted() || vendor->IsDisabled() || vendor->IsDead() || !vendorChest ||
                vendorChest->GetFormID() != kNamesMerchantChest || vendorChest->IsDeleted()) {
                FinishAndScheduleQuit("기준 세이브에서 벨레쏘어와 거래 상자를 확인하지 못했습니다.");
                return;
            }
            if (scene.since != Clock::time_point{} && Clock::now() - scene.since > std::chrono::seconds(18)) {
                FinishAndScheduleQuit(std::format("거래·지연 보정 단계 {} / 선택 {} / 바닥 젬 {} 시간 초과.",
                    static_cast<unsigned>(scene.step), scene.task, scene.floorGem));
                return;
            }
            if (scene.step == Travel) {
                if (!NamesNormalLoad() || !vendor->GetParentCell()) {
                    FinishAndScheduleQuit("거래 준비: 기준 세이브 또는 상인 셀 불일치.");
                    return;
                }
                SkyUiTooltip::ObservePage();
                player.MoveTo(vendor);
                NamesTradeStep(Prepare);
                return;
            }
            if (scene.step == Prepare) {
                if (player.GetParentCell() != vendor->GetParentCell() || !vendor->Is3DLoaded() || !IsPlayerReadyInWorld()) return;
                auto* dagger = RE::TESForm::LookupByID<RE::TESObjectWEAP>(0x00013986);
                auto* chestBase = RE::TESForm::LookupByID<RE::TESObjectCONT>(kProbeChestBase);
                auto* gold = RE::TESForm::LookupByID<RE::TESObjectMISC>(0x0000000F);
                if (!dagger || !chestBase || !gold ||
                    !NamesTradeGear(player, scene.pieces[0], dagger, Core::Gen1Rarity::Magic, 430, true) ||
                    !NamesTradeGear(player, scene.pieces[1], dagger, Core::Gen1Rarity::Rare, 431, true) ||
                    !NamesTradeGem(player, scene.pieces[2])) {
                    FinishAndScheduleQuit("동일 기본형 매직·희귀 장비와 Lv.2 젬 준비 실패.");
                    return;
                }
                const auto chest = player.PlaceObjectAtMe(chestBase, false);
                if (!chest) {
                    FinishAndScheduleQuit("교환 상자 생성 실패.");
                    return;
                }
                auto position = player.GetPosition();
                position.x += 96.0f * std::sin(player.GetAngleZ());
                position.y += 96.0f * std::cos(player.GetAngleZ());
                chest->SetPosition(position);
                scene.chest = chest->CreateRefHandle();
                player.AddObjectToContainer(gold, nullptr, 1000, nullptr);  // 단검 되사기 예산
                NamesTradeStep(Menus);
                return;
            }
            const auto chest = scene.chest.get();
            if (!chest) {
                FinishAndScheduleQuit("교환 상자 참조 누락.");
                return;
            }
            switch (scene.step) {
            case Menus:
                TickNamesTradeMenus(player, ui, *vendor, *vendorChest, *chest);
                break;
            case DeferPrepare:
                if (!NamesDeferredFixture(player, *chest)) FinishAndScheduleQuit("미개명 장비·젬 준비 실패.");
                else NamesTradeStep(DeferOpen);
                break;
            case DeferOpen:
                if (!NamesWaitDeferred(player, *chest) || !NamesTradeMenu(ui, Tip::Menu::Container, *vendor, *chest)) break;
                for (const auto& piece : scene.deferred)
                    chest->RemoveItem(piece.item.base, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer,
                        NamesExtra(*chest, piece.item), &player);
                NamesTradeStep(DeferWait);
                break;
            case DeferWait:
                if (!ui.IsMenuOpen(RE::ContainerMenu::MENU_NAME)) {
                    FinishAndScheduleQuit("지연 보정 관측 전에 ContainerMenu가 닫혔습니다.");
                    break;
                }
                if (MainUpdateHook::EngineFrameCount() < scene.frame + 3) break;
                for (auto& piece : scene.deferred) {
                    if (piece.item.key.ownerFormId != player.GetFormID() && !NamesTradeMove(piece, *chest, player)) return;
                    if (!NamesUnapplied(player, piece)) {
                        FinishAndScheduleQuit("ContainerMenu가 열린 동안 이름이 적용됐거나 추적 실물이 사라졌습니다.");
                        return;
                    }
                }
                NamesObserve("names deferred while menu open", { { "frames", MainUpdateHook::EngineFrameCount() - scene.frame } });
                CloseNamesTradeMenu(Tip::Menu::Container);
                NamesTradeStep(DeferClosed);
                break;
            case DeferClosed:
                if (ui.IsMenuOpen(RE::ContainerMenu::MENU_NAME) || ui.IsMenuOpen(RE::InventoryMenu::MENU_NAME) ||
                    ui.IsMenuOpen(RE::BarterMenu::MENU_NAME)) break;
                scene.open.reset();
                if (!std::ranges::all_of(scene.deferred,
                        [&](auto& piece) { return NamesRefreshObserved(player, piece); })) break;
                if (!NamesTradeGear(player, scene.picked, scene.pieces[0].item.base, Core::Gen1Rarity::Rare, 443, false) ||
                    !NamesUnapplied(player, scene.picked)) {
                    FinishAndScheduleQuit("미개명 바닥 줍기 픽스처 준비 실패.");
                    break;
                }
                scene.floor = player.DropObject(scene.picked.item.base, NamesExtra(player, scene.picked.item), 1);
                if (!scene.floor) FinishAndScheduleQuit("미개명 장비 바닥 투하 실패.");
                else NamesTradeStep(Drop);
                break;
            case Drop: {
                const auto floor = scene.floor.get();
                if (!floor || MainUpdateHook::EngineFrameCount() <= scene.frame) break;
                const auto stamp = NamesKey(floor->extraList);
                const auto entry = ItemTracker::FindGen1NameEntry(stamp, true);
                if (!entry) break;
                if (entry->gen1Record != scene.picked.gear || !entry->appliedName.empty() ||
                    floor->extraList.HasType<RE::ExtraTextDisplayData>()) {
                    FinishAndScheduleQuit("바닥 장비의 미개명 실물·추적 기록 불일치.");
                    break;
                }
                scene.picked.item.key = stamp;
                player.PickUpObject(floor.get(), 1, false, false);
                NamesTradeStep(Pickup);
                break;
            }
            case Pickup: {
                const auto key = NamesDestination(scene.picked, player);
                if (!key || ItemTracker::FindGen1NameEntry(scene.picked.item.key, true)) break;
                auto picked = scene.picked;
                picked.item.key = *key;
                if (NamesRefreshObserved(player, picked)) {
                    NamesObserve("floor relink and naming", { { "worldUid", scene.picked.item.key.uniqueId },
                        { "playerUid", key->uniqueId } });
                    NamesTradeStep(GemPrepare);
                }
                break;
            }
            case GemPrepare: {
                auto& piece = scene.floorGems[scene.floorGem];
                const bool named = scene.floorGem == 0;
                if (!NamesFloorGemFixture(player, piece, named)) {
                    FinishAndScheduleQuit(named ? "이름 붙은 바닥 젬 픽스처 준비 실패." : "미개명 바닥 젬 픽스처 준비 실패.");
                    break;
                }
                scene.floor = player.DropObject(piece.item.base, NamesExtra(player, piece.item), 1);
                if (!scene.floor) FinishAndScheduleQuit("젬 바닥 투하 실패.");
                else NamesTradeStep(GemDrop);
                break;
            }
            case GemDrop: {
                auto& piece = scene.floorGems[scene.floorGem];
                const auto floor = scene.floor.get();
                if (!floor) {
                    FinishAndScheduleQuit(std::format("바닥 젬 {} 참조가 줍기 전에 사라졌습니다.", scene.floorGem));
                    break;
                }
                if (MainUpdateHook::EngineFrameCount() <= scene.frame) break;
                const auto stamp = NamesKey(floor->extraList);
                const auto entry = GemInventory::FindTrackedGemNameEntry(stamp, true);
                if (!entry) break;
                if (!NamesFloorGemState(*floor, piece, *entry, scene.floorGem == 0)) {
                    FinishAndScheduleQuit(std::format("바닥 젬 {}의 이름 실물·추적 기록 불일치.", scene.floorGem));
                    break;
                }
                piece.item.key = stamp;
                player.PickUpObject(floor.get(), 1, false, false);
                NamesTradeStep(GemPickup);
                break;
            }
            case GemPickup: {
                auto& piece = scene.floorGems[scene.floorGem];
                const auto key = NamesDestination(piece, player);
                if (!key || GemInventory::FindTrackedGemNameEntry(piece.item.key, true)) break;
                auto picked = piece;
                picked.item.key = *key;
                if (!NamesGemMatches(player, picked.item, 2)) {
                    // Relink only schedules naming for an empty applied name, so a named gem cannot recover later.
                    if (scene.floorGem == 0) FinishAndScheduleQuit("이름 붙은 바닥 젬이 줍기 재연결 뒤 이름을 잃었습니다.");
                    break;
                }
                const auto entry = GemInventory::FindTrackedGemNameEntry(*key);
                NamesObserve(scene.floorGem == 0 ? "floor named gem relink" : "floor gem relink and naming",
                    { { "worldUid", piece.item.key.uniqueId }, { "playerUid", key->uniqueId },
                        { "name", entry ? entry->appliedName : std::string{} } });
                piece = picked;
                if (++scene.floorGem < scene.floorGems.size()) NamesTradeStep(GemPrepare);
                else CompleteNamesExtra();
                break;
            }
            default: break;
            }
        }

        void FinishNamesExtra(const std::string& reason)
        {
            const bool trade = g_cfg.namesExtraMode == "names-trade";
            const auto step = trade ? static_cast<unsigned>(g_namesTrade.step) : static_cast<unsigned>(g_namesSave.step);
            if (!g_namesSave.passed) LogInfo(std::format("{} 실패 단계 {}: {}", g_cfg.namesExtraMode, step, reason));
            if (!trade) return;
            CloseTooltipMenus(true);
            CloseNamesTradeMenu(Tip::Menu::Barter);
        }
