#include "test_harness.h"

#include "core/PassiveStatParser.h"
#include "core/StatEngine.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>

namespace
{
    using Json = nlohmann::json;

    const Json& AffixSelection()
    {
        static const auto selection = [] {
            std::ifstream input(std::filesystem::path(POE_TEST_DATA_DIR) / "poe2" / "item-affixes.json", std::ios::binary);
            POE_CHECK(input.good());
            return Json::parse(input);
        }();
        return selection;
    }

    std::set<std::string> SplitKeys(const std::string& text)
    {
        std::set<std::string> keys;
        std::size_t start = 0;
        while (start <= text.size()) {
            const auto end = std::min(text.find(',', start), text.size());
            if (end > start) {
                keys.insert(text.substr(start, end - start));
            }
            start = end + 1;
        }
        return keys;
    }
}

// Plan 4.3: a global line is "implemented" only when the one C++ stat parser (the same path the
// passive tree uses) reads its example sentence into exactly the stat keys the selection records.
POE_TEST("P5 implemented global affix lines parse to their statKey")
{
    std::size_t checked = 0;
    for (const auto& row : AffixSelection().at("entries")) {
        if (row.at("status") != "implemented" || row.at("scope") != "global" ||
            row.at("statKey") == "item.charmSlots") {
            continue;
        }
        const auto example = row.at("example").get<std::string>();
        SkyrimPoE::Core::PassiveStatTotals totals;
        const bool parsed = SkyrimPoE::Core::PassiveStatParser::ParsePoe2Line(example, totals);
        std::set<std::string> described;
        for (const auto& [key, value] : SkyrimPoE::Core::PassiveStatParser::Describe(totals)) {
            described.insert(key);
        }
        const auto expected = SplitKeys(row.at("statKey").get<std::string>());
        if (!parsed || described != expected) {
            SkyrimPoE::Tests::Fail("global affix line parses to its statKey", __FILE__, __LINE__, example);
        }
        ++checked;
    }
    POE_CHECK(checked == 155);  // 156 global implemented rows minus the charm slot line (item.charmSlots)
}

// The slot calculator uses local.* keys to keep these lines separate from global stats.
POE_TEST("P5 local affix selection rows use local stat keys")
{
    std::size_t local = 0;
    for (const auto& row : AffixSelection().at("entries")) {
        if (row.at("status") != "implemented" || row.at("scope") != "local") {
            continue;
        }
        for (const auto& key : SplitKeys(row.at("statKey").get<std::string>())) {
            POE_CHECK(key.starts_with("local."));
        }
        ++local;
    }
    POE_CHECK(local == 24);
}

POE_TEST("Lines that only the 1.0 client has parse to their statKey")
{
    std::ifstream input(std::filesystem::path(POE_TEST_DATA_DIR) / "poe2" / "item-affixes-1.0.json", std::ios::binary);
    POE_CHECK(input.good());
    std::size_t global = 0;
    for (const auto& row : Json::parse(input).at("entries")) {
        if (row.at("scope") != "global") continue;
        SkyrimPoE::Core::PassiveStatTotals totals;
        POE_CHECK(SkyrimPoE::Core::PassiveStatParser::ParsePoe2Line(row.at("example").get<std::string>(), totals));
        const auto described = SkyrimPoE::Core::PassiveStatParser::Describe(totals);
        POE_CHECK(described.size() == 1 && described.begin()->first == row.at("statKey").get<std::string>());
        ++global;
    }
    POE_CHECK(global == 2);
}

