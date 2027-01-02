#pragma once

#include "core/BuffShow.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

// 폭발이 끝난 자리에 잠깐 남는 눈, 불씨, 연기, 바닥 자국과 시체에서 번지는 독 줄기. 피해와 무관한 연출이다.
namespace SkyrimPoE::Core
{
    enum class LingerKind : std::uint8_t { Ice, Fire, Fireball, Frost, Slam, Storm, HeraldIce, HeraldAsh, Plague, FrostCrust, IceRubble };

    // 모델이 다 사라질 때까지의 시간. 모델과 같아야 한다(tools/vfx/build_vfx_nifs.py --check).
    inline constexpr float kIceAfterSec = 4.0f;
    inline constexpr float kFireSmokeSec = 2.6f;
    inline constexpr float kFireEmbersSec = 3.9f;
    inline constexpr float kFrostAfterSec = 2.5f;
    inline constexpr float kSlamAfterSec = 3.9f;
    inline constexpr float kStormScarSec = 6.0f;
    inline constexpr float kHeraldIceSec = 2.5f;
    inline constexpr float kHeraldAshSec = 2.7f;
    inline constexpr float kPlagueStreamSec = 0.7f;
    inline constexpr float kPlagueSplashSec = 1.4f;

    struct LingerTiming
    {
        double totalSec{};  // 다 사라질 때까지
        double clearSec{};  // 뚜렷하게 보이는 동안. 이 안에 같은 자리에서 또 터지면 겹쳐 그리지 않는다
    };

    [[nodiscard]] constexpr LingerTiming TimingOf(LingerKind kind) noexcept
    {
        switch (kind) {
        case LingerKind::Ice: return { kIceAfterSec, 1.9 };
        case LingerKind::Fire: return { kFireEmbersSec, 1.3 };
        // 화염구의 연기는 폭발의 뒷부분이라 쏠 때마다(1.2초) 나와야 한다. 한 번에 쏜 여러 발만 하나로 친다.
        case LingerKind::Fireball: return { kFireEmbersSec, 0.4 };
        case LingerKind::Frost: return { kFrostAfterSec, 1.2 };
        case LingerKind::Slam: return { kSlamAfterSec, 1.4 };
        case LingerKind::Storm: return { kStormScarSec, 1.6 };  // 달아오른 빛이 식을 때까지. 그 뒤의 번개는 자국을 새로 달군다
        case LingerKind::HeraldIce: return { kHeraldIceSec, 1.2 };
        case LingerKind::HeraldAsh: return { kHeraldAshSec, 1.2 };
        case LingerKind::Plague: return { kPlagueSplashSec, 0.5 };
        case LingerKind::FrostCrust: return { kFrostCrustSec, 0.4 };  // 한 적에게 몰아 맞는 화살침은 바닥을 한 번만 얼린다
        case LingerKind::IceRubble: return { kIceRubbleSec, 0.4 };
        }
        return {};
    }

    // 폭발 뒤에 여운이 남는 주문. 세대 0 젬은 접두어가 없다.
    [[nodiscard]] constexpr std::optional<LingerKind> LingerOf(std::string_view gemId) noexcept
    {
        if (gemId == "gem.IceNova" || gemId == "IceNova") return LingerKind::Ice;
        if (gemId == "gem.Fireball") return LingerKind::Fireball;
        if (gemId == "Fireball") return LingerKind::Fire;
        if (gemId == "gem.FrostBolt") return LingerKind::Frost;
        return std::nullopt;
    }

    // 화면에 남아 있는 여운. 빠르게 연달아 쓰거나 여러 발이 한곳에서 터져도 밝기와 그리는 양이 쌓이지 않게 한다.
    class LingerField
    {
    public:
        static constexpr std::size_t kMaxAlive = 16;
        static constexpr std::size_t kMaxOfKind = 8;  // 오래 남는 자국이 다른 여운의 자리를 다 차지하지 않게 한다

        // 여기에 여운을 새로 그려도 되는지. 되면 그린 것으로 센다.
        [[nodiscard]] bool Admit(LingerKind kind, double x, double y, double z, double radius)
        {
            if (!(radius > 0.0) || !std::isfinite(x + y + z + radius)) return false;
            const double clear = TimingOf(kind).clearSec;
            std::size_t same = 0;
            for (const auto& left : alive_) {
                same += left.kind == kind;
                const double reach = left.radius * 0.5;
                // 훨씬 넓은 폭발은 앞의 좁은 여운에 가려지지 않으므로 그린다.
                if (left.kind == kind && left.ageSec < clear && radius < left.radius * 1.3 && std::hypot(x - left.x, y - left.y) < reach &&
                    std::abs(z - left.z) < left.radius)
                    return false;
            }
            if (same >= kMaxOfKind || alive_.size() >= kMaxAlive) return false;
            alive_.push_back({ kind, x, y, z, radius, 0.0 });
            return true;
        }

