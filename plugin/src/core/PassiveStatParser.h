#pragma once

#include "core/Totems.h"
#include "core/StormPassives.h"
#include "core/WeaponPassives.h"
#include "core/EquipmentPassives.h"
#include "core/AllyPassives.h"
#include "core/GuardPassives.h"
#include "core/Charges.h"
#include "core/PassiveTreeData.h"
#include "core/ProjectileTravel.h"
#include "core/Types.h"

#include "core/PassiveConditions.h"

#include <memory>
#include <cstdint>
#include <map>
#include <span>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core
{

    struct ExtraDamageStats
    {
        std::array<DamageTypeValues, static_cast<std::size_t>(DamageType::Count)> gain{};
        DamageTypeValues attackGain{};
        DamageTypeValues spellGain{};
        double randomElementGainPct = 0.0;
        double coldAsFireAgainstFrozenPct = 0.0;
        double physicalAsFireAgainstHeavyStunnedPct = 0.0;
        double physicalAsColdAgainstDazedPct = 0.0;
        double physicalAsLightningAgainstDazedPct = 0.0;
        double physicalAsColdAgainstShockedPct = 0.0;
        double physicalAsLightningAgainstChilledPct = 0.0;
    };
    enum class PassiveWeapon : std::uint8_t { OneHand, TwoHand, Sword, Axe, Mace, Dagger, Bow, Crossbow, Count };

    struct PassiveWeaponStats
    {
        double damageIncPct = 0.0;
        double speedIncPct = 0.0;
        double critChanceIncPct = 0.0;
        double critBonusIncPct = 0.0;
        double physicalDamageIncPct = 0.0;
    };

    struct PassiveAilmentStats
    {
        double chanceIncPct = 0.0;
        double magnitudeIncPct = 0.0;
        double durationIncPct = 0.0;
        double damageFasterPct = 0.0;
    };

    struct ConditionalPassives;

    // 패시브 트리 전체에서 집계된 정적 스탯·키스톤 합산치(Layer 1 입력)
    struct PassiveStatTotals
    {
        // 능력치 (1패스)
        double flatStr = 0.0;
        double flatDex = 0.0;
        double flatInt = 0.0;
        double incStrPct = 0.0;
        double incDexPct = 0.0;
        double incIntPct = 0.0;

        // 풀 (생명·마나·에너지 실드)
        double flatLife = 0.0;
        double incLifePct = 0.0;
        double moreLifeMult = 1.0;
        double moreManaMult = 1.0;
        double flatMana = 0.0;
        double incManaPct = 0.0;
        double flatEnergyShield = 0.0;
        double incEnergyShieldPct = 0.0;
        double incEsRechargeRatePct = 0.0;
        double fasterEsRechargeStartPct = 0.0;

        // 방어·회피·저항·막기·억제
        double flatArmour = 0.0;
        double incArmourPct = 0.0;
        double flatEvasion = 0.0;
        double incEvasionPct = 0.0;
        double incArmourAndEvasionPct = 0.0;  // 하이브리드(% increased Armour and Evasion / Global Defences): IR 전환 시 1회만 합산
        double fireResist = 0.0;
        double coldResist = 0.0;
        double lightningResist = 0.0;
        double chaosResist = 0.0;
        double maxFireResistBonus = 0.0;
        double maxColdResistBonus = 0.0;
        double maxLightningResistBonus = 0.0;
        double maxChaosResistBonus = 0.0;
        double physDamageReduction = 0.0;
        double attackBlockChance = 0.0;
        double attackBlockMaxBonusPct = 0.0;
        double spellBlockChance = 0.0;
        double spellBlockMaxBonusPct = 0.0;
        double spellSuppressionChance = 0.0;
        double spellSuppressionPrevent = 0.0;

        // 공격·주문·속도·치명타·범위·비용
        double incGlobalDamagePct = 0.0;
        double incPhysicalDamagePct = 0.0;
        double incMeleeDamagePct = 0.0;
        double incMeleePhysicalDamagePct = 0.0;
        double incAttackDamagePct = 0.0;
        double incPhysicalAttackDamagePct = 0.0;
        double incPhysicalSpellDamagePct = 0.0;
        double incElementalDamagePct = 0.0;
        double incElementalAttackDamagePct = 0.0;
        double incFireDamagePct = 0.0;
        double incColdDamagePct = 0.0;
        double incLightningDamagePct = 0.0;
        double incChaosDamagePct = 0.0;
        double incSpellDamagePct = 0.0;
        double spellDamageMorePct = 0.0;  // 1.0 지팡이의 옵션. 같은 지팡이의 두 옵션은 더한다
        double incAreaDamagePct = 0.0;

        double incAttackSpeedPct = 0.0;
        double attackSpeedPer20DexUpTo12Pct = 0.0;
        double incMeleeAttackSpeedPct = 0.0;
        double incCastSpeedPct = 0.0;

        double incGlobalCritChancePct = 0.0;
        double incAttackCritChancePct = 0.0;
        double incMeleeCritChancePct = 0.0;
        double incSpellCritChancePct = 0.0;
        double globalCritMultiplierPct = 0.0;
        double meleeCritMultiplierPct = 0.0;
        double spellCritMultiplierPct = 0.0;

        double incAreaOfEffectPct = 0.0;
        double reducedManaCostPct = 0.0;        // 구버전/일반 reduced(+)·increased(-) mana cost
        double costEfficiencyPct = 0.0;         // PoE 3.30: cost / (1 + eff/100)
        double attackCostEfficiencyPct = 0.0;
        double spellCostEfficiencyPct = 0.0;
        double manaCostEfficiencyPct = 0.0;
        double manaAttackCostEfficiencyPct = 0.0;
        double manaSpellCostEfficiencyPct = 0.0;
        double lifeCostEfficiencyPct = 0.0;

        // 5단계(N-1): 전역 상태이상 유발 확률(%)
        double igniteChancePct = 0.0;
        double freezeChancePct = 0.0;
        double shockChancePct = 0.0;
        double bleedChancePct = 0.0;
        double poisonChancePct = 0.0;
        double additionalPoisonStacks = 0.0;
        // 재검수 R-1: 공격·주문 한정 문구("Attacks have N% chance to Ignite", "... Poison on Hit with Attacks/Spell Damage")
        double attackIgniteChancePct = 0.0;
        double attackBleedChancePct = 0.0;
        double attackPoisonChancePct = 0.0;
        double spellPoisonChancePct = 0.0;

        // 충전 상한 가산
        std::int32_t maxEnduranceBonus = 0;
        std::int32_t maxFrenzyBonus = 0;
        std::int32_t maxPowerBonus = 0;

        // 3단계 핵심 키스톤 10종
        bool bloodMagic = false;
        bool chaosInoculation = false;
        bool resoluteTechnique = false;
        bool ironReflexes = false;
        bool unwaveringStance = false;  // 기절 면역 (Unwavering Stance / Juggernaut "Cannot be Stunned")
        bool cannotEvade = false;       // 회피 불가 ("Cannot Evade enemy Attacks", Unwavering Stance 전용)
        bool acrobatics = false;
        double mindOverMatterRatio = 0.0;  // 0.0 또는 0.40
        bool elementalOverload = false;
        bool painAttunement = false;
        bool ironWill = false;

        // Generation 1 uses its own wording and mechanics.
        TotemPassives totems{};
        StormPassives storm{};
        WeaponPassives weaponNodes{};
        EquipmentPassives equipment{};
        AllyPassives allies{};
        GuardPassives guardNodes{};
        bool poe2 = false;
        bool choiceRules = false;  // PoE2 1.0 and its preview, not the 0.5 generation-1 pack.
        std::array<int, 3> requiredAttributeSkillLevels{};  // Strength, Dexterity, Intelligence
        double allSkillQuality = 0.0;                       // +N% to Quality of all Skills
        bool chaosCanIgnite = false;
        bool chaosCanFreeze = false;
        bool chaosCanShock = false;
        bool unravelling = false;
        bool farShot = false;
        bool pointBlank = false;
        [[nodiscard]] ProjectileProximity Proximity() const noexcept
        {
            if (!choiceRules || farShot == pointBlank) return ProjectileProximity::None;
            return farShot ? ProjectileProximity::FarShot : ProjectileProximity::PointBlank;
        }
        bool delayHitLifeLoss = false;
        bool lessRageEffect = false;
        bool overflowLifeLeech = false;
        bool lessLeechAtFullLife = false;
        // Never grant either upside on its own, even for a partial or stale pack.
        [[nodiscard]] bool HasRestraint() const noexcept
        {
            return choiceRules && delayHitLifeLoss && lessRageEffect;
        }
        [[nodiscard]] bool HasAbundance() const noexcept
        {
            return choiceRules && overflowLifeLeech && lessLeechAtFullLife;
        }
        bool deflectAfterGap = false;
        bool frenzyAfterDeflectGap = false;
        [[nodiscard]] bool HasFeint() const noexcept
        {
            return choiceRules && deflectAfterGap && frenzyAfterDeflectGap;
        }
        bool indomitableWill = false;
        bool painAttunementOnHit = false;
        bool painAttunementCritPenalty = false;
        bool witheredAffectsChaosHits = false;
        bool cannotDealDamageOverTime = false;
        [[nodiscard]] bool HasPainAttunementOnHit() const noexcept
        {
            return choiceRules && painAttunementOnHit && painAttunementCritPenalty;
        }
        [[nodiscard]] bool HasWitheringDisintegration() const noexcept
        {
            return choiceRules && witheredAffectsChaosHits && cannotDealDamageOverTime;
        }
        double convertToFirePct = 0.0;
        bool dealOnlyFire = false;
        double convertFireSpellToChaosPct = 0.0;
        bool chaosFireSpellIgniteMagnitude = false;
        bool fireSpellIgniteDealsChaos = false;
        bool chaosAndBleedImmune = false;
        bool bleedImmune = false;
        double moreOneHandEmptyOffHandSpeedPct = 0.0;
        double convertEsToManaPct = 0.0;
        double convertLifeToEsPct = 0.0;
        double moreManaCostMult = 1.0;
        bool unluckyEvade = false;
        bool luckyDeflect = false;
        double manaRecoveryMult = 1.0;
        double fullLifeCritBonusMult = 1.0;
        double lowLifeCritBonusMult = 1.0;
        PerCharge<ChargeKind> chargeGain{ ChargeKind::Endurance, ChargeKind::Frenzy, ChargeKind::Power };
        PerCharge<ChargePassives> charges{};
        double chargeKeepChancePct = 0.0;
        // 원소 주입(1.0). 베리시움은 셋 중 가장 큰 최대치를 따른다(InfusionRules).
        std::int32_t maxFireInfusionBonus = 0;
        std::int32_t maxColdInfusionBonus = 0;
        std::int32_t maxLightningInfusionBonus = 0;
        double infusionDurationIncPct = 0.0;
        double infusionKeepChancePct = 0.0;
        double infusionDuplicateChancePct = 0.0;
        bool differentInfusionOnCollect = false;
        bool powerChargeOnInfusionConsumed = false;
        bool elementalEquilibrium = false;
        double lifePerEnduranceConsumedPct = 0.0;
        double manaOnPowerConsumedPct = 0.0;
        double powerChargeSpellMorePct = 0.0;
        int enduranceOnRareHeavyStun = 0;
        bool excessLifeRegenToEs = false;
        bool esCannotRecharge = false;
        bool alwaysAggravateBleed = false;
        double bleedBaseDuration = 0.0;
        double bleedMagnitudeMult = 1.0;

        double flatLifeRegen = 0.0;
        double percentLifeRegen = 0.0;
        double incLifeRegenPct = 0.0;
        double incLifeRecoveryPct = 0.0;
        double flatManaRegen = 0.0;
        double percentManaRegen = 0.0;
        double incManaRegenPct = 0.0;
        double incManaRecoveryPct = 0.0;
        double incBlockChancePct = 0.0;
        double flatDeflection = 0.0;
        double incDeflectionPct = 0.0;
        double evasionAsDeflectionPct = 0.0;
        double deflectReductionBonusPct = 0.0;
        double evasionAsExtraArmourPct = 0.0;
        std::array<double, static_cast<std::size_t>(DamageType::Count)> armourAppliesPct{};
        double globalCritBonusIncPct = 0.0;
        double critBonusVsStunnedPct = 0.0;
        double critBonusVsBleedingPct = 0.0;
        double critBonusVsLowLifePct = 0.0;
        double critBonusVsFullyBrokenPct = 0.0;
        double markEffect = 0.0;  // 노드가 아니라 저격수의 징표가 채운다. TargetCriticalBonus::markEffect
        double critBonusOpeningPct = 0.0;
        double lifePerOpeningBlow = 0.0;
        double manaLeechFasterPct = 0.0;
        double blindEnemyCritReductionPct = 0.0;
        double intimidateOnImmobiliseSeconds = 0.0;
        double intimidateWhenHitSeconds = 0.0;
        double physicalAsExtraVsPinnedPct = 0.0;
        bool blindImmuneAtFullLife = false;
        bool blindImmune = false;
        bool stolenSight = false;
        double swordAreaIncPct = 0.0;
        double swordSpeedIncPct = 0.0;
        [[nodiscard]] double OpeningLifeGain() const noexcept
        {
            return poe2 && choiceRules ? lifePerOpeningBlow : 0.0;
        }
        double attackCritBonusIncPct = 0.0;
        double spellCritBonusIncPct = 0.0;
        double baseAttackCritPct = 0.0;
        double baseGlobalCritPct = 0.0;
        double attackAreaIncPct = 0.0;
        double sandDiskAreaIncPct = 0.0;
        double buriedBladeLimitBonus = 0.0;
        double damageWithBladeIncPct = 0.0;
        double damageWithFiveBladesIncPct = 0.0;
        double lightningWithFiveBladesIncPct = 0.0;
        double rageOnMeleeWithBlade = 0.0;
        double rageEffectPerBladeIncPct = 0.0;
        double shockEffectPerBladeIncPct = 0.0;
        double spellAreaIncPct = 0.0;
        double attackAreaDamageIncPct = 0.0;
        double spellAreaDamageIncPct = 0.0;
        double projectileDamageIncPct = 0.0;
        double projectileHitDamageIncPct = 0.0;
        double projectileHitDamagePerPiercePct = 0.0;
        double openingBlowDamageIncPct = 0.0;
        [[nodiscard]] double OpeningBlowIncrease() const noexcept
        {
            return poe2 && choiceRules ? openingBlowDamageIncPct : 0.0;
        }
        double boltSpeedIncPct = 0.0;
        bool projectileSpeedIncreasesBowDamage = false;
        double bowExtraArrowChancePct = 0.0;
        int bowExtraPierce = 0;

        double metaEnergyGainIncPct = 0.0;
        double spiritReservationEfficiencyPct = 0.0;
        double metaReservationEfficiencyPct = 0.0;
        double immobilisationBuildupIncPct = 0.0;
        double coldResistReductionWhileFrozenPct = 0.0;
        double fireResistReductionWhileIgnitedPct = 0.0;
        double metaHalfEnergyRefundChancePct = 0.0;
        double charmChargesGainIncPct = 0.0;
        double charmChargesUsedRedPct = 0.0;
        double charmEffectIncPct = 0.0;
        double charmDurationIncPct = 0.0;
        double charmFreeUseChancePct = 0.0;
        double charmManaRecoveryPct = 0.0;
        double charmChargeRegenPerSec = 0.0;
        double charmEffectPerEmptySlotIncPct = 0.0;
        double incomingBleedDurationRedPct = 0.0;
        double incomingIgniteDurationRedPct = 0.0;
        double incomingFreezeDurationRedPct = 0.0;
        double incomingShockDurationRedPct = 0.0;
        double incomingBleedMagnitudeRedPct = 0.0;
        double incomingChillEffectRedPct = 0.0;
        double incomingNonDamagingAilmentEffectRedPct = 0.0;
        double debuffExpiryFasterPct = 0.0;
        double incomingSlowPotencyRedPct = 0.0;
        double critBleedMagnitudeIncPct = 0.0;
        double critShockMagnitudeIncPct = 0.0;
        double critDamagingAilmentMagnitudeIncPct = 0.0;
        double critNonDamagingAilmentMagnitudeIncPct = 0.0;
        double critAttackBleedChancePct = 0.0;
        double lifeOnBlock = 0.0;
        double manaOnBlock = 0.0;
        double aftershockChancePct = 0.0;
        double maceAftershockChancePct = 0.0;
        double empoweredSlamAftershockChancePct = 0.0;
        double slamJaggedGroundChancePct = 0.0;
        double reckoningWhenHit = 0.0;
        // 장비 고정 줄에서만 온다(Gen1ItemStats의 kFixedLines).
        double temporaryMinionLimit = 0.0;
        double accuracyFromIntelligence = 0.0;
        double gloryWhenHit = 0.0;
        double gloryOnKill = 0.0;
        double gloryOnWarcry = 0.0;
        double offeringEffectIncPct = 0.0;
        double additionalMarks = 0.0;
        double markEffectIncPct = 0.0;
        double bannerAuraMagnitudeIncPct = 0.0;
        double immuneToCurses = 0.0;
        double tailwindOnStealth = 0.0;
        double aftershockAreaIncPct = 0.0;
        double heraldDamageIncPct = 0.0;
        double heraldAreaIncPct = 0.0;
        double heraldBaseCritPct = 0.0;
        double arcaneSurgeOnCritChancePct = 0.0;
        double arcaneSurgeEffectIncPct = 0.0;
        double onslaughtOnAxeKillChancePct = 0.0;
        double buffExpirySlowerPct = 0.0;
        double activeCharmDamageIncPct = 0.0;
        double heraldIceColdDamageIncPct = 0.0;
        double heraldAshFireDamageIncPct = 0.0;
        double heraldThunderLightningDamageIncPct = 0.0;
        bool arcaneSurgeRegeneratesLife = false;
        std::int32_t additionalCharmSlots = 0;
        double attackColdDamageIncPct = 0.0;
        double shieldDefencesIncPct = 0.0;
        double shieldAttackDamageIncPct = 0.0;
        double dualWieldAttackDamageIncPct = 0.0;
        double dualWieldAttackSpeedIncPct = 0.0;
        double meleeWeaponSpellDamageIncPct = 0.0;
        double martialWeaponSpellDamageIncPct = 0.0;
        double twoHandMeleeAreaIncPct = 0.0;
        double lowLifeAttackDamageIncPct = 0.0;
        double lowLifeLifeRegenIncPct = 0.0;
        double lowLifePercentLifeRegen = 0.0;
        double lowLifeArmourAndEvasionIncPct = 0.0;
        double lowLifeCastSpeedIncPct = 0.0;
        double fullLifeAttackDamageIncPct = 0.0;
        double fullLifeCastSpeedIncPct = 0.0;
        double fullLifeEvasionIncPct = 0.0;
        double fullLifeManaRegenIncPct = 0.0;
        double movingAttackDamageIncPct = 0.0;
        double movingEvasionIncPct = 0.0;
        double movingDeflectionIncPct = 0.0;
        double movingLifeRegenIncPct = 0.0;
        double movingManaRegenIncPct = 0.0;
        double stationaryArmourIncPct = 0.0;
        double stationaryLifeRegenIncPct = 0.0;
        double stationaryManaRegenIncPct = 0.0;
        double stationaryPercentLifeRegen = 0.0;
        double hitDamageIncAgainstElementalAilmentsPct = 0.0;
        double hitDamageIncAgainstAnyAilmentsPct = 0.0;
        double hitDamageIncAgainstIgnitedPct = 0.0;
        double hitDamageIncAgainstBurningPct = 0.0;
        double hitDamageIncAgainstFrozenPct = 0.0;
        double reducedIncomingCritBonusPct = 0.0;
        double reducedIncomingIgniteMagnitudePct = 0.0;
        double reducedIncomingShockMagnitudePct = 0.0;
        double deflectReductionCritBonusPct = 0.0;
        bool deflectPreventsBleed = false;
        double cooldownRecoveryIncPct = 0.0;
        double skillDurationIncPct = 0.0;
        double triggeredSpellDamageIncPct = 0.0;
        double channellingDamageIncPct = 0.0;
        double channellingSpeedIncPct = 0.0;
        std::array<PassiveWeaponStats, static_cast<std::size_t>(PassiveWeapon::Count)> weapons{};
        double flatSpirit = 0.0;
        double incSpiritPct = 0.0;
        double incMovementSpeedPct = 0.0;
        double armourMovementPenaltyPct = 0.0;
        double ignoreArmourMovementPenalties = 0.0;
        double incSprintingMovementSpeedPct = 0.0;
        double incDualWieldMovementSpeedPct = 0.0;
        double incCharmMovementSpeedPct = 0.0;
        double incEsMovementSpeedPct = 0.0;
        DamageTypeValues penetrationPct{};
        double attackElementalPenetrationPct = 0.0;
        ExtraDamageStats extraDamage{};
        double manaAsLifeCostPct = 0.0;
        double spellManaAsLifeCostPct = 0.0;
        double incLifeCostPct = 0.0;
        bool matchingBaseLifeCost = false;
        double lifeCostSpellDamageIncPct = 0.0;
        double projectilePierceChancePct = 0.0;
        std::array<double, 16> additionalSpellProjectilesChancePct{};
        double additionalProjectileChancePct = 0.0;
        double additionalChainChancePct = 0.0;
        double additionalForkProjectileChancePct = 0.0;
        double additionalProjectiles = 0.0;
        double projectileSpeedIncPct = 0.0;
        double spellProjectileSpeedIncPct = 0.0;
        double projectileAilmentChanceIncPct = 0.0;
        double auraMagnitudeIncPct = 0.0;
        double heraldReservationEfficiencyPct = 0.0;
        double elementalSkillSpeedIncPct = 0.0;
        double lightningSkillSpeedIncPct = 0.0;
        double coldCastSpeedIncPct = 0.0;
        double lifeRecoveryOnKillPct = 0.0;
        double manaRecoveryOnKillPct = 0.0;
        double lifeOnKill = 0.0;
        double manaOnKill = 0.0;
        double armourAsDeflectionPct = 0.0;
        bool noInherentManaRegen = false;
        bool noSpirit = false;
        double bodyArmourIncPct = 0.0;
        double bodyEvasionIncPct = 0.0;
        double bodyEsIncPct = 0.0;
        double helmetEsIncPct = 0.0;
        double armourFromStrRequirementsPct = 0.0;
        double baseBlockCapOverridePct = 0.0;
        double blockedHitDamageTakenPct = 0.0;
        double energyShieldBypassPct = 0.0;
        double maximumEvadePct = 100.0;
        double maximumPhysicalReductionPct = 100.0;
        double addedAttackPhysicalMin = 0.0;
        double addedAttackPhysicalMax = 0.0;
        double addedAttackFireMin = 0.0;
        double addedAttackFireMax = 0.0;
        double addedAttackColdMin = 0.0;
        double addedAttackColdMax = 0.0;
        double addedAttackLightningMin = 0.0;
        double addedAttackLightningMax = 0.0;
        double stunBuildupIncPct = 0.0;
        double meleeStunBuildupIncPct = 0.0;
        double projectileStunBuildupIncPct = 0.0;
        double maceStunBuildupIncPct = 0.0;
        double critStunBuildupMore = 1.0;
        double witherPresenceSeconds = 0.0;
        double witherMagnitudeIncPct = 0.0;
        double witherEnemyDamageReductionPct = 0.0;
        double thornsBaseCritPct = 0.0;
        double thornsCritBonusIncPct = 0.0;
        double bodyGrantsThornsIncPct = 0.0;
        double maimAfterUnpinSeconds = 0.0;
        double heavyStunMaceDamageMore = 1.0;
        double heavyStunDamageMore = 1.0;
        double bodyArmourAsThornsPct = 0.0;
        double maxRunicWardIncPct = 0.0;
        double remnantRangeIncPct = 0.0;
        double remnantEffectIncPct = 0.0;
        double remnantExtraChancePct = 0.0;
        double remnantDoubleChancePct = 0.0;
        bool purpleFlamesOnly = false;
        bool blueFlamesOnly = false;
        bool redFlamesOnly = false;
        double thornsDamageIncPct = 0.0;
        double esInsteadOfLifeStunThresholdPct = 0.0;
        double stunThresholdIncPct = 0.0;
        double flatStunThreshold = 0.0;
        double esAsStunThresholdPct = 0.0;
        double itemArmourAsStunThresholdPct = 0.0;
        double heavyStunRareRecoveryPct = 0.0;
        double pinBuildupIncPct = 0.0;
        double pinDurationIncPct = 0.0;
        double shieldBlockDazeChancePct = 0.0;
        double incisionPhysicalTakenPct = 0.0;
        double dazeChancePct = 0.0;
        double dazeMagnitudeIncPct = 0.0;
        double dazeDurationIncPct = 0.0;
        double blindChancePct = 0.0;
        double attackBlindChancePct = 0.0;
        double blindEffectIncPct = 0.0;
        double blindDurationIncPct = 0.0;
        bool shareBlindOnHit = false;
        double attackMaimChancePct = 0.0;
        double spellHinderChancePct = 0.0;
        double hinderDurationIncPct = 0.0;
        double incisionChancePct = 0.0;
        double tenIncisionChancePct = 0.0;
        double incisionEffectIncPct = 0.0;
        bool projectilePin = false;
        bool pinPhysicalSpellCrit = false;
        bool helmetStunThreshold = false;
        double incFreezeBuildupPct = 0.0;
        double flammabilityIncPct = 0.0;
        double ailmentThresholdIncPct = 0.0;
        double elementalAilmentThresholdIncPct = 0.0;
        double esAsAilmentThresholdPct = 0.0;
        double freezeThresholdIncPct = 0.0;
        double esAsFreezeThresholdPct = 0.0;
        double incAilmentChancePct = 0.0;
        double incAilmentMagnitudePct = 0.0;
        double reducedIncomingAilmentDurationPct = 0.0;
        std::array<PassiveAilmentStats, static_cast<std::size_t>(AilmentKind::Count)> ailments{};

        std::shared_ptr<const ConditionalPassives> conditional;
        double hitDamageIncPct = 0.0;
        double moreEsRechargeRate = 1.0;
        double incDamageTakenPct = 0.0;
        double armourBreakHitPct = 0.0;
        double armourBreakOnStunPct = 0.0;
        double armourBreakOnPinPct = 0.0;
        double armourBreakIncPct = 0.0;
        double armourBreakAgainstAilmentsIncPct = 0.0;
        double armourBreakOnCritIncPct = 0.0;
        [[nodiscard]] double ArmourBreakIncrease(bool hadAilment, bool critical) const noexcept
        {
            return armourBreakIncPct + (hadAilment ? armourBreakAgainstAilmentsIncPct : 0.0) +
                (choiceRules && critical ? armourBreakOnCritIncPct : 0.0);
        }
        double armourBreakDurationIncPct = 0.0;
        double fullyBrokenEffectIncPct = 0.0;
        bool fullyBrokenFire = false;
        bool fullyBrokenColdLightning = false;
        bool fullyBrokenAllTypes = false;
        bool maimOnFullyBreakingArmour = false;
        double ragePerMeleeHit = 0.0;
        double ragePerMeleeAxeHit = 0.0;
        double rageWhenHit = 0.0;
        double rageOnIgnite = 0.0;
        double rageFillChancePct = 0.0;
        double maximumRageBonus = 0.0;
        double maximumRageWithAxe = 0.0;
        double rageLossDelayBonus = 0.0;
        double rageLossDelayFasterPct = 0.0;
        double rageLossSlowerPct = 0.0;
        double maximumRageRegenPerSecondPct = 0.0;
        bool noInherentRageLoss = false;
        bool manaRegenAppliesToRage = false;
        double rageSpellDamageMorePct = 0.0;
        double attackLifeLeechPct = 0.0;
        double attackManaLeechPct = 0.0;
        double lifePerAttackHit = 0.0;
        double maxManaLeechRateIncPct = 0.0;
        double spellLifeLeechPct = 0.0;
        double thornsLifeLeechPct = 0.0;
        double lifeLeechRateIncPct = 0.0;
        double maxLifeLeechRateIncPct = 0.0;
        double lifeRecoupPct = 0.0;
        double manaRecoupPct = 0.0;
        double shieldRecoupPct = 0.0;
        double elementalLifeRecoupPct = 0.0;
        double elementalShieldRecoupPct = 0.0;
        double physicalLifeRecoupPct = 0.0;
        double deflectedLifeRecoupPct = 0.0;
        double preventedPhysicalLifeRecoupPct = 0.0;
        double recoupSpeedIncPct = 0.0;
        double spellImpaleChancePct = 0.0;
        double spellImpaleMagnitudeIncPct = 0.0;
        double periodicGlory = 0.0;
        bool crusadeDamage = false;
        bool crusadeProtection = false;
        [[nodiscard]] double DamageTakenFactor() const noexcept
        {
            return std::max(0.0, 1.0 + incDamageTakenPct / 100.0) *
                (choiceRules && crusadeProtection ? 0.85 : 1.0);
        }
        double esOnBlock = 0.0;
        double presenceAreaIncPct = 0.0;
        double surroundedAreaIncPct = 0.0;
        double allyPresenceDamageIncPct = 0.0;
        double avoidLightStun{};
        double allyPresenceArmour = 0.0;

        std::size_t parsedStatLines = 0;
        std::size_t unparsedStatLines = 0;

        void Merge(const PassiveStatTotals& source);
        bool AddScaled(PassiveCondition source, const PassiveStatTotals& bonus, double count);
    };

    struct ConditionalPassives
    {
        std::map<PassivePredicate, PassiveStatTotals> groups;
        bool needsTargetTraits = false;
        bool hasTargetDamage = false;
        bool hasTargetAilments = false;
    };

    class PassiveStatParser
    {
    public:
        // 영문 PoB 3.30 단일 스탯 줄을 해석해 out에 누적한다. 매핑 성공 시 true 반환.
        static bool ParseLine(std::string_view statLine, PassiveStatTotals& out);
        static bool ParsePoe2Effect(std::string_view statLine, PassiveStatTotals& out, bool keystone = false);
        static bool ParsePoe2Line(std::string_view statLine, PassiveStatTotals& out, bool keystone = false, std::uint32_t node = 0);
        // 1.0 nodes with inseparable costs share one gate between aggregation and tree support.
        [[nodiscard]] static bool ValidChoiceBundle(std::uint32_t node, std::span<const std::string> lines, bool keystone);
        [[nodiscard]] static bool SupportsPoe2Keystone(std::span<const std::string> lines, bool choiceRules, std::uint32_t node = 0);
        [[nodiscard]] static bool IsPoe2Drawback(std::string_view statLine);
        // 결정 553: 장점은 미지원이고 해석되는 줄이 모두 대가인 노드인지 본다.
        [[nodiscard]] static bool LeavesOnlyPoe2Drawbacks(std::span<const std::string> lines, bool choiceRules, std::uint32_t node = 0);
        [[nodiscard]] static std::string_view UnimplementedPoe2ManaRegenReplacement(std::span<const std::string> lines, bool choiceRules = false, std::uint32_t node = 0);
        [[nodiscard]] static std::map<std::string, double> Describe(const PassiveStatTotals& totals);

        // 현재 할당된 패시브 노드 + 마스터리 선택 전체의 스탯을 집계한다.
        [[nodiscard]] static PassiveStatTotals AggregateTree(
            const PassiveTreeData& data,
            const PassiveTreeState& state);
    };
}
