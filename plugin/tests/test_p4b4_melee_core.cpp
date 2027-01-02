#include "test_harness.h"

#include "core/AilmentSystem.h"
#include "core/DataPack.h"
#include "core/GemHelp.h"
#include "core/GemTransaction.h"
#include "core/HeraldCore.h"
#include "core/ComboKey.h"
#include "core/InputAssignment.h"
#include "core/MapSystem.h"
#include "core/NativeBinding.h"
#include "core/Config.h"
#include "core/SaveRecordFormat.h"
#include "core/StatEngine.h"
#include "core/WeaponClass.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>

using namespace SkyrimPoE::Core;
using namespace SkyrimPoE::Core::SaveRecord;

namespace
{
    using Json = nlohmann::json;
    using enum NativeAttackKind;
    using enum SkyrimWeaponKind;

    constexpr std::string_view kStrike = "attack:MeleeStrike";
    constexpr std::string_view kSlam = "attack:MeleeSlam";
    constexpr std::string_view kSpell = "spell:Skyrim.esm|01C789";
    const SaveGeneration kGen1{ "poe2", 1, "0.5", "1234567890abcdef", "0.1.0" };
    const SaveGeneration kGen0{ "poe1", 0, "3.30", "1234567890abcdef", "0.1.0" };
    const GemReadyCheck kReady = [](std::string_view) { return true; };

    const DataPack& Pack()
    {
        static const auto pack = [] {
            DataPack data;
            std::string error;
            if (!data.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json", &error)) {
                throw std::runtime_error(error);
            }
            return data;
        }();
        return pack;
    }

    const Json& Answers()
    {
        static const auto answers = [] {
            std::ifstream input(std::filesystem::path(POE_TEST_DATA_DIR) / "poe2/answers/p4b4.json", std::ios::binary);
            POE_CHECK(input.is_open());
            return Json::parse(input);
        }();
        return answers;
    }

    GemInstance Gem(std::string_view id, std::uint64_t instanceId = 1, std::uint8_t sockets = 0)
    {
        return { .instanceId = instanceId, .gemId = std::string(id), .socketCount = sockets };
    }

    void PutGem(std::array<SkillSlot, kSkillSlotCount>& slots, std::uint8_t index, GemInstance gem)
    {
        slots[index] = { .slotIndex = index, .occupied = true, .gem = std::move(gem) };
    }

    class Inventory final : public IGemInventoryAdapter
    {
    public:
        std::optional<GemInstance> nextTaken;
        std::vector<GemInstance> returned;
        std::optional<std::size_t> failOnReturn;

        std::optional<GemInstance> TakeGem(const InventoryItemKey&, std::string_view,
            std::uint8_t, std::uint64_t&) override
        {
            auto taken = std::move(nextTaken);
            nextTaken.reset();
            return taken;
        }

        std::optional<InventoryItemKey> ReturnGem(GemInstance gem) override
        {
            if (failOnReturn == returned.size()) {
                return std::nullopt;
            }
            returned.push_back(std::move(gem));
            return InventoryItemKey{ 0x14, static_cast<std::uint16_t>(returned.size()) };
        }
    };

    SaveRecordBatch WriteBatch(const Snapshot& snapshot, const SaveGeneration& generation)
    {
        SaveRecordBatch batch;
        batch.complete = WriteSnapshot(snapshot, generation, [&](RawSaveRecord&& record) {
            batch.records.push_back(std::move(record));
            return true;
        });
        return batch;
    }

    RawSaveRecord& FindRecord(SaveRecordBatch& batch, std::uint32_t type)
    {
        const auto it = std::ranges::find(batch.records, type, &RawSaveRecord::type);
        POE_CHECK(it != batch.records.end());
        return *it;
    }

    std::size_t KeyOffset(const RawSaveRecord& record, std::string_view id)
    {
        const auto it = std::search(record.bytes.begin(), record.bytes.end(), id.begin(), id.end());
        POE_CHECK(it != record.bytes.end());
        return static_cast<std::size_t>(it - record.bytes.begin());
    }

    void ReplaceStoredKey(RawSaveRecord& record, std::string_view oldId, std::string_view newId)
    {
        const auto offset = KeyOffset(record, oldId);
        const auto oldLength = static_cast<std::uint32_t>(oldId.size());
        const auto newLength = static_cast<std::uint32_t>(newId.size());
        POE_CHECK(offset >= sizeof(oldLength));
        std::uint32_t writtenLength = 0;
        std::memcpy(&writtenLength, record.bytes.data() + offset - sizeof(writtenLength), sizeof(writtenLength));
        POE_CHECK(writtenLength == oldLength);
        std::memcpy(record.bytes.data() + offset - sizeof(newLength), &newLength, sizeof(newLength));
        const auto start = record.bytes.begin() + static_cast<std::ptrdiff_t>(offset);
        const auto insertion = record.bytes.erase(start, start + oldLength);
        record.bytes.insert(insertion, newId.begin(), newId.end());
    }

    void CheckCorruptCore(SaveRecordBatch& batch, const SaveGeneration& generation)
    {
        SkyrimPoE::Runtime::PersistentState restored;
        POE_CHECK(!ReadCoreRecord(FindRecord(batch, kRecordCore), restored));
        POE_CHECK(DecideSave(batch, false, generation).disposition == SaveDisposition::Preserve);
    }
}

