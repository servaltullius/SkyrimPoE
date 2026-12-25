#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace SkyrimPoE::Core
{
    // How far the body has turned. The clip only holds the pose and the plugin turns the
    // skeleton, so the spin has to gather speed, run down and come round to the facing it
    // started from here. Damage and cost follow CycloneStateMachine and never read this.
    class CycloneSpin
    {
    public:
        static constexpr double kFullTurn = 2.0 * std::numbers::pi;
        static constexpr double kGatherSeconds = 0.18;  // to full speed
        static constexpr double kGatherFrom = 0.4;      // share of full speed on the first frame
        static constexpr double kMinSettle = 0.2;
        static constexpr double kMaxSettle = 0.6;       // PoE2 takes 0.25 to 0.5 s to come out of the spin
        static constexpr double kCutSeconds = 0.12;

        void Start() noexcept
        {
            // A spin that is still running down goes on from the angle it has.
            phase_ = Phase::Turning;
            cut_ = false;
            elapsed_ = 0.0;
            speed_ = 0.0;
        }

        // `radians` is what full speed covers in `dt`.
        void Turn(double radians, double dt) noexcept
        {
            if (phase_ != Phase::Turning || !(dt > 0.0) || !(radians > 0.0)) return;
            elapsed_ += dt;
            const double t = std::min(elapsed_ / kGatherSeconds, 1.0);
            const double share = kGatherFrom + (1.0 - kGatherFrom) * t * t * (3.0 - 2.0 * t);
            speed_ = share * radians / dt;
            angle_ = std::fmod(angle_ + share * radians, kFullTurn);
        }

        // Runs down to the starting facing, always onwards.
        void Release() noexcept
        {
            if (phase_ != Phase::Turning) return;
            if (!(speed_ > 0.0)) {
                Cut();
                return;
            }
            double left = kFullTurn - angle_;
            // Slowing evenly takes 2 * left / speed, and up to three times left / speed never
            // swings past and back. Too close to the end for that needs another turn.
            if (3.0 * left / speed_ < kMinSettle) left += kFullTurn;
            // A slow spin may take longer than the limit rather than hurry to be done in time.
            const double limit = std::max(kMaxSettle, left / speed_);
            Settle(left, std::clamp(2.0 * left / speed_, kMinSettle, limit), speed_);
        }

        // Back by the shorter way, for when something else needs the body.
        void Cut() noexcept
        {
            if (phase_ == Phase::Still || cut_) return;
            Settle(angle_ > kFullTurn / 2.0 ? kFullTurn - angle_ : -angle_, kCutSeconds, 0.0);
            cut_ = true;
        }

        void Reset() noexcept { *this = {}; }

        // Moves a settling spin on. True once it has come to rest.
        bool Advance(double dt) noexcept
        {
            if (phase_ != Phase::Settling) return phase_ == Phase::Still;
            elapsed_ += std::max(dt, 0.0);
            if (elapsed_ >= duration_) {
                Reset();
                return true;
            }
            const double t = elapsed_ / duration_;
            const double hermite = t * t * (3.0 - 2.0 * t) * left_ + t * (1.0 - t) * (1.0 - t) * startSpeed_ * duration_;
            angle_ = std::fmod(from_ + hermite + kFullTurn, kFullTurn);
            return false;
        }

        [[nodiscard]] double Angle() const noexcept { return angle_; }
        [[nodiscard]] bool Settling() const noexcept { return phase_ == Phase::Settling; }
        [[nodiscard]] double Remaining() const noexcept { return Settling() ? duration_ - elapsed_ : 0.0; }

    private:
        enum class Phase { Still, Turning, Settling };

        void Settle(double left, double seconds, double startSpeed) noexcept
        {
            from_ = angle_;
            left_ = left;
            startSpeed_ = startSpeed;
            duration_ = seconds;
            elapsed_ = 0.0;
            phase_ = Phase::Settling;
        }

        Phase phase_ = Phase::Still;
        bool cut_ = false;
        double angle_ = 0.0;
        double elapsed_ = 0.0;
        double speed_ = 0.0;
        double from_ = 0.0;
        double left_ = 0.0;
        double startSpeed_ = 0.0;
        double duration_ = 0.0;
    };
}
