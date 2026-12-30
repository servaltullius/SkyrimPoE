#pragma once

#include "core/AilmentSystem.h"
#include "core/CharmSystem.h"
#include "core/DataPack.h"
#include "core/StatEngine.h"
#include "core/Types.h"
#include "runtime/CombatHooks.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace SkyrimPoE::Core
{
    struct TriggeredSpellCast;
    struct TotemShot;
}

namespace SkyrimPoE::Runtime
{
    struct FieldScene;
    // 5단계(결정 163): 핵심 상태이상 5종 런타임 실행기
    // - 0.25s 주 갱신 DoT 틱(점화·출혈·중독)
    // - kTemporary SpeedMult + CarryWeight 0.01 미세 펄스로 안전한 냉각/빙결 적용 및 100% 원복
    // - Berek's Respite 처치 시 점화·감전 주변 전파
    class AilmentRuntime
    {
    public:
        // 원본 적중에서 EstimateVanillaHitPoe로 얻은 값을 지속 피해와 흡수의 PoE 피해로 바꾸는 배율(결정 553).
        [[nodiscard]] static double VanillaHitDamageScale(std::uint32_t exileLevel) noexcept;

        static void Initialize(
            Core::StatEngine* statEngine,
            Core::CharmSystem* charmSystem,
            const Core::DataPack* dataPack,
            const Core::Config* config);

        // 주 갱신 스레드 틱: 0.25s 주기 DoT 적용 및 SpeedMult 동기화/원복
        static void Tick(double deltaSec, bool gamePaused);
        static void ApplyTotemBuildup(RE::Actor* target, Core::DamageType type, double dealtSkyrim,
            const Core::TotemShot& shot, const Core::StatSnapshot& stats, std::uint64_t generation);
        static void CreateJaggedGround(RE::Actor* target, float radius, std::uint64_t generation);
        static void CreateConsecratedGround(RE::Actor* target, std::uint64_t generation);
        [[nodiscard]] static bool OnConsecratedGround(RE::Actor* actor);
        // 점화 지대: 안에 선 적에게 asThough 피해를 준 것처럼 인화성을 거듭 쌓는다. 겹치면 가장 센 지대 하나만 적용한다.
        static void CreateIgnitedGround(const RE::NiPoint3& center, float radius, double seconds,
            const Core::DamagePacket& asThough, bool generatesMetaEnergy, std::uint64_t generation);
        // 얼음 지대: 안에 선 적을 냉각한다.
        static void CreateChilledGround(const RE::NiPoint3& center, float radius, double seconds, std::uint64_t generation);
        // 추가 감속도 같은 임시 SpeedMult 장부로 복원한다. 주 갱신에서만 호출한다.
        static void RefreshFieldSpeed(RE::Actor* actor);
        struct Surface { Core::DamagePacket fire; bool cold{}; };
        [[nodiscard]] static Surface OverlappingGround(const RE::NiPoint3& center, float radius, std::uint64_t generation);

        // 전역 확률에 더하는 공격·주문 한정 확률을 고른다.
        enum class HitKind : std::uint8_t
        {
            Attack,  // 근접·활·사이클론 타격
            Spell,   // 손 시전·발동 주문, 투사체 주문
            Other,   // 공격도 주문도 아닌 적중(철의 수호의 방출)
        };

        struct SpellDamage : Core::DamagePacket
        {
            bool fireSpell = false;
            double projectileAilmentChanceIncPct = 0.0;
            // P4b-2: 세대 1 피해원의 상태 이상 스탯과 스킬별 원소 관통(기본값은 영향 없음, 세대 0 그대로)
            Core::SkillAilmentModifiers skillAilments{};
            Core::DamageTypeValues skillPenetrationPct{};
        };

        struct SpellHit
        {
            Core::TargetCriticalBonus targetCritical;
            SpellDamage poeDamage;
            double skyrimDamagePerPoe = 0.0;
            double skyrimDamage = 0.0;
            double igniteChancePct = 0.0;
            bool isCrit = false;
            bool starforgeShock = false;
            std::optional<Core::DamageType> resolvedDominantType;
            double projectileHitFactor = 1.0;  // not part of the ailment basis
        };

