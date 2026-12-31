#pragma once

#include "core/BowGemStats.h"
#include "core/CrossbowMagazine.h"
#include "core/Warcries.h"
#include "core/InputAssignment.h"
#include "core/NativeBinding.h"
#include "core/ProjectileStats.h"
#include "core/ProjectileTravel.h"
#include "core/SkillSystem.h"

#include <map>
#include <memory>
#include <unordered_map>

namespace SkyrimPoE::Core
{
    struct BowCriticalHit
    {
        bool critical = false;
        double damageMult = 1.0;
        TargetCriticalBonus targetBonus;
    };

    // A에서 확정한다. 발사 뒤 장비·칸·젬을 바꿔도 이 값은 바뀌지 않는다.
    // Paid on the main tick. Hooks only pass this token through to the impact queue.
    struct RainRelease
    {
        std::uint64_t generation{}, run{};
        double bowRainIncreasedPct{};
        bool paid{}, frenzy{}, doubledFrenzy{};
        unsigned loadedBolts{}, extraRain{}, reloadMs{};
        double movementReductionPct{}, releasedAt{};
        std::uint64_t hailShot{};
    };
    struct BowShotSnapshot
    {
        ResolvedInput input;
        std::uint8_t level = 1;
        std::uint32_t weaponId = 0;
        std::uint32_t ammoId = 0;
        NativeAttackAugmentStats supports;
        double attackDamageMult = 1.0;
        WeaponLocalStats weapon;    // 쏜 무기 자체의 옵션
        WeaponHitScale weaponHit;   // 그 옵션이 이 화살의 피해에 주는 배율. 연결한 발사는 다른 장비의 고정 피해도 든다
        SkillResourceCost cost;
        double projectileAilmentChanceIncPct = 0.0;
        std::optional<BowGemStats> gemStats;
        std::shared_ptr<const StatSnapshot> stats;
        BowCriticalHit criticalHit;
        bool nativeShot = false;  // 스킬 칸에 연결하지 않은 원본 화살·볼트. 쏜 무기의 옵션만 따라간다
        bool repeats = false;  // 이중날개 활: 이 발사를 한 번 더 되풀이한다
        double aimedRoll = -1;  // 조준 사격 석궁: 치명타 난수를 남겨 두고 맞은 거리에서 확률을 정한다
        double pierceEachHitPct = 0.0;   // 패시브 관통. 맞을 때마다 굴린다(보조의 확률은 supports에 있고 한 번만 굴린다)
        double extraForkChancePct = 0.0;
        unsigned fragments = 0;  // 이 볼트가 흩어지는 파편 수. 엔진이 쏜 볼트까지 센다
        std::shared_ptr<RainRelease> rain;
        std::optional<WarcryEmpowerment> empowerment;
        bool perfectSnipe = false;
        std::uint64_t snipeGeneration{}, snipeRun{};
        bool repeatedShot = false;
        std::shared_ptr<BowUse> prepared;
        std::uint64_t releaseGeneration{}, releaseRun{};
        bool mirage{}, tornadoCopy{};
        bool unlinkedBow{}; // A basic arrow, never a failed release converted to a native fallback.
        [[nodiscard]] bool CanPrepare() const noexcept
        {
            if (repeatedShot || rain) return false;
            if (gemStats) return gemStats->repeatable && !gemStats->UsesCrossbow();
            return nativeShot ? unlinkedBow : ParseAttackBindingId(input.gemId) == NativeAttackKind::BowShot;
        }
        bool ApplyPrepared(BowPreparation& power)
        {
            if (!CanPrepare()) return false;
            auto use = power.Take(true, gemStats && gemStats->sustained);
            if (!use.ice && !use.repeats) return false;
            if (use.ice && gemStats) gemStats->extraColdConversion = use.ice->convert;
            prepared = std::make_shared<BowUse>(std::move(use));
            return true;
        }
        [[nodiscard]] double IceConversion() const noexcept
        {
            if (supports.dealNoElemental) return 0;
            if (gemStats) return gemStats->extraColdConversion;
            return prepared && prepared->ice ? prepared->ice->convert : 0.0;
        }
        // Decision 402 restores the skill's own conversion on direct hits. Retain Ice-Tipped
        // Arrows' share of the physical damage that was left after the skill conversion.
        [[nodiscard]] DamagePacket WeaponPacket(const WeaponHitScale& scale, double damage) const noexcept
        {
            auto packet = scale.Split(damage);
            const auto remaining = 1.0 - (gemStats ? std::clamp(gemStats->primaryElementFraction, 0.0, 1.0) : 0.0);
            const auto ratio = remaining * std::clamp(IceConversion(), 0.0, 1.0);
            auto& physical = packet.byType[static_cast<std::size_t>(DamageType::Physical)];
            auto& cold = packet.byType[static_cast<std::size_t>(DamageType::Cold)];
            cold.min += physical.min * ratio;
            cold.max += physical.max * ratio;
            physical.min *= 1 - ratio;
            physical.max *= 1 - ratio;
            return packet;
        }
        std::uint64_t magazineWeapon{};
        [[nodiscard]] double ReloadSeconds() const noexcept
        {
            // Same fallback as HailSourceFor for unmapped vanilla crossbows.
            return (weapon.reloadMs ? weapon.reloadMs : 800u) / 1000.0;
        }
        [[nodiscard]] bool PlacesField() const noexcept { return gemStats && gemStats->field.has_value(); }
        // 엔진 화살은 맞은 자리와 상대만 알려 주고, 피해는 우리가 따로 준다.
        [[nodiscard]] bool MarksOnly() const noexcept { return rain || fragments != 0 || PlacesField(); }

