        constexpr std::uint16_t kSyntheticUniqueId = 1;
        constexpr std::uint16_t kProtectedArmorUid = UniqueIdUtil::kItemWorldStampMin + 1;
        constexpr std::uint16_t kForeignBagArmorUid = 2;
        constexpr auto kForeignUidEquipTimeout = std::chrono::seconds(5);

        enum class ForeignUidTrial { Natural, Weapon, ArmorBag, ProtectedArmor, BagRow, Restore };
        enum class ForeignUidStep { Start, NpcReady, NpcEquip, PlayerEquip };

        constexpr bool IsForeignUidArmorTrial(ForeignUidTrial trial)
        {
            return trial == ForeignUidTrial::ArmorBag || trial == ForeignUidTrial::ProtectedArmor || trial == ForeignUidTrial::BagRow;
        }

        struct GearForeignUidScene
        {
            RE::TESObjectWEAP* dagger = nullptr;
            RE::TESObjectARMO* helmet = nullptr;
            RE::TESObjectMISC* currency = nullptr;
            const RE::BGSEquipSlot* rightSlot = nullptr;
            RE::ActorHandle npc;
            std::string buildId;
            json baseline;
            std::string observations;
            ForeignUidStep step = ForeignUidStep::Start;
            Clock::time_point since{};
            std::uint64_t frame = 0;
            std::uint64_t reqId = 0;
        } g_gearForeignUidScene;

        struct ForeignUidInventory
        {
            std::int32_t total = 0;
            std::int32_t wornCount = 0;
            RE::InventoryEntryData* entry = nullptr;
            RE::ExtraDataList* worn = nullptr;
            RE::ExtraDataList* bag = nullptr;
        };

        ForeignUidInventory InspectForeignUidInventory(RE::Actor& owner, RE::TESBoundObject* object)
        {
            ForeignUidInventory out;
            const auto counts = owner.GetInventoryCounts([object](RE::TESBoundObject& item) { return &item == object; });
            if (const auto count = counts.find(object); count != counts.end()) out.total = count->second;
            if (auto* changes = owner.GetInventoryChanges(true); changes && changes->entryList) {
                for (auto* entry : *changes->entryList) {
                    if (!entry || entry->object != object) continue;
                    out.entry = entry;
                    if (!entry->extraLists) continue;
                    for (auto* extra : *entry->extraLists) {
                        if (!extra) continue;
                        if (extra->HasType<RE::ExtraWorn>() || extra->HasType<RE::ExtraWornLeft>()) {
                            out.worn = extra;
                            out.wornCount += std::max<std::int32_t>(1, extra->GetCount());
                        } else {
                            out.bag = extra;
                        }
                    }
                }
            }
            return out;
        }

        bool SetSyntheticForeignUid(RE::ExtraDataList& extra, std::uint16_t uid)
        {
            // 유효한 NPC 베이스 폼을 주인으로 써서 세이브를 읽을 때마다 같은 조건을 만든다.
            if (auto* unique = extra.GetByType<RE::ExtraUniqueID>()) {
                unique->baseID = kBuffArcherNpcId;
                unique->uniqueID = uid;
            } else {
                extra.Add(new RE::ExtraUniqueID(kBuffArcherNpcId, uid));
            }
            const auto* unique = extra.GetByType<RE::ExtraUniqueID>();
            return unique && unique->baseID == kBuffArcherNpcId && unique->uniqueID == uid;
        }

        // 엔진은 새 투구에도 플레이어 번호를 붙인다(2026-12-10 실측 uid 24). 보호 대상이 아니면 떼어 번호 없는 개체로 둔다.
        bool ClearEngineUid(const RE::PlayerCharacter& player, RE::ExtraDataList& extra)
        {
            const auto* unique = extra.GetByType<RE::ExtraUniqueID>();
            if (unique && unique->baseID == player.GetFormID() && !UniqueIdUtil::IsProtectedExtraList(&extra)) {
                extra.RemoveByType(RE::ExtraDataType::kUniqueID);
            }
            return !extra.HasType<RE::ExtraUniqueID>() && !UniqueIdUtil::IsProtectedExtraList(&extra);
        }

        json DescribeForeignUidItem(RE::ExtraDataList* extra, bool present, RE::FormID baseFormId)
        {
            const auto* unique = extra ? extra->GetByType<RE::ExtraUniqueID>() : nullptr;
            const Core::InventoryItemKey key = unique ? Core::InventoryItemKey{ unique->baseID, unique->uniqueID } : Core::InventoryItemKey{};
            return {
                { "present", present }, { "extraList", extra != nullptr }, { "hasUid", unique != nullptr },
                { "baseID", std::format("{:08X}", key.ownerFormId) }, { "uniqueID", key.uniqueId },
                { "extraWorn", extra && extra->HasType<RE::ExtraWorn>() },
                { "extraWornLeft", extra && extra->HasType<RE::ExtraWornLeft>() },
                { "record", ItemTracker::FindGen1ByKey(key, baseFormId).has_value() },
            };
        }

        json CaptureForeignUidBaseline(RE::PlayerCharacter& player)
        {
            const auto& scene = g_gearForeignUidScene;
            const auto hands = DualWieldEquippedForms(player);
            EquipmentSync::RefreshFromPlayerNow();
            const auto gear = EquipmentSync::GetCurrentGearMeta();
            const auto helmet = gear[static_cast<std::size_t>(Core::EquipSlot::Helmet)].baseFormId;
            return {
                { "daggers", player.GetItemCount(scene.dagger) }, { "helmets", player.GetItemCount(scene.helmet) },
                { "orbs", player.GetItemCount(scene.currency) },
                { "right", std::format("{:08X}", hands[0]) }, { "left", std::format("{:08X}", hands[1]) },
                { "helmet", std::format("{:08X}", helmet) },
                { "daggerRecords", CountDualWieldRecords(player, scene.dagger->GetFormID()) },
                { "helmetRecords", CountDualWieldRecords(player, scene.helmet->GetFormID()) },
            };
        }

        void EnterForeignUidStep(ForeignUidStep step)
        {
            auto& scene = g_gearForeignUidScene;
            scene.step = step;
            scene.since = Clock::now();
            scene.frame = MainUpdateHook::EngineFrameCount();
        }

        void FinishForeignUidTrial(const std::string& error = {})
        {
            auto& scene = g_gearForeignUidScene;
            const auto index = g_gearForeignUidChecked++;
            const bool passed = error.empty();
            if (!passed) scene.observations += " error=" + json(error).dump();
            LogInfo(std::format("[gear-foreign-uid] OBS {}{}", kGearForeignUidStages[index], scene.observations));
            Check(kGearForeignUidChecks[index], passed, passed ? "검증 통과." : error);
            scene.observations.clear();

            if (g_gearForeignUidChecked == kGearForeignUidChecks.size()) {
                g_session.completedNormally = passed && g_failCount == 0;
                FinishAndScheduleQuit("외부 주인 UID 장비 화폐 시험 종료.");
                return;
            }
            scene.npc = {};
            EnterForeignUidStep(ForeignUidStep::Start);
            BeginWeaponProbeLoad(WeaponProbeStep::LoadInput);
        }

        std::pair<bool, std::string> SendForeignUidCurrency(json command, bool preview)
        {
            // 패널은 이미 처리한 번호 이하의 요청을 답 없이 버린다. 보낼 때마다 새 번호를 쓴다.
            command.update({ { "op", "gearApplyGen1Currency" }, { "currencyId", kDualWieldCurrency },
                { "buildId", g_gearForeignUidScene.buildId }, { "uiProtocol", Core::UiBuildCheck::kUiProtocolVersion },
                { "preview", preview }, { "reqId", ++g_gearForeignUidScene.reqId } });
            std::pair<bool, std::string> result;
            UiBridge::ExecuteCommandForTestOnMainThread(command.dump(), result);
            return result;
        }

        // 착용 투구에는 번호가 없고 가방 투구에는 다른 주인의 번호가 있다. 가방 줄에서 쓴 화폐는 착용 투구로 가지 않아야 한다.
        void CheckForeignUidBagRow(RE::PlayerCharacter& player)
        {
            auto& scene = g_gearForeignUidScene;
            const auto formId = scene.helmet->GetFormID();
            const auto capture = [&] {
                const auto now = InspectForeignUidInventory(player, scene.helmet);
                return json{
                    { "worn", DescribeForeignUidItem(now.worn, now.wornCount > 0, formId) },
                    { "bag", DescribeForeignUidItem(now.bag, now.total > now.wornCount, formId) },
                    { "total", now.total }, { "wornCount", now.wornCount }, { "orbs", player.GetItemCount(scene.currency) }
                };
            };
            const auto before = capture();
            scene.observations += " before=" + before.dump();

            EquipmentSync::RefreshFromPlayerNow();
            const auto panel = json::parse(UiBridge::BuildPanelJsonForTestOnMainThread());
            const auto& bagRows = panel.at("gen1Gear").at("bagItems");
            const auto row = std::ranges::find_if(bagRows, [&](const auto& entry) {
                return entry.at("baseFormId") == formId && entry.at("uniqueId") == 0 && !entry.at("equipped").template get<bool>();
            });
            if (row == bagRows.end()) {
                FinishForeignUidTrial("패널의 가방에서 기록 없는 시험 투구를 찾지 못했습니다.");
                return;
            }

            const json command{ { "baseFormId", formId }, { "uniqueId", 0 }, { "preferEquipped", false } };
            const auto gateBefore = UiBridge::GetGateStatsForTest().gearGatePasses;
            const auto [previewOk, previewMessage] = SendForeignUidCurrency(command, true);
            const auto previewed = capture();
            const auto [applyOk, applyMessage] = SendForeignUidCurrency(command, false);
            const auto applied = capture();
            // 기록이 생긴 투구는 그 줄에서 빠진다. 같은 요청이 한 번 더 와도 착용 투구를 대신 고르지 않아야 한다.
            player.AddObjectToContainer(scene.currency, nullptr, 1, nullptr);
            const auto beforeRepeat = capture();
            const auto [repeatOk, repeatMessage] = SendForeignUidCurrency(command, false);
            const auto repeated = capture();
            scene.observations += std::format(" previewOk={} previewMessage={} applyOk={} applyMessage={} applied={} repeatOk={} repeatMessage={} repeated={}",
                previewOk, json(previewMessage).dump(), applyOk, json(applyMessage).dump(), applied.dump(),
                repeatOk, json(repeatMessage).dump(), repeated.dump());

            if (UiBridge::GetGateStatsForTest().gearGatePasses != gateBefore + 3) {
                FinishForeignUidTrial("장비 탭 화폐 명령이 처리되지 않았습니다.");
            } else if (!previewOk || previewed != before) {
                FinishForeignUidTrial("미리 보기는 성공하고 아무것도 바꾸지 않아야 합니다.");
            } else if (!applyOk || applied.at("worn") != before.at("worn") || !applied.at("bag").at("record").get<bool>() ||
                applied.at("total") != before.at("total") || applied.at("wornCount") != before.at("wornCount") ||
                applied.at("orbs").get<std::int32_t>() != before.at("orbs").get<std::int32_t>() - 1) {
                FinishForeignUidTrial("가방 투구에만 기록이 붙고 오브 1개가 줄어야 합니다.");
            } else if (repeatOk || repeatMessage != "가방에서 기록 없는 대상 장비를 찾지 못했습니다." || repeated != beforeRepeat) {
                FinishForeignUidTrial("가방에 대상이 없으면 거절하고 착용 투구와 오브를 그대로 두어야 합니다.");
            } else {
                FinishForeignUidTrial();
            }
        }

        void CheckForeignUidCurrency(RE::PlayerCharacter& player, RE::TESBoundObject* object,
            Core::EquipSlot slot, ForeignUidTrial trial)
        {
            auto& scene = g_gearForeignUidScene;
            const auto formId = object->GetFormID();
            const auto before = InspectForeignUidInventory(player, object);
            const auto countCurrency = [&] { return player.GetItemCount(scene.currency); };
            const auto orbsBefore = countCurrency();
            const auto wornBefore = DescribeForeignUidItem(before.worn, before.wornCount > 0, formId);
            const auto bagBefore = DescribeForeignUidItem(before.bag, before.total > before.wornCount, formId);
            scene.observations += std::format(" wornBefore={} bagBefore={} orbsBefore={}",
                wornBefore.dump(), bagBefore.dump(), orbsBefore);

            EquipmentSync::RefreshFromPlayerNow();
            const auto panel = json::parse(UiBridge::BuildPanelJsonForTestOnMainThread());
            const auto& slots = panel.at("gen1Gear").at("equippedSlots");
            const auto slotIndex = static_cast<unsigned>(slot);
            const auto row = std::ranges::find_if(slots, [&](const auto& entry) {
                return entry.at("slotIndex") == slotIndex && entry.at("baseFormId") == formId;
            });
            if (row == slots.end() || !row->at("item").is_object()) {
                FinishForeignUidTrial("패널에서 화폐 대상으로 고를 수 있는 시험 장비의 장착 칸을 찾지 못했습니다.");
                return;
            }

            const auto panelUid = row->at("uniqueId").get<std::uint16_t>();
            scene.observations += std::format(" slotIndex={} uid={}", slotIndex, panelUid);

            const json command{ { "baseFormId", row->at("baseFormId") }, { "uniqueId", row->at("uniqueId") },
                { "preferEquipped", true }, { "slotIndex", row->at("slotIndex") } };
            const auto gateBefore = UiBridge::GetGateStatsForTest().gearGatePasses;
            const auto [previewOk, previewMessage] = SendForeignUidCurrency(command, true);
            const auto orbsAfterPreview = countCurrency();
            scene.observations += std::format(" previewOk={} previewMessage={} orbsAfterPreview={}",
                previewOk, json(previewMessage).dump(), orbsAfterPreview);
            const auto [applyOk, applyMessage] = SendForeignUidCurrency(command, false);
            const auto after = InspectForeignUidInventory(player, object);
            const auto orbsAfter = countCurrency();
            const auto worn = DescribeForeignUidItem(after.worn, after.wornCount > 0, formId);
            const auto bag = DescribeForeignUidItem(after.bag, after.total > after.wornCount, formId);
            const bool wornRecord = worn.at("record").get<bool>();
            const bool bagRecord = bag.at("record").get<bool>();
            const auto* recordOn = wornRecord ? (bagRecord ? "both" : "worn") : (bagRecord ? "bag" : "none");
            scene.observations += std::format(" applyOk={} applyMessage={} recordOn={} wornAfter={} bagAfter={} orbsAfter={}",
                applyOk, json(applyMessage).dump(), recordOn, worn.dump(), bag.dump(), orbsAfter);

            if (UiBridge::GetGateStatsForTest().gearGatePasses != gateBefore + 2 ||
                previewMessage.empty() || applyMessage.empty()) {
                FinishForeignUidTrial("장비 탭 화폐 명령이 처리되지 않았거나 결과를 받지 못했습니다.");
                return;
            }
            if (trial != ForeignUidTrial::Natural && panelUid != 0) {
                FinishForeignUidTrial("다른 주인의 UID가 붙은 착용 장비를 패널이 UID 0으로 보내지 않았습니다.");
                return;
            }
            if (trial == ForeignUidTrial::ProtectedArmor) {
                constexpr std::string_view expectedMessage = "고른 칸에서 기록 없는 장비를 찾지 못했습니다.";
                if (previewOk || applyOk || previewMessage != expectedMessage || applyMessage != expectedMessage) {
                    FinishForeignUidTrial("착용 투구가 보호 대상이면 미리 보기와 사용이 모두 고른 칸을 이유로 거절되어야 합니다.");
                } else if (orbsAfterPreview != orbsBefore || orbsAfter != orbsBefore) {
                    FinishForeignUidTrial("미리 보기와 사용을 거절할 때 오브 수가 유지되어야 합니다.");
                } else if (wornRecord || bagRecord || after.total != before.total || after.wornCount != before.wornCount ||
                    worn != wornBefore || bag != bagBefore) {
                    FinishForeignUidTrial("두 투구의 수량·착용 상태·주인과 UID가 유지되고 둘 다 기록이 없어야 합니다.");
                } else {
                    FinishForeignUidTrial();
                }
                return;
            }

            const auto* wornUid = after.worn ? after.worn->GetByType<RE::ExtraUniqueID>() : nullptr;
            if (!previewOk || !applyOk || orbsAfterPreview != orbsBefore || orbsAfter != orbsBefore - 1) {
                FinishForeignUidTrial("미리 보기와 사용이 모두 성공하고 실제 사용에서만 오브 1개가 줄어야 합니다.");
            } else if (!wornRecord || bagRecord || after.wornCount != 1 || after.total != before.total) {
                FinishForeignUidTrial("시험 장비의 수량을 유지하면서 착용 개체에만 기록이 붙어야 합니다.");
            } else if (trial == ForeignUidTrial::Weapon &&
                (!wornUid || wornUid->baseID != player.GetFormID() || wornUid->uniqueID == 0)) {
                FinishForeignUidTrial("착용 단검에 플레이어 소유 번호가 붙어야 합니다.");
            } else if (trial == ForeignUidTrial::ArmorBag && bag.at("hasUid").get<bool>()) {
                FinishForeignUidTrial("가방 투구는 번호 없이 남아야 합니다.");
            } else {
                FinishForeignUidTrial();
            }
        }

        void StartForeignUidTrial(RE::PlayerCharacter& player, RE::ActorEquipManager& equipMgr, ForeignUidTrial trial)
        {
            auto& scene = g_gearForeignUidScene;
            if (scene.baseline.is_null()) {
                scene.dagger = RE::TESForm::LookupByID<RE::TESObjectWEAP>(kSteelDaggerId);
                scene.helmet = RE::TESForm::LookupByID<RE::TESObjectARMO>(kIronHelmetId);
                const auto currencyId = Core::Gen1CurrencyLocalFormId(kDualWieldCurrency);
                scene.currency = currencyId ? FormIds::Lookup<RE::TESObjectMISC>(*currencyId) : nullptr;
                scene.rightSlot = RE::TESForm::LookupByID<RE::BGSEquipSlot>(kRightHandSlotId);
                const auto content = SaveLoad::GetContentGeneration();
                if (!scene.dagger || !scene.helmet || !scene.currency || !scene.rightSlot || !content) {
                    FinishAndScheduleQuit("외부 주인 UID 시험에 필요한 장비·화폐·오른손 칸 또는 콘텐츠 팩을 찾지 못했습니다.");
                    return;
                }
                scene.buildId = content->buildId;
                scene.baseline = CaptureForeignUidBaseline(player);
            } else {
                const auto actual = CaptureForeignUidBaseline(player);
                if (trial == ForeignUidTrial::Restore || actual != scene.baseline) {
                    scene.observations = std::format(" save={} expected={} actual={}",
                        json(g_cfg.baselineSave).dump(), scene.baseline.dump(), actual.dump());
                    FinishForeignUidTrial(actual == scene.baseline ? "" : "재로드한 세이브의 물품·착용·기록이 입력 상태와 다릅니다.");
                    return;
                }
            }

            const bool armorTrial = IsForeignUidArmorTrial(trial);
            auto* object = armorTrial ? static_cast<RE::TESBoundObject*>(scene.helmet) : scene.dagger;
            const auto existingCount = player.GetItemCount(object);
            scene.observations = std::format(" player={:08X} form={:08X} orbForm={:08X} existingCount={}",
                player.GetFormID(), object->GetFormID(), scene.currency->GetFormID(), existingCount);

            // 입력 물품은 재로드로 복원한다. 시험 중에는 같은 베이스의 원래 개체가 선택에 끼어들지 않게 한다.
            if (!armorTrial) {
                UnequipPlayerHandsForGate(&player, &equipMgr);
                for (const bool left : { false, true }) {
                    if (auto* form = player.GetEquippedObject(left)) {
                        if (auto* spell = form->As<RE::SpellItem>()) {
                            player.DeselectSpell(spell);
                        } else if (auto* held = form->As<RE::TESBoundObject>()) {
                            const auto* slot = left ? RE::TESForm::LookupByID<RE::BGSEquipSlot>(kLeftHandSlotId) : scene.rightSlot;
                            equipMgr.UnequipObject(&player, held, nullptr, 1, slot, false, true, false, true);
                        }
                    }
                }
            }
            if (existingCount > 0) {
                player.RemoveItem(object, existingCount, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            }
            if (player.GetItemCount(object) != 0) {
                FinishForeignUidTrial("입력 세이브의 같은 기본형 장비를 시험 물품과 분리하지 못했습니다.");
                return;
            }
            player.AddObjectToContainer(scene.currency, nullptr, 1, nullptr);
            if (player.GetItemCount(scene.currency) != scene.baseline.at("orbs").get<std::int32_t>() + 1) {
                FinishForeignUidTrial("진화의 오브를 지급하지 못했습니다.");
                return;
            }

            if (trial == ForeignUidTrial::Natural) {
                scene.npc = SpawnNpcInFrontOfPlayer(&player, kBuffArcherNpcId, 160.0f, 0.0f, 0.0f, false);
                auto npc = scene.npc.get();
                if (!npc) {
                    FinishForeignUidTrial("시험 NPC를 만들지 못했습니다.");
                    return;
                }
                scene.observations += std::format(" npcForm={:08X} npcRef={:08X}", kBuffArcherNpcId, npc->GetFormID());
                npc->EnableAI(false);
                npc->AsActorValueOwner()->SetActorValue(RE::ActorValue::kAggression, 0.0f);
                npc->StopCombat();
                EnterForeignUidStep(ForeignUidStep::NpcReady);
                return;
            }

            player.AddObjectToContainer(object, nullptr, armorTrial ? 2 : 1, nullptr);
            equipMgr.EquipObject(&player, object, nullptr, 1, armorTrial ? nullptr : scene.rightSlot, false, true, false, true);
            EnterForeignUidStep(ForeignUidStep::PlayerEquip);
        }

        void RunGearForeignUidScene(RE::PlayerCharacter& player, bool ready)
        {
            using Step = ForeignUidStep;
            auto& scene = g_gearForeignUidScene;
            const auto trial = static_cast<ForeignUidTrial>(g_gearForeignUidChecked);
            const bool armorTrial = IsForeignUidArmorTrial(trial);
            try {
                auto* equipMgr = RE::ActorEquipManager::GetSingleton();
                if (scene.step == Step::Start) {
                    if (ready && equipMgr) StartForeignUidTrial(player, *equipMgr, trial);
                    return;
                }

                const auto elapsed = Clock::now() - scene.since;
                if (!equipMgr || elapsed >= kForeignUidEquipTimeout) {
                    const auto* waitingFor = scene.step == Step::NpcReady ? "NPC 준비" :
                        scene.step == Step::NpcEquip ? "NPC 오른손 단검" :
                        armorTrial ? "착용 투구 1개와 가방 투구 1개" : "플레이어 오른손 단검";
                    FinishForeignUidTrial(std::format("{} 확인 시간 초과.", waitingFor));
                    return;
                }
                if (!ready || MainUpdateHook::EngineFrameCount() - scene.frame < 3 || elapsed < std::chrono::milliseconds(250)) return;

                if (scene.step == Step::NpcReady || scene.step == Step::NpcEquip) {
                    auto npc = scene.npc.get();
                    if (!npc || npc->IsDead()) {
                        FinishForeignUidTrial("시험 NPC가 사라졌거나 죽었습니다.");
                        return;
                    }
                    if (scene.step == Step::NpcReady) {
                        if (!npc->Is3DLoaded()) return;
                        if (InspectForeignUidInventory(*npc, scene.dagger).total != 0) {
                            FinishForeignUidTrial("시험 NPC에게 이미 강철 단검이 있습니다.");
                            return;
                        }
                        npc->AddObjectToContainer(scene.dagger, nullptr, 1, nullptr);
                        equipMgr->EquipObject(npc.get(), scene.dagger, nullptr, 1, scene.rightSlot, false, true, false, true);
                        EnterForeignUidStep(Step::NpcEquip);
                        return;
                    }
                    const auto npcInventory = InspectForeignUidInventory(*npc, scene.dagger);
                    if (npc->GetEquippedObject(false) != scene.dagger || npcInventory.total != 1 ||
                        npcInventory.wornCount != 1 || !npcInventory.worn->HasType<RE::ExtraWorn>()) return;

                    const auto formId = scene.dagger->GetFormID();
                    scene.observations += " npcDagger=" + DescribeForeignUidItem(npcInventory.worn, true, formId).dump();
                    npc->RemoveItem(scene.dagger, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, npcInventory.worn, &player);
                    const auto moved = InspectForeignUidInventory(player, scene.dagger);
                    auto* movedExtra = moved.worn ? moved.worn : moved.bag;
                    const auto npcRemaining = InspectForeignUidInventory(*npc, scene.dagger).total;
                    scene.observations += std::format(" npcRemaining={} movedCount={} moved={}",
                        npcRemaining, moved.total, DescribeForeignUidItem(movedExtra, moved.total > 0, formId).dump());
                    if (npcRemaining != 0 || moved.total != 1) {
                        FinishForeignUidTrial("NPC가 장착했던 단검 한 개를 플레이어에게 옮기지 못했습니다.");
                        return;
                    }
                    equipMgr->EquipObject(&player, scene.dagger, movedExtra, 1, scene.rightSlot, false, true, false, true);
                    EnterForeignUidStep(Step::PlayerEquip);
                    return;
                }

                auto* object = armorTrial ? static_cast<RE::TESBoundObject*>(scene.helmet) : scene.dagger;
                const auto inventory = InspectForeignUidInventory(player, object);
                if (inventory.total != (armorTrial ? 2 : 1) || inventory.wornCount != 1 ||
                    !inventory.worn->HasType<RE::ExtraWorn>() ||
                    (!armorTrial && player.GetEquippedObject(false) != scene.dagger)) return;
                if (trial == ForeignUidTrial::ArmorBag && inventory.bag) {
                    scene.observations += " bagPrepared=" + DescribeForeignUidItem(inventory.bag, true, object->GetFormID()).dump();
                    if (!ClearEngineUid(player, *inventory.bag)) {
                        FinishForeignUidTrial("가방의 두 번째 투구를 일반 개체로 준비하지 못했습니다.");
                        return;
                    }
                }
                if (trial == ForeignUidTrial::ProtectedArmor || trial == ForeignUidTrial::BagRow) {
                    auto* bag = inventory.bag;
                    if (!bag && inventory.entry) {
                        // 일반 스택으로 남은 투구 한 개를 같은 인벤토리 엔트리의 개별 개체로 표시한다.
                        std::unique_ptr<RE::ExtraDataList, decltype(&UniqueIdUtil::DestroyGameExtraDataList)> single(
                            UniqueIdUtil::CreateGameExtraDataList(), UniqueIdUtil::DestroyGameExtraDataList);
                        if (single) {
                            inventory.entry->AddExtraList(single.get());
                            bag = single.release();
                        }
                    }
                    if (trial == ForeignUidTrial::BagRow) {
                        if (!ClearEngineUid(player, *inventory.worn)) {
                            FinishForeignUidTrial("착용 투구를 번호 없는 개체로 준비하지 못했습니다.");
                            return;
                        }
                    } else if (!SetSyntheticForeignUid(*inventory.worn, kProtectedArmorUid) ||
                        !UniqueIdUtil::IsTrackedExtraList(inventory.worn)) {
                        FinishForeignUidTrial("착용 투구에 보호 대상인 바닥 스탬프 UID를 만들지 못했습니다.");
                        return;
                    }
                    if (!bag || !SetSyntheticForeignUid(*bag, kForeignBagArmorUid) || UniqueIdUtil::IsTrackedExtraList(bag)) {
                        FinishForeignUidTrial("가방 투구에 장부에 없는 다른 주인의 UID를 만들지 못했습니다.");
                        return;
                    }
                } else if (trial != ForeignUidTrial::Natural && !SetSyntheticForeignUid(*inventory.worn, kSyntheticUniqueId)) {
                    FinishForeignUidTrial("착용 개체에 다른 주인의 UID를 만들지 못했습니다.");
                    return;
                }
                if (trial == ForeignUidTrial::BagRow) {
                    CheckForeignUidBagRow(player);
                    return;
                }
                CheckForeignUidCurrency(player, object, armorTrial ? Core::EquipSlot::Helmet : Core::EquipSlot::MainHand, trial);
            } catch (const std::exception& e) {
                FinishForeignUidTrial(std::format("시험 중 예외: {}", e.what()));
            } catch (...) {
                FinishForeignUidTrial("시험 중 예상 밖의 예외가 발생했습니다.");
            }
        }
