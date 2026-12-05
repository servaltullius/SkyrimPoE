#pragma once

#include "core/Gen1LootTable.h"
#include "runtime/CurrencyFormTables.generated.h"
#include "runtime/ItemFormTables.generated.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string_view>

namespace SkyrimPoE::Core
{
    enum class Gen1DropFormKind { SealedToken, Currency, UncutGem, UniqueToken, Charm, Jewel };

    struct Gen1DropForm
    {
        std::uint32_t localFormId;
        Gen1DropFormKind kind;
        std::uint8_t worldDropTier;
    };

    using SealedTokenFormLookup = std::uint32_t (*)(std::uint8_t, ItemRarity, TokenSlotGroup) noexcept;

    [[nodiscard]] constexpr std::optional<std::uint32_t> Gen1CurrencyLocalFormId(std::string_view contentId) noexcept
    {
        const auto it = std::ranges::find(CurrencyForms::kForms, contentId, &CurrencyForms::CurrencyForm::contentId);
        return it == CurrencyForms::kForms.end() ? std::nullopt : std::optional{ it->localFormId };
    }

    [[nodiscard]] constexpr bool IsGen1CurrencyLocalFormId(std::uint32_t localFormId) noexcept
    {
        return std::ranges::find(CurrencyForms::kForms, localFormId, &CurrencyForms::CurrencyForm::localFormId) !=
            CurrencyForms::kForms.end();
    }

    // P5-4: 호신부(콘텐츠 ID `charm.*`)와 세대 1 벨트(PoE2 베이스 ID `base.*_Belt`)의 MISC 폼.
    [[nodiscard]] constexpr std::optional<std::uint32_t> Gen1CharmLocalFormId(std::string_view charmId) noexcept
    {
        const auto it = std::ranges::find(ItemForms::kCharmForms, charmId, &ItemForms::ItemForm::contentId);
        return it == ItemForms::kCharmForms.end() ? std::nullopt : std::optional{ it->localFormId };
    }

    [[nodiscard]] constexpr std::optional<std::string_view> Gen1CharmIdFromLocalFormId(std::uint32_t localFormId) noexcept
    {
        const auto it = std::ranges::find(ItemForms::kCharmForms, localFormId, &ItemForms::ItemForm::localFormId);
        return it == ItemForms::kCharmForms.end() ? std::nullopt : std::optional{ it->contentId };
    }

    [[nodiscard]] constexpr std::optional<std::uint32_t> Gen1BeltLocalFormId(std::string_view baseId) noexcept
    {
        const auto it = std::ranges::find(ItemForms::kBeltForms, baseId, &ItemForms::ItemForm::contentId);
        return it == ItemForms::kBeltForms.end() ? std::nullopt : std::optional{ it->localFormId };
    }

    [[nodiscard]] constexpr std::optional<std::string_view> Gen1BeltBaseIdFromLocalFormId(std::uint32_t localFormId) noexcept
    {
        const auto it = std::ranges::find(ItemForms::kBeltForms, localFormId, &ItemForms::ItemForm::localFormId);
        return it == ItemForms::kBeltForms.end() ? std::nullopt : std::optional{ it->contentId };
    }

    [[nodiscard]] constexpr std::optional<std::uint32_t> Gen1JewelLocalFormId(std::string_view baseId) noexcept
    {
        const auto it = std::ranges::find(ItemForms::kJewelForms, baseId, &ItemForms::ItemForm::contentId);
        return it == ItemForms::kJewelForms.end() ? std::nullopt : std::optional{ it->localFormId };
    }

    [[nodiscard]] constexpr std::optional<std::string_view> Gen1JewelBaseIdFromLocalFormId(std::uint32_t localFormId) noexcept
    {
        const auto it = std::ranges::find(ItemForms::kJewelForms, localFormId, &ItemForms::ItemForm::localFormId);
        return it == ItemForms::kJewelForms.end() ? std::nullopt : std::optional{ it->contentId };
    }

    [[nodiscard]] std::uint8_t Gen1CurrencyWorldDropTier(const Gen1CurrencyDefinition& currency) noexcept;
    [[nodiscard]] std::optional<Gen1DropForm> ResolveGen1DropForm(const Gen1LootDrop& drop,
        const Gen1ItemPack& pack, SealedTokenFormLookup sealedToken, std::uint32_t uniqueTokenFormId) noexcept;
}
