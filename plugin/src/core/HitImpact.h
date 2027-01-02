#pragma once

#include "core/Types.h"

#include <cstdint>
#include <optional>

// 결정 581: 스킬에 맞은 순간의 모습에서 엔진과 무관한 규칙. 부르는 쪽은 runtime/HitImpact다.
namespace SkyrimPoE::Core
{
    // 물리 피해가 이만큼은 섞여야 살이 베이거나 깨진 것으로 보고 피를 낸다.
    inline constexpr double kFleshShare = 0.2;
    // 이 시간 안에 엔진이 같은 적을 직접 때렸으면 피와 소리가 이미 나온 것이다.
    inline constexpr double kEngineHitSec = 0.15;

    // 맞은 자리에 번쩍이는 이펙트
    enum class HitMark : std::uint8_t
    {
        Cut,    // 베이거나 뚫린 살
        Crush,  // 깨진 살
        Hard,   // 피가 없는 몸. 뼈, 쇠, 돌, 껍데기와 에너지 보호막
        Fire,
        Cold,
        Lightning,
        Chaos,
        Count
    };
    struct HitMarks
    {
        std::optional<HitMark> body;     // 살과 무기
        std::optional<HitMark> element;  // 가장 큰 피해가 원소나 카오스일 때
        [[nodiscard]] bool operator==(const HitMarks&) const = default;
    };
    // physical은 무기가 닿았거나 물리 피해가 kFleshShare만큼 섞인 타격, bleeds는 이번 타격에 피를 흘린 몸이다.
    [[nodiscard]] HitMarks MarksFor(DamageType dominant, bool physical, bool bleeds, bool blunt) noexcept;
    // 이펙트의 크기. 생명력의 10%를 깎는 타격에서 가장 크다.
    [[nodiscard]] float MarkScale(double lifeRatio) noexcept;

    // 몸이 밀리는 크기. 생명력의 10%를 깎는 타격에서 가장 크고, 스친 타격도 눈에 띄게 한다.
    [[nodiscard]] float JoltStrength(double lifeRatio) noexcept;

    // 맞은 쪽으로 밀렸다가 제자리로 돌아오는 몸. 동작에는 끼어들지 않으므로 매 타격에 쓴다.
    // 임계 감쇠라 되튀지 않고, 돌아오는 도중에 또 맞으면 그 자리에서 이어진다.
    class HitJolt
    {
    public:
        static constexpr float kPeakSec = 0.085f;  // 맞고 나서 가장 멀리 밀릴 때까지
        static constexpr float kMost = 1.05f;      // 연달아 맞아도 넘지 않는 크기

        HitJolt() = default;
        explicit constexpr HitJolt(float peakSec) noexcept : peak_(peakSec) {}

        // (x, y)는 밀리는 쪽의 단위 벡터, strength는 가장 멀리 밀렸을 때의 크기다.
        void Kick(float x, float y, float strength) noexcept;
        // 지금부터 이 빠르기로 밀리고 돌아온다.
        void Pace(float peakSec) noexcept { peak_ = peakSec; }
        void Step(float seconds) noexcept;

        [[nodiscard]] float X() const noexcept { return x_; }
        [[nodiscard]] float Y() const noexcept { return y_; }
        [[nodiscard]] bool Moving() const noexcept;

    private:
        float x_{}, y_{}, vx_{}, vy_{}, peak_{ kPeakSec };
    };

    // 허리가 꺾이는 몸. 가슴이 먼저 밀리고 머리와 팔이 뒤따른다.
    class HitBend
    {
    public:
        static constexpr float kFollowSec = 0.18f;  // 머리와 팔이 가장 멀리 갈 때까지
        // 폭발에 맞은 몸. 불과 짙은 연기가 0.6초 동안 몸을 덮으므로 여느 타격처럼 0.5초 안에 일어서면 반응이 보이지 않는다.
        static constexpr float kBlastPeakSec = 0.34f, kBlastFollowSec = 0.5f;

        void Kick(float x, float y, float strength, bool blast = false) noexcept
        {
            chest_.Pace(blast ? kBlastPeakSec : HitJolt::kPeakSec);
            follow_.Pace(blast ? kBlastFollowSec : kFollowSec);
            chest_.Kick(x, y, strength);
            follow_.Kick(x, y, strength);
        }
        void Step(float seconds) noexcept
        {
            chest_.Step(seconds);
            follow_.Step(seconds);
        }
        [[nodiscard]] const HitJolt& Chest() const noexcept { return chest_; }
        // 가슴에 견준 머리와 팔의 자리. 처음에는 뒤에 남고, 가슴이 돌아올 때 넘어간다.
        [[nodiscard]] float LagX() const noexcept { return follow_.X() - chest_.X(); }
        [[nodiscard]] float LagY() const noexcept { return follow_.Y() - chest_.Y(); }
        [[nodiscard]] bool Moving() const noexcept { return chest_.Moving() || follow_.Moving(); }

    private:
        HitJolt chest_, follow_{ kFollowSec };
    };
}
