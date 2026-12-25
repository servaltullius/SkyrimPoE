#pragma once

#include <algorithm>

namespace SkyrimPoE::Core
{
    // storm_charge.nif가 시작해 번개가 떨어질 때까지의 시간. 모델과 같아야 한다(tools/vfx/build_vfx_nifs.py --check).
    inline constexpr double kStormChargeSec = 0.95;
    // storm_charge 소리가 시작해 번개가 떨어질 때까지의 시간. 소리는 이때 가장 크고 0.05초 안에 닫힌다.
    inline constexpr double kStormChargeSoundSec = 1.30;

    // 박힌 폭풍 소환사 화살이 번개를 부르는 연출의 한 순간. 지속시간 능력치로 기다리는 시간이 바뀌어도
    // 끝이 번개와 맞도록 남은 시간으로 정한다.
    struct StormCharge
    {
        double waitSec{};       // 박힌 때부터 번개까지
        double remainingSec{};  // 지금부터 번개까지

        [[nodiscard]] constexpr bool Swelling() const noexcept { return remainingSec <= kStormChargeSec; }
        [[nodiscard]] constexpr bool Audible() const noexcept { return remainingSec <= kStormChargeSoundSec; }
        // 기다리는 동안 도는 잔번개의 배율
        [[nodiscard]] constexpr float SparkScale() const noexcept
        {
            const double done = waitSec > 0.0 ? 1.0 - remainingSec / waitSec : 1.0;
            return static_cast<float>(0.7 + 0.3 * std::clamp(done, 0.0, 1.0));
        }
    };
}
