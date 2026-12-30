#include "core/WeaponClass.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace SkyrimPoE::Core
{
    double WeaponHitScale::Total() const noexcept
    {
        return std::accumulate(byType.begin(), byType.end(), 0.0);
    }

    bool WeaponHitScale::HasElemental() const noexcept
    {
        return std::any_of(byType.begin() + 1, byType.end(), [](double share) { return share > 0.0; });
    }

    DamagePacket WeaponHitScale::Split(double damage) const noexcept
    {
        DamagePacket result;
        const double total = Total();
        if (!(damage > 0.0 && total > 0.0) || !std::isfinite(damage)) return result;
        for (std::size_t i = 0; i < byType.size(); ++i) {
            const double part = damage * (byType[i] / total);
            result.byType[i] = { part, part };
        }
        return result;
    }

    void WeaponHitScale::AddFlat(const DamageTypeValues& poeDamage) noexcept
    {
        if (!(poePerEngine > 0.0)) return;
        for (std::size_t i = 0; i < byType.size(); ++i) byType[i] += std::max(0.0, poeDamage[i]) / poePerEngine;
    }

    void WeaponHitScale::Increase(double damageIncPct, double physicalIncPct) noexcept
    {
        for (std::size_t i = 0; i < byType.size(); ++i) {
            const double physical = i == static_cast<std::size_t>(DamageType::Physical) ? physicalIncPct : 0.0;
            byType[i] *= std::max(0.0, 1.0 + (damageIncPct + physical) / 100.0);
        }
    }

    void WeaponHitScale::Block(bool elemental, bool chaos) noexcept
    {
        if (elemental) {
            for (const auto type : { DamageType::Fire, DamageType::Cold, DamageType::Lightning }) byType[static_cast<std::size_t>(type)] = 0.0;
        }
        if (chaos) byType[static_cast<std::size_t>(DamageType::Chaos)] = 0.0;
    }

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
        // Preserve Skyrim's unarmed classification. Only skills explicitly listing the
        // 1.0 client spelling may treat it as an alternative to the older "None".
        if (gemWeaponTypes.contains("Unarmed") && poeTypes.contains("None")) return true;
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
