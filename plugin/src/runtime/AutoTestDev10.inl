// AutoTest.cpp의 주 갱신 스레드에서만 호출한다. 패널이 보내는 명령과 실제 활 발사를 차례로 일으키고 결과를 관찰한다.

void ObserveDev10Starter(bool linked)
{
    auto& run = g_newGame;
    auto& trial = run.trial;
    if (!run.trialError.empty()) return;
    const auto state = SaveLoad::GetStateCopy();
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || run.step != NewGameStep::WaitGrant || !UiBridge::IsPanelOpen() ||
        !run.preOpenChecked || state.starterInstances.empty()) {
        run.trialError = "시험할 패널 밖에서 시작 젬이 변경되었습니다.";
        return;
    }
    const auto instance = state.starterInstances.back();
    const auto key = GemInventory::FindPlayerTrackedKeyByInstanceId(player, instance);
    const auto gem = key ? GemInventory::PeekPlayerTrackedGem(player, *key) : std::nullopt;
    if ((linked && key) || !trial.Observe(state, linked, gem ? &*gem : nullptr)) {
        run.trialError = std::format("시작 젬의 순서·레벨·실물·활 연결 불일치 (단계={}, 레벨={}, 개체={}, 연결={}).",
            static_cast<int>(trial.step), state.exileLevel, instance, linked);
        return;
    }
    const auto detail = std::format("유배자 Lv{}, {} 개체={}, 가방={}, 활 칸={}, 연결={}.",
        state.exileLevel, state.starterGrantedIds.back(), instance, gem.has_value(), trial.slot, trial.binding);
    if (!linked) {
        LogInfo(detail);
    } else if (trial.step == Dev10Trial::Step::SecondClaim) {
        CheckNewGame(NewGameCheck::FirstBowSupport, true, detail);
    } else {
        trial.previousShot = BowCombatRuntime::LatestReport(trial.binding).shotId;
        CheckNewGame(NewGameCheck::SecondBowSupport, true, detail);
    }
}

bool Dev10PanelRestored() try
{
    const auto panel = json::parse(UiBridge::BuildPanelJsonForTestOnMainThread());
    const auto& starter = panel.at("starter");
    const auto& received = starter.at("received");
    if (starter.at("next") != 0 || !starter.at("options").empty() ||
        !starter.at("links").empty() || received.size() != 2) return false;
    for (std::size_t i = 0; i < received.size(); ++i) {
        if (received[i].at("id") != g_newGame.trial.ids[i] || received[i].at("inBag") != false) return false;
    }
    return true;
}
catch (const json::exception& ex) {
    LogInfo(std::format("dev10: 복원된 패널의 시작 젬 응답을 읽을 수 없습니다. {}", ex.what()));
    return false;
}

bool Dev10NoLooseCopies(RE::PlayerCharacter* player)
{
    for (auto instance : g_newGame.trial.instances)
        if (GemInventory::FindPlayerTrackedKeyByInstanceId(player, instance)) return false;
    return true;
}

