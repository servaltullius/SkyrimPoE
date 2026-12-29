#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Runtime::TotemWorld
{
    inline constexpr RE::FormID kPower = 0x951;
    inline constexpr RE::FormID kBase = 0x952;
    inline constexpr std::string_view kPowerEditor = "SPOE_TotemPlacement";
    inline constexpr std::string_view kBaseEditor = "SPOE_TotemTurret";

    // Only 1.0-dev binds these forms at DataLoaded. Even the damage hook uses this exact base.
    void BindForms(RE::TESDataHandler* data);
    [[nodiscard]] RE::SpellItem* Power() noexcept;
    [[nodiscard]] RE::TESNPC* Base() noexcept;
    [[nodiscard]] bool IsTotem(const RE::Actor* actor) noexcept;

    // World operations are game-thread only. Rebind accepts an already resolved ID, including
    // a disabled/dead turret that still needs retiring. Maintain checks whether it can be active.
    [[nodiscard]] RE::NiPointer<RE::Actor> Spawn(RE::PlayerCharacter* owner, RE::NiPoint3 position);
    [[nodiscard]] RE::NiPointer<RE::Actor> Rebind(RE::FormID id);
    [[nodiscard]] bool Maintain(RE::Actor* actor, RE::NiPoint3 position);
    void Retire(RE::Actor* actor);
    // Queue only: safe to call under the runtime ledger lock. Accepts IDs resolved for
    // this world, never raw co-save IDs. Only Tick may disable/delete a queued actor.
    void RetireById(RE::FormID id);
    void Tick(double seconds);

    // Drop old handles before loading. Co-saves carry IDs only, never timers or engine handles.
    void Reset();
    [[nodiscard]] std::size_t PendingCount();
    [[nodiscard]] std::vector<RE::FormID> Pending();
    void RestorePending(RE::FormID id);
}
