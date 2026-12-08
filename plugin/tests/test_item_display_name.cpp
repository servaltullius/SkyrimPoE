#include "core/ItemDisplayName.h"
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
