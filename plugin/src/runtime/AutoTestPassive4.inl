constexpr double kPassive4BudgetSeconds = 240.0;
enum class Passive4Trial { Bow, Meta, Charm, Chill, Aftershock, Herald, ArcaneSurge, Distance, NativeMelee, NativeBow, NativeRage, NativeCharm, NativeSpell, Charges, PowerCharge, PowerBeam, PowerRune, PowerRuneEcho, WeaponRecovery, NativeSlow, AbilitySlow, StackedSlow, SilverSlow };
// 스크립트 없이 감속만 거는 원본 주문(Dragonborn.esm DLC2HazardLurkerSlimeSpell).
constexpr RE::FormID kPassive4SlowSpell = 0x0001AE9E;
// 전투 감속을 능력으로 붙였다 떼는 마법 모드의 능력. 설치된 첫 번째를 쓴다.
struct Passive4SlowAbility { const char* plugin; RE::FormID localId; };
constexpr Passive4SlowAbility kPassive4SlowAbilities[]{{"MysticismMagic.esp", 0xCDB97A}, {"Thaumaturgy.esp", 0x19049E}};
constexpr bool IsSlowTrial(Passive4Trial trial) { return trial >= Passive4Trial::NativeSlow; }
constexpr bool IsNativeTrial(Passive4Trial trial) { return trial >= Passive4Trial::NativeMelee && trial <= Passive4Trial::NativeSpell; }
constexpr bool IsPowerTrial(Passive4Trial trial) { return trial >= Passive4Trial::PowerCharge && trial <= Passive4Trial::PowerRuneEcho; }
constexpr RE::FormID kPassive4FireRune = 0x0005DB90;  // Skyrim.esm 불꽃의 룬(투척형 Lobber + 폭발)
// 권능의 대가 장면의 주문: 얼음 송곳(미사일), 번개 화살(광선), 불꽃의 룬(투척형).
constexpr RE::FormID Passive4PowerSpell(Passive4Trial trial)
{
    return trial == Passive4Trial::PowerBeam ? kVanillaLightningBolt :
        trial == Passive4Trial::PowerRune || trial == Passive4Trial::PowerRuneEcho ? kPassive4FireRune : kVanillaIceSpike;
}
constexpr RE::FormID kPassive4SlowKeyword = 0x000B729E;  // Skyrim.esm MagicSlow
struct Passive4Case
{
    const char* check;
    const char* line;
    Passive4Trial trial;
};
constexpr Passive4Case kPassive4Cases[]{
    {"P3b4BowPierce", "Arrows Pierce an additional Target", Passive4Trial::Bow},
    {"P3b4MetaEnergy", "Meta Skills gain 15% increased Energy", Passive4Trial::Meta},
    {"P3b4CharmCharge", "10% increased Charm Charges gained", Passive4Trial::Charm},
    {"P3b4Chill", "10% reduced Effect of Chill on you", Passive4Trial::Chill},
    {"P3b4Aftershock", "5% chance for Slam Skills to cause an additional Aftershock", Passive4Trial::Aftershock},
    {"P3b4HeraldDamage", "Herald Skills deal 20% increased Damage", Passive4Trial::Herald},
    {"P3b4ArcaneSurge", "5% chance to Gain Arcane Surge when you deal a Critical Hit", Passive4Trial::ArcaneSurge},
    {"P3b4FarProjectile", "Projectiles deal 15% increased Damage with Hits against Enemies further than 6m", Passive4Trial::Distance},
    {"P3bNativeMelee", "10% increased Attack Damage", Passive4Trial::NativeMelee},
    {"P3bNativeBow", "12% increased Damage with Bows", Passive4Trial::NativeBow},
    {"P3bNativeRage", "Gain 1 Rage on Melee Hit", Passive4Trial::NativeRage},
    {"P3bNativeCharm", "30% increased Damage while you have an active Charm", Passive4Trial::NativeCharm},
    {"P3bNativeSpell", "10% increased Spell Damage", Passive4Trial::NativeSpell},
    {"P3cCharges", "15% increased Endurance, Frenzy and Power Charge Duration", Passive4Trial::Charges},
    {"P3cPowerCharge", "Spells consume a Power Charge if able to deal 40% more Damage", Passive4Trial::PowerCharge},
    {"P3cPowerBeam", "Spells consume a Power Charge if able to deal 40% more Damage", Passive4Trial::PowerBeam},
    {"P3cPowerRune", "Spells consume a Power Charge if able to deal 40% more Damage", Passive4Trial::PowerRune},
    {"P3cPowerRuneEcho", "Spells consume a Power Charge if able to deal 40% more Damage", Passive4Trial::PowerRuneEcho},
    {"P5WeaponRecovery", "10% increased Attack Damage", Passive4Trial::WeaponRecovery},
    {"P3b4NativeSlow", "20% reduced Slowing Potency of Debuffs on You", Passive4Trial::NativeSlow},
    {"P3b4AbilitySlow", "20% reduced Slowing Potency of Debuffs on You", Passive4Trial::AbilitySlow},
    {"P3b4StackedSlow", "20% reduced Slowing Potency of Debuffs on You", Passive4Trial::StackedSlow},
    {"P3b4SilverAbilitySlow", "20% reduced Slowing Potency of Debuffs on You", Passive4Trial::SilverSlow},
};

struct Passive4RuneShot
{
    RE::ProjectileHandle handle;
    RE::NiPointer<RE::Projectile> projectile;
    RE::NiPoint3 lastPosition{};
    float lastLivingTime = 0.0f;
    bool landed = false, finished = false, targetPlaced = false;
};

struct Passive4Scene
{
    std::optional<PersistentState> original;
    std::vector<Core::Gen1CharmSystem::CharmSlot> charms;
    std::size_t unlockedCharms = 0;
    std::size_t index = 0;
    RE::ActorHandle target, other;
    std::uint32_t slowNode = 0;
    // 결정 410: 연결 안 함 → 연결 → 연결+노드 → 연결 안 함+노드 순서로 잰 피해
    std::uint32_t nativeNode = 0;
    std::size_t nativePhase = 0;
    double nativePhaseAt = 0.0;
    std::array<double, 4> nativeDamage{};
    double nativeCastAt = 0.0;
    std::array<RE::FormID, 2> slowSpells{};  // 시험이 건 감속 주문과 능력
    double slowSeenAt = 0.0, observedAt = 0.0;
    double slowedSpeed = 0.0;
    std::string slowState, slowTrace;  // 지금 상태와 시전 뒤 바뀐 상태의 순서
    RE::TESBoundObject* previousRight = nullptr;
    RE::TESBoundObject* borrowedWeapon = nullptr;
    RE::SpellItem* borrowedSpell = nullptr;
    Core::InventoryItemKey trackedWeapon{};
    bool restoreHealth = false;  // 시험이 생명을 깎았으면 정리할 때 채운다
    std::uint64_t carriedAtStart = 0;     // 권능을 시전 때 바로 실은 누적 횟수(장면 시작 때)
    std::optional<std::int32_t> maxRunes;  // 룬 장면이 올린 iMaxPlayerRunes의 원래 값
    RE::NiPoint3 targetAt{};               // 권능 장면: 첫 단계의 표적 자리(룬 폭발에 밀려난 표적을 단계마다 되돌린다)
    RE::ProjectileHandle rune{};           // 권능을 실은 첫 룬
    std::vector<Passive4RuneShot> runeShots;  // 현재 단계에서 만든 원래 룬과 메아리 룬
    std::vector<RE::ProjectileHandle> previousRunes;  // 메아리를 기다리기 전부터 있던 플레이어 룬
    RE::NiPoint3 echoAimAt{};
    std::array<std::vector<double>, 2> echoHits;  // 메아리 장면: 단계마다 표적이 받은 직격(원래 룬, 메아리 룬)
    Clock::time_point since{};
    double expected = 0.0, measured = 0.0;
    bool started = false, applied = false, observed = false;
};
Passive4Scene g_passive4;

int Passive4ExpectedChecks() { return static_cast<int>(std::size(kPassive4Cases)); }

bool IsPassive4SlowEffect(const RE::ActiveEffect* effect)
{
    return effect && effect->spell && std::ranges::find(g_passive4.slowSpells, effect->spell->GetFormID()) != g_passive4.slowSpells.end();
}

// 감속 장면이 멈춘 단계를 실패 줄에서 바로 가르기 위한 설명.
std::string DescribePassive4Slow(RE::PlayerCharacter* player)
{
    std::string effects;
    player->AsMagicTarget()->VisitActiveEffects([&](RE::ActiveEffect* effect) {
        const auto* base = effect ? effect->GetBaseObject() : nullptr;
        if (base && (IsPassive4SlowEffect(effect) || base->data.primaryAV == RE::ActorValue::kSpeedMult)) {
            effects += std::format(" {:08X}(종류 {}, 크기 {:.1f}, 플래그 {:X}, 키워드 {})", base->GetFormID(),
                static_cast<int>(base->GetArchetype()), effect->GetMagnitude(), effect->flags.underlying(),
                base->HasKeywordID(kPassive4SlowKeyword));
        }
        return RE::BSContainer::ForEachResult::kContinue;
    });
    return std::format("SpeedMult {:.2f}, 효과:{}", player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeedMult),
        effects.empty() ? " 없음" : effects);
}

