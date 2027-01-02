// Included by BuildGemSceneActions. No changes to the 0.5 showcase or its loadout.
using DemoAction = PopularShowcase::Action;
using DemoGiven = PopularShowcase::Given;
static_assert(PopularShowcase::kShot == kBowRootSlot);
struct BeforeDemos
{
    decltype(PersistentState::slots) slots{};
    Core::InputAssignments assignments{};
    std::uint16_t mask{};
    bool robe{};  // 요양 장면의 로브를 입고 있다
};
const auto beforeDemos = std::make_shared<BeforeDemos>();
custom([beforeDemos](RE::PlayerCharacter*) {
    const auto state = SaveLoad::GetStateCopy();
    *beforeDemos = { .slots = state.slots, .assignments = state.inputAssignments, .mask = state.activeAuraMask };
});
const auto resetDemo = [&](bool restore) {
    custom([restore, beforeDemos](RE::PlayerCharacter* p) {
        g_showcase.facing.reset();
        CombatHooks::SetTestCritOverride(0);
        TakeOffShowcaseGear(p, Core::EquipSlot::OffHand);
        if (std::exchange(beforeDemos->robe, false)) DressShowcase(p);
        SaveLoad::UpdateState([&](PersistentState& state) {
            state.activeAuraMask = restore ? beforeDemos->mask : 0;
            state.inputAssignments = restore ? beforeDemos->assignments : Core::MakeEmptyInputAssignments();
            if (restore) state.slots = beforeDemos->slots;
            else for (std::uint8_t i = 0; i < state.slots.size(); ++i) state.slots[i] = { .slotIndex = i };
        });
        (void)RefreshShowcaseStats();
        ProxySpellRuntime::SyncProxySpellsFromState();
    });
};
const auto demoGroup = [&](DemoAction action) {
    resetDemo(false);
    // Start the next group at home even when the previous shot moved the player.
    custom([](RE::PlayerCharacter* p) {
        if (p->GetPosition().GetDistance(g_showcase.home) > 60.0f) p->SetPosition(g_showcase.home, true);
    });
    if (action == DemoAction::Bow || action == DemoAction::Crossbow) {
        crowd(kCrowd, kCrowdLife, kShowcaseRight);
        if (action == DemoAction::Bow) arm(kBowWeapon, kBowAmmo);
        else {
            auto* data = RE::TESDataHandler::GetSingleton();
            const auto* weapon = data ? data->LookupForm<RE::TESObjectWEAP>(0x801, "Dawnguard.esm") : nullptr;
            const auto* ammo = data ? data->LookupForm<RE::TESAmmo>(0xBB3, "Dawnguard.esm") : nullptr;
            if (weapon && ammo) arm(weapon->GetFormID(), ammo->GetFormID());
            else custom([](RE::PlayerCharacter*) { ShowcaseFailed("기름 유탄에 쓸 석궁과 볼트가 없음"); });
        }
        return;
    }
    if (action == DemoAction::Mages) {
        // Leave room for the two casters in front of the player. Neither
        // mage is moved or aimed by the showcase.
        static constexpr std::array attackers{ std::pair{ 190.0f, 95.0f }, std::pair{ 190.0f, -95.0f } };
        crowd(attackers, kCrowdLife, 0.0f);
    } else if (action == DemoAction::Spells) crowd(kField, kCrowdLife, kShowcaseRight);
    else crowd(kRing, kCrowdLife, 0.0f);
    if (action == DemoAction::Spells) {
        script.Arm(kIronSwordId, 0);
        readyHands();
        heal();
    } else if (action == DemoAction::Dagger) script.Arm(kIronDaggerId, 0);
    else if (action == DemoAction::SwordPair) script.Arm(kIronSwordId, kIronSwordId);
    else if (action == DemoAction::Sword) script.Arm(kIronSwordId, 0);
    else {
        script.Arm(kIronMaceId, 0);
        if (action == DemoAction::Shield) {
            custom([](RE::PlayerCharacter* p) {
                constexpr std::array forms{ kIronShieldId };
                (void)WearShowcaseGear(p, Core::EquipSlot::OffHand, forms, "base.Braced_Tower_Shield");
            });
            wait(1.0f);
        }
    }
};
const auto demoInfusion = [](DemoGiven given) -> std::optional<std::size_t> {
    switch (given) {
    case DemoGiven::FireInfusion: return Core::Index(Core::InfusionKind::Fire);
    case DemoGiven::ColdInfusion: return Core::Index(Core::InfusionKind::Cold);
    case DemoGiven::LightningInfusion: return Core::Index(Core::InfusionKind::Lightning);
    default: return std::nullopt;
    }
};
// 조건을 갖춰 준다. 갖춘 것이 실제로 쓰였는지는 장면 뒤에 demoSpent로 본다.
const auto demoHeld = std::make_shared<unsigned>();
const auto demoCount = [charges, demoInfusion](DemoGiven given) -> unsigned {
    if (given == DemoGiven::Frenzy) return charges(Core::ChargeKind::Frenzy);
    const auto kind = demoInfusion(given);
    return kind ? InfusionRuntime::Counts()[*kind] : 0u;
};
const auto demoGive = [&](DemoGiven given) {
    if (given == DemoGiven::Nothing || given == DemoGiven::Rain) return;
    custom([given, demoInfusion](RE::PlayerCharacter* p) {
        const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const auto generation = CombatHooks::CombatGeneration();
        if (!stats) return ShowcaseFailed("조건을 갖출 능력치가 없음");
        if (given == DemoGiven::Frenzy) return PassiveRuntime::GainCharge(*stats, Core::ChargeKind::Frenzy, 3, generation);
        // 원소 평형을 찍으면 만든 원소와 다른 잔류물이 남는다. 바라는 주입이 나오는 원소를 고른다.
        if (const auto wanted = demoInfusion(given)) {
            for (const auto made : { Core::InfusionKind::Fire, Core::InfusionKind::Cold, Core::InfusionKind::Lightning })
                if (Core::Index(stats->infusionRules.RemnantFor(made)) == *wanted)
                    return InfusionRuntime::LeaveRemnants(made, 1, p->GetPosition(), generation, true);
            return ShowcaseFailed("바라는 주입을 남기는 원소가 없음");
        }
        for (const auto& handle : g_melee.targets) {
            const auto target = handle.get();
            if (!target) continue;
            const auto id = target->GetFormID();
            if (given == DemoGiven::Parried) {
                // 무기로 막아 낸 근접 공격. 엔진이 막기를 알릴 때와 같은 길로 들어간다.
                RE::HitData blow{};
                blow.flags.set(RE::HitData::Flag::kBlocked, RE::HitData::Flag::kMeleeAttack);
                SwordSkillRuntime::OnBlock(target.get(), blow, generation);
            } else if (given == DemoGiven::Burning) AilmentRuntime::ForceIgniteForTest(id, 1.0, 30.0);
            else if (given == DemoGiven::Shocked) AilmentRuntime::ForceShockForTest(id, 30.0);
            else (void)Core::ActiveEnemyArmourBreaks().Accumulate(id, generation, 1.0, 100.0, Core::PassiveStatTotals{});
        }
    });
    if (given == DemoGiven::Frenzy) {
        // 셋을 주면 능력치가 따라오는 데 몇 프레임이 걸린다. 다 찬 뒤에 세어야 썼는지 알 수 있다.
        expect("격분 충전 준비", 1.5f, [charges] { return charges(Core::ChargeKind::Frenzy) >= 3; });
    } else if (const auto held = demoInfusion(given)) {
        expect("원소 주입 준비", 4.0f, [held] { return InfusionRuntime::Counts()[*held] > 0; });
    }
    custom([=](RE::PlayerCharacter*) {
        g_showcase.beats = SkillCues::ShatteredForTest();
        *demoHeld = demoCount(given);
    });
};
// 충전을 하나만 쓰는 스킬도, 가진 것을 모두 쓰는 스킬도 있다. 줄었는지만 본다.
const auto demoSpent = [&](DemoGiven given) {
    if (given == DemoGiven::Frenzy || demoInfusion(given))
        expect(given == DemoGiven::Frenzy ? "격분 충전 소모" : "원소 주입 소모", 1.0f, [=] { return demoCount(given) < *demoHeld; });
    else if (given == DemoGiven::BrokenArmour)
        expect("부서진 방어구 이용", 1.0f, [] { return SkillCues::ShatteredForTest() > g_showcase.beats; });
};
const auto demoMirage = [&](std::uint8_t slot) {
    const auto source = std::make_shared<std::uint64_t>();
    const auto before = std::make_shared<unsigned>();
    custom([=](RE::PlayerCharacter* p) {
        *source = SaveLoad::GetStateCopy().slots[slot].gem.instanceId;
        *before = BowExpansionRuntime::Counts().mirageGasPoisons;
        aim(p);
    });
    expect("신기루 질주 준비", 2.0f, [=] {
        const auto state = BowMirageRuntime::Status(*source);
        return *source && state.source == *source && !state.wasSprinting && state.cooldown <= 0;
    });
    // A successful reservation does not launch the attack. Generate the same
    // forward/sprint transition as a player, and release both keys even on timeout.
    const auto movement = [](float forward, float sprint, float held) {
        if (auto* events = RE::UserEvents::GetSingleton()) {
            (void)MeleeProbe::SendButton(events->forward, forward, held);
            if (sprint >= 0) (void)MeleeProbe::SendButton(events->sprint, sprint, held);
        }
    };
    custom([=](RE::PlayerCharacter*) { movement(1, -1, 0); });
    wait(0.16f, [=](RE::PlayerCharacter*) { movement(1, -1, 0.1f); });
    custom([](RE::PlayerCharacter*) {
        if (auto* events = RE::UserEvents::GetSingleton()) (void)MeleeProbe::SendButton(events->sprint, 1, 0);
    });
    const auto appeared = [=] { return BowMirageRuntime::Status(*source).remaining > 0; };
    list.push_back({ .kind = K::Wait, .value = 1.5f,
        .run = [=](RE::PlayerCharacter*) { movement(1, 1, 0.2f); }, .until = appeared });
    // 흉내 낸 키로는 엔진이 질주를 시작하지 않는다. 까닭을 남기고, 질주하는 것으로 여기게 해 소환을 확인한다. 진짜 키는 따로 확인한다.
    custom([=](RE::PlayerCharacter* p) {
        const auto* state = p->AsActorState();
        const auto* controls = RE::PlayerControls::GetSingleton();
        LogInfo(std::format("showcase 질주 입력: 소환 {}, 질주 {}, 걸음 입력 {:.1f}, 이동 중 {}, 활 {}, 지구력 {:.0f}.", appeared(),
            state && state->IsSprinting(), controls ? controls->data.moveInputVec.y : 0.0f, p->IsMoving(), state && state->IsWeaponDrawn(),
            p->AsActorValueOwner()->GetActorValue(RE::ActorValue::kStamina)));
    });
    custom([=](RE::PlayerCharacter*) { BowMirageRuntime::SetSprintForTest(!appeared()); });
    list.push_back({ .kind = K::Wait, .value = 0.5f, .until = appeared });
    custom([=](RE::PlayerCharacter*) {
        BowMirageRuntime::SetSprintForTest(false);
        movement(0, 0, 0.3f);
        g_showcase.facing.reset();
    });
    expect("질주로 신기루 소환", 1.0f, appeared);
    expect("신기루가 쏜 가스 화살의 중독", 5.5f, [=] {
        return BowExpansionRuntime::Counts().mirageGasPoisons > *before;
    });
    expect("신기루 사격 종료", 8.0f, [=] { return !appeared(); });
    // At level 14 the final gas field can outlive its archer by four seconds.
    wait(4.3f);
};
const auto demoShot = [&](const PopularShowcase::Step& step, const GemBuild& build) {
    const auto before = std::make_shared<BowExpansionRuntime::EffectCounts>();
    const auto poisons = std::make_shared<unsigned>();
    custom([=](RE::PlayerCharacter*) {
        *before = BowExpansionRuntime::Counts();
        *poisons = BowGemRuntime::Counts().poisonApplications;
    });
    shoot(std::string(step.title), build, step.action == DemoAction::Arrow ? 1.8f : kCrossbowTriggerSec, step.seconds);
    const auto increased = [&](const char* title, unsigned BowExpansionRuntime::EffectCounts::* member) {
        expect(title, 1.6f, [=] { return BowExpansionRuntime::Counts().*member > (*before).*member; });
    };
    using Count = BowExpansionRuntime::EffectCounts;
    if (step.gem == "gem.GasArrow") increased("수동 가스 화살의 중독", &Count::gasPoisons);
    if (step.gem == "gem.LightningArrow") {
        increased("연발 사격의 추가 발사", &Count::barrageRepeats);
        increased("얼음촉 화살의 파편 생성", &Count::iceBursts);
        increased("얼음촉 화살의 파편 폭발", &Count::iceExplosions);
    }
    if (step.gem == "gem.PoisonBurstArrow") {
        increased("회오리를 통과한 화살의 복제", &Count::tornadoCopies);
        expect("독 폭발 화살의 중독", 1.6f, [=] { return BowGemRuntime::Counts().poisonApplications > *poisons; });
    }
    if (step.gem == "gem.IncendiaryShot") {
        increased("소이 사격 직접 명중", &Count::incendiaryHits);
        increased("기름 지대 점화", &Count::oilIgnitions);
    }
};

