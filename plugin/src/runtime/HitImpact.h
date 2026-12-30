#pragma once

// 결정 581: 스킬에 맞은 순간의 피, 타격음, 몸의 밀림.
// 스킬은 DoDamage로 생명력만 깎으므로 평타가 맞을 때 엔진이 내는 것을 여기서 부른다. 피와 소리는 맞은 종족과
// 든 무기의 충돌 자료에서 오므로 드라우그나 기계도 평타와 같고, 그 자료를 바꾸는 다른 모드도 그대로 쓰인다.
// 몸의 밀림은 동작에 끼어들지 않아 매 타격에 준다. 설정의 "전투"에서 끌 수 있다.
namespace SkyrimPoE::Runtime::HitImpact
{
    struct Blow
    {
        double lost{};           // 깎은 생명력(스카이림 단위). 막은 에너지 실드도 더한다
        bool blood{};            // 살에 닿았다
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
        std::uint32_t blood{}, sounds{}, jolts{};
        std::uint32_t byEngine{};  // 엔진이 이미 내서 넘긴 타격
    };
    [[nodiscard]] Stats GetStatsForTest();
}
