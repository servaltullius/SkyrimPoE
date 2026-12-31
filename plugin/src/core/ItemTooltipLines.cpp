#include "core/ItemTooltipLines.h"
#include <cmath>
#include <cstring>
#include <format>

namespace SkyrimPoE::Core
{
    namespace
    {
        using namespace GridInvAPI;
        constexpr std::string_view ellipsis = "…";
        TooltipLine GridLine(std::string_view text, std::uint32_t rgba = 0, unsigned indent = 0)
        {
            TooltipLine out{};
            auto len = std::min(text.size(), sizeof(out.text) - 1);
            if (len < text.size()) {
                len -= ellipsis.size();
                while (len && (static_cast<unsigned char>(text[len]) & 0xc0) == 0x80) --len;
                std::memcpy(out.text + len, ellipsis.data(), ellipsis.size());
            }
            std::memcpy(out.text, text.data(), len);
            out.rgba = rgba;
            out.indent = static_cast<std::uint8_t>(indent);
            return out;
        }
        std::string_view Rarity(std::string_view rarity)
        {
            if (rarity == "magic") return "매직";
            if (rarity == "rare") return "희귀";
            if (rarity == "unique") return "고유";
            return "일반";
        }
    }

    std::string_view Gen1CharmTriggerText(Gen1CharmTrigger trigger)
    {
        using Trigger = Gen1CharmTrigger;
        switch (trigger) {
            case Trigger::Freeze: return "빙결될 때";
            case Trigger::Bleed: return "출혈에 걸릴 때";
            case Trigger::Poison: return "중독될 때";
            case Trigger::Ignite: return "점화될 때";
            case Trigger::Shock: return "감전될 때";
            case Trigger::Stun: return "비틀거릴 때";
            case Trigger::Slow: return "감속될 때";
            case Trigger::FireHit: return "화염 피해에 피격될 때";
            case Trigger::ColdHit: return "냉기 피해에 피격될 때";
            case Trigger::LightningHit: return "번개 피해에 피격될 때";
            case Trigger::ChaosHit: return "카오스 피해에 피격될 때";
            case Trigger::RareOrUniqueKill: return "희귀·고유 몬스터를 처치할 때";
        }
        return {};
    }

    const char* TokenSlotGroupLabelKo(TokenSlotGroup g) noexcept
    {
        switch (g) {
            case TokenSlotGroup::OneHandWeapon:         return "한손 무기";
            case TokenSlotGroup::TwoHandOrRangedWeapon: return "양손·원거리";
            case TokenSlotGroup::Shield:                return "방패";
            case TokenSlotGroup::Helmet:                return "투구";
            case TokenSlotGroup::Body:                  return "갑옷";
            case TokenSlotGroup::Gloves:                return "장갑";
            case TokenSlotGroup::Boots:                 return "신발";
            case TokenSlotGroup::Jewelry:               return "장신구";
            case TokenSlotGroup::Belt:                  return "허리띠";
            case TokenSlotGroup::Jewel:                 return "주얼";
            case TokenSlotGroup::Map:                   return "지도";
            default:                                          return "장비";
        }
    }

    std::uint32_t ItemRarityColor(std::string_view rarity) noexcept
    {
        if (rarity == "magic") return 0x8ab8ffff;
        if (rarity == "rare") return 0xf6d574ff;
        if (rarity == "unique") return 0xe87a38ff;
        return 0xe2dcd0ff;
    }

    std::string_view CurrencyTooltip(Gen1CurrencyAction a) noexcept
    {
        using enum Gen1CurrencyAction;
        switch (a) {
        case Identify: return "봉인 토큰이나 미감정 주얼을 감정합니다.";
        case Transmute: return "일반 장비를 매직으로 바꿉니다.";
        case Augment: return "매직 장비에 옵션 하나를 추가합니다.";
        case Regal: return "매직 장비를 희귀로 바꾸고 옵션 하나를 추가합니다.";
        case Alchemy: return "일반·매직 장비를 희귀로 바꿉니다.";
        case Chaos: return "희귀 장비의 옵션 하나를 교체합니다.";
        case Exalt: return "희귀 장비에 옵션 하나를 추가합니다.";
        case Annul: return "옵션 하나를 제거합니다.";
        case Divine: return "옵션의 수치를 다시 굴립니다.";
        case Chance: return "일반 장비를 고유 장비로 바꾸는 데 도전합니다.";
        case Jeweller: return "스킬 젬의 보조 소켓 수를 늘립니다.";
        case Regret: return "패시브 포인트를 회수합니다.";
        }
        return {};
    }

