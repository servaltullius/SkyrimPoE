#pragma once
#include "core/GridInventory.h"
#include "core/Gen1ItemStats.h"

namespace SkyrimPoE::Core
{
    struct ItemTooltip
    {
        std::string name;
        std::optional<nlohmann::json> equipment;
        std::optional<nlohmann::json> bestTempered;  // 한 줄로 묶인 개체들의 담금질이 다를 때 가장 높은 것. equipment는 가장 낮은 것이다
        bool tracked{};
        bool owned{true};  // 플레이어의 물건. 상인과 상자의 물건에는 화폐 이야기를 하지 않는다
        bool requirementsMet{true};  // 기록 없는 장비는 화폐를 쓰면 생길 요구치로 판정한다
        std::optional<Gen1CurrencyAction> currency;
        struct Token { TokenSlotGroup slot; std::uint8_t tier; ItemRarity rarity; };
        std::optional<Token> token;
        std::optional<std::uint8_t> gemLevel, socketCount, uncutLevel, charmSlots;
        std::vector<std::string> socketedNames;
        const Gen1CharmDefinition* charm{};
        bool unidentifiedJewel{}, uniqueToken{}, untrackedEquipment{}, unknownInstance{};
        std::uint8_t gemQuality{};
    };
    enum class TooltipLineKind { Title, Meta, Requirement, Implicit, Prefix, Suffix, Description, Footer };
    struct TooltipLineContent
    {
        std::string text;
        std::uint32_t rgba{};
        std::uint8_t indent{};
        bool separatorBefore{};
        TooltipLineKind kind = TooltipLineKind::Description;
        bool operator==(const TooltipLineContent&) const = default;
    };
    using TooltipContent = std::vector<TooltipLineContent>;
    TooltipContent BuildItemTooltipContent(const ItemTooltip& item, bool allowCrafting = true);
    std::vector<GridInvAPI::TooltipLine> BuildItemTooltipLines(const ItemTooltip& item, std::string_view gearKey = {});
    std::uint32_t ItemRarityColor(std::string_view rarity) noexcept;
    std::string_view CurrencyTooltip(Gen1CurrencyAction action) noexcept;
    const char* TokenSlotGroupLabelKo(TokenSlotGroup group) noexcept;
    std::string_view Gen1CharmTriggerText(Gen1CharmTrigger trigger);
}
