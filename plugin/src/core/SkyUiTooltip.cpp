#include "core/SkyUiTooltip.h"
#include "core/GemForms.h"

#include <algorithm>
#include <format>
#include <ranges>
#include <unordered_map>

namespace SkyrimPoE::Core::SkyTooltip
{
    bool IsOverlay(const MenuFlags& menu)
    {
        return !(menu.flags & inputMask) || menu.host || menu.name == "HUD Menu" || menu.name == "Cursor Menu" ||
               menu.name == "Fader Menu" || menu.name == "SimpleImeMenu";
    }

    std::string_view InputMenu(std::span<const MenuFlags> stack)
    {
        for (const auto& menu : stack)
            if (!IsOverlay(menu)) return menu.name;
        return {};
    }

    bool InstanceMenu(std::string_view menu, bool hasEntry, bool searching)
    {
        return (menu == "InventoryMenu" || menu == "ContainerMenu" || menu == "BarterMenu") &&
               hasEntry && !searching;
    }

    std::uint32_t RowHolder(std::string_view menu, std::uint32_t rowOwnerForm, std::uint32_t playerForm,
                            std::uint32_t merchantChestForm)
    {
        if (menu != "BarterMenu") return rowOwnerForm;
        if (!rowOwnerForm) return merchantChestForm;
        return rowOwnerForm == playerForm ? playerForm : 0;
    }

    bool NeedsView(unsigned generation, const Config& config)
    {
        return generation == 1 && (config.tooltipEnabled || config.tooltipDiagnostics);
    }

    Row ResolveTooltipRow(int total, std::uint32_t owner, bool verifiedMenu, std::span<const Extra> extras,
                          bool hasInstanceOptions)
    {
        Row row;
        if (!hasInstanceOptions) {
            row.kind = RowKind::Plain;
            row.plain = std::max(0, total);
            return row;
        }
        if (!owner || !verifiedMenu || total < 1) {
            row.unknown = std::max(0, total);
            return row;
        }
        std::unordered_map<std::uint16_t, unsigned> occurrences;
        std::int64_t accounted = 0;
        for (const auto& extra : extras) {
            accounted += extra.count;
            if (extra.count < 1 || accounted > total) {
                row.unknown = total;
                return row;
            }
            if (extra.uid) ++occurrences[extra.uid];
        }
        row.plain = total - static_cast<int>(accounted);
        for (const auto& extra : extras) {
            if (extra.uid && (extra.owner != owner || !extra.baseMatches || occurrences[extra.uid] != 1 ||
                              (extra.tracked && extra.count != 1)))
                row.unknown += extra.count;
            else if (extra.tracked && extra.uid)
                row.tracked.push_back(extra.uid);
            else
                row.plain += extra.count;
        }
        if (row.unknown == total) return row;
        if (row.unknown || row.tracked.size() > 1 || (!row.tracked.empty() && row.plain))
            row.kind = RowKind::Multiple;
        else
            row.kind = row.tracked.empty() ? RowKind::Plain : RowKind::Single;
        return row;
    }

    Row ResolveJewelTooltipRow(int total, std::uint32_t owner, bool verifiedMenu, std::span<const Extra> extras)
    {
        const bool hasUid = std::ranges::any_of(extras, [](const Extra& extra) { return extra.uid != 0; });
        return ResolveTooltipRow(total, owner, verifiedMenu, extras, hasUid);
    }

    std::string Footer(bool player, bool gem, bool multiple, std::string_view gearKey)
    {
        const auto prefix = player ? "메뉴를 닫고" : "가져온 뒤";
        const auto tab = gem ? "스킬 탭" : "장비 탭";
        if (multiple) return std::format("{} {}에서 고르세요", prefix, tab);
        if (!gem && !gearKey.empty()) return std::format("{} {}({})에서 자세히", prefix, tab, gearKey);
        return std::format("{} {}에서 자세히", prefix, tab);
    }

    void AppendFooter(TooltipContent& lines, std::uint32_t owner, bool player, bool gem, bool multiple,
                      std::string_view gearKey)
    {
        if (owner && !lines.empty())
            lines.push_back({Footer(player, gem, multiple, gearKey), 0, 0, true, TooltipLineKind::Footer});
    }

    bool MatchesGemForm(std::uint32_t localForm, std::string_view gemId)
    {
        const auto* form = GemForms::FindPhysical(localForm);
        return form && !gemId.empty() && GemForms::InventoryId(1, *form) == gemId;
    }

