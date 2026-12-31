#pragma once

#include "core/Warcries.h"

#include <cstdint>

namespace RE { class Actor; }
namespace SkyrimPoE::Core { struct StatSnapshot; class DataPack; struct Config; }

namespace SkyrimPoE::Runtime
{
    enum class GrantedHit { SandDisk, BladeEruption, BladeZap, GaleForce };

    // Returns confirmed damage before difficulty. No weapon event, attack leech, or recursive meta trigger.
    [[nodiscard]] double DealGrantedAttack(GrantedHit kind, RE::Actor* target, const Core::StatSnapshot& snapshot,
        const Core::DataPack& pack, const Core::Config& config, std::uint64_t generation, double multiplier,
        Core::WarcryEmpowerment empowerment = {});
}
