// 젬 장면(-Only showcase -Scenes gems). 아홉 칸과 보조 소켓을 가득 채운 상태에서 스킬 화면으로 젬을 바꿔 끼우고,
// 같은 스킬이 보조에 따라 어떻게 달라지는지 실제 시전과 발사로 보인다(결정 557). 저장하지 않는다.
struct GemBuild
{
    std::string_view gem;
    std::vector<std::string_view> supports;
};

constexpr std::uint8_t kBuildGemLevel = 14;
constexpr std::uint8_t kBuildSockets = 5;  // 쥬얼러 오브로 늘릴 수 있는 가장 많은 수(결정 270)
constexpr std::uint8_t kSpellSlot = 0;
constexpr std::uint8_t kSpinSlot = 7;
constexpr float kCrowdLife = 40000.0f;
constexpr float kFaintLife = 8.0f;  // 쇠검의 회전 한두 번에 죽고, 넘친 피해가 재의 전령의 조건(최대 생명의 20%)을 채운다

// 칸 번호 순서. 정신력 100 안에서 전령 셋을 함께 켠다.
const std::array<GemBuild, Core::kSkillSlotCount>& FullGemBuild()
{
    static const std::array<GemBuild, Core::kSkillSlotCount> build{ {
        { "gem.Fireball", { "sup.Multishot2", "sup.Fork", "sup.MagnifiedArea1", "sup.ControlledDestruction", "sup.RapidCasting2" } },
        { "gem.Spark", { "sup.Multishot2", "sup.Pierce2", "sup.LightningPenetration", "sup.PinpointCritical", "sup.RapidCasting2" } },
        { "gem.Arc", { "sup.Chain1", "sup.Unleash", "sup.LightningPenetration", "sup.ControlledDestruction", "sup.RapidCasting1" } },
        { "gem.IceNova", { "sup.SpellEcho", "sup.MagnifiedArea1", "sup.ColdPenetration", "sup.ControlledDestruction", "sup.RapidCasting1" } },
        { "gem.HeraldOfIce", { "sup.MagnifiedArea1", "sup.ColdPenetration", "sup.PinpointCritical", "sup.EnduringImpact1", "sup.Poison1" } },
        { "gem.HeraldOfAsh", { "sup.MagnifiedArea1", "sup.FirePenetration1", "sup.PinpointCritical", "sup.EnduringImpact1", "sup.Poison1" } },
        { "gem.HeraldOfThunder", { "sup.MagnifiedArea1", "sup.LightningPenetration", "sup.PinpointCritical", "sup.EnduringImpact1", "sup.Poison1" } },
        { "gem.Cyclone", { "sup.MagnifiedArea1", "sup.Brutality1", "sup.HeavySwing", "sup.PinpointCritical", "sup.EnduringImpact2" } },
        { "gem.LightningArrow", { "sup.Multishot2", "sup.Chain1", "sup.MagnifiedArea1", "sup.LightningPenetration", "sup.PinpointCritical" } },
    } };
    return build;
}
constexpr std::uint16_t kHeraldMask = (1u << 4) | (1u << 5) | (1u << 6);

// 칸을 젬과 보조로 채운다. 플레이어가 끼울 수 없는 조합이면 실패로 적는다.
void FillGemSlot(std::uint8_t slot, const GemBuild& build)
{
    SaveLoad::UpdateState([&](PersistentState& st) {
        Core::SkillSlot filled{ .slotIndex = slot, .occupied = true, .gem = Core::GemInstance{ .instanceId = st.nextGemInstanceId++,
            .gemId = std::string(build.gem), .level = kBuildGemLevel, .socketCount = kBuildSockets } };
        for (const auto support : build.supports) {
            const auto check = g_dataPack ? Core::GemTransaction::EvaluateSupportForSlot(filled, support, *g_dataPack, 1, true) : Core::SupportSlotCheck{};
            if (!check.ok) {
                ShowcaseFailed(std::format("{}에 {}를 끼울 수 없음: {}", build.gem, support, check.reason));
                continue;
            }
            filled.gem.socketedGems.push_back({ .instanceId = st.nextGemInstanceId++, .gemId = std::string(support), .level = 1 });
        }
        st.slots[slot] = std::move(filled);
        if (slot == kBowRootSlot) st.inputAssignments[static_cast<std::size_t>(Core::SkillInputSlot::BowRelease)] = slot;
    });
}

