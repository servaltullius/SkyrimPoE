#pragma once

#include "core/UncutGems.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Runtime
{
    struct UncutGemStack
    {
        Core::UncutGemSpec spec;
        std::string contentId;
        std::string name;
        std::int32_t count = 0;
    };

    // 결정 268, 계획 4.3: 미가공 젬(MISC 42폼)을 플레이어 인벤토리에 잇는다. 모두 주 갱신 스레드 전용이다.
    // 거래 성공·실패는 core(UncutGems)가 폼별 수량과 장부로 판정하고, 이 층은 엔진 조작과 상태 반영만 한다.
    class UncutGemRuntime
    {
    public:
        // 가방에 있는 미가공 젬 묶음(0개는 뺌), 콘텐츠 ID 순서.
        [[nodiscard]] static std::vector<UncutGemStack> ListPlayerUncutGems(RE::PlayerCharacter* player);

        // 시험 지급용: 미가공 젬 count개를 넣고 실제로 늘어난 수를 돌려준다.
        static std::int32_t GiveUncutGems(RE::PlayerCharacter* player, Core::UncutGemSpec spec, std::int32_t count);

        // 레벨 올리기 사전 판정(화면 목록용). 실물은 건드리지 않는다.
        [[nodiscard]] static Core::UncutGemEligibility CanLevelUp(
            RE::PlayerCharacter* player,
            const std::array<Core::SkillSlot, Core::kSkillSlotCount>& slots,
            Core::UncutGemSpec spec,
            const Core::GemUpgradeTarget& target,
            const Core::DataPack& pack);

        // 새기기·레벨 올리기 거래. SaveLoad::RunSerializedTransaction 한 번 안에서 상태 사본으로 실행하고,
        // 성공하면 칸과 다음 인스턴스 번호를, 실패해도 다음 인스턴스 번호는 반영한다(번호 중복 방지).
        // 호출자는 성공 뒤 계산 엔진과 대리 주문을 다시 맞춘다.
        [[nodiscard]] static Core::UncutGemTransactionResult Engrave(
            RE::PlayerCharacter* player, Core::UncutGemSpec spec, std::string_view gemId, const Core::DataPack& pack);
        [[nodiscard]] static Core::UncutGemTransactionResult LevelUp(
            RE::PlayerCharacter* player, Core::UncutGemSpec spec, const Core::GemUpgradeTarget& target,
            const Core::DataPack& pack);
    };
}