POE_TEST("P4b4 native attack keys, input rules and inferred PoE types")
{
    POE_CHECK(kNativeAttackPrefix == "attack:");
    POE_CHECK(ParseAttackBindingId(kStrike) == MeleeStrike);
    POE_CHECK(ParseAttackBindingId(kSlam) == MeleeSlam);
    POE_CHECK(FormatAttackBindingId(MeleeStrike) == kStrike);
    POE_CHECK(FormatAttackBindingId(MeleeSlam) == kSlam);
    POE_CHECK(IsNativeBindingId(kStrike) && IsNativeBindingId(kSlam) && IsNativeBindingId(kSpell));
    POE_CHECK(!IsNativeSpellId(kStrike) && !IsNativeAttackId(kSpell));
    for (const auto invalid : { "attack:", "attack:Crossbow", "attack:meleestrike", "Attack:MeleeSlam", "attack:MeleeSlam " }) {
        POE_CHECK(!ParseAttackBindingId(invalid) && !IsNativeBindingId(invalid));
    }
    for (std::size_t i = 0; i < kSkillInputCount; ++i) {
        const auto input = static_cast<SkillInputSlot>(i);
        // 포효 키 조합에 두면 다음 공격 한 번을 맡는다(결정 596).
        const bool combo = IsComboInput(input);
        POE_CHECK(CanAssignGemToInput(input, kStrike) == (combo || input == SkillInputSlot::NormalAttack));
        POE_CHECK(CanAssignGemToInput(input, kSlam) == (combo || input == SkillInputSlot::PowerAttack));
    }
    for (const auto& row : Answers().at("nativeAttackCompat")) {
        const auto& input = row.at("input");
        const auto key = input.at("bindingId").get<std::string>();
        const auto id = input.at("gemId").get<std::string>();
        const auto types = input.at("skillTypes").get<std::unordered_set<std::string>>();
        const bool expected = row.at("expected").at("compatible").get<bool>();
        POE_CHECK(InferNativeAttackSkillTypes(*ParseAttackBindingId(key)) == types);
        POE_CHECK(Pack().CanSupportApplyToTypes(id, types, nullptr, 1) == expected);

        Inventory inventory;
        SkyrimPoE::Runtime::PersistentState state;
        auto& slots = state.slots;
        POE_CHECK(GemTransaction::BindNativeAttack(slots, state.nextGemInstanceId, 0, key, 2, inventory, 1).ok);
        POE_CHECK(GemTransaction::EvaluateSupportForSlot(slots[0], id, Pack(), 1, true, kReady).ok == expected);
        inventory.nextTaken = Gem(id, 71);
        const auto socketed = GemTransaction::SocketSubGem(
            slots, state.nextGemInstanceId, 0, -1, {}, id, 2, Pack(), inventory, 1, kReady);
        POE_CHECK(socketed.ok == expected);
        POE_CHECK(inventory.nextTaken.has_value() != expected);
        POE_CHECK(slots[0].gem.socketedGems.size() == (expected ? 1u : 0u));

        slots[0].gem.socketedGems = { Gem(id, 71) };
        const auto augment = ComputeNativeAttackAugment(slots[0], Pack(), 1, kReady);
        POE_CHECK(augment.supportRows.size() == 1);
        POE_CHECK(augment.supportRows[0].applied == expected);
        POE_CHECK(augment.supportRows[0].reason.empty() == expected);
    }
}

POE_TEST("P4b4 native attack augment reads effective support values and multiplies applied supports only")
{
    SkillSlot slam{ .occupied = true, .gem = Gem(kSlam, 10, 5) };
    double physical = 1.0;
    double cost = 1.0;
    double speed = 1.0;
    for (const auto& row : Answers().at("meleeSupport")) {
        const auto id = row.at("input").at("gemId").get<std::string>();
        const auto& expected = row.at("expected");
        const auto tolerance = row.at("tolerance").get<double>();
        const auto* def = Pack().FindGem(id, 1);
        POE_CHECK(def != nullptr && def->GetLevel(1) != nullptr);
        const auto* level = def->GetLevel(1);
        POE_CHECK_NEAR(level->costMultiplier, expected.at("costMult").get<double>(), tolerance);
        if (id == "sup.DeadlyHerald") {
            POE_CHECK(level->spiritReservationAddition == expected.at("spiritAddition").get<std::uint32_t>());
            const auto herald = EvaluateHeraldKill({ .source = KillSource::WeaponHit, .victimFrozen = true },
                { .iceLevel = 1, .iceDeadly = true }, Pack());
            POE_CHECK(herald.ice.has_value());
            POE_CHECK_NEAR(herald.ice->damageMultiplier, expected.at("damageMultiplier").get<double>(), tolerance);
            continue;
        }

        auto single = slam;
        single.gem.socketedGems = { Gem(id) };
        const auto augment = ComputeNativeAttackAugment(single, Pack(), 1, kReady);
        POE_CHECK(augment.supportRows.size() == 1 && augment.supportRows[0].applied);
        POE_CHECK_NEAR(augment.physicalDamageMult, expected.value("physicalDamageMult", 1.0), tolerance);
        POE_CHECK_NEAR(augment.attackSpeedMult, expected.value("attackSpeedMult", 1.0), tolerance);
        POE_CHECK_NEAR(augment.costMult, expected.at("costMult").get<double>(), tolerance);
        POE_CHECK(augment.dealNoElemental == expected.value("dealNoElemental", false));
        POE_CHECK(augment.dealNoChaos == expected.value("dealNoChaos", false));
        POE_CHECK_NEAR(augment.aftershockChancePct, expected.value("aftershockChancePct", 0.0), tolerance);
        POE_CHECK_NEAR(augment.ancestralBoostIntervalSec, expected.value("ancestralBoostIntervalSec", 0.0), tolerance);
        POE_CHECK_NEAR(augment.ancestralBoostDamageMult, expected.value("ancestralBoostDamageMult", 1.0), tolerance);
        POE_CHECK_NEAR(augment.ancestralBoostAreaIncPct, expected.value("ancestralBoostAreaIncPct", 0.0), tolerance);
        if (id == "sup.FistOfWar1") {
            POE_CHECK_NEAR(level->GetStat("support_ancestral_slam_big_hit_max_count"),
                expected.at("ancestralBoostMaxCount").get<double>(), tolerance);
            POE_CHECK_NEAR((augment.ancestralBoostDamageMult - 1.0) * 100,
                expected.at("ancestralBoostDamageMorePct").get<double>(), tolerance);
        }
        physical *= expected.value("physicalDamageMult", 1.0);
        speed *= expected.value("attackSpeedMult", 1.0);
        cost *= expected.at("costMult").get<double>();
        slam.gem.socketedGems.push_back(Gem(id));
    }

    slam.gem.socketedGems.push_back(Gem("sup.Brutality1"));
    const auto together = ComputeNativeAttackAugment(slam, Pack(), 1, kReady);
    POE_CHECK_NEAR(together.physicalDamageMult, physical, 1e-9);
    POE_CHECK_NEAR(together.attackSpeedMult, speed, 1e-9);
    POE_CHECK_NEAR(together.costMult, cost, 1e-9);
    POE_CHECK(!together.supportRows.back().applied && !together.supportRows.back().reason.empty());
    const auto staged = ComputeNativeAttackAugment(slam, Pack(), 1, [](std::string_view) { return false; });
    POE_CHECK(staged.supportRows.size() == slam.gem.socketedGems.size());
    for (const auto& row : staged.supportRows) {
        POE_CHECK(!row.applied && !row.reason.empty());
    }
    POE_CHECK(staged.costMult == 1 && staged.physicalDamageMult == 1 && staged.ancestralBoostIntervalSec == 0);
    POE_CHECK(ComputeNativeAttackAugment(slam, Pack(), 0, kReady).supportRows.empty());
    POE_CHECK(!GemTransaction::EvaluateSupportForSlot(slam, "sup.Aftershock1", Pack(), 1, false).ok);
    slam.gem.socketedGems = { Gem("sup.Brutality1"), Gem("sup.Unknown") };
    slam.gem.socketedGems[0].level = 2;
    const auto invalid = ComputeNativeAttackAugment(slam, Pack(), 1, kReady);
    POE_CHECK(invalid.costMult == 1 && invalid.physicalDamageMult == 1);
    POE_CHECK(invalid.supportRows.size() == 2 && !invalid.supportRows[0].reason.empty() &&
        !invalid.supportRows[1].reason.empty() && !invalid.supportRows[0].applied && !invalid.supportRows[1].applied);
}

