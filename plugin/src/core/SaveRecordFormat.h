#pragma once

#include "core/MapSave.h"
#include "core/GemForms.h"
#include "core/Gen1ItemRecord.h"
#include "core/SaveGeneration.h"
#include "core/SaveRecords.h"
#include "core/SaveRecordState.h"

#include <functional>
#include <span>
#include <string_view>

namespace SkyrimPoE::Core
{
    class DataPack;
}

namespace SkyrimPoE::Core::SaveRecord
{
    inline constexpr std::uint32_t kRecordCore = 'CORE';
    inline constexpr std::uint32_t kRecordGeneration = 'GENR';
    inline constexpr std::uint32_t kRecordGemKeys = 'GKEY';
    inline constexpr std::uint32_t kRecordTree = 'TREE';
    inline constexpr std::uint32_t kRecordGrantedSkills = 'GRNT';
    inline constexpr std::uint32_t kGrantedSkillsVersion = 1;
    inline constexpr std::uint32_t kRecordItems = 'ITEM';
    inline constexpr std::uint32_t kRecordWorldDrops = 'WDRP';
    inline constexpr std::uint32_t kRecordSpirit = 'SPRT';
    inline constexpr std::uint32_t kRecordGear = 'GEAR';
    inline constexpr std::uint32_t kRecordSpeedMods = 'SPDM';
    inline constexpr std::uint32_t kRecordPlayerRates = 'PRAT';
    inline constexpr std::uint32_t kRecordAtlas = 'ATLS';
    inline constexpr std::uint32_t kRecordMaps = 'MAPS';
    inline constexpr std::uint32_t kRecordStarter = 'STRT';
    inline constexpr std::uint32_t kCoreV3Version = 3;
    inline constexpr std::uint32_t kCoreVersion = 4;
    inline constexpr std::uint32_t kLegacyGemKeysVersion = 1;
    inline constexpr std::uint32_t kGemKeysVersion = 2;
    inline constexpr std::uint32_t kGemKeysV3Version = 3;
    inline constexpr std::uint32_t kLegacyTreeVersion = 1;
    inline constexpr std::uint32_t kTreeVersion = 2;
    inline constexpr std::uint32_t kTreeChoiceVersion = 3;
    inline constexpr std::uint32_t kLegacyItemsVersion = 1;
    inline constexpr std::uint32_t kItemsVersion = 2;
    inline constexpr std::uint32_t kItemsV3Version = 3;
    inline constexpr std::uint32_t kItemsV4Version = 4;
    inline constexpr std::uint32_t kWorldDropsVersion = 1;
    inline constexpr std::uint32_t kSpiritVersion = 1;
    inline constexpr std::uint32_t kLegacyGearVersion = 1;
    inline constexpr std::uint32_t kGearVersion = 2;
    inline constexpr std::uint32_t kGearV3Version = 3;
    inline constexpr std::uint32_t kGearV4Version = 4;
    inline constexpr std::uint32_t kGearItemVersion = 2;
    inline constexpr std::uint32_t kSpeedModsVersion = 1;
    inline constexpr std::uint32_t kPlayerRatesVersion = 1;
    inline constexpr std::uint32_t kAtlasVersion = kAtlasSaveVersion;
    inline constexpr std::uint32_t kMapsVersion = kMapSaveVersion;
    inline constexpr std::uint32_t kStarterVersion = 1;
    inline constexpr std::uint32_t kStarterChoiceVersion = 2;

    inline constexpr std::uint32_t kMaxListLen = 1024;
    inline constexpr std::uint32_t kMaxTreeNodes = 4096;
    inline constexpr std::uint32_t kMaxItemRecords = 8192;
    inline constexpr std::uint32_t kMaxWorldDropRecords = 64;
    inline constexpr std::uint32_t kMaxGemDepth = 4;
    inline constexpr std::uint32_t kMaxSocketedJewels = 64;
    inline constexpr std::uint32_t kMaxStarterGrantedIds = static_cast<std::uint32_t>(GemForms::kMaxStarterGrantedRecordIds);
    inline constexpr std::size_t kMaxStarterContentIdBytes = 64;
    inline constexpr std::uint32_t kPlayerRefFormId = 0x00000014;

    struct Gen1EquipmentState
    {
        Gen1ItemsRecord items;
        Gen1GearRecord gear;

        bool operator==(const Gen1EquipmentState&) const = default;
    };

    struct Snapshot
    {
        Runtime::PersistentState state;
        std::vector<Runtime::TrackedGemEntry> tracked;
        std::vector<Runtime::TrackedItemEntry> trackedItems;
        std::vector<Runtime::SavedWorldDropEntry> savedWorldDrops;
        ActiveMapState savedMapState;
        std::vector<std::pair<std::uint32_t, float>> savedSpeedMods;
        Gen1EquipmentState gen1Equipment{};
    };

    using RecordSink = std::function<bool(RawSaveRecord&&)>;
    using Report = std::function<void(std::string_view)>;

    struct PlayerRateDeltas
    {
        double speedMult = 0.0;
        double magickaRateMult = 0.0;

        bool operator==(const PlayerRateDeltas&) const = default;
    };

    struct PlayerRateReconciliation
    {
        float changeSpeedMult = 0.0f;
        float changeMagickaRateMult = 0.0f;
        PlayerRateDeltas applied;
    };