// 시작 젬 화면의 버튼과 같은 명령으로 보조 젬을 가방에 받고 활 발사에 연결한다. 패널 화면은 처음 열 때 불러오므로 열릴 때까지 다시 부른다.
void TakeDev10Starter(std::string_view gemId) try
{
    using Step = Dev10Trial::Step;
    static std::uint64_t request = 1000;  // 패널 화면이 1부터 세는 번호와 겹치지 않게
    if (!UiBridge::TryOpenPanelOnMainThread("skills")) return;
    for (const bool link : { false, true }) {
        const auto step = g_newGame.trial.step;
        if (link != (step == Step::FirstLink || step == Step::SecondLink)) continue;
        const auto panel = json::parse(UiBridge::BuildPanelJsonForTestOnMainThread());
        const auto& choices = panel.at("starter").at(link ? "links" : "options");
        const auto choice = std::ranges::find_if(choices, [&](const json& option) {
            return option.at("id").get_ref<const std::string&>() == gemId && option.at("binding").get_ref<const std::string&>() == "attack:Bow";
        });
        if (choice == choices.end()) {
            LogInfo(std::format("dev10: 패널에 {}의 활 {} 선택이 없습니다. {}", gemId, link ? "연결" : "받기", choices.dump()));
            break;
        }
        json command{ { "op", link ? "linkStarter" : "claimStarter" }, { "reqId", ++request }, { "revision", choice->at("revision") },
            { "buildId", SaveLoad::GetContentGeneration().value().buildId }, { "uiProtocol", Core::UiBuildCheck::kUiProtocolVersion } };
        if (link) {
            command["ownerFormId"] = choice->at("ownerFormId");
            command["uniqueId"] = choice->at("uniqueId");
        }
        std::pair<bool, std::string> result;
        UiBridge::ExecuteCommandForTestOnMainThread(command.dump(), result);
        LogInfo(std::format("dev10: {} {} = {} ({}).", gemId, link ? "연결" : "받기", result.first, result.second));
        if (!result.first) break;
    }
    UiBridge::ClosePanelOnMainThread();
}
catch (const json::exception& ex) {
    UiBridge::ClosePanelOnMainThread();
    g_newGame.trialError = std::format("패널의 시작 젬 자료를 읽을 수 없습니다. {}", ex.what());
}

std::vector<MeleeProbeAction> BuildDev10Actions()
{
    using K = MeleeProbeAction::Kind;
    using Step = Dev10Trial::Step;
    std::vector<MeleeProbeAction> list;
    const auto custom = [&](std::function<void(RE::PlayerCharacter*)> fn, std::function<bool()> skipIf = {}) {
        list.push_back({ .kind = K::Custom, .run = std::move(fn), .skipIf = std::move(skipIf) });
    };
    const auto wait = [&](float sec, std::function<bool()> skipIf = {}) {
        list.push_back({ .kind = K::Wait, .value = sec, .skipIf = std::move(skipIf) });
    };
    const auto past = [](Step step) { return [step] { return g_newGame.trial.step > step; }; };
    const auto take = [&](const char* gemId, Step linked) {
        for (int i = 0; i < 10; ++i) {
            custom([gemId](RE::PlayerCharacter*) { TakeDev10Starter(gemId); }, past(linked));
            wait(2.0f, past(linked));
        }
        custom([gemId](RE::PlayerCharacter*) {
            g_newGame.trialError = std::format("{}을 패널에서 받아 활에 연결하지 못했습니다.", gemId);
        }, past(linked));
    };
    list.push_back({ .kind = K::EquipRight, .form = kBowWeapon });
    wait(1.0f);
    custom([](RE::PlayerCharacter* player) {
        g_melee.tempWeapons.clear();  // 실제 회차의 저장처럼 활을 든 채로 저장한다.
        auto* ammo = RE::TESForm::LookupByID<RE::TESAmmo>(kBowAmmo);
        auto* equip = RE::ActorEquipManager::GetSingleton();
        if (!ammo || !equip) return;
        player->AddObjectToContainer(ammo, nullptr, 20, nullptr);
        equip->EquipObject(player, ammo, nullptr, 20, nullptr, false, true, false, true);
    });
    list.push_back({ .kind = K::Draw });
    wait(2.5f);
    take("sup.Multishot1", Step::FirstLink);
    custom([](RE::PlayerCharacter*) {
        // 처치로 얻는 경험치와 같은 계산으로 한 레벨만 올린다.
        SaveLoad::UpdateState([](PersistentState& state) {
            (void)Core::KillTracker::ApplyExileXp(state.exileLevel, state.exileXp, state.unallocatedPassivePoints,
                Core::KillTracker::RequiredXpForNextExileLevel(state.exileLevel, *g_config), *g_config);
        });
        SaveLoad::SyncStateToStatEngine();
    });
    wait(1.0f);
    take("sup.Pierce1", Step::SecondLink);
    wait(1.0f);
    for (int i = 0; i < 5; ++i) {
        custom([](RE::PlayerCharacter* player) {
            if (const auto target = g_melee.targets.empty() ? RE::NiPointer<RE::Actor>{} : g_melee.targets.front().get()) {
                AimPlayerAtPoint(player, SpellsActorCenter(target.get()));
            }
        }, past(Step::Shoot));
        list.push_back({ .kind = K::Hold, .value = 2.2f, .right = true, .skipIf = past(Step::Shoot) });
        wait(4.0f, past(Step::Shoot));
    }
    custom([](RE::PlayerCharacter*) {
        const auto shot = BowCombatRuntime::LatestReport(g_newGame.trial.binding);
        g_newGame.trialError = std::format("활을 다섯 번 쏘았지만 추가 화살과 관통을 확인하지 못했습니다(마지막 발사 {}).", shot.shotId);
    }, past(Step::Shoot));
    return list;
}

