#include "core/DamageConversion.h"
#include "core/PassiveConditions.h"
#include "core/RulesPack.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    namespace
    {
        std::uint32_t ClampLevel(std::uint32_t level) noexcept
        {
            return std::clamp<std::uint32_t>(level, 1, kMaxExileLevel);
        }

        double SafePositive(double v, double fallback) noexcept
        {
            return (std::isfinite(v) && v > 0.0) ? v : fallback;
        }

        double RoundRulePercent(double percent) noexcept
        {
            return std::floor(percent + ActiveRuleValues().armour.roundingOffset);
        }
    }

    double AllyArmourDamage(double total, double physical, double armour, double poePhysical) noexcept
    {
        if (!(total > 0 && physical > 0 && armour > 0 && poePhysical > 0)) return total;
        return total - std::min(total, physical) * (1.0 - ArmourPassRatio(armour, poePhysical));
    }

    double ExpectedHitDamage(
        std::uint32_t exileLevel,
        const DataPack& pack,
        const Config& config) noexcept
    {
        const auto lv = ClampLevel(exileLevel);
        const double n = SafePositive(config.offenseBaseHits, 3.0);
        return pack.MonsterLife(lv) / n;
    }

    bool CanInflictPoEAilments(VanillaHitSource source) noexcept
    {
        // 결정 209 ⑨: 바닐라 마법은 걸지 않는다. 결정 300: 연결된 원본 주문은 예외로 원소 상태 이상을 건다.
        return source == VanillaHitSource::Attack || source == VanillaHitSource::BoundNativeSpell;
    }

    double OffenseReferenceLife(std::uint32_t exileLevel, const DataPack& pack, const Config& config) noexcept
    {
        const double lifeL = pack.MonsterLife(exileLevel);
        const double life1 = pack.MonsterLife(1);
        return config.offenseK * std::pow(lifeL / life1, 1.0 - config.offenseRollback);
    }

    double ConvertOffenseHit(
        double poeHitDamage,
        std::uint32_t exileLevel,
        const DataPack& pack,
        const Config& config) noexcept
    {
        if (!std::isfinite(poeHitDamage) || poeHitDamage <= 0.0) {
            return 0.0;
        }
        const auto lv = ClampLevel(exileLevel);
        const double lifeL = pack.MonsterLife(lv);
        const double out = OffenseReferenceLife(lv, pack, config) * (poeHitDamage / lifeL);
        return (std::isfinite(out) && out > 0.0) ? out : 0.0;
    }

    double ConvertOffenseDps(
        double poeDps,
        std::uint32_t exileLevel,
        const DataPack& pack,
        const Config& config) noexcept
    {
        if (!std::isfinite(poeDps) || poeDps <= 0.0) {
            return 0.0;
        }
        const double rate = SafePositive(config.baseHitRate, 1.6);
        const double perHit = ConvertOffenseHit(poeDps / rate, exileLevel, pack, config);
        return perHit * rate;
    }

    double ArmourReductionPercent(double armour, double poeHit) noexcept
    {
        const auto& rule = ActiveRuleValues().armour;
        if (!std::isfinite(armour) || !std::isfinite(poeHit) || poeHit < 0.0 ||
            (armour == 0.0 && poeHit == 0.0)) {
            return rule.zeroOverZeroPercent;
        }
        const double magnitude = std::abs(armour);
        const double sign = armour < 0.0 ? rule.negativeArmourSign : 1.0;
        return RoundRulePercent(sign * (magnitude / (magnitude + rule.damageCoefficient * poeHit)) * 100.0);
    }

    double ArmourPassRatio(double armour, double poeHit, double extraReductionPercent, double reductionCap) noexcept
    {
        const double cap = std::clamp(reductionCap, 0.0, ActiveRuleValues().armour.physicalReductionCapPercent);
        // PoB CalcDefence.lua:405, 440, 2408 floors the combined reduction at zero.
        return 1.0 - std::clamp(ArmourReductionPercent(armour, poeHit) + extraReductionPercent, 0.0, cap) / 100.0;
    }

    void ArmourBreakState::ApplyFullyBroken(double nowSeconds, bool targetIsPlayer) noexcept
    {
        const auto& rule = ActiveRuleValues().armour;
        if (sundered_ && Active(nowSeconds)) return;
        sundered_ = false;
        brokenDuration_ = targetIsPlayer ? rule.brokenPlayerDurationSeconds : rule.brokenEnemyDurationSeconds;
        expiresAt_ = nowSeconds + brokenDuration_;
        targetIsPlayer_ = targetIsPlayer;
        fullyBroken_ = true;
        hitDamageTakenPct_ = {};
        hitDamageTakenPct_[static_cast<std::size_t>(DamageType::Physical)] = rule.brokenEnemyHitDamageTakenPercent;
    }

    double EnemyArmourBreakThreshold(std::uint32_t monsterLevel) noexcept
    {
        // PoB 0.23.1 Data/Misc.lua: monsterArmourTable. This is the break threshold only.
        constexpr std::array armour{
            3, 6, 8, 10, 13, 16, 19, 22, 26, 30, 34, 39, 43, 49, 54, 60, 67, 73, 81, 89,
            97, 106, 116, 126, 137, 149, 161, 174, 189, 204, 220, 237, 255, 274, 295, 317, 340, 364, 391, 418,
            448, 479, 512, 547, 585, 624, 666, 711, 758, 808, 861, 917, 976, 1039, 1105, 1176, 1250, 1329, 1412, 1500,
            1594, 1692, 1796, 1906, 2023, 2146, 2276, 2413, 2558, 2712, 2874, 3044, 3225, 3416, 3617, 3829, 4053, 4290, 4540, 4803,
            5081, 5375, 5684, 6011, 6355, 6718, 7101, 7505, 7930, 8379, 8852, 9351, 9877, 10431, 11015, 11630, 12279, 12962, 13682, 14441,
        };
        return armour[std::clamp(monsterLevel, 1u, static_cast<std::uint32_t>(armour.size())) - 1];
    }

    bool ArmourBreakState::Accumulate(double nowSeconds, double armour, double amount,
        const PassiveStatTotals& stats) noexcept
    {
        if (IsFullyBroken(nowSeconds) || !std::isfinite(amount) || amount <= 0 || armour <= 0) return false;
        if (!Active(nowSeconds)) {
            accumulated_ = 0.0;
            fullyBroken_ = false;
            sundered_ = false;
        }
        const double durationFactor = std::max(0.0, 1.0 + stats.armourBreakDurationIncPct / 100.0);
        if (durationFactor == 0.0) return false;
        accumulated_ += amount;
        if (accumulated_ < armour) {
            expiresAt_ = nowSeconds + ActiveRuleValues().armour.brokenEnemyDurationSeconds * durationFactor;
            return false;
        }

        ApplyFullyBroken(nowSeconds, false);
        brokenDuration_ *= durationFactor;
        expiresAt_ = nowSeconds + brokenDuration_;
        // PoB Modules/CalcPerform.lua: FullyBrokenArmourEffect and per-type flags.
        const double effect = hitDamageTakenPct_[0] * std::max(0.0, 1.0 + stats.fullyBrokenEffectIncPct / 100.0);
        hitDamageTakenPct_[0] = effect;
        if (stats.fullyBrokenAllTypes) {
            hitDamageTakenPct_.fill(effect);
        } else {
            if (stats.fullyBrokenFire) hitDamageTakenPct_[static_cast<std::size_t>(DamageType::Fire)] = effect;
            if (stats.fullyBrokenColdLightning) {
                hitDamageTakenPct_[static_cast<std::size_t>(DamageType::Cold)] = effect;
                hitDamageTakenPct_[static_cast<std::size_t>(DamageType::Lightning)] = effect;
            }
        }
        return true;
    }

    bool ArmourBreakState::Sunder(double nowSeconds, double durationMult) noexcept
    {
        // Only Sunder's skill-effect duration modifies this refresh. A later
        // equipment proc uses the original break duration, never the last refresh.
        const double until = nowSeconds + brokenDuration_ * durationMult;
        if (targetIsPlayer_ || !IsFullyBroken(nowSeconds) || !(until > nowSeconds) || !std::isfinite(until)) return false;
        sundered_ = true;
        expiresAt_ = until;
        return true;
    }

    bool ArmourBreakState::IsFullyBroken(double nowSeconds) const noexcept
    {
        return fullyBroken_ && Active(nowSeconds);
    }

    double ArmourBreakState::DamageTakenMultiplier(double nowSeconds, DamageType type, bool isDamageOverTime) const noexcept
    {
        if (targetIsPlayer_ || type >= DamageType::Count || isDamageOverTime || !IsFullyBroken(nowSeconds)) {
            return 1.0;
        }
        // SunderedArmour inherits the original fully broken modifiers, once per debuff.
        return 1.0 + hitDamageTakenPct_[static_cast<std::size_t>(type)] * (sundered_ ? 2.0 : 1.0) / 100.0;
    }

    bool EnemyArmourBreaks::SetGenerationLocked(std::uint64_t generation)
    {
        if (generation < generation_) return false;
        if (generation != generation_) {
            targets_.clear();
            generation_ = generation;
            nowSeconds_ = 0.0;
        }
        return true;
    }

    void EnemyArmourBreaks::ApplyFullyBroken(std::uint32_t actorHandle, std::uint64_t generation)
    {
        if (actorHandle == 0) return;
        std::scoped_lock lock(mutex_);
        if (!SetGenerationLocked(generation)) return;
        targets_[actorHandle].ApplyFullyBroken(nowSeconds_, false);
    }

    void EnemyArmourBreaks::Advance(double elapsedSeconds, std::uint64_t generation)
    {
        std::scoped_lock lock(mutex_);
        if (!SetGenerationLocked(generation)) return;
        if (std::isfinite(elapsedSeconds) && elapsedSeconds > 0.0) {
            nowSeconds_ += elapsedSeconds;
        }
        std::erase_if(targets_, [this](const auto& target) { return !target.second.Active(nowSeconds_); });
    }

    bool EnemyArmourBreaks::Accumulate(std::uint32_t actor, std::uint64_t generation, double armour,
        double amount, const PassiveStatTotals& stats)
    {
        if (actor == 0 || !std::isfinite(amount) || amount <= 0 || armour <= 0) return false;
        std::scoped_lock lock(mutex_);
        return SetGenerationLocked(generation) && targets_[actor].Accumulate(nowSeconds_, armour, amount, stats);
    }

    bool EnemyArmourBreaks::TrySunder(std::uint32_t actor, std::uint64_t generation, double chancePct, double rollPct,
        double durationMult)
    {
        if (!std::isfinite(chancePct) || !(rollPct >= 0 && rollPct < std::min(chancePct, 100.0))) return false;
        std::scoped_lock lock(mutex_);
        const auto target = targets_.find(actor);
        return generation == generation_ && target != targets_.end() && target->second.Sunder(nowSeconds_, durationMult);
    }

    bool EnemyArmourBreaks::IsFullyBroken(std::uint32_t actor, std::uint64_t generation) const
    {
        std::scoped_lock lock(mutex_);
        const auto target = targets_.find(actor);
        return generation == generation_ && target != targets_.end() && target->second.IsFullyBroken(nowSeconds_);
    }

    bool EnemyArmourBreaks::ConsumeFullyBroken(std::uint32_t actor, std::uint64_t generation)
    {
        std::scoped_lock lock(mutex_);
        const auto target = targets_.find(actor);
        if (generation != generation_ || target == targets_.end() || !target->second.IsFullyBroken(nowSeconds_)) return false;
        targets_.erase(target);
        return true;
    }

    DamageTypeValues EnemyArmourBreaks::HitDamageTakenPercent(std::uint32_t actor, std::uint64_t generation) const
    {
        std::scoped_lock lock(mutex_);
        const auto target = targets_.find(actor);
        DamageTypeValues result{};
        if (generation != generation_ || target == targets_.end() || !target->second.IsFullyBroken(nowSeconds_)) return result;
        for (std::size_t i = 0; i < result.size(); ++i) {
            result[i] = (target->second.DamageTakenMultiplier(nowSeconds_, static_cast<DamageType>(i), false) - 1.0) * 100.0;
        }
        return result;
    }

    void EnemyArmourBreaks::Remove(std::uint32_t actor)
    {
        std::scoped_lock lock(mutex_);
        targets_.erase(actor);
    }

    void EnemyArmourBreaks::Clear(std::uint64_t generation)
    {
        std::scoped_lock lock(mutex_);
        generation_ = generation;
        nowSeconds_ = 0.0;
        targets_.clear();
    }

    double EnemyArmourBreaks::DamageTakenMultiplier(std::uint32_t actorHandle, std::uint64_t generation,
        DamageType type, bool isDamageOverTime) const
    {
        std::scoped_lock lock(mutex_);
        if (generation != generation_) return 1.0;
        const auto target = targets_.find(actorHandle);
        return target == targets_.end() ? 1.0 : target->second.DamageTakenMultiplier(nowSeconds_, type, isDamageOverTime);
    }

    EnemyArmourBreaks& ActiveEnemyArmourBreaks() noexcept
    {
        static EnemyArmourBreaks breaks;
        return breaks;
    }

    double EnemyArmourBreaks::ApplyToDamage(std::uint32_t actorHandle, std::uint64_t generation,
        double damage, double physicalFraction, bool isDamageOverTime) const
    {
        if (isDamageOverTime || !std::isfinite(physicalFraction) || physicalFraction <= 0.0) {
            return damage;
        }
        const double multiplier = DamageTakenMultiplier(actorHandle, generation, DamageType::Physical, false);
        return damage + damage * std::min(physicalFraction, 1.0) * (multiplier - 1.0);
    }

    double PhysicalDamageFraction(const DamagePacket& packet) noexcept
    {
        const double total = packet.TotalAverage();
        const double physical = packet.byType[static_cast<std::size_t>(DamageType::Physical)].Average();
        if (!std::isfinite(total) || total <= 0.0 || !std::isfinite(physical)) {
            return 0.0;
        }
        return std::clamp(physical / total, 0.0, 1.0);
    }

    bool PlayerHitMeetsAilmentThreshold(double postDeflectionDamage, double maxHealth) noexcept
    {
        return postDeflectionDamage >= std::max(50.0, maxHealth) * 0.05;
    }

    bool PlayerHitMeetsAilmentThreshold(double damage, double maxHealth, const StatSnapshot& snapshot,
        DamageType type, double skyrimMaximumEnergyShield, double skyrimMaximumMana) noexcept
    {
        const auto& p = snapshot.passiveAilments;
        const bool nonElemental = type == DamageType::Physical || type == DamageType::Chaos;
        if (nonElemental && !p.choiceRules) {
            return damage >= std::max(50.0, maxHealth) * 0.05 * std::max(0.0, 1.0 + p.ailmentThresholdIncPct / 100.0);
        }
        const bool freeze = type == DamageType::Cold;
        const double moreThreshold = p.ailmentThresholdIncPct + (nonElemental ? 0.0 : p.elementalAilmentThresholdIncPct) +
            (freeze ? p.freezeThresholdIncPct : 0.0);
        const double effectiveLife = std::max(50.0, maxHealth);
        // Use pool maxima in Skyrim units. Freeze-only ES additions are distinct from generic ailment modifiers.
        const bool substitute = p.choiceRules && p.indomitableWill;
        const double mana = snapshot.bloodMagic ? 0.0 : std::max(0.0, skyrimMaximumMana);
        const double freezeAddition = freeze ? p.esAsFreezeThresholdPct : 0.0;
        const double extra = substitute
            ? (mana * p.esAsAilmentThresholdPct + skyrimMaximumEnergyShield * freezeAddition) / 100.0
            : skyrimMaximumEnergyShield * (p.esAsAilmentThresholdPct + freezeAddition) / 100.0;
        const double threshold = (effectiveLife + extra) * std::max(0.0, 1.0 + moreThreshold / 100.0);
        return damage >= threshold * 0.05 * (nonElemental ? 1.0 : snapshot.spirit.bannerAilmentThreshold);
    }

    double IncomingMonsterCritMultiplier(const StatSnapshot& snapshot, bool isHit) noexcept
    {
        const auto& p = snapshot.passiveAilments;
        const double reduced = std::max(0.0, 1.0 - p.reducedIncomingCritBonusPct / 100.0);
        const double more = isHit && p.HasPainAttunementOnHit() ? 1.5 : 1.0;
        return 1.0 + ActiveRuleValues().critical.monsterBonusPercent / 100.0 * reduced * more;
    }

    double EvasionHitChance(double evasion, double accuracy) noexcept
    {
        const auto& rule = ActiveRuleValues().hit;
        if (!std::isfinite(accuracy) || accuracy < 0.0) {
            return rule.negativeAccuracyPercent / 100.0;
        }
        const double ev = (std::isfinite(evasion) && evasion > 0.0) ? evasion : 0.0;
        if (ev == 0.0) {
            return rule.maxPercent / 100.0;
        }
        const double raw = (1.0 - rule.monsterEvasionMultiplier * ev /
            (ev + rule.monsterAccuracyMultiplier * accuracy)) * 100.0;
        return std::clamp(RoundRulePercent(raw), rule.minPercent, rule.maxPercent) / 100.0;
    }

    double PlayerHitChance(double accuracy, double evasion, double distanceMetres) noexcept
    {
        constexpr double kNearMetres = 2.0, kFarMetres = 9.0, kFarPenalty = 0.90;
        const auto& rule = ActiveRuleValues().hit;
        if (!std::isfinite(accuracy) || accuracy < 0.0) return rule.negativeAccuracyPercent / 100.0;
        const double far = std::isfinite(distanceMetres) ?
            std::clamp((distanceMetres - kNearMetres) / (kFarMetres - kNearMetres), 0.0, 1.0) : 0.0;
        const double acc = accuracy * (1.0 - kFarPenalty * far);
        const double ev = std::isfinite(evasion) && evasion > 0.0 ? evasion : 0.0;
        if (acc + ev <= 0.0) return rule.maxPercent / 100.0;
        const double raw = 100.0 * rule.playerAccuracyMultiplier * acc / (acc + rule.playerEvasionMultiplier * ev);
        return std::clamp(raw, rule.minPercent, rule.maxPercent) / 100.0;
    }

    double DeflectionChance(double rating, double accuracy) noexcept
    {
        const auto& rule = ActiveRuleValues().deflect;
        if (!std::isfinite(rating) || rating < rule.minimumRating || !std::isfinite(accuracy)) {
            return rule.minPercent / 100.0;
        }
        const double acc = std::max(0.0, accuracy);
        const double miss = acc / (acc + rating * rule.ratingCoefficient) *
            rule.chanceScale - rule.chanceOffsetPercent;
        return std::clamp(rule.percentScale - RoundRulePercent(miss), rule.minPercent, rule.capPercent) / 100.0;
    }

    double ApplyRollBias(double chance, bool lucky, bool unlucky) noexcept
    {
        if (lucky == unlucky) return chance;
        return lucky ? 1.0 - (1.0 - chance) * (1.0 - chance) : chance * chance;
    }

    double DeflectionReduction(const StatSnapshot& snapshot, bool critical) noexcept
    {
        const double extraCrit = critical ? snapshot.passiveAilments.deflectReductionCritBonusPct : 0.0;
        return std::clamp((ActiveRuleValues().deflect.baseReductionPercent + snapshot.deflectReductionBonusPct + extraCrit) / 100.0,
            0.0, 1.0);
    }

    void ConvertGlobalHitDamage(DamagePacket& damage, const PassiveStatTotals& passives, bool isFireSpell) noexcept
    {
        const double toFire = std::max(0.0, passives.convertToFirePct);
        const double fireToChaos = isFireSpell ? std::max(0.0, passives.convertFireSpellToChaosPct) : 0.0;
        if (toFire == 0.0 && fireToChaos == 0.0) {
            return;
        }

        const auto fireIndex = static_cast<std::size_t>(DamageType::Fire);
        const auto chaosIndex = static_cast<std::size_t>(DamageType::Chaos);
        const auto original = damage.byType;
        damage.byType = {};
        for (std::size_t from = 0; from < original.size(); ++from) {
            const double toChaos = from == fireIndex ? fireToChaos : 0.0;
            const double total = toFire + toChaos;
            const double scale = std::max(100.0, total);
            const auto add = [&](std::size_t to, double share) {
                damage.byType[to].min += original[from].min * share;
                damage.byType[to].max += original[from].max * share;
            };
            // The global DamageConvertToFire modifier also participates for original fire.
            add(fireIndex, toFire / scale);
            add(chaosIndex, toChaos / scale);
            add(from, std::max(0.0, 1.0 - total / scale));
        }
    }

    void RestrictToFire(DamagePacket& damage) noexcept
    {
        const auto fireIndex = static_cast<std::size_t>(DamageType::Fire);
        for (std::size_t type = 0; type < damage.byType.size(); ++type) {
            if (type != fireIndex) damage.byType[type] = {};
        }
        for (std::size_t element = 1; element < damage.randomElementExtra.size(); ++element) {
            damage.randomElementExtra[element] = {};
            damage.targetAilmentExtra[element] = {};
            damage.targetAilmentExtra[3 + element] = {};
        }
        damage.targetAilmentExtra[6] = {};
    }

    void ScaleDamagePacket(DamagePacket& damage, const DamageTypeValues& multipliers) noexcept
    {
        const auto scale = [](DamageRange& range, double factor) {
            range.min *= factor;
            range.max *= factor;
        };
        for (std::size_t i = 0; i < damage.byType.size(); ++i) {
            scale(damage.byType[i], multipliers[i]);
        }
        const auto fireIndex = static_cast<std::size_t>(DamageType::Fire);
        for (std::size_t i = 0; i < damage.randomElementExtra.size(); ++i) {
            scale(damage.randomElementExtra[i], multipliers[fireIndex + i]);
            scale(damage.targetAilmentExtra[i], multipliers[fireIndex + i]);
            scale(damage.targetAilmentExtra[3 + i], multipliers[fireIndex + i]);
        }
        scale(damage.targetAilmentExtra[6], multipliers[static_cast<std::size_t>(DamageType::Physical)]);
    }

    void ConvertPassiveHitDamage(DamagePacket& damage, const PassiveStatTotals& passives, bool isFireSpell,
        const ExtraDamageStats& extraDamage, const DamageTypeValues& increasedPct, const DamageTypeValues& moreMultipliers,
        bool isAttack, TargetAilmentHitDamage* targetHit, bool isProjectile, SupportDamage support,
        WarcryGainBasis* warcryGain) noexcept
    {
        ConvertGlobalHitDamage(damage, passives, isFireSpell);
        // Gain uses the converted base ranges simultaneously. An extra result cannot itself feed another gain.
        const auto converted = damage.byType;
        DamageRange total;
        for (std::size_t from = 0; from < converted.size(); ++from) {
            const auto& source = converted[from];
            total.min += source.min;
            total.max += source.max;
            for (std::size_t to = 0; to < converted.size(); ++to) {
                const double skillGain = isAttack ? extraDamage.attackGain[to] : extraDamage.spellGain[to];
                const double linkedGain = to == static_cast<std::size_t>(DamageType::Physical) ? support.gainAsPhysicalPct :
                    to == static_cast<std::size_t>(DamageType::Fire) ? support.frenzyFirePct :
                    to == static_cast<std::size_t>(DamageType::Cold) ? support.frenzyColdPct :
                    to == static_cast<std::size_t>(DamageType::Lightning) ? support.frenzyLightningPct : 0.0;
                const double gain = std::max(0.0, extraDamage.gain[from][to] + skillGain + linkedGain) / 100.0;
                damage.byType[to].min += source.min * gain;
                damage.byType[to].max += source.max * gain;
            }
        }
        const double randomGain = std::max(0.0, extraDamage.randomElementGainPct) / 100.0;
        const auto addAgainstAilment = [&](std::size_t destination, DamageType source, double percent) {
            const auto& base = converted[static_cast<std::size_t>(source)];
            const double factor = percent / 100.0;
            damage.targetAilmentExtra[destination] = { base.min * factor, base.max * factor };
        };
        addAgainstAilment(3, DamageType::Physical, extraDamage.physicalAsFireAgainstHeavyStunnedPct);
        addAgainstAilment(4, DamageType::Physical, extraDamage.physicalAsColdAgainstDazedPct);
        addAgainstAilment(5, DamageType::Physical, extraDamage.physicalAsLightningAgainstDazedPct);
        addAgainstAilment(0, DamageType::Cold, extraDamage.coldAsFireAgainstFrozenPct);
        addAgainstAilment(1, DamageType::Physical, extraDamage.physicalAsColdAgainstShockedPct);
        addAgainstAilment(2, DamageType::Physical, extraDamage.physicalAsLightningAgainstChilledPct);
        const double pinned = passives.poe2 && passives.choiceRules ? passives.physicalAsExtraVsPinnedPct / 100.0 : 0.0;
        damage.targetAilmentExtra[6] = { total.min * pinned, total.max * pinned };
        for (auto& extra : damage.randomElementExtra) {
            extra = { total.min * randomGain, total.max * randomGain };
        }
        if (passives.dealOnlyFire) {
            RestrictToFire(damage);
        }
        auto more = moreMultipliers;
        for (const auto type : {DamageType::Fire, DamageType::Cold, DamageType::Lightning})
            more[static_cast<std::size_t>(type)] *= support.elementalMult;
        ScaleDamagePacket(damage, more);
        if (targetHit) {
            *targetHit = {
                .againstElementalAilmentsPct = passives.hitDamageIncAgainstElementalAilmentsPct,
                .againstAnyAilmentsPct = passives.hitDamageIncAgainstAnyAilmentsPct,
                .againstIgnitedPct = passives.hitDamageIncAgainstIgnitedPct,
                .againstBurningPct = passives.hitDamageIncAgainstBurningPct,
                .againstFrozenPct = passives.hitDamageIncAgainstFrozenPct,
                .projectileHitDamagePerPiercePct = isProjectile && passives.poe2 && passives.choiceRules ?
                    passives.projectileHitDamagePerPiercePct : 0.0,
                .openingBlowDamageIncPct = passives.OpeningBlowIncrease(),
                .openingLife = passives.OpeningLifeGain(),
                .conditional = passives.conditional && passives.conditional->hasTargetDamage ? passives.conditional : nullptr,
                .isAttack = isAttack,
                .isProjectile = isProjectile,
            };
            // The source is prepared before launch. The first target has no prior pierces.
            if (targetHit->HasModifiers() || targetHit->projectileHitDamagePerPiercePct != 0.0) {
                targetHit->basis = damage;
                targetHit->increasedPct = increasedPct;
            }
        }
        DamageTypeValues increaseMultipliers{};
        for (std::size_t type = 0; type < increasedPct.size(); ++type) {
            increaseMultipliers[type] = std::max(0.0, 1.0 + increasedPct[type] / 100.0);
        }
        ScaleDamagePacket(damage, increaseMultipliers);
        if (warcryGain) {
            constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
            constexpr auto chaos = static_cast<std::size_t>(DamageType::Chaos);
            *warcryGain = isAttack ? WarcryGainBasis{ total, more[fire], passives.dealOnlyFire ? 0.0 : more[chaos],
                increaseMultipliers[fire], increaseMultipliers[chaos] } : WarcryGainBasis{};
        }
    }

    void FilterDamagePacket(DamagePacket& damage, bool noElemental, bool noChaos) noexcept
    {
        if (noElemental) {
            damage.randomElementExtra = {};
            std::fill_n(damage.targetAilmentExtra.begin(), 6, DamageRange{});
            damage.byType[static_cast<std::size_t>(DamageType::Fire)] = {};
            damage.byType[static_cast<std::size_t>(DamageType::Cold)] = {};
            damage.byType[static_cast<std::size_t>(DamageType::Lightning)] = {};
        }
        if (noChaos) {
            damage.byType[static_cast<std::size_t>(DamageType::Chaos)] = {};
        }
    }

    DamageTypeValues NativeHitBonuses::IncreasedPct(const NativeHitKind& kind) const noexcept
    {
        auto out = kind.attack ? attackIncPct : spellIncPct;
        const double common = kind.totemDamageIncPct + kind.supportDamage.linkedDamageIncPct + (kind.attack && kind.melee ? meleeIncPct : 0.0) + (kind.projectile ? projectileIncPct : 0.0) +
            (kind.area ? (kind.attack ? attackAreaIncPct : spellAreaIncPct) : 0.0) + (kind.channelling ? channellingIncPct : 0.0) +
            (!kind.attack && kind.triggered ? triggeredSpellIncPct : 0.0);
        for (auto& value : out) value += common;
        if (kind.attack && kind.melee) out[static_cast<std::size_t>(DamageType::Physical)] += meleePhysicalIncPct;
        return out;
    }

    double NativeHitBonuses::AttackSpeedFactor(bool melee) const noexcept
    {
        return std::max(0.1, 1.0 + (attackSpeedIncPct + (melee ? meleeSpeedIncPct : 0.0)) / 100.0);
    }

    double NativeHitBonuses::CastSpeedIncPct(DamageType type) const noexcept
    {
        const bool elemental = type == DamageType::Fire || type == DamageType::Cold || type == DamageType::Lightning;
        return castSpeedIncPct + (elemental ? elementalSpeedIncPct : 0.0) +
            (type == DamageType::Lightning ? lightningSpeedIncPct : 0.0) + (type == DamageType::Cold ? coldCastSpeedIncPct : 0.0);
    }

    void ApplyNativeHitBonuses(DamagePacket& damage, const StatSnapshot& stats, const NativeHitKind& kind, bool isFireSpell,
        bool mace, TargetAilmentHitDamage& targetHit) noexcept
    {
        DamageTypeValues more;
        more.fill(1.0);
        more[static_cast<std::size_t>(DamageType::Physical)] = kind.physicalMore;
        WarcryGainBasis gain;
        const bool empowered = kind.attack && (kind.warcry.firePct > 0.0 || kind.warcry.chaosPct > 0.0);
        ConvertPassiveHitDamage(damage, stats.passiveAilments, isFireSpell, stats.passiveAilments.extraDamage,
            (kind.shieldAttack ? stats.shieldHits : stats.NativeHits(kind.offHand)).IncreasedPct(kind),
            more, kind.attack, &targetHit, kind.projectile,
            kind.supportDamage, empowered ? &gain : nullptr);
        if (empowered) gain.Apply(kind.warcry, damage, targetHit);
        targetHit.piercedEnemies = kind.piercedEnemies;
        targetHit.isMelee = kind.attack && kind.melee;
        targetHit.isMace = kind.attack && mace;
    }

    bool HasRandomElementExtra(const DamagePacket& damage) noexcept
    {
        return std::ranges::any_of(damage.randomElementExtra, [](const auto& r) { return r.max > 0.0; });
    }

    DamagePacket ResolveRandomElementExtra(const DamagePacket& damage, std::size_t element) noexcept
    {
        DamagePacket result = damage;
        if (element < damage.randomElementExtra.size()) {
            auto& range = result.byType[static_cast<std::size_t>(DamageType::Fire) + element];
            range.min += damage.randomElementExtra[element].min;
            range.max += damage.randomElementExtra[element].max;
        }
        result.randomElementExtra = {};
        return result;
    }

    RegenerationSplit SplitLifeRegeneration(double recovery, double missingLife, bool excessToEnergyShield) noexcept
    {
        const double amount = std::max(0.0, recovery);
        const double restored = std::min(amount, std::max(0.0, missingLife));
        return { restored, excessToEnergyShield ? amount - restored : 0.0 };
    }

    PlayerLifeConditions GetPlayerLifeConditions(double currentLife, double permanentMaxLife,
        double currentMaxLife, const StatSnapshot& snapshot) noexcept
    {
        const double lowLifeMax = snapshot.poe2Passives ? currentMaxLife : permanentMaxLife;
        const double lowLifeFraction = snapshot.poe2Passives ? ActiveRuleValues().lowLifeFraction : 0.50;
        return {
            !snapshot.chaosInoculation && lowLifeMax > 0.0 && AtOrBelowFraction(currentLife, lowLifeMax, lowLifeFraction),
            snapshot.poe2Passives && currentMaxLife > 0.0 && currentLife >= currentMaxLife
        };
    }

    RegenerationSplit ConvertLifeRegeneration(double recoveryPoe, double currentLife, double currentMaxLife,
        double skyrimMaximumEnergyShield, const StatSnapshot& snapshot) noexcept
    {
        if (currentMaxLife <= 0.0 || snapshot.poeMaxLife <= 0.0) return {};
        const double lifePerPoint = currentMaxLife / snapshot.poeMaxLife;
        const auto split = SplitLifeRegeneration(recoveryPoe, (currentMaxLife - currentLife) / lifePerPoint,
            snapshot.excessLifeRegenToEs);
        const double esPerPoint = snapshot.poeMaxEnergyShield > 0.0
            ? skyrimMaximumEnergyShield / snapshot.poeMaxEnergyShield : 0.0;
        return { split.life * lifePerPoint, split.energyShield * esPerPoint };
    }

    double BlockedHitDamageFraction(const StatSnapshot& snapshot) noexcept
    {
        return std::clamp(snapshot.passiveAilments.blockedHitDamageTakenPct / 100.0, 0.0, 1.0);
    }

    double PlayerDamageBypassingEnergyShield(double damage, const StatSnapshot& snapshot) noexcept
    {
        return damage * std::clamp(snapshot.passiveAilments.energyShieldBypassPct / 100.0, 0.0, 1.0);
    }

    double BlockChanceLimit(double addedMaxPercent) noexcept
    {
        const auto& rule = ActiveRuleValues().block;
        return std::clamp(rule.baseMaxPercent + addedMaxPercent, 0.0, rule.capPercent);
    }

    double SpellHitBlockChance(const StatSnapshot& snapshot, bool isProjectile) noexcept
    {
        return isProjectile ? std::max(snapshot.attackBlockChance, snapshot.spellBlockChance) : snapshot.spellBlockChance;
    }

    AilmentKind EnergyShieldBypassAilment(AilmentKind ailment, bool shavronneChaosEs) noexcept
    {
        // Shavronne prevents poison's bypass. Chaos still consumes double ES.
        return shavronneChaosEs && ailment == AilmentKind::Poison ? AilmentKind::Count : ailment;
    }

    double ExpectedPhysicalPass(
        std::uint32_t exileLevel,
        const DataPack& pack,
        const Config& config) noexcept
    {
        const auto lv = ClampLevel(exileLevel);
        const auto& c = pack.Constants();
        const auto& row = pack.ExpectedDefense(lv);
        const double h = c.monsterDamageMult * pack.MonsterDamage(lv);
        const double acc = pack.MonsterAccuracy(lv);
        const double mult = 1.0 + std::max(0.0, config.expectedArmorIncrease);
        const double pArmour = ArmourPassRatio(row.bestArmour * mult, h);
        const double pEvasion = EvasionHitChance(row.bestEvasion * mult, acc);
        return (pArmour + pEvasion + 1.0) / 3.0;
    }

    double ExpectedElementalPass(
        std::uint32_t exileLevel,
        const DataPack& pack,
        const Config& config) noexcept
    {
        const auto lv = ClampLevel(exileLevel);
        const auto& row = pack.ExpectedDefense(lv);
        const auto& resistance = ActiveRuleValues().resistance;
        const double res = std::min(resistance.baseMaxPercent, std::max(0.0, config.expectedResistAffixes) * row.bestResistTier);
        return std::max(0.01, 1.0 - res / 100.0);
    }

    double ExpectedChaosPass(
        std::uint32_t exileLevel,
        const DataPack& /*pack*/,
        const Config& config) noexcept
    {
        const auto lv = ClampLevel(exileLevel);
        const double res = (lv >= config.act10Level) ? -60.0
                         : (lv >= config.act5Level)  ? -30.0
                                                     : 0.0;
        return 1.0 - res / 100.0;
    }

    double ExpectedLife(
        std::uint32_t exileLevel,
        std::uint32_t startingStrength,
        const Config& config) noexcept
    {
        return ActiveRuleValues().life.Total(ClampLevel(exileLevel), startingStrength, 0.0,
            std::max(0.0, config.expectedLifeIncrease) * 100.0);
    }

    double ExpectedMana(
        std::uint32_t exileLevel,
        std::uint32_t startingIntelligence,
        const Config& config) noexcept
    {
        return ActiveRuleValues().mana.Total(ClampLevel(exileLevel), startingIntelligence, 0.0,
            std::max(0.0, config.expectedManaIncrease) * 100.0);
    }

    namespace
    {
        struct PhysicalHitScale
        {
            double poePerSkyrim;
            double poeHit;
            double pass;
        };

        PhysicalHitScale ScalePhysicalHit(double damage, std::uint32_t level, const StatSnapshot& snapshot,
            const DataPack& pack, const Config& config, PhysicalHitContext context) noexcept
        {
            const double dref = SafePositive(config.defenseDref, 10.7);
            const double poePerSkyrim = pack.Constants().monsterDamageMult * pack.MonsterDamage(level) / dref;
            const double poeHit = damage * poePerSkyrim;
            const double rating = snapshot.armour +
                (snapshot.passiveAilments.equipment.armourUsesEvasion ? snapshot.evasion : 0.0);
            const double armour = snapshot.passiveAilments.guardNodes.PhysicalArmour(
                rating, context.energyShieldPoe, context.distanceMetres);
            const double pass = ArmourPassRatio(armour, poeHit, snapshot.physDamageReduction,
                snapshot.passiveAilments.maximumPhysicalReductionPct);
            return { poePerSkyrim, poeHit, pass };
        }
    }

    PhysicalMitigationPoe EstimatePhysicalMitigationPoe(
        double skyrimPreArmorD,
        std::uint32_t exileLevel,
        const StatSnapshot& snapshot,
        const DataPack& pack,
        const Config& config, PhysicalHitContext context) noexcept
    {
        if (!std::isfinite(skyrimPreArmorD) || skyrimPreArmorD <= 0.0) {
            return {};
        }
        const auto hit = ScalePhysicalHit(skyrimPreArmorD, ClampLevel(exileLevel), snapshot, pack, config, context);
        if (!std::isfinite(hit.poeHit) || hit.poeHit <= 0.0) {
            return {};
        }
        return { hit.poeHit, hit.poeHit * (1.0 - hit.pass) };
    }

    double ConvertDefensePhysicalHit(
        double skyrimPreArmorD,
        std::uint32_t exileLevel,
        const StatSnapshot& snapshot,
        const DataPack& pack,
        const Config& config, PhysicalHitContext context) noexcept
    {
        if (!std::isfinite(skyrimPreArmorD) || skyrimPreArmorD <= 0.0) {
            return 0.0;
        }
        const auto lv = ClampLevel(exileLevel);
        const auto hit = ScalePhysicalHit(skyrimPreArmorD, lv, snapshot, pack, config, context);

        const double meL = SafePositive(ExpectedPhysicalPass(lv, pack, config), 1.0);
        const double me1 = SafePositive(ExpectedPhysicalPass(1, pack, config), 1.0);
        const double denom = std::pow(meL, config.defenseRollback) * std::pow(me1, 1.0 - config.defenseRollback);
        // Astramentis modifies post-armour damage in PoE units. Invert the same
        // hit scale before applying the expected-defence normalization to both terms.
        const double flatSkyrim = hit.poePerSkyrim > 0.0 ? snapshot.flatPhysTakenFromAttacksDelta / hit.poePerSkyrim : 0.0;
        const double out = (skyrimPreArmorD * hit.pass + flatSkyrim) / SafePositive(denom, 1.0);
        return (std::isfinite(out) && out > 0.0) ? out : 0.0;
    }

    double ConvertDefenseResistDamage(
        double skyrimPreResistD,
        DamageType damageType,
        std::uint32_t exileLevel,
        const StatSnapshot& snapshot,
        const DataPack& pack,
        const Config& config,
        bool isHit) noexcept
    {
        if (!std::isfinite(skyrimPreResistD) || skyrimPreResistD <= 0.0) {
            return 0.0;
        }
        const auto lv = ClampLevel(exileLevel);
        const auto& resistance = ActiveRuleValues().resistance;
        double resist = 0.0;
        double maxResist;
        double meL = 1.0;
        double me1 = 1.0;
        switch (damageType) {
            case DamageType::Fire:
                resist = snapshot.fireResist;
                maxResist = snapshot.maxFireResist;
                meL = ExpectedElementalPass(lv, pack, config);
                me1 = ExpectedElementalPass(1, pack, config);
                break;
            case DamageType::Cold:
                resist = snapshot.coldResist;
                maxResist = snapshot.maxColdResist;
                meL = ExpectedElementalPass(lv, pack, config);
                me1 = ExpectedElementalPass(1, pack, config);
                break;
            case DamageType::Lightning:
                resist = snapshot.lightningResist;
                maxResist = snapshot.maxLightningResist;
                meL = ExpectedElementalPass(lv, pack, config);
                me1 = ExpectedElementalPass(1, pack, config);
                break;
            case DamageType::Chaos:
                if (snapshot.chaosImmune) {
                    return 0.0;
                }
                resist = snapshot.chaosResist;
                maxResist = snapshot.maxChaosResist;
                meL = ExpectedChaosPass(lv, pack, config);
                me1 = ExpectedChaosPass(1, pack, config);
                break;
            default:
                return skyrimPreResistD;
        }
        const double cap = std::clamp(std::isnan(maxResist) ? resistance.baseMaxPercent : maxResist,
            0.0, resistance.capPercent);
        double pass = std::max(0.0, 1.0 - std::min(cap, resist) / 100.0);
        const double armourFraction = snapshot.armourAppliesPct[static_cast<std::size_t>(damageType)] / 100.0;
        const double elementalArmour = snapshot.armour * armourFraction +
            (damageType != DamageType::Chaos ? snapshot.evasion * snapshot.passiveAilments.guardNodes.elementalEvasionPct / 100.0 : 0.0);
        if (isHit && elementalArmour > 0.0) {
            const double hitPoe = skyrimPreResistD * pass * pack.Constants().monsterDamageMult *
                pack.MonsterDamage(lv) / SafePositive(config.defenseDref, 10.7);
            pass *= ArmourPassRatio(elementalArmour, hitPoe, 0.0);
        }
        // PoE 3.30 인내 충전: 원소 피해 감소(저항 상한과 별도로 곱연산, 카오스 제외)
        if (damageType != DamageType::Chaos && snapshot.elementalDamageReduction > 0.0) {
            const double elemDr = std::clamp(snapshot.elementalDamageReduction, 0.0, 90.0);
            pass *= (1.0 - elemDr / 100.0);
        }
        const double denom = std::pow(SafePositive(meL, 1.0), config.defenseRollback) *
                             std::pow(SafePositive(me1, 1.0), 1.0 - config.defenseRollback);
        const double out = skyrimPreResistD * pass / SafePositive(denom, 1.0);
        return (std::isfinite(out) && out > 0.0) ? out : 0.0;
    }

    double ComputeSkyrimMaxHealth(
        double baseSkyrimMaxHealth,
        double poeMaxLife,
        double expectedPoeLife,
        bool chaosInoculation) noexcept
    {
        const double base = SafePositive(baseSkyrimMaxHealth, 100.0);
        if (chaosInoculation) {
            // 3단계 검수 C6: 스카이림 낙하·환경·물리 즉사 사고를 피하기 위한 CI 최소 안전 체력 하한
            return std::max(1.0, std::min(25.0, base * 0.15));
        }
        const double expLife = SafePositive(expectedPoeLife, ActiveRuleValues().life.At(1));
        const double life = SafePositive(poeMaxLife, expLife);
        return std::max(1.0, base * (life / expLife));
    }

    double ComputeBloodMagicLifeCost(
        double skyrimMaxHealth,
        double poeMaxLife,
        double poeSkillCost) noexcept
    {
        if (!std::isfinite(poeSkillCost) || poeSkillCost <= 0.0) {
            return 0.0;
        }
        const double maxHp = SafePositive(skyrimMaxHealth, 100.0);
        const double life = SafePositive(poeMaxLife, 1.0);
        const double out = poeSkillCost * (maxHp / life);
        return (std::isfinite(out) && out > 0.0) ? out : 0.0;
    }

    double ComputeSkyrimMaxEnergyShield(
        double baseSkyrimMaxHealth,
        double poeMaxEnergyShield,
        double expectedPoeLife) noexcept
    {
        if (!std::isfinite(poeMaxEnergyShield) || poeMaxEnergyShield <= 0.0) {
            return 0.0;
        }
        const double base = SafePositive(baseSkyrimMaxHealth, 100.0);
        const double expLife = SafePositive(expectedPoeLife, ActiveRuleValues().life.At(1));
        return std::max(0.0, base * (poeMaxEnergyShield / expLife));
    }

    double ComputePoeEnergyShield(
        double skyrimEnergyShield,
        double baseSkyrimMaxHealth,
        double poeMaxEnergyShield,
        double expectedPoeLife) noexcept
    {
        const double skyrimMax = ComputeSkyrimMaxEnergyShield(baseSkyrimMaxHealth, poeMaxEnergyShield, expectedPoeLife);
        if (!(skyrimMax > 0.0) || !(skyrimEnergyShield > 0.0)) {
            return 0.0;
        }
        return poeMaxEnergyShield * std::min(1.0, skyrimEnergyShield / skyrimMax);
    }

    MagickaScalingResult ComputeMagickaScaling(
        double baseSkyrimMaxMagicka,
        double poeMaxMana,
        double poeSkillCost,
        double expectedPoeMana) noexcept
    {
        MagickaScalingResult res;
        const double base = SafePositive(baseSkyrimMaxMagicka, 100.0);
        // 결정 144: PoE 마나가 0 이하인 빌드(Blood Magic 등)는 최대 매지카를 원본으로 유지하고 0÷0을 방지한다.
        if (!std::isfinite(poeMaxMana) || poeMaxMana <= 0.0) {
            res.skyrimMaxMagicka = base;
            res.skyrimSkillCost = 0.0;
            res.isZeroManaBuild = true;
            return res;
        }
        const double expMana = SafePositive(expectedPoeMana, ActiveRuleValues().mana.At(1));
        res.skyrimMaxMagicka = std::max(1.0, base * (poeMaxMana / expMana));
        const double cost = (std::isfinite(poeSkillCost) && poeSkillCost > 0.0) ? poeSkillCost : 0.0;
        res.skyrimSkillCost = cost * (res.skyrimMaxMagicka / poeMaxMana);
        res.isZeroManaBuild = false;
        return res;
    }

    EnergyShieldAbsorbResult AbsorbWithEnergyShield(
        double rawPostDefenseDamage,
        double difficultyToPcMult,
        bool isChaos,
        double currentEnergyShield,
        AilmentKind ailment) noexcept
    {
        EnergyShieldAbsorbResult res;
        const double es = (std::isfinite(currentEnergyShield) && currentEnergyShield > 0.0) ? currentEnergyShield : 0.0;
        res.newEnergyShield = es;

        if (!std::isfinite(rawPostDefenseDamage) || rawPostDefenseDamage <= 0.0) {
            res.remainingRawDamage = 0.0;
            return res;
        }
        const auto& rule = ActiveRuleValues().energyShield;
        if (es <= 0.0 || (ailment == AilmentKind::Bleed && rule.bleedBypasses) ||
            (ailment == AilmentKind::Poison && rule.poisonBypasses)) {
            res.remainingRawDamage = rawPostDefenseDamage;
            return res;
        }

        const double diff = SafePositive(difficultyToPcMult, 1.0);
        const double effectiveDmg = rawPostDefenseDamage * diff;
        const double consumption = isChaos ? rule.chaosConsumptionMultiplier : rule.normalConsumptionMultiplier;
        const double shieldSpent = std::min(es, effectiveDmg * consumption);
        const double absorbed = shieldSpent / consumption;
        res.newEnergyShield = es - shieldSpent;
        res.absorbedEffectiveDamage = absorbed;
        res.remainingRawDamage = std::max(0.0, (effectiveDmg - absorbed) / diff);
        return res;
    }

    MindOverMatterAbsorbResult AbsorbWithMindOverMatter(
        double rawDamageAfterEs,
        double difficultyToPcMult,
        double momRatio,
        double availableMagicka) noexcept
    {
        MindOverMatterAbsorbResult res;
        if (!std::isfinite(rawDamageAfterEs) || rawDamageAfterEs <= 0.0) {
            res.remainingRawDamage = 0.0;
            return res;
        }
        const double ratio = std::isfinite(momRatio) ? std::clamp(momRatio, 0.0, 1.0) : 0.0;
        const double avail = (std::isfinite(availableMagicka) && availableMagicka > 0.0) ? availableMagicka : 0.0;
        if (ratio <= 0.0 || avail <= 0.0) {
            res.remainingRawDamage = rawDamageAfterEs;
            return res;
        }
        const double diff = SafePositive(difficultyToPcMult, 1.0);
        const double effectiveDmg = rawDamageAfterEs * diff;
        const double absorbed = std::min(avail, effectiveDmg * ratio);
        res.absorbedMagicka = absorbed;
        res.remainingRawDamage = std::max(0.0, (effectiveDmg - absorbed) / diff);
        return res;
    }
}
