#include "test_harness.h"

#include "core/AilmentSystem.h"
#include "core/DamageConversion.h"
#include "core/NativeBinding.h"
#include "core/BowGemStats.h"
#include "core/SandDisk.h"
#include "core/BladePillar.h"
#include "core/BloodLoss.h"
#include "core/RunicWard.h"
#include "core/ChayulaFlames.h"
#include <set>
#include "core/GemHelp.h"
#include "core/HeraldCore.h"
#include "core/MetaBuffCore.h"
#include "core/PassiveTree.h"
#include "core/PassiveBatch.h"
#include "core/SaveRecordFormat.h"
#include "runtime/ChoiceTrialChecks.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <ranges>
#include <stdexcept>
#include <unordered_map>

namespace
{
    using namespace SkyrimPoE::Core;
    using namespace SkyrimPoE::Core::SaveRecord;
    using json = nlohmann::json;
    using Choices = std::unordered_map<std::uint32_t, std::uint32_t>;
    using Tree = PassiveTree;
    const SaveGeneration kPreview{ "poe2", 1, "1.0-preview", "1234567890abcdef", "0.1.0" };
    const SaveGeneration kOld{ "poe2", 1, "0.5", "1234567890abcdef", "0.1.0" };

    json Fixture()
    {
        return json::parse(R"({
            "meta":{"contentGeneration":1,"gameVersion":"1.0-preview"},
            "classes":[
                {"id":1,"contentId":"cls.Other","startNodeId":2,"startNeighbors":[30]},
                {"id":0,"contentId":"cls.Start","startNodeId":1,"startNeighbors":[11],"ascendancies":[
                    {"id":"asc.Branch","startNodeId":3},{"id":"asc.Other","startNodeId":4}]}],
            "nodes":[
                {"id":1,"k":5},{"id":2,"k":5},{"id":3,"k":6,"asc":"asc.Branch","adj":[12183]},
                {"id":4,"k":6,"asc":"asc.Other","adj":[]},
                {"id":12183,"k":0,"asc":"asc.Branch","grantPts":1,"adj":[3,16433]},
                {"id":16433,"k":1,"asc":"asc.Branch","name":"A","adj":[12183,635],"stats":["parent"],
                    "choiceEffects":[{"effectId":12795,"grantStartClass":"cls.Other","grantPts":4,"stats":[]},
                                     {"effectId":57253,"name":"B","grantPts":4}]},
                {"id":635,"k":1,"asc":"asc.Branch","adj":[16433,9,10],
                    "choiceEffects":[{"effectId":20051},{"effectId":20052}]},
                {"id":9,"k":1,"asc":"asc.Branch","adj":[635],
                    "requiresChoice":[{"nodeId":635,"effectId":20051}]},
                {"id":10,"k":0,"asc":"asc.Branch","adj":[635],"choiceHintFor":635},
                {"id":11,"k":0,"adj":[12]},{"id":12,"k":0,"adj":[11]},
                {"id":30,"k":0,"adj":[31]},{"id":31,"k":0,"adj":[30]}]
        })");
    }

    PassiveTreeData Load(const json& input)
    {
        PassiveTreeData tree;
        std::string error;
        if (!tree.LoadFromJsonString(input.dump(), &error)) throw std::runtime_error(error);
        POE_CHECK(tree.UsesChoiceRules());
        return tree;
    }

    PassiveTreeState Start(const PassiveTreeData& tree, std::string_view asc = "asc.Branch")
    {
        PassiveTreeState state;
        const auto* def = tree.FindAscendancy(asc);
        POE_CHECK(def);
        state.ascendancyMilestonesBitmask = 15;
        POE_CHECK(Tree::SelectClass(tree, state, def->classId).ok);
        POE_CHECK(Tree::SelectAscendancy(tree, state, asc, {}).ok);
        return state;
    }

    SaveRecordBatch Encode(const PassiveTreeState& state, const SaveGeneration& pack = kPreview, std::uint32_t level = 100)
    {
        Snapshot snap;
        snap.state.exileLevel = level;
        snap.state.tree = state;
        snap.gen1Equipment.gear.treeGeneration = 1;
        SaveRecordBatch batch;
        POE_CHECK(WriteSnapshot(snap, pack, [&](RawSaveRecord&& rec) {
            batch.records.push_back(std::move(rec));
            return true;
        }));
        return batch;
    }

    RawSaveRecord& Record(SaveRecordBatch& batch)
    {
        auto it = std::ranges::find(batch.records, kRecordTree, &RawSaveRecord::type);
        POE_CHECK(it != batch.records.end());
        return *it;
    }

    void RoundTrip(const PassiveTreeData& data, const PassiveTreeState& state, std::uint32_t level = 100)
    {
        auto batch = Encode(state, kPreview, level);
        POE_CHECK(Record(batch).version == kTreeChoiceVersion);
        POE_CHECK(DecideSave(batch, false, kPreview, 1).disposition == SaveDisposition::Normal);
        POE_CHECK(DecideSave(batch, false, kOld, 1).disposition == SaveDisposition::Preserve);
        auto newer = kPreview;
        newer.buildId = "abcdabcdabcdabcd";
        POE_CHECK(DecideSave(batch, false, newer, 1).disposition == SaveDisposition::Normal);
        PassiveTreeState out;
        POE_CHECK(ReadTreeRecord(Record(batch), out));
        POE_CHECK(ReadGrantedSkillRecord(batch, out));
        POE_CHECK(out.enabledGrantedSkills == state.enabledGrantedSkills);
        POE_CHECK(std::ranges::count(batch.records, kRecordGrantedSkills, &RawSaveRecord::type) ==
            (state.enabledGrantedSkills.empty() ? 0 : 1));
        POE_CHECK(Tree::ValidateLoadedTree(data, out, level, {}, 0));
        POE_CHECK(out == state);
        POE_CHECK(out.classContentId == state.classContentId && out.classId == state.classId);
        POE_CHECK(out.ascendancyId == state.ascendancyId && out.allocatedNodes == state.allocatedNodes);
        POE_CHECK(out.choiceSelections == state.choiceSelections && out.attributeSelections == state.attributeSelections);
        auto again = Encode(out, kPreview, level);
        POE_CHECK(Record(again).bytes == Record(batch).bytes);
    }

    const Choices kBoth{ { 16433, 12795 }, { 635, 20051 } };
    const std::vector<std::uint32_t> kPath{ 12183, 16433, 635, 9 };
}

POE_TEST("Choice tree: strict IDs, references, dependency order and inherited fields")
{
    auto data = Load(Fixture());
    const auto* n = data.FindNode(16433);
    POE_CHECK(n && n->choiceEffects.size() == 2);
    const auto& a = n->choiceEffects.front();
    const auto& b = n->choiceEffects.back();
    POE_CHECK(a.grantsClassStart == 1 && a.name == "A" && a.stats.empty());
    POE_CHECK(!b.grantsClassStart && b.name == "B" && b.stats == n->stats);
    const auto reject = [&](auto mutate) {
        auto input = Fixture();
        mutate(input["nodes"]);
        std::string error;
        POE_CHECK(!data.LoadFromJsonString(input.dump(), &error));
        POE_CHECK(!error.empty());
        POE_CHECK(data.FindNode(16433) == n);
    };
    reject([](json& r) { r[5]["choiceEffects"][0]["grantStartClass"] = "cls.Absent"; });
    reject([](json& r) { r[5]["choiceEffects"][0]["grantPts"] = -1; });
    reject([](json& r) { r[5]["choiceEffects"][1]["effectId"] = 12795; });
    reject([](json& r) { r[5]["choiceEffects"][1]["effectId"] = 20051; });
    reject([](json& r) { r[5]["choiceEffects"][1]["effectId"] = 635; });
    reject([](json& r) { r[5]["choiceEffects"][1]["effectId"] = 4294967297ull; });
    reject([](json& r) { r[5]["choiceEffects"].erase(1); });
    reject([](json& r) { r[6]["unlock"] = { 9 }; });
    reject([](json& r) { r[7]["requiresChoice"][0]["nodeId"] = 999; });
    reject([](json& r) { r[7]["requiresChoice"][0]["effectId"] = 12795; });
    reject([](json& r) { r[7]["requiresChoice"].push_back({ { "nodeId", 635 }, { "effectId", 20052 } }); });
    reject([](json& r) { r[7]["asc"] = "asc.Other"; });
    reject([](json& r) { r[8]["choiceHintFor"] = 11; });
    reject([](json& r) { r[8]["choiceHintFor"] = 0; });
    reject([](json& r) { r[8]["id"] = 9; });
    reject([](json& r) { r[4]["grantPts"] = 256; });
    reject([](json& r) { r[4]["grantStart"] = 257; });
    reject([](json& r) { r[4]["adj"] = { 4294967299ull, 16433 }; });
    reject([](json& r) { r[4]["adj"] = { 3, 16433, 16433 }; });
    reject([](json& r) { r[4]["adj"] = { 3 }; });
    reject([](json& r) { r[4]["adj"] = { 3, 16433, 33 }; });
    reject([](json& r) { r[5]["unlock"] = { 4294979479ull }; });
    reject([](json& r) { r[9]["mcParent"] = 11; });
    for (const auto& field : { "startNodeId", "startNeighbors", "ascendancies" }) {
        auto input = Fixture();
        auto& cls = input["classes"][1];
        if (field == std::string_view("startNodeId")) cls[field] = 4294967297ull;
        else if (field == std::string_view("startNeighbors")) cls[field] = { 3 };
        else cls[field][0]["startNodeId"] = 4;
        POE_CHECK(!data.LoadFromJsonString(input.dump()) && data.FindNode(16433) == n);
    }
    auto old = Fixture();
    old["meta"]["gameVersion"] = "0.5";
    POE_CHECK(!data.LoadFromJsonString(old.dump()));
}

POE_TEST("Choice tree: two independent sources share a skill through reload until the last refund")
{
    // The 1.0 Shadow alternatives share an effect but are mutually exclusive. Give the same
    // skill to two reachable parents to exercise ownership without relying on those IDs.
    auto input = Fixture();
    const auto grant = json::parse(R"({"id":"Shared","name":"Sharing","activation":"builtIn","gem":"gem.Shared",
        "requirements":[0,0,0],"active":"shared","statSets":["shared_set"],"additional":[]})");
    input["nodes"][5]["choiceEffects"][0]["grantSkill"] = grant;
    input["nodes"][6]["choiceEffects"][0]["grantSkill"] = grant;
    auto& data = input["choiceSkillData"];
    data = json::parse(R"({"levelRequirements":[],"socketCounts":[],
        "effects":{"Shared":{"active":"shared","isSupport":false,"castTime":0,"costTypes":[],
            "statSets":["shared_set"],"levels":[]}},
        "statSets":{"shared_set":{"constants":{},"implicit":[],"levels":[]}}})");
    for (unsigned i = 1; i <= 40; ++i) {
        if (i <= 20) {
            data["levelRequirements"].push_back((i - 1) * 4);
            data["socketCounts"].push_back(i < 6 ? 2 : 3);
        }
        data["effects"]["Shared"]["levels"].push_back({
            { "level", i }, { "costMultiplier", 100 }, { "reservationMultiplier", 100 },
            { "cooldown", 0 }, { "storedUses", 0 }, { "reservation", 0 }, { "costAmounts", json::array() } });
        data["statSets"]["shared_set"]["levels"].push_back({
            { "level", i }, { "baseMultiplier", 0 }, { "spellCritChance", 0 }, { "attackCritChance", 0 },
            { "additionalStats", { { "local", i } } }, { "floatStatIds", json::array() },
            { "floatStats", json::object() }, { "baseResolvedValues", json::array() } });
    }
    const auto tree = Load(input);
    auto state = Start(tree);
    POE_CHECK(Tree::AllocatePath(tree, state, { 12183, 16433, 635 }, 100, {}, 0, {}, kBoth).ok);
    const auto check = [&](std::size_t sources) {
        auto batch = Encode(state);
        PassiveTreeState copy;
        POE_CHECK(ReadTreeRecord(Record(batch), copy) && ReadGrantedSkillRecord(batch, copy));
        POE_CHECK(Tree::ValidateLoadedTree(tree, copy, 100, {}, 0));
        for (const auto level : { 1u, 19u, 20u, 76u, 100u }) {
            const auto plans = BuildGrantedSkills(tree, copy, level);
            POE_CHECK(plans.size() == (sources ? 1u : 0u));
            if (!sources) continue;
            const auto& plan = plans.front();
            POE_CHECK(plan.id == "Shared" && plan.sources.size() == sources && !plan.enabled && !plan.Ready());
            POE_CHECK(plan.level == std::min(20u, 1 + level / 4) && plan.sockets == (level < 20 ? 2 : 3));
            POE_CHECK(plan.statSets.front().Stat("local") == plan.level);
            for (const auto& src : plan.sources) POE_CHECK(copy.choiceSelections.at(src.nodeId) == src.effectId);
        }
    };
    check(2);
    POE_CHECK(Tree::RefundNode(tree, state, 635, 100, {}).ok);
    check(1);
    POE_CHECK(Tree::RefundNode(tree, state, 16433, 100, {}).ok);
    check(0);
    auto mismatch = input;
    mismatch["nodes"][6]["choiceEffects"][0]["grantSkill"]["activation"] = "persistent";
    PassiveTreeData invalid;
    POE_CHECK(!invalid.LoadFromJsonString(mismatch.dump()));
    data["statSets"]["shared_set"]["levels"].erase(20);
    POE_CHECK(!invalid.LoadFromJsonString(input.dump()));
}

