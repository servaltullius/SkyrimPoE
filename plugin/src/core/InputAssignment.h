#pragma once

#include "core/SaveRecordState.h"
#include "core/WeaponClass.h"

#include <functional>
#include <optional>
#include <string_view>

namespace SkyrimPoE::Core
{
    class DataPack;

    using InputSlotPredicate = std::function<bool(SkillInputSlot, std::string_view)>;

    struct InputAssignmentResult
    {
        bool ok = false;
        std::string_view reason;
    };

    [[nodiscard]] InputAssignmentResult AssignInput(InputAssignments& assignments,
        const std::array<SkillSlot, kSkillSlotCount>& slots, SkillInputSlot input, std::size_t slotIndex,
        const InputSlotPredicate& predicate = {}, const DataPack* pack = nullptr);
    bool UnassignInput(InputAssignments& assignments, SkillInputSlot input) noexcept;
    // 공격이나 활의 젬을 내는 입력. 파워와 주문이면 값이 없다.
    [[nodiscard]] std::optional<SkillInputSlot> AttackInputOf(std::string_view gemId, const DataPack* pack) noexcept;

    enum class InputSource { Assigned, Default, None };
    enum class InputDisabledReason { None, WeaponMismatch, NotReady, RequirementNotMet };
    enum class InputReadiness { Ready, NotReady, RequirementNotMet };
    using InputReadinessCheck = std::function<InputReadiness(const SkillSlot&)>;

    struct ResolvedInput
    {
        std::optional<std::uint8_t> slotIndex;
        InputSource source = InputSource::None;
        InputDisabledReason disabledReason = InputDisabledReason::None;
        std::string gemId;
        std::uint64_t instanceId = 0;
    };

    [[nodiscard]] ResolvedInput ResolveInput(const InputAssignments& assignments,
        const std::array<SkillSlot, kSkillSlotCount>& slots, SkillInputSlot input,
        WeaponClassification weapon, const InputReadinessCheck& readiness, const DataPack& pack,
        const InputSlotPredicate& predicate = {});

    struct LatchedAttack
    {
        SkillInputSlot input;
        std::uint8_t slotIndex;
        std::string gemId;
        std::uint64_t instanceId;
        WeaponClassification weapon;
    };

    class AttackLatch
    {
    public:
        explicit AttackLatch(double timeoutSec = 3.0) noexcept : timeoutSec_(timeoutSec) {}

        // now는 공격 시작·조회에 같은 단조 시계의 초 단위를 넘긴다.
        std::uint64_t Begin(SkillInputSlot input, const ResolvedInput& resolved, WeaponClassification weapon, double now);
        [[nodiscard]] std::optional<LatchedAttack> Get(std::uint64_t attackId, double now) const;
        void End(std::uint64_t attackId) noexcept;

    private:
        double timeoutSec_;
        double expiresAt_ = 0.0;
        std::uint64_t attackId_ = 0;
        std::optional<LatchedAttack> attack_;
    };
}
