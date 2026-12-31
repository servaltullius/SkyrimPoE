#pragma once

#include "runtime/TotemWorld.h"

#include <cstdint>
#include <optional>

// 소환수의 몸. 규칙(RetinueRuntime)이 정한 자리에 실제 해골과 늑대를 세우고 움직임만 입힌다.
// 피해와 생명력은 규칙이 다룬다. 엔진의 인공지능은 꺼 두고, 몸이 내는 엔진 피해는 CombatHooks가 지운다.
// 주 갱신 스레드에서만 부른다.
namespace SkyrimPoE::Runtime::CompanionActors
{
    using Shape = TotemWorld::Shape;

    struct Stance
    {
        Shape shape{};
        RE::NiPoint3 at{};
        RE::NiPoint3 facing{};  // 수평 성분만 쓴다. 길이가 없으면 돌리지 않는다
        bool fallen{};          // 쓰러져 뼈만 남았다. 다시 거짓이 되면 새 몸이 일어선다
    };

    // 갱신마다 부르는 동안만 서 있고, 부르기를 멈추면 치운다. 몸을 세우지 못했으면 거짓이니 부른 쪽이 모형을 대신 그린다.
    [[nodiscard]] bool Hold(std::uint64_t id, const Stance& stance);
    // releaseIn초 뒤에 손을 뻗어 주문을 놓는다.
    void Cast(std::uint64_t id, double releaseIn);
    void Bite(std::uint64_t id);
    // 다음에 받는 자리까지 seconds초 동안 포물선으로 뛴다.
    void Leap(std::uint64_t id, double seconds);
    // 주문이 나가는 손의 자리. 몸이 아직 보이지 않으면 비어 있다.
    [[nodiscard]] std::optional<RE::NiPoint3> Hand(std::uint64_t id);

    void Update(double seconds, bool paused);
    void Reset();
}
