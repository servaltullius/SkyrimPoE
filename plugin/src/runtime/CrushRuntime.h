#pragma once

#include <cstdint>
#include <string>

namespace RE { class Actor; class HitData; class NiPoint3; }
namespace SkyrimPoE::Core
{
    class DataPack;
    class StatEngine;
    class SkillSystem;
    struct Config;
    struct StatSnapshot;
}

namespace SkyrimPoE::Runtime::CrushRuntime
{
    void Initialize(const Core::DataPack* pack, Core::StatEngine* engine, const Core::Config* config,
        Core::SkillSystem* skills);
    void Reset();
    void Tick(double dt);
    [[nodiscard]] std::string WhyNotReady(std::uint8_t slot, const Core::StatSnapshot& stats);
    [[nodiscard]] std::string Use(std::uint8_t slot, const Core::StatSnapshot& stats,
        const RE::NiPoint3& origin, const RE::NiPoint3& direction);

    // The alternative use is a recall only while the same hammer is lodged.
    [[nodiscard]] bool CanRecall(std::uint64_t instance);
    [[nodiscard]] bool ActiveBlock(std::uint64_t generation);
    void OnBlock(RE::Actor* attacker, const RE::HitData& hit, std::uint64_t generation);
    void OnWarcry(double radiusSkyrim);
    void OnSlam(RE::Actor* target, double radiusSkyrim);
    [[nodiscard]] unsigned WaveStepsForTest();     // 마지막 산산조각이나 지면 분쇄의 물결이 나아간 칸
    [[nodiscard]] unsigned ShieldPulsesForTest();  // 지금까지 공명하는 방패가 울린 횟수
}
