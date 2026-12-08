#include "p5_item_test_data.h"

#include "core/Config.h"
#include "core/Gen1LootTable.h"
#include "core/Gen1DropForms.h"
#include "core/Gen1Currency.h"
#include "core/Gen1ItemStats.h"

#include <algorithm>

using namespace SkyrimPoE::Tests::P5;

namespace
{
    const Gen1ItemPack& LootPack()
    {
        static const Gen1ItemPack pack = [] {
            Gen1ItemPack loaded;
            std::string error;
            if (!loaded.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/items.json", &error)) {
                throw std::runtime_error(error);
            }
            return loaded;
        }();
        return pack;
    }
}

POE_TEST("P5 jewels require the feature, monster rarity and base drop level and drop only an unidentified base")
{
    const auto& pack = LootPack();
    Config config;
    std::mt19937_64 rng(416);
    Gen1LootContext ctx{ .effectiveMonsterLevel = 20, .monsterRarity = MonsterRarity::Magic };
    const auto roll = [&] { return RollGen1KillDrops(pack, config, ctx, {}, rng); };
    const auto isJewel = [](const auto& drop) { return std::holds_alternative<Gen1JewelDrop>(drop); };
    for (unsigned i = 0; i < 512; ++i) {
        POE_CHECK(!std::ranges::any_of(roll(), isJewel));
    }
    ctx.allowJewels = true;
    ctx.effectiveMonsterLevel = 19;
    for (unsigned i = 0; i < 512; ++i) POE_CHECK(!std::ranges::any_of(roll(), isJewel));
    ctx.effectiveMonsterLevel = 20;
    ctx.monsterRarity = MonsterRarity::Normal;
    for (unsigned i = 0; i < 512; ++i) POE_CHECK(!std::ranges::any_of(roll(), isJewel));
    const auto& rules = pack.Rules().lootDrop;
    for (const auto monster : { MonsterRarity::Magic, MonsterRarity::Rare }) {
        ctx.monsterRarity = monster;
        ctx.bonusIirPct = 20;
        const bool rareMonster = monster == MonsterRarity::Rare;
        constexpr unsigned trials = 30'000;
        unsigned count = 0;
        for (unsigned i = 0; i < trials; ++i) {
            for (const auto& drop : roll()) {
                if (isJewel(drop)) {
                    ++count;
                }
            }
        }
        CheckProbability(count, trials, rules.jewelChance * (rareMonster ? rules.rareMonsterMultiplier : rules.magicMonsterMultiplier));
    }
    ctx.monsterRarity = MonsterRarity::Normal;
    ctx.isDragon = true;
    ctx.bonusIiqPct = 300;
    ctx.bonusIirPct = 300;
    const unsigned trials = kSamples;
    unsigned total = 0;
    std::map<std::string, unsigned> bases;
    for (unsigned i = 0; i < trials; ++i) {
        auto drops = roll();
        POE_CHECK(std::ranges::count_if(drops, isJewel) <= 1);
        for (const auto& drop : drops) {
            const auto* item = std::get_if<Gen1JewelDrop>(&drop);
            if (!item) continue;
            ++total;
            ++bases[item->baseId];
            const auto form = ResolveGen1DropForm(drop, pack, nullptr, 0);
            POE_CHECK(form && form->worldDropTier == 1 && Gen1JewelBaseIdFromLocalFormId(form->localFormId) == item->baseId);
        }
    }
    CheckProbability(total, trials, pack.Rules().lootDrop.jewelChanceCap);
    POE_CHECK(bases.size() == 3);
    for (const auto& [base, count] : bases) CheckProbability(count, total, 1.0 / 3);
}

POE_TEST("P5 jewel identification uses the configured rare ratio and the base level floor")
{
    const auto& pack = LootPack();
    const auto config = LoadConfigFromFile(std::filesystem::path(POE_TEST_PLUGIN_DIR) / "dist/SKSE/Plugins/SkyrimPoE.ini");
    POE_CHECK(config.fileFound);
    const auto ratio = config.config.rareTokenRatio;
    const auto& weights = pack.Rules().jewelRareModCountWeights;
    std::mt19937_64 rng(7411);
    unsigned rare = 0, three = 0;
    for (unsigned n = 0; n < kSamples; ++n) {
        const auto level = n % 2 ? 1u : 80u;
        const auto item = IdentifyGen1Jewel(pack, "base.Ruby", level, ratio, rng);
        POE_CHECK(item && item->baseId == "base.Ruby" && item->itemLevel == std::max(level, pack.FindBase("base.Ruby")->dropLevel));
        const auto count = item->affixes.size();
        if (item->rarity == Gen1Rarity::Rare) {
            ++rare;
            three += count == 3;
            POE_CHECK(count == 3 || count == 4);
        } else {
            POE_CHECK(item->rarity == Gen1Rarity::Magic && count >= 1 && count <= 2);
        }
    }
    CheckProbability(rare, kSamples, ratio);
    CheckProbability(three, rare, weights[3] / (weights[3] + weights[4]));
}

