#pragma once

// 손 주문을 쏠 때마다 팔을 내질러 던지게 한다. 대리 주문은 엔진의 집중형이라 그대로 두면 손을 허리에 둔 채 서 있다.
// 엔진의 시전 동작(손 들기, 당기기, 내지르기)을 쏘는 간격에 맞춰 부른다. 쏘는 때와 피해는 바꾸지 않는다. 주 갱신 스레드에서만 쓴다.
namespace SkyrimPoE::Runtime::HandThrow
{
    // Both는 두 손을 모아 쓰는 시전이다. 바닐라의 두 손 동작을 부른다.
    enum class Hand : std::uint8_t { Right, Left, Both };

    // 쏠 수 있는 주문을 누르고 있거나 준비하는 손마다 매 갱신에 부른다. 언제 무엇을 보낼지는 Core::ThrowArm이 정한다.
    void Follow(RE::Actor& player, Hand hand, double now, double next, std::uint32_t serial, bool winding);
    // 쏘지 않을 시전이다.
    void Drop(Hand hand) noexcept;
    // 준비하는 동안 버튼을 놓았다. 시전은 이어지므로 팔을 다시 든다.
    void LetGo(Hand hand) noexcept;
    // 몸이 던지는 손의 동작을 따르게 한다. 위의 것을 모두 부른 뒤 매 갱신에 부른다. 엔진이 제 주문을 시전하는 손은 함께 친다.
    void Pose(RE::Actor& player, double now, bool engineRight, bool engineLeft);
    // 던지는 것을 그만둔다. 몸을 엔진에 돌려준다.
    void Unpose(RE::Actor& player);
    void Clear() noexcept;
}
