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
    // 한 줄이 나타내는 개체들의 담금질. 번호 없는 개체는 여럿이 한 줄로 묶일 수 있다.
    struct TemperRange
    {
        double low = 1.0;
        double high = 1.0;

        static void Include(std::optional<TemperRange>& range, double health)
        {
            range = range ? TemperRange{ std::min(range->low, health), std::max(range->high, health) } : TemperRange{ health, health };
        }
    };
    struct InventoryTile
    {
        Core::Grid::Tile tile;
        RE::TESBoundObject* object;
        bool unambiguous;
        std::optional<Core::GemInstance> skill;
        TemperRange temper;
    };
    bool DescribeItem(InventoryTile& entry, const Core::Gen1ItemPack* items, const Core::DataPack* gems,
                      const Core::StatSnapshot& stat, const GearMeta& meta, Proof proof, std::string_view name,
                      bool buildTooltip, Core::ItemTooltip& tip);
}
