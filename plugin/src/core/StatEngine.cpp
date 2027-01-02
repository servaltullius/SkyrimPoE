#include "core/StatEngine.h"
#include "core/GemForms.h"
#include "core/HeldSkillSupport.h"
#include "core/Config.h"
#include "core/ContentFeatures.h"
#include "core/DamageConversion.h"
#include "core/EnergyShield.h"
#include "core/RulesPack.h"
#include "core/RunicWard.h"
#include "core/ChayulaFlames.h"
#include "core/BladePillar.h"
#include "core/WeaponClass.h"
#include "core/MetaBuffCore.h"
#include "core/EquipmentPassives.h"
#include "core/PowerSkills.h"
#include "core/CrushSkills.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace SkyrimPoE::Core
{
    bool MeetsGemRequirements(const GemLevelData& lv, const StatSnapshot& snap) noexcept
    {
        if (snap.highestGemAttribute) {
            const auto highest = std::max({snap.str, snap.dex, snap.intel});
            return snap.exileLevel >= lv.levelRequirement && highest >= lv.reqStr &&
                highest >= lv.reqDex && highest >= lv.reqInt;
        }
        return snap.exileLevel >= lv.levelRequirement && snap.str >= lv.reqStr &&
               snap.dex >= lv.reqDex && snap.intel >= lv.reqInt;
    }

    PoeSkillCosts ComputePoe2SkillCosts(double baseManaCost, double flatManaCostDelta,
        const PassiveStatTotals& passives, bool isAttack, bool isSpell, bool bloodMagic,
        bool phylacteryWithoutEnergyShield, bool isMark, bool isChannelling,
        double finalCostFactor) noexcept
    {
        const double baseMana = std::floor(std::max(0.0, baseManaCost));
        const double lifeShare = bloodMagic ? 1.0 : std::clamp((passives.manaAsLifeCostPct +
            (isSpell ? passives.spellManaAsLifeCostPct : 0.0)) / 100.0, 0.0, 1.0);
        const double baseLife = std::round(baseMana * lifeShare) + (passives.matchingBaseLifeCost ? baseMana : 0.0);
        const double commonEfficiency = passives.costEfficiencyPct +
            (isAttack ? passives.attackCostEfficiencyPct : 0.0) + (isSpell ? passives.spellCostEfficiencyPct : 0.0);
        const double manaEfficiency = commonEfficiency + passives.manaCostEfficiencyPct +
            (isMark ? passives.allies.markManaEfficiencyPct : 0.0) +
            (isChannelling ? passives.guardNodes.channelManaEfficiencyPct : 0.0) +
            (isAttack ? passives.manaAttackCostEfficiencyPct : 0.0) + (isSpell ? passives.manaSpellCostEfficiencyPct : 0.0);
        const double lifeEfficiency = commonEfficiency + passives.lifeCostEfficiencyPct;
        // PoB rounds each cost modifier toward the pre-modifier cost, then divides by cost efficiency.
        const auto applyCostModifier = [](double value, double multiplier) {
            if (multiplier < 1.0) return std::max(0.0, std::ceil(value * multiplier));
            return std::floor(value * multiplier);
        };
        const double increasedMana = applyCostModifier(baseMana, 1.0 - passives.reducedManaCostPct / 100.0);
        const double moreMana = applyCostModifier(increasedMana,
            passives.moreManaCostMult * (phylacteryWithoutEnergyShield ? 1.5 : 1.0));
        // PoB 0.26 CalcOffence: the generic MORE Cost modifier (Efficiency)
        // rounds separately for each resource, before division by efficiency.
        const double manaBeforeSplit = baseMana > 0.0
            ? std::max(0.0, applyCostModifier(moreMana, finalCostFactor) / std::max(0.1, 1.0 + manaEfficiency / 100.0) + flatManaCostDelta) : 0.0;
        const double scaledLife = applyCostModifier(baseLife, 1.0 + passives.incLifeCostPct / 100.0);
        return {
            lifeShare > 0.0 ? std::floor(manaBeforeSplit * (1.0 - lifeShare)) : manaBeforeSplit,
            applyCostModifier(scaledLife, finalCostFactor) / std::max(0.1, 1.0 + lifeEfficiency / 100.0)
        };
    }

    double PobFloorSupportManaMultiplier(double value) noexcept
    {
        return std::floor(value * 10000.0 + 0.0001) / 10000.0;
    }

    double PobRound(double value) noexcept
    {
        return std::floor(value + 0.5);
    }

    double PobRoundDec(double value, int decimals) noexcept
    {
        const double mult = std::pow(10.0, static_cast<double>(decimals));
        return std::floor(value * mult + 0.5) / mult;
    }

    double PobCalcRadius(double baseRadius, double areaMod) noexcept
    {
        if (baseRadius <= 0.0 || areaMod <= 0.0) {
            return 0.0;
        }
        return std::floor(baseRadius * std::floor(100.0 * std::sqrt(areaMod)) / 100.0);
    }

    double PobPenetrationEffectiveResist(double enemyResist, double penetrationPct, double minPen) noexcept
    {
        return enemyResist > minPen ? std::max(enemyResist - penetrationPct, minPen) : enemyResist;
    }

    void SupportDamage::Include(const GemLevelData& level) noexcept
    {
        gainAsPhysicalPct += level.GetStat("non_skill_base_all_damage_%_to_gain_as_physical");
        elementalMult *= std::max(0.0, 1.0 + level.GetStat("support_steel_infusion_elemental_damage_+%_final") / 100.0);
        elementalMult *= std::max(0.0, 1.0 + level.GetStat("support_attack_skills_elemental_damage_+%_final") / 100.0);
        finalCostFactor *= SupportFinalCostFactor(level);
        attackSpeedIncPct += level.GetStat("attack_speed_+%");
        deadlyHeraldMult *= std::max(0.0, 1.0 + level.GetStat("support_deadly_heralds_damage_+%_final") / 100.0);
        rageMeleeHit += level.GetStat("gain_x_rage_on_melee_hit");
        attackSpeedBelowMaxRagePct += level.GetStat("support_rage_attack_speed_+%_while_not_at_maximum_rage");
        remnantPickupRangeIncPct += level.GetStat("remnant_pickup_range_+%");
        additionalRemnantChancePct += level.GetStat("chance_%_to_create_additional_remnant");
        ancestralStrikeIntervalSec = std::max(ancestralStrikeIntervalSec,
            level.GetStat("ancestral_call_spirit_strike_interval_ms") / 1000.0);
        cooldownRecoveryIncPct += level.GetStat("support_cooldown_reduction_cooldown_recovery_+%");
        closeCombatPct += level.GetStat("support_close_combat_attack_damage_+%_final_from_distance");
        durationMult *= std::max(0.0, 1.0 + level.GetStat("support_more_duration_skill_effect_duration_+%_final") / 100.0);
    }

    Gen1SupportEffectSummary SummarizeGen1SupportEffect(const GemLevelData& supportLevel) noexcept
    {
        Gen1SupportEffectSummary s;
        s.poisonChancePct = supportLevel.GetStat("base_chance_to_poison_on_hit_%");
        s.heavyStunCharges = {
            supportLevel.GetStat("chance_to_gain_endurance_charge_on_heavy_stunning_non_unique_enemy_%"),
            supportLevel.GetStat("gain_x_endurance_charges_on_heavy_stunning_unique_enemy")
        };
        const double chargePerPower = supportLevel.GetStat(
            "surpassing_chance_x%_to_gain_endurance_charge_per_monster_power_on_heavy_stun");
        if (chargePerPower > 0.0) {
            // The verified tiers (10/15%) yield whole charges at boss power 20.
            s.heavyStunCharges = { chargePerPower * MetaMonsterPower(false),
                chargePerPower * MetaMonsterPower(true) / 100.0 };
        }
        const auto moreMultFromPct = [](double pct) noexcept {
            return PobRoundDec(1.0 + pct / 100.0, 10);
        };

        // 분기 (Fork)
        if (supportLevel.GetStat("projectiles_fork", 0.0) > 0.0) {
            s.projectilesFork = true;
        }
        if (const double v = supportLevel.GetStat("support_fork_forked_projectile_damage_+%_final", 0.0); v != 0.0) {
            s.forkedProjectileDamageMorePct = v;
            s.forkedProjectileDamageMult = moreMultFromPct(v);
        }

        // 연쇄 (Chain)
        s.afterChainDamageMult = moreMultFromPct(
            supportLevel.GetStat("support_chain_hit_damage_+%_final_after_chaining", 0.0));
        s.additionalChains = static_cast<std::int32_t>(std::llround(supportLevel.GetStat("number_of_chains", 0.0)));
        if (const double v = supportLevel.GetStat("support_chain_hit_damage_+%_final", 0.0); v != 0.0) {
            s.hitDamageMorePct = v;
            s.hitDamageMult = moreMultFromPct(v);
        }

        // 관통 (Pierce): PoB SkillStatMap div=100
        if (const double v = supportLevel.GetStat("base_chance_to_pierce_%", 0.0); v != 0.0) {
            s.pierceChancePct = v;
            s.pierceCount = PobRoundDec(v / 100.0, 10);
        }
        if (const double v = supportLevel.GetStat("support_pierce_projectile_damage_+%_final_if_pierced_enemy", 0.0); v != 0.0) {
            s.piercedEnemyDamageMorePct = v;
            s.piercedEnemyDamageMult = moreMultFromPct(v);
        }

        // 다중 사격 (Multishot)
        s.additionalProjectiles = static_cast<std::int32_t>(
            std::llround(supportLevel.GetStat("number_of_additional_projectiles", 0.0)));
        if (const double v = supportLevel.GetStat("support_multiple_damage_+%_final", 0.0); v != 0.0) {
            s.damageMorePct = v;
            s.damageMult = moreMultFromPct(v);
        }
        if (const double v = supportLevel.GetStat("support_scattershot_skill_speed_+%_final", 0.0); v != 0.0) {
            s.skillSpeedMorePct = v;
            s.skillSpeedMult = moreMultFromPct(v);
        }

        // 주문 메아리 (Spell Echo)
        s.echoCascades = static_cast<std::int32_t>(
            std::llround(supportLevel.GetStat("support_spell_echo_number_of_echo_cascades", 0.0)));
        s.echoedAreaOfEffectIncPct = supportLevel.GetStat("echoed_spell_area_of_effect_+%", 0.0);
        if (const double v = supportLevel.GetStat("support_multicast_cast_speed_+%_final", 0.0); v != 0.0) {
            s.castSpeedMorePct = v;
            s.castSpeedMult = moreMultFromPct(v);
        }

        // 봉인 해제 (Unleash)
        if (supportLevel.GetStat("base_skill_is_sealed_skill", 0.0) > 0.0) {
            s.isSealedSkill = true;
        }
        s.maxSeals = static_cast<std::int32_t>(std::llround(supportLevel.GetStat("base_maximum_seals_for_skill", 0.0)));
        s.sealGainIntervalPctOfCastTime =
            supportLevel.GetStat("support_%_of_total_cast_time_as_base_skill_seal_gain_interval", 0.0);
        s.repeatsPerBrokenSeal = static_cast<std::int32_t>(
            std::llround(supportLevel.GetStat("skill_rapid_fire_repeats_per_broken_seal", 0.0)));
        if (const double v = supportLevel.GetStat("support_spell_rapid_fire_repeat_use_damage_+%_final", 0.0); v != 0.0) {
            s.repeatUseDamageMorePct = v;
            s.repeatUseDamageMult = moreMultFromPct(v);
        }

        // 제어된 파괴 (Controlled Destruction)
        if (supportLevel.GetStat("global_cannot_crit", 0.0) > 0.0) {
            s.cannotCrit = true;
        }
        if (const double v = supportLevel.GetStat("support_controlled_destruction_spell_damage_+%_final", 0.0); v != 0.0) {
            s.spellHitDamageMorePct = v;
            s.spellHitDamageMult = moreMultFromPct(v);
        }

        // 범위 확대 / 집중 효과 (Magnified Area / Concentrated Area)
        s.areaOfEffectIncPct = supportLevel.GetStat("base_skill_area_of_effect_+%", 0.0);
        if (const double v = supportLevel.GetStat("support_concentrated_effect_skill_area_of_effect_+%_final", 0.0); v != 0.0) {
            s.areaOfEffectMorePct = v;
            s.areaOfEffectMult = moreMultFromPct(v);
        }
        double areaDmgMore = 0.0;
        double areaDmgMult = 1.0;
        if (const double v = supportLevel.GetStat("support_area_concentrate_area_damage_+%_final", 0.0); v != 0.0) {
            areaDmgMore += v;
            areaDmgMult *= (1.0 + v / 100.0);
        }
        if (const double v = supportLevel.GetStat("support_increased_area_damage_+%_final", 0.0); v != 0.0) {
            areaDmgMore += v;
            areaDmgMult *= (1.0 + v / 100.0);
        }
        s.areaDamageMorePct = areaDmgMore;
        s.areaDamageMult = PobRoundDec(areaDmgMult, 10);

        // 정밀 치명타 (Pinpoint Critical)
        if (const double v = supportLevel.GetStat("support_pinpoint_critical_strike_chance_+%_final", 0.0); v != 0.0) {
            s.critChanceMorePct = v;
            s.critChanceMult = moreMultFromPct(v);
        }
        if (const double v = supportLevel.GetStat("support_pinpoint_critical_strike_multiplier_+%_final", 0.0); v != 0.0) {
            s.critDamageBonusMorePct = v;
            s.critDamageBonusMult = moreMultFromPct(v);
        }

        // The unified support has one stat, while 0.5 uses three distinct support IDs.
        const auto elementalPen = supportLevel.GetStat("base_penetrate_elemental_resistances_%");
        s.penetrationPct[static_cast<std::size_t>(DamageType::Fire)] =
            elementalPen + supportLevel.GetStat("base_reduce_enemy_fire_resistance_%", 0.0);
        s.penetrationPct[static_cast<std::size_t>(DamageType::Cold)] =
            elementalPen + supportLevel.GetStat("base_reduce_enemy_cold_resistance_%", 0.0);
        s.penetrationPct[static_cast<std::size_t>(DamageType::Lightning)] =
            elementalPen + supportLevel.GetStat("base_reduce_enemy_lightning_resistance_%", 0.0);

        // 시전 속도 (Rapid Casting)
        s.castSpeedIncPct = supportLevel.GetStat("base_cast_speed_+%", 0.0);

        return s;
    }

    namespace
    {
        // PoE 3.30(PoB 2.68.1 Data/Misc.lua) 기본 충전 보너스:
        // 인내: 물리 피해 감소 +4% + 원소 피해 감소 +4%(저항 아님), 격분: 공속 +4%/피해 증폭 +4%, 권능: 치명타 +50%
        constexpr double kEndurancePhysAndElemDR = 4.0;
        constexpr double kFrenzySpeedAndMore = 4.0;
        constexpr double kPowerCritInc = 50.0;

        // 세대 1 Archmage 스탯 키(PoB Data/Skills/act_int.lua ArchmagePlayer statSets[1]).
        constexpr const char* kArchmageManaCostPermyriadStat =
            "archmage_max_mana_permyriad_to_add_to_non_channelled_spell_mana_cost";
        constexpr const char* kArchmageGainAsLightningPer100ManaStat =
            "archmage_all_damage_%_to_gain_as_lightning_to_grant_to_non_channelling_spells_per_100_max_mana";
        constexpr const char* kBaseDealNoDamageStat = "base_deal_no_damage";

        struct AggregatedGearStats
        {
            double armour = 0.0;
            double evasion = 0.0;
            double energyShield = 0.0;
            double attackBlock = 0.0;

            double flatLife = 0.0;
            double incLifePct = 0.0;
            double flatMana = 0.0;
            double incManaPct = 0.0;
            double flatEnergyShield = 0.0;
            double incEnergyShieldPct = 0.0;

            double flatArmour = 0.0;
            double incArmourPct = 0.0;
            double flatEvasion = 0.0;
            double incEvasionPct = 0.0;
            double incArmourAndEvasionPct = 0.0;

            double fireResist = 0.0;
            double coldResist = 0.0;
            double lightningResist = 0.0;
            double chaosResist = 0.0;
            double physDamageReduction = 0.0;

            double attackBlockChance = 0.0;
            double spellBlockChance = 0.0;
            double attackBlockMaxBonusPct = 0.0;
            double spellBlockMaxBonusPct = 0.0;
            double incEsRechargeRatePct = 0.0;
            double fasterEsRechargeStartPct = 0.0;

            // 무기 로컬(주무기/쌍수) + 글로벌 공격 추가 피해
            bool hasWeaponStats = false;
            bool isDualWielding = false;
            double weaponPhysMin = 0.0;
            double weaponPhysMax = 0.0;
            double weaponFireMin = 0.0;
            double weaponFireMax = 0.0;
            double weaponColdMin = 0.0;
            double weaponColdMax = 0.0;
            double weaponLightningMin = 0.0;
            double weaponLightningMax = 0.0;
            double weaponChaosMin = 0.0;
            double weaponChaosMax = 0.0;
            double weaponCritChancePct = 5.0;
            double weaponCritDamageBonusPct = 0.0;
            double weaponLocalSpeedMult = 1.0;

            double addedAttackPhysMin = 0.0;
            double addedAttackPhysMax = 0.0;
            double addedAttackFireMin = 0.0;
            double addedAttackFireMax = 0.0;
            double addedAttackColdMin = 0.0;
            double addedAttackColdMax = 0.0;
            double addedAttackLightningMin = 0.0;
            double addedAttackLightningMax = 0.0;
            double addedAttackChaosMin = 0.0;
            double addedAttackChaosMax = 0.0;

            double addedSpellFireMin = 0.0;
            double addedSpellFireMax = 0.0;
            double addedSpellColdMin = 0.0;
            double addedSpellColdMax = 0.0;
            double addedSpellLightningMin = 0.0;
            double addedSpellLightningMax = 0.0;
            double addedSpellChaosMin = 0.0;
            double addedSpellChaosMax = 0.0;

            double incPhysicalDamagePct = 0.0;
            double incSpellDamagePct = 0.0;
            double incFireDamagePct = 0.0;
            double incColdDamagePct = 0.0;
            double incLightningDamagePct = 0.0;
            double incElementalAttackDamagePct = 0.0;

            double incAttackSpeedPct = 0.0;
            double incCastSpeedPct = 0.0;
            double incGlobalCritChancePct = 0.0;
            double incSpellCritChancePct = 0.0;
            double globalCritMultiplierPct = 0.0;

            double lifeRegenPerSec = 0.0;
            double incManaRegenPct = 0.0;
            double manaRegenPerSec = 0.0;
            double incMovementSpeedPct = 0.0;

            // 5단계(정신력·주얼·고유 아이템)
            double flatSpirit = 0.0;
            double flatManaCostDelta = 0.0;
            double incGenericDamagePct = 0.0;
            double incMeleeDamagePct = 0.0;
            double incMeleePhysicalDamagePct = 0.0;
            double incElementalDamagePct = 0.0;
            double incAreaDamagePct = 0.0;
            double incAreaOfEffectPct = 0.0;
            double incAttackAreaOfEffectPct = 0.0;
            double incProjectileDamagePct = 0.0;
            double incChaosDamagePct = 0.0;
            double spellCritMultiPct = 0.0;
            double meleeCritMultiplierPct = 0.0;
            double elementalCritMultiPct = 0.0;
            double incDamageVsRarePct = 0.0;
            double esRecoupPct = 0.0;
            double itemRarityPct = 0.0;
            double reducedDamageOnLowLifePct = 0.0;
            double incEvasionOnLowLifePct = 0.0;
            double flatPhysTakenFromAttacksDelta = 0.0;

            bool cannotBeFrozen = false;
            bool shavronneChaosEs = false;
            bool starforgeShock = false;
            bool dealNoElemental = false;
            bool berekProlif = false;
            bool headhunter = false;
        };

        WeaponLocalStats AverageWeaponLocal(const WeaponLocalStats& a, const WeaponLocalStats& b) noexcept
        {
            return { 0.5 * (a.critDamageBonusPct + b.critDamageBonusPct), 0.5 * (a.lifeLeechPct + b.lifeLeechPct),
                0.5 * (a.manaLeechPct + b.manaLeechPct), 0.5 * (a.lifePerHit + b.lifePerHit),
                0.5 * (a.stunBuildupIncPct + b.stunBuildupIncPct), 0.5 * (a.flatArmourBreak + b.flatArmourBreak),
                0.5 * (a.sunderChancePct + b.sunderChancePct) };
        }

        void AccumulateGlobalItemStats(AggregatedGearStats& gear, const ItemStatTotals& s) noexcept
        {
            gear.flatLife += s.flatLife;
            gear.incLifePct += s.incLifePct;
            gear.flatMana += s.flatMana;
            gear.incManaPct += s.incManaPct;
            gear.flatEnergyShield += s.flatEnergyShield;
            gear.incEnergyShieldPct += s.incEnergyShieldPct;
            gear.flatArmour += s.flatArmour;
            gear.incArmourPct += s.incArmourPct;
            gear.flatEvasion += s.flatEvasion;
            gear.incEvasionPct += s.incEvasionPct;
            gear.incArmourAndEvasionPct += s.incArmourAndEvasionPct;
            gear.fireResist += s.fireResist;
            gear.coldResist += s.coldResist;
            gear.lightningResist += s.lightningResist;
            gear.chaosResist += s.chaosResist;
            gear.physDamageReduction += s.physDamageReduction;
            gear.attackBlockChance += s.attackBlockChance;
            gear.spellBlockChance += s.spellBlockChance;
            gear.attackBlockMaxBonusPct += s.attackBlockMaxBonusPct;
            gear.spellBlockMaxBonusPct += s.spellBlockMaxBonusPct;
            gear.incEsRechargeRatePct += s.incEsRechargeRatePct;
            gear.fasterEsRechargeStartPct += s.fasterEsRechargeStartPct;

            gear.addedAttackPhysMin += s.flatAttackPhysMin;
            gear.addedAttackPhysMax += s.flatAttackPhysMax;
            gear.addedAttackFireMin += s.flatAttackFireMin;
            gear.addedAttackFireMax += s.flatAttackFireMax;
            gear.addedAttackColdMin += s.flatAttackColdMin;
            gear.addedAttackColdMax += s.flatAttackColdMax;
            gear.addedAttackLightningMin += s.flatAttackLightningMin;
            gear.addedAttackLightningMax += s.flatAttackLightningMax;
            gear.addedAttackChaosMin += s.flatAttackChaosMin;
            gear.addedAttackChaosMax += s.flatAttackChaosMax;

            gear.addedSpellFireMin += s.flatSpellFireMin;
            gear.addedSpellFireMax += s.flatSpellFireMax;
            gear.addedSpellColdMin += s.flatSpellColdMin;
            gear.addedSpellColdMax += s.flatSpellColdMax;
            gear.addedSpellLightningMin += s.flatSpellLightningMin;
            gear.addedSpellLightningMax += s.flatSpellLightningMax;
            gear.addedSpellChaosMin += s.flatSpellChaosMin;
            gear.addedSpellChaosMax += s.flatSpellChaosMax;

            gear.incPhysicalDamagePct += s.incPhysicalDamagePct;
            gear.incSpellDamagePct += s.incSpellDamagePct;
            gear.incFireDamagePct += s.incFireDamagePct;
            gear.incColdDamagePct += s.incColdDamagePct;
            gear.incLightningDamagePct += s.incLightningDamagePct;
            gear.incElementalAttackDamagePct += s.incElementalAttackDamagePct;

            gear.incAttackSpeedPct += s.incAttackSpeedPct;
            gear.incCastSpeedPct += s.incCastSpeedPct;
            gear.incGlobalCritChancePct += s.incGlobalCritChancePct;
            gear.incSpellCritChancePct += s.incSpellCritChancePct;
            gear.globalCritMultiplierPct += s.globalCritMultiplierPct;
            gear.lifeRegenPerSec += s.lifeRegenPerSec;
            gear.incManaRegenPct += s.incManaRegenPct;
            gear.manaRegenPerSec += s.manaRegenPerSec;
            gear.incMovementSpeedPct += s.incMovementSpeedPct;

            gear.flatSpirit += s.flatSpirit;
            gear.flatManaCostDelta += s.flatManaCostDelta;
            gear.incGenericDamagePct += s.incGenericDamagePct;
            gear.incMeleeDamagePct += s.incMeleeDamagePct;
            gear.incMeleePhysicalDamagePct += s.incMeleePhysicalDamagePct;
            gear.incElementalDamagePct += s.incElementalDamagePct;
            gear.incAreaDamagePct += s.incAreaDamagePct;
            gear.incAreaOfEffectPct += s.incAreaOfEffectPct;
            gear.incAttackAreaOfEffectPct += s.incAttackAreaOfEffectPct;
            gear.incProjectileDamagePct += s.incProjectileDamagePct;
            gear.incChaosDamagePct += s.incChaosDamagePct;
            gear.spellCritMultiPct += s.spellCritMultiPct;
            gear.meleeCritMultiplierPct += s.meleeCritMultiplierPct;
            gear.elementalCritMultiPct += s.elementalCritMultiPct;
            gear.incDamageVsRarePct += s.incDamageVsRarePct;
            gear.esRecoupPct += s.esRecoupPct;
            gear.itemRarityPct += s.itemRarityPct;
            gear.reducedDamageOnLowLifePct += s.reducedDamageOnLowLifePct;
            gear.incEvasionOnLowLifePct += s.incEvasionOnLowLifePct;
            gear.flatPhysTakenFromAttacksDelta += s.flatPhysTakenFromAttacksDelta;

            gear.cannotBeFrozen = gear.cannotBeFrozen || s.cannotBeFrozen;
            gear.shavronneChaosEs = gear.shavronneChaosEs || s.shavronneChaosEs;
            gear.starforgeShock = gear.starforgeShock || s.starforgeShock;
            gear.dealNoElemental = gear.dealNoElemental || s.dealNoElemental;
            gear.berekProlif = gear.berekProlif || s.berekProlif;
            gear.headhunter = gear.headhunter || s.headhunter;
        }

        // 5단계: 활성 오라·전령·헤드헌터 동적 버프 합산
        struct AuraAndBuffTotals
        {
            double flatArmour = 0.0;
            double incArmourPct = 0.0;
            double moreArmourMult = 1.0;
            double flatEvasion = 0.0;
            double moreEvasionMult = 1.0;
            double flatEs = 0.0;
            double incEsPct = 0.0;
            double incEsRechargeRatePct = 0.0;

            double allElemResist = 0.0;
            double fireResist = 0.0;
            double coldResist = 0.0;
            double lightningResist = 0.0;
            double chaosResist = 0.0;
            double physDamageReduction = 0.0;

            double addedAttackFireMin = 0.0;
            double addedAttackFireMax = 0.0;
            double addedAttackColdMin = 0.0;
            double addedAttackColdMax = 0.0;
            double addedAttackLightMin = 0.0;
            double addedAttackLightMax = 0.0;

            double addedSpellFireMin = 0.0;
            double addedSpellFireMax = 0.0;
            double addedSpellColdMin = 0.0;
            double addedSpellColdMax = 0.0;

            double physAddedAsFirePct = 0.0;
            double physAddedAsColdPct = 0.0;
            double physAddedAsLightPct = 0.0;
            double moreSpellLightMult = 1.0;

            double incPhysicalDamagePct = 0.0;
            double incAttackSpeedPct = 0.0;
            double incCastSpeedPct = 0.0;
            double incMovementSpeedPct = 0.0;
            double incGlobalCritChancePct = 0.0;
            double critChanceMorePct = 0.0;
            double defencesMoreMult = 1.0;
            double globalCritMultiplierPct = 0.0;

            bool elementalAilmentImmune = false;
            bool archmageActive = false;
            double archmageManaCostPermyriad = 0.0;
            double archmageGainAsLightningPer100Mana = 0.0;
        };

        struct AppliedSupportEntry
        {
            const GemInstance* inst = nullptr;
            const SkillEffectDefinition* def = nullptr;
            const GemLevelData* level = nullptr;
        };

        struct CollectedSupports
        {
            std::vector<AppliedSupportEntry> applied;
            std::unordered_set<std::string> extraSkillTypes;
        };

        // 소켓 수 상한 내에서 중복·요구치·호환을 통과한 보조 젬 목록을 모은다.
        // 세대 0은 기존 단일 패스 addSkillTypes 수집을 유지하고,
        // 세대 1은 같은 계열(gemFamily) 중복 제한과 PoB 2패스(CalcActiveSkill.lua:179-228)를 적용한다.
        CollectedSupports CollectAppliedSupports(
            const GemInstance& gemInst,
            const DataPack& pack,
            const StatSnapshot& snap,
            bool enforceGemRequirements,
            std::uint32_t generation,
            bool enforceReadiness,
            const std::unordered_set<std::string>* initialExtraTypes = nullptr)
        {
            CollectedSupports result;
            if (initialExtraTypes) {
                result.extraSkillTypes = *initialExtraTypes;
            }
            AddInnateMarkDuration(gemInst, pack, generation, result.extraSkillTypes);

            const std::size_t maxSockets = std::min<std::size_t>(gemInst.socketedGems.size(), gemInst.socketCount);
            std::unordered_map<std::string, const GemInstance*> dedupSupports;
            std::unordered_set<std::string> seenFamilies;
            std::vector<std::string> dedupOrder;
            for (std::size_t s = 0; s < maxSockets; ++s) {
                const auto& supInst = gemInst.socketedGems[s];
                if (enforceReadiness && generation != 0 && !GemForms::ClassifyUse(generation, supInst.gemId).socket) {
                    continue;
                }
                const auto* sDef = pack.FindGem(supInst.gemId, generation);
                if (!sDef || !sDef->isSupport) {
                    continue;
                }
                const auto* sLv = sDef->GetLevel(supInst.level);
                if (!sLv) {
                    continue;
                }
                if (enforceGemRequirements && !MeetsGemRequirements(*sLv, snap)) {
                    continue;
                }
                auto it = dedupSupports.find(supInst.gemId);
                if (it == dedupSupports.end()) {
                    if (generation != 0 && !sDef->gemFamily.empty() && !seenFamilies.insert(sDef->gemFamily).second) {
                        continue;
                    }
                    dedupSupports[supInst.gemId] = &supInst;
                    dedupOrder.push_back(supInst.gemId);
                } else if (supInst.level > it->second->level) {
                    it->second = &supInst;
                }
            }

            if (generation == 0) {
                for (const auto& supId : dedupOrder) {
                    const auto* supDef = pack.FindGem(supId, generation);
                    if (supDef && supDef->isSupport && !supDef->addSkillTypes.empty()) {
                        for (const auto& t : supDef->addSkillTypes) {
                            result.extraSkillTypes.insert(t);
                        }
                    }
                }
                for (const auto& supId : dedupOrder) {
                    const auto& supInst = *dedupSupports[supId];
                    if (!pack.CanSupportApply(supInst.gemId, gemInst.gemId,
                            result.extraSkillTypes.empty() ? nullptr : &result.extraSkillTypes, generation)) {
                        continue;
                    }
                    const auto* supDef = pack.FindGem(supInst.gemId, generation);
                    const auto* supLv = supDef ? supDef->GetLevel(supInst.level) : nullptr;
                    if (supDef && supLv) {
                        result.applied.push_back({ &supInst, supDef, supLv });
                    }
                }
                return result;
            }

            // 세대 1: 호환되는 보조 젬만 addSkillTypes를 더한 뒤 고정점까지 다시 판정한다.
            std::vector<std::size_t> rejected;
            for (std::size_t idx = 0; idx < dedupOrder.size(); ++idx) {
                const auto& supId = dedupOrder[idx];
                const auto* supDef = pack.FindGem(supId, generation);
                if (!supDef) continue;
                if (pack.CanSupportApply(supId, gemInst.gemId,
                        result.extraSkillTypes.empty() ? nullptr : &result.extraSkillTypes, generation)) {
                    for (const auto& t : supDef->addSkillTypes) {
                        result.extraSkillTypes.insert(t);
                    }
                } else {
                    rejected.push_back(idx);
                }
            }
            while (!rejected.empty()) {
                bool addedAny = false;
                std::vector<std::size_t> remaining;
                for (const std::size_t idx : rejected) {
                    const auto& supId = dedupOrder[idx];
                    const auto* supDef = pack.FindGem(supId, generation);
                    if (supDef && pack.CanSupportApply(supId, gemInst.gemId,
                            result.extraSkillTypes.empty() ? nullptr : &result.extraSkillTypes, generation)) {
                        addedAny = true;
                        for (const auto& t : supDef->addSkillTypes) {
                            result.extraSkillTypes.insert(t);
                        }
                    } else {
                        remaining.push_back(idx);
                    }
                }
                rejected = std::move(remaining);
                if (!addedAny) {
                    break;
                }
            }
            for (const auto& supId : dedupOrder) {
                const auto& supInst = *dedupSupports[supId];
                if (!pack.CanSupportApply(supInst.gemId, gemInst.gemId,
                        result.extraSkillTypes.empty() ? nullptr : &result.extraSkillTypes, generation)) {
                    continue;
                }
                const auto* supDef = pack.FindGem(supInst.gemId, generation);
                const auto* supLv = supDef ? supDef->GetLevel(supInst.level) : nullptr;
                if (supDef && supLv) {
                    result.applied.push_back({ &supInst, supDef, supLv });
                }
            }
            return result;
        }

        std::uint32_t ApplySpiritReservationEfficiency(const SkillEffectDefinition& def, const GemLevelData& level,
            std::uint64_t baseSpirit, const PassiveStatTotals& p) noexcept
        {
            // PoB 0.25.0 CalcDefence.lua:260-270 sums general and skill-specific efficiency before rounding.
            const double specific = level.GetStat("base_reservation_efficiency_+%") +
                (def.kind == GemKind::Herald ? p.heraldReservationEfficiencyPct :
                def.kind == GemKind::Trigger ? p.metaReservationEfficiencyPct : 0.0);
            const double efficiency = specific + (p.choiceRules ? p.spiritReservationEfficiencyPct : 0.0);
            // Trigger meta gems also have both persistent and buff tags in the 1.0 data.
            const double less = p.choiceRules && def.persistentBuff && def.kind != GemKind::Trigger ?
                std::max(0.0, 1.0 - p.equipment.persistentReservationLessPct / 100.0) : 1.0;
            if (efficiency == 0.0 && less == 1.0) {
                return static_cast<std::uint32_t>(std::min<std::uint64_t>(
                    baseSpirit, std::numeric_limits<std::uint32_t>::max()));
            }
            const double div = std::max(0.1, 1.0 + efficiency / 100.0);
            return static_cast<std::uint32_t>(std::min(std::round(static_cast<double>(baseSpirit) * less / div),
                static_cast<double>(std::numeric_limits<std::uint32_t>::max())));
        }

        const GemInstance* ResolveHeldSkill(const GemInstance& parent, const DataPack& pack,
            const StatSnapshot& snap, bool enforceRequirements, bool enforceReadiness)
        {
            if (!parent.instanceId || parent.socketCount > GemForms::kMaxGemSocketLimit ||
                parent.socketedGems.size() > parent.socketCount) return nullptr;
            const GemInstance* held = nullptr;
            for (const auto& gem : parent.socketedGems) {
                if (!gem.instanceId || gem.instanceId == parent.instanceId || !gem.socketedGems.empty()) return nullptr;
                const auto* def = pack.FindGem(gem.gemId, 1);
                if (!def) return nullptr;
                if (def->isSupport) continue;
                if (held || !pack.CanTriggerSocketSpell(parent.gemId, gem.gemId, 1) ||
                    (enforceReadiness && !GemForms::AllowsExecution(1, gem.gemId))) return nullptr;
                const auto* level = def->GetLevel(gem.level);
                if (!level || (enforceRequirements && !MeetsGemRequirements(*level, snap))) return nullptr;
                held = &gem;
            }
            return held;
        }

        std::uint32_t ComputeGemSpiritCost(
            const GemInstance& gemInst,
            const SkillEffectDefinition& def,
            const GemLevelData& level,
            const DataPack& pack,
            const PassiveStatTotals& p,
            const StatSnapshot& snap,
            bool enforceGemRequirements,
            std::uint32_t generation,
            bool enforceReadiness,
            const std::vector<AppliedSupportEntry>* precollectedSupports = nullptr)
        {
            std::uint64_t base = level.spiritCost.value_or(def.spiritCost);
            if (generation == 1 && def.kind == GemKind::Trigger && GemForms::HoldsSkillGem(def.id)) {
                if (!ResolveHeldSkill(gemInst, pack, snap, enforceGemRequirements, enforceReadiness)) return 0;
                if (def.id == "gem.Blasphemy") {
                    const auto perCurse = level.GetStat("blasphemy_base_spirit_reservation_per_socketed_curse");
                    base = static_cast<std::uint64_t>(std::clamp(perCurse, 0.0, 1000000.0));
                }
            }
            if (generation != 0) {
                CollectedSupports ownedSupports;
                const auto* applied = precollectedSupports;
                if (!applied) {
                    ownedSupports = CollectAppliedSupports(
                        gemInst, pack, snap, enforceGemRequirements, generation, enforceReadiness);
                    applied = &ownedSupports.applied;
                }
                for (const auto& entry : *applied) {
                    base += entry.level->spiritReservationAddition;
                }
            }
            return ApplySpiritReservationEfficiency(def, level, base, p);
        }

        bool CanReserveSpirit(const SkillEffectDefinition& def, std::uint32_t generation) noexcept
        {
            if (generation != 0) {
                return !def.isSupport && def.skillTypes.contains("HasReservation");
            }
            return def.kind == GemKind::Aura || def.kind == GemKind::Herald || def.spiritCost > 0 ||
                std::ranges::any_of(def.levels, [](const auto& entry) { return entry.second.spiritCost.value_or(0) > 0; });
        }

        struct MoreMultiplierPair
        {
            double exact = 1.0;
            double pobRounded = 1.0;
        };

        MoreMultiplierPair ComputeMoreMultiplier(const std::vector<double>& morePcts) noexcept
        {
            double exact = 1.0;
            for (const double pct : morePcts) {
                exact *= (1.0 + pct / 100.0);
            }
            const double cleanExact = PobRoundDec(exact, 10);
            return { cleanExact, PobRoundDec(cleanExact, 2) };
        }

        MoreMultiplierPair ComputeAreaMod(double incPct, const std::vector<double>& morePcts) noexcept
        {
            const double incMult = std::max(0.0, 1.0 + incPct / 100.0);
            const auto more = ComputeMoreMultiplier(morePcts);
            const double exact = PobRoundDec(incMult * more.exact, 10);
            const double pob = PobRoundDec(PobRoundDec(incMult * more.pobRounded, 10), 2);
            return { exact, pob };
        }

        MoreMultiplierPair ComputeSpeedMod(double incPct, const std::vector<double>& morePcts) noexcept
        {
            const double incMult = std::max(0.1, 1.0 + incPct / 100.0);
            const auto more = ComputeMoreMultiplier(morePcts);
            const double exact = std::max(0.1, PobRoundDec(incMult * more.exact, 10));
            const double pob = std::max(0.1, PobRoundDec(PobRoundDec(incMult * more.pobRounded, 10), 2));
            return { exact, pob };
        }

        double GetMapStat(
            const std::unordered_map<std::string, double>& stats,
            const std::string& key,
            double fallback = 0.0) noexcept
        {
            const auto it = stats.find(key);
            return it == stats.end() ? fallback : it->second;
        }

        bool HasMapStat(const std::unordered_map<std::string, double>& stats, const std::string& key) noexcept
        {
            return stats.contains(key);
        }

        // 이 스킬이 소모하는 주입과 그때 붙는 수치를 읽는다. 소모하지 않는 스킬은 빈 값이다.
        // 아크처럼 따로 statSet이 없는 스킬은 소모 표시 스탯만, 전기불꽃은 조건 문구만 있어 둘 다 본다.
        std::optional<SkillInfusion> ReadSkillInfusion(const SkillEffectDefinition& gem, std::uint8_t level)
        {
            if (gem.statSets.empty()) return std::nullopt;
            const auto stats = gem.statSets.front().BuildEffectiveStats(level);
            std::optional<InfusionKind> kind;
            if (GetMapStat(stats, "active_skill_consumes_a_fire_infusion") > 0.0) kind = InfusionKind::Fire;
            else if (GetMapStat(stats, "active_skill_consumes_a_cold_infusion") > 0.0) kind = InfusionKind::Cold;
            else if (GetMapStat(stats, "active_skill_consumes_a_lightning_infusion") > 0.0) kind = InfusionKind::Lightning;
            for (const auto& set : gem.statSets) {
                if (!kind) kind = InfusionKindOfCondition(set.condition);
            }
            if (!kind) return std::nullopt;

            SkillInfusion infusion;
            infusion.kind = *kind;
            infusion.damageMorePct = GetMapStat(stats, "arc_damage_+%_final_from_infusion_consumption");
            infusion.additionalChains = static_cast<std::uint8_t>(
                std::clamp(GetMapStat(stats, "arc_chains_gained_from_infusion_consumption"), 0.0, 32.0));
            infusion.keepChancePct = GetMapStat(stats, "chance_to_not_consume_infusion_%");
            infusion.pathGroundIntervalSec = GetMapStat(stats, "ball_lightning_infused_burning_ground_interval_ms") / 1000.0;
            infusion.speedChangePctPerSecond = GetMapStat(stats, "ball_lightning_infused_acceleration");
            for (const auto& set : gem.statSets) {
                if (ClassifyStatSetRole(set.index, set.condition) != DamageSourceRole::InfusedLodged) continue;
                infusion.lodgedExplosionChunks = static_cast<std::uint8_t>(
                    std::clamp(set.GetEffectiveStat(level, "frost_darts_explode_creates_X_mortars"), 0.0, 8.0));
            }
            return infusion;
        }

        // 상태 이상을 소모해 터지는 스킬의 규칙을 읽는다. 반경은 주 피해원과 같은 범위 배율을 받는다.
        std::optional<AilmentBlast> ReadAilmentBlast(const std::unordered_map<std::string, double>& stats, const SkillDamageSource& primary)
        {
            const double depth = GetMapStat(stats, "snap_maximum_proliferation_depth");
            if (depth < 1.0) return std::nullopt;
            const double frostbolt = GetMapStat(stats, "active_skill_base_secondary_area_of_effect_radius");
            const auto radius = [&](double areaMod) { return PobCalcRadius(frostbolt, areaMod) * kPoe2ToSkyrimDistanceScale; };
            return AilmentBlast{
                .spreadDelaySec = std::max(0.0, GetMapStat(stats, "snap_proliferation_base_delay_ms")) / 1000.0,
                .spreadDelayRangeSec = std::max(0.0, GetMapStat(stats, "snap_proliferation_delay_range_ms")) / 1000.0,
                .maximumDepth = static_cast<std::uint8_t>(std::min(depth, 8.0)),
                .extraRemnantChancePct = GetMapStat(stats, "chance_%_to_spawn_another_infusion_remnant"),
                .frostboltRadiusSkyrim = radius(primary.areaOfEffectMod),
                .echoedFrostboltRadiusSkyrim = radius(primary.echoedAreaOfEffectMod),
            };
        }

        PassiveWeapon WeaponPassiveKind(std::string_view tag)
        {
            return tag.ends_with("Sword") ? PassiveWeapon::Sword :
                tag.ends_with("Axe") ? PassiveWeapon::Axe :
                tag.ends_with("Mace") ? PassiveWeapon::Mace :
                tag == "Dagger" ? PassiveWeapon::Dagger :
                tag == "Bow" ? PassiveWeapon::Bow :
                tag == "Crossbow" ? PassiveWeapon::Crossbow : PassiveWeapon::Count;
        }

        // 든 무기 종류에 붙는 패시브(양손·한손과 무기별)를 합친다.
        PassiveWeaponStats HeldWeaponPassives(const EquippedSlotInput& weapon, std::string_view tag, const PassiveStatTotals& p)
        {
            if (!weapon.isWeapon) {
                return {};
            }
            auto out = p.weapons[static_cast<std::size_t>(weapon.isTwoHanded ? PassiveWeapon::TwoHand : PassiveWeapon::OneHand)];
            const auto type = WeaponPassiveKind(tag);
            if (type != PassiveWeapon::Count) {
                const auto& specific = p.weapons[static_cast<std::size_t>(type)];
                out.damageIncPct += specific.damageIncPct;
                out.speedIncPct += specific.speedIncPct;
                out.critChanceIncPct += specific.critChanceIncPct;
                out.critBonusIncPct += specific.critBonusIncPct;
                out.physicalDamageIncPct += specific.physicalDamageIncPct;
                if (type == PassiveWeapon::Bow && p.projectileSpeedIncreasesBowDamage)
                    out.damageIncPct += p.projectileSpeedIncPct;
            }
            return out;
        }

        PassiveWeaponStats MainHandWeaponPassives(const Layer1Input& l1, const PassiveStatTotals& p)
        {
            return HeldWeaponPassives(l1.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)], l1.mainWeaponTag, p);
        }

        // 결정 410. 아래 항은 이 파일의 공격·주문 스킬 식과 같아야 한다(test_native_damage가 비교한다).
        // weapon은 그 적중을 낸 손의 무기 종류 패시브다.
        NativeHitBonuses CollectNativeHitBonuses(const PassiveStatTotals& p, const Layer1Input& l1, const Layer2Input& l2,
            bool chaosInoculation, bool dualWielding, double auraPhysicalIncPct, const PassiveWeaponStats& weapon)
        {
            const auto& mainHand = l1.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
            const auto& offHand = l1.equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)];
            const bool lowLife = !chaosInoculation && l2.lowLife;
            const bool meleeWeapon = mainHand.isWeapon &&
                l1.mainWeaponTag != "Bow" && l1.mainWeaponTag != "Crossbow" && l1.mainWeaponTag != "Staff";
            NativeHitBonuses out;

            const double attack = p.incGlobalDamagePct + p.incAttackDamagePct + weapon.damageIncPct +
                (offHand.occupied && !offHand.isWeapon ? p.shieldAttackDamageIncPct : 0.0) +
                (dualWielding ? p.dualWieldAttackDamageIncPct : 0.0) +
                (lowLife ? p.lowLifeAttackDamageIncPct : 0.0) +
                (l2.fullLife ? p.fullLifeAttackDamageIncPct : 0.0) +
                (l2.moving ? p.movingAttackDamageIncPct : 0.0);
            const double spell = p.incGlobalDamagePct + p.incSpellDamagePct + (meleeWeapon ? p.meleeWeaponSpellDamageIncPct : 0.0);
            const double physical = p.incPhysicalDamagePct + auraPhysicalIncPct;
            const std::array<double, 3> elements{ p.incFireDamagePct, p.incColdDamagePct, p.incLightningDamagePct };
            out.attackIncPct[static_cast<std::size_t>(DamageType::Physical)] =
                attack + physical + p.incPhysicalAttackDamagePct + weapon.physicalDamageIncPct;
            out.spellIncPct[static_cast<std::size_t>(DamageType::Physical)] = spell + physical + p.incPhysicalSpellDamagePct;
            for (std::size_t i = 0; i < elements.size(); ++i) {
                const auto type = static_cast<std::size_t>(DamageType::Fire) + i;
                const double elemental = p.incElementalDamagePct + elements[i];
                out.attackIncPct[type] = attack + elemental + p.incElementalAttackDamagePct;
                out.spellIncPct[type] = spell + elemental;
            }
            out.attackIncPct[static_cast<std::size_t>(DamageType::Cold)] += p.attackColdDamageIncPct;
            out.attackIncPct[static_cast<std::size_t>(DamageType::Chaos)] = attack + p.incChaosDamagePct;
            out.spellIncPct[static_cast<std::size_t>(DamageType::Chaos)] = spell + p.incChaosDamagePct;

            out.meleeIncPct = p.incMeleeDamagePct;
            out.meleePhysicalIncPct = p.incMeleePhysicalDamagePct;
            out.projectileIncPct = p.projectileDamageIncPct;
            out.attackAreaIncPct = p.incAreaDamagePct + p.attackAreaDamageIncPct;
            out.spellAreaIncPct = p.incAreaDamagePct + p.spellAreaDamageIncPct;
            out.channellingIncPct = p.channellingDamageIncPct;
            out.triggeredSpellIncPct = p.triggeredSpellDamageIncPct;

            out.attackSpeedIncPct = l1.incAttackSpeedPct + p.incAttackSpeedPct + weapon.speedIncPct +
                (dualWielding ? p.dualWieldAttackSpeedIncPct : 0.0);
            out.meleeSpeedIncPct = p.incMeleeAttackSpeedPct;
            out.castSpeedIncPct = p.incCastSpeedPct + (l2.fullLife ? p.fullLifeCastSpeedIncPct : 0.0) +
                (lowLife ? p.lowLifeCastSpeedIncPct : 0.0);
            out.elementalSpeedIncPct = p.elementalSkillSpeedIncPct;
            out.lightningSpeedIncPct = p.lightningSkillSpeedIncPct;
            out.coldCastSpeedIncPct = p.coldCastSpeedIncPct;

            out.spellCritChanceIncPct = l1.incCritChancePct + p.incGlobalCritChancePct + p.incSpellCritChancePct;
            out.spellCritBonusPct = p.globalCritMultiplierPct + p.spellCritMultiplierPct;
            out.spellCritLifeFactor = l2.fullLife ? p.fullLifeCritBonusMult : lowLife ? p.lowLifeCritBonusMult : 1.0;
            out.spellCritBonusFactor = std::max(0.0, 1.0 + (p.globalCritBonusIncPct + p.spellCritBonusIncPct) / 100.0) *
                out.spellCritLifeFactor;
            return out;
        }

        void RoundDamagePacketPob(DamagePacket& damage) noexcept
        {
            for (auto& r : damage.byType) {
                r.min = PobRound(r.min);
                r.max = PobRound(r.max);
            }
            for (auto& r : damage.randomElementExtra) {
                r.min = PobRound(r.min);
                r.max = PobRound(r.max);
            }
            for (auto& r : damage.targetAilmentExtra) {
                r.min = PobRound(r.min);
                r.max = PobRound(r.max);
            }
        }

        DamagePacket ScaleDamagePacketUniform(const DamagePacket& src, double mult) noexcept
        {
            DamagePacket out = src;
            for (auto& r : out.byType) {
                r.min *= mult;
                r.max *= mult;
            }
            for (auto& r : out.randomElementExtra) {
                r.min *= mult;
                r.max *= mult;
            }
            for (auto& r : out.targetAilmentExtra) {
                r.min *= mult;
                r.max *= mult;
            }
            return out;
        }

        ComputedSkillStats ComputeSingleSkill(
            const GemInstance& gemInst,
            const DataPack& pack,
            const Config& config,
            const ContentFeatures& features,
            const Layer1Input& l1,
            const Layer2Input& l2,
            const StatSnapshot& snap,
            const PassiveStatTotals& globalPassives,
            const AggregatedGearStats& gear,
            const AuraAndBuffTotals& aura,
            double armourScaleMult,
            double extraManaMultPct,
            double extraMoreSpellDmgPct,
            bool isTriggered,
            double triggerMinCooldown,
            bool auraIsActive = false,
            const std::unordered_set<std::string>* initialExtraTypes = nullptr)
        {
            ComputedSkillStats out;
            out.gemInstanceId = gemInst.instanceId;
            out.gemId = gemInst.gemId;
            out.level = gemInst.level;
            out.isTriggered = isTriggered;

            if (l1.enforceGemReadiness && !GemForms::AllowsExecution(l1.gemGeneration, gemInst.gemId)) {
                return out;
            }
            const auto* def = pack.FindGem(gemInst.gemId, l1.gemGeneration, snap.SkillQuality(gemInst.quality));
            if (!def) {
                return out;
            }
            // Copy only when a connected-support bonus is present. Never modify a sibling slot.
            std::unique_ptr<PassiveStatTotals> linked;
            const auto& equipment = globalPassives.equipment;
            SupportColours colours{};
            if (l1.gemGeneration == 1 && globalPassives.choiceRules &&
                (equipment.damagePerRedPct || equipment.speedPerGreenPct || equipment.critPerBluePct)) {
                colours = CountSupportColours(gemInst, pack);
                linked = std::make_unique<PassiveStatTotals>(globalPassives);
                linked->incGlobalDamagePct += colours.red * equipment.damagePerRedPct;
                linked->incAttackSpeedPct += colours.green * equipment.speedPerGreenPct;
                linked->incCastSpeedPct += colours.green * equipment.speedPerGreenPct;
                linked->incGlobalCritChancePct += colours.blue * equipment.critPerBluePct;
            }
            const auto& p = linked ? *linked : globalPassives;
            out.kind = def->kind;
            const auto* natural = def->GetLevel(gemInst.level);
            out.level = def->CalculationLevel(gemInst.level, snap.requiredAttributeSkillLevels);
            const auto* lv = out.level == gemInst.level ? natural : def->GetCalculationRow(out.level);
            if (!lv || !natural) return out;
            out.requirementMet = MeetsGemRequirements(*natural, snap);
            if (l1.gemGeneration == 1 && p.choiceRules && (!config.enforceGemRequirements || out.requirementMet)) {
                // Only the gem's own skills may require Glory. Never infer a cost
                // from a support, name, trigger or Banner modifier.
                constexpr auto key = "active_skill_requires_X_glory";
                out.gloryCost = def->statSets.empty() ? lv->GetStat(key) :
                    def->statSets.front().GetEffectiveStat(out.level, key, lv->GetStat(key));
                // A Banner builds Glory only while its reservation is on. The placed
                // skill, not the reservation, holds the cost.
                if (auraIsActive) {
                    for (const auto& effect : def->additionalEffects) {
                        const auto* row = effect.isSupport ? nullptr : effect.GetLevel(out.level);
                        if (row) out.gloryCost = std::max(out.gloryCost, row->GetStat(key));
                    }
                }
            }
            const auto collectedSupports = CollectAppliedSupports(
                gemInst, pack, snap, config.enforceGemRequirements, l1.gemGeneration,
                l1.enforceGemReadiness, initialExtraTypes);
            const auto& extraSkillTypes = collectedSupports.extraSkillTypes;
            out.spiritCost = ComputeGemSpiritCost(
                gemInst, *def, *lv, pack, p, snap, config.enforceGemRequirements,
                l1.gemGeneration, l1.enforceGemReadiness, &collectedSupports.applied);
            out.auraActive = auraIsActive;
            // The reservation and the skill it grants have different costs and cooldowns.
            const auto* command = def->id == "gem.SkeletalStormMage" ? def->FindAdditionalEffect("CommandSkeletalStormMagePlayer") :
                def->id == "gem.Convalescence" ? def->FindAdditionalEffect("ConvalescenceActivePlayer") : nullptr;
            const auto* action = command ? command->GetLevel(out.level) : lv;
            if (!action) return out;

            const double baseCritMultiplier = 100.0 + ActiveRuleValues().critical.playerBonusPercent;
            // PoE1 충전은 들고만 있어도 세진다. PoE2 충전은 소모할 때만 효과가 있다.
            const bool inherentCharges = l1.gemGeneration == 0;
            const std::uint8_t clampedFrenzy = inherentCharges ? snap.charges[Index(ChargeKind::Frenzy)] : std::uint8_t{};
            const std::uint8_t clampedPower = inherentCharges ? snap.charges[Index(ChargeKind::Power)] : std::uint8_t{};

            double manaMult = 1.0 + extraManaMultPct / 100.0;
            double morePhysMult = 1.0;
            double moreAreaDmgMult = 1.0;
            double moreProjDmgMult = 1.0;
            double moreHitDmgMult = 1.0;
            double moreSpellDmgMult = (1.0 + extraMoreSpellDmgPct / 100.0) *
                (1.0 + p.rageSpellDamageMorePct / 100.0) * (1.0 + p.spellDamageMorePct / 100.0);
            // Pain Attunement: 저체력(CI 제외) 시 주문 피해 30% 증폭
            if (!snap.chaosInoculation && p.painAttunement && l2.lowLife) {
                moreSpellDmgMult *= 1.30;
            }
            const double baseSpellNonSupportMore = moreSpellDmgMult;
            double moreAllDmgMult = 1.0 + (clampedFrenzy * kFrenzySpeedAndMore) / 100.0;
            double moreAtkSpeedMult = 1.0;
            double moreCastSpeedMult = 1.0;
            double incAreaPct = p.incAreaOfEffectPct + gear.incAreaOfEffectPct;
            double moreAreaMult = 1.0;
            double addBaseCritPct = p.baseGlobalCritPct;
            double incCritPct = l1.incCritChancePct + p.incGlobalCritChancePct +
                gear.incGlobalCritChancePct + aura.incGlobalCritChancePct + clampedPower * kPowerCritInc;
            bool noElemental = gear.dealNoElemental;
            bool noChaos = false;

            std::int32_t projCount = std::max<std::int32_t>(1, static_cast<std::int32_t>(std::llround(lv->GetStat("base_number_of_projectiles", 1.0))));
            std::int32_t chainCount = static_cast<std::int32_t>(std::llround(lv->GetStat("number_of_chains", 0.0)));
            bool forkEnabled = false;
            std::int32_t pierceCount = static_cast<std::int32_t>(std::llround(lv->GetStat("projectile_base_number_of_targets_to_pierce", 0.0)));
            bool alwaysPierce = lv->GetStat("always_pierce", 0.0) > 0.0;
            std::int32_t repeatCount = 0;

            // 세대 1(PoE2) 보조 누적 상태(l1.gemGeneration != 0 전용)
            std::int32_t gen1SupportAddProj = 0;
            std::int32_t gen1SupportAddChains = 0;
            double gen1SupportPierceChancePct = 0.0;
            std::int32_t gen1SupportFlatPierce = 0;
            double gen1SupportCastSpeedIncPct = 0.0;
            std::int32_t gen1EchoCascades = 0;
            double gen1EchoedAreaOfEffectIncPct = 0.0;
            bool gen1IsSealedSkill = false;
            std::int32_t gen1MaxSeals = 0;
            double gen1SealGainIntervalPctOfCastTime = 0.0;
            std::int32_t gen1RepeatsPerBrokenSeal = 0;
            bool gen1CannotCrit = false;
            double gen1ForkDmgMorePctSum = 0.0;
            double gen1PiercedDmgMorePctSum = 0.0;
            double gen1RepeatDmgMorePctSum = 0.0;
            std::vector<double> gen1UnconditionalDmgMorePcts;
            std::vector<double> gen1SpellHitDmgMorePcts;
            std::vector<double> gen1AreaDmgMorePcts;
            std::vector<double> gen1AreaMorePcts;
            std::vector<double> gen1CastSpeedMorePcts;
            std::vector<double> gen1SkillSpeedMorePcts;
            std::vector<double> gen1CritChanceMorePcts;
            std::vector<double> gen1CritBonusMorePcts;
            std::vector<double> gen1ForkDmgMorePcts;
            std::vector<double> gen1PiercedDmgMorePcts;
            std::vector<double> gen1RepeatDmgMorePcts;

            // 보조 젬 적용(호환되는 보조 젬만 반영, 6.1)
            for (const auto& entry : collectedSupports.applied) {
                const auto* supLv = entry.level;
                if (l1.gemGeneration == 0) {
                    if (supLv->manaMultiplier != 0.0) {
                        manaMult *= (1.0 + supLv->manaMultiplier / 100.0);
                    }

                    // 치명타 확률 증가: additional_base_critical_strike_chance(100분의 1%) + critical_strike_chance_+%
                    addBaseCritPct += supLv->GetStat("additional_base_critical_strike_chance", 0.0) / 100.0;
                    incCritPct += supLv->GetStat("critical_strike_chance_+%", 0.0);

                    // 근접 물리 피해
                    if (const double v = supLv->GetStat("support_melee_physical_damage_+%_final", 0.0); v != 0.0) {
                        morePhysMult *= (1.0 + v / 100.0);
                    }
                    if (const double v = supLv->GetStat("support_melee_physical_damage_attack_speed_+%_final", 0.0); v != 0.0) {
                        moreAtkSpeedMult *= (1.0 + v / 100.0);
                    }

                    // 포악함
                    if (const double v = supLv->GetStat("support_brutality_physical_damage_+%_final", 0.0); v != 0.0) {
                        morePhysMult *= (1.0 + v / 100.0);
                    }
                    if (supLv->GetStat("deal_no_elemental_damage", 0.0) > 0.0) {
                        noElemental = true;
                    }
                    if (supLv->GetStat("base_deal_no_chaos_damage", 0.0) > 0.0) {
                        noChaos = true;
                    }

                    // 효과 범위 증가 / 집중 효과
                    incAreaPct += supLv->GetStat("base_skill_area_of_effect_+%", 0.0);
                    if (const double v = supLv->GetStat("support_concentrated_effect_skill_area_of_effect_+%_final", 0.0); v != 0.0) {
                        moreAreaMult *= (1.0 + v / 100.0);
                    }
                    if (const double v = supLv->GetStat("support_area_concentrate_area_damage_+%_final", 0.0); v != 0.0) {
                        moreAreaDmgMult *= (1.0 + v / 100.0);
                    }

                    // 5단계 보조 젬: 상위 다중 투사체 / 연쇄 / 분기 / 관통 / 주문 메아리
                    projCount += static_cast<std::int32_t>(std::llround(supLv->GetStat("number_of_additional_projectiles", 0.0)));
                    if (const double v = supLv->GetStat("support_multiple_projectile_damage_+%_final", 0.0); v != 0.0) {
                        moreProjDmgMult *= (1.0 + v / 100.0);
                    }
                    chainCount += static_cast<std::int32_t>(std::llround(supLv->GetStat("number_of_chains", 0.0)));
                    if (const double v = supLv->GetStat("support_chain_hit_damage_+%_final", 0.0); v != 0.0) {
                        moreHitDmgMult *= (1.0 + v / 100.0);
                    }
                    if (supLv->GetStat("projectiles_fork", 0.0) > 0.0) {
                        forkEnabled = true;
                    }
                    if (const double v = supLv->GetStat("support_fork_projectile_damage_+%_final", 0.0); v != 0.0) {
                        moreProjDmgMult *= (1.0 + v / 100.0);
                    }
                    pierceCount += static_cast<std::int32_t>(std::llround(supLv->GetStat("projectile_base_number_of_targets_to_pierce", 0.0)));
                    if (const double v = supLv->GetStat("support_pierce_projectile_damage_+%_final", 0.0); v != 0.0) {
                        moreProjDmgMult *= (1.0 + v / 100.0);
                    }
                    repeatCount += static_cast<std::int32_t>(std::llround(supLv->GetStat("base_spell_repeat_count", 0.0)));
                    if (const double v = supLv->GetStat("support_multicast_cast_speed_+%_final", 0.0); v != 0.0) {
                        moreCastSpeedMult *= (1.0 + v / 100.0);
                    }
                    if (const double v = supLv->GetStat("support_echo_damage_+%_final", 0.0); v != 0.0) {
                        moreSpellDmgMult *= (1.0 + v / 100.0);
                    }
                } else {
                    if (supLv->costMultiplier > 0.0 && std::isfinite(supLv->costMultiplier)) {
                        manaMult *= supLv->costMultiplier;
                    }

                    // 공용 치명타·근접·포악함 키
                    addBaseCritPct += supLv->GetStat("additional_base_critical_strike_chance", 0.0) / 100.0;
                    incCritPct += supLv->GetStat("critical_strike_chance_+%", 0.0);
                    if (const double v = supLv->GetStat("support_melee_physical_damage_+%_final", 0.0); v != 0.0) {
                        morePhysMult *= (1.0 + v / 100.0);
                    }
                    if (const double v = supLv->GetStat("support_melee_physical_damage_attack_speed_+%_final", 0.0); v != 0.0) {
                        moreAtkSpeedMult *= (1.0 + v / 100.0);
                    }
                    if (const double v = supLv->GetStat("support_brutality_physical_damage_+%_final", 0.0); v != 0.0) {
                        morePhysMult *= (1.0 + v / 100.0);
                    }
                    if (supLv->GetStat("deal_no_elemental_damage", 0.0) > 0.0) {
                        noElemental = true;
                    }
                    if (supLv->GetStat("base_deal_no_chaos_damage", 0.0) > 0.0) {
                        noChaos = true;
                    }

                    // 세대 1(PoE2) 주문 보조 14종 키
                    const auto s = SummarizeGen1SupportEffect(*supLv);
                    out.elementalPenetration |= supLv->GetStat("base_penetrate_elemental_resistances_%") > 0;
                    out.supportPoisonChancePct += s.poisonChancePct;
                    out.supportHeavyStunCharges += s.heavyStunCharges;
                    out.supportDamage.Include(*supLv);
                    if (s.projectilesFork) {
                        forkEnabled = true;
                    }
                    if (s.forkedProjectileDamageMorePct != 0.0) {
                        gen1ForkDmgMorePcts.push_back(s.forkedProjectileDamageMorePct);
                        gen1ForkDmgMorePctSum += s.forkedProjectileDamageMorePct;
                    }
                    gen1SupportAddChains += s.additionalChains;
                    out.afterChainDamageMult *= s.afterChainDamageMult;
                    if (s.hitDamageMorePct != 0.0) {
                        gen1UnconditionalDmgMorePcts.push_back(s.hitDamageMorePct);
                    }
                    gen1SupportPierceChancePct += s.pierceChancePct;
                    gen1SupportFlatPierce += static_cast<std::int32_t>(
                        std::llround(supLv->GetStat("projectile_base_number_of_targets_to_pierce", 0.0)));
                    if (s.piercedEnemyDamageMorePct != 0.0) {
                        gen1PiercedDmgMorePcts.push_back(s.piercedEnemyDamageMorePct);
                        gen1PiercedDmgMorePctSum += s.piercedEnemyDamageMorePct;
                    }
                    gen1SupportAddProj += s.additionalProjectiles;
                    if (s.damageMorePct != 0.0) {
                        gen1UnconditionalDmgMorePcts.push_back(s.damageMorePct);
                    }
                    if (s.skillSpeedMorePct != 0.0) {
                        gen1SkillSpeedMorePcts.push_back(s.skillSpeedMorePct);
                        moreAtkSpeedMult *= (1.0 + s.skillSpeedMorePct / 100.0);
                    }
                    gen1EchoCascades += s.echoCascades;
                    gen1EchoedAreaOfEffectIncPct += s.echoedAreaOfEffectIncPct;
                    if (s.castSpeedMorePct != 0.0) {
                        gen1CastSpeedMorePcts.push_back(s.castSpeedMorePct);
                    }
                    if (s.isSealedSkill) {
                        gen1IsSealedSkill = true;
                    }
                    gen1MaxSeals += s.maxSeals;
                    gen1SealGainIntervalPctOfCastTime += s.sealGainIntervalPctOfCastTime;
                    gen1RepeatsPerBrokenSeal += s.repeatsPerBrokenSeal;
                    if (s.repeatUseDamageMorePct != 0.0) {
                        gen1RepeatDmgMorePcts.push_back(s.repeatUseDamageMorePct);
                        gen1RepeatDmgMorePctSum += s.repeatUseDamageMorePct;
                    }
                    if (s.cannotCrit) {
                        gen1CannotCrit = true;
                    }
                    if (s.spellHitDamageMorePct != 0.0) {
                        gen1SpellHitDmgMorePcts.push_back(s.spellHitDamageMorePct);
                    }
                    incAreaPct += s.areaOfEffectIncPct;
                    if (s.areaOfEffectMorePct != 0.0) {
                        gen1AreaMorePcts.push_back(s.areaOfEffectMorePct);
                    }
                    if (const double v = supLv->GetStat("support_area_concentrate_area_damage_+%_final", 0.0); v != 0.0) {
                        gen1AreaDmgMorePcts.push_back(v);
                    }
                    if (const double v = supLv->GetStat("support_increased_area_damage_+%_final", 0.0); v != 0.0) {
                        gen1AreaDmgMorePcts.push_back(v);
                    }
                    if (s.critChanceMorePct != 0.0) {
                        gen1CritChanceMorePcts.push_back(s.critChanceMorePct);
                    }
                    if (s.critDamageBonusMorePct != 0.0) {
                        gen1CritBonusMorePcts.push_back(s.critDamageBonusMorePct);
                    }
                    for (std::size_t dt = 0; dt < out.penetrationPct.size(); ++dt) {
                        out.penetrationPct[dt] += s.penetrationPct[dt];
                    }
                    gen1SupportCastSpeedIncPct += s.castSpeedIncPct;
                }
            }

            if (l1.gemGeneration != 0) {
                if (aura.critChanceMorePct != 0.0) gen1CritChanceMorePcts.push_back(aura.critChanceMorePct);
                moreHitDmgMult *= ComputeMoreMultiplier(gen1UnconditionalDmgMorePcts).exact;
                out.supportAreaDamageMult = ComputeMoreMultiplier(gen1AreaDmgMorePcts).exact;
                moreAreaDmgMult *= out.supportAreaDamageMult;
                moreSpellDmgMult *= ComputeMoreMultiplier(gen1SpellHitDmgMorePcts).exact;
                projCount += gen1SupportAddProj;
                chainCount += gen1SupportAddChains;
                pierceCount += gen1SupportFlatPierce +
                    static_cast<std::int32_t>(std::llround(gen1SupportPierceChancePct / 100.0));
                out.cannotCrit = gen1CannotCrit;
                out.critChanceMoreMult = ComputeMoreMultiplier(gen1CritChanceMorePcts).pobRounded;
                out.critDamageBonusMoreMult = ComputeMoreMultiplier(gen1CritBonusMorePcts).pobRounded;
                out.baseCritDamageBonusPct = ActiveRuleValues().critical.playerBonusPercent;
                out.forkCountMax = forkEnabled ? 1 : 0;
                out.forkedProjectileDamageMorePct = gen1ForkDmgMorePctSum;
                out.forkedProjectileDamageMult = ComputeMoreMultiplier(gen1ForkDmgMorePcts).pobRounded;
                out.supportPierceChancePct = gen1SupportPierceChancePct;
                if (const double pierced = lv->GetStat("active_skill_projectile_damage_+%_final_if_pierced_enemy"); pierced != 0.0) {
                    gen1PiercedDmgMorePcts.push_back(pierced);
                    gen1PiercedDmgMorePctSum += pierced;
                }
                out.piercedEnemyDamageMorePct = gen1PiercedDmgMorePctSum;
                out.piercedEnemyDamageMult = ComputeMoreMultiplier(gen1PiercedDmgMorePcts).pobRounded;
                out.echoCascades = static_cast<std::uint8_t>(std::clamp<std::int32_t>(gen1EchoCascades, 0, 16));
                out.totalRepeats = static_cast<std::uint8_t>(1 + out.echoCascades);
                out.echoedAreaOfEffectIncPct = gen1EchoedAreaOfEffectIncPct;
                out.isSealedSkill = gen1IsSealedSkill;
                out.maxSeals = static_cast<std::uint8_t>(std::clamp<std::int32_t>(gen1MaxSeals, 0, 16));
                out.repeatsPerBrokenSeal = static_cast<std::uint8_t>(std::clamp<std::int32_t>(gen1RepeatsPerBrokenSeal, 0, 16));
                out.sealGainIntervalPctOfCastTime = gen1SealGainIntervalPctOfCastTime;
                out.repeatUseDamageMorePct = gen1RepeatDmgMorePctSum;
                out.repeatUseDamageMult = ComputeMoreMultiplier(gen1RepeatDmgMorePcts).pobRounded;
                out.baseCastTimeSec = def->castTime;
            }

            const bool isArea = def->skillTypes.contains("Area") || extraSkillTypes.contains("Area");
            const bool isProj = def->skillTypes.contains("Projectile") || extraSkillTypes.contains("Projectile") ||
                lv->GetStat("base_is_projectile", 0.0) > 0.0;
            const double areaDmgFactor = isArea ? moreAreaDmgMult : 1.0;
            const double projDmgFactor = isProj ? moreProjDmgMult : 1.0;
            // 모래돌풍의 입력은 파워지만 비용·원반의 무기 피해는 공격이다.
            if (snap.rage < snap.rageParameters.maximum)
                out.supportDamage.attackSpeedIncPct += out.supportDamage.attackSpeedBelowMaxRagePct;
            const bool sandblast = l1.gemGeneration == 1 && def->id == "gem.Sandblast";
            // The input is a power, but weapon hits still use attack scaling.
            const bool weaponPower = def->kind == GemKind::Power && l1.gemGeneration == 1 &&
                (def->skillTypes.contains("Attack") || PowerKindOf(def->id) == PowerKind::Crush);
            const bool isAttack = IsAttackGemKind(def->kind) || sandblast || weaponPower;
            const bool selfMelee = l1.gemGeneration == 1 && p.choiceRules && isAttack && def->skillTypes.contains("Melee");
            const bool slam = selfMelee && def->skillTypes.contains("Slam");
            const bool canBoost = slam || (selfMelee && def->skillTypes.contains("Strike"));
            const bool dealNoDamage = l1.gemGeneration != 0 && lv->GetStat(kBaseDealNoDamageStat, 0.0) > 0.0;
            const bool isSpell = def->kind == GemKind::Spell;
            const bool hasSpellType = def->skillTypes.contains("Spell") || extraSkillTypes.contains("Spell") ||
                (command && command->skillTypes.contains("Spell"));
            const bool hasChannelType = def->skillTypes.contains("Channel") || extraSkillTypes.contains("Channel");
            const bool isChannelling = def->kind == GemKind::AttackChannel ||
                hasChannelType || def->skillTypes.contains("Channelling") || extraSkillTypes.contains("Channelling");
            const bool isFireSpell = isSpell && def->skillTypes.contains("Fire");
            const bool archmageApplied = l1.gemGeneration != 0 && snap.archmageActive && hasSpellType && !hasChannelType;
            out.archmageApplied = archmageApplied;
            const bool isLightningSkill = def->skillTypes.contains("Lightning") || extraSkillTypes.contains("Lightning");
            const bool isColdSkill = def->skillTypes.contains("Cold") || extraSkillTypes.contains("Cold");
            const bool isElementalSkill = isLightningSkill || isColdSkill || def->skillTypes.contains("Fire") ||
                extraSkillTypes.contains("Fire");
            const double elementalSkillSpeed = (isElementalSkill ? p.elementalSkillSpeedIncPct : 0.0) +
                (isLightningSkill ? p.lightningSkillSpeedIncPct : 0.0);
            const double areaIncPct = isArea ? (p.incAreaDamagePct + gear.incAreaDamagePct +
                (isAttack ? p.attackAreaDamageIncPct : p.spellAreaDamageIncPct)) : 0.0;
            const double projIncPct = isProj ? gear.incProjectileDamagePct + p.projectileDamageIncPct : 0.0;
            const double channelInc = isChannelling ? p.channellingDamageIncPct : 0.0;
            const auto& mainHand = l1.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
            const auto& offHand = l1.equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)];
            const bool danceWithDeath = l2.mainHandOneHandedMartial && !l2.offHandOccupied;
            const bool holdingShield = offHand.occupied && !offHand.isWeapon;
            const bool meleeWeapon = mainHand.isWeapon &&
                l1.mainWeaponTag != "Bow" && l1.mainWeaponTag != "Crossbow" && l1.mainWeaponTag != "Staff";
            const bool lowLife = !snap.chaosInoculation && l2.lowLife;
            // Both the channel and Magma Spray are NonWeaponAttack. Keep the
            // reservation separate from its triggered attack for cost purposes.
            const bool shieldAttack = l1.gemGeneration == 1 && CrushSkills::IsShield(CrushSkills::Identify(def->id));
            const auto weaponPassives = isAttack && !shieldAttack ? MainHandWeaponPassives(l1, p) : PassiveWeaponStats{};
            const double moreSkillSpeed = danceWithDeath ? 1.0 + p.moreOneHandEmptyOffHandSpeedPct / 100.0 : 1.0;
            const double channelSpeedInc = isChannelling ? p.channellingSpeedIncPct : 0.0;

            if (l1.gemGeneration != 0) {
                // PoB Modules/CalcOffence.lua: floor(SupportManaMultiplier, 4)
                // PoB Modules/Common.lua:660-667: floor(val * 10^dec + 0.0001) / 10^dec
                manaMult = PobFloorSupportManaMultiplier(manaMult);
            }
            const double archmageManaCostNoMult = archmageApplied ? snap.archmageAdditionalManaCostNoMult : 0.0;
            // PoE2 Cyclone swings slower with two weapons, and only other speed modifiers change its cost.
            const double pairedSpeed = 1.0 + lv->GetStat("active_skill_attack_speed_+%_final_while_dual_wielding") / 100.0;
            // PoE2 has no Cyclone for a lone one-handed weapon. Here it spins as slowly as a pair, and each hit makes up for the lost swings.
            const bool loneOneHandedSpin = def->kind == GemKind::AttackChannel && !gear.isDualWielding && !mainHand.isTwoHanded;
            const double loneWeaponHitMult = loneOneHandedSpin ? 1.0 / pairedSpeed : 1.0;
            const double skillSpeedBase = (1.0 + lv->attackSpeedMultiplier / 100.0) *
                (gear.isDualWielding || loneOneHandedSpin ? pairedSpeed : 1.0);
            out.bothWeaponsHit = gear.isDualWielding &&
                lv->GetStat("display_skill_hits_with_both_weapons_when_dual_wielding") > 0.0;
            if (lv->manaCostPerMinute) out.channelBaseSpeed = skillSpeedBase;
            const double baseManaCost = (out.CostPerSecond() ? action->manaCostPerMinute : action->manaCost) * manaMult + archmageManaCostNoMult;
            if (p.poe2 || l1.gemGeneration != 0) {
                const bool spellCost = isSpell || hasSpellType;
                // Apply integer cost modifiers in the source unit. A flat per-second adjustment
                // must use the same unit before life splitting and conversion back to seconds.
                const double seconds = out.CostPerSecond() ? 60.0 : 1.0;
                const auto costs = ComputePoe2SkillCosts(baseManaCost, snap.flatManaCostDelta * seconds, p,
                    isAttack, spellCost, snap.bloodMagic, snap.phylacteryWithoutEnergyShield,
                    IsMarkPower(PowerKindOf(gemInst.gemId)), isChannelling, out.supportDamage.finalCostFactor);
                if (action->manaPercentPerMinute > 0.0) {
                    const auto rate = ComputePoe2SkillCosts(action->manaPercentPerMinute * manaMult, 0.0, p,
                        isAttack, spellCost, snap.bloodMagic, snap.phylacteryWithoutEnergyShield, false, isChannelling,
                        out.supportDamage.finalCostFactor);
                    out.manaPercentPerMinute = rate.mana;
                    out.lifePercentPerMinute = rate.life;
                }
                out.poeManaCost = costs.mana / seconds;
                out.poeLifeCost = costs.life / seconds;
            } else {
                const double totalCostEffPct = p.costEfficiencyPct +
                    (isAttack ? p.attackCostEfficiencyPct : isSpell ? p.spellCostEfficiencyPct : 0.0);
                const double reducedCostFactor = std::clamp(1.0 - p.reducedManaCostPct / 100.0, 0.0, 10.0);
                const double costEffDiv = std::max(0.1, 1.0 + totalCostEffPct / 100.0);
                out.poeManaCost = lv->manaCost > 0.0
                    ? std::max(0.0, baseManaCost * reducedCostFactor / costEffDiv + snap.flatManaCostDelta) : 0.0;
            }
            const double eoElemMoreMult = (p.elementalOverload && l2.elementalOverloadActive) ? 1.40 : 1.0;
            const bool usePoe2Damage = p.poe2 || l1.gemGeneration != 0;
            DamageTypeValues typeIncreasedPct{};
            DamageTypeValues typeMoreMultipliers{};
            auto extraDamage = p.extraDamage;
            if (archmageApplied && snap.archmageGainAsLightningPct > 0.0) {
                const auto lightningIdx = static_cast<std::size_t>(DamageType::Lightning);
                for (std::size_t from = 0; from < extraDamage.gain.size(); ++from) {
                    extraDamage.gain[from][lightningIdx] += snap.archmageGainAsLightningPct;
                }
            }
            const auto storePoe2Base = [&](DamageType type, double minimum, double maximum, double increasedPct, double more,
                double physicalGainPct) {
                const auto i = static_cast<std::size_t>(type);
                out.baseHitDamage.byType[i] = { minimum, maximum };
                typeIncreasedPct[i] = increasedPct;
                typeMoreMultipliers[i] = more;
                extraDamage.gain[static_cast<std::size_t>(DamageType::Physical)][i] += physicalGainPct;
            };

            if (isAttack || shieldAttack) {
                const bool isMelee = shieldAttack || def->kind == GemKind::AttackChannel || def->kind == GemKind::AttackMelee ||
                    def->skillTypes.contains("Melee");
                incAreaPct += gear.incAttackAreaOfEffectPct + p.attackAreaIncPct;
                if (slam) incAreaPct += p.weaponNodes.slamAreaPct;
                if (sandblast) incAreaPct += p.sandDiskAreaIncPct;
                if (isMelee && !shieldAttack && WeaponPassiveKind(l1.mainWeaponTag) == PassiveWeapon::Sword)
                    incAreaPct += p.swordAreaIncPct;
                // 검수 m1: 4~5단계 무기 로컬 + 글로벌/오라 추가 5속성 공격 피해 통합 + 물리→원소 추가(Hatred/HeraldOfAsh/Headhunter)
                const bool useWeapon = !shieldAttack && gear.hasWeaponStats && features.equipmentStats;
                const auto shield = shieldAttack ? CrushSkills::Skill::Read(*def, out.level) : std::nullopt;
                const auto shieldBase = shield && shield->kind == CrushSkills::Kind::ResonatingShield ?
                    shield->shield.Damage(snap.localShieldArmour, snap.localShieldEvasion) : DamageRange{};
                const double basePhysMin = shieldAttack ? shieldBase.min : useWeapon ? gear.weaponPhysMin : l1.baseWeaponPhysicalMin;
                const double basePhysMax = shieldAttack ? shieldBase.max : useWeapon ? gear.weaponPhysMax : l1.baseWeaponPhysicalMax;
                const double baseCrit = shield ? shield->shield.crit : useWeapon ? gear.weaponCritChancePct : l1.baseWeaponCritChancePct;
                const double localSpdMult = useWeapon ? gear.weaponLocalSpeedMult : 1.0;
                const double localCritDamageBonus = useWeapon ? gear.weaponCritDamageBonusPct : 0.0;
                const auto weaponDamage = [useWeapon, lv](double local) {
                    return useWeapon ? local * lv->baseMultiplier : 0.0;
                };

                const double rawPhysMin = basePhysMin * lv->baseMultiplier +
                    (gear.addedAttackPhysMin + p.addedAttackPhysicalMin) * lv->damageEffectiveness;
                const double rawPhysMax = basePhysMax * lv->baseMultiplier +
                    (gear.addedAttackPhysMax + p.addedAttackPhysicalMax) * lv->damageEffectiveness;

                const double lowLifeDmgPenalty = (!snap.chaosInoculation && l2.lowLife) ? gear.reducedDamageOnLowLifePct : 0.0;
                const double commonAtkInc = p.incGlobalDamagePct + gear.incGenericDamagePct - lowLifeDmgPenalty +
                    (isMelee ? (p.incMeleeDamagePct + gear.incMeleeDamagePct) : 0.0) +
                    p.incAttackDamagePct + areaIncPct + projIncPct + channelInc + weaponPassives.damageIncPct +
                    (holdingShield ? p.shieldAttackDamageIncPct : 0.0) +
                    (gear.isDualWielding ? p.dualWieldAttackDamageIncPct : 0.0) +
                    (lowLife ? p.lowLifeAttackDamageIncPct : 0.0) +
                    (l2.fullLife ? p.fullLifeAttackDamageIncPct : 0.0) +
                    (l2.moving ? p.movingAttackDamageIncPct : 0.0);
                const double commonElemAtkInc = commonAtkInc + p.incElementalDamagePct + gear.incElementalDamagePct +
                    p.incElementalAttackDamagePct + gear.incElementalAttackDamagePct;
                out.swordPhysicalMult = morePhysMult;
                out.swordHitMult = moreHitDmgMult * areaDmgFactor;
                out.swordSpeedMult = moreAtkSpeedMult;
                const double atkCommonMore = areaDmgFactor * projDmgFactor * moreHitDmgMult * moreAllDmgMult *
                    snap.AttackDamageFactor() * loneWeaponHitMult;

                // 검수 M1: PoE1 Gain-as-Extra 규칙 — 물리에서 추가 획득된 원소 피해는 물리 %inc·%more와 원소 %inc·%more를 모두 상속
                const double physOnlyInc = p.incPhysicalDamagePct + gear.incPhysicalDamagePct +
                    aura.incPhysicalDamagePct + p.incPhysicalAttackDamagePct + weaponPassives.physicalDamageIncPct +
                    (isMelee ? (p.incMeleePhysicalDamagePct + gear.incMeleePhysicalDamagePct) : 0.0);

                auto computeAtkDirectAndGained = [&](DamageType dt, double directMin, double directMax,
                                                     double gainedPctOfPhys, double elemTotalInc, double elemMore) {
                    const double directIncMult = std::max(0.0, 1.0 + elemTotalInc / 100.0);
                    const double directFactor = directIncMult * elemMore * atkCommonMore;
                    if (usePoe2Damage) {
                        storePoe2Base(dt, directMin, directMax, elemTotalInc, elemMore * atkCommonMore, gainedPctOfPhys);
                        return;
                    }
                    double outMin = directMin * directFactor;
                    double outMax = directMax * directFactor;
                    if (gainedPctOfPhys > 0.0 && (rawPhysMin > 0.0 || rawPhysMax > 0.0)) {
                        const double gainedIncMult = std::max(0.0, 1.0 + (elemTotalInc + physOnlyInc) / 100.0);
                        const double gainedFactor = gainedIncMult * morePhysMult * elemMore * atkCommonMore * (gainedPctOfPhys / 100.0);
                        outMin += rawPhysMin * gainedFactor;
                        outMax += rawPhysMax * gainedFactor;
                    }
                    if (outMin > 0.0 || outMax > 0.0) {
                        out.baseHitDamage.byType[static_cast<std::size_t>(dt)] = DamageRange{ outMin, outMax };
                    }
                };

                computeAtkDirectAndGained(DamageType::Physical, rawPhysMin, rawPhysMax, 0.0,
                    commonAtkInc + physOnlyInc, morePhysMult);

                computeAtkDirectAndGained(DamageType::Fire,
                    weaponDamage(gear.weaponFireMin) +
                        (gear.addedAttackFireMin + aura.addedAttackFireMin + p.addedAttackFireMin) * lv->damageEffectiveness,
                    weaponDamage(gear.weaponFireMax) +
                        (gear.addedAttackFireMax + aura.addedAttackFireMax + p.addedAttackFireMax) * lv->damageEffectiveness,
                    aura.physAddedAsFirePct,
                    commonElemAtkInc + p.incFireDamagePct + gear.incFireDamagePct, eoElemMoreMult);

                computeAtkDirectAndGained(DamageType::Cold,
                    weaponDamage(gear.weaponColdMin) +
                        (gear.addedAttackColdMin + aura.addedAttackColdMin + p.addedAttackColdMin) * lv->damageEffectiveness,
                    weaponDamage(gear.weaponColdMax) +
                        (gear.addedAttackColdMax + aura.addedAttackColdMax + p.addedAttackColdMax) * lv->damageEffectiveness,
                    aura.physAddedAsColdPct,
                    commonElemAtkInc + p.incColdDamagePct + gear.incColdDamagePct + p.attackColdDamageIncPct, eoElemMoreMult);

                computeAtkDirectAndGained(DamageType::Lightning,
                    weaponDamage(gear.weaponLightningMin) +
                        (gear.addedAttackLightningMin + aura.addedAttackLightMin + p.addedAttackLightningMin) * lv->damageEffectiveness,
                    weaponDamage(gear.weaponLightningMax) +
                        (gear.addedAttackLightningMax + aura.addedAttackLightMax + p.addedAttackLightningMax) * lv->damageEffectiveness,
                    aura.physAddedAsLightPct,
                    commonElemAtkInc + p.incLightningDamagePct + gear.incLightningDamagePct, eoElemMoreMult);

                computeAtkDirectAndGained(DamageType::Chaos,
                    weaponDamage(gear.weaponChaosMin) + gear.addedAttackChaosMin * lv->damageEffectiveness,
                    weaponDamage(gear.weaponChaosMax) + gear.addedAttackChaosMax * lv->damageEffectiveness,
                    0.0, commonAtkInc + p.incChaosDamagePct + gear.incChaosDamagePct, 1.0);

                // 결정 50, 98, 검수 m1/M3: 무기 로컬 공속 + PoE1 쌍수 보너스(+10% 증폭 공속) 정확히 1회 적용
                // PoE1 쌍수 고유 보너스(공격 속도 ×1.10), 결정 370.
                const double dualWieldMoreSpd = gear.isDualWielding && features.poe1DualWieldBonus ? 1.10 : 1.0;
                const double incSpeed = std::max(0.1,
                    1.0 + (l1.incAttackSpeedPct + p.incAttackSpeedPct + (isMelee ? p.incMeleeAttackSpeedPct : 0.0) +
                           gear.incAttackSpeedPct + aura.incAttackSpeedPct + clampedFrenzy * kFrenzySpeedAndMore +
                           channelSpeedInc + elementalSkillSpeed + weaponPassives.speedIncPct + out.supportDamage.attackSpeedIncPct +
                           (gear.isDualWielding ? p.dualWieldAttackSpeedIncPct : 0.0)) / 100.0);
                out.attackSpeedMult = std::max(0.1, skillSpeedBase * localSpdMult * dualWieldMoreSpd * incSpeed *
                    moreAtkSpeedMult * moreSkillSpeed);
                incCritPct += p.incAttackCritChancePct + (isMelee ? p.incMeleeCritChancePct : 0.0) + weaponPassives.critChanceIncPct;
                // Resolute Technique: PoE 3.30 원작 규칙(공격·주문 모두 치명타 불가)
                out.baseCritChancePct = snap.resoluteTechnique ? 0.0 : (baseCrit + addBaseCritPct + p.baseAttackCritPct);
                out.critMultiplierPct = p.elementalOverload
                    ? 100.0
                    : std::max(100.0, baseCritMultiplier + p.globalCritMultiplierPct + localCritDamageBonus +
                                      (isMelee ? (p.meleeCritMultiplierPct + gear.meleeCritMultiplierPct +
                                          (snap.twoHandMelee ? p.equipment.twoHandCritBonusPct : 0.0)) : 0.0) +
                                      gear.globalCritMultiplierPct + aura.globalCritMultiplierPct);
            } else if (def->kind == GemKind::Spell) {
                incAreaPct += p.spellAreaIncPct;
                const double lowLifeDmgPenalty = (!snap.chaosInoculation && l2.lowLife) ? gear.reducedDamageOnLowLifePct : 0.0;
                const double commonSpellInc = p.incGlobalDamagePct + gear.incGenericDamagePct - lowLifeDmgPenalty +
                    p.incSpellDamagePct + gear.incSpellDamagePct + areaIncPct + projIncPct + channelInc +
                    (isTriggered ? p.triggeredSpellDamageIncPct : 0.0) +
                    (meleeWeapon ? p.meleeWeaponSpellDamageIncPct : 0.0) +
                    (out.poeLifeCost > 0.0 ? p.lifeCostSpellDamageIncPct : 0.0);
                const double spellScale = moreSpellDmgMult * areaDmgFactor * projDmgFactor * moreHitDmgMult * moreAllDmgMult;

                const double baseSpellPhysMin = lv->GetStat("spell_minimum_base_physical_damage", 0.0);
                const double baseSpellPhysMax = lv->GetStat("spell_maximum_base_physical_damage", 0.0);
                const double spellPhysOnlyInc = p.incPhysicalSpellDamagePct + p.incPhysicalDamagePct +
                    gear.incPhysicalDamagePct + aura.incPhysicalDamagePct;

                auto applySpellType = [&](DamageType dt, double directMin, double directMax,
                                          double gainedPctOfPhys, double typeMore, double typeInc) {
                    const double directIncMult = std::max(0.0, 1.0 + (commonSpellInc + typeInc) / 100.0);
                    if (usePoe2Damage) {
                        storePoe2Base(dt, directMin, directMax, commonSpellInc + typeInc, spellScale * typeMore, gainedPctOfPhys);
                        return;
                    }
                    double outMin = directMin * spellScale * typeMore * directIncMult;
                    double outMax = directMax * spellScale * typeMore * directIncMult;
                    if (gainedPctOfPhys > 0.0 && (baseSpellPhysMin > 0.0 || baseSpellPhysMax > 0.0)) {
                        const double gainedIncMult = std::max(0.0, 1.0 + (commonSpellInc + typeInc + spellPhysOnlyInc) / 100.0);
                        const double gainedFactor = spellScale * morePhysMult * typeMore * gainedIncMult * (gainedPctOfPhys / 100.0);
                        outMin += baseSpellPhysMin * gainedFactor;
                        outMax += baseSpellPhysMax * gainedFactor;
                    }
                    if (outMin > 0.0 || outMax > 0.0) {
                        out.baseHitDamage.byType[static_cast<std::size_t>(dt)] = DamageRange{ outMin, outMax };
                    }
                };
                applySpellType(DamageType::Physical, baseSpellPhysMin, baseSpellPhysMax, 0.0,
                    morePhysMult, spellPhysOnlyInc);
                applySpellType(DamageType::Fire,
                    lv->GetStat("spell_minimum_base_fire_damage", 0.0) +
                        (gear.addedSpellFireMin + aura.addedSpellFireMin) * lv->damageEffectiveness,
                    lv->GetStat("spell_maximum_base_fire_damage", 0.0) +
                        (gear.addedSpellFireMax + aura.addedSpellFireMax) * lv->damageEffectiveness,
                    aura.physAddedAsFirePct,
                    eoElemMoreMult, p.incElementalDamagePct + gear.incElementalDamagePct + p.incFireDamagePct + gear.incFireDamagePct);
                applySpellType(DamageType::Cold,
                    lv->GetStat("spell_minimum_base_cold_damage", 0.0) +
                        (gear.addedSpellColdMin + aura.addedSpellColdMin) * lv->damageEffectiveness,
                    lv->GetStat("spell_maximum_base_cold_damage", 0.0) +
                        (gear.addedSpellColdMax + aura.addedSpellColdMax) * lv->damageEffectiveness,
                    aura.physAddedAsColdPct,
                    eoElemMoreMult, p.incElementalDamagePct + gear.incElementalDamagePct + p.incColdDamagePct + gear.incColdDamagePct);
                applySpellType(DamageType::Lightning,
                    lv->GetStat("spell_minimum_base_lightning_damage", 0.0) + gear.addedSpellLightningMin * lv->damageEffectiveness,
                    lv->GetStat("spell_maximum_base_lightning_damage", 0.0) + gear.addedSpellLightningMax * lv->damageEffectiveness,
                    aura.physAddedAsLightPct,
                    eoElemMoreMult * aura.moreSpellLightMult,
                    p.incElementalDamagePct + gear.incElementalDamagePct + p.incLightningDamagePct + gear.incLightningDamagePct);
                applySpellType(DamageType::Chaos,
                    lv->GetStat("spell_minimum_base_chaos_damage", 0.0) + gear.addedSpellChaosMin * lv->damageEffectiveness,
                    lv->GetStat("spell_maximum_base_chaos_damage", 0.0) + gear.addedSpellChaosMax * lv->damageEffectiveness,
                    0.0, 1.0, p.incChaosDamagePct + gear.incChaosDamagePct);

                if (l1.gemGeneration != 0) {
                    const double totalCastSpeedIncPct =
                        p.incCastSpeedPct + gear.incCastSpeedPct + aura.incCastSpeedPct +
                        gen1SupportCastSpeedIncPct + clampedFrenzy * kFrenzySpeedAndMore +
                        channelSpeedInc + elementalSkillSpeed +
                        (isColdSkill ? p.coldCastSpeedIncPct : 0.0) +
                        (l2.fullLife ? p.fullLifeCastSpeedIncPct : 0.0) +
                        (lowLife ? p.lowLifeCastSpeedIncPct : 0.0);
                    std::vector<double> allCastSpeedMorePcts = gen1CastSpeedMorePcts;
                    allCastSpeedMorePcts.insert(
                        allCastSpeedMorePcts.end(), gen1SkillSpeedMorePcts.begin(), gen1SkillSpeedMorePcts.end());
                    if (danceWithDeath && p.moreOneHandEmptyOffHandSpeedPct != 0.0) {
                        allCastSpeedMorePcts.push_back(p.moreOneHandEmptyOffHandSpeedPct);
                    }
                    const auto speedPair = ComputeSpeedMod(totalCastSpeedIncPct, allCastSpeedMorePcts);
                    out.castSpeedMult = speedPair.pobRounded;
                    out.exactCastSpeedMult = speedPair.exact;
                    out.castTimeSec = def->castTime > 0.0 ? (def->castTime / out.castSpeedMult) : 0.0;
                    out.exactCastTimeSec = def->castTime > 0.0 ? (def->castTime / out.exactCastSpeedMult) : 0.0;
                    if (out.isSealedSkill) {
                        // PoB CalcOffence.lua:1142 SealCooldown = grantedEffect.castTime(기본 시전 시간) × SealGainFrequency BASE / 100.
                        // 시전 속도는 봉인 간격에 들어가지 않는다(SealGainFrequency의 INC·MORE는 지금 보조 14종에 없음).
                        out.sealGainIntervalSec = out.baseCastTimeSec * out.sealGainIntervalPctOfCastTime / 100.0;
                        out.timeToMaxSealsSec = out.sealGainIntervalSec * static_cast<double>(out.maxSeals);
                    }
                } else {
                    out.castSpeedMult = std::max(0.1,
                        (1.0 + (p.incCastSpeedPct + gear.incCastSpeedPct + aura.incCastSpeedPct +
                                clampedFrenzy * kFrenzySpeedAndMore + channelSpeedInc + elementalSkillSpeed +
                                (isColdSkill ? p.coldCastSpeedIncPct : 0.0) +
                                (l2.fullLife ? p.fullLifeCastSpeedIncPct : 0.0) +
                                (lowLife ? p.lowLifeCastSpeedIncPct : 0.0)) / 100.0) * moreCastSpeedMult * moreSkillSpeed);
                }
                incCritPct += p.incSpellCritChancePct + gear.incSpellCritChancePct;
                out.baseCritChancePct = snap.resoluteTechnique ? 0.0 : (p.weaponNodes.SpellBaseCrit(lv->critChance) + addBaseCritPct);
                const bool isElemSpell = def->skillTypes.contains("Fire") || def->skillTypes.contains("Cold") || def->skillTypes.contains("Lightning");
                out.critMultiplierPct = p.elementalOverload
                    ? 100.0
                    : std::max(100.0, baseCritMultiplier + p.globalCritMultiplierPct +
                                      p.spellCritMultiplierPct + gear.globalCritMultiplierPct +
                                      gear.spellCritMultiPct + (isElemSpell ? gear.elementalCritMultiPct : 0.0) +
                                      aura.globalCritMultiplierPct);
            } else if (def->kind == GemKind::Guard) {
                // 5단계(결정 163, 검수 M3): Molten Shell 가드 버프 — 자체 고정 방어도에도 방어도 %inc·Determination MORE 적용
                out.moltenShellFlatArmour = lv->GetStat("base_physical_damage_reduction_rating", 115.0);
                out.moltenShellAbsorbPct = lv->GetStat("molten_shell_damage_absorbed_%", 75.0);
                const double pctOfArmour = lv->GetStat("molten_shell_damage_absorb_limit_%_of_armour", 10.0);
                const double maxCap = lv->GetStat("molten_shell_max_damage_absorbed", 5000.0);
                const double armourForShell = std::max(0.0, snap.armour + (out.moltenShellFlatArmour - l2.moltenShellBonusArmour) * armourScaleMult);
                out.moltenShellAbsorbCapPoe = std::clamp(armourForShell * (pctOfArmour / 100.0), 1.0, maxCap);
                out.moltenShellDurationSec = std::max(0.5, lv->GetStat("base_skill_effect_duration", 3000.0) / 1000.0 *
                    (1.0 + p.skillDurationIncPct / 100.0));
                out.moltenShellReflectPct = lv->GetStat("molten_shell_%_of_absorbed_damage_dealt_as_reflected_fire", 100.0);
                out.critMultiplierPct = baseCritMultiplier + gear.globalCritMultiplierPct;
            } else {
                out.critMultiplierPct = baseCritMultiplier + gear.globalCritMultiplierPct;
            }

            if (isAttack || isSpell || shieldAttack) {
                const double critInc = p.globalCritBonusIncPct +
                    (isAttack || shieldAttack ? p.attackCritBonusIncPct + weaponPassives.critBonusIncPct : p.spellCritBonusIncPct);
                const double lifeFactor = l2.fullLife ? p.fullLifeCritBonusMult :
                    (!snap.chaosInoculation && l2.lowLife ? p.lowLifeCritBonusMult : 1.0);
                const double critBonusMore = (l1.gemGeneration != 0) ? out.critDamageBonusMoreMult : 1.0;
                if (l1.gemGeneration == 1 && !out.cannotCrit)
                    out.targetCritical = TargetCriticalBonus::From(p, out.critMultiplierPct - 100.0, critInc, lifeFactor * critBonusMore);
                out.critMultiplierPct = 100.0 + (out.critMultiplierPct - 100.0) *
                    std::max(0.0, 1.0 + critInc / 100.0) * lifeFactor * critBonusMore;
                if (usePoe2Damage) {
                    const bool maceHit = isAttack && !shieldAttack && l1.mainWeaponTag.ends_with("Mace");
                    const bool meleeHit = isAttack && (
                        def->kind == GemKind::AttackChannel || def->kind == GemKind::AttackMelee || sandblast ||
                            (weaponPower && def->skillTypes.contains("Melee")));
                    auto convert = [&](DamagePacket& damage, TargetAilmentHitDamage& conditions,
                                       WarcryGainBasis& basis, const DamageTypeValues& increases) {
                        ConvertPassiveHitDamage(damage, p, isFireSpell, extraDamage, increases,
                            typeMoreMultipliers, isAttack, &conditions, false, out.supportDamage, &basis);
                        conditions.isMace = maceHit;
                        conditions.isMelee = meleeHit;
                    };
                    if (canBoost && (!dealNoDamage || sandblast)) {
                        // Apply skill conversion first, then the avatar's remaining physical
                        // conversion, then gains and destination increases. Never scale a
                        // rounded final packet, as the ancestral bonus is additive.
                        auto increases = typeIncreasedPct;
                        for (auto& n : increases) n += p.weaponNodes.ancestralDamagePct;
                        auto variant = [&](bool avatar) {
                            auto packet = std::make_shared<ComputedSkillStats::AttackPacket>();
                            packet->damage = out.baseHitDamage;
                            if (avatar) ConvertCombust(packet->damage, 0.0, 0);
                            convert(packet->damage, packet->conditions, packet->gain, increases);
                            FilterDamagePacket(packet->damage, noElemental, noChaos);
                            FilterDamagePacket(packet->conditions.basis, noElemental, noChaos);
                            return packet;
                        };
                        if (p.weaponNodes.ancestralDamagePct != 0.0) out.ancestralHit = variant(false);
                        out.avatarHit = variant(true);
                    }
                    convert(out.baseHitDamage, out.targetAilmentHitDamage, out.warcryGain, typeIncreasedPct);
                }
            }

            // 모래돌풍의 1번 세트는 원반을 만들기만 한다. 2번은 무기 피해에 자기 배율을 적용한다.
            if (dealNoDamage && !sandblast) {
                out.baseHitDamage = {};
                out.targetAilmentHitDamage = {};
                out.warcryGain = {};
            }

            for (auto* damage : { &out.baseHitDamage, &out.targetAilmentHitDamage.basis }) {
                FilterDamagePacket(*damage, noElemental, noChaos);
            }

            out.dealNoElemental = noElemental;
            out.dealNoChaos = noChaos;
            out.dealNoDamage = dealNoDamage;
            out.critChanceIncPct = incCritPct;
            out.projectileProximity = p.Proximity();
            if (isProj) {
                projCount += static_cast<std::int32_t>(std::clamp(p.additionalProjectiles, 0.0, 15.0));
                out.projectilePierceChancePct = p.projectilePierceChancePct;
                out.additionalProjectileChancePct = p.additionalProjectileChancePct;
                out.additionalForkProjectileChancePct = p.additionalForkProjectileChancePct;
                out.projectileSpeedMult = std::max(0.01, 1.0 + (p.projectileSpeedIncPct + lv->GetStat("base_projectile_speed_+%") +
                    (isSpell ? p.spellProjectileSpeedIncPct : 0.0)) / 100.0);
                out.projectileAilmentChanceIncPct = p.projectileAilmentChanceIncPct;
                if (isSpell) {
                    out.additionalSpellProjectilesChancePct = p.additionalSpellProjectilesChancePct;
                    out.additionalSpellProjectilesChancePct[2] +=
                        lv->GetStat("spell_skills_fire_2_additional_projectiles_final_chance_%");
                }
            }
            if (def->skillTypes.contains("Lightning") || extraSkillTypes.contains("Lightning")) {
                out.additionalChainChancePct = p.additionalChainChancePct;
            }
            const bool knifeFan = def->id == "gem.WhirlingBlades" || def->id == "gem.EtherealKnives";
            out.projectileCount = static_cast<std::uint8_t>(std::clamp<std::int32_t>(projCount, 1, knifeFan ? 128 : 16));
            out.chainCount = static_cast<std::uint8_t>(std::clamp<std::int32_t>(chainCount, 0, 16));
            out.forkEnabled = forkEnabled;
            out.pierceCount = static_cast<std::uint8_t>(std::clamp<std::int32_t>(pierceCount, 0, 16));
            out.alwaysPierce = alwaysPierce;
            out.spellRepeatCount = static_cast<std::uint8_t>(std::clamp<std::int32_t>(repeatCount, 0, 4));
            out.igniteChancePct = lv->GetStat("base_chance_to_ignite_%", 0.0);
            out.arcRemainingChainMorePct = lv->GetStat("arc_damage_+%_final_for_each_remaining_chain", 0.0);

            if (l1.gemGeneration != 0) {
                if ((def->id == "gem.HeraldOfIce" || def->id == "gem.HeraldOfThunder" || def->id == "gem.HeraldOfAsh") &&
                    def->skillTypes.contains("Attack")) {
                    incAreaPct += p.heraldAreaIncPct;
                    if (!isAttack) incAreaPct += gear.incAttackAreaOfEffectPct + p.attackAreaIncPct;
                    // 폭발은 처치한 공격의 피해에서 따로 셈한다. 이 칸의 보조가 준 증가를 함께 넘긴다(HeraldIncreasePct).
                    out.supportDamage.linkedDamageIncPct = colours.red * equipment.damagePerRedPct;
                    out.supportDamage.linkedCritIncPct = colours.blue * equipment.critPerBluePct;
                }
                if (!isAttack && def->id == kWindDancerId) incAreaPct += gear.incAttackAreaOfEffectPct + p.attackAreaIncPct;
                if (p.choiceRules && PowerKindOf(def->id) == PowerKind::Banner) incAreaPct += p.allies.bannerAreaIncPct;
                const auto aoePair = ComputeAreaMod(incAreaPct, gen1AreaMorePcts);
                out.areaOfEffectMod = std::max(0.05, aoePair.pobRounded);
                out.exactAreaOfEffectMod = std::max(0.05, aoePair.exact);
                const auto areaWith = [&](double inc) {
                    return inc == 0.0 ? out.areaOfEffectMod :
                        std::max(0.05, ComputeAreaMod(incAreaPct + inc, gen1AreaMorePcts).pobRounded);
                };
                const double boostArea = canBoost ? p.weaponNodes.ancestralAreaPct + (slam ? 25.0 : 0.0) : 0.0;
                out.ancestralAreaOfEffectMod = areaWith(boostArea);
                out.aftershockAreaMod = areaWith(slam ? p.aftershockAreaIncPct : 0.0);
                out.ancestralAftershockAreaMod = slam && p.aftershockAreaIncPct != 0.0 ?
                    areaWith(boostArea + p.aftershockAreaIncPct) : out.ancestralAreaOfEffectMod;
                out.areaMult = std::sqrt(out.areaOfEffectMod);
                out.spellRepeatCount = static_cast<std::uint8_t>(
                    std::clamp<std::int32_t>(repeatCount + gen1EchoCascades, 0, 4));
                if (isProj) {
                    out.projectilePierceChancePct += gen1SupportPierceChancePct;
                }

                // 한기의 방어구(PoB: Spell·Damage 유형 버프, 폭발은 냉기 주문 피해)는 단계당 추가 냉기 피해를 피해원으로 계산해
                // 패시브·보조의 주문·냉기 피해 증가와 치명타가 폭발에 들어가게 한다(P4b-3 결정 306).
                // 주문 피해로 보는 근거는 statSet의 spell 플래그다(PoB baseFlags.spell → ModFlag.Spell).
                const bool stagedSpellBuffDamage = !isSpell && hasSpellType && !def->statSets.empty() &&
                    def->statSets.front().baseFlags.contains("spell") &&
                    lv->GetStat("arctic_armour_maximum_added_cold_damage_per_stack", 0.0) > 0.0;
                if (stagedSpellBuffDamage && !out.cannotCrit)
                    out.targetCritical = TargetCriticalBonus::From(p, out.critMultiplierPct - 100.0, 0.0);
                if ((isSpell || stagedSpellBuffDamage) && !def->statSets.empty()) {
                    const double lowLifeDmgPenalty = (!snap.chaosInoculation && l2.lowLife) ? gear.reducedDamageOnLowLifePct : 0.0;
                    const double spellAreaDmgIncAll = p.incAreaDamagePct + gear.incAreaDamagePct + p.spellAreaDamageIncPct;
                    const double spellProjDmgIncAll = gear.incProjectileDamagePct + p.projectileDamageIncPct;
                    const double spellPhysOnlyInc = p.incPhysicalSpellDamagePct + p.incPhysicalDamagePct +
                        gear.incPhysicalDamagePct + aura.incPhysicalDamagePct;
                    const double spellFireInc = p.incElementalDamagePct + gear.incElementalDamagePct + p.incFireDamagePct + gear.incFireDamagePct;
                    const double spellColdInc = p.incElementalDamagePct + gear.incElementalDamagePct + p.incColdDamagePct + gear.incColdDamagePct;
                    const double spellLightInc = p.incElementalDamagePct + gear.incElementalDamagePct + p.incLightningDamagePct + gear.incLightningDamagePct;
                    const double spellChaosInc = p.incChaosDamagePct + gear.incChaosDamagePct;
                    const std::int32_t passiveAddProj = static_cast<std::int32_t>(std::clamp(p.additionalProjectiles, 0.0, 15.0));
                    const std::int32_t supportPierceCount = gen1SupportFlatPierce +
                        static_cast<std::int32_t>(std::llround(gen1SupportPierceChancePct / 100.0));

                    out.infusion = ReadSkillInfusion(*def, out.level);

                    for (const auto& ss : def->statSets) {
                        const bool infused = IsInfusionStatSetCondition(ss.condition);
                        if (infused && (!out.infusion ||
                                ClassifyStatSetRole(ss.index, ss.condition) == DamageSourceRole::Secondary)) {
                            continue;
                        }
                        const auto effStats = ss.BuildEffectiveStats(out.level);
                        const auto* ssLv = ss.GetLevel(out.level);

                        SkillDamageSource src;
                        src.statSetIndex = ss.index;
                        src.role = ClassifyStatSetRole(ss.index, ss.condition);
                        src.label = ss.label;
                        src.condition = ss.condition;
                        // 스킬 기본 치명타(위의 out.baseCritChancePct)와 같은 규칙: Resolute Technique이면 0,
                        // 아니면 statSet 원천 치명타 + 추가 기본 치명타(패시브·보조).
                        src.baseCritChancePct = snap.resoluteTechnique ? 0.0
                            : p.weaponNodes.SpellBaseCrit((ssLv && ssLv->critChance.has_value()) ? *ssLv->critChance : lv->critChance) + addBaseCritPct;
                        src.baseCastTimeSec = out.baseCastTimeSec;
                        src.castTimeSec = out.castTimeSec;

                        src.isProjectile = HasMapStat(effStats, "base_is_projectile") || ss.baseFlags.contains("projectile");
                        src.numberOfProjectilesCannotBeModified =
                            GetMapStat(effStats, "number_of_projectiles_cannot_be_modified", 0.0) > 0.0;
                        if (src.isProjectile) {
                            const std::int32_t baseProj = HasMapStat(effStats, "base_number_of_projectiles")
                                ? static_cast<std::int32_t>(std::llround(GetMapStat(effStats, "base_number_of_projectiles", 1.0)))
                                : 1;
                            if (src.numberOfProjectilesCannotBeModified) {
                                src.projectileCount = static_cast<std::uint8_t>(std::clamp<std::int32_t>(baseProj, 1, 255));
                            } else {
                                src.projectileCount = static_cast<std::uint8_t>(
                                    std::clamp<std::int32_t>(baseProj + gen1SupportAddProj + passiveAddProj, 1, 255));
                            }
                        }

                        const std::int32_t baseChains = static_cast<std::int32_t>(
                            std::llround(GetMapStat(effStats, "number_of_chains", 0.0)));
                        src.chainCount = static_cast<std::uint8_t>(
                            std::clamp<std::int32_t>(baseChains + gen1SupportAddChains, 0, 255));

                        src.alwaysPierce = GetMapStat(effStats, "always_pierce", 0.0) > 0.0;
                        if (src.alwaysPierce) {
                            src.pierceCount = 100;
                        } else {
                            const std::int32_t basePierce = static_cast<std::int32_t>(
                                std::llround(GetMapStat(effStats, "projectile_base_number_of_targets_to_pierce", 0.0)));
                            src.pierceCount = static_cast<std::uint8_t>(
                                std::clamp<std::int32_t>(basePierce + supportPierceCount, 0, 100));
                        }

                        // 결정 289: 범위 피해 여부 = statSet baseFlags.area 또는 is_area_damage
                        // (PoB CalcActiveSkill.lua:584-585가 skillFlags.area면 그 statSet에 ModFlag.Area를 검).
                        src.isAreaDamage = ss.baseFlags.contains("area") || GetMapStat(effStats, "is_area_damage", 0.0) > 0.0;
                        src.baseRadiusPoe = GetMapStat(effStats, "active_skill_base_area_of_effect_radius", 0.0);
                        if (infused && src.baseRadiusPoe <= 0.0) {
                            // 구형 번개의 소멸 폭발과 점화 지대는 주 반경 대신 둘째·셋째 반경을 쓴다.
                            src.baseRadiusPoe = GetMapStat(effStats, "active_skill_base_secondary_area_of_effect_radius",
                                GetMapStat(effStats, "active_skill_base_tertiary_area_of_effect_radius", 0.0));
                        }
                        src.baseRadiusSkyrim = src.baseRadiusPoe * kPoe2ToSkyrimDistanceScale;
                        src.areaOfEffectMod = out.areaOfEffectMod;
                        src.exactAreaOfEffectMod = out.exactAreaOfEffectMod;
                        if (src.baseRadiusPoe > 0.0) {
                            src.radiusPoe = PobCalcRadius(src.baseRadiusPoe, src.areaOfEffectMod);
                            src.radiusSkyrim = src.radiusPoe * kPoe2ToSkyrimDistanceScale;
                            if (gen1EchoedAreaOfEffectIncPct != 0.0) {
                                const auto echoAoePair = ComputeAreaMod(incAreaPct + gen1EchoedAreaOfEffectIncPct, gen1AreaMorePcts);
                                src.echoedAreaOfEffectMod = std::max(0.05, echoAoePair.pobRounded);
                                src.echoedRadiusPoe = PobCalcRadius(src.baseRadiusPoe, src.echoedAreaOfEffectMod);
                                src.echoedRadiusSkyrim = src.echoedRadiusPoe * kPoe2ToSkyrimDistanceScale;
                            } else {
                                src.echoedAreaOfEffectMod = src.areaOfEffectMod;
                                src.echoedRadiusPoe = src.radiusPoe;
                                src.echoedRadiusSkyrim = src.radiusSkyrim;
                            }
                        }

                        src.maxRangePoe = GetMapStat(effStats, "projectile_maximum_range_override", 0.0);
                        src.maxRangeSkyrim = src.maxRangePoe * kPoe2ToSkyrimDistanceScale;
                        // PoB CalcOffence.lua:365-372 calcSkillDuration: 기본 지속 × calcLib.mod(Duration, PrimaryDuration ...)
                        // 주입으로 생기는 지대도 같은 보조를 받는다. 적중 간격과 상태 이상 지속시간은 별개다.
                        src.durationMs = static_cast<std::uint32_t>(std::max<std::int64_t>(
                            0, std::llround(GetMapStat(effStats, "base_skill_effect_duration", 0.0) *
                                std::max(0.0, 1.0 + p.skillDurationIncPct / 100.0) * out.supportDamage.durationMult)));
                        src.hitFrequencyMs = static_cast<std::uint32_t>(std::max<std::int64_t>(
                            0, std::llround(GetMapStat(effStats, "ball_lightning_base_hit_frequency_ms", 0.0))));

                        src.chillEffectMorePct = GetMapStat(effStats, "active_skill_chill_effect_+%_final", 0.0);
                        src.freezeBuildupMorePct = GetMapStat(effStats, "active_skill_hit_damage_freeze_multiplier_+%_final", 0.0);
                        src.shockChanceMorePct = GetMapStat(effStats, "active_skill_shock_chance_+%_final", 0.0);
                        src.shockEffectIncPct = GetMapStat(effStats, "shock_effect_+%", 0.0);

                        src.globalKnockback = GetMapStat(effStats, "global_knockback", 0.0) > 0.0;
                        src.knockbackMorePctAtMinDist = GetMapStat(effStats, "generic_knockback_+%_final_at_min_distance", 0.0);
                        src.knockbackMorePctAtMaxDist = GetMapStat(effStats, "generic_knockback_+%_final_at_max_distance", 0.0);
                        src.knockbackDistanceLimitPoe = GetMapStat(effStats, "generic_knockback_distance_limit", 0.0);
                        src.knockbackDistanceLimitSkyrim = src.knockbackDistanceLimitPoe * kPoe2ToSkyrimDistanceScale;

                        src.mortarMinDistancePoe = GetMapStat(effStats, "skill_mortar_minimum_projectile_distance", 0.0);
                        src.mortarMinDistanceSkyrim = src.mortarMinDistancePoe * kPoe2ToSkyrimDistanceScale;
                        src.mortarMaxDistancePoe = GetMapStat(effStats, "skill_mortar_maximum_projectile_distance", 0.0);
                        src.mortarMaxDistanceSkyrim = src.mortarMaxDistancePoe * kPoe2ToSkyrimDistanceScale;

                        src.neverFreezeOrChill = GetMapStat(effStats, "never_freeze_or_chill", 0.0) > 0.0;
                        src.neverFreeze = GetMapStat(effStats, "never_freeze", 0.0) > 0.0;
                        src.neverShock = GetMapStat(effStats, "never_shock", 0.0) > 0.0;
                        src.neverIgnite = GetMapStat(effStats, "never_ignite", 0.0) > 0.0;
                        src.randomProjectileDirection = GetMapStat(effStats, "random_projectile_direction", 0.0) > 0.0;
                        src.projectilesNova = GetMapStat(effStats, "projectiles_nova", 0.0) > 0.0;
                        src.leavesChilledGround = LeavesChilledGround(ss.condition);
                        src.igniteChanceMorePct = GetMapStat(effStats, "active_skill_ignite_chance_+%_final", 0.0);

                        std::vector<double> srcDmgMorePcts = gen1UnconditionalDmgMorePcts;
                        srcDmgMorePcts.insert(
                            srcDmgMorePcts.end(), gen1SpellHitDmgMorePcts.begin(), gen1SpellHitDmgMorePcts.end());
                        if (src.isAreaDamage) {
                            srcDmgMorePcts.insert(
                                srcDmgMorePcts.end(), gen1AreaDmgMorePcts.begin(), gen1AreaDmgMorePcts.end());
                        }
                        const auto srcMorePair = ComputeMoreMultiplier(srcDmgMorePcts);
                        src.damageMoreMult = srcMorePair.pobRounded;
                        src.exactDamageMoreMult = srcMorePair.exact;

                        const double srcCommonSpellInc = p.incGlobalDamagePct + gear.incGenericDamagePct - lowLifeDmgPenalty +
                            p.incSpellDamagePct + gear.incSpellDamagePct +
                            (src.isAreaDamage ? spellAreaDmgIncAll : 0.0) +
                            (src.isProjectile ? spellProjDmgIncAll : 0.0) + channelInc +
                            (isTriggered ? p.triggeredSpellDamageIncPct : 0.0) +
                            (meleeWeapon ? p.meleeWeaponSpellDamageIncPct : 0.0) +
                            (out.poeLifeCost > 0.0 ? p.lifeCostSpellDamageIncPct : 0.0);

                        src.baseDamage.byType[static_cast<std::size_t>(DamageType::Physical)] = {
                            GetMapStat(effStats, "spell_minimum_base_physical_damage", 0.0),
                            GetMapStat(effStats, "spell_maximum_base_physical_damage", 0.0)
                        };
                        src.baseDamage.byType[static_cast<std::size_t>(DamageType::Fire)] = {
                            GetMapStat(effStats, "spell_minimum_base_fire_damage", 0.0),
                            GetMapStat(effStats, "spell_maximum_base_fire_damage", 0.0)
                        };
                        src.baseDamage.byType[static_cast<std::size_t>(DamageType::Cold)] = {
                            GetMapStat(effStats, "spell_minimum_base_cold_damage", 0.0),
                            GetMapStat(effStats, "spell_maximum_base_cold_damage", 0.0)
                        };
                        src.baseDamage.byType[static_cast<std::size_t>(DamageType::Lightning)] = {
                            GetMapStat(effStats, "spell_minimum_base_lightning_damage", 0.0),
                            GetMapStat(effStats, "spell_maximum_base_lightning_damage", 0.0)
                        };
                        src.baseDamage.byType[static_cast<std::size_t>(DamageType::Chaos)] = {
                            GetMapStat(effStats, "spell_minimum_base_chaos_damage", 0.0),
                            GetMapStat(effStats, "spell_maximum_base_chaos_damage", 0.0)
                        };
                        if (stagedSpellBuffDamage && src.baseDamage.TotalAverage() <= 0.0) {
                            // 단계 1개분의 폭발 피해. 실제 폭발은 소모 전 단계 수를 곱한다(결정 306).
                            src.baseDamage.byType[static_cast<std::size_t>(DamageType::Cold)] = {
                                lv->GetStat("arctic_armour_minimum_added_cold_damage_per_stack", 0.0),
                                lv->GetStat("arctic_armour_maximum_added_cold_damage_per_stack", 0.0)
                            };
                        }

                        const auto buildSourceDamage = [&](double supportMoreMult, TargetAilmentHitDamage* targetOut) {
                            DamagePacket pkt = src.baseDamage;
                            pkt.byType[static_cast<std::size_t>(DamageType::Fire)].min +=
                                (gear.addedSpellFireMin + aura.addedSpellFireMin) * lv->damageEffectiveness;
                            pkt.byType[static_cast<std::size_t>(DamageType::Fire)].max +=
                                (gear.addedSpellFireMax + aura.addedSpellFireMax) * lv->damageEffectiveness;
                            pkt.byType[static_cast<std::size_t>(DamageType::Cold)].min +=
                                (gear.addedSpellColdMin + aura.addedSpellColdMin) * lv->damageEffectiveness;
                            pkt.byType[static_cast<std::size_t>(DamageType::Cold)].max +=
                                (gear.addedSpellColdMax + aura.addedSpellColdMax) * lv->damageEffectiveness;
                            pkt.byType[static_cast<std::size_t>(DamageType::Lightning)].min +=
                                gear.addedSpellLightningMin * lv->damageEffectiveness;
                            pkt.byType[static_cast<std::size_t>(DamageType::Lightning)].max +=
                                gear.addedSpellLightningMax * lv->damageEffectiveness;
                            pkt.byType[static_cast<std::size_t>(DamageType::Chaos)].min +=
                                gear.addedSpellChaosMin * lv->damageEffectiveness;
                            pkt.byType[static_cast<std::size_t>(DamageType::Chaos)].max +=
                                gear.addedSpellChaosMax * lv->damageEffectiveness;

                            const double commonMore = baseSpellNonSupportMore * moreAllDmgMult * supportMoreMult;
                            DamageTypeValues srcInc{};
                            DamageTypeValues srcMore{};
                            srcInc[static_cast<std::size_t>(DamageType::Physical)] = srcCommonSpellInc + spellPhysOnlyInc;
                            srcMore[static_cast<std::size_t>(DamageType::Physical)] = commonMore * morePhysMult;
                            srcInc[static_cast<std::size_t>(DamageType::Fire)] = srcCommonSpellInc + spellFireInc;
                            srcMore[static_cast<std::size_t>(DamageType::Fire)] = commonMore * eoElemMoreMult;
                            srcInc[static_cast<std::size_t>(DamageType::Cold)] = srcCommonSpellInc + spellColdInc;
                            srcMore[static_cast<std::size_t>(DamageType::Cold)] = commonMore * eoElemMoreMult;
                            srcInc[static_cast<std::size_t>(DamageType::Lightning)] = srcCommonSpellInc + spellLightInc;
                            srcMore[static_cast<std::size_t>(DamageType::Lightning)] = commonMore * eoElemMoreMult * aura.moreSpellLightMult;
                            srcInc[static_cast<std::size_t>(DamageType::Chaos)] = srcCommonSpellInc + spellChaosInc;
                            srcMore[static_cast<std::size_t>(DamageType::Chaos)] = commonMore;

                            ConvertPassiveHitDamage(pkt, p, isFireSpell, extraDamage, srcInc, srcMore, false, targetOut, src.isProjectile, out.supportDamage);
                            return pkt;
                        };

                        const bool srcDealNoDamage = GetMapStat(effStats, kBaseDealNoDamageStat, 0.0) > 0.0;
                        if (!srcDealNoDamage) {
                            src.hitDamage = buildSourceDamage(src.exactDamageMoreMult, &src.targetAilmentHitDamage);
                            src.targetAilmentHitDamage.againstChilledMorePct =
                                GetMapStat(effStats, "active_skill_damage_+%_final_vs_chilled_enemies");
                            src.pobRoundedHitDamage = buildSourceDamage(src.damageMoreMult, nullptr);
                            FilterDamagePacket(src.hitDamage, noElemental, noChaos);
                            FilterDamagePacket(src.pobRoundedHitDamage, noElemental, noChaos);
                            FilterDamagePacket(src.targetAilmentHitDamage.basis, noElemental, noChaos);
                            RoundDamagePacketPob(src.pobRoundedHitDamage);
                            if (out.isSealedSkill) {
                                src.repeatHitDamage = ScaleDamagePacketUniform(src.hitDamage, out.repeatUseDamageMult);
                            }
                        }

                        if (src.role == DamageSourceRole::Primary) out.ailmentBlast = ReadAilmentBlast(effStats, src);
                        (infused ? out.infusion->sources : out.damageSources).push_back(std::move(src));
                    }

                    if (const auto* primary = out.FindDamageSource(1)) {
                        out.baseHitDamage = primary->hitDamage;
                        out.targetAilmentHitDamage = primary->targetAilmentHitDamage;
                        out.projectileCount = primary->isProjectile
                            ? static_cast<std::uint8_t>(std::clamp<std::uint8_t>(primary->projectileCount, 1, 16))
                            : static_cast<std::uint8_t>(1);
                        out.chainCount = primary->chainCount;
                        out.alwaysPierce = primary->alwaysPierce;
                        out.pierceCount = primary->pierceCount;
                    }
                }
            } else {
                const double totalAreaFactor = std::max(0.05, (1.0 + incAreaPct / 100.0) * moreAreaMult);
                out.areaMult = std::sqrt(totalAreaFactor);
            }
            const double baseCd = (def->kind == GemKind::Guard) ? std::max(action->cooldown, 4.0) :
                std::max(action->cooldown, command ? action->GetStat("minion_cooldown_ms") / 1000.0 : 0.0);
            out.cooldownSec = std::max(baseCd, triggerMinCooldown) /
                std::max(0.1, 1.0 + (p.cooldownRecoveryIncPct + out.supportDamage.cooldownRecoveryIncPct +
                    lv->GetStat("base_cooldown_speed_+%")) / 100.0);
            return out;
        }
    }

    StatEngine::StatEngine()
        : snapshot_(std::make_shared<const StatSnapshot>())
    {
    }

    StatEngine::StatEngine(ContentFeatures features)
        : featuresOverride_(features), snapshot_(std::make_shared<const StatSnapshot>())
    {
    }

    double StatSnapshot::AccuracyDamageFactor(double distanceMetres) const noexcept
    {
        if (!(accuracyBeforeBuffs > 0.0) || !(accuracy > accuracyBeforeBuffs)) return 1.0;
        return PlayerHitChance(accuracy, enemyEvasion, distanceMetres) /
            PlayerHitChance(accuracyBeforeBuffs, enemyEvasion, distanceMetres);
    }

    void StatEngine::SetLayer1(const Layer1Input& input)
    {
        {
            std::scoped_lock lock(inputMutex_);
            layer1_ = std::make_shared<const Layer1Input>(input);
        }
        dirty_.store(true, std::memory_order_release);
    }

    void StatEngine::SetLayer2(const Layer2Input& input)
    {
        {
            std::scoped_lock lock(inputMutex_);
            layer2_ = input;
        }
        dirty_.store(true, std::memory_order_release);
    }

    void StatEngine::UpdateLayer2(const std::function<void(Layer2Input&)>& mutator)
    {
        if (!mutator) {
            return;
        }
        {
            std::scoped_lock lock(inputMutex_);
            mutator(layer2_);
        }
        dirty_.store(true, std::memory_order_release);
    }

    void StatEngine::SetPassiveConditions(const PassiveObservations& observations)
    {
        std::scoped_lock lock(inputMutex_);
        const auto& groups = layer1_->passives.conditional;
        using enum PassiveCondition;
        if (layer1_->passives.stolenSight &&
            (layer2_.passiveConditions.blindedEnemies > 0) != (observations.blindedEnemies > 0)) MarkDirty();
        if (layer2_.passiveConditions.Matches({ArcaneSurge}) != observations.Matches({ArcaneSurge}) ||
            layer2_.passiveConditions.Matches({Onslaught}) != observations.Matches({Onslaught})) MarkDirty();
        if (groups && std::ranges::any_of(groups->groups, [&](const auto& entry) {
            return layer2_.passiveConditions.PlayerStacks(entry.first) != observations.PlayerStacks(entry.first);
        })) MarkDirty();
        if (layer1_->passives.choiceRules && layer1_->passives.allies.UsesObservations() &&
            layer2_.passiveConditions.allies != observations.allies) MarkDirty();
        layer2_.passiveConditions = observations;
    }

    void StatEngine::SetTotemState(const TotemPresence& presence)
    {
        std::scoped_lock lock(inputMutex_);
        if (layer2_.totems == presence) return;
        layer2_.totems = presence;
        MarkDirty();
    }

    void StatEngine::SetCharges(const PerCharge<std::uint8_t>& counts)
    {
        std::scoped_lock lock(inputMutex_);
        if (layer2_.charges == counts) return;
        layer2_.charges = counts;
        MarkDirty();
    }

    void StatEngine::SetRage(std::uint16_t count)
    {
        std::scoped_lock lock(inputMutex_);
        if (layer2_.rage == count) return;
        layer2_.rage = count;
        MarkDirty();
    }

    void StatEngine::SetNearbyBlades(unsigned count)
    {
        std::scoped_lock lock(inputMutex_);
        if (layer2_.nearbyBlades == count) return;
        layer2_.nearbyBlades = count;
        MarkDirty();
    }

    void StatEngine::SetWindDancer(const WindDancerBonus& bonus)
    {
        std::scoped_lock lock(inputMutex_);
        if (layer2_.windDancer == bonus) return;
        layer2_.windDancer = bonus;
        MarkDirty();
    }

    void StatEngine::SetSkillBuffs(const SkillBuffs& buffs)
    {
        std::scoped_lock lock(inputMutex_);
        if (layer2_.skillBuffs == buffs) return;
        layer2_.skillBuffs = buffs;
        MarkDirty();
    }

    void StatEngine::SetPurpleFlames(std::uint8_t count, double extraChaosPct)
    {
        std::scoped_lock lock(inputMutex_);
        if (layer2_.flameStacks == count && layer2_.flameChaosPct == extraChaosPct) return;
        layer2_.flameStacks = count;
        layer2_.flameChaosPct = extraChaosPct;
        MarkDirty();
    }

    void StatEngine::MarkDirty() noexcept
    {
        dirty_.store(true, std::memory_order_release);
    }

    bool StatEngine::RebuildIfDirty(const DataPack& pack, const Config& config)
    {
        std::shared_ptr<const Layer1Input> l1;
        Layer2Input l2;
        {
            std::scoped_lock lock(inputMutex_);
            const bool hasEnergyShield = layer1_->phylacteryEnergyShield &&
                layer1_->phylacteryEnergyShield->Snapshot().current > 0.0;
            const bool dirty = dirty_.exchange(false, std::memory_order_acq_rel);
            if (!dirty && hasEnergyShield == layer2_.phylacteryHasEnergyShield) {
                return false;
            }
            layer2_.phylacteryHasEnergyShield = hasEnergyShield;
            l1 = layer1_;
            l2 = layer2_;
        }

        const auto ver = nextVersion_++;
        auto next = ComputeSnapshot(*l1, l2, pack, config, ver);
        {
            std::scoped_lock lock(snapshotMutex_);
            snapshot_ = std::move(next);
        }
        return true;
    }

    std::shared_ptr<const StatSnapshot> StatEngine::GetSnapshot() const
    {
        std::scoped_lock lock(snapshotMutex_);
        return snapshot_;
    }

    SpiritTogglePreview StatEngine::PreviewSpiritToggle(std::size_t slotIndex, std::uint16_t proposedMask,
        const DataPack& pack, const Config& config) const
    {
        Layer1Input layer;
        Layer2Input reservations;
        {
            std::scoped_lock lock(inputMutex_);
            layer = *layer1_;
            reservations.charmBonuses.emptyGen1CharmSlots = layer2_.charmBonuses.emptyGen1CharmSlots;
            // Keep preview's stable conditions, but include claims already made by active totems.
            reservations.totems = layer2_.totems;
        }
        if (slotIndex >= layer.slots.size() || !layer.slots[slotIndex].occupied) return {};
        const auto& gem = layer.slots[slotIndex].gem;
        const auto* def = pack.FindGem(gem.gemId, layer.gemGeneration);
        if (layer.enforceGemReadiness && !GemForms::AllowsExecution(layer.gemGeneration, gem.gemId)) return {};
        const auto* level = def ? def->GetLevel(gem.level) : nullptr;
        if (!level || !CanReserveSpirit(*def, layer.gemGeneration)) return {};

        if (reservations.totems.count && layer.passives.totems.Bond()) {
            // A gear or tree edit in the paused panel may already have reduced the roster.
            // A new aura cannot displace any totem still funded by the CURRENT loadout.
            const auto current = ComputeSnapshot(layer, reservations, pack, config, 0);
            reservations.totems.Reconcile(layer.passives.totems, current->totemReservedSpirit);
        }
        layer.activeAuraMask = proposedMask;
        const auto preview = ComputeSnapshot(layer, reservations, pack, config, 0);
        return { true, preview->slotStats[slotIndex].requirementMet,
            (preview->weaponBlockedAuraMask & static_cast<std::uint16_t>(1u << slotIndex)) != 0, preview->requestedSpirit,
            preview->maxSpirit, preview->reservedSpirit,
            layer.gemGeneration == 1 && GemForms::HoldsSkillGem(def->id) &&
                !ResolveHeldSkill(gem, pack, *preview, config.enforceGemRequirements, layer.enforceGemReadiness) };
    }

    std::shared_ptr<const StatSnapshot> StatEngine::PreviewSocket(std::size_t slotIndex, const GemInstance& support,
        const DataPack& pack, const Config& config) const
    {
        Layer1Input l1;
        Layer2Input l2;
        {
            std::scoped_lock lock(inputMutex_);
            l1 = *layer1_;
            l2 = layer2_;
        }
        if (slotIndex >= l1.slots.size() || !l1.slots[slotIndex].HasFreeSocket()) return nullptr;
        l1.slots[slotIndex].gem.socketedGems.push_back(support);
        return ComputeSnapshot(l1, l2, pack, config, 0);
    }

    std::shared_ptr<const StatSnapshot> StatEngine::ComputeSnapshot(
        const Layer1Input& l1,
        const Layer2Input& l2,
        const DataPack& pack,
        const Config& config,
        std::uint64_t nextVersion) const
    {
        auto result = std::make_shared<StatSnapshot>();
        auto& snap = *result;
        const auto& rules = ActiveRuleValues();
        snap.version = nextVersion;
        snap.gemGeneration = l1.gemGeneration;
        snap.exileLevel = std::clamp<std::uint32_t>(l1.exileLevel, 1, kMaxExileLevel);

        const auto& treePassives = l1.passives;
        if (l1.gemGeneration == 1 && treePassives.choiceRules) {
            snap.requiredAttributeSkillLevels = treePassives.requiredAttributeSkillLevels;
            snap.requiredAttributeSkillLevels.cold = static_cast<int>(treePassives.equipment.coldLevels);
            snap.requiredAttributeSkillLevels.chaos = static_cast<int>(treePassives.equipment.chaosLevels);
            snap.highestGemAttribute = treePassives.equipment.highestGemAttribute != 0.0;
            snap.allSkillQuality = static_cast<int>(treePassives.allSkillQuality);
            snap.grantedSkills = l1.grantedSkills;
        }
        const bool useGen1Gear = l1.gemGeneration != 0;
        const auto features = featuresOverride_.value_or(ContentFeaturesFor(l1.gemGeneration));
        const auto* cls = l1.treeClass ? &*l1.treeClass
            : l1.className.empty() ? nullptr : pack.FindClass(l1.className);
        const double baseStr = cls ? static_cast<double>(cls->baseStr) : 20.0;
        const double baseDex = cls ? static_cast<double>(cls->baseDex) : 20.0;
        const double baseInt = cls ? static_cast<double>(cls->baseInt) : 20.0;

        // 5단계(결정 164): 패시브 주얼 소켓 능력치는 10칸 장비 고정점 루프 진입 전에 먼저 합산한다.
        double jewelFlatStr = 0.0, jewelFlatDex = 0.0, jewelFlatInt = 0.0;
        for (const auto& jw : l1.socketedJewelStats) {
            jewelFlatStr += jw.flatStr;
            jewelFlatDex += jw.flatDex;
            jewelFlatInt += jw.flatInt;
        }

        // 4~5단계(결정 156, 162): 고정점(Fixed-Point) 능력치 요구치 수렴(최대 10회 반복).
        std::array<bool, kEquipSlotCount> gearActive{};
        std::array<bool, kEquipSlotCount> gearReqFailed{};

        auto computeAttrs = [&](const std::array<bool, kEquipSlotCount>& activeMask)
            -> std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>
        {
            double gStr = jewelFlatStr, gDex = jewelFlatDex, gInt = jewelFlatInt;
            double incStr = treePassives.incStrPct, incDex = treePassives.incDexPct, incInt = treePassives.incIntPct;
            for (std::size_t i = 0; i < kEquipSlotCount; ++i) {
                if (activeMask[i]) {
                    gStr += l1.equippedGear[i].stats.flatStr;
                    gDex += l1.equippedGear[i].stats.flatDex;
                    gInt += l1.equippedGear[i].stats.flatInt;
                    if (useGen1Gear) {
                        const auto& stats = l1.gen1GearPassives[i];
                        gStr += stats.flatStr;
                        gDex += stats.flatDex;
                        gInt += stats.flatInt;
                        incStr += stats.incStrPct;
                        incDex += stats.incDexPct;
                        incInt += stats.incIntPct;
                    }
                }
            }
            const double fStr = std::max(0.0, (baseStr + treePassives.flatStr + gStr) * std::max(0.0, 1.0 + incStr / 100.0));
            const double fDex = std::max(0.0, (baseDex + treePassives.flatDex + gDex) * std::max(0.0, 1.0 + incDex / 100.0));
            const double fInt = std::max(0.0, (baseInt + treePassives.flatInt + gInt) * std::max(0.0, 1.0 + incInt / 100.0));
            return {
                static_cast<std::uint32_t>(std::floor(fStr + 1e-6)),
                static_cast<std::uint32_t>(std::floor(fDex + 1e-6)),
                static_cast<std::uint32_t>(std::floor(fInt + 1e-6))
            };
        };

        for (std::size_t iter = 0; iter < kEquipSlotCount; ++iter) {
            const auto [curStr, curDex, curInt] = computeAttrs(gearActive);
            std::array<bool, kEquipSlotCount> nextActive{};
            std::array<bool, kEquipSlotCount> nextReqFailed{};
            for (std::size_t i = 0; i < kEquipSlotCount; ++i) {
                const auto& g = l1.equippedGear[i];
                if (!g.occupied) {
                    continue;
                }
                if (!g.isCrafted) {
                    // 추적 레코드가 없는 스카이림 장비는 양 세대에서 요구치 0(검수 C3).
                    nextActive[i] = true;
                    continue;
                }
                const bool meets = (snap.exileLevel >= g.reqLevel &&
                                    curStr >= g.reqStr &&
                                    curDex >= g.reqDex &&
                                    curInt >= g.reqInt);
                nextActive[i] = meets;
                nextReqFailed[i] = !meets;
            }
            gearReqFailed = nextReqFailed;
            if (nextActive == gearActive) {
                break;
            }
            gearActive = nextActive;
        }

        const auto [finalStr, finalDex, finalInt] = computeAttrs(gearActive);
        snap.str = finalStr;
        snap.dex = finalDex;
        snap.intel = finalInt;
        snap.gearSlotActive = gearActive;
        snap.gearSlotReqFailed = gearReqFailed;
        auto p = treePassives;
        if (useGen1Gear && p.choiceRules) {
            ApplyAllyObservations(p, l2.passiveConditions.allies);
            SupportColours counts;
            for (const auto& slot : l1.slots) {
                const auto colours = CountSupportColours(slot, pack);
                counts.red += colours.red;
                counts.green += colours.green;
                counts.blue += colours.blue;
            }
            p.storm.dominantSupportColour = static_cast<std::uint8_t>(counts.Dominant());
            const auto& e = p.equipment;
            if (counts.red >= 10) p.incLifePct += e.redLifePct;
            if (counts.green >= 10) p.incMovementSpeedPct += e.greenMovementPct;
            if (counts.blue >= 10) p.incManaPct += e.blueManaPct;
            const double all = std::min({counts.red, counts.green, counts.blue}) >= 5 ? e.balancedResistancePct : 0.0;
            p.maxFireResistBonus += all + (counts.red / 3) * e.fireResPerThree;
            p.maxColdResistBonus += all + (counts.blue / 3) * e.coldResPerThree;
            p.maxLightningResistBonus += all + (counts.green / 3) * e.lightningResPerThree;
            p.equipment.sharedMaxFireResist += all;
            p.flatSpirit += l2.charmBonuses.emptyGen1CharmSlots * e.spiritPerEmptyCharm;
        }
        // #19496 is the only BuriedBlade source in the comparison pack. Ignore stale
        // observations if the grant disappeared between the last tick and a tree change.
        if (p.poe2 && p.choiceRules && l2.nearbyBlades > 0) {
            const auto* skill = FindGrantedSkill(snap.grantedSkills, BladePillarRules::kSkill);
            if (skill && skill->enabled && BladePillarRules::FromPlan(*skill, 1.0, 1.0, 1.0)) {
                snap.nearbyBlades = std::min(l2.nearbyBlades, BladePillarRules::ActiveLimit(p.buriedBladeLimitBonus));
                p.incGlobalDamagePct += p.damageWithBladeIncPct;
                p.ragePerMeleeHit += p.rageOnMeleeWithBlade;
                p.ailments[static_cast<std::size_t>(AilmentKind::Shock)].magnitudeIncPct +=
                    p.shockEffectPerBladeIncPct * snap.nearbyBlades;
                if (snap.nearbyBlades >= 5) {
                    p.incGlobalDamagePct += p.damageWithFiveBladesIncPct;
                    p.incLightningDamagePct += p.lightningWithFiveBladesIncPct;
                }
            }
        }
        if (p.poe2 && p.choiceRules && l2.flameStacks > 0 && l2.flameStacks <= 10 && l2.flameChaosPct > 0 &&
            std::isfinite(l2.flameChaosPct) && !p.redFlamesOnly && !p.blueFlamesOnly) {
            const auto* skill = FindGrantedSkill(snap.grantedSkills, ChayulaRules::kSkill);
            if (skill && skill->enabled && ChayulaRules::FromPlan(*skill)) {
                snap.flameStacks = l2.flameStacks;
                snap.flameChaosPct = l2.flameChaosPct;
                for (auto& source : p.extraDamage.gain)
                    source[static_cast<std::size_t>(DamageType::Chaos)] += snap.flameChaosPct;
            }
        }
        if (const auto gain = l2.skillBuffs.freezingMarkColdGainPct;
            p.poe2 && l1.gemGeneration == 1 && std::isfinite(gain) && gain > 0.0) {
            for (auto& source : p.extraDamage.gain)
                source[static_cast<std::size_t>(DamageType::Cold)] += gain;
        }
        // 1.0 KeywordPopups.StolenSight. One buff regardless of the number of blinded enemies.
        const double sight = useGen1Gear && p.choiceRules && p.stolenSight && l2.passiveConditions.blindedEnemies ?
            std::max(0.0, 1.0 + p.blindEffectIncPct / 100.0) : 0.0;
        p.incGlobalCritChancePct += 30.0 * sight;
        double arcaneRegen = 1.0;
        double bannerAccuracyIncPct = 0.0;
        if (useGen1Gear && p.conditional) {
            for (const auto& [condition, bonus] : p.conditional->groups) {
                if (condition.kind < PassiveCondition::TargetLow && (l2.passiveConditions.Matches(condition) ||
                    (condition.kind == PassiveCondition::ArcaneSurge && p.equipment.alwaysArcaneSurge)))
                    p.Merge(bonus);
            }
        }
        if (useGen1Gear) {
            for (std::size_t i = 0; i < kEquipSlotCount; ++i) {
                if (gearActive[i]) {
                    p.Merge(l1.gen1GearPassives[i]);
                    if (p.equipment.noEquipmentSpirit) {
                        p.flatSpirit -= l1.gen1GearPassives[i].flatSpirit;
                        p.incSpiritPct -= l1.gen1GearPassives[i].incSpiritPct;
                    }
                }
            }
        }

        if (useGen1Gear) {
            if (p.equipment.copyCompanionDamage) {
                p.incGlobalDamagePct += p.allies.companionDamageIncPct;
                if (p.allies.companionDamageVsImmobilisedPct != 0.0) {
                    auto conditions = p.conditional ? std::make_shared<ConditionalPassives>(*p.conditional)
                                                    : std::make_shared<ConditionalPassives>();
                    conditions->groups[{PassiveCondition::TargetImmobilised}].incGlobalDamagePct +=
                        p.allies.companionDamageVsImmobilisedPct;
                    conditions->hasTargetDamage = true;
                    p.conditional = std::move(conditions);
                }
            }
            snap.arcaneSurgeActive = p.equipment.alwaysArcaneSurge || l2.passiveConditions.Matches({PassiveCondition::ArcaneSurge});
            snap.onslaughtActive = l2.passiveConditions.Matches({PassiveCondition::Onslaught});
            if (snap.arcaneSurgeActive) {
                const double effect = std::max(0.0, 1.0 + p.arcaneSurgeEffectIncPct / 100.0);
                p.incCastSpeedPct += kArcaneSurgeCastSpeedPct * effect;
                arcaneRegen += kArcaneSurgeRegenPct * effect / 100.0;
            }
            if (snap.onslaughtActive) {
                p.incAttackSpeedPct += kOnslaughtSkillSpeedPct;
                p.incCastSpeedPct += kOnslaughtSkillSpeedPct;
                p.incMovementSpeedPct += kOnslaughtMovementSpeedPct;
            }
            if (!l2.charmBonuses.activeGen1CharmIds.empty()) p.incGlobalDamagePct += p.activeCharmDamageIncPct;
            const auto& buffs = l2.skillBuffs;
            snap.tailwind = std::min<std::uint8_t>(buffs.tailwind, Tailwind::kMaximum);
            p.incMovementSpeedPct += Tailwind::kMovementSpeedPct * snap.tailwind;
            p.incAttackSpeedPct += Tailwind::kSkillSpeedPct * snap.tailwind;
            p.incCastSpeedPct += Tailwind::kSkillSpeedPct * snap.tailwind;
            p.incEvasionPct += Tailwind::kEvasionPct * snap.tailwind;
            p.deflectReductionBonusPct += Tailwind::kDeflectPreventedPct * snap.tailwind;
            const auto effect = [](double increasedPct) { return std::max(0.0, 1.0 + increasedPct / 100.0); };
            p.incSpellDamagePct += buffs.offeringSpellDamageIncPct * effect(p.offeringEffectIncPct);
            p.markEffect = buffs.marks ? effect(p.markEffectIncPct) : 0.0;
            const double banner = BannerEffect(p);
            snap.spirit.bannerDefences = 1.0 + buffs.banner.armourEvasionMorePct * banner / 100.0;
            snap.spirit.bannerAilmentThreshold = 1.0 + buffs.banner.ailmentThresholdMorePct * banner / 100.0;
            p.incMovementSpeedPct += buffs.banner.movementIncPct * banner;
            snap.spirit.bannerResistPct = buffs.banner.maximumElementalResistancePct * banner;
            p.incAttackSpeedPct += buffs.banner.attackSpeedIncPct * banner;
            snap.bannerDamageMult = BannerDamageFactor(buffs.banner, p);
            bannerAccuracyIncPct = buffs.banner.accuracyIncPct * banner;
            p.addedAttackPhysicalMin += buffs.swordPhysMin;
            p.addedAttackPhysicalMax += buffs.swordPhysMax;
            p.addedAttackLightningMin += buffs.swordLightningMin;
            p.addedAttackLightningMax += buffs.swordLightningMax;
        }

        snap.mainHandAxe = l1.mainHandPoeTypes ?
            l1.mainHandPoeTypes->contains("One Hand Axe") || l1.mainHandPoeTypes->contains("Two Hand Axe") :
            l1.mainWeaponTag.ends_with("Axe");
        const bool skillRage = l1.gemGeneration == 1 && std::ranges::any_of(l1.slots, [](const auto& slot) {
            if (!slot.occupied) return false;
            if (slot.gem.gemId == "gem.EternalRage" || slot.gem.gemId == "gem.Berserk") return true;
            return std::ranges::any_of(slot.gem.socketedGems, [](const auto& sub) { return sub.gemId == "sup.Rage3"; });
        });
        if (p.poe2 && (skillRage || p.ragePerMeleeHit > 0 || p.ragePerMeleeAxeHit > 0 || p.rageWhenHit > 0 ||
            p.rageOnIgnite > 0 || p.maximumRageRegenPerSecondPct > 0 ||
            (p.choiceRules && (p.rageOnMeleeWithBlade > 0 || p.weaponNodes.frenzyRageSource > 0 ||
                p.guardNodes.bleedingKillRage > 0 || p.totems.rageOnPlace > 0)))) {  // Leaving range stops gain, not existing Rage.
            auto& rage = snap.rageParameters;
            const double maximum = kBaseMaximumRage + p.maximumRageBonus +
                ((snap.mainHandAxe || l1.wieldingAxe) ? p.maximumRageWithAxe : 0.0);
            rage.maximum = static_cast<std::uint16_t>(std::clamp(maximum, 0.0,
                static_cast<double>(std::numeric_limits<std::uint16_t>::max())));
            // 1.0.1 KeywordPopups.Rage. Keep the original 0.5 pack on its own values.
            const bool previewRage = l1.gemGeneration == 1 && pack.FindGem("gem.EternalRage", 1);
            const double delay = previewRage ? kRagePreviewLossDelay : kBaseRageLossDelay;
            const double rate = previewRage ? kRagePreviewLossPerSecond : kBaseRageLossPerSecond;
            rage.lossDelay = std::max(0.0, delay + p.rageLossDelayBonus) /
                std::max(1.0, 1.0 + p.rageLossDelayFasterPct / 100.0);
            rage.lossPerSecond = p.noInherentRageLoss ? 0.0 :
                rate * std::max(0.0, 1.0 - p.rageLossSlowerPct / 100.0);
            rage.regenerationPerSecond = rage.maximum * std::max(0.0, p.maximumRageRegenPerSecondPct / 100.0);
            snap.rage = std::min(l2.rage, rage.maximum);
        }

        if (useGen1Gear && p.conditional) {
            using enum PassiveCondition;
            for (const auto& [condition, bonus] : p.conditional->groups) {
                if (condition.kind == PerRage) {
                    p.AddScaled(PerRage, bonus, std::floor(snap.rage / condition.threshold));
                    continue;
                }
                if (condition.kind >= PerCurrentLife) {
                    p.AddScaled(condition.kind, bonus, l2.passiveConditions.PlayerStacks(condition));
                    continue;
                }
                if (condition.kind < PerStrength || condition.kind > PerLowestAttribute) continue;
                const auto attribute = condition.kind == PerStrength ? finalStr : condition.kind == PerDexterity ? finalDex :
                    condition.kind == PerIntelligence ? finalInt : std::min({finalStr, finalDex, finalInt});
                p.AddScaled(condition.kind, bonus, std::floor(attribute / condition.threshold));
            }
        }
        if (useGen1Gear && p.poe2 && p.choiceRules) {
            // Cap only this source, after gear and attribute modifiers have settled.
            p.incAttackSpeedPct += std::min(12.0, (finalDex / 20) * p.attackSpeedPer20DexUpTo12Pct);
            const auto martial = [&](EquipSlot slot, std::string_view tag) {
                const auto index = static_cast<std::size_t>(slot);
                return gearActive[index] && l1.equippedGear[index].isWeapon &&
                    WeaponPassiveKind(tag) != PassiveWeapon::Count;
            };
            if (martial(EquipSlot::MainHand, l1.mainWeaponTag) || martial(EquipSlot::OffHand, l1.offWeaponTag))
                p.incSpellDamagePct += p.martialWeaponSpellDamageIncPct;
        }
        // 활성 8칸 장비의 로컬 + 글로벌 스탯 합산 (검수 M3: 쌍수 평균 + 주무기 비활성 시 보조무기 폴백 + PoE1 쌍수 +20% 막기/+10% 공속 증폭)
        AggregatedGearStats gear{};
        struct LocalWeaponEval
        {
            bool valid = false;
            bool hasStats = false;
            double physMin = 0.0, physMax = 0.0;
            double fireMin = 0.0, fireMax = 0.0;
            double coldMin = 0.0, coldMax = 0.0;
            double lightMin = 0.0, lightMax = 0.0;
            double chaosMin = 0.0, chaosMax = 0.0;
            double critPct = 5.0;
            WeaponLocalStats local;
            double speedMult = 1.0;
        };
        const auto evalWeapon = [useGen1Gear](const EquippedSlotInput& g, const WeaponLocalStats& gen1Local) -> LocalWeaponEval {
            LocalWeaponEval w;
            w.valid = true;
            // 세대 1 장착 정보만 공급받은 슬롯은 공격 기준값 대신 기존 맨손 수치를 사용한다.
            w.hasStats = !useGen1Gear || g.baseWeaponAttackRate > 0.0;
            if (useGen1Gear) {
                w.local = gen1Local;
            }
            const auto& s = g.stats;
            const double localPhysMult = std::max(0.0, 1.0 + s.localIncPhysPct / 100.0) * (1.0 + w.local.temperQualityPct / 100.0);
            w.physMin = std::max(0.0, (g.baseWeaponPhysMin + s.localFlatPhysMin) * localPhysMult);
            w.physMax = std::max(w.physMin, (g.baseWeaponPhysMax + s.localFlatPhysMax) * localPhysMult);
            w.fireMin = std::max(0.0, s.localFlatFireMin);
            w.fireMax = std::max(w.fireMin, s.localFlatFireMax);
            w.coldMin = std::max(0.0, s.localFlatColdMin);
            w.coldMax = std::max(w.coldMin, s.localFlatColdMax);
            w.lightMin = std::max(0.0, s.localFlatLightningMin);
            w.lightMax = std::max(w.lightMin, s.localFlatLightningMax);
            w.chaosMin = std::max(0.0, s.localFlatChaosMin);
            w.chaosMax = std::max(w.chaosMin, s.localFlatChaosMax);
            w.critPct = std::max(0.0, g.baseWeaponCritChancePct * std::max(0.0, 1.0 + s.localIncCritChancePct / 100.0));
            w.speedMult = std::max(0.1, 1.0 + s.localIncAttackSpeedPct / 100.0);
            return w;
        };

        // 패시브 주얼 소켓 글로벌 스탯 합산
        for (const auto& jw : l1.socketedJewelStats) {
            AccumulateGlobalItemStats(gear, jw);
        }

        double bootsArmour{};
        LocalWeaponEval mhEval{}, ohEval{};
        for (std::size_t i = 0; i < kEquipSlotCount; ++i) {
            if (!gearActive[i]) {
                continue;
            }
            const auto& g = l1.equippedGear[i];
            const auto& s = g.stats;

            if (g.isWeapon && i == static_cast<std::size_t>(EquipSlot::MainHand)) {
                mhEval = evalWeapon(g, l1.gen1WeaponLocal[i]);
            } else if (g.isWeapon && i == static_cast<std::size_t>(EquipSlot::OffHand)) {
                ohEval = evalWeapon(g, l1.gen1WeaponLocal[i]);
            } else if (!g.isWeapon) {
                const bool isShield = i == static_cast<std::size_t>(EquipSlot::OffHand);
                const bool isBody = i == static_cast<std::size_t>(EquipSlot::Body);
                const bool isHelmet = i == static_cast<std::size_t>(EquipSlot::Helmet);
                const double shieldFactor = isShield ? std::max(0.0, 1.0 + p.shieldDefencesIncPct / 100.0) : 1.0;
                const double armourFactor = isBody ? std::max(0.0, 1.0 + p.bodyArmourIncPct / 100.0) : shieldFactor;
                const double evasionFactor = isBody ? std::max(0.0, 1.0 + p.bodyEvasionIncPct / 100.0) : shieldFactor;
                const double esFactor = isBody ? std::max(0.0, 1.0 + p.bodyEsIncPct / 100.0) :
                    isHelmet ? std::max(0.0, 1.0 + p.helmetEsIncPct / 100.0) : shieldFactor;
                // "Item" counts local affixes only. Multipliers on the wearer never change these breakpoints.
                const auto& e = p.equipment;
                const double localArmour = std::max(0.0, (g.baseArmour + s.localFlatArmour) * std::max(0.0, 1.0 + s.localIncArmourPct / 100.0));
                const double localEvasion = std::max(0.0, (g.baseEvasion + s.localFlatEvasion) * std::max(0.0, 1.0 + s.localIncEvasionPct / 100.0));
                if (isShield) {
                    snap.localShieldArmour = localArmour;
                    snap.localShieldEvasion = localEvasion;
                }
                const double localEs = std::max(0.0, (g.baseEnergyShield + s.localFlatEnergyShield) * std::max(0.0, 1.0 + s.localIncEnergyShieldPct / 100.0));
                const bool gloves = i == static_cast<std::size_t>(EquipSlot::Gloves);
                const bool small = gloves || isHelmet || i == static_cast<std::size_t>(EquipSlot::Boots);
                const double itemArmour = localArmour * armourFactor * (isBody ? 1.0 + e.bodyArmourMorePct / 100.0 : 1.0);
                const double itemEvasion = localEvasion * evasionFactor *
                    (small && e.doubleSmallEvasion ? 2.0 : isBody && e.halfBodyEvasion ? 0.5 : 1.0);
                const double itemShield = localEs * esFactor;
                if (isHelmet && e.helmetArmourPerEs > 0.0) p.flatEnergyShield += std::floor(localArmour / e.helmetArmourPerEs);
                if (isHelmet && e.helmetEsPerEvasion > 0.0) p.flatEvasion += std::floor(localEs / e.helmetEsPerEvasion);
                if (gloves && e.gloveArmourPerEvasion > 0.0) p.flatEvasion += std::floor(localArmour / e.gloveArmourPerEvasion);
                if (isShield) p.incAttackDamagePct += std::floor((localArmour + localEvasion) / 75.0) * e.shieldDamagePer75Pct;
                if (isBody) {
                    if (e.bodyEsPerSpirit > 0.0) p.flatSpirit += std::floor(localEs / e.bodyEsPerSpirit);
                    if (e.bodyEvasionPerSpirit > 0.0) p.flatSpirit += std::floor(localEvasion / e.bodyEvasionPerSpirit);
                    if (e.bodyEvasionPerEs > 0.0) p.flatEnergyShield += std::floor(localEvasion / e.bodyEvasionPerEs);
                    p.flatLife += localEs * e.lifeFromBodyEsPct / 100.0;
                }
                if (isBody) {
                    if (p.choiceRules && p.poe2 && std::ranges::any_of(snap.grantedSkills, [](const auto& plan) {
                            return RunicWardRules::FromPlan(plan).has_value();
                        })) {
                        snap.maxRunicWard = RunicWardRules::Maximum(itemArmour, itemEvasion, itemShield, p.maxRunicWardIncPct);
                    }
                    // PoB Modules/ModParser.lua DMGTHORNSBASE, uses the equipped body's local armour.
                    p.thornsDamageIncPct += p.bodyGrantsThornsIncPct;
                    snap.physicalThorns = itemArmour * p.bodyArmourAsThornsPct / 100.0;
                }
                gear.armour += itemArmour;
                if (i == static_cast<std::size_t>(EquipSlot::Boots))
                    bootsArmour = itemArmour;
                p.flatStunThreshold += itemArmour * p.itemArmourAsStunThresholdPct / 100.0;
                if (isHelmet && p.helmetStunThreshold) {
                    p.flatStunThreshold += std::min(itemArmour, itemEvasion);
                }
                gear.evasion += itemEvasion;
                gear.energyShield += itemShield;
                if (isHelmet || i == static_cast<std::size_t>(EquipSlot::Boots) || i == static_cast<std::size_t>(EquipSlot::Gloves)) {
                    gear.armour += g.reqStr * p.armourFromStrRequirementsPct / 100.0;
                }
                gear.attackBlock += isShield && e.shieldBaseBlockPct > 0.0 ? e.shieldBaseBlockPct :
                    std::max(0.0, g.baseBlockChance * std::max(0.0, 1.0 + s.localIncBlockPct / 100.0));
            }

            // 글로벌 어픽스 합산(주무기·보조무기/방패·방어구·장신구·벨트 공통)
            AccumulateGlobalItemStats(gear, s);
        }

        if (p.equipment.noEquipmentSpirit) gear.flatSpirit = 0.0;
        const auto& mainHand = l1.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
        const auto& offHand = l1.equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)];
        // The equipment slot also marks bows, crossbows and staves as two-handed.
        // mhEval is valid only for an equipped main-hand weapon meeting its requirements.
        if (l1.gemGeneration == 1 && p.poe2 && p.choiceRules &&
            mhEval.valid && mainHand.isTwoHanded) {
            const bool melee = l1.mainHandPoeTypes ?
                (l1.mainHandPoeTypes->contains("Two Hand Sword") || l1.mainHandPoeTypes->contains("Two Hand Axe") ||
                    l1.mainHandPoeTypes->contains("Two Hand Mace")) :
                (l1.mainWeaponTag == "TwoHandSword" || l1.mainWeaponTag == "TwoHandAxe" || l1.mainWeaponTag == "TwoHandMace");
            snap.twoHandMelee = melee;
            if (melee) p.incAreaOfEffectPct += p.twoHandMeleeAreaIncPct;
        }
        p.weapons[static_cast<std::size_t>(PassiveWeapon::Sword)].speedIncPct += p.swordSpeedIncPct;
        gear.isDualWielding = mhEval.valid && ohEval.valid &&
            (!useGen1Gear || (!mainHand.isTwoHanded && !offHand.isTwoHanded));
        if (gear.isDualWielding && features.poe1DualWieldBonus) {
            gear.attackBlock += 20.0;  // PoE1 쌍수 고유 보너스: 공격 막기 +20%(결정 370)
        }
        if (mhEval.hasStats && ohEval.hasStats) {
            gear.hasWeaponStats = true;
            gear.weaponPhysMin = 0.5 * (mhEval.physMin + ohEval.physMin);
            gear.weaponPhysMax = 0.5 * (mhEval.physMax + ohEval.physMax);
            gear.weaponFireMin = 0.5 * (mhEval.fireMin + ohEval.fireMin);
            gear.weaponFireMax = 0.5 * (mhEval.fireMax + ohEval.fireMax);
            gear.weaponColdMin = 0.5 * (mhEval.coldMin + ohEval.coldMin);
            gear.weaponColdMax = 0.5 * (mhEval.coldMax + ohEval.coldMax);
            gear.weaponLightningMin = 0.5 * (mhEval.lightMin + ohEval.lightMin);
            gear.weaponLightningMax = 0.5 * (mhEval.lightMax + ohEval.lightMax);
            gear.weaponChaosMin = 0.5 * (mhEval.chaosMin + ohEval.chaosMin);
            gear.weaponChaosMax = 0.5 * (mhEval.chaosMax + ohEval.chaosMax);
            gear.weaponCritChancePct = 0.5 * (mhEval.critPct + ohEval.critPct);
            gear.weaponCritDamageBonusPct = 0.5 * (mhEval.local.critDamageBonusPct + ohEval.local.critDamageBonusPct);
            gear.weaponLocalSpeedMult = 0.5 * (mhEval.speedMult + ohEval.speedMult);
        } else if (mhEval.hasStats || ohEval.hasStats) {
            const auto& w = mhEval.hasStats ? mhEval : ohEval;
            gear.hasWeaponStats = true;
            gear.weaponPhysMin = w.physMin;
            gear.weaponPhysMax = w.physMax;
            gear.weaponFireMin = w.fireMin;
            gear.weaponFireMax = w.fireMax;
            gear.weaponColdMin = w.coldMin;
            gear.weaponColdMax = w.coldMax;
            gear.weaponLightningMin = w.lightMin;
            gear.weaponLightningMax = w.lightMax;
            gear.weaponChaosMin = w.chaosMin;
            gear.weaponChaosMax = w.chaosMax;
            gear.weaponCritChancePct = w.critPct;
            gear.weaponCritDamageBonusPct = w.local.critDamageBonusPct;
            gear.weaponLocalSpeedMult = w.speedMult;
        }

        snap.weaponLocal = { mhEval.local, ohEval.local, AverageWeaponLocal(
            mhEval.hasStats ? mhEval.local : ohEval.local, ohEval.hasStats ? ohEval.local : mhEval.local) };

        // 결정 169: 플레이어 쪽 지도 불이익에 셀 소속과 어픽스를 반영한다. 전투 환산은 유배자 레벨을 쓴다.
        snap.inActiveMap = l2.inActiveMap;
        snap.activeMapMods = l2.inActiveMap ? l2.activeMapMods : MapModSummary{};

        // PoB 0.25 CalcDefence.lua: convert base Life before scaling it. Only the destination
        // rounds the converted base. Chaos Inoculation overrides the final Life pool.
        const double flatLife = l1.flatLife + p.flatLife + gear.flatLife;
        const double lifeToEs = p.poe2 && p.choiceRules ?
            std::max(0.0, rules.life.At(snap.exileLevel, snap.str) + flatLife) *
                std::clamp(p.convertLifeToEsPct / 100.0, 0.0, 1.0) : 0.0;
        const double totalIncLife = l1.incLifePct + p.incLifePct + gear.incLifePct;
        snap.poeMaxLife = p.chaosInoculation ? 1.0 :
            rules.life.Total(snap.exileLevel, snap.str, flatLife - lifeToEs, totalIncLife, p.moreLifeMult);

        if (useGen1Gear && p.conditional) {
            for (const auto& [condition, bonus] : p.conditional->groups)
                if (condition.kind == PassiveCondition::PerMaxLife)
                    p.AddScaled(condition.kind, bonus, std::floor(snap.poeMaxLife / condition.threshold));
        }
        snap.baseMaxSpirit = ComputeSpirit(l1.achievementMask, rules);
        const double spirit = (ComputeSpirit(l1.achievementMask, rules, &config) +
            std::max(0.0, std::floor(gear.flatSpirit + p.flatSpirit + 1e-6))) *
            std::max(0.0, 1.0 + p.incSpiritPct / 100.0);
        snap.maxSpirit = p.noSpirit ? 0u :
            static_cast<std::uint32_t>(std::min<double>(spirit, std::numeric_limits<std::uint32_t>::max()));

        struct ActiveAuraPick
        {
            std::size_t slotIdx = 0;
            std::string gemId;
            std::uint8_t level = 1;
            std::uint32_t spiritCost = 0;
            const GemLevelData* lv = nullptr;
            const SkillEffectDefinition* def = nullptr;
        };
        std::unordered_map<std::string, ActiveAuraPick> bestByGemId;
        std::vector<ActiveAuraPick> activeAuras;
        std::uint64_t weaponBlockedSpirit = 0;
        for (std::size_t i = 0; i < kSkillSlotCount; ++i) {
            if ((l1.activeAuraMask & static_cast<std::uint16_t>(1u << i)) == 0) continue;
            const auto& slot = l1.slots[i];
            if (!slot.occupied) continue;
            if (l1.enforceGemReadiness && !GemForms::AllowsExecution(l1.gemGeneration, slot.gem.gemId)) continue;
            const auto* def = pack.FindGem(slot.gem.gemId, l1.gemGeneration, snap.SkillQuality(slot.gem.quality));
            if (!def) continue;
            const auto* natural = def->GetLevel(slot.gem.level);
            if (!natural || !CanReserveSpirit(*def, l1.gemGeneration)) continue;
            if (config.enforceGemRequirements && !MeetsGemRequirements(*natural, snap)) continue;
            const auto level = def->CalculationLevel(slot.gem.level, snap.requiredAttributeSkillLevels);
            const auto* lv = level == slot.gem.level ? natural : def->GetCalculationRow(level);
            if (!lv) continue;
            const std::uint32_t cost = ComputeGemSpiritCost(
                slot.gem, *def, *lv, pack, p, snap,
                config.enforceGemRequirements, l1.gemGeneration, l1.enforceGemReadiness);
            bool missingWeapon = def->id == "gem.MagmaBarrier" ? (!offHand.occupied || offHand.isWeapon) :
                l1.mainHandPoeTypes && !MeetsWeaponRequirement(def->weaponTypes, *l1.mainHandPoeTypes);
            if (l1.gemGeneration == 1 && def->kind == GemKind::Trigger && GemForms::HoldsSkillGem(def->id)) {
                const auto* held = ResolveHeldSkill(slot.gem, pack, snap, config.enforceGemRequirements, l1.enforceGemReadiness);
                if (!held) continue;
                // The parent accepts both weapon classes. A specific shot does not.
                // Keep the request (and budget) until the matching weapon is re-equipped.
                if (def->id == "gem.ProjectedMirage" && l1.mainHandPoeTypes) {
                    const auto* weapon = pack.FiresBolts(held->gemId) ? "Crossbow" : "Bow";
                    missingWeapon |= !l1.mainHandPoeTypes->contains(weapon) || !snap.AttackHandsReady(false, false);
                }
            }
            if (l1.gemGeneration != 0 && missingWeapon) {
                // 예약은 풀리지만 요청에는 남긴다. 그래야 벗은 동안 다른 젬을 켜서 다시 들 때 밀려나지 않는다.
                snap.weaponBlockedAuraMask |= static_cast<std::uint16_t>(1u << i);
                weaponBlockedSpirit += cost;
                continue;
            }
            const bool allowMultiple = l1.gemGeneration != 0 &&
                (def->skillTypes.contains("CanHaveMultipleOngoingSkillInstances") ||
                    def->skillTypes.contains("MultipleReservation"));
            if (allowMultiple) {
                activeAuras.push_back(ActiveAuraPick{ i, def->id, level, cost, lv, def });
            } else {
                auto it = bestByGemId.find(def->id);
                if (it == bestByGemId.end() || level > it->second.level) {
                    bestByGemId[def->id] = ActiveAuraPick{ i, def->id, level, cost, lv, def };
                }
            }
        }

        activeAuras.reserve(activeAuras.size() + bestByGemId.size());
        for (const auto& [_, pick] : bestByGemId) {
            activeAuras.push_back(pick);
        }
        std::sort(activeAuras.begin(), activeAuras.end(), [](const ActiveAuraPick& a, const ActiveAuraPick& b) {
            return a.slotIdx < b.slotIdx;
        });
        std::uint64_t totalReserved = 0;
        for (const auto& pick : activeAuras) {
            totalReserved += pick.spiritCost;
        }
        snap.requestedSpirit = totalReserved + weaponBlockedSpirit;
        while (totalReserved > snap.maxSpirit && !activeAuras.empty()) {
            totalReserved -= activeAuras.back().spiritCost;
            activeAuras.pop_back();
        }

        const PerCharge<std::int32_t> maximumCharges{ p.maxEnduranceBonus, p.maxFrenzyBonus, p.maxPowerBonus };
        for (std::size_t i = 0; i < maximumCharges.size(); ++i) {
            snap.chargeRules.maximum[i] = static_cast<std::uint8_t>(std::clamp(kBaseMaximumCharges + maximumCharges[i], 0, 15));
            snap.charges[i] = std::min(l2.charges[i], snap.chargeRules.maximum[i]);
        }
        snap.chargeRules.gain = p.chargeGain;
        snap.chargeRules.passives = p.charges;
        snap.chargeRules.keepChancePct = p.chargeKeepChancePct;
        const std::array maximumInfusions{ p.maxFireInfusionBonus, p.maxColdInfusionBonus, p.maxLightningInfusionBonus };
        for (std::size_t i = 0; i < maximumInfusions.size(); ++i)
            snap.infusionRules.additionalMaximum[i] = static_cast<std::uint8_t>(std::clamp(maximumInfusions[i], 0, 12));
        snap.infusionRules.durationIncPct = p.infusionDurationIncPct;
        snap.infusionRules.keepChancePct = p.infusionKeepChancePct;
        snap.infusionRules.duplicateChancePct = p.infusionDuplicateChancePct;
        snap.infusionRules.gainsDifferentKind = p.differentInfusionOnCollect;
        snap.infusionRules.powerChargeOnConsume = p.powerChargeOnInfusionConsumed;
        snap.infusionRules.equilibrium = p.elementalEquilibrium;

        AuraAndBuffTotals aura{};
        aura.moreArmourMult *= snap.spirit.bannerDefences;
        aura.moreEvasionMult *= snap.spirit.bannerDefences;
        snap.reservedSpirit = static_cast<std::uint32_t>(totalReserved);
        if (useGen1Gear && p.choiceRules && p.totems.enabled) {
            // Keep existing auras first. The same slot limits apply while the panel
            // is paused, to a proposed aura, and to the live ledger on the next tick.
            auto kept = l2.totems;
            snap.requestedSpirit += kept.Reconcile(p.totems, snap.maxSpirit - snap.reservedSpirit);
            snap.totemReservedSpirit = kept.ReservedSpirit(p.totems);
            snap.reservedSpirit += snap.totemReservedSpirit;
            snap.totemBonuses = kept.Bonuses(p.totems);
            snap.totemBonuses.Apply(p);
            gear.armour += bootsArmour * snap.totemBonuses.bootsArmourMorePct / 100.0;
        }
        snap.effectiveActiveAuraMask = 0;
        for (const auto& a : activeAuras) {
            snap.effectiveActiveAuraMask |= static_cast<std::uint16_t>(1u << a.slotIdx);
            if (a.def->kind == GemKind::Herald && l1.gemGeneration == 1)
                snap.poe2HeraldActive = true;
            if (a.gemId == "gem.HeraldOfPlague") snap.poe2HeraldPlagueActive = true;
            if (a.gemId == "gem.HeraldOfIce") {
                snap.poe2HeraldIceActive = true;
                p.incColdDamagePct += p.heraldIceColdDamageIncPct;
            }
            if (a.gemId == "gem.HeraldOfAsh") {
                snap.poe2HeraldAshActive = true;
                p.incFireDamagePct += p.heraldAshFireDamageIncPct;
            }
            if (a.gemId == "gem.HeraldOfThunder") {
                snap.poe2HeraldThunderActive = true;
                p.incLightningDamagePct += p.heraldThunderLightningDamageIncPct;
            }
            const auto& lv = *a.lv;
            if (l1.gemGeneration == 1) {
                const auto& instance = l1.slots[a.slotIdx].gem;
                const auto* secondary = a.gemId == "gem.Convalescence" ?
                    a.def->FindAdditionalEffect("ConvalescenceActivePlayer") : nullptr;
                const auto* values = secondary ? secondary->GetLevel(a.level) : &lv;
                if (values) snap.spirit.Revise(a.gemId, instance.instanceId, *values, p.auraMagnitudeIncPct);
                if (a.gemId == "gem.OverwhelmingPresence")
                    snap.spirit.presenceRange = PassiveRadius(kPresenceRadiusBase, p.presenceAreaIncPct, kPoe2ToSkyrimDistanceScale);
                if (a.gemId == "gem.ScavengedPlating" && l2.skillBuffs.platingGem == instance.instanceId) {
                    aura.moreArmourMult *= snap.spirit.ArmourFactor(l2.skillBuffs.platingStacks);
                    snap.physicalThorns += snap.spirit.AdditionalThorns(l2.skillBuffs.platingStacks);
                }
            }
            if (a.gemId == "gem.MagmaBarrier") p.incBlockChancePct += lv.GetStat("skill_igneous_shield_grants_block_chance_+%");
            const double auraMagnitude = std::max(0.0, 1.0 + p.auraMagnitudeIncPct / 100.0);
            const auto auraStat = [&](const std::string& stat, double fallback) {
                return lv.GetStat(stat, fallback) * auraMagnitude;
            };
            if (l1.gemGeneration == 1 && (a.gemId == kWindDancerId || a.gemId == kGhostDanceId)) {
                const auto& gem = l1.slots[a.slotIdx].gem;
                auto& active = a.gemId == kWindDancerId ? snap.windDancer : snap.ghostDance;
                active = ReadEvasiveBuff(*a.def, gem, a.slotIdx, a.level, snap.SkillQuality(gem.quality));
                if (snap.windDancer && a.gemId == kWindDancerId && snap.windDancer->key == l2.windDancer.key) {
                    snap.windEvasionMultiplier = snap.windDancer->EvasionMultiplier(l2.windDancer.stages);
                    aura.moreEvasionMult *= snap.windEvasionMultiplier;
                }
            } else if (a.gemId == "gem.CombatFrenzy") {
                snap.chargeRules.combatFrenzySeconds = lv.GetStat("skill_combat_frenzy_x_ms_cooldown") / 1000.0;
                snap.chargeRules.combatFrenzyExtraChancePct = lv.GetStat("chance_to_gain_1_more_charge_%");
            } else if (a.gemId == "gem.SiphonElements") {
                snap.infusionRules.remnantChancePct = {
                    lv.GetStat("infusion_remnants_%_chance_to_spawn_fire_infusion_on_igniting_an_enemy"),
                    lv.GetStat("infusion_remnants_%_chance_to_spawn_cold_infusion_on_freezing_an_enemy"),
                    lv.GetStat("infusion_remnants_%_chance_to_spawn_lightning_infusion_on_shocking_an_enemy") };
                p.remnantRangeIncPct += lv.GetStat("remnant_pickup_range_+%");
            } else if (a.gemId == "gem.ChargeRegulation") {
                snap.chargeRules.regulationSeconds = lv.GetStat("consume_frenzy_power_and_endurance_charge_every_x_ms") / 1000.0;
                if (snap.charges[Index(ChargeKind::Frenzy)] > 0) {
                    const double speed = lv.GetStat("charge_mastery_skill_speed_+%_with_frenzy_charges");
                    p.incAttackSpeedPct += speed;
                    p.incCastSpeedPct += speed;
                }
                if (snap.charges[Index(ChargeKind::Power)] > 0)
                    aura.critChanceMorePct = lv.GetStat("charge_mastery_crit_chance_+%_final_with_power_charges");
                if (snap.charges[Index(ChargeKind::Endurance)] > 0)
                    aura.defencesMoreMult = 1.0 + lv.GetStat("charge_mastery_armour_evasion_energy_shield_+%_final_with_endurance_charges") / 100.0;
            }
            if (a.gemId == "Determination") {
                aura.flatArmour += auraStat("base_physical_damage_reduction_rating", 0.0);
                if (const double v = auraStat("determination_aura_armour_+%_final", 0.0); v != 0.0) {
                    aura.moreArmourMult *= (1.0 + v / 100.0);
                }
            } else if (a.gemId == "Grace") {
                aura.flatEvasion += auraStat("base_evasion_rating", 0.0);
                if (const double v = auraStat("grace_aura_evasion_rating_+%_final", 0.0); v != 0.0) {
                    aura.moreEvasionMult *= (1.0 + v / 100.0);
                }
            } else if (a.gemId == "Discipline") {
                aura.flatEs += auraStat("base_maximum_energy_shield", 0.0);
                aura.incEsRechargeRatePct += auraStat("energy_shield_recharge_rate_+%", 0.0);
            } else if (a.gemId == "Hatred") {
                aura.physAddedAsColdPct += auraStat("physical_damage_%_to_add_as_cold", 0.0);
            } else if (a.gemId == "Wrath") {
                aura.addedAttackLightMin += auraStat("attack_minimum_added_lightning_damage", 0.0);
                aura.addedAttackLightMax += auraStat("attack_maximum_added_lightning_damage", 0.0);
                if (const double v = auraStat("wrath_aura_spell_lightning_damage_+%_final", 0.0); v != 0.0) {
                    aura.moreSpellLightMult *= (1.0 + v / 100.0);
                }
            } else if (a.gemId == "Anger") {
                aura.addedAttackFireMin += auraStat("attack_minimum_added_fire_damage", 0.0);
                aura.addedAttackFireMax += auraStat("attack_maximum_added_fire_damage", 0.0);
                aura.addedSpellFireMin += auraStat("spell_minimum_added_fire_damage", 0.0);
                aura.addedSpellFireMax += auraStat("spell_maximum_added_fire_damage", 0.0);
            } else if (a.gemId == "PurityOfElements") {
                aura.allElemResist += auraStat("base_resist_all_elements_%", 0.0);
                if (lv.GetStat("immune_to_status_ailments", 0.0) > 0.0) {
                    aura.elementalAilmentImmune = true;
                }
            } else if (a.gemId == "HeraldOfIce") {
                aura.addedAttackColdMin += lv.GetStat("attack_minimum_added_cold_damage", 0.0);
                aura.addedAttackColdMax += lv.GetStat("attack_maximum_added_cold_damage", 0.0);
                aura.addedSpellColdMin += lv.GetStat("spell_minimum_added_cold_damage", 0.0);
                aura.addedSpellColdMax += lv.GetStat("spell_maximum_added_cold_damage", 0.0);
                snap.heraldOfIceActive = true;
                snap.heraldOfIceExplosionMin = lv.GetStat("secondary_minimum_base_cold_damage", 18.0);
                snap.heraldOfIceExplosionMax = lv.GetStat("secondary_maximum_base_cold_damage", 26.0);
            } else if (a.gemId == "HeraldOfAsh") {
                aura.physAddedAsFirePct += lv.GetStat("physical_damage_%_to_add_as_fire", 0.0);
                snap.heraldOfAshActive = true;
                const double burnMore = 1.0 + lv.GetStat("herald_of_ash_burning_damage_+%_final", 0.0) / 100.0;
                snap.heraldOfAshOverkillPct = (lv.GetStat("herald_of_ash_burning_%_overkill_damage_per_minute", 1500.0) / 60.0) * burnMore;
            }
            if (l1.gemGeneration != 0 && a.def && !a.def->statSets.empty()) {
                const auto& ss = a.def->statSets.front();
                const double gainPer100 = ss.GetConstantStat(kArchmageGainAsLightningPer100ManaStat, 0.0);
                double manaCostPermyriad = 0.0;
                if (const auto* ssLv = ss.GetLevel(a.level)) {
                    manaCostPermyriad = ssLv->GetStat(kArchmageManaCostPermyriadStat, 0.0);
                }
                if (manaCostPermyriad > 0.0 || gainPer100 > 0.0) {
                    aura.archmageActive = true;
                    aura.archmageManaCostPermyriad = std::max(aura.archmageManaCostPermyriad, manaCostPermyriad);
                    aura.archmageGainAsLightningPer100Mana = std::max(aura.archmageGainAsLightningPer100Mana, gainPer100);
                }
            }
        }

        // 5단계: Headhunter 훔친 레어 몬스터 속성(l2.headhunterModMask) 반영
        if (l2.headhunterModMask != 0) {
            auto hasHh = [&](MonsterModKind m) {
                return (l2.headhunterModMask & static_cast<std::uint16_t>(1u << static_cast<std::uint8_t>(m))) != 0;
            };
            if (hasHh(MonsterModKind::Hasted)) {
                aura.incAttackSpeedPct += 20.0;
                aura.incCastSpeedPct += 20.0;
                aura.incMovementSpeedPct += 20.0;
            }
            if (hasHh(MonsterModKind::Armoured)) {
                aura.incArmourPct += 50.0;
                aura.physDamageReduction += 10.0;
            }
            if (hasHh(MonsterModKind::FireResistant))      aura.fireResist += 30.0;
            if (hasHh(MonsterModKind::ColdResistant))      aura.coldResist += 30.0;
            if (hasHh(MonsterModKind::LightningResistant)) aura.lightningResist += 30.0;
            if (hasHh(MonsterModKind::ChaosResistant))     aura.chaosResist += 30.0;
            if (hasHh(MonsterModKind::EnergyShielded)) {
                aura.flatEs += 150.0;
                aura.incEsPct += 25.0;
            }
            if (hasHh(MonsterModKind::ExtraPhysical))  aura.incPhysicalDamagePct += 30.0;
            if (hasHh(MonsterModKind::ExtraFire))      aura.physAddedAsFirePct += 25.0;
            if (hasHh(MonsterModKind::ExtraCold))      aura.physAddedAsColdPct += 25.0;
            if (hasHh(MonsterModKind::ExtraLightning)) aura.physAddedAsLightPct += 25.0;
            if (hasHh(MonsterModKind::Deadly)) {
                aura.incGlobalCritChancePct += 100.0;
                aura.globalCritMultiplierPct += 40.0;
            }
        }

        // 고유·참·오라 플래그 전파
        const CharmActiveBonuses noLegacyCharms{};
        const bool gen1 = l1.gemGeneration != 0;
        const auto& cb = gen1 ? noLegacyCharms : l2.charmBonuses;
        snap.elementalAilmentImmune = aura.elementalAilmentImmune;
        snap.cannotBeFrozen = gear.cannotBeFrozen || cb.freezeImmune || aura.elementalAilmentImmune;
        snap.bleedImmune = cb.bleedImmune || p.chaosAndBleedImmune || p.bleedImmune;
        snap.activeCharmMask = cb.activeMask;
        snap.shavronneChaosEs = gear.shavronneChaosEs;
        snap.starforgeShock = gear.starforgeShock;
        snap.dealNoElemental = gear.dealNoElemental;
        snap.berekProlif = gear.berekProlif;
        snap.headhunter = gear.headhunter;
        snap.flatManaCostDelta = gear.flatManaCostDelta;
        snap.esRecoupPct = std::max(0.0, gear.esRecoupPct);
        snap.incDamageVsRarePct = gear.incDamageVsRarePct;
        snap.itemRarityPct = gear.itemRarityPct;
        snap.flatPhysTakenFromAttacksDelta = gear.flatPhysTakenFromAttacksDelta;

        // 키스톤 플래그
        snap.bloodMagic = l1.bloodMagic || p.bloodMagic;
        snap.chaosInoculation = p.chaosInoculation;
        snap.chaosImmune = p.chaosInoculation || p.chaosAndBleedImmune;
        snap.resoluteTechnique = p.resoluteTechnique;
        snap.unwaveringStance = p.unwaveringStance;
        snap.poe2Passives = p.poe2;
        if (gen1) {
            const bool weaponStats = gear.hasWeaponStats && features.equipmentStats;
            const double base = weaponStats ? gear.weaponCritChancePct : l1.baseWeaponCritChancePct;
            const auto hand = mainHand.isTwoHanded ? PassiveWeapon::TwoHand : PassiveWeapon::OneHand;
            auto weaponPassives = mainHand.isWeapon ? p.weapons[static_cast<std::size_t>(hand)] : PassiveWeaponStats{};
            if (l1.mainWeaponTag == "Bow" || (p.choiceRules && l1.mainWeaponTag == "Crossbow")) {
                weaponPassives = MainHandWeaponPassives(l1, p);
            }
            const double chanceInc = l1.incCritChancePct + p.incGlobalCritChancePct + gear.incGlobalCritChancePct +
                aura.incGlobalCritChancePct + p.incAttackCritChancePct + weaponPassives.critChanceIncPct;
            snap.bowWeaponBaseCritChancePct = base + p.baseAttackCritPct + p.baseGlobalCritPct;
            const auto average = [](double min, double max) { return 0.5 * (min + max); };
            snap.addedAttackDamage = {
                average(gear.addedAttackPhysMin + p.addedAttackPhysicalMin, gear.addedAttackPhysMax + p.addedAttackPhysicalMax),
                average(gear.addedAttackFireMin + aura.addedAttackFireMin + p.addedAttackFireMin,
                    gear.addedAttackFireMax + aura.addedAttackFireMax + p.addedAttackFireMax),
                average(gear.addedAttackColdMin + aura.addedAttackColdMin + p.addedAttackColdMin,
                    gear.addedAttackColdMax + aura.addedAttackColdMax + p.addedAttackColdMax),
                average(gear.addedAttackLightningMin + aura.addedAttackLightMin + p.addedAttackLightningMin,
                    gear.addedAttackLightningMax + aura.addedAttackLightMax + p.addedAttackLightningMax),
                average(gear.addedAttackChaosMin, gear.addedAttackChaosMax) };
            snap.bowBaseCritChancePct = snap.resoluteTechnique ? 0.0 :
                snap.bowWeaponBaseCritChancePct * (1.0 + chanceInc / 100.0) * (1.0 + aura.critChanceMorePct / 100.0);
            const double baseBonus = rules.critical.playerBonusPercent + p.globalCritMultiplierPct +
                (snap.twoHandMelee ? p.equipment.twoHandCritBonusPct : 0.0) +
                gear.globalCritMultiplierPct + aura.globalCritMultiplierPct + (weaponStats ? gear.weaponCritDamageBonusPct : 0.0);
            const double bonusInc = p.globalCritBonusIncPct + p.attackCritBonusIncPct + weaponPassives.critBonusIncPct;
            const double lifeFactor = l2.fullLife ? p.fullLifeCritBonusMult :
                (!snap.chaosInoculation && l2.lowLife ? p.lowLifeCritBonusMult : 1.0);
            snap.bowTargetCritical = TargetCriticalBonus::From(p, baseBonus, bonusInc, lifeFactor);
            snap.bowCritBonusPct = p.elementalOverload ? 0.0 :
                std::max(0.0, baseBonus) * std::max(0.0, 1.0 + bonusInc / 100.0) * lifeFactor;
            snap.bowProjectileAilmentChanceIncPct = p.projectileAilmentChanceIncPct;
            // Only the preview shares these area increases with native procs, even with no granted skill.
            if (p.poe2 && p.choiceRules && l1.gemGeneration == 1) {
                snap.globalAreaIncPct = p.incAreaOfEffectPct + gear.incAreaOfEffectPct;
                snap.attackOnlyAreaIncPct = p.attackAreaIncPct + gear.incAttackAreaOfEffectPct;
            }
            // 징표·깃발·공물도 쓰므로 부여 스킬이 없어도 구한다.
            snap.skillDurationMultiplier = std::max(0.0, 1.0 + p.skillDurationIncPct / 100.0);
            // 바람의 무희의 반격도 현재 주 무기를 쓰는 비근접 범위 공격이다.
            if (!snap.grantedSkills.empty() || snap.windDancer ||
                std::ranges::any_of(l1.slots, [](const auto& slot) {
                    if (!slot.occupied) return false;
                    const auto& key = slot.gem.gemId;
                    return key == "gem.InfernalCry" || PowerKindOf(key) == PowerKind::SwordAction || key == "gem.HeraldOfBlood" || key == "gem.Intimidate" ||
                        key == "gem.AncestralCry" || key == "gem.MagmaBarrier" || PowerKindOf(key) == PowerKind::Crush;
                })) {
                const auto stats = MainHandWeaponPassives(l1, p);
                const double crit = chanceInc - weaponPassives.critChanceIncPct + stats.critChanceIncPct;
                const double bonus = bonusInc - weaponPassives.critBonusIncPct + stats.critBonusIncPct;
                snap.grantedAttackCritChancePct = snap.resoluteTechnique ? 0.0 : std::clamp(
                    snap.bowWeaponBaseCritChancePct * (1.0 + crit / 100.0) * (1.0 + aura.critChanceMorePct / 100.0),
                    0.0, 100.0);
                snap.grantedTargetCritical = TargetCriticalBonus::From(p, baseBonus, bonus, lifeFactor);
                snap.grantedAttackCritMultiplier = p.elementalOverload ? 1.0 :
                    1.0 + std::max(0.0, baseBonus) * std::max(0.0, 1.0 + bonus / 100.0) * lifeFactor / 100.0;
                // 공격의 원천만 보관한다. 기절을 일으킨 이전 스킬의 피해와 보조를 다시 쓰지 않는다.
                const auto weapon = [weaponStats](double v) { return weaponStats ? v : 0.0; };
                auto& raw = snap.grantedAttackBase.byType;
                raw[static_cast<std::size_t>(DamageType::Physical)] = {
                    (weaponStats ? gear.weaponPhysMin : l1.baseWeaponPhysicalMin) + gear.addedAttackPhysMin + p.addedAttackPhysicalMin,
                    (weaponStats ? gear.weaponPhysMax : l1.baseWeaponPhysicalMax) + gear.addedAttackPhysMax + p.addedAttackPhysicalMax };
                raw[static_cast<std::size_t>(DamageType::Fire)] = {
                    weapon(gear.weaponFireMin) + gear.addedAttackFireMin + aura.addedAttackFireMin + p.addedAttackFireMin,
                    weapon(gear.weaponFireMax) + gear.addedAttackFireMax + aura.addedAttackFireMax + p.addedAttackFireMax };
                raw[static_cast<std::size_t>(DamageType::Cold)] = {
                    weapon(gear.weaponColdMin) + gear.addedAttackColdMin + aura.addedAttackColdMin + p.addedAttackColdMin,
                    weapon(gear.weaponColdMax) + gear.addedAttackColdMax + aura.addedAttackColdMax + p.addedAttackColdMax };
                raw[static_cast<std::size_t>(DamageType::Lightning)] = {
                    weapon(gear.weaponLightningMin) + gear.addedAttackLightningMin + aura.addedAttackLightMin + p.addedAttackLightningMin,
                    weapon(gear.weaponLightningMax) + gear.addedAttackLightningMax + aura.addedAttackLightMax + p.addedAttackLightningMax };
                raw[static_cast<std::size_t>(DamageType::Chaos)] = {
                    weapon(gear.weaponChaosMin) + gear.addedAttackChaosMin, weapon(gear.weaponChaosMax) + gear.addedAttackChaosMax };
            }
        }
        snap.unluckyEvade = p.unluckyEvade;
        snap.maximumEvadePct = std::clamp(p.maximumEvadePct, 0.0, 100.0);
        snap.luckyDeflect = p.luckyDeflect;
        snap.excessLifeRegenToEs = p.excessLifeRegenToEs;
        snap.esCannotRecharge = p.esCannotRecharge;
        snap.chaosFireSpellIgniteMagnitude = p.chaosFireSpellIgniteMagnitude;
        snap.fireSpellIgniteDealsChaos = p.fireSpellIgniteDealsChaos;
        snap.mainHandMace = l1.mainWeaponTag.ends_with("Mace");
        const double incBlock = std::max(0.0, 1.0 + p.incBlockChancePct / 100.0);
        const auto blockCap = [&](double bonus) {
            return p.baseBlockCapOverridePct > 0.0
                ? std::min(p.baseBlockCapOverridePct, BlockChanceLimit(100.0)) : BlockChanceLimit(bonus);
        };
        snap.attackBlockChance = std::clamp((l1.attackBlockChance + p.attackBlockChance + gear.attackBlock + gear.attackBlockChance) * incBlock,
            0.0, blockCap(l1.attackBlockMaxBonusPct + p.attackBlockMaxBonusPct + gear.attackBlockMaxBonusPct));
        snap.spellBlockChance = std::clamp((l1.spellBlockChance + p.spellBlockChance + gear.spellBlockChance) * incBlock,
            0.0, blockCap(l1.spellBlockMaxBonusPct + p.spellBlockMaxBonusPct + gear.spellBlockMaxBonusPct));
        p.incGlobalDamagePct += std::floor(snap.attackBlockChance) * p.equipment.damagePerBlockPct;
        const double thornsInc = p.thornsDamageIncPct + p.incGlobalDamagePct + p.incPhysicalDamagePct;
        snap.openingThornsExtra = snap.physicalThorns * HitIncreaseDelta(thornsInc, p.OpeningBlowIncrease());
        snap.physicalThorns *= std::max(0.0, 1.0 + thornsInc / 100.0);
        snap.passiveAilments = p;
        snap.passiveAilments.storm.mainOneHanded = l2.mainHandOneHandedMartial;
        snap.passiveAilments.storm.offOneHanded = gear.isDualWielding;

        // PoB CalcSetup.lua:678, CalcPerform.lua:492–517. 결정 207에 따라 명중은 판정에 사용하지 않는다.
        snap.accuracy = rules.hit.accuracyPerLevel * (snap.exileLevel - 1) + rules.hit.accuracyPerDexterity * snap.dex;
        snap.accuracy *= 1.0 + 0.20 * sight;
        snap.accuracyBeforeBuffs = snap.accuracy;
        snap.accuracy = (snap.accuracy + (p.accuracyFromIntelligence > 0.0 ? snap.intel * (1.0 + 0.20 * sight) : 0.0)) *
            (1.0 + bannerAccuracyIncPct / 100.0);
        snap.enemyEvasion = RuleValues::LevelTables::At(rules.levelTables.evasion, snap.exileLevel);
        snap.expectedPoeLife = ExpectedLife(snap.exileLevel, static_cast<std::uint32_t>(baseStr), config);
        snap.expectedPoeMana = ExpectedMana(snap.exileLevel, static_cast<std::uint32_t>(baseInt), config);

        const double totalFlatEs = l1.flatEnergyShield + p.flatEnergyShield + gear.energyShield + gear.flatEnergyShield + aura.flatEs;
        const double baseEsToMana = totalFlatEs * std::clamp(p.convertEsToManaPct / 100.0, 0.0, 1.0);
        if (snap.bloodMagic) {
            snap.poeMaxMana = 0.0;
        } else {
            const double flatMana = l1.flatMana + p.flatMana + gear.flatMana + baseEsToMana;
            const double totalIncMana = l1.incManaPct + p.incManaPct + gear.incManaPct;
            snap.poeMaxMana = rules.mana.Total(snap.exileLevel, snap.intel, flatMana, totalIncMana, p.moreManaMult);
        }
        if (useGen1Gear && p.conditional) {
            for (const auto& [condition, bonus] : p.conditional->groups) {
                if (condition.kind == PassiveCondition::PerMaxMana)
                    p.AddScaled(condition.kind, bonus, std::floor(snap.poeMaxMana / condition.threshold));
            }
            snap.passiveAilments.incSpellDamagePct = p.incSpellDamagePct;
        }
        if (useGen1Gear && p.poe2) {
            snap.nativeHits = CollectNativeHitBonuses(p, l1, l2, snap.chaosInoculation, gear.isDualWielding, aura.incPhysicalDamagePct,
                MainHandWeaponPassives(l1, p));
            snap.nativeHits.spellCritChanceMoreMult = 1.0 + aura.critChanceMorePct / 100.0;
            // 왼손 적중은 왼손 무기의 종류 패시브를 받는다(쌍수, 또는 왼손에만 무기를 든 때).
            snap.offHandHits = snap.nativeHits;
            if (offHand.occupied && !offHand.isWeapon)
                snap.shieldHits = CollectNativeHitBonuses(p, l1, l2, snap.chaosInoculation, false, aura.incPhysicalDamagePct, {});
            if (const auto& offWeapon = l1.equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)]; offWeapon.isWeapon) {
                snap.offHandHits = CollectNativeHitBonuses(p, l1, l2, snap.chaosInoculation, gear.isDualWielding, aura.incPhysicalDamagePct,
                    HeldWeaponPassives(offWeapon, l1.offWeaponTag, p));
                snap.offHandHits.spellCritChanceMoreMult = snap.nativeHits.spellCritChanceMoreMult;
            }
        }
        if (l1.gemGeneration != 0 && aura.archmageActive) {
            snap.archmageActive = true;
            const double maxMana = std::max(0.0, snap.poeMaxMana);
            if (maxMana > 0.0 && aura.archmageManaCostPermyriad > 0.0) {
                // PoB CalcActiveSkill.lua (statMap div=100) + ModStore.lua (PercentStat Mana 1% -> m_ceil).
                snap.archmageAdditionalManaCostNoMult =
                    std::ceil((maxMana * aura.archmageManaCostPermyriad) / 10000.0);
            }
            if (maxMana > 0.0 && aura.archmageGainAsLightningPer100Mana > 0.0) {
                // PoB ModStore.lua (PerStat Mana div=100 -> m_floor(base / 100 + 0.0001)).
                snap.archmageGainAsLightningPct =
                    aura.archmageGainAsLightningPer100Mana * std::floor(maxMana / 100.0 + 0.0001);
            }
        }

        auto sanitizePenalty = [](double raw, double maxCap) noexcept -> double {
            return std::isfinite(raw) ? std::clamp(raw, 0.0, maxCap) : 0.0;
        };
        const double mapLessEsRecharge = snap.inActiveMap ? sanitizePenalty(snap.activeMapMods.playerLessEsRechargePct, 75.0) : 0.0;
        const double mapLessArmour = snap.inActiveMap ? sanitizePenalty(snap.activeMapMods.playerLessArmourPct, 75.0) : 0.0;
        const double mapLessEvasion = snap.inActiveMap ? sanitizePenalty(snap.activeMapMods.playerLessEvasionPct, 75.0) : 0.0;
        const double mapResPen = snap.inActiveMap ? sanitizePenalty(snap.activeMapMods.playerMaxResPenalty, 25.0) : 0.0;

        const double totalIncEs = l1.incEnergyShieldPct + p.incEnergyShieldPct + gear.incEnergyShieldPct + aura.incEsPct;
        // Life gained as ES is not converted a second time by Eldritch Battery.
        const double remainingEs = totalFlatEs - baseEsToMana + std::round(lifeToEs);
        snap.poeMaxEnergyShield = std::max(0.0, remainingEs * std::max(0.0, 1.0 + totalIncEs / 100.0)) * aura.defencesMoreMult;
        // PoB 0.23.1 Modules/CalcDefence.lua: flat additions precede increased Stun Threshold.
        const double stunBase = p.esInsteadOfLifeStunThresholdPct > 0 ?
            snap.poeMaxEnergyShield * p.esInsteadOfLifeStunThresholdPct / 100.0 : snap.poeMaxLife;
        // #16498 replaces only the additive ES term, not the base replacement from #12661.
        const auto stunAdditionPool = p.choiceRules && p.indomitableWill ? snap.poeMaxMana : snap.poeMaxEnergyShield;
        snap.stunThreshold = (stunBase + p.flatStunThreshold + stunAdditionPool * p.esAsStunThresholdPct / 100.0) *
            std::max(0.0, 1.0 + p.stunThresholdIncPct / 100.0);
        snap.phylacteryWithoutEnergyShield = l1.phylacteryEnergyShield &&
            (!l2.phylacteryHasEnergyShield || snap.poeMaxEnergyShield <= 0.0);
        const double mapEsRechargeFactor = std::max(0.1, 1.0 - mapLessEsRecharge / 100.0);
        snap.esRechargeRateMult = std::max(0.1,
            (1.0 + (p.incEsRechargeRatePct + gear.incEsRechargeRatePct + aura.incEsRechargeRatePct) / 100.0) * mapEsRechargeFactor * p.moreEsRechargeRate);
        snap.esRechargeDelayMult = 1.0 / std::max(0.1, 1.0 + (p.fasterEsRechargeStartPct + gear.fasterEsRechargeStartPct) / 100.0);

        // 방어·회피 + Determination/Grace/MoltenShell/BastionCharm + Iron Reflexes / Unwavering Stance
        const double mapArmourFactor = std::max(0.1, 1.0 - mapLessArmour / 100.0);
        aura.moreEvasionMult *= 1.0 + 0.20 * sight;
        const double mapEvasionFactor = std::max(0.1, 1.0 - mapLessEvasion / 100.0);
        const double totalFlatArmour = l1.armour + p.flatArmour + gear.armour + gear.flatArmour +
            aura.flatArmour + cb.flatArmour + l2.moltenShellBonusArmour;
        const double totalFlatEvasion = rules.hit.baseEvasion + l1.evasion + p.flatEvasion + gear.evasion + gear.flatEvasion + aura.flatEvasion;
        const bool onLowLife = !snap.chaosInoculation && l2.lowLife;
        const double lowLifeArmourAndEvasionInc = onLowLife ? p.lowLifeArmourAndEvasionIncPct : 0.0;
        const double totalArmourIncPct = p.incArmourPct + p.incArmourAndEvasionPct +
            gear.incArmourPct + gear.incArmourAndEvasionPct + aura.incArmourPct +
            lowLifeArmourAndEvasionInc + (l2.moving ? 0.0 : p.stationaryArmourIncPct);
        aura.moreArmourMult *= aura.defencesMoreMult;
        aura.moreEvasionMult *= aura.defencesMoreMult;
        const double armourScaleMult = std::max(0.0, 1.0 + totalArmourIncPct / 100.0) * aura.moreArmourMult * mapArmourFactor;
        // PoB's EvasionGainAsArmour uses the source base and the destination scaling,
        // alongside EvasionConvertToArmour in the same resource pass.
        const double baseExtraArmour = p.poe2 ? totalFlatEvasion * p.evasionAsExtraArmourPct / 100.0 : 0.0;
        const double rawArmour = (totalFlatArmour + baseExtraArmour) * std::max(0.0, 1.0 + totalArmourIncPct / 100.0);
        const double lowLifeEvasionInc = onLowLife ? gear.incEvasionOnLowLifePct : 0.0;
        if (p.ironReflexes && p.poe2) {
            snap.armour = (totalFlatArmour + totalFlatEvasion + baseExtraArmour) * armourScaleMult;
            snap.evasion = 0.0;
        } else if (p.ironReflexes) {
            const double convIncPct = p.incArmourPct + p.incEvasionPct + p.incArmourAndEvasionPct +
                gear.incArmourPct + gear.incEvasionPct + gear.incArmourAndEvasionPct + aura.incArmourPct + lowLifeEvasionInc;
            const double convertedEvasion = std::max(0.0, totalFlatEvasion * std::max(0.0, 1.0 + convIncPct / 100.0));
            // 검수 M2 + 6단계 검수 Major 3: PoB Iron Reflexes — 전환 회피에 Grace moreEvasionMult·mapEvasionFactor와 Determination moreArmourMult·mapArmourFactor 모두 곱해짐
            snap.armour = (rawArmour + convertedEvasion * aura.moreEvasionMult * mapEvasionFactor) * aura.moreArmourMult * mapArmourFactor;
            snap.evasion = 0.0;
        } else {
            const double totalEvasionIncPct = p.incEvasionPct + p.incArmourAndEvasionPct +
                gear.incEvasionPct + gear.incArmourAndEvasionPct + lowLifeEvasionInc + lowLifeArmourAndEvasionInc +
                (l2.fullLife ? p.fullLifeEvasionIncPct : 0.0) + (l2.moving ? p.movingEvasionIncPct : 0.0);
            const double rawEvasion = std::max(0.0, totalFlatEvasion * std::max(0.0, 1.0 + totalEvasionIncPct / 100.0));
            snap.armour = rawArmour * aura.moreArmourMult * mapArmourFactor;
            snap.evasion = p.cannotEvade ? 0.0 : (rawEvasion * aura.moreEvasionMult * mapEvasionFactor) *
                std::max(0.0, 1.0 - p.equipment.lessEvasionPct / 100.0);
        }

        // 결정 169: 50% 하한은 활성 회차 셀 안에서 규칙 팩의 상한까지 적용한다.
        constexpr double kMapMaxResistFloor = 50.0;
        const auto& resistance = rules.resistance;
        const double cap = resistance.capPercent;
        const double baseMax = resistance.baseMaxPercent;
        const double maxResistFloor = snap.inActiveMap ? std::min(kMapMaxResistFloor, cap) : 0.0;
        if (p.equipment.copyMaxFireResistance) {
            const double fireOnly = p.maxFireResistBonus - p.equipment.sharedMaxFireResist;
            p.maxColdResistBonus += fireOnly;
            p.maxLightningResistBonus += fireOnly;
        }
        // Adaptive Skin grants each element its own timed bonus, never a fire-only modifier.
        if (p.choiceRules && p.guardNodes.recentElementMaxPct > 0.0) {
            if (l2.recentElementHits & 1u) p.maxFireResistBonus += p.guardNodes.recentElementMaxPct;
            if (l2.recentElementHits & 2u) p.maxColdResistBonus += p.guardNodes.recentElementMaxPct;
            if (l2.recentElementHits & 4u) p.maxLightningResistBonus += p.guardNodes.recentElementMaxPct;
        }
        const double fireShare = (l1.fireResist + p.fireResist - p.equipment.sharedFireResist +
            gear.fireResist + aura.fireResist) * p.equipment.copyFireResistancePct / 100.0;
        p.coldResist += fireShare;
        p.lightningResist += fireShare;
        snap.maxFireResist = std::clamp(baseMax + p.maxFireResistBonus + snap.spirit.bannerResistPct + cb.maxFireResist - mapResPen, maxResistFloor, cap);
        snap.maxColdResist = std::clamp(baseMax + p.maxColdResistBonus + snap.spirit.bannerResistPct + cb.maxColdResist - mapResPen, maxResistFloor, cap);
        snap.maxLightningResist = std::clamp(baseMax + p.maxLightningResistBonus + snap.spirit.bannerResistPct + cb.maxLightningResist - mapResPen, maxResistFloor, cap);
        snap.maxChaosResist = std::clamp(baseMax + p.maxChaosResistBonus - mapResPen, maxResistFloor, cap);

        const std::uint8_t clampedEnd = l1.gemGeneration == 0 ? snap.charges[Index(ChargeKind::Endurance)] : std::uint8_t{};
        const double endDR = clampedEnd * kEndurancePhysAndElemDR;
        const double actPenalty = (snap.exileLevel >= config.act10Level) ? -60.0
                                : (snap.exileLevel >= config.act5Level)  ? -30.0
                                                                         : 0.0;
        snap.fireResist = std::min(snap.maxFireResist,
            l1.fireResist + p.fireResist + gear.fireResist + aura.allElemResist + aura.fireResist + cb.fireResist + actPenalty);
        snap.coldResist = std::min(snap.maxColdResist,
            l1.coldResist + p.coldResist + gear.coldResist + aura.allElemResist + aura.coldResist + cb.coldResist + actPenalty);
        snap.lightningResist = std::min(snap.maxLightningResist,
            l1.lightningResist + p.lightningResist + gear.lightningResist + aura.allElemResist + aura.lightningResist + cb.lightningResist + actPenalty);
        snap.chaosResist = snap.chaosImmune
            ? 100.0
            : std::min(snap.maxChaosResist,
                l1.chaosResist + p.chaosResist + gear.chaosResist + aura.chaosResist + cb.chaosResist + actPenalty);
        if (gen1) {
            snap.gen1ResistsBeforeCharms = {
                l1.fireResist + p.fireResist + gear.fireResist + aura.allElemResist + aura.fireResist + actPenalty,
                l1.coldResist + p.coldResist + gear.coldResist + aura.allElemResist + aura.coldResist + actPenalty,
                l1.lightningResist + p.lightningResist + gear.lightningResist + aura.allElemResist + aura.lightningResist + actPenalty,
                l1.chaosResist + p.chaosResist + gear.chaosResist + aura.chaosResist + actPenalty,
            };
            snap.gen1CannotBeFrozenBeforeCharms = snap.cannotBeFrozen;
            snap.gen1BleedImmuneBeforeCharms = snap.bleedImmune;
            if (ContentFeaturesFor(l1.gemGeneration).charms) {
                snap.gen1CharmActive = !l2.charmBonuses.activeGen1CharmIds.empty();
                ApplyGen1CharmBonuses(snap, l2.charmBonuses);
            }
        }

        snap.physDamageReduction = std::clamp(
            l1.physDamageReduction + p.physDamageReduction + gear.physDamageReduction + aura.physDamageReduction + cb.physDamageReduction + endDR,
            0.0, rules.armour.physicalReductionCapPercent);
        snap.elementalDamageReduction = std::clamp(l1.elementalDamageReduction + endDR, 0.0, 90.0);
        const double defenceAsDeflection = (snap.armour * p.armourAsDeflectionPct +
            snap.evasion * p.evasionAsDeflectionPct) / 100.0;
        const double deflectionInc = p.incDeflectionPct + (l2.moving ? p.movingDeflectionIncPct : 0.0);
        snap.deflectionPerEvasion = p.evasionAsDeflectionPct / 100.0 * std::max(0.0, 1.0 + deflectionInc / 100.0);
        snap.deflectionRating = std::max(0.0, l1.deflectionRating + p.flatDeflection +
            defenceAsDeflection * std::max(0.0, 1.0 + deflectionInc / 100.0));
        snap.deflectReductionBonusPct = p.deflectReductionBonusPct;
        snap.armourAppliesPct = p.armourAppliesPct;

        // Mind Over Matter: Blood Magic/마나 0 빌드에서는 비활성(검수 C4)
        snap.momRatio = (!snap.bloodMagic && snap.poeMaxMana > 0.0)
            ? std::clamp(p.mindOverMatterRatio, 0.0, 1.0)
            : 0.0;
        const double lifeRegenInc = p.incLifeRegenPct + (onLowLife ? p.lowLifeLifeRegenIncPct : 0.0) +
            (l2.moving ? p.movingLifeRegenIncPct : p.stationaryLifeRegenIncPct);
        const double percentLifeRegen = p.percentLifeRegen + (onLowLife ? p.lowLifePercentLifeRegen : 0.0) +
            (l2.moving ? 0.0 : p.stationaryPercentLifeRegen);
        snap.lifeRegenPerSec = std::max(0.0, gear.lifeRegenPerSec + p.flatLifeRegen + snap.poeMaxLife * percentLifeRegen / 100.0) *
            std::max(0.0, 1.0 + lifeRegenInc / 100.0) * std::max(0.0, 1.0 + p.incLifeRecoveryPct / 100.0) *
            (p.arcaneSurgeRegeneratesLife ? arcaneRegen : 1.0);
        snap.incManaRegenPct = gear.incManaRegenPct + p.incManaRegenPct +
            (l2.fullLife ? p.fullLifeManaRegenIncPct : 0.0) + (l2.moving ? p.movingManaRegenIncPct : p.stationaryManaRegenIncPct);
        snap.rageParameters.regenerationPerSecond += snap.spirit.ragePerSecond;
        if (p.manaRegenAppliesToRage) {
            snap.rageParameters.regenerationPerSecond *= std::max(0.0, 1.0 + snap.incManaRegenPct / 100.0);
        }
        snap.manaRecoveryMult = std::max(0.0, 1.0 + p.incManaRecoveryPct / 100.0) * p.manaRecoveryMult;
        if (p.poe2) {
            const double regen = std::max(0.0, 1.0 + snap.incManaRegenPct / 100.0) * snap.manaRecoveryMult *
                (p.arcaneSurgeRegeneratesLife ? 1.0 : arcaneRegen);
            snap.nativeManaRegenMult = p.noInherentManaRegen ? 0.0 : regen;
            if (p.equipment.manaFromLifePct && !snap.bloodMagic) {
                // PassiveRuntime::Tick already recovers percentManaRegen from remnants.
                snap.manaRegenPerSec = std::max(0.0, gear.manaRegenPerSec + p.flatManaRegen +
                    snap.poeMaxLife * p.equipment.manaFromLifePct / 100.0) * regen;
            }
        } else {
            snap.manaRegenPerSec = std::max(0.0, gear.manaRegenPerSec + p.flatManaRegen +
                snap.poeMaxMana * p.percentManaRegen / 100.0);
        }
        snap.armourMovementPenaltyPct = p.ignoreArmourMovementPenalties > 0 ? 0.0 : p.armourMovementPenaltyPct;
        snap.incMovementSpeedPct = gear.incMovementSpeedPct + aura.incMovementSpeedPct + p.incMovementSpeedPct +
            (gear.isDualWielding ? p.incDualWieldMovementSpeedPct : 0.0) +
            ((useGen1Gear ? snap.gen1CharmActive : cb.activeMask != 0) ? p.incCharmMovementSpeedPct : 0.0);
        snap.incSprintingMovementSpeedPct = p.incSprintingMovementSpeedPct;
        snap.incEsMovementSpeedPct = p.incEsMovementSpeedPct;
        snap.penetrationPct = p.penetrationPct;
        snap.attackElementalPenetrationPct = p.attackElementalPenetrationPct;

        // 5단계(N-1): 패시브 상태이상 유발 확률 집계
        snap.igniteChancePct = std::clamp(p.igniteChancePct, 0.0, 100.0);
        snap.freezeChancePct = std::clamp(p.freezeChancePct, 0.0, 100.0);
        snap.shockChancePct = std::clamp(p.shockChancePct, 0.0, 100.0);
        snap.bleedChancePct = std::clamp(p.bleedChancePct, 0.0, 100.0);
        snap.poisonChancePct = std::clamp(p.poisonChancePct, 0.0, 100.0);
        snap.attackIgniteChancePct = std::clamp(p.attackIgniteChancePct, 0.0, 100.0);
        snap.attackBleedChancePct = std::clamp(p.attackBleedChancePct, 0.0, 100.0);
        snap.attackPoisonChancePct = std::clamp(p.attackPoisonChancePct, 0.0, 100.0);
        snap.spellPoisonChancePct = std::clamp(p.spellPoisonChancePct, 0.0, 100.0);

        // 발동 젬이 어떤 공격 칸에 연결되어 있는지 먼저 수집(세대 0 전용, 결정 131: 공격 1칸당 발동 젬 최대 1개)
        std::array<double, kSkillSlotCount> attackExtraManaMult{};
        std::array<bool, kSkillSlotCount> attackHasTrigger{};
        std::array<bool, kSkillSlotCount> triggerLinkAccepted{};
        if (l1.gemGeneration == 0) {
            for (std::size_t i = 0; i < kSkillSlotCount; ++i) {
                const auto& slot = l1.slots[i];
                if (!slot.occupied) continue;
                if (l1.enforceGemReadiness && !GemForms::AllowsExecution(l1.gemGeneration, slot.gem.gemId)) continue;
                const auto* def = pack.FindGem(slot.gem.gemId, l1.gemGeneration);
                if (!def || def->kind != GemKind::Trigger) continue;
                const auto* trigLv = def->GetLevel(slot.gem.level);
                if (config.enforceGemRequirements && (!trigLv || !MeetsGemRequirements(*trigLv, snap))) {
                    continue;
                }
                if (slot.linkedAttackSlot >= 0 && static_cast<std::size_t>(slot.linkedAttackSlot) < kSkillSlotCount) {
                    const auto targetIdx = static_cast<std::size_t>(slot.linkedAttackSlot);
                    const auto& atkSlot = l1.slots[targetIdx];
                    if (!attackHasTrigger[targetIdx] &&
                        atkSlot.occupied &&
                        pack.CanTriggerLinkAttack(slot.gem.gemId, atkSlot.gem.gemId, l1.gemGeneration)) {
                        attackHasTrigger[targetIdx] = true;
                        triggerLinkAccepted[i] = true;
                        if (trigLv) {
                            attackExtraManaMult[targetIdx] += trigLv->manaMultiplier;
                        }
                    }
                }
            }
        }

        // 9칸 슬롯 및 발동 젬 안 주문 젬 스탯 집계
        for (std::size_t i = 0; i < kSkillSlotCount; ++i) {
            const auto& slot = l1.slots[i];
            if (!slot.occupied) continue;

            if (l1.enforceGemReadiness && !GemForms::AllowsExecution(l1.gemGeneration, slot.gem.gemId)) continue;
            const auto* def = pack.FindGem(slot.gem.gemId, l1.gemGeneration, snap.SkillQuality(slot.gem.quality));
            if (!def) continue;

            auto computeHeldSkill = [&] {
                const auto* held = ResolveHeldSkill(slot.gem, pack, snap,
                    config.enforceGemRequirements, l1.enforceGemReadiness);
                if (!held) return;
                // Keep its own sockets for removal. Only the temporary copy borrows the parent's supports.
                GemInstance child = *held;
                for (const auto& linked : slot.gem.socketedGems)
                    if (linked.instanceId != child.instanceId) child.socketedGems.push_back(linked);
                child.socketCount = slot.gem.socketCount;
                std::unordered_set<std::string> tags;
                for (const auto& hidden : def->additionalEffects) {
                    if (hidden.isSupport) tags.insert(hidden.addSkillTypes.begin(), hidden.addSkillTypes.end());
                }
                auto computed = ComputeSingleSkill(child, pack, config, features, l1, l2, snap, p, gear, aura,
                    armourScaleMult, 0.0, 0.0, true, 0.0, false, tags.empty() ? nullptr : &tags);
                if (!computed.gemId.empty() && (!config.enforceGemRequirements || computed.requirementMet))
                    snap.triggeredSpellStats.emplace(child.instanceId, std::move(computed));
            };
            if (l1.gemGeneration == 1 && def->kind == GemKind::Trigger && GemForms::HoldsSkillGem(def->id)) {
                // Apply only supports compatible with the parent to its own area, duration and reservation.
                const bool active = (snap.effectiveActiveAuraMask & (1u << i)) != 0;
                snap.slotStats[i] = ComputeSingleSkill(slot.gem, pack, config, features, l1, l2, snap, p, gear, aura,
                    armourScaleMult, 0.0, 0.0, false, 0.0, active);
                if (active) computeHeldSkill();
                continue;
            }
            if (def->kind == GemKind::Trigger) {
                snap.slotStats[i].gemInstanceId = slot.gem.instanceId;
                snap.slotStats[i].gemId = slot.gem.gemId;
                snap.slotStats[i].kind = GemKind::Trigger;
                const auto level = def->CalculationLevel(slot.gem.level, snap.requiredAttributeSkillLevels);
                snap.slotStats[i].level = level;
                if (const auto* natural = def->GetLevel(slot.gem.level)) {
                    const auto* trigLv = level == slot.gem.level ? natural : def->GetCalculationRow(level);
                    if (!trigLv) continue;
                    snap.slotStats[i].requirementMet = MeetsGemRequirements(*natural, snap);
                    snap.slotStats[i].spiritCost = ComputeGemSpiritCost(
                        slot.gem, *def, *trigLv, pack, p, snap,
                        config.enforceGemRequirements, l1.gemGeneration, l1.enforceGemReadiness);
                    snap.slotStats[i].auraActive = (snap.effectiveActiveAuraMask & (1u << i)) != 0;
                }
                if (!triggerLinkAccepted[i]) {
                    continue;
                }
                const auto* trigEffLv = def->GetTriggeredLevel(slot.gem.level);
                const double spellManaMult = trigEffLv ? trigEffLv->manaMultiplier : 20.0;
                const double spellMoreDmg = trigEffLv ? trigEffLv->GetStat("support_cast_on_crit_spell_damage_+%_final", 0.0) : 0.0;
                const double trigCooldown = trigEffLv ? trigEffLv->cooldown : 0.15;

                std::unordered_set<std::string> trigAddedTypes(
                    def->triggeredAddSkillTypes.begin(),
                    def->triggeredAddSkillTypes.end());

                const std::size_t maxSpellSockets = std::min<std::size_t>(
                    slot.gem.socketedGems.size(),
                    slot.gem.socketCount);
                for (std::size_t s = 0; s < maxSpellSockets; ++s) {
                    const auto& spellInst = slot.gem.socketedGems[s];
                    if (!pack.CanTriggerSocketSpell(slot.gem.gemId, spellInst.gemId, l1.gemGeneration)) {
                        continue;
                    }
                    auto computed = ComputeSingleSkill(
                        spellInst,
                        pack,
                        config,
                        features,
                        l1,
                        l2,
                        snap,
                        p,
                        gear,
                        aura,
                        armourScaleMult,
                        spellManaMult,
                        spellMoreDmg,
                        true,
                        trigCooldown,
                        false,
                        trigAddedTypes.empty() ? nullptr : &trigAddedTypes);
                    snap.triggeredSpellStats[spellInst.instanceId] = std::move(computed);
                }
            } else {
                const bool isSlotAuraOn = (snap.effectiveActiveAuraMask & static_cast<std::uint16_t>(1u << i)) != 0;
                snap.slotStats[i] = ComputeSingleSkill(
                    slot.gem,
                    pack,
                    config,
                    features,
                    l1,
                    l2,
                    snap,
                    p,
                    gear,
                    aura,
                    armourScaleMult,
                    attackExtraManaMult[i],
                    0.0,
                    false,
                    0.0,
                    isSlotAuraOn);
                if (isSlotAuraOn && l1.gemGeneration == 1) {
                    const auto& applied = snap.slotStats[i].supportDamage;
                    if (def->id == "gem.SiphonElements") {
                        snap.spirit.siphonExtraChancePct = applied.additionalRemnantChancePct;
                        snap.spirit.siphonRangeIncPct = applied.remnantPickupRangeIncPct;
                    } else if (def->id == "gem.ManaRemnants") {
                        snap.spirit.remnant.extraChancePct = applied.additionalRemnantChancePct;
                        snap.spirit.remnant.rangeIncPct = applied.remnantPickupRangeIncPct;
                    } else if (def->id == "gem.ScavengedPlating") {
                        snap.spirit.plating.seconds *= snap.skillDurationMultiplier * applied.durationMult;
                    } else if (def->id == "gem.Convalescence") {
                        snap.spirit.recovery.seconds *= snap.skillDurationMultiplier * applied.durationMult;
                    }
                }
                if (l1.gemGeneration == 1 && def->id == "gem.Pounce" &&
                    (!config.enforceGemRequirements || snap.slotStats[i].requirementMet)) computeHeldSkill();
            }
        }

        return result;
    }

    void ApplyGen1CharmBonuses(StatSnapshot& snap, const CharmActiveBonuses& bonuses)
    {
        const auto& base = snap.gen1ResistsBeforeCharms;
        snap.fireResist = std::min(snap.maxFireResist, base[0] + bonuses.fireResist);
        const double sharedFire = bonuses.fireResist * snap.passiveAilments.equipment.copyFireResistancePct / 100.0;
        snap.coldResist = std::min(snap.maxColdResist, base[1] + bonuses.coldResist + sharedFire);
        snap.lightningResist = std::min(snap.maxLightningResist, base[2] + bonuses.lightningResist + sharedFire);
        snap.chaosResist = snap.chaosImmune ? 100.0 : std::min(snap.maxChaosResist, base[3] + bonuses.chaosResist);
        snap.cannotBeFrozen = snap.gen1CannotBeFrozenBeforeCharms || bonuses.freezeImmune;
        snap.bleedImmune = snap.gen1BleedImmuneBeforeCharms || bonuses.bleedImmune;
        snap.poisonImmune = bonuses.poisonImmune;
        snap.igniteImmune = bonuses.igniteImmune;
        snap.shockImmune = bonuses.shockImmune;
        snap.cannotBeStunned = bonuses.cannotBeStunned;
        snap.ignoreSlows = bonuses.ignoreSlows;
        snap.itemRarityPct += bonuses.itemRarityPct - snap.gen1CharmItemRarityPct;
        snap.gen1CharmItemRarityPct = bonuses.itemRarityPct;
    }
}
