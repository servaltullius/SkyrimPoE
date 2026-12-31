#pragma once

#include "core/KillTracker.h"
#include "core/StatEngine.h"
#include "core/Types.h"

#include <functional>
#include <optional>
#include <vector>

namespace SkyrimPoE::Runtime
{
    // 결정 52, 53, 55, 109~112, 133, 139, 148:
    // 표적 선택(아군 제외·적대 판정), 난이도 배율 조회, DLL 직접 피해(DoDamage) + 무해 EXPL 연출, 재귀 가드.
    class SkillExecution
    {
    public:
        static constexpr float kVerticalHeightLimit = 150.0f;

        static void Initialize(Core::KillTracker* killTracker, Core::StatEngine* statEngine = nullptr);

        // 현재 스레드가 우리 DLL의 DoDamage 직접 피해 호출 안에 있는지 여부(재귀 방지)
        [[nodiscard]] static bool IsInPluginDirectDamage() noexcept;

        // 엔진의 근접 타격 하나. 무기 피해와 방어 계산이 보통 휘두르기와 같다.
        static void DealWeaponHit(RE::Actor* attacker, RE::Actor* target, bool leftHand);

        // 결정 52: 플레이어 본인, 동료, 플레이어 소환수/지배 대상은 아군으로 제외
        [[nodiscard]] static bool IsAllyOfPlayer(const RE::PlayerCharacter* player, const RE::Actor* actor) noexcept;

        // U3 확정(2026-11-20): 전 모듈 단일 보스 판정 기준(ActorTypeDragon 키워드 또는 LocTypeBoss 참조 타입)
        [[nodiscard]] static bool IsDragonActor(const RE::Actor* actor) noexcept;
        [[nodiscard]] static bool HasLocationBossRefType(const RE::Actor* actor) noexcept;
        [[nodiscard]] static bool IsBossOrDragon(const RE::Actor* actor) noexcept;

        // 죽었거나 곧 죽을 액터인가. 엔진은 생명이 바닥난 액터의 죽음을 작업 대기열에 넣어(AE 37316 → 36993) 조금 뒤에
        // 처리하므로, 방금 준 피해로 죽었는지를 IsDead()로 물으면 늘 거짓이다.
        [[nodiscard]] static bool IsSlain(const RE::Actor& actor);

        // 결정 134, 148, 181: 처치 보상용 첫 타격 적대 판정. 활성 회차가 스폰한 지도 몬스터는 늘 적대로 보고,
        // 그 밖의 대상은 엔진의 IsHostileToActor(player)를 따른다(엔진은 교전 전의 지도 몬스터를 비적대로 볼 수 있음).
        [[nodiscard]] static bool IsHostileForFirstHitReward(RE::Actor* target, RE::Actor* player);
        // 그 판정의 기록. 플레이어가 아직 때리지 않았으면 거짓이다.
        [[nodiscard]] static bool WasHostileOnFirstHit(RE::FormID target);

        // 결정 109, 133, 139, 148: 번지는 피해(isDirectHit=false)는 현재 적대(IsHostileToActor) 필수,
        // 직격(isDirectHit=true)은 비적대 대상도 허용(아군은 항상 제외).
        [[nodiscard]] static bool CanDamageTarget(
            RE::PlayerCharacter* player,
            RE::Actor* target,
            bool isDirectHit);

        // origin 반경 안의 유효한 적대 대상 수집(결정 52, 109, 148)
        [[nodiscard]] static std::vector<RE::NiPointer<RE::Actor>> CollectHostileTargets(
            RE::PlayerCharacter* player,
            const RE::NiPoint3& origin,
            float radius);

        // 엔진 게임 설정에서 받는(toPlayer=true) 또는 주는(toPlayer=false) 난이도 배율을 읽는다(실패 시 1.0).
        [[nodiscard]] static double GetDifficultyMultiplier(bool toPlayer) noexcept;

