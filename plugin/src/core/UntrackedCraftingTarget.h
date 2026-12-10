#pragma once

#include "core/ItemTypes.h"

#include <optional>

namespace SkyrimPoE::Core
{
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
        if (!items.any) return Missing;
        if (preferEquipped && items.worn) return Worn;
        if (items.plainStack) return PlainStack;
        if (items.bagExtra) return BagExtra;
        return items.worn ? Worn : Missing;
    }
}