    namespace
    {
        // 방어 수치들과 막기 확률. 담금질이 다른 개체가 섞였으면 낮은 값과 높은 값을 함께 적는다.
        // 같은 화면에 스카이림의 "방어력"이 보이므로 첫 수치에 PoE를 붙여 가른다.
        std::vector<std::string> DefenceTexts(const nlohmann::json& card, const nlohmann::json& best)
        {
            std::vector<std::string> texts;
            for (auto [key, label] : {std::pair{"armour", "방어도"}, {"evasion", "회피"}, {"energyShield", "에너지 보호막"},
                    {"blockChance", "막기 확률"}}) {
                const double low = card.at("local").value(key, 0.0);
                const double high = best.at("local").value(key, 0.0);
                if (high > 0) texts.push_back(high > low ? std::format("{} {:g}–{:g}", label, low, high) : std::format("{} {:g}", label, high));
            }
            if (!texts.empty()) texts.front().insert(0, "PoE ");
            return texts;
        }

        // 받는 타격에는 스카이림의 방어력이 들어가지 않는다(결정 68). 방패의 방어력은 막아 낸 양을 정하므로 뺀다.
        std::string_view DamageBasisText(const nlohmann::json& card)
        {
            return card.at("local").value("blockChance", 0.0) > 0 ? "" : "내가 받는 피해는 방어력이 아니라 PoE 수치로 계산합니다";
        }

        std::string ArmourScaleText(const nlohmann::json& card, const nlohmann::json& best)
        {
            const auto quality = [](const nlohmann::json& of) { return std::round(of.at("armourScale").value("qualityPct", 0.0)); };
            const double low = quality(card);
            const double high = quality(best);
            auto text = std::format("재질 배율 ×{:.2f}", card.at("armourScale").value("material", 1.0));
            if (high > low) text += std::format(" · 담금질 품질 +{:g}–{:g}%", low, high);
            else if (high > 0) text += std::format(" · 담금질 품질 +{:g}%", high);
            return text;
        }

        constexpr std::uint32_t kUnmetColor = 0xff5555ff;
        constexpr std::string_view kUnmetText = "채울 때까지 수치와 옵션이 꺼집니다";

        // 카드의 key 칸(requirements나 기록 없는 장비의 craftRequirements)에 있는 요구치. 없으면 빈 문자열이다.
        std::string NeedText(const nlohmann::json& card, std::string_view key)
        {
            std::string text;
            const auto needs = card.find(key);
            if (needs == card.end()) return text;
            for (auto [stat, label] : {std::pair{"level", "레벨"}, {"str", "힘"}, {"dex", "민첩"}, {"int", "지능"}}) {
                if (const auto need = needs->value(stat, 0u); need > 0) text += std::format("{}{} {}", text.empty() ? "" : " · ", label, need);
            }
            return text;
        }
    }

