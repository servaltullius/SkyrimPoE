#include "core/Gen1ItemPack.h"
#include "core/ItemDisplayName.h"
#include "core/UncutGems.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace SkyrimPoE::Core
{
    namespace
    {
        using Json = nlohmann::json;
        using namespace std::literals;

        constexpr std::array kFamilies{
            "OneHandMelee"sv, "TwoHandMelee"sv, "Bow"sv, "Crossbow"sv, "Staff"sv,
            "Shield"sv, "Helmet"sv, "Body"sv, "Gloves"sv, "Boots"sv,
            "Amulet"sv, "Ring"sv, "Belt"sv, "Jewel"sv
        };
        constexpr std::array kSkyrimDefences{ "heavy"sv, "light"sv, "clothing"sv };
        constexpr std::array kDefenceValues{ "armour"sv, "evasion"sv, "energyShield"sv };
        constexpr std::array kItemClasses{ "equipment"sv, "jewel"sv };
        constexpr std::array kAffixTypes{ "prefix"sv, "suffix"sv };
        constexpr std::array kLineScopes{ "local"sv, "global"sv };
        constexpr std::array kActions{
            "identify"sv, "transmute"sv, "augment"sv, "regal"sv, "alchemy"sv, "chaos"sv,
            "exalt"sv, "annul"sv, "divine"sv, "chance"sv, "jeweller"sv, "regret"sv
        };
        constexpr std::array kCharmTriggers{
            "freeze"sv, "bleed"sv, "poison"sv, "ignite"sv, "shock"sv, "stun"sv, "slow"sv,
            "fireHit"sv, "coldHit"sv, "lightningHit"sv, "chaosHit"sv, "rareOrUniqueKill"sv
        };
        constexpr std::array kCharmEffectKinds{
            "immuneFreeze"sv, "immuneBleed"sv, "immunePoison"sv, "immuneIgnite"sv, "immuneShock"sv,
            "cannotBeStunned"sv, "ignoreSlows"sv, "fireResist"sv, "coldResist"sv, "lightningResist"sv,
            "chaosResist"sv, "itemRarity"sv
        };

        [[noreturn]] void Invalid(std::string_view field)
        {
            throw std::invalid_argument("Invalid item pack field: " + std::string(field));
        }

        template <class Enum, std::size_t N>
        Enum ReadEnum(std::string_view value, const std::array<std::string_view, N>& names,
            std::string_view field)
        {
            const auto it = std::ranges::find(names, value);
            if (it == names.end()) {
                Invalid(field);
            }
            return static_cast<Enum>(it - names.begin());
        }

        const Json& Array(const Json& value, std::string_view field)
        {
            if (!value.is_array()) {
                Invalid(field);
            }
            return value;
        }

        const Json& Object(const Json& value, std::string_view field)
        {
            if (!value.is_object()) {
                Invalid(field);
            }
            return value;
        }

        std::string NonemptyString(const Json& value, std::string_view field)
        {
            auto result = value.get<std::string>();
            if (result.empty()) {
                Invalid(field);
            }
            return result;
        }

        std::vector<std::string> ReadTags(const Json& value, std::string_view field, bool allowEmptyList)
        {
            const auto& array = Array(value, field);
            if (!allowEmptyList && array.empty()) {
                Invalid(field);
            }
            std::vector<std::string> tags;
            for (const auto& tag : array) {
                tags.push_back(NonemptyString(tag, field));
            }
            return tags;
        }

        std::string ReadNameText(const Json& value, std::string_view field)
        {
            auto name = NonemptyString(value, field);
            // Match Python strip() for whitespace code points that are valid display-name bytes.
            constexpr std::array spaces{ " "sv, "\u0085"sv, "\u00A0"sv, "\u1680"sv, "\u2000"sv,
                "\u2001"sv, "\u2002"sv, "\u2003"sv, "\u2004"sv, "\u2005"sv, "\u2006"sv, "\u2007"sv,
                "\u2008"sv, "\u2009"sv, "\u200A"sv, "\u2028"sv, "\u2029"sv, "\u202F"sv, "\u205F"sv, "\u3000"sv };
            if (!IsValidUtf8DisplayName(name) || std::ranges::any_of(spaces, [&name](std::string_view space) {
                    return name.starts_with(space) || name.ends_with(space);
                })) {
                Invalid(field);
            }
            return name;
        }

        void ReadSourceHashes(const Json& value)
        {
            const auto& hashes = Object(value, "sourceSha256");
            if (hashes.empty()) {
                Invalid("sourceSha256");
            }
            for (const auto& [path, hash] : hashes.items()) {
                const auto text = path.empty() || !hash.is_string() ? std::string{} : hash.get<std::string>();
                if (text.size() != 64 || !std::ranges::all_of(text, [](char c) {
                        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                    })) {
                    Invalid("sourceSha256");
                }
            }
        }

        bool IsTieredAction(Gen1CurrencyAction action) noexcept
        {
            return action == Gen1CurrencyAction::Transmute || action == Gen1CurrencyAction::Augment ||
                action == Gen1CurrencyAction::Regal || action == Gen1CurrencyAction::Chaos ||
                action == Gen1CurrencyAction::Exalt;
        }

        std::string ReadId(const Json& row, std::string_view prefix)
        {
            auto id = row.at("id").get<std::string>();
            if (!IsGen1ItemContentId(id) || !id.starts_with(prefix)) {
                Invalid("id " + id);
            }
            return id;
        }

        std::uint32_t ReadUInt(const Json& value, std::string_view field,
            std::uint32_t min = 0, std::uint32_t max = std::numeric_limits<std::uint32_t>::max())
        {
            if (!value.is_number_integer() ||
                (!value.is_number_unsigned() && value.get<std::int64_t>() < 0)) {
                Invalid(field);
            }
            const auto number = value.get<std::uint64_t>();
            if (number < min || number > max) {
                Invalid(field);
            }
            return static_cast<std::uint32_t>(number);
        }

        double ReadNumber(const Json& value, std::string_view field, double min = 0)
        {
            if (!value.is_number()) {
                Invalid(field);
            }
            const auto number = value.get<double>();
            if (!std::isfinite(number) || number < min) {
                Invalid(field);
            }
            return number;
        }

        double ReadChance(const Json& row, const char* field)
        {
            const auto number = ReadNumber(row.at(field), field);
            if (number > 1) {
                Invalid(field);
            }
            return number;
        }

        unsigned Decimals(double value)
        {
            if (std::trunc(value) == value) {
                return 0;
            }
            // The shortest fixed representation preserves small decimal endpoints without
            // counting the extra digits of their binary approximation.
            std::array<char, 350> text;
            const auto result = std::to_chars(text.data(), text.data() + text.size(),
                value, std::chars_format::fixed);
            const auto point = std::find(text.data(), result.ptr, '.');
            return point == result.ptr ? 0 : static_cast<unsigned>(result.ptr - point - 1);
        }

        std::vector<Gen1ItemLine> ReadLines(const Json& value, std::size_t maxRanges, bool requireText = false)
        {
            std::vector<Gen1ItemLine> lines;
            std::size_t count = 0;
            for (const auto& row : Array(value, "lines")) {
                const auto text = requireText ? NonemptyString(row.at("text"), "text") : row.value("text", std::string{});
                Gen1ItemLine line{
                    NonemptyString(row.at("template"), "template"), {}, text,
                    ReadEnum<Gen1LineScope>(row.value("scope", std::string("global")), kLineScopes, "scope"),
                    row.value("statKey", std::string{}), row.value("templateKo", std::string{})
                };
                for (const auto& range : Array(row.at("ranges"), "ranges")) {
                    if (Array(range, "range").size() != 2 || ++count > maxRanges) {
                        Invalid("range count or endpoints");
                    }
                    const auto lo = ReadNumber(range[0], "minimum", -std::numeric_limits<double>::max());
                    const auto hi = ReadNumber(range[1], "maximum", lo);
                    line.ranges.push_back({ lo, hi, std::max(Decimals(lo), Decimals(hi)) });
                }
                lines.push_back(std::move(line));
            }
            return lines;
        }

        Gen1Requirements ReadRequirements(const Json& row)
        {
            return {
                ReadUInt(row.at("level"), "req.level", 1),
                ReadUInt(row.at("str"), "req.str"),
                ReadUInt(row.at("dex"), "req.dex"),
                ReadUInt(row.at("int"), "req.int")
            };
        }

        Gen1WeaponValues ReadWeaponValues(const Json& row)
        {
            const auto lo = ReadNumber(row.at("physMin"), "physMin");
            return {
                lo, ReadNumber(row.at("physMax"), "physMax", lo),
                ReadNumber(row.at("critChance"), "critChance"),
                ReadNumber(row.at("attackRate"), "attackRate")
            };
        }

        std::optional<std::string> ReadNameKo(const Json& row)
        {
            const auto& value = row.at("nameKo");
            return value.is_null() ? std::nullopt : std::optional{ NonemptyString(value, "nameKo") };
        }

        Gen1ItemBase ReadBase(const Json& row)
        {
            Gen1ItemBase base{
                ReadId(row, "base."),
                ReadEnum<Gen1ItemFamily>(row.at("family").get<std::string>(), kFamilies, "family"),
                {},
                ReadNumber(row.at("armour"), "armour"),
                ReadNumber(row.at("evasion"), "evasion"),
                ReadNumber(row.at("energyShield"), "energyShield"),
                ReadNumber(row.at("blockChance"), "blockChance"),
                ReadWeaponValues(row),
                ReadRequirements(row.at("req")),
                ReadLines(row.at("implicitLines"), kMaxGen1ImplicitValues),
                std::nullopt,
                ReadTags(row.at("tags"), "tags", false),
                ReadUInt(row.at("dropLevel"), "dropLevel", 1),
                ReadNameKo(row),
                NonemptyString(row.at("nameEn"), "nameEn")
            };
            if (const auto reload = row.find("reloadMs"); reload != row.end()) {
                if (base.family != Gen1ItemFamily::Crossbow) Invalid("reloadMs");
                base.reloadMs = ReadUInt(*reload, "reloadMs");
            }
            if (const auto penalty = row.find("armourMovementPenaltyPct"); penalty != row.end()) {
                const double value = ReadNumber(*penalty, "armourMovementPenaltyPct");
                const bool body = base.family == Gen1ItemFamily::Body && (value == 3 || value == 4 || value == 5);
                const bool shield = base.family == Gen1ItemFamily::Shield && (value == 1.5 || value == 3);
                if (!body && !shield) Invalid("armourMovementPenaltyPct");
                base.armourMovementPenaltyPct = value;
            }
            for (const auto& tag : Array(row.at("skyrimDefence"), "skyrimDefence")) {
                const auto defence = ReadEnum<Gen1Defence>(tag.get<std::string>(), kSkyrimDefences, "skyrimDefence");
                if (std::ranges::find(base.skyrimDefence, defence) != base.skyrimDefence.end()) {
                    Invalid("duplicate skyrimDefence");
                }
                base.skyrimDefence.push_back(defence);
            }
            const auto slots = row.find("charmSlots");
            if (base.family == Gen1ItemFamily::Belt) {
                if (slots == row.end() || Array(*slots, "charmSlots").size() != 2) {
                    Invalid("charmSlots");
                }
                const auto lo = ReadUInt((*slots)[0], "charmSlots minimum", 1, 3);
                const auto hi = ReadUInt((*slots)[1], "charmSlots maximum", lo, 3);
                base.charmSlots = { { static_cast<std::uint8_t>(lo), static_cast<std::uint8_t>(hi) } };
                // The charm slot count must be the one the implicit line shows.
                const auto slotLines = std::ranges::count_if(base.implicitLines, [&](const Gen1ItemLine& line) {
                    return line.textTemplate == "Has # Charm Slot" && line.ranges.size() == 1 &&
                        line.ranges.front().min == lo && line.ranges.front().max == hi;
                });
                if (slotLines != 1) {
                    Invalid("charmSlots implicit line");
                }
            } else if (slots != row.end() && !slots->is_null()) {
                Invalid("charmSlots on non-belt base");
            }
            return base;
        }

        Gen1Affix ReadAffix(const Json& row)
        {
            Gen1Affix affix{
                ReadId(row, "affix."),
                ReadEnum<Gen1ItemClass>(row.at("domain").get<std::string>(), kItemClasses, "domain"),
                ReadEnum<Gen1AffixType>(row.at("type").get<std::string>(), kAffixTypes, "type"),
                NonemptyString(row.at("group"), "group"),
                ReadUInt(row.at("level"), "level", 1),
                ReadTags(row.at("weightKey"), "weightKey", false),
                {},
                ReadTags(row.at("addTags"), "addTags", true),
                ReadLines(row.at("lines"), kMaxGen1AffixValues, true),
                ReadUInt(row.at("tier"), "tier", 1),
                row.at("rollable").get<bool>(),
                ReadNameText(row.at("nameKo"), "affix.nameKo"),
                ReadNameText(row.at("nameEn"), "affix.nameEn")
            };
            const auto& weights = Array(row.at("weightVal"), "weightVal");
            if (weights.empty() || weights.size() != affix.weightKey.size() || affix.lines.empty()) {
                Invalid("affix weights or lines");
            }
            for (const auto& weight : weights) {
                affix.weightVal.push_back(static_cast<std::uint8_t>(ReadUInt(weight, "weightVal", 0, 1)));
            }
            return affix;
        }

        Gen1LocalizedName ReadNameFormat(const Json& formats, const char* field, unsigned arguments)
        {
            const auto& row = formats.at(field);
            Gen1LocalizedName format{ ReadNameText(row.at("textKo"), field), ReadNameText(row.at("textEn"), field) };
            for (std::string_view text : { std::string_view(format.textKo), std::string_view(format.textEn) }) {
                unsigned used = 0;
                for (auto pos = text.find_first_of("{}"); pos != text.npos; pos = text.find_first_of("{}")) {
                    text.remove_prefix(pos);
                    if (text.size() < 3 || text[0] != '{' || text[2] != '}' ||
                        text[1] < '0' || text[1] >= static_cast<char>('0' + arguments)) {
                        Invalid(field);
                    }
                    const auto bit = 1u << (text[1] - '0');
                    if (used & bit) Invalid(field);
                    used |= bit;
                    text.remove_prefix(3);
                }
                if (used != (1u << arguments) - 1) Invalid(field);
            }
            return format;
        }

        std::vector<Gen1RareNameWord> ReadRareWords(const Json& names, const char* field,
            const std::unordered_set<std::string>& tags)
        {
            std::vector<Gen1RareNameWord> words;
            for (const auto& row : Array(names.at(field), field)) {
                auto& word = words.emplace_back();
                word.text = { ReadNameText(row.at("textKo"), field), ReadNameText(row.at("textEn"), field) };
                bool positive = false;
                for (const auto& pair : Array(row.at("spawnWeights"), "spawnWeights")) {
                    if (!pair.is_array() || pair.size() != 2) Invalid("spawnWeights");
                    auto tag = NonemptyString(pair[0], "spawnWeights tag");
                    if (!tags.contains(tag) || word.WeightFor(tag)) Invalid("spawnWeights tag " + tag);
                    const auto weight = ReadUInt(pair[1], "spawnWeights weight");
                    positive = positive || weight > 0;
                    word.spawnWeights.emplace_back(std::move(tag), weight);
                }
                if (!positive) Invalid("spawnWeights");
            }
            return words;
        }

        Gen1CurrencyDefinition ReadCurrency(const Json& row)
        {
            Gen1CurrencyDefinition currency{
                ReadId(row, "currency."),
                ReadEnum<Gen1CurrencyAction>(row.at("action").get<std::string>(), kActions, "action"),
                std::nullopt,
                std::nullopt,
                ReadUInt(row.at("dropLevel"), "dropLevel", 1),
                ReadUInt(row.at("stackSize"), "stackSize", 1),
                ReadNameKo(row),
                NonemptyString(row.at("nameEn"), "nameEn"),
                NonemptyString(row.at("baseItemTypeId"), "baseItemTypeId")
            };
            if (const auto minimum = row.find("minModLevel"); minimum != row.end() && !minimum->is_null()) {
                if (!IsTieredAction(currency.action)) {
                    Invalid("minModLevel on non-tiered currency");
                }
                currency.minModLevel = ReadUInt(*minimum, "minModLevel", 1);
            }
            const auto target = row.find("targetSockets");
            if (currency.action == Gen1CurrencyAction::Jeweller) {
                if (target == row.end()) {
                    Invalid("targetSockets");
                }
                currency.targetSockets = static_cast<std::uint8_t>(ReadUInt(*target, "targetSockets", 3, 5));
            } else if (target != row.end() && !target->is_null()) {
                Invalid("targetSockets on non-jeweller currency");
            }
            return currency;
        }

        Gen1CharmDefinition ReadCharm(const Json& row)
        {
            const auto& effect = Object(row.at("effect"), "charm effect");
            Gen1CharmDefinition charm{
                .id = ReadId(row, "charm."),
                .nameEn = NonemptyString(row.at("nameEn"), "charm nameEn"),
                .nameKo = ReadNameKo(row),
                .baseItemTypeId = NonemptyString(row.at("baseItemTypeId"), "charm baseItemTypeId"),
                .dropLevel = ReadUInt(row.at("dropLevel"), "charm dropLevel", 1),
                .trigger = ReadEnum<Gen1CharmTrigger>(row.at("trigger").get<std::string>(), kCharmTriggers,
                    "charm trigger"),
                .durationSec = ReadNumber(row.at("durationSec"), "charm durationSec"),
                .chargesUsed = ReadUInt(row.at("chargesUsed"), "charm chargesUsed"),
                .chargesMax = ReadUInt(row.at("chargesMax"), "charm chargesMax"),
                .buffText = NonemptyString(row.at("buffText"), "charm buffText"),
                .effect = {
                    ReadEnum<Gen1CharmEffectKind>(effect.at("kind").get<std::string>(), kCharmEffectKinds,
                        "charm effect kind"),
                    ReadNumber(effect.at("value"), "charm effect value")
                }
            };
            if (charm.durationSec == 0) {
                Invalid("charm durationSec must be positive");
            }
            if (charm.chargesUsed > charm.chargesMax) {
                Invalid("charm chargesUsed exceeds chargesMax");
            }
            return charm;
        }

        std::array<double, 7> ReadWeights(const Json& rules, const char* field, unsigned min, unsigned max)
        {
            const auto& row = Object(rules.at(field), field);
            std::array<double, 7> weights{};
            if (row.size() != max - min + 1) {
                Invalid(field);
            }
            double total = 0;
            for (auto count = min; count <= max; ++count) {
                weights[count] = ReadNumber(row.at(std::to_string(count)), field);
                total += weights[count];
            }
            if (!std::isfinite(total) || total <= 0) {
                Invalid(field);
            }
            return weights;
        }

        Gen1LootRules ReadLootRules(const Json& rules)
        {
            const auto& row = rules.at("lootDrop");
            const auto& uncut = rules.at("uncutGemDrops");
            constexpr auto maxPasses = std::numeric_limits<std::uint8_t>::max();
            Gen1LootRules loot{
                .maxQuantityBonusPct = ReadNumber(row.at("maxQuantityBonusPct"), "maxQuantityBonusPct"),
                .maxRarityBonusPct = ReadNumber(row.at("maxRarityBonusPct"), "maxRarityBonusPct"),
                .magicMonsterMultiplier = ReadNumber(row.at("magicMonsterMultiplier"), "magicMonsterMultiplier", 1),
                .rareMonsterMultiplier = ReadNumber(row.at("rareMonsterMultiplier"), "rareMonsterMultiplier", 1),
                .normalPasses = ReadUInt(row.at("normalPasses"), "normalPasses", 1, maxPasses),
                .bossOrRarePasses = ReadUInt(row.at("bossOrRarePasses"), "bossOrRarePasses", 1, maxPasses),
                .dragonPasses = ReadUInt(row.at("dragonPasses"), "dragonPasses", 1, maxPasses),
                .extraPassMultiplier = ReadNumber(row.at("extraPassMultiplier"), "extraPassMultiplier"),
                .bossOrRareTokenRarityMultiplier = ReadNumber(row.at("bossOrRareTokenRarityMultiplier"),
                    "bossOrRareTokenRarityMultiplier"),
                .rareTokenChanceCap = ReadChance(row, "rareTokenChanceCap"),
                .bossOrRareUniqueMultiplier = ReadNumber(row.at("bossOrRareUniqueMultiplier"),
                    "bossOrRareUniqueMultiplier"),
                .dragonUniqueMultiplier = ReadNumber(row.at("dragonUniqueMultiplier"), "dragonUniqueMultiplier"),
                .uniqueChanceCap = ReadChance(row, "uniqueChanceCap"),
                .jewelChance = ReadChance(row, "jewelChance"),
                .jewelChanceCap = ReadChance(row, "jewelChanceCap"),
                .uncutChance = ReadChance(uncut, "chance"),
                .uncutChanceCap = ReadChance(uncut, "chanceCap"),
                .uncutMonsterLevelAtMax = ReadUInt(uncut.at("monsterLevelAtMax"), "monsterLevelAtMax", 1),
            };
            constexpr std::array names{ "skill", "support", "spirit" };
            constexpr std::array minima{ kMinUncutSkillLevel, kMinUncutSupportLevel, kMinUncutSpiritLevel };
            constexpr std::array maxima{ kMaxUncutSkillLevel, kMaxUncutSupportLevel, kMaxUncutSpiritLevel };
            bool hasWeight = false;
            for (std::size_t i = 0; i < names.size(); ++i) {
                const auto& kind = uncut.at("kinds").at(names[i]);
                const auto min = ReadUInt(kind.at("minLevel"), "uncut minLevel", minima[i], maxima[i]);
                const auto max = ReadUInt(kind.at("maxLevel"), "uncut maxLevel", min, maxima[i]);
                loot.uncutKinds[i] = {
                    ReadUInt(kind.at("weight"), "uncut weight"),
                    static_cast<int>(min), static_cast<int>(max),
                    static_cast<int>(ReadUInt(kind.at("levelSpread"), "uncut levelSpread", 0, max - min))
                };
                hasWeight |= loot.uncutKinds[i].weight != 0;
            }
            if (!hasWeight) {
                Invalid("uncut weights");
            }
            return loot;
        }

        Gen1ItemRules ReadRules(const Json& row, const std::map<std::string, Gen1CharmDefinition, std::less<>>& charms)
        {
            Gen1ItemRules rules{
                ReadWeights(row, "rareModCountWeights", 4, 6),
                ReadWeights(row, "jewelRareModCountWeights", 3, 4),
                ReadWeights(row, "magicModCountWeights", 1, 2),
                ReadUInt(row.at("alchemyModCount"), "alchemyModCount", 1, 4),
                ReadNumber(row.at("tierWeightBase"), "tierWeightBase", 1),
                ReadChance(row, "chanceUniqueChance"),
                {},
                ReadChance(row, "affixRequiredLevelRatio"),
                {},
                {},
                ReadLootRules(row)
            };
            if (Object(row.at("tokenTierItemLevel"), "tokenTierItemLevel").size() != rules.tokenTierItemLevel.size()) {
                Invalid("tokenTierItemLevel");
            }
            for (std::size_t i = 0; i < rules.tokenTierItemLevel.size(); ++i) {
                rules.tokenTierItemLevel[i] = ReadUInt(row.at("tokenTierItemLevel").at(std::to_string(i + 1)),
                    "tokenTierItemLevel", 1);
            }
            for (const auto& [id, weight] : Object(row.at("currencyDropWeights"), "currencyDropWeights").items()) {
                if (!IsGen1ItemContentId(id) || !id.starts_with("currency.")) {
                    Invalid("currencyDropWeights ID " + id);
                }
                rules.currencyDropWeights.emplace(id, ReadUInt(weight, "currencyDropWeights weight"));
            }
            const auto& charmWeights = Object(row.at("charmDropWeights"), "charmDropWeights");
            if (charmWeights.size() != charms.size()) {
                Invalid("charmDropWeights must cover every charm ID");
            }
            bool hasCharmWeight = false;
            for (const auto& [id, weight] : charmWeights.items()) {
                if (!charms.contains(id)) {
                    Invalid("charmDropWeights unknown ID " + id);
                }
                const auto value = ReadUInt(weight, "charmDropWeights weight");
                rules.charmDropWeights.emplace(id, value);
                hasCharmWeight |= value != 0;
            }
            if (!charms.empty() && !hasCharmWeight) {
                Invalid("charmDropWeights must include a positive weight");
            }
            return rules;
        }

        template <class Map, class Parse>
        void ReadRows(Map& out, const Json& value, const char* field, Parse parse)
        {
            for (const auto& source : Array(value, field)) {
                auto row = parse(source);
                const auto id = row.id;
                if (!out.emplace(id, std::move(row)).second) {
                    Invalid("duplicate " + id);
                }
            }
        }

        template <class Map>
        const typename Map::mapped_type* Find(const Map& map, std::string_view id) noexcept
        {
            const auto it = map.find(id);
            return it == map.end() ? nullptr : &it->second;
        }
    }

    bool Gen1ItemPack::LoadFromFile(const std::filesystem::path& path, std::string* error)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            if (error) {
                *error = "Could not open item pack";
            }
            return false;
        }
        std::ostringstream text;
        text << file.rdbuf();
        return LoadFromJsonString(text.str(), error);
    }

    bool Gen1ItemPack::LoadFromJsonString(std::string_view jsonText, std::string* error)
    {
        try {
            const auto root = Json::parse(jsonText);
            const auto& meta = root.at("meta");
            if (meta.at("schema") != "skyrimpoe.items" || meta.at("game") != "poe2" ||
                ReadUInt(meta.at("schemaVersion"), "schemaVersion") != 5 ||
                ReadUInt(meta.at("contentGeneration"), "contentGeneration") != 1) {
                Invalid("meta");
            }
            for (const char* field : { "gameVersion", "pobVersion", "extractorVersion" }) {
                NonemptyString(meta.at(field), field);
            }
            ReadSourceHashes(meta.at("sourceSha256"));

            Gen1ItemPack next;
            ReadRows(next.bases_, root.at("bases"), "bases", ReadBase);
            ReadRows(next.affixes_, root.at("affixes"), "affixes", ReadAffix);
            ReadRows(next.currencies_, root.at("currencies"), "currencies", ReadCurrency);
            ReadRows(next.charms_, root.at("charms"), "charms", ReadCharm);
            next.rules_ = ReadRules(root.at("rules"), next.charms_);
            std::unordered_set<std::string> nameTags{ "default" };
            for (const auto& [id, base] : next.bases_) {
                nameTags.insert(base.tags.begin(), base.tags.end());
            }
            const auto& names = root.at("names");
            const auto& formats = names.at("formats");
            next.names_ = {
                ReadNameFormat(formats, "magicPrefix", 2), ReadNameFormat(formats, "magicSuffix", 2),
                ReadNameFormat(formats, "magicPrefixSuffix", 3), ReadNameFormat(formats, "rareTwoWord", 2),
                ReadRareWords(names, "rarePrefixes", nameTags), ReadRareWords(names, "rareSuffixes", nameTags)
            };
            if (next.names_.rareTwoWord.textKo != "{0} {1}" || next.names_.rareTwoWord.textEn != "{0} {1}") {
                Invalid("rareTwoWord");
            }

            const auto& curves = root.at("curves");
            for (const auto& [name, row] : Object(curves.at("defence"), "defence").items()) {
                const auto family = ReadEnum<Gen1ItemFamily>(name, kFamilies, "defence family");
                for (std::size_t i = 0; i < kDefenceValues.size(); ++i) {
                    const auto& values = Array(row.at(std::string(kDefenceValues[i])), "defence curve");
                    if (values.size() != kCurveLevels) {
                        Invalid("defence curve length");
                    }
                    auto& curve = next.defence_[{ family, static_cast<Gen1Defence>(i) }];
                    for (std::size_t level = 0; level < curve.size(); ++level) {
                        const auto& point = values[level];
                        if (point.is_null()) {
                            continue;
                        }
                        auto baseId = point.at("baseId").get<std::string>();
                        const auto* base = next.FindBase(baseId);
                        const auto defence = static_cast<Gen1Defence>(i);
                        const auto value = ReadNumber(point.at("value"), "defence curve value");
                        if (!base || base->family != family || base->req.level > level + 1 ||
                            base->skyrimDefence.size() != 1 || base->skyrimDefence.front() != defence ||
                            value <= 0) {
                            Invalid("defence curve base " + baseId);
                        }
                        const std::array baseValues{ base->armour, base->evasion, base->energyShield };
                        if (value != baseValues[i] || std::ranges::count_if(baseValues, [](double n) { return n > 0; }) != 1) {
                            Invalid("defence curve value for " + baseId);
                        }
                        curve[level] = Gen1DefenceCurvePoint{ std::move(baseId), value };
                    }
                }
            }
            for (const auto& [name, values] : Object(curves.at("weapons"), "weapons").items()) {
                const auto family = ReadEnum<Gen1ItemFamily>(name, kFamilies, "weapon family");
                if (Array(values, "weapon curve").size() != kCurveLevels) {
                    Invalid("weapon curve length");
                }
                auto& curve = next.weapons_[family];
                for (std::size_t level = 0; level < curve.size(); ++level) {
                    const auto& point = values[level];
                    if (!point.is_null()) {
                        auto baseId = point.at("baseId").get<std::string>();
                        const auto* base = next.FindBase(baseId);
                        const auto weapon = ReadWeaponValues(point);
                        const auto req = ReadRequirements(point.at("req"));
                        if (!base || base->family != family || req.level > level + 1 || req != base->req ||
                            weapon.physMax <= 0 || weapon != base->weapon) {
                            Invalid("weapon curve base or values for " + baseId);
                        }
                        curve[level] = Gen1WeaponCurvePoint{ std::move(baseId), weapon, req };
                    }
                }
            }
            *this = std::move(next);
            if (error) {
                error->clear();
            }
            return true;
        } catch (const std::exception& failure) {
            if (error) {
                *error = failure.what();
            }
            return false;
        }
    }

    const Gen1ItemBase* Gen1ItemPack::FindBase(std::string_view id) const noexcept
    {
        return Find(bases_, id);
    }

    std::vector<const Gen1ItemBase*> Gen1ItemPack::FindBases(
        Gen1ItemFamily family, std::optional<Gen1Defence> defence) const
    {
        std::vector<const Gen1ItemBase*> result;
        for (const auto& [id, base] : bases_) {
            if (base.family == family &&
                (!defence || std::ranges::find(base.skyrimDefence, *defence) != base.skyrimDefence.end())) {
                result.push_back(&base);
            }
        }
        return result;
    }

    const Gen1Affix* Gen1ItemPack::FindAffix(std::string_view id) const noexcept
    {
        return Find(affixes_, id);
    }

    const Gen1CurrencyDefinition* Gen1ItemPack::FindCurrency(std::string_view id) const noexcept
    {
        return Find(currencies_, id);
    }

    const Gen1CharmDefinition* Gen1ItemPack::FindCharm(std::string_view id) const noexcept
    {
        return Find(charms_, id);
    }

    const Gen1DefenceCurvePoint* Gen1ItemPack::DefenceAt(
        Gen1ItemFamily family, Gen1Defence defence, std::uint32_t level) const noexcept
    {
        const auto it = defence_.find({ family, defence });
        if (it == defence_.end() || level == 0 || level > kCurveLevels) {
            return nullptr;
        }
        const auto& point = it->second[level - 1];
        return point ? &*point : nullptr;
    }

    const Gen1WeaponCurvePoint* Gen1ItemPack::WeaponAt(Gen1ItemFamily family, std::uint32_t level) const noexcept
    {
        const auto it = weapons_.find(family);
        if (it == weapons_.end() || level == 0 || level > kCurveLevels) {
            return nullptr;
        }
        const auto& point = it->second[level - 1];
        return point ? &*point : nullptr;
    }

    bool ValidateGen1ItemAgainstPack(const Gen1ItemPack& pack, const Gen1ItemRecord& item)
    {
        const auto* base = pack.FindBase(item.baseId);
        if (!base || item.itemClass != (base->family == Gen1ItemFamily::Jewel ?
            Gen1ItemClass::Jewel : Gen1ItemClass::Equipment)) {
            return false;
        }
        std::unordered_set<std::string_view> groups;
        for (const auto& rolled : item.affixes) {
            const auto* affix = pack.FindAffix(rolled.affixId);
            if (affix && (affix->domain != item.itemClass || affix->type != rolled.type || !groups.insert(affix->group).second)) {
                return false;
            }
        }
        return true;
    }
}
