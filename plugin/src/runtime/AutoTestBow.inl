// AutoTest.cpp의 공용 로드·보호 세션, 표적 배치, 입력 장치, 지연 삭제 도우미를 쓰는 활 탐침.
namespace Bow = BowShotRuntime;

enum class BowScene { Full, Short, Crossbow, Archer, ActorHit, GroundHit, Papyrus, Done };
constexpr std::array kBowScenes{ "활 완전 당김", "활 짧은 당김", "석궁", "NPC 궁수와 동시 사격",
    "액터 적중", "지형 적중", "Papyrus Weapon.Fire" };
enum class BowStep { Settle, Equip, Ready, Hold, Observe };

struct BowTestState
{
    std::array<bool, kBowChecks.size()> checked{};
    BowScene scene = BowScene::Full;
    BowStep step = BowStep::Settle;
    Clock::time_point since{};
    unsigned sample = 1, attempt = 1;
    std::optional<std::uint64_t> epoch;
    std::uint64_t cursor{};
    RE::FormID crossbow{}, bolt{}, archerId{};
    float yaw{};
    std::optional<RE::NiPoint3> archerAnchor;
    bool probing{}, pressing{}, fullyDrawn{}, vmSent{};
    std::int32_t ammoBefore{};
    std::shared_ptr<std::atomic_bool> vmComplete;
    unsigned fullConfirmed{}, fullMeasured{}, shortMeasured{};
    std::vector<float> fullPower, shortPower;
    bool npcIsolated{};
};
BowTestState g_bow;

// BW8 이후는 같은 입력 장치로 실제 화살을 쏜다. 각 시도는 이전 화살·상태 이상과 겹치지 않는 표적을 쓴다.
enum class BowCase { Control, Brutality, Removed, Multishot, MultishotShort, Pierce, Fork, Chain, Lightning, LightningWall, Ice, Poison, Dry,
    ShortDraw, FullDraw, Herald, FrostEnchant, ShockEnchant, CostControl, SupportedCost, VolleyBystander, PierceBystander,
    CrossbowEnchant, Finished };
enum class BowCaseStep { Spawn, Settle, Draw, Hold, Observe };

struct BowCaseSpec
{
    std::size_t check;
    std::string_view gem;
    std::string_view support{};
};
constexpr auto kNativeBowKey = "attack:Bow";
constexpr std::array kBowCases{
    BowCaseSpec{ 8, kNativeBowKey }, BowCaseSpec{ 8, kNativeBowKey, "sup.Brutality1" },
    BowCaseSpec{ 8, kNativeBowKey }, BowCaseSpec{ 9, kNativeBowKey, "sup.Multishot1" },
    BowCaseSpec{ 9, kNativeBowKey, "sup.Multishot1" },
    BowCaseSpec{ 10, kNativeBowKey, "sup.Pierce1" }, BowCaseSpec{ 11, kNativeBowKey, "sup.Fork" },
    BowCaseSpec{ 12, kNativeBowKey, "sup.Chain1" }, BowCaseSpec{ 13, "gem.LightningArrow" },
    BowCaseSpec{ 13, "gem.LightningArrow" }, BowCaseSpec{ 14, "gem.IceShot" }, BowCaseSpec{ 15, "gem.PoisonBurstArrow" }, BowCaseSpec{ 16, "gem.LightningArrow" },
    BowCaseSpec{ 17, kNativeBowKey }, BowCaseSpec{ 17, kNativeBowKey }, BowCaseSpec{ 18, kNativeBowKey },
    BowCaseSpec{ 19, kNativeBowKey }, BowCaseSpec{ 20, kNativeBowKey },
    BowCaseSpec{ 21, "gem.LightningArrow" }, BowCaseSpec{ 21, "gem.LightningArrow", "sup.LightningPenetration" },
    BowCaseSpec{ 22, kNativeBowKey, "sup.Multishot1" }, BowCaseSpec{ 23, kNativeBowKey, "sup.Pierce1" },
    BowCaseSpec{ 24, kNativeBowKey },
};
static_assert(kBowCases.size() == static_cast<std::size_t>(BowCase::Finished));
static_assert(kBowCases.back().check + 1 == kBowChecks.size());
constexpr std::uint8_t kBowRootSlot = static_cast<std::uint8_t>(Core::kSkillSlotCount - 1);
constexpr std::uint8_t kBowHeraldSlot = kBowRootSlot - 1;
constexpr float kBowFeatureDistance = 250.0f;  // BW5에서 확인한 원거리 적중 장면
constexpr float kBowLineGap = 200.0f;
constexpr float kBowNearGap = 80.0f;
constexpr float kBowForkTargetGap = 145.0f;  // 갈래 발사점과 충돌체 너머, 짧은 실내 사선 안
constexpr float kBowIceTargetGap = 160.0f;
constexpr float kBowIceFixtureSpreadDeg = 30.0f;
constexpr float kBowIceFixtureHalfRad = kBowIceFixtureSpreadDeg * std::numbers::pi_v<float> / 360.0f;
constexpr float kBowBystanderDistance = 420.0f;
constexpr float kBowEquipRetrySec = 0.75f;
constexpr unsigned kBowMaxEnchantedHits = 6;
constexpr float kBowFrostSeriesLimitSec = 45.0f;  // 실측 한 발 약 4.1초. 비적대 전환·장면 재시도까지 전체 570초 제한 안에서 잰다.
constexpr float kBowPostReleaseSec = 1.8f;
constexpr float kBowSettleSec = 0.6f, kBowSettleLimitSec = 4.0f, kBowDrawReadySec = 0.45f, kBowDrawReadyLimitSec = 5.0f;
constexpr float kBowFullDrawLimitSec = 3.0f, kBowShortAttachSec = 0.12f, kBowShortDrawLimitSec = 0.35f;
constexpr float kCrossbowTriggerSec = 0.3f;
constexpr float kBowOverkillTargetHp = 4.0f, kBowTargetMaxHeightDelta = 100.0f;
constexpr double kBowFloatTolerance = 0.001, kBowManaTolerance = 0.51;
constexpr double kBowDistinctDrawRatio = 0.90, kBowDrawRatioTolerance = 0.01;
constexpr double kBowTotalBudgetSec = 570.0;  // 초기 세이브 로드부터 재시도까지. 정리·종료에 30초를 남긴다.

struct BowHitSample
{
    double raw{}, scaled{}, healthLoss{}, power{};
    std::uint32_t targetId{};
    bool critical{};
    double typedDamage{};
};
struct BowHealth
{
    float current, damage, maximum;

    static BowHealth Read(RE::Actor* actor)
    {
        return {actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth),
            actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth),
            actor->GetActorValueMax(RE::ActorValue::kHealth)};
    }
    // 최대 생명이 스폰 뒤에 달라져도 실제로 닳은 생명만 비교한다.
    float LostSince(const BowHealth& before) const { return before.damage - damage; }
};

void LimitBowEnchantTargetHealth(RE::Actor* actor, float limit)
{
    const auto hp = BowHealth::Read(actor);
    if (hp.maximum <= limit) return;
    auto* av = actor->AsActorValueOwner();
    // 최대치를 낮추기 전에 피해로 빠진 현재 생명만 회복해 설정 자체로 표적이 죽지 않게 한다.
    if (hp.damage < 0.0f) av->RestoreActorValue(RE::ActorValue::kHealth, -hp.damage);
    av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kHealth, limit - hp.maximum);
}

struct BowCaseState
{
    BowCase test = BowCase::Control;
    BowCaseStep step = BowCaseStep::Spawn;
    Clock::time_point since{};
    bool started{}, fullyDrawn{}, shock{}, chill{}, freeze{}, freezeBuildup{}, poison{}, poisonWithoutHit{}, neighborIgnited{};
    unsigned attempts{}, enchantHits{};
    std::array<RE::FormID, 2> enchantBows{};
    Core::InventoryItemKey enchantedCrossbow{};
    std::vector<std::pair<float, float>> layout;
    std::vector<BowHealth> healthBefore;
    std::optional<Core::SkillSlot> oldRoot, oldHerald;
    std::uint16_t oldAuraMask{};
    Core::InputAssignments oldInputs{};
    float regenDelta{}, iceAttackDelta{}, manaBefore{}, minMana{};
    std::int32_t ammoBefore{};
    std::uint64_t cursor{};
    std::map<std::uint32_t, float> volleyEnginePowers;
    std::set<std::uint32_t> placedArrows;
    bool shooting{}, placedIceAtImpact{};
    double expectedMagicka{}, expectedLife{}, basePoeCost{}, basePaid{}, supportedPoeCost{};
    double iceChillPercentPerDamage{};
    float hpAtRelease{}, minPlayerHp{}, nextEquipRetry{};
    std::string sceneSight;
    std::vector<std::string> enchantedShots;
    float enchantLifeGoal{};
    double shotFreezeBefore{}, shotFreezePeak{};
    std::uint64_t shotElementMatchedBefore{}, shotElementHitsBefore{};
    Clock::time_point enchantStarted{};
    Clock::time_point retryAfter{};
    float volleyFullPower{};
    BowHitSample control{}, boosted{}, shortDraw{};
    NativeAttackRuntime::TriggerCounts heraldBefore{};
    NativeAttackRuntime::DiagnosticsForTest enchantBefore{};
    BowGemRuntime::BowGemEffectCount effectsBefore{};
};
BowCaseState g_bowCase;

void BeginBowCaseSeries(RE::PlayerCharacter* player);
void RestoreBowCase(RE::PlayerCharacter* player, bool sameWorld);
void TickBowCases(RE::PlayerCharacter* player, Clock::time_point now);
std::string BowFailureEvidence(std::uint64_t cursor);

// Skyrim.esm의 HuntingBow·IronArrow. VM은 장착 활과 다른 폼으로 쏜다. 재시도마다 다른 무기를 써서
// 이전 요청이 VM 대기열에서 늦게 나가도 새 시도의 화살로 세지 않는다(LongBow, ImperialBow, OrcishBow, DwarvenBow).
constexpr RE::FormID kBowWeapon = 0x13985, kBowAmmo = 0x1397D;
constexpr std::array<RE::FormID, 4> kBowVmWeapons{ 0x3B562, 0x13841, 0x1398D, 0x13995 };
constexpr unsigned kBowRetries = 3;
static_assert(kBowVmWeapons.size() == kBowRetries + 1);

void CheckBow(std::size_t index, bool passed, const std::string& detail)
{
    if (!std::exchange(g_bow.checked[index], true)) {
        Check(kBowChecks[index], passed, !passed && index < 8 && g_bow.probing ? detail + BowFailureEvidence(g_bow.cursor) : detail);
    }
}

void ReleaseBowScene()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    RestoreBowCase(player, g_bow.epoch == CurrentWorldEpoch());
    if (std::exchange(g_bow.probing, false)) {
        Bow::End(player);
    }
    if (g_bow.epoch == CurrentWorldEpoch()) {
        if (std::exchange(g_bow.pressing, false)) {
            MeleeProbe::SendAttackButton(true, 0.0f, std::chrono::duration<float>(Clock::now() - g_bow.since).count());
        }
        QueueTestActorDeletes(g_bowTargets);
        RestoreSpellsOutsiders();
    } else {
        // 로드가 끼어들면 이전 월드의 핸들로 새 월드를 고치지 않는다.
        g_bowTargets.clear();
    }
    g_bow.epoch.reset();
}

void FinishBowScenes(const std::string& reason)
{
    ReleaseBowScene();
    for (std::size_t i = 0; i < kBowChecks.size(); ++i) {
        CheckBow(i, false, std::format("건너뜀. {}", reason));
    }
}

void BowNext(BowStep step)
{
    g_bow.step = step;
    g_bow.since = Clock::now();
}