const auto demoPower = [&](PopularShowcase::Step step) {
    const std::string name(step.title);
    heal();
    demoGive(step.given);
    script.Title(name);
    custom(aim);
    // The showcase already supplies glory and charges to isolate activation.
    // Darkness, a missing shield portion and a fallen mage are checked separately.
    custom([step](RE::PlayerCharacter*) {
        const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        if (!stats || stats->slotStats[step.slot].gemId != step.gem)
            return ShowcaseFailed(std::format("{}의 젬 칸이 바뀜", step.title));
        const auto& row = stats->slotStats[step.slot];
        const auto generation = CombatHooks::CombatGeneration();
        if (row.gloryCost > 0) PassiveRuntime::GainGlory(*stats, row.gloryCost, generation, row.gemInstanceId);
        if (step.gem == "gem.EchoingStrikes" || step.gem == "gem.SlicingWinds")
            PassiveRuntime::GainCharge(*stats, Core::ChargeKind::Frenzy, 2, generation);
        if (step.gem == "gem.BladeOfNight") CombatHooks::SetTestCritOverride(1);
        if (step.gem == "gem.Convalescence") {
            auto& pool = Core::GetPlayerEnergyShield();
            const auto maxShield = pool.Snapshot().max;
            if (maxShield <= 0) return ShowcaseFailed("요양을 확인할 보호막이 없음");
            pool.ResetFull(maxShield);
            (void)pool.AbsorbDamage(maxShield * 0.75, 1.0, false);
        }
    });
    if (step.gem == "gem.Eclipse") {
        expect("음울한 협상으로 어둠 재생", 2.0f, [] {
            const auto view = DaggerSkillRuntime::GetView();
            return view.regenerationSeconds > 0 && view.darkness > 0;
        });
    }
    if (step.gem == "gem.WhirlingBlades")
        expect("칼날 선회 직전 일식", 0.3f, [] { return DaggerSkillRuntime::GetView().eclipsed; });
    if (step.gem == "gem.SkeletalStormMage") {
        // The offering consumes the entire body. Produce a different corpse by
        // sending a lethal hit to the second mage, then command the first one.
        expect("해골 두 기 분산과 연쇄 번개 명중", 3.0f, [] {
            const auto summon = RetinueRuntime::ViewForTest();
            return summon.mages == 2 && summon.separated && summon.attackingMages == 2;
        });
        custom([](RE::PlayerCharacter*) {
            const auto mage = SaveLoad::GetStateCopy().slots[kSecondPowerSlot].gem;
            if (mage.gemId != "gem.SkeletalStormMage") return ShowcaseFailed("두 번째 해골이 바뀜");
            for (const auto& handle : g_melee.targets) {
                const auto attacker = handle.get();
                if (attacker && RetinueRuntime::HitMageForTest(mage.instanceId, attacker.get())) return;
            }
            ShowcaseFailed("두 번째 해골이 적의 공격을 가로막지 못함");
        });
        expect("해골 사체와 시전자", 1.2f, [] {
            const auto summon = RetinueRuntime::ViewForTest();
            return summon.mages == 1 && summon.corpses == 1;
        });
    }
    if (step.gem == "gem.PainOffering")
        expect("벼락 명령 뒤 마법사 부활과 분산", 10.0f, [] {
            const auto summon = RetinueRuntime::ViewForTest();
            return summon.mages == 2 && summon.separated;
        });
    wait(0.3f);
    struct Activation { std::uint64_t count{}, gem{}, child{}; };
    const auto used = std::make_shared<Activation>();
    custom([used, step](RE::PlayerCharacter*) {
        const auto state = SaveLoad::GetStateCopy();
        const auto& skill = state.slots[step.slot].gem;
        used->gem = skill.instanceId;
        used->count = ProxySpellRuntime::PowerUseCountForTest(step.slot);
        if (step.gem == "gem.BladeVortex" && step.action == DemoAction::Press &&
            DaggerSkillRuntime::GetView().channel != used->gem) ShowcaseFailed("다시 누르기 전에 이미 집중이 해제됨");
        if (step.gem == "gem.Pounce") {
            for (const auto& child : skill.socketedGems)
                if (child.gemId == step.held) used->child = child.instanceId;
            if (!used->child || !g_skillSystem || g_skillSystem->RemainingCooldown(used->child) > 0)
                ShowcaseFailed("급습 전 동결의 징표 준비 안 됨");
        }
    });
    // 앞의 적에게 뛰어드는 질주는 뒤에서 보면 제 몸이 베는 순간을 가린다.
    const bool aside = step.gem == "gem.RendingDash";
    if (aside) custom([](RE::PlayerCharacter*) { g_showcase.cameraTurn = RE::NiPoint2{ -0.9f, 0.0f }; });
    shout(step.slot);
    const bool block = step.gem == "gem.ResonatingShield";
    const auto rung = std::make_shared<unsigned>();
    const auto shown = std::make_shared<std::uint64_t>();
    custom([=](RE::PlayerCharacter*) {
        *rung = CrushRuntime::ShieldPulsesForTest();
        *shown = CycloneClip::Followed();
        g_showcase.bracing = block;
    });
    expect(name, 2.0f, [used, step] {
        return used->gem && ProxySpellRuntime::PowerUseCountForTest(step.slot) > used->count;
    });
    if (step.gem == "gem.Eclipse")
        expect("일식 활성화", 0.6f, [used] { return DaggerSkillRuntime::GetView().eclipseGem == used->gem; });
    if (step.gem == "gem.Shroud")
        expect("연막이 남긴 음영", 1.5f, [] { return DaggerSkillRuntime::GetView().shades > 0; });
    if (step.gem == "gem.BladeVortex")
        expect("집중 상태 전환", 0.5f, [used, step] {
            const auto expected = step.action == DemoAction::Press ? 0 : used->gem;
            return DaggerSkillRuntime::GetView().channel == expected;
        });
    if (std::ranges::contains(step.supports, "sup.AncestralCall2"sv))
        expect("선대의 부름 II 발동", 1.5f, [used] { return SpiritRuntime::GetView(used->gem).strikeWait > 0; });
    if (step.gem == "gem.Pounce")
        expect("급습 착지 뒤 연결한 징표 발동", 2.5f, [used] {
            if (!used->child || !g_skillSystem || g_skillSystem->RemainingCooldown(used->child) <= 0) return false;
            return std::ranges::any_of(g_melee.targets, [](const auto& handle) {
                const auto victim = handle.get();
                return victim && SkillBuffRuntime::BeforeFreeze(victim->GetFormID()).serial != 0;
            });
        });
    if (step.gem == "gem.SkeletalStormMage")
        expect("사체 소모와 벼락 지대", 3.0f, [] {
            const auto summon = RetinueRuntime::ViewForTest();
            return !summon.corpses && summon.storms;
        });
    if (step.gem == "gem.PainOffering")
        expect("공물 가시와 살아 있는 마법사", 1.0f, [] {
            const auto summon = RetinueRuntime::ViewForTest();
            return summon.spikes == 1 && summon.mages == 1 && summon.separated && !summon.corpses;
        });
    wait(step.seconds);
    if (aside) custom([](RE::PlayerCharacter*) { StopShowcaseCameraTurn(); });
    custom([=](RE::PlayerCharacter* p) {
        const auto clips = CycloneClip::Followed() - *shown;
        LogInfo(std::format("showcase {}: 동작 클립을 넘긴 횟수 {}.", name, clips));
        if (step.gem == "gem.Sunder" || step.gem == "gem.Earthshatter") {
            const auto steps = CrushRuntime::WaveStepsForTest();
            LogInfo(std::format("showcase {}: 물결이 나아간 칸 {}.", name, steps));
            if (steps < 5) ShowcaseFailed(std::format("{}: 물결이 {}칸에서 멈춤", name, steps));
        }
        if (!block) return;
        g_showcase.bracing = false;
        p->AsActorState()->actorState2.wantBlocking = 0;
        (void)p->NotifyAnimationGraph("blockStop");
        const auto rings = CrushRuntime::ShieldPulsesForTest() - *rung;
        LogInfo(std::format("showcase {}: 방패가 울린 횟수 {}.", name, rings));
        if (rings < 2 || !clips) ShowcaseFailed(std::format("{}: 방패가 {}번 울리고 두드리는 동작이 {}번 나옴", name, rings, clips));
    });
    // 천상의 단도가 모두 땅에 박혔는데도 쓴 횟수만 보고 통과한 적이 있다(2026-12-31).
    static constexpr std::array kStrikes{ "gem.BladeOfNight"sv, "gem.ShadowAssault"sv, "gem.EtherealKnives"sv, "gem.WhirlingBlades"sv,
        "gem.BloodiedBlade"sv, "gem.GladiatorsProwess"sv, "gem.RendingDash"sv, "gem.Earthrend"sv, "gem.BladeConduit"sv,
        "gem.ArmourBreaker"sv, "gem.Earthshatter"sv, "gem.Sunder"sv, "gem.LeapSlam"sv, "gem.ForgeHammer"sv };
    if (block || std::ranges::contains(kStrikes, step.gem)) struck(name);
    custom([](RE::PlayerCharacter*) {
        g_showcase.facing.reset();
        CombatHooks::SetTestCritOverride(0);
    });
};

