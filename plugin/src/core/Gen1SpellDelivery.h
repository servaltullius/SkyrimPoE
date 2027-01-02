#pragma once

#include "core/AilmentSystem.h"
#include "core/DataPack.h"
#include "core/GemForms.h"
#include "core/PassiveStatParser.h"
#include "core/StatEngine.h"
#include "core/Types.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core
{
    // P4b-2: 세대 1(PoE2) 주문 실행의 판단 규칙. 엔진 없이 시험할 수 있게 순수 함수와 작은 상태 기계만 둔다.
    // 런타임(ProjectileRuntime)은 여기서 정한 값으로 엔진 수단(투사체·범위 피해·밀치기)을 부른다.

    // 결정 286 [잠정]: 얼음 노바 밀치기의 기본 세기(AIProcess::KnockExplosion의 크기 인자).
    // PoE2 밀치기 거리와 스카이림 밀어내기 힘의 대응은 게임에서 확인 전이라, 거리별 배율만 PoE2 값을 따르고 기본값은 이 상수 하나로 둔다.
    inline constexpr double kGen1KnockbackBaseMagnitude = 3.0;
    // 메아리·봉인 반복 사이의 간격(초). 세대 0 주문 메아리의 반복 지연(0.18초)과 같은 값.
    inline constexpr double kGen1RepeatIntervalSec = 0.18;
    // 주기 적중(구형 번개) 한 번의 갱신에서 처리하는 최대 적중 수. 프레임이 끊긴 뒤 몰아서 터지는 것을 막는다.
    inline constexpr std::uint32_t kGen1MaxPulsesPerStep = 4;
    // 얼음 덩이(포물선 투사체) 비행 시간 추정의 하한·상한(초)과 발사 각도(45도, 사거리가 가장 긴 각).
    inline constexpr double kGen1MortarMinFlightSec = 0.25;
    inline constexpr double kGen1MortarMaxFlightSec = 1.5;
    inline constexpr double kGen1MortarLaunchPitchRad = std::numbers::pi / 4.0;
    // 포물선 얼음 덩이의 착지 계산에 쓰는 중력(9.81 m/s² × 스카이림 약 70단위/m). 투사체 폼의 Gravity 1이
    // 이 값과 같은지는 게임에서 확인할 것(결정 287 잠정).
    inline constexpr double kGen1MortarGravityUnitsPerSec2 = 9.81 * 70.0;

    // 실행 방식(생성 표의 S1·S2·S3)에서 고르는 세대 1 주문 전달 수단
    enum class Gen1DeliveryKind : std::uint8_t
    {
        None = 0,
        Projectile,    // S1: 투사체
        InstantChain,  // S2: 즉발 연쇄(Arc)
        Nova,          // S3: 시전자 중심 범위(Ice Nova)
    };

    [[nodiscard]] Gen1DeliveryKind Gen1DeliveryForExecution(GemForms::GemExecution execution) noexcept;
    // 콘텐츠 ID로 생성 표(kContentKeys)의 실행 방식을 찾는다. 표에 없으면 None.
    [[nodiscard]] Gen1DeliveryKind Gen1DeliveryForContent(std::string_view contentId) noexcept;

    // 런타임 반복 표시: 메아리·봉인 반복은 다시 메아리치거나 봉인을 다시 깨지 않는다.
    enum class Gen1RepeatKind : std::uint8_t
    {
        None = 0,
        Echo,
        Seal,
    };

    // StatEngine의 SkillDamageSource에서 런타임에 쓰는 값만 옮긴 가벼운 사본(문자열 없음).
    struct Gen1CastSource
    {
        std::uint32_t statSetIndex = 1;
        DamageSourceRole role = DamageSourceRole::Primary;

        DamagePacket hitDamage;
        DamagePacket repeatHitDamage;
        TargetAilmentHitDamage targetAilmentHitDamage;
        double effectiveCritChancePct = 0.0;  // ComputedSkillStats::EffectiveCritChancePctFor(치명타 불가 반영)

        bool isProjectile = false;
        std::uint8_t projectileCount = 0;
        bool numberOfProjectilesCannotBeModified = false;
        std::uint8_t chainCount = 0;
        bool alwaysPierce = false;
        std::uint8_t pierceCount = 0;

        bool isAreaDamage = false;
        double radiusSkyrim = 0.0;
        double echoedRadiusSkyrim = 0.0;
        double maxRangeSkyrim = 0.0;
        std::uint32_t durationMs = 0;
        std::uint32_t hitFrequencyMs = 0;

        SkillAilmentModifiers ailments{};

        bool globalKnockback = false;
        double knockbackMorePctAtMinDist = 0.0;
        double knockbackMorePctAtMaxDist = 0.0;
        double knockbackDistanceLimitSkyrim = 0.0;

        double mortarMinDistanceSkyrim = 0.0;
        double mortarMaxDistanceSkyrim = 0.0;
        bool randomProjectileDirection = false;
        bool projectilesNova = false;      // 투사체를 원형으로 고르게 쏨
        bool leavesChilledGround = false;  // 이 피해원의 범위에 durationMs 동안 얼음 지대를 남김
    };

    // 이 주문이 소모할 수 있는 원소 주입과 소모했을 때의 값(SkillInfusion을 시전에 옮긴 것).
    struct Gen1Infusion
    {
        InfusionKind kind = InfusionKind::Fire;
        std::vector<Gen1CastSource> sources;
        double damageMorePct = 0.0;
        std::uint8_t additionalChains = 0;
        double keepChancePct = 0.0;
        double pathGroundIntervalSec = 0.0;
        double speedChangePctPerSecond = 0.0;
        std::uint8_t lodgedExplosionChunks = 0;

        // 시전할 때가 아니라 투사체가 폭발할 때 소모한다(화염구).
        [[nodiscard]] bool ConsumedByExplosion() const noexcept
        {
            return std::ranges::contains(sources, DamageSourceRole::InfusedFirebolts, &Gen1CastSource::role);
        }
    };

    // 주입을 소모한 시전에 남는 실행 값. 피해원은 Gen1CastData::sources로 옮겨 간다.
    struct Gen1InfusedDelivery
    {
        double pathGroundIntervalSec = 0.0;
        double speedChangePctPerSecond = 0.0;
        std::uint8_t lodgedExplosionChunks = 0;
    };

    // TriggeredSpellCast에 실리는 세대 1 실행 값(세대 0 시전에서는 active=false, 나머지 기본값)
    struct Gen1CastData
    {
        bool active = false;
        std::vector<Gen1CastSource> sources;
        std::optional<Gen1Infusion> infusion;         // 아직 소모하지 않은 주입. 소모하거나 소모하지 못하면 비운다.
        std::optional<Gen1InfusedDelivery> infused;  // 주입을 소모한 시전
        std::optional<AilmentBlast> ailmentBlast;    // 적의 상태 이상을 소모해 터지는 시전(돌발)
        ProjectileProximity projectileProximity = ProjectileProximity::None;
        double projectileTravelSkyrim = -1.0;  // no measured flight. Arc passes its segment sum at impact.
        unsigned piercedEnemies = 0;  // Completed pierces before this impact, independent of remaining budget.

        // 스킬별 원소 관통(이 스킬의 적중에만 전역 관통과 더함)
        DamageTypeValues penetrationPct{};

        // 적중 시점 배율(기본 피해에 미리 곱하지 않음)
        std::uint8_t forkCountMax = 0;
        double afterChainDamageMult = 1.0;
        bool chained = false;
        [[nodiscard]] double ChainHitFactor(bool arcHop = false) const noexcept
        {
            return chained || arcHop ? afterChainDamageMult : 1.0;
        }
        double forkedProjectileDamageMult = 1.0;
        double supportPierceChancePct = 0.0;
        double piercedEnemyDamageMult = 1.0;

        // 주문 메아리
        std::uint8_t echoCascades = 0;

        // 봉인(Unleash)
        bool isSealedSkill = false;
        std::uint8_t maxSeals = 0;
        std::uint8_t repeatsPerBrokenSeal = 0;
        double sealGainIntervalSec = 0.0;
        double repeatUseDamageMult = 1.0;

        Gen1RepeatKind repeatKind = Gen1RepeatKind::None;
        // 마나 폭풍은 투사체 수나 연쇄 수를 바꾸지 않고 첫 충돌에서 추가 대상을 향해 갈라진다.
        std::uint8_t tempestSplits{};
        double additionalRemnantChancePct{}, remnantPickupRangeIncPct{};
    };

    // 세대 1 계산 결과(피해원이 있는 주문)를 시전 값으로 옮긴다. 피해원이 없으면 active=false.
    [[nodiscard]] Gen1CastData BuildGen1CastData(const ComputedSkillStats& stats);

    // 역할별 첫 피해원(없으면 nullptr)
    [[nodiscard]] const Gen1CastSource* FindGen1Source(const Gen1CastData& data, DamageSourceRole role) noexcept;

    // 소모한 상태 이상에 맞는 피해원(없으면 nullptr). 동결은 주 피해원이다.
    [[nodiscard]] const Gen1CastSource* FindBlastSource(const Gen1CastData& data, AilmentKind consumed) noexcept;
    // depth번째 폭발이 한 번 더 번질 수 있는지(처음 폭발이 1번째)와, 번진 폭발이 터질 때까지의 시간. roll01은 [0, 1) 난수.
    [[nodiscard]] bool BlastSpreads(const AilmentBlast& blast, std::uint8_t depth) noexcept;
    [[nodiscard]] double BlastSpreadDelay(const AilmentBlast& blast, double roll01) noexcept;
    // 처음 폭발이 남기는 잔류물 수. 하나는 늘 남기고, 품질의 확률에 들면 하나를 더한다.
    [[nodiscard]] std::uint8_t BlastRemnants(const AilmentBlast& blast, double roll01) noexcept;

    // 적중 시점 피해 배율 규칙: 분기한 투사체(분기 보조), 관통한 뒤(관통 보조)를 곱한다. 연쇄 보조의 배율은 이미 기본 피해에 들어 있다.
    // 세대 1 수제 주문(Gen1HitDamageMultiplier)과 스카이림 원본 주문 바인딩(NativeShotDamageScale, 결정 297)이 함께 쓴다.
    [[nodiscard]] double ProjectileHitDamageMultiplier(
        double forkedProjectileDamageMult, double piercedEnemyDamageMult, bool forkedProjectile, bool piercedBefore) noexcept;
    [[nodiscard]] double Gen1HitDamageMultiplier(
        const Gen1CastData& data, bool forkedProjectile) noexcept;

    // 관통 예산. StatEngine의 pierceCount는 보조 관통 확률을 llround(확률/100)로 이미 더한 값이고,
    // 시전의 projectilePierceChancePct에도 같은 확률이 더해져 있어 그대로 쓰면 이중으로 센다.
    // 그래서 보조 확률은 정수 부분(확정 관통)과 나머지(한 번만 굴림)로 나누고, 패시브 확률만 적중마다 굴린다.
    struct Gen1PierceBudget
    {
        bool alwaysPierce = false;
        std::uint8_t guaranteed = 0;
        double oneTimeChancePct = 0.0;
        double perHitChancePct = 0.0;
    };

    [[nodiscard]] Gen1PierceBudget MakeGen1PierceBudget(
        const Gen1CastSource& primary, double supportPierceChancePct, double castPierceChancePct) noexcept;

    // 관통 여부를 정하고 예산을 줄인다. roll()은 [0, 1) 난수.
    template <class Roll>
    [[nodiscard]] bool RollGen1Pierce(Gen1PierceBudget& budget, Roll&& roll)
    {
        if (budget.alwaysPierce) {
            return true;
        }
        if (budget.guaranteed > 0) {
            --budget.guaranteed;
            return true;
        }
        if (budget.oneTimeChancePct > 0.0) {
            const double chance = budget.oneTimeChancePct;
            budget.oneTimeChancePct = 0.0;
            if (chance >= 100.0 || roll() * 100.0 < chance) {
                return true;
            }
        }
        return budget.perHitChancePct > 0.0 &&
            (budget.perHitChancePct >= 100.0 || roll() * 100.0 < budget.perHitChancePct);
    }

    // 얼음 덩이 착지점: 무작위 방향, 거리 [최소, 최대](스카이림 단위). 난수는 [0, 1)로 주입한다.
    // 비행 시간은 45도 발사의 수평 속력(속력 × cos 45°)으로 거리를 나눈 추정값이다(포물선 착지를 알 수 없을 때 피해 시점).
    struct Gen1MortarLanding
    {
        double offsetX = 0.0;
        double offsetY = 0.0;
        double distance = 0.0;
        double launchSpeed = 0.0;  // 45°로 쏘아 distance에 떨어지는 발사 속력(스카이림 단위/초)
        double flightSec = kGen1MortarMinFlightSec;
        // Integrate sqrt(1 + (1 - 2x/R)^2) over the range of the 45° trajectory.
        [[nodiscard]] double ArcLength() const noexcept { return distance * (std::sqrt(2.0) + std::asinh(1.0)) * 0.5; }
    };

    [[nodiscard]] Gen1MortarLanding Gen1MortarLandingFor(double minDistanceSkyrim, double maxDistanceSkyrim,
        double angleRoll01, double distanceRoll01, double gravityUnitsPerSec2) noexcept;

    // 주기 적중 타이머: 누적 시간에 경과 시간을 더해 이번 갱신의 적중 수와 남은 시간을 돌려준다.
    struct Gen1PulseStep
    {
        std::uint32_t pulses = 0;
        double remainderMs = 0.0;
    };

    [[nodiscard]] Gen1PulseStep AdvanceGen1Pulse(double accumulatedMs, double deltaMs, std::uint32_t frequencyMs,
        std::uint32_t maxPulses = kGen1MaxPulsesPerStep) noexcept;

    // 봉인 상태 기계: 간격마다 1개씩 최대치까지 쌓이고, 시전 때 모두 깨진다.
    class Gen1SealState
    {
    public:
        void Advance(double deltaSec, double intervalSec, std::uint8_t maxSeals) noexcept;
        // 모든 봉인을 깨고 깬 수를 돌려준다. 다음 봉인까지의 진행도 처음부터다.
        [[nodiscard]] std::uint8_t BreakAll() noexcept;
        [[nodiscard]] std::uint8_t Seals() const noexcept { return seals_; }
        [[nodiscard]] double ProgressSec() const noexcept { return progressSec_; }

    private:
        std::uint8_t seals_ = 0;
        double progressSec_ = 0.0;
    };

    [[nodiscard]] std::uint32_t Gen1SealRepeatCount(std::uint8_t brokenSeals, std::uint8_t repeatsPerBrokenSeal) noexcept;

    // 시전 한 번 뒤의 반복 일정: 메아리(echoCascades번) 다음에 봉인 반복(sealRepeats번), 간격마다 하나씩.
    struct Gen1RepeatStep
    {
        double delaySec = 0.0;
        Gen1RepeatKind kind = Gen1RepeatKind::None;
    };

    [[nodiscard]] std::vector<Gen1RepeatStep> PlanGen1Repeats(
        std::uint8_t echoCascades, std::uint32_t sealRepeats, double intervalSec = kGen1RepeatIntervalSec);

    // 메아리 반경: 메아리 반복은 모든 범위 피해원이 echoedRadiusSkyrim(없으면 원래 반경)을 쓴다.
    [[nodiscard]] double Gen1EchoRadius(const Gen1CastSource& source) noexcept;
    void ApplyGen1EchoRadius(Gen1CastData& data) noexcept;
    // 봉인 반복: 피해원 피해를 repeatHitDamage로 바꾸고 표적 상태 이상 추가 피해 기준도 같은 배율로 줄인다.
    void ApplyGen1RepeatDamage(Gen1CastData& data) noexcept;
    // 이중 시전 같은 시전 단위 배율을 모든 피해원에 곱한다.
    void ScaleGen1Cast(Gen1CastData& data, double damageMult, double radiusMult) noexcept;

    // 원형 발사에서 투사체 하나의 방향(정면 기준, 라디안). 개수만큼 고르게 나눈다.
    [[nodiscard]] double Gen1NovaYaw(std::uint32_t index, std::uint32_t count) noexcept;
    // 초당 변화율(%)로 빨라지거나 느려지는 투사체가 이번 갱신에 곱할 속도 배율
    [[nodiscard]] double Gen1SpeedStepFactor(double changePctPerSecond, double deltaSec) noexcept;

    // 밀치기 세기: 중심에서 가까우면 knockbackMorePctAtMinDist, 거리 한도에서 ...AtMaxDist, 그 사이는 선형 보간.
    [[nodiscard]] double Gen1KnockbackMagnitude(const Gen1CastSource& source, double distanceSkyrim,
        double baseMagnitude = kGen1KnockbackBaseMagnitude) noexcept;

    // 남은 사거리 안에서 부딪혔는지. 갱신 사이에 사거리를 넘어 부딪힌 것이면 넘긴 거리를, 아니면 0을 돌려준다.
    [[nodiscard]] constexpr double Gen1RangeOvershoot(double remaining, double step) noexcept { return step > remaining ? step - remaining : 0.0; }

    // 투사체(S1) 실행 계획: 피해원 역할과 값에서 정한다(젬 이름을 보지 않음).
    struct Gen1ProjectilePlan
    {
        int primary = -1;
        int impactExplosion = -1;   // OnProjectileImpact: 적·지형 충돌에서 폭발. 사거리 끝에서는 터지지 않고 꺼진다
        int terrainExplosion = -1;  // OnTerrainCollision: 지형 충돌에서만 폭발
        int chilledHitChunks = -1;  // OnChilledOrFrozenHit: 냉각·동결된 적을 맞히면 얼음 덩이
        bool pulsesInArea = false;  // 주 피해원이 적중 주기와 반경을 가짐(구형 번개): 직접 적중 대신 주기 범위 피해
        bool passesThroughEnemies = false;
        double lifetimeSec = 0.0;   // 0이면 데이터에 수명 없음
        double maxRangeSkyrim = 0.0;  // 0이면 데이터에 사거리 없음
        // 주입을 소모한 시전에만 있는 피해원
        int lodgedExplosion = -1;       // 적에게 박힌 뒤 터짐(관통·분기·연쇄보다 먼저)
        int dissipationExplosion = -1;  // 투사체가 사라지는 자리에서 터짐
        int pathGround = -1;            // 지나간 자리의 점화 지대
    };

    [[nodiscard]] Gen1ProjectilePlan MakeGen1ProjectilePlan(const Gen1CastData& data) noexcept;
}
