#pragma once

#include "runtime/SwordSkillRuntime.h"

#include <RE/N/NiPoint3.h>
#include <optional>

namespace SkyrimPoE::Core::SwordSkills { struct EchoBasis; }

namespace SkyrimPoE::Runtime::SwordSkillRuntime::Actions
{
    void Initialize(const Core::DataPack* pack, Core::StatEngine* engine, const Core::Config* config);
    void Reset() noexcept;
    void Tick(double dt);
    void Death(RE::Actor* actor, std::uint64_t generation);
    void BeginSwing(bool left, bool power, bool enginePair) noexcept;
    [[nodiscard]] Core::NativeHitOrder HitOrder(bool left, bool power, bool armed, const Core::StatSnapshot& stats);
    [[nodiscard]] bool PendingPairedEngage(std::uint64_t generation);
    // Single use for both blades. Returns the ancestral decision for the direct hit and its derived damage.
    [[nodiscard]] bool Strike(std::uint8_t slot, bool left, bool power, std::uint64_t revision, std::uint32_t target,
        std::uint64_t generation, const Core::WarcryEmpowerment& bonus, bool parried);
    void DerivedContact(RE::Actor* target, std::uint64_t generation, double damage,
        const Core::DamagePacket& types, bool critical, bool melee, std::uint64_t revision,
        const Core::SkillAilmentModifiers* modifiers = nullptr,
        std::shared_ptr<const Core::SwordSkills::EchoBasis> basis = {});
    std::string WhyNotReady(std::uint8_t slot, const Core::StatSnapshot& stats);
    std::string Use(std::uint8_t slot, const Core::StatSnapshot& stats, const RE::NiPoint3& origin, const RE::NiPoint3& dir);

    // Shared with the native sword path. The world and equipment are only read on the game thread.
    bool Guarded(std::uint32_t target, std::uint64_t generation, bool consume, bool left = false);
    bool MayMove(bool allowBlock);
    std::optional<RE::NiPoint3> Route(RE::NiPoint3 from, RE::NiPoint3 direction, float travel);
    // The farthest open spot on the way, down to 40% of travel. Empty when every try is blocked.
    std::optional<RE::NiPoint3> Reach(RE::NiPoint3 from, RE::NiPoint3 direction, float travel);
    void InterruptSequence(std::uint64_t generation);
}
