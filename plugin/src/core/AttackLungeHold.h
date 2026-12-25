#pragma once

#include <algorithm>
#include <utility>

namespace SkyrimPoE::Core
{
    // The engine starts every attack as a light one and turns it into a power attack about 0.3 s into the
    // press. Movesets lunge in that time, so Cyclone would start some way ahead of where it was pressed. The
    // lunge is kept back while the press may still become Cyclone, dropped when it does and given back when
    // it was only a light attack (decision 537).
    class AttackLungeHold
    {
    public:
        static constexpr float kMaxHoldSec = 0.5f;
        static constexpr float kReturnSec = 0.12f;

        void Begin() noexcept { holdLeft_ = kMaxHoldSec; }
        void Cancel() noexcept { *this = {}; }

        // x and y are this frame's movement from the animation.
        void Apply(float deltaSec, bool held, float& x, float& y) noexcept
        {
            if (!(deltaSec > 0.0f)) return;
            if (held && holdLeft_ > 0.0f) {
                holdLeft_ -= deltaSec;
                returnLeft_ = kReturnSec;
                x_ += std::exchange(x, 0.0f);
                y_ += std::exchange(y, 0.0f);
                return;
            }
            holdLeft_ = 0.0f;
            if (!(returnLeft_ > 0.0f)) return;
            const float share = std::min(1.0f, deltaSec / returnLeft_);
            returnLeft_ -= deltaSec;
            const float backX = x_ * share, backY = y_ * share;
            x += backX;
            y += backY;
            x_ -= backX;
            y_ -= backY;
        }

    private:
        float holdLeft_ = 0.0f;
        float returnLeft_ = 0.0f;
        float x_ = 0.0f;
        float y_ = 0.0f;
    };
}