POE_TEST("P4b4 native attack replacement, partial return, retry and caller-owned input clearing")
{
    using enum SkillInputSlot;
    SkyrimPoE::Runtime::PersistentState state;
    auto& slots = state.slots;
    auto& next = state.nextGemInstanceId;
    Inventory inventory;
    POE_CHECK(!GemTransaction::BindNativeAttack(slots, next, 9, kStrike, 2, inventory, 1).ok);
    POE_CHECK(!GemTransaction::BindNativeAttack(slots, next, 0, "attack:Crossbow", 2, inventory, 1).ok);
    POE_CHECK(!GemTransaction::BindNativeAttack(slots, next, 0, kStrike, 6, inventory, 1).ok);
    POE_CHECK(!GemTransaction::BindNativeAttack(slots, next, 0, kStrike, 2, inventory, 0).ok);
    POE_CHECK(!slots[0].occupied);
    POE_CHECK(next == 1);

    auto physical = Gem("gem.Boneshatter", 50, 2);
    physical.socketedGems = { Gem("sup.Brutality1", 51) };
    PutGem(slots, 0, physical);
    POE_CHECK(AssignInput(state.inputAssignments, slots, NormalAttack, 0).ok);
    inventory.failOnReturn = 0;
    const auto refused = GemTransaction::BindNativeAttack(slots, next, 0, kStrike, 2, inventory, 1);
    POE_CHECK(!refused.ok && !refused.partialSlotMutation && next == 1);
    POE_CHECK(slots[0].gem.instanceId == 50 && slots[0].gem.socketedGems[0].instanceId == 51);
    inventory.failOnReturn.reset();
    const auto replaced = GemTransaction::BindNativeAttack(slots, next, 0, kStrike, 2, inventory, 1);
    POE_CHECK(replaced.ok && replaced.returnedKey.has_value());
    POE_CHECK(inventory.returned[0].gemId == physical.gemId && inventory.returned[0].socketedGems[0].instanceId == 51);
    POE_CHECK(slots[0].gem.instanceId == 1 && slots[0].gem.gemId == kStrike && slots[0].gem.socketCount == 2);
    POE_CHECK(slots[0].gem.level == 1 && slots[0].gem.quality == 0 && slots[0].gem.xp == 0);
    POE_CHECK(state.inputAssignments[0] == 0 && ClearInputAssignmentsForSlot(state, 0) == 1);
    POE_CHECK(GemTransaction::BindNativeAttack(slots, next, 1, kStrike, 1, inventory, 1).ok);
    POE_CHECK(slots[1].gem.socketCount == 2 && slots[1].gem.instanceId != slots[0].gem.instanceId);

    slots[0].gem.socketedGems = { Gem("sup.Brutality1", 52), Gem("sup.HeavySwing", 53) };
    POE_CHECK(AssignInput(state.inputAssignments, slots, NormalAttack, 0).ok);
    inventory.failOnReturn = 2;
    const auto partial = GemTransaction::BindNativeAttack(slots, next, 0, kSlam, 2, inventory, 1);
    POE_CHECK(!partial.ok && partial.partialSlotMutation && partial.returnedKey.has_value());
    POE_CHECK(next == 3 && slots[0].gem.gemId == kStrike && slots[0].gem.socketedGems.size() == 1);
    POE_CHECK(slots[0].gem.socketedGems[0].instanceId == 53 && inventory.returned[1].instanceId == 52);
    POE_CHECK(state.inputAssignments[0] == 0);
    inventory.failOnReturn.reset();
    POE_CHECK(GemTransaction::BindNativeAttack(slots, next, 0, kSlam, 2, inventory, 1).ok);
    POE_CHECK(inventory.returned.size() == 3 && inventory.returned[2].instanceId == 53);
    POE_CHECK(ClearInputAssignmentsForSlot(state, 0) == 1);

    slots[0].gem.socketedGems = { Gem("sup.FistOfWar1", 54) };
    POE_CHECK(AssignInput(state.inputAssignments, slots, PowerAttack, 0).ok);
    POE_CHECK(GemTransaction::UnequipSkillGem(slots, 0, inventory).ok);
    POE_CHECK(!slots[0].occupied && inventory.returned.size() == 4 && inventory.returned.back().instanceId == 54);
    POE_CHECK(ClearInputAssignmentsForSlot(state, 0) == 1);
    POE_CHECK(state.inputAssignments == MakeEmptyInputAssignments());

    slots[1].gem.socketedGems = { Gem("sup.Brutality1", 55) };
    std::vector<std::string> cleanup;
    GemTransaction::ReturnSlottedGemsForUninstall(slots, [&](const GemInstance& gem) {
        cleanup.push_back(gem.gemId);
        return true;
    });
    POE_CHECK(cleanup == std::vector<std::string>{ "sup.Brutality1" } && !slots[1].occupied);
}

