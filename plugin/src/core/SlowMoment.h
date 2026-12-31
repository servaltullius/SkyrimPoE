#pragma once

#include <algorithm>

// 결정적인 순간에 시간을 잠깐 늦췄다가 되돌리는 곡선(결정 581). 흐르는 시간은 모두 실제 시간이다.
namespace SkyrimPoE::Core
{
    class SlowMoment
    {
    public:
        static constexpr double kInSec = 0.04;
        static constexpr double kOutSec = 0.18;

        // scale배로 늦추고 seconds 동안 그대로 두었다가 되돌린다. 이미 늦춘 도중이면 지금 빠르기에서 이어 간다.
        // 다른 것이 시간을 늦춰 두었으면 그 빠르기를 from으로, 끝난 뒤 돌아갈 빠르기를 rest로 준다.
        void Start(float scale, double seconds, float from = 1.0f, float rest = 1.0f) noexcept
        {
            rest_ = std::clamp(rest, 0.1f, 10.0f);
            from_ = std::min(now_, std::clamp(from, 0.1f, 1.0f));
            low_ = std::clamp(scale, 0.1f, 1.0f);
            hold_ = std::clamp(seconds, 0.0, 1.0);
            elapsed_ = 0;
            active_ = true;
        }

        // 머물지 않고 지금 빠르기에서 되돌린다.
        void Stop() noexcept
        {
            if (!active_ || elapsed_ >= kInSec + hold_) return;
            from_ = low_ = now_;
            hold_ = 0;
            elapsed_ = kInSec;
        }

        void Drop() noexcept
        {
            active_ = false;
            now_ = 1;
        }

        // dt가 지난 뒤의 시간 배율
        float Advance(double dt) noexcept
        {
            if (!active_) return now_ = 1;
            elapsed_ += std::max(0.0, dt);
            const auto ease = [](double part) {
                const auto x = static_cast<float>(std::clamp(part, 0.0, 1.0));
                return x * x * (3 - 2 * x);
            };
            const double after = elapsed_ - kInSec - hold_;
            if (after >= kOutSec) {
                Drop();
                return rest_;
            }
            now_ = after > 0 ? low_ + (rest_ - low_) * ease(after / kOutSec) : from_ + (low_ - from_) * ease(elapsed_ / kInSec);
            return now_;
        }

        [[nodiscard]] bool Active() const noexcept { return active_; }
        [[nodiscard]] float Scale() const noexcept { return now_; }
        [[nodiscard]] float Rest() const noexcept { return rest_; }

    private:
        double hold_{}, elapsed_{};
        float from_{ 1 }, low_{ 1 }, now_{ 1 }, rest_{ 1 };
        bool active_{};
    };
}
