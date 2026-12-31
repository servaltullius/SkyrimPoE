#pragma once

#include "core/Types.h"

// 몸 전체에 입히는 빛(효과 셰이더). 허공에 띄우는 모델과 달리 캐릭터의 살과 갑옷에 그려진다.
// 냉기에 맞은 적의 서리, 동결된 적의 얼음, 감전과 점화는 기본 게임 주문의 것을 그대로 쓰고,
// 순간이동하는 몸의 번쩍임만 따로 만든다(결정 581).
namespace SkyrimPoE::Runtime::BodyLook
{
    enum class Look : std::uint8_t
    {
        Frost,      // 냉기에 맞았거나 냉각됨
        Frozen,     // 동결. 몸에 얼음이 자란다
        Shock,      // 번개에 맞았거나 감전됨
        Fire,       // 불에 맞았거나 점화됨
        BladeDash,  // 검을 들고 순간이동하는 몸
        BladeEnd,   // 연타를 마친 몸
        ShadeDash,  // 그림자로 순간이동하는 몸
        Count
    };

    // seconds 동안 입힌다. 이미 입고 있으면 남은 시간만 늘린다. 어느 스레드에서 불러도 된다. 입히는 일은 Update가 한다.
    void Wear(RE::TESObjectREFR* who, Look look, float seconds);
    // 타격 한 번. 물리와 카오스는 몸에 남는 빛이 없다.
    void Hit(RE::TESObjectREFR* who, Core::DamageType type);

    // 주 갱신 스레드에서만 부른다.
    void Update();
    void Reset();
}