POE_TEST("P4b4 CORE v4 round-trips native attacks and preserves malformed raw fields")
{
    Snapshot save;
    save.state.tree.generation = 1;
    PutGem(save.state.slots, 0, Gem(kStrike, 10, 5));
    PutGem(save.state.slots, 1, Gem(kSlam, 20, 2));
    save.state.slots[0].gem.level = 20;
    save.state.slots[0].gem.quality = 5;
    save.state.slots[0].gem.xp = 25;
    save.state.slots[0].gem.socketedGems = { Gem("sup.HeavySwing", 11), Gem("sup.Brutality1", 12) };
    save.state.inputAssignments = { 0, 1, 0, 255, 255, 255, 255 };

    auto valid = WriteBatch(save, kGen1);
    POE_CHECK(valid.complete && FindRecord(valid, kRecordCore).version == kCoreVersion);
    POE_CHECK(DecideSave(valid, false, kGen1).disposition == SaveDisposition::Normal);
    SkyrimPoE::Runtime::PersistentState restored;
    POE_CHECK(ReadCoreRecord(FindRecord(valid, kRecordCore), restored));
    const auto& gem = restored.slots[0].gem;
    POE_CHECK(gem.gemId == kStrike && gem.level == 20 && gem.quality == 5 && gem.xp == 25 && gem.socketCount == 5);
    POE_CHECK(gem.socketedGems.size() == 2 && gem.socketedGems[1].instanceId == 12);
    POE_CHECK(restored.slots[1].gem.gemId == kSlam && restored.slots[1].gem.level == 1);
    POE_CHECK(restored.inputAssignments == save.state.inputAssignments);
    const auto cleared = SanitizeInputAssignments(restored, &Pack());
    POE_CHECK(cleared.size() == 1 && cleared[0].input == SkillInputSlot::PowerAttackHold);
    POE_CHECK((restored.inputAssignments == InputAssignments{ 0, 1, 255, 255, 255, 255, 255 }));

    const auto level = KeyOffset(FindRecord(valid, kRecordCore), kStrike) + kStrike.size();
    const auto subLevel = KeyOffset(FindRecord(valid, kRecordCore), "sup.HeavySwing") + std::string_view("sup.HeavySwing").size();
    constexpr auto socket = 2 + sizeof(GemInstance::xp);
    const std::array corruptBytes{
        std::pair{ level, 0u }, std::pair{ level, 21u },
        std::pair{ level + socket, 6u }, std::pair{ level + socket, 1u },
        std::pair{ level + socket + 1, 3u },
        std::pair{ subLevel, 2u }, std::pair{ subLevel + 2, 1u },
        std::pair{ subLevel + socket, 6u }, std::pair{ subLevel + socket + 1, 1u },
    };
    for (const auto& [offset, byte] : corruptBytes) {
        auto bad = valid;
        FindRecord(bad, kRecordCore).bytes.at(offset) = static_cast<std::uint8_t>(byte);
        CheckCorruptCore(bad, kGen1);
    }
    for (const auto key : { "attack:Crossbow", "attack:meleestrike", "attack:" }) {
        auto bad = valid;
        ReplaceStoredKey(FindRecord(bad, kRecordCore), kStrike, key);
        CheckCorruptCore(bad, kGen1);
    }
    for (const auto invalidShape : { 0, 1, 2, 3, 4, 5 }) {
        auto bad = save;
        auto& root = bad.state.slots[0].gem;
        switch (invalidShape) {
        case 0: root.level = 0; break;
        case 1: root.level = 21; break;
        case 2: root.socketCount = 6; break;
        case 3: root.socketCount = 1; break;
        case 4: root.socketedGems[0] = Gem("gem.Spark"); break;
        case 5: root.socketedGems[0].xp = 1; break;
        }
        POE_CHECK(!WriteBatch(bad, kGen1).complete);
    }
}

POE_TEST("P4b4 stored native attack keys are rejected in children, bags and generation zero")
{
    for (const auto parent : { std::string_view("gem.CastOnCriticalStrike"), std::string_view("gem.Boneshatter"),
                            std::string_view("sup.Brutality1"), kSpell, kSlam }) {
        Snapshot save;
        save.state.tree.generation = 1;
        auto root = Gem(parent, 1, 2);
        root.socketedGems = { Gem("sup.Fork", 2) };
        PutGem(save.state.slots, 0, root);
        // Generate raw S11 parent bytes by replacing the valid active parent's key if necessary.
        if (parent == "sup.Brutality1") {
            save.state.slots[0].gem.gemId = "gem.Boneshatter";
        }
        auto bad = WriteBatch(save, kGen1);
        POE_CHECK(bad.complete);
        auto& record = FindRecord(bad, kRecordCore);
        if (parent == "sup.Brutality1") {
            ReplaceStoredKey(record, "gem.Boneshatter", parent);
        }
        // Use an active spell key in the native attack's child as an additional wrong-type check.
        if (parent == kSlam) {
            auto wrongType = bad;
            ReplaceStoredKey(FindRecord(wrongType, kRecordCore), "sup.Fork", "gem.Spark");
            CheckCorruptCore(wrongType, kGen1);
        }
        ReplaceStoredKey(record, "sup.Fork", kStrike);
        CheckCorruptCore(bad, kGen1);
        save.state.slots[0].gem.gemId = parent;
        save.state.slots[0].gem.socketedGems[0].gemId = kStrike;
        POE_CHECK(!WriteBatch(save, kGen1).complete);
    }

    for (const auto& generation : { kGen0, kGen1 }) {
        const auto ordinary = generation.contentGeneration == 0 ? "Cyclone" : "gem.Cyclone";
        Snapshot save;
        save.state.tree.generation = generation.contentGeneration;
        save.tracked.push_back({ { 0x14, 1 }, false, Gem(ordinary) });
        auto badBag = WriteBatch(save, generation);
        POE_CHECK(badBag.complete);
        auto& gkey = FindRecord(badBag, kRecordGemKeys);
        ReplaceStoredKey(gkey, ordinary, kSlam);
        std::vector<SkyrimPoE::Runtime::TrackedGemEntry> entries;
        POE_CHECK(!ReadGemKeysRecord(gkey, entries));
        POE_CHECK(DecideSave(badBag, false, generation).disposition == SaveDisposition::Preserve);
        save.tracked[0].gem.gemId = kSlam;
        POE_CHECK(!WriteBatch(save, generation).complete);
    }

    Snapshot legacy;
    PutGem(legacy.state.slots, 0, Gem("Cyclone"));
    auto badLegacy = WriteBatch(legacy, kGen0);
    POE_CHECK(badLegacy.complete);
    ReplaceStoredKey(FindRecord(badLegacy, kRecordCore), "Cyclone", kStrike);
    CheckCorruptCore(badLegacy, kGen0);
    legacy.state.slots[0].gem.gemId = kStrike;
    POE_CHECK(!WriteBatch(legacy, kGen0).complete);
}

