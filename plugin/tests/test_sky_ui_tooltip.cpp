#include "test_harness.h"
#include "core/Config.h"
#include "core/GemForms.h"
#include "core/GemHelp.h"
#include "runtime/AutoTest.h"
#include "core/SkyUiTooltip.h"
#include <cstring>

using namespace SkyrimPoE::Core;
using namespace SkyTooltip;

POE_TEST("Target menu under passive overlays and IME, with modal book, console and message box")
{
    std::vector<MenuFlags> stack{{"Cursor Menu", 1, false},
                                 {"SimpleImeMenu", 8, false},
                                 {"TrueHUD", 2, false},
                                 {"MagelightFocus", 16, true},
                                 {"InventoryMenu", 9, false}};
    POE_CHECK(InputMenu(stack) == "InventoryMenu");
    for (auto blocking : {MenuFlags{"Console", 7, false}, {"MessageBoxMenu", 23, false}, {"Book Menu", 9, false}}) {
        stack.insert(stack.begin(), blocking);
        POE_CHECK(InputMenu(stack) == blocking.name);
        stack.erase(stack.begin());
    }
    POE_CHECK(InstanceMenu("ContainerMenu", true, false) && InstanceMenu("InventoryMenu", true, false));
    POE_CHECK(InstanceMenu("BarterMenu", true, false) && !InstanceMenu("GiftMenu", true, false));
    POE_CHECK(!InstanceMenu("ContainerMenu", false, false) && !InstanceMenu("InventoryMenu", true, true));
    POE_CHECK(!InstanceMenu("BarterMenu", false, false) && !InstanceMenu("BarterMenu", true, true));
    POE_CHECK(!InstanceMenu("OtherMenu", true, false));
}

POE_TEST("Barter holders come from the player or merchant chest, and other menus keep the row owner")
{
    constexpr std::uint32_t player = 20, chest = 30, merchant = 40;
    POE_CHECK(RowHolder("InventoryMenu", player, player, chest) == player);
    POE_CHECK(RowHolder("ContainerMenu", chest, player, 0) == chest);
    POE_CHECK(RowHolder("ContainerMenu", 0, player, chest) == 0);
    POE_CHECK(RowHolder("GiftMenu", merchant, player, chest) == merchant);
    POE_CHECK(RowHolder("BarterMenu", player, player, chest) == player);
    POE_CHECK(RowHolder("BarterMenu", player, player, 0) == player);
    POE_CHECK(RowHolder("BarterMenu", 0, player, chest) == chest);
    POE_CHECK(RowHolder("BarterMenu", 0, player, 0) == 0);
    POE_CHECK(RowHolder("BarterMenu", merchant, player, chest) == 0);
    POE_CHECK(RowHolder("BarterMenu", chest, player, chest) == 0);
}

POE_TEST("Barter purchase rows require the merchant chest for UID proof")
{
    constexpr std::uint32_t player = 20, chest = 30, merchant = 40;
    const auto holder = RowHolder("BarterMenu", 0, player, chest);
    const bool verified = InstanceMenu("BarterMenu", true, false);
    const std::array sold{Extra{52, chest, 1, true}};
    const std::array mismatched{Extra{52, merchant, 1, true}};
    const std::array stock{Extra{0, 0, 1, false}};
    const auto tracked = ResolveTooltipRow(1, holder, verified, sold);
    POE_CHECK(tracked.kind == RowKind::Single && tracked.tracked == std::vector<std::uint16_t>{52});
    const auto unknown = ResolveTooltipRow(1, holder, verified, mismatched);
    POE_CHECK(unknown.kind == RowKind::Unknown && unknown.unknown == 1 && unknown.tracked.empty());
    const auto plain = ResolveTooltipRow(1, holder, verified, stock);
    POE_CHECK(plain.kind == RowKind::Plain && plain.plain == 1);
    const auto missing = ResolveTooltipRow(1, RowHolder("BarterMenu", 0, player, 0), verified, stock);
    POE_CHECK(missing.kind == RowKind::Unknown && missing.unknown == 1);
}

POE_TEST("Barter plain gems and equipment use the holder's footer and crafting eligibility")
{
    constexpr std::uint32_t player = 20, chest = 30;
    const bool verified = InstanceMenu("BarterMenu", true, false);
    const auto seller = RowHolder("BarterMenu", player, player, chest);
    const auto selling = ResolveTooltipRow(2, seller, verified, {});
    POE_CHECK(selling.kind == RowKind::Plain && selling.plain == 2);
    DataPack pack;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
    const auto* fork = pack.FindGem("sup.Fork", 1);
    POE_CHECK(fork);
    ItemTooltip gem;
    gem.name = fork->name;
    const auto help = BuildGemHelpText(*fork, 1);
    POE_CHECK(!help.empty());
    auto gemLines = GemContent(gem, selling.kind, fork->kind, help, {});
    AppendFooter(gemLines, seller, seller == player, true, false);
    POE_CHECK(gemLines.size() == 5 && gemLines[1].text == "보조 젬" && gemLines[2].text == "젬 레벨 1" &&
              gemLines[3].text == help && gemLines.back().text == "메뉴를 닫고 스킬 탭에서 자세히");

    const auto holder = RowHolder("BarterMenu", 0, player, chest);
    const bool owned = holder == player;
    ItemTooltip gear;
    gear.name = "장검";
    gear.equipment = nlohmann::json{{"rarity", "normal"}, {"name", "장검"},
                                    {"implicit", nlohmann::json::array()}, {"affixes", nlohmann::json::array()},
                                    {"local", nlohmann::json::object()}};
    auto gearLines = BuildItemTooltipContent(gear, owned);
    AppendFooter(gearLines, holder, owned, false, false, "F8");
    POE_CHECK(gearLines.size() == 3 && gearLines[1].text == "PoE 옵션 없음" &&
              gearLines.back().text == "가져온 뒤 장비 탭(F8)에서 자세히");
}

