#pragma once
#include "core/ItemTooltipLines.h"
#include "runtime/EquipmentSync.h"

namespace SkyrimPoE::Core
{
    class DataPack;
    struct StatSnapshot;
}

namespace SkyrimPoE::Runtime
{
    enum class Proof {
        Instance,
        Type,
        Unknown,
        Grid
    };
    using GearMeta = std::array<EquippedSlotMeta, Core::kEquipSlotCount>;
    struct InventoryTile
    {
        Core::Grid::Tile tile;
        RE::TESBoundObject* object;
        bool unambiguous;
        std::optional<Core::GemInstance> skill;
    };
    bool DescribeItem(InventoryTile& entry, const Core::Gen1ItemPack* items, const Core::DataPack* gems,
                      const Core::StatSnapshot& stat, const GearMeta& meta, Proof proof, std::string_view name,
                      bool buildTooltip, Core::ItemTooltip& tip);
}
