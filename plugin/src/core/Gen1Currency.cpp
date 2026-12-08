#include "core/Gen1Currency.h"
#include "core/ItemDisplayName.h"

#include <algorithm>
#include <unordered_set>

namespace SkyrimPoE::Core
{
    namespace
    {
        using Action = Gen1CurrencyAction;
        using Result = Gen1CurrencyResult;

        // Retry a dead end with the remaining choices. Retrying the 50:50 side roll changes the
        // distribution of completed items when some choices cannot reach the target.
        bool FillAlchemy(const Gen1ItemPack& pack, Gen1ItemRecord& item, std::mt19937_64& rng)
        {
            if (item.affixes.size() == pack.Rules().alchemyModCount) {
                return true;
            }
            auto candidates = GetGen1AffixCandidates(pack, item);
            const auto freeSlots = [&](Gen1AffixType type) {
                const auto used = std::ranges::count(item.affixes, type, &Gen1RolledAffix::type);
                return Gen1AffixSlotsPerType(item.itemClass, item.rarity) - static_cast<std::size_t>(used);
            };
            const auto prefixSlots = freeSlots(Gen1AffixType::Prefix);
            const auto suffixSlots = freeSlots(Gen1AffixType::Suffix);
            if (prefixSlots == 0) {
                candidates.prefix.clear();
            }
            if (suffixSlots == 0) {
                candidates.suffix.clear();
            }
            const auto fillable = [](std::span<const Gen1Affix* const> side, std::size_t slots) {
                std::unordered_set<std::string_view> groups;
                for (const auto* affix : side) {
                    groups.insert(affix->group);
                    if (groups.size() == slots) {
                        break;
                    }
                }
                return groups.size();
            };
            if (pack.Rules().alchemyModCount - item.affixes.size() >
                fillable(candidates.prefix, prefixSlots) + fillable(candidates.suffix, suffixSlots)) {
                return false;
            }
            while (!candidates.prefix.empty() || !candidates.suffix.empty()) {
                const bool prefix = !candidates.prefix.empty() &&
                    (candidates.suffix.empty() || std::bernoulli_distribution(0.5)(rng));
                auto& side = prefix ? candidates.prefix : candidates.suffix;
                auto roll = RollGen1AffixFromCandidates(side, pack.Rules().tierWeightBase, rng);
                item.affixes.push_back(std::move(*roll));
                if (FillAlchemy(pack, item, rng)) {
                    return true;
                }
                const auto* tried = pack.FindAffix(item.affixes.back().affixId);
                item.affixes.pop_back();
                // A different tier of the same group cannot change the remaining pool unless it adds other tags.
                std::erase_if(side, [tried](const auto* affix) {
                    return affix->group == tried->group && affix->addTags == tried->addTags;
                });
            }
            return false;
        }

        Result TryCurrency(const Gen1ItemPack& pack, const Gen1CurrencyDefinition& currency,
            Gen1ItemRecord& item, std::mt19937_64& rng, const Gen1CurrencyOptions& options, bool dryRun)
        {
            const auto addAffix = [&]() {
                auto affix = RollGen1Affix(pack, item, rng, currency.minModLevel);
                if (!affix) {
                    return Result::NoCandidates;
                }
                item.affixes.push_back(std::move(*affix));
                return Result::Applied;
            };
            switch (currency.action) {
            case Action::Transmute:
                if (item.rarity != Gen1Rarity::Normal) {
                    return Result::WrongRarity;
                }
                item.rarity = Gen1Rarity::Magic;
                return addAffix();
            case Action::Augment:
            case Action::Exalt:
                if (item.rarity != (currency.action == Action::Augment ? Gen1Rarity::Magic : Gen1Rarity::Rare)) {
                    return Result::WrongRarity;
                }
                if (!HasGen1AffixSlot(item, Gen1AffixType::Prefix) &&
                    !HasGen1AffixSlot(item, Gen1AffixType::Suffix)) {
                    return Result::Full;
                }
                return addAffix();
            case Action::Regal:
                if (item.rarity != Gen1Rarity::Magic) {
                    return Result::WrongRarity;
                }
                item.rarity = Gen1Rarity::Rare;
                return addAffix();
            case Action::Alchemy:
                if (item.rarity != Gen1Rarity::Normal && item.rarity != Gen1Rarity::Magic) {
                    return Result::WrongRarity;
                }
                item.rarity = Gen1Rarity::Rare;
                item.affixes.clear();
                return FillAlchemy(pack, item, rng) ? Result::Applied : Result::NoCandidates;
            case Action::Chaos: {
                if (item.rarity != Gen1Rarity::Rare) {
                    return Result::WrongRarity;
                }
                if (item.affixes.empty()) {
                    return Result::NoAffixes;
                }
                std::vector<std::size_t> removals;
                for (std::size_t i = 0; i < item.affixes.size(); ++i) {
                    auto remaining = item;
                    remaining.affixes.erase(remaining.affixes.begin() + i);
                    if (CanRollGen1Affix(pack, remaining, currency.minModLevel)) {
                        removals.push_back(i);
                    }
                }
                if (removals.empty()) {
                    return Result::NoCandidates;
                }
                const auto index = removals[std::uniform_int_distribution<std::size_t>(0, removals.size() - 1)(rng)];
                item.affixes.erase(item.affixes.begin() + index);
                return addAffix();
            }
            case Action::Annul:
                if (item.rarity != Gen1Rarity::Magic && item.rarity != Gen1Rarity::Rare) {
                    return Result::WrongRarity;
                }
                if (item.affixes.empty()) {
                    return Result::NoAffixes;
                }
                item.affixes.erase(item.affixes.begin() +
                    std::uniform_int_distribution<std::size_t>(0, item.affixes.size() - 1)(rng));
                return Result::Applied;
            case Action::Divine: {
                if (item.rarity == Gen1Rarity::Normal) {
                    return Result::WrongRarity;
                }
                bool hasVariableRange = false;
                for (auto& rolled : item.affixes) {
                    if (const auto* affix = pack.FindAffix(rolled.affixId)) {
                        auto values = RollGen1ItemValues(affix->lines, rng);
                        if (!values.empty()) {
                            rolled.values = std::move(values);
                        }
                        for (const auto& line : affix->lines) {
                            hasVariableRange |= std::ranges::any_of(line.ranges,
                                [](const Gen1Range& range) { return range.min < range.max; });
                        }
                    }
                }
                return hasVariableRange ? Result::Applied : Result::NoRanges;
            }
            case Action::Chance: {
                if (item.rarity != Gen1Rarity::Normal) {
                    return Result::WrongRarity;
                }
                if (item.itemClass != Gen1ItemClass::Equipment) {
                    return Result::WrongItemClass;
                }
                if (options.equipped) {
                    return Result::Equipped;
                }
                if (options.questItem) {
                    return Result::QuestItem;
                }
                std::vector<const Gen1ItemRecord*> uniques;
                for (const auto& unique : options.uniqueCandidates) {
                    if (unique.rarity == Gen1Rarity::Unique && unique.itemClass == item.itemClass &&
                        ValidateGen1ItemRecord(unique) && ValidateGen1ItemAgainstPack(pack, unique)) {
                        uniques.push_back(&unique);
                    }
                }
                if (uniques.empty()) {
                    return Result::NoCandidates;
                }
                if (dryRun) {
                    return Result::Applied;
                }
                if (!std::bernoulli_distribution(pack.Rules().chanceUniqueChance)(rng)) {
                    return Result::Destroyed;
                }
                item = *uniques[std::uniform_int_distribution<std::size_t>(0, uniques.size() - 1)(rng)];
                return Result::Applied;
            }
            case Action::Identify:
            case Action::Jeweller:
            case Action::Regret:
                return Result::Unsupported;
            }
            return Result::Unsupported;
        }
    }

