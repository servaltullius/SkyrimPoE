#include "test_harness.h"

#include "core/UntrackedCraftingTarget.h"
#include "runtime/AutoTest.h"

#include <sstream>

using namespace SkyrimPoE::Core;
using Target = UntrackedCraftingTarget;

POE_TEST("Gen1 currency selects the requested hand of an untracked weapon")
{
    const UntrackedCraftingItems items{
        .any = true, .plainStack = true, .bagExtra = true, .worn = true, .mainHand = true, .offHand = true
    };
    POE_CHECK(SelectUntrackedCraftingTarget(items, true, true, EquipSlot::MainHand) == Target::MainHand);
    POE_CHECK(SelectUntrackedCraftingTarget(items, true, true, EquipSlot::OffHand) == Target::OffHand);
}

POE_TEST("Gen1 currency rejects a missing untracked hand without falling back")
{
    UntrackedCraftingItems items{
        .any = true, .plainStack = true, .bagExtra = true, .worn = true, .mainHand = true
    };
    POE_CHECK(SelectUntrackedCraftingTarget(items, true, true, EquipSlot::OffHand) == Target::MissingHand);
    items.mainHand = false;
    items.offHand = true;
    POE_CHECK(SelectUntrackedCraftingTarget(items, true, true, EquipSlot::MainHand) == Target::MissingHand);
    POE_CHECK(SelectUntrackedCraftingTarget({}, true, true, EquipSlot::OffHand) == Target::MissingHand);
}

POE_TEST("Gen1 currency keeps worn preference for slotless commands and ignores slots for armor")
{
    const UntrackedCraftingItems items{ .any = true, .plainStack = true, .bagExtra = true, .worn = true };
    POE_CHECK(SelectUntrackedCraftingTarget(items, true, true, std::nullopt) == Target::Worn);
    POE_CHECK(SelectUntrackedCraftingTarget(items, true, false, EquipSlot::OffHand) == Target::Worn);
    POE_CHECK(SelectUntrackedCraftingTarget(items, false, false, EquipSlot::Body) == Target::PlainStack);
    POE_CHECK(SelectUntrackedCraftingTarget(items, true, true, EquipSlot::Body) == Target::Worn);
}

POE_TEST("Gen1 bag currency prefers a plain stack then a bag extra then a worn extra")
{
    UntrackedCraftingItems items{ .any = true, .plainStack = true, .bagExtra = true, .worn = true };
    POE_CHECK(SelectUntrackedCraftingTarget(items, false, true, std::nullopt) == Target::PlainStack);
    items.plainStack = false;
    POE_CHECK(SelectUntrackedCraftingTarget(items, false, true, std::nullopt) == Target::BagExtra);
    items.bagExtra = false;
    POE_CHECK(SelectUntrackedCraftingTarget(items, false, true, std::nullopt) == Target::Worn);
    POE_CHECK(SelectUntrackedCraftingTarget({}, false, true, std::nullopt) == Target::Missing);
}

POE_TEST("Gear dual-wield AutoTest is a protected session with an input save and no output save")
{
    using SkyrimPoE::Runtime::AutoTestMarker::ParseMarker;
    const auto parse = [](const char* settings) {
        std::istringstream input(std::string("only=gear-dualwield\n") + settings);
        return ParseMarker(input);
    };
    const auto config = parse("save=p4b_save\nquit=true\n");
    POE_CHECK(config && config->gearDualWieldOnly && config->UsesTestSession() && config->EffectiveOutSave().empty());
    POE_CHECK(!parse("quit=true\n"));
    POE_CHECK(!parse("save=p4b_save\nquit=false\n"));
    POE_CHECK(!parse("save=p4b_save\nquit=true\nout_save=fixture\n"));
    POE_CHECK(!parse("save=p4b_save\nquit=true\nonly=names\n"));
}
