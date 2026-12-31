#pragma once

#include "core/CharmSystem.h"
#include "core/CurrencySpend.h"
#include "core/DataPack.h"
#include "core/Gen1ItemRecord.h"
#include "core/ItemData.h"
#include "core/ItemTypes.h"
#include "core/PassiveTree.h"
#include "core/PassiveTreeData.h"
#include "core/StatEngine.h"
#include "core/Types.h"
#include "core/UntrackedCraftingTarget.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core
{
    class Gen1ItemPack;
}

namespace SkyrimPoE::Runtime
{
    struct CraftActionResult
    {
        bool ok = false;
        std::string message;
        RE::FormID resultBaseFormId = 0;
        Core::InventoryItemKey resultKey{};
        Core::PoEItemRecord resultRecord{};
        std::optional<Core::Gen1ItemRecord> resultGen1Record;  // 세대 1 화폐 결과(미리 보기면 적용했을 때의 결과 종류만 뜻함)
        Core::InventoryItemKey returnedJewelKey{};  // 교체로 가방에 돌아간 기존 주얼
    };

    struct JewelGrantResult
    {
        Core::JewelDelivery delivery = Core::JewelDelivery::Unchanged;
        CraftActionResult action;
    };

    inline constexpr char kIncompatibleJewel[] = "이 팩과 맞지 않는 주얼(효과 없음)";
    inline constexpr char kMissingBagJewel[] = "가방에서 해당 주얼을 찾지 못했습니다. 트리에 장착했다면 먼저 빼야 합니다.";

    struct PlayerBagItemEntry
    {
        RE::FormID baseFormId = 0;
        std::uint16_t uniqueId = 0;  // 0이면 미추적 일반 스택 아이템
        std::int32_t count = 1;
        double temperHealth = 1.0;  // 번호 없는 가방 개체는 화폐를 쓸 때 고를 개체의 값
        bool equipped = false;
        bool isVirtualEquipped = false;  // 가상 반지2 또는 가상 벨트 장착 여부
        std::string displayName;
        Core::EquipSlot equipSlot = Core::EquipSlot::MainHand;
        Core::TokenSlotGroup slotGroup = Core::TokenSlotGroup::OneHandWeapon;
        Core::DefenseSubtype defenseSubtype = Core::DefenseSubtype::None;
        bool isAmulet = false;
        std::uint8_t jewelColor = 0;
        std::string weaponTag;
        bool hasPoERecord = false;
        Core::PoEItemRecord record{};
    };

    struct PlayerTokenStackEntry
    {
        RE::FormID localFormId = 0;
        std::uint8_t tier = 1;
        Core::ItemRarity rarity = Core::ItemRarity::Magic;
        Core::TokenSlotGroup slotGroup = Core::TokenSlotGroup::OneHandWeapon;
        bool isUniqueToken = false;
        std::int32_t count = 0;
        std::string displayName;
    };

    // 결정 16, 152, 157, 158, 161~164, 통합 설계서 17장:
    // 모든 감정·오브 제작·젬 소켓 확장·후회의 오브 회수·가상 장착·참·주얼·오라 토글을
    // 주 갱신 스레드 + RunSerializedTransaction 안에서 원자적으로 수행한다(검증 통과 후에만 차감, 실패 시 롤백).
    class CraftingRuntime
    {
    public:
        static void Initialize(
            const Core::ItemData* itemData,
            const Core::DataPack* dataPack,
            const Core::PassiveTreeData* treeData,
            const Core::Config* config,
            Core::CharmSystem* charmSystem = nullptr,
            Core::StatEngine* statEngine = nullptr,
            const Core::Gen1ItemPack* gen1ItemPack = nullptr);

        // 화폐·토큰·5단계 아이템 인벤토리 헬퍼(주 갱신 스레드 전용)
        [[nodiscard]] static std::int32_t CountCurrency(RE::TESObjectREFR* owner, Core::CurrencyKind kind);
        [[nodiscard]] static std::array<std::int32_t, Core::kCurrencyKindCount> CountAllCurrencies(RE::TESObjectREFR* owner);
        [[nodiscard]] static std::int32_t CountUniqueTokens(RE::TESObjectREFR* owner);
        [[nodiscard]] static std::array<std::int32_t, Core::kCharmKindCount> CountAllCharms(RE::TESObjectREFR* owner);
        // Main thread, inside the caller's serialized transaction. A valid key owns one ITEM v3 record.
        [[nodiscard]] static JewelGrantResult GiveGen1Jewel(RE::PlayerCharacter* owner,
            const Core::Gen1ItemRecord& item);
        static CraftActionResult IdentifyJewel(RE::FormID formId);
        static bool GrantCurrency(RE::TESObjectREFR* owner, Core::CurrencyKind kind, std::int32_t count);

