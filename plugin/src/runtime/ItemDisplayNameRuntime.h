#pragma once

#include "core/CommandQueue.h"
#include "core/Types.h"

namespace SkyrimPoE::Core { class DataPack; }

namespace SkyrimPoE::Runtime::ItemDisplayNameRuntime
{
    enum class Kind { Equipment, Gem };

    void Initialize(const Core::DataPack* gems);
    void ResetWorld();
    void Schedule(Core::CommandQueue& queue, std::uint64_t generation, Kind kind, Core::InventoryItemKey key) noexcept;
    void ScheduleDroppedName(Core::CommandQueue& queue, std::uint64_t generation, Kind kind, Core::InventoryItemKey key) noexcept;

    // Main update thread, inside the caller's serialized inventory transaction.
    void RefreshEquipment(RE::PlayerCharacter* player, const Core::InventoryItemKey& key) noexcept;
    void RefreshGem(RE::PlayerCharacter* player, const Core::InventoryItemKey& key) noexcept;
    void RefreshPlayerInventory(RE::PlayerCharacter* player);
    std::size_t StripForUninstall();
}
