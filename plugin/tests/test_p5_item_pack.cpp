#include "p5_item_test_data.h"

#include <functional>

using namespace SkyrimPoE::Tests::P5;

namespace
{
    Json SmallPack()
    {
        auto source = EmptyPack();
        auto body = FixedBase("base.Test_Body", "Body");
        body["armour"] = 23;
        body["evasion"] = 12;
        body["skyrimDefence"] = { "heavy", "light" };
        source["bases"].push_back(std::move(body));
        auto heavy = FixedBase("base.Test_Heavy", "Body");
        heavy["armour"] = 12;
        heavy["skyrimDefence"] = { "heavy" };
        source["bases"].push_back(std::move(heavy));
        auto light = FixedBase("base.Test_Light", "Body");
        light["evasion"] = 15;
        light["skyrimDefence"] = { "light" };
        source["bases"].push_back(std::move(light));
        source["affixes"].push_back(FixedAffix("affix.Prefix", "prefix", "Group"));
        source["currencies"].push_back(Currency("augment", 44));
        auto jeweller = Currency("jeweller");
        jeweller["id"] = "currency.Jeweller";
        jeweller["targetSockets"] = 5;
        source["currencies"].push_back(std::move(jeweller));
        source["curves"]["defence"]["Body"] = {
            { "armour", std::vector<Json>(100, Json{ { "baseId", "base.Test_Heavy" }, { "value", 12 } }) },
            { "evasion", std::vector<Json>(100, Json{ { "baseId", "base.Test_Light" }, { "value", 15 } }) },
            { "energyShield", std::vector<Json>(100, nullptr) }
        };
        auto bow = FixedBase("base.Test_Bow", "Bow");
        bow["physMin"] = 7;
        bow["physMax"] = 15;
        bow["req"]["level"] = 100;
        source["bases"].push_back(bow);
        auto weapons = Json(std::vector<Json>(100, nullptr));
        weapons[99] = {
            { "baseId", bow["id"] }, { "physMin", bow["physMin"] }, { "physMax", bow["physMax"] },
            { "critChance", bow["critChance"] }, { "attackRate", bow["attackRate"] }, { "req", bow["req"] }
        };
        source["curves"]["weapons"]["Bow"] = std::move(weapons);
        return source;
    }
}

POE_TEST("P5 item pack loads rows, families, defence and weapon curves, and project rules")
{
    auto pack = ParsePack(SmallPack());
    const auto* body = pack.FindBase("base.Test_Body");
    POE_CHECK(body && !body->nameKo && body->armour == 23 && body->evasion == 12);
    POE_CHECK(pack.FindBase("base.Missing") == nullptr);
    POE_CHECK(pack.FindBases(Gen1ItemFamily::Body).size() == 3);
    POE_CHECK(pack.FindBases(Gen1ItemFamily::Body, Gen1Defence::Light).size() == 2);
    POE_CHECK(pack.FindBases(Gen1ItemFamily::Body, Gen1Defence::Heavy).size() == 2);
    POE_CHECK(pack.FindBases(Gen1ItemFamily::Body, Gen1Defence::Clothing).empty());
    POE_CHECK(pack.FindBases(Gen1ItemFamily::Shield).empty());
    POE_CHECK(pack.FindAffix("affix.Prefix") && !pack.FindAffix("affix.NoSuchMod"));
    const auto* currency = pack.FindCurrency("currency.Fixture");
    POE_CHECK(currency && currency->minModLevel == 44 && currency->action == Gen1CurrencyAction::Augment);
    const auto* jeweller = pack.FindCurrency("currency.Jeweller");
    POE_CHECK(jeweller && jeweller->targetSockets == 5);
    POE_CHECK(!pack.FindCurrency("currency.Missing"));
    const auto* light = pack.DefenceAt(Gen1ItemFamily::Body, Gen1Defence::Light, 1);
    const auto* heavy = pack.DefenceAt(Gen1ItemFamily::Body, Gen1Defence::Heavy, 100);
    POE_CHECK(light && light->baseId == "base.Test_Light" && light->value == 15);
    POE_CHECK(heavy && heavy->baseId == "base.Test_Heavy" && heavy->value == 12);
    POE_CHECK(!pack.DefenceAt(Gen1ItemFamily::Body, Gen1Defence::Clothing, 100));
    POE_CHECK(!pack.DefenceAt(Gen1ItemFamily::Body, Gen1Defence::Heavy, 0));
    POE_CHECK(!pack.DefenceAt(Gen1ItemFamily::Body, Gen1Defence::Heavy, 101));
    POE_CHECK(!pack.DefenceAt(Gen1ItemFamily::Bow, Gen1Defence::Heavy, 100));
    POE_CHECK(!pack.WeaponAt(Gen1ItemFamily::Bow, 99));
    POE_CHECK(!pack.WeaponAt(Gen1ItemFamily::Bow, 101));
    const auto* bow = pack.WeaponAt(Gen1ItemFamily::Bow, 100);
    POE_CHECK(bow && bow->baseId == "base.Test_Bow" && bow->req.level == 100 && bow->weapon.physMax == 15);
    POE_CHECK(pack.Rules().rareModCountWeights[4] == 60);
    POE_CHECK(pack.Rules().tokenTierItemLevel.back() == 85);
}

