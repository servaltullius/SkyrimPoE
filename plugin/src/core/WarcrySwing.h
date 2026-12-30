#pragma once

#include "core/Warcries.h"

#include <cmath>
#include <cstdint>
#include <mutex>

namespace SkyrimPoE::Core
{
    // One animation can hit multiple enemies, including through a copied engine hit.
    // Never reserve a use on a miss, and never pull in a warcry cast after the first contact.
    class WarcrySwing
    {
    public:
        WarcrySwing(std::uint32_t weapon, std::uint64_t generation, double begin, double lifetime,
            std::uint32_t pairedLeft = 0) noexcept :
            weapon_(weapon), pairedLeft_(pairedLeft), generation_(generation), begin_(begin), end_(begin + lifetime) {}

        template<class Take>
        [[nodiscard]] WarcryEmpowerment Contact(std::uint32_t weapon, std::uint64_t generation, double now,
            Take take, bool left = false)
        {
            // One native dual-wield animation may report either hand first, or only one.
            const auto expected = left && pairedLeft_ ? pairedLeft_ : weapon_;
            if (!weapon || weapon != expected || generation != generation_ || !(now >= begin_ && now <= end_) ||
                !std::isfinite(now)) return {};
            std::call_once(first_, [&] { bonus_ = take(); });
            return bonus_;
        }

    private:
        std::uint32_t weapon_{}, pairedLeft_{};
        std::uint64_t generation_{};
        double begin_{}, end_{};
        std::once_flag first_;
        WarcryEmpowerment bonus_;
    };
}