        // The physical bolt and all of its fragments inherit this one launch roll.
        template <class Roll>
        void RollPassiveFork(double chancePct, Roll&& roll)
        {
            if (!rain && !supports.forkEnabled && chancePct > 0.0) supports.forkEnabled = roll() < chancePct;
        }

        // 스킬 칸에 연결한 발사가 받는 투사체 패시브. 발사마다 한 번 부른다. roll은 [0, 1).
        // 0.5 비교판에서는 활 전용 패시브만 받는다.
        template <class Roll>
        void AddPassiveProjectiles(const PassiveStatTotals& p, bool bolt, bool lightningSkill, Roll&& roll)
        {
            const double extraPct = (p.choiceRules ? 100.0 * std::clamp(p.additionalProjectiles, 0.0, 15.0) +
                p.additionalProjectileChancePct : 0.0) + (bolt ? 0.0 : p.bowExtraArrowChancePct);
            if (extraPct > 0.0) supports.additionalProjectiles = static_cast<std::uint8_t>(std::min<double>(
                supports.additionalProjectiles + std::floor(extraPct / 100.0 + roll()), kMaxAdditionalProjectiles));
            supports.pierceCount = static_cast<std::uint8_t>(std::clamp(
                supports.pierceCount + (bolt ? 0 : p.bowExtraPierce), 0, kMaxPierceCount));
            if (!p.choiceRules) return;
            pierceEachHitPct = std::clamp(p.projectilePierceChancePct, 0.0, 100.0);
            extraForkChancePct = p.additionalForkProjectileChancePct;
            if (lightningSkill) supports.chainCount = RollCastChainCount(supports.chainCount, p.additionalChainChancePct, roll);
        }
    };

    // 엔진은 자기 치명타를 이미 계산한다. 연결한 공격의 PoE 치명타는 발사 때의 능력치로 따로 판정한다.
    [[nodiscard]] BowCriticalHit ResolveBowCriticalHit(const BowShotSnapshot& shot, double rollPct, double distanceScale = 0) noexcept;
    [[nodiscard]] BowCriticalHit BowImpactCritical(const BowShotSnapshot& shot, bool engineCritical) noexcept;
    // 조준 사격 석궁은 맞은 거리에서 치명타 확률을 정한다. 나머지는 발사할 때 정한 결과를 그대로 쓴다.
    [[nodiscard]] BowCriticalHit BowCriticalAt(const BowShotSnapshot& shot, double travelledSkyrim) noexcept;
    // 이중날개 활: 반복할 수 있는 활 공격을 chancePct의 확률로 한 번 더 쏜다. 비를 내리는 스킬은 되풀이하지 않는다. rollPct는 [0, 100).
    [[nodiscard]] inline bool RepeatsBowAttack(const BowShotSnapshot& shot, bool repeatable, double chancePct, double rollPct) noexcept
    {
        return repeatable && !shot.rain && rollPct < chancePct;
    }
    // 되풀이한 공격은 비용이 없고 치명타를 새로 판정한다. 다시 되풀이하지 않는다.
    [[nodiscard]] BowShotSnapshot RepeatedBowShot(const BowShotSnapshot& shot, double critRollPct);
    [[nodiscard]] constexpr bool BowHooksAvailable(bool fire, bool launch, bool impact, bool damage) noexcept
    {
        return fire && launch && impact && damage;
    }

