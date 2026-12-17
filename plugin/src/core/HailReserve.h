#pragma once

#include "core/Types.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace SkyrimPoE::Core
{
    struct HailSource
    {
        std::uint64_t gem{}, generation{}, run{};
        std::uint32_t weapon{};
        InventoryItemKey key{};
        unsigned capacity{}, reloadMs{}, extraRain{};
        [[nodiscard]] bool SameOrigin(const HailSource& other) const noexcept
        {
            return gem == other.gem && generation == other.generation && run == other.run &&
                weapon == other.weapon && key == other.key;
        }
    };

    // The launch hook reserves but does not spend. Only the main-thread
    // resource settlement consumes bolts. All access under BowCombatRuntime's mutex.
    class HailReserve
    {
    public:
        void Advance(HailSource source, double seconds) noexcept
        {
            if (source_.SameOrigin(source)) {
                source_ = source;
                bolts_ = std::min<double>(bolts_, source.capacity);
            } else {
                source_ = source;
                bolts_ = 0;
                pending_ = 0;
            }
            if (!source.gem || !source.weapon || !source.reloadMs || !source.capacity ||
                !(seconds > 0) || !std::isfinite(seconds)) return;
            bolts_ = std::min<double>(source.capacity, bolts_ + seconds * 2500.0 / source.reloadMs);
        }
        [[nodiscard]] unsigned Ready() const noexcept { return static_cast<unsigned>(bolts_ + 1e-9); }
        [[nodiscard]] const HailSource& Source() const noexcept { return source_; }
        [[nodiscard]] std::uint64_t Pending() const noexcept { return pending_; }
        [[nodiscard]] bool Available(const HailSource& source) noexcept
        {
            if (pending_ || !source_.SameOrigin(source)) return false;
            Advance(source, 0);
            return Ready() != 0;
        }
        [[nodiscard]] unsigned Reserve(std::uint64_t shot) noexcept
        {
            if (!shot || pending_ || !Ready()) return 0;
            pending_ = shot;
            return reserved_ = Ready();
        }
        void Settle(bool paid) noexcept
        {
            if (pending_ && paid) bolts_ = std::max(0.0, bolts_ - reserved_);
            pending_ = 0;
        }
    private:
        HailSource source_{};
        double bolts_{};
        unsigned reserved_{};
        std::uint64_t pending_{};
    };
}
