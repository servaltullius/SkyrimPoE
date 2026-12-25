#include "core/Gen1ItemRoll.h"
#include "core/ItemDisplayName.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <tuple>

namespace SkyrimPoE::Core
{
    namespace
    {
        double RollRange(const Gen1Range& range, std::mt19937_64& rng)
        {
            if (range.min == range.max) {
                return range.min;
            }
            if (range.decimals == 0 && range.min >= -0x1p63 && range.max < 0x1p63) {
                return static_cast<double>(std::uniform_int_distribution<std::int64_t>(
                    static_cast<std::int64_t>(range.min), static_cast<std::int64_t>(range.max))(rng));
            }
            if (range.decimals == 0) {
                const auto value = std::lerp(range.min, range.max, std::generate_canonical<double, 53>(rng));
                return std::round(value);
            }
            // Split the scale so even a short range between subnormal endpoints can have finite steps.
            const auto firstDigits = std::min(range.decimals, 300u);
            const double firstScale = std::pow(10.0, firstDigits);
            const double secondScale = std::pow(10.0, range.decimals - firstDigits);
            const double steps = std::round((range.max - range.min) * firstScale * secondScale);
            if (steps < 0x1p64) {
                const auto step = std::uniform_int_distribution<std::uint64_t>(
                    0, static_cast<std::uint64_t>(steps))(rng);
                // Count steps from the endpoint snapped to the grid so the result is the same double
                // as the decimal literal (1.1 + 3 steps of 0.01 gives 1.13, not 1.1300000000000001).
                if (secondScale == 1.0 && std::isfinite(range.min * firstScale)) {
                    const double value = (std::round(range.min * firstScale) + static_cast<double>(step)) / firstScale;
                    return std::clamp(value, range.min, range.max);
                }
                const auto value = range.min + (static_cast<double>(step) / secondScale) / firstScale;
                return std::clamp(value, range.min, range.max);
            }
            // Beyond the integer sampler's resolution, the fractional grid is finer than the
            // random real sampler can distinguish. Round that sample back to the requested precision.
            const double value = std::lerp(range.min, range.max, std::generate_canonical<double, 53>(rng));
            const double scale = std::pow(10.0, range.decimals);
            if (std::isfinite(scale) && std::isfinite(value * scale)) {
                return std::clamp(std::round(value * scale) / scale, range.min, range.max);
            }
            // A fixed decimal conversion also handles very small endpoints for which 10^decimals overflows.
            std::array<char, 700> text;
            const auto formatted = std::to_chars(text.data(), text.data() + text.size(), value,
                std::chars_format::fixed, static_cast<int>(range.decimals));
            double rounded = value;
            std::from_chars(text.data(), formatted.ptr, rounded, std::chars_format::fixed);
            return std::clamp(rounded, range.min, range.max);
        }

        std::vector<const Gen1ItemBase*> EligibleBases(
            const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
            std::uint32_t itemLevel)
        {
            auto bases = pack.FindBases(family, defence);
            std::erase_if(bases, [itemLevel](const auto* base) { return base->req.level > itemLevel ||
                (base->family == Gen1ItemFamily::Jewel && base->dropLevel > itemLevel); });
            return bases;
        }

        bool CanRollIdentificationBase(const Gen1ItemPack& pack, const Gen1ItemBase& base,
            std::uint32_t itemLevel, Gen1Rarity rarity)
        {
            Gen1ItemRecord item;
            item.baseId = base.id;
            item.itemClass = base.family == Gen1ItemFamily::Jewel ? Gen1ItemClass::Jewel : Gen1ItemClass::Equipment;
            item.rarity = rarity;
            item.itemLevel = itemLevel;
            return CanRollGen1Affix(pack, item);
        }

        // 굴림값 가운데 부적 칸 수를 적은 자리. 그런 줄이 없으면 nullptr.
        double* FindCharmSlotValue(const Gen1ItemBase& base, std::vector<double>& values)
        {
            if (!base.charmSlots) {
                return nullptr;
            }
            auto* value = values.data();
            for (const auto& line : base.implicitLines) {
                if (value == values.data() + values.size()) {
                    return nullptr;
                }
                if (line.textTemplate == "Has # Charm Slot" && line.ranges.size() == 1 &&
                    line.ranges.front().min == (*base.charmSlots)[0] &&
                    line.ranges.front().max == (*base.charmSlots)[1]) {
                    return value;
                }
                value += line.ranges.size();
            }
            return nullptr;
        }

