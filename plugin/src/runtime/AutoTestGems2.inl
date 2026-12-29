// The p4b_save session owns all combat state changed by these checks.
constexpr double kGems2BudgetSeconds = 340.0;
constexpr std::array kGems2Checks{
    "Gems2Multishot", "Gems2Pierce", "Gems2Aftershock", "Gems2RapidCasting",
    "Gems2Poison", "Gems2StormcallerActor", "Gems2StormcallerTerrain", "Gems2Plague",
};
enum class Gems2Trial : std::size_t { Multishot, Pierce, Aftershock, RapidCasting, Poison, StormcallerActor, StormcallerTerrain, Plague };

struct Gems2Scene
{
    std::optional<PersistentState> original;
    std::size_t index = 0;
    std::uint64_t world = 0;
    Clock::time_point since{};
    RE::ActorHandle target, other;
    RE::TESBoundObject* originalWeapon = nullptr;
    RE::TESObjectWEAP* equippedMace = nullptr;
    bool borrowedMace = false;
    bool started = false, struck = false;
    BowGemRuntime::BowGemEffectCount before;
    double originalHealth = 0.0, firstHitAt = 0.0;
};
Gems2Scene g_gems2;

int Gems2ExpectedChecks() { return static_cast<int>(kGems2Checks.size()); }

