#include "core/ItemDisplayName.h"
#include "core/Gen1ItemRoll.h"
#include "core/Types.h"
#include "p5_item_test_data.h"
#include "runtime/AutoTest.h"
#include "test_harness.h"

#include <sstream>

using namespace SkyrimPoE::Core;

POE_TEST("Item display name validates UTF-8 and truncates at the 256-byte boundary")
{
    POE_CHECK(IsValidUtf8DisplayName(""));
    POE_CHECK(IsValidUtf8DisplayName("강철 단검 ★ 🗡"));
    POE_CHECK(!IsValidUtf8DisplayName(std::string_view("a\0b", 3)));
    for (const auto invalid : { "\x1F", "\x7F", "\x80", "\xC0\xAF", "\xED\xA0\x80",
             "\xF4\x90\x80\x80", "\xE2\x98", "\xE2  " }) {
        POE_CHECK(!IsValidUtf8DisplayName(invalid));
    }
    std::string name;
    for (int i = 0; i < 86; ++i) name += "검";
    POE_CHECK(name.size() > kMaxGen1NameBytes && IsValidUtf8DisplayName(name));
    POE_CHECK(TruncateUtf8Bytes(name, kMaxGen1NameBytes).size() == 255);
    POE_CHECK(TruncateUtf8Bytes("x" + name, kMaxGen1NameBytes).size() == 256);
    POE_CHECK(TruncateUtf8Bytes("x🗡", 4) == "x");
    POE_CHECK(TruncateUtf8Bytes("x🗡", 5) == "x🗡");
    POE_CHECK(TruncateUtf8Bytes("검", 0).empty());
}

POE_TEST("Item display name removes temper suffix at the stored byte length")
{
    POE_CHECK(ExtractCustomBaseName("강철 (+1)", false, 6).empty());
    POE_CHECK(ExtractCustomBaseName("강철 (+1)", true, 6) == "강철");
    POE_CHECK(ExtractCustomBaseName("강철 (+1)", true, 5) == "강");
    POE_CHECK(ExtractCustomBaseName("단검", true, 0) == "단검");
    POE_CHECK(ExtractCustomBaseName("단검", true, 99) == "단검");
}

POE_TEST("Item display name preserves the original Calamity marker slices")
{
    const auto marked = SplitCalamityMarkers("  ★★★★  ** [U] 농부의 신발  ** ★★  ");
    POE_CHECK(marked.leading == "  ★★★★  ** ");
    POE_CHECK(marked.core == "[U] 농부의 신발");
    POE_CHECK(marked.trailing == "  ** ★★  ");
    POE_CHECK(ReattachCalamityMarkers(marked, "새 이름") == "  ★★★★  ** 새 이름  ** ★★  ");
    POE_CHECK(SplitCalamityMarkers("강철 단검**").trailing == "**");
    POE_CHECK(SplitCalamityMarkers("이름★ * ★ ** ★").core == "이름★");
    POE_CHECK(SplitCalamityMarkers("이름★★★★").core == "이름★★★★");
    POE_CHECK(SplitCalamityMarkers("**** 이름").core == "**** 이름");
    POE_CHECK(SplitCalamityMarkers("  이름 [U] ").core == "  이름 [U] ");
    POE_CHECK(SplitCalamityMarkers("").core.empty());
}

POE_TEST("Item display name round-trips trailing stars and marker-only names")
{
    const auto trailing = SplitCalamityMarkers("강철 단검★★");
    POE_CHECK(trailing.leading.empty());
    POE_CHECK(trailing.core == "강철 단검");
    POE_CHECK(trailing.trailing == "★★");
    for (const std::string_view name : { "★", "**", "  **  " }) {
        const auto slices = SplitCalamityMarkers(name);
        POE_CHECK(slices.core.empty());
        POE_CHECK(ReattachCalamityMarkers(slices, {}) == name);
    }
}

