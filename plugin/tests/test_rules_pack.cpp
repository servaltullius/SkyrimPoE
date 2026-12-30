#include "test_harness.h"

#include "core/AilmentSystem.h"
#include "core/Config.h"
#include "core/ContentCheck.h"
#include "core/SaveGeneration.h"
#include "core/PassiveTreeData.h"
#include "core/TreeVersion.h"
#include "core/ItemData.h"
#include "core/Gen1ItemRecord.h"
#include "core/Gen1ItemRoll.h"
#include "core/Gen1ItemStats.h"
#include "core/Gen1SpellDelivery.h"
#include "core/DamageConversion.h"
#include "core/GearCombat.h"
#include "core/BowShotState.h"
#include "core/ArrowRain.h"
#include "core/EnergyShield.h"
#include "core/Gen1ItemRoll.h"
#include "core/CycloneTrial.h"
#include "core/CycloneState.h"
#include "core/UncutGems.h"
#include "core/HeraldCore.h"
#include "core/MetaBuffCore.h"
#include "core/NativeBinding.h"
#include "core/PowerSkills.h"
#include "core/GemHelp.h"
#include "core/MonsterModSystem.h"
#include "core/ItemAffixParser.h"
#include <iostream>
#include "core/KillTracker.h"
#include "core/MapSystem.h"
#include "core/RulesPack.h"
#include "core/SkillSystem.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <format>
#include <fstream>
#include <set>
#include <tuple>

using namespace SkyrimPoE::Core;

namespace
{
    using nlohmann::json;

    const RulesPack* rulesOverride = nullptr;

    class ScopedRulesOverride
    {
    public:
        explicit ScopedRulesOverride(const json& fixture)
        {
            POE_CHECK(pack_.LoadFromJsonString(fixture.dump()));
            rulesOverride = &pack_;
        }

        ~ScopedRulesOverride() { rulesOverride = nullptr; }

    private:
        RulesPack pack_;
    };

    json ReadData(const std::filesystem::path& relative)
    {
        std::ifstream file(std::filesystem::path(POE_TEST_DATA_DIR) / relative, std::ios::binary);
        POE_CHECK(file.is_open());
        return json::parse(file);
    }

    json RulesFixture()
    {
        return ReadData("packs/rules.json");
    }

    DataPack ContentFixture()
    {
        DataPack pack;
        POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen0" / "core.json"));
        return pack;
    }

    void Reject(std::string_view payload, std::string_view expectedError)
    {
        RulesPack pack;
        std::string error;
        POE_CHECK(!pack.LoadFromJsonString(payload, &error));
        POE_CHECK(pack.Values() == nullptr);
        POE_CHECK(error.find(expectedError) != std::string::npos);
    }
}

const RulesPack* SkyrimPoE::Core::GetRulesPack() noexcept
{
    if (rulesOverride) return rulesOverride;
    static const RulesPack pack = [] {
        RulesPack loaded;
        POE_CHECK(loaded.LoadFromJsonString(RulesFixture().dump()));
        return loaded;
    }();
    return &pack;
}

POE_TEST("1.0 holyflame cooldown, damage conservation and light stagger boundary")
{
    HolyflameCooldown timer;
    POE_CHECK(timer.TryBoost(1, 3) && !timer.TryBoost(8.999, 3) && timer.TryBoost(9, 3));
    POE_CHECK(timer.TryBoost(0, 4));
    DamagePacket packet;
    packet.byType[0] = {10, 20};
    auto& fire = packet.byType[static_cast<std::size_t>(DamageType::Fire)];
    fire = {2, 7};
    ConvertHolyflame(packet);
    POE_CHECK(fire.min == 12 && fire.max == 27 && !packet.byType[0].max);
    ConvertHolyflame(packet);
    POE_CHECK_NEAR(packet.TotalAverage(), 19.5, 0);
    POE_CHECK(LightHitStagger(0.5f) && !LightHitStagger(0.501f));
    POE_CHECK(!LightHitStagger(-1) && !LightHitStagger(0));
    MonsterHitResistance resistance;
    resistance.poe2 = true;
    resistance.shockTakenIncPct = 20;
    resistance.intimidateTakenPct = 10;
    resistance.holyflameTakenPct = 20;
    POE_CHECK_NEAR(1.2 * MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Fire, resistance), 1.5, 1e-9);
    resistance.holyflameTakenPct = 10;
    resistance.isDamageOverTime = true;
    POE_CHECK_NEAR(1.2 * MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Physical, resistance), 1.4, 1e-9);
}

POE_TEST("RulesPack: player base maximum resistance is used for snapshots and expected damage")
{
    auto fixture = RulesFixture();
    fixture["resistance"]["baseMaxPercent"] = 65;
    const ScopedRulesOverride rules(fixture);
    const auto pack = ContentFixture();
    Config config;
    config.expectedResistAffixes = 20.0;
    StatEngine engine;
    Layer1Input input;
    input.fireResist = input.coldResist = input.lightningResist = input.chaosResist = 100.0;
    engine.SetLayer1(input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto snapshot = engine.GetSnapshot();
    POE_CHECK(snapshot->maxFireResist == 65 && snapshot->maxColdResist == 65);
    POE_CHECK(snapshot->maxLightningResist == 65 && snapshot->maxChaosResist == 65);
    POE_CHECK_NEAR(ExpectedElementalPass(1, pack, config), 0.35, 1e-9);
    POE_CHECK_NEAR(ConvertDefenseResistDamage(100.0, DamageType::Fire, 1, *snapshot, pack, config), 100.0, 1e-9);
    POE_CHECK_NEAR(ConvertDefenseResistDamage(100.0, DamageType::Chaos, 1, *snapshot, pack, config), 35.0, 1e-9);

    StatSnapshot uncomputed;
    uncomputed.chaosResist = 100.0;
    POE_CHECK_NEAR(ConvertDefenseResistDamage(100.0, DamageType::Chaos, 1, uncomputed, pack, config), 35.0, 1e-9);
}

POE_TEST("RulesPack: absolute resistance cap limits bonuses and damage conversion independently")
{
    auto fixture = RulesFixture();
    fixture["resistance"]["capPercent"] = 80;
    const ScopedRulesOverride rules(fixture);
    const auto pack = ContentFixture();
    Config config;
    config.expectedResistAffixes = 0.0;
    StatEngine engine;
    Layer1Input input;
    input.fireResist = input.coldResist = input.lightningResist = input.chaosResist = 100.0;
    input.passives.maxFireResistBonus = 50.0;
    input.passives.maxLightningResistBonus = 50.0;
    input.passives.maxChaosResistBonus = 50.0;
    engine.SetLayer1(input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto snapshot = engine.GetSnapshot();
    POE_CHECK(snapshot->maxFireResist == 80 && snapshot->maxColdResist == 75);
    POE_CHECK(snapshot->maxLightningResist == 80 && snapshot->maxChaosResist == 80);

    auto raised = *snapshot;
    raised.fireResist = raised.coldResist = raised.lightningResist = raised.chaosResist = 100.0;
    raised.maxFireResist = raised.maxColdResist = raised.maxLightningResist = raised.maxChaosResist = 100.0;
    for (const auto type : { DamageType::Fire, DamageType::Cold, DamageType::Lightning, DamageType::Chaos }) {
        POE_CHECK_NEAR(ConvertDefenseResistDamage(100.0, type, 1, raised, pack, config), 20.0, 1e-9);
    }
}

POE_TEST("RulesPack: map resistance floor cannot exceed the absolute resistance cap")
{
    auto fixture = RulesFixture();
    fixture["resistance"]["baseMaxPercent"] = 35;
    fixture["resistance"]["monsterBaseMaxPercent"] = 30;
    fixture["resistance"]["capPercent"] = 40;
    const ScopedRulesOverride rules(fixture);
    const auto pack = ContentFixture();
    StatEngine engine;
    Layer2Input map;
    map.inActiveMap = true;
    map.activeMapMods.playerMaxResPenalty = 10.0;
    engine.SetLayer2(map);
    POE_CHECK(engine.RebuildIfDirty(pack, Config{}));
    const auto snapshot = engine.GetSnapshot();
    POE_CHECK(snapshot->maxFireResist == 40 && snapshot->maxColdResist == 40);
    POE_CHECK(snapshot->maxLightningResist == 40 && snapshot->maxChaosResist == 40);
}

POE_TEST("RulesPack: loads PoB constants, game rules and all one-based level tables")
{
    RulesPack pack;
    std::string error;
    POE_CHECK(pack.LoadFromJsonString(RulesFixture().dump(), &error));
    POE_CHECK(error.empty());
    const auto* rules = pack.Values();
    POE_CHECK(rules);
    POE_CHECK(rules->energyShield.poisonBypasses && rules->energyShield.bleedBypasses);
    POE_CHECK(rules->armour.brokenPlayerDurationSeconds == 4);
    POE_CHECK(rules->armour.damageCoefficient == 10);
    POE_CHECK(rules->armour.physicalReductionCapPercent == 90);
    POE_CHECK(rules->critical.monsterBonusPercent == 30);
    POE_CHECK(rules->critical.playerMinionAdditionalBonusPercent == 70);
    POE_CHECK(rules->levelTables.life[79] == 31065);
    POE_CHECK(rules->levelTables.ailmentThreshold[79] == 65527);
    POE_CHECK(rules->levelTables.poiseThreshold[79] == 213635);
    POE_CHECK(rules->levelTables.evasion.size() == 100);
    POE_CHECK(rules->projectSpirit.achievementRewards[2] == 40);
}

POE_TEST("RulesPack: rejects missing values and retains an earlier valid load")
{
    auto root = RulesFixture();
    RulesPack pack;
    POE_CHECK(pack.LoadFromJsonString(root.dump()));
    root["armour"].erase("damageCoefficient");
    const auto badPayload = root.dump();
    Reject(badPayload, "damageCoefficient");
    POE_CHECK(!pack.LoadFromJsonString(badPayload));
    POE_CHECK(pack.Values()->armour.damageCoefficient == 10);
}

POE_TEST("RulesPack: rejects non-finite JSON numbers")
{
    auto root = RulesFixture();
    root["energyShield"]["rechargeDelaySeconds"] = "nonfinite-placeholder";
    auto payload = root.dump();
    constexpr std::string_view placeholder = "\"nonfinite-placeholder\"";
    payload.replace(payload.find(placeholder), placeholder.size(), "1e999");
    Reject(payload, "overflow");
}

POE_TEST("RulesPack: rejects fractional and out-of-range integer fields")
{
    auto root = RulesFixture();
    auto& spirit = root["project"]["spirit"];
    for (const auto& invalid : { json(-1), json(30.5), json(std::uint64_t{ 1 } << 32) }) {
        spirit["base"] = invalid;
        Reject(root.dump(), "base");
        spirit["base"] = 100;
        spirit["achievementRewards"][2] = invalid;
        Reject(root.dump(), "achievementRewards[2]");
        spirit["achievementRewards"][2] = 40;
    }
    root["chill"]["precision"] = 1.5;
    Reject(root.dump(), "precision");
}

POE_TEST("RulesPack: rejects short and extended level tables")
{
    auto root = RulesFixture();
    auto& table = root["levelTables"]["damage"];
    table.erase(table.size() - 1);
    Reject(root.dump(), "exactly 100");
    table.push_back(100);
    table.push_back(101);
    Reject(root.dump(), "exactly 100");
}

POE_TEST("RulesPack: rejects invalid percentage, zero denominator coefficient, and table entry")
{
    auto root = RulesFixture();
    root["block"]["capPercent"] = 101;
    Reject(root.dump(), "capPercent");
    root = RulesFixture();
    root["armour"]["damageCoefficient"] = 0;
    Reject(root.dump(), "damageCoefficient");
    root = RulesFixture();
    root["levelTables"]["accuracy"][99] = 0;
    Reject(root.dump(), "accuracy[99]");
}

POE_TEST("RulesPack: reads the four-section P2b answer format")
{
    const auto root = ReadData("poe2/answers/p2b.json");
    POE_CHECK(root.is_object() && root.size() == 4);
    std::set<std::string> names;
    for (const std::string_view section : { "pob", "project", "conversion", "gameRule" }) {
        const auto& cases = root.at(section);
        POE_CHECK(cases.is_array());
        POE_CHECK(!cases.empty());
        for (const auto& entry : cases) {
            POE_CHECK(names.insert(entry.at("id").get<std::string>()).second);
            POE_CHECK(entry.at("input").is_object() && !entry.at("input").empty());
            POE_CHECK(entry.at("expected").is_object() && !entry.at("expected").empty());
            const double tolerance = entry.at("tolerance").get<double>();
            POE_CHECK(std::isfinite(tolerance) && tolerance >= 0);
            const auto& source = entry.at("provenance");
            const auto grade = source.at("grade").get<std::string>();
            if (section == "project") {
                POE_CHECK(grade == "project" && source.at("decisions").is_array());
            } else if (section == "conversion") {
                POE_CHECK(grade == "conversion" && source.at("decisions").is_array());
            } else {
                if (section == "pob") {
                    POE_CHECK(grade == "pob");
                } else {
                    POE_CHECK(grade == "gameData" || grade == "official");
                }
                POE_CHECK(source.at("references").is_array() && !source.at("references").empty());
                if (source.value("pobDiffers", false)) {
                    POE_CHECK(source.at("pobReferences").is_array() && !source.at("pobReferences").empty());
                }
            }
        }
    }
}

POE_TEST("P2b player rules: PoB armour and monster hit answer cases")
{
    const auto answers = ReadData("poe2/answers/p2b.json");
    const auto pack = ContentFixture();
    const auto& rules = ActiveRuleValues();
    for (const auto& entry : answers.at("pob")) {
        const auto id = entry.at("id").get<std::string>();
        const auto& input = entry.at("input");
        const auto& expected = entry.at("expected");
        const double tolerance = entry.at("tolerance");
        if (id.starts_with("armour-")) {
            const double armour = input.at("armour");
            const double damage = input.at("damage");
            const double reduction = expected.at("reductionPercent");
            POE_CHECK_NEAR(ArmourReductionPercent(armour, damage), reduction, tolerance);
            // PoB's raw formula preserves negative armour. Actual mitigation also has a floor.
            POE_CHECK_NEAR(ArmourPassRatio(armour, damage),
                1.0 - std::clamp(reduction, 0.0, rules.armour.physicalReductionCapPercent) / 100.0, 1e-9);
        } else if (id.starts_with("monster-hit-")) {
            const auto level = input.at("monsterLevel").get<std::uint32_t>();
            const double accuracy = expected.at("monsterAccuracy");
            POE_CHECK_NEAR(pack.MonsterAccuracy(level), accuracy, tolerance);
            POE_CHECK_NEAR(EvasionHitChance(input.at("evasion"), pack.MonsterAccuracy(level)),
                expected.at("hitChancePercent").get<double>() / 100.0, tolerance);
        }
    }
}

POE_TEST("P2b player rules: PoB life, mana, block, deflection and critical answer cases")
{
    const auto answers = ReadData("poe2/answers/p2b.json");
    const auto pack = ContentFixture();
    const auto& rules = ActiveRuleValues();
    Config config;
    config.enforceGemRequirements = false;
    StatEngine engine;
    for (const auto& entry : answers.at("pob")) {
        const auto id = entry.at("id").get<std::string>();
        const auto& input = entry.at("input");
        const auto& expected = entry.at("expected");
        const double tolerance = entry.at("tolerance");
        Layer1Input layer;
        if (id.starts_with("life-mana-")) {
            layer.className = "Scion";
            const auto* scion = pack.FindClass(layer.className);
            POE_CHECK(scion);
            layer.exileLevel = input.at("level");
            layer.passives.flatStr = input.at("strength").get<double>() - scion->baseStr;
            layer.passives.flatInt = input.at("intelligence").get<double>() - scion->baseInt;
            layer.flatLife = input.value("flatLife", 0.0);
            layer.flatMana = input.value("flatMana", 0.0);
            layer.incLifePct = layer.incManaPct = input.value("increasedPercent", 0.0);
            layer.passives.moreLifeMult = layer.passives.moreManaMult = input.value("moreMultiplier", 1.0);
            engine.SetLayer1(layer);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK_NEAR(snap->poeMaxLife, expected.at("life"), tolerance);
            POE_CHECK_NEAR(snap->poeMaxMana, expected.at("mana"), tolerance);
        } else if (id.starts_with("block-")) {
            layer.attackBlockChance = layer.spellBlockChance = input.at("chancePercent");
            layer.attackBlockMaxBonusPct = layer.spellBlockMaxBonusPct = input.at("addedMaxPercent");
            engine.SetLayer1(layer);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK_NEAR(BlockChanceLimit(layer.attackBlockMaxBonusPct), expected.at("maxPercent"), tolerance);
            POE_CHECK_NEAR(snap->attackBlockChance, expected.at("chancePercent"), tolerance);
            POE_CHECK_NEAR(snap->spellBlockChance, expected.at("chancePercent"), tolerance);
        } else if (id.starts_with("deflect-")) {
            layer.deflectionRating = input.at("rating");
            engine.SetLayer1(layer);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const double chance = DeflectionChance(engine.GetSnapshot()->deflectionRating, input.at("accuracy"));
            POE_CHECK_NEAR(chance, expected.at("chancePercent").get<double>() / 100.0, tolerance);
            POE_CHECK_NEAR(rules.deflect.baseReductionPercent, expected.at("reductionOnDeflectPercent"), tolerance);
        } else if (id == "critical-player-base") {
            for (const auto* gemId : {"Cyclone", "Fireball"}) {
                auto& slot = layer.slots[0];
                slot.occupied = true;
                slot.gem.gemId = gemId;
                engine.SetLayer1(layer);
                POE_CHECK(engine.RebuildIfDirty(pack, config));
                const auto snap = engine.GetSnapshot();
                const auto& stats = snap->slotStats[0];
                const double damage = input.at("damage").get<double>() * (stats.critMultiplierPct / 100.0);
                POE_CHECK_NEAR(damage, expected.at("damage"), tolerance);
            }
        }
    }
}

POE_TEST("P2b player rules: PoB hits and game-rule ailment ES answer cases")
{
    const auto answers = ReadData("poe2/answers/p2b.json");
    for (const auto* section : {"pob", "gameRule"}) {
        for (const auto& entry : answers.at(section)) {
            const auto id = entry.at("id").get<std::string>();
            if (!id.starts_with("es-")) {
                continue;
            }
            const auto& input = entry.at("input");
            const auto& expected = entry.at("expected");
            const double tolerance = entry.at("tolerance");
            const std::string kind = input.value("ailment", "");
            const auto ailment = kind == "ignite" ? AilmentKind::Ignite : kind == "bleed" ? AilmentKind::Bleed
                : kind == "poison" ? AilmentKind::Poison : AilmentKind::Count;
            EnergyShieldPool pool;
            pool.Configure();
            pool.ResetFull(input.at("energyShield"));
            const auto before = pool.Snapshot();
            POE_CHECK(before.timeSinceLastHit > 0.0);
            const auto result = pool.AbsorbDamage(input.at("damage"), 1.0, input.at("damageType") == "chaos", ailment);
            const auto after = pool.Snapshot();
            POE_CHECK_NEAR(after.current, expected.at("esRemaining"), tolerance);
            POE_CHECK_NEAR(result.remainingRawDamage, expected.at("lifeLost"), tolerance);
            if (expected.contains("secondsSinceEsLoss")) {
                POE_CHECK_NEAR(after.timeSinceLastHit, expected.at("secondsSinceEsLoss"), tolerance);
            } else if (after.current == before.current) {
                POE_CHECK_NEAR(after.timeSinceLastHit, before.timeSinceLastHit, tolerance);
            }
        }
    }
}

POE_TEST("P2b player rules: all Spirit masks and INI overrides")
{
    const auto answers = ReadData("poe2/answers/p2b.json");
    const auto pack = ContentFixture();
    const auto& rules = ActiveRuleValues();
    StatEngine engine;
    for (const auto& entry : answers.at("project")) {
        const auto id = entry.at("id").get<std::string>();
        if (!id.starts_with("spirit-mask-")) {
            continue;
        }
        Layer1Input layer;
        layer.achievementMask = entry.at("input").at("achievementMask");
        const auto spirit = entry.at("expected").at("spirit").get<std::uint32_t>();
        engine.SetLayer1(layer);
        POE_CHECK(engine.RebuildIfDirty(pack, Config{}));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->baseMaxSpirit == spirit && snap->maxSpirit == spirit);
    }

    const auto cfg = LoadConfigFromString("[Spirit]\nSpiritBase=70\nSpiritPerMilestone=99\n"
        "SpiritMilestoneRewards= 10, 20, 41, 0\nSpiritPerMilestone=55\n");
    POE_CHECK(cfg.warnings.size() == 1);
    POE_CHECK(cfg.warnings[0].find("Ignored [Spirit] SpiritPerMilestone") != std::string::npos);
    POE_CHECK(ComputeSpirit(0x84, rules, &cfg.config) == 111);
    POE_CHECK(ComputeSpirit(0x8, rules, &cfg.config) == 70);
    const auto invalid = LoadConfigFromString("[Spirit]\nSpiritMilestoneRewards=10,20,40,30,50\n");
    POE_CHECK(invalid.warnings.size() == 1);
    POE_CHECK(ComputeSpirit(0x4, rules, &invalid.config) == 140);
}

POE_TEST("P2b KillTracker: all ten level-difference XP answer cases")
{
    const auto answers = ReadData("poe2/answers/p2b.json");
    const auto config = LoadConfigFromFile(std::filesystem::path(POE_TEST_PLUGIN_DIR) / "dist/SKSE/Plugins/SkyrimPoE.ini");
    POE_CHECK(config.fileFound && config.warnings.empty());
    std::size_t count = 0;
    for (const auto& entry : answers.at("project")) {
        if (!entry.at("id").get<std::string>().starts_with("xp-")) continue;
        const auto& input = entry.at("input");
        const double multiplier = KillTracker::ComputeLevelDiffXpMultiplier(
            input.at("exileLevel"), input.at("effectiveMonsterLevel"), config.config);
        POE_CHECK_NEAR(multiplier, entry.at("expected").at("multiplier").get<double>(), entry.at("tolerance").get<double>());
        ++count;
    }
    POE_CHECK(count == 10);
}

POE_TEST("P2b block: signed passive maximum modifiers reach the separate capped chances")
{
    Layer1Input layer;
    layer.attackBlockChance = layer.spellBlockChance = 100.0;
    POE_CHECK(PassiveStatParser::ParseLine("+3% to maximum Chance to Block Attack Damage", layer.passives));
    POE_CHECK(PassiveStatParser::ParseLine("-10% to maximum Chance to Block Spell Damage", layer.passives));
    const auto pack = ContentFixture();
    StatEngine engine;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, Config{}));
    POE_CHECK_NEAR(engine.GetSnapshot()->attackBlockChance, 53.0, 1e-9);
    POE_CHECK_NEAR(engine.GetSnapshot()->spellBlockChance, 40.0, 1e-9);
    POE_CHECK(PassiveStatParser::ParseLine("+60% to maximum Chance to Block Attack Damage", layer.passives));
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, Config{}));
    POE_CHECK_NEAR(engine.GetSnapshot()->attackBlockChance, 90.0, 1e-9);
}

