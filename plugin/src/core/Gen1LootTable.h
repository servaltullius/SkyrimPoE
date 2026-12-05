#pragma once

#include "core/Gen1ItemPack.h"
#include "core/ItemTypes.h"
#include "core/Types.h"
#include "core/UncutGems.h"

#include <random>
#include <set>
#include <span>
#include <variant>

namespace SkyrimPoE::Core
{
    struct Gen1TokenDrop
    {
        std::uint8_t tier;
        Gen1Rarity rarity;
        TokenSlotGroup slotGroup;
    };

    struct Gen1CurrencyDrop
    {
        std::string contentId;
    };

    struct Gen1UniqueTokenDrop
    {
        std::uint8_t tier;
    };

    struct Gen1CharmDrop
    {
        std::string charmId;
    };

    struct Gen1JewelDrop
    {
        std::string baseId;
    };

    using Gen1LootDrop = std::variant<Gen1TokenDrop, Gen1CurrencyDrop, UncutGemSpec, Gen1UniqueTokenDrop, Gen1CharmDrop, Gen1JewelDrop>;

    struct Gen1LootContext
    {
        std::uint32_t effectiveMonsterLevel = 1;
        bool isBoss = false;
        bool isDragon = false;
        MonsterRarity monsterRarity = MonsterRarity::Normal;
        double bonusIiqPct = 0;
        double bonusIirPct = 0;
        bool allowBeltTokens = false;
        bool allowCharms = false;
        bool allowJewels = false;
        std::span<const Gen1ItemRecord> uniqueItems{};
    };

    using Gen1AvailableCurrencyIds = std::set<std::string, std::less<>>;

    [[nodiscard]] std::vector<Gen1LootDrop> RollGen1KillDrops(
        const Gen1ItemPack& pack, const Config& config, const Gen1LootContext& context,
        const Gen1AvailableCurrencyIds& availableCurrencies, std::mt19937_64& rng);
}
