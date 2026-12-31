#pragma once

#include "core/CameraStyle.h"

#include <optional>
#include <span>

// 내장 적출처럼 적에게서 적으로 순간이동하는 스킬이 이어지는 동안 카메라가 따라다니지 않고 싸움터를 비춘다(결정 581).
// 마지막 적을 베면 시간을 잠깐 늦추며 다가섰다가 돌아온다.
// SmoothCam과 True Directional Movement가 정한 마지막 카메라 위에서 움직이고, 끝나면 그 자리로 돌아간다.
// 설정의 "전투"에서 방식을 고르거나 끌 수 있다. 주 갱신에서만 부른다.
namespace SkyrimPoE::Runtime::CameraHold
{
    void Enable();  // 부르지 않으면 Keep이 아무 일도 하지 않는다

    // 스킬이 이어지는 갱신마다 부른다. 부르지 않으면 잠깐 머물렀다가 원래 카메라로 돌아간다.
    // radius는 다음 적을 찾는 범위다. 그만큼 화면에 들어오게 물러난다.
    void Keep(RE::PlayerCharacter& player, float radius, double dt);

    // 남은 적이 없게 만든 베기 바로 뒤에 부른다. 시간을 늦추며 캐릭터에게 다가선다. toward는 캐릭터가 보는 쪽이다.
    // fallen은 방금 벤 적과 그 앞에 벤 적의 자리다. 되도록 함께 화면에 담는다.
    // 영화처럼 보이는 방식이 아니거나 카메라를 세우지 않았으면 거짓이다. 플레이어가 움직이면 스스로 놓는다.
    bool Finish(RE::PlayerCharacter& player, const RE::NiPoint3& toward, std::span<const RE::NiPoint3> fallen);
    void FinalBeat();  // 검을 뿌리는 순간. 한 번 더 늦추고 잠깐 뒤에 돌아간다
    void Release();    // 다가선 장면을 그만둔다

    void Update(double dt, bool paused);  // 실제 시간. 창이 열려도 부른다
    void Reset();

    // 세워 둔 카메라가 보는 방위각. 세우지 않았으면 비어 있다.
    [[nodiscard]] std::optional<float> Heading();
    [[nodiscard]] bool Active();   // 세워 두었거나 돌아가는 중
    [[nodiscard]] bool Settled();  // 자리를 다 잡고 서 있다
    [[nodiscard]] float Distance();  // 지금 물러난 거리
    [[nodiscard]] bool Closing();  // 다가선 장면을 보이고 있다

    void SetStyleForTest(std::optional<Core::CameraStyle> style);  // 비어 있으면 설정을 따른다
}
