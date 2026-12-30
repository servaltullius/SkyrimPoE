// 장비 장면(-Only showcase -Scenes gear). 고정 옵션 장비를 실제로 입고 들어, 적과 플레이어에게 일어난 일로 효과를 잰다(결정 549).
// AutoTestShowcase.inl의 장면 도구와 이동·정리 경로를 그대로 쓴다. 저장하지 않는다.
struct WornShowcaseGear
{
    Core::EquipSlot slot;
    RE::FormID form = 0;
    Core::InventoryItemKey key;
};

struct GearTrial
{
    std::vector<WornShowcaseGear> worn;
    RE::ActorHandle second;                 // 징표를 옮겨 걸 둘째 적, 또는 바칠 소환수
    BowHealth healthBefore{};
    float peak = 0.0f;                      // 휘두르는 동안 적의 생명이 가장 많이 준 양
    double freeze = 0.0;                    // 적에게 쌓인 동결 비율
    bool coldHit = false;                   // 동결이 더 쌓였는지. 냉기로 맞아야 쌓인다
    struct Struck
    {
        struct Blow { double loss = 0.0, armor = 0.0; };
        std::vector<Blow> blows;            // 타격마다 줄인 생명과 그때 적의 방어도
        double factor = 0.0;                // 그때의 공격 배율
        // 다른 모드가 장면 도중에 적의 방어도를 바꾸므로, 엔진의 방어 공식(방어도 1당 scaling%)으로 막히기 전의 피해를 되돌린다.
        [[nodiscard]] double Average(double scaling) const
        {
            double sum = 0.0;
            for (const auto& blow : blows) sum += blow.loss / (1.0 - blow.armor * scaling / 100.0);
            return blows.empty() ? 0.0 : sum / static_cast<double>(blows.size());
        }
    };
    std::map<std::string, Struck> struck;   // 장면 이름 → 타격
    std::array<double, 2> handRaw{};        // 마지막 공격에서 오른손과 왼손이 낸 엔진 피해. 무기 옵션을 넣기 전의 값이다
    bool powerHit = false;                  // 그 공격이 강공격이었는지
    int misses = 0;                         // 거리를 늘리며 잇달아 빗나간 수
    Clock::time_point shoutPressed{};
    bool voiced = false;                    // 외침이 시작됐는지
    std::string voice;                      // 마지막으로 적은 외침 상태
    std::uint64_t cursesReduced = 0;
    std::map<std::string, double> numbers;  // 장면 이름 → 견줄 값
    double before = 0.0;
    FragmentRuntime::Counts fragments{};
    std::uint64_t shotCursor = 0;
    std::uint32_t arrow = 0;                // 날아가는 화살의 핸들
    RE::NiPoint3 arrowFrom{};
    float arrowFar = 0.0f;
    std::uint64_t extended = 0, swingExtended = 0;
    RE::NiPoint3 swingFrom{};
    struct Curse
    {
        RE::SpellItem* spell = nullptr;
        std::array<RE::ActorValue, 2> values{ RE::ActorValue::kNone, RE::ActorValue::kNone };
        std::array<double, 2> from{};       // 걸기 전의 능력치
    };
    std::array<Curse, 3> curses;            // 적이 플레이어에게 걸 약화 주문
};
GearTrial g_gear;

constexpr std::array<RE::FormID, 1> kShowcaseHelmets{ kIronHelmetId };
constexpr std::array<RE::FormID, 1> kShowcaseGloves{ 0x00012E46 };  // ArmorIronGauntlets
constexpr std::array<RE::FormID, 1> kShowcaseBoots{ 0x00012E4B };   // ArmorIronBoots
constexpr std::array<RE::FormID, 2> kShowcaseRings{ 0x0001CF2B, 0x0003B97C };
constexpr std::array<RE::FormID, 2> kShowcaseNecklaces{ 0x0009171B, 0x000877D5 };
constexpr std::array<RE::FormID, 1> kShowcaseBows{ kBowWeapon };
constexpr std::uint8_t kGearLevel = 90;  // 가장 높은 요구 레벨(아코야의 곤봉 78)을 채운다

std::shared_ptr<const Core::StatSnapshot> RefreshShowcaseStats()
{
    EquipmentSync::RefreshFromPlayerNow();
    SaveLoad::SyncStateToStatEngine();
    if (g_statEngine && g_dataPack && g_config) (void)g_statEngine->RebuildIfDirty(*g_dataPack, *g_config);
    return g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
}

void TakeOffShowcaseGear(RE::PlayerCharacter* p, Core::EquipSlot slot)
{
    auto* equip = RE::ActorEquipManager::GetSingleton();
    std::erase_if(g_gear.worn, [&](const WornShowcaseGear& item) {
        if (item.slot != slot) return false;
        auto* form = RE::TESForm::LookupByID<RE::TESBoundObject>(item.form);
        if (form && equip) {
            equip->UnequipObject(p, form, ItemTracker::FindExtraListByKey(p, form, item.key), 1, nullptr, false, true, false, true);
            p->RemoveItem(form, 1, RE::ITEM_REMOVE_REASON::kRemove, ItemTracker::FindExtraListByKey(p, form, item.key), nullptr);
        }
        ItemTracker::RemoveByKey(item.key);
        return true;
    });
}

// 기록을 그대로 가진 물건을 만들어 입는다. 둘째 반지는 스카이림에 칸이 없어 가방에 둔 채 가상 칸에 끼운다.
bool WearShowcaseRecord(RE::PlayerCharacter* p, Core::EquipSlot slot, std::span<const RE::FormID> forms, const Core::Gen1ItemRecord& record)
{
    const auto* pack = EquipmentSync::Gen1Items();
    const auto* base = pack ? pack->FindBase(record.baseId) : nullptr;
    const auto& baseId = record.baseId;
    TakeOffShowcaseGear(p, slot);
    auto* form = PickItemsTempForm(p, forms, 0);
    if (!base || !form) {
        ShowcaseFailed(std::format("{}: 베이스 {}, 쓸 물건 {}", baseId, base != nullptr, form != nullptr));
        return false;
    }
    const auto wear = [&](const Core::InventoryItemKey& key) {
        if (slot != Core::EquipSlot::Ring2)
            return EquipItemsTracked(p, RE::ActorEquipManager::GetSingleton(), { form->GetFormID(), key, record },
                slot == Core::EquipSlot::OffHand ? RE::TESForm::LookupByID<RE::BGSEquipSlot>(kLeftHandSlotId) : nullptr);
        SaveLoad::UpdateState([&](PersistentState& st) {
            st.virtualRing2Key = key;
            st.virtualRing2BaseFormId = form->GetFormID();
        });
        return true;
    };
    const auto key = ItemTracker::AddObjectWithTrackedUniqueId(p, form, UniqueIdUtil::CreateGameExtraDataList(), nullptr,
        ItemTracker::UntrackedAddPolicy::RemoveAgain, nullptr, true);
    if (!key.IsValid() || !ItemTracker::UpsertGen1(key, form->GetFormID(), record, false, true) || !wear(key)) {
        ShowcaseFailed(std::format("{}: 추적·기록·착용 실패(키 {})", baseId, key.IsValid()));
        return false;
    }
    g_gear.worn.push_back({ slot, form->GetFormID(), key });
    const auto stats = RefreshShowcaseStats();
    if (!stats || !stats->gearSlotActive[static_cast<std::size_t>(slot)]) {
        ShowcaseFailed(std::format("{}: 칸이 켜지지 않음(요구 힘 {} 민첩 {} 지능 {}, 지금 {} {} {})", baseId, base->req.strength, base->req.dexterity,
            base->req.intelligence, stats ? stats->str : 0, stats ? stats->dex : 0, stats ? stats->intel : 0));
        return false;
    }
    return true;
}

// 고정 옵션의 굴림값은 value로 모두 덮는다. 옵션의 범위를 벗어난 값은 무시되므로 0을 주면 옵션 없는 장비가 된다.
bool WearShowcaseGear(RE::PlayerCharacter* p, Core::EquipSlot slot, std::span<const RE::FormID> forms, std::string_view baseId,
    std::optional<double> value = std::nullopt, std::vector<Core::Gen1RolledAffix> affixes = {})
{
    const auto* pack = EquipmentSync::Gen1Items();
    const auto* base = pack ? pack->FindBase(baseId) : nullptr;
    if (!base) {
        ShowcaseFailed(std::format("{}: 베이스가 없음", baseId));
        return false;
    }
    std::mt19937_64 rng(549);
    Core::Gen1ItemRecord record{ .baseId = std::string(baseId), .itemLevel = std::max<std::uint32_t>(base->dropLevel, affixes.empty() ? 1 : 82),
        .implicitValues = Core::RollGen1ItemValues(base->implicitLines, rng), .affixes = std::move(affixes) };
    if (!record.affixes.empty()) record.rarity = Core::Gen1Rarity::Rare;
    if (value) std::ranges::fill(record.implicitValues, *value);
    return WearShowcaseRecord(p, slot, forms, record);
}

bool WearShowcaseBody(RE::PlayerCharacter* p, std::string_view baseId, std::optional<double> value = std::nullopt)
{
    return WearShowcaseGear(p, Core::EquipSlot::Body, kItemsHeavyCuirassIds, baseId, value);
}

// 시험 세이브의 플레이어는 몸통에 입은 것이 없다. 장비가 주제가 아닌 시연에서는 요구 능력치가 없는 갑옷을 입혀 둔다.
void DressShowcase(RE::PlayerCharacter* p) { (void)WearShowcaseBody(p, "base.Rusted_Cuirass"); }

// 시험 대상 장비의 능력치 요구를 다른 칸의 힘·민첩·지능 접미로 채운다. 명중률은 민첩이 높으면 상한에 닿으므로 뺄 수 있다.
void WearShowcaseAttributes(RE::PlayerCharacter* p, bool dexterity = true)
{
    SaveLoad::UpdateState([](PersistentState& st) {
        st.exileLevel = kGearLevel;
        if (!st.tree.classSelected && g_treeData) (void)Core::PassiveTree::SelectClass(*g_treeData, st.tree, 0);
    });
    const auto* pack = EquipmentSync::Gen1Items();
    using Slot = Core::EquipSlot;
    using Family = Core::Gen1ItemFamily;
    const std::array<std::tuple<Slot, Family, std::span<const RE::FormID>>, 4> slots{ {
        { Slot::Helmet, Family::Helmet, kShowcaseHelmets }, { Slot::Gloves, Family::Gloves, kShowcaseGloves },
        { Slot::Boots, Family::Boots, kShowcaseBoots }, { Slot::Ring1, Family::Ring, kShowcaseRings } } };
    for (const auto& [slot, family, forms] : slots) {
        const auto bases = pack ? pack->FindBases(family) : std::vector<const Core::Gen1ItemBase*>{};
        const auto base = std::ranges::find_if(bases, [](const auto* b) {
            return b->req.strength == 0 && b->req.dexterity == 0 && b->req.intelligence == 0 && b->req.level <= kGearLevel;
        });
        const auto lowest = std::ranges::min_element(bases, {}, [](const auto* b) { return b->req.strength + b->req.dexterity + b->req.intelligence; });
        if (lowest == bases.end()) {
            ShowcaseFailed("능력치를 채울 장비의 베이스가 없음");
            continue;
        }
        std::vector<Core::Gen1RolledAffix> affixes;
        for (const auto* id : { "affix.Strength9", "affix.Dexterity9", "affix.Intelligence9" }) {
            const bool skipped = !dexterity && slot != Slot::Helmet && slot != Slot::Ring1 && std::string_view(id) == "affix.Dexterity9";
            // 가장 높은 요구 힘 163(아코야의 곤봉)을 네 칸으로 채우려고 자연 상한 36보다 크게 준다.
            if (!skipped) affixes.push_back({ id, Core::Gen1AffixType::Suffix, { 45.0 } });
        }
        (void)WearShowcaseGear(p, slot, forms, (base != bases.end() ? *base : *lowest)->id, std::nullopt, std::move(affixes));
    }
    const auto stats = RefreshShowcaseStats();
    if (stats) LogInfo(std::format("gear: 유배자 Lv{}, 힘 {}, 민첩 {}, 지능 {}, 정신력 {}.", stats->exileLevel, stats->str, stats->dex, stats->intel, stats->maxSpirit));
}

void LogShowcaseGear(std::string text) { LogInfo("gear: " + std::move(text)); }

// 앞의 적을 다음 한 대에 죽을 만큼만 남기고, 죽을 때까지 더 차오르지 않게 한다.
void WeakenShowcaseFoe()
{
    constexpr float kLeft = 2.0f;
    const auto foe = ShowcaseScript::NearFoe();
    if (!foe) return;
    auto* values = foe->AsActorValueOwner();
    values->DamageActorValue(RE::ActorValue::kHealth, values->GetActorValue(RE::ActorValue::kHealth) - kLeft);
    g_showcase.pinnedLife = kLeft;
}

// 때리거나 쏘는 동안 지금 방향을 붙든다. 놓을 때까지 밀려난 각도를 잰다.
void HoldShowcaseFacing(RE::PlayerCharacter* p)
{
    g_showcase.facing = p->GetAngle();
    g_showcase.turnedDeg = 0.0f;
}

