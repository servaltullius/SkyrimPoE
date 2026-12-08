#include "p5_item_test_data.h"

#include "core/Gen1Currency.h"
#include "core/ItemDisplayName.h"

#include <algorithm>

using namespace SkyrimPoE::Tests::P5;

namespace
{
    using Result = Gen1CurrencyResult;

    Result ExpectedResult(const std::string& expected)
    {
        static const std::map<std::string, Result, std::less<>> results{
            { "Applied", Result::Applied }, { "Destroyed", Result::Destroyed },
            { "WrongRarity", Result::WrongRarity }, { "Full", Result::Full },
            { "NoCandidates", Result::NoCandidates }, { "NoAffixes", Result::NoAffixes },
            { "NoRanges", Result::NoRanges }, { "Equipped", Result::Equipped }, { "QuestItem", Result::QuestItem },
            { "WrongItemClass", Result::WrongItemClass }, { "Unsupported", Result::Unsupported },
            { "InvalidItem", Result::InvalidItem }
        };
        return results.at(expected);
    }

    void CheckTransition(const Json& expected, const Gen1ItemRecord& before, const Gen1ItemRecord& after)
    {
        POE_CHECK(after.rarity == Rarity(expected.at("rarity").get<std::string>()));
        POE_CHECK(after.affixes.size() == expected.at("affixCount").get<std::size_t>());
        POE_CHECK(ValidateGen1ItemRecord(after));
        for (const auto& field : expected.at("unchanged")) {
            if (field == "baseId") POE_CHECK(before.baseId == after.baseId);
            else if (field == "itemClass") POE_CHECK(before.itemClass == after.itemClass);
            else if (field == "itemLevel") POE_CHECK(before.itemLevel == after.itemLevel);
            else if (field == "uniqueId") POE_CHECK(before.uniqueId == after.uniqueId);
            else if (field == "implicitValues") POE_CHECK(before.implicitValues == after.implicitValues);
            else if (field == "charmSlots") POE_CHECK(before.charmSlots == after.charmSlots);
            else POE_CHECK(false);
        }
        for (const auto& value : expected.at("preservedAffixIds")) {
            const auto id = value.get<std::string>();
            const auto old = std::ranges::find(before.affixes, id, &Gen1RolledAffix::affixId);
            const auto current = std::ranges::find(after.affixes, id, &Gen1RolledAffix::affixId);
            POE_CHECK(old != before.affixes.end() && current != after.affixes.end() && *old == *current);
        }
        if (expected.contains("affixIds")) {
            auto ids = expected["affixIds"].get<std::vector<std::string>>();
            std::vector<std::string> actual;
            for (const auto& affix : after.affixes) {
                actual.push_back(affix.affixId);
            }
            std::ranges::sort(ids);
            std::ranges::sort(actual);
            POE_CHECK(actual == ids);
        }
        if (expected.contains("uniqueId")) {
            POE_CHECK(after.uniqueId == expected["uniqueId"].get<std::string>());
        }
    }

    void CheckNewValues(const Gen1ItemPack& pack, const Gen1ItemRecord& before, const Gen1ItemRecord& after)
    {
        for (const auto& affix : after.affixes) {
            if (std::ranges::find(before.affixes, affix) != before.affixes.end()) {
                continue;
            }
            const auto* def = pack.FindAffix(affix.affixId);
            POE_CHECK(def && def->type == affix.type);
            std::size_t index = 0;
            for (const auto& line : def->lines) {
                for (const auto& range : line.ranges) {
                    const double value = affix.values.at(index++);
                    POE_CHECK(value >= range.min && value <= range.max);
                }
            }
            POE_CHECK(index == affix.values.size());
        }
    }
}

