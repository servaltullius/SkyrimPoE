#pragma once

#include "core/Totems.h"
#include "core/StatEngine.h"

#include <cstdint>

namespace SkyrimPoE::Core { struct TotemWorldSave; }

namespace SkyrimPoE::Runtime::TotemRuntime
{
    // World objects and spell inventory are changed only from the main update.
    void Tick(RE::PlayerCharacter* player, Core::StatEngine& engine, double seconds, bool paused);
    [[nodiscard]] bool IsTotem(RE::Actor* actor) noexcept;
    [[nodiscard]] bool IsDealingDamage() noexcept;
    [[nodiscard]] std::uint8_t Selection() noexcept;
    [[nodiscard]] bool SetSelection(std::uint8_t value);
    [[nodiscard]] bool Available(const Core::StatSnapshot& stats) noexcept;
    [[nodiscard]] bool CanPlace() noexcept;
    void BeginPlacement(const RE::NiPoint3& origin, const RE::NiPoint3& direction);
    void OnDirectShot(std::uint64_t shotId, const RE::NiPoint3& origin, const RE::NiPoint3& direction) noexcept;
    void Hit(RE::Actor* target, double damage, Core::DamageType type, std::uint64_t generation);
    [[nodiscard]] double Redirect(RE::PlayerCharacter* player, const Core::StatSnapshot& stats,
        double raw, double difficulty, std::uint64_t generation);
    [[nodiscard]] Core::TotemWorldSave Save();
    void StageLoad(Core::TotemWorldSave data);
    void Reset();
    void RemoveAll(RE::PlayerCharacter* player);
}
