#pragma once

#include "core/TooltipProbeState.h"

#include <array>
#include <optional>
#include <string_view>

#include <nlohmann/json.hpp>

namespace RE { class Main; }
namespace SkyrimPoE::Core { struct Config; struct InventoryItemKey; }

namespace SkyrimPoE::Runtime::TooltipProbe
{
    enum class Menu : std::uint8_t { Inventory, Container, Barter, Gift };
    enum class ListAction : std::uint8_t { Category, Sort, Reverse, SwitchSide };

    struct Sample
    {
        nlohmann::json data;
        std::array<std::optional<Core::TooltipProbe::PixelRect>, 3> rectangles;
        double ledgerMs = 0;
        bool ready = false;
        bool selected = false;
        bool modal = false;
    };

    void LogChanged(const Sample& sample, bool freshMenu);
    nlohmann::json Drawing(const Sample& sample, std::uint32_t page, std::uint32_t dom,
        const nlohmann::json& measurement, const nlohmann::json& uiScale);
    std::string_view MenuName(Menu menu) noexcept;
    nlohmann::json MenuStack();
    void Record(const nlohmann::json& data);
    std::optional<std::pair<double,double>> CurrentCursor(Menu menu, double scaleX, double scaleY);
    Sample Capture(Menu menu, bool allRows, bool diagnostic = true);
    std::optional<int> FindRow(const Sample& sample, const Core::InventoryItemKey& key, std::uint32_t base);
    bool Select(Menu menu, int index);
    bool ChangeList(Menu menu, ListAction action);
    bool TryQuantityMenu(Menu menu, int count);
    bool SetConfirmation(Menu menu, bool open);
    bool CloseQuantityMenu(Menu menu);
}
