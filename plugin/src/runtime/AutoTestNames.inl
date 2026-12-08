        struct NamesScene
        {
            CraftActionResult playerGear;
            CraftActionResult chestGear;
            CraftActionResult externalGear;
            CraftActionResult floorGear;
            Core::InventoryItemKey bagGem;
            RE::FormID bagGemForm = 0;
            std::uint64_t slottedGem = 0;
            std::optional<Core::Gen1ItemRecord> socketedJewel;
            RE::TESObjectREFR* chest = nullptr;
            RE::ObjectRefHandle floor;
            std::uint64_t movedFrame = 0;
        } g_namesScene;

        bool NamesCheck(bool passed, std::string detail)
        {
            Check(kNamesChecks.at(g_namesChecked++), passed, detail);
            if (!passed) FinishAndScheduleQuit(detail);
            return passed;
        }

        RE::TESObjectMISC* NamesCurrencyForm(std::string_view id)
        {
            const auto local = Core::Gen1CurrencyLocalFormId(id);
            return local ? FormIds::Lookup<RE::TESObjectMISC>(*local) : nullptr;
        }

        CraftActionResult NamesIdentify(RE::PlayerCharacter& player, Core::ItemRarity rarity)
        {
            constexpr auto group = Core::TokenSlotGroup::OneHandWeapon;
            auto* wisdom = NamesCurrencyForm("currency.Wisdom");
            if (!wisdom || !CraftingRuntime::GrantToken(&player, Core::kItemTierCount, rarity, group, 1)) return {};
            player.AddObjectToContainer(wisdom, nullptr, 1, nullptr);
            return CraftingRuntime::IdentifyToken(Core::kItemTierCount, rarity, group);
        }

        std::string NamesCustomText(const RE::ExtraDataList* extra)
        {
            const auto* text = extra ? extra->GetByType<RE::ExtraTextDisplayData>() : nullptr;
            return text ? Core::ExtractCustomBaseName(text->displayName, text->IsPlayerSet(), text->customNameLength) :
                std::string{};
        }

        RE::ExtraDataList* NamesSceneExtra(RE::TESObjectREFR& owner, const CraftActionResult& item)
        {
            auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(item.resultBaseFormId);
            return base ? ItemTracker::FindExtraListByKey(&owner, base, item.resultKey) : nullptr;
        }

        std::optional<TrackedItemEntry> CheckNamedGear(RE::PlayerCharacter& player, const CraftActionResult& item,
            Core::Gen1Rarity rarity)
        {
            const auto* pack = EquipmentSync::Gen1Items();
            auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(item.resultBaseFormId);
            const auto entry = ItemTracker::FindGen1NameEntry(item.resultKey);
            if (!item.ok || !pack || !base || !entry || entry->record.baseFormId != item.resultBaseFormId ||
                entry->gen1Record->rarity != rarity) return std::nullopt;
            const auto target = Core::Gen1EquipmentDisplayName(*pack, *entry->gen1Record, NamesString(base->GetName()));
            const auto* extra = NamesSceneExtra(player, item);
            if (!extra || target.empty() || entry->appliedName != target || NamesCustomText(extra) != target ||
                (rarity == Core::Gen1Rarity::Rare) != !entry->gen1Record->rareName.empty()) return std::nullopt;
            return entry;
        }

        bool CheckNamesRefund(RE::PlayerCharacter& player, RE::TESBoundObject* base)
        {
            auto* transmute = NamesCurrencyForm("currency.Transmutation");
            if (!base || !transmute) return false;
            RE::ExtraDataList* extra = nullptr;
            const auto key = ItemTracker::AddObjectWithTrackedUniqueId(&player, base, UniqueIdUtil::CreateGameExtraDataList(),
                &extra, ItemTracker::UntrackedAddPolicy::RemoveAgain, nullptr, true);
            if (!key.IsValid() || !extra || !NamesCustomText(extra).empty()) return false;

            // A legacy record occupies this live UID. Gen1 can roll it as a normal item,
            // but the ledger refuses to replace the existing record after currency debit.
            Core::PoEItemRecord legacy;
            legacy.baseFormId = base->GetFormID();
            ItemTracker::Upsert(key, legacy);
            player.AddObjectToContainer(transmute, nullptr, 1, nullptr);
            const auto count = player.GetItemCount(transmute);
            const auto refund = CraftingRuntime::ApplyGen1CurrencyToItem("currency.Transmutation", base->GetFormID(), key.uniqueId);
            auto* live = ItemTracker::FindExtraListByKey(&player, base, key);
            const bool passed = !refund.ok && refund.message.find("화폐를 되돌렸습니다") != std::string::npos &&
                player.GetItemCount(transmute) == count && live && NamesCustomText(live).empty() &&
                !ItemTracker::FindGen1NameEntry(key);
            ItemTracker::RemoveByKey(key);
            if (live) player.RemoveItem(base, 1, RE::ITEM_REMOVE_REASON::kRemove, live, nullptr);
            return passed;
        }

        bool CheckNamesCurrencies(RE::PlayerCharacter& player, CraftActionResult& magic)
        {
            using enum Core::Gen1Rarity;
            const auto apply = [&](std::string_view id, const CraftActionResult& target) {
                auto* currency = NamesCurrencyForm(id);
                if (!currency) return CraftActionResult{};
                const auto count = player.GetItemCount(currency);
                player.AddObjectToContainer(currency, nullptr, 1, nullptr);
                if (player.GetItemCount(currency) != count + 1) return CraftActionResult{};
                auto result = CraftingRuntime::ApplyGen1CurrencyToItem(id, target.resultBaseFormId, target.resultKey.uniqueId);
                if (player.GetItemCount(currency) != count) result.ok = false;
                return result;
            };
            const auto regal = apply("currency.Regal", magic);
            const auto upgraded = CheckNamedGear(player, regal, Rare);
            if (!upgraded || regal.resultKey != magic.resultKey) return false;
            const auto rolledName = upgraded->gen1Record->rareName;
            std::optional<TrackedItemEntry> chaos;
            // Independent rolls can draw the same words again. Stop once a new name is observed.
            constexpr unsigned maxChaosRolls = 8;
            for (unsigned roll = 0; roll < maxChaosRolls; ++roll) {
                chaos = CheckNamedGear(player, apply("currency.Chaos", regal), Rare);
                if (!chaos) return false;
                if (chaos->gen1Record->rareName != rolledName) break;
            }
            const auto chaosName = chaos->gen1Record->rareName;
            if (chaosName == rolledName) return false;
            for (const auto id : { "currency.Exalted", "currency.Divine" }) {
                const auto kept = CheckNamedGear(player, apply(id, regal), Rare);
                if (!kept || kept->gen1Record->rareName != chaosName) return false;
            }

            const auto annulled = NamesIdentify(player, Core::ItemRarity::Magic);
            const auto before = CheckNamedGear(player, annulled, Magic);
            if (!before) return false;
            for (std::size_t left = before->gen1Record->affixes.size(); left > 0; --left) {
                if (!apply("currency.Annulment", annulled).ok) return false;
            }
            const auto blank = ItemTracker::FindGen1NameEntry(annulled.resultKey);
            auto* extra = NamesSceneExtra(player, annulled);
            auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(annulled.resultBaseFormId);
            if (!blank || blank->gen1Record->rarity != Magic || !blank->gen1Record->affixes.empty() ||
                !blank->appliedName.empty() || !base || !extra || extra->HasType<RE::ExtraTextDisplayData>() ||
                NamesString(extra->GetDisplayName(base)) != NamesString(base->GetName())) return false;

            const auto beforeFailure = ItemTracker::FindGen1NameEntry(regal.resultKey);
            auto* regalForm = NamesCurrencyForm("currency.Regal");
            if (!beforeFailure || !regalForm) return false;
            player.AddObjectToContainer(regalForm, nullptr, 1, nullptr);
            const auto count = player.GetItemCount(regalForm);
            const auto wrongRarity = CraftingRuntime::ApplyGen1CurrencyToItem("currency.Regal",
                regal.resultBaseFormId, regal.resultKey.uniqueId);
            const auto afterFailure = CheckNamedGear(player, regal, Rare);
            auto* refundBase = RE::TESForm::LookupByID<RE::TESBoundObject>(regal.resultBaseFormId);
            if (wrongRarity.ok || player.GetItemCount(regalForm) != count || !afterFailure ||
                afterFailure->gen1Record != beforeFailure->gen1Record || afterFailure->appliedName != beforeFailure->appliedName ||
                !CheckNamesRefund(player, refundBase)) return false;
            magic = regal;
            return true;
        }

        std::optional<std::uint32_t> AllocateNamesJewelSocket()
        {
            if (!g_treeData || !g_config) return std::nullopt;
            const auto original = SaveLoad::GetStateCopy();
            auto tree = original.tree;
            if (!tree.classSelected && (g_treeData->Classes().empty() ||
                !Core::PassiveTree::SelectClass(*g_treeData, tree, g_treeData->Classes().front().contentId).ok)) return std::nullopt;
            for (const auto& [node, def] : g_treeData->AllNodes()) {
                if (def.kind != Core::PassiveNodeKind::Socket || !def.alias.empty() || original.socketedJewels.contains(node) ||
                    std::ranges::find(original.gen1SocketedJewels, node, &Core::Gen1GearRecord::SocketedJewel::nodeId) !=
                        original.gen1SocketedJewels.end()) continue;
                auto candidate = tree;
                if (!candidate.IsAllocated(node)) {
                    const auto path = Core::PassiveTree::ComputeShortestPath(*g_treeData, candidate, node);
                    std::unordered_map<std::uint32_t, std::uint32_t> choices;
                    for (const auto id : path) {
                        const auto* step = g_treeData->FindNode(id);
                        if (step && !step->attrOptions.empty()) choices[id] = step->attrOptions.front().id;
                    }
                    if (!Core::PassiveTree::AllocatePath(*g_treeData, candidate, path, Core::kMaxExileLevel, *g_config,
                        original.atlas.completedTierMask, choices).ok) continue;
                }
                SaveLoad::UpdateState([&](PersistentState& state) { state.tree = std::move(candidate); });
                return node;
            }
            return std::nullopt;
        }

        bool CheckNamesJewel(RE::PlayerCharacter& player)
        {
            const auto* pack = EquipmentSync::Gen1Items();
            const auto socket = AllocateNamesJewelSocket();
            if (!pack || !socket) return false;
            std::mt19937_64 rng(433);
            const auto rolled = Core::IdentifyGen1Jewel(*pack, "base.Ruby", Core::kMaxExileLevel, 1.0, rng);
            if (!rolled) return false;
            CraftActionResult granted;
            SaveLoad::RunSerializedTransaction([&] { granted = CraftingRuntime::GiveGen1Jewel(&player, *rolled).action; }, true);
            const auto named = CheckNamedGear(player, granted, Core::Gen1Rarity::Rare);
            if (!named || !CraftingRuntime::SocketPassiveJewel(*socket, granted.resultBaseFormId, granted.resultKey.uniqueId).ok) return false;
            const auto returned = CraftingRuntime::UnsocketPassiveJewel(*socket);
            const auto renamed = CheckNamedGear(player, returned, Core::Gen1Rarity::Rare);
            if (!renamed || renamed->gen1Record != rolled ||
                !CraftingRuntime::SocketPassiveJewel(*socket, returned.resultBaseFormId, returned.resultKey.uniqueId).ok) return false;
            g_namesScene.socketedJewel = rolled;
            return true;
        }

        bool CheckNamesGems(RE::PlayerCharacter& player)
        {
            auto& scene = g_namesScene;
            auto state = SaveLoad::GetStateCopy();
            const auto slot = std::ranges::find(state.slots, false, &Core::SkillSlot::occupied);
            const auto first = state.nextGemInstanceId;
            constexpr unsigned gemCount = 3;
            if (slot == state.slots.end() || first == 0 || first > std::numeric_limits<std::uint64_t>::max() - gemCount)
                return false;
            const auto slotIndex = slot->slotIndex;
            Core::GemInstance skill{ .instanceId = first, .gemId = std::string(kProbeSpark), .level = 2, .socketCount = 2 };
            Core::GemInstance support{ .instanceId = first + 1, .gemId = std::string(kProbeSupport), .socketCount = 0 };
            auto slotted = skill;
            slotted.instanceId = first + 2;
            scene.slottedGem = slotted.instanceId;
            std::optional<Core::InventoryItemKey> skillKey;
            std::optional<Core::InventoryItemKey> supportKey;
            SaveLoad::RunSerializedTransaction([&] {
                SaveLoad::UpdateState([&](PersistentState& current) {
                    current.nextGemInstanceId += gemCount;
                    current.slots[slotIndex].occupied = true;
                    current.slots[slotIndex].gem = std::move(slotted);
                });
                skillKey = GemInventory::ReturnGemToPlayerInventory(&player, skill);
                supportKey = GemInventory::ReturnGemToPlayerInventory(&player, support);
            });
            if (!skillKey || !supportKey) return false;
            const auto checkSkill = [&](std::string_view suffix) {
                const auto entry = GemInventory::FindTrackedGemNameEntry(*skillKey);
                auto* base = entry ? RE::TESForm::LookupByID<RE::TESBoundObject>(entry->baseFormId) : nullptr;
                const auto* extra = base ? ItemTracker::FindExtraListByKey(&player, base, *skillKey) : nullptr;
                if (!extra) return false;
                scene.bagGem = *skillKey;
                scene.bagGemForm = base->GetFormID();
                const auto target = NamesString(base->GetName()) + std::string(suffix);
                return target.starts_with("스킬 젬:") && entry->appliedName == target && NamesCustomText(extra) == target;
            };
            const auto supportEntry = GemInventory::FindTrackedGemNameEntry(*supportKey);
            auto* supportBase = supportEntry ? RE::TESForm::LookupByID<RE::TESBoundObject>(supportEntry->baseFormId) : nullptr;
            const auto* supportExtra = supportBase ? ItemTracker::FindExtraListByKey(&player, supportBase, *supportKey) : nullptr;
            if (!checkSkill(" Lv.2") || !supportExtra || !supportEntry->appliedName.empty() ||
                !NamesCustomText(supportExtra).empty()) return false;
            bool levelChanged = false;
            SaveLoad::RunSerializedTransaction([&] { levelChanged = GemInventory::SetPlayerTrackedGemLevel(&player, *skillKey, 3); });
            return levelChanged && checkSkill(" Lv.3");
        }

        bool CheckNamesMixedStack(RE::PlayerCharacter& player)
        {
            const auto& item = g_namesScene.playerGear;
            auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(item.resultBaseFormId);
            const auto before = CheckNamedGear(player, item, Core::Gen1Rarity::Rare);
            if (!base || !before) return false;
            const auto count = player.GetItemCount(base);
            player.AddObjectToContainer(base, nullptr, 1, nullptr);
            if (player.GetItemCount(base) != count + 1 || !UniqueIdUtil::RemovePlainItem(&player, base)) return false;
            const auto after = CheckNamedGear(player, item, Core::Gen1Rarity::Rare);
            return player.GetItemCount(base) == count && after && after->key == before->key &&
                after->gen1Record == before->gen1Record && after->appliedName == before->appliedName;
        }

        constexpr std::string_view kNamesForeignEnchantment = "안전 제거 시험용 마법 부여 이름";

        bool PrepareNamesCleanup(RE::PlayerCharacter& player)
        {
            using Core::Gen1Rarity;
            using Core::ItemRarity;
            auto& scene = g_namesScene;
            scene.externalGear = NamesIdentify(player, ItemRarity::Rare);
            scene.floorGear = NamesIdentify(player, ItemRarity::Rare);
            if (!CheckNamedGear(player, scene.externalGear, Gen1Rarity::Rare) ||
                !CheckNamedGear(player, scene.floorGear, Gen1Rarity::Rare)) return false;
            auto* external = NamesSceneExtra(player, scene.externalGear);
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!external || !handler || !SetNamesProbeName(external, kNamesForeignEnchantment)) return false;
            const auto& weapons = handler->GetFormArray<RE::TESObjectWEAP>();
            const auto enchanted = std::ranges::find_if(weapons, [](const auto* weapon) {
                return weapon && weapon->GetFormID() < 0x01000000 && weapon->formEnchanting;
            });
            if (enchanted == weapons.end()) return false;
            external->Add(new RE::ExtraEnchantment((*enchanted)->formEnchanting, 100));

            for (const auto& candidate : kNamesProbePermanentChests) {
                auto* chest = NamesPermanentChest(candidate).first;
                const auto* cell = chest ? chest->GetParentCell() : nullptr;
                if (cell && cell != player.GetParentCell() && !cell->IsAttached()) {
                    scene.chest = chest;
                    break;
                }
            }
            if (!scene.chest) return false;
            const auto chestEntry = ItemTracker::FindGen1NameEntry(scene.chestGear.resultKey);
            auto* chestBase = RE::TESForm::LookupByID<RE::TESBoundObject>(scene.chestGear.resultBaseFormId);
            auto* chestExtra = NamesSceneExtra(player, scene.chestGear);
            if (!chestEntry || !chestBase || !chestExtra) return false;
            scene.chestGear.resultGen1Record = chestEntry->gen1Record;
            player.RemoveItem(chestBase, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, chestExtra, scene.chest);

            auto* floorExtra = NamesSceneExtra(player, scene.floorGear);
            auto* floorBase = RE::TESForm::LookupByID<RE::TESBoundObject>(scene.floorGear.resultBaseFormId);
            const auto floorEntry = ItemTracker::FindGen1NameEntry(scene.floorGear.resultKey);
            if (!floorBase || !floorExtra || !floorEntry ||
                !SetNamesProbeName(floorExtra, "** " + floorEntry->appliedName + " ★")) return false;
            scene.floor = player.DropObject(floorBase, floorExtra, 1);
            scene.movedFrame = MainUpdateHook::EngineFrameCount();
            return static_cast<bool>(scene.floor);
        }

        bool CheckNamesCleanup(RE::PlayerCharacter& player)
        {
            const auto& scene = g_namesScene;
            const auto floor = scene.floor.get();
            auto* playerExtra = NamesSceneExtra(player, scene.playerGear);
            auto* gemBase = RE::TESForm::LookupByID<RE::TESBoundObject>(scene.bagGemForm);
            auto* gemExtra = gemBase ? ItemTracker::FindExtraListByKey(&player, gemBase, scene.bagGem) : nullptr;
            auto* plainBase = RE::TESForm::LookupByID<RE::TESBoundObject>(scene.playerGear.resultBaseFormId);
            if (!floor || !playerExtra || !gemExtra || !plainBase || NamesCustomText(gemExtra).empty()) return false;
            const auto floorKey = NamesKey(floor->extraList);
            auto* floorBase = floor->GetBaseObject();
            const auto items = ItemTracker::TakeSnapshotForSave();
            const auto chestEntry = std::ranges::find_if(items, [&](const TrackedItemEntry& entry) {
                return !entry.isWorld && entry.key.ownerFormId == scene.chest->GetFormID() &&
                    entry.record.baseFormId == scene.chestGear.resultBaseFormId && entry.gen1Record == scene.chestGear.resultGen1Record;
            });
            const auto floorEntry = std::ranges::find(items, floorKey, &TrackedItemEntry::key);
            if (!floorBase || floorEntry == items.end() || !floorEntry->isWorld || floorEntry->appliedName.empty() ||
                NamesCustomText(&floor->extraList) != "** " + floorEntry->appliedName + " ★" ||
                chestEntry == items.end() || chestEntry->appliedName.empty() || scene.chest->GetParentCell()->IsAttached()) return false;
            auto chestItem = scene.chestGear;
            chestItem.resultKey = chestEntry->key;
            auto* chestExtra = NamesSceneExtra(*scene.chest, chestItem);
            if (!chestExtra || NamesCustomText(chestExtra) != chestEntry->appliedName) return false;

            const auto plainBefore = UniqueIdUtil::CountRemovablePlainItems(&player, plainBase);
            player.AddObjectToContainer(plainBase, nullptr, 1, nullptr);
            if (UniqueIdUtil::CountRemovablePlainItems(&player, plainBase) != plainBefore + 1) return false;
            const auto result = MapDeviceRuntime::RunSafeUninstallCleanup(&player);
            LogInfo(result.message);
            if (!result.ok || !MapDeviceRuntime::IsUninstallCleanupActive() ||
                result.message.find("원복하지 못했습니다") == std::string::npos) return false;

            const auto* external = NamesSceneExtra(player, scene.externalGear);
            const auto* strippedPlayer = NamesSceneExtra(player, scene.playerGear);
            const auto* strippedChest = NamesSceneExtra(*scene.chest, chestItem);
            const auto* strippedGem = ItemTracker::FindExtraListByKey(&player, gemBase, scene.bagGem);
            if (!external || !external->HasType<RE::ExtraEnchantment>() || NamesCustomText(external) != kNamesForeignEnchantment ||
                UniqueIdUtil::CountRemovablePlainItems(&player, plainBase) < plainBefore + 1 ||
                !strippedPlayer || strippedPlayer->HasType<RE::ExtraTextDisplayData>() ||
                !strippedChest || strippedChest->HasType<RE::ExtraTextDisplayData>() ||
                NamesCustomText(&floor->extraList) != "** " + NamesString(floorBase->GetName()) + " ★" ||
                !strippedGem || strippedGem->HasType<RE::ExtraTextDisplayData>()) return false;

            const auto afterItems = ItemTracker::TakeSnapshotForSave();
            for (const auto& key : { scene.playerGear.resultKey, chestEntry->key, floorKey }) {
                const auto entry = std::ranges::find(afterItems, key, &TrackedItemEntry::key);
                if (entry == afterItems.end() || !entry->appliedName.empty()) return false;
            }
            const auto bag = GemInventory::FindTrackedGemNameEntry(scene.bagGem);
            const auto returnedGems = GemInventory::TakeSnapshotForSave();
            const auto returnedGem = std::ranges::find_if(returnedGems,
                [&](const auto& entry) { return entry.gem.instanceId == scene.slottedGem; });
            const auto returnedJewel = std::ranges::find_if(afterItems, [&](const auto& entry) {
                return entry.key.ownerFormId == player.GetFormID() && entry.gen1Record == scene.socketedJewel;
            });
            if (!bag || !bag->appliedName.empty() || returnedGem == returnedGems.end() || !returnedGem->appliedName.empty() ||
                returnedJewel == afterItems.end() || !returnedJewel->appliedName.empty()) return false;
            auto* returnedGemBase = RE::TESForm::LookupByID<RE::TESBoundObject>(returnedGem->baseFormId);
            auto* returnedJewelBase = RE::TESForm::LookupByID<RE::TESBoundObject>(returnedJewel->record.baseFormId);
            auto* returnedGemExtra = ItemTracker::FindExtraListByKey(&player, returnedGemBase, returnedGem->key);
            auto* returnedJewelExtra = ItemTracker::FindExtraListByKey(&player, returnedJewelBase, returnedJewel->key);
            return returnedGemExtra && returnedJewelExtra && NamesCustomText(returnedGemExtra).empty() &&
                NamesCustomText(returnedJewelExtra).empty();
        }

        void TickNamesScene(RE::PlayerCharacter& player)
        {
            auto& scene = g_namesScene;
            if (scene.movedFrame) {
                if (MainUpdateHook::EngineFrameCount() <= scene.movedFrame) return;
                if (NamesCheck(CheckNamesCleanup(player), "안전 제거의 실물·장부 원복, 외부 이름 보존, 반환품 비개명과 안내 확인.")) {
                    g_session.completedNormally = true;
                    FinishAndScheduleQuit("개체 이름 시험 종료. 보호 세션은 저장하지 않습니다.");
                }
                return;
            }
            scene.chestGear = NamesIdentify(player, Core::ItemRarity::Magic);
            scene.playerGear = NamesIdentify(player, Core::ItemRarity::Rare);
            if (!NamesCheck(CheckNamedGear(player, scene.chestGear, Core::Gen1Rarity::Magic).has_value() &&
                    CheckNamedGear(player, scene.playerGear, Core::Gen1Rarity::Rare).has_value(), "봉인 토큰 감정의 매직·희귀 이름 확인.") ||
                !NamesCheck(CheckNamesCurrencies(player, scene.chestGear), "화폐 제작, 이름 재추첨·유지·기본 이름 복원 및 실패·환불 확인.") ||
                !NamesCheck(CheckNamesJewel(player), "주얼 반환 이름과 소켓 왕복 희귀 이름 확인.") ||
                !NamesCheck(CheckNamesGems(player), "스킬 젬 이름, 보조 비개명 및 가방 안 레벨 변경 확인.") ||
                !NamesCheck(CheckNamesMixedStack(player), "일반품 차감 뒤 추적 개체 UID·이름·기록 보존 확인.")) return;
            if (!PrepareNamesCleanup(player)) FinishAndScheduleQuit("안전 제거 시험물 준비 실패.");
        }
