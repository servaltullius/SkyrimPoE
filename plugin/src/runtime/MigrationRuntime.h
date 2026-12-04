#pragma once

#include "core/MapSave.h"
#include "core/Migration.h"
#include "runtime/MapDeviceRuntime.h"

#include <chrono>
#include <map>

namespace SkyrimPoE::Runtime
{
    enum class MigrationSpeedResult { Reverted, AlreadyZero, Deferred, Lost };

    struct MigrationEngineResidue
    {
        float variable09 = 0.0f;
        std::size_t proxySpells = 0;
        std::size_t proxyPowers = 0;

        [[nodiscard]] bool Empty() const noexcept { return variable09 == 0.0f && proxySpells == 0 && proxyPowers == 0; }
    };

    struct MigrationDiagnostics
    {
        Core::CleanupStep step = Core::CleanupStep::Begin;
        std::string candidateReport;
        std::size_t damagedRecords = 0;
        std::array<std::size_t, 4> returned{};
        std::array<std::size_t, 4> lostReturns{};
        // 결정 255: 반환 단계 직전에 읽은 플레이어 가방 기준 수량(젬 62폼 + 화폐 12폼 + 반환 대상 폼, 런타임 FormID 기준)과
        // 구판 반환 예정·실제 반환 수(폼별).
        std::vector<std::pair<RE::FormID, std::int32_t>> preReturnCounts;
        std::map<RE::FormID, std::size_t> plannedReturnsByForm;
        std::map<RE::FormID, std::size_t> returnedByForm;
        std::map<std::string, std::size_t> plannedSlottedGems;
        std::size_t plannedReturnsTotal = 0;
        std::size_t plannedWithoutForm = 0;
        std::map<RE::FormID, std::size_t> lostReturnsByForm;
        std::size_t lostReturnsWithoutForm = 0;
        std::uint32_t lostCount = 0;
        double healthDelta = 0.0;
        double magickaDelta = 0.0;
        double healthBefore = 0.0;
        double healthAfter = 0.0;
        double magickaBefore = 0.0;
        double magickaAfter = 0.0;
        MigrationEngineResidue engineResidue;
        bool engineRevertMismatch = false;
        std::array<std::size_t, 4> speedResults{};
        std::uint32_t speedInputCount = 0;
        std::uint32_t speedModsFiltered = 0;
        std::uint32_t speedModsUnresolved = 0;
        std::array<std::size_t, 4> dropResults{};
        enum class MapResult { None, Closed, Partial };
        MapResult map = MapResult::None;
        LegacyRunCloseResult mapClose;
        bool starterGranted = false;
        Core::StarterGrantDiagnostics starterGrant;
        std::uint32_t tickThreadId = 0;

        [[nodiscard]] std::string Describe() const;
        [[nodiscard]] std::string_view MapResultName() const noexcept;
    };

    struct MigrationCandidateSnapshot
    {
        std::string report;
        std::vector<Core::ReturnEntry> returns;
        double healthDelta = 0.0;
        double magickaDelta = 0.0;
        bool hasMapRun = false;
        bool inMapCell = false;
    };

    // SaveLoad serializes access with the co-save lock. Engine work runs on the main update thread.
    class MigrationRuntime
    {
    public:
        enum class Phase { None, AwaitingLoad, Escaping, Ready };

        struct StarterGrantOutcome
        {
            Core::GemForms::StarterGrantReport report;
            std::vector<std::string> recordedIds;
        };

        [[nodiscard]] std::string Prepare(const Core::SaveRecordBatch& batch, const Core::SaveGeneration& target,
            const Core::FormIdResolver& resolve, std::uint64_t world);
        void PrepareMapOnly(Core::ActiveMapState run, RE::FormID legacyCell, std::uint64_t world);
        [[nodiscard]] bool IsMapOnly() const noexcept { return mapOnly_; }
        [[nodiscard]] LegacyRunCloseResult CloseMapOnly(RE::PlayerCharacter* player);
        void Confirm(std::uint64_t world, RE::PlayerCharacter* player);
        void Reset();
        [[nodiscard]] Phase GetPhase() const noexcept { return phase_; }
        [[nodiscard]] bool IsForWorld(std::uint64_t world) const noexcept { return world_ == world; }
        [[nodiscard]] MigrationCandidateSnapshot Snapshot(RE::PlayerCharacter* player) const;

        // Returns a reason if escape timed out. The commit gate is checked separately.
        [[nodiscard]] std::string_view TickEscape(RE::PlayerCharacter* player, bool eligible);
        [[nodiscard]] std::string_view CheckCommitGate(RE::PlayerCharacter* player) const;
        [[nodiscard]] MigrationDiagnostics Execute(RE::PlayerCharacter* player, RE::ActorValueOwner& values,
            const std::function<MigrationSpeedResult(const Core::MigrationSpeedMod&)>& speed,
            const std::function<void()>& clearCosave,
            const std::function<StarterGrantOutcome(std::uint32_t targetGeneration)>& grantStarter,
            std::uint64_t cleanupTickId);

        [[nodiscard]] static bool CanTick(RE::PlayerCharacter* player);
        [[nodiscard]] static RE::TESObjectMISC* ReturnForm(const Core::ReturnEntry& entry);
        [[nodiscard]] static MigrationEngineResidue ObserveEngineResidue(RE::PlayerCharacter* player);

    private:
        Core::LegacyMigrationResult candidate_;
        std::optional<Core::ActiveMapState> run_;
        RE::FormID legacyCell_ = 0;
        Core::LegacyBossObservation bossAtConfirmation_ = Core::LegacyBossObservation::Unknown;
        bool mapOnly_ = false;
        Phase phase_ = Phase::None;
        std::uint64_t world_ = 0;
        std::uint32_t unresolvedMapForms_ = 0;
        std::optional<Core::MapTravelRequest> escape_;
        bool escapeAttempted_ = false;
        double escapeSeconds_ = 0.0;
        std::optional<std::chrono::steady_clock::time_point> lastEligible_;
    };
}