POE_TEST("Choice tree: a double path commits once, all failed attempts leave no residue")
{
    const auto tree = Load(Fixture());
    auto state = Start(tree);
    const auto reject = [&](const Choices& choices, const Choices& attributes = {}) {
        POE_CHECK(!Tree::AllocatePath(tree, state, kPath, 1, {}, 0, attributes, choices).ok);
        POE_CHECK(state.allocatedNodes.empty() && state.choiceSelections.empty() && state.attributeSelections.empty());
    };
    reject({});
    reject({ { 16433, 12795 } });
    reject({ { 16433, 12795 }, { 635, 20052 } });
    reject({ { 16433, 20051 }, { 635, 12795 } });
    reject({ { 16433, 12795 }, { 635, 20051 }, { 9, 123 } });
    reject(kBoth, { { 635, 20051 } });
    reject({}, kBoth);
    state.ascendancyMilestonesBitmask = 1;
    reject(kBoth);
    state.ascendancyMilestonesBitmask = 15;
    POE_CHECK(Tree::AllocatePath(tree, state, kPath, 1, {}, 0, {}, kBoth).ok);
    POE_CHECK(Tree::ComputeGrantedPassivePoints(tree, state) == 5);
    POE_CHECK(Tree::ComputeSpentAscendancyPoints(tree, state) == 4);
    POE_CHECK(!Tree::AllocatePath(tree, state, { 10 }, 1, {}).ok);
    POE_CHECK(!Tree::AllocatePath(tree, state, { 635 }, 1, {}, 0, {}, { { 635, 20052 } }).ok);
    POE_CHECK(!Tree::ClearAscendancy(tree, state).ok);
    POE_CHECK(!Tree::SelectAscendancy(tree, state, "asc.Other", {}).ok);
    POE_CHECK(state.choiceSelections == kBoth);
    POE_CHECK(Tree::RefundDependents(tree, state, 635) == std::vector<std::uint32_t>{ 9 });
    POE_CHECK(!Tree::RefundNode(tree, state, 635, 1, {}).ok);
    POE_CHECK(Tree::RefundNode(tree, state, 9, 1, {}).ok);
    Config cfg;
    cfg.freePassiveRefund = false;
    POE_CHECK(!Tree::RefundNode(tree, state, 635, 1, cfg, 4).ok);
    POE_CHECK(state.choiceSelections == kBoth);
    POE_CHECK(Tree::RefundNode(tree, state, 635, 1, cfg, 5).regretOrbsConsumed == 5);
    POE_CHECK(!state.choiceSelections.contains(635));
    POE_CHECK(Tree::AllocatePath(tree, state, { 635 }, 1, cfg, 0, {}, { { 635, 20052 } }).ok);
    POE_CHECK(Tree::ComputeShortestPath(tree, state, 9).empty());
    POE_CHECK(Tree::AllocatePath(tree, state, { 30, 31 }, 1, cfg).ok);
    POE_CHECK(!Tree::RefundAll(tree, state, true, 1, cfg, 100).ok);
    // Three paid ascendancy nodes remain. Only the two normal nodes get the early waiver.
    auto later = state;
    POE_CHECK(Tree::GetRefundAllCost(tree, later, false, 11, cfg) == 17);
    POE_CHECK(Tree::RefundAll(tree, later, false, 11, cfg, 17).regretOrbsConsumed == 17);
    POE_CHECK(Tree::GetRefundAllCost(tree, state, false, 1, cfg) == 15);
    POE_CHECK(!Tree::RefundAll(tree, state, false, 1, cfg, 14).ok);
    POE_CHECK(Tree::RefundAll(tree, state, false, 1, cfg, 15).regretOrbsConsumed == 15);
    POE_CHECK(state.choiceSelections.empty() && state.allocatedNodes.empty());
    POE_CHECK(Tree::ClearAscendancy(tree, state).ok);
    POE_CHECK(Tree::SelectClass(tree, state, "cls.Other").ok);
}

POE_TEST("Choice refund lists only the nodes whose last class-start path is lost")
{
    auto fixture = Fixture();
    fixture["nodes"][10]["adj"].push_back(31);
    fixture["nodes"][12]["adj"].push_back(12);
    const auto tree = Load(fixture);
    auto state = Start(tree);
    POE_CHECK(Tree::AllocatePath(tree, state, { 12183, 16433 }, 100, {}, 0, {}, { { 16433, 12795 } }).ok);
    POE_CHECK(Tree::AllocatePath(tree, state, { 30, 31, 11 }, 100, {}).ok);
    const std::vector<std::uint32_t> lost{ 30, 31 };
    POE_CHECK(Tree::RefundDependents(tree, state, 16433) == lost);
    POE_CHECK(!Tree::RefundNode(tree, state, 16433, 100, {}).ok);
    POE_CHECK(Tree::AllocatePath(tree, state, { 12 }, 100, {}).ok);
    POE_CHECK(Tree::RefundDependents(tree, state, 16433).empty());
    POE_CHECK(Tree::RefundNode(tree, state, 16433, 100, {}).ok);
    POE_CHECK(state.IsAllocated(30) && state.IsAllocated(31) && state.choiceSelections.empty());
}

POE_TEST("Choice tree: signed 3, 4 and 5 point boundaries, including the minus four load case")
{
    const auto tree = Load(Fixture());
    for (std::int32_t balance = 3; balance <= 5; ++balance) {
        auto state = Start(tree);
        state.ascendancyMilestonesBitmask = 0;
        Config cfg;
        cfg.bonusAscendancyPoints = 2;
        POE_CHECK(Tree::AllocatePath(tree, state, { 12183, 16433 }, 1, cfg, 0, {}, { { 16433, 12795 } }).ok);
        if (balance < 5) POE_CHECK(Tree::AllocatePath(tree, state, { 11 }, 1, cfg).ok);
        if (balance < 4) POE_CHECK(Tree::AllocatePath(tree, state, { 12 }, 1, cfg).ok);
        POE_CHECK(Tree::ComputeAvailableNormalPoints(tree, state, 1, cfg) == balance);
        auto single = state, all = state;
        POE_CHECK(Tree::RefundNode(tree, single, 16433, 1, cfg).ok == (balance >= 4));
        POE_CHECK(Tree::RefundAll(tree, all, true, 1, cfg).ok == (balance >= 5));
        POE_CHECK(single.choiceSelections.empty() == (balance >= 4));
        POE_CHECK(all.choiceSelections.empty() == (balance >= 5));
        if (balance == 3) {
            auto bad = Fixture();
            for (int i = 13; i <= 15; ++i) {
                bad["nodes"][10]["adj"].push_back(i);
                bad["nodes"].push_back({ { "id", i }, { "k", 0 }, { "adj", {12} } });
            }
            const auto expanded = Load(bad);
            POE_CHECK(Tree::AllocatePath(expanded, state, { 13, 14, 15 }, 1, cfg).ok);
            state.choiceSelections.clear();
            std::erase(state.allocatedNodes, 16433u);
            POE_CHECK(Tree::ComputeAvailableNormalPoints(expanded, state, 1, cfg) == -4);
            auto original = state;
            POE_CHECK(!Tree::ValidateLoadedTree(expanded, state, 1, cfg, 0));
            POE_CHECK(original.allocatedNodes == state.allocatedNodes && state.choiceSelections.empty());
        }
    }
}

POE_TEST("Choice tree: a build that drops a saved choice refunds everything but the class and the milestones")
{
    const auto tree = Load(Fixture());
    auto state = Start(tree);
    POE_CHECK(Tree::AllocatePath(tree, state, kPath, 100, {}, 0, {}, kBoth).ok);

    auto changed = Fixture();
    changed["nodes"][6]["choiceEffects"][0]["effectId"] = 20053;
    changed["nodes"][7]["requiresChoice"][0]["effectId"] = 20053;
    changed["classes"][0]["id"] = 0;
    changed["classes"][1]["id"] = 1;
    const auto next = Load(changed);
    auto loaded = state;
    POE_CHECK(!Tree::ValidateLoadedTree(next, loaded, 100, {}, 0) && loaded == state);
    POE_CHECK(Tree::ResetLoadedTree(next, loaded) && Tree::ValidateLoadedTree(next, loaded, 100, {}, 0));
    PassiveTreeState fresh;
    fresh.ascendancyMilestonesBitmask = state.ascendancyMilestonesBitmask;
    POE_CHECK(Tree::SelectClass(next, fresh, 1).ok);
    POE_CHECK(loaded == fresh && loaded.classContentId == "cls.Start");
    POE_CHECK(Tree::ComputeAvailableNormalPoints(next, loaded, 100, {}) ==
        Tree::ComputeAvailableNormalPoints(next, fresh, 100, {}));
    POE_CHECK(Tree::SelectAscendancy(next, loaded, "asc.Branch", {}).ok);

    // The class is the one thing a refund cannot restore, so the original record must survive.
    auto missing = Fixture();
    missing["classes"][1]["contentId"] = "cls.Renamed";
    loaded = state;
    POE_CHECK(!Tree::ResetLoadedTree(Load(missing), loaded) && loaded == state);
    PassiveTreeState none;
    none.generation = 1;
    POE_CHECK(!Tree::ResetLoadedTree(next, none));
}