void RestoreGems2Scene()
{
    auto& scene = g_gems2;
    AilmentRuntime::SetAilmentRollTargetForTest(0, Core::AilmentKind::Count);
    NativeAttackRuntime::SetAftershockRollForTest(std::nullopt);
    BowGemRuntime::ResetStormcallerBolts();
    if (CurrentWorldEpoch() != scene.world) return;
    for (const auto& handle : {scene.target, scene.other}) {
        if (const auto actor = handle.get()) {
            AilmentRuntime::OnActorReset(actor->GetFormID());
            QueueTestActorDelete(handle);
        }
    }
    scene.target = scene.other = {};
    NativeAttackRuntime::Reset();
    if (auto* player = RE::PlayerCharacter::GetSingleton(); player && scene.equippedMace) {
        if (auto* manager = RE::ActorEquipManager::GetSingleton()) {
            if (scene.originalWeapon != scene.equippedMace) {
                manager->UnequipObject(player, scene.equippedMace, nullptr, 1, nullptr, false, true, false, true);
                if (scene.originalWeapon) manager->EquipObject(player, scene.originalWeapon, nullptr, 1, nullptr, false, true, false, true);
            }
            if (scene.borrowedMace) player->RemoveItem(scene.equippedMace, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            EquipmentSync::RefreshFromPlayerNow();
        }
        scene.equippedMace = nullptr;
        scene.borrowedMace = false;
    }
    if (scene.original && SaveLoad::IsTestSessionOpen()) {
        SaveLoad::UpdateState([&](PersistentState& state) {
            state.slots = scene.original->slots;
            state.tree = scene.original->tree;
            state.activeAuraMask = scene.original->activeAuraMask;
            state.inputAssignments = scene.original->inputAssignments;
            state.nextGemInstanceId = scene.original->nextGemInstanceId;
        });
        PassiveRuntime::Reset();
        SaveLoad::SyncStateToStatEngine();
        (void)SaveLoad::RebuildStatSnapshot();
    }
    scene.started = scene.struck = false;
}

void FinishGems2Scenes(const std::string& reason)
{
    if (g_gems2.original && g_gems2.started) RestoreGems2Scene();
    g_gems2.original.reset();
    while (g_gems2.index < kGems2Checks.size()) Check(kGems2Checks[g_gems2.index++], false, reason);
}

bool BeginGems2Scenes()
{
    g_gems2 = {};
    if (!SaveLoad::IsTestSessionOpen() || !g_dataPack || !g_statEngine || SaveLoad::WorldGemGeneration() != 1) {
        FinishAndScheduleQuit("gems2에는 세대 1 팩과 p4b_save 보호 세션이 필요합니다.");
        return false;
    }
    g_gems2.original = SaveLoad::GetStateCopy();
    g_gems2.world = CurrentWorldEpoch();
    return true;
}

void CompleteGems2Scene(bool passed, const std::string& detail)
{
    auto& scene = g_gems2;
    Check(kGems2Checks[scene.index], passed, detail);
    if (scene.started) RestoreGems2Scene();
    if (++scene.index == kGems2Checks.size()) FinishAndScheduleQuit("새 젬 검증 종료");
}

Core::SkillSlot MakeGems2Slot(std::string_view root, std::string_view support, std::uint64_t& nextId)
{
    Core::SkillSlot slot{ .occupied = true, .gem = { .instanceId = nextId++, .gemId = std::string(root), .socketCount = 2 } };
    if (!support.empty()) slot.gem.socketedGems.push_back({ .instanceId = nextId++, .gemId = std::string(support) });
    return slot;
}

void TickGems2Scenes(RE::PlayerCharacter* player)
{
    auto& scene = g_gems2;
    if (!scene.original || CurrentWorldEpoch() != scene.world || scene.index >= kGems2Checks.size()) {
        FinishAndScheduleQuit("gems2 보호 세션이 종료됐습니다.");
        return;
    }
    using enum Gems2Trial;
    const auto trial = static_cast<Gems2Trial>(scene.index);
    const auto now = Clock::now();
    if (trial == Multishot || trial == Pierce) {
        std::uint64_t nextId = 1;
        const auto support = trial == Multishot ? "sup.Multishot2" : "sup.Pierce2";
        const auto slot = MakeGems2Slot("attack:Bow", support, nextId);
        auto shot = std::make_shared<Core::BowShotSnapshot>();
        shot->supports = Core::ComputeNativeAttackAugment(slot, *g_dataPack);
        Core::BowArrowFlight flight;
        flight.remainingPierce = shot->supports.pierceCount;
        Core::BowArrowHit primary{1, shot, flight, true};
        bool crit = false;
        const double damage = BowCombatRuntime::DamageScale(primary, crit);
        if (trial == Multishot) {
            const auto gradeI = MakeGems2Slot("attack:Bow", "sup.Multishot1", nextId);
            auto gradeIShot = std::make_shared<Core::BowShotSnapshot>();
            gradeIShot->supports = Core::ComputeNativeAttackAugment(gradeI, *g_dataPack);
            Core::BowArrowHit previous{2, gradeIShot, flight, true};
            const auto originalDamage = BowCombatRuntime::DamageScale(previous, crit);
            CompleteGems2Scene(shot->supports.additionalProjectiles == 2 && std::abs(damage / originalDamage - 0.75 / 0.65) < 1e-6,
                std::format("발사 수 {}, I 대비 피해 배율 {:.4f}", 1 + shot->supports.additionalProjectiles, damage / originalDamage));
        } else {
            const auto piercing = Core::NextBowFlight(flight, 1, 99.0);
            const auto next = piercing ? Core::NextBowFlight(*piercing, 2, 0.0) : std::nullopt;
            Core::BowArrowHit secondary{1, shot, piercing.value_or(flight), true};
            const auto after = BowCombatRuntime::DamageScale(secondary, crit);
            CompleteGems2Scene(piercing && !next && std::abs(after - damage) < 1e-6,
                std::format("관통 {}, 후속 피해 배율 {:.2f}", piercing.has_value(), after));
        }
        return;
    }
    if (trial == RapidCasting) {
        std::uint64_t next = 1;
        auto slot = MakeGems2Slot(Core::FormatSpellBindingId("Skyrim.esm", kVanillaFirebolt), "sup.RapidCasting2", next);
        Core::NativeSpellDescriptor spell;
        spell.hasDamage = spell.isProjectile = spell.isRepeatable = true;
        const auto augmented = Core::ComputeNativeSpellAugment(slot, spell, *g_dataPack, nullptr, false);
        CompleteGems2Scene(std::abs(augmented.castSpeedMult - 1.2) < 1e-6,
            std::format("원본 주문 시전 속도 배율 {:.2f}", augmented.castSpeedMult));
        return;
    }

    if (!scene.started) {
        scene.started = true;
        scene.since = now;
        SaveLoad::UpdateState([&](PersistentState& state) {
            state.slots = {};
            state.activeAuraMask = 0;
            state.inputAssignments = Core::MakeEmptyInputAssignments();
            state.tree = {};
            if (g_treeData) (void)Core::PassiveTree::SelectClass(*g_treeData, state.tree, 0);
            if (trial == Aftershock) {
                state.slots[0] = MakeGems2Slot("attack:MeleeSlam", "sup.Aftershock2", state.nextGemInstanceId);
                state.inputAssignments[static_cast<std::size_t>(Core::SkillInputSlot::PowerAttack)] = 0;
            } else if (trial == Plague) {
                state.slots[0] = MakeGems2Slot("gem.HeraldOfPlague", {}, state.nextGemInstanceId);
                state.activeAuraMask = 1;
            }
        });
        if (trial == Aftershock || trial == Plague) {
            auto* manager = RE::ActorEquipManager::GetSingleton();
            auto* mace = RE::TESForm::LookupByID<RE::TESObjectWEAP>(kIronMaceId);
            if (!manager || !mace) return CompleteGems2Scene(false, "시험용 철퇴 또는 장착 관리자가 없습니다.");
            const auto* equipped = player->GetEquippedObject(false);
            scene.originalWeapon = equipped ? RE::TESForm::LookupByID<RE::TESBoundObject>(equipped->GetFormID()) : nullptr;
            scene.equippedMace = mace;
            scene.borrowedMace = player->GetItemCount(mace) == 0;
            if (scene.borrowedMace) player->AddObjectToContainer(mace, nullptr, 1, nullptr);
            if (equipped != mace) manager->EquipObject(player, mace, nullptr, 1, nullptr, false, true, false, true);
        }
        SaveLoad::SyncStateToStatEngine();
        (void)SaveLoad::RebuildStatSnapshot();
        scene.target = SpawnNpcInFrontOfPlayer(player, kGemsTargetNpcId, 120, 0, 2000, false);
        if (const auto target = scene.target.get()) target->EnableAI(false);
        if (trial == Plague || trial == StormcallerActor) {
            scene.other = SpawnNpcInFrontOfPlayer(player, kGemsTargetNpcId, 120, 60, 2000, false);
            if (const auto target = scene.other.get()) target->EnableAI(false);
        }
        return;
    }

    const double elapsed = std::chrono::duration<double>(now - scene.since).count();
    if (elapsed > 10.0) return CompleteGems2Scene(false, "표적·무기·효과 대기 시간이 초과됐습니다.");
    const auto target = scene.target.get();
    const auto stats = g_statEngine->GetSnapshot();
    if (!target || !target->Is3DLoaded() || !stats || elapsed < 0.5) return;
    if (scene.equippedMace && player->GetEquippedObject(false) != scene.equippedMace) return;
    const auto targetId = target->GetFormID();

    if (trial == Aftershock) {
        if (!scene.struck) {
            NativeAttackRuntime::ResetDiagnosticsForTest();
            NativeAttackRuntime::SetAftershockRollForTest(30.0);
            NativeAttackRuntime::OnPlayerGraphEvent("attackPowerStart");
            RE::HitData hit{};
            hit.weapon = scene.equippedMace;
            hit.flags.set(RE::HitData::Flag::kPowerAttack);
            for (int i = 0; i < 2; ++i) {
                (void)NativeAttackRuntime::PlayerWeaponHitMultiplier(target.get(), hit, false);
                NativeAttackRuntime::NoteWeaponHit(target.get(), 20.0, 2000.0, 20.0, 0, {}, 0, BowCombatRuntime::Epoch(),
                    false, false, 20.0);
            }
            NativeAttackRuntime::SetAftershockRollForTest(std::nullopt);
            scene.struck = true;
            scene.firstHitAt = elapsed;
        } else if (elapsed - scene.firstHitAt >= 0.7) {
            const auto diag = NativeAttackRuntime::GetDiagnosticsForTest();
            CompleteGems2Scene(diag.aftershocks == 1 && diag.aftershockTargets > 0,
                std::format("고정 난수 30, 강공격 적중 2번, 여진 {}번", diag.aftershocks));
        }
    } else if (trial == Poison) {
        std::uint64_t next = 1;
        const auto slot = MakeGems2Slot("attack:Bow", "sup.Poison1", next);
        const auto augment = Core::ComputeNativeAttackAugment(slot, *g_dataPack);
        const auto modifiers = Core::BowPrimaryAilmentModifiers(std::nullopt, augment);
        Core::DamagePacket packet;
        packet.byType[0] = {30.0, 30.0};
        AilmentRuntime::SetAilmentRollTargetForTest(targetId, Core::AilmentKind::Poison);
        const auto hit = AilmentRuntime::ApplyPlayerHitAilments(target.get(), packet, false, AilmentRuntime::HitKind::Attack,
            0.0, false, 0.0, 0.0, 0.0, false, 0.0, modifiers, nullptr, true);
        CompleteGems2Scene(augment.poisonChancePct == 40.0 && hit.appliedPoison, "활 적중에 중독 확률 40%, 고정 판정으로 적용.");
    } else if (trial == Plague) {
        const auto neighbor = scene.other.get();
        if (!neighbor || !neighbor->Is3DLoaded() || !stats->poe2HeraldPlagueActive) return;
        if (!AilmentRuntime::ApplyBowPoison(target.get(), 30.0, 3.0, *stats)) {
            return CompleteGems2Scene(false, "결정타 전 중독을 걸 수 없습니다.");
        }
        const auto before = NativeAttackRuntime::GetTriggerCounts().plague;
        NativeAttackRuntime::NoteWeaponHit(target.get(), 40.0, 1.0, 40.0, 0, {}, 0, BowCombatRuntime::Epoch(),
            false, false, 40.0);
        if (const auto effects = NativeAttackRuntime::PrepareKillEffects(target.get())) effects();
        const auto spread = AilmentRuntime::GetStateCopy(neighbor->GetFormID());
        CompleteGems2Scene(NativeAttackRuntime::GetTriggerCounts().plague == before + 1 && spread && spread->activePoisonCount == 1,
            "중독된 적의 무기 결정타를 전령 경로로 보내 이웃의 중독을 확인.");
    } else if (!scene.struck) {
        const bool attached = trial == StormcallerActor;
        const auto neighbor = scene.other.get();
        if (attached && (!neighbor || !neighbor->Is3DLoaded())) return;
        const auto gem = Core::ResolveBowGemStats(*g_dataPack, "gem.StormcallerArrow", attached ? 20 : 1);
        if (!gem || !gem->stormcallerBolt) return CompleteGems2Scene(false, "폭풍 소환사 화살의 낙뢰 자료가 없습니다.");
        auto shot = std::make_shared<Core::BowShotSnapshot>();
        shot->gemStats = gem;
        shot->stats = stats;
        const auto origin = SpellsActorCenter(target.get());
        scene.before = BowGemRuntime::Counts();
        scene.originalHealth = target->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
        // 대기 낙뢰는 쏜 장소에 있는 동안만 남으므로 실제 발사처럼 장소를 채운다.
        Core::BowArrowFlight flight;
        if (const auto* cell = player->GetParentCell()) {
            flight.source.cellId = cell->GetFormID();
            if (const auto* world = cell->IsExteriorCell() ? cell->GetRuntimeData().worldSpace : nullptr)
                flight.source.worldspaceId = world->GetFormID();
        }
        BowGemRuntime::ApplyImpact({1, shot, flight, true}, attached ? target.get() : nullptr, origin, {}, 15.0, *g_dataPack, *stats);
        if (attached) {
            const auto displacement = RE::NiPoint3{static_cast<float>(gem->radiusSkyrim * 2.0), 0.0f, 0.0f};
            const auto position = target->GetPosition() + displacement;
            target->SetPosition(position, true);
            const float spreadDistance = static_cast<float>((gem->radiusSkyrim + gem->stormcallerBolt->shockRadiusSkyrim) / 2.0);
            neighbor->SetPosition(position + RE::NiPoint3{spreadDistance, 0.0f, 0.0f}, true);
        }
        AilmentRuntime::SetAilmentRollTargetForTest(targetId, Core::AilmentKind::Shock);
        scene.struck = true;
        scene.firstHitAt = elapsed;
    } else {
        const auto counts = BowGemRuntime::Counts();
        const double elapsedSinceImpact = elapsed - scene.firstHitAt;
        if (counts.stormcallerBolts > scene.before.stormcallerBolts) {
            const auto neighbor = scene.other.get();
            const bool spread = trial != StormcallerActor || (neighbor && counts.stormcallerShocksSpread > scene.before.stormcallerShocksSpread &&
                AilmentRuntime::ShockDamageMultiplier(neighbor->GetFormID()) > 1.0);
            const double life = target->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
            CompleteGems2Scene(spread && elapsedSinceImpact >= 1.4 && counts.stormcallerHits > scene.before.stormcallerHits &&
                life < scene.originalHealth && AilmentRuntime::ShockDamageMultiplier(targetId) > 1.0,
                std::format("충돌 후 {:.2f}초, 낙뢰 적중 {}번, 생명 감소 {:.1f}", elapsedSinceImpact,
                    counts.stormcallerHits - scene.before.stormcallerHits, scene.originalHealth - life));
        }
    }
}
