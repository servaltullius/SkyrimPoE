#pragma once

#include <cstdint>
#include <string>

namespace RE { class Actor; class NiPoint3; }
namespace SkyrimPoE::Core
{
    class DataPack;
    class StatEngine;
    class SkillSystem;
    struct Config;
    struct StatSnapshot;
}

namespace SkyrimPoE::Runtime::RetinueRuntime
{
    void Initialize(const Core::DataPack*, Core::StatEngine*, const Core::Config*, Core::SkillSystem*);
    void Reset();
    void Tick(double dt);
    [[nodiscard]] std::string WhyNotReady(std::uint8_t slot, const Core::StatSnapshot& stats);
    [[nodiscard]] std::string Use(std::uint8_t slot, const Core::StatSnapshot& stats,
        const RE::NiPoint3& origin, const RE::NiPoint3& dir);
    void OnDeath(RE::Actor* actor, std::uint64_t generation);
    [[nodiscard]] bool Intercept(RE::Actor* attacker, double incoming, std::uint64_t generation);
    [[nodiscard]] bool IsDealingDamage() noexcept;
    void ClearPredatorMark(std::uint32_t actor, std::uint64_t generation);
    [[nodiscard]] bool HasPredatorMark(std::uint32_t actor = 0) noexcept;
    [[nodiscard]] double MarkedTakenPct(std::uint32_t actor) noexcept;
    [[nodiscard]] unsigned NearbyMinions() noexcept;

    // Main-thread showcase only. Only an ordinary death leaves a storm target.
    struct TrialView
    {
        unsigned mages{}, corpses{}, swarms{}, spikes{}, storms{}, attackingMages{}, attackingSwarms{};
        bool separated{};
    };
    [[nodiscard]] TrialView ViewForTest();
    [[nodiscard]] bool HitMageForTest(std::uint64_t instance, RE::Actor* attacker);
}