POE_TEST("TREE v3: deterministic round trips, wrong baseline, structural and semantic corruption")
{
    const auto tree = Load(Fixture());
    auto state = Start(tree);
    RoundTrip(tree, state);
    auto legacy = Encode(state, kOld);
    POE_CHECK(Record(legacy).version == kTreeVersion);
    POE_CHECK(DecideSave(legacy, false, kPreview, 1).disposition == SaveDisposition::Preserve);
    POE_CHECK(Tree::AllocatePath(tree, state, kPath, 100, {}, 0, {}, kBoth).ok);
    RoundTrip(tree, state);
    auto batch = Encode(state);
    const auto original = Record(batch);
    const auto reject = [&](auto mutate) {
        auto copy = batch;
        mutate(Record(copy));
        PassiveTreeState out;
        out.bossKillCount = 321;
        POE_CHECK(!ReadTreeRecord(Record(copy), out));
        POE_CHECK(out.bossKillCount == 321);
        POE_CHECK(DecideSave(copy, false, kPreview, 1).disposition == SaveDisposition::Preserve);
    };
    for (std::size_t n = 0; n < original.bytes.size(); ++n) reject([n](auto& r) { r.bytes.resize(n); });
    reject([](auto& r) { r.bytes.push_back(0); });
    reject([](auto& r) { r.version = kTreeVersion; });
    reject([](auto& r) { r.bytes[4] = 0; });
    reject([](auto& r) { r.bytes[0] = 0; });
    reject([](auto& r) { r.bytes[r.bytes.size() - 24] = 16; });
    reject([](auto& r) { std::fill_n(r.bytes.end() - 20, 4, 255); });
    reject([](auto& r) { std::copy_n(r.bytes.end() - 16, 8, r.bytes.end() - 8); });
    reject([](auto& r) { std::swap_ranges(r.bytes.end() - 16, r.bytes.end() - 8, r.bytes.end() - 8); });
    reject([](auto& r) { std::fill_n(r.bytes.end() - 4, 4, 0); });
    const auto invalid = [&](auto mutate) {
        auto bad = state;
        mutate(bad);
        const auto before = bad;
        POE_CHECK(!Tree::ValidateLoadedTree(tree, bad, 100, {}, 0));
        POE_CHECK(bad.allocatedNodes == before.allocatedNodes && bad.choiceSelections == before.choiceSelections);
    };
    invalid([](auto& tr) { tr.choiceSelections.erase(635); });
    invalid([](auto& tr) { tr.choiceSelections[635] = 20052; });
    invalid([](auto& tr) { tr.choiceSelections[635] = 123456; });
    invalid([](auto& tr) { tr.ascendancyId = "asc.Other"; });
    invalid([](auto& tr) { tr.classContentId = "cls.Other"; });
    invalid([](auto& tr) { tr.allocatedNodes.push_back(99999); });
    invalid([](auto& tr) { tr.attributeSelections[635] = 20051; });
    invalid([](auto& tr) { tr.ascendancyMilestonesBitmask = 1; });
    invalid([](auto& tr) { tr.choiceSelections[11] = 20052; });
    Snapshot snap;
    snap.state.tree = state;
    std::size_t written = 0;
    const auto sink = [&](RawSaveRecord&&) { ++written; return true; };
    POE_CHECK(!WriteSnapshot(snap, kOld, sink));
    snap.state.tree.choiceSelections[11] = 20052;
    POE_CHECK(!WriteSnapshot(snap, kPreview, sink));
    POE_CHECK(written == 0);
}

namespace
{
    Choices Pick(const PassiveTreeData& tree, const std::vector<std::uint32_t>& path, bool attributes)
    {
        Choices out;
        for (const auto id : path) {
            const auto* n = tree.FindNode(id);
            if (attributes && !n->attrOptions.empty()) out[id] = n->attrOptions.front().id;
            if (!attributes && !n->choiceEffects.empty()) out[id] = n->choiceEffects.front().effectId;
        }
        return out;
    }
}

namespace
{
    const DataPack& Gems()
    {
        static const auto pack = [] {
            DataPack data;
            POE_CHECK(data.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
            return data;
        }();
        return pack;
    }
}

POE_TEST("1.0 passive effects keep bow, poison, break and slam conditions separate")
{
    PassiveStatTotals legacy, lines;
    lines.choiceRules = true;
    for (const auto line : {
             "Bow Attacks have +8% Surpassing chance to fire an additional Projectile",
             "Poisons you inflict deal Damage 5% faster",
             "Critical Hits Break 25% increased Armour",
             "5% increased Spirit Reservation Efficiency of Skills",
             "Gain 25% of Cold Damage as Extra Fire Damage against Frozen targets",
             "5% Surpassing chance for Slam Skills you use yourself to cause an Aftershock",
             "5% Surpassing chance for Slam Skills to cause an Aftershock",
             "8% Surpassing chance for Mace Slam Skills you use yourself to cause an Aftershock",
             "15% increased Spell Damage while wielding a Martial Weapon",
             "1% increased Attack Speed per 20 Dexterity, up to a maximum of 12%" }) {
        POE_CHECK(!PassiveStatParser::ParsePoe2Line(line, legacy));
        POE_CHECK(PassiveStatParser::ParsePoe2Line(line, lines));
    }
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("1% increased Attack Speed per 20 Dexterity, up to a maximum of 20%", lines));
    PassiveStatTotals p;
    p.Merge(lines);
    POE_CHECK(p.choiceRules && p.bowExtraArrowChancePct == 8 && !p.additionalProjectileChancePct);
    POE_CHECK(p.spiritReservationEfficiencyPct == 5 && p.extraDamage.coldAsFireAgainstFrozenPct == 25);
    POE_CHECK(p.martialWeaponSpellDamageIncPct == 15 && !p.meleeWeaponSpellDamageIncPct);
    POE_CHECK(p.attackSpeedPer20DexUpTo12Pct == 1 && !p.incAttackSpeedPct);
    POE_CHECK(p.armourBreakHitPct == 0 && p.ArmourBreakIncrease(false, true) == 25);
    p.armourBreakIncPct = 10;
    p.armourBreakAgainstAilmentsIncPct = 20;
    POE_CHECK(p.ArmourBreakIncrease(false, false) == 10 && p.ArmourBreakIncrease(true, false) == 30);
    POE_CHECK(p.ArmourBreakIncrease(false, true) == 35 && p.ArmourBreakIncrease(true, true) == 55);
    POE_CHECK(p.aftershockChancePct == 10 && p.maceAftershockChancePct == 8);
    POE_CHECK(SlamAftershockCount(p, false, 25, 35) == 0);
    POE_CHECK(SlamAftershockCount(p, true, 25, 35) == 1);
    POE_CHECK(SlamAftershockCount(p, true, 25, 43) == 0);
    p.empoweredSlamAftershockChancePct = 25;
    POE_CHECK(SlamAftershockCount(p, true, 25, 43, false) == 0);
    POE_CHECK(SlamAftershockCount(p, true, 25, 67.99, true) == 1);
    POE_CHECK(SlamAftershockCount(p, true, 25, 68, true) == 0);
    POE_CHECK(SlamAftershockCount(p, true, 90, 32.99, true) == 2);
    p.empoweredSlamAftershockChancePct = 0;
    p.aftershockChancePct = 75;
    POE_CHECK(SlamAftershockCount(p, false, 25, 0) == 1);
    POE_CHECK(SlamAftershockCount(p, true, 25, 7.99) == 2);
    POE_CHECK(SlamAftershockCount(p, true, 25, 8) == 1);
    p.aftershockChancePct = 215;
    POE_CHECK(SlamAftershockCount(p, false, 0, 14.99) == 3);
    POE_CHECK(SlamAftershockCount(p, false, 0, 15) == 2);

    const auto& poison = p.ailments[static_cast<std::size_t>(AilmentKind::Poison)];
    POE_CHECK(!p.poisonChancePct && !poison.chanceIncPct && poison.damageFasterPct == 5);
    POE_CHECK(!p.ailments[static_cast<std::size_t>(AilmentKind::Ignite)].damageFasterPct);
    AilmentSystem ailments;
    POE_CHECK(ailments.ApplyPoisonWithoutHitAt(1, 100, 2.1, {}, 0, 0, false));
    POE_CHECK(ailments.ApplyPoisonWithoutHitAt(2, 100, 2.1, poison, 0, 0, false));
    const auto base = ailments.TickActorAt(1, 1, false).chaosPoeDamage;
    const auto fast = ailments.TickActorAt(2, 1, false).chaosPoeDamage;
    POE_CHECK(base > 0);
    POE_CHECK_NEAR(fast, base * 1.05, 1e-9);
    POE_CHECK_NEAR(fast + ailments.TickActorAt(2, 2, false).chaosPoeDamage,
        base + ailments.TickActorAt(1, 3, false).chaosPoeDamage, 1e-9);
    POE_CHECK(!ailments.GetState(2));
}

POE_TEST("1.0 Spirit efficiency combines with support and gem costs before rounding and automatic shutdown")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.enforceGemReadiness = false;
    input.passives.poe2 = input.passives.choiceRules = true;
    input.passives.heraldReservationEfficiencyPct = 20;
    input.passives.metaReservationEfficiencyPct = 10;
    input.slots[0] = { .slotIndex = 0, .occupied = true,
        .gem = { .instanceId = 1, .gemId = "gem.HeraldOfIce", .level = 1, .socketCount = 2,
            .socketedGems = { { .instanceId = 2, .gemId = "sup.DeadlyHerald", .level = 1 } } } };
    input.slots[1] = { .slotIndex = 1, .occupied = true,
        .gem = { .instanceId = 3, .gemId = "gem.CastOnCriticalStrike", .level = 1, .socketCount = 2 } };
    input.slots[2] = { .slotIndex = 2, .occupied = true,
        .gem = { .instanceId = 4, .gemId = "gem.IronWard", .level = 1, .socketCount = 2 } };
    input.activeAuraMask = 7;
    Config config;
    config.enforceGemRequirements = false;
    config.spiritBase = 156;
    StatEngine engine;
    const auto check = [&](bool fits) {
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(Gems(), config));
        const auto snap = engine.GetSnapshot();
        const auto preview = engine.PreviewSpiritToggle(2, 7, Gems(), config);
        POE_CHECK(preview.canReserve && preview.RequestFitsSpirit() == fits);
        POE_CHECK(preview.requestedSpirit == snap->requestedSpirit && preview.reservedSpirit == snap->reservedSpirit);
        POE_CHECK(snap->slotStats[0].spiritCost == (fits ? 40u : 42u));
        POE_CHECK(snap->slotStats[1].spiritCost == (fits ? 87u : 91u));
        POE_CHECK(snap->slotStats[2].spiritCost == (fits ? 29u : 30u));
        POE_CHECK(snap->requestedSpirit == (fits ? 156u : 163u));
        POE_CHECK(snap->reservedSpirit == (fits ? 156u : 133u));
        POE_CHECK(snap->effectiveActiveAuraMask == (fits ? 7 : 3));
    };
    check(false);
    POE_CHECK(PassiveStatParser::ParsePoe2Line("5% increased Spirit Reservation Efficiency of Skills", input.passives));
    check(true);
    input.passives.spiritReservationEfficiencyPct = 0;
    check(false);
}

POE_TEST("1.0 extra Fire from Cold requires a frozen target and keeps the original Cold damage")
{
    StatSnapshot stats;
    stats.passiveAilments.choiceRules = true;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Gain 25% of Cold Damage as Extra Fire Damage against Frozen targets",
        stats.passiveAilments));
    constexpr auto cold = static_cast<std::size_t>(DamageType::Cold);
    constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
    DamagePacket hit;
    hit.byType[cold] = {40, 80};
    TargetAilmentHitDamage target;
    ApplyNativeHitBonuses(hit, stats, {}, false, false, target);
    ActorAilmentState enemy;
    enemy.chillRemaining = 1;
    DamagePacket ailments;
    auto chilled = hit;
    (void)ResolveTargetAilmentHit(chilled, target, &enemy, ailments, {});
    POE_CHECK(chilled.byType[fire].Average() == 0 && chilled.byType[cold].Average() == 60);
    enemy.poise[static_cast<std::size_t>(PoiseKind::Freeze)].activeRemaining = 1;
    POE_CHECK(ResolveTargetAilmentHit(hit, target, &enemy, ailments, {}));
    POE_CHECK(hit.byType[fire].Average() == 15 && hit.byType[cold].Average() == 60);
    POE_CHECK(ailments.byType[fire].Average() == 15);
}