RE::Setting* Passive4MaxRunesSetting()
{
    auto* settings = RE::GameSettingCollection::GetSingleton();
    auto* setting = settings ? settings->GetSetting("iMaxPlayerRunes") : nullptr;
    return setting && setting->GetType() == RE::Setting::Type::kInteger ? setting : nullptr;
}

void KillPassive4Rune(RE::Projectile* rune)
{
    if (rune && !rune->GetProjectileRuntimeData().flags.any(RE::Projectile::Flags::kDestroyed)) rune->Kill();
}

void ClearPassive4RuneShots()
{
    for (const auto& shot : g_passive4.runeShots)
        if (!shot.finished) KillPassive4Rune(shot.projectile.get());
    g_passive4.runeShots.clear();
    g_passive4.previousRunes.clear();
}

void ClearPassive4Scene()
{
    auto& scene = g_passive4;
    ClearPassive4RuneShots();
    if (const auto rune = std::exchange(scene.rune, {}).get()) KillPassive4Rune(rune.get());
    if (const auto runes = std::exchange(scene.maxRunes, std::nullopt))
        if (auto* setting = Passive4MaxRunesSetting()) setting->data.i = *runes;
    for (const auto& handle : { scene.target, scene.other }) {
        if (const auto actor = handle.get()) {
            AilmentRuntime::OnActorReset(actor->GetFormID());
            QueueTestActorDelete(handle);
        }
    }
    scene.target = scene.other = {};
    if (!scene.original || !SaveLoad::IsTestSessionOpen()) return;
    if (auto* player = RE::PlayerCharacter::GetSingleton()) {
        if (std::exchange(scene.restoreHealth, false))
            player->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kHealth, player->GetActorValueMax(RE::ActorValue::kHealth));
        if (scene.slowSpells[0] != 0) {  // 능력은 아래 RemoveSpell이 뗀다
            player->AsMagicTarget()->VisitActiveEffects([](RE::ActiveEffect* effect) {
                if (effect && effect->spell && effect->spell->GetFormID() == g_passive4.slowSpells[0])
                    effect->Dispel(false);
                return RE::BSContainer::ForEachResult::kContinue;
            });
        }
        if (scene.borrowedSpell) player->RemoveSpell(std::exchange(scene.borrowedSpell, nullptr));
        if (scene.borrowedWeapon) {
            auto* equip = RE::ActorEquipManager::GetSingleton();
            equip->UnequipObject(player, scene.borrowedWeapon, nullptr, 1, nullptr, false, true, false, true);
            player->RemoveItem(std::exchange(scene.borrowedWeapon, nullptr), 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            if (const auto key = std::exchange(scene.trackedWeapon, {}); key.IsValid()) ItemTracker::RemoveByKey(key);
            if (scene.previousRight)
                equip->EquipObject(player, scene.previousRight, nullptr, 1, nullptr, false, true, false, true);
            EquipmentSync::RefreshFromPlayerNow();
        }
    }
    CombatHooks::SetTestCritOverride(-1);
    CombatHooks::SetMagicProbeTargetsForTest({});
    NativeAttackRuntime::SetAftershockAlwaysForTest(false);
    NativeAttackRuntime::Reset();
    MetaRuntime::SetTestAllowUnready(false);
    MetaRuntime::ResetOnRevert();
    AilmentRuntime::ClearPlayerAilments();
    PassiveRuntime::Reset();
    g_statEngine->SetPassiveConditions({});
    SaveLoad::UpdateState([&](PersistentState& state) {
        state.exileLevel = scene.original->exileLevel;
        state.tree = scene.original->tree;
        state.slots = scene.original->slots;
        state.activeAuraMask = scene.original->activeAuraMask;
        state.inputAssignments = scene.original->inputAssignments;
        state.nextGemInstanceId = scene.original->nextGemInstanceId;
    });
    if (const auto test = kPassive4Cases[scene.index].trial; test == Passive4Trial::Charm || test == Passive4Trial::NativeCharm || IsSlowTrial(test)) {
        if (auto* charms = Gen1CharmRuntime::System()) {
            charms->ResetOnRevert();
            charms->SetSlots(scene.charms, scene.unlockedCharms);
            (void)Gen1CharmRuntime::PublishState();
        }
    }
    SaveLoad::SyncStateToStatEngine();
    (void)SaveLoad::RebuildStatSnapshot();
}

void FinishPassive4Scenes(const std::string& reason)
{
    auto& scene = g_passive4;
    if (scene.original && scene.started) ClearPassive4Scene();
    scene.original.reset();
    while (scene.index < std::size(kPassive4Cases)) Check(kPassive4Cases[scene.index++].check, false, reason);
}

bool BeginPassive4Scenes(RE::PlayerCharacter* player)
{
    g_passive4 = {};
    if (!player || !SaveLoad::IsTestSessionOpen() || !g_treeData || g_treeData->Generation() != 1 || !g_statEngine) {
        FinishAndScheduleQuit("passive4에는 세대 1 팩과 p4b_save 보호 세션이 필요합니다.");
        return false;
    }
    auto& scene = g_passive4;
    scene.original = SaveLoad::GetStateCopy();
    if (auto* charms = Gen1CharmRuntime::System()) {
        scene.charms = charms->Slots();
        scene.unlockedCharms = charms->UnlockedSlots();
    }
    return true;
}

void CompletePassive4Case(bool passed, std::string detail)
{
    auto& scene = g_passive4;
    Check(kPassive4Cases[scene.index].check, passed, detail);
    ClearPassive4Scene();
    scene.started = scene.applied = scene.observed = false;
    scene.expected = scene.measured = scene.slowedSpeed = 0.0;
    scene.slowSpells = {};
    scene.nativePhase = 0;
    scene.nativePhaseAt = 0.0;
    scene.nativeDamage = {};
    scene.targetAt = {};
    scene.rune = {};
    scene.echoHits = {};
    scene.slowSeenAt = scene.observedAt = 0.0;
    scene.slowState.clear();
    scene.slowTrace.clear();
    if (++scene.index == std::size(kPassive4Cases)) FinishAndScheduleQuit("패시브 4묶음 종료");
}

bool EquipItemsTracked(RE::PlayerCharacter* player, RE::ActorEquipManager* equipMgr, const ItemsTrackedItem& item, const RE::BGSEquipSlot* slot);
RE::TESBoundObject* PickItemsTempForm(RE::PlayerCharacter* player, std::span<const RE::FormID> candidates, RE::FormID avoidBase);

// 생명력 흡수가 붙은 추적 무기를 만들어 든다. 실패하면 그 단계를 돌려준다.
std::string EquipPassive4LeechWeapon(RE::PlayerCharacter* player)
{
    auto* weapon = PickItemsTempForm(player, kItemsTempOneHandIds, 0);
    auto* equip = RE::ActorEquipManager::GetSingleton();
    if (!weapon || !equip) return "가방에 없는 시험용 무기가 없음.";
    Core::Gen1ItemRecord record{ .baseId = "base.Wooden_Club", .itemLevel = 30 };
    record.rarity = Core::Gen1Rarity::Magic;
    record.affixes = { { "affix.LifeLeechLocal2", Core::Gen1AffixType::Suffix, { 6.5 } } };
    const auto* equipped = player->GetEquippedObject(false);
    g_passive4.previousRight = equipped ? RE::TESForm::LookupByID<RE::TESBoundObject>(equipped->GetFormID()) : nullptr;
    const auto key = ItemTracker::AddObjectWithTrackedUniqueId(player, weapon, UniqueIdUtil::CreateGameExtraDataList(), nullptr,
        ItemTracker::UntrackedAddPolicy::RemoveAgain, nullptr, true);
    if (!key.IsValid()) return "추적 번호를 받지 못함.";
    g_passive4.borrowedWeapon = weapon;
    g_passive4.trackedWeapon = key;
    if (!ItemTracker::UpsertGen1(key, weapon->GetFormID(), record, false, true)) return "장비 기록을 만들지 못함.";
    return EquipItemsTracked(player, equip, { weapon->GetFormID(), key, record }, nullptr) ? "" : "장착하지 못함.";
}

std::vector<RE::ProjectileHandle> Passive4ProjectileHandles()
{
    std::vector<RE::ProjectileHandle> handles;
    if (auto* mgr = RE::Projectile::Manager::GetSingleton()) {
        RE::BSSpinLockGuard guard(mgr->projectileLock);
        for (const auto* list : { &mgr->unlimited, &mgr->limited, &mgr->pending })
            for (const auto& h : *list) handles.push_back(h);
    }
    return handles;
}

