#include "core/MetaBuffCore.h"

#include "core/DataPack.h"
#include "core/Types.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace SkyrimPoE::Core
{
    namespace
    {
        constexpr double kMissingStat = std::numeric_limits<double>::quiet_NaN();
        constexpr double kMinNativeChargeSeconds = 0.15;
        constexpr double kDefaultNativeChargeSeconds = 0.65;

        bool IsPositive(double value) noexcept
        {
            return std::isfinite(value) && value > 0.0;
        }

        bool IsNonnegative(double value) noexcept
        {
            return std::isfinite(value) && value >= 0.0;
        }

        // 값 없는 플래그 스탯은 팩 적재 때 1로 들어온다(DataPack.cpp, PoB CalcTools.lua:158-201).
        bool HasFlagStat(const GemLevelData& row, const char* key)
        {
            return row.GetStat(key, 0.0) > 0.0;
        }

        const GemLevelData* FindExactLevel(const auto* effect, std::uint8_t level)
        {
            if (!effect || level < 1 || level > 40) {
                return nullptr;
            }
            const auto row = effect->levels.find(level);
            return row == effect->levels.end() ? nullptr : &row->second;
        }

        double ConsumePeriods(double interval, double dt, double& elapsed) noexcept
        {
            const double total = elapsed + dt;
            const double periods = total / interval;
            const double nextWhole = std::ceil(periods);
            // 소수 초의 이진 표현 때문에 주기 경계 바로 아래에 남는 오차를 흡수한다.
            if (std::isfinite(periods) && nextWhole > 0.0 &&
                std::nextafter(periods, nextWhole) == nextWhole) {
                elapsed = 0.0;
                return nextWhole;
            }
            elapsed = std::isfinite(total) ? std::fmod(total, interval) : 0.0;
            return std::floor(periods);
        }
    }

    std::optional<MetaGemValues> ReadMetaGemValues(
        const DataPack& pack, const std::string& gemId, std::uint8_t level, const SkillLevelBonuses& bonuses,
        std::uint8_t quality)
    {
        const bool isCritical = gemId == "gem.CastOnCriticalStrike";
        if (!isCritical && gemId != "gem.CastOnElementalAilment") {
            return std::nullopt;
        }
        const auto* gem = pack.FindGem(gemId, 1, quality);
        if (!gem || level < 1 || level > kMaxGemLevel) return std::nullopt;
        level = gem->CalculationLevel(level, bonuses);
        const auto* row = FindExactLevel(gem, level);
        if (!row) {
            return std::nullopt;
        }
        const auto* support = gem->FindAdditionalEffect(
            isCritical ? "SupportMetaCastOnCritPlayer" : "SupportMetaCastOnElementalAilmentPlayer");
        const auto* supportRow = FindExactLevel(support, level);
        if (!supportRow) {
            return std::nullopt;
        }
        // 런타임(MetaRuntime)이 구현한 발동 방식은 하나뿐이다: 에너지가 최대에 닿으면 발동하고, 최대 에너지는 담긴 스킬의
        // 시전 시간 합이며, 담긴 스킬은 이 메타가 발동한다. 메타 젬 자신은 피해가 없다(스탯 엔진의 발동 젬 칸에는 피해
        // 계산이 없다). 그 밖의 방식을 뜻하는 데이터는 읽지 않는다.
        if (!HasFlagStat(*row, "base_deal_no_damage") ||
            !HasFlagStat(*row, "generic_ongoing_trigger_triggers_at_maximum_energy") ||
            !HasFlagStat(*row, "generic_ongoing_trigger_maximum_energy_is_total_of_socketed_skills") ||
            !HasFlagStat(*supportRow, "triggered_by_generic_ongoing_trigger") ||
            !HasFlagStat(*supportRow, "generic_ongoing_trigger_triggers_at_maximum_energy")) {
            return std::nullopt;
        }

        MetaGemValues result;
        result.energyGeneratedIncreasedPercent = row->GetStat("energy_generated_+%", kMissingStat);
        result.millisecondsPerEnergy = supportRow->GetStat(
            "generic_ongoing_trigger_1_maximum_energy_per_Xms_total_cast_time", kMissingStat);
        result.triggeredDamageMorePercent = supportRow->GetStat(
            "trigger_meta_gem_damage_+%_final", isCritical ? kMissingStat : 0.0);
        if (isCritical) {
            result.criticalHitCentienergyPerPower = row->GetStat(
                "cast_on_crit_gain_X_centienergy_per_monster_power_on_crit", kMissingStat);
        } else {
            result.igniteCentienergyPerPower = row->GetStat(
                "cast_on_ignite_gain_X_centienergy_per_monster_power_on_ignite", kMissingStat);
            result.shockCentienergyPerPower = row->GetStat(
                "cast_on_shock_gain_X_centienergy_per_monster_power_on_shock", kMissingStat);
            result.freezeCentienergyPerPower = row->GetStat(
                "cast_on_freeze_gain_X_centienergy_per_monster_power_on_freeze", kMissingStat);
        }
        if (!std::isfinite(result.energyGeneratedIncreasedPercent) ||
            !std::isfinite(result.triggeredDamageMorePercent) ||
            !IsPositive(result.millisecondsPerEnergy) ||
            !IsNonnegative(result.criticalHitCentienergyPerPower) ||
            !IsNonnegative(result.igniteCentienergyPerPower) ||
            !IsNonnegative(result.shockCentienergyPerPower) ||
            !IsNonnegative(result.freezeCentienergyPerPower)) {
            return std::nullopt;
        }
        return result;
    }

    std::optional<IronWardValues> ReadIronWardValues(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        const auto* gem = pack.FindGem("gem.IronWard", 1, quality);
        if (!gem || level < 1 || level > kMaxGemLevel) return std::nullopt;
        level = gem->CalculationLevel(level, bonuses);
        const auto* row = FindExactLevel(gem, level);
        if (!row) {
            return std::nullopt;
        }
        const auto* nova = gem->FindAdditionalEffect("IronWardNovaPlayer");
        const auto* novaRow = FindExactLevel(nova, level);
        const auto* novaStatSet = nova ? nova->FindStatSet(1) : nullptr;
        if (!novaRow || !novaStatSet) {
            return std::nullopt;
        }
        // 런타임은 노바를 반경 안 적에게 한 번씩 주는 범위 적중(SkillExecution::ExecuteAoESpell)으로만 실행한다.
        if (!novaStatSet->baseFlags.contains("hit") || !novaStatSet->baseFlags.contains("area") ||
            !HasFlagStat(*novaRow, "is_area_damage")) {
            return std::nullopt;
        }
        const IronWardValues result{
            row->GetStat("warding_steel_maximum_stored_mitigated_physical_damage", kMissingStat),
            row->GetStat("warding_steel_gains_%_of_damage_from_mitigated_physical_damage", kMissingStat),
            novaRow->GetStat("warding_steel_area_of_effect_+%_final_per_charge_%", kMissingStat),
            novaRow->GetStat("active_skill_base_area_of_effect_radius", kMissingStat),
            novaRow->GetStat("active_skill_hit_damage_stun_multiplier_+%_final", kMissingStat)
        };
        if (!IsPositive(result.maxStoredDamagePoe) || !IsNonnegative(result.gainsPercent) ||
            !IsNonnegative(result.areaMorePercentPerChargePercent) || !IsPositive(result.novaBaseRadiusPoe) ||
            !std::isfinite(result.novaStunBuildupMorePercent)) {
            return std::nullopt;
        }
        return result;
    }

    std::optional<ArcticArmourValues> ReadArcticArmourValues(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        const auto* gem = pack.FindGem("gem.ArcticArmour", 1, quality);
        if (!gem || level < 1 || level > kMaxGemLevel) return std::nullopt;
        level = gem->CalculationLevel(level, bonuses);
        const auto* row = FindExactLevel(gem, level);
        if (!row) {
            return std::nullopt;
        }
        const double stages = row->GetStat("maximum_number_of_arctic_armour_stationary_stacks", kMissingStat);
        if (!IsPositive(stages) || std::floor(stages) != stages ||
            stages > std::numeric_limits<std::uint32_t>::max()) {
            return std::nullopt;
        }
        const ArcticArmourValues result{
            row->GetStat("base_active_skill_buff_stack_gain_frequency_ms", kMissingStat),
            static_cast<std::uint32_t>(stages),
            row->GetStat("arctic_armour_minimum_added_cold_damage_per_stack", kMissingStat),
            row->GetStat("arctic_armour_maximum_added_cold_damage_per_stack", kMissingStat),
            row->cooldown,
            row->critChance,
            row->GetStat("active_skill_chill_effect_+%_final", kMissingStat),
            row->GetStat("active_skill_hit_damage_freeze_multiplier_+%_final", kMissingStat)
        };
        if (!IsPositive(result.stageIntervalMs) || !IsNonnegative(result.minColdPerStagePoe) ||
            !IsNonnegative(result.maxColdPerStagePoe) || result.maxColdPerStagePoe < result.minColdPerStagePoe ||
            !IsPositive(result.cooldownSeconds) || !IsPositive(result.critChancePercent) ||
            !std::isfinite(result.chillMorePercent) || !std::isfinite(result.freezeBuildupMorePercent)) {
            return std::nullopt;
        }
        return result;
    }

    std::optional<TimeOfNeedValues> ReadTimeOfNeedValues(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        const auto* gem = pack.FindGem("gem.TimeOfNeed", 1, quality);
        if (!gem || level < 1 || level > kMaxGemLevel) return std::nullopt;
        level = gem->CalculationLevel(level, bonuses);
        const auto* row = FindExactLevel(gem, level);
        if (!row) {
            return std::nullopt;
        }
        const TimeOfNeedValues result{
            row->GetStat("base_cooldown_modifiable_repeat_interval_ms", kMissingStat),
            row->GetStat("skill_time_of_need_gain_x_life", kMissingStat),
            HasFlagStat(*row, "cooldown_recovery_modifiers_also_apply_to_repeat_interval")
        };
        if (!IsPositive(result.intervalMs) || !IsNonnegative(result.lifePerActivationPoe)) {
            return std::nullopt;
        }
        return result;
    }

    unsigned MetaMonsterPower(bool isBossOrDragon) noexcept
    {
        return isBossOrDragon ? 20u : 1u;
    }

    double ComputeMetaEnergyGain(
        const MetaGemValues& values, MetaEnergyTrigger trigger, bool isBossOrDragon,
        double damagePoe, double ailmentThresholdPoe, double critNormalMult) noexcept
    {
        double centienergy = 0.0;
        switch (trigger) {
        case MetaEnergyTrigger::CriticalHit: centienergy = values.criticalHitCentienergyPerPower; break;
        case MetaEnergyTrigger::Ignite: centienergy = values.igniteCentienergyPerPower; break;
        case MetaEnergyTrigger::Shock: centienergy = values.shockCentienergyPerPower; break;
        case MetaEnergyTrigger::Freeze: centienergy = values.freezeCentienergyPerPower; break;
        }
        const double multiplier = 1.0 + values.energyGeneratedIncreasedPercent / 100.0;
        if (!IsPositive(centienergy) || !IsPositive(multiplier)) {
            return 0.0;
        }
        double ratio = 1.0;
        if (trigger == MetaEnergyTrigger::CriticalHit || trigger == MetaEnergyTrigger::Ignite) {
            if (!IsPositive(damagePoe) || !IsPositive(ailmentThresholdPoe)) {
                return 0.0;
            }
            ratio = damagePoe / ailmentThresholdPoe;
        }
        const double balance = trigger == MetaEnergyTrigger::CriticalHit && !isBossOrDragon ? critNormalMult : 1.0;
        const double gained = centienergy / 100.0 * MetaMonsterPower(isBossOrDragon) * ratio * multiplier * balance;
        return IsPositive(gained) ? gained : 0.0;
    }

    double ComputeNativeMetaMaxEnergy(const MetaGemValues& values, std::span<const double> chargeTimesSeconds) noexcept
    {
        if (!IsPositive(values.millisecondsPerEnergy)) {
            return 0.0;
        }
        double totalSeconds = 0.0;
        for (const double chargeTime : chargeTimesSeconds) {
            if (std::isfinite(chargeTime)) {
                totalSeconds += std::max(kMinNativeChargeSeconds,
                    chargeTime > 0.0 ? chargeTime : kDefaultNativeChargeSeconds);
            }
        }
        const double maxEnergy = totalSeconds * (1000.0 / values.millisecondsPerEnergy);
        return IsPositive(maxEnergy) ? maxEnergy : 0.0;
    }

    std::string MakeMetaEnergySignature(const GemInstance& meta)
    {
        std::string signature;
        const auto append = [&](const GemInstance& gem) {
            // 키 길이를 먼저 넣어 키 안의 구분 문자에 영향을 받지 않게 한다.
            signature += std::to_string(gem.gemId.size()) + ':' + gem.gemId + ':' +
                std::to_string(gem.level) + ':' + std::to_string(gem.socketCount) + ':';
        };
        append(meta);
        for (const auto& child : meta.socketedGems) {
            append(child);
        }
        return signature;
    }

    MetaMagickaResult ResolveMetaMagickaCosts(double magicka, std::span<const double> costsInSocketOrder)
    {
        MetaMagickaResult result;
        result.remainingMagicka = IsNonnegative(magicka) ? magicka : 0.0;
        result.castBySocket.reserve(costsInSocketOrder.size());
        for (const double cost : costsInSocketOrder) {
            const bool canCast = IsNonnegative(cost) && cost <= result.remainingMagicka;
            result.castBySocket.push_back(canCast);
            if (canCast) {
                result.remainingMagicka -= cost;
            }
        }
        return result;
    }

    bool MetaEnergyState::AddEnergy(double gained, double maxEnergy) noexcept
    {
        if (!IsPositive(maxEnergy)) {
            Reset();
            return false;
        }
        if (!IsPositive(gained)) {
            return false;
        }
        energy_ += gained;
        if (energy_ >= maxEnergy) {
            Reset();
            return true;
        }
        return false;
    }

    void MetaEnergyState::RefundHalfSpent(double spent) noexcept
    {
        if (IsPositive(spent)) energy_ += spent * 0.5;
    }

    double MetaEnergyState::DisplayEnergy() const noexcept
    {
        const double scaled = energy_ * 100.0;
        if (!std::isfinite(scaled)) {
            return energy_;
        }
        const double hundredths = std::floor(scaled);
        // 0.29처럼 100을 곱할 때 정수 바로 아래로 반올림되는 경계를 복원한다.
        const double current = hundredths / 100.0;
        if (current > energy_) {
            return (hundredths - 1.0) / 100.0;
        }
        const double next = (hundredths + 1.0) / 100.0;
        return next <= energy_ ? next : current;
    }

    void IronWardState::Store(const IronWardValues& values, double mitigatedPhysicalDamagePoe) noexcept
    {
        if (!IsPositive(mitigatedPhysicalDamagePoe) || !IsPositive(values.maxStoredDamagePoe) ||
            !IsPositive(values.gainsPercent)) {
            return;
        }
        const double gained = mitigatedPhysicalDamagePoe * (values.gainsPercent / 100.0);
        storedDamagePoe_ = std::min(values.maxStoredDamagePoe, storedDamagePoe_ + gained);
    }

    std::optional<IronWardNova> IronWardState::Release(const IronWardValues& values) noexcept
    {
        if (storedDamagePoe_ == 0.0 || !IsPositive(values.maxStoredDamagePoe) ||
            !IsNonnegative(values.areaMorePercentPerChargePercent)) {
            return std::nullopt;
        }
        const double damage = std::min(storedDamagePoe_, values.maxStoredDamagePoe);
        const double chargeFraction = damage / values.maxStoredDamagePoe;
        storedDamagePoe_ = 0.0;
        return IronWardNova{ damage, chargeFraction * 100.0,
            1.0 + values.areaMorePercentPerChargePercent * chargeFraction };
    }

    void ArcticArmourState::Advance(const ArcticArmourValues& values, double dtSeconds) noexcept
    {
        if (!IsPositive(dtSeconds)) {
            return;
        }
        cooldownRemainingSeconds_ = std::max(0.0, cooldownRemainingSeconds_ - dtSeconds);
        // 여러 프레임으로 쿨다운을 나누면 뺄셈 오차만 남을 수 있다.
        if (cooldownRemainingSeconds_ < values.cooldownSeconds * std::numeric_limits<double>::epsilon()) {
            cooldownRemainingSeconds_ = 0.0;
        }
        if (stages_ >= values.maxStages) {
            stages_ = values.maxStages;
            stageElapsedSeconds_ = 0.0;
            return;
        }
        const double interval = values.stageIntervalMs / 1000.0;
        if (!IsPositive(interval)) {
            return;
        }
        const double gained = ConsumePeriods(interval, dtSeconds, stageElapsedSeconds_);
        const auto remaining = values.maxStages - stages_;
        if (gained >= remaining) {
            stages_ = values.maxStages;
            stageElapsedSeconds_ = 0.0;
        } else {
            stages_ += static_cast<std::uint32_t>(gained);
        }
    }

    std::optional<ArcticArmourBurst> ArcticArmourState::OnHit(
        const ArcticArmourValues& values, const ArcticArmourHit& hit) noexcept
    {
        if (!hit.isMelee || hit.isBowOrCrossbow || hit.blocked || hit.evaded ||
            stages_ == 0 || values.maxStages == 0 || cooldownRemainingSeconds_ > 0.0 ||
            !IsNonnegative(values.cooldownSeconds) ||
            !IsNonnegative(values.minColdPerStagePoe) || !IsNonnegative(values.maxColdPerStagePoe) ||
            values.maxColdPerStagePoe < values.minColdPerStagePoe) {
            return std::nullopt;
        }
        stages_ = std::min(stages_, values.maxStages);
        const ArcticArmourBurst result{
            stages_ * values.minColdPerStagePoe, stages_ * values.maxColdPerStagePoe,
            values.critChancePercent, values.chillMorePercent, values.freezeBuildupMorePercent, stages_
        };
        --stages_;
        cooldownRemainingSeconds_ = values.cooldownSeconds;
        return result;
    }

    double ComputeTimeOfNeedIntervalSeconds(
        const TimeOfNeedValues& values, double cooldownRecoveryIncreasedPercent) noexcept
    {
        // 잘못된 입력은 플래그와 관계없이 발동하지 않는다(플래그가 없을 때도 예전과 같은 거름).
        if (!std::isfinite(cooldownRecoveryIncreasedPercent)) {
            return 0.0;
        }
        const double rate = values.cooldownRecoveryAppliesToInterval
            ? 1.0 + cooldownRecoveryIncreasedPercent / 100.0
            : 1.0;
        if (!IsPositive(values.intervalMs) || !IsPositive(rate)) {
            return 0.0;
        }
        const double interval = values.intervalMs / 1000.0 / rate;
        return IsPositive(interval) ? interval : 0.0;
    }

    TimeOfNeedPulse TimeOfNeedState::Advance(
        const TimeOfNeedValues& values, double cooldownRecoveryIncreasedPercent, double dtSeconds) noexcept
    {
        const double interval = ComputeTimeOfNeedIntervalSeconds(values, cooldownRecoveryIncreasedPercent);
        if (!IsPositive(dtSeconds) || interval == 0.0 || !IsNonnegative(values.lifePerActivationPoe)) {
            return {};
        }
        const double periods = ConsumePeriods(interval, dtSeconds, elapsedSeconds_);
        if (periods == 0.0) {
            return {};
        }
        constexpr auto maxCount = std::numeric_limits<std::uint64_t>::max();
        const auto count = periods >= static_cast<double>(maxCount) ? maxCount : static_cast<std::uint64_t>(periods);
        return { count, values.lifePerActivationPoe };
    }
}
