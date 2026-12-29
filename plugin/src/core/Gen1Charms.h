#pragma once

#include "core/CharmSystem.h"
#include "core/Gen1ItemPack.h"
#include "core/PassiveStatParser.h"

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
            double chargesUsed = 0.0;
            double durationSec = 0.0;
            double remainingSec = 0.0;
            bool unlocked = false;
        };

        // 지금 걸려 있는 효과. 같은 호신부가 여러 칸에 있어도 하나이고, 칸에서 빼도 끝날 때까지 남는다.
        struct ActiveEffect
        {
            std::string charmId;
            double value = 0.0;         // 효과 증가까지 곱한 값
            double remainingSec = 0.0;  // 실제로 남은 시간. 끝나지 않으면 0

            [[nodiscard]] bool operator==(const ActiveEffect&) const noexcept = default;
        };

        // 팩은 이 객체보다 오래 살아야 하며, 메서드 호출 중에는 변경되지 않아야 한다.
        explicit Gen1CharmSystem(const Gen1ItemPack* pack) noexcept : pack_(pack) {}

        // GEAR의 장착 기록을 복원한다. 활성 타이머는 ResetOnRevert에서 초기화한다.
        void SetSlots(std::span<const CharmSlot> slots, std::size_t unlockedSlots);
        void SetUnlockedSlots(std::size_t unlockedSlots);
        [[nodiscard]] std::size_t UnlockedSlots() const;
        void SetPassives(const PassiveStatTotals& passives);
        void ResetOnRevert();

        // 비어 있지 않은 칸을 칸 번호 순으로 반환한다. 잠긴 칸의 기록도 포함한다.
        [[nodiscard]] std::vector<CharmSlot> Slots() const;
        [[nodiscard]] std::array<SlotView, kMaxGen1CharmSlots> SlotViews() const;

        bool EquipCharm(std::size_t slotIndex, std::string_view charmId);
        bool UnequipCharm(std::size_t slotIndex);

        bool TryTrigger(Gen1CharmTrigger trigger, double freeUseRollPct = 100.0, double anotherRollPct = 100.0,
            bool* usedAnother = nullptr);
        void OnKillRecharge(MonsterRarity rarity, bool isBoss, bool isDragon);
        // 버프가 하나라도 만료되면 true를 반환한다.
        bool Tick(double deltaSec, bool gamePaused);

        [[nodiscard]] CharmActiveBonuses ComputeActiveBonuses() const;
        [[nodiscard]] std::vector<ActiveEffect> ActiveEffects() const;
        [[nodiscard]] GateStats GetGateStatsForTest() const;

    private:
        [[nodiscard]] const Gen1CharmDefinition* FindCharm(std::string_view charmId) const noexcept;
        [[nodiscard]] double ChargeCost(const Gen1CharmDefinition& charm) const noexcept;
        [[nodiscard]] double EffectDuration(const Gen1CharmDefinition& charm) const noexcept;

        const Gen1ItemPack* const pack_;
        mutable std::mutex mutex_;
        std::array<CharmSlot, kMaxGen1CharmSlots> slots_{};
        [[nodiscard]] std::size_t EffectiveSlots() const noexcept;
        [[nodiscard]] double EffectMultiplier() const noexcept;
        std::size_t unlockedSlots_ = 0;
        double chargeGainFactor_ = 1.0;
        double chargeCostFactor_ = 1.0;
        double chargeRegenPerSec_ = 0.0;
        double durationFactor_ = 1.0;
        double effectExpiryRate_ = 1.0;
        double effectIncPct_ = 0.0;
        double effectPerEmptySlotIncPct_ = 0.0;
        double freeUseChancePct_ = 0.0;
        double anotherCharmChancePct_ = 0.0;
        int extraSlots_ = 0;
        std::map<std::string, double, std::less<>> activeTimers_;
        GateStats gateStats_{};
    };
}
