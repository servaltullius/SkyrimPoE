#pragma once

#include <cstdint>
#include <string_view>

namespace SkyrimPoE::Core
{
    // 설치된 패키지의 콘텐츠 세대로 정해지는 기능(7단계 G1, 결정 239·244·245·248·249).
    // 새 생성 경로를 제어한다. 경험치·보류 중인 구판 드롭 반환·지도 탈출·안전 제거·트리 회수는 허용한다.
    struct ContentFeatures
    {
        bool itemDrops = true;         // 처치 전리품
        bool identification = true;    // 봉인 토큰 감정
        bool crafting = true;          // 화폐·쥬얼러·가상 칸 장착
        bool virtualSlots = true;      // 가상 반지2·벨트 장착(crafting과 함께 봄, 결정 385)
        bool equipmentStats = true;    // 장비의 PoE 수치
        bool mapDrops = true;          // 지도 아이템과 공물 지급
        bool mapItemCrafting = true;   // 웨이스톤 어픽스와 제작이 준비된 세대
        bool poe1DualWieldBonus = true; // PoE1 쌍수 공격 속도와 막기
        bool mapEntry = true;          // 새 지도 입장·결투장·재입장(탈출·포기·귀환·안전 제거는 허용)
        bool charms = true;            // 참의 발동·충전·효과
        bool monsterPromotion = true;  // 자연 승격 추첨(결정 245)
        bool jewelSocketing = true;    // 패시브 주얼 장착(회수는 허용, 결정 249)
        bool starterCurrency = true;   // PoE1 시작 화폐(결정 240)
    };

    [[nodiscard]] constexpr ContentFeatures ContentFeaturesFor(std::uint32_t packageGeneration) noexcept
    {
        if (packageGeneration == 0) {
            return {};
        }
        return {
            .itemDrops = true,
            .identification = true,
            .crafting = true,  // P5-3(결정 362): 세대 1 화폐·쥬얼러
            .virtualSlots = true,  // P5-4(결정 385): 세대 1 벨트·반지2
            .equipmentStats = true,
            .mapDrops = true,
            .mapItemCrafting = false,
            .poe1DualWieldBonus = false,
            .mapEntry = true,
            .charms = true,  // P5-4(결정 362): 세대 1 호신부
            .monsterPromotion = false,
            .jewelSocketing = true,
            .starterCurrency = false,
        };
    }

    [[nodiscard]] constexpr bool AllowsGearCommand(ContentFeatures features, std::string_view command) noexcept
    {
        if (command.starts_with("gearUnequip")) {
            return true;
        }
        if (command == "gearIdentifyJewel" || command == "gearIdentifyToken" || command == "gearIdentifyUnique") {
            return features.identification;
        }
        // 참 장착은 제작이 아니라 참 기능을 따른다(결정 362·370). 회수(gearUnequipCharm)는 위에서 늘 허용.
        if (command == "gearEquipCharm" || command == "gearEquipGen1Charm") {
            return features.charms;
        }
        // 가상 반지2·벨트 장착은 제작과 가상 칸 기능이 함께 켜졌을 때만(결정 385). 벗기는 위에서 늘 허용.
        if (command == "gearEquipRing2" || command == "gearEquipBelt") {
            return features.crafting && features.virtualSlots;
        }
        return features.crafting;
    }

    // 지도 아이템에 화폐를 쓰는 것은 제작과 지도 기능(드롭 또는 입장)이 함께 켜졌을 때만(결정 362).
    // 제작 실행(CraftingRuntime)과 UI의 적용 가능 표시(UiBridge)가 같은 판정을 쓴다.
    [[nodiscard]] constexpr bool AllowsMapItemCrafting(ContentFeatures features) noexcept
    {
        return features.crafting && features.mapItemCrafting && (features.mapDrops || features.mapEntry);
    }

    // 콘텐츠 검사가 통과한 뒤 main이 한 번 정한다. 정하기 전(단위 시험 포함)은 세대 0이다.
    void SetActiveContentGeneration(std::uint32_t packageGeneration) noexcept;
    [[nodiscard]] std::uint32_t ActiveContentGeneration() noexcept;
    [[nodiscard]] ContentFeatures ActiveContentFeatures() noexcept;

    // 같은 스레드에서 실행되는 단위 시험에 한해 기능 값을 임시로 바꾼다.
    class ScopedContentFeaturesForTest
    {
    public:
        explicit ScopedContentFeaturesForTest(ContentFeatures features) noexcept;
        ~ScopedContentFeaturesForTest();
        ScopedContentFeaturesForTest(const ScopedContentFeaturesForTest&) = delete;
        ScopedContentFeaturesForTest& operator=(const ScopedContentFeaturesForTest&) = delete;

    private:
        ContentFeatures features_;
        const ContentFeatures* previous_;
    };
}
