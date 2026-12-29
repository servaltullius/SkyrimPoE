#pragma once

#include "core/Types.h"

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

    // 무기 옵션이 원본 타격의 엔진 피해를 바꾸는 배율(결정 554). 옵션이 없는 무기는 물리 1이라 피해가 그대로다.
    struct WeaponHitScale
    {
        DamageTypeValues byType{ 1.0 };  // 엔진 피해 1이 내는 유형별 피해
        double speed = 1.0;              // 무기의 공격 속도. 애니메이션 대신 피해로 받는다(결정 393)
        double critChancePct = 0.0;      // 엔진 치명타가 아닐 때 더 굴리는 확률
        double poePerEngine = 0.0;       // 엔진 피해 1에 해당하는 PoE 피해. 반지 같은 다른 장비의 고정 피해를 나눈다

        [[nodiscard]] double Total() const noexcept;
        [[nodiscard]] double Damage() const noexcept { return Total() * speed; }
        [[nodiscard]] bool HasElemental() const noexcept;
        // 이미 배율을 곱한 피해를 유형별로 나눈다.
        [[nodiscard]] DamagePacket Split(double damage) const noexcept;
        void AddFlat(const DamageTypeValues& poeDamage) noexcept;
        void Increase(double damageIncPct, double physicalIncPct) noexcept;
        void Block(bool elemental, bool chaos) noexcept;  // 보조가 내지 못하게 한 유형을 뺀다

        bool operator==(const WeaponHitScale&) const = default;
    };

    // 세대 1 무기 자체에 붙는 옵션.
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
        bool blackfire = false;  // 기본 피해의 일부가 화염이고 점화가 오래간다. 나눈 몫은 hit에 있다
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
        WeaponHitScale hit;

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
