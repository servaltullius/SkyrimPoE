#pragma once

#include <cstdint>

namespace RE { class Actor; }
namespace SkyrimPoE::Core
{
    class StatEngine;
    class DataPack;
    struct Config;
    struct StatSnapshot;
}

namespace SkyrimPoE::Runtime
{
    class SandDiskRuntime
    {
    public:
        static void Initialize(Core::StatEngine* engine, const Core::DataPack* pack, const Core::Config* config);
        static void OnHeavyStun(RE::Actor* target, const Core::StatSnapshot& snapshot, std::uint64_t generation);
        static void Update(double deltaSeconds);
        static void Reset();
        struct Probe
        {
            std::uint32_t target{}, created{}, hits{}, remaining{};
            double dealt{};
        };
        static void ObserveForTest(std::uint32_t target);
        [[nodiscard]] static Probe ReadForTest();
    };
}
