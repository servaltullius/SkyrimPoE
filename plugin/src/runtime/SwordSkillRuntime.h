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
        // 마지막 내장 적출 연타가 어떻게 끝났는지. 시연이 도중에 끊긴 연타를 잡는다.
        struct ChainEnd
        {
            unsigned strikes{}, left{};  // 벤 횟수와 남은 횟수
            unsigned retraced{};         // 지나온 자리로 되짚어 가서 벤 횟수
            unsigned stopped{};          // 적이 막아 피해가 없던 횟수
            unsigned steadied{};         // 막혀서 온 비틀거림을 넘긴 횟수
            float climbed{};             // 한 번에 가장 크게 오르내린 높이
            unsigned kills{};            // 쓰러뜨려 연타가 늘어난 적
            const char* thrown{};        // 거둔 검을 뿌린 때를 무엇으로 알았는지. 뿌리지 않았으면 null
            const char* why{ "새 공격이 시작됨" };  // 그 길로 끊기면 연타가 스스로 끝날 틈이 없다
        };
        [[nodiscard]] ChainEnd LastChainForTest();
        // 내장 적출의 연타가 막힌 바로 뒤라 비틀거리지 않는다. 막힌 베기의 피해는 엔진이 정한 대로 둔다(결정 66).
        [[nodiscard]] bool KeepsFooting();
        // 강공격이 처음 맞았을 때 연타가 시작됐는지, 아니면 그 까닭. 읽으면 비운다. 맞은 강공격이 없으면 null
        inline constexpr const char* kChainOpened = "시작됨";
        const char* TakeFirstBlowForTest();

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