POE_TEST("P5 passive totals merge scalar, nested and conditional fields")
{
    using namespace SkyrimPoE::Core;
    constexpr auto physical = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto cold = static_cast<std::size_t>(DamageType::Cold);
    constexpr auto power = static_cast<std::size_t>(ChargeKind::Power);
    constexpr auto poison = static_cast<std::size_t>(AilmentKind::Poison);
    constexpr auto mace = static_cast<std::size_t>(PassiveWeapon::Mace);

    PassiveStatTotals totals;
    totals.flatStr = 7;
    totals.moreLifeMult = 1.2;
    totals.maximumEvadePct = 60;
    totals.baseBlockCapOverridePct = 75;
    totals.mindOverMatterRatio = 0.8;
    totals.penetrationPct[cold] = 10;
    totals.extraDamage.gain[physical][cold] = 5;
    totals.ailments[poison].magnitudeIncPct = 2;
    totals.weapons[mace].speedIncPct = 3;

    PassiveStatTotals extra;
    extra.poe2 = true;
    extra.flatStr = 11;
    extra.maxPowerBonus = 1;
    extra.moreLifeMult = 1.5;
    extra.maximumEvadePct = 40;
    extra.mindOverMatterRatio = 0.4;
    extra.penetrationPct[cold] = 6;
    extra.armourAppliesPct[cold] = 12;
    extra.extraDamage.gain[physical][cold] = 7;
    extra.extraDamage.attackGain[cold] = 14;
    extra.extraDamage.spellGain[cold] = 15;
    extra.extraDamage.randomElementGainPct = 20;
    extra.extraDamage.coldAsFireAgainstFrozenPct = 30;
    extra.extraDamage.physicalAsColdAgainstShockedPct = 31;
    extra.extraDamage.physicalAsLightningAgainstChilledPct = 32;
    extra.ailments[poison] = { 3, 4, 10, 11 };
    extra.weapons[mace] = { 3, 6, 4, 8 };
    extra.chargeGain[power] = ChargeKind::Frenzy;
    extra.additionalSpellProjectilesChancePct[4] = 50;
    extra.parsedStatLines = 7;
    extra.unparsedStatLines = 1;
    extra.noSpirit = true;

    totals.Merge(extra);
    const auto merged = PassiveStatParser::Describe(totals);
    totals.Merge(PassiveStatTotals{});
    POE_CHECK(merged == PassiveStatParser::Describe(totals));
    POE_CHECK(totals.poe2 && totals.noSpirit);
    POE_CHECK(totals.flatStr == 18 && totals.maxPowerBonus == 1);
    POE_CHECK_NEAR(totals.moreLifeMult, 1.8, 1e-9);
    POE_CHECK(totals.maximumEvadePct == 40 && totals.baseBlockCapOverridePct == 75);
    POE_CHECK(totals.mindOverMatterRatio == 1.0);
    POE_CHECK(totals.penetrationPct[cold] == 16 && totals.armourAppliesPct[cold] == 12);
    POE_CHECK(totals.extraDamage.gain[physical][cold] == 12);
    POE_CHECK(totals.extraDamage.attackGain[cold] == 14 && totals.extraDamage.spellGain[cold] == 15);
    POE_CHECK(totals.extraDamage.randomElementGainPct == 20);
    POE_CHECK(totals.extraDamage.coldAsFireAgainstFrozenPct == 30);
    POE_CHECK(totals.extraDamage.physicalAsColdAgainstShockedPct == 31);
    POE_CHECK(totals.extraDamage.physicalAsLightningAgainstChilledPct == 32);
    POE_CHECK(totals.ailments[poison].chanceIncPct == 3 && totals.ailments[poison].magnitudeIncPct == 6);
    POE_CHECK(totals.ailments[poison].durationIncPct == 10 && totals.ailments[poison].damageFasterPct == 11);
    POE_CHECK(totals.weapons[mace].damageIncPct == 3 && totals.weapons[mace].speedIncPct == 9);
    POE_CHECK(totals.weapons[mace].critChanceIncPct == 4 && totals.weapons[mace].critBonusIncPct == 8);
    POE_CHECK(totals.chargeGain[power] == ChargeKind::Frenzy && totals.additionalSpellProjectilesChancePct[4] == 50);
    POE_CHECK(totals.parsedStatLines == 7 && totals.unparsedStatLines == 1);
}

