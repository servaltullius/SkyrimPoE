#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

// 적에게서 적으로 순간이동하는 스킬이 이어지는 동안 카메라를 한 자리에 세워 두는 계산(결정 581).
// 카메라가 순간이동을 따라다니면 화면 전체가 튀어 어지럽다.
namespace SkyrimPoE::Core
{
    using CameraPoint = std::array<float, 3>;
    using CameraTurn = std::array<float, 4>;  // 엔진의 NiQuaternion과 같은 차례(w, x, y, z)

    struct CameraPose
    {
        CameraPoint at{};
        CameraTurn turn{ 1, 0, 0, 0 };
    };

    struct CameraAim
    {
        float yaw{};    // 게임의 방위각(북에서 시계 방향, 라디안)
        float pitch{};  // 아래로 숙인 각도(라디안)
    };

    [[nodiscard]] inline CameraPoint ForwardOf(CameraAim aim) noexcept
    {
        const float flat = std::cos(aim.pitch);
        return { std::sin(aim.yaw) * flat, std::cos(aim.yaw) * flat, -std::sin(aim.pitch) };
    }

    [[nodiscard]] inline CameraTurn TurnOf(CameraAim aim) noexcept
    {
        const float cz = std::cos(aim.yaw / 2), sz = std::sin(aim.yaw / 2);
        const float cx = std::cos(aim.pitch / 2), sx = std::sin(aim.pitch / 2);
        return { cz * cx, -cz * sx, sz * sx, -sz * cx };
    }

    [[nodiscard]] inline CameraAim AimOf(const CameraTurn& turn) noexcept
    {
        const auto [w, x, y, z] = turn;
        const float fx = 2 * (x * y - w * z), fy = 1 - 2 * (x * x + z * z), fz = 2 * (y * z + w * x);
        return { std::atan2(fx, fy), -std::asin(std::clamp(fz, -1.0f, 1.0f)) };
    }

    [[nodiscard]] inline CameraPose Blend(const CameraPose& from, const CameraPose& to, double share) noexcept
    {
        const auto part = static_cast<float>(std::clamp(share, 0.0, 1.0));
        CameraPose out;
        for (std::size_t i = 0; i < 3; ++i) out.at[i] = std::lerp(from.at[i], to.at[i], part);
        float dot = 0, length = 0;
        for (std::size_t i = 0; i < 4; ++i) dot += from.turn[i] * to.turn[i];
        const float side = dot < 0 ? -1.0f : 1.0f;  // 가까운 쪽으로 돈다
        for (std::size_t i = 0; i < 4; ++i) {
            out.turn[i] = std::lerp(from.turn[i], to.turn[i] * side, part);
            length += out.turn[i] * out.turn[i];
        }
        length = std::sqrt(length);
        if (!(length > 1e-4f)) return to;
        for (auto& value : out.turn) value /= length;
        return out;
    }

    // 화면 높이의 절반을 거리 1에서 잰 값. 게임의 기본 시야각을 16:9 화면으로 볼 때의 어림값이다.
    inline constexpr float kUsualHalfHeight = 0.47f;

    // 다음 적을 찾는 범위가 화면에 들어오는 거리. 시야가 좁으면 그만큼 더 물러나 같은 넓이를 비춘다.
    [[nodiscard]] inline float HoldDistance(float radius, float halfHeight) noexcept
    {
        const float narrow = halfHeight > 0 && std::isfinite(halfHeight) ? std::clamp(kUsualHalfHeight / halfHeight, 0.75f, 1.5f) : 1.0f;
        return std::clamp(1.4f * radius, 500.0f, 1150.0f) * narrow;
    }

    // 내려다보는 각도. 뒤가 막혔으면 더 높거나 낮은 각도에서 트인 쪽을 찾는다. clear는 그 각도로 물러날 수 있는 거리다.
    template <class Clear>
    [[nodiscard]] float HoldPitch(float live, float wanted, Clear&& clear)
    {
        constexpr float kDegree = 0.0174533f;
        const float first = std::clamp(live, 30 * kDegree, 55 * kDegree);
        float best = first, room = -1;
        for (const float pitch : { first, 20 * kDegree, 42 * kDegree, 10 * kDegree, 58 * kDegree }) {
            const float reach = clear(pitch);
            if (reach >= 0.85f * wanted) return pitch;
            if (reach > room) {
                room = reach;
                best = pitch;
            }
        }
        return best;
    }

    // 세워 둔 자리에서 leash보다 멀어진 만큼만 천천히 따라간다.
    [[nodiscard]] inline CameraPoint FollowSlowly(const CameraPoint& center, const CameraPoint& target, float leash, double dt) noexcept
    {
        const CameraPoint away{ target[0] - center[0], target[1] - center[1], target[2] - center[2] };
        const float distance = std::hypot(away[0], away[1], away[2]);
        if (!(distance > leash) || !std::isfinite(distance)) return center;
        const float part = (distance - leash) / distance * static_cast<float>(std::clamp(dt / 0.35, 0.0, 1.0));
        return { center[0] + away[0] * part, center[1] + away[1] * part, center[2] + away[2] * part };
    }

    class CameraHold
    {
    public:
        static constexpr double kInSec = 0.22;
        static constexpr double kLingerSec = 0.35;  // 마지막 자세가 보이게 잠깐 더 머문다
        static constexpr double kOutSec = 0.50;

        void Start(const CameraPose& live) noexcept
        {
            shown_ = live;
            Enter(Phase::In);
        }

        // 스킬이 이어지는 동안 거듭 부른다. 부르지 않으면 머물렀다가 스스로 돌아간다.
        void Keep(const CameraPose& held) noexcept
        {
            held_ = held;
            idle_ = 0;
            if (phase_ == Phase::Out) Enter(Phase::In);
        }

        // live는 엔진이 이번 장에 놓은 카메라, 돌려주는 값은 보일 카메라다. 비어 있으면 엔진의 것을 그대로 쓴다.
        [[nodiscard]] std::optional<CameraPose> Advance(double dt, const CameraPose& live) noexcept
        {
            if (phase_ == Phase::Off) return std::nullopt;
            idle_ += dt;
            if (phase_ == Phase::In && idle_ > kLingerSec) Enter(Phase::Out);
            else elapsed_ += dt;
            const bool out = phase_ == Phase::Out;
            const double part = std::clamp(elapsed_ / (out ? kOutSec : kInSec), 0.0, 1.0);
            if (out && part >= 1.0) {
                Drop();
                return std::nullopt;
            }
            shown_ = Blend(from_, out ? live : held_, part * part * (3 - 2 * part));
            return shown_;
        }

        void Drop() noexcept { phase_ = Phase::Off; }

        [[nodiscard]] bool Active() const noexcept { return phase_ != Phase::Off; }
        [[nodiscard]] bool Leaving() const noexcept { return phase_ == Phase::Out; }
        [[nodiscard]] bool Settled() const noexcept { return phase_ == Phase::In && elapsed_ >= kInSec; }

    private:
        enum class Phase { Off, In, Out };

        void Enter(Phase phase) noexcept
        {
            phase_ = phase;
            from_ = shown_;
            elapsed_ = 0;
            idle_ = 0;
        }

        Phase phase_ = Phase::Off;
        CameraPose from_{}, held_{}, shown_{};
        double elapsed_{}, idle_{};
    };
}