POE_TEST("Resolve ledger identity and count every unit including an unlisted remainder")
{
    std::vector<Extra> extras{{52, 20, 1, true}, {53, 20, 1, true}, {55, 20, 1, false}};
    auto row = ResolveTooltipRow(3, 20, true, extras);
    POE_CHECK(row.kind == RowKind::Multiple && row.plain == 1 && row.tracked.size() == 2);
    extras.back().count = 2;
    POE_CHECK(ResolveTooltipRow(4, 20, true, extras).plain == 2);
    extras.resize(1);
    POE_CHECK(ResolveTooltipRow(1, 20, true, extras).kind == RowKind::Single);
    POE_CHECK(ResolveTooltipRow(4, 20, true, extras).plain == 3);
    extras.front().count = 2;
    POE_CHECK(ResolveTooltipRow(2, 20, true, extras).unknown == 2);
    extras.front().tracked = false;
    POE_CHECK(ResolveTooltipRow(2, 20, true, extras).kind == RowKind::Plain);
    extras.front().owner = 21;
    POE_CHECK(ResolveTooltipRow(2, 20, true, extras).kind == RowKind::Unknown);
    extras = {{12, 20, 1, true}, {12, 20, 1, true}, {13, 20, 1, true, false}, {14, 20, 1, true}};
    row = ResolveTooltipRow(4, 20, true, extras);
    POE_CHECK(row.unknown == 3 && row.tracked.size() == 1 && row.kind == RowKind::Multiple);
    POE_CHECK(ResolveTooltipRow(3, 20, true, extras).unknown == 3);
    POE_CHECK(ResolveTooltipRow(4, 0, true, extras).unknown == 4);
    POE_CHECK(ResolveTooltipRow(4, 20, false, extras).unknown == 4);
    POE_CHECK(ResolveTooltipRow(2, 20, true, {}).plain == 2);
}

POE_TEST("Grouped instances show five examples, remainder and owner-specific instructions")
{
    Row row;
    TooltipContent example{{"강철 · 단검", 123, 0, false, TooltipLineKind::Title},
                           {"고정 · 물리 피해", 0, 1, true, TooltipLineKind::Implicit},
                           {"고정 · 정확도", 0, 1, false, TooltipLineKind::Implicit},
                           {"접두 · 힘", 0, 1, true, TooltipLineKind::Prefix}};
    for (unsigned count : {2, 3, 5, 6}) {
        row.tracked.resize(count);
        row.plain = 1;
        row.unknown = 2;
        std::vector<TooltipContent> examples(count, example);
        const auto lines = MultipleContent(row, "단검", examples, 20, true, false).lines;
        POE_CHECK(std::ranges::count(lines, std::string("강철 · 단검"), &TooltipLineContent::text) ==
                  std::min(count, 5u));
        POE_CHECK(std::ranges::count(lines, std::string("+1개"), &TooltipLineContent::text) == (count == 6));
        POE_CHECK(lines[1].rgba == 123 && lines[1].separatorBefore);
        POE_CHECK(lines[2].kind == TooltipLineKind::Prefix && lines[3].kind == TooltipLineKind::Implicit);
        POE_CHECK(lines[lines.size() - 3].text == "옵션 없음 1개" &&
                  lines[lines.size() - 2].text == "확인하지 못한 2개");
        POE_CHECK(lines.back().text == "메뉴를 닫고 장비 탭에서 고르세요");
    }
    POE_CHECK(Footer(false, true, true) == "가져온 뒤 스킬 탭에서 고르세요");
    POE_CHECK(Footer(true, true, true) == "메뉴를 닫고 스킬 탭에서 고르세요");
}

POE_TEST("Type-only rows preserve currency help and unresolved owners get no footer")
{
    const std::array extras{Extra{12, 20, 1, true}};
    POE_CHECK(ResolveTooltipRow(3, 20, true, extras).kind == RowKind::Multiple);
    const auto row = ResolveTooltipRow(3, 20, true, extras, false);
    POE_CHECK(row.kind == RowKind::Plain && row.plain == 3 && row.tracked.empty());
    ItemTooltip item;
    item.name = "감정 주문서";
    item.currency = Gen1CurrencyAction::Identify;
    const auto lines = BuildItemTooltipContent(item);
    POE_CHECK(lines.size() == 2 && lines.back().text == CurrencyTooltip(Gen1CurrencyAction::Identify));
    POE_CHECK(ResolveTooltipRow(3, 0, false, extras, false).kind == RowKind::Plain);

    TooltipContent uncut{{"미가공 젬"}, {"레벨 1"}};
    const auto expected = uncut;
    AppendFooter(uncut, 0, false, true, false);
    POE_CHECK(uncut == expected);
    AppendFooter(uncut, 20, false, true, false);
    POE_CHECK(uncut.back().text == "가져온 뒤 스킬 탭에서 자세히");
}