bool BeginBowScenes(RE::PlayerCharacter* player)
{
    g_bow = {};
    g_bowCase = {};
    g_bow.epoch = CurrentWorldEpoch();
    CheckBow(1, Bow::HooksInstalled(), "A·B 호출 자리 및 C 적중 슬롯 설치 여부. 대상 모듈은 T7에 기록.");
    auto* data = RE::TESDataHandler::GetSingleton();
    // Dawnguard.esm 원본 EDID는 DLC1CrossBow, DLC1BoltSteel. 전체 FormID는 현재 로드 순서에서 구한다.
    auto* crossbow = data ? data->LookupForm<RE::TESObjectWEAP>(0x801, "Dawnguard.esm") : nullptr;
    auto* bolt = data ? data->LookupForm<RE::TESAmmo>(0xBB3, "Dawnguard.esm") : nullptr;
    auto* bow = RE::TESForm::LookupByID<RE::TESObjectWEAP>(kBowWeapon);
    auto* arrows = RE::TESForm::LookupByID<RE::TESAmmo>(kBowAmmo);
    if (!ModState::AllowsGameplay() || !RE::ActorEquipManager::GetSingleton() || !bow || !bow->IsBow() ||
        !arrows || arrows->IsBolt() || !crossbow || !crossbow->IsCrossbow() || !bolt || !bolt->IsBolt()) {
        FinishAndScheduleQuit("입력 월드의 활 장면에 필요한 무기·탄약·장착 관리자 또는 세대 1 게임 상태가 없습니다.");
        return false;
    }
    g_bow.crossbow = crossbow->GetFormID();
    g_bow.bolt = bolt->GetFormID();
    player->AddObjectToContainer(bow, nullptr, 1, nullptr);
    player->AddObjectToContainer(arrows, nullptr, kBuffArcherArrowCount, nullptr);
    player->AddObjectToContainer(crossbow, nullptr, 1, nullptr);
    player->AddObjectToContainer(bolt, nullptr, kBuffArcherArrowCount, nullptr);

    MoveSpellsAlliesBehind(player, true);
    DisableSpellsOutsiders(player);
    SpellJob layout{};
    layout.targets = { { 250.0f, 0.0f }, { kBuffArcherDistance, 100.0f } };
    layout.aimGround = std::pair{ 160.0f, -110.0f };
    g_bow.yaw = PickSpellsDirection(player, layout);
    player->SetAngle({ 0.0f, 0.0f, g_bow.yaw });
    g_bowTargets.push_back(SpawnNpcInFrontOfPlayer(player, kGemsTargetNpcId, 250.0f, 0.0f, 5000.0f, false));
    Bow::Begin(player);
    g_bow.probing = true;
    BowNext(BowStep::Settle);
    return true;
}

class BowVmCompletion final : public RE::BSScript::IStackCallbackFunctor
{
public:
    explicit BowVmCompletion(std::shared_ptr<std::atomic_bool> complete) : complete_(std::move(complete)) {}
    void operator()(RE::BSScript::Variable) override { complete_->store(true, std::memory_order_release); }
    void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}
private:
    std::shared_ptr<std::atomic_bool> complete_;
};

bool DispatchBowFire(RE::PlayerCharacter* player, RE::FormID weaponId)
{
    auto* bow = RE::TESForm::LookupByID<RE::TESObjectWEAP>(weaponId);
    auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
    if (!bow || !bow->IsBow() || !vm) {
        return false;
    }
    // 세이브에서 아직 스크립트가 접하지 않은 활도 Weapon 개체를 생성·결합한 뒤 호출한다.
    RE::BSScript::Variable receiver;
    receiver.Pack(bow);
    if (!receiver.IsObject() || receiver.Unpack<RE::TESObjectWEAP*>() != bow) {
        return false;
    }
    auto self = receiver.GetObject();
    // Weapon.Fire(ObjectReference akSource, Ammo akAmmo=None). 콜백은 그 시도의 완료만 표시한다.
    g_bow.vmComplete = std::make_shared<std::atomic_bool>(false);
    RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new BowVmCompletion(g_bow.vmComplete) };
    return vm->DispatchMethodCall1(self, "Fire",
        RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(player), static_cast<RE::TESAmmo*>(nullptr)), callback);
}

struct BowObservation
{
    unsigned confirms{}, exits{}, launches{}, resolved{}, bound{}, npcLaunches{}, npcWithContext{}, npcConfirms{}, actorHits{}, groundHits{}, otherHits{};
    bool gap{}, bowEvent{}, fullyDrawn{}, completePair{}, weaponWithContext{};
    std::vector<float> boundPowers, playerPowers, npcPowers;
    std::set<std::string> threads;
};

BowObservation ObserveBow(RE::FormID playerId, RE::FormID weaponId, RE::FormID targetId)
{
    BowObservation result;
    std::set<std::uint64_t> opened, closed;
    std::set<std::pair<std::uint64_t, std::uint32_t>> arrows;
    const auto events = Bow::EventsSince(g_bow.cursor);
    for (const auto& e : events) {
        if (e.kind == Bow::Kind::Gap) {
            result.gap = true;
            continue;
        }
        if (e.actor == playerId || (g_bow.archerId && e.actor == g_bow.archerId)) {
            result.threads.insert(std::format("{}{}", e.thread, e.mainThread ? "*" : ""));
        }
        if (e.actor == g_bow.archerId && g_bow.archerId) {
            if (e.kind == Bow::Kind::FireEnter) {
                ++result.npcConfirms;
                result.npcWithContext += e.shot != 0;
            } else if (e.kind == Bow::Kind::Launch && e.weapon == kBuffArcherBowId) {
                if (e.arrow && e.handle) {
                    ++result.npcLaunches;
                    result.npcPowers.push_back(e.power);
                }
                result.npcWithContext += e.shot != 0;
            }
        }
        if (e.actor != playerId) {
            continue;
        }
        switch (e.kind) {
        case Bow::Kind::FireEnter:
            ++result.confirms;
            if (e.weapon == weaponId && e.shot) {
                result.weaponWithContext = true;
                opened.insert(e.shot);
            }
            break;
        case Bow::Kind::FireExit:
            if (e.weapon == weaponId && e.shot) {
                ++result.exits;
                closed.insert(e.shot);
            }
            break;
        case Bow::Kind::Draw:
            result.fullyDrawn = true;
            break;
        case Bow::Kind::Graph:
            result.fullyDrawn |= ToLowerAscii(e.tag) == "bowdrawn";
            break;
        case Bow::Kind::Launch:
            if (e.weapon == weaponId) {
                result.weaponWithContext |= e.shot != 0;
                if (e.handle) {
                    ++result.launches;
                    if (e.arrow) {
                        ++result.resolved;
                        result.playerPowers.push_back(e.power);
                    }
                }
                if (e.arrow && e.handle && opened.contains(e.shot) && !closed.contains(e.shot)) {
                    ++result.bound;
                    arrows.emplace(e.shot, e.handle);
                    result.boundPowers.push_back(e.power);
                }
            }
            break;
        case Bow::Kind::BowShot:
            result.bowEvent |= e.weapon == weaponId;
            break;
        default: break;
        }
    }
    for (const auto& e : events) {
        if (e.kind != Bow::Kind::Impact || !arrows.contains({ e.shot, e.handle })) {
            continue;
        }
        if (e.hit == Bow::Hit::Actor && e.target == targetId) {
            ++result.actorHits;
        } else if (e.hit == Bow::Hit::Terrain) {
            ++result.groundHits;
        } else {
            ++result.otherHits;
        }
        result.threads.insert(std::format("{}{}", e.thread, e.mainThread ? "*" : ""));
    }
    result.completePair = opened.size() == 1 && opened == closed && result.exits == 1;
    return result;
}

std::string BowPowers(const std::vector<float>& values)
{
    std::vector<std::string> words;
    for (const auto v : values) {
        words.push_back(std::format("{:.6f}", v));
    }
    return words.empty() ? "미관측" : JoinStrings(words, ",");
}

void RetireBowArcher()
{
    if (g_bowTargets.size() >= 2) {
        QueueTestActorDelete(g_bowTargets.back());
        g_bowTargets.pop_back();
    }
    g_bow.archerId = 0;
    g_bow.archerAnchor.reset();
}

void JudgeBowAttempt(RE::PlayerCharacter* player, RE::FormID weaponId, RE::TESAmmo* ammo)
{
    const auto scene = g_bow.scene;
    const auto target = g_bowTargets.front().get();
    const auto obs = ObserveBow(player->GetFormID(), weaponId, target ? target->GetFormID() : 0);
    const bool full = g_bow.fullyDrawn || obs.fullyDrawn;
    const auto spent = g_bow.ammoBefore - player->GetItemCount(ammo);
    const bool fired = obs.launches || obs.bowEvent || (scene != BowScene::Papyrus && spent > 0);
    const bool missedTarget = (scene == BowScene::ActorHit && !obs.actorHits) || (scene == BowScene::GroundHit && !obs.groundHits);
    const bool missing = obs.gap || !fired || missedTarget || (scene == BowScene::Archer && !obs.npcLaunches);
    const bool vmDone = g_bow.vmComplete && g_bow.vmComplete->load(std::memory_order_acquire);
    const std::vector<std::string> threads(obs.threads.begin(), obs.threads.end());
    const auto detail = std::format("{} #{} 시도 {}: 발사 {}, 완전 당김 {}, A 진입 {} 복귀 {}, B {} 묶임 {}, 플레이어 power [{}](묶임 [{}]), "
        "C 표적 {} 지형 {} 기타 {}, NPC A {} B {}(문맥 {}, power [{}]), T5 {}, 탄약 소모 {}, VM 요청 {} 완료 {}, 관측 누락 {}, 스레드 [{}](* 주 스레드).",
        kBowScenes[static_cast<std::size_t>(scene)], g_bow.sample, g_bow.attempt, fired, full,
        obs.confirms, obs.exits, obs.launches, obs.bound, BowPowers(obs.playerPowers), BowPowers(obs.boundPowers), obs.actorHits, obs.groundHits, obs.otherHits,
        obs.npcConfirms, obs.npcLaunches, obs.npcWithContext, BowPowers(obs.npcPowers), obs.bowEvent, spent, g_bow.vmSent, vmDone, obs.gap, JoinStrings(threads, ","));
    LogInfo(std::format("활 탐침 {}", detail));
    if (missing && g_bow.attempt <= kBowRetries) {
        if (scene == BowScene::Archer && !obs.npcLaunches) {
            RetireBowArcher();
        }
        ++g_bow.attempt;
        BowNext(BowStep::Equip);
        return;
    }
    const bool measured = !obs.gap && obs.bound && obs.boundPowers.size() == obs.bound &&
        std::ranges::all_of(obs.boundPowers, [](float value) { return std::isfinite(value); });
    switch (scene) {
    case BowScene::Full:
        if (!obs.gap && fired && full && obs.confirms == 1 && obs.completePair && obs.bound) {
            ++g_bow.fullConfirmed;
        }
        if (full && measured) {
            ++g_bow.fullMeasured;
            g_bow.fullPower.insert(g_bow.fullPower.end(), obs.boundPowers.begin(), obs.boundPowers.end());
        }
        if (g_bow.sample == 3) {
            CheckBow(2, g_bow.fullConfirmed == 3, std::format("완전 당김 3회 중 A 한 번 안에서 화살을 묶은 발사 {}회.", g_bow.fullConfirmed));
        }
        break;
    case BowScene::Short:
        if (fired && !full && measured) {
            ++g_bow.shortMeasured;
            g_bow.shortPower.insert(g_bow.shortPower.end(), obs.boundPowers.begin(), obs.boundPowers.end());
        }
        if (g_bow.sample == 3) {
            const bool lower = g_bow.shortMeasured == 3 && g_bow.fullMeasured == 3 &&
                std::ranges::max(g_bow.shortPower) < std::ranges::min(g_bow.fullPower);
            CheckBow(3, lower, std::format("짧은 당김 {}/3회 power [{}], 완전 당김 {}/3회 power [{}].",
                g_bow.shortMeasured, BowPowers(g_bow.shortPower), g_bow.fullMeasured, BowPowers(g_bow.fullPower)));
        }
        break;
    case BowScene::Crossbow:
        // 발사가 있었으면 A·B·power의 값은 관찰만 한다.
        CheckBow(7, !obs.gap && fired, detail);
        break;
    case BowScene::Archer:
        g_bow.npcIsolated = !obs.gap && fired && obs.bound && obs.npcLaunches && obs.npcWithContext == 0;
        RetireBowArcher();
        break;
    case BowScene::ActorHit: CheckBow(5, !obs.gap && obs.actorHits != 0, detail); break;
    case BowScene::GroundHit: CheckBow(6, !obs.gap && obs.groundHits != 0, detail); break;
    case BowScene::Papyrus:
        CheckBow(4, !obs.gap && g_bow.npcIsolated && g_bow.vmSent && vmDone && obs.resolved && !obs.weaponWithContext,
            std::format("NPC·플레이어 동시 사격의 문맥 분리 {}. {}", g_bow.npcIsolated, detail));
        break;
    case BowScene::Done: break;
    }
    g_bow.attempt = 1;
    if ((scene == BowScene::Full || scene == BowScene::Short) && g_bow.sample < 3) {
        ++g_bow.sample;
    } else {
        g_bow.scene = static_cast<BowScene>(static_cast<int>(scene) + 1);
        g_bow.sample = 1;
    }
    if (g_bow.scene == BowScene::Done) {
        BeginBowCaseSeries(player);
    } else {
        BowNext(BowStep::Equip);
    }
}

