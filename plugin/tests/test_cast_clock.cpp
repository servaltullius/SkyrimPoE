#include "test_harness.h"

#include "core/CastClock.h"
#include "core/GemForms.h"
#include "core/Gen1SpellDelivery.h"

#include <array>
#include <cmath>
#include <vector>

using namespace SkyrimPoE::Core;

namespace
{
    bool Near(double a, double b) { return std::abs(a - b) < 1e-9; }

    struct Press
    {
        double from{};
        double to{};
    };

    // 게임의 순서대로 돌린다. 누르는 순간 준비를 시작하고, 누르고 있으면 때마다 다음 준비를 시작한다.
    std::vector<double> Shots(CastClock& clock, const CastTiming& timing, const std::vector<Press>& presses, double until, double fps = 60.0)
    {
        std::vector<double> out;
        std::size_t pressed = 0;
        for (int frame = 0; frame / fps < until; ++frame) {
            const double now = frame / fps;
            bool held = false;
            for (std::size_t i = 0; i < presses.size(); ++i) {
                if (now < presses[i].from) continue;
                if (i >= pressed) {
                    pressed = i + 1;
                    (void)clock.Begin(now, timing);
                }
                held |= now < presses[i].to;
            }
            if (clock.Due(now)) {
                out.push_back(now);
                clock.Released();
            }
            if (held) (void)clock.Begin(now, timing);
        }
        return out;
    }
}

POE_TEST("Every hand spell knows when its cast releases")
{
    for (const auto& key : GemForms::kKnownContent) {
        if (Gen1DeliveryForContent(key.contentId) == Gen1DeliveryKind::None) continue;
        POE_CHECK(std::ranges::find(kCastReleases, key.contentId, &CastRelease::gemId) != kCastReleases.end());
    }
    for (const auto& release : kCastReleases) {
        POE_CHECK(Gen1DeliveryForContent(release.gemId) != Gen1DeliveryKind::None);
        POE_CHECK(release.share > 0.0 && release.share < 1.0);
    }
}

POE_TEST("Cast timing follows the cast time and the cast speed")
{
    const auto fireball = CastTimingFor("gem.Fireball", 1.2, 1.0);
    POE_CHECK(Near(fireball.windup, 0.6) && Near(fireball.interval, 1.2));
    const auto hasty = CastTimingFor("gem.Fireball", 1.2, 2.0);
    POE_CHECK(Near(hasty.windup, 0.3) && Near(hasty.interval, 0.6));
    // 예전에는 1.5초에서 잘려 혜성이 원작보다 1.6배 자주 나갔다.
    const auto comet = CastTimingFor("gem.Comet", 2.4, 1.0);
    POE_CHECK(Near(comet.interval, 2.4) && comet.windup > 1.85 && comet.windup < 1.95);
    POE_CHECK(Near(CastTimingFor("gem.Comet", 2.4, 0.5).interval, 4.8));
    POE_CHECK(CastTimingFor("gem.Comet", 2.4, 0.0).interval <= 2.4 / 0.25 + 1e-9);
    POE_CHECK(Near(CastTimingFor("gem.Spark", 0.7, 100.0).interval, 0.12));
    POE_CHECK(CastTimingFor("Fireball", 0.0, 1.0).interval > 0.0);
}

POE_TEST("A held spell shoots after the wind-up and then once per cast time")
{
    for (const double fps : { 30.0, 60.0, 144.0 }) {
        CastClock clock;
        const auto shots = Shots(clock, { 0.6, 1.2 }, { { 1.0, 11.5 } }, 12.0, fps);
        POE_CHECK(shots.size() == 9);
        for (std::size_t i = 0; i < shots.size(); ++i) {
            const double due = 1.0 + 0.6 + 1.2 * static_cast<double>(i);
            POE_CHECK(shots[i] >= due - 1e-6 && shots[i] < due + 1.0 / fps + 1e-6);
        }
    }
}