POE_TEST("P4b4 weapon class mapping and real pack weapon requirements")
{
    using WeaponNames = std::unordered_set<std::string>;
    const std::array<WeaponNames, 11> expected{
        WeaponNames{ "None" }, { "One Hand Mace", "One Hand Sword" }, { "One Hand Mace", "Dagger" },
        { "One Hand Mace", "One Hand Axe" }, { "One Hand Mace" }, { "Two Hand Mace", "Two Hand Sword" },
        { "Two Hand Mace", "Two Hand Axe" }, { "Bow" }, { "Staff" }, { "Crossbow" }, {},
    };
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const auto kind = ToSkyrimWeaponKind(static_cast<int>(i));
        POE_CHECK(static_cast<std::size_t>(kind) == i);
        POE_CHECK(PoeWeaponTypes(kind) == expected[i]);
        POE_CHECK(IsMeleeWeapon(kind) == (i >= 1 && i <= 6));
    }
    POE_CHECK(ToSkyrimWeaponKind(-1) == NotAWeapon && ToSkyrimWeaponKind(256) == NotAWeapon);
    POE_CHECK(PoeWeaponTypes(TwoHandAxe, true) == WeaponNames{ "Two Hand Mace" });
    POE_CHECK(IsTwoHanded(TwoHandSword) && IsTwoHanded(TwoHandAxe) && IsTwoHanded(Bow) && IsTwoHanded(Crossbow));
    POE_CHECK(!IsTwoHanded(OneHandMace) && !IsTwoHanded(HandToHand) && !IsTwoHanded(Staff));
    POE_CHECK(IsDualWielding(OneHandSword, OneHandDagger));
    POE_CHECK(!IsDualWielding(TwoHandAxe, OneHandAxe) && !IsDualWielding(OneHandMace, Staff));
    POE_CHECK(MeetsWeaponRequirement({}, {}));
    POE_CHECK(MeetsWeaponRequirement({ "Unarmed" }, PoeWeaponTypes(HandToHand)));
    POE_CHECK(!MeetsWeaponRequirement({ "Unarmed" }, PoeWeaponTypes(NotAWeapon)));
    POE_CHECK(!MeetsWeaponRequirement({ "Unarmed" }, PoeWeaponTypes(OneHandDagger)));
    POE_CHECK(!MeetsWeaponRequirement({ "Talisman" }, PoeWeaponTypes(HandToHand)));
    POE_CHECK(!MeetsWeaponRequirement({ "Talisman" }, PoeWeaponTypes(OneHandSword)));
    POE_CHECK(MeetsWeaponRequirement(Pack().FindGem("gem.Cyclone", 1)->weaponTypes, PoeWeaponTypes(HandToHand)));
    POE_CHECK(MeetsWeaponRequirement(Pack().FindGem("gem.Boneshatter", 1)->weaponTypes, PoeWeaponTypes(OneHandSword)));
    for (const auto id : { "gem.HeraldOfIce", "gem.HeraldOfAsh", "gem.HeraldOfThunder" }) {
        const auto& types = Pack().FindGem(id, 1)->weaponTypes;
        POE_CHECK(!MeetsWeaponRequirement(types, PoeWeaponTypes(HandToHand)));
        POE_CHECK(!MeetsWeaponRequirement(types, PoeWeaponTypes(NotAWeapon)));
        POE_CHECK(MeetsWeaponRequirement(types, PoeWeaponTypes(Staff)));
        POE_CHECK(MeetsWeaponRequirement(types, PoeWeaponTypes(Bow)));
    }
}

