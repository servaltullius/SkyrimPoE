#pragma once

#include "core/Gen1ItemPack.h"
#include "core/ItemTypes.h"
#include "core/PassiveStatParser.h"
#include "core/WeaponClass.h"

#include <nlohmann/json.hpp>

namespace SkyrimPoE::Core
{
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
        double critDamageBonusPct = 0;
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

    // The slot already holds its Skyrim identity and weapon flags.
    void ApplyGen1EquipmentValues(EquippedSlotInput& slot, const Gen1ItemStats& stats,
        const Gen1ItemRecord* tracked);

    [[nodiscard]] std::optional<nlohmann::json> BuildGen1EquipmentPayload(
        const Gen1ItemPack& pack, const Gen1ItemRecord& item);
    [[nodiscard]] std::optional<nlohmann::json> BuildGen1EquipmentPayload(
        const Gen1ItemPack& pack, Gen1EquipmentCategory category, std::uint32_t exileLevel);
}
