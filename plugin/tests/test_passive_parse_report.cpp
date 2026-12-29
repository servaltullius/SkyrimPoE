#include "test_harness.h"

#include "core/DamageConversion.h"
#include "core/PassiveStatParser.h"
#include "core/PassiveTree.h"
#include "core/StatEngine.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <string>

namespace
{
    using namespace SkyrimPoE::Core;
    using Json = nlohmann::json;

    Json ParseDisplay(const std::vector<std::string>& lines, bool keystone, const PassiveTreeData& tree,
        bool phylactery = false, bool deferred = false, std::uint32_t nodeId = 0)
    {
        auto result = Json::array();
        const bool withheld = (tree.UsesChoiceRules() &&
            (deferred || !PassiveStatParser::ValidChoiceBundle(nodeId, lines, keystone))) || (tree.Generation() == 1 && keystone &&
            !PassiveStatParser::SupportsPoe2Keystone(lines, tree.UsesChoiceRules(), nodeId));
        for (const auto& line : lines) {
            PassiveStatTotals stats;
            stats.choiceRules = tree.UsesChoiceRules();
            bool full = tree.Generation() == 1
                ? PassiveStatParser::ParsePoe2Line(line, stats, keystone, nodeId)
                : PassiveStatParser::ParseLine(line, stats);
            auto mapped = PassiveStatParser::Describe(stats);
            if (phylactery) {
                if (line == "Can Socket a non-Unique Basic Jewel into the Phylactery") {
                    mapped["nonUniqueBasicJewelSocket"] = 1.0;
                } else if (line == "100% increased Effect of bonuses gained from Socketed Jewel") {
                    mapped["socketedJewelEffectMultiplier"] = 2;
                } else if (line == "50% more Mana Cost of Skills if you have no Energy Shield") {
                    mapped["manaCostMultiplierWithoutEnergyShield"] = 1.5;
                }
                full = !mapped.empty();
            }
            if (withheld) {
                full = false;
                mapped.clear();
            }
            result.push_back({
                { "line", line }, { "status", full ? "full" : "unsupported" },
                { "stats", std::move(mapped) }
            });
        }
        return result;
    }

