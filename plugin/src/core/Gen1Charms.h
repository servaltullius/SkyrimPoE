#pragma once

#include "core/CharmSystem.h"
#include "core/Gen1ItemPack.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core
{
    class Gen1CharmSystem
    {
    public:
        using CharmSlot = Gen1GearRecord::CharmSlot;
        using GateStats = CharmSystem::GateStats;

        struct SlotView
        {
            std::string charmId;
            double charges = 0.0;
            std::uint32_t chargesMax = 0;
            double remainingSec = 0.0;
            bool unlocked = false;
        };

        // 팩은 이 객체보다 오래 살아야 하며, 메서드 호출 중에는 변경되지 않아야 한다.
        explicit Gen1CharmSystem(const Gen1ItemPack* pack) noexcept : pack_(pack) {}

        // GEAR의 장착 기록을 복원한다. 활성 타이머는 ResetOnRevert에서 초기화한다.
        void SetSlots(std::span<const CharmSlot> slots, std::size_t unlockedSlots);
        void SetUnlockedSlots(std::size_t unlockedSlots);
        void ResetOnRevert();

        // 비어 있지 않은 칸을 칸 번호 순으로 반환한다. 잠긴 칸의 기록도 포함한다.
        [[nodiscard]] std::vector<CharmSlot> Slots() const;
        [[nodiscard]] std::array<SlotView, kMaxGen1CharmSlots> SlotViews() const;

        bool EquipCharm(std::size_t slotIndex, std::string_view charmId);
        bool UnequipCharm(std::size_t slotIndex);

        bool TryTrigger(Gen1CharmTrigger trigger);
        void OnKillRecharge(MonsterRarity rarity, bool isBoss, bool isDragon);
        // 버프가 하나라도 만료되면 true를 반환한다.
        bool Tick(double deltaSec, bool gamePaused);

        [[nodiscard]] CharmActiveBonuses ComputeActiveBonuses() const;
        [[nodiscard]] GateStats GetGateStatsForTest() const;

    private:
        [[nodiscard]] const Gen1CharmDefinition* FindCharm(std::string_view charmId) const noexcept;

        const Gen1ItemPack* const pack_;
        mutable std::mutex mutex_;
        std::array<CharmSlot, kMaxGen1CharmSlots> slots_{};
        std::size_t unlockedSlots_ = 0;
        std::map<std::string, double, std::less<>> activeTimers_;
        GateStats gateStats_{};
    };
}
