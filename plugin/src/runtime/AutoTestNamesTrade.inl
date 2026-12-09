        struct NamesTradePiece
        {
            NamesProbeItem item;
            std::optional<Core::Gen1ItemRecord> gear;
            std::uint64_t gem = 0;
        };

        enum class NamesTradePartner { Vendor, VendorInventory, Adrianne, Risaad, Chest, Follower, Mannequin, VendorNoChest };

        constexpr bool NamesVendorActorInventory(NamesTradePartner partner)
        {
            return partner == NamesTradePartner::VendorInventory || partner == NamesTradePartner::VendorNoChest;
        }
        struct NamesExtraMerchant
        {
            std::string_view name;
            RE::FormID reference;
            RE::FormID chest;
        };

        constexpr NamesExtraMerchant kNamesAdrianne{ "에이드리안 아베니치", 0x0001A67C, 0x0009CAFE };
        constexpr NamesExtraMerchant kNamesRisaad{ "리'사드", 0x00074340, 0x0007434C };

        constexpr const NamesExtraMerchant* NamesExtraMerchantFor(NamesTradePartner partner)
        {
            switch (partner) {
            case NamesTradePartner::Adrianne: return &kNamesAdrianne;
            case NamesTradePartner::Risaad: return &kNamesRisaad;
            default: return nullptr;
            }
        }

        // Bounce: the partner hands the item straight back. Settle: close the menu and let the partner's AI or
        // script act on what it holds, then check the names again. Modal: raise the item card's quantity slider and
        // confirmation box in the barter menu and check that the tooltip steps aside and comes back.
        enum class NamesTradeAction {
            Check, Transfer, Bounce, Settle, Modal, StockVendorInventory, StockPlainDagger, CheckPlainDagger, RestoreVendorChest
        };
        struct NamesTradeTask
        {
            Tip::Menu menu;
            NamesTradePartner partner;
            int side;
            std::size_t piece;
            NamesTradeAction action;
        };

        constexpr std::array kNamesTradeTasks{
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Vendor, 1, 0, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Vendor, 1, 2, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Vendor, 1, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Vendor, 0, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Vendor, 1, 1, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Vendor, 1, 2, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Vendor, 0, 2, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Vendor, 1, 0, NamesTradeAction::Modal },
            // Stock the actor with both pieces and check both buy rows before buying either piece back.
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorInventory, 1, 1, NamesTradeAction::StockVendorInventory },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorInventory, 1, 2, NamesTradeAction::StockVendorInventory },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorInventory, 0, 1, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorInventory, 0, 2, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorInventory, 0, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorInventory, 0, 2, NamesTradeAction::Transfer },
            // Repeat the actor-inventory trade without the faction's chest, with a UID-free dagger as a control.
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorNoChest, 1, 1, NamesTradeAction::StockVendorInventory },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorNoChest, 1, 2, NamesTradeAction::StockVendorInventory },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorNoChest, 1, 1, NamesTradeAction::StockPlainDagger },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorNoChest, 0, 1, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorNoChest, 0, 2, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorNoChest, 0, 1, NamesTradeAction::CheckPlainDagger },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorNoChest, 0, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorNoChest, 0, 2, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::VendorNoChest, 0, 1, NamesTradeAction::RestoreVendorChest },
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Chest, 1, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Chest, 1, 2, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Chest, 0, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Chest, 0, 2, NamesTradeAction::Transfer },
            // Companion (kNPCMode): give the rare dagger and the gem, close the menu so her AI may equip, take both back.
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Follower, 1, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Follower, 1, 2, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Follower, 0, 1, NamesTradeAction::Settle },
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Follower, 0, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Follower, 0, 2, NamesTradeAction::Transfer },
            // Mannequin (kNPCMode): MannequinActivatorSCRIPT equips armour by base form, and shows a message box and
            // then hands anything else back to the player with RemoveItem by base form.
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Mannequin, 1, 3, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Mannequin, 1, 2, NamesTradeAction::Bounce },
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Mannequin, 0, 3, NamesTradeAction::Settle },
            NamesTradeTask{ Tip::Menu::Container, NamesTradePartner::Mannequin, 0, 3, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Inventory, NamesTradePartner::Chest, 1, 1, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Inventory, NamesTradePartner::Chest, 1, 2, NamesTradeAction::Check },
            NamesTradeTask{ Tip::Menu::Inventory, NamesTradePartner::Chest, 1, 3, NamesTradeAction::Check }
        };

        constexpr std::array kNamesExtraMerchantTasks{
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Adrianne, 1, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Adrianne, 0, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Risaad, 1, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Risaad, 0, 1, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Risaad, 1, 2, NamesTradeAction::Transfer },
            NamesTradeTask{ Tip::Menu::Barter, NamesTradePartner::Risaad, 0, 2, NamesTradeAction::Transfer }
        };

        struct NamesTradeScene
        {
            enum class Step { Travel, Prepare, Gather, Menus, DeferPrepare, DeferOpen, DeferWait, DeferClosed, Drop, Pickup,
                GemPrepare, GemDrop, GemPickup, MerchantTravel, MerchantPrepare, MerchantMenus };
            Step step = Step::Travel;
            Clock::time_point since;
            Clock::time_point switchedAt;
            Clock::time_point dismissedAt;
            // [0] magic dagger, [1] rare dagger, [2] Lv.2 gem, [3] magic armour for the mannequin.
            std::array<NamesTradePiece, 4> pieces;
            std::array<NamesTradePiece, 2> deferred;
            NamesTradePiece picked;
            // Floor gems run one at a time: [0] keeps its applied name, [1] is dropped unnamed.
            std::array<NamesTradePiece, 2> floorGems;
            std::size_t floorGem = 0;
            NamesTradePiece showcaseGem;  // names-showcase-write only: a Lv.3 gem beside the Lv.2 ones
            std::optional<std::uint32_t> controls;  // last seen player control flags, logged when they change
            std::optional<std::uint32_t> startControls;  // the flags the scene started with
            std::optional<std::uint32_t> barterControls;  // the flags before the scene opened BarterMenu
            RE::ObjectRefHandle chest, floor, mannequin;
            std::optional<Tip::Menu> open;
            NamesTradePartner openPartner = NamesTradePartner::Chest;
            std::size_t task = 0;
            bool transferring = false;
            bool rowsConfirmed = false;
            bool bounceLeft = false;
            bool bounceMessage = false;
            bool equipCalled = false;     // the companion settle has passed its equip step (called or skipped)
            bool wornBeforeCall = false;  // she already wore the dagger when the settle came to equip it
            int modalStage = 0;
            int modalIndex = -1;  // the plain steel dagger stack's row on the barter sell tab
            int modalCount = 0;
            int modalHiddenFrames = 0;
            Clock::time_point modalSelectAt;
            std::string_view vendorInventoryWait;
            json vendorInventoryObservation;
            RE::TESObjectREFR* detachedVendorChest = nullptr;
            NamesTradePiece vendorPlainDagger;
            std::string partnerMismatch;  // the last barter sample whose partner or chest did not match yet
            int merchantMoves = 0;        // extra moves to a merchant who walked on after the first one
            Clock::time_point merchantMoveAt;
            int sourceCount = 0;
            int targetCount = 0;
            int playerGold = 0;
            std::uint64_t frame = 0;
            std::uint64_t settleFrame = 0;
            std::uint64_t bounceBackFrame = 0;
            std::uint64_t readyFrame = 0;
            // Piece keys when the settle began, so a re-key anywhere during the wait is reported.
            std::array<Core::InventoryItemKey, 4> settleKeys{};
        } g_namesTrade;

        constexpr RE::FormID kNamesMerchant = 0x0001A672;  // Belethor's placed reference
        constexpr RE::FormID kNamesMerchantFaction = 0x0009CAF5;
        constexpr RE::FormID kNamesMerchantChest = 0x0009CAF9;
        constexpr RE::FormID kNamesGold = 0x0000000F;
        constexpr RE::FormID kNamesFollower = 0x000A2C94;   // Lydia's placed reference (HousecarlWhiterunRef)
        constexpr RE::FormID kNamesMannequin = 0x00089A85;  // PlayerHouseMannequin, MannequinActivatorSCRIPT
        constexpr RE::FormID kNamesArmour = 0x00012E49;     // ArmorIronCuirass
        constexpr std::uint64_t kNamesSettleFrames = 120;
        constexpr std::uint64_t kNamesNpcReadyFrames = 600;
        constexpr std::uint64_t kNamesBounceRelinkFrames = 30;
        constexpr int kNamesMerchantMoves = 5;  // extra moves to a merchant who is loaded but too far away
        // A box counts as hiding the tooltip only after this many frames in a row with no card shown or applied, so
        // a one-frame gap while the tooltip re-measures cannot pass for it.
        constexpr int kNamesModalHiddenFrames = 10;
        constexpr std::string_view kNamesVendorInventoryMissingRow = "상인 액터 자기 인벤토리 물건이 구매 탭에 없음";
        constexpr auto kNamesWearWait = std::chrono::seconds(12);
        // The companion's wear is checked this long after the equip call; time rather than frames keeps it under the
        // 18 s step limit on a slow machine.
        constexpr auto kNamesEquipGap = std::chrono::seconds(2);

        // Turn back on the player controls that were on in `before` and are off now, and say which.
        std::uint32_t RestoreNamesControls(std::uint32_t before)
        {
            const auto lost = before & ~NamesPlayerControls();
            auto* map = RE::ControlMap::GetSingleton();
            if (lost && map) map->ToggleControls(static_cast<RE::ControlMap::UEFlag>(lost), true, false);
            return lost;
        }

        struct NamesTradePartners
        {
            RE::Actor& vendor;
            RE::TESObjectREFR& vendorChest;
            RE::TESObjectREFR& chest;
            // Only the Gather and Menus steps use these; TickNamesTrade checks them there.
            RE::Actor* follower;
            RE::Actor* mannequin;

            static bool Npc(NamesTradePartner partner)
            {
                return partner == NamesTradePartner::Follower || partner == NamesTradePartner::Mannequin;
            }

            RE::Actor& NpcRef(NamesTradePartner partner) const
            {
                return partner == NamesTradePartner::Follower ? *follower : *mannequin;
            }

            // The ordinary barter tasks trade with the merchant chest.
            RE::TESObjectREFR& Holder(NamesTradePartner partner) const
            {
                if (partner == NamesTradePartner::Vendor) return vendorChest;
                if (NamesVendorActorInventory(partner)) return vendor;
                return Npc(partner) ? static_cast<RE::TESObjectREFR&>(NpcRef(partner)) : chest;
            }
        };

        bool NamesNpcNear(RE::PlayerCharacter& player, RE::Actor& actor)
        {
            return actor.GetParentCell() == player.GetParentCell() &&
                actor.GetPosition().GetDistance(player.GetPosition()) <= 400.0f;
        }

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

        // Once the scene's BarterMenu has closed, give back the controls it took (kMainFour on 2026-12-09).
        void RestoreNamesBarterControls()
        {
            auto& scene = g_namesTrade;
            if (!scene.barterControls || scene.open != Tip::Menu::Barter) return;
            const auto lost = RestoreNamesControls(*scene.barterControls);
            NamesObserve("barter controls", { { "before", std::format("{:08X}", *scene.barterControls) },
                { "lost", std::format("{:08X}", lost) }, { "after", std::format("{:08X}", NamesPlayerControls()) } });
            scene.barterControls.reset();
        }

        bool RestoreNamesVendorChest()
        {
            auto& saved = g_namesTrade.detachedVendorChest;
            if (!saved) return true;
            auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(kNamesMerchantFaction);
            if (faction) faction->vendorData.merchantContainer = saved;
            const bool restored = faction && faction->vendorData.merchantContainer == saved;
            const auto restoredId = restored ? saved->GetFormID() : 0;
            if (restored) saved = nullptr;
            NamesObserve("vendor no chest restored", { { "faction", kNamesMerchantFaction },
                { "merchantChest", restoredId }, { "restored", restored } });
            return restored;
        }

        bool PrepareNamesExtraMerchant(RE::Actor& vendor, RE::TESObjectREFR& vendorChest, const NamesExtraMerchant& merchant)
        {
            // In NG v16.4.0 the first GetVendorFaction() can compute the faction and still return null.
            (void)vendor.GetVendorFaction();
            const auto* faction = vendor.GetActorRuntimeData().vendorFaction;
            const auto* chest = faction ? faction->vendorData.merchantContainer : nullptr;
            const auto chestId = chest ? chest->GetFormID() : 0;
            const auto factionId = faction ? faction->GetFormID() : 0;
            const auto* cell = vendor.GetParentCell();
            const auto cellId = cell ? cell->GetFormID() : 0;
            const auto* calendar = RE::Calendar::GetSingleton();
            const auto gameHour = calendar ? json(calendar->GetHour()) : json{};
            if (chestId != merchant.chest) {
                FinishAndScheduleQuit(std::format(
                    "{}의 상인 세력 {:08X} 물건 상자 불일치(기대 {:08X}, 실제 {:08X}, GameHour {}, 부모 셀 {:08X}).",
                    merchant.name, factionId, merchant.chest, chestId, gameHour.dump(), cellId));
                return false;
            }
            auto* gold = RE::TESForm::LookupByID<RE::TESObjectMISC>(kNamesGold);
            if (!gold) {
                FinishAndScheduleQuit(std::format("{}의 거래를 준비할 골드 기본형을 찾지 못했습니다.", merchant.name));
                return false;
            }
            NamesObserve("merchant ready", { { "vendor", merchant.reference }, { "vendorFaction", factionId },
                { "merchantChest", chestId }, { "gameHour", gameHour }, { "parentCell", cellId },
                { "chestGold", NamesItemCount(vendorChest, gold) } });
            vendorChest.AddObjectToContainer(gold, nullptr, 500, nullptr);
            return true;
        }

        bool NamesTradeMenu(RE::UI& ui, Tip::Menu menu, NamesTradePartner partner, RE::TESObjectREFR& holder, RE::Actor& vendor)
        {
            auto& scene = g_namesTrade;
            if (scene.open && (*scene.open != menu || scene.openPartner != partner)) {
                if (ui.IsMenuOpen(Tip::MenuName(*scene.open))) {
                    CloseNamesTradeMenu(*scene.open);
                    return false;
                }
                RestoreNamesBarterControls();
                scene.open.reset();
            }
            if (!scene.open) {
                scene.open = menu;
                scene.openPartner = partner;
                switch (menu) {
                case Tip::Menu::Barter:
                    // Opening it outside dialogue turns kMainFour off, and the force-hide close never turns it back.
                    if (!scene.barterControls) scene.barterControls = NamesPlayerControls();
                    RE::BarterMenu::OpenMenu(&vendor);
                    break;
                case Tip::Menu::Container:
                    RE::ContainerMenu::OpenMenu(&holder, NamesTradePartners::Npc(partner) ?
                        RE::ContainerMenu::ContainerMode::kNPCMode : RE::ContainerMenu::ContainerMode::kLoot);
                    break;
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

        bool NamesWorn(RE::TESObjectREFR& owner, const NamesTradePiece& piece)
        {
            const auto* extra = NamesExtra(owner, piece.item);
            return extra && (extra->HasType<RE::ExtraWorn>() || extra->HasType<RE::ExtraWornLeft>());
        }

        // What the partner actually holds of the piece's base form, for a wear failure report.
        json NamesEquipState(RE::Actor& actor, const NamesTradePiece& piece)
        {
            json lists = json::array();
            if (auto* changes = actor.GetInventoryChanges(); changes && changes->entryList) {
                for (auto* entry : *changes->entryList) {
                    if (!entry || entry->object != piece.item.base || !entry->extraLists) continue;
                    for (auto* extra : *entry->extraLists) {
                        if (!extra) continue;
                        const auto key = NamesKey(*extra);
                        lists.push_back({ { "key", { key.ownerFormId, key.uniqueId } }, { "worn", extra->HasType<RE::ExtraWorn>() },
                            { "wornLeft", extra->HasType<RE::ExtraWornLeft>() } });
                    }
                }
            }
            const auto* right = actor.GetEquippedObject(false);
            const auto* left = actor.GetEquippedObject(true);
            return { { "expected", { piece.item.key.ownerFormId, piece.item.key.uniqueId } },
                { "right", right ? right->GetFormID() : 0 }, { "left", left ? left->GetFormID() : 0 },
                { "lists", lists }, { "ai", actor.IsAIEnabled() } };
        }

        void NamesTradeNext()
        {
            auto& scene = g_namesTrade;
            scene.transferring = scene.bounceLeft = scene.bounceMessage = false;
            scene.equipCalled = scene.wornBeforeCall = false;
            scene.modalStage = scene.modalCount = scene.modalHiddenFrames = 0;
            scene.modalIndex = -1;
            scene.vendorInventoryWait = {};
            scene.vendorInventoryObservation = nullptr;
            scene.partnerMismatch.clear();
            scene.settleFrame = scene.bounceBackFrame = scene.readyFrame = 0;
            ++scene.task;
            NamesTradeStep(scene.step);
        }

        // FollowerEquipControl, in the test profile, blocks weapon equips on followers that it did not make, outside
        // combat. On 2026-12-10 the same ActorEquipManager call only unequipped her sword with it on, and with it off put
        // the dagger in her right hand at once with its name and ledger kept. So the call and her wear are made and
        // required only without it; with it the call would leave her empty-handed, in the NT7 save too.
        bool NamesFollowerEquipControlLoaded()
        {
            return REX::W32::GetModuleHandleW(L"FollowerEquipControl.dll") != nullptr;
        }

        // Equips the dagger on the companion once, unless she already wears it or FollowerEquipControl would block it,
        // and checks her wear one gap later.
        void TickNamesCompanionEquip(RE::Actor& holder, NamesTradePiece& target, const json& held)
        {
            auto& scene = g_namesTrade;
            if (!scene.equipCalled) {
                auto* equip = RE::ActorEquipManager::GetSingleton();
                auto* extra = NamesExtra(holder, target.item);
                if (!equip || !extra) {
                    FinishAndScheduleQuit("동료에게 단검을 입힐 장비 관리자 또는 단검 실물을 찾지 못했습니다.");
                    return;
                }
                scene.equipCalled = true;
                scene.wornBeforeCall = NamesWorn(holder, target);
                if (!scene.wornBeforeCall && !NamesFollowerEquipControlLoaded())
                    equip->EquipObject(&holder, target.item.base, extra, 1, nullptr, false, true, false, true);
                return;
            }
            if (Clock::now() - scene.since < kNamesEquipGap) return;
            const bool worn = NamesWorn(holder, target);
            const bool blocker = NamesFollowerEquipControlLoaded();
            if (!worn && !blocker) {
                FinishAndScheduleQuit(std::format("동료가 단검을 {}초 안에 들지 않았습니다: {}", kNamesEquipGap.count(),
                    NamesEquipState(holder, target).dump()));
                return;
            }
            NamesObserve("companion settled", { { "holder", holder.GetFormID() }, { "held", held },
                { "frames", MainUpdateHook::EngineFrameCount() - scene.settleFrame }, { "worn", worn },
                { "wornBeforeCall", scene.wornBeforeCall }, { "followerEquipControl", blocker },
                { "equipCalled", !scene.wornBeforeCall && !blocker },
                { "equip", NamesEquipState(holder, target) } });
            NamesTradeNext();
        }

        // With the menu closed the mannequin script equips the armour, and that wear is required. The companion gets the
        // dagger from the equip step above. Every item the partner holds must keep its name and ledger entry throughout.
        void TickNamesTradeSettle(RE::UI& ui, const NamesTradeTask& task, RE::Actor& holder)
        {
            auto& scene = g_namesTrade;
            if (scene.open && ui.IsMenuOpen(Tip::MenuName(*scene.open))) {
                CloseNamesTradeMenu(*scene.open);
                return;
            }
            scene.open.reset();
            if (ui.IsMenuOpen(RE::ContainerMenu::MENU_NAME) || ui.IsMenuOpen(RE::MessageBoxMenu::MENU_NAME)) return;
            const auto frame = MainUpdateHook::EngineFrameCount();
            if (!scene.settleFrame) {
                scene.settleFrame = frame;
                std::ranges::transform(scene.pieces, scene.settleKeys.begin(), [](const auto& piece) { return piece.item.key; });
                NamesTradeStep(NamesTradeScene::Step::Menus);  // the wear wait below runs on a fresh step clock
                return;
            }
            json held = json::array();
            for (std::size_t i = 0; i < scene.pieces.size(); ++i) {
                auto& piece = scene.pieces[i];
                if (piece.item.key.ownerFormId != holder.GetFormID()) continue;
                // Equipping must not cost the item its UID; if the ledger moved anyway, report where it went.
                const auto key = NamesDestination(piece, holder);
                auto current = piece;
                if (key) current.item.key = *key;
                if (!key || !NamesTradeLedger(current, holder)) {
                    FinishAndScheduleQuit(std::format("메뉴를 닫은 뒤 {:08X}가 가진 물건의 이름 또는 추적 기록이 바뀌었습니다.",
                        holder.GetFormID()));
                    return;
                }
                held.push_back({ { "item", NamesIdentity(current.item) }, { "rekeyed", current.item.key != scene.settleKeys[i] },
                    { "worn", NamesWorn(holder, current) } });
                piece = current;
            }
            if (held.empty()) {
                FinishAndScheduleQuit(std::format("{:08X}가 가진 시험물이 없습니다.", holder.GetFormID()));
                return;
            }
            auto& target = scene.pieces[task.piece];
            if (task.partner != NamesTradePartner::Mannequin) {
                TickNamesCompanionEquip(holder, target, held);
                return;
            }
            if (!NamesWorn(holder, target)) {
                if (Clock::now() - scene.since > kNamesWearWait)
                    FinishAndScheduleQuit(std::format("마네킹이 방어구를 {}초 안에 입지 않았습니다: {}", kNamesWearWait.count(),
                        NamesEquipState(holder, target).dump()));
                return;
            }
            if (frame < scene.settleFrame + kNamesSettleFrames) return;
            NamesObserve("mannequin settled", { { "holder", holder.GetFormID() }, { "held", held },
                { "frames", frame - scene.settleFrame }, { "worn", true }, { "equip", NamesEquipState(holder, target) } });
            NamesTradeNext();
        }

        // The mannequin script shows its message box (a latent Show) and only then returns the item by base form.
        void TickNamesTradeBounce(RE::PlayerCharacter& player, RE::UI& ui, NamesTradePiece& piece,
            RE::TESObjectREFR& from, RE::TESObjectREFR& to)
        {
            auto& scene = g_namesTrade;
            const auto toCount = NamesItemCount(to, piece.item.base);
            const auto fromCount = NamesItemCount(from, piece.item.base);
            const bool held = toCount == scene.targetCount + 1 && fromCount == scene.sourceCount - 1;
            if (held) scene.bounceLeft = true;
            if (ui.IsMenuOpen(RE::MessageBoxMenu::MENU_NAME)) {
                const auto now = Clock::now();
                if (now - scene.dismissedAt >= std::chrono::milliseconds(400)) {
                    scene.dismissedAt = now;
                    // The script's Show() keeps the gem on the mannequin until the box closes, so only a box seen
                    // while the mannequin still holds it counts as that message; any other box is just dismissed.
                    if (held) scene.bounceMessage = true;
                    NamesObserve("bounce message box", { { "mannequinHoldsGem", held } });
                    RE::MessageBoxMenu::SelectOption(0);
                }
                return;
            }
            if (!scene.bounceLeft || toCount != scene.targetCount || fromCount != scene.sourceCount) return;
            const auto frame = MainUpdateHook::EngineFrameCount();
            if (!scene.bounceBackFrame) scene.bounceBackFrame = frame;
            const auto key = NamesDestination(piece, from);
            if (!key) {
                // A base-form RemoveItem that left the UID behind would hand back a plain, untracked gem.
                if (frame > scene.bounceBackFrame + kNamesBounceRelinkFrames)
                    FinishAndScheduleQuit("마네킹이 돌려준 젬이 추적 장부와 다시 연결되지 않았습니다.");
                return;
            }
            if (!scene.bounceMessage) {
                FinishAndScheduleQuit("마네킹이 방어구 전용 메시지 상자 없이 젬을 돌려줬습니다.");
                return;
            }
            auto back = piece;
            back.item.key = *key;
            if (!NamesTradeLedger(back, from) || !NamesTradeLedger(scene.pieces[0], player)) {
                FinishAndScheduleQuit("마네킹이 돌려준 젬의 이름 또는 추적 기록 불일치.");
                return;
            }
            NamesObserve("mannequin bounce", { { "item", NamesIdentity(back.item) },
                { "before", { piece.item.key.ownerFormId, piece.item.key.uniqueId } }, { "message", scene.bounceMessage } });
            piece = back;
            NamesTradeNext();
        }

        // SkyUI's item card raises the quantity slider and the confirmation box inside the barter menu itself, and the
        // tooltip must step aside for both and come back once they close (plan 3.4). The tooltip test checks this in
        // the inventory and container menus; this does it for barter, on the sell tab's stack of plain steel daggers,
        // which shows a "PoE 옵션 없음" tooltip so its hiding means something.
        void TickNamesTradeModal(const Tip::Sample& sample, RE::PlayerCharacter& player)
        {
            auto& scene = g_namesTrade;
            const auto applied = SkyUiTooltip::Applied();
            const bool shownOnRow = SkyUiTooltip::Shown() && applied.is_object() && applied.at("row") == scene.modalIndex;
            const auto selectRow = [&] {
                if (sample.selected && sample.data.at("selectedIndex") == scene.modalIndex) return true;
                if (Clock::now() - scene.modalSelectAt >= std::chrono::milliseconds(400)) {
                    scene.modalSelectAt = Clock::now();
                    (void)Tip::Select(Tip::Menu::Barter, scene.modalIndex);
                }
                return false;
            };
            const auto advance = [&](int stage) {
                scene.modalStage = stage;
                scene.modalHiddenFrames = 0;
                NamesTradeStep(NamesTradeScene::Step::Menus);
            };
            // True once the box has kept the tooltip hidden, with no card applied, for kNamesModalHiddenFrames frames.
            const auto hiddenLongEnough = [&] {
                if (!sample.modal || SkyUiTooltip::Shown() || !applied.is_null()) {
                    scene.modalHiddenFrames = 0;
                    return false;
                }
                return ++scene.modalHiddenFrames >= kNamesModalHiddenFrames;
            };
            switch (scene.modalStage) {
            case 0: {
                if (scene.modalIndex < 0) {
                    // The sell tab's rows can trail the tab switch by a frame, so a missing row waits for the next
                    // sample; the step limit reports it if it never appears.
                    auto* dagger = RE::TESForm::LookupByID<RE::TESObjectWEAP>(kSteelDaggerId);
                    const auto plain = dagger ? NamesString(dagger->GetName()) : std::string{};
                    for (const auto& row : sample.data.at("rows")) {
                        if (!row.contains("form") || row.at("form") != kSteelDaggerId ||
                            row.at("owner").at("form") != player.GetFormID() || row.value("count", 0) < 2 ||
                            row.value("name", std::string{}) != plain) continue;
                        scene.modalIndex = row.at("index").get<int>();
                        scene.modalCount = row.at("count").get<int>();
                        break;
                    }
                    if (scene.modalIndex < 0) return;
                }
                if (sample.modal || !selectRow() || !shownOnRow) return;
                if (!Tip::TryQuantityMenu(Tip::Menu::Barter, scene.modalCount)) {
                    FinishAndScheduleQuit("상인 메뉴 수량 창 열기 실패.");
                    return;
                }
                advance(1);
                return;
            }
            case 1:
                if (!hiddenLongEnough()) return;
                NamesObserve("barter quantity box", { { "row", scene.modalIndex }, { "count", scene.modalCount },
                    { "hiddenFrames", scene.modalHiddenFrames } });
                if (!Tip::CloseQuantityMenu(Tip::Menu::Barter)) {
                    FinishAndScheduleQuit("상인 메뉴 수량 창 닫기 실패.");
                    return;
                }
                advance(2);
                return;
            case 2:
                if (sample.modal || !selectRow() || !shownOnRow) return;
                if (!Tip::SetConfirmation(Tip::Menu::Barter, true)) {
                    FinishAndScheduleQuit("상인 메뉴 거래 확인 창 열기 실패.");
                    return;
                }
                advance(3);
                return;
            case 3:
                if (!hiddenLongEnough()) return;
                NamesObserve("barter confirmation box", { { "row", scene.modalIndex },
                    { "hiddenFrames", scene.modalHiddenFrames } });
                if (!Tip::SetConfirmation(Tip::Menu::Barter, false)) {
                    FinishAndScheduleQuit("상인 메뉴 거래 확인 창 닫기 실패.");
                    return;
                }
                advance(4);
                return;
            default:
                if (sample.modal || !selectRow() || !shownOnRow) return;
                NamesObserve("barter modal tooltip back", { { "row", scene.modalIndex } });
                NamesTradeNext();
                return;
            }
        }

        std::string NamesVendorInventoryLabel(const NamesTradePiece& piece, bool noChest, bool plainDagger = false)
        {
            const auto kind = plainDagger ? "이름 없는 강철 단검" : piece.gear ? "희귀 단검" : "젬";
            return std::format("벨레쏘어 {} — {}({})", noChest ? "물건 상자 없음" : "자기 인벤토리", kind, piece.item.name);
        }

        bool NamesCloseVendorInventoryMenu(RE::UI& ui)
        {
            auto& scene = g_namesTrade;
            if (ui.IsMenuOpen(RE::BarterMenu::MENU_NAME)) {
                scene.vendorInventoryWait = "상인 메뉴 닫기";
                CloseNamesTradeMenu(Tip::Menu::Barter);
                return false;
            }
            RestoreNamesBarterControls();
            scene.open.reset();
            return true;
        }

        void TickNamesStockVendorInventory(RE::PlayerCharacter& player, NamesTradePiece& piece, RE::Actor& vendor, bool noChest)
        {
            auto& scene = g_namesTrade;
            if (!scene.transferring) {
                auto* extra = NamesExtra(player, piece.item);
                if (!extra || !NamesTradeLedger(piece, player)) {
                    FinishAndScheduleQuit(NamesVendorInventoryLabel(piece, noChest) + " 옮기기 전 플레이어 UID·장부·이름 불일치.");
                    return;
                }
                player.RemoveItem(piece.item.base, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, extra, &vendor);
                scene.transferring = true;
                scene.vendorInventoryWait = "액터로 옮긴 뒤 UID 장부 이동 확인";
                NamesTradeStep(scene.step);
                return;
            }
            if (!NamesTradeMove(piece, player, vendor)) return;
            if (!NamesTradeLedger(piece, vendor)) {
                FinishAndScheduleQuit(NamesVendorInventoryLabel(piece, noChest) + " 액터로 옮긴 뒤 UID·장부·이름 불일치.");
                return;
            }
            json stocked{ { "vendor", vendor.GetFormID() }, { "item", NamesIdentity(piece.item) } };
            if (piece.gear) {
                stocked["worn"] = NamesWorn(vendor, piece);
                stocked["equipState"] = NamesEquipState(vendor, piece);
            }
            NamesObserve(noChest ? "vendor no chest stocked" : "vendor inventory stocked", stocked);
            NamesTradeNext();
        }

        std::optional<int> NamesVendorInventoryRow(const Tip::Sample& sample, const NamesProbeItem& item)
        {
            const auto base = item.base->GetFormID();
            if (item.key.IsValid()) {
                if (const auto index = Tip::FindRow(sample, item.key, base)) return index;
            }
            // A named row with missing or changed UID data still needs to be reported and checked. SkyUI keeps both
            // tabs' rows in one list, so only the merchant's side (row owner handle 0) counts: the player's own
            // stack of plain steel daggers has the same name and cannot be selected on the buy tab.
            const auto& rows = sample.data.at("rows");
            const auto named = std::ranges::find_if(rows, [&](const json& row) {
                return row.contains("form") && row.at("form") == base && row.at("name") == item.name &&
                    row.at("owner").at("handle") == 0;
            });
            if (named == rows.end()) return {};
            return named->at("index").get<int>();
        }

        json NamesVendorInventoryIdentity(const NamesTradePiece& piece, bool plainDagger)
        {
            if (!plainDagger) return NamesIdentity(piece.item);
            return { { "base", kSteelDaggerId }, { "name", piece.item.name } };
        }

        bool NamesVendorInventoryPage(const Tip::Sample& sample, const NamesTradePiece& piece, int index, RE::Actor& vendor,
            RE::FormID expectedChest, bool plainDagger)
        {
            auto& scene = g_namesTrade;
            if (sample.data.at("marker").at("match") != true) return false;
            const auto& row = sample.data.at("row");
            const auto& name = row.at("name").get_ref<const std::string&>();
            const auto& extras = row.at("extras");
            const bool uidOk = plainDagger ? std::ranges::none_of(extras, [](const json& extra) { return extra.at("uid") != 0; }) :
                std::ranges::count_if(extras, [&](const json& extra) {
                    return extra.at("uid") == piece.item.key.uniqueId && extra.at("baseID") == vendor.GetFormID();
                }) == 1;
            const bool countOk = plainDagger ? row.at("count").get<int>() > 0 : row.at("count") == 1;
            // Decision 439 uses the merchant chest as the holder even when the actor owns the item's UID.
            const bool rowOk = uidOk && row.at("owner").at("handle") == 0 && row.at("holder") == expectedChest &&
                countOk && name == piece.item.name && sample.data.at("selectedEntry").at("text") == name;
            const bool noChest = expectedChest == 0;
            auto& observation = scene.vendorInventoryObservation;
            observation = { { "item", NamesVendorInventoryIdentity(piece, plainDagger) }, { "row", row }, { "rowOk", rowOk } };
            if (noChest) observation["partner"] = sample.data.at("partner");
            if (piece.gear) observation["worn"] = NamesWorn(vendor, piece);
            if (!rowOk || (!plainDagger && !NamesTradeLedger(piece, vendor))) {
                NamesObserve(noChest ? "vendor no chest purchase row" : "vendor inventory purchase row", observation);
                const auto label = NamesVendorInventoryLabel(piece, noChest, plainDagger);
                if (noChest && !rowOk) {
                    FinishAndScheduleQuit(std::format(
                        "{} 구매 탭 줄 확인 실패(소유자 핸들 {}, 보유자 {}, UID {}, 수량 {}, 줄 이름 '{}', 선택 이름 {}).",
                        label, row.at("owner").at("handle").dump(), row.at("holder").dump(), uidOk, row.at("count").dump(),
                        name, sample.data.at("selectedEntry").at("text").dump()));
                } else {
                    FinishAndScheduleQuit(label + (rowOk ?
                        " 구매 전 액터 UID·장부·이름 불일치." : " 구매 탭 줄의 소유자 핸들·보유자·UID baseID·수량·이름 불일치."));
                }
                return false;
            }

            const auto applied = SkyUiTooltip::Applied();
            observation["applied"] = applied;
            scene.vendorInventoryWait = "구매 탭에서 고른 줄의 툴팁 표시 확인";
            if (!SkyUiTooltip::Shown() || !applied.is_object() || applied.at("row") != index ||
                applied.at("form") != piece.item.base->GetFormID() || applied.at("holder") != expectedChest ||
                applied.at("visible") != true) return false;
            const auto& text = applied.at("text").get_ref<const std::string&>();
            // The fallback is exactly two lines. Any option, gem description or footer fails this check.
            const bool tooltipOk = text == name + "\nPoE 정보를 확인하지 못함";
            observation["tooltipOk"] = tooltipOk;
            scene.vendorInventoryWait = "구매 툴팁의 제목·미확인 안내·추가 문구 없음 확인";
            return tooltipOk;
        }

        void TickNamesTradeTask(RE::PlayerCharacter& player, RE::UI& ui, const NamesTradeTask& task,
            RE::TESObjectREFR& partner, RE::Actor& vendor, const NamesExtraMerchant* merchant = nullptr)
        {
            auto& scene = g_namesTrade;
            const bool plainDagger = task.action == NamesTradeAction::CheckPlainDagger;
            auto& piece = plainDagger ? scene.vendorPlainDagger : scene.pieces[task.piece];
            auto& from = task.side == 1 ? static_cast<RE::TESObjectREFR&>(player) : partner;
            auto& to = task.side == 1 ? partner : static_cast<RE::TESObjectREFR&>(player);
            const bool vendorInventory = NamesVendorActorInventory(task.partner);
            const bool noChest = task.partner == NamesTradePartner::VendorNoChest;
            const auto expectedChest = noChest ? RE::FormID{ 0 } : vendorInventory ? kNamesMerchantChest :
                merchant ? merchant->chest : partner.GetFormID();
            const auto where = [&] {
                if (vendorInventory) return NamesVendorInventoryLabel(piece, noChest) + " 되사기 — ";
                return merchant ? std::format("{}: ", merchant->name) : std::string{};
            };
            if (vendorInventory) scene.vendorInventoryWait = "상인 메뉴 다시 열기";
            if (!NamesTradeMenu(ui, task.menu, task.partner, partner, vendor)) return;
            auto* gold = task.menu == Tip::Menu::Barter ? RE::TESForm::LookupByID<RE::TESObjectMISC>(kNamesGold) : nullptr;
            if (vendorInventory && task.action == NamesTradeAction::Transfer && !gold) {
                FinishAndScheduleQuit(where() + "수량·골드 확인에 필요한 골드 기본형을 찾지 못했습니다.");
                return;
            }
            if (scene.transferring && task.action == NamesTradeAction::Bounce) {
                TickNamesTradeBounce(player, ui, piece, from, to);
                return;
            }
            if (scene.transferring) {
                if (vendorInventory) scene.vendorInventoryWait = "되사기 수량·골드 확인";
                if (NamesItemCount(to, piece.item.base) != scene.targetCount + 1) return;
                const bool otherOk = NamesTradeLedger(scene.pieces[0], player);
                const bool goldOk = !gold || (task.side == 1 ? player.GetItemCount(gold) > scene.playerGold :
                    player.GetItemCount(gold) < scene.playerGold);
                if (!otherOk || !goldOk || NamesItemCount(from, piece.item.base) != scene.sourceCount - 1) {
                    FinishAndScheduleQuit(where() + "거래 수량·골드 또는 같은 기본형 비선택품 불일치.");
                    return;
                }
                if (vendorInventory) scene.vendorInventoryWait = "되산 뒤 플레이어 UID 장부 복귀 확인";
                if (!NamesTradeMove(piece, from, to)) return;
                if (!NamesTradeLedger(piece, to)) {
                    FinishAndScheduleQuit(where() + "선택한 UID의 이동 후 이름 또는 추적 기록 불일치.");
                    return;
                }
                if (noChest) {
                    NamesObserve("vendor no chest repurchased", { { "item", NamesIdentity(piece.item) },
                        { "name", piece.item.name }, { "playerCount", scene.targetCount + 1 },
                        { "vendorCount", scene.sourceCount - 1 }, { "goldBefore", scene.playerGold },
                        { "goldAfter", player.GetItemCount(gold) } });
                }
                NamesTradeNext();
                return;
            }
            if (vendorInventory) scene.vendorInventoryWait = "상인 메뉴 목록 준비 확인";
            const auto sample = Tip::Capture(task.menu, true);
            // The Modal task opens the card's boxes itself, so only it reads a modal sample.
            if (!sample.ready || (sample.modal && task.action != NamesTradeAction::Modal)) return;
            if (task.menu == Tip::Menu::Barter) {
                const auto& shown = sample.data.at("partner");
                if (vendorInventory) scene.vendorInventoryWait = "상인 액터와 물건 상자 확인";
                if (shown.at("target").at("form") != vendor.GetFormID() || shown.at("merchantChest") != expectedChest) {
                    // The first samples of a fresh menu may not show the partner yet, so wait like Belethor's tasks;
                    // the step limit reports the last mismatch if it never settles.
                    if (merchant || noChest)
                        scene.partnerMismatch = std::format("기대 상자 {:08X}, 표본 {}", expectedChest, shown.dump());
                    return;
                }
                if (noChest) scene.partnerMismatch.clear();
            }
            if (task.menu == Tip::Menu::Container) {
                const auto& shown = sample.data.at("partner");
                if (shown.at("target").at("form") != partner.GetFormID()) return;
                // The spawned chest sits in Belethor's owned cell, so the engine opens it as kSteal rather than kLoot.
                const auto npcMode = static_cast<unsigned>(RE::ContainerMenu::ContainerMode::kNPCMode);
                if ((shown.at("mode") == npcMode) != NamesTradePartners::Npc(task.partner)) {
                    FinishAndScheduleQuit(std::format("ContainerMenu 모드 불일치(동료·마네킹은 {}, 실제 {}).",
                        npcMode, shown.at("mode").dump()));
                    return;
                }
            }
            if (task.menu != Tip::Menu::Inventory) {
                if (vendorInventory) scene.vendorInventoryWait = "구매 탭 전환 확인";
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
            if (task.action == NamesTradeAction::Modal) {
                TickNamesTradeModal(sample, player);
                return;
            }
            if (!scene.rowsConfirmed) {
                const auto a = NamesProbeRow(sample, scene.pieces[0].item);
                const auto b = NamesProbeRow(sample, scene.pieces[1].item);
                const auto gem = NamesProbeRow(sample, scene.pieces[2].item);
                if (!a || !b || !gem || a == b || a == gem || b == gem) return;
                scene.rowsConfirmed = true;
                NamesObserve("barter sell rows", { { "magic", *a }, { "rare", *b }, { "gem", *gem } });
            }
            const auto index = vendorInventory ? NamesVendorInventoryRow(sample, piece.item) : NamesProbeRow(sample, piece.item);
            if (vendorInventory) {
                auto& observation = scene.vendorInventoryObservation;
                if (index) {
                    scene.vendorInventoryWait = "구매 탭 줄 선택과 SkyUI 대응 확인";
                    if (observation.is_null()) observation["row"] = sample.data.at("rows").at(static_cast<std::size_t>(*index));
                } else {
                    scene.vendorInventoryWait = observation.is_null() ? kNamesVendorInventoryMissingRow : "구매 탭에서 찾은 줄이 사라짐";
                }
            }
            if (!index) return;
            if (!sample.selected || sample.data.at("selectedIndex") != *index) {
                (void)Tip::Select(task.menu, *index);
                return;
            }
            if (vendorInventory) {
                if (!NamesVendorInventoryPage(sample, piece, *index, vendor, expectedChest, plainDagger)) return;
                if (task.action == NamesTradeAction::Check || plainDagger) {
                    NamesObserve(noChest ? "vendor no chest purchase row" : "vendor inventory purchase row",
                        scene.vendorInventoryObservation);
                    NamesTradeNext();
                    return;
                }
            } else if (!NamesTradePage(sample, piece, *index, &from == &player) || !NamesTradeLedger(piece, from)) return;
            json selection{ { "menu", Tip::MenuName(task.menu) },
                { "partner", task.menu == Tip::Menu::Inventory ? RE::FormID{ 0 } : partner.GetFormID() },
                { "side", task.side }, { "item", NamesIdentity(piece.item) }, { "text", SkyUiTooltip::Applied().at("text") } };
            if (merchant) {
                const auto& owner = sample.data.at("row").at("owner");
                const bool ownerOk = task.side == 1 ? owner.at("handle") != 0 && owner.at("form") == player.GetFormID() :
                    owner.at("handle") == 0;
                if (!ownerOk) {
                    FinishAndScheduleQuit(std::format("{}의 {} 탭 줄 소유자 핸들 불일치({}).", merchant->name,
                        task.side == 1 ? "판매" : "구매", owner.dump()));
                    return;
                }
                selection["rowOwner"] = owner;
            }
            NamesObserve("trade selection", selection);
            if (task.action == NamesTradeAction::Transfer || task.action == NamesTradeAction::Bounce) {
                scene.sourceCount = NamesItemCount(from, piece.item.base);
                scene.targetCount = NamesItemCount(to, piece.item.base);
                if (gold) scene.playerGold = player.GetItemCount(gold);
                if (!NamesTradeTransfer(ui, task.menu)) {
                    FinishAndScheduleQuit((vendorInventory ? where() : std::string{}) + "선택한 줄의 SkyUI 거래 호출 실패.");
                    return;
                }
                scene.transferring = true;
            } else {
                ++scene.task;
            }
            NamesTradeStep(scene.step);
        }

        void TickNamesTradeMenus(RE::PlayerCharacter& player, RE::UI& ui, const NamesTradePartners& partners,
            RE::TESFaction& faction)
        {
            auto& scene = g_namesTrade;
            while (scene.task < kNamesTradeTasks.size() && NamesVendorActorInventory(kNamesTradeTasks[scene.task].partner) &&
                NamesShowcaseMode()) {
                ++scene.task;
            }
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
            const bool noChest = task.partner == NamesTradePartner::VendorNoChest;
            if (task.action == NamesTradeAction::StockVendorInventory) {
                if (!NamesCloseVendorInventoryMenu(ui)) return;
                if (noChest && !scene.detachedVendorChest) {
                    // TickNamesTrade checked the faction link and saved its exact target in partners.
                    scene.detachedVendorChest = &partners.vendorChest;
                    faction.vendorData.merchantContainer = nullptr;
                    NamesObserve("vendor no chest detached", { { "faction", faction.GetFormID() },
                        { "previousChest", scene.detachedVendorChest->GetFormID() } });
                }
                TickNamesStockVendorInventory(player, scene.pieces[task.piece], partners.vendor, noChest);
                return;
            }
            if (task.action == NamesTradeAction::StockPlainDagger) {
                auto* dagger = scene.pieces[1].item.base;  // the rare dagger uses kSteelDaggerId as well
                const auto name = NamesString(dagger->GetName());
                const auto before = NamesItemCount(partners.vendor, dagger);
                partners.vendor.AddObjectToContainer(dagger, nullptr, 1, nullptr);
                if (name.empty() || NamesItemCount(partners.vendor, dagger) != before + 1) {
                    FinishAndScheduleQuit("벨레쏘어 물건 상자 없음 — 이름 없는 강철 단검의 기본 이름 또는 액터에 추가한 수량 불일치.");
                    return;
                }
                scene.vendorPlainDagger.item = { dagger, {}, name };
                NamesTradeNext();
                return;
            }
            if (task.action == NamesTradeAction::RestoreVendorChest) {
                if (!NamesCloseVendorInventoryMenu(ui)) return;
                if (scene.detachedVendorChest && RestoreNamesVendorChest()) NamesTradeNext();
                else FinishAndScheduleQuit("벨레쏘어 물건 상자 없음 — 상인 메뉴를 닫은 뒤 세력의 물건 상자 복구 실패.");
                return;
            }
            if (task.action == NamesTradeAction::Settle) {
                TickNamesTradeSettle(ui, task, partners.NpcRef(task.partner));
                return;
            }
            const bool opened = scene.open && *scene.open == task.menu && scene.openPartner == task.partner;
            if (!opened && task.menu == Tip::Menu::Container && NamesTradePartners::Npc(task.partner)) {
                // Close the previous menu first so any wait below runs with the game unpaused.
                if (scene.open && ui.IsMenuOpen(Tip::MenuName(*scene.open))) {
                    CloseNamesTradeMenu(*scene.open);
                    return;
                }
                auto& actor = partners.NpcRef(task.partner);
                const bool nearby = NamesNpcNear(player, actor);
                if (!nearby || !actor.Is3DLoaded()) {
                    const auto frame = MainUpdateHook::EngineFrameCount();
                    if (!scene.readyFrame) scene.readyFrame = frame;
                    // The companion's own packages may walk her home while the menus are closed.
                    if (!nearby) actor.MoveTo(&player);
                    if (frame > scene.readyFrame + kNamesNpcReadyFrames)
                        FinishAndScheduleQuit(std::format("{:08X}가 {}프레임 안에 곁에 오거나 3D를 불러오지 않았습니다.",
                            actor.GetFormID(), kNamesNpcReadyFrames));
                    return;
                }
                scene.readyFrame = 0;
            }
            TickNamesTradeTask(player, ui, task, partners.Holder(task.partner), partners.vendor);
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

        // The whole names-trade scene passed: keep it as the NT7 slot. The player stands at Belethor's counter with
        // the chest, the mannequin and Lydia beside, and the bag gains a Lv.3 gem and an unnamed steel dagger so the
        // rows can be compared with the named ones.
        void SaveNamesShowcase(RE::PlayerCharacter& player)
        {
            auto& scene = g_namesTrade;
            if (auto* follower = RE::TESForm::LookupByID<RE::Actor>(kNamesFollower);
                follower && !NamesNpcNear(player, *follower)) follower->MoveTo(&player);
            const auto gem = NamesNewGem(player, kProbeSpark, 3, false, &scene.showcaseGem.item);
            if (!gem || !NamesGemMatches(player, scene.showcaseGem.item, 3)) {
                FinishAndScheduleQuit("NT7 세이브용 Lv.3 젬 준비 실패.");
                return;
            }
            scene.showcaseGem.gem = gem->instanceId;
            // One more plain dagger for the NT7 check. It joins the plain stack of two that Prepare gave for the Modal
            // task, so the save holds a single plain row of three.
            player.AddObjectToContainer(scene.pieces[0].item.base, nullptr, 1, nullptr);
            // The slot keeps whatever the controls are now. The barter close already gives back what BarterMenu took;
            // as a backstop give back anything else the scene turned off, but nothing that was off when it started.
            if (!scene.startControls) {
                FinishAndScheduleQuit("NT7 세이브 전에 장면 시작 때의 플레이어 조작 상태가 기록되지 않았습니다.");
                return;
            }
            const auto before = NamesPlayerControls();
            const auto lost = RestoreNamesControls(*scene.startControls);
            NamesObserve("showcase controls", { { "start", std::format("{:08X}", *scene.startControls) },
                { "before", std::format("{:08X}", before) }, { "lost", std::format("{:08X}", lost) },
                { "after", std::format("{:08X}", NamesPlayerControls()) } });
            if (!NamesShowcaseControlsRestored()) {
                FinishAndScheduleQuit("NT7 세이브 전에 꺼진 플레이어 조작을 다시 켜지 못했습니다.");
                return;
            }
            if (!RequestNamesSave()) FinishAndScheduleQuit("NT7 세이브 저장 요청 실패.");
        }

        bool NamesShowcaseControlsRestored()
        {
            const auto& start = g_namesTrade.startControls;
            return start && (NamesPlayerControls() & kNamesPlayerControls) == (*start & kNamesPlayerControls);
        }

        bool NamesShowcaseRestored(RE::PlayerCharacter& player)
        {
            const auto& scene = g_namesTrade;
            const bool pieces = std::ranges::all_of(scene.pieces, [&](const auto& piece) {
                return piece.item.key.ownerFormId == player.GetFormID() && NamesTradeLedger(piece, player);
            });
            return pieces && NamesGemMatches(player, scene.showcaseGem.item, 3);
        }

        bool PrepareNamesMerchantPieces(RE::PlayerCharacter& player)
        {
            auto& scene = g_namesTrade;
            const auto held = [&](const NamesTradePiece& piece) {
                return piece.item.base && piece.item.key.ownerFormId == player.GetFormID() && NamesTradeLedger(piece, player);
            };
            // The rare dagger (piece 1) and the gem (piece 2) end the earlier tasks back with the player, after the
            // inventory checks; the merchants trade exactly these, so a missing one fails rather than being swapped.
            for (const std::size_t index : { std::size_t{ 1 }, std::size_t{ 2 } }) {
                if (held(scene.pieces[index])) continue;
                FinishAndScheduleQuit(std::format("상인 방문 전에 조각 {}({})이 플레이어 장부·이름과 맞지 않습니다.",
                    index, scene.pieces[index].item.name));
                return false;
            }
            return true;
        }

        void TickNamesExtraMerchants(RE::PlayerCharacter& player, RE::UI& ui)
        {
            auto& scene = g_namesTrade;
            using enum NamesTradeScene::Step;
            const bool finished = scene.task == kNamesExtraMerchantTasks.size();
            const auto& task = kNamesExtraMerchantTasks[std::min(scene.task, kNamesExtraMerchantTasks.size() - 1)];
            const auto& merchant = *NamesExtraMerchantFor(task.partner);
            auto* vendor = RE::TESForm::LookupByID<RE::Actor>(merchant.reference);
            // Arrived once the player stands within 400 units of the merchant in the same cell, or in the same
            // worldspace (the move can land across an exterior cell border), with both ready in the world.
            struct Arrival
            {
                bool loaded = false;  // same cell or worldspace, merchant 3D and player ready
                bool within = false;
                std::string state;
            };
            const auto arrival = [&] {
                const auto* playerCell = player.GetParentCell();
                const auto* vendorCell = vendor->GetParentCell();
                const auto* space = player.GetWorldspace();
                const bool sameSpace = playerCell && (playerCell == vendorCell || (space && space == vendor->GetWorldspace()));
                const float distance = player.GetPosition().GetDistance(vendor->GetPosition());
                const bool loaded = vendor->Is3DLoaded();
                const bool ready = IsPlayerReadyInWorld();
                return Arrival{ sameSpace && loaded && ready, distance <= 400.0f,
                    std::format("플레이어 셀 {:08X}, 상인 셀 {:08X}, 거리 {:.0f}, 상인 3D {}, 플레이어 준비 {}, 다시 이동 {}회",
                        playerCell ? playerCell->GetFormID() : 0, vendorCell ? vendorCell->GetFormID() : 0, distance, loaded, ready,
                        scene.merchantMoves) };
            };
            // Travelling out of Belethor's shop loads another cell or worldspace behind a loading screen, which can
            // take longer than a trade step; the frame limit below does not run while the loading screen is up.
            const auto limit = scene.step == MerchantMenus ? std::chrono::seconds(18) : std::chrono::seconds(60);
            if (Clock::now() - scene.since > limit) {
                auto detail = std::format("{} 거래 단계 {} / 선택 {} 시간 초과.",
                    merchant.name, static_cast<unsigned>(scene.step), scene.task);
                if (scene.step == MerchantPrepare && vendor) detail += std::format(" 도착 상태({}).", arrival().state);
                if (!scene.partnerMismatch.empty())
                    detail += std::format(" 거래 메뉴의 마지막 상대 또는 물건 상자 불일치({}).", scene.partnerMismatch);
                FinishAndScheduleQuit(detail);
                return;
            }
            if (finished || (scene.open && scene.openPartner != task.partner)) {
                if (ui.IsMenuOpen(RE::BarterMenu::MENU_NAME)) {
                    CloseNamesTradeMenu(Tip::Menu::Barter);
                    return;
                }
                RestoreNamesBarterControls();
                scene.open.reset();
                if (finished) CompleteNamesExtra();
                else NamesTradeStep(MerchantTravel);
                return;
            }

            if (!vendor || vendor->IsDeleted() || vendor->IsDisabled() || vendor->IsDead()) {
                FinishAndScheduleQuit(std::format("{}의 유효한 상인 참조를 확인하지 못했습니다.", merchant.name));
                return;
            }
            if (scene.step == MerchantTravel) {
                if (!vendor->GetParentCell()) {
                    FinishAndScheduleQuit(std::format("{}의 이동 대상 셀을 확인하지 못했습니다.", merchant.name));
                    return;
                }
                // VendorLocation can require the actor's own shop or forge.
                player.MoveTo(vendor);
                scene.merchantMoves = 0;
                scene.merchantMoveAt = Clock::now();
                NamesTradeStep(MerchantPrepare);
                return;
            }
            if (scene.step == MerchantPrepare) {
                if (const auto state = arrival(); !state.loaded || !state.within) {
                    // A travelling merchant (the caravan) can have walked on from the spot the move read while he was
                    // unloaded; once he is loaded his position is current, so move the player to him again.
                    const auto now = Clock::now();
                    if (state.loaded && scene.merchantMoves < kNamesMerchantMoves &&
                        now - scene.merchantMoveAt >= std::chrono::seconds(1)) {
                        player.MoveTo(vendor);
                        ++scene.merchantMoves;
                        scene.merchantMoveAt = now;
                    }
                    if (MainUpdateHook::EngineFrameCount() > scene.frame + kNamesNpcReadyFrames)
                        FinishAndScheduleQuit(std::format("{}에게 이동한 뒤 {}프레임 안에 거래를 준비하지 못했습니다({}).",
                            merchant.name, kNamesNpcReadyFrames, state.state));
                    return;
                }
                if (scene.merchantMoves)
                    NamesObserve("merchant reached again", { { "vendor", merchant.reference }, { "moves", scene.merchantMoves } });
            }

            auto* chest = RE::TESForm::LookupByID<RE::TESObjectREFR>(merchant.chest);
            if (!chest || chest->IsDeleted()) {
                FinishAndScheduleQuit(std::format("{}의 물건 상자 {:08X}를 확인하지 못했습니다.", merchant.name, merchant.chest));
                return;
            }
            if (scene.step == MerchantPrepare) {
                if (!PrepareNamesExtraMerchant(*vendor, *chest, merchant)) return;
                NamesTradeStep(MerchantMenus);
            }
            TickNamesTradeTask(player, ui, task, *chest, *vendor, &merchant);
        }

        void TickNamesTrade(RE::PlayerCharacter& player, RE::UI& ui)
        {
            auto& scene = g_namesTrade;
            using enum NamesTradeScene::Step;
            // Record every change of the player's control flags with where the scene stood, to find what turns them
            // off (the first nt7_showcase kept them off).
            if (const auto controls = NamesPlayerControls(); scene.controls != controls) {
                NamesObserve("player controls", { { "from", scene.controls ? std::format("{:08X}", *scene.controls) : "-" },
                    { "to", std::format("{:08X}", controls) }, { "step", static_cast<unsigned>(scene.step) },
                    { "task", scene.task }, { "floorGem", scene.floorGem },
                    { "menu", scene.open ? std::string(Tip::MenuName(*scene.open)) : std::string{} } });
                scene.controls = controls;
                if (!scene.startControls) scene.startControls = controls;
            }
            if (scene.step == MerchantTravel || scene.step == MerchantPrepare || scene.step == MerchantMenus) {
                TickNamesExtraMerchants(player, ui);
                return;
            }
            auto* vendor = RE::TESForm::LookupByID<RE::Actor>(kNamesMerchant);
            auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(kNamesMerchantFaction);
            auto* vendorChest = scene.detachedVendorChest ? scene.detachedVendorChest :
                faction ? faction->vendorData.merchantContainer : nullptr;
            const auto* task = scene.step == Menus && scene.task < kNamesTradeTasks.size() ? &kNamesTradeTasks[scene.task] : nullptr;
            const bool noChest = task && task->partner == NamesTradePartner::VendorNoChest;
            if (!vendor || vendor->IsDeleted() || vendor->IsDisabled() || vendor->IsDead() || !faction || !vendorChest ||
                vendorChest->GetFormID() != kNamesMerchantChest || vendorChest->IsDeleted()) {
                if (noChest) {
                    FinishAndScheduleQuit(std::format(
                        "벨레쏘어 물건 상자 없음 — 액터 또는 세력 {:08X}의 원래 거래 상자 확인 실패(기대 {:08X}, 실제 {:08X}).",
                        kNamesMerchantFaction, kNamesMerchantChest, vendorChest ? vendorChest->GetFormID() : 0));
                } else {
                    FinishAndScheduleQuit("기준 세이브에서 벨레쏘어와 거래 상자를 확인하지 못했습니다.");
                }
                return;
            }
            if (scene.since != Clock::time_point{} && Clock::now() - scene.since > std::chrono::seconds(18)) {
                if (task && NamesVendorActorInventory(task->partner)) {
                    const bool plainDagger = task->action == NamesTradeAction::CheckPlainDagger;
                    const auto& piece = plainDagger ? scene.vendorPlainDagger : scene.pieces[task->piece];
                    const auto check = scene.vendorInventoryWait.empty() ? "과제 시작" : scene.vendorInventoryWait;
                    if (task->action == NamesTradeAction::StockPlainDagger) {
                        FinishAndScheduleQuit("벨레쏘어 물건 상자 없음 — 이름 없는 강철 단검을 액터에 추가하기 전 시간 초과.");
                        return;
                    }
                    if (task->action == NamesTradeAction::RestoreVendorChest) {
                        FinishAndScheduleQuit(std::format("벨레쏘어 물건 상자 없음 — 상자 복구 전 {} (시간 초과).", check));
                        return;
                    }
                    auto observation = scene.vendorInventoryObservation;
                    observation["item"] = NamesVendorInventoryIdentity(piece, plainDagger);
                    observation["check"] = check;
                    const bool worn = piece.gear && NamesWorn(*vendor, piece);
                    if (piece.gear) observation["worn"] = worn;
                    if (noChest && !scene.partnerMismatch.empty()) observation["partnerMismatch"] = scene.partnerMismatch;
                    NamesObserve(noChest ? "vendor no chest timeout" : "vendor inventory timeout", observation);
                    const auto wear = check == kNamesVendorInventoryMissingRow && worn ? " (벨레쏘어가 단검을 착용 중)" : "";
                    const auto detail = scene.partnerMismatch.empty() ? std::string{} : " (" + scene.partnerMismatch + ")";
                    FinishAndScheduleQuit(std::format("{} — {}{}{} (시간 초과).",
                        NamesVendorInventoryLabel(piece, noChest, plainDagger), check, wear, detail));
                    return;
                }
                FinishAndScheduleQuit(std::format("거래·지연 보정 단계 {} / 선택 {} / 바닥 젬 {} / 수량·확인 창 단계 {}(줄 {}) 시간 초과.",
                    static_cast<unsigned>(scene.step), scene.task, scene.floorGem, scene.modalStage, scene.modalIndex));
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
                auto* dagger = RE::TESForm::LookupByID<RE::TESObjectWEAP>(kSteelDaggerId);
                auto* armour = RE::TESForm::LookupByID<RE::TESObjectARMO>(kNamesArmour);
                auto* chestBase = RE::TESForm::LookupByID<RE::TESObjectCONT>(kProbeChestBase);
                auto* mannequinBase = RE::TESForm::LookupByID<RE::TESNPC>(kNamesMannequin);
                auto* gold = RE::TESForm::LookupByID<RE::TESObjectMISC>(kNamesGold);
                if (!dagger || !armour || !chestBase || !mannequinBase || !gold ||
                    !NamesTradeGear(player, scene.pieces[0], dagger, Core::Gen1Rarity::Magic, 430, true) ||
                    !NamesTradeGear(player, scene.pieces[1], dagger, Core::Gen1Rarity::Rare, 431, true) ||
                    !NamesTradeGem(player, scene.pieces[2]) ||
                    !NamesTradeGear(player, scene.pieces[3], armour, Core::Gen1Rarity::Magic, 432, true)) {
                    FinishAndScheduleQuit("동일 기본형 매직·희귀 장비, Lv.2 젬, 매직 방어구 준비 실패.");
                    return;
                }
                auto* follower = RE::TESForm::LookupByID<RE::Actor>(kNamesFollower);
                if (!follower || follower->IsDeleted() || follower->IsDisabled() || follower->IsDead()) {
                    FinishAndScheduleQuit("기준 세이브에서 동료(리디아)를 확인하지 못했습니다.");
                    return;
                }
                follower->MoveTo(&player);
                const auto chest = player.PlaceObjectAtMe(chestBase, false);
                const auto mannequin = player.PlaceObjectAtMe(mannequinBase, false);
                if (!chest || !mannequin || !mannequin->As<RE::Actor>()) {
                    FinishAndScheduleQuit("교환 상자 또는 마네킹 생성 실패.");
                    return;
                }
                // The chest stands in front of the player and the mannequin to the right.
                for (const auto& [ref, turn] : { std::pair{ chest.get(), 0.0f }, std::pair{ mannequin.get(), 1.5708f } }) {
                    auto position = player.GetPosition();
                    position.x += 96.0f * std::sin(player.GetAngleZ() + turn);
                    position.y += 96.0f * std::cos(player.GetAngleZ() + turn);
                    ref->SetPosition(position);
                }
                scene.chest = chest->CreateRefHandle();
                scene.mannequin = mannequin->CreateRefHandle();
                player.AddObjectToContainer(gold, nullptr, 1000, nullptr);  // 단검 되사기 예산
                player.AddObjectToContainer(dagger, nullptr, 2, nullptr);   // Modal 과제의 이름 없는 묶음
                NamesTradeStep(Gather);
                return;
            }
            const auto chest = scene.chest.get();
            if (!chest) {
                FinishAndScheduleQuit("교환 상자 참조 누락.");
                return;
            }
            const auto mannequinRef = scene.mannequin.get();
            auto* mannequin = mannequinRef ? mannequinRef->As<RE::Actor>() : nullptr;
            auto* follower = RE::TESForm::LookupByID<RE::Actor>(kNamesFollower);
            if ((scene.step == Gather || scene.step == Menus) && (!mannequin || !follower)) {
                FinishAndScheduleQuit("마네킹 또는 동료 참조 누락.");
                return;
            }
            const NamesTradePartners partners{ *vendor, *vendorChest, *chest, follower, mannequin };
            switch (scene.step) {
            case Gather: {
                // Let both stand beside the player with their 3D loaded while the game still runs; the barter
                // menus that follow pause it.
                const bool followerReady = NamesNpcNear(player, *follower) && follower->Is3DLoaded();
                const bool mannequinReady = NamesNpcNear(player, *mannequin) && mannequin->Is3DLoaded();
                if (followerReady && mannequinReady) {
                    NamesObserve("npc partners ready", { { "follower", follower->GetFormID() },
                        { "mannequin", mannequin->GetFormID() }, { "frames", MainUpdateHook::EngineFrameCount() - scene.frame } });
                    NamesTradeStep(Menus);
                } else if (MainUpdateHook::EngineFrameCount() > scene.frame + kNamesNpcReadyFrames) {
                    FinishAndScheduleQuit(std::format("동료·마네킹이 {}프레임 안에 곁에 준비되지 않았습니다(동료 {}, 마네킹 {}).",
                        kNamesNpcReadyFrames, followerReady, mannequinReady));
                }
                break;
            }
            case Menus:
                TickNamesTradeMenus(player, ui, partners, *faction);
                break;
            case DeferPrepare:
                if (!NamesDeferredFixture(player, *chest)) FinishAndScheduleQuit("미개명 장비·젬 준비 실패.");
                else NamesTradeStep(DeferOpen);
                break;
            case DeferOpen:
                if (!NamesWaitDeferred(player, *chest) ||
                    !NamesTradeMenu(ui, Tip::Menu::Container, NamesTradePartner::Chest, *chest, *vendor)) break;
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
                else if (NamesShowcaseMode()) SaveNamesShowcase(player);
                else if (PrepareNamesMerchantPieces(player)) {
                    scene.task = 0;
                    NamesTradeStep(MerchantTravel);
                }
                break;
            }
            default: break;
            }
        }

        void FinishTooltipGrid(const std::string& reason);  // AutoTestTooltipGrid.inl

        void FinishNamesExtra(const std::string& reason)
        {
            if (TooltipGridMode()) {
                FinishTooltipGrid(reason);
                return;
            }
            const bool trade = NamesTradeMode();
            // The showcase run reports the save step once it has handed over to it.
            const bool tradeStep = trade && g_namesSave.step == NamesSaveScene::Step::Prepare;
            const auto step = tradeStep ? static_cast<unsigned>(g_namesTrade.step) : static_cast<unsigned>(g_namesSave.step);
            if (!g_namesSave.passed) LogInfo(std::format("{} 실패 단계 {}: {}", g_cfg.namesExtraMode, step, reason));
            if (!trade) return;
            CloseTooltipMenus(true);
            CloseNamesTradeMenu(Tip::Menu::Barter);
            // The failure path queues the close and must restore the link before the scene stops ticking.
            (void)RestoreNamesVendorChest();
        }
