// Included by AutoTest.cpp. Only the protected first-install session may run these probes.
bool HoldHostileTestActors(RE::PlayerCharacter* player, const std::vector<RE::ActorHandle>& handles);

void BeginFirstInstallSave()
{
    {
        std::scoped_lock lock(g_msgMutex);
        g_expectedSaveStem = g_firstInstall.finalSlot;
        g_saveMatched = false;
        g_sessionSaveRequested = false;
    }
    NextFirstInstall(FirstInstallStep::Save);
}

void BeginChoiceTrial()
{
    g_choices.savedFreeRefund = g_config->freePassiveRefund;
    g_config->freePassiveRefund = true;
    SaveLoad::UpdateState([](PersistentState& s) {
        s.exileLevel = 90;
        s.tree.generation = 1;
        s.tree.ascendancyMilestonesBitmask = 15;
        s.unallocatedPassivePoints = static_cast<std::uint32_t>(std::max(0,
            Core::PassiveTree::ComputeAvailableNormalPoints(*g_treeData, s.tree, s.exileLevel, *g_config, s.atlas.completedTierMask)));
    });
    SaveLoad::SyncStateToStatEngine();
    (void)SaveLoad::RebuildStatSnapshot();
    NextFirstInstall(FirstInstallStep::Before);
}

bool ChoiceReloadMatches(const PersistentState& s)
{
    const auto& before = g_choices.saved;
    const auto& after = s.tree;
    const auto snap = SaveLoad::RebuildStatSnapshot();
    return s.exileLevel == 90 && after.classSelected && after.generation == 1 &&
        after.classContentId == before.classContentId && after.ascendancyId == before.ascendancyId &&
        after.allocatedNodes == before.allocatedNodes && after.choiceSelections == before.choiceSelections &&
        after.enabledGrantedSkills == before.enabledGrantedSkills && after.ascendancyMilestonesBitmask == 15 &&
        snap && Core::BloodLossRules::FromSnapshot(*snap).has_value();
}

bool CheckChoiceTrial(bool ok, const std::string& detail)
{
    Check(kChoiceChecks.at(g_choices.checked++), ok, detail);
    if (!ok) FinishAndScheduleQuit("전직 선택 시험 실패. " + detail);
    return ok;
}

// The tree comes from the real panel. Use isolated targets and a test slot, without
// inflicting low life on the player or changing any gem in the input save.
bool CheckTrialKeystones(const Core::PassiveTreeState& tree, const Core::StatSnapshot& stats, std::string& detail)
{
    const auto& p = stats.passiveAilments;
    if (tree.classContentId != "cls.Monk" || !tree.ascendancyId.empty() || !tree.choiceSelections.empty() ||
        !tree.IsAllocated(517) || !tree.IsAllocated(16498) || !tree.IsAllocated(55048) || !tree.IsAllocated(59451) ||
        !p.indomitableWill || !p.HasPainAttunementOnHit() || !p.HasWitheringDisintegration() ||
        p.esAsStunThresholdPct != 8 || p.esAsAilmentThresholdPct != 8 || !(stats.poeMaxMana > 0)) return false;
    const double expected = (stats.poeMaxLife + p.flatStunThreshold + stats.poeMaxMana * 0.08) *
        (1 + p.stunThresholdIncPct / 100.0);
    const double crit = Core::IncomingMonsterCritMultiplier(stats, true);
    Core::PassiveEventHistory history;
    const auto hit = [&](double life) {
        history.RecordIncomingHit(p.HasPainAttunementOnHit() &&
            Core::GetPlayerLifeConditions(life, 100, 100, stats).lowLife);
    };
    hit(35.01);
    if (history.PainAttunementActive()) return false;
    hit(35);
    history.Advance(7);
    if (!history.PainAttunementActive()) return false;
    hit(35);
    history.Advance(7);
    Core::MonsterHitResistance r;
    r.poe2 = true;
    r.painAttunementActive = history.PainAttunementActive();
    r.witheringDisintegration = p.HasWitheringDisintegration();
    r.witheredDotTakenPct = 5;
    Core::MonsterProfile enemy;
    const auto damage = [&](Core::DamageType type) {
        return Core::MonsterModSystem::ApplyPlayerHitToMonster(enemy, 100, type, false, r).remainingHealthDamage;
    };
    const auto boosted = damage(Core::DamageType::Chaos);
    history.Advance(1);
    r.painAttunementActive = history.PainAttunementActive();
    const auto chaos = damage(Core::DamageType::Chaos);
    const auto fire = damage(Core::DamageType::Fire);
    r.isDamageOverTime = true;
    const auto dot = damage(Core::DamageType::Fire);
    detail += std::format(" · 모의 피격, 기절 한계치 {:.2f}/{:.2f}, 치명타 {:.2f}, 카오스 {:.2f}→{:.2f}, 화염 {:.2f}, 지속 {:.2f}",
        stats.stunThreshold, expected, crit, boosted, chaos, fire, dot);
    return std::abs(stats.stunThreshold - expected) < 1.e-6 && std::abs(crit - 1.45) < 1.e-6 &&
        std::abs(boosted - 126) < 1.e-6 && std::abs(chaos - 105) < 1.e-6 && fire == 100 && dot == 0;
}

