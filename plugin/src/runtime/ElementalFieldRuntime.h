#pragma once

#include "core/ElementalFields.h"

namespace SkyrimPoE::Core { class StatEngine; struct StatSnapshot; struct TriggeredSpellCast; }
namespace SkyrimPoE::Runtime { struct FieldScene; }

namespace SkyrimPoE::Runtime::ElementalFieldRuntime
{
    void Initialize(Core::StatEngine* engine, const Core::DataPack* pack, const Core::Config* config);
    void Reset();
    void Tick(double dt);

    [[nodiscard]] bool CanHandCast(const Core::StatSnapshot& stats, std::uint8_t slotIndex, const Core::SkillSlot& saved);
    using Detonate = bool (*)(const Core::TriggeredSpellCast&, const RE::NiPoint3&, const FieldScene&);
    [[nodiscard]] bool Cast(const Core::TriggeredSpellCast& live, const RE::NiPoint3& center, Detonate detonate);

    void ApplyResistance(RE::FormID actorId, Core::MonsterHitResistance& resistance, std::uint64_t generation,
        RE::Actor* actor = nullptr);
    void OnDeath(RE::Actor* actor, std::uint64_t generation);
}
