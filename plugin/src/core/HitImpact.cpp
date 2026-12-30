#include "core/HitImpact.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SkyrimPoE::Core
{
    namespace
    {
        // 스친 타격의 값에서 생명력의 10%를 깎은 타격의 값까지
        float ByLoss(double lifeRatio, double light, double heavy) noexcept
        {
            constexpr double kFullAt = 0.10;
            if (!(lifeRatio > 0.0)) return 0.0f;
            return static_cast<float>(std::lerp(light, heavy, std::min(lifeRatio / kFullAt, 1.0)));
        }
    }

    HitMarks MarksFor(DamageType dominant, bool physical, bool bleeds, bool blunt) noexcept
    {
        HitMarks marks;
        switch (dominant) {
        case DamageType::Fire: marks.element = HitMark::Fire; break;
        case DamageType::Cold: marks.element = HitMark::Cold; break;
        case DamageType::Lightning: marks.element = HitMark::Lightning; break;
        case DamageType::Chaos: marks.element = HitMark::Chaos; break;
        default: break;
        }
        if (physical && bleeds) marks.body = blunt ? HitMark::Crush : HitMark::Cut;
        else if (!marks.element) marks.body = HitMark::Hard;
        return marks;
    }

    float MarkScale(double lifeRatio) noexcept { return ByLoss(lifeRatio, 0.85, 1.2); }

    float JoltStrength(double lifeRatio) noexcept { return ByLoss(lifeRatio, 0.6, 1.0); }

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
