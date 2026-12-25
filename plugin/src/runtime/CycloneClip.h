#pragma once

#include <cstdint>

// 회오리바람의 자세 클립은 한 바퀴를 담는다. 몸은 CycloneRuntime이 돌리므로 클립도 그 각도에 맞춰 넘겨야
// 디딘 발이 바닥에 남는다. 클립을 제 속도로 두면 공격 속도가 달라질 때마다 발과 몸이 따로 논다(결정 541).
namespace SkyrimPoE::Runtime::CycloneClip
{
    void Install();

    // 몸이 `angle`(라디안)만큼 돌았다. 주 갱신에서만 부른다.
    void Follow(double angle) noexcept;
    // 회전이 끝났다. 남은 클립은 제 속도로 흐른다.
    void Release() noexcept;

    // 지금까지 각도에 맞춘 클립 갱신의 수
    [[nodiscard]] std::uint64_t Followed() noexcept;
}
