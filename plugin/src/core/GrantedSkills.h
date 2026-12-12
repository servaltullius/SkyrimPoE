#pragma once

#include "core/Types.h"

#include <nlohmann/json_fwd.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace SkyrimPoE::Core
{
    class PassiveTreeData;
    struct StatSnapshot;
    struct GrantedAttackRoll
    {
        DamagePacket base;
        bool critical = false;
    };
    [[nodiscard]] GrantedAttackRoll RollGrantedAttack(double multiplier, const StatSnapshot& stats,
        double damageRoll01, double criticalRoll01) noexcept;
    struct PassiveTreeState;
    struct PassiveNodeDef;

    struct GrantedSkillSource
    {
        std::uint32_t nodeId = 0;
        std::uint32_t effectId = 0;
        bool operator==(const GrantedSkillSource&) const = default;
    };

    struct GrantedSkillCost
    {
        std::string resource;
        double amount = 0;
        bool perSecond = false;
        bool percent = false;
    };

    struct GrantedStatSet
    {
        std::string id;
        int baseMultiplier = 0;  // GGPK의 1/10000 가감치
        int spellCritChance = 0;
        int attackCritChance = 0;
        std::map<std::string, double, std::less<>> stats;

        [[nodiscard]] double Stat(std::string_view key, double fallback = 0.0) const noexcept;
        [[nodiscard]] bool Has(std::string_view key) const noexcept;
    };

    struct GrantedSubEffect
    {
        std::string id;
        bool isSupport = false;
        std::uint32_t cooldownMs = 0;
        std::uint32_t storedUses = 0;
        std::vector<GrantedSkillCost> costs;
        std::vector<GrantedStatSet> statSets;
    };

    // 전직이 소유하는 스킬은 장착 젬이 아니다. TREE 선택만 저장하고 이 계획은 로드 때 재구성한다.
    struct GrantedSkillPlan
    {
        std::string id;
        std::string name;
        std::string description;
        std::string activation;
        std::string weaponRequirement;
        std::uint8_t level = 1;
        std::uint8_t sockets = 0;
        std::uint32_t castTimeMs = 0;
        std::uint32_t cooldownMs = 0;
        std::uint32_t storedUses = 0;
        std::uint32_t reservation = 0;
        std::vector<GrantedSkillSource> sources;
        std::vector<GrantedSkillCost> costs;
        std::vector<GrantedStatSet> statSets;
        std::vector<GrantedSubEffect> additional;
        std::string reason;
        bool enabled = false;

        [[nodiscard]] bool Ready() const noexcept { return reason.empty() && !sources.empty() && !statSets.empty(); }
    };

    struct GrantedSkillCatalog
    {
        std::array<std::uint32_t, 20> requirements{};
        std::map<std::string, std::array<GrantedSkillPlan, 20>, std::less<>> skills;

        [[nodiscard]] std::uint8_t NaturalLevel(std::uint32_t exileLevel) const noexcept;
    };

    [[nodiscard]] GrantedSkillCatalog ReadGrantedSkills(
        const nlohmann::json& source, const std::unordered_map<std::uint32_t, PassiveNodeDef>& nodes);
    [[nodiscard]] const GrantedSkillPlan* FindGrantedSkill(
        std::span<const GrantedSkillPlan> skills, std::string_view id) noexcept;
    [[nodiscard]] bool SetGrantedSkillEnabled(const PassiveTreeData& data, PassiveTreeState& state,
        std::uint32_t exileLevel, GrantedSkillSource source, bool expected, bool enabled);
    [[nodiscard]] std::vector<GrantedSkillPlan> BuildGrantedSkills(
        const PassiveTreeData& tree, const PassiveTreeState& state, std::uint32_t exileLevel);
}