POE_TEST("Tooltips of plain armour name the material and the temper that scaled its defence")
{
    ItemTooltip item;
    item.name = "데이드릭 갑옷";
    item.equipment = nlohmann::json{ { "rarity", "normal" }, { "name", "판금" }, { "implicit", nlohmann::json::array() },
        { "affixes", nlohmann::json::array() }, { "local", { { "armour", 231 } } },
        { "armourScale", { { "material", 1.3 }, { "qualityPct", 0.0 } } } };
    const auto has = [&](std::string_view text) {
        return std::ranges::contains(BuildItemTooltipContent(item), text, &TooltipLineContent::text);
    };
    // 같은 화면의 스카이림 방어력과 헷갈리지 않게 어느 수치로 피해를 계산하는지 적는다.
    constexpr std::string_view basis = "내가 받는 피해는 방어력이 아니라 PoE 수치로 계산합니다";
    POE_CHECK(has("PoE 방어도 231") && has("재질 배율 ×1.30") && has(basis));
    // 방패의 방어력은 막기에서 막아 낸 양을 정하므로 그 말을 쓰지 않는다.
    (*item.equipment)["local"]["blockChance"] = 26;
    POE_CHECK(has("PoE 방어도 231") && has("막기 확률 26") && !has(basis));
    (*item.equipment)["local"].erase("blockChance");
    (*item.equipment)["armourScale"]["qualityPct"] = 12.0;
    POE_CHECK(has("재질 배율 ×1.30 · 담금질 품질 +12%"));
    item.equipment->erase("armourScale");
    POE_CHECK(!has("재질 배율 ×1.30 · 담금질 품질 +12%") && !has(basis));
}

POE_TEST("Tooltips of crafted armour keep its defence, and rows of unlike tempers show the range")
{
    ItemTooltip item;
    item.name = "데이드릭 갑옷";
    item.tracked = true;
    item.equipment = nlohmann::json{ { "rarity", "magic" }, { "name", "판금" }, { "itemLevel", 90 },
        { "requirements", { { "level", 73 }, { "str", 121 }, { "dex", 0 }, { "int", 0 } } }, { "implicit", nlohmann::json::array() },
        { "affixes", nlohmann::json::array() },
        { "local", { { "armour", 889 }, { "evasion", 40 }, { "blockChance", 26 } } },
        { "armourScale", { { "material", 1.3 }, { "qualityPct", 20.0 } } } };
    (*item.equipment)["affixes"].push_back({ { "type", "prefix" }, { "textKo", "생명력" } });
    auto lines = BuildItemTooltipContent(item);
    POE_CHECK(lines.size() == 6 && lines[2].text == "요구치 · 레벨 73 · 힘 121" && lines[2].rgba == 0 && lines[3].text == "PoE 방어도 889 · 회피 40 · 막기 확률 26" &&
              lines[4].text == "재질 배율 ×1.30 · 담금질 품질 +20%" && lines[5].text == "접두 · 생명력");
    (*item.equipment)["local"].erase("blockChance");
    lines = BuildItemTooltipContent(item);
    POE_CHECK(lines.size() == 7 && lines[4].text == "내가 받는 피해는 방어력이 아니라 PoE 수치로 계산합니다");
    // 요구치가 모자라면 적힌 방어 수치도 꺼져 있다.
    item.requirementsMet = false;
    lines = BuildItemTooltipContent(item);
    POE_CHECK(lines.size() == 8 && lines[2].text == "요구치 · 레벨 73 · 힘 121 (모자람)" && lines[2].rgba == 0xff5555ff);
    POE_CHECK(lines[3].text == "채울 때까지 수치와 옵션이 꺼집니다" && lines[3].rgba == 0xff5555ff);
    item.requirementsMet = true;
    item.equipment->erase("armourScale");
    POE_CHECK(BuildItemTooltipContent(item).size() == 4);

    item.tracked = false;
    item.equipment = nlohmann::json{ { "rarity", "normal" }, { "name", "판금" }, { "implicit", nlohmann::json::array() },
        { "affixes", nlohmann::json::array() }, { "local", { { "armour", 741 }, { "blockChance", 26 } } },
        { "armourScale", { { "material", 1.3 }, { "qualityPct", 0.0 } } } };
    item.bestTempered = item.equipment;
    (*item.bestTempered)["local"]["armour"] = 889;
    (*item.bestTempered)["armourScale"]["qualityPct"] = 20.0;
    lines = BuildItemTooltipContent(item);
    POE_CHECK(lines[2].text == "PoE 방어도 741–889" && lines[3].text == "막기 확률 26" &&
              lines[4].text == "재질 배율 ×1.30 · 담금질 품질 +0–20%");
}

POE_TEST("Jewels with a UID require owner proof even when the equipment ledger could not be read")
{
    const std::array tagged{Extra{12, 20, 1, false}};
    POE_CHECK(ResolveJewelTooltipRow(1, 0, true, tagged).kind == RowKind::Unknown);
    POE_CHECK(ResolveJewelTooltipRow(1, 20, false, tagged).kind == RowKind::Unknown);
    POE_CHECK(ResolveJewelTooltipRow(1, 20, true, tagged).kind == RowKind::Plain);
    const std::array untagged{Extra{0, 0, 1, false}};
    const auto typeOnly = ResolveJewelTooltipRow(1, 0, false, untagged);
    POE_CHECK(typeOnly.kind == RowKind::Plain && typeOnly.plain == 1);
    const std::array identified{Extra{12, 20, 1, true}};
    POE_CHECK(ResolveJewelTooltipRow(1, 20, true, identified).kind == RowKind::Single);
}

POE_TEST("Barter purchase jewels without a merchant chest only show type for rows without a UID")
{
    constexpr std::uint32_t player = 20, merchant = 40;
    const auto holder = RowHolder("BarterMenu", 0, player, 0);
    const bool verified = InstanceMenu("BarterMenu", true, false);
    const std::array untagged{Extra{0, 0, 1, false}};
    const std::array tagged{Extra{52, merchant, 1, false}};

    const auto plain = ResolveJewelTooltipRow(1, holder, verified, untagged);
    POE_CHECK(plain.kind == RowKind::Plain && plain.plain == 1);
    const auto unknown = ResolveJewelTooltipRow(1, holder, verified, tagged);
    POE_CHECK(unknown.kind == RowKind::Unknown && unknown.unknown == 1 && unknown.tracked.empty());
}

