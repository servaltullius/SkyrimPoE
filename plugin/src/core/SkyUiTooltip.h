#pragma once

#include "core/GemHelp.h"
#include "core/ItemTooltipLines.h"
#include "core/TooltipProbeState.h"
#include <chrono>
#include <span>

namespace SkyrimPoE::Core::GemForms { struct GemForm; }

namespace SkyrimPoE::Core::SkyTooltip
{
    using Rect = TooltipProbe::PixelRect;
    struct MenuFlags
    {
        std::string name;
        std::uint32_t flags;
        bool host;
    };
    // Engine-independent mask bits are checked against IMenu in the caller.
    constexpr std::uint32_t inputMask = 1 | 8 | 16;
    bool IsOverlay(const MenuFlags& menu);
    std::string_view InputMenu(std::span<const MenuFlags> topFirst);
    bool InstanceMenu(std::string_view menu, bool hasEntry, bool searching);
    std::uint32_t RowHolder(std::string_view menu, std::uint32_t rowOwnerForm, std::uint32_t playerForm,
                            std::uint32_t merchantChestForm);
    bool NeedsView(unsigned generation, const Config& config);

    enum class RowKind {
        Plain,
        Single,
        Multiple,
        Unknown
    };
    struct Extra
    {
        std::uint16_t uid{};
        std::uint32_t owner{};
        int count{};
        bool tracked{}, baseMatches{true};
    };
    struct Row
    {
        RowKind kind = RowKind::Unknown;
        std::vector<std::uint16_t> tracked;
        int plain{}, unknown{};
    };
    Row ResolveTooltipRow(int total, std::uint32_t owner, bool verifiedMenu, std::span<const Extra> extras,
                          bool hasInstanceOptions = true);
    Row ResolveJewelTooltipRow(int total, std::uint32_t owner, bool verifiedMenu, std::span<const Extra> extras);
    std::string Footer(bool player, bool gem, bool multiple, std::string_view gearKey = {});
    void AppendFooter(TooltipContent& lines, std::uint32_t owner, bool player, bool gem, bool multiple,
                      std::string_view gearKey = {});
    bool MatchesGemForm(std::uint32_t localForm, std::string_view gemId);
    TooltipContent RetiredGemContent(std::string_view name, const GemForms::GemForm& form);
    std::uint8_t DisplayGemLevel(std::optional<std::uint8_t> level);
    TooltipContent GemContent(const ItemTooltip& item, RowKind row, GemKind kind, std::string_view description,
                              std::string_view useReason);

    struct CardContent
    {
        TooltipContent lines;
        std::vector<std::size_t> exampleStarts;
        std::size_t hiddenExamples{};
        std::size_t trailingLines{};
        bool operator==(const CardContent&) const = default;
    };
    constexpr std::size_t kMaxExamples = 5;
    CardContent MultipleContent(const Row& row, std::string name, std::span<const TooltipContent> examples,
                                std::uint32_t owner, bool player, bool gem);
    bool OmitLastExample(CardContent& card);
    enum class Side {
        None,
        CardRight,
        CardLeft,
        CardAbove,
        RowRight,
        RowLeft,
        Fixed
    };
    struct Geometry
    {
        double width{}, height{};
        std::optional<Rect> card, list, row;
        std::optional<std::pair<double, double>> cursor;
        bool HasViewport() const { return width > 0 && height > 0; }
    };
    bool RegionsMoved(const Geometry& measured, const Geometry& current);
    bool NeedsRefit(bool fitted, const Geometry& measured, const Geometry& current);
    struct Placement
    {
        Rect rect{};
        Side side{};
        double availableWidth{}, availableHeight{};
    };
    Placement ChooseTooltipPlacement(const Geometry& geometry, const Config& config, Side previous, double width,
                                     double height, double scale, bool minimum = false);
    enum class FitAction { Place, Narrow, Omit, Minimum };
    FitAction FitTooltip(const Placement& placement, double width, double height, double maxPixelWidth,
                         std::size_t lineCount, bool minimum);
    std::size_t NextLineToOmit(const TooltipContent& lines);

    class PageHandshake
    {
      public:
        using Time = std::chrono::steady_clock::time_point;
        std::uint32_t Begin(std::uint32_t dom, Time now, std::chrono::steady_clock::duration limit);
        bool Accept(std::uint32_t challenge, Time received);
        bool TimedOut(Time now) const;
        bool Waiting() const { return challenge_ != 0 && ready_ == 0; }
        std::uint32_t ReadyPage() const { return ready_; }
        void Invalidate();
        unsigned Retry();
        void ResetRetries() { retries_ = 0; }

      private:
        std::uint32_t serial_{}, challenge_{}, ready_{};
        unsigned retries_{};
        Time deadline_{};
    };

    bool InitialDomTimedOut(bool domReady, PageHandshake::Time created, PageHandshake::Time now,
                            std::chrono::steady_clock::duration limit);
    bool PollSelection(bool targetOpen, bool repliesQueued, bool stackChanged, PageHandshake::Time now,
                       PageHandshake::Time nextRead);
}
