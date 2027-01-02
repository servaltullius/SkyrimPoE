#include "core/DataPack.h"
#include "core/Gen1ItemRecord.h"
#include "core/Migration.h"
#include "core/SaveRecordFormat.h"
#include "test_harness.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <limits>
#include <optional>

using namespace SkyrimPoE::Core;
using namespace SkyrimPoE::Core::SaveRecord;

namespace
{
    const SaveGeneration kPack{ "poe1", 0, "3.30", "1234567890abcdef", "0.1.0" };
    const SaveGeneration kGen1Pack{ "poe2", 1, "0.5", "1234567890abcdef", "0.1.0" };

    struct FakeOutput
    {
        std::vector<RawSaveRecord> records;
        std::vector<std::uint32_t> attempted;
        std::optional<std::uint32_t> failOpen;
        std::optional<std::uint32_t> failWrite;

        bool OpenRecord(std::uint32_t type, std::uint32_t version)
        {
            attempted.push_back(type);
            if (failOpen == type) {
                return false;
            }
            records.push_back({ type, version, {} });
            return true;
        }

        bool WriteRecordData(const void* data, std::uint32_t length)
        {
            auto& record = records.back();
            if (failWrite == record.type) {
                return false;
            }
            const auto* bytes = static_cast<const std::uint8_t*>(data);
            record.bytes.insert(record.bytes.end(), bytes, bytes + length);
            return true;
        }
    };

    struct FakeInput
    {
        const std::vector<RawSaveRecord>& records;
        std::optional<std::size_t> shortRecord = std::nullopt;
        std::optional<std::size_t> throwRecord = std::nullopt;

        SaveRecordBatch Collect() const
        {
            std::size_t nextIndex = 0;
            std::size_t offset = 0;
            const auto next = [&](std::uint32_t& type, std::uint32_t& version, std::uint32_t& length) {
                if (nextIndex == records.size()) {
                    return false;
                }
                const auto& record = records[nextIndex++];
                type = record.type;
                version = record.version;
                length = static_cast<std::uint32_t>(record.bytes.size());
                offset = 0;
                return true;
            };
            const auto read = [&](void* data, std::uint32_t size) {
                const auto index = nextIndex - 1;
                if (throwRecord == index) {
                    throw std::runtime_error("simulated read exception");
                }
                const auto readSize = shortRecord == index && offset + size == records[index].bytes.size() ?
                    size - 1 : size;
                std::memcpy(data, records[index].bytes.data() + offset, readSize);
                offset += readSize;
                return readSize;
            };
            return CollectSaveRecords(next, read);
        }
    };

    Snapshot MakeSnapshot(std::uint32_t exileLevel, std::uint32_t generation = 0)
    {
        Snapshot save;
        save.state.exileLevel = exileLevel;
        save.state.exileXp = 12345;
        save.state.starterGemsGiven = true;
        save.state.appliedHealthDelta = 2.5;
        auto& slot = save.state.slots[1];
        slot.occupied = true;
        slot.gem = GemInstance{ .instanceId = 11, .gemId = generation == 0 ? "IceNova" : "gem.IceNova" };
        slot.gem.socketedGems.push_back(GemInstance{
            .instanceId = 12, .gemId = generation == 0 ? "SupportAddedCold" : "sup.ConcentratedArea"
        });
        save.state.tree.generation = generation;
        save.state.tree.allocatedNodes = { 100, 351 };
        save.state.tree.masterySelections = { { 41, 12 }, { 3, 2 } };
        save.state.atlas.completedTierMask = 0x32;
        save.state.activeAuraMask = 2;
        save.tracked.push_back({ { 0x14, 9 }, false, slot.gem });
        if (generation == 0) {
            save.state.virtualRing2BaseFormId = 0x01001234;
            save.trackedItems.push_back({ { 0x14, 7 }, false, PoEItemRecord{} });
        } else {
            Gen1ItemRecord item;
            item.baseId = "base.Rawhide_Belt";
            save.gen1Equipment.items.items.push_back({ { 0x14, 7 }, false,
                { "SkyrimPoE.esp", 0x00001234 }, item });
            save.gen1Equipment.gear.treeGeneration = generation;
            save.gen1Equipment.gear.belt = { { 0x14, 7 }, 0x01001234 };
        }
        save.savedWorldDrops.push_back({ 0xFF001001, 0xFF001000, 0xFF001002, 3 });
        save.savedSpeedMods.push_back({ 0x123456, -5.0f });
        return save;
    }

    SaveRecordBatch EncodeToMemory(const Snapshot& save, const SaveGeneration& pack = kPack)
    {
        SaveRecordBatch batch;
        batch.complete = WriteSnapshot(save, pack, [&](RawSaveRecord&& record) {
            batch.records.push_back(std::move(record));
            return true;
        });
        return batch;
    }

    void Replay(const SaveRecordBatch& batch, FakeOutput& output)
    {
        POE_CHECK(ReplaySaveRecords(batch, [&](const RawSaveRecord& record) { return WriteSaveRecord(output, record); }));
    }

    RawSaveRecord& FindRecord(SaveRecordBatch& batch, std::uint32_t type)
    {
        const auto record = std::ranges::find(batch.records, type, &RawSaveRecord::type);
        POE_CHECK(record != batch.records.end());
        return *record;
    }
}

POE_TEST("Snapshot selects map and atlas record layouts for the content generation")
{
    for (const auto* pack : { &kPack, &kGen1Pack }) {
        const bool gen1 = pack->contentGeneration != 0;
        auto save = MakeSnapshot(27, pack->contentGeneration);
        save.state.atlas = { 1, 1, 1, false, true };
        auto& run = save.savedMapState;
        run.active = true;
        run.runId = 1;
        run.packVersion = 1;
        run.dungeonKey = "embershard";
        run.portalsRemaining = 3;
        run.revivesRemaining = 2;
        run.bossRecoveryPending = true;
        run.mapPackHash = std::string(64, 'a');
        auto batch = EncodeToMemory(save, *pack);
        POE_CHECK(batch.complete);
        const auto& atlas = FindRecord(batch, kRecordAtlas);
        POE_CHECK(atlas.version == (gen1 ? 2u : 1u));
        POE_CHECK(atlas.bytes.size() == (gen1 ? 9u : 8u));
        POE_CHECK(atlas.bytes.back() == (gen1 ? 1u : 0u));
        const auto& maps = FindRecord(batch, kRecordMaps);
        POE_CHECK(maps.version == (gen1 ? 4u : 3u));
        const auto decoded = ReadMapSave(maps.version, maps.bytes, [](auto raw, auto& resolved) {
            resolved = raw;
            return true;
        });
        POE_CHECK(decoded.run && decoded.run->active);
        POE_CHECK(decoded.run->revivesRemaining == (gen1 ? 2u : 0u));
        POE_CHECK(decoded.run->portalsRemaining == (gen1 ? 0u : 3u));
        POE_CHECK(decoded.run->bossRecoveryPending == gen1);
    }
}

POE_TEST("Generation-zero legacy records collect, restore CORE and write the same bytes")
{
    const auto original = MakeSnapshot(27);
    FakeOutput direct;
    POE_CHECK(WriteSnapshot(original, kPack, [&](const RawSaveRecord& record) { return WriteSaveRecord(direct, record); }));
    const auto snapshot = EncodeToMemory(original);
    POE_CHECK(snapshot.complete);
    POE_CHECK(snapshot.records == direct.records);
    POE_CHECK(direct.records.back().type == kRecordGeneration);
    const auto generation = direct.records.back();
    direct.records.pop_back();

    const auto collected = FakeInput{ direct.records }.Collect();
    POE_CHECK(collected.complete);
    POE_CHECK(DecideSave(collected, false, kPack).disposition == SaveDisposition::Normal);
    POE_CHECK(collected.records == direct.records);

    POE_CHECK(collected.records.front().type == kRecordCore);
    SkyrimPoE::Runtime::PersistentState restoredCore;
    std::span<const std::uint8_t> core = collected.records.front().bytes;
    POE_CHECK(ReadCoreV2(core, restoredCore));
    POE_CHECK(core.empty());
    POE_CHECK(restoredCore.exileLevel == 27);
    POE_CHECK(restoredCore.slots[1].gem.socketedGems.front().instanceId == 12);
    auto restored = original;
    restored.state.exileLevel = restoredCore.exileLevel;
    restored.state.exileXp = restoredCore.exileXp;
    restored.state.unallocatedPassivePoints = restoredCore.unallocatedPassivePoints;
    restored.state.className = std::move(restoredCore.className);
    restored.state.starterGemsGiven = restoredCore.starterGemsGiven;
    restored.state.nextGemInstanceId = restoredCore.nextGemInstanceId;
    restored.state.appliedHealthDelta = restoredCore.appliedHealthDelta;
    restored.state.appliedMagickaDelta = restoredCore.appliedMagickaDelta;
    restored.state.slots = std::move(restoredCore.slots);
    const auto reencoded = EncodeToMemory(restored);
    POE_CHECK(reencoded.records == snapshot.records);
    POE_CHECK(reencoded.records.back() == generation);

    FakeOutput replayed;
    Replay(collected, replayed);
    POE_CHECK(replayed.records == direct.records);
}

POE_TEST("PRAT round trips player rate deltas in both generations without changing the CORE payload")
{
    const auto legacy = EncodeToMemory(MakeSnapshot(27));
    for (const auto& pack : { kPack, kGen1Pack }) {
        auto expected = MakeSnapshot(27, pack.contentGeneration);
        const auto beforeRates = EncodeToMemory(expected, pack);
        expected.state.appliedSpeedMultDelta = 37.5;
        expected.state.appliedMagickaRateMultDelta = -58.75;
        SaveRecordBatch written;
        written.complete = WriteSnapshot(expected, pack, [&](RawSaveRecord&& record) {
            written.records.push_back(std::move(record));
            return true;
        });
        POE_CHECK(written.complete);
        const auto& core = written.records.front();
        POE_CHECK(core.type == kRecordCore && core.version == (pack.contentGeneration == 0 ? 2u : 4u));
        POE_CHECK(core.bytes == beforeRates.records.front().bytes);
        POE_CHECK(DecideSave(written, false, pack).disposition == SaveDisposition::Normal);

        SkyrimPoE::Runtime::PersistentState restored;
        POE_CHECK(ReadCoreRecord(core, restored));
        POE_CHECK(restored.slots[1].gem.socketedGems.front().instanceId == 12);
        const auto deltas = ReadPlayerRates(written);
        POE_CHECK(deltas.has_value());
        POE_CHECK_NEAR(deltas->speedMult, 37.5, 1e-9);
        POE_CHECK_NEAR(deltas->magickaRateMult, -58.75, 1e-9);
        const auto sync = ReconcilePlayerRates(137.5, 58.75, *deltas, 1.375, 0.5);
        POE_CHECK(sync.changeSpeedMult == 0.0f && sync.changeMagickaRateMult == 0.0f);
        POE_CHECK(sync.applied == *deltas);

        // A raw pre-load snapshot is replayed byte-for-byte even after reverting the live state.
        SaveRecordTransition transition;
        transition.BeginLoad(written);
        transition.Revert();
        transition.current = legacy;
        POE_CHECK(ReadPlayerRates(transition.RecordsForSave()) == deltas);
        transition.FinishLoad(false);
        FakeOutput replayed;
        Replay(transition.RecordsForSave(), replayed);
        POE_CHECK(replayed.records == written.records);
        transition.Revert();
        POE_CHECK(ReadPlayerRates(transition.RecordsForSave()) == PlayerRateDeltas{});
    }
}

