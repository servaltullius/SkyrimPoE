#include "test_harness.h"

#include "core/AttackLungeHold.h"
#include "core/CycloneSpin.h"
#include "core/CycloneState.h"

#include <algorithm>
#include <cmath>

using SkyrimPoE::Core::CycloneSpin;

namespace
{
    constexpr double kFrame = 1.0 / 60.0;

    double Onward(double from, double to)
    {
        const double step = to - from;
        return step < 0.0 ? step + CycloneSpin::kFullTurn : step;
    }

    void Spin(CycloneSpin& spin, double turnsPerSec, double seconds)
    {
        spin.Start();
        for (double t = 0.0; t < seconds; t += kFrame) spin.Turn(turnsPerSec * CycloneSpin::kFullTurn * kFrame, kFrame);
    }
}

POE_TEST("Cyclone gathers speed and then holds it")
{
    CycloneSpin spin;
    spin.Start();
    const double full = 3.0 * CycloneSpin::kFullTurn * kFrame;
    double last = 0.0, step = 0.0;
    for (int i = 0; i < 60; ++i) {
        const double before = spin.Angle();
        spin.Turn(full, kFrame);
        step = Onward(before, spin.Angle());
        POE_CHECK(step >= last - 1e-9 && step <= full + 1e-9);
        if (i == 0) POE_CHECK(step < 0.6 * full);
        last = step;
    }
    POE_CHECK(std::abs(step - full) < 1e-9);
}

POE_TEST("Cyclone always comes to rest facing where it started")
{
    for (const double rate : { 0.5, 1.0, 1.8, 3.0, 5.0 }) {
        for (double held = 0.6; held < 2.6; held += 0.037) {
            CycloneSpin spin;
            Spin(spin, rate, held);
            const double full = rate * CycloneSpin::kFullTurn * kFrame;
            spin.Release();
            POE_CHECK(spin.Settling());
            double seconds = 0.0, travelled = 0.0, angle = spin.Angle();
            double step = full;
            bool rested = false;
            while (!rested && seconds < 5.0) {
                rested = spin.Advance(kFrame);
                seconds += kFrame;
                step = Onward(angle, spin.Angle());
                // Never backwards (which reads as almost a whole turn here) and never a visible surge.
                POE_CHECK(step < 1.4 * full + 1e-6);
                travelled += step;
                angle = spin.Angle();
            }
            POE_CHECK(rested && spin.Angle() == 0.0);
            // The last step before rest was slow, so stopping does not show as a jump.
            POE_CHECK(step < 0.75 * full);
            POE_CHECK(seconds >= CycloneSpin::kMinSettle - 1e-9);
            // A fast spin is done within the limit. A slow one takes the time of the turn it is on.
            POE_CHECK(seconds <= std::max(CycloneSpin::kMaxSettle, travelled / (rate * CycloneSpin::kFullTurn)) + 2 * kFrame);
            POE_CHECK(travelled < 1.5 * CycloneSpin::kFullTurn);
        }
    }
}

POE_TEST("Cyclone cut short turns back the shorter way at once")
{
    for (double held = 0.6; held < 1.4; held += 0.031) {
        CycloneSpin spin;
        Spin(spin, 3.0, held);
        spin.Cut();
        const double left = std::min(spin.Angle(), CycloneSpin::kFullTurn - spin.Angle());
        double travelled = 0.0, seconds = 0.0, angle = spin.Angle();
        while (!spin.Advance(kFrame)) {
            spin.Cut();  // asking again does not start it over
            const double step = std::abs(spin.Angle() - angle);
            travelled += std::min(step, CycloneSpin::kFullTurn - step);
            angle = spin.Angle();
            seconds += kFrame;
        }
        POE_CHECK(travelled <= left + 1e-6);
        POE_CHECK(seconds <= CycloneSpin::kCutSeconds + kFrame && spin.Angle() == 0.0);
    }
}

POE_TEST("Cyclone started again while running down goes on from the same angle")
{
    CycloneSpin spin;
    Spin(spin, 2.0, 0.8);
    spin.Release();
    POE_CHECK(!spin.Advance(0.1));
    const double angle = spin.Angle();
    spin.Start();
    POE_CHECK(!spin.Settling() && spin.Angle() == angle);

    CycloneSpin still;
    still.Release();
    still.Cut();
    POE_CHECK(!still.Settling() && still.Advance(kFrame));
    // Let go before the first turn: nothing to run down.
    still.Start();
    still.Release();
    POE_CHECK(still.Advance(1.0) && still.Angle() == 0.0);
}

namespace
{
    // A 170 unit lunge spread over 0.25 s, with the button held for heldSec. Returns how far the body went.
    float Lunge(SkyrimPoE::Core::AttackLungeHold& hold, float frame, float heldSec, float untilSec)
    {
        constexpr float kLunge = 170.0f, kLungeSec = 0.25f;
        float moved = 0.0f;
        for (float t = 0.0f; t < untilSec; t += frame) {
            float x = 0.0f, y = kLunge * std::max(0.0f, std::min(frame, kLungeSec - t)) / kLungeSec;
            hold.Apply(frame, t < heldSec, x, y);
            POE_CHECK(x == 0.0f);
            moved += y;
        }
        return moved;
    }
}

POE_TEST("A press that becomes Cyclone does not lunge, and a light attack still goes as far (decision 537)")
{
    using SkyrimPoE::Core::AttackLungeHold;
    for (const float frame : { 1.0f / 144.0f, 1.0f / 60.0f, 1.0f / 20.0f }) {
        AttackLungeHold hold;
        POE_CHECK(std::abs(Lunge(hold, frame, 1.0f, 0.6f) - 170.0f) < 0.01f);  // not a Cyclone press

        hold.Begin();
        POE_CHECK(Lunge(hold, frame, 1.0f, 0.3f) == 0.0f);
        hold.Cancel();
        float x = 0.0f, y = 0.0f;
        hold.Apply(frame, false, x, y);
        POE_CHECK(y == 0.0f);  // Cyclone started, so nothing comes back

        hold.Begin();
        POE_CHECK(std::abs(Lunge(hold, frame, 0.1f, 0.6f) - 170.0f) < 0.01f);  // tapped
        hold.Begin();
        POE_CHECK(std::abs(Lunge(hold, frame, 2.0f, 1.0f) - 170.0f) < 0.01f);  // held, but no power attack came
        hold.Begin();
        POE_CHECK(std::abs(Lunge(hold, frame, 0.0f, 0.3f) - 170.0f) < 0.01f);  // the other hand's attack is never held
    }
}

POE_TEST("Asking whether Cyclone can begin gives the same answer as beginning it, without beginning it")
{
    using SkyrimPoE::Core::CycloneStateMachine;
    for (const bool allowed : { true, false }) {
        for (const double magicka : { 0.0, 4.9, 5.0 }) {
            for (const double health : { 3.9, 4.0 }) {
                CycloneStateMachine machine;
                const bool can = machine.CanBeginFromPowerAttack(true, false, allowed, magicka, 5.0, health, 3.0);
                POE_CHECK(!machine.IsActive());
                POE_CHECK(can == (allowed && magicka == 5.0 && health == 4.0));
                POE_CHECK(machine.TryBeginFromPowerAttack(true, false, allowed, magicka, 5.0, health, 3.0) == can);
                POE_CHECK(machine.CanBeginFromPowerAttack(true, false, true, 99.0, 0.0) == !can);
            }
        }
    }
}