POE_TEST("Barter purchase jewels with a merchant chest require its baseID to show tracked options")
{
    constexpr std::uint32_t player = 20, chest = 30, merchant = 40;
    const auto holder = RowHolder("BarterMenu", 0, player, chest);
    const bool verified = InstanceMenu("BarterMenu", true, false);
    const std::array untagged{Extra{0, 0, 1, false}};
    const std::array tracked{Extra{52, chest, 1, true}};
    const std::array mismatched{Extra{52, merchant, 1, true}};

    const auto plain = ResolveJewelTooltipRow(1, holder, verified, untagged);
    POE_CHECK(plain.kind == RowKind::Plain && plain.plain == 1);
    const auto single = ResolveJewelTooltipRow(1, holder, verified, tracked);
    POE_CHECK(single.kind == RowKind::Single && single.tracked == std::vector<std::uint16_t>{52});
    const auto unknown = ResolveJewelTooltipRow(1, holder, verified, mismatched);
    POE_CHECK(unknown.kind == RowKind::Unknown && unknown.unknown == 1 && unknown.tracked.empty());
}

POE_TEST("Grouped tooltips skip empty examples and omit each heading with its options")
{
    using enum TooltipLineKind;
    const Row row{RowKind::Multiple, {1, 2, 3, 4, 5, 6}, 1, 2};
    const TooltipContent first{{"첫 장비", 0, 0, false, Title}, {"접두 · 힘", 0, 1, false, Prefix}};
    const TooltipContent last{{"끝 장비", 0, 0, false, Title}, {"접미 · 저항", 0, 1, false, Suffix}};
    const std::vector<TooltipContent> examples{first, {}, first, first, first, last};
    auto card = MultipleContent(row, "장비", examples, 20, true, false);
    const auto has = [&](std::string_view text) {
        return std::ranges::any_of(card.lines, [&](const auto& line) { return line.text == text; });
    };
    POE_CHECK(card.exampleStarts.size() == 5 && has("+1개") && has("끝 장비") && has("접미 · 저항"));
    POE_CHECK(OmitLastExample(card));
    POE_CHECK(card.exampleStarts.size() == 4 && has("+2개") && !has("끝 장비") && !has("접미 · 저항"));
    while (OmitLastExample(card)) {}
    POE_CHECK(card.lines.size() == 5 && has("+6개") && !has("접두 · 힘") &&
              has("옵션 없음 1개") && has("확인하지 못한 2개"));
    auto index = NextLineToOmit(card.lines);
    POE_CHECK(card.lines[index].kind == TooltipLineKind::Footer);
    card.lines.erase(card.lines.begin() + index);
    POE_CHECK(card.lines[NextLineToOmit(card.lines)].text == "확인하지 못한 2개");
    auto initiallyComplete = MultipleContent(Row{RowKind::Multiple, {1, 2}}, "장비",
                                             std::span(examples).first(3), 20, true, false);
    POE_CHECK(initiallyComplete.hiddenExamples == 0 && OmitLastExample(initiallyComplete));
    POE_CHECK(initiallyComplete.lines[3].text == "+1개");
}

POE_TEST("Tooltip footer names the tab for each owner and row kind")
{
    POE_CHECK(Footer(true, false, false) == "메뉴를 닫고 장비 탭에서 자세히");
    POE_CHECK(Footer(true, false, false, "F8") == "메뉴를 닫고 장비 탭(F8)에서 자세히");
    POE_CHECK(Footer(true, true, false, "F8") == "메뉴를 닫고 스킬 탭에서 자세히");
    POE_CHECK(Footer(true, false, true, "F8") == "메뉴를 닫고 장비 탭에서 고르세요");
    POE_CHECK(Footer(true, true, true) == "메뉴를 닫고 스킬 탭에서 고르세요");
    POE_CHECK(Footer(false, false, false) == "가져온 뒤 장비 탭에서 자세히");
    POE_CHECK(Footer(false, false, false, "F8") == "가져온 뒤 장비 탭(F8)에서 자세히");
    POE_CHECK(Footer(false, true, false, "F8") == "가져온 뒤 스킬 탭에서 자세히");
    POE_CHECK(Footer(false, false, true, "F8") == "가져온 뒤 장비 탭에서 고르세요");
    POE_CHECK(Footer(false, true, true) == "가져온 뒤 스킬 탭에서 고르세요");
}

