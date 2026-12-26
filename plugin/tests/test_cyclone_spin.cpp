#include "test_harness.h"

#include "core/AttackLungeHold.h"
#include "core/ChannelResume.h"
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

namespace
{
    // The engine's own tries to turn a held button into a power attack (AttackBlockHandler, AE 1.6.1170 ID 42435).
    struct EngineTries
    {
        static constexpr double kFirst = 0.3, kNext = 2.0;
        int tries = 0;

        bool Due(double heldSec)
        {
            if (heldSec <= kFirst + kNext * tries) return false;
            ++tries;
            return true;
        }
    };
}

POE_TEST("Cyclone starts when a stagger ends if the button is still held (decision 547)")
{
    using SkyrimPoE::Core::ChannelResume;
    constexpr double kNoSwap = -9.0;
    for (const double frame : { 1.0 / 144.0, 1.0 / 60.0, 1.0 / 20.0 }) {
        for (double from = -1.0; from < 3.0; from += 0.13) {       // when the stagger starts, counted from the press
            for (double length = 0.1; length < 3.0; length += 0.17) {
                // A weapon swapped in at the start of the stagger may take longer to draw than the stagger lasts.
                for (const double draw : { kNoSwap, length - 0.05, length + 0.05, length + 0.8 }) {
                    const double to = from + std::max(length, draw);
                    if (from + length <= frame) continue;          // over before the press
                    ChannelResume resume;
                    EngineTries engine;
                    double startedAt = -1.0;
                    int resumes = 0;
                    bool spinning = false;
                    for (double t = from - 0.5; t < to + 2.5; t += frame) {
                        const bool held = t >= 0.0, reeling = t >= from && t < from + length;
                        const bool weaponOut = t < from || t >= from + draw;
                        const bool resumed = resume.Update(held, t, EngineTries::kFirst, reeling, weaponOut);
                        const bool tried = held && engine.Due(t), able = !reeling && weaponOut;
                        if (!able) spinning = false;
                        resumes += resumed;
                        if (able && t >= to && !spinning && (tried || resumed)) startedAt = t;
                        if (able && (tried || resumed)) spinning = true;
                    }
                    POE_CHECK(resumes <= 1);
                    POE_CHECK(startedAt >= to && startedAt <= std::max(to, EngineTries::kFirst) + 2.0 * frame);
                }
            }
        }
    }
}

POE_TEST("Cyclone goes on after a weapon swap cuts the spin off")
{
    SkyrimPoE::Core::ChannelResume resume;
    POE_CHECK(!resume.Update(true, 1.0, 0.3, true, false));  // the spin stops as the new weapon is drawn
    POE_CHECK(!resume.Update(true, 1.1, 0.3, false, false));
    POE_CHECK(resume.Update(true, 1.6, 0.3, false, true));
    POE_CHECK(!resume.Update(true, 1.7, 0.3, false, true));

    // The new weapon can already be drawn by the first update that sees it.
    POE_CHECK(!resume.Update(true, 2.0, 0.3, true, true));
    POE_CHECK(resume.Update(true, 2.1, 0.3, false, true));
    POE_CHECK(!resume.Update(true, 2.2, 0.3, false, true));
}

POE_TEST("Cyclone does not start by itself after a stagger when nothing asked for it")
{
    using SkyrimPoE::Core::ChannelResume;
    ChannelResume resume;
    // No stagger: the engine alone decides, however long the button is held.
    for (double t = 0.0; t < 5.0; t += kFrame) POE_CHECK(!resume.Update(true, t, 0.3, false, true));
    // Holding the button while an ordinary draw finishes is not a spin that was cut off.
    for (double t = 0.0; t < 5.0; t += kFrame) POE_CHECK(!resume.Update(true, t, 0.3, false, t > 0.7));
    // Let go during the stagger, or just as it ends.
    (void)resume.Update(true, 1.0, 0.3, true, true);
    (void)resume.Update(false, 0.0, 0.3, true, true);
    POE_CHECK(!resume.Update(true, 9.0, 0.3, false, true));
    (void)resume.Update(true, 1.0, 0.3, true, true);
    POE_CHECK(!resume.Update(false, 0.0, 0.3, false, true));
    POE_CHECK(!resume.Update(true, 9.0, 0.3, false, true));
    // A press too short for a power attack stays a light attack.
    (void)resume.Update(true, 0.1, 0.3, true, true);
    POE_CHECK(!resume.Update(true, 0.12, 0.3, false, true));
    POE_CHECK(!resume.Update(true, 0.5, 0.3, false, true));
}
