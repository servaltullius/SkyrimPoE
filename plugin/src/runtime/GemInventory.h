#pragma once

#include "core/SaveRecordState.h"

#include "core/CommandQueue.h"
#include "core/GemForms.h"
#include "core/GemTransaction.h"
#include "core/Types.h"
#include "runtime/UniqueIdUtil.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Runtime
{
    struct PlayerGemInventorySnapshot
    {
        struct PlainStack
        {
            std::string gemId;
            std::int32_t count = 0;
        };
        std::vector<TrackedGemEntry> trackedGems;
        std::vector<PlainStack> plainStacks;
    };

    // 결정 59·105~108·123: 데이터 젬의 (소유자 FormID, ExtraUniqueID) 추적과 인벤토리 반환·회수.
    // - TESUniqueIDChangeEvent는 내부 뮤텍스 보호 메모리 갱신만 수행(예외: 버릴 때 바닥 참조에 스탬프 남기기).
    // - TESContainerChangedEvent(바닥 → 컨테이너)는 스탬프를 대조만 하고, 다시 잇기는 주 갱신 큐로 예약한다.
    class GemInventory
    {
    public:
        static bool Install(Core::CommandQueue* queue);

        // 주 갱신 스레드 전용: 전체 28종 젬을 플레이어 인벤토리에 1개씩 순정 지급한다.
        static std::size_t GiveStarterGems(RE::PlayerCharacter* player);

        // 주 갱신 스레드 전용: 기존 4단계 세이브 업그레이드용으로 5단계 신규 19종 젬만 1개씩 지급한다.
        static std::size_t GiveStage5StarterGems(RE::PlayerCharacter* player);

        // 주 갱신 스레드 전용(7단계 G1, 결정 240·247): 세대 1 이상 시작 물건 중 grantedIds에 없는 ready 젬을
        // 각 1개 지급하고, 인벤토리 수량이 정확히 1 증가했을 때만 grantedIds에 기록한다.
        // 잠금(g_cosaveMutex·g_txMutex·g_stateMutex)을 잡지 않고 RunSerializedTransaction도 열지 않는다.
        // SaveLoad::WorldGemGeneration()·GetContentGeneration()도 부르지 않고 호출자가 넘긴 generation을 사용한다.
        [[nodiscard]] static Core::GemForms::StarterGrantReport GrantGenerationOneStarter(
            RE::PlayerCharacter* player,
            std::uint32_t generation,
            bool giveStarterGemsConfig,
            std::vector<std::string>& grantedIds);
        // GrantGenerationOneStarter가 불린 누적 횟수(시험 진단용).
        [[nodiscard]] static std::uint64_t StarterGrantCallCount() noexcept;

        // 주 갱신 스레드 전용: UI 표시용으로 플레이어 인벤토리의 데이터 젬 + 순정 젬 수량을 조회한다.
        [[nodiscard]] static PlayerGemInventorySnapshot ListPlayerGems(RE::PlayerCharacter* player);

        // 주 갱신 스레드 전용(계약: g_txMutex 미보유 상태에서만 호출):
        // owner 인벤토리에 (바닥 참조, 스탬프) 묶음으로 남아 있는 추적 젬을 owner의 새 인벤토리 번호로 다시 잇는다.
        // 줍기 예약이 실행되지 못한 경우(예약 전 저장·로드, 로드 세대 폐기)의 보완 경로이기도 하다.
        static std::size_t RelinkPickedUpGems(RE::TESObjectREFR* owner, bool postLoadOwnerNormalized = false);

        // 주 갱신 스레드 전용(결정 235): 세대 1 이상에서 플레이어 인벤토리의 장부에 없는 번호 붙은 젬 묶음
        // (PoE1 시절 추적 젬이 정리 뒤 실물에만 남긴 번호)을 꺼내고 번호 없는 일반 젬으로 다시 넣는다. 바꾼 개수를 돌려준다.
        // 세대 0이면 아무것도 하지 않는다. 판정 규칙은 Core::WorldStampLink::PlanOrphanNormalization.
        static std::size_t NormalizeOrphanGems(RE::PlayerCharacter* player);

        // 주 갱신 스레드 전용: 탈착·보관된 데이터 젬을 ExtraUniqueID와 함께 플레이어 인벤토리에 넣는다.
        static std::optional<Core::InventoryItemKey> ReturnGemToPlayerInventory(
            RE::PlayerCharacter* player,
            Core::GemInstance gem, bool recovering = false);

        // 주 갱신 스레드 전용: 플레이어 인벤토리에서 젬 1개를 꺼낸다(추적 젬이면 데이터 복원, 순정이면 신규 인스턴스).
        static std::optional<Core::GemInstance> TakeGemFromPlayerInventory(
            RE::PlayerCharacter* player,
            const Core::InventoryItemKey& key,
            std::string_view fallbackGemId,
            std::uint8_t defaultSockets,
            std::uint64_t& nextInstanceId);

        // 주 갱신 스레드 전용(결정 268·269, 계획 4.3): 아래 셋은 실물을 옮기지 않는다.
        // 대상은 플레이어 가방에 실물(같은 ExtraUniqueID의 ExtraDataList)이 있는 추적 젬뿐이다.
        // 바닥·상자에 있는 추적 젬과 장부에만 남은 항목은 없는 것으로 본다.
        [[nodiscard]] static std::optional<Core::GemInstance> PeekPlayerTrackedGem(
            RE::PlayerCharacter* player, const Core::InventoryItemKey& key);
        // The caller has already matched the inventory row to this owner's live ExtraUniqueID.
        [[nodiscard]] static std::optional<Core::GemInstance> PeekTrackedBagGem(const Core::InventoryItemKey& key);
        [[nodiscard]] static std::optional<Core::InventoryItemKey> FindPlayerTrackedKeyByInstanceId(
            RE::PlayerCharacter* player, std::uint64_t instanceId);
        // 장부 항목의 레벨만 바꾼다. 바꿨으면 true.
        static bool SetPlayerTrackedGemLevel(
            RE::PlayerCharacter* player, const Core::InventoryItemKey& key, std::uint8_t level);
        // 장부 항목의 보조 소켓 수만 바꾼다(세대 1 쥬얼러 오브, 결정 270). 바꿨으면 true.
        static bool SetPlayerTrackedGemSockets(
            RE::PlayerCharacter* player, const Core::InventoryItemKey& key, std::uint8_t sockets);

        // 코세이브 직렬화/복원 (메모리 전용, 엔진 호출 없음)
        [[nodiscard]] static std::vector<TrackedGemEntry> TakeSnapshotForSave();
        static void RestoreFromSave(std::vector<TrackedGemEntry> entries, std::uint32_t generation);
        static bool SocketIntoBagGem(const Core::InventoryItemKey& key, std::uint64_t instanceId,
            const Core::GemInstance& child, std::uint8_t maxSockets);
        [[nodiscard]] static std::optional<TrackedGemEntry> FindTrackedGemNameEntry(const Core::InventoryItemKey& key, bool isWorld = false);
        [[nodiscard]] static bool MatchesTrackedGemNameEntry(const TrackedGemEntry& expected);
        static void SetTrackedGemAppliedName(const Core::InventoryItemKey& key, const TrackedGemEntry& expected, std::string name);
        static void Clear();
        [[nodiscard]] static std::size_t CountTracked();
    };

    class PlayerGemAdapter final : public Core::IGemInventoryAdapter
    {
    public:
        explicit PlayerGemAdapter(RE::PlayerCharacter* player) noexcept
            : player_(player)
        {
        }

        std::optional<Core::GemInstance> TakeGem(
            const Core::InventoryItemKey& key,
            std::string_view fallbackGemId,
            std::uint8_t defaultSockets,
            std::uint64_t& nextInstanceId) override
        {
            return GemInventory::TakeGemFromPlayerInventory(
                player_, key, fallbackGemId, defaultSockets, nextInstanceId);
        }

        bool CanReturnGems(std::size_t count) const override
        {
            return UniqueIdUtil::CountFreeInventoryUniqueIds(player_) >= count;
        }

        std::optional<Core::InventoryItemKey> ReturnGem(Core::GemInstance gem) override
        {
            return GemInventory::ReturnGemToPlayerInventory(player_, std::move(gem));
        }

        // 결정 269: 메타 젬에 넣기 전에 보조를 품은 추적 주문 젬을 실물을 건드리지 않고 거절하도록 장부를 보여 준다.
        std::optional<Core::GemInstance> PeekTrackedGem(const Core::InventoryItemKey& key) const override
        {
            return GemInventory::PeekPlayerTrackedGem(player_, key);
        }

    private:
        RE::PlayerCharacter* player_ = nullptr;
    };
}
