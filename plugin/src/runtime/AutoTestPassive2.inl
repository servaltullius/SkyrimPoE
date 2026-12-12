// p4b_save protected session. Each scene allocates one actual tree node and owns one target.
enum class Passive2Effect { Threshold, Stun, Pin, Blind, Daze, Maim, Hinder, Incision, Wither, Thorns };
struct Passive2Case { const char* check; const char* line; Passive2Effect effect; };
constexpr Passive2Case kPassive2Cases[]{
    {"P3b2Threshold", "12% increased Stun Threshold", Passive2Effect::Threshold},
    {"P3b2HeavyStun", "15% increased Stun Buildup", Passive2Effect::Stun},
    {"P3b2Pin", "Physical Spell Critical Hits build Pin", Passive2Effect::Pin},
    {"P3b2Blind", "5% chance to Blind Enemies on Hit", Passive2Effect::Blind},
    {"P3b2Daze", "5% chance to Daze on Hit", Passive2Effect::Daze},
    {"P3b2Maim", "Attacks have 25% chance to Maim on Hit", Passive2Effect::Maim},
    {"P3b2Hinder", "10% chance to Hinder Enemies on Hit with Spells", Passive2Effect::Hinder},
    {"P3b2Incision", "20% chance for Attack Hits to apply Incision", Passive2Effect::Incision},
    {"P3b2Thorns", "Gain Physical Thorns damage equal to 10% of Item Armour on Equipped Body Armour", Passive2Effect::Thorns},
    {"P3b2Wither", "Unwithered enemies are Withered for 8 seconds when they enter your Presence", Passive2Effect::Wither},
};

struct Passive2Scene
{
    std::optional<Core::PassiveTreeState> originalTree;
    std::size_t index = 0;
    RE::ActorHandle target;
    Clock::time_point since{};
    double speedBefore = 0;
    double healthBefore = 0;
    bool selected = false, struck = false, observed = false, done = false;
};
Passive2Scene g_passive2;

int Passive2ExpectedChecks() { return static_cast<int>(std::size(kPassive2Cases)); }

void ClearPassive2Target()
{
    AilmentRuntime::SetPassiveRollTargetForTest(0);
    if (const auto actor = g_passive2.target.get()) {
        AilmentRuntime::OnActorReset(actor->GetFormID());
        QueueTestActorDelete(g_passive2.target);
    }
    g_passive2.target = {};
}

bool FinishPassive2Scenes(const std::string& reason)
{
    auto& scene = g_passive2;
    bool restored = false;
    ClearPassive2Target();
    if (scene.originalTree) {
        if (SaveLoad::IsTestSessionOpen()) {
            SaveLoad::UpdateState([&](PersistentState& state) { state.tree = *scene.originalTree; });
            PassiveRuntime::Reset();
            SaveLoad::SyncStateToStatEngine();
            const auto snapshot = SaveLoad::RebuildStatSnapshot();
            restored = snapshot && SaveLoad::GetStateCopy().tree == *scene.originalTree;
        }
        scene.originalTree.reset();
    }
    while (scene.index < std::size(kPassive2Cases)) Check(kPassive2Cases[scene.index++].check, false, reason);
    scene.done = true;
    return restored;
}

bool BeginPassive2Scenes(RE::PlayerCharacter*)
{
    g_passive2 = {};
    if (!SaveLoad::IsTestSessionOpen() || !g_treeData || g_treeData->Generation() != 1 || !g_statEngine) {
        FinishAndScheduleQuit("passive2 입력 세이브와 세대 1 팩을 확인하세요.");
        return false;
    }
    g_passive2.originalTree = SaveLoad::GetStateCopy().tree;
    return true;
}

