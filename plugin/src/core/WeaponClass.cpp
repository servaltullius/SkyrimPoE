#include "core/WeaponClass.h"

#include <algorithm>

namespace SkyrimPoE::Core
{
    SkyrimWeaponKind ToSkyrimWeaponKind(int weaponType) noexcept
    {
        if (weaponType < 0 || weaponType > static_cast<int>(SkyrimWeaponKind::Crossbow)) {
            return SkyrimWeaponKind::NotAWeapon;
        }
        return static_cast<SkyrimWeaponKind>(weaponType);
    }

    std::unordered_set<std::string> PoeWeaponTypes(SkyrimWeaponKind kind, bool isWarhammer)
    {
        using enum SkyrimWeaponKind;
        switch (kind) {
        case HandToHand:    return { "None" };
        case OneHandSword:  return { "One Hand Mace", "One Hand Sword" };
        case OneHandDagger: return { "One Hand Mace", "Dagger" };
        case OneHandAxe:    return { "One Hand Mace", "One Hand Axe" };
        case OneHandMace:   return { "One Hand Mace" };
        case TwoHandSword: return { "Two Hand Mace", "Two Hand Sword" };
        case TwoHandAxe:
            return isWarhammer ? std::unordered_set<std::string>{ "Two Hand Mace" }
                               : std::unordered_set<std::string>{ "Two Hand Mace", "Two Hand Axe" };
        case Bow:          return { "Bow" };
        case Staff:        return { "Staff" };
        case Crossbow:     return { "Crossbow" };
        case NotAWeapon:   return {};
        }
        return {};
    }

    bool MeetsWeaponRequirement(const std::unordered_set<std::string>& gemWeaponTypes,
        const std::unordered_set<std::string>& poeTypes)
    {
        return gemWeaponTypes.empty() || std::ranges::any_of(gemWeaponTypes,
            [&](const auto& type) { return poeTypes.contains(type); });
    }

    bool IsTwoHanded(SkyrimWeaponKind kind) noexcept
    {
        using enum SkyrimWeaponKind;
        return kind == TwoHandSword || kind == TwoHandAxe || kind == Bow || kind == Crossbow;
    }

    bool IsMeleeWeapon(SkyrimWeaponKind kind) noexcept
    {
        return kind >= SkyrimWeaponKind::OneHandSword && kind <= SkyrimWeaponKind::TwoHandAxe;
    }

    bool IsDualWielding(SkyrimWeaponKind right, SkyrimWeaponKind left) noexcept
    {
        return IsMeleeWeapon(right) && !IsTwoHanded(right) &&
               IsMeleeWeapon(left) && !IsTwoHanded(left);
    }
}
