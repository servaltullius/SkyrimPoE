#include "core/PopularSupports.h"
#include "core/DamageConversion.h"
#include "core/StatEngine.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    double CloseCombatFactor(double maximumPct, double metres) noexcept
    {
        if (!(maximumPct > 0.0) || !std::isfinite(maximumPct) || !(metres >= 0.0)) return 1.0;
        // PoB 0.26.0 Skills/sup_dex.lua, SupportCloseCombatPlayerTwo,
        // DistanceRamp {10,1}, {35,0}. Ten game units are one metre.
        return 1.0 + maximumPct / 100.0 * std::clamp((3.5 - metres) / 2.5, 0.0, 1.0);
    }

    double SupportDamage::CloseCombatMultiplier(double metres) const noexcept
    {
        return CloseCombatFactor(closeCombatPct, metres);
    }

    void SupportDamage::ApplyCloseCombat(double metres, DamagePacket& hit, DamagePacket& ailments) const noexcept
    {
        const double factor = CloseCombatMultiplier(metres);
        if (factor == 1.0) return;
        DamageTypeValues factors;
        factors.fill(factor);
        ScaleDamagePacket(hit, factors);
        ScaleDamagePacket(ailments, factors);
    }
}