    namespace
    {
        const char* GemKindLabel(GemKind kind)
        {
            if (IsAttackGemKind(kind)) return "스킬 젬 · 공격";
            switch (kind) {
                case GemKind::Spell:
                case GemKind::Power: return "스킬 젬 · 주문";
                case GemKind::Aura: return "스킬 젬 · 버프";
                case GemKind::Herald: return "스킬 젬 · 전령";
                case GemKind::Guard: return "스킬 젬 · 가드";
                case GemKind::Trigger: return "메타 젬";
                case GemKind::Support: return "보조 젬";
                default: return "스킬 젬";
            }
        }
    }

    TooltipContent RetiredGemContent(std::string_view name, const GemForms::GemForm& form)
    {
        using enum TooltipLineKind;
        const auto id = GemForms::InventoryId(1, form);
        const auto use = GemForms::ClassifyUse(1, id);
        if (use.reason != GemForms::GemUseReason::Legacy) return {};
        const auto legacy = GemForms::ClassifyUse(0, id);
        // An equippable legacy Support-prefixed gem is the trigger exception in GemForms.
        auto kind = legacy.equip ? GemKind::Unknown : GemKind::Support;
        if (legacy.equip && id.starts_with("Support")) kind = GemKind::Trigger;
        return {{std::string(name), 0, 0, false, Title},
                {GemKindLabel(kind), 0, 0, false, Meta},
                {std::string(GemForms::UseReasonText(use.reason)), 0xff5555ff, 0, false, Requirement}};
    }

    std::uint8_t DisplayGemLevel(std::optional<std::uint8_t> level)
    {
        return std::max<std::uint8_t>(level.value_or(1), 1);
    }

    TooltipContent GemContent(const ItemTooltip& item, RowKind row, GemKind kind, std::string_view description,
                              std::string_view useReason)
    {
        using enum TooltipLineKind;
        auto lines = [&] {
            if (item.gemLevel != 0) return BuildItemTooltipContent(item);
            auto normalized = item;
            normalized.gemLevel = DisplayGemLevel(item.gemLevel);
            return BuildItemTooltipContent(normalized);
        }();
        if (item.unknownInstance || (row != RowKind::Plain && row != RowKind::Single) ||
            lines.empty() || lines.front().kind != Title)
            return lines;

        lines.insert(lines.begin() + 1, {GemKindLabel(kind), 0, 0, false, Meta});
        if (!item.gemLevel) lines.push_back({"젬 레벨 1"});
        // Omission starts with the last Description line, so append help after the sockets.
        for (auto part : description | std::views::split('\n')) {
            std::string_view line{part};
            if (line.ends_with('\r')) line.remove_suffix(1);
            if (!line.empty()) lines.push_back({std::string(line)});
        }
        if (!useReason.empty()) lines.push_back({std::string(useReason), 0xff5555ff, 0, false, Requirement});
        return lines;
    }

    CardContent MultipleContent(const Row& row, std::string name, std::span<const TooltipContent> examples,
                                std::uint32_t owner, bool player, bool gem)
    {
        using enum TooltipLineKind;
        CardContent card;
        auto& result = card.lines;
        result.push_back({std::move(name), 0, 0, false, Title});
        for (const auto& sample : examples) {
            if (card.exampleStarts.size() == std::min(kMaxExamples, row.tracked.size())) break;
            if (sample.empty()) continue;
            card.exampleStarts.push_back(result.size());
            auto heading = sample.front();
            heading.separatorBefore = true;
            heading.kind = Meta;
            result.push_back(std::move(heading));
            // Rolled options distinguish equipment sharing the same base and implicits.
            unsigned shown = 0;
            for (const bool implicits : {false, true}) {
                for (const auto& line : sample) {
                    if (shown == 2) break;
                    const bool representative = implicits ? line.kind == Implicit :
                        line.kind == Prefix || line.kind == Suffix || (gem && line.kind == Description);
                    if (representative) {
                        result.push_back(line);
                        ++shown;
                    }
                }
            }
        }
        const auto examplesEnd = result.size();
        card.hiddenExamples = row.tracked.size() - card.exampleStarts.size();
        if (card.hiddenExamples) result.push_back({std::format("+{}개", card.hiddenExamples)});
        if (row.plain) result.push_back({std::format("옵션 없음 {}개", row.plain)});
        if (row.unknown) result.push_back({std::format("확인하지 못한 {}개", row.unknown)});
        AppendFooter(result, owner, player, gem, true);
        card.trailingLines = result.size() - examplesEnd;
        return card;
    }