// 검에 끼운 젬. 교전은 보통 공격, 내장 적출은 강공격으로 나간다.
const auto demoBlade = [&](const PopularShowcase::Step& step, const GemBuild& build, bool faint, bool finale) {
    const std::string name(step.title);
    const bool heavy = step.action == DemoAction::Heavy;
    const bool fires = !heavy || step.given == DemoGiven::Frenzy;
    heal();
    fill(step.slot, build);
    if (!fires) expect("앞 장면의 격분이 사라짐", 30.0f, [charges] { return charges(Core::ChargeKind::Frenzy) == 0; });
    script.Title(name);
    custom(aim);
    wait(0.5f);
    demoGive(step.given);
    // 앞 장면의 공격이 남아 있으면 엔진이 새 입력을 버린다.
    expect("앞 공격이 끝남", 4.0f, [] {
        const auto* p = RE::PlayerCharacter::GetSingleton();
        const auto* state = p ? p->AsActorState() : nullptr;
        return state && state->GetAttackState() == RE::ATTACK_STATE_ENUM::kNone;
    });
    if (step.firstPerson) {
        custom([](RE::PlayerCharacter*) { RE::PlayerCamera::GetSingleton()->ForceFirstPerson(); });
        wait(0.6f);
    }
    if (step.guarded) {
        // 여는 강공격까지 쳐 내면 연타가 시작되지 않는다. 연타가 열린 뒤부터 막게 한다.
        custom([](RE::PlayerCharacter*) { g_showcase.guardChain = true; });
    }
    custom([](RE::PlayerCharacter*) {
        g_showcase.camera = {};
        (void)SwordSkillRuntime::TakeFirstBlowForTest();
    });
    list.push_back({ .kind = heavy ? K::Hold : K::Tap, .value = heavy ? 0.6f : 0.0f, .right = true });
    wait(step.seconds);
    if (heavy) custom([=](RE::PlayerCharacter*) {
        // 연타 동안 캐릭터는 뛰어다니고 카메라는 서 있어야 한다. 끝나면 놓아준다.
        const auto& seen = g_showcase.camera;
        LogInfo(std::format("showcase {}: 카메라를 세운 갱신 {}, 카메라가 한 번에 옮겨 간 거리 {:.1f}, 돈 각도 {:.2f}도, 캐릭터가 뛴 거리 {:.0f}, 캐릭터와 가장 멀 때 {:.0f}, 물러난 거리 {:.0f}, 화면 높이의 절반 {:.2f}.",
            name, seen.ticks, seen.step, seen.turnedDeg, seen.leap, seen.away, seen.distance, seen.halfHeight));
        LogInfo(std::format("showcase {}: 넓은 장면에서 발이 가장 낮았던 자리 {:.2f}(1이 화면 아래), 발이 잘린 갱신 {}, 다가서며 스친 머리까지 {:.0f}.", name, seen.lowest, seen.cropped, seen.closing ? seen.brushed : 0.0f));
        if (!fires) {
            if (seen.ticks) ShowcaseFailed(name + ": 연타가 없는데 카메라를 세움");
            return;
        }
        // 처음 휘두르기에서 나가지 않으면 이어진 휘두르기에서야 연타가 시작돼, 한 박자 헛친 것처럼 보인다.
        const auto* first = SwordSkillRuntime::TakeFirstBlowForTest();
        if (!first || first != std::string_view(SwordSkillRuntime::kChainOpened))
            ShowcaseFailed(std::format("{}: 처음 맞은 강공격에서 연타가 시작되지 않음({})", name, first ? first : "강공격으로 맞은 적이 없음"));
        if (seen.ticks < 20 || seen.leap < 60.0f) ShowcaseFailed(name + ": 카메라를 세우지 않았거나 뛰지 않음");
        const auto last = SwordSkillRuntime::LastChainForTest();
        LogInfo(std::format("showcase {}: 벤 횟수 {}, 남은 횟수 {}, 쓰러뜨린 적 {}, 되짚어 간 횟수 {}, 막힌 횟수 {}, 넘긴 비틀거림 {}, 한 번에 오르내린 높이 {:.0f}, 끝난 까닭: {}.",
            name, last.strikes, last.left, last.kills, last.retraced, last.stopped, last.steadied, last.climbed, last.why));
        LogInfo(std::format("showcase {}: 거둔 검을 뿌린 때: {}.", name, last.thrown ? last.thrown : "뿌리지 않음"));
        if (finale && !last.thrown) ShowcaseFailed(name + ": 마지막에 검을 뿌리지 않아 상처가 터지지 않음");
        // 막던 적도 맞고 비틀거리면 잠깐 막지 못한다. 그래도 한 번은 막혀야 이 장면이 보려는 것을 본다.
        if (step.guarded && !last.stopped) ShowcaseFailed(name + ": 막힌 베기가 없어 연타가 이어지는지 보지 못함");
        if (last.left && last.why != "벨 적이 없음"sv) ShowcaseFailed(std::format("{}: 연타가 {}번 남기고 끊김({})", name, last.left, last.why));
        // 천천히 돌고 다가가는 것은 한 갱신에 아주 조금이다. 거리는 초마다 600까지 변하므로 20fps에서 30쯤이다.
        if (seen.step > 45.0f || seen.turnedDeg > 1.5f) ShowcaseFailed(name + ": 연타 동안 카메라가 튐");
        LogInfo(std::format("showcase {}: 다가선 갱신 {}, 가장 느린 시간 {:.2f}배.", name, seen.closing, seen.slowest));
        if (seen.cropped) ShowcaseFailed(name + ": 발이 화면 아래로 잘림");
        if (seen.closing && seen.brushed < 30.0f) ShowcaseFailed(name + ": 다가서는 카메라가 머리를 뚫음");
        if (finale && (!seen.closing || seen.slowest > 0.5f)) ShowcaseFailed(name + ": 마지막 적을 벴는데 다가서거나 느려지지 않음");
        if (!finale && !faint && seen.closing) ShowcaseFailed(name + ": 적이 남았는데 카메라가 다가섬");
        if (RE::BSTimer::QGlobalTimeMultiplier() != 1.0f) ShowcaseFailed(name + ": 시간이 원래 빠르기로 돌아오지 않음");
        if (!RE::UI::GetSingleton()->IsShowingMenus()) ShowcaseFailed(name + ": 화면 표시가 돌아오지 않음");
        auto* camera = RE::PlayerCamera::GetSingleton();
        if (CameraHold::Active() || camera->IsInFirstPerson() != step.firstPerson) ShowcaseFailed(name + ": 카메라가 돌아오지 않음");
        if (step.firstPerson) camera->ForceThirdPerson();
    });
    custom([=](RE::PlayerCharacter*) {
        g_showcase.facing.reset();
        const auto id = SaveLoad::GetStateCopy().slots[step.slot].gem.instanceId;
        if (!id || (SwordSkillRuntime::LastStrikeForTest() == id) != fires)
            ShowcaseFailed(name + (fires ? ": 젬이 발동하지 않음" : ": 격분 없이 발동함"));
        const auto fallen = std::ranges::count_if(g_melee.targets, [](const auto& handle) {
            const auto actor = handle.get();
            return actor && actor->IsDead();
        });
        LogInfo(std::format("showcase {}: 쓰러진 적 {}/{}.", name, fallen, g_melee.targets.size()));
        if (faint && !fallen) ShowcaseFailed(name + ": 아무도 쓰러지지 않아 더 이어지지 않음");
        if (finale && fallen < std::ssize(g_melee.targets)) ShowcaseFailed(name + ": 살아남은 적이 있음");
        // 쓰러뜨릴 때마다 연타가 한 번 는다. 죽음을 늦게 알아채면 이 규칙이 통째로 사라진다.
        if ((faint || finale) && SwordSkillRuntime::LastChainForTest().kills < static_cast<unsigned>(fallen))
            ShowcaseFailed(name + ": 쓰러뜨린 적이 연타 횟수에 더해지지 않음");
        g_showcase.guarded = g_showcase.guardChain = false;
    });
    if (!step.guarded) struck(name);
};

