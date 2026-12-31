#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// 새 스킬을 쓰는 동안 캐릭터가 하는 동작(결정 581). 피해와 재사용 시간은 이 파일을 읽지 않는다.
namespace SkyrimPoE::Core
{
    // 값은 OAR 조건이 읽는 액터값 Variable09이고 tools/package/skill_motions.py의 표와 같아야 한다.
    // 1은 회오리바람(CycloneRuntime)이 쓰는 자세다.
    enum class SkillMotion : std::uint8_t {
        None, Whirl, Leap, Rend, Flurry, Throw, Raise, Swing,
        Rise, Stabs, Drum, Smash, Hurl, Cry, Hop, Twirl, Twin, Gird, Sunder, Evis
    };

    // 동작 클립의 어디를 보일지 센다. 클립은 길이가 정해져 있지만 스킬은 공격 속도에 따라 길이가 달라진다.
    class MotionClock
    {
    public:
        // 끝나기 전에 이만큼 일찍 놓아 평소 자세와 섞는다. OAR의 blendTimeOnInterrupt와 같아야 한다(test_skill_motions.py).
        // 클립은 바닐라의 선 자세로 끝나지만 자세 모드를 쓰는 사람의 선 자세는 다르다. 0.12초로는 쌍검이 두세 장 만에 뚝 떨어졌다.
        static constexpr double kFadeSec = 0.25;
        static constexpr double kShown = 0.75;       // 짧은 동작도 여기까지는 보인다. 돌기와 타격은 모두 이 앞에서 끝난다
        static constexpr double kFlurryHold = 0.18;  // 다음 베기가 늦을 때 마지막 자세로 기다리는 시간
        static constexpr double kCutShown = 0.8;     // 연타의 마지막 베기는 다음 베기를 준비하는 자세로 넘어가기 전에 놓는다
        static constexpr double kCutMost = 0.6;      // 연타 한 번이 이보다 느리면 물속에서 휘두르는 것처럼 보인다. 남는 시간은 다음 베기를 준비한 자세로 기다린다

        // 내장 적출의 클립은 이어지지 않는 자세 넷이다. 자세마다 처음과 끝의 한 장에는 이웃 자세가 섞여 있어 건너뛴다(gen_skill_motion.py의 STANCE).
        static constexpr double kStanceEdge = 1.0 / 18;

        // from은 클립의 어디부터 보일지다. 누르는 순간 맞는 스킬은 이미 들어 올린 자세에서 시작한다. seconds는 거기부터 끝까지의 길이다.
        void Start(SkillMotion motion, double seconds, double from = 0.0) noexcept
        {
            *this = {};
            if (motion == SkillMotion::None || !(seconds > 0.0) || !std::isfinite(seconds) || !(from >= 0.0 && from < 1.0)) return;
            motion_ = motion;
            from_ = from;
            to_ = 1.0;
            seconds_ = seconds;
            lasts_ = std::max(seconds * kShown, seconds - kFadeSec);
        }

        // 연타의 한 번. 클립 하나에 네 번의 베기나 찌르기가 이어져 있고, 부를 때마다 다음 것으로 넘어간다.
        // 횟수가 정해진 연타는 몇 번째인지(step)와 마지막인지를 준다. 그래야 이어서 쓸 때도 늘 첫 찌르기부터 나온다.
        void Strike(double interval, SkillMotion motion = SkillMotion::Flurry, int step = -1, bool last = false) noexcept
        {
            constexpr int kCuts = 4;
            if (motion == SkillMotion::None || !(interval > 0.0) || !std::isfinite(interval)) return;
            const int cut = step >= 0 ? step % kCuts : motion_ == motion ? (cut_ + 1) % kCuts : 0;
            *this = {};
            motion_ = motion;
            cut_ = cut;
            const double edge = motion == SkillMotion::Evis ? kStanceEdge : 0.0;
            from_ = (cut + edge) / kCuts;
            to_ = (cut + 1 - edge) / kCuts;
            seconds_ = CutSec(interval);
            lasts_ = last ? seconds_ * kCutShown : interval + kFlurryHold;
        }

        void Advance(double seconds) noexcept
        {
            if (motion_ == SkillMotion::None || !(seconds > 0.0)) return;
            elapsed_ += seconds;
            if (elapsed_ >= lasts_) *this = {};
        }

        // 연타 한 번을 휘두르는 시간
        [[nodiscard]] static constexpr double CutSec(double interval) noexcept { return interval < kCutMost ? interval : kCutMost; }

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

