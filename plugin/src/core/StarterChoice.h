#pragma once

#include "core/GemTransaction.h"
#include "core/InputAssignment.h"

#include <span>

namespace SkyrimPoE::Core
{
    [[nodiscard]] bool ValidStarterChoices(std::span<const std::string> ids,
        std::span<const std::uint64_t> instances) noexcept;
    [[nodiscard]] bool ValidStarterSequence(const Runtime::PersistentState& state) noexcept;
    // 0은 대상 아님, 1과 2는 다음 선택 순번. 해금은 왼쪽부터 순서대로만 소비한다.
    [[nodiscard]] unsigned NextStarterChoice(const Runtime::PersistentState& state) noexcept;

    struct StarterContext
    {
        const DataPack& pack;
        const StatSnapshot& stats;
        std::uint64_t generation;  // 명령 세대. 콘텐츠 세대와 구분
        WeaponClassification weapon;
        std::span<const NativeSpellDescriptor> spells;
        bool enabled;
        bool enforceRequirements;
        bool bowReady;
        bool meleeReady;
        bool spellsReady;
        bool sparkReady;
        GemReadyCheck hasForm;
        std::uint32_t weaponFormId = 0;
    };

    struct StarterOption
    {
        std::string id;
        std::string binding;
        std::string revision;
        std::uint8_t slot;
        bool newSlot;
    };

    // linkInstance == 0은 수령 후보. 개체 번호가 있으면 이미 지급한 해당 젬의 연결 후보만 만든다.
    [[nodiscard]] std::vector<StarterOption> StarterOptions(const Runtime::PersistentState& state,
        const StarterContext& ctx, std::uint64_t linkInstance = 0);

    [[nodiscard]] GemTransactionResult ClaimStarter(Runtime::PersistentState& state, const StarterContext& ctx,
        std::string_view revision, IGemInventoryAdapter& inventory);
    [[nodiscard]] GemTransactionResult LinkStarter(Runtime::PersistentState& state, const StarterContext& ctx,
        std::string_view revision, const InventoryItemKey& key, IGemInventoryAdapter& inventory);
}
