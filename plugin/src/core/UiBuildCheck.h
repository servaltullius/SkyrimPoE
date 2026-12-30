#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>

namespace SkyrimPoE::Core::UiBuildCheck
{
    // 2(P4b-1, 결정 268): 미가공 젬 명령(uncutEngrave·uncutLevelUp)과 패널의 gemGeneration·uncutGems.
    // 3(P4b-3 작업 순서 6): 메타 젬에 원본 주문을 담는 bindNativeSpellInMeta 명령과 패널의 칸별 meta·buff·powerSlot,
    //   원본 주문의 metaChecks·metaSlots, 인벤토리의 metaBlock, 스킬 탭 실시간 갱신(poeUpdateSkillRuntime).
    // 4(P5-2, 7단계-P5-계획 4.15): 패널의 gen1Gear(장착 칸·감정한 가방 장비·봉인 토큰·감정 주문서 수, 아이템의 local 수치)와
    //   감정만 켜진 장비 탭(gearIdentifyToken), 참 장착 게이트 분리(gearEquipCharm은 charms를 따름).
    // 5(P3): treeAllocatePath.choices는 새로 만나는 부모별 선택, tree.choiceSelections는 서버 확정 상태.
    // 6: 시작 젬 선택·연결을 분리한다. 이전 화면은 자동 지급 중단을 설명하지 못한다.
    // 7(결정 556): 패널의 hudLayout(키 이름 포함), 화면 배치를 저장하는 saveHudLayout, HUD 뷰의 poeSetHudLayout.
    // 8(결정 571): 장비 줄의 art, 화폐의 minModLevel, 호신부의 baseFormId, 게임이 찍은 장비 3D 그림(poeUpdateGearPictures), 보이는 장비를 알리는 gearShown.
    inline constexpr std::uint64_t kUiProtocolVersion = 8;

    enum class OperationKind { ReadOnly, StateChanging };

    inline constexpr std::pair<std::string_view, OperationKind> kOperations[] = {
        { "close", OperationKind::ReadOnly },
        { "refresh", OperationKind::ReadOnly },
        { "treeSearchFocus", OperationKind::ReadOnly },
        { "gearShown", OperationKind::ReadOnly },
        { "switchTab", OperationKind::ReadOnly },
        { "saveHudLayout", OperationKind::StateChanging },
        { "equip", OperationKind::StateChanging },
        { "bindNativeSpell", OperationKind::StateChanging },
        { "bindNativeSpellInMeta", OperationKind::StateChanging },
        { "bindNativeAttack", OperationKind::StateChanging },
        { "assignInput", OperationKind::StateChanging },
        { "clearInput", OperationKind::StateChanging },
        { "unequip", OperationKind::StateChanging },
        { "socket", OperationKind::StateChanging },
        { "setBowSupports", OperationKind::StateChanging },
        { "claimStarter", OperationKind::StateChanging },
        { "linkStarter", OperationKind::StateChanging },
        { "unsocket", OperationKind::StateChanging },
        { "link", OperationKind::StateChanging },
        { "toggleAura", OperationKind::StateChanging },
        { "uncutEngrave", OperationKind::StateChanging },
        { "uncutLevelUp", OperationKind::StateChanging },
        { "treeAllocatePath", OperationKind::StateChanging },
        { "treeToggleGrantedSkill", OperationKind::StateChanging },
        { "treeSetAttribute", OperationKind::StateChanging },
        { "treeRefundNode", OperationKind::StateChanging },
        { "treeRefundAll", OperationKind::StateChanging },
        { "treeSelectClass", OperationKind::StateChanging },
        { "treeSelectAscendancy", OperationKind::StateChanging },
        { "treeClearAscendancy", OperationKind::StateChanging },
        { "treeSelectMastery", OperationKind::StateChanging },
        { "treeSocketJewel", OperationKind::StateChanging },
        { "treeUnsocketJewel", OperationKind::StateChanging },
        { "gearIdentifyToken", OperationKind::StateChanging },
        { "gearIdentifyUnique", OperationKind::StateChanging },
        { "gearApplyOrb", OperationKind::StateChanging },
        { "gearApplyJeweller", OperationKind::StateChanging },
        { "gearEquipRing2", OperationKind::StateChanging },
        { "gearUnequipRing2", OperationKind::StateChanging },
        { "gearEquipBelt", OperationKind::StateChanging },
        { "gearUnequipBelt", OperationKind::StateChanging },
        { "gearEquipCharm", OperationKind::StateChanging },
        { "gearUnequipCharm", OperationKind::StateChanging },
        { "mapOpen", OperationKind::StateChanging },
        { "mapOpenArena4", OperationKind::StateChanging },
        { "mapReenter", OperationKind::StateChanging },
        { "mapReturnPortal", OperationKind::StateChanging },
        { "mapAbandon", OperationKind::StateChanging },
        { "mapSafeEscape", OperationKind::StateChanging },
        { "mapSafeUninstall", OperationKind::StateChanging },
    };

    [[nodiscard]] constexpr OperationKind ClassifyOperation(std::string_view op) noexcept
    {
        for (const auto& [name, kind] : kOperations) {
            if (op == name) {
                return kind;
            }
        }
        return OperationKind::StateChanging;
    }

    struct Result
    {
        bool match;
        std::string_view reason;
    };

    [[nodiscard]] constexpr Result Evaluate(
        std::string_view receivedBuildId,
        std::optional<std::uint64_t> receivedProtocol,
        std::string_view expectedBuildId,
        std::uint64_t expectedProtocol) noexcept
    {
        if (expectedBuildId.empty()) {
            return { false, "DLL build ID is unavailable" };
        }
        if (receivedBuildId.empty()) {
            return { false, "UI build ID is missing or invalid" };
        }
        if (receivedBuildId != expectedBuildId) {
            return { false, "build ID mismatch" };
        }
        if (!receivedProtocol) {
            return { false, "UI protocol is missing or invalid" };
        }
        if (*receivedProtocol != expectedProtocol) {
            return { false, "UI protocol mismatch" };
        }
        return { true, {} };
    }
}
