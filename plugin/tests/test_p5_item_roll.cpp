#include "p5_item_test_data.h"

#include "core/Gen1ItemRoll.h"

#include <algorithm>
#include <set>

using namespace SkyrimPoE::Tests::P5;

namespace
{
    Gen1ItemRecord CandidateRecord(const Json& row, const Gen1ItemPack& pack)
    {
        Gen1ItemRecord item;
        item.baseId = row.at("baseId").get<std::string>();
        item.itemLevel = row.at("itemLevel").get<std::uint32_t>();
        item.rarity = Gen1Rarity::Rare;
        const auto* base = pack.FindBase(item.baseId);
        POE_CHECK(base);
        item.itemClass = base->family == Gen1ItemFamily::Jewel ? Gen1ItemClass::Jewel : Gen1ItemClass::Equipment;
        for (const auto& id : row.at("attached")) {
            const auto* affix = pack.FindAffix(id.get<std::string>());
            POE_CHECK(affix);
            item.affixes.push_back({ affix->id, affix->type, {} });
        }
        return item;
    }

    void CheckCandidates(const Json& row, std::string_view type, const std::vector<const Gen1Affix*>& actual)
    {
        auto expected = row.at("expected").at(std::string(type)).get<std::vector<std::string>>();
        std::ranges::sort(expected);
        std::vector<std::string> ids;
        for (const auto* affix : actual) {
            ids.push_back(affix->id);
        }
        std::ranges::sort(ids);
        if (ids != expected) {
            SkyrimPoE::Tests::Fail("candidate IDs match PoB", __FILE__, __LINE__,
                row.at("name").get<std::string>() + " " + std::string(type));
        }
    }
}

POE_TEST("P5 affix candidates match independent PoB cases")
{
    for (const auto& row : Answers().at("candidateCases")) {
        const auto pack = ParsePack(CasePack(row));
        const auto candidates = GetGen1AffixCandidates(pack, CandidateRecord(row, pack), Minimum(row));
        CheckCandidates(row, "prefix", candidates.prefix);
        CheckCandidates(row, "suffix", candidates.suffix);
    }
}

POE_TEST("P5 affix filters pending rows and uses a shared group across prefix and suffix")
{
    auto source = EmptyPack();
    source["bases"].push_back(FixedBase("base.Test"));
    source["affixes"] = {
        FixedAffix("affix.Prefix", "prefix", "Shared"),
        FixedAffix("affix.Suffix", "suffix", "Shared"),
        FixedAffix("affix.Pending", "prefix", "Pending"),
        FixedAffix("affix.Jewel", "prefix", "Jewel")
    };
    source["affixes"][2]["rollable"] = false;
    source["affixes"][3]["domain"] = "jewel";
    const auto pack = ParsePack(source);
    Gen1ItemRecord item;
    item.baseId = "base.Test";
    item.rarity = Gen1Rarity::Rare;
    const auto all = GetGen1AffixCandidates(pack, item);
    POE_CHECK(all.prefix.size() == 1 && all.suffix.size() == 1);
    item.affixes.push_back({ "affix.Prefix", Gen1AffixType::Prefix, { 2 } });
    auto blocked = GetGen1AffixCandidates(pack, item);
    POE_CHECK(blocked.prefix.empty() && blocked.suffix.empty());
    item.affixes[0] = { "affix.Suffix", Gen1AffixType::Suffix, { 2 } };
    blocked = GetGen1AffixCandidates(pack, item);
    POE_CHECK(blocked.prefix.empty() && blocked.suffix.empty());
}

POE_TEST("P5 group and tier weights meet the independent probabilities in 200000 rolls per case")
{
    std::mt19937_64 rng(0x5032);
    for (const auto& row : Answers().at("probabilityCases")) {
        const auto& rows = Answers().at("candidateCases");
        const auto match = std::ranges::find_if(rows, [&](const Json& candidate) {
            return candidate.at("name") == row.at("candidateCase");
        });
        POE_CHECK(match != rows.end());
        const auto pack = ParsePack(CasePack(*match));
        const auto candidates = GetGen1AffixCandidates(pack, CandidateRecord(*match, pack), Minimum(*match));
        const auto& side = row.at("type") == "prefix" ? candidates.prefix : candidates.suffix;
        std::map<std::string, unsigned, std::less<>> tiers, groups;
        for (unsigned sample = 0; sample < kSamples; ++sample) {
            const auto affix = RollGen1AffixFromCandidates(side, pack.Rules().tierWeightBase, rng);
            POE_CHECK(affix);
            ++tiers[affix->affixId];
            ++groups[pack.FindAffix(affix->affixId)->group];
        }
        const auto& groupProbabilities = row.at("groupProbabilities");
        POE_CHECK(groups.size() == groupProbabilities.size());
        for (const auto& [group, probability] : groupProbabilities.items()) {
            CheckProbability(groups.at(group), kSamples, probability.get<double>());
        }
        for (const auto& [id, probability] : row.at("tierProbabilities").items()) {
            const auto& group = pack.FindAffix(id)->group;
            const auto conditional = probability.get<double>();
            CheckProbability(tiers[id], kSamples, conditional * groupProbabilities.at(group).get<double>());
            CheckProbability(tiers[id], groups.at(group), conditional);
        }
    }
}

