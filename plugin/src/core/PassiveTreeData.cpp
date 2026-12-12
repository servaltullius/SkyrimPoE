#include "core/PassiveTreeData.h"
#include "core/TreeVersion.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <unordered_set>

namespace SkyrimPoE::Core
{
    namespace
    {
        using json = nlohmann::json;

        void SetError(std::string* out, std::string msg)
        {
            if (out) {
                *out = std::move(msg);
            }
        }

        bool IsContentId(std::string_view id, std::string_view prefix)
        {
            return id.starts_with(prefix) && id.size() > prefix.size() && id.size() <= 64 &&
                id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789._") ==
                    std::string_view::npos;
        }

        std::uint32_t ReadId(const json& value)
        {
            if (!value.is_number_unsigned() || value == 0 ||
                value.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
                throw std::runtime_error("Invalid passive node or effect ID");
            }
            return value.get<std::uint32_t>();
        }

        std::vector<std::uint32_t> ReadEdges(const json& source)
        {
            if (!source.is_array()) throw std::runtime_error("Invalid passive edge list");
            std::vector<std::uint32_t> edges;
            edges.reserve(source.size());
            for (const auto& value : source) {
                const auto id = ReadId(value);
                if (std::ranges::find(edges, id) != edges.end()) throw std::runtime_error("Duplicate passive edge");
                edges.push_back(id);
            }
            return edges;
        }