    bool OmitLastExample(CardContent& card)
    {
        if (card.exampleStarts.empty()) return false;
        auto& lines = card.lines;
        const auto start = lines.begin() + card.exampleStarts.back();
        card.exampleStarts.pop_back();
        const auto counts = lines.end() - card.trailingLines;
        auto counter = lines.erase(start, counts);
        const auto total = ++card.hiddenExamples;
        if (total > 1) {
            counter->text = std::format("+{}개", total);
        } else {
            lines.insert(counter, {std::format("+{}개", total)});
            ++card.trailingLines;
        }
        return true;
    }

    namespace
    {
        bool overlaps(Rect a, Rect b)
        {
            return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
        }
    }

    bool RegionsMoved(const Geometry& measured, const Geometry& current)
    {
        return TooltipProbe::Moved(measured.card, current.card) || TooltipProbe::Moved(measured.list, current.list) ||
               TooltipProbe::Moved(measured.row, current.row);
    }

    bool NeedsRefit(bool fitted, const Geometry& measured, const Geometry& current)
    {
        return fitted && RegionsMoved(measured, current);
    }

    Placement ChooseTooltipPlacement(const Geometry& g, const Config& cfg, Side previous, double width, double height,
                                     double scale, bool minimum)
    {
        using Mode = Config::TooltipPlacement;
        using Anchor = Config::TooltipAnchor;
        const double gap = 6 * scale;
        const auto align = [](double value, double lo, double hi) { return std::clamp(value, lo, std::max(lo, hi)); };
        const bool right = cfg.tooltipAnchor == Anchor::TopRight || cfg.tooltipAnchor == Anchor::BottomRight;
        const bool bottom = cfg.tooltipAnchor == Anchor::BottomLeft || cfg.tooltipAnchor == Anchor::BottomRight;
        auto fixedX =
            align(right ? g.width - width - cfg.tooltipFixedX * scale : cfg.tooltipFixedX * scale, 0, g.width - width);
        auto fixedY = align(bottom ? g.height - height - cfg.tooltipFixedY * scale : cfg.tooltipFixedY * scale, 0,
                            g.height - height);
        Placement fixed{{fixedX, fixedY, fixedX + width, fixedY + height}, Side::Fixed, g.width, g.height};
        if (cfg.tooltipPlacement == Mode::Fixed) return fixed;
        auto card = g.card;
        if (card && g.list && overlaps(*card, *g.list) && card->top >= g.list->top && g.list->bottom < card->bottom)
            card->top = g.list->bottom;
        // Subtract each occupied rectangle from a candidate region. Edges left after subtraction
        // are also candidates when the aligned card position would cover the list.
        std::vector<Placement> candidates;
        const auto add = [&](Side side, Rect region, double x, double y) {
            region = {std::max(0., region.left), std::max(0., region.top), std::min(g.width, region.right),
                      std::min(g.height, region.bottom)};
            std::vector<Rect> free{region};
            for (auto obstacle : {g.list, card, g.row}) {
                if (!obstacle) continue;
                std::vector<Rect> next;
                for (auto space : free) {
                    if (!overlaps(space, *obstacle)) {
                        next.push_back(space);
                        continue;
                    }
                    for (auto part : {Rect{space.left, space.top, obstacle->left - gap, space.bottom},
                                      Rect{obstacle->right + gap, space.top, space.right, space.bottom},
                                      Rect{space.left, space.top, space.right, obstacle->top - gap},
                                      Rect{space.left, obstacle->bottom + gap, space.right, space.bottom}}) {
                        if (part.right > part.left && part.bottom > part.top) next.push_back(part);
                    }
                }
                free = std::move(next);
            }
            for (auto space : free) {
                double w = space.right - space.left, h = space.bottom - space.top;
                if (w <= 0 || h <= 0) continue;
                const auto left = align(x, space.left, space.right - width);
                const auto top = align(y, space.top, space.bottom - height);
                candidates.push_back({{left, top, left + width, top + height}, side, w, h});
            }
        };
        if (card && cfg.tooltipPlacement != Mode::Row) {
            add(Side::CardRight, {card->right + gap, 0, g.width, g.height}, card->right + gap, card->top);
            add(Side::CardLeft, {0, 0, card->left - gap, g.height}, card->left - gap - width, card->top);
            add(Side::CardAbove, {0, 0, g.width, card->top - gap}, card->left, card->top - gap - height);
        }
        if (g.row && cfg.tooltipPlacement != Mode::Card) {
            auto row = *g.row;
            double x = row.right, y = row.top;
            if (g.cursor && g.cursor->first >= row.left && g.cursor->first <= row.right &&
                g.cursor->second >= row.top && g.cursor->second <= row.bottom) {
                x = g.cursor->first;
                y = g.cursor->second;
            }
            add(Side::RowRight, {x + gap, 0, g.width, g.height}, x + gap, y);
            add(Side::RowLeft, {0, 0, row.left - gap, g.height}, row.left - gap - width, y);
        }
        const auto fits = [&](const Placement& p) { return width <= p.availableWidth && height <= p.availableHeight; };
        const auto isRow = [](Side side) { return side == Side::RowRight || side == Side::RowLeft; };
        for (const bool row : {false, true}) {
            for (const auto& p : candidates)
                if (isRow(p.side) == row && p.side == previous && fits(p)) return p;
            for (const auto& p : candidates)
                if (isRow(p.side) == row && fits(p)) return p;
        }
        const bool hasReference =
            (card && cfg.tooltipPlacement != Mode::Row) || (g.row && cfg.tooltipPlacement != Mode::Card);
        if (!hasReference || minimum) return fixed;
        if (fits(fixed) && std::ranges::none_of(std::array{card, g.list, g.row}, [&](const auto& obstacle) {
                return obstacle && overlaps(*obstacle, fixed.rect);
            }))
            return fixed;
        if (candidates.empty()) {
            // No free rectangle remains. Ask for the minimum content before permitting overlap.
            fixed.availableHeight = 0;
            return fixed;
        }
        return *std::ranges::max_element(candidates, {}, [&](const Placement& p) {
            return std::min(width, p.availableWidth) * std::min(height, p.availableHeight);
        });
    }