bool CheckTrialImplants(const Core::PassiveTreeState& tree, const Core::StatSnapshot& stats,
    bool selected, std::string& detail)
{
    const auto& p = stats.passiveAilments;
    if (!g_dataPack || !g_config || tree.classContentId != "cls.Mercenary" || !tree.attributeSelections.empty() ||
        p.indomitableWill || p.HasPainAttunementOnHit() || p.HasWitheringDisintegration() ||
        p.esAsStunThresholdPct != 0 || p.esAsAilmentThresholdPct != 0 || !stats.grantedSkills.empty() ||
        stats.requiredAttributeSkillLevels != std::array<int, 3>{ 0, 0, selected ? 2 : 0 }) return false;
    if (selected) {
        if (tree.ascendancyId != "asc.GemlingLegionnaire" || !tree.IsAllocated(60287) ||
            tree.choiceSelections.size() != 1 || !tree.choiceSelections.contains(60287) ||
            tree.choiceSelections.at(60287) != 37397) return false;
    } else if (!tree.ascendancyId.empty() || !tree.allocatedNodes.empty() || !tree.choiceSelections.empty()) return false;

    auto input = std::make_unique<Core::Layer1Input>();
    input->exileLevel = stats.exileLevel;
    input->gemGeneration = stats.gemGeneration;
    input->passives = p;
    input->treeClass = Core::ClassBase{ "Mercenary", 10, 10, 157 };
    input->slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Spark", .level = 20 } };
    Core::StatEngine probe;
    probe.SetLayer1(*input);
    if (!probe.RebuildIfDirty(*g_dataPack, *g_config)) return false;
    const auto snap = probe.GetSnapshot();
    if (!snap || snap->slotStats[0].damageSources.empty()) return false;
    const auto& slot = snap->slotStats[0];
    const auto& source = slot.damageSources.front();
    const auto minimum = source.baseDamage.byType[static_cast<std::size_t>(Core::DamageType::Lightning)].min;
    detail += std::format(" · 시험 슬롯 Spark 20→{}, 마나 {:.0f}, 투사체 {}, 최소 번개 {:.0f}",
        slot.level, slot.poeManaCost, source.projectileCount, minimum);
    return input->slots[0].gem.level == 20 && slot.requirementMet && slot.level == (selected ? 22 : 20) &&
        slot.poeManaCost == (selected ? 68 : 56) && source.projectileCount == (selected ? 10 : 9) &&
        minimum == (selected ? 14 : 11);
}