        // 범위를 벗어난 줄만 다시 굴린다. 개수가 다르면 어느 값이 어느 줄의 것인지 알 수 없어 모두 굴린다. kept가 든 줄은 그대로 둔다.
        bool RefitLines(std::span<const Gen1ItemLine> lines, std::vector<double>& values, const double* kept, std::mt19937_64& rng)
        {
            std::size_t count = 0;
            for (const auto& line : lines) count += line.ranges.size();
            if (values.size() != count) {
                values = RollGen1ItemValues(lines, rng);
                return true;
            }
            bool changed = false;
            std::span<double> rest(values);
            for (const auto& line : lines) {
                const auto own = rest.first(line.ranges.size());
                rest = rest.subspan(line.ranges.size());
                if ((kept && own.data() == kept) || std::ranges::equal(line.ranges, own,
                        [](const Gen1Range& range, double value) { return value >= range.min && value <= range.max; })) {
                    continue;
                }
                std::ranges::transform(line.ranges, own.begin(), [&](const Gen1Range& range) { return RollRange(range, rng); });
                changed = true;
            }
            return changed;
        }

        // 감정과 미추적 장비의 첫 화폐가 같이 쓰는 기록 바탕. 난수 소비 순서(implicit → 참 칸)를 감정과 같게 둔다.
        Gen1ItemRecord MakeGen1BaseRecord(const Gen1ItemBase& base, Gen1ItemFamily family, std::uint32_t itemLevel,
            std::mt19937_64& rng)
        {
            Gen1ItemRecord item;
            item.baseId = base.id;
            item.itemClass = family == Gen1ItemFamily::Jewel ? Gen1ItemClass::Jewel : Gen1ItemClass::Equipment;
            item.rarity = Gen1Rarity::Normal;
            item.itemLevel = itemLevel;
            item.implicitValues = RollGen1ItemValues(base.implicitLines, rng);
            if (const auto* slots = FindCharmSlotValue(base, item.implicitValues)) {
                item.charmSlots = static_cast<std::uint8_t>(*slots);
            }
            if (base.charmSlots && item.charmSlots == 0) {
                item.charmSlots = static_cast<std::uint8_t>(std::uniform_int_distribution<unsigned>(
                    (*base.charmSlots)[0], (*base.charmSlots)[1])(rng));
            }
            return item;
        }
    }

    Gen1AffixCandidates GetGen1AffixCandidates(
        const Gen1ItemPack& pack, const Gen1ItemRecord& item, std::optional<std::uint32_t> minModLevel)
    {
        const auto* base = pack.FindBase(item.baseId);
        if (!base || item.itemClass != (base->family == Gen1ItemFamily::Jewel ?
            Gen1ItemClass::Jewel : Gen1ItemClass::Equipment)) {
            return {};
        }
        std::vector<std::string_view> tags(base->tags.begin(), base->tags.end());
        std::vector<std::string_view> groups;
        for (const auto& rolled : item.affixes) {
            if (const auto* affix = pack.FindAffix(rolled.affixId)) {
                groups.push_back(affix->group);
                tags.insert(tags.end(), affix->addTags.begin(), affix->addTags.end());
            }
        }

        Gen1AffixCandidates candidates;
        for (const auto& [id, affix] : pack.Affixes()) {
            if (affix.domain != item.itemClass || !affix.rollable || affix.level > item.itemLevel ||
                affix.level < minModLevel.value_or(0) ||
                std::ranges::find(groups, affix.group) != groups.end()) {
                continue;
            }
            for (std::size_t i = 0; i < affix.weightKey.size(); ++i) {
                if (std::ranges::find(tags, affix.weightKey[i]) == tags.end()) {
                    continue;
                }
                if (affix.weightVal[i] > 0) {
                    auto& side = affix.type == Gen1AffixType::Prefix ? candidates.prefix : candidates.suffix;
                    side.push_back(&affix);
                }
                break;
            }
        }
        return candidates;
    }

