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

    double Gen1CharmSystem::ChargeCost(const Gen1CharmDefinition& charm) const noexcept
    {
        return charm.chargesUsed * chargeCostFactor_;
    }

    double Gen1CharmSystem::EffectDuration(const Gen1CharmDefinition& charm) const noexcept
    {
        return charm.durationSec * durationFactor_;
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

    std::size_t Gen1CharmSystem::EffectiveSlots() const noexcept
    {
        return std::min(unlockedSlots_ + static_cast<std::size_t>(std::max(0, extraSlots_)), slots_.size());
    }

    std::size_t Gen1CharmSystem::UnlockedSlots() const
    {
        std::scoped_lock lock(mutex_);
        return EffectiveSlots();
    }

    void Gen1CharmSystem::SetPassives(const PassiveStatTotals& p)
    {
        std::scoped_lock lock(mutex_);
        chargeGainFactor_ = std::max(0.0, 1.0 + p.charmChargesGainIncPct / 100.0);
        chargeCostFactor_ = std::max(0.0, 1.0 - p.charmChargesUsedRedPct / 100.0);
        durationFactor_ = std::max(0.0, 1.0 + p.charmDurationIncPct / 100.0);
        effectExpiryRate_ = std::max(0.0, 1.0 - p.buffExpirySlowerPct / 100.0);
        chargeRegenPerSec_ = std::max(0.0, p.charmChargeRegenPerSec);
        effectIncPct_ = p.charmEffectIncPct;
        effectPerEmptySlotIncPct_ = p.charmEffectPerEmptySlotIncPct;
        freeUseChancePct_ = p.charmFreeUseChancePct;
        anotherCharmChancePct_ = p.choiceRules ? p.equipment.anotherCharmChancePct : 0.0;
        extraSlots_ = p.additionalCharmSlots;
    }

    void Gen1CharmSystem::ResetOnRevert()
    {
        std::scoped_lock lock(mutex_);
        slots_ = {};
        unlockedSlots_ = 0;
        activeTimers_.clear();
        chargeGainFactor_ = chargeCostFactor_ = durationFactor_ = effectExpiryRate_ = 1.0;
        chargeRegenPerSec_ = effectIncPct_ = effectPerEmptySlotIncPct_ = freeUseChancePct_ = 0.0;
        anotherCharmChancePct_ = 0.0;
        extraSlots_ = 0;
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
            view.unlocked = i < EffectiveSlots();
            view.charmId = slot.charmId;
            view.charges = slot.charges;
            if (const auto* definition = FindCharm(slot.charmId)) {
                view.chargesMax = definition->chargesMax;
                view.chargesUsed = ChargeCost(*definition);
                view.durationSec = EffectDuration(*definition);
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
        if (slotIndex >= EffectiveSlots() || !definition) {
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

    bool Gen1CharmSystem::TryTrigger(Gen1CharmTrigger trigger, double freeUseRollPct, double anotherRollPct,
        bool* usedAnother)
    {
        if (usedAnother) *usedAnother = false;
        std::scoped_lock lock(mutex_);
        if (EffectiveSlots() == 0) {
            return false;
        }
        ++gateStats_.triggerEntries;
        if (!ActiveContentFeatures().charms) {
            ++gateStats_.triggerGateRejections;
            return false;
        }

        for (std::size_t i = 0; i < EffectiveSlots(); ++i) {
            auto& slot = slots_[i];
            const auto* definition = FindCharm(slot.charmId);
            if (!definition || definition->trigger != trigger || activeTimers_.contains(slot.charmId)) continue;
            const double cost = ChargeCost(*definition);
            if (slot.charges < cost) continue;
            activeTimers_.emplace(slot.charmId, EffectDuration(*definition));
            if (freeUseRollPct >= freeUseChancePct_) slot.charges -= cost;
            // One additional distinct charm, in slot order, with no charge or trigger requirement.
            if (anotherRollPct >= 0.0 && anotherRollPct < anotherCharmChancePct_) {
                for (std::size_t j = 0; j < EffectiveSlots(); ++j) {
                    const auto& other = slots_[j];
                    if (other.charmId.empty() || activeTimers_.contains(other.charmId)) continue;
                    if (const auto* extra = FindCharm(other.charmId)) {
                        activeTimers_.emplace(other.charmId, EffectDuration(*extra));
                        if (usedAnother) *usedAnother = true;
                        break;
                    }
                }
            }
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

        const double gain = KillRechargeAmount(rarity, isBoss, isDragon) * chargeGainFactor_;
        for (std::size_t i = 0; i < EffectiveSlots(); ++i) {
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
        if (chargeRegenPerSec_ > 0.0 && ActiveContentFeatures().charms) {
            const double gain = chargeRegenPerSec_ * deltaSec * chargeGainFactor_;
            for (std::size_t i = 0; i < EffectiveSlots(); ++i) {
                auto& slot = slots_[i];
                if (const auto* definition = FindCharm(slot.charmId))
                    slot.charges = std::min(static_cast<double>(definition->chargesMax), slot.charges + gain);
            }
        }
        bool anyExpired = false;
        for (auto active = activeTimers_.begin(); active != activeTimers_.end();) {
            active->second -= deltaSec * effectExpiryRate_;
            if (active->second <= 0.0) {
                active = activeTimers_.erase(active);
                anyExpired = true;
            } else {
                ++active;
            }
        }
        return anyExpired;
    }

    double Gen1CharmSystem::EffectMultiplier() const noexcept
    {
        std::size_t emptySlots = 0;
        if (effectPerEmptySlotIncPct_ != 0.0) {
            for (std::size_t i = 0; i < EffectiveSlots(); ++i) emptySlots += slots_[i].charmId.empty();
        }
        return std::max(0.0, 1.0 + (effectIncPct_ + emptySlots * effectPerEmptySlotIncPct_) / 100.0);
    }

    std::vector<Gen1CharmSystem::ActiveEffect> Gen1CharmSystem::ActiveEffects() const
    {
        std::vector<ActiveEffect> effects;
        std::scoped_lock lock(mutex_);
        if (!ActiveContentFeatures().charms) {
            return effects;
        }
        for (const auto& [charmId, remainingSec] : activeTimers_) {
            if (const auto* definition = FindCharm(charmId)) {
                effects.push_back({ charmId, definition->effect.value * EffectMultiplier(),
                    effectExpiryRate_ > 0.0 ? remainingSec / effectExpiryRate_ : 0.0 });
            }
        }
        return effects;
    }

    CharmActiveBonuses Gen1CharmSystem::ComputeActiveBonuses() const
    {
        CharmActiveBonuses bonuses;
        std::scoped_lock lock(mutex_);
        if (!ActiveContentFeatures().charms) {
            return bonuses;
        }

        for (std::size_t i = 0; i < EffectiveSlots(); ++i) {
            if (slots_[i].charmId.empty()) ++bonuses.emptyGen1CharmSlots;
        }
        const double effectMultiplier = EffectMultiplier();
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
            case Gen1CharmEffectKind::FireResist: bonuses.fireResist += effect.value * effectMultiplier; break;
            case Gen1CharmEffectKind::ColdResist: bonuses.coldResist += effect.value * effectMultiplier; break;
            case Gen1CharmEffectKind::LightningResist: bonuses.lightningResist += effect.value * effectMultiplier; break;
            case Gen1CharmEffectKind::ChaosResist: bonuses.chaosResist += effect.value * effectMultiplier; break;
            case Gen1CharmEffectKind::ItemRarity: bonuses.itemRarityPct += effect.value * effectMultiplier; break;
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
