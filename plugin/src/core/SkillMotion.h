#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// 새 스킬을 쓰는 동안 캐릭터가 하는 동작(결정 581). 피해와 재사용 시간은 이 파일을 읽지 않는다.
namespace SkyrimPoE::Core
{
    // 값은 OAR 조건이 읽는 액터값 Variable09이고 tools/package/skill_motions.py의 표와 같아야 한다.
    // 1은 회오리바람의 자세다. 칼날 선회가 그 자세를 함께 쓴다.
    enum class SkillMotion : std::uint8_t {
        None, Whirl, Leap, Rend, Flurry, Throw, Raise, Slam, Swing,
        Rise, Stabs, Drum, Smash, Hurl, Cry, Hop, Twirl, Twin, Gird
    };

    // 동작 클립의 어디를 보일지 센다. 클립은 길이가 정해져 있지만 스킬은 공격 속도에 따라 길이가 달라진다.
    class MotionClock
    {
    public:
        static constexpr double kFadeSec = 0.12;    // 끝나기 전에 이만큼 일찍 놓아 평소 자세와 섞는다(OAR의 blendTimeOnInterrupt)
        static constexpr double kFlurryHold = 0.18;  // 다음 베기가 늦을 때 마지막 자세로 기다리는 시간

        // from은 클립의 어디부터 보일지다. 누르는 순간 맞는 스킬은 이미 들어 올린 자세에서 시작한다. seconds는 거기부터 끝까지의 길이다.
        void Start(SkillMotion motion, double seconds, double from = 0.0) noexcept
        {
            *this = {};
            if (motion == SkillMotion::None || !(seconds > 0.0) || !std::isfinite(seconds) || !(from >= 0.0 && from < 1.0)) return;
            motion_ = motion;
            from_ = from;
            to_ = 1.0;
            seconds_ = seconds;
            lasts_ = std::max(seconds * 0.5, seconds - kFadeSec);
        }

        // 연타의 한 번. 클립 하나에 네 번의 베기나 찌르기가 이어져 있고, 부를 때마다 다음 것으로 넘어간다.
        void Strike(double interval, SkillMotion motion = SkillMotion::Flurry) noexcept
        {
            constexpr int kCuts = 4;
            if (motion == SkillMotion::None || !(interval > 0.0) || !std::isfinite(interval)) return;
            const int cut = motion_ == motion ? (cut_ + 1) % kCuts : 0;
            *this = {};
            motion_ = motion;
            cut_ = cut;
            from_ = static_cast<double>(cut) / kCuts;
            to_ = static_cast<double>(cut + 1) / kCuts;
            seconds_ = interval;
            lasts_ = interval + kFlurryHold;
        }

        void Advance(double seconds) noexcept
        {
            if (motion_ == SkillMotion::None || !(seconds > 0.0)) return;
            elapsed_ += seconds;
            if (elapsed_ >= lasts_) *this = {};
        }

        [[nodiscard]] SkillMotion Motion() const noexcept { return motion_; }

        // 클립 전체를 1로 본 자리. 1은 0과 같은 자리로 읽히므로 바로 앞에서 멈춘다.
        [[nodiscard]] float Phase() const noexcept
        {
            if (motion_ == SkillMotion::None) return 0.0f;
            const double part = std::clamp(elapsed_ / seconds_, 0.0, 1.0);
            return static_cast<float>(std::min(from_ + (to_ - from_) * part, 0.9999));
        }

    private:
        SkillMotion motion_{};
        double from_{}, to_{}, seconds_{}, lasts_{}, elapsed_{};
        int cut_{};
    };

    // 도약 강타에서 발이 떨어지고 내려찍는 때. 전체 길이를 1로 본다. 도약 동작 클립의 시각이기도 하다(gen_skill_motion.py의 LEAP).
    inline constexpr double kLeapTakeoff = 0.28;
    inline constexpr double kLeapImpact = 0.65;
    // 제자리에서 내려찍기(Slam)도 같은 때에 땅을 친다. 이 자리부터 시작하면 무기를 든 채로 바로 내려친다.
    inline constexpr double kSlamImpact = 0.65;
    inline constexpr double kSlamRaised = 0.50;
    // 치켜들기에서 무기가 머리 위로 올라가기 시작하는 때
    inline constexpr double kRaiseRising = 0.16;
    // 온힘으로 내려치기(Smash)와 던지기(Hurl)도 도약 강타와 같은 때에 치고 놓는다.
    static_assert(kSlamImpact == kLeapImpact);
    // 올려 베기에서 검이 바닥에 닿아 다 감긴 때. 누르는 순간 맞는 스킬은 여기서 시작한다.
    inline constexpr double kRiseCoiled = 0.33;
    // 함성에서 웅크리기 시작한 때, 방패 두드리기에서 무기를 다 든 때, 날 벼리기에서 검을 뒤로 빼기 시작하는 때
    inline constexpr double kCryDrawn = 0.10;
    inline constexpr double kDrumRaised = 0.42;
    inline constexpr double kGirdDrawn = 0.44;

    // 제자리에서 돌며 하는 동작이 클립의 어디부터 어디까지 도는지(gen_skill_motion.py의 표와 같은 때다)
    struct TurnWindow
    {
        double from{}, to{};

        // 다 돈 비율. 서서히 돌기 시작해 서서히 멎는다.
        [[nodiscard]] double Share(double phase) const noexcept
        {
            const double t = to > from ? std::clamp((phase - from) / (to - from), 0.0, 1.0) : 0.0;
            return t * t * (3.0 - 2.0 * t);
        }
    };
    [[nodiscard]] constexpr TurnWindow TurnOf(SkillMotion motion) noexcept
    {
        switch (motion) {
        case SkillMotion::Leap: return { 0.22, 0.58 };   // 지면 분쇄: 뛰어 한 바퀴 돈 힘으로 내려친다
        case SkillMotion::Twirl: return { 0.10, 0.78 };
        case SkillMotion::Twin: return { 0.0, 0.58 };
        default: return {};
        }
    }

    // 떠 있는 몸의 높이. part는 뜬 뒤 지난 비율이다. 실제 자리는 땅에 두고 보이는 몸만 올린다.
    [[nodiscard]] inline float HopHeight(double part, float peak) noexcept
    {
        const double t = std::clamp(part, 0.0, 1.0);
        return static_cast<float>(4.0 * t * (1.0 - t)) * peak;
    }
    [[nodiscard]] inline float LeapPeak(float distance) noexcept { return std::clamp(30.0f + distance * 0.16f, 45.0f, 115.0f); }

    // 옮겨 가는 몸이 지금까지 간 비율. 질주는 튀어 나가 느려지고, 도약과 이어지는 회전은 고르게 간다.
    [[nodiscard]] inline double GlideShare(double part, bool burst) noexcept
    {
        const double t = std::clamp(part, 0.0, 1.0);
        return burst ? 1.0 - (1.0 - t) * (1.0 - t) : t;
    }
}