    // 동작마다 클립의 어디서 무엇을 하는가(gen_skill_motion.py의 표와 같은 때다). 클립 전체를 1로 본다.
    // 도약 강타: 발이 떨어지고, 땅에 내려서고, 내려찍는다. 온힘으로 내려치기(Smash)도 같은 때에 친다.
    inline constexpr double kLeapTakeoff = 0.28;
    inline constexpr double kLeapLand = 0.59;
    inline constexpr double kLeapImpact = 0.65;
    inline constexpr double kHurlRelease = 0.42;  // 망치 던지기에서 손을 놓는 때
    // 동작을 중간부터 보이는 자리: 치켜들기에서 무기를 쓸어 올리기 시작하는 때, 함성에서 무기를 올리는 중인 때,
    // 날 벼리기에서 무기를 품으로 당기는 중인 때
    inline constexpr double kRaiseRising = 0.10;
    inline constexpr double kCryDrawn = 0.20;
    inline constexpr double kGirdDrawn = 0.32;     // 내장 적출의 끝. 길이 1초로 부르면 0.36초쯤에 가장 빠르게 뿌린다
    inline constexpr double kHopRising = 0.04;

    // 거둔 검을 뿌릴 때 날이 몸 앞을 왼쪽에서 오른쪽으로 지나는 순간. 클립마다 다르고(한 손 0.33초, 쌍수 0.39초, 양손 0.35초)
    // 앞 동작에서 넘어오는 동안 더 늦어지므로 시간을 정해 두지 않고 날의 자리를 본다. right와 ahead는 몸에서 본 자리다.
    class BladePassing
    {
    public:
        [[nodiscard]] bool Crossed(float right, float ahead) noexcept
        {
            constexpr float kWide = 2.4f;  // 등 뒤를 지나며 부호가 바뀌는 것은 세지 않는다
            const float before = angle_;
            angle_ = std::atan2(right, ahead);
            return before < 0.0f && before > -kWide && angle_ >= 0.0f && angle_ < kWide;
        }

    private:
        float angle_ = 0.0f;
    };

    // 누른 뒤 무기가 적의 몸을 지나는 때까지. 피해와 타격 이펙트를 이때 낸다. 먼저 내면 칼이 닿기도 전에 적이 젖혀진다.
    inline constexpr double kPoseSec = 0.05;       // 새 자세가 화면에 나오기까지
    inline constexpr double kCutContact = 0.36;    // 연타 한 번의 길이에서 날이 앞을 지나는 자리
    inline constexpr double kSwingContact = 0.40;
    inline constexpr double kSunderContact = 0.31; // 내려찍은 힘으로 한 바퀴 돈다. 물결은 돌기 전에 나아간다
    inline constexpr double kDrumContact = 0.60;   // 머리 옆까지 든 무기가 방패에 닿는 때
    inline constexpr double kCryContact = 0.34;    // 무기를 다 들고 외치는 때
    inline constexpr double kRendLunge = 0.34;     // 웅크렸던 몸이 튀어 나가는 때
    inline constexpr double kRendContact = 0.50;   // 다 나아가 베는 때
    inline constexpr double kRiseContact = 0.40;
    inline constexpr double kTwinContact = 0.30;   // 한 바퀴 도는 동안 오른손, 이어서 왼손
    inline constexpr double kTwinSecond = 0.645;
    inline constexpr double kRaiseContact = 0.28;  // 무기가 하늘에 다 올라간 때
    inline constexpr double kHopContact = 0.30;    // 뛴 채로 칼을 뿌리는 때
    // seconds는 동작을 부를 때 준 길이, from은 클립에서 보이기 시작한 자리, contact는 클립에서 날이 닿는 자리다.
    [[nodiscard]] constexpr double ContactSec(double seconds, double contact, double from = 0.0) noexcept
    {
        return seconds > 0.0 && contact > from && from < 1.0 ? kPoseSec + seconds * (contact - from) / (1.0 - from) : 0.0;
    }

    // 돌거나 뛰면서 하는 동작이 클립의 어디부터 어디까지 그러는지(gen_skill_motion.py의 표와 같은 때다)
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
        case SkillMotion::Twirl: return { 0.10, 0.72 };  // 칼날 선회: 클립 속의 몸이 이미 한 바퀴 돈다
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

    // 옮겨 가는 몸의 빠르기. 도약과 이어지는 회전은 고르게 가고(Even), 그림자 걸음은 튀어 나가 느려진다(Burst).
    // 발로 딛고 가는 질주와 뒤로 뛰기는 몸을 밀어내며 빨라졌다가 디디며 멎는다(Surge).
    enum class Pace : std::uint8_t { Even, Burst, Surge };

    // 지금까지 간 비율
    [[nodiscard]] inline double GlideShare(double part, Pace pace) noexcept
    {
        const double t = std::clamp(part, 0.0, 1.0);
        switch (pace) {
        case Pace::Burst: return 1.0 - (1.0 - t) * (1.0 - t);
        case Pace::Surge: return t * t * (3.0 - 2.0 * t);
        default: return t;
        }
    }
}
