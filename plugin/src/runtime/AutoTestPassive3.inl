// The protected p4b_save session owns the allocation, target and resource changes for each scene.
constexpr double kPassive3BudgetSeconds = 240.0;
enum class Passive3Effect { Armour, Rage, Leech, Recoup, Impale };
struct Passive3Case
{
    const char* check;
    const char* line;
    Passive3Effect effect;
};
constexpr Passive3Case kPassive3Cases[]{
    {"P3b3ArmourBreak", "Break Armour equal to 10% of Hit Damage dealt", Passive3Effect::Armour},
    {"P3b3Rage", "Gain 1 Rage on Melee Hit", Passive3Effect::Rage},
    {"P3b3Leech", "20% of Spell Damage Leeched as Life", Passive3Effect::Leech},
    {"P3b3Recoup", "3% of Damage taken Recouped as Life", Passive3Effect::Recoup},
    {"P3b3Impale", "30% chance to Impale on Spell Hit", Passive3Effect::Impale},
};

struct Passive3Scene
{
    std::optional<Core::PassiveTreeState> originalTree;
    std::optional<double> originalLife;
    std::size_t index{};
    RE::ActorHandle target;
    Clock::time_point since{};
    double damagedLife{};
    bool selected{};
    bool struck{};
    bool observed{};
};
Passive3Scene g_passive3;

int Passive3ExpectedChecks() { return static_cast<int>(std::size(kPassive3Cases)); }

void ClearPassive3Scene()
{
    auto& scene = g_passive3;
    PassiveRuntime::ClearCombatResources();
    if (g_statEngine) g_statEngine->SetRage(0);
    if (const auto actor = scene.target.get()) {
        AilmentRuntime::OnActorReset(actor->GetFormID());
        QueueTestActorDelete(scene.target);
    }
    scene.target = {};
    if (scene.originalLife && SaveLoad::IsTestSessionOpen()) {
        if (auto* player = RE::PlayerCharacter::GetSingleton(); player && !player->IsDead()) {
            auto* values = player->AsActorValueOwner();
            values->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth,
                static_cast<float>(*scene.originalLife - values->GetActorValue(RE::ActorValue::kHealth)));
        }
    }
    scene.originalLife.reset();
}

void FinishPassive3Scenes(const std::string& reason)
{
    auto& scene = g_passive3;
    if (scene.originalTree) {
        ClearPassive3Scene();
        if (SaveLoad::IsTestSessionOpen()) {
            SaveLoad::UpdateState([&](PersistentState& state) { state.tree = *scene.originalTree; });
            PassiveRuntime::Reset();
            SaveLoad::SyncStateToStatEngine();
            (void)SaveLoad::RebuildStatSnapshot();
        }
        scene.originalTree.reset();
    }
    while (scene.index < std::size(kPassive3Cases)) Check(kPassive3Cases[scene.index++].check, false, reason);
}

bool BeginPassive3Scenes()
{
    g_passive3 = {};
    if (!SaveLoad::IsTestSessionOpen() || !g_treeData || g_treeData->Generation() != 1 || !g_statEngine) {
        FinishAndScheduleQuit("passive3 입력 세이브와 세대 1 팩을 확인하세요.");
        return false;
    }
    g_passive3.originalTree = SaveLoad::GetStateCopy().tree;
    return true;
}

void CompletePassive3Case(bool passed, const std::string& detail)
{
    auto& scene = g_passive3;
    Check(kPassive3Cases[scene.index].check, passed, detail);
    ClearPassive3Scene();
    scene.selected = scene.struck = scene.observed = false;
    if (++scene.index == std::size(kPassive3Cases)) {
        FinishAndScheduleQuit("패시브 3묶음 종료");
    }
}

