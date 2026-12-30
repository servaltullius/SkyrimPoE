#include "core/InputAssignment.h"

#include "core/DataPack.h"
#include "core/NativeBinding.h"
#include "core/SwordSkills.h"
#include "core/SaveRecordFormat.h"

namespace SkyrimPoE::Core
{
    namespace
    {
        bool MatchesInput(SkillInputSlot input, std::string_view gemId,
            const InputSlotPredicate& predicate, const DataPack* pack)
        {
            return predicate ? predicate(input, gemId) : SaveRecord::CanAssignGemToInput(input, gemId, pack);
        }
    }

    InputAssignmentResult AssignInput(InputAssignments& assignments,
        const std::array<SkillSlot, kSkillSlotCount>& slots, SkillInputSlot input, std::size_t slotIndex,
        const InputSlotPredicate& predicate, const DataPack* pack)
    {
        const auto inputIndex = static_cast<std::size_t>(input);
        if (inputIndex >= assignments.size()) {
            return { false, "범위 밖 입력 번호" };
        }
        if (slotIndex >= slots.size()) {
            return { false, "범위 밖 칸 번호" };
        }
        const auto& slot = slots[slotIndex];
        if (!slot.occupied) {
            return { false, "빈 칸" };
        }
        if (!MatchesInput(input, slot.gem.gemId, predicate, pack)) {
            return { false, "입력과 맞지 않는 실행 종류" };
        }
        assignments[inputIndex] = static_cast<std::uint8_t>(slotIndex);
        return { true, {} };
    }

    bool UnassignInput(InputAssignments& assignments, SkillInputSlot input) noexcept
    {
        const auto inputIndex = static_cast<std::size_t>(input);
        if (inputIndex >= assignments.size() || assignments[inputIndex] == kUnassignedSkillSlot) {
            return false;
        }
        assignments[inputIndex] = kUnassignedSkillSlot;
        return true;
    }

    ResolvedInput ResolveInput(const InputAssignments& assignments,
        const std::array<SkillSlot, kSkillSlotCount>& slots, SkillInputSlot input,
        WeaponClassification weapon, const InputReadinessCheck& readiness, const DataPack& pack,
        const InputSlotPredicate& predicate)
    {
        const auto inputIndex = static_cast<std::size_t>(input);
        if (inputIndex >= assignments.size()) {
            return {};
        }

        const auto canUseSlot = [&](std::size_t index) {
            return index < slots.size() && slots[index].occupied &&
                   MatchesInput(input, slots[index].gem.gemId, predicate, &pack);
        };
        auto slotIndex = assignments[inputIndex];
        auto source = InputSource::Assigned;
        if (slotIndex == kUnassignedSkillSlot) {
            source = InputSource::Default;
            for (std::size_t i = 0; i < slots.size(); ++i) {
                if (canUseSlot(i)) {
                    // A sword-only gem in an earlier automatic slot must not disable a later
                    // native melee binding when the player switches to a mace, axe or dagger.
                    if ((input == SkillInputSlot::NormalAttack || input == SkillInputSlot::PowerAttack) &&
                        (slots[i].gem.gemId == SwordSkills::kEngage || slots[i].gem.gemId == SwordSkills::kEviscerate) &&
                        weapon.kind != SkyrimWeaponKind::OneHandSword && weapon.kind != SkyrimWeaponKind::TwoHandSword) {
                        if (slotIndex == kUnassignedSkillSlot) slotIndex = static_cast<std::uint8_t>(i);
                        continue;
                    }
                    // Explicit assignments still report a mismatch. In automatic mode
                    // choose the compatible S7 gem when both weapons have a binding.
                    if (input == SkillInputSlot::BowRelease &&
                        (weapon.kind == SkyrimWeaponKind::Bow || weapon.kind == SkyrimWeaponKind::Crossbow) &&
                        pack.FiresBolts(slots[i].gem.gemId) != (weapon.kind == SkyrimWeaponKind::Crossbow))
                    {
                        if (slotIndex == kUnassignedSkillSlot) slotIndex = static_cast<std::uint8_t>(i);
                        continue;
                    }
                    slotIndex = static_cast<std::uint8_t>(i);
                    break;
                }
            }
            if (slotIndex == kUnassignedSkillSlot) {
                return {};
            }
        } else if (!canUseSlot(slotIndex)) {
            return {};
        }

        const auto& slot = slots[slotIndex];
        ResolvedInput out{ slotIndex, source, InputDisabledReason::None, slot.gem.gemId, slot.gem.instanceId };
        if (const auto attack = ParseAttackBindingId(slot.gem.gemId)) {
            const bool matchesWeapon = *attack == NativeAttackKind::BowShot ?
                weapon.kind == SkyrimWeaponKind::Bow : IsMeleeWeapon(weapon.kind);
            if (!matchesWeapon) {
                out.disabledReason = InputDisabledReason::WeaponMismatch;
                return out;
            }
        } else if (const auto* def = pack.FindGem(slot.gem.gemId, pack.Generation());
                   def && !MeetsWeaponRequirement(def->weaponTypes, PoeWeaponTypes(weapon.kind, weapon.isWarhammer))) {
            // Skyrim has no talisman. Restrict this input exception to Pounce, without
            // changing other skills that may allow a talisman among their weapon types.
            const bool pounce = slot.gem.gemId == "gem.Pounce" && pack.Generation() == 1 &&
                def->weaponTypes.size() == 1 && def->weaponTypes.contains("Talisman") &&
                (weapon.kind == SkyrimWeaponKind::HandToHand || IsMeleeWeapon(weapon.kind));
            if (!pounce) {
                out.disabledReason = InputDisabledReason::WeaponMismatch;
                return out;
            }
        }
        if (readiness) {
            switch (readiness(slot)) {
            case InputReadiness::Ready: break;
            case InputReadiness::NotReady: out.disabledReason = InputDisabledReason::NotReady; break;
            case InputReadiness::RequirementNotMet: out.disabledReason = InputDisabledReason::RequirementNotMet; break;
            }
        }
        return out;
    }

    std::uint64_t AttackLatch::Begin(
        SkillInputSlot input, const ResolvedInput& resolved, WeaponClassification weapon, double now)
    {
        ++attackId_;
        attack_.reset();
        if (resolved.slotIndex && resolved.disabledReason == InputDisabledReason::None) {
            attack_ = LatchedAttack{ input, *resolved.slotIndex, resolved.gemId, resolved.instanceId, weapon };
            expiresAt_ = now + timeoutSec_;
        }
        return attackId_;
    }

    std::optional<LatchedAttack> AttackLatch::Get(std::uint64_t attackId, double now) const
    {
        if (!attack_ || attackId != attackId_ || !(now < expiresAt_)) {
            return std::nullopt;
        }
        return attack_;
    }

    void AttackLatch::End(std::uint64_t attackId) noexcept
    {
        if (attackId == attackId_) {
            attack_.reset();
        }
    }
}
