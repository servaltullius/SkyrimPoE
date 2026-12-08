#include "p5_item_test_data.h"

#include <algorithm>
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
        source["names"]["rarePrefixes"].push_back({ { "textKo", "빛나는" }, { "textEn", "Bright" },
            { "spawnWeights", Json::array({ Json::array({ "default", 1000 }) }) } });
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
    POE_CHECK(pack.FindAffix("affix.Prefix")->nameEn == "Group");
    POE_CHECK(pack.Names().rarePrefixes.at(0).text.textKo == "빛나는");
    POE_CHECK(pack.Names().rarePrefixes.at(0).WeightFor("default") == 1000u);
    POE_CHECK(pack.Names().rareSuffixes.empty());
    POE_CHECK(pack.Names().rareTwoWord.textKo == "{0} {1}");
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

POE_TEST("P5 item pack loads the twelve PoE2 charms and their drop weights")
{
    Gen1ItemPack pack;
    std::string error;
    const auto path = std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/items.json";
    if (!pack.LoadFromFile(path, &error)) {
        SkyrimPoE::Tests::Fail("load the generation-1 item pack", __FILE__, __LINE__, error);
    }
    POE_CHECK(pack.Charms().size() == 12);
    POE_CHECK(pack.Affixes().size() == 1235);
    POE_CHECK(pack.FindAffix("affix.JewelArmourBreakDuration")->nameKo == "호응하는");
    POE_CHECK(pack.FindAffix("affix.JewelArmourBreakDuration")->nameEn == "Resonating");
    POE_CHECK(pack.Names().rarePrefixes.size() == 76 && pack.Names().rareSuffixes.size() == 213);
    POE_CHECK(std::ranges::count_if(pack.Names().rareSuffixes, [](const auto& word) {
        return word.WeightFor("crossbow").has_value();
    }) == 24);
    POE_CHECK(pack.Rules().charmDropWeights.size() == pack.Charms().size());
    for (const auto& [id, charm] : pack.Charms()) {
        POE_CHECK(pack.FindCharm(id) == &charm);
        // 결정 392: 해독은 플레이어 중독 경로가 생길 때까지 드롭하지 않는다(가중치 0).
        POE_CHECK(pack.Rules().charmDropWeights.at(id) == (id == "charm.Antidote" ? 0u : 1u));
    }
    POE_CHECK(pack.FindCharm("charm.Cleansing") == nullptr);
    POE_CHECK(pack.FindCharm("charm.Missing") == nullptr);

    const auto* thawing = pack.FindCharm("charm.Thawing");
    POE_CHECK(thawing && thawing->durationSec == 3 && thawing->chargesUsed == 40 && thawing->chargesMax == 40);
    POE_CHECK(thawing->trigger == Gen1CharmTrigger::Freeze && thawing->effect.kind == Gen1CharmEffectKind::ImmuneFreeze);
    POE_CHECK(thawing->effect.value == 0 && thawing->buffText == "Immune to Freeze" && thawing->dropLevel == 12);
    POE_CHECK(thawing->nameEn == "Thawing Charm" && thawing->nameKo == "해동 호신부");
    POE_CHECK(thawing->baseItemTypeId == "Metadata/Items/Flasks/FourCharm1");

    const auto* amethyst = pack.FindCharm("charm.Amethyst");
    POE_CHECK(amethyst && amethyst->chargesUsed == 30 && amethyst->chargesMax == 40);
    POE_CHECK(amethyst->effect.kind == Gen1CharmEffectKind::ChaosResist && amethyst->effect.value == 18);
    const auto* golden = pack.FindCharm("charm.Golden");
    POE_CHECK(golden && golden->durationSec == 1 && golden->chargesUsed == 80 && golden->chargesMax == 80);
    POE_CHECK(golden->effect.kind == Gen1CharmEffectKind::ItemRarity && golden->effect.value == 15);
    const auto* ruby = pack.FindCharm("charm.Ruby");
    POE_CHECK(ruby && ruby->trigger == Gen1CharmTrigger::FireHit);
}

