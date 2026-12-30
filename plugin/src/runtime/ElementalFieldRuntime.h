#pragma once

#include "core/ElementalFields.h"

namespace SkyrimPoE::Core { class StatEngine; struct StatSnapshot; struct TriggeredSpellCast; }
namespace SkyrimPoE::Runtime { struct FieldScene; }

namespace SkyrimPoE::Runtime::ElementalFieldRuntime
{
    void Initialize(Core::StatEngine* engine, const Core::DataPack* pack, const Core::Config* config);
    void Reset();
    void Tick(double dt);

    [[nodiscard]] bool CanHandCast(const Core::StatSnapshot& stats, std::uint8_t slotIndex, const Core::SkillSlot& saved,
        const RE::NiPoint3& origin, const RE::NiPoint3& dir);
    using Detonate = bool (*)(const Core::TriggeredSpellCast&, const RE::NiPoint3&, const FieldScene&, Core::StormTargetWindow*);
    [[nodiscard]] bool Cast(const Core::TriggeredSpellCast& live, const RE::NiPoint3& center, Detonate detonate,
        const RE::NiPoint3& origin, const RE::NiPoint3& dir);
    void OnSpellCast(const Core::TriggeredSpellCast& live, const RE::NiPoint3& origin, const RE::NiPoint3& center);
    void ApplyCurse(const FieldScene& scene, RE::Actor* actor, const Core::ElementalField& curse);
    void RefreshCurseAura(const FieldScene& scene, const RE::NiPoint3& at, const Core::ElementalField* curse);

    void ApplyResistance(RE::FormID actorId, Core::MonsterHitResistance& resistance, std::uint64_t generation,
        RE::Actor* actor = nullptr);
    void OnDeath(RE::Actor* actor, std::uint64_t generation);
}