POE_TEST("Damaged PRAT is preserved in either generation and CORE v3 still requires GENR")
{
    const SaveGeneration pack{ "poe2", 1, "0.5", "1234567890abcdef", "0.1.0" };
    auto save = MakeSnapshot(27, pack.contentGeneration);
    save.state.appliedMagickaRateMultDelta = -50.0;
    SaveRecordBatch written;
    written.complete = WriteSnapshot(save, pack, [&](RawSaveRecord&& record) {
        written.records.push_back(std::move(record));
        return true;
    });
    POE_CHECK(written.complete);
    auto gen0 = EncodeToMemory(MakeSnapshot(27));
    for (const auto& original : { written, gen0 }) {
        for (int problem = 0; problem < 6; ++problem) {
            auto bad = original;
            auto record = std::ranges::find(bad.records, kRecordPlayerRates, &RawSaveRecord::type);
            POE_CHECK(record != bad.records.end());
            if (problem == 0) record->bytes.pop_back();
            if (problem == 1) record->bytes.push_back(0);
            if (problem == 2) ++record->version;
            if (problem == 3) bad.records.push_back(*record);
            if (problem == 4 || problem == 5) {
                const double value = problem == 4 ? std::numeric_limits<double>::quiet_NaN() : std::numeric_limits<double>::max();
                std::memcpy(record->bytes.data(), &value, sizeof(value));
            }
            POE_CHECK(!ReadPlayerRates(bad));
            POE_CHECK(DecideSave(bad, false, pack).disposition == SaveDisposition::Preserve);
            POE_CHECK(DecideSave(bad, false, kPack).disposition == SaveDisposition::Preserve);
            FakeOutput replayed;
            Replay(bad, replayed);
            POE_CHECK(replayed.records == bad.records);
        }
    }
    auto bad = written;
    bad.records.front().bytes.pop_back();
    POE_CHECK(DecideSave(bad, false, pack).disposition == SaveDisposition::Preserve);

    bad = written;
    std::erase_if(bad.records, [](const auto& record) { return record.type == kRecordCore; });
    POE_CHECK(DecideSave(bad, false, pack).disposition == SaveDisposition::Preserve);

    bad = written;
    std::erase_if(bad.records, [](const auto& record) { return record.type == kRecordGeneration; });
    POE_CHECK(DecideSave(bad, false, pack).disposition == SaveDisposition::Preserve);
    POE_CHECK(DecideSave(bad, false, kPack).disposition == SaveDisposition::Preserve);

    // The unpublished extended v3 must not run with an untracked delta embedded in CORE.
    bad = written;
    std::erase_if(bad.records, [](const auto& record) { return record.type == kRecordPlayerRates; });
    bad.records.front().bytes.resize(bad.records.front().bytes.size() + 2 * sizeof(double));
    POE_CHECK(DecideSave(bad, false, pack).disposition == SaveDisposition::Preserve);
}

