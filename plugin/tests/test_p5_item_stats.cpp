#include "p5_item_test_data.h"

#include "core/Gen1ItemRoll.h"
#include "core/Gen1ItemStats.h"
#include "core/Gen1Currency.h"
#include "core/ContentFeatures.h"
#include "core/StatEngine.h"

#include <algorithm>
#include <map>
#include <set>

using namespace SkyrimPoE::Tests::P5;

namespace
{
    const Gen1ItemPack& ItemPack()
    {
        static const auto pack = [] {
            Gen1ItemPack value;
            std::string error;
            if (!value.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "items.json", &error)) {
                throw std::runtime_error(error);
            }
            return value;
        }();
        return pack;
    }

    Json Numbers(const Gen1EquipmentValues& values)
    {
        return {
            { "armour", values.armour }, { "evasion", values.evasion }, { "energyShield", values.energyShield },
            { "blockChance", values.blockChance }, { "physMin", values.weapon.physMin },
            { "physMax", values.weapon.physMax }, { "critChance", values.weapon.critChance },
            { "attackRate", values.weapon.attackRate }, { "critDamageBonusPct", values.weaponLocal.critDamageBonusPct },
            { "fire", { values.fire.min, values.fire.max } }, { "cold", { values.cold.min, values.cold.max } },
            { "lightning", { values.lightning.min, values.lightning.max } }
        };
    }

    Gen1Requirements Requirements(const Json& row)
    {
        return { row.at("level"), row.at("str"), row.at("dex"), row.at("int") };
    }

    // UI 페이로드의 "local" 객체를 정답표(Numbers)와 같은 모양으로 바꾼다.
    Json PayloadLocalNumbers(const Json& local)
    {
        return {
            { "armour", local.at("armour") }, { "evasion", local.at("evasion") },
            { "energyShield", local.at("energyShield") }, { "blockChance", local.at("blockChance") },
            { "physMin", local.at("weaponPhysMin") }, { "physMax", local.at("weaponPhysMax") },
            { "critChance", local.at("weaponCritChance") }, { "attackRate", local.at("weaponAttackRate") },
            { "critDamageBonusPct", local.at("critDamageBonusPct") },
            { "fire", { local.at("localFlatFireMin"), local.at("localFlatFireMax") } },
            { "cold", { local.at("localFlatColdMin"), local.at("localFlatColdMax") } },
            { "lightning", { local.at("localFlatLightningMin"), local.at("localFlatLightningMax") } }
        };
    }
}

POE_TEST("P5 tracked equipment local stats and global lines match the independent PoB answer cases")
{
    const auto& pack = ItemPack();
    std::set<std::string> checkedLocalTemplates;
    const auto checkLines = [&](const auto& lines) {
        for (const auto& line : lines) {
            if (line.scope == Gen1LineScope::Local && !line.statKey.empty()) {
                checkedLocalTemplates.insert(line.textTemplate);
            }
        }
    };

    for (const auto& row : Answers().at("localStatCases")) {
        const auto item = Item(row.at("record"));
        const auto* base = pack.FindBase(item.baseId);
        POE_CHECK(base);
        checkLines(base->implicitLines);
        for (const auto& rolled : item.affixes) {
            const auto* affix = pack.FindAffix(rolled.affixId);
            POE_CHECK(affix);
            checkLines(affix->lines);
        }
        const auto stats = ComputeGen1ItemStats(pack, { base->family, std::nullopt }, 1, &item);
        POE_CHECK(stats && stats->baseId == item.baseId && stats->itemLevel == item.itemLevel);
        const auto& expected = row.at("expected");
        const auto actual = Numbers(stats->local);
        if (actual != expected.at("local")) {
            SkyrimPoE::Tests::Fail("PoB local equipment values match", __FILE__, __LINE__,
                row.at("name").get<std::string>() + " " + actual.dump());
        }
        POE_CHECK(stats->requirements == Requirements(expected.at("requirements")));
        POE_CHECK(Json(PassiveStatParser::Describe(stats->global)) == expected.at("global"));
        // 장비 탭 페이로드도 같은 로컬 수치를 싣는다(정답표와 직접 대조).
        const auto payload = BuildGen1EquipmentPayload(pack, item);
        POE_CHECK(payload && payload->contains("local"));
        if (payload && PayloadLocalNumbers(payload->at("local")) != expected.at("local")) {
            SkyrimPoE::Tests::Fail("equipment payload local values match PoB", __FILE__, __LINE__,
                row.at("name").get<std::string>() + " " + payload->at("local").dump());
        }
        const auto& expectedBase = Answers().at("bases").at(item.baseId);
        const auto actualBase = Numbers(stats->base);
        for (const char* key : { "armour", "evasion", "energyShield", "blockChance",
                                  "physMin", "physMax", "critChance", "attackRate" }) {
            POE_CHECK(actualBase.at(key) == expectedBase.at(key));
        }
    }
    POE_CHECK(checkedLocalTemplates.size() == 20);
}