POE_TEST("P5 generation-one gear passives qualify other slots and reach damage and defence only when active")
{
    using namespace SkyrimPoE::Core;
    // The shipped skills contain no physical spell. Give Spark's primary source a
    // physical range so the ordinary spell and stat-set paths can both be tested.
    const auto filename = std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json";
    std::ifstream file(filename, std::ios::binary);
    POE_CHECK(file.good());
    auto core = Json::parse(file);
    auto& primary = core.at("gems").at("gem.Spark").at("effects").at(0).at("statSets").at(0);
    auto& names = primary.at("stats");
    auto& values = primary.at("levels").at("1").at("values");
    // PoB omits values for trailing flags. Preserve their slots before adding stats.
    while (values.size() < names.size()) {
        values.push_back(nullptr);
    }
    names.push_back("spell_minimum_base_physical_damage");
    names.push_back("spell_maximum_base_physical_damage");
    values.push_back(10);
    values.push_back(20);
    DataPack pack;
    POE_CHECK(pack.LoadFromJsonString(core.dump()));

    constexpr auto amulet = static_cast<std::size_t>(EquipSlot::Amulet);
    constexpr auto body = static_cast<std::size_t>(EquipSlot::Body);
    constexpr auto helmet = static_cast<std::size_t>(EquipSlot::Helmet);
    constexpr auto phys = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
    constexpr auto cold = static_cast<std::size_t>(DamageType::Cold);
    constexpr auto lightning = static_cast<std::size_t>(DamageType::Lightning);

    Layer1Input input;
    input.gemGeneration = 1;
    input.exileLevel = 15;
    input.enforceGemReadiness = false;
    input.passives.poe2 = true;
    input.passives.flatStr = 4;
    input.passives.incPhysicalDamagePct = 10;
    input.passives.maxFireResistBonus = 2;
    input.slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Earthquake", .level = 1 } };
    input.slots[1] = { .slotIndex = 1, .occupied = true, .gem = { .instanceId = 2, .gemId = "gem.Spark", .level = 1 } };
    for (auto slot : { amulet, body, helmet }) {
        input.equippedGear[slot].occupied = true;
        input.equippedGear[slot].isCrafted = true;
    }
    input.equippedGear[body].reqStr = 50;
    input.equippedGear[helmet].reqStr = 60;
    input.equippedGear[helmet].isCrafted = false;
    const auto compute = [&] {
        StatEngine engine;
        engine.SetLayer1(input);
        Config config;
        config.enforceGemRequirements = false;
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        return engine.GetSnapshot();
    };
    const auto baseline = compute();
    POE_CHECK(!baseline->gearSlotActive[body] && baseline->gearSlotActive[helmet]);
    POE_CHECK(!baseline->gearSlotReqFailed[helmet]);

    input.equippedGear[helmet].isCrafted = true;
    auto& amuletStats = input.gen1GearPassives[amulet];
    POE_CHECK(PassiveStatParser::ParsePoe2Line("+16 to Strength", amuletStats));
    amuletStats.incStrPct = 25;
    auto& bodyStats = input.gen1GearPassives[body];
    for (auto line : { "Adds 2 to 4 Physical Damage to Attacks", "Adds 3 to 5 Fire damage to Attacks",
             "Adds 6 to 8 Cold damage to Attacks", "15% increased Global Physical Damage",
             "30% increased Spell Physical Damage", "+1% to all maximum Resistances",
             "2.5 Life Regeneration per second" }) {
        POE_CHECK(PassiveStatParser::ParsePoe2Line(line, bodyStats));
    }
    input.gen1GearPassives[helmet].flatStr = 300;
    input.gen1GearPassives[helmet].flatLifeRegen = 100;

    const auto stats = compute();
    POE_CHECK(stats->str == 50);
    POE_CHECK(stats->gearSlotActive[amulet] && stats->gearSlotActive[body] && !stats->gearSlotActive[helmet]);
    POE_CHECK(stats->gearSlotReqFailed[helmet] && !stats->gearSlotReqFailed[body]);
    POE_CHECK_NEAR(stats->lifeRegenPerSec, baseline->lifeRegenPerSec + 2.5, 1e-9);
    POE_CHECK_NEAR(stats->maxFireResist, baseline->maxFireResist + 1, 1e-9);
    POE_CHECK_NEAR(stats->maxColdResist, baseline->maxColdResist + 1, 1e-9);
    POE_CHECK_NEAR(stats->maxLightningResist, baseline->maxLightningResist + 1, 1e-9);
    POE_CHECK_NEAR(stats->maxChaosResist, baseline->maxChaosResist + 1, 1e-9);

    const auto* attack = pack.FindGem("gem.Earthquake", 1);
    POE_CHECK(attack && attack->GetLevel(1));
    const auto& level = *attack->GetLevel(1);
    const auto& attackDamage = stats->slotStats[0].baseHitDamage.byType;
    POE_CHECK_NEAR(attackDamage[phys].min, (10 * level.baseMultiplier + 2 * level.damageEffectiveness) * 1.25, 1e-9);
    POE_CHECK_NEAR(attackDamage[phys].max, (18 * level.baseMultiplier + 4 * level.damageEffectiveness) * 1.25, 1e-9);
    POE_CHECK_NEAR(attackDamage[fire].min, 3 * level.damageEffectiveness, 1e-9);
    POE_CHECK_NEAR(attackDamage[fire].max, 5 * level.damageEffectiveness, 1e-9);
    POE_CHECK_NEAR(attackDamage[cold].min, 6 * level.damageEffectiveness, 1e-9);
    POE_CHECK_NEAR(attackDamage[cold].max, 8 * level.damageEffectiveness, 1e-9);
    const auto* spell = stats->slotStats[1].FindDamageSource(1);
    POE_CHECK(spell != nullptr);
    POE_CHECK_NEAR(spell->baseDamage.byType[phys].min, 10.0, 1e-9);
    POE_CHECK_NEAR(spell->baseDamage.byType[phys].max, 20.0, 1e-9);
    POE_CHECK_NEAR(spell->hitDamage.byType[phys].min, 15.5, 1e-9);
    POE_CHECK_NEAR(spell->hitDamage.byType[phys].max, 31.0, 1e-9);
    POE_CHECK_NEAR(spell->hitDamage.byType[lightning].max, 10.0, 1e-9);

    input.gemGeneration = 0;
    input.equippedGear[helmet].isCrafted = false;
    const auto legacy = compute();
    POE_CHECK(legacy->str == 24);
    POE_CHECK(!legacy->gearSlotActive[body] && legacy->gearSlotActive[helmet]);
    POE_CHECK_NEAR(legacy->lifeRegenPerSec, baseline->lifeRegenPerSec, 1e-9);
}