// 맞지 않은 주문의 상태: 남은 발, 표적의 생명, 모드가 본 적중. 룬이 깔렸는지·터졌는지·기록만 빠졌는지 가른다.
std::string DescribePassive4Miss(RE::PlayerCharacter* player, RE::Actor* target, const RE::SpellItem* spell)
{
    std::string shots;
    for (const auto& h : Passive4ProjectileHandles()) {
        const auto proj = h.get();
        if (!proj) continue;
        const auto& rt = proj->GetProjectileRuntimeData();
        if (rt.spell != spell) continue;
        shots += std::format(" [쏜 이 {:08X}, 표적까지 {:.0f}, 플레이어까지 {:.0f}, 생존 {:.2f}초, 세기 {:.2f}]",
            rt.shooter.get() ? rt.shooter.get()->GetFormID() : 0, proj->GetPosition().GetDistance(target->GetPosition()),
            proj->GetPosition().GetDistance(player->GetPosition()), rt.livingTime, rt.power);
    }
    const auto probe = CombatHooks::GetMagicProbeForTest(target->GetFormID());
    auto* av = target->AsActorValueOwner();
    const auto offset = target->GetPosition() - player->GetPosition();
    return std::format("발{}, 표적 거리 {:.0f}·높이 차 {:.0f}·3D {}, 표적 생명 {:.1f}/{:.1f}, 적대 {}, 모드가 본 마법 적중 {}(직격 {}, 첫 효과 경과 {:.2f}초).",
        shots.empty() ? " 없음" : shots, std::hypot(offset.x, offset.y), offset.z, target->Is3DLoaded(),
        av->GetActorValue(RE::ActorValue::kHealth), target->GetActorValueMax(RE::ActorValue::kHealth),
        target->IsHostileToActor(player), probe.hits, probe.directHits.size(), probe.samples.empty() ? -1.0f : probe.samples.front().elapsedSeconds);
}

std::string DescribePassive4Point(const RE::NiPoint3& point)
{
    return std::format("({:.1f}, {:.1f}, {:.1f})", point.x, point.y, point.z);
}

std::string DescribePassive4RunePose(RE::PlayerCharacter* player, RE::Actor* target)
{
    return std::format("플레이어 {}, 회전 pitch/yaw ({:.3f}, {:.3f}) rad, 조준 pitch/yaw ({:.3f}, {:.3f}) rad, 표적 {}",
        DescribePassive4Point(player->GetPosition()), player->GetAngleX(), player->GetAngleZ(), player->GetAimAngle(),
        player->GetAimHeading(), DescribePassive4Point(target->GetPosition()));
}

// 표적 옆의 바닥을 찾아 같은 XY에서 떨어뜨린다. 권능 룬은 근접 발동(150)과 다음 룬의 폭발(320)이 닿지 않는 곳에 둔다.
struct Passive4RuneDrop { RE::NiPoint3 origin, floor; };
constexpr float kPassive4RuneNearDistance = 120.0f;  // 근접 발동 반경 안쪽 여유
constexpr float kPassive4RuneDropHeight = 30.0f;     // 룬을 떨어뜨리는 바닥 위 높이

std::optional<Passive4RuneDrop> FindPassive4RuneDrop(RE::PlayerCharacter* player, RE::Actor* target, bool parked)
{
    const auto feet = target->GetPosition();
    const auto playerFeet = player->GetPosition();
    const auto offset = feet - playerFeet;
    const float yaw = std::atan2(offset.x, offset.y);
    // 권능 룬은 한 자리라도 막히면 장면이 실패했으므로(2026-12-06 passive4) 대각선과 더 먼 거리도 본다.
    constexpr float kDiagonal = 0.70710678f;
    constexpr std::pair<float, float> directions[]{{0.0f, -1.0f}, {0.0f, 1.0f}, {1.0f, 0.0f}, {-1.0f, 0.0f},
        {kDiagonal, -kDiagonal}, {kDiagonal, kDiagonal}, {-kDiagonal, -kDiagonal}, {-kDiagonal, kDiagonal}};
    constexpr float kParkedDistances[]{450.0f, 520.0f, 600.0f};
    constexpr float kNearDistances[]{90.0f};
    const std::span<const float> distances = parked ? std::span<const float>(kParkedDistances) : std::span<const float>(kNearDistances);
    for (const float distance : distances)
    for (const auto& [forward, side] : directions) {
        const auto origin = SpellsPointAtYaw(feet, yaw, forward * distance, side * distance, 110.0f);
        const auto hit = CastSpellsRay(player, origin, {origin.x, origin.y, origin.z - 300.0f});
        if (!hit.blocked || hit.actor || hit.hitDistance < 30.0f) continue;
        const RE::NiPoint3 floor{origin.x, origin.y, origin.z - hit.hitDistance};
        if (parked) {
            if (floor.GetDistance(playerFeet) < 350.0f ||
                CastSpellsRay(player, {playerFeet.x, playerFeet.y, playerFeet.z + 110.0f}, origin).blocked) continue;
        } else {
            if (floor.GetDistance(feet) > kPassive4RuneNearDistance) continue;
            const auto blastPath = CastSpellsRay(player, {floor.x, floor.y, floor.z + 24.0f}, SpellsActorCenter(target));
            if (blastPath.blocked && blastPath.refId != target->GetFormID()) continue;
        }
        // 바닥을 찾은 높이(110)에서 쏘면 룬이 그 높이에 떠서 표적까지 약 142가 됐다(2026-12-06 passive4).
        // 바닥 바로 위에서 떨어뜨려 표적 거리 ≈ 수평 거리가 되게 한다.
        return Passive4RuneDrop{{floor.x, floor.y, floor.z + kPassive4RuneDropHeight}, floor};
    }
    return std::nullopt;
}

bool LaunchPassive4Rune(RE::PlayerCharacter* player, RE::Actor* target, RE::SpellItem* spell, double elapsed, bool parked)
{
    auto& scene = g_passive4;
    const auto drop = FindPassive4RuneDrop(player, target, parked);
    const auto* check = kPassive4Cases[scene.index].check;
    if (!drop) {
        LogInfo(std::format("{}: 룬을 깔 바닥을 찾지 못함(단계 {}). {}.", check, scene.nativePhase, DescribePassive4RunePose(player, target)));
        return false;
    }
    if (!parked) AimPlayerAtPoint(player, SpellsActorCenter(target));
    LogInfo(std::format("{}: 룬 발사(단계 {}). 원점 {}, 목표 {}, {}.", check, scene.nativePhase,
        DescribePassive4Point(drop->origin), DescribePassive4Point(drop->floor), DescribePassive4RunePose(player, target)));
    // 즉시 시전자(kInstant)에 표적을 준 즉시 시전으로는 룬이 깔리지 않았다(2026-12-05 passive4).
    RE::ProjectileHandle handle{};
    const RE::Projectile::ProjectileRot down{std::atan2(drop->origin.z - drop->floor.z, 0.0f), 0.0f};
    RE::Projectile::LaunchSpell(&handle, player, spell, drop->origin, down);
    const auto shot = handle.get();
    if (!shot) return false;
    scene.runeShots.push_back({handle, shot, shot->GetPosition()});
    scene.nativeCastAt = elapsed;
    return true;
}

std::vector<RE::ProjectileHandle> Passive4PlayerRunes(RE::PlayerCharacter* player, RE::SpellItem* spell)
{
    auto handles = Passive4ProjectileHandles();
    std::erase_if(handles, [&](const auto& handle) {
        const auto shot = handle.get();
        return !shot || shot->GetProjectileRuntimeData().spell != spell || shot->GetProjectileRuntimeData().shooter.get().get() != player;
    });
    return handles;
}

void ObservePassive4RuneShots(RE::PlayerCharacter* player, RE::Actor* target)
{
    auto& scene = g_passive4;
    for (auto& shot : scene.runeShots) {
        if (shot.finished) continue;
        using Flags = RE::Projectile::Flags;
        const auto& rt = shot.projectile->GetProjectileRuntimeData();
        const auto pos = shot.projectile->GetPosition();
        const bool landed = rt.flags.any(Flags::kAddedVisualEffectOnGround) ||
            (rt.livingTime > shot.lastLivingTime && shot.lastLivingTime > 0.0f && shot.lastPosition.GetDistance(pos) < 0.5f);
        shot.finished = rt.flags.any(Flags::kDestroyed) || !shot.handle.get();
        if ((!shot.landed && landed) || shot.finished) {
            LogInfo(std::format("{}: 룬 {}(단계 {}, {:08X}). 실제 위치 {}, 표적까지 {:.1f}, 플레이어까지 {:.1f}, 세기 {:.2f}.",
                kPassive4Cases[scene.index].check, shot.finished ? "종료" : "착지 관측", scene.nativePhase, shot.projectile->GetFormID(),
                DescribePassive4Point(pos), pos.GetDistance(target->GetPosition()), pos.GetDistance(player->GetPosition()), rt.power));
        }
        shot.landed = shot.landed || landed;
        shot.lastPosition = pos;
        shot.lastLivingTime = rt.livingTime;
    }
}

void ObservePassive4EchoRunes(RE::PlayerCharacter* player, RE::Actor* target, RE::SpellItem* spell)
{
    auto& scene = g_passive4;
    for (const auto& handle : Passive4PlayerRunes(player, spell)) {
        if (std::ranges::find(scene.previousRunes, handle) != scene.previousRunes.end() ||
            std::ranges::find(scene.runeShots, handle, &Passive4RuneShot::handle) != scene.runeShots.end()) continue;
        if (const auto shot = handle.get()) {
            const auto pos = shot->GetPosition();
            scene.runeShots.push_back({handle, shot, pos});
            LogInfo(std::format("{}: 메아리 룬 첫 관측(단계 {}, {:08X}). 첫 좌표 {}, 시험 조준점 {}, {}.", kPassive4Cases[scene.index].check,
                scene.nativePhase, shot->GetFormID(), DescribePassive4Point(pos), DescribePassive4Point(scene.echoAimAt),
                DescribePassive4RunePose(player, target)));
        }
    }
    ObservePassive4RuneShots(player, target);
}

