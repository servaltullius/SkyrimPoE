#include "core/GemHelp.h"

#include <charconv>
#include <cmath>
#include <format>
#include <optional>
#include <string_view>

namespace SkyrimPoE::Core
{
    namespace
    {
        std::optional<double> FindValue(const SkillEffectDefinition& gem, std::uint8_t level, const std::string& key)
        {
            for (const auto& set : gem.statSets) {
                if (key == "@attack") {
                    if (const auto* row = set.GetLevel(level); row && row->baseMultiplier) {
                        return *row->baseMultiplier * 100.0;
                    }
                } else if (set.HasEffectiveStat(level, key)) {
                    return set.GetEffectiveStat(level, key);
                }
            }
            // The reservation and ammunition are the main effect of banners and
            // crossbows. The placed banner or actual shot owns their numeric stats.
            // Keep main-set precedence (including explicit zeroes) and never pull
            // an unrelated stat from a built-in support or replace an @ shortcut.
            if (!key.starts_with('@')) {
                for (const auto& effect : gem.additionalEffects) {
                    if (effect.isSupport) continue;
                    for (const auto& set : effect.statSets)
                        if (set.HasEffectiveStat(level, key)) return set.GetEffectiveStat(level, key);
                }
            }
            if (const auto* row = gem.GetCalculationRow(level)) {
                if (key == "@attack") return row->baseMultiplier * 100.0;
                if (key == "@attackSpeed") return 100.0 + row->attackSpeedMultiplier;
                if (key == "@bowAttack") return row->baseMultiplier * (100.0 + row->attackSpeedMultiplier);
                if (key == "@mana") return row->manaCost;
                if (key == "@spirit") return row->spiritReservationAddition;
            }
            return std::nullopt;
        }

        std::string FormatNumber(double value)
        {
            const double rounded = std::round(value * 100.0) / 100.0;
            return std::format("{:g}", rounded == 0.0 ? 0.0 : rounded);
        }

        template <class Find>
        std::string ExpandToken(std::string_view token, const Find& find)
        {
            const bool negate = token.starts_with('-');
            if (negate) {
                token.remove_prefix(1);
            }
            double divisor = 1.0;
            if (const auto slash = token.rfind('/'); slash != std::string_view::npos) {
                const auto text = token.substr(slash + 1);
                const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), divisor);
                if (error != std::errc{} || end != text.data() + text.size() || !(divisor > 0.0)) {
                    return "?";
                }
                token = token.substr(0, slash);
            }
            const std::optional<double> value = find(std::string(token));
            return value ? FormatNumber((negate ? -*value : *value) / divisor) : "?";
        }

        template <class Find>
        std::string ExpandText(std::string_view rest, const Find& find)
        {
            std::string out;
            while (!rest.empty()) {
                const auto open = rest.find('{');
                const auto close = open == std::string_view::npos ? std::string_view::npos : rest.find('}', open);
                if (close == std::string_view::npos) {
                    out += rest;
                    break;
                }
                out += rest.substr(0, open);
                out += ExpandToken(rest.substr(open + 1, close - open - 1), find);
                rest.remove_prefix(close + 1);
            }
            return out;
        }
    }

    std::string BuildGemHelpText(const SkillEffectDefinition& gem, std::uint8_t level, std::uint8_t quality)
    {
        auto out = ExpandText(gem.helpText, [&](const std::string& key) { return FindValue(gem, level, key); });
        if (quality > 0 && !gem.qualityHelpText.empty()) {
            out += std::format(" 품질 {}%: {}", quality, ExpandText(gem.qualityHelpText,
                [&](const std::string& key) { return std::optional(gem.QualityStat(key, quality)); }));
        }
        if (const auto* row = gem.isSupport && !out.empty() ? gem.GetLevel(level) : nullptr) {
            if (row->costMultiplier > 1.0 + 1e-9) {
                out += std::format(" 비용 ×{}.", FormatNumber(row->costMultiplier));
            }
            if (row->spiritReservationAddition > 0) {
                out += std::format(" 정신력 예약 +{}.", row->spiritReservationAddition);
            }
        }
        return out;
    }

    std::string BuildGemEffectText(const SkillEffectDefinition& gem, std::uint8_t level)
    {
        return ExpandText(gem.effectText, [&](const std::string& key) { return FindValue(gem, level, key); });
    }
}
