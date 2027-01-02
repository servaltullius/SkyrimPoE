#include "PCH.h"
#include "runtime/BowCombatRuntime.h"

#include "core/GemForms.h"
#include "core/HailReserve.h"
#include "core/ArrowRain.h"
#include "runtime/FormIds.h"
#include "runtime/FieldScene.h"
#include "runtime/BowGemRuntime.h"
#include "runtime/BowMirageRuntime.h"
#include "runtime/BowExpansionRuntime.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/ColdBowRuntime.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/BowProjectileRuntime.h"
#include "runtime/BowShotRuntime.h"
#include "runtime/CameraShake.h"
#include "runtime/CombatHooks.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FragmentRuntime.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModState.h"
#include "runtime/ModelEffects.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SoundEffects.h"
#include "runtime/SkillCombo.h"

#include <cmath>
#include <random>

namespace SkyrimPoE::Runtime::BowCombatRuntime
{
    namespace
    {
        const Core::DataPack* g_pack{};
        const Core::StatEngine* g_engine{};
        const Core::Config* g_config{};
        std::mutex g_mutex;
        Core::BowShotState g_shots;
        Core::SnipeDraw g_draw;
        Core::HailReserve g_hail;
        struct MagazineSource
        {
            std::uint64_t weapon{};
            unsigned capacity{};
        };
        MagazineSource g_magazine;

        std::uint64_t WeaponInstance(std::uint32_t weapon, Core::InventoryItemKey key)
        {
            if (!key.IsValid()) return weapon;
            return (std::uint64_t{1} << 63) | (std::uint64_t{key.ownerFormId} << 16) | key.uniqueId;
        }

        MagazineSource EquippedMagazine(RE::PlayerCharacter* player, const Core::StatSnapshot& stats)
        {
            if (std::ranges::none_of(stats.slotStats, [](const auto& s) { return s.gemId == "gem.IncendiaryShot"; }) ||
                !player || player->IsDead()) return {};
            auto* held = player->GetEquippedObject(false);
            auto* weapon = held ? held->As<RE::TESObjectWEAP>() : nullptr;
            if (!weapon || !weapon->IsCrossbow()) return {};
            const auto& local = stats.weaponLocal[static_cast<std::size_t>(Core::AttackHand::Main)];
            Core::InventoryItemKey key{};
            const auto matched = EquipmentSync::MatchesRangedEffects(player, weapon->GetFormID(), local, &key);
            return {WeaponInstance(weapon->GetFormID(), key), 1u + (matched ? local.additionalBolts : 0u)};
        }
        struct RainAction {
            double start{}, duration{}, reduction{};
            std::uint64_t generation{}, run{};
        };
        RainAction g_action;

        // Main thread only. OAR samples this short when entering a release clip.
        void SetRainMotion(float mode)
        {
            if (!g_pack || !g_pack->FindGem("gem.HailstormRounds", 1)) return;
            auto* gate = FormIds::Lookup<RE::TESGlobal>(FormIds::kRainMotion);
            if (gate && gate->type.get() == RE::TESGlobal::Type::kShort && gate->GetFormEditorID() &&
                std::string_view(gate->GetFormEditorID()) == "SPOE_RainMotion") gate->value = mode;
        }

        Core::HailSource HailSourceFor(RE::PlayerCharacter* player, const Core::StatSnapshot& stats)
        {
            if (!g_pack || stats.gemGeneration != 1 || !g_pack->FindGem("gem.HailstormRounds", 1)) return {};
            const auto gem = SaveLoad::EquippedHail();
            if (!gem.id || !player || player->IsDead() || MapDeviceRuntime::IsDeathEscapeInFlight()) return {};
            auto* held = player->GetEquippedObject(false);
            auto* weapon = held ? held->As<RE::TESObjectWEAP>() : nullptr;
            if (!weapon || !weapon->IsCrossbow()) return {};
            const auto run = MapDeviceRuntime::GetActiveRunId();
            if (run && !MapDeviceRuntime::IsRunRewardable(run)) return {};
            const auto hail = Core::ResolveBowGemStats(*g_pack, "gem.HailstormRounds", gem.level,
                stats.requiredAttributeSkillLevels, stats.SkillQuality(gem.quality));
            if (!hail) return {};
            const auto& local = stats.weaponLocal[static_cast<std::size_t>(Core::AttackHand::Main)];
            Core::InventoryItemKey key{};
            const bool matched = EquipmentSync::MatchesRangedEffects(player, weapon->GetFormID(), local, &key);
            // Unmapped Skyrim crossbows use the 800 ms base of the Twin family.
            return {gem.id, CombatHooks::CombatGeneration(), run, weapon->GetFormID(), key,
                hail->count + (matched ? local.additionalBolts : 0u),
                matched && local.reloadMs ? local.reloadMs : 800u, matched ? local.rainAdditionalCount : 0u};
        }
        std::atomic<std::uint64_t> g_epoch{};
        bool g_accepting{};
        double g_baseMaxMagicka{}, g_maxHealth{};
        struct Volley
        {
            std::uint64_t shot;
            Core::BowArrowFlight flight;
        };
        // 되풀이하는 공격(이중날개 활). 활을 놓은 뒤 조금 늦게 같은 방향으로 한 번 더 쏜다.
        struct Repeat
        {
            Volley volley;
            RE::NiPoint3 shooterAt;
            double due;
            double damageMult{1.0};
            bool barrage{};
        };
        constexpr double kRepeatDelaySec = 0.25;
        struct ArrowImpact
        {
            Core::BowArrowHit hit;
            RE::ActorHandle target;
            RE::NiPoint3 at, direction;
            double damage;
            std::uint64_t run;
            bool enemyContact{};
        };
        std::vector<Volley> g_volleys;
        std::vector<Repeat> g_repeats;
        std::vector<ArrowImpact> g_impacts;