POE_TEST("1.0 two-handed melee area follows active equipment and scales area before radius")
{
    constexpr auto line = "6% increased Area of Effect while wielding a Two Handed Melee Weapon";
    Layer1Input input;
    input.gemGeneration = 1;
    input.enforceGemReadiness = false;
    input.exileLevel = 90;
    auto& p = input.passives;
    p.poe2 = true;
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(line, p));
    p.choiceRules = true;
    PassiveStatTotals one;
    one.poe2 = one.choiceRules = true;
    POE_CHECK(PassiveStatParser::ParsePoe2Line(line, one));
    p.Merge(one);
    POE_CHECK(p.twoHandMeleeAreaIncPct == 6 && p.incAreaOfEffectPct == 0);
    p.incAreaOfEffectPct = 10;
    p.spellAreaIncPct = 5;
    p.attackAreaIncPct = 20;
    p.aftershockAreaIncPct = 30;
    p.heraldAreaIncPct = 25;
    input.slots[0] = { .slotIndex = 0, .occupied = true,
        .gem = { .instanceId = 1, .gemId = "gem.IceNova", .level = 1, .socketCount = 2,
            .socketedGems = { { .instanceId = 2, .gemId = "sup.MagnifiedArea1", .level = 1 } } } };
    for (std::uint8_t i = 1; const auto* herald : { "gem.HeraldOfIce", "gem.HeraldOfThunder" }) {
        input.slots[i] = { .slotIndex = i, .occupied = true, .gem = { .instanceId = 10u + i, .gemId = herald, .level = 1 } };
        ++i;
    }
    constexpr auto slot = static_cast<std::size_t>(EquipSlot::MainHand);
    auto& main = input.equippedGear[slot];
    StatEngine engine;
    const auto rebuild = [&] {
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(Gems(), {}));
        return engine.GetSnapshot();
    };
    const auto bare = rebuild();
    const auto damage = bare->slotStats[0].baseHitDamage.TotalAverage();
    POE_CHECK(damage > 0 && bare->grantedSkills.empty());
    const auto check = [&](double bonus) {
        const auto snap = rebuild();
        const auto& nova = snap->slotStats[0];
        const auto* source = nova.FindDamageSource(1);
        POE_CHECK(source && source->baseRadiusPoe > 0);
        POE_CHECK_NEAR(nova.baseHitDamage.TotalAverage(), damage, 1e-8);
        POE_CHECK_NEAR(snap->passiveAilments.incAreaOfEffectPct, 10 + bonus, 1e-9);
        // 10% global, 5% spell, 35% Magnified Area I, plus the equipment condition.
        const double area = 1.50 + bonus / 100;
        POE_CHECK_NEAR(source->areaOfEffectMod, area, 1e-9);
        POE_CHECK_NEAR(source->radiusSkyrim, PobCalcRadius(source->baseRadiusPoe, area) * kPoe2ToSkyrimDistanceScale, 1e-9);
        POE_CHECK_NEAR(snap->GlobalAreaMultiplier(), 1.10 + bonus / 100, 1e-9);
        POE_CHECK_NEAR(snap->AttackAreaMultiplier(), 1.30 + bonus / 100, 1e-9);
        POE_CHECK_NEAR(snap->AttackAreaMultiplier(snap->passiveAilments.aftershockAreaIncPct), 1.60 + bonus / 100, 1e-9);
        for (const int herald : { 1, 2 }) POE_CHECK_NEAR(snap->slotStats[herald].areaOfEffectMod, 1.55 + bonus / 100, 1e-9);
        POE_CHECK_NEAR(HeraldRadius(snap.get(), 40, HeraldEffect::Ash), PassiveRadius(40, 35 + bonus, 1), 1e-9);
        POE_CHECK_NEAR(HeraldRadius(snap.get(), 40, HeraldEffect::Plague), PassiveRadius(40, 25, 1), 1e-9);
        return snap;
    };
    using enum SkyrimWeaponKind;
    main.occupied = main.isWeapon = main.isTwoHanded = true;
    input.mainWeaponTag = "TwoHandSword";
    input.mainHandPoeTypes = PoeWeaponTypes(TwoHandSword);
    const auto first = check(6);
    p.Merge(one);
    const auto both = check(12);
    // Base radius 32 with 50%, 56% and 62% increased area. Radius uses two floors.
    POE_CHECK_NEAR(bare->slotStats[0].FindDamageSource(1)->radiusSkyrim, 39 * kPoe2ToSkyrimDistanceScale, 1e-9);
    POE_CHECK_NEAR(first->slotStats[0].FindDamageSource(1)->radiusSkyrim, 39 * kPoe2ToSkyrimDistanceScale, 1e-9);
    POE_CHECK_NEAR(both->slotStats[0].FindDamageSource(1)->radiusSkyrim, 40 * kPoe2ToSkyrimDistanceScale, 1e-9);
    for (const bool hammer : {false, true}) {
        input.mainHandPoeTypes = PoeWeaponTypes(TwoHandAxe, hammer);
        check(12);
    }
    // Equipment changes may leave an old tag. The current hand takes precedence.
    for (auto kind : { Bow, Crossbow, Staff, OneHandSword, OneHandMace, HandToHand, NotAWeapon }) {
        input.mainHandPoeTypes = PoeWeaponTypes(kind);
        check(0);
    }
    input.mainHandPoeTypes.reset();
    for (auto tag : { "Bow", "Crossbow", "Staff", "Unknown", "OneHandSword", "Dagger" }) {
        input.mainWeaponTag = tag;
        check(0);
    }
    input.mainWeaponTag = "TwoHandMace";
    main.isTwoHanded = false;
    check(0);
    main.isTwoHanded = main.isCrafted = true;
    main.reqStr = 300;
    POE_CHECK(check(0)->gearSlotReqFailed[slot]);
    main.reqStr = 1;
    POE_CHECK(check(12)->gearSlotActive[slot]);
    main.occupied = false;
    check(0);
    main.occupied = true;
    main.isWeapon = false;
    check(0);
    main.isWeapon = true;
    p.choiceRules = false;
    const auto legacy = rebuild();
    POE_CHECK_NEAR(legacy->passiveAilments.incAreaOfEffectPct, 10, 1e-9);
    POE_CHECK_NEAR(legacy->GlobalAreaMultiplier(), 1, 1e-9);
    POE_CHECK_NEAR(legacy->AttackAreaMultiplier(30), 1.3, 1e-9);
    POE_CHECK_NEAR(HeraldRadius(legacy.get(), 40, HeraldEffect::Ash), PassiveRadius(40, 25, 1), 1e-9);
    POE_CHECK_NEAR(first->globalAreaIncPct, 16, 1e-9);
    POE_CHECK(p.incAreaOfEffectPct == 10);
}

POE_TEST("1.0 martial spells check either active hand once and Dexterity caps only its own speed")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.exileLevel = 90;
    input.enforceGemReadiness = false;
    input.treeClass = ClassBase{ "Witch", 10, 19, 157 };
    input.passives.poe2 = input.passives.choiceRules = true;
    input.passives.incAttackSpeedPct = 10;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("15% increased Spell Damage while wielding a Martial Weapon", input.passives));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("1% increased Attack Speed per 20 Dexterity, up to a maximum of 12%", input.passives));
    input.slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Spark", .level = 20 } };
    StatEngine engine;
    const auto snapshot = [&] {
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(Gems(), {}));
        return engine.GetSnapshot();
    };
    const auto bare = snapshot();
    constexpr auto lightning = static_cast<std::size_t>(DamageType::Lightning);
    const auto base = bare->slotStats[0].baseHitDamage.TotalAverage();
    POE_CHECK(base > 0 && bare->nativeHits.spellIncPct[lightning] == 0);
    const auto check = [&](double spell) {
        const auto snap = snapshot();
        POE_CHECK(snap->nativeHits.spellIncPct[lightning] == spell);
        POE_CHECK_NEAR(snap->slotStats[0].baseHitDamage.TotalAverage(), base * (1.0 + spell / 100.0), 1e-6);
        POE_CHECK(!snap->nativeHits.attackIncPct[lightning]);
    };
    auto& main = input.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
    auto& off = input.equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)];
    main.isWeapon = main.occupied = true;
    for (auto tag : {"Staff", "Unknown", "Bow", "Crossbow", "OneHandSword"}) {
        input.mainWeaponTag = tag;
        check(input.mainWeaponTag == "Staff" || input.mainWeaponTag == "Unknown" ? 0 : 15);
    }
    off.occupied = off.isWeapon = true;
    input.offWeaponTag = "Dagger";
    check(15);
    input.mainWeaponTag = "Staff";
    check(15);
    off.isCrafted = true;
    off.reqStr = 300;
    check(0);
    off = {};
    input.offWeaponTag.clear();
    for (const auto [dex, expected] : {std::pair{19u, 10}, {20u, 11}, {239u, 21}, {240u, 22}, {260u, 22}}) {
        main.stats.flatDex = dex - 19;
        const auto snap = snapshot();
        POE_CHECK(snap->dex == dex && snap->nativeHits.attackSpeedIncPct == expected);
    }
    input.passives.choiceRules = false;
    input.mainWeaponTag = "Bow";
    const auto old = snapshot();
    POE_CHECK(old->nativeHits.attackSpeedIncPct == 10 && !old->nativeHits.spellIncPct[lightning]);
}

POE_TEST("Thaumaturgical Infusion: only matching requirements increase a calculation level, never a saved level")
{
    const auto& pack = Gems();
    int active = 0, support = 0, capped = 0;
    for (const auto& [id, def] : pack.AllGems()) {
        if (def.isSupport) {
            POE_CHECK(def.CalculationLevel(1, {2, 2, 2}) == 1);
            ++support;
            continue;
        }
        POE_CHECK(def.GetLevel(22) == def.GetLevel(20));
        POE_CHECK(def.CalculationLevel(20, {}) == 20);
        for (std::size_t i = 0; i < 3; ++i) {
            std::array<int, 3> bonuses{};
            bonuses[i] = 2;
            POE_CHECK(def.CalculationLevel(1, bonuses) == (def.requiredAttributes[i] ? 3 : 1));
        }
        POE_CHECK(def.CalculationLevel(10, {2, 2, 2}) == 12);
        if (id == "gem.Cyclone") {
            POE_CHECK(def.CalculationLevel(19, {2, 2, 0}) == 20 && !def.GetCalculationRow(21));
            POE_CHECK(def.CalculationLevel(20, {2, 2, 0}) == 20);
            ++capped;
        } else {
            POE_CHECK(def.CalculationLevel(20, {2, 2, 2}) == 22);
            POE_CHECK(def.GetCalculationRow(22)->level == 22);
            ++active;
        }
    }
    POE_CHECK(active == 27 && support == 26 && capped == 1);
    auto copy = *pack.FindGem("gem.IronWard", 1);
    copy.additionalEffects.front().levels.erase(21);
    POE_CHECK(copy.CalculationLevel(20, {2, 0, 0}) == 20);
    copy = *pack.FindGem("gem.Spark", 1);
    copy.statSets.back().levels.erase(22);
    POE_CHECK(copy.CalculationLevel(20, {0, 0, 2}) == 21);
    copy.requiredAttributes = {};
    POE_CHECK(copy.CalculationLevel(20, {2, 2, 2}) == 20);
}

