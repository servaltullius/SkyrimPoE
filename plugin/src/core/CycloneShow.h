#pragma once

#include "core/CycloneSpin.h"
#include "core/Linger.h"
#include "core/Types.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <vector>

// 회오리바람의 칼바람과 바람 소리. 피해와 무관한 연출이다.
namespace SkyrimPoE::Core
{
    // 끝날 때 궤적이 사라지는 시간. 모델과 같아야 한다(tools/vfx/build_vfx_nifs.py --check).
    inline constexpr float kCycloneFadeSec = 0.35f;

    enum class CycloneStance : std::uint8_t { OneHand, Dual, Greatsword, Heavy };

    struct BladeTip
    {
        double angle{};   // 몸의 오른쪽에서 반시계 방향으로 잰 칼끝의 방향(라디안)
        double height{};  // 바닥에서 잰 높이. 액터 크기를 곱한다
        double reach{};   // 몸의 축에서 칼끝까지의 거리. 액터 크기를 곱한다
    };

    // 손잡이에서 칼끝까지. 게임 안의 무기를 재지 못했을 때 쓴다.
    [[nodiscard]] constexpr double BladeLength(CycloneStance stance) noexcept
    {
        return stance == CycloneStance::OneHand || stance == CycloneStance::Dual ? 70.0 : 100.0;
    }

    // 무기의 경계 구에서 읽은 길이. center는 손잡이에서 구의 중심까지를 칼의 방향으로 잰 것이다. 단검과 대검은 길이가 세 배까지 다르다.
    // 무기에 붙은 다른 이펙트까지 든 구처럼 칼일 수 없는 값이면 BladeLength를 쓴다.
    [[nodiscard]] constexpr double MeasuredBladeLength(double center, double radius, CycloneStance stance) noexcept
    {
        const double length = center + radius;
        return length >= 20.0 && length <= 130.0 ? length : BladeLength(stance);
    }

    // 몸과 함께 도는 좌표에서 본 칼끝이 어디인지. right는 몸의 오른쪽, forward는 앞, up은 위다.
    [[nodiscard]] inline BladeTip TipAt(double right, double forward, double up) noexcept
    {
        return { std::atan2(forward, right), up, std::hypot(right, forward) };
    }

    // 자세 클립에서 잰 칼끝의 한 주기 평균(prototypes/03-cyclone-clip/gen_cyclone_loop.py가 출력한다). 쌍수는 왼손이 둘째다.
    // 3인칭에서는 게임 안의 칼을 읽고, 몸이 보이지 않는 1인칭과 칼을 찾지 못한 때에만 이 값을 쓴다.
    // 한손 말고는 칼이 몸 둘레를 한 바퀴 더 돌아 평균 방향이 없다. 두 궤적이 겹치지 않게만 둔다.
    [[nodiscard]] inline std::array<BladeTip, 2> BladeTipsOf(CycloneStance stance) noexcept
    {
        constexpr double kDegree = std::numbers::pi / 180.0;
        switch (stance) {
        case CycloneStance::OneHand: return { { { 1.0 * kDegree, 110.0, 116.0 }, {} } };
        case CycloneStance::Dual: return { { { 0.0, 123.0, 69.0 }, { std::numbers::pi, 133.0, 73.0 } } };
        case CycloneStance::Greatsword: return { { { 0.0, 132.0, 109.0 }, {} } };
        case CycloneStance::Heavy: return { { { 0.0, 116.0, 101.0 }, {} } };
        }
        return {};
    }
    [[nodiscard]] constexpr std::size_t BladeCount(CycloneStance stance) noexcept { return stance == CycloneStance::Dual ? 2 : 1; }

    // 1인칭에서는 칼끝 높이의 궤적이 눈앞을 가린다. 허리 아래로 내린다.
    inline constexpr double kFirstPersonTrailHeight = 56.0;

    // 모델의 +X가 칼끝을 향하는 회전(반시계 방향). heading은 액터의 방향으로 북쪽에서 시계 방향이다.
    [[nodiscard]] inline double TrailYaw(double spin, double heading, const BladeTip& tip) noexcept { return spin - heading + tip.angle; }

    // 발밑에서 잰 자리. x는 동쪽, y는 북쪽, z는 위다.
    struct TrailPoint
    {
        double x{}, y{}, z{};
    };
    [[nodiscard]] inline TrailPoint TipPoint(double spin, double heading, const BladeTip& tip, double scale) noexcept
    {
        const double yaw = TrailYaw(spin, heading, tip);
        return { tip.reach * std::cos(yaw) * scale, tip.reach * std::sin(yaw) * scale, tip.height * scale };
    }

    // 궤적 모델을 놓는 원. 모델의 +X가 지금의 칼끝, +Z가 up을 향하고 yaw는 +Y의 수평 방향이다.
    struct TrailRing
    {
        TrailPoint center;
        double radius{};
        double yaw{};
        FloorNormal up;
    };

    // 칼끝이 지나온 길. 칼은 돌면서 머리 위로 넘어가고 몸 가까이 접히므로, 몸을 중심으로 한 수평 원에 궤적을 두면 칼이 지나지 않은 곳에 뜬다.
    // 지금과 조금 전, 더 전의 칼끝 셋을 지나는 원이 그 길에 가장 가깝다(네 자세의 평균 차이 1~4, 수평 원은 6~19).
    class TipPath
    {
    public:
        void Add(const TrailPoint& tip)
        {
            if (!std::isfinite(tip.x) || !std::isfinite(tip.y) || !std::isfinite(tip.z)) return;
            // 프레임이 잦으면 마지막 점만 옮겨, 담는 수가 프레임 수를 따라 늘지 않게 한다.
            if (points_.size() >= 2 && Between(points_[points_.size() - 2], points_.back()) < kSpacing) points_.pop_back();
            points_.push_back(tip);
            if (points_.size() > kMost) points_.erase(points_.begin());
        }