POE_TEST("P5 magic and rare mod count weights meet the project probabilities in 200000 rolls per case")
{
    const auto pack = ParsePack(EmptyPack());
    std::mt19937_64 rng(0x5033);
    for (const auto& row : Answers().at("countDistributions")) {
        const auto itemClass = ItemClass(row.at("itemClass").get<std::string>());
        const auto rarity = Rarity(row.at("rarity").get<std::string>());
        std::array<unsigned, 7> counts{};
        for (unsigned sample = 0; sample < kSamples; ++sample) {
            ++counts.at(RollGen1ModCount(pack.Rules(), itemClass, rarity, rng));
        }
        for (std::size_t count = 0; count < counts.size(); ++count) {
            CheckProbability(counts[count], kSamples, row["probabilities"].value(std::to_string(count), 0.0));
        }
    }
}

POE_TEST("P5 identification selects a base, shares the belt slot roll and tolerates a partially filled rare")
{
    auto source = EmptyPack();
    source["bases"].push_back(Answers()["bases"]["base.Rawhide_Belt"]);
    auto top = source["bases"][0];
    top["id"] = "base.Second_Belt";
    top["req"]["level"] = 20;
    source["bases"].push_back(top);
    top["id"] = "base.First_Belt";
    source["bases"].push_back(top);
    source["affixes"].push_back(Answers()["affixes"]["affix.IncreasedLife1"]);
    const auto pack = ParsePack(source);
    std::mt19937_64 rng(0x5034);
    for (unsigned i = 0; i < 60; ++i) {
        const auto item = IdentifyGen1Item(pack, Gen1ItemFamily::Belt, std::nullopt, 1, Gen1Rarity::Rare, rng);
        POE_CHECK(item && item->baseId == "base.Rawhide_Belt" && item->affixes.size() == 1);
        POE_CHECK(item->implicitValues.size() == 2 && item->implicitValues.back() == item->charmSlots);
        POE_CHECK(item->charmSlots >= 1 && item->charmSlots <= 3);
    }
    const auto* first = SelectGen1UntrackedBase(pack, Gen1ItemFamily::Belt, std::nullopt, 20);
    POE_CHECK(first && first->id == "base.First_Belt");
    POE_CHECK(!SelectGen1UntrackedBase(pack, Gen1ItemFamily::Belt, std::nullopt, 0));
    POE_CHECK(!IdentifyGen1Item(pack, Gen1ItemFamily::Belt, Gen1Defence::Heavy, 99, Gen1Rarity::Rare, rng));
    source["affixes"] = Json::array();
    POE_CHECK(!IdentifyGen1Item(ParsePack(source), Gen1ItemFamily::Belt, std::nullopt, 1, Gen1Rarity::Rare, rng));
}