bool CheckTrialMixed(const Core::PassiveTreeState& tree, const Core::StatSnapshot& stats, std::string& detail)
{
    if (!g_treeData || !g_config || !g_dataPack || tree.classContentId != "cls.Mercenary" ||
        !tree.ascendancyId.empty() || !tree.choiceSelections.empty() || !tree.enabledGrantedSkills.empty() ||
        !stats.grantedSkills.empty()) return false;
    constexpr std::array ids{ 40904u, 24387u, 25619u, 3608u, 44299u };
    for (const auto id : ids) if (!tree.IsAllocated(id)) return false;
    const auto& p = stats.passiveAilments;
    // Keep the approach path, including any other moving/physical modifiers. Only remove the
    // target nodes from an in-memory comparison. The on-screen tree is untouched.
    auto without = tree;
    std::erase_if(without.allocatedNodes, [&](auto id) { return std::ranges::find(ids, id) != ids.end(); });
    const auto base = Core::PassiveStatParser::AggregateTree(*g_treeData, without);
    const auto actual = Core::PassiveStatParser::AggregateTree(*g_treeData, tree);
    if (base.shareBlindOnHit || !actual.shareBlindOnHit || !p.shareBlindOnHit ||
        p.sandDiskAreaIncPct != -8 || p.convertLifeToEsPct != 5 ||
        actual.incPhysicalDamagePct != base.incPhysicalDamagePct ||
        actual.movingAttackDamageIncPct != base.movingAttackDamageIncPct ||
        actual.sandDiskAreaIncPct - base.sandDiskAreaIncPct != -20 ||
        actual.incEnergyShieldPct - base.incEnergyShieldPct != 25 ||
        actual.incAttackSpeedPct - base.incAttackSpeedPct != 12) return false;

    // A JewelBlindonHit roll, isolated from the player's equipment and all real actors.
    auto hitStats = actual;
    hitStats.attackBlindChancePct = 5;
    Core::HitAilmentInput hit;
    hit.attackHit = hit.targetIsEnemy = true;
    hit.debuffPassives = &hitStats;
    hit.physHitPoe = 20;
    hit.blindRoll = 0;
    Core::AilmentSystem ailments;
    auto blind = ailments.ApplyHitAilmentsAt(1, hit, 0, false).sharedBlind;
    const double factor = blind.Factor();
    const auto* target = ailments.GetState(1);
    if (!target || !(factor < 1.0) || factor != target->debuffs.AccuracyFactor()) return false;
    blind.Advance(blind.seconds);
    auto input = std::make_unique<Core::Layer1Input>();
    input->exileLevel = stats.exileLevel;
    input->gemGeneration = stats.gemGeneration;
    input->passives = actual;
    Core::StatEngine probe;
    probe.SetLayer1(*input);
    if (!probe.RebuildIfDirty(*g_dataPack, *g_config)) return false;
    const auto converted = probe.GetSnapshot();
    input->passives.convertLifeToEsPct = 0;
    probe.SetLayer1(*input);
    if (!probe.RebuildIfDirty(*g_dataPack, *g_config)) return false;
    const auto original = probe.GetSnapshot();
    if (!original || !converted) return false;
    detail += std::format(" · 모래 범위 {:+.0f}%, 모의 명중 회피 ×{:.2f}→{:.2f}, 비교 생명력 {:.0f}→{:.0f}, 보호막 {:.1f}→{:.1f}",
        p.sandDiskAreaIncPct, factor, blind.Factor(), original->poeMaxLife, converted->poeMaxLife,
        original->poeMaxEnergyShield, converted->poeMaxEnergyShield);
    return blind.Factor() == 1 && original->poeMaxLife > converted->poeMaxLife &&
        original->poeMaxEnergyShield < converted->poeMaxEnergyShield;
}

bool CheckTrialCleared(const Core::PassiveTreeState& tree, const Core::StatSnapshot& stats, std::string& detail)
{
    if (!g_choices.sweepFailure.empty()) {
        detail += " · " + g_choices.sweepFailure;
        return false;
    }
    if (!g_treeData || !tree.allocatedNodes.empty() || !tree.choiceSelections.empty() ||
        !tree.enabledGrantedSkills.empty() || !tree.ascendancyId.empty() || !tree.attributeSelections.empty() ||
        !stats.grantedSkills.empty() || stats.passiveAilments.shareBlindOnHit ||
        stats.passiveAilments.sandDiskAreaIncPct || stats.passiveAilments.convertLifeToEsPct) return false;
    if (g_firstInstall.step == FirstInstallStep::WithdrawMixed) return tree.classContentId == "cls.Mercenary";
    std::set<std::pair<std::uint32_t, std::uint32_t>> required;
    std::set<std::uint32_t> parents;
    for (const auto& [id, node] : g_treeData->AllNodes()) {
        if (!node.choiceEffects.empty()) parents.insert(id);
    }
    const std::size_t limit = g_firstInstall.step == FirstInstallStep::SweepA ? 5 :
        g_firstInstall.step == FirstInstallStep::SweepB ? 10 : 15;
    std::size_t count = 0;
    for (const auto id : parents) {
        if (++count > limit) break;
        for (const auto& option : g_treeData->FindNode(id)->choiceEffects) required.emplace(id, option.effectId);
    }
    detail += std::format(" · 본체 누적 {}/{}쌍, 능력치 검증 할당 {}회·회수 {}회",
        g_choices.observed.size(), required.size(), g_choices.allocationCount, g_choices.refundCount);
    return parents.size() == 15 && g_choices.observed == required && g_choices.allocationCount == required.size() &&
        g_choices.refundCount == required.size() && (limit != 15 || required.size() == 47);
}

