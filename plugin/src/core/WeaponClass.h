#pragma once

#include <cstdint>
#include <string>
#include <unordered_set>

namespace SkyrimPoE::Core
{
    // RE::WEAPON_TYPE과 같은 값. NotAWeapon은 장비가 무기 폼이 아닐 때 쓴다.
    enum class SkyrimWeaponKind : std::uint8_t
    {
        HandToHand = 0,
        OneHandSword = 1,
        OneHandDagger = 2,
        OneHandAxe = 3,
        OneHandMace = 4,
        TwoHandSword = 5,
        TwoHandAxe = 6,
        Bow = 7,
        Staff = 8,
        Crossbow = 9,
        NotAWeapon = 10,
    };

    struct WeaponClassification
    {
        SkyrimWeaponKind kind = SkyrimWeaponKind::NotAWeapon;
        bool isWarhammer = false;

        bool operator==(const WeaponClassification&) const noexcept = default;
    };

    [[nodiscard]] SkyrimWeaponKind ToSkyrimWeaponKind(int weaponType) noexcept;
    [[nodiscard]] std::unordered_set<std::string> PoeWeaponTypes(SkyrimWeaponKind kind, bool isWarhammer = false);
    [[nodiscard]] bool MeetsWeaponRequirement(const std::unordered_set<std::string>& gemWeaponTypes,
        const std::unordered_set<std::string>& poeTypes);
    [[nodiscard]] bool IsTwoHanded(SkyrimWeaponKind kind) noexcept;
    [[nodiscard]] bool IsMeleeWeapon(SkyrimWeaponKind kind) noexcept;
    [[nodiscard]] bool IsDualWielding(SkyrimWeaponKind right, SkyrimWeaponKind left) noexcept;
}
