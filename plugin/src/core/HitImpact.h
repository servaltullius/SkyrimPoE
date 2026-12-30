#pragma once

// 결정 581: 스킬에 맞은 순간의 모습에서 엔진과 무관한 규칙. 부르는 쪽은 runtime/HitImpact다.
namespace SkyrimPoE::Core
{
    // 물리 피해가 이만큼은 섞여야 살이 베이거나 깨진 것으로 보고 피를 낸다.
    inline constexpr double kFleshShare = 0.2;
    // 이 시간 안에 엔진이 같은 적을 직접 때렸으면 피와 소리가 이미 나온 것이다.
    inline constexpr double kEngineHitSec = 0.15;

    // 몸이 밀리는 크기. 생명력의 10%를 깎는 타격에서 가장 크고, 스친 타격도 눈에 띄게 한다.
    [[nodiscard]] float JoltStrength(double lifeRatio) noexcept;

    // 맞은 쪽으로 밀렸다가 제자리로 돌아오는 몸. 동작에는 끼어들지 않으므로 매 타격에 쓴다.
    // 임계 감쇠라 되튀지 않고, 돌아오는 도중에 또 맞으면 그 자리에서 이어진다.
    class HitJolt
    {
    public:
        static constexpr float kPeakSec = 0.045f;  // 맞고 나서 가장 멀리 밀릴 때까지
        static constexpr float kMost = 1.4f;       // 연달아 맞아도 넘지 않는 크기

        // (x, y)는 밀리는 쪽의 단위 벡터, strength는 가장 멀리 밀렸을 때의 크기다.
        void Kick(float x, float y, float strength) noexcept;
        void Step(float seconds) noexcept;

        [[nodiscard]] float X() const noexcept { return x_; }
        [[nodiscard]] float Y() const noexcept { return y_; }
        [[nodiscard]] bool Moving() const noexcept;

    private:
        float x_{}, y_{}, vx_{}, vy_{};
    };
}