    struct GearHeader
    {
        struct Charm
        {
            std::uint8_t occupied = 0;
            std::uint8_t kind = 0;
            double charges = 0.0;
        };

        InventoryItemKey ring2Key{};
        std::uint32_t ring2BaseFormId = 0;
        InventoryItemKey beltKey{};
        std::uint32_t beltBaseFormId = 0;
        std::array<Charm, kMaxCharmSlots> charms{};
        std::uint32_t charmCount = 0;
        std::uint32_t jewelCount = 0;
        std::uint32_t jewelGeneration = 0;
    };

    struct GemKeyValidation
    {
        std::uint32_t generation;
        bool valid = true;
        bool allowDevelopmentGems = true;  // Standalone decoding has no GENR. DecideSave supplies the actual version.
    };

    struct ClearedInputAssignment
    {
        SkillInputSlot input = SkillInputSlot::NormalAttack;
        std::uint8_t previousSlot = kUnassignedSkillSlot;
        std::string gemId;
        std::string reason;
    };

    [[nodiscard]] constexpr bool IsGen1CoreVersion(std::uint32_t version) noexcept
    {
        return version == kCoreV3Version || version == kCoreVersion;
    }

    [[nodiscard]] std::string_view SkillInputName(SkillInputSlot input) noexcept;
    [[nodiscard]] bool CanAssignGemToInput(SkillInputSlot input, std::string_view gemId,
        const DataPack* pack = nullptr) noexcept;
    [[nodiscard]] std::vector<ClearedInputAssignment> SanitizeInputAssignments(
        InputAssignments& assignments,
        const std::array<SkillSlot, kSkillSlotCount>& slots,
        const DataPack* pack = nullptr);
    [[nodiscard]] std::vector<ClearedInputAssignment> SanitizeInputAssignments(
        Runtime::PersistentState& state,
        const DataPack* pack = nullptr);
    std::size_t ClearInputAssignmentsForSlot(InputAssignments& assignments, std::uint8_t slotIndex) noexcept;
    std::size_t ClearInputAssignmentsForSlot(Runtime::PersistentState& state, std::uint8_t slotIndex) noexcept;

    bool ReadGemInstance(std::span<const std::uint8_t>& bytes, GemInstance& out);
    // Legacy reads may recover a prefix. Version two requires the full payload.
    bool ReadGemKeysRecord(const RawSaveRecord& record, std::vector<Runtime::TrackedGemEntry>& out,
        GemKeyValidation* validation = nullptr);
    bool ReadLegacyCoreV2Front(std::span<const std::uint8_t>& bytes, Runtime::PersistentState& out);
    bool ReadLegacyCoreV2Slots(std::span<const std::uint8_t>& bytes, Runtime::PersistentState& out);
    bool ReadCoreV2(std::span<const std::uint8_t>& bytes, Runtime::PersistentState& out);
    bool ReadCoreRecord(const RawSaveRecord& record, Runtime::PersistentState& out);
    [[nodiscard]] bool AreValidPlayerRateDeltas(PlayerRateDeltas deltas) noexcept;
    [[nodiscard]] std::optional<PlayerRateDeltas> ReadPlayerRateRecord(const RawSaveRecord& record) noexcept;
    [[nodiscard]] std::optional<PlayerRateDeltas> ReadPlayerRates(const SaveRecordBatch& batch) noexcept;
    [[nodiscard]] float ComputePlayerRateDelta(double observed, double applied, double multiplier) noexcept;
    [[nodiscard]] PlayerRateReconciliation ReconcilePlayerRates(double speedMult, double magickaRateMult,
        PlayerRateDeltas applied, double speedFactor, double magickaRateFactor, double speedOffset = 0.0) noexcept;
    bool ReadTreeRecord(const RawSaveRecord& record, PassiveTreeState& out);
    bool ReadGrantedSkillRecord(const SaveRecordBatch& batch, PassiveTreeState& tree);
    // Leaves the cursor at the first jewel. Every socket in the record shares jewelGeneration.
    bool ReadGearHeader(std::uint32_t version, std::span<const std::uint8_t>& bytes, GearHeader& out);
    // Restores raw owner and form keys. The caller resolves Skyrim forms before applying them.
    [[nodiscard]] bool ReadGen1EquipmentRecords(const SaveRecordBatch& batch, std::uint32_t treeGeneration,
        Gen1EquipmentState& out, std::string_view* error = nullptr);
    // 7단계 G1(결정 247, 계약 2.2 규칙 2): ASCII 64바이트 이하, [a-z]+\.[A-Za-z0-9._]+ 문법.
    [[nodiscard]] bool IsValidStarterContentId(std::string_view id) noexcept;
    bool ReadStarterRecord(const RawSaveRecord& record, std::vector<std::string>& out,
        std::vector<std::uint64_t>* instances = nullptr);
    SaveDecision DecideSave(const SaveRecordBatch& batch, bool isNewGame, const SaveGeneration& pack,
        std::optional<std::uint32_t> activeTreeGeneration = std::nullopt);
    // 같은 게임 버전의 다른 빌드가 쓴 세이브인지 본다. GENR이 없거나 읽을 수 없으면 false.
    [[nodiscard]] bool IsFromOtherBuild(const SaveRecordBatch& batch, const SaveGeneration& pack);
    bool WriteSnapshot(const Snapshot& snapshot, const SaveGeneration& generation, const RecordSink& sink,
        const Report& reportWarning = {}, const Report& reportOmission = {});
}
