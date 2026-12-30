#include "test_harness.h"

#include "core/UntrackedCraftingTarget.h"
#include "runtime/AutoTest.h"

#include <sstream>

using namespace SkyrimPoE::Core;
using Target = UntrackedCraftingTarget;
using Pool = UntrackedCraftingPool;

POE_TEST("Gen1 equipped currency treats a missing or zero UID as a candidate")
{
    POE_CHECK(IsGen1CurrencyUidZeroCandidate(0, false, false));  // ExtraUniqueID 없음
    POE_CHECK(IsGen1CurrencyUidZeroCandidate(0, true, false));   // 플레이어 소유 ExtraUniqueID의 번호가 0
}

POE_TEST("Gen1 equipped currency excludes player UIDs even without a tracking record")
{
    POE_CHECK(!IsGen1CurrencyUidZeroCandidate(1, true, false));
    POE_CHECK(!IsGen1CurrencyUidZeroCandidate(1, true, true));
}

POE_TEST("Gen1 equipped currency accepts foreign UIDs only when untracked")
{
    POE_CHECK(IsGen1CurrencyUidZeroCandidate(1, false, false));
    POE_CHECK(!IsGen1CurrencyUidZeroCandidate(1, false, true));
}

POE_TEST("Gen1 currency selects the requested hand of an untracked weapon")
{
    const UntrackedCraftingItems items{
        .any = true, .plainStack = true, .bagExtra = true, .worn = true, .mainHand = true, .offHand = true
    };
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Worn, true, EquipSlot::MainHand) == Target::MainHand);
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Worn, true, EquipSlot::OffHand) == Target::OffHand);
}

POE_TEST("Gen1 currency rejects a missing untracked hand without falling back")
{
    UntrackedCraftingItems items{
        .any = true, .plainStack = true, .bagExtra = true, .worn = true, .mainHand = true
    };
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Worn, true, EquipSlot::OffHand) == Target::MissingHand);
    items.mainHand = false;
    items.offHand = true;
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Worn, true, EquipSlot::MainHand) == Target::MissingHand);
    POE_CHECK(SelectUntrackedCraftingTarget({}, Pool::Worn, true, EquipSlot::OffHand) == Target::MissingHand);
}

POE_TEST("Gen1 currency keeps the slotless worn preference and selects worn armor for a slot")
{
    const UntrackedCraftingItems items{ .any = true, .plainStack = true, .bagExtra = true, .worn = true };
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Worn, true, std::nullopt) == Target::Worn);
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Worn, false, EquipSlot::OffHand) == Target::Worn);
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Bag, false, EquipSlot::Body) == Target::Worn);
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Worn, true, EquipSlot::Body) == Target::Worn);
}

POE_TEST("Gen1 currency rejects missing worn armor for a slot without falling back")
{
    const UntrackedCraftingItems items{ .any = true, .plainStack = true, .bagExtra = true };
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Worn, false, EquipSlot::Helmet) == Target::MissingSlot);
    POE_CHECK(SelectUntrackedCraftingTarget({}, Pool::Worn, false, EquipSlot::Helmet) == Target::MissingSlot);
}

POE_TEST("Gen1 currency keeps the slotless armor search order")
{
    UntrackedCraftingItems items{ .any = true, .plainStack = true, .bagExtra = true, .worn = true };
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Worn, false, std::nullopt) == Target::Worn);
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Bag, false, std::nullopt) == Target::PlainStack);
    items.worn = false;
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Worn, false, std::nullopt) == Target::PlainStack);
    items.plainStack = false;
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Worn, false, std::nullopt) == Target::BagExtra);
}

POE_TEST("Gen1 currency on an unnumbered item prefers a plain stack then a bag extra then a worn extra")
{
    UntrackedCraftingItems items{ .any = true, .plainStack = true, .bagExtra = true, .worn = true };
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Unnumbered, true, std::nullopt) == Target::PlainStack);
    items.plainStack = false;
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Unnumbered, true, std::nullopt) == Target::BagExtra);
    items.bagExtra = false;
    POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Unnumbered, true, std::nullopt) == Target::Worn);
    POE_CHECK(SelectUntrackedCraftingTarget({}, Pool::Unnumbered, true, std::nullopt) == Target::Missing);
}

POE_TEST("Gen1 bag currency never reaches the worn item")
{
    for (const bool weapon : { true, false }) {
        UntrackedCraftingItems items{ .any = true, .plainStack = true, .bagExtra = true, .worn = true, .mainHand = true };
        POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Bag, weapon, std::nullopt) == Target::PlainStack);
        items.plainStack = false;
        POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Bag, weapon, std::nullopt) == Target::BagExtra);
        items.bagExtra = false;
        POE_CHECK(SelectUntrackedCraftingTarget(items, Pool::Bag, weapon, std::nullopt) == Target::Missing);
    }
    POE_CHECK(SelectUntrackedCraftingTarget({}, Pool::Bag, true, std::nullopt) == Target::Missing);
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
