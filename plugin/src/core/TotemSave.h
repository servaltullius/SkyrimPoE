#pragma once

#include "core/SaveRecords.h"
#include "core/Totems.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace SkyrimPoE::Core
{
    inline constexpr std::uint32_t kRecordTotems = 0x54544D53;  // TTMS
    inline constexpr std::uint32_t kTotemSaveVersion = 1;
    inline constexpr std::size_t kMaxPendingTotems = 1024;

    struct TotemWorldSave
    {
        TotemSave state{};
        std::array<std::uint32_t, kMaxTotems> refs{};
        std::array<std::uint32_t, kMaxTotems> cells{};
        std::vector<std::uint32_t> pending;
        std::uint8_t selection{};  // 0 = automatic, 1..7 = TotemKind + 1
    };

    // SKSE can resolve a form ID before the actor handle or its cell is ready.
    // During this short gap keep claims only. Never replace the actor or replay a shot.
    enum class TotemReference { Ready, Loading, Invalid };
    struct TotemLoadPlan
    {
        TotemSave candidates{};
        std::array<unsigned, kMaxTotems> original{};
        TotemPresence claims{};
    };
    [[nodiscard]] TotemLoadPlan PlanTotemLoad(const TotemWorldSave& saved,
        const std::array<TotemReference, kMaxTotems>& refs, double elapsed) noexcept;

    using TotemFormResolver = std::function<bool(std::uint32_t, std::uint32_t&)>;
    [[nodiscard]] std::optional<RawSaveRecord> WriteTotemRecord(const TotemWorldSave& world);
    // A missing record denotes an older save. Damage, duplicate records or a remap collision fail closed.
    // Only resolved dynamic actor references are passed to the runtime for adoption or verified cleanup.
    [[nodiscard]] bool ReadTotemRecord(const SaveRecordBatch& batch, bool compatible,
        const TotemFormResolver& resolve, TotemWorldSave& out);
}
