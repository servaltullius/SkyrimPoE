        struct NamesSaveScene
        {
            enum class Step { Prepare, Moved, WaitPreCleanupSave, ReloadForCleanup, WaitSave, Reload, ChestCell };
            Step step = Step::Prepare;
            fs::path expectation;
            json expected;
            std::string output;
            std::string preCleanupSlot;
            std::optional<SaveFiles> preCleanupFiles;
            std::optional<SaveFiles> created;
            std::uint64_t initSequence = 0;
            std::uint64_t saveSequence = 0;
            std::uint64_t movedFrame = 0;
            std::uint64_t droppedFrame = 0;
            Clock::time_point readySince;
            bool ownsExpectation = false;
            bool showcaseSavingDisabled = false;
            bool observed = false;
            bool beforeInitOk = false;
            bool passed = false;
            CraftActionResult chestGear;
            RE::ObjectRefHandle floor;
            RE::ObjectRefHandle floorGem;
            std::optional<Core::Gen1ItemRecord> jewel;
            std::uint64_t slottedGem = 0;
            std::uint64_t floorGemInstance = 0;
            std::map<RE::FormID, int> gemCounts, gemTextCounts;
        } g_namesSave;

        bool NamesUninstallMode()
        {
            return g_cfg.namesExtraMode.starts_with("names-uninstall-");
        }

        // names-showcase-write runs the whole names-trade scene and then keeps it as a save for the NT7 screen check.
        bool NamesShowcaseMode()
        {
            return g_cfg.namesExtraMode == "names-showcase-write";
        }

        bool NamesTradeMode()
        {
            return g_cfg.namesExtraMode == "names-trade" || NamesShowcaseMode();
        }

        // tooltip-grid (ST12) borrows this scene plumbing; its own steps live in AutoTestTooltipGrid.inl.
        bool TooltipGridMode()
        {
            return g_cfg.namesExtraMode == "tooltip-grid";
        }

        bool NamesShowcaseRestored(RE::PlayerCharacter& player);  // AutoTestNamesTrade.inl
        bool NamesShowcaseControlsRestored();                     // AutoTestNamesTrade.inl

        // The player's own controls, movement through VATS. The first nt7_showcase (2026-12-09) loaded with Tab and
        // the inventory dead until the console's EnablePlayerControls, so the showcase run watches these flags.
        constexpr std::uint32_t kNamesPlayerControls = 0xFFF;

        std::uint32_t NamesPlayerControls()
        {
            const auto* map = RE::ControlMap::GetSingleton();
            return map ? map->GetRuntimeData().enabledControls.underlying() : 0;
        }

        NamesProbeItem NamesFixture(const CraftActionResult& item)
        {
            const auto entry = ItemTracker::FindGen1NameEntry(item.resultKey);
            return { RE::TESForm::LookupByID<RE::TESBoundObject>(item.resultBaseFormId), item.resultKey,
                entry ? entry->appliedName : std::string{} };
        }

        NamesProbeItem NamesFixture(const TrackedGemEntry& gem)
        {
            return { RE::TESForm::LookupByID<RE::TESBoundObject>(gem.baseFormId), gem.key, gem.appliedName };
        }

        json NamesIdentity(const NamesProbeItem& item)
        {
            if (!item.base || !item.key.IsValid()) throw std::runtime_error("이름 시험물의 폼 또는 UID 누락.");
            return { { "owner", item.key.ownerFormId }, { "uid", item.key.uniqueId },
                { "base", item.base->GetFormID() } };
        }

        NamesProbeItem ReadNamesIdentity(const json& item)
        {
            return { RE::TESForm::LookupByID<RE::TESBoundObject>(item.at("base").get<RE::FormID>()),
                NamesExpectedKey(item), item.value("name", std::string{}) };
        }

        std::optional<Core::GemInstance> NamesNewGem(RE::PlayerCharacter& player, std::string_view id,
            std::uint8_t level, bool socketed, NamesProbeItem* fixture = nullptr)
        {
            const auto state = SaveLoad::GetStateCopy();
            const auto slot = std::ranges::find(state.slots, false, &Core::SkillSlot::occupied);
            if (!state.nextGemInstanceId || state.nextGemInstanceId == std::numeric_limits<std::uint64_t>::max() ||
                (socketed && slot == state.slots.end())) return {};
            Core::GemInstance gem{ .instanceId = state.nextGemInstanceId, .gemId = std::string(id),
                .level = level, .socketCount = 2 };
            std::optional<Core::InventoryItemKey> bagKey;
            SaveLoad::RunSerializedTransaction([&] {
                SaveLoad::UpdateState([&](PersistentState& current) {
                    ++current.nextGemInstanceId;
                    if (socketed) {
                        auto& target = current.slots[slot->slotIndex];
                        target.occupied = true;
                        target.gem = gem;
                    }
                });
                if (!socketed) bagKey = GemInventory::ReturnGemToPlayerInventory(&player, gem);
            });
            if (socketed) return gem;
            const auto tracked = bagKey ? GemInventory::FindTrackedGemNameEntry(*bagKey) : std::nullopt;
            if (!tracked || !fixture) return {};
            *fixture = NamesFixture(*tracked);
            return gem;
        }

        std::optional<CraftActionResult> NamesGiveGear(RE::PlayerCharacter& player, RE::TESBoundObject* base,
            Core::Gen1Rarity rarity, unsigned seed, bool name)
        {
            const auto equipment = RollNamesProbeGear(base, rarity, seed);
            if (!equipment || equipment->affixes.empty()) return {};
            const auto key = ItemTracker::AddObjectWithTrackedUniqueId(&player, base,
                UniqueIdUtil::CreateGameExtraDataList(), nullptr, ItemTracker::UntrackedAddPolicy::RemoveAgain,
                nullptr, true);
            if (!key.IsValid() || !ItemTracker::UpsertGen1(key, base->GetFormID(), *equipment)) return {};
            if (name) ItemDisplayNameRuntime::RefreshEquipment(&player, key);
            return CraftActionResult{ .ok = true, .resultBaseFormId = base->GetFormID(), .resultKey = key };
        }

        std::optional<std::uint32_t> NamesPrepareSocket(RE::PlayerCharacter& player)
        {
            const auto* pack = EquipmentSync::Gen1Items();
            const auto socket = AllocateNamesJewelSocket();
            if (!pack || !socket) return {};
            std::mt19937_64 rng(441);
            auto jewel = Core::IdentifyGen1Jewel(*pack, "base.Ruby", Core::kMaxExileLevel, 1.0, rng);
            if (!jewel || jewel->rarity != Core::Gen1Rarity::Rare) return {};
            CraftActionResult granted;
            SaveLoad::RunSerializedTransaction([&] { granted = CraftingRuntime::GiveGen1Jewel(&player, *jewel).action; }, true);
            const auto named = CheckNamedGear(player, granted, Core::Gen1Rarity::Rare);
            if (!named || !CraftingRuntime::SocketPassiveJewel(*socket, granted.resultBaseFormId, granted.resultKey.uniqueId).ok)
                return {};
            g_namesSave.jewel = named->gen1Record;
            return socket;
        }

        bool NamesGemMatches(RE::TESObjectREFR& owner, const NamesProbeItem& item, std::uint8_t level)
        {
            const auto gem = GemInventory::FindTrackedGemNameEntry(item.key);
            const auto target = item.base ? NamesString(item.base->GetName()) + std::format(" Lv.{}", level) : "";
            return item.base && gem && gem->baseFormId == item.base->GetFormID() && gem->gem.gemId == kProbeSpark &&
                gem->gem.level == level && target.starts_with("스킬 젬:") && gem->appliedName == target &&
                NamesMatch(NamesExtra(owner, item), *item.base, target, target);
        }

        bool NamesSaveVacant(const std::string& stem)
        {
            const auto files = ObserveSaveFiles(fs::path(std::u8string(stem.begin(), stem.end())));
            return files && !files->essBefore && !files->cosaveBefore;
        }

        bool NamesCosaveHasNoSpoe(const fs::path& path)
        {
            std::ifstream stream(path, std::ios::binary | std::ios::ate);
            const auto end = stream.tellg();
            stream.seekg(0);
            const auto read = [&stream](auto& fields) {
                return static_cast<bool>(stream.read(reinterpret_cast<char*>(fields.data()), sizeof(fields)));
            };
            std::array<std::uint32_t, 5> header{};
            if (!read(header) || header[0] != 0x45534B53) return false;
            for (std::uint32_t i = 0; i < header[4]; ++i) {
                std::array<std::uint32_t, 3> plugin{};
                if (!read(plugin) || plugin[0] == 0x53504F45) return false;
                // Other plugins' payloads are opaque. Walk by their declared block lengths.
                stream.seekg(plugin[2], std::ios::cur);
            }
            return stream && stream.tellg() == end;
        }

        bool PrepareNamesExtraSession()
        {
            g_namesSave = {};
            auto& scene = g_namesSave;
            if (NamesShowcaseMode()) {
                // No expectation JSON: the user loads this slot by hand, no later AutoTest reads it.
                scene.output = g_cfg.EffectiveOutSave();
                return !scene.output.empty() && !SameSaveStem(g_cfg.baselineSave, scene.output) &&
                    NamesSaveVacant(scene.output);
            }
            if (NamesTradeMode() || TooltipGridMode()) return true;
            const auto* mode = NamesUninstallMode() ? "names-uninstall" : "names-legacy";
            scene.expectation = g_reportPath.parent_path() /
                (NamesUninstallMode() ? "SkyrimPoE.names_uninstall_expect.json" : "SkyrimPoE.names_legacy_expect.json");
            scene.output = g_cfg.EffectiveOutSave();
            scene.initSequence = SaveLoad::GetLastPostLoadInitDiagnostics().sequence;
            const auto& input = g_session.baselineSaves.front();
            if (!input.essBefore.exists || !input.skseBefore.exists) return false;
            if (g_cfg.NamesExtraWrite()) {
                if (fs::exists(scene.expectation) || !NamesSaveVacant(scene.output)) return false;
                if (NamesUninstallMode()) {
                    scene.preCleanupSlot = scene.output + "_precleanup";
                    if (SameSaveStem(g_cfg.baselineSave, scene.preCleanupSlot) || !NamesSaveVacant(scene.preCleanupSlot))
                        return false;
                }
                scene.expected = { { "mode", mode }, { "save", scene.output } };
                return true;
            }
            std::ifstream stream(scene.expectation, std::ios::binary);
            if (!stream) return false;
            scene.expected = json::parse(stream);
            const auto source = scene.expected.at("save").get<std::string>();
            if (scene.expected.at("mode") != mode ||
                !SameSaveStem(g_cfg.baselineSave, source + (NamesUninstallMode() ? "_nospoe" : ""))) return false;
            if (NamesUninstallMode() && !NamesCosaveHasNoSpoe(input.sksePath)) return false;
            scene.ownsExpectation = true;
            return scene.output.empty() || NamesSaveVacant(scene.output);
        }

        bool NamesNamedFixture(RE::TESObjectREFR& owner, const NamesProbeItem& item)
        {
            return item.base && !item.name.empty() && NamesMatch(NamesExtra(owner, item), *item.base, item.name, item.name);
        }

        bool PrepareNamesUninstall(RE::PlayerCharacter& player)
        {
            auto& scene = g_namesSave;
            const auto gear = NamesIdentify(player, Core::ItemRarity::Rare);
            const auto floor = NamesIdentify(player, Core::ItemRarity::Rare);
            scene.chestGear = NamesIdentify(player, Core::ItemRarity::Magic);
            if (!gear.ok || !floor.ok || !scene.chestGear.ok) return false;
            const auto playerItem = NamesFixture(gear);
            const auto floorItem = NamesFixture(floor);
            const auto chestItem = NamesFixture(scene.chestGear);
            if (!NamesNamedFixture(player, playerItem) || !NamesNamedFixture(player, floorItem) ||
                !NamesNamedFixture(player, chestItem)) return false;
            const auto chestRecord = ItemTracker::FindGen1NameEntry(chestItem.key);
            if (!chestRecord) return false;
            scene.chestGear.resultGen1Record = chestRecord->gen1Record;
            auto& expected = scene.expected;
            expected["items"]["player"] = NamesIdentity(playerItem);

            const auto foreign = NamesGiveGear(player, playerItem.base, Core::Gen1Rarity::Magic, 440, false);
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!foreign || !data) return false;
            const auto& weapons = data->GetFormArray<RE::TESObjectWEAP>();
            const auto enchantment = std::ranges::find_if(weapons, [](const auto* weapon) {
                return weapon && weapon->GetFormID() < 0x01000000 && weapon->formEnchanting;
            });
            const auto externalItem = NamesFixture(*foreign);
            auto* external = NamesExtra(player, externalItem);
            if (enchantment == weapons.end() || !SetNamesProbeName(external, kNamesForeignEnchantment)) return false;
            external->Add(new RE::ExtraEnchantment((*enchantment)->formEnchanting, 100));
            expected["items"]["foreign"] = NamesIdentity(externalItem);
            expected["items"]["foreign"]["name"] = kNamesForeignEnchantment;

            NamesProbeItem bag, floorGemItem;
            const auto bagGem = NamesNewGem(player, kProbeSpark, 2, false, &bag);
            const auto slotted = NamesNewGem(player, kProbeSpark, 2, true);
            const auto floorGem = NamesNewGem(player, kProbeSpark, 2, false, &floorGemItem);
            if (!bagGem || !slotted || !floorGem || !NamesGemMatches(player, bag, 2) ||
                !NamesGemMatches(player, floorGemItem, 2) || !NamesPrepareSocket(player)) return false;
            scene.slottedGem = slotted->instanceId;
            scene.floorGemInstance = floorGem->instanceId;
            expected["items"]["bagGem"] = NamesIdentity(bag);
            RE::TESObjectREFR* chest = nullptr;
            for (const auto& candidate : kNamesProbePermanentChests) {
                const auto [ref, marker] = NamesPermanentChest(candidate);
                const auto* cell = ref ? ref->GetParentCell() : nullptr;
                if (!cell || cell->IsAttached() || cell == player.GetParentCell()) continue;
                expected["chestRef"] = ref->GetFormID();
                expected["chestMarker"] = marker->GetFormID();
                expected["chestCell"] = cell->GetFormID();
                chest = ref;
                break;
            }
            if (!chest) return false;
            player.RemoveItem(chestItem.base, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, NamesExtra(player, chestItem), chest);
            // A missing extra list would make DropObject pick any matching stack, including the bag gem.
            auto* floorExtra = NamesExtra(player, floorItem);
            auto* floorGemExtra = NamesExtra(player, floorGemItem);
            if (!floorExtra || !floorGemExtra) return false;
            scene.floor = player.DropObject(floorItem.base, floorExtra, 1);
            scene.floorGem = player.DropObject(floorGemItem.base, floorGemExtra, 1);
            if (!scene.floor || !scene.floorGem) return false;
            expected["floorName"] = floorItem.name;
            expected["floorGemName"] = floorGemItem.name;
            scene.movedFrame = scene.droppedFrame = MainUpdateHook::EngineFrameCount();
            scene.step = NamesSaveScene::Step::Moved;
            return true;
        }

        bool NamesFloorRef(RE::TESObjectREFR* floor, const NamesProbeItem& item)
        {
            return floor && !floor->IsDeleted() && !floor->IsDisabled() && item.base &&
                floor->GetBaseObject() == item.base && NamesKey(floor->extraList) == item.key &&
                floor->extraList.GetCount() == 1;
        }

        std::optional<TrackedGemEntry> NamesFloorGemEntry()
        {
            const auto floor = g_namesSave.floorGem.get();
            const auto stamp = floor ? NamesKey(floor->extraList) : Core::InventoryItemKey{};
            const auto entry = stamp.IsValid() ? GemInventory::FindTrackedGemNameEntry(stamp, true) : std::nullopt;
            return entry && entry->gem.instanceId == g_namesSave.floorGemInstance ? entry : std::nullopt;
        }

        json NamesFloorState(RE::TESObjectREFR* floor, const NamesProbeItem& item, std::string_view appliedName)
        {
            return { { "found", floor != nullptr }, { "ref", NamesFloorRef(floor, item) },
                { "key", floor ? json{ NamesKey(floor->extraList).ownerFormId, NamesKey(floor->extraList).uniqueId } : json{} },
                { "text", floor ? NamesCustomText(&floor->extraList) : std::string{} },
                { "applied", std::string(appliedName) } };
        }

        // After the pre-cleanup save is on disk, drop the in-memory floor names without marking a change. If
        // the reload shows them again, they came back from the .ess rather than from a reference the load kept.
        bool ClearNamesFloorMemory()
        {
            bool ok = true;
            for (const auto& [role, handle] : { std::pair{ "floor", &g_namesSave.floor },
                     std::pair{ "floorGem", &g_namesSave.floorGem } }) {
                const auto floor = handle->get();
                const bool cleared = floor && floor->extraList.RemoveByType(RE::ExtraDataType::kTextDisplayData) &&
                    !floor->extraList.HasType<RE::ExtraTextDisplayData>();
                NamesObserve("uninstall floor memory cleared", { { "fixture", role }, { "ok", cleared } });
                ok &= cleared;
            }
            return ok;
        }

        bool NamesUninstallPhysical(RE::PlayerCharacter& player, bool attached, bool chestOnly = false)
        {
            const auto& expected = g_namesSave.expected;
            const auto& items = expected.at("items");
            const auto [chest, marker] = ExpectedNamesChest(expected);
            const auto chestItem = ReadNamesIdentity(items.at("chest"));
            const auto* chestExtra = chest ? NamesExtra(*chest, chestItem) : nullptr;
            const bool chestOk = chestExtra && chestExtra->GetCount() == 1 &&
                !chestExtra->HasType<RE::ExtraTextDisplayData>() &&
                chest->GetParentCell()->IsAttached() == attached && (player.GetParentCell() == chest->GetParentCell()) == attached;
            NamesObserve("uninstall chest", { { "attached", attached }, { "ok", chestOk } });
            if (chestOnly) return chestOk;
            bool allOk = chestOk;
            for (const auto* id : { "player", "bagGem", "returnedGem", "jewel", "foreign" }) {
                const auto item = ReadNamesIdentity(items.at(id));
                const auto* extra = NamesExtra(player, item);
                const bool ok = extra && extra->GetCount() == 1 && (item.name.empty() ?
                    !extra->HasType<RE::ExtraTextDisplayData>() :
                    extra->HasType<RE::ExtraEnchantment>() && NamesCustomText(extra) == item.name);
                NamesObserve("uninstall inventory", { { "fixture", id }, { "identity", items.at(id) }, { "ok", ok } });
                allOk &= ok;
            }
            for (const auto* role : { "floor", "floorGem" }) {
                const auto& floor = expected.at(role);
                const auto item = ReadNamesIdentity(floor);
                auto* dropped = RE::TESForm::LookupByID<RE::TESObjectREFR>(item.key.ownerFormId);
                const bool floorOk = NamesFloorRef(dropped, item) && !dropped->extraList.HasType<RE::ExtraTextDisplayData>();
                NamesObserve("uninstall floor", { { "fixture", role }, { "identity", floor }, { "ok", floorOk } });
                allOk &= floorOk;
            }
            return allOk;
        }

        bool RecordNamesUninstallLocations()
        {
            auto& scene = g_namesSave;
            const auto [chest, marker] = ExpectedNamesChest(scene.expected);
            const auto items = ItemTracker::TakeSnapshotForSave();
            const auto chestEntry = std::ranges::find_if(items, [&](const auto& item) {
                return chest && item.key.ownerFormId == chest->GetFormID() &&
                    item.record.baseFormId == scene.chestGear.resultBaseFormId &&
                    item.gen1Record == scene.chestGear.resultGen1Record;
            });
            const auto floor = scene.floor.get();
            const auto floorEntry = floor ? ItemTracker::FindGen1NameEntry(NamesKey(floor->extraList), true) : std::nullopt;
            const auto floorGem = scene.floorGem.get();
            const auto floorGemEntry = NamesFloorGemEntry();
            const bool floorGemOk = floorGem && floorGemEntry && scene.expected.at("floorGemName") == floorGemEntry->appliedName &&
                NamesCustomText(&floorGem->extraList) == floorGemEntry->appliedName;
            NamesObserve("uninstall floor gem before save", { { "ok", floorGemOk },
                { "expected", scene.expected.at("floorGemName") },
                { "applied", floorGemEntry ? floorGemEntry->appliedName : std::string{} },
                { "text", floorGem ? NamesCustomText(&floorGem->extraList) : std::string{} } });
            if (chestEntry == items.end() || !floorEntry || scene.expected.at("floorName") != floorEntry->appliedName ||
                NamesCustomText(&floor->extraList) != floorEntry->appliedName || !floorGemOk) return false;
            const NamesProbeItem chestItem{ RE::TESForm::LookupByID<RE::TESBoundObject>(chestEntry->record.baseFormId),
                chestEntry->key, chestEntry->appliedName };
            if (!NamesNamedFixture(*chest, chestItem)) return false;
            scene.expected["items"]["chest"] = NamesIdentity(chestItem);
            scene.expected["items"]["chest"]["name"] = chestItem.name;
            scene.expected["floor"] = NamesIdentity({ floor->GetBaseObject(), floorEntry->key, {} });
            scene.expected["floorGem"] = NamesIdentity({ floorGem->GetBaseObject(), floorGemEntry->key, {} });
            scene.expected["floorGem"]["instance"] = scene.floorGemInstance;
            return true;
        }

        bool StripNamesUninstallFixtures(RE::PlayerCharacter& player)
        {
            auto& scene = g_namesSave;
            const auto [chest, marker] = ExpectedNamesChest(scene.expected);
            auto& savedChest = scene.expected.at("items").at("chest");
            const auto chestItem = ReadNamesIdentity(savedChest);
            const auto chestEntry = ItemTracker::FindGen1NameEntry(chestItem.key);
            const auto floorItem = ReadNamesIdentity(scene.expected.at("floor"));
            const auto floorEntry = ItemTracker::FindGen1NameEntry(floorItem.key, true);
            auto* floor = RE::TESForm::LookupByID<RE::TESObjectREFR>(floorItem.key.ownerFormId);
            const auto* cell = chest ? chest->GetParentCell() : nullptr;
            const bool chestOk = cell && !cell->IsAttached() && cell != player.GetParentCell() &&
                chestEntry && chestEntry->gen1Record == scene.chestGear.resultGen1Record &&
                chestEntry->appliedName == chestItem.name && NamesNamedFixture(*chest, chestItem);
            const bool floorOk = NamesFloorRef(floor, floorItem) && floorEntry && !floorEntry->appliedName.empty() &&
                scene.expected.at("floorName") == floorEntry->appliedName &&
                NamesCustomText(&floor->extraList) == floorEntry->appliedName;
            // The reloaded gem reference and its ledger entry must both come back from the save with the dropped name.
            const auto& savedFloorGem = scene.expected.at("floorGem");
            const auto floorGemItem = ReadNamesIdentity(savedFloorGem);
            const auto floorGemEntry = GemInventory::FindTrackedGemNameEntry(floorGemItem.key, true);
            auto* floorGem = RE::TESForm::LookupByID<RE::TESObjectREFR>(floorGemItem.key.ownerFormId);
            const bool floorGemOk = NamesFloorRef(floorGem, floorGemItem) && floorGemEntry &&
                floorGemEntry->gem.instanceId == savedFloorGem.at("instance").get<std::uint64_t>() &&
                !floorGemEntry->appliedName.empty() && scene.expected.at("floorGemName") == floorGemEntry->appliedName &&
                NamesCustomText(&floorGem->extraList) == floorGemEntry->appliedName;
            NamesObserve("uninstall pre-cleanup reload", { { "unloadedChest", chestOk }, { "savedFloorName", floorOk },
                { "savedFloorGemName", floorGemOk },
                { "staleHandles", { { "floor", static_cast<bool>(scene.floor.get()) },
                    { "floorGem", static_cast<bool>(scene.floorGem.get()) } } },
                { "floor", NamesFloorState(floor, floorItem, floorEntry ? floorEntry->appliedName : std::string{}) },
                { "floorGem", NamesFloorState(floorGem, floorGemItem, floorGemEntry ? floorGemEntry->appliedName : std::string{}) },
                { "floorGemInstance", floorGemEntry ? floorGemEntry->gem.instanceId : 0 } });
            if (!chestOk || !floorOk || !floorGemOk) return false;
            savedChest.erase("name");
            scene.expected.erase("floorName");
            scene.expected.erase("floorGemName");

            const auto cleanup = MapDeviceRuntime::RunSafeUninstallCleanup(&player);
            LogInfo(cleanup.message);
            if (!cleanup.ok || !MapDeviceRuntime::IsUninstallCleanupActive()) return false;
            const auto gemKey = GemInventory::FindPlayerTrackedKeyByInstanceId(&player, scene.slottedGem);
            const auto gem = gemKey ? GemInventory::FindTrackedGemNameEntry(*gemKey) : std::nullopt;
            const auto after = ItemTracker::TakeSnapshotForSave();
            const auto jewel = std::ranges::find_if(after, [&](const auto& item) {
                return item.key.ownerFormId == player.GetFormID() && item.gen1Record == scene.jewel;
            });
            const auto strippedFloorGem = GemInventory::FindTrackedGemNameEntry(floorGemItem.key, true);
            if (!gem || jewel == after.end() || !gem->appliedName.empty() || !jewel->appliedName.empty() ||
                !strippedFloorGem || !strippedFloorGem->appliedName.empty()) return false;
            scene.expected["items"]["returnedGem"] = NamesIdentity(NamesFixture(*gem));
            scene.expected["items"]["jewel"] = NamesIdentity({ RE::TESForm::LookupByID<RE::TESBoundObject>(jewel->record.baseFormId),
                jewel->key, {} });
            return NamesUninstallPhysical(player, false);
        }

        int NamesGemTextCount(RE::PlayerCharacter& player, RE::TESBoundObject* base)
        {
            int count = 0;
            (void)FindNamesExtra(player, base, [&](const auto& extra) {
                if (extra.template HasType<RE::ExtraTextDisplayData>()) ++count;
                return false;
            });
            return count;
        }

        void ObserveNamesUninstallBeforeInit(RE::PlayerCharacter& player)
        {
            auto& scene = g_namesSave;
            scene.observed = true;
            scene.beforeInitOk = NamesUninstallPhysical(player, false);
            for (const auto* role : { "bagGem", "returnedGem" }) {
                const auto item = ReadNamesIdentity(scene.expected.at("items").at(role));
                if (!item.base) { scene.beforeInitOk = false; continue; }
                const auto form = item.base->GetFormID();
                scene.gemCounts[form] = player.GetItemCount(item.base);
                scene.gemTextCounts[form] = NamesGemTextCount(player, item.base);
            }
            for (const auto& [form, count] : ExpectedGen1StarterByRuntimeForm()) {
                auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(form);
                if (!base) { scene.beforeInitOk = false; continue; }
                scene.gemCounts.try_emplace(form, player.GetItemCount(base));
                scene.gemTextCounts.try_emplace(form, NamesGemTextCount(player, base));
            }
        }

        bool NamesUninstallAfterInit(RE::PlayerCharacter& player)
        {
            const auto& scene = g_namesSave;
            const auto load = SaveLoad::GetLastLoadDiagnostics();
            const auto init = SaveLoad::GetLastPostLoadInitDiagnostics();
            const auto starter = ExpectedGen1StarterByRuntimeForm();
            int granted = 0;
            for (const auto& pair : starter) granted += pair.second;
            const bool loadOk = scene.observed && scene.beforeInitOk && load.decision &&
                load.decision->disposition == Core::SaveDisposition::FirstInstall &&
                load.receivedLoad && load.collectionComplete && load.coreVersion == 0 &&
                load.generation && load.generation->status == Core::GenerationRecordStatus::Missing &&
                ItemTracker::CountTracked() == 0 && GemInventory::CountTracked() == 0 &&
                ModState::AllowsGameplay() && !init.starterDeferredToPanel &&
                init.starterGrantedCount == static_cast<std::size_t>(granted) &&
                SaveLoad::GetStateCopy().starterGrantedIds == ExpectedGen1StarterIds();
            bool countsOk = true;
            for (const auto& [form, count] : scene.gemCounts) {
                auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(form);
                const auto added = starter.contains(form) ? starter.at(form) : 0;
                countsOk &= base && player.GetItemCount(base) == count + added &&
                    NamesGemTextCount(player, base) <= scene.gemTextCounts.at(form);
            }
            bool gemsOk = true;
            for (const auto* role : { "bagGem", "returnedGem" }) {
                const auto item = ReadNamesIdentity(scene.expected.at("items").at(role));
                gemsOk &= item.base && !NamesExtra(player, item) && !GemInventory::FindTrackedGemNameEntry(item.key);
            }
            bool itemsOk = true;
            for (const auto* role : { "player", "jewel" }) {
                const auto item = ReadNamesIdentity(scene.expected.at("items").at(role));
                const auto* extra = NamesExtra(player, item);
                itemsOk &= extra && !extra->HasType<RE::ExtraTextDisplayData>() && !ItemTracker::FindGen1NameEntry(item.key);
            }
            const bool ok = loadOk && countsOk && gemsOk && itemsOk;
            NamesObserve("uninstall after init", {
                { "starterGranted", init.starterGrantedCount },
                { "loadOk", loadOk },
                { "countsOk", countsOk },
                { "gemsOk", gemsOk },
                { "itemsOk", itemsOk },
                { "ok", ok }
            });
            return ok;
        }

        bool PrepareNamesLegacy(RE::PlayerCharacter& player)
        {
            auto& expected = g_namesSave.expected;
            const auto magic = NamesIdentify(player, Core::ItemRarity::Magic);
            const auto rare = NamesIdentify(player, Core::ItemRarity::Rare);
            const auto socket = NamesPrepareSocket(player);
            NamesProbeItem bag;
            const auto gem = NamesNewGem(player, kProbeSpark, 2, false, &bag);
            if (!magic.ok || !rare.ok || !socket || !gem || !NamesGemMatches(player, bag, 2)) return false;
            const auto magicItem = NamesFixture(magic);
            const auto rareItem = NamesFixture(rare);
            if (!NamesNamedFixture(player, magicItem) || !NamesNamedFixture(player, rareItem)) return false;
            expected["magic"] = NamesIdentity(magicItem);
            expected["rare"] = NamesIdentity(rareItem);
            expected["bag"] = NamesIdentity(bag);
            expected["gemInstance"] = gem->instanceId;
            expected["socket"] = *socket;
            for (const auto& item : { magicItem, rareItem, bag }) {
                auto* extra = NamesExtra(player, item);
                if (!extra || !extra->RemoveByType(RE::ExtraDataType::kTextDisplayData) ||
                    extra->HasType<RE::ExtraTextDisplayData>()) return false;
            }
            return true;
        }

        bool NamesNormalLoad()
        {
            const auto load = SaveLoad::GetLastLoadDiagnostics();
            return load.decision && load.decision->disposition == Core::SaveDisposition::Normal &&
                load.collectionComplete && load.coreVersion == Core::SaveRecord::kCoreVersion &&
                SaveLoad::WorldGemGeneration() == 1 && ModState::AllowsGameplay() &&
                !SaveLoad::HasPendingGen1Equipment();
        }

        bool NamesLegacyRestored(RE::PlayerCharacter& player, bool reloaded)
        {
            auto& expected = g_namesSave.expected;
            for (const auto [field, rarity] : { std::pair{ "magic", Core::Gen1Rarity::Magic },
                     std::pair{ "rare", Core::Gen1Rarity::Rare } }) {
                const auto item = ReadNamesIdentity(expected.at(field));
                if (!item.base) return false;
                const CraftActionResult result{ .ok = true, .resultBaseFormId = item.base->GetFormID(), .resultKey = item.key };
                const auto named = CheckNamedGear(player, result, rarity);
                if (!named || (reloaded && expected.at(field).at("appliedName") != named->appliedName)) return false;
                expected[field]["appliedName"] = named->appliedName;
            }
            const auto bag = ReadNamesIdentity(expected.at("bag"));
            const auto gem = GemInventory::FindTrackedGemNameEntry(bag.key);
            if (!bag.base || !gem || expected.at("gemInstance") != gem->gem.instanceId ||
                !NamesGemMatches(player, bag, 2)) return false;
            const auto socket = expected.at("socket").get<std::uint32_t>();
            const auto state = SaveLoad::GetStateCopy();
            const auto jewel = std::ranges::find(state.gen1SocketedJewels, socket, &Core::Gen1GearRecord::SocketedJewel::nodeId);
            if (jewel == state.gen1SocketedJewels.end() || (reloaded ?
                    expected.at("jewelName") != jewel->item.rareName : !jewel->item.rareName.empty())) return false;
            const auto returned = CraftingRuntime::UnsocketPassiveJewel(socket);
            const auto named = CheckNamedGear(player, returned, Core::Gen1Rarity::Rare);
            if (!named || !named->gen1Record || (reloaded && expected.at("jewelName") != named->gen1Record->rareName))
                return false;
            expected["jewelName"] = named->gen1Record->rareName;
            return CraftingRuntime::SocketPassiveJewel(socket, returned.resultBaseFormId, returned.resultKey.uniqueId).ok;
        }

        bool NamesCosaveVersions(const fs::path& path, bool legacy)
        {
            using namespace Core::SaveRecord;
            std::ifstream stream(path, std::ios::binary);
            const auto read = [&stream](auto& fields) {
                return static_cast<bool>(stream.read(reinterpret_cast<char*>(fields.data()), sizeof(fields)));
            };
            std::array<std::uint32_t, 5> header{};
            if (!read(header) || header[0] != 0x45534B53 || header[4] > 1024) return false;
            const std::array expected{ std::pair{ kRecordItems, legacy ? 3u : kItemsV4Version },
                std::pair{ kRecordGear, legacy ? 3u : kGearV4Version },
                std::pair{ kRecordGemKeys, legacy ? 2u : kGemKeysV3Version }, std::pair{ kRecordCore, kCoreVersion } };
            std::array<unsigned, expected.size()> seen{};
            unsigned spoe = 0;
            for (std::uint32_t i = 0; i < header[4]; ++i) {
                std::array<std::uint32_t, 3> plugin{};
                if (!read(plugin)) return false;
                if (plugin[0] != 0x53504F45) {
                    stream.seekg(plugin[2], std::ios::cur);
                    continue;
                }
                if (++spoe != 1 || plugin[1] > 1024) return false;
                auto remaining = plugin[2];
                for (std::uint32_t j = 0; j < plugin[1]; ++j) {
                    std::array<std::uint32_t, 3> chunk{};
                    if (remaining < sizeof(chunk) || !read(chunk) || chunk[2] > remaining - sizeof(chunk)) return false;
                    remaining -= static_cast<std::uint32_t>(sizeof(chunk)) + chunk[2];
                    const auto it = std::ranges::find_if(expected, [&](const auto& entry) { return entry.first == chunk[0]; });
                    if (it != expected.end()) {
                        if (it->second != chunk[1]) return false;
                        ++seen[static_cast<std::size_t>(it - expected.begin())];
                    }
                    stream.seekg(chunk[2], std::ios::cur);
                }
                if (remaining) return false;
            }
            return stream && stream.tellg() == static_cast<std::streamoff>(fs::file_size(path)) && spoe == 1 &&
                std::ranges::all_of(seen, [](unsigned count) { return count == 1; });
        }

        bool RequestNamesSave(bool beforeCleanup = false)
        {
            auto& scene = g_namesSave;
            const auto& stem = beforeCleanup ? scene.preCleanupSlot : scene.output;
            if (stem.empty() || SameSaveStem(stem, g_cfg.baselineSave) || !SaveLoad::SetTestSessionAllowedSlot(stem))
                return false;
            scene.saveSequence = SaveLoad::GetLastSaveDiagnostics().sequence;
            if (!RequestSessionSave(stem, /*requireVacant=*/true)) return false;
            auto& files = beforeCleanup ? scene.preCleanupFiles : scene.created;
            files = g_session.pendingSaveFiles;
            if (!files) return false;
            scene.step = beforeCleanup ? NamesSaveScene::Step::WaitPreCleanupSave : NamesSaveScene::Step::WaitSave;
            return true;
        }

        void CompleteNamesExtra()
        {
            g_namesSave.passed = true;
            g_session.completedNormally = true;
            FinishAndScheduleQuit("이름 시험 완료. 입력 세이브 보호를 확인합니다.");
        }

        void TickNamesSave(RE::PlayerCharacter& player, bool ready)
        {
            auto& scene = g_namesSave;
            using enum NamesSaveScene::Step;
            if (!ready) {
                if (scene.step == ChestCell) scene.readySince = {};
                return;
            }
            if (!ModState::AllowsGameplay()) {
                FinishAndScheduleQuit("입력 또는 왕복 저장이 정상 모드로 로드되지 않았습니다.");
                return;
            }
            if (SaveLoad::GetLastPostLoadInitDiagnostics().sequence <= scene.initSequence) return;
            switch (scene.step) {
            case Prepare:
                if (g_cfg.NamesExtraWrite()) {
                    if (!NamesNormalLoad() || (NamesUninstallMode() ? !PrepareNamesUninstall(player) :
                            !PrepareNamesLegacy(player) || !RequestNamesSave())) {
                        FinishAndScheduleQuit("시험 픽스처 준비 또는 저장 요청 실패.");
                    }
                    break;
                }
                if (NamesUninstallMode()) {
                    const auto [chest, marker] = ExpectedNamesChest(scene.expected);
                    if (!chest || !marker || !NamesUninstallAfterInit(player)) {
                        FinishAndScheduleQuit("이름 제거 영속성 또는 최초 설치 초기화 불일치.");
                        break;
                    }
                    player.MoveTo(marker);
                    scene.step = ChestCell;
                    break;
                }
                if (!NamesNormalLoad() || !NamesCosaveVersions(g_session.baselineSaves.front().sksePath, true) ||
                    !NamesLegacyRestored(player, false) || !RequestNamesSave()) {
                    FinishAndScheduleQuit("구판 이름 변환, 주얼 탈착 또는 왕복 저장 요청 실패.");
                }
                break;
            case Moved: {
                // Allow the delayed world stamp and the subsequent name-persistence task to drain. The
                // dropped gem schedules that task only once stamped, so restart the wait until it is. The
                // tracking queue drains on a per-frame budget, so leave it a generous margin before saving.
                const auto frame = MainUpdateHook::EngineFrameCount();
                if (!NamesFloorGemEntry()) {
                    if (frame < scene.droppedFrame + 600) {
                        scene.movedFrame = frame;
                    } else {
                        const auto floorGem = scene.floorGem.get();
                        const auto key = floorGem ? NamesKey(floorGem->extraList) : Core::InventoryItemKey{};
                        FinishAndScheduleQuit(std::format("바닥 젬이 600프레임 안에 바닥 장부와 연결되지 않았습니다(참조 {}, 키 {:08X}:{:04X}).",
                            floorGem ? "있음" : "없음", key.ownerFormId, key.uniqueId));
                    }
                    break;
                }
                if (frame < scene.movedFrame + 30) break;
                if (!RecordNamesUninstallLocations() || !RequestNamesSave(/*beforeCleanup=*/true))
                    FinishAndScheduleQuit("개명 상태의 장소 대조 또는 안전 제거 전 중간 저장 요청 실패.");
                break;
            }
            case WaitPreCleanupSave:
            case WaitSave: {
                const bool beforeCleanup = scene.step == WaitPreCleanupSave;
                const auto& created = beforeCleanup ? scene.preCleanupFiles : scene.created;
                if (!created) {
                    FinishAndScheduleQuit("저장 요청의 출력 파일 기록 누락.");
                    break;
                }
                const auto write = SaveLoad::GetLastSaveDiagnostics();
                bool matched = false;
                {
                    std::scoped_lock lock(g_msgMutex);
                    matched = g_saveMatched;
                }
                if (!matched || write.sequence <= scene.saveSequence) break;
                if (!write.complete || write.replayed || write.failedRecords || write.sequence != scene.saveSequence + 1) {
                    FinishAndScheduleQuit("코세이브 정상 저장 확인 실패.");
                    break;
                }
                const auto& files = *created;
                if (!SaveFileUpdated(files.ess, files.essBefore, g_session.pendingSaveRequestedAt) ||
                    !SaveFileUpdated(files.cosave, files.cosaveBefore, g_session.pendingSaveRequestedAt)) break;
                if (!NamesCosaveVersions(files.cosave, false)) {
                    FinishAndScheduleQuit("저장된 ITEM/GEAR/GKEY/CORE 버전 불일치.");
                    break;
                }
                // The showcase slot is reloaded once more so the run proves it loads with saving allowed.
                if (g_cfg.NamesExtraWrite() && !beforeCleanup && !NamesShowcaseMode()) {
                    CompleteNamesExtra();
                    break;
                }
                if (beforeCleanup && !ClearNamesFloorMemory()) {
                    FinishAndScheduleQuit("중간 저장 뒤 재로드 전 바닥 이름 메모리 제거 실패.");
                    break;
                }
                scene.initSequence = SaveLoad::GetLastPostLoadInitDiagnostics().sequence;
                if (!RequestLoadSave(beforeCleanup ? scene.preCleanupSlot : scene.output)) {
                    FinishAndScheduleQuit(beforeCleanup ? "안전 제거 전 중간 재로드 요청 실패." : "왕복 저장 재로드 요청 실패.");
                    break;
                }
                scene.readySince = {};
                scene.step = beforeCleanup ? ReloadForCleanup : Reload;
                break;
            }
            case ReloadForCleanup: {
                {
                    std::scoped_lock lock(g_msgMutex);
                    if (!g_postLoadSignaled || !g_postLoadSucceeded) break;
                }
                const auto now = Clock::now();
                if (scene.readySince == Clock::time_point{}) {
                    BlockSessionManualSaves(player);
                    scene.readySince = now;
                    break;
                }
                if (now - scene.readySince < std::chrono::milliseconds(1500)) break;
                if (!NamesNormalLoad() || !StripNamesUninstallFixtures(player) || !RequestNamesSave())
                    FinishAndScheduleQuit("중간 재로드 뒤 안전 제거, 반환품 확인 또는 최종 저장 실패.");
                break;
            }
            case Reload: {
                {
                    std::scoped_lock lock(g_msgMutex);
                    if (!g_postLoadSignaled || !g_postLoadSucceeded) break;
                }
                if (NamesShowcaseMode()) {
                    const auto now = Clock::now();
                    if (scene.readySince == Clock::time_point{}) {
                        // The session only sets the saving guard again below, so this is the flag the slot carries.
                        // RequestSessionSave clears it around the save; a slot that kept it would refuse the user's saves.
                        scene.showcaseSavingDisabled =
                            player.GetGameStatsData().byCharGenFlag.any(SaveDisableFlag::kDisableSaving);
                        BlockSessionManualSaves(player);
                        scene.readySince = now;
                        break;
                    }
                    // Load-time scripts may still change the controls, so judge them a moment after the load. The slot
                    // must carry the player's controls as the scene found them in the baseline save.
                    if (now - scene.readySince < std::chrono::seconds(2)) break;
                    const bool controls = NamesShowcaseControlsRestored();
                    NamesObserve("showcase reload", { { "save", scene.output }, { "savingDisabled", scene.showcaseSavingDisabled },
                        { "controls", std::format("{:08X}", NamesPlayerControls()) }, { "controlsEnabled", controls } });
                    if (!scene.showcaseSavingDisabled && controls && NamesNormalLoad() && NamesShowcaseRestored(player))
                        CompleteNamesExtra();
                    else
                        FinishAndScheduleQuit("NT7 세이브를 다시 불러온 뒤 저장 금지 표시나 꺼진 조작이 남았거나 시험물 이름이 맞지 않습니다.");
                    break;
                }
                BlockSessionManualSaves(player);
                if (NamesNormalLoad() && NamesLegacyRestored(player, true)) CompleteNamesExtra();
                else FinishAndScheduleQuit("왕복 재로드 뒤 장비·젬·주얼 이름 불일치.");
                break;
            }
            case ChestCell: {
                const auto [chest, marker] = ExpectedNamesChest(scene.expected);
                const auto* cell = chest ? chest->GetParentCell() : nullptr;
                if (!cell || !cell->IsAttached() || player.GetParentCell() != cell) {
                    scene.readySince = {};
                    break;
                }
                const auto now = Clock::now();
                if (scene.readySince == Clock::time_point{}) scene.readySince = now;
                if (now - scene.readySince < std::chrono::milliseconds(500)) break;
                if (NamesUninstallPhysical(player, true, true)) CompleteNamesExtra();
                else FinishAndScheduleQuit("영구 상자 셀 로드 뒤 이름 제거 불일치.");
                break;
            }
            }
        }

        void FinalizeNamesExtra()
        {
            auto& scene = g_namesSave;
            bool ok = scene.passed && !g_runError && !g_failCount && !g_warnCount;
            std::string detail = ok ? "시험과 입력 불변 확인 완료." : "시험 또는 입력 불변 확인 실패.";
            const auto removeCreatedFiles = [&](const std::optional<SaveFiles>& files, std::string_view label) {
                if (!files || files->essBefore || files->cosaveBefore) return;
                for (const auto& path : { files->ess, files->cosave }) {
                    std::error_code error;
                    fs::remove(path, error);
                    if (error) {
                        ok = false;
                        detail += std::format(" {} 정리 실패: {}", label, error.message());
                    }
                }
            };
            removeCreatedFiles(scene.preCleanupFiles, "안전 제거 전 중간 저장");
            auto temporary = scene.expectation;
            temporary += ".write";
            bool hasTemporary = false;
            try {
                if (ok && g_cfg.NamesExtraWrite() && !NamesShowcaseMode()) {
                    std::error_code error;
                    if (fs::exists(temporary)) {
                        ok = false;
                    } else {
                        const auto payload = scene.expected.dump(2);
                        std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
                        hasTemporary = static_cast<bool>(stream);
                        stream << payload << '\n';
                        stream.close();
                        if (stream) fs::rename(temporary, scene.expectation, error);
                        ok = stream && !error;
                    }
                    if (!ok) {
                        detail = "기대치 JSON 게시 실패.";
                    }
                } else if (scene.ownsExpectation) {
                    // Only a passed verify uses the expectation up; after a failure (a load that broke on a changed
                    // mod list, an occupied output slot) it stays so the verify can run again.
                    if (!ok) {
                        detail += " 기대치 JSON은 다시 검증할 수 있게 남겨 둠.";
                    } else if (!fs::remove(scene.expectation)) {
                        ok = false;
                        detail = "기대치 JSON 삭제 실패.";
                    }
                }
            } catch (const std::exception& error) {
                ok = false;
                detail = error.what();
            }
            if (!ok && hasTemporary) {
                std::error_code error;
                fs::remove(temporary, error);
                if (error) detail += " 임시 JSON 정리 실패: " + error.message();
            }
            if (!ok) removeCreatedFiles(scene.created, "출력 저장");
            Check(g_cfg.namesExtraMode, ok, detail);
        }
