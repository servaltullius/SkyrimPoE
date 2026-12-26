// Included by AutoTest.cpp in its protected load/probe session.
enum class PassiveStep { Baseline, Nearby, Hit, Expire, LowPlayer, LowTarget, Kill, KillExpire, Resources, Ailments, Restore, Shield, Block, BlockExpire, Dual, Channel, Stagger, Unequipped, Cast, CastFour, CastEight };
constexpr std::array kPassiveChecks{
    "P3bTree", "P3bNearby", "P3bCompanion", "P3bOutgoing", "P3bIncoming", "P3bExpire",
    "P3bLowPlayer", "P3bLowTarget", "P3bKill", "P3bKillExpire", "P3bResources", "P3bAilments",
    "P3bRecovery", "P3bShield", "P3bDual", "P3bUnequip", "P3bAllyDamage", "P3bRare",
    "P3bLeaveRadius", "P3bHerald", "P3bChannel", "P3bStagger", "P3bCast", "P3bCastFour", "P3bCastEight", "P3bElements", "P3bRechargeStart", "P3bBlock", "P3bBlockExpire"
};
// 전투를 걸어도 적대가 되지 않는 표적은 공격성을 채워 다시 건다. 적대가 된 표적은 제자리에 있게 AI를 끈다. 모두 적대면 true.
bool HoldHostileTestActors(RE::PlayerCharacter* player, const std::vector<RE::ActorHandle>& handles)
{
    MakeProbeTargetsHostile(player, handles);
    bool ready = true;
    for (const auto& handle : handles) {
        const auto actor = handle.get();
        if (!actor || actor->IsDead()) continue;
        if (actor->IsHostileToActor(player)) actor->EnableAI(false);
        else ready = false;
    }
    return ready;
}

struct PassiveScene
{
    PassiveStep step = PassiveStep::Baseline;
    Clock::time_point since{};
    std::vector<RE::ActorHandle> enemies;
    RE::ActorHandle companion;
    std::shared_ptr<const Core::StatSnapshot> baseline;
    std::array<bool, kPassiveChecks.size()> checked{};
    double normalHit = 0;
    double allyHit = 0;
    double fullEsRate = 0;
    double fullManaSpeed = 0;
    bool sawRecharge = false;
    bool blockInput = false;
    bool gainedShield = false;
    bool raisedShield = false;
    double lastBlockAttempt = -1;
    double spellSpeedBefore = 0;
    double spellAttackBefore = 0;
    unsigned incomingAttempts = 0;
    unsigned staggerFrame = 0;
};
PassiveScene g_passive;

int PassiveExpectedChecks() { return static_cast<int>(kPassiveChecks.size()); }

void PassiveResult(std::size_t index, bool ok, const std::string& detail)
{
    if (!std::exchange(g_passive.checked[index], true)) Check(kPassiveChecks[index], ok, detail);
}

// 주변 관찰에서 빠진 액터가 있으면 이유를 남긴다(거리·3D·적대·고처리 목록).
std::string DescribePassiveActors(RE::PlayerCharacter* player)
{
    std::string out;
    const auto* lists = RE::ProcessLists::GetSingleton();
    auto handles = g_passive.enemies;
    handles.push_back(g_passive.companion);
    for (const auto& handle : handles) {
        const auto actor = handle.get();
        if (!actor) { out += " [없음]"; continue; }
        const bool high = lists && std::ranges::find(lists->highActorHandles, handle) != lists->highActorHandles.end();
        out += std::format(" [{:.0f}{}{}{}]", actor->GetPosition().GetDistance(player->GetPosition()),
            actor->Is3DLoaded() ? "" : " 3D없음", actor->IsHostileToActor(player) ? " 적대" : "", high ? "" : " 저처리");
    }
    return out;
}

void FinishPassiveScenes(const std::string& reason)
{
    if (g_passive.blockInput) MeleeProbe::SendAttackButton(false, 0.0f, 1.0f);
    if (SaveLoad::IsTestSessionOpen() && IsPlayerReadyInWorld()) {
        CycloneRuntime::SetAutoTestHeld(false);
        if (CycloneRuntime::IsActive()) CycloneRuntime::StopNowOnMainThread(RE::PlayerCharacter::GetSingleton());
        QueueTestActorDeletes(g_passive.enemies);
        QueueTestActorDelete(g_passive.companion);
        RestoreSpellsOutsiders();
    }
    for (std::size_t i = 0; i < kPassiveChecks.size(); ++i) PassiveResult(i, false, reason);
}