POE_TEST("P5 untracked equipment selects the independent curve base at the exile level")
{
    const auto& pack = ItemPack();
    const std::map<std::string, Gen1ItemFamily> families{
        { "Body", Gen1ItemFamily::Body }, { "OneHandMelee", Gen1ItemFamily::OneHandMelee },
        { "Crossbow", Gen1ItemFamily::Crossbow }
    };
    const std::map<std::string, Gen1Defence> defences{
        { "heavy", Gen1Defence::Heavy }, { "light", Gen1Defence::Light }, { "clothing", Gen1Defence::Clothing }
    };
    for (const auto& row : Answers().at("untrackedStatCases")) {
        const auto family = families.at(row.at("family").get<std::string>());
        const auto defence = row.at("defence").is_null() ? std::nullopt :
            std::optional{ defences.at(row.at("defence").get<std::string>()) };
        const auto level = row.at("exileLevel").get<std::uint32_t>();
        const auto& expected = row.at("expected");
        const auto stats = ComputeGen1ItemStats(pack, { family, defence }, level);
        POE_CHECK(stats && stats->baseId == expected.at("baseId").get<std::string>() && stats->itemLevel == level);
        const auto& expectedBase = Answers().at("bases").at(stats->baseId);
        const auto actualBase = Numbers(stats->base);
        for (const char* key : { "armour", "evasion", "energyShield", "blockChance",
                                  "physMin", "physMax", "critChance", "attackRate" }) {
            POE_CHECK(actualBase.at(key) == expectedBase.at(key));
        }
        POE_CHECK(stats->requirements == Requirements(expectedBase.at("req")));
        // 미추적 장비 카드도 곡선 베이스의 로컬 수치를 싣는다(요구치는 0, 결정 377).
        const auto card = BuildGen1EquipmentPayload(pack, { family, defence }, level);
        POE_CHECK(card && card->at("baseId") == stats->baseId && card->contains("local"));
        if (card) {
            const auto local = PayloadLocalNumbers(card->at("local"));
            POE_CHECK(local == Numbers(stats->local));
            for (const char* key : { "armour", "evasion", "energyShield", "physMin", "physMax", "attackRate" }) {
                if (expectedBase.at(key).get<double>() > 0.0) {
                    POE_CHECK(local.at(key).get<double>() > 0.0);
                }
            }
        }
    }
    POE_CHECK(!ComputeGen1ItemStats(pack, { Gen1ItemFamily::Shield, Gen1Defence::Clothing }, 1));

    // The level-22 one-hand curve selects Warpick, whose real implicit has a range.
    const auto& warpick = Answers().at("bases").at("base.Warpick");
    const auto level = warpick.at("req").at("level").get<std::uint32_t>();
    const auto weapon = ComputeGen1ItemStats(pack, { Gen1ItemFamily::OneHandMelee, {} }, level);
    POE_CHECK(weapon && weapon->baseId == "base.Warpick");
    const auto minimum = warpick.at("implicitLines").at(0).at("ranges").at(0).at(0).get<double>();
    POE_CHECK(weapon->local.weaponLocal.critDamageBonusPct == minimum);
}

POE_TEST("P5 staff uses the two-handed PoE category without displacing the Skyrim off hand")
{
    using enum SkyrimWeaponKind;
    const auto shield = GetGen1HandLayout(Staff, NotAWeapon, true);
    POE_CHECK(shield.keepOffHand && !shield.leftWeaponSlot);
    const auto leftSword = GetGen1HandLayout(Staff, OneHandSword, false);
    POE_CHECK(leftSword.keepOffHand && leftSword.leftWeaponSlot == EquipSlot::OffHand);
    const auto onlyLeftStaff = GetGen1HandLayout(NotAWeapon, Staff, false);
    POE_CHECK(onlyLeftStaff.keepOffHand && onlyLeftStaff.leftWeaponSlot == EquipSlot::MainHand);
    const auto rightSword = GetGen1HandLayout(OneHandSword, Staff, false);
    POE_CHECK(rightSword.keepOffHand && rightSword.leftWeaponSlot == EquipSlot::OffHand);
    const auto greatsword = GetGen1HandLayout(TwoHandSword, Staff, true);
    POE_CHECK(!greatsword.keepOffHand && !greatsword.leftWeaponSlot);
}

POE_TEST("P5 untracked accessories contribute no PoE base or implicit, while tracked accessories still do")
{
    const auto& pack = ItemPack();
    for (const auto family : { Gen1ItemFamily::Ring, Gen1ItemFamily::Amulet, Gen1ItemFamily::Belt }) {
        const Gen1EquipmentCategory category{ family, {} };
        POE_CHECK(SelectGen1UntrackedBase(pack, family, {}, 100));
        POE_CHECK(!ComputeGen1ItemStats(pack, category, 100));
        POE_CHECK(!BuildGen1EquipmentPayload(pack, category, 100));
    }

    Gen1ItemRecord amulet;
    amulet.baseId = "base.Amber_Amulet";
    const auto* base = pack.FindBase(amulet.baseId);
    POE_CHECK(base && base->implicitLines.size() == 1 && base->implicitLines.front().ranges.size() == 1);
    amulet.implicitValues.push_back(base->implicitLines.front().ranges.front().min);
    const auto stats = ComputeGen1ItemStats(pack, { Gen1ItemFamily::Amulet, {} }, 100, &amulet);
    POE_CHECK(stats && stats->isTracked && stats->global.flatStr == amulet.implicitValues.front());
}