        // 발사·적중 훅도 같은 잠금 아래에서 읽는다. 메뉴나 일시정지 중에는 화살이 날지 않는다.
        double g_flightTimeSec{};

        // BW17 compares unmodified engine damage from short and full draws.
        constexpr bool kEngineDamageIncludesDraw = true;
        bool GameplayAvailable()
        {
            return BowShotRuntime::HooksInstalled() && !MapDeviceRuntime::IsUninstallCleanupActive();
        }

        void ResetLocked()
        {
            g_accepting = false;
            g_flightTimeSec = 0.0;
            g_shots.Reset();
            g_draw = {};
            g_hail = {};
            g_magazine = {};
            g_action = {};
            g_epoch.store(g_shots.Epoch());
            g_impacts.clear();
            g_volleys.clear();
            g_repeats.clear();
            BowGemRuntime::ResetStormcallerBolts();
            FragmentRuntime::Reset();
            BowExpansionRuntime::Reset();
        }

    }

    bool SamePlace(const RE::TESObjectREFR* ref, const Core::BowLaunchSource& source)
    {
        const auto* cell = ref->GetParentCell();
        if (!cell) return false;
        if (cell->IsExteriorCell() && source.worldspaceId) {
            const auto* world = cell->GetRuntimeData().worldSpace;
            return world && world->GetFormID() == source.worldspaceId;
        }
        return cell->GetFormID() == source.cellId;
    }

    void Initialize(const Core::DataPack* pack, const Core::StatEngine* engine, const Core::Config* config)
    {
        g_pack = pack;
        g_engine = engine;
        g_config = config;
        BowExpansionRuntime::Initialize(pack, config);
    }

    Core::InputReadiness Readiness(const Core::SkillSlot& slot, const Core::StatSnapshot* stats)
    {
        if (!GameplayAvailable()) return Core::InputReadiness::NotReady;
        if (Core::IsNativeAttackId(slot.gem.gemId)) return Core::InputReadiness::Ready;
        if (!g_pack || !Core::GemForms::AllowsExecution(1, slot.gem.gemId)) return Core::InputReadiness::NotReady;
        const auto* def = g_pack->FindGem(slot.gem.gemId, 1);
        const auto* level = def ? def->GetLevel(slot.gem.level) : nullptr;
        if (!level || (slot.gem.gemId == "gem.OilGrenade" && !BowExpansionRuntime::CanThrow(slot.gem.instanceId)))
            return Core::InputReadiness::NotReady;
        if (!stats || (g_config->enforceGemRequirements && !Core::MeetsGemRequirements(*level, *stats)))
            return Core::InputReadiness::RequirementNotMet;
        return Core::InputReadiness::Ready;
    }

    std::uint64_t Epoch() noexcept { return g_epoch.load(); }

    HailView HailStatus(std::uint64_t gem)
    {
        std::scoped_lock lock(g_mutex);
        const auto& source = g_hail.Source();
        if (!gem || gem != source.gem) return {};
        return {g_hail.Ready(), source.capacity, source.reloadMs * 2 / 5, source.extraRain};
    }

    SkillView SkillStatus(std::string_view gemId, std::uint64_t instance)
    {
        if (!instance || (gemId != "gem.OilGrenade" && gemId != "gem.IncendiaryShot" &&
            gemId != "gem.ProjectedMirage")) return {};
        const auto stats = Snapshot();
        if (!stats || stats->gemGeneration != 1 || std::ranges::none_of(stats->slotStats, [&](const auto& slot) {
            return slot.gemInstanceId == instance && slot.gemId == gemId;
        })) return {};
        if (gemId == "gem.OilGrenade") {
            const auto charges = BowExpansionRuntime::GrenadeStatus(instance);
            return {.known = true, .loaded = charges.capacity - charges.missing, .capacity = charges.capacity,
                .remainingSec = charges.remaining};
        }
        if (gemId == "gem.ProjectedMirage") {
            const auto clock = BowMirageRuntime::Status(instance);
            return {.known = clock.source == instance, .remainingSec = clock.cooldown,
                .activeSec = clock.remaining, .sprinting = clock.wasSprinting};
        }
        std::scoped_lock lock(g_mutex);
        bool pending{};
        const auto clip = g_shots.MagazineStatus(g_magazine.weapon, instance, g_magazine.capacity, pending);
        return {.known = clip.capacity != 0, .pending = pending, .loaded = clip.loaded,
            .capacity = clip.capacity, .remainingSec = clip.reloadRemaining};
    }

    Core::BowShotReport LatestReport(std::uint64_t binding)
    {
        std::scoped_lock lock(g_mutex);
        const auto report = g_shots.LatestReport(binding);
        // 칸 상세는 쏘는 중의 기록도 보인다. HUD에는 추가 화살까지 다 나간 뒤에 보내고, 얼마나 보일지는 화면이 정한다(결정 555).
        if (!binding && report.volleyPending) return {};
        return report;
    }

    std::shared_ptr<const Core::StatSnapshot> Snapshot()
    {
        return g_engine ? g_engine->GetSnapshot() : nullptr;
    }