POE_TEST("Rain gem belongs only to dev saves and mixed CORE or GKEY is preserved before any write")
{
    auto dev = kGen1Pack;
    dev.gameVersion = "1.0-dev";
    auto clean = MakeSnapshot(90, 1);
    clean.state.tree.masterySelections.clear();
    clean.state.tree.classSelected = true;
    clean.state.tree.classContentId = "cls.Duelist";
    const auto normal = EncodeToMemory(clean, kGen1Pack);
    POE_CHECK(normal.complete && DecideSave(normal, false, kGen1Pack).disposition == SaveDisposition::Normal);
    for (const auto id : {"gem.RainOfArrows", "gem.HailstormRounds", "gem.SiphonElements", "gem.Snap"}) for (const bool fromSlot : {false, true}) {
        auto rain = clean;
        auto& gem = fromSlot ? rain.state.slots[1].gem : rain.tracked.front().gem;
        gem.gemId = id;
        gem.level = 11;
        const auto rejected = EncodeToMemory(rain, kGen1Pack);
        POE_CHECK(!rejected.complete && rejected.records.empty());
        const auto valid = EncodeToMemory(rain, dev);
        POE_CHECK(valid.complete && DecideSave(valid, false, dev).disposition == SaveDisposition::Normal);
        POE_CHECK(DecideSave(valid, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        auto mixed = normal;
        const auto type = fromSlot ? kRecordCore : kRecordGemKeys;
        auto dest = std::ranges::find(mixed.records, type, &RawSaveRecord::type);
        auto source = std::ranges::find(valid.records, type, &RawSaveRecord::type);
        POE_CHECK(dest != mixed.records.end() && source != valid.records.end());
        *dest = *source;
        POE_CHECK(DecideSave(mixed, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        FakeOutput output;
        Replay(mixed, output);
        POE_CHECK(output.records == mixed.records);
    }
}

POE_TEST("Collect, classify and replay choice and 0.5 saves without modifying incompatible records")
{
    auto trial = kGen1Pack;
    trial.gameVersion = "1.0-preview";
    auto base = MakeSnapshot(90, 1);
    auto& tree = base.state.tree;
    tree.classSelected = true;
    tree.classContentId = "cls.Duelist";
    tree.ascendancyId = "asc.MasteratArms";
    tree.allocatedNodes = { 30726, 45394 };
    tree.ascendancyMilestonesBitmask = 15;
    tree.masterySelections.clear();
    const auto legacy = EncodeToMemory(base, kGen1Pack);
    tree.choiceSelections[30726] = 49529;
    tree.enabledGrantedSkills = tree.choiceSelections;
    const auto current = EncodeToMemory(base, trial);
    POE_CHECK(legacy.complete && current.complete);

    const auto roundTrip = [&](const SaveRecordBatch& source, const SaveGeneration& pack, SaveDisposition expected) {
        auto changedBuild = pack;
        changedBuild.buildId = "fedcba0987654321";
        const auto batch = FakeInput{ source.records }.Collect();
        POE_CHECK(batch.complete && batch.records == source.records);
        POE_CHECK(DecideSave(batch, false, changedBuild, 1).disposition == expected);
        FakeOutput replayed;
        Replay(batch, replayed);
        POE_CHECK(replayed.records == source.records);
    };
    auto release = trial;
    release.gameVersion = "1.0.0";
    auto dev = trial;
    dev.gameVersion = "1.0-dev";
    POE_CHECK(DecideSave({}, false, dev).disposition == SaveDisposition::Preserve);
    POE_CHECK(DecideSave({}, true, dev).disposition == SaveDisposition::Normal);
    const auto devRecords = EncodeToMemory(base, dev);
    POE_CHECK(devRecords.complete);
    roundTrip(devRecords, dev, SaveDisposition::Normal);
    for (const auto& otherPack : { kGen1Pack, trial, release }) {
        roundTrip(devRecords, otherPack, SaveDisposition::Preserve);
    }
    roundTrip(legacy, dev, SaveDisposition::Preserve);
    roundTrip(current, dev, SaveDisposition::Preserve);
    roundTrip(EncodeToMemory(base, release), dev, SaveDisposition::Preserve);
    roundTrip(EncodeToMemory(MakeSnapshot(90, 0), kPack), dev, SaveDisposition::Preserve);
    auto abbreviated = trial;
    abbreviated.gameVersion = "1.0";
    auto released = EncodeToMemory(base, release);
    POE_CHECK(released.complete);
    for (bool preview : {false, true}) {
        auto source = preview ? current : released;
        const auto& same = preview ? trial : release;
        const auto& other = preview ? release : trial;
        for (int order = 0; order < 2; ++order) {
            roundTrip(source, same, SaveDisposition::Normal);
            roundTrip(source, other, SaveDisposition::Preserve);
            roundTrip(source, abbreviated, SaveDisposition::Preserve);
            std::ranges::reverse(source.records);
        }
    }
    roundTrip(legacy, abbreviated, SaveDisposition::Preserve);
    tree.choiceSelections.clear();
    tree.enabledGrantedSkills.clear();
    const auto emptyTrial = EncodeToMemory(base, trial);
    POE_CHECK(emptyTrial.complete);
    roundTrip(emptyTrial, release, SaveDisposition::Preserve);
    roundTrip(emptyTrial, trial, SaveDisposition::Normal);
    for (bool preview : { false, true }) {
        const auto& same = preview ? trial : kGen1Pack;
        const auto& other = preview ? kGen1Pack : trial;
        auto records = preview ? current : legacy;
        roundTrip(records, same, SaveDisposition::Normal);
        roundTrip(records, other, SaveDisposition::Preserve);
        std::ranges::reverse(records.records);
        roundTrip(records, same, SaveDisposition::Normal);
        for (auto type : { kRecordGeneration, kRecordTree, kRecordGrantedSkills }) {
            if (!preview && type == kRecordGrantedSkills) continue;
            const auto original = FindRecord(records, type);
            auto& rec = FindRecord(records, type);
            for (std::size_t n = 0; n < original.bytes.size(); ++n) {
                rec = original;
                rec.bytes.resize(n);
                roundTrip(records, same, SaveDisposition::Preserve);
            }
            rec = original;
            rec.bytes.push_back(0);
            roundTrip(records, same, SaveDisposition::Preserve);
            rec = original;
            rec.version = 99;
            roundTrip(records, same, SaveDisposition::Preserve);
            rec = original;
            auto duplicate = records;
            duplicate.records.push_back(original);
            roundTrip(duplicate, same, SaveDisposition::Preserve);
        }
    }
    auto mixed = legacy;
    auto copy = current;
    mixed.records.push_back(FindRecord(copy, kRecordGrantedSkills));
    roundTrip(mixed, kGen1Pack, SaveDisposition::Preserve);
    auto old = legacy;
    std::swap(FindRecord(old, kRecordGeneration), FindRecord(copy, kRecordGeneration));
    roundTrip(old, trial, SaveDisposition::Preserve);
    roundTrip(copy, kGen1Pack, SaveDisposition::Preserve);
}

POE_TEST("Normal generation-one loads require exactly one PRAT, CORE v3 and TREE v2")
{
    auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    const auto valid = EncodeToMemory(save, kGen1Pack);
    POE_CHECK(valid.complete && DecideSave(valid, false, kGen1Pack).disposition == SaveDisposition::Normal);
    for (const auto type : { kRecordPlayerRates, kRecordCore, kRecordTree }) {
        auto missing = valid;
        POE_CHECK(std::erase_if(missing.records, [type](const auto& record) { return record.type == type; }) == 1);
        POE_CHECK(DecideSave(missing, false, kGen1Pack).disposition == SaveDisposition::Preserve);

        auto duplicate = valid;
        duplicate.records.push_back(FindRecord(duplicate, type));
        POE_CHECK(DecideSave(duplicate, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }

    // TREE v1 has two class bytes followed by an empty ascendancy, zero list counts and three counters.
    const RawSaveRecord legacyTree{ kRecordTree, kLegacyTreeVersion,
        std::vector<std::uint8_t>(2 + 6 * sizeof(std::uint32_t)) };
    PassiveTreeState restored;
    POE_CHECK(ReadTreeRecord(legacyTree, restored) && restored.generation == 0);
    auto wrongVersion = valid;
    FindRecord(wrongVersion, kRecordTree) = legacyTree;
    POE_CHECK(DecideSave(wrongVersion, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    auto legacy = EncodeToMemory(MakeSnapshot(27));
    FindRecord(legacy, kRecordTree) = legacyTree;
    POE_CHECK(DecideSave(legacy, false, kPack).disposition == SaveDisposition::Normal);
}

POE_TEST("Generation-one GENR rejects a fully readable CORE v2")
{
    auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    auto batch = EncodeToMemory(save, kGen1Pack);
    auto gen0 = EncodeToMemory(MakeSnapshot(27));
    FindRecord(batch, kRecordCore) = FindRecord(gen0, kRecordCore);
    SkyrimPoE::Runtime::PersistentState restored;
    POE_CHECK(ReadCoreRecord(FindRecord(batch, kRecordCore), restored));
    POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Preserve);
}

POE_TEST("CORE v3 rejects nonfinite health and magicka deltas while v2 still reads them as zero")
{
    for (const auto invalid : { std::numeric_limits<double>::quiet_NaN(),
             std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() }) {
        for (const auto delta : { &SkyrimPoE::Runtime::PersistentState::appliedHealthDelta,
                 &SkyrimPoE::Runtime::PersistentState::appliedMagickaDelta }) {
            auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
            save.state.*delta = invalid;
            auto batch = EncodeToMemory(save, kGen1Pack);
            auto& core = FindRecord(batch, kRecordCore);
            SkyrimPoE::Runtime::PersistentState restored;
            restored.exileLevel = 99;
            POE_CHECK(!ReadCoreRecord(core, restored) && restored.exileLevel == 99);
            POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Preserve);
            core.version = kLegacyCoreVersion;
            POE_CHECK(ReadCoreRecord(core, restored) && restored.*delta == 0.0);
        }
    }
}

POE_TEST("Truncated TREE is preserved even if its generation was fully read")
{
    for (const auto& pack : { kPack, kGen1Pack }) {
        auto save = MakeSnapshot(27, pack.contentGeneration);
        auto batch = EncodeToMemory(save, pack);
        if (pack.contentGeneration == 0) {
            auto duplicate = batch;
            duplicate.records.push_back(FindRecord(duplicate, kRecordTree));
            POE_CHECK(DecideSave(duplicate, false, kPack).disposition == SaveDisposition::Preserve);
            POE_CHECK(DecideSave(duplicate, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        }
        FindRecord(batch, kRecordTree).bytes.resize(sizeof(std::uint32_t));
        POE_CHECK(DecideSave(batch, false, pack).disposition == SaveDisposition::Preserve);
        if (pack.contentGeneration == 0) {
            POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        }
    }
}

POE_TEST("Prior TREE v2 loads but a duplicate attribute selection key preserves the save")
{
    auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    auto batch = EncodeToMemory(save, kGen1Pack);
    auto& tree = FindRecord(batch, kRecordTree);
    const auto setTree = [&](const auto& words) {
        tree.bytes.resize(sizeof(words));
        std::memcpy(tree.bytes.data(), words.data(), sizeof(words));
    };
    // Generation, class length, ascendancy length, node count, node, choice count,
    // attribute pairs, mastery count, boss kills, dragon kills, milestones.
    setTree(std::array{ 1u, 0u, 0u, 1u, 351u, 1u, 351u, 1u, 0u, 3u, 4u, 0u });
    PassiveTreeState restored;
    POE_CHECK(ReadTreeRecord(tree, restored) && restored.attributeSelections.at(351) == 1);
    POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Normal);
    setTree(std::array{ 1u, 0u, 0u, 1u, 351u, 2u, 351u, 1u, 351u, 2u, 0u, 3u, 4u, 0u });
    POE_CHECK(!ReadTreeRecord(tree, restored) && restored.attributeSelections.at(351) == 1);
    POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Preserve);
}

POE_TEST("Saving a selected class without an ID warns and keeps TREE; loading that invalid flag preserves")
{
    auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    save.state.tree.classSelected = true;
    save.state.tree.bossKillCount = 7;
    SaveRecordBatch batch;
    std::vector<std::string> warnings;
    POE_CHECK(WriteSnapshot(save, kGen1Pack, [&](RawSaveRecord&& record) {
        batch.records.push_back(std::move(record));
        return true;
    }, [&](std::string_view warning) { warnings.emplace_back(warning); }));
    POE_CHECK(warnings.size() == 1 && warnings.front().find("TREE") != std::string::npos);
    POE_CHECK(batch.records.back().type == kRecordGeneration);
    auto& tree = FindRecord(batch, kRecordTree);
    PassiveTreeState restored;
    POE_CHECK(ReadTreeRecord(tree, restored) && !restored.classSelected && restored.classContentId.empty());
    POE_CHECK(restored.bossKillCount == 7);
    POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Normal);

    constexpr std::size_t selectedOffset = 2 * sizeof(std::uint32_t);  // generation and class field marker
    tree.bytes.at(selectedOffset) = 1;
    POE_CHECK(!ReadTreeRecord(tree, restored));
    POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Preserve);
}

POE_TEST("Items whose owner plugin is gone survive every resave without taking another plugin's number")
{
    // 첫 저장에서는 Old.esp가 05번, New.esp가 06번이었다. Old.esp를 빼면 New.esp가 05번으로 당겨져 두 주인의 옛 번호와 새 번호가 겹친다.
    constexpr std::uint32_t oldOwner = 0x05000800;
    constexpr std::uint32_t newOwner = 0x06000800;
    const auto ownerAfterRemoval = [](std::uint32_t raw) {
        switch (raw >> 24u) {
        case 0x00: return raw;
        case 0x06: return 0x05000000u | (raw & 0x00FFFFFFu);
        default: return 0u;
        }
    };
    const auto ownerInSameOrder = [](std::uint32_t raw) { return raw; };

    for (const bool lostFirst : { true, false }) {
        auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
        auto& items = save.gen1Equipment.items.items;
        auto lost = items.front();
        lost.key = { oldOwner, 7 };
        lost.item.itemLevel = 11;
        auto moved = items.front();
        moved.key = { newOwner, 7 };
        moved.item.itemLevel = 22;
        items.push_back(lostFirst ? lost : moved);
        items.push_back(lostFirst ? moved : lost);

        const auto resave = [&](auto&& ownerNow) {
            for (auto& entry : items) {
                entry.key = Gen1ItemKeyForResave(entry.key, ownerNow(entry.key.ownerFormId));
            }
            auto batch = EncodeToMemory(save, kGen1Pack);
            POE_CHECK(batch.complete);
            (void)FindRecord(batch, kRecordItems);
            (void)FindRecord(batch, kRecordGeneration);
            POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Normal);
            Gen1EquipmentState loaded;
            POE_CHECK(ReadGen1EquipmentRecords(batch, save.state.tree.generation, loaded));
            POE_CHECK(loaded == save.gen1Equipment);
            save.gen1Equipment = loaded;
        };
        const auto ownerOf = [&](std::uint32_t itemLevel) {
            const auto found = std::ranges::find_if(items, [&](const auto& entry) { return entry.item.itemLevel == itemLevel; });
            POE_CHECK(found != items.end());
            return found->key.ownerFormId;
        };

        resave(ownerInSameOrder);
        resave(ownerAfterRemoval);
        POE_CHECK(items.size() == 3);
        POE_CHECK(ownerOf(22) == 0x05000800u);
        // 05번은 이제 New.esp다. 잃은 장비의 주인을 05번으로 남기면 다음 로드에서 New.esp의 물건으로 읽힌다.
        POE_CHECK(ownerOf(11) == 0u);
        resave(ownerInSameOrder);
        POE_CHECK(items.size() == 3);
        POE_CHECK(ownerOf(22) == 0x05000800u);
        POE_CHECK(ownerOf(11) == 0u);
    }
}

POE_TEST("A PRAT-only generation-zero save supplies both deltas and is not a first install")
{
    auto save = MakeSnapshot(27);
    save.state.appliedSpeedMultDelta = 20.0;
    save.state.appliedMagickaRateMultDelta = -5.0;
    auto batch = EncodeToMemory(save);
    const SaveRecordBatch onlyRates{ { FindRecord(batch, kRecordPlayerRates) } };
    POE_CHECK(DecideSave(onlyRates, false, kPack).disposition == SaveDisposition::Normal);
    POE_CHECK((ReadPlayerRates(onlyRates) == PlayerRateDeltas{ 20.0, -5.0 }));
    POE_CHECK(DecideSave(onlyRates, false, kGen1Pack).disposition == SaveDisposition::Preserve);
}

POE_TEST("Player rate reconciliation converges on a new game, an old save and a changed build after reload")
{
    auto old = EncodeToMemory(MakeSnapshot(27));
    std::erase_if(old.records, [](const auto& record) { return record.type == kRecordPlayerRates; });
    POE_CHECK(DecideSave(old, false, kPack).disposition == SaveDisposition::Normal);
    for (const auto& original : { SaveRecordBatch{}, old }) {
        const auto deltas = ReadPlayerRates(original);
        POE_CHECK(deltas == PlayerRateDeltas{});
        const auto first = ReconcilePlayerRates(120.0, 150.0, *deltas, 1.25, 0.5);
        POE_CHECK_NEAR(first.changeSpeedMult, 30.0, 1e-6);
        POE_CHECK_NEAR(first.changeMagickaRateMult, -75.0, 1e-6);

        // Change the factors with the first deltas still active, then save and load those actor values.
        const auto changed = ReconcilePlayerRates(150.0, 75.0, first.applied, 1.5, 0.8);
        POE_CHECK_NEAR(changed.changeSpeedMult, 30.0, 1e-6);
        POE_CHECK_NEAR(changed.changeMagickaRateMult, 45.0, 1e-6);
        auto save = MakeSnapshot(27);
        save.state.appliedSpeedMultDelta = changed.applied.speedMult;
        save.state.appliedMagickaRateMultDelta = changed.applied.magickaRateMult;
        const auto fromSave = ReadPlayerRates(EncodeToMemory(save));
        POE_CHECK(fromSave == changed.applied);
        const auto loaded = ReconcilePlayerRates(180.0, 120.0, *fromSave, 1.5, 0.8);
        POE_CHECK(loaded.changeSpeedMult == 0.0f && loaded.changeMagickaRateMult == 0.0f);
        const auto reverted = ReconcilePlayerRates(180.0, 120.0, loaded.applied, 1.0, 1.0);
        POE_CHECK_NEAR(180.0 + reverted.changeSpeedMult, 120.0, 1e-6);
        POE_CHECK_NEAR(120.0 + reverted.changeMagickaRateMult, 150.0, 1e-6);
        POE_CHECK(reverted.applied == PlayerRateDeltas{});
    }
}

POE_TEST("Player rate deltas retain changes from other effects and can be removed exactly")
{
    const auto initialSpeed = ComputePlayerRateDelta(120.0, 0.0, 1.2);
    POE_CHECK_NEAR(initialSpeed, 24.0, 1e-6);
    const auto updatedSpeed = ComputePlayerRateDelta(114.0, initialSpeed, 1.2);
    POE_CHECK_NEAR(updatedSpeed, -6.0, 1e-6);
    POE_CHECK_NEAR(ComputePlayerRateDelta(108.0, initialSpeed + updatedSpeed, 1.0), -18.0, 1e-6);

    const auto initialRate = ComputePlayerRateDelta(150.0, 0.0, 0.5);
    POE_CHECK_NEAR(initialRate, -75.0, 1e-6);
    const auto externalRateChange = ComputePlayerRateDelta(95.0, initialRate, 0.5);
    POE_CHECK_NEAR(externalRateChange, -10.0, 1e-6);
    POE_CHECK_NEAR(ComputePlayerRateDelta(85.0, initialRate + externalRateChange, 1.0), 85.0, 1e-6);
}

POE_TEST("Short reads discard the whole record and preserve complete siblings, including unknown and empty records")
{
    const std::vector<RawSaveRecord> records{
        { kRecordCore, kCoreVersion, { 1, 2, 3 } },
        { kRecordGeneration, kGenerationRecordVersion, std::vector<std::uint8_t>(70000, 4) },
        { 0x76543210, 42, {} },
        { 0x76543210, 42, { 10, 255, 0 } },
    };
    const FakeInput reader{ records, 1 };
    const auto collected = reader.Collect();
    POE_CHECK(!collected.complete);
    POE_CHECK(DecideSave(collected, false, kPack).disposition == SaveDisposition::Preserve);
    FakeOutput output;
    Replay(collected, output);
    const std::vector expected{ records[0], records[2], records[3] };
    POE_CHECK(output.records == expected);
}

POE_TEST("Collection exceptions retain only records finished before the exception")
{
    const std::vector<RawSaveRecord> records{ { 31, 7, { 5 } }, { 17, 3, { 1, 2 } } };
    const auto batch = FakeInput{ records, std::nullopt, 1 }.Collect();
    POE_CHECK(!batch.complete);
    POE_CHECK(batch.records == std::vector{ records.front() });
}

POE_TEST("Each read chunk starts zeroed even when an EOF is concealed by the interface")
{
    bool nextCalled = false;
    const auto batch = CollectSaveRecords(
        [&](auto& type, auto& version, auto& length) {
            type = 7;
            version = 1;
            length = 64 * 1024 + 1;
            return !std::exchange(nextCalled, true);
        },
        [](void* data, std::uint32_t size) {
            if (size > 1) {
                std::memset(data, 0xA5, size);
            }
            return size;
        });
    POE_CHECK(batch.complete);
    POE_CHECK(batch.records.front().bytes.front() == 0xA5);
    POE_CHECK(batch.records.front().bytes.back() == 0);
}

POE_TEST("Collection enforces the per-record and total co-save size limits before reading")
{
    constexpr std::uint32_t lengths[]{
        kMaxSaveRecordBytes + 1, kMaxSaveRecordBytes, kMaxSaveRecordBytes, kMaxSaveRecordBytes, kMaxSaveRecordBytes
    };
    std::uint32_t record = 0;
    std::uint32_t bytesRead = 0;
    const auto batch = CollectSaveRecords(
        [&](auto& type, auto& version, auto& length) {
            if (record == std::size(lengths)) {
                return false;
            }
            length = lengths[record++];
            type = record;
            version = 7;
            return true;
        },
        [&](void*, std::uint32_t size) {
            POE_CHECK(record >= 2 && record <= 4);
            bytesRead += size;
            return size;
        });
    POE_CHECK(!batch.complete);
    POE_CHECK(batch.records.size() == 3);
    POE_CHECK(bytesRead == 3 * kMaxSaveRecordBytes);
    POE_CHECK(DecideSave(batch, false, kPack).disposition == SaveDisposition::Preserve);
}

POE_TEST("Failed load restores A's pre-load snapshot after revert and collection of B")
{
    const auto saveA = EncodeToMemory(MakeSnapshot(27));
    const auto saveB = EncodeToMemory(MakeSnapshot(70));
    for (const bool complete : { true, false }) {
        SaveRecordTransition transition;
        transition.current = saveA;
        transition.current.complete = complete;
        transition.BeginLoad(transition.current);
        transition.Revert();
        transition.current = FakeInput{ saveB.records }.Collect();
        transition.receivedLoad = true;
        POE_CHECK(transition.RecordsForSave().records == saveA.records);
        transition.FinishLoad(false);
        FakeOutput output;
        Replay(transition.RecordsForSave(), output);
        POE_CHECK(output.records == saveA.records);
        POE_CHECK(transition.current.complete == complete);
    }
}

POE_TEST("Successful load discards the snapshot and a later unpaired revert clears the loaded records")
{
    SaveRecordTransition transition;
    transition.BeginLoad(EncodeToMemory(MakeSnapshot(27)));
    transition.Revert();
    const auto saveB = EncodeToMemory(MakeSnapshot(70));
    transition.current = FakeInput{ saveB.records }.Collect();
    transition.receivedLoad = true;
    transition.FinishLoad(true);
    POE_CHECK(transition.RecordsForSave().records == saveB.records);

    transition.Revert();
    POE_CHECK(!transition.IsLoading());
    POE_CHECK(!transition.receivedLoad);
    FakeOutput output;
    Replay(transition.RecordsForSave(), output);
    POE_CHECK(output.records.empty());
}

POE_TEST("Normal write omits GENR after a failed record open or data write")
{
    const auto snapshot = MakeSnapshot(27);
    for (const bool failOpen : { true, false }) {
        FakeOutput output;
        (failOpen ? output.failOpen : output.failWrite) = kRecordItems;
        POE_CHECK(!WriteSnapshot(snapshot, kPack, [&](const RawSaveRecord& record) { return WriteSaveRecord(output, record); }));
        POE_CHECK(std::ranges::find(output.attempted, kRecordMaps) != output.attempted.end());
        POE_CHECK(std::ranges::find(output.attempted, kRecordGeneration) == output.attempted.end());
    }
}

POE_TEST("Generation-one ITEM or GEAR v4 failure leaves GENR unwritten")
{
    const auto snapshot = MakeSnapshot(27, kGen1Pack.contentGeneration);
    for (const auto type : { kRecordItems, kRecordGear }) {
        for (const bool failOpen : { true, false }) {
            FakeOutput output;
            (failOpen ? output.failOpen : output.failWrite) = type;
            POE_CHECK(!WriteSnapshot(snapshot, kGen1Pack,
                [&](const RawSaveRecord& record) { return WriteSaveRecord(output, record); }));
            POE_CHECK(std::ranges::find(output.attempted, type) != output.attempted.end());
            POE_CHECK(std::ranges::find(output.attempted, kRecordGeneration) == output.attempted.end());
        }

        auto invalid = snapshot;
        if (type == kRecordItems) {
            invalid.gen1Equipment.items.items.front().baseForm.pluginName.clear();
        } else {
            invalid.gen1Equipment.gear.charms.push_back({ 3, "charm.Ruby", 1.0 });
        }
        auto recorded = EncodeToMemory(invalid, kGen1Pack);
        POE_CHECK(!recorded.complete);
        POE_CHECK(std::ranges::find(recorded.records, type, &RawSaveRecord::type) == recorded.records.end());
        POE_CHECK(std::ranges::find(recorded.records, kRecordGeneration, &RawSaveRecord::type) == recorded.records.end());
    }
}

POE_TEST("Replay returns failure and still attempts each later complete record")
{
    const SaveRecordBatch batch{ { { 3, 1, { 5 } }, { 4, 42, { 6, 0 } } }, false };
    FakeOutput output;
    output.failWrite = 3;
    POE_CHECK(!ReplaySaveRecords(batch, [&](const RawSaveRecord& record) { return WriteSaveRecord(output, record); }));
    POE_CHECK(output.records.back() == batch.records.back());
}

namespace
{
    RawSaveRecord MakeRawStarterRecord(std::uint32_t version, std::uint32_t count,
        const std::vector<std::string>& ids, std::vector<std::uint8_t> trailing = {})
    {
        RawSaveRecord record{ kRecordStarter, version, {} };
        const auto append = [&](const void* data, std::size_t size) {
            const auto* bytes = static_cast<const std::uint8_t*>(data);
            record.bytes.insert(record.bytes.end(), bytes, bytes + size);
        };
        append(&count, sizeof(count));
        for (const auto& id : ids) {
            const auto len = static_cast<std::uint32_t>(id.size());
            append(&len, sizeof(len));
            if (len != 0) {
                append(id.data(), len);
            }
        }
        record.bytes.insert(record.bytes.end(), trailing.begin(), trailing.end());
        return record;
    }
}

POE_TEST("STRT v1 round trips empty lists, multiple IDs in order, and unknown valid content IDs")
{
    POE_CHECK(IsValidStarterContentId("gem.Spark"));
    POE_CHECK(IsValidStarterContentId("sup.Chain1"));
    POE_CHECK(IsValidStarterContentId("future.Unknown_Reward.v2"));
    POE_CHECK(IsValidStarterContentId(std::string("gem.") + std::string(kMaxStarterContentIdBytes - 4, 'a')));
    for (const std::string invalid : {
             std::string(""), std::string("Spark"), std::string(".Spark"), std::string("gem."),
             std::string("Gem.Spark"), std::string("gem1.Spark"), std::string("gem_1.Spark"),
             std::string("gem.Spark!"), std::string("gem.Spark "), std::string("gem.\xEA\xB0\x80"),
             std::string("gem.") + std::string(kMaxStarterContentIdBytes - 3, 'a') }) {
        POE_CHECK(!IsValidStarterContentId(invalid));
    }

    // 빈 목록 왕복
    {
        auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
        save.state.starterGrantedIds.clear();
        auto batch = EncodeToMemory(save, kGen1Pack);
        POE_CHECK(batch.complete);
        POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Normal);
        const auto& strt = FindRecord(batch, kRecordStarter);
        POE_CHECK(strt.version == kStarterChoiceVersion && strt.bytes.size() == sizeof(std::uint32_t));
        std::vector<std::string> restored{ "stale.Entry" };
        POE_CHECK(ReadStarterRecord(strt, restored) && restored.empty());
    }

    // 여러 ID 및 현재 빌드가 모르는 유효 ID 보존·순서 유지
    {
        auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
        save.state.starterGrantedIds = { "gem.Spark", "future.Unknown_Gem.v2", "sup.Fork", "currency.ExaltedOrb" };
        auto batch = EncodeToMemory(save, kGen1Pack);
        POE_CHECK(batch.complete);
        POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Normal);
        const auto& strt = FindRecord(batch, kRecordStarter);
        std::vector<std::string> restored;
        POE_CHECK(ReadStarterRecord(strt, restored) && restored == save.state.starterGrantedIds);

        auto resaved = save;
        resaved.state.starterGrantedIds = restored;
        auto secondBatch = EncodeToMemory(resaved, kGen1Pack);
        POE_CHECK(FindRecord(secondBatch, kRecordStarter) == strt);
    }

    // 상한 256개 허용
    {
        auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
        save.state.starterGrantedIds.clear();
        for (std::uint32_t i = 0; i < kMaxStarterGrantedIds; ++i) {
            save.state.starterGrantedIds.push_back("gem.Item_" + std::to_string(i));
        }
        auto batch = EncodeToMemory(save, kGen1Pack);
        POE_CHECK(batch.complete);
        POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Normal);
        std::vector<std::string> restored;
        POE_CHECK(ReadStarterRecord(FindRecord(batch, kRecordStarter), restored));
        POE_CHECK(restored == save.state.starterGrantedIds);
    }
}

