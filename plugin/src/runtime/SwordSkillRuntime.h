#pragma once

#include "core/NativeHitOrder.h"

#include <cstdint>
#include <memory>
#include <string>

namespace RE { class Actor; class HitData; class NiPoint3; }

namespace SkyrimPoE::Core
{
    class DataPack;
    class StatEngine;
    struct Config;
    struct StatSnapshot;
    struct SkillAilmentModifiers;
    struct SkillBuffs;
    struct TargetAilmentHitDamage;
    struct TargetCriticalBonus;
    struct DamagePacket;
    struct WarcryEmpowerment;
    struct WeaponClassification;
}

namespace SkyrimPoE::Runtime
{
    namespace PassiveRuntime { struct HitReport; }
    namespace NativeAttackRuntime { struct AttackLink; }

    namespace SwordSkillRuntime
    {
        void Initialize(const Core::DataPack* pack, Core::StatEngine* engine, const Core::Config* config);
        void Reset();
        void Tick(double dt);
        [[nodiscard]] double StormSeconds(std::uint64_t instance);
        [[nodiscard]] std::uint64_t LastStrikeForTest();

        // Graph events only latch the input. No equipment writes or resource costs until contact.
        void OnAttackStart(bool power, bool leftHand, bool enginePair, std::uint64_t generation,
            Core::WeaponClassification weapon, std::uint32_t weaponForm);
        void OnBlock(RE::Actor* attacker, const RE::HitData& hit, std::uint64_t generation);
        void OnKill(std::uint32_t actorId, std::uint64_t generation, RE::Actor* actor = nullptr);
        void OnLightningBeam(const RE::NiPoint3& from, const RE::NiPoint3& to);
        void OnShock(RE::Actor* target, const Core::StatSnapshot& stats, std::uint64_t generation);
        void ApplyAttackBuffs(Core::SkillBuffs& buffs);
        double BleedMultiplier(const Core::StatSnapshot& stats);
        void OnWeaponContact(RE::Actor* target, const RE::HitData& hit, const Core::StatSnapshot& stats,
            std::uint64_t generation, double attackDamage, double physicalBeforeMitigation,
            const Core::DamagePacket* types, bool critical, const NativeAttackRuntime::AttackLink& link,
            const Core::SkillAilmentModifiers& modifiers, const std::shared_ptr<const Core::StatSnapshot>& snapshot,
            const Core::TargetAilmentHitDamage* conditions, const Core::TargetCriticalBonus& criticalBonus);
        void OnHit(const PassiveRuntime::HitReport& hit);
        [[nodiscard]] bool BlocksFrenzy(std::uint64_t generation) noexcept;
        [[nodiscard]] bool AttachDisk(double radiusPoe, std::uint64_t generation);

        // Real player melee hit on the game thread. Returns a factor for the engine's first hit.
        [[nodiscard]] double OnMeleeHit(RE::Actor* target, const RE::HitData& hit, bool critical,
            Core::SkillAilmentModifiers& modifiers, NativeAttackRuntime::AttackLink& link,
            const Core::StatSnapshot& stats, std::uint64_t generation, const Core::WarcryEmpowerment& bonus);

        [[nodiscard]] std::string WhyNotReady(std::uint8_t slot, const Core::StatSnapshot& stats);
        [[nodiscard]] std::string Use(std::uint8_t slot, const Core::StatSnapshot& stats,
            const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir);
    }
}
