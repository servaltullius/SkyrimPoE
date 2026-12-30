#include "core/AilmentSystem.h"
#include "core/RulesPack.h"
#include "core/Totems.h"
#include "core/StatEngine.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace SkyrimPoE::Core
{
    namespace
    {
        constexpr double kPercentPerMinuteToRatioPerSecond = 1.0 / (100.0 * 60.0);
        constexpr double kHinderDurationSec = 4.0;
        constexpr std::size_t kMaxInstances = 16;

        std::size_t PoisonStackLimit(std::uint32_t additional) noexcept
        {
            return static_cast<std::size_t>(std::min<std::uint64_t>(kMaxInstances,
                std::uint64_t{ ActiveRuleValues().poison.baseMaxStacks } + additional));
        }

        double Positive(double value) noexcept
        {
            return std::isfinite(value) && value > 0.0 ? value : 0.0;
        }

        constexpr std::size_t Index(PoiseKind kind) noexcept
        {
            return static_cast<std::size_t>(kind);
        }

        constexpr std::size_t Index(AilmentKind kind) noexcept
        {
            return static_cast<std::size_t>(kind);
        }

        bool RollsHit(double chancePct, double roll01) noexcept
        {
            const double rollPct = std::clamp(std::isfinite(roll01) ? roll01 : 0.5, 0.0, 1.0) * 100.0;
            return chancePct >= 100.0 || rollPct < chancePct;
        }

        bool Weaker(const AilmentInstance& left, const AilmentInstance& right) noexcept
        {
            if (left.magnitude != right.magnitude) return left.magnitude < right.magnitude;
            return left.remaining < right.remaining;
        }

        // 점화 지대가 점화를 일으키는 인화성 합계(%)
        constexpr double kIgnitedGroundFlammability = 50.0;

        bool AddInstance(std::vector<AilmentInstance>& instances, AilmentInstance instance)
        {
            if (instances.size() < kMaxInstances) {
                instances.push_back(instance);
                return true;
            }
            auto weakest = std::ranges::min_element(instances, Weaker);
            if (Weaker(*weakest, instance)) {
                *weakest = instance;
                return true;
            }
            return false;
        }

        AilmentInstance Strongest(const std::vector<AilmentInstance>& instances) noexcept
        {
            return instances.empty() ? AilmentInstance{} : *std::ranges::max_element(instances, Weaker);
        }

        // Preserve weaker layers: they may become winners before they expire.
        // A layer from another ruleset cannot borrow this passive's extra slot.
        AilmentInstance StrongestLayers(const std::vector<AilmentInstance>& instances, bool chill,
            double* winningLayer = nullptr) noexcept
        {
            const AilmentInstance* first = nullptr;
            const AilmentInstance* second = nullptr;
            const AilmentInstance* single = nullptr;
            for (const auto& layer : instances) {
                if (!layer.secondLayer) {
                    if (!single || Weaker(*single, layer)) single = &layer;
                } else if (!first || Weaker(*first, layer)) {
                    second = first;
                    first = &layer;
                } else if (!second || Weaker(*second, layer)) second = &layer;
            }
            if (winningLayer) *winningLayer = single ? single->magnitude : 0.0;
            if (!first) return single ? *single : AilmentInstance{};
            auto result = *first;
            result.magnitude += second ? second->magnitude : 0.0;
            if (chill) result.magnitude = std::min(0.70, result.magnitude) * first->slowFactor;
            if (single && Weaker(result, *single)) return *single;
            if (winningLayer) *winningLayer = first->magnitude;
            return result;
        }

        double DamageDuring(std::vector<AilmentInstance>& instances, double deltaSec,
            std::size_t maxActive, double movementMultiplier, bool moving, double& covered, double holyUntil,
            double* secondaryDamage = nullptr, double* coveredSecondary = nullptr)
        {
            const auto effectiveDps = [movementMultiplier, moving](const AilmentInstance& instance) {
                return instance.magnitude * ((moving || instance.aggravated) ? movementMultiplier : 1.0);
            };
            std::ranges::sort(instances, std::ranges::greater{}, effectiveDps);
            double damage = 0.0;
            for (double start = 0.0; start < deltaSec;) {
                double end = deltaSec;
                double dps = 0.0;
                double secondaryDps = 0.0;
                std::size_t active = 0;
                for (const auto& instance : instances) {
                    if (instance.remaining <= start) continue;
                    if (active == maxActive) break;
                    ++active;
                    if (secondaryDamage && (instance.chaosIgnite || instance.minionPoison)) {
                        secondaryDps += effectiveDps(instance);
                    } else {
                        dps += effectiveDps(instance);
                    }
                    end = std::min(end, instance.remaining);
                }
                if (active == 0) break;
                const double overlap = std::max(0.0, std::min(end, holyUntil) - start);
                covered += dps * overlap;
                if (coveredSecondary) *coveredSecondary += secondaryDps * overlap;
                if (secondaryDamage) *secondaryDamage += secondaryDps * (end - start);
                damage += dps * (end - start);
                start = end;
            }
            return damage;
        }

        bool AddPoison(std::vector<AilmentInstance>& poisons, double baseDamage, double duration,
            const PassiveAilmentStats& mods, double magnitudeIncPct, bool minion = false)
        {
            const double speed = std::max(0.01, 1.0 + mods.damageFasterPct / 100.0);
            const double magnitude = std::max(0.0, 1.0 + (magnitudeIncPct + mods.magnitudeIncPct) / 100.0);
            const double baseDps = baseDamage * (ActiveRuleValues().poison.damagePercentPerMinute * kPercentPerMinuteToRatioPerSecond);
            const double dps = baseDps * (magnitude * speed);
            duration *= std::max(0.0, 1.0 + mods.durationIncPct / 100.0) / speed;
            if (!(dps > 0.0) || !(duration > 0.0) || !std::isfinite(dps) || !std::isfinite(duration)) return false;
            return AddInstance(poisons, { .magnitude = dps, .remaining = duration,
                .originalDuration = duration, .minionPoison = minion });
        }

        bool AddPoiseBuildup(PoiseBuildup& state, double damage, double threshold,
            double damageScale, double duration, double repeatPercent, double repeatDuration,
            const RuleValues::Poise& rule, double crushAtRatio = 0.0) noexcept
        {
            if (damage <= 0.0 || threshold <= 0.0 || state.activeRemaining > 0.0) {
                return false;
            }
            const double repeatMultiplier = state.repeatModifierRemaining > 0.0 ? 1.0 + repeatPercent / 100.0 : 1.0;
            const double effectiveThreshold = std::max(1.0, std::floor(threshold * repeatMultiplier));
            // Crushing Blow checks existing buildup, before adding this hit.
            if (crushAtRatio > 0.0 && state.ratio >= crushAtRatio)
                state.ratio = rule.fullBuildupPercent / 100.0;
            else
                state.ratio += (damage / effectiveThreshold) * damageScale;
            if (state.ratio < rule.fullBuildupPercent / 100.0) {
                state.decayDelayRemaining = rule.enemyDecayDelayMilliseconds / 1000.0;
                return false;
            }
            state = PoiseBuildup{ 0.0, 0.0, duration, repeatDuration };
            return true;
        }
    }

    double ThresholdAilmentChance(double damage, double threshold, double coefficient,
        double base, double increased, double more) noexcept
    {
        if (threshold <= 0.0) {
            return 0.0;
        }
        const double chance = (damage / threshold * coefficient + base) * (1.0 + increased / 100.0) * more;
        return std::clamp(chance, 0.0, 100.0);
    }

    double WeaponElementHitPoe(DamageType element, double lifeDamage, double targetMaxLife, std::uint32_t monsterLevel) noexcept
    {
        if (!(lifeDamage > 0.0) || !(targetMaxLife > 0.0)) {
            return 0.0;
        }
        const auto& tables = ActiveRuleValues().levelTables;
        const double reference = element == DamageType::Cold ? tables.At(tables.poiseThreshold, monsterLevel) * 0.5
            : tables.At(tables.ailmentThreshold, monsterLevel);
        return std::min(1.0, lifeDamage / targetMaxLife) * reference;
    }

    double RawChillPercent(double coldDamage, double ailmentThreshold) noexcept
    {
        return ailmentThreshold > 0.0
            ? (coldDamage / ailmentThreshold) * ActiveRuleValues().chill.effectMultiplier : 0.0;
    }

    DamagePacket RollSpellDamagePacket(const DamagePacket& packet, double roll01, double multiplier) noexcept
    {
        const double roll = std::clamp(std::isfinite(roll01) ? roll01 : 0.5, 0.0, 1.0);
        DamagePacket rolled;
        const auto rollRange = [&](const DamageRange& range) {
            const double low = std::max(0.0, std::min(range.min, range.max));
            const double high = std::max(low, std::max(range.min, range.max));
            const double damage = (low + (high - low) * roll) * multiplier;
            return DamageRange{ damage, damage };
        };
        for (std::size_t i = 0; i < packet.byType.size(); ++i) {
            rolled.byType[i] = rollRange(packet.byType[i]);
        }
        for (std::size_t i = 0; i < packet.targetAilmentExtra.size(); ++i) {
            rolled.targetAilmentExtra[i] = rollRange(packet.targetAilmentExtra[i]);
        }
        return rolled;
    }

    bool ResolveTargetAilmentExtra(DamagePacket& packet, bool frozen, bool shocked, bool chilled, bool stunned, bool dazed, bool pinned) noexcept
    {
        const std::array active{ frozen, shocked, chilled, stunned, dazed, dazed, pinned };
        bool any = false;
        for (std::size_t i = 0; i < active.size(); ++i) {
            const auto& extra = packet.targetAilmentExtra[i];
            if (active[i] && extra.max > 0.0) {
                auto& damage = packet.byType[i == 6 ? static_cast<std::size_t>(DamageType::Physical) :
                    static_cast<std::size_t>(DamageType::Fire) + i % 3];
                damage.min += extra.min;
                damage.max += extra.max;
                any = true;
            }
        }
        packet.targetAilmentExtra = {};
        return any;
    }

    TargetCriticalBonus TargetCriticalBonus::From(const PassiveStatTotals& p, double baseBonus,
        double increased, double more) noexcept
    {
        if (!p.choiceRules || !p.poe2 || p.resoluteTechnique || p.elementalOverload ||
            !(baseBonus > 0 && more > 0) ||
            !(p.critBonusVsStunnedPct || p.critBonusVsBleedingPct || p.critBonusVsLowLifePct || p.critBonusVsFullyBrokenPct || p.critBonusOpeningPct ||
                p.markEffect))
            return {};
        return { p.critBonusVsStunnedPct, p.critBonusVsBleedingPct, p.critBonusVsLowLifePct,
            p.critBonusVsFullyBrokenPct, baseBonus * more, increased, p.critBonusOpeningPct, p.markEffect };
    }

    double TargetCriticalBonus::Factor(bool staggered, const PassiveFlags& target, const ActorAilmentState* state, double markPct) const noexcept
    {
        if (!Active()) return 1.0;
        const bool stunned = staggered || (state && state->poise[Index(PoiseKind::HeavyStun)].activeRemaining > 0.0);
        const double extra = (stunned ? stunnedPct : 0.0) +
            (IsOpening(target) ? openingPct : 0.0) +
            (target[static_cast<std::size_t>(PassiveCondition::TargetLow)] ? lowLifePct : 0.0) +
            (target[static_cast<std::size_t>(PassiveCondition::TargetFullyBroken)] ? fullyBrokenPct : 0.0) +
            (state && state->bleedRemaining > 0.0 ? bleedingPct : 0.0);
        const double marked = markPct * markEffect;
        if (extra == 0.0 && marked == 0.0) return 1.0;
        // PoB CalcOffence.lua:4133-4140. Add the matching increases before clamping the bonus.
        const auto total = [&](double inc) { return 100.0 + baseBonusPct * std::max(0.0, 1.0 + inc / 100.0); };
        return (total(increasedPct + extra) + marked) / total(increasedPct);
    }

    bool ApplyTargetCritical(DamagePacket& hit, DamagePacket& ailments, const TargetCriticalBonus& bonus,
        bool staggered, const PassiveFlags& target, const ActorAilmentState* state, double markPct) noexcept
    {
        const auto factor = bonus.Factor(staggered, target, state, markPct);
        if (factor == 1.0) return false;
        for (auto* packet : { &hit, &ailments }) {
            for (auto& range : packet->byType) {
                range.min *= factor;
                range.max *= factor;
            }
        }
        return true;
    }

    void SetTargetAilmentConditions(PassiveObservations& observations, const ActorAilmentState* state) noexcept
    {
        using enum PassiveCondition;
        observations.Set(TargetIgnited, state && state->igniteRemaining > 0);
        observations.Set(TargetFrozen, state && state->poise[Index(PoiseKind::Freeze)].activeRemaining > 0);
        observations.Set(TargetChilled, state && state->chillRemaining > 0);
        observations.Set(TargetShocked, state && state->shockRemaining > 0);
        observations.Set(TargetBleeding, state && state->bleedRemaining > 0);
        observations.Set(TargetPoisoned, state && state->activePoisonCount != 0);
        observations.Set(TargetHeavyStunned, state && state->poise[Index(PoiseKind::HeavyStun)].activeRemaining > 0);
        observations.Set(TargetPinned, state && state->poise[Index(PoiseKind::Pin)].activeRemaining > 0);
        observations.Set(TargetBlinded, state && state->debuffs.blind.seconds > 0);
        observations.Set(TargetMaimed, state && state->debuffs.maimSeconds > 0);
        observations.Set(TargetHindered, state && state->debuffs.hinderSeconds > 0);
        observations.Set(TargetDazed, state && state->debuffs.dazeSeconds > 0);
        observations.Set(TargetIncision, state && state->debuffs.incision > 0);
        observations.Set(TargetImmobilised, state && state->Immobilised());
    }

    void ApplyTargetAilmentChance(HitAilmentInput& hit, const ConditionalPassives& passives,
        PassiveObservations target, const ActorAilmentState* state) noexcept
    {
        SetTargetAilmentConditions(target, state);
        for (const auto& [condition, bonus] : passives.groups) {
            if (condition.kind < PassiveCondition::TargetLow || condition.kind >= PassiveCondition::PerStrength ||
                !target.Matches(condition)) continue;
            hit.ailmentChanceIncPct += bonus.incAilmentChancePct;
            hit.aggravatesBleed |= bonus.alwaysAggravateBleed;
            hit.stunBuildupIncPct += bonus.stunBuildupIncPct;
            hit.dazeChancePct += bonus.dazeChancePct;
            if (hit.attackHit) hit.maimChancePct += bonus.attackMaimChancePct;
            hit.modifiers[Index(AilmentKind::Bleed)].magnitudeIncPct += bonus.ailments[Index(AilmentKind::Bleed)].magnitudeIncPct;
            hit.poisonChancePct += bonus.poisonChancePct;
        }
    }

    bool ResolveTargetAilmentHit(DamagePacket& packet, const TargetAilmentHitDamage& modifiers,
        const ActorAilmentState* state, DamagePacket& ailmentDamage, PassiveObservations target) noexcept
    {
        const bool frozen = state && state->poise[Index(PoiseKind::Freeze)].activeRemaining > 0.0;
        const bool shocked = state && state->shockRemaining > 0.0;
        const bool chilled = state && state->chillRemaining > 0.0;
        const bool stunned = state && state->poise[Index(PoiseKind::HeavyStun)].activeRemaining > 0;
        const bool dazed = state && state->debuffs.dazeSeconds > 0;
        const bool pinned = state && state->poise[Index(PoiseKind::Pin)].activeRemaining > 0.0;
        const bool hasExtra = ResolveTargetAilmentExtra(packet, frozen, shocked, chilled, stunned, dazed, pinned);
        ailmentDamage = packet;
        if (!modifiers.HasModifiers()) {
            return hasExtra;
        }

        const bool ignited = state && state->igniteRemaining > 0.0;
        const bool elemental = frozen || shocked || chilled || ignited;
        const bool affected = elemental || (state && (state->bleedRemaining > 0.0 || state->activePoisonCount > 0));
        double bonusPct = modifiers.PierceHitIncrease() +
            (target.flags[static_cast<std::size_t>(PassiveCondition::TargetOpeningBlow)] ? modifiers.openingBlowDamageIncPct : 0.0) +
            (elemental ? modifiers.againstElementalAilmentsPct : 0.0) +
            (affected ? modifiers.againstAnyAilmentsPct : 0.0) +
            (ignited ? modifiers.againstIgnitedPct : 0.0) +
            (ignited ? modifiers.againstBurningPct : 0.0) +
            (frozen ? modifiers.againstFrozenPct : 0.0);
        double moreDamage = 1.0;
        double ailmentIncrease = 0.0;
        if (modifiers.conditional) {
            SetTargetAilmentConditions(target, state);
            for (const auto& [condition, bonus] : modifiers.conditional->groups) {
                if (condition.kind < PassiveCondition::TargetLow || condition.kind >= PassiveCondition::PerStrength || !target.Matches(condition)) continue;
                const double increase = bonus.incGlobalDamagePct + (modifiers.isAttack ? bonus.incAttackDamagePct : 0) +
                    (modifiers.isMelee ? bonus.incMeleeDamagePct : 0) + (modifiers.isProjectile ? bonus.projectileDamageIncPct : 0);
                moreDamage *= bonus.heavyStunDamageMore;
                if (modifiers.isMace) moreDamage *= bonus.heavyStunMaceDamageMore;
                bonusPct += bonus.hitDamageIncPct + increase + (modifiers.isProjectile ? bonus.projectileHitDamageIncPct : 0.0) +
                    (modifiers.isMelee ? bonus.weaponNodes.meleeHitIncPct : 0.0);
                ailmentIncrease += increase;
            }
        }
        // 적중에만 붙는 증폭이라 상태 이상의 기준 피해는 그대로 둔다(PoB SkillStatMap: ModFlag.Hit).
        const double moreHit = chilled ? std::max(0.0, 1.0 + modifiers.againstChilledMorePct / 100.0) : 1.0;
        if (bonusPct == 0.0 && ailmentIncrease == 0.0 && moreDamage == 1.0 && moreHit == 1.0) {
            return hasExtra;
        }
        auto basis = modifiers.basis;
        (void)ResolveTargetAilmentExtra(basis, frozen, shocked, chilled, stunned, dazed, pinned);
        for (std::size_t i = 0; i < packet.byType.size(); ++i) {
            const double delta = HitIncreaseDelta(modifiers.increasedPct[i], bonusPct);
            if (ailmentIncrease != 0) {
                const double ailmentDelta = HitIncreaseDelta(modifiers.increasedPct[i], ailmentIncrease);
                ailmentDamage.byType[i].min += basis.byType[i].min * ailmentDelta;
                ailmentDamage.byType[i].max += basis.byType[i].max * ailmentDelta;
            }
            ailmentDamage.byType[i].min *= moreDamage;
            ailmentDamage.byType[i].max *= moreDamage;
            auto& hit = packet.byType[i];
            hit.min = std::max(0.0, hit.min + basis.byType[i].min * delta) * moreDamage * moreHit;
            hit.max = std::max(0.0, hit.max + basis.byType[i].max * delta) * moreDamage * moreHit;
        }
        return true;
    }

    bool HasElementalHitDamage(const DamagePacket& packet) noexcept
    {
        for (const auto type : { DamageType::Fire, DamageType::Cold, DamageType::Lightning }) {
            if (packet.byType[static_cast<std::size_t>(type)].max > 0.0) {
                return true;
            }
        }
        return false;
    }

    void Flammability::AddHit(double fireDamage, double ailmentThreshold, double duration, double baseChancePct,
        double increasedPct, double moreMultiplier)
    {
        if (fireDamage > 0.0 && ailmentThreshold > 0.0 && duration > 0.0) {
            const auto& rule = ActiveRuleValues().ignite;
            const double magnitude = ThresholdAilmentChance(fireDamage, ailmentThreshold,
                rule.chanceMultiplier, Positive(baseChancePct), increasedPct, moreMultiplier);
            stacks_.push_back({ magnitude, duration });
        }
    }

    void Flammability::Tick(double deltaSec)
    {
        for (auto& stack : stacks_) {
            stack.remaining -= deltaSec;
        }
        std::erase_if(stacks_, [](const Stack& stack) { return stack.remaining <= 0.0; });
    }

    double Flammability::ChancePercent() const noexcept
    {
        const double cap = ActiveRuleValues().ignite.flammabilityCapPercent;
        double chance = 0.0;
        for (const auto& stack : stacks_) {
            chance += stack.chancePercent;
            if (chance >= cap) {
                return cap;
            }
        }
        return chance;
    }

    AilmentApplyResult AilmentSystem::ApplyHitAilments(std::uint32_t targetActorId, const HitAilmentInput& in,
        double elapsedSinceTick)
    {
        const auto it = states_.find(targetActorId);
        const double lastTick = it == states_.end() ? 0.0 : it->second.lastTickSec;
        return ApplyHitAilmentsAt(targetActorId, in, lastTick + Positive(elapsedSinceTick), false);
    }

    HitAilmentInput TotemBuildupInput(DamageType type, double dealtPoe, const TotemShot& shot,
        const StormPassives* storm) noexcept
    {
        HitAilmentInput in{};
        in.totemBuildup = true;
        in.targetAilmentThresholdPoe = 0.0;  // No player on-hit ailment rolls.
        if (shot.damageOverTime || type >= DamageType::Count || !Positive(dealtPoe)) return in;
        in.storm = storm;  // ApplyHitAilmentsAt owns the single #44746 multiplier.
        in.heavyStunHitPoe = dealtPoe;
        in.stunBuildupIncPct = shot.stunIncPct + shot.immobilisationIncPct;
        if (type == DamageType::Cold) {
            // The supplied damage has already passed through the monster's resistance.
            in.coldHitPoe = dealtPoe;
            in.freezeBuildupIncPct = shot.immobilisationIncPct;
        }
        return in;
    }

    AilmentApplyResult AilmentSystem::ApplyHitAilmentsAt(std::uint32_t targetActorId, const HitAilmentInput& in,
        double now, bool isMoving)
    {
        AilmentApplyResult res{};
        if (targetActorId == 0) {
            return res;
        }
        const auto& rules = ActiveRuleValues();
        // 지대는 적중이 아니다. 준 것으로 치는 피해는 점화에만 쓰고, 다른 상태 이상과 적중 효과는 일으키지 않는다.
        const bool ground = in.skill.IsGround();
        const double fireHit = IgnitionDamage(in.fireHitPoe, in.chaosHitPoe, in.chaosContributesToIgnite);
        const double physHit = ground ? 0.0 : Positive(in.physHitPoe);
        const double chaosHit = ground ? 0.0 : Positive(in.chaosHitPoe);
        const double coldHit = ground ? 0.0 : Positive(in.coldHitPoe);
        const double lightningHit = ground ? 0.0 : Positive(in.lightningHitPoe);
        const double poisonBase = physHit + chaosHit;
        const double allHit = ground ? 0.0 : poisonBase + coldHit + lightningHit + Positive(in.fireHitPoe);
        static constexpr StormPassives none{};
        const auto& storm = in.storm ? *in.storm : none;
        if (!in.totemBuildup) RefreshStormLayers(in.storm);
        const double buildup = storm.moreBuildup ? 1.4 : 1.0;
        const double dotScale = Positive(in.skill.damageOverTimeScale);
        const double ailmentThreshold = Positive(in.targetAilmentThresholdPoe);
        const bool unique = in.isBossOrDragon || in.isMapBoss;
        const double poiseThreshold = Positive(in.targetPoiseThresholdPoe) *
            rules.poise.ThresholdMultiplier(in.targetRarity, unique, in.isMapBoss);
        auto& st = states_[targetActorId];
        st.AdvanceTo(now, isMoving, in.additionalPoisonStacks);
        const bool wasSlowed = in.jaggedGround || (storm.poisonDurationVsSlowed && st.IsSlowed());
        if (!ground && in.attackHit && storm.oldBleeds) {
            for (auto& bleed : st.instances[Index(AilmentKind::Bleed)]) {
                if (bleed.originalDuration - bleed.remaining > 4.0) bleed.aggravated = true;
            }
        }
        const auto add = [this, &st, &in, &rules, &res, &storm, unique, dotScale](AilmentKind kind, double magnitude, double duration, bool aggravated = false) {
            const auto& mods = in.modifiers[Index(kind)];
            const double speed = std::max(0.01, 1.0 + mods.damageFasterPct / 100.0);
            // 스킬의 감전 효과·지속 증가(shock_effect_+%, shock_duration_+%)는 다른 증가와 더한다.
            const double skillEffectInc = kind == AilmentKind::Shock ? in.skill.shockEffectIncPct : 0.0;
            const double skillDurationInc = kind == AilmentKind::Shock ? in.skill.shockDurationIncPct :
                kind == AilmentKind::Ignite ? in.skill.igniteDurationIncPct : 0.0;
            const double igniteBonus = kind == AilmentKind::Ignite &&
                (!st.instances[Index(AilmentKind::Poison)].empty() || !st.gasPoisons.empty())
                ? storm.igniteAgainstPoisoned : 0.0;
            magnitude *= std::max(0.0, 1.0 + (in.ailmentMagnitudeIncPct + mods.magnitudeIncPct + skillEffectInc + igniteBonus) / 100.0) * speed;
            duration *= std::max(0.0, 1.0 + (mods.durationIncPct + skillDurationInc) / 100.0) / speed;
            const bool layeredChill = kind == AilmentKind::Chill && storm.HeavySnows();
            const bool layeredShock = kind == AilmentKind::Shock && storm.StrikeTwice();
            double slowFactor = 1.0;
            if (kind == AilmentKind::Chill) {
                const double raw = magnitude * 100.0 * (layeredChill ? 0.75 : 1.0);
                if (raw < rules.chill.minPercent) return false;
                magnitude = std::min(raw, layeredChill ? 35.0 : rules.chill.maxPercent) / 100.0;
                const double factor = rules.chill.SlowEffectMultiplier(in.targetRarity, unique);
                if (layeredChill) slowFactor = factor;  // apply once, after summation
                else magnitude *= factor;
            }
            if (layeredShock) magnitude *= 0.75;
            if (magnitude <= 0.0 || duration <= 0.0) return false;
            AilmentInstance instance{ magnitude, duration, aggravated, kind == AilmentKind::Ignite && in.igniteDealsChaos };
            instance.originalDuration = duration;
            instance.secondLayer = layeredChill || layeredShock;
            if (layeredShock) instance.shockEpoch = shockEpoch_;
            instance.slowFactor = slowFactor;
            instance.holyflame = kind == AilmentKind::Ignite && in.skill.holyflameStrike;
            const bool applied = AddInstance(st.instances[Index(kind)], instance);
            if (applied && kind == AilmentKind::Shock) res.shock = instance;
            // 점화 에너지는 실제로 걸린 점화의 총피해를 쓴다. 원본 타격을 환산한 배율(dotScale)만 뺀다.
            if (applied && kind == AilmentKind::Ignite && dotScale > 0.0) res.igniteTotalPoe = magnitude * duration / dotScale;
            return applied;
        };
        const auto chanceInc = [&in](AilmentKind kind) {
            return in.ailmentChanceIncPct + in.modifiers[Index(kind)].chanceIncPct;
        };
        if (!in.targetElementalImmune && ailmentThreshold > 0.0) {
            if (fireHit > 0.0 && !in.skill.neverIgnite) {
                st.flammability.AddHit(fireHit, ailmentThreshold, rules.ignite.flammabilityEnemyDurationSeconds,
                    in.igniteChancePct, chanceInc(AilmentKind::Ignite) + in.flammabilityIncPct,
                    std::max(0.0, 1.0 + in.skill.igniteChanceMorePct / 100.0));
                const bool ignites = in.skill.ignitedGround ? st.flammability.ChancePercent() >= kIgnitedGroundFlammability
                    : in.skill.alwaysIgnite || RollsHit(st.flammability.ChancePercent(), in.igniteRoll01);
                if (ignites) {
                    const double dps = fireHit * (rules.ignite.damagePercentPerMinute * kPercentPerMinuteToRatioPerSecond);
                    const double duration = rules.ignite.durationSeconds * (in.skill.blackfireBolt ? 1.2 : 1.0);
                    const double faster = std::max(0.01, in.skill.igniteFasterMult);
                    res.appliedIgnite = add(AilmentKind::Ignite, dps * dotScale * faster,
                        duration * in.skill.igniteDurationMult / faster);
                }
            }

            const double chillBase = storm.allChill ? allHit : coldHit;
            if (chillBase > 0.0 && !in.skill.neverFreezeOrChill) {
                const double chillMore = std::max(0.0, 1.0 + in.skill.chillEffectMorePct / 100.0);
                res.appliedChill = add(AilmentKind::Chill, RawChillPercent(chillBase, ailmentThreshold) / 100.0 * chillMore,
                    rules.chill.enemyDurationSeconds);
            }

            if (in.skill.chilledGroundSeconds > 0.0) {
                res.appliedChill |= add(AilmentKind::Chill, rules.chill.minPercent / 100.0, in.skill.chilledGroundSeconds);
            }

            const double shockBase = storm.allShock ? allHit : lightningHit + (in.starforgeShock ? physHit : 0.0) +
                (in.chaosContributesToShock ? chaosHit : 0.0);
            const double shockDamage = shockBase * std::max(0.0, 1.0 + in.skill.shockDamageMorePct / 100.0);
            const double shockChance = ThresholdAilmentChance(shockDamage, ailmentThreshold,
                rules.shock.chanceMultiplier, Positive(in.shockChancePct), chanceInc(AilmentKind::Shock),
                std::max(0.0, 1.0 + in.skill.shockChanceMorePct / 100.0));
            if (shockBase > 0.0 && !in.skill.neverShock && RollsHit(shockChance, in.shockRoll01)) {
                res.appliedShock = add(AilmentKind::Shock, rules.shock.effectPercent / 100.0, rules.shock.enemyDurationSeconds);
            }
        }

        if (!in.targetElementalImmune) {
            if (!in.targetFreezeImmune && !in.skill.neverFreezeOrChill && !in.skill.neverFreeze) {
                // Chaos builds Freeze after its own resistance. It contributes neither Chill nor cold damage.
                const double freezeBase = coldHit * Positive(in.coldDamageAfterResistanceMultiplier) +
                    (in.chaosContributesToFreeze ? chaosHit * Positive(in.chaosDamageAfterResistanceMultiplier) : 0.0);
                const double freezeHit = freezeBase * buildup *
                    std::max(0.0, 1.0 + in.freezeBuildupIncPct / 100.0) *
                    std::max(0.0, 1.0 + in.skill.freezeBuildupMorePct / 100.0);
                const double duration = rules.freeze.enemyDurationSeconds *
                    std::max(0.0, 1.0 + in.modifiers[Index(AilmentKind::Freeze)].durationIncPct / 100.0);
                res.appliedFreeze = AddPoiseBuildup(st.poise[Index(PoiseKind::Freeze)], freezeHit,
                    poiseThreshold * in.elementalPoiseFactor, rules.freeze.damageScale, duration, 0.0, 0.0, rules.poise);
                if (res.appliedFreeze) st.frozenByTotem = in.totemBuildup;
            }
            res.appliedElectrocute = AddPoiseBuildup(st.poise[Index(PoiseKind::Electrocute)], Positive(in.electrocuteHitPoe) * buildup,
                poiseThreshold * in.elementalPoiseFactor, rules.electrocute.damageScale, rules.electrocute.enemyDurationMilliseconds / 1000.0,
                rules.electrocute.repeatThresholdModifierPercent, rules.electrocute.repeatModifierDurationSeconds, rules.poise);
        }
        res.appliedHeavyStun = !in.skill.cannotStun && AddPoiseBuildup(st.poise[Index(PoiseKind::HeavyStun)], Positive(in.heavyStunHitPoe) * buildup *
            std::max(0.0, 1.0 + in.stunBuildupIncPct / 100.0) * std::max(0.0, 1.0 + in.skill.stunBuildupMorePct / 100.0) *
            (st.debuffs.dazeSeconds > 0 ? 1.0 + st.debuffs.extraStunRatio : 1.0),
            poiseThreshold * in.stunThresholdFactor, rules.heavyStun.damageScale, rules.heavyStun.enemyDurationMilliseconds / 1000.0,
            rules.heavyStun.repeatThresholdModifierPercent, rules.heavyStun.repeatModifierDurationSeconds, rules.poise, in.skill.crushAtRatio);
        res.appliedPin = AddPoiseBuildup(st.poise[Index(PoiseKind::Pin)], Positive(in.pinHitPoe) * buildup,
            poiseThreshold, rules.pin.damageScale, rules.pin.enemyDurationSeconds * std::max(0.0, 1.0 + in.pinDurationIncPct / 100.0),
            rules.pin.repeatThresholdModifierPercent, rules.pin.repeatModifierDurationSeconds, rules.poise);

        if (res.appliedPin && in.debuffPassives) st.debuffs.maimAfterUnpinSeconds = in.debuffPassives->maimAfterUnpinSeconds;
        const double bleedChance = Positive(in.bleedChancePct + st.debuffs.incision * st.debuffs.bleedChancePerIncision) * std::max(0.0, 1.0 + chanceInc(AilmentKind::Bleed) / 100.0);
        if (physHit > 0.0 && !in.skill.cannotBleed && !in.targetBleedImmune && RollsHit(bleedChance, in.bleedRoll01)) {
            const double dps = physHit * (rules.bleed.damagePercentPerMinute * kPercentPerMinuteToRatioPerSecond) *
                in.bleedMagnitudeMult * dotScale * std::max(0.0, 1.0 + in.skill.bleedMorePct / 100.0);
            const double baseDuration = in.bleedBaseDuration > 0.0 ? in.bleedBaseDuration : rules.bleed.durationSeconds;
            res.appliedBleed = add(AilmentKind::Bleed, dps, baseDuration, in.aggravatesBleed ||
                (in.jaggedGround && RollsHit(storm.jaggedBleedChance, in.jaggedBleedRoll)));
        }

        if (res.appliedBleed) st.debuffs.incision = 0;
        if (const auto* p = ground ? nullptr : in.debuffPassives) {
            auto& debuffs = st.debuffs;
            if (in.targetIsEnemy && p->choiceRules && p->intimidateOnImmobiliseSeconds > 0.0 &&
                (res.appliedFreeze || res.appliedPin || res.appliedHeavyStun || res.appliedElectrocute))
                debuffs.intimidateSeconds = p->intimidateOnImmobiliseSeconds;
            if (RollsHit(p->blindChancePct + (in.attackHit ? p->attackBlindChancePct : 0.0), in.blindRoll)) {
                debuffs.blind = { 4.0 * std::max(0.0, 1.0 + p->blindDurationIncPct / 100.0),
                    0.20 * std::max(0.0, 1.0 + p->blindEffectIncPct / 100.0) };
                if (in.targetIsEnemy && p->choiceRules && p->shareBlindOnHit &&
                    !p->blindImmune && !(p->blindImmuneAtFullLife && in.playerOnFullLife))
                    res.sharedBlind = debuffs.blind;
            }
            if (RollsHit(in.dazeChancePct, in.dazeRoll)) {
                debuffs.Daze(*p);
            }
            if (in.attackHit && RollsHit(in.maimChancePct, in.maimRoll)) {
                debuffs.maimSeconds = 4.0;
                res.appliedMovementSlow = true;
            }
            if (!in.attackHit && !in.otherHit && RollsHit(p->spellHinderChancePct, in.hinderRoll)) {
                debuffs.hinderSeconds = kHinderDurationSec * std::max(0.0, 1.0 + p->hinderDurationIncPct / 100.0);
                res.appliedMovementSlow = true;
            }
            if (in.attackHit && !res.appliedBleed) {
                const unsigned stacks = (RollsHit(p->incisionChancePct, in.incisionRoll) ? 1u : 0u) +
                    (RollsHit(p->tenIncisionChancePct, in.tenIncisionRoll) ? 10u : 0u);
                if (stacks) {
                    debuffs.incision = std::min(10u, debuffs.incision + stacks);
                    debuffs.physicalTakenPerIncision = p->incisionPhysicalTakenPct;
                    debuffs.bleedChancePerIncision = 10.0 * std::max(0.0, 1.0 + p->incisionEffectIncPct / 100.0);
                }
            }
        }

        const double poisonChance = Positive(in.poisonChancePct + in.skill.poisonChancePct) *
            std::max(0.0, 1.0 + chanceInc(AilmentKind::Poison) / 100.0);
        if (!in.skill.cannotPoison && poisonBase > 0.0 && RollsHit(poisonChance, in.poisonRoll01)) {
            res.appliedPoison = InflictPoison(st,
                poisonBase * dotScale * std::max(0.0, 1.0 + in.skill.poisonEffectMorePct / 100.0), rules.poison.durationSeconds,
                in.modifiers[Index(AilmentKind::Poison)], in.ailmentMagnitudeIncPct, now, in.storm, wasSlowed);
        }

        st.RefreshActive();
        if (st.IsEmpty()) {
            states_.erase(targetActorId);
        }
        return res;
    }

    void AilmentSystem::NotePoison(double now)
    {
        // #38628 reaches its cap at ten. Older entries can never matter again.
        if (recentPoisons_.size() >= 10) recentPoisons_.pop_front();
        recentPoisons_.push_back(now);
    }

    bool AilmentSystem::TrackedActor::IsSlowed() const noexcept
    {
        return !instances[Index(AilmentKind::Chill)].empty() || debuffs.maimSeconds > 0 ||
            debuffs.hinderSeconds > 0 || poise[Index(PoiseKind::Freeze)].activeRemaining > 0 ||
            poise[Index(PoiseKind::Pin)].activeRemaining > 0;
    }

    bool AilmentSystem::InflictPoison(TrackedActor& state, double base, double duration, PassiveAilmentStats mods,
        double magnitude, double now, const StormPassives* storm, bool slowed, bool gasCloud)
    {
        auto& poisons = state.instances[Index(AilmentKind::Poison)];
        if (storm) {
            if (storm->DoublePoison()) duration *= 0.5;
            if (poisons.empty() && state.gasPoisons.empty()) magnitude += storm->firstPoisonMagnitude;
            if (slowed) mods.durationIncPct += storm->poisonDurationVsSlowed;
            while (!recentPoisons_.empty() && now - recentPoisons_.front() >= kRecentlySeconds) recentPoisons_.pop_front();
            mods.durationIncPct += std::min(100.0, storm->poisonDurationPerRecent * recentPoisons_.size());
        }
        const bool applied = AddPoison(gasCloud ? state.gasPoisons : poisons, base, duration, mods, magnitude);
        if (applied) NotePoison(now);
        return applied;
    }

    bool AilmentSystem::ApplyMinionPoisonAt(
        std::uint32_t actorId, double physicalPoe, double baseDuration, double now, bool moving)
    {
        if (!actorId || !Positive(physicalPoe) || !Positive(baseDuration) || !std::isfinite(now)) return false;
        auto& state = states_[actorId];
        // Neither reset the player's extra stacks nor count toward "you poisoned recently".
        state.AdvanceTo(now, moving, std::nullopt);
        const bool applied = AddPoison(state.instances[Index(AilmentKind::Poison)],
            physicalPoe, baseDuration, {}, 0.0, true);
        state.RefreshActive();
        if (state.IsEmpty()) states_.erase(actorId);
        return applied;
    }

    bool AilmentSystem::ApplyPoisonWithoutHitAt(std::uint32_t actorId, double physicalAndChaosPoe, double baseDuration,
        const PassiveAilmentStats& modifiers, double magnitudeIncPct, double now, bool isMoving,
        std::optional<std::uint32_t> additionalPoisonStacks, const StormPassives* storm, bool jaggedGround, bool gasCloud)
    {
        if (!actorId || !(physicalAndChaosPoe > 0.0) || !(baseDuration > 0.0)) return false;
        auto& state = states_[actorId];
        state.AdvanceTo(now, isMoving, additionalPoisonStacks);
        const bool applied = InflictPoison(state, physicalAndChaosPoe, baseDuration,
            modifiers, magnitudeIncPct, now, storm, jaggedGround || state.IsSlowed(), gasCloud);
        state.RefreshActive();
        if (state.IsEmpty()) states_.erase(actorId);
        return applied;
    }

    std::vector<AilmentInstance> AilmentSystem::CapturePoisonsForSpread(std::uint32_t actorId, double now, bool moving)
    {
        AdvanceActorTo(actorId, now, moving);
        const auto it = states_.find(actorId);
        if (it == states_.end()) return {};
        auto& poisons = it->second.instances[Index(AilmentKind::Poison)];
        for (auto& poison : poisons) {
            if (poison.poisonSpreadTargets) continue;
            poison.poisonSpreadTargets = std::make_shared<std::unordered_set<std::uint32_t>>();
            poison.poisonSpreadTargets->insert(actorId);
        }
        auto captured = poisons;
        std::ranges::stable_sort(captured, [](const auto& a, const auto& b) { return Weaker(b, a); });
        return captured;
    }

    std::vector<std::uint32_t> AilmentSystem::SpreadPoisonsAt(std::span<const AilmentInstance> poisons,
        std::span<const PoisonSpreadTarget> targets, unsigned enemiesPerPoison, double hinderChancePct,
        const std::function<double()>& roll01, double hinderDurationIncPct, double now,
        std::optional<std::uint32_t> additionalPoisonStacks)
    {
        const std::size_t limit = enemiesPerPoison ? enemiesPerPoison : targets.size();
        if (!enemiesPerPoison) poisons = poisons.first(std::min<std::size_t>(poisons.size(), 1));
        std::vector<std::uint32_t> poisoned;
        for (const auto& poison : poisons) {
            std::size_t spread = 0;
            for (const auto& target : targets) {
                if (spread == limit) break;
                if (!ApplySpreadPoisonAt(target.actorId, poison, hinderChancePct, roll01(), hinderDurationIncPct, now,
                        target.moving, additionalPoisonStacks)) continue;
                ++spread;
                if (!std::ranges::contains(poisoned, target.actorId)) poisoned.push_back(target.actorId);
            }
        }
        return poisoned;
    }

    bool AilmentSystem::ApplySpreadPoisonAt(std::uint32_t actorId, const AilmentInstance& source, double hinderChancePct,
        double hinderRoll01, double hinderDurationIncPct, double now, bool moving,
        std::optional<std::uint32_t> additionalPoisonStacks)
    {
        if (!actorId || !source.poisonSpreadTargets || source.poisonSpreadTargets->contains(actorId) ||
            !Positive(source.magnitude) || !Positive(source.originalDuration)) return false;
        auto& state = states_[actorId];
        state.AdvanceTo(now, moving, additionalPoisonStacks);
        auto poison = source;
        // 전파는 같은 원천의 새 상태 이상을 부여한다. 원래 강도와 지속 시간을 쓴다.
        poison.remaining = source.originalDuration;
        const bool applied = AddInstance(state.instances[Index(AilmentKind::Poison)], std::move(poison));
        if (applied) {
            if (!source.minionPoison) NotePoison(now);
            source.poisonSpreadTargets->insert(actorId);
            if (RollsHit(hinderChancePct, hinderRoll01)) {
                auto& hinder = state.debuffs.hinderSeconds;
                hinder = std::max(hinder, kHinderDurationSec * std::max(0.0, 1.0 + hinderDurationIncPct / 100.0));
            }
        }
        state.RefreshActive();
        return applied;
    }

    bool AilmentSystem::ApplySpreadShockAt(std::uint32_t actorId, const AilmentInstance& shock, double now, bool moving)
    {
        if (!actorId || !Positive(shock.magnitude) || !Positive(shock.remaining)) return false;
        auto& state = states_[actorId];
        state.AdvanceTo(now, moving);
        auto spread = shock;
        spread.secondLayer &= shockLayers_ && shock.shockEpoch == shockEpoch_;
        const bool applied = AddInstance(state.instances[Index(AilmentKind::Shock)], spread);
        state.RefreshActive();
        return applied;
    }

    void AilmentSystem::ProliferateIgniteAndShock(
        std::uint32_t targetActorId,
        double igniteDps,
        double igniteRemaining,
        double shockRatio,
        double shockRemaining,
        bool targetElementalImmune,
        double now,
        bool isMoving,
        bool chaosIgnite, bool layeredShock, std::uint64_t shockEpoch)
    {
        if (targetActorId == 0 || targetElementalImmune) {
            return;
        }
        const double safeIgDps = Positive(igniteDps);
        const double safeIgRem = Positive(igniteRemaining);
        const double safeShRatio = layeredShock ? Positive(shockRatio) :
            std::min(Positive(shockRatio), ActiveRuleValues().shock.effectPercent / 100.0);
        const double safeShRem = Positive(shockRemaining);
        if (!(safeIgDps > 0.0 && safeIgRem > 0.0) && !(safeShRatio > 0.0 && safeShRem > 0.0)) {
            return;
        }

        auto& st = states_[targetActorId];
        st.AdvanceTo(now, isMoving);
        if (safeIgDps > 0.0 && safeIgRem > 0.0) {
            AddInstance(st.instances[Index(AilmentKind::Ignite)], { safeIgDps, safeIgRem, false, chaosIgnite });
        }
        if (safeShRatio > 0.0 && safeShRem > 0.0) {
            AilmentInstance shock{ safeShRatio, safeShRem };
            shock.shockEpoch = shockEpoch;
            shock.secondLayer = layeredShock && shockLayers_ && shockEpoch == shockEpoch_;
            AddInstance(st.instances[Index(AilmentKind::Shock)], shock);
        }
        st.RefreshActive();
    }

    void AilmentSystem::TrackedActor::AdvanceTo(double now, bool isMoving,
        std::optional<std::uint32_t> nextAdditionalPoisonStacks)
    {
        if (!std::isfinite(now) || now < advancedThroughSec) {
            return;
        }
        const auto previousPoisonStacks = additionalPoisonStacks;
        // A newly observed equipment state starts at this boundary, never in the preceding interval.
        additionalPoisonStacks = nextAdditionalPoisonStacks.value_or(additionalPoisonStacks);
        if (now == advancedThroughSec) {
            return;
        }
        const double deltaSec = now - advancedThroughSec;
        advancedThroughSec = now;
        const auto& rules = ActiveRuleValues();

        // Integrate to the hit/tick boundary before inserting new effects. A winner
        // that expires inside this interval can hand over for the rest of the interval.
        double holyUntil = 0;
        auto& ignites = instances[Index(AilmentKind::Ignite)];
        for (const auto& i : ignites)
            if (i.holyflame) holyUntil = std::max(holyUntil, i.remaining);
        pendingDamage.firePoeDamage += DamageDuring(ignites, deltaSec, 1, 1.0, false,
            pendingDamage.holyFire, holyUntil, &pendingDamage.chaosIgnitePoeDamage, &pendingDamage.holyChaosIgnite);
        pendingDamage.physPoeDamage += DamageDuring(instances[Index(AilmentKind::Bleed)], deltaSec, 1,
            rules.bleed.movingOrAggravatedMultiplier, isMoving, pendingDamage.holyBleed, holyUntil);
        pendingDamage.chaosPoeDamage += DamageDuring(instances[Index(AilmentKind::Poison)], deltaSec,
            PoisonStackLimit(previousPoisonStacks), 1.0, false, pendingDamage.holyPoison, holyUntil,
            &pendingDamage.minionPoisonPoe, &pendingDamage.holyMinionPoison);
        if (!gasPoisons.empty()) {
            pendingDamage.chaosPoeDamage += DamageDuring(gasPoisons, deltaSec, 1, 1.0, false, pendingDamage.holyPoison, holyUntil);
            for (auto& gas : gasPoisons) gas.remaining -= deltaSec;
            std::erase_if(gasPoisons, [](const auto& gas) { return gas.remaining <= 0; });
        }
        for (auto& group : instances) {
            for (auto& instance : group) {
                instance.remaining -= deltaSec;
            }
            std::erase_if(group, [](const AilmentInstance& instance) { return instance.remaining <= 0.0; });
        }
        debuffs.Advance(deltaSec);
        const double pinLeft = poise[Index(PoiseKind::Pin)].activeRemaining;
        if (pinLeft > 0 && pinLeft <= deltaSec && debuffs.maimAfterUnpinSeconds > 0) {
            debuffs.maimSeconds = std::max(debuffs.maimSeconds, debuffs.maimAfterUnpinSeconds - (deltaSec - pinLeft));
            debuffs.maimAfterUnpinSeconds = 0;
        }
        for (auto& buildup : poise) {
            const double decaySeconds = std::max(0.0, deltaSec - buildup.decayDelayRemaining);
            buildup.decayDelayRemaining = std::max(0.0, buildup.decayDelayRemaining - deltaSec);
            buildup.ratio = std::max(0.0, buildup.ratio - decaySeconds * rules.poise.enemyDecayPercentPerSecond / 100.0);
            buildup.activeRemaining = std::max(0.0, buildup.activeRemaining - deltaSec);
            buildup.repeatModifierRemaining = std::max(0.0, buildup.repeatModifierRemaining - deltaSec);
        }
        flammability.Tick(deltaSec);
    }

    void AilmentSystem::TrackedActor::RefreshActive()
    {
        const auto ignite = Strongest(instances[Index(AilmentKind::Ignite)]);
        igniteDps = ignite.magnitude;
        igniteRemaining = ignite.remaining;
        igniteDealsChaos = ignite.chaosIgnite;
        const auto& ignites = instances[Index(AilmentKind::Ignite)];
        debuffs.holyflameIgnite = std::any_of(ignites.begin(), ignites.end(),
            [](const auto& i) { return i.holyflame && i.remaining > 0; });

        const auto chill = StrongestLayers(instances[Index(AilmentKind::Chill)], true);
        chillRatio = chill.magnitude;
        chillRemaining = chill.remaining;

        const auto& shocks = instances[Index(AilmentKind::Shock)];
        const auto shock = StrongestLayers(shocks, false, &strongestShock);
        layeredShock = shock.secondLayer;
        shockEpoch = shock.shockEpoch;
        shockRatio = shock.magnitude;
        shockRemaining = shock.remaining;

        const auto bleed = Strongest(instances[Index(AilmentKind::Bleed)]);
        bleedDps = bleed.magnitude;
        bleedRemaining = bleed.remaining;
        bleedAggravated = bleed.aggravated;
        activePoisonCount = std::min(instances[Index(AilmentKind::Poison)].size(), PoisonStackLimit(additionalPoisonStacks)) + !gasPoisons.empty();
    }

    bool AilmentSystem::TrackedActor::IsEmpty() const noexcept
    {
        return gasPoisons.empty() && !debuffs.Active() && pendingDamage.TotalPoe() <= 0.0 && flammability.IsEmpty() &&
            std::ranges::all_of(poise, &PoiseBuildup::IsEmpty) &&
            std::ranges::all_of(instances, [](const auto& group) { return group.empty(); });
    }

    void AilmentSystem::AdvanceActorTo(std::uint32_t actorId, double now, bool isMoving)
    {
        const auto it = states_.find(actorId);
        if (it == states_.end()) return;
        it->second.AdvanceTo(now, isMoving);
        it->second.RefreshActive();
        if (it->second.IsEmpty()) {
            states_.erase(it);
        }
    }

    AilmentTickDamage AilmentSystem::TickActor(std::uint32_t actorId, double deltaSec, bool isMoving)
    {
        const auto it = states_.find(actorId);
        if (it == states_.end() || Positive(deltaSec) <= 0.0) return {};
        return TickActorAt(actorId, it->second.lastTickSec + deltaSec, isMoving);
    }

    AilmentTickDamage AilmentSystem::TickActorAt(std::uint32_t actorId, double now, bool isMoving,
        std::optional<std::uint32_t> additionalPoisonStacks)
    {
        const auto it = states_.find(actorId);
        if (it == states_.end()) return {};
        auto& st = it->second;
        st.AdvanceTo(now, isMoving, additionalPoisonStacks);
        st.lastTickSec = now;
        st.RefreshActive();
        const auto damage = std::exchange(st.pendingDamage, {});
        if (st.IsEmpty()) {
            states_.erase(it);
        }
        return damage;
    }

    void AilmentSystem::ClearAilment(std::uint32_t actorId, AilmentKind kind)
    {
        const auto it = states_.find(actorId);
        if (it == states_.end()) return;
        auto& st = it->second;
        if (kind == AilmentKind::Freeze) {
            st.poise[Index(PoiseKind::Freeze)] = {};
        } else if (Index(kind) < st.instances.size()) {
            st.instances[Index(kind)].clear();
            if (kind == AilmentKind::Poison) st.gasPoisons.clear();
        }
        st.RefreshActive();
        if (st.IsEmpty()) {
            states_.erase(it);
        }
    }

    bool AilmentSystem::HasElementalAilment(std::uint32_t actorId, AilmentKind kind, double now) const noexcept
    {
        const auto it = states_.find(actorId);
        if (it == states_.end()) return false;
        const auto& st = it->second;
        const double elapsed = std::max(0.0, now - st.advancedThroughSec);
        switch (kind) {
        case AilmentKind::Freeze: return st.poise[Index(PoiseKind::Freeze)].activeRemaining > elapsed;
        case AilmentKind::Shock:
        case AilmentKind::Ignite:
            return std::ranges::any_of(st.instances[Index(kind)],
                [elapsed](const AilmentInstance& instance) { return instance.remaining > elapsed; });
        default: return false;
        }
    }

    std::optional<AilmentKind> AilmentSystem::ConsumableAilment(std::uint32_t actorId, double now) const noexcept
    {
        for (const auto kind : { AilmentKind::Freeze, AilmentKind::Shock, AilmentKind::Ignite }) {
            if (HasElementalAilment(actorId, kind, now)) return kind;
        }
        return std::nullopt;
    }

    bool AilmentSystem::ConsumeAilment(std::uint32_t actorId, AilmentKind kind, double now, bool isMoving, bool keep, bool reapplyShock)
    {
        const auto it = states_.find(actorId);
        if (it == states_.end()) return false;
        auto& st = it->second;
        st.AdvanceTo(now, isMoving);
        st.RefreshActive();
        if (!HasElementalAilment(actorId, kind, now)) return false;
        if (!keep && kind == AilmentKind::Shock && reapplyShock) {
            auto& group = st.instances[Index(kind)];
            auto strongest = Strongest(group);
            if (strongest.originalDuration > 0.0) strongest.remaining = strongest.originalDuration;
            group.assign(1, strongest);
            st.RefreshActive();
        } else if (!keep) ClearAilment(actorId, kind);
        return true;
    }

    void AilmentSystem::ApplyMaim(std::uint32_t actorId, double nowSeconds, bool moving)
    {
        auto& actor = states_[actorId];
        actor.AdvanceTo(nowSeconds, moving);
        // Same Maim duration as the on-hit passive in ApplyHitAilmentsAt.
        auto& maim = actor.debuffs.maimSeconds;
        maim = std::max(maim, 4.0);
        actor.RefreshActive();
    }

    void AilmentSystem::RemoveActor(std::uint32_t actorId)
    {
        states_.erase(actorId);
    }

    bool AilmentSystem::RefreshStormLayers(const StormPassives* current) noexcept
    {
        const bool chill = current && current->HeavySnows();
        const bool shock = current && current->StrikeTwice();
        const bool dropChill = chillLayers_ && !chill;
        const bool dropShock = shockLayers_ && !shock;
        chillLayers_ = chill;
        shockLayers_ = shock;
        if (!dropChill && !dropShock) return false;
        // Invalidate even copies awaiting delayed spread. Reallocating the node
        // only permits newly inflicted layers to combine with one another.
        if (dropShock) ++shockEpoch_;
        bool speedChanged = false;
        for (auto& [id, state] : states_) {
            const double oldSlow = state.chillRatio;
            if (dropChill) {
                for (auto& layer : state.instances[Index(AilmentKind::Chill)]) {
                    if (!layer.secondLayer) continue;
                    layer.magnitude *= layer.slowFactor;
                    layer.slowFactor = 1.0;
                    layer.secondLayer = false;
                }
            }
            if (dropShock) {
                for (auto& layer : state.instances[Index(AilmentKind::Shock)]) layer.secondLayer = false;
            }
            state.RefreshActive();
            speedChanged |= oldSlow != state.chillRatio;
        }
        return speedChanged;
    }

    void AilmentSystem::ClearAll()
    {
        chillLayers_ = shockLayers_ = false;
        ++shockEpoch_;
        states_.clear();
        recentPoisons_.clear();
    }

    double AilmentSystem::ShockDamageMultiplier(std::uint32_t actorId) const noexcept
    {
        const auto it = states_.find(actorId);
        if (it == states_.end() || it->second.shockRemaining <= 0.0) {
            return 1.0;
        }
        return 1.0 + it->second.shockRatio;
    }

    double AilmentSystem::ChillSlowRatio(std::uint32_t actorId) const noexcept
    {
        const auto it = states_.find(actorId);
        if (it == states_.end() || it->second.chillRemaining <= 0.0) {
            return 0.0;
        }
        return it->second.chillRatio;
    }

    bool AilmentSystem::IsChilledOrFrozen(std::uint32_t actorId) const noexcept
    {
        return IsFrozen(actorId) || ChillSlowRatio(actorId) > 0.0;
    }

    double AilmentSystem::FlammabilityChancePercent(std::uint32_t actorId) const noexcept
    {
        const auto* state = GetState(actorId);
        return state ? state->flammability.ChancePercent() : 0.0;
    }

    void AilmentSystem::IntimidateWhenHit(std::uint32_t actorId, double now, const PassiveStatTotals& passives, bool moving)
    {
        if (!actorId || !passives.choiceRules || passives.intimidateWhenHitSeconds <= 0.0) return;
        auto& actor = states_[actorId];
        actor.AdvanceTo(now, moving);
        actor.debuffs.intimidateSeconds = std::max(actor.debuffs.intimidateSeconds, passives.intimidateWhenHitSeconds);
    }

    void AilmentSystem::DazeOnBlock(std::uint32_t actorId, double now, const PassiveStatTotals& passives, bool moving)
    {
        if (!actorId) return;
        auto& actor = states_[actorId];
        actor.AdvanceTo(now, moving);
        actor.debuffs.Daze(passives);
    }

    void AilmentSystem::WitherOnEntry(std::uint32_t actorId, double now, const PassiveStatTotals& passives, bool moving)
    {
        if (!actorId || passives.witherPresenceSeconds <= 0) return;
        auto& actor = states_[actorId];
        actor.AdvanceTo(now, moving);
        auto& debuffs = actor.debuffs;
        if (debuffs.witherSeconds > 0) return;
        debuffs.witherSeconds = passives.witherPresenceSeconds;
        // #44373 applies one stack on entry. PoB CalcPerform.lua: 0.23.1 ChaosDamageTaken,
        // 0.25.0 DamageTakenOverTime. Keep the type separate from the owner's current keystone.
        const double effect = 5.0 * std::max(0.0, 1.0 + passives.witherMagnitudeIncPct / 100.0);
        debuffs.chaosTakenPct = passives.choiceRules ? 0.0 : effect;
        debuffs.witheredDotTakenPct = passives.choiceRules ? std::floor(effect) : 0.0;
        debuffs.witheredDamageReductionPct = passives.witherEnemyDamageReductionPct;
    }

    void AilmentSystem::ForceFreezeForTest(std::uint32_t actorId, double now, double durationSec)
    {
        auto& st = states_[actorId];
        // 기준 시각을 먼저 맞추지 않으면 다음 진행이 0초부터 지금까지를 한꺼번에 지나간 것으로 본다.
        st.AdvanceTo(now, false);
        st.poise[Index(PoiseKind::Freeze)].activeRemaining = std::max(0.0, durationSec);
        st.frozenByTotem = false;
    }

    bool AilmentSystem::IsFrozen(std::uint32_t actorId) const noexcept
    {
        const auto it = states_.find(actorId);
        return it != states_.end() && it->second.poise[Index(PoiseKind::Freeze)].activeRemaining > 0.0;
    }

    const ActorAilmentState* AilmentSystem::GetState(std::uint32_t actorId) const noexcept
    {
        const auto it = states_.find(actorId);
        return it == states_.end() ? nullptr : &it->second;
    }

    std::vector<std::uint32_t> AilmentSystem::ActiveActorIds() const
    {
        std::vector<std::uint32_t> out;
        out.reserve(states_.size());
        for (const auto& [id, _] : states_) {
            out.push_back(id);
        }
        return out;
    }
}