POE_TEST("P5 affix choice uses open sides only and rounds each range at its own precision")
{
    auto source = EmptyPack();
    source["bases"].push_back(FixedBase("base.Test"));
    auto prefix = FixedAffix("affix.Prefix", "prefix", "Prefix");
    prefix["lines"][0]["ranges"] = Json::array({ { -4, 5 }, { 1.1, 1.14 }, { 0.5, 0.5 } });
    source["affixes"] = { prefix, FixedAffix("affix.Suffix", "suffix", "Suffix") };
    const auto pack = ParsePack(source);
    Gen1ItemRecord item;
    item.baseId = "base.Test";
    item.rarity = Gen1Rarity::Magic;
    std::mt19937_64 rng(0x5035);
    unsigned prefixes = 0;
    for (unsigned sample = 0; sample < kSamples; ++sample) {
        const auto roll = RollGen1Affix(pack, item, rng);
        POE_CHECK(roll);
        if (roll->type == Gen1AffixType::Prefix) {
            ++prefixes;
            POE_CHECK(roll->values.size() == 3);
            const auto integer = roll->values[0];
            const auto decimal = roll->values[1];
            POE_CHECK(integer >= -4 && integer <= 5 && integer == std::round(integer));
            POE_CHECK(decimal >= 1.1 && decimal <= 1.14);
            // Exactly the double of the decimal literal (1.10, 1.11, ..., 1.14), not merely close to it.
            POE_CHECK(decimal == std::round(decimal * 100) / 100);
            POE_CHECK(roll->values[2] == 0.5);
        }
    }
    CheckProbability(prefixes, kSamples, 0.5);
    item.affixes.push_back({ "affix.Prefix", Gen1AffixType::Prefix, { 3, 1.11, 0.5 } });
    POE_CHECK(RollGen1Affix(pack, item, rng)->type == Gen1AffixType::Suffix);
}

POE_TEST("P5 decimal grid rolls all ten values from 6 to 6.9 uniformly")
{
    auto source = EmptyPack();
    auto affix = FixedAffix("affix.Decimal", "prefix", "Decimal");
    affix["lines"][0]["ranges"][0] = { 6, 6.9 };
    source["affixes"].push_back(std::move(affix));
    const auto pack = ParsePack(source);
    const auto* def = pack.FindAffix("affix.Decimal");
    POE_CHECK(def);
    std::mt19937_64 rng(0x5041);
    std::array<unsigned, 10> counts{};
    for (unsigned sample = 0; sample < kSamples; ++sample) {
        const auto roll = RollGen1ItemValues(def->lines, rng);
        POE_CHECK(roll.size() == 1 && roll[0] >= 6 && roll[0] <= 6.9);
        const double offset = (roll[0] - 6) * 10;
        const auto step = static_cast<std::size_t>(std::lround(offset));
        POE_CHECK(roll[0] == static_cast<double>(60 + step) / 10);
        ++counts.at(step);
    }
    for (const auto count : counts) {
        CheckProbability(count, kSamples, .1);
    }
}

POE_TEST("P5 identification uses each rarity and class distribution and rejects normal and unique without RNG")
{
    auto source = EmptyPack();
    auto belt = FixedBase("base.Belt", "Belt");
    belt["charmSlots"] = { 1, 1 };
    belt["implicitLines"] = Json::array({
        { { "template", "Has # Charm Slot" }, { "ranges", Json::array({ { 1, 1 } }) } }
    });
    source["bases"].push_back(std::move(belt));
    source["bases"].push_back(FixedBase("base.Jewel", "Jewel"));
    for (int i = 0; i < 6; ++i) {
        const auto suffix = std::to_string(i);
        const auto type = i < 3 ? "prefix" : "suffix";
        source["affixes"].push_back(FixedAffix("affix.Belt" + suffix, type, "Belt" + suffix));
        auto jewel = FixedAffix("affix.Jewel" + suffix, type, "Jewel" + suffix);
        jewel["domain"] = "jewel";
        source["affixes"].push_back(std::move(jewel));
    }
    const auto pack = ParsePack(source);
    std::mt19937_64 rng(0x5042);
    for (const auto rarity : { Gen1Rarity::Normal, Gen1Rarity::Unique }) {
        const auto before = rng;
        POE_CHECK(!IdentifyGen1Item(pack, Gen1ItemFamily::Belt, std::nullopt, 50, rarity, rng));
        POE_CHECK(rng == before);
    }
    for (const auto& row : Answers().at("countDistributions")) {
        const bool jewel = row.at("itemClass") == "jewel";
        const auto family = jewel ? Gen1ItemFamily::Jewel : Gen1ItemFamily::Belt;
        const auto rarity = Rarity(row.at("rarity").get<std::string>());
        std::set<std::size_t> counts;
        for (unsigned i = 0; i < 100; ++i) {
            const auto item = IdentifyGen1Item(pack, family, std::nullopt, 50, rarity, rng);
            POE_CHECK(item && ValidateGen1ItemRecord(*item));
            POE_CHECK(item->charmSlots == (jewel ? 0 : 1));
            if (!jewel) {
                POE_CHECK(item->implicitValues == std::vector<double>{ 1 });
            }
            const auto count = item->affixes.size();
            POE_CHECK(row.at("probabilities").contains(std::to_string(count)));
            counts.insert(count);
        }
        POE_CHECK(counts.size() == row.at("probabilities").size());
    }
}