    TooltipContent BuildItemTooltipContent(const ItemTooltip& item, bool allowCrafting)
    {
        using enum TooltipLineKind;
        TooltipContent lines;
        const auto Line = [](std::string_view text, std::uint32_t color = 0, std::uint8_t indent = 0,
            TooltipLineKind kind = Description, bool separator = false) {
            return TooltipLineContent{ std::string(text), color, indent, separator, kind };
        };
        if (item.unknownInstance) {
            lines.push_back(Line(item.name, 0, 0, Title));
            lines.push_back(Line("PoE 정보를 확인하지 못함"));
            return lines;
        }
        if (item.equipment) {
            const auto& card = *item.equipment;
            const auto& best = item.bestTempered ? *item.bestTempered : card;
            const bool armour = card.contains("armourScale") && best.contains("armourScale");
            auto rarity = card.at("rarity").get<std::string>();
            auto name = card.at("name").get<std::string>();
            lines.push_back(Line(std::format("[{}] {} · {}", Rarity(rarity), item.name, name), ItemRarityColor(rarity), 0, Title));
            if (item.tracked) {
                lines.push_back(Line(std::format("아이템 레벨 {}", card.at("itemLevel").get<unsigned>()), 0, 0, Meta));
                if (const auto needs = NeedText(card, "requirements"); !needs.empty()) {
                    lines.push_back(Line(std::format("요구치 · {}{}", needs, item.requirementsMet ? "" : " (모자람)"),
                        item.requirementsMet ? 0 : kUnmetColor, 0, Requirement));
                    if (!item.requirementsMet) lines.push_back(Line(kUnmetText, kUnmetColor, 0, Requirement));
                }
                // 옵션 줄이 많아 Grid의 16줄을 넘지 않게 방어 수치는 한 줄로 잇는다.
                if (armour) {
                    std::string defences;
                    for (const auto& text : DefenceTexts(card, best)) defences += (defences.empty() ? "" : " · ") + text;
                    lines.push_back(Line(defences));
                    if (const auto basis = DamageBasisText(card); !basis.empty()) lines.push_back(Line(basis));
                    lines.push_back(Line(ArmourScaleText(card, best)));
                }
            }
            for (auto field : {"implicit", "affixes"}) {
                bool first = true;
                for (const auto& row : card.at(field)) {
                    const auto label = row.contains("type") ? (row.at("type") == "prefix" ? "접두" : "접미") : "고정";
                    auto text = row.value("textKo", std::string{});
                    if (text.empty()) text = row.at("text").is_string() ? row.at("text").get<std::string>() : "알 수 없는 속성";
                    if (std::string_view(field) == "implicit" && !row.value("rollable", true)) text += " (효과 미적용)";
                    lines.push_back(Line(std::format("{} · {}", label, text), 0, 1,
                        !row.contains("type") ? Implicit : row.at("type") == "prefix" ? Prefix : Suffix, first));
                    first = false;
                }
            }
            if (!item.tracked) {
                lines.push_back(Line(allowCrafting && item.owned ? "PoE 옵션 없음 · 화폐로 제작 가능" : "PoE 옵션 없음"));
                const auto& local = card.at("local");
                for (const auto& text : DefenceTexts(card, best)) lines.push_back(Line(text));
                if (armour) {
                    if (const auto basis = DamageBasisText(card); !basis.empty()) lines.push_back(Line(basis));
                    lines.push_back(Line(ArmourScaleText(card, best)));
                }
                if (local.value("weaponPhysMax", 0.0) > 0) lines.push_back(Line(std::format("물리 피해 {:g}–{:g}",
                    local.value("weaponPhysMin", 0.0), local.value("weaponPhysMax", 0.0))));
                if (const auto needs = item.owned ? NeedText(card, "craftRequirements") : std::string{}; !needs.empty()) {
                    // "요구치 감소" 옵션이 붙으면 실제 요구치가 더 낮아 바로 채워질 수 있다.
                    const std::uint32_t color = item.requirementsMet ? 0 : kUnmetColor;
                    lines.push_back(Line(std::format("화폐를 쓰면 {} 필요{}", needs, item.requirementsMet ? "" : " (모자람)"),
                        color, 0, Requirement));
                    if (!item.requirementsMet) lines.push_back(Line(kUnmetText, color, 0, Requirement));
                }
            }
        } else if (!item.name.empty()) {
            lines.push_back(Line(item.name, 0, 0, Title));
        }
        if (item.untrackedEquipment) lines.push_back(Line("PoE 옵션 없음"));
        if (item.currency) lines.push_back(Line(CurrencyTooltip(*item.currency)));
        if (item.token) {
            lines.push_back(Line(std::format("{} · {}등급 · {}", TokenSlotGroupLabelKo(item.token->slot),
                item.token->tier, item.token->rarity == ItemRarity::Rare ? "희귀" : "매직")));
            lines.push_back(Line("감정하면 장비를 얻습니다."));
        }
        if (item.gemLevel) lines.push_back(Line(std::format("젬 레벨 {}", *item.gemLevel)));
        if (item.socketCount) lines.push_back(Line(std::format("보조 소켓 {}칸", *item.socketCount)));
        for (const auto& name : item.socketedNames) lines.push_back(Line(name, 0, 1));
        if (item.uncutLevel) lines.push_back(Line(std::format("레벨 {} · 스킬 탭에서 젬을 새기거나 강화합니다.", *item.uncutLevel)));
        if (const auto* charm = item.charm) {
            lines.push_back(Line(std::format("{} 발동 · {:g}초 · 충전 {}/{} 사용", Gen1CharmTriggerText(charm->trigger),
                charm->durationSec, charm->chargesUsed, charm->chargesMax)));
        }
        if (item.charmSlots) lines.push_back(Line(std::format("호신부 {}칸", *item.charmSlots)));
        if (item.uniqueToken) lines.push_back(Line("고유 봉인 토큰 · 고유 장비 감정은 아직 열리지 않았습니다."));
        if (item.unidentifiedJewel) lines.push_back(Line("미감정 · 장비 탭에서 감정"));
        return lines;
    }

    std::vector<GridInvAPI::TooltipLine> BuildItemTooltipLines(const ItemTooltip& item, std::string_view gearKey)
    {
        using namespace GridInvAPI;
        const auto content = BuildItemTooltipContent(item);
        const auto contentCount = content.size();
        const auto count = contentCount > kMaxTooltipLines ? kMaxTooltipLines - 1 : contentCount;
        std::vector<TooltipLine> lines;
        for (std::size_t i = 0; i < count; ++i) {
            // Grid has always left separatorBefore at zero.
            lines.push_back(GridLine(content[i].text, content[i].rgba, content[i].indent));
        }
        if (contentCount > kMaxTooltipLines) {
            lines.push_back(GridLine(std::format("…외 {}줄(장비 탭)", contentCount - count)));
        } else if ((item.equipment || item.untrackedEquipment) && count < kMaxTooltipLines) {
            lines.push_back(GridLine(gearKey.empty() ? "자세한 것은 장비 탭" : std::format("자세한 것은 장비 탭({})", gearKey)));
        }
        return lines;
    }
}