// 새 게임 직후 몇 분은 다른 모드의 설치 알림이 오른쪽 위에 밀려 나온다. 남에게 보일 녹화이므로 가린다. 장면 제목은 기록에 남는다.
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

// 시전 자세를 기록한다. 무기 상태는 꺼냄인데 팔을 내린 채 서서 눌러도 주문이 나가지 않은 적이 있어 그래프 값도 함께 적는다.
std::string DescribeCastHands(RE::PlayerCharacter* p)
{
    const auto* right = p->GetEquippedObject(false);
    const auto* state = p->AsActorState();
    std::string graph;
    for (const char* name : { "iRightHandType", "iRightHandEquipped", "iState" }) {
        std::int32_t value = 0;
        graph += p->GetGraphVariableInt(name, value) ? std::format(" {}={}", name, value) : std::format(" {}=없음", name);
    }
    for (const char* name : { "bMRh_Ready", "bWantCastRight", "IsCastingRight", "IsEquipping", "IsUnequipping", "bAnimationDriven" }) {
        bool value = false;
        graph += p->GetGraphVariableBool(name, value) ? std::format(" {}={}", name, value) : std::format(" {}=없음", name);
    }
    return std::format("오른손 {}, 무기 상태 {},{}", DescribeGemsHandForm(right), state ? static_cast<int>(state->GetWeaponState()) : -1, graph);
}

// 우리 칸의 주문은 ProxySpellRuntime이 센다. 견줄 스카이림 원본 주문은 엔진의 시전 이벤트로 센다.
class VanillaCastCounter : public RE::BSTEventSink<RE::TESSpellCastEvent>
{
public:
    static std::uint64_t Count()
    {
        static VanillaCastCounter counter;
        static const bool listening = [] {
            auto* source = RE::ScriptEventSourceHolder::GetSingleton();
            if (source) source->AddEventSink<RE::TESSpellCastEvent>(&counter);
            return source != nullptr;
        }();
        return listening ? counter.casts_.load() : 0;
    }

private:
    RE::BSEventNotifyControl ProcessEvent(const RE::TESSpellCastEvent* event, RE::BSTEventSource<RE::TESSpellCastEvent>*) override
    {
        if (event && event->object && event->object->IsPlayerRef() && event->spell == kVanillaFirebolt) ++casts_;
        return RE::BSEventNotifyControl::kContinue;
    }

    std::atomic<std::uint64_t> casts_{ 0 };
};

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