POE_TEST("Attribute gem bonuses: Spark 20 + 2 updates damage, projectiles, cost and help, requirements stay at base")
{
    const auto& pack = Gems();
    const auto* spark = pack.FindGem("gem.Spark", 1);
    Layer1Input input;
    input.gemGeneration = 1;
    input.exileLevel = 90;
    input.enforceGemReadiness = false;
    input.treeClass = ClassBase{ "Witch", 10, 10, 157 };
    input.passives.poe2 = true;
    input.passives.requiredAttributeSkillLevels[2] = 2;
    input.slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Spark", .level = 20 } };
    StatEngine engine;
    Config cfg;
    cfg.enforceGemRequirements = true;
    const auto snapshot = [&] {
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack, cfg));
        return engine.GetSnapshot();
    };
    const auto old = snapshot();
    input.passives.choiceRules = true;
    const auto boosted = snapshot();
    const auto& before = old->slotStats[0];
    const auto& after = boosted->slotStats[0];
    POE_CHECK(before.level == 20 && after.level == 22 && after.requirementMet);
    POE_CHECK(before.poeManaCost == 56 && after.poeManaCost == 68);
    POE_CHECK(!before.damageSources.empty() && !after.damageSources.empty());
    constexpr auto lightning = static_cast<std::size_t>(DamageType::Lightning);
    POE_CHECK(before.damageSources.front().baseDamage.byType[lightning].min == 11);
    POE_CHECK(after.damageSources.front().baseDamage.byType[lightning].min == 14);
    POE_CHECK(before.damageSources.front().projectileCount == 9 && after.damageSources.front().projectileCount == 10);
    POE_CHECK(BuildGemHelpText(*spark, after.level).find("10") != std::string::npos);
    POE_CHECK(input.slots[0].gem.level == 20);
    input.exileLevel = 36;
    input.treeClass = ClassBase{ "Witch", 10, 10, 65 };
    input.slots[0].gem.level = 10;
    auto low = snapshot();
    POE_CHECK(low->slotStats[0].requirementMet && low->slotStats[0].level == 12);
    POE_CHECK(!MeetsGemRequirements(*spark->GetLevel(12), *low));
    input.exileLevel = 35;
    POE_CHECK(!snapshot()->slotStats[0].requirementMet);
    input.exileLevel = 36;
    input.passives.requiredAttributeSkillLevels = {};
    POE_CHECK(snapshot()->slotStats[0].level == 10);
}

POE_TEST("Attribute gem bonuses: bow, herald, meta, buff and child effects use the same exact row")
{
    const auto& pack = Gems();
    constexpr std::array<int, 3> all{ 2, 2, 2 };
    const auto bow = ResolveBowGemStats(pack, "gem.LightningArrow", 20, all);
    const auto* gem = pack.FindGem("gem.LightningArrow", 1);
    POE_CHECK(bow && bow->attackDamageMult == gem->GetCalculationRow(22)->baseMultiplier);
    POE_CHECK(!ResolveBowGemStats(pack, "gem.LightningArrow", 21, all));
    const auto ward = ReadIronWardValues(pack, 20, all);
    const auto armour = ReadArcticArmourValues(pack, 20, all);
    const auto need = ReadTimeOfNeedValues(pack, 20, all);
    POE_CHECK(ward && armour && need);
    POE_CHECK(ward->maxStoredDamagePoe > ReadIronWardValues(pack, 20)->maxStoredDamagePoe);
    POE_CHECK(armour->maxColdPerStagePoe > ReadArcticArmourValues(pack, 20)->maxColdPerStagePoe);
    POE_CHECK(need->lifePerActivationPoe > ReadTimeOfNeedValues(pack, 20)->lifePerActivationPoe);
    for (auto id : { "gem.CastOnCriticalStrike", "gem.CastOnElementalAilment" }) {
        POE_CHECK(ReadMetaGemValues(pack, id, 20, all));
        POE_CHECK(!ReadMetaGemValues(pack, id, 21, all));
    }
    ActiveHeralds active;
    active.iceLevel = 20;
    KillEvent kill{ .source = KillSource::WeaponHit, .victimFrozen = true };
    const auto old = EvaluateHeraldKill(kill, active, pack);
    active.requiredAttributeSkillLevels = all;
    const auto result = EvaluateHeraldKill(kill, active, pack);
    POE_CHECK(result.ice && old.ice && result.ice->attackDamageMultiplier > old.ice->attackDamageMultiplier);
    const auto* proc = pack.FindGem("gem.HeraldOfIce", 1)->FindStatSet(2);
    POE_CHECK(result.ice->attackDamageMultiplier == proc->GetLevel(22)->baseMultiplier);
}

namespace
{
    // Generated from client tables alone. Do not infer expected ownership or
    // unlocks from the tree under test, even if all IDs and counts still match.
    struct ChoiceAnswers
    {
        Choices ownerByEffect;
        Choices effectByBranch;
    };

    ChoiceAnswers CheckChoiceAnswers(const json& tree, const PassiveTreeData& data)
    {
        std::ifstream file(std::filesystem::path(POE_TEST_DATA_DIR) / "poe2/answers/p3-choices-1.0.json");
        POE_CHECK(file.good());
        const auto answers = json::parse(file);
        POE_CHECK(answers.at("gameDataVersion") == tree.at("meta").at("gameDataVersion"));
        ChoiceAnswers result;
        Choices hints, points;
        std::unordered_map<std::uint32_t, const json*> raw;
        for (const auto& node : tree.at("nodes")) {
            if (!node.contains("choiceEffects")) continue;
            for (const auto& option : node.at("choiceEffects")) {
                POE_CHECK(raw.emplace(option.at("effectId").get<std::uint32_t>(), &option).second);
            }
        }
        const auto require = [](bool ok, std::uint32_t id, std::string_view field) {
            if (!ok) throw std::runtime_error("Choice mismatch #" + std::to_string(id) + ": " + std::string(field));
        };
        for (const auto& group : answers.at("parents")) {
            const auto id = group.at("nodeId").get<std::uint32_t>();
            const auto* parent = data.FindNode(id);
            require(parent && parent->ascendancyId == group.at("asc").get<std::string>(), id, "parent");
            require(parent->choiceEffects.size() == group.at("effects").size(), id, "choiceEffects");
            for (auto hint : group.value("hints", std::vector<std::uint32_t>{}))
                POE_CHECK(hints.emplace(hint, id).second);
            for (const auto& option : group.at("effects")) {
                const auto key = option.at("effectId").get<std::uint32_t>();
                POE_CHECK(result.ownerByEffect.emplace(key, id).second);
                const auto* effect = parent->FindChoiceEffect(key);
                require(effect != nullptr, key, "owner");
                const auto& entry = *raw.at(key);
                require(entry.contains("statValues") && entry.at("statValues") == option.at("statValues"),
                    key, "statValues");
                require(entry.contains("stats") && !effect->stats.empty(), key, "stats");
                require(effect->grantedPassivePoints == option.value("grantPts", 0u), key, "grantPts");
                const auto* start = effect->grantsClassStart ? data.FindClass(*effect->grantsClassStart) : nullptr;
                const auto startId = start ? start->contentId : std::string{};
                const auto skillId = effect->grantSkill ? effect->grantSkill->id : std::string{};
                require(startId == option.value("grantStartClass", ""), key, "grantStartClass");
                require(skillId == option.value("grantSkill", ""), key, "grantSkill");
                for (auto branch : option.value("unlocks", std::vector<std::uint32_t>{}))
                    POE_CHECK(result.effectByBranch.emplace(branch, key).second);
            }
        }
        for (const auto& pair : answers.at("nodePoints")) {
            const auto id = pair.at(0).get<std::uint32_t>();
            require(data.FindNode(id) != nullptr, id, "point source");
            POE_CHECK(points.emplace(id, pair.at(1).get<std::uint32_t>()).second);
        }
        POE_CHECK(result.ownerByEffect.size() == 47 && result.effectByBranch.size() == 12 && hints.size() == 4);
        for (const auto& [id, node] : data.AllNodes()) {
            require(node.grantedPassivePoints == (points.contains(id) ? points.at(id) : 0u), id, "grantPts");
            require(node.grantsClassStart < 0, id, "unexpected grantStart");
            require(node.choiceHintFor == (hints.contains(id) ? hints.at(id) : 0u), id, "choiceHintFor");
            const auto gate = result.effectByBranch.find(id);
            require(node.requiresChoice.size() == (gate != result.effectByBranch.end() ? 1u : 0u), id, "requiresChoice");
            if (gate != result.effectByBranch.end()) {
                const auto& actual = node.requiresChoice.front();
                require(actual.nodeId == result.ownerByEffect.at(gate->second) && actual.effectId == gate->second,
                    id, "requiresChoice");
            }
        }
        return result;
    }

    // Run the native allocation and save paths too. This intentionally permits
    // old characters from locked ascendancies and travelling through inert nodes.
    void CheckFirstPassivePath(const PassiveTreeData& data, const PassiveNodeDef& node)
    {
        if (node.id == 34566) {
            POE_CHECK(node.isMultipleChoice && data.FindHubOptions(node.id));
            return;
        }
        Config config;
        config.freePassiveRefund = true;
        PassiveTreeState state;
        const auto& asc = node.ascendancyId.empty() ? node.unlockAscendancy : node.ascendancyId;
        if (asc.empty()) {
            POE_CHECK(Tree::SelectClass(data, state, "cls.Witch").ok);
        } else {
            state = Start(data, asc);
        }
        POE_CHECK(!node.variants.contains(state.classContentId) && !node.variants.contains(state.ascendancyId));
        const auto follow = [&](std::uint32_t id) {
            const auto path = Tree::ComputeShortestPath(data, state, id);
            if (path.empty() || path.back() != id || !Tree::AllocatePath(data, state, path, 100, config,
                    0, Pick(data, path, true), Pick(data, path, false)).ok)
                throw std::runtime_error("first passive batch: allocation failed at " + std::to_string(id));
        };
        for (auto gate : node.unlock) if (!state.IsAllocated(gate)) follow(gate);
        follow(node.id);
        RoundTrip(data, state);
        const auto on = PassiveStatParser::AggregateTree(data, state);
        POE_CHECK(Tree::RefundNode(data, state, node.id, 100, config).ok);
        POE_CHECK(!state.IsAllocated(node.id));
        RoundTrip(data, state);
        const auto off = PassiveStatParser::AggregateTree(data, state);
        if (on.parsedStatLines != off.parsedStatLines + node.stats.size() ||
            on.unparsedStatLines != off.unparsedStatLines)
            throw std::runtime_error("first passive batch: allocation delta for " + std::to_string(node.id));
    }