POE_TEST("Item display name requires exact ownership for uninstall and protects external names")
{
    NameOwnershipInput input{ .isPlayerSet = true, .displayName = "★ 철검** (+1)",
        .customNameLength = 12, .baseFormName = "철검", .appliedName = {} };
    POE_CHECK(CanOverwriteName(input));
    POE_CHECK(!CanStripNameForUninstall(input));
    input.baseFormName = "기본";
    POE_CHECK(!CanOverwriteName(input));
    input.appliedName = "철검";
    POE_CHECK(CanOverwriteName(input));
    POE_CHECK(CanStripNameForUninstall(input));
    for (auto flag : { &NameOwnershipInput::hasShadowingOriginalRefName, &NameOwnershipInput::hasDisplayNameText,
             &NameOwnershipInput::hasOwnerQuest }) {
        input.*flag = true;
        POE_CHECK(!CanOverwriteName(input));
        POE_CHECK(!CanStripNameForUninstall(input));
        input.*flag = false;
    }
    input.isPlayerSet = false;
    POE_CHECK(CanOverwriteName(input));
    POE_CHECK(!CanStripNameForUninstall(input));
}

POE_TEST("Item display name keeps ownership while an original reference shadows it")
{
    NameOwnershipInput input{ .isPlayerSet = true, .displayName = "철검", .customNameLength = 6,
        .baseFormName = "기본", .appliedName = "철검" };
    POE_CHECK(!ShouldReleaseNameOwnership(input));
    input.hasShadowingOriginalRefName = true;
    POE_CHECK(!CanOverwriteName(input));
    POE_CHECK(!ShouldReleaseNameOwnership(input));
    input.hasShadowingOriginalRefName = false;
    input.displayName = "플레이어 이름";
    input.customNameLength = 19;
    POE_CHECK(ShouldReleaseNameOwnership(input));
    input.hasShadowingOriginalRefName = true;
    POE_CHECK(!ShouldReleaseNameOwnership(input));
    input.hasShadowingOriginalRefName = false;
    input.displayName = "철검";
    input.customNameLength = 6;
    for (auto flag : { &NameOwnershipInput::hasDisplayNameText, &NameOwnershipInput::hasOwnerQuest }) {
        input.*flag = true;
        POE_CHECK(ShouldReleaseNameOwnership(input));
        input.*flag = false;
    }
    input.appliedName = {};
    input.displayName = "플레이어 이름";
    input.customNameLength = 19;
    POE_CHECK(!ShouldReleaseNameOwnership(input));
}

POE_TEST("Item display name keeps ownership of names composed from a marked base form name")
{
    POE_CHECK(BaseNameCore("검★") == "검");
    POE_CHECK(BaseNameCore("★ 엘프 갑옷") == "엘프 갑옷");
    POE_CHECK(BaseNameCore("** 성검") == "성검");
    POE_CHECK(BaseNameCore("강철 단검**") == "강철 단검");
    POE_CHECK(BaseNameCore("강철 단검") == "강철 단검");
    POE_CHECK(BaseNameCore("★").empty());
    POE_CHECK(BaseNameCore("").empty());
    // Composed from the core, our name has no marker for the next check to split off, so it stays ours.
    const auto base = BaseNameCore("검★");
    const std::string applied = "거대한 타쇄자 · " + std::string(base);
    NameOwnershipInput input{ .isPlayerSet = true, .displayName = applied, .customNameLength = 0,
        .baseFormName = base, .appliedName = applied };
    POE_CHECK(CanOverwriteName(input));
    POE_CHECK(CanStripNameForUninstall(input));
    POE_CHECK(!ShouldReleaseNameOwnership(input));
    // The raw marked base, which the old composition used, loses the name on the next check.
    const std::string raw = "거대한 타쇄자 · 검★";
    input.displayName = raw;
    input.appliedName = raw;
    input.baseFormName = "검★";
    POE_CHECK(!CanOverwriteName(input));
}

POE_TEST("Item display name compares names with ASCII case folded like the engine's string pool")
{
    POE_CHECK(SameDisplayName("스킬 젬: 전기불꽃 Lv.3", "스킬 젬: 전기불꽃 LV.3"));
    POE_CHECK(SameDisplayName("", ""));
    POE_CHECK(!SameDisplayName("스킬 젬: 전기불꽃 Lv.3", "스킬 젬: 전기불꽃 Lv.4"));
    POE_CHECK(!SameDisplayName("검", "검 "));
    POE_CHECK(!SameDisplayName("é", "É"));
    NameOwnershipInput input{ .isPlayerSet = true, .displayName = "[u] 농부의 신발", .customNameLength = 0,
        .baseFormName = "기본", .appliedName = "[U] 농부의 신발" };
    POE_CHECK(CanOverwriteName(input));
    POE_CHECK(CanStripNameForUninstall(input));
    POE_CHECK(!ShouldReleaseNameOwnership(input));
    input.displayName = "[U] 다른 신발";
    POE_CHECK(!CanOverwriteName(input));
    POE_CHECK(ShouldReleaseNameOwnership(input));
}