void NextPassive(PassiveStep step)
{
    g_passive.step = step;
    g_passive.since = Clock::now();
}

bool BeginPassiveScenes(RE::PlayerCharacter* player)
{
    g_passive = {};
    if (!g_treeData || g_treeData->Generation() != 1 || !g_statEngine || !SaveLoad::IsTestSessionOpen()) {
        FinishAndScheduleQuit("세대 1 트리, 스탯 엔진, 보호 세션을 확인하세요.");
        return false;
    }
    constexpr std::array lines{
        "12% increased Damage while your Companion is in your Presence",
        "25% increased Attack Damage while Surrounded",
        "20% increased Armour if you have been Hit Recently",
        "20% increased Evasion Rating if you have Hit an Enemy Recently",
        "10% increased Damage if you've dealt a Critical Hit Recently",
        "3% increased Movement Speed if you've Killed Recently",
        "30% increased Damage with Hits against Enemies that are on Low Life",
        "30% increased Melee Damage when on Full Life",
        "+10 to maximum Energy Shield",
        "12% increased Cast Speed while on Full Mana",
        "40% more Energy Shield Recharge Rate while on Low Energy Shield",
        "Regenerate 1% of maximum Life per second while affected by any Damaging Ailment",
        "+500 to Armour while Frozen",
        "10% increased Cast Speed while Chilled",
        "50% increased Evasion Rating if Energy Shield Recharge has started in the past 2 seconds",
        "3% increased Attack Speed while holding a Shield",
        "15% increased Attack Critical Hit Chance while Dual Wielding",
        "Allies in your Presence deal 8% increased Damage",
        "Gain 10 Energy Shield when you Block",
        "25% increased Chance to Block if you've Blocked with a raised Shield Recently",
        "1% increased Movement Speed for each time you've Blocked in the past 10 seconds",
        "50% increased Armour while Bleeding",
        "4% increased Attack Speed while a Rare or Unique Enemy is in your Presence",
        "12% increased Damage while affected by a Herald",
        "8% increased Armour, Evasion and Energy Shield while Channelling",
        "Regenerate 3% of maximum Life over 1 second when Stunned",
        "30% increased Attack Damage if you've Cast a Spell Recently",
        "4% increased Cast Speed for each different Spell you've Cast in the last eight seconds"
    };
    std::vector<std::uint32_t> nodes;
    for (const auto line : lines) {
        std::optional<std::uint32_t> selected;
        std::size_t fewestLines = std::numeric_limits<std::size_t>::max();
        for (const auto& [id, node] : g_treeData->AllNodes()) {
            if (node.deferred || std::ranges::find(node.stats, line) == node.stats.end()) continue;
            if (!selected || node.stats.size() < fewestLines || (node.stats.size() == fewestLines && id < *selected)) {
                selected = id;
                fewestLines = node.stats.size();
            }
        }
        if (!selected) {
            FinishAndScheduleQuit(std::format("시험 패시브 문장을 찾을 수 없습니다. 팩 버전 확인: {}", line));
            return false;
        }
        nodes.push_back(*selected);
    }
    std::ranges::sort(nodes);
    nodes.erase(std::unique(nodes.begin(), nodes.end()), nodes.end());
    SaveLoad::UpdateState([&](PersistentState& state) {
        state.exileLevel = 60;
        state.tree = {};
        state.activeAuraMask = 0;
        auto& cyclone = state.slots[7];
        cyclone.occupied = true;
        cyclone.linkedAttackSlot = -1;
        cyclone.gem = Core::GemInstance{.instanceId = state.nextGemInstanceId++, .gemId = "gem.Cyclone", .level = 1, .socketCount = 2};
        (void)Core::PassiveTree::SelectClass(*g_treeData, state.tree, 0);
        state.tree.allocatedNodes = nodes;
    });
    SaveLoad::SyncStateToStatEngine();
    const auto snap = SaveLoad::RebuildStatSnapshot();
    const bool prepared = snap && snap->exileLevel == 60 && snap->passiveAilments.conditional;
    PassiveResult(0, prepared, std::format("입력 {}, 격리된 시험 트리에 {}개 할당. 세대·클래스·팩 확인.",
        g_cfg.baselineSave, nodes.size()));
    if (!prepared) { FinishAndScheduleQuit("시험 트리 준비 실패"); return false; }
    MoveSpellsAlliesBehind(player, true);
    player->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kHealth, player->GetActorValueMax(RE::ActorValue::kHealth));
    if (auto* equip = RE::ActorEquipManager::GetSingleton()) UnequipPlayerHandsForGate(player, equip);
    player->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kMagicka, player->GetActorValueMax(RE::ActorValue::kMagicka));
    NextPassive(PassiveStep::Baseline);
    return true;
}