        [[nodiscard]] static SpellHit RollSpellHit(const Core::TriggeredSpellCast& cast,
            double damageRoll01, double critRoll01, double damageMultiplier = 1.0) noexcept;
        static bool ResolveTargetAilmentExtra(RE::Actor* target, Core::DamagePacket& packet);
        static bool DealSpellHit(RE::Actor* target, const SpellHit& hit, Core::DamageType dominantType, bool isDirectHit);
        static std::size_t ExecuteSpellNova(const RE::NiPoint3& origin, float radius, const SpellHit& hit,
            RE::FormID vfxId, Core::DamageType dominantType);

        // generatesMetaEnergy: 이 타격의 점화·감전·동결이 원소 상태 이상 시 시전 에너지를 만드는지(P4b-3).
        // 기본값은 만들지 않음이다. 플레이어가 직접 낸 타격(세대 1 주문·사이클론·무기·연결된 원본 주문)만 참으로 넘기고,
        // 메타가 발동한 적중과 시험의 직접 호출은 넘기지 않는다.
        // 피해가 확인된 타격은 사망 동작을 시작한 대상도 포함한다. DeathListener는
        // 주 갱신 큐에서 이 타격의 상태를 읽은 뒤 지운다.
        static Core::AilmentApplyResult ApplyPlayerHitAilments(
            RE::Actor* target,
            const Core::DamagePacket& poeDamage,
            bool isCrit,
            HitKind hitKind,
            double igniteChancePct = 0.0,
            bool starforgeShock = false,
            double bleedChancePct = 0.0,
            double poisonChancePct = 0.0,
            double shockChancePct = 0.0,
            bool fireSpell = false,
            double projectileAilmentChanceIncPct = 0.0,
            const Core::SkillAilmentModifiers& skillAilments = {},
            const Core::DamageTypeValues* skillPenetrationPct = nullptr,
            bool generatesMetaEnergy = false, Core::PassiveFlags preHitLife = {},
            std::uint64_t generation = CombatHooks::CombatGeneration(),
            std::shared_ptr<const Core::StatSnapshot> launchStats = {});
        static Core::AilmentApplyResult ApplyPlayerHitAilments(
            RE::Actor* target, const SpellDamage& damage, bool isCrit, HitKind kind,
            double igniteChancePct, bool starforgeShock, bool generatesMetaEnergy = false, Core::PassiveFlags preHitLife = {});

        struct PlayerAilmentOutcome
        {
            bool ailmentApplied = false;
            bool purifyingCharmTriggered = false;
        };

        // 적 공격으로 플레이어에게 상태이상이 걸릴 때 정화의 참·면역 판정 및 실제 플레이어 상태이상 부여(C-22, N-3)
        // skyrimHitDamage > 0이면 해당 피해량 기준으로 점화/출혈 DoT 강도를 산정한다.
        // combatGeneration: 피격을 받은 전투 세대. 주면 되돌리기 뒤 늦게 도착한 피격이 새 세계의 호신부를 쓰지 않는다.
        static PlayerAilmentOutcome TryApplyEnemyAilmentToPlayer(
            Core::AilmentKind kind,
            double skyrimHitDamage = 0.0,
            std::optional<std::uint64_t> combatGeneration = std::nullopt);

        // CombatHooks의 마법 지속 피해와 같은 매지카 예약으로 ES 잔여 피해를 분배한다.
        [[nodiscard]] static double ApplyPlayerDotMindOverMatter(
            double rawAfterEs, double difficultyMultiplier, RE::PlayerCharacter* player) noexcept;

        // 플레이어가 적의 감전에 걸려 있을 때 받는 피해 증폭 배율
        [[nodiscard]] static double PlayerShockDamageMultiplier() noexcept;