POE_TEST("Item display name refuses ownership from a missing base form name")
{
    NameOwnershipInput input{ .isPlayerSet = true, .displayName = {},
        .baseFormName = {}, .appliedName = {} };
    for (const std::string_view name : { "", "★", "**", "  **  " }) {
        input.displayName = name;
        POE_CHECK(!CanOverwriteName(input));
    }
    const std::string nonUtf8 = "철검\xFF외부";
    NameOwnershipInput external{ .isPlayerSet = true, .displayName = nonUtf8,
        .customNameLength = 0, .baseFormName = "철검", .appliedName = "철검" };
    POE_CHECK(!CanOverwriteName(external));
    POE_CHECK(!CanStripNameForUninstall(external));
    POE_CHECK(ExtractCustomBaseName(nonUtf8, true, 0) == nonUtf8);
    POE_CHECK(ShouldCopyCustomNameOnSplit(true, false, false, nonUtf8, 0) == nonUtf8);
}

POE_TEST("Item display name copies only an unprotected custom base on split")
{
    POE_CHECK(!ShouldCopyCustomNameOnSplit(false, false, false, "단련품 (+1)", 0));
    POE_CHECK(!ShouldCopyCustomNameOnSplit(true, true, false, "퀘스트 이름", 0));
    POE_CHECK(!ShouldCopyCustomNameOnSplit(true, false, true, "퀘스트 이름", 0));
    POE_CHECK(!ShouldCopyCustomNameOnSplit(true, false, false, "", 0));
    POE_CHECK(ShouldCopyCustomNameOnSplit(true, false, false, "★ 철검 (+1)", 10) == "★ 철검");
}

POE_TEST("Generation-one item display names use the localized prefix and suffix, independent of roll order")
{
    using namespace SkyrimPoE::Tests::P5;
    auto source = EmptyPack();
    auto prefix = FixedAffix("affix.Prefix", "prefix", "빛나는");
    auto suffix = FixedAffix("affix.Suffix", "suffix", "of the Bear");
    source["affixes"] = { prefix, suffix };
    const auto pack = ParsePack(source);
    Gen1ItemRecord item;
    POE_CHECK(Gen1EquipmentDisplayName(pack, item, "강철 검").empty());
    item.rarity = Gen1Rarity::Magic;
    POE_CHECK(Gen1EquipmentDisplayName(pack, item, "강철 검").empty());
    item.affixes = { { "affix.Suffix", Gen1AffixType::Suffix, { 1 } } };
    POE_CHECK(Gen1EquipmentDisplayName(pack, item, "강철 검") == "강철 검 of the Bear");
    item.affixes.push_back({ "affix.Prefix", Gen1AffixType::Prefix, { 3 } });
    POE_CHECK(Gen1EquipmentDisplayName(pack, item, "강철 검") == "빛나는 강철 검 of the Bear");
    item.affixes.erase(item.affixes.begin());
    POE_CHECK(Gen1EquipmentDisplayName(pack, item, "강철 검") == "빛나는 강철 검");

    item.rarity = Gen1Rarity::Rare;
    item.affixes.clear();
    POE_CHECK(Gen1EquipmentDisplayName(pack, item, "강철 검").empty());
    item.rareName = "별의 상처";
    POE_CHECK(Gen1EquipmentDisplayName(pack, item, "강철 검") == "별의 상처 · 강철 검");
}

