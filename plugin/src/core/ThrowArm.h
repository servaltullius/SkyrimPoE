#pragma once

#include <cstdint>

namespace SkyrimPoE::Core
{
    // 손 주문을 쏘는 간격에 맞춰 던지는 팔을 언제 들고, 당기고, 내지를지 정한다. 쏘는 때는 바꾸지 않는다.
    class ThrowArm
    {
    public:
        // 바닐라의 내지르는 동작은 신호를 받고 0.2초에 팔이 다 뻗는다. 그때 떠나 보이게 쏘기 전에 먼저 보낸다.
        static constexpr double kReleaseBefore = 0.17;
        // 1인칭의 동작은 손을 화면 아래로 뺐다가 내밀어서 0.4초가 걸린다.
        static constexpr double kFirstPersonReleaseBefore = 0.39;
        // 팔을 뒤로 당기는 데 걸리는 시간만큼 더 먼저 당긴다.
        static constexpr double kDrawSec = 0.25;
        static constexpr double kRaiseSec = 0.18;
        // 뻗은 팔이 보이도록 이만큼은 다음 준비를 시작하지 않는다. 이보다 자주 쏘면 던지는 동작이 발사를 거른다.
        static constexpr double kHoldSec = 0.30;
        // 바닐라의 내지르는 동작의 길이. 이 안에 다시 들면 그래프가 뻗은 팔에서 이어서 당긴다.
        static constexpr double kThrowSec = 0.83;

        struct Signals
        {
            bool raise{};
            bool fromRest{};  // raise와 함께 온다. 팔이 내려와 있으니 쥐고 있던 자세를 풀고 들어야 한다.
            bool draw{};
            bool release{};
        };

        // 쏠 수 있는 주문을 누르고 있거나 준비하는 동안 매 갱신에 부른다. next는 다음에 쏠 때, serial은 그것이 몇 번째 시전인지다.
        // winding은 준비를 시작했다는 뜻이다. 혜성처럼 준비가 길어도 그때부터 손을 들고 있는다.
        // releaseBefore는 쏘기 얼마 전에 내지르는 신호를 보낼지다. 준비가 이보다 짧으면 신호를 잇달아 보낸다.
        // 한 번에 신호 하나만 낸다. 그래프는 든 팔에 들어간 다음 갱신부터 당기는 신호를 받고, 당긴 팔에서만 내지르는 신호를 받는다.
        // 함께 보내면 뒤의 것이 버려져 팔을 든 채 쏜다.
        [[nodiscard]] Signals Follow(double now, double next, std::uint32_t serial, bool winding, double releaseBefore = kReleaseBefore) noexcept
        {
            Signals out;
            if (serial != serial_) {
                serial_ = serial;
                stage_ = Stage::Rest;
            }
            const double left = next - now;
            if (stage_ == Stage::Rest && (winding || left <= releaseBefore + kDrawSec + kRaiseSec) && now - thrownAt_ >= kHoldSec) {
                out.raise = true;
                out.fromRest = now - thrownAt_ >= kThrowSec;
                stage_ = Stage::Raised;
            } else if (stage_ == Stage::Raised && left <= releaseBefore + kDrawSec) {
                out.draw = true;
                stage_ = Stage::Drawn;
            } else if (stage_ == Stage::Drawn && left <= releaseBefore) {
                out.release = true;
                stage_ = Stage::Released;
                thrownAt_ = now;
            }
            return out;
        }

        // 손을 놓았거나 쏠 수 없다.
        void Drop() noexcept { stage_ = Stage::Rest; }
        // 준비하는 동안 버튼을 놓았다. 엔진이 팔을 내리므로 아직 내지르지 않았으면 다시 든다.
        void LetGo() noexcept
        {
            if (stage_ != Stage::Released) stage_ = Stage::Rest;
        }

        // 팔을 들고 있거나 내지른 동작이 아직 끝나지 않았는가
        [[nodiscard]] bool Moving(double now) const noexcept
        {
            return stage_ == Stage::Raised || stage_ == Stage::Drawn || now - thrownAt_ < kThrowSec;
        }

    private:
        enum class Stage : std::uint8_t { Rest, Raised, Drawn, Released };

        Stage stage_{};
        std::uint32_t serial_{};
        double thrownAt_{ -kThrowSec };
    };
}