POE_TEST("P5 currency transitions, all refusals and dry runs match the independent cases")
{
    for (const auto& row : Answers().at("currencyCases")) {
        try {
            const auto pack = ParsePack(CasePack(row));
            const auto* currency = pack.FindCurrency("currency.Fixture");
            POE_CHECK(currency);
            const auto before = Item(row.at("record"));
            const auto& expected = row.at("expected");
            std::vector<Gen1ItemRecord> uniques;
            for (const auto& unique : row.at("uniqueCandidates")) {
                uniques.push_back(Item(unique));
            }
            const Gen1CurrencyOptions options{ row.at("equipped").get<bool>(), row.value("questItem", false), uniques };
            const auto expectedResult = expected.at("result").get<std::string>();
            for (const unsigned seed : { 7, 439, 4444, 0x5036 }) {
                auto item = before;
                std::mt19937_64 rng(seed);
                const auto dry = ApplyGen1Currency(pack, *currency, item, rng, options, true);
                POE_CHECK(item == before && rng == std::mt19937_64(seed));
                POE_CHECK(dry == ExpectedResult(expected.value("dryRunResult", expectedResult)));
                const auto result = ApplyGen1Currency(pack, *currency, item, rng, options);
                POE_CHECK(result == ExpectedResult(expectedResult));
                if (result == Result::Applied) {
                    CheckTransition(expected, before, item);
                    CheckNewValues(pack, before, item);
                } else {
                    POE_CHECK(item == before);
                    if (result != Result::Destroyed) {
                        POE_CHECK(rng == std::mt19937_64(seed));
                    }
                }
            }
        } catch (const std::exception& error) {
            SkyrimPoE::Tests::Fail("currency case", __FILE__, __LINE__,
                row.at("name").get<std::string>() + ": " + error.what());
        }
    }
}

POE_TEST("Generation-one identification and currency name or retain rare records only on commit")
{
    auto source = EmptyPack();
    source["bases"].push_back(FixedBase("base.Test"));
    source["names"]["rarePrefixes"].push_back(
        { { "textKo", "별의" }, { "textEn", "Star" }, { "spawnWeights", Json::array({ Json::array({ "default", 1 }) }) } });
    source["names"]["rareSuffixes"].push_back(
        { { "textKo", "상처" }, { "textEn", "Scar" }, { "spawnWeights", Json::array({ Json::array({ "default", 1 }) }) } });
    source["affixes"] = {
        FixedAffix("affix.PrefixA", "prefix", "PrefixA"),
        FixedAffix("affix.PrefixB", "prefix", "PrefixB"),
        FixedAffix("affix.PrefixC", "prefix", "PrefixC"),
        FixedAffix("affix.SuffixA", "suffix", "SuffixA"),
        FixedAffix("affix.SuffixB", "suffix", "SuffixB"),
        FixedAffix("affix.SuffixC", "suffix", "SuffixC")
    };
    const auto pack = ParsePack(source);
    std::mt19937_64 rng(433);
    constexpr std::string_view rolledName = "별의 상처";
    constexpr std::string_view existingName = "기존 이름";
    const auto apply = [&](Gen1CurrencyAction action, Gen1ItemRecord& item, bool preview = false) {
        Gen1CurrencyDefinition currency{};
        currency.action = action;
        return ApplyGen1Currency(pack, currency, item, rng, {}, preview);
    };
    const auto rare = IdentifyGen1Item(pack, Gen1ItemFamily::Ring, {}, 1, Gen1Rarity::Rare, rng);
    POE_CHECK(rare && rare->rareName == rolledName);
    Gen1ItemRecord normal{ .baseId = "base.Test" };
    auto alchemy = normal;
    POE_CHECK(apply(Gen1CurrencyAction::Alchemy, alchemy) == Result::Applied && alchemy.rareName == rolledName);

    auto magic = normal;
    POE_CHECK(apply(Gen1CurrencyAction::Transmute, magic) == Result::Applied && magic.rareName.empty());
    auto beforePreview = magic;
    const auto rngBefore = rng;
    POE_CHECK(apply(Gen1CurrencyAction::Regal, magic, true) == Result::Applied);
    POE_CHECK(magic == beforePreview && rng == rngBefore);
    POE_CHECK(apply(Gen1CurrencyAction::Regal, magic) == Result::Applied && magic.rareName == rolledName);
    magic.rareName = existingName;
    POE_CHECK(apply(Gen1CurrencyAction::Chaos, magic) == Result::Applied && magic.rareName == rolledName);

    auto retained = magic;
    retained.rareName = existingName;
    POE_CHECK(apply(Gen1CurrencyAction::Exalt, retained) == Result::Applied && retained.rareName == existingName);
    POE_CHECK(apply(Gen1CurrencyAction::Divine, retained) == Result::Applied && retained.rareName == existingName);
    while (!retained.affixes.empty()) {
        POE_CHECK(apply(Gen1CurrencyAction::Annul, retained) == Result::Applied && retained.rareName == existingName);
    }
    POE_CHECK(retained.rarity == Gen1Rarity::Rare);

    auto legacy = magic;
    legacy.rareName.clear();
    POE_CHECK(apply(Gen1CurrencyAction::Divine, legacy, true) == Result::Applied && legacy.rareName.empty());
    POE_CHECK(apply(Gen1CurrencyAction::Divine, legacy) == Result::Applied && legacy.rareName == rolledName);
    auto namedCopy = legacy;
    const auto rngAfterFill = rng;
    POE_CHECK(apply(Gen1CurrencyAction::Annul, legacy) == Result::Applied);
    const auto rngAfterAnnul = rng;
    rng = rngAfterFill;
    POE_CHECK(apply(Gen1CurrencyAction::Annul, namedCopy) == Result::Applied);
    POE_CHECK(legacy == namedCopy && legacy.rareName == rolledName && rng == rngAfterAnnul);

    POE_CHECK(apply(Gen1CurrencyAction::Annul, beforePreview) == Result::Applied &&
        beforePreview.rarity == Gen1Rarity::Magic && beforePreview.affixes.empty() && beforePreview.rareName.empty());
    POE_CHECK(Gen1EquipmentDisplayName(pack, beforePreview, "검").empty());
}

