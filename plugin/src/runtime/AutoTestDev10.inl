// AutoTest.cpp의 주 갱신 스레드에서만 호출한다. 실제 패널과 활 경로의 결과를 관찰한다.
void Dev10Prompt(const char* message)
{
    LogInfo(std::format("dev10: {}", message));
    RE::SendHUDMessage::ShowHUDMessage(message);
}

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
        Dev10Prompt("받은 보조 젬을 활 발사에 연결하세요.");
    } else if (trial.step == Dev10Trial::Step::SecondClaim) {
        CheckNewGame(NewGameCheck::FirstBowSupport, true, detail);
        Dev10Prompt("활로 싸워 유배자 2레벨까지 성장하세요.");
    } else {
        trial.previousShot = BowCombatRuntime::LatestReport(trial.binding).shotId;
        CheckNewGame(NewGameCheck::SecondBowSupport, true, detail);
        Dev10Prompt("적에게 활을 완전히 당겨 쏘세요. 추가 화살과 관통을 확인합니다.");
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
        Dev10Prompt("시작 방을 나온 뒤 활을 들고 스킬 패널에서 다중 사격 또는 관통을 받으세요.");
    }
    if (trial.step == Step::FirstClaim || trial.step == Step::FirstLink || trial.step == Step::SecondClaim ||
        trial.step == Step::SecondLink) {
        const auto stats = g_statEngine->GetSnapshot();
        const bool first = trial.step == Step::FirstClaim || trial.step == Step::FirstLink;
        if (stats && stats->exileLevel > (first ? 1u : 2u)) {
            run.trialError = "시작 젬 수령과 활 연결을 마치기 전에 다음 레벨로 넘어갔습니다.";
        } else if (!first && stats && stats->exileLevel == 2 && !run.promptedSecond) {
            run.promptedSecond = true;
            Dev10Prompt("활 발사에 두 번째 보조 젬을 받아 연결하세요.");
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
        Dev10Prompt("발사 확인. 전투와 메뉴가 끝나면 시험 저장 후 다시 불러옵니다.");
    }
    if (!canSave || player->IsInCombat() || UiBridge::IsPanelOpen()) return;
    NextNewGame(NewGameStep::Save);
}
