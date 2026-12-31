#pragma once

#include "core/StormPassives.h"
#include "core/Types.h"
#include "core/PassiveStatParser.h"
#include "core/WeaponClass.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace SkyrimPoE::Core
{
    struct TargetAilmentHitDamage;
    struct TargetCriticalBonus;
    struct TotemShot;
    // A cold hit can freeze and chill at the same time. Only chill drains stamina.
    struct PlayerColdState
    {
        double freezeRemainingSec{}, chillRemainingSec{}, chillEffectMultiplier = 1.0, pendingStaminaDrain{};
        void ClearChill() noexcept
        {
            chillRemainingSec = pendingStaminaDrain = 0.0;
            chillEffectMultiplier = 1.0;
        }
        void ApplyCold(AilmentKind kind, double duration, double effect, bool chillImmune) noexcept
        {
            if (kind == AilmentKind::Freeze) freezeRemainingSec = duration;
            if (chillImmune) ClearChill();
            else {
                chillRemainingSec = duration;
                chillEffectMultiplier = effect;
            }
        }
        void AdvanceCold(double seconds) noexcept
        {
            pendingStaminaDrain += 6.0 * chillEffectMultiplier * std::min(seconds, chillRemainingSec);
            freezeRemainingSec = std::max(0.0, freezeRemainingSec - seconds);
            chillRemainingSec = std::max(0.0, chillRemainingSec - seconds);
        }
    };

    struct AilmentInstance
    {
        double magnitude = 0.0;  // DPS for damaging ailments, effect ratio otherwise
        double remaining = 0.0;
        bool aggravated = false;
        bool chaosIgnite = false;
        double originalDuration = 0.0;
        // 중독 한 건의 전파가 같은 액터로 되돌아오지 않도록 복제본끼리 공유한다.
        std::shared_ptr<std::unordered_set<std::uint32_t>> poisonSpreadTargets;
        bool holyflame{};
        bool secondLayer{};
        double slowFactor = 1.0;
        std::uint64_t shockEpoch{};
        bool minionPoison{};
    };

    class Flammability
    {
    public:
        void AddHit(double fireDamage, double ailmentThreshold, double duration, double baseChancePct = 0.0,
            double increasedPct = 0.0, double moreMultiplier = 1.0);
        void Tick(double deltaSec);
        [[nodiscard]] double ChancePercent() const noexcept;
        [[nodiscard]] bool IsEmpty() const noexcept { return stacks_.empty(); }

    private:
        struct Stack
        {
            double chancePercent;
            double remaining;
        };
        std::vector<Stack> stacks_;
    };

    [[nodiscard]] double ThresholdAilmentChance(double damage, double threshold, double coefficient,
        double base = 0.0, double increased = 0.0, double more = 1.0) noexcept;
    [[nodiscard]] double RawChillPercent(double coldDamage, double ailmentThreshold) noexcept;
    [[nodiscard]] DamagePacket RollSpellDamagePacket(const DamagePacket& packet, double roll01, double multiplier) noexcept;
    [[nodiscard]] bool ResolveTargetAilmentExtra(DamagePacket& packet, bool frozen, bool shocked, bool chilled, bool stunned = false, bool dazed = false, bool pinned = false) noexcept;
    [[nodiscard]] bool HasElementalHitDamage(const DamagePacket& packet) noexcept;

    enum class PoiseKind : std::uint8_t { Freeze, Electrocute, HeavyStun, Pin, Count };

    struct PoiseBuildup
    {
        double ratio = 0.0;
        double decayDelayRemaining = 0.0;
        double activeRemaining = 0.0;
        double repeatModifierRemaining = 0.0;

        [[nodiscard]] bool IsEmpty() const noexcept
        {
            return ratio <= 0.0 && activeRemaining <= 0.0 && repeatModifierRemaining <= 0.0;
        }
    };

    // KeywordPopups.Blind (1.0) affects both ratings. Decision 207 keeps player attacks accurate.
    struct BlindEffect
    {
        double seconds{}, ratingLoss{};

        void Advance(double dt) noexcept { seconds = std::max(0.0, seconds - dt); }
        [[nodiscard]] double Factor() const noexcept
        {
            return seconds > 0.0 ? std::max(0.0, 1.0 - ratingLoss) : 1.0;
        }
    };

    // PoB 0.23.1 Modules/ConfigOptions.lua (Dazed, Maimed, Hindered, IncisionStack)
    // and Modules/CalcPerform.lua (Blind). Base durations from 0.5 KeywordPopups.
    struct EnemyDebuffs
    {
        BlindEffect blind;
        double dazeSeconds{}, extraStunRatio{};
        double maimAfterUnpinSeconds{};
        double maimSeconds{}, hinderSeconds{};
        double witherSeconds{}, chaosTakenPct{}, witheredDamageReductionPct{};
        double intimidateSeconds{};
        bool holyflameIgnite{};
        // KeywordPopups.Intimidate. The same timed effect increases damage taken and reduces damage dealt.
        [[nodiscard]] double IntimidatePct() const noexcept { return intimidateSeconds > 0.0 ? 10.0 : 0.0; }
        double witheredDotTakenPct{};  // PoE2 1.0, applied to player-owned DoT of any damage type.
        unsigned incision{};
        double physicalTakenPerIncision{};
        double bleedChancePerIncision{};

        void Daze(const PassiveStatTotals& p) noexcept
        {
            dazeSeconds = 8.0 * std::max(0.0, 1.0 + p.dazeDurationIncPct / 100.0);
            extraStunRatio = 0.50 * std::max(0.0, 1.0 + p.dazeMagnitudeIncPct / 100.0);
        }
        void Advance(double dt) noexcept
        {
            blind.Advance(dt);
            dazeSeconds = std::max(0.0, dazeSeconds - dt);
            witherSeconds = std::max(0.0, witherSeconds - dt);
            intimidateSeconds = std::max(0.0, intimidateSeconds - dt);
            maimSeconds = std::max(0.0, maimSeconds - dt);
            hinderSeconds = std::max(0.0, hinderSeconds - dt);
        }
        bool Active() const noexcept { return blind.seconds || dazeSeconds || maimSeconds || hinderSeconds || witherSeconds || intimidateSeconds || incision; }
        double AccuracyFactor() const noexcept { return blind.Factor(); }
    };

    struct ActorAilmentState
    {
        EnemyDebuffs debuffs;
        double igniteDps = 0.0;
        double igniteRemaining = 0.0;
        bool igniteDealsChaos = false;

        double chillRatio = 0.0;
        double chillRemaining = 0.0;

        double shockRatio = 0.0;
        double shockRemaining = 0.0;

        double bleedDps = 0.0;
        double bleedRemaining = 0.0;
        bool bleedAggravated = false;

        std::size_t activePoisonCount = 0;
        Flammability flammability;
        std::array<PoiseBuildup, static_cast<std::size_t>(PoiseKind::Count)> poise{};
        double strongestShock = 0.0;  // Never spread a sum of two shocks as one.
        bool layeredShock = false;
        std::uint64_t shockEpoch{};
        bool frozenByTotem = false;
        [[nodiscard]] bool Immobilised() const noexcept
        {
            return std::ranges::any_of(poise, [](const auto& p) { return p.activeRemaining > 0; });
        }
        [[nodiscard]] bool FrozenByPlayer() const noexcept
        {
            return !frozenByTotem && poise[static_cast<std::size_t>(PoiseKind::Freeze)].activeRemaining > 0;
        }
    };

    void SetTargetAilmentConditions(PassiveObservations& observations, const ActorAilmentState* state) noexcept;
    // Scale both packets by the same critical correction, without copying hit-only bonuses to ailments.
    bool ApplyTargetCritical(DamagePacket& hit, DamagePacket& ailments, const TargetCriticalBonus& bonus,
        bool staggered, const PassiveFlags& target, const ActorAilmentState* state, double markPct = 0.0) noexcept;
    bool ResolveTargetAilmentHit(DamagePacket& packet, const TargetAilmentHitDamage& modifiers,
        const ActorAilmentState* state, DamagePacket& ailmentDamage, PassiveObservations target = {}) noexcept;

    // P4b-2: 세대 1(PoE2) 피해원 한 건이 상태 이상에 거는 스킬 스탯. 기본값은 아무 영향이 없다(세대 0 경로 그대로).
    // 점화와 인화성의 바탕이 되는 피해. 카오스는 점화에 기여하는 패시브가 있을 때만 더한다.
    [[nodiscard]] inline double IgnitionDamage(double fire, double chaos, bool chaosContributes) noexcept
    {
        const auto positive = [](double value) { return std::isfinite(value) ? std::max(0.0, value) : 0.0; };
        return positive(fire) + (chaosContributes ? positive(chaos) : 0.0);
    }

    struct SkillAilmentModifiers
    {
        double chillEffectMorePct = 0.0;    // active_skill_chill_effect_+%_final
        double freezeBuildupMorePct = 0.0;  // active_skill_hit_damage_freeze_multiplier_+%_final
        double shockChanceMorePct = 0.0;    // active_skill_shock_chance_+%_final
        double shockEffectIncPct = 0.0;     // shock_effect_+%
        double shockDamageMorePct = 0.0;    // active_skill_shock_as_though_damage_+%_final
        double igniteFasterMult = 1.0;
        double igniteDurationMult = 1.0;
        double igniteDurationIncPct = 0.0;
        double igniteChanceMorePct = 0.0;   // active_skill_ignite_chance_+%_final(인화성 강도 증폭)
        double shockDurationIncPct = 0.0;   // shock_duration_+%
        double poisonEffectMorePct = 0.0;   // active_skill_poison_effect_+%_final
        double stunBuildupMorePct = 0.0;    // active_skill_hit_damage_stun_multiplier_+%_final
        // 게임 표 keywordpopups의 IgnitedGround·ChilledGround: 적중이 아니라 지대에 서 있는 동안의 적용이다.
        bool ignitedGround = false;         // 인화성은 똑같이 쌓이지만 굴리지 않고 50%에 닿을 때만 점화한다
        double chilledGroundSeconds = 0.0;  // 피해 없이 최소 강도로 냉각하고, 지대를 벗어나면 이 시간 뒤 풀린다
        [[nodiscard]] bool IsGround() const noexcept { return ignitedGround || chilledGroundSeconds > 0.0; }
        bool neverFreezeOrChill = false;    // never_freeze_or_chill
        bool neverFreeze = false;           // never_freeze: 동결만 쌓지 않고 냉각은 건다
        bool neverShock = false;            // never_shock
        bool neverIgnite = false;           // never_ignite: 인화성도 쌓지 않는다
        bool skipHeavyStun = false;         // 같은 적중의 다른 판정이 이미 강한 기절을 쌓았다(마법부여 무기의 원소 판정)
        bool cannotStun = false;            // cannot_stun: 이 적중은 다른 적중 효과를 유지한다.
        bool nonWeaponNonMelee = false;     // 공격 조건은 유지하되 무기·근접 기절 축적은 제외한다.
        AttackHand hand = AttackHand::Main;  // 무기 자체의 기절 축적을 고르는 손
        std::optional<bool> offHandMace;
        bool projectile = false;
        double poisonChancePct = 0.0;
        bool blackfireBolt = false;
        bool holyflameStrike{};
        bool alwaysIgnite = false;  // This hit only. Never add a forced roll to flammability.
        // 점화·출혈·중독의 크기에만 곱한다. 확률, 누적과 에너지에는 넣지 않는다. 피해를 EstimateVanillaHitPoe로 올린 쪽이
        // 그때 쓴 레벨로 MapSystem::VanillaHitDamageScale을 넣는다(결정 553).
        double damageOverTimeScale = 1.0;
        bool cannotPoison = false;         // 카오스 피해 금지는 물리 피해 기반의 중독도 금지한다.
        HeavyStunCharges heavyStunCharges;
        bool twoHandMelee = false;
        bool rageMeleeHit = false;
        double rageSupport{};
        bool rageAxeHit = false;
        std::optional<double> damageDealtPoe;
        // Snapshot the hand at impact, before a queued hit can observe different equipment.
        double weaponArmourBreak = 0.0;
        double weaponSunderChancePct = 0.0;
        double skillArmourBreakIncPct{};
        bool cannotBreakArmour = false;  // Payoff attacks must not replenish their own consumed break.
        bool cannotBleed{};
        double bleedMorePct{};
        double crushAtRatio{};  // Heavy Stun buildup required before a Crushing Blow.

        [[nodiscard]] double HitArmourBreak(const PassiveStatTotals& p, bool attack, double damage) const noexcept
        {
            if (cannotBreakArmour) return 0.0;
            const double local = p.choiceRules && attack && !skipHeavyStun && !nonWeaponNonMelee && !projectile
                ? weaponArmourBreak : 0.0;
            return local + damageDealtPoe.value_or(damage) * p.armourBreakHitPct / 100.0;
        }

        [[nodiscard]] double StunBuildupIncrease(const PassiveStatTotals& passives, bool attack,
            double weaponLocalPct, bool mainHandMace) const noexcept
        {
            const bool weaponAttack = attack && !nonWeaponNonMelee;
            const bool melee = weaponAttack && !projectile;
            return passives.stunBuildupIncPct +
                (projectile ? passives.projectileStunBuildupIncPct : melee ? passives.meleeStunBuildupIncPct : 0.0) +
                (weaponAttack ? weaponLocalPct : 0.0) +
                (melee && offHandMace.value_or(mainHandMace) ? passives.maceStunBuildupIncPct : 0.0);
        }

        [[nodiscard]] bool IsNeutral() const noexcept
        {
            return igniteFasterMult == 1.0 && igniteDurationMult == 1.0 && igniteDurationIncPct == 0.0 &&
                igniteChanceMorePct == 0.0 && chillEffectMorePct == 0.0 && freezeBuildupMorePct == 0.0 && shockChanceMorePct == 0.0 &&
                shockEffectIncPct == 0.0 && shockDamageMorePct == 0.0 && shockDurationIncPct == 0.0 &&
                poisonEffectMorePct == 0.0 && stunBuildupMorePct == 0.0 && !neverFreezeOrChill && !neverFreeze && !neverShock && !neverIgnite && !skipHeavyStun && !cannotStun && !projectile &&
                poisonChancePct == 0.0 && !cannotPoison && !blackfireBolt && !holyflameStrike && !alwaysIgnite && !nonWeaponNonMelee &&
                !cannotBleed && bleedMorePct == 0.0 && crushAtRatio == 0.0;
        }
    };

    // 이 적중이 냉기·번개로 이미 판정한 몫(0~1). 같은 무기의 마법부여(결정 400)는 남은 몫만 판정한다.
    struct WeaponAilmentElements
    {
        double cold{}, lightning{};

        // 활 젬이 그 원소를 내면 마법부여는 다시 판정하지 않는다.
        static WeaponAilmentElements FromHit(const DamagePacket& hit) noexcept
        {
            return { hit.byType[static_cast<std::size_t>(DamageType::Cold)].Average() > 0.0 ? 1.0 : 0.0,
                     hit.byType[static_cast<std::size_t>(DamageType::Lightning)].Average() > 0.0 ? 1.0 : 0.0 };
        }
        // 무기 옵션과 패시브의 원소는 피해에서 차지한 만큼만 뺀다. 전부 빼면 작은 냉기 옵션이 냉기 마법부여를 꺼 버린다.
        static WeaponAilmentElements ShareOf(const DamagePacket& hit) noexcept
        {
            const double total = hit.TotalAverage();
            if (!(total > 0.0)) return {};
            return { hit.byType[static_cast<std::size_t>(DamageType::Cold)].Average() / total,
                     hit.byType[static_cast<std::size_t>(DamageType::Lightning)].Average() / total };
        }
        double Left(DamageType type) const noexcept
        {
            return 1.0 - (type == DamageType::Cold ? cold : type == DamageType::Lightning ? lightning : 0.0);
        }
        bool Includes(DamageType type) const noexcept { return !(Left(type) > 0.0); }
    };

    // 결정 400: 냉기·번개 마법부여 무기의 동결·감전 판정. 바닐라 무기 피해는 PoE 단위가 없으므로, 그 적중이 깎은 생명이 대상 최대
    // 생명에서 차지하는 몫을 그 레벨의 상태 이상 문턱(번개)·포이즈 문턱 절반(냉기)에 곱해 PoE 피해로 본다. 낮은 레벨에서는 둘 다 몬스터
    // 생명과 같지만 높은 레벨에서는 문턱만 훨씬 커지므로 생명을 쓰지 않는다(레벨과 관계없이 잡는 데 드는 타수로 정해짐).
    [[nodiscard]] double WeaponElementHitPoe(DamageType element, double lifeDamage, double targetMaxLife, std::uint32_t monsterLevel) noexcept;
    // 원소 공격 스킬의 값: 동결 누적 +100%(Ice Shard·Freezing Shards), 감전 확률 +200%(Lightning Bolt·Rail Shot). PoB2 0.23.1.
    inline constexpr SkillAilmentModifiers kWeaponElementModifiers{
        .freezeBuildupMorePct = 100.0, .shockChanceMorePct = 200.0, .skipHeavyStun = true };

    enum class ChaosAilment : std::uint8_t { Ignite, Freeze, Shock, None };

    // #42427. No client weights are exposed. Choose the first of three uniformly,
    // then one of the other two every two seconds of unpaused time.
    struct Unravelling
    {
        ChaosAilment current = ChaosAilment::None;
        double elapsed = 0.0;

        template <class Pick>
        ChaosAilment Advance(bool active, double dt, Pick&& pick)
        {
            if (!active) {
                *this = {};
                return current;
            }
            if (current == ChaosAilment::None) current = static_cast<ChaosAilment>(pick(3u));
            if (std::isfinite(dt) && dt > 0.0) elapsed += dt;
            // Engine frames are normally fractions of a second. Discard stale history
            // after a long freeze, retaining the phase within the current interval.
            if (elapsed > 256.0) {
                current = static_cast<ChaosAilment>(pick(3u));
                elapsed = std::fmod(elapsed, 2.0);
            }
            while (elapsed >= 2.0) {
                elapsed -= 2.0;
                current = static_cast<ChaosAilment>((static_cast<unsigned>(current) + 1u + pick(2u)) % 3u);
            }
            return current;
        }
    };

    struct HitAilmentInput
    {
        SkillAilmentModifiers skill{};

        double physHitPoe = 0.0;
        double fireHitPoe = 0.0;
        double coldHitPoe = 0.0;
        double coldDamageAfterResistanceMultiplier = 1.0;
        double lightningHitPoe = 0.0;
        double chaosHitPoe = 0.0;
        double chaosDamageAfterResistanceMultiplier = 1.0;

        double targetAilmentThresholdPoe = 100.0;
        double targetPoiseThresholdPoe = 100.0;
        double elementalPoiseFactor = 1.0;
        double stunThresholdFactor = 1.0;
        // The damage already reflects the hit. A critical strike does not guarantee any ailment.
        bool isCrit = false;
        bool isBossOrDragon = false;
        bool isMapBoss = false;
        MonsterRarity targetRarity = MonsterRarity::Normal;
        bool starforgeShock = false;         // Starforge: 물리 피해로 감전 부여 가능
        bool targetElementalImmune = false;  // Purity of Elements 등 원소 상태이상 면역
        bool targetFreezeImmune = false;     // Wanderlust / 정화의 참
        bool targetBleedImmune = false;      // 정화의 참

        bool aggravatesBleed = false;
        bool chaosContributesToIgnite = false;
        bool chaosContributesToFreeze = false;
        bool chaosContributesToShock = false;
        bool igniteDealsChaos = false;
        void SetChaosAilments(const PassiveStatTotals& passives, bool fireSpell,
            ChaosAilment cycle = ChaosAilment::None) noexcept
        {
            // #3781 and #42680 can enable the same contribution. Only #42680 changes the DoT type.
            if (!passives.unravelling) cycle = ChaosAilment::None;
            chaosContributesToIgnite = (passives.choiceRules && (passives.chaosCanIgnite || cycle == ChaosAilment::Ignite)) ||
                (fireSpell && passives.chaosFireSpellIgniteMagnitude);
            chaosContributesToFreeze = passives.choiceRules && (passives.chaosCanFreeze || cycle == ChaosAilment::Freeze);
            chaosContributesToShock = passives.choiceRules && (passives.chaosCanShock || cycle == ChaosAilment::Shock);
            igniteDealsChaos = fireSpell && passives.fireSpellIgniteDealsChaos;
        }
        double flammabilityIncPct = 0.0;
        double freezeBuildupIncPct = 0.0;
        double ailmentChanceIncPct = 0.0;
        double ailmentMagnitudeIncPct = 0.0;
        double bleedBaseDuration = 0.0;
        double bleedMagnitudeMult = 1.0;
        std::array<PassiveAilmentStats, static_cast<std::size_t>(AilmentKind::Count)> modifiers{};

        double igniteChancePct = 0.0;
        double shockChancePct = 0.0;
        double bleedChancePct = 0.0;
        double poisonChancePct = 0.0;
        std::optional<std::uint32_t> additionalPoisonStacks;
        double igniteRoll01 = 0.5;
        double shockRoll01 = 0.5;
        double bleedRoll01 = 0.5;
        double poisonRoll01 = 0.5;

        // P4 effects supply the damage that contributes to these kinds of buildup.
        double electrocuteHitPoe = 0.0;
        double stunBuildupIncPct{};
        double pinDurationIncPct{};
        const PassiveStatTotals* debuffPassives{};  // borrowed for the synchronous ApplyHit only
        bool attackHit{};
        bool otherHit{};  // 공격도 주문도 아닌 적중. 주문 한정 효과를 받지 않는다.
        bool targetIsEnemy{};
        bool playerOnFullLife{};
        double dazeChancePct{};
        double maimChancePct{};
        double blindRoll{}, dazeRoll{}, maimRoll{}, hinderRoll{}, incisionRoll{}, tenIncisionRoll{};
        double heavyStunHitPoe = 0.0;
        double pinHitPoe = 0.0;
        const StormPassives* storm{};  // Borrowed during synchronous application.
        bool jaggedGround{};
        double jaggedBleedRoll = 1.0;
        bool totemBuildup{};
    };

    [[nodiscard]] HitAilmentInput TotemBuildupInput(DamageType type, double dealtPoe, const TotemShot& shot,
        const StormPassives* storm) noexcept;

    void ApplyTargetAilmentChance(HitAilmentInput& hit, const ConditionalPassives& passives,
        PassiveObservations target, const ActorAilmentState* state) noexcept;

    struct AilmentApplyResult
    {
        bool appliedIgnite = false;
        bool appliedChill = false;
        bool appliedFreeze = false;
        bool appliedShock = false;
        bool appliedBleed = false;
        bool appliedPoison = false;
        bool appliedElectrocute = false;
        bool appliedHeavyStun = false;
        bool appliedMovementSlow = false;
        bool appliedPin = false;
        BlindEffect sharedBlind;
        // 결정 304: 점화를 걸었으면 그 점화가 줄 총 피해(PoE, 초당 피해 × 지속 시간). 원소 상태 이상 시 시전 에너지에 쓴다.
        double igniteTotalPoe = 0.0;
        AilmentInstance shock;
    };

    struct AilmentTickDamage
    {
        double firePoeDamage = 0.0;
        double physPoeDamage = 0.0;
        double chaosPoeDamage = 0.0;
        double chaosIgnitePoeDamage = 0.0;

        // Pre-mitigation damage accumulated while a Holyflame Ignite was present.
        double holyFire{}, holyBleed{}, holyPoison{}, holyChaosIgnite{};
        // Shares the target's poison stack limit, but does not grant a player killing blow.
        double minionPoisonPoe{}, holyMinionPoison{};

        [[nodiscard]] double TotalPoe() const noexcept
        {
            return firePoeDamage + physPoeDamage + chaosPoeDamage + chaosIgnitePoeDamage + minionPoisonPoe;
        }
    };

    class AilmentSystem
    {
    public:

        AilmentApplyResult ApplyHitAilments(std::uint32_t targetActorId, const HitAilmentInput& in,
            double elapsedSinceTick = 0.0);
        AilmentApplyResult ApplyHitAilmentsAt(std::uint32_t targetActorId, const HitAilmentInput& in,
            double now, bool isMoving);
        // 독 폭발은 적중 피해·기절·적중 시 발동 없이 같은 중독 인스턴스만 더한다.
        bool ApplyMinionPoisonAt(std::uint32_t actorId, double physicalPoe, double baseDuration, double now, bool isMoving);
        bool ApplyPoisonWithoutHitAt(std::uint32_t actorId, double physicalAndChaosPoe, double baseDuration,
            const PassiveAilmentStats& modifiers, double magnitudeIncPct, double now, bool isMoving,
            std::optional<std::uint32_t> additionalPoisonStacks = std::nullopt,
            const StormPassives* storm = nullptr, bool jaggedGround = false, bool gasCloud = false);
        bool ApplySpreadShockAt(std::uint32_t actorId, const AilmentInstance& shock, double now, bool moving);
        // 걸려 있는 중독을 강한 것부터 돌려준다.
        [[nodiscard]] std::vector<AilmentInstance> CapturePoisonsForSpread(std::uint32_t actorId, double now, bool moving);
        bool ApplySpreadPoisonAt(std::uint32_t actorId, const AilmentInstance& source, double hinderChancePct,
            double hinderRoll01, double hinderDurationIncPct, double now, bool moving,
            std::optional<std::uint32_t> additionalPoisonStacks = std::nullopt);
        struct PoisonSpreadTarget
        {
            std::uint32_t actorId = 0;
            bool moving = false;
        };
        // 중독마다 앞에 있는 대상부터 enemiesPerPoison명에게 퍼뜨린다(1.0.1 클라이언트의 역병의 전령).
        // 0이면 가장 강한 중독 하나가 모든 대상에게 퍼진다(0.5). 새로 중독된 대상을 돌려준다.
        std::vector<std::uint32_t> SpreadPoisonsAt(std::span<const AilmentInstance> poisons,
            std::span<const PoisonSpreadTarget> targets, unsigned enemiesPerPoison, double hinderChancePct,
            const std::function<double()>& roll01, double hinderDurationIncPct, double now,
            std::optional<std::uint32_t> additionalPoisonStacks = std::nullopt);

        // Berek's Respite 등 처치 시 점화·감전 전파
        void ProliferateIgniteAndShock(
            std::uint32_t targetActorId,
            double igniteDps,
            double igniteRemaining,
            double shockRatio,
            double shockRemaining,
            bool targetElementalImmune, double now = 0.0, bool isMoving = false, bool chaosIgnite = false,
            bool layeredShock = false, std::uint64_t shockEpoch = 0);

        // 단일 액터 시간 진행 및 DoT 피해 산출(만료 시 자동 정리)
        AilmentTickDamage TickActor(std::uint32_t actorId, double deltaSec, bool isMoving);
        AilmentTickDamage TickActorAt(std::uint32_t actorId, double now, bool isMoving,
            std::optional<std::uint32_t> additionalPoisonStacks = std::nullopt);
        void AdvanceActorTo(std::uint32_t actorId, double now, bool isMoving);

        void ClearAilment(std::uint32_t actorId, AilmentKind kind);
        // now는 마지막 갱신보다 뒤일 수 있다. 그사이 끝난 상태 이상은 없는 것으로 본다.
        [[nodiscard]] bool HasElementalAilment(std::uint32_t actorId, AilmentKind kind, double now) const noexcept;
        // 스킬이 소모할 수 있는 원소 상태 이상. 여럿이면 동결·감전·점화 순으로 하나만 고른다.
        [[nodiscard]] std::optional<AilmentKind> ConsumableAilment(std::uint32_t actorId, double now) const noexcept;
        // 그 상태 이상이 now에도 걸려 있으면 소모하고 참을 돌려준다. keep이면 소모한 것으로 치되 상태는 남긴다.
        [[nodiscard]] bool ConsumeAilment(std::uint32_t actorId, AilmentKind kind, double now, bool isMoving, bool keep, bool reapplyShock = false);
        void RemoveActor(std::uint32_t actorId);
        void ApplyMaim(std::uint32_t actorId, double nowSeconds, bool moving);
        void ClearAll();
        // Returns true if the runtime needs to synchronise movement speed immediately.
        bool RefreshStormLayers(const StormPassives* current) noexcept;

        [[nodiscard]] double ShockDamageMultiplier(std::uint32_t actorId) const noexcept;
        [[nodiscard]] double ChillSlowRatio(std::uint32_t actorId) const noexcept;
        [[nodiscard]] bool IsChilledOrFrozen(std::uint32_t actorId) const noexcept;
        [[nodiscard]] double FlammabilityChancePercent(std::uint32_t actorId) const noexcept;
        [[nodiscard]] bool IsFrozen(std::uint32_t actorId) const noexcept;
        // AutoTest 전용: 대상의 동결을 바로 건다(지속 초). now는 상태 이상 시계(대상의 시간 진행 기준).
        // 감전은 ProliferateIgniteAndShock로 건다.
        void IntimidateWhenHit(std::uint32_t actorId, double now, const PassiveStatTotals& passives, bool moving);
        void DazeOnBlock(std::uint32_t actorId, double now, const PassiveStatTotals& passives, bool moving);
        void WitherOnEntry(std::uint32_t actorId, double now, const PassiveStatTotals& passives, bool moving);
        void ForceFreezeForTest(std::uint32_t actorId, double now, double durationSec);
        [[nodiscard]] const ActorAilmentState* GetState(std::uint32_t actorId) const noexcept;
        [[nodiscard]] std::vector<std::uint32_t> ActiveActorIds() const;

    private:
        struct TrackedActor : ActorAilmentState
        {
            std::array<std::vector<AilmentInstance>, static_cast<std::size_t>(AilmentKind::Count)> instances;
            // NecroticPoison: gas clouds share one slot outside the ordinary poison cap.
            // CapturePoisonsForSpread deliberately reads only the ordinary vector.
            std::vector<AilmentInstance> gasPoisons;
            AilmentTickDamage pendingDamage;
            double lastTickSec = 0.0;
            double advancedThroughSec = 0.0;
            std::uint32_t additionalPoisonStacks = 0;

            void AdvanceTo(double now, bool isMoving,
                std::optional<std::uint32_t> nextAdditionalPoisonStacks = std::nullopt);
            void RefreshActive();
            [[nodiscard]] bool IsSlowed() const noexcept;
            [[nodiscard]] bool IsEmpty() const noexcept;
        };

        bool InflictPoison(TrackedActor& state, double base, double duration, PassiveAilmentStats mods,
            double magnitude, double now, const StormPassives* storm, bool slowed, bool gasCloud = false);
        void NotePoison(double now);
        bool chillLayers_{}, shockLayers_{};
        std::uint64_t shockEpoch_{};
        std::deque<double> recentPoisons_;
        std::unordered_map<std::uint32_t, TrackedActor> states_;
    };
}
