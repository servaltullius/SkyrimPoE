// 젬 장면(-Only showcase -Scenes gems). 쓸 수 있는 스킬 젬을 하나도 빼지 않고 실제 시전, 발사, 권능으로 보이고,
// 같은 스킬이 보조에 따라 어떻게 달라지는지 견준 뒤 스킬 화면으로 젬을 바꿔 끼운다(결정 557).
// 끝에서 토템의 저장과 불러오기를 보려고 -OutSave 슬롯에 한 번 저장한다. 비어 있는 슬롯이 아니면 시작하지 않는다.
constexpr std::uint8_t kBuildGemLevel = PopularShowcase::kLevel;
constexpr std::uint8_t kBuildSockets = 5;  // 쥬얼러 오브로 늘릴 수 있는 가장 많은 수(결정 270)

struct GemBuild
{
    std::string_view gem;
    std::vector<std::string_view> supports;
    std::uint8_t level = kBuildGemLevel;
    std::uint8_t sockets = kBuildSockets;
    std::string_view held{};  // 부모 젬에 담는 스킬 젬
};

constexpr std::uint8_t kSpellSlot = 0;
constexpr std::uint8_t kPowerSlot = 1;        // 권능과 정신력 젬의 장면이 쓰는 칸
constexpr std::uint8_t kSecondPowerSlot = 2;
constexpr std::uint16_t kPowerMask = 1u << kPowerSlot;
constexpr std::uint8_t kSpinSlot = 7;
// 이 구성의 타격 하나는 생명을 2에서 60쯤 깎는다. 진짜 적처럼 센 타격에는 움찔하고 약한 타격에는 몸만 꺾이는 값이다.
constexpr float kCrowdLife = 200.0f;
constexpr float kWallLife = 2000.0f;  // 한 번에 300을 넘게 깎는 장면
constexpr RE::NiPoint2 kGemCameraTurn{ -0.5f, 0.0f };  // 왼쪽 뒤에서 본다. 몸은 화면 왼쪽에, 스킬은 가운데에 온다
constexpr RE::FormID kShowcaseWarhammer = 0x00013981;  // IronWarhammer
// EldenSkyrim RimSkills는 NPC마다 위상을 무작위로 준다. 하늘의 위상을 받은 적은 무기 공격의 30%를 피해 0으로 넘긴다.
constexpr auto kDodgePlugin = "EldenSkyrim_RimSkills.esp"sv;
constexpr RE::FormID kDodgeKeywordLocalId = 0xB658;  // NpcAspectSky
constexpr float kFaintLife = 8.0f;  // 쇠검의 회전 한두 번에 죽고, 넘친 피해가 재의 전령의 조건(최대 생명의 20%)을 채운다

// 칸 번호 순서. 정신력 100 안에서 전령 셋을 함께 켠다(30씩). 치명적인 전령은 하나에만 끼워도 20을 더 써서 넘친다.
const std::array<GemBuild, Core::kSkillSlotCount>& FullGemBuild()
{
    static const std::array<GemBuild, Core::kSkillSlotCount> build{ {
        { "gem.Fireball", { "sup.Multishot2", "sup.Fork", "sup.MagnifiedArea1", "sup.ControlledDestruction", "sup.RapidCasting2" } },
        { "gem.Spark", { "sup.Multishot2", "sup.Pierce2", "sup.LightningPenetration", "sup.PinpointCritical", "sup.RapidCasting2" } },
        { "gem.Arc", { "sup.Chain1", "sup.Unleash", "sup.LightningPenetration", "sup.ControlledDestruction", "sup.RapidCasting1" } },
        { "gem.IceNova", { "sup.SpellEcho", "sup.MagnifiedArea1", "sup.ColdPenetration", "sup.ControlledDestruction", "sup.RapidCasting1" } },
        { "gem.HeraldOfIce", { "sup.MagnifiedArea1", "sup.ColdPenetration", "sup.PinpointCritical", "sup.EnduringImpact1", "sup.Poison1" } },
        { "gem.HeraldOfAsh", { "sup.ConcentratedArea", "sup.FirePenetration1", "sup.PinpointCritical", "sup.EnduringImpact2", "sup.Poison1" } },
        { "gem.HeraldOfThunder", { "sup.MagnifiedArea1", "sup.LightningPenetration", "sup.PinpointCritical", "sup.Brutality1", "sup.Poison1" } },
        { "gem.Cyclone", { "sup.MagnifiedArea1", "sup.Brutality1", "sup.HeavySwing", "sup.PinpointCritical", "sup.EnduringImpact2" } },
        { "gem.LightningArrow", { "sup.Multishot2", "sup.Chain1", "sup.MagnifiedArea1", "sup.LightningPenetration", "sup.PinpointCritical" } },
    } };
    return build;
}
constexpr std::uint16_t kHeraldMask = (1u << 4) | (1u << 5) | (1u << 6);

// 장면에서 칸에 끼운 젬. 끝에서 쓸 수 있는 젬 전부와 견줘 빠진 것을 실패로 적는다. 실제로 발동했는지는 장면마다 본다.
std::set<std::string, std::less<>> g_shownGems;  // 보조 젬도 함께 센다

// 칸을 젬과 보조로 채운다. 플레이어가 끼울 수 없는 조합이면 실패로 적는다.
void FillGemSlot(std::uint8_t slot, const GemBuild& build)
{
    SaveLoad::UpdateState([&](PersistentState& st) {
        Core::SkillSlot filled{ .slotIndex = slot, .occupied = true, .gem = Core::GemInstance{ .instanceId = st.nextGemInstanceId++,
            .gemId = std::string(build.gem), .level = build.level, .socketCount = build.sockets } };
        if (!build.held.empty()) {
            if (!g_dataPack || !g_dataPack->CanTriggerSocketSpell(filled.gem.gemId, std::string(build.held), 1)) {
                ShowcaseFailed(std::format("{}에 {}를 담을 수 없음", build.gem, build.held));
                return;
            }
            filled.gem.socketedGems.push_back({ .instanceId = st.nextGemInstanceId++, .gemId = std::string(build.held),
                .level = build.level, .socketCount = 2 });
            g_shownGems.emplace(build.held);
        }
        for (const auto support : build.supports) {
            const auto check = g_dataPack ? Core::GemTransaction::EvaluateSupportForSlot(filled, support, *g_dataPack, 1, true) : Core::SupportSlotCheck{};
            if (!check.ok) {
                ShowcaseFailed(std::format("{}에 {}를 끼울 수 없음: {}", build.gem, support, check.reason));
                continue;
            }
            filled.gem.socketedGems.push_back({ .instanceId = st.nextGemInstanceId++, .gemId = std::string(support), .level = 1 });
            g_shownGems.emplace(support);
        }
        st.slots[slot] = std::move(filled);
        g_shownGems.emplace(build.gem);
        if (slot == kBowRootSlot) st.inputAssignments[static_cast<std::size_t>(Core::SkillInputSlot::BowRelease)] = slot;
    });
}

// 새 게임 직후 몇 분은 다른 모드의 설치 알림이 오른쪽 위에 밀려 나온다. 남에게 보일 녹화이므로 가린다. 장면 제목은 기록에 남는다.
// 새 게임에서 MCM Recorder가 다른 모드의 설정을 재생하는 동안인지 Papyrus에 1초마다 묻는다.
class McmReplay
{
public:
    // 재생이 시작됐다가 끝났고 마지막 안내 창도 닫혔으면 참이다.
    [[nodiscard]] bool Finished()
    {
        const auto now = std::chrono::steady_clock::now();
        if (now >= next_) {
            next_ = now + std::chrono::seconds(1);
            Ask();
        }
        auto* ui = RE::UI::GetSingleton();
        return answer_->load() == Answer::Ended && ui && !ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME);
    }

private:
    enum class Answer { Unknown, Playing, Ended };

    class Reply final : public RE::BSScript::IStackCallbackFunctor
    {
    public:
        explicit Reply(std::shared_ptr<std::atomic<Answer>> answer) : answer_(std::move(answer)) {}
        void operator()(RE::BSScript::Variable result) override
        {
            if (!result.IsBool()) return;
            if (result.GetBool()) answer_->store(Answer::Playing);
            else if (auto playing = Answer::Playing; answer_->compare_exchange_strong(playing, Answer::Ended))
                LogInfo("showcase: 다른 모드의 설정 재생이 끝남.");
        }
        void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

    private:
        std::shared_ptr<std::atomic<Answer>> answer_;
    };

    void Ask()
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) return;
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> reply{ new Reply(answer_) };
        vm->DispatchStaticCall("McmRecorder_Player", "IsPlayingRecording", RE::MakeFunctionArguments(), reply);
    }

    std::shared_ptr<std::atomic<Answer>> answer_{ std::make_shared<std::atomic<Answer>>(Answer::Unknown) };
    std::chrono::steady_clock::time_point next_{};
};

void HideShowcaseMessages()
{
    auto* ui = RE::UI::GetSingleton();
    const auto hud = ui ? ui->GetMenu<RE::HUDMenu>(RE::HUDMenu::MENU_NAME) : nullptr;
    if (!hud) return;
    // HUD를 바꾸는 모드는 알림을 다른 이름으로도 둔다. 화면 모드가 바뀌면 다시 보이므로 장면마다 부른다.
    for (const char* name : { "MessagesBlock", "MessagesBlock_mc", "MessagesInstance" }) {
        RE::GFxValue block;
        if (!hud->GetRuntimeData().root.GetMember(name, &block) || !block.IsObject()) continue;
        block.SetMember("_visible", RE::GFxValue(false));
        block.SetMember("_alpha", RE::GFxValue(0.0));
    }
}

// 스킬 화면을 누르는 순서. 누르는 곳에 테를 둘러 무엇을 고르는지 보이게 한다.
constexpr auto kGemPanelScript = R"js((() => {
  const style = document.createElement('style');
  style.textContent = '.demo-press{outline:3px solid #f1c880!important;outline-offset:2px}';
  document.head.appendChild(style);
  const all = s => Array.from(document.querySelectorAll(s)).filter(n => n.offsetHeight > 0);
  const named = text => all('.sk2-side button').find(b => b.textContent.includes(text));
  const swap = names => {
    const open = all('.sk2-pick').filter(b => !b.classList.contains('is-idle') && b.querySelector('.sk2-pick-gain'));
    return names.map(n => open.find(b => b.querySelector('strong').textContent === n)).find(Boolean) || open[0];
  };
  const press = find => {
    const node = find();
    if (!node) return;
    node.dispatchEvent(new MouseEvent('mouseenter'));
    node.classList.add('demo-press');
    setTimeout(() => { node.classList.remove('demo-press'); node.click(); }, 500);
  };
  const socket = i => () => all('.sk2-socket.is-filled')[i];
  let at = 0;
  const step = (wait, find) => { setTimeout(() => press(find), at); at += wait; };
  for (let i = 0; i < 9; ++i) step(1100, () => all('.sk2-name')[i]);
  step(1500, () => all('.sk2-name')[0]);
  step(1900, socket(4));
  step(2600, () => swap(['범위 집중', '원소 관통', '핵심 조준 치명타']));
  step(1900, socket(1));
  step(2600, () => swap(['연쇄 I', '관통 II', '촉발', '관통 I']));
  step(1700, () => named('다음'));
  step(2200, () => named('가방 전체'));
})())js";
constexpr int kGemPanelSec = 32;

// 화살이 닿았는데 엔진이 계산한 피해가 0일 때, 플레이어의 공격 특전과 표적의 방어 특전 가운데 어디서 0이 되는지 적는다.
// 공격을 확률로 피하게 하는 특전이 있어 여러 번 계산해 0이 된 횟수를 센다.
[[nodiscard]] std::string DescribeDamageGuards(RE::PlayerCharacter* player, RE::Actor* target)
{
    using Point = RE::BGSEntryPoint::ENTRY_POINT;
    constexpr int kRolls = 40;
    const auto* held = player->GetEquippedObject(false);
    auto* weapon = held ? const_cast<RE::TESForm*>(held)->As<RE::TESObjectWEAP>() : nullptr;
    if (!weapon) return "든 무기 없음";
    int dealt = 0, taken = 0;
    for (int i = 0; i < kRolls; ++i) {
        float out = 100.0f, in = 100.0f;
        RE::BGSEntryPoint::HandleEntryPoint(Point::kModAttackDamage, player, weapon, target, &out);
        RE::BGSEntryPoint::HandleEntryPoint(Point::kModIncomingDamage, target, player, weapon, &in);
        dealt += out <= 1.0f;
        taken += in <= 1.0f;
    }
    struct Perks final : RE::PerkEntryVisitor
    {
        std::set<RE::FormID> ids;
        RE::BSContainer::ForEachResult Visit(RE::BGSPerkEntry* entry) override
        {
            if (entry && entry->GetType() == RE::PERK_ENTRY_TYPE::kEntryPoint)
                if (const auto* perk = static_cast<RE::BGSEntryPointPerkEntry*>(entry)->perk) ids.insert(perk->GetFormID());
            return RE::BSContainer::ForEachResult::kContinue;
        }
    } guards;
    target->ForEachPerkEntry(Point::kModIncomingDamage, guards);
    std::string ids;
    for (const auto id : guards.ids) ids += std::format(" {:08X}", id);
    return std::format("{}번 계산해 공격 특전으로 0이 {}번, 방어 특전으로 0이 {}번. 표적의 방어 특전:{}", kRolls, dealt, taken, ids);
}

void ClearShowcaseCrowd(ShowcaseScript& script)
{
    script.Custom([](RE::PlayerCharacter*) {
        for (const auto& handle : g_melee.targets) QueueTestActorDelete(handle);
        g_melee.targets.clear();
        g_showcase.crowdAt.clear();
        g_showcase.lifeSeen.clear();
        g_showcase.lively = false;
    });
    script.Wait(0.8f);
}

