#pragma once

#include "core/Linger.h"
#include "core/Types.h"

// 결정 581: 스킬에 맞은 순간의 이펙트, 타격음, 몸의 밀림.
// 무기가 직접 닿은 스킬은 엔진의 근접 타격이라 엔진이 피와 소리를 낸다. 주문과 폭발은 DoDamage로 생명력만 깎으므로 여기서 낸다. 맞은 자리의 섬광과 핏줄기는 우리
// 모델이다(ModelEffects의 kHit*). 엔진의 충돌 자료에서 나오는 피는 그 자료를 비우고 평타와 화살에서만 제 피를 뿌리는
// 모드(Core Impact Framework 계열)가 있으면 스킬에서 보이지 않는다. 바닥과 벽의 핏자국과 타격음은 엔진 것을 그대로 쓴다.
// 몸의 반응은 동작에 끼어들지 않아 매 타격에 준다. 사람과 같은 등뼈면 허리가 꺾이고(BodyBend) 나머지는 몸 전체가 밀린다. 설정의 "전투"에서 끌 수 있다.
namespace SkyrimPoE::Runtime::HitImpact
{
    struct Blow
    {
        double lost{};           // 깎은 생명력(스카이림 단위). 막은 에너지 실드도 더한다
        Core::DamageType type{}; // 가장 큰 피해
        bool physical{};         // 무기가 닿았거나 물리 피해가 섞였다
        bool blood{};            // 그 타격이 생명력을 깎았다. 보호막이 다 막으면 피가 없다
        bool weapon{};           // 손에 든 무기가 닿았다. 근접 무기면 부딪히는 소리를 낸다
        bool landed{};           // 엔진의 근접 타격으로 줬다. 피와 소리는 엔진이 냈으므로 원소 섬광과 몸의 반응만 낸다
        RE::Actor* from{};       // 때린 토템. 없으면 플레이어다
    };

    // 이 값이 살아 있는 동안 target에게 준 타격은 at에 닿은 것으로 본다. 투사체와 줄기처럼 닿은 자리를 아는 공격이 피해를 주기
    // 직전에 만든다.
    class Contact
    {
    public:
        Contact(const RE::Actor& target, const RE::NiPoint3& at);
        ~Contact();
        Contact(const Contact&) = delete;
        Contact& operator=(const Contact&) = delete;

    private:
        friend void Strike(RE::Actor& target, const Blow& blow);
        RE::FormID target_;
        RE::NiPoint3 at_;
        const Contact* outer_;
    };

    // 이 값이 살아 있는 동안 준 타격은 center에서 터진 폭발에 맞은 것이다. 몸이 그 반대쪽으로 크게 젖혀졌다가 천천히 일어난다.
    class Blast
    {
    public:
        // travel은 터지기 전에 날아온 방향이다. 몸에 붙어 터지면 폭발의 어느 쪽인지 알 수 없어 그쪽으로 밀린다.
        explicit Blast(const RE::NiPoint3& center, const RE::NiPoint3& travel = {});
        ~Blast();
        Blast(const Blast&) = delete;
        Blast& operator=(const Blast&) = delete;

    private:
        friend void Strike(RE::Actor& target, const Blow& blow);
        RE::NiPoint3 center_, travel_;
        const Blast* outer_;
    };

    // 엔진이 잡은 무기 타격의 자리를 몸의 살갗으로 당긴다. 무기의 자리라 몸 밖 허공일 수 있고, 섬광과 피가 거기서 터진다.
    [[nodiscard]] RE::NiPoint3 OnSkin(const RE::Actor& target, const RE::NiPoint3& at);

    // 스킬의 타격 한 번. 어느 스레드에서 불러도 된다. 보이고 들리는 것은 Update가 한다.
    void Strike(RE::Actor& target, const Blow& blow);
    // 엔진이 플레이어의 공격으로 직접 때렸다. 피와 소리가 이미 나왔으므로 같은 순간의 스킬 타격은 내지 않는다.
    void OnEngineHit(RE::Actor& target);

    // 적이 막아서 피해가 없었던 무기 스킬의 타격. 어느 스레드에서 불러도 된다.
    void NoteBlocked();

    // 주 갱신에서만 부른다.
    void Update(double dt);
    void Reset();  // 어느 스레드에서 불러도 된다

    // 시험용 누계
    struct Stats
    {
        std::uint32_t marks{};     // 맞은 자리에 띄운 이펙트
        std::uint32_t blood{}, sounds{}, jolts{};
        std::uint32_t byEngine{};  // 엔진이 이미 내서 넘긴 타격
        std::uint32_t landed{};    // 스킬이 엔진의 근접 타격으로 준 것
        std::uint32_t held{};      // 얼거나 쓰러져 있어 밀지 않은 타격
        std::uint32_t blocked{};   // 적이 막아 피해가 없었던 타격
    };
    [[nodiscard]] Stats GetStatsForTest();

    // 게임의 유혈 끄기 설정이 꺼져 있다
    [[nodiscard]] bool GoreAllowed();

    // 단칼에 베여 죽은 몸. 몸통에서 피가 튀고 발밑에 고인다. 유혈을 끈 게임과 피가 없는 몸에는 큰 칼자국만 남는다.
    void CutThrough(const RE::Actor* victim, const RE::NiPoint3& feet, const RE::NiPoint3& blow);

    // 날이 지나간 살갗에서 피가 뿜어 나온다. up은 날이 지나간 길의 기울기다.
    void Spurt(const RE::Actor& target, const RE::NiPoint3& wound, const RE::NiPoint3& blow, const Core::FloorNormal& up);

    // 벤 상처가 뒤늦게 한꺼번에 터진다. from은 벤 사람의 자리다.
    void Burst(const RE::Actor& target, const RE::NiPoint3& from);
}
