#pragma once

#include "core/FieldSpells.h"
#include "runtime/ElementalFieldRuntime.h"

namespace SkyrimPoE::Core { class SkillSystem; }

namespace SkyrimPoE::Runtime::FieldSpellRuntime
{
    void Initialize(Core::StatEngine* engine, const Core::DataPack* pack, const Core::Config* config);
    void BindCosts(Core::SkillSystem* skills);
    void Reset();
    void Tick(double dt);
    bool Ready(const Core::StatSnapshot& stats, const Core::ComputedSkillStats& slot, const Core::GemInstance& gem,
        const RE::NiPoint3& origin, const RE::NiPoint3& dir);
    bool Cast(const Core::TriggeredSpellCast& cast, const RE::NiPoint3& at, ElementalFieldRuntime::Detonate explode,
        const RE::NiPoint3& origin, const RE::NiPoint3& dir);
    void Empower(Core::TriggeredSpellCast& cast, const Core::ComputedSkillStats& slot);
    [[nodiscard]] Core::NativeFieldCast CaptureNative(std::uint64_t generation, std::uint64_t binding,
        double mana, bool lightning);
    [[nodiscard]] Core::NativeTempest CommitNative(Core::NativeFieldCast& cast, std::uint64_t binding, const RE::NiPoint3& origin);
    [[nodiscard]] bool ValidNative(const Core::NativeTempest& bonus, std::uint64_t binding);
    void ContactArea(const Core::TriggeredSpellCast& cast, const RE::NiPoint3& at, double radius, double damage);
    bool HasWalls();
    [[nodiscard]] bool PlacedForTest(std::uint64_t instance);
    [[nodiscard]] bool DamagedForTest(std::uint64_t instance);
    // 비에 젖어 더 자란 얽어매기가 지금 있는가
    [[nodiscard]] bool OvergrownForTest();
    void ProjectilePath(std::uint64_t shot, const RE::NiPoint3& from, const RE::NiPoint3& to, double damage);
    void Defence(RE::FormID id, Core::MonsterHitResistance& resistance, std::uint64_t generation, RE::Actor* actor);
    void ObservedHit(RE::Actor* actor, double skyrimDamage, std::uint64_t generation);
    // 방금 센 타격이 통째로 막혔을 때 같은 갱신 안에서 되돌린다.
    void ReturnedHit(RE::Actor* actor, double skyrimDamage, std::uint64_t generation);
    void Died(RE::Actor* actor, std::uint64_t generation, const std::optional<Core::ElementalField>& curse);
    void FromMinion(RE::Actor* attacker, RE::Actor* target, std::uint64_t generation);
    void FromCorpse(const RE::ActorHandle& corpse, RE::Actor* target, std::uint64_t generation);
    void Drench(RE::Actor* actor, double& freezeMore, double& shockMore);
    double SlowRatio(RE::FormID id);
    double WitherDamageReduction(RE::FormID id);
}
