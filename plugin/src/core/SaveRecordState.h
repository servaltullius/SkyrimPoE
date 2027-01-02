#pragma once

#include "core/CharmSystem.h"
#include "core/Gen1ItemRecord.h"
#include "core/ItemTypes.h"
#include "core/MapTypes.h"
#include "core/PassiveTreeData.h"
#include "core/Types.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace SkyrimPoE::Core
{
    inline constexpr std::uint8_t kUnassignedSkillSlot = 255;

    // 7단계 P4b(결정 274): 세대 1 CORE v4 입력 배정 배열 순서(고정 7바이트).
    enum class SkillInputSlot : std::uint8_t
    {
        NormalAttack = 0,     // 일반 공격 (S4)
        PowerAttack = 1,      // 강공격 (S5)
        PowerAttackHold = 2,  // 강공격 누르기 (S12)
        BowRelease = 3,       // 활 발사 (S7)
        ComboLeft = 4,        // 포효 키를 누른 채 왼손 공격(파워와 공격 젬, 결정 595)
        ComboRight = 5,       // 포효 키를 누른 채 오른손 공격
        ShoutKey = 6,         // 포효 키 (사용 입력이 있는 S8, S13)
        Count = 7
    };

    inline constexpr std::size_t kSkillInputCount = static_cast<std::size_t>(SkillInputSlot::Count);
    using InputAssignments = std::array<std::uint8_t, kSkillInputCount>;

    [[nodiscard]] constexpr InputAssignments MakeEmptyInputAssignments() noexcept
    {
        InputAssignments assignments{};
        assignments.fill(kUnassignedSkillSlot);
        return assignments;
    }

    [[nodiscard]] constexpr bool IsValidInputSlotByte(std::uint8_t value) noexcept
    {
        return value < kSkillSlotCount || value == kUnassignedSkillSlot;
    }
}

namespace SkyrimPoE::Runtime
{
    struct PersistentState
    {
        std::uint32_t exileLevel = 1;
        std::uint64_t exileXp = 0;
        std::uint32_t unallocatedPassivePoints = 0;
        std::string className;
        bool starterGemsGiven = false;
        bool starterCurrencyGiven = false;  // 4단계: 'ITEM' 헤더에 저장(CORE v2 하위 호환 유지)
        bool starterStage5GemsGiven = false; // 5단계: 'SPRT' v1에 저장(4단계 세이브 업그레이드용)
        std::uint64_t nextGemInstanceId = 1;
        double appliedHealthDelta = 0.0;   // kPermanent 체력 보정 누적치(세이브 왕복 드리프트 방지)
        double appliedMagickaDelta = 0.0;  // kPermanent 매지카 보정 누적치(세이브 왕복 드리프트 방지)
        double appliedSpeedMultDelta = 0.0;       // kTemporary SpeedMult 보정 누적치
        double appliedMagickaRateMultDelta = 0.0; // kTemporary MagickaRateMult 보정 누적치
        std::array<Core::SkillSlot, Core::kSkillSlotCount> slots{};
        Core::PassiveTreeState tree{};

        // 5단계(결정 161~164): 정신력 오라 토글, 논리 10칸 가상 반지2/벨트, 벨트 참, 패시브 주얼 소켓
        std::uint16_t activeAuraMask = 0;
        Core::InventoryItemKey virtualRing2Key{};
        std::uint32_t virtualRing2BaseFormId = 0;
        Core::InventoryItemKey virtualBeltKey{};
        std::uint32_t virtualBeltBaseFormId = 0;
        std::array<Core::CharmSlotState, Core::kMaxCharmSlots> charmSlots{};
        std::unordered_map<std::uint32_t, Core::PoEItemRecord> socketedJewels;

        // 6단계(결정 166): 아틀라스 영구 진행 상태(T1~T16 첫 클리어 +16 패시브, 첫 공물 지급)
        Core::AtlasState atlas{};

        // STRT: v1의 비어 있지 않은 이력은 개체 번호 없이 그대로 보존한다.
        // v2에서는 지급 순서대로 실제 젬 개체 번호를 짝지어 보관한다(판매·소켓 이동 후에도 유지).
        std::vector<std::string> starterGrantedIds;
        std::vector<std::uint64_t> starterInstances;

        // 7단계 P4b(결정 274): 세대 1 CORE v4 입력 배정(칸 번호 0..8, 없음 255). 세대 0·v3에서는 모두 255.
        Core::InputAssignments inputAssignments = Core::MakeEmptyInputAssignments();

        // These v3 records share the co-save with virtual gear and remain inert while their feature gates are off.
        std::vector<Core::Gen1GearRecord::CharmSlot> gen1CharmSlots;
        std::vector<Core::Gen1GearRecord::SocketedJewel> gen1SocketedJewels;

        PersistentState()
        {
            for (std::size_t i = 0; i < slots.size(); ++i) {
                slots[i].slotIndex = static_cast<std::uint8_t>(i);
            }
        }
    };

    struct TrackedGemEntry
    {
        Core::InventoryItemKey key;
        bool isWorld = false;
        Core::GemInstance gem;
        // C-35: TESUniqueIDChangeEvent 싱크에서 폼 조회 없이 event->objectID를 대조하기 위한 런타임 베이스 폼 ID 캐시
        std::uint32_t baseFormId = 0;
        std::string appliedName{};
    };

    struct TrackedItemEntry
    {
        Core::InventoryItemKey key;
        bool isWorld = false;
        Core::PoEItemRecord record;
        std::optional<Core::Gen1ItemRecord> gen1Record = std::nullopt;
        Core::Gen1ItemsRecord::BaseForm gen1BaseForm{};
        std::string appliedName{};
    };

    struct SavedWorldDropEntry
    {
        std::uint32_t dropRefFormId = 0;
        std::uint32_t corpseRefFormId = 0;
        std::uint32_t beamRefFormId = 0;
        std::uint8_t worldDropTier = 2;
    };
}