POE_TEST("STRT v1 rejects count over 256, oversized IDs, syntax errors, duplicates, trailing bytes, wrong version and truncation")
{
    const std::vector<std::string> sentinel{ "gem.KeepMe" };
    const auto checkRejected = [&](const RawSaveRecord& record) {
        auto out = sentinel;
        POE_CHECK(!ReadStarterRecord(record, out));
        POE_CHECK(out == sentinel);
    };

    // 개수 257 거부
    {
        std::vector<std::string> tooMany;
        tooMany.reserve(kMaxStarterGrantedIds + 1);
        for (std::uint32_t i = 0; i <= kMaxStarterGrantedIds; ++i) {
            tooMany.push_back("gem.Item_" + std::to_string(i));
        }
        checkRejected(MakeRawStarterRecord(kStarterVersion, kMaxStarterGrantedIds + 1, tooMany));
    }

    // 64바이트 넘는 ID 거부 (65바이트, SaveString 한도 256 이내이지만 콘텐츠 ID 한도 초과)
    checkRejected(MakeRawStarterRecord(kStarterVersion, 1, { "gem." + std::string(61, 'x') }));

    // 문법 오류 ID 거부
    for (const std::string badId : {
             std::string(""), std::string("Spark"), std::string(".Spark"), std::string("gem."),
             std::string("Gem.Spark"), std::string("gem1.Spark"), std::string("gem.Bad-Id"),
             std::string("gem.Bad Id"), std::string("gem.\xEC\x8A\xA4") }) {
        checkRejected(MakeRawStarterRecord(kStarterVersion, 1, { badId }));
    }

    // 중복 ID 거부
    checkRejected(MakeRawStarterRecord(kStarterVersion, 3, { "gem.Spark", "sup.Fork", "gem.Spark" }));

    // 뒤 바이트 거부
    checkRejected(MakeRawStarterRecord(kStarterVersion, 1, { "gem.Spark" }, { 0 }));
    checkRejected(MakeRawStarterRecord(kStarterVersion, 0, {}, { 0xFF }));

    // 잘린 본문 (모든 접두) 거부
    const auto valid = MakeRawStarterRecord(kStarterVersion, 2, { "gem.Spark", "sup.Fork" });
    std::vector<std::string> parsed;
    POE_CHECK(ReadStarterRecord(valid, parsed) && parsed.size() == 2);
    for (std::size_t size = 0; size < valid.bytes.size(); ++size) {
        RawSaveRecord truncated = valid;
        truncated.bytes.resize(size);
        checkRejected(truncated);
    }

    // 잘못된 판·타입 거부
    for (const auto badVer : { 0u, kStarterChoiceVersion + 1 }) {
        RawSaveRecord wrongVer = valid;
        wrongVer.version = badVer;
        checkRejected(wrongVer);
    }
    RawSaveRecord wrongType = valid;
    wrongType.type = kRecordCore;
    checkRejected(wrongType);
}

