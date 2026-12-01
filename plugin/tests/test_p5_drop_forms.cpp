#include "test_harness.h"
#include "p5_item_test_data.h"

#include "core/Gen1DropForms.h"
#include "runtime/UncutFormTables.generated.h"

#include <algorithm>
#include <filesystem>
#include <vector>

using namespace SkyrimPoE::Core;

namespace
{
    const Gen1ItemPack& DropPack()
    {
        static const auto pack = [] {
            Gen1ItemPack loaded;
            std::string error;
            if (!loaded.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/items.json", &error)) {
                throw std::runtime_error(error);
            }
            return loaded;
        }();
        return pack;
    }

    std::uint32_t TestTokenForm(std::uint8_t tier, ItemRarity rarity, TokenSlotGroup slot) noexcept
    {
        if (tier != 4 || slot != TokenSlotGroup::Helmet) {
            return 0;
        }
        return rarity == ItemRarity::Magic ? 0x100u : rarity == ItemRarity::Rare ? 0x101u : 0u;
    }
}

POE_TEST("P5 drop forms resolve sealed tokens, unique tokens and every uncut gem to the correct kind")
{
    const auto& pack = DropPack();
    constexpr std::uint32_t uniqueToken = 0x200;
    const auto resolve = [&](const Gen1LootDrop& drop) {
        return ResolveGen1DropForm(drop, pack, TestTokenForm, uniqueToken);
    };
    const auto magic = resolve(Gen1TokenDrop{ 4, Gen1Rarity::Magic, TokenSlotGroup::Helmet });
    const auto rare = resolve(Gen1TokenDrop{ 4, Gen1Rarity::Rare, TokenSlotGroup::Helmet });
    const auto unique = resolve(Gen1UniqueTokenDrop{ 5 });
    POE_CHECK(magic && magic->kind == Gen1DropFormKind::SealedToken);
    POE_CHECK(magic->localFormId == 0x100 && magic->worldDropTier == 1);
    POE_CHECK(rare && rare->kind == Gen1DropFormKind::SealedToken);
    POE_CHECK(rare->localFormId == 0x101 && rare->worldDropTier == 2);
    POE_CHECK(unique && unique->kind == Gen1DropFormKind::UniqueToken);
    POE_CHECK(unique->localFormId == uniqueToken && unique->worldDropTier == 2);
    POE_CHECK(!resolve(Gen1TokenDrop{ 4, Gen1Rarity::Normal, TokenSlotGroup::Helmet }));
    POE_CHECK(!resolve(Gen1TokenDrop{ 4, Gen1Rarity::Magic, TokenSlotGroup::Map }));
    POE_CHECK(!resolve(Gen1TokenDrop{ 0, Gen1Rarity::Magic, TokenSlotGroup::Helmet }));

    for (const auto& entry : UncutForms::kForms) {
        const auto spec = ParseUncutContentId(entry.contentId);
        POE_CHECK(spec);
        const auto uncut = resolve(*spec);
        POE_CHECK(uncut && uncut->kind == Gen1DropFormKind::UncutGem);
        POE_CHECK(uncut->localFormId == entry.localFormId && uncut->worldDropTier == 1);
        POE_CHECK(UncutGemSpecFromLocalFormId(uncut->localFormId) == spec);
        POE_CHECK(!IsGen1CurrencyLocalFormId(uncut->localFormId));
    }
    POE_CHECK(!resolve(UncutGemSpec{ UncutGemKind::Spirit, 3 }));
}

POE_TEST("P5 drop forms preserve retained currency floor priority and reject missing currency forms")
{
    const auto& pack = DropPack();
    const auto resolve = [&](std::string_view id) {
        return ResolveGen1DropForm(Gen1CurrencyDrop{ std::string(id) }, pack, nullptr, 0);
    };
    for (const auto* name : { "Wisdom", "Transmutation", "Augmentation", "Regal", "Alchemy", "Chaos",
             "Exalted", "Divine", "Regret" }) {
        const auto id = std::string("currency.") + name;
        const auto currency = resolve(id);
        POE_CHECK(currency && currency->kind == Gen1DropFormKind::Currency);
        POE_CHECK(currency->localFormId == Gen1CurrencyLocalFormId(id));
        POE_CHECK(IsGen1CurrencyLocalFormId(currency->localFormId));
        const bool ordinary = id == "currency.Wisdom" || id == "currency.Transmutation" || id == "currency.Augmentation";
        POE_CHECK(currency->worldDropTier == (ordinary ? 0 : 2));
    }
    using namespace SkyrimPoE::Tests::P5;
    auto fixture = EmptyPack();
    fixture["currencies"].push_back(Currency("annul"));
    const auto unlisted = ParsePack(fixture);
    POE_CHECK(unlisted.FindCurrency("currency.Fixture"));
    POE_CHECK(!ResolveGen1DropForm(Gen1CurrencyDrop{ "currency.Fixture" }, unlisted, nullptr, 0));
    POE_CHECK(!resolve("currency.Unknown"));
    POE_CHECK(!IsGen1CurrencyLocalFormId(0));
}

POE_TEST("P5 every generation-1 pack currency resolves to its own ledger form")
{
    // 팩 화폐 ID 집합과 생성 표가 같다는 것은 tools/esp/test_gen_currency_tables.py가 본다.
    const auto& pack = DropPack();
    std::vector<std::uint32_t> seen;
    for (const auto& entry : CurrencyForms::kForms) {
        POE_CHECK(pack.FindCurrency(entry.contentId));
        const auto form = ResolveGen1DropForm(Gen1CurrencyDrop{ std::string(entry.contentId) }, pack, nullptr, 0);
        POE_CHECK(form && form->kind == Gen1DropFormKind::Currency);
        POE_CHECK(form && form->localFormId == entry.localFormId);
        POE_CHECK(std::ranges::find(seen, entry.localFormId) == seen.end());
        seen.push_back(entry.localFormId);
    }
    POE_CHECK(seen.size() == 24);
    for (const std::uint32_t retired : { 0x000822u, 0x000827u, 0x00082Au }) {
        POE_CHECK(!IsGen1CurrencyLocalFormId(retired));
    }
}

POE_TEST("P5 new currency floor priorities apply independently of form availability")
{
    const auto& pack = DropPack();
    for (const auto* id : { "currency.Augmentation2", "currency.Augmentation3", "currency.Chaos2", "currency.Chaos3",
             "currency.Exalted2", "currency.Exalted3", "currency.Regal2", "currency.Regal3",
             "currency.Transmutation2", "currency.Transmutation3", "currency.Annulment", "currency.Chance",
             "currency.GreaterJeweller", "currency.PerfectJeweller" }) {
        const auto* currency = pack.FindCurrency(id);
        POE_CHECK(currency);
        POE_CHECK(Gen1CurrencyWorldDropTier(*currency) == 2);
    }
    const auto* lesserJeweller = pack.FindCurrency("currency.LesserJeweller");
    POE_CHECK(lesserJeweller);
    POE_CHECK(Gen1CurrencyWorldDropTier(*lesserJeweller) == 1);
}