POE_TEST("P5 jewel identification debits one of each and refunds both kinds of failed delivery")
{
    using Status = JewelIdentification;
    for (auto delivery : { JewelDelivery::Tracked, JewelDelivery::Unchanged, JewelDelivery::Untracked }) {
        for (int initialScrolls : { 0, 3 }) for (int initialJewels : { 0, 4 }) {
            int scrolls = initialScrolls, jewels = initialJewels, attempts = 0;
            const auto status = IdentifyJewelWithCosts(scrolls, jewels,
                [&](int delta) { scrolls += delta; return delta; },
                [&](int delta) { jewels += delta; return delta; },
                [&] { ++attempts; if (delivery == JewelDelivery::Untracked) ++jewels; return delivery; });
            const bool tried = initialJewels && initialScrolls;
            const bool success = tried && delivery == JewelDelivery::Tracked;
            POE_CHECK(attempts == static_cast<int>(tried));
            POE_CHECK(status == (!initialJewels ? Status::NoJewel : !initialScrolls ? Status::NoWisdom :
                success ? Status::Identified : Status::Failed));
            POE_CHECK(scrolls == initialScrolls - success && jewels == initialJewels - success);
        }
    }
}

POE_TEST("P5 jewel identification reports an incomplete refund when the engine rejects it")
{
    unsigned deliveries = 0;
    const auto status = IdentifyJewelWithCosts(1, 1, [](int delta) { return delta < 0 ? delta : 0; },
        [](int) { return 0; }, [&] { ++deliveries; return JewelDelivery::Tracked; });
    POE_CHECK(status == JewelIdentification::RefundIncomplete && deliveries == 0);
}

POE_TEST("P5 jewel identification refuses unexpected debits and refunds only a verified scroll")
{
    for (int scrollDelta : { -2, -1, 0, 1 }) {
        for (int jewelDelta : { -2, 0, 1 }) {
            int scrolls = 3, jewels = 3;
            unsigned scrollRefunds = 0, jewelDebits = 0, deliveries = 0;
            const auto status = IdentifyJewelWithCosts(scrolls, jewels, [&](int requested) {
                if (requested == 1) ++scrollRefunds;
                const auto observed = requested == -1 ? scrollDelta : requested;
                scrolls += observed;
                return observed;
            }, [&](int requested) {
                POE_CHECK(requested == -1);
                ++jewelDebits;
                jewels += jewelDelta;
                return jewelDelta;
            }, [&] { ++deliveries; return JewelDelivery::Tracked; });

            const bool charged = scrollDelta == -1;
            POE_CHECK(status == (charged && jewelDelta == 0 ?
                JewelIdentification::Failed : JewelIdentification::RefundIncomplete));
            POE_CHECK(scrollRefunds == unsigned(charged) && jewelDebits == unsigned(charged));
            POE_CHECK(scrolls == 3 + scrollDelta + int(charged));
            POE_CHECK(jewels == 3 + (charged ? jewelDelta : 0) && deliveries == 0);
        }
    }
    POE_CHECK(FailedJewelDelivery(3, 2) == JewelDelivery::Unchanged);
    POE_CHECK(FailedJewelDelivery(3, 3) == JewelDelivery::Unchanged);
    POE_CHECK(FailedJewelDelivery(3, 4) == JewelDelivery::Untracked);
}

POE_TEST("P5 socket removal requires both a one-unit decrease and the requested key to disappear")
{
    POE_CHECK(CheckJewelRemoval(3, 2, std::nullopt) == JewelRemoval::Removed);
    POE_CHECK(CheckJewelRemoval(3, 2, 1) == JewelRemoval::InBag);
    POE_CHECK(CheckJewelRemoval(3, 3, 1) == JewelRemoval::InBag);
    POE_CHECK(CheckJewelRemoval(3, 3, std::nullopt) == JewelRemoval::Uncertain);
    POE_CHECK(CheckJewelRemoval(3, 1, std::nullopt) == JewelRemoval::Uncertain);
    POE_CHECK(CheckJewelRemoval(3, 4, std::nullopt) == JewelRemoval::Uncertain);
    POE_CHECK(CheckJewelRemoval(3, 2, 2) == JewelRemoval::Uncertain);
}