// 물결이 끝까지 나아가는 것을 볼 때는 가장 멀리 트인 쪽을 본다. 다른 장면은 처음에 고른 쪽을 본다.
const auto demoYaw = [&](bool open) {
    custom([open](RE::PlayerCharacter* p) {
        static std::optional<float> usual;
        if (!usual) usual = g_showcase.yaw;
        g_showcase.yaw = open ? LongestShowcaseRunYaw(p) : *usual;
    });
};
const auto runDemos = [&](std::span<const PopularShowcase::Step> steps) {
    std::uint16_t demoMask{};
    bool faint = false;  // 지금 세워 둔 적이 한두 번에 쓰러지는 무리인가
    bool finale = false;  // 연타 하나로 모두 쓰러뜨릴 수 있는 무리인가
    for (const auto& step : steps) {
        if (step.Start()) {
            demoMask = 0;
            demoYaw(false);
            demoGroup(step.action);
            continue;
        }
        if (step.Crowds()) {
            custom([](RE::PlayerCharacter* p) {
                if (p->GetPosition().GetDistance(g_showcase.home) > 60.0f) p->SetPosition(g_showcase.home, true);
            });
            // 두 번쯤 맞으면 죽는 적을 흩어 세운다. 옆에서 보아야 적에게서 적으로 옮겨 가는 것이 보인다.
            static constexpr float kPackLife = 14.0f, kFrailLife = 3.0f;  // 뒤의 것은 한 번에 쓰러진다
            // 앞쪽 200 너머에는 말뚝 울타리가 있어 양옆과 뒤에 세운다.
            static constexpr std::array kPack{ std::pair{ 110.0f, 0.0f }, std::pair{ 160.0f, -200.0f }, std::pair{ 160.0f, 210.0f },
                std::pair{ 10.0f, -330.0f }, std::pair{ 10.0f, 340.0f }, std::pair{ -200.0f, -190.0f }, std::pair{ -200.0f, 200.0f } };
            // 앞으로 나아가는 물결의 길이와 폭이 보이게 한 줄로 조금씩 벌려 세운다.
            static constexpr std::array kRow{ std::pair{ 110.0f, 0.0f }, std::pair{ 260.0f, 70.0f }, std::pair{ 400.0f, -90.0f }, std::pair{ 560.0f, 40.0f } };
            demoYaw(step.action == DemoAction::Row);
            faint = step.action == DemoAction::Faint || step.action == DemoAction::Frail;
            finale = step.action == DemoAction::Frail;
            if (step.action == DemoAction::Close) crowd(kRing, kCrowdLife, 0.0f);
            else if (step.action == DemoAction::Row) crowd(kRow, kCrowdLife, 1.0f);
            else if (faint) {
                crowd(kPack, 0.0f, 1.0f);
                custom([life = finale ? kFrailLife : kPackLife](RE::PlayerCharacter*) {
                    for (const auto& handle : g_melee.targets)
                        if (const auto actor = handle.get()) SetMeleeTargetLife(actor.get(), life, life);
                });
            } else crowd(kCrowd, kCrowdLife, kShowcaseRight);
            continue;
        }
        GemBuild build{ .gem = step.gem, .held = step.held };
        for (const auto support : step.supports) if (!support.empty()) build.supports.push_back(support);
        const std::string title(step.title);
        if (step.ahead > 0.0f)
            custom([ahead = step.ahead](RE::PlayerCharacter* p) {
                p->SetPosition(SpellsPointAtYaw(g_showcase.home, g_showcase.yaw, ahead, 0.0f, 0.0f), true);
            });
        switch (step.action) {
        case DemoAction::Reserve:
            if (step.gem == "gem.Convalescence")
                custom([beforeDemos](RE::PlayerCharacter* p) { beforeDemos->robe = WearShowcaseBody(p, "base.Tattered_Robe"); });
            demoMask |= static_cast<std::uint16_t>(1u << step.slot);
            light(step.slot, build, demoMask);
            script.Title(title);
            wait(std::max(0.9f, step.seconds));
            if (step.gem == "gem.ProjectedMirage") demoMirage(step.slot);
            if (step.gem == "gem.RavenousSwarm")
                expect("곤충 무리 소환과 명중", 2.0f, [] {
                    const auto active = RetinueRuntime::ViewForTest();
                    return active.swarms > 0 && active.attackingSwarms > 0;
                });
            break;
        case DemoAction::Load: fill(step.slot, build); break;
        case DemoAction::Cast:
            demoGive(step.given);
            cast(title, build, step.seconds, 1, step.slot);
            demoSpent(step.given);
            if (step.given == DemoGiven::Rain) expect("비에 젖어 더 자란 덩굴", 1.0f, [] { return FieldSpellRuntime::OvergrownForTest(); });
            break;
        case DemoAction::Arrow:
        case DemoAction::Bolt:
            demoGive(step.given);
            demoShot(step, build);
            demoSpent(step.given);
            break;
        case DemoAction::Strike:
        case DemoAction::Heavy:
            demoBlade(step, build, faint, finale);
            demoSpent(step.given);
            break;
        case DemoAction::Power:
        case DemoAction::Press:
            if (step.Installs()) fill(step.slot, build);
            demoPower(step);
            demoSpent(step.given);
            break;
        default: ShowcaseFailed("정의되지 않은 시연 동작"); break;
        }
        if (onlyImpacts) custom([title](RE::PlayerCharacter*) {
            // 손에 든 무기가 닿지 않은 타격은 엔진의 근접 타격이 아니므로 비명으로 본다.
            if (HitImpact::GetStatsForTest().landed == g_showcase.impacts.landed &&
                HitReaction::GetStatsForTest().cries == g_showcase.reactions.cries) ShowcaseFailed(title + ": 엔진의 근접 타격도 비명도 없음");
        });
    }
};
if (g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Eviscerate)
    for (int i = 0; i < 6; ++i) runDemos(PopularShowcase::kEviscerateSteps);  // 어쩌다 한 번 나가지 않는 것을 잡으려고 되풀이한다
else if (onlyImpacts) runDemos(PopularShowcase::kWeaponSteps);
else if (onlySkill) {
    // 표에서 이 젬이 나오는 줄과, 그 앞에서 무기를 갖추는 줄만 남긴다.
    std::vector<PopularShowcase::Step> steps;
    for (const auto table : { std::span<const PopularShowcase::Step>{ PopularShowcase::kSteps }, std::span<const PopularShowcase::Step>{ PopularShowcase::kConditionSteps } })
        for (const auto& step : table) {
            if (step.Start() && !steps.empty() && steps.back().Start()) steps.back() = step;
            else if (step.Start() || step.gem == g_cfg.showcaseGem) steps.push_back(step);
        }
    if (!steps.empty() && steps.back().Start()) steps.pop_back();
    runDemos(steps);
}
else {
    if (g_cfg.showcaseScenes != AutoTestMarker::ShowcaseScenes::Conditions) runDemos(PopularShowcase::kSteps);
    if (g_cfg.showcaseScenes != AutoTestMarker::ShowcaseScenes::Popular) runDemos(PopularShowcase::kConditionSteps);
}
clear();
resetDemo(true);
