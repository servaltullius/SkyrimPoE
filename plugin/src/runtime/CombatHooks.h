#pragma once

#include "core/CharmSystem.h"
#include "core/CommandQueue.h"
#include "core/DataPack.h"
#include "core/EnergyShield.h"
#include "core/KillTracker.h"
#include "core/SkillSystem.h"
#include "core/StatEngine.h"
#include "core/Types.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <vector>

namespace SkyrimPoE::Runtime
{
    // 사이클론 타격 시 DealDamage(38627) → ApplyHit(38627+0x4A8)로 PoE 피해 값을 전달하는 스레드 로컬 문맥.
    struct CycloneHitContext
    {
        bool active = false;
        double convertedSkyrimDamage = 0.0;
        double physicalDamageFraction = 0.0;
        bool isCrit = false;
        RE::FormID expectedTargetId = 0;
        bool* outAbsorbedByMonsterEs = nullptr;  // 검수 M3: 적 ES 100% 흡수 시에도 CoC/상태이상 발동 보장
        const Core::DamagePacket* hitTypes = nullptr;
        const Core::StatSnapshot* snapshot = nullptr;
        double* outDamageBeforeDifficulty = nullptr;
        double* outPhysicalBeforeDifficulty = nullptr;
        Core::DamageTypeValues penetrationPct{};
    };

    class ScopedCycloneHitContext
    {
    public:
        ScopedCycloneHitContext(
            double convertedSkyrimDamage,
            double physicalDamageFraction,
            bool isCrit,
            RE::FormID targetId,
            bool* outAbsorbedByMonsterEs = nullptr,
            const Core::DamagePacket* hitTypes = nullptr,
            const Core::StatSnapshot* snapshot = nullptr,
            double* outDamageBeforeDifficulty = nullptr, Core::DamageTypeValues penetrationPct = {},
            double* outPhysicalBeforeDifficulty = nullptr) noexcept;
        ~ScopedCycloneHitContext() noexcept;
        ScopedCycloneHitContext(const ScopedCycloneHitContext&) = delete;
        ScopedCycloneHitContext& operator=(const ScopedCycloneHitContext&) = delete;

    private:
        CycloneHitContext previous_;
    };

    // 결정 51, 53, 65~73, 75~87, 93, 94, 113, 134, 140, 142, 144:
    // - 주는/받는 타격 훅(38586 호출 7+1자리, 폭발 비율 44004+0xC1)
    // - 받는 마법 훅(AddTarget::SetEffectiveness 34547+0x656, 35086 vtable 15 + 직접 호출 8)
    // - 실제 체력 감소 기여 확정(Character/PlayerCharacter HandleHealthDamage 0x104)
    // - 플레이어 최대 체력·매지카·에너지 실드 풀 동기화 및 ES 재충전
    class CombatHooks
    {
    public:
        static bool Install(
            Core::CommandQueue* queue,
            Core::StatEngine* statEngine,
            Core::EnergyShieldPool* esPool,
            Core::KillTracker* killTracker,
            const Core::DataPack* dataPack,
            const Core::Config* config,
            Core::SkillSystem* skillSystem = nullptr,
            Core::CharmSystem* charmSystem = nullptr);

        // 치명 피해를 주는 자동 시험의 사전 조건. 부분 설치 상태에서는 false.
        [[nodiscard]] static bool AreAllHooksInstalled() noexcept;
        [[nodiscard]] static bool ArePhysicalHitHooksInstalled() noexcept;
        [[nodiscard]] static bool AreTotemHitHooksInstalled() noexcept;

        // 면역이나 신성화 지대로 줄인 저주의 수(게임 시험용).
        [[nodiscard]] static std::uint64_t CursesReduced() noexcept;

        // 약화류 효과를 원작의 저주로 본다(결정 549). 저항·방어·공격력을 깎는 주문과 외침이며, 피해·이동 속도·질병·독은 저주가 아니다.
        [[nodiscard]] static bool IsCurse(const RE::MagicItem& spell, const RE::EffectSetting& effect);

        // 세대 1 시험 세션 전용. 치명타 고정은 -1(끄기), 0(비치명타), 1(치명타)다.
        static void SetTestArmourInjection(double armour) noexcept;
        static void SetTestCritOverride(int overrideValue) noexcept;
        [[nodiscard]] static int GetTestCritOverride() noexcept;
        // 지정한 공격자의 회피·막히지 않은 화살 피격만 센다. 0이면 끈다.
        static void SetArrowAttackerForTest(RE::FormID attackerId) noexcept;
        [[nodiscard]] static std::uint32_t GetArrowHitsForTest() noexcept;

