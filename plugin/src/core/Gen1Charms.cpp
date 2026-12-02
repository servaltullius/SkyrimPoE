#include "core/Gen1Charms.h"

#include "core/ContentFeatures.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace SkyrimPoE::Core
{
    namespace
    {
        double KillRechargeAmount(MonsterRarity rarity, bool isBoss, bool isDragon) noexcept
        {
            // 세대 0과 같은 처치 충전 규칙.
            constexpr double kNormalCharges = 2.0;
            constexpr double kMagicCharges = 4.0;
            constexpr double kRareCharges = 8.0;
            constexpr double kBossOrDragonCharges = 15.0;

            if (isBoss || isDragon) {
                return kBossOrDragonCharges;
            }
            switch (rarity) {
            case MonsterRarity::Magic: return kMagicCharges;
            case MonsterRarity::Rare: return kRareCharges;
            default: return kNormalCharges;
            }
        }
    }

    const Gen1CharmDefinition* Gen1CharmSystem::FindCharm(std::string_view charmId) const noexcept
    {
        return pack_ ? pack_->FindCharm(charmId) : nullptr;
    }

    void Gen1CharmSystem::SetSlots(std::span<const CharmSlot> slots, std::size_t unlockedSlots)
    {
        std::array<CharmSlot, kMaxGen1CharmSlots> restored{};
        for (const auto& saved : slots) {
            if (saved.slotIndex >= restored.size() || !restored[saved.slotIndex].charmId.empty() ||
                !saved.charmId.starts_with("charm.") || !IsGen1ItemContentId(saved.charmId)) {
                continue;
            }
            auto& slot = restored[saved.slotIndex];
            slot = saved;
            slot.charges = std::isfinite(saved.charges) ? std::max(0.0, saved.charges) : 0.0;
            // 팩에서 빠진 ID도 저장 기록에 남긴다. 정의가 없으면 발동하거나 충전되지 않는다.
            if (const auto* definition = FindCharm(slot.charmId)) {
                slot.charges = std::min(slot.charges, static_cast<double>(definition->chargesMax));
            }
        }

        std::scoped_lock lock(mutex_);
        slots_ = std::move(restored);
        unlockedSlots_ = std::min(unlockedSlots, slots_.size());
    }

    void Gen1CharmSystem::SetUnlockedSlots(std::size_t unlockedSlots)
    {
        std::scoped_lock lock(mutex_);
        unlockedSlots_ = std::min(unlockedSlots, slots_.size());
    }

    void Gen1CharmSystem::ResetOnRevert()
    {
        std::scoped_lock lock(mutex_);
        slots_ = {};
        unlockedSlots_ = 0;
        activeTimers_.clear();
    }

    std::vector<Gen1CharmSystem::CharmSlot> Gen1CharmSystem::Slots() const
    {
        std::scoped_lock lock(mutex_);
        std::vector<CharmSlot> slots;
        for (const auto& slot : slots_) {
            if (!slot.charmId.empty()) {
                slots.push_back(slot);
            }
        }
        return slots;
    }

    std::array<Gen1CharmSystem::SlotView, kMaxGen1CharmSlots> Gen1CharmSystem::SlotViews() const
    {
        std::scoped_lock lock(mutex_);
        std::array<SlotView, kMaxGen1CharmSlots> views{};
        for (std::size_t i = 0; i < views.size(); ++i) {
            const auto& slot = slots_[i];
            auto& view = views[i];
            view.unlocked = i < unlockedSlots_;
            view.charmId = slot.charmId;
            view.charges = slot.charges;
            if (const auto* definition = FindCharm(slot.charmId)) {
                view.chargesMax = definition->chargesMax;
                const auto active = activeTimers_.find(slot.charmId);
                if (active != activeTimers_.end()) {
                    view.remainingSec = active->second;
                }
            }
        }
        return views;
    }

    bool Gen1CharmSystem::EquipCharm(std::size_t slotIndex, std::string_view charmId)
    {
        std::scoped_lock lock(mutex_);
        const auto* definition = FindCharm(charmId);
        if (slotIndex >= unlockedSlots_ || !definition) {
            return false;
        }
        slots_[slotIndex] = { static_cast<std::uint8_t>(slotIndex), definition->id, 0.0 };
        return true;
    }

    bool Gen1CharmSystem::UnequipCharm(std::size_t slotIndex)
    {
        std::scoped_lock lock(mutex_);
        if (slotIndex >= slots_.size() || slots_[slotIndex].charmId.empty()) {
            return false;
        }
        slots_[slotIndex] = {};
        return true;
    }

    bool Gen1CharmSystem::TryTrigger(Gen1CharmTrigger trigger)
    {
        std::scoped_lock lock(mutex_);
        if (unlockedSlots_ == 0) {
            return false;
        }
        ++gateStats_.triggerEntries;
        if (!ActiveContentFeatures().charms) {
            ++gateStats_.triggerGateRejections;
            return false;
        }

        for (std::size_t i = 0; i < unlockedSlots_; ++i) {
            auto& slot = slots_[i];
            const auto* definition = FindCharm(slot.charmId);
            if (!definition || definition->trigger != trigger || slot.charges < definition->chargesUsed ||
                activeTimers_.contains(slot.charmId)) {
                continue;
            }
            activeTimers_.emplace(slot.charmId, definition->durationSec);
            slot.charges -= definition->chargesUsed;
            return true;
        }
        return false;
    }

    void Gen1CharmSystem::OnKillRecharge(MonsterRarity rarity, bool isBoss, bool isDragon)
    {
        std::scoped_lock lock(mutex_);
        if (!ActiveContentFeatures().charms) {
            ++gateStats_.rechargeGateRejections;
            return;
        }

        const double gain = KillRechargeAmount(rarity, isBoss, isDragon);
        for (std::size_t i = 0; i < unlockedSlots_; ++i) {
            auto& slot = slots_[i];
            if (const auto* definition = FindCharm(slot.charmId)) {
                slot.charges = std::min(static_cast<double>(definition->chargesMax), slot.charges + gain);
            }
        }
    }

    bool Gen1CharmSystem::Tick(double deltaSec, bool gamePaused)
    {
        if (gamePaused || !std::isfinite(deltaSec) || deltaSec <= 0.0) {
            return false;
        }
        std::scoped_lock lock(mutex_);
        bool anyExpired = false;
        for (auto active = activeTimers_.begin(); active != activeTimers_.end();) {
            active->second -= deltaSec;
            if (active->second <= 0.0) {
                active = activeTimers_.erase(active);
                anyExpired = true;
            } else {
                ++active;
            }
        }
        return anyExpired;
    }

    CharmActiveBonuses Gen1CharmSystem::ComputeActiveBonuses() const
    {
        CharmActiveBonuses bonuses;
        std::scoped_lock lock(mutex_);
        if (!ActiveContentFeatures().charms) {
            return bonuses;
        }

        for (const auto& [charmId, remainingSec] : activeTimers_) {
            const auto* definition = FindCharm(charmId);
            if (!definition) {
                continue;
            }
            bonuses.activeGen1CharmIds.push_back(charmId);
            const auto& effect = definition->effect;
            switch (effect.kind) {
            case Gen1CharmEffectKind::ImmuneFreeze: bonuses.freezeImmune = true; break;
            case Gen1CharmEffectKind::ImmuneBleed: bonuses.bleedImmune = true; break;
            case Gen1CharmEffectKind::ImmunePoison: bonuses.poisonImmune = true; break;
            case Gen1CharmEffectKind::ImmuneIgnite: bonuses.igniteImmune = true; break;
            case Gen1CharmEffectKind::ImmuneShock: bonuses.shockImmune = true; break;
            case Gen1CharmEffectKind::CannotBeStunned: bonuses.cannotBeStunned = true; break;
            case Gen1CharmEffectKind::IgnoreSlows: bonuses.ignoreSlows = true; break;
            case Gen1CharmEffectKind::FireResist: bonuses.fireResist += effect.value; break;
            case Gen1CharmEffectKind::ColdResist: bonuses.coldResist += effect.value; break;
            case Gen1CharmEffectKind::LightningResist: bonuses.lightningResist += effect.value; break;
            case Gen1CharmEffectKind::ChaosResist: bonuses.chaosResist += effect.value; break;
            case Gen1CharmEffectKind::ItemRarity: bonuses.itemRarityPct += effect.value; break;
            }
        }
        return bonuses;
    }

    Gen1CharmSystem::GateStats Gen1CharmSystem::GetGateStatsForTest() const
    {
        std::scoped_lock lock(mutex_);
        return gateStats_;
    }
}
