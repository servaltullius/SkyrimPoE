#pragma once

#include "core/SaveRecordState.h"

#include "core/ItemData.h"
#include "core/Types.h"

#include <cstdint>
#include <span>
#include <vector>

namespace SkyrimPoE::Core
{
    class Gen1ItemPack;
}

namespace SkyrimPoE::Runtime
{
    // 코세이브 'WDRP' v1 직렬화 단위(검수 C4: 세이브 왕복 시 바닥 드랍+빛기둥 추적 복원)
    // 결정 16, 159, 검수 C4:
    // 자체 바닥 물리 드랍 추적기(Death Drop Overhaul 미의존).
    // - 설정 등급 이상·동시 상한 내 전리품만 시체에서 월드로 배출(복제 금지) + 임시 빛기둥 + 효과음
    // - 'WDRP' v1 코세이브 저장 + 로드/셀 전환 시 미추적 고아 빛기둥 자동 스윕 2중 방어
    class WorldDropTracker
    {
    public:
        static void Initialize(const Core::ItemData* itemData, const Core::Config* config,
            const Core::Gen1ItemPack* gen1ItemPack = nullptr);

        // DeathListener 주 갱신 콜백에서 호출: 처치 드랍 판정 및 시체/바닥 배출 (6단계 지도 티어·IIQ·IIR 연동)
        // 공물이 실제로 생겼으면 true. 첫 공물 보장 시 일반 드랍이 꺼졌거나 시체가 없으면 가방에 넣는다.
        // deliverToPlayer: 플레이어가 시체에 닿을 수 없는 처치(결정 179 ⑦, 치명타 뒤 사망 귀환)는 드랍을 모두 가방에 넣는다.
        [[nodiscard]] static bool OnKillAwarded(
            RE::ActorHandle corpseHandle,
            std::uint32_t effectiveMonsterLevel,
            bool isBoss,
            bool isDragon,
            Core::MonsterRarity monsterRarity = Core::MonsterRarity::Normal,
            std::uint8_t activeMapTier = 0,
            double bonusIiqPct = 0.0,
            double bonusIirPct = 0.0,
            bool guaranteeFirstTribute = false,
            bool deliverToPlayer = false);

        // 명시적 바닥 드랍 + 빛기둥 생성 헬퍼(AutoTest E7 및 내부 공용)
        static bool SpawnPhysicalDropFromContainer(
            RE::TESObjectREFR* sourceContainer,
            RE::TESBoundObject* itemObj,
            std::uint8_t worldDropTier,
            bool isCurrencyDrop,
            bool isUniqueDrop = false,
            bool isMapDrop = false);

        // 주 갱신 스레드 틱: 줍기 감지·빛기둥 위치 동기화·시간 초과/셀 이탈 시체 회수·고아 스윕
        static void Tick(double dt, bool paused);

        // 로드 직후 및 셀 진입 시 미추적 고아 빛기둥 Static 마커를 즉시 정리(검수 C4)
        static std::size_t SweepOrphanBeamsNearPlayer();

        // 모든 활성 드랍을 즉시 시체로 회수/정리(AutoTest E7 검증용)
        // 추적 중인 바닥 드롭을 모두 시체로 돌려준다. 바닥에 남은 드롭의 수를 돌려준다.
        // 시체가 아직 로드되지 않은 것은 계속 추적하고, 시체가 사라진 것은 추적을 끝낸다.
        [[nodiscard]] static std::size_t ReturnAllToCorpsesNow();

        enum class LegacyDropReturn { Returned, AlreadyGone, Deferred, Lost };
        [[nodiscard]] static LegacyDropReturn ReturnLegacyDrop(const SavedWorldDropEntry& entry);
        [[nodiscard]] static bool DiscardLegacyRunDrop(const SavedWorldDropEntry& entry,
            std::span<const RE::FormID> corpseIds, RE::FormID runCellId, bool packOwnsCell);

        // 회차 스폰의 시체에서 나왔거나 회차 셀에 있는 추적 바닥 전리품과 빛기둥을 정리한다(주 갱신 스레드).
        // 삭제는 회차 셀 안의 참조에만 한다(FormID 재사용으로 다른 곳의 물건을 지우지 않게).
        static void DiscardDropsFromCorpses(std::span<const RE::FormID> corpseIds, RE::FormID runCellId);

        // AutoTest 전용: corpseRefFormId가 corpseIds에 있는 추적 드롭만 정리한다(셀 조건만으로 다른 드롭을 고르지 않음).
        // 바닥 물건은 보관한 라이브 핸들로만 찾는다(만료된 핸들을 FormID로 다시 찾지 않음: FormID 재사용으로 다른 물건을 지우지 않게).
        // - 핸들이 살아 있고 삭제·비활성이 아니며 셀이 있고 expectedCellId가 0이거나 그 셀이면 지우고 추적에서 뺀다.
        // - 핸들이 만료됐거나 이미 삭제·비활성·셀 없음이면 지우지 않고 추적에서 뺀다(alreadyGone).
        // - 살아 있는데 다른 셀에 있으면 지우지도 추적에서 빼지도 않는다(retainedOtherCell).
        // 빛기둥은 FormID만 보관돼 있어 직접 지우지 않고, 추적에서 뺀 뒤 SweepOrphanBeamsNearPlayer(현재 셀의 살아 있는 참조만 순회)로 정리한다.
        struct OwnedDropDiscardResult
        {
            std::size_t untracked = 0;          // 추적에서 뺀 항목
            std::size_t deletedRefs = 0;        // 실제로 Disable·SetDelete한 바닥 물건
            std::size_t alreadyGone = 0;        // 핸들 만료·이미 삭제·비활성·셀 없음이라 지우지 않고 추적만 뺀 항목
            std::size_t retainedOtherCell = 0;  // 살아 있지만 기대 셀이 아니라 지우지 않고 추적을 유지한 항목
            std::size_t beamsSwept = 0;         // 추적 해제 뒤 정리한 현재 셀의 미추적 빛기둥
        };
        [[nodiscard]] static OwnedDropDiscardResult DiscardOwnedCorpseDropsForTest(
            std::span<const RE::FormID> corpseIds, RE::FormID expectedCellId);

        // 코세이브 'WDRP' v1 스냅샷/복원/초기화(순수 메모리)
        [[nodiscard]] static std::vector<SavedWorldDropEntry> TakeSnapshotForSave();
        static void RestoreFromSave(std::vector<SavedWorldDropEntry> entries);
        static void Clear();
        [[nodiscard]] static std::size_t ActiveCount();

        // 결정 259(B0): 처치 드롭 게이트 검증용 누적 계측 카운터.
        struct DropGateStats
        {
            std::uint64_t onKillAwardedCalls = 0;
            std::uint64_t gen1GateRejections = 0;
            std::uint64_t rollEntries = 0;
            std::uint64_t physicalCreations = 0;
        };
        [[nodiscard]] static DropGateStats GetGateStatsForTest() noexcept;
    };
}