std::string DescribeShowcaseAim(RE::PlayerCharacter* p)
{
    const auto foe = ShowcaseScript::NearFoe();
    if (!foe) return "적이 없음";
    const auto to = foe->GetPosition() - p->GetPosition();
    const float off = std::abs(std::remainder(std::atan2(to.x, to.y) - p->GetAngleZ(), 2.0f * std::numbers::pi_v<float>)) * 180.0f / std::numbers::pi_v<float>;
    return std::format("밀려난 방향 {:.0f}도, 적까지 {:.0f}, 적과 {:.0f}도", g_showcase.turnedDeg, to.Length(), off);
}

void ExpectFoeDead(const std::string& name)
{
    const auto foe = ShowcaseScript::NearFoe();
    if (foe && foe->IsDead()) return;
    ShowcaseFailed(std::format("{}: 적을 죽이지 못함(남은 생명 {:.0f}, {})", name, foe ? foe->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth) : 0.0f,
        DescribeShowcaseAim(RE::PlayerCharacter::GetSingleton())));
}

// 살아 있는 소환수의 수
void SummonForShowcase(RE::PlayerCharacter* p)
{
    auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(0x000204C3);  // ConjureFlameAtronach
    auto* caster = p->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
    const auto* effect = spell && !spell->effects.empty() ? spell->effects[0]->baseEffect : nullptr;
    if (!effect || !effect->data.associatedForm || !caster) return ShowcaseFailed("소환 주문을 찾지 못함");
    g_showcase.summoned = effect->data.associatedForm->GetFormID();
    caster->CastSpellImmediate(spell, false, nullptr, 1.0f, false, 0.0f, nullptr);
}

constexpr double kShowcaseCurse = 40.0;
constexpr double kShowcaseCurseSecond = 0.5;  // 둘째 능력치는 크기의 절반을 깎는다

// 적이 걸 약화 주문. 원본 주문은 모드 목록마다 조건과 수치가 달라, 능력치를 10초 동안 깎는 주문을 만들어 쓴다.
[[nodiscard]] GearTrial::Curse MakeShowcaseCurse(RE::ActorValue first, RE::ActorValue second = RE::ActorValue::kNone)
{
    using Flag = RE::EffectSetting::EffectSettingData::Flag;
    using Archetype = RE::EffectArchetypes::ArchetypeID;
    const bool dual = second != RE::ActorValue::kNone;
    auto* base = RE::IFormFactory::Create<RE::EffectSetting>();
    auto* spell = RE::IFormFactory::Create<RE::SpellItem>();
    if (!base || !spell) {
        ShowcaseFailed("약화 주문을 만들지 못함");
        return {};
    }
    base->data.flags.set(Flag::kHostile, Flag::kRecover, Flag::kDetrimental);
    base->data.archetype = dual ? Archetype::kDualValueModifier : Archetype::kPeakValueModifier;
    base->data.primaryAV = first;
    base->data.secondaryAV = second;
    base->data.secondAVWeight = dual ? static_cast<float>(kShowcaseCurseSecond) : 0.0f;
    base->data.resistVariable = base->data.associatedSkill = RE::ActorValue::kNone;
    base->data.castingType = spell->data.castingType = RE::MagicSystem::CastingType::kFireAndForget;
    base->data.delivery = spell->data.delivery = RE::MagicSystem::Delivery::kTargetActor;
    spell->data.spellType = RE::MagicSystem::SpellType::kSpell;
    auto* effect = new RE::Effect();
    effect->effectItem.magnitude = static_cast<float>(kShowcaseCurse);
    effect->effectItem.duration = 10;
    effect->baseEffect = base;
    spell->effects.push_back(effect);
    return { spell, { first, second } };
}

// 이 모드 목록에서 같은 규칙이 저주로 보는 주문. 저주 면역이 실제로 막을 것이 있는지 본다.
void LogKnownCurses()
{
    std::size_t known = 0;
    std::string names;
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return;
    for (const auto* other : data->GetFormArray<RE::SpellItem>()) {
        if (!other || other->GetDelivery() == RE::MagicSystem::Delivery::kSelf) continue;
        if (std::ranges::none_of(other->effects, [&](const RE::Effect* e) { return e && e->baseEffect && CombatHooks::IsCurse(*other, *e->baseEffect); })) continue;
        if (++known <= 12) names += std::format("{}{:08X} {}", names.empty() ? "" : ", ", other->GetFormID(), other->GetName());
    }
    LogShowcaseGear(std::format("저주로 볼 주문 {}개({}).", known, names));
}

// 적이 플레이어에게 주문을 건다.
void CastShowcaseCurse(RE::PlayerCharacter* p, GearTrial::Curse& curse)
{
    const auto foe = ShowcaseScript::NearFoe();
    auto* caster = foe ? foe->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant) : nullptr;
    if (!curse.spell || !caster) return;
    for (std::size_t i = 0; i < curse.values.size(); ++i)
        if (curse.values[i] != RE::ActorValue::kNone) curse.from[i] = p->AsActorValueOwner()->GetActorValue(curse.values[i]);
    g_gear.cursesReduced = CombatHooks::CursesReduced();
    caster->CastSpellImmediate(curse.spell, false, p, 1.0f, false, 0.0f, foe.get());
}

// 건 주문이 두 능력치를 줄인 양. 재고 나서 지운다.
std::array<double, 2> EndShowcaseCurse(RE::PlayerCharacter* p, const GearTrial::Curse& curse)
{
    std::array<double, 2> lost{};
    if (!curse.spell) return lost;
    for (std::size_t i = 0; i < lost.size(); ++i)
        if (curse.values[i] != RE::ActorValue::kNone) lost[i] = curse.from[i] - p->AsActorValueOwner()->GetActorValue(curse.values[i]);
    auto* target = p->AsMagicTarget();
    if (auto* effects = target ? target->GetActiveEffectList() : nullptr) {
        for (auto* effect : *effects) if (effect && effect->spell == curse.spell) effect->Dispel(true);
    }
    return lost;
}

// 같은 조건의 타격 묶음 둘을 견준다. 생명이 준 비율이 능력치가 말하는 배율과 같아야 한다.
void CompareShowcaseStrikes(const std::string& name, const std::string& plain, double tolerance = 0.08)
{
    const auto a = g_gear.struck[plain], b = g_gear.struck[name];
    auto* settings = RE::GameSettingCollection::GetSingleton();
    const auto* setting = settings ? settings->GetSetting("fArmorScalingFactor") : nullptr;
    const double scaling = setting ? setting->GetFloat() : 0.12;
    const double lost = a.Average(scaling) > 0.0 ? b.Average(scaling) / a.Average(scaling) : 0.0, said = a.factor > 0.0 ? b.factor / a.factor : 0.0;
    const auto each = [](const GearTrial::Struck& struck) {
        std::string text;
        for (const auto& blow : struck.blows) text += std::format("{}{:.3f}/{:.0f}", text.empty() ? "" : ", ", blow.loss, blow.armor);
        return text;
    };
    LogShowcaseGear(std::format("{}: 피해/적 방어도 [{}](견줄 것 [{}]), 방어도 1당 {:.2f}%, 실제 {:.3f}배, 능력치 {:.3f}배.", name, each(b), each(a), scaling, lost, said));
    if (said <= 1.001 || std::abs(lost - said) > tolerance * said) ShowcaseFailed(std::format("{}: 실제 {:.3f}배, 능력치 {:.3f}배", name, lost, said));
}

// 외침이 어느 단계에 있는지 한 줄로 적는다.
std::string DescribeShowcaseVoice(RE::PlayerCharacter* p)
{
    const auto& runtime = p->GetActorRuntimeData();
    const auto* known = runtime.selectedPower ? runtime.selectedPower->As<RE::TESShout>() : nullptr;
    const auto* high = runtime.currentProcess ? runtime.currentProcess->high : nullptr;
    const auto* caster = p->GetMagicCaster(RE::MagicSystem::CastingSource::kOther);
    const auto* state = p->AsActorState();
    const auto* controls = RE::PlayerControls::GetSingleton();
    const auto* handler = controls ? controls->shoutHandler : nullptr;
    const auto* map = RE::ControlMap::GetSingleton();
    bool shouting = false, wanted = false;
    (void)p->GetGraphVariableBool("IsShouting", shouting);
    (void)p->GetGraphVariableBool("bWantCastVoice", wanted);
    return std::format("고른 파워 {:08X}, 음성 {}, 재사용 {:.0f}, 아는 말 {}, 시전기 {}(주문 {:08X}), 비틀거림 {}, 무기 {}, 공격 {}, 그래프 외침 {}·시전 바람 {}, 처리기 켜짐 {}·누름 {:#x}, 전투 조작 {}",
        runtime.selectedPower ? runtime.selectedPower->GetFormID() : 0,
        high ? static_cast<int>(high->voiceState.underlying()) : -1, high ? high->voiceRecoveryTime : -1.0f, known && known->GetKnown(),
        caster ? static_cast<int>(caster->state.underlying()) : -1, caster && caster->currentSpell ? caster->currentSpell->GetFormID() : 0, state && state->IsStaggered(),
        state ? static_cast<int>(state->GetWeaponState()) : -1, state ? static_cast<int>(state->GetAttackState()) : -1, shouting, wanted,
        handler && handler->inputEventHandlingEnabled, handler ? handler->unk10 & 0xFFFF : 0, map && map->IsFightingControlsEnabled());
}

// 상태가 바뀔 때만 남긴다.
void TraceShowcaseVoice(RE::PlayerCharacter* p, std::string_view when)
{
    const auto* process = p->GetActorRuntimeData().currentProcess;
    if (process && process->high && process->high->voiceState.underlying() != 0) g_gear.voiced = true;
    auto now = DescribeShowcaseVoice(p);
    if (now == g_gear.voice) return;
    const double held = std::chrono::duration<double>(Clock::now() - g_gear.shoutPressed).count();
    LogShowcaseGear(std::format("외침 {} {:.2f}초: {}.", when, held, now));
    g_gear.voice = std::move(now);
}

