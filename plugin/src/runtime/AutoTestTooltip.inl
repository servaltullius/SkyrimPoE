        namespace Tip = SkyrimPoE::Runtime::TooltipProbe;

        enum class TooltipStep { Prepare, WaitFixtures, Open, List, Choose, ReadSelection,
            SelectStack, OpenQuantity, ReadQuantity, Change, ReadChange, ReadChangedSelection, Close, WaitClose, Save, WaitSave };
        constexpr std::array kTooltipSteps{ "prepare", "waitFixtures", "open", "list", "choose", "readSelection",
            "selectStack", "openQuantity", "readQuantity", "change", "readChange", "readChangedSelection",
            "close", "waitClose", "save", "waitSave" };
        static_assert(kTooltipSteps.size() == static_cast<std::size_t>(TooltipStep::WaitSave) + 1);

        struct TooltipFixture
        {
            const char* label;
            Core::InventoryItemKey key{};
            RE::FormID form = 0;
        };

        enum class CardStep { Select, Observe, Block, Hidden, Restore, WaitRestore, Hold, Change,
            Discard, ClosePending, Empty, CloseEmpty, RemoveLast, VerifyEmpty, Confirm, ReadConfirm, Rollback };
        struct CardCase {
            RE::FormID form{}, owner{};
            unsigned tracked{}, plain{};
            bool gem{}, misc{};
        };

        struct TooltipScene
        {
            TooltipStep step = TooltipStep::Prepare;
            Clock::time_point since{};
            Clock::time_point abortStarted{};
            Clock::time_point chestDisabledAt{};
            std::uint64_t startedFrame = 0;
            std::uint64_t worldEpoch = 0;
            std::uint64_t saveSequence = 0;
            std::uint64_t firstGem = 0;
            std::size_t gemCount = 0;
            std::vector<TooltipFixture> tracked{ TooltipFixture{ "A" }, TooltipFixture{ "B" }, TooltipFixture{ "D" },
                TooltipFixture{ "G1" }, TooltipFixture{ "G2" }, TooltipFixture{ "F" }, TooltipFixture{ "G3" },
                TooltipFixture{ "G4" } };
            std::map<RE::FormID, int> counts;
            std::map<RE::FormID, int> additions;
            std::vector<TooltipFixture> displacedArmor;
            RE::ObjectRefHandle chest;
            RE::FormID currency = 0;
            std::vector<CardCase> cards;
            CardStep cardStep{};
            std::size_t cardIndex{}, blocker{};
            unsigned discardedBefore{};
            RE::FormID book{};
            RE::ObjectRefHandle emptyChest;
            bool rerolled = false;
            std::uint32_t previousRequest{};
            int currencyBeforeMove{};
            bool checkedLifetime = false;
            std::string testFailure;
            nlohmann::json lastCard;
            unsigned side = 0;
            std::size_t choice = 0;
            std::size_t change = 0;
            std::size_t samples = 0;
            int expectedIndex = -1;
            bool actionCalled = false;
            bool measureObserved = false;
            bool saveVerified = false;
            bool equipAttempted = false;
            bool rollbackClean = false;
            nlohmann::json fixtureStatus;  // 준비 확인의 조건별 마지막 값(시간 초과 때 기록)
        } g_tooltip;

        constexpr std::string_view kProbeSpark = "gem.Spark";
        constexpr std::string_view kProbeSupport = "sup.Fork";
        constexpr RE::FormID kProbeChestBase = 0x000F8478;  // Skyrim.esm TreasChestSmallEMPTYNoRespawn
        constexpr std::array kTooltipSides{ "inventory", "containerChest", "containerPlayer" };
        constexpr std::array kTooltipActions{ Tip::ListAction::Sort, Tip::ListAction::Reverse, Tip::ListAction::Category };
        constexpr std::array kTooltipActionNames{ "sort", "reverse", "category" };

        void NextTooltip(TooltipStep step)
        {
            g_tooltip.step = step;
            g_tooltip.since = Clock::now();
            g_tooltip.startedFrame = MainUpdateHook::EngineFrameCount();
        }

        void BeginTooltipProbe()
        {
            if (g_cfg.tooltipOnly) SkyUiTooltip::ObservePage();
            g_tooltip = TooltipScene{};
            g_tooltipAbortReason.reset();
            {
                std::scoped_lock lock(g_msgMutex);
                g_tooltip.worldEpoch = g_worldEpoch;
            }
            NextTooltip(TooltipStep::Prepare);
        }

        void CloseTooltipMenus(bool force = false)
        {
            auto* messages = RE::UIMessageQueue::GetSingleton();
            auto* ui = RE::UI::GetSingleton();
            if (!messages || !ui) return;
            for (const auto menu : { Tip::Menu::Inventory, Tip::Menu::Container }) {
                if (ui->IsMenuOpen(Tip::MenuName(menu))) {
                    messages->AddMessage(RE::BSFixedString(Tip::MenuName(menu)),
                        force ? RE::UI_MESSAGE_TYPE::kForceHide : RE::UI_MESSAGE_TYPE::kHide, nullptr);
                }
            }
        }

        RE::ExtraDataList* TooltipExtra(RE::TESObjectREFR* owner, const TooltipFixture& fixture)
        {
            auto* form = RE::TESForm::LookupByID<RE::TESBoundObject>(fixture.form);
            return owner && form && fixture.key.IsValid() ? ItemTracker::FindExtraListByKey(owner, form, fixture.key) : nullptr;
        }

        bool AbortTooltipProbe(const std::string& reason)
        {
            SkyUiTooltip::ReleaseMeasurement();
            if (g_tooltip.saveVerified || (g_tooltip.counts.empty() && !g_tooltip.chest)) return true;
            {
                std::scoped_lock lock(g_msgMutex);
                if (g_tooltip.worldEpoch != g_worldEpoch) {
                    Tip::Record({ { "kind", "rollback" }, { "status", "worldChanged" } });
                    return true;
                }
            }
            const auto chest = g_tooltip.chest.get();
            if (g_tooltip.chestDisabledAt != Clock::time_point{}) {
                const double elapsed = std::chrono::duration<double>(Clock::now() - g_tooltip.chestDisabledAt).count();
                if (chest && elapsed < kTestActorDeleteDelaySec) return false;
                if (auto empty = g_tooltip.emptyChest.get(); empty && empty->IsDisabled()) empty->SetDelete(true);
                if (chest && chest->IsDisabled()) chest->SetDelete(true);
                else if (chest) g_tooltip.rollbackClean = false;
                Tip::Record({ { "kind", "rollback" }, { "clean", g_tooltip.rollbackClean } });
                return true;
            }
            if (auto* ui = RE::UI::GetSingleton(); ui &&
                (ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) || ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME))) {
                if (!g_tooltipAbortReason) {
                    g_tooltipAbortReason = reason;
                    g_tooltip.abortStarted = Clock::now();
                    CloseTooltipMenus(true);
                }
                if (Clock::now() - g_tooltip.abortStarted < std::chrono::seconds(3)) return false;
                Tip::Record({ { "kind", "rollback" }, { "status", "menuCloseTimeout" } });
                return true;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                Tip::Record({ { "kind", "rollback" }, { "status", "playerMissing" } });
                return true;
            }
            bool clean = true;
            auto gems = GemInventory::TakeSnapshotForSave();
            for (auto& fixture : g_tooltip.tracked) {
                auto* form = RE::TESForm::LookupByID<RE::TESBoundObject>(fixture.form);
                if (!form || !fixture.key.IsValid()) continue;
                if (std::string_view(fixture.label) == "G3") {
                    const auto entry = std::ranges::find_if(gems, [](const auto& gem) {
                        return gem.gem.instanceId == g_tooltip.firstGem + 2;
                    });
                    if (entry != gems.end()) fixture.key = entry->key;
                }
                auto* owner = fixture.key.ownerFormId == player->GetFormID() ? static_cast<RE::TESObjectREFR*>(player) : chest.get();
                auto* extra = TooltipExtra(owner, fixture);
                if (owner && extra) {
                    if (fixture.label == std::string_view("D")) {
                        if (auto* equip = RE::ActorEquipManager::GetSingleton()) {
                            equip->UnequipObject(player, form, extra, 1, nullptr, false, true, false, true);
                        }
                        extra = TooltipExtra(owner, fixture);
                    }
                    if (extra) owner->RemoveItem(form, 1, RE::ITEM_REMOVE_REASON::kRemove, extra, nullptr);
                }
                clean &= TooltipExtra(owner, fixture) == nullptr;
                ItemTracker::RemoveByKey(fixture.key);
            }
            if (auto* equip = RE::ActorEquipManager::GetSingleton(); equip && g_tooltip.equipAttempted) {
                for (const auto& original : g_tooltip.displacedArmor) {
                    auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(original.form);
                    auto* extra = TooltipExtra(player, original);
                    if (armor && (!original.key.IsValid() || extra)) {
                        equip->EquipObject(player, armor, extra, 1, nullptr, false, true, false, true);
                        clean &= player->GetWornArmor(original.form) != nullptr;
                    } else {
                        clean = false;
                    }
                }
            }
            for (const auto& [id, before] : g_tooltip.counts) {
                auto* form = RE::TESForm::LookupByID<RE::TESBoundObject>(id);
                if (!form) { clean = false; continue; }
                const auto surplus = player->GetItemCount(form) - before;
                if (surplus > 0) clean &= UniqueIdUtil::RemovePlainItem(player, form, surplus);
                clean &= player->GetItemCount(form) == before;
            }
            if (g_tooltip.firstGem) {
                gems = GemInventory::TakeSnapshotForSave();
                std::erase_if(gems, [](const auto& entry) {
                    return entry.gem.instanceId >= g_tooltip.firstGem && entry.gem.instanceId - g_tooltip.firstGem < g_tooltip.gemCount;
                });
                GemInventory::RestoreFromSave(std::move(gems), 1);
                if (clean) {
                    SaveLoad::UpdateState([](auto& state) {
                        if (state.nextGemInstanceId == g_tooltip.firstGem + g_tooltip.gemCount) state.nextGemInstanceId = g_tooltip.firstGem;
                    });
                }
            }
            if (auto empty = g_tooltip.emptyChest.get()) empty->Disable();
            if (chest) {
                chest->Disable();
                g_tooltip.chestDisabledAt = Clock::now();
                g_tooltip.rollbackClean = clean;
                if (!g_tooltipAbortReason) g_tooltipAbortReason = reason;
                EquipmentSync::MarkDirty();
                return false;
            }
            EquipmentSync::MarkDirty();
            Tip::Record({ { "kind", "rollback" }, { "clean", clean } });
            return true;
        }

        RE::TESObjectARMO* ChooseTooltipArmor(RE::PlayerCharacter& player)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            auto* changes = player.GetInventoryChanges();
            if (!handler || !changes) return nullptr;
            const auto wornMask = changes->GetWornMask();
            const auto& armors = handler->GetFormArray<RE::TESObjectARMO>();
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            // 투구는 고르지 않는다: 실내·도시에서 투구를 자동으로 벗기는 모드가 있으면 착용이 남지 않는다(2026-12-07 실측, 드래곤스리치).
            for (const bool allowDisplacement : { false, true }) {
                for (const auto preferred : { Slot::kHands, Slot::kFeet, Slot::kBody }) {
                    for (auto* armor : armors) {
                        if (!armor || armor->GetFormID() >= 0x01000000 || player.GetItemCount(armor) != 0 ||
                            !EquipmentSync::ClassifyGen1Equipment(armor)) continue;
                        const auto mask = armor->GetSlotMask();
                        if (!mask.any(preferred) || mask.any(Slot::kHead, Slot::kHair, Slot::kCirclet)) continue;
                        if (!(wornMask & mask.underlying())) return armor;
                        if (!allowDisplacement || !changes->entryList) continue;
                        std::vector<TooltipFixture> displaced;
                        bool safe = true;
                        for (auto* item : *changes->entryList) {
                            auto* original = item && item->object ? item->object->As<RE::TESObjectARMO>() : nullptr;
                            if (!original || !(original->GetSlotMask().underlying() & mask.underlying()) || !item->extraLists) continue;
                            for (auto* extra : *item->extraLists) {
                                if (!extra || !extra->HasType<RE::ExtraWorn>()) continue;
                                auto* uid = extra->GetByType<RE::ExtraUniqueID>();
                                if (!uid && player.GetItemCount(original) != 1) safe = false;
                                displaced.push_back({ "original", uid ? Core::InventoryItemKey{ player.GetFormID(), uid->uniqueID } :
                                    Core::InventoryItemKey{}, original->GetFormID() });
                            }
                        }
                        if (safe && !displaced.empty()) {
                            g_tooltip.displacedArmor = std::move(displaced);
                            return armor;
                        }
                    }
                }
            }
            return nullptr;
        }

        bool PrepareTooltipFixtures(RE::PlayerCharacter& player)
        {
            auto& scene = g_tooltip;
            auto* chestBase = RE::TESForm::LookupByID<RE::TESObjectCONT>(kProbeChestBase);
            auto* equip = RE::ActorEquipManager::GetSingleton();
            auto* armor = ChooseTooltipArmor(player);
            const auto* pack = EquipmentSync::Gen1Items();
            RE::TESBoundObject* weapon = nullptr;
            for (const auto form : kItemsTempOneHandIds) {
                auto* candidate = RE::TESForm::LookupByID<RE::TESBoundObject>(form);
                if (candidate && player.GetItemCount(candidate) == 0 && EquipmentSync::ClassifyGen1Equipment(candidate)) {
                    weapon = candidate;
                    break;
                }
            }
            auto* spark = FormIds::Lookup<RE::TESObjectMISC>(Core::GemForms::ActiveForm(1, kProbeSpark));
            auto* support = FormIds::Lookup<RE::TESObjectMISC>(Core::GemForms::ActiveForm(1, kProbeSupport));
            const auto currencyId = Core::Gen1CurrencyLocalFormId("currency.Wisdom");
            auto* currency = currencyId ? FormIds::Lookup<RE::TESObjectMISC>(*currencyId) : nullptr;
            if (!pack || !chestBase || chestBase->numContainerObjects || chestBase->data.flags.any(RE::CONT_DATA::Flag::kRespawn) ||
                !equip || !weapon || !armor || !spark || !support || !currency) return false;
            for (auto* object : std::array<RE::TESBoundObject*, 5>{ weapon, armor, spark, support, currency }) {
                scene.counts[object->GetFormID()] = player.GetItemCount(object);
            }
            scene.additions = { { weapon->GetFormID(), 3 }, { armor->GetFormID(), 2 }, { spark->GetFormID(), g_cfg.tooltipOnly ? 3 : 2 },
                { support->GetFormID(), 3 }, { currency->GetFormID(), 4 } };
            scene.currency = currency->GetFormID();
            const auto chest = player.PlaceObjectAtMe(chestBase, true);
            if (!chest) return false;
            scene.chest = chest->CreateRefHandle();
            if (!scene.chest) return false;
            constexpr float kChestDistance = 96.0f;
            auto position = player.GetPosition();
            position.x += kChestDistance * std::sin(player.GetAngleZ());
            position.y += kChestDistance * std::cos(player.GetAngleZ());
            chest->SetPosition(position);

            const auto saved = SaveLoad::GetStateCopy();
            std::mt19937_64 rng(426);
            const auto roll = [&](RE::TESBoundObject* form) {
                const auto category = EquipmentSync::ClassifyGen1Equipment(form);
                return category ? Core::IdentifyGen1Item(*pack, category->family, category->defence, saved.exileLevel,
                    Core::Gen1Rarity::Magic, rng) : std::nullopt;
            };
            const auto a = roll(weapon);
            auto b = roll(weapon);
            for (int attempt = 0; a && b && a->affixes == b->affixes && attempt < 16; ++attempt) b = roll(weapon);
            const auto d = roll(armor);
            const auto f = roll(weapon);
            if (!a || !b || !d || !f || a->affixes.empty() || b->affixes.empty() || a->affixes == b->affixes) return false;
            const auto addGear = [&](std::size_t index, RE::TESObjectREFR* owner, RE::TESBoundObject* object,
                const Core::Gen1ItemRecord& record) {
                auto& fixture = scene.tracked[index];
                fixture.form = object->GetFormID();
                fixture.key = ItemTracker::AddObjectWithTrackedUniqueId(owner, object, UniqueIdUtil::CreateGameExtraDataList(),
                    nullptr, ItemTracker::UntrackedAddPolicy::RemoveAgain, nullptr, true);
                return fixture.key.IsValid() && ItemTracker::UpsertGen1(fixture.key, fixture.form, record, false, true);
            };
            if (!addGear(0, &player, weapon, *a) || !addGear(1, &player, weapon, *b) ||
                !addGear(2, &player, armor, *d) || !addGear(5, chest.get(), weapon, *f)) return false;

            if (g_cfg.tooltipOnly) {
                const auto empty = player.PlaceObjectAtMe(chestBase,false);
                if (!empty) return false;
                scene.emptyChest = empty->CreateRefHandle();
                const auto playerId = player.GetFormID();
                scene.cards = {{weapon->GetFormID(),playerId,2,1}, {armor->GetFormID(),playerId,1,0},
                    {spark->GetFormID(),playerId,1,0,true}};
                constexpr std::array counts{2u,3u,5u,6u,0u};
                std::size_t group = 0;
                for (auto id : kItemsTempOneHandIds) {
                    auto* candidate = RE::TESForm::LookupByID<RE::TESBoundObject>(id);
                    if (!candidate || scene.counts.contains(id) || player.GetItemCount(candidate)) continue;
                    const auto record = roll(candidate);
                    if (!record || record->affixes.empty()) continue;
                    const unsigned count = counts[group++];
                    scene.counts[id] = 0;
                    scene.additions[id] = count ? count : 2;
                    scene.cards.push_back({id,playerId,count,count ? 0u : 2u});
                    if (!count) player.AddObjectToContainer(candidate,nullptr,2,nullptr);
                    for (unsigned n=0;n<count;++n) {
                        const auto instance = n == 0 ? record : roll(candidate);
                        if (!instance || instance->affixes.empty()) return false;
                        scene.tracked.push_back({"묶음"});
                        if (!addGear(scene.tracked.size()-1,&player,candidate,*instance)) return false;
                    }
                    if (group == counts.size()) break;
                }
                if (group != counts.size()) return false;
                auto* handler = RE::TESDataHandler::GetSingleton();
                if (!handler) return false;
                for (auto* book : handler->GetFormArray<RE::TESObjectBOOK>()) {
                    if (!book || !book->GetName() || !*book->GetName() || player.GetItemCount(book) ||
                        book->GetFormID() >= 0x01000000) continue;
                    scene.book = book->GetFormID();
                    scene.counts[scene.book] = 0;
                    scene.additions[scene.book] = 1;
                    player.AddObjectToContainer(book,nullptr,1,nullptr);
                    break;
                }
                if (!scene.book) return false;
                scene.cards.push_back({scene.book,playerId,0,1,false,true});
                scene.cards.push_back({currency->GetFormID(),playerId,0,4});
                scene.cards.push_back({weapon->GetFormID(),chest->GetFormID(),1,0});
                scene.cards.push_back({spark->GetFormID(),chest->GetFormID(),1,0,true});
                chest->AddObjectToContainer(support,nullptr,1,nullptr);
                scene.cards.push_back({support->GetFormID(),chest->GetFormID(),0,1,true});
                scene.cards.push_back({weapon->GetFormID(),playerId,2,1});
            }

            for (auto* object : std::array<RE::TESBoundObject*, 2>{ weapon, armor }) {
                player.AddObjectToContainer(object, nullptr, 1, nullptr);
            }
            player.AddObjectToContainer(support, nullptr, 3, nullptr);
            player.AddObjectToContainer(currency, nullptr, 4, nullptr);
            auto* worn = TooltipExtra(&player, scene.tracked[2]);
            if (!worn) return false;
            scene.equipAttempted = true;
            equip->EquipObject(&player, armor, worn, 1, nullptr, false, true, false, true);
            constexpr std::array<std::size_t, 4> gemSlots{ 3, 4, 6, 7 };
            constexpr std::array<std::uint8_t, 4> tooltipLevels{ 2, 2, 3, 1 };
            scene.gemCount = g_cfg.tooltipOnly ? gemSlots.size() : gemSlots.size() - 1;
            if (!saved.nextGemInstanceId || saved.nextGemInstanceId > std::numeric_limits<std::uint64_t>::max() - scene.gemCount)
                return false;
            scene.firstGem = saved.nextGemInstanceId;
            SaveLoad::UpdateState([&](auto& state) { state.nextGemInstanceId += scene.gemCount; });
            for (std::size_t i = 0; i < scene.gemCount; ++i) {
                Core::GemInstance gem;
                gem.instanceId = scene.firstGem + i;
                gem.gemId = kProbeSpark;
                gem.level = g_cfg.tooltipOnly ? tooltipLevels[i] : static_cast<std::uint8_t>(1 + i);
                gem.socketCount = static_cast<std::uint8_t>(i == 1 ? 3 : 2);
                auto& fixture = scene.tracked[gemSlots[i]];
                fixture.form = spark->GetFormID();
                const auto key = GemInventory::ReturnGemToPlayerInventory(&player, gem);
                if (!key) return false;
                fixture.key = *key;
            }
            auto* gemExtra = TooltipExtra(&player, scene.tracked[6]);
            if (!gemExtra) return false;
            player.RemoveItem(spark, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, gemExtra, chest.get());
            return true;
        }

        bool TooltipFixturesReady(RE::PlayerCharacter& player)
        {
            auto& scene = g_tooltip;
            const auto chest = scene.chest.get();
            const auto* worn = TooltipExtra(&player, scene.tracked[2]);
            auto& status = scene.fixtureStatus;
            status = { { "chest", static_cast<bool>(chest) }, { "wornList", worn != nullptr },
                { "worn", worn && worn->HasType<RE::ExtraWorn>() }, { "counts", nlohmann::json::array() } };
            bool countsReady = true;
            for (const auto& [id, added] : scene.additions) {
                auto* form = RE::TESForm::LookupByID<RE::TESBoundObject>(id);
                const auto have = form ? player.GetItemCount(form) : -1;
                const auto want = scene.counts.at(id) + added;
                status["counts"].push_back({ { "form", id }, { "have", have }, { "want", want } });
                countsReady &= form && have == want;
            }
            std::optional<Core::InventoryItemKey> chestGem;
            for (const auto& entry : GemInventory::TakeSnapshotForSave()) {
                if (entry.gem.instanceId == scene.firstGem + 2) {
                    status["gemOwner"] = entry.key.ownerFormId;
                    status["gemUid"] = entry.key.uniqueId;
                    if (chest && entry.key.ownerFormId == chest->GetFormID()) chestGem = entry.key;
                }
            }
            status["chestForm"] = chest ? chest->GetFormID() : 0u;
            status["wornUid"] = scene.tracked[2].key.uniqueId;
            status["displaced"] = scene.displacedArmor.size();
            if (auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(scene.tracked[2].form)) {
                auto lists = nlohmann::json::array();
                if (auto* changes = player.GetInventoryChanges(); changes && changes->entryList) {
                    for (auto* entry : *changes->entryList) {
                        if (!entry || entry->object != armor || !entry->extraLists) continue;
                        for (auto* extra : *entry->extraLists) {
                            if (!extra) continue;
                            const auto* uid = extra->GetByType<RE::ExtraUniqueID>();
                            lists.push_back({ { "uid", uid ? uid->uniqueID : 0 }, { "base", uid ? uid->baseID : 0u },
                                { "count", extra->GetCount() }, { "worn", extra->HasType<RE::ExtraWorn>() } });
                        }
                    }
                }
                status["armorLists"] = std::move(lists);
                const auto* inSlot = player.GetWornArmor(armor->GetSlotMask().get());
                status["slotMask"] = armor->GetSlotMask().underlying();
                status["wornInSlot"] = inSlot ? inSlot->GetFormID() : 0u;
            }
            if (chestGem) {
                scene.tracked[6].key = *chestGem;
                status["gemExtra"] = TooltipExtra(chest.get(), scene.tracked[6]) != nullptr;
            }
            if (!chest || !worn || !worn->HasType<RE::ExtraWorn>() || !countsReady || !chestGem ||
                !TooltipExtra(chest.get(), scene.tracked[6])) return false;
            auto ids = nlohmann::json::array();
            for (const auto& fixture : scene.tracked) {
                ids.push_back({ { "label", fixture.label }, { "owner", fixture.key.ownerFormId },
                    { "uid", fixture.key.uniqueId }, { "form", fixture.form } });
            }
            Tip::Record({ { "kind", "fixtures" }, { "chest", chest->GetFormID() }, { "items", std::move(ids) },
                { "playerCountsBefore", scene.counts }, { "playerAdditions", scene.additions } });
            return true;
        }

        void RecordTooltipStage(Tip::Sample& sample, std::string_view stage)
        {
            sample.data["scene"] = kTooltipSides[g_tooltip.side];
            sample.data["stage"] = stage;
            Tip::Record(sample.data);
            ++g_tooltip.samples;
        }