double PassiveSpellHit(RE::Actor* target, const Core::StatSnapshot& snap, double amount, bool critical)
{
    Core::TriggeredSpellCast cast;
    cast.exileLevel = snap.exileLevel;
    cast.effectiveCritChancePct = critical ? 100.0 : 0.0;
    cast.critMultiplierPct = 200;
    cast.poeBaseHitDamage.byType[0] = {amount, amount};
    Core::DamageTypeValues more;
    more.fill(1);
    Core::ConvertPassiveHitDamage(cast.poeBaseHitDamage, snap.passiveAilments, false, {}, {}, more, false,
        &cast.targetAilmentHitDamage);
    Core::TargetAilmentHitDamage basis;
    const auto hit = RollSpellHit(cast, 0.5, 0.5, 1, basis);
    auto* values = target->AsActorValueOwner();
    const double before = values->GetActorValue(RE::ActorValue::kHealth);
    if (hit.isCrit != critical || !DealSpellHit(target, hit, Core::DamageType::Physical, true, basis)) return 0;
    return before - values->GetActorValue(RE::ActorValue::kHealth);
}

double PassiveAllyHit(RE::Actor* ally, RE::Actor* target)
{
    auto* av = target->AsActorValueOwner();
    // 표적이 막거나 피하면 피해가 0이므로 몇 번 더 때린다.
    for (int i = 0; i < 5; ++i) {
        const double before = av->GetActorValue(RE::ActorValue::kHealth);
        SkillExecution::DealWeaponHit(ally, target, false);
        if (const double dealt = before - av->GetActorValue(RE::ActorValue::kHealth); dealt > 0.0) return dealt;
    }
    return 0.0;
}

bool EquipPassiveTrial(RE::PlayerCharacter* player, bool dual)
{
    auto* equip = RE::ActorEquipManager::GetSingleton();
    auto* sword = RE::TESForm::LookupByID<RE::TESObjectWEAP>(kIronSwordId);
    auto* shield = RE::TESForm::LookupByID<RE::TESObjectARMO>(kIronShieldId);
    auto* dagger = RE::TESForm::LookupByID<RE::TESObjectWEAP>(kIronDaggerId);
    auto* left = RE::TESForm::LookupByID<RE::BGSEquipSlot>(kLeftHandSlotId);
    auto* right = RE::TESForm::LookupByID<RE::BGSEquipSlot>(kRightHandSlotId);
    if (!equip || !sword || !shield || !dagger || !left || !right) return false;
    UnequipPlayerHandsForGate(player, equip);
    if (!dual) {
        for (RE::TESBoundObject* obj : std::array<RE::TESBoundObject*, 3>{sword, shield, dagger})
            player->AddObjectToContainer(obj, nullptr, 1, nullptr);
    }
    equip->EquipObject(player, sword, nullptr, 1, right, false, true, false, true);
    if (dual) equip->EquipObject(player, dagger, nullptr, 1, left, false, true, false, true);
    else equip->EquipObject(player, shield, nullptr, 1, nullptr, false, true, false, true);
    return true;
}