POE_TEST("P5 uninstall retries undelivered incompatible jewels and removes only delivered or missing forms")
{
    const Gen1ItemRecord jewel{ "base.Ruby", Gen1ItemClass::Jewel, Gen1Rarity::Magic, 20, {}, {},
        { { "affix.IncreasedLife1", Gen1AffixType::Prefix, { 5 } } } };
    const Gen1GearRecord::SocketedJewel retained{ 17788, jewel };
    auto missing = jewel;
    missing.baseId = "base.RemovedJewel";
    std::vector sockets{ retained, Gen1GearRecord::SocketedJewel{ 1, missing } };
    std::size_t returned = 0, lost = 0, attempts = 0;
    const auto clean = [&](int inventoryDelta) {
        std::erase_if(sockets, [&](const auto& socket) {
            return ReturnIncompatibleJewelForUninstall(socket.item.baseId == jewel.baseId, [&] {
                ++attempts;
                return inventoryDelta;
            }, returned, lost);
        });
    };
    clean(0);
    POE_CHECK(sockets.size() == 1 && sockets.front() == retained && attempts == 1 && returned == 0 && lost == 1);
    clean(-1);
    POE_CHECK(sockets.size() == 1 && sockets.front() == retained && attempts == 2 && returned == 0 && lost == 1);
    clean(1);
    POE_CHECK(sockets.empty() && attempts == 3 && returned == 1 && lost == 1);
    clean(1);
    POE_CHECK(attempts == 3 && returned == 1 && lost == 1);
}

POE_TEST("P5 jewels reject known equipment affixes and preserve missing pack affixes")
{
    const auto& pack = LootPack();
    Gen1ItemRecord ruby{ "base.Ruby", Gen1ItemClass::Jewel, Gen1Rarity::Magic, 20 };
    ruby.affixes.push_back({ "affix.IncreasedLife1", Gen1AffixType::Prefix, { 5 } });
    POE_CHECK(pack.FindAffix(ruby.affixes.front().affixId) && !ValidateGen1ItemAgainstPack(pack, ruby));
    POE_CHECK(!ComputeGen1ItemStats(pack, { Gen1ItemFamily::Jewel, {} }, 20, &ruby));
    ruby.affixes.front().affixId = "affix.RemovedJewelEffect";
    POE_CHECK(ValidateGen1ItemAgainstPack(pack, ruby));
    const auto stats = ComputeGen1ItemStats(pack, { Gen1ItemFamily::Jewel, {} }, 20, &ruby);
    POE_CHECK(stats && stats->isTracked);
    Gen1GearRecord gear;
    gear.treeGeneration = 1;
    gear.jewels.push_back({ 17788, ruby });
    std::vector<std::uint8_t> bytes;
    Gen1GearRecord loaded;
    POE_CHECK(WriteGen1GearRecord(gear, bytes) && ReadGen1GearRecord(bytes, loaded) && gear == loaded);
}

POE_TEST("P5 bag jewel currency previews match apply across all eight crafting actions")
{
    const auto& pack = LootPack();
    std::mt19937_64 rng(418);
    Gen1ItemRecord item{ "base.Sapphire", Gen1ItemClass::Jewel, Gen1Rarity::Normal, 20 };
    const auto apply = [&](const char* id, Gen1CurrencyResult expected) {
        const auto before = item;
        const auto rngBefore = rng;
        const auto* currency = pack.FindCurrency(id);
        POE_CHECK(currency);
        POE_CHECK(ApplyGen1Currency(pack, *currency, item, rng, {}, true) == expected);
        POE_CHECK(item == before && rng == rngBefore);
        POE_CHECK(ApplyGen1Currency(pack, *currency, item, rng) == expected);
        if (expected != Gen1CurrencyResult::Applied) POE_CHECK(item == before && rng == rngBefore);
    };
    using Result = Gen1CurrencyResult;
    apply("currency.Transmutation", Result::Applied);
    POE_CHECK(item.rarity == Gen1Rarity::Magic && item.affixes.size() == 1);
    apply("currency.Augmentation2", Result::NoCandidates);
    apply("currency.Augmentation", Result::Applied);
    apply("currency.Augmentation", Result::Full);
    apply("currency.Regal", Result::Applied);
    POE_CHECK(item.rarity == Gen1Rarity::Rare && item.affixes.size() == 3);
    apply("currency.Chaos2", Result::NoCandidates);
    apply("currency.Exalted2", Result::NoCandidates);
    apply("currency.Exalted", Result::Applied);
    apply("currency.Exalted", Result::Full);
    apply("currency.Chaos", Result::Applied);
    apply("currency.Divine", Result::Applied);
    POE_CHECK(item.affixes.size() == 4 && ValidateGen1ItemAgainstPack(pack, item));
    apply("currency.Annulment", Result::Applied);
    POE_CHECK(item.affixes.size() == 3);
    item.affixes.clear();
    item.rareName.clear();
    item.rarity = Gen1Rarity::Normal;
    apply("currency.Alchemy", Result::Applied);
    POE_CHECK(item.rarity == Gen1Rarity::Rare && item.affixes.size() == 4);
}

