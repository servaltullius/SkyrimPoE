#pragma once

#include "core/Gen1ItemRoll.h"

namespace SkyrimPoE::Core
{
    enum class Gen1CurrencyResult
    {
        Applied, Destroyed, WrongRarity, Full, NoCandidates, NoAffixes, NoRanges,
        Equipped, QuestItem, WrongItemClass, Unsupported, InvalidItem
    };

    struct Gen1CurrencyOptions
    {
        bool equipped = false;
        bool questItem = false;
        // The caller supplies prepared uniques for this item family and Skyrim defence.
        std::span<const Gen1ItemRecord> uniqueCandidates{};
    };

    // Dry runs and refusals leave the item and random stream unchanged. An eligible Chance dry run
    // returns Applied before sampling. Destroyed advances the stream on apply, and the caller removes the item.
    [[nodiscard]] Gen1CurrencyResult ApplyGen1Currency(
        const Gen1ItemPack& pack, const Gen1CurrencyDefinition& currency, Gen1ItemRecord& item,
        std::mt19937_64& rng, const Gen1CurrencyOptions& options = {}, bool dryRun = false);
}
