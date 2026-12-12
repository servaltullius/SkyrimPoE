#pragma once

#include "core/GemTransaction.h"

namespace SkyrimPoE::Core
{
    // 세대 1의 원본 활 빠른 비교에 쓰는 두 젬. 다른 소켓은 선택·반환 대상이 아니다.
    inline constexpr std::array<std::string_view, 2> kBowSupports{ "sup.Multishot1", "sup.Pierce1" };

    struct BowSupportSource
    {
        InventoryItemKey key;   // 0/0이면 추적 전 스택
        std::uint64_t instanceId{};
    };
    using BowSupportBag = std::array<std::optional<BowSupportSource>, kBowSupports.size()>;

    struct BowSupportOption
    {
        std::string reason;
        unsigned arrows{}, pierces{};
        double first{}, afterPierce{};
    };

    struct BowSupportMenu
    {
        unsigned current{};
        std::string revision;
        std::array<BowSupportOption, 4> options;
    };

    [[nodiscard]] BowSupportMenu CompareBowSupports(const SkillSlot& slot, const BowSupportBag& bag,
        const DataPack& pack, const StatSnapshot* requirements, std::uint64_t generation);

    // UI가 보낸 대상 개체나 계산값을 적용하지 않고, 주 갱신 시점의 자료로 다시 판정한다.
    GemTransactionResult ApplyBowSupports(std::array<SkillSlot, kSkillSlotCount>& slots, std::uint8_t index,
        std::uint64_t& nextId, const BowSupportBag& bag, const DataPack& pack, const StatSnapshot* requirements,
        std::uint64_t generation, std::string_view revision, unsigned selection, IGemInventoryAdapter& inventory);
}
