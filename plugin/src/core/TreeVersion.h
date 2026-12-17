#pragma once

#include <cstdint>
#include <string_view>

namespace SkyrimPoE::Core
{
    // 같은 세대 1에서도 0.5의 독립 정점이 1.0에서 다른 의미로 쓰인다.
    // 패키지가 지원하는 버전의 판정은 계속 ContentCheck가 맡는다.
    [[nodiscard]] constexpr bool UsesTreeChoices(
        std::uint32_t generation, std::string_view gameVersion) noexcept
    {
        return generation == 1 && (gameVersion == "1.0-preview" || gameVersion == "1.0.0" || gameVersion == "1.0-dev");
    }
}
