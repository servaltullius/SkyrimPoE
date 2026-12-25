#pragma once

// 플레이어의 얼굴을 자세대로 두어야 하는 동안 True Directional Movement의 머리 추적을 멈춘다. 그 모드가 없으면 아무 일도 하지 않는다.
// 바닐라는 플레이어의 머리를 돌리지 않는다. 주 갱신에서만 부른다.
namespace SkyrimPoE::Runtime::HeadTracking
{
    void Suppress(RE::PlayerCharacter* player, bool suppress);
}