    // Exercise the developer pack, not a second list of English stat strings.
    // Single-node states check old saves as well as nodes behind an unfinished branch.
    void CheckFirstPassiveBatch(const PassiveTreeData& data)
    {
        const auto total = [&](std::initializer_list<std::uint32_t> ids) {
            PassiveTreeState state;
            state.generation = data.Generation();
            state.classSelected = true;
            state.allocatedNodes = ids;
            return PassiveStatParser::AggregateTree(data, state);
        };
        std::set<std::uint32_t> tested;
        const auto check = [&](std::uint32_t id, bool totem) {
            const auto* node = data.FindNode(id);
            POE_CHECK(node && !node->deferred && !node->stats.empty());
            POE_CHECK(tested.insert(id).second);
            CheckFirstPassivePath(data, *node);
            const auto stats = total({ id });
            // 34566 is a pre-existing, free routing hub. 46454 changes the choices
            // on attribute nodes instead of granting three bonuses immediately.
            const bool structural = id == 34566 || id == 46454;
            if (stats.unparsedStatLines || stats.parsedStatLines != node->stats.size() ||
                PassiveStatParser::Describe(stats).empty() != structural ||
                stats.totems.enabled != totem) {
                throw std::runtime_error("first passive batch: stat mismatch for " + std::to_string(id));
            }
        };
        for (auto id : kFirstPassiveNodes) check(id, false);
        for (auto id : kFirstTotemNodes) check(id, true);
        POE_CHECK(tested.size() == 311);
        for (auto id : { 2857u, 5332u, 15986u, 17330u, 29074u, 37523u, 38329u, 39640u, 45202u, 52374u, 61985u, 63759u }) {
            const auto& node = *data.FindNode(id);
            const bool keystone = node.kind == PassiveNodeKind::Keystone;
            for (std::size_t i = 0; i < node.stats.size(); ++i) {
                auto lines = node.stats;
                lines[i].append(" while on full Life");
                POE_CHECK(!PassiveStatParser::ValidChoiceBundle(id, lines, keystone));
                lines.erase(lines.begin() + i);
                POE_CHECK(!PassiveStatParser::ValidChoiceBundle(id, lines, keystone));
            }
        }
        const auto bond = total({ 45202 }).totems;
        POE_CHECK(bond.Bond() && bond.Limit(TotemKind::Artillery) == 2);
        POE_CHECK(total({ 12054, 37523, 45202 }).totems.Limit(TotemKind::Artillery) == 4);

        // The same parser handles partly implemented nodes. Do not unlock their
        // missing lines or replace their original, independently usable stats.
        for (auto id : { 1718u, 39411u, 62609u, 23557u, 51820u, 5580u, 33369u }) {
            POE_CHECK(data.FindNode(id));
            const auto held = total({ id });
            POE_CHECK(!held.totems.enabled && held.parsedStatLines == 0);
            POE_CHECK(PassiveStatParser::Describe(held).empty());
        }
        for (auto id : { 3723u, 27049u }) {
            const auto* n = data.FindNode(id);
            POE_CHECK(n && n->stats.size() == 2);
            const auto original = total({ id });
            PassiveStatTotals expected;
            expected.poe2 = expected.choiceRules = true;
            POE_CHECK(PassiveStatParser::ParsePoe2Line(n->stats.front(), expected, false, id));
            POE_CHECK(original.parsedStatLines == 1 && original.unparsedStatLines == 1);
            POE_CHECK(id == 3723 ? original.incAttackDamagePct == 8 : original.flatMana == 30);
            POE_CHECK(!original.totems.enabled &&
                PassiveStatParser::Describe(original) == PassiveStatParser::Describe(expected));
        }
        for (auto id : { 37u, 49874u }) {
            const auto* n = data.FindNode(id);
            POE_CHECK(n && n->stats.size() == 3);
            const auto original = total({ id });
            PassiveStatTotals expected;
            expected.poe2 = expected.choiceRules = true;
            if (id == 37) expected.incStrPct = 15;
            else expected.flatLife = 200;
            POE_CHECK(original.parsedStatLines == 1 && original.unparsedStatLines == 2);
            POE_CHECK(PassiveStatParser::Describe(original) == PassiveStatParser::Describe(expected));
        }
        // Vaal Pact must not change either leech or unrelated recovery from old allocations.
        PassiveTreeState old;
        old.generation = data.Generation();
        old.classSelected = true;
        old.allocatedNodes = { 2119, 4665, 33369 };
        const auto before = total({ 2119, 4665 });
        POE_CHECK(before.parsedStatLines == 2);
        POE_CHECK(PassiveStatParser::Describe(PassiveStatParser::AggregateTree(data, old)) ==
            PassiveStatParser::Describe(before));
        POE_CHECK(std::ranges::find(old.allocatedNodes, 33369u) != old.allocatedNodes.end());
    }

    void CheckFirstAscendancyPaths(const PassiveTreeData& data)
    {
        Config config;
        config.freePassiveRefund = true;
        const auto follow = [&](PassiveTreeState& state, std::initializer_list<std::uint32_t> expected) {
            const auto path = Tree::ComputeShortestPath(data, state, *std::prev(expected.end()));
            POE_CHECK(std::ranges::equal(path, expected));
            POE_CHECK(Tree::AllocatePath(data, state, path, 100, config, 0,
                Pick(data, path, true), Pick(data, path, false)).ok);
            RoundTrip(data, state, 100);
            return PassiveStatParser::AggregateTree(data, state);
        };
        auto tactician = Start(data, "asc.Tactician");
        const auto two = follow(tactician, { 12054, 37523 });
        POE_CHECK(two.totems.enabled && two.totems.manual && two.totems.damagePct == 20);
        POE_CHECK(two.totems.Limit(TotemKind::Artillery) == 2 && !two.totems.embankments);
        POE_CHECK_NEAR(two.totems.Interval(TotemKind::Artillery), 1.0 / 1.3, 1e-9);
        const auto four = follow(tactician, { 24696, 4086 });
        POE_CHECK(four.totems.damagePct == 40 && four.totems.embankments);
        const auto six = follow(tactician, { 46522, 44746 });
        POE_CHECK(six.totems.damagePct == four.totems.damagePct && six.totems.embankments);
        POE_CHECK(six.parsedStatLines == four.parsedStatLines + 2 && six.storm.moreBuildup && !four.storm.moreBuildup);
        for (auto id : { 44746u, 46522u, 4086u, 24696u, 37523u }) {
            POE_CHECK(Tree::RefundNode(data, tactician, id, 100, config).ok);
        }
        const auto one = PassiveStatParser::AggregateTree(data, tactician).totems;
        POE_CHECK(one.enabled && !one.manual && !one.embankments && one.damagePct == 20);
        POE_CHECK(one.Limit(TotemKind::Artillery) == 1 && one.Duration() == 8);
        POE_CHECK(Tree::RefundNode(data, tactician, 12054, 100, config).ok);
        RoundTrip(data, tactician, 100);
        POE_CHECK(!PassiveStatParser::AggregateTree(data, tactician).totems.enabled);

        const auto entry = [&](std::string_view asc, std::uint32_t small, std::uint32_t notable) {
            auto state = Start(data, asc);
            const auto original = follow(state, { small });
            const auto applied = follow(state, { notable });
            POE_CHECK(applied.parsedStatLines > original.parsedStatLines);
            if (notable == 61985) POE_CHECK(applied.storm.HeavySnows() && !original.storm.HeavySnows());
            POE_CHECK(PassiveStatParser::Describe(applied) != PassiveStatParser::Describe(original));
            POE_CHECK(Tree::RefundNode(data, state, notable, 100, config).ok);
            RoundTrip(data, state, 100);
            POE_CHECK(PassiveStatParser::Describe(PassiveStatParser::AggregateTree(data, state)) ==
                PassiveStatParser::Describe(original));
        };
        entry("asc.Stormweaver", 13673, 61985);
        entry("asc.Chronomancer", 54194, 10987);
        entry("asc.Amazon", 6109, 63254);
        entry("asc.Witchhunter", 20830, 37078);
        entry("asc.Oracle", 15275, 52374);

        // Both routes through Path Seeker must preserve all three ids beyond 16 bits.
        for (const auto option : { 12795u, 57253u }) {
            auto ranger = Start(data, "asc.Pathfinder");
            const std::vector<std::uint32_t> path{ 12183, 16433, 36676, 46454 };
            POE_CHECK(Tree::ComputeShortestPath(data, ranger, 46454) == path);
            POE_CHECK(Tree::AllocatePath(data, ranger, path, 100, config, 0, {}, {{16433, option}}).ok);
            POE_CHECK(Tree::AllocatePath(data, ranger, {13828, 1140}, 100, config, 0, {{1140, 65537}}).ok);
            for (const auto value : { 65537u, 65538u, 65539u }) {
                if (value != 65537) POE_CHECK(Tree::ChangeAttribute(data, ranger, 1140, value, 100, config).ok);
                const auto before = ranger;
                POE_CHECK(!Tree::RefundNode(data, ranger, 46454, 100, config).ok);
                POE_CHECK(!Tree::RefundAll(data, ranger, true, 100, config).ok);
                POE_CHECK(before == ranger && ranger.attributeSelections.at(1140) == value);
                RoundTrip(data, ranger);
            }
            POE_CHECK(Tree::ChangeAttribute(data, ranger, 1140, 26297, 100, config).ok);
            POE_CHECK(Tree::RefundAll(data, ranger, true, 100, config).ok);
            POE_CHECK(ranger.attributeSelections.at(1140) == 26297);
            RoundTrip(data, ranger);
        }
    }

    std::size_t CheckCombatPaths(const PassiveTreeData& data)
    {
        std::size_t checked = 0;
        const auto check = [&](std::string_view cls, std::uint32_t target, double expected, auto get) {
            PassiveTreeState state;
            Config config;
            config.freePassiveRefund = true;
            if (cls.starts_with("asc.")) state = Start(data, cls);
            else POE_CHECK(Tree::SelectClass(data, state, cls).ok);
            const auto path = Tree::ComputeShortestPath(data, state, target);
            POE_CHECK(!path.empty() && path.back() == target);
            const auto level = static_cast<std::uint32_t>(path.size() + 1);
            POE_CHECK(Tree::AllocatePath(data, state, path, level, config, 0, Pick(data, path, true), Pick(data, path, false)).ok);
            RoundTrip(data, state, level);
            const auto allocated = PassiveStatParser::AggregateTree(data, state);
            POE_CHECK(Tree::RefundNode(data, state, target, level, config).ok);
            const auto refunded = PassiveStatParser::AggregateTree(data, state);
            POE_CHECK(get(allocated) - get(refunded) == expected);
            if (target == 41210) {
                const bool duelist = cls == "cls.Duelist";
                POE_CHECK(allocated.incMeleeDamagePct - refunded.incMeleeDamagePct == (duelist ? 15 : 0));
                POE_CHECK(allocated.projectileDamageIncPct - refunded.projectileDamageIncPct == (duelist ? 0 : 15));
            }
            if (target == 2511) {
                // Its prerequisite also gives break on crit. Only the last node's increase is refunded.
                POE_CHECK(allocated.ArmourBreakIncrease(false, true) - refunded.ArmourBreakIncrease(false, true) == 25);
                POE_CHECK(allocated.ArmourBreakIncrease(false, false) == refunded.ArmourBreakIncrease(false, false));
            }
            RoundTrip(data, state, level);
            ++checked;
        };
        check("cls.Warrior", 19802, 25, [](const auto& p) { return p.ArmourBreakIncrease(false, true); });
        check("cls.Warrior", 2511, 40, [](const auto& p) { return p.critBonusVsFullyBrokenPct; });
        check("cls.Warrior", 21070, 15, [](const auto& p) { return p.critBonusVsStunnedPct; });
        check("cls.Ranger", 22864, 30, [](const auto& p) { return p.critBonusVsBleedingPct; });
        check("cls.Shadow", 28371, 24, [](const auto& p) { return p.OpeningBlowIncrease(); });
        check("cls.Shadow", 60560, 24, [](const auto& p) { return p.OpeningBlowIncrease(); });
        check("cls.Shadow", 29527, 60, [](const auto& p) { return p.OpeningBlowIncrease(); });
        check("cls.Shadow", 52630, 30, [](const auto& p) { return p.critBonusOpeningPct; });
        check("cls.Shadow", 61800, 30, [](const auto& p) { return p.critBonusOpeningPct; });
        check("cls.Shadow", 21380, 45, [](const auto& p) { return p.critBonusOpeningPct; });
        check("cls.Shadow", 7344, 10, [](const auto& p) { return p.OpeningLifeGain(); });
        check("cls.Monk", 7344, 0, [](const auto& p) { return p.OpeningLifeGain(); });
        check("cls.Shadow", 28441, 30, [](const auto& p) { return p.blindEnemyCritReductionPct; });
        check("cls.Shadow", 32683, 4, [](const auto& p) { return p.intimidateOnImmobiliseSeconds; });
        check("cls.Shadow", 22532, 4, [](const auto& p) { return p.intimidateOnImmobiliseSeconds; });
        check("asc.Infiltrator", 27091, 30, [](const auto& p) { return p.blindEnemyCritReductionPct; });
        check("cls.Ranger", 58183, 15, [](const auto& p) { return p.physicalAsExtraVsPinnedPct; });
        check("cls.Ranger", 43720, 8, [](const auto& p) { return p.manaLeechFasterPct; });
        check("cls.Ranger", 27999, 5, [](const auto& p) { return p.projectileHitDamagePerPiercePct; });
        check("cls.Ranger", 45777, 15, [](const auto& p) { return p.projectileHitDamagePerPiercePct; });
        check("cls.Sorceress", 58939, 50, [](const auto& p) { return p.critBonusVsLowLifePct; });
        check("cls.Warrior", 12276, 8, [](const auto& p) { return p.maceAftershockChancePct; });
        check("cls.Warrior", 11410, 6, [](const auto& p) { return p.twoHandMeleeAreaIncPct; });
        check("cls.Warrior", 61487, 6, [](const auto& p) { return p.twoHandMeleeAreaIncPct; });
        check("cls.Duelist", 41210, 15, [](const auto& p) { return p.twoHandMeleeAreaIncPct; });
        check("cls.Mercenary", 41210, 0, [](const auto& p) { return p.twoHandMeleeAreaIncPct; });
        check("cls.Ranger", 52800, 8, [](const auto& p) { return p.bowExtraArrowChancePct; });
        check("cls.Ranger", 45193, 5, [](const auto& p) { return p.ailments[static_cast<std::size_t>(AilmentKind::Poison)].damageFasterPct; });
        check("cls.Ranger", 31172, 1, [](const auto& p) { return p.attackSpeedPer20DexUpTo12Pct; });
        check("cls.Sorceress", 5766, 15, [](const auto& p) { return p.martialWeaponSpellDamageIncPct; });
        check("cls.Sorceress", 4627, 25, [](const auto& p) { return p.extraDamage.coldAsFireAgainstFrozenPct; });
        check("cls.Sorceress", 41753, 5, [](const auto& p) { return p.spiritReservationEfficiencyPct; });

        // Lethal Venom's restriction isn't supported. Never grant just the 30% speed bonus.
        PassiveTreeState assassin;
        POE_CHECK(Tree::SelectClass(data, assassin, "cls.Shadow").ok);
        assassin.allocatedNodes = {22050};
        const auto withheld = PassiveStatParser::AggregateTree(data, assassin);
        POE_CHECK(!withheld.parsedStatLines && withheld.unparsedStatLines == 3);
        POE_CHECK(!withheld.ailments[static_cast<std::size_t>(AilmentKind::Poison)].damageFasterPct);
        return checked;
    }