void TickChoicePanel(bool ready, double elapsed)
{
    using Step = FirstInstallStep;
    auto& scene = g_choices;
    const auto step = g_firstInstall.step;
    const auto* stage = kFirstInstallStepNames[static_cast<std::size_t>(step)];
    if (!SaveLoad::IsTestSessionOpen() || !ModState::AllowsGameplay() || !g_cfg.choiceTrial || elapsed > 58.0) {
        FinishAndScheduleQuit(std::format("전직 시험 {} 시간 초과 또는 세션 종료. DOM={}, panel={}, mode={}, sent={}.",
            stage, UiBridge::IsDomReady(), UiBridge::IsPanelOpen(), UiHost::ViewHoldsUiMode(), scene.requested));
        return;
    }
    if (!scene.result && !scene.requested &&
        (step == Step::Sand || step == Step::Blades || step == Step::Restraint)) {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsInCombat()) {
            if (elapsed >= kHCombatStopWaitSec)
                FinishAndScheduleQuit(std::format("전직 시험 {} 회수 전 전투 해제 대기 시간 초과.", stage));
            return;
        }
        if (step == Step::Sand) {
            const auto target = scene.target.get();
            if (!target || target->GetFormID() != scene.targetId || target->IsDead() || !target->Is3DLoaded() ||
                !(BloodLossRuntime::AmountForTest(scene.targetId) > 0.0)) {
                FinishAndScheduleQuit("전직 회수 전 혈손실이 남은 시험 표적을 확인할 수 없습니다.");
                return;
            }
        }
    }
    if (!scene.result) {
        if (!UiBridge::IsPanelOpen()) {
            if (scene.requested) {
                FinishAndScheduleQuit("전직 시험 중 응답을 받기 전에 패널이 닫혔습니다.");
                return;
            }
            if (ready && elapsed > 0.35) (void)UiBridge::TryOpenPanelOnMainThread("tree");
            return;
        }
        const auto now = Clock::now();
        if (!UiBridge::IsDomReady() || !UiHost::ViewHoldsUiMode() || now < scene.nextRequest) return;
        if (!scene.requested) LogInfo(std::format("Magelight 전직 시험 시작. {}", stage));
        scene.requested = true;
        scene.nextRequest = now + std::chrono::seconds(2);
        UiHost::Call(UiHost::View::Panel, "poeTestChoices", stage);
        return;
    }
    UiBridge::ClosePanelOnMainThread();
    const auto state = SaveLoad::GetStateCopy();
    const auto& t = state.tree;
    const auto snap = SaveLoad::RebuildStatSnapshot();
    const bool before = step == Step::Before;
    const bool blades = step == Step::Blades;
    const bool after = step == Step::After;
    const bool pathfinder = step == Step::Pathfinder;
    const bool withdrawWard = step == Step::WithdrawWard;
    const auto breach = snap ? Core::ChayulaRules::FromSnapshot(*snap) : std::nullopt;
    const bool forge = step == Step::Leylines || step == Step::Remnants;
    const auto rune = step == Step::Leylines ? Core::RunicWardRules::kLeylines : Core::RunicWardRules::kRemnants;
    const auto rules = snap ? Core::RunicWardRules::FromSnapshot(*snap) : std::nullopt;
    const std::uint32_t defense = step == Step::Restraint ? 60964u : step == Step::Abundance ? 14514u :
        step == Step::Feint ? 25284u : 0u;
    const bool bladePath = blades || defense;
    const bool styleOk = !defense || (snap && t.IsAllocated(57008) && t.choiceSelections.contains(57008) &&
        t.choiceSelections.at(57008) == defense && snap->passiveAilments.HasRestraint() == (defense == 60964) &&
        snap->passiveAilments.HasAbundance() == (defense == 14514) && snap->passiveAilments.HasFeint() == (defense == 25284));
    const bool expected = step == Step::Mixed ? snap && CheckTrialMixed(t, *snap, scene.detail) :
        step >= Step::WithdrawMixed ? snap && CheckTrialCleared(t, *snap, scene.detail) :
        step == Step::Keystones ? snap && CheckTrialKeystones(t, *snap, scene.detail) :
        step == Step::Implants || step == Step::WithdrawImplants ?
        snap && CheckTrialImplants(t, *snap, step == Step::Implants, scene.detail) :
        step == Step::Breach ?
        t.classContentId == "cls.Monk" && t.ascendancyId == "asc.AcolyteofChayula" && t.IsAllocated(50098) &&
        t.IsAllocated(52395) && t.choiceSelections.size() == 1 && t.enabledGrantedSkills.size() == 1 &&
        breach && breach->enabled && breach->colour == Core::FlameColour::Purple && breach->extraChaosPct == 14 :
        forge ?
        t.classContentId == "cls.Shadow" && t.ascendancyId == "asc.Infiltrator" && t.IsAllocated(15622) &&
        t.IsAllocated(13317) && rules && rules->source == rune && rules->enabled &&
        snap->grantedSkills.size() == 1 && snap->grantedSkills.front().level == 20 &&
        snap->passiveAilments.maxRunicWardIncPct == 5 && t.enabledGrantedSkills.size() == 1 :
        after || pathfinder || withdrawWard ?
        t.classContentId == (after ? "cls.Monk" : withdrawWard ? "cls.Shadow" : "cls.Ranger") &&
        !breach && snap && snap->flameChaosPct == 0 &&
        t.ascendancyId.empty() && !rules && RunicWardRuntime::Amount() == 0 &&
        RunicWardRuntime::DamageMorePct(CombatHooks::CombatGeneration()) == 0 &&
        t.allocatedNodes.empty() && t.choiceSelections.empty() && t.enabledGrantedSkills.empty() &&
        snap && snap->grantedSkills.empty() && snap->nearbyBlades == 0 && BladePillarRuntime::ReadForTest().remaining == 0 :
        t.classContentId == "cls.Duelist" && t.ascendancyId == "asc.MasteratArms" && t.IsAllocated(30726) &&
        t.choiceSelections.size() == (defense ? 2u : 1u) && styleOk && t.choiceSelections.contains(30726) &&
        t.choiceSelections.at(30726) == (before ? 49529u : bladePath ? 19496u : 52303u) &&
        snap && snap->grantedSkills.size() == 1 && snap->grantedSkills.front().level == 20 &&
        (before ? Core::BloodLossRules::FromSnapshot(*snap).has_value() :
            bladePath ? t.enabledGrantedSkills.empty() && Core::BladePillarRules::FromSnapshot(*snap).has_value() &&
                SandDiskRuntime::ReadForTest().remaining == 0 :
            t.enabledGrantedSkills.empty() && Core::SandDisk::FromSnapshot(*snap).has_value() &&
            BloodLossRuntime::AmountForTest(scene.targetId) == 0.0);
    const bool ok = *scene.result && expected && t.generation == 1 && state.exileLevel == 90;
    scene.result.reset();
    scene.requested = false;
    scene.nextRequest = {};
    if (!CheckChoiceTrial(ok, std::format("{} · C++={}, 노드={}, 선택={}, 지속={}.",
            scene.detail, expected, t.allocatedNodes.size(), t.choiceSelections.size(), t.enabledGrantedSkills.size()))) return;
    if (before) {
        scene.saved = t;
        BeginFirstInstallSave();
    } else if (withdrawWard) {
        NextFirstInstall(Step::Breach);
    } else if (step == Step::Breach) {
        NextFirstInstall(Step::CollectFlame);
    } else if (pathfinder) {
        NextFirstInstall(Step::Leylines);
    } else if (forge) {
        NextFirstInstall(step == Step::Leylines ? Step::Drain : Step::RecoverWard);
    } else if (after) {
        NextFirstInstall(Step::Keystones);
    } else if (step == Step::Keystones) {
        NextFirstInstall(Step::Implants);
    } else if (step == Step::Implants) {
        NextFirstInstall(Step::WithdrawImplants);
    } else if (step == Step::WithdrawImplants) {
        NextFirstInstall(Step::Mixed);
    } else if (step == Step::Mixed) {
        NextFirstInstall(Step::WithdrawMixed);
    } else if (step == Step::WithdrawMixed) {
        NextFirstInstall(Step::SweepA);
    } else if (step == Step::SweepA) {
        NextFirstInstall(Step::SweepB);
    } else if (step == Step::SweepB) {
        NextFirstInstall(Step::SweepC);
    } else if (step != Step::SweepC) {
        scene.struck = false;
        NextFirstInstall(defense == 60964 ? Step::Delay : defense == 14514 ? Step::Leech :
            defense == 25284 ? Step::Deflect : blades ? Step::Zap : Step::Disk);
    } else {
        g_session.completedNormally = true;
        FinishAndScheduleQuit("1.0 전직 선택·저장·재로드·전투 및 회수 검증을 마쳤습니다.");
    }
}

