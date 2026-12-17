#pragma once

#include "core/Types.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace SkyrimPoE::Core
{
    struct PoEConstants
    {
        double monsterDamageMult = 1.5;
    };

    struct ExpectedDefenseRow
    {
        std::uint32_t level = 1;
        double bestArmour = 0.0;
        double bestEvasion = 0.0;
        double bestEnergyShield = 0.0;
        double bestResistTier = 8.5;
    };

    struct ClassBase
    {
        std::string name;
        std::uint32_t baseStr = 20;
        std::uint32_t baseDex = 20;
        std::uint32_t baseInt = 20;
    };

    struct GemLevelData
    {
        std::uint8_t level = 1;
        std::uint8_t levelRequirement = 1;
        std::uint32_t reqStr = 0;
        std::uint32_t reqDex = 0;
        std::uint32_t reqInt = 0;
        double manaCost = 0.0;
        std::uint32_t manaCostPerMinute = 0;
        double manaMultiplier = 0.0;          // +20 -> ×1.20
        double costMultiplier = 1.0;          // PoE2 비용 배수(예: 1.5)
        double attackSpeedMultiplier = 0.0;   // +200 -> ×3.00
        double baseMultiplier = 1.0;
        double damageEffectiveness = 1.0;
        double critChance = 0.0;
        double cooldown = 0.0;
        std::optional<std::uint32_t> spiritCost;  // 액티브·버프·전령·메타 예약 비용(누락이면 젬 기본값, 0이면 무료 예약)
        std::uint32_t spiritReservationAddition = 0;  // 보조 젬의 고정 Spirit 예약 가산(예: Deadly Herald +20)
        std::unordered_map<std::string, double> stats;

        [[nodiscard]] double GetStat(const std::string& key, double fallback = 0.0) const;
    };

    struct StatSetLevelData
    {
        std::uint8_t level = 1;
        std::optional<double> baseMultiplier;
        std::optional<double> critChance;
        std::unordered_map<std::string, double> stats;

        [[nodiscard]] double GetStat(const std::string& key, double fallback = 0.0) const;
    };

    enum class DamageSourceRole : std::uint8_t
    {
        Primary = 0,
        OnProjectileImpact = 1,
        OnTerrainCollision = 2,
        OnChilledOrFrozenHit = 3,
        Secondary = 4
    };

    // 조건 문자열이 주입(Infusion / Infused) statSet인지 판별한다(대소문자 무시 "infusion" / "infused").
    [[nodiscard]] bool IsInfusionStatSetCondition(std::string_view condition) noexcept;

    // statSet 번호와 조건 문자열로부터 피해원 역할을 판별한다.
    [[nodiscard]] DamageSourceRole ClassifyStatSetRole(std::uint32_t statSetIndex, std::string_view condition) noexcept;

    struct SkillStatSetDefinition
    {
        std::uint32_t index = 1;
        std::string label;
        std::string condition;
        bool levelValuesIncludeConstants = false;
        std::unordered_set<std::string> baseFlags;
        std::unordered_map<std::string, double> constantStats;
        double baseEffectiveness = 1.0;
        double incrementalEffectiveness = 0.0;
        double damageIncrementalEffectiveness = 0.0;
        std::unordered_map<std::uint8_t, StatSetLevelData> levels;

        [[nodiscard]] const StatSetLevelData* GetLevel(std::uint8_t lv) const;
        [[nodiscard]] double GetConstantStat(const std::string& key, double fallback = 0.0) const;
        // PoB Modules/CalcTools.lua:138-206 buildSkillInstanceStats: 레벨 스탯 + 상수(같은 키 합산).
        // levelValuesIncludeConstants=true이면 상수를 다시 더하지 않는다.
        [[nodiscard]] std::unordered_map<std::string, double> BuildEffectiveStats(std::uint8_t lv) const;
        [[nodiscard]] double GetEffectiveStat(std::uint8_t lv, const std::string& key, double fallback = 0.0) const;
        [[nodiscard]] bool HasEffectiveStat(std::uint8_t lv, const std::string& key) const;
    };

    struct AdditionalSkillEffectDefinition
    {
        std::string grantedEffectId;
        std::string condition;
        bool isSupport = false;
        double castTime = 0.0;
        std::unordered_set<std::string> skillTypes;
        std::vector<std::string> requireSkillTypes;
        std::vector<std::string> excludeSkillTypes;
        std::vector<std::string> addSkillTypes;
        std::unordered_set<std::string> weaponTypes;
        std::unordered_map<std::uint8_t, GemLevelData> levels;
        std::vector<SkillStatSetDefinition> statSets;

        [[nodiscard]] const GemLevelData* GetLevel(std::uint8_t lv) const;
        [[nodiscard]] const SkillStatSetDefinition* FindStatSet(std::uint32_t index) const;
    };

    struct SkillEffectDefinition
    {
        std::string id;
        std::string name;
        std::string helpText;    // 세대 1 화면 설명 틀(GemHelp가 레벨 수치를 채움)
        std::uint8_t color = 0;  // 1=Str, 2=Dex, 3=Int
        bool isSupport = false;
        GemKind kind = GemKind::Unknown;
        std::string gemFamily;
        std::uint8_t naturalMaxLevel = static_cast<std::uint8_t>(kMaxGemLevel);
        std::uint32_t craftingTier = 0;
        double castTime = 0.0;
        std::uint32_t spiritCost = 0;
        std::unordered_set<std::string> skillTypes;
        std::vector<std::string> requireSkillTypes;  // RPN 표현식 (AND, OR, NOT 포함)
        std::vector<std::string> excludeSkillTypes;  // RPN 표현식
        std::vector<std::string> addSkillTypes;
        std::unordered_set<std::string> weaponTypes;
        std::unordered_map<std::string, double> constantStats;
        std::unordered_map<std::uint8_t, GemLevelData> levels;
        std::vector<SkillStatSetDefinition> statSets;
        std::vector<AdditionalSkillEffectDefinition> additionalEffects;

        // 발동 젬 전용(예: SupportCastOnCritTriggered)
        std::optional<std::vector<std::string>> triggeredRequireSkillTypes;
        std::optional<std::vector<std::string>> triggeredExcludeSkillTypes;
        std::vector<std::string> triggeredAddSkillTypes;
        std::unordered_map<std::uint8_t, GemLevelData> triggeredLevels;

        // 요구치는 보유 레벨에서만 검사한다. 효과·비용·점유는 공통으로 존재하는 계산 행을 쓴다.
        std::array<bool, 3> requiredAttributes{};  // 힘, 민첩, 지능
        [[nodiscard]] std::uint8_t CalculationLevel(
            std::uint8_t natural, const std::array<int, 3>& bonuses) const;
        [[nodiscard]] const GemLevelData* GetCalculationRow(std::uint8_t level) const;

        [[nodiscard]] const GemLevelData* GetLevel(std::uint8_t lv) const;
        [[nodiscard]] const GemLevelData* GetTriggeredLevel(std::uint8_t lv) const;
        [[nodiscard]] const SkillStatSetDefinition* FindStatSet(std::uint32_t index) const;
        [[nodiscard]] const AdditionalSkillEffectDefinition* FindAdditionalEffect(std::string_view grantedEffectId) const;
    };

    // PoB Modules/CalcTools.lua:doesTypeExpressionMatch와 동일한 RPN 스택 논리식 평가기.
    // checkTypes가 비어 있으면 조건이 없으므로 true를 반환한다.
    [[nodiscard]] bool DoesTypeExpressionMatch(
        const std::vector<std::string>& checkTypes,
        const std::unordered_set<std::string>& skillTypes);

    class DataPack
    {
    public:
        bool LoadFromFile(const std::filesystem::path& path, std::string* errorOut = nullptr);
        bool LoadFromJsonString(std::string_view jsonText, std::string* errorOut = nullptr);

        [[nodiscard]] bool IsLoaded() const noexcept { return loaded_; }
        [[nodiscard]] std::uint32_t Generation() const noexcept { return generation_; }
        [[nodiscard]] const PoEConstants& Constants() const noexcept { return constants_; }
        [[nodiscard]] double MonsterLife(std::uint32_t level) const noexcept;
        [[nodiscard]] double MonsterDamage(std::uint32_t level) const noexcept;
        [[nodiscard]] double MonsterAccuracy(std::uint32_t level) const noexcept;
        [[nodiscard]] double MapLevelLifeMult(std::uint32_t level) const noexcept;
        [[nodiscard]] const ExpectedDefenseRow& ExpectedDefense(std::uint32_t level) const noexcept;

        [[nodiscard]] const ClassBase* FindClass(const std::string& name) const;
        [[nodiscard]] const SkillEffectDefinition* FindGem(const std::string& gemId, std::uint32_t generation = 0) const;
        [[nodiscard]] const std::unordered_map<std::string, SkillEffectDefinition>& AllGems() const noexcept
        {
            return generation_ == 1 ? gen1Gems_ : gems_;
        }

        // 보조 젬이 대상 스킬 젬(보조가 추가한 유형 포함)에 호환되는지 판정한다(6.1).
        [[nodiscard]] bool CanSupportApply(
            const std::string& supportGemId,
            const std::string& activeGemId,
            const std::unordered_set<std::string>* extraSkillTypes = nullptr,
            std::uint32_t generation = 0) const;

        // 방향 C(결정 296): 스카이림 원본 주문 등에서 자동 추론한 스킬 타입 집합에 보조 젬이 적용 가능한지 판정한다.
        [[nodiscard]] bool CanSupportApplyToTypes(
            const std::string& supportGemId,
            const std::unordered_set<std::string>& targetSkillTypes,
            const std::unordered_set<std::string>* extraSkillTypes = nullptr,
            std::uint32_t generation = 0) const;

        // 발동 젬(CoC 등)이 공격 스킬 칸과 연결될 수 있는지 판정한다(결정 100).
        [[nodiscard]] bool CanTriggerLinkAttack(
            const std::string& triggerGemId,
            const std::string& attackGemId, std::uint32_t generation = 0) const;

        // 발동 젬 소켓에 주문 젬을 담을 수 있는지 판정한다(결정 132, PoB Triggerable+Spell RPN).
        [[nodiscard]] bool CanTriggerSocketSpell(
            const std::string& triggerGemId,
            const std::string& spellGemId, std::uint32_t generation = 0) const;

    private:
        bool loaded_ = false;
        std::uint32_t generation_ = 0;
        PoEConstants constants_;
        std::vector<ExpectedDefenseRow> expectedDefense_;
        std::unordered_map<std::string, ClassBase> classes_;
        std::unordered_map<std::string, SkillEffectDefinition> gems_;
        std::unordered_map<std::string, SkillEffectDefinition> gen1Gems_;
    };
}