    // B의 LaunchData와 엔진이 처음 만든 화살에서 복사한다. 게임 객체의 주소는 보관하지 않는다.
    struct BowLaunchSource
    {
        std::uint32_t projectileBaseId{}, ammoId{}, enchantmentId{}, poisonId{};
        std::uint32_t baseEnchantmentId{};  // 실제 화살의 enchantItem이 비어 있을 때 무기 효과와 짝짓는 용도
        std::uint32_t cellId{}, worldspaceId{};
        std::array<float, 3> origin{}, direction{};
        float weaponDamage{}, scale{ 1.0f }, speedMultiplier{ 1.0f };
        float range{};  // 이 활이 정한 사거리. 0이면 투사체 폼의 값 그대로 쓴다. 튕기거나 관통한 뒤에도 이어서 센다.
    };

    // 스카이림의 화살은 원래 사거리(120000)만큼 날지만, 적이 움직이는 구역은 플레이어의 셀에서 두 칸까지다.
    // 사거리 증감은 그 거리를 기준으로 잡아야 실제로 짧아진다(결정 549).
    inline constexpr double kArrowReach = 8192.0;
    [[nodiscard]] inline float ArrowRange(double increasedPct) noexcept
    {
        return std::isfinite(increasedPct) && increasedPct != 0.0
            ? static_cast<float>(kArrowReach * std::max(0.05, 1.0 + increasedPct / 100.0)) : 0.0f;
    }

    enum class BowFlightKind { Primary, Volley, Pierce, Fork, Chain };
    [[nodiscard]] constexpr bool IsBowRelaunch(BowFlightKind kind) noexcept
    {
        return kind == BowFlightKind::Pierce || kind == BowFlightKind::Fork || kind == BowFlightKind::Chain;
    }

    // hostileEnemy는 동료·소환을 제외한 현재 적대 여부다. 수동 조준한 첫 화살만 비적대 적중을 허용한다.
    [[nodiscard]] bool SuppressBowActorHit(BowFlightKind kind, bool targetIsPlayer, bool hostileEnemy, bool alreadyHit) noexcept;
    [[nodiscard]] std::array<float, 3> BowImpactDirection(const std::array<float, 3>& velocity,
        const std::array<float, 3>& hitDirection, const std::array<float, 3>& launchDirection) noexcept;
    // 맞은 지점을 기준으로 진행 방향이 액터의 로컬 경계 상자를 벗어날 때까지의 거리.
    [[nodiscard]] float BowExitDistance(const std::array<float, 3>& localImpact, const std::array<float, 3>& localDirection,
        const std::array<float, 3>& min, const std::array<float, 3>& max, float contactMargin = 0.0f) noexcept;

    // 최초·다중 화살은 각각 한 벌을 갖고, 재발사는 부모의 남은 예산과 적중 이력을 이어받는다.
    struct BowArrowFlight
    {
        float power = 1.0f;
        std::uint8_t remainingPierce = 0;
        std::uint8_t remainingChain = 0;
        double pierceChancePct = 0.0;
        double pierceEachHitPct = 0.0;
        bool canFork = false;
        bool forked = false;
        unsigned piercedEnemies = 0;
        std::vector<std::uint32_t> alreadyHit;
        BowLaunchSource source;
        BowFlightKind kind = BowFlightKind::Primary;
        [[nodiscard]] double DrawnWeaponDamage() const noexcept { return static_cast<double>(source.weaponDamage) * power; }
        bool retriedBody = false;  // 같은 파생 궤적의 첫 충돌 복구를 한 번만 허용한다.
        ProjectileTravel travel;
        void FinishSegment(const std::array<float, 3>& at, double engineDistance) noexcept
        {
            const auto& origin = source.origin;
            travel.Advance(std::hypot(at[0] - origin[0], at[1] - origin[1], at[2] - origin[2]), engineDistance);
        }
    };

    [[nodiscard]] inline BowArrowFlight InitialBowFlight(const BowShotSnapshot& shot, float power)
    {
        BowArrowFlight flight;
        flight.power = power;
        flight.remainingPierce = shot.supports.pierceCount;
        flight.pierceChancePct = shot.supports.pierceChancePct;
        flight.pierceEachHitPct = shot.pierceEachHitPct;
        flight.remainingChain = shot.gemStats && shot.gemStats->arrowCannotChain ? 0 : shot.supports.chainCount;
        flight.canFork = shot.supports.forkEnabled;
        return flight;
    }

