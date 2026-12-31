#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Runtime::TotemWorld
{
    inline constexpr RE::FormID kPower = 0x951;
    inline constexpr RE::FormID kBase = 0x952;
    inline constexpr std::string_view kPowerEditor = "SPOE_TotemPlacement";
    inline constexpr std::string_view kBaseEditor = "SPOE_TotemTurret";

    // The turret, and the bodies CompanionActors stands up for summoned minions.
    enum class Shape : std::uint8_t { Turret, StormMage, Wolf };
    struct Body
    {
        RE::FormID form;
        std::string_view editor;
        RE::FormID race;
    };
    inline constexpr std::array<Body, 3> kBodies{ {
        { kBase, kBaseEditor, 0x131F3 }, { 0x9A4, "SPOE_StormMage", 0xB7998 }, { 0x9A5, "SPOE_PounceWolf", 0x1320A } } };

    // Only 1.0-dev binds these forms at DataLoaded. Even the damage hook uses this exact base.
    void BindForms(RE::TESDataHandler* data);
    [[nodiscard]] RE::SpellItem* Power() noexcept;
    [[nodiscard]] RE::TESNPC* Base(Shape shape = Shape::Turret) noexcept;
    // Any body this plugin placed. Rewards, ailments and enemy scans leave them all alone.
    [[nodiscard]] bool IsTotem(const RE::Actor* actor) noexcept;
    // Only a summoned minion's body. It acts, but the retinue deals and takes the damage.
    [[nodiscard]] bool IsCompanion(const RE::Actor* actor) noexcept;

    // World operations are game-thread only. Rebind accepts an already resolved ID, including
    // a disabled/dead turret that still needs retiring. Maintain checks whether it can be active.
    [[nodiscard]] RE::NiPointer<RE::Actor> Spawn(RE::PlayerCharacter* owner, RE::NiPoint3 position, Shape shape = Shape::Turret);
    [[nodiscard]] RE::NiPointer<RE::Actor> Rebind(RE::FormID id, Shape shape = Shape::Turret);
    [[nodiscard]] bool Maintain(RE::Actor* actor, RE::NiPoint3 position);
    void Retire(RE::Actor* actor);
    // Queue only: safe to call under the runtime ledger lock. Accepts IDs resolved for
    // this world, never raw co-save IDs. Only Tick may disable/delete a queued actor.
    void RetireById(RE::FormID id);
    void Tick(double seconds);

    // Drop old handles before loading. Co-saves carry IDs only, never timers or engine handles.
    void Reset();
    [[nodiscard]] std::size_t PendingCount();
    // Companions still standing count as pending in a save. Nothing resumes them after a load.
    [[nodiscard]] std::vector<RE::FormID> Pending();
    void RestorePending(RE::FormID id);
}
