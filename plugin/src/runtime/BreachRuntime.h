#pragma once

#include <string>

namespace SkyrimPoE::Core { class StatEngine; }
namespace SkyrimPoE::Runtime::BreachRuntime
{
    void Initialize(Core::StatEngine* engine);
    void Reset();
    void Refresh();
    void Update(double seconds);
    [[nodiscard]] bool ProbeForTest(std::string& detail);
}
