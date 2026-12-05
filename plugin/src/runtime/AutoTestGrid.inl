// Runs in a protected AutoTest session after the input save's engine initialisation.
void RunGridScenes(RE::PlayerCharacter* player)
{
    using namespace GridInvAPI;
    static unsigned rebuilds;
    static std::uint32_t partner;
    rebuilds = 0;
    partner = kPartnerNone;
    HostServices host{sizeof(HostServices), kABIVersion, []{++rebuilds;}, []{return true;},
        [](unsigned){return 1u;}, []{return partner;}, []{return 0u;}};
    GridProvider::Session session(true);
    const auto api = session.Provider();
    auto* dagger = RE::TESForm::LookupByID<RE::TESBoundObject>(kIronDaggerId);
    auto* sword = RE::TESForm::LookupByID<RE::TESBoundObject>(kIronSwordId);
    auto misc = [](std::optional<std::uint32_t> local) {
        return local ? FormIds::Lookup<RE::TESObjectMISC>(*local) : nullptr;
    };
    auto* wisdom = misc(Core::Gen1CurrencyLocalFormId("currency.Wisdom"));
    auto* regal = misc(Core::Gen1CurrencyLocalFormId("currency.Regal"));
    auto* transmute = misc(Core::Gen1CurrencyLocalFormId("currency.Transmutation"));
    auto* token = misc(FormIds::SealedTokenLocalFormId(1, Core::ItemRarity::Magic, Core::TokenSlotGroup::OneHandWeapon));
    auto* spark = misc(Core::GemForms::ActiveForm(1, "gem.Spark"));
    auto* support = misc(Core::GemForms::ActiveForm(1, "sup.Fork"));
    auto* jewel = misc(Core::Gen1JewelLocalFormId("base.Ruby"));
    const auto* pack = EquipmentSync::Gen1Items();
    if (!player || !dagger || !sword || !token || !wisdom || !regal || !transmute || !support || !spark || !jewel || !pack) return;

    auto key = [&](RE::TESBoundObject* obj, std::uint16_t uid = 0) -> ItemKey {
        return {player->GetFormID(), obj->GetFormID(), uid};
    };
    const auto before = SaveLoad::GetStateCopy();
    std::map<RE::TESBoundObject*, int> counts;
    for (RE::TESBoundObject* obj : std::array<RE::TESBoundObject*, 9>{wisdom, regal, transmute, token, support, spark, dagger, sword, jewel})
        counts[obj] = player->GetItemCount(obj);
    std::vector<std::pair<Core::InventoryItemKey, RE::FormID>> created;
    created.reserve(4);
    std::optional<Core::InventoryItemKey> gemKey;
    std::optional<Core::InventoryItemKey> returnedSupport;
    std::optional<std::uint64_t> supportInstance;
    Core::InventoryItemKey gearKey;
    bool merchantBlocked = false;
    auto cleanup = SKSE::stl::scope_exit([&] {
        bool clean = true;
        if (gemKey) {
            auto next = SaveLoad::GetStateCopy().nextGemInstanceId;
            clean = GemInventory::TakeGemFromPlayerInventory(player, *gemKey, "gem.Spark", 0, next).has_value();
        }
        if (returnedSupport) {
            auto next = SaveLoad::GetStateCopy().nextGemInstanceId;
            clean &= GemInventory::TakeGemFromPlayerInventory(player, *returnedSupport, "sup.Fork", 0, next).has_value();
        }
        for (const auto& [itemKey, base] : created) {
            auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(base);
            auto* xl = obj ? ItemTracker::FindExtraListByKey(player, obj, itemKey) : nullptr;
            if (!xl) { clean = false; continue; }
            const auto count = player->GetItemCount(obj);
            player->RemoveItem(obj, 1, RE::ITEM_REMOVE_REASON::kRemove, xl, nullptr);
            if (player->GetItemCount(obj) != count - 1) { clean = false; continue; }
            ItemTracker::RemoveByKey(itemKey);
        }
        for (const auto& [obj, original] : counts) {
            const int surplus = player->GetItemCount(obj) - original;
            if (surplus > 0) UniqueIdUtil::RemovePlainItem(player, obj, surplus);
            if (surplus < 0) player->AddObjectToContainer(obj, nullptr, -surplus, nullptr);
            clean &= player->GetItemCount(obj) == original;
        }
        if (clean) {
            const auto gemEntries = GemInventory::TakeSnapshotForSave();
            clean = std::ranges::none_of(gemEntries, [&](const auto& entry) {
                return entry.gem.instanceId == before.nextGemInstanceId || entry.gem.instanceId == supportInstance;
            });
        }
        if (clean) SaveLoad::UpdateState([&](auto& st){ st.nextGemInstanceId = before.nextGemInstanceId; });
        EquipmentSync::MarkDirty();
        if (gridChecked + 1 == gridChecks.size()) {
            Check(gridChecks[gridChecked++], clean && merchantBlocked,
                std::format("상인 차단 {}, 시험 수량·추적 장부 복원 {}", merchantBlocked, clean));
        }
    });

    auto category = EquipmentSync::ClassifyGen1Equipment(dagger);
    if (!category) return;
    std::mt19937_64 rng(420);
    auto gear = Core::IdentifyGen1Item(*pack, category->family, category->defence, before.exileLevel, Core::Gen1Rarity::Magic, rng);
    if (!gear) return;
    gearKey = ItemTracker::AddObjectWithTrackedUniqueId(player, dagger, UniqueIdUtil::CreateGameExtraDataList(),
        nullptr, ItemTracker::UntrackedAddPolicy::RemoveAgain, nullptr, true);
    if (gearKey.IsValid()) created.emplace_back(gearKey, dagger->GetFormID());
    if (!gearKey.IsValid() || !ItemTracker::UpsertGen1(gearKey, dagger->GetFormID(), *gear, false, true)) return;

    Core::GemInstance gem;
    gem.instanceId = before.nextGemInstanceId;
    gem.gemId = "gem.Spark";
    gem.socketCount = Core::GemTransaction::DefaultStarterSockets(1);
    SaveLoad::UpdateState([](auto& s){ ++s.nextGemInstanceId; });
    gemKey = GemInventory::ReturnGemToPlayerInventory(player, gem);
    if (!gemKey) return;
    for (auto* obj : {regal, transmute, token, jewel, support}) player->AddObjectToContainer(obj, nullptr, 1, nullptr);
    player->AddObjectToContainer(wisdom, nullptr, 2, nullptr);
    player->AddObjectToContainer(sword, nullptr, 1, nullptr);
    const auto target = key(dagger, gearKey.uniqueId);
    const auto bagGem = key(spark, gemKey->uniqueId);
    session.Update(host, true);
    std::array<TooltipLine, kMaxTooltipLines> lines{};
    const auto lineCount = api.GetTooltipLines(api.self, &target, lines.data(), kMaxTooltipLines);
    auto has = [&](std::string_view word) {
        return std::ranges::any_of(std::span(lines).first(lineCount), [&](const auto& l){ return std::string_view(l.text).contains(word); });
    };
    const bool trackedTooltip = lineCount && has("매직") && has("요구치") && (has("접두") || has("접미"));
    const auto wisdomKey = key(wisdom);
    const auto plainLines = api.GetTooltipLines(api.self, &wisdomKey, lines.data(), kMaxTooltipLines);
    Check(gridChecks[gridChecked++], trackedTooltip && plainLines > 1,
        std::format("추적 장비 {}줄, 일반 주문서 {}줄", lineCount, plainLines));
    Overlay overlay{};
    const bool got = api.GetOverlay(api.self, &bagGem, &overlay);
    Check(gridChecks[gridChecked++], got && overlay.count == gem.socketCount && overlay.badges[0].state == kBadgeEmpty,
        std::format("가방 젬 배지 {}칸", overlay.count));

    auto drop = [&](RE::TESBoundObject* source, ItemKey dst, int badge, CraftActionResult& result) {
        DropQuery q{dst, key(source), 1, badge, 0};
        const auto stock = player->GetItemCount(source);
        const auto prev = rebuilds;
        const auto hover = api.OfferDrop(api.self, &q);
        q.commit = 1;
        const auto queued = api.OfferDrop(api.self, &q);
        const bool deferred = player->GetItemCount(source) == stock;
        session.Update(host, false, &result);
        if (result.resultKey.IsValid() && result.resultKey != gearKey)
            created.emplace_back(result.resultKey, result.resultBaseFormId);
        return hover == kDropAccept && queued == kDropAccept && deferred && result.ok && rebuilds > prev &&
            player->GetItemCount(source) == stock - 1;
    };
    partner = kPartnerMerchant;
    session.Update(host, false);
    DropQuery barter{target, key(regal), 1, -1, 1};
    merchantBlocked = api.OfferDrop(api.self, &barter) == kDropBlocked;
    partner = kPartnerNone;
    session.Update(host, false);

    const auto regalStock = player->GetItemCount(regal);
    const auto queued = api.OfferDrop(api.self, &barter);
    DropQuery second{key(token), key(wisdom), 1, -1, 0};
    const auto hover = api.OfferDrop(api.self, &second);
    second.commit = 1;
    const auto commit = api.OfferDrop(api.self, &second);
    Check(gridChecks[gridChecked++], queued == kDropAccept && hover == kDropBlocked && commit == kDropBlocked,
        std::format("첫 요청 {}, 대기 중 호버 {}, 둘째 요청 {}", queued, hover, commit));
    CraftActionResult cancelled;
    session.Update(host, true, &cancelled);
    Check(gridChecks[gridChecked++], queued == kDropAccept && !cancelled.ok && !cancelled.message.empty() &&
        player->GetItemCount(regal) == regalStock,
        std::format("변경 표시 뒤 화폐 수량 유지 {}, {}", player->GetItemCount(regal) == regalStock, cancelled.message));

    auto replacement = *gear;
    ++replacement.itemLevel;
    const auto identityQueued = api.OfferDrop(api.self, &barter);
    const bool replaced = ItemTracker::UpsertGen1(gearKey, target.base, replacement, false, false);
    cancelled = {};
    session.Update(host, false, &cancelled);
    const auto stillReplacement = ItemTracker::FindGen1ByKey(gearKey, target.base);
    Check(gridChecks[gridChecked++], identityQueued == kDropAccept && replaced && stillReplacement == replacement &&
        !cancelled.ok && !cancelled.message.empty() && player->GetItemCount(regal) == regalStock,
        std::format("동일 키 기록 교체 {}, {}", replaced, cancelled.message));

    CraftActionResult crafted;
    const bool spent = drop(regal, target, -1, crafted);
    const auto rare = ItemTracker::FindGen1ByKey(gearKey, target.base);
    Check(gridChecks[gridChecked++], spent && rare && rare->rarity == Core::Gen1Rarity::Rare,
        std::format("제왕의 오브 1개 차감 {}, 희귀 장비 {}", spent, rare && rare->rarity == Core::Gen1Rarity::Rare));
    const auto tokenCount = player->GetItemCount(token);
    CraftActionResult identifiedToken;
    const bool identified = drop(wisdom, key(token), -1, identifiedToken);
    const bool tokenRecord = ItemTracker::FindGen1ByKey(identifiedToken.resultKey, identifiedToken.resultBaseFormId).has_value();
    Check(gridChecks[gridChecked++], identified && player->GetItemCount(token) == tokenCount-1 && tokenRecord,
        std::format("주문서·토큰 소모 {}, 생성 장비 기록 {}", identified, tokenRecord));

    CraftActionResult identifiedJewel;
    const bool jewelSpent = drop(wisdom, key(jewel), -1, identifiedJewel);
    const auto jewelRecord = ItemTracker::FindGen1ByKey(identifiedJewel.resultKey, jewel->GetFormID());
    Check(gridChecks[gridChecked++], jewelSpent && jewelRecord && jewelRecord->itemClass == Core::Gen1ItemClass::Jewel,
        std::format("주문서 차감 {}, 생성 주얼 기록 {}", jewelSpent, jewelRecord.has_value()));

    CraftActionResult craftedPlain;
    const bool plainSpent = drop(transmute, key(sword), -1, craftedPlain);
    const auto plainRecord = ItemTracker::FindGen1ByKey(craftedPlain.resultKey, sword->GetFormID());
    Check(gridChecks[gridChecked++], plainSpent && plainRecord && plainRecord->rarity == Core::Gen1Rarity::Magic,
        std::format("일반 철 검에 화폐 차감 {}, 새 기록 {}", plainSpent, plainRecord.has_value()));

    supportInstance = SaveLoad::GetStateCopy().nextGemInstanceId;
    CraftActionResult socketResult;
    const bool socketed = drop(support, bagGem, gem.socketCount - 1, socketResult);
    if (!socketed) returnedSupport = GemInventory::FindPlayerTrackedKeyByInstanceId(player, *supportInstance);
    const auto updated = GemInventory::PeekPlayerTrackedGem(player, *gemKey);
    overlay = {};
    const bool icon = api.GetOverlay(api.self, &bagGem, &overlay) && overlay.count == gem.socketCount &&
        overlay.badges[0].state == kBadgeFilled &&
        overlay.badges[0].iconId == support->GetFormID();
    Check(gridChecks[gridChecked++], socketed && updated && updated->socketedGems.size() == 1 &&
        updated->socketedGems[0].gemId == "sup.Fork" && icon,
        std::format("보조 젬 1개 차감 {}, 배지 {}개 · 상태 {} · iconId {:08X} · 기대 폼 {:08X}, 장부 소켓 보조 젬 {}개",
            socketed, overlay.count, overlay.badges[0].state, overlay.badges[0].iconId, support->GetFormID(),
            updated ? updated->socketedGems.size() : 0));
}