POE_TEST("Generation-one rare naming selects tag-specific words before each default fallback")
{
    using namespace SkyrimPoE::Tests::P5;
    auto source = EmptyPack();
    auto bow = FixedBase("base.TestBow", "Bow");
    bow["tags"] = { "default", "bow", "ranged" };
    source["bases"] = { bow, FixedBase("base.TestRing") };
    const auto word = [](const char* ko, const char* en, const char* tag, unsigned weight) -> Json {
        return { { "textKo", ko }, { "textEn", en }, { "spawnWeights", Json::array({ Json::array({ tag, weight }) }) } };
    };
    source["names"]["rarePrefixes"].push_back(word("Star", "Star", "default", 1));
    source["names"]["rareSuffixes"] = { word("시위", "String", "bow", 2), word("그림자", "Shadow", "default", 100) };
    const auto pack = ParsePack(source);
    std::mt19937_64 rng(442);
    POE_CHECK(RollGen1RareName(pack, *pack.FindBase("base.TestBow"), rng) == "Star 시위");
    POE_CHECK(RollGen1RareName(pack, *pack.FindBase("base.TestRing"), rng) == "Star 그림자");
    source["names"]["rareSuffixes"].erase(1);
    const auto noFallback = ParsePack(source);
    POE_CHECK(RollGen1RareName(noFallback, *noFallback.FindBase("base.TestRing"), rng).empty());

    // The first matching tag decides: bow 2 before ranged 7 gives 2 against 1, not the summed 9 against 1.
    source["names"]["rareSuffixes"][0]["spawnWeights"].push_back(Json::array({ "ranged", 7 }));
    source["names"]["rareSuffixes"].push_back(word("그림자", "Shadow", "bow", 1));
    const auto weighted = ParsePack(source);
    const auto* weightedBow = weighted.FindBase("base.TestBow");
    POE_CHECK(Gen1RareWordTagWeight(weighted.Names().rareSuffixes.at(0), *weightedBow) == 2u);
    constexpr unsigned samples = 4096;
    unsigned selected = 0;
    for (unsigned draw = 0; draw < samples; ++draw) {
        selected += RollGen1RareName(weighted, *weightedBow, rng) == "Star 시위";
    }
    CheckProbability(selected, samples, 2.0 / 3.0);

    const Gen1RareNameWord zeroFirst{ { "x", "x" }, { { "ranged", 0 }, { "bow", 5 } } };
    const Gen1RareNameWord bowFirst{ { "x", "x" }, { { "bow", 5 }, { "ranged", 0 } } };
    const Gen1RareNameWord defaultOnly{ { "x", "x" }, { { "default", 9 } } };
    POE_CHECK(Gen1RareWordTagWeight(zeroFirst, *weightedBow) == 0u);
    POE_CHECK(Gen1RareWordTagWeight(bowFirst, *weightedBow) == 5u);
    POE_CHECK(!Gen1RareWordTagWeight(defaultOnly, *weightedBow));

    Gen1ItemPack realPack;
    POE_CHECK(realPack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "items.json"));
    const auto crossbows = realPack.FindBases(Gen1ItemFamily::Crossbow);
    POE_CHECK(!crossbows.empty());
    const auto& suffixes = realPack.Names().rareSuffixes;
    POE_CHECK(std::ranges::count_if(suffixes, [](const auto& entry) {
        return entry.WeightFor("crossbow").has_value();
    }) == 24);
    const auto* crossbow = crossbows.front();
    for (unsigned draw = 0; draw < 32; ++draw) {
        const auto name = RollGen1RareName(realPack, *crossbow, rng);
        POE_CHECK(std::ranges::any_of(suffixes, [&](const auto& entry) {
            return Gen1RareWordTagWeight(entry, *crossbow).value_or(0) > 0 && name.ends_with(" " + (entry.text.textKo.empty() ? entry.text.textEn : entry.text.textKo));
        }));
    }
}

POE_TEST("Generation-one rare name stream leaves the shared generator and never reuses its next draw")
{
    std::mt19937_64 shared(442);
    const auto before = shared;
    auto names = Gen1RareNameRng(shared);
    POE_CHECK(shared == before);
    auto next = shared;
    std::mt19937_64 reused{ next() };
    POE_CHECK(names() != shared());
    POE_CHECK(Gen1RareNameRng(before)() != reused());
}

