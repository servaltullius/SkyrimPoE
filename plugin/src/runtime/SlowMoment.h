#pragma once

// 게임 전체의 시간을 잠깐 늦춘다(결정 581). 시간 감속 포효나 다른 모드가 이미 시간을 바꿔 두었으면 손대지 않는다.
// Reset 말고는 주 갱신에서만 부른다.
namespace SkyrimPoE::Runtime::SlowMoment
{
    void Start(float scale, double seconds);  // seconds는 가장 느린 채로 머무는 실제 시간
    void Stop();                              // 바로 되돌리기 시작한다

    // 갱신마다 가장 먼저 부른다. 실제로 지난 시간을 받아 그동안 게임에서 흐른 시간을 돌려준다.
    [[nodiscard]] double Update(double dt, bool paused);

    void Reset();
}
