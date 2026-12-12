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
            if (const auto* row = gem.GetCalculationRow(level)) {
                if (key == "@attack") return row->baseMultiplier * 100.0;
                if (key == "@bowAttack") return row->baseMultiplier * (100.0 + row->attackSpeedMultiplier);
                if (key == "@mana") return row->manaCost;
            }
            return std::nullopt;
        }

        std::string FormatNumber(double value)
        {
            const double rounded = std::round(value * 100.0) / 100.0;
            return std::format("{:g}", rounded == 0.0 ? 0.0 : rounded);
        }

        std::string ExpandToken(const SkillEffectDefinition& gem, std::uint8_t level, std::string_view token)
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
            const auto value = FindValue(gem, level, std::string(token));
            return value ? FormatNumber((negate ? -*value : *value) / divisor) : "?";
        }
    }

    std::string BuildGemHelpText(const SkillEffectDefinition& gem, std::uint8_t level)
    {
        std::string out;
        std::string_view rest = gem.helpText;
        while (!rest.empty()) {
            const auto open = rest.find('{');
            const auto close = open == std::string_view::npos ? std::string_view::npos : rest.find('}', open);
            if (close == std::string_view::npos) {
                out += rest;
                break;
            }
            out += rest.substr(0, open);
            out += ExpandToken(gem, level, rest.substr(open + 1, close - open - 1));
            rest.remove_prefix(close + 1);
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
}