POE_TEST("Generation-one gem names keep the physical base label and level, and preserve UTF-8 markers at 256 bytes")
{
    constexpr std::string_view base = "스킬 젬: 전기불꽃";
    POE_CHECK(Gen1GemDisplayName(base, 1, GemKind::Spell, 3, false, false) == "스킬 젬: 전기불꽃 Lv.3");
    POE_CHECK(Gen1GemDisplayName("메타 젬: 치명타 시 시전", 1, GemKind::Trigger, 12, false, false) ==
        "메타 젬: 치명타 시 시전 Lv.12");
    POE_CHECK(Gen1GemDisplayName(base, 1, GemKind::Support, 1, false, false).empty());
    POE_CHECK(Gen1GemDisplayName(base, 1, GemKind::Spell, 1, false, true).empty());
    POE_CHECK(Gen1GemDisplayName(base, 1, GemKind::Spell, 1, true, false).empty());
    POE_CHECK(Gen1GemDisplayName(base, 0, GemKind::Spell, 1, false, false).empty());
    POE_CHECK(Gen1GemDisplayName(base, 1, GemKind::Spell, 0, false, false).empty());

    const auto slices = SplitCalamityMarkers("** 원형 이름 ★");
    std::string longCore;
    for (std::size_t i = 0; i < kMaxGen1NameBytes; ++i) longCore += "검";
    const auto fitted = FitDisplayNameCore(slices, longCore);
    const auto name = ReattachCalamityMarkers(slices, fitted);
    POE_CHECK(name.size() <= kMaxGen1NameBytes && name.size() + 3 > kMaxGen1NameBytes);
    POE_CHECK(IsValidUtf8DisplayName(name) && fitted.size() % 3 == 0);
    POE_CHECK(name.starts_with(slices.leading) && name.ends_with(slices.trailing));
}

POE_TEST("Names production scene uses a protected input-only session")
{
    using SkyrimPoE::Runtime::AutoTestMarker::ParseMarker;
    std::istringstream input("only=names\nsave=p4b_save\nquit=true\n");
    const auto scene = ParseMarker(input);
    POE_CHECK(scene && scene->namesOnly && scene->UsesTestSession() && !scene->NamesProbeScene() &&
        scene->EffectiveOutSave().empty());
    for (const auto invalid : { "only=names\nquit=true", "only=names\nsave=p4b_save\nquit=false",
             "only=names\nsave=p4b_save\nquit=true\nout_save=another",
             "only=names\nonly=namesprobe-verify\nsave=p4b_save\nquit=true" }) {
        std::istringstream marker(invalid);
        POE_CHECK(!ParseMarker(marker));
    }
}

POE_TEST("Names probe markers enforce the two protected save contracts")
{
    using SkyrimPoE::Runtime::AutoTestMarker::ParseMarker;
    std::istringstream write("only=namesprobe-write\nsave=baseline\nout_save=N0.ess\nquit=true\n");
    const auto writer = ParseMarker(write);
    POE_CHECK(writer && writer->UsesTestSession() && writer->namesProbeWriteOnly &&
        !writer->namesProbeVerifyOnly && writer->outSave == "N0");

    std::istringstream verify("only=namesprobe-verify\nsave=n0\nquit=true\n");
    const auto reader = ParseMarker(verify);
    POE_CHECK(reader && reader->UsesTestSession() && reader->namesProbeVerifyOnly &&
        !reader->namesProbeWriteOnly && reader->EffectiveOutSave().empty());
    std::istringstream verifyUnusedTemp("only=namesprobe-verify\nsave=SKYRIMPOE_AUTOTEST.ess\nquit=true\n");
    POE_CHECK(ParseMarker(verifyUnusedTemp));

    for (const auto invalid : {
             "only=namesprobe-write\nsave=N0\nout_save=n0.ESS\nquit=true",
             "only=namesprobe-write\nout_save=n0\nquit=true",
             "only=namesprobe-write\nsave=baseline\nquit=true",
             "only=namesprobe-write\nsave=baseline\nout_save=n0",
             "only=namesprobe-write\nsave=baseline\nout_save=n0\nquit=invalid",
             "only=namesprobe-verify\nsave=n0\nout_save=other\nquit=true",
             "only=namesprobe-verify\nsave=n0\nout_save=\nquit=true",
             "only=namesprobe-verify\nquit=true",
             "only=namesprobe-verify\nsave=n0\nquit=false",
             "only=namesprobe-verify\nsave=n0\nquit=0",
             "only=namesprobe-verify\nsave=n0\nquit=invalid",
             "only=namesprobe-write\nsave=baseline\nout_save=n0\nquit=true\nquit=false",
             "only=namesprobe-write\nsave=baseline\nout_save=n0\nquit=true\nquit=invalid",
             "only=namesprobe-verify\nonly=namesprobe-write\nsave=baseline\nout_save=n0\nquit=true" }) {
        std::istringstream input(invalid);
        POE_CHECK(!ParseMarker(input));
    }
    std::istringstream writeUnusedTemp("only=namesprobe-write\nsave=SKYRIMPOE_AUTOTEST.ess\nout_save=N0\nquit=true\n");
    POE_CHECK(ParseMarker(writeUnusedTemp));
}

