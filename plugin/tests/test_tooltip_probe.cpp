#include "test_harness.h"
#include "core/Config.h"
#include "core/TooltipProbeState.h"
#include "runtime/AutoTest.h"

#include <sstream>

using namespace SkyrimPoE::Core;

POE_TEST("Tooltip diagnostics are opt-in and invalid layers fall back to HUD")
{
    const auto defaults = LoadConfigFromString("[UI]\nAutoScale=true\n");
    POE_CHECK(!defaults.config.tooltipDiagnostics);
    POE_CHECK(defaults.config.tooltipDiagnosticsLayer == Config::TooltipLayer::Hud && defaults.warnings.empty());
    const auto popup = LoadConfigFromString("[Tooltip]\nDiagnostics=true\nDiagnosticsLayer=Popup\n");
    POE_CHECK(popup.config.tooltipDiagnostics && popup.config.tooltipDiagnosticsLayer == Config::TooltipLayer::Popup);
    POE_CHECK(popup.warnings.empty());
    const auto invalid = LoadConfigFromString("[Tooltip]\nDiagnosticsLayer=Popup\nDiagnosticsLayer=Panel\n");
    POE_CHECK(invalid.config.tooltipDiagnosticsLayer == Config::TooltipLayer::Hud && invalid.warnings.size() == 1);
}

POE_TEST("Tooltip pixel conversion and movement compare to the last published rectangle")
{
    using namespace TooltipProbe;
    const auto first = ToBackbuffer({ 4, 8, 40, 80 }, 2, 0.5);
    POE_CHECK(first && first->left == 8 && first->top == 4 && first->right == 80 && first->bottom == 40);
    POE_CHECK(!ToBackbuffer({ 4, 8, 40, 80 }, 0, 1));
    POE_CHECK(!Moved(first, PixelRect{ 9, 4, 80, 40 }));
    POE_CHECK(Moved(first, PixelRect{ 9.01, 4, 80, 40 }));
    POE_CHECK(Moved(first, std::nullopt));
}

POE_TEST("Tooltip measure requests bind to all four epochs")
{
    using TooltipProbe::RequestId;
    const RequestId active{ 1, 2, 3, 4 };
    const RequestId copies[]{ { 1, 2, 3, 4 }, { 0, 2, 3, 4 }, { 1, 1, 3, 4 }, { 1, 2, 2, 4 }, { 1, 2, 3, 3 } };
    POE_CHECK(active == copies[0]);
    for (int i = 1; i < 5; ++i) {
        POE_CHECK(active != copies[i]);
    }
}

POE_TEST("Tooltip probe marker requires explicit, different input and output saves")
{
    using SkyrimPoE::Runtime::AutoTestMarker::ParseMarker;
    std::istringstream valid("only=tooltipprobe\nsave=input\nout_save=output\nquit=true\n");
    const auto parsed = ParseMarker(valid);
    POE_CHECK(parsed && parsed->tooltipProbeOnly && parsed->UsesTestSession() && parsed->EffectiveOutSave() == "output");
    for (const char* fields : {
             "out_save=output\n", "save=input\n", "save=input\nout_save=INPUT\n",
             "save=input\nout_save=output\nonly=grid\n", "save=input\nout_save=output\nquit=false\n" }) {
        std::istringstream invalid(std::string("only=tooltipprobe\n") + fields);
        POE_CHECK(!ParseMarker(invalid));
    }
}