// 권능 장면의 표적을 첫 단계의 자리로 되돌린다. 룬 폭발(밀어내는 힘 240)에 표적이 750 넘게 밀려나
// 다음 룬이 닿지 않은 회차가 있었다(2026-12-05 passive4).
void ReturnPassive4Target(RE::Actor* target)
{
    auto& scene = g_passive4;
    if (scene.nativePhase == 0) scene.targetAt = target->GetPosition();
    else target->SetPosition(scene.targetAt, true);
}

// 원본 주문 투사체를 쏘고 맞은 피해를 돌려준다. 빗나가면 같은 시전으로 보고 다시 쏜다.
std::optional<double> AwaitNativeSpellHit(RE::PlayerCharacter* player, RE::Actor* target, double elapsed, bool cast,
    RE::FormID spellId = kVanillaIceSpike)
{
    constexpr double kRecastSec = 2.0;
    auto& scene = g_passive4;
    if (!cast) {
        if (const auto probe = CombatHooks::GetMagicProbeForTest(target->GetFormID()); !probe.directHits.empty())
            return probe.directHits.front().healthDamage;
        if (elapsed - scene.nativeCastAt < kRecastSec) return {};
        LogInfo(std::format("{}: 주문 {:08X}이 맞지 않아 다시 쏨(단계 {}). {}", kPassive4Cases[scene.index].check, spellId, scene.nativePhase,
            DescribePassive4Miss(player, target, RE::TESForm::LookupByID<RE::SpellItem>(spellId))));
    }
    // 만든 표적이 밀려나 옆에 설 때가 있어 쏠 때마다 바라본다.
    AimPlayerAtPoint(player, SpellsActorCenter(target));
    scene.nativeCastAt = elapsed;
    auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(spellId);
    auto* caster = player->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
    if (spell && caster) caster->CastSpellImmediate(spell, false, target, 1.0f, false, 0.0f, player);
    return {};
}

// 같은 타격·주문을 연결 여부와 노드 유무로 나눠 재고, 연결한 것만 노드만큼 세지는지 본다(결정 410).
void TickNativeDamageScene(RE::PlayerCharacter* player, RE::Actor* target, std::size_t slotIndex, Passive4Trial trial, double elapsed)
{
    using enum Passive4Trial;
    auto& scene = g_passive4;
    const bool spell = trial == NativeSpell, bow = trial == NativeBow;
    const bool connected = scene.nativePhase == 1 || scene.nativePhase == 2;
    const bool node = scene.nativePhase >= 2;
    if (bow && player->GetEquippedObject(false) != scene.borrowedWeapon) return;
    if (!scene.applied) {
        if (bow) EquipmentSync::RefreshFromPlayerNow();
        SaveLoad::UpdateState([&](PersistentState& state) {
            state.tree.allocatedNodes.clear();
            if (node) state.tree.allocatedNodes = {scene.nativeNode};
            state.inputAssignments = Core::MakeEmptyInputAssignments();
            for (auto& slot : state.slots) slot = { .slotIndex = slot.slotIndex, .linkedAttackSlot = -1 };
            if (connected) {
                auto& slot = state.slots[slotIndex];
                slot.occupied = true;
                slot.gem = { .instanceId = state.nextGemInstanceId++,
                    .gemId = spell ? Core::FormatSpellBindingId("Skyrim.esm", kVanillaIceSpike) : std::string(bow ? "attack:Bow" : "attack:MeleeStrike"),
                    .level = 1, .socketCount = 2 };
            }
        });
        SaveLoad::SyncStateToStatEngine();
        (void)SaveLoad::RebuildStatSnapshot();
        if (node && trial == NativeRage)
            PassiveRuntime::RecordRageHit(*g_statEngine->GetSnapshot(), 10.0, false, CombatHooks::CombatGeneration());
        if (auto* charms = Gen1CharmRuntime::System(); charms && node && trial == NativeCharm) {
            const std::array ruby{Core::Gen1CharmSystem::CharmSlot{0, "charm.Ruby", 80.0}};
            charms->SetSlots(ruby, 1);
            (void)Gen1CharmRuntime::PublishState();
            (void)Gen1CharmRuntime::TryTrigger(Core::Gen1CharmTrigger::FireHit);
        }
        NativeSpellRuntime::SyncBoundSpells();
        CombatHooks::SetTestCritOverride(0);
        CombatHooks::SetMagicProbeTargetsForTest({ target->GetFormID() }, true);
        if (spell) (void)AwaitNativeSpellHit(player, target, elapsed, true);
        scene.applied = true;
        scene.nativePhaseAt = elapsed;
        return;
    }
    if (spell) {
        const auto damage = AwaitNativeSpellHit(player, target, elapsed, false);
        if (!damage) return;
        scene.nativeDamage[scene.nativePhase] = *damage;
        if (elapsed - scene.nativePhaseAt < 1.0) return;  // 남은 지속 피해와 묶음 시간이 다음 시전에 섞이지 않게
    } else {
        const auto stats = g_statEngine->GetSnapshot();
        if (node && ((trial == NativeRage && stats->rage == 0) || (trial == NativeCharm && !stats->gen1CharmActive))) return;
        if (node && connected) scene.expected = 1.0 + stats->rage / 100.0;
        RE::HitData hit{};
        hit.aggressor = player->GetHandle();
        hit.target = target->GetHandle();
        hit.weapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(bow ? kBowWeapon : kIronMaceId);
        hit.totalDamage = hit.physicalDamage = 50.0f;
        if (bow) {
            // 화살 대신 플레이어 핸들을 출처로 써서, 발사 기록을 찾는 실제 활 적중 경로를 지난다.
            hit.sourceRef = player->GetHandle();
            const auto source = hit.sourceRef.native_handle();
            const auto epoch = BowCombatRuntime::Epoch();
            BowCombatRuntime::ForgetUnbound(source, epoch);
            const auto shot = BowCombatRuntime::Begin(kBowWeapon, kBowAmmo, epoch);
            if (connected && !BowCombatRuntime::Attach(shot, source, {}, false)) return;  // 활 상태가 준비될 때까지 기다린다
            CombatHooks::ProcessWeaponHitForTest(target, hit);
            BowCombatRuntime::Finish(shot);
            BowCombatRuntime::ForgetUnbound(source, epoch);
        } else {
            CombatHooks::ProcessWeaponHitForTest(target, hit);
        }
        scene.nativeDamage[scene.nativePhase] = hit.totalDamage;
    }
    scene.applied = false;
    if (++scene.nativePhase < scene.nativeDamage.size()) return;
    const auto d = scene.nativeDamage;
    const double factor = trial == NativeRage ? scene.expected : trial == NativeBow ? 1.12 : trial == NativeCharm ? 1.30 : 1.10;
    CompletePassive4Case(d[0] > 0.0 && factor > 1.0 && std::abs(d[1] / d[0] - 1.0) < 0.005 &&
            std::abs(d[2] / d[1] - factor) < 0.005 && std::abs(d[3] / d[0] - 1.0) < 0.005,
        std::format("연결 안 함 {:.2f}, 연결 {:.2f}, 연결+노드 {:.2f}(기대 {:.2f}배), 연결 안 함+노드 {:.2f}.", d[0], d[1], d[2], factor, d[3]));
}

