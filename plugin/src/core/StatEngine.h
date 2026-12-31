#pragma once

#include "core/CharmSystem.h"
#include "core/ContentFeatures.h"
#include "core/DataPack.h"
#include "core/EvasiveBuffs.h"
#include "core/GrantedSkills.h"
#include "core/ItemTypes.h"
#include "core/MapTypes.h"
#include "core/PassiveStatParser.h"
#include "core/Rage.h"
#include "core/SpiritSkills.h"
#include "core/SkillBuffs.h"
#include "core/Types.h"
#include "core/Warcries.h"
#include "core/WeaponClass.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace SkyrimPoE::Core
{
    class EnergyShieldPool;
    struct ActorAilmentState;

    // 층 ①: 장비·패시브·젬·레벨 등 정적 입력(결정 117)
    struct Layer1Input
    {
        std::uint32_t exileLevel = 1;
        std::string className;  // Compatibility for callers supplying a standalone stat input.
        std::optional<ClassBase> treeClass;
        std::array<SkillSlot, kSkillSlotCount> slots{};

        // 향후 3~4단계에서 패시브·장비가 채워 넣는 정적 합산치(2단계 기본값 0)
        double flatLife = 0.0;
        double incLifePct = 0.0;
        double flatMana = 0.0;
        double incManaPct = 0.0;
        double flatEnergyShield = 0.0;
        double incEnergyShieldPct = 0.0;
        double armour = 0.0;
        double evasion = 0.0;
        double fireResist = 0.0;
        double coldResist = 0.0;
        double lightningResist = 0.0;
        double chaosResist = 0.0;
        double physDamageReduction = 0.0;
        double elementalDamageReduction = 0.0;  // PoE 3.30 인내 충전: 원소 피해 감소(+4%/충전, 저항 상한과 별도 곱연산)
        double attackBlockChance = 0.0;
        double spellBlockChance = 0.0;
        double attackBlockMaxBonusPct = 0.0;
        double spellBlockMaxBonusPct = 0.0;
        double deflectionRating = 0.0;
        double baseWeaponPhysicalMin = 10.0;
        double baseWeaponPhysicalMax = 18.0;
        double baseWeaponCritChancePct = 5.0;
        double incAttackSpeedPct = 0.0;
        double incCritChancePct = 0.0;
        bool bloodMagic = false;

        // 3단계: 패시브 트리 전체에서 집계된 정적 스탯·키스톤 합산치
        PassiveStatTotals passives{};
        std::vector<GrantedSkillPlan> grantedSkills;

        // 4~5단계(결정 156, 162): 논리 10칸 장착 장비 입력(8 물리 + 가상 반지2·벨트)
        std::array<EquippedSlotInput, kEquipSlotCount> equippedGear{};
        std::array<PassiveStatTotals, kEquipSlotCount> gen1GearPassives{};
        std::array<WeaponLocalStats, kEquipSlotCount> gen1WeaponLocal{};
        std::string mainWeaponTag;
        std::string offWeaponTag;  // 쌍수일 때 왼손 무기의 같은 태그

        // 5단계(결정 161, 164): 패시브 주얼 소켓(고정점 루프 진입 전 선합산), 오라 토글, 보스 이정표 달성 수
        std::vector<ItemStatTotals> socketedJewelStats;
        // The live player pool outlives the stat engine input. Only set while the Phylactery is allocated.
        const EnergyShieldPool* phylacteryEnergyShield = nullptr;
        // 주무기의 PoE2 무기 이름(WeaponClass). 있으면 무기를 요구하는 예약 젬(전령)은 이 무기로 쓸 수 있을 때만 켜진다. 없으면 보지 않는다.
        std::optional<std::unordered_set<std::string>> mainHandPoeTypes;
        bool wieldingAxe = false;
        std::uint16_t activeAuraMask = 0;         // bit i = 스킬 칸 i의 오라/전령 ON 요청
        std::uint32_t achievementMask = 0;
        std::uint32_t gemGeneration = 0;
        bool enforceGemReadiness = true;          // 기본 true(런타임 준비 상태 관문 유지); 단위 시험이 미준비 세대 1 젬의 순수 계산을 검증할 때만 false
    };

    // 층 ②: 충전·버프·이동·생명력 비율·참·헤드헌터·가드·활성 지도 상태 입력(결정 117, 166)
    struct Layer2Input
    {
        PassiveObservations passiveConditions;
        TotemPresence totems{};
        unsigned recentElementHits{};
        bool moving = false;
        bool lowLife = false;
        bool fullLife = false;
        bool mainHandOneHandedMartial = false;
        bool offHandOccupied = false;
        bool elementalOverloadActive = false;  // 최근 8초 이내 치명타 적중 시 활성(원소 피해 40% 증폭)
        bool phylacteryHasEnergyShield = false;
        PerCharge<std::uint8_t> charges{};
        std::uint16_t rage = 0;
        unsigned nearbyBlades = 0;
        double flameChaosPct = 0.0;
        std::uint8_t flameStacks = 0;

        // 5단계 동적 버프
        CharmActiveBonuses charmBonuses{};
        std::uint16_t headhunterModMask = 0;   // 레어 몬스터로부터 훔친 속성 비트마스크(최대 60초)
        double moltenShellBonusArmour = 0.0;   // 용암 방패 활성 중 고정 방어도 보너스

        // 결정 169: 플레이어의 활성 회차 셀 소속과 플레이어 쪽 지도 불이익을 위한 어픽스 요약
        bool inActiveMap = false;
        MapModSummary activeMapMods{};

        WindDancerBonus windDancer{};
        SkillBuffs skillBuffs{};  // 순풍, 전쟁 깃발, 영혼 공물, 저격수의 징표
    };

    struct PoeSkillCosts
    {
        double mana = 0.0;
        double life = 0.0;
    };

    [[nodiscard]] PoeSkillCosts ComputePoe2SkillCosts(double baseManaCost, double flatManaCostDelta,
        const PassiveStatTotals& passives, bool isAttack, bool isSpell, bool bloodMagic,
        bool phylacteryWithoutEnergyShield = false, bool isMark = false, bool isChannelling = false,
        double finalCostFactor = 1.0) noexcept;

    // PoB Modules/Common.lua:648-654 round(val) / round(val, dec)
    [[nodiscard]] double PobRound(double value) noexcept;
    [[nodiscard]] double PobFloorSupportManaMultiplier(double value) noexcept;
    [[nodiscard]] double PobRoundDec(double value, int decimals) noexcept;
    // PoB Modules/CalcOffence.lua:161-163 calcRadius(baseRadius, areaMod)
    [[nodiscard]] double PobCalcRadius(double baseRadius, double areaMod) noexcept;
    // PoB Modules/CalcOffence.lua:4193-4195 calcPenResist(resist, pen, minPen)
    [[nodiscard]] double PobPenetrationEffectiveResist(
        double enemyResist, double penetrationPct, double minPen = 0.0) noexcept;

    // 세대 1(PoE2) 보조 젬 1건의 해석된 효과(StatEngine 계산과 단위 시험 공용)
    struct SupportDamage
    {
        double gainAsPhysicalPct = 0.0;
        double elementalMult = 1.0;
        double linkedDamageIncPct{}, linkedSpeedIncPct{}, linkedCritIncPct{};
        double frenzyFirePct{}, frenzyColdPct{}, frenzyLightningPct{};
        double attackSpeedIncPct{}, cooldownRecoveryIncPct{}, closeCombatPct{};
        double finalCostFactor{ 1.0 };
        double rageMeleeHit{}, attackSpeedBelowMaxRagePct{}, ancestralStrikeIntervalSec{};
        double remnantPickupRangeIncPct{}, additionalRemnantChancePct{};
        double deadlyHeraldMult{ 1.0 };
        double durationMult = 1.0;
        // A projected archer stays at the sprint origin even as the player moves.
        std::optional<std::array<float, 3>> closeCombatOrigin;
        [[nodiscard]] double CloseCombatMultiplier(double metres) const noexcept;
        void ApplyCloseCombat(double metres, DamagePacket& hit, DamagePacket& ailments) const noexcept;
        void Include(const GemLevelData& level) noexcept;
        [[nodiscard]] bool Active() const noexcept { return closeCombatPct != 0.0 || gainAsPhysicalPct != 0.0 || elementalMult != 1.0 || linkedDamageIncPct != 0.0 ||
            linkedSpeedIncPct != 0.0 || linkedCritIncPct != 0.0 || frenzyFirePct != 0.0 || frenzyColdPct != 0.0 || frenzyLightningPct != 0.0; }
        [[nodiscard]] double Factor(DamageType type) const noexcept
        {
            return type == DamageType::Fire || type == DamageType::Cold || type == DamageType::Lightning
                ? elementalMult : 1.0;
        }
    };

    struct Gen1SupportEffectSummary
    {
        double poisonChancePct = 0.0;
        HeavyStunCharges heavyStunCharges;
        bool projectilesFork = false;
        double forkedProjectileDamageMorePct = 0.0;
        double afterChainDamageMult = 1.0;
        double forkedProjectileDamageMult = 1.0;

        std::int32_t additionalChains = 0;
        double hitDamageMorePct = 0.0;
        double hitDamageMult = 1.0;

        double pierceChancePct = 0.0;
        double pierceCount = 0.0;
        double piercedEnemyDamageMorePct = 0.0;
        double piercedEnemyDamageMult = 1.0;

        std::int32_t additionalProjectiles = 0;
        double damageMorePct = 0.0;
        double damageMult = 1.0;
        double skillSpeedMorePct = 0.0;
        double skillSpeedMult = 1.0;

        std::int32_t echoCascades = 0;
        double echoedAreaOfEffectIncPct = 0.0;
        double castSpeedMorePct = 0.0;
        double castSpeedMult = 1.0;

        bool isSealedSkill = false;
        std::int32_t maxSeals = 0;
        double sealGainIntervalPctOfCastTime = 0.0;
        std::int32_t repeatsPerBrokenSeal = 0;
        double repeatUseDamageMorePct = 0.0;
        double repeatUseDamageMult = 1.0;

        bool cannotCrit = false;
        double spellHitDamageMorePct = 0.0;
        double spellHitDamageMult = 1.0;

        double areaOfEffectIncPct = 0.0;
        double areaOfEffectMorePct = 0.0;
        double areaOfEffectMult = 1.0;
        double areaDamageMorePct = 0.0;
        double areaDamageMult = 1.0;

        double critChanceMorePct = 0.0;
        double critChanceMult = 1.0;
        double critDamageBonusMorePct = 0.0;
        double critDamageBonusMult = 1.0;

        DamageTypeValues penetrationPct{};
        double castSpeedIncPct = 0.0;
    };

    [[nodiscard]] Gen1SupportEffectSummary SummarizeGen1SupportEffect(const GemLevelData& supportLevel) noexcept;

    // Bonus as an additive increase on the pre-increase damage, clamped only after summing.
    [[nodiscard]] inline double HitIncreaseDelta(double increasedPct, double bonusPct) noexcept
    {
        const double base = 1.0 + increasedPct / 100.0;
        return std::max(0.0, base + bonusPct / 100.0) - std::max(0.0, base);
    }

    struct TargetAilmentHitDamage
    {
        DamagePacket basis;  // Converted and gained damage after more multipliers, before increases.
        DamageTypeValues increasedPct{};
        double againstElementalAilmentsPct = 0.0;
        double againstAnyAilmentsPct = 0.0;
        double againstIgnitedPct = 0.0;
        double againstBurningPct = 0.0;
        double againstFrozenPct = 0.0;
        double againstChilledMorePct = 0.0;  // active_skill_damage_+%_final_vs_chilled_enemies(적중 피해만 증폭)
        double projectileHitDamagePerPiercePct = 0.0;
        double openingBlowDamageIncPct = 0.0;
        double openingLife = 0.0;
        [[nodiscard]] bool NeedsOpening(double criticalIncrease) const noexcept
        {
            return openingBlowDamageIncPct != 0.0 || openingLife != 0.0 || criticalIncrease != 0.0;
        }
        double piercedEnemies = 0.0;  // 이 적중 전에 관통한 적의 수. 합쳐진 적중은 피해로 가중한 평균
        std::shared_ptr<const ConditionalPassives> conditional;
        bool isAttack = false;
        bool isProjectile = false;
        bool isMace = false;
        bool isMelee = false;

        // A delayed slam repeats the pre-target damage. Preserve the additive delta separately
        // so its victims never inherit the first target's life, ailments or armour state.
        [[nodiscard]] double AftershockOpeningExtra() const noexcept
        {
            if (!isMelee || openingBlowDamageIncPct == 0.0) return 0.0;
            double extra = 0.0;
            for (std::size_t i = 0; i < basis.byType.size(); ++i)
                extra += basis.byType[i].Average() * HitIncreaseDelta(increasedPct[i], openingBlowDamageIncPct);
            return extra;
        }

        [[nodiscard]] double PierceHitIncrease() const noexcept
        {
            return isProjectile ? projectileHitDamagePerPiercePct * piercedEnemies : 0.0;
        }

        [[nodiscard]] bool HasModifiers() const noexcept
        {
            return againstElementalAilmentsPct != 0.0 || againstAnyAilmentsPct != 0.0 ||
                againstIgnitedPct != 0.0 || againstBurningPct != 0.0 || againstFrozenPct != 0.0 ||
                againstChilledMorePct != 0.0 ||
                PierceHitIncrease() != 0.0 || openingBlowDamageIncPct != 0.0 || conditional;
        }
    };

    struct SkillDamageSource
    {
        std::uint32_t statSetIndex = 1;
        DamageSourceRole role = DamageSourceRole::Primary;
        std::string label;
        std::string condition;

        DamagePacket baseDamage;           // statSet 원천 기본 피해(보조·패시브 반영 전)
        DamagePacket hitDamage;            // 최종 적중 피해(패시브·Archmage·무조건 MORE 정확곱)
        DamagePacket pobRoundedHitDamage;  // PoB 2자리 반올림 배율 + PoB 정수 반올림 적중 피해
        DamagePacket repeatHitDamage;      // 봉인(Unleash) 반복 시전 피해(isSealedSkill일 때)
        TargetAilmentHitDamage targetAilmentHitDamage;

        double damageMoreMult = 1.0;       // 무조건 피해 MORE 배율(PoB 2자리 반올림)
        double exactDamageMoreMult = 1.0;  // 무조건 피해 MORE 정확 배율

        double baseCritChancePct = 0.0;
        double baseCastTimeSec = 0.0;
        double castTimeSec = 0.0;

        bool isProjectile = false;
        std::uint8_t projectileCount = 0;
        bool numberOfProjectilesCannotBeModified = false;
        std::uint8_t chainCount = 0;
        bool alwaysPierce = false;
        std::uint8_t pierceCount = 0;      // alwaysPierce면 100, 아니면 관통 횟수 합

        bool isAreaDamage = false;
        double baseRadiusPoe = 0.0;        // PoE2 거리 단위
        double baseRadiusSkyrim = 0.0;     // 스카이림 거리 단위(×10, 결정 284)
        double areaOfEffectMod = 1.0;      // PoB 2자리 반올림 AoE 배율
        double exactAreaOfEffectMod = 1.0; // AoE 배율 정확값
        double radiusPoe = 0.0;            // 보조 반영 뒤 반경(PoE2 단위)
        double radiusSkyrim = 0.0;         // 보조 반영 뒤 반경(스카이림 단위)
        double echoedAreaOfEffectMod = 1.0;// 메아리 AoE 배율(PoB 2자리 반올림)
        double echoedRadiusPoe = 0.0;      // 메아리 반경(PoE2 단위)
        double echoedRadiusSkyrim = 0.0;   // 메아리 반경(스카이림 단위)

        double maxRangePoe = 0.0;
        double maxRangeSkyrim = 0.0;
        std::uint32_t durationMs = 0;
        std::uint32_t hitFrequencyMs = 0;

        double chillEffectMorePct = 0.0;
        double freezeBuildupMorePct = 0.0;
        double shockChanceMorePct = 0.0;
        double shockEffectIncPct = 0.0;

        bool globalKnockback = false;
        double knockbackMorePctAtMinDist = 0.0;
        double knockbackMorePctAtMaxDist = 0.0;
        double knockbackDistanceLimitPoe = 0.0;
        double knockbackDistanceLimitSkyrim = 0.0;

        double mortarMinDistancePoe = 0.0;
        double mortarMinDistanceSkyrim = 0.0;
        double mortarMaxDistancePoe = 0.0;
        double mortarMaxDistanceSkyrim = 0.0;

        bool neverFreezeOrChill = false;
        bool neverFreeze = false;
        bool neverShock = false;
        bool neverIgnite = false;
        bool randomProjectileDirection = false;
        bool projectilesNova = false;        // projectiles_nova: 투사체를 원형으로 고르게 쏨
        bool leavesChilledGround = false;    // 이 피해원의 범위에 durationMs 동안 얼음 지대를 남김
        double igniteChanceMorePct = 0.0;    // active_skill_ignite_chance_+%_final
    };

    // 스킬이 소모하는 원소 주입과 그때만 생기는 효과. damageSources와 섞지 않아 주입이 없는 시전의 값은 그대로다.
    struct SkillInfusion
    {
        InfusionKind kind = InfusionKind::Fire;
        std::vector<SkillDamageSource> sources;
        double damageMorePct = 0.0;             // 아크
        std::uint8_t additionalChains = 0;      // 아크
        double keepChancePct = 0.0;             // chance_to_not_consume_infusion_%
        double pathGroundIntervalSec = 0.0;     // 구형 번개
        double speedChangePctPerSecond = 0.0;   // 구형 번개(음수면 느려짐)
        std::uint8_t lodgedExplosionChunks = 0; // 서리 화살침
    };

    // 적에게 걸린 원소 상태 이상을 소모해 터지는 스킬(돌발)의 규칙. 이 값이 있으면 조준점이 아니라 대상에게서 터진다.
    struct AilmentBlast
    {
        double spreadDelaySec = 0.0;       // snap_proliferation_base_delay_ms
        double spreadDelayRangeSec = 0.0;  // snap_proliferation_delay_range_ms
        std::uint8_t maximumDepth = 1;     // snap_maximum_proliferation_depth. 1이면 번지지 않는다.
        double extraRemnantChancePct = 0.0;  // chance_%_to_spawn_another_infusion_remnant (품질)
        double frostboltRadiusSkyrim = 0.0;        // 서리 구체를 터뜨릴 때의 반경
        double echoedFrostboltRadiusSkyrim = 0.0;
    };

    // Damage already includes the unconditional critical multiplier. At impact only
    // replace its bonus term, keeping the attack/cast roll shared across targets.
    struct TargetCriticalBonus
    {
        double stunnedPct = 0.0;
        double bleedingPct = 0.0;
        double lowLifePct = 0.0;
        double fullyBrokenPct = 0.0;
        double baseBonusPct = 0.0;
        double increasedPct = 0.0;
        double openingPct = 0.0;
        double markEffect = 0.0;  // 징표 효과의 배율. 걸린 징표가 없으면 0

        [[nodiscard]] static TargetCriticalBonus From(const PassiveStatTotals& p,
            double baseBonus, double increased, double more = 1.0) noexcept;
        [[nodiscard]] bool Active() const noexcept { return baseBonusPct > 0.0; }
        // markPct: 이 적에게 걸린 징표의 값. 치명타 피해 보너스에 증가 없이 더한다.
        [[nodiscard]] double Factor(bool staggered, const PassiveFlags& target, const ActorAilmentState* state, double markPct = 0.0) const noexcept;
    };

    // 사전 계산된 스킬 1건의 집계 스탯(불변 사본 내부)
    struct ComputedSkillStats
    {
        // 검의 첫 적중은 엔진 무기 피해를 쓴다. 연결한 보조만 그 피해에 한 번 곱한다.
        double swordPhysicalMult = 1.0, swordHitMult = 1.0, swordSpeedMult = 1.0;
        double supportPoisonChancePct = 0.0;
        HeavyStunCharges supportHeavyStunCharges;
        SupportDamage supportDamage;
        WarcryGainBasis warcryGain;
        std::uint64_t gemInstanceId = 0;
        double gloryCost = 0.0;
        std::string gemId;
        GemKind kind = GemKind::Unknown;
        std::uint8_t level = 1;
        bool isTriggered = false;

        DamagePacket baseHitDamage;
        TargetAilmentHitDamage targetAilmentHitDamage;
        // A single activation selects the packet for every target and both hands.
        // Keep the three pre-target bases together for late conversion and extra damage.
        struct AttackPacket
        {
            DamagePacket damage;
            TargetAilmentHitDamage conditions;
            WarcryGainBasis gain;
        };
        std::shared_ptr<const AttackPacket> ancestralHit, avatarHit;
        [[nodiscard]] AttackPacket AttackDamage(bool ancestral, bool avatarFire) const noexcept
        {
            if (avatarFire && avatarHit) return *avatarHit;
            if (ancestral && ancestralHit) return *ancestralHit;
            return { baseHitDamage, targetAilmentHitDamage, warcryGain };
        }
        double attackSpeedMult = 1.0;        // 사이클론 기본 배율(0.5 팩 3.0, 1.0 팩 3.3) × 보조/충전 배율
        double castSpeedMult = 1.0;          // 주문 시전 속도 배율(패시브 시전 속도 + 격분 충전 + 주문 메아리)
        double baseCritChancePct = 5.0;      // 무기 또는 주문 기본 치명타 + 추가 기본 치명타
        double critChanceIncPct = 0.0;       // 치명타 확률 증가 합
        double critMultiplierPct = 100.0;    // 치명타 피해 배율(%)
        TargetCriticalBonus targetCritical;
        double supportAreaDamageMult = 1.0;
        double areaMult = 1.0;               // 반경 배율: sqrt((1 + area_inc/100) * more)
        double channelBaseSpeed = 0.0;     // 0은 회당 비용, 양수는 공속 보정 전의 초당 비용을 사용
        bool bothWeaponsHit = false;       // 한 바퀴에 두 무기가 따로 때림. 피해는 두 무기의 평균이라 두 번 때리면 합이 맞는다
        [[nodiscard]] bool CostPerSecond() const noexcept { return channelBaseSpeed > 0.0; }
        double poeManaCost = 0.0;            // PoE 단위 스킬 비용
        double poeLifeCost = 0.0;
        double manaPercentPerMinute{}, lifePercentPerMinute{};  // each uses its own maximum
        double cooldownSec = 0.0;            // 쿨다운(초)
        bool dealNoElemental = false;
        bool dealNoChaos = false;
        bool dealNoDamage = false;
        bool archmageApplied = false;
        bool requirementMet = true;  // 4단계: 젬 레벨·능력치 요구치 충족 여부(검수 C3)

        // 5단계: 정신력·투사체·연쇄·분기·관통·반복·상태이상·가드 필드
        std::uint32_t spiritCost = 0;
        bool auraActive = false;
        std::uint8_t projectileCount = 1;
        std::uint8_t chainCount = 0;
        bool forkEnabled = false;
        std::uint8_t pierceCount = 0;
        bool alwaysPierce = false;
        std::uint8_t spellRepeatCount = 0;
        double projectilePierceChancePct = 0.0;
        std::array<double, 16> additionalSpellProjectilesChancePct{};
        double additionalProjectileChancePct = 0.0;
        double additionalChainChancePct = 0.0;
        double additionalForkProjectileChancePct = 0.0;
        double projectileSpeedMult = 1.0;
        ProjectileProximity projectileProximity = ProjectileProximity::None;
        double projectileAilmentChanceIncPct = 0.0;
        double igniteChancePct = 0.0;
        double arcRemainingChainMorePct = 0.0;
        double moltenShellFlatArmour = 0.0;
        double moltenShellAbsorbPct = 75.0;
        double moltenShellAbsorbCapPoe = 0.0;
        double moltenShellDurationSec = 3.0;
        double moltenShellReflectPct = 100.0;

        // P4b-2: 세대 1(PoE2) 주문·보조 계산 결과
        double baseCastTimeSec = 0.0;
        double castTimeSec = 0.0;
        double exactCastSpeedMult = 1.0;
        double exactCastTimeSec = 0.0;

        bool cannotCrit = false;
        double critChanceMoreMult = 1.0;
        double critDamageBonusMoreMult = 1.0;
        double baseCritDamageBonusPct = 100.0;

        double areaOfEffectMod = 1.0;
        double exactAreaOfEffectMod = 1.0;
        double ancestralAreaOfEffectMod = 1.0;
        double aftershockAreaMod = 1.0, ancestralAftershockAreaMod = 1.0;
        [[nodiscard]] double AftershockAreaMod(bool ancestral) const noexcept
        {
            return ancestral ? ancestralAftershockAreaMod : aftershockAreaMod;
        }

        // 스킬별 원소 관통(저항 감소 %, 스냅숏 전역 관통과 별도)
        bool elementalPenetration = false;
        DamageTypeValues penetrationPct{};

        // 적중 시점 조건부 배율(기본 피해에 미리 곱하지 않음)
        std::uint8_t forkCountMax = 0;
        double forkedProjectileDamageMorePct = 0.0;
        double afterChainDamageMult = 1.0;
        double forkedProjectileDamageMult = 1.0;
        double supportPierceChancePct = 0.0;
        double piercedEnemyDamageMorePct = 0.0;
        double piercedEnemyDamageMult = 1.0;

        // 주문 메아리(Spell Echo)
        std::uint8_t echoCascades = 0;
        std::uint8_t totalRepeats = 1;
        double echoedAreaOfEffectIncPct = 0.0;

        // 봉인(Unleash)
        bool isSealedSkill = false;
        std::uint8_t maxSeals = 0;
        std::uint8_t repeatsPerBrokenSeal = 0;
        double sealGainIntervalPctOfCastTime = 0.0;
        double sealGainIntervalSec = 0.0;
        double timeToMaxSealsSec = 0.0;
        double repeatUseDamageMorePct = 0.0;
        double repeatUseDamageMult = 1.0;

        // statSet별 피해원 목록(주입 statSet 제외, statSet 1이 주 피해원)
        std::vector<SkillDamageSource> damageSources;
        std::optional<SkillInfusion> infusion;
        std::optional<AilmentBlast> ailmentBlast;

        [[nodiscard]] const SkillDamageSource* FindDamageSource(std::uint32_t statSetIndex) const noexcept
        {
            for (const auto& src : damageSources) {
                if (src.statSetIndex == statSetIndex) {
                    return &src;
                }
            }
            return nullptr;
        }

        [[nodiscard]] double EffectiveCritChancePct() const noexcept
        {
            if (cannotCrit) {
                return 0.0;
            }
            const double pct = baseCritChancePct * (1.0 + critChanceIncPct / 100.0) * critChanceMoreMult;
            return pct < 0.0 ? 0.0 : (pct > 100.0 ? 100.0 : pct);
        }

        [[nodiscard]] double EffectiveCritChancePctFor(const SkillDamageSource& source) const noexcept
        {
            if (cannotCrit) {
                return 0.0;
            }
            const double pct = source.baseCritChancePct * (1.0 + critChanceIncPct / 100.0) * critChanceMoreMult;
            return pct < 0.0 ? 0.0 : (pct > 100.0 ? 100.0 : pct);
        }

        [[nodiscard]] double EffectiveCritDamageBonusPct() const noexcept
        {
            if (cannotCrit) {
                return 0.0;
            }
            return std::max(0.0, critMultiplierPct - 100.0);
        }

        [[nodiscard]] double EffectiveCritMultiplier() const noexcept
        {
            if (cannotCrit) {
                return 0.0;
            }
            return critMultiplierPct / 100.0;
        }
    };

    // 결정 410: 스킬 칸에 연결한 원본 공격·주문 한 적중의 성격.
    struct NativeHitKind
    {
        bool attack = false;
        bool melee = false;
        bool projectile = false;
        bool area = false;
        bool channelling = false;
        bool triggered = false;
        bool offHand = false;  // 쌍수의 왼손 적중
        double piercedEnemies = 0.0;
        SupportDamage supportDamage;
        double totemDamageIncPct{};
        WarcryEmpowerment warcry;
        bool shieldAttack{};  // A shield is an off-hand source, not a second weapon.
        double physicalMore = 1.0;  // Applied to final physical damage after conversions and gains.
    };

    // PoE 스킬의 공격·주문 식과 같은 증가 항을 스냅숏마다 한 번 모은 것.
    struct NativeHitBonuses
    {
        DamageTypeValues attackIncPct{};
        DamageTypeValues spellIncPct{};
        double meleeIncPct = 0.0;
        double meleePhysicalIncPct = 0.0;
        double projectileIncPct = 0.0;
        double attackAreaIncPct = 0.0;
        double spellAreaIncPct = 0.0;
        double channellingIncPct = 0.0;
        double triggeredSpellIncPct = 0.0;
        double attackSpeedIncPct = 0.0;
        double meleeSpeedIncPct = 0.0;
        double castSpeedIncPct = 0.0;
        double elementalSpeedIncPct = 0.0;
        double lightningSpeedIncPct = 0.0;
        double coldCastSpeedIncPct = 0.0;
        double spellCritChanceIncPct = 0.0;
        double spellCritChanceMoreMult = 1.0;
        double spellCritBonusPct = 0.0;        // 기본 추가 피해에 더하는 값
        double spellCritBonusFactor = 1.0;
        double spellCritLifeFactor = 1.0;

        [[nodiscard]] DamageTypeValues IncreasedPct(const NativeHitKind& kind) const noexcept;
        // 원본 공격은 애니메이션 대신 초당 피해로 공격 속도를 받는다(결정 393).
        [[nodiscard]] double AttackSpeedFactor(bool melee) const noexcept;
        [[nodiscard]] double CastSpeedIncPct(DamageType type) const noexcept;
    };

    // 결정 118, 137(다): 엔진 포인터를 일절 담지 않는 완전 불변 읽기 전용 스탯 사본.
    struct StatSnapshot
    {
        double localShieldArmour{}, localShieldEvasion{};
        std::uint64_t version = 0;
        SkillLevelBonuses requiredAttributeSkillLevels{};
        int allSkillQuality = 0;
        // 젬 자체의 품질에 패시브의 "모든 스킬의 품질"을 더한 값. 스킬 효과와 설명은 이 값을 쓴다.
        [[nodiscard]] std::uint8_t SkillQuality(std::uint8_t gemQuality) const noexcept
        {
            return static_cast<std::uint8_t>(std::clamp(gemQuality + allSkillQuality, 0, 255));
        }
        std::vector<GrantedSkillPlan> grantedSkills;
        std::optional<EvasiveBuff> windDancer, ghostDance;
        double windEvasionMultiplier = 1.0;
        double deflectionPerEvasion = 0.0;
        DamagePacket grantedAttackBase;
        double grantedAttackCritChancePct = 0;
        double grantedAttackCritMultiplier = 1.0;
        TargetCriticalBonus grantedTargetCritical;
        // Area increases for effects outside gem damage sources. Add specific increases before scaling radius.
        double globalAreaIncPct = 0.0;
        double attackOnlyAreaIncPct = 0.0;
        [[nodiscard]] double AttackAreaMultiplier(double extraPct = 0.0) const noexcept
        {
            return std::max(0.0, 1.0 + (globalAreaIncPct + attackOnlyAreaIncPct + extraPct) / 100.0);
        }
        [[nodiscard]] double GlobalAreaMultiplier() const noexcept
        {
            return std::max(0.0, 1.0 + globalAreaIncPct / 100.0);
        }
        double skillDurationMultiplier = 1.0;
        std::uint32_t gemGeneration = 0;
        std::uint32_t exileLevel = 1;
        std::uint32_t str = 20;
        std::uint32_t dex = 20;
        std::uint32_t intel = 20;

        bool mainHandMace = false;
        bool twoHandMelee = false;
        bool mainHandAxe = false;
        std::uint16_t rage = 0;
        RageParameters rageParameters;
        SpiritSkills spirit;
        unsigned nearbyBlades = 0;
        double physicalThorns = 0.0;
        double openingThornsExtra = 0.0;
        double stunThreshold = 0.0;
        [[nodiscard]] double StaggerAvoidance(bool channelling = false) const noexcept
        {
            const double threshold = poeMaxLife > 0.0 && stunThreshold > poeMaxLife ? 1.0 - poeMaxLife / stunThreshold : 0.0;
            if (!channelling || !passiveAilments.choiceRules) return threshold;
            const double avoid = std::clamp(passiveAilments.guardNodes.channelStunAvoidPct / 100.0, 0.0, 1.0);
            return threshold + (1.0 - threshold) * avoid;
        }
        double poeMaxLife = 0.0;
        double poeMaxMana = 0.0;
        double expectedPoeLife = 0.0;
        double expectedPoeMana = 0.0;
        double poeMaxEnergyShield = 0.0;
        double maxRunicWard = 0.0;
        double flameChaosPct = 0.0;
        std::uint8_t flameStacks = 0;
        double armour = 0.0;
        double evasion = 0.0;
        double accuracy = 0.0;
        double fireResist = 0.0;
        double coldResist = 0.0;
        double lightningResist = 0.0;
        double chaosResist = 0.0;
        // 미계산 사본에는 피해 환산 시점의 기본 최대 저항을 적용한다.
        double maxFireResist = std::numeric_limits<double>::quiet_NaN();
        double maxColdResist = std::numeric_limits<double>::quiet_NaN();
        double maxLightningResist = std::numeric_limits<double>::quiet_NaN();
        double maxChaosResist = std::numeric_limits<double>::quiet_NaN();
        double physDamageReduction = 0.0;
        double elementalDamageReduction = 0.0;  // PoE 3.30 인내 충전: 원소 피해 감소(+4%/충전, 저항 상한과 별도 곱연산)
        double attackBlockChance = 0.0;
        double spellBlockChance = 0.0;
        double deflectionRating = 0.0;
        double deflectReductionBonusPct = 0.0;
        std::array<double, static_cast<std::size_t>(DamageType::Count)> armourAppliesPct{};
        bool unluckyEvade = false;
        double maximumEvadePct = 100.0;
        bool luckyDeflect = false;
        double spellSuppressionChance = 0.0;
        double spellDodgeChance = 0.0;
        double esRechargeRateMult = 1.0;
        double esRechargeDelayMult = 1.0;
        double momRatio = 0.0;
        double manaRecoveryMult = 1.0;
        double nativeManaRegenMult = 1.0;
        bool poe2Passives = false;
        bool phylacteryWithoutEnergyShield = false;
        bool excessLifeRegenToEs = false;
        bool esCannotRecharge = false;
        bool chaosFireSpellIgniteMagnitude = false;
        bool fireSpellIgniteDealsChaos = false;
        PassiveStatTotals passiveAilments{};
        std::array<WeaponLocalStats, static_cast<std::size_t>(AttackHand::Count)> weaponLocal{};
        NativeHitBonuses nativeHits{};
        NativeHitBonuses offHandHits{};  // 쌍수의 왼손 적중. 무기 종류 노드만 다르다
        NativeHitBonuses shieldHits{};
        [[nodiscard]] const NativeHitBonuses& NativeHits(bool offHand) const noexcept { return offHand ? offHandHits : nativeHits; }
        [[nodiscard]] double RageDamageFactor() const noexcept
        {
            // #60964 scales the inherent Rage bonus, not the count used for thresholds.
            const double strength = 1.0 + (passiveAilments.rageEffectPerBladeIncPct * nearbyBlades + spirit.rageEffectPct) / 100.0;
            return 1.0 + (passiveAilments.HasRestraint() ? 0.70 : 1.0) * strength * rage / 100.0;
        }
        std::uint8_t tailwind = 0;
        double bannerDamageMult = 1.0;
        double accuracyBeforeBuffs = 0.0;  // 아래 환산의 기준. 피해로 바꾸는 정확도를 뺀 값
        double enemyEvasion = 0.0;         // 유배자 레벨과 같은 레벨의 적이 가진 회피
        // 결정 207에 따라 플레이어 공격은 늘 명중한다. 정확도를 주는 효과는 원작에서 명중률이 오르는 만큼 피해를 증폭한다.
        [[nodiscard]] double AccuracyDamageFactor(double distanceMetres = 0.0) const noexcept;
        // 모든 플레이어 공격 피해에 곱하는 증폭: 격노, 전쟁 깃발, 정확도.
        [[nodiscard]] double AttackDamageFactor(double distanceMetres = 0.0) const noexcept
        {
            return RageDamageFactor() * bannerDamageMult * AccuracyDamageFactor(distanceMetres);
        }
        // 연결한 원본 공격의 적중에 곱한다(결정 410): 피해로 환산한 공격 속도와 공격 증폭.
        [[nodiscard]] double NativeAttackFactor(bool melee, bool offHand = false, double distanceMetres = 0.0) const noexcept
        {
            return NativeHits(offHand).AttackSpeedFactor(melee) * AttackDamageFactor(distanceMetres);
        }
        DamageTypeValues addedAttackDamage{};  // 반지·장갑·화살통·패시브·오라가 공격에 더하는 PoE 고정 피해의 평균
        // 이 무기로 때린 원본 타격의 배율(결정 554). 무기 옵션은 늘 붙고, 무기 품질과 다른 장비의 고정 피해는
        // 스킬 칸에 연결한 공격만 받는다(결정 410).
        [[nodiscard]] WeaponHitScale NativeWeaponHit(const WeaponLocalStats& weapon, bool connected) const noexcept;
        double lifeRegenPerSec = 0.0;      // 4단계 검수 C2: 장비 생명력 재생
        double incManaRegenPct = 0.0;      // 4단계 검수 C2: 장비 마나 재생 속도 증가(%)
        double armourMovementPenaltyPct = 0.0;
        double incMovementSpeedPct = 0.0;  // 4단계 검수 C2: 장비 이동 속도 증가(%)
        double incSprintingMovementSpeedPct = 0.0;
        double incEsMovementSpeedPct = 0.0;
        DamageTypeValues penetrationPct{};
        double attackElementalPenetrationPct = 0.0;

        bool bloodMagic = false;
        bool chaosInoculation = false;
        bool chaosImmune = false;
        bool resoluteTechnique = false;
        bool unwaveringStance = false;

        ChargeParameters chargeRules;
        InfusionRules infusionRules;
        PerCharge<std::uint8_t> charges{};

        // 5단계(결정 161~164): 정신력·오라·전령·고유 특수 효과·참 면역
        TotemOwnerBonuses totemBonuses{};
        std::uint32_t totemReservedSpirit{};
        std::uint32_t baseMaxSpirit = 0;  // 기본 이정표 진행분, INI와 장비 제외
        std::uint32_t maxSpirit = 0;
        std::uint32_t reservedSpirit = 0;
        std::uint64_t requestedSpirit = 0;
        std::uint16_t effectiveActiveAuraMask = 0;
        std::uint16_t weaponBlockedAuraMask = 0;  // 켜 두었지만 든 무기가 맞지 않아 꺼진 칸(예약도 하지 않음)
        bool poe2HeraldActive = false;
        bool poe2HeraldIceActive = false;
        bool poe2HeraldAshActive = false;
        bool poe2HeraldThunderActive = false;
        bool poe2HeraldPlagueActive = false;
        bool gen1CharmActive = false;
        bool highestGemAttribute = false;
        bool arcaneSurgeActive = false;
        bool onslaughtActive = false;
        bool heraldOfIceActive = false;
        double heraldOfIceExplosionMin = 0.0;
        double heraldOfIceExplosionMax = 0.0;
        bool heraldOfAshActive = false;
        double heraldOfAshOverkillPct = 0.0;
        bool archmageActive = false;
        double archmageAdditionalManaCostNoMult = 0.0;
        double archmageGainAsLightningPct = 0.0;

        bool elementalAilmentImmune = false;  // Purity of Elements
        bool cannotBeFrozen = false;          // Wanderlust / 정화의 참 / Purity of Elements
        bool bleedImmune = false;             // 정화의 참
        bool poisonImmune = false;
        bool igniteImmune = false;
        bool shockImmune = false;
        bool cannotBeStunned = false;
        bool ignoreSlows = false;
        // 피격 훅과 처치 이벤트가 스냅샷 재계산 전에 호신부 상태를 즉시 반영할 때 사용한다.
        std::array<double, 4> gen1ResistsBeforeCharms{};
        bool gen1CannotBeFrozenBeforeCharms = false;
        bool gen1BleedImmuneBeforeCharms = false;
        double gen1CharmItemRarityPct = 0.0;
        std::uint8_t activeCharmMask = 0;     // 이 스냅샷에 이미 반영된 참 비트마스크(같은 프레임 연속 피격 보정용)
        bool shavronneChaosEs = false;        // Shavronne's Wrappings
        bool starforgeShock = false;          // Starforge
        bool dealNoElemental = false;         // Starforge 전역 패널티
        bool berekProlif = false;             // Berek's Respite
        bool headhunter = false;              // Headhunter
        double flatManaCostDelta = 0.0;       // Praxis 등
        double manaRegenPerSec = 0.0;
        double esRecoupPct = 0.0;
        double incDamageVsRarePct = 0.0;
        double itemRarityPct = 0.0;
        double flatPhysTakenFromAttacksDelta = 0.0;  // U5: Astramentis 등 공격 물리 피해 고정 증감(PoE 단위)

        // 5단계(N-1): 전역 상태이상 유발 확률(%)
        double igniteChancePct = 0.0;
        double freezeChancePct = 0.0;
        double shockChancePct = 0.0;
        double bleedChancePct = 0.0;
        double poisonChancePct = 0.0;
        // 재검수 R-1: 공격·주문 한정 확률(%)
        double attackIgniteChancePct = 0.0;
        double attackBleedChancePct = 0.0;
        double attackPoisonChancePct = 0.0;
        double spellPoisonChancePct = 0.0;

        [[nodiscard]] double BleedChanceForHitPct(bool isAttack) const noexcept
        {
            return bleedChancePct + (isAttack ? attackBleedChancePct : 0.0);
        }

        // 결정 169: 플레이어 쪽 지도 불이익은 활성 회차 셀 안에서만 적용한다.
        bool inActiveMap = false;
        MapModSummary activeMapMods{};

        // 4~5단계(결정 156, 162): 고정점 수렴 후 10칸 장비 활성 및 요구치 미달 상태
        std::array<bool, kEquipSlotCount> gearSlotActive{};
        std::array<bool, kEquipSlotCount> gearSlotReqFailed{};

        // An untracked vanilla weapon need not have an active PoE gear slot. Only a
        // failed requirement on a weapon actually used in this attack disqualifies it.
        [[nodiscard]] bool AttackHandsReady(bool left, bool paired) const noexcept
        {
            const auto main = static_cast<std::size_t>(EquipSlot::MainHand);
            const auto off = static_cast<std::size_t>(EquipSlot::OffHand);
            return ((left && !paired) || !gearSlotReqFailed[main]) &&
                ((!left && !paired) || !gearSlotReqFailed[off]);
        }

        // 9칸 슬롯별 스탯 및 발동 젬 안 주문 젬(instanceId -> ComputedSkillStats)
        std::array<ComputedSkillStats, kSkillSlotCount> slotStats{};
        double bowBaseCritChancePct = 0.0;
        double bowWeaponBaseCritChancePct = 0.0;
        double bowCritBonusPct = 0.0;
        TargetCriticalBonus bowTargetCritical;
        double bowProjectileAilmentChanceIncPct = 0.0;
        std::unordered_map<std::uint64_t, ComputedSkillStats> triggeredSpellStats;
    };

    void ApplyGen1CharmBonuses(StatSnapshot& snapshot, const CharmActiveBonuses& bonuses);

    // 깃발 오라의 강도(결정 549). 플레이어와 범위 안의 동료가 같은 값을 받는다.
    [[nodiscard]] inline double BannerEffect(const PassiveStatTotals& passives) noexcept
    {
        return std::max(0.0, 1.0 + (passives.auraMagnitudeIncPct + passives.bannerAuraMagnitudeIncPct) / 100.0);
    }
    [[nodiscard]] inline double BannerDamageFactor(const BannerBuff& buff, const PassiveStatTotals& passives) noexcept
    {
        return 1.0 + buff.attackDamageMorePct * BannerEffect(passives) / 100.0;
    }

    [[nodiscard]] bool MeetsGemRequirements(const GemLevelData& lv, const StatSnapshot& snap) noexcept;

    struct SpiritTogglePreview
    {
        bool canReserve = false;
        bool meetsRequirements = false;
        bool weaponBlocked = false;
        std::uint64_t requestedSpirit = 0;
        std::uint32_t maxSpirit = 0;
        std::uint32_t reservedSpirit = 0;
        bool missingLinkedSkill = false;

        // P4b 4.4 [잠정 272]: 켠 뒤의 전체 요청 예약(부족으로 꺼져 있던 요청 포함)이 최대 Spirit을 넘으면 켜기를 거절한다.
        [[nodiscard]] constexpr bool RequestFitsSpirit() const noexcept { return requestedSpirit <= maxSpirit; }
    };

    // 결정 117, 118, 137(다):
    // - 층 ①·② 입력 갱신은 dirty 플래그만 세우고, 주 갱신 스레드에서만 RebuildIfDirty()로 단일 불변 사본을 새로 만들어 교체한다.
    // - 피해 훅 등 모든 독자는 GetSnapshot()으로 사본을 받아 한 타격 전체를 같은 사본으로 계산한다.
    class StatEngine
    {
    public:
        StatEngine();
        explicit StatEngine(ContentFeatures features);

        void SetLayer1(const Layer1Input& input);
        void SetLayer2(const Layer2Input& input);
        void UpdateLayer2(const std::function<void(Layer2Input&)>& mutator);
        void SetPassiveConditions(const PassiveObservations& observations);
        void SetTotemState(const TotemPresence& presence);
        void SetCharges(const PerCharge<std::uint8_t>& counts);
        void SetRage(std::uint16_t count);
        void SetWindDancer(const WindDancerBonus& bonus);
        void SetSkillBuffs(const SkillBuffs& buffs);
        void SetPurpleFlames(std::uint8_t count, double extraChaosPct);
        void SetNearbyBlades(unsigned count);
        void MarkDirty() noexcept;

        // 주 갱신 스레드에서만 호출. dirty 상태면 층 ①·②를 함께 재계산해 새 불변 사본을 게시한다.
        bool RebuildIfDirty(const DataPack& pack, const Config& config);

        // 임의 스레드에서 안전하게 최신 불변 사본을 얻는다.
        [[nodiscard]] std::shared_ptr<const StatSnapshot> GetSnapshot() const;
        [[nodiscard]] SpiritTogglePreview PreviewSpiritToggle(std::size_t slotIndex, std::uint16_t proposedMask,
            const DataPack& pack, const Config& config) const;
        // 칸의 빈 소켓에 보조 젬 하나를 더 끼웠을 때의 계산(결정 557). 게시된 사본과 같은 층 ①·②를 읽고 아무것도 바꾸지 않는다.
        // 빈 소켓이 없는 칸이면 nullptr.
        [[nodiscard]] std::shared_ptr<const StatSnapshot> PreviewSocket(std::size_t slotIndex, const GemInstance& support,
            const DataPack& pack, const Config& config) const;
        [[nodiscard]] bool IsDirty() const noexcept { return dirty_.load(std::memory_order_acquire); }

    private:
        [[nodiscard]] std::shared_ptr<const StatSnapshot> ComputeSnapshot(
            const Layer1Input& l1,
            const Layer2Input& l2,
            const DataPack& pack,
            const Config& config,
            std::uint64_t nextVersion) const;

        std::optional<ContentFeatures> featuresOverride_;
        mutable std::mutex inputMutex_;
        std::shared_ptr<const Layer1Input> layer1_ = std::make_shared<const Layer1Input>();
        Layer2Input layer2_;

        std::atomic_bool dirty_{ true };
        std::uint64_t nextVersion_{ 1 };

        mutable std::mutex snapshotMutex_;
        std::shared_ptr<const StatSnapshot> snapshot_;
    };
}