POE_TEST("P2b block: equipped signed maximum modifiers add to the matching passive caps")
{
    ItemData items;
    POE_CHECK(items.LoadFromJsonString(R"({"affixes":[{"id":"BlockCaps","lines":[
        {"template":"+{0}% to maximum Chance to Block Attack Damage","ranges":[[1,5]]},
        {"template":"-{0}% to maximum Block chance","ranges":[[1,3]]},
        {"template":"+{0}% to maximum Chance to Block Spell Damage","ranges":[[-10,4]]}
    ]}]})"));
    PoEItemRecord shield;
    shield.affixes.push_back({ "BlockCaps", { 5.0, 2.0, -10.0 } });

    Layer1Input layer;
    layer.attackBlockChance = layer.spellBlockChance = 100.0;
    POE_CHECK(PassiveStatParser::ParseLine("+2% to maximum Chance to Block Attack Damage", layer.passives));
    POE_CHECK(PassiveStatParser::ParseLine("+4% to maximum Chance to Block Spell Damage", layer.passives));
    auto& equipped = layer.equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)];
    equipped.occupied = true;
    equipped.isCrafted = true;
    equipped.stats = ItemAffixParser::ParseItem(shield, items);

    const auto pack = ContentFixture();
    StatEngine engine;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, Config{}));
    POE_CHECK_NEAR(engine.GetSnapshot()->attackBlockChance, 55.0, 1e-9);
    POE_CHECK_NEAR(engine.GetSnapshot()->spellBlockChance, 44.0, 1e-9);

    equipped.occupied = false;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, Config{}));
    POE_CHECK_NEAR(engine.GetSnapshot()->attackBlockChance, 52.0, 1e-9);
    POE_CHECK_NEAR(engine.GetSnapshot()->spellBlockChance, 54.0, 1e-9);
}

POE_TEST("P2b Spirit toggle preview and snapshot use gear, highest active duplicate and a priced trigger")
{
    auto source = ReadData("packs/gen0/core.json");
    auto& gems = source["gems"];
    gems["Determination"]["levels"]["1"]["spiritCost"] = 50;
    gems["Determination"]["levels"]["2"]["spiritCost"] = 75;
    gems["SupportCastOnCriticalStrike"]["levels"]["1"]["spiritCost"] = 50;
    DataPack pack;
    POE_CHECK(pack.LoadFromJsonString(source.dump()));
    Config config;
    config.enforceGemRequirements = false;
    Layer1Input layer;
    layer.slots[0].occupied = layer.slots[1].occupied = layer.slots[2].occupied = true;
    layer.slots[0].gem.gemId = layer.slots[1].gem.gemId = "Determination";
    layer.slots[0].gem.level = 1;
    layer.slots[1].gem.level = 2;
    layer.slots[2].gem.gemId = "SupportCastOnCriticalStrike";
    layer.slots[2].gem.level = 1;
    auto& gear = layer.equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)];
    gear.occupied = true;
    gear.stats.flatSpirit = 30.0;
    StatEngine engine;
    engine.SetLayer1(layer);
    const auto preview = engine.PreviewSpiritToggle(2, 0x7, pack, config);
    POE_CHECK(preview.canReserve && preview.maxSpirit == 130 && preview.requestedSpirit == 125);
    layer.activeAuraMask = 0x7;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto snapshot = engine.GetSnapshot();
    POE_CHECK(snapshot->effectiveActiveAuraMask == 0x6);
    POE_CHECK(snapshot->maxSpirit == preview.maxSpirit && snapshot->reservedSpirit == preview.reservedSpirit);
    POE_CHECK(snapshot->slotStats[2].spiritCost == 50);
}

POE_TEST("P2b Spirit: a missing level cost inherits the gem cost and an explicit zero overrides it")
{
    auto source = ReadData("packs/gen0/core.json");
    auto& gem = source["gems"]["SupportCastOnCriticalStrike"];
    gem["spiritCost"] = 30;
    gem["levels"]["1"].erase("spiritCost");
    gem["levels"]["2"]["spiritCost"] = 0;
    DataPack pack;
    POE_CHECK(pack.LoadFromJsonString(source.dump()));
    const auto* def = pack.FindGem("SupportCastOnCriticalStrike");
    POE_CHECK(def && def->GetLevel(1) && def->GetLevel(2));
    POE_CHECK(!def->GetLevel(1)->spiritCost.has_value());
    POE_CHECK(def->GetLevel(2)->spiritCost == 0u);

    Config config;
    config.enforceGemRequirements = false;
    Layer1Input layer;
    layer.slots[0].occupied = layer.slots[1].occupied = true;
    layer.slots[0].gem = GemInstance{ 1, def->id, 1 };
    layer.slots[1].gem = GemInstance{ 2, def->id, 2 };
    layer.activeAuraMask = 0x1;
    StatEngine engine;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    POE_CHECK(engine.GetSnapshot()->reservedSpirit == 30);
    POE_CHECK(engine.GetSnapshot()->slotStats[0].spiritCost == 30);

    const auto preview = engine.PreviewSpiritToggle(1, 0x3, pack, config);
    POE_CHECK(preview.canReserve && preview.reservedSpirit == 0 && preview.requestedSpirit == 0);
    layer.activeAuraMask = 0x3;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto snapshot = engine.GetSnapshot();
    POE_CHECK(snapshot->effectiveActiveAuraMask == 0x2 && snapshot->reservedSpirit == 0);
    POE_CHECK(snapshot->slotStats[1].auraActive && snapshot->slotStats[1].spiritCost == 0);
}

POE_TEST("P2b skill costs and Molten Shell use the class's rounded pool references")
{
    const auto pack = ContentFixture();
    Config config;
    config.enforceGemRequirements = false;
    config.expectedLifeIncrease = config.expectedManaIncrease = 0.05;
    Layer1Input layer;
    layer.className = "Witch";
    layer.armour = 1000.0;
    layer.slots[0].occupied = layer.slots[1].occupied = layer.slots[2].occupied = layer.slots[3].occupied = true;
    layer.slots[0].gem = GemInstance{ 1, "Fireball", 1 };
    layer.slots[1].gem = GemInstance{ 2, "MoltenShell", 1 };
    layer.slots[2].gem = GemInstance{ 3, "Cyclone", 1 };
    layer.slots[3].gem = GemInstance{ 4, "SupportCastOnCriticalStrike", 1, 0, 0, 3,
        { GemInstance{ 5, "IceNova", 1 } } };
    layer.slots[3].linkedAttackSlot = 2;
    StatEngine engine;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto snap = engine.GetSnapshot();
    POE_CHECK_NEAR(snap->expectedPoeLife, 59.0, 1e-9);
    POE_CHECK_NEAR(snap->expectedPoeMana, 103.0, 1e-9);

    SkillSystem skills;
    const auto cast = skills.TryBuildHandCastSpell(0, *snap, layer.slots, 500.0, 206.0, pack, config);
    POE_CHECK(cast && cast->skyrimMagickaCost > 0.0);
    POE_CHECK_NEAR(cast->skyrimMagickaCost, snap->slotStats[0].poeManaCost * 2.0, 1e-9);
    const auto guard = skills.TryActivateMoltenShell(1, *snap, layer.slots, 500.0, 206.0, 118.0, pack, config);
    POE_CHECK(guard.ok && guard.skyrimMagickaCost > 0.0);
    POE_CHECK_NEAR(guard.skyrimMagickaCost, snap->slotStats[1].poeManaCost * 2.0, 1e-9);
    POE_CHECK_NEAR(guard.maxShieldSkyrim, snap->slotStats[1].moltenShellAbsorbCapPoe * 2.0, 1e-9);
    const auto triggered = skills.TryTriggerOnCrit(2, *snap, layer.slots, 500.0, 206.0, pack, config);
    POE_CHECK(triggered && triggered->skyrimMagickaCost > 0.0);
    POE_CHECK_NEAR(triggered->skyrimMagickaCost, snap->triggeredSpellStats.at(5).poeManaCost * 2.0, 1e-9);
}

POE_TEST("P2b physical defense: negative armour floor and pre-normalization Astramentis delta")
{
    POE_CHECK(ArmourReductionPercent(-100.0, 100.0) < 0.0);
    POE_CHECK_NEAR(ArmourPassRatio(-100.0, 100.0), 1.0, 1e-9);
    POE_CHECK_NEAR(ArmourPassRatio(-100.0, 100.0, 15.0), 0.94, 1e-9);
    const auto pack = ContentFixture();
    Config config;
    config.defenseDref = 23.0;
    config.defenseRollback = 0.6;
    for (const auto level : { 1u, 50u, 80u }) {
        StatSnapshot snapshot;
        snapshot.armour = 125.0;
        const double raw = 50.0;
        const double baseline = ConvertDefensePhysicalHit(raw, level, snapshot, pack, config);
        const double expectedNormalization = std::pow(ExpectedPhysicalPass(level, pack, config), 0.6) *
            std::pow(ExpectedPhysicalPass(1, pack, config), 0.4);
        snapshot.flatPhysTakenFromAttacksDelta = -4.0;
        const double withAstramentis = ConvertDefensePhysicalHit(raw, level, snapshot, pack, config);
        const double poeDelta = (withAstramentis - baseline) * expectedNormalization *
            pack.MonsterDamage(level) * pack.Constants().monsterDamageMult / config.defenseDref;
        POE_CHECK_NEAR(poeDelta, -4.0, 1e-9);
    }
}

POE_TEST("P2b spell defense: projectile block uses the higher chance and Shavronne absorbs poison as chaos")
{
    StatSnapshot snapshot;
    snapshot.attackBlockChance = 53.0;
    snapshot.spellBlockChance = 40.0;
    POE_CHECK_NEAR(SpellHitBlockChance(snapshot, true), 53.0, 1e-9);
    POE_CHECK_NEAR(SpellHitBlockChance(snapshot, false), 40.0, 1e-9);
    snapshot.spellBlockChance = 87.0;
    POE_CHECK_NEAR(SpellHitBlockChance(snapshot, true), 87.0, 1e-9);

    EnergyShieldPool shield;
    shield.ResetFull(60.0);
    const auto poison = shield.AbsorbDamage(50.0, 1.0, true, EnergyShieldBypassAilment(AilmentKind::Poison, false));
    POE_CHECK_NEAR(poison.remainingRawDamage, 50.0, 1e-9);
    POE_CHECK_NEAR(poison.newEnergyShield, 60.0, 1e-9);
    const auto shav = shield.AbsorbDamage(50.0, 1.0, true, EnergyShieldBypassAilment(AilmentKind::Poison, true));
    POE_CHECK_NEAR(shav.remainingRawDamage, 20.0, 1e-9);
    POE_CHECK_NEAR(shav.newEnergyShield, 0.0, 1e-9);
    POE_CHECK(EnergyShieldBypassAilment(AilmentKind::Bleed, true) == AilmentKind::Bleed);
}

POE_TEST("P2b vanilla damage: the ailment dispatch accepts attacks and excludes spell effects")
{
    POE_CHECK(CanInflictPoEAilments(VanillaHitSource::Attack));
    POE_CHECK(!CanInflictPoEAilments(VanillaHitSource::MagicEffect));
    // 결정 300: 연결된 원본 주문은 예외
    POE_CHECK(CanInflictPoEAilments(VanillaHitSource::BoundNativeSpell));
}

POE_TEST("P2b ailment threshold uses damage after deflection")
{
    const double afterDeflection = 6.0 * (1.0 - ActiveRuleValues().deflect.baseReductionPercent / 100.0);
    POE_CHECK_NEAR(afterDeflection, 3.6, 1e-9);
    POE_CHECK(PlayerHitMeetsAilmentThreshold(6.0, 100.0));
    POE_CHECK(!PlayerHitMeetsAilmentThreshold(afterDeflection, 100.0));
    POE_CHECK(PlayerHitMeetsAilmentThreshold(5.0, 100.0));
}

POE_TEST("P2b armour break: enemy physical hit bonus expires and excludes physical DoT")
{
    const auto answers = ReadData("poe2/answers/p2b.json");
    bool sawPlayer = false;
    bool sawEnemy = false;
    for (const auto& entry : answers.at("gameRule")) {
        const auto id = entry.at("id").get<std::string>();
        const auto& input = entry.at("input");
        const auto& expected = entry.at("expected");
        ArmourBreakState broken;
        constexpr double appliedAt = 10.0;
        if (id == "armour-break-player") {
            const double end = appliedAt + expected.at("durationSeconds").get<double>();
            broken.ApplyFullyBroken(appliedAt, true);
            POE_CHECK(broken.IsFullyBroken(end - 0.01) && !broken.IsFullyBroken(end));
            POE_CHECK_NEAR((broken.DamageTakenMultiplier(appliedAt, DamageType::Physical, false) - 1.0) * 100.0,
                expected.at("physicalHitBonusPercent"), 1e-9);
            sawPlayer = true;
        } else if (id == "armour-break-enemy") {
            const double duration = input.at("elapsedSeconds");
            const double damage = input.at("damage");
            EnemyArmourBreaks targets;
            targets.Advance(appliedAt, 1);
            POE_CHECK_NEAR(targets.DamageTakenMultiplier(50, 1, DamageType::Physical, false), 1.0, 1e-9);
            targets.ApplyFullyBroken(50, 1);
            targets.Advance(duration - 0.01, 1);
            POE_CHECK_NEAR(damage * targets.DamageTakenMultiplier(50, 1, DamageType::Physical, false), expected.at("physicalHit"), 1e-9);
            POE_CHECK_NEAR(damage * targets.DamageTakenMultiplier(50, 1, DamageType::Physical, true), expected.at("physicalDot"), 1e-9);
            POE_CHECK_NEAR(damage * targets.DamageTakenMultiplier(50, 1, DamageType::Fire, false), expected.at("elementalHit"), 1e-9);
            targets.Advance(0.02, 1);
            POE_CHECK_NEAR(damage * targets.DamageTakenMultiplier(50, 1, DamageType::Physical, false), expected.at("physicalHitAfterExpiry"), 1e-9);
            targets.ApplyFullyBroken(50, 1);
            targets.Advance(0.0, 2);
            targets.ApplyFullyBroken(50, 1);
            targets.Advance(10.0, 1);
            POE_CHECK_NEAR(targets.DamageTakenMultiplier(50, 2, DamageType::Physical, false), 1.0, 1e-9);
            sawEnemy = true;
        }
    }
    POE_CHECK(sawPlayer && sawEnemy);
}

POE_TEST("P2b armour break: mixed hits amplify only the physical damage actually rolled")
{
    EnemyArmourBreaks targets;
    targets.ApplyFullyBroken(50, 1);
    DamagePacket base;
    base.byType[static_cast<std::size_t>(DamageType::Physical)] = { 0.0, 80.0 };
    base.byType[static_cast<std::size_t>(DamageType::Cold)] = { 60.0, 60.0 };

    const auto coldOnly = RollSpellDamagePacket(base, 0.0, 1.0);
    const auto coldDominant = RollSpellDamagePacket(base, 0.5, 1.0);
    const auto physicalDominant = RollSpellDamagePacket(base, 1.0, 1.0);
    POE_CHECK_NEAR(targets.ApplyToDamage(50, 1, 60.0, PhysicalDamageFraction(coldOnly), false), 60.0, 1e-9);
    POE_CHECK_NEAR(targets.ApplyToDamage(50, 1, 100.0, PhysicalDamageFraction(coldDominant), false), 108.0, 1e-9);
    POE_CHECK_NEAR(targets.ApplyToDamage(50, 1, 140.0, PhysicalDamageFraction(physicalDominant), false), 156.0, 1e-9);
    POE_CHECK_NEAR(targets.ApplyToDamage(50, 1, 100.0, 1.0, false), 120.0, 1e-9);
    POE_CHECK_NEAR(targets.ApplyToDamage(50, 1, 100.0, 1.0, true), 100.0, 1e-9);
    targets.Advance(12.0, 1);
    POE_CHECK_NEAR(targets.ApplyToDamage(50, 1, 100.0, PhysicalDamageFraction(coldDominant), false), 100.0, 1e-9);
}

POE_TEST("P2b player rules: Skyrim physical, life and difficulty conversion answer cases")
{
    const auto answers = ReadData("poe2/answers/p2b.json");
    const auto pack = ContentFixture();
    const auto loaded = LoadConfigFromFile(std::filesystem::path(POE_TEST_PLUGIN_DIR) / "dist/SKSE/Plugins/SkyrimPoE.ini");
    POE_CHECK(loaded.fileFound && loaded.warnings.empty());
    for (const auto& entry : answers.at("conversion")) {
        const auto id = entry.at("id").get<std::string>();
        const auto& input = entry.at("input");
        const auto& expected = entry.at("expected");
        const double tolerance = entry.at("tolerance");
        auto config = loaded.config;
        if (id.starts_with("offense-life-")) {
            const auto level = input.at("level").get<std::uint32_t>();
            POE_CHECK_NEAR(config.offenseK, input.at("offenseK"), tolerance);
            POE_CHECK_NEAR(config.offenseRollback, input.at("offenseRollback"), tolerance);
            POE_CHECK_NEAR(OffenseReferenceLife(level, pack, config), expected.at("referenceLife"), tolerance);
        } else if (id.starts_with("physical-profile-")) {
            const auto level = input.at("level").get<std::uint32_t>();
            const double hit = input.at("baseHit");
            config.defenseDref = hit;
            config.defenseRollback = input.at("defenseRollback");
            const auto& profile = pack.ExpectedDefense(level);
            const double gearMult = 1.0 + config.expectedArmorIncrease;
            StatSnapshot armour;
            armour.armour = profile.bestArmour * gearMult;
            const StatSnapshot unarmoured;
            const double armourHit = ConvertDefensePhysicalHit(hit, level, armour, pack, config);
            const double bareHit = ConvertDefensePhysicalHit(hit, level, unarmoured, pack, config);
            const double chance = EvasionHitChance(profile.bestEvasion * gearMult, pack.MonsterAccuracy(level));
            const double normalized = (armourHit + bareHit * chance + bareHit) / (3.0 * hit);
            POE_CHECK_NEAR(normalized, expected.at("normalizedPass"), tolerance);
        } else if (id.starts_with("expected-life-")) {
            const auto level = input.at("level").get<std::uint32_t>();
            const auto* cls = pack.FindClass(input.at("class").get<std::string>());
            POE_CHECK(cls);
            const double health = ComputeSkyrimMaxHealth(input.at("baseSkyrimHealth"), input.at("poeLife"),
                ExpectedLife(level, cls->baseStr, config));
            POE_CHECK_NEAR(health, expected.at("skyrimHealth"), tolerance);
        } else if (id.starts_with("starting-pools-")) {
            Layer1Input layer;
            layer.className = input.at("class").get<std::string>();
            StatEngine engine;
            engine.SetLayer1(layer);
            config.expectedLifeIncrease = config.expectedManaIncrease = 0.0;
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK(snap->str == input.at("startingStrength") && snap->intel == input.at("startingIntelligence"));
            const double health = ComputeSkyrimMaxHealth(123.0, snap->poeMaxLife, snap->expectedPoeLife);
            const auto mana = ComputeMagickaScaling(123.0, snap->poeMaxMana, 0.0, snap->expectedPoeMana);
            POE_CHECK_NEAR(health / 123.0, expected.at("healthMultiplier"), tolerance);
            POE_CHECK_NEAR(mana.skyrimMaxMagicka / 123.0, expected.at("magickaMultiplier"), tolerance);
        } else if (id.starts_with("es-difficulty-")) {
            const auto absorbed = AbsorbWithEnergyShield(input.at("rawDamage"), input.at("difficulty"), false, input.at("energyShield"));
            POE_CHECK_NEAR(absorbed.newEnergyShield, expected.at("esRemaining"), tolerance);
            POE_CHECK_NEAR(absorbed.absorbedEffectiveDamage, expected.at("absorbedEffectiveDamage"), tolerance);
            POE_CHECK_NEAR(absorbed.remainingRawDamage, expected.at("remainingRawDamage"), tolerance);
        } else {
            POE_CHECK(false);
        }
    }
}