void TickPassive4Scenes(RE::PlayerCharacter* player)
{
    auto& scene = g_passive4;
    const auto& test = kPassive4Cases[scene.index];
    using enum Passive4Trial;
    constexpr std::size_t slotIndex = Core::kSkillSlotCount - 1;
    constexpr auto kMetaGem = "gem.CastOnCriticalStrike";
    if (!scene.started) {
        const Core::PassiveNodeDef* selected = nullptr;
        for (const auto& [id, node] : g_treeData->AllNodes()) {
            if (node.deferred || std::ranges::find(node.stats, test.line) == node.stats.end()) continue;
            if (!selected || id < selected->id) selected = &node;
        }
        scene.started = true;
        scene.since = Clock::now();
        if (!selected) {
            CompletePassive4Case(false, std::format("적용 노드 없음. {}", test.line));
            return;
        }
        SaveLoad::UpdateState([&](PersistentState& state) {
            state.tree = {};
            (void)Core::PassiveTree::SelectClass(*g_treeData, state.tree, 0);
            if (!IsSlowTrial(test.trial) && !IsNativeTrial(test.trial)) state.tree.allocatedNodes = {selected->id};
            const auto setSlot = [&](std::string id) {
                auto& slot = state.slots[slotIndex];
                slot = {};
                slot.slotIndex = slotIndex;
                slot.occupied = true;
                slot.linkedAttackSlot = -1;
                slot.gem = { .instanceId = state.nextGemInstanceId++, .gemId = std::move(id), .level = 1, .socketCount = 2 };
            };
            if (test.trial == Bow) {
                setSlot("attack:Bow");
                state.inputAssignments = Core::MakeEmptyInputAssignments();
            } else if (test.trial == Charges || IsPowerTrial(test.trial)) {
                setSlot("gem.CombatFrenzy");
                auto& other = state.slots[slotIndex - 1];
                other = state.slots[slotIndex];
                other.slotIndex = slotIndex - 1;
                other.gem.instanceId = state.nextGemInstanceId++;
                other.gem.gemId = test.trial == Charges ? "gem.ChargeRegulation" : Core::FormatSpellBindingId("Skyrim.esm", Passive4PowerSpell(test.trial));
                if (test.trial == PowerRuneEcho)
                    other.gem.socketedGems.push_back({ .instanceId = state.nextGemInstanceId++, .gemId = "sup.SpellEcho", .level = 1 });
                state.activeAuraMask = static_cast<std::uint16_t>((test.trial == Charges ? 3u : 2u) << (slotIndex - 1));
                if (test.trial != Charges) {
                    for (const auto& [id, node] : g_treeData->AllNodes())
                        if (std::ranges::find(node.stats, "Gain Power Charges instead of Frenzy Charges") != node.stats.end())
                            state.tree.allocatedNodes.push_back(id);
                }
            } else if (test.trial == Aftershock) {
                setSlot("attack:MeleeSlam");
                state.inputAssignments = Core::MakeEmptyInputAssignments();
            } else if (test.trial == Meta || test.trial == Herald) {
                setSlot(test.trial == Meta ? kMetaGem : "gem.HeraldOfIce");
                state.activeAuraMask = static_cast<std::uint16_t>(1u << slotIndex);
                if (test.trial == Meta) {
                    state.slots[slotIndex].gem.socketedGems.push_back({
                        .instanceId = state.nextGemInstanceId++, .gemId = Core::FormatSpellBindingId("Skyrim.esm", kVanillaIceSpike), .level = 1 });
                }
            }
        });
        scene.nativeNode = selected->id;
        if (IsSlowTrial(test.trial)) {
            scene.slowNode = selected->id;
            if (auto* charms = Gen1CharmRuntime::System()) {
                const std::array silver{Core::Gen1CharmSystem::CharmSlot{0, "charm.Silver", 40.0}};
                if (test.trial == SilverSlow) charms->SetSlots(silver, 1);
                else charms->SetSlots({}, 0);
                (void)Gen1CharmRuntime::PublishState();
            }
        }
        if (test.trial == Meta) {
            auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(kVanillaIceSpike);
            if (!spell) { CompletePassive4Case(false, "메타 자식 주문 폼 없음."); return; }
            if (!player->HasSpell(spell)) {
                player->AddSpell(spell);
                scene.borrowedSpell = spell;
            }
            MetaRuntime::SetTestAllowUnready(true);
        }
        scene.carriedAtStart = NativeSpellRuntime::PowerCarriedAtCastCountForTest();
        if (test.trial == PowerRune || test.trial == PowerRuneEcho) {
            // 원래 룬과 다음 룬(또는 메아리 룬)이 함께 깔릴 수 있게 장면 동안만 올린다.
            auto* setting = Passive4MaxRunesSetting();
            if (!setting) { CompletePassive4Case(false, "iMaxPlayerRunes 설정이 없습니다."); return; }
            scene.maxRunes = setting->data.i;
            setting->data.i = std::max<std::int32_t>(setting->data.i, 2);
        }
        if (test.trial == WeaponRecovery) {
            if (const auto failure = EquipPassive4LeechWeapon(player); !failure.empty()) {
                CompletePassive4Case(false, "흡수 무기: " + failure);
                return;
            }
        }
        if (test.trial == Aftershock || test.trial == Herald || test.trial == NativeBow) {
            auto* weapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(test.trial == NativeBow ? kBowWeapon : kIronMaceId);
            auto* equip = RE::ActorEquipManager::GetSingleton();
            if (!weapon || !equip) { CompletePassive4Case(false, "시험용 무기를 장착할 수 없음."); return; }
            const auto* equipped = player->GetEquippedObject(false);
            scene.previousRight = equipped ? RE::TESForm::LookupByID<RE::TESBoundObject>(equipped->GetFormID()) : nullptr;
            player->AddObjectToContainer(weapon, nullptr, 1, nullptr);
            scene.borrowedWeapon = weapon;
            equip->EquipObject(player, weapon, nullptr, 1, nullptr, false, true, false, true);
        }
        SaveLoad::SyncStateToStatEngine();
        (void)SaveLoad::RebuildStatSnapshot();
        if (test.trial != Bow && test.trial != Chill && test.trial != Charm && test.trial != ArcaneSurge) {
            scene.target = SpawnNpcInFrontOfPlayer(player, kGemsTargetNpcId, 140.0f, 0, 2000, false);
            if (const auto actor = scene.target.get()) actor->EnableAI(false);
            if (test.trial == Herald) {
                scene.other = SpawnNpcInFrontOfPlayer(player, kGemsTargetNpcId, 140.0f, 70.0f, 2000, false);
                if (const auto actor = scene.other.get()) actor->EnableAI(false);
            }
        }
        return;
    }

    const auto elapsed = std::chrono::duration<double>(Clock::now() - scene.since).count();
    if (elapsed < 0.5) return;
    if (elapsed > (test.trial == Charges || test.trial == NativeSpell || IsPowerTrial(test.trial) || test.trial == WeaponRecovery ? 20.0 : 10.0)) {
        CompletePassive4Case(false, IsSlowTrial(kPassive4Cases[scene.index].trial) ?
            std::format("장면 대기 시간 초과. 시전 {}, 감속 관찰 {}, 기준 {:.2f}, 감속 {:.2f}, 적용 {:.2f}. 시전 뒤 바뀐 상태:{}",
                scene.applied, scene.observed, scene.expected, scene.slowedSpeed, scene.measured,
                scene.slowTrace.empty() ? " 없음" : scene.slowTrace) : std::string("장면 대기 시간 초과."));
        return;
    }
    const auto snap = g_statEngine->GetSnapshot();
    if (!snap) return;
    const auto& p = snap->passiveAilments;
    const auto target = scene.target.get();
    const auto other = scene.other.get();
    if (test.trial == Bow) {
        const auto shotId = BowCombatRuntime::Begin(kBowWeapon, kBowAmmo, BowCombatRuntime::Epoch());
        const auto shot = BowCombatRuntime::Find(shotId);
        if (!shot && elapsed < 4.0) return;  // 활 상태가 첫 프레임에 준비되지 않으면 기다린다.
        const bool applied = shot && shot->supports.pierceCount > 0;
        BowCombatRuntime::Finish(shotId);
        CompletePassive4Case(applied, std::format("발사 시 관통 예산 {}. 발사 {}, 훅 {}, 스냅숏 관통 {}, 세대 {}.",
            shot ? shot->supports.pierceCount : 0, shotId, BowShotRuntime::HooksInstalled(), p.bowExtraPierce, snap->gemGeneration));
    } else if (test.trial == Charm) {
        auto* system = Gen1CharmRuntime::System();
        const auto* pack = EquipmentSync::Gen1Items();
        const auto* charm = pack ? pack->FindCharm("charm.Ruby") : nullptr;
        if (!system || !charm) { CompletePassive4Case(false, "루비 호신부 없음."); return; }
        const std::array slots{Core::Gen1CharmSystem::CharmSlot{0, charm->id, 0.0}};
        system->SetSlots(slots, 1);
        Gen1CharmRuntime::RechargeOnKill(Core::MonsterRarity::Normal, false, false);
        const double charges = system->SlotViews()[0].charges;
        CompletePassive4Case(std::abs(charges - 2.2) < 0.001, std::format("일반 처치 충전 {:.2f}.", charges));
    } else if (test.trial == Chill) {
        const auto applied = AilmentRuntime::TryApplyEnemyAilmentToPlayer(Core::AilmentKind::Chill, 1.0);
        const auto timers = AilmentRuntime::GetPlayerAilmentTimers();
        CompletePassive4Case(applied.ailmentApplied && timers.chill > 0 && std::abs(timers.chillEffectMultiplier - 0.90) < 0.001,
            std::format("받은 냉각 지속 {:.2f}초, 효능 {:.2f}배.", timers.chill, timers.chillEffectMultiplier));
    } else if (IsNativeTrial(test.trial)) {
        if (!target || !target->Is3DLoaded()) return;
        TickNativeDamageScene(player, target.get(), slotIndex, test.trial, elapsed);
    } else if (test.trial == Charges) {
        // 한 적중의 강한 기절과 동결로 인내·격분을 얻고, 충전 제어가 15초 만료 전에 소모하는지 본다(결정 411).
        if (!target || !target->Is3DLoaded() || snap->chargeRules.regulationSeconds <= 0.0 || snap->chargeRules.combatFrenzySeconds <= 0.0) return;
        const auto& counts = snap->charges;
        if (!scene.applied) {
            Core::DamagePacket hit;
            hit.byType[static_cast<std::size_t>(Core::DamageType::Physical)] = hit.byType[static_cast<std::size_t>(Core::DamageType::Cold)] = {1e6, 1e6};
            Core::SkillAilmentModifiers modifiers;
            modifiers.heavyStunCharges.chancePct = 100.0;
            scene.measured = snap->NativeAttackFactor(true);
            (void)AilmentRuntime::ApplyPlayerHitAilments(target.get(), hit, false, AilmentRuntime::HitKind::Attack,
                0.0, false, 0.0, 0.0, 0.0, false, 0.0, modifiers);
            scene.applied = true;
        } else if (!scene.observed) {
            if (counts[0] == 0 && counts[1] == 0) return;
            scene.observed = true;
            scene.observedAt = elapsed;
            scene.nativeDamage = {static_cast<double>(counts[0]), static_cast<double>(counts[1]), snap->NativeAttackFactor(true) / scene.measured};
        } else if (counts[0] == 0 && counts[1] == 0) {
            const auto& d = scene.nativeDamage;
            const double held = elapsed - scene.observedAt;
            CompletePassive4Case(d[0] == 1.0 && d[1] == 1.0 && std::abs(d[2] - 1.2) < 0.001 && held < 10.5 &&
                    std::abs(snap->NativeAttackFactor(true) - scene.measured) < 0.001,
                std::format("인내 {:.0f}·격분 {:.0f} 획득, 격분 보유 중 공격 {:.3f}배(기대 1.2), {:.1f}초 뒤 충전 제어가 소모.", d[0], d[1], d[2], held));
        }
    } else if (test.trial == WeaponRecovery) {
        // 무기의 흡수는 스킬 칸에 연결한 공격에만 듣는다(결정 413). 연결하지 않은 공격과 2초 동안 회복한 생명을 견준다.
        if (!target || !target->Is3DLoaded()) return;
        auto* av = player->AsActorValueOwner();
        const double maximum = player->GetActorValueMax(RE::ActorValue::kHealth);
        if (!scene.applied) {
            if (player->GetEquippedObject(false) != scene.borrowedWeapon) return;
            SaveLoad::UpdateState([&](PersistentState& state) {
                state.exileLevel = 30;
                state.inputAssignments = Core::MakeEmptyInputAssignments();
                for (auto& slot : state.slots) slot = { .slotIndex = slot.slotIndex, .linkedAttackSlot = -1 };
                if (scene.nativePhase == 0) return;
                auto& slot = state.slots[slotIndex];
                slot.occupied = true;
                slot.gem = { .instanceId = state.nextGemInstanceId++, .gemId = "attack:MeleeStrike", .level = 1, .socketCount = 2 };
            });
            EquipmentSync::RefreshFromPlayerNow();
            SaveLoad::SyncStateToStatEngine();
            (void)SaveLoad::RebuildStatSnapshot();
            scene.restoreHealth = true;
            av->DamageActorValue(RE::ActorValue::kHealth, std::max(0.0f, av->GetActorValue(RE::ActorValue::kHealth) - static_cast<float>(maximum * 0.5)));
            scene.expected = av->GetActorValue(RE::ActorValue::kHealth);
            RE::HitData hit{};
            hit.aggressor = player->GetHandle();
            hit.target = target->GetHandle();
            hit.weapon = scene.borrowedWeapon->As<RE::TESObjectWEAP>();
            hit.totalDamage = hit.physicalDamage = 50.0f;
            CombatHooks::ProcessWeaponHitForTest(target.get(), hit);
            scene.applied = true;
            scene.nativePhaseAt = elapsed;
            return;
        }
        if (elapsed - scene.nativePhaseAt < 2.0) return;
        scene.nativeDamage[scene.nativePhase] = av->GetActorValue(RE::ActorValue::kHealth) - scene.expected;
        scene.applied = false;
        if (++scene.nativePhase < 2) return;
        const auto& d = scene.nativeDamage;
        const double leech = snap->weaponLocal[static_cast<std::size_t>(Core::AttackHand::Main)].lifeLeechPct;
        CompletePassive4Case(std::abs(leech - 6.5) < 0.001 && d[1] - d[0] > maximum * 0.01,
            std::format("무기 흡수 {:.1f}%, 최대 생명 {:.0f} 중 2초 회복: 연결 안 함 {:.2f}, 연결 {:.2f}.", leech, maximum, d[0], d[1]));
    } else if (IsPowerTrial(test.trial)) {
        // 공명이 격분 대신 준 권능을, 권능의 대가가 연결한 주문 한 번에 소모하는지 본다(결정 411).
        // 얼음 송곳은 시전 처리를 발보다 먼저 불러 다음 프레임에 싣는 갈래를, 광선·룬은 실제 순서(엔진이 쏜 뒤)로 불러
        // 시전 때 싣는 갈래를 본다. 룬은 권능을 실은 첫 룬을 깔아 두고 권능 없는 둘째 룬을 터뜨린 뒤 첫 룬을 터뜨린다.
        if (!target || !target->Is3DLoaded() || snap->chargeRules.combatFrenzySeconds <= 0.0) return;
        const auto spellId = Passive4PowerSpell(test.trial);
        auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(spellId);
        auto* caster = player->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
        if (!spell || !caster) { CompletePassive4Case(false, "시험 주문 또는 시전자가 없습니다."); return; }
        const bool powerPhase = scene.nativePhase == 1;
        if (test.trial == PowerRuneEcho) {
            // 연결한 룬의 메아리 반복도 룬을 깔아 표적을 맞히는지, 권능을 쓴 시전이면 반복도 1.4배인지 본다.
            if (!scene.applied) {
                if (powerPhase) {
                    if (!std::exchange(scene.observed, true)) PassiveRuntime::RecordImmobilise(*snap);
                    if (snap->charges != Core::PerCharge<std::uint8_t>{0, 0, 1}) return;
                }
                NativeSpellRuntime::SyncBoundSpells();
                CombatHooks::SetTestCritOverride(0);
                CombatHooks::SetMagicProbeTargetsForTest({ target->GetFormID() }, true);
                AilmentRuntime::OnActorReset(target->GetFormID());
                ReturnPassive4Target(target.get());
                scene.applied = true;
                scene.nativePhaseAt = elapsed;
                scene.echoAimAt = SpellsActorCenter(target.get());
                scene.previousRunes = Passive4PlayerRunes(player, spell);
                if (!LaunchPassive4Rune(player, target.get(), spell, elapsed, false)) {
                    CompletePassive4Case(false, "룬을 쏘지 못했습니다.");
                    return;
                }
                NativeSpellRuntime::OnNativeSpellCast(caster, spell, false);
                return;
            }
            ObservePassive4EchoRunes(player, target.get(), spell);
            const auto probe = CombatHooks::GetMagicProbeForTest(target->GetFormID());
            if (elapsed - scene.nativePhaseAt < 1.5) {
                if (scene.runeShots.size() == 1) AimPlayerAtPoint(player, scene.echoAimAt);
                if (probe.directHits.size() < 2) {
                    // 먼저 터진 룬이 표적을 밀거나 엔진의 메아리 룬이 멀리 깔렸으면, 실제로 깔린 룬으로 표적을 옮긴다.
                    for (auto& shot : scene.runeShots) {
                        if (!shot.landed || shot.finished) continue;
                        const float distance = shot.lastPosition.GetDistance(target->GetPosition());
                        if (!shot.targetPlaced && (distance > kPassive4RuneNearDistance || probe.directHits.size() == 1)) {
                            LogInfo(std::format("{}: 남은 룬으로 표적 이동(단계 {}, {:08X}). {} → {}.", test.check, scene.nativePhase,
                                shot.projectile->GetFormID(), DescribePassive4Point(target->GetPosition()), DescribePassive4Point(shot.lastPosition)));
                            target->SetPosition(shot.lastPosition, true);
                            shot.targetPlaced = true;
                        }
                        break;
                    }
                }
                return;
            }
            for (const auto& hit : probe.directHits)
                scene.echoHits[scene.nativePhase].push_back(hit.healthDamage);
            ClearPassive4RuneShots();
            scene.applied = false;
            if (++scene.nativePhase < 2) return;
            const auto& h = scene.echoHits;
            const auto bound = NativeSpellRuntime::FindBoundSlot(static_cast<std::uint8_t>(slotIndex - 1));
            const auto list = [](const std::vector<double>& hits) {
                std::string out;
                for (const double v : hits) out += std::format("{}{:.2f}", out.empty() ? "" : ", ", v);
                return out.empty() ? std::string("없음") : out;
            };
            const auto ratioIs = [&](double value, double expected) { return h[0][0] > 0.0 && std::abs(value / h[0][0] - expected) < 0.005; };
            // 시전 때 실음 2회: 권능 단계의 원래 룬과, 반복의 즉시 시전이 막 쏜 메아리 룬. 직격 둘이 한 폭발의 중복이 아님을 가른다.
            const auto carried = NativeSpellRuntime::PowerCarriedAtCastCountForTest() - scene.carriedAtStart;
            CompletePassive4Case(h[0].size() == 2 && h[1].size() == 2 && ratioIs(h[0][1], 1.0) && ratioIs(h[1][0], 1.4) &&
                    ratioIs(h[1][1], 1.4) && carried == 2 && snap->charges == Core::PerCharge<std::uint8_t>{},
                std::format("메아리 {}번. 권능 없음 직격 [{}](기대 원래·메아리 같은 값), 권능 소모 직격 [{}](기대 둘 다 1.4배), "
                            "시전 때 실음 {}회(기대 2: 원래 룬과 메아리 룬).",
                    bound ? bound->aug.echoCascades : 0, list(h[0]), list(h[1]), carried));
            return;
        }
        const bool rune = test.trial == PowerRune;
        const bool runeReturn = rune && scene.nativePhase == 3;
        if (!scene.applied) {
            if (powerPhase) {
                if (!std::exchange(scene.observed, true)) PassiveRuntime::RecordImmobilise(*snap);
                if (snap->charges != Core::PerCharge<std::uint8_t>{0, 0, 1}) return;
            }
            NativeSpellRuntime::SyncBoundSpells();
            CombatHooks::SetTestCritOverride(0);
            CombatHooks::SetMagicProbeTargetsForTest({ target->GetFormID() }, true);
            AilmentRuntime::OnActorReset(target->GetFormID());  // 앞 단계의 감전(받는 피해 증가)이 남지 않게
            if (!runeReturn) ReturnPassive4Target(target.get());
            scene.applied = true;
            scene.nativePhaseAt = elapsed;
            if (runeReturn) {
                const auto shot = scene.rune.get();
                if (!shot || shot->GetProjectileRuntimeData().flags.any(RE::Projectile::Flags::kDestroyed)) {
                    CompletePassive4Case(false, "둘째 룬 뒤에 첫 룬이 남아 있지 않습니다.");
                    return;
                }
                const auto pos = shot->GetPosition();
                LogInfo(std::format("{}: 첫 룬 발동(단계 {}, {:08X}). 실제 위치 {}, {}.", test.check, scene.nativePhase,
                    shot->GetFormID(), DescribePassive4Point(pos), DescribePassive4RunePose(player, target.get())));
                target->SetPosition(pos, true);
            } else if (test.trial == PowerCharge) {
                NativeSpellRuntime::OnNativeSpellCast(caster, spell, false);
                (void)AwaitNativeSpellHit(player, target.get(), elapsed, true, spellId);
            } else {
                if (rune) {
                    if (!LaunchPassive4Rune(player, target.get(), spell, elapsed, powerPhase)) {
                        CompletePassive4Case(false, "룬을 쏘지 못했습니다.");
                        return;
                    }
                } else {
                    (void)AwaitNativeSpellHit(player, target.get(), elapsed, true, spellId);
                }
                NativeSpellRuntime::OnNativeSpellCast(caster, spell, false);
            }
            return;
        }
        if (rune) ObservePassive4RuneShots(player, target.get());
        if (rune && powerPhase) {
            // 첫 룬이 떨어져 자리 잡을 때까지 기다린다. 표적은 건드리지 않아야 한다.
            if (elapsed - scene.nativePhaseAt < 1.5) return;
            const auto& tracked = scene.runeShots.front();
            const auto probe = CombatHooks::GetMagicProbeForTest(target->GetFormID());
            if (tracked.finished || !probe.directHits.empty()) {
                CompletePassive4Case(false, std::string(!probe.directHits.empty() ? "첫 룬이 표적을 맞혔습니다. " : "첫 룬이 깔리지 않았습니다. ") +
                    DescribePassive4Miss(player, target.get(), spell));
                return;
            }
            scene.rune = tracked.handle;
            scene.measured = tracked.projectile->GetProjectileRuntimeData().power;
            scene.expected = tracked.lastPosition.GetDistance(target->GetPosition());
            LogInfo(std::format("{}: 첫 룬 대기 위치(단계 {}, {:08X}). 실제 위치 {}, 표적까지 {:.1f}, 세기 {:.2f}.", test.check,
                scene.nativePhase, tracked.projectile->GetFormID(), DescribePassive4Point(tracked.lastPosition), scene.expected, scene.measured));
            scene.runeShots.clear();  // 권능을 실은 이 룬은 단계 3에서 터뜨린다.
            scene.applied = false;
            ++scene.nativePhase;
            return;
        }
        std::optional<double> damage;
        if (rune) {
            if (const auto probe = CombatHooks::GetMagicProbeForTest(target->GetFormID()); !probe.directHits.empty())
                damage = probe.directHits.front().healthDamage;
            if (!damage && !runeReturn && elapsed - scene.nativeCastAt >= 2.0) {
                LogInfo(std::format("{}: 룬이 맞지 않아 정리하고 다시 쏨(단계 {}). {}", test.check, scene.nativePhase,
                    DescribePassive4Miss(player, target.get(), spell)));
                ClearPassive4RuneShots();
                if (!LaunchPassive4Rune(player, target.get(), spell, elapsed, false))
                    CompletePassive4Case(false, "룬을 다시 쏘지 못했습니다.");
                return;
            }
        } else {
            damage = AwaitNativeSpellHit(player, target.get(), elapsed, false, spellId);
        }
        if (!damage) return;
        scene.nativeDamage[scene.nativePhase] = *damage;
        if (elapsed - scene.nativePhaseAt < 1.0) return;
        if (rune) ClearPassive4RuneShots();
        scene.applied = false;
        if (++scene.nativePhase < (rune ? 4u : 3u)) return;
        const auto& d = scene.nativeDamage;
        const auto carried = NativeSpellRuntime::PowerCarriedAtCastCountForTest() - scene.carriedAtStart;
        const auto ratioIs = [&](double value, double expected) { return d[0] > 0.0 && std::abs(value / d[0] - expected) < 0.005; };
        if (rune) {
            CompletePassive4Case(ratioIs(d[2], 1.0) && ratioIs(d[3], 1.4) && carried == 1 && std::abs(scene.measured - 1.4) < 0.005 &&
                    snap->charges == Core::PerCharge<std::uint8_t>{},
                std::format("권능 없음 {:.2f}, 권능 없는 둘째 룬 {:.2f}(기대 1.0배), 권능을 실은 첫 룬 {:.2f}(기대 1.4배, 세기 {:.2f}, "
                            "표적에서 {:.0f}), 시전 때 실음 {}회.", d[0], d[2], d[3], scene.measured, scene.expected, carried));
        } else {
            const bool path = test.trial == PowerBeam ? carried == 1 : carried == 0;
            CompletePassive4Case(ratioIs(d[1], 1.4) && ratioIs(d[2], 1.0) && path && snap->charges == Core::PerCharge<std::uint8_t>{},
                std::format("권능 없음 {:.2f}, 권능 소모 {:.2f}(기대 1.4배), 다음 시전 {:.2f}, 시전 때 실음 {}회(기대 {}).", d[0], d[1], d[2],
                    carried, test.trial == PowerBeam ? 1 : 0));
        }
    } else if (IsSlowTrial(test.trial)) {
        if (!target || !target->Is3DLoaded()) return;
        const double speed = player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kSpeedMult);
        if (!scene.applied) {
            auto* data = RE::TESDataHandler::GetSingleton();
            const bool usesTimed = test.trial == NativeSlow || test.trial == StackedSlow;
            const bool usesAbility = test.trial != NativeSlow;
            auto* timed = usesTimed ? data->LookupForm<RE::SpellItem>(kPassive4SlowSpell, "Dragonborn.esm") : nullptr;
            RE::SpellItem* ability = nullptr;
            if (usesAbility) {
                for (const auto& candidate : kPassive4SlowAbilities) {
                    if ((ability = data->LookupForm<RE::SpellItem>(candidate.localId, candidate.plugin))) break;
                }
                if (!ability) {
                    CompletePassive4Case(true, "감속을 능력으로 거는 마법 모드가 없어 볼 것이 없습니다.");
                    return;
                }
            }
            auto* caster = target->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
            if ((usesTimed && !timed) || !caster) {
                CompletePassive4Case(false, "시험용 감속 주문 또는 시전자가 없습니다.");
                return;
            }
            scene.expected = speed;
            scene.slowSpells = { timed ? timed->GetFormID() : 0, ability ? ability->GetFormID() : 0 };
            scene.slowState = DescribePassive4Slow(player);
            if (ability) {
                if (player->HasSpell(ability) || !player->AddSpell(ability)) {
                    CompletePassive4Case(false, "감속 능력을 붙이지 못했습니다.");
                    return;
                }
                scene.borrowedSpell = ability;
            }
            if (timed) caster->CastSpellImmediate(timed, false, player, 1.0f, false, 0.0f, target.get());
            scene.applied = true;
            return;
        }
        if (auto now = DescribePassive4Slow(player); now != scene.slowState) {
            scene.slowTrace += std::format(" | {:.2f}초 {}", elapsed, now);
            scene.slowState = std::move(now);
        }
        if (test.trial == SilverSlow) {
            // 능력형 감속에 은 호신부가 발동해 감속을 풀고, 능력을 떼도 속도가 원래 값에 남는지 본다(두 번 되돌리면 빨라진다).
            if (!scene.observed && Gen1CharmRuntime::ActiveBonuses().ignoreSlows) {
                scene.observed = true;
                scene.observedAt = elapsed;
            }
            if (!scene.observed) return;
            if (scene.borrowedSpell && elapsed - scene.observedAt > 1.0) {
                scene.measured = speed;
                player->RemoveSpell(std::exchange(scene.borrowedSpell, nullptr));
            } else if (!scene.borrowedSpell && elapsed - scene.observedAt > 4.0) {
                CompletePassive4Case(std::abs(scene.measured - scene.expected) < 0.5 && std::abs(speed - scene.expected) < 0.5,
                    std::format("기준 {:.2f}, 은 호신부 발동 중 {:.2f}, 감속 능력을 뗀 뒤 {:.2f}. 상태:{}", scene.expected, scene.measured,
                        speed, scene.slowTrace));
            }
            return;
        }
        bool slowed = false;
        player->AsMagicTarget()->VisitActiveEffects([&](RE::ActiveEffect* effect) {
            const auto* base = effect ? effect->GetBaseObject() : nullptr;
            slowed |= base && IsPassive4SlowEffect(effect) && base->data.primaryAV == RE::ActorValue::kSpeedMult &&
                !effect->flags.any(RE::ActiveEffect::Flag::kInactive, RE::ActiveEffect::Flag::kDispelled);
            return RE::BSContainer::ForEachResult::kContinue;
        });
        constexpr double settleSec = 0.3, measureSec = 0.8;  // 두 감속이 모두 걸리고 보정이 따라올 시간
        if (!scene.observed) {
            if (scene.slowSeenAt == 0.0 && slowed && speed < scene.expected - 1.0) scene.slowSeenAt = elapsed;
            if (scene.slowSeenAt > 0.0 && elapsed - scene.slowSeenAt > settleSec) {
                scene.slowedSpeed = speed;
                SaveLoad::UpdateState([&](PersistentState& state) { state.tree.allocatedNodes = {scene.slowNode}; });
                SaveLoad::SyncStateToStatEngine();
                (void)SaveLoad::RebuildStatSnapshot();
                scene.observed = true;
                scene.observedAt = elapsed;
            }
        } else if (elapsed - scene.observedAt < measureSec) {
            scene.measured = speed;
        } else if (scene.borrowedSpell) {
            player->RemoveSpell(std::exchange(scene.borrowedSpell, nullptr));
        } else if (!slowed && std::abs(speed - scene.expected) < 0.5) {
            // 실제로 깎인 양에 대해 줄어야 한다. 감속이 겹쳐도 효과 크기의 합이 아니라 이 값이 기준이다.
            const double wanted = scene.slowedSpeed + (scene.expected - scene.slowedSpeed) * p.incomingSlowPotencyRedPct / 100.0;
            CompletePassive4Case(p.incomingSlowPotencyRedPct > 0.0 && std::abs(scene.measured - wanted) < 0.5,
                std::format("SpeedMult 기준 {:.2f}, 감속 {:.2f}, 감속 감소 적용 {:.2f}(기대 {:.2f}), 만료 후 {:.2f}.",
                    scene.expected, scene.slowedSpeed, scene.measured, wanted, speed));
        }
    } else if (test.trial == ArcaneSurge) {
        if (!scene.applied) {
            scene.expected = snap->nativeManaRegenMult * (1.0 + Core::kArcaneSurgeRegenPct / 100.0);
            for (int i = 0; i < 256; ++i) PassiveRuntime::RecordHit({ .critical = true, .stats = snap.get() });
            scene.applied = true;
        }
        if (snap->arcaneSurgeActive) {
            scene.observed = true;
            scene.measured = snap->nativeManaRegenMult;
        } else if (scene.observed) {
            CompletePassive4Case(std::abs(scene.measured - scene.expected) < 0.001,
                std::format("비전 쇄도 중 마나 재생 {:.3f}배(기대 {:.3f}), 만료 확인.", scene.measured, scene.expected));
        }
    } else {
        if (!target || !target->Is3DLoaded()) return;
        if (test.trial == Meta) {
            const auto view = MetaRuntime::GetSlotViews()[slotIndex];
            if (!scene.applied) {
                if (!view.active || view.maxEnergy <= 0.0) return;
                const auto values = Core::ReadMetaGemValues(*g_dataPack, kMetaGem, 1);
                if (!values) { CompletePassive4Case(false, "메타 데이터 없음."); return; }
                const auto* cell = player->GetParentCell();
                const auto map = MapDeviceRuntime::GetMapKillContext(target->GetFormID(), cell ? cell->GetFormID() : 0);
                const auto threshold = Core::MapSystem::AilmentThreshold(map.rewardMonsterLevel ? map.rewardMonsterLevel : snap->exileLevel);
                const double hit = threshold * 0.5;  // 표시 에너지는 0.01 단위로 내림하므로 크게 준다.
                const double base = Core::ComputeMetaEnergyGain(*values, Core::MetaEnergyTrigger::CriticalHit, false, hit, threshold,
                    UserSettingsStore::Get()->critEnergyNormalMult);
                scene.expected = base * 1.15;
                scene.measured = view.energy;
                MetaRuntime::ReportCrit(target.get(), hit, false);
                scene.applied = true;
            } else if (view.energy > scene.measured) {
                const auto delta = view.energy - scene.measured;
                CompletePassive4Case(scene.expected > 0.0 && std::abs(delta - scene.expected) < 0.02,
                    std::format("메타 에너지 {:.3f}, 기대 {:.3f}.", delta, scene.expected));
            }
        } else if (test.trial == Distance) {
            // 800유닛 앞에 만들면 벽이나 바닥 밖이라 로드되지 않아, 만든 뒤 옮긴다.
            if (!std::exchange(scene.observed, true)) {
                target->SetPosition(SpellsPointAtYaw(player->GetPosition(), player->GetAngleZ(), 800.0f, 0.0f, 0.0f), true);
                return;
            }
            const auto observation = PassiveRuntime::Target(target.get(), {}, false);
            if ((!scene.applied && observation.targetDistanceMetres <= 6.0) ||
                (scene.applied && observation.targetDistanceMetres > 6.0)) return;
            Core::TargetAilmentHitDamage modifiers;
            modifiers.conditional = p.conditional;
            modifiers.isProjectile = true;
            modifiers.basis.byType[0] = {40.0, 40.0};
            AilmentRuntime::SpellHit hit;
            hit.poeDamage.byType = modifiers.basis.byType;
            hit.skyrimDamagePerPoe = 1.0;
            hit.skyrimDamage = modifiers.basis.TotalAverage();
            const auto* values = target->AsActorValueOwner();
            const double before = values->GetActorValue(RE::ActorValue::kHealth);
            if (!DealSpellHit(target.get(), hit, Core::DamageType::Physical, true, modifiers)) {
                CompletePassive4Case(false, "거리 시험 투사체 적중 실패.");
                return;
            }
            const double lost = before - values->GetActorValue(RE::ActorValue::kHealth);
            if (!scene.applied) {
                scene.measured = lost;
                target->SetPosition(SpellsPointAtYaw(player->GetPosition(), player->GetAngleZ(), 300.0f, 0.0f, 0.0f), true);
                scene.applied = true;
            } else {
                CompletePassive4Case(lost > 0.0 && std::abs(scene.measured / lost - 1.15) < 0.02,
                    std::format("6m 밖 피해 {:.2f}, 6m 안 피해 {:.2f}.", scene.measured, lost));
            }
        } else if (test.trial == Aftershock) {
            if (!scene.applied) {
                auto* mace = RE::TESForm::LookupByID<RE::TESObjectWEAP>(kIronMaceId);
                if (player->GetEquippedObject(false) != mace) return;
                NativeAttackRuntime::ResetDiagnosticsForTest();
                NativeAttackRuntime::SetAftershockAlwaysForTest(true);
                NativeAttackRuntime::OnPlayerGraphEvent("attackPowerStart");
                RE::HitData hit{};
                hit.weapon = mace;
                hit.flags.set(RE::HitData::Flag::kPowerAttack);
                (void)NativeAttackRuntime::PlayerWeaponHitMultiplier(target.get(), hit, false);
                NativeAttackRuntime::NoteWeaponHit(target.get(), 20.0, 2000.0, 20.0, 0, {}, 0, BowCombatRuntime::Epoch(),
                    false, false, 20.0);
                NativeAttackRuntime::SetAftershockAlwaysForTest(false);
                scene.applied = true;
            } else if (const auto diag = NativeAttackRuntime::GetDiagnosticsForTest(); diag.aftershocks > 0) {
                CompletePassive4Case(diag.aftershocks == 1 && diag.aftershockTargets > 0, "강공격 첫 적중에 여진 한 번.");
            }
        } else if (test.trial == Herald) {
            if (!snap->poe2HeraldIceActive || !other || !other->Is3DLoaded()) return;
            if (!scene.applied) {
                NativeAttackRuntime::ResetDiagnosticsForTest();
                AilmentRuntime::ForceFreezeForTest(target->GetFormID(), 2.0);
                scene.measured = other->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
                NativeAttackRuntime::NoteWeaponHit(target.get(), 40.0, 1.0, 40.0, 0, {}, 0, BowCombatRuntime::Epoch(),
                    false, false, 40.0);
                const auto proc = NativeAttackRuntime::PrepareKillEffects(target.get());
                if (proc) proc();
                scene.applied = true;
            } else {
                const auto diag = NativeAttackRuntime::GetDiagnosticsForTest();
                const auto lost = scene.measured - other->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
                if (!scene.observed && diag.iceBursts == 1 && lost > 0.0) {
                    scene.expected = lost;
                    scene.observed = true;
                    scene.applied = false;
                    SaveLoad::UpdateState([](PersistentState& state) { state.tree.allocatedNodes.clear(); });
                    SaveLoad::SyncStateToStatEngine();
                    (void)SaveLoad::RebuildStatSnapshot();
                } else {
                    CompletePassive4Case(scene.observed && diag.iceBursts == 1 && lost > 0.0 &&
                        std::abs(scene.expected / lost - 1.20) < 0.02,
                        std::format("패시브 적용 피해 {:.2f}, 기본 피해 {:.2f}.", scene.expected, lost));
                }
            }
        }
    }
}