        struct PlayerAilmentTimers
        {
            double ignite = 0.0;
            double bleed = 0.0;
            double shock = 0.0;
            double chill = 0.0;
            double freeze = 0.0;
            double chillEffectMultiplier = 1.0;
        };
        [[nodiscard]] static PlayerAilmentTimers GetPlayerAilmentTimers() noexcept;
        // 지정한 시험 표적의 적중에서 점화 또는 감전 난수를 0으로 둔다. 표적 0이면 끈다.
        static void SetPassiveRollTargetForTest(RE::FormID targetId) noexcept;
        static void SetAilmentRollTargetForTest(RE::FormID targetId, Core::AilmentKind kind) noexcept;
        // AutoTest 전용(P4b-4 전령 시험): 대상에 동결·감전을 바로 건다.
        static void ForceFreezeForTest(RE::FormID targetId, double durationSec);
        static void ForceShockForTest(RE::FormID targetId, double durationSec);
        static void ForceIgniteForTest(RE::FormID targetId, double damagePerSecPoe, double durationSec);

        // 스레드 안전 감전 증폭 배율 조회
        [[nodiscard]] static double ShockDamageMultiplier(RE::FormID actorId) noexcept;
        static void IntimidateWhenHit(RE::Actor* enemy, const Core::PassiveStatTotals& passives, std::uint64_t generation);
        static void DazeOnBlock(RE::Actor* attacker, const Core::PassiveStatTotals& passives, std::uint64_t generation);
        static void WitherOnEntry(RE::Actor* actor, const Core::PassiveStatTotals& passives);
        static Core::EnemyDebuffs Debuffs(RE::FormID actorId);
        [[nodiscard]] static double EnemyAccuracyFactor(RE::FormID actorId) noexcept;
        [[nodiscard]] static double PlayerEvasion(const Core::StatSnapshot& stats) noexcept;
        [[nodiscard]] static bool IsFrozen(RE::FormID actorId) noexcept;
        [[nodiscard]] static bool IsChilledOrFrozen(RE::FormID actorId) noexcept;
        [[nodiscard]] static bool IsIgnited(RE::FormID actorId) noexcept;
        [[nodiscard]] static double ChillSlowRatio(RE::FormID actorId) noexcept;
        [[nodiscard]] static bool HasElementalAilment(RE::FormID actorId, Core::AilmentKind kind) noexcept;
        // 스킬이 소모할 수 있는 상태 이상(동결·감전·점화 순으로 하나)
        [[nodiscard]] static std::optional<Core::AilmentKind> ConsumableAilment(RE::FormID actorId) noexcept;
        // 소모했으면 참. 희귀·고유 적과 보스의 동결은 소모해도 풀리지 않아 여러 번 소모할 수 있다.
        [[nodiscard]] static bool ConsumeAilment(RE::Actor* target, Core::AilmentKind kind);
        // 활 적중 훅에서는 상태만 소모하고 엔진 속도 갱신은 주 스레드로 미룬다.
        [[nodiscard]] static bool ConsumeSnipeFreeze(RE::Actor* target, std::uint64_t generation);
        [[nodiscard]] static bool IsApplyingBleed(RE::FormID actor) noexcept;
        [[nodiscard]] static std::optional<Core::ActorAilmentState> GetStateCopy(RE::FormID actorId);

