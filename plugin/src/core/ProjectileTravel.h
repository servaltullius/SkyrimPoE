#pragma once

#include "core/Types.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    enum class ProjectileProximity : std::uint8_t { None, FarShot, PointBlank };

    [[nodiscard]] inline double ProjectileDistanceScale(double travelledSkyrim) noexcept
    {
        if (!std::isfinite(travelledSkyrim)) return 0.0;
        constexpr double first = 35.0 * kPoe2ToSkyrimDistanceScale;
        constexpr double last = 70.0 * kPoe2ToSkyrimDistanceScale;
        return std::clamp((travelledSkyrim - first) / (last - first), 0.0, 1.0);
    }

    // 거리 단위는 결정 284. 플레이어와 표적 간 직선거리가 아니라 발사 이후 실제 궤적을 쓴다.
    [[nodiscard]] inline double ProjectileHitFactor(ProjectileProximity kind, double travelledSkyrim) noexcept
    {
        if (!std::isfinite(travelledSkyrim) || travelledSkyrim < 0.0) return 1.0;
        const double scale = ProjectileDistanceScale(travelledSkyrim);
        switch (kind) {
        case ProjectileProximity::FarShot: return 1.0 + 0.20 * scale;
        case ProjectileProximity::PointBlank: return 1.0 + 0.20 * (1.0 - scale);
        default: return 1.0;
        }
    }

    struct ProjectileTravel
    {
        // The engine counter starts over for each relaunched missile. Samples of the same
        // segment overlap the counter, so never add the two measurements together.
        double prior = 0.0;
        double sampled = 0.0;
        double engine = 0.0;

        // 마지막으로 쏘아진 뒤에 날아온 거리. 튕기거나 갈라진 화살은 그 자리부터 다시 잰다.
        [[nodiscard]] double Leg() const noexcept { return std::max(sampled, engine); }
        [[nodiscard]] double Total() const noexcept { return prior + Leg(); }
        void Advance(double step, double engineDistance) noexcept
        {
            if (std::isfinite(step) && step > 0.0) sampled += step;
            if (std::isfinite(engineDistance) && engineDistance > engine) engine = engineDistance;
        }
        void Relaunch(double gap) noexcept
        {
            prior = Total() + (std::isfinite(gap) && gap > 0.0 ? gap : 0.0);
            sampled = engine = 0.0;
        }
    };
}