POE_TEST("P4b4 assignment precedence, disabled reasons, shared slot and immutable attack latch")
{
    using enum SkillInputSlot;
    SkyrimPoE::Runtime::PersistentState state;
    auto& assignments = state.inputAssignments;
    auto& slots = state.slots;
    PutGem(slots, 1, Gem(kStrike, 30));
    PutGem(slots, 3, Gem(kStrike, 40));
    PutGem(slots, 4, Gem(kSlam, 50));
    PutGem(slots, 5, Gem("gem.Cyclone", 60));
    PutGem(slots, 6, Gem("gem.IronWard", 70));
    const auto rejected = AssignInput(assignments, slots, NormalAttack, 256);
    POE_CHECK(!rejected.ok && !rejected.reason.empty());
    POE_CHECK(!AssignInput(assignments, slots, NormalAttack, 0).ok);
    POE_CHECK(!AssignInput(assignments, slots, NormalAttack, 4).ok);
    POE_CHECK(!AssignInput(assignments, slots, Count, 1).ok);
    POE_CHECK(ResolveInput(assignments, slots, BowRelease, { Bow }, {}, Pack()).source == InputSource::None);

    const InputSlotPredicate custom = [](SkillInputSlot, std::string_view id) { return id == kStrike; };
    POE_CHECK(AssignInput(assignments, slots, BowRelease, 1, custom).ok);
    POE_CHECK(ResolveInput(assignments, slots, BowRelease, { OneHandSword }, {}, Pack(), custom).slotIndex == 1);
    POE_CHECK(AssignInput(assignments, slots, ComboLeft, 6).ok);
    POE_CHECK(AssignInput(assignments, slots, ComboRight, 6).ok);
    // 한 칸은 조합 하나에만 둔다(결정 595).
    POE_CHECK(ClearInputAssignmentsForSlot(state, 6) == 1);

    const auto fallback = ResolveInput(assignments, slots, NormalAttack, { OneHandSword }, {}, Pack());
    POE_CHECK(fallback.slotIndex == 1 && fallback.source == InputSource::Default);
    POE_CHECK(AssignInput(assignments, slots, NormalAttack, 1).ok);
    POE_CHECK(AssignInput(assignments, slots, NormalAttack, 3).ok);
    POE_CHECK(!AssignInput(assignments, slots, NormalAttack, 4).ok && assignments[0] == 3);
    for (const auto weapon : { HandToHand, Bow, Crossbow, Staff, NotAWeapon }) {
        const auto disabled = ResolveInput(assignments, slots, NormalAttack, { weapon }, {}, Pack());
        POE_CHECK(disabled.slotIndex == 3 && disabled.source == InputSource::Assigned);
        POE_CHECK(disabled.disabledReason == InputDisabledReason::WeaponMismatch && assignments[0] == 3);
        POE_CHECK(ResolveInput(assignments, slots, PowerAttack, { weapon }, {}, Pack()).disabledReason ==
            InputDisabledReason::WeaponMismatch);
    }
    const auto cyclone = ResolveInput(assignments, slots, PowerAttackHold, { HandToHand }, {}, Pack());
    POE_CHECK(cyclone.slotIndex == 5 && cyclone.disabledReason == InputDisabledReason::None);
    POE_CHECK(ResolveInput(assignments, slots, PowerAttackHold, { Bow }, {}, Pack()).disabledReason ==
        InputDisabledReason::WeaponMismatch);
    POE_CHECK(ResolveInput(assignments, slots, NormalAttack, { OneHandSword },
        [](const SkillSlot&) { return InputReadiness::NotReady; }, Pack()).disabledReason == InputDisabledReason::NotReady);
    POE_CHECK(ResolveInput(assignments, slots, NormalAttack, { OneHandSword },
        [](const SkillSlot&) { return InputReadiness::RequirementNotMet; }, Pack()).disabledReason ==
        InputDisabledReason::RequirementNotMet);

    WeaponClassification weapon{ TwoHandAxe, true };
    const auto resolved = ResolveInput(assignments, slots, NormalAttack, weapon, {}, Pack());
    AttackLatch latch;
    const auto first = latch.Begin(NormalAttack, resolved, weapon, 10);
    PutGem(slots, 3, Gem("gem.Boneshatter", 80));
    weapon = { OneHandSword };
    POE_CHECK(UnassignInput(assignments, NormalAttack) && !UnassignInput(assignments, NormalAttack));
    const auto frozen = latch.Get(first, 12.999);
    POE_CHECK(frozen && frozen->input == NormalAttack && frozen->slotIndex == 3);
    POE_CHECK(frozen->gemId == kStrike && frozen->instanceId == 40);
    POE_CHECK((frozen->weapon == WeaponClassification{ TwoHandAxe, true }));
    POE_CHECK(!latch.Get(first, 13));
    const auto second = latch.Begin(NormalAttack, fallback, weapon, 20);
    const auto third = latch.Begin(NormalAttack, fallback, weapon, 21);
    POE_CHECK(first != second && second != third && !latch.Get(second, 21));
    latch.End(second);
    POE_CHECK(latch.Get(third, 21).has_value());
    latch.End(third);
    POE_CHECK(!latch.Get(third, 21));
    AttackLatch quick(0.5);
    const auto quickId = quick.Begin(NormalAttack, fallback, weapon, 30);
    POE_CHECK(quick.Get(quickId, 30.499) && !quick.Get(quickId, 30.5));
    const auto unmatched = ResolveInput(assignments, slots, PowerAttack, { Staff }, {}, Pack());
    const auto disabledId = quick.Begin(PowerAttack, unmatched, { Staff }, 31);
    POE_CHECK(!quick.Get(disabledId, 31));
}