POE_TEST("P5 untracked armour and weapons resolve the exact bases from the independent curve levels")
{
    using Family = Gen1ItemFamily;
    using Defence = Gen1Defence;
    const std::map<std::string, Family> families{
        { "Body", Family::Body }, { "Helmet", Family::Helmet }, { "Gloves", Family::Gloves },
        { "Boots", Family::Boots }, { "Shield", Family::Shield }, { "Bow", Family::Bow },
        { "Crossbow", Family::Crossbow }, { "OneHandMelee", Family::OneHandMelee }, { "TwoHandMelee", Family::TwoHandMelee }
    };
    const std::map<std::string, Defence> defences{
        { "armour", Defence::Heavy }, { "evasion", Defence::Light }, { "energyShield", Defence::Clothing }
    };
    auto source = EmptyPack();
    std::set<std::string> ids;
    const auto addBase = [&](const Json& point) {
        if (!point.is_null()) {
            const auto id = point.at("baseId").get<std::string>();
            if (ids.insert(id).second) {
                source["bases"].push_back(Answers().at("bases").at(id));
            }
        }
    };
    const auto& rows = Answers().at("curveCases");
    for (const auto& row : rows) {
        const auto index = row.at("level").get<std::uint32_t>() - 1;
        for (const auto& [family, values] : row.at("defence").items()) {
            for (const auto& [defence, point] : values.items()) {
                auto& curve = source["curves"]["defence"][family][defence];
                if (curve.is_null()) curve = std::vector<Json>(100, nullptr);
                curve[index] = point;
                addBase(point);
            }
        }
        for (const auto& [family, point] : row.at("weapons").items()) {
            auto& curve = source["curves"]["weapons"][family];
            if (curve.is_null()) curve = std::vector<Json>(100, nullptr);
            curve[index] = point;
            addBase(point);
        }
    }
    const auto pack = ParsePack(source);
    for (const auto& row : rows) {
        const auto level = row.at("level").get<std::uint32_t>();
        for (const auto& [familyName, values] : row.at("defence").items()) {
            const auto family = families.at(familyName);
            for (const auto& [defenceName, point] : values.items()) {
                const auto defence = defences.at(defenceName);
                const auto* base = SelectGen1UntrackedBase(pack, family, defence, level);
                if (point.is_null()) {
                    POE_CHECK(!base);
                } else {
                    const std::array valuesPerType{ base ? base->armour : 0,
                        base ? base->evasion : 0, base ? base->energyShield : 0 };
                    POE_CHECK(base && base->id == point.at("baseId").get<std::string>());
                    POE_CHECK(valuesPerType.at(static_cast<std::size_t>(defence)) == point.at("value").get<double>());
                }
            }
        }
        for (const auto& [familyName, point] : row.at("weapons").items()) {
            const auto* base = SelectGen1UntrackedBase(pack, families.at(familyName), std::nullopt, level);
            if (point.is_null()) {
                POE_CHECK(!base);
            } else {
                POE_CHECK(base && base->id == point.at("baseId").get<std::string>());
                POE_CHECK(base->weapon.physMin == point.at("physMin").get<double>());
                POE_CHECK(base->weapon.physMax == point.at("physMax").get<double>());
                POE_CHECK(base->weapon.critChance == point.at("critChance").get<double>());
                POE_CHECK(base->weapon.attackRate == point.at("attackRate").get<double>());
                POE_CHECK(base->req.level == point.at("req").at("level").get<std::uint32_t>());
            }
        }
    }
}