    bool HasGen1AffixSlot(const Gen1ItemRecord& item, Gen1AffixType type) noexcept
    {
        const auto numAttached = std::ranges::count(item.affixes, type, &Gen1RolledAffix::type);
        return static_cast<std::size_t>(numAttached) < Gen1AffixSlotsPerType(item.itemClass, item.rarity);
    }

    bool CanRollGen1Affix(
        const Gen1ItemPack& pack, const Gen1ItemRecord& item, std::optional<std::uint32_t> minModLevel)
    {
        const auto candidates = GetGen1AffixCandidates(pack, item, minModLevel);
        return (!candidates.prefix.empty() && HasGen1AffixSlot(item, Gen1AffixType::Prefix)) ||
            (!candidates.suffix.empty() && HasGen1AffixSlot(item, Gen1AffixType::Suffix));
    }

    std::vector<double> RollGen1ItemValues(std::span<const Gen1ItemLine> lines, std::mt19937_64& rng)
    {
        std::vector<double> values;
        for (const auto& line : lines) {
            for (const auto& range : line.ranges) {
                values.push_back(RollRange(range, rng));
            }
        }
        return values;
    }

    bool RefitGen1ItemRolls(const Gen1ItemPack& pack, Gen1ItemRecord& item, std::mt19937_64& rng)
    {
        if (!ValidateGen1ItemAgainstPack(pack, item)) {
            return false;
        }
        const auto& base = *pack.FindBase(item.baseId);
        bool changed = RefitLines(base.implicitLines, item.implicitValues, FindCharmSlotValue(base, item.implicitValues), rng);
        // 이미 부적을 꽂았을 수 있어 칸 수는 새 범위를 벗어나도 유지하고, 옵션에 적힌 수도 거기에 맞춘다.
        if (auto* slots = FindCharmSlotValue(base, item.implicitValues); slots && *slots != item.charmSlots) {
            *slots = item.charmSlots;
            changed = true;
        }
        for (auto& rolled : item.affixes) {
            if (const auto* affix = pack.FindAffix(rolled.affixId)) {
                changed |= RefitLines(affix->lines, rolled.values, nullptr, rng);
            }
        }
        return changed;
    }

    std::optional<Gen1RolledAffix> RollGen1AffixFromCandidates(
        std::span<const Gen1Affix* const> candidates, double tierWeightBase, std::mt19937_64& rng)
    {
        if (candidates.empty()) {
            return std::nullopt;
        }
        std::map<std::string_view, std::vector<const Gen1Affix*>> groups;
        for (const auto* affix : candidates) {
            groups[affix->group].push_back(affix);
        }
        const auto groupIndex = std::uniform_int_distribution<std::size_t>(0, groups.size() - 1)(rng);
        auto& tiers = std::next(groups.begin(), groupIndex)->second;
        std::ranges::sort(tiers, [](const auto* lhs, const auto* rhs) {
            return std::tie(lhs->level, lhs->id) < std::tie(rhs->level, rhs->id);
        });
        std::vector<double> weights;
        for (std::size_t index = 0; index < tiers.size(); ++index) {
            // Scale by the lowest eligible row's weight. The ratio between adjacent rows is unchanged.
            weights.push_back(std::pow(tierWeightBase, -static_cast<double>(index)));
        }
        const auto* chosen = tiers[std::discrete_distribution<std::size_t>(weights.begin(), weights.end())(rng)];
        return Gen1RolledAffix{ chosen->id, chosen->type, RollGen1ItemValues(chosen->lines, rng) };
    }

    std::optional<Gen1RolledAffix> RollGen1Affix(
        const Gen1ItemPack& pack, const Gen1ItemRecord& item, std::mt19937_64& rng,
        std::optional<std::uint32_t> minModLevel)
    {
        const auto candidates = GetGen1AffixCandidates(pack, item, minModLevel);
        const bool prefix = !candidates.prefix.empty() && HasGen1AffixSlot(item, Gen1AffixType::Prefix);
        const bool suffix = !candidates.suffix.empty() && HasGen1AffixSlot(item, Gen1AffixType::Suffix);
        if (!prefix && !suffix) {
            return std::nullopt;
        }
        const bool rollPrefix = prefix && (!suffix || std::bernoulli_distribution(0.5)(rng));
        return RollGen1AffixFromCandidates(rollPrefix ? candidates.prefix : candidates.suffix,
            pack.Rules().tierWeightBase, rng);
    }

