#pragma once

#include "core/DataPack.h"
#include "core/GemForms.h"

namespace SkyrimPoE::Core
{
    // Only an empty mark socket uses Pounce's built-in eight-second mark.
    // A real mark has its own duration and cost, even while its requirements fail.
    inline void AddInnateMarkDuration(const GemInstance& gem, const DataPack& pack, std::uint32_t generation,
        std::unordered_set<std::string>& types)
    {
        if (generation != 1 || gem.gemId != "gem.Pounce") return;
        if (std::ranges::any_of(gem.socketedGems, [&](const auto& item) {
                return GemForms::AllowedMetaSkill(gem.gemId, item.gemId);
            })) return;
        const auto* skill = pack.FindGem(gem.gemId, generation);
        const auto* mark = skill ? skill->FindAdditionalEffect("WolfPounceMarkPlayer") : nullptr;
        if (mark && mark->skillTypes.contains("Duration")) types.insert("Duration");
    }
}