POE_TEST("Single gem tooltips keep the level and sockets and use the skill tab's level-specific help")
{
    using enum TooltipLineKind;
    DataPack pack;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
    const auto* fork = pack.FindGem("sup.Fork", 1);
    const auto* spark = pack.FindGem("gem.Spark", 1);
    const auto* earthquake = pack.FindGem("gem.Earthquake", 1);
    POE_CHECK(fork && spark && earthquake);
    const auto reason = [](const SkillEffectDefinition& def) {
        return GemForms::UseReasonText(GemForms::ClassifyUse(1, def.id).reason);
    };

    ItemTooltip plain;
    plain.name = fork->name;
    POE_CHECK(reason(*fork).empty());
    const TooltipContent expectedPlain{
        {"갈래", 0, 0, false, Title}, {"보조 젬", 0, 0, false, Meta}, {"젬 레벨 1"},
        {"투사체가 맞은 뒤 둘로 갈라집니다. 갈라진 투사체는 피해가 30% 적습니다. 비용 ×1.1."}};
    POE_CHECK(GemContent(plain, RowKind::Plain, fork->kind, BuildGemHelpText(*fork, 1), reason(*fork)) ==
              expectedPlain);

    ItemTooltip tracked;
    tracked.name = spark->name;
    tracked.gemLevel = 3;
    tracked.socketCount = 2;
    tracked.socketedNames = {fork->name};
    const auto help = BuildGemHelpText(*spark, *tracked.gemLevel);
    POE_CHECK(!help.empty() && reason(*spark).empty());
    const TooltipContent expectedTracked{
        {"전기불꽃", 0, 0, false, Title}, {"스킬 젬 · 주문", 0, 0, false, Meta}, {"젬 레벨 3"},
        {"보조 소켓 2칸"}, {"갈래", 0, 1}, {help}};
    POE_CHECK(GemContent(tracked, RowKind::Single, spark->kind, help, reason(*spark)) == expectedTracked);

    plain.name = earthquake->name;
    const TooltipContent expectedUnavailable{
        {earthquake->name, 0, 0, false, Title}, {"스킬 젬 · 공격", 0, 0, false, Meta}, {"젬 레벨 1"},
        {"PoE2 젬: 아직 구현 안 됨", 0xff5555ff, 0, false, Requirement}};
    POE_CHECK(GemContent(plain, RowKind::Plain, earthquake->kind, BuildGemHelpText(*earthquake, 1),
                         reason(*earthquake)) == expectedUnavailable);

    const auto* herald = pack.FindGem("sup.DeadlyHerald", 1);
    POE_CHECK(herald);
    plain.name = herald->name;
    const auto heraldHelp = BuildGemHelpText(*herald, 1);
    const auto heraldLines = GemContent(plain, RowKind::Plain, herald->kind, heraldHelp, reason(*herald));
    POE_CHECK(heraldLines.size() == 4 && heraldLines.back().text == heraldHelp &&
              heraldLines.back().text.contains("정신력 예약 +"));
}

POE_TEST("Gem tooltip labels cover each skill kind and unknown definitions")
{
    const std::pair<GemKind, std::string_view> labels[]{
        {GemKind::AttackChannel, "스킬 젬 · 공격"}, {GemKind::AttackMelee, "스킬 젬 · 공격"},
        {GemKind::AttackProjectile, "스킬 젬 · 공격"}, {GemKind::AttackBow, "스킬 젬 · 공격"},
        {GemKind::Spell, "스킬 젬 · 주문"}, {GemKind::Power, "스킬 젬 · 주문"}, {GemKind::Aura, "스킬 젬 · 버프"},
        {GemKind::Herald, "스킬 젬 · 전령"}, {GemKind::Guard, "스킬 젬 · 가드"},
        {GemKind::Trigger, "메타 젬"}, {GemKind::Support, "보조 젬"}, {GemKind::Unknown, "스킬 젬"}};
    ItemTooltip item;
    item.name = "젬";
    for (const auto& [kind, label] : labels) {
        const auto lines = GemContent(item, RowKind::Plain, kind, {}, {});
        POE_CHECK(lines.size() == 3 && lines[1].text == label && lines[2].text == "젬 레벨 1");
    }
}

POE_TEST("SkyUI formats a ledger gem at level zero as level one")
{
    ItemTooltip item;
    item.name = "젬";
    item.gemLevel = 0;
    item.socketCount = 2;
    POE_CHECK(DisplayGemLevel(item.gemLevel) == 1);
    const auto single = GemContent(item, RowKind::Single, GemKind::Spell, {}, {});
    const auto grouped = GemContent(item, RowKind::Multiple, GemKind::Spell, {}, {});
    POE_CHECK(single.size() == 4 && grouped.size() == 3);
    POE_CHECK(single[2].text == "젬 레벨 1" && single[3].text == "보조 소켓 2칸");
    POE_CHECK(grouped[1].text == "젬 레벨 1" && grouped[2].text == "보조 소켓 2칸");
    POE_CHECK(BuildItemTooltipContent(item)[1].text == "젬 레벨 0");
}

POE_TEST("Gem help splits by line and is omitted before the level, sockets, kind or use warning")
{
    ItemTooltip item;
    item.name = "전기불꽃";
    item.gemLevel = 3;
    item.socketCount = 2;
    constexpr auto reason = GemForms::UseReasonText(GemForms::GemUseReason::NotReady);
    auto lines = GemContent(item, RowKind::Single, GemKind::Spell, "첫 설명\r\n\n둘째 설명\n", reason);
    POE_CHECK(lines.size() == 7 && lines[4].text == "첫 설명" && lines[5].text == "둘째 설명");
    AppendFooter(lines, 20, true, true, false);
    for (const auto text : {"메뉴를 닫고 스킬 탭에서 자세히", "둘째 설명", "첫 설명", "보조 소켓 2칸",
                            "젬 레벨 3", "스킬 젬 · 주문"}) {
        const auto index = NextLineToOmit(lines);
        POE_CHECK(index < lines.size() && lines[index].text == text);
        lines.erase(lines.begin() + index);
        POE_CHECK(lines.back().text == reason);
    }
    POE_CHECK(NextLineToOmit(lines) == 1 && lines[1].text == reason);
}