std::vector<MeleeProbeAction> BuildGearActions()
{
    using K = MeleeProbeAction::Kind;
    using Act = std::function<void(RE::PlayerCharacter*)>;
    using Foe = ShowcaseScript::Foe;
    using Slot = Core::EquipSlot;
    constexpr std::uint8_t kGemSlot = 0;
    constexpr std::uint8_t kStrikeSlot = 2;
    constexpr std::uint8_t kGemLevel = 20;
    ShowcaseScript script;
    auto& list = script.list;
    const auto custom = [&](Act fn) { script.Custom(std::move(fn)); };
    const auto wait = [&](float sec, Act each = {}) { script.Wait(sec, std::move(each)); };
    const auto stats = [] { return g_statEngine ? g_statEngine->GetSnapshot() : nullptr; };

    // 조작 이름으로 실제 키를 짧게 누른다.
    const auto press = [&](RE::BSFixedString RE::UserEvents::* control) {
        custom([control](RE::PlayerCharacter*) {
            const auto* events = RE::UserEvents::GetSingleton();
            if (!events || MeleeProbe::SendButton(events->*control, 1.0f, 0.0f) == 0) ShowcaseFailed("키를 보내지 못함");
        });
        wait(0.12f);
        custom([control](RE::PlayerCharacter*) { (void)MeleeProbe::SendButton(RE::UserEvents::GetSingleton()->*control, 0.0f, 0.12f); });
    };
    const auto body = [&](const char* baseId, std::optional<double> value = std::nullopt) {
        custom([=](RE::PlayerCharacter* p) { (void)WearShowcaseBody(p, baseId, value); });
        wait(0.6f);
    };
    using Affixes = std::vector<Core::Gen1RolledAffix>;
    const auto weapon = [&](std::vector<RE::FormID> forms, const char* baseId, std::optional<double> value = std::nullopt, Affixes affixes = {}) {
        list.push_back({ .kind = K::UnequipLeft });
        custom([=](RE::PlayerCharacter* p) { (void)WearShowcaseGear(p, Slot::MainHand, forms, baseId, value, affixes); });
        wait(1.2f);
        script.Draw();
    };
    const auto until = [&](float limit, std::function<bool()> done, Act each = {}) {
        list.push_back({ .kind = K::Wait, .value = limit, .run = std::move(each), .until = std::move(done) });
    };
    const auto attacking = [] {
        const auto* state = RE::PlayerCharacter::GetSingleton()->AsActorState();
        return state && state->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone;
    };
    // 앞 공격의 마무리 동작 중에 누른 키는 버려진다. 끝나기를 기다렸다가 누르고, 공격이 시작될 때까지 다시 누른다.
    const auto rest = [=](Act each = {}) {
        until(5.0f, [=] { return !attacking(); }, each);
        wait(0.3f, each);
    };
    const auto freezeOnFoe = [] {
        const auto foe = ShowcaseScript::NearFoe();
        const auto state = foe ? AilmentRuntime::GetStateCopy(foe->GetFormID()) : std::nullopt;
        return state ? state->poise[static_cast<std::size_t>(Core::PoiseKind::Freeze)].ratio : 0.0;
    };
    const auto watchCold = [=] {
        const double freeze = freezeOnFoe();
        if (freeze > g_gear.freeze) g_gear.coldHit = true;
        g_gear.freeze = freeze;
    };
    const auto beginCold = [=, &script] {
        script.Custom([=](RE::PlayerCharacter*) { g_gear.freeze = freezeOnFoe(); g_gear.coldHit = false; });
    };
    const auto expectCold = [&](const std::string& name, bool cold) {
        script.Custom([=](RE::PlayerCharacter*) {
            LogShowcaseGear(std::format("{}: 냉기 적중 {}, 동결 {:.4f}.", name, g_gear.coldHit, g_gear.freeze));
            if (g_gear.coldHit != cold) ShowcaseFailed(std::format("{}: 냉기 적중 {}(기대 {})", name, g_gear.coldHit, cold));
        });
    };
    const auto watchLoss = [=](RE::PlayerCharacter*) {
        const auto foe = ShowcaseScript::NearFoe();
        if (!foe) return;
        g_gear.peak = std::max(g_gear.peak, BowHealth::Read(foe.get()).LostSince(g_gear.healthBefore));
        watchCold();
    };
    // 적의 생명을 채우고 읽는다. 다친 적은 때리는 사이에 조금씩 회복해, 그만큼 덜 닳은 것으로 재진다.
    constexpr auto freshFoe = [] {
        const auto foe = ShowcaseScript::NearFoe();
        if (!foe) return;
        if (const float lost = -BowHealth::Read(foe.get()).damage; lost > 0.0f) foe->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kHealth, lost);
        g_gear.healthBefore = BowHealth::Read(foe.get());
    };
    // 어떤 일격인지. 강공격은 버튼을 누르고 있으면 엔진이 낸다.
    struct Blow { bool connected = true, crit = false, power = false, left = false; };
    const auto swing = [=, &list](Act before, Blow blow = {}) {
        rest();
        custom([before = std::move(before)](RE::PlayerCharacter* p) {
            p->SetPosition(g_showcase.home, true);
            p->SetAngle({ 0.06f, 0.0f, g_showcase.yaw });
            before(p);
            HoldShowcaseFacing(p);
            g_gear.peak = 0.0f;
        });
        const bool probed = blow.power || blow.left;
        if (probed) custom([](RE::PlayerCharacter* p) {
            p->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kStamina, p->GetActorValueMax(RE::ActorValue::kStamina));
            Bow::Begin(p);
            g_gear.shotCursor = Bow::Cursor();
        });
        if (blow.power) {
            list.push_back({ .kind = K::Hold, .value = 1.0f, .right = !blow.left, .run = watchLoss });
        } else {
            for (int i = 0; i < 4; ++i) {
                list.push_back({ .kind = K::Tap, .right = !blow.left, .skipIf = attacking });
                list.push_back({ .kind = K::Wait, .value = 0.6f, .skipIf = attacking, .until = attacking });
            }
            custom([=](RE::PlayerCharacter*) { if (!attacking()) ShowcaseFailed("일반 공격이 시작되지 않음"); });
        }
        rest(watchLoss);
        if (probed) custom([=](RE::PlayerCharacter* p) {
            g_gear.handRaw = {};
            g_gear.powerHit = false;
            for (const auto& e : Bow::EventsSince(g_gear.shotCursor)) {
                if (e.kind != Bow::Kind::HitData || e.site != 0) continue;
                g_gear.handRaw[(e.flags & std::to_underlying(RE::HitData::Flag::kLeftHand)) != 0 ? 1 : 0] += e.rawDamage;
                if ((e.flags & std::to_underlying(RE::HitData::Flag::kPowerAttack)) != 0) g_gear.powerHit = true;
            }
            Bow::End(p);
            LogShowcaseGear(std::format("엔진 피해 오른손 {:.3f}, 왼손 {:.3f}, 강공격 {}.", g_gear.handRaw[0], g_gear.handRaw[1], g_gear.powerHit));
            if (blow.power && !g_gear.powerHit) ShowcaseFailed("강공격으로 맞지 않음");
            if (blow.left && g_gear.handRaw[1] <= 0.0) ShowcaseFailed("왼손으로 맞지 않음");
        });
        custom([](RE::PlayerCharacter*) { g_showcase.facing.reset(); });
    };
    const std::vector<RE::FormID> maces{ kIronMaceId, 0x00013988 };
    const std::vector<RE::FormID> bows{ kBowWeapon, 0x0003B562 };

    // 지금 든 무기로 때릴 때 능력치가 말하는 배율. 무기 옵션은 연결하지 않아도 들어간다(결정 554).
    constexpr auto kMain = static_cast<std::size_t>(Core::AttackHand::Main);
    const auto hitFactor = [=](bool melee, Blow blow) {
        const auto snap = stats();
        if (!snap) return 0.0;
        const auto& local = snap->weaponLocal[blow.left ? static_cast<std::size_t>(Core::AttackHand::Off) : kMain];
        return (blow.connected ? snap->NativeAttackFactor(melee, blow.left) : 1.0) * snap->NativeWeaponHit(local, blow.connected).Damage() *
            (blow.crit ? Core::NativeWeaponCritical(*snap, local, nullptr).addedDamageMult : 1.0);
    };
    // 앞에 붙들어 둔 적을 서로 떨어진 일반 공격으로 때리고 피해를 적는다. 같은 이름으로 다시 부르면 이어서 모은다.
    const auto strikes = [&](const std::string& name, int count, Blow blow = {}) {
        custom([=](RE::PlayerCharacter*) {
            CombatHooks::SetTestCritOverride(blow.crit ? 1 : 0);
        });
        for (int i = 0; i < count; ++i) {
            swing([=](RE::PlayerCharacter*) { freshFoe(); }, blow);
            custom([name](RE::PlayerCharacter* p) {
                const auto foe = ShowcaseScript::NearFoe();
                if (g_gear.peak > 0.0f && foe) g_gear.struck[name].blows.push_back({ g_gear.peak, foe->AsActorValueOwner()->GetActorValue(RE::ActorValue::kDamageResist) });
                else ShowcaseFailed(std::format("{}: 일반 공격이 빗나감({})", name, DescribeShowcaseAim(p)));
            });
        }
        custom([=](RE::PlayerCharacter*) {
            CombatHooks::SetTestCritOverride(-1);
            auto& factor = g_gear.struck[name].factor;
            factor = hitFactor(true, blow);
            if (!blow.left) return;
            // 양손에 무기를 들고 왼손 버튼을 누르면 두 손이 함께 때릴 수 있다. 손마다 제 무기의 배율을 받는다.
            Blow hand = blow;
            hand.connected = blow.connected && !g_gear.powerHit;  // 젬은 일반 공격에만 연결했다
            hand.left = false;
            const double right = hitFactor(true, hand);
            hand.left = true;
            const auto& raw = g_gear.handRaw;
            factor = raw[0] + raw[1] > 0.0 ? (raw[0] * right + raw[1] * hitFactor(true, hand)) / (raw[0] + raw[1]) : 0.0;
        });
    };
    // 파워로 등록된 즉발 젬(결정 47)을 포효 키로 쓴다.
    const auto power = [&](std::string_view gemId, bool reserves) {
        custom([=](RE::PlayerCharacter* p) {
            SetShowcaseGem(kGemSlot, gemId, kGemLevel, kGearLevel);
            SaveLoad::UpdateState([=](PersistentState& st) { st.activeAuraMask = reserves ? 1 : 0; });
            const auto snap = RefreshShowcaseStats();
            if (!snap || !Core::GemForms::AllowsExecution(1, snap->slotStats[kGemSlot].gemId)) ShowcaseFailed(std::format("{}: 젬이 준비되지 않음", gemId));
            if (reserves && snap && !snap->slotStats[kGemSlot].auraActive) ShowcaseFailed(std::format("{}: 정신력 {}로 켜지지 않음", gemId, snap->maxSpirit));
            ProxySpellRuntime::SyncProxySpellsFromState();
            auto* spell = FormIds::Lookup<RE::SpellItem>(FormIds::kProxyPowers[kGemSlot]);
            auto* equip = RE::ActorEquipManager::GetSingleton();
            if (spell && equip) equip->EquipSpell(p, spell);
            if (!spell || !p->HasSpell(spell)) ShowcaseFailed(std::format("{}: 파워를 배우지 못함", gemId));
        });
        wait(0.6f);
    };
    const auto shout = [&] {
        rest();
        custom([](RE::PlayerCharacter*) { g_gear.shoutPressed = Clock::now(); });
        press(&RE::UserEvents::shout);
    };
    const auto glory = [=] {
        const auto snap = stats();
        return snap ? PassiveRuntime::GloryForSkill(snap->slotStats[kGemSlot].gemInstanceId) : 0.0;
    };
    const auto fillGlory = [&] {
        custom([=](RE::PlayerCharacter*) {
            if (const auto snap = stats()) PassiveRuntime::GainGlory(*snap, 100.0, CombatHooks::CombatGeneration());
        });
    };

    script.View(false);
    custom([](RE::PlayerCharacter* p) {
        // 무적은 맞은 효과까지 없앨 수 있어, 맞는 장면에서도 버티도록 생명을 늘려 둔다.
        p->AsActorValueOwner()->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kHealth, 5000.0f);
        WearShowcaseAttributes(p);
        // 능력치의 공격 배율은 스킬 칸에 연결한 원본 공격에 곱해진다(결정 410).
        SetShowcaseGem(kStrikeSlot, Core::FormatAttackBindingId(Core::NativeAttackKind::MeleeStrike), 1, kGearLevel);
        SaveLoad::UpdateState([](PersistentState& st) { st.inputAssignments[static_cast<std::size_t>(Core::SkillInputSlot::NormalAttack)] = kStrikeSlot; });
    });
    wait(1.0f);

    // ---- 16종의 고정 옵션이 능력치로 들어오는지 ----
    using Stats = Core::StatSnapshot;
    struct Line { const char* base; Slot slot; std::vector<RE::FormID> forms; double (*read)(const Stats&); };
    std::vector<RE::FormID> cuirasses(kItemsHeavyCuirassIds.begin(), kItemsHeavyCuirassIds.end());
    std::vector<RE::FormID> crossbows, bolts;
    if (auto* data = RE::TESDataHandler::GetSingleton()) {
        if (const auto* form = data->LookupForm<RE::TESObjectWEAP>(0x801, "Dawnguard.esm")) crossbows.push_back(form->GetFormID());
        if (const auto* form = data->LookupForm<RE::TESAmmo>(0xBB3, "Dawnguard.esm")) bolts.push_back(form->GetFormID());
    }
    const std::vector<Line> lines{
        { "base.Corvus_Mantle", Slot::Body, cuirasses, [](const Stats& s) { return s.passiveAilments.temporaryMinionLimit; } },
        { "base.Devout_Garb", Slot::Body, cuirasses, [](const Stats& s) { return s.passiveAilments.accuracyFromIntelligence; } },
        { "base.Gladiator_Armour", Slot::Body, cuirasses, [](const Stats& s) { return s.passiveAilments.gloryWhenHit; } },
        { "base.Glorious_Plate", Slot::Body, cuirasses, [](const Stats& s) { return s.passiveAilments.gloryOnWarcry; } },
        { "base.Havoc_Raiment", Slot::Body, cuirasses, [](const Stats& s) { return s.passiveAilments.offeringEffectIncPct; } },
        { "base.Heroic_Armour", Slot::Body, cuirasses, [](const Stats& s) { return s.passiveAilments.bannerAuraMagnitudeIncPct; } },
        { "base.Revered_Vestments", Slot::Body, cuirasses, [](const Stats& s) { return s.passiveAilments.immuneToCurses; } },
        { "base.Strider_Vest", Slot::Body, cuirasses, [](const Stats& s) { return s.passiveAilments.markEffectIncPct; } },
        { "base.Torment_Jacket", Slot::Body, cuirasses, [](const Stats& s) { return s.passiveAilments.tailwindOnStealth; } },
        { "base.Akoyan_Club", Slot::MainHand, maces, [](const Stats& s) { return s.passiveAilments.gloryOnKill; } },
        { "base.Jade_Club", Slot::MainHand, maces, [](const Stats& s) { return s.passiveAilments.gloryOnKill; } },
        { "base.Spiked_Club", Slot::MainHand, maces, [](const Stats& s) { return s.weaponLocal[kMain].meleeStrikeRangeIncPct; } },
        { "base.Heavy_Bow", Slot::MainHand, bows, [](const Stats& s) { return s.passiveAilments.additionalMarks; } },
        { "base.Greatbow", Slot::MainHand, bows, [](const Stats& s) { return s.weaponLocal[kMain].attackRepeatChancePct; } },
        { "base.Double_Limb_Bow", Slot::MainHand, bows, [](const Stats& s) { return -s.weaponLocal[kMain].projectileRangeIncPct; } },
        { "base.Esoteric_Crossbow", Slot::MainHand, crossbows, [](const Stats& s) { return s.weaponLocal[kMain].mergingDoubleChancePct; } },
    };
    script.Title("장비: 고정 옵션 16종");
    for (const auto& line : lines) {
        custom([line](RE::PlayerCharacter* p) { (void)WearShowcaseGear(p, line.slot, line.forms, line.base); });
        wait(0.5f);
        custom([line, stats](RE::PlayerCharacter*) {
            const auto snap = stats();
            const double value = snap ? line.read(*snap) : 0.0;
            LogShowcaseGear(std::format("{} = {:.1f}", line.base, value));
            if (value <= 0.0) ShowcaseFailed(std::format("{}: 고정 옵션이 들어오지 않음", line.base));
        });
    }

    // ---- 은신 돌입의 순풍과, 맞을 때의 순풍·영광 ----
    script.Title("청산인 재킷: 은신과 순풍");
    body("base.Torment_Jacket");
    press(&RE::UserEvents::sneak);
    wait(1.5f);
    custom([](RE::PlayerCharacter* p) {
        const auto view = SkillBuffRuntime::GetView();
        LogShowcaseGear(std::format("은신 {}, 순풍 {}.", p->IsSneaking(), view.tailwind));
        if (view.tailwind != 1) ShowcaseFailed(std::format("은신({}) 돌입 뒤 순풍 {}", p->IsSneaking(), view.tailwind));
    });
    press(&RE::UserEvents::sneak);
    wait(7.0f);
    press(&RE::UserEvents::sneak);
    wait(1.5f);
    custom([](RE::PlayerCharacter*) {
        const auto view = SkillBuffRuntime::GetView();
        if (view.tailwind != 2) ShowcaseFailed(std::format("8초 뒤 다시 은신한 순풍 {}", view.tailwind));
    });
    press(&RE::UserEvents::sneak);
    wait(0.8f);

    script.Title("검투사 방어구: 맞을 때 영광");
    power(Core::kWarBannerGemId, true);
    body("base.Gladiator_Armour");
    script.Enemy(Foe::Fights);
    custom([=](RE::PlayerCharacter*) {
        SetPlayerGodModeFlag(false);
        g_gear.before = glory();
        g_gear.numbers["순풍"] = SkillBuffRuntime::GetView().tailwind;
    });
    for (int i = 0; i < 24; ++i)
        list.push_back({ .kind = K::Wait, .value = 0.5f, .skipIf = [=] { return glory() > g_gear.before; } });
    custom([=](RE::PlayerCharacter*) {
        const double gained = glory() - g_gear.before;
        const auto tailwind = SkillBuffRuntime::GetView().tailwind;
        LogShowcaseGear(std::format("맞아서 얻은 영광 {:.2f}, 순풍 {:.0f} → {}.", gained, g_gear.numbers["순풍"], tailwind));
        if (gained < 0.5 || tailwind != 0) ShowcaseFailed(std::format("맞은 뒤 영광 {:.2f}, 순풍 {}", gained, tailwind));
    });
    // 한 적에게서는 0.5초에 한 번만 얻는다.
    custom([](RE::PlayerCharacter* p) {
        g_showcase.fighter = {};
        if (const auto foe = ShowcaseScript::NearFoe()) foe->EnableAI(false);
        RestorePlayerVitals(p, true, true);
    });
    wait(1.2f);
    custom([=](RE::PlayerCharacter* p) {
        const auto foe = ShowcaseScript::NearFoe();
        if (!foe) return;
        g_gear.before = glory();
        for (int i = 0; i < 4; ++i) SkillExecution::DealWeaponHit(foe.get(), p, false);
        const double gained = glory() - g_gear.before;
        LogShowcaseGear(std::format("한꺼번에 네 번 맞아 얻은 영광 {:.2f}.", gained));
        if (std::abs(gained - 1.0) > 0.01) ShowcaseFailed(std::format("한꺼번에 네 번 맞아 영광 {:.2f}(기대 1)", gained));
        RestorePlayerVitals(p, true, true);
    });
    script.Dismiss();

    // ---- 처치와 함성의 영광 ----
    const auto killGlory = [&](const std::string& name, const char* baseId, Foe kind = Foe::Near) {
        script.Title("처치 영광: " + name);
        weapon(maces, baseId);
        script.Enemy(kind);
        // 한 번 휘두른 것이 빗나갈 수 있어 맞을 때까지 세 번 휘두른다. 맞았는데 죽지 않으면 더 휘두르지 않고 실패로 적는다.
        const auto landed = [] {
            const auto foe = ShowcaseScript::NearFoe();
            return foe && (foe->IsDead() || g_gear.peak > 0.0f);
        };
        custom([](RE::PlayerCharacter*) { g_gear.peak = 0.0f; });
        for (int i = 0; i < 3; ++i) {
            const auto first = list.size();
            swing([=](RE::PlayerCharacter* p) {
                const auto foe = ShowcaseScript::NearFoe();
                if (i > 0) LogShowcaseGear(std::format("{}: 빗나가 다시 휘두름({}).", name, DescribeShowcaseAim(p)));
                else if (foe && foe->IsHostileToActor(p) == (kind == Foe::Neutral)) ShowcaseFailed(std::format("{}: 때리기 전의 적대가 {}", name, foe->IsHostileToActor(p)));
                WeakenShowcaseFoe();
                if (foe) g_gear.healthBefore = BowHealth::Read(foe.get());
                g_gear.before = glory();
            });
            if (i == 0) continue;
            for (auto at = first; at < list.size(); ++at) {
                list[at].skipIf = [landed, own = list[at].skipIf] { return landed() || (own && own()); };
            }
        }
        custom([=](RE::PlayerCharacter*) {
            const auto foe = ShowcaseScript::NearFoe();
            g_gear.numbers[name] = glory() - g_gear.before;
            LogShowcaseGear(std::format("{}: 처치 {}, 영광 {:+.2f}.", name, foe && foe->IsDead(), g_gear.numbers[name]));
            ExpectFoeDead(name);
        });
        script.Dismiss();
    };
    body("base.Heroic_Armour");
    killGlory("나무 곤봉", "base.Wooden_Club");
    for (const auto& [name, id] : { std::pair{ "비취 곤봉", "base.Jade_Club" }, std::pair{ "아코야의 곤봉", "base.Akoyan_Club" } }) {
        killGlory(name, id);
        custom([name](RE::PlayerCharacter*) {
            const double more = g_gear.numbers[name] - g_gear.numbers["나무 곤봉"];
            if (std::abs(more - 1.0) > 0.3) ShowcaseFailed(std::format("{}: 나무 곤봉보다 영광 {:+.2f}", name, more));
        });
    }
    killGlory("중립 대상", "base.Jade_Club", Foe::Neutral);
    custom([](RE::PlayerCharacter*) {
        if (g_gear.numbers["중립 대상"] != 0.0) ShowcaseFailed(std::format("중립 대상을 처치해 영광 {:+.2f}", g_gear.numbers["중립 대상"]));
    });

    script.Title("영광의 판금 갑옷: 함성");
    body("base.Glorious_Plate");
    custom([=](RE::PlayerCharacter* p) {
        auto* form = RE::TESForm::LookupByID<RE::TESShout>(0x00013E07);  // UnrelentingForceShout
        if (!form) return ShowcaseFailed("용언을 찾지 못함");
        p->AddShout(form);
        if (auto* word = form->variations[0].word) {
            word->formFlags |= RE::TESForm::RecordFlags::kKnown;  // 말의 벽에서 배운 것과 같다. 엔진은 배우고 해금한 말만 외친다
            p->UnlockWord(word);
        }
        if (auto* equip = RE::ActorEquipManager::GetSingleton()) equip->EquipShout(p, form);
    });
    wait(0.8f);
    rest();
    // 실제 입력처럼 누르고 있는 동안 매 틱 누름을 보낸다.
    const auto hold = [&](float seconds) {
        custom([](RE::PlayerCharacter* p) {
            g_gear.shoutPressed = Clock::now();
            g_gear.voice.clear();
            TraceShowcaseVoice(p, "누르기 전");
            (void)MeleeProbe::SendButton(RE::UserEvents::GetSingleton()->shout, 1.0f, 0.0f);
            TraceShowcaseVoice(p, "누름");
        });
        wait(seconds, [](RE::PlayerCharacter* p) {
            const float held = std::chrono::duration<float>(Clock::now() - g_gear.shoutPressed).count();
            (void)MeleeProbe::SendButton(RE::UserEvents::GetSingleton()->shout, 1.0f, std::max(held, 0.001f));
            TraceShowcaseVoice(p, "누르는 중");
        });
        custom([seconds](RE::PlayerCharacter* p) {
            (void)MeleeProbe::SendButton(RE::UserEvents::GetSingleton()->shout, 0.0f, seconds);
            TraceShowcaseVoice(p, "뗌");
        });
        wait(2.5f, [](RE::PlayerCharacter* p) { TraceShowcaseVoice(p, "뗀 뒤"); });
    };
    custom([=](RE::PlayerCharacter*) {
        g_gear.before = glory();
        g_gear.voiced = false;
    });
    hold(0.5f);
    custom([=](RE::PlayerCharacter*) {
        const double gained = glory() - g_gear.before;
        LogShowcaseGear(std::format("외침 시작 {}, 함성으로 얻은 영광 {:.2f}.", g_gear.voiced, gained));
        if (gained < 2.5 || gained > 5.5) ShowcaseFailed(std::format("외침 시작 {}, 함성으로 얻은 영광 {:.2f}(기대 3~5)", g_gear.voiced, gained));
    });

    // ---- 명중 환산과 깃발 ----
    weapon(maces, "base.Wooden_Club");
    script.Title("그늘진 의복: 지능만큼의 정확도");
    custom([](RE::PlayerCharacter* p) { WearShowcaseAttributes(p, false); });
    body("base.Havoc_Raiment");
    script.Enemy(Foe::Near);
    // 옷을 번갈아 입어, 시간이 지나며 바뀌는 것이 두 묶음에 고르게 들게 한다.
    for (const bool garb : { false, true, true, false }) {
        body(garb ? "base.Devout_Garb" : "base.Havoc_Raiment");
        strikes(garb ? "그늘진 의복" : "민첩이 낮을 때", 2);
    }
    custom([](RE::PlayerCharacter* p) {
        CompareShowcaseStrikes("그늘진 의복", "민첩이 낮을 때", 0.01);
        WearShowcaseAttributes(p);
    });

    const auto plant = [&](const std::string& name) {
        fillGlory();
        power(Core::kWarBannerGemId, true);
        fillGlory();
        wait(0.3f);
        shout();
        wait(0.6f);
        custom([=](RE::PlayerCharacter*) {
            const auto view = SkillBuffRuntime::GetView();
            LogShowcaseGear(std::format("{}: 남은 {:.1f}초, 반경 {:.0f}, 안에 있음 {}, 남은 영광 {:.0f}.", name, view.bannerSeconds, view.bannerRadius,
                view.insideBanner, glory()));
            if (view.bannerSeconds <= 0.0 || !view.insideBanner) ShowcaseFailed(std::format("{}: 깃발이 꽂히지 않음(영광 {:.0f})", name, glory()));
        });
        strikes(name, 2);  // 깃발이 서 있는 10초 안에 끝낸다
        custom([=](RE::PlayerCharacter*) {
            const auto view = SkillBuffRuntime::GetView();
            if (view.bannerSeconds <= 0.0) ShowcaseFailed(std::format("{}: 재는 동안 깃발이 끝남", name));
        });
    };
    script.Title("전쟁 깃발");
    body("base.Havoc_Raiment");
    strikes("명중 견주기", 3);
    plant("전쟁 깃발");
    custom([](RE::PlayerCharacter*) { CompareShowcaseStrikes("전쟁 깃발", "명중 견주기"); });
    wait(4.5f);
    script.Title("영웅의 방어구: 깃발 오라 강도");
    body("base.Heroic_Armour", 20.0);
    plant("영웅의 방어구");
    custom([](RE::PlayerCharacter*) { CompareShowcaseStrikes("영웅의 방어구", "전쟁 깃발"); });
    script.Dismiss();
    wait(3.0f);

    // ---- 무기 옵션이 원본 타격에 들어가는지(결정 554) ----
    // 같은 곤봉을 옵션 없이, 물리 증가로, 물리·냉기·공격 속도로, 치명타로 바꿔 들고 때린다. 냉기는 화염과 달리 지속 피해를 남기지 않는다.
    const Affixes physicalMods{ { "affix.LocalIncreasedPhysicalDamagePercent4", Core::Gen1AffixType::Prefix, { 100.0 } } };
    const Affixes mixedMods{ physicalMods.front(), { "affix.LocalAddedColdDamage8", Core::Gen1AffixType::Prefix, { 53.0, 80.0 } },
        { "affix.LocalIncreasedAttackSpeed5", Core::Gen1AffixType::Suffix, { 18.0 } } };
    const Affixes criticalMods{ { "affix.LocalCriticalStrikeChance6", Core::Gen1AffixType::Suffix, { 5.0 } },
        { "affix.LocalCriticalMultiplier6", Core::Gen1AffixType::Suffix, { 25.0 } } };
    struct Trial { const char* name; Affixes mods; bool cold = false, crit = false; };
    const std::vector<Trial> trials{ { "", {} }, { ": 물리 증가", physicalMods }, { ": 물리·냉기·속도", mixedMods, true }, { ": 치명타", criticalMods, false, true } };
    const auto compareTrials = [&](const std::string& from) {
        custom([from, trials](RE::PlayerCharacter*) {
            for (const auto& trial : trials) if (*trial.name) CompareShowcaseStrikes(from + trial.name, from);
        });
    };
    // 목걸이의 공격 고정 피해는 연결한 공격에만 들어간다. 끼워 두면 연결했는지가 피해로도 갈린다.
    const auto necklace = [&] {
        custom([](RE::PlayerCharacter* p) {
            (void)WearShowcaseGear(p, Slot::Amulet, kShowcaseNecklaces, "base.Azure_Amulet", std::nullopt,
                Affixes{ { "affix.AddedPhysicalDamage9", Core::Gen1AffixType::Prefix, { 19.0, 32.0 } } });
        });
        wait(0.6f);
    };
    // 입력 배정만 비우면 맞는 젬이 든 칸이 저절로 연결된다(Core::ResolveInput). 연결을 끊으려면 칸의 젬까지 뺀다.
    const auto connect = [&](Core::SkillInputSlot input, std::uint8_t slot, Core::NativeAttackKind attack, Core::SkyrimWeaponKind held, bool connected) {
        custom([=](RE::PlayerCharacter*) {
            if (connected) SetShowcaseGem(slot, Core::FormatAttackBindingId(attack), 1, kGearLevel);
            SaveLoad::UpdateState([=](PersistentState& st) {
                if (!connected) {
                    for (auto& each : st.slots)
                        if (each.occupied && Core::SaveRecord::CanAssignGemToInput(input, each.gem.gemId, g_dataPack)) each = { .slotIndex = each.slotIndex };
                }
                st.inputAssignments[static_cast<std::size_t>(input)] = connected ? slot : Core::kUnassignedSkillSlot;
            });
            (void)RefreshShowcaseStats();
            const auto state = SaveLoad::GetStateCopy();
            const auto found = Core::ResolveInput(state.inputAssignments, state.slots, input, { held }, {}, *g_dataPack).slotIndex;
            if (found != (connected ? std::optional{ slot } : std::nullopt))
                ShowcaseFailed(std::format("무기 옵션: 연결 {}이어야 하는데 연결된 칸 {}", connected, found ? static_cast<int>(*found) : -1));
        });
        wait(0.3f);
    };
    script.Title("무기 옵션: 평타");
    script.Enemy(Foe::Near);
    custom([](RE::PlayerCharacter*) {
        const auto foe = ShowcaseScript::NearFoe();
        const auto profile = foe ? MonsterRuntime::GetProfileCopy(foe->GetFormID()) : std::nullopt;
        if (profile) ShowcaseFailed("무기 옵션: 견줄 적이 승격되어 저항이 있음");
    });
    necklace();
    for (const bool connected : { false, true }) {
        const std::string from = connected ? "연결한 평타" : "연결하지 않은 평타";
        connect(Core::SkillInputSlot::NormalAttack, kStrikeSlot, Core::NativeAttackKind::MeleeStrike, Core::SkyrimWeaponKind::OneHandMace, connected);
        for (const auto& trial : trials) {
            weapon(maces, "base.Wooden_Club", std::nullopt, trial.mods);
            beginCold();
            strikes(from + trial.name, 2, { .connected = connected, .crit = trial.crit });
            expectCold(from + trial.name, trial.cold);
        }
        compareTrials(from);
    }
    for (const auto& trial : { trials[0], trials[2] }) {
        weapon(maces, "base.Wooden_Club", std::nullopt, trial.mods);
        beginCold();
        strikes(std::string("강공격") + trial.name, 2, { .connected = false, .power = true });
        expectCold(std::string("강공격") + trial.name, trial.cold);
    }
    // 왼손 공격은 왼손 무기의 옵션만 받는다. 오른손에는 옵션 없는 곤봉을 든다.
    for (const auto& trial : { trials[0], trials[2] }) {
        custom([](RE::PlayerCharacter* p) { TakeOffShowcaseGear(p, Slot::OffHand); });
        weapon(maces, "base.Wooden_Club");
        custom([=](RE::PlayerCharacter* p) { (void)WearShowcaseGear(p, Slot::OffHand, maces, "base.Wooden_Club", std::nullopt, trial.mods); });
        wait(1.2f);
        script.Draw();
        beginCold();
        strikes(std::string("왼손 공격") + trial.name, 2, { .left = true });
        expectCold(std::string("왼손 공격") + trial.name, trial.cold);
    }
    custom([](RE::PlayerCharacter* p) {
        CompareShowcaseStrikes("연결한 평타", "연결하지 않은 평타");
        CompareShowcaseStrikes("강공격: 물리·냉기·속도", "강공격");
        CompareShowcaseStrikes("왼손 공격: 물리·냉기·속도", "왼손 공격");
        TakeOffShowcaseGear(p, Slot::OffHand);
        TakeOffShowcaseGear(p, Slot::Amulet);
    });
    script.Dismiss();

    // ---- 근접 타격 범위 ----
    // 멈춰 선 적의 팔이 뻗은 정도가 적마다 달라, 한 적을 세워 두고 나무 곤봉으로 앞뒤를 재어 견준다.
    // AI를 끈 적은 옮겨도 충돌체와 모습이 제때 따라오지 않는다. 적은 그대로 두고 플레이어가 물러난다.
    const auto reach = [&](const std::string& name, const char* baseId, const std::string& from = {}) {
        weapon(maces, baseId);
        custom([name](RE::PlayerCharacter*) {
            g_gear.numbers[name] = 0.0;
            g_gear.misses = 0;
            g_gear.extended = MeleeReachRuntime::GetCounts().extended;
        });
        // 세 번 잇달아 빗나가면 그 무기의 끝을 지난 것이다.
        const auto beyond = [] { return g_gear.misses >= 3; };
        const auto tooClose = [from](float distance) { return !from.empty() && distance < g_gear.numbers[from] - 20.0; };
        const auto series = list.size();
        // 엔진의 거리 검사는 Precision의 충돌체보다 가까운 곳까지만 닿는다.
        for (float distance = MeleeReachRuntime::GetCounts().precision ? 200.0f : 130.0f; distance <= 420.0f; distance += 10.0f) {
            const auto first = list.size();
            swing([distance](RE::PlayerCharacter* p) {
                auto at = SpellsPointAtYaw(g_showcase.home, g_showcase.yaw, ShowcaseScript::kReach - distance, 0.0f, 120.0f);
                const float ground = ProjectileRuntime::GroundZ(p, at);
                at.z = std::isfinite(ground) ? ground : g_showcase.home.z;
                p->SetPosition(at, true);
                p->SetAngle({ 0.06f, 0.0f, g_showcase.yaw });
                g_gear.swingFrom = at;
                const auto foe = ShowcaseScript::NearFoe();
                if (!foe) return;
                g_gear.healthBefore = BowHealth::Read(foe.get());
                g_gear.swingExtended = MeleeReachRuntime::GetCounts().extended;
            });
            custom([name, distance](RE::PlayerCharacter* p) {
                const auto foe = ShowcaseScript::NearFoe();
                if (!foe) return;
                const float lost = g_gear.peak;
                if (lost > 0.0f) g_gear.numbers[name] = std::max<double>(g_gear.numbers[name], distance);
                g_gear.misses = lost > 0.0f ? 0 : g_gear.misses + 1;
                LogShowcaseGear(std::format("{}: 거리 {:.0f}, 피해 {:.1f}, 늘어난 구간의 적중 {}, 공격이 나아간 거리 {:.0f}, 적대 {}.", name, distance, lost,
                    MeleeReachRuntime::GetCounts().extended - g_gear.swingExtended, p->GetPosition().GetDistance(g_gear.swingFrom), foe->IsHostileToActor(p)));
            });
            for (auto i = first; i < list.size(); ++i)
                list[i].skipIf = [=, own = list[i].skipIf] { return tooClose(distance) || (own && own()); };
        }
        for (auto i = series; i < list.size(); ++i)
            list[i].skipIf = [=, own = list[i].skipIf] { return beyond() || (own && own()); };
        custom([name](RE::PlayerCharacter*) {
            const auto counts = MeleeReachRuntime::GetCounts();
            LogShowcaseGear(std::format("{}: 맞은 가장 먼 거리 {:.0f}, 늘어난 구간의 적중 {}, 막은 중복 {}, 충돌체 길이 {:.0f}·반지름 {:.1f}, Precision {}.", name, g_gear.numbers[name],
                counts.extended - g_gear.extended, counts.blockedRepeats, counts.capsuleLength, counts.capsuleRadius, counts.precision));
        });
    };
    script.Title("타격 범위: 가시 박힌 곤봉");
    script.Enemy(Foe::Near);
    reach("범위 견주기", "base.Wooden_Club");
    reach("가시 박힌 곤봉", "base.Spiked_Club", "범위 견주기");
    reach("범위 다시 견주기", "base.Wooden_Club", "범위 견주기");
    custom([](RE::PlayerCharacter*) {
        const auto [least, most] = std::minmax(g_gear.numbers["범위 견주기"], g_gear.numbers["범위 다시 견주기"]);
        const double spiked = g_gear.numbers["가시 박힌 곤봉"];
        // 나무 곤봉이 한 번도 맞지 않았으면 견줄 것이 없다.
        if (least <= 0.0 || spiked <= most) ShowcaseFailed(std::format("가시 박힌 곤봉의 거리 {:.0f}, 나무 곤봉 {:.0f}과 {:.0f}", spiked, least, most));
    });
    custom([](RE::PlayerCharacter* p) { p->SetPosition(g_showcase.home, true); });
    script.Dismiss();

    // ---- 원본 타격의 지속 피해와 흡수(결정 553) ----
    // 한 번 때린 뒤 중독이 준 피해와 플레이어가 흡수한 생명을 잰다. 고치기 전 계산으로는 둘 다 레벨 90에서 약 40배다.
    script.Title("원본 타격: 중독과 흡수");
    script.Enemy(Foe::Near);
    body("base.Havoc_Raiment");
    custom([](RE::PlayerCharacter* p) {
        (void)WearShowcaseGear(p, Slot::MainHand, std::vector<RE::FormID>{ kIronMaceId }, "base.Wooden_Club", std::nullopt,
            { { "affix.LifeLeechLocal2", Core::Gen1AffixType::Suffix, { 6.5 } } });
        SaveLoad::UpdateState([](PersistentState& st) {
            st.slots[kStrikeSlot].gem.socketedGems = { { .instanceId = st.nextGemInstanceId++, .gemId = "sup.Poison1", .level = 1 } };
        });
        (void)RefreshShowcaseStats();
        if (const auto foe = ShowcaseScript::NearFoe()) AilmentRuntime::SetAilmentRollTargetForTest(foe->GetFormID(), Core::AilmentKind::Poison);
        CombatHooks::SetTestCritOverride(0);
    });
    wait(1.2f);
    script.Draw();
    const auto playerLife = [] { return RE::PlayerCharacter::GetSingleton()->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth); };
    const auto woundPlayer = [=](RE::PlayerCharacter* p) {
        p->AsActorValueOwner()->DamageActorValue(RE::ActorValue::kHealth, playerLife() - p->GetActorValueMax(RE::ActorValue::kHealth) * 0.7f);
        g_gear.before = playerLife();
    };
    custom([=](RE::PlayerCharacter* p) {
        auto* values = p->AsActorValueOwner();
        const float rate = values->GetActorValue(RE::ActorValue::kHealRate);
        g_gear.numbers["생명 재생"] = rate;
        values->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealRate, -rate);
        g_showcase.keepWound = true;
        woundPlayer(p);
    });
    wait(5.0f);
    custom([=](RE::PlayerCharacter* p) {
        g_gear.numbers["저절로 찬 생명"] = playerLife() - g_gear.before;
        g_gear.numbers["첫 타격"] = 0.0;
        woundPlayer(p);
    });
    const auto firstLoss = [](RE::PlayerCharacter*) {
        const auto foe = ShowcaseScript::NearFoe();
        auto& first = g_gear.numbers["첫 타격"];
        if (foe && first <= 0.0) first = std::max(0.0f, BowHealth::Read(foe.get()).LostSince(g_gear.healthBefore));
    };
    custom([](RE::PlayerCharacter* p) {
        HoldShowcaseFacing(p);
        if (const auto foe = ShowcaseScript::NearFoe()) g_gear.healthBefore = BowHealth::Read(foe.get());
    });
    for (int i = 0; i < 4; ++i) {
        list.push_back({ .kind = K::Tap, .right = true, .skipIf = attacking });
        list.push_back({ .kind = K::Wait, .value = 0.6f, .run = firstLoss, .skipIf = attacking, .until = attacking });
    }
    wait(5.0f, firstLoss);
    custom([=](RE::PlayerCharacter* p) {
        CombatHooks::SetTestCritOverride(-1);
        AilmentRuntime::SetAilmentRollTargetForTest(0, Core::AilmentKind::Count);
        g_showcase.facing.reset();
        g_showcase.keepWound = false;
        p->AsActorValueOwner()->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealRate,
            static_cast<float>(g_gear.numbers["생명 재생"]));
        const auto foe = ShowcaseScript::NearFoe();
        const auto snap = stats();
        const double hit = g_gear.numbers["첫 타격"];
        if (!foe || !snap || hit <= 0.0) return ShowcaseFailed(std::format("원본 타격이 빗나감({})", DescribeShowcaseAim(p)));
        const double poison = BowHealth::Read(foe.get()).LostSince(g_gear.healthBefore) - hit;
        const double healed = playerLife() - g_gear.before - g_gear.numbers["저절로 찬 생명"];
        const double dealtPoe = hit / SkillExecution::GetDifficultyMultiplier(false) / Core::ConvertOffenseHit(1.0, snap->exileLevel, *g_dataPack, *g_config);
        const double leeched = std::min(dealtPoe * 0.065 / snap->poeMaxLife, Core::kLeechMaxInstanceFraction) * p->GetActorValueMax(RE::ActorValue::kHealth);
        LogShowcaseGear(std::format("레벨 {} 타격 {:.1f}, 중독 {:.1f}({:.2f}배), 흡수 {:.1f}(기대 {:.1f}), 저절로 찬 생명 {:.1f}.", snap->exileLevel, hit, poison,
            poison / hit, healed, leeched, g_gear.numbers["저절로 찬 생명"]));
        // 방어도가 타격만 줄이므로 중독의 몫은 원래 비율보다 클 수 있다.
        if (poison <= 0.0 || poison > hit * 2.0) ShowcaseFailed(std::format("원본 타격 {:.1f}의 중독 피해 {:.1f}", hit, poison));
        if (g_gear.numbers["저절로 찬 생명"] > leeched * 0.25) ShowcaseFailed("맞기 전에 생명이 저절로 차서 흡수를 잴 수 없음");
        else if (healed <= leeched * 0.5 || healed > leeched * 2.0) ShowcaseFailed(std::format("원본 타격의 흡수 {:.1f}(기대 {:.1f})", healed, leeched));
        SaveLoad::UpdateState([](PersistentState& st) { st.slots[kStrikeSlot].gem.socketedGems.clear(); });
        TakeOffShowcaseGear(p, Slot::MainHand);
        (void)RefreshShowcaseStats();
        RestorePlayerVitals(p, true, true);
    });
    rest();
    script.Dismiss();

    // ---- 저주 ----
    script.Title("존경받는 법의: 저주 면역");
    script.Enemy(Foe::Near);
    body("base.Havoc_Raiment");
    custom([](RE::PlayerCharacter*) {
        SetPlayerGodModeFlag(false);  // 무적이면 해로운 효과가 걸리지 않는다. Dismiss가 되돌린다
        using Value = RE::ActorValue;
        g_gear.curses = { MakeShowcaseCurse(Value::kResistFire), MakeShowcaseCurse(Value::kResistFire, Value::kCarryWeight),
            MakeShowcaseCurse(Value::kCarryWeight, Value::kResistFire) };
        LogKnownCurses();
    });
    // 저주인 화염 저항은 left만큼만 줄고, 저주가 아닌 소지 무게는 그대로 줄어야 한다.
    const auto curse = [&](const std::string& name, double left) {
        for (std::size_t i = 0; i < g_gear.curses.size(); ++i) {
            custom([i](RE::PlayerCharacter* p) { CastShowcaseCurse(p, g_gear.curses[i]); });
            wait(0.8f);
            custom([=](RE::PlayerCharacter* p) {
                const auto& cast = g_gear.curses[i];
                const auto lost = EndShowcaseCurse(p, cast);
                LogShowcaseGear(std::format("{}, 주문 {}: 능력치 {:.1f}과 {:.1f}, 감소 {:.2f}와 {:.2f}, 약하게 한 저주 {}개.", name, i + 1, cast.from[0], cast.from[1],
                    lost[0], lost[1], CombatHooks::CursesReduced() - g_gear.cursesReduced));
                for (std::size_t value = 0; value < lost.size(); ++value) {
                    if (cast.values[value] == RE::ActorValue::kNone) continue;
                    const double expected = kShowcaseCurse * (value == 0 ? 1.0 : kShowcaseCurseSecond) * (cast.values[value] == RE::ActorValue::kResistFire ? left : 1.0);
                    if (std::abs(lost[value] - expected) > 0.2)
                        ShowcaseFailed(std::format("{}, 주문 {}: {}번째 능력치 감소 {:.2f}(기대 {:.1f})", name, i + 1, value + 1, lost[value], expected));
                }
            });
            wait(0.6f);
        }
    };
    curse("저주 견주기", 1.0);
    body("base.Revered_Vestments");
    curse("존경받는 법의", 0.0);
    body("base.Havoc_Raiment");
    custom([](RE::PlayerCharacter* p) { AilmentRuntime::CreateConsecratedGround(p, CombatHooks::CombatGeneration()); });
    wait(0.3f);
    curse("신성화 지대", 0.5);
    script.Dismiss();

    // ---- 소환수 제한과 공물 ----
    const auto summon = [&](const std::string& name, std::size_t expected) {
        for (int i = 0; i < 3; ++i) {
            custom([](RE::PlayerCharacter* p) { SummonForShowcase(p); });
            wait(1.6f);
        }
        custom([=](RE::PlayerCharacter* p) {
            const auto count = ShowcaseMinions(p).size();
            LogShowcaseGear(std::format("{}: 셋을 불러 {}마리.", name, count));
            if (count != expected) ShowcaseFailed(std::format("{}: 소환수 {}마리(기대 {})", name, count, expected));
        });
    };
    script.Title("까마귀 외투: 일시적 소환수 제한");
    summon("소환수 견주기", 1);
    body("base.Corvus_Mantle", 2.0);
    summon("까마귀 외투", 3);

    const auto spellDamage = [=] {
        const auto snap = stats();
        return snap && !snap->slotStats[1].damageSources.empty() ? snap->slotStats[1].damageSources.front().hitDamage.TotalAverage() : 0.0;
    };
    const auto offer = [&](const std::string& name) {
        custom([](RE::PlayerCharacter*) { SetShowcaseGem(1, "gem.Fireball", kGemLevel, kGearLevel); });
        power(Core::kSoulOfferingGemId, false);
        custom([=](RE::PlayerCharacter* p) {
            g_gear.before = spellDamage();
            const auto minions = ShowcaseMinions(p);
            if (minions.empty()) return ShowcaseFailed(std::format("{}: 바칠 소환수가 없음", name));
            g_gear.second = minions.front()->GetHandle();
            AimPlayerAtPoint(p, SpellsActorCenter(minions.front().get()));
            HoldShowcaseFacing(p);
        });
        wait(0.2f);
        shout();
        const auto offered = [] { return SkillBuffRuntime::GetView().offeringSeconds > 0.0; };
        until(1.0f, offered);
        custom([=](RE::PlayerCharacter* p) {
            g_showcase.facing.reset();
            const auto minion = g_gear.second.get();
            if (!minion) return;
            RE::NiPoint3 origin, dir;
            ProjectileRuntime::ComputePlayerAim(p, origin, dir);
            const auto to = SpellsActorCenter(minion.get()) - origin;
            const float cosine = to.Dot(dir) / std::max(to.Length() * dir.Length(), 1.0f);
            LogShowcaseGear(std::format("{}: 누른 뒤 {:.2f}초, 소환수까지 {:.0f}, 조준선과 {:.0f}도.", name,
                std::chrono::duration<double>(Clock::now() - g_gear.shoutPressed).count(), to.Length(),
                std::acos(std::clamp(cosine, -1.0f, 1.0f)) * 180.0f / std::numbers::pi_v<float>));
            if (!offered()) LogShowcaseGear(std::format("{}: 공물이 걸리지 않음, {}.", name, DescribeShowcaseVoice(p)));
            // 조준은 파워가 나가는 순간에 잡힌다. 걸린 뒤에 돌아 말뚝이 몸에 가리지 않게 화면 오른쪽에 둔다.
            p->SetAngle({ 0.06f, 0.0f, p->GetAngleZ() - 0.38f });
        });
        wait(1.3f);
        custom([=](RE::PlayerCharacter*) {
            const auto view = SkillBuffRuntime::GetView();
            const double now = spellDamage();
            g_gear.numbers[name] = g_gear.before > 0.0 ? now / g_gear.before : 0.0;
            LogShowcaseGear(std::format("{}: 남은 {:.1f}초, 소환수 {:08X}, 화염구 피해 {:.1f} → {:.1f}({:.3f}배).", name, view.offeringSeconds, view.offeringMinion,
                g_gear.before, now, g_gear.numbers[name]));
            if (view.offeringSeconds <= 0.0 || g_gear.numbers[name] <= 1.0) ShowcaseFailed(std::format("{}: 공물 {:.1f}초, 주문 {:.3f}배", name, view.offeringSeconds, g_gear.numbers[name]));
            // 꿰인 소환수가 제자리에 묶이는지 다음 1초 동안 본다.
            if (const auto* minion = RE::TESForm::LookupByID<RE::Actor>(view.offeringMinion)) g_gear.arrowFrom = minion->GetPosition();
            g_gear.arrowFar = 0.0f;
        });
        wait(1.0f, [](RE::PlayerCharacter*) {
            if (const auto* minion = RE::TESForm::LookupByID<RE::Actor>(SkillBuffRuntime::GetView().offeringMinion))
                g_gear.arrowFar = std::max(g_gear.arrowFar, minion->GetPosition().GetDistance(g_gear.arrowFrom));
        });
        custom([=](RE::PlayerCharacter*) {
            LogShowcaseGear(std::format("{}: 꿰인 소환수가 1초 동안 움직인 거리 {:.1f}.", name, g_gear.arrowFar));
            if (g_gear.arrowFar > 12.0f) ShowcaseFailed(std::format("{}: 꿰인 소환수가 {:.0f} 움직임", name, g_gear.arrowFar));
        });
    };
    script.Title("영혼 공물");
    // 겨누지 않은 소환수에게는 걸리지 않고 비용도 들지 않는다. 모든 소환수에게서 가장 먼 쪽을 본다.
    power(Core::kSoulOfferingGemId, false);
    custom([](RE::PlayerCharacter* p) {
        constexpr int kDirections = 24;
        const auto minions = ShowcaseMinions(p);
        float apart = -1.0f, yaw = 0.0f;
        for (int i = 0; i < kDirections; ++i) {
            const float look = static_cast<float>(i) * 2.0f * std::numbers::pi_v<float> / kDirections;
            float least = std::numbers::pi_v<float>;
            for (const auto& minion : minions) {
                const auto to = minion->GetPosition() - p->GetPosition();
                const float dot = (to.x * std::sin(look) + to.y * std::cos(look)) / std::max(std::hypot(to.x, to.y), 1.0f);
                least = std::min(least, std::acos(std::clamp(dot, -1.0f, 1.0f)));
            }
            if (least > apart) apart = least, yaw = look;
        }
        p->SetAngle({ -0.35f, 0.0f, yaw });
        g_gear.numbers["돌아선 각도"] = apart * 180.0 / std::numbers::pi;
        g_gear.before = p->AsActorValueOwner()->GetActorValue(RE::ActorValue::kMagicka);
        if (minions.empty() || g_gear.numbers["돌아선 각도"] < 80.0) ShowcaseFailed(std::format("소환수 {}마리에게서 돌아선 각도 {:.0f}", minions.size(), g_gear.numbers["돌아선 각도"]));
    });
    wait(0.2f);
    shout();
    wait(0.6f);
    custom([](RE::PlayerCharacter* p) {
        const auto view = SkillBuffRuntime::GetView();
        const double spent = g_gear.before - p->AsActorValueOwner()->GetActorValue(RE::ActorValue::kMagicka);
        LogShowcaseGear(std::format("소환수에게서 {:.0f}도 돌아서서 쓴 공물: 남은 {:.1f}초, 든 매지카 {:.1f}.", g_gear.numbers["돌아선 각도"], view.offeringSeconds, spent));
        if (view.offeringSeconds > 0.0 || spent > 0.5) ShowcaseFailed(std::format("겨누지 않은 공물 {:.1f}초, 든 매지카 {:.1f}", view.offeringSeconds, spent));
    });
    // 거절된 지 2초 안에 다시 쓴다. 엔진의 하급 파워 대기(3초)가 남아 있으면 여기서 말없이 거절된다.
    offer("영혼 공물");
    custom([](RE::PlayerCharacter*) {
        if (auto* minion = RE::TESForm::LookupByID<RE::Actor>(SkillBuffRuntime::GetView().offeringMinion)) minion->KillImmediate();
    });
    wait(0.6f);
    custom([](RE::PlayerCharacter*) {
        const auto view = SkillBuffRuntime::GetView();
        if (view.offeringSeconds > 0.0) ShowcaseFailed(std::format("소환수가 죽은 뒤에도 공물이 {:.1f}초 남음", view.offeringSeconds));
    });
    wait(1.5f);
    script.Title("혼란의 의복: 공물 버프 효과");
    body("base.Havoc_Raiment", 30.0);
    custom([](RE::PlayerCharacter* p) { if (ShowcaseMinions(p).empty()) SummonForShowcase(p); });
    wait(2.0f);
    offer("혼란의 의복");
    custom([](RE::PlayerCharacter*) {
        const double plain = g_gear.numbers["영혼 공물"], more = g_gear.numbers["혼란의 의복"];
        if (more <= plain) ShowcaseFailed(std::format("혼란의 의복 공물 {:.3f}배, 입지 않았을 때 {:.3f}배", more, plain));
    });
    wait(4.0f);
    custom([](RE::PlayerCharacter* p) {
        for (const auto& minion : ShowcaseMinions(p)) minion->KillImmediate();
    });
    wait(1.0f);

    // ---- 활과 징표 ----
    const auto draw = [&](const std::vector<RE::FormID>& forms, const char* baseId, RE::FormID ammoId, std::optional<double> value = std::nullopt,
        Affixes affixes = {}) {
        custom([=](RE::PlayerCharacter* p) {
            (void)WearShowcaseGear(p, Slot::MainHand, forms, baseId, value, affixes);
            if (auto* ammo = RE::TESForm::LookupByID<RE::TESAmmo>(ammoId)) p->AddObjectToContainer(ammo, nullptr, 40, nullptr);
        });
        wait(1.2f);
        // 무기를 바꾸면 끼고 있던 화살이 벗겨진다. 이미 낀 화살을 다시 끼워도 벗겨지므로, 무기를 든 뒤에 보고 끼운다.
        custom([=](RE::PlayerCharacter* p) {
            auto* ammo = RE::TESForm::LookupByID<RE::TESAmmo>(ammoId);
            auto* equip = RE::ActorEquipManager::GetSingleton();
            if (ammo && equip && p->GetCurrentAmmo() != ammo) equip->EquipObject(p, ammo, nullptr, 40, nullptr, false, true, false, true);
        });
        wait(0.8f);
        script.Draw();
        wait(2.0f);
        custom([=](RE::PlayerCharacter* p) {
            const auto* process = p->GetActorRuntimeData().currentProcess;
            const auto* hands = process ? process->middleHigh : nullptr;
            const auto* held = p->GetEquippedObject(false);
            const auto snap = stats();
            const auto state = p->AsActorState()->GetWeaponState();
            const bool matches = snap && held && EquipmentSync::MatchesRangedEffects(p, held->GetFormID(), snap->weaponLocal[kMain]);
            LogShowcaseGear(std::format("{}: 무기 {:08X}, 탄약 {:08X}, 무기 상태 {}, 엔진 기록 오른손 {} 두 손 {}, 고정 옵션의 무기와 일치 {}.", baseId, held ? held->GetFormID() : 0,
                p->GetCurrentAmmo() ? p->GetCurrentAmmo()->GetFormID() : 0, static_cast<int>(state), hands && hands->rightHand, hands && hands->bothHands, matches));
            if (state != RE::WEAPON_STATE::kDrawn || !p->GetCurrentAmmo() || !matches) ShowcaseFailed(std::format("{}: 쏠 준비가 되지 않음", baseId));
        });
    };
    // 활을 끝까지 당겨 쏜다. aim은 쏘기 직전에 조준한다.
    const auto loose = [&](float hold, float after, Act aim, Act each = {}, std::function<bool()> skipIf = {}) {
        const auto first = list.size();
        custom([aim](RE::PlayerCharacter* p) {
            Bow::Begin(p);
            g_gear.shotCursor = Bow::Cursor();
            g_gear.arrow = 0;
            g_gear.arrowFar = 0.0f;
            aim(p);
            HoldShowcaseFacing(p);
        });
        list.push_back({ .kind = K::Hold, .value = hold, .right = true });
        wait(after, std::move(each));
        custom([](RE::PlayerCharacter*) { g_showcase.facing.reset(); });
        if (skipIf) for (auto i = first; i < list.size(); ++i) list[i].skipIf = skipIf;
    };
    const auto atFoe = [](RE::PlayerCharacter* p) {
        if (const auto foe = ShowcaseScript::NearFoe()) AimPlayerAtPoint(p, SpellsActorCenter(foe.get()));
    };
    const auto launches = [] {
        return std::ranges::count_if(Bow::EventsSince(g_gear.shotCursor), [](const Bow::Entry& e) {
            return e.arrow && ((e.kind == Bow::Kind::Launch && e.bound) || e.kind == Bow::Kind::ChildLaunch);
        });
    };
    const auto flight = [&](const std::string& name) {
        loose(2.2f, 6.0f, [](RE::PlayerCharacter* p) { p->SetAngle({ -0.6f, 0.0f, g_showcase.yaw }); }, [](RE::PlayerCharacter*) {
            if (g_gear.arrow == 0) {
                for (const auto& e : Bow::EventsSince(g_gear.shotCursor)) {
                    if (e.kind != Bow::Kind::Launch || !e.arrow || !e.handle) continue;
                    g_gear.arrow = e.handle;
                    g_gear.arrowFrom = { e.origin[0], e.origin[1], e.origin[2] };
                }
            }
            const auto arrow = g_gear.arrow ? RE::TESObjectREFR::LookupByHandle(g_gear.arrow) : nullptr;
            if (arrow && !arrow->IsDeleted()) g_gear.arrowFar = std::max(g_gear.arrowFar, arrow->GetPosition().GetDistance(g_gear.arrowFrom));
        });
        custom([name](RE::PlayerCharacter* p) {
            Bow::End(p);
            g_gear.numbers[name] = g_gear.arrowFar;
            LogShowcaseGear(std::format("{}: 화살이 날아간 거리 {:.0f}.", name, g_gear.arrowFar));
        });
    };
    script.Title("대궁: 투사체 사거리");
    custom([](RE::PlayerCharacter*) {
        SetShowcaseGem(kBowRootSlot, "gem.LightningArrow", kGemLevel, kGearLevel);
        SaveLoad::UpdateState([](PersistentState& st) { st.activeAuraMask = 0; });
    });
    body("base.Gladiator_Armour");
    draw(bows, "base.Heavy_Bow", kBowAmmo);
    flight("사거리 견주기");
    draw(bows, "base.Double_Limb_Bow", kBowAmmo);
    flight("대궁");
    custom([](RE::PlayerCharacter*) {
        const double plain = g_gear.numbers["사거리 견주기"], half = g_gear.numbers["대궁"];
        const double said = Core::ArrowRange(-50.0);
        if (half < said * 0.8 || half > said * 1.1 || plain < said * 1.2) ShowcaseFailed(std::format("날아간 거리 {:.0f}, 대궁 {:.0f}(기대 {:.0f})", plain, half, said));
    });
    // 전설 등급으로 담금질하면 품질 20%로 본다(결정 549).
    custom([=](RE::PlayerCharacter* p) {
        const auto item = std::ranges::find(g_gear.worn, Slot::MainHand, &WornShowcaseGear::slot);
        auto* form = item != g_gear.worn.end() ? RE::TESForm::LookupByID<RE::TESBoundObject>(item->form) : nullptr;
        auto* extra = form ? ItemTracker::FindExtraListByKey(p, form, item->key) : nullptr;
        if (!extra) return ShowcaseFailed("대궁: 담금질할 개체가 없음");
        if (auto* health = extra->GetByType<RE::ExtraHealth>()) health->health = 1.6f;
        else extra->Add(RE::BSExtraData::Create<RE::ExtraHealth>());
        if (auto* health = extra->GetByType<RE::ExtraHealth>()) health->health = 1.6f;
        const auto snap = RefreshShowcaseStats();
        const double quality = snap ? snap->weaponLocal[kMain].temperQualityPct : 0.0;
        LogShowcaseGear(std::format("대궁: 전설 등급 담금질의 품질 {:.1f}%.", quality));
        if (std::abs(quality - 20.0) > 0.5) ShowcaseFailed(std::format("대궁: 담금질 품질 {:.1f}%", quality));
    });

    // 앞의 적을 옵션만 다른 무기로 쏘아 견준다. 화살은 쏠 때의 무기로 맞는다.
    const auto shots = [&](const std::string& from, const std::vector<RE::FormID>& forms, const char* baseId, RE::FormID ammoId, float hold, float reload,
        bool connected) {
        for (const auto& trial : trials) {
            const auto label = from + trial.name;
            const Blow blow{ .connected = connected, .crit = trial.crit };
            draw(forms, baseId, ammoId, std::nullopt, trial.mods);
            beginCold();
            for (int i = 0; i < 2; ++i) {
                loose(hold, 2.0f, [=](RE::PlayerCharacter* p) {
                    CombatHooks::SetTestCritOverride(blow.crit ? 1 : 0);
                    freshFoe();
                    g_gear.peak = 0.0f;
                    atFoe(p);
                }, watchLoss);
                custom([=](RE::PlayerCharacter* p) {
                    Bow::End(p);
                    CombatHooks::SetTestCritOverride(-1);
                    const auto foe = ShowcaseScript::NearFoe();
                    if (g_gear.peak > 0.0f && foe) g_gear.struck[label].blows.push_back({ g_gear.peak, foe->AsActorValueOwner()->GetActorValue(RE::ActorValue::kDamageResist) });
                    else ShowcaseFailed(std::format("{}: 빗나감({})", label, DescribeShowcaseAim(p)));
                    g_gear.struck[label].factor = hitFactor(false, blow);
                });
                wait(reload);
            }
            expectCold(label, trial.cold);
        }
        compareTrials(from);
    };
    script.Title("무기 옵션: 활과 석궁");
    script.Enemy(Foe::Near);
    custom([](RE::PlayerCharacter* p) {
        if (const auto foe = ShowcaseScript::NearFoe()) g_showcase.pinnedAt = ShowcaseScript::StandAt(p, foe.get(), 260.0f);
    });
    necklace();
    connect(Core::SkillInputSlot::BowRelease, kBowRootSlot, Core::NativeAttackKind::BowShot, Core::SkyrimWeaponKind::Bow, false);
    shots("연결하지 않은 활", bows, "base.Heavy_Bow", kBowAmmo, 2.2f, 0.5f, false);
    if (!crossbows.empty() && !bolts.empty())
        shots("연결하지 않은 석궁", crossbows, "base.Makeshift_Crossbow", bolts.front(), kCrossbowTriggerSec, 3.5f, false);
    connect(Core::SkillInputSlot::BowRelease, kBowRootSlot, Core::NativeAttackKind::BowShot, Core::SkyrimWeaponKind::Bow, true);
    shots("연결한 활", bows, "base.Heavy_Bow", kBowAmmo, 2.2f, 0.5f, true);
    custom([](RE::PlayerCharacter* p) {
        CompareShowcaseStrikes("연결한 활", "연결하지 않은 활");
        TakeOffShowcaseGear(p, Slot::Amulet);
        SetShowcaseGem(kBowRootSlot, "gem.LightningArrow", kGemLevel, kGearLevel);
    });
    script.Dismiss();

    script.Title("이중날개 활: 추가 반복");
    script.Enemy(Foe::Near);
    custom([](RE::PlayerCharacter* p) {
        if (const auto foe = ShowcaseScript::NearFoe()) g_showcase.pinnedAt = ShowcaseScript::StandAt(p, foe.get(), 380.0f);
    });
    // 반복 확률은 25%까지다. 되풀이가 나올 때까지 쏘며, 24번을 쏘아도 나오지 않을 확률은 0.1%다.
    draw(bows, "base.Greatbow", kBowAmmo, 25.0);
    const auto repeated = [] { return g_gear.numbers["이중날개 활"] >= 2.0; };
    custom([](RE::PlayerCharacter*) { g_gear.numbers["이중날개 활"] = 0.0; });
    for (int i = 1; i <= 24; ++i) {
        loose(2.2f, 1.5f, atFoe, {}, repeated);
        list.push_back({ .kind = K::Custom, .run = [=](RE::PlayerCharacter* p) {
            const auto count = launches();
            Bow::End(p);
            g_gear.numbers["이중날개 활"] = static_cast<double>(count);
            LogShowcaseGear(std::format("이중날개 활: {}번째로 당겨 {}발.", i, count));
            if (count < 1 || count > 2) ShowcaseFailed(std::format("이중날개 활: 한 번 당겨 {}발", count));
        }, .skipIf = repeated });
    }
    custom([=](RE::PlayerCharacter*) { if (!repeated()) ShowcaseFailed("이중날개 활: 24번을 쏘아도 되풀이가 없음"); });

    script.Title("저격수의 징표");
    custom([](RE::PlayerCharacter* p) {
        const auto handle = SpawnNpcInFrontOfPlayer(p, kGemsTargetNpcId, 380.0f, 180.0f, 5000.0f, false);
        if (const auto actor = handle.get()) actor->EnableAI(false);
        g_gear.second = handle;
        g_melee.targets.insert(g_melee.targets.begin(), handle);
        ++g_showcase.crowdFrom;
    });
    wait(1.5f);
    custom([](RE::PlayerCharacter* p) {
        const auto actor = g_gear.second.get();
        if (!actor) return ShowcaseFailed("둘째 적을 세우지 못함");
        MakeProbeTargetsHostile(p, { g_gear.second });
        actor->EnableAI(false);
        actor->SetPosition(ShowcaseSpot(p, 380.0f, 180.0f - kShowcaseRight, 8.0f), true);
    });
    wait(0.5f);
    const auto atSecond = [](RE::PlayerCharacter* p) {
        if (const auto foe = g_gear.second.get()) AimPlayerAtPoint(p, SpellsActorCenter(foe.get()));
    };
    const auto mark = [&](Act aim) {
        custom(aim);
        wait(0.2f);
        shout();
        wait(0.8f);
    };
    const auto expectMarks = [&](const std::string& name, std::size_t expected) {
        custom([=](RE::PlayerCharacter*) {
            const auto view = SkillBuffRuntime::GetView();
            LogShowcaseGear(std::format("{}: 징표 {}개.", name, view.marks.size()));
            if (view.marks.size() != expected) ShowcaseFailed(std::format("{}: 징표 {}개(기대 {})", name, view.marks.size(), expected));
        });
    };
    const auto frenzy = [=] {
        const auto snap = stats();
        return snap ? static_cast<double>(snap->charges[static_cast<std::size_t>(Core::ChargeKind::Frenzy)]) : 0.0;
    };
    // 치명타로 고정하고 앞의 적을 쏘아 피해와 얻은 격분 충전을 적는다. kill이면 그 한 발에 죽게 한다.
    const auto critShot = [&](const std::string& name, bool kill = false) {
        loose(2.2f, 2.0f, [=](RE::PlayerCharacter* p) {
            CombatHooks::SetTestCritOverride(1);
            g_gear.before = frenzy();
            if (kill) WeakenShowcaseFoe();
            if (const auto foe = ShowcaseScript::NearFoe()) g_gear.healthBefore = BowHealth::Read(foe.get());
            atFoe(p);
        });
        custom([=](RE::PlayerCharacter* p) {
            Bow::End(p);
            CombatHooks::SetTestCritOverride(-1);
            const auto foe = ShowcaseScript::NearFoe();
            const bool marked = foe && SkillBuffRuntime::MarkCritBonusPct(foe->GetFormID()) > 0.0;
            g_gear.numbers[name] = foe ? BowHealth::Read(foe.get()).LostSince(g_gear.healthBefore) : 0.0;
            LogShowcaseGear(std::format("{}: 치명타 피해 {:.1f}, 처치 {}, 앞의 적에게 징표 {}, 격분 충전 {:.0f} → {:.0f}.", name, g_gear.numbers[name],
                foe && foe->IsDead(), marked, g_gear.before, frenzy()));
            if (marked) ShowcaseFailed(std::format("{}: 치명타가 징표를 소모하지 않음", name));
        });
    };
    // 앞에서 얻은 충전이 사라지기를 기다렸다가 징표를 걸고 쏜다. 징표를 터뜨린 치명타는 충전 하나를 준다.
    const auto discharge = [&] { until(20.0f, [=] { return frenzy() == 0.0; }); };
    const auto expectCharge = [&](const std::string& name) {
        custom([=](RE::PlayerCharacter*) {
            if (g_gear.before != 0.0 || frenzy() != 1.0) ShowcaseFailed(std::format("{}: 격분 충전 {:.0f} → {:.0f}(기대 0 → 1)", name, g_gear.before, frenzy()));
        });
    };
    // 활 공격의 치명타는 스킬 칸에 연결한 공격에서만 굴린다. 번개 화살을 그대로 둔다.
    draw(bows, "base.Greatbow", kBowAmmo, 0.0);
    critShot("징표 없는 치명타");
    power(Core::kSnipersMarkGemId, false);
    mark(atSecond);
    expectMarks("첫 징표", 1);
    wait(5.6f);  // 재사용 대기 6초
    mark(atFoe);
    expectMarks("제한 1에서 둘째 징표", 1);
    critShot("징표를 터뜨린 치명타");
    expectCharge("징표를 터뜨린 치명타");
    custom([](RE::PlayerCharacter*) {
        if (g_gear.numbers["징표를 터뜨린 치명타"] <= g_gear.numbers["징표 없는 치명타"] * 1.05) ShowcaseFailed(std::format("징표 치명타 {:.1f}, 징표 없이 {:.1f}",
            g_gear.numbers["징표를 터뜨린 치명타"], g_gear.numbers["징표 없는 치명타"]));
    });
    script.Title("질주자 조끼와 무거운 활: 징표 효과와 제한");
    body("base.Strider_Vest", 20.0);
    draw(bows, "base.Heavy_Bow", kBowAmmo);
    mark(atSecond);
    wait(5.6f);
    mark(atFoe);
    expectMarks("무거운 활", 2);
    draw(bows, "base.Greatbow", kBowAmmo, 0.0);
    wait(1.0f);
    mark(atFoe);  // 활을 바꿔 드는 동안 앞의 징표가 끝난다
    critShot("질주자 조끼의 징표 치명타");
    custom([](RE::PlayerCharacter*) {
        if (g_gear.numbers["질주자 조끼의 징표 치명타"] <= g_gear.numbers["징표를 터뜨린 치명타"] * 1.01) ShowcaseFailed(std::format("질주자 조끼 {:.1f}, 입지 않고 {:.1f}",
            g_gear.numbers["질주자 조끼의 징표 치명타"], g_gear.numbers["징표를 터뜨린 치명타"]));
    });
    script.Title("저격수의 징표: 처치한 치명타");
    wait(3.0f);  // 재사용 대기
    discharge();
    mark(atFoe);
    critShot("징표를 건 적을 처치한 치명타", true);
    expectCharge("징표를 건 적을 처치한 치명타");
    custom([](RE::PlayerCharacter*) { ExpectFoeDead("징표를 건 적"); });
    script.Dismiss();

    // ---- 파편 탄환 ----
    if (!crossbows.empty() && !bolts.empty()) {
        constexpr unsigned kFragments = 9;
        // may는 두 배가 될 수 있는 석궁이다. 그때는 한 번에 띄운 수를 numbers에 남긴다.
        const auto fragments = [&](const std::string& name, bool frozen, bool may = false, std::function<bool()> skipIf = {}) {
            const auto first = list.size();
            loose(kCrossbowTriggerSec, 2.5f, [=](RE::PlayerCharacter* p) {
                const auto foe = ShowcaseScript::NearFoe();
                if (foe && frozen) AilmentRuntime::ForceFreezeForTest(foe->GetFormID(), 30.0);
                if (foe) g_gear.healthBefore = BowHealth::Read(foe.get());
                g_gear.fragments = FragmentRuntime::GetCounts();
                atFoe(p);
            });
            custom([=](RE::PlayerCharacter* p) {
                Bow::End(p);
                const auto foe = ShowcaseScript::NearFoe();
                const auto now = FragmentRuntime::GetCounts();
                const auto& was = g_gear.fragments;
                const auto launched = now.launched - was.launched, landed = now.landed - was.landed, hits = now.hits - was.hits;
                const auto shatters = now.shatters - was.shatters;
                const float lost = foe ? BowHealth::Read(foe.get()).LostSince(g_gear.healthBefore) : 0.0f;
                LogShowcaseGear(std::format("{}: 띄운 파편 {}, 닿은 {}, 합친 적중 {}, 한 번에 가장 많이 {}, 폭발 {}(적중 {}), 피해 {:.1f}, 아직 얼어 있음 {}.", name,
                    launched, landed, hits, now.largest, shatters, now.shatterHits - was.shatterHits, lost, foe && AilmentRuntime::IsFrozen(foe->GetFormID())));
                g_gear.numbers[name] = static_cast<double>(launched);
                const bool counted = launched == kFragments || (may && launched == kFragments * 2 + 1);
                if (!counted || hits == 0 || landed < hits || lost <= 0.0f) ShowcaseFailed(std::format("{}: 파편 {}, 적중 {}, 피해 {:.1f}", name, launched, hits, lost));
                if (frozen ? shatters != 1 || (foe && AilmentRuntime::IsFrozen(foe->GetFormID())) : shatters != 0) ShowcaseFailed(std::format("{}: 폭발 {}번", name, shatters));
            });
            wait(3.5f);  // 장전
            if (skipIf) for (auto i = first; i < list.size(); ++i) list[i].skipIf = skipIf;
        };
        script.Title("파편 탄환");
        script.Enemy(Foe::Near);
        custom([](RE::PlayerCharacter* p) {
            SetShowcaseGem(kBowRootSlot, "gem.FragmentationRounds", kGemLevel, kGearLevel);
            if (const auto foe = ShowcaseScript::NearFoe()) g_showcase.pinnedAt = ShowcaseScript::StandAt(p, foe.get(), 260.0f);
        });
        draw(crossbows, "base.Makeshift_Crossbow", bolts.front());
        wait(2.0f);
        fragments("파편 탄환", false);
        fragments("얼린 적에게 파편 탄환", true);
        script.Title("신비로운 석궁: 파편 두 배");
        // 두 배가 될 확률은 20%까지다. 한 번 볼 때까지 쏘며, 30번을 쏘아도 나오지 않을 확률은 0.1%다.
        draw(crossbows, "base.Esoteric_Crossbow", bolts.front(), 20.0);
        wait(2.0f);
        const auto doubled = [] { return g_gear.numbers["신비로운 석궁"] > kFragments; };
        custom([](RE::PlayerCharacter*) { g_gear.numbers["신비로운 석궁"] = 0.0; });
        for (int i = 0; i < 30; ++i) fragments("신비로운 석궁", false, true, doubled);
        custom([=](RE::PlayerCharacter*) { if (!doubled()) ShowcaseFailed("신비로운 석궁: 30번을 쏘아도 두 배가 없음"); });
        script.Dismiss();
    } else {
        custom([](RE::PlayerCharacter*) { ShowcaseFailed("Dawnguard의 석궁과 볼트가 없음"); });
    }

    // ---- 스킬 패널 ----
    script.Title("스킬 패널의 깃발 표시");
    power(Core::kWarBannerGemId, true);
    fillGlory();
    custom([](RE::PlayerCharacter*) {
        try {
            const auto text = UiBridge::BuildPanelJsonForTestOnMainThread();
            const auto at = text.find("\"kind\":\"banner\"");
            LogShowcaseGear(std::format("패널 깃발 표시 {}.", at == std::string::npos ? std::string("없음") : text.substr(at > 160 ? at - 160 : 0, 260)));
            if (at == std::string::npos) ShowcaseFailed("패널에 깃발 상태가 없음");
        } catch (const json::exception& ex) {
            ShowcaseFailed(std::format("패널 자료를 읽지 못함: {}", ex.what()));
        }
    });
    wait(1.0f);
    return list;
}

