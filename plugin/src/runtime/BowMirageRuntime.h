#pragma once

#include "runtime/FieldScene.h"
#include "core/Config.h"
#include "core/BowExpansion.h"

namespace SkyrimPoE::Runtime::BowMirageRuntime
{
    void Initialize(const Core::DataPack* pack, const Core::Config* config);
    void Reset();
    [[nodiscard]] Core::MirageTrigger Status(std::uint64_t instance);
    void Tick(double seconds, const std::shared_ptr<const Core::StatSnapshot>& stats, std::uint64_t epoch, const FieldScene& scene);
}