POE_TEST("Two hands casting at once shoot 1.4 times as often as one, and a hand left alone is quick again (decision 594)")
{
    constexpr double kFrame = 1.0 / 60.0;
    // 두 손이 [누름, 놓음) 동안 시전할 때 손마다 쏜 때
    const auto both = [](const CastTiming& rightTiming, const CastTiming& leftTiming, Press rightPress, Press leftPress, double until) {
        std::array<CastClock, 2> clocks;
        const std::array timings{ rightTiming, leftTiming };
        const std::array presses{ rightPress, leftPress };
        std::array<std::vector<double>, 2> shots;
        for (double now = 0.0; now < until; now += kFrame) {
            for (std::size_t i = 0; i < 2; ++i) {
                if (clocks[i].Due(now)) {
                    shots[i].push_back(now);
                    clocks[i].Released();
                }
                if (now >= presses[i].from && now < presses[i].to) (void)clocks[i].Begin(now, timings[i]);
            }
            ShareCasting(clocks[0], clocks[1], now, kFrame);
        }
        return shots;
    };
    const CastTiming fireball{ 0.6, 1.2 };
    for (const double late : { 0.0, 0.15, 0.7 }) {
        const auto shots = both(fireball, fireball, { 0.0, 120.0 }, { late, 120.0 }, 120.0);
        POE_CHECK_NEAR(static_cast<double>(shots[0].size() + shots[1].size()), 140.0, 2.0);
        POE_CHECK_NEAR(shots[0][5] - shots[0][4], 1.2 / kBothHandsSpeed, 0.03);
    }
    // 한 손씩 차례로 쓰면 늦어지지 않는다.
    const auto turns = both(fireball, fireball, { 0.0, 1.0 }, { 1.25, 2.0 }, 4.0);
    POE_CHECK(turns[0].size() == 1 && turns[1].size() == 1);
    POE_CHECK_NEAR(turns[1][0], 1.25 + 0.6, 0.03);
    // 다른 손을 놓으면 그 손의 시전이 끝난 뒤로 제 빠르기다.
    const auto alone = both(fireball, fireball, { 0.0, 20.0 }, { 0.0, 0.1 }, 20.0);
    POE_CHECK(alone[1].size() == 1);
    POE_CHECK_NEAR(alone[0][4] - alone[0][3], 1.2, 0.03);
    // 두 버튼을 번갈아 두드려도 누르고 있는 것보다 빠르지 않다.
    CastClock right, left;
    int count = 0;
    for (double now = 0.0; now < 120.0; now += kFrame) {
        const bool rightTurn = static_cast<int>(now / 0.1) % 2 == 0;
        for (auto* clock : { &right, &left }) {
            if (clock->Due(now)) {
                ++count;
                clock->Released();
            }
        }
        (void)(rightTurn ? right : left).Begin(now, fireball);
        ShareCasting(right, left, now, kFrame);
    }
    POE_CHECK(count <= 142);
}

POE_TEST("A hand that could not shoot does not slow the other hand")
{
    CastClock right, left;
    double last = 0.0;
    int count = 0;
    for (double now = 0.0; now < 12.0; now += 1.0 / 60.0) {
        if (right.Due(now)) {
            right.Released();
            last = now;
            ++count;
        }
        (void)right.Begin(now, { 0.6, 1.2 });
        if (left.Ready(now)) left.Refused(now);  // 겨눌 것이 없어 0.2초마다 거절된다
        ShareCasting(right, left, now, 1.0 / 60.0);
    }
    POE_CHECK(count == 10);
    POE_CHECK_NEAR(last, 0.6 + 1.2 * 9, 0.03);
}

POE_TEST("Late frames do not slow the casting down")
{
    CastClock clock;
    const auto shots = Shots(clock, { 0.05, 0.12 }, { { 0.0, 12.0 } }, 12.0);
    POE_CHECK(shots.size() == 100);
}

POE_TEST("A tap still shoots once")
{
    CastClock clock;
    const auto shots = Shots(clock, { 0.6, 1.2 }, { { 1.0, 1.05 } }, 5.0);
    POE_CHECK(shots.size() == 1 && shots[0] > 1.59 && shots[0] < 1.63);
}

POE_TEST("Mashing the button is never faster than holding it")
{
    CastClock clock;
    std::vector<Press> mash;
    for (double at = 0.0; at < 12.0; at += 0.1) mash.push_back({ at, at + 0.05 });
    const auto shots = Shots(clock, { 0.6, 1.2 }, mash, 12.0);
    POE_CHECK(shots.size() >= 9 && shots.size() <= 10);
    for (std::size_t i = 1; i < shots.size(); ++i) POE_CHECK(shots[i] - shots[i - 1] > 1.2 - 1.0 / 60.0 - 1e-6);
}

POE_TEST("An interrupted cast does not shoot and may start again at once")
{
    CastClock clock;
    POE_CHECK(clock.Begin(0.0, { 0.6, 1.2 }));
    const auto serial = clock.Serial();
    clock.Cancel(0.4);
    POE_CHECK(!clock.Winding() && !clock.Due(0.7) && clock.Serial() != serial);
    POE_CHECK(clock.Begin(0.5, { 0.6, 1.2 }));
    POE_CHECK(!clock.Due(1.09) && clock.Due(1.11));
    clock.Released();
    // 쉬는 동안의 중단은 기다리는 시간을 지우지 않는다.
    clock.Cancel(1.2);
    POE_CHECK(!clock.Begin(1.3, { 0.6, 1.2 }));
}

POE_TEST("A refused shot waits a moment before the next wind-up")
{
    CastClock clock;
    POE_CHECK(clock.Begin(0.0, { 0.6, 1.2 }));
    clock.Refused(0.6);
    POE_CHECK(!clock.Winding() && !clock.Begin(0.7, { 0.6, 1.2 }));
    POE_CHECK(clock.Begin(0.81, { 0.6, 1.2 }));
}
