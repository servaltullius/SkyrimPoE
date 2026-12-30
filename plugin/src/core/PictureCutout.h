#pragma once

// 검은 바탕과 흰 바탕에 한 번씩 그린 같은 장면에서 물체만 투명 배경 그림으로 오려낸다(결정 571).

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace SkyrimPoE::Core
{
    // 줄 사이 여백이 없는 RGBA 8비트. 색은 알파를 미리 곱한 값이다.
    struct Picture
    {
        std::uint32_t width{ 0 };
        std::uint32_t height{ 0 };
        std::vector<std::uint8_t> rgba;
    };

    // 찍어 둘 장비의 순서: 화면에 보이는 것(shown)부터, 이어서 나머지 가진 것(owned). limit개까지만 고른다.
    // shown은 페이지가 보낸 값이라 owned에 있는 것만 받는다.
    [[nodiscard]] std::vector<std::uint32_t> ChoosePictures(std::span<const std::uint32_t> shown, std::span<const std::uint32_t> owned,
        std::size_t limit);

    // 두 입력은 width×height RGBA이고 줄 간격은 rowPitch 바이트다. 물체가 없는 가장자리는 잘라낸다.
    // 보이는 것이 없거나 티끌만 하면 nullopt.
    [[nodiscard]] std::optional<Picture> CutOutPicture(std::span<const std::uint8_t> overBlack,
        std::span<const std::uint8_t> overWhite, std::uint32_t width, std::uint32_t height, std::uint32_t rowPitch);

    // 어두운 물체가 어두운 화면에 묻히지 않게 색조를 지키며 밝힌다. 밝은 물체는 그대로 둔다.
    void LightenPicture(Picture& picture);

    // 긴 변이 maxSide가 되게 줄인다(면적 평균). 이미 작으면 그대로 돌려준다.
    [[nodiscard]] Picture ShrinkPicture(const Picture& source, std::uint32_t maxSide);
}