POE_TEST("P4b4 Herald events match PoB, Ash includes the exact threshold, Thunder consumes weapon hits only")
{
    const auto& pack = Pack();
    const KillEvent kill{ KillSource::WeaponHit, true, true, 70, 50, 100 };
    for (const auto& row : Answers().at("herald")) {
        const auto& input = row.at("input");
        const auto& expected = row.at("expected");
        const auto herald = input.at("herald").get<std::string>();
        const auto level = input.at("level").get<int>();
        const double tolerance = row.at("tolerance").get<double>();
        if (herald == "ash") {
            const double threshold = expected.at("overkillThresholdPct").get<double>();
            const ActiveHeralds active{ .ashLevel = level };
            auto event = kill;
            event.killingBlowDamage = event.lifeBeforeBlow + threshold;
            const auto edge = EvaluateHeraldKill(event, active, pack).ash;
            POE_CHECK(edge.has_value() && edge->overkillDamage == threshold);
            POE_CHECK_NEAR(edge->baseIgniteDamagePerSec / edge->overkillDamage,
                expected.at("baseIgniteDamagePerSecondRatio").get<double>(), tolerance);
            POE_CHECK_NEAR(edge->durationSec, expected.at("durationSec").get<double>(), tolerance);
            POE_CHECK_NEAR(edge->radius, expected.at("radius").get<double>(), tolerance);
            event.killingBlowDamage -= 0.01;
            POE_CHECK(!EvaluateHeraldKill(event, active, pack).ash);
            event.killingBlowDamage += 0.02;
            POE_CHECK(EvaluateHeraldKill(event, active, pack).ash.has_value());
            event.killingBlowDamage = 20;
            POE_CHECK(!EvaluateHeraldKill(event, active, pack).ash);
            continue;
        }
        const bool ice = herald == "ice";
        ActiveHeralds active;
        (ice ? active.iceLevel : active.thunderLevel) = level;
        const auto proc = EvaluateHeraldKill(kill, active, pack);
        POE_CHECK(ice ? proc.ice.has_value() : proc.thunder.has_value());
        const auto hit = ice ? *proc.ice : proc.thunder->hit;
        POE_CHECK_NEAR(hit.attackDamageMultiplier, expected.at("attackDamageMultiplier").get<double>(), tolerance);
        POE_CHECK_NEAR(hit.radius, expected.at("radius").get<double>(), tolerance);
        POE_CHECK_NEAR(hit.physicalConversionPct, expected.at("physicalConversionPct").get<double>(), tolerance);
        POE_CHECK(hit.damageMultiplier == 1);
        if (!ice) {
            POE_CHECK(proc.thunder->maxHits == expected.at("maxHits").get<int>());
        }
    }

    const ActiveHeralds all{ 1, 1, 1, true, true, true };
    for (const auto source : { KillSource::Spell, KillSource::HeraldEffect, KillSource::DamageOverTime, KillSource::Other }) {
        auto event = kill;
        event.source = source;
        const auto proc = EvaluateHeraldKill(event, all, pack);
        POE_CHECK(!proc.ice && !proc.ash && !proc.thunder);
    }
    POE_CHECK(!EvaluateHeraldKill(kill, {}, pack).ice);
    const auto invalid = EvaluateHeraldKill(kill, { .iceLevel = 0, .ashLevel = 21, .thunderLevel = -1 }, pack);
    POE_CHECK(!invalid.ice && !invalid.ash && !invalid.thunder);
    auto noAilments = kill;
    noAilments.victimFrozen = noAilments.victimShocked = false;
    const auto ashOnly = EvaluateHeraldKill(noAilments, all, pack);
    POE_CHECK(!ashOnly.ice && !ashOnly.thunder && ashOnly.ash);

    const auto level1 = EvaluateHeraldKill(kill, all, pack);
    POE_CHECK(level1.ice && level1.ash && level1.thunder);
    POE_CHECK_NEAR(level1.ice->damageMultiplier, 1.3, 1e-9);
    POE_CHECK_NEAR(level1.ash->damageMultiplier, 1.3, 1e-9);
    {
        // 호출 순서 계약: 처치한 적중은 OnWeaponHit을 먼저 처리하고 OnKill을 부른다. 새 대기는 다음 적중부터 쓴다.
        ThunderState ordered;
        POE_CHECK(!ordered.OnWeaponHit(KillSource::WeaponHit));
        ordered.OnKill(level1, 1);
        POE_CHECK(ordered.RemainingHits() == 2);
    }
    ThunderState thunder;
    thunder.OnKill(level1, 1);
    thunder.OnKill(ashOnly, 1);
    POE_CHECK(thunder.RemainingHits() == 2 && !thunder.OnWeaponHit(KillSource::HeraldEffect));
    POE_CHECK(thunder.RemainingHits() == 2);
    const auto first = thunder.OnWeaponHit(KillSource::WeaponHit);
    POE_CHECK(first && thunder.RemainingHits() == 1);
    POE_CHECK_NEAR(first->damageMultiplier, 1.3, 1e-9);
    const auto level20 = EvaluateHeraldKill(kill, { .thunderLevel = 20 }, pack);
    thunder.OnKill(level20, 1);
    POE_CHECK(thunder.RemainingHits() == 3);
    for (int remaining = 2; remaining >= 0; --remaining) {
        const auto hit = thunder.OnWeaponHit(KillSource::WeaponHit);
        POE_CHECK(hit && thunder.RemainingHits() == remaining);
        POE_CHECK_NEAR(hit->attackDamageMultiplier, 1.22, 1e-9);
        POE_CHECK(hit->radius == 10 && hit->damageMultiplier == 1);
    }
    POE_CHECK(!thunder.OnWeaponHit(KillSource::WeaponHit));
    thunder.OnKill(level20, 1);
    thunder.Reset();
    POE_CHECK(thunder.RemainingHits() == 0 && !thunder.OnWeaponHit(KillSource::WeaponHit));
}

POE_TEST("Waiting lightning belongs to the Herald of Thunder that made it")
{
    const auto kill = EvaluateHeraldKill({ .source = KillSource::WeaponHit, .victimShocked = true }, { .thunderLevel = 1 }, Pack());
    POE_CHECK(kill.thunder);
    GemInstance herald{ .instanceId = 5, .gemId = "gem.HeraldOfThunder", .level = 1 };
    const auto plain = HeraldSource(herald);
    herald.socketedGems.push_back({ .instanceId = 6, .gemId = "sup.MagnifiedArea1", .level = 1 });
    const auto supported = HeraldSource(herald);
    herald.instanceId = 7;
    const auto other = HeraldSource(herald);
    POE_CHECK(plain != 0 && supported != 0 && other != 0);
    POE_CHECK(plain != supported && plain != other && supported != other);
    ThunderState thunder;
    thunder.OnKill(kill, plain);
    const int waiting = thunder.RemainingHits();
    thunder.KeepOnly(plain);
    POE_CHECK(waiting > 0 && thunder.RemainingHits() == waiting);
    for (const auto now : { supported, other, std::uint64_t{ 0 } }) {
        thunder.OnKill(kill, plain);
        thunder.KeepOnly(now);
        POE_CHECK(thunder.RemainingHits() == 0 && !thunder.OnWeaponHit(KillSource::WeaponHit));
    }
}