    Gen1CurrencyResult ApplyGen1Currency(
        const Gen1ItemPack& pack, const Gen1CurrencyDefinition& currency, Gen1ItemRecord& item,
        std::mt19937_64& rng, const Gen1CurrencyOptions& options, bool dryRun)
    {
        if (!ValidateGen1ItemRecord(item) || !ValidateGen1ItemAgainstPack(pack, item)) {
            return Result::InvalidItem;
        }
        auto next = item;
        auto nextRng = rng;
        const auto result = TryCurrency(pack, currency, next, nextRng, options, dryRun);
        if (!dryRun && result == Result::Applied) {
            if (next.rarity != Gen1Rarity::Rare) {
                next.rareName.clear();
            } else if (next.rareName.empty() || currency.action == Action::Chaos ||
                currency.action == Action::Regal || currency.action == Action::Alchemy) {
                if (const auto* base = pack.FindBase(next.baseId)) {
                    // Name draws must leave the existing affix and currency sequence intact.
                    auto seedSource = nextRng;
                    std::mt19937_64 nameRng{ seedSource() };
                    next.rareName = RollGen1RareName(pack, *base, nameRng);
                }
            }
            item = std::move(next);
        }
        if (!dryRun && (result == Result::Applied || result == Result::Destroyed)) {
            rng = nextRng;
        }
        return result;
    }

    std::string_view Gen1CurrencyResultText(Gen1CurrencyResult result, Gen1CurrencyAction action) noexcept
    {
        switch (result) {
        case Result::Applied:        return "화폐를 사용했습니다.";
        case Result::Destroyed:      return "장비가 파괴되었습니다.";
        case Result::WrongRarity:
            switch (action) {
            case Action::Transmute:
            case Action::Chance:     return "일반 장비에만 쓸 수 있습니다.";
            case Action::Augment:
            case Action::Regal:      return "마법 장비에만 쓸 수 있습니다.";
            case Action::Alchemy:    return "일반·마법 장비에만 쓸 수 있습니다.";
            case Action::Chaos:
            case Action::Exalt:      return "희귀 장비에만 쓸 수 있습니다.";
            case Action::Annul:      return "마법·희귀 장비에만 쓸 수 있습니다.";
            case Action::Divine:     return "일반 장비에는 쓸 수 없습니다.";
            default:                 return "이 희귀도의 장비에는 쓸 수 없습니다.";
            }
        case Result::Full:           return "어픽스 자리가 모두 찼습니다.";
        case Result::NoCandidates:
            return action == Action::Chance ? "이 부위·유형의 고유 장비가 없습니다." : "붙일 수 있는 어픽스가 없습니다.";
        case Result::NoAffixes:      return "지울 어픽스가 없습니다.";
        case Result::NoRanges:       return "다시 굴릴 수 있는 값이 없습니다.";
        case Result::Equipped:       return "장착 중인 장비에는 쓸 수 없습니다. 먼저 벗으세요.";
        case Result::QuestItem:      return "퀘스트 물건에는 쓸 수 없습니다.";
        case Result::WrongItemClass: return "이 화폐를 쓸 수 없는 물건입니다.";
        case Result::Unsupported:    return "이 화폐는 장비에 쓰지 않습니다.";
        case Result::InvalidItem:    return "장비 기록이 올바르지 않아 화폐를 쓸 수 없습니다.";
        }
        return "화폐를 쓸 수 없습니다.";
    }
}