        // 시작 화폐 지급 목록(GiveStarterCurrency와 AutoTest가 같은 표를 쓴다)
        struct StarterCurrencyGrant
        {
            Core::CurrencyKind kind;
            std::int32_t count;
        };
        [[nodiscard]] static std::span<const StarterCurrencyGrant> StarterCurrencyGrants() noexcept;
        static bool ConsumeCurrency(RE::TESObjectREFR* owner, Core::CurrencyKind kind, std::int32_t count);
        static bool GrantToken(
            RE::TESObjectREFR* owner,
            std::uint8_t tier,
            Core::ItemRarity rarity,
            Core::TokenSlotGroup slotGroup,
            std::int32_t count);
        static bool GrantUniqueToken(RE::TESObjectREFR* owner, std::int32_t count);
        static bool GrantJewel(RE::TESObjectREFR* owner, std::uint8_t jewelColor, std::int32_t count);
        static bool GrantCharm(RE::TESObjectREFR* owner, Core::CharmKind kind, std::int32_t count);
        static bool GrantBeltBase(RE::TESObjectREFR* owner, RE::FormID localBeltFormId, std::int32_t count);
        static std::size_t GiveStarterCurrency(RE::PlayerCharacter* player);

        // 플레이어 가방 내 제작 가능 장비(WEAP/ARMO/벨트/주얼) 및 보유 봉인 토큰 스택 열거(주 갱신 스레드 전용)
        [[nodiscard]] static std::vector<PlayerBagItemEntry> ListPlayerCraftableItems(RE::PlayerCharacter* player);
        [[nodiscard]] static std::vector<PlayerTokenStackEntry> ListPlayerTokens(RE::PlayerCharacter* player);
        // 세대 1의 감정 준비 검사를 가방 UI와 실제 거래에서 공유한다. 빈 문자열이면 감정 가능.
        [[nodiscard]] static std::string_view IdentifyTokenDisabledReason(
            RE::PlayerCharacter* player, const PlayerTokenStackEntry& token);

        // --- 원자 거래(주 갱신 스레드 전용) ---
        [[nodiscard]] static CraftActionResult IdentifyToken(
            std::uint8_t tier,
            Core::ItemRarity rarity,
            Core::TokenSlotGroup slotGroup);

        // 5단계(결정 164): 고유 봉인 토큰 + 감정 주문서로 16종 PoE1 고유 아이템 중 1종 감정(forcedUniqueId 비우면 랜덤)
        [[nodiscard]] static CraftActionResult IdentifyUniqueToken(std::string_view forcedUniqueId = {});

        // P5-3(결정 350·358, P5 계획 4.7·12.3 D1~D3): 세대 1 화폐(콘텐츠 ID)를 장비 한 개에 쓴다.
        // uniqueId 0이면 미추적 장비(처음 쓰면 곡선 베이스·유배자 레벨로 기록을 만듦). pool은 그때 어느 묶음에서 고를지 정한다.
        // equippedSlot이 있으면 착용 개체만 대상으로 삼는다(무기는 그 손). 없으면 가방으로 넘어가지 않고 거절한다(결정 450·451).
        // 장비 탭의 요청(Bag, Worn)은 주인이 플레이어가 아니고 장부에 없는 고유 번호를 단 개체도 미추적으로 본다(결정 451·568).
        // dryRun이면 판정만 하고 화폐·장비·기록을 바꾸지 않는다(UI 미리 보기). 적용과 같은 판정 함수를 쓴다.
        [[nodiscard]] static CraftActionResult ApplyGen1CurrencyToItem(
            std::string_view currencyId,
            RE::FormID baseFormId,
            std::uint16_t uniqueId,
            Core::UntrackedCraftingPool pool = Core::UntrackedCraftingPool::Unnumbered,
            bool dryRun = false,
            std::optional<Core::EquipSlot> equippedSlot = std::nullopt);

