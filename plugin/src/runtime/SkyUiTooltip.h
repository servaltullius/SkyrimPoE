#pragma once
#include "core/SkyUiTooltip.h"
#include "runtime/TooltipProbe.h"

namespace SkyrimPoE::Core
{
    class Gen1ItemPack;
    class DataPack;
    class StatEngine;
}
namespace SkyrimPoE::Runtime::SkyUiTooltip
{
    void Install(const Core::Config& config);
    void EnsureView();
    void OnDisplayResized() noexcept;
    void OnPageReply(const char* json);
    void Tick(RE::Main* main);
    void Suspend();
    void ResetWorld();
    void WorldReady() noexcept;
    bool MeasurementObserved();
    nlohmann::json Applied();
#ifdef POE_TOOLTIP_TEST_HOOKS
    struct TestRecovery
    {
        unsigned creationRetries{};
        unsigned helloWakes{};
        std::string_view disableReason;
    };
    std::string_view TestFailure();
    TestRecovery GetTestRecovery();
    bool PageReady();
#endif
    std::string_view GearKey() noexcept;
    bool Shown();
    void ObservePage();
    void HoldNextMeasurement();
    bool HasHeldMeasurement();
    void ReleaseMeasurement();
    unsigned Discarded();
    bool ViewAvailable();
    bool DisabledForWorld();

    void SetSources(const Core::Gen1ItemPack* items, const Core::DataPack* gems, Core::StatEngine* engine,
                    std::string_view gearKey);
    bool CanShow();
    Core::SkyTooltip::CardContent DescribeSelection(const TooltipProbe::Sample& sample);
    Core::SkyTooltip::Geometry Geometry(const TooltipProbe::Sample& sample);
    nlohmann::json PageLines(const Core::TooltipContent& lines);
}