// Use the live panel's stats. Inject just the hit/rage or leech input at the pool
// boundary, without relying on an enemy to hit through evasion and ES on demand.
void TickChoiceDefense(RE::PlayerCharacter* player, double elapsed)
{
    using Step = FirstInstallStep;
    if (!SaveLoad::IsTestSessionOpen() || !ModState::AllowsGameplay() || !g_cfg.choiceTrial || elapsed > 15.0) {
        FinishAndScheduleQuit("전직 방어 시험 시간 초과 또는 세션 종료.");
        return;
    }
    if (!player || elapsed < 0.35 || UiBridge::IsPanelOpen()) return;
    const auto snap = g_statEngine->GetSnapshot();
    auto* av = player->AsActorValueOwner();
    if (!snap || !av) return;
    const auto gen = CombatHooks::CombatGeneration();
    const auto hp = [&]() { return static_cast<double>(av->GetActorValue(RE::ActorValue::kHealth)); };
    const double maximum = player->GetActorValueMax(RE::ActorValue::kHealth);
    if (maximum < 20.0 || hp() < 10.0 || player->IsDead() || player->IsInKillMove()) return;
    if (g_firstInstall.step == Step::CollectFlame) {
        std::string detail;
        const bool ok = BreachRuntime::ProbeForTest(detail);
        if (CheckChoiceTrial(ok, detail)) NextFirstInstall(Step::After);
        return;
    }
    if (g_firstInstall.step == Step::Drain || g_firstInstall.step == Step::RecoverWard) {
        const bool drain = g_firstInstall.step == Step::Drain;
        const auto probe = RunicWardRuntime::ProbeForTest(drain);
        if (CheckChoiceTrial(probe.passed, probe.detail)) NextFirstInstall(drain ? Step::Remnants : Step::WithdrawWard);
        return;
    }
    if (g_firstInstall.step == Step::Delay) {
        auto sample = *snap;
        sample.rage = 30;
        const double prior = hp();
        const double raw = std::min(50.0, prior * 0.20);
        const double dot = PassiveRuntime::ResolveLifeLoss(sample, player, raw, 2.0, false, gen);
        const double hit = PassiveRuntime::ResolveLifeLoss(sample, player, raw, 2.0, true, gen);
        PassiveRuntime::TickDelayedLifeLoss(player, sample, 1.0);
        const double first = prior - hp();
        PassiveRuntime::TickDelayedLifeLoss(player, sample, 3.0);
        const double lost = prior - hp();
        if (lost > 0.0) av->RestoreActorValue(RE::ActorValue::kHealth, static_cast<float>(lost));
        const bool ok = dot == raw && std::abs(hit - raw * 0.85) < 1.e-6 && std::abs(first - raw * 0.075) < 0.01 &&
            std::abs(lost - raw * 0.30) < 0.01 && std::abs(sample.RageDamageFactor() - 1.21) < 1.e-6;
        if (CheckChoiceTrial(ok, std::format("격노 30 주입. 명중 {:.2f}→{:.2f}, 지속 {:.2f}, 1초/4초 체력 손실 {:.3f}/{:.3f}.",
            raw, hit, dot, first, lost))) NextFirstInstall(Step::Abundance);
        return;
    }
    const bool leech = g_firstInstall.step == Step::Leech;
    auto& scene = g_choices;
    if (!scene.struck) {
        if (leech) {
            if (hp() < maximum) {
                av->RestoreActorValue(RE::ActorValue::kHealth, static_cast<float>(maximum - hp()));
                return;
            }
            PassiveRuntime::RecordLifeLeech(*snap, snap->poeMaxLife * 0.05, gen);
        } else {
            auto prev = *snap;
            prev.passiveAilments.overflowLifeLeech = prev.passiveAilments.lessLeechAtFullLife = true;
            if (PassiveRuntime::OverflowLife(prev, player) > 0.0 ||
                !PassiveRuntime::ResolveDeflection(*snap, false, gen) || PassiveRuntime::ResolveDeflection(*snap, false, gen)) {
                FinishAndScheduleQuit("풍요 잔량이 남았거나 유인과 반격의 첫 판정과 직후 판정이 다릅니다.");
                return;
            }
        }
        scene.struck = true;
        scene.whenHit = Clock::now();
        return;
    }
    if (std::chrono::duration<double>(Clock::now() - scene.whenHit).count() < (leech ? 1.4 : 0.45)) return;
    if (leech) {
        const double extra = PassiveRuntime::OverflowLife(*snap, player);
        const double expected = maximum * 0.01 * (1.0 + snap->passiveAilments.lifeLeechRateIncPct / 100.0) *
            (1.0 + snap->passiveAilments.incLifeRecoveryPct / 100.0);
        const double remainder = PassiveRuntime::ResolveLifeLoss(*snap, player, extra * 0.25, 2.0, false, gen);
        const double balance = PassiveRuntime::OverflowLife(*snap, player);
        const bool ok = extra > 0.0 && std::abs(extra - expected) < 0.02 && remainder == 0.0 &&
            std::abs(balance - extra * 0.50) < 1.e-6;
        if (CheckChoiceTrial(ok, std::format("충만 시 최대치 5% 흡수 입력. 초과 {:.3f}, 예상 {:.3f}, 지속 손실 뒤 {:.3f}.",
            extra, expected, balance))) NextFirstInstall(Step::Feint);
    } else {
        const auto count = snap->charges[Core::Index(Core::ChargeKind::Frenzy)];
        if (CheckChoiceTrial(count == 1, std::format("초과분 회수, 튕겨내기 2회 판정 중 첫 회만 성공, 격분 충전 {}.", count)))
            NextFirstInstall(Step::Pathfinder);
    }
}