void TickPassive2Scenes(RE::PlayerCharacter* player)
{
    auto& scene = g_passive2;
    const auto& trial = kPassive2Cases[scene.index];
    using enum Passive2Effect;
    if (!scene.selected) {
        const Core::PassiveNodeDef* selected = nullptr;
        for (const auto& [id, node] : g_treeData->AllNodes()) {
            if (!node.deferred && std::ranges::find(node.stats, trial.line) != node.stats.end() &&
                (!selected || node.stats.size() < selected->stats.size() ||
                    (node.stats.size() == selected->stats.size() && id < selected->id))) selected = &node;
        }
        if (!selected) { FinishAndScheduleQuit(std::format("팩에서 시험 줄을 찾지 못함. {}", trial.line)); return; }
        SaveLoad::UpdateState([&](PersistentState& state) {
            state.tree = {};
            (void)Core::PassiveTree::SelectClass(*g_treeData, state.tree, 0);
            state.tree.allocatedNodes = {selected->id};
        });
        SaveLoad::SyncStateToStatEngine();
        (void)SaveLoad::RebuildStatSnapshot();
        scene.target = SpawnNpcInFrontOfPlayer(player, kGemsTargetNpcId, 100, 0, 2000, trial.effect == Wither);
        scene.selected = true;
        scene.since = Clock::now();
        return;
    }
    const auto ptr = scene.target.get();
    const auto snap = g_statEngine->GetSnapshot();
    const double elapsed = std::chrono::duration<double>(Clock::now() - scene.since).count();
    if (!ptr || !ptr->Is3DLoaded() || !snap) {
        if (elapsed > 8) FinishAndScheduleQuit("passive2 표적 3D 또는 스탯 스냅숏을 읽지 못함.");
        return;
    }
    const auto id = ptr->GetFormID();
    auto* values = ptr->AsActorValueOwner();
    if (trial.effect == Wither) (void)HoldHostileTestActors(player, { scene.target });
    if (!scene.struck) {
        scene.speedBefore = values->GetActorValue(RE::ActorValue::kSpeedMult);
        if (trial.effect == Thorns) {
            // The fixture supplies a body even when the input save has no armour. Player gear stays in place.
            auto input = std::make_unique<Core::Layer1Input>();
            input->gemGeneration = 1;
            input->exileLevel = snap->exileLevel;
            input->passives = snap->passiveAilments;
            auto& body = input->equippedGear[static_cast<std::size_t>(Core::EquipSlot::Body)];
            body.occupied = true;
            body.baseArmour = 200;
            auto engine = std::make_unique<Core::StatEngine>();
            engine->SetLayer1(*input);
            (void)engine->RebuildIfDirty(*g_dataPack, *g_config);
            const auto equipped = engine->GetSnapshot();
            scene.healthBefore = values->GetActorValue(RE::ActorValue::kHealth);
            if (g_queue && equipped) CombatHooks::QueueMeleeThorns(ptr.get(), *equipped, g_queue->CurrentGeneration());
        } else if (trial.effect != Threshold && trial.effect != Wither) {
            const bool spell = trial.effect == Pin || trial.effect == Hinder;
            const auto threshold = Core::MapSystem::PoiseThreshold(snap->exileLevel);
            double amount = trial.effect == Pin ? threshold * 10 : 1;
            if (trial.effect == Stun) {
                const auto& rules = Core::ActiveRuleValues();
                const auto profile = MonsterRuntime::GetProfileCopy(id);
                const auto rarity = profile ? profile->rarity : Core::MonsterRarity::Normal;
                const bool boss = SkillExecution::IsDragonActor(ptr.get()) || SkillExecution::HasLocationBossRefType(ptr.get());
                const double base = std::floor(threshold * rules.poise.ThresholdMultiplier(rarity, boss, false)) *
                    rules.poise.fullBuildupPercent / (100.0 * rules.heavyStun.damageScale);
                // Strictly between the invested and uninvested threshold.
                amount = base / (1.0 + snap->passiveAilments.stunBuildupIncPct / 200.0);
            }
            Core::DamagePacket hit;
            hit.byType[static_cast<std::size_t>(Core::DamageType::Physical)] = {amount, amount};
            AilmentRuntime::SetPassiveRollTargetForTest(id);
            (void)AilmentRuntime::ApplyPlayerHitAilments(ptr.get(), hit, trial.effect == Pin,
                spell ? AilmentRuntime::HitKind::Spell : AilmentRuntime::HitKind::Attack);
            AilmentRuntime::SetPassiveRollTargetForTest(0);
        }
        scene.struck = true;
    }
    const auto state = AilmentRuntime::GetStateCopy(id).value_or(Core::ActorAilmentState{});
    const auto& d = state.debuffs;
    bool active = false;
    switch (trial.effect) {
    case Threshold: active = snap->stunThreshold > snap->poeMaxLife && snap->StaggerAvoidance() > 0; break;
    case Stun: active = snap->passiveAilments.stunBuildupIncPct > 0 && state.poise[static_cast<std::size_t>(Core::PoiseKind::HeavyStun)].activeRemaining > 0; break;
    case Pin: active = state.poise[static_cast<std::size_t>(Core::PoiseKind::Pin)].activeRemaining > 0; break;
    case Blind: active = AilmentRuntime::EnemyAccuracyFactor(id) < 1; break;
    case Daze: active = d.dazeSeconds > 0 && d.extraStunRatio > 0; break;
    case Maim: active = d.maimSeconds > 0; break;
    case Hinder: active = d.hinderSeconds > 0; break;
    case Thorns: active = values->GetActorValue(RE::ActorValue::kHealth) < scene.healthBefore; break;
    case Incision: active = d.incision > 0; break;
    case Wither: active = d.witherSeconds > 0 && (snap->passiveAilments.choiceRules ? d.witheredDotTakenPct : d.chaosTakenPct) > 0; break;
    }
    const bool slow = trial.effect == Pin || trial.effect == Maim || trial.effect == Hinder;
    const double speed = values->GetActorValue(RE::ActorValue::kSpeedMult);
    if (active && (!slow || speed < scene.speedBefore)) scene.observed = true;
    if (trial.effect == Incision && active) {
        Core::DamagePacket hit;
        hit.byType[0] = {1, 1};
        (void)AilmentRuntime::ApplyPlayerHitAilments(ptr.get(), hit, false, AilmentRuntime::HitKind::Attack,
            0, false, 100);
    }
    const bool passed = scene.observed && (trial.effect == Threshold || trial.effect == Thorns || (!active && (!slow || std::abs(speed - scene.speedBefore) < 0.01)));
    if (!passed && elapsed < 15) return;
    const auto scan = PassiveRuntime::LastNearbySample();
    Check(trial.check, passed, std::format("적용 관찰 {}, 현재 활성 {}, 이동 속도 {} → {}, 최근 주변 적 {}명 순회 {} μs",
        scene.observed, active, scene.speedBefore, speed, scan.hostiles, scan.microseconds));
    ClearPassive2Target();
    ++scene.index;
    scene.selected = scene.struck = scene.observed = false;
    if (scene.index == std::size(kPassive2Cases)) {
        if (!FinishPassive2Scenes("2묶음 종료")) {
            g_runError = true;
            FinishAndScheduleQuit("패시브 2묶음 원본 트리 또는 스탯 복구를 확인하지 못했습니다.");
            return;
        }
        if (g_cfg.passive2Only) {
            // Only the last real case can complete this standalone run. An early
            // exit also calls FinishPassive2Scenes to fill in failed checks.
            g_session.completedNormally = SaveLoad::IsTestSessionOpen() && !g_runError &&
                g_passCount == Passive2ExpectedChecks() && g_failCount == 0 && g_warnCount == 0;
            FinishAndScheduleQuit("패시브 2묶음 종료. 원본 트리 일치, 스탯 갱신 완료.");
        } else {
            (void)BeginPassiveScenes(player);
        }
    }
}