        // 주 갱신 스레드 전용: 고정된 좌표(origin)에 무해 EXPL 연출을 직접 생성하고 반경 안 적대 대상에게 DoDamage 적용.
        // 번지는 피해 전용으로, 실행 직전 대상 유효성과 적대 여부(IsHostileToActor)를 재검사한다(결정 109, 133, 139, 137(나)②).
        // onHit: 피해가 들어간 대상과 그 적중 직전의 생명 조건.
        using AreaHitCallback = std::function<void(RE::Actor*, Core::PassiveFlags)>;
        static std::size_t ExecuteAoESpell(
            const RE::NiPoint3& origin,
            float radius,
            double skyrimDamage,
            RE::FormID vfxExplosionLocalId,
            Core::DamageType dominantType = Core::DamageType::Cold,
            const Core::TargetCriticalBonus& critical = {}, double openingExtra = 0.0, double openingLife = 0.0,
            const Core::DamageTypeValues* penetration = nullptr, const Core::StatSnapshot* attack = nullptr,
            const AreaHitCallback& onHit = {}, const Core::DamagePacket* types = nullptr,
            const Core::MeleeDistanceDamage* distance = nullptr, double closeCombatPct = 0.0);  // types: 피해를 나눌 유형별 비율

        // 5단계: 고정 좌표에 무해 EXPL 연출만 스폰(주 갱신 스레드 전용).
        // rotation: AlwaysUsesWorldOrientation이 꺼진 방향성 EXPL(예: Arc 번개 줄기)의 Euler 회전(pitch, roll, yaw).
        // scale: 1.0 이외의 양수면 Explosion::Setup3D 배율(unk138)에 반영.
        // lifetimeSec: 양수면 기본 수명(3초)을 줄여 동적 조명 페이드를 NIF 재생 시간과 맞춘다.
        // soundGapSec: 같은 폭발의 소리를 이 시간에 한 번만 낸다. 0이면 크기에 따른 기본 간격이다. 짧은 간격으로 되풀이되는 스킬이 쓴다.
        static void SpawnHarmlessVfx(
            const RE::NiPoint3& origin,
            RE::FormID vfxExplosionLocalId,
            const RE::NiPoint3& rotation = {},
            float scale = 1.0f,
            float lifetimeSec = 0.0f,
            float soundGapSec = 0.0f);

        // 화염·냉기·번개 폭발 연출을 피해 반경(스카이림 단위)에 맞춘 크기로 띄운다. vfx가 0이면 아무것도 하지 않는다.
        static void SpawnAreaVfx(const RE::NiPoint3& origin, RE::FormID vfxExplosionLocalId, float radius, float soundGapSec = 0.0f);

        // 저주받은 자의 속삭임. 이미 방어·난이도를 통과한 생명력 손실이며 적중이 아니다.
        static void LoseLinkedLife(RE::Actor* target, double lossSkyrim);

        // 5단계: 단일 대상 DLL 직접 피해(감전 증폭 + 몬스터 저항/적 ES + KillTracker 100% ES 흡수 기여 보장 + DoDamage)
        // MainHandBlow와 OffHandBlow는 손에 든 근접 무기가 직접 닿은 타격이다. 회오리바람처럼 엔진의 근접 타격으로 주므로
        // 피, 타격음, 경직, 적중 이벤트를 엔진이 평타와 똑같이 낸다(결정 581). 피해는 우리가 계산한 값 그대로다.
        enum class Origin { Other, SecondaryAttack, Totem, MainHandBlow, OffHandBlow };
        [[nodiscard]] static constexpr Origin Blow(bool offHand) noexcept { return offHand ? Origin::OffHandBlow : Origin::MainHandBlow; }
        // 근접 타격 훅이 부른다. 지금 준 타격이면 HitData에 우리 피해를 싣고 strike(엔진의 적용 함수)를 부른 뒤 참을 돌려준다.
        [[nodiscard]] static bool LandBlow(RE::Actor* target, RE::HitData* hit, const std::function<void()>& strike);
        static bool DealDirectSkillDamage(
            RE::Actor* target,
            double rawSkyrimDamage,
            Core::DamageType dominantType,
            bool isDirectHit,
            bool bypassesMonsterEs = false,
            bool isDamageOverTime = false,
            std::optional<double> physicalHitFraction = std::nullopt,
            const Core::DamagePacket* hitTypes = nullptr,
            const Core::DamageTypeValues* skillPenetrationPct = nullptr,
            const Core::StatSnapshot* attackSnapshot = nullptr, bool sendHitReaction = true,
            double* damageDealtBeforeDifficulty = nullptr, Origin origin = Origin::Other,
            std::optional<double> holyflameDotFraction = std::nullopt, double* physicalDealtBeforeDifficulty = nullptr,
            RE::Actor* totemActor = nullptr);
    };
}