    FitAction FitTooltip(const Placement& placement, double width, double height, double maxPixelWidth,
                         std::size_t lineCount, bool minimum)
    {
        const bool tooWide = width > placement.availableWidth + 0.5;
        const bool tooTall = height > placement.availableHeight + 0.5;
        if (minimum || (!tooWide && !tooTall)) return FitAction::Place;
        if (tooWide && placement.availableWidth > 0 &&
            (maxPixelWidth == 0 || placement.availableWidth < maxPixelWidth - 0.5))
            return FitAction::Narrow;
        return lineCount > 2 ? FitAction::Omit : FitAction::Minimum;
    }

    std::size_t NextLineToOmit(const TooltipContent& lines)
    {
        using enum TooltipLineKind;
        for (auto kind : {Footer, Description, Meta, Implicit, Suffix, Prefix, Requirement}) {
            for (auto i = lines.size(); i > 1; --i)
                if (lines[i - 1].kind == kind) return i - 1;
        }
        return lines.size() > 1 ? lines.size() - 1 : lines.size();
    }

    std::uint32_t PageHandshake::Begin(std::uint32_t dom, Time now, std::chrono::steady_clock::duration limit)
    {
        if (!dom || challenge_) return 0;
        if (!++serial_) ++serial_;
        challenge_ = serial_;
        deadline_ = now + limit;
        return challenge_;
    }

    bool PageHandshake::Accept(std::uint32_t challenge, Time received)
    {
        if (!Waiting() || challenge != challenge_ || received >= deadline_) return false;
        ready_ = challenge;
        return true;
    }

    bool PageHandshake::TimedOut(Time now) const
    {
        return Waiting() && now >= deadline_;
    }

    void PageHandshake::Invalidate()
    {
        ready_ = challenge_ = 0;
    }

    unsigned PageHandshake::Retry()
    {
        constexpr unsigned maxRetries = 3;
        return retries_ == maxRetries ? 0 : ++retries_;
    }

    bool InitialDomTimedOut(bool domReady, PageHandshake::Time created, PageHandshake::Time now,
                            std::chrono::steady_clock::duration limit)
    {
        return !domReady && now - created >= limit;
    }

    bool PollSelection(bool targetOpen, bool repliesQueued, bool stackChanged, PageHandshake::Time now,
                       PageHandshake::Time nextRead)
    {
        return targetOpen && (repliesQueued || stackChanged || now >= nextRead);
    }
}
