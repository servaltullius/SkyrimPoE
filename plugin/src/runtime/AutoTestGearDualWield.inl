        constexpr std::string_view kDualWieldCurrency = "currency.Transmutation";
        constexpr std::int32_t kDualWieldCurrencyGrant = 3;
        constexpr auto kDualWieldSettleTimeout = std::chrono::seconds(5);

        struct DualWieldHandItem
        {
            bool equipped = false;
            bool hasUniqueId = false;
            Core::InventoryItemKey key{};

            bool operator==(const DualWieldHandItem&) const = default;
        };

        enum class DualWieldStep { Start, EmptyHands, RightHand, SecondDagger, BothHands, ReloadForZeroUid, OtherWeapon, Restore };
        constexpr std::array kDualWieldStepNames{
            "Start", "EmptyHands", "RightHand", "SecondDagger", "BothHands", "ReloadForZeroUid", "OtherWeapon", "Restore"
        };

        struct GearDualWieldScene
        {
            RE::TESObjectWEAP* dagger = nullptr;
            RE::TESObjectWEAP* otherWeapon = nullptr;
            RE::TESObjectMISC* currency = nullptr;
            const RE::BGSEquipSlot* rightSlot = nullptr;
            const RE::BGSEquipSlot* leftSlot = nullptr;
            std::string buildId;
            std::array<RE::FormID, 2> originalHands{};
            std::int32_t originalCurrency = 0;
            std::int32_t originalOtherWeapon = 0;
            std::size_t originalDaggerRecords = 0;
            DualWieldStep step = DualWieldStep::Start;
            Clock::time_point since{};
            std::uint64_t frame = 0;
            bool retriedRightHand = false;
            bool zeroUidTrial = false;
            Core::InventoryItemKey zeroUidCraftedKey{};
            std::optional<Core::Gen1ItemRecord> zeroUidCraftedRecord;
        } g_gearDualWieldScene;

        std::array<RE::FormID, 2> DualWieldEquippedForms(RE::PlayerCharacter& player)
        {
            const auto* right = player.GetEquippedObject(false);
            const auto* left = player.GetEquippedObject(true);
            return { right ? right->GetFormID() : 0, left ? left->GetFormID() : 0 };
        }

        struct DualWieldInventory
        {
            std::array<DualWieldHandItem, 2> hands{};
            std::array<RE::ExtraDataList*, 2> wornExtras{};
            std::size_t firstWornHand = 0;
            RE::InventoryEntryData* entry = nullptr;
            RE::ExtraDataList* unwornSingle = nullptr;
            std::optional<Core::InventoryItemKey> unwornUid;
            std::int32_t total = 0;
            std::int32_t plainStack = 0;
            std::int32_t bagPlain = 0;
        };

        DualWieldInventory InspectDualWieldInventory(RE::PlayerCharacter& player, RE::TESObjectWEAP* weapon,
            std::string* listDetails = nullptr)
        {
            DualWieldInventory out;
            if (!weapon) return out;
            out.total = player.GetItemCount(weapon);
            std::int32_t listed = 0;
            if (auto* changes = player.GetInventoryChanges(true); changes && changes->entryList) {
                for (auto* entry : *changes->entryList) {
                    if (!entry || entry->object != weapon) continue;
                    out.entry = entry;
                    if (!entry->extraLists) continue;
                    for (auto* extra : *entry->extraLists) {
                        if (!extra) {
                            if (listDetails) *listDetails += " {null}";
                            continue;
                        }
                        const auto count = extra->GetCount();
                        listed += std::max<std::int32_t>(1, count);
                        const bool right = extra->HasType<RE::ExtraWorn>();
                        const bool left = extra->HasType<RE::ExtraWornLeft>();
                        const auto* uid = extra->GetByType<RE::ExtraUniqueID>();
                        if (listDetails) {
                            const bool recorded = uid && ItemTracker::FindGen1ByKey({ uid->baseID, uid->uniqueID }, weapon->GetFormID()).has_value();
                            *listDetails += std::format(" {{count={} ExtraWorn={} ExtraWornLeft={} ExtraUniqueID={} uid={} uidOwner={:08X} gen1Record={}}}",
                                count, right, left, uid != nullptr, uid ? uid->uniqueID : 0, uid ? uid->baseID : 0, recorded);
                        }
                        if (count == 1 && right != left) {
                            const std::size_t hand = left ? 1 : 0;
                            if (!out.wornExtras[0] && !out.wornExtras[1]) out.firstWornHand = hand;
                            out.wornExtras[hand] = extra;
                            out.hands[hand] = { true, uid != nullptr,
                                uid ? Core::InventoryItemKey{ uid->baseID, uid->uniqueID } : Core::InventoryItemKey{} };
                        }
                        if (!right && !left) {
                            if (count == 1) {
                                out.unwornSingle = extra;
                                out.unwornUid = uid ? std::optional{ Core::InventoryItemKey{ uid->baseID, uid->uniqueID } } : std::nullopt;
                            }
                            if (!uid && !UniqueIdUtil::IsProtectedExtraList(extra)) out.bagPlain += std::max<std::int32_t>(1, count);
                        }
                    }
                }
            }
            out.plainStack = std::max<std::int32_t>(0, out.total - listed);
            out.bagPlain += out.plainStack;
            return out;
        }

        std::string DescribeGearDualWieldState(RE::PlayerCharacter& player, std::int32_t expectedCurrency)
        {
            const auto& scene = g_gearDualWieldScene;
            const auto hands = DualWieldEquippedForms(player);
            std::string lists;
            const auto inv = InspectDualWieldInventory(player, scene.dagger, &lists);
            const auto actualCurrency = scene.currency ? std::to_string(player.GetItemCount(scene.currency)) : "n/a";
            return std::format("trial={} step={} right={:08X} left={:08X} dagger={:08X} total={} bagPlain={} plainStack={} "
                "currency(expected/actual)={}/{} extraLists=[{}]",
                scene.zeroUidTrial ? "zero-uid" : "panel", kDualWieldStepNames[static_cast<std::size_t>(scene.step)], hands[0], hands[1],
                scene.dagger ? scene.dagger->GetFormID() : 0, inv.total, inv.bagPlain, inv.plainStack,
                expectedCurrency, actualCurrency, lists);
        }

        std::size_t CountDualWieldRecords(RE::PlayerCharacter& player, RE::FormID daggerId)
        {
            return static_cast<std::size_t>(std::ranges::count_if(ItemTracker::TakeSnapshotForSave(), [&](const auto& entry) {
                return !entry.isWorld && entry.key.ownerFormId == player.GetFormID() &&
                    entry.record.baseFormId == daggerId && entry.gen1Record.has_value();
            }));
        }

        bool CheckGearDualWield(RE::PlayerCharacter& player, bool passed, const std::string& detail, std::int32_t expectedCurrency)
        {
            Check(kGearDualWieldChecks.at(g_gearDualWieldChecked++), passed,
                passed ? detail : detail + " " + DescribeGearDualWieldState(player, expectedCurrency));
            return passed;
        }

        struct DualWieldTarget
        {
            RE::FormID baseFormId;
            std::uint16_t uniqueId;
            Core::EquipSlot slot;
        };

        std::optional<std::array<DualWieldTarget, 2>> ReadDualWieldPanel(const std::array<DualWieldHandItem, 2>& hands)
        {
            const auto daggerId = g_gearDualWieldScene.dagger->GetFormID();
            EquipmentSync::RefreshFromPlayerNow();
            const auto panel = json::parse(UiBridge::BuildPanelJsonForTestOnMainThread());
            std::array<DualWieldTarget, 2> targets{};
            for (const auto& row : panel.at("gen1Gear").at("equippedSlots")) {
                const auto slot = row.at("slotIndex").get<std::size_t>();
                if (slot >= targets.size()) continue;
                const auto baseFormId = row.at("baseFormId").get<RE::FormID>();
                const auto uid = row.at("uniqueId").get<std::uint16_t>();
                const bool tracked = ItemTracker::FindGen1ByKey(hands[slot].key, daggerId).has_value();
                if (targets[slot].baseFormId != 0 || baseFormId != daggerId || uid != hands[slot].key.uniqueId ||
                    row.at("tracked").get<bool>() != tracked || !row.at("item").is_object()) {
                    LogInfo("gear-dualwield 패널 장착 자료 불일치. " + row.dump());
                    return std::nullopt;
                }
                targets[slot] = { baseFormId, uid, static_cast<Core::EquipSlot>(slot) };
            }
            if (targets[0].baseFormId == 0 || targets[1].baseFormId == 0) {
                LogInfo("gear-dualwield 패널의 주무기 또는 보조 칸 누락.");
                return std::nullopt;
            }
            return targets;
        }

        bool SendDualWieldCurrency(DualWieldTarget target, bool preview)
        {
            const auto& scene = g_gearDualWieldScene;
            const json cmd{ { "op", "gearApplyGen1Currency" }, { "currencyId", kDualWieldCurrency },
                { "baseFormId", target.baseFormId }, { "uniqueId", target.uniqueId }, { "preferEquipped", true },
                { "slotIndex", static_cast<unsigned>(target.slot) }, { "preview", preview },
                { "buildId", scene.buildId }, { "uiProtocol", Core::UiBuildCheck::kUiProtocolVersion } };
            const auto before = UiBridge::GetGateStatsForTest().gearGatePasses;
            UiBridge::ExecuteCommandForTestOnMainThread(cmd.dump());
            return UiBridge::GetGateStatsForTest().gearGatePasses == before + 1;
        }

        bool CheckDualWieldPanelCurrency(RE::PlayerCharacter& player, const std::array<DualWieldHandItem, 2>& initialHands)
        {
            const auto& scene = g_gearDualWieldScene;
            auto* dagger = scene.dagger;
            const auto daggerId = dagger->GetFormID();
            const auto countCurrency = [&] { return player.GetItemCount(scene.currency); };
            const auto fixtureHands = std::array{ daggerId, daggerId };
            const auto initialCurrency = scene.originalCurrency + kDualWieldCurrencyGrant;
            const auto targets = ReadDualWieldPanel(initialHands);
            if (!targets) return CheckGearDualWield(player, false, "패널의 양손 무기 자료를 읽지 못했습니다.", initialCurrency);
            const auto& offHand = (*targets)[1];
            LogInfo(std::format("gear-dualwield 패널 대상 UID 오른손={}, 왼손={} (0은 장착 개체 UID 없음).",
                (*targets)[0].uniqueId, offHand.uniqueId));

            // 명령의 무변경과 미리 보기 반환값을 각각 확인한다.
            const bool previewSent = SendDualWieldCurrency(offHand, true);
            const auto preview = CraftingRuntime::ApplyGen1CurrencyToItem(kDualWieldCurrency,
                offHand.baseFormId, offHand.uniqueId, Core::UntrackedCraftingPool::Worn, true, offHand.slot);
            if (!CheckGearDualWield(player, previewSent && preview.ok && preview.resultKey == initialHands[1].key && countCurrency() == initialCurrency &&
                    DualWieldEquippedForms(player) == fixtureHands && InspectDualWieldInventory(player, dagger).hands == initialHands &&
                    player.GetItemCount(dagger) == 2 && CountDualWieldRecords(player, daggerId) == scene.originalDaggerRecords,
                    "보조 칸 미리 보기 뒤 화폐·착용 개체·장비 기록이 그대로인지 확인. " + preview.message, initialCurrency)) return false;

            const auto recordFor = [&](const DualWieldHandItem& hand) { return ItemTracker::FindGen1ByKey(hand.key, daggerId); };

            const bool leftSent = SendDualWieldCurrency(offHand, false);
            const auto afterLeft = InspectDualWieldInventory(player, dagger).hands;
            const auto leftRecord = recordFor(afterLeft[1]);
            if (!CheckGearDualWield(player, leftSent && countCurrency() == initialCurrency - 1 && DualWieldEquippedForms(player) == fixtureHands &&
                    player.GetItemCount(dagger) == 2 && afterLeft[0] == initialHands[0] && !recordFor(afterLeft[0]) && leftRecord &&
                    (offHand.uniqueId == 0 || afterLeft[1].key == initialHands[1].key) &&
                    leftRecord->rarity == Core::Gen1Rarity::Magic && CountDualWieldRecords(player, daggerId) == scene.originalDaggerRecords + 1,
                    std::format("보조 칸 명령 뒤 왼손 UID={}, 오른손 UID={}.", afterLeft[1].key.uniqueId, afterLeft[0].key.uniqueId),
                    initialCurrency - 1)) return false;

            const auto refreshed = ReadDualWieldPanel(afterLeft);
            if (!refreshed) return CheckGearDualWield(player, false, "보조 칸 제작 뒤 패널 자료를 읽지 못했습니다.", initialCurrency - 1);
            const auto& mainHand = (*refreshed)[0];
            const bool rightSent = SendDualWieldCurrency(mainHand, false);
            const auto afterRight = InspectDualWieldInventory(player, dagger).hands;
            const auto rightRecord = recordFor(afterRight[0]);
            return CheckGearDualWield(player, rightSent && countCurrency() == initialCurrency - 2 && DualWieldEquippedForms(player) == fixtureHands &&
                    player.GetItemCount(dagger) == 2 && afterRight[1] == afterLeft[1] && recordFor(afterRight[1]) == leftRecord &&
                    rightRecord && rightRecord->rarity == Core::Gen1Rarity::Magic && afterRight[0].key != afterRight[1].key &&
                    (mainHand.uniqueId == 0 || afterRight[0].key == afterLeft[0].key) &&
                    CountDualWieldRecords(player, daggerId) == scene.originalDaggerRecords + 2,
                    std::format("주무기 칸 명령 뒤 오른손 UID={}, 왼손 UID={}.", afterRight[0].key.uniqueId, afterRight[1].key.uniqueId),
                    initialCurrency - 2);
        }

        void WarnDualWieldUid(RE::PlayerCharacter& player, const std::string& detail, std::int32_t expectedCurrency)
        {
            const auto name = kGearDualWieldChecks.at(g_gearDualWieldChecked++);
            ++g_gearDualWieldUidWarnings;
            LogWarn(std::format("{}: {}. 손별 선택·거절 규칙은 코어 단위 시험에서 대조했습니다. {}",
                name, detail, DescribeGearDualWieldState(player, expectedCurrency)));
        }

        bool StripDualWieldUid(RE::ExtraDataList& extra)
        {
            return !extra.HasType<RE::ExtraUniqueID>() || extra.RemoveByType(RE::ExtraDataType::kUniqueID);
        }

        bool CheckDualWieldZeroUidTarget(RE::PlayerCharacter& player, const DualWieldInventory& fixture)
        {
            auto& scene = g_gearDualWieldScene;
            const auto daggerId = scene.dagger->GetFormID();
            const auto expected = scene.originalCurrency + kDualWieldCurrencyGrant;
            const bool rightCleared = StripDualWieldUid(*fixture.wornExtras[0]);
            const bool leftCleared = StripDualWieldUid(*fixture.wornExtras[1]);
            const auto before = InspectDualWieldInventory(player, scene.dagger);
            const auto fixtureHands = std::array{ daggerId, daggerId };
            if (DualWieldEquippedForms(player) != fixtureHands || before.wornExtras != fixture.wornExtras || before.total != 2) {
                return CheckGearDualWield(player, false, "UID 제거 중 양손의 시험 단검 개체가 바뀌었습니다.", expected);
            }
            if (!rightCleared || !leftCleared || std::ranges::any_of(before.hands, &DualWieldHandItem::hasUniqueId)) {
                WarnDualWieldUid(player, "두 단검의 UID를 같은 틱에 제거한 상태를 확인하지 못했습니다", expected);
                return true;  // 거절 시험은 다른 왼손 무기로 교체한 뒤 독립적으로 시도한다.
            }

            // 첫 착용 개체가 있는 손의 반대를 골라, 손을 무시하는 예전 선택 규칙과 결과가 다르게 만든다.
            const auto targetHand = 1 - before.firstWornHand;
            const bool sent = SendDualWieldCurrency({ daggerId, 0, static_cast<Core::EquipSlot>(targetHand) }, false);
            const auto after = InspectDualWieldInventory(player, scene.dagger);
            const auto craftedKey = after.hands[targetHand].key;
            const auto record = ItemTracker::FindGen1ByKey(craftedKey, daggerId);
            const auto otherHand = before.firstWornHand;
            if (!CheckGearDualWield(player, sent && player.GetItemCount(scene.currency) == expected - 1 &&
                    DualWieldEquippedForms(player) == fixtureHands && after.total == 2 &&
                    after.wornExtras[otherHand] == before.wornExtras[otherHand] &&
                    !ItemTracker::FindGen1ByKey(after.hands[otherHand].key, daggerId) && record && record->rarity == Core::Gen1Rarity::Magic &&
                    CountDualWieldRecords(player, daggerId) == scene.originalDaggerRecords + 1,
                    std::format("양손 UID 0에서 첫 착용 개체 반대쪽(slotIndex={})으로 사용. 선택 UID={}, 반대 손 UID={}.",
                        targetHand, craftedKey.uniqueId, after.hands[otherHand].key.uniqueId),
                    expected - 1)) return false;

            scene.zeroUidCraftedKey = craftedKey;
            scene.zeroUidCraftedRecord = record;
            return true;
        }

        void CheckDualWieldRejection(RE::PlayerCharacter& player)
        {
            const auto& scene = g_gearDualWieldScene;
            auto* dagger = scene.dagger;
            const auto daggerId = dagger->GetFormID();
            const auto mixedHands = std::array{ daggerId, scene.otherWeapon->GetFormID() };
            const auto recordMade = scene.zeroUidCraftedKey.IsValid();
            const auto expectedCurrency = scene.originalCurrency + kDualWieldCurrencyGrant - (recordMade ? 1 : 0);
            const auto inventory = InspectDualWieldInventory(player, dagger);
            // 제작한 개체는 보존하고, 예전 로직이 대신 고를 수 있는 일반 개체의 UID만 뗀다.
            const bool alternativeInBag = recordMade && inventory.hands[0].key == scene.zeroUidCraftedKey;
            auto* alternate = alternativeInBag ? inventory.unwornSingle : inventory.wornExtras[0];
            if (!alternate && (!alternativeInBag || inventory.plainStack == 0)) {
                CheckGearDualWield(player, false, "거절 시험의 미기록 대체 후보를 찾지 못했습니다.", expectedCurrency);
                return;
            }
            if (const auto* uid = alternate ? alternate->GetByType<RE::ExtraUniqueID>() : nullptr;
                uid && ItemTracker::FindGen1ByKey({ uid->baseID, uid->uniqueID }, daggerId)) {
                CheckGearDualWield(player, false, "거절 시험의 대체 후보에 이미 세대 1 기록이 있습니다.", expectedCurrency);
                return;
            }
            if (alternate && (!StripDualWieldUid(*alternate) || alternate->HasType<RE::ExtraUniqueID>())) {
                WarnDualWieldUid(player, "거절 시험의 미기록 대체 후보에서 UID 0을 유지하지 못했습니다", expectedCurrency);
                return;
            }
            const auto otherHands = InspectDualWieldInventory(player, scene.otherWeapon).hands;
            const auto otherWeaponCount = player.GetItemCount(scene.otherWeapon);
            const auto before = InspectDualWieldInventory(player, dagger);
            const bool uidRestored = alternativeInBag ? before.unwornSingle == alternate && before.unwornUid.has_value() :
                before.wornExtras[0] == alternate && before.hands[0].hasUniqueId;
            if (uidRestored) {
                WarnDualWieldUid(player, "거절 명령을 보내기 전에 대체 후보에 UID가 다시 붙었습니다", expectedCurrency);
                return;
            }
            const bool alternateReady = alternativeInBag ? before.plainStack == 1 || (before.unwornSingle && !before.unwornUid) :
                before.hands[0].equipped && !before.hands[0].hasUniqueId;
            if (!alternateReady) {
                CheckGearDualWield(player, false, "거절 시험의 미기록 대체 후보가 장비 또는 가방에서 사라졌습니다.", expectedCurrency);
                return;
            }
            // UI 시험 진입점은 토스트 내용을 반환하지 않으므로 동일 인자의 미리 보기에서 사유를 읽는다.
            const auto rejected = CraftingRuntime::ApplyGen1CurrencyToItem(kDualWieldCurrency, daggerId, 0,
                Core::UntrackedCraftingPool::Worn, true, Core::EquipSlot::OffHand);
            const bool sent = SendDualWieldCurrency({ daggerId, 0, Core::EquipSlot::OffHand }, false);
            const auto after = InspectDualWieldInventory(player, dagger);
            CheckGearDualWield(player, sent && !rejected.ok && rejected.message.find("고른 손") != std::string::npos &&
                player.GetItemCount(scene.currency) == expectedCurrency && DualWieldEquippedForms(player) == mixedHands &&
                InspectDualWieldInventory(player, scene.otherWeapon).hands == otherHands && player.GetItemCount(scene.otherWeapon) == otherWeaponCount &&
                after.hands == before.hands && after.total == 2 && after.bagPlain == before.bagPlain &&
                after.plainStack == before.plainStack && after.unwornUid == before.unwornUid &&
                ItemTracker::FindGen1ByKey(scene.zeroUidCraftedKey, daggerId) == scene.zeroUidCraftedRecord &&
                CountDualWieldRecords(player, daggerId) == scene.originalDaggerRecords + (recordMade ? 1 : 0),
                "다른 무기가 왼손에 있을 때 보조 칸 요청을 거절하고 화폐와 장비를 보존하는지 확인. " + rejected.message, expectedCurrency);
        }

        void EnterDualWieldStep(DualWieldStep step)
        {
            auto& scene = g_gearDualWieldScene;
            scene.step = step;
            scene.since = Clock::now();
            scene.frame = MainUpdateHook::EngineFrameCount();
        }

        void RestoreDualWieldBaseline()
        {
            while (g_gearDualWieldChecked + 1 < kGearDualWieldChecks.size()) {
                Check(kGearDualWieldChecks[g_gearDualWieldChecked++], false, "앞선 실패로 건너뛰었습니다.");
            }
            EnterDualWieldStep(DualWieldStep::Restore);
            BeginWeaponProbeLoad(WeaponProbeStep::LoadInput);
        }

        bool EquipUnwornDualWieldDagger(RE::PlayerCharacter& player, RE::ActorEquipManager& equipMgr,
            const DualWieldInventory& inv, const RE::BGSEquipSlot* slot)
        {
            auto* extra = inv.unwornSingle;
            if (!extra && inv.entry && inv.plainStack > 0) {
                // 일반 스택 한 개를 실제 인벤토리 엔트리에 단독 extraList로 표시한다.
                // RemovePlainItem과 같은 방식으로 따로 지정하되 UID는 붙이지 않는다.
                std::unique_ptr<RE::ExtraDataList, decltype(&UniqueIdUtil::DestroyGameExtraDataList)> single(
                    UniqueIdUtil::CreateGameExtraDataList(), UniqueIdUtil::DestroyGameExtraDataList);
                if (!single) return false;
                inv.entry->AddExtraList(single.get());
                extra = single.release();
            }
            if (!extra) return false;
            equipMgr.EquipObject(&player, g_gearDualWieldScene.dagger, extra, 1, slot, false, true, false, true);
            return true;
        }

        void StartGearDualWieldScene(RE::PlayerCharacter& player, RE::ActorEquipManager* equipMgr)
        {
            auto& scene = g_gearDualWieldScene;
            for (const auto id : { kIronDaggerId, kSteelDaggerId }) {
                auto* candidate = RE::TESForm::LookupByID<RE::TESObjectWEAP>(id);
                if (candidate && player.GetItemCount(candidate) == 0) {
                    scene.dagger = candidate;
                    break;
                }
            }
            scene.otherWeapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(kIronSwordId);
            const auto currencyId = Core::Gen1CurrencyLocalFormId(kDualWieldCurrency);
            scene.currency = currencyId ? FormIds::Lookup<RE::TESObjectMISC>(*currencyId) : nullptr;
            scene.rightSlot = RE::TESForm::LookupByID<RE::BGSEquipSlot>(kRightHandSlotId);
            scene.leftSlot = RE::TESForm::LookupByID<RE::BGSEquipSlot>(kLeftHandSlotId);
            const auto content = SaveLoad::GetContentGeneration();
            scene.originalCurrency = scene.currency ? player.GetItemCount(scene.currency) : 0;
            if (!scene.dagger || !scene.otherWeapon || !scene.currency || !equipMgr || !scene.rightSlot || !scene.leftSlot || !content) {
                FinishAndScheduleQuit("장비 화폐 쌍수 시험 준비 실패. 가방에 없는 철 또는 강철 단검과 시험 폼이 필요합니다. " +
                    DescribeGearDualWieldState(player, scene.originalCurrency));
                return;
            }
            scene.buildId = content->buildId;
            scene.originalHands = DualWieldEquippedForms(player);
            scene.originalOtherWeapon = player.GetItemCount(scene.otherWeapon);
            scene.originalDaggerRecords = CountDualWieldRecords(player, scene.dagger->GetFormID());
            LogInfo(std::format("gear-dualwield: 단검 {:08X}, 교체 무기 {:08X}, 진화의 오브 {:08X}.",
                scene.dagger->GetFormID(), scene.otherWeapon->GetFormID(), scene.currency->GetFormID()));

            EnterDualWieldStep(DualWieldStep::EmptyHands);
            player.AddObjectToContainer(scene.currency, nullptr, kDualWieldCurrencyGrant, nullptr);
            UnequipPlayerHandsForGate(&player, equipMgr);
            // 장비 스냅숏에 없는 주문과 횃불도 각 손에서 내린다.
            for (const bool left : { false, true }) {
                auto* form = player.GetEquippedObject(left);
                if (!form) continue;
                if (auto* spell = form->As<RE::SpellItem>()) {
                    player.DeselectSpell(spell);
                } else if (auto* object = form->As<RE::TESBoundObject>()) {
                    equipMgr->UnequipObject(&player, object, nullptr, 1, left ? scene.leftSlot : scene.rightSlot,
                        false, true, false, true);
                }
            }
        }

        void RunGearDualWieldScene(RE::PlayerCharacter& player, bool ready)
        {
            using Step = DualWieldStep;
            auto& scene = g_gearDualWieldScene;
            if (scene.step == Step::ReloadForZeroUid || scene.step == Step::Restore) {
                if (!ready) return;
                const bool restored = DualWieldEquippedForms(player) == scene.originalHands && player.GetItemCount(scene.dagger) == 0 &&
                    player.GetItemCount(scene.currency) == scene.originalCurrency && player.GetItemCount(scene.otherWeapon) == scene.originalOtherWeapon &&
                    CountDualWieldRecords(player, scene.dagger->GetFormID()) == scene.originalDaggerRecords;
                if (scene.step == Step::ReloadForZeroUid) {
                    if (!restored) {
                        CheckGearDualWield(player, false, "UID 0 시험 전에 입력 세이브의 인벤토리·기록·착용 상태를 되찾지 못했습니다.",
                            scene.originalCurrency);
                        RestoreDualWieldBaseline();
                        return;
                    }
                    // 첫 시험의 제작품에 손대지 않고 같은 세이브에서 새 시험용 단검을 준비한다.
                    scene = {};
                    scene.zeroUidTrial = true;
                    return;
                }
                CheckGearDualWield(player, restored, std::format("입력 세이브를 다시 불러와 시험 물품·기록 제거와 양손 장비 원복을 확인. "
                    "기대 오른손 {:08X}, 왼손 {:08X}.", scene.originalHands[0], scene.originalHands[1]), scene.originalCurrency);
                g_session.completedNormally = restored && g_failCount == 0;
                FinishAndScheduleQuit("장비 화폐 쌍수 시험 종료.");
                return;
            }

            auto* equipMgr = RE::ActorEquipManager::GetSingleton();
            const auto expectedCurrency = scene.originalCurrency + kDualWieldCurrencyGrant - (scene.zeroUidCraftedKey.IsValid() ? 1 : 0);
            const auto failAndRestore = [&](const std::string& reason) {
                if (g_gearDualWieldChecked + 1 < kGearDualWieldChecks.size()) {
                    CheckGearDualWield(player, false, reason, expectedCurrency);
                }
                RestoreDualWieldBaseline();
            };

            try {
                if (scene.step == Step::Start) {
                    if (ready) StartGearDualWieldScene(player, equipMgr);
                    return;
                }
                const auto elapsed = Clock::now() - scene.since;
                if (!equipMgr || elapsed >= kDualWieldSettleTimeout) {
                    failAndRestore(std::format("장착 준비 실패 ({}ms, {}프레임, 플레이어 준비 {}, 장착 관리자 {}).",
                        std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count(),
                        MainUpdateHook::EngineFrameCount() - scene.frame, ready, equipMgr != nullptr));
                    return;
                }
                if (!ready || MainUpdateHook::EngineFrameCount() <= scene.frame) return;

                const auto daggerId = scene.dagger->GetFormID();
                const auto forms = DualWieldEquippedForms(player);
                const auto inv = InspectDualWieldInventory(player, scene.dagger);
                const auto rightOnly = std::array<RE::FormID, 2>{ daggerId, 0 };
                const bool rightReady = forms == rightOnly && inv.hands[0].equipped && !inv.hands[1].equipped;

                switch (scene.step) {
                case Step::EmptyHands:
                    if (forms != std::array<RE::FormID, 2>{} || player.GetItemCount(scene.currency) != expectedCurrency) break;
                    player.AddObjectToContainer(scene.dagger, nullptr, 1, nullptr);
                    equipMgr->EquipObject(&player, scene.dagger, nullptr, 1, scene.rightSlot, false, true, false, true);
                    EnterDualWieldStep(Step::RightHand);
                    break;
                case Step::RightHand:
                    if (!rightReady || inv.total != 1) break;
                    player.AddObjectToContainer(scene.dagger, nullptr, 1, nullptr);
                    EnterDualWieldStep(Step::SecondDagger);
                    break;
                case Step::SecondDagger:
                    if (rightReady && inv.total == 2 && EquipUnwornDualWieldDagger(player, *equipMgr, inv, scene.leftSlot)) {
                        EnterDualWieldStep(Step::BothHands);
                    }
                    break;
                case Step::BothHands:
                    if (forms == std::array{ daggerId, daggerId } && inv.total == 2 &&
                        std::ranges::all_of(inv.hands, &DualWieldHandItem::equipped) && player.GetItemCount(scene.currency) == expectedCurrency) {
                        const bool bothHaveIds = inv.hands[0].hasUniqueId && inv.hands[1].hasUniqueId;
                        const bool usableIds = std::ranges::all_of(inv.hands, [&](const auto& hand) {
                            return !hand.hasUniqueId || (hand.key.IsValid() && hand.key.ownerFormId == player.GetFormID());
                        });
                        if (!usableIds || (bothHaveIds && inv.hands[0].key == inv.hands[1].key) ||
                            (!bothHaveIds && elapsed < std::chrono::milliseconds(250))) break;
                        if (std::ranges::any_of(inv.hands, [&](const auto& hand) {
                                return ItemTracker::FindGen1ByKey(hand.key, daggerId).has_value();
                            }) || CountDualWieldRecords(player, daggerId) != scene.originalDaggerRecords) break;

                        if (!scene.zeroUidTrial) {
                            if (CheckDualWieldPanelCurrency(player, inv.hands)) {
                                EnterDualWieldStep(Step::ReloadForZeroUid);
                                BeginWeaponProbeLoad(WeaponProbeStep::LoadInput);
                            } else {
                                RestoreDualWieldBaseline();
                            }
                            break;
                        }
                        if (!CheckDualWieldZeroUidTarget(player, inv)) {
                            RestoreDualWieldBaseline();
                            break;
                        }
                        EnterDualWieldStep(Step::OtherWeapon);
                        player.AddObjectToContainer(scene.otherWeapon, nullptr, 1, nullptr);
                        equipMgr->EquipObject(&player, scene.otherWeapon, nullptr, 1, scene.leftSlot, false, true, false, true);
                    } else if (!scene.retriedRightHand && elapsed >= std::chrono::milliseconds(250) &&
                        forms == std::array<RE::FormID, 2>{ 0, daggerId } && inv.hands[1].equipped && inv.total == 2) {
                        const auto beforeRetry = DescribeGearDualWieldState(player, expectedCurrency);
                        if (EquipUnwornDualWieldDagger(player, *equipMgr, inv, scene.rightSlot)) {
                            LogInfo("gear-dualwield: 왼손에만 장착되어 가방 개체를 오른손에 다시 장착합니다. " + beforeRetry);
                            scene.retriedRightHand = true;
                            EnterDualWieldStep(Step::BothHands);
                        }
                    }
                    break;
                case Step::OtherWeapon:
                    if (forms == std::array{ daggerId, scene.otherWeapon->GetFormID() } && inv.total == 2 &&
                        inv.hands[0].equipped && !inv.hands[1].equipped) {
                        CheckDualWieldRejection(player);
                        RestoreDualWieldBaseline();
                    }
                    break;
                case Step::Start:
                case Step::ReloadForZeroUid:
                case Step::Restore:
                    break;
                }
            } catch (const std::exception& e) {
                const auto reason = std::format("장비 화폐 쌍수 시험 예외: {}", e.what());
                if (scene.step == Step::Start) FinishAndScheduleQuit(reason);
                else failAndRestore(reason);
            } catch (...) {
                const auto reason = "장비 화폐 쌍수 시험에서 예상 밖의 예외가 발생했습니다.";
                if (scene.step == Step::Start) FinishAndScheduleQuit(reason);
                else failAndRestore(reason);
            }
        }
