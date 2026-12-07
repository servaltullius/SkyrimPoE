#pragma once

#include <cmath>
#include <cstdint>
#include <optional>

namespace SkyrimPoE::Core::TooltipProbe
{
    struct RequestId
    {
        std::uint32_t world = 0;
        std::uint32_t menu = 0;
        std::uint32_t page = 0;
        std::uint32_t content = 0;
        std::uint32_t measure = 0;

        bool operator==(const RequestId&) const = default;
    };

    struct PixelRect
    {
        double left, top, right, bottom;
    };

    inline bool Moved(const std::optional<PixelRect>& a, const std::optional<PixelRect>& b)
    {
        if (!a || !b) {
            return a.has_value() != b.has_value();
        }
        return std::abs(a->left - b->left) > 1 || std::abs(a->top - b->top) > 1 ||
            std::abs(a->right - b->right) > 1 || std::abs(a->bottom - b->bottom) > 1;
    }

    inline std::optional<PixelRect> ToBackbuffer(PixelRect rect, double scaleX, double scaleY)
    {
        rect = { rect.left * scaleX, rect.top * scaleY, rect.right * scaleX, rect.bottom * scaleY };
        if (scaleX <= 0 || scaleY <= 0 || !std::isfinite(rect.left) || !std::isfinite(rect.top) ||
            !std::isfinite(rect.right) || !std::isfinite(rect.bottom)) {
            return std::nullopt;
        }
        return rect;
    }
}
