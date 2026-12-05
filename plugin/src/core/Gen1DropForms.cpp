#include "core/Gen1DropForms.h"

namespace SkyrimPoE::Core
{
    std::uint8_t Gen1CurrencyWorldDropTier(const Gen1CurrencyDefinition& currency) noexcept
    {
        if (currency.minModLevel.has_value()) {
            return 2;
        }
        switch (currency.action) {
        case Gen1CurrencyAction::Regal:
        case Gen1CurrencyAction::Alchemy:
        case Gen1CurrencyAction::Chaos:
        case Gen1CurrencyAction::Exalt:
        case Gen1CurrencyAction::Divine:
        case Gen1CurrencyAction::Regret:
        case Gen1CurrencyAction::Annul:
        case Gen1CurrencyAction::Chance:
            return 2;
        case Gen1CurrencyAction::Jeweller:
            return currency.targetSockets == 3 ? 1 : 2;
        default:
            return 0;
        }
    }

    std::optional<Gen1DropForm> ResolveGen1DropForm(const Gen1LootDrop& drop,
        const Gen1ItemPack& pack, SealedTokenFormLookup sealedToken, std::uint32_t uniqueTokenFormId) noexcept
    {
        if (const auto* token = std::get_if<Gen1TokenDrop>(&drop)) {
            if (!sealedToken || token->tier == 0 || token->tier > kItemTierCount ||
                (token->rarity != Gen1Rarity::Magic && token->rarity != Gen1Rarity::Rare)) {
                return std::nullopt;
            }
            const bool rare = token->rarity == Gen1Rarity::Rare;
            const auto localId = sealedToken(token->tier, rare ? ItemRarity::Rare : ItemRarity::Magic, token->slotGroup);
            if (localId != 0) {
                return Gen1DropForm{ localId, Gen1DropFormKind::SealedToken, rare ? std::uint8_t{ 2 } : std::uint8_t{ 1 } };
            }
        } else if (const auto* currency = std::get_if<Gen1CurrencyDrop>(&drop)) {
            const auto* definition = pack.FindCurrency(currency->contentId);
            const auto localId = Gen1CurrencyLocalFormId(currency->contentId);
            if (definition && localId) {
                return Gen1DropForm{ *localId, Gen1DropFormKind::Currency, Gen1CurrencyWorldDropTier(*definition) };
            }
        } else if (const auto* uncut = std::get_if<UncutGemSpec>(&drop)) {
            if (const auto localId = UncutGemLocalFormId(*uncut)) {
                return Gen1DropForm{ *localId, Gen1DropFormKind::UncutGem, 1 };
            }
        } else if (const auto* jewel = std::get_if<Gen1JewelDrop>(&drop)) {
            if (const auto localId = Gen1JewelLocalFormId(jewel->baseId);
                localId && pack.FindBase(jewel->baseId)) {
                return Gen1DropForm{ *localId, Gen1DropFormKind::Jewel, 1 };
            }
        } else if (const auto* charm = std::get_if<Gen1CharmDrop>(&drop)) {
            if (const auto localId = Gen1CharmLocalFormId(charm->charmId); localId && pack.FindCharm(charm->charmId)) {
                return Gen1DropForm{ *localId, Gen1DropFormKind::Charm, 1 };
            }
        } else if (std::holds_alternative<Gen1UniqueTokenDrop>(drop) && uniqueTokenFormId != 0) {
            return Gen1DropForm{ uniqueTokenFormId, Gen1DropFormKind::UniqueToken, 2 };
        }
        return std::nullopt;
    }
}
