#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

// 손으로 쓰는 주문의 시전 순서. 누르면 준비하고, 준비가 끝나면 쏘고, 시전 시간이 다 지나야 다음 준비를 시작한다(결정 590).
namespace SkyrimPoE::Core
{
    struct CastRelease
    {
        std::string_view gemId;
        double share{};
    };

    // 원작의 시전 동작에서 주문이 나가는 때를 동작 전체에 대한 비로 적었다. 같은 동작을 쓰는 젬은 값이 같다.
    inline constexpr double kProjectileCast = 0.5, kMortarCast = 0.425, kNovaCast = 0.48, kAreaCast = 0.425, kSummonCast = 0.3,
                            kSweepCast = 0.425, kChargedCast = 0.79;
    inline constexpr std::array kCastReleases{
        CastRelease{ "gem.Fireball", kProjectileCast },
        CastRelease{ "gem.Arc", kProjectileCast },
        CastRelease{ "gem.FrostBolt", kProjectileCast },
        CastRelease{ "gem.FrostDarts", kProjectileCast },
        CastRelease{ "gem.Snap", kProjectileCast },
        CastRelease{ "gem.Spark", kMortarCast },
        CastRelease{ "gem.BallLightning", kMortarCast },
        CastRelease{ "gem.Entangle", kMortarCast },
        CastRelease{ "gem.IceNova", kNovaCast },
        CastRelease{ "gem.Contagion", kAreaCast },
        CastRelease{ "gem.Firestorm", kAreaCast },
        CastRelease{ "gem.OrbOfStorms", kAreaCast },
        CastRelease{ "gem.Despair", kAreaCast },
        CastRelease{ "gem.ElementalWeakness", kAreaCast },
        CastRelease{ "gem.Thunderstorm", kAreaCast },
        CastRelease{ "gem.FrostBomb", kSummonCast },
        CastRelease{ "gem.LivingBomb", kSummonCast },
        CastRelease{ "gem.Tornado", kSweepCast },
        CastRelease{ "gem.ManaTempest", kSweepCast },
        CastRelease{ "gem.FrostWall", kSweepCast },
        CastRelease{ "gem.Comet", kChargedCast },
    };

    [[nodiscard]] constexpr double CastReleaseShare(std::string_view gemId) noexcept
    {
        const auto it = std::ranges::find(kCastReleases, gemId, &CastRelease::gemId);
        return it == kCastReleases.end() ? kProjectileCast : it->share;
    }

    struct CastTiming
    {
        double windup{};    // 누르고 쏠 때까지
        double interval{};  // 누르고 다음 준비를 시작할 때까지
    };

    [[nodiscard]] constexpr CastTiming CastTimingFor(std::string_view gemId, double castTime, double castSpeedMult) noexcept
    {
        constexpr double kDefaultCastTime = 0.65, kSlowest = 0.25, kShortest = 0.12;
        const double interval = std::max(kShortest, (castTime > 0.0 ? castTime : kDefaultCastTime) / std::max(kSlowest, castSpeedMult));
        return { interval * CastReleaseShare(gemId), interval };
    }

    // 손 하나의 시계. 시각은 일시 정지를 뺀 초다.
    class CastClock
    {
    public:
        // 쏘지 못한 뒤 다시 시작하기까지
        static constexpr double kRetrySec = 0.20;
        // 누르고 있는 동안의 다음 준비는 갱신 간격만큼 늦게 시작한다. 이 안이면 제때 시작한 것으로 쳐서 늦은 만큼이 쌓이지 않는다.
        static constexpr double kFrameSec = 0.05;

        // 준비하고 있지 않고 앞의 시전도 끝났는가
        [[nodiscard]] bool Ready(double now) const noexcept { return !winding_ && now >= readyAt_; }

        // 준비를 시작한다. 아직 그럴 수 없으면 거짓이다.
        bool Begin(double now, const CastTiming& timing) noexcept
        {
            if (!Ready(now)) return false;
            const double start = now - readyAt_ <= kFrameSec ? readyAt_ : now;
            winding_ = true;
            refused_ = false;
            startedAt_ = start;
            releaseAt_ = start + timing.windup;
            readyAt_ = start + timing.interval;
            return true;
        }

        [[nodiscard]] bool Winding() const noexcept { return winding_; }
        [[nodiscard]] bool Due(double now) const noexcept { return winding_ && now >= releaseAt_; }
        // 준비가 얼마나 됐는가. 0에서 시작해 쏠 때 1이다.
        [[nodiscard]] double Progress(double now) const noexcept
        {
            return releaseAt_ > startedAt_ ? std::clamp((now - startedAt_) / (releaseAt_ - startedAt_), 0.0, 1.0) : 1.0;
        }
        // 다음에 쏠 때. 쉬고 있으면 지금처럼 계속 누르고 있을 때의 값이다.
        [[nodiscard]] double NextShot(double now, double windup) const noexcept
        {
            return winding_ ? releaseAt_ : std::max(now, readyAt_) + windup;
        }
        // 준비하고 있거나 앞의 시전이 끝나지 않았는가. 쏘지 못하고 쉬는 것은 시전이 아니다.
        [[nodiscard]] bool Busy(double now) const noexcept { return winding_ || (!refused_ && now < readyAt_); }
        // 이 시전이 seconds만큼 멈춰 있었다. 이미 준비한 시간은 그대로 남는다.
        void Delay(double seconds) noexcept
        {
            startedAt_ += seconds;
            releaseAt_ += seconds;
            readyAt_ += seconds;
        }
        // 몇 번째 시전인가. 쏘거나 그만둘 때마다 하나 는다.
        [[nodiscard]] std::uint32_t Serial() const noexcept { return serial_; }

        void Released() noexcept { Finish(); }
        // 마나가 모자라는 것처럼 쏠 수 없었다.
        void Refused(double now) noexcept
        {
            Finish();
            readyAt_ = now + kRetrySec;
            refused_ = true;
        }
        // 비틀거리거나 무기를 넣어서 준비가 끊겼다. 쏘지 않았으므로 바로 다시 시작할 수 있다.
        void Cancel(double now) noexcept
        {
            if (!winding_) return;
            Finish();
            readyAt_ = now;
        }

    private:
        void Finish() noexcept
        {
            winding_ = false;
            ++serial_;
        }

        double startedAt_{};
        double releaseAt_{};
        double readyAt_{};
        std::uint32_t serial_{};
        bool winding_{};
        bool refused_{};
    };

    // 두 손이 따로 시전하는 동안 손마다의 빠르기(결정 594). 두 손을 합치면 한 손의 1.4배다.
    inline constexpr double kBothHandsSpeed = 0.7;

    // now부터 seconds가 흐르는 동안 두 손이 서로를 늦춘다. 한 손만 시전하고 있으면 그대로다.
    inline void ShareCasting(CastClock& right, CastClock& left, double now, double seconds) noexcept
    {
        if (!right.Busy(now) || !left.Busy(now)) return;
        const double lost = seconds * (1.0 - kBothHandsSpeed);
        right.Delay(lost);
        left.Delay(lost);
    }
}
