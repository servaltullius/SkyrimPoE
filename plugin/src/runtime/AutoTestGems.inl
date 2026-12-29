// 젬 장면(-Only showcase -Scenes gems). 쓸 수 있는 스킬 젬을 하나도 빼지 않고 실제 시전, 발사, 권능으로 보이고,
// 같은 스킬이 보조에 따라 어떻게 달라지는지 견준 뒤 스킬 화면으로 젬을 바꿔 끼운다(결정 557). 저장하지 않는다.
struct GemBuild
{
    std::string_view gem;
    std::vector<std::string_view> supports;
};

constexpr std::uint8_t kBuildGemLevel = 14;
constexpr std::uint8_t kBuildSockets = 5;  // 쥬얼러 오브로 늘릴 수 있는 가장 많은 수(결정 270)
constexpr std::uint8_t kSpellSlot = 0;
constexpr std::uint8_t kPowerSlot = 1;        // 권능과 정신력 젬의 장면이 쓰는 칸
constexpr std::uint8_t kSecondPowerSlot = 2;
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

// 장면에 나온 스킬 젬. 끝에서 쓸 수 있는 젬 전부와 견줘 빠진 것을 실패로 적는다.
std::set<std::string, std::less<>> g_shownGems;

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
        g_shownGems.emplace(build.gem);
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
            g_showcase.crowdAt.clear();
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
                g_showcase.crowdAt.push_back(ShowcaseSpot(p, spots[i].first, spots[i].second + offset - kShowcaseRight, 8.0f));
                actor->SetPosition(g_showcase.crowdAt.back(), true);
                if (!actor->IsHostileToActor(p)) actor->StartCombat(p);
            }
        });
        wait(0.6f);
    };
    // 다음 장면을 위해 생명을 채우고, 폭발에 밀려난 적을 제자리로 되돌린다.
    const auto heal = [&] {
        custom([](RE::PlayerCharacter*) {
            HideShowcaseMessages();
            for (std::size_t i = 0; i < g_melee.targets.size(); ++i) {
                const auto actor = g_melee.targets[i].get();
                if (!actor || actor->IsDead()) continue;
                auto* values = actor->AsActorValueOwner();
                values->RestoreActorValue(RE::ActorValue::kHealth, std::max(0.0f,
                    values->GetPermanentActorValue(RE::ActorValue::kHealth) - values->GetActorValue(RE::ActorValue::kHealth)));
                if (i < g_showcase.crowdAt.size() && actor->GetPosition().GetDistance(g_showcase.crowdAt[i]) > 40.0f) actor->SetPosition(g_showcase.crowdAt[i], true);
            }
        });
    };
    // 맨 앞의 적을 겨눈다. 적은 밀려나거나 넘어질 수 있어 처음 세운 자리가 아니라 지금 있는 곳을 본다.
    const auto aim = [](RE::PlayerCharacter* p) {
        const auto first = g_melee.targets.empty() ? RE::NiPointer<RE::Actor>{} : g_melee.targets.front().get();
        AimPlayerAtPoint(p, first ? first->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, 80.0f } : ShowcaseSpot(p, kCrowd[0].first, 0.0f, 80.0f));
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
            custom([aim](RE::PlayerCharacter* p) {
                aim(p);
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
        custom([aim](RE::PlayerCharacter* p) {
            aim(p);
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
    const auto heralds = [&](const char* name, bool plague = false) {
        crowd(kFallen, kCrowdLife, 0.0f);
        custom([=](RE::PlayerCharacter*) {
            const auto before = NativeAttackRuntime::GetTriggerCounts();
            const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            g_showcase.heraldsBefore = before.ice + before.ash + before.thunder;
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
        else custom([name](RE::PlayerCharacter*) {
            const auto counts = NativeAttackRuntime::GetTriggerCounts();
            LogInfo(std::format("showcase {}: 전령 누적 얼음 {}, 재 {}, 천둥 {}번. 쓰러진 적 {}/{}.", name, counts.ice, counts.ash, counts.thunder,
                std::ranges::count_if(g_melee.targets, [](const auto& h) { const auto a = h.get(); return a && a->IsDead(); }), kFaint));
            if (counts.ice + counts.ash + counts.thunder == g_showcase.heraldsBefore) ShowcaseFailed(std::format("{}: 전령이 하나도 터지지 않음", name));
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
    static constexpr std::uint16_t kPowerMask = 1u << kPowerSlot;
    static constexpr std::uint16_t kBothPowers = kPowerMask | (1u << kSecondPowerSlot);
    const auto buff = [] { return BuffRuntime::GetBuffViews()[kPowerSlot]; };
    const auto charges = [](Core::ChargeKind kind) {
        const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        return stats ? stats->charges[Core::Index(kind)] : std::uint8_t{};
    };

    script.View(false);
    script.Arm(kIronSwordId, 0);
    custom([](RE::PlayerCharacter* p) {
        auto* values = p->AsActorValueOwner();
        for (const auto value : { RE::ActorValue::kHealth, RE::ActorValue::kMagicka, RE::ActorValue::kStamina })
            values->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, value, 3000.0f);
        WearShowcaseAttributes(p);
        for (std::uint8_t slot = 0; slot < FullGemBuild().size(); ++slot) FillGemSlot(slot, FullGemBuild()[slot]);
        g_shownGems.clear();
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
    cast("화염구: 촉발 + 범위 집중", { "gem.Fireball", { "sup.Unleash", "sup.ConcentratedArea", "sup.FirePenetration1" } }, 3.4f);
    cast("화염구: 보조 다섯", FullGemBuild()[0], 2.4f, 2);
    cast("전기불꽃: 보조 없음", { "gem.Spark", {} }, 2.6f);
    cast("전기불꽃: 촉발 + 관통 II", { "gem.Spark", { "sup.Unleash", "sup.Pierce2", "sup.LightningPenetration" } }, 3.4f);
    cast("전기불꽃: 보조 다섯", FullGemBuild()[1], 2.6f, 2);
    cast("서리 구체: 보조 없음", { "gem.FrostBolt", {} }, 4.6f);
    cast("서리 구체: 다중 사격 II + 범위 확대 I", { "gem.FrostBolt", { "sup.Multishot2", "sup.MagnifiedArea1", "sup.ColdPenetration" } }, 4.6f);
    cast("서리 화살침: 보조 없음", { "gem.FrostDarts", {} }, 2.4f);
    cast("서리 화살침: 다중 사격 II + 관통 II", { "gem.FrostDarts", { "sup.Multishot2", "sup.Pierce2", "sup.ColdPenetration" } }, 2.6f);
    cast("서리 화살침: 다중 사격 II + 갈래", { "gem.FrostDarts", { "sup.Multishot2", "sup.Fork", "sup.ColdPenetration" } }, 2.8f);
    cast("구형 번개: 보조 없음", { "gem.BallLightning", {} }, 4.6f);
    cast("구형 번개: 다중 사격 II + 범위 확대 I", { "gem.BallLightning", { "sup.Multishot2", "sup.MagnifiedArea1" } }, 5.0f);
    cast("연쇄 번개: 보조 없음", { "gem.Arc", {} }, 1.8f);
    cast("연쇄 번개: 연쇄 I + 번개 관통", { "gem.Arc", { "sup.Chain1", "sup.LightningPenetration" } }, 1.8f);
    cast("연쇄 번개: 보조 다섯", FullGemBuild()[2], 1.8f, 3);
    cast("얼음 폭발: 보조 없음", { "gem.IceNova", {} }, 3.0f);
    cast("얼음 폭발: 주문 메아리 + 범위 확대 I", FullGemBuild()[3], 4.6f);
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

    // ---- 주문과 함께 쓰는 정신력 젬 ----
    light(kPowerSlot, { "gem.Archmage", {} }, kPowerMask);
    script.Title("대마법사 켜기");
    wait(1.8f);
    cast("대마법사 + 연쇄 번개", FullGemBuild()[2], 1.8f, 2);
    light(kPowerSlot, { "gem.SiphonElements", {} }, kPowerMask);
    script.Title("원소 착취: 상태 이상에서 잔류물 얻기");
    wait(1.4f);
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
            auto* data = RE::TESDataHandler::GetSingleton();
            FillGemSlot(kPowerSlot, { gem, {} });
            SaveLoad::UpdateState([&](PersistentState& st) {
                for (const auto id : children) {
                    auto* spell = data ? data->LookupForm<RE::SpellItem>(id, "Skyrim.esm") : nullptr;
                    if (!spell) continue;
                    if (!p->HasSpell(spell)) p->AddSpell(spell);
                    st.slots[kPowerSlot].gem.socketedGems.push_back({ .instanceId = st.nextGemInstanceId++, .gemId = Core::FormatSpellBindingId("Skyrim.esm", id), .level = 1 });
                }
                st.activeAuraMask = kPowerMask;
            });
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
    shoot("번개 화살: 보조 없음", { "gem.LightningArrow", {} }, 1.8f, 2.4f);
    shoot("번개 화살: 다중 사격 II", { "gem.LightningArrow", { "sup.Multishot2" } }, 1.8f, 2.6f);
    shoot("번개 화살: 다중 사격 II + 연쇄 I", FullGemBuild()[8], 1.8f, 2.8f);
    shoot("얼음 화살: 보조 없음", { "gem.IceShot", {} }, 1.8f, 2.6f);
    shoot("얼음 화살: 다중 사격 II + 관통 II", { "gem.IceShot", { "sup.Multishot2", "sup.Pierce2", "sup.ColdPenetration" } }, 1.8f, 2.8f);
    shoot("독 폭발 화살: 보조 없음", { "gem.PoisonBurstArrow", {} }, 1.8f, 3.2f);
    shoot("독 폭발 화살: 다중 사격 II + 범위 확대 I", { "gem.PoisonBurstArrow", { "sup.Multishot2", "sup.MagnifiedArea1" } }, 1.8f, 3.4f);
    shoot("폭풍 소환사 화살: 보조 없음", { "gem.StormcallerArrow", {} }, 1.8f, 4.2f);
    shoot("폭풍 소환사 화살: 다중 사격 II + 범위 확대 I", { "gem.StormcallerArrow", { "sup.Multishot2", "sup.MagnifiedArea1", "sup.LightningPenetration" } }, 1.8f, 4.4f);
    shoot("화살비: 보조 없음", { "gem.RainOfArrows", {} }, 2.2f, 4.6f);
    shoot("화살비: 다중 사격 II + 범위 확대 I", { "gem.RainOfArrows", { "sup.Multishot2", "sup.MagnifiedArea1" } }, 2.2f, 5.0f);
    script.Title("저격수의 징표");
    custom(aim);
    wait(0.3f);
    shout(kPowerSlot);
    expect("저격수의 징표", 2.0f, [] { return !SkillBuffRuntime::GetView().marks.empty(); });
    wait(1.2f);
    custom([](RE::PlayerCharacter*) { CombatHooks::SetTestCritOverride(1); });
    shoot("저격수의 징표 + 번개 화살 치명타", { "gem.LightningArrow", { "sup.LightningPenetration", "sup.PinpointCritical" } }, 1.8f, 2.6f);
    custom([](RE::PlayerCharacter*) { CombatHooks::SetTestCritOverride(-1); });
    if (auto* data = RE::TESDataHandler::GetSingleton()) {
        const auto* crossbow = data->LookupForm<RE::TESObjectWEAP>(0x801, "Dawnguard.esm");
        const auto* bolt = data->LookupForm<RE::TESAmmo>(0xBB3, "Dawnguard.esm");
        if (crossbow && bolt) {
            arm(crossbow->GetFormID(), bolt->GetFormID());
            shoot("파편 탄환: 보조 없음", { "gem.FragmentationRounds", {} }, kCrossbowTriggerSec, 3.6f);
            shoot("파편 탄환: 화염 관통 + 핵심 조준 치명타", { "gem.FragmentationRounds", { "sup.FirePenetration1", "sup.PinpointCritical" } }, kCrossbowTriggerSec, 3.6f);
            shoot("우박폭풍 탄환: 보조 없음", { "gem.HailstormRounds", {} }, kCrossbowTriggerSec, 5.4f);
            shoot("우박폭풍 탄환: 냉기 관통 + 범위 확대 I", { "gem.HailstormRounds", { "sup.ColdPenetration", "sup.MagnifiedArea1" } }, kCrossbowTriggerSec, 5.4f);
        } else {
            custom([](RE::PlayerCharacter*) { ShowcaseFailed("Dawnguard의 석궁과 볼트가 없음"); });
        }
    }

    // ---- 몸을 지키는 정신력 젬과 깃발, 공물 ----
    fill(kBowRootSlot, FullGemBuild()[8]);
    crowd(kRing, kCrowdLife, 0.0f);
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

    light(kPowerSlot, { "gem.ArcticArmour", {} }, kPowerMask);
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
    fill(kSpinSlot, FullGemBuild()[7]);
    wait(0.6f);
    spin("회오리바람: 보조 다섯", 3.0f);
    static constexpr std::array kHeraldNames{ std::pair{ 4, "회오리바람 + 얼음의 전령" }, std::pair{ 5, "회오리바람 + 재의 전령" }, std::pair{ 6, "회오리바람 + 천둥의 전령" } };
    for (const auto& [slot, name] : kHeraldNames) {
        light(static_cast<std::uint8_t>(slot), FullGemBuild()[static_cast<std::size_t>(slot)], static_cast<std::uint16_t>(1u << slot));
        heralds(name);
    }
    light(kPowerSlot, { "gem.HeraldOfPlague", {} }, kPowerMask);
    heralds("회오리바람 + 역병의 전령", true);
    light(4, FullGemBuild()[4], kHeraldMask);
    heralds("회오리바람 + 얼음·재·천둥의 전령");

    // ---- 영혼 공물 ----
    crowd(kCrowd, kCrowdLife, kShowcaseRight);
    light(kPowerSlot, { std::string_view(Core::kSoulOfferingGemId), {} }, 0);
    custom([](RE::PlayerCharacter* p) { SummonForShowcase(p); });
    wait(2.4f);
    script.Title("영혼 공물");
    custom([](RE::PlayerCharacter* p) {
        const auto minions = ShowcaseMinions(p);
        if (minions.empty()) return ShowcaseFailed("영혼 공물: 바칠 소환수가 없음");
        AimPlayerAtPoint(p, SpellsActorCenter(minions.front().get()));
        g_showcase.facing = p->GetAngle();
    });
    wait(0.3f);
    shout(kPowerSlot);
    expect("영혼 공물", 2.0f, [] { return SkillBuffRuntime::GetView().offeringSeconds > 0.0; });
    custom([](RE::PlayerCharacter*) { g_showcase.facing.reset(); });
    wait(1.0f);
    cast("영혼 공물 + 화염구", FullGemBuild()[0], 2.4f, 2);
    custom([](RE::PlayerCharacter* p) {
        for (const auto& minion : ShowcaseMinions(p)) minion->KillImmediate();
    });
    // ---- 토템. 젬이 아니라 택티션의 패시브가 주는 능력이다(결정 559). ----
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
    light(kPowerSlot, FullGemBuild()[1], kHeraldMask);
    script.Arm(kIronSwordId, 0);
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
    crowd(std::span(kCrowd).first(3), kCrowdLife, 0.0f);
    script.Title("토템: 적의 표적이 되기");
    placeTotem(230.0f, 0.0f, 1);
    custom([](RE::PlayerCharacter*) {
        g_showcase.godModeBefore = RE::PlayerCharacter::IsGodMode();
        SetPlayerGodModeFlag(true);
        if (g_melee.targets.empty()) return;
        g_showcase.fighter = g_melee.targets.front();
        if (const auto target = g_showcase.fighter.get()) target->EnableAI(true);
    });
    expect("적이 토템을 때림", 7.0f, [] {
        const auto totems = TotemRuntime::Save().state;
        return std::ranges::any_of(std::span(totems.entries).first(totems.count), [](const auto& e) { return e.life < e.maxLife; });
    });
    custom([](RE::PlayerCharacter*) {
        if (const auto before = std::exchange(g_showcase.godModeBefore, std::nullopt)) SetPlayerGodModeFlag(*before);
        g_showcase.fighter = {};
        SaveLoad::UpdateState([](PersistentState& st) { st.tree = {}; });
        (void)RefreshShowcaseStats();
    });
    clear();

    custom([](RE::PlayerCharacter*) {
        std::string missing;
        for (const auto& key : Core::GemForms::kKnownContent) {
            const auto* gem = g_dataPack ? g_dataPack->FindGem(std::string(key.contentId), 1) : nullptr;
            if (gem && !gem->isSupport && Core::GemForms::AllowsExecution(1, key.contentId) && !g_shownGems.contains(key.contentId)) missing += std::format(" {}", key.contentId);
        }
        LogInfo(std::format("showcase 장면에 나온 스킬 젬 {}종, 빠진 것:{}.", g_shownGems.size(), missing.empty() ? " 없음" : missing));
        if (!missing.empty()) ShowcaseFailed("장면에 나오지 않은 젬이 있음");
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
        std::string supports;
        for (const auto& child : SaveLoad::GetStateCopy().slots[kSpellSlot].gem.socketedGems) supports += " " + child.gemId;
        LogInfo(std::format("showcase 화면에서 바꾼 화염구의 보조:{}.", supports));
        if (supports.find("sup.RapidCasting2") != std::string::npos || supports.find("sup.Fork") != std::string::npos)
            ShowcaseFailed("화면에서 뺀 보조가 그대로 있음");
    });
    return list;
}
