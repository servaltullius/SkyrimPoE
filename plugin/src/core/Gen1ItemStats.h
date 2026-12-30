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
        const Gen1ItemRecord* tracked = nullptr);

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
        const Gen1ItemPack& pack, const Gen1ItemRecord& item);
    [[nodiscard]] std::optional<nlohmann::json> BuildGen1EquipmentPayload(
        const Gen1ItemPack& pack, Gen1EquipmentCategory category, std::uint32_t exileLevel);
}
