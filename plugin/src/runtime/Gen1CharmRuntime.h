#pragma once

#include "core/Gen1Charms.h"

#include <optional>

namespace SkyrimPoE::Runtime::Gen1CharmRuntime
{
    void Initialize(const Core::Gen1ItemPack* pack);
    [[nodiscard]] Core::Gen1CharmSystem* System() noexcept;
    [[nodiscard]] bool Enabled() noexcept;
    [[nodiscard]] Core::CharmActiveBonuses ActiveBonuses();
    bool TryTrigger(Core::Gen1CharmTrigger trigger, std::optional<std::uint64_t> combatGeneration = std::nullopt);
    void RechargeOnKill(Core::MonsterRarity rarity, bool isBoss, bool isDragon);
    void Tick(double deltaSec, bool gamePaused);
    void ResetOnRevert();
}
