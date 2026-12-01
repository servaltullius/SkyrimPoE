#include "p5_item_test_data.h"

#include "core/Gen1ItemRoll.h"
#include "core/Gen1ItemStats.h"

using namespace SkyrimPoE::Tests::P5;

POE_TEST("P5 token families preserve physical slot groups and map crossbows to two hand or ranged")
{
    using Family = Gen1ItemFamily;
    using Group = TokenSlotGroup;
    const std::pair<Family, Group> mappings[]{
        { Family::OneHandMelee, Group::OneHandWeapon },
        { Family::TwoHandMelee, Group::TwoHandOrRangedWeapon },
        { Family::Bow, Group::TwoHandOrRangedWeapon },
        { Family::Crossbow, Group::TwoHandOrRangedWeapon },
        { Family::Shield, Group::Shield },
        { Family::Helmet, Group::Helmet },
        { Family::Body, Group::Body },
        { Family::Gloves, Group::Gloves },
        { Family::Boots, Group::Boots },
        { Family::Amulet, Group::Jewelry },
        { Family::Ring, Group::Jewelry },
        { Family::Belt, Group::Belt }
    };
    for (const auto& [family, group] : mappings) {
        POE_CHECK(Gen1TokenGroupForFamily(family) == group);
    }
    POE_CHECK(!Gen1TokenGroupForFamily(Family::Staff));
    POE_CHECK(!Gen1TokenGroupForFamily(Family::Jewel));
}

POE_TEST("P5 default crossbows are named playable unenchanted Dawnguard forms with positive value")
{
    using Kind = SkyrimWeaponKind;
    POE_CHECK(IsGen1TokenCrossbow("Dawnguard.esm", Kind::Crossbow, true, false, 1, "Crossbow"));
    POE_CHECK(IsGen1TokenCrossbow("DAWNGUARD.ESM", Kind::Crossbow, true, false, 1, "Crossbow"));
    POE_CHECK(!IsGen1TokenCrossbow("Dawnguard.esm", Kind::Bow, true, false, 1, "Crossbow"));
    POE_CHECK(!IsGen1TokenCrossbow("Dawnguard.esm", Kind::Crossbow, false, false, 1, "Crossbow"));
    POE_CHECK(!IsGen1TokenCrossbow("Dawnguard.esm", Kind::Crossbow, true, true, 1, "Crossbow"));
    POE_CHECK(!IsGen1TokenCrossbow("Dawnguard.esp", Kind::Crossbow, true, false, 1, "Crossbow"));
    POE_CHECK(!IsGen1TokenCrossbow("Other.esm", Kind::Crossbow, true, false, 1, "Crossbow"));
    POE_CHECK(!IsGen1TokenCrossbow("", Kind::Crossbow, true, false, 1, "Crossbow"));
    POE_CHECK(!IsGen1TokenCrossbow("Dawnguard.esm", Kind::Crossbow, true, false, 0, "Crossbow"));
    POE_CHECK(!IsGen1TokenCrossbow("Dawnguard.esm", Kind::Crossbow, true, false, -1, "Crossbow"));
    POE_CHECK(!IsGen1TokenCrossbow("Dawnguard.esm", Kind::Crossbow, true, false, 1, ""));
}

POE_TEST("P5 each token tier selects one crossbow from its position in the sorted pool")
{
    POE_CHECK(!Gen1TokenCrossbowIndex(1, 0));
    POE_CHECK(!Gen1TokenCrossbowIndex(0, 5));
    POE_CHECK(!Gen1TokenCrossbowIndex(6, 5));
    constexpr std::array<std::size_t, 5> twoCandidates{ 0, 0, 0, 1, 1 };
    constexpr std::array<std::size_t, 5> sevenCandidates{ 0, 1, 2, 4, 5 };
    for (std::uint8_t tier = 1; tier <= kItemTierCount; ++tier) {
        POE_CHECK(Gen1TokenCrossbowIndex(tier, 1) == 0);
        POE_CHECK(Gen1TokenCrossbowIndex(tier, 2) == twoCandidates[tier - 1]);
        POE_CHECK(Gen1TokenCrossbowIndex(tier, 7) == sevenCandidates[tier - 1]);
    }
}

POE_TEST("P5 token preflight and identification both require a level-eligible rollable base")
{
    auto source = EmptyPack();
    source["bases"].push_back(FixedBase("base.No_Affixes", "Crossbow"));
    auto usable = FixedBase("base.Eligible", "Crossbow");
    usable["tags"].push_back("crossbow");
    usable["req"]["level"] = 8;
    source["bases"].push_back(std::move(usable));
    auto prefix = FixedAffix("affix.Crossbow_Mod", "prefix", "Crossbow_Group");
    prefix["level"] = 10;
    prefix["weightKey"] = { "crossbow", "default" };
    prefix["weightVal"] = { 1, 0 };
    source["affixes"].push_back(std::move(prefix));

    const auto pack = ParsePack(source);
    const auto classification = ClassifyGen1Equipment(SkyrimWeaponKind::Crossbow);
    POE_CHECK(classification.has_value());
    const auto& category = classification.value();
    POE_CHECK(category.family == Gen1ItemFamily::Crossbow && !category.defence);
    const auto level = pack.Rules().tokenTierItemLevel.front();
    const auto canIdentify = [&](std::uint32_t itemLevel, Gen1Rarity rarity) {
        return CanIdentifyGen1Item(pack, category.family, category.defence, itemLevel, rarity);
    };
    POE_CHECK(level == 10);
    POE_CHECK(!canIdentify(level - 1, Gen1Rarity::Magic));
    POE_CHECK(!canIdentify(level, Gen1Rarity::Normal));
    POE_CHECK(!canIdentify(level, Gen1Rarity::Unique));
    POE_CHECK(canIdentify(level, Gen1Rarity::Magic));

    std::mt19937_64 rng(373);
    POE_CHECK(!IdentifyGen1Item(pack, category.family, category.defence, level - 1, Gen1Rarity::Magic, rng));
    for (int sample = 0; sample < 16; ++sample) {
        const auto item = IdentifyGen1Item(pack, category.family, category.defence, level, Gen1Rarity::Magic, rng);
        POE_CHECK(item.has_value());
        const auto& record = item.value();
        POE_CHECK(record.baseId == "base.Eligible" && record.itemLevel == level);
        POE_CHECK(record.affixes.size() == 1 && record.affixes.front().affixId == "affix.Crossbow_Mod");
    }
}