void TickDev10Play(RE::PlayerCharacter* player, bool canSave)
{
    auto& run = g_newGame;
    auto& trial = run.trial;
    using Step = Dev10Trial::Step;
    if (!run.preOpenChecked) {
        const auto init = SaveLoad::GetLastPostLoadInitDiagnostics();
        if (!init.sequence || !init.isNewGame) return;
        const auto state = SaveLoad::GetStateCopy();
        const bool empty = !init.afterCleanup && !init.starterGrantedCount && !init.starterDeferredToPanel &&
            !SaveLoad::IsStarterGrantPendingForPanel() && state.starterGrantedIds.empty() &&
            state.starterInstances.empty() && state.tree.generation == 1 && state.exileLevel == 1 &&
            Core::NextStarterChoice(state) == 1 && BowShotRuntime::HooksInstalled();
        CheckNewGame(NewGameCheck::NoBulkGrant, empty, std::format(
            "Lv{}, 지급={}, 일괄 대기={}, STRT={}, 활 훅={}.", state.exileLevel, init.starterGrantedCount,
            init.starterDeferredToPanel, state.starterInstances.size(), BowShotRuntime::HooksInstalled()));
        if (!empty) {
            run.trialError = "새 게임의 시작 상태 또는 활 훅을 확인할 수 없습니다.";
            return;
        }
        run.preOpenChecked = true;
    }
    if (trial.step == Step::FirstClaim || trial.step == Step::FirstLink || trial.step == Step::SecondClaim ||
        trial.step == Step::SecondLink) {
        const auto stats = g_statEngine->GetSnapshot();
        const bool first = trial.step == Step::FirstClaim || trial.step == Step::FirstLink;
        if (stats && stats->exileLevel > (first ? 1u : 2u)) {
            run.trialError = "시작 젬 수령과 활 연결을 마치기 전에 다음 레벨로 넘어갔습니다.";
        }
        return;
    }
    if (trial.step == Step::Shoot) {
        const auto shot = BowCombatRuntime::LatestReport(trial.binding);
        if (!trial.Fired(shot)) return;
        if (!trial.Matches(SaveLoad::GetStateCopy())) {
            run.trialError = "발사 시점의 시작 젬과 활 소켓이 다릅니다.";
            return;
        }
        trial.step = Step::Fired;
        CheckNewGame(NewGameCheck::BowShot, true, std::format(
            "발사={}, 연결={}, 기본={}, 추가={}/{}, 적중={}, 관통={}.", shot.shotId, shot.binding,
            shot.primary, shot.extra, shot.plannedExtra, shot.hits, shot.pierces));
        ReleaseMeleeState();  // 표적을 치워야 전투가 끝나고 저장할 수 있다.
    }
    if (!canSave || player->IsInCombat() || UiBridge::IsPanelOpen()) return;
    NextNewGame(NewGameStep::Save);
}
