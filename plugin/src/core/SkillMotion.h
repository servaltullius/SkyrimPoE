#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// 새 스킬을 쓰는 동안 캐릭터가 하는 동작(결정 581). 피해와 재사용 시간은 이 파일을 읽지 않는다.
namespace SkyrimPoE::Core
{
    // 값은 OAR 조건이 읽는 액터값 Variable09이고 tools/package/skill_motions.py의 표와 같아야 한다.
    // 1은 회오리바람의 자세다. 칼날 선회가 그 자세를 함께 쓴다.
    enum class SkillMotion : std::uint8_t { None, Whirl, Leap, Rend, Flurry, Throw, Raise };

    // 동작 클립의 어디를 보일지 센다. 클립은 길이가 정해져 있지만 스킬은 공격 속도에 따라 길이가 달라진다.
    class MotionClock
    {
    public:
        static constexpr double kFadeSec = 0.12;    // 끝나기 전에 이만큼 일찍 놓아 평소 자세와 섞는다(OAR의 blendTimeOnInterrupt)
        static constexpr double kFlurryHold = 0.18;  // 다음 베기가 늦을 때 마지막 자세로 기다리는 시간

        void Start(SkillMotion motion, double seconds) noexcept
        {
            *this = {};
            if (motion == SkillMotion::None || !(seconds > 0.0) || !std::isfinite(seconds)) return;
            motion_ = motion;
            to_ = 1.0;
            seconds_ = seconds;
            lasts_ = std::max(seconds * 0.5, seconds - kFadeSec);
        }

        // 연타의 한 번. 클립 하나에 네 번의 베기가 이어져 있고, 부를 때마다 다음 베기로 넘어간다.
        void Strike(double interval) noexcept
        {
            constexpr int kCuts = 4;
            if (!(interval > 0.0) || !std::isfinite(interval)) return;
            const int cut = motion_ == SkillMotion::Flurry ? (cut_ + 1) % kCuts : 0;
            *this = {};
            motion_ = SkillMotion::Flurry;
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