    struct BowArrowHit
    {
        std::uint64_t shotId;
        std::shared_ptr<const BowShotSnapshot> shot;
        BowArrowFlight flight;
        bool applyEffects;
        BowCriticalHit criticalHit;
        bool suppressed = false;
        bool retryPastActor = false;
        bool canConsumeFreeze = false;
        bool consumedFreeze = false;
        bool continued = false;  // An actual pierce, fork or chain. A chance or an unused chain count is insufficient.
    };

    struct SnipeExplosion
    {
        double damage{}, radiusSkyrim{}, coldFraction{};
    };
    [[nodiscard]] std::optional<SnipeExplosion> PlanSnipeExplosion(const BowArrowHit& hit, double directDamage,
        double radiusMultiplier) noexcept;

    // 스킬 칸을 다시 읽지 않고 발사 시점의 연결과 엔진에서 확인한 결과만 보관한다.
    struct BowShotReport
    {
        std::uint64_t shotId{}, binding{};
        std::uint8_t slot{};
        std::uint32_t primary{}, extra{}, plannedExtra{}, pierces{}, hits{};
        bool volleyPending{}, multishot{}, pierce{};
        double changedAt{};
        bool operator==(const BowShotReport&) const = default;
    };

    [[nodiscard]] double BowSupportScale(const NativeAttackAugmentStats& supports, bool forked, bool pierced) noexcept;
    [[nodiscard]] double BowHitScale(const BowArrowHit& hit, double critMult) noexcept;
    // 엔진의 적중 계산을 거치지 않고 발사 때 기록한 무기 피해로 낸 피해. 땅에 떨어지는 공격과 파편이 쓴다.
    [[nodiscard]] double BowRecordedDamage(const BowArrowHit& hit, double critMult) noexcept;
    // Apply after capturing the ailment basis. A lightning beam starts at hop zero.
    [[nodiscard]] double BowAfterChainDamageMult(const BowArrowHit& hit, unsigned lightningBeamHop = 0) noexcept;

    // 관통 → 갈래 → 연쇄 순서로 다음 화살에 넘길 남은 예산과 적중 이력을 확정한다.
    [[nodiscard]] std::optional<BowArrowFlight> NextBowFlight(const BowArrowFlight& parent,
        std::uint32_t targetId, double pierceRollPct);
    [[nodiscard]] std::optional<BowArrowFlight> RetryBowFlightPastActor(const BowArrowFlight& flight, std::uint32_t targetId);

    // 모든 호출을 런타임의 같은 잠금으로 보호한다. 게임 객체는 저장하지 않는다.
    class BowShotState
    {
    public:
        // B0 탐침에서 화살 핸들을 보존하는 상한과 같다. 재발사로 연장하지 않는다.
        static constexpr double kLifetimeSec = 60.0;

        void PublishResources(double magicka, double health) noexcept;
        [[nodiscard]] SkillResourceCost AvailableResources(std::uint64_t exclude = 0) const noexcept;
        // The clone's first projectile must settle immediately or be destroyed, before launching siblings.
        [[nodiscard]] std::optional<SkillResourceCost> PayMirage(std::uint64_t shotId) noexcept;
        [[nodiscard]] std::uint64_t Epoch() const noexcept { return epoch_; }
        void ForgetUnbound(std::uint32_t handle, std::uint64_t epoch) noexcept;
        // A에서 1회. 0이면 이번에는 엔진 화살만 나간다.
        [[nodiscard]] std::uint64_t Begin(BowShotSnapshot snapshot, double now);
        [[nodiscard]] std::uint64_t BeginNative(std::uint32_t weapon, std::uint32_t ammo,
            std::shared_ptr<const StatSnapshot> stats, double now, bool matchedWeapon = true,
            bool basicBow = false, std::uint64_t generation = 0, std::uint64_t run = 0);
        [[nodiscard]] std::shared_ptr<const BowShotSnapshot> FindShot(std::uint64_t shotId, double now) const noexcept;

