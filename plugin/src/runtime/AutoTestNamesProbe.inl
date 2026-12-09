        constexpr auto kNamesProbeExpectation = "namesprobe_expect.json";
        struct PermanentChestCandidate
        {
            RE::FormID chestRef;
            RE::FormID moveToMarker;
        };
        constexpr std::array<PermanentChestCandidate, 2> kNamesProbePermanentChests{{
            // RiverwoodSleepingGiantInn: MQ201PlayerGearContainer and the main-floor Delphine marker.
            { 0x000539EF, 0x000ADE4E },
            // WhiterunDragonsreachBasement: WhiterunJailEvidenceChest and a floor XMarker.
            { 0x000267E8, 0x0010D9F6 }
        }};
        constexpr float kNamesProbeTemper = 1.2f;
        constexpr float kNamesProbeReTemper = 1.5f;
        constexpr std::array kNamesProbeMarkers{ "* 강철 단검", "강철 단검**", "★ 강철 단검", "강철 단검★★" };
        constexpr std::array<std::uint8_t, 2> kNamesProbeGemLevels{ 2, 3 };
        constexpr std::string_view kNamesShadowOriginal = "N0 원본 참조 이름";
        constexpr std::string_view kNamesShadowLocal = "N0 로컬 이름";

        enum class NamesProbeStep {
            Prepare, InventoryRows, ContainerRows, ContainerSelected, StoreResult, Drop, PickUp, PickedUp,
            ShadowPickUp, ShadowPickedUp, PrepareRemaining, Reopened, ReopenedSelected, Save, WaitSave,
            ReloadForStrip, VerifyChestCell
        };
        constexpr std::array kNamesProbeSteps{ "prepare", "inventoryRows", "containerRows", "containerSelected",
            "storeResult", "drop", "pickUp", "pickedUp", "shadowPickUp", "shadowPickedUp", "prepareRemaining",
            "reopened", "reopenedSelected", "save", "waitSave", "reloadForStrip", "verifyChestCell" };
        static_assert(kNamesProbeSteps.size() == static_cast<std::size_t>(NamesProbeStep::VerifyChestCell) + 1);

        struct NamesProbeItem
        {
            RE::TESBoundObject* base = nullptr;
            Core::InventoryItemKey key{};
            std::string name;
        };

        struct NamesProbeScene
        {
            NamesProbeStep step{};
            Clock::time_point since{};
            std::uint64_t frame = 0;
            std::optional<std::string> abortReason;
            Clock::time_point closingSince{};
            fs::path path;
            bool ownsExpectation = false;
            bool saveRequested = false;
            bool readyToPublish = false;
            bool verified = false;
            bool inventoryOpened = false;
            bool containerOpened = false;
            Clock::time_point readySince{};
            Clock::time_point switchSideAt{};
            json expected;
            RE::ObjectRefHandle chest;
            RE::ObjectRefHandle dropped;
            RE::TESBoundObject* shadowBase = nullptr;
            RE::ObjectRefHandle shadowOrig;
            NamesProbeItem shadowItem;
            bool shadowFixtureOk = false;
            bool commonLibShadow = false;
            std::array<NamesProbeItem, 2> daggers;
            std::array<NamesProbeItem, 2> gems;
            NamesProbeItem longName;
            Core::Gen1ItemRecord movedRecord;
            int selectedIndex = -1;
            int beforeStore = 0;
            unsigned reopenedChoice = 0;
            bool namesCasesOk = false;
            bool chestPrepared = false;
            bool floorControl = false;
            bool floorRemoved = false;
            bool chestDirectOk = false;
            Clock::time_point chestCellAttachedAt{};
            unsigned savePass = 0;
            std::optional<SaveFiles> createdSaveFiles;
            Clock::time_point reloadReadyAt{};
            std::uint64_t saveSequence = 0;
        } g_namesProbe;

        void NextNamesProbe(NamesProbeStep step)
        {
            g_namesProbe.step = step;
            g_namesProbe.since = Clock::now();
            g_namesProbe.readySince = {};
            g_namesProbe.frame = MainUpdateHook::EngineFrameCount();
        }

        void NamesObserve(std::string_view part, const json& detail)
        {
            WriteLine("OBSERVE", std::format("{} {}", part, detail.dump(-1, ' ', false, json::error_handler_t::replace)));
        }

        bool NamesProbeMenusClosed()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && (!g_namesProbe.inventoryOpened || !ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME)) &&
                (!g_namesProbe.containerOpened || !ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME));
        }

        bool AbortNamesProbe(const std::string& reason)
        {
            auto& probe = g_namesProbe;
            if (probe.readyToPublish || probe.verified) return true;
            if (!probe.abortReason) {
                probe.abortReason = reason;
                probe.closingSince = Clock::now();
                if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                    if (probe.inventoryOpened)
                        queue->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kForceHide, nullptr);
                    if (probe.containerOpened)
                        queue->AddMessage(RE::ContainerMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kForceHide, nullptr);
                }
            }
            if ((probe.inventoryOpened || probe.containerOpened) && !NamesProbeMenusClosed() &&
                Clock::now() - probe.closingSince < std::chrono::seconds(3)) return false;
            Check("N0-Abort", false, std::format("{} menuClosed={}", reason,
                (!probe.inventoryOpened && !probe.containerOpened) || NamesProbeMenusClosed()));
            // The protected session quits without a save on abort, discarding its in-memory fixtures.
            return true;
        }

        void BeginNamesProbe()
        {
            g_namesProbe = {};
            g_namesProbe.path = g_reportPath.parent_path() / kNamesProbeExpectation;
            NextNamesProbe(NamesProbeStep::Prepare);
        }

        std::string NamesString(const char* name)
        {
            return name ? name : "";
        }

        int NamesItemCount(RE::TESObjectREFR& owner, RE::TESBoundObject* base)
        {
            const auto counts = owner.GetInventoryCounts([base](RE::TESBoundObject& item) { return &item == base; }, true);
            const auto found = counts.find(base);
            return found == counts.end() ? 0 : found->second;
        }

        template <class Match>
        RE::ExtraDataList* FindNamesExtra(RE::TESObjectREFR& owner, RE::TESBoundObject* base, Match match)
        {
            const auto* changes = owner.GetInventoryChanges(true);
            if (!changes || !changes->entryList) return nullptr;
            RE::ExtraDataList* found = nullptr;
            for (const auto* entry : *changes->entryList) {
                if (!entry || entry->object != base || !entry->extraLists) continue;
                for (auto* extra : *entry->extraLists) {
                    if (!extra || !match(*extra)) continue;
                    if (found) return nullptr;
                    found = extra;
                }
            }
            return found;
        }

        Core::NameOwnershipInput NamesOwnership(RE::ExtraDataList& extra, RE::TESBoundObject& base, std::string_view applied)
        {
            const auto* text = extra.GetByType<RE::ExtraTextDisplayData>();
            auto* handle = extra.GetByType<RE::ExtraReferenceHandle>();
            const auto original = handle ? handle->GetOriginalReference() : nullptr;
            const auto* baseName = base.GetName();
            return {
                .hasShadowingOriginalRefName = original && !original->IsDeleted() &&
                    original->extraList.HasType(RE::ExtraDataType::kTextDisplayData),
                .hasDisplayNameText = text && text->displayNameText,
                .hasOwnerQuest = text && text->ownerQuest,
                .isPlayerSet = text && text->IsPlayerSet(),
                .displayName = text ? std::string_view(text->displayName) : std::string_view{},
                .customNameLength = text ? text->customNameLength : std::uint16_t{0},
                .baseFormName = baseName ? std::string_view(baseName) : std::string_view{},
                .appliedName = applied
            };
        }

        Core::InventoryItemKey NamesKey(RE::ExtraDataList& extra)
        {
            const auto* unique = extra.GetByType<RE::ExtraUniqueID>();
            return unique ? Core::InventoryItemKey{ unique->baseID, unique->uniqueID } : Core::InventoryItemKey{};
        }

        RE::ExtraDataList* NamesExtra(RE::TESObjectREFR& owner, const NamesProbeItem& item)
        {
            if (!item.base || !item.key.IsValid() || item.key.ownerFormId != owner.GetFormID()) return nullptr;
            return FindNamesExtra(owner, item.base, [&item](RE::ExtraDataList& extra) { return NamesKey(extra) == item.key; });
        }

        bool NamesMatch(RE::ExtraDataList* extra, RE::TESBoundObject& base, std::string_view custom, std::string_view displayed)
        {
            const auto* text = extra ? extra->GetByType<RE::ExtraTextDisplayData>() : nullptr;
            return text && text->IsPlayerSet() && text->customNameLength == custom.size() &&
                Core::ExtractCustomBaseName(text->displayName, true, text->customNameLength) == custom &&
                NamesString(extra->GetDisplayName(&base)) == displayed;
        }

        bool SetNamesProbeName(RE::ExtraDataList* extra, std::string_view name)
        {
            if (!extra || name.empty() || name.size() > Core::kMaxGen1NameBytes || !Core::IsValidUtf8DisplayName(name)) return false;
            const std::string terminated(name);
            extra->SetOverrideName(terminated.c_str());
            const auto* text = extra->GetByType<RE::ExtraTextDisplayData>();
            return text && text->IsPlayerSet() && text->displayName == name && text->customNameLength == name.size();
        }

        bool AddNamesProbeItem(RE::TESObjectREFR& owner, NamesProbeItem& item, const Core::Gen1ItemRecord* record = nullptr)
        {
            RE::ExtraDataList* extra = nullptr;
            item.key = ItemTracker::AddObjectWithTrackedUniqueId(&owner, item.base, UniqueIdUtil::CreateGameExtraDataList(),
                &extra, ItemTracker::UntrackedAddPolicy::RemoveAgain, nullptr, true);
            return item.key.IsValid() && SetNamesProbeName(extra, item.name) &&
                (!record || ItemTracker::UpsertGen1(item.key, item.base->GetFormID(), *record, false, true));
        }

        std::optional<Core::Gen1ItemRecord> RollNamesProbeGear(RE::TESBoundObject* base, Core::Gen1Rarity rarity, unsigned seed)
        {
            const auto* pack = EquipmentSync::Gen1Items();
            const auto category = EquipmentSync::ClassifyGen1Equipment(base);
            if (!pack || !category) return std::nullopt;
            std::mt19937_64 rng(seed);
            return Core::IdentifyGen1Item(*pack, category->family, category->defence, SaveLoad::GetStateCopy().exileLevel, rarity, rng);
        }

        bool PrepareNamesProbe(RE::PlayerCharacter& player)
        {
            auto& probe = g_namesProbe;
            RE::TESBoundObject* dagger = nullptr;
            for (const auto id : { kSteelDaggerId, kIronDaggerId }) {
                auto* candidate = RE::TESForm::LookupByID<RE::TESObjectWEAP>(id);
                if (candidate && !player.GetItemCount(candidate) && EquipmentSync::ClassifyGen1Equipment(candidate).has_value()) {
                    dagger = candidate;
                    break;
                }
            }
            if (!dagger) {
                if (auto* handler = RE::TESDataHandler::GetSingleton()) {
                    for (auto* candidate : handler->GetFormArray<RE::TESObjectWEAP>()) {
                        if (candidate && candidate->GetFormID() < 0x01000000 && candidate->GetPlayable() &&
                            !candidate->formEnchanting && candidate->GetWeaponType() == RE::WEAPON_TYPE::kOneHandDagger &&
                            candidate->GetName() && *candidate->GetName() && !player.GetItemCount(candidate) &&
                            EquipmentSync::ClassifyGen1Equipment(candidate).has_value()) {
                            dagger = candidate;
                            break;
                        }
                    }
                }
            }
            auto* spark = FormIds::Lookup<RE::TESObjectMISC>(Core::GemForms::ActiveForm(1, kProbeSpark));
            auto* chestBase = RE::TESForm::LookupByID<RE::TESObjectCONT>(kProbeChestBase);
            if (!dagger || !spark || !chestBase || chestBase->numContainerObjects ||
                chestBase->data.flags.any(RE::CONT_DATA::Flag::kRespawn)) return false;
            const auto chest = player.PlaceObjectAtMe(chestBase, false);
            if (!chest) return false;
            probe.chest = chest->CreateRefHandle();
            if (!probe.chest) return false;
            auto position = player.GetPosition();
            position.x += 96.0f * std::sin(player.GetAngleZ());
            position.y += 96.0f * std::cos(player.GetAngleZ());
            chest->SetPosition(position);

            const auto magic = RollNamesProbeGear(dagger, Core::Gen1Rarity::Magic, 440);
            const auto rare = RollNamesProbeGear(dagger, Core::Gen1Rarity::Rare, 443);
            if (!magic || !rare || magic->rarity != Core::Gen1Rarity::Magic || rare->rarity != Core::Gen1Rarity::Rare) return false;
            probe.movedRecord = *magic;
            probe.daggers = { NamesProbeItem{ dagger, {}, "N0 매직 단검" }, NamesProbeItem{ dagger, {}, "N0 희귀 단검" } };
            if (!AddNamesProbeItem(player, probe.daggers[0], &*magic) || !AddNamesProbeItem(player, probe.daggers[1], &*rare)) return false;
            player.AddObjectToContainer(dagger, nullptr, 1, nullptr);

            const auto firstGem = SaveLoad::GetStateCopy().nextGemInstanceId;
            if (!firstGem || firstGem > std::numeric_limits<std::uint64_t>::max() - probe.gems.size()) return false;
            SaveLoad::UpdateState([](auto& state) { state.nextGemInstanceId += 2; });
            probe.gems = { NamesProbeItem{ spark, {}, "스킬 젬: 전기불꽃 Lv.2" }, NamesProbeItem{ spark, {}, "스킬 젬: 전기불꽃 Lv.3" } };
            for (auto& item : probe.gems) {
                const auto index = static_cast<std::size_t>(&item - probe.gems.data());
                Core::GemInstance gem;
                gem.instanceId = firstGem + index;
                gem.gemId = kProbeSpark;
                gem.level = kNamesProbeGemLevels[index];
                gem.socketCount = 2;
                const auto key = GemInventory::ReturnGemToPlayerInventory(&player, gem);
                if (!key) return false;
                item.key = *key;
                if (!SetNamesProbeName(NamesExtra(player, item), item.name)) return false;
            }
            return player.GetItemCount(dagger) == 3;
        }

        std::optional<int> NamesProbeRow(const Tip::Sample& sample, const NamesProbeItem& item, bool compareName = true)
        {
            if (!item.base || !item.key.IsValid()) return {};
            const auto index = Tip::FindRow(sample, item.key, item.base->GetFormID());
            if (!index) return {};
            const auto& row = sample.data.at("rows").at(static_cast<std::size_t>(*index));
            if (row.at("count") != 1 || (compareName && row.at("name") != item.name)) return {};
            return index;
        }

        bool NamesProbeSelection(const Tip::Sample& sample, const NamesProbeItem& item)
        {
            const auto& data = sample.data;
            return sample.selected && data.at("selectedIndex") == g_namesProbe.selectedIndex &&
                data.at("marker").at("match") == true && NamesProbeRow(sample, item, false) == g_namesProbe.selectedIndex;
        }

        bool NamesProbeInventoryRows(const Tip::Sample& sample)
        {
            const auto& probe = g_namesProbe;
            std::set<int> indexes;
            for (const auto* group : { &probe.daggers, &probe.gems }) {
                for (const auto& item : *group) {
                    const auto index = NamesProbeRow(sample, item);
                    if (!index || !indexes.insert(*index).second) return false;
                }
            }
            const auto* base = probe.daggers[0].base;
            const auto& rows = sample.data.at("rows");
            return std::ranges::count_if(rows, [base, &indexes](const json& row) {
                return row.contains("form") && row.at("form") == base->GetFormID() && row.at("count") == 1 &&
                    row.at("name") == NamesString(base->GetName()) && !indexes.contains(row.at("index").get<int>()) &&
                    std::ranges::all_of(row.at("extras"), [](const json& extra) {
                        const auto& ledger = extra.contains("ledger") ? extra.at("ledger") : json{};
                        return extra.at("displayName") == false &&
                            (!ledger.is_object() || (ledger.at("itemTracker").is_null() && ledger.at("gemInventory").is_null()));
                    });
            }) == 1;
        }

        json NamesProbeExpectedItem(const NamesProbeItem& item, std::string_view displayed, float health = 1.0f)
        {
            return { { "base", item.base->GetFormID() }, { "owner", item.key.ownerFormId }, { "uid", item.key.uniqueId },
                { "name", item.name }, { "display", displayed }, { "customNameLength", item.name.size() }, { "health", health } };
        }

        Core::InventoryItemKey NamesExpectedKey(const json& entry)
        {
            return { entry.at("owner").get<RE::FormID>(), entry.at("uid").get<std::uint16_t>() };
        }

        bool CheckNamesProbeItem(RE::TESObjectREFR* owner, const json& entry, bool checkLedger = false)
        {
            NamesProbeItem item{ RE::TESForm::LookupByID<RE::TESBoundObject>(entry.at("base").get<RE::FormID>()),
                NamesExpectedKey(entry), entry.at("name").get<std::string>() };
            auto* extra = owner ? NamesExtra(*owner, item) : nullptr;
            if (!extra || NamesKey(*extra) != item.key || extra->GetCount() != 1) return false;
            const auto* health = extra->GetByType<RE::ExtraHealth>();
            const float expectedHealth = entry.at("health").get<float>();
            if (!std::isfinite(expectedHealth) ||
                std::abs((health ? health->health : 1.0f) - expectedHealth) > 0.0001f) return false;
            if (item.name.empty()) {
                return !extra->HasType(RE::ExtraDataType::kTextDisplayData) &&
                    NamesString(extra->GetDisplayName(item.base)) == entry.at("display").get<std::string>();
            }
            return item.name.size() == entry.at("customNameLength") &&
                NamesMatch(extra, *item.base, item.name, entry.at("display").get<std::string>()) &&
                (!checkLedger || ItemTracker::FindGen1ByKey(item.key, item.base->GetFormID()).has_value());
        }

        RE::ExtraDataList* AddNamesTemperStack(RE::PlayerCharacter& player, RE::TESBoundObject* base)
        {
            const auto preTotal = player.GetItemCount(base);
            auto* stack = UniqueIdUtil::CreateGameExtraDataList();
            if (!stack) return nullptr;
            stack->Add(new RE::ExtraHealth(kNamesProbeTemper));
            stack->Add(new RE::ExtraCount(2));
            player.AddObjectToContainer(base, stack, 2, nullptr);
            const auto postTotal = player.GetItemCount(base);
            auto* found = postTotal == preTotal + 2 ? FindNamesExtra(player, base, [](RE::ExtraDataList& extra) {
                const auto* health = extra.GetByType<RE::ExtraHealth>();
                const auto* text = extra.GetByType<RE::ExtraTextDisplayData>();
                const auto key = NamesKey(extra);
                return extra.GetCount() == 2 && health && std::abs(health->health - kNamesProbeTemper) < 0.0001f &&
                    (!key.IsValid() || !ItemTracker::FindGen1ByKey(key).has_value()) &&
                    (!text || !text->IsPlayerSet());
            }) : nullptr;
            if (!found) {
                auto extras = json::array();
                if (const auto* changes = player.GetInventoryChanges(true); changes && changes->entryList) {
                    for (const auto* entry : *changes->entryList) {
                        if (!entry || entry->object != base || !entry->extraLists) continue;
                        for (const auto* extra : *entry->extraLists) {
                            if (!extra) continue;
                            const auto* health = extra->GetByType<RE::ExtraHealth>();
                            const auto* uid = extra->GetByType<RE::ExtraUniqueID>();
                            extras.push_back({ { "count", extra->GetCount() }, { "health", health ? health->health : 1.0f },
                                { "uid", uid ? uid->uniqueID : 0 },
                                { "hasText", extra->HasType(RE::ExtraDataType::kTextDisplayData) } });
                        }
                    }
                }
                NamesObserve("N0-3 temper stack", { { "preTotal", preTotal }, { "postTotal", postTotal }, { "extras", extras } });
            }
            return found;
        }

        bool ProbeNamesCustomTemperSplit(RE::PlayerCharacter& player, RE::TESBoundObject* base, std::string_view suffix)
        {
            auto* stack = AddNamesTemperStack(player, base);
            NamesProbeItem item{ base, {}, "N0 커스텀 단련 스택" };
            const auto expectedDisplay = item.name + std::string(suffix);
            if (!SetNamesProbeName(stack, item.name)) return false;
            const auto displayed = NamesString(stack->GetDisplayName(base));
            const auto* sourceText = stack->GetByType<RE::ExtraTextDisplayData>();
            if (displayed != expectedDisplay || !sourceText || std::string_view(sourceText->displayName) != expectedDisplay ||
                sourceText->customNameLength != item.name.size()) {
                NamesObserve("N0-3 custom stack precondition", { { "displayed", displayed }, { "expected", expectedDisplay },
                    { "stored", sourceText ? std::string_view(sourceText->displayName) : std::string_view{} },
                    { "customNameLength", sourceText ? sourceText->customNameLength : 0 } });
                return false;
            }
            const auto before = player.GetItemCount(base);
            RE::ExtraDataList* split = nullptr;
            item.key = ItemTracker::EnsureUniqueId(&player, base, stack, &split);
            const auto* health = split ? split->GetByType<RE::ExtraHealth>() : nullptr;
            const bool matches = item.key.IsValid() && split && split->GetCount() == 1 && health &&
                health->health == kNamesProbeTemper && player.GetItemCount(base) == before &&
                NamesMatch(split, *base, item.name, expectedDisplay);
            NamesObserve("N0-3 custom stack split", { { "matches", matches }, { "uid", item.key.uniqueId },
                { "display", split ? NamesString(split->GetDisplayName(base)) : std::string{} }, { "expected", expectedDisplay } });
            if (matches) g_namesProbe.expected["customTemperedSplit"] = NamesProbeExpectedItem(item, expectedDisplay, kNamesProbeTemper);
            return matches;
        }

        bool ProbeNamesTemper(RE::PlayerCharacter& player)
        {
            auto* base = g_namesProbe.daggers[0].base;
            auto* stack = AddNamesTemperStack(player, base);
            if (!stack) return false;
            const auto baseName = NamesString(base->GetName());
            const auto tempered = NamesString(stack->GetDisplayName(base));
            const auto* originalText = stack->GetByType<RE::ExtraTextDisplayData>();
            if (baseName.empty() || !tempered.starts_with(baseName) || tempered == baseName ||
                !originalText || originalText->IsPlayerSet() || originalText->displayName.empty()) {
                NamesObserve("N0-3 precondition", { { "base", baseName }, { "tempered", tempered },
                    { "hasText", originalText != nullptr }, { "playerSet", originalText && originalText->IsPlayerSet() } });
                return false;
            }
            const auto suffix = tempered.substr(baseName.size());
            const auto before = player.GetItemCount(base);
            RE::ExtraDataList* extra = nullptr;
            NamesProbeItem item{ base, ItemTracker::EnsureUniqueId(&player, base, stack, &extra), "N0 단련 단검" };
            if (!item.key.IsValid() || !extra || extra->GetCount() != 1 || player.GetItemCount(base) != before) return false;
            if (auto* leftover = FindNamesExtra(player, base, [&item](RE::ExtraDataList& list) {
                const auto* h = list.GetByType<RE::ExtraHealth>();
                const auto key = NamesKey(list);
                return list.GetCount() == 1 && h && h->health == kNamesProbeTemper &&
                    key != item.key && (!key.IsValid() || !ItemTracker::FindGen1ByKey(key).has_value());
            })) {
                player.RemoveItem(base, 1, RE::ITEM_REMOVE_REASON::kRemove, leftover, nullptr);
            }
            const auto* splitText = extra->GetByType<RE::ExtraTextDisplayData>();
            auto* health = extra->GetByType<RE::ExtraHealth>();
            const bool split = (!splitText || !splitText->IsPlayerSet()) && health && health->health == kNamesProbeTemper &&
                NamesString(extra->GetDisplayName(base)) == tempered;
            if (!split || !SetNamesProbeName(extra, item.name)) return false;
            const auto afterSet = NamesString(extra->GetDisplayName(base));
            if (afterSet != item.name + suffix) {
                NamesObserve("N0-3 initial temper", { { "display", afterSet }, { "expected", item.name + suffix } });
                return false;
            }
            health->health = kNamesProbeReTemper;
            const RE::ExtraTextDisplayData reTemperedBase(base, kNamesProbeReTemper);
            const std::string_view reBase = reTemperedBase.displayName;
            if (!reBase.starts_with(baseName) || reBase.size() == baseName.size()) return false;
            const auto expectedDisplay = item.name + std::string(reBase.substr(baseName.size()));
            const auto afterReTemper = NamesString(extra->GetDisplayName(base));
            const auto* reTemperText = extra->GetByType<RE::ExtraTextDisplayData>();
            const auto length = reTemperText ? reTemperText->customNameLength : 0u;
            const bool reTempered = afterReTemper == expectedDisplay && length == item.name.size();
            const bool removed = extra->RemoveByType(RE::ExtraDataType::kTextDisplayData);
            const auto afterRemove = NamesString(extra->GetDisplayName(base));
            const auto* restoredText = extra->GetByType<RE::ExtraTextDisplayData>();
            const bool restored = removed && restoredText && !restoredText->IsPlayerSet() && afterRemove == reBase;
            const bool namedAgain = SetNamesProbeName(extra, item.name) && NamesMatch(extra, *base, item.name, expectedDisplay);
            NamesObserve("N0-3", { { "split", split }, { "base", baseName }, { "plainTempered", tempered },
                { "afterSet", afterSet }, { "afterReTemper", afterReTemper }, { "expectedReTemper", expectedDisplay },
                { "customNameLength", length }, { "afterRemove", afterRemove }, { "uid", item.key.uniqueId } });
            g_namesProbe.expected["tempered"] = NamesProbeExpectedItem(item, expectedDisplay, kNamesProbeReTemper);
            const bool customSplit = ProbeNamesCustomTemperSplit(player, base, suffix);
            return reTempered && restored && namedAgain && customSplit;
        }

        bool PrepareNamesShadow(RE::PlayerCharacter& player)
        {
            auto& probe = g_namesProbe;
            for (const auto id : kItemsTempOneHandIds) {
                auto* candidate = RE::TESForm::LookupByID<RE::TESObjectWEAP>(id);
                if (candidate && candidate != probe.daggers[0].base && !player.GetItemCount(candidate)) {
                    probe.shadowBase = candidate;
                    break;
                }
            }
            if (!probe.shadowBase) return false;
            const auto placed = player.PlaceObjectAtMe(probe.shadowBase, true);
            if (!placed || !SetNamesProbeName(&placed->extraList, kNamesShadowOriginal)) return false;
            probe.dropped = placed->CreateRefHandle();
            return static_cast<bool>(probe.dropped);
        }

        bool ObserveAndClearNamesNaturalShadow(RE::PlayerCharacter& player)
        {
            auto& probe = g_namesProbe;
            auto* extra = FindNamesExtra(player, probe.shadowBase, [](const RE::ExtraDataList&) { return true; });
            auto* handle = extra ? extra->GetByType<RE::ExtraReferenceHandle>() : nullptr;
            const auto original = handle ? handle->GetOriginalReference() : nullptr;
            const auto* originalText = original && !original->IsDeleted() ?
                original->extraList.GetByType<RE::ExtraTextDisplayData>() : nullptr;
            const auto* local = extra ? extra->GetByType<RE::ExtraTextDisplayData>() : nullptr;
            const auto* effective = extra ? extra->GetExtraTextDisplayData() : nullptr;
            const auto count = player.GetItemCount(probe.shadowBase);
            NamesObserve("N0-4 natural", { { "pickedCount", count }, { "inventoryExtra", extra != nullptr },
                { "referenceHandle", handle != nullptr }, { "original", original ? original->GetFormID() : 0 },
                { "originalAlive", original && !original->IsDeleted() },
                { "originalName", originalText ? std::string_view(originalText->displayName) : std::string_view{} },
                { "localName", local ? std::string_view(local->displayName) : std::string_view{} },
                { "effectiveName", effective ? std::string_view(effective->displayName) : std::string_view{} },
                { "effectiveIsOriginal", effective && effective == originalText },
                { "effectiveIsLocal", effective && effective == local } });
            // Keep the natural pickup from sharing a SkyUI row with the synthetic item.
            if (count > 1) return false;
            if (count == 1) player.RemoveItem(probe.shadowBase, 1, RE::ITEM_REMOVE_REASON::kRemove, extra, nullptr);
            if (player.GetItemCount(probe.shadowBase) != 0) return false;
            if (const auto placed = probe.dropped.get(); placed && !placed->IsDeleted()) {
                placed->Disable();
                placed->SetDelete(true);
            }
            return true;
        }

        bool ProbeNamesShadowFixture(RE::PlayerCharacter& player)
        {
            auto& probe = g_namesProbe;
            const auto shadowOrig = player.PlaceObjectAtMe(probe.shadowBase, true);
            if (!shadowOrig || !SetNamesProbeName(&shadowOrig->extraList, kNamesShadowOriginal)) {
                NamesObserve("N0-4 fixture", { { "createdOriginalName", false } });
                return false;
            }
            probe.shadowOrig = shadowOrig->CreateRefHandle();
            probe.shadowItem = { probe.shadowBase, {}, std::string(kNamesShadowLocal) };
            const bool added = probe.shadowOrig && AddNamesProbeItem(player, probe.shadowItem);
            auto* extra = added ? NamesExtra(player, probe.shadowItem) : nullptr;
            const auto* local = extra ? extra->GetByType<RE::ExtraTextDisplayData>() : nullptr;
            if (!local || extra->HasType(RE::ExtraDataType::kReferenceHandle)) {
                NamesObserve("N0-4 fixture", { { "added", added }, { "local", local != nullptr },
                    { "existingHandle", extra && extra->HasType(RE::ExtraDataType::kReferenceHandle) } });
                return false;
            }
            extra->Add(new RE::ExtraReferenceHandle(probe.shadowOrig));
            auto* handle = extra->GetByType<RE::ExtraReferenceHandle>();
            const auto original = handle ? handle->GetOriginalReference() : nullptr;
            const bool originalAlive = original && !original->IsDeleted();
            const auto* originalText = originalAlive ? original->extraList.GetByType<RE::ExtraTextDisplayData>() : nullptr;
            const bool liveFixture = originalAlive && original.get() == shadowOrig.get() && originalText && originalText != local &&
                std::string_view(originalText->displayName) == kNamesShadowOriginal &&
                std::string_view(local->displayName) == kNamesShadowLocal;
            const bool effectiveIsOriginal = liveFixture && extra->GetExtraTextDisplayData() == originalText;
            const auto effectiveName = liveFixture ? NamesString(extra->GetDisplayName(probe.shadowBase)) : std::string{};
            probe.commonLibShadow = effectiveIsOriginal && effectiveName == kNamesShadowOriginal;
            const auto input = NamesOwnership(*extra, *probe.shadowBase, kNamesShadowLocal);
            auto noShadow = input;
            noShadow.hasShadowingOriginalRefName = false;
            const bool canWrite = Core::CanOverwriteName(input);
            const bool canStrip = Core::CanStripNameForUninstall(input);
            const bool canWriteWithoutShadow = Core::CanOverwriteName(noShadow);
            const bool canStripWithoutShadow = Core::CanStripNameForUninstall(noShadow);
            NamesObserve("N0-4 fixture", { { "uid", probe.shadowItem.key.uniqueId }, { "liveFixture", liveFixture },
                { "referenceHandle", handle != nullptr }, { "original", original ? original->GetFormID() : 0 },
                { "originalAlive", originalAlive }, { "distinctText", originalText && originalText != local },
                { "originalName", originalText ? std::string_view(originalText->displayName) : std::string_view{} },
                { "localName", std::string_view(local->displayName) }, { "effectiveName", effectiveName },
                { "effectiveIsOriginal", effectiveIsOriginal }, { "commonLibShadow", probe.commonLibShadow },
                { "guard", input.hasShadowingOriginalRefName }, { "canWrite", canWrite }, { "canStrip", canStrip },
                { "canWriteWithoutShadow", canWriteWithoutShadow }, { "canStripWithoutShadow", canStripWithoutShadow } });
            return probe.commonLibShadow && input.hasShadowingOriginalRefName && !canWrite && !canStrip &&
                canWriteWithoutShadow && canStripWithoutShadow;
        }

        void CheckNamesProbeShadowUi(RE::PlayerCharacter& player, const Tip::Sample& sample, bool selection)
        {
            auto& probe = g_namesProbe;
            const auto& item = probe.shadowItem;
            auto* extra = NamesExtra(player, item);
            auto* handle = extra ? extra->GetByType<RE::ExtraReferenceHandle>() : nullptr;
            const auto original = handle ? handle->GetOriginalReference() : nullptr;
            const auto expectedOriginal = probe.shadowOrig.get();
            const bool stillLive = original && !original->IsDeleted() && original.get() == expectedOriginal.get() &&
                NamesOwnership(*extra, *item.base, kNamesShadowLocal).hasShadowingOriginalRefName;
            probe.shadowFixtureOk = probe.shadowFixtureOk && stillLive;
            const auto index = NamesProbeRow(sample, item, false);
            const auto rowName = index ? sample.data.at("rows").at(static_cast<std::size_t>(*index)).at("name").get<std::string>() :
                std::string{};
            const auto& selectedText = sample.data.at("selectedEntry").at("text");
            const bool uiShadowed = rowName == kNamesShadowOriginal;
            const bool uiLocal = rowName == kNamesShadowLocal;
            NamesObserve("N0-4 ui", { { "rowName", rowName }, { "selectedText", selectedText }, { "selected", selection },
                { "stillLive", stillLive }, { "uiShadowed", uiShadowed }, { "uiLocal", uiLocal } });
            Check("N0-4", probe.shadowFixtureOk && selection && (uiShadowed || uiLocal) && selectedText == rowName,
                std::format("fixtureOk={}, commonLibShadow={}, uiShadowed={}, uiLocal={}, rowName='{}'",
                    probe.shadowFixtureOk, probe.commonLibShadow, uiShadowed, uiLocal, rowName));
        }

        bool CleanNamesShadowFixture(RE::PlayerCharacter& player)
        {
            const auto& probe = g_namesProbe;
            const auto& item = probe.shadowItem;
            auto* extra = NamesExtra(player, item);
            if (!extra) return false;
            const auto count = player.GetItemCount(item.base);
            player.RemoveItem(item.base, 1, RE::ITEM_REMOVE_REASON::kRemove, extra, nullptr);
            if (player.GetItemCount(item.base) != count - 1 || NamesExtra(player, item)) return false;
            if (const auto original = probe.shadowOrig.get(); original && !original->IsDeleted()) {
                original->Disable();
                original->SetDelete(true);
            }
            return true;
        }

        std::pair<RE::TESObjectREFR*, RE::TESObjectREFR*> NamesPermanentChest(const PermanentChestCandidate& candidate)
        {
            auto* chest = RE::TESForm::LookupByID<RE::TESObjectREFR>(candidate.chestRef);
            auto* marker = RE::TESForm::LookupByID<RE::TESObjectREFR>(candidate.moveToMarker);
            auto* base = chest ? chest->GetBaseObject() : nullptr;
            const auto* cont = base ? base->As<RE::TESObjectCONT>() : nullptr;
            auto* cell = chest ? chest->GetParentCell() : nullptr;
            if (!chest || !chest->IsPersistent() || chest->IsDeleted() || chest->IsDisabled() ||
                !cont || cont->data.flags.any(RE::CONT_DATA::Flag::kRespawn) || !cell || !cell->IsInteriorCell() ||
                !marker || !marker->IsPersistent() || marker->IsDeleted() || marker->IsDisabled() ||
                marker->GetParentCell() != cell) return {};
            return { chest, marker };
        }

        std::pair<RE::TESObjectREFR*, RE::TESObjectREFR*> ExpectedNamesChest(const json& expected)
        {
            const auto chestRef = expected.at("chestRef").get<RE::FormID>();
            const auto markerId = expected.at("chestMarker").get<RE::FormID>();
            const auto candidate = std::ranges::find_if(kNamesProbePermanentChests, [chestRef, markerId](const auto& entry) {
                return entry.chestRef == chestRef && entry.moveToMarker == markerId;
            });
            if (candidate == kNamesProbePermanentChests.end()) return {};
            const auto target = NamesPermanentChest(*candidate);
            return target.first && expected.at("chestCell") == target.first->GetParentCell()->GetFormID() ? target :
                std::pair<RE::TESObjectREFR*, RE::TESObjectREFR*>{};
        }

        bool CheckNamesProbeFloor(const json& entry, bool named)
        {
            auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(entry.at("reference").get<RE::FormID>());
            auto* base = ref ? ref->GetBaseObject() : nullptr;
            if (!ref || ref->IsDeleted() || !base || entry.at("base") != base->GetFormID()) return false;
            const auto display = entry.at("display").get<std::string>();
            if (named) return NamesMatch(&ref->extraList, *base, entry.at("name").get<std::string>(), display);
            return !ref->extraList.HasType(RE::ExtraDataType::kTextDisplayData) &&
                NamesString(ref->extraList.GetDisplayName(base)) == display;
        }

        bool ProbeNamesFloor(RE::PlayerCharacter& player, RE::TESBoundObject* base, std::string_view name, json& entry)
        {
            const auto ref = player.PlaceObjectAtMe(base, true);
            if (!ref || !ref->GetFormID() || !SetNamesProbeName(&ref->extraList, name) ||
                !NamesMatch(&ref->extraList, *base, name, name)) return false;
            ref->AddChange(RE::TESObjectREFR::ChangeFlags::kItemExtraData);
            entry = { { "reference", ref->GetFormID() }, { "base", base->GetFormID() },
                { "name", name }, { "display", name } };
            return CheckNamesProbeFloor(entry, true);
        }

        bool ProbeNamesPermanentChest(RE::PlayerCharacter& player)
        {
            auto& expected = g_namesProbe.expected;
            RE::TESObjectREFR* chest = nullptr;
            RE::TESObjectREFR* marker = nullptr;
            for (const auto& candidate : kNamesProbePermanentChests) {
                const auto [ref, moveTo] = NamesPermanentChest(candidate);
                auto* cell = ref ? ref->GetParentCell() : nullptr;
                const bool otherCell = cell && cell != player.GetParentCell();
                const bool attached = cell && cell->IsAttached();
                NamesObserve("N0-5 write chest candidate", { { "reference", candidate.chestRef }, { "marker", candidate.moveToMarker },
                    { "cell", cell ? cell->GetFormID() : 0 }, { "valid", ref && moveTo }, { "otherCell", otherCell },
                    { "attached", attached }, { "has3D", ref && ref->Get3D() } });
                if (otherCell && !attached) {
                    chest = ref;
                    marker = moveTo;
                    break;
                }
            }
            if (!chest || !marker) return false;
            auto* base = g_namesProbe.daggers[0].base;
            NamesProbeItem control{ base, {}, "N0 영구 상자 대조군" };
            NamesProbeItem strip{ base, {}, "N0 영구 상자 제거군" };
            // Keep both chest and floor strip targets named through Save #1 so ReloadForStrip tests standalone RemoveByType.
            if (!AddNamesProbeItem(*chest, control) || !AddNamesProbeItem(*chest, strip)) return false;
            expected["chestRef"] = chest->GetFormID();
            expected["chestMarker"] = marker->GetFormID();
            expected["chestCell"] = chest->GetParentCell()->GetFormID();
            expected["chestControl"] = NamesProbeExpectedItem(control, control.name);
            expected["chestRemoved"] = NamesProbeExpectedItem(strip, strip.name);
            const bool floorControl = ProbeNamesFloor(player, base, "N0 바닥 대조군", expected["floorControl"]);
            const bool floorRemoved = ProbeNamesFloor(player, base, "N0 바닥 제거군", expected["floorRemoved"]);
            NamesObserve("N0-5 write floor", { { "control", floorControl }, { "removed", floorRemoved } });
            return floorControl && floorRemoved && CheckNamesProbeItem(chest, expected.at("chestControl")) &&
                CheckNamesProbeItem(chest, expected.at("chestRemoved"));
        }

        bool StripSavedNamesPermanentChest(RE::PlayerCharacter& player)
        {
            auto& expected = g_namesProbe.expected;
            const auto [chest, marker] = ExpectedNamesChest(expected);
            auto* cell = chest ? chest->GetParentCell() : nullptr;
            const bool unloaded = chest && marker && cell && cell != player.GetParentCell() && !cell->IsAttached();
            const bool preChestControl = unloaded && CheckNamesProbeItem(chest, expected.at("chestControl"));
            const bool preChestStrip = unloaded && CheckNamesProbeItem(chest, expected.at("chestRemoved"));
            const bool preFloorControl = CheckNamesProbeFloor(expected.at("floorControl"), true);
            const bool preFloorStrip = CheckNamesProbeFloor(expected.at("floorRemoved"), true);

            auto& chestEntry = expected.at("chestRemoved");
            auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(chestEntry.at("base").get<RE::FormID>());
            NamesProbeItem stripItem{ base, NamesExpectedKey(chestEntry), chestEntry.at("name").get<std::string>() };
            auto* chestExtra = unloaded && preChestStrip ? NamesExtra(*chest, stripItem) : nullptr;
            const bool chestStripped = chestExtra && chestExtra->RemoveByType(RE::ExtraDataType::kTextDisplayData) &&
                !chestExtra->HasType(RE::ExtraDataType::kTextDisplayData);

            auto& floorEntry = expected.at("floorRemoved");
            auto* floorRef = RE::TESForm::LookupByID<RE::TESObjectREFR>(floorEntry.at("reference").get<RE::FormID>());
            auto* floorBase = floorRef ? floorRef->GetBaseObject() : nullptr;
            const bool floorStripped = preFloorStrip && floorRef && !floorRef->IsDeleted() && floorBase &&
                floorRef->extraList.RemoveByType(RE::ExtraDataType::kTextDisplayData) &&
                !floorRef->extraList.HasType(RE::ExtraDataType::kTextDisplayData);
            if (floorStripped) {
                floorRef->AddChange(RE::TESObjectREFR::ChangeFlags::kItemExtraData);
            }

            const auto baseDisplay = base ? NamesString(base->GetName()) : std::string{};
            chestEntry["name"] = "";
            chestEntry["customNameLength"] = 0;
            chestEntry["display"] = baseDisplay;
            floorEntry["display"] = floorBase ? NamesString(floorBase->GetName()) : baseDisplay;
            floorEntry.erase("name");

            const bool postChestStrip = chestStripped && CheckNamesProbeItem(chest, chestEntry);
            const bool postFloorStrip = floorStripped && CheckNamesProbeFloor(floorEntry, false);
            NamesObserve("N0-5 reload-strip", { { "unloaded", unloaded }, { "attached", cell && cell->IsAttached() },
                { "has3D", chest && chest->Get3D() }, { "preChestControl", preChestControl },
                { "preChestStrip", preChestStrip }, { "preFloorControl", preFloorControl },
                { "preFloorStrip", preFloorStrip }, { "chestStripped", chestStripped },
                { "floorStripped", floorStripped }, { "postChestStrip", postChestStrip },
                { "postFloorStrip", postFloorStrip } });
            return unloaded && preChestControl && preChestStrip && preFloorControl && preFloorStrip &&
                postChestStrip && postFloorStrip;
        }

        bool ProbeNamesMarkers(RE::PlayerCharacter& player)
        {
            auto& probe = g_namesProbe;
            auto* base = probe.daggers[0].base;
            const auto baseName = NamesString(base->GetName());
            constexpr std::string_view renamed = "N0 마법 이름";
            constexpr std::string_view rerolled = "N0 희귀 이름";
            auto& marked = probe.expected["markers"];
            marked = json::array();
            for (const auto marker : kNamesProbeMarkers) {
                const auto sample = Core::SplitCalamityMarkers(marker);
                NamesProbeItem item{ base, {}, Core::ReattachCalamityMarkers(sample, baseName) };
                if (!AddNamesProbeItem(player, item)) return false;
                auto* extra = NamesExtra(player, item);
                if (!extra || !Core::CanOverwriteName(NamesOwnership(*extra, *base, {})) ||
                    Core::CanStripNameForUninstall(NamesOwnership(*extra, *base, {}))) return false;
                const auto write = [extra, base, &sample](std::string_view name) {
                    const auto decorated = Core::ReattachCalamityMarkers(sample, name);
                    return SetNamesProbeName(extra, decorated) && NamesMatch(extra, *base, decorated, decorated);
                };
                if (!write(renamed) || !Core::CanOverwriteName(NamesOwnership(*extra, *base, renamed)) ||
                    !write(rerolled) || !Core::CanStripNameForUninstall(NamesOwnership(*extra, *base, rerolled)) ||
                    !write(baseName)) return false;
                marked.push_back(NamesProbeExpectedItem(item, item.name));
                NamesObserve("N0-6 Calamity", { { "sample", marker }, { "restored", item.name }, { "uid", item.key.uniqueId } });
            }

            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!handler) return false;
            const auto& weapons = handler->GetFormArray<RE::TESObjectWEAP>();
            const auto enchanted = std::ranges::find_if(weapons, [](const auto* weapon) {
                return weapon && weapon->GetFormID() < 0x01000000 && weapon->formEnchanting;
            });
            NamesProbeItem userNamed{ base, {}, "N0 사용자 마법부여 이름" };
            if (enchanted == weapons.end() || !AddNamesProbeItem(player, userNamed)) return false;
            auto* extra = NamesExtra(player, userNamed);
            if (!extra) return false;
            auto* enchant = (*enchanted)->formEnchanting;
            extra->Add(new RE::ExtraEnchantment(enchant, 100));
            return extra->GetByType<RE::ExtraEnchantment>() && !Core::CanOverwriteName(NamesOwnership(*extra, *base, {})) &&
                !Core::CanStripNameForUninstall(NamesOwnership(*extra, *base, rerolled)) &&
                NamesMatch(extra, *base, userNamed.name, userNamed.name);
        }

        bool ProbeNamesPlainRemoval(RE::PlayerCharacter& player)
        {
            RE::TESBoundObject* base = nullptr;
            for (const auto id : kItemsTempOneHandIds) {
                auto* candidate = RE::TESForm::LookupByID<RE::TESObjectWEAP>(id);
                if (candidate && !player.GetItemCount(candidate) && EquipmentSync::ClassifyGen1Equipment(candidate)) {
                    base = candidate;
                    break;
                }
            }
            if (!base) return false;
            NamesProbeItem item{ base, {}, "N0 보호 목록 대조군" };
            const auto gear = RollNamesProbeGear(base, Core::Gen1Rarity::Magic, 433);
            if (!gear || !AddNamesProbeItem(player, item, &*gear)) return false;
            const auto record = ItemTracker::FindGen1ByKey(item.key, item.base->GetFormID());
            if (!record || player.GetItemCount(item.base) != 1) return false;
            player.AddObjectToContainer(item.base, nullptr, 2, nullptr);
            const auto total = player.GetItemCount(item.base);
            return total == 3 && UniqueIdUtil::RemovePlainItem(&player, item.base, 1) && player.GetItemCount(item.base) == total - 1 &&
                NamesMatch(NamesExtra(player, item), *item.base, item.name, item.name) &&
                ItemTracker::FindGen1ByKey(item.key, item.base->GetFormID()) == record;
        }

        std::optional<bool> PrepareNamesLong(RE::PlayerCharacter& player)
        {
            std::string name = "N";
            while (name.size() <= Core::kMaxGen1NameBytes) name += "검";
            auto& item = g_namesProbe.longName;
            item = { g_namesProbe.daggers[0].base, {}, Core::TruncateUtf8Bytes(name, Core::kMaxGen1NameBytes) };
            if (item.name.size() != Core::kMaxGen1NameBytes) return std::nullopt;
            const bool set = AddNamesProbeItem(player, item);
            auto* extra = NamesExtra(player, item);
            if (!extra) return std::nullopt;
            const auto actual = NamesString(extra->GetDisplayName(item.base));
            NamesObserve("N0-6 engine bytes", { { "intended", item.name.size() }, { "observed", actual.size() },
                { "exact", actual == item.name }, { "set", set } });
            g_namesProbe.expected["longName"] = NamesProbeExpectedItem(item, item.name);
            return set && NamesMatch(extra, *item.base, item.name, item.name);
        }

        std::optional<Core::InventoryItemKey> FindMovedNamesProbeItem(RE::TESObjectREFR& owner)
        {
            const auto& probe = g_namesProbe;
            const auto& item = probe.daggers[0];
            auto* extra = FindNamesExtra(owner, item.base, [&probe, &item, &owner](RE::ExtraDataList& list) {
                const auto key = NamesKey(list);
                return key.IsValid() && key.ownerFormId == owner.GetFormID() && list.GetCount() == 1 &&
                    ItemTracker::FindGen1ByKey(key, item.base->GetFormID()) == probe.movedRecord;
            });
            if (!NamesMatch(extra, *item.base, item.name, item.name)) return std::nullopt;
            return NamesKey(*extra);
        }

        bool CheckNamesProbeChest(RE::TESObjectREFR* chest, bool visited)
        {
            const auto& probe = g_namesProbe;
            auto* cell = chest ? chest->GetParentCell() : nullptr;
            const bool correctCell = cell && probe.expected.at("chestCell") == cell->GetFormID();
            const bool control = correctCell && CheckNamesProbeItem(chest, probe.expected.at("chestControl"));
            const bool removed = correctCell && CheckNamesProbeItem(chest, probe.expected.at("chestRemoved"));
            NamesObserve("N0-5 verify chest", { { "visited", visited }, { "cell", cell ? cell->GetFormID() : 0 },
                { "attached", cell && cell->IsAttached() }, { "has3D", chest && chest->Get3D() },
                { "inventoryChanges", chest && chest->GetInventoryChanges(true) }, { "control", control },
                { "removed", removed }, { "floorControl", probe.floorControl }, { "floorRemoved", probe.floorRemoved } });
            return control && removed;
        }

        void FinishNamesProbeVerify(bool visitedOk)
        {
            auto& probe = g_namesProbe;
            Check("N0-5", visitedOk && probe.floorControl && probe.floorRemoved,
                std::format("chestDirect={}, chestVisited={}, floorControl={}, floorRemoved={}",
                    probe.chestDirectOk, visitedOk, probe.floorControl, probe.floorRemoved));
            probe.verified = true;
            g_session.completedNormally = true;
            FinishAndScheduleQuit("N0 재시작 검증 종료.");
        }

        void VerifyNamesProbe(RE::PlayerCharacter& player)
        {
            auto& probe = g_namesProbe;
            std::ifstream stream(probe.path, std::ios::binary);
            if (!stream) {
                FinishAndScheduleQuit("N0 기대치 파일을 열지 못했습니다.");
                return;
            }
            probe.expected = json::parse(stream);
            stream.close();
            if (!SameSaveStem(probe.expected.at("save").get<std::string>(), g_cfg.baselineSave)) {
                FinishAndScheduleQuit("N0 기대치 파일의 슬롯이 입력 세이브와 다릅니다.");
                return;
            }
            probe.ownsExpectation = true;
            const bool moved = CheckNamesProbeItem(&player, probe.expected.at("moved"), true);
            const bool inPlace = CheckNamesProbeItem(&player, probe.expected.at("inPlace"), true);
            const auto& gems = probe.expected.at("gems");
            bool gemsOk = gems.is_array() && gems.size() == kNamesProbeGemLevels.size();
            if (gemsOk) {
                for (std::size_t i = 0; i < kNamesProbeGemLevels.size(); ++i) {
                    const auto& entry = gems.at(i);
                    const auto key = NamesExpectedKey(entry);
                    const auto gem = GemInventory::PeekTrackedBagGem(key);
                    const bool itemOk = CheckNamesProbeItem(&player, entry);
                    const bool gemOk = gem && gem->gemId == kProbeSpark && gem->level == kNamesProbeGemLevels[i] &&
                        entry.at("gemId") == gem->gemId && entry.at("level") == gem->level;
                    NamesObserve("N0-2 verify gem", { { "uid", key.uniqueId }, { "expectedLevel", kNamesProbeGemLevels[i] },
                        { "level", gem ? gem->level : 0 }, { "item", itemOk }, { "ledger", gemOk } });
                    gemsOk &= itemOk && gemOk;
                }
            }
            Check("N0-2", moved && inPlace && gemsOk,
                std::format("재시작 후 실물 이름·UID·장부: 상자·바닥 이동={}, 제자리 개명={}, Spark 두 레벨={}", moved, inPlace, gemsOk));
            const bool tempered = CheckNamesProbeItem(&player, probe.expected.at("tempered"));
            const bool customSplit = CheckNamesProbeItem(&player, probe.expected.at("customTemperedSplit"));
            Check("N0-3", tempered && customSplit,
                std::format("재시작 후 ExtraHealth·customNameLength·GetDisplayName: 재단련={}, 커스텀 단련 스택 분리={}", tempered, customSplit));
            const auto& longName = probe.expected.at("longName");
            const auto& markers = probe.expected.at("markers");
            const bool longOk = longName.at("customNameLength") == Core::kMaxGen1NameBytes &&
                CheckNamesProbeItem(&player, longName);
            const bool markersOk = markers.is_array() && markers.size() == kNamesProbeMarkers.size() &&
                std::ranges::all_of(markers, [&player](const json& item) { return CheckNamesProbeItem(&player, item); });
            Check("N0-6", longOk && markersOk, std::format("재시작 후 256B 이름={}, Calamity 표지={}", longOk, markersOk));
            probe.floorControl = CheckNamesProbeFloor(probe.expected.at("floorControl"), true);
            probe.floorRemoved = CheckNamesProbeFloor(probe.expected.at("floorRemoved"), false);
            for (const auto& [role, key, ok] : std::array<std::tuple<std::string_view, const char*, bool>, 2>{
                     { { "control", "floorControl", probe.floorControl }, { "removed", "floorRemoved", probe.floorRemoved } } }) {
                const auto& entry = probe.expected.at(key);
                auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(entry.at("reference").get<RE::FormID>());
                auto* base = ref ? ref->GetBaseObject() : nullptr;
                const auto* text = ref ? ref->extraList.GetByType<RE::ExtraTextDisplayData>() : nullptr;
                NamesObserve("N0-5 verify floor", { { "role", role }, { "reference", entry.at("reference") },
                    { "found", ref != nullptr }, { "deleted", ref && ref->IsDeleted() }, { "hasText", text != nullptr },
                    { "isPlayerSet", text && text->IsPlayerSet() },
                    { "display", ref && base ? NamesString(ref->extraList.GetDisplayName(base)) : std::string{} },
                    { "ok", ok } });
            }
            const auto [chest, marker] = ExpectedNamesChest(probe.expected);
            probe.chestDirectOk = CheckNamesProbeChest(chest, false);
            if (!chest || !marker || chest->GetParentCell() == player.GetParentCell()) {
                FinishNamesProbeVerify(false);
                return;
            }
            player.MoveTo(marker);
            NextNamesProbe(NamesProbeStep::VerifyChestCell);
        }

        void FinalizeNamesProbe()
        {
            auto& probe = g_namesProbe;
            std::error_code ec;
            if (g_cfg.namesProbeVerifyOnly) {
                // A failed verify keeps the expectation so it can run again once the cause is fixed.
                if (probe.ownsExpectation && !g_runError && !g_failCount && !g_warnCount) {
                    const bool removed = fs::remove(probe.path, ec);
                    Check("N0-Expectation", removed && !ec, ec ? ec.message() : "기대치 파일 삭제.");
                } else if (probe.ownsExpectation) {
                    WriteLine("INFO", "N0 기대치 파일은 다시 검증할 수 있게 남겨 둠.");
                }
                return;
            }
            if (probe.readyToPublish && !g_runError && !g_failCount && !g_warnCount &&
                g_passCount == kNamesProbeWriteChecks - 1) {
                auto temporary = probe.path;
                temporary += ".write";
                // Publish only after the built-in session guard has rechecked the baseline files.
                bool written = false;
                try {
                    const auto payload = probe.expected.dump(2);
                    std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
                    stream << payload << '\n';
                    stream.close();
                    if (stream) fs::rename(temporary, probe.path, ec);
                    written = stream && !ec;
                } catch (const json::exception& e) {
                    NamesObserve("N0-Save", { { "expectationError", e.what() } });
                }
                if (written) {
                    Check("N0-Save", true, std::format("출력 '{}'과 기대치 파일 검증 완료.", g_cfg.outSave));
                    return;
                }
                std::error_code cleanup;
                fs::remove(temporary, cleanup);
                Check("N0-Save", false, std::format("기대치 파일 기록 실패: {}. 임시 파일 정리: {}.", ec.message(), cleanup.message()));
            }
            const auto& cleanupFiles = probe.createdSaveFiles ? probe.createdSaveFiles : g_session.pendingSaveFiles;
            if (probe.saveRequested && cleanupFiles && !cleanupFiles->essBefore && !cleanupFiles->cosaveBefore) {
                // Both files were absent before our request. The verify session never removes save files.
                const auto& files = *cleanupFiles;
                for (const auto& path : { files.ess, files.cosave }) {
                    fs::remove(path, ec);
                    if (ec) Check("N0-SaveCleanup", false, ec.message());
                }
            }
        }

        void TickNamesProbe(RE::PlayerCharacter* player, RE::UI* ui)
        {
            using Step = NamesProbeStep;
            auto& probe = g_namesProbe;
            const auto age = Clock::now() - probe.since;
            const bool nextFrame = MainUpdateHook::EngineFrameCount() > probe.frame + 1;
            const auto fail = [](std::string_view detail) { FinishAndScheduleQuit(std::string(detail)); };
            const auto timeout = probe.step == Step::ReloadForStrip ? std::chrono::seconds(90) :
                probe.step == Step::WaitSave || probe.step == Step::VerifyChestCell ? std::chrono::seconds(60) :
                std::chrono::seconds(15);
            if (age > timeout) {
                if (probe.step == Step::VerifyChestCell) FinishNamesProbeVerify(false);
                else fail(std::format("N0 단계 {} 응답 시간 초과.", kNamesProbeSteps[static_cast<std::size_t>(probe.step)]));
                return;
            }
            if (!player || !ui || player->IsDead() || !nextFrame) return;
            auto& moved = probe.daggers[0];
            const auto& reopenedItem = probe.reopenedChoice == 0 ? probe.daggers[1] :
                probe.reopenedChoice == 1 ? probe.longName : probe.shadowItem;
            const auto chest = probe.chest.get();
            auto* queue = RE::UIMessageQueue::GetSingleton();
            switch (probe.step) {
            case Step::Prepare: {
                if (!IsPlayerReadyInWorld() || ui->GameIsPaused() || ui->IsModalMenuOpen()) break;
                if (SaveLoad::WorldGemGeneration() != 1 || !ModState::AllowsGameplay()) {
                    fail("N0에는 정상 모드의 세대 1 세이브가 필요합니다.");
                    break;
                }
                if (g_cfg.namesProbeVerifyOnly) { VerifyNamesProbe(*player); break; }
                const auto output = ObserveSaveFiles(fs::path(std::u8string(g_cfg.outSave.begin(), g_cfg.outSave.end())));
                auto temporary = probe.path;
                temporary += ".write";
                if (!output || output->essBefore || output->cosaveBefore || fs::exists(probe.path) || fs::exists(temporary)) {
                    fail("N0 쓰기는 비어 있는 출력 슬롯과 기대치 경로가 필요합니다.");
                    break;
                }
                probe.expected = { { "save", g_cfg.outSave } };
                if (!queue || !PrepareNamesProbe(*player)) { fail("N0-1 단검·젬·시험 상자 준비 실패."); break; }
                queue->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                probe.inventoryOpened = true;
                NextNamesProbe(Step::InventoryRows);
                break;
            }
            case Step::InventoryRows: {
                const auto sample = Tip::Capture(Tip::Menu::Inventory, true);
                if (!sample.ready) break;
                const auto now = Clock::now();
                if (probe.readySince == Clock::time_point{}) probe.readySince = now;
                if (!NamesProbeInventoryRows(sample)) {
                    if (now - probe.readySince < std::chrono::seconds(3)) break;
                    NamesObserve("N0-1 inventory", sample.data.at("rows"));
                    fail("N0-1 단검 세 줄 또는 Spark 젬 두 줄을 확인하지 못했습니다.");
                    break;
                }
                NamesObserve("N0-1 inventory", { { "daggers", 3 }, { "gems", 2 } });
                CloseTooltipMenus();
                NextNamesProbe(Step::ContainerRows);
                break;
            }
            case Step::ContainerRows: {
                if (!chest) { fail("N0-1 시험 상자 참조 누락."); break; }
                if (ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME)) break;
                if (!probe.containerOpened) {
                    RE::ContainerMenu::OpenMenu(chest.get(), RE::ContainerMenu::ContainerMode::kLoot);
                    probe.containerOpened = true;
                    break;
                }
                const auto sample = Tip::Capture(Tip::Menu::Container, true);
                if (!sample.ready) break;
                const auto& segment = sample.data.at("category").at("activeSegment");
                if (!segment.is_number()) break;
                const auto side = segment.get<int>();
                if (side == 0) {
                    const auto now = Clock::now();
                    if (probe.switchSideAt == Clock::time_point{} || now - probe.switchSideAt >= std::chrono::milliseconds(500)) {
                        probe.switchSideAt = now;
                        (void)Tip::ChangeList(Tip::Menu::Container, Tip::ListAction::SwitchSide);
                    }
                    break;
                }
                if (side != 1) break;
                const auto now = Clock::now();
                if (probe.readySince == Clock::time_point{}) probe.readySince = now;
                const auto row = NamesProbeRow(sample, moved);
                if (!row || !Tip::Select(Tip::Menu::Container, *row)) {
                    if (now - probe.readySince < std::chrono::seconds(3)) break;
                    fail("N0-1 상자 메뉴에서 매직 단검 줄 선택 실패.");
                    break;
                }
                probe.selectedIndex = *row;
                NextNamesProbe(Step::ContainerSelected);
                break;
            }
            case Step::ContainerSelected: {
                if (age < std::chrono::milliseconds(150)) break;
                const auto sample = Tip::Capture(Tip::Menu::Container, true);
                if (!sample.ready) break;
                const auto menu = ui->GetMenu<RE::ContainerMenu>();
                const auto& entry = sample.data.at("selectedEntry");
                if (!chest || !menu || sample.data.at("partner").at("target").at("form") != chest->GetFormID() ||
                    sample.data.at("category").at("activeSegment") != 1 || !NamesProbeSelection(sample, moved) ||
                    entry.at("text") != moved.name || entry.at("enabled") != true) {
                    if (age < std::chrono::seconds(3)) break;
                    fail("N0-1 선택 줄과 실제 SkyUI 보관 동작을 연결하지 못했습니다.");
                    break;
                }
                auto& menuRoot = menu->GetRuntimeData().root;
                if (!menuRoot.IsObject() && !menuRoot.IsDisplayObject()) {
                    if (age < std::chrono::seconds(3)) break;
                    fail("N0-1 상자 메뉴의 SkyUI 루트가 준비되지 않았습니다.");
                    break;
                }
                probe.beforeStore = player->GetItemCount(moved.base);
                // Invoke the same SkyUI startItemTransfer path as selecting Store on this row.
                if (!menuRoot.Invoke("startItemTransfer")) {
                    fail("N0-1 SkyUI 보관 콜백 호출 실패.");
                    break;
                }
                NextNamesProbe(Step::StoreResult);
                break;
            }
            case Step::StoreResult: {
                if (!chest || NamesItemCount(*chest, moved.base) == 0) break;
                const auto key = FindMovedNamesProbeItem(*chest);
                const auto& other = probe.daggers[1];
                if (!key || NamesItemCount(*chest, moved.base) != 1 || player->GetItemCount(moved.base) != probe.beforeStore - 1 ||
                    NamesExtra(*player, moved) || !NamesMatch(NamesExtra(*player, other), *other.base, other.name, other.name)) {
                    fail("N0-1 상자로 옮겨진 개체가 선택한 매직 단검과 다릅니다.");
                    break;
                }
                NamesObserve("N0-1 transfer", { { "selected", moved.key.uniqueId }, { "stored", key->uniqueId },
                    { "container", key->ownerFormId }, { "unselected", other.key.uniqueId } });
                moved.key = *key;
                CloseTooltipMenus();
                NextNamesProbe(Step::Drop);
                break;
            }
            case Step::Drop: {
                if (!NamesProbeMenusClosed() || !chest) break;
                auto* extra = NamesExtra(*chest, moved);
                if (!extra) { fail("N0-2 상자 안 매직 단검 누락."); break; }
                chest->RemoveItem(moved.base, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, extra, player);
                const auto key = FindMovedNamesProbeItem(*player);
                if (!key || NamesItemCount(*chest, moved.base) != 0) { fail("N0-2 상자 왕복 실물·장부 불일치."); break; }
                NamesObserve("N0-2 chest return", { { "stored", moved.key.uniqueId }, { "returned", key->uniqueId } });
                moved.key = *key;
                probe.dropped = player->DropObject(moved.base, NamesExtra(*player, moved), 1);
                if (!probe.dropped) { fail("N0-2 매직 단검 버리기 실패."); break; }
                NextNamesProbe(Step::PickUp);
                break;
            }
            case Step::PickUp: {
                const auto dropped = probe.dropped.get();
                if (!dropped || dropped->GetBaseObject() != moved.base) { fail("N0-2 바닥 단검 참조 누락."); break; }
                const auto stamp = NamesKey(dropped->extraList);
                const auto entries = ItemTracker::TakeSnapshotForSave();
                const bool tracked = std::ranges::any_of(entries, [&stamp, &probe, &moved](const TrackedItemEntry& entry) {
                    return entry.isWorld && entry.key == stamp && entry.record.baseFormId == moved.base->GetFormID() &&
                        entry.gen1Record == probe.movedRecord;
                });
                if (!stamp.IsValid() || stamp.ownerFormId != dropped->GetFormID() || !tracked ||
                    !NamesMatch(&dropped->extraList, *moved.base, moved.name, moved.name)) {
                    fail("N0-2 바닥 스탬프·장부·이름 불일치.");
                    break;
                }
                NamesObserve("N0-2 drop", { { "inventoryUid", moved.key.uniqueId }, { "worldUid", stamp.uniqueId },
                    { "reference", stamp.ownerFormId } });
                player->PickUpObject(dropped.get(), 1, false, false);
                NextNamesProbe(Step::PickedUp);
                break;
            }
            case Step::PickedUp: {
                const auto key = FindMovedNamesProbeItem(*player);
                if (!key) break;
                moved.key = *key;
                probe.expected["moved"] = NamesProbeExpectedItem(moved, moved.name);
                Check("N0-2", true, std::format("상자·바닥 왕복 뒤 실물 이름과 장부 일치. 저장 전 UID {:04X}.", key->uniqueId));
                if (!PrepareNamesShadow(*player)) { fail("N0-4 원본 참조 픽스처 생성 실패."); break; }
                NextNamesProbe(Step::ShadowPickUp);
                break;
            }
            case Step::ShadowPickUp: {
                const auto original = probe.dropped.get();
                if (!original) { fail("N0-4 원본 참조 누락."); break; }
                player->PickUpObject(original.get(), 1, false, false);
                NextNamesProbe(Step::ShadowPickedUp);
                break;
            }
            case Step::ShadowPickedUp:
                probe.shadowFixtureOk = ObserveAndClearNamesNaturalShadow(*player) && ProbeNamesShadowFixture(*player);
                NextNamesProbe(Step::PrepareRemaining);
                break;
            case Step::PrepareRemaining: {
                if (!NamesProbeMenusClosed() || !IsPlayerReadyInWorld() || ui->GameIsPaused()) break;
                const auto& other = probe.daggers[1];
                probe.daggers[1].name = "N0 제자리 개명 단검";
                if (!SetNamesProbeName(NamesExtra(*player, other), other.name)) { fail("N0-1 메뉴 밖 단검 개명 실패."); break; }
                probe.expected["inPlace"] = NamesProbeExpectedItem(other, other.name);
                auto& gems = probe.expected["gems"];
                gems = json::array();
                for (std::size_t i = 0; i < probe.gems.size(); ++i) {
                    const auto& item = probe.gems[i];
                    auto entry = NamesProbeExpectedItem(item, item.name);
                    entry["gemId"] = kProbeSpark;
                    entry["level"] = kNamesProbeGemLevels[i];
                    gems.push_back(std::move(entry));
                }
                Check("N0-3", ProbeNamesTemper(*player), "비커스텀·커스텀 단련 스택 분리, 재단련 접미 갱신, 이름 제거 뒤 단련 복원.");
                probe.chestPrepared = ProbeNamesPermanentChest(*player);
                if (!probe.chestPrepared) {
                    Check("N0-5", false, "언로드 실내 영구 상자·바닥 대조군/제거군 준비 실패.");
                }
                const bool plain = ProbeNamesPlainRemoval(*player);
                const bool markers = ProbeNamesMarkers(*player);
                const auto longName = PrepareNamesLong(*player);
                probe.namesCasesOk = plain && markers && longName.value_or(false);
                NamesObserve("N0-6 write", { { "plainRemoval", plain }, { "markersAndUserEnchantment", markers },
                    { "longNameEngine", longName.value_or(false) } });
                if (!queue || !longName) { fail("N0-6 긴 이름 UI 시험 준비 실패."); break; }
                queue->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                NextNamesProbe(Step::Reopened);
                break;
            }
            case Step::Reopened: {
                const auto sample = Tip::Capture(Tip::Menu::Inventory, true);
                if (!sample.ready) break;
                const auto now = Clock::now();
                if (probe.readySince == Clock::time_point{}) probe.readySince = now;
                const auto index = NamesProbeRow(sample, reopenedItem, false);
                if (!index || !Tip::Select(Tip::Menu::Inventory, *index)) {
                    if (now - probe.readySince < std::chrono::seconds(3)) break;
                    if (probe.reopenedChoice == 2) CheckNamesProbeShadowUi(*player, sample, false);
                    fail("N0-1/6/4 다시 열린 메뉴에서 줄 선택 실패.");
                    break;
                }
                probe.selectedIndex = *index;
                NextNamesProbe(Step::ReopenedSelected);
                break;
            }
            case Step::ReopenedSelected: {
                if (age < std::chrono::milliseconds(150)) break;
                const auto sample = Tip::Capture(Tip::Menu::Inventory, true);
                if (!sample.ready) break;
                const bool selection = NamesProbeSelection(sample, reopenedItem);
                if (!selection && age < std::chrono::seconds(3)) break;
                if (probe.reopenedChoice == 2) {
                    CheckNamesProbeShadowUi(*player, sample, selection);
                    CloseTooltipMenus();
                    NextNamesProbe(Step::Save);
                    break;
                }
                const auto& visible = sample.data.at("selectedEntry").at("text");
                const bool exact = selection && visible == reopenedItem.name &&
                    NamesProbeRow(sample, reopenedItem) == probe.selectedIndex;
                if (probe.reopenedChoice == 0) {
                    Check("N0-1", exact, "별도 줄과 실제 상자 보관 UID, 메뉴 재오픈 뒤 제자리 개명이 모두 일치.");
                } else {
                    NamesObserve("N0-6 selectedEntry.text", { { "expectedBytes", reopenedItem.name.size() },
                        { "bytes", visible.is_string() ? visible.get_ref<const std::string&>().size() : 0 },
                        { "exact", exact } });
                    Check("N0-6", exact && probe.namesCasesOk, "Calamity 표지, 사용자 이름, 일반 수량 차감과 256바이트 이름 실측.");
                }
                ++probe.reopenedChoice;
                NextNamesProbe(Step::Reopened);
                break;
            }
            case Step::Save: {
                if (!NamesProbeMenusClosed() || !IsPlayerReadyInWorld() || ui->GameIsPaused()) break;
                if (g_failCount) { fail("N0 쓰기 중 실패한 판정이 있어 저장을 생략합니다."); break; }
                const auto output = ObserveSaveFiles(fs::path(std::u8string(g_cfg.outSave.begin(), g_cfg.outSave.end())));
                if (!output || output->essBefore || output->cosaveBefore) { fail("N0 출력 슬롯이 쓰기 전에 변경됐습니다."); break; }
                if (!CleanNamesShadowFixture(*player)) { fail("N0-4 가림 시험물 제거 실패."); break; }
                probe.savePass = 0;
                probe.saveSequence = SaveLoad::GetLastSaveDiagnostics().sequence;
                if (!RequestSessionSave(g_cfg.outSave)) { fail("N0 출력 슬롯 저장 요청 실패."); break; }
                probe.createdSaveFiles = g_session.pendingSaveFiles;
                probe.saveRequested = true;
                NextNamesProbe(Step::WaitSave);
                break;
            }
            case Step::WaitSave: {
                const auto write = SaveLoad::GetLastSaveDiagnostics();
                bool matched = false;
                {
                    std::scoped_lock lock(g_msgMutex);
                    matched = g_saveMatched;
                }
                if (!matched || write.sequence == probe.saveSequence) break;
                if (write.sequence != probe.saveSequence + 1 || !write.complete || write.failedRecords || write.replayed ||
                    !write.generation || write.generation->contentGeneration != 1 ||
                    !std::ranges::contains(write.recordTypes, Core::SaveRecord::kRecordItems) ||
                    !std::ranges::contains(write.recordTypes, Core::SaveRecord::kRecordGemKeys)) {
                    fail("N0 출력 슬롯의 ITEM·GKEY 코세이브 쓰기 확인 실패.");
                    break;
                }
                const auto& files = g_session.pendingSaveFiles;
                if (!files || !SaveFileUpdated(files->ess, files->essBefore, g_session.pendingSaveRequestedAt) ||
                    !SaveFileUpdated(files->cosave, files->cosaveBefore, g_session.pendingSaveRequestedAt)) break;
                if (probe.savePass == 0) {
                    std::string loadReason;
                    if (!RequestLoadSave(g_cfg.outSave, &loadReason)) {
                        fail(std::format("N0-5 중간 재로드 요청 실패: {}", loadReason));
                        break;
                    }
                    probe.reloadReadyAt = {};
                    NextNamesProbe(Step::ReloadForStrip);
                    break;
                }
                probe.readyToPublish = true;
                g_session.completedNormally = true;
                FinishAndScheduleQuit("N0 쓰기 종료. 원본 세이브 지문을 확인합니다.");
                break;
            }
            case Step::ReloadForStrip: {
                bool signaled = false;
                bool succeeded = false;
                {
                    std::scoped_lock lock(g_msgMutex);
                    signaled = g_postLoadSignaled;
                    succeeded = g_postLoadSucceeded;
                }
                if (!signaled) break;
                if (!succeeded) { fail("N0-5 중간 재로드 실패."); break; }
                if (!IsPlayerReadyInWorld() || ui->GameIsPaused() || ui->IsModalMenuOpen()) break;
                const auto now = Clock::now();
                if (probe.reloadReadyAt == Clock::time_point{}) {
                    BlockSessionManualSaves(*player);
                    probe.reloadReadyAt = now;
                    break;
                }
                if (now - probe.reloadReadyAt < std::chrono::milliseconds(1500)) break;
                const bool stripped = StripSavedNamesPermanentChest(*player);
                Check("N0-5", probe.chestPrepared && stripped,
                    "중간 재로드 뒤 언로드 영구 상자·바닥 참조의 단독 RemoveByType 이름 제거 확인.");
                if (g_failCount) { fail("N0-5 중간 재로드 이름 제거 실패."); break; }
                probe.savePass = 1;
                probe.saveSequence = SaveLoad::GetLastSaveDiagnostics().sequence;
                if (!RequestSessionSave(g_cfg.outSave)) { fail("N0-5 제거 뒤 2차 저장 요청 실패."); break; }
                NextNamesProbe(Step::WaitSave);
                break;
            }
            case Step::VerifyChestCell: {
                auto* permanent = ExpectedNamesChest(probe.expected).first;
                auto* cell = permanent ? permanent->GetParentCell() : nullptr;
                if (!cell || player->GetParentCell() != cell || !cell->IsAttached() || !IsPlayerReadyInWorld()) {
                    probe.chestCellAttachedAt = {};
                    break;
                }
                const auto now = Clock::now();
                if (probe.chestCellAttachedAt == Clock::time_point{}) probe.chestCellAttachedAt = now;
                if (now - probe.chestCellAttachedAt >= std::chrono::milliseconds(500)) {
                    FinishNamesProbeVerify(CheckNamesProbeChest(permanent, true));
                }
                break;
            }
            }
        }