void TickBowScenes(RE::PlayerCharacter* player, Clock::time_point now)
{
    const auto scene = g_bow.scene;
    if (scene == BowScene::Done) {
        if (g_bowCase.started) {
            TickBowCases(player, now);
            return;
        }
        if (!HasPendingTestActorDeletes()) {
            g_session.completedNormally = true;
            FinishAndScheduleQuit("활 발사 탐침과 기능 시험을 마쳤습니다.");
        }
        return;
    }
    const auto elapsed = std::chrono::duration<float>(now - g_bow.since).count();
    const bool crossbow = scene == BowScene::Crossbow;
    const auto weaponId = crossbow ? g_bow.crossbow : kBowWeapon;
    auto* weapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(weaponId);
    auto* ammo = RE::TESForm::LookupByID<RE::TESAmmo>(crossbow ? g_bow.bolt : kBowAmmo);
    auto* equip = RE::ActorEquipManager::GetSingleton();
    const auto observedWeapon = scene == BowScene::Papyrus ? kBowVmWeapons[g_bow.attempt - 1] : weaponId;
    const auto target = g_bowTargets.empty() ? RE::NiPointer<RE::Actor>{} : g_bowTargets.front().get();
    if (CurrentWorldEpoch() != g_bow.epoch || !target || target->IsDead() || !weapon || !ammo || !equip) {
        FinishAndScheduleQuit("활 시험 월드·표적·무기·탄약이 바뀌었습니다.");
        return;
    }
    if (g_bow.step == BowStep::Settle) {
        if (elapsed > 10.0f) {
            if (g_bow.attempt < kBowRetries) {
                ++g_bow.attempt;
                QueueTestActorDeletes(g_bowTargets);
                player->SetAngle({ 0.0f, 0.0f, g_bow.yaw });
                g_bowTargets.push_back(SpawnNpcInFrontOfPlayer(player, kGemsTargetNpcId, 250.0f, 0.0f, 5000.0f, false));
                BowNext(BowStep::Settle);
                return;
            }
            FinishAndScheduleQuit("장면 실패. 재시도 후에도 활 표적의 3D 로드·적대 준비 시간이 초과되었습니다.");
            return;
        }
        if (target->Is3DLoaded()) {
            MakeProbeTargetsHostile(player, g_bowTargets);
            if (target->IsHostileToActor(player)) {
                g_bow.attempt = 1;
                target->EnableAI(false);
                target->SetPosition(SpellsPointAtYaw(player->GetPosition(), g_bow.yaw, 250.0f, 0.0f, 4.0f), true);
                BowNext(BowStep::Equip);
            }
        }
        return;
    }
    if (g_bow.step == BowStep::Equip) {
        DisableSpellsOutsiders(player);
        if (scene == BowScene::Archer && g_bowTargets.size() == 1) {
            player->SetAngle({ 0.0f, 0.0f, g_bow.yaw });
            g_bowTargets.push_back(SpawnNpcInFrontOfPlayer(player, kBuffArcherNpcId, kBuffArcherDistance, 100.0f, 2500.0f, false));
        }
        if (player->GetEquippedObject(false) != weapon) {
            equip->EquipObject(player, weapon, nullptr, 1, nullptr, false, true, false, true);
        }
        if (player->GetCurrentAmmo() != ammo) {
            equip->EquipObject(player, ammo, nullptr, player->GetItemCount(ammo), nullptr, false, true, false, true);
        }
        player->DrawWeaponMagicHands(true);
        g_bow.vmSent = false;
        g_bow.vmComplete.reset();
        g_bow.fullyDrawn = false;
        BowNext(BowStep::Ready);
        return;
    }
    if (scene == BowScene::Archer) {
        const auto archer = g_bowTargets.back().get();
        if (archer && archer->Is3DLoaded() && !archer->IsDead()) {
            if (!g_bow.archerId && EquipProbeArcher(archer.get())) {
                g_bow.archerId = archer->GetFormID();
                g_bow.archerAnchor = archer->GetPosition();
                archer->AsActorValueOwner()->SetActorValue(RE::ActorValue::kAggression, kBuffAttackerAggression);
                archer->EnableAI(true);
                archer->StartCombat(player);
            }
            if (g_bow.archerAnchor && archer->GetPosition().GetDistance(*g_bow.archerAnchor) > kBuffArcherAnchorSlack) {
                archer->SetPosition(*g_bow.archerAnchor, true);
            }
        }
    }
    auto* state = player->AsActorState();
    if (g_bow.step == BowStep::Ready) {
        // 장착·무기 꺼내기 애니메이션이 끝난 뒤에만 입력한다.
        const bool ready = state && state->GetWeaponState() == RE::WEAPON_STATE::kDrawn &&
            player->GetEquippedObject(false) == weapon && player->GetCurrentAmmo() == ammo && player->GetItemCount(ammo) > 0;
        if (!ready || elapsed < 0.5f) {
            if (elapsed > 8.0f) {
                LogInfo(std::format("{} 장착 대기 시간 초과. 무기 {:08X}, 탄약 {:08X}.",
                    kBowScenes[static_cast<std::size_t>(scene)], weaponId, ammo->GetFormID()));
                g_bow.cursor = Bow::Cursor();
                g_bow.ammoBefore = player->GetItemCount(ammo);
                JudgeBowAttempt(player, observedWeapon, ammo);
            }
            return;
        }
        if (scene == BowScene::Archer && !g_bow.archerId && elapsed < 5.0f) {
            return;
        }
        if (scene == BowScene::Full && g_bow.sample == 1) {
            CheckBow(0, true, std::format("세대 1, 입력 세이브 '{}', 적대 표적 {:08X}, 장착 활 {:08X}, 화살 {}개, 키 {}.",
                g_cfg.baselineSave, target->GetFormID(), weaponId, player->GetItemCount(ammo), MeleeProbe::DescribeAttackBindings()));
        }
        AimPlayerAtPoint(player, scene == BowScene::ActorHit ? SpellsActorCenter(target.get()) :
            SpellsPointAtYaw(player->GetPosition(), g_bow.yaw, 160.0f, -110.0f, 0.0f));
        g_bow.cursor = Bow::Cursor();
        g_bow.ammoBefore = player->GetItemCount(ammo);
        LogInfo(std::format("활 탐침 시작 {} #{} 시도 {}.", kBowScenes[static_cast<std::size_t>(scene)], g_bow.sample, g_bow.attempt));
        if (scene == BowScene::Papyrus) {
            g_bow.vmSent = DispatchBowFire(player, observedWeapon);
            BowNext(BowStep::Observe);
        } else {
            MeleeProbe::SendAttackButton(true, 1.0f, 0.0f);
            g_bow.pressing = true;
            BowNext(BowStep::Hold);
        }
        return;
    }
    if (g_bow.step == BowStep::Hold) {
        const auto attack = state ? state->GetAttackState() : RE::ATTACK_STATE_ENUM::kNone;
        g_bow.fullyDrawn |= attack == RE::ATTACK_STATE_ENUM::kBowDrawn;
        bool release = g_bow.fullyDrawn || elapsed >= 3.0f;
        if (scene == BowScene::Short) {
            // 화살이 시위에 걸린 첫 틱에 놓는다. 주석을 내지 않는 리그는 짧은 시간으로도 시도한다.
            release = elapsed >= 0.12f && (attack == RE::ATTACK_STATE_ENUM::kBowAttached || elapsed >= 0.35f);
        } else if (crossbow) {
            release = elapsed >= kCrossbowTriggerSec;
        } else if (scene == BowScene::Archer && release && elapsed < 7.0f) {
            // 궁수가 실제로 발사한 틱에 놓아 두 사수가 같은 관측 구간 안에 들게 한다.
            const auto events = Bow::EventsSince(g_bow.cursor);
            release = std::ranges::any_of(events, [](const auto& e) {
                return e.kind == Bow::Kind::Launch && g_bow.archerId && e.actor == g_bow.archerId && e.handle;
            });
        }
        if (release) {
            MeleeProbe::SendAttackButton(true, 0.0f, elapsed);
            g_bow.pressing = false;
            BowNext(BowStep::Observe);
        } else {
            MeleeProbe::SendAttackButton(true, 1.0f, std::max(0.001f, elapsed));
        }
        return;
    }
    // 발사 주석·화살 비행·적중이 비동기로 끝날 시간을 준다. 동적 VM 콜백은 별도 시간 제한을 둔다.
    if (elapsed < 2.5f || (scene == BowScene::Papyrus && g_bow.vmSent &&
        !g_bow.vmComplete->load(std::memory_order_acquire) && elapsed < 12.0f)) {
        return;
    }
    JudgeBowAttempt(player, observedWeapon, ammo);
}

void RestoreBowCase(RE::PlayerCharacter* player, bool sameWorld)
{
    auto& c = g_bowCase;
    if (c.started && sameWorld) {
        AilmentRuntime::SetAilmentRollTargetForTest(0, Core::AilmentKind::Count);
        SaveLoad::UpdateState([&](PersistentState& state) {
            state.slots[kBowRootSlot] = *c.oldRoot;
            state.slots[kBowHeraldSlot] = *c.oldHerald;
            state.activeAuraMask = c.oldAuraMask;
            state.inputAssignments = c.oldInputs;
        });
        SaveLoad::SyncStateToStatEngine();
        if (auto* av = player ? player->AsActorValueOwner() : nullptr) {
            av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kMagickaRateMult, -c.regenDelta);
            if (c.iceAttackDelta != 0.0f)
                av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kAttackDamageMult, -std::exchange(c.iceAttackDelta, 0.0f));
        }
    }
    c.started = false;
}

RE::TESObjectWEAP* FindBowEnchantment(RE::ActorValue resistance)
{
    auto* db = RE::TESDataHandler::GetSingleton();
    RE::TESObjectWEAP* best = nullptr;
    float bestMagnitude = std::numeric_limits<float>::max();
    if (!db) return nullptr;
    for (auto* weapon : db->GetFormArray<RE::TESObjectWEAP>()) {
        if (!weapon || !weapon->IsBow() || !weapon->formEnchanting || !weapon->GetFile(0) ||
            weapon->GetFile(0)->GetFilename() != "Skyrim.esm") continue;
        for (const auto* effect : weapon->formEnchanting->effects) {
            if (!effect || !effect->baseEffect || effect->baseEffect->data.resistVariable != resistance ||
                effect->baseEffect->data.primaryAV != RE::ActorValue::kHealth || effect->effectItem.magnitude <= 0) continue;
            const float magnitude = effect->effectItem.magnitude;
            if (!best || magnitude < bestMagnitude || (magnitude == bestMagnitude && weapon->GetFormID() < best->GetFormID())) {
                best = weapon;
                bestMagnitude = magnitude;
            }
        }
    }
    return best;
}

