#pragma once

#include "core/CameraStyle.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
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
        float reach{};  // 보고 있는 몸까지 앞으로 잰 거리. 모르면 0이다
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

    [[nodiscard]] inline CameraPoint SightOf(const CameraTurn& turn) noexcept
    {
        const auto [w, x, y, z] = turn;
        return { 2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x) };
    }

    [[nodiscard]] inline CameraTurn TurnOf(CameraAim aim) noexcept
    {
        const float cz = std::cos(aim.yaw / 2), sz = std::sin(aim.yaw / 2);
        const float cx = std::cos(aim.pitch / 2), sx = std::sin(aim.pitch / 2);
        return { cz * cx, -cz * sx, sz * sx, -sz * cx };
    }

    [[nodiscard]] inline CameraAim AimOf(const CameraTurn& turn) noexcept
    {
        const auto [fx, fy, fz] = SightOf(turn);
        return { std::atan2(fx, fy), -std::asin(std::clamp(fz, -1.0f, 1.0f)) };
    }

    // 두 카메라 사이. 보고 있는 몸까지의 거리를 알면 그 몸을 축으로 물러나고 돈다. 자리와 각도를 따로 섞으면 그 사이 배경이 위아래로 한 번 되돌아온다.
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
        out.reach = std::lerp(from.reach, to.reach, part);
        if (from.reach > 0 && to.reach > 0) {
            out.reach = from.reach * std::pow(to.reach / from.reach, part);  // 거리를 비율로 옮겨야 캐릭터의 크기가 고르게 변한다
            const auto a = SightOf(from.turn), b = SightOf(to.turn), now = SightOf(out.turn);
            for (std::size_t i = 0; i < 3; ++i)
                out.at[i] = std::lerp(from.at[i] + a[i] * from.reach, to.at[i] + b[i] * to.reach, part) - now[i] * out.reach;
        }
        return out;
    }

    // 카메라가 from에서 to로 옮겨 가는 동안 그 몸에 가장 가까워지는 거리. 도착할 자리가 비어 있어도 지나는 길에 선 사람의 머리를 뚫을 수 있다.
    [[nodiscard]] inline float Passing(const CameraPose& from, const CameraPose& to, const CameraPoint& chest) noexcept
    {
        constexpr int kSteps = 24;
        constexpr float kBelow = 30.0f, kHead = 50.0f;  // 가슴에서 아래와 위로 살피는 높이
        float closest = std::numeric_limits<float>::max();
        for (int i = 0; i <= kSteps; ++i) {
            const auto at = Blend(from, to, static_cast<double>(i) / kSteps).at;
            closest = std::min(closest, std::hypot(at[0] - chest[0], at[1] - chest[1], at[2] - std::clamp(at[2], chest[2] - kBelow, chest[2] + kHead)));
        }
        return closest;
    }

    // 화면 높이의 절반을 거리 1에서 잰 값. 게임의 기본 시야각을 16:9 화면으로 볼 때의 어림값이다.
    inline constexpr float kUsualHalfHeight = 0.47f;

    // 시야가 좁으면 그만큼 더 물러나야 같은 넓이를 비춘다.
    [[nodiscard]] inline float NarrowBy(float halfHeight) noexcept
    {
        return halfHeight > 0 && std::isfinite(halfHeight) ? std::clamp(kUsualHalfHeight / halfHeight, 0.75f, 1.5f) : 1.0f;
    }

    // 벨 적들이 모두 화면에 들어오는 거리. 다음 적을 찾는 범위 전체를 담으면 캐릭터가 너무 작아 무엇을 하는지 보이지 않는다.
    [[nodiscard]] inline float HoldDistance(float radius, float halfHeight) noexcept
    {
        return std::clamp(1.4f * radius, 500.0f, 1150.0f) * NarrowBy(halfHeight);
    }

    // 화면 한가운데에서 카메라 쪽으로 이만큼 다가와도 발이 화면 아래로 잘리지 않는다. drop은 한가운데에서 발까지의 높이다.
    [[nodiscard]] inline float NearReach(float distance, float pitch, float halfHeight, float drop) noexcept
    {
        constexpr float kFoot = 0.84f;  // 발이 놓여도 되는 가장 낮은 자리. 1이 화면의 맨 아래다
        const float slope = kFoot * halfHeight, sine = std::sin(pitch), cosine = std::cos(pitch);
        const float lean = sine + slope * cosine;
        return lean > 0.05f ? std::max(0.0f, (slope * (distance + drop * sine) - drop * cosine) / lean) : distance;
    }

    // 카메라 쪽으로 다가온 거리. 멀어졌으면 음수다.
    [[nodiscard]] inline float Nearer(const CameraPoint& center, const CameraPoint& at, float yaw) noexcept
    {
        return -((at[0] - center[0]) * std::sin(yaw) + (at[1] - center[1]) * std::cos(yaw));
    }

    // 캐릭터가 한가운데에서 이만큼 벗어날 때까지는 카메라가 따라가지 않는다. 카메라 쪽으로는 화면 아래에 먼저 닿으므로 더 짧다.
    [[nodiscard]] inline float Leash(const CameraPoint& center, const CameraPoint& target, CameraAim aim, float distance, float halfHeight, float drop) noexcept
    {
        const float most = 0.36f * distance, toward = Nearer(center, target, aim.yaw);
        const float flat = std::hypot(target[0] - center[0], target[1] - center[1]);
        if (!(toward > 1.0f)) return most;
        return std::clamp(NearReach(distance, aim.pitch, halfHeight, drop) * flat / toward, 0.20f * distance, most);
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

    // 넓은 장면이 살아 있게 하는 느린 움직임. 처음 빠르기로 돌기 시작해 kMost에서 잦아든다. 빠르면 어지럽다.
    struct CameraDrift
    {
        static constexpr float kRate = 0.17f;    // 초마다 약 10도
        static constexpr float kMost = 0.38f;    // 모두 합해 약 22도
        static constexpr float kCloser = 0.18f;  // 그동안 다가가는 거리의 비율

        [[nodiscard]] static float Turn(double seconds) noexcept
        {
            return kMost * (1.0f - std::exp(-kRate / kMost * static_cast<float>(std::max(0.0, seconds))));
        }
        [[nodiscard]] static float Distance(double seconds) noexcept { return 1.0f - kCloser * Turn(seconds) / kMost; }
    };

    // 넓은 장면. distance는 넓게 세우는 거리에 곱한다.
    struct CameraShot
    {
        CameraAim aim{};
        float distance = 1.0f;
    };

    // 카메라를 세운 지 seconds가 지났을 때의 장면. way는 천천히 도는 쪽(1이나 -1)이다.
    [[nodiscard]] inline CameraShot ShotAt(CameraStyle style, CameraAim wide, float way, double seconds) noexcept
    {
        if (style != CameraStyle::Film) return { wide, 1.0f };
        return { { wide.yaw + way * CameraDrift::Turn(seconds), wide.pitch }, CameraDrift::Distance(seconds) };
    }

    // 물러난 거리를 목표까지 옮긴다. 한 번에 당기면 어지럽지만, 벽에 막혔을 때(walled) 천천히 당기면 벽 뒤가 보이므로 네 배 빠르게 당긴다.
    [[nodiscard]] inline float EaseDistance(float now, float target, double dt, bool walled = false) noexcept
    {
        const bool nearer = walled && target < now;
        const double kEase = nearer ? 0.10 : 0.25;
        const float kFastest = nearer ? 2400.0f : 600.0f;  // 초마다
        const auto passed = static_cast<float>(std::max(0.0, dt));
        const float step = (target - now) * std::min(1.0f, passed / static_cast<float>(kEase));
        return now + std::clamp(step, -kFastest * passed, kFastest * passed);
    }

    // 카메라와 몸 사이에 선 다른 몸이 화면을 가리는 정도(0~1). 카메라에 가깝고 화면 가운데에 가까울수록 크다.
    [[nodiscard]] inline float InTheWay(const CameraPoint& eye, float yaw, float distance, const CameraPoint& body) noexcept
    {
        const float x = body[0] - eye[0], y = body[1] - eye[1];
        const float ahead = x * std::sin(yaw) + y * std::cos(yaw), aside = std::abs(x * std::cos(yaw) - y * std::sin(yaw));
        constexpr float kBody = 35.0f;  // 몸의 절반 너비
        if (!(distance > 0) || ahead < -kBody || ahead > 0.75f * distance) return 0.0f;
        const float edge = std::max(0.0f, aside - kBody) / std::max(kBody, ahead);
        return std::clamp(1.0f - edge / 0.6f, 0.0f, 1.0f);
    }

    // 함께 담고 싶은 몸이 화면 가운데의 캐릭터와 겹치거나 화면 밖으로 나가는 정도(0~1).
    [[nodiscard]] inline float OutOfFrame(const CameraPoint& eye, float yaw, const CameraPoint& body) noexcept
    {
        constexpr float kInner = 0.20f, kOuter = 0.55f, kEdge = 0.80f;  // 앞으로 간 거리에 대한 옆 거리. 16:9 화면의 끝이 0.84쯤이다
        const float x = body[0] - eye[0], y = body[1] - eye[1];
        const float ahead = x * std::sin(yaw) + y * std::cos(yaw), aside = std::abs(x * std::cos(yaw) - y * std::sin(yaw));
        if (!(ahead > 60.0f)) return 1.0f;
        const float at = aside / ahead;
        if (at < kInner) return (kInner - at) / kInner;
        return std::clamp((at - kOuter) / (kEdge - kOuter), 0.0f, 1.0f);
    }

    // 다가선 장면의 한가운데. 벤 적이 있는 쪽으로 조금 옮겨 두 사람이 좌우로 나뉘어 서게 한다.
    inline constexpr float kCloseShift = 35.0f;
    [[nodiscard]] inline CameraPoint BetweenThem(const CameraPoint& player, const CameraPoint& fallen, float yaw) noexcept
    {
        const float right = (fallen[0] - player[0]) * std::cos(yaw) - (fallen[1] - player[1]) * std::sin(yaw);
        const float shift = std::isfinite(right) ? std::clamp(0.30f * right, -kCloseShift, kCloseShift) : 0.0f;
        return { player[0] + shift * std::cos(yaw), player[1] - shift * std::sin(yaw), player[2] };
    }

    // 다가선 장면의 각도. 몸의 앞쪽 옆에서 조금 올려다본다. kCloseTurnMost보다 많이 돌아야 하면 거기까지만 돈다.
    // facing은 캐릭터가 보는 방위각, aside는 정면에서 옆으로 비켜서는 각도다.
    inline constexpr float kCloseTurnMost = 0.85f;
    inline constexpr float kCloseAside = 0.65f;
    [[nodiscard]] inline CameraAim CloseAim(CameraAim from, float facing, float aside) noexcept
    {
        constexpr float kPi = std::numbers::pi_v<float>;
        constexpr float kLow = -0.10f;
        const float turn = std::remainder(facing + kPi + aside - from.yaw, 2 * kPi);
        return { from.yaw + std::clamp(turn, -kCloseTurnMost, kCloseTurnMost), kLow };
    }

    // 온몸과 휘두른 검이 화면에 차는 거리
    [[nodiscard]] inline float CloseDistance(float halfHeight) noexcept { return 250.0f * NarrowBy(halfHeight); }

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
        static constexpr double kInSec = 0.30;
        static constexpr double kLingerSec = 0.35;  // 마지막 자세가 보이게 잠깐 더 머문다
        static constexpr double kOutSec = 0.50;
        static constexpr double kCloseSec = 0.60;   // 넓은 장면에서 다가선 장면까지

        void Start(const CameraPose& live) noexcept
        {
            shown_ = live;
            Enter(Phase::In);
        }

        // 지금 보이는 자리에서 새 자리로 seconds 동안 옮겨 간다. 0이면 영화의 컷처럼 바로 바뀐다.
        void Glide(double seconds) noexcept
        {
            if (phase_ == Phase::Off) return;
            Enter(Phase::In);
            in_ = seconds;
        }

        // 머물지 않고 seconds에 걸쳐 원래 카메라로 돌아간다.
        void Release(double seconds = kOutSec) noexcept
        {
            if (phase_ != Phase::In) return;
            Enter(Phase::Out);
            out_ = seconds;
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
            const double length = out ? out_ : in_;
            const double part = length > 0 ? std::clamp(elapsed_ / length, 0.0, 1.0) : 1.0;
            if (out && part >= 1.0) {
                Drop();
                return std::nullopt;
            }
            shown_ = Blend(from_, out ? live : held_, part * part * (3 - 2 * part));
            return shown_;
        }

        void Drop() noexcept { phase_ = Phase::Off; }

        [[nodiscard]] const CameraPose& Shown() const noexcept { return shown_; }  // 마지막으로 보인 자리
        [[nodiscard]] bool Active() const noexcept { return phase_ != Phase::Off; }
        [[nodiscard]] bool Leaving() const noexcept { return phase_ == Phase::Out; }
        [[nodiscard]] bool Settled() const noexcept { return phase_ == Phase::In && elapsed_ >= in_; }

    private:
        enum class Phase { Off, In, Out };

        void Enter(Phase phase) noexcept
        {
            phase_ = phase;
            from_ = shown_;
            elapsed_ = 0;
            idle_ = 0;
            in_ = kInSec;
            out_ = kOutSec;
        }

        Phase phase_ = Phase::Off;
        CameraPose from_{}, held_{}, shown_{};
        double elapsed_{}, idle_{}, in_{ kInSec }, out_{ kOutSec };
    };
}