POE_TEST("Armour material runs from 0.9 to 1.3 between the two reference pieces")
{
    // 중갑 몸통: 철 25, 강철 32, 오크 40, 데이드릭 49(게임의 armorRating은 이 값의 100배).
    const auto heavy = [](double rating) { return Gen1ArmourMaterial(Gen1Defence::Heavy, rating, 2500, 4900); };
    POE_CHECK_NEAR(heavy(2500), 0.9, 1e-12);
    POE_CHECK_NEAR(heavy(3200), 0.9 + 0.4 * 7 / 24, 1e-12);
    POE_CHECK_NEAR(heavy(4000), 1.15, 1e-12);
    POE_CHECK_NEAR(heavy(4900), 1.3, 1e-12);
    // 치장용 갑옷과 데이드릭보다 높은 갑옷은 양 끝에서 멈춘다.
    POE_CHECK_NEAR(heavy(0), 0.9, 1e-12);
    POE_CHECK_NEAR(heavy(9000), 1.3, 1e-12);
    POE_CHECK_NEAR(Gen1ArmourMaterial(Gen1Defence::Light, 3200, 2000, 4100), 0.9 + 0.4 * 12 / 21, 1e-12);
    // 의복은 기준 갑옷과 상관없이 고정이다.
    constexpr double missing = std::numeric_limits<double>::quiet_NaN();
    POE_CHECK(Gen1ArmourMaterial(Gen1Defence::Clothing, 0, missing, missing) == 1.1);
    // 기준을 읽지 못했거나 순서가 뒤집혔으면 수치를 바꾸지 않는다.
    for (const auto& [lowest, highest] : { std::pair{ missing, 4900.0 }, { 2500.0, missing }, { 4900.0, 2500.0 }, { 2500.0, 2500.0 } }) {
        POE_CHECK(Gen1ArmourMaterial(Gen1Defence::Heavy, 4000, lowest, highest) == 1.0);
    }
}

POE_TEST("Material multiplies the base defences and temper quality multiplies the finished ones")
{
    auto source = EmptyPack();
    auto base = FixedBase("base.PlateFixture", "Shield");
    base["armour"] = 100;
    base["evasion"] = 50;
    base["energyShield"] = 20;
    base["blockChance"] = 25;
    source["bases"].push_back(std::move(base));
    const auto roll = [&](std::string id, std::string_view type, std::string_view text, std::string_view key, double value) {
        auto affix = FixedAffix(id, type, id);
        affix["lines"][0] = { { "template", text }, { "ranges", Json::array({ { value, value } }) }, { "text", text },
            { "scope", "local" }, { "statKey", key } };
        source["affixes"].push_back(std::move(affix));
    };
    roll("affix.FlatFixture", "prefix", "+# to Armour", "local.flatArmour", 50);
    roll("affix.IncFixture", "suffix", "#% increased Armour", "local.incArmourPct", 40);
    const auto pack = ParsePack(source);
    const Gen1EquipmentCategory category{ Gen1ItemFamily::Shield, Gen1Defence::Heavy };
    Gen1ItemRecord item;
    item.baseId = "base.PlateFixture";
    item.rarity = Gen1Rarity::Magic;
    item.affixes = { { "affix.FlatFixture", Gen1AffixType::Prefix, { 50 } }, { "affix.IncFixture", Gen1AffixType::Suffix, { 40 } } };

    const Gen1ArmourScale daedric{ .material = 1.3, .qualityPct = 20 };
    const auto stats = ComputeGen1ItemStats(pack, category, 1, &item, daedric);
    POE_CHECK(stats.has_value());
    POE_CHECK(stats->local.armour == 302);  // (100 × 1.3 + 50) × 1.4 × 1.2 = 302.4
    POE_CHECK(stats->local.evasion == 78);  // 50 × 1.3 × 1.2
    POE_CHECK(stats->local.energyShield == 31);  // 20 × 1.3 × 1.2 = 31.2
    POE_CHECK(stats->local.blockChance == 25);
    const auto plain = ComputeGen1ItemStats(pack, category, 1, &item);
    POE_CHECK(plain && plain->local.armour == 210 && plain->local.evasion == 50 && plain->local.energyShield == 20);

    // 화면이 받는 수치는 착용 계산과 같고, 곱한 몫을 함께 싣는다.
    const auto card = BuildGen1EquipmentPayload(pack, item, daedric);
    POE_CHECK(card && PayloadLocalNumbers(card->at("local")) == Numbers(stats->local));
    POE_CHECK(card->at("armourScale") == (Json{ { "material", 1.3 }, { "qualityPct", 20.0 } }));
}

POE_TEST("Untracked armour follows its material at every level and weapons ignore it")
{
    const auto& pack = ItemPack();
    const Gen1EquipmentCategory body{ Gen1ItemFamily::Body, Gen1Defence::Heavy };
    for (const std::uint32_t level : { 1u, 20u, 60u, 100u }) {
        const auto plain = ComputeGen1ItemStats(pack, body, level);
        const auto iron = ComputeGen1ItemStats(pack, body, level, nullptr, { .material = 0.9 });
        const auto daedric = ComputeGen1ItemStats(pack, body, level, nullptr, { .material = 1.3 });
        const auto legendary = ComputeGen1ItemStats(pack, body, level, nullptr, { .material = 1.3, .qualityPct = 20 });
        POE_CHECK(plain && iron && daedric && legendary);
        POE_CHECK(iron->local.armour < plain->local.armour && plain->local.armour < daedric->local.armour);
        POE_CHECK(daedric->local.armour < legendary->local.armour);
        const auto card = BuildGen1EquipmentPayload(pack, body, level, { .material = 1.3, .qualityPct = 20 });
        POE_CHECK(card && card->at("local").at("armour") == legendary->local.armour);
    }
    const auto weapon = BuildGen1EquipmentPayload(pack, Gen1EquipmentCategory{ Gen1ItemFamily::OneHandMelee, {} }, 22);
    POE_CHECK(weapon && !weapon->contains("armourScale"));
}

