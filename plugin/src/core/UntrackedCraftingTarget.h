#pragma once

#include "core/ItemTypes.h"

#include <cstdint>
#include <optional>

namespace SkyrimPoE::Core
{
    [[nodiscard]] constexpr bool IsGen1CurrencyUidZeroCandidate(
        std::uint16_t uniqueId, bool ownedByPlayer, bool tracked) noexcept
    {
        return uniqueId == 0 || (!ownedByPlayer && !tracked);
    }

    struct UntrackedCraftingItems
    {
        bool any = false;
        bool plainStack = false;
        bool bagExtra = false;
        bool worn = false;
        bool mainHand = false;
        bool offHand = false;
    };

    enum class UntrackedCraftingTarget
    {
        Missing,
        MissingHand,
        MissingSlot,
        PlainStack,
        BagExtra,
        Worn,
        MainHand,
        OffHand
    };

    [[nodiscard]] constexpr UntrackedCraftingTarget SelectUntrackedCraftingTarget(
        UntrackedCraftingItems items, bool preferEquipped, bool isWeapon, std::optional<EquipSlot> equippedSlot) noexcept
    {
        using enum UntrackedCraftingTarget;
        if (isWeapon && equippedSlot == EquipSlot::MainHand) {
            return items.any && items.mainHand ? MainHand : MissingHand;
        }
        if (isWeapon && equippedSlot == EquipSlot::OffHand) {
            return items.any && items.offHand ? OffHand : MissingHand;
        }
        if (equippedSlot) {
            return items.any && items.worn ? Worn : MissingSlot;
        }
        if (!items.any) return Missing;
        if (preferEquipped && items.worn) return Worn;
        if (items.plainStack) return PlainStack;
        if (items.bagExtra) return BagExtra;
        return items.worn ? Worn : Missing;
    }
}
