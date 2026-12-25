#pragma once

namespace SkyrimPoE::Core
{
    // The engine turns a held attack button into a power attack 0.3 s into the press and then only every 2 s
    // (fInitialPowerAttackDelay and fSubsequentPowerAttackDelay). It counts a try that is refused, so a button
    // held through a stagger does nothing until the next one. Cyclone starts from that power attack, so it
    // starts here instead, as soon as the player can spin again (decision 547).
    class ChannelResume
    {
    public:
        // Call every update. held: the button that starts Cyclone is down, for heldSec so far.
        // cutOff: staggered, knocked down, or the weapon left the hand mid-spin. weaponOut: the weapon is fully
        // drawn. A weapon swapped in during the stagger is often still being drawn when the stagger ends.
        // True on the one update where Cyclone should start.
        [[nodiscard]] bool Update(bool held, double heldSec, double powerDelaySec, bool cutOff, bool weaponOut) noexcept
        {
            const bool ready = held && waiting_ && !cutOff && weaponOut;
            waiting_ = held && !ready && (waiting_ || cutOff);
            return ready && heldSec > powerDelaySec;  // before that the engine's first try is still to come
        }

    private:
        bool waiting_ = false;
    };
}