POE_TEST("The requirements announced for an untracked item are the ones its first currency creates")
{
    using enum Gen1ItemFamily;
    const auto& pack = ItemPack();
    std::vector<Gen1EquipmentCategory> categories;
    for (const auto family : { Body, Helmet, Gloves, Boots, Shield }) {
        for (const auto defence : { Gen1Defence::Heavy, Gen1Defence::Light, Gen1Defence::Clothing }) categories.push_back({ family, defence });
    }
    for (const auto family : { OneHandMelee, TwoHandMelee, Bow, Crossbow }) categories.push_back({ family, {} });
    std::mt19937_64 rng(584);
    std::size_t compared = 0;
    for (const auto& category : categories) {
        for (std::uint32_t level = 1; level <= 100; ++level) {
            const auto before = BuildGen1EquipmentPayload(pack, category, level);
            const auto record = MakeGen1UntrackedRecord(pack, category.family, category.defence, level, rng);
            POE_CHECK(before.has_value() == record.has_value());
            if (!record) continue;
            const auto after = BuildGen1EquipmentPayload(pack, *record);
            POE_CHECK(after && !after->contains("craftRequirements"));
            auto created = after->at("requirements");
            // 요구 레벨은 늘 채워져 있어서 알리지 않는다.
            POE_CHECK(created.at("level").get<std::uint32_t>() <= level);
            created.erase("level");
            POE_CHECK(before->at("craftRequirements") == created);
            ++compared;
        }
    }
    POE_CHECK(compared == 1800);  // 의복 방패만 베이스가 없다
    // 첫 화폐가 "요구치 감소" 옵션을 붙이면 실제 요구치는 안내보다 낮다. 높아지는 일은 없다.
    const auto* transmute = pack.FindCurrency("currency.Transmutation");
    POE_CHECK(transmute);
    bool same = false, lower = false;
    for (int i = 0; i < 2000; ++i) {
        auto record = MakeGen1UntrackedRecord(pack, Body, Gen1Defence::Heavy, 90, rng);
        POE_CHECK(record && ApplyGen1Currency(pack, *transmute, *record, rng) == Gen1CurrencyResult::Applied);
        const auto after = BuildGen1EquipmentPayload(pack, *record);
        const auto strength = after->at("requirements").at("str").get<std::uint32_t>();
        POE_CHECK(strength <= 121);
        const bool reduced = after->at("affixes")[0].at("affixId").get<std::string>().contains("ReducedLocalAttributeRequirements");
        POE_CHECK(reduced == (strength < 121));
        (reduced ? lower : same) = true;
    }
    POE_CHECK(same && lower);
    POE_CHECK(BuildGen1EquipmentPayload(pack, Gen1EquipmentCategory{ Body, Gen1Defence::Heavy }, 90)->at("craftRequirements") ==
        (Json{ { "str", 121 }, { "dex", 0 }, { "int", 0 } }));
}

POE_TEST("P5 missing saved base uses current curve values with no tracked requirements")
{
    const auto& pack = ItemPack();
    const Gen1EquipmentCategory category{ Gen1ItemFamily::OneHandMelee, {} };
    Gen1ItemRecord missing;
    missing.baseId = "base.Missing_Saved_Weapon";
    missing.itemLevel = 80;
    const auto curve = ComputeGen1ItemStats(pack, category, 22);
    const auto fallback = ComputeGen1ItemStats(pack, category, 22, &missing);
    POE_CHECK(curve && fallback && !fallback->isTracked && fallback->baseId == curve->baseId);
    POE_CHECK(fallback->itemLevel == 22 && Numbers(fallback->local) == Numbers(curve->local));
    EquippedSlotInput input;
    ApplyGen1EquipmentValues(input, *fallback, &missing);
    POE_CHECK(!input.isCrafted && input.reqLevel == 0 && input.reqStr == 0);
}

POE_TEST("P5 attribute reductions floor the exact percentage at whole-number boundaries")
{
    for (const auto& test : Answers().at("attributeRequirementCases")) {
        auto source = EmptyPack();
        auto base = FixedBase("base.RequirementsFixture", "Body");
        base["req"]["str"] = test.at("base");
        base["req"]["dex"] = test.at("base");
        base["req"]["int"] = test.at("base");
        source["bases"].push_back(std::move(base));
        const auto percent = test.at("reducedPct").get<double>();
        auto affix = FixedAffix("affix.ReductionFixture", "suffix", "Requirements");
        affix["lines"][0] = {
            { "template", "#% reduced Attribute Requirements" },
            { "ranges", Json::array({ { percent, percent } }) },
            { "text", "reduced Attribute Requirements" },
            { "scope", "local" },
            { "statKey", "local.reducedAttributeRequirementsPct" }
        };
        source["affixes"].push_back(std::move(affix));
        const auto pack = ParsePack(source);
        Gen1ItemRecord item;
        item.baseId = "base.RequirementsFixture";
        item.rarity = Gen1Rarity::Magic;
        item.affixes.push_back({ "affix.ReductionFixture", Gen1AffixType::Suffix, { percent } });
        const auto stats = ComputeGen1ItemStats(pack, { Gen1ItemFamily::Body, Gen1Defence::Clothing }, 1, &item);
        const auto expected = test.at("expected").get<std::uint32_t>();
        POE_CHECK(stats && stats->requirements.strength == expected && stats->requirements.dexterity == expected &&
            stats->requirements.intelligence == expected);
    }
}

