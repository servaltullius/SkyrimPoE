#pragma once

#include "core/GrantedSkills.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace SkyrimPoE::Core
{
    enum class PassiveNodeKind : std::uint8_t
    {
        Normal = 0,
        Notable = 1,
        Keystone = 2,
        Mastery = 3,
        Socket = 4,
        ClassStart = 5,
        AscendancyStart = 6,
        Attribute = 7
    };

    struct PassiveAscendancyDef
    {
        std::string id;
        std::string contentId;
        std::string name;  // 표시명 (예: "Warden", "Juggernaut")
        std::uint8_t classId = 0;
        std::uint32_t startNodeId = 0;
        std::vector<PassiveAscendancyDef> replacements;
    };

    struct PassiveClassDef
    {
        std::uint8_t id = 0;
        std::string contentId;
        std::string name;
        std::uint32_t baseStr = 20;
        std::uint32_t baseDex = 20;
        std::uint32_t baseInt = 20;
        std::uint32_t startNodeId = 0;
        std::vector<std::uint32_t> startNeighbors;
        std::vector<PassiveAscendancyDef> ascendancies;
    };

    struct PassiveNodeText
    {
        std::string name;
        std::vector<std::string> stats;
    };

    struct PassiveAttributeOption : PassiveNodeText
    {
        std::uint32_t id = 0;
    };

    struct PassiveNodeVariant : PassiveNodeText
    {
        std::uint32_t sourceId = 0;
        std::string ascendancyId;
    };

    // 1.0의 선택은 부모의 표시와 효과를 대체한다. 0점 허브(mc)의 자식은 기존처럼 정점이다.
    struct PassiveSkillGrant
    {
        std::string id;
        std::string name;
        std::string nameKo;
        std::string descriptionKo;
        std::string weaponRequirement;
        std::string active;
        std::string activation;
        std::string gem;
        std::vector<std::string> additional;
        std::vector<std::string> statSets;
    };

    struct PassiveChoiceEffect : PassiveNodeText
    {
        std::uint32_t effectId = 0;
        bool deferred = true;
        std::string deferredReason;
        std::uint32_t grantedPassivePoints = 0;
        std::optional<std::uint8_t> grantsClassStart;
        std::optional<PassiveSkillGrant> grantSkill;
    };

    struct PassiveChoiceRequirement
    {
        std::uint32_t nodeId;
        std::uint32_t effectId;
    };

    struct PassiveNodeDef
    {
        std::uint32_t id = 0;
        PassiveNodeKind kind = PassiveNodeKind::Normal;
        std::uint32_t groupId = 0;
        std::string name;
        std::string ascendancyId;  // 비어 있으면 일반 트리
        std::vector<std::uint32_t> adjacency;  // 규칙 그래프 인접 목록 (classStart·mastery 제외)
        std::vector<std::string> stats;        // \n 분할 정규화된 영문 스탯 줄
        bool isMultipleChoice = false;
        bool isMultipleChoiceOption = false;
        std::uint32_t choiceParentId = 0;
        std::uint32_t grantedPassivePoints = 0;
        std::int8_t grantsClassStart = -1;     // Scion Ascendant Path of the ... (0..6, 없으면 -1)
        std::vector<std::uint32_t> masteryEffectIds;
        bool deferred = false;
        std::vector<PassiveAttributeOption> attrOptions;
        std::vector<std::uint32_t> unlock;
        bool freeAlloc = false;
        std::unordered_map<std::string, PassiveNodeVariant> variants;
        bool jewelSocket = false;
        std::string alias;
        std::vector<PassiveChoiceEffect> choiceEffects;
        // A grant on a node with no alternatives uses the node itself as source, never a choice or graph edge.
        std::optional<PassiveChoiceEffect> directGrant;
        std::vector<PassiveChoiceRequirement> requiresChoice;
        std::uint32_t choiceHintFor = 0;
        std::string unlockAscendancy;

        [[nodiscard]] const PassiveAttributeOption* FindAttributeOption(std::uint32_t optionId) const noexcept;
        [[nodiscard]] const PassiveChoiceEffect* FindChoiceEffect(std::uint32_t effectId) const noexcept;
    };

    struct PassiveMasteryEffectDef
    {
        std::uint32_t id = 0;
        std::vector<std::string> stats;
    };

    // tree.json 경량 로더(C++ 코어 전용: 좌표·원호·한글 필드는 스킵해 kDataLoaded 지연 최소화)
    class PassiveTreeData
    {
    public:
        bool LoadFromFile(const std::filesystem::path& path, std::string* errorOut = nullptr);
        bool LoadFromJsonString(std::string_view jsonText, std::string* errorOut = nullptr);

        [[nodiscard]] bool IsLoaded() const noexcept { return loaded_; }
        [[nodiscard]] std::uint32_t Generation() const noexcept { return generation_; }
        [[nodiscard]] bool UsesChoiceRules() const noexcept { return choiceRules_; }
        [[nodiscard]] const GrantedSkillCatalog& SkillCatalog() const noexcept { return grants_; }
        [[nodiscard]] const std::vector<PassiveClassDef>& Classes() const noexcept { return classes_; }
        [[nodiscard]] const PassiveClassDef* FindClass(std::uint8_t classId) const noexcept;
        [[nodiscard]] const PassiveClassDef* FindClassByName(std::string_view name) const noexcept;
        [[nodiscard]] const PassiveClassDef* FindClassByContentId(std::string_view id) const noexcept;
        [[nodiscard]] const PassiveAscendancyDef* FindAscendancy(std::string_view ascId) const noexcept;
        [[nodiscard]] const PassiveNodeDef* FindNode(std::uint32_t nodeId) const noexcept;
        [[nodiscard]] const PassiveMasteryEffectDef* FindMasteryEffect(std::uint32_t effectId) const noexcept;
        [[nodiscard]] const std::vector<std::uint32_t>* FindGroupNotables(std::uint32_t groupId) const noexcept;
        [[nodiscard]] const std::vector<std::uint32_t>* FindHubOptions(std::uint32_t hubNodeId) const noexcept;

        [[nodiscard]] std::size_t NodeCount() const noexcept { return nodes_.size(); }
        [[nodiscard]] std::size_t MasteryEffectCount() const noexcept { return masteryEffects_.size(); }
        [[nodiscard]] const std::unordered_map<std::uint32_t, PassiveNodeDef>& AllNodes() const noexcept { return nodes_; }

    private:
        bool loaded_ = false;
        bool choiceRules_ = false;
        std::uint32_t generation_ = 0;
        GrantedSkillCatalog grants_;
        std::vector<PassiveClassDef> classes_;
        std::unordered_map<std::uint32_t, PassiveNodeDef> nodes_;
        std::unordered_map<std::uint32_t, PassiveMasteryEffectDef> masteryEffects_;
        std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> groupNotables_;
        std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> hubOptions_;
    };
}