        void ReadChoiceFields(const json& src, PassiveNodeDef& node, const std::vector<PassiveClassDef>& classes)
        {
            const auto fail = [&](const std::string& reason) {
                throw std::runtime_error(reason + " at node " + std::to_string(node.id));
            };
            node.unlockAscendancy = src.value("unlockAscendancy", std::string{});
            const auto grantFrom = [&](const json& grant) {
                PassiveSkillGrant skill;
                skill.id = grant.at("id").get<std::string>();
                skill.name = grant.at("name").get<std::string>();
                skill.nameKo = grant.value("nameKo", skill.name);
                skill.descriptionKo = grant.value("descriptionKo", grant.value("description", std::string{}));
                if (grant.contains("weaponRequirement") && !grant.at("weaponRequirement").is_null()) {
                    skill.weaponRequirement = grant.at("weaponRequirement").get<std::string>();
                }
                if (grant.at("requirements") != json::array({0, 0, 0})) {
                    fail("Unrecognized granted skill requirements");
                }
                skill.active = grant.at("active").get<std::string>();
                skill.activation = grant.at("activation").get<std::string>();
                skill.gem = grant.at("gem").get<std::string>();
                skill.additional = grant.at("additional").get<std::vector<std::string>>();
                skill.statSets = grant.at("statSets").get<std::vector<std::string>>();
                if (skill.id.empty() || skill.active.empty() || skill.name.empty() || skill.gem.empty() ||
                    skill.statSets.empty() || (skill.activation != "manual" && skill.activation != "builtIn" &&
                        skill.activation != "persistent")) fail("Invalid skill grant");
                return skill;
            };
            if (src.contains("grantSkill")) {
                if (node.id != 50098 || node.ascendancyId != "asc.AcolyteofChayula" ||
                    node.kind != PassiveNodeKind::Notable || node.deferred || src.contains("choiceEffects") ||
                    src.contains("choiceHintFor") || src.contains("requiresChoice")) fail("Invalid direct grant");
                node.directGrant.emplace();
                node.directGrant->effectId = node.id;
                node.directGrant->deferred = false;
                node.directGrant->grantSkill = grantFrom(src.at("grantSkill"));
                if (node.directGrant->grantSkill->id != "IntoTheBreachPlayer") fail("Invalid Waking Dream skill");
            }
            if (!src.contains("choiceEffects") && !src.contains("requiresChoice") &&
                !src.contains("choiceHintFor")) return;
            if (node.ascendancyId.empty() || node.isMultipleChoice || node.isMultipleChoiceOption ||
                !node.alias.empty() || !node.attrOptions.empty() || !node.variants.empty() ||
                (node.kind != PassiveNodeKind::Notable && node.kind != PassiveNodeKind::Normal)) {
                fail("Unexpected choice node kind");
            }
            if (src.contains("choiceHintFor")) {
                if (src.contains("requiresChoice") || src.contains("choiceEffects") || node.grantedPassivePoints ||
                    node.grantsClassStart >= 0 || node.jewelSocket) fail("Conflicting choice hint");
                node.choiceHintFor = ReadId(src.at("choiceHintFor"));
                return;
            }
            if (src.contains("requiresChoice")) {
                const auto& gates = src.at("requiresChoice");
                if (!gates.is_array() || gates.empty()) fail("Invalid choice requirements");
                std::unordered_set<std::uint32_t> seen;
                for (const auto& gate : gates) {
                    const auto parent = ReadId(gate.at("nodeId"));
                    if (!seen.insert(parent).second) fail("Duplicate or contradictory choice requirement");
                    node.requiresChoice.push_back({ parent, ReadId(gate.at("effectId")) });
                }
            }
            if (!src.contains("choiceEffects")) return;
            const auto& options = src.at("choiceEffects");
            if (!options.is_array() || options.size() < 2) fail("Missing choice alternatives");
            for (const auto& option : options) {
                PassiveChoiceEffect effect;
                effect.effectId = ReadId(option.at("effectId"));
                if (node.FindChoiceEffect(effect.effectId)) fail("Duplicate choice effect");
                effect.name = option.value("name", node.name);
                effect.stats = option.value("stats", node.stats);
                effect.deferred = option.value("deferred", true);
                if (effect.deferred) effect.deferredReason = option.value("deferredReason", "");
                effect.grantedPassivePoints = node.grantedPassivePoints;
                if (option.contains("grantPts")) {
                    const auto& amount = option.at("grantPts");
                    if (!amount.is_number_unsigned() || amount.get<std::uint64_t>() > 255) fail("Invalid point grant");
                    effect.grantedPassivePoints = amount.get<std::uint32_t>();
                }
                if (option.contains("grantStart")) fail("Expected class content ID");
                if (option.contains("grantStartClass")) {
                    const auto& key = option.at("grantStartClass").get_ref<const std::string&>();
                    const auto cls = std::ranges::find(classes, key, &PassiveClassDef::contentId);
                    if (cls == classes.end()) fail("Unknown class start " + key);
                    effect.grantsClassStart = cls->id;
                } else if (node.grantsClassStart >= 0) {
                    effect.grantsClassStart = static_cast<std::uint8_t>(node.grantsClassStart);
                }
                if (option.contains("grantSkill")) {
                    effect.grantSkill = grantFrom(option.at("grantSkill"));
                    if (node.id == 30726 && effect.effectId == 19496) {
                        const auto& values = option.at("statValues");
                        if (values.size() != 2 || values.at("weaponmaster_trigger_buried_blade_once_every_X_meters_squared_of_slam_area") != 250 ||
                            values.at("weaponmaster_skills_can_only_trigger_up_to_X_buried_blades") != 5) {
                            fail("Unexpected blade pillar trigger");
                        }
                    }
                    if (node.id == 15622) {
                        const auto& values = option.at("statValues");
                        if (values.size() != 4 ||
                            values.at("ward_+_per_armour_and_evasion_rating_on_body_armour") != 1 ||
                            values.at("ward_+_per_maximum_energy_shield_on_body_armour") != 2 ||
                            values.at("infilitrator_stolen_kalguuran_skill_no_reservation") != 1 ||
                            values.at("infilitrator_stolen_kalguuran_skill_ward_cost_efficiency_+%") != 100) {
                            fail("Unexpected Infiltrator skill cost modifier");
                        }
                    }
                }
                node.choiceEffects.push_back(std::move(effect));
            }
        }

