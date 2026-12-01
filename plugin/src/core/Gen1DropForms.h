#pragma once

#include "core/Gen1LootTable.h"
#include "runtime/CurrencyFormTables.generated.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string_view>

namespace SkyrimPoE::Core
{
    enum class Gen1DropFormKind { SealedToken, Currency, UncutGem, UniqueToken };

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

    [[nodiscard]] std::uint8_t Gen1CurrencyWorldDropTier(const Gen1CurrencyDefinition& currency) noexcept;
    [[nodiscard]] std::optional<Gen1DropForm> ResolveGen1DropForm(const Gen1LootDrop& drop,
        const Gen1ItemPack& pack, SealedTokenFormLookup sealedToken, std::uint32_t uniqueTokenFormId) noexcept;
}