void BeginBowCaseSeries(RE::PlayerCharacter* player)
{
    auto& c = g_bowCase;
    c = {};
    const auto state = SaveLoad::GetStateCopy();
    c.oldRoot = state.slots[kBowRootSlot];
    c.oldHerald = state.slots[kBowHeraldSlot];
    c.oldAuraMask = state.activeAuraMask;
    c.oldInputs = state.inputAssignments;
    c.started = true;
    auto* av = player->AsActorValueOwner();
    c.regenDelta = -av->GetActorValue(RE::ActorValue::kMagickaRateMult);
    av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kMagickaRateMult, c.regenDelta);
    for (std::size_t i = 0; i < c.enchantBows.size(); ++i) {
        auto* weapon = FindBowEnchantment(i == 0 ? RE::ActorValue::kResistFrost : RE::ActorValue::kResistShock);
        if (weapon) {
            c.enchantBows[i] = weapon->GetFormID();
            player->AddObjectToContainer(weapon, nullptr, 1, nullptr);
        }
    }
    // BW7의 일반 석궁 한 개에만 BW20의 실제 마법부여와 충전을 붙인다. 베이스 폼은 공유하므로 인벤토리 번호로 장착한다.
    auto* crossbow = RE::TESForm::LookupByID<RE::TESObjectWEAP>(g_bow.crossbow);
    auto* donor = RE::TESForm::LookupByID<RE::TESObjectWEAP>(c.enchantBows[1]);
    if (crossbow && donor && donor->formEnchanting && donor->amountofEnchantment > 0) {
        if (auto* list = UniqueIdUtil::CreateGameExtraDataList()) {
            list->Add(new RE::ExtraEnchantment(donor->formEnchanting, donor->amountofEnchantment));
            auto* charge = new RE::ExtraCharge();
            charge->charge = donor->amountofEnchantment;
            list->Add(charge);
            c.enchantedCrossbow = ItemTracker::AddObjectWithTrackedUniqueId(player, crossbow, list);
        }
    }
}

void ConfigureBowCase(const BowCaseSpec& spec)
{
    SaveLoad::UpdateState([&](PersistentState& state) {
        const auto gem = [&](std::string_view id, std::uint8_t sockets) {
            return Core::GemInstance{ .instanceId = state.nextGemInstanceId++, .gemId = std::string(id),
                .level = 1, .quality = 0, .xp = 0, .socketCount = sockets };
        };
        auto& root = state.slots[kBowRootSlot];
        root = { .slotIndex = kBowRootSlot, .occupied = true, .gem = gem(spec.gem, 2) };
        if (!spec.support.empty()) root.gem.socketedGems.push_back(gem(spec.support, 0));
        state.inputAssignments[static_cast<std::size_t>(Core::SkillInputSlot::BowRelease)] = kBowRootSlot;
        state.activeAuraMask = 0;
        if (g_bowCase.test == BowCase::Herald) {
            state.slots[kBowHeraldSlot] = { .slotIndex = kBowHeraldSlot, .occupied = true, .gem = gem("gem.HeraldOfAsh", 2) };
            state.activeAuraMask = 1u << kBowHeraldSlot;
        }
    });
    SaveLoad::SyncStateToStatEngine();
}

std::vector<std::pair<float, float>> BowCaseLayout(BowCase test)
{
    std::vector<std::pair<float, float>> offsets{ { kBowFeatureDistance, 0.0f } };
    if (test == BowCase::Pierce || test == BowCase::PierceBystander) {
        offsets.emplace_back(kBowFeatureDistance + kBowLineGap, 0.0f);
    } else if (test == BowCase::VolleyBystander) {
        offsets.emplace_back(kBowBystanderDistance, kBowBystanderDistance * std::tan(ProjectileGeometry::kSpreadStepRad));
    } else if (test == BowCase::Fork) {
        const float theta = std::numbers::pi_v<float> / 3.0f;
        for (const auto sign : { -1.0f, 1.0f }) {
            offsets.emplace_back(kBowFeatureDistance + kBowForkTargetGap * std::cos(theta), sign * kBowForkTargetGap * std::sin(theta));
        }
    } else if (test == BowCase::Ice) {
        // 양 끝의 두 파편을 서로 다른 적으로 받는다. 실제 C 위치를 얻으면 입사 방향에 맞춰 아래에서 정렬한다.
        for (const auto sign : {-1.0f, 1.0f})
            offsets.emplace_back(kBowFeatureDistance + kBowIceTargetGap * std::cos(kBowIceFixtureHalfRad),
                sign * kBowIceTargetGap * std::sin(kBowIceFixtureHalfRad));
    } else if (test == BowCase::Lightning) {
        // 양쪽 첫 표적을 확보한 뒤 한 줄기가 먼저 두 번 이어져도 다른 줄기의 두 표적이 반경 안에 남는다.
        for (int i = 0; i < 3; ++i) {
            const float side = kBowNearGap + i * kBowNearGap / 4;
            const float forward = kBowFeatureDistance + i * kBowNearGap;
            offsets.emplace_back(forward, side);
            offsets.emplace_back(forward, -side);
        }
    } else if (test == BowCase::Chain || test == BowCase::Poison || test == BowCase::Herald || test == BowCase::Dry) {
        offsets.emplace_back(kBowFeatureDistance, kBowNearGap);
    }
    return offsets;
}

std::string BowFailureEvidence(std::uint64_t cursor)
{
    const auto& c = g_bowCase;
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) return " 플레이어 없음.";
    std::vector<std::string> actors, records;
    const auto aimOrigin = SpellsPointAtYaw(player->GetPosition(), g_bow.yaw, 40.0f, 0.0f, 90.0f);
    for (std::size_t i = 0; i < g_bowTargets.size(); ++i) {
        const auto actor = g_bowTargets[i].get();
        if (!actor) continue;
        const auto center = SpellsActorCenter(actor.get());
        const auto ray = CastSpellsRay(player, aimOrigin, center);
        const auto hp = BowHealth::Read(actor.get());
        const auto before = c.shooting && i < c.healthBefore.size() ? c.healthBefore[i] : hp;
        actors.push_back(std::format("{:08X} 적대{} 거리{:.0f} 높이차{:.0f} HP{:.2f}→{:.2f} 최대{:.2f}→{:.2f} 손실{:.2f} 사선검사{} 첫 장애물{:08X}@{:.0f}",
            actor->GetFormID(), actor->IsHostileToActor(player), center.GetDistance(aimOrigin), center.z - aimOrigin.z, before.current,
            hp.current, before.maximum, hp.maximum, hp.LostSince(before), ray.checked, ray.refId, ray.hitDistance));
    }
    for (const auto& e : Bow::EventsSince(cursor)) {
        std::string_view kind;
        switch (e.kind) {
        case Bow::Kind::Launch: kind = "B"; break;
        case Bow::Kind::ChildLaunch: kind = "자식"; break;
        case Bow::Kind::RetryLaunch: kind = "몸통 재통과"; break;
        case Bow::Kind::ShooterRestore: kind = "사수 복원"; break;
        case Bow::Kind::Impact: kind = "C"; break;
        case Bow::Kind::HitData: kind = e.engineDamageBlocked ? "HitData(엔진 피해 0)" : "HitData"; break;
        case Bow::Kind::ArrowDamage: kind = "배율"; break;
        default: continue;
        }
        records.push_back(std::format("{} h{:08X} 사수{:08X} actorCause{:08X} aggressor{:08X} sourceRef{:08X} 무기{:08X} 대상{:08X} site{} flags{:X} 피해{:.2f}/{:.2f} 시작({:.0f},{:.0f},{:.0f}) 방향({:.2f},{:.2f},{:.2f})",
            kind, e.handle, e.shooter ? e.shooter : e.actor, e.actorCause, e.aggressor, e.sourceRef, e.weapon, e.target, e.site, e.flags,
            e.rawDamage, e.scaledDamage, e.origin[0], e.origin[1], e.origin[2], e.direction[0], e.direction[1], e.direction[2]));
    }
    return std::format(" 배치 [{}] 표적 [{}] 사수·actorCause·HitData [{}].", c.sceneSight, JoinStrings(actors, " / "),
        records.empty() ? "발사·충돌·HitData 미관측" : JoinStrings(records, " / "));
}

void AdvanceBowCase(bool passed, const std::string& detail, bool sceneFailure)
{
    auto& c = g_bowCase;
    const auto& spec = kBowCases[static_cast<std::size_t>(c.test)];
    const auto history = c.enchantedShots.empty() ? "" : std::format(" 연사 이력 [{}].", JoinStrings(c.enchantedShots, " / "));
    const auto line = std::format("{} 시도 {}. {}{}{}", sceneFailure ? "장면 실패" : passed ? "판정 통과" : "기능 실패", c.attempts,
        detail, history, passed ? "" : BowFailureEvidence(c.cursor));
    LogInfo(std::format("활 기능 {} {} {}", kBowChecks[spec.check], spec.gem, line));
    if (sceneFailure && c.attempts < kBowRetries) {
        c.step = BowCaseStep::Spawn;
        c.retryAfter = Clock::now() + std::chrono::seconds(1);
        return;
    }
    if (!passed || (c.test != BowCase::Control && c.test != BowCase::Brutality && c.test != BowCase::ShortDraw &&
        c.test != BowCase::Multishot && c.test != BowCase::Lightning && c.test != BowCase::CostControl)) {
        CheckBow(spec.check, passed, line);
    }
    c.attempts = 0;
    c.test = static_cast<BowCase>(static_cast<int>(c.test) + 1);
    c.step = BowCaseStep::Spawn;
}

void SampleBowStatus()
{
    auto& c = g_bowCase;
    for (std::size_t i = 0; i < g_bowTargets.size(); ++i) {
        const auto actor = g_bowTargets[i].get();
        const auto state = actor ? AilmentRuntime::GetStateCopy(actor->GetFormID()) : std::nullopt;
        if (!state) continue;
        if (i == 0) {
            c.chill |= state->chillRemaining > 0.0;
            c.shock |= state->shockRemaining > 0.0;
            const auto& freeze = state->poise[static_cast<std::size_t>(Core::PoiseKind::Freeze)];
            const double ratio = freeze.activeRemaining > 0.0 ? Core::ActiveRuleValues().poise.fullBuildupPercent / 100.0 : freeze.ratio;
            c.shotFreezePeak = std::max(c.shotFreezePeak, ratio);
            c.freeze |= freeze.activeRemaining > 0.0;
            c.freezeBuildup |= freeze.ratio > 0.0 || freeze.activeRemaining > 0.0;
        } else {
            c.neighborIgnited |= state->igniteRemaining > 0.0;
            if (state->activePoisonCount && !c.poison) {
                // 주 갱신은 DoT 틱 → 화살 효과 → AutoTest 순서다. 중독을 건 같은 틱에는 이웃에게 직접 피해가 없어야 한다.
                c.poison = true;
                c.poisonWithoutHit = std::abs(BowHealth::Read(actor.get()).LostSince(c.healthBefore[i])) < kBowFloatTolerance;
            }
        }
    }
}