POE_TEST("ContentCheck: the rules meta and manifest hash participate in four-pack startup checks")
{
    const std::array<ContentFile, 5> files{{
        { "packs/core.json", std::string(64, 'a') },
        { "packs/tree.json", std::string(64, 'b') },
        { "packs/items.json", std::string(64, 'c') },
        { "packs/rules.json", std::string(64, 'd') },
        { "SkyrimPoE.esp", std::string(64, 'e') },
    }};
    constexpr auto buildId = "1234567890abcdef";
    std::array<json, 4> meta{
        ReadData("packs/gen0/core.json").at("meta"),
        ReadData("packs/gen0/tree.json").at("meta"),
        ReadData("packs/gen0/items.json").at("meta"),
        RulesFixture().at("meta"),
    };
    meta[3].update({ { "game", "poe1" }, { "gameVersion", "3.30" }, { "contentGeneration", 0 } });
    for (auto& entry : meta) {
        entry["buildId"] = buildId;
    }
    json manifest = {
        { "manifestVersion", 1 }, { "game", "poe1" }, { "gameVersion", "3.30" },
        { "contentGeneration", 0 }, { "buildId", buildId },
        { "files", json::array() },
    };
    for (const auto& file : files) {
        manifest["files"].push_back({
            { "path", file.path }, { "sha256", *file.sha256 }, { "size", 123 },
        });
    }
    POE_CHECK(CheckContent(meta, manifest, files, std::nullopt).identity);
    for (auto& entry : meta) {
        entry["playable"] = false;
        POE_CHECK(!CheckContent(meta, manifest, files, std::nullopt).identity);
        entry.erase("playable");
    }
    const auto savedMeta = meta[3];
    meta[3] = nullptr;
    POE_CHECK(!CheckContent(meta, manifest, files, std::nullopt).identity);
    meta[3] = savedMeta;
    meta[3]["schemaVersion"] = 2;
    POE_CHECK(!CheckContent(meta, manifest, files, std::nullopt).identity);
    meta[3] = savedMeta;
    manifest["files"][3]["sha256"] = std::string(64, 'f');
    POE_CHECK(!CheckContent(meta, manifest, files, std::nullopt).identity);
    manifest["files"].erase(3);
    POE_CHECK(!CheckContent(meta, manifest, files, std::nullopt).identity);
}

POE_TEST("P2b enemy rules: positive table entries and stack limit are validated by RulesPack")
{
    const auto root = RulesFixture();
    for (const auto* table : { "life", "damage", "accuracy", "evasion", "ailmentThreshold", "poiseThreshold", "mapLevelLifeMult" }) {
        auto invalid = root;
        invalid["levelTables"][table][67] = 0;
        Reject(invalid.dump(), table);
    }
    auto invalid = root;
    invalid["poison"]["baseMaxStacks"] = 0;
    Reject(invalid.dump(), "baseMaxStacks");
    invalid["poison"]["baseMaxStacks"] = 1.5;
    Reject(invalid.dump(), "baseMaxStacks");
}

POE_TEST("P2b enemy rules: PoB level tables, ailment chances, damage and buildup answers")
{
    const auto answers = ReadData("poe2/answers/p2b.json");
    const auto pack = ContentFixture();
    const auto& rules = ActiveRuleValues();
    for (const auto& entry : answers.at("pob")) {
        const auto id = entry.at("id").get<std::string>();
        const auto& input = entry.at("input");
        const auto& expected = entry.at("expected");
        const double tolerance = entry.at("tolerance");
        constexpr std::uint32_t actor = 1;
        AilmentSystem ailments;
        HitAilmentInput hit;
        if (id.starts_with("thresholds-")) {
            const auto level = input.at("monsterLevel").get<std::uint32_t>();
            POE_CHECK_NEAR(pack.MonsterLife(level), expected.at("life"), tolerance);
            POE_CHECK_NEAR(pack.MonsterDamage(level), expected.at("damage"), tolerance);
            POE_CHECK_NEAR(pack.MonsterAccuracy(level), expected.at("accuracy"), tolerance);
            POE_CHECK_NEAR(rules.levelTables.At(rules.levelTables.evasion, level), expected.at("evasion"), tolerance);
            POE_CHECK_NEAR(MapSystem::AilmentThreshold(level), expected.at("ailmentThreshold"), tolerance);
            POE_CHECK_NEAR(MapSystem::PoiseThreshold(level), expected.at("poiseThreshold"), tolerance);
        } else if (id.starts_with("ignite-chance-") || id.starts_with("shock-chance-")) {
            const bool shock = id.starts_with("shock-");
            const double coefficient = shock ? rules.shock.chanceMultiplier : rules.ignite.chanceMultiplier;
            const double chance = ThresholdAilmentChance(input.at("damage"), input.at("ailmentThreshold"), coefficient,
                input.at("baseChancePercent"), input.at("increasedChancePercent"), input.at("moreChanceMultiplier"));
            POE_CHECK_NEAR(chance, expected.at("chancePercent"), tolerance);
            if (shock) {
                hit.lightningHitPoe = input.at("damage");
                hit.targetAilmentThresholdPoe = input.at("ailmentThreshold");
                hit.shockRoll01 = 0.0;
                POE_CHECK(ailments.ApplyHitAilments(actor, hit).appliedShock);
                POE_CHECK_NEAR(ailments.GetState(actor)->shockRemaining, expected.at("enemyDurationSeconds"), tolerance);
                POE_CHECK_NEAR((ailments.ShockDamageMultiplier(actor) - 1) * 100, expected.at("effectPercent"), tolerance);
                POE_CHECK_NEAR(rules.shock.playerDurationSeconds, expected.at("playerDurationSeconds"), tolerance);
                (void)ailments.TickActor(actor, expected.at("enemyDurationSeconds"), false);
                POE_CHECK(ailments.ShockDamageMultiplier(actor) == 1.0);
            }
        } else if (id.starts_with("chill-breakdown-")) {
            const double raw = RawChillPercent(input.at("coldDamage"), input.at("ailmentThreshold"));
            POE_CHECK_NEAR(raw, expected.at("rawEffectPercent"), tolerance);
            POE_CHECK_NEAR(rules.chill.minPercent, expected.at("minPercent"), tolerance);
            POE_CHECK_NEAR(rules.chill.maxPercent, expected.at("maxPercent"), tolerance);
            // The PoB breakdown's chance column uses a separate strict 1% check.
            POE_CHECK_NEAR(raw > 1.0 ? 100 : 0, expected.at("chanceOnHitPercent"), tolerance);
        } else if (id.starts_with("freeze-")) {
            const auto level = input.at("monsterLevel").get<std::uint32_t>();
            hit.coldHitPoe = input.at("coldDamage");
            hit.targetAilmentThresholdPoe = MapSystem::AilmentThreshold(level);
            hit.targetPoiseThresholdPoe = MapSystem::PoiseThreshold(level);
            hit.isBossOrDragon = id.starts_with("freeze-boss-");
            hit.isMapBoss = input.value("mapBoss", false);
            if (expected.contains("poiseThreshold")) {
                POE_CHECK_NEAR(hit.targetPoiseThresholdPoe, expected.at("poiseThreshold"), tolerance);
            }
            POE_CHECK(!ailments.ApplyHitAilments(actor, hit).appliedFreeze);
            POE_CHECK(ailments.GetState(actor));
            const auto& freeze = ailments.GetState(actor)->poise[static_cast<std::size_t>(PoiseKind::Freeze)];
            POE_CHECK_NEAR(freeze.ratio * 100, expected.at("buildupPercent"), tolerance);
        } else if (id.starts_with("dot-")) {
            const auto kind = input.at("ailment").get<std::string>();
            const double damage = input.at("hitDamage");
            const bool moving = input.at("moving");
            if (kind == "ignite") {
                hit.fireHitPoe = damage;
                hit.igniteChancePct = 100.0;
            } else if (kind == "bleed") {
                hit.physHitPoe = damage;
                hit.bleedChancePct = 100.0;
                hit.aggravatesBleed = input.at("aggravated");
            } else {
                POE_CHECK(kind == "poison");
                hit.physHitPoe = damage * 0.5;
                hit.chaosHitPoe = damage - hit.physHitPoe;
                hit.poisonChancePct = 100.0;
            }
            (void)ailments.ApplyHitAilments(actor, hit);
            const double dps = expected.at("damagePerSecond");
            const double duration = expected.at("durationSeconds");
            POE_CHECK_NEAR(ailments.TickActor(actor, 1, moving).TotalPoe(), dps, tolerance);
            POE_CHECK_NEAR(ailments.TickActor(actor, duration, moving).TotalPoe(), dps * (duration - 1), tolerance);
            POE_CHECK_NEAR(ailments.TickActor(actor, 1, moving).TotalPoe(), 0, tolerance);
        } else if (id == "poison-base-stacks") {
            hit.poisonChancePct = 100.0;
            const auto& hits = input.at("hitDamage");
            for (const auto& damage : hits) {
                hit.chaosHitPoe = damage;
                (void)ailments.ApplyHitAilments(actor, hit);
                POE_CHECK(ailments.GetState(actor)->activePoisonCount == expected.at("activeStacks").get<std::size_t>());
            }
            const double duration = expected.at("durationSeconds");
            const double damagePerSecond = expected.at("damagePerSecond");
            POE_CHECK_NEAR(ailments.TickActor(actor, duration + 1, false).chaosPoeDamage, damagePerSecond * duration, tolerance);
            POE_CHECK(ailments.GetState(actor) == nullptr);
        }
    }
}

POE_TEST("P2b enemy rules: game-rule chill, freeze and flammability sequences")
{
    const auto answers = ReadData("poe2/answers/p2b.json");
    const auto& rules = ActiveRuleValues();
    auto cases = answers.at("gameRule");
    const auto& projectCases = answers.at("project");
    const auto independentRolls = std::ranges::find_if(projectCases, [](const auto& entry) {
        return entry.at("id") == "ailment-independent-rolls";
    });
    POE_CHECK(independentRolls != projectCases.end());
    cases.push_back(*independentRolls);
    for (const auto& entry : cases) {
        const auto id = entry.at("id").get<std::string>();
        const auto& input = entry.at("input");
        const auto& expected = entry.at("expected");
        const double tolerance = entry.at("tolerance");
        constexpr std::uint32_t actor = 1;
        AilmentSystem ailments;
        HitAilmentInput hit;
        if (id.starts_with("ailment-handoff-")) {
            const auto kind = id.substr(std::string("ailment-handoff-").size());
            const double weakAt = input.at("weakAt");
            if (kind == "chill" || kind == "shock") {
                const double strong = input.at("strongPercent");
                const double weak = input.at("weakPercent");
                const double expires = input.at("strongExpires");
                hit.targetFreezeImmune = true;
                if (kind == "chill") {
                    hit.coldHitPoe = strong / rules.chill.effectMultiplier * hit.targetAilmentThresholdPoe;
                } else {
                    hit.lightningHitPoe = 100.0;
                    hit.shockChancePct = 100.0;
                }
                (void)ailments.ApplyHitAilments(actor, hit);
                (void)ailments.TickActor(actor, weakAt, false);
                if (kind == "chill") {
                    hit.coldHitPoe = weak / rules.chill.effectMultiplier * hit.targetAilmentThresholdPoe;
                    (void)ailments.ApplyHitAilments(actor, hit);
                } else {
                    ailments.ProliferateIgniteAndShock(actor, 0.0, 0.0, weak / 100.0, expires, false, weakAt);
                }
                const auto effect = [&]() {
                    return 100.0 * (kind == "chill" ? ailments.ChillSlowRatio(actor) :
                        ailments.ShockDamageMultiplier(actor) - 1.0);
                };
                POE_CHECK_NEAR(effect(), expected.at("effects")[0], tolerance);
                (void)ailments.TickActor(actor, expires - weakAt, false);
                POE_CHECK_NEAR(effect(), expected.at("effects")[1], tolerance);
                (void)ailments.TickActor(actor, weakAt, false);
                POE_CHECK_NEAR(effect(), expected.at("effects")[2], tolerance);
            } else {
                const auto hitWith = [&](double damage) {
                    if (kind == "ignite") {
                        hit.fireHitPoe = damage;
                        hit.igniteChancePct = 100.0;
                    } else if (kind == "bleed") {
                        hit.physHitPoe = damage;
                        hit.bleedChancePct = 100.0;
                    } else {
                        POE_CHECK(kind == "poison");
                        hit.chaosHitPoe = damage;
                        hit.poisonChancePct = 100.0;
                    }
                    (void)ailments.ApplyHitAilments(actor, hit);
                };
                hitWith(input.at("strongHit"));
                (void)ailments.TickActor(actor, weakAt, false);
                hitWith(input.at("weakHit"));
                POE_CHECK_NEAR(ailments.TickActor(actor, input.at("crossingTick"), false).TotalPoe(),
                    expected.at("damageThroughCrossing"), tolerance);
                POE_CHECK_NEAR(ailments.TickActor(actor, weakAt, false).TotalPoe(), expected.at("remainingDamage"), tolerance);
            }
        } else if (id.starts_with("ailment-rarity-") || id == "ailment-freeze-resistance") {
            const auto rarity = input.value("rarity", std::string{});
            if (rarity == "magic") hit.targetRarity = MonsterRarity::Magic;
            if (rarity == "rare") hit.targetRarity = MonsterRarity::Rare;
            hit.isBossOrDragon = input.value("unique", false);
            hit.isMapBoss = input.value("mapBoss", false);
            hit.coldHitPoe = input.at("coldDamage");
            hit.targetPoiseThresholdPoe = input.at("poiseThreshold");
            hit.coldDamageAfterResistanceMultiplier = 1.0 - input.value("coldResistancePercent", 0.0) / 100.0;
            POE_CHECK(!ailments.ApplyHitAilments(actor, hit).appliedFreeze);
            const auto* state = ailments.GetState(actor);
            POE_CHECK(state != nullptr);
            POE_CHECK_NEAR(state->poise[static_cast<std::size_t>(PoiseKind::Freeze)].ratio * 100.0,
                expected.at("buildupPercent"), tolerance);
            if (expected.contains("chillPercent")) {
                POE_CHECK_NEAR(ailments.ChillSlowRatio(actor) * 100.0, expected.at("chillPercent"), tolerance);
            }
        } else if (id == "ailment-independent-rolls") {
            const double damage = input.at("damagePerType");
            const double chance = input.at("chance");
            hit.targetAilmentThresholdPoe = input.at("threshold");
            hit.physHitPoe = hit.fireHitPoe = hit.lightningHitPoe = damage;
            hit.igniteChancePct = chance - damage / hit.targetAilmentThresholdPoe * rules.ignite.chanceMultiplier;
            hit.shockChancePct = chance - damage / hit.targetAilmentThresholdPoe * rules.shock.chanceMultiplier;
            hit.bleedChancePct = hit.poisonChancePct = chance;
            const auto& rolls = input.at("rolls");
            hit.igniteRoll01 = rolls[0];
            hit.shockRoll01 = rolls[1];
            hit.bleedRoll01 = rolls[2];
            hit.poisonRoll01 = rolls[3];
            const auto result = ailments.ApplyHitAilments(actor, hit);
            const auto& applied = expected.at("applied");
            POE_CHECK(result.appliedIgnite == applied[0].get<bool>());
            POE_CHECK(result.appliedShock == applied[1].get<bool>());
            POE_CHECK(result.appliedBleed == applied[2].get<bool>());
            POE_CHECK(result.appliedPoison == applied[3].get<bool>());
        } else if (id == "ailment-flammability-chance-bonus") {
            hit.fireHitPoe = input.at("fireDamage");
            hit.targetAilmentThresholdPoe = input.at("threshold");
            hit.igniteChancePct = input.at("firstBonus");
            hit.igniteRoll01 = 1.0;
            POE_CHECK(!ailments.ApplyHitAilments(actor, hit).appliedIgnite);
            POE_CHECK_NEAR(ailments.FlammabilityChancePercent(actor), expected.at("magnitudeByHit")[0], tolerance);
            hit.igniteChancePct = 0.0;
            hit.igniteRoll01 = input.at("secondRoll");
            POE_CHECK(ailments.ApplyHitAilments(actor, hit).appliedIgnite == expected.at("secondIgnites").get<bool>());
            POE_CHECK_NEAR(ailments.FlammabilityChancePercent(actor), expected.at("magnitudeByHit")[1], tolerance);
        } else if (id.starts_with("chill-game-")) {
            hit.coldHitPoe = input.at("coldDamage");
            hit.targetAilmentThresholdPoe = input.at("ailmentThreshold");
            hit.targetFreezeImmune = true;
            hit.isCrit = true;
            const auto applied = ailments.ApplyHitAilments(actor, hit);
            POE_CHECK(applied.appliedChill == expected.at("applies").get<bool>());
            POE_CHECK_NEAR(ailments.ChillSlowRatio(actor) * 100, expected.at("effectPercent"), tolerance);
            if (applied.appliedChill) {
                POE_CHECK_NEAR(ailments.GetState(actor)->chillRemaining, 8.0, tolerance);
                (void)ailments.TickActor(actor, 8.0, false);
                POE_CHECK(ailments.GetState(actor) == nullptr);
            }
        } else if (id == "freeze-game-buildup") {
            hit.targetPoiseThresholdPoe = input.at("poiseThreshold");
            const auto& steps = input.at("steps");
            double previousTime = 0.0;
            for (std::size_t i = 0; i < steps.size(); ++i) {
                const double now = steps[i].at("timeSeconds");
                (void)ailments.TickActor(actor, now - previousTime, false);
                hit.coldHitPoe = steps[i].at("coldDamage");
                (void)ailments.ApplyHitAilments(actor, hit);
                POE_CHECK(ailments.IsFrozen(actor) == expected.at("steps")[i].at("frozen").get<bool>());
                const auto* state = ailments.GetState(actor);
                const double buildup = state ? state->poise[static_cast<std::size_t>(PoiseKind::Freeze)].ratio : 0.0;
                POE_CHECK_NEAR(buildup * 100, expected.at("steps")[i].at("buildupPercent"), tolerance);
                previousTime = now;
            }
        } else if (id.starts_with("ignite-flammability-")) {
            const bool player = input.at("target") == "player";
            const auto& hits = input.at("hits");
            hit.targetAilmentThresholdPoe = input.at("ailmentThreshold");
            hit.isCrit = true;
            Flammability flammability;
            double previousTime = 0.0;
            for (std::size_t i = 0; i < hits.size(); ++i) {
                const double now = hits[i].at("timeSeconds");
                hit.fireHitPoe = hits[i].at("fireDamage");
                const double chance = expected.at("chancePercentByHit")[i];
                if (player) {
                    // Only the mechanic is shared. Enemy hits on the Skyrim player keep their project chances.
                    flammability.Tick(now - previousTime);
                    flammability.AddHit(hit.fireHitPoe, hit.targetAilmentThresholdPoe,
                        rules.ignite.flammabilityPlayerDurationSeconds);
                    POE_CHECK_NEAR(flammability.ChancePercent(), chance, tolerance);
                } else {
                    (void)ailments.TickActor(actor, now - previousTime, false);
                    const auto applied = ailments.ApplyHitAilments(actor, hit);
                    POE_CHECK_NEAR(ailments.FlammabilityChancePercent(actor), chance, tolerance);
                    if (i < 2) {
                        POE_CHECK(applied.appliedIgnite == (chance > hit.igniteRoll01 * 100));
                    }
                }
                previousTime = now;
            }
        }
    }
}

POE_TEST("P2b enemy rules: buildup sources, death cleanup and reload cleanup")
{
    constexpr std::uint32_t first = 1;
    constexpr std::uint32_t second = 2;
    AilmentSystem ailments;
    HitAilmentInput hit;
    hit.coldHitPoe = hit.fireHitPoe = 100.0;
    const auto ordinary = ailments.ApplyHitAilments(first, hit);
    POE_CHECK(ordinary.appliedFreeze);
    POE_CHECK(!ordinary.appliedElectrocute && !ordinary.appliedHeavyStun && !ordinary.appliedPin);
    const auto* active = ailments.GetState(first);
    for (const auto kind : { PoiseKind::Electrocute, PoiseKind::HeavyStun, PoiseKind::Pin }) {
        POE_CHECK(active->poise[static_cast<std::size_t>(kind)].IsEmpty());
    }
    hit.electrocuteHitPoe = hit.heavyStunHitPoe = hit.pinHitPoe = 1000.0;
    const auto supplied = ailments.ApplyHitAilments(second, hit);
    POE_CHECK(supplied.appliedElectrocute && supplied.appliedHeavyStun && supplied.appliedPin);
    ailments.ClearAilment(first, AilmentKind::Freeze);
    POE_CHECK(!ailments.IsFrozen(first));
    POE_CHECK(!ailments.GetState(first)->flammability.IsEmpty());
    ailments.RemoveActor(first);
    POE_CHECK(ailments.GetState(first) == nullptr);
    ailments.ClearAll();
    POE_CHECK(ailments.ActiveActorIds().empty());
    POE_CHECK(!ailments.IsFrozen(second) && ailments.FlammabilityChancePercent(second) == 0);
    POE_CHECK(ailments.ApplyHitAilments(second, hit).appliedFreeze);
}

POE_TEST("P2b enemy rules: flammability hits between ticks keep distinct expiry times")
{
    AilmentSystem ailments;
    HitAilmentInput hit;
    hit.targetAilmentThresholdPoe = 1000.0;
    hit.fireHitPoe = 1000.0;
    hit.igniteRoll01 = 1.0;
    (void)ailments.ApplyHitAilments(1, hit, 0.05);
    (void)ailments.ApplyHitAilments(1, hit, 0.15);
    (void)ailments.TickActor(1, 8.0, false);
    POE_CHECK_NEAR(ailments.FlammabilityChancePercent(1), 40.0, 1e-9);

    // The first instance expired. The second instance and the current hit form 40%, below this roll.
    hit.igniteRoll01 = 0.5;
    POE_CHECK(!ailments.ApplyHitAilments(1, hit, 0.10).appliedIgnite);
    (void)ailments.TickActor(1, 0.16, false);
    POE_CHECK_NEAR(ailments.FlammabilityChancePercent(1), 20.0, 1e-9);
}

