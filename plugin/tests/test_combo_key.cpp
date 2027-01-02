#include "test_harness.h"

#include "core/ComboKey.h"
#include "core/GemForms.h"
#include "core/InputAssignment.h"
#include "core/PowerSkills.h"
#include "core/SaveRecordFormat.h"

using namespace SkyrimPoE::Core;

POE_TEST("The shout key alone uses the equipped power when it is let go (decision 595)")
{
    ComboKey key;
    POE_CHECK(key.Shout(true, true, true).hide);
    POE_CHECK(key.Shout(true, false, false).hide);  // 누르고 있는 동안에도 감춘다
    const auto up = key.Shout(false, false, false);
    POE_CHECK(up.hide && up.solo);
}

POE_TEST("The shout key with an attack button uses that skill once and nothing else")
{
    for (const auto side : { ComboSide::Left, ComboSide::Right }) {
        ComboKey key;
        (void)key.Shout(true, true, true);
        const auto down = key.Attack(side, true, true, true);
        POE_CHECK(down.hide && down.fire == side);
        const auto held = key.Attack(side, true, false, true);
        POE_CHECK(held.hide && !held.fire);
        // 포효 키를 먼저 놓아도 감춘 공격 버튼은 뗄 때까지 감춘다. 그러지 않으면 강공격이 나간다.
        const auto up = key.Shout(false, false, false);
        POE_CHECK(up.hide && !up.solo);
        POE_CHECK(key.Attack(side, true, false, true).hide);
        POE_CHECK(key.Attack(side, false, false, true).hide);
        const auto next = key.Attack(side, true, true, true);
        POE_CHECK(!next.hide && !next.fire);
    }
}

POE_TEST("The combo leaves the game alone when it is not in use")
{
    ComboKey key;  // 진짜 포효를 장착했거나 조합을 정하지 않았다
    POE_CHECK(!key.Shout(true, true, false).hide);
    POE_CHECK(!key.Attack(ComboSide::Right, true, true, true).hide);
    const auto up = key.Shout(false, false, false);
    POE_CHECK(!up.hide && !up.solo);

    // 비운 쪽은 원래 공격이 나간다.
    (void)key.Shout(true, true, true);
    POE_CHECK(!key.Attack(ComboSide::Left, true, true, false).hide);
    // 먼저 누르고 있던 막기와 활 당기기는 이어진다.
    ComboKey drawing;
    (void)drawing.Attack(ComboSide::Right, true, true, true);
    (void)drawing.Shout(true, true, true);
    POE_CHECK(!drawing.Attack(ComboSide::Right, true, false, true).hide);
}

POE_TEST("A menu that opens while the shout key is down uses nothing until the key is pressed again")
{
    ComboKey key;
    (void)key.Shout(true, true, true);
    key.Cancel();
    // 메뉴를 닫은 뒤에 누른 공격은 원래 공격이다.
    const auto attack = key.Attack(ComboSide::Left, true, true, true);
    POE_CHECK(!attack.hide && !attack.fire);
    const auto up = key.Shout(false, false, false);
    POE_CHECK(up.hide && !up.solo);
    POE_CHECK(key.Shout(true, true, true).hide && key.Shout(false, false, false).solo);
}

POE_TEST("A button whose release was lost is not hidden for ever")
{
    ComboKey key;
    (void)key.Shout(true, true, true);
    POE_CHECK(key.Attack(ComboSide::Right, true, true, true).fire.has_value());
    (void)key.Shout(false, false, false);
    POE_CHECK(!key.Attack(ComboSide::Right, true, true, true).hide);
}

