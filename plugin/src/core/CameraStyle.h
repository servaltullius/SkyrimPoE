#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace SkyrimPoE::Core
{
    // 연타가 이어지는 동안 카메라를 어떻게 둘지
    enum class CameraStyle : std::uint8_t
    {
        Follow,  // 건드리지 않는다
        Wide,    // 한 자리에서 넓게 비춘다
        Film,    // 넓게 비추며 천천히 돌아 다가가고, 마지막 적을 베면 낮은 각도로 다가선다
        Cuts,    // 넓은 장면과 낮은 옆 장면을 끊어 바꾸고, 마지막 적을 베면 다가선 장면으로 바꾼다
    };

    inline constexpr std::array<std::string_view, 4> kCameraStyleNames{ "follow", "wide", "film", "cuts" };

    [[nodiscard]] constexpr std::string_view NameOf(CameraStyle style) noexcept { return kCameraStyleNames[static_cast<std::size_t>(style)]; }

    [[nodiscard]] constexpr std::optional<CameraStyle> CameraStyleOf(std::string_view name) noexcept
    {
        for (std::size_t i = 0; i < kCameraStyleNames.size(); ++i)
            if (kCameraStyleNames[i] == name) return static_cast<CameraStyle>(i);
        return std::nullopt;
    }
}