        // B가 유효한 화살 핸들을 돌려줘야 차감할 비용이 된다. 같은 발사의 추가 화살은 무료다.
        bool AttachArrow(std::uint64_t shotId, std::uint32_t handle, BowArrowFlight flight, double now,
            WarcryEmpowerment (*takeAttack)() = nullptr, bool (*prepare)(BowShotSnapshot&) = nullptr);
        [[nodiscard]] bool TracksArrow(std::uint32_t handle, double now) const noexcept;
        [[nodiscard]] bool OwnsChild(std::uint64_t shotId, std::uint32_t handle, double now) const noexcept;
        void CancelUnpaid(std::uint64_t shotId) noexcept;
        void FinishLaunch(std::uint64_t shotId) noexcept;  // A 복귀. 화살 없는 발사의 예약 취소.
        void FinishVolley(std::uint64_t shotId, double now) noexcept;
        [[nodiscard]] BowShotReport LatestReport(std::uint64_t binding = 0) const noexcept;
        // 주 틱에서 실제 잔액을 알린 뒤 정산한다. 이미 적중한 발사는 남은 자원까지 지불한다.
        // 비용을 못 낸 발사는 젬의 효과를 잃고, 쏜 무기의 옵션만 따라가는 평범한 화살이 된다.
        [[nodiscard]] SkillResourceCost TakeCommittedCost(
            std::vector<std::shared_ptr<const BowShotSnapshot>>* rainReleases = nullptr,
            bool (*commitGrenade)(BowShotSnapshot&) = nullptr);

        // 모든 화살의 피해·액터 효과는 실제 HitData에서만 확정한다.
        [[nodiscard]] std::optional<BowArrowHit> TakeActorHit(std::uint32_t handle, double now,
            std::uint32_t targetId, bool targetIsPlayer, bool isHostile, bool predicted = false);
        [[nodiscard]] std::optional<BowArrowHit> InspectContact(std::uint32_t handle, double now,
            std::uint32_t targetId, bool targetIsPlayer, bool isHostile, bool playerOwned = true);
        [[nodiscard]] std::optional<BowArrowHit> TakeTerrainImpact(std::uint32_t handle, double now);
        using Interceptor = bool (*)(std::uint64_t, const BowShotSnapshot&, const BowArrowFlight&, const std::array<float, 3>&);
        // A flight absorbed by a tornado is already spent when HitData arrives.
        [[nodiscard]] bool Intercept(std::uint32_t handle, double now, const std::array<float, 3>& at, Interceptor capture);
        void AdvanceReload(double seconds) noexcept { magazine_.Advance(seconds); }
        [[nodiscard]] CrossbowMagazine::Status MagazineStatus(std::uint64_t weapon, std::uint64_t instance,
            unsigned capacity, bool& pending) const noexcept;
        void Expire(double now);
        void Reset() noexcept;

    private:
        std::uint64_t RegisterShot(BowShotSnapshot snapshot, double now);
        static constexpr std::size_t kRecentShots = 12;
        std::array<BowShotReport, kRecentShots> reports_{};
        BowShotReport* ReportFor(std::uint64_t shotId) noexcept;

        enum class Payment { Reserved, Due, Paid };
        struct Shot
        {
            std::shared_ptr<const BowShotSnapshot> snapshot;
            double expiresAt;
            Payment payment = Payment::Reserved;
            bool applied = false;
            std::vector<std::uint32_t> snipeTargets;
            // CaptureFirst가 원본 스냅숏의 수명으로 사수 원인을 추적한다.
            std::shared_ptr<const BowShotSnapshot> launchOwner;
        };
        struct Arrow
        {
            std::uint64_t shotId;
            BowArrowFlight flight;
            bool hitTaken = false;
            bool effectsTaken = false;
            bool stoppedOnActor = false;
        };
        [[nodiscard]] bool MakeNative(std::uint64_t shotId, Shot& shot);
        enum class ImpactSource { HitData, Prediction, Contact, Terrain };
        std::optional<BowArrowHit> TakeImpact(std::uint32_t handle, double now, ImpactSource source,
            std::uint32_t targetId, bool targetIsPlayer, bool isHostile, bool playerOwned = true);

        std::uint64_t nextShot_ = 0;  // Reset 뒤에 복귀한 옛 훅이 새 발사를 찾지 못하게 계속 증가한다.
        std::map<std::uint64_t, Shot> shots_;  // B가 돌아오는 순서와 무관하게 A 발사 순서로 잔액을 배정한다.
        std::unordered_map<std::uint32_t, Arrow> arrows_;
        std::uint64_t epoch_ = 0;
        SkillResourceCost pools_;
        CrossbowMagazine magazine_;
        std::uint64_t pendingMagazine_{};
    };
}