    std::size_t RollGen1ModCount(
        const Gen1ItemRules& rules, Gen1ItemClass itemClass, Gen1Rarity rarity, std::mt19937_64& rng)
    {
        const std::array<double, 7>* weights = nullptr;
        if (rarity == Gen1Rarity::Magic) {
            weights = &rules.magicModCountWeights;
        } else if (rarity == Gen1Rarity::Rare) {
            weights = itemClass == Gen1ItemClass::Jewel ? &rules.jewelRareModCountWeights : &rules.rareModCountWeights;
        } else {
            return 0;
        }
        return std::discrete_distribution<std::size_t>(weights->begin(), weights->end())(rng);
    }

    static std::optional<Gen1ItemRecord> RollIdentifiedBase(const Gen1ItemPack& pack, const Gen1ItemBase& base,
        std::uint32_t itemLevel, Gen1Rarity rarity, std::mt19937_64& rng)
    {
        auto item = MakeGen1BaseRecord(base, base.family, itemLevel, rng);
        item.rarity = rarity;
        const auto target = RollGen1ModCount(pack.Rules(), item.itemClass, rarity, rng);
        for (std::size_t i = 0; i < target; ++i) {
            auto affix = RollGen1Affix(pack, item, rng);
            if (!affix) {
                break;
            }
            item.affixes.push_back(std::move(*affix));
        }
        if (item.affixes.empty()) {
            return std::nullopt;
        }
        if (rarity == Gen1Rarity::Rare) {
            auto nameRng = Gen1RareNameRng(rng);
            item.rareName = RollGen1RareName(pack, base, nameRng);
        }
        return item;
    }

    bool CanIdentifyGen1Item(
        const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
        std::uint32_t itemLevel, Gen1Rarity rarity)
    {
        if (rarity != Gen1Rarity::Magic && rarity != Gen1Rarity::Rare) {
            return false;
        }
        return std::ranges::any_of(EligibleBases(pack, family, defence, itemLevel), [&](const auto* base) {
            return CanRollIdentificationBase(pack, *base, itemLevel, rarity);
        });
    }

    std::optional<Gen1ItemRecord> IdentifyGen1Item(
        const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
        std::uint32_t itemLevel, Gen1Rarity rarity, std::mt19937_64& rng)
    {
        if (rarity != Gen1Rarity::Magic && rarity != Gen1Rarity::Rare) {
            return std::nullopt;
        }
        auto bases = EligibleBases(pack, family, defence, itemLevel);
        std::erase_if(bases, [&](const auto* base) { return !CanRollIdentificationBase(pack, *base, itemLevel, rarity); });
        if (bases.empty()) {
            return std::nullopt;
        }
        const auto& base = *bases[std::uniform_int_distribution<std::size_t>(0, bases.size() - 1)(rng)];
        return RollIdentifiedBase(pack, base, itemLevel, rarity, rng);
    }

    std::optional<Gen1ItemRecord> IdentifyGen1Jewel(const Gen1ItemPack& pack, std::string_view baseId,
        std::uint32_t exileLevel, double rareRatio, std::mt19937_64& rng)
    {
        const auto* base = pack.FindBase(baseId);
        if (!base || base->family != Gen1ItemFamily::Jewel) return std::nullopt;
        const auto rarity = std::bernoulli_distribution(rareRatio)(rng) ? Gen1Rarity::Rare : Gen1Rarity::Magic;
        return RollIdentifiedBase(pack, *base, std::max(exileLevel, base->dropLevel), rarity, rng);
    }

