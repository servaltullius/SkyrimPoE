#pragma once

#include "core/ItemData.h"
#include "core/Types.h"

#include <algorithm>
#include <cstdint>
#include <random>
#include <string>

namespace SkyrimPoE::Core
{
    struct MonsterProfile
    {
        MonsterRarity rarity = MonsterRarity::Normal;
        std::uint16_t modMask = 0;  // bit k = MonsterModKind(k)
        double maxEsSkyrim = 0.0;
        double currentEsSkyrim = 0.0;
        double esRechargeCooldown = 0.0;

        [[nodiscard]] bool HasMod(MonsterModKind mod) const noexcept
        {
            const auto b = static_cast<std::uint8_t>(mod);
            return b < kMonsterModCount && ((modMask & static_cast<std::uint16_t>(1u << b)) != 0);
        }
    };

    struct MonsterIncomingResult
    {
        double absorbedByEs = 0.0;  // Absorbed damage in Skyrim units. Chaos can spend more ES.
        double remainingHealthDamage = 0.0;
        double spentEs{};  // ES taken from the target, for returning a hit that was parried.
        bool hadAnyImpact = false;  // ES가 100% 흡수해도 true -> KillTracker 기여 보장
        double physicalHealthDamage = 0.0;  // Physical part left after type modifiers and ES.
        double physicalAbsorbedByEs = 0.0;
        // #17646 is life loss after defences, expressed in pre-difficulty units.
        // Only the engine delivery uses the sum. Leech, impale and ailments use the hit.
        double decimation{};
        double chaosHealthDamage{};
        double chaosAbsorbedByEs{};
        [[nodiscard]] double EngineDamage() const noexcept { return remainingHealthDamage + decimation; }
        [[nodiscard]] double HitLoss(double observed, double difficulty) const noexcept
        {
            return decimation > 0 ? std::min(observed, remainingHealthDamage * difficulty) : observed;
        }
        void ClampHealthDamage(double allowed) noexcept
        {
            if (remainingHealthDamage <= 0.0) return;
            decimation = std::clamp(allowed - remainingHealthDamage, 0.0, decimation);
            const double hit = std::clamp(allowed, 0.0, remainingHealthDamage);
            physicalHealthDamage *= hit / remainingHealthDamage;
            chaosHealthDamage *= hit / remainingHealthDamage;
            remainingHealthDamage = hit;
        }
        [[nodiscard]] double PhysicalDealt() const noexcept { return physicalHealthDamage + physicalAbsorbedByEs; }
        [[nodiscard]] double ChaosDealt() const noexcept { return chaosHealthDamage + chaosAbsorbedByEs; }
        // 관측한 생명력 손실에서 처형·과잉 피해를 빼고 카오스 몫만 연결한다. ES 소모 비용이 아닌 흡수 피해를 쓴다.
        [[nodiscard]] double ChaosLoss(double observedLife, double difficulty) const noexcept
        {
            if (!(difficulty > 0.0)) return 0.0;
            const double hit = remainingHealthDamage > 0.0 ?
                std::clamp(observedLife, 0.0, remainingHealthDamage * difficulty) : 0.0;
            return chaosAbsorbedByEs * difficulty +
                (hit > 0.0 ? hit * (chaosHealthDamage / remainingHealthDamage) : 0.0);
        }
    };

    struct MonsterOutgoingModifier
    {
        double damageMultiplier = 1.0;
        double extraFireRatio = 0.0;
        double extraColdRatio = 0.0;
        double extraLightningRatio = 0.0;
        bool isDeadly = false;
        bool isHasted = false;
        double critChanceIncPct = 0.0;  // 결정 170: 공격자 소속 회차의 치명타 확률 증가
        [[nodiscard]] double DeadlyCritChance() const noexcept
        {
            return std::clamp(0.20 * (1.0 + critChanceIncPct / 100.0), 0.0, 0.50);
        }
    };

    struct MonsterHitResistance
    {
        double shockTakenIncPct = 0.0;  // Already applied to the incoming damage.
        bool poe2 = false;
        bool isDamageOverTime = false;
        double mapElementalPct = 0.0;
        double physicalTakenIncPct{};
        std::array<double, static_cast<std::size_t>(DamageType::Count)> armourBreakHitDamageTakenPct{};
        double chaosTakenIncPct{};
        double witheredDotTakenPct{};
        double intimidateTakenPct{};
        double holyflameTakenPct{};
        bool witheringDisintegration = false;
        bool painAttunementActive = false;
        bool crusadeDamage = false;
        double leylineMorePct = 0.0;
        double mapChaosPct = 0.0;
        std::array<double, static_cast<std::size_t>(DamageType::Count)> penetrationPct{};
        const DamagePacket* hitTypes = nullptr;
        std::array<double, static_cast<std::size_t>(DamageType::Count)> resistanceReductionPct{};
        std::array<double, static_cast<std::size_t>(DamageType::Count)> outgoingMorePct{};
        double coldTakenIncPct{};
        double jaggedTakenIncPct{};
        double markedTakenIncPct{};
        double immobilisedMorePct{};
        double dotIncPct{};
        bool fromTotem{};
    };

    // 5단계(결정 164): 매직·레어 몬스터 승격, 12종 속성, 적 ES 흡수/재충전, 헤드헌터 훔치기 순수 엔진
    class MonsterModSystem
    {
    public:
        static constexpr double kEsRechargeDelaySec = 4.0;
        static constexpr double kEsRechargeRatePerSec = 0.15;

        [[nodiscard]] static MonsterProfile RollPromotion(
            bool isBoss,
            bool isDragon,
            double baseSkyrimMaxHealth,
            const Config& config,
            std::mt19937_64& rng);

        // 몬스터 희귀도·속성에 따른 플레이어->몬스터 최종 피해 배율
        [[nodiscard]] static double IncomingDamageMultiplier(
            const MonsterProfile& profile,
            DamageType dominantType,
            const MonsterHitResistance& resistance = {}) noexcept;

        // 플레이어 타격 시 적 저항·방어 및 적 ES 흡수 적용
        [[nodiscard]] static MonsterIncomingResult ApplyPlayerHitToMonster(
            MonsterProfile& profile,
            double rawSkyrimDamage,
            DamageType dominantType,
            bool bypassesEs = false,
            const MonsterHitResistance& resistance = {}) noexcept;

        [[nodiscard]] static DamagePacket AdjustPhysicalHitDamage(
            DamagePacket packet, double rawDamage, double afterArmourBreak) noexcept;

        [[nodiscard]] static double ApplyResistancePenetration(double resistancePct, double penetrationPct) noexcept;

        // 몬스터->플레이어 공격 보정(희귀도 + 12종 공격 속성)
        [[nodiscard]] static MonsterOutgoingModifier ComputeOutgoingModifier(
            const MonsterProfile& profile) noexcept;

        // 적 ES 재충전 틱(4초 무피격 후 초당 15%)
        static void TickMonsterEs(MonsterProfile& profile, double deltaSec) noexcept;

        [[nodiscard]] static std::string BuildModSummaryKo(
            const MonsterProfile& profile,
            const ItemData& data);
    };
}
