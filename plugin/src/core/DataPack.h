#pragma once

#include "core/ElementalInfusions.h"
#include "core/Types.h"

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace SkyrimPoE::Core
{
    struct SkillLevelBonuses
    {
        std::array<int, 3> attributes{};
        int cold{}, chaos{};

        constexpr bool operator==(const SkillLevelBonuses&) const = default;
        constexpr SkillLevelBonuses() = default;
        constexpr SkillLevelBonuses(const std::array<int, 3>& values) : attributes(values) {}
        constexpr SkillLevelBonuses(int str, int dex, int intel) : attributes{ str, dex, intel } {}
    };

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
        double manaPercentPerMinute = 0.0;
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

    // Efficiency's "less cost" is separate from the displayed support multiplier.
    [[nodiscard]] inline double SupportFinalCostFactor(const GemLevelData& level) noexcept
    {
        const auto factor = 1.0 + level.GetStat("support_inspiration_cost_+%_final") * 0.01;
        return factor > 0.0 ? factor : 0.0;
    }
    // Skyrim native casts and power attacks debit engine units after the fact.
    [[nodiscard]] inline double SupportCostFactor(const GemLevelData& level) noexcept
    {
        return SupportFinalCostFactor(level) * level.costMultiplier;
    }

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
        Secondary = 4,
        // 아래는 원소 주입을 소모한 발생에만 있는 피해원이다(ComputedSkillStats::infusion).
        InfusedCast = 5,         // 주 피해원을 대신함(전기불꽃·얼음 폭발)
        InfusedFirebolts = 6,    // 폭발이 주입을 소모하면 폭발 자리에서 원형으로 나가는 투사체(화염구)
        InfusedLodged = 7,       // 적에게 박힌 투사체의 폭발(서리 화살침)
        InfusedDissipation = 8,  // 투사체가 사라진 자리의 폭발(구형 번개)
        InfusedPathGround = 9,   // 투사체가 지나간 자리의 점화 지대(구형 번개)
        // 소모한 상태 이상에 따라 주 피해원을 대신한다(돌발). 동결과 서리 구체는 주 피해원을 쓴다.
        ConsumedShock = 10,
        ConsumedIgnite = 11
    };

    // 조건 문자열이 주입(Infusion / Infused) statSet인지 판별한다(대소문자 무시 "infusion" / "infused").
    [[nodiscard]] bool IsInfusionStatSetCondition(std::string_view condition) noexcept;
    // 조건 문구가 말하는 원소 주입의 종류("Consuming a Cold Infusion", "After a Fire-Infused orb dissipates")
    [[nodiscard]] std::optional<InfusionKind> InfusionKindOfCondition(std::string_view condition) noexcept;
    // 주입을 소모한 범위 피해가 같은 자리에 얼음 지대를 남기는 조건("Consuming a Cold Infusion leaves Chilled Ground")
    [[nodiscard]] bool LeavesChilledGround(std::string_view condition) noexcept;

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

    // 품질 1%마다 스탯 하나에 더하는 값. statSets는 0부터 세는 statSet 순번이고(index가 아님), 비어 있으면 모두에 더한다.
    struct QualityStatLine
    {
        std::string key;
        double perQuality = 0.0;
        std::vector<std::size_t> statSets;

        // 그 품질이 주는 정수 값
        [[nodiscard]] double At(std::uint8_t quality) const noexcept;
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
        std::vector<QualityStatLine> qualityStats;

        [[nodiscard]] const GemLevelData* GetLevel(std::uint8_t lv) const;
        [[nodiscard]] const SkillStatSetDefinition* FindStatSet(std::uint32_t index) const;
    };

    struct SkillEffectDefinition
    {
        std::string id;
        std::string name;
        std::string helpText;    // 세대 1 화면 설명 틀(GemHelp가 레벨 수치를 채움)
        std::string effectText;  // 보조 젬 소켓 옆에 붙는 짧은 효과 틀(결정 557)
        std::string qualityHelpText;  // 품질이 붙은 젬에만 덧붙이는 설명 틀(GemHelp가 품질 수치를 채움)
        bool coldTag{}, chaosTag{}, persistentBuff{};
        std::uint8_t color = 0;  // 1=Str, 2=Dex, 3=Int
        bool isSupport = false;
        GemKind kind = GemKind::Unknown;
        std::string gemFamily;
        std::uint8_t naturalMaxLevel = static_cast<std::uint8_t>(kMaxGemLevel);
        std::uint32_t craftingTier = 0;
        bool repeatable = false;  // 원작 젬의 "repeatable" 태그: 공격이나 시전을 되풀이할 수 있다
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
        std::vector<QualityStatLine> qualityStats;
        std::vector<AdditionalSkillEffectDefinition> additionalEffects;

        // 발동 젬 전용(예: SupportCastOnCritTriggered)
        std::optional<std::vector<std::string>> triggeredRequireSkillTypes;
        std::optional<std::vector<std::string>> triggeredExcludeSkillTypes;
        std::vector<std::string> triggeredAddSkillTypes;
        std::unordered_map<std::uint8_t, GemLevelData> triggeredLevels;

        // 요구치는 보유 레벨에서만 검사한다. 효과·비용·점유는 공통으로 존재하는 계산 행을 쓴다.
        std::array<bool, 3> requiredAttributes{};  // 힘, 민첩, 지능
        [[nodiscard]] std::uint8_t CalculationLevel(
            std::uint8_t natural, const SkillLevelBonuses& bonuses) const;
        [[nodiscard]] const GemLevelData* GetCalculationRow(std::uint8_t level) const;
        // 그 품질이 주는 정수 값(설명문용). 품질로 오르지 않는 스탯은 0이다.
        [[nodiscard]] double QualityStat(const std::string& key, std::uint8_t quality) const;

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
        // 품질을 주면 품질이 주는 값이 스탯에 더해진 정의를 돌려준다. 포인터는 팩을 다시 읽을 때까지 유효하다.
        [[nodiscard]] const SkillEffectDefinition* FindGem(
            const std::string& gemId, std::uint32_t generation = 0, std::uint8_t quality = 0) const;
        // 석궁으로 쏘는 스킬 젬. 활을 놓는 입력을 활 젬과 함께 쓰므로 든 무기에 따라 골라야 한다.
        [[nodiscard]] bool FiresBolts(const std::string& gemId) const
        {
            const auto* gem = FindGem(gemId, 1);
            return gem && (gem->skillTypes.contains("CrossbowSkill") || gemId == "gem.OilGrenade");
        }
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
        // 품질을 반영한 세대 1 젬. 장착한 젬과 품질의 조합만큼만 생긴다.
        struct QualityGems
        {
            std::mutex mutex;
            std::unordered_map<std::string, std::unordered_map<std::uint8_t, SkillEffectDefinition>> byGem;
        };

        bool loaded_ = false;
        std::uint32_t generation_ = 0;
        PoEConstants constants_;
        std::vector<ExpectedDefenseRow> expectedDefense_;
        std::unordered_map<std::string, ClassBase> classes_;
        std::unordered_map<std::string, SkillEffectDefinition> gems_;
        std::unordered_map<std::string, SkillEffectDefinition> gen1Gems_;
        std::shared_ptr<QualityGems> qualityGems_;
    };
}