    std::uint64_t Begin(std::uint32_t weapon, std::uint32_t ammo, std::uint64_t epoch, bool bolt)
    {
        if (!ModState::AllowsGameplay() || !g_pack || !weapon || epoch != Epoch() || !GameplayAvailable() || SaveLoad::WorldGemGeneration() != 1) return 0;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead()) return 0;
        Core::SnipeRelease release;
        {
            std::scoped_lock lock(g_mutex);
            if (epoch != Epoch() || !g_accepting) return 0;
            release = g_draw.Release(weapon, epoch, g_flightTimeSec);
        }
        const auto state = SaveLoad::GetStateCopy();
        const auto stats = g_engine->GetSnapshot();
        if (!stats || stats->gemGeneration != 1) return 0;
        const auto& equipped = stats->weaponLocal[static_cast<std::size_t>(Core::AttackHand::Main)];
        Core::InventoryItemKey weaponKey{};
        const bool weaponMatches = EquipmentSync::MatchesRangedEffects(player, weapon, equipped, &weaponKey);
        const auto local = weaponMatches ? equipped : Core::WeaponLocalStats{};
        const auto nativeShot = [&](bool basicBow = false) -> std::uint64_t {
            basicBow = basicBow && !bolt && g_pack->FindGem("gem.Barrage", 1);
            // Untracked weapons can use their basic shot without inheriting stale item stats.
            if (!weaponMatches) {
                if (!basicBow && (!bolt || !g_pack->FindGem("gem.IncendiaryShot", 1))) return 0;
                const auto* held = player->GetEquippedObject(false);
                if (!held || held->GetFormID() != weapon) return 0;
            }
            const auto generation = CombatHooks::CombatGeneration();
            const auto run = MapDeviceRuntime::GetActiveRunId();
            std::scoped_lock lock(g_mutex);
            if (epoch != Epoch() || !g_accepting || !GameplayAvailable() || !ModState::AllowsGameplay()) return 0;
            return g_shots.BeginNative(weapon, ammo, stats, g_flightTimeSec, weaponMatches, basicBow,
                generation, run);
        };
        Core::BowShotSnapshot shot;
        // 다음 발사를 지정했으면 은신해도 저격이 앞서지 않는다.
        const auto order = SkillCombo::TakeShot(state.inputAssignments);
        shot.input = Core::ResolveBowRelease(order.assignments, state.slots, bolt, player->IsSneaking() && !order.chosen,
            [&](const auto& slot) { return Readiness(slot, stats.get()); }, *g_pack);
        if (!shot.input.slotIndex || shot.input.disabledReason != Core::InputDisabledReason::None)
            return nativeShot(!shot.input.slotIndex);
        const auto& slot = state.slots[*shot.input.slotIndex];
        if (bolt != g_pack->FiresBolts(slot.gem.gemId)) return nativeShot();
        // 우박만 미리 장전한 볼트를 쓴다.
        const bool hail = slot.gem.gemId == "gem.HailstormRounds";
        const auto source = hail ? HailSourceFor(RE::PlayerCharacter::GetSingleton(), *stats) : Core::HailSource{};
        if (hail && (source.gem != shot.input.instanceId || source.weapon != weapon)) return nativeShot();
        shot.releaseGeneration = CombatHooks::CombatGeneration();
        shot.releaseRun = MapDeviceRuntime::GetActiveRunId();
        shot.weaponId = weapon;
        shot.ammoId = ammo;
        const auto* bow = g_pack->FindGem(slot.gem.gemId, 1);
        shot.level = bow ? bow->CalculationLevel(slot.gem.level, stats->requiredAttributeSkillLevels) : slot.gem.level;
        shot.stats = stats;
        shot.supports = Core::ComputeNativeAttackAugment(slot, *g_pack, 1, {}, g_config->enforceGemRequirements ? stats.get() : nullptr);
        Core::ApplyLinkedAttackBonuses(shot.supports, slot, *g_pack, *stats, false);
        const auto& passives = stats->passiveAilments;
        shot.AddPassiveProjectiles(passives, bolt, bow && bow->skillTypes.contains("Lightning"), [] {
            thread_local std::mt19937 rng{std::random_device{}()};
            return std::uniform_real_distribution<double>(0.0, 1.0)(rng);
        });
        shot.projectileAilmentChanceIncPct = stats->bowProjectileAilmentChanceIncPct;
        shot.gemStats = Core::ResolveBowGemStats(*g_pack, slot.gem.gemId, slot.gem.level,
            stats->requiredAttributeSkillLevels, stats->SkillQuality(slot.gem.quality));
        shot.weapon = local;
        if (bolt) shot.magazineWeapon = WeaponInstance(weapon, weaponKey);
        shot.weaponHit = stats->NativeWeaponHit(local, true);
        if (shot.gemStats) {
            auto& gem = *shot.gemStats;
            if (gem.snipe) {
                // 확인하지 못한 당김·취소·최소 시전보다 짧은 발사는 엔진 화살로 남긴다.
                if (release.drawnSec + 1e-9 < gem.snipe->minimumSec || MapDeviceRuntime::IsDeathEscapeInFlight())
                    return nativeShot();
                shot.perfectSnipe = release.Perfect(*gem.snipe);
                shot.snipeGeneration = CombatHooks::CombatGeneration();
                shot.snipeRun = MapDeviceRuntime::GetActiveRunId();
                if (shot.snipeRun && !MapDeviceRuntime::IsRunRewardable(shot.snipeRun)) return nativeShot();
            }
            shot.attackDamageMult = gem.DamageAtEngineSpeed();
            if (gem.snipe) shot.attackDamageMult *= Core::SnipeChannelSpeedRatio(shot.supports, *stats);
            if (bolt && local.aimedShot) shot.aimedRoll = 0;
            if (bolt) gem.effectAilments.blackfireBolt = local.blackfire;
            if (gem.fragments) {
                thread_local std::mt19937 rng{std::random_device{}()};
                const Core::RangedProjectileModifiers merging{
                    .mergingDoubleChancePct = local.mergingDoubleChancePct };
                // 추가 투사체도 함께 흩어지는 파편이다. 엔진 볼트를 따로 더 쏘지 않는다.
                shot.fragments = Core::RollRangedProjectileCount(bow->skillTypes,
                    static_cast<std::uint8_t>(gem.count + shot.supports.additionalProjectiles), false, merging,
                    [&] { return std::uniform_real_distribution<double>(0.0, 1.0)(rng); });
                shot.supports.additionalProjectiles = 0;
                const unsigned pierce = shot.supports.pierceCount + gem.fragments->pierce +
                    (local.pierceBolt ? 1u : 0u);
                shot.supports.pierceCount = static_cast<std::uint8_t>(std::min<unsigned>(pierce, Core::kMaxPierceCount));
            }
            if (gem.IsRain()) {
                shot.rain = std::make_shared<Core::RainRelease>();
                shot.rain->generation = CombatHooks::CombatGeneration();
                shot.rain->run = MapDeviceRuntime::GetActiveRunId();
                if (bolt) {
                    shot.rain->extraRain = source.extraRain;
                    shot.rain->reloadMs = source.reloadMs;
                    shot.rain->movementReductionPct = local.skillMovementPenaltyReductionPct;
                } else {
                    shot.rain->bowRainIncreasedPct = local.bowRainIncreasedPct;
                }
            }
        } else if (!Core::IsNativeAttackId(slot.gem.gemId)) {
            return nativeShot();
        }
        // A single fork roll belongs to the attack, not to each collision or retried arrow.
        shot.RollPassiveFork(passives.weaponNodes.forkChancePct, [] {
            thread_local std::mt19937 rng{std::random_device{}()};
            return std::uniform_real_distribution<double>(0.0, 100.0)(rng);
        });
        if (!bolt && bow && local.attackRepeatChancePct > 0.0) {
            thread_local std::mt19937 rng{std::random_device{}()};
            shot.repeats = Core::RepeatsBowAttack(shot, bow->repeatable, local.attackRepeatChancePct,
                std::uniform_real_distribution<double>(0.0, 100.0)(rng));
        }
        if (shot.gemStats) {
            thread_local std::mt19937 rng{std::random_device{}()};
            const int forced = CombatHooks::GetTestCritOverride();
            const auto roll = forced >= 0 ? (forced == 1 ? 0.0 : 100.0) : std::uniform_real_distribution<double>(0.0, 100.0)(rng);
            if (shot.aimedRoll >= 0) shot.aimedRoll = roll;
            shot.criticalHit = Core::ResolveBowCriticalHit(shot, roll);
        }
        std::unique_lock lock(g_mutex);
        if (epoch != Epoch() || !g_accepting || !GameplayAvailable() || !ModState::AllowsGameplay()) return 0;
        if (bolt && (!shot.gemStats || (hail && !g_hail.Available(source)))) {
            lock.unlock();
            return nativeShot();
        }
        if (shot.gemStats)
            shot.cost = Core::BowSkillResourceCost(*shot.gemStats, shot.supports, *stats, g_baseMaxMagicka, g_maxHealth,
                release.drawnSec);
        auto rain = shot.rain;
        if (rain) rain->releasedAt = g_flightTimeSec;
        const auto usedSlot = *shot.input.slotIndex;
        const auto id = g_shots.Begin(std::move(shot), g_flightTimeSec);
        if (!id) {
            lock.unlock();
            return nativeShot();
        }
        if (hail) {
            rain->hailShot = id;
            rain->loadedBolts = g_hail.Reserve(id);
        }
        SkillCombo::NoteShotForTest(usedSlot);
        return id;
    }

    void Finish(std::uint64_t shot)
    {
        if (!shot) return;
        std::scoped_lock lock(g_mutex);
        g_shots.FinishLaunch(shot);
        if (shot == g_hail.Pending() && !g_shots.FindShot(shot, g_flightTimeSec)) g_hail.Settle(false);
    }

    std::shared_ptr<const Core::BowShotSnapshot> Find(std::uint64_t shot)
    {
        std::scoped_lock lock(g_mutex);
        return g_accepting && GameplayAvailable() ? g_shots.FindShot(shot, g_flightTimeSec) : nullptr;
    }

    bool OwnsChild(std::uint64_t shot, std::uint32_t handle)
    {
        std::scoped_lock lock(g_mutex);
        return g_accepting && GameplayAvailable() && g_shots.OwnsChild(shot, handle, g_flightTimeSec);
    }

    bool Attach(std::uint64_t shot, std::uint32_t handle, Core::BowArrowFlight flight, bool volley)
    {
        std::scoped_lock lock(g_mutex);
        if (!g_accepting || !GameplayAvailable() || !g_shots.AttachArrow(shot, handle, flight, g_flightTimeSec,
                [] { return WarcryRuntime::TakeAttack(false, CombatHooks::CombatGeneration()); }, BowExpansionRuntime::Prepare)) return false;
        BowExpansionRuntime::Track(handle);
        if (volley) {
            const auto live = g_shots.FindShot(shot, g_flightTimeSec);
            if (live && (live->supports.additionalProjectiles || live->repeats || live->fragments ||
                (live->prepared && live->prepared->repeats))) g_volleys.push_back({shot, std::move(flight)});
        }
        return true;
    }

    bool Intercept(std::uint32_t handle, const RE::NiPoint3& point, std::uint64_t epoch)
    {
        std::scoped_lock lock(g_mutex);
        return epoch == Epoch() && g_accepting && GameplayAvailable() &&
            g_shots.Intercept(handle, g_flightTimeSec, {point.x, point.y, point.z}, BowExpansionRuntime::Capture);
    }

    bool PayMirage(std::uint64_t id)
    {
        // Called synchronously on the main thread, after a valid central projectile exists.
        const auto shot = Find(id);
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* values = player ? player->AsActorValueOwner() : nullptr;
        const auto scene = FieldScene::Current();
        if (!shot || !shot->mirage || !shot->stats || !values || !scene ||
            shot->releaseGeneration != scene->generation || shot->releaseRun != scene->run) {
            std::scoped_lock lock(g_mutex);
            g_shots.CancelUnpaid(id);
            return false;
        }
        const auto mana = CombatHooks::SpendableMagicka(*values);
        const auto health = values->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(*shot->stats, player);
        std::optional<Core::SkillResourceCost> debit;
        {
            std::scoped_lock lock(g_mutex);
            if (!g_accepting || !GameplayAvailable() || g_shots.FindShot(id, g_flightTimeSec) != shot) {
                g_shots.CancelUnpaid(id);
                return false;
            }
            g_shots.PublishResources(mana, health);
            debit = g_shots.PayMirage(id);
        }
        if (!debit) return false;
        if (debit->magicka > 0) CombatHooks::SpendMagicka(*values, debit->magicka);
        if (debit->health > 0) {
            const auto life = PassiveRuntime::SpendOverflow(*shot->stats, player, debit->health, scene->generation);
            if (life > 0) values->DamageActorValue(RE::ActorValue::kHealth, static_cast<float>(life));
        }
        BowShotRuntime::RecordCost(debit->magicka + debit->health);
        return true;
    }

    unsigned LaunchDerived(Core::BowShotSnapshot shot, const Core::BowArrowFlight& flight, std::uint64_t epoch)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead() || !SamePlace(player, flight.source) || !shot.repeatedShot ||
            (shot.mirage && (!shot.gemStats || !shot.stats)) ||
            MapDeviceRuntime::IsDeathEscapeInFlight() || shot.releaseGeneration != CombatHooks::CombatGeneration() ||
            shot.releaseRun != MapDeviceRuntime::GetActiveRunId() ||
            (shot.releaseRun && !MapDeviceRuntime::IsRunRewardable(shot.releaseRun))) return 0;
        std::uint64_t id{};
        {
            std::scoped_lock lock(g_mutex);
            if (epoch != Epoch() || !g_accepting || !GameplayAvailable()) return 0;
            if (shot.mirage)
                shot.cost = Core::BowSkillResourceCost(*shot.gemStats, shot.supports, *shot.stats, g_baseMaxMagicka, g_maxHealth,
                    shot.gemStats->MinimumDraw());
            id = g_shots.Begin(shot, g_flightTimeSec);
        }
        if (!id) return 0;
        const auto launched = BowProjectileRuntime::LaunchRepeat(id, shot, flight, {});
        Finish(id);
        if (launched && shot.fragments > 1) {
            // Fragment simulation runs on the next update. The central bolt has already paid.
            std::scoped_lock lock(g_mutex);
            if (epoch == Epoch() && g_accepting) g_volleys.push_back({id, flight});
        }
        return launched;
    }

    void ForgetUnbound(std::uint32_t handle, std::uint64_t epoch)
    {
        std::scoped_lock lock(g_mutex);
        g_shots.ForgetUnbound(handle, epoch);
    }

    std::optional<Core::BowArrowHit> TakeHit(std::uint32_t handle, std::uint32_t targetId,
        bool targetIsPlayer, bool isHostile, std::uint64_t epoch, bool predicted)
    {
        std::scoped_lock lock(g_mutex);
        if (!g_accepting || !GameplayAvailable() || epoch != Epoch()) return {};
        return g_shots.TakeActorHit(handle, g_flightTimeSec, targetId, targetIsPlayer, isHostile, predicted);
    }

    std::optional<Core::BowArrowHit> InspectContact(std::uint32_t handle, std::uint32_t targetId,
        bool targetIsPlayer, bool isHostile, std::uint64_t epoch, bool playerOwned)
    {
        std::scoped_lock lock(g_mutex);
        if (!g_accepting || !GameplayAvailable() || epoch != Epoch()) return {};
        return g_shots.InspectContact(handle, g_flightTimeSec, targetId, targetIsPlayer, isHostile, playerOwned);
    }

    double DamageScale(Core::BowArrowHit& hit, bool& critical)
    {
        const auto result = Core::BowImpactCritical(*hit.shot, critical);
        hit.criticalHit = result;
        critical = result.critical;
        return Core::BowHitScale(hit, result.damageMult) * (kEngineDamageIncludesDraw ? 1.0 : hit.flight.power);
    }

    static void QueueGroundImpact(Core::BowArrowHit hit, const RE::NiPoint3& point, bool enemy)
    {
        const auto& d = hit.flight.source.direction;
        hit.criticalHit = Core::BowCriticalAt(*hit.shot, hit.flight.travel.Total());
        const double damage = Core::BowRecordedDamage(hit, hit.criticalHit.damageMult);
        g_impacts.push_back({hit, {}, point, {d[0], d[1], d[2]}, damage, 0, enemy});
    }

    void Impact(const Core::BowArrowHit& hit, RE::Actor* target, const RE::NiPoint3& point,
        const RE::NiPoint3& direction, double damage, std::uint64_t epoch)
    {
        if (!target || (!hit.applyEffects && !hit.retryPastActor)) return;
        if (hit.shot->rain || hit.shot->PlacesField()) {
            if (SkillExecution::IsAllyOfPlayer(RE::PlayerCharacter::GetSingleton(), target)) return;
            auto center = point;
            center.z = target->GetPosition().z;
            std::scoped_lock lock(g_mutex);
            if (epoch == Epoch() && g_accepting && GameplayAvailable() && g_shots.FindShot(hit.shotId, g_flightTimeSec))
                QueueGroundImpact(hit, center, true);
            return;
        }
        const auto run = MapDeviceRuntime::GetMapActorScaling(target->GetFormID()).runId;
        const auto handle = target->GetHandle();
        if (!handle) return;
        ArrowImpact impact{hit, handle, point, direction, damage, run};
        if (hit.canConsumeFreeze && damage > 0 && epoch == Epoch() && !MapDeviceRuntime::IsDeathEscapeInFlight() &&
            hit.shot->snipeRun == MapDeviceRuntime::GetActiveRunId() &&
            (!hit.shot->snipeRun || MapDeviceRuntime::IsRunRewardable(hit.shot->snipeRun)) &&
            (!run || MapDeviceRuntime::IsRunRewardable(run))) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (player && !player->IsDead() && SkillExecution::CanDamageTarget(player, target, false))
                impact.hit.consumedFreeze = AilmentRuntime::ConsumeSnipeFreeze(target, hit.shot->snipeGeneration);
        }
        std::scoped_lock lock(g_mutex);
        if (epoch == Epoch() && g_accepting && GameplayAvailable() && g_shots.FindShot(hit.shotId, g_flightTimeSec))
            g_impacts.push_back(std::move(impact));
    }

    void Terrain(std::uint32_t handle, const RE::NiPoint3& point, std::uint64_t epoch, double engineDistance, bool enemy)
    {
        std::scoped_lock lock(g_mutex);
        if (!g_accepting || epoch != Epoch() || !GameplayAvailable()) return;
        auto hit = g_shots.TakeTerrainImpact(handle, g_flightTimeSec);
        if (!hit || !hit->shot->gemStats) return;
        hit->flight.FinishSegment({point.x, point.y, point.z}, engineDistance);
        QueueGroundImpact(*hit, point, enemy);
    }

    CostView DescribeCost(const std::optional<Core::BowGemStats>& gem, const Core::NativeAttackAugmentStats& supports,
        const Core::StatSnapshot* stats, bool mirage)
    {
        CostView view;
        if (!gem || !BowShotRuntime::HooksInstalled()) {
            view.known = true;
            return view;
        }
        std::scoped_lock lock(g_mutex);
        if (!stats || !g_accepting) return view;
        view.known = true;
        view.cost = Core::BowSkillResourceCost(*gem, supports, *stats, g_baseMaxMagicka, g_maxHealth,
            mirage ? gem->MinimumDraw() : 1.0);
        const auto available = g_shots.AvailableResources();
        // The tooltip shows the rate. Warn only if even the shortest valid draw is out of reach.
        const auto minimum = (!mirage && gem->snipe) ? Core::BowSkillResourceCost(*gem, supports, *stats, g_baseMaxMagicka,
            g_maxHealth, gem->MinimumDraw()) : view.cost;
        view.insufficientMagicka = !minimum.CanPayMagicka(available.magicka);
        view.insufficientHealth = !minimum.CanPayHealth(available.health);
        return view;
    }

    double ActionMovementFactor()
    {
        RainAction action;
        double elapsed;
        {
            std::scoped_lock lock(g_mutex);
            action = g_action;
            elapsed = g_flightTimeSec - action.start;
        }
        if (!action.duration || action.generation != CombatHooks::CombatGeneration() ||
            action.run != MapDeviceRuntime::GetActiveRunId() || MapDeviceRuntime::IsDeathEscapeInFlight() ||
            (action.run && !MapDeviceRuntime::IsRunRewardable(action.run))) return 1.0;
        return Core::RainMovementFactor(elapsed, action.duration, action.reduction);
    }

    void ClearRainMotion() { SetRainMotion(0); }

    static float MotionFor(RE::PlayerCharacter* player, const Core::StatSnapshot* stats, const Core::HailSource& source)
    {
        if (!stats || !ModState::AllowsGameplay() || player->IsDead() || MapDeviceRuntime::IsDeathEscapeInFlight() ||
            !player->AsActorState() || !player->AsActorState()->IsWeaponDrawn()) return 0;
        const auto run = MapDeviceRuntime::GetActiveRunId();
        if (run && !MapDeviceRuntime::IsRunRewardable(run)) return 0;
        auto* held = player->GetEquippedObject(false);
        auto* weapon = held ? held->As<RE::TESObjectWEAP>() : nullptr;
        if (!weapon || !(weapon->IsBow() || weapon->IsCrossbow())) return 0;
        const bool bolt = weapon->IsCrossbow();
        const auto slot = SaveLoad::SelectedRain(bolt, player->IsSneaking(),
            [&](const auto& candidate) { return Readiness(candidate, stats); });
        if (!slot) return 0;
        if (bolt) {
            std::scoped_lock lock(g_mutex);
            if (source.gem != slot->gem.instanceId || source.weapon != weapon->GetFormID() ||
                !g_hail.Available(source)) return 0;
        }
        const auto gem = Core::ResolveBowGemStats(*g_pack, slot->gem.gemId, slot->gem.level,
            stats->requiredAttributeSkillLevels, stats->SkillQuality(slot->gem.quality));
        if (!gem || !gem->IsRain() || gem->UsesCrossbow() != bolt) return 0;
        const auto supports = Core::ComputeNativeAttackAugment(*slot, *g_pack, 1, {}, g_config->enforceGemRequirements ? stats : nullptr);
        const auto cost = DescribeCost(gem, supports, stats);
        return cost.known && !cost.insufficientMagicka && !cost.insufficientHealth ? (bolt ? 2.f : 1.f) : 0.f;
    }

    void Tick(double deltaSec, bool paused)
    {
        const auto epoch = Epoch();
        if (!g_pack) return;
        if (!GameplayAvailable() || SaveLoad::WorldGemGeneration() != 1) {
            ClearRainMotion();
            {
                std::scoped_lock lock(g_mutex);
                if (!g_accepting) return;
                ResetLocked();
            }
            ProjectileRuntime::ForgetBowShards();
            BowProjectileRuntime::Reset();
            return;
        }
        if (paused || !std::isfinite(deltaSec) || deltaSec <= 0.0) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* values = player ? player->AsActorValueOwner() : nullptr;
        if (!values) { ClearRainMotion(); return; }
        BowProjectileRuntime::RestoreShooters();
        std::vector<Volley> volleys;
        std::vector<Repeat> repeats;
        std::vector<ArrowImpact> impacts;
        std::vector<std::shared_ptr<const Core::BowShotSnapshot>> rains;
        Core::SkillResourceCost debit;
        const double current = CombatHooks::SpendableMagicka(*values);
        const auto stats = Snapshot();
        const auto health = values->GetActorValue(RE::ActorValue::kHealth) +
            (stats ? PassiveRuntime::OverflowLife(*stats, player) : 0.0);
        const auto maxHealth = values->GetPermanentActorValue(RE::ActorValue::kHealth);
        const auto baseMaxMagicka = CombatHooks::GetBaseSkyrimMaxMagicka(player);
        const auto draw = ColdBowRuntime::ReadDraw(player);
        bool fullDraw = false;
        auto source = stats ? HailSourceFor(player, *stats) : Core::HailSource{};
        const auto magazine = stats ? EquippedMagazine(player, *stats) : MagazineSource{};
        if (!stats && !player->IsDead() && !MapDeviceRuntime::IsDeathEscapeInFlight()) {
            source.generation = CombatHooks::CombatGeneration();
            source.run = MapDeviceRuntime::GetActiveRunId();
            if (source.run && !MapDeviceRuntime::IsRunRewardable(source.run)) source = {};
        }
        {
            std::scoped_lock lock(g_mutex);
            if (Epoch() != epoch || !GameplayAvailable()) return;
            g_flightTimeSec += deltaSec;
            fullDraw = g_draw.Observe(draw.phase, draw.weapon, epoch, g_flightTimeSec);
            g_shots.Expire(g_flightTimeSec);
            g_baseMaxMagicka = baseMaxMagicka;
            g_maxHealth = maxHealth;
            g_shots.PublishResources(current, health);
            const auto pending = g_hail.Pending();
            // Temporary stat rebuilds do not turn a reserved launch into a free
            // native bolt. Settle the already captured attack before clamping capacity.
            if (pending && (stats ? !source.SameOrigin(g_hail.Source()) :
                g_hail.Source().generation != source.generation || g_hail.Source().run != source.run))
                g_shots.CancelUnpaid(pending);
            g_magazine = magazine;
            g_shots.AdvanceReload(deltaSec);
            debit = g_shots.TakeCommittedCost(&rains, BowExpansionRuntime::CommitGrenade);
            if (pending) {
                const bool paid = std::ranges::any_of(rains, [pending](const auto& s) { return s->rain->hailShot == pending; });
                const auto shot = g_shots.FindShot(pending, g_flightTimeSec);
                if (paid || !shot || shot->nativeShot) g_hail.Settle(paid);
            }
            if (stats) g_hail.Advance(source, deltaSec);
            g_accepting = true;
            volleys.swap(g_volleys);
            std::erase_if(g_repeats, [&](Repeat& repeat) {
                if (g_flightTimeSec < repeat.due) return false;
                repeats.push_back(std::move(repeat));
                return true;
            });
            impacts.swap(g_impacts);
        }
        if (stats) ColdBowRuntime::ShowDraw(player, draw, *g_pack, *stats);
        if (fullDraw && stats) ColdBowRuntime::SignalFullDraw(player, *g_pack, *stats);
        if (debit.magicka > 0.0 || debit.health > 0.0) {
            if (debit.magicka > 0.0) CombatHooks::SpendMagicka(*values, debit.magicka);
            const auto cost = stats ? PassiveRuntime::SpendOverflow(*stats, player, debit.health) : debit.health;
            if (cost > 0.0) values->DamageActorValue(RE::ActorValue::kHealth, static_cast<float>(cost));
            BowShotRuntime::RecordCost(debit.magicka + debit.health);
        }
        if (g_pack->FindGem("gem.HailstormRounds", 1)) SetRainMotion(MotionFor(player, stats.get(), source));
        if (player->IsDead()) {
            std::scoped_lock lock(g_mutex);
            g_action = {};
        }
        BowExpansionRuntime::Tick(deltaSec, stats, epoch);
        for (const auto& shot : rains) {
            auto& rain = *shot->rain;
            if (player->IsDead() || epoch != Epoch() || rain.run != MapDeviceRuntime::GetActiveRunId() ||
                rain.generation != CombatHooks::CombatGeneration() || MapDeviceRuntime::IsDeathEscapeInFlight() ||
                (rain.run && !MapDeviceRuntime::IsRunRewardable(rain.run))) continue;
            rain.frenzy = !shot->mirage && !rain.hailShot && PassiveRuntime::ConsumeRainFrenzy(*shot->stats, rain.generation);
            const auto chance = shot->stats->passiveAilments.weaponNodes.frenzyDoubleChancePct;
            if (rain.frenzy && chance > 0.0) {
                thread_local std::mt19937 rng{std::random_device{}()};
                rain.doubledFrenzy = std::uniform_real_distribution<double>(0.0, 100.0)(rng) < chance;
            }
            rain.paid = true;
            if (shot->mirage) continue;  // The clone has its own muzzle, reload and action time.
            // The shots that will come down leave the weapon upwards, next to the real arrow that marks the spot.
            const float yaw = player->GetAngleZ();
            const RE::NiPoint3 forward{std::sin(yaw), std::cos(yaw), 0.0f};
            auto muzzle = player->GetPosition() + forward * 50.0f;
            muzzle.z += player->GetHeight() * 0.8f;
            // 격분을 쓴 화살비는 더 크게 쏘아 올린다.
            const float volley = rain.doubledFrenzy ? 1.8f : rain.frenzy ? 1.45f : 1.0f;
            ModelEffects::Play(rain.hailShot ? ModelEffects::kHailVolley : ModelEffects::kArrowVolley, muzzle, volley, 0.55f, forward);
            SoundEffects::Play(rain.hailShot ? Core::SoundCue::VolleyHail : Core::SoundCue::VolleyArrows, muzzle);
            if (rain.hailShot) CameraShake::Play(Core::ShakeKind::CrossbowShot, muzzle);
            std::scoped_lock lock(g_mutex);
            if (epoch == Epoch()) {
                // Bow release lasts 0.8s. The crossbow uses its base reload window, excluding the tail.
                const double duration = rain.hailShot && rain.reloadMs ? rain.reloadMs / 1000.0 : 0.8;
                g_action = {rain.releasedAt, duration, rain.movementReductionPct, rain.generation, rain.run};
            }
        }
        for (const auto& volley : volleys) {
            const auto shot = Find(volley.shot);
            if (shot && !player->IsDead() && SamePlace(player, volley.flight.source)) {
                if (shot->fragments) FragmentRuntime::Launch(volley.shot, shot, volley.flight);
                else BowProjectileRuntime::LaunchVolley(volley.shot, *shot, volley.flight);
            }
            std::scoped_lock lock(g_mutex);
            g_shots.FinishVolley(volley.shot, g_flightTimeSec);
            if (!shot || epoch != Epoch()) continue;
            const auto count = shot->prepared ? shot->prepared->repeats : 0u;
            for (unsigned i = 0; i < count + static_cast<unsigned>(shot->repeats); ++i)
                g_repeats.push_back({volley, player->GetPosition(), g_flightTimeSec + kRepeatDelaySec * (i + 1),
                    i < count ? shot->prepared->repeatMult : 1.0, i < count});
        }
        for (const auto& repeat : repeats) {
            const auto original = Find(repeat.volley.shot);
            if (!original || player->IsDead() || !SamePlace(player, repeat.volley.flight.source)) continue;
            static std::mt19937 rng{std::random_device{}()};
            auto shot = Core::RepeatedBowShot(*original, std::uniform_real_distribution<double>(0.0, 100.0)(rng));
            shot.attackDamageMult *= repeat.damageMult;
            auto flight = repeat.volley.flight;
            const auto moved = player->GetPosition() - repeat.shooterAt;
            flight.source.origin[0] += moved.x;
            flight.source.origin[1] += moved.y;
            flight.source.origin[2] += moved.z;
            const auto launched = LaunchDerived(std::move(shot), flight, epoch);
            if (launched && repeat.barrage) BowExpansionRuntime::RecordBarrageRepeat();
        }
        BowGemRuntime::TickStormcallerBolts(player, deltaSec, *g_pack);
        for (const auto& event : impacts) {
            const auto live = Find(event.hit.shotId);
            if (!live || live->nativeShot != event.hit.shot->nativeShot || !SamePlace(player, event.hit.flight.source) ||
                (event.run && !MapDeviceRuntime::IsRunRewardable(event.run))) continue;
            const auto target = event.target.get();
            if (event.target && !target) continue;
            if (event.hit.retryPastActor) {
                if (target) BowProjectileRuntime::RetryPastActor(event.hit, target.get(), event.at, event.direction);
                continue;
            }
            if (target && SkillExecution::IsAllyOfPlayer(player, target.get())) continue;
            if (event.hit.shot->PlacesField()) {
                BowExpansionRuntime::Place(event.hit, event.at, event.enemyContact, event.damage);
                continue;
            }
            auto hit = event.hit;
            if (target && !hit.shot->rain)
                hit.continued = BowProjectileRuntime::Relaunch(hit, target.get(), event.at, event.direction);
            if (!hit.shot->gemStats && target && hit.shot->prepared && hit.applyEffects)
                BowExpansionRuntime::IceHit(*hit.shot, target.get(), event.damage, hit.criticalHit);
            if (hit.shot->gemStats) {
                BowGemRuntime::ApplyImpact(hit, target.get(), event.at, event.direction, event.damage,
                    *g_pack, *event.hit.shot->stats);
            }
        }
        FragmentRuntime::Tick(player, deltaSec, *g_pack);
    }

    void Reset()
    {
        {
            std::scoped_lock lock(g_mutex);
            ResetLocked();
        }
        ProjectileRuntime::ForgetBowShards();
        BowProjectileRuntime::Reset();
    }
}