// 출발 직후에만 시험 표적을 배치한다. 시위·카메라와 실제 B 출발점의 오차를 줄이고 실제 C와 피해를 기다린다.
void PlaceBowFlightTargets(RE::PlayerCharacter* player, const Bow::Entry& e)
{
    auto& c = g_bowCase;
    if (g_bowTargets.size() < 2 || !e.handle) return;
    const auto anchor = g_bowTargets.front().get();
    if (!anchor) return;
    const bool iceLaunch = c.test == BowCase::Ice && e.kind == Bow::Kind::Launch && e.actor == player->GetFormID();
    const bool iceImpact = c.test == BowCase::Ice && !c.placedIceAtImpact && e.kind == Bow::Kind::Impact &&
        e.target == anchor->GetFormID() && c.placedArrows.contains(e.handle);
    const bool fork = c.test == BowCase::Fork && e.flightKind == Core::BowFlightKind::Fork;
    const bool pierce = (c.test == BowCase::Pierce || c.test == BowCase::PierceBystander) && e.flightKind == Core::BowFlightKind::Pierce;
    const bool volley = c.test == BowCase::VolleyBystander && e.flightKind == Core::BowFlightKind::Volley;
    const bool childLaunch = e.kind == Bow::Kind::ChildLaunch || e.kind == Bow::Kind::RetryLaunch;
    if (!iceLaunch && !iceImpact && (!childLaunch || !(fork || pierce || volley))) return;
    const RE::NiPoint3 from{ e.origin[0], e.origin[1], e.origin[2] };
    RE::NiPoint3 dir{ e.direction[0], e.direction[1], e.direction[2] };
    if (dir.Length() < 0.001f || (!iceImpact && !c.placedArrows.insert(e.handle).second)) return;
    dir = ProjectileGeometry::NormalizeVec(dir);
    // 엔진은 C 속도를 맞은 면에서 돌아오는 방향으로도 보낸다(BW14 실측).
    if (iceImpact && dir.Dot(from - player->GetPosition()) < 0.0f) dir = -dir;
    const float lateral = dir.x * std::cos(g_bow.yaw) - dir.y * std::sin(g_bow.yaw);
    if (volley && lateral <= 0) return;
    const auto place = [&](std::size_t i, RE::NiPoint3 center) {
        if (i >= g_bowTargets.size()) return;
        const auto actor = g_bowTargets[i].get();
        if (!actor) return;
        center.z -= SpellsActorCenter(actor.get()).z - actor->GetPositionZ();
        if (std::abs(center.z - player->GetPositionZ()) <= kBowTargetMaxHeightDelta) actor->SetPosition(center, true);
    };
    if (iceLaunch || iceImpact) {
        c.placedIceAtImpact |= iceImpact;
        const auto origin = iceImpact ? from : from + dir * from.GetDistance(SpellsActorCenter(anchor.get()));
        place(1, origin + ProjectileGeometry::RotateYaw(dir, -kBowIceFixtureHalfRad) * kBowIceTargetGap);
        place(2, origin + ProjectileGeometry::RotateYaw(dir, kBowIceFixtureHalfRad) * kBowIceTargetGap);
    } else {
        // 게임 엔진이 보정한 발사선 위에 배치한다. 발사점에서 충분히 떨어져 방관자의 충돌체 내부에서 출발하지 않는다.
        const float ahead = volley ? kBowBystanderDistance : pierce ? kBowLineGap : kBowForkTargetGap;
        place(fork && lateral > 0 ? 2 : 1, from + dir * ahead);
    }
}

bool IsPositiveArrowHitData(const Bow::Entry& e)
{
    using Flag = RE::HitData::Flag;
    constexpr auto excluded = static_cast<std::uint32_t>(Flag::kPredictDamage) | static_cast<std::uint32_t>(Flag::kExplosion) |
        static_cast<std::uint32_t>(Flag::kBash) | static_cast<std::uint32_t>(Flag::kMeleeAttack);
    return e.kind == Bow::Kind::HitData && e.handle && !e.engineDamageBlocked && !(e.flags & excluded) &&
        std::isfinite(e.rawDamage) && e.rawDamage > 0.0;
}