        // 아직 덜 지나왔거나, 길이 원으로 볼 수 없게 꺾였거나, 반시계 방향으로 도는 중이 아니면 비어 있다.
        [[nodiscard]] std::optional<TrailRing> Ring() const
        {
            if (points_.size() < 3) return std::nullopt;
            // 저장한 점만 쓴다. 점 사이를 이어 고르면 느린 프레임에서 원이 안으로 줄어든다.
            const auto now = points_.size() - 1;
            std::size_t older = now;
            double travelled = 0.0;
            while (older > 0 && (travelled < kLookBack || now - older < 2)) {
                travelled += Between(points_[older], points_[older - 1]);
                --older;
            }
            if (travelled < kLookBack) return std::nullopt;
            std::size_t middle = now - 1;
            for (double back = Between(points_[now], points_[middle]); middle - 1 > older; --middle) {
                const double next = back + Between(points_[middle], points_[middle - 1]);
                if (std::abs(next - travelled / 2) >= std::abs(back - travelled / 2)) break;
                back = next;
            }
            return Through(points_[now], points_[middle], points_[older]);
        }
        void Clear() noexcept { points_.clear(); }

    private:
        static constexpr double kLookBack = 185.0;  // 칼끝이 100 떨어져 돌 때 100도쯤
        static constexpr double kSpacing = 5.0;
        static constexpr std::size_t kMost = 96;

        [[nodiscard]] static double Between(const TrailPoint& a, const TrailPoint& b) noexcept { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }

        // a가 지금이고 b, c가 지나온 차례다.
        [[nodiscard]] static std::optional<TrailRing> Through(const TrailPoint& a, const TrailPoint& b, const TrailPoint& c) noexcept
        {
            const auto cross = [](const TrailPoint& l, const TrailPoint& r) {
                return TrailPoint{ l.y * r.z - l.z * r.y, l.z * r.x - l.x * r.z, l.x * r.y - l.y * r.x };
            };
            const auto square = [](const TrailPoint& p) { return p.x * p.x + p.y * p.y + p.z * p.z; };
            const TrailPoint u{ b.x - a.x, b.y - a.y, b.z - a.z }, v{ c.x - a.x, c.y - a.y, c.z - a.z };
            const auto n = cross(v, u);  // 반시계 방향으로 지나왔으면 위를 향한다
            const double area = square(n);
            if (!(area > 1.0)) return std::nullopt;
            const auto p = cross(u, n), q = cross(n, v);
            const auto part = [&](double fromP, double fromQ) { return (fromP * square(v) + fromQ * square(u)) / (2.0 * area); };
            const TrailPoint out{ -part(p.x, q.x), -part(p.y, q.y), -part(p.z, q.z) };  // 원의 가운데에서 칼끝으로
            TrailRing ring{ .center = { a.x - out.x, a.y - out.y, a.z - out.z }, .radius = std::sqrt(square(out)) };
            const double length = std::sqrt(area);
            ring.up = { n.x / length, n.y / length, n.z / length };
            if (!(ring.up.z > 0.6) || !(ring.radius > 25.0) || !(ring.radius < 220.0)) return std::nullopt;
            const auto ahead = cross({ ring.up.x, ring.up.y, ring.up.z }, out);
            // ModelFacing이 up에 수직으로 눕힌 뒤에 ahead가 되는 수평 방향
            const double lift = ahead.z / ring.up.z;
            ring.yaw = std::atan2(ring.up.x * lift - ahead.x, ahead.y - ring.up.y * lift);
            return ring;
        }

        std::vector<TrailPoint> points_;
    };

    // 칼바람에 입힐 원소. 가장 큰 원소 피해가 전체의 5분의 1은 되어야 한다.
    [[nodiscard]] inline std::optional<DamageType> TrailElement(const DamagePacket& hit) noexcept
    {
        std::optional<DamageType> best;
        double most = 0.2 * hit.TotalAverage();
        for (const auto type : { DamageType::Fire, DamageType::Cold, DamageType::Lightning }) {
            const double damage = hit.byType[static_cast<std::size_t>(type)].Average();
            if (damage > 0.0 && damage >= most) {
                most = damage;
                best = type;
            }
        }
        return best;
    }

    // 회전을 따라 언제 궤적을 그리고 언제 휘두르는 소리를 낼지.
    class BladeSweep
    {
    public:
        static constexpr double kTrailFrom = 0.25 * CycloneSpin::kFullTurn;  // 이만큼 돌아야 뒤에 남는 궤적이 있다
        static constexpr double kWhooshFrom = 0.08 * CycloneSpin::kFullTurn;
        static constexpr double kSlowTurnsPerSec = 2.0;  // 이보다 느리면 무거운 소리를 쓴다

        // 이번 갱신에 radians만큼 돌았다. 휘두르는 소리를 낼 때면 참이고 한 바퀴에 한 번이다.
        bool Turn(double radians) noexcept
        {
            if (!(radians > 0.0)) return false;
            const double before = std::floor((turned_ - kWhooshFrom) / CycloneSpin::kFullTurn);
            turned_ += radians;
            return std::floor((turned_ - kWhooshFrom) / CycloneSpin::kFullTurn) > before;
        }
        [[nodiscard]] bool TrailVisible() const noexcept { return turned_ >= kTrailFrom; }
        void Reset() noexcept { turned_ = 0.0; }

    private:
        double turned_ = 0.0;
    };
}