// 패시브 트리를 열어 노드의 작동 표시를 녹화에 남긴다. 위치의 시작점 둘레에는 잠긴 노드가 있고,
// 레인저의 시작점 둘레에는 일부만 적용되는 노드와 효과가 없는 노드가 함께 있다.
std::vector<MeleeProbeAction> BuildTreeActions()
{
    ShowcaseScript script;
    // panelScript는 패널이 그려지기를 기다려 3초 뒤에 돌린다.
    const auto tree = [&](std::string classContentId, std::vector<std::uint32_t> allocated,
        std::string panelScript = {}, bool ascendancyPoint = false) {
        script.Title("패시브 트리: " + classContentId);
        script.Custom([classContentId, allocated, panelScript, ascendancyPoint](RE::PlayerCharacter*) {
            bool selected = false;
            SaveLoad::UpdateState([&](PersistentState& st) {
                st.tree.allocatedNodes.clear();
                const auto* cls = g_treeData ? g_treeData->FindClassByContentId(classContentId) : nullptr;
                if (!cls || !Core::PassiveTree::SelectClass(*g_treeData, st.tree, cls->id).ok) return;
                st.className = cls->name;
                st.tree.allocatedNodes = allocated;
                st.tree.ascendancyMilestonesBitmask = ascendancyPoint ? 1 : 0;
                selected = true;
            });
            if (!selected) return ShowcaseFailed(classContentId + " 클래스를 고르지 못함");
            g_showcase.panelUntil = Clock::now() + std::chrono::seconds(8);
            if (!panelScript.empty()) {
                g_showcase.panelScript = panelScript;
                g_showcase.panelScriptAt = Clock::now() + std::chrono::seconds(3);
            }
            if (!UiBridge::TryOpenPanelOnMainThread("tree")) ShowcaseFailed("트리 패널을 열지 못함");
        });
        script.Wait(1.0f);
    };
    tree("cls.Witch", {});
    // 노드 10053까지의 경로에는 일부 적용(29843), 정상(35987), 효과 없음(19470)이 모두 있다. 그 노드로 옮겨 마우스를 올린다.
    tree("cls.Ranger", { 20686, 20831 },
        "(() => { const input = document.getElementById('tree-search-input');"
        "const search = text => { input.value = text; input.dispatchEvent(new Event('input', { bubbles: true })); };"
        "search('#10053'); input.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true })); search('');"
        "const box = document.getElementById('tree-canvas').getBoundingClientRect();"
        "window.dispatchEvent(new MouseEvent('mousemove', { bubbles: true, view: window,"
        "clientX: box.x + box.width / 2, clientY: box.y + box.height / 2 })); })()");
    tree("cls.Huntress", {},
        "document.getElementById('tree-asc-select').dispatchEvent("
        "new MouseEvent('mousedown', { bubbles: true, cancelable: true, view: window, button: 0 }))", true);
    return script.list;
}