POE_TEST("P5 item pack rejects malformed charms and mismatched drop weights")
{
    auto source = EmptyPack();
    source["charms"].push_back({
        { "id", "charm.Fixture" }, { "nameEn", "Fixture Charm" }, { "nameKo", nullptr },
        { "baseItemTypeId", "Metadata/Items/Flasks/Fixture" }, { "dropLevel", 5 }, { "trigger", "fireHit" },
        { "durationSec", 1.5 }, { "chargesUsed", 2 }, { "chargesMax", 4 }, { "buffText", "+1% to Fire Resistance" },
        { "effect", { { "kind", "fireResist" }, { "value", 1 } } }
    });
    source["rules"]["charmDropWeights"]["charm.Fixture"] = 1;
    auto pack = ParsePack(source);
    const auto* fixture = pack.FindCharm("charm.Fixture");
    POE_CHECK(fixture && !fixture->nameKo && fixture->durationSec == 1.5);

    using Change = std::function<void(Json&)>;
    const std::vector<std::pair<Change, std::string_view>> invalid{
        { [](Json& j) { j.erase("charms"); }, "charms" },
        { [](Json& j) { j["charms"][0]["trigger"] = "other"; }, "charm trigger" },
        { [](Json& j) { j["charms"][0]["effect"]["kind"] = "other"; }, "charm effect kind" },
        { [](Json& j) { j["charms"][0]["effect"].erase("value"); }, "value" },
        { [](Json& j) { j["charms"][0].erase("buffText"); }, "buffText" },
        { [](Json& j) { j["charms"][0]["durationSec"] = -1; }, "durationSec" },
        { [](Json& j) { j["charms"][0]["durationSec"] = 0; }, "durationSec" },
        { [](Json& j) { j["charms"][0]["chargesUsed"] = 5; }, "chargesUsed exceeds chargesMax" },
        { [](Json& j) { j["charms"].push_back(Json(j["charms"][0])); }, "duplicate charm.Fixture" },
        { [](Json& j) { j["rules"].erase("charmDropWeights"); }, "charmDropWeights" },
        { [](Json& j) { j["rules"]["charmDropWeights"].clear(); }, "charmDropWeights must cover every charm ID" },
        { [](Json& j) { j["rules"]["charmDropWeights"] = { { "charm.Other", 1 } }; }, "unknown ID charm.Other" },
        { [](Json& j) { j["rules"]["charmDropWeights"]["charm.Fixture"] = -1; }, "charmDropWeights weight" },
        { [](Json& j) { j["rules"]["charmDropWeights"]["charm.Fixture"] = 0; }, "positive weight" }
    };
    for (const auto& [change, reason] : invalid) {
        auto malformed = source;
        change(malformed);
        std::string error;
        if (pack.LoadFromJsonString(malformed.dump(), &error) || error.find(reason) == std::string::npos) {
            SkyrimPoE::Tests::Fail("reject malformed charms", __FILE__, __LINE__,
                "expected " + std::string(reason) + ", got " + error);
        }
        POE_CHECK(pack.FindCharm("charm.Fixture") == fixture);
    }
}

POE_TEST("P5 item pack rejects malformed fields and preserves the previous pack")
{
    using Change = std::function<void(Json&)>;
    const std::vector<Change> invalid{
        [](Json& j) { j["meta"]["schema"] = "skyrimpoe.core"; },
        [](Json& j) { j["meta"]["schemaVersion"] = 4; },
        [](Json& j) { j["meta"]["schemaVersion"] = 5.0; },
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
        [](Json& j) { j["affixes"][0].erase("nameKo"); },
        [](Json& j) { j["affixes"][0]["nameEn"] = " "; },
        [](Json& j) { j.erase("names"); },
        [](Json& j) { j["names"]["formats"]["magicPrefixSuffix"]["textEn"] = "{1} {0} {3}"; },
        [](Json& j) { j["names"]["formats"]["rareTwoWord"]["textKo"] = "{0}{1}"; },
        [](Json& j) { j["names"]["rarePrefixes"][0]["textKo"] = "\u3000빛나는"; },
        [](Json& j) { j["names"]["rarePrefixes"][0]["spawnWeights"][0][1] = 0; },
        [](Json& j) { j["names"]["rarePrefixes"][0]["spawnWeights"].push_back(Json::array({ "invalidTag", 1000 })); },
        [](Json& j) { j["names"]["rarePrefixes"][0]["spawnWeights"].push_back(Json::array({ "default", 5 })); },
        [](Json& j) { j["names"]["rarePrefixes"][0]["spawnWeights"] = Json::object({ { "default", 1000 } }); },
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
