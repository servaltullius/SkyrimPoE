#pragma once

// 맞은 몸의 허리와 등을 꺾고 머리와 팔을 뒤따르게 한다. 엔진이 이번 화면의 동작을 뼈에 다 쓴 뒤, 그리기 직전에 뼈의 세계 자리만
// 돌리고, 그린 다음 되돌린다. 동작의 값과 맞았는지 재는 자리는 그대로이고, 발은 디딘 자리에 있다. 주 갱신 스레드에서만 쓴다.
// 손에 쥔 모형처럼 이번 화면의 뼈를 따라가야 하는 것도 같은 때에 놓는다(OnDraw).
namespace SkyrimPoE::Runtime::BodyBend
{
    // (x, y)는 세계에서 꺾이는 쪽이고 길이 1이 가장 큰 타격이다.
    struct Pose
    {
        float x{}, y{};        // 가슴
        float lagX{}, lagY{};  // 가슴을 뒤따르는 머리와 팔. 처음에는 가슴의 반대쪽이다
        float twist{};         // 어깨가 돌아가는 쪽. -1에서 1까지
    };

    bool Install();
    // 사람과 같은 등뼈를 가진 몸이고, 그리기 직전의 자리를 잡았다.
    [[nodiscard]] bool Fits(const RE::Actor& actor);
    void Set(const RE::ActorHandle& who, const Pose& pose);
    void Drop(const RE::ActorHandle& who);
    void Clear();
    // 동작을 다 쓴 뼈를 보고 할 일. 그리기 직전에 매 장 부른다. 시작할 때 맡는 쪽마다 한 번 더한다.
    void OnDraw(void (*work)());
    [[nodiscard]] std::uint32_t DrawnForTest();  // 꺾어서 그린 몸의 누계. 적 하나를 한 장 그릴 때마다 하나다
}
