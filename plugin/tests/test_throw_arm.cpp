#include "test_harness.h"

#include "core/CastClock.h"
#include "core/ThrowArm.h"

#include <cmath>
#include <vector>

using namespace SkyrimPoE::Core;

namespace
{
    constexpr double kFrame = 1.0 / 60.0;

    struct Throw
    {
        double raise{ -1.0 }, draw{ -1.0 }, release{ -1.0 }, shot{ -1.0 };
        bool fromRest{};
    };

    // 60Hz로 누르고 있는 손. from에 누르고 to에 놓는다. 놓아도 시작한 준비는 끝까지 간다.
    std::vector<Throw> Hold(ThrowArm& arm, CastClock& clock, const CastTiming& timing, double from, double to, double until,
        double releaseBefore = ThrowArm::kReleaseBefore)
    {
        std::vector<Throw> out(1);
        for (double now = from; now < until; now += kFrame) {
            const bool held = now < to;
            if (held) (void)clock.Begin(now, timing);
            if (!held && !clock.Winding()) {
                arm.Drop();
                continue;
            }
            const auto s = arm.Follow(now, clock.NextShot(now, timing.windup), clock.Serial(), clock.Winding(), releaseBefore);
            // 그래프는 한 번에 온 신호 가운데 첫 번째만 받는다.
            POE_CHECK(static_cast<int>(s.raise) + static_cast<int>(s.draw) + static_cast<int>(s.release) <= 1);
            if (s.raise) {
                out.back().raise = now;
                out.back().fromRest = s.fromRest;
            }
            if (s.draw) out.back().draw = now;
            if (s.release) out.back().release = now;
            if (clock.Due(now)) {
                out.back().shot = now;
                clock.Released();
                out.emplace_back();
            }
        }
        out.pop_back();
        return out;
    }
}

POE_TEST("Every throw leads its shot, the first one too")
{
    ThrowArm arm;
    CastClock clock;
    const auto throws = Hold(arm, clock, CastTimingFor("gem.Fireball", 1.2, 1.0), 1.0, 5.5, 7.0);
    POE_CHECK(throws.size() == 4);
    POE_CHECK(std::abs(throws[0].raise - 1.0) < 1e-9);
    for (const auto& t : throws) {
        POE_CHECK(t.raise < t.draw && t.draw < t.release && t.release < t.shot);
        // 팔이 다 뻗는 0.2초 안팎에 발사가 온다.
        POE_CHECK(t.shot - t.release > 0.14 && t.shot - t.release < 0.19);
    }
}

POE_TEST("A long wind-up keeps the hand up from its start")
{
    ThrowArm arm;
    CastClock clock;
    const auto throws = Hold(arm, clock, CastTimingFor("gem.Comet", 2.4, 1.0), 0.0, 4.0, 6.0);
    POE_CHECK(throws.size() == 2);
    for (std::size_t i = 0; i < throws.size(); ++i) {
        POE_CHECK(std::abs(throws[i].raise - 2.4 * static_cast<double>(i)) < 2.0 * kFrame);
        POE_CHECK(throws[i].draw - throws[i].raise > 1.3);
        POE_CHECK(throws[i].shot - throws[i].release > 0.14 && throws[i].shot - throws[i].release < 0.19);
    }
}

POE_TEST("Fast casting still throws once per shot")
{
    for (const double interval : { 0.5, 0.35 }) {
        ThrowArm arm;
        CastClock clock;
        const auto throws = Hold(arm, clock, { interval * 0.5, interval }, 0.0, 6.0, 6.2);
        POE_CHECK(throws.size() >= 12);
        for (const auto& t : throws) POE_CHECK(t.raise >= 0.0 && t.draw > t.raise && t.release > t.draw && t.shot >= t.release);
    }
}

POE_TEST("Very fast casting throws as often as an arm can")
{
    // 팔을 뻗은 채 머무는 시간보다 자주 쏘면 던지는 동작이 발사를 몇 번 거른다.
    ThrowArm arm;
    CastClock clock;
    const auto throws = Hold(arm, clock, { 0.06, 0.12 }, 0.0, 6.0, 6.0);
    double last = -1.0;
    int count = 0;
    for (const auto& t : throws) {
        if (t.release < 0.0) continue;
        if (last >= 0.0) POE_CHECK(t.release - last >= ThrowArm::kHoldSec - 1e-9);
        last = t.release;
        ++count;
    }
    POE_CHECK(count >= 12 && count <= 20);
}

POE_TEST("A tap throws once and letting go between shots throws nothing")
{
    ThrowArm arm;
    CastClock clock;
    const auto timing = CastTimingFor("gem.Fireball", 1.2, 1.0);
    const auto tap = Hold(arm, clock, timing, 0.0, 0.05, 1.0);
    POE_CHECK(tap.size() == 1 && tap[0].release > 0.0);
    // 앞의 시전이 끝나기 전에 다시 눌렀다 놓으면 아무것도 나가지 않는다.
    ThrowArm again = arm;
    bool signalled = false;
    for (double now = 1.0; now < 1.15; now += kFrame) {
        (void)clock.Begin(now, timing);
        const auto s = again.Follow(now, clock.NextShot(now, timing.windup), clock.Serial(), clock.Winding());
        signalled |= s.draw || s.release;
    }
    again.Drop();
    POE_CHECK(!signalled && !clock.Winding());
}