POE_TEST("P5 equipment projection gives tracked weapons their local damage and speed and leaves untracked requirements at zero")
{
    using namespace SkyrimPoE::Core;
    const auto& pack = ItemPack();
    const auto& rows = Answers().at("localStatCases");
    const auto maceCase = std::ranges::find_if(rows, [](const auto& row) {
        return row.at("name") == "mace-local-damage-speed-crit-and-requirements";
    });
    POE_CHECK(maceCase != rows.end());
    const auto item = Item(maceCase->at("record"));
    const Gen1EquipmentCategory category{ Gen1ItemFamily::OneHandMelee, {} };
    const auto stats = ComputeGen1ItemStats(pack, category, 100, &item);
    POE_CHECK(stats && stats->base.weapon.attackRate > 0 && stats->requirements.level > 0);

    EquippedSlotInput slot;
    slot.occupied = true;
    slot.isWeapon = true;
    ApplyGen1EquipmentValues(slot, *stats, &item);
    POE_CHECK(slot.isCrafted && slot.reqLevel == stats->requirements.level && slot.reqStr == stats->requirements.strength);
    POE_CHECK(slot.baseWeaponAttackRate == stats->local.weapon.attackRate);
    POE_CHECK(slot.baseWeaponCritChancePct == stats->local.weapon.critChance);
    POE_CHECK(slot.baseWeaponPhysMin == stats->local.weapon.physMin && slot.baseWeaponPhysMax == stats->local.weapon.physMax);
    POE_CHECK(slot.stats.localFlatFireMin == stats->local.fire.min && slot.stats.localFlatFireMax == stats->local.fire.max);

    struct RestoreGeneration
    {
        std::uint32_t original = ActiveContentGeneration();
        ~RestoreGeneration() { SetActiveContentGeneration(original); }
    } restore;
    SetActiveContentGeneration(1);
    DataPack core;
    POE_CHECK(core.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
    Layer1Input input;
    input.exileLevel = 100;
    input.gemGeneration = 1;
    input.passives.poe2 = true;
    input.enforceGemReadiness = false;
    input.slots[0] = { .slotIndex = 0, .occupied = true, .gem = {
        .instanceId = 1, .gemId = "gem.Earthquake", .level = 1 } };
    constexpr auto mainHand = static_cast<std::size_t>(EquipSlot::MainHand);
    input.passives.flatStr = stats->requirements.strength;
    input.passives.flatDex = stats->requirements.dexterity;
    input.passives.flatInt = stats->requirements.intelligence;
    input.equippedGear[mainHand] = slot;
    const auto compute = [&](const Layer1Input& layer) {
        StatEngine engine;
        engine.SetLayer1(layer);
        POE_CHECK(engine.RebuildIfDirty(core, Config{}));
        const auto snapshot = engine.GetSnapshot();
        POE_CHECK(snapshot->gearSlotActive[mainHand]);
        return snapshot->slotStats[0];
    };
    const auto attackSpeedInc = slot.stats.localIncAttackSpeedPct;
    input.equippedGear[mainHand].stats.localIncAttackSpeedPct = 0;
    const auto baseline = compute(input);
    input.equippedGear[mainHand].stats.localIncAttackSpeedPct = attackSpeedInc;
    input.gen1WeaponLocal[mainHand] = stats->local.weaponLocal;
    const auto modified = compute(input);
    const auto fire = static_cast<std::size_t>(DamageType::Fire);
    POE_CHECK(modified.baseHitDamage.byType[fire].min > 0.0);
    POE_CHECK_NEAR(modified.critMultiplierPct - baseline.critMultiplierPct, stats->local.weaponLocal.critDamageBonusPct, 1e-9);
    POE_CHECK_NEAR(modified.attackSpeedMult / baseline.attackSpeedMult,
        stats->local.weapon.attackRate / stats->base.weapon.attackRate, 1e-9);

    const auto untracked = ComputeGen1ItemStats(pack, category, 22);
    POE_CHECK(untracked);
    ApplyGen1EquipmentValues(slot, *untracked, nullptr);
    POE_CHECK(!slot.isCrafted && slot.reqLevel == 0 && slot.reqStr == 0 && slot.reqDex == 0 && slot.reqInt == 0);
    const auto card = BuildGen1EquipmentPayload(pack, category, 22);
    POE_CHECK(card && card->at("requirements") == (Json{ { "level", 0 }, { "str", 0 }, { "dex", 0 }, { "int", 0 } }));
}

POE_TEST("P5 weapon leech, life on hit and stun buildup stay with the hand that rolled them")
{
    const auto& pack = ItemPack();
    Gen1ItemRecord item;
    item.baseId = "base.Bandit_Mace";
    item.itemLevel = 80;
    item.rarity = Gen1Rarity::Rare;
    item.affixes = { { "affix.LifeLeechLocal2", Gen1AffixType::Suffix, { 6.5 } },
        { "affix.LifeGainPerTargetLocal1", Gen1AffixType::Suffix, { 2 } },
        { "affix.StunDamageIncrease1", Gen1AffixType::Suffix, { 30 } } };
    const auto stats = ComputeGen1ItemStats(pack, { Gen1ItemFamily::OneHandMelee, {} }, 1, &item);
    const WeaponLocalStats main{ .critDamageBonusPct = stats ? stats->local.weaponLocal.critDamageBonusPct : 0.0,
        .lifeLeechPct = 6.5, .lifePerHit = 2.0, .stunBuildupIncPct = 30.0,
        .hit = stats ? stats->local.weaponLocal.hit : WeaponHitScale{} };
    POE_CHECK(stats && stats->local.weaponLocal == main && main.hit.Damage() == 1.0);

    constexpr auto mainHand = static_cast<std::size_t>(EquipSlot::MainHand), offHand = static_cast<std::size_t>(EquipSlot::OffHand);
    DataPack core;
    POE_CHECK(core.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
    Layer1Input input;
    input.exileLevel = 100;
    input.gemGeneration = 1;
    input.passives.poe2 = true;
    const WeaponLocalStats off{ .manaLeechPct = 5.0, .lifePerHit = 4.0, .flatArmourBreak = 21.0 };
    const auto compute = [&] {
        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(core, Config{}));
        return engine.GetSnapshot()->weaponLocal;
    };
    for (const auto hand : { mainHand, offHand }) {
        input.equippedGear[hand] = { .occupied = true, .isWeapon = true, .baseWeaponPhysMin = 1, .baseWeaponPhysMax = 2 };
    }
    input.gen1WeaponLocal[mainHand] = main;
    input.gen1WeaponLocal[offHand] = off;
    auto hands = compute();
    POE_CHECK(hands[static_cast<std::size_t>(AttackHand::Main)] == main && hands[static_cast<std::size_t>(AttackHand::Off)] == off);
    const auto& both = hands[static_cast<std::size_t>(AttackHand::Both)];
    POE_CHECK_NEAR(both.lifeLeechPct, 3.25, 1e-9);
    POE_CHECK_NEAR(both.manaLeechPct, 2.5, 1e-9);
    POE_CHECK_NEAR(both.lifePerHit, 3.0, 1e-9);
    POE_CHECK_NEAR(both.flatArmourBreak, 10.5, 1e-9);

    // 요구치를 채우지 못한 무기는 옵션도 꺼지고, 사이클론은 남은 무기만 쓴다.
    input.equippedGear[offHand].isCrafted = true;
    input.equippedGear[offHand].reqStr = 10000;
    hands = compute();
    POE_CHECK(hands[static_cast<std::size_t>(AttackHand::Off)] == WeaponLocalStats{});
    auto spinning = main;
    spinning.hit = {};  // 사이클론은 PoE 무기 피해를 직접 쓰므로 원본 타격의 배율을 갖지 않는다
    POE_CHECK(hands[static_cast<std::size_t>(AttackHand::Both)] == spinning);
    input.gen1WeaponLocal[mainHand].flatArmourBreak = 150;
    input.gen1WeaponLocal[mainHand].sunderChancePct = 20;
    hands = compute();
    POE_CHECK(hands[static_cast<std::size_t>(AttackHand::Both)].flatArmourBreak == 150);
    POE_CHECK(hands[static_cast<std::size_t>(AttackHand::Both)].sunderChancePct == 20);
    input.equippedGear[offHand].reqStr = 0;
    input.gen1WeaponLocal[offHand].flatArmourBreak = 15;
    hands = compute();
    POE_CHECK(hands[static_cast<std::size_t>(AttackHand::Both)].flatArmourBreak == 82.5);
    POE_CHECK(hands[static_cast<std::size_t>(AttackHand::Both)].sunderChancePct == 10);
}

POE_TEST("P5 Skyrim equipment classification feeds token identification by kind and item level")
{
    using Weapon = SkyrimWeaponKind;
    using Slot = EquipSlot;
    using Family = Gen1ItemFamily;
    const std::pair<Weapon, Family> weapons[]{
        { Weapon::OneHandSword, Family::OneHandMelee }, { Weapon::OneHandAxe, Family::OneHandMelee },
        { Weapon::OneHandMace, Family::OneHandMelee }, { Weapon::OneHandDagger, Family::OneHandMelee },
        { Weapon::TwoHandSword, Family::TwoHandMelee }, { Weapon::TwoHandAxe, Family::TwoHandMelee },
        { Weapon::Bow, Family::Bow }, { Weapon::Crossbow, Family::Crossbow }, { Weapon::Staff, Family::Staff }
    };
    for (const auto& [weapon, family] : weapons) {
        const auto category = ClassifyGen1Equipment(weapon);
        POE_CHECK(category && category->family == family && !category->defence);
    }
    const std::pair<Slot, Family> armours[]{
        { Slot::Helmet, Family::Helmet }, { Slot::Body, Family::Body },
        { Slot::Gloves, Family::Gloves }, { Slot::Boots, Family::Boots }
    };
    for (const auto& [slot, family] : armours) {
        POE_CHECK((ClassifyGen1Equipment(slot, DefenseSubtype::Armour) == Gen1EquipmentCategory{ family, Gen1Defence::Heavy }));
        POE_CHECK((ClassifyGen1Equipment(slot, DefenseSubtype::Evasion) == Gen1EquipmentCategory{ family, Gen1Defence::Light }));
        POE_CHECK((ClassifyGen1Equipment(slot, DefenseSubtype::EnergyShield) == Gen1EquipmentCategory{ family, Gen1Defence::Clothing }));
    }
    POE_CHECK((ClassifyGen1Equipment(Slot::Amulet, DefenseSubtype::None) == Gen1EquipmentCategory{ Family::Amulet, {} }));
    POE_CHECK((ClassifyGen1Equipment(Slot::Ring1, DefenseSubtype::None) == Gen1EquipmentCategory{ Family::Ring, {} }));
    POE_CHECK((ClassifyGen1Equipment(Slot::OffHand, DefenseSubtype::Armour) ==
        Gen1EquipmentCategory{ Family::Shield, Gen1Defence::Heavy }));
    const auto shield = ClassifyGen1Equipment(Slot::OffHand, DefenseSubtype::Evasion);
    POE_CHECK((shield == Gen1EquipmentCategory{ Family::Shield, Gen1Defence::Light }));
    POE_CHECK(!ClassifyGen1Equipment(Slot::OffHand, DefenseSubtype::EnergyShield));

    std::mt19937_64 rng(372);
    const auto& pack = ItemPack();
    const auto level = pack.Rules().tokenTierItemLevel[1];
    const auto item = IdentifyGen1Item(pack, shield->family, shield->defence, level, Gen1Rarity::Magic, rng);
    POE_CHECK(item && item->itemLevel == level && item->rarity == Gen1Rarity::Magic);
    const auto* identified = pack.FindBase(item->baseId);
    POE_CHECK(identified && identified->family == Family::Shield && identified->req.level <= level);
    POE_CHECK(std::ranges::find(identified->skyrimDefence, Gen1Defence::Light) != identified->skyrimDefence.end());
}

POE_TEST("P5 equipment payload shows rolled English and Korean lines, scopes, kinds and supported status")
{
    const auto& pack = ItemPack();
    const auto& rows = Answers().at("localStatCases");
    const auto maceCase = std::ranges::find_if(rows, [](const auto& row) {
        return row.at("name") == "mace-local-damage-speed-crit-and-requirements";
    });
    POE_CHECK(maceCase != rows.end());
    const auto mace = Item(maceCase->at("record"));
    const auto payload = BuildGen1EquipmentPayload(pack, mace);
    POE_CHECK(payload && payload->at("name") == *pack.FindBase(mace.baseId)->nameKo);
    POE_CHECK(payload->at("baseId") == mace.baseId && payload->at("rarity") == "rare");
    POE_CHECK(payload->at("itemLevel") == mace.itemLevel);
    POE_CHECK(payload->at("requirements") == maceCase->at("expected").at("requirements"));
    POE_CHECK(payload->at("implicit").at(0).at("text") == "+7% to Critical Damage Bonus");
    POE_CHECK(payload->at("implicit").at(0).at("textKo") == "치명타 피해 보너스 +7%");
    POE_CHECK(payload->at("implicit").at(0).at("scope") == "local");
    const auto& affixes = payload->at("affixes");
    POE_CHECK(affixes.at(1).at("text") == "Adds 2 to 4 Physical Damage");
    POE_CHECK(affixes.at(1).at("textKo") == "물리 피해 2~4 추가");
    POE_CHECK(affixes.at(1).at("type") == "prefix" && affixes.at(1).at("rollable") == true);
    POE_CHECK(affixes.at(3).at("text") == "+1.25% to Critical Hit Chance");
    POE_CHECK(affixes.at(3).at("textKo") == "치명타 확률 +1.25%");
    POE_CHECK(affixes.at(3).at("type") == "suffix");
    // 기존 키는 그대로 두고 "local"만 더한다.
    for (const char* key : { "baseId", "name", "rarity", "itemLevel", "implicit", "affixes", "requirements", "local" }) {
        POE_CHECK(payload->contains(key));
    }
    POE_CHECK(PayloadLocalNumbers(payload->at("local")) == maceCase->at("expected").at("local"));
    POE_CHECK(payload->at("local").at("weaponPhysMax").get<double>() > payload->at("local").at("weaponPhysMin").get<double>());

    Gen1ItemRecord buckler;
    buckler.baseId = "base.Leather_Buckler";
    buckler.rarity = Gen1Rarity::Magic;
    buckler.affixes.push_back({ "affix.Legacy", Gen1AffixType::Suffix, { 3 } });
    const auto oldPayload = BuildGen1EquipmentPayload(pack, buckler);
    POE_CHECK(oldPayload);
    const auto& parry = oldPayload->at("implicit").at(0);
    POE_CHECK(parry.at("text") == "Grants Skill: Parry" && parry.at("textKo") == "스킬 부여: 흘려보내기" && parry.at("scope") == "global");
    POE_CHECK(!oldPayload->at("affixes").at(0).contains("textKo"));
    POE_CHECK(parry.at("rollable") == false && oldPayload->at("affixes").at(0).at("rollable") == false);

    Gen1ItemRecord ruby;
    ruby.baseId = "base.Ruby_Ring";
    ruby.implicitValues = { 28 };
    const auto ring = ComputeGen1ItemStats(pack, { Gen1ItemFamily::Ring, {} }, 1, &ruby);
    POE_CHECK(ring && ring->global.fireResist == 28);
    ruby.implicitValues.clear();
    const auto changed = ComputeGen1ItemStats(pack, { Gen1ItemFamily::Ring, {} }, 1, &ruby);
    POE_CHECK(changed && changed->global.fireResist == 0);

    auto source = EmptyPack();
    source["bases"].push_back(FixedBase("base.Name_Fixture"));
    ruby.baseId = "base.Name_Fixture";
    const auto fallback = BuildGen1EquipmentPayload(ParsePack(source), ruby);
    POE_CHECK(fallback && fallback->at("name") == "Fixture");

    // 음수로 굴린 값은 "+"를 떼고, 값이 없는 자리를 가리키는 한국어 문장은 영어로 둔다.
    auto signed_ = EmptyPack();
    auto base = FixedBase("base.Signed_Fixture");
    base["implicitLines"] = Json::array({ { { "template", "+# to maximum Life" }, { "templateKo", "생명력 최대치 +{0}" },
        { "ranges", Json::array({ { -5, -5 } }) }, { "text", "-5 to maximum Life" } },
        { { "template", "+# to Strength" }, { "templateKo", "힘 +{1}" }, { "ranges", Json::array({ { 3, 3 } }) },
          { "text", "+3 to Strength" } } });
    signed_["bases"].push_back(std::move(base));
    Gen1ItemRecord fixture;
    fixture.baseId = "base.Signed_Fixture";
    fixture.implicitValues = { -5, 3 };
    const auto signedPayload = BuildGen1EquipmentPayload(ParsePack(signed_), fixture);
    POE_CHECK(signedPayload && signedPayload->at("implicit").at(0).at("textKo") == "생명력 최대치 -5");
    POE_CHECK(!signedPayload->at("implicit").at(1).contains("textKo"));
}

POE_TEST("P5 gen1 melee passives follow the PoE base weapon class, not the Skyrim form (decision 384)")
{
    const auto& pack = ItemPack();
    // 0.5 근접 베이스는 모두 철퇴라 스카이림 검·도끼 폼에 실려도 철퇴로 본다(결정 358).
    POE_CHECK(Gen1MeleeWeaponTag(pack, "base.Slim_Mace") == std::optional<std::string>("OneHandMace"));
    POE_CHECK(Gen1MeleeWeaponTag(pack, "base.Smithing_Hammer") == std::optional<std::string>("OneHandMace"));
    POE_CHECK(Gen1MeleeWeaponTag(pack, "base.Greatmace") == std::optional<std::string>("TwoHandMace"));
    // 근접이 아닌 베이스와 없는 베이스는 스카이림 폼 종류를 그대로 쓰게 비워 둔다.
    POE_CHECK(!Gen1MeleeWeaponTag(pack, "base.Leather_Buckler"));
    POE_CHECK(!Gen1MeleeWeaponTag(pack, "base.Ruby_Ring"));
    POE_CHECK(!Gen1MeleeWeaponTag(pack, "base.No_Such_Base"));

    // 1.0에서 검·도끼·단검 베이스가 들어오면 그 종류를 따른다.
    auto source = EmptyPack();
    const auto melee = [](std::string_view id, std::string_view family, std::initializer_list<const char*> tags) {
        auto base = FixedBase(id, family);
        base["tags"] = Json::array();
        for (const auto* tag : tags) {
            base["tags"].push_back(tag);
        }
        return base;
    };
    source["bases"].push_back(melee("base.Fixture_Sword", "OneHandMelee", { "default", "sword", "onehand" }));
    source["bases"].push_back(melee("base.Fixture_Greataxe", "TwoHandMelee", { "default", "axe", "two_hand_weapon" }));
    source["bases"].push_back(melee("base.Fixture_Dagger", "OneHandMelee", { "default", "dagger", "onehand" }));
    source["bases"].push_back(melee("base.Fixture_Spear", "OneHandMelee", { "default", "spear", "onehand" }));
    const auto fixtures = ParsePack(source);
    POE_CHECK(Gen1MeleeWeaponTag(fixtures, "base.Fixture_Sword") == std::optional<std::string>("OneHandSword"));
    POE_CHECK(Gen1MeleeWeaponTag(fixtures, "base.Fixture_Greataxe") == std::optional<std::string>("TwoHandAxe"));
    POE_CHECK(Gen1MeleeWeaponTag(fixtures, "base.Fixture_Dagger") == std::optional<std::string>("Dagger"));
    POE_CHECK(!Gen1MeleeWeaponTag(fixtures, "base.Fixture_Spear"));
}

POE_TEST("The gear tab draws each Skyrim equipment type with its own picture")
{
    using enum SkyrimWeaponKind;
    const auto weapon = [](SkyrimWeaponKind kind, bool warhammer = false) {
        return Gen1EquipmentArt(*ClassifyGen1Equipment(kind), { kind, warhammer });
    };
    POE_CHECK(weapon(OneHandSword) == "sword" && weapon(OneHandDagger) == "dagger");
    POE_CHECK(weapon(OneHandAxe) == "axe" && weapon(OneHandMace) == "mace");
    POE_CHECK(weapon(TwoHandSword) == "greatsword" && weapon(TwoHandAxe) == "battleaxe");
    POE_CHECK(weapon(TwoHandAxe, true) == "warhammer");
    POE_CHECK(weapon(Bow) == "bow" && weapon(Crossbow) == "crossbow" && weapon(Staff) == "staff");

    const auto armour = [](EquipSlot slot, DefenseSubtype type) { return Gen1EquipmentArt(*ClassifyGen1Equipment(slot, type)); };
    POE_CHECK(armour(EquipSlot::Helmet, DefenseSubtype::Armour) == "helm_heavy");
    POE_CHECK(armour(EquipSlot::Body, DefenseSubtype::EnergyShield) == "body_cloth");
    POE_CHECK(armour(EquipSlot::Gloves, DefenseSubtype::Evasion) == "gloves_light");
    POE_CHECK(armour(EquipSlot::Boots, DefenseSubtype::Armour) == "boots_heavy");
    POE_CHECK(armour(EquipSlot::OffHand, DefenseSubtype::Evasion) == "shield_light");
    POE_CHECK(armour(EquipSlot::Ring1, DefenseSubtype::None) == "ring" && armour(EquipSlot::Amulet, DefenseSubtype::None) == "amulet");
    POE_CHECK(Gen1EquipmentArt({ Gen1ItemFamily::Belt, std::nullopt }) == "belt");
    POE_CHECK(Gen1EquipmentArt({ Gen1ItemFamily::Jewel, std::nullopt }) == "jewel");
}
