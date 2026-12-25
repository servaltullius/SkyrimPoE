#pragma once

#include "core/EnergyShield.h"
#include "runtime/CombatHooks.h"

namespace SkyrimPoE::Runtime::PassiveRuntime
{
    void InstallAttackListener();
    [[nodiscard]] bool ResolveDeflection(const Core::StatSnapshot& stats, bool natural, std::uint64_t generation);
    void RecordHit(bool critical, const Core::StatSnapshot* stats = nullptr,
        std::uint64_t generation = CombatHooks::CombatGeneration(), double openingLife = 0.0);
    void TryGrantOnslaught(const Core::StatSnapshot& stats, std::uint64_t generation = CombatHooks::CombatGeneration());
    void RecordSpell(std::string spell, std::uint64_t generation = CombatHooks::CombatGeneration());
    struct NearbySample { unsigned hostiles = 0; double microseconds = 0; };
    NearbySample LastNearbySample();
    Core::PassiveFlags TargetLife(RE::Actor* actor, bool checkOpening = false);
    [[nodiscard]] double OpeningBlowExtra(RE::Actor* actor, double extra);
    void Record(Core::PassiveCondition event, std::uint64_t generation = CombatHooks::CombatGeneration());
    void RecordPin(std::uint32_t actor, std::uint64_t generation);
    void RecordIncomingHit(RE::PlayerCharacter* player, const Core::StatSnapshot& stats, std::uint64_t generation);
    [[nodiscard]] bool PainAttunementActive(std::uint64_t generation);
    void RecordRageHit(const Core::StatSnapshot& stats, double gain, bool tookDamage = false, std::uint64_t generation = CombatHooks::CombatGeneration());
    // 강한 기절을 건 적중: 지속되는 충격(보조)과 트리로 인내 충전을 얻는다.
    void RecordHeavyStun(const Core::StatSnapshot& stats, const Core::HeavyStunCharges& support, bool rare, bool unique,
        std::uint64_t generation = CombatHooks::CombatGeneration());
    // 적을 새로 얼리거나 고정한 적중: 전투 격분이 켜져 있으면 격분 충전을 얻는다.
    void RecordImmobilise(const Core::StatSnapshot& stats, std::uint64_t generation = CombatHooks::CombatGeneration());
    // 권능의 대가: 권능 충전을 하나 소모하고 이번 주문의 피해 배율을 돌려준다(소모하지 않으면 1).
    enum class SpellSource { Native, Proxy };
    [[nodiscard]] bool ConsumeRainFrenzy(const Core::StatSnapshot& stats, std::uint64_t generation);
    // 원소 주입을 하나 소모했다. 소모하지 않고 남긴 주입도 소모한 것으로 친다.
    void RecordInfusionConsumed(const Core::StatSnapshot& stats, std::uint64_t generation);
    [[nodiscard]] double ConsumePowerForSpell(const Core::StatSnapshot& stats, SpellSource source);
    void ClearCombatResources(Core::StatEngine* engine = nullptr);
    // All pool amounts are in Skyrim health, after mitigation. Do not apply difficulty twice.
    [[nodiscard]] double OverflowLife(const Core::StatSnapshot& stats, RE::PlayerCharacter* player);
    void DiscardOverflow();
    [[nodiscard]] double GloryForSkill(std::uint64_t gemId);
    [[nodiscard]] double SpendOverflow(const Core::StatSnapshot& stats, RE::PlayerCharacter* player, double amount,
        std::uint64_t generation = CombatHooks::CombatGeneration());
    [[nodiscard]] double ResolveLifeLoss(const Core::StatSnapshot& stats, RE::PlayerCharacter* player,
        double raw, double difficulty, bool isHit, std::uint64_t generation);
    void TickDelayedLifeLoss(RE::PlayerCharacter* player, const Core::StatSnapshot& stats, double dt);
    void QueueInstantRecovery(double lifePoe, double manaPoe, std::uint64_t generation = CombatHooks::CombatGeneration());
    void RecordLifeLeech(const Core::StatSnapshot& stats, double amountPoe, std::uint64_t generation = CombatHooks::CombatGeneration());
    void RecordFlame(const Core::StatSnapshot& stats, double lifePct, double manaPct, std::uint64_t generation);
    void ClearFlames();
    // 스킬로 친 공격 적중 하나의 생명력·마나 흡수와 적중당 생명력(결정 413). 물리 피해만 흡수한다.
    void RecordAttackRecovery(const Core::StatSnapshot& stats, Core::AttackHand hand, double physicalPoe,
        std::uint64_t generation = CombatHooks::CombatGeneration());
    struct RecoupHit
    {
        double effectiveDamage{};
        double physicalFraction{};
        double elementalFraction{};
        double preventedPhysicalPoe{};
        bool deflected{};
    };
    void RecordRecoup(RE::PlayerCharacter* player, const Core::StatSnapshot& stats, const RecoupHit& hit, std::uint64_t generation = CombatHooks::CombatGeneration());
    void RecordBlock(RE::PlayerCharacter* player, const Core::StatSnapshot& stats, Core::EnergyShieldPool* es, RE::Actor* attacker, std::uint64_t generation = CombatHooks::CombatGeneration());
    void Reset(Core::EnergyShieldPool* es = nullptr);
    void Tick(RE::PlayerCharacter* player, const Core::StatSnapshot& snapshot, Core::StatEngine& engine,
        Core::EnergyShieldPool* es, Core::PlayerLifeConditions life, double dt);
    Core::PassiveObservations Target(RE::Actor* actor, Core::PassiveFlags life, bool needsTraits = true);
    double AllyArmour(RE::PlayerCharacter* player, RE::Actor* target, const Core::StatSnapshot& snapshot);
    double AllyDamageFactor(RE::PlayerCharacter* player, RE::Actor* actor, RE::Actor* target, const Core::StatSnapshot& snapshot);
}