    // Probe one ordinary three-point route per starter. These are test cases,
    // not implicit class selections or route recommendations in the panel.
    void CheckStarterPaths(const PassiveTreeData& data)
    {
        const auto check = [&](std::string_view cls, const std::vector<std::uint32_t>& path,
                               double PassiveStatTotals::*field) {
            PassiveTreeState state;
            Config config;
            config.freePassiveRefund = true;
            POE_CHECK(Tree::SelectClass(data, state, cls).ok);
            POE_CHECK(Tree::ComputeShortestPath(data, state, path.back()) == path);
            const auto empty = state;
            POE_CHECK(!Tree::AllocatePath(data, state, path, 3, config).ok && state == empty);
            for (std::uint32_t i = 0; i < path.size(); ++i) {
                const auto level = i + 2;
                POE_CHECK(Tree::AllocatePath(data, state, {path[i]}, level, config).ok);
                POE_CHECK(Tree::ComputeAvailableNormalPoints(data, state, level, config) == 0);
                const auto stats = PassiveStatParser::AggregateTree(data, state);
                POE_CHECK(stats.parsedStatLines == i + 1 && !stats.unparsedStatLines);
                POE_CHECK(stats.*field == (i == 2 ? 28.0 : (i + 1) * 10.0));
                RoundTrip(data, state, level);
            }
            const auto full = state;
            POE_CHECK(!Tree::RefundNode(data, state, path.front(), 4, config).ok && state == full);
            for (auto id : std::views::reverse(path)) POE_CHECK(Tree::RefundNode(data, state, id, 4, config).ok);
            POE_CHECK(state == empty && PassiveStatParser::AggregateTree(data, state).*field == 0);
            RoundTrip(data, state, 4);
        };
        check("cls.Warrior", {3936, 46325, 33556}, &PassiveStatTotals::incMeleeDamagePct);
        check("cls.Ranger", {56651, 35234, 6789}, &PassiveStatTotals::projectileDamageIncPct);
        check("cls.Sorceress", {4739, 18845, 1755}, &PassiveStatTotals::incSpellDamagePct);
    }
}

