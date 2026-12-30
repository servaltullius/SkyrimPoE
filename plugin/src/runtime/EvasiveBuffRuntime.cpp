#include "PCH.h"
#include "runtime/EvasiveBuffRuntime.h"

#include "core/BuffShow.h"
#include "core/CycloneShow.h"
#include "core/EnergyShield.h"
#include "core/EvasiveBuffs.h"
#include "core/Gen1SpellDelivery.h"
#include "core/StatEngine.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/GrantedAttack.h"
#include "runtime/FieldScene.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/SkillExecution.h"
#include "runtime/SkillCues.h"
#include "runtime/SoundEffects.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <numbers>
#include <utility>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        struct Actions
        {
            Core::GaleForce gale;
            bool shroud{};
        };

        struct LiveBuffs
        {
            FieldScene scene;
            std::uint64_t escape{};
            Core::EvasiveBuffState wind, ghost;
            Actions pending;
            Core::EvasiveMagicHits magic;
        };

        constexpr unsigned kMostShown = 4;  // 한꺼번에 그리는 단계
        std::mutex g_mutex;
        LiveBuffs g_live;
        // 주 갱신 전용. 단계가 바뀔 때만 스탯 엔진을 깨운다.
        Core::WindDancerBonus g_published;

        void ConsumeHit(const Core::StatSnapshot& snap, std::uint64_t generation,
            std::uint32_t casterId = 0, std::uint32_t spellId = 0, std::uint32_t effectId = 0)
        {
            if (snap.gemGeneration != 1 || (!snap.windDancer && !snap.ghostDance) ||
                generation != CombatHooks::CombatGeneration() || MapDeviceRuntime::IsUninstallCleanupActive() ||
                MapDeviceRuntime::IsDeathEscapeInFlight()) return;
            std::scoped_lock lock(g_mutex);
            if (generation != g_live.scene.generation || !g_live.scene.world ||
                g_live.escape != MapDeviceRuntime::GetDeathEscapeRequestCount()) return;
            if (casterId && !g_live.magic.First(casterId, spellId, effectId, Core::EvasiveMagicHits::Clock::now())) return;
            if (snap.windDancer) {
                const auto stages = g_live.wind.Stages();
                if (g_live.wind.Consume(*snap.windDancer)) g_live.pending.gale = snap.windDancer->Gale(stages);
            }
            if (snap.ghostDance && g_live.ghost.Consume(*snap.ghostDance)) g_live.pending.shroud = true;
        }

        double CurrentWindMultiplier(const Core::StatSnapshot& snap)
        {
            const auto generation = CombatHooks::CombatGeneration();
            std::scoped_lock lock(g_mutex);
            return g_live.scene.generation == generation && g_live.escape == MapDeviceRuntime::GetDeathEscapeRequestCount() &&
                g_live.wind.Matches(*snap.windDancer)
                ? snap.windDancer->EvasionMultiplier(g_live.wind.Stages()) : 1.0;
        }

        void Push(RE::Actor& target, RE::NiPoint3 origin, double factor)
        {
            // 얼음 폭발과 같은 안전 조건. 죽거나 날아간 대상과 보스는 밀지 않는다.
            if (target.IsDead() || target.IsDeleted() || target.IsDisabled() || !target.Is3DLoaded() ||
                target.IsInKillMove() || target.IsInRagdollState() || SkillExecution::IsBossOrDragon(&target)) return;
            auto* process = target.GetActorRuntimeData().currentProcess;
            if (!process) return;
            const auto delta = target.GetPosition() - origin;
            if (delta.x * delta.x + delta.y * delta.y < 25.0f) origin.y -= 20.0f;
            process->KnockExplosion(&target, origin, static_cast<float>(Core::kGen1KnockbackBaseMagnitude * factor));
        }

        void ReleaseGale(RE::PlayerCharacter& player, const Core::StatSnapshot& snap,
            const Core::DataPack& pack, const Core::Config& config, const FieldScene& scene, const Core::GaleForce& gale)
        {
            const auto& stats = snap.slotStats[snap.windDancer->key.slot];
            const double multiplier = gale.attackMultiplier * stats.supportAreaDamageMult;
            const auto radius = static_cast<float>(gale.radiusPoe * stats.areaMult * Core::kPoe2ToSkyrimDistanceScale);
            if (!(radius > 0.0f && multiplier > 0.0) || !std::isfinite(radius) || !std::isfinite(multiplier)) return;
            const auto origin = player.GetPosition();
            ModelEffects::Play(ModelEffects::kWindDance, origin, radius / ModelEffects::kModelRadius, Core::kWindDanceSec);
            SoundEffects::Play(Core::SoundCue::WindDance, origin);
            const auto extra = WarcryRuntime::TakeAttack(false, scene.generation);
            for (const auto& target : scene.Collect(origin, radius)) {
                if (scene != FieldScene::Current()) break;
                if (!scene.Eligible(target.get())) continue;
                const auto dealt = DealGrantedAttack(GrantedHit::GaleForce, target.get(), snap, pack, config,
                    scene.generation, multiplier, extra);
                if (dealt > 0.0 && scene == FieldScene::Current() && scene.Eligible(target.get()))
                    Push(*target, origin, gale.knockbackMultiplier);
            }
        }
    }

    double EvasiveBuffRuntime::PlayerEvasion(const Core::StatSnapshot& snap)
    {
        const double evasion = AilmentRuntime::PlayerEvasion(snap);
        return snap.windDancer ? evasion / snap.windEvasionMultiplier * CurrentWindMultiplier(snap) : evasion;
    }

    double EvasiveBuffRuntime::DeflectionRating(const Core::StatSnapshot& snap)
    {
        if (!snap.windDancer || !snap.deflectionPerEvasion) return snap.deflectionRating;
        const double current = snap.evasion / snap.windEvasionMultiplier * CurrentWindMultiplier(snap);
        return std::max(0.0, snap.deflectionRating + (current - snap.evasion) * snap.deflectionPerEvasion);
    }

    void EvasiveBuffRuntime::OnHit(const Core::StatSnapshot& snap, std::uint64_t generation)
    {
        ConsumeHit(snap, generation);
    }

    void EvasiveBuffRuntime::OnMagicHit(const Core::StatSnapshot& snap, std::uint64_t generation,
        std::uint32_t casterId, std::uint32_t spellId, std::uint32_t effectId)
    {
        ConsumeHit(snap, generation, casterId, spellId, effectId);
    }

    void EvasiveBuffRuntime::Tick(double dt, RE::PlayerCharacter& player, const Core::StatSnapshot& snap,
        Core::StatEngine& engine, const Core::DataPack& pack, const Core::Config& config)
    {
        const auto* wind = snap.windDancer ? &*snap.windDancer : nullptr;
        const auto* ghost = snap.ghostDance ? &*snap.ghostDance : nullptr;
        // Hooks do not take the map lock. Validate the scene on the main thread before
        // restoring energy shield or releasing the one pending burst.
        const auto escape = MapDeviceRuntime::GetDeathEscapeRequestCount();
        const auto scene = (wind || ghost) ? FieldScene::Current() : std::optional<FieldScene>{};
        if (!scene) {
            Reset(&engine);
            return;
        }
        const auto recovery = [&](const Core::EvasiveBuff& buff) {
            return snap.passiveAilments.cooldownRecoveryIncPct + snap.slotStats[buff.key.slot].supportDamage.cooldownRecoveryIncPct;
        };

        Actions actions;
        unsigned stages{}, spirits{};
        double regen{};
        {
            std::scoped_lock lock(g_mutex);
            if (g_live.scene != *scene || g_live.escape != escape) {
                g_live = {};
                g_live.scene = *scene;
                g_live.escape = escape;
            }
            if (!wind || !g_live.wind.Matches(*wind)) g_live.pending.gale = {};
            if (!ghost || !g_live.ghost.Matches(*ghost)) g_live.pending.shroud = false;
            g_live.wind.Sync(wind);
            g_live.ghost.Sync(ghost);
            if (ghost) {
                const auto window = std::min(dt, g_live.ghost.RegenRemaining());
                regen = g_live.ghost.Advance(*ghost, dt, recovery(*ghost));
                if (wind && regen > 0.0) regen *= g_live.wind.MeanEvasionMultiplier(*wind, window);
                spirits = g_live.ghost.Stages();
            }
            if (wind) {
                (void)g_live.wind.Advance(*wind, dt, recovery(*wind));
                stages = g_live.wind.Stages();
            }
            actions = std::exchange(g_live.pending, {});
        }
        if (escape != MapDeviceRuntime::GetDeathEscapeRequestCount() || scene != FieldScene::Current()) {
            Reset(&engine);
            return;
        }
        if (stages != g_published.stages || (stages && g_published.key != wind->key)) {
            g_published = stages ? Core::WindDancerBonus{ wind->key, stages } : Core::WindDancerBonus{};
            engine.SetWindDancer(g_published);
        }
        // 연막은 즉시 사라지고 최근 4초간 재생한다. 충전 지연과 무관하며 같은 피해를 되돌려 흡수하지 않는다.
        if (regen > 0.0 && snap.poeMaxEnergyShield > 0.0) {
            auto& pool = Core::GetPlayerEnergyShield();
            const double points = AilmentRuntime::PlayerEvasion(snap) / snap.windEvasionMultiplier * regen;
            pool.Recover(points * pool.Snapshot().max / snap.poeMaxEnergyShield);
        }
        // 바람은 단계마다 한 겹씩 쌓이고, 혼은 남은 수만큼 몸을 돈다.
        for (unsigned i = 0; i < std::min(stages, kMostShown); ++i)
            SkillCues::Wear(SkillCues::Body::Wind, ModelEffects::kWindStage, 24.0f + 30.0f * static_cast<float>(i),
                1.0f - 0.09f * static_cast<float>(i), 2.1f * static_cast<float>(i), i);
        for (unsigned i = 0; i < std::min(spirits, kMostShown); ++i)
            SkillCues::Wear(SkillCues::Body::Ghost, ModelEffects::kGhostStage, 74.0f, 1.0f,
                2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(std::min(spirits, kMostShown)), i);
        if (actions.shroud) {
            ModelEffects::PlayOnPlayer(ModelEffects::kGhostDance, 0.0f, player.GetScale(), Core::kGhostDanceSec);
            SoundEffects::Play(Core::SoundCue::GhostDance, player.GetPosition());
        }
        if (wind && actions.gale.attackMultiplier > 0.0) ReleaseGale(player, snap, pack, config, *scene, actions.gale);
    }

    void EvasiveBuffRuntime::Reset(Core::StatEngine* engine)
    {
        {
            std::scoped_lock lock(g_mutex);
            g_live = {};
        }
        if (engine && g_published.stages) engine->SetWindDancer({});
        g_published = {};
    }

    void EvasiveBuffRuntime::FillView(BuffRuntime::SlotView& view)
    {
        const bool wind = view.gemId == Core::kWindDancerId;
        view.kind = wind ? BuffRuntime::BuffKind::WindDancer : BuffRuntime::BuffKind::GhostDance;
        if (!view.active) return;
        std::scoped_lock lock(g_mutex);
        const auto& state = wind ? g_live.wind : g_live.ghost;
        view.stages = state.Stages();
        view.nextRecoverySec = state.NextSec();
        if (wind) view.bursts = state.Activations();
        else view.recoveries = state.Activations();
    }
}
