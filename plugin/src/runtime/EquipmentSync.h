#pragma once

#include "core/CharmSystem.h"
#include "core/Gen1ItemStats.h"
#include "core/ItemData.h"
#include "core/ItemTypes.h"
#include "core/Types.h"
#include "core/WeaponClass.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace SkyrimPoE::Runtime
{
    struct EquippedSlotMeta
    {
        bool occupied = false;
        std::uint32_t baseFormId = 0;
        Core::InventoryItemKey key{};
        std::string displayName;
        Core::TokenSlotGroup slotGroup = Core::TokenSlotGroup::OneHandWeapon;
        Core::DefenseSubtype defenseSubtype = Core::DefenseSubtype::None;
        bool isAmulet = false;
        std::string weaponTag;
        bool hasPoERecord = false;
        Core::PoEItemRecord record{};
        std::optional<Core::Gen1ItemRecord> gen1Record;
        std::optional<Core::Gen1EquipmentCategory> gen1Category;
        Core::Gen1ArmourScale gen1ArmourScale;
    };

    struct EquippedStatsSnapshot
    {
        std::array<Core::EquippedSlotInput, Core::kEquipSlotCount> slots{};
        std::array<Core::PassiveStatTotals, Core::kEquipSlotCount> gen1Passives{};
        std::array<Core::WeaponLocalStats, Core::kEquipSlotCount> gen1WeaponLocal{};
        std::string mainWeaponTag;
        std::string offWeaponTag;
        Core::WeaponClassification mainHand;  // 세대 1: 오른손 무기 분류(전령의 무기 요구)
        bool offHandAxe = false;
    };

    // 결정 156, 162, 검수 C5/M3:
    // 플레이어가 착용한 WEAP/ARMO(물리 8칸)와 가상 반지2·벨트(논리 2칸)를 논리 10칸으로 단일 귀속한다.
    // SaveLoad::SyncStateToStatEngine()이 GetCurrentGearSnapshot()을 병합하는 단일 조합 지점을 사용한다.
    class EquipmentSync
    {
    public:
        static void Initialize(const Core::ItemData* itemData, Core::CharmSystem* charmSystem = nullptr,
            const Core::Gen1ItemPack* gen1Items = nullptr);
        // 세대 1 아이템 팩(세대 0이면 nullptr). AutoTest가 기대값을 같은 팩으로 계산할 때 쓴다.
        [[nodiscard]] static const Core::Gen1ItemPack* Gen1Items() noexcept;

        // 방어구·무기 분류 공용 헬퍼(UiBridge·CraftingRuntime 공용)
        [[nodiscard]] static std::optional<Core::EquipSlot> ClassifyArmorEquipSlot(const RE::TESObjectARMO* armor) noexcept;
        [[nodiscard]] static Core::TokenSlotGroup EquipSlotToTokenGroup(Core::EquipSlot slot, bool isTwoHandedWeapon) noexcept;
        [[nodiscard]] static Core::DefenseSubtype ClassifyDefenseSubtype(const RE::TESObjectARMO* armor) noexcept;
        [[nodiscard]] static std::string ClassifyWeaponTag(const RE::TESObjectWEAP* weapon);
        [[nodiscard]] static Core::WeaponClassification ClassifyWeapon(const RE::TESObjectWEAP* weapon);
        // 손에 든 것의 무기 분류. 빈손은 맨손, 주문·방패·횃불은 무기 아님.
        [[nodiscard]] static Core::WeaponClassification ClassifyHeldWeapon(
            RE::PlayerCharacter* player, bool leftHand, RE::FormID* weaponFormId = nullptr);
        [[nodiscard]] static bool IsTwoHandedWeapon(const RE::TESObjectWEAP* weapon) noexcept;
        [[nodiscard]] static std::optional<Core::Gen1EquipmentCategory> ClassifyGen1Equipment(
            const RE::TESBoundObject* baseObj);
        // 담금질 정도(ExtraHealth). 담금질하지 않았으면 1.0, 전설 등급은 1.6이다.
        [[nodiscard]] static double TemperHealth(const RE::ExtraDataList* extra) noexcept;
        // 이 방어구의 재질 배율과 담금질 품질(결정 584). 방어구가 아니면 수치를 바꾸지 않는 값이다.
        [[nodiscard]] static Core::Gen1ArmourScale ArmourScale(const RE::TESBoundObject* baseObj, double temperHealth);
        // 장비 탭이 그릴 그림의 종류(결정 571). 분류하지 못한 폼이면 빈 문자열이다.
        [[nodiscard]] static std::string EquipmentArt(RE::FormID baseFormId);

        // 개별 장비 1건(착용 또는 가방)의 EquippedSlotInput 산출
        [[nodiscard]] static Core::EquippedSlotInput BuildSlotInput(
            RE::TESBoundObject* baseObj,
            const Core::PoEItemRecord* poeRecord,
            std::uint32_t exileLevel,
            const Core::ItemData& itemData);

        // 주 갱신 스레드 전용: 플레이어 착용 장비 재스캔 후 SaveLoad::SyncStateToStatEngine 호출
        [[nodiscard]] static bool MatchesRangedEffects(RE::PlayerCharacter* player, RE::FormID weapon, const Core::WeaponLocalStats& local, Core::InventoryItemKey* matchedKey = nullptr);
        static void MarkDirty() noexcept;
        static void FlushIfDirty();
        static void RefreshFromPlayerNow();

        // 스레드 안전 스냅샷 조회(SaveLoad::BuildLayer1FromState 및 UiBridge용)
        [[nodiscard]] static std::array<Core::EquippedSlotInput, Core::kEquipSlotCount> GetCurrentGearSnapshot();
        [[nodiscard]] static EquippedStatsSnapshot GetCurrentEquipment();
        // 오른손·왼손의 착용 개체 키. 같은 베이스 무기나 방패를 바꾼 경우도 구분한다.
        [[nodiscard]] static std::array<Core::InventoryItemKey, 2> GetCurrentHandKeys();
        [[nodiscard]] static std::array<EquippedSlotMeta, Core::kEquipSlotCount> GetCurrentGearMeta();
        static void Clear();
    };
}
