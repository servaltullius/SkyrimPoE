#pragma once

#include "core/Types.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <optional>

namespace SkyrimPoE::Core
{
    // First half locked, then recover 160 percentage points per second.
    inline double RainMovementFactor(double elapsed, double duration, double reductionPct)
    {
        if (!(elapsed >= 0 && elapsed < duration)) return 1.0;
        const double penalty = 0.7 * (1.0 - std::clamp(reductionPct, 0.0, 100.0) / 100.0);
        return std::min(1.0, 1.0 - penalty + 1.6 * std::max(0.0, elapsed - duration * 0.5));
    }

    struct ArrowRainPosition
    {
        double x = 0.0;
        double y = 0.0;
    };

    struct ArrowRainInput
    {
        ArrowRainPosition center;
        std::uint32_t baseArrows = 0;
        std::uint32_t additionalArrows = 0;
        double increasedArrowCountPct = 0.0;
        bool consumedFrenzy = false;
        double projectileSpeedMultiplier = 1.0;
        double radiusMultiplier = 1.0;
        bool doubleFrenzyBenefit = false;
    };

    struct ArrowRainImpact
    {
        ArrowRainPosition position;
        double offsetSec = 0.0;
    };

    struct ArrowRainPlan
    {
        static constexpr unsigned kMaximumActiveRains = 1;
        ArrowRainPosition center;
        std::uint32_t arrowCount = 0;
        double rainRadiusSkyrim = 0.0;
        double impactRadiusSkyrim = 0.0;
        double firstImpactDelaySec = 1.2;  // rain_of_arrows_target_delay_ms
        double impactIntervalSec = 0.08;  // rain_of_arrows_delay_per_arrow
        // How long before its hit an arrow appears. The models in tools/vfx/build_vfx_nifs.py use the same times.
        // It never exceeds firstImpactDelaySec, so a shot already in the air always lands before the next rain takes over.
        double fallSec = 0.6;
        bool outward = false;
        double minimumTargetHitIntervalSec = 0.12;  // rain_hit_delay_ms

        [[nodiscard]] std::optional<ArrowRainImpact> ImpactAt(std::uint32_t index,
            double radialUnit, double angularUnit) const noexcept
        {
            if (index >= arrowCount || !(radialUnit >= 0.0 && radialUnit <= 1.0) ||
                !(angularUnit >= 0.0 && angularUnit <= 1.0)) return std::nullopt;
            // Equal-area sampling within the targeting circle. The client tables do not specify the random layout.
            const double radius = rainRadiusSkyrim * std::sqrt(outward ?
                (arrowCount == 1 ? 0.0 : static_cast<double>(index) / (arrowCount - 1)) : radialUnit);
            const double angle = 2.0 * std::numbers::pi * angularUnit;
            return ArrowRainImpact{{center.x + radius * std::cos(angle), center.y + radius * std::sin(angle)},
                firstImpactDelaySec + index * impactIntervalSec};
        }
    };

    [[nodiscard]] inline std::optional<ArrowRainPlan> MakeHailPlan(ArrowRainPosition center,
        unsigned loaded, unsigned extra, double radiusMultiplier) noexcept
    {
        if (!loaded || extra > std::numeric_limits<unsigned>::max() - loaded ||
            !std::isfinite(center.x) || !std::isfinite(center.y) ||
            !std::isfinite(radiusMultiplier) || radiusMultiplier <= 0.0) return std::nullopt;
        ArrowRainPlan p;
        p.center = center;
        // One activation spends the whole stock. Apply additional rain projectiles once per release.
        p.arrowCount = loaded + extra;
        p.rainRadiusSkyrim = 40 * kPoe2ToSkyrimDistanceScale * radiusMultiplier;
        p.impactRadiusSkyrim = 10 * kPoe2ToSkyrimDistanceScale * radiusMultiplier;
        if (!std::isfinite(p.rainRadiusSkyrim)) return std::nullopt;
        p.outward = true;
        p.firstImpactDelaySec = 0.3;
        p.impactIntervalSec = 0.1;
        p.fallSec = 0.3;
        p.minimumTargetHitIntervalSec = 0.2;
        return p;
    }

    [[nodiscard]] inline std::optional<ArrowRainPlan> MakeArrowRainPlan(const ArrowRainInput& input) noexcept
    {
        if (!input.baseArrows || !std::isfinite(input.center.x) || !std::isfinite(input.center.y) ||
            !std::isfinite(input.increasedArrowCountPct) || !std::isfinite(input.projectileSpeedMultiplier) ||
            input.projectileSpeedMultiplier <= 0.0 || !std::isfinite(input.radiusMultiplier) ||
            input.radiusMultiplier <= 0.0) return std::nullopt;

        // Rain of Arrows consumes one charge for 150% more arrows. Its base count already exceeds the normal shot cap.
        // Double the bonus (+150% -> +300%), not the whole volley.
        const double frenzyMultiplier = input.doubleFrenzyBenefit ? 4.0 : 2.5;
        const double arrows = (static_cast<double>(input.baseArrows) + input.additionalArrows) *
            (1.0 + input.increasedArrowCountPct / 100.0) * (input.consumedFrenzy ? frenzyMultiplier : 1.0);
        if (!std::isfinite(arrows) || arrows < 1.0 || arrows > std::numeric_limits<std::uint32_t>::max()) {
            return std::nullopt;
        }
        ArrowRainPlan plan;
        plan.center = input.center;
        plan.arrowCount = static_cast<std::uint32_t>(arrows);
        plan.rainRadiusSkyrim = 36.0 * kPoe2ToSkyrimDistanceScale * input.radiusMultiplier;
        plan.impactRadiusSkyrim = 7.0 * kPoe2ToSkyrimDistanceScale * input.radiusMultiplier;
        plan.impactIntervalSec /= input.projectileSpeedMultiplier;
        if (!std::isfinite(plan.rainRadiusSkyrim) || !std::isfinite(plan.impactIntervalSec)) return std::nullopt;
        return plan;
    }
}