POE_TEST("P5 item pack rejects malformed fields and preserves the previous pack")
{
    using Change = std::function<void(Json&)>;
    const std::vector<Change> invalid{
        [](Json& j) { j["meta"]["schema"] = "skyrimpoe.core"; },
        [](Json& j) { j["meta"]["schemaVersion"] = 3; },
        [](Json& j) { j["meta"]["schemaVersion"] = 4.5; },
        [](Json& j) { j["meta"]["game"] = "poe1"; },
        [](Json& j) { j["meta"]["contentGeneration"] = 0; },
        [](Json& j) { j["meta"].erase("sourceSha256"); },
        [](Json& j) { j["meta"]["sourceSha256"] = Json::object(); },
        [](Json& j) { j["meta"]["sourceSha256"] = { { "Data/ModItem.lua", 123 } }; },
        [](Json& j) { j["meta"]["sourceSha256"] = { { "Data/ModItem.lua", "abc" } }; },
        [](Json& j) { j["bases"][0]["tags"] = Json::array(); },
        [](Json& j) { j["bases"][0]["tags"].push_back(""); },
        [](Json& j) { j["affixes"][0]["weightKey"][0] = ""; },
        [](Json& j) { j["affixes"][0]["addTags"] = { "" }; },
        [](Json& j) { j["currencies"][0]["action"] = "alchemy"; },
        [](Json& j) { j["bases"][0]["id"] = "base.Bad-Id"; },
        [](Json& j) { j["bases"][0]["id"] = "base." + std::string(60, 'X'); },
        [](Json& j) { j["bases"].push_back(Json(j["bases"][0])); },
        [](Json& j) { j["affixes"].push_back(Json(j["affixes"][0])); },
        [](Json& j) { j["currencies"].push_back(Json(j["currencies"][0])); },
        [](Json& j) { j["bases"][0]["family"] = "Wand"; },
        [](Json& j) { j["bases"][0]["skyrimDefence"] = { "heavy", "heavy" }; },
        [](Json& j) { j["bases"][0]["dropLevel"] = -1; },
        [](Json& j) { j["bases"][0]["req"].erase("str"); },
        [](Json& j) { j["bases"][0]["charmSlots"] = { 1, 3 }; },
        [](Json& j) { j["affixes"][0]["weightKey"].push_back("other"); },
        [](Json& j) { j["affixes"][0]["weightVal"][0] = 2; },
        [](Json& j) { j["affixes"][0]["lines"][0]["ranges"][0] = { 3, 1 }; },
        [](Json& j) { j["affixes"][0]["lines"][0]["ranges"] = std::vector<Json>(33, Json{ 1, 3 }); },
        [](Json& j) { j["affixes"][0]["lines"][0].erase("text"); },
        [](Json& j) { j["affixes"][0]["type"] = "Other"; },
        [](Json& j) { j["affixes"][0].erase("rollable"); },
        [](Json& j) { j["currencies"][0]["action"] = "other"; },
        [](Json& j) { j["currencies"][0]["stackSize"] = 0; },
        [](Json& j) { j["currencies"][1].erase("targetSockets"); },
        [](Json& j) { j["currencies"][1]["targetSockets"] = 6; },
        [](Json& j) { j["currencies"][0]["targetSockets"] = 3; },
        [](Json& j) { j["curves"]["defence"]["Body"]["armour"] = { 1, 2 }; },
        [](Json& j) { j["curves"]["defence"]["Body"]["armour"][0]["baseId"] = "base.Missing"; },
        [](Json& j) { j["curves"]["defence"]["Body"]["armour"][0]["baseId"] = "base.Test_Body"; },
        [](Json& j) { j["curves"]["defence"]["Body"]["armour"][0]["value"] = 13; },
        [](Json& j) { j["curves"]["weapons"]["Bow"] = Json::array(); },
        [](Json& j) { j["curves"]["weapons"]["Bow"][98] = Json(j["curves"]["weapons"]["Bow"][99]); },
        [](Json& j) { j["curves"]["weapons"]["Bow"][99]["physMax"] = 16; },
        [](Json& j) { j["rules"]["rareModCountWeights"] = { { "4", 0 }, { "5", 0 }, { "6", 0 } }; },
        [](Json& j) { j["rules"]["chanceUniqueChance"] = 2; },
        [](Json& j) { j["rules"].erase("tokenTierItemLevel"); }
    };
    auto pack = ParsePack(SmallPack());
    for (std::size_t index = 0; index < invalid.size(); ++index) {
        auto source = SmallPack();
        invalid[index](source);
        std::string error;
        if (pack.LoadFromJsonString(source.dump(), &error)) {
            SkyrimPoE::Tests::Fail("invalid item pack rejected", __FILE__, __LINE__,
                "mutation " + std::to_string(index + 1));
        }
        POE_CHECK(!error.empty());
        POE_CHECK(pack.FindBase("base.Test_Body"));
    }
    std::string error;
    POE_CHECK(!pack.LoadFromJsonString("{invalid", &error) && !error.empty());
    POE_CHECK(!pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "nonexistent-p5.json", &error));
    POE_CHECK(!error.empty() && pack.FindBase("base.Test_Body"));

    auto maxId = SmallPack();
    maxId["bases"][0]["id"] = "base." + std::string(59, 'X');
    POE_CHECK(pack.LoadFromJsonString(maxId.dump(), &error) && error.empty());
    POE_CHECK(!pack.FindBase("base.Test_Body"));
}