POE_TEST("An arm that is still out goes on into the next throw")
{
    // 뻗은 팔에 쥐던 자세를 푸는 신호를 보내면 팔이 한 장 만에 허리로 뛴다.
    for (const double interval : { 1.2, 0.9, 0.5 }) {
        ThrowArm arm;
        CastClock clock;
        const auto throws = Hold(arm, clock, { interval * 0.5, interval }, 0.0, 5.0, 5.0);
        POE_CHECK(throws.size() > 3);
        POE_CHECK(throws[0].fromRest);
        for (std::size_t i = 1; i < throws.size(); ++i) {
            POE_CHECK(throws[i].fromRest == (throws[i].raise - throws[i - 1].release >= ThrowArm::kThrowSec));
        }
        POE_CHECK(!throws[1].fromRest);
    }
}

POE_TEST("Letting go during the wind-up raises the arm again")
{
    ThrowArm arm;
    CastClock clock;
    const CastTiming timing{ 0.6, 1.2 };
    POE_CHECK(clock.Begin(0.0, timing));
    const auto follow = [&](double now) { return arm.Follow(now, clock.NextShot(now, timing.windup), clock.Serial(), clock.Winding()); };
    POE_CHECK(follow(0.0).raise);
    arm.LetGo();
    const auto again = follow(0.12);
    POE_CHECK(again.raise && again.fromRest && !again.release);
    POE_CHECK(follow(0.20).draw);
    POE_CHECK(follow(0.44).release);
    // 이미 내지른 팔은 그대로 둔다.
    arm.LetGo();
    const auto after = follow(0.5);
    POE_CHECK(!after.raise && !after.draw && !after.release);
}

POE_TEST("A hand that stops being able to cast starts its next throw over")
{
    ThrowArm arm;
    CastClock clock;
    const CastTiming timing{ 0.6, 1.2 };
    POE_CHECK(clock.Begin(0.0, timing));
    POE_CHECK(arm.Follow(0.0, clock.NextShot(0.0, 0.6), clock.Serial(), true).raise);
    clock.Refused(0.3);
    arm.Drop();
    POE_CHECK(clock.Begin(0.6, timing));
    const auto s = arm.Follow(0.6, clock.NextShot(0.6, 0.6), clock.Serial(), true);
    POE_CHECK(s.raise && s.fromRest && !s.release);
}

POE_TEST("The body follows the throwing hand until its throw ends")
{
    ThrowArm arm;
    POE_CHECK(!arm.Moving(0.0));
    CastClock clock;
    const auto timing = CastTimingFor("gem.Fireball", 1.2, 1.0);
    const auto throws = Hold(arm, clock, timing, 1.0, 1.1, 1.0 + timing.windup + 0.1);
    POE_CHECK(throws.size() == 1);
    // 놓은 뒤에도 내지른 동작이 끝날 때까지는 그 손을 따른다.
    POE_CHECK(arm.Moving(throws[0].release + ThrowArm::kThrowSec - 0.01));
    POE_CHECK(!arm.Moving(throws[0].release + ThrowArm::kThrowSec + 0.01));
    (void)arm.Follow(10.0, 11.0, 99, true);
    POE_CHECK(arm.Moving(10.0));
    arm.Drop();
    POE_CHECK(!arm.Moving(10.0));
}

POE_TEST("The first-person hand sets off earlier so that it is out when the spell leaves")
{
    constexpr double kLead = ThrowArm::kFirstPersonReleaseBefore;
    ThrowArm arm;
    CastClock clock;
    const auto throws = Hold(arm, clock, CastTimingFor("gem.Fireball", 1.2, 1.0), 0.0, 4.5, 6.0, kLead);
    POE_CHECK(throws.size() == 4);
    for (const auto& t : throws) {
        POE_CHECK(t.raise >= 0.0 && t.raise < t.draw && t.draw < t.release);
        POE_CHECK(t.shot - t.release > kLead - 0.03 && t.shot - t.release < kLead + 0.02);
    }
    // 준비가 더 짧은 주문은 누르자마자 세 신호를 잇달아 보낸다.
    ThrowArm quick;
    CastClock soon;
    const auto taps = Hold(quick, soon, { 0.18, 0.6 }, 0.0, 0.05, 0.6, kLead);
    POE_CHECK(taps.size() == 1 && taps[0].raise == 0.0 && taps[0].draw > 0.0 && taps[0].release > taps[0].draw && taps[0].release < 2.5 * kFrame && taps[0].shot > taps[0].release);
}