POE_TEST("P2b enemy rules: hits between ticks age buildup and start damage at impact")
{
    AilmentSystem ailments;
    HitAilmentInput hit;
    const auto& rules = ActiveRuleValues();
    const double coldForFullPoise = hit.targetPoiseThresholdPoe / rules.freeze.damageScale;
    hit.coldHitPoe = coldForFullPoise * 0.99;
    (void)ailments.ApplyHitAilments(1, hit);
    (void)ailments.TickActor(1, rules.poise.enemyDecayDelayMilliseconds / 1000.0, false);
    hit.coldHitPoe = coldForFullPoise * 0.011;
    POE_CHECK(!ailments.ApplyHitAilments(1, hit, 0.24).appliedFreeze);
    POE_CHECK_NEAR(ailments.GetState(1)->poise[static_cast<std::size_t>(PoiseKind::Freeze)].ratio, 0.989, 1e-9);

    hit.coldHitPoe = coldForFullPoise * 2.0;
    hit.fireHitPoe = 100.0;
    hit.igniteChancePct = 100.0;
    const auto result = ailments.ApplyHitAilments(2, hit, 0.24);
    POE_CHECK(result.appliedFreeze && result.appliedIgnite);
    const auto damage = ailments.TickActor(2, 0.25, false);
    POE_CHECK_NEAR(damage.firePoeDamage, 0.01 * 100.0 * rules.ignite.damagePercentPerMinute / 6000.0, 1e-9);
    POE_CHECK_NEAR(ailments.GetState(2)->poise[static_cast<std::size_t>(PoiseKind::Freeze)].activeRemaining,
        rules.freeze.enemyDurationSeconds - 0.01, 1e-9);
}

POE_TEST("P2b enemy rules: the killing cold hit makes a fresh victim eligible for Herald of Ice")
{
    AilmentSystem ailments;
    HitAilmentInput killingHit;
    killingHit.coldHitPoe = 50.0;
    killingHit.targetPoiseThresholdPoe = 1000.0;
    constexpr std::uint32_t victim = 1;
    POE_CHECK(!ailments.IsChilledOrFrozen(victim));
    const auto result = ailments.ApplyHitAilments(victim, killingHit);
    POE_CHECK(result.appliedChill && !result.appliedFreeze);
    POE_CHECK(ailments.IsChilledOrFrozen(victim));
    ailments.RemoveActor(victim);
    POE_CHECK(!ailments.IsChilledOrFrozen(victim));
}

POE_TEST("P2b enemy rules: a zero lightning roll cannot borrow cold damage")
{
    const auto cold = static_cast<std::size_t>(DamageType::Cold);
    const auto lightning = static_cast<std::size_t>(DamageType::Lightning);
    DamagePacket spell;
    spell.byType[cold] = { 100.0, 100.0 };
    spell.byType[lightning] = { 0.0, 200.0 };
    const auto rolled = RollSpellDamagePacket(spell, 0.0, 2.0);
    POE_CHECK(rolled.byType[cold].min == 200.0 && rolled.byType[cold].max == 200.0);
    POE_CHECK(rolled.byType[lightning].min == 0.0 && rolled.byType[lightning].max == 0.0);
    POE_CHECK(rolled.TotalAverage() == 200.0);

    HitAilmentInput hit;
    hit.coldHitPoe = rolled.byType[cold].min;
    hit.lightningHitPoe = rolled.byType[lightning].min;
    hit.targetPoiseThresholdPoe = 300.0;
    hit.shockChancePct = 100.0;
    AilmentSystem ailments;
    const auto result = ailments.ApplyHitAilments(1, hit);
    POE_CHECK(result.appliedFreeze && !result.appliedShock);
}

static void CheckMorningStar()
{
    PassiveStatTotals p;
    p.poe2 = p.choiceRules = true;
    EnemyArmourBreaks state;
    state.Clear(7);
    POE_CHECK(!state.TrySunder(1, 7, 20, 0));
    POE_CHECK(!state.Accumulate(1, 7, 100, 50, p));
    POE_CHECK(!state.TrySunder(1, 7, 20, 0));
    POE_CHECK(state.Accumulate(1, 7, 100, 50, p));
    const auto physical = [&] { return state.DamageTakenMultiplier(1, 7, DamageType::Physical, false); };
    POE_CHECK(physical() == 1.25);
    state.Advance(10, 7);
    POE_CHECK(!state.TrySunder(1, 6, 20, 0) && !state.TrySunder(1, 7, 20, 20));
    POE_CHECK(state.TrySunder(1, 7, 20, 19.99) && physical() == 1.50);
    POE_CHECK(!state.Accumulate(1, 7, 100, 100, p));
    POE_CHECK(state.DamageTakenMultiplier(1, 7, DamageType::Fire, false) == 1.0);
    POE_CHECK(state.DamageTakenMultiplier(1, 7, DamageType::Physical, true) == 1.0);
    state.Advance(10, 7);
    POE_CHECK(state.TrySunder(1, 7, 15, 0) && physical() == 1.50);
    POE_CHECK(state.TrySunder(1, 7, 120, 99.99) && !state.TrySunder(1, 7, 120, 100));
    POE_CHECK(physical() == 1.50);
    state.Advance(15, 7);
    POE_CHECK(physical() == 1.0 && !state.TrySunder(1, 7, 20, 0));
    p.fullyBrokenFire = true;
    p.fullyBrokenEffectIncPct = 20;
    p.armourBreakDurationIncPct = 100;
    POE_CHECK(state.Accumulate(1, 7, 100, 100, p));
    POE_CHECK(state.TrySunder(1, 7, 20, 0));
    state.Advance(29, 7);
    POE_CHECK_NEAR(state.DamageTakenMultiplier(1, 7, DamageType::Fire, false), 1.60, 1e-9);
    state.Advance(1, 7);
    POE_CHECK(physical() == 1.0);
    ArmourBreakState player;
    player.ApplyFullyBroken(0, true);
    POE_CHECK(!player.Sunder(1));
}

POE_TEST("1.0 presence armour mitigates only physical damage and never increases an unprotected hit")
{
    POE_CHECK_NEAR(AllyArmourDamage(100, 60, 66, 50), 40 + 60 * ArmourPassRatio(66, 50), 1e-8);
    POE_CHECK(AllyArmourDamage(100, 0, 66, 50) == 100);
    POE_CHECK(AllyArmourDamage(100, 60, 0, 50) == 100);
    POE_CHECK_NEAR(AllyArmourDamage(100, 300, 66, 50), 100 * ArmourPassRatio(66, 50), 1e-8);
}

POE_TEST("P2 1.0 client trial: target duration, refresh, partial last tick and armour hit scope")
{
    const auto answer = ReadData("poe2/answers/p2-combat-1.0.json");
    POE_CHECK(answer.at("tag") == "poe2_production/tags/" + std::string(kClientDataVersion));
    const auto& v = answer.at("values");
    const auto* baseline = GetRulesPack();
    POE_CHECK_NEAR(ActiveRuleValues().bleed.durationSeconds, 5.0, 0);
    POE_CHECK_NEAR(ActiveRuleValues().bleed.playerDurationSeconds, 5.0, 0);
    {
        auto fixture = RulesFixture();
        for (const auto section : {"armour", "ignite", "poison"})
            fixture.at(section).update(v.at(section));
        fixture.at("bleed").at("damagePercentPerMinute") = v.at("bleed").at("damagePercentPerMinute");
        fixture.at("bleed").at("durationSeconds") = v.at("bleed").at("enemySeconds");
        fixture["bleed"]["playerDurationSeconds"] = v.at("bleed").at("playerSeconds");
        Reject(fixture.dump(), "unsupported rules");
        fixture["meta"].update({{"game","poe2"}, {"gameVersion","1.0-preview"}, {"schemaVersion",2},
            {"contentGeneration",1}, {"playable",false}});
        auto bad = fixture;
        bad["bleed"].erase("playerDurationSeconds");
        Reject(bad.dump(), "unsupported rules");
        const ScopedRulesOverride trial(fixture);
        CheckMorningStar();
        const auto& loaded = ActiveRuleValues();
        POE_CHECK_NEAR(loaded.bleed.durationSeconds, 8, 0);
        POE_CHECK_NEAR(loaded.bleed.playerDurationSeconds, 5, 0);
        POE_CHECK_NEAR(loaded.bleed.damagePercentPerMinute, 1800, 0);
        POE_CHECK_NEAR(loaded.ignite.durationSeconds, 5, 0);
        POE_CHECK_NEAR(loaded.poison.durationSeconds, 4, 0);
        for (const bool player : {false, true}) {
            ArmourBreakState broken;
            broken.ApplyFullyBroken(1.0, player);
            const double end = player ? 5.0 : 16.0;
            POE_CHECK(broken.IsFullyBroken(end - 0.01) && !broken.IsFullyBroken(end));
            POE_CHECK_NEAR(broken.DamageTakenMultiplier(2, DamageType::Physical, false), player ? 1.0 : 1.25, 0);
            POE_CHECK_NEAR(broken.DamageTakenMultiplier(2, DamageType::Physical, true), 1.0, 0);
            POE_CHECK_NEAR(broken.DamageTakenMultiplier(2, DamageType::Fire, false), 1.0, 0);
        }
        AilmentSystem system;
        HitAilmentInput hit;
        hit.physHitPoe = hit.fireHitPoe = 100;
        hit.bleedChancePct = hit.igniteChancePct = hit.poisonChancePct = 100;
        const auto applied = system.ApplyHitAilments(1, hit);
        POE_CHECK(applied.appliedBleed && applied.appliedIgnite && applied.appliedPoison);
        const auto first = system.TickActor(1, 3.75, false);
        POE_CHECK_NEAR(first.physPoeDamage, 112.5, 1e-8);
        POE_CHECK_NEAR(first.firePoeDamage, 75, 1e-8);
        POE_CHECK_NEAR(first.chaosPoeDamage, 75, 1e-8);
        const auto last = system.TickActor(1, 6.0, false);
        POE_CHECK_NEAR(last.physPoeDamage, 127.5, 1e-8);
        POE_CHECK_NEAR(last.firePoeDamage, 25, 1e-8);
        POE_CHECK_NEAR(last.chaosPoeDamage, 5, 1e-8);
        POE_CHECK_NEAR(system.TickActor(1, 1, true).TotalPoe(), 0, 0);

        hit.skill.blackfireBolt = true;
        const auto blackfire = system.ApplyHitAilments(3, hit);
        POE_CHECK(blackfire.appliedIgnite);
        POE_CHECK_NEAR(blackfire.igniteTotalPoe, 120, 1e-8);
        POE_CHECK_NEAR(system.TickActor(3, 5, false).firePoeDamage, 100, 1e-8);
        POE_CHECK_NEAR(system.TickActor(3, 2, false).firePoeDamage, 20, 1e-8);
        hit.skill.blackfireBolt = false;
        hit.skill.holyflameStrike = true;
        POE_CHECK(system.ApplyHitAilments(4, hit).appliedIgnite);
        POE_CHECK(system.GetState(4)->debuffs.holyflameIgnite);
        (void)system.TickActor(4, 4, false);
        hit.skill.holyflameStrike = false;
        POE_CHECK(system.ApplyHitAilments(4, hit).appliedIgnite);
        (void)system.TickActor(4, 1, false);
        POE_CHECK(system.GetState(4) && !system.GetState(4)->debuffs.holyflameIgnite);
        POE_CHECK(system.ApplyHitAilmentsAt(5, hit, 0, false).appliedIgnite);
        hit.skill.holyflameStrike = true;
        POE_CHECK(system.ApplyHitAilmentsAt(5, hit, 0.125, false).appliedIgnite);
        const auto onset = system.TickActorAt(5, 0.25, false);
        POE_CHECK_NEAR(onset.firePoeDamage, 5, 1e-8);
        POE_CHECK_NEAR(onset.holyFire, 2.5, 1e-8);
        (void)system.TickActorAt(5, 5, false);
        const auto end = system.TickActorAt(5, 5.25, false);
        POE_CHECK_NEAR(end.holyFire, 2.5, 1e-8);
        POE_CHECK_NEAR(end.holyBleed, 3.75, 1e-8);
        hit.skill.holyflameStrike = false;
        hit.igniteChancePct = hit.poisonChancePct = hit.fireHitPoe = 0;
        POE_CHECK(system.ApplyHitAilments(2, hit).appliedBleed);
        POE_CHECK_NEAR(system.TickActor(2, 7.5, true).physPoeDamage, 450, 1e-8);
        hit.physHitPoe = 50;
        POE_CHECK(system.ApplyHitAilments(2, hit).appliedBleed);
        POE_CHECK_NEAR(system.TickActor(2, 1, false).physPoeDamage, 22.5, 1e-8);
        POE_CHECK_NEAR(system.TickActor(2, 8, false).physPoeDamage, 105, 1e-8);
    }
    POE_CHECK(GetRulesPack() == baseline);
    POE_CHECK_NEAR(ActiveRuleValues().bleed.damagePercentPerMinute, 900, 0);
    POE_CHECK_NEAR(ActiveRuleValues().poison.durationSeconds, 2, 0);
    POE_CHECK_NEAR(ActiveRuleValues().ignite.durationSeconds, 4, 0);
}

void CheckTrialPenetrationSockets(const DataPack& pack);

namespace
{
    void CheckBlackfireAndPresence(const Gen1ItemPack& pack)
    {
        Gen1ItemRecord bolt;
        bolt.baseId = "base.Blackfire_Crossbow";
        bolt.itemLevel = 80;
        const Gen1EquipmentCategory crossbow{Gen1ItemFamily::Crossbow, std::nullopt};
        const auto base = ComputeGen1ItemStats(pack, crossbow, 80, &bolt);
        POE_CHECK(base && base->local.weapon.physMin == 11 && base->local.weapon.physMax == 66);
        POE_CHECK(base->local.fire.min == 6 && base->local.fire.max == 36);
        const auto& split = base->local.weaponLocal;
        POE_CHECK(split.blackfire);
        POE_CHECK_NEAR(split.hit.byType[1], 42.0 / 119.0, 1e-9);
        POE_CHECK_NEAR(split.hit.Damage(), 1.0, 1e-9);
        for (auto level : {44u, 45u, 66u, 67u}) {
            const auto curve = ComputeGen1ItemStats(pack, crossbow, level);
            POE_CHECK(curve && curve->local.weaponLocal.blackfire == (level >= 45 && level <= 66));
            POE_CHECK(curve->local.weaponLocal.hit.HasElemental() == curve->local.weaponLocal.blackfire);
            POE_CHECK_NEAR(curve->local.weaponLocal.hit.Damage(), 1.0, 1e-9);
        }
        bolt.rarity = Gen1Rarity::Magic;
        bolt.affixes.push_back({"affix.LocalAddedPhysicalDamage1", Gen1AffixType::Prefix, {2, 5}});
        const auto added = ComputeGen1ItemStats(pack, crossbow, 80, &bolt);
        POE_CHECK(added && added->local.weapon.physMin == 13 && added->local.weapon.physMax == 71);
        // 고정 물리 피해는 아이템 레벨 80의 곡선 베이스 평균으로 나눈다.
        const auto& curve80 = pack.WeaponAt(Gen1ItemFamily::Crossbow, 80)->weapon;
        const double phys = 77.0 / 119.0 + 3.5 / (0.5 * (curve80.physMin + curve80.physMax));
        const double fire = 42.0 / 119.0;
        auto boltScale = added->local.weaponLocal.hit;
        POE_CHECK_NEAR(boltScale.Damage(), phys + fire, 1e-9);
        boltScale.Increase(0, 100);
        auto damage = boltScale.Split(100 * boltScale.Damage());
        POE_CHECK_NEAR(damage.byType[0].Average(), 200 * phys, 1e-8);
        POE_CHECK_NEAR(damage.byType[1].Average(), 100 * fire, 1e-8);
        PassiveStatTotals passives;
        passives.convertToFirePct = 50;
        ConvertGlobalHitDamage(damage, passives, false);
        POE_CHECK_NEAR(damage.byType[0].Average(), 100 * phys, 1e-8);
        POE_CHECK_NEAR(damage.byType[1].Average(), 100 * (phys + fire), 1e-8);
        bolt.implicitValues = {20};
        const auto stale = ComputeGen1ItemStats(pack, crossbow, 80, &bolt);
        POE_CHECK(stale && !stale->local.weaponLocal.blackfire && !stale->local.weaponLocal.hit.HasElemental());

        Gen1ItemRecord chest;
        chest.baseId = "base.Champion_Cuirass";
        chest.itemLevel = 80;
        const Gen1EquipmentCategory body{Gen1ItemFamily::Body, Gen1Defence::Heavy};
        for (const double roll : {10.0, 15.0}) {
            chest.implicitValues = {roll};
            std::vector<std::uint8_t> bytes;
            Gen1ItemRecord decoded;
            POE_CHECK(WriteGen1ItemRecord(chest, bytes) && ReadGen1ItemRecord(bytes, decoded) && decoded == chest);
            const auto armour = ComputeGen1ItemStats(pack, body, 80, &decoded);
            POE_CHECK(armour && armour->local.armour == 446 && armour->global.allyPresenceArmour == (roll == 10 ? 44 : 66));
            const auto card = BuildGen1EquipmentPayload(pack, decoded);
            POE_CHECK(card && card->at("implicit").at(0).at("rollable") == true);
        }
        chest.rarity = Gen1Rarity::Magic;
        chest.affixes.push_back({"affix.LocalIncreasedPhysicalDamageReductionRating1", Gen1AffixType::Prefix, {24}});
        const auto bonus = ComputeGen1ItemStats(pack, body, 80, &chest);
        POE_CHECK(bonus && bonus->local.armour == 470 && bonus->global.allyPresenceArmour == 70);
        chest.implicitValues.clear();
        const auto legacy = ComputeGen1ItemStats(pack, body, 80, &chest);
        POE_CHECK(legacy && !legacy->global.allyPresenceArmour);
    }

