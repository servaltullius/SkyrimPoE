#pragma once

#include <cstdint>

namespace RE { class Actor; class NiPoint3; }
namespace SkyrimPoE::Core { class StatEngine; class DataPack; struct Config; }

namespace SkyrimPoE::Runtime
{
    class BladePillarRuntime
    {
    public:
        static void Initialize(Core::StatEngine* engine, const Core::DataPack* pack, const Core::Config* config);
        static void Reset();
        static void OnSlam(RE::Actor* target, double radiusSkyrim);
        static void OnLightningBeam(const RE::NiPoint3& from, const RE::NiPoint3& to);
        static void Update(double deltaSeconds);

        struct Probe
        {
            std::uint32_t target{}, created{}, charged{}, eruptions{}, zaps{}, remaining{};
            double damage{};
        };
        static void ObserveForTest(std::uint32_t target);
        [[nodiscard]] static Probe ReadForTest();
    };
}
