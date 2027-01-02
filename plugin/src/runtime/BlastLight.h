#pragma once

// 폭발이 주변의 벽과 바닥을 잠깐 비추는 실제 조명. 게임의 조명 목록에 직접 넣고 식으면 뺀다.
// 참조를 놓지 않으므로 세이브에 남지 않는다.
namespace SkyrimPoE::Runtime::BlastLight
{
    // at에서 reach까지 비춘다. 바로 옆에서 아직 타고 있는 빛은 새로 켜지 않고 되살린다. 게임 스레드에서 부른다.
    void Flash(const RE::NiPoint3& at, float reach);
    void Update(float dt);
    void Reset();      // 바로 모두 끈다. 게임 스레드에서 부른다
    void ResetSoon();  // 세이브를 불러온다. 다음 갱신이나 다음 폭발 전에 끈다. 어느 스레드에서 불러도 된다
}