POE_TEST("P5 jewel crafting and failed socket returns preserve the rolled item across GEAR v3")
{
    const auto& pack = LootPack();
    std::mt19937_64 rng(417);
    auto item = IdentifyGen1Item(pack, Gen1ItemFamily::Jewel, {}, 85, Gen1Rarity::Magic, rng);
    POE_CHECK(item);
    const auto before = *item;
    const auto apply = [&](const char* id, bool preview) {
        return ApplyGen1Currency(pack, *pack.FindCurrency(id), *item, rng, {}, preview);
    };
    POE_CHECK(apply("currency.Regal2", true) == Gen1CurrencyResult::NoCandidates);
    POE_CHECK(apply("currency.Transmutation", false) == Gen1CurrencyResult::WrongRarity);
    POE_CHECK(apply("currency.Alchemy", true) == Gen1CurrencyResult::Applied && *item == before);
    POE_CHECK(apply("currency.Alchemy", false) == Gen1CurrencyResult::Applied);
    POE_CHECK(item->affixes.size() == 4 && item->rarity == Gen1Rarity::Rare);
    POE_CHECK(std::ranges::count(item->affixes, Gen1AffixType::Prefix, &Gen1RolledAffix::type) == 2);
    const auto card = BuildGen1EquipmentPayload(pack, *item);
    POE_CHECK(card && !card->at("affixes").empty() && card->at("affixes").front().contains("textKo"));
    Gen1GearRecord gear;
    gear.treeGeneration = 1;
    gear.jewels.push_back({ 17788, *item });
    std::vector<std::uint8_t> bytes;
    POE_CHECK(WriteGen1GearRecord(gear, bytes));
    Gen1GearRecord loaded;
    POE_CHECK(ReadGen1GearRecord(bytes, loaded) && loaded == gear);
    std::vector<Gen1ItemRecord> bag;
    bool available = false;
    const auto recover = [&] {
        return ReturnGen1SocketedJewels(loaded.jewels, [](auto id) { return id == 17788; },
            [&](const auto& socket) {
                if (!available) return JewelDelivery::Unchanged;
                bag.push_back(socket.item);
                return JewelDelivery::Tracked;
            });
    };
    POE_CHECK(recover() == 0 && loaded == gear && bag.empty());
    available = true;
    POE_CHECK(recover() == 1 && loaded.jewels.empty() && bag.size() == 1 && bag.front() == *item);
    POE_CHECK(recover() == 0 && bag.size() == 1);
    loaded = gear;
    unsigned attempts = 0;
    const auto returnPlain = [&] {
        return ReturnGen1SocketedJewels(loaded.jewels, [](auto) { return true; }, [&](const auto&) {
            ++attempts;
            return JewelDelivery::Untracked;
        });
    };
    POE_CHECK(returnPlain() == 1 && loaded.jewels.empty());
    POE_CHECK(returnPlain() == 0 && attempts == 1);
}