POE_TEST("Names probe markers accept Boolean aliases and a UTF-8 save stem")
{
    using SkyrimPoE::Runtime::AutoTestMarker::ParseMarker;
    for (const std::string_view quit : { "1", "yes" }) {
        std::istringstream write("only=namesprobe-write\nsave=세이브_n0.ess\nout_save=출력_n0\nquit=" + std::string(quit));
        const auto writer = ParseMarker(write);
        POE_CHECK(writer && writer->namesProbeWriteOnly && writer->quitWhenDone &&
            writer->baselineSave == "세이브_n0" && writer->outSave == "출력_n0");
        std::istringstream verify("only=namesprobe-verify\nsave=세이브_n0\nquit=" + std::string(quit));
        const auto reader = ParseMarker(verify);
        POE_CHECK(reader && reader->namesProbeVerifyOnly && reader->quitWhenDone && reader->baselineSave == "세이브_n0");
    }
}

POE_TEST("Names trade and restart markers protect baseline and deny unexpected output")
{
    using SkyrimPoE::Runtime::AutoTestMarker::ParseMarker;
    const auto parse = [](std::string_view mode, std::string_view fields) {
        std::istringstream stream("only=" + std::string(mode) + "\n" + std::string(fields));
        return ParseMarker(stream);
    };
    for (const auto mode : { "names-trade", "names-showcase-write", "tooltip-grid", "names-uninstall-write",
             "names-uninstall-verify", "names-legacy-write", "names-legacy-verify" }) {
        const std::string_view name(mode);
        const bool writes = name.ends_with("-write");
        const bool usesBaseline = writes || name == "names-trade" || name == "tooltip-grid";
        std::string fields = usesBaseline ? "save=P4B_SAVE.ess\n" : "save=픽스처_nospoe.ess\n";
        if (writes) fields += "out_save=픽스처\n";
        const auto marker = parse(mode, fields + "quit=true\n");
        POE_CHECK(marker && marker->NamesExtra() && marker->UsesTestSession() && marker->NamesExtraWrite() == writes);
        if (marker) {
            const std::string_view output = writes ? "픽스처" :
                name == "names-legacy-verify" ? "픽스처_nospoe_roundtrip" : "";
            POE_CHECK(marker->EffectiveOutSave() == output);
        }
        POE_CHECK(!parse(mode, fields));
        POE_CHECK(!parse(mode, fields + "quit=false\n"));
        POE_CHECK(!parse(mode, fields + "quit=true\nonly=names\n"));
        POE_CHECK(!parse(mode, "quit=true\nout_save=픽스처\n"));
        if (writes) {
            POE_CHECK(!parse(mode, "save=p4b_save\nquit=true\n"));
            POE_CHECK(!parse(mode, "save=p4b_save\nout_save=P4B_SAVE.ess\nquit=true\n"));
        } else {
            POE_CHECK(!parse(mode, fields + "quit=true\nout_save=\n"));
        }
    }
    POE_CHECK(!parse("names-uninstall-verify", "save=fixture\nquit=true\n"));
    POE_CHECK(!parse("names-uninstall-verify", "save=fixture_noskse\nquit=true\n"));
    POE_CHECK(!parse("names-legacy-verify", "save=p4b_save\nquit=true\n"));
    POE_CHECK(!parse("names-trade", "save=fixture\nquit=true\n"));
    POE_CHECK(!parse("tooltip-grid", "save=fixture\nquit=true\n"));
}
