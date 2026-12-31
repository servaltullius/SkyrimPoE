#include "test_harness.h"

#include "core/SkillMotion.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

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
        POE_CHECK(last > MotionClock::kShown - kFrame / seconds - 0.01);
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
    // A slow cut swings at its own speed and waits in its last pose for the next one.
    clock.Strike(1.5);
    clock.Advance(MotionClock::kCutMost);
    POE_CHECK(std::abs(clock.Phase() - 0.5f) < 1e-3f);
    clock.Advance(0.9);
    POE_CHECK(clock.Motion() == SkillMotion::Flurry && std::abs(clock.Phase() - 0.5f) < 1e-3f);
    clock.Strike(0.2);
    clock.Advance(0.2);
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
    clock.Start(SkillMotion::Raise, 0.4, kRaiseRising);
    POE_CHECK(std::abs(clock.Phase() - static_cast<float>(kRaiseRising)) < 1e-4f);
    // The rest of the clip runs over the given time.
    clock.Advance(0.2);
    POE_CHECK(clock.Motion() == SkillMotion::Raise && std::abs(clock.Phase() - static_cast<float>(0.5 + 0.5 * kRaiseRising)) < 1e-3f);
    for (const double bad : { -0.1, 1.0, std::numeric_limits<double>::quiet_NaN() }) {
        clock.Start(SkillMotion::Drum, 0.6, bad);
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

POE_TEST("Eviscerate shows one whole stance for each cut and never the frames that mix two")
{
    MotionClock clock;
    for (int cut = 0; cut < 9; ++cut) {
        const float first = 0.25f * static_cast<float>(cut % 4);
        clock.Strike(0.11, SkillMotion::Evis, cut % 4);
        // One frame of the clip is 1/72. The first and the last frame of each quarter are blends.
        for (double t = 0.0; t < 0.25; t += 1.0 / 60) {
            POE_CHECK(clock.Motion() == SkillMotion::Evis);
            POE_CHECK(clock.Phase() >= first + 1.0f / 72 - 1e-4f && clock.Phase() <= first + 17.0f / 72 + 1e-4f);
            clock.Advance(1.0 / 60);
        }
    }
}

POE_TEST("A combo of a set length always opens with its first stab and lets go after its last")
{
    MotionClock clock;
    for (int use = 0; use < 2; ++use)
        for (int step = 0; step < 3; ++step) {
            clock.Strike(0.3, SkillMotion::Stabs, step, step == 2);
            POE_CHECK(clock.Motion() == SkillMotion::Stabs && std::abs(clock.Phase() - 0.25f * static_cast<float>(step)) < 1e-4f);
            clock.Advance(0.2);
        }
    // The last stab does not wait in the guard of a fourth that never comes.
    clock.Strike(0.3, SkillMotion::Stabs, 2, true);
    clock.Advance(0.3 * MotionClock::kCutShown + 0.001);
    POE_CHECK(clock.Motion() == SkillMotion::None);
    static_assert(kCutContact < MotionClock::kCutShown);
}

POE_TEST("A turning motion goes round once inside its window and never back")
{
    const auto window = TurnOf(SkillMotion::Twirl);
    POE_CHECK(window.from >= 0.0 && window.from < window.to && window.to < 1.0);
    double last = 0.0;
    for (double phase = 0.0; phase <= 1.0; phase += 0.01) {
        const double share = window.Share(phase);
        POE_CHECK(share >= last && share <= 1.0);
        last = share;
    }
    POE_CHECK(window.Share(window.from) == 0.0 && window.Share(window.to) == 1.0);
    POE_CHECK(window.to < MotionClock::kShown);  // letting go earlier would snap the turn back
    // Sunder steps round by itself inside its clip. Spinning that body as well would take it round twice.
    for (const auto motion : { SkillMotion::Leap, SkillMotion::Smash, SkillMotion::Twin, SkillMotion::Sunder })
        POE_CHECK(TurnOf(motion).Share(0.9) == 0.0);
}

POE_TEST("The damage waits for the blade (decision 581)")
{
    // The pose needs a moment to show, then the clip runs up to the cut.
    POE_CHECK_NEAR(ContactSec(0.6, kTwinContact), kPoseSec + 0.6 * kTwinContact, 1e-9);
    static_assert(kTwinContact < kTwinSecond && kTwinSecond < MotionClock::kShown);
    // The dash springs from a crouch and cuts where it ends. The shield rings before the arm is let go.
    static_assert(0.0 < kRendLunge && kRendLunge < kRendContact && kRendContact < MotionClock::kShown);
    static_assert(kDrumContact < MotionClock::kShown && kCryDrawn < kCryContact && kSunderContact < kLeapImpact);
    POE_CHECK_NEAR(ContactSec(0.6, kRaiseContact, kRaiseRising), kPoseSec + 0.6 * (kRaiseContact - kRaiseRising) / (1.0 - kRaiseRising), 1e-9);
    // One strike of a combo lands before the next one starts.
    for (const double interval : { 0.08, 0.2, 0.4, 1.2 }) POE_CHECK(ContactSec(MotionClock::CutSec(interval), kCutContact) < interval + 0.01);
    POE_CHECK(ContactSec(0.0, kCutContact) == 0.0 && ContactSec(std::numeric_limits<double>::quiet_NaN(), kCutContact) == 0.0);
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
    static_assert(kLeapTakeoff < kLeapLand && kLeapLand < kLeapImpact && kLeapImpact < 1.0);
    for (const auto pace : { Pace::Even, Pace::Burst, Pace::Surge }) {
        double last = 0.0;
        for (double t = 0.0; t <= 1.2; t += 0.05) {
            const double share = GlideShare(t, pace);
            POE_CHECK(share >= last && share <= 1.0);
            last = share;
        }
        POE_CHECK(last == 1.0);
    }
    POE_CHECK(GlideShare(0.3, Pace::Burst) > GlideShare(0.3, Pace::Even));
    // 발로 딛고 가는 질주는 천천히 떠나 한가운데서 가장 빠르고 천천히 멎는다.
    POE_CHECK(GlideShare(0.1, Pace::Surge) < 0.05 && GlideShare(0.9, Pace::Surge) > 0.95 && std::abs(GlideShare(0.5, Pace::Surge) - 0.5) < 1e-9);
}

POE_TEST("The blood flies when the blade passes in front of the body, whatever the clip or the frame rate (decision 581)")
{
    // 클립에서 잰 날끝의 방위(도). 0.03초 간격이고 몸 앞이 0, 오른쪽이 양수다.
    const std::array<std::array<float, 16>, 3> kClips{ {
        { 178, -179, -177, -175, -168, -161, -153, -138, -107, -74, -34, 8, 55, 104, 146, 177 },
        { 153, 158, 170, -176, -164, -151, -136, -117, -94, -75, -61, -50, -36, 7, 99, 161 },
        { 177, -177, -172, -166, -161, -157, -152, -147, -141, -130, -98, -45, 16, 57, 98, 130 } } };
    const std::array<std::size_t, 3> kFront{ 11, 13, 12 };
    for (std::size_t clip = 0; clip < kClips.size(); ++clip) {
        for (const std::size_t stride : { 1u, 2u }) {
            BladePassing blade;
            std::size_t found = 0, times = 0;
            for (std::size_t i = 0; i < 16; i += stride) {
                const float angle = kClips[clip][i] * std::numbers::pi_v<float> / 180.0f;
                if (blade.Crossed(80.0f * std::sin(angle), 80.0f * std::cos(angle))) {
                    found = i;
                    ++times;
                }
            }
            POE_CHECK(times == 1);
            POE_CHECK(found >= kFront[clip] && found < kFront[clip] + stride);
        }
    }
}