POE_TEST("P5 alchemy can fill four when one candidate's dynamic tags would strand a roll")
{
    auto source = EmptyPack();
    source["bases"].push_back(FixedBase("base.Test"));
    source["currencies"].push_back(Currency("alchemy"));
    source["affixes"] = {
        FixedAffix("affix.Prefix1", "prefix", "Prefix1"),
        FixedAffix("affix.Prefix2", "prefix", "Prefix2"),
        FixedAffix("affix.Suffix1", "suffix", "Suffix1"),
        FixedAffix("affix.Suffix2", "suffix", "Suffix2"),
        FixedAffix("affix.Blocker", "prefix", "Blocker")
    };
    for (std::size_t i = 0; i < 4; ++i) {
        source["affixes"][i]["weightKey"] = { "block", "default" };
        source["affixes"][i]["weightVal"] = { 0, 1 };
        source["affixes"][i]["addTags"] = { "other_attached" };
    }
    auto& blocker = source["affixes"][4];
    blocker["addTags"] = { "block" };
    blocker["weightKey"] = { "other_attached", "default" };
    blocker["weightVal"] = { 0, 1 };
    // The blocker competes for Prefix1's group and can only be rolled first.
    blocker["group"] = "Prefix1";
    const auto pack = ParsePack(source);
    for (unsigned seed = 0; seed < 32; ++seed) {
        Gen1ItemRecord item;
        item.baseId = "base.Test";
        std::mt19937_64 rng(seed);
        POE_CHECK(ApplyGen1Currency(pack, *pack.FindCurrency("currency.Fixture"), item, rng) == Result::Applied);
        POE_CHECK(item.affixes.size() == 4);
        POE_CHECK(std::ranges::find(item.affixes, "affix.Blocker", &Gen1RolledAffix::affixId) == item.affixes.end());
    }
}

POE_TEST("P5 chance uses the configured rate and retains the item when the caller must destroy it")
{
    const auto& rows = Answers().at("currencyCases");
    const auto match = std::ranges::find_if(rows, [](const Json& row) { return row.at("name") == "chance-success"; });
    POE_CHECK(match != rows.end());
    auto row = *match;
    row.erase("ruleOverrides");
    const auto pack = ParsePack(CasePack(row));
    const auto* currency = pack.FindCurrency("currency.Fixture");
    POE_CHECK(currency);
    const auto before = Item(row.at("record"));
    const auto unique = Item(row.at("uniqueCandidates").at(0));
    const Gen1CurrencyOptions options{ .uniqueCandidates = std::span{ &unique, 1 } };
    std::mt19937_64 rng(0x5037);
    unsigned successes = 0;
    for (unsigned sample = 0; sample < kSamples; ++sample) {
        auto item = before;
        if (sample < 32) {
            const auto beforeDry = rng;
            POE_CHECK(ApplyGen1Currency(pack, *currency, item, rng, options, true) == Result::Applied);
            POE_CHECK(rng == beforeDry && item == before);
        }
        const auto result = ApplyGen1Currency(pack, *currency, item, rng, options);
        if (result == Result::Applied) {
            ++successes;
            POE_CHECK(item == unique);
        } else {
            POE_CHECK(result == Result::Destroyed && item == before);
        }
    }
    CheckProbability(successes, kSamples, Answers()["rules"]["chanceUniqueChance"].get<double>());
}

