#include "test_harness.h"

#include "core/SkillMotion.h"

#include <algorithm>
#include <cmath>
#include <limits>

using namespace SkyrimPoE::Core;

namespace
{
    constexpr double kFrame = 1.0 / 60.0;
}

POE_TEST("A skill motion runs its whole clip once whatever the length and then lets go")
{
    for (const double seconds : { 0.35, 0.7, 1.4 }) {
        MotionClock clock;
        clock.Start(SkillMotion::Rend, seconds);
        POE_CHECK(clock.Motion() == SkillMotion::Rend && clock.Phase() == 0.0f);
        float last = 0.0f;
        double elapsed = 0.0;
        while (clock.Motion() != SkillMotion::None && elapsed < 5.0) {
            POE_CHECK(clock.Phase() >= last && clock.Phase() < 1.0f);
            last = clock.Phase();
            clock.Advance(kFrame);
            elapsed += kFrame;
        }
        POE_CHECK(elapsed <= seconds + kFrame);
        POE_CHECK(last > 0.45f);
        POE_CHECK(clock.Phase() == 0.0f);
    }
}

POE_TEST("Each cut of a flurry starts where the one before it ended")
{
    MotionClock clock;
    for (int cut = 0; cut < 9; ++cut) {
        clock.Strike(0.2);
        POE_CHECK(clock.Motion() == SkillMotion::Flurry);
        POE_CHECK(std::abs(clock.Phase() - 0.25f * static_cast<float>(cut % 4)) < 1e-4f);
        clock.Advance(0.1);
        POE_CHECK(std::abs(clock.Phase() - (0.25f * static_cast<float>(cut % 4) + 0.125f)) < 1e-3f);
        clock.Advance(0.1);
    }
    // A late cut finds the last pose still held. Later than that the flurry is over and starts afresh.
    clock.Advance(MotionClock::kFlurryHold * 0.5);
    POE_CHECK(clock.Motion() == SkillMotion::Flurry);
    clock.Advance(MotionClock::kFlurryHold);
    POE_CHECK(clock.Motion() == SkillMotion::None);
    clock.Strike(0.2);
    POE_CHECK(clock.Phase() == 0.0f);
}

POE_TEST("A flurry that follows another motion begins with its first cut")
{
    MotionClock clock;
    clock.Start(SkillMotion::Raise, 1.0);
    clock.Advance(0.3);
    clock.Strike(0.25);
    POE_CHECK(clock.Motion() == SkillMotion::Flurry && clock.Phase() == 0.0f);
}

POE_TEST("A blow that lands at once starts with the weapon already raised")
{
    MotionClock clock;
    clock.Start(SkillMotion::Slam, 0.6, kSlamRaised);
    POE_CHECK(std::abs(clock.Phase() - static_cast<float>(kSlamRaised)) < 1e-4f);
    // The weapon reaches the ground within a fifth of a second and the clip still runs on to its end.
    double elapsed = 0.0;
    while (clock.Phase() < kSlamImpact && elapsed < 1.0) {
        clock.Advance(kFrame);
        elapsed += kFrame;
    }
    POE_CHECK(clock.Motion() == SkillMotion::Slam && elapsed < 0.2);
    for (const double bad : { -0.1, 1.0, std::numeric_limits<double>::quiet_NaN() }) {
        clock.Start(SkillMotion::Slam, 0.6, bad);
        POE_CHECK(clock.Motion() == SkillMotion::None);
    }
}

POE_TEST("Stabs and cuts each run through their own four parts")
{
    MotionClock clock;
    clock.Strike(0.2);
    clock.Strike(0.2);
    clock.Strike(0.2, SkillMotion::Stabs);
    POE_CHECK(clock.Motion() == SkillMotion::Stabs && clock.Phase() == 0.0f);
    clock.Strike(0.2, SkillMotion::Stabs);
    POE_CHECK(clock.Motion() == SkillMotion::Stabs && std::abs(clock.Phase() - 0.25f) < 1e-4f);
    clock.Strike(0.2, SkillMotion::None);
    POE_CHECK(clock.Motion() == SkillMotion::Stabs);
}

POE_TEST("A turning motion goes round once inside its window and never back")
{
    for (const auto motion : { SkillMotion::Leap, SkillMotion::Twirl, SkillMotion::Twin }) {
        const auto window = TurnOf(motion);
        POE_CHECK(window.from >= 0.0 && window.from < window.to && window.to < 1.0);
        double last = 0.0;
        for (double phase = 0.0; phase <= 1.0; phase += 0.01) {
            const double share = window.Share(phase);
            POE_CHECK(share >= last && share <= 1.0);
            last = share;
        }
        POE_CHECK(window.Share(window.from) == 0.0 && window.Share(window.to) == 1.0);
    }
    // The leap has finished its turn before the weapon lands. Any other motion does not turn at all.
    POE_CHECK(TurnOf(SkillMotion::Leap).to < kLeapImpact);
    POE_CHECK(TurnOf(SkillMotion::Smash).Share(0.9) == 0.0);
}

POE_TEST("Bad lengths leave the body alone")
{
    MotionClock clock;
    for (const double bad : { 0.0, -1.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN() }) {
        clock.Start(SkillMotion::Leap, bad);
        POE_CHECK(clock.Motion() == SkillMotion::None);
        clock.Strike(bad);
        POE_CHECK(clock.Motion() == SkillMotion::None);
    }
}

POE_TEST("A leap leaves the floor and comes back to it")
{
    POE_CHECK(HopHeight(0.0, 80.0f) == 0.0f && std::abs(HopHeight(1.0, 80.0f)) < 1e-4f && std::abs(HopHeight(3.0, 80.0f)) < 1e-4f);
    POE_CHECK(std::abs(HopHeight(0.5, 80.0f) - 80.0f) < 1e-3f);
    POE_CHECK(LeapPeak(0.0f) >= 45.0f && LeapPeak(300.0f) > LeapPeak(100.0f) && LeapPeak(5000.0f) <= 115.0f);
    static_assert(kLeapTakeoff < kLeapImpact && kLeapImpact < 1.0);
    for (const bool burst : { false, true }) {
        double last = 0.0;
        for (double t = 0.0; t <= 1.2; t += 0.05) {
            const double share = GlideShare(t, burst);
            POE_CHECK(share >= last && share <= 1.0);
            last = share;
        }
        POE_CHECK(last == 1.0);
    }
    POE_CHECK(GlideShare(0.3, true) > GlideShare(0.3, false));
}