POE_TEST("P4b4 ready: Cyclone takes area damage increases and reserves nothing")
{
    Config config;
    config.enforceGemRequirements = false;
    const auto average = [&](double areaIncPct) {
        Layer1Input l1;
        l1.gemGeneration = 1;
        l1.mainHandPoeTypes = PoeWeaponTypes(OneHandSword);
        l1.passives.incAreaDamagePct = areaIncPct;
        l1.slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Cyclone", .level = 1 } };
        StatEngine engine;
        engine.SetLayer1(l1);
        POE_CHECK(engine.RebuildIfDirty(Pack(), config));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->slotStats[0].gemId == "gem.Cyclone" && snap->reservedSpirit == 0);
        return snap->slotStats[0].baseHitDamage.TotalAverage();
    };
    const double base = average(0.0);
    POE_CHECK(base > 0.0);
    POE_CHECK(std::abs(average(50.0) / base - 1.5) < 1e-6);
}

POE_TEST("P4b4 elemental weapon enchantment keeps a normal enemy frozen at the killing blow, never a boss")
{
    POE_CHECK(WeaponElementHitPoe(DamageType::Cold, 0.0, 100.0, 10) == 0.0 && WeaponElementHitPoe(DamageType::Cold, 10.0, 0.0, 10) == 0.0);
    POE_CHECK(WeaponElementHitPoe(DamageType::Lightning, 500.0, 100.0, 10) == MapSystem::AilmentThreshold(10));
    constexpr double kSecondsPerHit = 0.9;
    for (const std::uint32_t level : { 1u, 10u, 30u, 60u, 80u }) {
        for (int hitsToKill = 2; hitsToKill <= 8; ++hitsToKill) {
            for (const bool boss : { false, true }) {
                HitAilmentInput in{};
                in.skill = kWeaponElementModifiers;
                in.heavyStunHitPoe = 0.0;
                in.coldHitPoe = WeaponElementHitPoe(DamageType::Cold, 100.0 / hitsToKill, 100.0, level);
                in.targetAilmentThresholdPoe = MapSystem::AilmentThreshold(level);
                in.targetPoiseThresholdPoe = MapSystem::PoiseThreshold(level);
                in.isBossOrDragon = boss;
                AilmentSystem ailments;
                for (int hit = 1; hit < hitsToKill; ++hit) {
                    (void)ailments.ApplyHitAilmentsAt(1, in, hit * kSecondsPerHit, false);
                }
                ailments.AdvanceActorTo(1, hitsToKill * kSecondsPerHit, false);
                POE_CHECK(ailments.IsFrozen(1) == !boss);  // 결정타 직전의 상태
            }
        }
    }
}

POE_TEST("P4b4 Herald of Ash non-weapon hit keeps global stun buildup without melee or weapon bonuses")
{
    PassiveStatTotals passives;
    passives.stunBuildupIncPct = 25.0;
    passives.meleeStunBuildupIncPct = 60.0;
    passives.projectileStunBuildupIncPct = 35.0;
    passives.maceStunBuildupIncPct = 45.0;
    constexpr double weaponStun = 80.0;
    const SkillAilmentModifiers melee;
    POE_CHECK_NEAR(melee.StunBuildupIncrease(passives, true, weaponStun, true), 210.0, 0.0);
    const SkillAilmentModifiers projectile{ .projectile = true };
    POE_CHECK_NEAR(projectile.StunBuildupIncrease(passives, true, weaponStun, true), 140.0, 0.0);
    POE_CHECK_NEAR(projectile.StunBuildupIncrease(passives, false, weaponStun, true), 60.0, 0.0);
    const SkillAilmentModifiers ash{ .nonWeaponNonMelee = true };
    POE_CHECK_NEAR(ash.StunBuildupIncrease(passives, true, weaponStun, true), 25.0, 0.0);
    POE_CHECK_NEAR(ash.StunBuildupIncrease(passives, true, 0.0, false), 25.0, 0.0);

    HitAilmentInput hit;
    hit.attackHit = true;
    hit.heavyStunHitPoe = 40.0;
    hit.targetPoiseThresholdPoe = 50.0;
    hit.stunBuildupIncPct = melee.StunBuildupIncrease(passives, true, weaponStun, true);
    AilmentSystem ailments;
    POE_CHECK(ailments.ApplyHitAilments(1, hit).appliedHeavyStun);
    hit.skill = ash;
    hit.stunBuildupIncPct = ash.StunBuildupIncrease(passives, true, weaponStun, true);
    POE_CHECK(!ailments.ApplyHitAilments(2, hit).appliedHeavyStun);
}

POE_TEST("P4b4 gem help text fills every placeholder of every ready gem from pack data")
{
    std::size_t checked = 0;
    for (const auto& [id, def] : Pack().AllGems()) {
        if (def.helpText.empty()) {
            continue;  // 아직 켜지 않은 젬. 켠 젬에 설명이 없으면 컴파일러가 거부하고 아래 개수도 틀린다.
        }
        for (int level = 1; level <= def.naturalMaxLevel; ++level) {
            const auto text = BuildGemHelpText(def, static_cast<std::uint8_t>(level));
            POE_CHECK(!text.empty() && text.find_first_of("{}?") == std::string::npos);
        }
        ++checked;
    }
    POE_CHECK(checked == 50);
    const auto help = [](const char* id, std::uint8_t level) { return BuildGemHelpText(*Pack().FindGem(id, 1), level); };
    POE_CHECK(help("gem.HeraldOfIce", 1).find("반경 1.6m에 그 타격 피해의 70%") != std::string::npos);
    POE_CHECK(help("gem.HeraldOfThunder", 20).find("무기 적중 3번") != std::string::npos);
    POE_CHECK(help("sup.Brutality1", 1).find("25%") != std::string::npos && help("sup.Brutality1", 1).ends_with(" 비용 ×1.2."));
    POE_CHECK(help("sup.DeadlyHerald", 1).ends_with(" 정신력 예약 +20."));
    POE_CHECK(help("sup.Chain1", 1).find("적중 피해가 30% 줄어듭니다") != std::string::npos);
    POE_CHECK(BuildGemHelpText(SkillEffectDefinition{}, 1).empty());
}