        void Advance(double seconds)
        {
            for (auto& left : alive_) left.ageSec += seconds;
            std::erase_if(alive_, [](const Left& left) { return left.ageSec >= TimingOf(left.kind).totalSec; });
        }

        void Clear() noexcept { alive_.clear(); }
        [[nodiscard]] std::size_t Alive() const noexcept { return alive_.size(); }

    private:
        struct Left
        {
            LingerKind kind{};
            double x{}, y{}, z{}, radius{}, ageSec{};
        };
        std::vector<Left> alive_;
    };

    struct FloorNormal
    {
        double x{}, y{}, z{ 1.0 };
    };

    // 가운데와 네 방향으로 step만큼 떨어진 바닥 높이로 구한 바닥의 기울기. 높이를 모르면 NaN을 준다.
    // 넓은 바닥 자국을 수평으로 두면 비탈에서 반은 묻히고 반은 뜬다.
    [[nodiscard]] inline FloorNormal FloorNormalOf(double center, double east, double west, double north, double south, double step) noexcept
    {
        const auto slope = [&](double ahead, double behind) {
            // 턱이나 계단처럼 꺾인 곳은 비탈이 아니다.
            const bool even = std::abs(ahead + behind - 2.0 * center) <= step * 0.4;  // NaN이면 거짓
            return even ? (ahead - behind) / (2.0 * step) : 0.0;
        };
        double sx = slope(east, west), sy = slope(north, south);
        constexpr double kSteepest = 0.84;  // 약 40도. 이보다 가파른 값은 벽이나 바위 옆면이다
        if (const double steep = std::hypot(sx, sy); steep > kSteepest) {
            sx *= kSteepest / steep;
            sy *= kSteepest / steep;
        }
        const double length = std::sqrt(sx * sx + sy * sy + 1.0);
        return { -sx / length, -sy / length, 1.0 / length };
    }

    // 모델의 +Y가 수평 방향 (x, y)를, +Z가 up을 향하는 회전. [행][열]이고 열은 모델의 X, Y, Z축이다. (x, y)는 단위 길이여야 한다.
    [[nodiscard]] inline std::array<std::array<float, 3>, 3> ModelFacing(double x, double y, const FloorNormal& up) noexcept
    {
        const double into = x * up.x + y * up.y;
        double fx = x - up.x * into, fy = y - up.y * into, fz = -up.z * into;
        const double length = std::sqrt(fx * fx + fy * fy + fz * fz);
        fx /= length, fy /= length, fz /= length;
        const auto f = [](double value) { return static_cast<float>(value); };
        return { { { f(fy * up.z - fz * up.y), f(fx), f(up.x) },
            { f(fz * up.x - fx * up.z), f(fy), f(up.y) },
            { f(fx * up.y - fy * up.x), f(fz), f(up.z) } } };
    }

    // 한 점에서 다른 점으로 뻗는 모델을 놓는 법. ModelFacing(x, y, up)의 +Y가 그 점을 향한다.
    struct Reach
    {
        double x{}, y{};
        FloorNormal up;
        double length{};
    };

    // (dx, dy, dz)만큼 떨어진 점을 향하는 자세. 바로 위나 아래라 수평 방향이 없으면 NaN 대신 값을 주지 않는다.
    [[nodiscard]] inline std::optional<Reach> ReachTo(double dx, double dy, double dz) noexcept
    {
        const double flat = std::hypot(dx, dy), length = std::hypot(flat, dz);
        if (!std::isfinite(length) || flat < 1.0) return std::nullopt;
        const double x = dx / flat, y = dy / flat, rise = dz / length;
        return Reach{ x, y, { -x * rise, -y * rise, flat / length }, length };
    }

    // 모델의 +Y를 (dx, dy, dz)로 눕히고 그 축으로 roll만큼 돌린 회전. ModelFacing과 달리 똑바로 위아래로도 뻗는다. 길이가 없으면 값을 주지 않는다.
    [[nodiscard]] inline std::optional<std::array<std::array<float, 3>, 3>> ModelAlong(double dx, double dy, double dz, double roll) noexcept
    {
        const double flat = std::hypot(dx, dy), length = std::hypot(flat, dz);
        if (!(length > 1e-3) || !std::isfinite(length + roll)) return std::nullopt;
        const std::array along{ dx / length, dy / length, dz / length };
        // 뻗는 축에 수직인 두 방향. 앞의 것은 늘 수평이다.
        const std::array side = flat > 1e-6 * length ? std::array{ dy / flat, -dx / flat, 0.0 } : std::array{ 1.0, 0.0, 0.0 };
        const std::array over{ side[1] * along[2] - side[2] * along[1], side[2] * along[0] - side[0] * along[2], side[0] * along[1] - side[1] * along[0] };
        const double c = std::cos(roll), s = std::sin(roll);
        std::array<std::array<float, 3>, 3> out{};
        for (std::size_t row = 0; row < 3; ++row)
            out[row] = { static_cast<float>(side[row] * c - over[row] * s), static_cast<float>(along[row]), static_cast<float>(over[row] * c + side[row] * s) };
        return out;
    }
}
