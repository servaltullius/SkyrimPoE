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
    // 호신부 칸을 저장 사본에, 지금 보너스를 스탯 엔진(Layer2)에 한 잠금 안에서 게시하고 그 보너스를 돌려준다.
    Core::CharmActiveBonuses PublishState();
    void RechargeOnKill(Core::MonsterRarity rarity, bool isBoss, bool isDragon);
    void Tick(double deltaSec, bool gamePaused);
    void ResetOnRevert();
}