    void CheckDevArmour(const Gen1ItemPack& pack)
    {
        CheckMorningStar();
        CheckBlackfireAndPresence(pack);
        std::mt19937_64 rng(123);
        {
            Gen1ItemRecord vest;
            vest.baseId = "base.Exquisite_Vest";
            vest.itemLevel = 80;
            const Gen1EquipmentCategory body{Gen1ItemFamily::Body, Gen1Defence::Light};
            const auto stats = ComputeGen1ItemStats(pack, body, 80, &vest);
            POE_CHECK(stats && stats->global.armourMovementPenaltyPct == 3 &&
                stats->global.ignoreArmourMovementPenalties == 1 && !stats->local.weaponLocal.skillMovementPenaltyReductionPct);
            const auto card = BuildGen1EquipmentPayload(pack, vest);
            POE_CHECK(card && card->at("implicit").at(0).at("rollable") == true);
            const auto untracked = ComputeGen1ItemStats(pack, {Gen1ItemFamily::Body, Gen1Defence::Heavy}, 68);
            POE_CHECK(untracked && untracked->global.armourMovementPenaltyPct == 5 &&
                !untracked->global.ignoreArmourMovementPenalties);
            Gen1ItemRecord shield;
            shield.baseId = "base.Aureate_Targe";
            shield.itemLevel = 80;
            const auto shieldStats = ComputeGen1ItemStats(pack, {Gen1ItemFamily::Shield, std::nullopt}, 80, &shield);
            POE_CHECK(shieldStats && shieldStats->global.armourMovementPenaltyPct == 1.5);
            PassiveStatTotals merged = stats->global;
            merged.Merge(shieldStats->global);
            POE_CHECK(merged.armourMovementPenaltyPct == 4.5 && merged.ignoreArmourMovementPenalties == 1);
        }
        {
            Gen1ItemRecord alloy;
            alloy.baseId = "base.Alloy_Crossbow";
            alloy.itemLevel = 80;
            const Gen1EquipmentCategory crossbow{Gen1ItemFamily::Crossbow, std::nullopt};
            std::vector<std::uint8_t> bytes;
            Gen1ItemRecord saved;
            POE_CHECK(WriteGen1ItemRecord(alloy, bytes) && ReadGen1ItemRecord(bytes, saved) && saved == alloy);
            POE_CHECK(ValidateGen1ItemAgainstPack(pack, saved));
            const auto prior = ComputeGen1ItemStats(pack, crossbow, 80, &saved);
            POE_CHECK(prior && prior->isTracked && !prior->local.weaponLocal.skillMovementPenaltyReductionPct);
            const auto priorCard = BuildGen1EquipmentPayload(pack, saved);
            POE_CHECK(priorCard && priorCard->at("implicit").at(0).at("rollable") == false);
            const auto* base = pack.FindBase(alloy.baseId);
            POE_CHECK(base && base->implicitLines.size() == 1);
            saved.implicitValues = RollGen1ItemValues(base->implicitLines, rng);
            POE_CHECK(saved.implicitValues.size() == 1 && saved.implicitValues.front() >= 10 &&
                saved.implicitValues.front() <= 15);
            for (const double roll : {9., 10., 10.5, 15., 16.}) {
                saved.implicitValues = {roll};
                const bool valid = roll == 10 || roll == 15;
                const auto stats = ComputeGen1ItemStats(pack, crossbow, 80, &saved);
                POE_CHECK(stats && stats->local.weaponLocal.skillMovementPenaltyReductionPct == (valid ? roll : 0) &&
                    !stats->global.armourMovementPenaltyPct && !stats->global.ignoreArmourMovementPenalties);
                const auto card = BuildGen1EquipmentPayload(pack, saved);
                POE_CHECK(card && card->at("implicit").at(0).at("rollable") == valid);
            }
        }
        for (const auto id : {"base.Artillery_Bow", "base.Obliterator_Bow", "base.Lumen_Mace", "base.Colosseum_Plate", "base.Execratus_Hammer", "base.Dedalian_Crossbow", "base.Conqueror_Plate", "base.Construct_Hammer", "base.Fortified_Hammer",
                 "base.Elegant_Crossbow", "base.Piercing_Crossbow",
                 "base.Bleak_Crossbow", "base.Engraved_Crossbow", "base.Varnished_Crossbow",
                 "base.Dyad_Crossbow", "base.Gemini_Crossbow", "base.Twin_Crossbow",
                 "base.Enlightened_Robe"}) {
            const auto* base = pack.FindBase(id);
            POE_CHECK(base && base->implicitLines.size() == 1);
            const auto& line = base->implicitLines.front();
            const bool plate = base->id == "base.Conqueror_Plate";
            POE_CHECK(line.ranges.empty());
            const bool bolt = base->id == "base.Elegant_Crossbow" || base->id == "base.Piercing_Crossbow";
            const bool aimed = base->id == "base.Dedalian_Crossbow";
            const bool ground = base->id == "base.Construct_Hammer" || base->id == "base.Fortified_Hammer";
            const bool reckoning = base->id == "base.Execratus_Hammer";
            const bool holy = base->id == "base.Lumen_Mace";
            const bool light = base->id == "base.Colosseum_Plate";
            const bool rain = base->id == "base.Artillery_Bow" || base->id == "base.Obliterator_Bow";
            const bool extraBolt = base->id == "base.Bleak_Crossbow" || base->id == "base.Engraved_Crossbow" ||
                base->id == "base.Varnished_Crossbow";
            const bool extraRain = base->id == "base.Dyad_Crossbow" || base->id == "base.Gemini_Crossbow" ||
                base->id == "base.Twin_Crossbow";
            const bool crossbow = extraBolt || extraRain;
            const bool infusions = base->id == "base.Enlightened_Robe";
            if (crossbow) {
                POE_CHECK(base->family == Gen1ItemFamily::Crossbow && line.scope == Gen1LineScope::Local);
                POE_CHECK(line.statKey == (extraBolt ? "local.additionalBolts" : "local.rainAdditionalCount"));
            }
            Gen1ItemRecord item;
            item.baseId = base->id;
            item.itemLevel = 80;
            item.implicitValues = RollGen1ItemValues(base->implicitLines, rng);
            POE_CHECK(item.implicitValues.empty());
            std::vector<std::uint8_t> bytes;
            Gen1ItemRecord decoded;
            POE_CHECK(WriteGen1ItemRecord(item, bytes) && ReadGen1ItemRecord(bytes, decoded) && decoded == item);
            const Gen1EquipmentCategory category{ base->family, std::nullopt };
            const auto stats = ComputeGen1ItemStats(pack, category, 80, &decoded);
            POE_CHECK(stats && stats->global.intimidateWhenHitSeconds == (plate ? 4 : 0));
            POE_CHECK(stats->local.weaponLocal.pierceBolt == bolt);
            POE_CHECK(stats->local.weaponLocal.aimedShot == aimed);
            POE_CHECK(stats->local.weaponLocal.holyflame == holy);
            POE_CHECK(stats->local.weaponLocal.bowRainIncreasedPct == (rain ? 50 : 0));
            POE_CHECK(stats->local.weaponLocal.additionalBolts == (extraBolt ? 1 : 0));
            POE_CHECK(stats->local.weaponLocal.rainAdditionalCount == (extraRain ? 1 : 0));
            if (extraRain || extraBolt) {
                const unsigned reload = extraRain ? 800 : base->id == "base.Bleak_Crossbow" ? 1000 : 600;
                POE_CHECK(stats->local.weaponLocal.reloadMs == reload);
            }
            POE_CHECK(stats->global.avoidLightStun == (light ? 1 : 0));
            const int infusionBonus = infusions ? 1 : 0;
            POE_CHECK(stats->global.maxFireInfusionBonus == infusionBonus && stats->global.maxColdInfusionBonus == infusionBonus &&
                stats->global.maxLightningInfusionBonus == infusionBonus);
            if (holy || light || crossbow) {
                DataPack core;
                POE_CHECK(core.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
                Layer1Input input;
                input.exileLevel = 80;
                input.gemGeneration = 1;
                input.passives.poe2 = input.passives.choiceRules = true;
                const auto slot = static_cast<std::size_t>(crossbow ? EquipSlot::MainHand : holy ? EquipSlot::OffHand : EquipSlot::Body);
                auto& gear = input.equippedGear[slot];
                gear.occupied = gear.isCrafted = true;
                gear.isWeapon = holy || crossbow;
                gear.baseWeaponPhysMin = 1;
                gear.baseWeaponPhysMax = 2;
                input.gen1GearPassives[slot] = stats->global;
                if (gear.isWeapon) input.gen1WeaponLocal[slot] = stats->local.weaponLocal;
                const auto check = [&](bool activeGear) {
                    StatEngine engine;
                    engine.SetLayer1(input);
                    POE_CHECK(engine.RebuildIfDirty(core, Config{}));
                    const auto snap = engine.GetSnapshot();
                    POE_CHECK(!snap->weaponLocal[0].holyflame);
                    POE_CHECK(snap->weaponLocal[1].holyflame == (activeGear && holy));
                    POE_CHECK(snap->weaponLocal[0].additionalBolts == (activeGear && extraBolt ? 1 : 0));
                    POE_CHECK(snap->weaponLocal[0].rainAdditionalCount == (activeGear && extraRain ? 1 : 0));
                    POE_CHECK(!snap->weaponLocal[1].additionalBolts && !snap->weaponLocal[1].rainAdditionalCount);
                    POE_CHECK(snap->passiveAilments.avoidLightStun == (activeGear && light ? 1 : 0));
                };
                check(true);
                gear.reqStr = 10000;
                check(false);
                gear.reqStr = 0;
                gear.occupied = false;
                check(false);
            }
            POE_CHECK(stats->global.slamJaggedGroundChancePct == (ground ? 25 : 0));
            POE_CHECK(stats->global.reckoningWhenHit == (reckoning ? 1 : 0));
            const auto& g = stats->global;
            POE_CHECK(!g.flatLife && !g.flatSpirit && !g.chaosResist && !g.incManaRegenPct && !g.stunThresholdIncPct);
            POE_CHECK(!g.dazeChancePct && !g.projectilePierceChancePct && !g.maxFireResistBonus &&
                      !g.maxColdResistBonus && !g.maxLightningResistBonus);
            const auto card = BuildGen1EquipmentPayload(pack, decoded);
            POE_CHECK(card && card->at("implicit").size() == 1);
            const auto& effect = card->at("implicit").at(0);
            POE_CHECK(effect.at("rollable") == true && effect.at("textKo") == line.textTemplateKo);
            decoded.implicitValues = { 35 };
            const auto stale = ComputeGen1ItemStats(pack, category, 80, &decoded);
            POE_CHECK(stale && stale->global.intimidateWhenHitSeconds == 0 && !stale->local.weaponLocal.blackfire &&
                !stale->local.weaponLocal.pierceBolt && !stale->local.weaponLocal.aimedShot &&
                !stale->local.weaponLocal.bowRainIncreasedPct && !stale->local.weaponLocal.holyflame &&
                !stale->local.weaponLocal.additionalBolts && !stale->local.weaponLocal.rainAdditionalCount &&
                !stale->global.avoidLightStun && !stale->global.slamJaggedGroundChancePct && !stale->global.reckoningWhenHit);
            const auto staleCard = BuildGen1EquipmentPayload(pack, decoded);
            POE_CHECK(staleCard && staleCard->at("implicit").at(0).at("rollable") == false);
        }
        {
            // 1.0에서 새로 들어와 한동안 설명만 보이던 고정 효과. 굴림값이 없는 줄은 low를 0으로 둔다.
            struct Expected
            {
                std::string_view id;
                std::size_t line;
                double (*value)(const Gen1ItemStats&);
                double fixed, low, high;
            };
#define GLOBAL(field) [](const Gen1ItemStats& s) { return static_cast<double>(s.global.field); }
#define LOCAL(field) [](const Gen1ItemStats& s) { return static_cast<double>(s.local.weaponLocal.field); }
            const Expected expected[]{
                { "base.Corvus_Mantle", 0, GLOBAL(temporaryMinionLimit), 0, 1, 2 },
                { "base.Devout_Garb", 0, GLOBAL(accuracyFromIntelligence), 1, 0, 0 },
                { "base.Double_Limb_Bow", 0, LOCAL(projectileRangeIncPct), -50, 0, 0 },
                { "base.Double_Limb_Bow", 1, LOCAL(maximumQualityBonus), 20, 0, 0 },
                { "base.Esoteric_Crossbow", 0, LOCAL(mergingDoubleChancePct), 0, 15, 20 },
                { "base.Gladiator_Armour", 0, GLOBAL(gloryWhenHit), 1, 0, 0 },
                { "base.Akoyan_Club", 0, GLOBAL(gloryOnKill), 1, 0, 0 },
                { "base.Jade_Club", 0, GLOBAL(gloryOnKill), 1, 0, 0 },
                { "base.Glorious_Plate", 0, GLOBAL(gloryOnWarcry), 0, 3, 5 },
                { "base.Greatbow", 0, LOCAL(attackRepeatChancePct), 0, 20, 25 },
                { "base.Havoc_Raiment", 0, GLOBAL(offeringEffectIncPct), 0, 20, 30 },
                { "base.Heavy_Bow", 0, GLOBAL(additionalMarks), 1, 0, 0 },
                { "base.Strider_Vest", 0, GLOBAL(markEffectIncPct), 0, 15, 20 },
                { "base.Heroic_Armour", 0, GLOBAL(bannerAuraMagnitudeIncPct), 0, 12, 20 },
                { "base.Revered_Vestments", 0, GLOBAL(immuneToCurses), 1, 0, 0 },
                { "base.Spiked_Club", 0, LOCAL(meleeStrikeRangeIncPct), 25, 0, 0 },
                { "base.Torment_Jacket", 0, GLOBAL(tailwindOnStealth), 1, 0, 0 },
            };
#undef GLOBAL
#undef LOCAL
            for (const auto& row : expected) {
                const auto* base = pack.FindBase(row.id);
                POE_CHECK(base && base->implicitLines.size() > row.line);
                const Gen1EquipmentCategory category{ base->family, std::nullopt };
                Gen1ItemRecord item;
                item.baseId = row.id;
                item.itemLevel = 80;
                const auto check = [&](std::vector<double> values, double want) {
                    item.implicitValues = std::move(values);
                    const auto stats = ComputeGen1ItemStats(pack, category, 80, &item);
                    POE_CHECK(stats && row.value(*stats) == want);
                    const auto card = BuildGen1EquipmentPayload(pack, item);
                    POE_CHECK(card && card->at("implicit").at(row.line).at("rollable") == (want != 0));
                    POE_CHECK(!card->at("implicit").at(row.line).at("text").get<std::string>().contains("Inactive"));
                };
                if (row.low == 0) {
                    check({}, row.fixed);
                    check({ 35 }, 0);  // 줄의 모양이 바뀌기 전에 저장된 굴림값
                    continue;
                }
                const auto rolled = RollGen1ItemValues(base->implicitLines, rng);
                POE_CHECK(rolled.size() == 1 && rolled.front() >= row.low && rolled.front() <= row.high);
                check({ row.low }, row.low);
                check({ row.high }, row.high);
                check({ row.low - 1 }, 0);
                check({ row.high + 1 }, 0);
                check({ row.low + 0.5 }, 0);
                check({}, 0);  // 굴림값이 없던 때에 감정한 장비
            }
        }
        for (const auto id : {"base.Morning_Star", "base.Crown_Mace", "base.Plated_Mace", "base.Marching_Mace"}) {
            const auto* base = pack.FindBase(id);
            POE_CHECK(base && base->implicitLines.size() == 1);
            const bool local = base->id == "base.Morning_Star";
            const double low = local ? 15 : 20;
            Gen1ItemRecord item;
            item.baseId = id;
            item.itemLevel = 80;
            const Gen1EquipmentCategory category{base->family, std::nullopt};
            const auto prior = ComputeGen1ItemStats(pack, category, 80, &item);
            POE_CHECK(prior && !prior->global.empoweredSlamAftershockChancePct && !prior->local.weaponLocal.sunderChancePct);
            item.implicitValues = RollGen1ItemValues(base->implicitLines, rng);
            POE_CHECK(item.implicitValues.size() == 1 && item.implicitValues.front() >= low && item.implicitValues.front() <= low + 5);
            std::vector<std::uint8_t> data;
            Gen1ItemRecord saved;
            POE_CHECK(WriteGen1ItemRecord(item, data) && ReadGen1ItemRecord(data, saved) && saved == item);
            for (double roll : {low - 1, low, low + 0.5, low + 5, low + 6}) {
                saved.implicitValues = {roll};
                const bool valid = roll == low || roll == low + 5;
                const auto stats = ComputeGen1ItemStats(pack, category, 80, &saved);
                POE_CHECK(stats && stats->local.weaponLocal.sunderChancePct == (valid && local ? roll : 0));
                POE_CHECK(stats->global.empoweredSlamAftershockChancePct == (valid && !local ? roll : 0));
                const auto card = BuildGen1EquipmentPayload(pack, saved);
                POE_CHECK(card && card->at("implicit").at(0).at("rollable") == valid);
            }
        }
        for (const auto level : {68u, 69u}) {
            const auto untracked = ComputeGen1ItemStats(pack, { Gen1ItemFamily::Body, Gen1Defence::Heavy }, level);
            POE_CHECK(untracked && untracked->baseId == "base.Conqueror_Plate" &&
                untracked->global.intimidateWhenHitSeconds == 4 && !untracked->global.stunThresholdIncPct);
        }
        for (const auto level : {36u, 44u, 79u, 100u}) {
            const auto untracked = ComputeGen1ItemStats(pack, { Gen1ItemFamily::OneHandMelee, std::nullopt }, level);
            POE_CHECK(untracked && untracked->baseId == (level < 79 ? "base.Construct_Hammer" : "base.Fortified_Hammer"));
            POE_CHECK(!untracked->global.dazeChancePct && untracked->global.slamJaggedGroundChancePct == 25);
        }
        for (const auto level : {33u, 34u, 35u}) {
            const auto stats = ComputeGen1ItemStats(pack, {Gen1ItemFamily::OneHandMelee, std::nullopt}, level);
            POE_CHECK(stats && stats->baseId == "base.Brigand_Mace" && stats->local.weaponLocal.flatArmourBreak == 15);
        }
        for (const bool high : {false, true}) {
            const auto* base = pack.FindBase(high ? "base.Marauding_Mace" : "base.Brigand_Mace");
            POE_CHECK(base && base->implicitLines.size() == 1);
            const auto& line = base->implicitLines.front();
            POE_CHECK(line.scope == Gen1LineScope::Local && line.statKey == "local.flatArmourBreak");
            const double low = high ? 150 : 15, top = high ? 250 : 25;
            Gen1ItemRecord item;
            item.baseId = base->id;
            item.itemLevel = 80;
            const Gen1EquipmentCategory category{ Gen1ItemFamily::OneHandMelee, std::nullopt };
            const auto prior = ComputeGen1ItemStats(pack, category, 80, &item);
            POE_CHECK(prior && !prior->local.weaponLocal.flatArmourBreak);
            item.implicitValues = RollGen1ItemValues(base->implicitLines, rng);
            POE_CHECK(item.implicitValues.size() == 1 && item.implicitValues[0] >= low && item.implicitValues[0] <= top);
            std::vector<std::uint8_t> bytes;
            Gen1ItemRecord decoded;
            POE_CHECK(WriteGen1ItemRecord(item, bytes) && ReadGen1ItemRecord(bytes, decoded) && decoded == item);
            for (double value : {item.implicitValues.front(), low, top, low - 1, top + 1, low + 0.5}) {
                decoded.implicitValues = {value};
                const auto stats = ComputeGen1ItemStats(pack, category, 80, &decoded);
                const bool valid = value >= low && value <= top && value == std::floor(value);
                POE_CHECK(stats && stats->local.weaponLocal.flatArmourBreak == (valid ? value : 0));
                POE_CHECK(!stats->global.armourBreakHitPct);
                const auto card = BuildGen1EquipmentPayload(pack, decoded);
                POE_CHECK(card && card->at("implicit").at(0).at("rollable") == valid);
            }
        }
        const auto* tribal = pack.FindBase("base.Tribal_Bow");
        POE_CHECK(tribal != nullptr);
        Gen1ItemRecord bow;
        bow.baseId = tribal->id;
        bow.itemLevel = 80;
        bow.implicitValues = RollGen1ItemValues(tribal->implicitLines, rng);
        POE_CHECK(bow.implicitValues.size() == 1 && bow.implicitValues.front() == 1);
        const auto bowStats = ComputeGen1ItemStats(pack, { Gen1ItemFamily::Bow, std::nullopt }, 80, &bow);
        POE_CHECK(bowStats && bowStats->global.additionalPoisonStacks == 1);
        const auto* vest = pack.FindBase("base.Armoured_Vest");
        POE_CHECK(vest != nullptr);
        Gen1ItemRecord fresh;
        fresh.baseId = vest->id;
        fresh.itemLevel = 80;
        fresh.implicitValues = RollGen1ItemValues(vest->implicitLines, rng);
        POE_CHECK(fresh.implicitValues.empty());
        std::vector<std::uint8_t> encoded;
        Gen1ItemRecord restored;
        POE_CHECK(WriteGen1ItemRecord(fresh, encoded));
        POE_CHECK(ReadGen1ItemRecord(encoded, restored) && restored == fresh);
        const auto vestStats = ComputeGen1ItemStats(pack, { Gen1ItemFamily::Body, std::nullopt }, 80, &restored);
        POE_CHECK(vestStats && vestStats->global.bleedImmune && !vestStats->global.chaosAndBleedImmune);
        POE_CHECK(vestStats->global.elementalAilmentThresholdIncPct == 0);
        for (const bool robe : { true, false }) {
            const auto* base = pack.FindBase(robe ? "base.Arcane_Raiment" : "base.Mail_Coat");
            POE_CHECK(base != nullptr);
            Gen1ItemRecord item;
            item.baseId = base->id;
            item.itemLevel = 80;
            item.implicitValues = RollGen1ItemValues(base->implicitLines, rng);
            POE_CHECK(item.implicitValues.size() == 1);
            const double roll = item.implicitValues.front();
            POE_CHECK(robe ? (roll >= 25 && roll <= 35) : (roll >= 15 && roll <= 25));
            std::vector<std::uint8_t> bytes;
            Gen1ItemRecord reloaded;
            POE_CHECK(WriteGen1ItemRecord(item, bytes));
            POE_CHECK(ReadGen1ItemRecord(bytes, reloaded) && reloaded == item);
            const auto stats = ComputeGen1ItemStats(pack, { Gen1ItemFamily::Body, std::nullopt }, 80, &reloaded);
            POE_CHECK(stats.has_value());
            POE_CHECK(stats->global.arcaneSurgeEffectIncPct == (robe ? roll : 0));
            POE_CHECK(stats->global.charmEffectIncPct == (robe ? 0 : roll));
            POE_CHECK(stats->global.incEsRechargeRatePct == 0 && stats->global.incomingSlowPotencyRedPct == 0);
        }
    }

    // 원소 착취: 켜 두면 상태 이상이 확률로 주입 잔류물을 남기는 1.0 전용 지속 버프
    void CheckDevSiphon(const DataPack& pack)
    {
        const std::string id = "gem.SiphonElements";
        const auto* gem = pack.FindGem(id, 1);
        POE_CHECK(gem && gem->craftingTier == 8 && gem->kind == GemKind::Aura);
        POE_CHECK(GemForms::ActiveForm(1, id) == 0x94B && GemForms::ActiveForm(0, id) == 0);
        // 정신력을 점유하므로 미가공 정신력 젬으로만 새긴다.
        POE_CHECK(!UncutGems::CanEngraveGem({UncutGemKind::Spirit, 7}, id, pack).ok);
        POE_CHECK(UncutGems::CanEngraveGem({UncutGemKind::Spirit, 8}, id, pack).ok);
        POE_CHECK(!UncutGems::CanEngraveGem({UncutGemKind::Skill, 8}, id, pack).ok);
        const auto help = BuildGemHelpText(*gem, 20);
        POE_CHECK(help.find("38") != std::string::npos && help.find('{') == std::string::npos);

        Layer1Input input;
        input.gemGeneration = 1;
        input.enforceGemReadiness = false;
        input.passives.poe2 = true;
        input.passives.flatSpirit = 100.0;
        input.slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = id, .level = 20 } };
        Config config;
        config.enforceGemRequirements = false;
        const auto chances = [&](bool active) {
            input.activeAuraMask = active ? 1 : 0;
            StatEngine engine;
            engine.SetLayer1(input);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK(snap->passiveAilments.remnantRangeIncPct == (active ? 38.0 : 0.0));
            return snap->infusionRules.remnantChancePct;
        };
        POE_CHECK(chances(true) == (std::array{ 5.0, 5.0, 5.0 }));
        POE_CHECK(chances(false) == (std::array{ 0.0, 0.0, 0.0 }));
    }

    // 돌발: 적의 원소 상태 이상을 소모해 그 원소로 터지는 1.0 전용 주문
    void CheckDevSnap(const DataPack& pack)
    {
        const std::string id = "gem.Snap";
        const auto* gem = pack.FindGem(id, 1);
        POE_CHECK(gem && gem->craftingTier == 3);
        POE_CHECK(GemForms::ActiveForm(1, id) == 0x94C && GemForms::ActiveForm(0, id) == 0);
        POE_CHECK(!UncutGems::CanEngraveGem({UncutGemKind::Skill, 2}, id, pack).ok);
        POE_CHECK(UncutGems::CanEngraveGem({UncutGemKind::Skill, 3}, id, pack).ok);

        Layer1Input input;
        input.gemGeneration = 1;
        input.enforceGemReadiness = false;
        input.passives.poe2 = true;
        input.slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = id, .level = 20 } };
        Config config;
        config.enforceGemRequirements = false;
        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto cast = BuildGen1CastData(engine.GetSnapshot()->slotStats[0]);
        POE_CHECK(cast.active && cast.ailmentBlast && cast.sources.size() == 3);
        if (!cast.ailmentBlast) return;
        const auto* cold = FindBlastSource(cast, AilmentKind::Freeze);
        const auto* lightning = FindBlastSource(cast, AilmentKind::Shock);
        const auto* fire = FindBlastSource(cast, AilmentKind::Ignite);
        POE_CHECK(cold && lightning && fire && cold != lightning && lightning != fire);
        POE_CHECK(!FindBlastSource(cast, AilmentKind::Chill) && !FindBlastSource(cast, AilmentKind::Poison));
        for (const auto* source : { cold, lightning, fire }) {
            POE_CHECK(source->ailments.neverFreeze && source->ailments.neverShock && source->ailments.neverIgnite);
            POE_CHECK_NEAR(source->radiusSkyrim, 160.0, 1e-9);
        }
        POE_CHECK(cold->hitDamage.TotalAverage() > lightning->hitDamage.TotalAverage());
        POE_CHECK(lightning->hitDamage.TotalAverage() > fire->hitDamage.TotalAverage());
        const auto& blast = *cast.ailmentBlast;
        POE_CHECK_NEAR(blast.frostboltRadiusSkyrim, 320.0, 1e-9);
        // 처음 폭발만 옆으로 한 번 번지고, 번진 폭발은 50~250ms 뒤에 터진다.
        POE_CHECK(BlastSpreads(blast, 1) && !BlastSpreads(blast, 2));
        POE_CHECK_NEAR(BlastSpreadDelay(blast, 0.0), 0.05, 1e-12);
        POE_CHECK_NEAR(BlastSpreadDelay(blast, 1.0), 0.25, 1e-12);

        // 품질 2%마다 주입 잔류물이 하나 더 나올 확률이 1% 오른다. 품질이 없으면 늘 하나이고 설명도 그대로다.
        POE_CHECK(blast.extraRemnantChancePct == 0.0 && BlastRemnants(blast, 0.0) == 1);
        const auto plain = BuildGemHelpText(*gem, 20);
        POE_CHECK(plain.find("품질") == std::string::npos);
        for (const auto [quality, chance] : { std::pair{ std::uint8_t{ 20 }, 10.0 }, std::pair{ std::uint8_t{ 7 }, 3.0 } }) {
            input.slots[0].gem.quality = quality;
            engine.SetLayer1(input);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto better = BuildGen1CastData(engine.GetSnapshot()->slotStats[0]);
            POE_CHECK(better.ailmentBlast && better.sources.size() == 3);
            if (!better.ailmentBlast) return;
            POE_CHECK_NEAR(better.ailmentBlast->extraRemnantChancePct, chance, 1e-9);
            POE_CHECK(BlastRemnants(*better.ailmentBlast, chance / 100.0 - 1e-6) == 2);
            POE_CHECK(BlastRemnants(*better.ailmentBlast, chance / 100.0 + 1e-6) == 1);
            POE_CHECK_NEAR(FindBlastSource(better, AilmentKind::Freeze)->hitDamage.TotalAverage(), cold->hitDamage.TotalAverage(), 1e-9);
            POE_CHECK(BuildGemHelpText(*gem, 20, quality) ==
                plain + std::format(" 품질 {}%: {:g}% 확률로 주입 잔류물을 하나 더 남깁니다.", quality, chance));
        }

        // 패시브의 "모든 스킬의 품질"은 젬의 품질에 더한다. 젬 자체의 품질은 바뀌지 않는다.
        input.passives.allSkillQuality = 6.0;
        for (const auto [own, choiceRules, total, chance] : { std::tuple{ std::uint8_t{ 0 }, true, 6, 3.0 },
                 std::tuple{ std::uint8_t{ 20 }, true, 26, 13.0 }, std::tuple{ std::uint8_t{ 250 }, true, 255, 127.0 },
                 std::tuple{ std::uint8_t{ 0 }, false, 0, 0.0 } }) {
            input.passives.choiceRules = choiceRules;
            input.slots[0].gem.quality = own;
            engine.SetLayer1(input);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto snapshot = engine.GetSnapshot();
            POE_CHECK(snapshot->SkillQuality(own) == total && snapshot->slotStats[0].ailmentBlast);
            POE_CHECK_NEAR(snapshot->slotStats[0].ailmentBlast->extraRemnantChancePct, chance, 1e-9);
        }
    }

    // 장비 고정 줄이 가리키는 스킬 넷(결정 549). 수치는 클라이언트 1.0.1의 값이다.
    void CheckDevEquipmentSkills(const DataPack& pack)
    {
        const std::array ids{ std::pair{ std::string(kWarBannerGemId), GemKind::Aura }, std::pair{ std::string(kSnipersMarkGemId), GemKind::Power },
            std::pair{ std::string(kSoulOfferingGemId), GemKind::Power }, std::pair{ std::string("gem.FragmentationRounds"), GemKind::AttackBow } };
        for (const auto& [id, kind] : ids) {
            const auto* def = pack.FindGem(id, 1);
            POE_CHECK(def && def->kind == kind && GemForms::ActiveForm(1, id) && !GemForms::ActiveForm(0, id));
            for (std::uint8_t level = 1; def && level <= 20; ++level) {
                const auto help = BuildGemHelpText(*def, level, 20);
                POE_CHECK(def->GetCalculationRow(level) && !help.empty() && help.find('{') == std::string::npos);
            }
        }
        const auto banner = ReadBannerSkill(pack, 1), banner20 = ReadBannerSkill(pack, 20);
        POE_CHECK(banner && banner20 && banner->gloryCost == 100 && banner->durationSec == 10 && banner->radiusPoe == 45 && banner20->radiusPoe == 61);
        POE_CHECK(banner && banner->buff == (BannerBuff{ .attackDamageMorePct = 25, .accuracyIncPct = 50, .attackSpeedIncPct = 25 }));
        const auto mark = ReadMarkSkill(pack, 1), mark20 = ReadMarkSkill(pack, 20);
        POE_CHECK(mark && mark20 && mark->durationSec == 8 && mark->critBonusPct == 20 && mark20->critBonusPct == 77);
        const auto offering = ReadOfferingSkill(pack, 1), offering20 = ReadOfferingSkill(pack, 20);
        POE_CHECK(offering && offering20 && offering->durationSec == 6 && offering->spellDamageIncPct == 20 && offering20->spellDamageIncPct == 77);
        POE_CHECK(!ReadMarkSkill(pack, 0) && !ReadMarkSkill(pack, 21));

        const auto shot = [&](std::uint8_t level, std::uint8_t quality) {
            return ResolveBowGemStats(pack, "gem.FragmentationRounds", level, {}, quality).value_or(BowGemStats{});
        };
        const auto first = shot(1, 0), last = shot(20, 0);
        POE_CHECK(first.effect == BowGemEffect::Fragments && first.UsesCrossbow() && !first.IsHail() && !first.IsRain());
        POE_CHECK(first.count == 10 && first.manaCost == 6 && last.manaCost == 42 && first.fragments->pierce == 2 && last.fragments->pierce == 4);
        POE_CHECK_NEAR(first.attackDamageMult, 0.2, 1e-9);
        POE_CHECK_NEAR(last.attackDamageMult, 0.72, 1e-9);
        POE_CHECK_NEAR(first.fragments->shatterDamageMult, 3.5, 1e-9);
        POE_CHECK_NEAR(last.fragments->shatterDamageMult, 14.29, 1e-9);
        POE_CHECK(first.fragments->shatterRadiusSkyrim == 200 && first.fragments->speedVariation == 0.6 && first.effectAilments.neverFreeze);
        // 품질 10%마다 파편이 하나 늘고, 그 사이의 품질은 버린다.
        for (const auto [quality, extra] : { std::pair{ 9, 0u }, std::pair{ 10, 1u }, std::pair{ 19, 1u }, std::pair{ 20, 2u } }) {
            POE_CHECK(shot(1, static_cast<std::uint8_t>(quality)).count == 10 + extra);
        }

        // 활과 석궁 젬을 함께 끼우면 든 무기에 맞는 칸을 고른다.
        POE_CHECK(pack.FiresBolts("gem.FragmentationRounds") && pack.FiresBolts("gem.HailstormRounds") && !pack.FiresBolts("gem.LightningArrow"));
    }

    void CheckDevRain(const DataPack& pack)
    {
        {
            const std::string hail = "gem.HailstormRounds";
            const auto* def = pack.FindGem(hail, 1);
            POE_CHECK(def && def->craftingTier == 11 && def->skillTypes.contains("Rain") && def->skillTypes.contains("CrossbowSkill"));
            // 품질 설명의 수치는 실행 코드가 쓰는 값(우박은 품질/4발, 화살비는 품질만큼)과 같아야 한다.
            const auto* rain = pack.FindGem("gem.RainOfArrows", 1);
            for (const int quality : { 2, 6, 11, 20 }) {
                const auto q = static_cast<std::uint8_t>(quality);
                POE_CHECK(BuildGemHelpText(*def, 20, q) == BuildGemHelpText(*def, 20) +
                    std::format(" 품질 {}%: 비축하는 볼트가 {}발 늘어납니다(4%마다 1발).", quality, quality / 4));
                POE_CHECK(rain && BuildGemHelpText(*rain, 20, q) == BuildGemHelpText(*rain, 20) +
                    std::format(" 품질 {0}%: 화살이 {0}% 빨리 떨어집니다.", quality));
            }
            POE_CHECK(GemForms::ActiveForm(1, hail) == 0x949 && !GemForms::ActiveForm(0, hail));
            POE_CHECK(!UncutGems::CanEngraveGem({UncutGemKind::Skill, 10}, hail, pack).ok);
            POE_CHECK(UncutGems::CanEngraveGem({UncutGemKind::Skill, 11}, hail, pack).ok);
            const auto low = ResolveBowGemStats(pack, hail, 1);
            const auto high = ResolveBowGemStats(pack, hail, 20);
            POE_CHECK(low && low->IsHail() && low->count == 32 && low->manaCost == 24);
            POE_CHECK(high && high->IsRain() && high->count == 50 && high->manaCost == 163);
            POE_CHECK_NEAR(high->DamageAtEngineSpeed(), 1.254, 1e-9);
            POE_CHECK(high->effectAilments.freezeBuildupMorePct == 157 && high->effectAilments.chillEffectMorePct == 157);
            auto damage = BowSecondaryHitPacket(*high, 100, {});
            POE_CHECK(damage.byType[static_cast<std::size_t>(DamageType::Cold)].Average() == 80);
            POE_CHECK(damage.byType[static_cast<std::size_t>(DamageType::Physical)].Average() == 20);
            std::array<SkillSlot, kSkillSlotCount> pair{};
            pair[0].occupied = pair[1].occupied = true;
            pair[0].gem.gemId = "gem.RainOfArrows";
            pair[1].gem.gemId = hail;
            auto keys = MakeEmptyInputAssignments();
            constexpr auto release = SkillInputSlot::BowRelease;
            POE_CHECK(ResolveInput(keys, pair, release, {SkyrimWeaponKind::Crossbow}, {}, pack).slotIndex == 1);
            POE_CHECK(ResolveInput(keys, pair, release, {SkyrimWeaponKind::Bow}, {}, pack).slotIndex == 0);
            POE_CHECK(AssignInput(keys, pair, release, 1, {}, &pack).ok);
            POE_CHECK(ResolveInput(keys, pair, release, {SkyrimWeaponKind::Bow}, {}, pack).disabledReason == InputDisabledReason::WeaponMismatch);
            auto input = ResolveInput(keys, pair, release, {SkyrimWeaponKind::Crossbow}, {}, pack);
            POE_CHECK(input.disabledReason == InputDisabledReason::None);
            BowShotState shots;
            BowShotSnapshot shot{.input = input, .level = 20, .weaponId = 1, .ammoId = 2,
                .cost = {.magicka = 10}, .gemStats = high, .rain = std::make_shared<RainRelease>()};
            shots.PublishResources(10, 100);
            const auto cancel = shots.Begin(shot, 0);
            POE_CHECK(cancel && shots.AttachArrow(cancel, 12, {}, 0));
            shots.CancelUnpaid(cancel);
            POE_CHECK(!shots.TracksArrow(12, 0) && shots.TakeCommittedCost().magicka == 0);
            const auto fire = shots.Begin(shot, 1);
            POE_CHECK(fire && shots.AttachArrow(fire, 13, {}, 1));
            POE_CHECK(shots.TakeTerrainImpact(13, 1) && !shots.TakeTerrainImpact(13, 1));
            std::vector<std::shared_ptr<const BowShotSnapshot>> paid;
            POE_CHECK(shots.TakeCommittedCost(&paid).magicka == 10 && paid.size() == 1);
        }
        const std::string id = "gem.RainOfArrows";
        const auto* gem = pack.FindGem(id, 1);
        POE_CHECK(gem && gem->craftingTier == 9 && gem->kind == GemKind::AttackBow);
        POE_CHECK(gem->skillTypes.contains("Rain") && gem->skillTypes.contains("Bow"));
        POE_CHECK(GemForms::ActiveForm(1, id) == 0x948 && GemForms::ActiveForm(0, id) == 0);
        POE_CHECK(!UncutGems::CanEngraveGem({UncutGemKind::Skill, 8}, id, pack).ok);
        POE_CHECK(UncutGems::CanEngraveGem({UncutGemKind::Skill, 9}, id, pack).ok);
        const auto choices = UncutGems::ListEngravableGems({UncutGemKind::Skill, 9}, pack);
        POE_CHECK(std::ranges::count(choices, id) == 1);
        std::array<SkillSlot, kSkillSlotCount> slots{};
        slots[1].occupied = true;
        slots[1].gem.gemId = id;
        slots[1].gem.level = 20;
        slots[1].gem.instanceId = 117;
        InputAssignments assignments{};
        constexpr auto release = SkillInputSlot::BowRelease;
        POE_CHECK(AssignInput(assignments, slots, release, 1, {}, &pack).ok);
        const auto input = ResolveInput(assignments, slots, release, {SkyrimWeaponKind::Bow}, {}, pack);
        POE_CHECK(input.slotIndex == 1 && input.disabledReason == InputDisabledReason::None);
        POE_CHECK(ResolveInput(assignments, slots, release, {SkyrimWeaponKind::Crossbow}, {}, pack).disabledReason ==
            InputDisabledReason::WeaponMismatch);
        const auto base = ResolveBowGemStats(pack, id, 1);
        const auto top = ResolveBowGemStats(pack, id, 20);
        POE_CHECK(base && base->IsRain() && base->count == 30 && base->manaCost == 15);
        POE_CHECK(top && top->IsRain() && top->count == 39 && top->manaCost == 103);
        POE_CHECK_NEAR(top->DamageAtEngineSpeed(), 1.448, 1e-9);
        const auto help = BuildGemHelpText(*gem, 20);
        POE_CHECK(help.find("39") != std::string::npos && help.find('{') == std::string::npos);
        BowShotState shots;
        BowShotSnapshot shot{.input = input, .level = 20, .weaponId = 1, .ammoId = 2,
            .cost = {.magicka = 10}, .gemStats = top, .rain = std::make_shared<RainRelease>()};
        std::vector<std::shared_ptr<const BowShotSnapshot>> paid;
        shots.PublishResources(9, 100);
        POE_CHECK(!shots.Begin(shot, 0));
        shots.PublishResources(10, 100);
        const auto failed = shots.Begin(shot, 0);
        shots.FinishLaunch(failed);
        POE_CHECK(shots.TakeCommittedCost(&paid).magicka == 0 && paid.empty());
        const auto seq = shots.Begin(shot, 1);
        POE_CHECK(seq && shots.AttachArrow(seq, 12, {}, 1));
        shots.FinishLaunch(seq);
        POE_CHECK(shots.TakeCommittedCost(&paid).magicka == 10 && paid.size() == 1);
        POE_CHECK(shots.TakeCommittedCost(&paid).magicka == 0 && paid.size() == 1);
        POE_CHECK(!shots.TakeActorHit(12, 1, 14, false, true, true));
        const auto direct = shots.TakeActorHit(12, 1, 14, false, true);
        POE_CHECK(direct && direct->applyEffects && !shots.TakeTerrainImpact(12, 1));
        const auto repeat = shots.TakeActorHit(12, 1, 14, false, true);
        POE_CHECK(repeat && repeat->suppressed);
        shots.Reset();
        shots.PublishResources(10, 100);
        const auto terrain = shots.Begin(shot, 2);
        POE_CHECK(shots.AttachArrow(terrain, 13, {}, 2));
        const auto ground = shots.TakeTerrainImpact(13, 2);
        POE_CHECK(ground && ground->applyEffects && !shots.TakeTerrainImpact(13, 2));
    }

    // 품질은 설명만이 아니라 젬의 실제 계산을 바꾼다. 값은 1.0 클라이언트의 품질 표다.
    void CheckDevQuality(const DataPack& pack)
    {
        const auto snapshot = [&](const std::string& id, std::uint8_t quality, double passiveQuality = 0.0) {
            Layer1Input input;
            input.gemGeneration = 1;
            input.enforceGemReadiness = false;
            input.passives.poe2 = true;
            input.passives.choiceRules = true;
            input.passives.flatSpirit = 500.0;
            input.passives.allSkillQuality = passiveQuality;
            input.slots[0] = { .slotIndex = 0, .occupied = true,
                .gem = { .instanceId = 1, .gemId = id, .level = 20, .quality = quality } };
            input.activeAuraMask = 1;
            Config config;
            config.enforceGemRequirements = false;
            StatEngine engine;
            engine.SetLayer1(input);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            return engine.GetSnapshot();
        };
        // 품질 6과 20에서 스탯이 오르는 양. 품질 0과의 차이만 보므로 젬의 다른 수치와 무관하다.
        const auto grows = [&](const std::string& id, auto&& read, double at6, double at20) {
            const double base = read(*snapshot(id, 0));
            POE_CHECK_NEAR(read(*snapshot(id, 6)) - base, at6, 1e-9);
            POE_CHECK_NEAR(read(*snapshot(id, 20)) - base, at20, 1e-9);
            // 패시브의 "모든 스킬의 품질"도 젬 자체의 품질과 똑같이 더한다.
            POE_CHECK_NEAR(read(*snapshot(id, 14, 6.0)) - base, at20, 1e-9);
        };
        const auto primary = [](const StatSnapshot& s) {
            const auto* source = s.slotStats[0].FindDamageSource(1);
            POE_CHECK(source != nullptr);
            return source ? *source : SkillDamageSource{};
        };

        grows("gem.Spark", [](const StatSnapshot& s) { return s.slotStats[0].projectileSpeedMult; }, 0.09, 0.30);
        for (const auto* id : { "gem.Fireball", "gem.FrostDarts" }) {
            grows(id, [](const StatSnapshot& s) { return s.slotStats[0].additionalSpellProjectilesChancePct[2]; }, 3.0, 10.0);
        }
        grows("gem.FrostBolt", [](const StatSnapshot& s) { return s.slotStats[0].piercedEnemyDamageMorePct; }, 6.0, 20.0);
        grows("gem.IceNova", [&](const StatSnapshot& s) { return primary(s).targetAilmentHitDamage.againstChilledMorePct; }, 6.0, 20.0);
        // PoE 반경 1.2와 4. 정수로 버려 6%에서는 1이다.
        grows("gem.BallLightning", [&](const StatSnapshot& s) { return primary(s).radiusSkyrim; }, 10.0, 40.0);
        grows("gem.Arc", [](const StatSnapshot& s) { return static_cast<double>(s.slotStats[0].chainCount); }, 0.0, 2.0);
        grows("gem.CombatFrenzy", [](const StatSnapshot& s) { return s.chargeRules.combatFrenzyExtraChancePct; }, 3.0, 10.0);
        grows("gem.ChargeRegulation", [](const StatSnapshot& s) { return s.chargeRules.regulationSeconds; }, 0.72, 2.4);
        for (std::size_t i = 0; i < 3; ++i) {
            grows("gem.SiphonElements", [&](const StatSnapshot& s) { return s.infusionRules.remnantChancePct[i]; }, 0.0, 2.0);
        }
        for (const auto* id : { "gem.Archmage", "gem.CastOnCriticalStrike" }) {
            const auto plain = snapshot(id, 0)->slotStats[0].spiritCost;
            POE_CHECK(plain > 0);
            // 예약 효율 10%: 원래 비용 / 1.1
            POE_CHECK_NEAR(snapshot(id, 20)->slotStats[0].spiritCost, plain / 1.1, 1.0);
            POE_CHECK(snapshot(id, 20)->slotStats[0].spiritCost < plain);
            POE_CHECK(snapshot(id, 20)->reservedSpirit < snapshot(id, 0)->reservedSpirit);
        }

        // 품질을 주어도 원본 정의는 그대로고, 같은 품질이면 같은 정의를 돌려준다. 0.5 정의에는 품질이 없다.
        const auto* arc = pack.FindGem("gem.Arc", 1);
        const auto* better = pack.FindGem("gem.Arc", 1, 20);
        POE_CHECK(arc && better && arc != better && better == pack.FindGem("gem.Arc", 1, 20));
        POE_CHECK(arc == pack.FindGem("gem.Arc", 1) && arc == pack.FindGem("gem.Arc", 1, 0));
        POE_CHECK_NEAR(better->GetLevel(20)->GetStat("number_of_chains") - arc->GetLevel(20)->GetStat("number_of_chains"), 2.0, 1e-9);
        // 화염구의 추가 발사는 첫 statSet에만 붙고 폭발과 주입 화염 화살에는 붙지 않는다.
        const auto* fireball = pack.FindGem("gem.Fireball", 1, 20);
        POE_CHECK(fireball && fireball->statSets.size() == 3);
        const std::string more = "spell_skills_fire_2_additional_projectiles_final_chance_%";
        POE_CHECK_NEAR(fireball->statSets[0].GetEffectiveStat(20, more), 10.0, 1e-9);
        POE_CHECK(!fireball->statSets[1].HasEffectiveStat(20, more) && !fireball->statSets[2].HasEffectiveStat(20, more));

        // 활과 석궁
        const auto bow = [&](const char* id, std::uint8_t quality) {
            const auto stats = ResolveBowGemStats(pack, id, 20, {}, quality);
            POE_CHECK(stats.has_value());
            return stats.value_or(BowGemStats{});
        };
        const auto lightning0 = bow("gem.LightningArrow", 0), lightning = bow("gem.LightningArrow", 20);
        POE_CHECK_NEAR(lightning.primaryAilments.shockChanceMorePct - lightning0.primaryAilments.shockChanceMorePct, 40.0, 1e-9);
        POE_CHECK_NEAR(lightning.effectAilments.shockChanceMorePct - lightning0.effectAilments.shockChanceMorePct, 40.0, 1e-9);
        const auto ice0 = bow("gem.IceShot", 0), ice = bow("gem.IceShot", 20);
        POE_CHECK_NEAR(ice.primaryAilments.chillEffectMorePct - ice0.primaryAilments.chillEffectMorePct, 30.0, 1e-9);
        POE_CHECK_NEAR(ice.effectAilments.chillEffectMorePct - ice0.effectAilments.chillEffectMorePct, 30.0, 1e-9);
        const auto poison0 = bow("gem.PoisonBurstArrow", 0), poison = bow("gem.PoisonBurstArrow", 20);
        POE_CHECK(poison0.primaryAilments.poisonEffectMorePct == 0.0 && poison0.effectAilments.poisonEffectMorePct == 0.0);
        POE_CHECK_NEAR(poison.primaryAilments.poisonEffectMorePct, 10.0, 1e-9);
        POE_CHECK_NEAR(poison.effectAilments.poisonEffectMorePct, 10.0, 1e-9);
        const auto storm0 = bow("gem.StormcallerArrow", 0), storm = bow("gem.StormcallerArrow", 20);
        POE_CHECK(storm0.primaryAilments.shockDurationIncPct == 0.0 && storm0.effectAilments.shockDurationIncPct == 0.0);
        POE_CHECK_NEAR(storm.primaryAilments.shockDurationIncPct, 30.0, 1e-9);
        POE_CHECK_NEAR(storm.effectAilments.shockDurationIncPct, 30.0, 1e-9);
        POE_CHECK_NEAR(storm.effectAilments.shockChanceMorePct, storm0.effectAilments.shockChanceMorePct, 1e-9);
        POE_CHECK_NEAR(bow("gem.RainOfArrows", 0).arrowSpeedIncPct, 0.0, 1e-9);
        POE_CHECK_NEAR(bow("gem.RainOfArrows", 20).arrowSpeedIncPct, 20.0, 1e-9);
        POE_CHECK(bow("gem.RainOfArrows", 20).count == bow("gem.RainOfArrows", 0).count);
        // 4%마다 한 발. 상한을 넘는 품질도 값 검사에 걸리지 않는다.
        for (const auto [quality, bolts] : { std::pair{ 3, 0u }, std::pair{ 6, 1u }, std::pair{ 20, 5u }, std::pair{ 255, 63u } }) {
            POE_CHECK(bow("gem.HailstormRounds", static_cast<std::uint8_t>(quality)).count == 50 + bolts);
        }

        // 전령
        KillEvent kill{ .source = KillSource::WeaponHit, .victimFrozen = true, .victimShocked = true,
            .killingBlowDamage = 200, .lifeBeforeBlow = 100, .victimMaxLife = 100, .victimPoisoned = true };
        ActiveHeralds plainHeralds;
        plainHeralds.iceLevel = plainHeralds.ashLevel = plainHeralds.thunderLevel = plainHeralds.plagueLevel = 20;
        auto betterHeralds = plainHeralds;
        betterHeralds.iceQuality = betterHeralds.ashQuality = betterHeralds.thunderQuality = betterHeralds.plagueQuality = 20;
        const auto heralds0 = EvaluateHeraldKill(kill, plainHeralds, pack), heralds = EvaluateHeraldKill(kill, betterHeralds, pack);
        POE_CHECK(heralds0.ice && heralds.ice && heralds0.ashAttack && heralds.ashAttack && heralds0.thunder && heralds.thunder);
        if (heralds0.ice && heralds.ice) POE_CHECK_NEAR(heralds.ice->radius - heralds0.ice->radius, 4.0, 1e-9);
        if (heralds0.ashAttack && heralds.ashAttack) {
            POE_CHECK_NEAR(heralds.ashAttack->fireDamage - heralds0.ashAttack->fireDamage, 5.0, 1e-9);  // 초과 피해 100의 5%
        }
        if (heralds0.thunder && heralds.thunder) POE_CHECK(heralds.thunder->maxHits == heralds0.thunder->maxHits + 2);
        POE_CHECK(heralds0.plague && heralds.plague);
        if (heralds0.plague && heralds.plague) {
            POE_CHECK_NEAR(heralds.plague->hinderChancePct - heralds0.plague->hinderChancePct, 20.0, 1e-9);
        }
        // 1.0.1부터 중독마다 정해진 수의 적에게 퍼진다
        for (const auto [level, enemies] : { std::pair{ 1, 3u }, std::pair{ 8, 3u }, std::pair{ 9, 4u }, std::pair{ 16, 4u },
                 std::pair{ 17, 5u }, std::pair{ 20, 5u } }) {
            auto spreading = plainHeralds;
            spreading.plagueLevel = static_cast<decltype(spreading.plagueLevel)>(level);
            const auto plague = EvaluateHeraldKill(kill, spreading, pack).plague;
            POE_CHECK(plague && plague->enemiesPerPoison == enemies);
        }

        // 지속 젬과 메타 젬
        const auto ward0 = ReadIronWardValues(pack, 20), ward = ReadIronWardValues(pack, 20, {}, 20);
        POE_CHECK(ward0 && ward);
        if (ward0 && ward) {
            POE_CHECK_NEAR(ward0->novaStunBuildupMorePercent, 200.0, 1e-9);
            POE_CHECK_NEAR(ward->novaStunBuildupMorePercent, 250.0, 1e-9);
            POE_CHECK_NEAR(ward->maxStoredDamagePoe, ward0->maxStoredDamagePoe, 1e-9);
        }
        const auto arctic0 = ReadArcticArmourValues(pack, 20), arctic = ReadArcticArmourValues(pack, 20, {}, 20);
        POE_CHECK(arctic0 && arctic && arctic->maxStages == arctic0->maxStages + 1);
        const auto need0 = ReadTimeOfNeedValues(pack, 20), need = ReadTimeOfNeedValues(pack, 20, {}, 20);
        POE_CHECK(need0 && need);
        if (need0 && need) POE_CHECK_NEAR(need->lifePerActivationPoe - need0->lifePerActivationPoe, 40.0, 1e-9);
        const auto meta0 = ReadMetaGemValues(pack, "gem.CastOnElementalAilment", 20);
        const auto meta = ReadMetaGemValues(pack, "gem.CastOnElementalAilment", 20, {}, 20);
        POE_CHECK(meta0 && meta);
        if (meta0 && meta) POE_CHECK_NEAR(meta->energyGeneratedIncreasedPercent - meta0->energyGeneratedIncreasedPercent, 15.0, 1e-9);
    }

    // PoE2 1.0.1의 CyclonePlayer. 쌍수는 공격 속도가 35% 낮은 대신 두 무기가 따로 때린다.
    // 원작에 없는 한손 무기 하나는 쌍수와 같은 빠르기로 돌고, 줄어든 횟수만큼 세게 때린다.
    void CheckDevCycloneDamage(const DataPack& pack)
    {
        const auto* gem = pack.FindGem("gem.Cyclone", 1);
        for (const auto& [level, damage] : { std::pair{ 1, 0.23 }, std::pair{ 10, 0.44 }, std::pair{ 20, 0.72 } }) {
            const auto* row = gem->GetLevel(static_cast<std::uint8_t>(level));
            POE_CHECK_NEAR(row->baseMultiplier, damage, 1e-9);
            POE_CHECK_NEAR(row->damageEffectiveness, damage, 1e-9);
            POE_CHECK(row->attackSpeedMultiplier == 230.0);
        }
        POE_CHECK(BuildGemHelpText(*gem, 10).find("무기 피해의 44%로 때리고 공격 속도는 무기의 330%입니다. 한손 무기는 공격 속도가 35% 감폭") != std::string::npos);

        constexpr auto mainHand = static_cast<std::size_t>(EquipSlot::MainHand), offHand = static_cast<std::size_t>(EquipSlot::OffHand);
        Config config;
        config.enforceGemRequirements = false;
        enum class Hold { One, Pair, TwoHanded };
        const auto hold = [&](Hold weapons) {
            Layer1Input input;
            input.gemGeneration = 1;
            input.passives.poe2 = true;
            input.slots[0] = SkillSlot{ .occupied = true, .gem = { .instanceId = 8, .gemId = "gem.Cyclone", .level = 10 } };
            input.equippedGear[mainHand] = { .occupied = true, .isWeapon = true, .baseWeaponPhysMin = 10, .baseWeaponPhysMax = 30, .baseWeaponAttackRate = 1 };
            input.equippedGear[mainHand].isTwoHanded = weapons == Hold::TwoHanded;
            if (weapons == Hold::Pair) input.equippedGear[offHand] = { .occupied = true, .isWeapon = true, .baseWeaponPhysMin = 30, .baseWeaponPhysMax = 90, .baseWeaponAttackRate = 1 };
            StatEngine engine;
            engine.SetLayer1(input);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            return engine.GetSnapshot();
        };
        const auto oneSnap = hold(Hold::One), twoSnap = hold(Hold::Pair), heavySnap = hold(Hold::TwoHanded);
        const auto& one = oneSnap->slotStats[0];
        const auto& two = twoSnap->slotStats[0];
        const auto& heavy = heavySnap->slotStats[0];
        const double strength = heavy.baseHitDamage.TotalAverage() / (20.0 * 0.44);  // 힘처럼 세 경우에 똑같이 붙는 증가
        POE_CHECK(strength >= 1.0 && !one.bothWeaponsHit && two.bothWeaponsHit && !heavy.bothWeaponsHit);
        POE_CHECK_NEAR(heavy.attackSpeedMult, 3.3, 1e-9);
        POE_CHECK_NEAR(one.attackSpeedMult, 3.3 * 0.65, 1e-9);
        POE_CHECK_NEAR(two.attackSpeedMult, 3.3 * 0.65, 1e-9);
        // 같은 무기라면 하나만 들어도 초당 피해는 감폭되지 않은 것과 같다.
        POE_CHECK_NEAR(one.baseHitDamage.TotalAverage() * one.attackSpeedMult,
            heavy.baseHitDamage.TotalAverage() * heavy.attackSpeedMult, 1e-9);
        // 두 번 때린 합이 두 무기의 합(평균 20과 60)이다.
        POE_CHECK_NEAR(2.0 * two.baseHitDamage.TotalAverage(), (20.0 + 60.0) * 0.44 * strength, 1e-9);
        // 초당 비용은 쌍수의 느린 속도에 따라 줄지 않는다.
        POE_CHECK_NEAR(CycloneRateMultiplier(one, 1.0), 1.0, 1e-9);
        POE_CHECK_NEAR(CycloneRateMultiplier(two, 1.0), 1.0, 1e-9);
        POE_CHECK_NEAR(one.poeManaCost, two.poeManaCost, 1e-9);
        POE_CHECK_NEAR(one.poeManaCost, heavy.poeManaCost, 1e-9);
    }

    void CheckClientGemLoading(const DataPack& pack)
    {
        const auto* snipe = pack.FindGem("gem.Snipe", 1, 20);
        POE_CHECK(snipe && snipe->kind == GemKind::AttackBow && snipe->coldTag && snipe->repeatable);
        POE_CHECK(snipe->levels.at(1).manaCost == 0 && snipe->levels.at(1).manaCostPerMinute == 526);
        POE_CHECK(snipe->levels.at(20).manaCostPerMinute == 3557 && snipe->levels.at(40).manaCostPerMinute == 13866);
        constexpr auto radius = "active_skill_base_area_of_effect_radius";
        POE_CHECK(!snipe->statSets.at(0).HasEffectiveStat(1, radius));
        POE_CHECK(snipe->statSets.at(1).GetEffectiveStat(1, radius) == 29);
        POE_CHECK(snipe->statSets.at(2).GetEffectiveStat(1, radius) == 34);
        const auto* mark = pack.FindGem("gem.FreezingMark", 1);
        POE_CHECK(mark && mark->kind == GemKind::Power && mark->levels.at(1).levelRequirement == 23);
        POE_CHECK(!mark->requiredAttributes[0] && mark->requiredAttributes[1] && mark->requiredAttributes[2]);
        POE_CHECK(mark->levels.at(1).reqDex == 25 && mark->levels.at(1).reqInt == 25);
        const auto* whisper = pack.FindGem("gem.WhispersOfTheDamned", 1);
        POE_CHECK(whisper && whisper->chaosTag && whisper->skillTypes.contains("Warcry"));
        for (const auto* id : { "gem.Engage", "gem.Eviscerate" }) {
            const auto* sword = pack.FindGem(id, 1);
            POE_CHECK(sword && sword->kind == GemKind::AttackMelee);
            for (const auto& [_, row] : sword->levels)
                POE_CHECK(row.damageEffectiveness == row.baseMultiplier);
        }
        const auto* wind = pack.FindGem("gem.WindDancer", 1, 20);
        POE_CHECK(wind && wind->persistentBuff && wind->levels.at(1).spiritCost == 30);
        const auto* gale = wind->FindAdditionalEffect("TriggeredWindDancerPlayer");
        POE_CHECK(gale && gale->levels.at(20).GetStat(radius) == 20 && gale->levels.at(20).cooldown == .25);
        const auto* area = pack.FindGem("sup.MagnifiedArea2", 1);
        POE_CHECK(area && area->isSupport && area->gemFamily == pack.FindGem("sup.MagnifiedArea1", 1)->gemFamily);
        POE_CHECK_NEAR(area->levels.at(1).costMultiplier, 1.3, 1e-9);
        for (const auto* id : {
                 "gem.FreezingMark", "gem.Snipe", "gem.Engage", "gem.Eviscerate", "gem.Sandblast",
                 "gem.FrostBomb", "gem.ElementalWeakness", "gem.WindDancer", "gem.GhostDance", "gem.InfernalCry",
                 "gem.WhispersOfTheDamned", "sup.MagnifiedArea2", "sup.ProlongedDuration2", "sup.CooldownRecovery2",
                 "sup.RapidAttacks2", "sup.ElementalArmament2", "sup.CloseCombat2" }) {
            const auto* gem = pack.FindGem(id, 1, 20);
            POE_CHECK(gem && !gem->helpText.empty());
            const auto text = BuildGemHelpText(*gem, gem->naturalMaxLevel, 20);
            POE_CHECK(text.find('?') == std::string::npos && text.find('{') == std::string::npos);
            if (gem->isSupport) {
                const auto effect = BuildGemEffectText(*gem, 1);
                POE_CHECK(!effect.empty() && effect.find('?') == std::string::npos);
            }
        }
    }

    void CheckMalformedClientGems(const json& core)
    {
        auto changed = core;
        auto& gems = changed.at("gems");
        DataPack pack;
        const auto reject = [&](const char* id, auto change) {
            auto& gem = gems.at(id);
            change(gem);
            std::string reason;
            POE_CHECK(!pack.LoadFromJsonString(changed.dump(), &reason));
            POE_CHECK(reason.find(id) != std::string::npos);
            gem = core.at("gems").at(id);
        };
        for (const auto& rate : { json(0), json(-1), json(1.5), json(std::uint64_t{ 1 } << 32) }) {
            reject("gem.Snipe", [&](json& gem) {
                gem["effects"][0]["levels"]["40"]["cost"]["ManaPerMinute"] = rate;
            });
        }
        reject("gem.Snipe", [](json& gem) { gem["effects"][0]["levels"]["1"].erase("cost"); });
        reject("gem.Snipe", [](json& gem) { gem["effects"][0]["levels"]["20"]["cost"]["Mana"] = 1; });
        reject("gem.Snipe", [](json& gem) { gem["effects"][0]["statSets"][2]["levels"].erase("39"); });
        reject("gem.Engage", [](json& gem) { gem["effects"][0]["weaponTypes"] = { "Bow" }; });
        reject("gem.Eviscerate", [](json& gem) { gem["effects"][0]["levels"]["2"]["requirements"]["reqDex"] = -1; });
        reject("gem.GhostDance", [](json& gem) { gem["effects"][0]["levels"]["1"].erase("spiritReservationFlat"); });
        reject("gem.WindDancer", [](json& gem) { gem["effects"][1]["levels"]["3"]["cost"]["ManaPerMinute"] = 100; });
        reject("gem.InfernalCry", [](json& gem) { gem["effects"].erase(1); });
        reject("sup.RapidAttacks2", [](json& gem) { gem["source"]["gemFamily"] = ""; });
        reject("sup.CloseCombat2", [](json& gem) { gem["effects"][0]["levels"]["1"]["costMultiplier"] = 1; });
    }

    void CheckDevCyclone(const DataPack& pack)
    {
        const auto* gem = pack.FindGem("gem.Cyclone", 1);
        POE_CHECK(gem && gem->GetLevel(1) && gem->GetLevel(20));
        POE_CHECK(gem->GetLevel(1)->manaCostPerMinute == 438);
        POE_CHECK(gem->GetLevel(20)->manaCostPerMinute == 2957);
        Layer1Input input;
        input.gemGeneration = 1;
        input.slots[0] = SkillSlot{ .occupied = true, .gem = { .instanceId = 8, .gemId = "gem.Cyclone", .level = 1 } };
        Config config;
        config.enforceGemRequirements = false;
        for (bool blood : {false, true}) {
            input.bloodMagic = blood;
            input.incAttackSpeedPct = 0;
            StatEngine engine;
            engine.SetLayer1(input);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto snap = engine.GetSnapshot();
            const auto& stats = snap->slotStats[0];
            POE_CHECK(stats.CostPerSecond());
            POE_CHECK_NEAR(stats.poeManaCost, blood ? 0.0 : 7.3, 1e-8);
            POE_CHECK_NEAR(stats.poeLifeCost, blood ? 7.3 : 0.0, 1e-8);
            for (double weaponSpeed : {0.6, 1.0, 2.0}) {
                const auto cost = ComputeCycloneCycleCost(stats, *snap, snap->expectedPoeMana, snap->poeMaxLife, weaponSpeed);
                const double period = CycloneStateMachine::ComputeCyclePeriod(weaponSpeed, stats.attackSpeedMult);
                POE_CHECK_NEAR(cost.magicka, stats.poeManaCost * period, 1e-8);
                POE_CHECK_NEAR(cost.health, stats.poeLifeCost * period, 1e-8);
            }
            input.incAttackSpeedPct = 50;
            engine.SetLayer1(input);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto fastSnap = engine.GetSnapshot();
            const auto& fast = fastSnap->slotStats[0];
            POE_CHECK_NEAR(CycloneRateMultiplier(fast, 1.0) * (fast.poeManaCost + fast.poeLifeCost), 7.3 * 1.5, 1e-8);
            POE_CHECK_NEAR(CycloneRateMultiplier(fast, 10.0), 1.0, 1e-8);
            const auto normalCost = ComputeCycloneCycleCost(stats, *snap, snap->expectedPoeMana, snap->poeMaxLife, 1);
            const auto fastCost = ComputeCycloneCycleCost(fast, *fastSnap, fastSnap->expectedPoeMana, fastSnap->poeMaxLife, 1);
            POE_CHECK_NEAR(fastCost.magicka, normalCost.magicka, 1e-8);
            POE_CHECK_NEAR(fastCost.health, normalCost.health, 1e-8);
        }
        CheckDevCycloneDamage(pack);
    }

    void CheckDevBrutality(const DataPack& pack)
    {
        const auto* gem = pack.FindGem("sup.Brutality1", 1);
        POE_CHECK(gem && gem->GetLevel(1));
        const auto& row = *gem->GetLevel(1);
        POE_CHECK(!row.GetStat("deal_no_elemental_damage") && !row.GetStat("base_deal_no_chaos_damage"));
        POE_CHECK(!row.GetStat("support_brutality_physical_damage_+%_final"));
        POE_CHECK(BuildGemHelpText(*gem, 1).find("50%") != std::string::npos);
        Layer1Input input;
        input.gemGeneration = 1;
        auto& linked = input.slots[1];
        linked = { .occupied = true, .gem = { .instanceId = 21, .gemId = "gem.Fireball", .level = 1, .socketCount = 1 } };
        input.slots[0] = linked;
        input.slots[0].gem.instanceId = 20;
        linked.gem.socketedGems.push_back({ .instanceId = 22, .gemId = "sup.Brutality1", .level = 1 });
        Config config;
        config.enforceGemRequirements = false;
        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto stats = engine.GetSnapshot();
        const auto* plain = stats->slotStats[0].FindDamageSource(1);
        const auto* boosted = stats->slotStats[1].FindDamageSource(1);
        POE_CHECK(plain && boosted && !stats->slotStats[1].dealNoChaos);
        const double fire = plain->hitDamage.byType[1].Average();
        POE_CHECK(fire > 0);
        POE_CHECK_NEAR(boosted->hitDamage.byType[1].Average(), fire * 0.5, 1e-8);
        POE_CHECK_NEAR(boosted->hitDamage.byType[0].Average(), fire * 0.25, 1e-8);

        StatSnapshot neutral;
        neutral.poe2Passives = true;
        neutral.passiveAilments.poe2 = true;
        linked.gem.gemId = "spell:Skyrim.esm|01C789";
        NativeSpellDescriptor desc{ .bindingId = linked.gem.gemId, .hasDamage = true, .isFire = true };
        const auto spell = ComputeNativeSpellAugment(linked, desc, pack, &neutral, false);
        POE_CHECK(spell.valid && !spell.cannotPoison);
        const auto raw = NativeSpellBasePacket(DamageType::Fire, 100);
        POE_CHECK_NEAR(NativeIncreaseMult(raw, &neutral, spell.hitKind), 0.75, 1e-8);
        for (const auto id : {"attack:Bow", "attack:MeleeStrike", "attack:MeleeSlam"}) {
            linked.gem.gemId = id;
            const auto aug = ComputeNativeAttackAugment(linked, pack);
            POE_CHECK(!aug.dealNoElemental && !aug.dealNoChaos && aug.physicalDamageMult == 1);
            POE_CHECK(aug.supportDamage.gainAsPhysicalPct == 25 && aug.supportDamage.elementalMult == 0.5);
            NativeHitKind kind{ .attack = true, .supportDamage = aug.supportDamage };
            DamagePacket mixed;
            mixed.byType[0] = {40, 40};
            mixed.byType[1] = {40, 40};
            mixed.byType[4] = {20, 20};
            TargetAilmentHitDamage target;
            ApplyNativeHitBonuses(mixed, neutral, kind, false, false, target);
            POE_CHECK(mixed.byType[0].Average() == 65 && mixed.byType[1].Average() == 20 && mixed.byType[4].Average() == 20);
            for (const auto type : {DamageType::Cold, DamageType::Fire, DamageType::Lightning}) {
                const auto herald = HeraldAttackDamage(type, 100, 1.0, 1.0, neutral, aug.supportDamage, true, false);
                POE_CHECK(herald.TotalAverage() == 75 && herald.byType[0].Average() == 25);
            }
            auto untyped = NativeSpellBasePacket(DamageType::Count, 100);
            ApplyNativeHitBonuses(untyped, neutral, spell.hitKind, false, false, target);
            POE_CHECK_NEAR(untyped.byType[0].Average(), 25, 1e-8);
            POE_CHECK_NEAR(untyped.TotalAverage(), 75, 1e-8);
            auto gained = raw;
            auto bonus = neutral;
            bonus.passiveAilments.extraDamage.randomElementGainPct = 20;
            bonus.passiveAilments.extraDamage.coldAsFireAgainstFrozenPct = 30;
            auto cold = NativeSpellBasePacket(DamageType::Cold, 100);
            ApplyNativeHitBonuses(cold, bonus, kind, false, false, target);
            POE_CHECK(cold.randomElementExtra[0].Average() == 10 && cold.targetAilmentExtra[0].Average() == 15);
            bonus.passiveAilments.extraDamage.gain[1][4] = 100;
            ApplyNativeHitBonuses(gained, bonus, kind, false, false, target);
            POE_CHECK(gained.byType[0].Average() == 25 && gained.byType[4].Average() == 100);
            neutral.passiveAilments.dealOnlyFire = true;
            for (const auto type : {DamageType::Cold, DamageType::Fire, DamageType::Lightning}) {
                const auto herald = HeraldAttackDamage(type, 100, 1.0, 1.0, neutral, aug.supportDamage, true, false);
                POE_CHECK(herald.TotalAverage() == (type == DamageType::Fire ? 50 : 0));
            }
            auto restricted = raw;
            ApplyNativeHitBonuses(restricted, neutral, kind, false, false, target);
            POE_CHECK(restricted.TotalAverage() == 50 && restricted.byType[0].Average() == 0);
            neutral.passiveAilments.dealOnlyFire = false;
        }
    }

    void CheckDevChain(const DataPack& pack)
    {
        Layer1Input input;
        input.gemGeneration = 1;
        input.slots[0] = SkillSlot{ .occupied = true, .gem = { .instanceId = 5, .gemId = "gem.Arc", .socketCount = 1 } };
        input.slots[1] = input.slots[0];
        input.slots[1].gem.instanceId = 6;
        input.slots[1].gem.socketedGems.push_back({ .instanceId = 7, .gemId = "sup.Chain1" });
        Config config;
        config.enforceGemRequirements = false;
        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto snap = engine.GetSnapshot();
        const auto& plain = snap->slotStats[0];
        const auto& linked = snap->slotStats[1];
        POE_CHECK(linked.chainCount == plain.chainCount + 1);
        POE_CHECK(plain.FindDamageSource(1) && linked.FindDamageSource(1));
        POE_CHECK_NEAR(plain.FindDamageSource(1)->damageMoreMult, linked.FindDamageSource(1)->damageMoreMult, 1e-8);
        auto cast = BuildGen1CastData(linked);
        POE_CHECK_NEAR(cast.ChainHitFactor(), 1.0, 1e-8);
        POE_CHECK_NEAR(cast.ChainHitFactor(true), 0.7, 1e-8);
        cast.chained = true;
        POE_CHECK_NEAR(cast.ChainHitFactor(), 0.7, 1e-8);
        POE_CHECK_NEAR(cast.ChainHitFactor(true), 0.7, 1e-8);
        input.slots[1].gem.gemId = "attack:Bow";
        auto bow = ComputeNativeAttackAugment(input.slots[1], pack);
        POE_CHECK_NEAR(bow.hitDamageMult, 1.0, 1e-8);
        POE_CHECK_NEAR(bow.afterChainDamageMult, 0.7, 1e-8);
    }

    void CheckTrialSkills(const DataPack& pack, const json& cyclone)
    {
        using namespace std::chrono_literals;
        const auto& rates = cyclone.at("costPerMinuteByLevel");
        for (int level = 1; level <= 20; ++level) {
            const auto* row = pack.FindGem("gem.Cyclone", 1)->GetLevel(static_cast<std::uint8_t>(level));
            POE_CHECK(row && rates.at(std::to_string(level)) == row->manaCostPerMinute);
        }
        POE_CHECK(rates.at("1") == 438 && rates.at("20") == 2957 && rates.at("40") == 11528);
        for (const int fps : {24, 60, 144}) {
            for (const auto& [key, value] : rates.items()) {
                const auto rate = value.get<std::uint32_t>();
                double mana = 0;
                for (int frame = 0; frame < 60 * fps; ++frame)
                    mana += CycloneTrialManaBetween(rate, frame * 1000ms / fps, (frame + 1) * 1000ms / fps);
                POE_CHECK_NEAR(mana, rate, 1e-6);
            }
        }
        CheckTrialPenetrationSockets(pack);
        for (const auto id : {"sup.FirePenetration1", "sup.ColdPenetration", "sup.LightningPenetration"}) {
            const auto* gem = pack.FindGem(id, 1);
            POE_CHECK(gem && gem->name == "원소 관통" && gem->gemFamily == "Elemental Penetration");
            POE_CHECK(BuildGemHelpText(*gem, 1).find("30%") != std::string::npos);
            POE_CHECK(pack.CanSupportApply(id, "gem.HeraldOfAsh", nullptr, 1));
            POE_CHECK(!pack.CanSupportApply(id, "gem.TimeOfNeed", nullptr, 1));
            const auto pen = SummarizeGen1SupportEffect(*gem->GetLevel(1)).penetrationPct;
            for (auto type : {DamageType::Physical, DamageType::Fire, DamageType::Cold, DamageType::Lightning, DamageType::Chaos}) {
                const auto amount = pen[static_cast<std::size_t>(type)];
                const bool elemental = type != DamageType::Physical && type != DamageType::Chaos;
                POE_CHECK(amount == (elemental ? 30 : 0));
                POE_CHECK(MonsterModSystem::ApplyResistancePenetration(50, amount) == (elemental ? 20 : 50));
            }
        }
        for (const auto tier : { 1, 2, 3 }) {
            const UncutGemSpec spec{ UncutGemKind::Support, static_cast<std::uint8_t>(tier) };
            const auto choices = UncutGems::ListEngravableGems(spec, pack);
            for (const auto id : { "sup.FirePenetration1", "sup.ColdPenetration", "sup.LightningPenetration" }) {
                const bool allowed = tier >= 2 && std::string_view(id) == "sup.ColdPenetration";
                POE_CHECK(UncutGems::CanEngraveGem(spec, id, pack).ok == allowed);
                POE_CHECK(std::ranges::count(choices, id) == (allowed ? 1 : 0));
            }
        }
        SkillSlot slot{ .occupied = true, .gem = { .instanceId = 1, .gemId = "attack:MeleeStrike", .socketCount = 2 } };
        slot.gem.socketedGems.push_back({.instanceId = 2, .gemId = "sup.ColdPenetration"});
        slot.gem.socketedGems.push_back({.instanceId = 3, .gemId = "sup.FirePenetration1"});
        for (const auto id : {"attack:MeleeStrike", "attack:Bow", "gem.LightningArrow"}) {
            slot.gem.gemId = id;
            const auto native = ComputeNativeAttackAugment(slot, pack);
            POE_CHECK(native.elementalPenetration);
            POE_CHECK(native.penetrationPct[static_cast<std::size_t>(DamageType::Lightning)] == 30);
            POE_CHECK_NEAR(native.costMult, 1.2, 1e-8);
        }
        slot.gem.socketedGems.erase(slot.gem.socketedGems.begin());
        POE_CHECK(ComputeNativeAttackAugment(slot, pack).penetrationPct[static_cast<std::size_t>(DamageType::Fire)] == 30);

        for (const bool first : {true, false}) {
            const auto id = first ? "sup.EnduringImpact1" : "sup.EnduringImpact2";
            const auto* support = pack.FindGem(id, 1);
            POE_CHECK(support && support->GetLevel(1));
            POE_CHECK(pack.CanSupportApply(id, "gem.HeraldOfAsh", nullptr, 1));
            POE_CHECK(pack.CanSupportApply(id, "gem.Cyclone", nullptr, 1));
            const auto charges = SummarizeGen1SupportEffect(*support->GetLevel(1)).heavyStunCharges;
            POE_CHECK(charges.chancePct == (first ? 10 : 15) && charges.uniqueCount == (first ? 2 : 3));
            POE_CHECK(BuildGemHelpText(*support, 1).find(first ? "10%" : "15%") != std::string::npos);
        }
        ActiveHeralds active;
        active.ashLevel = 1;
        KillEvent event{.source = KillSource::WeaponHit, .killingBlowDamage = 119, .lifeBeforeBlow = 100, .victimMaxLife = 100};
        POE_CHECK(!EvaluateHeraldKill(event, active, pack).ashAttack);
        event.killingBlowDamage = 120;
        auto result = EvaluateHeraldKill(event, active, pack);
        POE_CHECK(!result.ash && result.ashAttack && result.ashAttack->radius == 12);
        POE_CHECK_NEAR(result.ashAttack->fireDamage, 6, 1e-8);
        active.ashLevel = 20;
        result = EvaluateHeraldKill(event, active, pack);
        POE_CHECK(result.ashAttack);
        POE_CHECK_NEAR(result.ashAttack->fireDamage, 9.8, 1e-8);
        AilmentSystem system;
        HitAilmentInput hit;
        hit.fireHitPoe = result.ashAttack->fireDamage;
        hit.skill.alwaysIgnite = true;
        hit.igniteRoll01 = 0.99;
        hit.targetAilmentThresholdPoe = 1e6;
        POE_CHECK(system.ApplyHitAilments(1, hit).appliedIgnite);
        POE_CHECK(system.FlammabilityChancePercent(1) < 1);
        hit.targetElementalImmune = true;
        POE_CHECK(!system.ApplyHitAilments(2, hit).appliedIgnite);
        hit.targetElementalImmune = false;
        hit.skill.alwaysIgnite = false;
        POE_CHECK(!system.ApplyHitAilments(1, hit).appliedIgnite);
        POE_CHECK_NEAR(system.TickActor(1, 6, false).firePoeDamage, 9.8, 1e-8);
        active.iceLevel = active.thunderLevel = 1;
        event.victimFrozen = event.victimShocked = true;
        event.source = KillSource::SecondaryAttack;
        const auto secondary = EvaluateHeraldKill(event, active, pack);
        POE_CHECK(secondary.ashAttack && !secondary.ice && !secondary.thunder && !secondary.ash);
        POE_CHECK_NEAR(secondary.ashAttack->fireDamage, 9.8, 1e-8);
        for (const auto source : {KillSource::Spell, KillSource::HeraldEffect, KillSource::DamageOverTime}) {
            event.source = source;
            POE_CHECK(!EvaluateHeraldKill(event, active, pack).ashAttack);
        }
    }
}