        // 주 갱신 스레드 프레임 콜백에서 호출: 최대 체력·매지카·ES 동기화, MoM 매지카 차감, Low Life/EO 감시 및 ES 재충전.
        static void TickPlayerPools(double deltaSec, bool gamePaused);
        // 플레이어가 지금 쓸 수 있는 매지카. 쓰기로 예약했지만 아직 빼지 않은 몫(결정 119)을 뺀 값이다. 비용을 확인하는 곳은 이것을 쓴다.
        [[nodiscard]] static double SpendableMagicka(const RE::ActorValueOwner& values);
        // 비용이 승인된 DLL 결제만 여기서 한 번 뺀다. 원본 주문의 기본 비용은 엔진이 처리한다.
        static void SpendMagicka(RE::ActorValueOwner& values, double amount);
        static void GainRemnantMana(const Core::StatSnapshot& stats, double amountPoe, std::uint64_t generation);
        static void ClearRemnantMana() noexcept;
        [[nodiscard]] static double RemnantMana() noexcept;
        // 다음 갱신에서 뺄 매지카를 예약한다. 피해를 대신 받는 몫과 원본 주문의 추가 비용이 같은 매지카를 두 번 쓰지 않게 한다.
        static void ReserveMagicka(double amount) noexcept;
        [[nodiscard]] static bool HasReservedMagicka() noexcept;
        // 예약한 몫을 실제로 뺀다(주 스레드).
        static void SettleAbsorbedMagicka(RE::ActorValueOwner& values);
        // 주 갱신 스레드의 저장 트랜잭션에서 플레이어 보정 추가 또는 원복에 사용한다.
        static void ModifyPlayerRateValues(RE::ActorValueOwner& values, float speedDelta, float magickaRateDelta);

        static void QueueMeleeThorns(RE::Actor* attacker, const Core::StatSnapshot& snapshot, std::uint64_t generation);
        [[nodiscard]] static double DamageWithEnemyArmourBreak(RE::Actor* target, double damage,
            double physicalFraction, bool isDamageOverTime, std::optional<std::uint64_t> generation = std::nullopt);
        [[nodiscard]] static std::uint64_t CombatGeneration() noexcept;

        // 3단계 Elemental Overload: 원소/스킬 치명타 발생 시 8초 원소 피해 증폭 타이머 갱신
        static void NotifyPlayerElementalCrit() noexcept;

        // 현재 플레이어의 바닐라(모드 보정 제외) 최대 매지카 추정치(비용 환산용)
        [[nodiscard]] static double GetBaseSkyrimMaxMagicka(RE::PlayerCharacter* player) noexcept;

        // 진단·자동 시험용: 플레이어가 아군(동료)에게 실제 체력 피해를 준 누적 횟수
        [[nodiscard]] static std::uint64_t GetPlayerToTeammateHitCount() noexcept;
        // Positive incoming health damage clamped by the map-death path.
        [[nodiscard]] static std::uint64_t GetMapDeathDamageClampCount(bool magic) noexcept;
        // Positive damage suppressed because the death escape was already in flight.
        [[nodiscard]] static std::uint64_t GetMapDeathRepeatClampCount(bool magic) noexcept;

        // 자동 시험 전용: 플레이어가 지정 표적들에 건 마법의 체력 피해를, 모드 보정 전 엔진 값으로 표적마다 모은다(결정 297 배율 전달 확인).
        struct MagicProbeResult
        {
            std::uint32_t hits = 0;
            double rawSum = 0.0;     // 엔진이 넘긴 체력 감소(양수) 합
            double firstRaw = 0.0;
            RE::FormID lastSpell = 0;
            std::vector<double> rawHits;  // 적중마다의 값(앞 256개)
            // P4b-3 런타임 설계용(출처 구분·직격 판정): 호출마다의 활성 효과 값(앞 12개)
            struct EffectSample
            {
                std::uint8_t castingSource = 0xFF;
                float elapsedSeconds = 0.0f;
                float duration = 0.0f;
                std::uint16_t uniqueId = 0;
                bool dot = false;
                RE::FormID effectId = 0;
                double raw = 0.0;
            };
            std::vector<EffectSample> samples;
            struct DirectHit
            {
                RE::FormID spellId = 0;
                RE::MagicSystem::CastingSource source{};
                double spellDamage = 0.0;  // 보조·치명타 적용 후, 적 방어 전
                double healthDamage = 0.0;
                bool crit = false;
            };
            std::vector<DirectHit> directHits;
            // 결정 300: 연결된 원본 주문 직격이 상태 이상 판정에 들어간 횟수와 마지막 값(주 갱신 큐에서 기록)
            std::uint32_t nativeAilmentCalls = 0;
            int nativeAilmentElement = -1;  // Core::DamageType
            double nativeAilmentPoe = 0.0;
            bool nativeAppliedChill = false;
            bool nativeAppliedFreeze = false;
            bool nativeAppliedIgnite = false;
            double nativeIgniteTotalPoe = 0.0;
            bool nativeAppliedShock = false;
        };
        // 시험 세션 전용: 플레이어 근접 적중 하나를 실제 적중 훅과 같은 경로로 처리한다. 결과 피해는 hit.totalDamage에 남는다.
        static void ProcessWeaponHitForTest(RE::Actor* target, RE::HitData& hit);
        // 빈 목록이면 끈다. 부를 때마다 모은 값을 비운다.
        static void SetMagicProbeTargetsForTest(std::vector<RE::FormID> targetIds, bool recordDirectHits = false);
        [[nodiscard]] static MagicProbeResult GetMagicProbeForTest(RE::FormID targetId);
    };
}
