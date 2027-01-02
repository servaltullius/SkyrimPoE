#pragma once

#include "core/CommandQueue.h"
#include "core/ComboKey.h"
#include "core/DataPack.h"

#include <optional>

// 포효 키 조합(결정 595)과 다음 공격 지정(결정 596). 조합을 정하지 않았거나 진짜 포효를 장착했으면 입력을 건드리지 않는다.
namespace SkyrimPoE::Runtime::SkillCombo
{
    void Install(Core::CommandQueue* queue, const Core::DataPack* pack);

    // 입력을 받는 스레드에서 사건마다 부른다. 참이면 게임과 다른 모드에 알리지 않는다.
    [[nodiscard]] bool Hide(const RE::InputEvent& event);
    // 조합에 배정한 칸이 있다. 있을 때만 입력 훅을 건다.
    [[nodiscard]] bool InUse();

    // 공격이 칸을 고를 때 쓰는 배정. 다음 공격을 지정했으면 그 칸이 앞선다. 어느 스레드에서 불러도 된다.
    [[nodiscard]] Core::InputAssignments Chosen(const Core::InputAssignments& assignments);
    // 지금의 근접 공격이나 다음 발사를 지정한 스킬이 맡았다. 은신하면 저격이 앞서는 규칙이 물러난다.
    [[nodiscard]] bool Claims(Core::SkillInputSlot input);
    // 이 입력의 다음 공격이 지정되어 있거나 지금 그 공격을 하고 있다. 강공격을 누르는 회오리바람이 새로 시작하지 않는다.
    [[nodiscard]] bool Reserves(Core::SkillInputSlot input);
    // 근접 공격을 시작했다.
    void OnAttack(Core::SkillInputSlot input);
    // 활을 쏜다. 이 발사에 쓸 배정을 정하면서 지정을 쓴다. 둘을 나누면 그사이에 새로 한 지정을 쓸 수 있다.
    struct Shot
    {
        Core::InputAssignments assignments;
        bool chosen{};
    };
    [[nodiscard]] Shot TakeShot(const Core::InputAssignments& assignments);

    void Update(double dt);
    void Reset();

    // 시험용. 사건 하나를 실제 입력과 같은 길로 넣고, 감췄는지를 돌려준다.
    bool FeedForTest(const RE::BSFixedString& name, bool pressed, float heldSec);
    struct Counts
    {
        std::uint32_t left{}, right{}, solo{}, chosen{}, used{};
        std::uint8_t shotSlot = Core::kUnassignedSkillSlot;  // 마지막 발사를 실제로 맡은 칸. 평범한 화살이나 볼트로 나갔으면 없다
    };
    [[nodiscard]] Counts CountsForTest();
    void NoteShotForTest(std::uint8_t slot);
}
