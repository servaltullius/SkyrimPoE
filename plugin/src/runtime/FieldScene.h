#pragma once

#include "runtime/CombatHooks.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"

#include <optional>
#include <unordered_set>

namespace SkyrimPoE::Runtime
{
    // 지면 주문과 함성은 같은 월드·지도·전투 회차 안에서만 적용한다.
    struct FieldScene
    {
        std::uint64_t generation{}, run{};
        RE::FormID world{};
        bool operator==(const FieldScene&) const = default;

        [[nodiscard]] static RE::FormID World(RE::Actor* actor)
        {
            auto* cell = actor ? actor->GetParentCell() : nullptr;
            if (!cell) return 0;
            if (!cell->IsExteriorCell()) return cell->GetFormID();
            const auto* space = actor->GetWorldspace();
            return space ? space->GetFormID() : 0;
        }

        [[nodiscard]] static std::optional<FieldScene> Current()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded() || player->IsDead() || SaveLoad::WorldGemGeneration() != 1 ||
                MapDeviceRuntime::IsUninstallCleanupActive() || MapDeviceRuntime::IsDeathEscapeInFlight()) return {};
            const auto run = MapDeviceRuntime::GetActiveRunId();
            const auto world = World(player);
            if (!world || (run && !MapDeviceRuntime::IsRunRewardable(run))) return {};
            return FieldScene{ CombatHooks::CombatGeneration(), run, world };
        }

        [[nodiscard]] bool Eligible(RE::Actor* target) const
        {
            if (!SkillExecution::CanDamageTarget(RE::PlayerCharacter::GetSingleton(), target, false) ||
                World(target) != world) return false;
            const auto owner = MapDeviceRuntime::GetMapActorScaling(target->GetFormID()).runId;
            return !owner || owner == run;
        }

        [[nodiscard]] auto Collect(const RE::NiPoint3& at, double radius) const
        {
            auto targets = SkillExecution::CollectHostileTargets(RE::PlayerCharacter::GetSingleton(), at, static_cast<float>(radius));
            std::unordered_set<RE::FormID> seen;
            std::erase_if(targets, [&](const auto& target) {
                return !Eligible(target.get()) || !seen.insert(target->GetFormID()).second;
            });
            return targets;
        }
    };
}