POE_TEST("P5 divine refuses when the only known value is fixed")
{
    auto source = EmptyPack();
    source["bases"].push_back(FixedBase("base.Test"));
    source["currencies"].push_back(Currency("divine"));
    auto affix = FixedAffix("affix.Fixed", "prefix", "Fixed");
    affix["lines"][0]["ranges"][0] = { 3, 3 };
    source["affixes"].push_back(std::move(affix));
    const auto pack = ParsePack(source);
    Gen1ItemRecord item;
    item.baseId = "base.Test";
    item.rarity = Gen1Rarity::Magic;
    item.affixes.push_back({ "affix.Fixed", Gen1AffixType::Prefix, { 3 } });
    const auto before = item;
    std::mt19937_64 rng(7);
    POE_CHECK(ApplyGen1Currency(pack, *pack.FindCurrency("currency.Fixture"), item, rng) == Result::NoRanges);
    POE_CHECK(item == before && rng == std::mt19937_64(7));
}

POE_TEST("P5 divine changes an eligible value with the supplied seed and rejects an empty rare")
{
    auto source = EmptyPack();
    source["bases"].push_back(FixedBase("base.Test"));
    source["currencies"].push_back(Currency("divine"));
    auto affix = FixedAffix("affix.Variable", "prefix", "Variable");
    affix["lines"][0]["ranges"][0] = { 1, 100 };
    source["affixes"].push_back(std::move(affix));
    const auto pack = ParsePack(source);
    const auto* currency = pack.FindCurrency("currency.Fixture");
    POE_CHECK(currency);
    Gen1ItemRecord item;
    item.baseId = "base.Test";
    item.rarity = Gen1Rarity::Rare;
    const auto empty = item;
    std::mt19937_64 rng(7);
    POE_CHECK(ApplyGen1Currency(pack, *currency, item, rng) == Result::NoRanges);
    POE_CHECK(item == empty && rng == std::mt19937_64(7));
    item.affixes.push_back({ "affix.Variable", Gen1AffixType::Prefix, { 1 } });
    const auto before = item;
    POE_CHECK(ApplyGen1Currency(pack, *currency, item, rng) == Result::Applied);
    POE_CHECK(item.affixes.size() == 1 && item.affixes.front().values.at(0) > 1);
    item.affixes.front().values[0] = 1;
    POE_CHECK(item == before);
}

POE_TEST("P5 chance filters invalid unique candidates in its preview and application")
{
    auto source = EmptyPack();
    source["bases"].push_back(FixedBase("base.Test"));
    source["currencies"].push_back(Currency("chance"));
    source["rules"]["chanceUniqueChance"] = 1;
    const auto pack = ParsePack(source);
    const auto* currency = pack.FindCurrency("currency.Fixture");
    POE_CHECK(currency);
    Gen1ItemRecord item;
    item.baseId = "base.Test";
    auto valid = item;
    valid.rarity = Gen1Rarity::Unique;
    valid.uniqueId = "unique.Valid";
    auto noUniqueId = valid;
    noUniqueId.uniqueId.clear();
    auto noBase = valid;
    noBase.baseId = "base.Unknown";
    auto wrongClass = valid;
    wrongClass.itemClass = Gen1ItemClass::Jewel;
    std::vector candidates{ noUniqueId, noBase, wrongClass };
    const auto before = item;
    std::mt19937_64 rng(7);
    auto options = Gen1CurrencyOptions{ .uniqueCandidates = candidates };
    POE_CHECK(ApplyGen1Currency(pack, *currency, item, rng, options, true) == Result::NoCandidates);
    POE_CHECK(ApplyGen1Currency(pack, *currency, item, rng, options) == Result::NoCandidates);
    POE_CHECK(item == before && rng == std::mt19937_64(7));

    candidates.push_back(valid);
    options.uniqueCandidates = candidates;
    for (unsigned seed = 0; seed < 32; ++seed) {
        item = before;
        rng.seed(seed);
        POE_CHECK(ApplyGen1Currency(pack, *currency, item, rng, options, true) == Result::Applied);
        POE_CHECK(item == before && rng == std::mt19937_64(seed));
        POE_CHECK(ApplyGen1Currency(pack, *currency, item, rng, options) == Result::Applied);
        POE_CHECK(item == valid);
    }
}

