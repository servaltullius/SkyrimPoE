#include "p5_item_test_data.h"

#include "core/Gen1LootTable.h"
#include "core/Gen1DropForms.h"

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