        void ValidateChoiceGraph(const std::unordered_map<std::uint32_t, PassiveNodeDef>& nodes,
            const std::unordered_set<std::string>& ascendancies, const std::vector<PassiveClassDef>& classes)
        {
            const auto checkKind = [&](std::uint32_t id, PassiveNodeKind expected) -> const PassiveNodeDef& {
                const auto it = nodes.find(id);
                if (it == nodes.end() || it->second.kind != expected)
                    throw std::runtime_error("Invalid passive start " + std::to_string(id));
                return it->second;
            };
            for (const auto& cls : classes) {
                (void)checkKind(cls.startNodeId, PassiveNodeKind::ClassStart);
                for (const auto id : cls.startNeighbors) {
                    const auto it = nodes.find(id);
                    if (it == nodes.end() || !it->second.ascendancyId.empty() || it->second.choiceHintFor ||
                        it->second.kind == PassiveNodeKind::ClassStart || it->second.kind == PassiveNodeKind::AscendancyStart)
                        throw std::runtime_error("Invalid passive class neighbor " + std::to_string(id));
                }
                for (const auto& asc : cls.ascendancies) {
                    const auto& start = checkKind(asc.startNodeId, PassiveNodeKind::AscendancyStart);
                    if (start.ascendancyId != asc.id) throw std::runtime_error("Mismatched start for " + asc.id);
                }
            }
            std::unordered_set<std::uint32_t> effectIds;
            std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> dependents;
            std::unordered_map<std::uint32_t, std::size_t> pending;
            std::vector<std::uint32_t> ready;
            for (const auto& [id, node] : nodes) {
                for (const auto to : node.adjacency) {
                    const auto it = nodes.find(to);
                    if (id == to || it == nodes.end() || it->second.ascendancyId != node.ascendancyId ||
                        std::ranges::find(it->second.adjacency, id) == it->second.adjacency.end())
                        throw std::runtime_error("Invalid adjacency at node " + std::to_string(id));
                }
                if (node.isMultipleChoiceOption != (node.choiceParentId != 0) ||
                    (node.isMultipleChoiceOption && (node.isMultipleChoice || !nodes.contains(node.choiceParentId) ||
                        !nodes.at(node.choiceParentId).isMultipleChoice ||
                        std::ranges::find(node.adjacency, node.choiceParentId) == node.adjacency.end())))
                    throw std::runtime_error("Invalid legacy choice parent at node " + std::to_string(id));
                if ((!node.unlockAscendancy.empty() && !ascendancies.contains(node.unlockAscendancy)) ||
                    (!node.ascendancyId.empty() && !ascendancies.contains(node.ascendancyId))) {
                    throw std::runtime_error("Unknown ascendancy at node " + std::to_string(id));
                }
                for (const auto& choice : node.choiceEffects) {
                    if (nodes.contains(choice.effectId) || !effectIds.insert(choice.effectId).second) {
                        throw std::runtime_error("Ambiguous choice effect ID " + std::to_string(choice.effectId));
                    }
                }
                const auto require = [&](std::uint32_t parent, std::uint32_t effect, bool hint = false) {
                    const auto it = nodes.find(parent);
                    if (it == nodes.end() || it->second.choiceHintFor ||
                        ((effect || hint) && (it->second.ascendancyId != node.ascendancyId ||
                            it->second.choiceEffects.empty() || (effect && !it->second.FindChoiceEffect(effect))))) {
                        throw std::runtime_error("Invalid prerequisite at node " + std::to_string(id));
                    }
                    dependents[parent].push_back(id);
                    ++pending[id];
                };
                for (auto other : node.unlock) require(other, 0);
                for (const auto& gate : node.requiresChoice) require(gate.nodeId, gate.effectId);
                if (node.choiceHintFor) require(node.choiceHintFor, 0, true);
                if (!pending.contains(id)) ready.push_back(id);
            }
            // 선행 관계만 정렬한다. 양방향으로 연결된 실제 트리의 선은 순환 검사의 대상이 아니다.
            for (std::size_t i = 0; i < ready.size(); ++i) {
                const auto it = dependents.find(ready[i]);
                if (it == dependents.end()) continue;
                for (const auto child : it->second) {
                    if (--pending.at(child) == 0) ready.push_back(child);
                }
            }
            if (ready.size() != nodes.size()) throw std::runtime_error("Cyclic passive prerequisites");
        }

