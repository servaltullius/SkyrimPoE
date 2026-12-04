#pragma once

#include "core/ItemTypes.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core
{
    inline constexpr std::uint32_t kAtlasSaveVersion = 1;
    inline constexpr std::uint32_t kMapSaveVersion = 3;
    inline constexpr std::uint8_t kMinMapTier = 1;
    inline constexpr std::uint8_t kMaxMapTier = 16;
    inline constexpr std::uint32_t kMapBaseMonsterLevel = 68;   // T1 = Lv68 .. T16 = Lv83
    inline constexpr std::uint32_t kGen1MapBaseMonsterLevel = 65;
    inline constexpr std::uint8_t kMaxMapRevives = 5;
    inline constexpr std::uint32_t kArena4MonsterLevel = 75;    // 4차 전직 결투장 고정 레벨
    inline constexpr std::uint8_t kNormalMapMaxPortals = 6;
    inline constexpr std::uint8_t kArena4MaxPortals = 1;
    inline constexpr float kArena4PhaseInvulnSec = 0.8f;
    // 목록과 MAPS에 같은 던전 키 길이 제한을 둔다.
    inline constexpr std::size_t kMaxMapDungeonKeyBytes = 64;
    inline constexpr std::size_t kMaxMapSpawnedActors = 64;
    inline constexpr std::uint64_t kMapRunIdLimit = std::uint64_t{ 1 } << 62;

    [[nodiscard]] constexpr bool IsValidMapRunId(std::uint64_t id) noexcept
    {
        return id != 0 && id < kMapRunIdLimit;
    }

    [[nodiscard]] constexpr std::uint64_t NextMapRunId(std::uint64_t id) noexcept
    {
        return IsValidMapRunId(id) && id < kMapRunIdLimit - 1 ? id + 1 : 1;
    }

    // 활성 지도 어픽스 16종 집계 스냅샷 (StatEngine Layer2Input / MonsterRuntime / CombatHooks 공용)
    struct MapModSummary
    {
        double monsterDamageIncPct = 0.0;       // 몬스터 주는 피해 +%
        double monsterExtraFirePct = 0.0;       // 몬스터 물리→화염 추가 %
        double monsterExtraColdPct = 0.0;       // 몬스터 물리→냉기 추가 %
        double monsterExtraLightningPct = 0.0;  // 몬스터 물리→번개 추가 %
        bool forceHasted = false;               // 몬스터 전원 가속
        double monsterHasteSpeedBonus = 0.0;    // 몬스터 가속 이동·공격 속도 +% (롤링값 반영)
        bool forceDeadly = false;               // 몬스터 전원 치명타 강화
        double monsterCritChanceIncPct = 0.0;   // 몬스터 치명타 확률 +% (롤링값 반영)
        double monsterReducedTakenPct = 0.0;    // 몬스터 받는 피해 -% (고체력)
        double moreMagicRarePct = 0.0;          // 매직/레어 승격 확률 +%
        double playerMaxResPenalty = 0.0;       // 플레이어 최대 모든 저항 -% (양수 크기, 예: 10.0 = -10%)
        double playerLessArmourPct = 0.0;       // 플레이어 방어도 감폭 %
        double playerLessEvasionPct = 0.0;      // 플레이어 회피 감폭 %
        double playerLessEsRechargePct = 0.0;   // 플레이어 ES 재충전 속도 감폭 %
        double monsterElemResPct = 0.0;         // 몬스터 원소 저항 +%
        double monsterChaosResPct = 0.0;        // 몬스터 카오스 저항 +%
        double playerPhysTakenIncPct = 0.0;     // 플레이어 받는 물리 피해 +%
        double packSizePct = 0.0;               // 몬스터 무리 규모 +%
        double bonusIiqPct = 0.0;               // 전리품 수량(IIQ) +%
        double bonusIirPct = 0.0;               // 전리품 희귀도(IIR) +%

        [[nodiscard]] bool operator==(const MapModSummary&) const noexcept = default;
    };

    // 아틀라스 영구 진행 상태 ('ATLS' v1 코세이브 저장)
    struct AtlasState
    {
        std::uint16_t completedTierMask = 0;  // bit 0..15 = T1..T16 첫 클리어 (+1 패시브/티어, 최대 16점)
        std::uint32_t totalMapsCleared = 0;
        std::uint8_t highestTierCleared = 0;
        bool firstTributeGiven = false;       // 첫 T6+ 보스 처치 시 4차 공물 확정 1회 지급 여부
        bool firstT11TributeGiven = false;    // 세대 1: 첫 T11+ 확정 공물 실물 지급 완료
    };

    // 활성 지도/결투장 실행 상태 ('MAPS' v3 코세이브 저장 + 런타임 상태머신)
    struct ActiveMapState
    {
        bool active = false;
        bool isArena4 = false;
        bool bossKilled = false;
        bool failed = false;
        // 저장 순간 플레이어가 허가된 입장으로 회차 셀에 있었는지(결정 176 ④). 저장 스냅숏에서만 쓴다.
        bool playerAuthorized = false;
        bool endRequested = false;
        bool spawnsDisabled = false;
        std::uint64_t runId = 0;
        std::uint8_t tier = 1;                // 1..16 (결투장은 8 표시, 레벨 75)
        std::string dungeonKey;
        std::uint32_t packVersion = 0;
        std::string mapPackHash;             // MAPS v4. ESP 해시가 든 지도 팩 목록의 SHA-256
        std::uint8_t portalsRemaining = 0;
        std::uint8_t revivesRemaining = 0;    // 세대 1: 도착 확정 때 정하고 사망 접수 때만 차감
        bool bossRecoveryPending = false;
        bool deathReturnInProgress = false;   // 비영속. 불러오기 또는 사망 귀환 종료 시 해제
        std::uint8_t arenaPhase = 1;          // 1..3 (4차 결투장 보스 페이즈)
        float arenaPhaseInvulnSec = 0.0f;
        std::vector<RolledAffix> mods;
        MapModSummary summary{};

        // 검수 C-1: 귀환 좌표 영속화 (인테리어 셀 또는 Tamriel 등 야외 월드스페이스)
        std::uint32_t returnCellFormId = 0;
        std::uint32_t returnWorldspaceFormId = 0;
        std::array<float, 3> returnPos{ 0.0f, 0.0f, 0.0f };
        std::array<float, 3> returnAngle{ 0.0f, 0.0f, 0.0f };

        // 검수 C-3: 저장→재로드 후 보스 처치/3페이즈/정리 연속성 보장을 위한 동적 스폰 FormID 영속화
        std::uint32_t bossRefFormId = 0;
        std::vector<std::uint32_t> spawnedRefFormIds;
        // 해석을 못 한 보스 참조. 재바인딩 전에 저장해도 기존 보스 필드에 다시 쓴다.
        std::uint32_t unresolvedBossRefFormId = 0;
    };

    struct ArenaDamageClampResult
    {
        double clampedDamage = 0.0;
        std::uint8_t triggeredNextPhase = 0;  // 0 = 전환 없음, 2 = 2페이즈 진입, 3 = 3페이즈 진입
        bool blockedByInvuln = false;
    };
}
