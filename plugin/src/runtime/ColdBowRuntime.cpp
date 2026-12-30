#include "PCH.h"
#include "runtime/ColdBowRuntime.h"

#include "core/BuffShow.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/BowGemRuntime.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/ModelEffects.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SoundEffects.h"

#include <atomic>

namespace SkyrimPoE::Runtime::ColdBowRuntime
{
    namespace
    {
        std::atomic<std::uint64_t> g_explosions{};  // 시연에서 발사 전후의 차이만 읽는다.
    }

    std::uint64_t ExplosionsForTest() noexcept { return g_explosions.load(std::memory_order_relaxed); }

    DrawState ReadDraw(RE::PlayerCharacter* player)
    {
        using Phase = Core::SnipeDraw::Phase;
        if (!player || player->IsDead() || !player->Is3DLoaded() || MapDeviceRuntime::IsDeathEscapeInFlight()) return {};
        auto* state = player->AsActorState();
        if (!state || !state->IsWeaponDrawn()) return {};
        Phase phase;
        switch (state->GetAttackState()) {
        case RE::ATTACK_STATE_ENUM::kBowDraw:
        case RE::ATTACK_STATE_ENUM::kBowAttached: phase = Phase::Drawing; break;
        case RE::ATTACK_STATE_ENUM::kBowDrawn: phase = Phase::Full; break;
        case RE::ATTACK_STATE_ENUM::kBowReleasing:
        case RE::ATTACK_STATE_ENUM::kBowReleased: phase = Phase::Releasing; break;
        default: return {};
        }
        auto* held = player->GetEquippedObject(false);
        auto* weapon = held ? held->As<RE::TESObjectWEAP>() : nullptr;
        return weapon && weapon->IsBow() ? DrawState{phase, weapon->GetFormID()} : DrawState{};
    }

    void SignalFullDraw(RE::PlayerCharacter* player, const Core::DataPack& pack, const Core::StatSnapshot& stats)
    {
        if (!pack.FindGem("gem.Snipe", 1)) return;
        const auto state = SaveLoad::GetStateCopy();
        const auto input = Core::ResolveBowRelease(state.inputAssignments, state.slots, false, player->IsSneaking(),
            [&](const auto& slot) { return BowCombatRuntime::Readiness(slot, &stats); }, pack);
        if (input.gemId != "gem.Snipe" || input.disabledReason != Core::InputDisabledReason::None) return;
        const auto yaw = player->GetAngleZ();
        ModelEffects::PlayOnPlayer(ModelEffects::kSnipeReady, ModelEffects::ChestHeight(*player), player->GetScale(),
            Core::kSnipeReadySec, { std::sin(yaw), std::cos(yaw), 0.0f });
        SoundEffects::Play(Core::SoundCue::SnipeReady, player->GetPosition());
    }

    void Explode(const Core::BowArrowHit& hit, RE::Actor* target, const RE::NiPoint3& point,
        double directDamage, const Core::DataPack& pack)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead() || !hit.shot || !hit.shot->stats || !hit.shot->perfectSnipe ||
            hit.shot->snipeGeneration != CombatHooks::CombatGeneration() ||
            hit.shot->snipeRun != MapDeviceRuntime::GetActiveRunId() ||
            (hit.shot->snipeRun && !MapDeviceRuntime::IsRunRewardable(hit.shot->snipeRun)) ||
            MapDeviceRuntime::IsDeathEscapeInFlight() || MapDeviceRuntime::IsUninstallCleanupActive()) return;
        const auto burst = Core::PlanSnipeExplosion(hit, directDamage, hit.shot->supports.AttackRadiusMultiplier(*hit.shot->stats));
        if (!burst) return;
        g_explosions.fetch_add(1, std::memory_order_relaxed);
        auto shot = *hit.shot;
        shot.gemStats->effectElementFraction = burst->coldFraction;
        const auto radius = static_cast<float>(burst->radiusSkyrim);
        if (hit.consumedFreeze) {
            ModelEffects::Play(ModelEffects::kFragmentShatter, point, radius / ModelEffects::kModelRadius, Core::kFragmentShatterSec);
            SoundEffects::Play(Core::SoundCue::FragmentShatter, point);
        } else {
            ModelEffects::Play(ModelEffects::kSnipeBurst, point, radius / ModelEffects::kModelRadius, Core::kSnipeBurstSec,
                point - player->GetPosition());
            SoundEffects::Play(Core::SoundCue::SnipeBurst, point);
        }
        const auto epoch = BowCombatRuntime::Epoch();
        const auto strike = [&](RE::Actor* actor, bool aimed) {
            if (epoch == BowCombatRuntime::Epoch() && shot.snipeGeneration == CombatHooks::CombatGeneration() &&
                !player->IsDead() && !MapDeviceRuntime::IsDeathEscapeInFlight())
                BowGemRuntime::SecondaryHit(shot, actor, burst->damage, hit.criticalHit, pack, *shot.stats, hit.flight.travel.Total(),
                    Core::BowAfterChainDamageMult(hit, 0), nullptr, aimed, hit.flight.piercedEnemies);
        };
        if (target) strike(target, true);
        for (const auto& enemy : SkillExecution::CollectHostileTargets(player, point, radius)) {
            if (enemy.get() != target) strike(enemy.get(), false);
        }
    }
}
