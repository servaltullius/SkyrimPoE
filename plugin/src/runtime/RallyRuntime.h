#pragma once

#include "core/RallySkills.h"

namespace RE { class Actor; }
namespace SkyrimPoE::Core { class StatEngine; class SkillSystem; struct StatSnapshot; struct Config; }

namespace SkyrimPoE::Runtime::RallyRuntime
{
    void Initialize(const Core::DataPack*, Core::StatEngine*, const Core::Config*, Core::SkillSystem*);
    void Reset();
    void Tick(double dt);
    [[nodiscard]] std::string WhyNotReady(std::uint8_t slot, const Core::StatSnapshot& stats);
    [[nodiscard]] bool CanBypassCooldown(const Core::StatSnapshot& stats, std::uint8_t slot);
    [[nodiscard]] std::string Use(std::uint8_t slot, const Core::StatSnapshot& stats, bool bypassCooldown = false);
    void OnIgnite(RE::Actor*, const Core::StatSnapshot&, std::uint64_t generation);
    [[nodiscard]] bool AncestralActive(std::uint64_t generation);
    [[nodiscard]] std::uint64_t TakeAttack(bool melee, std::uint64_t generation);
    void OnMeleeHit(RE::Actor*, const Core::WarcryEmpowerment&, bool strike);
}