int CheckChoiceTreeData(const json& root, const DataPack& gems)
{
    const auto data = Load(root.at("tree"));
    const auto answers = CheckChoiceAnswers(root.at("tree"), data);
    CheckStarterPaths(data);
    CheckFirstPassiveBatch(data);
    CheckFirstAscendancyPaths(data);
    const auto combatPaths = CheckCombatPaths(data);
    std::vector<std::uint32_t> parents, effects, branches, hints, stones;
    for (const auto& [id, n] : data.AllNodes()) {
        if (!n.choiceEffects.empty()) parents.push_back(id);
        for (const auto& e : n.choiceEffects) effects.push_back(e.effectId);
        if (!n.requiresChoice.empty()) branches.push_back(id);
        if (n.choiceHintFor) hints.push_back(id);
        if (n.kind == PassiveNodeKind::Keystone) stones.push_back(id);
    }
    POE_CHECK(parents.size() == 15 && effects.size() == 47 && branches.size() == 12 && hints.size() == 4);
    POE_CHECK(stones.size() == 38 && data.Classes().size() == 10);
    {
        // All 16 nodes using the verified blade-pillar stats in the 1.0 source.
        PassiveTreeState state;
        state.generation = data.Generation();
        state.classSelected = true;
        state.allocatedNodes = {2993, 5524, 6523, 9675, 16194, 19245, 21816, 32979,
            33882, 40396, 43857, 49444, 49770, 53237, 53600, 57376};
        const auto blades = PassiveStatParser::AggregateTree(data, state);
        POE_CHECK(blades.buriedBladeLimitBonus == 5 && blades.damageWithBladeIncPct == 72);
        POE_CHECK(blades.damageWithFiveBladesIncPct == 35 && blades.lightningWithFiveBladesIncPct == 35);
        POE_CHECK(blades.rageOnMeleeWithBlade == 3 && blades.shockEffectPerBladeIncPct == 2 &&
            blades.rageEffectPerBladeIncPct == 2);
    }
    {
        // Isolate each mixed node from the rest of the path and its attribute choices.
        PassiveTreeState state;
        state.generation = data.Generation();
        state.classSelected = true;
        state.allocatedNodes = {40904};
        const auto deferred = PassiveStatParser::AggregateTree(data, state);
        POE_CHECK(deferred.parsedStatLines == 0 && deferred.unparsedStatLines == 3);
        POE_CHECK(deferred.incPhysicalDamagePct == 0 && deferred.sandDiskAreaIncPct == 0);
        state.allocatedNodes = {24387};
        const auto swift = PassiveStatParser::AggregateTree(data, state);
        POE_CHECK(swift.incAttackSpeedPct == 3 && swift.sandDiskAreaIncPct == -20);
        POE_CHECK(swift.parsedStatLines == 2 && swift.unparsedStatLines == 1);
        state.allocatedNodes = {9512, 23715, 24387, 40904};
        const auto combined = PassiveStatParser::AggregateTree(data, state);
        POE_CHECK(combined.sandDiskAreaIncPct == -8 && combined.incPhysicalDamagePct == 0);
        state.allocatedNodes = {3608};
        const auto dance = PassiveStatParser::AggregateTree(data, state);
        POE_CHECK(dance.movingAttackDamageIncPct == 0 && dance.unparsedStatLines == 2);
        state.allocatedNodes = {25619, 44299};
        const auto paired = PassiveStatParser::AggregateTree(data, state);
        POE_CHECK(paired.parsedStatLines == 4 && paired.unparsedStatLines == 0);
        POE_CHECK(paired.shareBlindOnHit && paired.incAttackSpeedPct == 9);
        POE_CHECK(paired.incEnergyShieldPct == 25 && paired.convertLifeToEsPct == 5);
    }
    auto sweepEngine = std::make_unique<StatEngine>();
    const auto verifyEffects = [&](const PassiveTreeState& state, std::uint32_t id, std::uint32_t effect) {
        auto input = std::make_unique<Layer1Input>();
        input->exileLevel = 90;
        input->gemGeneration = 1;
        input->passives = PassiveStatParser::AggregateTree(data, state);
        input->grantedSkills = BuildGrantedSkills(data, state, input->exileLevel);
        sweepEngine->SetLayer1(*input);
        (void)sweepEngine->RebuildIfDirty(gems, {});
        const auto stats = sweepEngine->GetSnapshot();
        POE_CHECK(stats);
        const auto issue = SkyrimPoE::Runtime::ChoiceTrial::CheckEffects(data, state, *stats);
        if (!issue.empty()) {
            std::cerr << id << "/" << effect << " (allocated=" << state.IsAllocated(id) << "): " << issue << "\n";
        }
        POE_CHECK(issue.empty());
    };
    int matches = 0, available = 0, subsets = 0, paths = 0, dependent = 0;
    int grants = 0, ready = 0, wards = 0, flasks = 0;
    std::set<std::string> granted;
    const auto& catalog = data.SkillCatalog();
    POE_CHECK(catalog.NaturalLevel(1) == 1 && catalog.NaturalLevel(89) == 19 && catalog.NaturalLevel(90) == 20);
    POE_CHECK(catalog.NaturalLevel(100) == 20 && catalog.skills.size() == 27);
    {
        auto state = Start(data, "asc.AcolyteofChayula");
        const auto path = Tree::ComputeShortestPath(data, state, 50098);
        POE_CHECK(Tree::AllocatePath(data, state, path, 100, {}).ok && state.choiceSelections.empty());
        POE_CHECK(!Tree::AllocatePath(data, state, {50098}, 100, {}, 0, {}, {{50098, 50098}}).ok);
        POE_CHECK(SetGrantedSkillEnabled(data, state, 90, ChayulaRules::kSource, false, true));
        RoundTrip(data, state);
        const auto plans = BuildGrantedSkills(data, state, 90);
        POE_CHECK(plans.size() == 1 && plans.front().enabled && plans.front().reservation == 0);
        const auto rules = ChayulaRules::FromPlan(plans.front());
        POE_CHECK(rules && rules->period == 1.21 && rules->effectIncPct == 50);
        for (auto id : {664u, 26283u, 56331u}) {
            auto copy = state;
            POE_CHECK(Tree::AllocatePath(data, copy, {11771, 52395}, 100, {}, 0, {}, {{52395, id}}).ok);
            RoundTrip(data, copy);
            const auto p = PassiveStatParser::AggregateTree(data, copy);
            POE_CHECK(p.remnantEffectIncPct == 50 && p.remnantRangeIncPct == 50);
            POE_CHECK(ChayulaRules::Selected(p) == (id == 664 ? FlameColour::Purple :
                id == 26283 ? FlameColour::Blue : FlameColour::Red));
            POE_CHECK(!Tree::RefundNode(data, copy, 50098, 100, {}).ok);
            POE_CHECK(Tree::RefundNode(data, copy, 52395, 100, {}).ok);
            POE_CHECK(copy.enabledGrantedSkills == state.enabledGrantedSkills);
            RoundTrip(data, copy);
        }
        POE_CHECK(Tree::RefundNode(data, state, 50098, 100, {}).ok && state.enabledGrantedSkills.empty());
        POE_CHECK(BuildGrantedSkills(data, state, 90).empty());
        RoundTrip(data, state);
    }
    for (const auto id : parents) {
        const auto* parent = data.FindNode(id);
        const auto base = Start(data, parent->ascendancyId);
        const auto path = Tree::ComputeShortestPath(data, base, id);
        POE_CHECK(!path.empty() && path.back() == id);
        auto choices = Pick(data, path, false);
        const auto attr = Pick(data, path, true);
        auto none = base;
        POE_CHECK(!Tree::AllocatePath(data, none, path, 100, {}, 0, attr).ok);
        POE_CHECK(none.allocatedNodes.empty());
        for (const auto effect : effects) {
            auto state = base;
            choices[id] = effect;
            const bool ok = Tree::AllocatePath(data, state, path, 100, {}, 0, attr, choices).ok;
            POE_CHECK(ok == (answers.ownerByEffect.at(effect) == id));
            if (!ok) {
                POE_CHECK(state.allocatedNodes.empty() && state.choiceSelections.empty());
                continue;
            }
            ++matches;
            RoundTrip(data, state);
            verifyEffects(state, id, effect);
            const GrantedSkillSource from{ id, effect };
            const auto* selected = parent->FindChoiceEffect(effect);
            POE_CHECK(selected->deferred == !selected->deferredReason.empty());
            const bool persistent = from == BloodLossRules::kSource ||
                from == RunicWardRules::kLeylines || from == RunicWardRules::kRemnants;
            if (selected->grantSkill) {
                ++grants;
                const auto& skillId = selected->grantSkill->id;
                granted.insert(skillId);
                const auto plans = BuildGrantedSkills(data, state, 90);
                const auto* plan = FindGrantedSkill(plans, skillId);
                POE_CHECK(plan && plan->level == 20 && plan->sources.size() == 1 && plan->sources.front() == from);
                const bool triggered = from == SandDisk::kSource || from == BladePillarRules::kSource;
                POE_CHECK(plan->Ready() == (triggered || persistent));
                POE_CHECK(plan->reason == selected->deferredReason);
                POE_CHECK(plan->enabled == triggered);
                if (from == BladePillarRules::kSource) {
                    const auto blades = BladePillarRules::FromPlan(*plan, 1.0, 1.0, 1.0);
                    POE_CHECK(blades && blades->durationMs == 8000 && blades->chargeMs == 4000);
                    POE_CHECK_NEAR(blades->eruptionMultiplier, 0.94, 1e-9);
                    POE_CHECK_NEAR(blades->zapMultiplier, 0.43, 1e-9);
                }
                ready += plan->Ready();
                const auto early = BuildGrantedSkills(data, state, 1);
                const auto* first = FindGrantedSkill(early, skillId);
                POE_CHECK(first && first->level == 1 && first->sources == plan->sources);
                if (id == 15622) {
                    ++wards;
                    const auto late = RunicWardRules::FromPlan(*plan);
                    const auto low = RunicWardRules::FromPlan(*first);
                    POE_CHECK(late.has_value() == persistent && low.has_value() == persistent);
                    if (from == RunicWardRules::kLeylines) {
                        POE_CHECK(late->damageMorePct == 29 && low->damageMorePct == 10);
                        POE_CHECK_NEAR(late->drainPerSecond, 5582.0 / 60.0, 1e-9);
                        POE_CHECK_NEAR(low->drainPerSecond, 206.0 / 60.0, 1e-9);
                    } else if (from == RunicWardRules::kRemnants) {
                        POE_CHECK(late->recovery == 205 && low->recovery == 5);
                    }
                    POE_CHECK(plan->reservation == 0);
                    for (const auto& cost : plan->costs) POE_CHECK(cost.resource == "Ward" && cost.amount > 0);
                }
                if (id == 57141) {
                    ++flasks;
                    POE_CHECK(plan->costs.back().resource == "ManaFlask" && plan->costs.back().amount == 5);
                }
                if (id == 11312) POE_CHECK(skillId == "IntoTheShadowsPlayer");
            }
            POE_CHECK(!SetGrantedSkillEnabled(data, state, 90, { id, effect + 1 }, false, true));
            const bool toggled = SetGrantedSkillEnabled(data, state, 90, from, false, true);
            POE_CHECK(toggled == persistent);
            if (toggled) {
                POE_CHECK(!SetGrantedSkillEnabled(data, state, 90, from, false, true));
                const auto active = BuildGrantedSkills(data, state, 90);
                const auto* enabled = FindGrantedSkill(active, selected->grantSkill->id);
                POE_CHECK(enabled && enabled->enabled);
                RoundTrip(data, state);
                auto off = state;
                POE_CHECK(SetGrantedSkillEnabled(data, off, 90, from, true, false));
                POE_CHECK(off.enabledGrantedSkills.empty() && off.choiceSelections == state.choiceSelections);
                RoundTrip(data, off);
                auto batch = Encode(state);
                const auto it = std::ranges::find(batch.records, kRecordGrantedSkills, &RawSaveRecord::type);
                POE_CHECK(it != batch.records.end() && it->bytes.size() == 12);
                const auto good = *it;
                for (std::size_t i = 0; i < good.bytes.size(); ++i) {
                    *it = good;
                    it->bytes.resize(i);
                    POE_CHECK(DecideSave(batch, false, kPreview, 1).disposition == SaveDisposition::Preserve);
                }
                *it = good;
                it->bytes.back() ^= 1;
                POE_CHECK(DecideSave(batch, false, kPreview, 1).disposition == SaveDisposition::Preserve);
                *it = good;
                ++it->version;
                POE_CHECK(DecideSave(batch, false, kPreview, 1).disposition == SaveDisposition::Preserve);
                *it = good;
                batch.records.push_back(good);
                POE_CHECK(DecideSave(batch, false, kPreview, 1).disposition == SaveDisposition::Preserve);
            } else {
                auto invalid = state;
                invalid.enabledGrantedSkills[id] = effect;
                POE_CHECK(!Tree::ValidateLoadedTree(data, invalid, 100, {}, 0));
            }
            if (id == 16433) {
                POE_CHECK(Tree::ComputeGrantedPassivePoints(data, state) == 5);
                POE_CHECK(Tree::ComputeSpentAscendancyPoints(data, state) == 2);
                for (auto node : { 4739u, 44871u, 3936u, 38646u }) {
                    auto copy = state;
                    const bool unlocked = (node == 4739 || node == 44871) == (effect == 12795);
                    POE_CHECK(!copy.IsAllocated(node));
                    POE_CHECK(Tree::AllocatePath(data, copy, {node}, 100, {}).ok == unlocked);
                    if (unlocked) {
                        ++dependent;
                        POE_CHECK(Tree::RefundDependents(data, copy, id) == std::vector<std::uint32_t>{ node });
                        POE_CHECK(!Tree::RefundNode(data, copy, id, 100, {}).ok);
                        POE_CHECK(!Tree::RefundAll(data, copy, true, 100, {}).ok);
                        POE_CHECK(copy.choiceSelections == state.choiceSelections);
                        RoundTrip(data, copy);
                    }
                }
            }
            if (id == 635) {
                for (const auto hint : hints) {
                    POE_CHECK(Tree::ComputeShortestPath(data, state, hint).empty());
                    POE_CHECK(!Tree::AllocatePath(data, state, {hint}, 100, {}).ok);
                }
                for (auto branch : branches) {
                    const bool expected = answers.effectByBranch.at(branch) == effect;
                    auto copy = state;
                    POE_CHECK(!Tree::ComputeShortestPath(data, state, branch).empty() == expected);
                    POE_CHECK(Tree::AllocatePath(data, copy, {branch}, 100, {}).ok == expected);
                    if (expected) {
                        ++available;
                        POE_CHECK(!Tree::RefundNode(data, copy, id, 100, {}).ok);
                    }
                }
                for (unsigned mask = 0; mask < 4096; ++mask) {
                    auto copy = state;
                    bool expected = true;
                    for (unsigned i = 0; i < branches.size(); ++i) {
                        if (!(mask & (1u << i))) continue;
                        const auto branch = branches[i];
                        copy.allocatedNodes.push_back(branch);
                        expected &= answers.effectByBranch.at(branch) == effect;
                    }
                    std::ranges::sort(copy.allocatedNodes);
                    const bool valid = Tree::ValidateLoadedTree(data, copy, 100, {}, 0);
                    POE_CHECK(valid == expected);
                    subsets += valid;
                }
            }
            // The real game fixture uses free refunds. Repeat all choices with paid
            // refunds here, including an enabled persistent skill where applicable.
            Config paid;
            paid.freePassiveRefund = false;
            paid.ascendancyRefundCost = 7;
            const auto cost = Tree::GetRefundNodeCost(data, state, id, 100, paid);
            POE_CHECK(cost == (parent->freeAlloc ? 0u : paid.ascendancyRefundCost));
            auto paidCopy = state;
            if (cost) {
                const auto before = Encode(paidCopy);
                auto refused = Tree::RefundNode(data, paidCopy, id, 100, paid, cost - 1);
                POE_CHECK(!refused.ok && refused.regretOrbsConsumed == 0);
                POE_CHECK(Encode(paidCopy).records == before.records);
            }
            const auto accepted = Tree::RefundNode(data, paidCopy, id, 100, paid, cost);
            POE_CHECK(accepted.ok && accepted.regretOrbsConsumed == cost);
            const auto again = Tree::RefundNode(data, paidCopy, id, 100, paid, cost);
            POE_CHECK(!again.ok && again.regretOrbsConsumed == 0);
            POE_CHECK(Tree::RefundNode(data, state, id, 100, {}).ok);
            POE_CHECK(Encode(paidCopy).records == Encode(state).records);
            POE_CHECK(!state.choiceSelections.contains(id) && !state.enabledGrantedSkills.contains(id));
            verifyEffects(state, id, effect);
            if (selected->grantSkill) {
                const auto withdrawn = BuildGrantedSkills(data, state, 90);
                POE_CHECK(!FindGrantedSkill(withdrawn, selected->grantSkill->id));
            }
        }
    }
    POE_CHECK(matches == 47 && available == 12 && subsets == 48 && dependent == 4);
    POE_CHECK(grants == 27 && granted.size() == 26 && ready == 5 && wards == 4 && flasks == 5);
    const auto* hub = data.FindHubOptions(34566);
    POE_CHECK(hub && hub->size() == 3);
    for (const auto id : *hub) {
        auto state = Start(data, data.FindNode(id)->ascendancyId);
        const auto path = Tree::ComputeShortestPath(data, state, id);
        POE_CHECK(!path.empty());
        auto duplicate = path;
        duplicate.insert(duplicate.begin(), {34566, 34566});
        const auto before = state.allocatedNodes;
        POE_CHECK(!Tree::AllocatePath(data, state, duplicate, 100, {}, 0, {}, Pick(data, path, false)).ok);
        POE_CHECK(state.allocatedNodes == before);
        POE_CHECK(Tree::AllocatePath(data, state, path, 100, {}, 0, {}, Pick(data, path, false)).ok);
        POE_CHECK(!state.IsAllocated(34566));
        for (const auto other : *hub) if (other != id) {
            POE_CHECK(!Tree::AllocatePath(data, state, {other}, 100, {}).ok);
        }
        RoundTrip(data, state);
    }
    for (const auto& cls : data.Classes()) {
        for (const auto stone : stones) {
            PassiveTreeState state;
            POE_CHECK(Tree::SelectClass(data, state, cls.id).ok);
            const auto path = Tree::ComputeShortestPath(data, state, stone);
            POE_CHECK(!path.empty() && path.back() == stone);
            POE_CHECK(Tree::AllocatePath(data, state, path, 100, {}, 0, Pick(data, path, true)).ok);
            POE_CHECK(Tree::ValidateLoadedTree(data, state, 100, {}, 0));
            POE_CHECK(Tree::RefundNode(data, state, stone, 100, {}).ok);
            ++paths;
        }
    }
    std::cout << "choices " << matches << "/705, warlords " << available << "/36, subsets " << subsets
              << "/12288, hints " << hints.size() << ", starts " << dependent << ", old hub " << hub->size()
              << ", keystone paths " << paths << ", grants " << grants << ", skills " << granted.size()
              << ", executable " << ready << " + Into the Breach, starter paths 3, combat paths " << combatPaths
              << ", first passives 311, allocation and refund paths 310, featured ascendancies 7" << '\n';
    return 0;
}

// 1.0 비교본은 정식 팩과 분리되어 있으므로 명시적으로 전달됐을 때만 실물을 검사한다.
int CheckChoiceTree(const std::filesystem::path& source)
{
    std::ifstream in(source, std::ios::binary);
    POE_CHECK(in.good());
    const auto root = json::parse(in);
    POE_CHECK(!root.contains("core"));
    return CheckChoiceTreeData(root, Gems());
}
