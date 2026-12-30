#pragma once

// 내장 적출처럼 적에게서 적으로 순간이동하는 스킬이 이어지는 동안 카메라를 넓게 세워 둔다(결정 581).
// SmoothCam과 True Directional Movement가 정한 마지막 카메라 위에서 움직이고, 끝나면 그 자리로 돌아간다.
// 설정의 "전투"에서 끌 수 있다. 주 갱신에서만 부른다.
namespace SkyrimPoE::Runtime::CameraHold
{
    void Enable();  // 부르지 않으면 Keep이 아무 일도 하지 않는다

    // 스킬이 이어지는 갱신마다 부른다. 부르지 않으면 잠깐 머물렀다가 원래 카메라로 돌아간다.
    // radius는 다음 적을 찾는 범위다. 그만큼 화면에 들어오게 물러난다.
    void Keep(RE::PlayerCharacter& player, float radius, double dt);

    void Update(double dt);
    void Reset();

    [[nodiscard]] bool Active();   // 세워 두었거나 돌아가는 중
    [[nodiscard]] bool Settled();  // 자리를 다 잡고 서 있다
    [[nodiscard]] float Distance();  // 지금 물러난 거리
}