    std::string ReadBytes(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        POE_CHECK(input.good());
        return { std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    }

    void CollectDrawbacks(const Json& parsed, std::set<std::string>& unsupported,
        std::set<std::string>& implemented)
    {
        if (std::ranges::none_of(parsed, [](const auto& line) { return line.at("status") == "full"; })) {
            return;
        }
        for (const auto& line : parsed) {
            const auto& text = line.at("line").get_ref<const std::string&>();
            if (line.at("status") == "unsupported" && PassiveStatParser::IsPoe2Drawback(text)) {
                unsupported.insert(text);
            } else if (line.at("stats").contains("blockedHitDamageTakenPct") ||
                line.at("stats").contains("energyShieldBypassPct") ||
                line.at("stats").contains("shareBlindOnHit") || line.at("stats").contains("convertLifeToEsPct") ||
                (line.at("stats").contains("sandDiskAreaIncPct") && PassiveStatParser::IsPoe2Drawback(text))) {
                implemented.insert(text);
            }
        }
    }

    std::string BuildReport(const std::filesystem::path& path, Json* mixed = nullptr)
    {
        const auto input = Json::parse(ReadBytes(path));
        const auto& raw = input.contains("tree") ? input.at("tree") : input;
        PassiveTreeData tree;
        std::string error;
        if (!tree.LoadFromJsonString(raw.dump(), &error)) throw std::runtime_error(error);
        auto nodes = Json::object();
        std::map<std::uint32_t, Json> mixedNodes;
        for (const auto& [id, node] : tree.AllNodes()) {
            auto result = Json::object();
            const bool keystone = node.kind == PassiveNodeKind::Keystone;
            const bool phylactery = PassiveTree::IsPhylactery(tree.Generation(), id);
            result["node"] = ParseDisplay(node.stats, keystone, tree, phylactery, node.deferred, id);
            for (const auto& option : node.attrOptions) {
                result["attributeOptions"][std::to_string(option.id)] = ParseDisplay(option.stats, false, tree, false, node.deferred, id);
            }
            for (const auto& effect : node.choiceEffects) {
                result["choiceEffects"][std::to_string(effect.effectId)] = ParseDisplay(effect.stats, false, tree, false, effect.deferred, id);
            }
            for (const auto& [key, variant] : node.variants) {
                result["variants"][key] = ParseDisplay(variant.stats, keystone, tree, phylactery, node.deferred, id);
            }
            if (mixed && tree.Generation() == 1) {
                std::set<std::string> unsupported, implemented, unavailableReplacements, loneDrawbacks;
                const auto collectReplacement = [&](std::span<const std::string> lines) {
                    const auto replacement = PassiveStatParser::UnimplementedPoe2ManaRegenReplacement(lines, tree.UsesChoiceRules(), id);
                    if (!replacement.empty()) unavailableReplacements.emplace(replacement);
                };
                // 결정 553: 보류된 표시와 키스톤은 따로 판정한다.
                const auto collectLone = [&](std::span<const std::string> lines, bool deferred) {
                    if (!keystone && !(tree.UsesChoiceRules() && deferred) &&
                        PassiveStatParser::LeavesOnlyPoe2Drawbacks(lines, tree.UsesChoiceRules(), id)) {
                        std::ranges::copy_if(lines, std::inserter(loneDrawbacks, loneDrawbacks.end()),
                            PassiveStatParser::IsPoe2Drawback);
                    }
                };
                CollectDrawbacks(result.at("node"), unsupported, implemented);
                collectReplacement(node.stats);
                collectLone(node.stats, node.deferred);
                for (const auto& option : node.attrOptions) {
                    CollectDrawbacks(result.at("attributeOptions").at(std::to_string(option.id)), unsupported, implemented);
                    collectReplacement(option.stats);
                }
                for (const auto& effect : node.choiceEffects) {
                    CollectDrawbacks(result.at("choiceEffects").at(std::to_string(effect.effectId)), unsupported, implemented);
                    collectReplacement(effect.stats);
                    collectLone(effect.stats, effect.deferred);
                }
                for (const auto& [key, variant] : node.variants) {
                    CollectDrawbacks(result.at("variants").at(key), unsupported, implemented);
                    collectReplacement(variant.stats);
                    collectLone(variant.stats, node.deferred);
                }
                if (!unsupported.empty() || !implemented.empty() || !unavailableReplacements.empty() || !loneDrawbacks.empty()) {
                    const bool deferred = !unsupported.empty() || !unavailableReplacements.empty() || !loneDrawbacks.empty();
                    Json entry{
                        { "id", id },
                        { "unsupportedDrawbacks", unsupported },
                        { "implementedDrawbacks", implemented },
                        { "treatment", deferred ? "deferred" : "implemented" }
                    };
                    if (!unavailableReplacements.empty()) entry["unsupportedManaRegenReplacement"] = unavailableReplacements;
                    if (!loneDrawbacks.empty()) entry["drawbacksWithoutBenefit"] = loneDrawbacks;
                    mixedNodes.emplace(id, std::move(entry));
                }
            }
            nodes[std::to_string(id)] = std::move(result);
        }
        if (mixed) {
            auto entries = Json::array();
            for (auto& [id, entry] : mixedNodes) {
                entries.push_back(std::move(entry));
            }
            *mixed = { { "contentGeneration", tree.Generation() }, { "nodes", std::move(entries) } };
        }
        Json report{ { "contentGeneration", tree.Generation() }, { "nodes", std::move(nodes) } };
        if (tree.Generation() == 0) {
            auto masteries = Json::object();
            for (const auto& [key, _] : raw.at("masteryEffects").items()) {
                const auto id = static_cast<std::uint32_t>(std::stoul(key));
                const auto* effect = tree.FindMasteryEffect(id);
                POE_CHECK(effect);
                masteries[key] = ParseDisplay(effect->stats, false, tree);
            }
            report["masteries"] = std::move(masteries);
        }
        return report.dump() + "\n";
    }
}

int WritePassiveParseReport(const std::filesystem::path& tree, const std::filesystem::path& output,
    const std::filesystem::path& mixedOutput)
{
    try {
        Json mixed;
        const auto report = BuildReport(tree, mixedOutput.empty() ? nullptr : &mixed);
        const auto write = [](const std::filesystem::path& path, const std::string& contents) {
            std::ofstream stream(path, std::ios::binary);
            stream.exceptions(std::ios::failbit | std::ios::badbit);
            stream << contents;
            stream.close();
        };
        write(output, report);
        if (!mixedOutput.empty()) write(mixedOutput, mixed.dump(2) + "\n");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

POE_TEST("PoE2 passive parser report is reproducible byte for byte")
{
    const std::filesystem::path data(POE_TEST_DATA_DIR);
    const auto actual = BuildReport(data / "packs" / "gen1" / "tree.json");
    const auto expected = ReadBytes(data / "poe2" / "reports" / "tree-parse.json");
    POE_CHECK(actual == expected);
}

POE_TEST("PoE2 mixed node report matches the parsed drawbacks")
{
    const std::filesystem::path data(POE_TEST_DATA_DIR);
    Json mixed;
    (void)BuildReport(data / "packs/gen1/tree.json", &mixed);
    POE_CHECK(mixed.dump(2) + "\n" == ReadBytes(data / "poe2/reports/tree-mixed-nodes.json"));
}

POE_TEST("Decision 553: a node whose benefit is unsupported never applies its drawback alone")
{
    PassiveTreeData tree;
    std::string error;
    POE_CHECK(tree.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/tree.json", &error));
    const auto aggregate = [&](std::uint32_t id) {
        PassiveTreeState state;
        state.classSelected = true;
        state.generation = 1;
        state.allocatedNodes = { id };
        return PassiveStatParser::AggregateTree(tree, state);
    };
    // Every node of the pack that used to apply nothing but a cost.
    for (const auto id : { 8415u, 13108u, 13468u, 15986u, 32637u, 38329u, 41076u, 49543u, 53187u, 53910u, 63759u }) {
        const auto stats = aggregate(id);
        POE_CHECK(stats.parsedStatLines == 0 && stats.unparsedStatLines >= 2);
        POE_CHECK(PassiveStatParser::Describe(stats).empty());
    }
    // A reduction that protects the player is a benefit: Slippery Ice, Iron Slippers, Unhindered and Momentum.
    for (const auto id : { 23362u, 31724u, 32543u, 63579u }) {
        const auto stats = aggregate(id);
        POE_CHECK(stats.parsedStatLines == 1 && stats.unparsedStatLines == 1);
    }

    using Lines = std::vector<std::string>;
    const std::string cost = "10% reduced maximum Life", benefit = "20% increased Fire Damage", unknown = "Unrecognised benefit";
    for (const bool choices : { false, true }) {
        POE_CHECK(PassiveStatParser::LeavesOnlyPoe2Drawbacks(Lines{ cost, unknown }, choices));
        POE_CHECK(!PassiveStatParser::LeavesOnlyPoe2Drawbacks(Lines{ cost, benefit, unknown }, choices));
        POE_CHECK(!PassiveStatParser::LeavesOnlyPoe2Drawbacks(Lines{ cost, benefit }, choices));
        // A node made only of costs is what the game shows. Nothing is missing from it.
        POE_CHECK(!PassiveStatParser::LeavesOnlyPoe2Drawbacks(Lines{ cost }, choices));
        POE_CHECK(!PassiveStatParser::LeavesOnlyPoe2Drawbacks(Lines{ unknown }, choices));
    }
}

POE_TEST("PoE2 1.0 reports and aggregates only the selected non-deferred effect")
{
    PassiveTreeData tree;
    std::string error;
    POE_CHECK(tree.LoadFromJsonString(R"({
        "meta":{"contentGeneration":1,"gameVersion":"1.0-preview"},
        "classes":[{"id":0,"contentId":"cls.Test","startNodeId":1,"ascendancies":[{"id":"asc.Test","startNodeId":2}]}],
        "nodes":[{"id":1,"k":5},{"id":2,"k":6,"asc":"asc.Test"},
            {"id":60287,"k":1,"asc":"asc.Test","deferred":true,"stats":["20% increased Fire Damage"],
             "choiceEffects":[
                {"effectId":32952,"deferred":false,"stats":["+2 to Level of all Skills with a Strength requirement"]},
                {"effectId":63259,"deferred":false,"stats":["+2 to Level of all Skills with a Dexterity requirement"]},
                {"effectId":37397,"deferred":false,"stats":["+2 to Level of all Skills with an Intelligence requirement"]},
                {"effectId":999,"deferred":true,"stats":["20% increased Fire Damage","12% reduced maximum Mana"]}
             ]},
            {"id":2349,"k":0,"asc":"asc.Test","deferred":true,"stats":["20% increased Fire Damage"]},
            {"id":59451,"k":2,"stats":["Withered you inflict also increases Chaos Hit Damage Taken"]},
            {"id":55048,"k":2,"stats":["Deal 20% more Damage for 8 seconds when you are Hit by an Enemy when on Low Life",
                                         "Hits against you have 50% more Critical Damage Bonus","Unrecognised drawback"]}
        ]
    })", &error));
    PassiveTreeState state;
    state.classSelected = true;
    state.generation = 1;
    state.allocatedNodes = { 60287, 2349, 59451, 55048 };
    const auto* node = tree.FindNode(60287);
    POE_CHECK(node && tree.UsesChoiceRules());
    for (const auto id : { 0u, 111u, 999u }) {
        if (id) state.choiceSelections[60287] = id;
        const auto stats = PassiveStatParser::AggregateTree(tree, state);
        POE_CHECK(stats.parsedStatLines == 0 && stats.unparsedStatLines == 4);
        POE_CHECK(PassiveStatParser::Describe(stats).empty());
    }
    const auto* deferred = node->FindChoiceEffect(999);
    POE_CHECK(deferred);
    for (const auto& line : ParseDisplay(deferred->stats, false, tree, false, deferred->deferred))
        POE_CHECK(line.at("status") == "unsupported" && line.at("stats").empty());
    const std::uint32_t choices[]{ 32952, 63259, 37397 };
    constexpr std::string_view names[]{ "strength", "dexterity", "intelligence" };
    for (std::size_t i = 0; i < std::size(choices); ++i) {
        const auto id = choices[i];
        state.choiceSelections[60287] = id;
        const auto stats = PassiveStatParser::AggregateTree(tree, state);
        POE_CHECK(stats.parsedStatLines == 1 && stats.incFireDamagePct == 0.0);
        PassiveStatTotals merged;
        merged.Merge(stats);
        for (std::size_t j = 0; j < std::size(choices); ++j)
            POE_CHECK(merged.requiredAttributeSkillLevels[j] == (i == j ? 2 : 0));
        const auto& option = *node->FindChoiceEffect(id);
        const auto report = ParseDisplay(option.stats, false, tree, false, option.deferred);
        POE_CHECK(report.at(0).at("status") == "full");
        POE_CHECK(report.at(0).at("stats").at("requiredAttributeSkillLevels." + std::string(names[i])) == 2);
        PassiveStatTotals old;
        POE_CHECK(!PassiveStatParser::ParsePoe2Line(option.stats.front(), old));
    }
}

POE_TEST("PoE2 1.0 adds the quality of all skills from every allocated node")
{
    PassiveTreeData tree;
    std::string error;
    POE_CHECK(tree.LoadFromJsonString(R"({
        "meta":{"contentGeneration":1,"gameVersion":"1.0-preview"},
        "classes":[{"id":0,"contentId":"cls.Test","startNodeId":1,"ascendancies":[{"id":"asc.Test","startNodeId":2}]}],
        "nodes":[{"id":1,"k":5},{"id":2,"k":6,"asc":"asc.Test"},
            {"id":34882,"k":0,"asc":"asc.Test","stats":["+2% to Quality of all Skills"]},
            {"id":45248,"k":0,"asc":"asc.Test","stats":["+2% to Quality of all Skills"]},
            {"id":20686,"k":1,"stats":["+5% to Quality of all Skills","+5 to all Attributes"]}
        ]
    })", &error));
    PassiveTreeState state;
    state.classSelected = true;
    state.generation = 1;
    state.ascendancyId = "asc.Test";
    state.allocatedNodes = { 34882 };
    POE_CHECK(PassiveStatParser::AggregateTree(tree, state).allSkillQuality == 2.0);
    state.allocatedNodes = { 34882, 45248, 20686 };
    const auto stats = PassiveStatParser::AggregateTree(tree, state);
    POE_CHECK(stats.allSkillQuality == 9.0 && stats.parsedStatLines == 4 && stats.unparsedStatLines == 0);
    const auto& line = tree.FindNode(34882)->stats.front();
    const auto report = ParseDisplay({ line }, false, tree, false, false);
    POE_CHECK(report.at(0).at("status") == "full" && report.at(0).at("stats").at("allSkillQuality") == 2.0);
    // 0.5 규칙의 팩에는 품질 효과가 있는 젬이 없으므로 이 줄을 받지 않는다.
    PassiveStatTotals old;
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(line, old) && old.allSkillQuality == 0.0);
}

POE_TEST("PoE2 withholds mixed node benefits when a required drawback is unsupported")
{
    const std::filesystem::path data(POE_TEST_DATA_DIR);
    PassiveTreeData tree;
    std::string error;
    POE_CHECK(tree.LoadFromFile(data / "packs/gen1/tree.json", &error));
    PassiveTreeState state;
    state.classSelected = true;
    state.generation = 1;

    state.allocatedNodes = { 52191 };
    const auto deferred = PassiveStatParser::AggregateTree(tree, state);
    POE_CHECK(deferred.incChaosDamagePct == 0.0);
    POE_CHECK(deferred.parsedStatLines == 0);
    POE_CHECK(deferred.unparsedStatLines == 2);

    state.allocatedNodes = { 52068 };
    const auto implemented = PassiveStatParser::AggregateTree(tree, state);
    POE_CHECK(implemented.baseBlockCapOverridePct == 75.0);
    POE_CHECK(implemented.blockedHitDamageTakenPct == 20.0);
    StatSnapshot snapshot;
    snapshot.passiveAilments = implemented;
    POE_CHECK_NEAR(BlockedHitDamageFraction(snapshot), 0.20, 1e-8);

    state.allocatedNodes = { 27491 };
    snapshot.passiveAilments = PassiveStatParser::AggregateTree(tree, state);
    POE_CHECK_NEAR(snapshot.passiveAilments.incEnergyShieldPct, 40.0, 1e-8);
    const double bypass = PlayerDamageBypassingEnergyShield(100.0, snapshot);
    const auto absorbed = AbsorbWithEnergyShield(100.0 - bypass, 1.0, false, 100.0);
    POE_CHECK_NEAR(bypass + absorbed.remainingRawDamage, 5.0, 1e-8);
    POE_CHECK_NEAR(absorbed.newEnergyShield, 5.0, 1e-8);

    state.allocatedNodes = { 33570 };
    const auto soullessForm = PassiveStatParser::AggregateTree(tree, state);
    POE_CHECK(!soullessForm.noInherentManaRegen);
    POE_CHECK_NEAR(soullessForm.energyShieldBypassPct, 0.0, 1e-8);

    state.allocatedNodes = { 14265 };
    const auto benign = PassiveStatParser::AggregateTree(tree, state);
    POE_CHECK(benign.incFireDamagePct == 20.0);
}

POE_TEST("PoE2 cost efficiency preserves its resource and skill selectors")
{
    PassiveStatTotals stats;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("15% increased Cost Efficiency of Attacks", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("4% increased Cost Efficiency", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("7% increased Mana Cost Efficiency", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("8% increased Life Cost Efficiency", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("9% reduced Mana Cost Efficiency of Attacks", stats));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("10% increased Mana Cost Efficiency of Spells", stats));
    POE_CHECK(stats.attackCostEfficiencyPct == 15.0);
    POE_CHECK(stats.costEfficiencyPct == 4.0);
    POE_CHECK(stats.manaCostEfficiencyPct == 7.0);
    POE_CHECK(stats.lifeCostEfficiencyPct == 8.0);
    POE_CHECK(stats.manaAttackCostEfficiencyPct == -9.0);
    POE_CHECK(stats.manaSpellCostEfficiencyPct == 10.0);
}

POE_TEST("Generation 0 keeps the legacy parser results across all node and mastery lines")
{
    const auto report = BuildReport(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen0/tree.json");
    // FNV-1a over 4,339 stat occurrences using the unchanged generation-zero grammar.
    std::uint64_t digest = 14695981039346656037ULL;
    for (const unsigned char byte : report) {
        digest ^= byte;
        digest *= 1099511628211ULL;
    }
    POE_CHECK(digest == 0xd782be41cf7d5d57ULL);
}

POE_TEST("Passive parser accepts the correct generation, spelling and units")
{
    struct Case
    {
        std::string_view line;
        bool generation0;
        bool generation1;
    };
    constexpr Case cases[]{
        { " +5 to Strength  ", true, true },
        { "+5% to Strength", false, false },
        { "12% reduced maximum Mana", true, true },
        { "+2% to maximum Chance to Block Spell Damage", true, true },
        { "Attacks have 15% chance to cause Bleeding", true, true },
        { "Attacks have 15 chance to cause Bleeding", false, false },
        { "10% increased Damage while holding a Shield", false, true },
        { "10% increased Critical Hit Chance", false, true },
        { "30% more Spell Damage when on Low Life", true, false },
        { "25% more Spell Damage when on Low Life", false, false },
        { "Grants 1 Passive Skill Point", false, false },
        { "+3.5%chance to Ignite", true, true },
    };
    for (const auto& [line, generation0, generation1] : cases) {
        PassiveStatTotals legacy;
        PassiveStatTotals current;
        POE_CHECK(PassiveStatParser::ParseLine(line, legacy) == generation0);
        POE_CHECK(PassiveStatParser::ParsePoe2Line(line, current) == generation1);
    }
}