    std::optional<TokenSlotGroup> Gen1TokenGroupForFamily(Gen1ItemFamily family) noexcept
    {
        switch (family) {
        case Gen1ItemFamily::OneHandMelee: return TokenSlotGroup::OneHandWeapon;
        case Gen1ItemFamily::TwoHandMelee:
        case Gen1ItemFamily::Bow:
        case Gen1ItemFamily::Crossbow: return TokenSlotGroup::TwoHandOrRangedWeapon;
        case Gen1ItemFamily::Shield: return TokenSlotGroup::Shield;
        case Gen1ItemFamily::Helmet: return TokenSlotGroup::Helmet;
        case Gen1ItemFamily::Body: return TokenSlotGroup::Body;
        case Gen1ItemFamily::Gloves: return TokenSlotGroup::Gloves;
        case Gen1ItemFamily::Boots: return TokenSlotGroup::Boots;
        case Gen1ItemFamily::Amulet:
        case Gen1ItemFamily::Ring: return TokenSlotGroup::Jewelry;
        case Gen1ItemFamily::Belt: return TokenSlotGroup::Belt;
        default: return std::nullopt;
        }
    }

    bool IsGen1TokenCrossbow(std::string_view sourcePlugin, SkyrimWeaponKind kind,
        bool playable, bool enchanted, std::int32_t goldValue, std::string_view name) noexcept
    {
        if (kind != SkyrimWeaponKind::Crossbow || !playable || enchanted || goldValue <= 0 || name.empty()) {
            return false;
        }
        const auto lowercaseAscii = [](char ch) {
            return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch;
        };
        return std::ranges::equal(sourcePlugin, std::string_view("Dawnguard.esm"), std::ranges::equal_to{},
            lowercaseAscii, lowercaseAscii);
    }

    std::optional<std::size_t> Gen1TokenCrossbowIndex(std::uint8_t tier, std::size_t sortedCount) noexcept
    {
        if (tier == 0 || tier > kItemTierCount || sortedCount == 0) {
            return std::nullopt;
        }
        const std::size_t rank = tier - 1;
        // Split the product so floor(rank * sortedCount / tier count) cannot overflow.
        return rank * (sortedCount / kItemTierCount) + rank * (sortedCount % kItemTierCount) / kItemTierCount;
    }

    const Gen1ItemBase* SelectGen1UntrackedBase(
        const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
        std::uint32_t itemLevel)
    {
        switch (family) {
        case Gen1ItemFamily::OneHandMelee:
        case Gen1ItemFamily::TwoHandMelee:
        case Gen1ItemFamily::Bow:
        case Gen1ItemFamily::Crossbow: {
            const auto* point = pack.WeaponAt(family, itemLevel);
            return point ? pack.FindBase(point->baseId) : nullptr;
        }
        case Gen1ItemFamily::Shield:
        case Gen1ItemFamily::Body:
        case Gen1ItemFamily::Helmet:
        case Gen1ItemFamily::Gloves:
        case Gen1ItemFamily::Boots: {
            const auto* point = defence ? pack.DefenceAt(family, *defence, itemLevel) : nullptr;
            return point ? pack.FindBase(point->baseId) : nullptr;
        }
        default:
            break;
        }
        const auto bases = EligibleBases(pack, family, defence, itemLevel);
        const auto best = std::ranges::max_element(bases, {}, [](const auto* base) { return base->req.level; });
        // FindBases returns ascending IDs, and max_element keeps the first tie.
        return best == bases.end() ? nullptr : *best;
    }

    std::optional<Gen1ItemRecord> MakeGen1UntrackedRecord(
        const Gen1ItemPack& pack, Gen1ItemFamily family, std::optional<Gen1Defence> defence,
        std::uint32_t itemLevel, std::mt19937_64& rng)
    {
        // 장신구·벨트·주얼은 곡선 베이스가 없다(결정 358). 감정하지 않은 것은 PoE 수치가 없으므로 기록도 만들지 않는다
        // (장비 수치의 SelectEquipmentCurveBase와 같은 범위).
        switch (family) {
        case Gen1ItemFamily::Amulet:
        case Gen1ItemFamily::Ring:
        case Gen1ItemFamily::Belt:
        case Gen1ItemFamily::Jewel:
            return std::nullopt;
        default:
            break;
        }
        const auto* base = SelectGen1UntrackedBase(pack, family, defence, itemLevel);
        if (!base) {
            return std::nullopt;
        }
        return MakeGen1BaseRecord(*base, family, itemLevel, rng);
    }
}
