#pragma once

#include "REL/Relocation.h"
#include "SKSE/Version.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace SkyrimPoE::Runtime::Addresses
{
    // 결정 141: 2단계 첫 조각은 AE 1.6.1170 우선, SE 1.5.97 주소는 추후 일괄 대조(미확인 시 안전 가드).
    inline constexpr REL::Version kSupportedAeVersion = SKSE::RUNTIME_SSE_1_6_1170;

    // AE 1.6.1170 Cell.Reset(VM, stack ID, cell). 실행 파일 RVA A26310의 함수 진입부.
    inline constexpr std::uint64_t kAeCellResetId = 56038;
    inline constexpr std::array<std::uint8_t, 18> kCellResetEntry{
        0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x49, 0x8B, 0xD8
    };

    // 결정 124: AE 1.6.1170 ID 36544 + 0x160 -> Main::Update (ID 36564), 시그니처 void(RE::Main*)
    inline constexpr std::uint64_t kAeMainUpdateCallerId = 36544;
    inline constexpr std::ptrdiff_t kAeMainUpdateCallOffset = 0x160;
    inline constexpr std::uint64_t kAeMainUpdateTargetId = 36564;

    // 결정 65, 76, 80 (프로토타입 8·9: 정적 분석으로 확인. 실행으로 확인되지 않은 자리는 설계-현황 4장 참고)
    inline constexpr std::uint64_t kAeApplyHitId = 38586;
    inline constexpr std::uint64_t kAeModifyActorValueId = 35086;
    inline constexpr std::uint64_t kAeSetEffectivenessId = 34052;
    inline constexpr std::uint64_t kAeExplosionDamageStepsId = 44016;

    inline constexpr std::size_t kModifyActorValueVtableSlot = 0x20;
    inline constexpr std::size_t kHandleHealthDamageVtableSlot = 0x104;
    inline constexpr std::size_t kNotifyAnimationGraphVtableSlot = 0x1;
    inline constexpr std::size_t kClipGeneratorUpdateVtableSlot = 0x5;  // hkbClipGenerator::Update
    inline constexpr std::size_t kModifyMovementDataVtableSlot = 0x11A;  // AE 1.6.1170 ID 40451. 유일한 호출 자리는 37356 + 0x64B

    // AE 1.6.1170 공격 액션을 시작하는 함수(39003). 강공격의 지구력 비용이 있는데 지구력이 0 이하이면 이벤트를 보내지 않고 그만둔다.
    inline constexpr std::uint64_t kAeAttackActionId = 39003;
    inline constexpr std::ptrdiff_t kAeAttackStaminaCostCall = 0xBB;
    inline constexpr std::uint64_t kAeGetAttackStaminaCostId = 26429;
    // AE 1.6.1170 Character::PerformStagger(액터, 세기 0~1, 때린 쪽). 비틀거리는 동작을 시작하고 staggered 표시를 켠다.
    inline constexpr std::uint64_t kAePerformStaggerId = 37710;
    // AE 1.6.1170 (대사 관리자, 말하는 액터, 상대, 대사 종류, 대사 분류, 쓰러졌어도 말하는지, 전투 제어기). 전투 대사 하나를 낸다. 거리와 쉬는 시간을
    // 스스로 본다. ApplyHit(38586)은 끝부분에서 종류 3(전투)과 분류 kHit로 불러 맞은 액터의 비명을 낸다. 관리자는 전역 포인터 404937이 가리킨다.
    inline constexpr std::uint64_t kAeSayCombatLineId = 44673;
    inline constexpr std::uint64_t kAeDialogueManagerId = 404937;
    // AE 1.6.1170 Papyrus SetDontMove(54761)가 부르는 (액터, 켬). 걷지 않게 할 뿐 동작과 비틀거림은 그대로다. 시험에서만 쓴다.
    inline constexpr std::uint64_t kAeDontMoveId = 37489;
    // AE 1.6.1170 (맞은 액터, 쓰이지 않는 float, HitData). 피가 튀고 몸과 바닥에 핏자국이 남는다. ApplyHit(38586)이 끝부분에서 부른다.
    inline constexpr std::uint64_t kAeBloodSprayId = 37690;
    // AE 1.6.1170 (액터, 주문). 최근에 쓴 파워 목록에서 하나를 뺀다. 플레이어가 쓴 하급 파워는 fMagicLesserPowerCooldownTimer(기본 3초) 동안
    // 이 목록에 남고, CheckCast(34145)는 그동안 이유를 알리지 않고 거절한다.
    inline constexpr std::uint64_t kAeRemovePowerCooldownId = 38735;

    // 결정 340, 계획 8.1. 두 실행 파일에서 확인한 호출 자리와 가상 함수 슬롯.
    inline constexpr REL::RelocationID kArrowReleaseHandle{ 41778, 42859 };
    inline constexpr REL::VariantOffset kArrowReleaseFireCall{ 0x133, 0x138, 0 };
    inline constexpr REL::RelocationID kWeaponFire{ 17693, 18102 };
    inline constexpr REL::VariantOffset kWeaponFireLaunchCall{ 0xE82, 0xE60, 0 };
    inline constexpr std::size_t kAnimationHandlerSlot = 1;
    inline constexpr std::size_t kArrowAddImpactSlot = 0xBD;
    // CommonLibSSE-NG MissileProjectile::ProcessImpacts, AE 1.6.1170 VTABLE_MissileProjectile[0].
    inline constexpr std::size_t kMissileProcessImpactsSlot = 0xAC;
    inline constexpr std::uint64_t kAeMissileProcessImpactsId = 44028;

    // AE 1.6.1170 카메라 흔들림의 세기와 남은 시간(float). ShakeCamera(33012)가 쓰고 카메라 갱신(33013)이 읽는다.
    inline constexpr std::uint64_t kAeCameraShakeStrengthId = 402622;
    inline constexpr std::uint64_t kAeCameraShakeSecondsLeftId = 402623;

    struct CallSiteSpec
    {
        std::string_view name;
        std::uint64_t id;
        std::ptrdiff_t offset;
    };

    // AE 1.6.1170 Actor::GetAttackReach(38538)를 부르는 자리. 휘두를 표적을 고를 때(38608)와 HitFrame에서 맞는지 볼 때(38603)이다.
    inline constexpr std::uint64_t kAeGetAttackReachId = 38538;
    inline constexpr std::array<CallSiteSpec, 2> kAeAttackReachSites = {{
        { "melee target reach", 38608, 0x86 },
        { "hit frame reach",    38603, 0x3C0 },
    }};
    // AE 1.6.1170 소환수를 새로 올리는 함수(40056)가 퍽 진입점 kModCommandedActorLimit로 제한을 묻는 자리.
    inline constexpr std::uint64_t kAeHandleEntryPointId = 23526;
    inline constexpr CallSiteSpec kAeCommandedLimitSite{ "commanded actor limit", 40056, 0xEC };

    // AE 1.6.1170 Main::Update(36564)가 이번 화면을 그리는 함수(36555)를 부르는 자리. 동작은 이미 뼈에 써졌다.
    inline constexpr std::uint64_t kAeDrawId = 36555;
    inline constexpr CallSiteSpec kAeDrawSite{ "draw frame", 36564, 0xA97 };

    // HitData 적용(38586) 호출 자리 7곳 + 작업 큐 1곳
    // (C-14: melee·explosion·task_queue 등 주요 경로는 프로토타입 8·9 실게임 확인, 나머지 5곳은 Ghidra/IDA 대조·실게임 미확인)
    inline constexpr std::array<CallSiteSpec, 8> kAeApplyHitSites = {{
        { "melee",          38627, 0x4A8 },
        { "explosion",      43849, 0x412 },
        { "beam",           44123, 0x269 },
        { "nonactor_arrow", 44204, 0x392 },
        { "trap",           37509, 0x043 },
        { "collision",      38185, 0x21C },
        { "unknown",        49044, 0x191 },
        { "task_queue",     36991, 0xA3D },
    }};

    inline constexpr CallSiteSpec kAeExplosionStepsSite{ "Explosion::DamageSteps", 44004, 0xC1 };
    inline constexpr CallSiteSpec kAeSetEffectivenessSite{ "AddTarget::SetEffectiveness", 34547, 0x656 };

    // 35086(ValueModifierEffect::ModifyActorValue) 직접 호출 8곳 (프로토타입 9 정적 분석. 일부 자리는 실행 미확인, 설계-현황 4장)
    inline constexpr std::array<CallSiteSpec, 8> kAeMagicDirectCalls = {{
        { "DualValueModifierEffect+0x28",  34324, 0x28 },
        { "DualValueModifierEffect+0x5C",  34324, 0x5C },
        { "GrabActorEffect+0x34",          34332, 0x34 },
        { "GrabActorEffect+0x84",          34332, 0x84 },
        { "ValueAndConditionsEffect+0x36", 35067, 0x36 },
        { "ValueAndConditionsEffect+0x4A", 35067, 0x4A },
        { "ValueAndConditionsEffect+0x5C", 35067, 0x5C },
        { "ValueAndConditionsEffect+0x7E", 35067, 0x7E },
    }};

    [[nodiscard]] inline bool IsVerifiedRuntime(const REL::Version& ver) noexcept
    {
        return ver == kSupportedAeVersion;
    }
}