        PassiveAscendancyDef ReadAscendancy(const json& entry, std::uint8_t classId,
            std::uint32_t generation, std::unordered_set<std::string>& seenIds, bool choiceRules)
        {
            PassiveAscendancyDef asc;
            asc.id = entry.at("id").get<std::string>();
            asc.contentId = generation == 0 && !asc.id.starts_with("asc.") ? "asc." + asc.id : asc.id;
            if (!IsContentId(asc.contentId, "asc.") || !seenIds.insert(asc.contentId).second) {
                throw std::runtime_error("Invalid or duplicate ascendancy content ID: " + asc.contentId);
            }
            asc.name = entry.value("name", asc.id);
            asc.classId = classId;
            asc.startNodeId = choiceRules ? ReadId(entry.at("startNodeId")) : entry.value("startNodeId", 0u);
            return asc;
        }
    }

    bool PassiveTreeData::LoadFromFile(const std::filesystem::path& path, std::string* errorOut)
    {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) {
            SetError(errorOut, "Failed to open passive tree file: " + path.string());
            return false;
        }
        std::ostringstream oss;
        oss << ifs.rdbuf();
        return LoadFromJsonString(oss.str(), errorOut);
    }

    bool PassiveTreeData::LoadFromJsonString(std::string_view jsonText, std::string* errorOut)
    {
        try {
            const json root = json::parse(jsonText);
            if (!root.is_object() || !root.contains("classes") || !root.contains("nodes")) {
                SetError(errorOut, "Passive tree JSON missing required 'classes' or 'nodes'.");
                return false;
            }

            if (root.contains("meta") && root.at("meta").contains("contentGeneration")) {
                const auto& value = root.at("meta").at("contentGeneration");
                if (!value.is_number_unsigned() || value.get<std::uint64_t>() > 1)
                    throw std::runtime_error("Unsupported passive generation");
            }
            const auto generation = root.contains("meta") ? root.at("meta").value("contentGeneration", 0u) : 0u;
            const bool choiceRules = generation == 1 &&
                UsesTreeChoices(generation, root.at("meta").value("gameVersion", std::string{}));
            const auto& classes = root.at("classes");
            if (!classes.is_array() || classes.empty() ||
                classes.size() > std::numeric_limits<std::uint8_t>::max() + 1u) {
                SetError(errorOut, "Passive tree JSON must define a non-empty class array with byte-sized IDs.");
                return false;
            }
            std::vector<PassiveClassDef> nextClasses;
            std::unordered_set<std::string> classIds;
            std::unordered_set<std::string> ascendancyIds;
            for (const auto& cj : classes) {
                PassiveClassDef cls;
                const auto& id = cj.at("id");
                if (!id.is_number_integer() || id.get<std::uint64_t>() >= classes.size()) {
                    SetError(errorOut, "Passive tree JSON class IDs must be contiguous from zero.");
                    return false;
                }
                cls.id = id.get<std::uint8_t>();
                cls.name = cj.value("name", std::string{});
                cls.contentId = generation == 0 ? cj.value("contentId", "cls." + cls.name)
                                                : cj.at("contentId").get<std::string>();
                if (!IsContentId(cls.contentId, "cls.") || !classIds.insert(cls.contentId).second) {
                    SetError(errorOut, "Invalid or duplicate class content ID: " + cls.contentId);
                    return false;
                }
                cls.baseStr = cj.value("baseStr", 20u);
                cls.baseDex = cj.value("baseDex", 20u);
                cls.baseInt = cj.value("baseInt", 20u);
                cls.startNodeId = choiceRules ? ReadId(cj.at("startNodeId")) : cj.value("startNodeId", 0u);
                if (choiceRules && cj.contains("startNeighbors")) {
                    cls.startNeighbors = ReadEdges(cj.at("startNeighbors"));
                } else if (cj.contains("startNeighbors") && cj["startNeighbors"].is_array()) {
                    for (const auto& nb : cj["startNeighbors"]) {
                        cls.startNeighbors.push_back(nb.get<std::uint32_t>());
                    }
                }
                if (cj.contains("ascendancies") && cj["ascendancies"].is_array()) {
                    for (const auto& aj : cj["ascendancies"]) {
                        auto asc = ReadAscendancy(aj, cls.id, generation, ascendancyIds, choiceRules);
                        if (aj.contains("replacements")) {
                            for (const auto& rj : aj.at("replacements")) {
                                auto replacement = ReadAscendancy(rj, cls.id, generation, ascendancyIds, choiceRules);
                                if (replacement.startNodeId != asc.startNodeId) {
                                    throw std::runtime_error("Replacement start differs from " + asc.contentId);
                                }
                                asc.replacements.push_back(std::move(replacement));
                            }
                        }
                        cls.ascendancies.push_back(std::move(asc));
                    }
                }
                nextClasses.push_back(std::move(cls));
            }

            std::sort(nextClasses.begin(), nextClasses.end(),
                [](const PassiveClassDef& a, const PassiveClassDef& b) { return a.id < b.id; });
            for (std::size_t i = 0; i < nextClasses.size(); ++i) {
                if (nextClasses[i].id != i) {
                    SetError(errorOut, "Passive tree JSON class IDs must be contiguous from zero.");
                    return false;
                }
            }

            std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> nextGroupNotables;
            if (root.contains("masteryGroups") && root["masteryGroups"].is_object()) {
                for (const auto& [gStr, arr] : root["masteryGroups"].items()) {
                    const auto gId = static_cast<std::uint32_t>(std::stoul(gStr));
                    auto& vec = nextGroupNotables[gId];
                    if (arr.is_array()) {
                        for (const auto& v : arr) {
                            vec.push_back(v.get<std::uint32_t>());
                        }
                    }
                }
            }

            std::unordered_map<std::uint32_t, PassiveMasteryEffectDef> nextEffects;
            if (root.contains("masteryEffects") && root["masteryEffects"].is_object()) {
                nextEffects.reserve(root["masteryEffects"].size());
                for (const auto& [eStr, ej] : root["masteryEffects"].items()) {
                    PassiveMasteryEffectDef eff;
                    eff.id = ej.value("id", static_cast<std::uint32_t>(std::stoul(eStr)));
                    if (ej.contains("stats") && ej["stats"].is_array()) {
                        for (const auto& s : ej["stats"]) {
                            if (s.is_string()) {
                                eff.stats.push_back(s.get<std::string>());
                            }
                        }
                    }
                    nextEffects.emplace(eff.id, std::move(eff));
                }
            }

            std::unordered_map<std::uint32_t, PassiveNodeDef> nextNodes;
            std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> nextHubOptions;
            const auto& nodesArr = root.at("nodes");
            if (!nodesArr.is_array() || nodesArr.empty()) {
                SetError(errorOut, "Passive tree JSON 'nodes' must be a non-empty array.");
                return false;
            }
            nextNodes.reserve(nodesArr.size());

            for (const auto& nj : nodesArr) {
                PassiveNodeDef node;
                node.id = choiceRules ? ReadId(nj.at("id")) : nj.value("id", 0u);
                const auto& kind = nj.at("k");
                if (!kind.is_number_integer() ||
                    kind.get<std::uint64_t>() > static_cast<std::uint64_t>(PassiveNodeKind::Attribute)) {
                    SetError(errorOut, "Unknown passive node kind at node " + std::to_string(node.id));
                    return false;
                }
                if (node.id == 0) {
                    continue;
                }
                node.kind = static_cast<PassiveNodeKind>(kind.get<std::uint8_t>());
                node.groupId = nj.value("g", 0u);
                node.name = nj.value("name", std::string{});
                node.ascendancyId = nj.value("asc", std::string{});
                node.isMultipleChoice = nj.value("mc", false);
                node.isMultipleChoiceOption = nj.value("mco", false);
                if (choiceRules) {
                    if (nj.contains("grantPts") && (!nj.at("grantPts").is_number_unsigned() ||
                        nj.at("grantPts").get<std::uint64_t>() > 255)) throw std::runtime_error("Invalid passive point grant");
                    if (nj.contains("grantStart") && (!nj.at("grantStart").is_number_unsigned() ||
                        nj.at("grantStart").get<std::uint64_t>() >= nextClasses.size() ||
                        nj.at("grantStart").get<std::uint64_t>() > 127)) throw std::runtime_error("Invalid passive class grant");
                }
                node.choiceParentId = choiceRules && nj.contains("mcParent") ? ReadId(nj.at("mcParent")) : nj.value("mcParent", 0u);
                node.grantedPassivePoints = nj.value("grantPts", 0u);
                node.grantsClassStart = static_cast<std::int8_t>(nj.value("grantStart", -1));
                node.deferred = nj.value("deferred", false);
                node.unlock = choiceRules && nj.contains("unlock") ? ReadEdges(nj.at("unlock")) :
                    nj.value("unlock", std::vector<std::uint32_t>{});
                node.freeAlloc = nj.value("freeAlloc", false);
                node.jewelSocket = nj.value("jewelSocket", false);
                node.alias = nj.value("alias", std::string{});
                if (nj.contains("attrOptions")) {
                    for (const auto& option : nj.at("attrOptions")) {
                        const auto optionId = choiceRules ? ReadId(option.at("id")) : option.at("id").get<std::uint32_t>();
                        if (optionId == 0 || node.FindAttributeOption(optionId)) {
                            throw std::runtime_error("Invalid attribute option at node " + std::to_string(node.id));
                        }
                        node.attrOptions.push_back({ { option.at("name").get<std::string>(),
                            option.at("stats").get<std::vector<std::string>>() }, optionId });
                    }
                }
                if (node.kind == PassiveNodeKind::Attribute && node.attrOptions.empty()) {
                    throw std::runtime_error("Missing attribute options at node " + std::to_string(node.id));
                }
                if (nj.contains("variants")) {
                    for (const auto& [id, variant] : nj.at("variants").items()) {
                        node.variants.emplace(id, PassiveNodeVariant{
                            { variant.at("name").get<std::string>(), variant.at("stats").get<std::vector<std::string>>() },
                            variant.value("sourceId", 0u), variant.value("asc", std::string{}) });
                    }
                }

                if (choiceRules && nj.contains("adj")) {
                    node.adjacency = ReadEdges(nj.at("adj"));
                } else if (nj.contains("adj") && nj["adj"].is_array()) {
                    node.adjacency.reserve(nj["adj"].size());
                    for (const auto& nb : nj["adj"]) {
                        node.adjacency.push_back(nb.get<std::uint32_t>());
                    }
                }
                if (nj.contains("stats") && nj["stats"].is_array()) {
                    node.stats.reserve(nj["stats"].size());
                    for (const auto& s : nj["stats"]) {
                        if (s.is_string()) {
                            node.stats.push_back(s.get<std::string>());
                        }
                    }
                }
                if (nj.contains("effects") && nj["effects"].is_array()) {
                    node.masteryEffectIds.reserve(nj["effects"].size());
                    for (const auto& eid : nj["effects"]) {
                        node.masteryEffectIds.push_back(eid.get<std::uint32_t>());
                    }
                }
                if (node.isMultipleChoiceOption && node.choiceParentId != 0) {
                    nextHubOptions[node.choiceParentId].push_back(node.id);
                }
                if (choiceRules) {
                    ReadChoiceFields(nj, node, nextClasses);
                } else if (nj.contains("choiceEffects") || nj.contains("choiceHintFor") || nj.contains("requiresChoice") ||
                    nj.contains("grantSkill")) {
                    throw std::runtime_error("Passive choice fields require a 1.0 tree");
                }
                if (!nextNodes.emplace(node.id, std::move(node)).second) {
                    throw std::runtime_error("Duplicate passive node ID " + std::to_string(node.id));
                }
            }

            if (choiceRules) ValidateChoiceGraph(nextNodes, ascendancyIds, nextClasses);
            auto nextGrants = choiceRules ? ReadGrantedSkills(root, nextNodes) : GrantedSkillCatalog{};
            grants_ = std::move(nextGrants);
            choiceRules_ = choiceRules;
            classes_ = std::move(nextClasses);
            groupNotables_ = std::move(nextGroupNotables);
            masteryEffects_ = std::move(nextEffects);
            nodes_ = std::move(nextNodes);
            hubOptions_ = std::move(nextHubOptions);
            for (auto& [hid, opts] : hubOptions_) {
                std::sort(opts.begin(), opts.end());
            }
            generation_ = generation;
            loaded_ = true;
            return true;
        } catch (const std::exception& e) {
            SetError(errorOut, std::string("PassiveTreeData parse error: ") + e.what());
            return false;
        }
    }

    const PassiveClassDef* PassiveTreeData::FindClass(std::uint8_t classId) const noexcept
    {
        if (classId >= classes_.size()) {
            return nullptr;
        }
        return &classes_[classId];
    }

    const PassiveClassDef* PassiveTreeData::FindClassByName(std::string_view name) const noexcept
    {
        for (const auto& cls : classes_) {
            if (cls.name == name) {
                return &cls;
            }
        }
        return nullptr;
    }

    const PassiveClassDef* PassiveTreeData::FindClassByContentId(std::string_view id) const noexcept
    {
        const auto found = std::ranges::find(classes_, id, &PassiveClassDef::contentId);
        return found != classes_.end() ? &*found : nullptr;
    }

    const PassiveAscendancyDef* PassiveTreeData::FindAscendancy(std::string_view ascId) const noexcept
    {
        for (const auto& cls : classes_) {
            for (const auto& asc : cls.ascendancies) {
                if (asc.id == ascId || asc.contentId == ascId) {
                    return &asc;
                }
                const auto found = std::ranges::find(asc.replacements, ascId, &PassiveAscendancyDef::contentId);
                if (found != asc.replacements.end()) {
                    return &*found;
                }
            }
        }
        return nullptr;
    }

    const PassiveAttributeOption* PassiveNodeDef::FindAttributeOption(std::uint32_t optionId) const noexcept
    {
        const auto found = std::ranges::find(attrOptions, optionId, &PassiveAttributeOption::id);
        return found != attrOptions.end() ? &*found : nullptr;
    }

    const PassiveChoiceEffect* PassiveNodeDef::FindChoiceEffect(std::uint32_t effectId) const noexcept
    {
        const auto found = std::ranges::find(choiceEffects, effectId, &PassiveChoiceEffect::effectId);
        return found != choiceEffects.end() ? &*found : nullptr;
    }

    const PassiveNodeDef* PassiveTreeData::FindNode(std::uint32_t nodeId) const noexcept
    {
        const auto it = nodes_.find(nodeId);
        return (it != nodes_.end()) ? &it->second : nullptr;
    }

    const PassiveMasteryEffectDef* PassiveTreeData::FindMasteryEffect(std::uint32_t effectId) const noexcept
    {
        const auto it = masteryEffects_.find(effectId);
        return (it != masteryEffects_.end()) ? &it->second : nullptr;
    }

    const std::vector<std::uint32_t>* PassiveTreeData::FindGroupNotables(std::uint32_t groupId) const noexcept
    {
        const auto it = groupNotables_.find(groupId);
        return (it != groupNotables_.end()) ? &it->second : nullptr;
    }

    const std::vector<std::uint32_t>* PassiveTreeData::FindHubOptions(std::uint32_t hubNodeId) const noexcept
    {
        const auto it = hubOptions_.find(hubNodeId);
        return (it != hubOptions_.end()) ? &it->second : nullptr;
    }
}