POE_TEST("Grouped supports show only their original representatives and unknown gems get no details")
{
    using enum TooltipLineKind;
    ItemTooltip item;
    item.name = "갈래";
    item.gemLevel = 1;
    const Row row{RowKind::Multiple, {15, 16}};
    const std::array examples{
        GemContent(item, row.kind, GemKind::Support, "첫 설명", {}),
        GemContent(item, row.kind, GemKind::Support, "둘째 설명", "쓸 수 없음")};
    const TooltipContent expected{
        {"갈래", 0, 0, false, Title},
        {"갈래", 0, 0, true, Meta}, {"젬 레벨 1"},
        {"갈래", 0, 0, true, Meta}, {"젬 레벨 1"},
        {"메뉴를 닫고 스킬 탭에서 고르세요", 0, 0, true, TooltipLineKind::Footer}};
    POE_CHECK(MultipleContent(row, item.name, examples, 20, true, true).lines == expected);

    item.gemLevel.reset();
    item.unknownInstance = true;
    const TooltipContent unknown{{"갈래", 0, 0, false, Title}, {"PoE 정보를 확인하지 못함"}};
    for (const auto kind : {RowKind::Unknown, RowKind::Single}) {
        POE_CHECK(GemContent(item, kind, GemKind::Support, "설명", "쓸 수 없음") == unknown);
    }
}

POE_TEST("Unavailable gems still prove their ledger form while retired gems show only their type and warning")
{
    using enum TooltipLineKind;
    constexpr auto earthquake = "gem.Earthquake";
    const auto* key = GemForms::FindContent(earthquake);
    POE_CHECK(key && GemForms::ActiveForm(1, earthquake) == 0);
    POE_CHECK(MatchesGemForm(key->localFormId, earthquake));
    POE_CHECK(!MatchesGemForm(key->localFormId, "gem.Spark") && !MatchesGemForm(0, earthquake));
    const std::array extras{Extra{41, 20, 1, true, MatchesGemForm(key->localFormId, earthquake)}};
    const auto row = ResolveTooltipRow(1, 20, true, extras);
    POE_CHECK(row.kind == RowKind::Single && row.tracked.front() == 41);

    const auto* physical = GemForms::FindPhysical(key->localFormId);
    POE_CHECK(physical && RetiredGemContent("지진", *physical).empty());
    for (const auto [id, kind] : {std::pair{"ShockNova", "스킬 젬"},
                                  {"SupportBrutality", "보조 젬"},
                                  {"SupportCastOnCriticalStrike", "메타 젬"}}) {
        const auto* form = GemForms::FindPhysical(GemForms::LegacyReturnForm(id));
        POE_CHECK(form);
        const TooltipContent expected{{"은퇴한 젬", 0, 0, false, Title}, {kind, 0, 0, false, Meta},
            {std::string(GemForms::UseReasonText(GemForms::GemUseReason::Legacy)), 0xff5555ff, 0, false, Requirement}};
        POE_CHECK(RetiredGemContent("은퇴한 젬", *form) == expected);
    }
}

POE_TEST("Tooltips of plain gear name the requirements that a currency would add")
{
    ItemTooltip item;
    item.name = "데이드릭 갑옷";
    item.equipment = nlohmann::json{{"rarity", "normal"}, {"name", "심연의 흉갑"},
                                    {"implicit", nlohmann::json::array()}, {"affixes", nlohmann::json::array()},
                                    {"local", nlohmann::json::object()},
                                    {"craftRequirements", {{"str", 121}, {"dex", 0}, {"int", 60}}}};
    const auto last = BuildItemTooltipContent(item).back();
    POE_CHECK(last.text == "화폐를 쓰면 힘 121 · 지능 60 필요" && last.rgba == 0 && last.kind == TooltipLineKind::Requirement);
    item.requirementsMet = false;
    // 착용 중이라 "제작 가능"을 쓰지 않는 물건에도 요구치는 알린다.
    for (const bool allowCrafting : { true, false }) {
        const auto lines = BuildItemTooltipContent(item, allowCrafting);
        const auto& need = lines[lines.size() - 2];
        POE_CHECK(need.text == "화폐를 쓰면 힘 121 · 지능 60 필요 (모자람)" && need.rgba == 0xff5555ff);
        POE_CHECK(lines.back().text == "채울 때까지 수치와 옵션이 꺼집니다" && lines.back().rgba == 0xff5555ff);
        POE_CHECK(std::ranges::contains(lines, allowCrafting ? "PoE 옵션 없음 · 화폐로 제작 가능" : "PoE 옵션 없음", &TooltipLineContent::text));
    }
    // 남의 물건과 요구치가 없는 장비에는 적지 않는다.
    item.owned = false;
    POE_CHECK(BuildItemTooltipContent(item).back().text == "PoE 옵션 없음");
    item.owned = true;
    (*item.equipment)["craftRequirements"] = {{"str", 0}, {"dex", 0}, {"int", 0}};
    POE_CHECK(BuildItemTooltipContent(item).back().text == "PoE 옵션 없음 · 화폐로 제작 가능");
}

POE_TEST("Grid adapter keeps ABI text, colors, indentation, separators and footer boundaries")
{
    ItemTooltip item;
    item.name = std::string(127, 'x');
    auto grid = BuildItemTooltipLines(item);
    POE_CHECK(grid.size() == 1 && grid[0].text[127] == 0 && std::strlen(grid[0].text) == 127);
    for (int i = 0; i < 150; ++i)
        item.name += "검";
    auto content = BuildItemTooltipContent(item);
    POE_CHECK(content.front().text == item.name);
    POE_CHECK(std::string(BuildItemTooltipLines(item).front().text).ends_with("…"));
    item.equipment = nlohmann::json{{"rarity", "magic"},
                                    {"name", "장검"},
                                    {"itemLevel", 3},
                                    {"requirements", {{"level", 3}}},
                                    {"implicit", nlohmann::json::array()},
                                    {"affixes", nlohmann::json::array()}};
    item.tracked = true;
    item.requirementsMet = false;
    auto& options = (*item.equipment)["affixes"];
    for (int i = 0; i < 11; ++i)
        options.push_back({{"type", "prefix"}, {"textKo", "힘"}});
    POE_CHECK(BuildItemTooltipLines(item).size() == 16 &&
              std::string(BuildItemTooltipLines(item).back().text) == "자세한 것은 장비 탭");
    options.push_back(options.front());
    POE_CHECK(std::string(BuildItemTooltipLines(item).back().text) == "접두 · 힘");
    options.push_back({{"type", "suffix"}, {"textKo", "저항"}});
    content = BuildItemTooltipContent(item);
    grid = BuildItemTooltipLines(item);
    POE_CHECK(content.size() == 17 && content[4].separatorBefore && content.back().kind == TooltipLineKind::Suffix);
    POE_CHECK(grid[4].separatorBefore == 0 && grid[4].indent == 1 && grid[2].rgba == 0xff5555ff);
    POE_CHECK(std::string(grid[15].text) == "…외 2줄(장비 탭)");
    auto copy = content;
    ++copy[2].rgba;
    POE_CHECK(copy != content);
    copy = content;
    copy[4].separatorBefore = false;
    POE_CHECK(copy != content);
    copy = content;
    copy[4].indent = 0;
    POE_CHECK(copy != content);
    TooltipProbe::RequestId a{1, 2, 3, 4, 5}, b{1, 2, 3, 4, 6};
    POE_CHECK(a != b);
}