        // DeathListener 호출: SpeedMult 원복 + Berek's Respite 점화·감전 전파 (victim null이어도 actorId 즉시 정리)
        static void OnActorKilled(RE::FormID actorId, RE::Actor* victim, bool playerHasBerekProlif);
        // 재의 전령(결정 397): origin 반경 안 적대 대상에게 점화(PoE 초당 피해, 지속 초)를 건다. 건 대상 수.
        static std::size_t ApplyIgniteAround(const RE::NiPoint3& origin, float radius, double poeIgniteDps, double durationSec,
            RE::FormID excludeId);
        static bool ApplySwarmPoison(RE::Actor* target, double physicalPoe, std::uint64_t generation);
        static bool ApplyBowPoison(RE::Actor* target, double physicalAndChaosPoe, double durationSec,
            const Core::StatSnapshot& snapshot, bool gasCloud = false);
        static bool ApplySpreadShock(RE::Actor* target, const Core::AilmentInstance& shock);
        static std::vector<Core::AilmentInstance> CapturePoisonsForSpread(RE::Actor* target);
        static void SpreadChaosIgnite(RE::Actor* target, double dps, double seconds, std::uint64_t generation);
        // 역병의 전령: 시체의 중독을 origin 반경 안의 다른 적에게 가까운 순서로 옮긴다. 새로 옮은 적을 돌려준다.
        static std::vector<RE::NiPointer<RE::Actor>> SpreadPoisonsAround(const RE::NiPoint3& origin, float radius, RE::FormID victimId,
            std::span<const Core::AilmentInstance> poisons, unsigned enemiesPerPoison, double hinderChancePct,
            double hinderDurationIncPct, const FieldScene* scene = nullptr);
        static void OnActorReset(RE::FormID actorId);
        // 6단계: 지도 사망 탈출/안전 제거 시 플레이어 상태이상 해제 및 전 액터 SpeedMult 즉시 원복
        static void ClearPlayerAilments() noexcept;
        static void ClearPlayerDamagingAilments(bool igniteOnly) noexcept;
        [[nodiscard]] static bool OnJaggedGround(RE::FormID actorId) noexcept;
        // 긴요한 시기: 점화·감전·냉각과 해당 대기 효과를 해제한다. 출혈은 유지한다.
        static bool ClearPlayerElementalAilments() noexcept;  // 지운 것이 있으면 참
        static void RevertAllTrackedSpeedsNow();
        // Q-1: 세이브 시점에 적용 중인 kTemporary SpeedMult 델타 스냅샷(순수 메모리 읽기, 엔진 호출 금지)
        [[nodiscard]] static std::vector<std::pair<RE::FormID, float>> TakeActiveSpeedDeltasForSave();
        // SKSE OnRevert 전용: 순수 메모리 정리만 수행(엔진 함수 호출 금지)
        static void ResetOnRevert();
        static void RefreshChoiceEffects(const Core::StatSnapshot* stats);
    };
    [[nodiscard]] double TargetCriticalFactor(RE::Actor* target, const Core::TargetCriticalBonus& bonus,
        const Core::PassiveFlags* preHitLife = nullptr);
    bool ResolveTargetAilmentHit(RE::Actor* target, Core::DamagePacket& packet,
        const Core::TargetAilmentHitDamage& modifiers, Core::DamagePacket& ailmentDamage,
        const Core::TargetCriticalBonus& critical = {}, const Core::PassiveFlags* preHitLife = nullptr);
    // 결정 410: 스킬 칸에 연결한 원본 공격·주문의 한 적중에 패시브의 증가·추가 피해·대상 조건을 적용한 결과.
    struct NativeHitDamage
    {
        Core::DamagePacket hit;
        Core::DamagePacket ailments;   // 적중 피해에만 붙는 증가는 뺀다
        Core::DamagePacket beforeTarget;  // 대상 조건을 더하기 전 적중 피해. 여진이 같은 유형으로 나뉜다
        double aftershockOpeningExtra = 0.0;
        double openingLife = 0.0;
        Core::MeleeDistanceDamage aftershockDistance{};
    };
    [[nodiscard]] NativeHitDamage ResolveNativeHit(RE::Actor* target, const Core::DamagePacket& base, const Core::StatSnapshot& stats,
        const Core::NativeHitKind& kind, bool isFireSpell = false, bool mace = false, bool noElemental = false, bool noChaos = false,
        const Core::TargetCriticalBonus& critical = {}, const Core::PassiveFlags* preHitLife = nullptr,
        Core::TargetAilmentHitDamage* capture = nullptr);
    // Delivery with the cast's conditional damage basis, shared by the projectile,
    // nova and combat-test paths.
    AilmentRuntime::SpellHit RollSpellHit(const Core::TriggeredSpellCast& cast,
        double damageRoll01, double critRoll01, double damageMultiplier, Core::TargetAilmentHitDamage& targetHit) noexcept;
    bool DealSpellHit(RE::Actor* target, const AilmentRuntime::SpellHit& hit, Core::DamageType dominant,
        bool direct, const Core::TargetAilmentHitDamage& targetHit);

}
