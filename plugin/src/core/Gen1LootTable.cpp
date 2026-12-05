#include "core/Gen1LootTable.h"

#include "core/Gen1ItemRoll.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    namespace
    {
        double BonusMultiplier(double bonusPct, double capPct)
        {
            return 1.0 + (std::isfinite(bonusPct) ? std::clamp(bonusPct, 0.0, capPct) : 0.0) / 100.0;
        }

        double ScaledChance(double chance, double multiplier, double cap)
        {
            if (!std::isfinite(chance) || chance <= 0 || multiplier <= 0) {
                return 0;
            }
            return std::min(chance * multiplier, cap);
        }

        UncutGemSpec RollUncutGem(const Gen1LootRules& rules, std::uint32_t level, std::mt19937_64& rng)
        {
            std::array<double, 3> weights{};
            for (std::size_t i = 0; i < weights.size(); ++i) {
                weights[i] = rules.uncutKinds[i].weight;
            }
            std::discrete_distribution<std::size_t> kindPicker(weights.begin(), weights.end());
            const auto index = kindPicker(rng);
            const auto& kind = rules.uncutKinds[index];
            const std::uint64_t divisor = rules.uncutMonsterLevelAtMax;
            const std::uint64_t scaled =
                std::min<std::uint64_t>(level, divisor) * static_cast<unsigned>(kind.maxLevel);
            const int ceiling = static_cast<int>((scaled + divisor - 1) / divisor);
            const int upper = std::max(kind.minLevel, ceiling);
            const int lower = std::max(kind.minLevel, upper - kind.levelSpread);
            std::uniform_int_distribution<int> levelPicker(lower, upper);
            return { static_cast<UncutGemKind>(index), static_cast<std::uint8_t>(levelPicker(rng)) };
        }
    }

    std::vector<Gen1LootDrop> RollGen1KillDrops(
        const Gen1ItemPack& pack, const Config& config, const Gen1LootContext& context,
        const Gen1AvailableCurrencyIds& availableCurrencies, std::mt19937_64& rng)
    {
        std::vector<Gen1LootDrop> drops;
        if (!config.enableLootDrops) {
            return drops;
        }

        const auto& itemRules = pack.Rules();
        const auto& rules = itemRules.lootDrop;
        const auto level = std::max(1u, context.effectiveMonsterLevel);
        const auto tier = ItemLevelToTier(level);
        const bool boss = context.isBoss || context.isDragon;
        const bool rare = context.monsterRarity == MonsterRarity::Rare;
        const double iiq = BonusMultiplier(context.bonusIiqPct, rules.maxQuantityBonusPct);
        const double iir = BonusMultiplier(context.bonusIirPct, rules.maxRarityBonusPct);
        const double bossMultiplier = boss && std::isfinite(config.bossDropMultiplier) ?
            std::max(1.0, config.bossDropMultiplier) : 1.0;
        const double rarityMultiplier = rare ? rules.rareMonsterMultiplier :
            context.monsterRarity == MonsterRarity::Magic ? rules.magicMonsterMultiplier : 1.0;
        const double multiplier = bossMultiplier * rarityMultiplier * iiq;
        const auto passes = context.isDragon ? rules.dragonPasses :
            (boss || rare) ? rules.bossOrRarePasses : rules.normalPasses;
        const double rareTokenChance = ScaledChance(config.rareTokenRatio,
            ((boss || rare) ? rules.bossOrRareTokenRarityMultiplier : 1.0) * iir, rules.rareTokenChanceCap);

        std::vector<const Gen1CurrencyDefinition*> currencies;
        std::vector<double> weights;
        for (const auto& [id, weight] : itemRules.currencyDropWeights) {
            if (weight == 0 || !availableCurrencies.contains(id)) {
                continue;
            }
            if (const auto* currency = pack.FindCurrency(id); currency && currency->dropLevel <= level) {
                currencies.push_back(currency);
                weights.push_back(weight);
            }
        }

        const auto slotCount = context.allowBeltTokens ?
            kDroppableTokenSlotGroupCount : kStandardTokenSlotGroupCount;
        std::uniform_int_distribution<std::size_t> slotPicker(0, slotCount - 1);
        std::discrete_distribution<std::size_t> currencyPicker(weights.begin(), weights.end());
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        for (std::uint32_t pass = 0; pass < passes; ++pass) {
            const double passMultiplier = pass == 0 ? multiplier : rules.extraPassMultiplier * iiq;
            if (unit(rng) < ScaledChance(config.tokenDropChance, passMultiplier, 1.0)) {
                const auto rarity = unit(rng) < rareTokenChance ? Gen1Rarity::Rare : Gen1Rarity::Magic;
                drops.emplace_back(Gen1TokenDrop{ tier, rarity, static_cast<TokenSlotGroup>(slotPicker(rng)) });
            }
            if (unit(rng) < ScaledChance(config.currencyDropChance, passMultiplier, 1.0) && !currencies.empty()) {
                drops.emplace_back(Gen1CurrencyDrop{ currencies[currencyPicker(rng)]->id });
            }
        }

        const double uniqueMultiplier = context.isDragon ? rules.dragonUniqueMultiplier :
            (boss || rare) ? rules.bossOrRareUniqueMultiplier : 0.0;
        const double uniqueChance = ScaledChance(config.uniqueDropChance, uniqueMultiplier * iir, rules.uniqueChanceCap);
        if (uniqueChance > 0 && !context.uniqueItems.empty() && unit(rng) < uniqueChance) {
            drops.emplace_back(Gen1UniqueTokenDrop{ tier });
        }
        if ((boss || context.monsterRarity != MonsterRarity::Normal) &&
            unit(rng) < ScaledChance(rules.uncutChance, multiplier, rules.uncutChanceCap)) {
            drops.emplace_back(RollUncutGem(rules, level, rng));
        }
        if (context.allowJewels && (boss || context.monsterRarity != MonsterRarity::Normal) &&
            unit(rng) < ScaledChance(rules.jewelChance, multiplier, rules.jewelChanceCap)) {
            auto bases = pack.FindBases(Gen1ItemFamily::Jewel, std::nullopt);
            std::erase_if(bases, [level](const auto* base) { return base->dropLevel > level; });
            if (!bases.empty()) {
                const auto index = std::uniform_int_distribution<std::size_t>(0, bases.size() - 1)(rng);
                drops.emplace_back(Gen1JewelDrop{ bases[index]->id });
            }
        }
        // 세대 0과 같은 호신부 드롭 확률과 상한. 종류는 세대 1 팩의 드롭 레벨과 가중치를 따른다.
        constexpr double charmChance = 0.05;
        constexpr double charmChanceCap = 0.35;
        if (context.allowCharms && config.enableCharms &&
            (boss || context.monsterRarity != MonsterRarity::Normal) &&
            unit(rng) < ScaledChance(charmChance, multiplier, charmChanceCap)) {
            std::vector<const Gen1CharmDefinition*> charms;
            weights.clear();
            for (const auto& [id, weight] : itemRules.charmDropWeights) {
                if (const auto* charm = pack.FindCharm(id); weight > 0 && charm && charm->dropLevel <= level) {
                    charms.push_back(charm);
                    weights.push_back(weight);
                }
            }
            if (!charms.empty()) {
                std::discrete_distribution<std::size_t> charmPicker(weights.begin(), weights.end());
                drops.emplace_back(Gen1CharmDrop{ charms[charmPicker(rng)]->id });
            }
        }
        return drops;
    }
}