void TickChoiceCombat(RE::PlayerCharacter* player, double elapsed)
{
    auto& scene = g_choices;
    const bool blood = g_firstInstall.step == FirstInstallStep::Blood;
    const bool zap = g_firstInstall.step == FirstInstallStep::Zap;
    if (!SaveLoad::IsTestSessionOpen() || !ModState::AllowsGameplay() || !g_cfg.choiceTrial || elapsed > 15.0) {
        FinishAndScheduleQuit("전직 전투 시험 시간 초과 또는 세션 종료.");
        return;
    }
    if (!scene.spawned) {
        if (elapsed < 0.5) return;
        scene.target = SpawnNpcInFrontOfPlayer(player, kGemsTargetNpcId, 100, 0, 12000, true);
        scene.spawned = true;
        return;
    }
    const auto ptr = scene.target.get();
    const auto snap = g_statEngine->GetSnapshot();
    if (!ptr || !ptr->Is3DLoaded() || !snap || !HoldHostileTestActors(player, { scene.target })) return;
    const auto id = ptr->GetFormID();
    // AE 1.6.629+ changes the ActorValueOwner base offset. Always use the runtime cast.
    const auto* values = ptr->AsActorValueOwner();
    if (!values) {
        FinishAndScheduleQuit("시험 표적의 체력 정보를 읽지 못했습니다.");
        return;
    }
    const float hp = values->GetActorValue(RE::ActorValue::kHealth);
    const auto now = Clock::now();
    if (!scene.struck) {
        scene.struck = true;
        scene.targetId = id;
        scene.whenHit = now;
        scene.beforeHp = hp;
        if (blood) {
            // One ordinary physical hit on the disposable actor. Read the actual post-difficulty HP delta.
            const bool sent = SkillExecution::DealDirectSkillDamage(ptr.get(), 160.0, Core::DamageType::Physical,
                true, true, false, 1.0, nullptr, nullptr, snap.get(), false);
            const auto lost = hp - values->GetActorValue(RE::ActorValue::kHealth);
            const double pool = BloodLossRuntime::AmountForTest(id);
            const bool ok = sent && lost > 0 && pool > 0.0 && std::abs(lost * 0.2 - pool) < 0.05;
            if (!CheckChoiceTrial(ok, std::format("GRNT 재로드 후 물리 명중. 전송={}, 실제 체력 손실={:.3f}, 혈손실={:.3f}.",
                sent, lost, pool))) return;
            // Keep this actor alive until refund, so the next step can check the accumulated loss was dropped.
            ptr->StopCombat();
            NextFirstInstall(FirstInstallStep::Sand);
        } else if (zap) {
            // Simulate one linked Slam contact, followed by a real charging callback. No extra save.
            BladePillarRuntime::ObserveForTest(id);
            BladePillarRuntime::OnSlam(ptr.get(), 140.0);
            const auto end = ptr->GetPosition() + RE::NiPoint3{0.0f, 0.0f, 56.0f};
            BladePillarRuntime::OnLightningBeam(player->GetPosition(), end);
            const auto probe = BladePillarRuntime::ReadForTest();
            LogInfo(std::format("강타 반경 140, 생성={}, 충전={}.", probe.created, probe.charged));
        } else {
            SandDiskRuntime::ObserveForTest(id);
            Core::DamagePacket hit;
            const double amount = Core::MapSystem::PoiseThreshold(snap->exileLevel) * 100.0;
            hit.byType[static_cast<std::size_t>(Core::DamageType::Physical)] = { amount, amount };
            const auto res = AilmentRuntime::ApplyPlayerHitAilments(ptr.get(), hit, false, AilmentRuntime::HitKind::Attack);
            LogInfo(std::format("기절 판정={}, 공격 기초={:.3f}, 기절 입력={:.3f}, 표적 체력={:.3f}.",
                res.appliedHeavyStun, snap->grantedAttackBase.TotalAverage(), amount, hp));
            if (!res.appliedHeavyStun) FinishAndScheduleQuit("강한 기절이 발생하지 않았습니다.");
        }
        return;
    }
    if (zap) {
        if (std::chrono::duration<double>(now - scene.whenHit).count() < 1.15) return;
        const auto blade = BladePillarRuntime::ReadForTest();
        const bool passed = blade.target == id && blade.created == 2 && blade.charged == 2 &&
            blade.eruptions > 0 && blade.zaps > 0 && blade.remaining == 2 && snap->nearbyBlades == 2 &&
            hp < scene.beforeHp && blade.damage > 0;
        if (!CheckChoiceTrial(passed, std::format("칼날 생성={}, 충전={}, 주변={}, 분출 명중={}, 방전 명중={}, 체력={:.2f}→{:.2f}.",
            blade.created, blade.charged, snap->nearbyBlades, blade.eruptions, blade.zaps, scene.beforeHp, hp))) return;
        ptr->StopCombat();
        QueueTestActorDelete(std::exchange(scene.target, {}));
        NextFirstInstall(FirstInstallStep::Restraint);
        return;
    }
    const auto probe = SandDiskRuntime::ReadForTest();
    if (std::chrono::duration<double>(now - scene.whenHit).count() < 2.0 || probe.remaining) return;
    const bool ok = probe.target == id && probe.created == 1 && probe.hits > 0 && probe.hits <= 9 &&
        hp < scene.beforeHp && probe.dealt > 0;
    if (!CheckChoiceTrial(ok, std::format("사구의 모래. 원반={}, 명중={}, 난이도 전 피해={:.2f}, 체력={:.2f}→{:.2f}.",
        probe.created, probe.hits, probe.dealt, scene.beforeHp, hp))) return;
    SandDiskRuntime::ObserveForTest(0);
    ptr->StopCombat();
    NextFirstInstall(FirstInstallStep::Blades);
}
