#pragma once

#include <optional>

namespace SkyrimPoE::Core
{
    struct ReachPoint
    {
        double x = 0.0, y = 0.0, z = 0.0;
    };
    struct ReachSegment
    {
        ReachPoint inner, outer;
    };
    // 발밑에서 위로 선 원기둥. 액터의 몸을 이것으로 본다.
    struct ReachBody
    {
        ReachPoint feet;
        double radius = 0.0;
        double height = 0.0;
    };

    // at에서 direction(길이 1)으로 distance만큼 간 곳.
    [[nodiscard]] constexpr ReachPoint Along(const ReachPoint& at, const ReachPoint& direction, double distance) noexcept
    {
        return { at.x + direction.x * distance, at.y + direction.y * distance, at.z + direction.z * distance };
    }
    // 두께가 margin인 무기가 닿는 범위까지 넓힌 몸. 무기는 두께 없는 선분으로 두고 이것과 견준다.
    [[nodiscard]] constexpr ReachBody Widened(const ReachBody& body, double margin) noexcept
    {
        return { { body.feet.x, body.feet.y, body.feet.z - margin }, body.radius + margin, body.height + margin * 2.0 };
    }
    [[nodiscard]] double Distance(const ReachPoint& a, const ReachPoint& b) noexcept;
    // 선분이 몸에 가장 가까이 지나는 곳. inner에서 outer까지를 0~1로 본 값이고, 닿지 않으면 비어 있다.
    [[nodiscard]] std::optional<double> SegmentContact(const ReachSegment& segment, const ReachBody& body) noexcept;
    // 무기 끝에서 늘어난 구간이 지난 갱신과 이번 갱신 사이에 쓸고 간 자리에 몸이 닿는지 본다.
    [[nodiscard]] bool SweptReachHits(const ReachSegment& before, const ReachSegment& now, const ReachBody& body) noexcept;
}