int CheckChoiceTreeData(const json& root, const DataPack& gems);
void CheckDevColdBow(const DataPack& pack);
void CheckDevEvasiveBuffs(const DataPack& pack);
void CheckDevElementalFields(const DataPack& pack);
void CheckDevPopularSupports(const DataPack& pack);
void CheckDevSwordSkills(const DataPack& pack);
void CheckDevWarcries(const DataPack& pack);
void CheckDevSpiritSkills(const DataPack& pack);
void CheckDevPopularShowcase(const DataPack& pack);
void CheckDevRetinueSkills(const DataPack& pack);
void CheckDevGemHelp30(const DataPack& pack);
void CheckDevNativeMelee(const DataPack& pack);
void CheckDevExtraBanners(const DataPack& pack);
void CheckDevManaOverflow(const DataPack& pack);
void CheckDevSwordActions(const DataPack& pack);
void CheckDevCrushSkills(const DataPack& pack);
void CheckDevDaggerSkills(const DataPack& pack);
void CheckDevBowExpansion(const DataPack& pack);
void CheckDevRallySkills(const DataPack& pack);

// Test process only. No package, game installation or persistence hooks are involved.
int CheckClientTrial(const std::filesystem::path& source)
{
    std::ifstream in(source, std::ios::binary);
    const auto root = json::parse(in);
    POE_CHECK(root.at("schema") == "skyrimpoe.clientTrial/1" && root.at("playable") == false);
    for (const auto section : {"tree", "core", "items", "rules"}) {
        const auto& meta = root.at(section).at("meta");
        POE_CHECK(meta.at("game") == "poe2" && meta.at("contentGeneration") == 1);
        POE_CHECK(meta.at("gameVersion") == "1.0-preview" && meta.at("playable") == false);
        POE_CHECK(!meta.contains("buildId"));
    }
    const ScopedRulesOverride trial(root.at("rules"));
    const auto& rules = ActiveRuleValues();
    POE_CHECK(rules.bleed.durationSeconds == 8 && rules.bleed.playerDurationSeconds == 5);
    POE_CHECK(rules.poison.durationSeconds == 4 && rules.ignite.durationSeconds == 5);
    DataPack core;
    Gen1ItemPack items;
    std::string error;
    if (!core.LoadFromJsonString(root.at("core").dump(), &error)) throw std::runtime_error("core: " + error);
    if (!items.LoadFromJsonString(root.at("items").dump(), &error)) throw std::runtime_error("items: " + error);
    CheckDevRain(core);
    CheckDevSiphon(core);
    CheckDevSnap(core);
    CheckDevQuality(core);
    CheckDevCyclone(core);
    CheckDevChain(core);
    CheckDevBrutality(core);
    CheckDevEquipmentSkills(core);
    CheckClientGemLoading(core);
    CheckMalformedClientGems(root.at("core"));
    CheckDevColdBow(core);
    CheckDevEvasiveBuffs(core);
    CheckDevElementalFields(core);
    CheckDevPopularSupports(core);
    CheckDevSwordSkills(core);
    CheckDevWarcries(core);
    CheckDevSpiritSkills(core);
    CheckDevPopularShowcase(core);
    CheckDevRetinueSkills(core);
    CheckDevGemHelp30(core);
    CheckDevNativeMelee(core);
    CheckDevExtraBanners(core);
    CheckDevManaOverflow(core);
    CheckDevSwordActions(core);
    CheckDevCrushSkills(core);
    CheckDevDaggerSkills(core);
    CheckDevBowExpansion(core);
    CheckDevRallySkills(core);
    CheckDevArmour(items);
    CheckTrialSkills(core, root.at("core").at("meta").at("gemSource").at("cyclone"));
    POE_CHECK(core.ExpectedDefense(80).bestArmour == 1411);
    const auto* cuirass = items.FindBase("base.Abyssal_Cuirass");
    POE_CHECK(cuirass && cuirass->armour == 570 && cuirass->implicitLines.empty());
    const auto* iceShot = core.FindGem("gem.IceShot", 1);
    POE_CHECK(iceShot && iceShot->craftingTier == 5);
    const auto* fireball = core.FindGem("gem.Fireball", 1);
    POE_CHECK(fireball && fireball->FindStatSet(1));
    const auto* row = fireball->FindStatSet(1)->GetLevel(1);
    POE_CHECK(row && row->GetStat("spell_minimum_base_fire_damage") == 9);
    POE_CHECK(row->GetStat("spell_maximum_base_fire_damage") == 13);
    AilmentSystem system;
    HitAilmentInput hit;
    Layer1Input layer;
    layer.gemGeneration = 1;
    layer.slots[0] = SkillSlot{ .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Fireball" } };
    layer.slots[1] = SkillSlot{ .occupied = true, .gem = { .instanceId = 2, .gemId = "gem.HeraldOfAsh", .socketCount = 1 } };
    layer.slots[1].gem.socketedGems.push_back({ .instanceId = 3, .gemId = "sup.ColdPenetration" });
    StatEngine engine;
    engine.SetLayer1(layer);
    Config config;
    config.enforceGemRequirements = false;
    POE_CHECK(engine.RebuildIfDirty(core, config));
    const auto snapshot = engine.GetSnapshot();
    POE_CHECK(snapshot->slotStats[1].elementalPenetration);
    POE_CHECK(snapshot->slotStats[1].penetrationPct[static_cast<std::size_t>(DamageType::Fire)] == 30);
    const auto* delivery = snapshot->slotStats[0].FindDamageSource(1);
    POE_CHECK(delivery);
    const auto& fire = delivery->baseDamage.byType[static_cast<std::size_t>(DamageType::Fire)];
    POE_CHECK(fire.min == 9 && fire.max == 13);
    hit.fireHitPoe = fire.max;
    hit.igniteChancePct = 100;
    POE_CHECK(system.ApplyHitAilments(1, hit).appliedIgnite);
    POE_CHECK_NEAR(system.TickActor(1, 6, false).firePoeDamage, 13, 1e-8);
    POE_CHECK_NEAR(system.TickActor(1, 1, false).firePoeDamage, 0, 0);
    std::mt19937_64 rng(486);
    unsigned identified = 0;
    for (unsigned level = 1; level <= 100; ++level) {
        POE_CHECK(core.ExpectedDefense(level).level == level);
        for (auto family : {Gen1ItemFamily::Ring, Gen1ItemFamily::Bow, Gen1ItemFamily::Jewel}) {
            for (auto rarity : {Gen1Rarity::Magic, Gen1Rarity::Rare}) {
                const auto item = IdentifyGen1Item(items, family, {}, level, rarity, rng);
                const bool eligible = CanIdentifyGen1Item(items, family, {}, level, rarity);
                POE_CHECK(item.has_value() == eligible);
                if (!item) continue;
                const auto* base = items.FindBase(item->baseId);
                POE_CHECK(base && base->family == family && base->req.level <= level);
                if (family == Gen1ItemFamily::Jewel) POE_CHECK(base->dropLevel <= level);
                POE_CHECK(!item->affixes.empty());
                for (const auto& affix : item->affixes) {
                    const auto* definition = items.FindAffix(affix.affixId);
                    POE_CHECK(definition && definition->level <= level);
                }
                ++identified;
            }
        }
    }
    POE_CHECK(identified == 562);
    std::cout << "Fireball 9-13, ignite 13 over 5s, Ice Shot tier 5, identified " << identified << "/600\n";
    return CheckChoiceTreeData(root, core);
}


// The offline builder separately checks the generation GLOB in the binary ESP.
void CheckDev10Starter(const DataPack& pack, const SaveGeneration& dev);
void CheckDevGemFlow(const DataPack& pack, const SaveGeneration& dev);
void CheckPersistentReservation(const DataPack& pack, const std::string& buff);

int CheckDevPackage(const std::filesystem::path& root)
{
    std::array<ContentFile, 5> files{{
        { "SKSE/Plugins/SkyrimPoE/packs/core.json", {} }, { "SKSE/Plugins/SkyrimPoE/packs/tree.json", {} },
        { "SKSE/Plugins/SkyrimPoE/packs/items.json", {} }, { "SKSE/Plugins/SkyrimPoE/packs/rules.json", {} },
        { "SkyrimPoE.esp", {} }
    }};
    std::array<json, 4> meta;
    DataPack core;
    PassiveTreeData tree;
    ItemData items;
    Gen1ItemPack gen1;
    RulesPack rules;
    auto load = [&](std::size_t i, auto& pack) {
        auto bytes = ReadContentFile(root / files[i].path);
        files[i].sha256 = ContentSha256(bytes);
        meta[i] = json::parse(bytes).at("meta");
        std::string error;
        if (!pack.LoadFromJsonString(bytes, &error)) throw std::runtime_error(std::string(files[i].path) + ": " + error);
        if (i == 2 && !gen1.LoadFromJsonString(bytes, &error)) throw std::runtime_error(error);
    };
    load(0, core);
    load(1, tree);
    load(2, items);
    load(3, rules);
    files.back().sha256 = ContentSha256(ReadContentFile(root / files.back().path));
    const auto manifest = json::parse(ReadContentFile(root / kContentManifestPath));
    const auto check = CheckContent(meta, manifest, files, 1u);
    for (const auto& reason : check.reasons) std::cerr << reason << "\n";
    POE_CHECK(check.identity && check.identity->gameVersion == "1.0-dev" && tree.UsesChoiceRules());
    POE_CHECK(core.Generation() == 1 && items.Generation() == 1);
    POE_CHECK(rules.Values() && rules.Values()->bleed.durationSeconds == 8 && rules.Values()->bleed.playerDurationSeconds == 5);
    const ScopedRulesOverride overrideRules(json::parse(ReadContentFile(root / files[3].path)));
    const SaveGeneration dev{ check.identity->game, check.identity->contentGeneration,
        check.identity->gameVersion, check.identity->buildId, "0.1.0" };
    CheckDev10Starter(core, dev);
    CheckDevGemFlow(core, dev);
    CheckPersistentReservation(core, "gem.WarBanner");
    CheckPersistentReservation(core, "gem.GhostDance");
    CheckDevRain(core);
    CheckDevSiphon(core);
    CheckDevSnap(core);
    CheckDevQuality(core);
    CheckDevCyclone(core);
    CheckDevChain(core);
    CheckDevBrutality(core);
    CheckDevEquipmentSkills(core);
    CheckClientGemLoading(core);
    CheckDevColdBow(core);
    CheckDevEvasiveBuffs(core);
    CheckDevElementalFields(core);
    CheckDevPopularSupports(core);
    CheckDevSwordSkills(core);
    CheckDevWarcries(core);
    CheckDevSpiritSkills(core);
    CheckDevPopularShowcase(core);
    CheckDevRetinueSkills(core);
    CheckDevGemHelp30(core);
    CheckDevNativeMelee(core);
    CheckDevExtraBanners(core);
    CheckDevManaOverflow(core);
    CheckDevSwordActions(core);
    CheckDevCrushSkills(core);
    CheckDevDaggerSkills(core);
    CheckDevBowExpansion(core);
    CheckDevRallySkills(core);
    CheckDevArmour(gen1);
    CheckTrialSkills(core, meta[0].at("gemSource").at("cyclone"));
    std::cout << "Verified development build " << check.identity->buildId << "\n";
    return 0;
}