// life가 0보다 크면 적의 생명을 그 값으로 두고 다시 채워 가며 세운다. 0이면 제 생명 그대로 두어 죽는다.
// offset은 화면에서 플레이어의 등에 가리지 않게 옮기는 거리다. 둘러싼 적은 옮기지 않는다.
void StandShowcaseCrowd(ShowcaseScript& script, std::span<const std::pair<float, float>> spots, float life, float offset)
{
    ClearShowcaseCrowd(script);
    script.Custom([=](RE::PlayerCharacter* p) {
        PullShowcaseCamera(true);
        // 앞에 벌려 세운 적에게 쏠 때는 옆에서 보고, 둘러싸였을 때는 뒤에서 내려다본다. 회전하며 도는 몸은 옆 카메라까지 돌린다.
        const bool around = offset == 0.0f;
        if (around) StopShowcaseCameraTurn();
        else g_showcase.cameraTurn = kGemCameraTurn;
        g_showcase.lookDown = around ? 0.32f : 0.06f;
        p->SetAngle({ g_showcase.lookDown, 0.0f, g_showcase.yaw });
        g_showcase.lively = true;
        g_showcase.refillLife = life > 0.0f ? 100.0f : 0.0f;
        for (const auto& [forward, side] : spots) {
            if (const auto handle = SpawnNpcInFrontOfPlayer(p, kGemsTargetNpcId, forward, side + offset, 0.0f, false); handle.get()) {
                HoldShowcaseFoe(*handle.get(), true);
                // 멈추지 않으면 줄어든 생명이 실제 피해보다 작게 잡힌다.
                handle.get()->AsActorValueOwner()->SetActorValue(RE::ActorValue::kHealRate, 0.0f);
                g_melee.targets.push_back(handle);
            }
        }
    });
    script.Wait(1.5f);
    // 3D가 올라온 뒤 제자리로 옮긴다. 연쇄와 전령은 적대인 적만 고른다.
    script.Custom([=](RE::PlayerCharacter* p) {
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* dodge = data ? data->LookupForm<RE::BGSKeyword>(kDodgeKeywordLocalId, kDodgePlugin) : nullptr;
        for (std::size_t i = 0; i < spots.size() && i < g_melee.targets.size(); ++i) {
            const auto actor = g_melee.targets[i].get();
            if (!actor) continue;
            if (auto* base = actor->GetActorBase(); dodge && base && base->HasKeyword(dodge)) base->RemoveKeyword(dodge);
            // 약탈자의 장비는 매번 다르다. 방패를 든 적이 앞에 서면 첫 타격이 방패에 막혀 스킬이 나가지 않는다.
            for (const auto& [item, held] : actor->GetInventory([](const RE::TESBoundObject& object) {
                     const auto* armour = object.As<RE::TESObjectARMO>();
                     return armour && armour->IsShield();
                 }))
                actor->RemoveItem(item, held.first, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            g_showcase.crowdAt.push_back(ShowcaseSpot(p, spots[i].first, spots[i].second + offset - kShowcaseRight, 8.0f));
            actor->SetPosition(g_showcase.crowdAt.back(), true);
            if (life > 0.0f) SetMeleeTargetLife(actor.get(), life, life);
            if (!actor->IsHostileToActor(p)) actor->StartCombat(p);
        }
    });
    script.Wait(0.6f);
}

// 스카이림 원본 주문을 품은 메타 젬으로 칸을 채우고 켠다.
void FillMetaSlot(RE::PlayerCharacter* p, const GemBuild& build, std::span<const std::uint32_t> children)
{
    auto* data = RE::TESDataHandler::GetSingleton();
    FillGemSlot(kPowerSlot, build);
    SaveLoad::UpdateState([&](PersistentState& st) {
        for (const auto id : children) {
            auto* spell = data ? data->LookupForm<RE::SpellItem>(id, "Skyrim.esm") : nullptr;
            if (!spell) continue;
            if (!p->HasSpell(spell)) p->AddSpell(spell);
            st.slots[kPowerSlot].gem.socketedGems.push_back({ .instanceId = st.nextGemInstanceId++, .gemId = Core::FormatSpellBindingId("Skyrim.esm", id), .level = 1 });
        }
        st.activeAuraMask = kPowerMask;
    });
}

std::vector<MeleeProbeAction> BuildGemSceneActions()
{
    using K = MeleeProbeAction::Kind;
    using Act = std::function<void(RE::PlayerCharacter*)>;
    ShowcaseScript script;
    auto& list = script.list;
    const auto custom = [&](Act fn) { script.Custom(std::move(fn)); };
    const auto wait = [&](float sec, Act each = {}) { script.Wait(sec, std::move(each)); };

    // 0.5의 젬 목록을 그대로 사용한 비교판에는 새 장면을 추가하지 않는다.
    const bool hasDevGemBatch = g_dataPack && g_dataPack->FindGem("gem.Snipe", 1);
    const bool hasPopularGems = g_dataPack && g_dataPack->FindGem("gem.Shroud", 1);

    // 앞에 여럿을 벌려 세운다. 갈래와 연쇄가 옮겨 갈 적이 있어야 보인다.
    static constexpr std::array kCrowd{ std::pair{ 430.0f, 0.0f }, std::pair{ 560.0f, -190.0f }, std::pair{ 560.0f, 190.0f },
        std::pair{ 720.0f, -60.0f }, std::pair{ 760.0f, 300.0f } };
    // 자리에 떨어지거나 깔리는 주문을 볼 때 쓴다. 둘러싼 적은 스킬을 가리고 kCrowd는 너무 멀다.
    static constexpr std::array kField{ std::pair{ 320.0f, 0.0f }, std::pair{ 430.0f, -150.0f }, std::pair{ 430.0f, 150.0f },
        std::pair{ 560.0f, -40.0f }, std::pair{ 600.0f, 220.0f } };
    static constexpr std::array kRing{ std::pair{ 110.0f, 0.0f }, std::pair{ 50.0f, -120.0f }, std::pair{ 50.0f, 120.0f }, std::pair{ 230.0f, 60.0f } };
    // 앞의 셋은 곧 죽고, 회전이 닿는 뒤의 둘은 살아남아 터진 전령을 맞는다.
    static constexpr std::array kFallen{ std::pair{ 110.0f, 0.0f }, std::pair{ 50.0f, -120.0f }, std::pair{ 50.0f, 120.0f }, std::pair{ 140.0f, -95.0f }, std::pair{ 140.0f, 95.0f } };
    static constexpr std::size_t kFaint = 3;
    const auto clear = [&] { ClearShowcaseCrowd(script); };
    const auto crowd = [&](std::span<const std::pair<float, float>> spots, float life, float offset) { StandShowcaseCrowd(script, spots, life, offset); };
    // 다음 장면을 위해 생명을 채우고, 폭발에 밀려난 적을 제자리로 되돌린다.
    const auto heal = [&] {
        custom([](RE::PlayerCharacter*) {
            HideShowcaseMessages();
            for (std::size_t i = 0; i < g_melee.targets.size(); ++i) {
                const auto actor = g_melee.targets[i].get();
                if (!actor || actor->IsDead()) continue;
                // 다른 모드가 최대 생명을 임시로 올리기도 해서 영구값까지만 채우면 다친 채로 시작한다. 넘치는 만큼은 엔진이 버린다.
                constexpr float kFull = 1.0e6f;
                actor->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kHealth, kFull);
                if (i < g_showcase.crowdAt.size() && actor->GetPosition().GetDistance(g_showcase.crowdAt[i]) > 40.0f) actor->SetPosition(g_showcase.crowdAt[i], true);
            }
        });
    };
    const bool onlySkill = g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Skill;
    // 맨 앞의 적을 겨눈다. 적은 밀려나거나 넘어질 수 있어 처음 세운 자리가 아니라 지금 있는 곳을 본다.
    const auto aim = [onlySkill](RE::PlayerCharacter* p) {
        const auto first = g_melee.targets.empty() ? RE::NiPointer<RE::Actor>{} : g_melee.targets.front().get();
        AimPlayerAtPoint(p, first ? first->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, 80.0f } : ShowcaseSpot(p, kCrowd[0].first, 0.0f, onlySkill ? 170.0f : 80.0f));
        g_showcase.facing = p->GetAngle();
    };
    const auto fill = [&](std::uint8_t slot, GemBuild build) {
        custom([=](RE::PlayerCharacter*) {
            FillGemSlot(slot, build);
            (void)RefreshShowcaseStats();
            ProxySpellRuntime::SyncProxySpellsFromState();
            const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            if (!stats) return;
            const auto& s = stats->slotStats[slot];
            LogInfo(std::format("showcase 젬 {} 보조 {}개: 피해 {:.0f}, 투사체 {}, 연쇄 {}, 관통 {}, 갈래 {}, 반복 {}, 범위 ×{:.2f}, 시전 ×{:.2f}.", build.gem,
                build.supports.size(), s.baseHitDamage.TotalAverage(), s.projectileCount, s.chainCount, s.pierceCount, s.forkEnabled, s.spellRepeatCount,
                s.areaMult, s.castSpeedMult));
        });
    };

    // 검을 든 채 주문으로 바꾸면 눌러도 나가지 않는다(스카이림 원본 주문도 같다). 집어넣었다가 다시 꺼내면 나간다.
    const auto readyHands = [&] {
        const auto until = [&](float sec, RE::WEAPON_STATE state) {
            list.push_back({ .kind = K::Wait, .value = sec, .until = [state] {
                const auto* actor = RE::PlayerCharacter::GetSingleton()->AsActorState();
                return actor && actor->GetWeaponState() == state;
            } });
        };
        fill(kSpellSlot, { "gem.Fireball", {} });
        custom([](RE::PlayerCharacter* p) {
            auto* spell = FormIds::Lookup<RE::SpellItem>(FormIds::kProxySpells[kSpellSlot]);
            auto* equip = RE::ActorEquipManager::GetSingleton();
            if (spell && equip) equip->EquipSpell(p, spell, RE::TESForm::LookupByID<RE::BGSEquipSlot>(kRightHandSlotId));
        });
        wait(1.5f);
        custom([](RE::PlayerCharacter* p) { p->DrawWeaponMagicHands(false); });
        until(3.0f, RE::WEAPON_STATE::kSheathed);
        wait(0.6f);
        list.push_back({ .kind = K::Draw });
        until(3.0f, RE::WEAPON_STATE::kDrawn);
        wait(1.0f);
        // 처음 한 번은 눌러도 나가지 않는다. 장면을 시작하기 전에 헛되이 눌러 둔다.
        custom(aim);
        list.push_back({ .kind = K::Hold, .value = 1.6f, .right = true });
        wait(3.0f);
    };

    // 장면 동안 적이 실제로 맞았는지 본다. 발사 수만 세면 투사체가 모두 하늘로 날아가도 통과한다.
    const auto struck = [&](const std::string& name) {
        custom([name](RE::PlayerCharacter*) {
            const auto hit = g_showcase.wounds.size();
            float lost = 0.0f;
            for (const auto& [id, gone] : g_showcase.wounds) lost += gone;
            const auto reaction = HitReaction::GetStatsForTest();
            const auto& before = g_showcase.reactions;
            const auto asked = reaction.flinches + reaction.heavyStuns - before.flinches - before.heavyStuns;
            LogInfo(std::format("showcase {}: 맞은 적 {}/{}, 줄어든 생명 {:.0f}. 움찔 {}(강한 기절 {}, 안 먹힘 {}).",
                name, hit, g_melee.targets.size(), lost, asked, reaction.heavyStuns - before.heavyStuns, reaction.staggersRejected - before.staggersRejected));
            if (g_melee.targets.empty()) return;  // 빈 곳에 쓰는 장면
            // 보호막이 모두 막은 타격은 생명을 깎지 않는다. 맞은 반응이 있었으면 맞은 것이다.
            const auto impact = HitImpact::GetStatsForTest();
            const bool answered = impact.jolts + impact.held > g_showcase.impacts.jolts + g_showcase.impacts.held;
            if (hit == 0 && !answered) ShowcaseFailed(std::format("{}: 아무도 맞지 않음", name));
        });
    };

    // 마우스를 눌러 주문을 모았다가 놓는다. hold가 0이면 짧게 누른다. 나가지 않으면 바로 시전한다.
    const auto cast = [&](std::string name, GemBuild build, float after, int times = 1, std::uint8_t slot = kSpellSlot, float hold = 1.6f) {
        heal();
        fill(slot, build);
        struct CastTrial { std::uint64_t instance{}, before{}; bool failed{}, seen{}; Clock::time_point pressedAt; std::string stages; std::uint32_t stage{}; };
        const auto trial = std::make_shared<CastTrial>();
        custom([slot, trial](RE::PlayerCharacter*) {
            trial->instance = SaveLoad::GetStateCopy().slots[slot].gem.instanceId;
            auto& show = g_showcase;
            show.clearHands = show.equipHand = show.drawHand = GemsRetry(5);
            show.sceneStart = Clock::now();
            show.cast = false;
        });
        list.push_back({ .kind = K::Wait, .value = 8.0f, .run = [slot, name, trial](RE::PlayerCharacter* p) {
            auto& show = g_showcase;
            std::string failure;
            if (!show.cast && PumpHandProxy(*p, slot, show.clearHands, show.equipHand, show.drawHand, ShowcaseSceneSec(), failure)) show.cast = true;
            if (!failure.empty() && !trial->failed) {
                trial->failed = true;
                ShowcaseFailed(std::format("{} 준비 실패 · {}", name, failure));
            }
        }, .until = [trial] { return g_showcase.cast || trial->failed; } });
        custom([name, trial](RE::PlayerCharacter*) {
            if (!g_showcase.cast && !trial->failed) {
                trial->failed = true;
                ShowcaseFailed(std::format("{} 손 장착 시간 초과", name));
            }
        });
        script.Title(name);
        wait(0.5f);
        for (int i = 0; i < times; ++i) {
            custom([aim, slot, trial](RE::PlayerCharacter* p) {
                aim(p);
                g_showcase.casts = ProxySpellRuntime::HandCastCount();
                trial->before = ProxySpellRuntime::HandCastsForTest(slot, trial->instance);
                trial->seen = false;
                g_showcase.hardestHit = 0.0f;
            });
            // 누른 때부터 나갈 때까지를 적는다. 짧게 눌러도 준비가 끝나면 나간다.
            custom([trial](RE::PlayerCharacter*) {
                trial->pressedAt = Clock::now();
                trial->stages.clear();
                trial->stage = 0;
            });
            const auto shot = [trial, slot, name](RE::PlayerCharacter* p) {
                const double since = std::chrono::duration<double>(Clock::now() - trial->pressedAt).count();
                const auto* caster = p->GetMagicCaster(RE::MagicSystem::CastingSource::kRightHand);
                if (const auto stage = caster ? caster->state.underlying() : 0u; stage != trial->stage) {
                    trial->stage = stage;
                    trial->stages += std::format(" {}({:.2f}초)", stage, since);
                }
                if (trial->seen || ProxySpellRuntime::HandCastsForTest(slot, trial->instance) <= trial->before) return;
                trial->seen = true;
                LogInfo(std::format("showcase {}: 누르고 {:.2f}초 뒤에 나감.", name, since));
            };
            constexpr float kTapSec = 0.12f;
            list.push_back({ .kind = K::Hold, .value = hold > 0.0f ? hold : kTapSec, .right = true, .run = shot });
            list.push_back({ .kind = K::Wait, .value = 4.0f, .run = shot, .until = [trial] { return trial->seen || trial->failed; } });
            list.push_back({ .kind = K::Wait, .value = 0.4f, .run = shot });
            custom([trial, name](RE::PlayerCharacter*) { LogInfo(std::format("showcase {}: 엔진의 시전 단계{}", name, trial->stages)); });
            custom([aim, trial, name, slot, onlySkill, gem = build.gem](RE::PlayerCharacter* p) {
                g_showcase.offeringAtCast = SkillBuffRuntime::GetView().offeringSeconds;
                if (const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr)
                    g_showcase.damageAtCast = stats->slotStats[slot].baseHitDamage.TotalAverage();
                if (trial->failed || ProxySpellRuntime::HandCastsForTest(slot, trial->instance) > trial->before) return;
                if (onlySkill) ShowcaseFailed(std::format("{}: 눌러도 나가지 않음", name));
                LogInfo(std::format("showcase {}: 눌러서는 나가지 않아 바로 시전함.", name));
                g_showcase.cast = false;
                aim(p);
                PumpShowcaseCast(p, gem, slot, true);
            });
            wait(after);
            custom([name, slot, trial](RE::PlayerCharacter*) {
                if (!trial->failed && ProxySpellRuntime::HandCastsForTest(slot, trial->instance) <= trial->before)
                    ShowcaseFailed(std::format("{} · 지정한 칸의 젬이 시전되지 않음", name));
            });
        }
        custom([](RE::PlayerCharacter*) { g_showcase.facing.reset(); });
        if (build.gem == "gem.FrostWall" || build.gem == "gem.ManaTempest" || build.gem == "gem.LivingBomb") {
            custom([name, trial](RE::PlayerCharacter*) {
                if (!FieldSpellRuntime::PlacedForTest(trial->instance))
                    ShowcaseFailed(std::format("{} 효과가 생기지 않음", name));
            });
        } else if (build.gem == "gem.Tornado" || build.gem == "gem.Entangle" || build.gem == "gem.Comet" ||
            build.gem == "gem.Contagion" || build.gem == "gem.OrbOfStorms" || build.gem == "gem.Thunderstorm" ||
            build.gem == "gem.Firestorm") {
            // Random impacts can miss the opening volley. Observe this instance
            // only, including damage absorbed by a target's energy shield.
            if (build.gem == "gem.Firestorm" || build.gem == "gem.OrbOfStorms")
                list.push_back({ .kind = K::Wait, .value = build.gem == "gem.Firestorm" ? 3.0f : 4.0f,
                    .until = [trial] { return FieldSpellRuntime::DamagedForTest(trial->instance); } });
            custom([name, trial](RE::PlayerCharacter*) {
                if (!FieldSpellRuntime::DamagedForTest(trial->instance))
                    ShowcaseFailed(std::format("{} · 이 젬에서 나온 피해가 없음", name));
            });
        } else if (build.gem == "gem.ElementalWeakness" || build.gem == "gem.Despair") {
            // 직접 피해가 없다. 다른 장판을 깔기 전 새 적의 저항을 검사한다.
            custom([name, chaos = build.gem == "gem.Despair"](RE::PlayerCharacter*) {
                const auto weakened = std::ranges::count_if(g_melee.targets, [chaos](const auto& handle) {
                    const auto target = handle.get();
                    if (!target) return false;
                    Core::MonsterHitResistance resistance;
                    resistance.poe2 = true;
                    ElementalFieldRuntime::ApplyResistance(target->GetFormID(), resistance, CombatHooks::CombatGeneration(), target.get());
                    if (chaos) return resistance.resistanceReductionPct[static_cast<std::size_t>(Core::DamageType::Chaos)] > 0.0;
                    for (auto type : { Core::DamageType::Cold, Core::DamageType::Fire, Core::DamageType::Lightning })
                        if (!(resistance.resistanceReductionPct[static_cast<std::size_t>(type)] > 0.0)) return false;
                    return true;
                });
                LogInfo(std::format("showcase {}: 저항이 내려간 적 {}명.", name, weakened));
                if (weakened == 0) ShowcaseFailed(std::format("{}: 저항 감소가 없음", name));
            });
        } else {
            struck(name);
        }
    };

    const auto arm = [&](RE::FormID weapon, RE::FormID ammoId) {
        script.Arm(weapon, 0);
        custom([=](RE::PlayerCharacter* p) {
            auto* ammo = RE::TESForm::LookupByID<RE::TESAmmo>(ammoId);
            auto* equip = RE::ActorEquipManager::GetSingleton();
            if (!ammo || !equip) return;
            p->AddObjectToContainer(ammo, nullptr, 60, nullptr);
            equip->EquipObject(p, ammo, nullptr, 60, nullptr, false, true, false, true);
        });
        wait(3.0f);
    };
    const auto shoot = [&](std::string name, GemBuild build, float draw, float after) {
        heal();
        fill(kBowRootSlot, build);
        wait(1.2f);
        script.Title(name);
        custom([aim](RE::PlayerCharacter* p) {
            aim(p);
            Bow::Begin(p);
            g_showcase.shotCursor = Bow::Cursor();
        });
        if (build.gem == "gem.Snipe") {
            custom([](RE::PlayerCharacter*) { g_showcase.triggers = ColdBowRuntime::ExplosionsForTest(); });
            list.push_back({ .kind = K::Hold, .value = draw, .right = true, .until = [seen = false]() mutable {
                // 테스트와 활 갱신 중 어느 쪽이 먼저여도 완전히 당긴 상태를 한 프레임 관측한다.
                const bool full = ColdBowRuntime::ReadDraw(RE::PlayerCharacter::GetSingleton()).phase == Core::SnipeDraw::Phase::Full;
                return std::exchange(seen, full) && full;
            } });
        } else {
            list.push_back({ .kind = K::Hold, .value = draw, .right = true });
        }
        wait(after);
        custom([name](RE::PlayerCharacter* p) {
            const auto shots = Bow::EventsSince(g_showcase.shotCursor);
            Bow::End(p);
            g_showcase.facing.reset();
            const auto launched = std::ranges::count_if(shots, [](const auto& e) { return e.kind == Bow::Kind::Launch; });
            LogInfo(std::format("showcase {}: 발사 {}번.", name, launched));
            if (launched == 0) ShowcaseFailed(std::format("{} 발사 안 됨", name));
            for (const auto& e : shots) {
                if (e.kind != Bow::Kind::HitData || e.site != 0 || e.aggressor != p->GetFormID()) continue;
                if (e.rawDamage > 0.0 && std::exchange(g_showcase.guardsLogged, true)) continue;
                if (auto* hit = RE::TESForm::LookupByID<RE::Actor>(e.target))
                    LogInfo(std::format("showcase {}: 엔진이 계산한 화살 피해 {:.1f}. {}", name, e.rawDamage, DescribeDamageGuards(p, hit)));
                break;
            }
        });
        if (build.gem == "gem.OilGrenade") {
            custom([](RE::PlayerCharacter*) {
                if (std::ranges::none_of(g_melee.targets, [](const auto& h) {
                    const auto a = h.get();
                    return a && BowExpansionRuntime::CoveredInOil(a->GetFormID());
                })) ShowcaseFailed("기름 유탄이 적에게 기름을 묻히지 못함");
            });
        } else {
            struck(name);
        }
    };
    const auto spin = [&](std::string name, float sec) {
        script.Title(name);
        custom([](RE::PlayerCharacter*) { g_showcase.spins = CycloneRuntime::GetTelemetry().areaHitTicks; });
        wait(0.6f);
        list.push_back({ .kind = K::Hold, .value = sec, .right = true });
        wait(1.6f);
        custom([name](RE::PlayerCharacter* p) {
            const auto ticks = CycloneRuntime::GetTelemetry().areaHitTicks - g_showcase.spins;
            LogInfo(std::format("showcase {}: 회전 타격 {}번.", name, ticks));
            if (ticks == 0) ShowcaseFailed(std::format("{} 돌지 않음 ({})", name, DescribeCycloneBlockers(p)));
        });
    };
    // 전령은 무기로 죽인 적에서 터진다. 곧 죽을 적을 얼리고 감전시켜 두면 셋이 함께 보인다. 번개는 그다음 적중에서 떨어진다.
    // mask는 켜 둔 전령의 칸이다. 하나라도 터지지 않으면 실패로 적는다.
    const auto heralds = [&](const char* name, std::uint16_t mask) {
        const bool plague = (mask & kHeraldMask) == 0;
        crowd(kFallen, kCrowdLife, 0.0f);
        custom([=](RE::PlayerCharacter*) {
            const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            g_showcase.heraldsBefore = NativeAttackRuntime::GetTriggerCounts();
            g_showcase.boltsBefore = NativeAttackRuntime::GetDiagnosticsForTest().thunderBolts;
            for (std::size_t i = 0; i < kFaint && i < g_melee.targets.size(); ++i) {
                const auto target = g_melee.targets[i].get();
                if (!target) continue;
                if (plague && stats) {
                    if (!AilmentRuntime::ApplyBowPoison(target.get(), 1.0, 20.0, *stats)) ShowcaseFailed("역병의 전령: 중독을 걸지 못함");
                } else {
                    AilmentRuntime::ForceFreezeForTest(target->GetFormID(), 30.0);
                    AilmentRuntime::ForceShockForTest(target->GetFormID(), 30.0);
                }
                auto* values = target->AsActorValueOwner();
                values->SetActorValue(RE::ActorValue::kHealRate, 0.0f);
                values->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kHealth, kFaintLife - values->GetPermanentActorValue(RE::ActorValue::kHealth));
                // 한꺼번에 죽지 않고 차례로 터지게 남은 생명을 다르게 둔다.
                const float left = 1.0f + static_cast<float>(i) * 3.0f;
                values->DamageActorValue(RE::ActorValue::kHealth, std::max(0.0f, values->GetActorValue(RE::ActorValue::kHealth) - left));
            }
        });
        spin(name, 3.4f);
        if (plague) custom([name](RE::PlayerCharacter*) {
            std::size_t spread = 0;
            for (std::size_t i = kFaint; i < g_melee.targets.size(); ++i)
                if (const auto target = g_melee.targets[i].get()) spread += AilmentRuntime::CapturePoisonsForSpread(target.get()).size();
            LogInfo(std::format("showcase {}: 살아남은 적에게 옮은 중독 {}개.", name, spread));
            if (spread == 0) ShowcaseFailed(std::format("{}: 중독이 옮지 않음", name));
        });
        else custom([name, mask](RE::PlayerCharacter*) {
            const auto counts = NativeAttackRuntime::GetTriggerCounts();
            const auto& before = g_showcase.heraldsBefore;
            const auto ice = counts.ice - before.ice, ash = counts.ash - before.ash;
            const auto bolts = NativeAttackRuntime::GetDiagnosticsForTest().thunderBolts - g_showcase.boltsBefore;
            LogInfo(std::format("showcase {}: 얼음 폭발 {}번, 재 폭발 {}번, 낙뢰 {}번(감전 처치 {}번). 쓰러진 적 {}/{}.", name, ice, ash, bolts, counts.thunder - before.thunder,
                std::ranges::count_if(g_melee.targets, [](const auto& h) { const auto a = h.get(); return a && a->IsDead(); }), kFaint));
            std::string silent;
            if ((mask & (1u << 4)) && ice == 0) silent += " 얼음";
            if ((mask & (1u << 5)) && ash == 0) silent += " 재";
            if ((mask & (1u << 6)) && bolts == 0) silent += " 천둥";
            if (!silent.empty()) ShowcaseFailed(std::format("{}: 터지지 않은 전령:{}", name, silent));
        });
    };

    // 정신력 젬을 켠다. mask에 없는 칸은 꺼진다. 켜지는 순간의 빛은 실제 경로가 낸다.
    const auto light = [&](std::uint8_t slot, GemBuild build, std::uint16_t mask) {
        custom([=](RE::PlayerCharacter*) {
            HideShowcaseMessages();
            FillGemSlot(slot, build);
            SaveLoad::UpdateState([=](PersistentState& st) { st.activeAuraMask = mask; });
            const auto stats = RefreshShowcaseStats();
            ProxySpellRuntime::SyncProxySpellsFromState();
            if (!stats || (stats->effectiveActiveAuraMask & mask) != mask) ShowcaseFailed(std::format("{}: 정신력 {}로 켜지지 않음", build.gem, stats ? stats->maxSpirit : 0));
        });
    };
    // 권능은 포효 키로 쓴다.
    const auto usePower = [&](std::string name, std::function<RE::SpellItem*()> find) {
        custom([=](RE::PlayerCharacter* p) {
            auto* spell = find();
            auto* equip = RE::ActorEquipManager::GetSingleton();
            if (!spell || !equip || !p->HasSpell(spell)) return ShowcaseFailed(std::format("{}: 권능을 배우지 못함", name));
            equip->EquipSpell(p, spell);
        });
        wait(0.5f);
        custom([](RE::PlayerCharacter*) { (void)MeleeProbe::SendButton(RE::UserEvents::GetSingleton()->shout, 1.0f, 0.0f); });
        wait(0.12f);
        custom([](RE::PlayerCharacter*) { (void)MeleeProbe::SendButton(RE::UserEvents::GetSingleton()->shout, 0.0f, 0.12f); });
    };
    const auto shout = [&](std::uint8_t slot) {
        usePower(std::format("칸 {}", slot + 1), [slot] { return FormIds::Lookup<RE::SpellItem>(FormIds::kProxyPowers[slot]); });
    };
    // done이 참이 될 때까지 기다리고, 끝내 되지 않으면 실패로 적는다.
    const auto expect = [&](std::string name, float limit, std::function<bool()> done, Act each = {}) {
        list.push_back({ .kind = K::Wait, .value = limit, .run = std::move(each), .until = done });
        custom([=](RE::PlayerCharacter*) {
            LogInfo(std::format("showcase {}: {}.", name, done() ? "됨" : "안 됨"));
            if (!done()) ShowcaseFailed(std::format("{} 안 됨", name));
        });
    };
    static constexpr std::uint16_t kBothPowers = kPowerMask | (1u << kSecondPowerSlot);
    const auto buff = [] { return BuffRuntime::GetBuffViews()[kPowerSlot]; };
    const auto charges = [](Core::ChargeKind kind) {
        const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        return stats ? stats->charges[Core::Index(kind)] : std::uint8_t{};
    };

    constexpr float kNoon = 13.0f;
    script.hour = kNoon;
    script.View(false);
    script.Arm(kIronSwordId, 0);
    custom([](RE::PlayerCharacter* p) {
        auto* values = p->AsActorValueOwner();
        for (const auto value : { RE::ActorValue::kHealth, RE::ActorValue::kMagicka, RE::ActorValue::kStamina })
            values->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, value, 3000.0f);
        WearShowcaseAttributes(p);
        DressShowcase(p);
        // 설치된 타격 연출 모드가 치명타마다 화면에 제 붉은 섬광을 얹는다. 우리 연출이 보이게 치명타가 필요한 장면에서만 켠다.
        CombatHooks::SetTestCritOverride(0);
        for (std::uint8_t slot = 0; slot < FullGemBuild().size(); ++slot) FillGemSlot(slot, FullGemBuild()[slot]);
        g_shownGems.clear();
        SaveLoad::UpdateState([](PersistentState& st) { st.activeAuraMask = kHeraldMask; });
        ClearShowcaseGrass();
        // 가방에는 공개된 보조 젬과 스킬 젬을 하나씩 둔다.
        for (const auto& [id, gem] : g_dataPack->AllGems()) {
            const auto form = Core::GemForms::ActiveForm(1, id);
            if (auto* item = form ? FormIds::Lookup<RE::TESObjectMISC>(form) : nullptr) p->AddObjectToContainer(item, nullptr, 1, nullptr);
        }
        const auto stats = RefreshShowcaseStats();
        ProxySpellRuntime::SyncProxySpellsFromState();
        if (!stats) return ShowcaseFailed("능력치를 계산하지 못함");
        LogInfo(std::format("showcase 젬 풀장착: 정신력 {}/{}, 켜진 칸 {:03X}.", stats->reservedSpirit, stats->maxSpirit, stats->effectiveActiveAuraMask));
        if ((stats->effectiveActiveAuraMask & kHeraldMask) != kHeraldMask) ShowcaseFailed("전령 셋이 함께 켜지지 않음");
    });
    wait(1.5f);

    // 새 게임이면 설정을 재생하는 모드가 1분 남짓 안내 창과 알림을 띄운다. 창이 뜨면 시전이 끊기고 스킬 화면이 닫히므로(결정 311) 다 끝난 뒤에 시작한다.
    list.push_back({ .kind = K::Wait, .value = 200.0f, .until = [replay = McmReplay{}]() mutable {
        auto* data = RE::TESDataHandler::GetSingleton();
        return !data || !data->LookupModByName("McmRecorder.esp") || replay.Finished();
    } });
    // 기다리는 동안 집어넣은 무기를 다시 꺼낸다.
    script.Arm(kIronSwordId, 0);

    crowd(kCrowd, kCrowdLife, kShowcaseRight);
    readyHands();
    // scenes=popular와 conditions는 준비만 남기고 새 스킬 장면으로 바로 간다. impacts는 맞은 반응이 다른 장면 몇 개만 돈다.
    const bool onlyImpacts = g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Impacts;
    const bool onlyPopular = g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Popular || g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Conditions ||
        g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Eviscerate;
    const auto readySize = static_cast<std::ptrdiff_t>(list.size());
    const auto readyScenes = g_showcase.scenes;
    if (hasDevGemBatch) {
        crowd(kCrowd, kCrowdLife, kShowcaseRight);
        cast("원소 약화 + 지속시간 연장 II", { "gem.ElementalWeakness", { "sup.ProlongedDuration2" } }, 2.3f);
        cast("서리 폭탄 + 범위 확대 II", { "gem.FrostBomb", { "sup.MagnifiedArea2" } }, 5.0f);
        crowd(kCrowd, kCrowdLife, kShowcaseRight);
    }
    cast("화염구: 보조 없음", { "gem.Fireball", {} }, 2.4f);
    cast("화염구: 다중 사격 II", { "gem.Fireball", { "sup.Multishot2" } }, 2.4f);
    cast("화염구: 다중 사격 II + 갈래", { "gem.Fireball", { "sup.Multishot2", "sup.Fork" } }, 2.8f);
    cast("화염구: 촉발 + 범위 집중", { "gem.Fireball", { "sup.Unleash", "sup.ConcentratedArea", "sup.FirePenetration1" } }, 3.4f);
    cast("화염구: 연쇄 I + 중독 I", { "gem.Fireball", { "sup.Chain1", "sup.Poison1", "sup.FirePenetration1" } }, 3.0f);
    cast("화염구: 보조 다섯", FullGemBuild()[0], 2.4f, 2);
    cast("전기불꽃: 보조 없음", { "gem.Spark", {} }, 2.6f);
    cast("전기불꽃: 촉발 + 관통 II", { "gem.Spark", { "sup.Unleash", "sup.Pierce2", "sup.LightningPenetration" } }, 3.4f);
    cast("전기불꽃: 연쇄 I + 다중 사격 I", { "gem.Spark", { "sup.Chain1", "sup.Multishot1", "sup.RapidCasting1" } }, 3.0f);
    cast("전기불꽃: 보조 다섯", FullGemBuild()[1], 2.6f, 2);
    cast("서리 구체: 보조 없음", { "gem.FrostBolt", {} }, 4.6f);
    cast("서리 구체: 다중 사격 II + 범위 확대 I", { "gem.FrostBolt", { "sup.Multishot2", "sup.MagnifiedArea1", "sup.ColdPenetration" } }, 4.6f);
    cast("서리 구체: 촉발 + 핵심 조준 치명타", { "gem.FrostBolt", { "sup.Unleash", "sup.PinpointCritical", "sup.RapidCasting1" } }, 4.6f);
    cast("서리 화살침: 보조 없음", { "gem.FrostDarts", {} }, 2.4f);
    cast("서리 화살침: 관통 I + 다중 사격 I", { "gem.FrostDarts", { "sup.Pierce1", "sup.Multishot1", "sup.ColdPenetration" } }, 2.6f);
    cast("서리 화살침: 갈래 + 연쇄 I", { "gem.FrostDarts", { "sup.Fork", "sup.Chain1", "sup.RapidCasting2" } }, 2.8f);
    cast("구형 번개: 보조 없음", { "gem.BallLightning", {} }, 4.6f);
    cast("구형 번개: 다중 사격 II + 범위 확대 I", { "gem.BallLightning", { "sup.Multishot2", "sup.MagnifiedArea1" } }, 5.0f);
    cast("구형 번개: 촉발 + 빠른 시전 II", { "gem.BallLightning", { "sup.Unleash", "sup.RapidCasting2", "sup.LightningPenetration" } }, 5.0f);
    cast("연쇄 번개: 보조 없음", { "gem.Arc", {} }, 1.8f);
    cast("연쇄 번개: 연쇄 I + 번개 관통", { "gem.Arc", { "sup.Chain1", "sup.LightningPenetration" } }, 1.8f);
    cast("연쇄 번개: 다중 사격 II + 갈래", { "gem.Arc", { "sup.Multishot2", "sup.Fork" } }, 2.0f);
    cast("연쇄 번개: 보조 다섯", FullGemBuild()[2], 1.8f, 3);
    cast("얼음 폭발: 보조 없음", { "gem.IceNova", {} }, 3.0f);
    cast("얼음 폭발: 주문 메아리 + 범위 확대 I", FullGemBuild()[3], 4.6f);
    cast("얼음 폭발: 촉발 + 범위 집중", { "gem.IceNova", { "sup.Unleash", "sup.ConcentratedArea", "sup.PinpointCritical" } }, 3.6f);
    // 돌발은 적에게 걸린 원소 상태 이상을 소모해 터진다.
    const auto frozen = [&] {
        custom([](RE::PlayerCharacter*) {
            for (const auto& handle : g_melee.targets)
                if (const auto target = handle.get()) AilmentRuntime::ForceFreezeForTest(target->GetFormID(), 30.0);
        });
    };
    frozen();
    cast("돌발: 얼어붙은 적", { "gem.Snap", {} }, 3.0f);
    frozen();
    cast("돌발: 범위 확대 I + 냉기 관통", { "gem.Snap", { "sup.MagnifiedArea1", "sup.ColdPenetration" } }, 3.0f);

    frozen();
    cast("돌발: 범위 집중 + 지속되는 충격 I", { "gem.Snap", { "sup.ConcentratedArea", "sup.EnduringImpact1", "sup.RapidCasting1" } }, 3.0f);

    // ---- 주문과 함께 쓰는 정신력 젬 ----
    light(kPowerSlot, { "gem.Archmage", {} }, kPowerMask);
    script.Title("대마법사 켜기");
    wait(1.8f);
    cast("대마법사 + 연쇄 번개", FullGemBuild()[2], 1.8f, 2);
    light(kPowerSlot, { "gem.SiphonElements", {} }, kPowerMask);
    script.Title("원소 착취: 상태 이상에서 잔류물 얻기");
    // 발밑에 남긴 것은 곧바로 주워져 보이지 않는다. 줍는 거리 밖에 세 가지를 먼저 놓는다.
    custom([](RE::PlayerCharacter* p) {
        const float yaw = p->GetAngleZ();
        const RE::NiPoint3 ahead{ std::sin(yaw), std::cos(yaw), 0.0f }, right{ std::cos(yaw), -std::sin(yaw), 0.0f };
        float side = 0.0f;
        for (const auto kind : { Core::InfusionKind::Fire, Core::InfusionKind::Cold, Core::InfusionKind::Lightning }) {
            InfusionRuntime::LeaveRemnants(kind, 1, p->GetPosition() + ahead * 150.0f + right * side, CombatHooks::CombatGeneration());
            side += 75.0f;
        }
    });
    wait(2.6f);
    // 원소 상태 이상이 걸릴 때마다 확률로 잔류물이 남는다. 플레이어가 있는 자리에서도 남겨 걸어가 줍는 것까지 보인다.
    expect("원소 착취의 화염 주입", 14.0f, [] { return InfusionRuntime::Counts()[Core::Index(Core::InfusionKind::Fire)] > 0; }, [](RE::PlayerCharacter* p) {
        const auto now = Clock::now();
        if (now < g_showcase.nextBeat) return;
        g_showcase.nextBeat = now + std::chrono::milliseconds(700);
        const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const auto target = g_melee.targets.empty() ? RE::NiPointer<RE::Actor>{} : g_melee.targets[g_showcase.beats++ % g_melee.targets.size()].get();
        if (!stats || !target) return;
        InfusionRuntime::OnAilments(target.get(), *stats, true, false, false, CombatHooks::CombatGeneration());
        if (g_showcase.beats % 4 == 0) InfusionRuntime::LeaveRemnants(Core::InfusionKind::Fire, 1, p->GetPosition(), CombatHooks::CombatGeneration());
    });
    wait(1.0f);
    cast("원소 착취 + 화염구: 주입된 폭발", { "gem.Fireball", { "sup.Multishot2" } }, 3.0f);

    // 충전은 적을 얼리거나 강하게 기절시켜 얻는다. 충전 제어는 10초마다 하나를 써서 힘으로 바꾼다.
    light(kPowerSlot, { "gem.CombatFrenzy", {} }, kPowerMask);
    script.Title("전투 격분 켜기");
    wait(1.8f);
    light(kSecondPowerSlot, { "gem.ChargeRegulation", {} }, kBothPowers);
    script.Title("충전 제어 켜기");
    wait(1.8f);
    script.Title("전투 격분 + 충전 제어: 적을 얼려 충전 얻기");
    custom([](RE::PlayerCharacter*) {
        const auto target = g_melee.targets.empty() ? RE::NiPointer<RE::Actor>{} : g_melee.targets.front().get();
        if (!target) return;
        Core::DamagePacket hit;
        hit.byType[static_cast<std::size_t>(Core::DamageType::Physical)] = hit.byType[static_cast<std::size_t>(Core::DamageType::Cold)] = { 1e6, 1e6 };
        Core::SkillAilmentModifiers modifiers;
        modifiers.heavyStunCharges.chancePct = 100.0;
        (void)AilmentRuntime::ApplyPlayerHitAilments(target.get(), hit, false, AilmentRuntime::HitKind::Attack, 0.0, false, 0.0, 0.0, 0.0, false, 0.0, modifiers);
    });
    expect("전투 격분의 충전", 3.0f, [=] { return charges(Core::ChargeKind::Frenzy) > 0; });
    wait(2.0f);
    expect("충전 제어의 소모", 12.0f, [=] { return charges(Core::ChargeKind::Frenzy) == 0; });
    wait(1.6f);

    // ---- 스카이림 원본 주문을 품고 저절로 쏘는 메타 젬. 채우는 데 드는 시간을 줄이려고 에너지는 큰 적중 하나로 채운다. ----
    const auto meta = [&](const std::string& name, std::string_view gem, std::vector<std::uint32_t> children, bool ailment) {
        custom([=](RE::PlayerCharacter* p) {
            FillMetaSlot(p, { gem, {} }, children);
            const auto stats = RefreshShowcaseStats();
            if (!stats || (stats->effectiveActiveAuraMask & kPowerMask) == 0) ShowcaseFailed(std::format("{}: 켜지지 않음", name));
            g_showcase.beats = 0;
        });
        heal();
        script.Title(name);
        wait(1.6f);
        custom([aim](RE::PlayerCharacter* p) {
            aim(p);
            g_showcase.triggers = MetaRuntime::GetSlotViews()[kPowerSlot].triggers;
        });
        for (int i = 0; i < 3; ++i) {
            custom([=](RE::PlayerCharacter*) {
                const auto target = g_melee.targets.empty() ? RE::NiPointer<RE::Actor>{} : g_melee.targets[static_cast<std::size_t>(i) % g_melee.targets.size()].get();
                if (!target) return;
                if (ailment) MetaRuntime::ReportAilments(target.get(), true, 1.0e7, false, false);
                else MetaRuntime::ReportCrit(target.get(), 1.0e7, false);
            });
            wait(1.7f);
        }
        custom([name](RE::PlayerCharacter*) {
            g_showcase.facing.reset();
            const auto fired = MetaRuntime::GetSlotViews()[kPowerSlot].triggers - g_showcase.triggers;
            LogInfo(std::format("showcase {}: 발동 {}번.", name, fired));
            if (fired == 0) ShowcaseFailed(std::format("{}: 발동하지 않음", name));
        });
        struck(name);
    };
    meta("치명타 시 시전: 화염구 + 얼음 송곳", "gem.CastOnCriticalStrike", { kVanillaFireball, kVanillaIceSpike }, false);
    meta("원소 상태 이상 시 시전: 번개 화살 + 화염구", "gem.CastOnElementalAilment", { kVanillaLightningBolt, kVanillaFireball }, true);

    // ---- 활과 석궁 ----
    light(kPowerSlot, { "gem.SnipersMark", {} }, 0);
    arm(kBowWeapon, kBowAmmo);
    if (hasDevGemBatch) {
        crowd(kCrowd, kCrowdLife, kShowcaseRight);
        light(kPowerSlot, { "gem.FreezingMark", { "sup.CooldownRecovery2" } }, 0);
        script.Title("동결의 징표 + 재사용 대기시간 회복 II");
        custom(aim);
        wait(0.3f);
        shout(kPowerSlot);
        expect("동결의 징표", 2.0f, [] {
            const auto first = g_melee.targets.empty() ? RE::NiPointer<RE::Actor>{} : g_melee.targets.front().get();
            return first && SkillBuffRuntime::BeforeFreeze(first->GetFormID()).serial;
        });
        shoot("정시 저격 + 원소 병기 II", { "gem.Snipe", { "sup.ElementalArmament2" } }, 4.0f, 2.6f);
        expect("저격 정시 폭발", 1.0f, [] { return ColdBowRuntime::ExplosionsForTest() > g_showcase.triggers; });
        light(kPowerSlot, { "gem.SnipersMark", {} }, 0);
        crowd(kCrowd, kCrowdLife, kShowcaseRight);
    }
    shoot("번개 화살: 보조 없음", { "gem.LightningArrow", {} }, 1.8f, 2.4f);
    shoot("번개 화살: 갈래 + 관통 I", { "gem.LightningArrow", { "sup.Fork", "sup.Pierce1", "sup.LightningPenetration" } }, 1.8f, 2.6f);
    shoot("번개 화살: 다중 사격 II + 연쇄 I", FullGemBuild()[8], 1.8f, 2.8f);
    shoot("얼음 화살: 보조 없음", { "gem.IceShot", {} }, 1.8f, 2.6f);
    shoot("얼음 화살: 다중 사격 II + 관통 II", { "gem.IceShot", { "sup.Multishot2", "sup.Pierce2", "sup.ColdPenetration" } }, 1.8f, 2.8f);
    shoot("얼음 화살: 갈래 + 연쇄 I", { "gem.IceShot", { "sup.Fork", "sup.Chain1", "sup.PinpointCritical" } }, 1.8f, 2.8f);
    shoot("독 폭발 화살: 보조 없음", { "gem.PoisonBurstArrow", {} }, 1.8f, 3.2f);
    if (hasPopularGems)
        shoot("독 폭발 화살: 효율 II + 범위 확대 I", { "gem.PoisonBurstArrow", { "sup.Efficiency2", "sup.MagnifiedArea1", "sup.Multishot1" } }, 1.8f, 3.4f);
    else
        shoot("독 폭발 화살: 중독 I + 범위 확대 I", { "gem.PoisonBurstArrow", { "sup.Poison1", "sup.MagnifiedArea1", "sup.Multishot1" } }, 1.8f, 3.4f);
    shoot("폭풍 소환사 화살: 보조 없음", { "gem.StormcallerArrow", {} }, 1.8f, 4.2f);
    shoot("폭풍 소환사 화살: 다중 사격 II + 범위 확대 I", { "gem.StormcallerArrow", { "sup.Multishot2", "sup.MagnifiedArea1", "sup.LightningPenetration" } }, 1.8f, 4.4f);
    shoot("폭풍 소환사 화살: 연쇄 I + 범위 집중", { "gem.StormcallerArrow", { "sup.Chain1", "sup.ConcentratedArea", "sup.EnduringImpact2" } }, 1.8f, 4.4f);
    shoot("화살비: 보조 없음", { "gem.RainOfArrows", {} }, 2.2f, 4.6f);
    shoot("화살비: 다중 사격 II + 범위 확대 I", { "gem.RainOfArrows", { "sup.Multishot2", "sup.MagnifiedArea1" } }, 2.2f, 5.0f);
    shoot("화살비: 포악함 I + 중독 I", { "gem.RainOfArrows", { "sup.Brutality1", "sup.Poison1", "sup.ConcentratedArea" } }, 2.2f, 5.0f);
    script.Title("저격수의 징표");
    custom(aim);
    wait(0.3f);
    shout(kPowerSlot);
    expect("저격수의 징표", 2.0f, [] { return !SkillBuffRuntime::GetView().marks.empty(); });
    wait(1.2f);
    custom([](RE::PlayerCharacter*) { CombatHooks::SetTestCritOverride(1); });
    shoot("저격수의 징표 + 번개 화살 치명타", { "gem.LightningArrow", { "sup.LightningPenetration", "sup.PinpointCritical" } }, 1.8f, 2.6f);
    custom([](RE::PlayerCharacter*) { CombatHooks::SetTestCritOverride(0); });
    if (auto* data = RE::TESDataHandler::GetSingleton()) {
        const auto* crossbow = data->LookupForm<RE::TESObjectWEAP>(0x801, "Dawnguard.esm");
        const auto* bolt = data->LookupForm<RE::TESAmmo>(0xBB3, "Dawnguard.esm");
        if (crossbow && bolt) {
            arm(crossbow->GetFormID(), bolt->GetFormID());
            shoot("파편 탄환: 보조 없음", { "gem.FragmentationRounds", {} }, kCrossbowTriggerSec, 3.6f);
            shoot("파편 탄환: 갈래 + 핵심 조준 치명타", { "gem.FragmentationRounds", { "sup.Fork", "sup.PinpointCritical", "sup.FirePenetration1" } }, kCrossbowTriggerSec, 3.6f);
            shoot("파편 탄환: 포악함 I + 다중 사격 I", { "gem.FragmentationRounds", { "sup.Brutality1", "sup.Multishot1", "sup.EnduringImpact1" } }, kCrossbowTriggerSec, 3.6f);
            shoot("우박폭풍 탄환: 보조 없음", { "gem.HailstormRounds", {} }, kCrossbowTriggerSec, 5.4f);
            shoot("우박폭풍 탄환: 다중 사격 II + 냉기 관통", { "gem.HailstormRounds", { "sup.Multishot2", "sup.ColdPenetration", "sup.PinpointCritical" } }, kCrossbowTriggerSec, 5.4f);
        } else {
            custom([](RE::PlayerCharacter*) { ShowcaseFailed("Dawnguard의 석궁과 볼트가 없음"); });
        }
    }

    // ---- 몸을 지키는 정신력 젬과 깃발, 공물 ----
    fill(kBowRootSlot, FullGemBuild()[8]);
    crowd(kRing, kWallLife, 0.0f);
    script.Arm(kIronSwordId, 0);
    light(kPowerSlot, { "gem.IronWard", {} }, kPowerMask);
    script.Title("철의 수호: 막은 피해 모으기");
    custom([buff](RE::PlayerCharacter*) { g_showcase.triggers = buff().releases; });
    wait(4.0f, [buff](RE::PlayerCharacter*) {
        const auto now = Clock::now();
        if (now < g_showcase.nextBeat) return;
        g_showcase.nextBeat = now + std::chrono::milliseconds(400);
        BuffRuntime::ReportPhysicalMitigated(buff().maxStoredDamagePoe * 0.4);
    });
    heal();
    script.Title("철의 수호: 방출");
    shout(kPowerSlot);
    expect("철의 수호 방출", 2.0f, [buff] { return buff().releases > g_showcase.triggers; });
    wait(1.6f);
    struck("철의 수호 방출");

    light(kPowerSlot, { "gem.ArcticArmour", { "sup.ColdPenetration", "sup.PinpointCritical", "sup.EnduringImpact2" } }, kPowerMask);
    script.Title("한기의 방어구: 서리 두르기");
    expect("한기의 방어구 단계", 12.0f, [buff] { return buff().stages > 0 && buff().stages >= std::min(buff().maxStages, 3u); });
    heal();
    script.Title("한기의 방어구: 때린 적에게 되받아치기");
    custom([buff](RE::PlayerCharacter*) { g_showcase.triggers = buff().bursts; });
    for (std::size_t i = 0; i < 3; ++i) {
        custom([i](RE::PlayerCharacter*) {
            if (const auto target = i < g_melee.targets.size() ? g_melee.targets[i].get() : RE::NiPointer<RE::Actor>{}) BuffRuntime::ReportMeleeHitOnPlayer(target.get());
        });
        wait(0.8f);
    }
    expect("한기의 방어구 반격", 1.0f, [buff] { return buff().bursts > g_showcase.triggers; });
    struck("한기의 방어구 반격");
    wait(0.8f);

    light(kPowerSlot, { "gem.TimeOfNeed", {} }, kPowerMask);
    script.Title("긴요한 시기: 주기마다 회복");
    custom([buff](RE::PlayerCharacter* p) {
        g_showcase.triggers = buff().recoveries;
        g_showcase.keepWound = true;
        auto* values = p->AsActorValueOwner();
        values->DamageActorValue(RE::ActorValue::kHealth, values->GetActorValue(RE::ActorValue::kHealth) * 0.6f);
    });
    expect("긴요한 시기의 회복", 16.0f, [buff] { return buff().recoveries > g_showcase.triggers; });
    wait(1.8f);
    custom([](RE::PlayerCharacter* p) {
        g_showcase.keepWound = false;
        RestorePlayerVitals(p, true, true);
    });

    if (hasDevGemBatch) {
        // 두 정신력 젬이 같은 피격에 각각 한 번씩 반응하는지 본다.
        crowd(kRing, kCrowdLife, 0.0f);
        light(kPowerSlot, { "gem.WindDancer", {} }, kPowerMask);
        light(kSecondPowerSlot, { "gem.GhostDance", {} }, kBothPowers);
        script.Title("바람의 무희 + 혼의 춤");
        expect("바람의 무희와 혼의 춤 단계", 12.0f, [] {
            const auto views = BuffRuntime::GetBuffViews();
            return views[kPowerSlot].kind == BuffRuntime::BuffKind::WindDancer && views[kPowerSlot].stages &&
                views[kSecondPowerSlot].kind == BuffRuntime::BuffKind::GhostDance && views[kSecondPowerSlot].stages;
        });
        heal();
        custom([](RE::PlayerCharacter*) {
            const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            if (stats) EvasiveBuffRuntime::OnHit(*stats, CombatHooks::CombatGeneration());
        });
        expect("강풍 반격과 유령 연막 소모", 2.0f, [] {
            const auto views = BuffRuntime::GetBuffViews();
            return views[kPowerSlot].bursts == 1 && views[kSecondPowerSlot].recoveries == 1;
        });
        wait(1.0f);
        struck("바람의 무희 반격");
        light(kSecondPowerSlot, FullGemBuild()[kSecondPowerSlot], 0);

        // 같은 버튼으로 회전하지 않도록 회오리바람 자리에 검 젬을 한 개씩 둔다.
        const auto warcryStrike = [&](std::string name, GemBuild cry, GemBuild sword, bool power) {
            crowd(kRing, kCrowdLife, 0.0f);
            light(kPowerSlot, cry, 0);
            fill(kSpinSlot, sword);
            script.Title(name);
            if (power) {
                custom([](RE::PlayerCharacter*) {
                    const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
                    if (stats) PassiveRuntime::GainCharge(*stats, Core::ChargeKind::Frenzy, 2, CombatHooks::CombatGeneration());
                });
                expect("내장 적출의 격분 준비", 2.0f, [charges] { return charges(Core::ChargeKind::Frenzy) > 0; });
            }
            shout(kPowerSlot);
            expect(name + " 강화와 표식", 2.0f, [power] {
                const auto cryView = WarcryRuntime::GetView(!power);
                return cryView.remaining && cryView.enemies >= (power ? 2u : 1u);
            });
            custom([power, aim](RE::PlayerCharacter* p) {
                aim(p);
                g_showcase.triggers = WarcryRuntime::GetView(!power).remaining;
            });
            list.push_back({ .kind = power ? K::Hold : K::Tap, .value = 0.6f, .right = true });
            wait(2.4f);
            custom([power, name](RE::PlayerCharacter*) {
                g_showcase.facing.reset();
                const auto id = SaveLoad::GetStateCopy().slots[kSpinSlot].gem.instanceId;
                const auto after = WarcryRuntime::GetView(!power).remaining;
                if (!id || SwordSkillRuntime::LastStrikeForTest() != id) ShowcaseFailed(name + " 검 젬이 발동하지 않음");
                if (g_showcase.triggers != after + 1u) ShowcaseFailed(name + " 함성 강화가 한 번 소모되지 않음");
            });
            struck(name);
        };
        warcryStrike("지옥불 함성 + 교전 + 빠른 공격 II", { "gem.InfernalCry", {} },
            { "gem.Engage", { "sup.RapidAttacks2" } }, false);
        warcryStrike("저주받은 자의 속삭임 + 내장 적출 + 근접 전투 II", { "gem.WhispersOfTheDamned", {} },
            { "gem.Eviscerate", { "sup.CloseCombat2" } }, true);
        expect("내장 적출의 격분 소모", 1.0f, [charges] { return charges(Core::ChargeKind::Frenzy) == 0; });

        crowd(kRing, kCrowdLife, 0.0f);
        light(kPowerSlot, { "gem.Sandblast", {} }, 0);
        script.Title("모래돌풍: 따라오는 원반");
        custom([](RE::PlayerCharacter*) {
            const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            if (stats) PassiveRuntime::GainGlory(*stats, 100.0, CombatHooks::CombatGeneration(),
                stats->slotStats[kPowerSlot].gemInstanceId);
        });
        wait(0.4f);
        shout(kPowerSlot);
        expect("모래돌풍 시작", 2.0f, [] {
            return SwordSkillRuntime::StormSeconds(SaveLoad::GetStateCopy().slots[kPowerSlot].gem.instanceId) > 0;
        });
        wait(2.0f);
        struck("모래돌풍 원반");
        fill(kSpinSlot, FullGemBuild()[kSpinSlot]);
        crowd(kRing, kCrowdLife, 0.0f);
    }

    light(kPowerSlot, { std::string_view(Core::kWarBannerGemId), {} }, kPowerMask);
    const auto glory = [&] {
        custom([](RE::PlayerCharacter*) {
            const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            if (stats) PassiveRuntime::GainGlory(*stats, 100.0, CombatHooks::CombatGeneration());
        });
    };
    script.Title("전쟁 깃발");
    glory();
    wait(0.4f);
    shout(kPowerSlot);
    expect("전쟁 깃발", 2.0f, [] { return SkillBuffRuntime::GetView().bannerSeconds > 0.0; });
    wait(1.4f);
    // 깃발 곁에서 도는 회오리바람
    fill(kSpinSlot, { "gem.Cyclone", {} });
    spin("회오리바람: 보조 없음 (전쟁 깃발 곁)", 2.4f);

    // ---- 회오리바람과 전령. 두 회오리바람의 범위를 견주려고 같은 자리에서 돈다. ----
    fill(kSpinSlot, { "gem.Cyclone", { "sup.ConcentratedArea", "sup.HeavySwing", "sup.Brutality1" } });
    wait(0.6f);
    spin("회오리바람: 범위 집중 + 묵직한 휘두르기", 2.6f);
    fill(kSpinSlot, { "gem.Cyclone", { "sup.MagnifiedArea1", "sup.Poison1", "sup.EnduringImpact1", "sup.FirePenetration1" } });
    wait(0.6f);
    spin("회오리바람: 범위 확대 I + 중독 I", 2.6f);
    fill(kSpinSlot, FullGemBuild()[7]);
    wait(0.6f);
    spin("회오리바람: 보조 다섯", 3.0f);
    static constexpr std::array kHeraldNames{ std::pair{ 4, "회오리바람 + 얼음의 전령" }, std::pair{ 5, "회오리바람 + 재의 전령" }, std::pair{ 6, "회오리바람 + 천둥의 전령" } };
    for (const auto& [slot, name] : kHeraldNames) {
        // 치명적인 전령은 정신력을 20 더 쓰므로 하나만 켜는 장면에서 보인다.
        const auto mask = static_cast<std::uint16_t>(1u << slot);
        light(static_cast<std::uint8_t>(slot), slot == 4 ? GemBuild{ "gem.HeraldOfIce", { "sup.DeadlyHerald", "sup.MagnifiedArea1", "sup.ColdPenetration" } }
            : FullGemBuild()[static_cast<std::size_t>(slot)], mask);
        heralds(name, mask);
    }
    light(kPowerSlot, { "gem.HeraldOfPlague", {} }, kPowerMask);
    heralds("회오리바람 + 역병의 전령", kPowerMask);
    light(4, FullGemBuild()[4], kHeraldMask);
    heralds("회오리바람 + 얼음·재·천둥의 전령", kHeraldMask);

    // ---- 원본 강공격에 끼운 강타 보조. 여진은 확률이라 장면에서는 늘 터지게 한다. ----
    const auto slam = [&](std::string name, std::vector<std::string_view> supports) {
        fill(kSecondPowerSlot, { "attack:MeleeSlam", supports });
        custom([](RE::PlayerCharacter*) {
            SaveLoad::UpdateState([](PersistentState& st) { st.inputAssignments[static_cast<std::size_t>(Core::SkillInputSlot::PowerAttack)] = kSecondPowerSlot; });
            (void)RefreshShowcaseStats();
            NativeAttackRuntime::SetAftershockAlwaysForTest(true);
            NativeAttackRuntime::ResetDiagnosticsForTest();
        });
        heal();
        script.Title(name);
        custom(aim);
        list.push_back({ .kind = K::Hold, .value = 0.6f, .right = true });
        wait(3.6f);
        custom([name](RE::PlayerCharacter*) {
            g_showcase.facing.reset();
            const auto seen = NativeAttackRuntime::GetDiagnosticsForTest();
            LogInfo(std::format("showcase {}: 여진 {}번, 마지막 여진이 맞힌 적 {}명.", name, seen.aftershocks, seen.aftershockTargets));
            if (seen.aftershocks == 0) ShowcaseFailed(std::format("{}: 여진이 터지지 않음", name));
        });
        struck(name);
    };
    fill(kSpinSlot, { "gem.Fireball", {} });  // 사이클론이 칸에 있으면 같은 버튼이 회전으로 나간다
    crowd(kRing, kCrowdLife, 0.0f);
    script.Arm(kShowcaseWarhammer, 0);
    slam("강공격: 여진 I + 전쟁의 주먹 I", { "sup.Aftershock1", "sup.FistOfWar1", "sup.HeavySwing" });
    wait(2.5f);  // 앞 강공격의 마무리 동작 중에 누른 것은 버려진다
    slam("강공격: 여진 II + 포악함 I", { "sup.Aftershock2", "sup.Brutality1", "sup.MagnifiedArea1" });
    custom([](RE::PlayerCharacter*) {
        NativeAttackRuntime::SetAftershockAlwaysForTest(false);
        SaveLoad::UpdateState([](PersistentState& st) { st.inputAssignments[static_cast<std::size_t>(Core::SkillInputSlot::PowerAttack)] = Core::kUnassignedSkillSlot; });
    });
    script.Arm(kIronSwordId, 0);

    // ---- 영혼 공물 ----
    crowd(kCrowd, kCrowdLife, kShowcaseRight);
    light(kPowerSlot, { std::string_view(Core::kSoulOfferingGemId), {} }, 0);
    // 공물이 실제 피해를 올리는지 같은 적이 잃은 생명으로 견준다. 치명타는 빼고 한 발씩 쏜다. 공물은 6초라 두 번째 발은 끝난 뒤에 나간다.
    // 불꽃 정령은 곁의 적을 몸의 불로 계속 태운다. 잃은 생명을 모두 더하지 않고 화염구가 맞은 순간만 견준다.
    const auto measure = [&](bool offered) {
        custom([offered](RE::PlayerCharacter*) {
            auto& show = g_showcase;
            if (!offered) {
                show.plainHit = show.hardestHit;
                show.plainDamage = show.damageAtCast;
                return;
            }
            const double hit = show.hardestHit / std::max(show.plainHit, 0.1f);
            const double planned = show.damageAtCast / std::max(show.plainDamage, 0.1);
            LogInfo(std::format("showcase 영혼 공물: 화염구가 맞은 순간 줄어든 생명 {:.1f} → {:.1f}({:.2f}배), 계산 피해 {:.0f} → {:.0f}({:.2f}배). 쏜 직후 공물 {:.1f}초 남음.",
                show.plainHit, show.hardestHit, hit, show.plainDamage, show.damageAtCast, planned, show.offeringAtCast));
            if (!(show.offeringAtCast > 0.0)) ShowcaseFailed("영혼 공물: 공물이 끝난 뒤에 쏨");
            else if (planned <= 1.0) ShowcaseFailed("영혼 공물: 계산 피해가 늘지 않음");
            else if (std::abs(hit / planned - 1.0) > 0.15) ShowcaseFailed("영혼 공물: 실제로 늘어난 피해가 계산과 다름");
        });
    };
    custom([](RE::PlayerCharacter*) { CombatHooks::SetTestCritOverride(0); });
    cast("화염구: 공물을 바치기 전", { "gem.Fireball", {} }, 2.4f);
    measure(false);
    custom([](RE::PlayerCharacter* p) { SummonForShowcase(p); });
    wait(2.4f);
    // 소환수가 나타나는 자리는 그때그때 다르다. 울타리나 몸 뒤에 가리지 않게 앞쪽 빈 땅에 붙들어 둔다. AI를 끄면 몸이 따라오지 않는다.
    const Act holdMinion = [](RE::PlayerCharacter* p) {
        const auto minions = ShowcaseMinions(p);
        if (minions.empty() || SkillBuffRuntime::GetView().offeringSeconds > 0.0) return;
        minions.front()->SetPosition(ShowcaseSpot(p, 260.0f, -40.0f, 4.0f), true);
        AimPlayerAtPoint(p, SpellsActorCenter(minions.front().get()));
        g_showcase.facing = p->GetAngle();
    };
    wait(1.0f, holdMinion);
    script.Title("영혼 공물");
    custom([](RE::PlayerCharacter* p) {
        if (ShowcaseMinions(p).empty()) ShowcaseFailed("영혼 공물: 바칠 소환수가 없음");
        auto* spell = FormIds::Lookup<RE::SpellItem>(FormIds::kProxyPowers[kPowerSlot]);
        if (auto* equip = RE::ActorEquipManager::GetSingleton(); spell && equip) equip->EquipSpell(p, spell);
    });
    wait(0.5f, holdMinion);
    custom([](RE::PlayerCharacter*) { (void)MeleeProbe::SendButton(RE::UserEvents::GetSingleton()->shout, 1.0f, 0.0f); });
    wait(0.12f, holdMinion);
    custom([](RE::PlayerCharacter*) { (void)MeleeProbe::SendButton(RE::UserEvents::GetSingleton()->shout, 0.0f, 0.12f); });
    expect("영혼 공물", 2.0f, [] { return SkillBuffRuntime::GetView().offeringSeconds > 0.0; }, holdMinion);
    // 꿰인 소환수도 화살을 쏜다. 그 피해가 섞이지 않게 재는 동안 멈춘다.
    custom([](RE::PlayerCharacter* p) {
        g_showcase.facing.reset();
        for (const auto& minion : ShowcaseMinions(p)) minion->EnableAI(false);
    });
    cast("영혼 공물 + 화염구", { "gem.Fireball", {} }, 2.4f);
    measure(true);
    custom([](RE::PlayerCharacter*) { CombatHooks::SetTestCritOverride(0); });
    custom([](RE::PlayerCharacter* p) {
        for (const auto& minion : ShowcaseMinions(p)) minion->KillImmediate();
    });
    // ---- 토템. 젬이 아니라 택티션의 패시브가 주는 능력이다(결정 559). ----
    const bool onlyCombo = g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Combo;
    if (onlyPopular || onlyImpacts || onlySkill || onlyCombo) {
        list.erase(list.begin() + readySize, list.end());
        g_showcase.scenes = readyScenes;
    }
    if (onlyImpacts) {
        // 가까이 세워 맞는 몸과 이펙트가 크게 보이게 한다.
        static constexpr std::array kNear{ std::pair{ 260.0f, 0.0f }, std::pair{ 380.0f, -150.0f }, std::pair{ 380.0f, 160.0f } };
        crowd(kNear, kCrowdLife, kShowcaseRight);
        cast("화염구", { "gem.Fireball", {} }, 2.4f, 2);
        cast("전기불꽃", { "gem.Spark", {} }, 2.6f, 2);
        cast("서리 화살침", { "gem.FrostDarts", {} }, 2.4f, 2);
        cast("구형 번개", { "gem.BallLightning", {} }, 4.6f);
        cast("연쇄 번개", { "gem.Arc", {} }, 1.8f, 2);
        cast("얼음 폭발", { "gem.IceNova", {} }, 3.0f);
        arm(kBowWeapon, kBowAmmo);
        shoot("번개 화살", { "gem.LightningArrow", {} }, 1.8f, 2.4f);
        shoot("독 폭발 화살", { "gem.PoisonBurstArrow", {} }, 1.8f, 3.2f);
        crowd(kRing, kCrowdLife, 0.0f);
        script.Arm(kIronSwordId, 0);
        fill(kSpinSlot, { "gem.Cyclone", {} });
        spin("회오리바람", 2.4f);
        clear();
    }
    if (onlyCombo) {
        // 포효 키 조합(결정 595)과 다음 공격 지정(결정 596). 입력 훅이 받는 것과 같은 길로 버튼을 넣는다.
        constexpr std::uint8_t kBase = kBowRootSlot, kExtra = kSpinSlot;
        const auto key = [](bool left) { const auto* events = RE::UserEvents::GetSingleton(); return left ? events->leftAttack : events->rightAttack; };
        const auto place = [&](Core::SkillInputSlot input, std::uint8_t slot) {
            custom([=](RE::PlayerCharacter*) {
                SaveLoad::UpdateState([=](PersistentState& st) {
                    if (!Core::AssignInput(st.inputAssignments, st.slots, input, slot, {}, g_dataPack).ok) ShowcaseFailed(std::format("칸 {}을 조합에 둘 수 없음", slot + 1));
                });
                (void)RefreshShowcaseStats();
            });
            wait(0.3f);
        };
        // 포효 키를 누른 채 공격 버튼을 눌렀다 떼고, 포효 키를 뗀다. 모두 게임에서 감춰야 한다.
        const auto press = [&](std::string name, std::optional<bool> left) {
            const auto feed = [&, name](bool shoutKey, bool down, float held, bool isLeft) {
                custom([=](RE::PlayerCharacter*) {
                    const auto button = shoutKey ? RE::UserEvents::GetSingleton()->shout : key(isLeft);
                    if (!SkillCombo::FeedForTest(button, down, held)) ShowcaseFailed(std::format("{}: {} 버튼의 {}이 게임에 새어 나감", name, button.c_str(), down ? "누름" : "뗌"));
                });
            };
            feed(true, true, 0.0f, false);
            wait(0.15f);
            if (left) {
                feed(false, true, 0.0f, *left);
                wait(0.1f);
                feed(false, false, 0.1f, *left);
            }
            feed(true, false, 0.3f, false);
            wait(0.4f);
        };
        struct Before { std::uint64_t equipped{}, combo{}; SkillCombo::Counts counts; };
        const auto before = std::make_shared<Before>();
        const auto mark = [&] {
            custom([before](RE::PlayerCharacter*) {
                *before = { ProxySpellRuntime::PowerUseCountForTest(kPowerSlot), ProxySpellRuntime::PowerUseCountForTest(kSecondPowerSlot), SkillCombo::CountsForTest() };
            });
        };
        const auto used = [&](std::string name, std::uint64_t equipped, std::uint64_t combo) {
            custom([=](RE::PlayerCharacter*) {
                const auto a = ProxySpellRuntime::PowerUseCountForTest(kPowerSlot) - before->equipped, b = ProxySpellRuntime::PowerUseCountForTest(kSecondPowerSlot) - before->combo;
                LogInfo(std::format("showcase {}: 장착한 파워 {}번(기대 {}), 조합의 파워 {}번(기대 {}).", name, a, equipped, b, combo));
                if (a != equipped || b != combo) ShowcaseFailed(std::format("{}: 장착한 파워 {}번, 조합의 파워 {}번", name, a, b));
            });
        };
        crowd(kCrowd, kCrowdLife, kShowcaseRight);
        arm(kBowWeapon, kBowAmmo);
        light(kPowerSlot, { "gem.SnipersMark", {} }, 0);
        light(kSecondPowerSlot, { "gem.FreezingMark", {} }, 0);
        custom([](RE::PlayerCharacter* p) {
            if (auto* equip = RE::ActorEquipManager::GetSingleton()) equip->EquipSpell(p, FormIds::Lookup<RE::SpellItem>(FormIds::kProxyPowers[kPowerSlot]));
        });
        wait(0.5f);
        place(Core::SkillInputSlot::ComboLeft, kSecondPowerSlot);
        script.Title("포효 키 + 왼손 공격: 동결의 징표");
        custom(aim);
        mark();
        press("조합", true);
        used("조합", 0, 1);
        expect("동결의 징표", 2.0f, [] {
            const auto first = g_melee.targets.empty() ? RE::NiPointer<RE::Actor>{} : g_melee.targets.front().get();
            return first && SkillBuffRuntime::BeforeFreeze(first->GetFormID()).serial;
        });
        wait(1.0f);
        script.Title("포효 키만: 저격수의 징표");
        custom(aim);
        mark();
        press("단독", std::nullopt);
        used("단독", 1, 0);
        wait(2.0f);

        // 게임의 입력 대기열로도 누른다. 신호를 훅에 바로 넣으면 키를 먼저 가져가는 다른 모드가 있어도 알 수 없다.
        // 누르는 것은 devbench다(merge81의 keys.py가 아래 줄을 보고 보낸다). 숫자는 DirectInput 키 번호이고 마우스는 256을 더한다.
        const auto real = [&](std::string name, std::optional<bool> left) {
            const auto code = [](const RE::BSFixedString& action) -> std::uint32_t {
                const auto* controls = RE::ControlMap::GetSingleton();
                if (const auto mouse = controls->GetMappedKey(action, RE::INPUT_DEVICE::kMouse); mouse <= 2) return 256 + mouse;
                return controls->GetMappedKey(action, RE::INPUT_DEVICE::kKeyboard);
            };
            const auto swinging = std::make_shared<bool>();
            custom([=](RE::PlayerCharacter*) {
                *swinging = false;
                LogInfo(std::format("showcase 실제 키 누르기: {} {}", code(RE::UserEvents::GetSingleton()->shout), left ? code(key(*left)) : 0u));
            });
            wait(3.5f, [swinging](RE::PlayerCharacter* p) { *swinging |= p->AsActorState()->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone; });
            custom([=](RE::PlayerCharacter*) {
                LogInfo(std::format("showcase {}: 실제 키를 누르는 동안 공격 동작 {}.", name, *swinging ? "나감" : "없음"));
                if (*swinging) ShowcaseFailed(std::format("{}: 감춘 버튼이 공격으로도 나감", name));
            });
        };
        wait(6.0f);  // 징표의 재사용 대기
        script.Title("실제 키: 포효 키 + 왼손 공격");
        custom(aim);
        mark();
        real("실제 키 조합", true);
        used("실제 키 조합", 0, 1);
        wait(1.0f);
        script.Title("실제 키: 포효 키만");
        custom(aim);
        mark();
        real("실제 키 단독", std::nullopt);
        used("실제 키 단독", 1, 0);
        wait(2.0f);

        const auto shotBy = [&](std::string name, std::uint8_t slot) {
            custom([=](RE::PlayerCharacter*) {
                const auto by = SkillCombo::CountsForTest().shotSlot;
                LogInfo(std::format("showcase {}: 칸 {}의 스킬로 쏨(기대 {}).", name, by + 1, slot + 1));
                if (by != slot) ShowcaseFailed(std::format("{}: 칸 {}의 스킬로 쏨(기대 {})", name, by + 1, slot + 1));
            });
        };
        fill(kExtra, { "gem.LightningArrow", {} });
        place(Core::SkillInputSlot::ComboRight, kExtra);
        shoot("얼음 화살: 평소", { "gem.IceShot", {} }, 1.8f, 2.4f);
        shotBy("평소", kBase);
        press("다음 발사 지정", false);
        shoot("번개 화살: 지정한 한 발", { "gem.IceShot", {} }, 1.8f, 2.4f);
        shotBy("지정한 한 발", kExtra);
        shoot("얼음 화살: 다시 평소", { "gem.IceShot", {} }, 1.8f, 2.4f);
        shotBy("다시 평소", kBase);
        press("지정", false);
        press("지정을 그만둠", false);
        shoot("얼음 화살: 그만둔 뒤", { "gem.IceShot", {} }, 1.8f, 2.4f);
        shotBy("그만둔 뒤", kBase);

        // 강공격도 한 번만 바뀐다. 같은 공격을 두 칸에 두고 어느 칸이 맡는지 본다.
        fill(kBase, { "attack:MeleeSlam", {} });
        fill(kExtra, { "attack:MeleeSlam", {} });
        place(Core::SkillInputSlot::PowerAttack, kBase);
        place(Core::SkillInputSlot::ComboRight, kExtra);
        crowd(kRing, kCrowdLife, 0.0f);
        script.Arm(kShowcaseWarhammer, 0);
        // during은 휘두르는 도중에 할 일이다.
        const auto swing = [&](std::string name, std::uint8_t slot, std::function<void()> during = {}) {
            heal();
            custom([](RE::PlayerCharacter*) { NativeAttackRuntime::ResetDiagnosticsForTest(); });
            script.Title(name);
            custom(aim);
            list.push_back({ .kind = K::Hold, .value = 0.6f, .right = true });
            if (during) during();
            wait(5.0f);
            custom([=](RE::PlayerCharacter*) {
                g_showcase.facing.reset();
                const auto seen = NativeAttackRuntime::GetDiagnosticsForTest();
                std::string slots;
                for (const int one : seen.hitSlots) slots += std::format(" {}", one + 1);
                const auto by = seen.lastSlot;
                LogInfo(std::format("showcase {}: 칸 {}의 강공격(기대 {}). 타격마다{}.", name, by + 1, slot + 1, slots));
                if (seen.hitSlots.empty() || std::ranges::any_of(seen.hitSlots, [slot](int one) { return one != slot; }))
                    ShowcaseFailed(std::format("{}: 타격마다{}(기대 {})", name, slots, slot + 1));
            });
        };
        swing("강공격: 평소", kBase);
        for (int round = 1; round <= 3; ++round) {
            press("다음 강공격 지정", false);
            swing(std::format("강공격: 지정한 한 번 {}", round), kExtra);
            swing(std::format("강공격: 다시 평소 {}", round), kBase);
        }
        // 휘두르는 도중에 다음 것을 지정해도 지금의 공격은 바뀌지 않는다.
        swing("강공격: 휘두르는 도중에 지정", kBase, [&] { press("도중 지정", false); });
        swing("강공격: 도중에 지정한 것", kExtra);

        // 석궁의 우박은 미리 장전해야 나간다. 다른 탄환을 평소에 쏘아도 조합에 둔 우박을 쏠 수 있어야 한다.
        auto* data = RE::TESDataHandler::GetSingleton();
        const auto* crossbow = data ? data->LookupForm<RE::TESObjectWEAP>(0x801, "Dawnguard.esm") : nullptr;
        const auto* bolt = data ? data->LookupForm<RE::TESAmmo>(0xBB3, "Dawnguard.esm") : nullptr;
        if (crossbow && bolt) {
            crowd(kCrowd, kCrowdLife, kShowcaseRight);
            arm(crossbow->GetFormID(), bolt->GetFormID());
            fill(kExtra, { "gem.HailstormRounds", {} });
            fill(kBase, { "gem.FragmentationRounds", {} });
            place(Core::SkillInputSlot::ComboRight, kExtra);
            wait(4.0f);
            shoot("파편 탄환: 평소", { "gem.FragmentationRounds", {} }, kCrossbowTriggerSec, 3.6f);
            shotBy("석궁 평소", kBase);
            press("다음 발사 지정", false);
            shoot("우박폭풍 탄환: 지정한 한 발", { "gem.FragmentationRounds", {} }, kCrossbowTriggerSec, 5.4f);
            shotBy("석궁의 지정한 한 발", kExtra);
        } else ShowcaseFailed("석궁을 찾지 못함");

        // 지팡이의 주문 피해 증폭(결정 597). 옵션만 다른 같은 지팡이를 들고 화염구의 피해를 견준다.
        const auto staffDamage = std::make_shared<std::array<double, 2>>();
        fill(kSpellSlot, { "gem.Fireball", {} });
        for (const bool amplified : { false, true }) {
            script.Title(amplified ? "주문 피해 99% 증폭 지팡이" : "옵션 없는 지팡이");
            custom([=](RE::PlayerCharacter* p) {
                if (!amplified) WearShowcaseAttributes(p);
                std::vector<RE::FormID> staves;
                for (const auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>())
                    if (weapon && weapon->IsStaff() && weapon->GetPlayable() && weapon->GetFormID() < 0x01000000) staves.push_back(weapon->GetFormID());
                std::vector<Core::Gen1RolledAffix> affixes;
                if (amplified) affixes.push_back({ "affix.MoreSpellDamageOnTwoHandWeapon8", Core::Gen1AffixType::Prefix, { 99.0 } });
                if (!WearShowcaseGear(p, Core::EquipSlot::MainHand, staves, "base.Ashen_Staff", std::nullopt, affixes)) return;
                const auto stats = RefreshShowcaseStats();
                (*staffDamage)[amplified] = stats ? stats->slotStats[kSpellSlot].baseHitDamage.TotalAverage() : 0.0;
                LogInfo(std::format("showcase 지팡이{}: 화염구 피해 {:.1f}.", amplified ? "(주문 피해 99% 증폭)" : "", (*staffDamage)[amplified]));
            });
            wait(1.5f);
        }
        custom([staffDamage](RE::PlayerCharacter*) {
            const auto [plain, more] = *staffDamage;
            if (!(plain > 0.0) || std::abs(more / plain - 1.99) > 0.01) ShowcaseFailed(std::format("지팡이의 증폭: {:.1f} → {:.1f}", plain, more));
        });
        custom([](RE::PlayerCharacter*) { SaveLoad::UpdateState([](PersistentState& st) { st.inputAssignments = Core::MakeEmptyInputAssignments(); }); });
        clear();
        return list;
    }
    std::function<void()> demosDone;
    if (onlySkill) {
        // 젬 하나를 원작과 견줄 때 쓴다. 보조 없이, 아무도 없는 곳에, 한 명에게 여러 발, 여럿에게 옮겨 가며, 조건을 갖춰서.
        static constexpr std::array kLone{ std::pair{ 430.0f, 0.0f } };
        static constexpr std::array kNear{ std::pair{ 150.0f, 0.0f } };
        // 시전 기록을 세어 본다. 화면과 피해만으로는 어느 모델로 나갔는지, 사거리 끝에서 터졌는지 알 수 없다.
        struct ShotTally
        {
            unsigned plain{}, infused{}, burst{}, impacts{}, explosions{}, faded{};
            bool burstHitHost{};  // 폭발이 쏜 것이 처음 부딪힌 적을 다시 맞혔다
        };
        const auto watch = [&custom, gem = g_cfg.showcaseGem](std::function<void(const ShotTally&)> check) {
            custom([gem, check = std::move(check)](RE::PlayerCharacter*) {
                const auto lines = ProjectileRuntime::WatchGen1ForTest(true);
                const auto* entry = FormIds::FindGen1SpellProjectile(gem);
                if (!entry || !check) return;
                const auto value = [](std::string_view line, std::string_view key) {
                    const auto at = line.find(key);
                    if (at == line.npos) return std::string_view{};
                    line.remove_prefix(at + key.size());
                    return line.substr(0, line.find(' '));
                };
                ShotTally tally;
                std::set<std::string_view> bursts, hosts;
                for (const std::string_view line : lines) {
                    if (line.starts_with("launch ")) {
                        const auto form = value(line, " form=");
                        const auto is = [&](RE::FormID id) { return id != 0 && form == std::format("{:06X}", id); };
                        tally.plain += is(entry->projectile);
                        tally.infused += is(entry->infusedProjectile);
                        if (is(entry->burstProjectile)) {
                            tally.burst += line.contains(" gen=0 hops=0 corpses=0 ");  // 지나가며 이어진 것은 새로 쏜 것이 아니다
                            bursts.insert(value(line, " shot="));
                        }
                    } else if (line.starts_with("impact ")) ++tally.impacts;
                    else if (line.starts_with("direct ") && value(line, " dealt=") == "true") {
                        if (!bursts.contains(value(line, " shot="))) hosts.insert(value(line, " target="));
                        else tally.burstHitHost |= hosts.contains(value(line, " target="));
                    } else if (line.starts_with("area ") && value(line, " role=") == std::format("{}", static_cast<unsigned>(Core::DamageSourceRole::OnProjectileImpact))) ++tally.explosions;
                    else if (line.starts_with("end ") && line.contains("reason=range")) ++tally.faded;
                }
                LogInfo(std::format("showcase {}: 보통 {}발, 주입된 것 {}발, 폭발이 쏜 것 {}발. 부딪힘 {}번, 폭발 {}번, 사거리 끝 {}번. 폭발이 쏜 것이 맞은 적을 다시 맞힘: {}.",
                    gem, tally.plain, tally.infused, tally.burst, tally.impacts, tally.explosions, tally.faded, tally.burstHitHost));
                check(tally);
            });
        };
        const auto& gem = g_cfg.showcaseGem;
        // 녹화는 첫 제목이 로그에 찍힌 뒤에 시작한다. 첫 시전이 빠지지 않게 기다린다.
        script.Title("준비");
        wait(3.0f);
        watch({});
        cast("보조 없음", { gem, {} }, 3.0f, 2);
        cast("짧게 누름", { gem, {} }, 3.0f, 2, kSpellSlot, 0.0f);
        // 누르고 있는 동안 시전 시간마다 한 발씩 나가야 한다. 처음 시전 몇 번이 시작되는지를 센다.
        const auto count = [&custom](std::string name, float held, int hands) {
            custom([name, held, hands](RE::PlayerCharacter*) {
                // 두 손이 따로 쏘면 손마다 느려진다(결정 594).
                const double each = ProxySpellRuntime::EffectiveCastIntervalSec(kSpellSlot) / (hands == 2 ? Core::kBothHandsSpeed : 1.0);
                const auto shots = static_cast<double>(ProxySpellRuntime::HandCastCount() - g_showcase.casts);
                const double low = std::ceil(held / each - 0.1) * hands, high = (std::floor(held / each + 0.1) + 1.0) * hands;
                LogInfo(std::format("showcase {}: {:.1f}초 동안 {:.2f}초 간격으로 {:.0f}번(기대 {:.0f}~{:.0f}).", name, held, each, shots, low, high));
                if (shots < low || shots > high) ShowcaseFailed(std::format("{}: {:.1f}초 동안 {:.0f}번 나감(기대 {:.0f}~{:.0f})", name, held, shots, low, high));
            });
        };
        constexpr float kLongHold = 6.0f;
        cast("누르고 있기", { gem, {} }, 3.0f, 1, kSpellSlot, kLongHold);
        count("누르고 있기", kLongHold, 1);
        // 다른 칸의 주문을 들면 손마다 따로 쏘고, 같은 칸의 주문을 들면 이중 시전 퍽이 모아 한 번에 쏘게 한다.
        constexpr std::uint8_t kOtherSlot = kSpellSlot + 1;
        const auto dualPerk = [] { return RE::TESForm::LookupByID<RE::BGSPerk>(0x0153CF); };  // DestructionDualCasting
        const auto addedPerk = std::make_shared<bool>();
        custom([addedPerk, dualPerk](RE::PlayerCharacter* p) {
            *addedPerk = !p->HasPerk(dualPerk());
            if (*addedPerk) p->AddPerk(dualPerk());
        });
        fill(kOtherSlot, { gem, {} });
        using SpellOf = std::function<RE::SpellItem*()>;
        const auto proxy = [](std::uint8_t slot) -> SpellOf { return [slot] { return FormIds::Lookup<RE::SpellItem>(FormIds::kProxySpells[slot]); }; };
        // 왼손은 leftLate초 늦게 누른다. 엔진이 왼손의 시전을 준비까지 마쳤는지와 모아 쏜 횟수를 함께 남긴다.
        struct Pair
        {
            Clock::time_point started{};
            std::uint64_t dual{};
            bool down{}, engineLeft{};
        };
        const auto pair = [&](std::string name, SpellOf left, float leftLate, int hands, std::function<void(const Pair&)> check, float hold = 3.5f) {
            heal();
            custom([left](RE::PlayerCharacter* p) {
                RE::ActorEquipManager::GetSingleton()->EquipSpell(p, left(), RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x013F43));
            });
            wait(1.5f);
            script.Title(name);
            wait(0.5f);
            const auto now = std::make_shared<Pair>();
            custom([aim, now](RE::PlayerCharacter* p) {
                aim(p);
                g_showcase.casts = ProxySpellRuntime::HandCastCount();
                *now = { .started = Clock::now(), .dual = ProxySpellRuntime::DualCastCountForTest() };
            });
            list.push_back({ .kind = K::Hold, .value = hold, .right = true, .run = [now, leftLate](RE::PlayerCharacter* p) {
                const float since = std::chrono::duration<float>(Clock::now() - now->started).count() - leftLate;
                if (since < 0.0f) return;
                // 누름은 누른 시간이 0인 신호로 시작한다.
                MeleeProbe::SendAttackButton(false, 1.0f, std::exchange(now->down, true) ? since : 0.0f);
                using State = RE::MagicCaster::State;
                const auto* caster = p->GetMagicCaster(RE::MagicSystem::CastingSource::kLeftHand);
                // 모아서 놓는 주문은 kReady, 누르는 동안 나가는 주문은 kCasting에 머문다.
                now->engineLeft |= caster && (caster->state == State::kReady || caster->state == State::kCasting);
            } });
            custom([hold](RE::PlayerCharacter*) { MeleeProbe::SendAttackButton(false, 0.0f, hold); });
            wait(3.0f);
            if (hands > 0) count(name, hold, hands);  // 두 손의 주문이 같을 때만 센다
            custom([now, name, check](RE::PlayerCharacter*) {
                // 놓은 뒤에 나가는 마지막 발까지 센다.
                now->dual = ProxySpellRuntime::DualCastCountForTest() - now->dual;
                LogInfo(std::format("showcase {}: 모아 쏜 것 {}번, 엔진의 왼손 시전 {}.", name, now->dual, now->engineLeft));
                check(*now);
            });
        };
        const auto separate = [](const Pair& p) { if (p.dual) ShowcaseFailed(std::format("손마다 쏠 것을 {}번 모아 쏨", p.dual)); };
        const auto joined = [](const Pair& p) {
            if (const auto all = ProxySpellRuntime::HandCastCount() - g_showcase.casts; p.dual != all) ShowcaseFailed(std::format("{}번 가운데 {}번만 모아 쏨", all, p.dual));
        };
        pair("두 손에 하나씩", proxy(kOtherSlot), 0.0f, 2, separate);
        pair("두 손에 하나씩(왼손을 늦게)", proxy(kOtherSlot), 0.15f, 2, separate);
        pair("두 손을 모아", proxy(kSpellSlot), 0.0f, 1, joined);
        pair("두 손을 모아(왼손을 늦게)", proxy(kSpellSlot), 0.15f, 1, joined);
        // 모아서 준비하다가 한 손의 주문을 바꾸면 쏘지 않는다. 쏘기 전에 버튼을 놓고 왼손만 바꾼다.
        custom([left = proxy(kSpellSlot)](RE::PlayerCharacter* p) {
            RE::ActorEquipManager::GetSingleton()->EquipSpell(p, left(), RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x013F43));
        });
        wait(1.5f);
        script.Title("두 손을 모으다가 왼손 주문을 바꿈");
        custom([aim](RE::PlayerCharacter* p) {
            aim(p);
            g_showcase.casts = ProxySpellRuntime::HandCastCount();
        });
        list.push_back({ .kind = K::Hold, .value = 0.15f, .right = true, .run = [down = false](RE::PlayerCharacter*) mutable {
            MeleeProbe::SendAttackButton(false, 1.0f, std::exchange(down, true) ? 0.1f : 0.0f);
        } });
        custom([other = proxy(kOtherSlot)](RE::PlayerCharacter* p) {
            MeleeProbe::SendAttackButton(false, 0.0f, 0.15f);
            RE::ActorEquipManager::GetSingleton()->EquipSpell(p, other(), RE::TESForm::LookupByID<RE::BGSEquipSlot>(0x013F43));
        });
        wait(3.0f);
        custom([](RE::PlayerCharacter*) {
            const auto shots = ProxySpellRuntime::HandCastCount() - g_showcase.casts;
            LogInfo(std::format("showcase 두 손을 모으다가 왼손 주문을 바꿈: {}번 나감(기대 0).", shots));
            if (shots) ShowcaseFailed(std::format("왼손 주문을 바꿨는데 {}번 나감", shots));
        });
        // 재사용 대기 중인 왼손은 버튼을 뗄 때까지 다시 나가지 않고, 오른손을 늦추지 않는다.
        if (hasPopularGems) {
            fill(kOtherSlot, { "gem.FrostWall", {} });
            // 왼손 칸은 방금 젬을 바꿔 전의 횟수를 모른다. 오른손 칸을 세고 나머지를 왼손으로 본다.
            const auto before = std::make_shared<std::uint64_t>();
            const auto rightCasts = [] { return ProxySpellRuntime::HandCastsForTest(kSpellSlot, SaveLoad::GetStateCopy().slots[kSpellSlot].gem.instanceId); };
            custom([before, rightCasts](RE::PlayerCharacter*) { *before = rightCasts(); });
            pair("왼손은 재사용 대기", proxy(kOtherSlot), 0.0f, 0, [before, rightCasts](const Pair&) {
                const auto other = rightCasts() - *before, wall = ProxySpellRuntime::HandCastCount() - g_showcase.casts - other;
                const auto least = static_cast<std::uint64_t>(kLongHold / ProxySpellRuntime::EffectiveCastIntervalSec(kSpellSlot) + 0.01);
                LogInfo(std::format("showcase 왼손은 재사용 대기: 서리 방벽 {}번(기대 1), 오른손 {}번(기대 {} 이상).", wall, other, least));
                if (wall != 1 || other < least) ShowcaseFailed(std::format("재사용 대기 중인 왼손: 방벽 {}번, 오른손 {}번", wall, other));
            }, kLongHold);
            fill(kOtherSlot, { gem, {} });
        }
        // 우리 주문을 쓰는 동안에도 왼손의 스카이림 원본 주문은 엔진이 시전해야 한다.
        constexpr RE::FormID kFlames = 0x012FCD;
        pair("왼손은 원본 주문", [] { return RE::TESForm::LookupByID<RE::SpellItem>(kFlames); }, 0.5f, 1, [](const Pair& p) {
            if (!p.engineLeft) ShowcaseFailed("우리 주문을 쓰는 동안 왼손의 원본 주문이 나가지 않음");
        });
        custom([](RE::PlayerCharacter* p) { p->DeselectSpell(RE::TESForm::LookupByID<RE::SpellItem>(kFlames)); });
        // 다음 장면이 오른손에 다시 든다.
        custom([addedPerk, dualPerk](RE::PlayerCharacter* p) {
            if (*addedPerk) p->RemovePerk(dualPerk());
            p->DeselectSpell(FormIds::Lookup<RE::SpellItem>(FormIds::kProxySpells[kSpellSlot]));
            SaveLoad::UpdateState([](PersistentState& st) { st.slots[kOtherSlot] = Core::SkillSlot{ .slotIndex = kOtherSlot }; });
            (void)RefreshShowcaseStats();
            ProxySpellRuntime::SyncProxySpellsFromState();
        });
        script.View(true);
        cast("1인칭", { gem, {} }, 3.0f, 2);
        cast("1인칭에서 짧게 누름", { gem, {} }, 3.0f, 1, kSpellSlot, 0.0f);
        script.View(false);
        // 밤에는 폭발이 주변을 비추는지 보인다.
        script.hour = 23.0f;
        custom([](RE::PlayerCharacter*) {
            if (auto* calendar = RE::Calendar::GetSingleton(); calendar && calendar->gameHour) calendar->gameHour->value = 23.0f;
        });
        wait(3.0f);
        cast("밤", { gem, {} }, 3.0f, 2);
        script.hour = kNoon;
        // 날아가는 주문만 갈래와 사거리 끝, 한 묶음의 타격 수를 본다.
        if (FormIds::FindGen1SpellProjectile(gem)) {
            cast("갈래", { gem, { "sup.Fork" } }, 3.2f);
            cast("연쇄 I", { gem, { "sup.Chain1" } }, 3.2f);
            cast("다중 사격 II", { gem, { "sup.Multishot2" } }, 3.2f);
            watch([gem](const ShotTally& t) {
                if (t.infused > 0) ShowcaseFailed(std::format("{}: 주입이 없는데 주입된 모습으로 나간 것 {}발", gem, t.infused));
            });
            clear();
            cast("아무도 없는 곳", { gem, {} }, 4.0f);
            watch([gem](const ShotTally& t) {
                if (t.explosions > t.impacts) ShowcaseFailed(std::format("{}: 부딪힌 것 {}번에 폭발 {}번", gem, t.impacts, t.explosions));
            });
            crowd(kLone, kCrowdLife, kShowcaseRight);
            cast("한 명", { gem, {} }, 3.0f);
            // 옆으로 퍼지기 전에 여러 발이 한 몸에 부딪히도록 가까이 세운다.
            crowd(kNear, kCrowdLife, kShowcaseRight);
            // 시험 표적을 정하면 시전 연출을 그리지 않으므로 수를 세는 장면은 따로 둔다.
            custom([](RE::PlayerCharacter*) {
                const auto target = g_melee.targets.empty() ? RE::NiPointer<RE::Actor>{} : g_melee.targets.front().get();
                ProjectileRuntime::SetHitTargetForTest(target ? target->GetFormID() : 0);
            });
            cast("한 명에게 다중 사격 II(수를 셈)", { gem, { "sup.Multishot2" } }, 3.2f);
            custom([gem](RE::PlayerCharacter*) {
                const auto result = ProjectileRuntime::GetHitForTest();
                ProjectileRuntime::SetHitTargetForTest(0);
                const auto count = [&](Core::DamageSourceRole role) { const auto* row = result.FindGen1(gem, role); return row ? row->targetHits : 0u; };
                const auto direct = count(Core::DamageSourceRole::Primary);
                LogInfo(std::format("showcase {}: 시전 {}번에 {}발. 그 적에게 부딪힌 것 {}발, 몸으로 맞은 것 {}번, 폭발에 맞은 것 {}번. 아무것도 맞히지 못하고 끝난 것 {}발.", gem, result.gen1Casts,
                    result.launched, result.targetImpacts, direct, count(Core::DamageSourceRole::OnProjectileImpact), result.gen1Expired));
                const auto* entry = FormIds::FindGen1SpellProjectile(gem);
                if (entry && entry->oneHitPerVolley && (direct != result.gen1Casts || result.targetImpacts <= direct))
                    ShowcaseFailed(std::format("{}: 시전 {}번에 그 적에게 부딪힌 것 {}발, 몸으로 맞은 것 {}번", gem, result.gen1Casts, result.targetImpacts, direct));
            });
        }
        crowd(kCrowd, kCrowdLife, kShowcaseRight);
        watch({});
        demosDone = [watch, gem] {
            watch([gem](const ShotTally& t) {
                const auto* entry = FormIds::FindGen1SpellProjectile(gem);
                if (!entry->burstProjectile) return;
                constexpr unsigned kRing = 12;  // 주입 하나가 쏘는 수
                if (t.infused == 0 || t.burst == 0 || t.burst % kRing != 0 || !t.burstHitHost)
                    ShowcaseFailed(std::format("{}: 주입된 것 {}발, 폭발이 쏜 것 {}발, 맞은 적을 다시 맞힘 {}", gem, t.infused, t.burst, t.burstHitHost));
            });
        };
    }
    if (hasPopularGems) {
#include "AutoTestPopularGems.inl"
    }
    if (demosDone) demosDone();
    if (onlyPopular || onlyImpacts || onlySkill) return list;

    const auto learnTotems = [&](std::vector<std::uint32_t> nodes) {
        custom([nodes](RE::PlayerCharacter*) {
            bool chosen = false;
            SaveLoad::UpdateState([&](PersistentState& st) {
                const auto* tactician = g_treeData ? g_treeData->FindAscendancy("asc.Tactician") : nullptr;
                if (!tactician) return;
                st.tree = {};
                st.tree.ascendancyMilestonesBitmask = 15;
                chosen = Core::PassiveTree::SelectClass(*g_treeData, st.tree, tactician->classId).ok &&
                    Core::PassiveTree::SelectAscendancy(*g_treeData, st.tree, "asc.Tactician", {}).ok;
                st.tree.allocatedNodes.insert(st.tree.allocatedNodes.end(), nodes.begin(), nodes.end());
            });
            const auto stats = RefreshShowcaseStats();
            if (!chosen || !stats || !TotemRuntime::Available(*stats)) ShowcaseFailed("토템: 택티션의 능력을 얻지 못함");
        });
        wait(1.0f);
    };
    const auto placeTotem = [&](float forward, float side, std::uint32_t expected) {
        custom([=](RE::PlayerCharacter* p) {
            AimPlayerAtPoint(p, ShowcaseSpot(p, forward, side));
            g_showcase.facing = p->GetAngle();
        });
        wait(0.3f);
        usePower("토템 설치", [] { return TotemWorld::Power(); });
        expect(std::format("토템 {}기 설치", expected), 3.0f, [=] {
            const auto totems = TotemRuntime::Save().state;
            return totems.count == expected && std::ranges::all_of(std::span(totems.entries).first(totems.count), [](const auto& e) { return e.Alive(); });
        });
        custom([](RE::PlayerCharacter*) { g_showcase.facing.reset(); });
    };
    crowd(kCrowd, kCrowdLife, kShowcaseRight);
    script.Arm(kIronSwordId, 0);
    fill(kPowerSlot, FullGemBuild()[1]);
    learnTotems({ 12054 });
    script.Title("토템: 포격 쇠뇌가 저절로 쏘기");
    placeTotem(230.0f, 40.0f, 1);
    wait(5.0f);
    struck("토템의 자동 사격");
    expect("8초 뒤 토템이 사라짐", 8.0f, [] { return TotemRuntime::Save().state.count == 0; });
    learnTotems({ 12054, 37523 });
    arm(kBowWeapon, kBowAmmo);
    heal();
    script.Title("토템: 쇠뇌 두 기가 내 사격에 맞춰 쏘기");
    placeTotem(230.0f, -170.0f, 2 - 1);
    placeTotem(230.0f, 190.0f, 2);
    shoot("토템 둘 + 번개 화살", { "gem.LightningArrow", {} }, 1.0f, 1.6f);
    // 싸우는 적이 포대를 겨누고 때리는지 본다.
    learnTotems({ 12054 });
    list.push_back({ .kind = K::Wait, .value = 9.0f, .until = [] { return TotemRuntime::Save().state.count == 0; } });
    // 싸우고 난 바닥에는 무기와 화살이 흩어져 있다. 그 위에도 설치되는지 본다. 가운데 투구는 높이가 있어 바닥 검사에 걸린다.
    custom([](RE::PlayerCharacter* p) {
        constexpr std::array<std::pair<float, float>, 6> kSpots{ { { 0.0f, 0.0f }, { 30.0f, 10.0f }, { -25.0f, 20.0f }, { 10.0f, -35.0f }, { -30.0f, -20.0f }, { 35.0f, -25.0f } } };
        for (std::size_t i = 0; i < kSpots.size(); ++i) {
            auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(i == 0 ? kIronHelmetId : i % 2 ? kBowAmmo : kIronSwordId);
            const auto item = base ? p->PlaceObjectAtMe(base, false) : nullptr;
            if (!item) continue;
            item->SetPosition(ShowcaseSpot(p, 230.0f + kSpots[i].first, 40.0f + kSpots[i].second, 14.0f));
            g_showcase.litter.push_back(item->GetHandle());
        }
        if (g_showcase.litter.size() != kSpots.size()) ShowcaseFailed("토템: 바닥에 물건을 흩어 놓지 못함");
    });
    wait(2.0f);
    custom([](RE::PlayerCharacter* p) {
        RE::NiPoint3 ground{};
        if (!ProjectileRuntime::FindTotemGround(ShowcaseSpot(p, 230.0f, 40.0f, 120.0f), { 0, 0, -1 }, 800.0f, ground)) return ShowcaseFailed("토템: 흩어 놓은 물건 아래의 땅을 찾지 못함");
        const auto before = ProjectileRuntime::TotemGroundProblem(p, ground, 0, false);
        const auto now = ProjectileRuntime::TotemGroundProblem(p, ground, 0);
        LogInfo(std::format("showcase 토템 자리의 떨어진 물건: 막힌 것으로 보면 '{}', 지나치면 '{}'.", before.empty() ? "설치됨" : before, now.empty() ? "설치됨" : now));
    });
    // 적은 플레이어와 포대 가운데 하나를 스스로 고르고, 멀리서는 한참 간을 보다가 포대의 수명 8초를 넘긴다.
    // 포대 바로 앞에 세워 싸움을 붙이고, 그래도 때리지 않으면 새 적으로 다시 해 본다.
    static constexpr std::array kTotemFoe{ std::pair{ 350.0f, 40.0f } };
    custom([](RE::PlayerCharacter*) { g_showcase.totemStruck = false; });
    constexpr int kTotemFights = 3;
    for (int fight = 1; fight <= kTotemFights; ++fight) {
        const auto from = list.size();
        crowd(kTotemFoe, kCrowdLife, kShowcaseRight);
        if (fight == 1) script.Title("토템: 적의 표적이 되기");  // 건너뛸 수 있는 재시도는 장면으로 세지 않는다
        placeTotem(230.0f, 40.0f, 1);
        custom([](RE::PlayerCharacter*) {
            g_showcase.godModeBefore = RE::PlayerCharacter::IsGodMode();
            SetPlayerGodModeFlag(true);
            const auto foe = g_melee.targets.empty() ? nullptr : g_melee.targets.front().get();
            const auto turret = TotemWorld::Rebind(TotemRuntime::Save().refs[0]);
            if (!foe || !turret) return ShowcaseFailed("토템: 싸움을 붙일 적이나 포대가 없음");
            g_showcase.fighter = foe->GetHandle();
            HoldShowcaseFoe(*foe, false);
            foe->StopCombat();
            foe->EnableAI(true);
            foe->StartCombat(turret.get());
        });
        list.push_back({ .kind = K::Wait, .value = 7.0f, .until = [] {
            const auto totems = TotemRuntime::Save().state;
            return g_showcase.totemStruck |= std::ranges::any_of(std::span(totems.entries).first(totems.count), [](const auto& e) { return e.life < e.maxLife; });
        } });
        custom([fight](RE::PlayerCharacter* p) {
            const auto foe = g_showcase.fighter.get();
            const auto prey = foe ? foe->GetActorRuntimeData().currentCombatTarget.get() : nullptr;
            LogInfo(std::format("showcase 토템 표적 {}번째: 적이 노리는 것은 {}, 포대를 때림 {}.", fight,
                !prey ? "없음" : prey.get() == p ? "플레이어" : TotemWorld::IsTotem(prey.get()) ? "포대" : "다른 액터", g_showcase.totemStruck));
            if (const auto before = std::exchange(g_showcase.godModeBefore, std::nullopt)) SetPlayerGodModeFlag(*before);
            g_showcase.fighter = {};
        });
        if (fight == 1) continue;
        for (auto i = from; i < list.size(); ++i)
            list[i].skipIf = [inner = std::move(list[i].skipIf)] { return g_showcase.totemStruck || (inner && inner()); };
    }
    custom([](RE::PlayerCharacter*) {
        if (!g_showcase.totemStruck) ShowcaseFailed("토템: 적이 포대를 때리지 않음");
        SaveLoad::UpdateState([](PersistentState& st) { st.tree = {}; });
        (void)RefreshShowcaseStats();
        for (const auto& handle : g_showcase.litter)
            if (const auto item = handle.get()) item->Disable();
    });
    clear();

    custom([](RE::PlayerCharacter*) {
        for (const auto& handle : std::exchange(g_showcase.litter, {}))
            if (const auto item = handle.get()) item->SetDelete(true);
        std::string missing;
        for (const auto& key : Core::GemForms::kKnownContent) {
            const auto* gem = g_dataPack ? g_dataPack->FindGem(std::string(key.contentId), 1) : nullptr;
            if (gem && Core::GemForms::ActiveForm(1, key.contentId) && !g_shownGems.contains(key.contentId)) missing += std::format(" {}", key.contentId);
        }
        LogInfo(std::format("showcase 장면에서 끼운 스킬 젬 {}종, 보조 젬 {}종. 빠진 것:{}.", std::ranges::count_if(g_shownGems, [](const auto& id) { return id.starts_with("gem."); }),
            std::ranges::count_if(g_shownGems, [](const auto& id) { return id.starts_with("sup."); }), missing.empty() ? " 없음" : missing));
        if (!missing.empty()) ShowcaseFailed("장면에서 끼우지 않은 젬이 있음");
    });

    clear();

    custom([](RE::PlayerCharacter*) {
        for (std::uint8_t slot = 0; slot < FullGemBuild().size(); ++slot) FillGemSlot(slot, FullGemBuild()[slot]);
        SaveLoad::UpdateState([](PersistentState& st) { st.activeAuraMask = kHeraldMask; });
        if (!RefreshShowcaseStats()) ShowcaseFailed("능력치를 계산하지 못함");
    });
    wait(1.0f);
    script.Title("스킬 화면: 아홉 칸과 보조 젬");
    custom([](RE::PlayerCharacter*) {
        g_showcase.panelUntil = Clock::now() + std::chrono::seconds(kGemPanelSec);
        g_showcase.panelScript = kGemPanelScript;
        g_showcase.panelScriptAt = Clock::now() + std::chrono::seconds(3);
        if (!UiBridge::TryOpenPanelOnMainThread("skills")) ShowcaseFailed("스킬 패널을 열지 못함");
    });
    wait(1.5f);
    custom([](RE::PlayerCharacter*) {
        const auto& before = FullGemBuild()[kSpellSlot].supports;
        std::string supports;
        std::size_t kept = 0, added = 0;
        for (const auto& child : SaveLoad::GetStateCopy().slots[kSpellSlot].gem.socketedGems) {
            supports += " " + child.gemId;
            ++(std::ranges::contains(before, std::string_view(child.gemId)) ? kept : added);
        }
        LogInfo(std::format("showcase 화면에서 바꾼 화염구의 보조:{}.", supports));
        if (supports.find("sup.RapidCasting2") != std::string::npos || supports.find("sup.Fork") != std::string::npos)
            ShowcaseFailed("화면에서 뺀 보조가 그대로 있음");
        if (kept != before.size() - 2 || added != 2) ShowcaseFailed("화면에서 고른 보조 두 개가 끼워지지 않음");
    });

    // ---- 저장과 불러오기. 불러온 뒤에도 같은 토템 하나가 남은 시간만큼 이어져야 한다. ----
    // 해골 마법사의 몸도 저장에 섞여 들어간다. 불러온 뒤에는 옛 몸이 치워지고 하나만 서 있어야 한다.
    const auto mageBodies = [] {
        int count = 0;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (auto* tes = RE::TES::GetSingleton(); tes && player)
            tes->ForEachReferenceInRange(player, 6000.0f, [&](RE::TESObjectREFR* ref) {
                const auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
                if (TotemWorld::IsCompanion(actor) && !actor->IsDisabled() && !actor->IsDeleted()) ++count;
                return RE::BSContainer::ForEachResult::kContinue;
            });
        return count;
    };
    learnTotems({ 12054 });
    script.Title("토템과 해골 마법사: 저장하고 불러온 뒤");
    light(kPowerSlot, { "gem.SkeletalStormMage", {} }, static_cast<std::uint16_t>(1u << kPowerSlot));
    expect("저장할 해골 마법사", 4.0f, [mageBodies] { return RetinueRuntime::ViewForTest().mages == 1 && mageBodies() == 1; });
    placeTotem(230.0f, 40.0f, 1);
    custom([](RE::PlayerCharacter* p) {
        g_showcase.totemLeft = TotemRuntime::Save().state.entries[0].remaining;
        BlockSessionManualSaves(*p);  // 시험의 저장 요청은 다른 저장을 막아 둔 때만 받는다
        g_showcase.totemSaved = false;
        if (!RequestSessionSave(g_newGame.outSlot, /*requireVacant=*/true)) ShowcaseFailed("토템: 시험 슬롯 저장 요청이 거절됨");
    });
    expect("토템을 둔 채 저장", 10.0f, [] { return g_showcase.totemSaved = SessionSaveWritten(); });
    // 저장이 끝나지 않았으면 예전 파일을 불러와 통과로 읽지 않게 뒤를 건너뛴다.
    custom([](RE::PlayerCharacter*) {
        std::string reason;
        if (!g_showcase.totemSaved) ShowcaseFailed("토템: 저장이 안 돼 불러오기를 확인하지 못함");
        else if (!RequestLoadSave(g_newGame.outSlot, &reason)) ShowcaseFailed(std::format("토템: 불러오기 요청이 거절됨: {}", reason));
    });
    expect("저장한 것을 불러오기", 60.0f, [] {
        std::scoped_lock lock(g_msgMutex);
        return !g_showcase.totemSaved || (g_postLoadSignaled && g_postLoadSucceeded);
    });
    wait(1.5f);
    custom([](RE::PlayerCharacter*) {
        if (!g_showcase.totemSaved) return;
        const auto totems = TotemRuntime::Save().state;
        int standing = 0;
        if (const auto* lists = RE::ProcessLists::GetSingleton())
            for (const auto& handle : lists->highActorHandles)
                if (const auto actor = handle.get(); actor && TotemRuntime::IsTotem(actor.get()) && !TotemWorld::IsCompanion(actor.get()) && !actor->IsDisabled() && !actor->IsDeleted()) ++standing;
        const double left = totems.count ? totems.entries[0].remaining : 0.0;
        LogInfo(std::format("showcase 토템 저장과 불러오기: 기록 {}기, 서 있는 포대 {}기, 남은 시간 {:.1f} → {:.1f}초.", totems.count, standing, g_showcase.totemLeft, left));
        if (totems.count != 1 || standing != 1 || !(left > 0.0) || left > g_showcase.totemLeft) ShowcaseFailed("토템이 저장과 불러오기 뒤에 이어지지 않음");
    });
    expect("불러온 토템이 제시간에 사라짐", 10.0f, [] { return TotemRuntime::Save().state.count == 0; });
    // 옛 몸을 끄고 지우는 데 몇 초가 걸린다. 토템이 사라질 때까지 기다린 뒤에 센다.
    custom([mageBodies](RE::PlayerCharacter*) {
        if (!g_showcase.totemSaved) return;
        const auto mages = RetinueRuntime::ViewForTest().mages;
        const auto bodies = mageBodies();
        LogInfo(std::format("showcase 해골 마법사 저장과 불러오기: 기록 {}기, 서 있는 몸 {}기.", mages, bodies));
        if (mages != 1 || bodies != 1) ShowcaseFailed("해골 마법사의 몸이 저장과 불러오기 뒤에 하나가 아님");
    });
    return list;
}