void TickPassiveScenes(RE::PlayerCharacter* player)
{
    const double elapsed = std::chrono::duration<double>(Clock::now() - g_passive.since).count();
    if (elapsed < 0.75) return;  // allow the 0.25s scan and the following snapshot publication
    const auto snap = g_statEngine->GetSnapshot();
    if (!snap) { FinishAndScheduleQuit("스탯 스냅숏 누락"); return; }
    auto& scene = g_passive;
    const auto& p = snap->passiveAilments;
    if (scene.baseline && scene.step >= PassiveStep::Resources && scene.step <= PassiveStep::Restore) {
        const auto baseEv = scene.baseline->passiveAilments.incEvasionPct;
        scene.sawRecharge |= p.incEvasionPct == baseEv + 50;
    }
    if (scene.step == PassiveStep::Baseline) {
        if (g_esPool && g_esPool->Snapshot().current < g_esPool->Snapshot().max) {
            g_esPool->Recover(g_esPool->Snapshot().max);
            scene.since = Clock::now();
            return;
        }
        if (elapsed < Core::kRecentlySeconds + 1) return;
        scene.baseline = snap;
        // 몸이 겹치면 서로 밀려 반경 밖으로 나가므로 65 이상 떼어 놓는다.
        for (int i = 0; i < 6; ++i) {
            auto handle = SpawnNpcInFrontOfPlayer(player, kGemsTargetNpcId, 110.0f + 80 * (i / 3), 65.0f * (i % 3 - 1), 2000, true);
            if (handle.get()) scene.enemies.push_back(handle);
        }
        scene.companion = SpawnNpcInFrontOfPlayer(player, kNeutralNpcId, -110, 0, 0, false);
        if (scene.enemies.size() != 6 || !scene.companion.get()) {
            FinishAndScheduleQuit("시험 액터 생성 실패. 입력 세이브의 셀과 3D 로드 확인.");
            return;
        }
        if (const auto rare = scene.enemies.back().get())
            MonsterRuntime::ForcePromoteForTest(rare.get(), Core::MonsterRarity::Rare, 0);
        NextPassive(PassiveStep::Nearby);
        return;
    }
    const auto target = scene.enemies.front().get();
    if (!target && scene.step < PassiveStep::Kill) {
        FinishAndScheduleQuit("표적 핸들이 만료되었습니다.");
        return;
    }
    const auto& base = scene.baseline->passiveAilments;
    switch (scene.step) {
    case PassiveStep::Nearby: {
        const auto scan = PassiveRuntime::LastNearbySample();
        if (!HoldHostileTestActors(player, scene.enemies) && elapsed < 8) return;
        // 추종자 표시는 생성 직후 엔진이 지울 수 있어 관찰될 때까지 다시 준다.
        if (const auto actor = scene.companion.get(); actor && !actor->IsPlayerTeammate())
            actor->GetActorRuntimeData().boolBits.set(RE::Actor::BOOL_BITS::kPlayerTeammate);
        if ((scan.hostiles < Core::kSurroundedMinimum || p.incGlobalDamagePct < base.incGlobalDamagePct + 12 ||
                p.incAttackSpeedPct < base.incAttackSpeedPct + 4) && elapsed < 6) return;
        PassiveResult(1, scan.hostiles >= Core::kSurroundedMinimum && p.incAttackDamagePct >= base.incAttackDamagePct + 25,
            std::format("주변 적 {}, 관찰 {:.1f} us, 공격 피해 증가 {} → {}. 적 여섯과 추종자:{}.",
                scan.hostiles, scan.microseconds, base.incAttackDamagePct, p.incAttackDamagePct, DescribePassiveActors(player)));
        PassiveResult(17, p.incAttackSpeedPct == base.incAttackSpeedPct + 4,
            std::format("희귀 적 진입 시 공격 속도 증가 {} → {}. 승격 프로필·거리 확인.", base.incAttackSpeedPct, p.incAttackSpeedPct));
        const bool companion = p.incGlobalDamagePct >= base.incGlobalDamagePct + 12;
        PassiveResult(2, companion, std::format("추종자 진입 시 피해 증가 {} → {}, 추종자 거리 {:.0f}. 동료 플래그·존재감 반경 확인.",
            base.incGlobalDamagePct, p.incGlobalDamagePct, scene.companion.get() ?
                scene.companion.get()->GetPosition().GetDistance(player->GetPosition()) : -1.0f));
        if (const auto actor = scene.companion.get()) {
            if (const auto allyTarget = scene.enemies.back().get()) scene.allyHit = PassiveAllyHit(actor.get(), allyTarget.get());
            auto spot = player->GetPosition(); spot.x += 1500;
            actor->SetPosition(spot, true);
        }
        PassiveSpellHit(target.get(), *snap, 10, true);
        SkillExecution::DealWeaponHit(target.get(), player, false);
        g_esPool->Recover(g_esPool->Snapshot().max);  // 보호막이 있을 때의 회피 노드가 같이 꺼지지 않게 한다.
        NextPassive(PassiveStep::Hit);
        break;
    }
    case PassiveStep::Hit: {
        if (const auto ally = scene.companion.get(); ally && scene.enemies.back().get()) {
            const auto allyTarget = scene.enemies.back().get();
            allyTarget->SetPosition(ally->GetPosition(), true);
            const auto outside = PassiveAllyHit(ally.get(), allyTarget.get());
            PassiveResult(16, outside > 0 && std::abs(scene.allyHit - 1.08 * outside) <= std::max(0.02, 0.02 * outside),
                std::format("같은 아군의 범위 안/밖 피해 {:.3f}/{:.3f}. 공격 굴림·아군 식별·거리 확인.", scene.allyHit, outside));
            QueueTestActorDelete(scene.companion);  // 따라다니며 뒤 장면의 존재감 조건을 켜지 않게 한다.
        }
        const bool outgoing = p.incGlobalDamagePct == base.incGlobalDamagePct + 10 &&
            p.incEvasionPct >= base.incEvasionPct + 20;
        PassiveResult(3, outgoing, std::format("치명타·적중 및 동료 이탈 뒤 피해 증가 {}, 회피 증가 {}. 적중 확정·동료 이동 확인.",
            p.incGlobalDamagePct, p.incEvasionPct));
        if (p.incArmourPct < base.incArmourPct + 20 && scene.incomingAttempts++ < 3) {
            SkillExecution::DealWeaponHit(target.get(), player, false);
            g_esPool->Recover(g_esPool->Snapshot().max);
            scene.since = Clock::now();
            return;
        }
        PassiveResult(4, p.incArmourPct >= base.incArmourPct + 20, std::format("피격 뒤 방어도 증가 {} → {}. 회피·막기 확인.",
            base.incArmourPct, p.incArmourPct));
        NextPassive(PassiveStep::Expire);
        break;
    }
    case PassiveStep::Expire:
        if (elapsed < Core::kRecentlySeconds + 1) return;
        PassiveResult(5, p.incGlobalDamagePct == base.incGlobalDamagePct &&
            (p.incEvasionPct == base.incEvasionPct || p.incEvasionPct == base.incEvasionPct + 50) &&  // 깎인 보호막이 막 재충전을 시작하면 50%가 더 붙는다.
            p.incArmourPct == base.incArmourPct, std::format(
            "치명타·적중·피격 4초 만료 후 피해 {} → {}, 회피 {} → {}, 방어도 {} → {}(기대 같음). 추가 타격이나 메뉴 정지 확인.",
            base.incGlobalDamagePct, p.incGlobalDamagePct, base.incEvasionPct, p.incEvasionPct, base.incArmourPct, p.incArmourPct));
        {
            auto* av = player->AsActorValueOwner();
            const auto hp = RE::ActorValue::kHealth;
            av->DamageActorValue(hp, std::max(0.0f, av->GetActorValue(hp) - 0.20f * player->GetActorValueMax(hp)));
        }
        NextPassive(PassiveStep::LowPlayer);
        break;
    case PassiveStep::LowPlayer: {
        PassiveResult(6, p.incMeleeDamagePct == base.incMeleeDamagePct - 30,
            std::format("플레이어 생명을 낮춘 뒤 근접 피해 증가 {} → {}. 최대 생명·재생 확인.", base.incMeleeDamagePct, p.incMeleeDamagePct));
        player->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kHealth, player->GetActorValueMax(RE::ActorValue::kHealth));
        scene.normalHit = PassiveSpellHit(target.get(), *snap, 10, false);
        auto* av = target->AsActorValueOwner();
        av->DamageActorValue(RE::ActorValue::kHealth, std::max(0.0f, av->GetActorValue(RE::ActorValue::kHealth) -
            target->GetActorValueMax(RE::ActorValue::kHealth) * 0.25f));
        NextPassive(PassiveStep::LowTarget);
        break;
    }
    case PassiveStep::LowTarget: {
        const double low = PassiveSpellHit(target.get(), *snap, 10, false);
        PassiveResult(7, scene.normalHit > 0 && std::abs(low - scene.normalHit * 1.3) <= std::max(0.02, scene.normalHit * 0.03),
            std::format("같은 표적·같은 비치명타의 일반/낮은 생명 피해 {:.3f}/{:.3f}. 적 ES·완화·적중 직전 생명 확인.", scene.normalHit, low));
        PassiveSpellHit(target.get(), *snap, 1000000, false);
        NextPassive(PassiveStep::Kill);
        break;
    }
    case PassiveStep::Kill:
        if (snap->incMovementSpeedPct < scene.baseline->incMovementSpeedPct + 3 && elapsed < 8) return;
        PassiveResult(8, snap->incMovementSpeedPct >= scene.baseline->incMovementSpeedPct + 3,
            std::format("처치 후 이동 속도 증가 {}. 처치 보상·결정타 주체 확인.", snap->incMovementSpeedPct));
        NextPassive(PassiveStep::KillExpire);
        break;
    case PassiveStep::KillExpire:
        if (elapsed < Core::kRecentlySeconds + 1) return;
        PassiveResult(9, snap->incMovementSpeedPct == scene.baseline->incMovementSpeedPct, "처치 4초 후 이동 속도 원복 확인.");
        if (!g_esPool || g_esPool->Snapshot().max <= 0) { FinishAndScheduleQuit("시험용 보호막의 최대치와 장비 동기화를 확인하세요."); break; }
        for (const auto& handle : scene.enemies) {
            if (const auto actor = handle.get(); actor && !actor->IsDead()) {
                auto outside = actor->GetPosition();
                outside.x = player->GetPositionX() + 1600;
                actor->SetPosition(outside, true);
            }
        }
        scene.fullEsRate = snap->esRechargeRateMult;
        scene.fullManaSpeed = p.incCastSpeedPct;
        (void)g_esPool->AbsorbDamage(g_esPool->Snapshot().max, 1, false);
        player->AsActorValueOwner()->DamageActorValue(RE::ActorValue::kMagicka, player->GetActorValueMax(RE::ActorValue::kMagicka));
        NextPassive(PassiveStep::Resources);
        break;
    case PassiveStep::Resources:
        PassiveResult(18, p.incAttackDamagePct == base.incAttackDamagePct && p.incAttackSpeedPct == base.incAttackSpeedPct,
            "희귀 적과 주변 적을 반경 밖으로 이동한 뒤 둘러싸임·희귀 적 속도 해제. 다른 적 유입 확인.");
        PassiveResult(10, std::abs(snap->esRechargeRateMult - scene.fullEsRate * 1.4) < 1e-6 &&
            p.incCastSpeedPct == scene.fullManaSpeed - 12, std::format("보호막 소진 뒤 재충전 배율 {:.3f}, 마나 소진 뒤 시전 속도 증가 {}. 예약·재충전 지연 확인.",
                snap->esRechargeRateMult, p.incCastSpeedPct));
        for (const auto kind : {Core::AilmentKind::Bleed, Core::AilmentKind::Ignite, Core::AilmentKind::Shock,
                               Core::AilmentKind::Chill, Core::AilmentKind::Freeze})
            (void)AilmentRuntime::TryApplyEnemyAilmentToPlayer(kind, 1);
        NextPassive(PassiveStep::Ailments);
        break;
    case PassiveStep::Ailments:
        PassiveResult(25, p.flatArmour == base.flatArmour + 500 && p.incManaRegenPct == base.incManaRegenPct + 30 &&
            p.incLifeRegenPct == base.incLifeRegenPct + 30 && p.incCastSpeedPct == scene.fullManaSpeed - 12 + 10,
            std::format("동결 방어도 {}, 감전 마나 재생 {}, 점화 생명 재생 {}, 냉각 시전 속도 {}. 상태 면역·호신부·마나 확인.",
                p.flatArmour, p.incManaRegenPct, p.incLifeRegenPct, p.incCastSpeedPct));
        PassiveResult(11, p.incArmourPct == base.incArmourPct + 50 && p.percentLifeRegen == base.percentLifeRegen + 1,
            std::format("출혈 중 방어도 증가 {}, 초당 생명 재생 {}%. 출혈 면역·정화 호신부 확인.", p.incArmourPct, p.percentLifeRegen));
        player->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kMagicka, player->GetActorValueMax(RE::ActorValue::kMagicka));
        NextPassive(PassiveStep::Restore);
        break;
    case PassiveStep::Restore:
        if (elapsed < 15 && (AilmentRuntime::GetPlayerAilmentTimers().bleed > 0 || g_esPool->Snapshot().current < g_esPool->Snapshot().max)) break;
        PassiveResult(26, scene.sawRecharge && p.incEvasionPct == base.incEvasionPct,
            "보호막 재충전 시작 후 회피 증가 50%와 2초 뒤 원복 확인. 재충전을 방해하는 지속 피해 확인.");
        PassiveResult(12, snap->esRechargeRateMult == scene.fullEsRate && p.incCastSpeedPct == scene.fullManaSpeed &&
            p.percentLifeRegen == base.percentLifeRegen && p.incArmourPct == base.incArmourPct,
            "마나·보호막 회복 및 출혈 만료 뒤 재충전·시전·재생·방어도 원복. 새 피격 확인.");
        if (!EquipPassiveTrial(player, false)) { FinishAndScheduleQuit("시험 장비 폼 확인"); break; }
        SetUpMeleeHeralds();
        NextPassive(PassiveStep::Shield);
        break;
    case PassiveStep::Shield:
        PassiveResult(19, snap->poe2HeraldActive && p.incGlobalDamagePct == base.incGlobalDamagePct + 12,
            std::format("전령 유효 예약 0x{:X}, 피해 증가 {}. 정신력·무기 요구치 확인.", snap->effectiveActiveAuraMask, p.incGlobalDamagePct));
        PassiveResult(13, p.incAttackSpeedPct == base.incAttackSpeedPct + 3,
            std::format("철제 방패 장착 뒤 공격 속도 증가 {}. 왼손 방패 장착 확인.", p.incAttackSpeedPct));
        player->DrawWeaponMagicHands(true);
        if (const auto attacker = scene.enemies.back().get())
            attacker->SetPosition(SpellsPointAtYaw(player->GetPosition(), player->GetAngleZ(), 100.0f, 0.0f, 4.0f), true);
        MeleeProbe::SendAttackButton(false, 1.0f, 0.0f);
        scene.blockInput = true;
        NextPassive(PassiveStep::Block);
        break;
    case PassiveStep::Block: {
        if (p.incBlockChancePct == base.incBlockChancePct && elapsed < 24) {
            if (elapsed - scene.lastBlockAttempt < 0.35) break;
            scene.lastBlockAttempt = elapsed;
            MeleeProbe::SendAttackButton(false, 1.0f, static_cast<float>(elapsed));
            player->AsActorState()->actorState2.wantBlocking = 1;  // 왼손 입력을 다른 모드가 바꿔도 막기 자세로 시험한다.
            if (!player->IsBlocking()) (void)player->NotifyAnimationGraph("blockStart");
            if (const auto attacker = scene.enemies.back().get(); attacker) {
                RestorePlayerVitals(player, true, true);
                (void)g_esPool->AbsorbDamage(g_esPool->Snapshot().max, 1, false);
                SkillExecution::DealWeaponHit(attacker.get(), player, false);
                scene.gainedShield |= g_esPool->Snapshot().current > 0;
                scene.raisedShield |= player->IsBlocking();
            }
            break;
        }
        PassiveResult(27, scene.gainedShield && p.incBlockChancePct == base.incBlockChancePct + 25 &&
            p.incMovementSpeedPct > base.incMovementSpeedPct,
            std::format("막기 확률 {:.1f}%, 방패 올림 {}, 방패 막기 후 보호막 획득 {}, 막기 증가 {}, 이동 속도 증가 {}. 방패 올림·막기 굴림 확인.",
                snap->attackBlockChance, scene.raisedShield, scene.gainedShield, p.incBlockChancePct, p.incMovementSpeedPct));
        MeleeProbe::SendAttackButton(false, 0.0f, static_cast<float>(elapsed));
        scene.blockInput = false;
        if (const auto attacker = scene.enemies.back().get()) {
            auto outside = player->GetPosition();
            outside.x += 1600;
            attacker->SetPosition(outside, true);
        }
        NextPassive(PassiveStep::BlockExpire);
        break;
    }
    case PassiveStep::BlockExpire:
        if (elapsed < Core::kBlockCountWindow + 1) break;
        PassiveResult(28, p.incBlockChancePct == base.incBlockChancePct && p.incMovementSpeedPct == base.incMovementSpeedPct,
            "10초 후 방패 막기와 최근 막은 횟수의 보너스 원복. 추가 타격 확인.");
        if (!EquipPassiveTrial(player, true)) { FinishAndScheduleQuit("쌍수 장착 슬롯 확인"); break; }
        NextPassive(PassiveStep::Dual);
        break;
    case PassiveStep::Dual:
        PassiveResult(14, p.incAttackCritChancePct == base.incAttackCritChancePct + 15,
            std::format("철검·단검 쌍수 뒤 공격 치명타 확률 증가 {}. 왼손 무기 장착 확인.", p.incAttackCritChancePct));
        player->DrawWeaponMagicHands(true);
        RestorePlayerVitals(player, true, true);
        NextPassive(PassiveStep::Channel);
        break;
    case PassiveStep::Channel:
        if (!CycloneRuntime::IsActive() && elapsed < 4) {
            (void)CycloneRuntime::TryStartForAutoTest(player);
            break;
        }
        if (CycloneRuntime::IsActive() && p.incArmourAndEvasionPct == base.incArmourAndEvasionPct && elapsed < 4) break;
        PassiveResult(20, CycloneRuntime::IsActive() && p.incArmourAndEvasionPct == base.incArmourAndEvasionPct + 8 &&
            (p.incCastSpeedPct == base.incCastSpeedPct + 10 || p.incCastSpeedPct == base.incCastSpeedPct + 10 - 12),  // 가득 찬 마나 12%는 비용에 따라 꺼진다.
            std::format("사이클론 채널링·최근 공격 시 방어도 증가 {}, 시전 속도 증가 {}. 장비·공격 시작·매지카 확인.", p.incArmourAndEvasionPct, p.incCastSpeedPct));
        CycloneRuntime::SetAutoTestHeld(false);
        CycloneRuntime::StopNowOnMainThread(player);
        (void)player->SetGraphVariableFloat("staggerMagnitude", 0.85f);
        (void)player->NotifyAnimationGraph("staggerStart");
        NextPassive(PassiveStep::Stagger);
        break;
    case PassiveStep::Stagger:
        // 기절 뒤 1초만 켜지므로 켜질 때까지 비틀거림 표시를 다시 준다.
        if (p.percentLifeRegen != base.percentLifeRegen + 3 && elapsed < 3) {
            auto* state = player->AsActorState();
            state->actorState2.staggered = scene.staggerFrame++ % 4 != 0;
            break;
        }
        player->AsActorState()->actorState2.staggered = 0;
        PassiveResult(21, p.percentLifeRegen == base.percentLifeRegen + 3,
            std::format("경직 뒤 1초 생명 재생 {}%. 경직 면역·애니메이션 관찰 확인.", p.percentLifeRegen));
        UnequipPlayerHandsForGate(player, RE::ActorEquipManager::GetSingleton());
        SaveLoad::UpdateState([](PersistentState& state) { state.activeAuraMask = 0; });
        SaveLoad::SyncStateToStatEngine();
        RestorePlayerVitals(player, true, true);
        NextPassive(PassiveStep::Unequipped);
        break;
    case PassiveStep::Unequipped:
        if (elapsed < Core::kRecentlySeconds + 1) break;
        PassiveResult(15, p.incAttackCritChancePct == base.incAttackCritChancePct && p.incAttackSpeedPct == base.incAttackSpeedPct,
            "양손 해제 뒤 공격 속도·치명타가 기준값으로 복귀. 장비 동기화 확인.");
        scene.spellSpeedBefore = p.incCastSpeedPct;
        scene.spellAttackBefore = p.incAttackDamagePct;
        if (auto* caster = player->GetMagicCaster(RE::MagicSystem::CastingSource::kRightHand)) {
            for (const auto id : {kVanillaFirebolt, kVanillaIceSpike}) {
                if (auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(id))
                    caster->SpellCast(true, 0, spell);
            }
        }
        RestorePlayerVitals(player, true, true);
        NextPassive(PassiveStep::Cast);
        break;
    case PassiveStep::Cast:
        PassiveResult(22, p.incCastSpeedPct == scene.spellSpeedBefore + 8 && p.incAttackDamagePct == scene.spellAttackBefore + 30,
            std::format("서로 다른 손 주문 둘 뒤 시전 속도 증가 {}, 공격 피해 증가 {}. 시전 완료 훅과 주문 식별자 확인.",
                p.incCastSpeedPct, p.incAttackDamagePct));
        NextPassive(PassiveStep::CastFour);
        break;
    case PassiveStep::CastFour:
        if (elapsed < 4) break;
        PassiveResult(23, p.incCastSpeedPct == scene.spellSpeedBefore + 8 && p.incAttackDamagePct == scene.spellAttackBefore,
            "4초에 최근 시전 보너스 해제, 서로 다른 주문 수 유지. 추가 시전·메뉴 확인.");
        NextPassive(PassiveStep::CastEight);
        break;
    case PassiveStep::CastEight:
        if (elapsed < 4) break;
        PassiveResult(24, p.incCastSpeedPct == scene.spellSpeedBefore && p.incGlobalDamagePct == base.incGlobalDamagePct &&
            p.percentLifeRegen == base.percentLifeRegen, "8초 뒤 시전 속도 및 전령·경직 해제 뒤 피해·재생 기준값 확인.");
        FinishAndScheduleQuit("패시브 조건 시험 종료");
        break;
    default: break;
    }
}
