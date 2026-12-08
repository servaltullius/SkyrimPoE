#pragma once

#include "core/SaveRecordState.h"

#include "core/CommandQueue.h"
#include "core/ItemTypes.h"
#include "core/Types.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace SkyrimPoE::Runtime
{
    // 결정 59, 123, 검수 C2/M1:
    // 프로토타입 5 검증 방식으로 PoE 어픽스 아이템을 (소유자 FormID, 고유 번호) 키로 추적한다.
    // - 컨테이너 이동/삭제: TESUniqueIDChangeEvent
    // - 바닥 드랍: 결정 123 예외로 TESUniqueIDChangeEvent 안에서 0xC000..0xFFFD 스탬프 즉시 기록
    // - 바닥 줍기: TESContainerChangedEvent 감지 → CommandQueue 주 갱신에서 충돌 회피 인벤토리 UID 재바인딩
    // - 잠금 규칙: 리프 뮤텍스(g_mutex) 안에서 엔진 함수 호출 금지
    class ItemTracker
    {
    public:
        static bool Install(Core::CommandQueue* queue, std::function<void()> onPlayerEquipChanged = {});

        // 주 갱신 스레드 전용: 대상 아이템에 충돌 없는 ExtraUniqueID를 보장한다.
        // extraList==nullptr 또는 count>1 스택이면 정확히 1개만 분리해 어픽스 복제를 차단한다(검수 C2).
        [[nodiscard]] static Core::InventoryItemKey EnsureUniqueId(
            RE::TESObjectREFR* owner,
            RE::TESBoundObject* baseObj,
            RE::ExtraDataList* extraList,
            RE::ExtraDataList** outFinalExtra = nullptr);

        // 재검수 R-15: 넣은 뒤 추적 번호를 확인하지 못했을 때의 처리
        enum class UntrackedAddPolicy : std::uint8_t
        {
            RemoveAgain,  // 넣은 1개를 일반품 제거로 되돌린다(감정·주얼 반환: 실패 시 환불·재시도해도 복제가 없게)
            Keep,         // 넣은 그대로 둔다(스택 분리: 원래 가진 아이템이므로 되돌리면 잃는다)
        };

        // 주 갱신 스레드 전용: 신규 ExtraDataList에 임시 UID를 붙여 AddObjectToContainer를 호출한 뒤,
        // 엔진이 동기 TESUniqueIDChangeEvent로 재할당한 실제 최종 UID와 ExtraDataList*를 반환한다.
        // 무효 키를 반환할 때 outUntrackedItemLeft가 true이면 "아이템은 인벤토리에 들어갔지만 추적되지 않음"이다.
        // false이면 인벤토리에 남은 것이 없다(넣지 못했거나 되돌림). 호출부는 이 값으로 환불·재시도 여부를 정해야 한다.
        // freshExtra의 소유권을 받는다. 엔진에 넘기기 전에 실패하면 여기서 해제한다.
        // requireNewIdentity는 신규 단독 묶음에 대해 +1 수량과 장부·인벤토리 UID 무충돌을 확인한다.
        [[nodiscard]] static Core::InventoryItemKey AddObjectWithTrackedUniqueId(
            RE::TESObjectREFR* owner,
            RE::TESBoundObject* baseObj,
            RE::ExtraDataList* freshExtra,
            RE::ExtraDataList** outFinalExtra = nullptr,
            UntrackedAddPolicy policy = UntrackedAddPolicy::RemoveAgain,
            bool* outUntrackedItemLeft = nullptr,
            bool requireNewIdentity = false);

        // 주 갱신 스레드 전용(계약: g_txMutex 미보유 상태에서만 호출, C-34):
        // owner 인벤토리에 (바닥 참조, 스탬프) 묶음으로 남아 있는 추적 아이템을 owner의 새 인벤토리 번호로 다시 잇는다.
        static std::size_t RelinkPickedUpItems(RE::TESObjectREFR* owner, bool postLoadOwnerNormalized = false);

        // 세대 1의 일반 웨이스톤에 남은 모드의 예전 추적 번호만 제거한다.
        static void NormalizeWaystoneStamps(RE::TESObjectREFR* owner);

        // 키 조회·갱신·삭제 (스레드 안전)
        [[nodiscard]] static std::optional<Core::PoEItemRecord> FindByKey(const Core::InventoryItemKey& key);
        [[nodiscard]] static std::optional<Core::Gen1ItemRecord> FindGen1ByKey(const Core::InventoryItemKey& key,
            RE::FormID expectedBaseFormId = 0);
        [[nodiscard]] static std::optional<TrackedItemEntry> FindGen1NameEntry(const Core::InventoryItemKey& key, bool isWorld = false);
        [[nodiscard]] static bool MatchesGen1NameEntry(const TrackedItemEntry& expected);
        static bool SetGen1RareName(const TrackedItemEntry& expected, std::string rareName);
        static void SetGen1AppliedName(const Core::InventoryItemKey& key, const TrackedItemEntry& expected, std::string name);
        static void Upsert(const Core::InventoryItemKey& key, const Core::PoEItemRecord& record, bool isWorld = false);
        // 폼 조회는 장부 잠금 밖에서 한다. UpsertGen1은 추적 성공 여부를 반환한다.
        [[nodiscard]] static bool CanTrackGen1BaseForm(RE::FormID baseFormId);
        [[nodiscard]] static bool HasGen1TrackingSpace();
        [[nodiscard]] static bool UpsertGen1(const Core::InventoryItemKey& key, RE::FormID baseFormId,
            const Core::Gen1ItemRecord& record, bool isWorld = false, bool requireNewEntry = false);
        [[nodiscard]] static RE::FormID ResolveGen1BaseForm(const Core::Gen1ItemsRecord::BaseForm& form);
        static std::optional<TrackedItemEntry> PrepareNewGen1(RE::FormID baseFormId, const Core::Gen1ItemRecord& record);
        static bool InsertPreparedGen1(Core::InventoryItemKey key, TrackedItemEntry&& entry);
        static void RemoveByKey(const Core::InventoryItemKey& key);

        // 코세이브 직렬화/복원/초기화 (순수 메모리 작업)
        [[nodiscard]] static std::vector<TrackedItemEntry> TakeSnapshotForSave();
        static void RestoreFromSave(std::vector<TrackedItemEntry> entries,
            std::vector<Core::InventoryItemKey> preservedGen1Keys = {});
        static void Clear();
        [[nodiscard]] static std::size_t CountTracked();

        // 소유자 인벤토리에서 (owner, uniqueId)에 해당하는 ExtraDataList 조회(주 갱신 스레드 전용)
        [[nodiscard]] static RE::ExtraDataList* FindExtraListByKey(
            RE::TESObjectREFR* owner,
            RE::TESBoundObject* baseObj,
            const Core::InventoryItemKey& key);
    };
}
