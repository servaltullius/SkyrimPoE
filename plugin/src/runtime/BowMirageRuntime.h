#pragma once

#include "runtime/FieldScene.h"
#include "core/Config.h"
#include "core/BowExpansion.h"

namespace SkyrimPoE::Runtime::BowMirageRuntime
{
    void Initialize(const Core::DataPack* pack, const Core::Config* config);
    void Reset();
    [[nodiscard]] Core::MirageTrigger Status(std::uint64_t instance);
    // 시험 세션 전용. 흉내 낸 키로는 엔진이 질주를 시작하지 않아, 질주하는 것으로 여기게 한다.
    void SetSprintForTest(bool sprinting) noexcept;
    void Tick(double seconds, const std::shared_ptr<const Core::StatSnapshot>& stats, std::uint64_t epoch, const FieldScene& scene);
}
