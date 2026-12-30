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

    // 고유 번호 0으로 온 화폐 요청이 가리키는 묶음. 요청을 보낸 화면이 한 줄로 보여 준 개체와 같아야 한다.
    enum class UntrackedCraftingPool
    {
        Unnumbered,  // 번호 없는 개체 전체. Grid는 이 개체가 한 묶음뿐일 때만 요청하므로 착용 개체일 수도 있다.
        Bag,         // 장비 탭의 가방 줄. 다른 주인의 번호를 단 미추적 개체도 들어가고 착용 개체는 들어가지 않는다.
        Worn         // 장비 탭의 착용 칸. 다른 주인의 번호를 단 미추적 개체도 들어간다.
    };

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
        UntrackedCraftingItems items, UntrackedCraftingPool pool, bool isWeapon, std::optional<EquipSlot> equippedSlot) noexcept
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
        if (pool == UntrackedCraftingPool::Worn && items.worn) return Worn;
        if (items.plainStack) return PlainStack;
        if (items.bagExtra) return BagExtra;
        // 가방 줄의 요청은 착용 개체로 넘어가지 않는다. 화폐를 쓰면 되돌릴 수 없다.
        return items.worn && pool != UntrackedCraftingPool::Bag ? Worn : Missing;
    }
}