void TickPassive3Scenes(RE::PlayerCharacter* player)
{
    auto& scene = g_passive3;
    const auto& trial = kPassive3Cases[scene.index];
    using enum Passive3Effect;
    if (!scene.selected) {
        const Core::PassiveNodeDef* selected = nullptr;
        for (const auto& [id, node] : g_treeData->AllNodes()) {
            if (std::ranges::find(node.stats, trial.line) == node.stats.end()) continue;
            if (!selected || node.stats.size() < selected->stats.size() ||
                (node.stats.size() == selected->stats.size() && id < selected->id)) selected = &node;
        }
        if (!selected || selected->deferred) {
            CompletePassive3Case(false, std::format("팩에서 적용 중인 시험 줄을 찾지 못함. {}", trial.line));
            return;
        }
        SaveLoad::UpdateState([&](PersistentState& state) {
            state.tree = {};
            (void)Core::PassiveTree::SelectClass(*g_treeData, state.tree, 0);
            state.tree.allocatedNodes = {selected->id};
        });
        SaveLoad::SyncStateToStatEngine();
        (void)SaveLoad::RebuildStatSnapshot();
        scene.target = SpawnNpcInFrontOfPlayer(player, kGemsTargetNpcId, 100, 0, 2000, false);
        scene.selected = true;
        scene.since = Clock::now();
        return;
    }

    const auto target = scene.target.get();
    const auto stats = g_statEngine->GetSnapshot();
    const double elapsed = std::chrono::duration<double>(Clock::now() - scene.since).count();
    if (!target || !target->Is3DLoaded() || !stats) {
        if (elapsed >= 8.0) CompletePassive3Case(false, "표적이나 스탯 스냅숏을 읽지 못함.");
        return;
    }
    const auto id = target->GetFormID();
    const auto generation = CombatHooks::CombatGeneration();
    const auto& p = stats->passiveAilments;
    auto* playerValues = player->AsActorValueOwner();
    if (!scene.struck) {
        scene.since = Clock::now();
        scene.struck = true;
        if (trial.effect == Armour || trial.effect == Rage) {
            const double armour = Core::EnemyArmourBreakThreshold(target->GetLevel());
            const double damage = trial.effect == Armour && p.armourBreakHitPct > 0.0 ? armour * 100.0 / p.armourBreakHitPct : 1.0;
            Core::DamagePacket hit;
            hit.byType[0] = {damage, damage};
            Core::SkillAilmentModifiers modifiers;
            modifiers.rageMeleeHit = trial.effect == Rage;
            (void)AilmentRuntime::ApplyPlayerHitAilments(target.get(), hit, false, AilmentRuntime::HitKind::Attack,
                0.0, false, 0.0, 0.0, 0.0, false, 0.0, modifiers);
        } else if (trial.effect == Leech || trial.effect == Recoup) {
            scene.originalLife = playerValues->GetActorValue(RE::ActorValue::kHealth);
            const auto damage = static_cast<float>(*scene.originalLife * 0.35);
            playerValues->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, -damage);
            scene.damagedLife = playerValues->GetActorValue(RE::ActorValue::kHealth);
            if (trial.effect == Recoup) {
                PassiveRuntime::RecordRecoup(player, *stats, { damage, 1.0, 0.0, 0.0, false });
            } else {
                AilmentRuntime::SpellHit spell;
                const double amount = stats->poeMaxLife * 0.35;
                spell.poeDamage.byType[0] = {amount, amount};
                spell.skyrimDamagePerPoe = Core::ConvertOffenseHit(1.0, stats->exileLevel, *g_dataPack, *g_config);
                spell.skyrimDamage = amount * spell.skyrimDamagePerPoe;
                if (!AilmentRuntime::DealSpellHit(target.get(), spell, Core::DamageType::Physical, true)) {
                    CompletePassive3Case(false, "흡수의 원천이 되는 주문 적중 실패.");
                }
            }
        } else {
            auto& impales = Core::ActiveEnemyImpales();
            constexpr double physicalSpell = 40.0;
            for (int i = 0; i < 48 && !impales.Active(); ++i) {
                MonsterRuntime::TryApplySpellImpale(target.get(), *stats, physicalSpell);
            }
            const auto attack = [&]() {
                return MonsterRuntime::ApplyPlayerHitToMonster(id, 10.0, Core::DamageType::Physical, false,
                    target.get(), 1.0, generation, nullptr, false, true, stats.get(), nullptr, true).remainingHealthDamage;
            };
            const double first = attack();
            const double second = attack();
            CompletePassive3Case(first > second && !impales.Active(), std::format("후속 공격 두 건의 피해 {:.2f}, {:.2f}.", first, second));
        }
        return;
    }

    bool active = false;
    bool passed = false;
    if (trial.effect == Armour || trial.effect == Rage) {
        active = trial.effect == Armour ? Core::ActiveEnemyArmourBreaks().IsFullyBroken(id, generation) : stats->rage > 0;
        scene.observed |= active;
        passed = scene.observed && !active;
    } else {
        passed = (trial.effect == Leech ? p.spellLifeLeechPct > 0.0 : p.lifeRecoupPct > 0.0) &&
            playerValues->GetActorValue(RE::ActorValue::kHealth) > scene.damagedLife + 0.05;
    }
    if (passed || elapsed >= 18.0) {
        CompletePassive3Case(passed, std::format("적용 관찰 {}, 현재 활성 {}, 경과 {:.2f}초.", scene.observed || passed, active, elapsed));
    }
}