POE_TEST("P5 rolls from another build are refitted only where the current definition no longer accepts them")
{
    const auto line = [](std::string_view text, Json ranges) {
        return Json{ { "template", text }, { "ranges", std::move(ranges) } };
    };
    auto source = EmptyPack();
    for (const auto* id : { "base.Same", "base.Lost", "base.Gained", "base.Moved" }) {
        source["bases"].push_back(FixedBase(id));
    }
    source["bases"][0]["implicitLines"] = Json::array({ line("+# to Strength", Json::array({ { 10, 20 } })) });
    source["bases"][1]["implicitLines"] = Json::array({ line("Cannot be Frozen", Json::array()) });
    source["bases"][2]["implicitLines"] = Json::array({ line("+# to Strength", Json::array({ { 10, 20 } })),
        line("+# to Dexterity", Json::array({ { 5, 6 } })) });
    source["bases"][3]["implicitLines"] = Json::array({ line("+# to Dexterity", Json::array({ { 1, 4 } })) });
    auto belt = Answers()["bases"]["base.Rawhide_Belt"];
    POE_CHECK(belt["implicitLines"].size() == 2 && belt["charmSlots"] == Json({ 1, 3 }));
    belt["implicitLines"][0]["ranges"] = Json::array({ { 50, 60 } });
    auto fewerSlots = belt;
    fewerSlots["id"] = "base.Fewer_Slots";
    fewerSlots["charmSlots"] = { 1, 2 };
    fewerSlots["implicitLines"][1]["ranges"] = Json::array({ { 1, 2 } });
    source["bases"].push_back(std::move(fewerSlots));
    source["bases"].push_back(std::move(belt));
    source["affixes"] = {
        FixedAffix("affix.Same", "prefix", "Same"), FixedAffix("affix.Wider", "suffix", "Wider")
    };
    source["affixes"][1]["lines"].push_back(source["affixes"][1]["lines"][0]);
    const auto pack = ParsePack(source);

    std::mt19937_64 rng(0x5061);
    const auto untouchedRng = rng;
    Gen1ItemRecord item;
    item.rarity = Gen1Rarity::Rare;
    item.baseId = "base.Same";
    item.implicitValues = { 10 };
    item.affixes = { { "affix.Same", Gen1AffixType::Prefix, { 3 } }, { "affix.Gone", Gen1AffixType::Suffix, { 7 } } };
    auto refitted = item;
    POE_CHECK(!RefitGen1ItemRolls(pack, refitted, rng) && refitted == item && rng == untouchedRng);
    refitted.baseId = item.baseId = "base.Missing";
    POE_CHECK(!RefitGen1ItemRolls(pack, refitted, rng) && refitted == item && rng == untouchedRng);

    item.affixes.back() = { "affix.Wider", Gen1AffixType::Suffix, { 2 } };
    const auto refit = [&](std::string_view baseId, std::vector<double> values) {
        auto next = item;
        next.baseId = baseId;
        next.implicitValues = std::move(values);
        POE_CHECK(RefitGen1ItemRolls(pack, next, rng));
        POE_CHECK(next.affixes[0] == item.affixes[0]);
        POE_CHECK(next.affixes[1].values.size() == 2 &&
            std::ranges::all_of(next.affixes[1].values, [](double value) { return value >= 1 && value <= 3; }));
        POE_CHECK(next.rarity == item.rarity && next.itemLevel == item.itemLevel && next.charmSlots == item.charmSlots);
        const auto settled = next;
        const auto settledRng = rng;
        POE_CHECK(!RefitGen1ItemRolls(pack, next, rng) && next == settled && rng == settledRng);
        return next.implicitValues;
    };
    for (unsigned sample = 0; sample < 50; ++sample) {
        POE_CHECK(refit("base.Same", { 20 }) == std::vector<double>{ 20 });
        POE_CHECK(refit("base.Lost", { 15 }).empty());
        // One modifier left its new range. The other keeps the roll the player already has.
        const auto narrowed = refit("base.Gained", { 20, 9 });
        POE_CHECK(narrowed.size() == 2 && narrowed[0] == 20 && narrowed[1] >= 5 && narrowed[1] <= 6);
        const auto gained = refit("base.Gained", { 15 });
        POE_CHECK(gained.size() == 2 && gained[0] >= 10 && gained[0] <= 20 && gained[1] >= 5 && gained[1] <= 6);
        // The count is unchanged here, but 35 belonged to a different modifier.
        const auto moved = refit("base.Moved", { 35 });
        POE_CHECK(moved.size() == 1 && moved[0] >= 1 && moved[0] <= 4);
    }
    // Charms may already sit in the slots, so refitting the other line never changes their number.
    for (unsigned slots = 1; slots <= 3; ++slots) {
        item.charmSlots = static_cast<std::uint8_t>(slots);
        const auto values = refit("base.Rawhide_Belt", { 35, static_cast<double>(slots) });
        POE_CHECK(values.size() == 2 && values[0] >= 50 && values[0] <= 60 && values[1] == slots);
        // Even when the belt now allows fewer, the modifier keeps naming the slots the item has.
        const auto fewer = refit("base.Fewer_Slots", { 35, static_cast<double>(slots) });
        POE_CHECK(fewer.size() == 2 && fewer[0] >= 50 && fewer[0] <= 60 && fewer[1] == slots);
    }
}
