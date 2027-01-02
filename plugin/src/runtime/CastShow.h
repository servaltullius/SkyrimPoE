#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// 손 주문을 준비하는 동안의 모습과 소리. 쏘는 때와 피해는 바꾸지 않는다. 주 갱신 스레드에서만 쓴다.
namespace SkyrimPoE::Runtime::CastShow
{
    [[nodiscard]] bool InFirstPerson();
    // 주문이 나가는 손바닥. hands는 TriggeredSpellCast::castHands와 같고 두 손이면 그 가운데다.
    [[nodiscard]] std::optional<RE::NiPoint3> PalmOf(RE::PlayerCharacter& player, std::uint8_t hands);

    void Install();

    // 이 젬의 시전음을 준비하는 동안 내는가. 그러면 쏠 때는 내지 않는다.
    [[nodiscard]] bool Sounds(std::string_view gemId) noexcept;
    // 준비하는 손마다 매 갱신에 부른다. key는 손마다 다른 값(0~2), serial은 몇 번째 시전인지, progress는 0에서 쏠 때의 1까지다.
    void Follow(RE::PlayerCharacter& player, std::size_t key, std::uint8_t hands, std::string_view gemId, std::uint32_t serial, double progress);
    // 이 시전을 다른 손이 이어받았다. 보이던 데서 이어진다.
    void Move(std::size_t from, std::size_t to);
    // 쏘았거나 그만두었다.
    void End(std::size_t key);
}
