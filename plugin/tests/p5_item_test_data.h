#pragma once

#include "test_harness.h"

#include "core/Gen1ItemPack.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

namespace SkyrimPoE::Tests::P5
{
    using namespace SkyrimPoE::Core;
    using Json = nlohmann::json;

    inline const Json& Answers()
    {
        static const auto answers = [] {
            std::ifstream input(std::filesystem::path(POE_TEST_DATA_DIR) / "poe2" / "answers" / "p5.json",
                std::ios::binary);
            POE_CHECK(input.good());
            return Json::parse(input);
        }();
        return answers;
    }

    inline Json EmptyPack()
    {
        auto rules = Answers().at("rules");
        rules["charmDropWeights"] = Json::object();
        return {
            { "meta", {
                { "schema", "skyrimpoe.items" }, { "schemaVersion", 5 }, { "game", "poe2" },
                { "gameVersion", "0.5" }, { "pobVersion", "0.23.1" }, { "contentGeneration", 1 },
                { "extractorVersion", "test" },
                { "sourceSha256", { { "Data/ModItem.lua", std::string(64, '0') } } }
            } },
            { "bases", Json::array() }, { "affixes", Json::array() }, { "currencies", Json::array() },
            { "charms", Json::array() },
            { "names", {
                { "formats", {
                    { "magicPrefix", { { "textKo", "{1} {0}" }, { "textEn", "{1} {0}" } } },
                    { "magicSuffix", { { "textKo", "{0} {1}" }, { "textEn", "{0} {1}" } } },
                    { "magicPrefixSuffix", { { "textKo", "{1} {0} {2}" }, { "textEn", "{1} {0} {2}" } } },
                    { "rareTwoWord", { { "textKo", "{0} {1}" }, { "textEn", "{0} {1}" } } }
                } },
                { "rarePrefixes", Json::array() }, { "rareSuffixes", Json::array() }
            } },
            { "curves", { { "defence", Json::object() }, { "weapons", Json::object() } } },
            { "rules", std::move(rules) }
        };
    }

    inline Gen1ItemPack ParsePack(const Json& source)
    {
        Gen1ItemPack pack;
        std::string error;
        if (!pack.LoadFromJsonString(source.dump(), &error)) {
            throw std::runtime_error(error);
        }
        return pack;
    }

    inline Json Currency(std::string_view action, const Json& minimum = nullptr)
    {
        return {
            { "id", "currency.Fixture" }, { "action", action }, { "minModLevel", minimum },
            { "dropLevel", 1 }, { "stackSize", 20 }, { "nameKo", nullptr },
            { "nameEn", "Fixture" }, { "baseItemTypeId", "Metadata/Items/Currency/Fixture" }
        };
    }

    inline Json CasePack(const Json& row)
    {
        auto pack = EmptyPack();
        pack["bases"].push_back(Answers().at("bases").at(row.at("baseId").get<std::string>()));
        for (const auto& id : row.at("affixIds")) {
            pack["affixes"].push_back(Answers().at("affixes").at(id.get<std::string>()));
        }
        if (row.contains("action")) {
            pack["currencies"].push_back(Currency(row.at("action").get<std::string>(), row.at("minModLevel")));
        }
        if (row.contains("ruleOverrides")) {
            pack["rules"].update(row["ruleOverrides"]);
        }
        return pack;
    }

    inline std::optional<std::uint32_t> Minimum(const Json& row)
    {
        const auto& minimum = row.at("minModLevel");
        return minimum.is_null() ? std::nullopt : std::optional{ minimum.get<std::uint32_t>() };
    }

    inline Gen1ItemClass ItemClass(std::string_view name)
    {
        if (name == "jewel") {
            return Gen1ItemClass::Jewel;
        }
        POE_CHECK(name == "equipment");
        return Gen1ItemClass::Equipment;
    }

    inline Gen1Rarity Rarity(std::string_view name)
    {
        if (name == "normal") return Gen1Rarity::Normal;
        if (name == "magic") return Gen1Rarity::Magic;
        if (name == "rare") return Gen1Rarity::Rare;
        POE_CHECK(name == "unique");
        return Gen1Rarity::Unique;
    }

    inline Gen1AffixType AffixType(std::string_view name)
    {
        if (name == "prefix") {
            return Gen1AffixType::Prefix;
        }
        POE_CHECK(name == "suffix");
        return Gen1AffixType::Suffix;
    }

    inline Gen1ItemRecord Item(const Json& row)
    {
        Gen1ItemRecord item{
            row.at("baseId").get<std::string>(),
            ItemClass(row.at("itemClass").get<std::string>()),
            Rarity(row.at("rarity").get<std::string>()),
            row.at("itemLevel").get<std::uint32_t>(),
            row.at("uniqueId").get<std::string>(),
            row.at("implicitValues").get<std::vector<double>>(),
            {},
            row.at("charmSlots").get<std::uint8_t>()
        };
        for (const auto& affix : row.at("affixes")) {
            item.affixes.push_back({
                affix.at("affixId").get<std::string>(),
                AffixType(affix.at("type").get<std::string>()),
                affix.at("values").get<std::vector<double>>()
            });
        }
        return item;
    }

    inline Json FixedBase(std::string_view id, std::string_view family = "Ring")
    {
        return {
            { "id", id }, { "family", family }, { "skyrimDefence", Json::array() },
            { "armour", 0 }, { "evasion", 0 }, { "energyShield", 0 }, { "blockChance", 0 },
            { "physMin", 0 }, { "physMax", 0 }, { "critChance", 0 }, { "attackRate", 0 },
            { "req", { { "level", 1 }, { "str", 0 }, { "dex", 0 }, { "int", 0 } } },
            { "implicitLines", Json::array() }, { "tags", { "default" } }, { "dropLevel", 1 },
            { "nameKo", nullptr }, { "nameEn", "Fixture" }
        };
    }

    inline Json FixedAffix(std::string_view id, std::string_view type, std::string_view group)
    {
        return {
            { "id", id }, { "type", type }, { "domain", "equipment" }, { "group", group },
            { "nameKo", group }, { "nameEn", group },
            { "level", 1 }, { "tier", 1 }, { "rollable", true }, { "weightKey", { "default" } },
            { "weightVal", { 1 } }, { "addTags", Json::array() },
            { "lines", Json::array({ { { "template", "+# to Strength" },
                { "ranges", Json::array({ { 1, 3 } }) }, { "text", "+(1-3) to Strength" } } }) }
        };
    }

    inline constexpr unsigned kSamples = 200'000;

    inline void CheckProbability(unsigned observations, unsigned n, double expected)
    {
        POE_CHECK(n > 0);
        POE_CHECK_NEAR(static_cast<double>(observations) / n, expected,
            4 * std::sqrt(expected * (1 - expected) / n));
    }
}
