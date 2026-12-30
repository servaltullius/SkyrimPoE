#pragma once

#include <cstdint>

// 조건이 맞은 순간과 이어지는 상태를 눈과 귀로 알린다(결정 581). 여러 스킬이 같은 뜻에 같은 모양을 쓰도록 여기에 모은다.
// Spend, GloryReady, Shatter는 어느 스레드에서나 부른다. 나머지는 주 갱신에서만 부른다.
namespace SkyrimPoE::Runtime::SkillCues
{
    // 써 버린 자원. 순서는 ModelEffects::kSpend와 같다.
    enum class Spent : std::uint8_t { Frenzy, Endurance, Power, Fire, Cold, Lightning, Count };
    void Spend(Spent kind) noexcept;
    // 어떤 젬의 영광이 쓸 수 있는 만큼 찼다.
    void GloryReady() noexcept;
    // 적의 방어구가 완전히 부서졌거나, 부서진 방어구를 스킬이 이용했다. 어느 스레드에서나 부른다.
    void Shatter(RE::Actor& enemy) noexcept;
    // 시험용. 지금까지 부서지는 모습을 그린 횟수
    [[nodiscard]] unsigned ShatteredForTest() noexcept;

    // 적의 머리 위 표식. 뜻마다 모양이 다르고, 겹치면 위로 쌓는다. 순서가 아래에서 위로의 순서다.
    enum class Sign : std::uint8_t { Cull, Parry, Grasp, Prey, Sense, Count };
    // 0.35초 안에 다시 부르는 동안 적을 따라다닌다.
    void Mark(Sign sign, RE::Actor& enemy, float scale = 1.0f);

    // 적의 몸을 덮는 상태. 갱신마다 부르는 동안만 보인다.
    enum class Coat : std::uint8_t { Ember, Oil, Water, Count };
    void Cover(Coat coat, const RE::Actor& enemy);

    // 플레이어의 몸에서 이어지는 상태. 갱신마다 부르는 동안만 보인다. 여러 개를 띄우는 상태는 index로 가른다.
    enum class Body : std::uint8_t { Stance, StanceBlood, Rage, Avatar, Infernal, Scrap, Wind, Ghost, Count };
    void Wear(Body body, const char* model, float height = 0.0f, float scale = 1.0f, float yaw = 0.0f, std::uint32_t index = 0);
    // 쌓인 격노. 최대치의 3분의 1부터 보이고 많을수록 커진다.
    void WearRage(double rage, double maximum);

    void Update(double seconds, bool paused);
    void Reset() noexcept;
}