void JudgeBowCase(RE::PlayerCharacter* player)
{
    auto& c = g_bowCase;
    const auto test = c.test;
    const auto& spec = kBowCases[static_cast<std::size_t>(test)];
    const auto target = g_bowTargets.front().get();
    if (!target) return AdvanceBowCase(false, "표적 핸들이 만료되었습니다.", true);
    const auto events = Bow::EventsSince(c.cursor);
    if (std::ranges::any_of(events, [](const auto& e) { return e.kind == Bow::Kind::Gap; })) {
        return AdvanceBowCase(false, "탐침 기록이 넘쳐 실제 발사 수를 판정할 수 없습니다.", true);
    }
    const auto anchorId = target->GetFormID();
    auto primary = std::ranges::find_if(events, [&](const auto& e) {
        return e.kind == Bow::Kind::ArrowDamage && e.target == anchorId && e.flightKind == Core::BowFlightKind::Primary &&
            std::isfinite(e.rawDamage) && e.rawDamage > 0.0;
    });
    if (test == BowCase::CrossbowEnchant) {
        const auto launched = std::ranges::find_if(events, [&](const auto& e) {
            return e.kind == Bow::Kind::Launch && e.arrow && e.handle && e.actor == player->GetFormID() && e.weapon == g_bow.crossbow;
        });
        primary = std::ranges::find_if(events, [&](const auto& e) {
            return launched != events.end() && IsPositiveArrowHitData(e) && e.handle == launched->handle && e.target == anchorId;
        });
    } else if (test == BowCase::LightningWall) {
        primary = std::ranges::find_if(events, [](const auto& e) {
            return e.kind == Bow::Kind::Impact && e.hit == Bow::Hit::Terrain && e.arrow && e.shot;
        });
        if (primary == events.end()) return AdvanceBowCase(false, "조준 지면에 추적 중인 화살이 닿지 않았습니다.", true);
    }
    const auto actorImpact = std::ranges::any_of(events, [&](const auto& e) {
        return e.kind == Bow::Kind::Impact && e.target == anchorId && e.hit == Bow::Hit::Actor &&
            (test != BowCase::CrossbowEnchant || primary == events.end() || e.handle == primary->handle);
    });
    if (primary == events.end()) {
        const bool lostHealth = BowHealth::Read(target.get()).LostSince(c.healthBefore[0]) > kBowFloatTolerance;
        return AdvanceBowCase(false, std::format("이번 화살의 C 적중 {}, HP 감소 {}, 표적 사망 {}, 해당 핸들의 {} 미관측.",
            actorImpact, lostHealth, target->IsDead(), test == BowCase::CrossbowEnchant ? "석궁 볼트 발사·양의 엔진 HitData" : "양의 배율 처리"), !actorImpact);
    }
    const auto hp = BowHealth::Read(target.get());
    BowHitSample sample{ primary->rawDamage, primary->scaledDamage, hp.LostSince(c.healthBefore[0]), primary->power, anchorId, primary->critical, primary->typedDamage };
    const bool ratioCase = test == BowCase::Control || test == BowCase::Brutality || test == BowCase::Removed ||
        test == BowCase::ShortDraw || test == BowCase::FullDraw || test == BowCase::Pierce || test == BowCase::Fork || test == BowCase::Chain;
    if (ratioCase && test != BowCase::ShortDraw && !c.fullyDrawn) {
        return AdvanceBowCase(false, "완전 당김이 관측되지 않아 피해 비교를 다시 잽니다.", true);
    }
    if (ratioCase && primary->critical) {
        return AdvanceBowCase(false, "치명타가 섞여 비치명 피해 비율을 다시 잽니다.", true);
    }
    const double scale = sample.raw > 0.0 ? sample.scaled / sample.raw : 0.0;
    unsigned payments = 0, children = 0, secondaryHits = 0, hurtNeighbors = 0;
    double paid = 0.0;
    Core::BowFlightKind childKind = Core::BowFlightKind::Volley;
    if (test == BowCase::Pierce || test == BowCase::PierceBystander) childKind = Core::BowFlightKind::Pierce;
    if (test == BowCase::Fork) childKind = Core::BowFlightKind::Fork;
    if (test == BowCase::Chain) childKind = Core::BowFlightKind::Chain;
    std::set<std::uint32_t> childHandles, hitNeighbors;
    unsigned engineHitChildren = 0;
    std::map<std::uint32_t, float> childPowerRequests;
    bool childImpactWithoutDamage = false;
    const auto* support = spec.support.empty() ? nullptr : g_dataPack->FindGem(std::string(spec.support), 1);
    const auto* supportRow = support ? support->GetLevel(1) : nullptr;
    const auto more = [&](const std::string& key) { return supportRow ? 1.0 + supportRow->GetStat(key) / 100.0 : 0.0; };
    const double expectedPrimary = test == BowCase::Chain ? more("support_chain_hit_damage_+%_final") : 1.0;
    const double expectedChild = test == BowCase::Fork ? more("support_fork_forked_projectile_damage_+%_final") :
        test == BowCase::Pierce ? more("support_pierce_projectile_damage_+%_final_if_pierced_enemy") :
        test == BowCase::Chain ? expectedPrimary * more("support_chain_hit_damage_+%_final_after_chaining") : expectedPrimary;
    bool childRatiosMatch = true, bystanderTouched = false, bystanderHurt = false;
    std::vector<std::string> childRatios;
    for (const auto& e : events) {
        if (e.kind == Bow::Kind::Cost) { ++payments; paid += e.amount; }
        if ((e.kind == Bow::Kind::ChildLaunch || e.kind == Bow::Kind::RetryLaunch) &&
            primary->shot && e.shot == primary->shot && e.flightKind == childKind) {
            childHandles.insert(e.handle);
            if (e.kind == Bow::Kind::ChildLaunch) {
                ++children;
                childPowerRequests.emplace(e.handle, e.power);
            }
        }
    }
    for (std::size_t i = 1; i < g_bowTargets.size(); ++i) {
        const auto other = g_bowTargets[i].get();
        if (!other) continue;
        const auto loss = BowHealth::Read(other.get()).LostSince(c.healthBefore[i]);
        const bool hurt = loss > kBowFloatTolerance;
        if (hurt) ++hurtNeighbors;
        std::set<std::uint32_t> impacts, damages, engineHits;
        for (const auto& e : events) {
            if (e.target != other->GetFormID() || !childHandles.contains(e.handle)) continue;
            if (e.kind == Bow::Kind::Impact && e.hit == Bow::Hit::Actor) impacts.insert(e.handle);
            if (IsPositiveArrowHitData(e)) engineHits.insert(e.handle);
            if (e.kind == Bow::Kind::ArrowDamage && e.shot == primary->shot && e.scaledDamage > 0.0) {
                if (!damages.insert(e.handle).second) childRatiosMatch = false;
                if (hurt) hitNeighbors.insert(e.target);
                if (test == BowCase::Pierce || test == BowCase::Fork || test == BowCase::Chain) {
                    const double scaleHere = e.rawDamage > 0 ? e.scaledDamage / e.rawDamage : 0.0;
                    childRatiosMatch &= std::abs(scaleHere - expectedChild) < kBowFloatTolerance;
                    const auto engine = std::ranges::find_if(events, [&](const auto& hit) {
                        return IsPositiveArrowHitData(hit) && hit.handle == e.handle && hit.target == e.target &&
                            std::abs(hit.rawDamage - e.rawDamage) < kBowFloatTolerance;
                    });
                    childRatiosMatch &= engine != events.end();
                    childRatios.push_back(std::format("{:08X} 엔진 HitData site{} 피해 {:.2f}→{:.2f} 배율 {:.3f} 생명 손실 {:.2f}", e.handle,
                        engine != events.end() ? engine->site : -1,
                        e.rawDamage, e.scaledDamage, scaleHere, loss));
                }
            }
        }
        engineHitChildren += static_cast<unsigned>(engineHits.size());
        childImpactWithoutDamage |= impacts != damages || damages != engineHits || (!damages.empty() && !hurt);
        if (i == 1 && (test == BowCase::VolleyBystander || test == BowCase::PierceBystander)) {
            bystanderTouched = !impacts.empty();
            bystanderHurt = hurt || !damages.empty();
        }
    }
    secondaryHits = static_cast<unsigned>(hitNeighbors.size());
    const auto effects = BowGemRuntime::Counts();
    const auto lightning = effects.lightningHits - c.effectsBefore.lightningHits;
    const auto ice = effects.shardsLaunched - c.effectsBefore.shardsLaunched;
    const auto iceHits = effects.shardHits - c.effectsBefore.shardHits;
    const auto poison = effects.poisonApplications - c.effectsBefore.poisonApplications;
    const auto& root = *g_dataPack;
    const auto* gem = root.FindGem(std::string(spec.gem), 1);
    const double manaDrop = c.manaBefore - c.minMana;
    const double lifeDrop = c.hpAtRelease - c.minPlayerHp;
    const bool costOnce = (c.expectedMagicka > 0 || c.expectedLife > 0) && payments == 1 &&
        std::abs(paid - c.expectedMagicka - c.expectedLife) < 0.01 && std::abs(manaDrop - c.expectedMagicka) < kBowManaTolerance &&
        std::abs(lifeDrop - c.expectedLife) < kBowManaTolerance;
    const auto ammo = RE::TESForm::LookupByID<RE::TESAmmo>(test == BowCase::CrossbowEnchant ? g_bow.bolt : kBowAmmo);
    const auto ammoSpent = c.ammoBefore - player->GetItemCount(ammo);
    bool success = false, missedChild = false;
    std::string extra;
    switch (test) {
    case BowCase::Control:
    case BowCase::Removed: {
        success = primary->shot && sample.healthLoss > 0 && std::abs(scale - 1.0) < kBowFloatTolerance;
        if (test == BowCase::Control) c.control = sample;
        else {
            const auto* brutality = root.FindGem("sup.Brutality1", 1);
            const auto expected = brutality && brutality->GetLevel(1) ?
                1.0 + brutality->GetLevel(1)->GetStat("support_brutality_physical_damage_+%_final") / 100.0 : 0.0;
            const bool typed = brutality && brutality->GetLevel(1) &&
                brutality->GetLevel(1)->GetStat("non_skill_base_all_damage_%_to_gain_as_physical") == 25;
            const double before = c.control.raw > 0.0 ? c.control.scaled / c.control.raw : 0.0;
            const double linked = c.boosted.raw > 0.0 ? c.boosted.scaled / c.boosted.raw : 0.0;
            success &= c.boosted.targetId == sample.targetId && c.control.targetId == sample.targetId &&
                c.control.healthLoss > 0 && c.boosted.healthLoss > 0 &&
                std::abs(before - 1.0) < kBowFloatTolerance && std::abs(linked - expected) < kBowFloatTolerance;
            if (typed) {
                const auto ratio = [](const BowHitSample& hit) { return hit.raw > 0.0 ? hit.typedDamage / hit.raw : 0.0; };
                const auto plain = ratio(c.control);
                success &= plain > 0.0 && std::abs(ratio(c.boosted) / plain - 1.25) < kBowFloatTolerance &&
                    std::abs(ratio(sample) / plain - 1.0) < kBowFloatTolerance;
                extra = std::format(" 속성 계산 후 대상 보정 전 배율 {:.3f}/{:.3f}/{:.3f}.",
                    plain, ratio(c.boosted), ratio(sample));
            }
            extra += std::format(" 보조 전·장착·제거 HitData 배율 {:.3f}/{:.3f}/{:.3f}, 보조 기대 {:.3f}, 생명 손실 {:.2f}/{:.2f}/{:.2f}.",
                before, linked, scale, expected, c.control.healthLoss, c.boosted.healthLoss, sample.healthLoss);
        }
        break;
    }
    case BowCase::Brutality:
        c.boosted = sample;
        success = primary->shot && sample.healthLoss > 0.0;
        break;
    case BowCase::Multishot:
    case BowCase::MultishotShort: {
        const auto* s = root.FindGem("sup.Multishot1", 1);
        const auto source = std::ranges::find_if(events, [&](const auto& e) {
            return e.kind == Bow::Kind::Launch && e.arrow && e.handle == primary->handle;
        });
        if (source == events.end()) return AdvanceBowCase(false, "원래 화살의 B 발사 power 실측을 찾지 못했습니다.", true);
        if (test == BowCase::Multishot) {
            if (!c.fullyDrawn) return AdvanceBowCase(false, "다중 사격의 완전 당김을 관측하지 못했습니다.", true);
            c.volleyFullPower = source->power;
        } else if (source->power >= c.volleyFullPower * kBowDistinctDrawRatio) {
            return AdvanceBowCase(false, "짧게 당긴 다중 사격의 power가 완전 당김과 구분되지 않았습니다.", true);
        }
        std::vector<float> requested, measured;
        for (const auto& [handle, power] : childPowerRequests) {
            requested.push_back(power);
            if (const auto iter = c.volleyEnginePowers.find(handle); iter != c.volleyEnginePowers.end()) measured.push_back(iter->second);
        }
        const auto matchesSource = [&](float value) { return std::abs(value - source->power) < kBowFloatTolerance; };
        success = s && s->GetLevel(1) && primary->shot && children == s->GetLevel(1)->GetStat("number_of_additional_projectiles") &&
            ammoSpent == 1 && payments == 0 && std::ranges::all_of(requested, matchesSource) && std::ranges::all_of(measured, matchesSource);
        missedChild = success && measured.size() != children;
        success &= !missedChild;
        extra = std::format(" {} 당김. 원래 화살 B 실측 {:.3f}, 추가 화살 지정 [{}], 비행 중 엔진 실측 [{}].",
            test == BowCase::Multishot ? "완전" : "짧은", source->power, BowPowers(requested), BowPowers(measured));
        break;
    }
    case BowCase::Pierce:
    case BowCase::Chain:
    case BowCase::Fork: {
        unsigned restored = 0, attempted = 0, earlyContacts = 0;
        std::vector<std::string> shooters;
        for (const auto handle : childHandles) {
            const Bow::Entry* lastRestore = nullptr;
            const Bow::Entry* firstContact = nullptr;
            for (const auto& e : events) {
                if (e.handle != handle) continue;
                if (e.kind == Bow::Kind::ShooterRestore) lastRestore = &e;
                if (e.kind == Bow::Kind::Impact && !firstContact) firstContact = &e;
            }
            if (lastRestore) {
                ++attempted;
                restored += lastRestore->shooter == player->GetFormID() && lastRestore->actorCause == player->GetFormID();
                shooters.push_back(std::format("{:08X} 사수 {:08X}→{:08X} actorCause {:08X}", handle, lastRestore->actor,
                    lastRestore->shooter, lastRestore->actorCause));
            } else if (firstContact) {
                ++earlyContacts;
                shooters.push_back(std::format("{:08X} 복원 관측 전 C 사수 {:08X} actorCause {:08X}", handle,
                    firstContact->shooter, firstContact->actorCause));
            } else {
                shooters.push_back(std::format("{:08X} 복원·C 미관측", handle));
            }
        }
        success = sample.healthLoss > 0 && children == (test == BowCase::Fork ? 2u : 1u) && secondaryHits == children && !childImpactWithoutDamage &&
            restored == attempted && engineHitChildren == children && std::abs(scale - expectedPrimary) < kBowFloatTolerance && childRatiosMatch;
        missedChild = restored == attempted && children == (test == BowCase::Fork ? 2u : 1u) && secondaryHits < children && !childImpactWithoutDamage;
        extra = std::format(" 후속 표적의 양의 엔진 물리 HitData {}개 핸들.", engineHitChildren);
        if (childImpactWithoutDamage) extra += " 후속 화살의 C·엔진 HitData·배율 적용 핸들이 다르거나 양의 생명 손실이 누락됐습니다.";
        else if (missedChild) extra += " 후속 화살이 배치한 추가 표적을 빗나갔습니다.";
        extra += std::format(" 최초 배율 {:.3f}/{:.3f}, 후속 기대 {:.3f}, 후속 실측 [{}]. 사수 복원 {}/{}핸들, 복원 관측 전 충돌 {}핸들 [{}].",
            scale, expectedPrimary, expectedChild, JoinStrings(childRatios, ","), restored, attempted, earlyContacts, JoinStrings(shooters, " / "));
        break;
    }
    case BowCase::CostControl:
        success = costOnce && primary->shot && sample.healthLoss > 0;
        c.basePoeCost = c.supportedPoeCost;
        c.basePaid = paid;
        break;
    case BowCase::SupportedCost:
        success = costOnce && primary->shot && sample.healthLoss > 0 && c.basePoeCost > 0 && c.basePaid > 0 &&
            c.supportedPoeCost > c.basePoeCost && paid > c.basePaid;
        extra = std::format(" PoE 비용 기본 {:.2f}, 보조 {:.2f}, 발사당 실제 차감 {:.2f}→{:.2f}. 공통식 매지카 {:.3f}·생명 {:.3f}, 실측 {:.3f}·{:.3f}.",
            c.basePoeCost, c.supportedPoeCost, c.basePaid, paid, c.expectedMagicka, c.expectedLife, manaDrop, lifeDrop);
        break;
    case BowCase::VolleyBystander:
    case BowCase::PierceBystander:
        success = primary->shot && children && bystanderTouched && !bystanderHurt;
        missedChild = children && !bystanderTouched && !bystanderHurt;
        extra = std::format(" 후속 화살과 비적대 방관자 C 접촉 {}, 양의 피해 또는 생명 감소 {}.", bystanderTouched, bystanderHurt);
        break;
    case BowCase::Lightning: {
        const auto* main = gem ? gem->FindStatSet(1) : nullptr;
        const auto* beam = gem ? gem->FindStatSet(2) : nullptr;
        const auto expected = main && beam ? main->GetEffectiveStat(1, "lightning_arrow_maximum_number_of_extra_targets") *
            (1 + beam->GetEffectiveStat(1, "number_of_chains")) : 0.0;
        success = costOnce && lightning == expected && hurtNeighbors == expected && c.shock;
        extra = std::format(" 두 방향 줄기와 후속 연쇄 적중 {}(기대 {}), 주 표적 감전 {}.", lightning, expected, c.shock);
        break;
    }
    case BowCase::LightningWall:
        success = costOnce && lightning > 0 && sample.healthLoss > 0.0;
        extra = " 지면에 맞은 화살의 번개가 옆 표적을 때렸는지 확인.";
        break;
    case BowCase::Ice: {
        const auto* shards = gem ? gem->FindStatSet(2) : nullptr;
        const bool measuredAll = ice > 1 && effects.shardDirections == ice;
        // 인접 두 파편의 각도 간격 절반까지 허용한다. 8발이면 30° ±2.14°이다.
        const double tolerance = ice > 1 ? kBowIceFixtureSpreadDeg / (2.0 * (ice - 1)) : 0.0;
        const bool spreadMatches = measuredAll && std::abs(effects.shardSpreadDeg - kBowIceFixtureSpreadDeg) <= tolerance;
        const double chillPercent = c.iceChillPercentPerDamage * sample.scaled;
        const auto& rule = Core::ActiveRuleValues().chill;
        const bool aboveThreshold = chillPercent >= rule.minPercent;
        success = costOnce && shards && ice == shards->GetEffectiveStat(1, "base_number_of_projectiles") &&
            iceHits > 0 && hurtNeighbors > 0 && aboveThreshold && c.chill && c.freezeBuildup && spreadMatches;
        missedChild = costOnce && shards && ice == shards->GetEffectiveStat(1, "base_number_of_projectiles") &&
            (!measuredAll || (spreadMatches && (iceHits == 0 || !aboveThreshold)));
        extra = std::format(" 실제 궤적 {}/{}개, 전체 펼침각 {:.2f}도(기대 {:.1f} ±{:.2f}도). 주 표적 HP {:.2f}→{:.2f}, 적중 환산 냉각 {:.1f}%·문턱 {:.1f}%, 냉각 {} 동결 축적 {}.",
            effects.shardDirections, ice, effects.shardSpreadDeg, kBowIceFixtureSpreadDeg, tolerance, c.healthBefore.front().current,
            hp.current, chillPercent, rule.minPercent, c.chill, c.freezeBuildup);
        break;
    }
    case BowCase::Poison:
        success = costOnce && poison > 0 && c.poison && c.poisonWithoutHit && hurtNeighbors > 0;
        extra = std::format(" 이웃 중독 {}, 부여 틱의 직접 피해 없음 {}, 이후 생명 감소 표적 {}.", c.poison, c.poisonWithoutHit, hurtNeighbors);
        break;
    case BowCase::Dry:
        success = !primary->shot && sample.healthLoss > 0.0 && std::abs(scale - 1.0) < kBowFloatTolerance &&
            payments == 0 && manaDrop < 0.01 && !lightning && !hurtNeighbors;
        break;
    case BowCase::ShortDraw:
        c.shortDraw = sample;
        success = primary->shot && sample.healthLoss > 0.0 && !c.fullyDrawn;
        if (!success && c.fullyDrawn) return AdvanceBowCase(false, "짧게 놓기 전에 완전 당김 상태에 도달했습니다.", true);
        break;
    case BowCase::FullDraw: {
        const auto rawRatio = c.shortDraw.raw / sample.raw;
        const auto powerRatio = sample.power > 0 ? c.shortDraw.power / sample.power : 0.0;
        const auto finalRatio = sample.scaled > 0.0 ? c.shortDraw.scaled / sample.scaled : 0.0;
        // BW17의 원시 HitData는 이미 당김을 반영한다. 짧은/완전 비율이 배율 처리 뒤에도 같은지 검사한다.
        success = c.shortDraw.targetId == sample.targetId && c.fullyDrawn && sample.power > c.shortDraw.power && powerRatio > 0.0 && powerRatio < kBowDistinctDrawRatio &&
            c.shortDraw.healthLoss > 0.0 && sample.healthLoss > 0.0 && rawRatio < kBowDistinctDrawRatio &&
            std::abs(rawRatio - powerRatio) < kBowDrawRatioTolerance && std::abs(rawRatio - finalRatio) < kBowFloatTolerance;
        extra = std::format(" 짧은/완전 원시 피해 {:.2f}/{:.2f}={:.3f}, 보정 뒤 비율 {:.3f}, power {:.3f}/{:.3f}={:.3f}, 생명 손실 {:.2f}/{:.2f}.",
            c.shortDraw.raw, sample.raw, rawRatio, finalRatio, c.shortDraw.power, sample.power, powerRatio, c.shortDraw.healthLoss, sample.healthLoss);
        break;
    }
    case BowCase::Herald:
        success = target->IsDead() && c.neighborIgnited && NativeAttackRuntime::GetTriggerCounts().ash > c.heraldBefore.ash &&
            NativeAttackRuntime::GetDiagnosticsForTest().lastKillSource == static_cast<int>(Core::KillSource::WeaponHit);
        extra = std::format(" 활 결정타 {}, 재의 전령 발동 {}, 이웃 점화 {}.", target->IsDead(),
            NativeAttackRuntime::GetTriggerCounts().ash - c.heraldBefore.ash, c.neighborIgnited);
        break;
    case BowCase::FrostEnchant:
    case BowCase::CrossbowEnchant:
    case BowCase::ShockEnchant: {
        const auto diag = NativeAttackRuntime::GetDiagnosticsForTest();
        const bool matched = diag.weaponElementMatched > c.shotElementMatchedBefore;
        const bool elementHit = diag.weaponElementHits > c.shotElementHitsBefore;
        const bool frost = test == BowCase::FrostEnchant;
        const bool crossbow = test == BowCase::CrossbowEnchant;
        const bool bound = crossbow && std::ranges::any_of(events, [&](const auto& e) {
            return e.kind == Bow::Kind::ArrowDamage && e.handle == primary->handle && e.shot != 0;
        });
        success = (crossbow ? elementHit && !bound && actorImpact && sample.healthLoss > 0.0 && ammoSpent == 1 && payments == 0 : matched) &&
            (frost ? c.freeze : c.shock);
        const unsigned number = ++c.enchantHits;
        const double gain = c.shotFreezePeak - c.shotFreezeBefore;
        const double full = Core::ActiveRuleValues().poise.fullBuildupPercent / 100.0;
        const double seconds = std::chrono::duration<double>(Clock::now() - c.enchantStarted).count();
        // 실제 원소 몫·냉기 저항을 거친 한 발의 증가량으로 남은 사격에 필요한 최대 생명을 역산한다.
        // 3발분의 실제 생명 손실은 남겨 다음 비치명·치명 적중 한 번에 쓰러지는 장면을 피한다.
        constexpr double kFrostSurvivalHits = 3.0;
        if (frost && !success && matched && !target->IsDead() && gain > kBowFloatTolerance && number < kBowMaxEnchantedHits) {
            const double needed = (full - c.shotFreezePeak) / (kBowMaxEnchantedHits - number);
            if (needed > gain) {
                const double goal = std::max(kFrostSurvivalHits * sample.healthLoss, hp.maximum * gain / needed);
                c.enchantLifeGoal = std::min(c.enchantLifeGoal, static_cast<float>(goal));
                LimitBowEnchantTargetHealth(target.get(), c.enchantLifeGoal);
            }
        }
        const auto physical = crossbow ? std::format("볼트 HitData {:.2f}", sample.raw) : std::format("물리{:.2f}/{:.2f}", sample.raw, sample.scaled);
        extra = std::format("{}발 h{:08X}, HP{:.2f}→{:.2f} 최대{:.2f}→{:.2f} 사망{}, {}, 마법부여 {}건·무기일치 {}건·무기피해 {:.2f}, 동결축적 {:.1f}%→최고 {:.1f}%({:+.1f}%p), 동결{} 감전{}, 다음 최대 {:.2f}, 연사 {:.1f}초",
            number, primary->handle, c.healthBefore.front().current, hp.current, c.healthBefore.front().maximum, hp.maximum, target->IsDead(), physical,
            diag.weaponElementHits - c.enchantBefore.weaponElementHits, diag.weaponElementMatched - c.enchantBefore.weaponElementMatched,
            diag.weaponElementDamage, 100.0 * c.shotFreezeBefore, 100.0 * c.shotFreezePeak, 100.0 * gain, c.freeze, c.shock,
            target->GetActorValueMax(RE::ActorValue::kHealth), seconds);
        if (crossbow) extra += std::format(", 석궁 {:08X} 볼트 {:08X} HitData site{}·C {}·HP손실 {:.2f}·원소 판정 {}·활 칸 적용 {}·볼트 소모 {}·비용 {}회",
            g_bow.crossbow, g_bow.bolt, primary->site, actorImpact, sample.healthLoss, elementHit, bound, ammoSpent, payments);
        c.enchantedShots.push_back(extra);
        LogInfo(std::format("활 마법부여 개별 사격 {}{}", extra, BowFailureEvidence(c.cursor)));
        const bool canContinue = number < kBowMaxEnchantedHits || (frost && matched && gain > kBowFloatTolerance);
        if (!success && !target->IsDead() && canContinue && (!frost || seconds < kBowFrostSeriesLimitSec)) {
            // 피해 보정의 음수 범위 안에서만 현재 체력을 채운다. 외부의 최대 생명 변화는 회복할 양에 섞지 않는다.
            const auto nextHp = BowHealth::Read(target.get());
            const float missing = std::min(-nextHp.damage, c.enchantLifeGoal - nextHp.current);
            if (missing > 0.0f) target->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kHealth, missing);
            c.step = BowCaseStep::Draw;
            c.since = Clock::now();
            return;
        }
        if (crossbow) return AdvanceBowCase(success, extra, false);
        break;
    }
    case BowCase::Finished: break;
    }
    const auto detail = std::format("화살 {:08X} 발사 {} 표적 {:08X}, power {:.3f} 치명타 {}, 원시/배율 뒤 피해 {:.2f}/{:.2f}, 생명 감소 {:.2f}, 추가 화살 {} 이웃 적중 {} 생명 감소 표적 {}, "
        "탄약 {}, 비용 {}회 {:.2f}(매지카 감소 {:.2f}), 번개 {}, 파편 {}/{}, 중독 {}.{}", primary->handle, primary->shot, anchorId, sample.power, sample.critical,
        sample.raw, sample.scaled, sample.healthLoss, children, secondaryHits, hurtNeighbors, ammoSpent, payments, paid, manaDrop,
        lightning, iceHits, ice, poison, extra);
    AdvanceBowCase(success, detail, missedChild);
}

