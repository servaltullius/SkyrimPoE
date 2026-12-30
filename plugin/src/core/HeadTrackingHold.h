#pragma once

#include <optional>
#include <utility>

namespace SkyrimPoE::Core
{
    // 다른 모드의 머리 추적을 잠시 멈추고 되돌리는 순서. Ops는 그 모드의 API와 플레이어의 동작 그래프를 잇는다.
    // 그 모드가 거절하면 머리도 그래프도 건드리지 않는다. 되돌릴 때는 직접 바꾼 값만 되돌린다.
    class HeadTrackingHold
    {
    public:
        // 추적을 멈춰도 고개는 동작 그래프의 이 비율만큼씩만 자세로 돌아간다. 원래 값(0.015)이면 돌기 시작하고 1~2초 동안 목이 꺾여 있어,
        // 회전 자세로 넘어가는 시간 안에 풀리게 올린다.
        static constexpr float kReleaseGain = 0.2f;

        template <class Ops>
        void Hold(Ops&& ops)
        {
            if (!ops.Request()) return;
            _granted = true;
            ops.StopHead();
            if (_ownGain) return;
            if (const std::optional<float> gain = ops.Gain(); gain && *gain < kReleaseGain) {
                _ownGain = gain;
                ops.SetGain(kReleaseGain);
            }
        }

        template <class Ops>
        void Release(Ops&& ops)
        {
            if (std::exchange(_granted, false)) ops.Release();
            if (const auto gain = std::exchange(_ownGain, std::nullopt)) ops.SetGain(*gain);
        }

    private:
        bool _granted = false;
        std::optional<float> _ownGain;  // 올리기 전의 값
    };
}
