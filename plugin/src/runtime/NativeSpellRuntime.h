#pragma once

#include "core/CommandQueue.h"
#include "core/DataPack.h"
#include "core/NativeBinding.h"
#include "core/StatEngine.h"
#include "core/Types.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Runtime
{
    struct BoundNativeSpellEntry
    {
        std::uint8_t slotIndex = 0;
        RE::SpellItem* spell = nullptr;
        Core::NativeSpellDescriptor desc{};
        Core::NativeSpellAugmentStats aug{};
    };

    // 방향 C(결정 296): 스카이림 원본 주문(바닐라·외부 모드)을 9칸 스킬 슬롯에 바인딩해
    // 원본 모션·VFX·기본 피해를 유지한 채 PoE2 보조 젬(다중 사격·관통·갈래·연쇄·메아리·촉발·빠른 시전·피해·치명타·관통)을 적용한다.
    class NativeSpellRuntime
    {
    public:
        static void Initialize(
            Core::CommandQueue* queue,
            Core::StatEngine* statEngine,
            const Core::DataPack* dataPack,
            const Core::Config* config);

        // 주 갱신 스레드: 플레이어가 배운 스카이림 주문 목록(자동 태그 추론 포함)을 조회한다.
        [[nodiscard]] static std::vector<Core::NativeSpellDescriptor> EnumeratePlayerNativeSpells(RE::PlayerCharacter* player);

        // bindingId("spell:Plugin|Hex")로 RE::SpellItem* 및 자동 추론 프로필을 조회한다.
        [[nodiscard]] static std::optional<Core::NativeSpellDescriptor> DescribeBindingId(std::string_view bindingId);
        // 연결 키가 가리키는 주문 폼(로드 순서에 없으면 nullptr)과 그 주문이 망토·위험 지대로 거는 파생 주문(P4b-3 메타 발동)
        [[nodiscard]] static RE::SpellItem* ResolveBindingSpell(std::string_view bindingId);
        [[nodiscard]] static Core::NativeSpellDescriptor DescribeSpell(RE::SpellItem* spell);
        [[nodiscard]] static std::vector<const RE::MagicItem*> DerivedSpellsOf(const RE::SpellItem* spell);

        // 서버 측 검증: 플레이어가 실제로 보유한 일반 스카이림 주문(자체 대리 주문 제외)인지 확인한다.
        [[nodiscard]] static bool CanPlayerBindNativeSpell(RE::PlayerCharacter* player, std::string_view bindingId);

        // 주 갱신 스레드: 현재 PersistentState 슬롯과 StatSnapshot 기준으로 바인딩 맵과 chargeTime을 동기화한다.
        static void SyncBoundSpells();

        // 빠른 조회(스레드 안전): 해당 SpellItem*이 현재 PoE 슬롯에 바인딩돼 있으면 사본을 반환한다.
        [[nodiscard]] static std::optional<BoundNativeSpellEntry> FindBoundSpell(const RE::MagicItem* spell);
        // 피해 경로용: 연결된 주문 자신이나, 그 주문이 망토(Cloak)·위험 지대(SpawnHazard)로 거는 파생 주문이면 연결을 돌려준다(P4b-3 F7).
        // 손 시전 판정(비용·충전 속도)은 FindBoundSpell을 쓴다.
        [[nodiscard]] static std::optional<BoundNativeSpellEntry> FindBoundSpellForDamage(const RE::MagicItem* spell);
        [[nodiscard]] static std::optional<BoundNativeSpellEntry> FindBoundSlot(std::uint8_t slotIndex);

        // ProxySpellRuntime CheckCast / SpellCast 훅에서 호출(대리 주문이 아닌 원본 스카이림 주문 경로)
        [[nodiscard]] static bool OnNativeCheckCast(
            RE::MagicCaster* caster,
            RE::MagicItem* spell,
            bool dualCast,
            RE::MagicSystem::CannotCastReason* reason);

        // 자동 시험 전용(P4b-3 F1): 지정한 주문으로 OnNativeSpellCast(SpellCast 훅의 원본 주문 경로)가 불린 횟수.
        // 0을 주면 끈다. 부를 때마다 센 값을 비운다.
        static void SetSpellCastProbeForTest(RE::FormID spellId);
        [[nodiscard]] static std::uint32_t GetSpellCastProbeCountForTest();

        static void OnNativeSpellCast(
            RE::MagicCaster* caster,
            RE::MagicItem* spell,
            bool dualCast);

        // 주 갱신 틱: Unleash 봉인 누적, 메아리·촉발 지연 재시전, 스냅숏 변경 시 자동 동기화
        static void Tick(double deltaSec, bool gamePaused);

        // 세이브 리버트·안전 제거 시 수정된 chargeTime 원본 복원 및 상태 초기화
        static void ResetOnRevert();

        // 재귀 발사 가드 조회
        [[nodiscard]] static bool IsInNativeAugmentLaunch() noexcept;

        // ActorMagicCaster::Update 훅에서 부름: 플레이어 시전자가 연결한 원본 주문을 충전 중이면 시간 증분에 빠른 시전 배율을 곱한다.
        // 공유 주문 폼의 chargeTime을 바꾸지 않아 같은 주문을 쓰는 NPC에는 영향이 없다(2026-11-30 검수).
        [[nodiscard]] static float ScaleChargeDelta(RE::MagicCaster* caster, float delta);
    };
}
