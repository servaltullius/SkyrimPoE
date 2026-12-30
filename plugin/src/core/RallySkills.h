#pragma once

#include "core/Warcries.h"

namespace SkyrimPoE::Core
{
    inline constexpr std::string_view kIntimidateId = "gem.Intimidate";
    inline constexpr std::string_view kAncestralCryId = "gem.AncestralCry";

    struct RallySkill
    {
        WarcrySkill cry;
        double glory{}, gloryPerPower{}, durationPerEndurance{};
        double waveRadius{}, waveAttack{}, waveStunMore{}, waveStep{}, waveOffset{};
        double mortarRadius{}, mortarAttack{}, mortarCooldown{}, minimum{}, maximum{};
        unsigned limit{}, projectiles{}, additionalStrikes{};
        [[nodiscard]] bool Ancestral() const noexcept { return glory > 0; }
        [[nodiscard]] double Duration(unsigned endurance) const noexcept;
        [[nodiscard]] static std::optional<RallySkill> Read(const SkillEffectDefinition& gem, std::uint8_t level);
    };

    // An action can hit multiple enemies, with a different limit for each effect.
    struct RallyAction
    {
        unsigned waves{};
        bool eruption{};
        struct Triggers { bool shockwave{}, mortar{}; };
        [[nodiscard]] Triggers Hit(bool strike, bool cooled) noexcept;
    };

    // Preserve partial motion across ticks. A teleport must not leave a trail
    // of explosions through cells, unloaded land or intervening walls.
    struct RallySteps
    {
        double remainder{};
        struct Crossing { unsigned count{}; double first{}; };
        [[nodiscard]] Crossing Advance(double distance, double step) noexcept;
    };
}
