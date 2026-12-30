#pragma once

#include "core/Types.h"

// 결정 581: 스킬에 맞은 순간의 이펙트, 타격음, 몸의 밀림.
// 스킬은 DoDamage로 생명력만 깎으므로 평타가 맞을 때 엔진이 내는 것을 여기서 낸다. 맞은 자리의 섬광과 핏줄기는 우리
// 모델이다(ModelEffects의 kHit*). 엔진의 충돌 자료에서 나오는 피는 그 자료를 비우고 평타와 화살에서만 제 피를 뿌리는
// 모드(Core Impact Framework 계열)가 있으면 스킬에서 보이지 않는다. 바닥과 벽의 핏자국과 타격음은 엔진 것을 그대로 쓴다.
// 몸의 밀림은 동작에 끼어들지 않아 매 타격에 준다. 설정의 "전투"에서 끌 수 있다.
namespace SkyrimPoE::Runtime::HitImpact
{
    struct Blow
    {
        double lost{};           // 깎은 생명력(스카이림 단위). 막은 에너지 실드도 더한다
        Core::DamageType type{}; // 가장 큰 피해
        bool physical{};         // 무기가 닿았거나 물리 피해가 섞였다
        bool blood{};            // 그 타격이 생명력을 깎았다. 보호막이 다 막으면 피가 없다
        bool weapon{};           // 손에 든 무기가 닿았다. 근접 무기면 부딪히는 소리를 낸다
        RE::Actor* from{};       // 때린 토템. 없으면 플레이어다
    };

    // 스킬의 타격 한 번. 어느 스레드에서 불러도 된다. 보이고 들리는 것은 Update가 한다.
    void Strike(RE::Actor& target, const Blow& blow);
    // 엔진이 플레이어의 공격으로 직접 때렸다. 피와 소리가 이미 나왔으므로 같은 순간의 스킬 타격은 내지 않는다.
    void OnEngineHit(RE::Actor& target);

    // 주 갱신에서만 부른다.
    void Update(double dt);
    void Reset();  // 어느 스레드에서 불러도 된다

    // 시험용 누계
    struct Stats
    {
        std::uint32_t marks{};     // 맞은 자리에 띄운 이펙트
        std::uint32_t blood{}, sounds{}, jolts{};
        std::uint32_t byEngine{};  // 엔진이 이미 내서 넘긴 타격
        std::uint32_t held{};      // 얼거나 쓰러져 있어 밀지 않은 타격
    };
    [[nodiscard]] Stats GetStatsForTest();

    // 게임의 유혈 끄기 설정이 꺼져 있다
    [[nodiscard]] bool GoreAllowed();
}
