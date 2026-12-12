#include "PCH.h"
#include "runtime/BowCombatRuntime.h"

#include "core/GemForms.h"
#include "runtime/BowGemRuntime.h"
#include "runtime/BowProjectileRuntime.h"
#include "runtime/BowShotRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModState.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"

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
        std::atomic<std::uint64_t> g_epoch{};
        bool g_accepting{};
        double g_baseMaxMagicka{}, g_maxHealth{};
        struct Volley
        {
            std::uint64_t shot;
            Core::BowArrowFlight flight;
        };
        struct ArrowImpact
        {
            Core::BowArrowHit hit;
            RE::ActorHandle target;
            RE::NiPoint3 at, direction;
            double damage;
            std::uint64_t run;
        };
        std::vector<Volley> g_volleys;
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
            g_epoch.store(g_shots.Epoch());
            g_impacts.clear();
            g_volleys.clear();
            BowGemRuntime::ResetStormcallerBolts();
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
    }

    Core::InputReadiness Readiness(const Core::SkillSlot& slot, const Core::StatSnapshot* stats)
    {
        if (!GameplayAvailable()) return Core::InputReadiness::NotReady;
        if (Core::IsNativeAttackId(slot.gem.gemId)) return Core::InputReadiness::Ready;
        if (!g_pack || !Core::GemForms::AllowsExecution(1, slot.gem.gemId)) return Core::InputReadiness::NotReady;
        const auto* def = g_pack->FindGem(slot.gem.gemId, 1);
        const auto* level = def ? def->GetLevel(slot.gem.level) : nullptr;
        if (!level) return Core::InputReadiness::NotReady;
        if (!stats || (g_config->enforceGemRequirements && !Core::MeetsGemRequirements(*level, *stats)))
            return Core::InputReadiness::RequirementNotMet;
        return Core::InputReadiness::Ready;
    }

    std::uint64_t Epoch() noexcept { return g_epoch.load(); }

    Core::BowShotReport LatestReport(std::uint64_t binding)
    {
        std::scoped_lock lock(g_mutex);
        const auto report = g_shots.LatestReport(binding);
        // 칸 상세는 마지막 기록을 보존한다. HUD는 실제 발사가 끝난 뒤 잠시만 표시한다.
        if (!binding && (report.volleyPending || g_flightTimeSec - report.changedAt >= 2.0)) return {};
        return report;
    }

    std::shared_ptr<const Core::StatSnapshot> Snapshot()
    {
        return g_engine ? g_engine->GetSnapshot() : nullptr;
    }

    std::uint64_t Begin(std::uint32_t weapon, std::uint32_t ammo, std::uint64_t epoch)
    {
        if (!ModState::AllowsGameplay() || !g_pack || !weapon || epoch != Epoch() || !GameplayAvailable() || SaveLoad::WorldGemGeneration() != 1) return 0;
        const auto state = SaveLoad::GetStateCopy();
        const auto stats = g_engine->GetSnapshot();
        if (!stats || stats->gemGeneration != 1) return 0;
        Core::BowShotSnapshot shot;
        shot.input = Core::ResolveInput(state.inputAssignments, state.slots, Core::SkillInputSlot::BowRelease,
            { Core::SkyrimWeaponKind::Bow }, [&](const auto& slot) { return Readiness(slot, stats.get()); }, *g_pack);
        if (!shot.input.slotIndex || shot.input.disabledReason != Core::InputDisabledReason::None) return 0;
        const auto& slot = state.slots[*shot.input.slotIndex];
        shot.weaponId = weapon;
        shot.ammoId = ammo;
        const auto* bow = g_pack->FindGem(slot.gem.gemId, 1);
        shot.level = bow ? bow->CalculationLevel(slot.gem.level, stats->requiredAttributeSkillLevels) : slot.gem.level;
        shot.stats = stats;
        shot.supports = Core::ComputeNativeAttackAugment(slot, *g_pack, 1, {}, g_config->enforceGemRequirements ? stats.get() : nullptr);
        shot.projectileAilmentChanceIncPct = stats->bowProjectileAilmentChanceIncPct;
        shot.gemStats = Core::ResolveBowGemStats(*g_pack, slot.gem.gemId, slot.gem.level, stats->requiredAttributeSkillLevels);
        if (shot.gemStats) {
            shot.attackDamageMult = shot.gemStats->DamageAtEngineSpeed();
        } else if (!Core::IsNativeAttackId(slot.gem.gemId)) {
            return 0;
        }
        const auto& passives = stats->passiveAilments;
        shot.supports.pierceCount = static_cast<std::uint8_t>(std::clamp(
            shot.supports.pierceCount + passives.bowExtraPierce, 0, Core::kMaxPierceCount));
        if (passives.bowExtraArrowChancePct > 0.0) {
            static thread_local std::mt19937 rng{std::random_device{}()};
            const double rolled = std::floor((passives.bowExtraArrowChancePct +
                std::uniform_real_distribution<double>(0.0, 100.0)(rng)) / 100.0);
            shot.supports.additionalProjectiles = static_cast<std::uint8_t>(std::min(
                shot.supports.additionalProjectiles + rolled, static_cast<double>(Core::kMaxAdditionalProjectiles)));
        }
        if (shot.gemStats) {
            thread_local std::mt19937 rng{std::random_device{}()};
            shot.criticalHit = Core::ResolveBowCriticalHit(shot, std::uniform_real_distribution<double>(0.0, 100.0)(rng));
        }
        std::scoped_lock lock(g_mutex);
        if (epoch != Epoch() || !g_accepting || !GameplayAvailable() || !ModState::AllowsGameplay()) return 0;
        if (shot.gemStats)
            shot.cost = Core::BowSkillResourceCost(*shot.gemStats, shot.supports, *stats, g_baseMaxMagicka, g_maxHealth);
        return g_shots.Begin(std::move(shot), g_flightTimeSec);
    }

    void Finish(std::uint64_t shot)
    {
        if (!shot) return;
        std::scoped_lock lock(g_mutex);
        g_shots.FinishLaunch(shot);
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
        if (!g_accepting || !GameplayAvailable() || !g_shots.AttachArrow(shot, handle, flight, g_flightTimeSec)) return false;
        if (volley) g_volleys.push_back({shot, std::move(flight)});
        return true;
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
        bool targetIsPlayer, bool isHostile, std::uint64_t epoch)
    {
        std::scoped_lock lock(g_mutex);
        if (!g_accepting || !GameplayAvailable() || epoch != Epoch()) return {};
        return g_shots.InspectContact(handle, g_flightTimeSec, targetId, targetIsPlayer, isHostile);
    }

    double DamageScale(Core::BowArrowHit& hit, bool& critical)
    {
        const auto result = Core::BowImpactCritical(*hit.shot, critical);
        hit.criticalHit = result;
        critical = result.critical;
        return Core::BowHitScale(hit, result.damageMult) * (kEngineDamageIncludesDraw ? 1.0 : hit.flight.power);
    }

    void Impact(const Core::BowArrowHit& hit, RE::Actor* target, const RE::NiPoint3& point,
        const RE::NiPoint3& direction, double damage, std::uint64_t epoch)
    {
        if (!target || (!hit.applyEffects && !hit.retryPastActor)) return;
        const auto run = MapDeviceRuntime::GetMapActorScaling(target->GetFormID()).runId;
        const auto handle = target->GetHandle();
        if (!handle) return;
        std::scoped_lock lock(g_mutex);
        if (epoch == Epoch() && g_accepting && GameplayAvailable() && g_shots.FindShot(hit.shotId, g_flightTimeSec))
            g_impacts.push_back({hit, handle, point, direction, damage, run});
    }

    void Terrain(std::uint32_t handle, const RE::NiPoint3& point, std::uint64_t epoch, double engineDistance)
    {
        std::scoped_lock lock(g_mutex);
        if (!g_accepting || epoch != Epoch() || !GameplayAvailable()) return;
        auto hit = g_shots.TakeTerrainImpact(handle, g_flightTimeSec);
        if (!hit || !hit->shot->gemStats) return;
        hit->flight.FinishSegment({point.x, point.y, point.z}, engineDistance);
        const auto& source = hit->flight.source;
        const auto& d = source.direction;
        // A wall has no HitData. Use the weapon damage captured at launch and its draw exactly once.
        const auto& stats = hit->shot->stats;
        // 패시브의 피해 증가는 2차 효과의 적중에서 유형별로 붙는다.
        const double damage = hit->flight.DrawnWeaponDamage() * Core::BowHitScale(*hit, hit->shot->criticalHit.damageMult) *
            (stats && stats->poe2Passives ? stats->NativeAttackFactor(false) : 1.0);
        g_impacts.push_back({*hit, {}, point, {d[0], d[1], d[2]}, damage, 0});
    }

    CostView DescribeCost(const std::optional<Core::BowGemStats>& gem, const Core::NativeAttackAugmentStats& supports,
        const Core::StatSnapshot* stats)
    {
        CostView view;
        if (!gem || !BowShotRuntime::HooksInstalled()) {
            view.known = true;
            return view;
        }
        std::scoped_lock lock(g_mutex);
        if (!stats || !g_accepting) return view;
        view.known = true;
        view.cost = Core::BowSkillResourceCost(*gem, supports, *stats, g_baseMaxMagicka, g_maxHealth);
        const auto available = g_shots.AvailableResources();
        view.insufficientMagicka = !view.cost.CanPayMagicka(available.magicka);
        view.insufficientHealth = !view.cost.CanPayHealth(available.health);
        return view;
    }

    void Tick(double deltaSec, bool paused)
    {
        const auto epoch = Epoch();
        if (!g_pack) return;
        if (!GameplayAvailable() || SaveLoad::WorldGemGeneration() != 1) {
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
        if (!values) return;
        BowProjectileRuntime::RestoreShooters();
        std::vector<Volley> volleys;
        std::vector<ArrowImpact> impacts;
        Core::SkillResourceCost debit;
        const double current = std::max(0.0f, values->GetActorValue(RE::ActorValue::kMagicka));
        const auto stats = Snapshot();
        const auto health = values->GetActorValue(RE::ActorValue::kHealth) +
            (stats ? PassiveRuntime::OverflowLife(*stats, player) : 0.0);
        const auto maxHealth = values->GetPermanentActorValue(RE::ActorValue::kHealth);
        const auto baseMaxMagicka = CombatHooks::GetBaseSkyrimMaxMagicka(player);
        {
            std::scoped_lock lock(g_mutex);
            if (Epoch() != epoch || !GameplayAvailable()) return;
            g_flightTimeSec += deltaSec;
            g_shots.Expire(g_flightTimeSec);
            g_baseMaxMagicka = baseMaxMagicka;
            g_maxHealth = maxHealth;
            g_shots.PublishResources(current, health);
            debit = g_shots.TakeCommittedCost();
            g_accepting = true;
            volleys.swap(g_volleys);
            impacts.swap(g_impacts);
        }
        if (debit.magicka > 0.0 || debit.health > 0.0) {
            if (debit.magicka > 0.0) values->DamageActorValue(RE::ActorValue::kMagicka, static_cast<float>(debit.magicka));
            const auto cost = stats ? PassiveRuntime::SpendOverflow(*stats, player, debit.health) : debit.health;
            if (cost > 0.0) values->DamageActorValue(RE::ActorValue::kHealth, static_cast<float>(cost));
            BowShotRuntime::RecordCost(debit.magicka + debit.health);
        }
        for (const auto& volley : volleys) {
            if (const auto shot = Find(volley.shot); shot && SamePlace(player, volley.flight.source)) {
                BowProjectileRuntime::LaunchVolley(volley.shot, *shot, volley.flight);
            }
            std::scoped_lock lock(g_mutex);
            g_shots.FinishVolley(volley.shot, g_flightTimeSec);
        }
        BowGemRuntime::TickStormcallerBolts(player, deltaSec, *g_pack);
        for (const auto& event : impacts) {
            if (!Find(event.hit.shotId) || !SamePlace(player, event.hit.flight.source) ||
                (event.run && !MapDeviceRuntime::IsRunRewardable(event.run))) continue;
            const auto target = event.target.get();
            if (event.target && !target) continue;
            if (event.hit.retryPastActor) {
                if (target) BowProjectileRuntime::RetryPastActor(event.hit, target.get(), event.at, event.direction);
                continue;
            }
            if (target && SkillExecution::IsAllyOfPlayer(player, target.get())) continue;
            if (target) BowProjectileRuntime::Relaunch(event.hit, target.get(), event.at, event.direction);
            if (event.hit.shot->gemStats) {
                BowGemRuntime::ApplyImpact(event.hit, target.get(), event.at, event.direction, event.damage,
                    *g_pack, *event.hit.shot->stats);
            }
        }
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
