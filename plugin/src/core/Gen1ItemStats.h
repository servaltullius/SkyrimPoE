#pragma once

#include "core/Gen1ItemPack.h"
#include "core/ItemTypes.h"
#include "core/PassiveStatParser.h"
#include "core/WeaponClass.h"

#include <nlohmann/json.hpp>

namespace SkyrimPoE::Core
{
    class PassiveTreeData;
    struct PassiveTreeState;

    struct Gen1EquipmentCategory
    {
        Gen1ItemFamily family;
        std::optional<Gen1Defence> defence;

        bool operator==(const Gen1EquipmentCategory&) const = default;
    };

    [[nodiscard]] std::optional<Gen1EquipmentCategory> ClassifyGen1Equipment(SkyrimWeaponKind weapon);
    // Armour in the off hand is a shield. EquipmentSync maps heavy, light and clothing to the
    // Armour, Evasion and EnergyShield subtypes respectively.
    [[nodiscard]] std::optional<Gen1EquipmentCategory> ClassifyGen1Equipment(
        EquipSlot slot, DefenseSubtype subtype);

    // 장비 탭이 그릴 그림의 종류(결정 571). ui/img/gear의 파일 이름이거나, 장신구·주얼이면 그 앞부분이다.
    [[nodiscard]] std::string Gen1EquipmentArt(const Gen1EquipmentCategory& category, const WeaponClassification& weapon = {});

    struct Gen1HandLayout
    {
        bool keepOffHand = true;
        std::optional<EquipSlot> leftWeaponSlot;
    };

    [[nodiscard]] Gen1HandLayout GetGen1HandLayout(
        SkyrimWeaponKind right, SkyrimWeaponKind left, bool hasShield) noexcept;

    // 방어구 한 점의 재질과 담금질이 방어 수치에 주는 몫(결정 584). 방어구가 아니면 1과 0이다.
    struct Gen1ArmourScale
    {
        double material = 1.0;    // 베이스의 방어도, 회피, 에너지 실드에 곱한다
        double qualityPct = 0.0;  // 로컬 옵션까지 더한 수치에 따로 곱한다(PoB의 방어구 품질과 같은 순서)

        bool operator==(const Gen1ArmourScale&) const = default;
    };

    // 전설 등급으로 담금질한 방어구의 품질.
    inline constexpr double kArmourTemperQualityPct = 20.0;

    // 같은 부위의 가장 낮은 재질(철, 생가죽)은 0.9배, 가장 높은 재질(데이드릭, 용비늘)은 1.3배다.
    // 의복은 방어도 등급이 없어 1.1배로 고정한다. 기준 두 값으로 잴 수 없으면 1배다.
    [[nodiscard]] double Gen1ArmourMaterial(Gen1Defence defence, double rating, double lowest, double highest) noexcept;

    struct Gen1EquipmentValues
    {
        double armour = 0;
        double evasion = 0;
        double energyShield = 0;
        double blockChance = 0;
        Gen1WeaponValues weapon;
        DamageRange fire;
        DamageRange cold;
        DamageRange lightning;
        WeaponLocalStats weaponLocal;
    };

    struct Gen1ItemStats
    {
        std::string baseId;
        std::uint32_t itemLevel = 0;
        bool isTracked = false;
        Gen1EquipmentValues base;
        Gen1EquipmentValues local;
        Gen1Requirements requirements;
        PassiveStatTotals global;
    };

    // Uses the tracked item's base and rolls, or the level curve and base implicit minima.
    [[nodiscard]] std::optional<Gen1ItemStats> ComputeGen1ItemStats(
        const Gen1ItemPack& pack, Gen1EquipmentCategory category, std::uint32_t exileLevel,
        const Gen1ItemRecord* tracked = nullptr, const Gen1ArmourScale& scale = {});

    void MergeGen1SocketedJewelStats(const Gen1ItemPack& pack, const PassiveTreeData& tree,
        const PassiveTreeState& state, std::span<const Gen1GearRecord::SocketedJewel> jewels,
        PassiveStatTotals& passives);

    // 결정 384: 세대 1 근접 무기의 패시브 무기 종류("…으로 피해 증가" 등)는 스카이림 폼이 아니라 PoE 베이스를 따른다.
    // 근접 베이스의 태그(mace·sword·axe·dagger)를 StatEngine의 주무기 태그("OneHandMace", "TwoHandMace", "Dagger" 등)로 바꾼다.
    // 근접 계열이 아니거나 무기 종류 태그가 없으면 nullopt(호출자는 스카이림 폼 종류를 그대로 쓴다).
    [[nodiscard]] std::optional<std::string> Gen1MeleeWeaponTag(const Gen1ItemPack& pack, std::string_view baseId);

    // The slot already holds its Skyrim identity and weapon flags.
    void ApplyGen1EquipmentValues(EquippedSlotInput& slot, const Gen1ItemStats& stats,
        const Gen1ItemRecord* tracked);

    [[nodiscard]] std::optional<nlohmann::json> BuildGen1EquipmentPayload(
        const Gen1ItemPack& pack, const Gen1ItemRecord& item, const Gen1ArmourScale& scale = {});
    [[nodiscard]] std::optional<nlohmann::json> BuildGen1EquipmentPayload(
        const Gen1ItemPack& pack, Gen1EquipmentCategory category, std::uint32_t exileLevel,
        const Gen1ArmourScale& scale = {});
}