std::vector<MeleeProbeAction> BuildGemSceneActions()
{
    using K = MeleeProbeAction::Kind;
    using Act = std::function<void(RE::PlayerCharacter*)>;
    ShowcaseScript script;
    auto& list = script.list;
    const auto custom = [&](Act fn) { script.Custom(std::move(fn)); };
    const auto wait = [&](float sec, Act each = {}) { script.Wait(sec, std::move(each)); };

    // 앞에 여럿을 벌려 세운다. 갈래와 연쇄가 옮겨 갈 적이 있어야 보인다.
    static constexpr std::array kCrowd{ std::pair{ 430.0f, 0.0f }, std::pair{ 560.0f, -190.0f }, std::pair{ 560.0f, 190.0f },
        std::pair{ 720.0f, -60.0f }, std::pair{ 760.0f, 300.0f } };
    static constexpr std::array kRing{ std::pair{ 110.0f, 0.0f }, std::pair{ 50.0f, -120.0f }, std::pair{ 50.0f, 120.0f }, std::pair{ 230.0f, 60.0f } };
    // 앞의 셋은 곧 죽고, 회전이 닿는 뒤의 둘은 살아남아 터진 전령을 맞는다.
    static constexpr std::array kFallen{ std::pair{ 110.0f, 0.0f }, std::pair{ 50.0f, -120.0f }, std::pair{ 50.0f, 120.0f }, std::pair{ 140.0f, -95.0f }, std::pair{ 140.0f, 95.0f } };
    static constexpr std::size_t kFaint = 3;
    const auto clear = [&] {
        custom([](RE::PlayerCharacter*) {
            for (const auto& handle : g_melee.targets) QueueTestActorDelete(handle);
            g_melee.targets.clear();
        });
        wait(0.8f);
    };
    // offset은 화면에서 플레이어의 등에 가리지 않게 옮기는 거리다. 둘러싼 적은 옮기지 않는다.
    const auto crowd = [&](std::span<const std::pair<float, float>> spots, float life, float offset) {
        clear();
        custom([=](RE::PlayerCharacter* p) {
            PullShowcaseCamera(true);
            p->SetAngle({ 0.06f, 0.0f, g_showcase.yaw });
            for (const auto& [forward, side] : spots) {
                if (const auto handle = SpawnNpcInFrontOfPlayer(p, kGemsTargetNpcId, forward, side + offset, life, false); handle.get()) {
                    handle.get()->EnableAI(false);
                    g_melee.targets.push_back(handle);
                }
            }
        });
        wait(1.5f);
        // 3D가 올라온 뒤 제자리로 옮긴다. 연쇄와 전령은 적대인 적만 고른다.
        custom([=](RE::PlayerCharacter* p) {
            for (std::size_t i = 0; i < spots.size() && i < g_melee.targets.size(); ++i) {
                const auto actor = g_melee.targets[i].get();
                if (!actor) continue;
                actor->SetPosition(ShowcaseSpot(p, spots[i].first, spots[i].second + offset - kShowcaseRight, 8.0f), true);
                if (!actor->IsHostileToActor(p)) actor->StartCombat(p);
            }
        });
        wait(0.6f);
    };
    const auto heal = [&] {
        custom([](RE::PlayerCharacter*) {
            HideShowcaseMessages();
            for (const auto& handle : g_melee.targets) {
                const auto actor = handle.get();
                if (!actor || actor->IsDead()) continue;
                auto* values = actor->AsActorValueOwner();
                values->RestoreActorValue(RE::ActorValue::kHealth, std::max(0.0f,
                    values->GetPermanentActorValue(RE::ActorValue::kHealth) - values->GetActorValue(RE::ActorValue::kHealth)));
            }
        });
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

    // 녹화를 시작하기 전에 눌러서 주문이 나가는 자세를 만든다. 검을 든 채 주문으로 바꾸면 눌러도 나가지 않고, 집어넣었다가 다시 꺼내면 나간다.
    // 우리 주문만 그런지 가리려고 스카이림 원본 주문도 같은 순서로 눌러 보고 적는다.
    const auto readyHands = [&] {
        const auto until = [&](float sec, RE::WEAPON_STATE state) {
            list.push_back({ .kind = K::Wait, .value = sec, .until = [state] {
                const auto* actor = RE::PlayerCharacter::GetSingleton()->AsActorState();
                return actor && actor->GetWeaponState() == state;
            } });
        };
        const auto equipSpell = [&](bool vanilla) {
            custom([vanilla](RE::PlayerCharacter* p) {
                auto* spell = vanilla ? RE::TESForm::LookupByID<RE::SpellItem>(kVanillaFirebolt) : FormIds::Lookup<RE::SpellItem>(FormIds::kProxySpells[kSpellSlot]);
                auto* equip = RE::ActorEquipManager::GetSingleton();
                if (!spell || !equip) return;
                if (vanilla && !p->HasSpell(spell)) p->AddSpell(spell);
                equip->EquipSpell(p, spell, RE::TESForm::LookupByID<RE::BGSEquipSlot>(kRightHandSlotId));
            });
            wait(1.5f);
        };
        const auto redraw = [&] {
            custom([](RE::PlayerCharacter* p) { p->DrawWeaponMagicHands(false); });
            until(3.0f, RE::WEAPON_STATE::kSheathed);
            wait(0.6f);
            list.push_back({ .kind = K::Draw });
            until(3.0f, RE::WEAPON_STATE::kDrawn);
            wait(1.0f);
        };
        const auto press = [&](const char* how, bool vanilla) {
            const auto casts = [vanilla] { return vanilla ? VanillaCastCounter::Count() : ProxySpellRuntime::HandCastCount(); };
            custom([how, casts](RE::PlayerCharacter* p) {
                AimPlayerAtPoint(p, ShowcaseSpot(p, kCrowd[0].first, 0.0f, 80.0f));
                g_showcase.casts = casts();
                LogInfo(std::format("showcase 시전 자세 [{}] 누르기 전: {}.", how, DescribeCastHands(p)));
            });
            list.push_back({ .kind = K::Hold, .value = 1.6f, .right = true });
            wait(0.8f);
            custom([how, casts](RE::PlayerCharacter* p) {
                LogInfo(std::format("showcase 시전 자세 [{}] {}: {}.", how, casts() != g_showcase.casts ? "나감" : "안 나감", DescribeCastHands(p)));
            });
        };
        fill(kSpellSlot, { "gem.Fireball", {} });
        custom([](RE::PlayerCharacter* p) { LogInfo(std::format("showcase 시전 자세 [검]: {}.", DescribeCastHands(p))); });
        equipSpell(true);
        press("검을 든 채 스카이림 주문 장착", true);
        redraw();
        press("스카이림 주문을 집어넣었다가 다시 꺼냄", true);
        list.push_back({ .kind = K::EquipRight, .form = kIronSwordId });
        wait(1.2f);
        redraw();
        equipSpell(false);
        press("검을 든 채 주문 장착", false);
        redraw();
        press("집어넣었다가 다시 꺼냄", false);
        wait(3.0f);
    };

    // 장면 동안 적이 실제로 맞았는지 본다. 발사 수만 세면 투사체가 모두 하늘로 날아가도 통과한다.
    const auto struck = [&](const std::string& name) {
        custom([name](RE::PlayerCharacter*) {
            int hit = 0;
            float lost = 0.0f;
            for (const auto& handle : g_melee.targets) {
                const auto actor = handle.get();
                if (!actor) continue;
                auto* values = actor->AsActorValueOwner();
                const float gap = values->GetPermanentActorValue(RE::ActorValue::kHealth) - values->GetActorValue(RE::ActorValue::kHealth);
                if (gap < 0.5f) continue;
                ++hit;
                lost += gap;
            }
            LogInfo(std::format("showcase {}: 맞은 적 {}/{}, 줄어든 생명 {:.0f}.", name, hit, g_melee.targets.size(), lost));
            if (hit == 0) ShowcaseFailed(std::format("{}: 아무도 맞지 않음", name));
        });
    };

    // 마우스를 눌러 주문을 모았다가 놓는다. 나가지 않으면 바로 시전한다.
    const auto cast = [&](std::string name, GemBuild build, float after, int times = 1) {
        heal();
        fill(kSpellSlot, build);
        custom([](RE::PlayerCharacter*) {
            auto& show = g_showcase;
            show.clearHands = show.equipHand = show.drawHand = GemsRetry(5);
            show.sceneStart = Clock::now();
            show.cast = false;
        });
        list.push_back({ .kind = K::Wait, .value = 8.0f, .run = [](RE::PlayerCharacter* p) {
            auto& show = g_showcase;
            std::string failure;
            if (!show.cast && PumpHandProxy(*p, kSpellSlot, show.clearHands, show.equipHand, show.drawHand, ShowcaseSceneSec(), failure)) show.cast = true;
            if (!failure.empty()) show.cast = true;
        }, .until = [] { return g_showcase.cast; } });
        script.Title(name);
        wait(0.5f);
        for (int i = 0; i < times; ++i) {
            custom([](RE::PlayerCharacter* p) {
                AimPlayerAtPoint(p, ShowcaseSpot(p, kCrowd[0].first, 0.0f, 80.0f));
                g_showcase.facing = p->GetAngle();
                g_showcase.casts = ProxySpellRuntime::HandCastCount();
            });
            list.push_back({ .kind = K::Hold, .value = 1.6f, .right = true });
            wait(0.4f);
            custom([name, gem = build.gem](RE::PlayerCharacter* p) {
                if (ProxySpellRuntime::HandCastCount() != g_showcase.casts) return;
                LogInfo(std::format("showcase {}: 눌러서는 나가지 않아 바로 시전함.", name));
                g_showcase.cast = false;
                PumpShowcaseCast(p, gem);
            });
            wait(after);
            custom([name](RE::PlayerCharacter*) {
                if (ProxySpellRuntime::HandCastCount() == g_showcase.casts) ShowcaseFailed(std::format("{} 시전 안 됨", name));
            });
        }
        custom([](RE::PlayerCharacter*) { g_showcase.facing.reset(); });
        struck(name);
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
        custom([](RE::PlayerCharacter* p) {
            AimPlayerAtPoint(p, ShowcaseSpot(p, kCrowd[0].first, 0.0f, 80.0f));
            g_showcase.facing = p->GetAngle();
            Bow::Begin(p);
            g_showcase.shotCursor = Bow::Cursor();
        });
        list.push_back({ .kind = K::Hold, .value = draw, .right = true });
        wait(after);
        custom([name](RE::PlayerCharacter* p) {
            const auto shots = Bow::EventsSince(g_showcase.shotCursor);
            Bow::End(p);
            g_showcase.facing.reset();
            const auto launched = std::ranges::count_if(shots, [](const auto& e) { return e.kind == Bow::Kind::Launch; });
            LogInfo(std::format("showcase {}: 발사 {}번.", name, launched));
            if (launched == 0) ShowcaseFailed(std::format("{} 발사 안 됨", name));
        });
        struck(name);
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
    const auto heralds = [&](const char* name) {
        crowd(kFallen, kCrowdLife, 0.0f);
        custom([](RE::PlayerCharacter*) {
            const auto before = NativeAttackRuntime::GetTriggerCounts();
            g_showcase.heraldsBefore = before.ice + before.ash + before.thunder;
            for (std::size_t i = 0; i < kFaint && i < g_melee.targets.size(); ++i) {
                const auto target = g_melee.targets[i].get();
                if (!target) continue;
                AilmentRuntime::ForceFreezeForTest(target->GetFormID(), 30.0);
                AilmentRuntime::ForceShockForTest(target->GetFormID(), 30.0);
                auto* values = target->AsActorValueOwner();
                values->SetActorValue(RE::ActorValue::kHealRate, 0.0f);
                values->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kHealth, kFaintLife - values->GetPermanentActorValue(RE::ActorValue::kHealth));
                // 한꺼번에 죽지 않고 차례로 터지게 남은 생명을 다르게 둔다.
                const float left = 1.0f + static_cast<float>(i) * 3.0f;
                values->DamageActorValue(RE::ActorValue::kHealth, std::max(0.0f, values->GetActorValue(RE::ActorValue::kHealth) - left));
            }
        });
        spin(name, 3.4f);
        custom([name](RE::PlayerCharacter*) {
            const auto counts = NativeAttackRuntime::GetTriggerCounts();
            LogInfo(std::format("showcase {}: 전령 누적 얼음 {}, 재 {}, 천둥 {}번. 쓰러진 적 {}/{}.", name, counts.ice, counts.ash, counts.thunder,
                std::ranges::count_if(g_melee.targets, [](const auto& h) { const auto a = h.get(); return a && a->IsDead(); }), kFaint));
            if (counts.ice + counts.ash + counts.thunder == g_showcase.heraldsBefore) ShowcaseFailed(std::format("{}: 전령이 하나도 터지지 않음", name));
        });
    };

    script.View(false);
    script.Arm(kIronSwordId, 0);
    custom([](RE::PlayerCharacter* p) {
        auto* values = p->AsActorValueOwner();
        for (const auto value : { RE::ActorValue::kHealth, RE::ActorValue::kMagicka, RE::ActorValue::kStamina })
            values->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, value, 3000.0f);
        WearShowcaseAttributes(p);
        for (std::uint8_t slot = 0; slot < FullGemBuild().size(); ++slot) FillGemSlot(slot, FullGemBuild()[slot]);
        SaveLoad::UpdateState([](PersistentState& st) { st.activeAuraMask = kHeraldMask; });
        ClearShowcaseGrass();
        // 가방에는 공개된 보조 젬과 스킬 젬을 하나씩 둔다.
        for (const auto& [id, gem] : g_dataPack->AllGems()) {
            const auto form = Core::GemForms::AllowsExecution(1, id) ? FormIds::FindLocalFormIdForGem(id) : 0;
            if (auto* item = form ? FormIds::Lookup<RE::TESObjectMISC>(form) : nullptr) p->AddObjectToContainer(item, nullptr, 1, nullptr);
        }
        const auto stats = RefreshShowcaseStats();
        ProxySpellRuntime::SyncProxySpellsFromState();
        if (!stats) return ShowcaseFailed("능력치를 계산하지 못함");
        LogInfo(std::format("showcase 젬 풀장착: 정신력 {}/{}, 켜진 칸 {:03X}.", stats->reservedSpirit, stats->maxSpirit, stats->effectiveActiveAuraMask));
        if ((stats->effectiveActiveAuraMask & kHeraldMask) != kHeraldMask) ShowcaseFailed("전령 셋이 함께 켜지지 않음");
    });
    wait(1.5f);

    // 새 게임이면 설정을 재생하는 모드가 3분 남짓 안내 창과 알림을 띄운다. 창이 뜨면 시전이 끊기고 스킬 화면이 닫히므로(결정 311) 다 끝난 뒤에 시작한다.
    list.push_back({ .kind = K::Wait, .value = 200.0f, .until = [] {
        auto* data = RE::TESDataHandler::GetSingleton();
        return !data || !data->LookupModByName("McmRecorder.esp");
    } });
    // 기다리는 동안 집어넣은 무기를 다시 꺼낸다.
    script.Arm(kIronSwordId, 0);

    crowd(kCrowd, kCrowdLife, kShowcaseRight);
    readyHands();
    cast("화염구: 보조 없음", { "gem.Fireball", {} }, 2.4f);
    cast("화염구: 다중 사격 II", { "gem.Fireball", { "sup.Multishot2" } }, 2.4f);
    cast("화염구: 다중 사격 II + 갈래", { "gem.Fireball", { "sup.Multishot2", "sup.Fork" } }, 2.8f);
    cast("화염구: 보조 다섯", FullGemBuild()[0], 2.4f, 2);
    cast("전기불꽃: 보조 없음", { "gem.Spark", {} }, 2.6f);
    cast("전기불꽃: 보조 다섯", FullGemBuild()[1], 2.6f, 2);
    cast("연쇄 번개: 보조 없음", { "gem.Arc", {} }, 1.8f);
    cast("연쇄 번개: 보조 다섯", FullGemBuild()[2], 1.8f, 2);
    cast("서리 화살침: 보조 없음", { "gem.FrostDarts", {} }, 2.2f);
    cast("서리 화살침: 다중 사격 II + 관통 II", { "gem.FrostDarts", { "sup.Multishot2", "sup.Pierce2", "sup.ColdPenetration" } }, 2.4f);
    cast("구형 번개: 다중 사격 II + 범위 확대 I", { "gem.BallLightning", { "sup.Multishot2", "sup.MagnifiedArea1" } }, 5.0f);
    // 얼음 폭발은 조준한 적의 자리에서 터지고 적을 밀어내므로 장면마다 다시 세운다.
    crowd(kCrowd, kCrowdLife, kShowcaseRight);
    cast("얼음 폭발: 보조 없음", { "gem.IceNova", {} }, 3.0f);
    crowd(kCrowd, kCrowdLife, kShowcaseRight);
    cast("얼음 폭발: 주문 메아리 + 범위 확대 I", FullGemBuild()[3], 4.6f);

    crowd(kCrowd, kCrowdLife, kShowcaseRight);
    arm(kBowWeapon, kBowAmmo);
    shoot("번개 화살: 보조 없음", { "gem.LightningArrow", {} }, 1.8f, 2.4f);
    shoot("번개 화살: 다중 사격 II + 연쇄 I", FullGemBuild()[8], 1.8f, 2.8f);
    shoot("얼음 화살: 다중 사격 II + 관통 II", { "gem.IceShot", { "sup.Multishot2", "sup.Pierce2", "sup.ColdPenetration" } }, 1.8f, 2.8f);
    shoot("독 폭발 화살: 다중 사격 II + 범위 확대 I", { "gem.PoisonBurstArrow", { "sup.Multishot2", "sup.MagnifiedArea1" } }, 1.8f, 3.4f);
    shoot("화살비: 다중 사격 II + 범위 확대 I", { "gem.RainOfArrows", { "sup.Multishot2", "sup.MagnifiedArea1" } }, 2.2f, 5.0f);
    if (auto* data = RE::TESDataHandler::GetSingleton()) {
        const auto* crossbow = data->LookupForm<RE::TESObjectWEAP>(0x801, "Dawnguard.esm");
        const auto* bolt = data->LookupForm<RE::TESAmmo>(0xBB3, "Dawnguard.esm");
        if (crossbow && bolt) {
            arm(crossbow->GetFormID(), bolt->GetFormID());
            shoot("파편 탄환: 화염 관통 + 핵심 조준 치명타", { "gem.FragmentationRounds", { "sup.FirePenetration1", "sup.PinpointCritical" } }, kCrossbowTriggerSec, 3.6f);
            shoot("우박폭풍 탄환: 냉기 관통", { "gem.HailstormRounds", { "sup.ColdPenetration", "sup.PinpointCritical" } }, kCrossbowTriggerSec, 5.4f);
        }
    }

    // 두 회오리바람의 범위를 견주려고 같은 자리에서 돈다.
    fill(kBowRootSlot, FullGemBuild()[8]);
    fill(kSpinSlot, { "gem.Cyclone", {} });
    crowd(kRing, kCrowdLife, 0.0f);
    script.Arm(kIronSwordId, 0);
    spin("회오리바람: 보조 없음", 2.6f);
    fill(kSpinSlot, FullGemBuild()[7]);
    wait(0.6f);
    spin("회오리바람: 보조 다섯", 3.4f);
    heralds("회오리바람 + 얼음·재·천둥의 전령");
    heralds("회오리바람 + 얼음·재·천둥의 전령, 한 번 더");

    clear();

    custom([](RE::PlayerCharacter*) {
        for (std::uint8_t slot = 0; slot < FullGemBuild().size(); ++slot) FillGemSlot(slot, FullGemBuild()[slot]);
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
        std::string supports;
        for (const auto& child : SaveLoad::GetStateCopy().slots[kSpellSlot].gem.socketedGems) supports += " " + child.gemId;
        LogInfo(std::format("showcase 화면에서 바꾼 화염구의 보조:{}.", supports));
        if (supports.find("sup.RapidCasting2") != std::string::npos || supports.find("sup.Fork") != std::string::npos)
            ShowcaseFailed("화면에서 뺀 보조가 그대로 있음");
    });
    return list;
}