void TickBowCases(RE::PlayerCharacter* player, Clock::time_point now)
{
    auto& c = g_bowCase;
    if (!c.started || !player || CurrentWorldEpoch() != g_bow.epoch) {
        return FinishAndScheduleQuit("활 기능 시험의 월드가 바뀌었습니다.");
    }
    if (c.test == BowCase::Finished) {
        ReleaseBowScene();
        return;
    }
    const auto test = c.test;
    const auto& spec = kBowCases[static_cast<std::size_t>(test)];
    const bool crossbow = test == BowCase::CrossbowEnchant;
    const bool enchanted = crossbow || test == BowCase::FrostEnchant || test == BowCase::ShockEnchant;
    const bool bystander = test == BowCase::VolleyBystander || test == BowCase::PierceBystander;
    const auto weaponId = crossbow ? g_bow.crossbow : enchanted ? c.enchantBows[test == BowCase::FrostEnchant ? 0 : 1] : kBowWeapon;
    auto* weapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(weaponId);
    auto* ammo = RE::TESForm::LookupByID<RE::TESAmmo>(crossbow ? g_bow.bolt : kBowAmmo);
    auto* equip = RE::ActorEquipManager::GetSingleton();
    if (!weapon || !ammo || !equip) {
        if (c.step == BowCaseStep::Spawn) ++c.attempts;
        return AdvanceBowCase(false, "이 장면의 무기·탄약·장착 관리자를 찾지 못했습니다.", true);
    }
    auto* av = player->AsActorValueOwner();
    auto* instance = crossbow ? ItemTracker::FindExtraListByKey(player, weapon, c.enchantedCrossbow) : nullptr;
    if (crossbow && (!instance || !instance->HasType<RE::ExtraEnchantment>())) {
        if (c.step == BowCaseStep::Spawn) ++c.attempts;
        return AdvanceBowCase(false, "BW20 마법부여와 충전을 붙인 석궁 인스턴스를 찾지 못했습니다.", true);
    }
    const bool equipped = player->GetEquippedObject(false) == weapon && (!crossbow || instance->HasType<RE::ExtraWorn>());
    const auto next = [&](BowCaseStep step) { c.step = step; c.since = now; };
    const auto elapsed = std::chrono::duration<float>(now - c.since).count();
    if (c.step == BowCaseStep::Spawn) {
        if (now < c.retryAfter) return;
        if (c.iceAttackDelta != 0.0f)
            av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kAttackDamageMult, -std::exchange(c.iceAttackDelta, 0.0f));
        c.cursor = Bow::Cursor();
        c.shooting = false;
        c.enchantedShots.clear();
        c.nextEquipRetry = 0.0f;
        const bool keepTarget = (test == BowCase::Brutality || test == BowCase::Removed || test == BowCase::FullDraw) &&
            g_bowTargets.size() == 1 && g_bowTargets.front().get() && !g_bowTargets.front().get()->IsDead();
        ++c.attempts;
        if (!keepTarget) QueueTestActorDeletes(g_bowTargets);
        RestorePlayerVitals(player, true, true);
        DisableSpellsOutsiders(player);
        ConfigureBowCase(spec);
        c.layout = BowCaseLayout(test);
        if (!keepTarget) {
            SpellJob job{};
            job.targets = c.layout;
            if (test == BowCase::Chain || test == BowCase::Lightning) job.kind = SpellJobKind::Chain;
            g_bow.yaw = PickSpellsDirection(player, job);
            const auto sight = ScoreSpellsDirection(player, job, g_bow.yaw);
            c.sceneSight = std::format("yaw{:.2f} 광선{} 장애{} {}", g_bow.yaw, sight.rays, sight.blocked, JoinStrings(sight.blocks, ","));
            if (test == BowCase::Lightning && (!sight.rayChecked || sight.blocked)) {
                return AdvanceBowCase(false, "여섯 번개 표적을 놓을 바닥·사선을 확보하지 못했습니다.", true);
            }
            player->SetAngle({ 0.0f, 0.0f, g_bow.yaw });
            MoveSpellsAlliesBehind(player, true);
            for (std::size_t i = 0; i < c.layout.size(); ++i) {
                const auto [forward, side] = c.layout[i];
                const auto npc = bystander && i == 1 ? kNeutralNpcId : kGemsTargetNpcId;
                g_bowTargets.push_back(SpawnNpcInFrontOfPlayer(player, npc, forward, side, 0.0f, false));
            }
        }
        player->DrawWeaponMagicHands(equipped);
        if (player->GetCurrentAmmo() != ammo) equip->EquipObject(player, ammo, nullptr, player->GetItemCount(ammo), nullptr, false, true, false, true);
        c.enchantHits = 0;
        c.enchantLifeGoal = kEnchantTargetLife;
        c.chill = c.shock = c.freeze = c.freezeBuildup = c.poison = c.poisonWithoutHit = c.neighborIgnited = false;
        c.heraldBefore = NativeAttackRuntime::GetTriggerCounts();
        c.enchantBefore = NativeAttackRuntime::GetDiagnosticsForTest();
        if (test == BowCase::Dry) {
            av->DamageActorValue(RE::ActorValue::kMagicka, std::max(0.0f, av->GetActorValue(RE::ActorValue::kMagicka)));
        }
        next(BowCaseStep::Settle);
        return;
    }
    if (g_bowTargets.empty()) return AdvanceBowCase(false, "표적 소환 실패.", true);
    const auto target = g_bowTargets.front().get();
    if (!target) return AdvanceBowCase(false, "표적을 불러오지 못했습니다.", true);
    if (c.step == BowCaseStep::Settle) {
        if (bystander) MakeProbeTargetsHostile(player, {g_bowTargets.front()});
        else MakeProbeTargetsHostile(player, g_bowTargets);
        bool ready = true;
        for (std::size_t i = 0; i < g_bowTargets.size(); ++i) {
            const auto actor = g_bowTargets[i].get();
            ready &= actor && actor->Is3DLoaded() && !actor->IsDead() && actor->IsHostileToActor(player) == !(bystander && i == 1);
        }
        if (!ready || elapsed < kBowSettleSec) {
            if (elapsed > kBowSettleLimitSec) AdvanceBowCase(false, "적대 및 3D 준비 시간 초과.", true);
            return;
        }
        for (std::size_t i = 0; i < c.layout.size(); ++i) {
            const auto actor = g_bowTargets[i].get();
            const auto [forward, side] = c.layout[i];
            auto* vitals = actor->AsActorValueOwner();
            for (const auto rate : {RE::ActorValue::kHealRate, RE::ActorValue::kHealRateMult}) {
                vitals->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, rate, -vitals->GetActorValue(rate));
            }
            actor->EnableAI(false);
            const auto pos = SpellsPointAtYaw(player->GetPosition(), g_bow.yaw, forward, side, 4.0f);
            actor->SetPosition(pos, true);
        }
        if (test == BowCase::Herald) SetMeleeTargetLife(target.get(), kBowOverkillTargetHp, kBowOverkillTargetHp);
        if (enchanted) {
            LimitBowEnchantTargetHealth(target.get(), c.enchantLifeGoal);
            c.enchantStarted = now;
        } else if (test == BowCase::Lightning) {
            SetMeleeTargetLife(target.get(), kEnchantTargetLife, kEnchantTargetLife);
        }
        if (test == BowCase::Ice) {
            for (const auto& handle : g_bowTargets)
                SetMeleeTargetLife(handle.get().get(), kEnchantTargetLife, kEnchantTargetLife);
        }
        AilmentRuntime::SetAilmentRollTargetForTest(target->GetFormID(), Core::AilmentKind::Shock);
        next(BowCaseStep::Draw);
        return;
    }
    auto* state = player->AsActorState();
    if (c.step == BowCaseStep::Draw) {
        if (!target->IsHostileToActor(player) || target->IsDead() || std::abs(player->GetPositionZ() - target->GetPositionZ()) > kBowTargetMaxHeightDelta) {
            return AdvanceBowCase(false, "사격 직전 표적이 사망·비적대이거나 배치한 층을 벗어났습니다.", true);
        }
        if (bystander && (g_bowTargets.size() < 2 || !g_bowTargets[1].get() || g_bowTargets[1].get()->IsHostileToActor(player))) {
            return AdvanceBowCase(false, "발사 직전 방관자가 사라졌거나 적대로 바뀌었습니다.", true);
        }
        const bool ready = equipped && player->GetCurrentAmmo() == ammo &&
            player->GetItemCount(ammo) > 0 && state && state->GetWeaponState() == RE::WEAPON_STATE::kDrawn;
        if (!ready || elapsed < kBowDrawReadySec) {
            if (!ready && state && elapsed >= c.nextEquipRetry) {
                c.nextEquipRetry = elapsed + kBowEquipRetrySec;
                if (!equipped && state->GetWeaponState() == RE::WEAPON_STATE::kSheathed) {
                    equip->EquipObject(player, weapon, instance, 1, nullptr, false, true, false, true);
                }
                if (player->GetCurrentAmmo() != ammo) equip->EquipObject(player, ammo, nullptr, player->GetItemCount(ammo), nullptr, false, true, false, true);
                if (player->GetEquippedObject(false) == weapon && state->GetWeaponState() == RE::WEAPON_STATE::kSheathed) player->DrawWeaponMagicHands(true);
            }
            if (elapsed > kBowDrawReadyLimitSec) {
                const auto* current = player->GetEquippedObject(false);
                const auto* currentAmmo = player->GetCurrentAmmo();
                return AdvanceBowCase(false, std::format("활·화살 장착 대기 시간 초과. 목표 무기 {:08X} 현재 오른손 {:08X} 수량 {}, 목표 탄약 {:08X} 현재 {:08X} 수량 {}, 무기 상태 {}.",
                    weaponId, current ? current->GetFormID() : 0, player->GetItemCount(weapon), ammo->GetFormID(),
                    currentAmmo ? currentAmmo->GetFormID() : 0, player->GetItemCount(ammo),
                    state ? static_cast<int>(state->GetWeaponState()) : -1), true);
            }
            return;
        }
        const auto aim = test == BowCase::LightningWall ?
            SpellsPointAtYaw(player->GetPosition(), g_bow.yaw, kBowFeatureDistance, -kBowNearGap, 0.0f) :
            SpellsActorCenter(target.get());
        AimPlayerAtPoint(player, aim);
        if (enchanted) {
            const auto active = AilmentRuntime::GetStateCopy(target->GetFormID());
            c.shotFreezeBefore = active ? active->poise[static_cast<std::size_t>(Core::PoiseKind::Freeze)].ratio : 0.0;
            c.shotFreezePeak = c.shotFreezeBefore;
            const auto diagnostics = NativeAttackRuntime::GetDiagnosticsForTest();
            c.shotElementMatchedBefore = diagnostics.weaponElementMatched;
            c.shotElementHitsBefore = diagnostics.weaponElementHits;
        }
        c.healthBefore.clear();
        for (const auto& handle : g_bowTargets) {
            const auto actor = handle.get();
            if (!actor) return AdvanceBowCase(false, "사격 직전 주변 표적 핸들이 만료됐습니다.", true);
            c.healthBefore.push_back(BowHealth::Read(actor.get()));
        }
        c.effectsBefore = BowGemRuntime::Counts();
        c.cursor = Bow::Cursor();
        c.shooting = true;
        c.placedArrows.clear();
        c.placedIceAtImpact = false;
        c.volleyEnginePowers.clear();
        c.ammoBefore = player->GetItemCount(ammo);
        c.manaBefore = c.minMana = av->GetActorValue(RE::ActorValue::kMagicka);
        c.hpAtRelease = c.minPlayerHp = av->GetActorValue(RE::ActorValue::kHealth);
        const auto snapshot = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        if (!snapshot) return AdvanceBowCase(false, "발사 시점의 자원 스냅숏이 없습니다.", true);
        if (test == BowCase::Ice) {
            const auto ice = Core::ResolveBowGemStats(*g_dataPack, std::string(spec.gem), 1);
            if (!ice) return AdvanceBowCase(false, "얼음 화살 레벨 1 수치를 읽을 수 없습니다.", false);
            // Skyrim 표적 HP는 이 젬의 냉각 문턱에 들어가지 않는다. 실제 활 피해 한 단위의 냉각 백분율을 구한다.
            auto hit = Core::BowPrimaryAilmentPacket(*ice, Core::MapSystem::EstimateVanillaHitPoe(1.0, snapshot->exileLevel, *g_dataPack), {});
            const auto& passives = snapshot->passiveAilments;
            Core::ConvertGlobalHitDamage(hit, passives, false);
            if (passives.dealOnlyFire) Core::RestrictToFire(hit);
            const auto& chillMods = passives.ailments[static_cast<std::size_t>(Core::AilmentKind::Chill)];
            const auto map = MapDeviceRuntime::GetMapKillContext(target->GetFormID(), 0);
            const auto level = map.rewardMonsterLevel ? map.rewardMonsterLevel : snapshot->exileLevel;
            const auto cold = hit.byType[static_cast<std::size_t>(Core::DamageType::Cold)].Average();
            c.iceChillPercentPerDamage = Core::RawChillPercent(cold, Core::MapSystem::AilmentThreshold(level)) *
                (1.0 + ice->primaryAilments.chillEffectMorePct / 100.0) *
                std::max(0.0, 1.0 + (passives.incAilmentMagnitudePct + chillMods.magnitudeIncPct) / 100.0) *
                std::max(0.01, 1.0 + chillMods.damageFasterPct / 100.0);
            // BW8 비치명 대조 사격으로 보정한다. 독립 재시도에서는 장착 활의 표시 피해를 기준으로 삼는다.
            auto* weaponEntry = player->GetEquippedEntryData(false);
            const double unlinked = c.control.raw > 0.0 ? c.control.raw : weaponEntry ? player->GetDamage(weaponEntry) : 0.0;
            const double projected = c.iceChillPercentPerDamage * ice->DamageAtEngineSpeed() * unlinked;
            if (!(projected > 0.0)) return AdvanceBowCase(false, "이 시험 캐릭터의 얼음 화살은 냉각 피해를 낼 수 없습니다.", true);
            const auto& rule = Core::ActiveRuleValues().chill;
            const auto damageMult = av->GetActorValue(RE::ActorValue::kAttackDamageMult);
            const auto desiredPct = (rule.minPercent + rule.maxPercent) * 0.5;
            c.iceAttackDelta = static_cast<float>(std::max(0.0, desiredPct / projected - 1.0) * damageMult);
            av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kAttackDamageMult, c.iceAttackDelta);
        }
        const auto& stats = snapshot->slotStats[kBowRootSlot];
        const auto costs = Core::ComputeSkillResourceCost(stats, *snapshot, CombatHooks::GetBaseSkyrimMaxMagicka(player),
            av->GetPermanentActorValue(RE::ActorValue::kHealth));
        c.expectedMagicka = costs.magicka;
        c.expectedLife = costs.health;
        c.supportedPoeCost = stats.poeManaCost + stats.poeLifeCost;
        c.fullyDrawn = false;
        MeleeProbe::SendAttackButton(true, 1.0f, 0.0f);
        g_bow.pressing = true;
        g_bow.since = now;
        next(BowCaseStep::Hold);
        return;
    }
    if (c.step == BowCaseStep::Hold) {
        const auto attack = state ? state->GetAttackState() : RE::ATTACK_STATE_ENUM::kNone;
        c.fullyDrawn |= attack == RE::ATTACK_STATE_ENUM::kBowDrawn;
        const bool release = crossbow ? elapsed >= kCrossbowTriggerSec : (test == BowCase::ShortDraw || test == BowCase::MultishotShort) ?
            (elapsed >= kBowShortAttachSec && (attack == RE::ATTACK_STATE_ENUM::kBowAttached || elapsed >= kBowShortDrawLimitSec)) :
            (c.fullyDrawn || elapsed >= kBowFullDrawLimitSec);
        if (release) {
            MeleeProbe::SendAttackButton(true, 0.0f, elapsed);
            g_bow.pressing = false;
            next(BowCaseStep::Observe);
        } else {
            MeleeProbe::SendAttackButton(true, 1.0f, std::max(0.001f, elapsed));
        }
        return;
    }
    c.minMana = std::min(c.minMana, av->GetActorValue(RE::ActorValue::kMagicka));
    c.minPlayerHp = std::min(c.minPlayerHp, av->GetActorValue(RE::ActorValue::kHealth));
    if (test == BowCase::Multishot || test == BowCase::MultishotShort || test == BowCase::Pierce ||
        test == BowCase::Fork || test == BowCase::Ice || bystander) {
        for (const auto& e : Bow::EventsSince(c.cursor)) {
            PlaceBowFlightTargets(player, e);
            if (e.kind != Bow::Kind::ChildLaunch || e.flightKind != Core::BowFlightKind::Volley || c.volleyEnginePowers.contains(e.handle)) continue;
            const auto ref = RE::TESObjectREFR::LookupByHandle(e.handle);
            const auto* arrow = ref ? ref->As<RE::ArrowProjectile>() : nullptr;
            if (arrow) c.volleyEnginePowers.emplace(e.handle, arrow->GetProjectileRuntimeData().power);
        }
    }
    SampleBowStatus();
    if (target->IsDead() && !target->IsAIEnabled()) target->EnableAI(true);
    if (elapsed >= kBowPostReleaseSec) JudgeBowCase(player);
}
