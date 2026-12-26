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

        [[nodiscard]] bool IsAxe() const noexcept
        {
            return kind == SkyrimWeaponKind::OneHandAxe || (kind == SkyrimWeaponKind::TwoHandAxe && !isWarhammer);
        }

        bool operator==(const WeaponClassification&) const noexcept = default;
    };

    // 세대 1 무기 자체에 붙는 옵션 가운데 기본 피해·속도·치명타 확률 밖의 것.
    struct WeaponLocalStats
    {
        double critDamageBonusPct = 0.0;
        double lifeLeechPct = 0.0;
        double manaLeechPct = 0.0;
        double lifePerHit = 0.0;
        double stunBuildupIncPct = 0.0;
        double flatArmourBreak = 0.0;
        double sunderChancePct = 0.0;
        double bowRainIncreasedPct = 0.0;
        bool pierceBolt = false;
        bool aimedShot = false;
        // Native Skyrim hits carry one damage value. Preserve the local base split at launch.
        double blackfireShare = 0.0;
        bool holyflame{};
        std::uint8_t additionalBolts = 0;
        std::uint8_t rainAdditionalCount = 0;
        std::uint32_t reloadMs = 0;
        double skillMovementPenaltyReductionPct = 0.0;
        double projectileRangeIncPct = 0.0;
        double maximumQualityBonus = 0.0;
        double temperQualityPct = 0.0;  // 담금질 정도에 맞춘 품질. 물리 피해를 그만큼 증폭한다
        double mergingDoubleChancePct = 0.0;
        double attackRepeatChancePct = 0.0;
        double meleeStrikeRangeIncPct = 0.0;
        [[nodiscard]] bool TracksBolt() const noexcept { return pierceBolt || aimedShot || blackfireShare > 0; }

        bool operator==(const WeaponLocalStats&) const = default;
    };
    enum class AttackHand : std::uint8_t { Main, Off, Both, Count };  // Both는 두 무기를 함께 쓰는 사이클론

    [[nodiscard]] SkyrimWeaponKind ToSkyrimWeaponKind(int weaponType) noexcept;
    [[nodiscard]] std::unordered_set<std::string> PoeWeaponTypes(SkyrimWeaponKind kind, bool isWarhammer = false);
    [[nodiscard]] bool MeetsWeaponRequirement(const std::unordered_set<std::string>& gemWeaponTypes,
        const std::unordered_set<std::string>& poeTypes);
    [[nodiscard]] bool IsTwoHanded(SkyrimWeaponKind kind) noexcept;
    [[nodiscard]] bool IsMeleeWeapon(SkyrimWeaponKind kind) noexcept;
    [[nodiscard]] bool IsDualWielding(SkyrimWeaponKind right, SkyrimWeaponKind left) noexcept;
}