POE_TEST("P5 charm drops require the gate and an eligible kill, then use level and weights")
{
    std::ifstream input(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/items.json", std::ios::binary);
    POE_CHECK(input.good());
    auto source = EmptyPack();
    source["charms"] = Json::parse(input).at("charms");
    auto& weights = source["rules"]["charmDropWeights"];
    for (const auto& charm : source["charms"]) {
        weights[charm.at("id").get<std::string>()] = 0;
    }
    weights["charm.Ruby"] = 1;
    weights["charm.Sapphire"] = 3;
    weights["charm.Golden"] = 100;
    const auto pack = ParsePack(source);

    Config config;
    config.enableCharms = true;
    config.tokenDropChance = 0.0;
    config.currencyDropChance = 0.0;
    Gen1LootContext context{ .effectiveMonsterLevel = 12, .monsterRarity = MonsterRarity::Magic };
    std::mt19937_64 rng(387);
    const auto roll = [&]() { return RollGen1KillDrops(pack, config, context, {}, rng); };
    const auto isCharm = [](const auto& drop) { return std::holds_alternative<Gen1CharmDrop>(drop); };
    for (unsigned i = 0; i < 512; ++i) {
        POE_CHECK(!std::ranges::any_of(roll(), isCharm));
    }
    context.allowCharms = true;
    context.monsterRarity = MonsterRarity::Normal;
    for (unsigned i = 0; i < 512; ++i) {
        POE_CHECK(!std::ranges::any_of(roll(), isCharm));
    }
    context.monsterRarity = MonsterRarity::Magic;
    unsigned ruby = 0;
    unsigned sapphire = 0;
    for (unsigned i = 0; i < kSamples; ++i) {
        for (const auto& drop : roll()) {
            if (const auto* charm = std::get_if<Gen1CharmDrop>(&drop)) {
                POE_CHECK(charm->charmId == "charm.Ruby" || charm->charmId == "charm.Sapphire");
                const auto form = ResolveGen1DropForm(drop, pack, nullptr, 0);
                POE_CHECK(form && form->kind == Gen1DropFormKind::Charm &&
                    form->localFormId == Gen1CharmLocalFormId(charm->charmId));
                ruby += charm->charmId == "charm.Ruby";
                sapphire += charm->charmId == "charm.Sapphire";
            }
        }
    }
    CheckProbability(ruby + sapphire, kSamples, 0.05 * pack.Rules().lootDrop.magicMonsterMultiplier);
    CheckProbability(sapphire, ruby + sapphire, 0.75);
}

POE_TEST("P5 loot filters currencies by level and available forms and draws their configured weights")
{
    const auto& pack = LootPack();
    Config config;
    config.tokenDropChance = 0;
    config.currencyDropChance = 1;
    Gen1LootContext context;
    context.effectiveMonsterLevel = 34;
    const Gen1AvailableCurrencyIds available{ "currency.Wisdom", "currency.Divine", "currency.Missing" };
    std::mt19937_64 rng(517310);
    POE_CHECK(RollGen1KillDrops(pack, config, context, {}, rng).empty());
    for (unsigned i = 0; i < 100; ++i) {
        const auto drops = RollGen1KillDrops(pack, config, context, available, rng);
        POE_CHECK(drops.size() == 1);
        POE_CHECK(std::get<Gen1CurrencyDrop>(drops.front()).contentId == "currency.Wisdom");
    }

    context.effectiveMonsterLevel = 35;
    unsigned divines = 0;
    for (unsigned i = 0; i < kSamples; ++i) {
        const auto drops = RollGen1KillDrops(pack, config, context, available, rng);
        POE_CHECK(drops.size() == 1);
        const auto& id = std::get<Gen1CurrencyDrop>(drops.front()).contentId;
        POE_CHECK(id == "currency.Wisdom" || id == "currency.Divine");
        divines += id == "currency.Divine";
    }
    CheckProbability(divines, kSamples, 12.0 / (260 + 12));
}

POE_TEST("P5 loot uses the legacy token passes and rarity odds with an optional belt group")
{
    const auto& pack = LootPack();
    Config config;
    config.tokenDropChance = 1;
    config.currencyDropChance = 0;
    config.rareTokenRatio = 0.25;
    Gen1LootContext context;
    context.effectiveMonsterLevel = 81;
    context.isDragon = true;
    context.bonusIiqPct = 100;
    context.bonusIirPct = 20;
    std::mt19937_64 rng(210123);
    constexpr unsigned samples = 10'000;
    unsigned rare = 0;
    unsigned belts = 0;
    for (const bool allowBelts : { false, true }) {
        context.allowBeltTokens = allowBelts;
        for (unsigned i = 0; i < samples; ++i) {
            unsigned tokens = 0;
            for (const auto& drop : RollGen1KillDrops(pack, config, context, {}, rng)) {
                POE_CHECK(!std::holds_alternative<Gen1UniqueTokenDrop>(drop));
                if (const auto* token = std::get_if<Gen1TokenDrop>(&drop)) {
                    ++tokens;
                    POE_CHECK(token->tier == 5);
                    POE_CHECK(token->rarity == Gen1Rarity::Magic || token->rarity == Gen1Rarity::Rare);
                    POE_CHECK(token->slotGroup <= (allowBelts ? TokenSlotGroup::Belt : TokenSlotGroup::Jewelry));
                    rare += token->rarity == Gen1Rarity::Rare;
                    belts += token->slotGroup == TokenSlotGroup::Belt;
                }
            }
            POE_CHECK(tokens == 3);
        }
    }
    CheckProbability(rare, samples * 6, 0.25 * 1.8 * 1.2);
    CheckProbability(belts, samples * 3, 1.0 / 9);
    config.enableLootDrops = false;
    POE_CHECK(RollGen1KillDrops(pack, config, context, {}, rng).empty());
}

POE_TEST("P5 unique token drops require a nonempty unique pool")
{
    const auto& pack = LootPack();
    Config config;
    config.tokenDropChance = 0;
    config.currencyDropChance = 0;
    config.uniqueDropChance = 1;
    Gen1LootContext context;
    context.effectiveMonsterLevel = 81;
    context.isDragon = true;

    Gen1ItemRecord unique;
    unique.rarity = Gen1Rarity::Unique;
    unique.itemLevel = 81;
    unique.baseId = "base.Fixture";
    unique.uniqueId = "unique.Fixture";
    const std::array pool{ unique };
    constexpr unsigned samples = 5'000;
    unsigned dropped = 0;
    std::mt19937_64 emptyRng(82384);
    std::mt19937_64 stockedRng(82384);
    for (unsigned i = 0; i < samples; ++i) {
        context.uniqueItems = {};
        const auto emptyDrops = RollGen1KillDrops(pack, config, context, {}, emptyRng);
        POE_CHECK(std::ranges::none_of(emptyDrops, [](const auto& drop) {
            return std::holds_alternative<Gen1UniqueTokenDrop>(drop);
        }));

        context.uniqueItems = pool;
        unsigned uniqueTokens = 0;
        for (const auto& drop : RollGen1KillDrops(pack, config, context, {}, stockedRng)) {
            if (const auto* token = std::get_if<Gen1UniqueTokenDrop>(&drop)) {
                POE_CHECK(token->tier == 5);
                ++uniqueTokens;
            }
        }
        POE_CHECK(uniqueTokens <= 1);
        dropped += uniqueTokens;
    }
    CheckProbability(dropped, samples, 0.95);
}

POE_TEST("P5 loot rolls uncut gems only from eligible monsters and observes their discrete level windows")
{
    const auto& pack = LootPack();
    Config config;
    config.tokenDropChance = 0;
    config.currencyDropChance = 0;
    config.bossDropMultiplier = 20;
    Gen1LootContext context;
    std::mt19937_64 rng(1801272);
    for (unsigned i = 0; i < 100; ++i) {
        POE_CHECK(RollGen1KillDrops(pack, config, context, {}, rng).empty());
    }
    context.isBoss = true;
    constexpr unsigned samples = 30'000;
    constexpr std::array low{ 18, 4, 18 };
    constexpr std::array high{ 20, 5, 20 };
    constexpr std::array atOne{ 1, 1, 4 };
    constexpr std::array weights{ 0.60, 0.25, 0.15 };
    for (const auto level : { 1u, 64u, 65u, 100u }) {
        context.effectiveMonsterLevel = level;
        std::array<std::array<unsigned, 21>, 3> counts{};
        unsigned gems = 0;
        for (unsigned i = 0; i < samples; ++i) {
            const auto drops = RollGen1KillDrops(pack, config, context, {}, rng);
            POE_CHECK(drops.size() <= 1);
            if (drops.empty()) {
                continue;
            }
            ++gems;
            const auto gem = std::get<UncutGemSpec>(drops.front());
            POE_CHECK(IsValidUncutGemSpec(gem));
            const auto index = static_cast<std::size_t>(gem.kind);
            POE_CHECK(gem.level >= (level == 1 ? atOne[index] : low[index]));
            POE_CHECK(gem.level <= (level == 1 ? atOne[index] : high[index]));
            ++counts[index][gem.level];
        }
        CheckProbability(gems, samples, 0.30);
        for (std::size_t kind = 0; kind < counts.size(); ++kind) {
            const auto lower = level == 1 ? atOne[kind] : low[kind];
            const auto upper = level == 1 ? atOne[kind] : high[kind];
            for (int roll = lower; roll <= upper; ++roll) {
                CheckProbability(counts[kind][roll], gems, weights[kind] / (upper - lower + 1));
            }
        }
    }
}