POE_TEST("The chosen skill takes one attack and its hits, and then the usual skill is back (decision 596)")
{
    using enum SkillInputSlot;
    auto usual = MakeEmptyInputAssignments();
    constexpr auto melee = static_cast<std::size_t>(PowerAttack);
    usual[melee] = 1;
    NextAttack next;
    POE_CHECK(next.Apply(usual) == usual);
    next.Choose({ PowerAttack, 4, 77 });
    // 아직 휘두르지 않았다. 지금 맞고 있는 앞의 공격은 제 스킬이 맡는다.
    POE_CHECK(next.Waits(PowerAttack) && !next.Claims(PowerAttack) && next.Apply(usual) == usual);
    POE_CHECK(!next.Start(NormalAttack, 1.0));  // 다른 공격은 쓰지 않는다
    POE_CHECK(next.Waits(PowerAttack));
    POE_CHECK(next.Start(PowerAttack, 2.0));
    POE_CHECK(!next.Waiting() && next.Claims(PowerAttack) && next.Apply(usual)[melee] == 4);
    // 이어 때리는 강공격은 3초를 넘기도 한다. 마지막 타격도 그 스킬이 맡는다.
    for (double now = 2.0; now < 6.0; now += 0.1) next.Expire(now, true);
    next.Expire(6.5, false);
    POE_CHECK(next.Apply(usual)[melee] == 4);
    // 휘두르는 동안 다음 것을 지정해도 이 공격은 바뀌지 않고, 다음 공격이 새 지정을 쓴다.
    next.Choose({ PowerAttack, 6, 88 });
    POE_CHECK(next.Apply(usual)[melee] == 4);
    auto again = next;
    POE_CHECK(again.Start(PowerAttack, 6.6) && again.Apply(usual)[melee] == 6);
    POE_CHECK(!again.Start(PowerAttack, 6.8) && again.Apply(usual) == usual);
    next.Forget();
    POE_CHECK(next.Apply(usual)[melee] == 4);
    next.Expire(7.1, false);
    POE_CHECK(next.Apply(usual) == usual);
}

POE_TEST("The chosen shot waits for the release and goes with that one arrow")
{
    using enum SkillInputSlot;
    const auto usual = MakeEmptyInputAssignments();
    NextAttack next;
    next.Choose({ BowRelease, 2, 5 });
    next.Expire(500.0, false);  // 쓰지 않았으면 시간이 지나도 남는다
    POE_CHECK(next.Claims(BowRelease) && next.Apply(usual)[static_cast<std::size_t>(BowRelease)] == 2);
    const auto shot = next.TakeShot();
    POE_CHECK(shot && shot->slot == 2 && !next.TakeShot() && next.Apply(usual) == usual);
    next.Choose({ BowRelease, 2, 5 });
    next.Keep([](const NextAttack::Pick& pick) { return pick.instance != 5; });  // 젬을 바꿨다
    POE_CHECK(!next.Waiting());
}

POE_TEST("Every skill of the shout key fits the combos, and a slot has one place only")
{
    std::size_t powers = 0;
    for (const auto& key : GemForms::kKnownContent) {
        if (PowerKindOf(key.contentId) == PowerKind::None) continue;
        ++powers;
        for (const auto input : kComboInputs) POE_CHECK(SaveRecord::CanAssignGemToInput(input, key.contentId));
        POE_CHECK(!AttackInputOf(key.contentId, nullptr));
    }
    POE_CHECK(powers >= 39);
    POE_CHECK(!SaveRecord::CanAssignGemToInput(SkillInputSlot::ComboLeft, "gem.Fireball"));
    POE_CHECK(!SaveRecord::CanAssignGemToInput(SkillInputSlot::ComboLeft, "gem.MoltenBlast"));  // 낼 방법이 아직 없다
    POE_CHECK(!SaveRecord::CanAssignGemToInput(SkillInputSlot::ComboLeft, "gem.HeraldOfAsh"));
    POE_CHECK(AttackInputOf("gem.LightningArrow", nullptr) == SkillInputSlot::BowRelease);

    std::array<SkillSlot, kSkillSlotCount> slots{};
    const auto put = [&](std::uint8_t slot, const char* id) {
        slots[slot].slotIndex = slot;
        slots[slot].occupied = true;
        slots[slot].gem.gemId = id;
    };
    put(0, "gem.IceShot");
    put(1, "gem.LightningArrow");
    auto inputs = MakeEmptyInputAssignments();
    const auto at = [&](SkillInputSlot input) { return inputs[static_cast<std::size_t>(input)]; };
    POE_CHECK(AssignInput(inputs, slots, SkillInputSlot::BowRelease, 0).ok);
    POE_CHECK(AssignInput(inputs, slots, SkillInputSlot::ComboLeft, 0).ok);
    POE_CHECK(at(SkillInputSlot::ComboLeft) == 0 && at(SkillInputSlot::BowRelease) == kUnassignedSkillSlot);
    POE_CHECK(AssignInput(inputs, slots, SkillInputSlot::ComboRight, 0).ok);
    POE_CHECK(at(SkillInputSlot::ComboRight) == 0 && at(SkillInputSlot::ComboLeft) == kUnassignedSkillSlot);
    POE_CHECK(AssignInput(inputs, slots, SkillInputSlot::BowRelease, 0).ok && at(SkillInputSlot::ComboRight) == kUnassignedSkillSlot);
}
