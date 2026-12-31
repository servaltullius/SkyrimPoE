#pragma once

#include "core/SkillMotion.h"

#include <functional>

// 새 스킬을 쓰는 캐릭터의 동작과 이동(결정 581). 모두 주 갱신 스레드에서만 부른다.
// 공격 상태에 들어가지 않는다. OAR이 서 있거나 움직이는 클립을 동작 클립으로 바꾸고, 그 클립을 스킬의 빠르기에 맞춰 넘긴다.
// 1인칭과 웅크린 동안에는 바꿀 클립이 없어 동작이 보이지 않는다. 스킬의 피해와 이동은 그대로다.
namespace SkyrimPoE::Runtime::SkillMotion
{
    // 한 번 하고 끝나는 동작. from은 클립에서 시작할 자리다(MotionClock::Start).
    void Play(Core::SkillMotion motion, double seconds, double from = 0.0);
    // 연타의 한 번. 부를 때마다 다음 베기로 넘어가고, 몸은 toward 쪽으로 돈다.
    // 연타를 연 엔진의 공격이 남아 있으면 cutAttack일 때 끊고, 아니면 동작을 넣지 않는다. step과 last는 MotionClock::Strike의 것이다.
    void Strike(double interval, const RE::NiPoint3& toward, bool cutAttack, Core::SkillMotion motion = Core::SkillMotion::Flurry,
        int step = -1, bool last = false);
    // 제 동작을 하며 그 자리에서 turns바퀴 돈다. 언제 도는지는 Core::TurnOf가 정한다. peak는 그동안 보이는 몸이 뜨는 높이다. 뜨기만 하면 turns는 0이다.
    void Turn(Core::SkillMotion motion, double seconds, int turns, float peak = 0.0f);
    // 방어하는 중에 방패를 두드린다. 닿는 때는 Core::kDrumContact다. 다른 동작은 방어하는 동안 나오지 않는다.
    void Drum(double seconds);
    // 방금 부른 동작을 하는 동안 몸이 toward 쪽을 본다. 캐릭터는 겨눈 쪽과 다른 쪽으로 걷고 있을 수 있다.
    // now면 돌아서는 모습 없이 바로 그쪽을 본다. 순간이동한 몸은 이미 적을 보고 서 있어야 한다.
    void Face(const RE::NiPoint3& toward, bool now = false);

    // 플레이어를 지금 자리에서 to까지 seconds 동안 옮긴다. 길은 부르는 쪽이 미리 확인한다. 벽에 막히면 그 앞에서 멈춘다.
    // peak는 그동안 보이는 몸이 뜨는 높이다.
    void Glide(const RE::NiPoint3& to, double seconds, float peak = 0.0f, Core::Pace pace = Core::Pace::Even);
    [[nodiscard]] bool Gliding();
    // 남은 길을 바로 끝낸다. 도착한 자리에서 판정하는 스킬이 부른다.
    void Arrive();
    // 순간이동한 뒤 보이는 몸만 from에서 지금 자리로 미끄러져 온다. 판정은 이미 새 자리에서 한다.
    void Trail(const RE::NiPoint3& from, double seconds);

    // seconds 뒤에 act를 한 번 부른다. 무기를 다 든 때나 외치는 때에 맞춰 이펙트와 소리를 낸다. 동작이 보이지 않아도 부른다.
    // 게임을 불러오거나 전투 상태가 지워지면 부르지 않는다. 그 사이 사라질 수 있는 액터는 핸들로 잡는다.
    void Later(double seconds, std::function<void()> act);

    void Update(double dt);
    // 몸을 회오리바람에 넘긴다.
    void Cancel(RE::PlayerCharacter* player);
    void Reset();
}