POE_TEST("DecideSave enforces STRT presence and validity in generation one and forbids it in generation zero")
{
    auto gen1Save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    gen1Save.state.starterGrantedIds = { "gem.Spark" };
    const auto validGen1 = EncodeToMemory(gen1Save, kGen1Pack);
    POE_CHECK(validGen1.complete && DecideSave(validGen1, false, kGen1Pack).disposition == SaveDisposition::Normal);

    // 세대 1 Normal에서 STRT 없음 → Preserve
    {
        auto missing = validGen1;
        POE_CHECK(std::erase_if(missing.records, [](const auto& r) { return r.type == kRecordStarter; }) == 1);
        POE_CHECK(DecideSave(missing, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }

    // 세대 1 Normal에서 STRT 둘 → Preserve
    {
        auto duplicate = validGen1;
        duplicate.records.push_back(FindRecord(duplicate, kRecordStarter));
        POE_CHECK(DecideSave(duplicate, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }

    // 세대 1 Normal에서 STRT 손상(잘림·뒤 바이트·중복 ID·문법 오류·판 오류) → Preserve
    for (const auto& badStarter : {
             MakeRawStarterRecord(kStarterVersion, 1, { "gem.Spark" }, { 0 }),
             MakeRawStarterRecord(kStarterVersion, 2, { "gem.Spark", "gem.Spark" }),
             MakeRawStarterRecord(kStarterVersion, 1, { "InvalidId" }),
             MakeRawStarterRecord(kStarterChoiceVersion + 1, 1, { "gem.Spark" }),
             RawSaveRecord{ kRecordStarter, kStarterVersion, { 1, 0 } } }) {
        auto damaged = validGen1;
        FindRecord(damaged, kRecordStarter) = badStarter;
        POE_CHECK(DecideSave(damaged, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }

    // 최초 설치(모드 기록 없음)와 새 게임은 STRT 없어도 통과
    POE_CHECK(DecideSave(SaveRecordBatch{}, false, kGen1Pack).disposition == SaveDisposition::FirstInstall);
    POE_CHECK(DecideSave(SaveRecordBatch{}, true, kGen1Pack).disposition == SaveDisposition::Normal);

    // 구판 정리 입력(GENR poe1/0, 무스탬프)은 STRT 없어도 통과하고, STRT가 섞여 있으면 Preserve
    const auto validGen0 = EncodeToMemory(MakeSnapshot(27, 0), kPack);
    auto unstampedGen0 = validGen0;
    POE_CHECK(std::erase_if(unstampedGen0.records, [](const auto& r) { return r.type == kRecordGeneration; }) == 1);
    for (const auto& legacy : { validGen0, unstampedGen0 }) {
        POE_CHECK(std::ranges::find(legacy.records, kRecordStarter, &RawSaveRecord::type) == legacy.records.end());
        POE_CHECK(DecideSave(legacy, false, kPack).disposition == SaveDisposition::Normal);
        POE_CHECK(DecideSave(legacy, false, kGen1Pack).disposition == SaveDisposition::CleanupFromLegacy);

        auto poisoned = legacy;
        poisoned.records.push_back(MakeRawStarterRecord(kStarterVersion, 0, {}));
        POE_CHECK(DecideSave(poisoned, false, kPack).disposition == SaveDisposition::Preserve);
        POE_CHECK(DecideSave(poisoned, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }

    // 세대 0 팩에 STRT만 단독으로 있어도 Preserve
    const SaveRecordBatch onlyStarter{ { MakeRawStarterRecord(kStarterVersion, 0, {}) } };
    POE_CHECK(DecideSave(onlyStarter, false, kPack).disposition == SaveDisposition::Preserve);
    POE_CHECK(DecideSave(onlyStarter, false, kGen1Pack).disposition == SaveDisposition::Preserve);
}

POE_TEST("WriteSnapshot writes one STRT in generation one, none in generation zero, and omits GENR when STRT fails")
{
    // 세대 1에는 STRT 정확히 하나, 세대 0에는 STRT 없음(필드에 값이 있어도 쓰지 않으며 바이트 불변)
    auto gen0Empty = MakeSnapshot(27, 0);
    auto gen0WithIds = gen0Empty;
    gen0WithIds.state.starterGrantedIds = { "gem.Spark" };
    const auto gen0BatchA = EncodeToMemory(gen0Empty, kPack);
    const auto gen0BatchB = EncodeToMemory(gen0WithIds, kPack);
    POE_CHECK(gen0BatchA.complete && gen0BatchB.complete);
    POE_CHECK(gen0BatchA.records == gen0BatchB.records);
    POE_CHECK(std::ranges::count(gen0BatchA.records, kRecordStarter, &RawSaveRecord::type) == 0);

    auto gen1 = MakeSnapshot(27, kGen1Pack.contentGeneration);
    gen1.state.starterGrantedIds = { "gem.Spark" };
    const auto gen1Batch = EncodeToMemory(gen1, kGen1Pack);
    POE_CHECK(gen1Batch.complete);
    POE_CHECK(std::ranges::count(gen1Batch.records, kRecordStarter, &RawSaveRecord::type) == 1);
    POE_CHECK(gen1Batch.records.back().type == kRecordGeneration);

    // STRT 열기·쓰기 실패 시 GENR 생략
    for (const bool failOpen : { true, false }) {
        FakeOutput output;
        (failOpen ? output.failOpen : output.failWrite) = kRecordStarter;
        POE_CHECK(!WriteSnapshot(gen1, kGen1Pack, [&](const RawSaveRecord& record) {
            return WriteSaveRecord(output, record);
        }));
        POE_CHECK(std::ranges::find(output.attempted, kRecordStarter) != output.attempted.end());
        POE_CHECK(std::ranges::find(output.attempted, kRecordGeneration) == output.attempted.end());
    }

    // 잘못된 STRT 내용(중복·문법 오류·상한 초과)도 실패 처리하고 GENR 생략
    for (const auto badCase : { 0, 1, 2 }) {
        auto bad = gen1;
        if (badCase == 0) {
            bad.state.starterGrantedIds = { "gem.Spark", "gem.Spark" };
        } else if (badCase == 1) {
            bad.state.starterGrantedIds = { "NotValidSyntax" };
        } else {
            bad.state.starterGrantedIds.clear();
            for (std::uint32_t i = 0; i <= kMaxStarterGrantedIds; ++i) {
                bad.state.starterGrantedIds.push_back("gem.Item_" + std::to_string(i));
            }
        }
        FakeOutput output;
        POE_CHECK(!WriteSnapshot(bad, kGen1Pack, [&](const RawSaveRecord& record) {
            return WriteSaveRecord(output, record);
        }));
        POE_CHECK(std::ranges::find(output.attempted, kRecordStarter) == output.attempted.end());
        POE_CHECK(std::ranges::find(output.attempted, kRecordGeneration) == output.attempted.end());
    }
}

POE_TEST("Every generation-one content ID passes the STRT grammar so a ready gem can always be recorded")
{
    for (const auto& key : SkyrimPoE::Core::GemForms::kContentKeys) {
        POE_CHECK(SkyrimPoE::Core::SaveRecord::IsValidStarterContentId(key.contentId));
    }
    static_assert(SkyrimPoE::Core::SaveRecord::kMaxStarterGrantedIds ==
                  SkyrimPoE::Core::GemForms::kMaxStarterGrantedRecordIds);
}

POE_TEST("CORE v4 round trips input assignments, reads CORE v3 as unassigned, and enforces generation boundaries")
{
    // 1. CORE v4 쓰기·읽기 왕복 (한 칸이 여러 입력에 배정된 경우도 허용)
    auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    save.state.inputAssignments = { 0, 1, 2, 3, 4, 4, 5 };
    const auto v4Batch = EncodeToMemory(save, kGen1Pack);
    POE_CHECK(v4Batch.complete);
    POE_CHECK(DecideSave(v4Batch, false, kGen1Pack).disposition == SaveDisposition::Normal);
    const auto& v4Core = FindRecord(const_cast<SaveRecordBatch&>(v4Batch), kRecordCore);
    POE_CHECK(v4Core.version == kCoreVersion);

    SkyrimPoE::Runtime::PersistentState restoredV4;
    POE_CHECK(ReadCoreRecord(v4Core, restoredV4));
    POE_CHECK(restoredV4.inputAssignments == save.state.inputAssignments);

    auto reencoded = save;
    reencoded.state.inputAssignments = restoredV4.inputAssignments;
    const auto v4Again = EncodeToMemory(reencoded, kGen1Pack);
    POE_CHECK(v4Again.complete && v4Again.records == v4Batch.records);

    // 2. CORE v3 읽기(입력 배정 7바이트 없음 -> 모두 255로 시작) 및 재저장 시 v4 승격
    auto v3Batch = v4Batch;
    auto& v3Core = FindRecord(v3Batch, kRecordCore);
    POE_CHECK(v3Core.bytes.size() > kSkillInputCount);
    v3Core.version = kCoreV3Version;
    v3Core.bytes.resize(v3Core.bytes.size() - kSkillInputCount);
    POE_CHECK(DecideSave(v3Batch, false, kGen1Pack).disposition == SaveDisposition::Normal);

    SkyrimPoE::Runtime::PersistentState restoredV3;
    restoredV3.inputAssignments.fill(0);
    POE_CHECK(ReadCoreRecord(v3Core, restoredV3));
    POE_CHECK(restoredV3.inputAssignments == MakeEmptyInputAssignments());
    POE_CHECK(restoredV3.exileLevel == 27 && restoredV3.slots[1].gem.gemId == "gem.IceNova");

    // 3. 세대 0 판정은 CORE v3·v4 모두 거부 (GENR poe1/0, 무스탬프, CleanupFromLegacy 모두)
    const auto gen0Valid = EncodeToMemory(MakeSnapshot(27, 0), kPack);
    auto gen0Unstamped = gen0Valid;
    POE_CHECK(std::erase_if(gen0Unstamped.records, [](const auto& r) { return r.type == kRecordGeneration; }) == 1);
    for (const auto badVersion : { kCoreV3Version, kCoreVersion, kCoreVersion + 1 }) {
        for (const auto& base : { gen0Valid, gen0Unstamped }) {
            auto poisoned = base;
            FindRecord(poisoned, kRecordCore).version = badVersion;
            POE_CHECK(DecideSave(poisoned, false, kPack).disposition == SaveDisposition::Preserve);
            POE_CHECK(DecideSave(poisoned, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        }
    }

    // 4. GENR 없는 CORE v4는 v3와 같이 보존
    auto noGenrV4 = v4Batch;
    POE_CHECK(std::erase_if(noGenrV4.records, [](const auto& r) { return r.type == kRecordGeneration; }) == 1);
    POE_CHECK(DecideSave(noGenrV4, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    POE_CHECK(DecideSave(noGenrV4, false, kPack).disposition == SaveDisposition::Preserve);

    // 5. CORE v4 형식 손상(칸 번호가 0..8·255 아님, 배열 길이 다름) 보존
    for (std::size_t idx = 0; idx < kSkillInputCount; ++idx) {
        for (const std::uint8_t badByte : { std::uint8_t{ 9 }, std::uint8_t{ 100 }, std::uint8_t{ 254 } }) {
            auto badSlot = v4Batch;
            auto& core = FindRecord(badSlot, kRecordCore);
            core.bytes[core.bytes.size() - kSkillInputCount + idx] = badByte;
            SkyrimPoE::Runtime::PersistentState out;
            POE_CHECK(!ReadCoreRecord(core, out));
            POE_CHECK(DecideSave(badSlot, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        }
    }
    for (std::size_t trim = 1; trim <= kSkillInputCount; ++trim) {
        auto shortV4 = v4Batch;
        auto& core = FindRecord(shortV4, kRecordCore);
        core.bytes.resize(core.bytes.size() - trim);
        SkyrimPoE::Runtime::PersistentState out;
        POE_CHECK(!ReadCoreRecord(core, out));
        POE_CHECK(DecideSave(shortV4, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }
    {
        auto longV4 = v4Batch;
        auto& core = FindRecord(longV4, kRecordCore);
        core.bytes.push_back(kUnassignedSkillSlot);
        SkyrimPoE::Runtime::PersistentState out;
        POE_CHECK(!ReadCoreRecord(core, out));
        POE_CHECK(DecideSave(longV4, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }

    // 6. 잘못된 inputAssignments 바이트가 있으면 WriteSnapshot이 CORE 쓰기에 실패하고 GENR을 쓰지 않는다.
    {
        auto invalidWrite = save;
        invalidWrite.state.inputAssignments[2] = 9;
        FakeOutput out;
        POE_CHECK(!WriteSnapshot(invalidWrite, kGen1Pack, [&](const RawSaveRecord& record) {
            return WriteSaveRecord(out, record);
        }));
        POE_CHECK(std::ranges::find(out.attempted, kRecordCore) == out.attempted.end());
        POE_CHECK(std::ranges::find(out.attempted, kRecordGeneration) == out.attempted.end());
    }
}

POE_TEST("CORE v4 input assignment sanitization clears meaningless entries after normal decision and ClearInputAssignmentsForSlot unassigns")
{
    DataPack pack1;
    std::string error;
    POE_CHECK(pack1.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "core.json", &error));

    // 입력별 실행 종류 매핑 확인 (팩 유무 모두 동일)
    for (const DataPack* packPtr : { static_cast<const DataPack*>(&pack1), static_cast<const DataPack*>(nullptr) }) {
        POE_CHECK(CanAssignGemToInput(SkillInputSlot::NormalAttack, "gem.Boneshatter", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::NormalAttack, "gem.Earthquake", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::NormalAttack, "gem.Spark", packPtr));

        POE_CHECK(CanAssignGemToInput(SkillInputSlot::PowerAttack, "gem.Earthquake", packPtr));
        POE_CHECK(CanAssignGemToInput(SkillInputSlot::PowerAttack, "gem.RollingSlam", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::PowerAttack, "gem.Boneshatter", packPtr));

        POE_CHECK(CanAssignGemToInput(SkillInputSlot::PowerAttackHold, "gem.Cyclone", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::PowerAttackHold, "gem.Earthquake", packPtr));

        POE_CHECK(CanAssignGemToInput(SkillInputSlot::BowRelease, "gem.LightningArrow", packPtr));
        POE_CHECK(CanAssignGemToInput(SkillInputSlot::BowRelease, "gem.IceShot", packPtr));
        POE_CHECK(CanAssignGemToInput(SkillInputSlot::BowRelease, "gem.PoisonBurstArrow", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::BowRelease, "gem.MoltenBlast", packPtr));

        POE_CHECK(CanAssignGemToInput(SkillInputSlot::ComboLeft, "gem.LightningArrow", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::ComboRight, "gem.MoltenBlast", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::ComboLeft, "gem.Spark", packPtr));

        POE_CHECK(CanAssignGemToInput(SkillInputSlot::ShoutKey, "gem.IronWard", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::ShoutKey, "gem.Archmage", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::ShoutKey, "gem.ArcticArmour", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::ShoutKey, "gem.TimeOfNeed", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::ShoutKey, "gem.HeraldOfIce", packPtr));
        POE_CHECK(!CanAssignGemToInput(SkillInputSlot::ShoutKey, "gem.Unknown", packPtr));
    }

    // 형식은 맞지만 뜻이 없는 배정(빈 칸, 실행 종류 불일치)은 DecideSave에서 Normal로 통과하고 적용 단계에서 풀린다.
    auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    save.state.slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 100, .gemId = "gem.Boneshatter", .socketCount = 2 } };
    save.state.slots[1] = { .slotIndex = 1, .occupied = true, .gem = { .instanceId = 101, .gemId = "gem.Spark", .socketCount = 2 } };
    save.state.slots[2] = { .slotIndex = 2, .occupied = true, .gem = { .instanceId = 102, .gemId = "gem.Cyclone", .socketCount = 2 } };
    save.state.slots[3] = { .slotIndex = 3, .occupied = false };  // 빈 칸
    save.state.slots[4] = { .slotIndex = 4, .occupied = true, .gem = { .instanceId = 104, .gemId = "gem.LightningArrow", .socketCount = 2 } };
    save.state.slots[5] = { .slotIndex = 5, .occupied = true, .gem = { .instanceId = 105, .gemId = "gem.Archmage", .socketCount = 2 } };
    save.state.slots[6] = { .slotIndex = 6, .occupied = true, .gem = { .instanceId = 106, .gemId = "gem.IronWard", .socketCount = 2 } };

    // NormalAttack=0(유효 S4), PowerAttack=1(불일치 S1), PowerAttackHold=2(유효 S12),
    // BowRelease=3(빈 칸), ComboLeft=4(유효 S7, 같은 칸 중복 배정), ComboRight=4(유효 S7), ShoutKey=5(사용 입력 없는 S8)
    save.state.inputAssignments = { 0, 1, 2, 3, 4, 4, 5 };
    const auto batch = EncodeToMemory(save, kGen1Pack);
    POE_CHECK(batch.complete);
    POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Normal);

    SkyrimPoE::Runtime::PersistentState loaded;
    POE_CHECK(ReadCoreRecord(FindRecord(const_cast<SaveRecordBatch&>(batch), kRecordCore), loaded));
    POE_CHECK(loaded.inputAssignments == save.state.inputAssignments);

    const auto cleared = SanitizeInputAssignments(loaded, &pack1);
    POE_CHECK(cleared.size() == 4);
    POE_CHECK(cleared[0].input == SkillInputSlot::PowerAttack && cleared[0].previousSlot == 1 && cleared[0].gemId == "gem.Spark");
    POE_CHECK(cleared[1].input == SkillInputSlot::BowRelease && cleared[1].previousSlot == 3 && cleared[1].gemId.empty());
    // 한 칸은 조합 하나에만 둔다(결정 595).
    POE_CHECK(cleared[2].input == SkillInputSlot::ComboLeft && cleared[2].previousSlot == 4);
    POE_CHECK(cleared[3].input == SkillInputSlot::ShoutKey && cleared[3].previousSlot == 5 && cleared[3].gemId == "gem.Archmage");
    POE_CHECK(loaded.inputAssignments == (InputAssignments{ 0, 255, 2, 255, 255, 4, 255 }));

    // ShoutKey에 사용 입력이 있는 IronWard를 배정하면 유지된다.
    loaded.inputAssignments[static_cast<std::size_t>(SkillInputSlot::ShoutKey)] = 6;
    POE_CHECK(SanitizeInputAssignments(loaded, &pack1).empty());
    POE_CHECK(loaded.inputAssignments[static_cast<std::size_t>(SkillInputSlot::ShoutKey)] == 6);

    // ClearInputAssignmentsForSlot: 한 칸이 여러 입력에 배정돼 있어도 모두 풀고 다른 칸은 건드리지 않는다.
    loaded.inputAssignments[static_cast<std::size_t>(SkillInputSlot::BowRelease)] = 4;
    POE_CHECK(ClearInputAssignmentsForSlot(loaded, 4) == 2);
    POE_CHECK(loaded.inputAssignments == (InputAssignments{ 0, 255, 2, 255, 255, 255, 6 }));
    POE_CHECK(ClearInputAssignmentsForSlot(loaded, 4) == 0);
    POE_CHECK(ClearInputAssignmentsForSlot(loaded, 9) == 0);
    POE_CHECK(ClearInputAssignmentsForSlot(loaded, kUnassignedSkillSlot) == 0);
    POE_CHECK(ClearInputAssignmentsForSlot(loaded, 0) == 1);
    POE_CHECK(loaded.inputAssignments == (InputAssignments{ 255, 255, 2, 255, 255, 255, 6 }));
}

POE_TEST("Generation-one gem tree validation round trips meta bundles and preserves every corruption case in CORE and GKEY")
{
    // 1. 메타 젬 한 묶음(메타 젬 아래 주문 + 보조) 왕복: CORE v4와 GKEY v3 모두 통과
    {
        auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
        GemInstance meta{ .instanceId = 200, .gemId = "gem.CastOnCriticalStrike", .level = 12, .quality = 5, .xp = 0, .socketCount = 2 };
        meta.socketedGems.push_back(GemInstance{
            .instanceId = 201, .gemId = "gem.Spark", .level = 10, .quality = 3, .xp = 0, .socketCount = 2
        });
        meta.socketedGems.push_back(GemInstance{
            .instanceId = 202, .gemId = "sup.Chain1", .level = 1, .quality = 0, .xp = 0, .socketCount = 0
        });
        save.state.slots[0] = { .slotIndex = 0, .occupied = true, .gem = meta, .linkedAttackSlot = -1 };
        save.tracked.clear();
        save.tracked.push_back({ { 0x14, 15 }, false, meta });

        const auto batch = EncodeToMemory(save, kGen1Pack);
        POE_CHECK(batch.complete);
        POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Normal);

        SkyrimPoE::Runtime::PersistentState restoredCore;
        std::vector<SkyrimPoE::Runtime::TrackedGemEntry> restoredGkey;
        POE_CHECK(ReadCoreRecord(FindRecord(const_cast<SaveRecordBatch&>(batch), kRecordCore), restoredCore));
        POE_CHECK(ReadGemKeysRecord(FindRecord(const_cast<SaveRecordBatch&>(batch), kRecordGemKeys), restoredGkey));
        POE_CHECK(restoredGkey.size() == 1);
        for (const auto* root : { &restoredCore.slots[0].gem, &restoredGkey[0].gem }) {
            POE_CHECK(root->gemId == "gem.CastOnCriticalStrike" && root->level == 12 && root->socketCount == 2);
            POE_CHECK(root->socketedGems.size() == 2);
            POE_CHECK(root->socketedGems[0].gemId == "gem.Spark" && root->socketedGems[0].level == 10 &&
                      root->socketedGems[0].socketedGems.empty());
            POE_CHECK(root->socketedGems[1].gemId == "sup.Chain1" && root->socketedGems[1].level == 1 &&
                      root->socketedGems[1].xp == 0 && root->socketedGems[1].socketedGems.empty());
        }
    }

    // 2. 세대 1 linkedAttackSlot != -1 (범위 안 0·8과 보정 전 범위 밖 9·-2 모두 보존)
    for (const std::int8_t badLinked : { std::int8_t{ 0 }, std::int8_t{ 8 }, std::int8_t{ 9 }, std::int8_t{ -2 } }) {
        auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
        save.state.slots[0].linkedAttackSlot = badLinked;
        auto batch = EncodeToMemory(save, kGen1Pack);
        POE_CHECK(batch.complete);
        SkyrimPoE::Runtime::PersistentState restored;
        POE_CHECK(!ReadCoreRecord(FindRecord(batch, kRecordCore), restored));
        POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Preserve);

        // CORE v3에서도 동일하게 거부
        auto v3Batch = batch;
        auto& v3Core = FindRecord(v3Batch, kRecordCore);
        v3Core.version = kCoreV3Version;
        v3Core.bytes.resize(v3Core.bytes.size() - kSkillInputCount);
        POE_CHECK(!ReadCoreRecord(v3Core, restored));
        POE_CHECK(DecideSave(v3Batch, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }

    // 3. 세대 1 젬 트리 손상 각 경우: CORE와 GKEY 양쪽에서 모두 Preserve + 직접 읽기 거절
    const auto checkCorruptTree = [&](const GemInstance& badGem) {
        // CORE 칸에 넣은 경우
        {
            auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
            save.state.slots[0] = { .slotIndex = 0, .occupied = true, .gem = badGem, .linkedAttackSlot = -1 };
            auto batch = EncodeToMemory(save, kGen1Pack);
            POE_CHECK(batch.complete);
            SkyrimPoE::Runtime::PersistentState restored;
            POE_CHECK(!ReadCoreRecord(FindRecord(batch, kRecordCore), restored));
            POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        }
        // GKEY 추적 항목에 넣은 경우
        {
            auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
            save.tracked.clear();
            save.tracked.push_back({ { 0x14, 21 }, false, badGem });
            auto batch = EncodeToMemory(save, kGen1Pack);
            POE_CHECK(batch.complete);
            std::vector<SkyrimPoE::Runtime::TrackedGemEntry> restored;
            POE_CHECK(!ReadGemKeysRecord(FindRecord(batch, kRecordGemKeys), restored));
            POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        }
    };

    // (a) 메타 젬 안의 메타 젬
    {
        GemInstance g{ .instanceId = 1, .gemId = "gem.CastOnCriticalStrike", .level = 1, .socketCount = 2 };
        g.socketedGems.push_back({ .instanceId = 2, .gemId = "gem.CastOnElementalAilment", .level = 1, .socketCount = 2 });
        checkCorruptTree(g);
    }
    // (b) 메타 젬 안의 주문이 아닌 액티브(공격·전령)
    {
        GemInstance g{ .instanceId = 1, .gemId = "gem.CastOnCriticalStrike", .level = 1, .socketCount = 2 };
        g.socketedGems.push_back({ .instanceId = 2, .gemId = "gem.Boneshatter", .level = 1, .socketCount = 2 });
        checkCorruptTree(g);
    }
    // (c) 메타 젬에 담긴 주문이 자식을 가짐
    {
        GemInstance g{ .instanceId = 1, .gemId = "gem.CastOnCriticalStrike", .level = 1, .socketCount = 2 };
        GemInstance spell{ .instanceId = 2, .gemId = "gem.Spark", .level = 1, .socketCount = 2 };
        spell.socketedGems.push_back({ .instanceId = 3, .gemId = "sup.Chain1", .level = 1, .xp = 0, .socketCount = 0 });
        g.socketedGems.push_back(std::move(spell));
        checkCorruptTree(g);
    }
    // (d) 일반 스킬 젬의 자식이 보조(S11)가 아님
    {
        GemInstance g{ .instanceId = 1, .gemId = "gem.Spark", .level = 1, .socketCount = 2 };
        g.socketedGems.push_back({ .instanceId = 2, .gemId = "gem.Fireball", .level = 1, .socketCount = 2 });
        checkCorruptTree(g);
    }
    // (e) 보조의 자식 (루트와 스킬 자식 양쪽)
    {
        GemInstance supRoot{ .instanceId = 1, .gemId = "sup.Chain1", .level = 1, .xp = 0, .socketCount = 2 };
        supRoot.socketedGems.push_back({ .instanceId = 2, .gemId = "sup.Fork", .level = 1, .xp = 0, .socketCount = 0 });
        checkCorruptTree(supRoot);

        GemInstance parent{ .instanceId = 10, .gemId = "gem.Spark", .level = 1, .socketCount = 2 };
        parent.socketedGems.push_back(supRoot);
        checkCorruptTree(parent);
    }
    // (f) 자식 수 > 소켓 수
    {
        GemInstance g{ .instanceId = 1, .gemId = "gem.Spark", .level = 1, .socketCount = 1 };
        g.socketedGems.push_back({ .instanceId = 2, .gemId = "sup.Chain1", .level = 1, .xp = 0, .socketCount = 0 });
        g.socketedGems.push_back({ .instanceId = 3, .gemId = "sup.Fork", .level = 1, .xp = 0, .socketCount = 0 });
        checkCorruptTree(g);
    }
    // (g) 보조 레벨 != 1 (2, 0)
    for (const std::uint8_t badSupLv : { std::uint8_t{ 2 }, std::uint8_t{ 0 } }) {
        GemInstance g{ .instanceId = 1, .gemId = "gem.Spark", .level = 1, .socketCount = 2 };
        g.socketedGems.push_back({ .instanceId = 2, .gemId = "sup.Chain1", .level = badSupLv, .xp = 0, .socketCount = 0 });
        checkCorruptTree(g);
    }
    // (h) 보조 경험치 != 0
    {
        GemInstance g{ .instanceId = 1, .gemId = "gem.Spark", .level = 1, .socketCount = 2 };
        g.socketedGems.push_back({ .instanceId = 2, .gemId = "sup.Chain1", .level = 1, .xp = 1, .socketCount = 0 });
        checkCorruptTree(g);
    }
    // (i) 보정 전 원래 바이트: 레벨 0·21, 소켓 수 6
    checkCorruptTree(GemInstance{ .instanceId = 1, .gemId = "gem.Spark", .level = 0, .socketCount = 2 });
    checkCorruptTree(GemInstance{ .instanceId = 1, .gemId = "gem.Spark", .level = 21, .socketCount = 2 });
    checkCorruptTree(GemInstance{ .instanceId = 1, .gemId = "gem.Spark", .level = 1, .socketCount = 6 });
}

POE_TEST("Generation-one CORE and GKEY round trip duplicate native spell bindings in a meta gem")
{
    const std::string bindingId = "spell:MissingMagic.esp|000805";
    const GemInstance meta{
        .instanceId = 200, .gemId = "gem.CastOnCriticalStrike", .level = 12, .socketCount = 3,
        .socketedGems = {
            { .instanceId = 201, .gemId = bindingId, .quality = 7, .socketCount = 0 },
            { .instanceId = 202, .gemId = "sup.Chain1", .socketCount = 0 },
            { .instanceId = 203, .gemId = bindingId, .socketCount = 0 }
        }
    };
    auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    save.state.slots[0] = { .slotIndex = 0, .occupied = true, .gem = meta };
    save.tracked = { { { 0x14, 15 }, false, meta } };

    auto batch = EncodeToMemory(save, kGen1Pack);
    POE_CHECK(batch.complete);
    POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Normal);

    SkyrimPoE::Runtime::PersistentState restoredCore;
    std::vector<SkyrimPoE::Runtime::TrackedGemEntry> restoredGkey;
    POE_CHECK(ReadCoreRecord(FindRecord(batch, kRecordCore), restoredCore));
    POE_CHECK(ReadGemKeysRecord(FindRecord(batch, kRecordGemKeys), restoredGkey));
    POE_CHECK(restoredGkey.size() == 1);
    for (const auto* root : { &restoredCore.slots[0].gem, &restoredGkey[0].gem }) {
        POE_CHECK(root->gemId == meta.gemId && root->level == meta.level && root->socketCount == meta.socketCount);
        POE_CHECK(root->socketedGems.size() == meta.socketedGems.size());
        for (std::size_t i = 0; i < meta.socketedGems.size(); ++i) {
            const auto& child = root->socketedGems[i];
            const auto& expected = meta.socketedGems[i];
            POE_CHECK(child.gemId == expected.gemId && child.level == expected.level);
            POE_CHECK(child.instanceId == expected.instanceId && child.quality == expected.quality);
            POE_CHECK(child.socketCount == 0 && child.xp == 0 && child.socketedGems.empty());
        }
    }
}

POE_TEST("Generation-one saves preserve malformed or misplaced native spell bindings")
{
    const GemInstance nativeSpell{ .instanceId = 210, .gemId = "spell:Skyrim.esm|01C789", .socketCount = 0 };
    const GemInstance meta{
        .instanceId = 200, .gemId = "gem.CastOnElementalAilment", .socketCount = 2,
        .socketedGems = { nativeSpell }
    };
    const auto checkCorruptTree = [&](const GemInstance& gem, std::uint32_t recordType, bool shouldWrite) {
        auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
        if (recordType == kRecordCore) {
            save.state.slots[0] = { .slotIndex = 0, .occupied = true, .gem = gem };
        } else {
            save.tracked = { { { 0x14, 21 }, false, gem } };
        }
        auto batch = EncodeToMemory(save, kGen1Pack);
        POE_CHECK(batch.complete == shouldWrite);
        if (!shouldWrite) {
            POE_CHECK(std::ranges::find(batch.records, recordType, &RawSaveRecord::type) == batch.records.end());
        } else if (recordType == kRecordCore) {
            SkyrimPoE::Runtime::PersistentState restored;
            POE_CHECK(!ReadCoreRecord(FindRecord(batch, recordType), restored));
        } else {
            std::vector<SkyrimPoE::Runtime::TrackedGemEntry> restored;
            POE_CHECK(!ReadGemKeysRecord(FindRecord(batch, recordType), restored));
        }
        POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    };

    auto badLevel = meta;
    badLevel.socketedGems[0].level = 2;
    auto badXp = meta;
    badXp.socketedGems[0].xp = 1;
    auto badSockets = meta;
    badSockets.socketedGems[0].socketCount = 1;
    auto badChildCount = meta;
    badChildCount.socketedGems[0].socketedGems.push_back(
        { .instanceId = 211, .gemId = "sup.Chain1", .socketCount = 0 });

    auto nestedNative = meta;
    nestedNative.socketedGems[0].socketedGems.push_back(
        { .instanceId = 211, .gemId = "spell:Skyrim.esm|012FCC", .socketCount = 0 });
    const GemInstance underSpell{
        .instanceId = 200, .gemId = "gem.Spark", .socketCount = 1, .socketedGems = { nativeSpell }
    };
    const GemInstance underSupport{
        .instanceId = 200, .gemId = "sup.Chain1", .socketCount = 1, .socketedGems = { nativeSpell }
    };
    auto malformed = meta;
    malformed.socketedGems[0].gemId = "spell:Skyrim.esm|XYZ";

    for (const auto recordType : { kRecordCore, kRecordGemKeys }) {
        // 기록기도 판독기와 같은 정상 바이트 규칙으로 거절한다(저장 때 바로 실패).
        for (const auto* gem : { &badLevel, &badXp, &badSockets, &badChildCount }) {
            checkCorruptTree(*gem, recordType, false);
        }
        checkCorruptTree(nestedNative, recordType, false);
        checkCorruptTree(underSpell, recordType, false);
        checkCorruptTree(underSupport, recordType, false);
        checkCorruptTree(malformed, recordType, false);
    }

    auto underNativeRoot = nativeSpell;
    underNativeRoot.instanceId = 200;
    underNativeRoot.socketCount = 1;
    underNativeRoot.socketedGems.push_back(nativeSpell);
    checkCorruptTree(underNativeRoot, kRecordCore, false);
    checkCorruptTree(nativeSpell, kRecordGemKeys, false);

    // 판독기: 정상으로 쓴 레코드에서 메타 자식 원본 주문의 레벨·경험치·소켓 바이트만 바꾸면 손상으로 본다.
    // 바이트 배치: 키 문자열 바로 뒤에 레벨(u8), 품질(u8), 경험치(u64), 소켓 수(u8), 자식 수(u32).
    const auto patchNativeChild = [&](std::uint32_t recordType, std::size_t offsetAfterKey, std::uint8_t value) {
        auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
        if (recordType == kRecordCore) {
            save.state.slots[0] = { .slotIndex = 0, .occupied = true, .gem = meta };
        } else {
            save.tracked = { { { 0x14, 21 }, false, meta } };
        }
        auto batch = EncodeToMemory(save, kGen1Pack);
        POE_CHECK(batch.complete);
        POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Normal);
        auto& bytes = FindRecord(batch, recordType).bytes;
        const std::string_view key = nativeSpell.gemId;
        const auto found = std::search(bytes.begin(), bytes.end(), key.begin(), key.end());
        POE_CHECK(found != bytes.end());
        if (found == bytes.end()) {
            return;
        }
        const auto at = static_cast<std::size_t>(found - bytes.begin()) + key.size() + offsetAfterKey;
        POE_CHECK(at < bytes.size());
        if (at >= bytes.size()) {
            return;
        }
        bytes[at] = value;
        if (recordType == kRecordCore) {
            SkyrimPoE::Runtime::PersistentState restored;
            POE_CHECK(!ReadCoreRecord(FindRecord(batch, recordType), restored));
        } else {
            std::vector<SkyrimPoE::Runtime::TrackedGemEntry> restored;
            POE_CHECK(!ReadGemKeysRecord(FindRecord(batch, recordType), restored));
        }
        POE_CHECK(DecideSave(batch, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    };
    for (const auto recordType : { kRecordCore, kRecordGemKeys }) {
        patchNativeChild(recordType, 0, 2);   // 레벨 2
        patchNativeChild(recordType, 2, 1);   // 경험치 1(첫 바이트)
        patchNativeChild(recordType, 10, 1);  // 소켓 1
    }
}

POE_TEST("Unknown ITEM and GEAR record versions are preserved in either generation")
{
    for (const auto* pack : { &kPack, &kGen1Pack }) {
        const auto valid = EncodeToMemory(MakeSnapshot(27, pack->contentGeneration), *pack);
        POE_CHECK(valid.complete && DecideSave(valid, false, *pack).disposition == SaveDisposition::Normal);
        for (const auto type : { kRecordItems, kRecordGear }) {
            for (const auto version : { 0u, 5u, std::numeric_limits<std::uint32_t>::max() }) {
                auto unknown = valid;
                FindRecord(unknown, type).version = version;
                POE_CHECK(DecideSave(unknown, false, *pack).disposition == SaveDisposition::Preserve);
            }
        }
    }
}

POE_TEST("Generation-one ITEM, GEAR and GKEY versions preserve generation-zero saves")
{
    auto valid = EncodeToMemory(MakeSnapshot(27));
    POE_CHECK(valid.complete && DecideSave(valid, false, kPack).disposition == SaveDisposition::Normal);
    POE_CHECK(DecideSave(valid, false, kGen1Pack).disposition == SaveDisposition::CleanupFromLegacy);
    POE_CHECK(FindRecord(valid, kRecordItems).version == kItemsVersion);
    POE_CHECK(FindRecord(valid, kRecordGear).version == kGearVersion);
    for (const auto& [type, version] : { std::pair{ kRecordItems, kItemsV3Version },
             std::pair{ kRecordItems, kItemsV4Version }, std::pair{ kRecordGear, kGearV3Version },
             std::pair{ kRecordGear, kGearV4Version }, std::pair{ kRecordGemKeys, kGemKeysVersion },
             std::pair{ kRecordGemKeys, kGemKeysV3Version } }) {
        auto incompatible = valid;
        FindRecord(incompatible, type).version = version;
        POE_CHECK(DecideSave(incompatible, false, kPack).disposition == SaveDisposition::Preserve);
        POE_CHECK(DecideSave(incompatible, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }
}

POE_TEST("Generation-one saves validate ITEM and GEAR v4 payloads before loading")
{
    auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    Gen1ItemRecord jewel;
    jewel.baseId = "base.Ruby";
    jewel.itemClass = Gen1ItemClass::Jewel;
    jewel.rarity = Gen1Rarity::Rare;
    jewel.rareName = "붉은 불꽃";
    save.gen1Equipment.gear.jewels.push_back({ 23, jewel });
    auto& item = save.gen1Equipment.items.items.front();
    item.item.rarity = Gen1Rarity::Rare;
    item.item.rareName = "고통의 가호";
    item.appliedName = "고통의 가호 허리띠";
    auto valid = EncodeToMemory(save, kGen1Pack);
    POE_CHECK(valid.complete && DecideSave(valid, false, kGen1Pack).disposition == SaveDisposition::Normal);
    POE_CHECK(FindRecord(valid, kRecordItems).version == kItemsV4Version);
    POE_CHECK(FindRecord(valid, kRecordGear).version == kGearV4Version);
    Gen1EquipmentState restored;
    POE_CHECK(ReadGen1EquipmentRecords(valid, save.state.tree.generation, restored));
    POE_CHECK(restored == save.gen1Equipment);
    save.gen1Equipment = restored;
    POE_CHECK(EncodeToMemory(save, kGen1Pack).records == valid.records);

    for (const auto type : { kRecordItems, kRecordGear }) {
        auto damaged = valid;
        FindRecord(damaged, type).bytes.pop_back();
        POE_CHECK(DecideSave(damaged, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        POE_CHECK(!ReadGen1EquipmentRecords(damaged, save.state.tree.generation, restored));
        POE_CHECK(restored == save.gen1Equipment);

        damaged = valid;
        FindRecord(damaged, type).bytes.push_back(0);
        POE_CHECK(DecideSave(damaged, false, kGen1Pack).disposition == SaveDisposition::Preserve);

        damaged = valid;
        auto& bytes = FindRecord(damaged, type).bytes;
        if (type == kRecordItems) {
            bytes.at(0) = 1;
        } else {
            bytes.at(bytes.size() - jewel.rareName.size() - sizeof(std::uint32_t) - 1) = 1; // Jewel charm slots.
        }
        POE_CHECK(DecideSave(damaged, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }

    auto tooManyItems = valid;
    auto& itemBytes = FindRecord(tooManyItems, kRecordItems).bytes;
    itemBytes.at(1) = 1;
    itemBytes.at(2) = 0x20; // u32 8193
    POE_CHECK(DecideSave(tooManyItems, false, kGen1Pack).disposition == SaveDisposition::Preserve);

    auto tooManyJewels = valid;
    auto& gearBytes = FindRecord(tooManyJewels, kRecordGear).bytes;
    gearBytes.at(25) = static_cast<std::uint8_t>(kMaxSocketedJewels + 1); // Two keys, zero charms, u32 tree generation.
    POE_CHECK(DecideSave(tooManyJewels, false, kGen1Pack).disposition == SaveDisposition::Preserve);

    // 손상된 v4 이름(잘못된 UTF-8·제어문자)은 ITEM과 GEAR 모두 DecideSave 단계에서 보존한다.
    for (const auto bad : { std::uint8_t{ 0x1F }, std::uint8_t{ 0xFF } }) {
        auto badApplied = valid;
        auto& itemBuf = FindRecord(badApplied, kRecordItems).bytes;
        itemBuf.at(itemBuf.size() - item.appliedName.size()) = bad;
        POE_CHECK(DecideSave(badApplied, false, kGen1Pack).disposition == SaveDisposition::Preserve);

        auto badRare = valid;
        auto& rareBuf = FindRecord(badRare, kRecordItems).bytes;
        rareBuf.at(rareBuf.size() - item.appliedName.size() - sizeof(std::uint32_t) - item.item.rareName.size()) = bad;
        POE_CHECK(DecideSave(badRare, false, kGen1Pack).disposition == SaveDisposition::Preserve);

        auto badJewelRare = valid;
        auto& jewelBuf = FindRecord(badJewelRare, kRecordGear).bytes;
        jewelBuf.at(jewelBuf.size() - jewel.rareName.size()) = bad;
        POE_CHECK(DecideSave(badJewelRare, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }
}

POE_TEST("Generation-one ITEM and GEAR v3 decode empty names and rewrite as v4")
{
    auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    save.gen1Equipment.items.items.front().item.rarity = Gen1Rarity::Rare;
    Gen1ItemRecord jewel;
    jewel.baseId = "base.Ruby";
    jewel.itemClass = Gen1ItemClass::Jewel;
    jewel.rarity = Gen1Rarity::Rare;
    save.gen1Equipment.gear.jewels.push_back({ 23, jewel });
    const auto current = EncodeToMemory(save, kGen1Pack);
    POE_CHECK(current.complete);
    auto legacy = current;
    auto& items = FindRecord(legacy, kRecordItems);
    auto& gear = FindRecord(legacy, kRecordGear);
    items.version = kItemsV3Version;
    gear.version = kGearV3Version;
    // Each old body has exactly one entry and ends before the new string lengths.
    items.bytes.resize(items.bytes.size() - 2 * sizeof(std::uint32_t));
    gear.bytes.resize(gear.bytes.size() - sizeof(std::uint32_t));
    POE_CHECK(DecideSave(legacy, false, kGen1Pack).disposition == SaveDisposition::Normal);
    POE_CHECK(ReadGen1EquipmentRecords(legacy, save.state.tree.generation, save.gen1Equipment));
    POE_CHECK(save.gen1Equipment.items.items.front().item.rareName.empty());
    POE_CHECK(save.gen1Equipment.items.items.front().appliedName.empty());
    POE_CHECK(save.gen1Equipment.gear.jewels.front().item.rareName.empty());
    POE_CHECK(EncodeToMemory(save, kGen1Pack).records == current.records);
}

POE_TEST("Generation-one saves accept empty ITEM and GEAR v2 records and preserve filled records")
{
    auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    auto gen1 = EncodeToMemory(save, kGen1Pack);
    POE_CHECK(gen1.complete);

    auto emptyLegacy = MakeSnapshot(27);
    emptyLegacy.trackedItems.clear();
    emptyLegacy.state.virtualRing2BaseFormId = 0;
    auto legacy = EncodeToMemory(emptyLegacy);
    POE_CHECK(legacy.complete);
    for (auto type : { kRecordItems, kRecordGear }) {
        FindRecord(gen1, type) = FindRecord(legacy, type);
    }
    POE_CHECK(DecideSave(gen1, false, kGen1Pack).disposition == SaveDisposition::Normal);
    auto restored = save.gen1Equipment;
    POE_CHECK(ReadGen1EquipmentRecords(gen1, save.state.tree.generation, restored));
    Gen1EquipmentState empty;
    empty.gear.treeGeneration = save.state.tree.generation;
    POE_CHECK(restored == empty);

    const auto reject = [&](const Snapshot& filled, std::uint32_t type) {
        auto filledLegacy = EncodeToMemory(filled);
        POE_CHECK(filledLegacy.complete);
        auto mixed = gen1;
        FindRecord(mixed, type) = FindRecord(filledLegacy, type);
        POE_CHECK(DecideSave(mixed, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        POE_CHECK(!ReadGen1EquipmentRecords(mixed, save.state.tree.generation, restored));
        POE_CHECK(restored == empty);
    };
    auto filled = MakeSnapshot(27);
    reject(filled, kRecordItems);
    reject(filled, kRecordGear);
    filled = emptyLegacy;
    filled.state.virtualBeltBaseFormId = 0x1234;
    reject(filled, kRecordGear);
    filled = emptyLegacy;
    filled.state.charmSlots[1].occupied = true;
    reject(filled, kRecordGear);
    filled = emptyLegacy;
    filled.state.socketedJewels.emplace(1, PoEItemRecord{});
    reject(filled, kRecordGear);

    for (auto type : { kRecordItems, kRecordGear }) {
        auto damaged = gen1;
        FindRecord(damaged, type).bytes.push_back(0);
        POE_CHECK(DecideSave(damaged, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        damaged = gen1;
        FindRecord(damaged, type).bytes.pop_back();
        POE_CHECK(DecideSave(damaged, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        damaged = gen1;
        FindRecord(damaged, type).version = 1;
        POE_CHECK(DecideSave(damaged, false, kGen1Pack).disposition == SaveDisposition::Preserve);
        damaged = gen1;
        const auto duplicate = FindRecord(damaged, type);
        damaged.records.push_back(duplicate);
        POE_CHECK(DecideSave(damaged, false, kGen1Pack).disposition == SaveDisposition::Preserve);
    }
}

POE_TEST("A generation-one GEAR v4 record with jewels must match the active tree generation")
{
    auto save = MakeSnapshot(27, kGen1Pack.contentGeneration);
    constexpr std::uint32_t activeTree = 8;
    save.state.tree.generation = activeTree;
    auto batch = EncodeToMemory(save, kGen1Pack);
    POE_CHECK(batch.complete && DecideSave(batch, false, kGen1Pack, activeTree).disposition == SaveDisposition::Normal);
    auto& record = FindRecord(batch, kRecordGear);
    POE_CHECK(record.version == kGearV4Version);
    Gen1GearRecord savedGear;
    POE_CHECK(ReadGen1GearRecord(record.bytes, savedGear));
    POE_CHECK(savedGear.jewels.empty() && savedGear.treeGeneration == activeTree);
    Gen1GearRecord gear;
    gear.treeGeneration = activeTree;
    Gen1ItemRecord jewel;
    jewel.baseId = "base.Ruby";
    jewel.itemClass = Gen1ItemClass::Jewel;
    gear.jewels.push_back({ 1, jewel });
    POE_CHECK(WriteGen1GearRecord(gear, record.bytes));
    POE_CHECK(DecideSave(batch, false, kGen1Pack, activeTree).disposition == SaveDisposition::Normal);

    --gear.treeGeneration;
    POE_CHECK(WriteGen1GearRecord(gear, record.bytes));
    POE_CHECK(DecideSave(batch, false, kGen1Pack, activeTree).disposition == SaveDisposition::Preserve);

    gear.jewels.clear();
    POE_CHECK(WriteGen1GearRecord(gear, record.bytes));
    POE_CHECK(DecideSave(batch, false, kGen1Pack, activeTree).disposition == SaveDisposition::Normal);
}
