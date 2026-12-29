#pragma once

#include <cstdint>
#include <string>

namespace SkyrimPoE::Core { struct StatSnapshot; class StatEngine; }

namespace SkyrimPoE::Runtime::RunicWardRuntime
{
    void Initialize(Core::StatEngine* engine);
    void Reset();
    void Refresh();
    void Update(double seconds);
    void OnEnemy(RE::Actor* target, bool killed, std::uint64_t generation);
    [[nodiscard]] double Protect(const Core::StatSnapshot& stats, RE::PlayerCharacter* player,
        double raw, double difficulty, std::uint64_t generation, double deathLine = 0.0);
    [[nodiscard]] double DamageMorePct(std::uint64_t generation);
    [[nodiscard]] double Amount();
    struct Probe { bool passed{}; std::string detail; };
    [[nodiscard]] Probe ProbeForTest(bool drain);
}