        [[nodiscard]] static CraftActionResult ApplyOrbToItem(
            Core::CurrencyKind orb,
            RE::FormID baseFormId,
            std::uint16_t uniqueId,
            bool preferEquipped = false);

        // P5-3(결정 270, P5 계획 4.7 D4): 세대 1 쥬얼러 오브(하위·상위·완벽 → 보조 소켓 3·4·5).
        // 대상은 bagGemKey가 유효하면 가방의 추적 스킬 젬, 아니면 slotIndex 칸의 루트 젬(childInstanceId 0) 또는
        // 메타에 담긴 젬(childInstanceId, 거절용으로만 받음). dryRun이면 판정만 한다.
        [[nodiscard]] static CraftActionResult ApplyGen1JewellerToGem(
            std::string_view currencyId,
            std::uint8_t slotIndex,
            std::uint64_t childInstanceId,
            Core::InventoryItemKey bagGemKey,
            bool dryRun = false);

        // slotIndex의 주 젬 또는 발동 젬 내부 주문 젬(triggeredSpellInstanceId != 0)에 쥬얼러 오브 적용
        [[nodiscard]] static CraftActionResult ApplyJewellerToGem(
            std::uint8_t slotIndex,
            std::uint64_t triggeredSpellInstanceId = 0);

        // 5단계(결정 161~164): 가상 반지2·벨트 장착, 참 장착/탈착, 패시브 주얼 소켓, 정신력 오라 토글
        [[nodiscard]] static CraftActionResult EquipVirtualRing2(RE::FormID baseFormId, std::uint16_t uniqueId);
        [[nodiscard]] static CraftActionResult UnequipVirtualRing2();
        [[nodiscard]] static CraftActionResult EquipVirtualBelt(RE::FormID baseFormId, std::uint16_t uniqueId);
        [[nodiscard]] static CraftActionResult UnequipVirtualBelt();
        [[nodiscard]] static CraftActionResult EquipCharm(std::uint8_t slotIndex, Core::CharmKind kind);
        [[nodiscard]] static CraftActionResult UnequipCharm(std::uint8_t slotIndex);
        [[nodiscard]] static CraftActionResult EquipGen1Charm(std::uint8_t slotIndex, std::string_view charmId);
        [[nodiscard]] static CraftActionResult UnequipGen1Charm(std::uint8_t slotIndex);
        static void SyncGen1CharmSlots(RE::PlayerCharacter* player, std::uint8_t unlockedSlots);
        // 호출자가 직렬 거래 안에서 장착 기록의 제거까지 맡는다.
        static bool ReturnGen1CharmToInventory(RE::PlayerCharacter* player, std::string_view charmId);
        [[nodiscard]] static CraftActionResult SocketPassiveJewel(
            std::uint32_t nodeId,
            RE::FormID baseFormId,
            std::uint16_t uniqueId);
        [[nodiscard]] static CraftActionResult UnsocketPassiveJewel(std::uint32_t nodeId);
        [[nodiscard]] static CraftActionResult ToggleAuraSlot(std::uint8_t slotIndex);

        // 후회의 오브 연동 패시브 트리 회수/마스터리 교체(FreePassiveRefund=true면 비용 0, 소켓 주얼 자동 반환)
        [[nodiscard]] static Core::PassiveTreeOpResult RefundPassiveNodeWithRegret(std::uint32_t nodeId,
            Core::InventoryItemKey* returnedKey = nullptr, std::optional<std::uint32_t> expectedCost = std::nullopt);
        [[nodiscard]] static Core::PassiveTreeOpResult RefundAllPassivesWithRegret(
            bool ascendancyOnly, std::optional<std::uint32_t> expectedCost = std::nullopt);
        [[nodiscard]] static Core::PassiveTreeOpResult SelectMasteryWithRegret(
            std::uint32_t masteryNodeId,
            std::uint32_t effectId);

        // 결정 259(B0): 주얼 장착 세대 1 게이트 거절 누적 카운터.
        struct GateStats
        {
            std::uint64_t jewelSocketGateRejections = 0;
        };
        [[nodiscard]] static GateStats GetGateStatsForTest() noexcept;
    };
}
