#include "core/HitImpact.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SkyrimPoE::Core
{
    float JoltStrength(double lifeRatio) noexcept
    {
        constexpr double kFullAt = 0.10;
        if (!(lifeRatio > 0.0)) return 0.0f;
        return static_cast<float>(std::lerp(0.6, 1.0, std::min(lifeRatio / kFullAt, 1.0)));
    }

    void HitJolt::Kick(float x, float y, float strength) noexcept
    {
        if (!std::isfinite(x) || !std::isfinite(y) || !(strength > 0.0f) || !std::isfinite(strength)) return;
        const float speed = strength * std::numbers::e_v<float> / kPeakSec;
        vx_ += x * speed;
        vy_ += y * speed;
    }

    void HitJolt::Step(float seconds) noexcept
    {
        if (!(seconds > 0.0f) || !std::isfinite(seconds)) return;
        constexpr float kRate = 1.0f / kPeakSec;
        const float fade = std::exp(-kRate * seconds);
        const auto settle = [&](float& at, float& speed) {
            const float pull = speed + kRate * at;
            at = (at + pull * seconds) * fade;
            speed = (speed - kRate * pull * seconds) * fade;
        };
        settle(x_, vx_);
        settle(y_, vy_);
        if (const float size = std::hypot(x_, y_); size > kMost) {
            x_ *= kMost / size;
            y_ *= kMost / size;
        }
    }

    bool HitJolt::Moving() const noexcept
    {
        constexpr float kStill = 0.01f;
        return std::hypot(x_, y_) > kStill || std::hypot(vx_, vy_) * kPeakSec > kStill;
    }
}
