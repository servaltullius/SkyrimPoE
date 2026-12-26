#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

// 큰 타격의 화면 흔들림. 엔진은 새 흔들림으로 앞선 것을 덮어쓰므로, 지금 보이는 것보다 셀 때만 새로 건다.
namespace SkyrimPoE::Core
{
    enum class ShakeKind : std::uint8_t { IceNova, ArcHit, CrossbowShot, HailHit, Aftershock, BannerPlant };

    struct CameraShake
    {
        float strength{};  // 엔진에 넘기는 세기(0~1)
        float seconds{};
    };

    // 길이는 원작의 값이다. 세기는 얼음 폭발을 원작 영상에서 잰 폭에 맞췄다. 원작 영상에서 흔들림이 보이지 않은
    // 연쇄 번개와 석궁은 거듭 터지기도 하므로 훨씬 약하게 했다. 깃발은 땅에 박히는 한 번이라 그 사이로 정했다.
    [[nodiscard]] constexpr CameraShake ShakeOf(ShakeKind kind) noexcept
    {
        switch (kind) {
        case ShakeKind::IceNova: return { 0.7f, 0.10f };
        case ShakeKind::ArcHit: return { 0.2f, 0.10f };
        case ShakeKind::CrossbowShot: return { 0.3f, 0.11f };
        case ShakeKind::HailHit: return { 0.4f, 0.05f };
        case ShakeKind::Aftershock: return { 0.35f, 0.20f };
        case ShakeKind::BannerPlant: return { 0.5f, 0.10f };
        }
        return {};
    }

    // 엔진은 끝나기 0.25초 전부터 흔들림을 줄인다(fCameraShakeFadeTime). 그보다 짧은 흔들림은 줄어든 세기로 시작한다.
    [[nodiscard]] inline float VisibleShake(CameraShake shake) noexcept
    {
        constexpr float kFadeSec = 0.25f;
        return shake.strength * std::clamp(shake.seconds / kFadeSec, 0.0f, 1.0f);
    }

    // 카메라가 이만큼 떨어져 있을 때 엔진이 남기는 세기(fCameraShakeDistMin, DistFadeStart, DistFadeDelta의 기본값).
    [[nodiscard]] inline float ShakeAtDistance(float strength, float distance) noexcept
    {
        if (!(strength > 0.0f) || !(distance >= 0.0f)) return 0.0f;
        const float full = std::max(300.0f, 2000.0f * strength);
        const float fade = 2500.0f * strength;
        return strength * std::clamp(1.0f - (distance - full) / fade, 0.0f, 1.0f);
    }

    // 엔진에 넘길 흔들림. scale은 설정 배율(0이면 끔), playing은 엔진에서 지금 이어지고 있는 흔들림이다.
    [[nodiscard]] inline std::optional<CameraShake> NextShake(ShakeKind kind, double scale, float distance, CameraShake playing) noexcept
    {
        auto shake = ShakeOf(kind);
        shake.strength = static_cast<float>(std::clamp(shake.strength * scale, 0.0, 1.0));
        const float felt = VisibleShake({ ShakeAtDistance(shake.strength, distance), shake.seconds });
        if (!(felt > 0.0f) || felt <= VisibleShake(playing)) return std::nullopt;
        return shake;
    }
}
