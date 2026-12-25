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

    // 결정 502: 다른 빌드에서 굴린 값이 지금 정의의 개수나 범위와 맞지 않으면 그 고정 옵션이나 어픽스만 다시 굴린다.
    // 부적 칸 수는 바꾸지 않는다. 팩과 맞지 않는 아이템은 그대로 두며, 바꾼 값이 있으면 true.
    bool RefitGen1ItemRolls(const Gen1ItemPack& pack, Gen1ItemRecord& item, std::mt19937_64& rng);

    [[nodiscard]] std::size_t RollGen1ModCount(
        const Gen1ItemRules& rules, Gen1ItemClass itemClass, Gen1Rarity rarity, std::mt19937_64& rng);
    [[nodiscard]] bool CanIdentifyGen1Item(
        const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
        std::uint32_t itemLevel, Gen1Rarity rarity);
    [[nodiscard]] std::optional<Gen1ItemRecord> IdentifyGen1Item(
        const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
        std::uint32_t itemLevel, Gen1Rarity rarity, std::mt19937_64& rng);
    [[nodiscard]] std::optional<Gen1ItemRecord> IdentifyGen1Jewel(const Gen1ItemPack& pack, std::string_view baseId,
        std::uint32_t exileLevel, double rareRatio, std::mt19937_64& rng);
    [[nodiscard]] std::optional<TokenSlotGroup> Gen1TokenGroupForFamily(Gen1ItemFamily family) noexcept;
    [[nodiscard]] bool IsGen1TokenCrossbow(std::string_view sourcePlugin, SkyrimWeaponKind kind,
        bool playable, bool enchanted, std::int32_t goldValue, std::string_view name) noexcept;
    [[nodiscard]] std::optional<std::size_t> Gen1TokenCrossbowIndex(
        std::uint8_t tier, std::size_t sortedCount) noexcept;
    [[nodiscard]] const Gen1ItemBase* SelectGen1UntrackedBase(
        const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
        std::uint32_t itemLevel);
    // 결정 358: 미추적 장비에 처음 화폐를 쓸 때의 기록. 아이템 레벨 = itemLevel, 베이스 = 그 레벨의 곡선 베이스(SelectGen1UntrackedBase),
    // 일반 희귀도, 어픽스 없음, implicit 값과 참 칸 수는 감정(IdentifyGen1Item)과 같은 방식으로 굴린다.
    // 베이스가 없거나 곡선이 없는 계열(장신구·벨트·주얼: 감정해야만 PoE 장비가 됨)이면 nullopt.
    [[nodiscard]] std::optional<Gen1ItemRecord> MakeGen1UntrackedRecord(
        const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
        std::uint32_t itemLevel, std::mt19937_64& rng);
}