#include "runtime/AutoTestTooltipCards.inl"

        void TickTooltipProbe(RE::PlayerCharacter* player, RE::UI* ui, Clock::time_point now)
        {
            using Step = TooltipStep;
            auto& scene = g_tooltip;
            const auto step = scene.step;
            const auto name = kTooltipSteps[static_cast<std::size_t>(step)];
            const auto fail = [&](std::string_view detail) {
                Tip::Record({ { "kind", "sceneFailure" }, { "scene", kTooltipSides[scene.side] }, { "stage", name },
                    { "frame", MainUpdateHook::EngineFrameCount() }, { "reason", detail } });
                FinishAndScheduleQuit(std::format("[tooltipprobe:{}] {}", name, detail));
            };
            const auto frame = MainUpdateHook::EngineFrameCount();
            const auto menu = scene.side == 0 ? Tip::Menu::Inventory : Tip::Menu::Container;
            const bool open = ui && ui->IsMenuOpen(Tip::MenuName(menu));
            const auto elapsed = std::chrono::duration<double>(now - scene.since).count();
            auto limit = step == Step::WaitSave ? kScenarioASaveTimeoutSec : 15.0;
#ifdef POE_TOOLTIP_TEST_HOOKS
            // Missing handlers exercise the initial hello deadline and all three recovery attempts.
            if (g_cfg.tooltipOnly && SkyUiTooltip::TestFailure() == "tooltip-js") limit = std::max(limit, 70.0);
#endif
            if (elapsed > limit) {
                if (step == Step::WaitFixtures) {
                    Tip::Record({ { "kind", "fixtureStatus" }, { "status", scene.fixtureStatus } });
                }
                if (open) {
                    auto sample = Tip::Capture(menu, true);
                    RecordTooltipStage(sample, "timeout");
                }
                if (g_cfg.tooltipOnly) {
                    Tip::Record({{"kind","tooltipTimeout"},{"case",scene.cardIndex},{"phase",static_cast<unsigned>(scene.cardStep)},
                        {"visible",SkyUiTooltip::Shown()},{"applied",SkyUiTooltip::Applied()}});
                }
                fail("단계 시간 초과.");
                return;
            }
            if (!ui || !player || !IsPlayerReadyInWorld() || SaveLoad::WorldGemGeneration() != 1 || !ModState::AllowsGameplay()) return;
            constexpr std::array playerChoices{ 0u, 1u, 2u, 3u };
            constexpr std::array chestChoices{ 5u, 6u };
            // 상자 메뉴의 플레이어 쪽은 상자 쪽에서 분류를 바꾼 뒤라 무기 외 줄(D·G1)이 걸러질 수 있다(2026-12-07 실측). 소유자 관측은 A·B로 한다.
            constexpr std::array containerPlayerChoices{ 0u, 1u };
            const std::span<const unsigned> choices = scene.side == 1 ? std::span<const unsigned>(chestChoices) :
                scene.side == 2 ? std::span<const unsigned>(containerPlayerChoices) : std::span<const unsigned>(playerChoices);
            scene.measureObserved |= SkyUiTooltip::MeasurementObserved();

#ifdef POE_TOOLTIP_TEST_HOOKS
            if (g_cfg.tooltipOnly && !SkyUiTooltip::TestFailure().empty()) {
                const auto failure = SkyUiTooltip::TestFailure();
                const bool createFailure = failure == "tooltip";
                const bool helloFailure = failure == "tooltip-js";
                const bool disableExpected = createFailure || helloFailure;
                const bool worldDisabled = SkyUiTooltip::DisabledForWorld();
                const auto recovery = SkyUiTooltip::GetTestRecovery();
                if (worldDisabled) {
                    const bool recovered = (createFailure && recovery.creationRetries == 3 && recovery.disableReason == "create") ||
                                           (helloFailure && recovery.helloWakes == 3 && recovery.disableReason == "pageTimeout");
                    if (!recovered) {
                        fail(std::format("툴팁 재시도 경로 불일치 (주입 {}, 생성 {}, 깨우기 {}, 비활성 사유 {}).",
                                         failure, recovery.creationRetries, recovery.helloWakes, recovery.disableReason));
                        return;
                    }
                }
                const bool panel = UiHost::TestPageResponds(UiHost::View::Panel);
                const bool hud = UiHost::TestPageResponds(UiHost::View::Hud);
                const bool tooltip = SkyUiTooltip::ViewAvailable() && SkyUiTooltip::PageReady() && UiHost::TestPageResponds(UiHost::View::Tooltip);
                const bool isolated = panel == (failure != "panel") && hud == (failure != "hud") && tooltip == !disableExpected;
                if (!isolated || (disableExpected && !worldDisabled)) return;
                Tip::Record({{"kind","isolation"},{"injected",failure},{"panel",panel},{"hud",hud},{"tooltip",tooltip},
                             {"creationRetries",recovery.creationRetries},{"helloWakes",recovery.helloWakes},
                             {"disableReason",recovery.disableReason}});
                g_tooltipProbeReported = true;
                g_session.completedNormally = true;
                Check("SkyUI_Tooltip",true,"뷰 실패 격리와 나머지 페이지 함수 왕복 확인");
                FinishAndScheduleQuit("뷰 격리 시험 종료");
                return;
            }
#endif
            if (SkyUiTooltip::DisabledForWorld()) {
                fail("툴팁 재시도가 소진되어 이 세계에서 툴팁이 꺼졌습니다.");
                return;
            }
            switch (step) {
            case Step::Prepare:
                if (ui->GameIsPaused()) break;
                if (!PrepareTooltipFixtures(*player)) { fail("시험물 준비 실패."); break; }
                NextTooltip(Step::WaitFixtures);
                break;
            case Step::WaitFixtures:
                if (TooltipFixturesReady(*player)) NextTooltip(Step::Open);
                break;
            case Step::Open:
                if (scene.side == 0) {
                    auto* queue = RE::UIMessageQueue::GetSingleton();
                    if (!queue) { fail("UIMessageQueue 없음."); break; }
                    queue->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                } else if (const auto chest = scene.chest.get()) {
                    RE::ContainerMenu::OpenMenu(chest.get(), RE::ContainerMenu::ContainerMode::kLoot);
                } else {
                    fail("시험 상자 참조 없음.");
                    break;
                }
                NextTooltip(Step::List);
                break;
            case Step::List: {
                if (g_cfg.tooltipOnly) {
                    TickTooltipCards(player,ui,menu,elapsed,frame);
                    break;
                }
                if (!open || frame <= scene.startedFrame + 1) break;
                auto sample = Tip::Capture(menu, true);
                if (!sample.ready) break;
                RecordTooltipStage(sample, "allRows");
                bool present = true;
                for (const auto i : choices) {
                    const auto& fixture = scene.tracked[i];
                    present &= Tip::FindRow(sample, fixture.key, fixture.form).has_value();
                }
                if (scene.side != 1) {
                    present &= Tip::FindRow(sample, scene.tracked[4].key, scene.tracked[4].form).has_value();
                    for (const auto& [base, added] : scene.additions) {
                        present &= std::ranges::any_of(sample.data.at("rows"), [base](const auto& row) {
                            return row.contains("form") && row.at("form") == base;
                        });
                    }
                }
                if (!present) { fail("이름 표지 없는 목록에서 기대 시험물 줄을 찾지 못했습니다."); break; }
                scene.choice = scene.change = 0;
                NextTooltip(Step::Choose);
                break;
            }
            case Step::Choose: {
                if (scene.choice == choices.size()) {
                    NextTooltip(scene.side == 1 ? Step::Change : Step::SelectStack);
                    break;
                }
                const auto& fixture = scene.tracked[choices[scene.choice]];
                const auto sample = Tip::Capture(menu, true);
                const auto index = Tip::FindRow(sample, fixture.key, fixture.form);
                if (!index) { fail(std::format("{}의 줄 없음.", fixture.label)); break; }
                scene.expectedIndex = *index;
                const bool called = Tip::Select(menu, *index);
                Tip::Record({ { "kind", "select" }, { "scene", kTooltipSides[scene.side] },
                    { "label", fixture.label }, { "index", *index }, { "called", called }, { "frame", frame } });
                if (!called) { fail(std::format("{} 선택 API 실패.", fixture.label)); break; }
                NextTooltip(Step::ReadSelection);
                break;
            }
            case Step::ReadSelection: {
                if (frame <= scene.startedFrame || elapsed < 0.15) break;
                auto sample = Tip::Capture(menu, true);
                if (!sample.ready) break;
                const auto& fixture = scene.tracked[choices[scene.choice]];
                sample.data["fixture"] = fixture.label;
                sample.data["expectedIndex"] = scene.expectedIndex;
                RecordTooltipStage(sample, "selected");
                if (!sample.selected || sample.data.at("selectedIndex") != scene.expectedIndex ||
                    Tip::FindRow(sample, fixture.key, fixture.form) != scene.expectedIndex) {
                    fail(std::format("{} 선택 뒤 기대 표본 누락.", fixture.label));
                    break;
                }
                ++scene.choice;
                NextTooltip(Step::Choose);
                break;
            }
            case Step::SelectStack: {
                auto sample = Tip::Capture(menu, true);
                if (!sample.ready) break;
                const auto& rows = sample.data.at("rows");
                const auto stack = std::ranges::find_if(rows, [&](const auto& row) {
                    return row.contains("form") && row.at("form") == scene.currency && row.at("count") > 1;
                });
                if (stack == rows.end() || !Tip::Select(menu, stack->at("index").get<int>())) {
                    Tip::Record({ { "kind", "listAction" }, { "scene", kTooltipSides[scene.side] },
                        { "action", "quantity" }, { "called", false } });
                    NextTooltip(Step::Change);
                } else {
                    NextTooltip(Step::OpenQuantity);
                }
                break;
            }
            case Step::OpenQuantity: {
                if (frame <= scene.startedFrame || elapsed < 0.25) break;
                const auto sample = Tip::Capture(menu, false);
                scene.actionCalled = sample.selected && sample.data.at("row").at("form") == scene.currency &&
                    Tip::TryQuantityMenu(menu, sample.data.at("row").at("count").get<int>());
                NextTooltip(Step::ReadQuantity);
                break;
            }
            case Step::ReadQuantity: {
                if (frame <= scene.startedFrame || elapsed < 0.25) break;
                auto sample = Tip::Capture(menu, true);
                sample.data["called"] = scene.actionCalled;
                RecordTooltipStage(sample, "quantity");
                if (scene.actionCalled && !Tip::CloseQuantityMenu(menu)) { fail("수량 창 닫기 호출 실패."); break; }
                NextTooltip(Step::Change);
                break;
            }
            case Step::Change: {
                const bool switchSide = scene.side == 1 && scene.change == kTooltipActions.size();
                if (!switchSide && scene.change == kTooltipActions.size()) { NextTooltip(Step::Close); break; }
                auto before = Tip::Capture(menu, true);
                if (!before.ready) break;
                const auto action = switchSide ? Tip::ListAction::SwitchSide : kTooltipActions[scene.change];
                before.data["action"] = switchSide ? "switchSide" : kTooltipActionNames[scene.change];
                RecordTooltipStage(before, "beforeListAction");
                scene.actionCalled = Tip::ChangeList(menu, action);
                if (switchSide && !scene.actionCalled) {
                    Tip::Record({ { "kind", "listAction" }, { "action", "switchSide" }, { "called", false }, { "frame", frame } });
                    fail("상자 메뉴에서 플레이어 쪽으로 바꾸지 못했습니다.");
                    break;
                }
                NextTooltip(Step::ReadChange);
                break;
            }
            case Step::ReadChange: {
                if (frame <= scene.startedFrame || elapsed < 0.25) break;
                auto after = Tip::Capture(menu, true);
                if (!after.ready) break;
                const bool switchSide = scene.side == 1 && scene.change == kTooltipActions.size();
                after.data["action"] = switchSide ? "switchSide" : kTooltipActionNames[scene.change];
                after.data["called"] = scene.actionCalled;
                RecordTooltipStage(after, "afterListAction");
                if (switchSide) {
                    ++scene.side;
                    NextTooltip(Step::List);
                } else {
                    if (!after.selected && after.data.contains("clips")) {
                        for (const auto& clip : after.data.at("clips")) {
                            if (clip.at("visible") == true && clip.at("itemIndex").is_number() &&
                                Tip::Select(menu, clip.at("itemIndex").get<int>())) {
                                NextTooltip(Step::ReadChangedSelection);
                                break;
                            }
                        }
                        if (scene.step == Step::ReadChangedSelection) break;
                    }
                    ++scene.change;
                    NextTooltip(Step::Change);
                }
                break;
            }
            case Step::ReadChangedSelection: {
                if (frame <= scene.startedFrame || elapsed < 0.15) break;
                auto sample = Tip::Capture(menu, true);
                if (!sample.ready) break;
                sample.data["action"] = kTooltipActionNames[scene.change];
                RecordTooltipStage(sample, "selectedAfterListAction");
                ++scene.change;
                NextTooltip(Step::Change);
                break;
            }
            case Step::Close:
                CloseTooltipMenus();
                NextTooltip(Step::WaitClose);
                break;
            case Step::WaitClose:
                if (open || ui->GameIsPaused()) break;
                if (scene.side == 0) {
                    ++scene.side;
                    NextTooltip(Step::Open);
                } else {
                    NextTooltip(Step::Save);
                }
                break;
            case Step::Save: {
                if (SkyUiTooltip::ViewAvailable() && !scene.measureObserved) { fail("툴팁 뷰는 있으나 크기 왕복 표본이 없습니다."); break; }
                for (const auto i : { 0u, 1u }) {
                    const auto& fixture = scene.tracked[i];
                    auto* extra = TooltipExtra(player, fixture);
                    const auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(fixture.form);
                    if (!extra || !base || extra->HasType<RE::ExtraTextDisplayData>()) {
                        fail("A·B 이름 표지 추가 실패.");
                        return;
                    }
                    const auto marked = std::format("{} {}", base->GetName(), fixture.label);
                    auto display = std::make_unique<RE::ExtraTextDisplayData>(marked.c_str());
                    if (!extra->Add(display.get())) {
                        fail("A·B 이름 표지 기록 실패.");
                        return;
                    }
                    (void)display.release();
                }
                scene.saveSequence = SaveLoad::GetLastSaveDiagnostics().sequence;
                // The output must be a new slot: the probe world (test armour worn, the chest, the A·B daggers) must
                // never overwrite a save that already exists.
                if (!RequestSessionSave(g_cfg.outSave, true)) {
                    fail("출력 세이브 요청 실패(같은 이름의 세이브가 이미 있으면 덮어쓰지 않습니다).");
                    break;
                }
                NextTooltip(Step::WaitSave);
                break;
            }
            case Step::WaitSave: {
                const auto write = SaveLoad::GetLastSaveDiagnostics();
                bool matched = false;
                {
                    std::scoped_lock lock(g_msgMutex);
                    matched = g_saveMatched;
                }
                if (!matched || write.sequence == scene.saveSequence) break;
                if (write.sequence != scene.saveSequence + 1 || !write.complete || write.failedRecords || write.replayed ||
                    !write.generation || write.generation->contentGeneration != 1 ||
                    !std::ranges::contains(write.recordTypes, Core::SaveRecord::kRecordItems) ||
                    !std::ranges::contains(write.recordTypes, Core::SaveRecord::kRecordGemKeys)) {
                    fail("시험물의 ITEM·GKEY 코세이브 쓰기 확인 실패.");
                    break;
                }
                if (!g_session.pendingSaveFiles ||
                    !SaveFileUpdated(g_session.pendingSaveFiles->ess, g_session.pendingSaveFiles->essBefore, g_session.pendingSaveRequestedAt) ||
                    !SaveFileUpdated(g_session.pendingSaveFiles->cosave, g_session.pendingSaveFiles->cosaveBefore, g_session.pendingSaveRequestedAt)) break;
                scene.saveVerified = true;
                g_tooltipProbeReported = true;
                g_session.completedNormally = true;
                Check(kTooltipProbeCheck, true, std::format("기록 완료. 로그 표본 {}개, 크기 왕복 {}, 출력 '{}'.",
                    scene.samples, scene.measureObserved, g_cfg.outSave));
                FinishAndScheduleQuit("SkyUI 툴팁 진단을 마쳤습니다.");
                break;
            }
            }
        }
