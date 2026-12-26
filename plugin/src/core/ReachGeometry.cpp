#include "core/ReachGeometry.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    namespace
    {
        [[nodiscard]] ReachPoint Lerp(const ReachPoint& a, const ReachPoint& b, double t) noexcept
        {
            return { std::lerp(a.x, b.x, t), std::lerp(a.y, b.y, t), std::lerp(a.z, b.z, t) };
        }
    }

    double Distance(const ReachPoint& a, const ReachPoint& b) noexcept
    {
        return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
    }

    std::optional<double> SegmentContact(const ReachSegment& segment, const ReachBody& body) noexcept
    {
        if (!(body.radius > 0.0) || !(body.height > 0.0)) return std::nullopt;
        // 원기둥 높이 안에 드는 부분만 남긴 뒤, 그 부분에서 축까지의 수평 거리를 잰다.
        const auto& [a, b] = segment;
        const double low = body.feet.z, high = body.feet.z + body.height;
        double t0 = 0.0, t1 = 1.0;
        const double dz = b.z - a.z;
        if (std::abs(dz) < 1e-6) {
            if (a.z < low || a.z > high) return std::nullopt;
        } else {
            const double first = (low - a.z) / dz, second = (high - a.z) / dz;
            t0 = std::max(t0, std::min(first, second));
            t1 = std::min(t1, std::max(first, second));
            if (t0 > t1) return std::nullopt;
        }
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double length = dx * dx + dy * dy;
        const double along = length > 1e-9 ?
            std::clamp(((body.feet.x - a.x) * dx + (body.feet.y - a.y) * dy) / length, t0, t1) : t0;
        // NaN 좌표는 아래 비교에서 닿지 않은 것으로 떨어진다.
        if (!(std::hypot(a.x + dx * along - body.feet.x, a.y + dy * along - body.feet.y) <= body.radius)) return std::nullopt;
        return along;
    }

    bool SweptReachHits(const ReachSegment& before, const ReachSegment& now, const ReachBody& body) noexcept
    {
        if (!(body.radius > 0.0)) return false;
        // 한 갱신에 무기 끝이 움직인 거리보다 촘촘하게 나눠, 빠른 휘두르기가 적을 건너뛰지 않게 한다.
        const double travel = std::max(Distance(before.inner, now.inner), Distance(before.outer, now.outer));
        if (!std::isfinite(travel)) return false;
        const int steps = std::clamp(static_cast<int>(std::ceil(travel / (body.radius * 0.5))), 1, 64);
        for (int i = 0; i <= steps; ++i) {
            const double t = static_cast<double>(i) / steps;
            if (SegmentContact({ Lerp(before.inner, now.inner, t), Lerp(before.outer, now.outer, t) }, body)) return true;
        }
        return false;
    }
}