POE_TEST("Tooltip placement clears list and card, preserves the side and exposes narrow-space budgets")
{
    Geometry g{1000, 600, Rect{320, 300, 600, 500}, Rect{0, 50, 300, 330}, Rect{0, 100, 300, 130}};
    Config cfg;
    auto place = [&](Side side, double w, double h, bool minimum = false) {
        return ChooseTooltipPlacement(g, cfg, side, w, h, 1, minimum);
    };
    POE_CHECK(place(Side::None, 160, 100).side == Side::CardRight);
    POE_CHECK(place(Side::CardAbove, 160, 100).side == Side::CardAbove);
    g.card = Rect{850, 320, 990, 560};
    POE_CHECK(place(Side::None, 160, 100).side == Side::CardLeft);
    g.card.reset();
    POE_CHECK(place(Side::None, 160, 100).side == Side::RowRight);
    cfg.tooltipPlacement = Config::TooltipPlacement::Card;
    POE_CHECK(place(Side::None, 160, 100).side == Side::Fixed);
    cfg.tooltipPlacement = Config::TooltipPlacement::Row;
    g.list = Rect{0, 0, 900, 600};
    auto narrow = place(Side::None, 200, 50);
    POE_CHECK(narrow.availableWidth < 100 && narrow.rect.left >= 900);
    POE_CHECK(place(Side::None, 200, 1000, true).side == Side::Fixed);
    g.row.reset();
    POE_CHECK(place(Side::None, 160, 100).side == Side::Fixed);
    TooltipContent lines{{"제목", 0, 0, false, TooltipLineKind::Title},
                         {"요구", 0, 0, false, TooltipLineKind::Requirement},
                         {"접두", 0, 0, false, TooltipLineKind::Prefix},
                         {"설명"}};
    POE_CHECK(NextLineToOmit(lines) == 3);
    lines.pop_back();
    POE_CHECK(NextLineToOmit(lines) == 2);
}

POE_TEST("Two-line cards try a narrower adjacent placement before their minimum fallback")
{
    Geometry g{400, 100, Rect{0, 0, 290, 100}};
    Config cfg;
    const auto place = [&](double width, double height, bool minimum = false) {
        return ChooseTooltipPlacement(g, cfg, Side::None, width, height, 1, minimum);
    };
    const auto initial = place(150, 50);
    POE_CHECK(initial.side == Side::CardRight && initial.availableWidth > 0 && initial.availableWidth < 150);
    POE_CHECK(FitTooltip(initial, 150, 50, 0, 2, false) == FitAction::Narrow);
    const auto width = initial.availableWidth;
    const auto narrowed = place(width, 80);
    POE_CHECK(narrowed.side == Side::CardRight && FitTooltip(narrowed, width, 80, width, 2, false) == FitAction::Place);
    POE_CHECK(FitTooltip(place(width, 120), width, 120, width, 2, false) == FitAction::Minimum);
    const auto fallback = place(150, 120, true);
    POE_CHECK(fallback.side == Side::Fixed && FitTooltip(fallback, 150, 120, 0, 2, true) == FitAction::Place);
}

POE_TEST("A new card outranks an earlier row side and fitting tracks movement from the measurement")
{
    Geometry g{1000, 600, std::nullopt, std::nullopt, Rect{100, 300, 150, 330}};
    Config cfg;
    POE_CHECK(ChooseTooltipPlacement(g, cfg, Side::RowLeft, 80, 50, 1).side == Side::RowLeft);
    g.card = Rect{320, 300, 600, 500};
    POE_CHECK(ChooseTooltipPlacement(g, cfg, Side::RowLeft, 80, 50, 1).side == Side::CardRight);
    const auto measured = g;
    g.row->left += 0.75;
    POE_CHECK(!RegionsMoved(measured, g));
    g.row->left += 0.75;
    POE_CHECK(RegionsMoved(measured, g));
    POE_CHECK(g.HasViewport());
    g.width = 0;
    POE_CHECK(!g.HasViewport());
    g.width = 1000;
    g.height = 0;
    POE_CHECK(!g.HasViewport());
}

