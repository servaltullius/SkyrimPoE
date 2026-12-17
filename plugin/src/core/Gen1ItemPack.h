#pragma once

#include "core/Gen1ItemRecord.h"

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core
{
    enum class Gen1ItemFamily
    {
        OneHandMelee, TwoHandMelee, Bow, Crossbow, Staff, Shield, Helmet, Body,
        Gloves, Boots, Amulet, Ring, Belt, Jewel
    };

    enum class Gen1Defence { Heavy, Light, Clothing };
    enum class Gen1LineScope { Local, Global };
    enum class Gen1CurrencyAction
    {
        Identify, Transmute, Augment, Regal, Alchemy, Chaos, Exalt, Annul, Divine, Chance,
        Jeweller, Regret
    };

    enum class Gen1CharmTrigger
    {
        Freeze, Bleed, Poison, Ignite, Shock, Stun, Slow,
        FireHit, ColdHit, LightningHit, ChaosHit, RareOrUniqueKill
    };

    enum class Gen1CharmEffectKind
    {
        ImmuneFreeze, ImmuneBleed, ImmunePoison, ImmuneIgnite, ImmuneShock,
        CannotBeStunned, IgnoreSlows, FireResist, ColdResist, LightningResist, ChaosResist, ItemRarity
    };

    struct Gen1Range
    {
        double min;
        double max;
        unsigned decimals = 0;
    };

    struct Gen1ItemLine
    {
        std::string textTemplate;
        std::vector<Gen1Range> ranges;
        std::string text;
        Gen1LineScope scope = Gen1LineScope::Global;
        std::string statKey;
        std::string textTemplateKo;  // 굴린 값의 자리는 {0}, {1}. 비어 있으면 영어 문장을 쓴다.
    };

    struct Gen1Requirements
    {
        std::uint32_t level = 1;
        std::uint32_t strength = 0;
        std::uint32_t dexterity = 0;
        std::uint32_t intelligence = 0;

        bool operator==(const Gen1Requirements&) const = default;
    };

    struct Gen1WeaponValues
    {
        double physMin = 0;
        double physMax = 0;
        double critChance = 0;
        double attackRate = 0;

        bool operator==(const Gen1WeaponValues&) const = default;
    };

    struct Gen1WeaponCurvePoint
    {
        std::string baseId;
        Gen1WeaponValues weapon;
        Gen1Requirements req;
    };

    struct Gen1DefenceCurvePoint
    {
        std::string baseId;
        double value = 0;
    };

    struct Gen1ItemBase
    {
        std::string id;
        Gen1ItemFamily family;
        std::vector<Gen1Defence> skyrimDefence;
        double armour;
        double evasion;
        double energyShield;
        double blockChance;
        Gen1WeaponValues weapon;
        Gen1Requirements req;
        std::vector<Gen1ItemLine> implicitLines;
        std::optional<std::array<std::uint8_t, 2>> charmSlots;
        std::vector<std::string> tags;
        std::uint32_t dropLevel;
        std::optional<std::string> nameKo;
        std::string nameEn;
        std::uint32_t reloadMs = 0;
        double armourMovementPenaltyPct = 0.0;
    };

    struct Gen1Affix
    {
        std::string id;
        Gen1ItemClass domain;
        Gen1AffixType type;
        std::string group;
        std::uint32_t level;
        std::vector<std::string> weightKey;
        std::vector<std::uint8_t> weightVal;
        std::vector<std::string> addTags;
        std::vector<Gen1ItemLine> lines;
        std::uint32_t tier;
        bool rollable;
        std::string nameKo;
        std::string nameEn;
    };

    struct Gen1LocalizedName
    {
        std::string textKo;
        std::string textEn;
    };

    struct Gen1RareNameWord
    {
        Gen1LocalizedName text;
        // Source order matters: PoE uses the weight of the first tag the base has, and a zero excludes the word.
        std::vector<std::pair<std::string, std::uint32_t>> spawnWeights;

        std::optional<std::uint32_t> WeightFor(std::string_view tag) const
        {
            for (const auto& [name, weight] : spawnWeights) {
                if (name == tag) return weight;
            }
            return std::nullopt;
        }
    };

    struct Gen1NameData
    {
        Gen1LocalizedName magicPrefix;
        Gen1LocalizedName magicSuffix;
        Gen1LocalizedName magicPrefixSuffix;
        Gen1LocalizedName rareTwoWord;
        std::vector<Gen1RareNameWord> rarePrefixes;
        std::vector<Gen1RareNameWord> rareSuffixes;
    };

    struct Gen1CurrencyDefinition
    {
        std::string id;
        Gen1CurrencyAction action;
        std::optional<std::uint32_t> minModLevel;
        std::optional<std::uint8_t> targetSockets;
        std::uint32_t dropLevel;
        std::uint32_t stackSize;
        std::optional<std::string> nameKo;
        std::string nameEn;
        std::string baseItemTypeId;
    };

    struct Gen1CharmDefinition
    {
        struct Effect
        {
            Gen1CharmEffectKind kind;
            double value;
        };

        std::string id;
        std::string nameEn;
        std::optional<std::string> nameKo;
        std::string baseItemTypeId;
        std::uint32_t dropLevel;
        Gen1CharmTrigger trigger;
        double durationSec;
        std::uint32_t chargesUsed;
        std::uint32_t chargesMax;
        std::string buffText;
        Effect effect;
    };

    struct Gen1LootRules
    {
        struct UncutKind
        {
            std::uint32_t weight = 0;
            int minLevel = 0;
            int maxLevel = 0;
            int levelSpread = 0;
        };

        double maxQuantityBonusPct = 0;
        double maxRarityBonusPct = 0;
        double magicMonsterMultiplier = 0;
        double rareMonsterMultiplier = 0;
        std::uint32_t normalPasses = 0;
        std::uint32_t bossOrRarePasses = 0;
        std::uint32_t dragonPasses = 0;
        double extraPassMultiplier = 0;
        double bossOrRareTokenRarityMultiplier = 0;
        double rareTokenChanceCap = 0;
        double bossOrRareUniqueMultiplier = 0;
        double dragonUniqueMultiplier = 0;
        double uniqueChanceCap = 0;
        double jewelChance = 0;
        double jewelChanceCap = 0;
        double uncutChance = 0;
        double uncutChanceCap = 0;
        std::uint32_t uncutMonsterLevelAtMax = 0;
        std::array<UncutKind, 3> uncutKinds{};
    };

    struct Gen1ItemRules
    {
        std::array<double, 7> rareModCountWeights{};
        std::array<double, 7> jewelRareModCountWeights{};
        std::array<double, 7> magicModCountWeights{};
        std::uint32_t alchemyModCount = 0;
        double tierWeightBase = 1;
        double chanceUniqueChance = 0;
        std::array<std::uint32_t, 5> tokenTierItemLevel{};
        double affixRequiredLevelRatio = 0;
        std::map<std::string, std::uint32_t, std::less<>> currencyDropWeights;
        std::map<std::string, std::uint32_t, std::less<>> charmDropWeights;
        Gen1LootRules lootDrop;
    };

    class Gen1ItemPack
    {
    public:
        [[nodiscard]] bool LoadFromFile(const std::filesystem::path& path, std::string* error = nullptr);
        [[nodiscard]] bool LoadFromJsonString(std::string_view jsonText, std::string* error = nullptr);

        [[nodiscard]] const Gen1ItemBase* FindBase(std::string_view id) const noexcept;
        [[nodiscard]] std::vector<const Gen1ItemBase*> FindBases(
            Gen1ItemFamily family, std::optional<Gen1Defence> defence = std::nullopt) const;
        [[nodiscard]] const Gen1Affix* FindAffix(std::string_view id) const noexcept;
        [[nodiscard]] const Gen1CurrencyDefinition* FindCurrency(std::string_view id) const noexcept;
        [[nodiscard]] const Gen1CharmDefinition* FindCharm(std::string_view id) const noexcept;
        [[nodiscard]] const auto& Affixes() const noexcept { return affixes_; }
        [[nodiscard]] const auto& Currencies() const noexcept { return currencies_; }
        [[nodiscard]] const auto& Charms() const noexcept { return charms_; }
        [[nodiscard]] const Gen1ItemRules& Rules() const noexcept { return rules_; }
        [[nodiscard]] const Gen1NameData& Names() const noexcept { return names_; }
        [[nodiscard]] const Gen1DefenceCurvePoint* DefenceAt(
            Gen1ItemFamily family, Gen1Defence defence, std::uint32_t level) const noexcept;
        [[nodiscard]] const Gen1WeaponCurvePoint* WeaponAt(
            Gen1ItemFamily family, std::uint32_t level) const noexcept;

    private:
        static constexpr std::size_t kCurveLevels = 100;
        std::map<std::string, Gen1ItemBase, std::less<>> bases_;
        std::map<std::string, Gen1Affix, std::less<>> affixes_;
        std::map<std::string, Gen1CurrencyDefinition, std::less<>> currencies_;
        std::map<std::string, Gen1CharmDefinition, std::less<>> charms_;
        std::map<std::pair<Gen1ItemFamily, Gen1Defence>,
            std::array<std::optional<Gen1DefenceCurvePoint>, kCurveLevels>> defence_;
        std::map<Gen1ItemFamily, std::array<std::optional<Gen1WeaponCurvePoint>, kCurveLevels>> weapons_;
        Gen1ItemRules rules_;
        Gen1NameData names_;
    };

    [[nodiscard]] bool ValidateGen1ItemAgainstPack(const Gen1ItemPack& pack, const Gen1ItemRecord& item);
}
