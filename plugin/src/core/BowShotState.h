#pragma once

#include "core/BowGemStats.h"
#include "core/InputAssignment.h"
#include "core/NativeBinding.h"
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
        std::uint8_t quality{};
        double bowRainIncreasedPct{};
        bool paid{}, frenzy{};
        unsigned loadedBolts{}, extraRain{}, reloadMs{};
        double movementReductionPct{}, releasedAt{};
        std::uint64_t hailShot{};
        double aimedRoll = -1;
    };
    struct BowShotSnapshot
    {
        ResolvedInput input;
        std::uint8_t level = 1;
        std::uint32_t weaponId = 0;
        std::uint32_t ammoId = 0;
        NativeAttackAugmentStats supports;
        double attackDamageMult = 1.0;
        SkillResourceCost cost;
        double projectileAilmentChanceIncPct = 0.0;
        std::optional<BowGemStats> gemStats;
        std::shared_ptr<const StatSnapshot> stats;
        BowCriticalHit criticalHit;
        bool nativeBolt = false;
        std::shared_ptr<RainRelease> rain;
    };

    // 엔진은 자기 치명타를 이미 계산한다. 연결한 공격의 PoE 치명타는 발사 때의 능력치로 따로 판정한다.
    [[nodiscard]] BowCriticalHit ResolveBowCriticalHit(const BowShotSnapshot& shot, double rollPct, double distanceScale = 0) noexcept;
    [[nodiscard]] BowCriticalHit BowImpactCritical(const BowShotSnapshot& shot, bool engineCritical) noexcept;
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
    };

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

    struct BowArrowHit
    {
        std::uint64_t shotId;
        std::shared_ptr<const BowShotSnapshot> shot;
        BowArrowFlight flight;
        bool applyEffects;
        BowCriticalHit criticalHit;
        bool suppressed = false;
        bool retryPastActor = false;
    };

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
        [[nodiscard]] SkillResourceCost AvailableResources() const noexcept;
        [[nodiscard]] std::uint64_t Epoch() const noexcept { return epoch_; }
        void ForgetUnbound(std::uint32_t handle, std::uint64_t epoch) noexcept;
        // A에서 1회. 0이면 이번에는 엔진 화살만 나간다.
        [[nodiscard]] std::uint64_t Begin(BowShotSnapshot snapshot, double now);
        [[nodiscard]] std::uint64_t BeginBolt(std::uint32_t weapon, std::uint32_t ammo,
            std::shared_ptr<const StatSnapshot> stats, double now);
        [[nodiscard]] std::shared_ptr<const BowShotSnapshot> FindShot(std::uint64_t shotId, double now) const noexcept;

        // B가 유효한 화살 핸들을 돌려줘야 차감할 비용이 된다. 같은 발사의 추가 화살은 무료다.
        bool AttachArrow(std::uint64_t shotId, std::uint32_t handle, BowArrowFlight flight, double now);
        [[nodiscard]] bool TracksArrow(std::uint32_t handle, double now) const noexcept;
        [[nodiscard]] bool OwnsChild(std::uint64_t shotId, std::uint32_t handle, double now) const noexcept;
        void CancelUnpaid(std::uint64_t shotId) noexcept;
        void FinishLaunch(std::uint64_t shotId) noexcept;  // A 복귀. 화살 없는 발사의 예약 취소.
        void FinishVolley(std::uint64_t shotId, double now) noexcept;
        [[nodiscard]] BowShotReport LatestReport(std::uint64_t binding = 0) const noexcept;
        // 주 틱에서 실제 잔액을 알린 뒤 정산한다. 이미 적중한 발사는 남은 자원까지 지불한다.
        [[nodiscard]] SkillResourceCost TakeCommittedCost(
            std::vector<std::shared_ptr<const BowShotSnapshot>>* rainReleases = nullptr);

        // 모든 화살의 피해·액터 효과는 실제 HitData에서만 확정한다.
        [[nodiscard]] std::optional<BowArrowHit> TakeActorHit(std::uint32_t handle, double now,
            std::uint32_t targetId, bool targetIsPlayer, bool isHostile, bool predicted = false);
        [[nodiscard]] std::optional<BowArrowHit> InspectContact(std::uint32_t handle, double now,
            std::uint32_t targetId, bool targetIsPlayer, bool isHostile, bool playerOwned = true);
        [[nodiscard]] std::optional<BowArrowHit> TakeTerrainImpact(std::uint32_t handle, double now);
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
        };
        struct Arrow
        {
            std::uint64_t shotId;
            BowArrowFlight flight;
            bool hitTaken = false;
            bool effectsTaken = false;
            bool stoppedOnActor = false;
        };
        enum class ImpactSource { HitData, Prediction, Contact, Terrain };
        std::optional<BowArrowHit> TakeImpact(std::uint32_t handle, double now, ImpactSource source,
            std::uint32_t targetId, bool targetIsPlayer, bool isHostile, bool playerOwned = true);

        std::uint64_t nextShot_ = 0;  // Reset 뒤에 복귀한 옛 훅이 새 발사를 찾지 못하게 계속 증가한다.
        std::map<std::uint64_t, Shot> shots_;  // B가 돌아오는 순서와 무관하게 A 발사 순서로 잔액을 배정한다.
        std::unordered_map<std::uint32_t, Arrow> arrows_;
        std::uint64_t epoch_ = 0;
        SkillResourceCost pools_;
    };
}