POE_TEST("A pending page hello starts after DOM ready, can restart on the same DOM, and rejects stale replies")
{
    using namespace std::chrono_literals;
    PageHandshake page;
    const auto now = PageHandshake::Time{} + 1s;
    POE_CHECK(page.Begin(0, now, 10s) == 0 && !page.TimedOut(now + 1min));
    const auto old = page.Begin(1, now, 10s);
    POE_CHECK(old && page.Waiting() && !page.TimedOut(now + 9s) && page.TimedOut(now + 10s));
    POE_CHECK(!page.Accept(old, now + 10s));
    page.Invalidate();
    const auto fresh = page.Begin(1, now + 1s, 10s);
    POE_CHECK(fresh && fresh != old && !page.Accept(old, now + 2s));
    POE_CHECK(page.Accept(fresh, now + 2s) && page.ReadyPage() == fresh && !page.TimedOut(now + 1min));
    POE_CHECK(page.Retry() == 1 && page.Retry() == 2 && page.Retry() == 3 && page.Retry() == 0);
    page.ResetRetries();
    POE_CHECK(page.Retry() == 1);
}

POE_TEST("Fitted tooltip measurements need a fresh full-size measurement when regions move")
{
    const Geometry sent{1000, 600, Rect{200, 200, 500, 400}, {}, {}};
    auto current = sent;
    current.card->right += 1;
    POE_CHECK(!NeedsRefit(true, sent, current));
    current.card->right += 1;
    POE_CHECK(NeedsRefit(true, sent, current));
    POE_CHECK(!NeedsRefit(false, sent, current));
    current.card.reset();
    POE_CHECK(NeedsRefit(true, sent, current));
}

POE_TEST("A view waiting for its first DOM event expires based on creation time")
{
    using namespace std::chrono_literals;
    const auto created = PageHandshake::Time{} + 1s;
    POE_CHECK(!InitialDomTimedOut(false, created, created + 9999ms, 10s));
    POE_CHECK(InitialDomTimedOut(false, created, created + 10s, 10s));
    POE_CHECK(InitialDomTimedOut(false, created, created + 1min, 10s));
    POE_CHECK(!InitialDomTimedOut(true, created, created + 1min, 10s));
}

POE_TEST("Queued tooltip replies trigger an open-menu poll before the timeout")
{
    using namespace std::chrono_literals;
    const auto now = PageHandshake::Time{} + 1s;
    POE_CHECK(!PollSelection(true, false, false, now, now + 100ms));
    POE_CHECK(PollSelection(true, true, false, now, now + 100ms));
    POE_CHECK(PollSelection(true, false, true, now, now + 100ms));
    POE_CHECK(PollSelection(true, false, false, now, now));
    POE_CHECK(!PollSelection(false, false, false, now, now));
}

POE_TEST("Tooltip configuration clamps CSS dimensions and gates the third view by generation")
{
    auto defaults = LoadConfigFromString("");
    POE_CHECK(defaults.config.tooltipEnabled && NeedsView(1, defaults.config) && !NeedsView(0, defaults.config));
    auto bad = LoadConfigFromString("[Tooltip]\nPlacement=Side\nFixedX=-2\nFixedY=9000\nMaxWidth=1\nEnable=false");
    POE_CHECK(bad.warnings.size() == 1 && bad.config.tooltipPlacement == Config::TooltipPlacement::Auto);
    POE_CHECK(bad.config.tooltipFixedX == 0 && bad.config.tooltipFixedY == 1080 && bad.config.tooltipMaxWidth == 160);
    POE_CHECK(!NeedsView(1, bad.config));
    bad.config.tooltipDiagnostics = true;
    POE_CHECK(NeedsView(1, bad.config) && !NeedsView(0, bad.config));
    auto fixed = LoadConfigFromString("[Tooltip]\nPlacement=Fixed\nFixedAnchor=BottomLeft\nMaxWidth=9999");
    POE_CHECK(fixed.config.tooltipPlacement == Config::TooltipPlacement::Fixed &&
              fixed.config.tooltipAnchor == Config::TooltipAnchor::BottomLeft && fixed.config.tooltipMaxWidth == 960);
}

POE_TEST("Tooltip AutoTest marker requires a baseline, forbids output and protects the session")
{
    using SkyrimPoE::Runtime::AutoTestMarker::ParseMarker;
    std::istringstream valid("only=tooltip\nsave=input\nquit=true\n");
    auto parsed = ParseMarker(valid);
    POE_CHECK(parsed && parsed->tooltipOnly && !parsed->tooltipProbeOnly && parsed->UsesTestSession());
    for (const auto fields : {"quit=true\n", "save=input\nout_save=file\n", "save=input\nquit=false\n",
                              "save=input\nonly=tooltipprobe\n"}) {
        std::istringstream invalid(std::string("only=tooltip\n") + fields);
        POE_CHECK(!ParseMarker(invalid));
    }
}

POE_TEST("Grid ABI bytes match the expected 16-line boundary including reserved bytes")
{
    using GridInvAPI::TooltipLine;
    ItemTooltip item;
    item.name = std::string(127, 'n');
    item.gemLevel = 7;
    for (unsigned count : {15u, 16u, 17u}) {
        item.socketedNames.assign(count - 2, "긴 소켓 이름");
        const auto actual = BuildItemTooltipLines(item);
        std::vector<TooltipLine> expected(std::min(count, 16u));
        std::memcpy(expected[0].text, item.name.data(), 127);
        std::memcpy(expected[1].text, "젬 레벨 7", sizeof("젬 레벨 7"));
        for (std::size_t i = 2; i < expected.size(); ++i) {
            const bool overflow = count > 16 && i == 15;
            const std::string_view label = overflow ? "…외 2줄(장비 탭)" : "긴 소켓 이름";
            std::memcpy(expected[i].text, label.data(), label.size());
            expected[i].indent = overflow ? 0 : 1;
        }
        POE_CHECK(actual.size() == expected.size());
        POE_CHECK(std::memcmp(actual.data(), expected.data(), expected.size() * sizeof(TooltipLine)) == 0);
    }
}