POE_TEST("P5 currencies reject invalid records and keep other currency actions unsupported")
{
    auto source = EmptyPack();
    source["bases"].push_back(FixedBase("base.Test"));
    source["affixes"] = { FixedAffix("affix.Prefix", "prefix", "Shared"),
        FixedAffix("affix.Suffix", "suffix", "Shared") };
    constexpr std::array actions{ "annul", "divine", "chance", "identify", "jeweller", "regret" };
    for (const auto* action : actions) {
        auto definition = Currency(action);
        definition["id"] = std::string("currency.") + action;
        if (std::string_view(action) == "jeweller") {
            definition["targetSockets"] = 3;
        }
        source["currencies"].push_back(std::move(definition));
    }
    const auto pack = ParsePack(source);
    Gen1ItemRecord item;
    item.baseId = "base.Test";
    const auto normal = item;
    std::mt19937_64 rng(7);
    for (const char* action : { "identify", "jeweller", "regret" }) {
        const auto* currency = pack.FindCurrency(std::string("currency.") + action);
        POE_CHECK(currency && ApplyGen1Currency(pack, *currency, item, rng) == Result::Unsupported);
        POE_CHECK(item == normal && rng == std::mt19937_64(7));
    }
    item.rarity = Gen1Rarity::Magic;
    item.affixes = { { "affix.NewOrUnknown", Gen1AffixType::Prefix, { 1 } } };
    POE_CHECK(ValidateGen1ItemAgainstPack(pack, item));
    item.affixes = { { "affix.Prefix", Gen1AffixType::Suffix, { 1 } } };
    auto invalidType = item;
    item.affixes = {
        { "affix.Prefix", Gen1AffixType::Prefix, { 1 } },
        { "affix.Suffix", Gen1AffixType::Suffix, { 1 } }
    };
    auto duplicateGroup = item;
    auto noBase = normal;
    noBase.baseId = "base.Missing";
    auto classMismatch = normal;
    classMismatch.itemClass = Gen1ItemClass::Jewel;
    for (const auto& invalid : { invalidType, duplicateGroup, noBase, classMismatch }) {
        POE_CHECK(ValidateGen1ItemRecord(invalid) && !ValidateGen1ItemAgainstPack(pack, invalid));
        for (const char* action : { "annul", "divine", "chance" }) {
            auto copy = invalid;
            const auto* currency = pack.FindCurrency(std::string("currency.") + action);
            POE_CHECK(currency && ApplyGen1Currency(pack, *currency, copy, rng) == Result::InvalidItem);
            POE_CHECK(copy == invalid && rng == std::mt19937_64(7));
        }
    }
}

POE_TEST("P5 alchemy rejects an oversized pool confined to three prefix slots")
{
    auto source = EmptyPack();
    source["bases"].push_back(FixedBase("base.Test"));
    source["currencies"].push_back(Currency("alchemy"));
    for (unsigned i = 0; i < 100; ++i) {
        const auto group = "Prefix" + std::to_string(i);
        source["affixes"].push_back(FixedAffix("affix." + group, "prefix", group));
    }
    const auto pack = ParsePack(source);
    Gen1ItemRecord item;
    item.baseId = "base.Test";
    const auto before = item;
    std::mt19937_64 rng(7);
    POE_CHECK(ApplyGen1Currency(pack, *pack.FindCurrency("currency.Fixture"), item, rng) == Result::NoCandidates);
    POE_CHECK(item == before && rng == std::mt19937_64(7));
}
