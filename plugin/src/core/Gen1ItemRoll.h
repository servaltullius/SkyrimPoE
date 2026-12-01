#pragma once

#include "core/Gen1ItemPack.h"
#include "core/ItemTypes.h"
#include "core/WeaponClass.h"

#include <random>
#include <span>

namespace SkyrimPoE::Core
{
    struct Gen1AffixCandidates
    {
        std::vector<const Gen1Affix*> prefix;
        std::vector<const Gen1Affix*> suffix;
    };

    [[nodiscard]] Gen1AffixCandidates GetGen1AffixCandidates(
        const Gen1ItemPack& pack, const Gen1ItemRecord& item,
        std::optional<std::uint32_t> minModLevel = std::nullopt);
    [[nodiscard]] bool HasGen1AffixSlot(const Gen1ItemRecord& item, Gen1AffixType type) noexcept;
    [[nodiscard]] bool CanRollGen1Affix(
        const Gen1ItemPack& pack, const Gen1ItemRecord& item,
        std::optional<std::uint32_t> minModLevel = std::nullopt);

    // Select a group uniformly and then weight the eligible tiers within that group.
    [[nodiscard]] std::optional<Gen1RolledAffix> RollGen1AffixFromCandidates(
        std::span<const Gen1Affix* const> candidates, double tierWeightBase, std::mt19937_64& rng);
    [[nodiscard]] std::optional<Gen1RolledAffix> RollGen1Affix(
        const Gen1ItemPack& pack, const Gen1ItemRecord& item, std::mt19937_64& rng,
        std::optional<std::uint32_t> minModLevel = std::nullopt);
    [[nodiscard]] std::vector<double> RollGen1ItemValues(
        std::span<const Gen1ItemLine> lines, std::mt19937_64& rng);

    [[nodiscard]] std::size_t RollGen1ModCount(
        const Gen1ItemRules& rules, Gen1ItemClass itemClass, Gen1Rarity rarity, std::mt19937_64& rng);
    [[nodiscard]] bool CanIdentifyGen1Item(
        const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
        std::uint32_t itemLevel, Gen1Rarity rarity);
    [[nodiscard]] std::optional<Gen1ItemRecord> IdentifyGen1Item(
        const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
        std::uint32_t itemLevel, Gen1Rarity rarity, std::mt19937_64& rng);
    [[nodiscard]] std::optional<TokenSlotGroup> Gen1TokenGroupForFamily(Gen1ItemFamily family) noexcept;
    [[nodiscard]] bool IsGen1TokenCrossbow(std::string_view sourcePlugin, SkyrimWeaponKind kind,
        bool playable, bool enchanted, std::int32_t goldValue, std::string_view name) noexcept;
    [[nodiscard]] std::optional<std::size_t> Gen1TokenCrossbowIndex(
        std::uint8_t tier, std::size_t sortedCount) noexcept;
    [[nodiscard]] const Gen1ItemBase* SelectGen1UntrackedBase(
        const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
        std::uint32_t itemLevel);
}
