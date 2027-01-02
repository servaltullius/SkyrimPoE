#include "test_harness.h"

#include "core/BowSupports.h"
#include "core/BowShotState.h"
#include "core/GemTransaction.h"
#include "core/ComboKey.h"
#include "core/InputAssignment.h"
#include "core/NativeBinding.h"
#include "core/SaveRecordFormat.h"
#include "core/StarterChoice.h"
#include "runtime/Dev10Trial.h"

#include <algorithm>
#include <filesystem>
#include <stdexcept>

using namespace SkyrimPoE::Core;
using namespace SkyrimPoE::Core::SaveRecord;

namespace
{
    constexpr std::string_view kBowKey = "attack:Bow";

    const DataPack& BowPack()
    {
        static const auto pack = [] {
            DataPack result;
            std::string error;
            if (!result.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json", &error)) {
                throw std::runtime_error(error);
            }
            return result;
        }();
        return pack;
    }

    GemInstance Gem(std::string_view id, std::uint64_t instance, std::uint8_t sockets = 0)
    {
        return { .instanceId = instance, .gemId = std::string(id), .socketCount = sockets };
    }

    SaveRecordBatch WriteBowSave(const Snapshot& save, const SaveGeneration& generation)
    {
        SaveRecordBatch batch;
        batch.complete = WriteSnapshot(save, generation, [&](RawSaveRecord&& r) {
            batch.records.push_back(std::move(r));
            return true;
        });
        return batch;
    }
}

namespace
{
    struct BowBagMock final : IGemInventoryAdapter
    {
        std::map<std::uint16_t, GemInstance> items;
        std::uint16_t uid = 20;
        int returns = 0, failReturn = 0, takes = 0, failTake = 0, throwTake = 0;
        std::optional<GemInstance> PeekTrackedGem(const InventoryItemKey& key) const override
        {
            if (items.contains(key.uniqueId)) return items.at(key.uniqueId);
            return {};
        }
        std::optional<GemInstance> TakeGem(const InventoryItemKey& key, std::string_view id,
            std::uint8_t, std::uint64_t& nextId) override
        {
            if (++takes == failTake) return {};
            if (takes == throwTake) throw std::runtime_error("inventory callback");
            const auto it = items.find(key.uniqueId);
            if (it == items.end() || it->second.gemId != id) return {};
            auto gem = it->second;
            if (!key.IsValid()) gem.instanceId = nextId++;
            items.erase(it);
            return gem;
        }
        std::optional<InventoryItemKey> ReturnGem(GemInstance gem) override
        {
            if (++returns == failReturn) return {};
            items[++uid] = std::move(gem);
            return InventoryItemKey{ 20, uid };
        }
    };

    struct BowEdit
    {
        BowBagMock inv;
        std::array<SkillSlot, kSkillSlotCount> slots{};
        std::uint64_t nextId = 999;
        BowEdit()
        {
            slots[0] = { .occupied = true, .gem = Gem(kBowKey, 10, 2) };
            inv.items[0] = Gem(kBowSupports[0], 0);
            inv.items[2] = Gem(kBowSupports[1], 12);
        }
        BowSupportBag Bag() const
        {
            BowSupportBag bag{};
            for (const auto& [key, gem] : inv.items) {
                const auto i = gem.gemId == kBowSupports[0] ? 0 : 1;
                bag[i] = BowSupportSource{ key ? InventoryItemKey{ 20, key } : InventoryItemKey{}, gem.instanceId };
            }
            return bag;
        }
        BowSupportMenu Menu() const { return CompareBowSupports(slots[0], Bag(), BowPack(), nullptr, 17); }
        GemTransactionResult Apply(unsigned selection, std::string revision = {})
        {
            if (revision.empty()) revision = Menu().revision;
            return ApplyBowSupports(slots, 0, nextId, Bag(), BowPack(), nullptr, 17, revision, selection, inv);
        }
    };
}

namespace
{
    struct StarterTrial
    {
        SkyrimPoE::Runtime::PersistentState state;
        BowBagMock bag;
        StatSnapshot stats;
        StarterContext ctx;
        explicit StarterTrial(const DataPack& pack = BowPack()) :
            ctx{ pack, stats, 12, { SkyrimWeaponKind::Bow }, {}, true, true,
                true, true, true, true, [](std::string_view id) { return GemForms::ActiveForm(1, id) != 0; } }
        {
            state.tree.generation = 1;
            stats.gemGeneration = 1;
            stats.str = stats.dex = stats.intel = 10;
        }
        std::vector<StarterOption> Menu(std::uint64_t instance = 0) const { return StarterOptions(state, ctx, instance); }
        GemTransactionResult Claim(const StarterOption& option) { return ClaimStarter(state, ctx, option.revision, bag); }
        GemTransactionResult Link(const StarterOption& option)
        {
            return LinkStarter(state, ctx, option.revision, { 20, bag.uid }, bag);
        }
    };
}

POE_TEST("Starter choices grant before linking, preserve another slot, and only unlock a different gem from level two")
{
    StarterTrial t;
    t.state.slots[0] = { .occupied = true, .gem = Gem("attack:MeleeStrike", 19, 2) };
    t.state.nextGemInstanceId = 20;
    const auto first = t.Menu();
    POE_CHECK(first.size() == 2 && first[0].slot == 1 && first[0].id == "sup.Multishot1");
    POE_CHECK(t.Claim(first[0]).ok && !t.Claim(first[1]).ok && t.bag.items.size() == 1);
    POE_CHECK(!t.state.slots[1].occupied && t.Menu().empty());
    const auto links = t.Menu(20);
    POE_CHECK(links.size() == 1);
    t.ctx.weapon.kind = SkyrimWeaponKind::OneHandSword;
    POE_CHECK(!t.Link(links[0]).ok && t.bag.takes == 0);
    t.ctx.weapon.kind = SkyrimWeaponKind::Bow;
    t.ctx.weaponFormId = 101;
    POE_CHECK(!t.Link(links[0]).ok && t.bag.takes == 0);
    t.ctx.weaponFormId = 0;
    t.bag.failTake = 1;
    POE_CHECK(!t.Link(links[0]).ok && !t.state.slots[1].occupied && t.bag.items.size() == 1);
    POE_CHECK(t.Link(links[0]).ok && !t.Link(links[0]).ok && t.bag.items.empty());
    POE_CHECK(t.state.slots[0].gem.instanceId == 19 && t.state.slots[1].gem.socketedGems.front().instanceId == 20);
    t.state.exileLevel = 2;
    const auto second = t.Menu();
    POE_CHECK(second.size() == 1 && second[0].id == "sup.Pierce1" && !second[0].newSlot);
    POE_CHECK(!t.Claim(first[1]).ok && t.Claim(second[0]).ok);
    const auto again = t.Menu(t.state.starterInstances.back());
    POE_CHECK(again.size() == 1 && t.Link(again[0]).ok);
    POE_CHECK(t.Menu().empty() && t.state.slots[1].gem.socketedGems.size() == 2 && t.bag.items.empty());
    POE_CHECK(ComputeNativeAttackAugment(t.state.slots[1], BowPack()).pierceCount == 1);
}

void CheckDev10Starter(const DataPack& pack, const SaveGeneration& dev)
{
    using SkyrimPoE::Runtime::Dev10Trial;
    POE_CHECK(Dev10Trial::Accepts(dev));
    for (const auto version : {"0.5", "1.0-preview", "1.0.0"}) {
        auto wrong = dev;
        wrong.gameVersion = version;
        POE_CHECK(!Dev10Trial::Accepts(wrong));
    }
    for (unsigned first : {0u, 1u}) {
        StarterTrial t(pack);
        Dev10Trial trial;
        POE_CHECK(!trial.Observe(t.state, false, nullptr));
        for (unsigned i = 0; i < 2; ++i) {
            t.state.exileLevel = i + 1;
            const auto options = t.Menu();
            POE_CHECK(options.size() == 2 - i && t.Claim(options[i ? 0 : first]).ok);
            const auto& item = t.bag.items.at(t.bag.uid);
            POE_CHECK(!trial.Observe(t.state, true, nullptr));
            POE_CHECK(!trial.Observe(t.state, false, nullptr));
            auto wrong = item;
            ++wrong.instanceId;
            POE_CHECK(!trial.Observe(t.state, false, &wrong));
            POE_CHECK(trial.Observe(t.state, false, &item));
            POE_CHECK(!trial.Observe(t.state, false, &item));
            const auto links = t.Menu(item.instanceId);
            POE_CHECK(links.size() == 1 && t.Link(links.front()).ok);
            POE_CHECK(!trial.Observe(t.state, true, &wrong));
            POE_CHECK(trial.Observe(t.state, true, nullptr));
        }
        POE_CHECK(trial.Matches(t.state));
        const auto supports = ComputeNativeAttackAugment(t.state.slots[trial.slot], pack);
        POE_CHECK(supports.pierceCount > 0 && supports.additionalProjectiles > 0);
        trial.previousShot = 42;
        const BowShotReport ok{ .shotId = 43, .binding = trial.binding, .slot = trial.slot,
            .primary = 1, .extra = 2, .plannedExtra = 2, .pierces = 1, .hits = 1,
            .multishot = true, .pierce = true };
        POE_CHECK(trial.Fired(ok));
        for (unsigned i = 0; i < 9; ++i) {
            auto bad = ok;
            switch (i) {
            case 0: --bad.shotId; break;
            case 1: ++bad.binding; break;
            case 2: ++bad.slot; break;
            case 3: bad.volleyPending = true; break;
            case 4: --bad.extra; break;
            case 5: bad.pierces = 0; break;
            case 6: bad.hits = 0; break;
            case 7: bad.multishot = false; break;
            case 8: bad.pierce = false; break;
            }
            POE_CHECK(!trial.Fired(bad));
        }
        Snapshot save;
        save.state = t.state;
        const auto batch = WriteBowSave(save, dev);
        POE_CHECK(batch.complete && DecideSave(batch, false, dev).disposition == SaveDisposition::Normal);
        const auto strt = std::ranges::find(batch.records, kRecordStarter, &RawSaveRecord::type);
        const auto core = std::ranges::find(batch.records, kRecordCore, &RawSaveRecord::type);
        const auto tree = std::ranges::find(batch.records, kRecordTree, &RawSaveRecord::type);
        POE_CHECK(strt != batch.records.end() && core != batch.records.end() && tree != batch.records.end());
        SkyrimPoE::Runtime::PersistentState restored;
        POE_CHECK(ReadCoreRecord(*core, restored));
        POE_CHECK(ReadStarterRecord(*strt, restored.starterGrantedIds, &restored.starterInstances));
        POE_CHECK(ReadTreeRecord(*tree, restored.tree));
        POE_CHECK(trial.Matches(restored));
        POE_CHECK(restored.inputAssignments == t.state.inputAssignments && restored.exileLevel == 2);
        restored.slots[2] = restored.slots[0];
        POE_CHECK(!trial.Matches(restored));
        restored.slots[2] = {};
        ++restored.slots[0].gem.socketedGems[1].instanceId;
        POE_CHECK(!trial.Matches(restored));
    }
}

POE_TEST("dev10 observes both real starter transactions, a fresh bow shot and the same saved sockets")
{
    CheckDev10Starter(BowPack(), { "poe2", 1, "1.0-dev", "1234567890abcdef", "0.1.0" });
}

POE_TEST("Starter eligibility uses current hand, real support rules, a known charged projectile, and verified fallback")
{
    StarterTrial t;
    t.ctx.weapon.kind = SkyrimWeaponKind::TwoHandSword;
    const auto slam = t.Menu();
    POE_CHECK(slam.size() == 2 && slam[0].id == "sup.Aftershock1" && slam[1].id == "sup.FistOfWar1");
    POE_CHECK(t.Claim(slam[0]).ok);
    const auto link = t.Menu(1);
    POE_CHECK(link.size() == 1 && t.Link(link[0]).ok);
    POE_CHECK(ComputeNativeAttackAugment(t.state.slots[0], BowPack()).aftershockChancePct > 0);

    StarterTrial caster;
    caster.ctx.weapon.kind = SkyrimWeaponKind::NotAWeapon;
    NativeSpellDescriptor sp{ .bindingId = "spell:Skyrim.esm|01C789", .displayName = "불꽃",
        .hasDamage = true, .isProjectile = true, .isRepeatable = true, .baseChargeTime = 0.5,
        .delivery = NativeDelivery::Aimed, .projectileKind = NativeProjectileKind::Missile };
    caster.ctx.spells = std::span{ &sp, 1 };
    const auto spells = caster.Menu();
    POE_CHECK(spells.size() == 2 && spells[0].id == "sup.RapidCasting1" && spells[1].id == "sup.Multishot1");
    caster.ctx.sparkReady = false;
    sp.isRepeatable = false;
    POE_CHECK(caster.Menu().empty() && !caster.Claim(spells[0]).ok);
    sp.isRepeatable = true;
    sp.baseChargeTime = 0;
    POE_CHECK(caster.Menu().empty());
    sp.baseChargeTime = 0.5;
    POE_CHECK(caster.Claim(spells[0]).ok);
    const auto spellLinks = caster.Menu(1);
    POE_CHECK(spellLinks.size() == 1 && caster.Link(spellLinks[0]).ok);
    POE_CHECK(caster.state.slots[0].gem.gemId == sp.bindingId);

    StarterTrial fallback;
    fallback.ctx.weapon.kind = SkyrimWeaponKind::NotAWeapon;
    const auto spark = fallback.Menu();
    POE_CHECK(spark.size() == 1 && spark[0].id == "gem.Spark" && fallback.Claim(spark[0]).ok);
    const auto equip = fallback.Menu(1);
    POE_CHECK(equip.size() == 1 && fallback.Link(equip[0]).ok);
    fallback.state.exileLevel = 2;
    POE_CHECK(!fallback.Menu().empty() && fallback.Menu().front().binding == "gem.Spark");
}

POE_TEST("Starter deferred past first level, no automatic refill after sale, stale or unavailable actions do not grant")
{
    StarterTrial t;
    t.state.exileLevel = 11;
    const auto menu = t.Menu();
    POE_CHECK(menu.size() == 2);
    t.ctx.enabled = false;
    POE_CHECK(!t.Claim(menu[0]).ok);
    t.ctx.enabled = true;
    t.ctx.generation++;
    POE_CHECK(!t.Claim(menu[0]).ok);
    t.ctx.generation--;
    t.ctx.bowReady = false;
    POE_CHECK(t.Menu().empty());
    t.ctx.bowReady = true;
    t.bag.failReturn = 1;
    POE_CHECK(!t.Claim(menu[0]).ok && t.state.starterGrantedIds.empty() && t.bag.returns == 1);
    POE_CHECK(t.Claim(menu[0]).ok && NextStarterChoice(t.state) == 2);
    t.bag.items.clear();
    POE_CHECK(!t.Claim(menu[1]).ok && !t.Claim(menu[0]).ok);
    const auto second = t.Menu();
    POE_CHECK(second.size() == 1 && t.Claim(second[0]).ok && NextStarterChoice(t.state) == 0);
    POE_CHECK(t.bag.items.size() == 1);
    StarterTrial full;
    for (auto& slot : full.state.slots) slot.occupied = true;
    POE_CHECK(full.Menu().empty());
    full.state.slots[3] = { .slotIndex = 3, .occupied = true, .gem = Gem(kBowKey, 44, 1) };
    full.state.slots[3].gem.socketedGems.push_back(Gem("sup.Fork", 45));
    POE_CHECK(full.Menu().empty());
    full.state.slots[3].gem.socketedGems.clear();
    full.ctx.hasForm = [](std::string_view) { return false; };
    POE_CHECK(full.Menu().empty());
}

POE_TEST("STRT v2 restores claims before selection, between rewards and after linking; v1 never grants a top-up")
{
    const SaveGeneration gen1{ "poe2", 1, "0.5", "1234567890abcdef", "0.1.0" };
    StarterTrial t;
    const auto roundTrip = [&] {
        Snapshot save;
        save.state = t.state;
        for (const auto& [uid, item] : t.bag.items) save.tracked.push_back({ {20, uid}, false, item });
        auto batch = WriteBowSave(save, gen1);
        POE_CHECK(batch.complete && DecideSave(batch, false, gen1).disposition == SaveDisposition::Normal);
        const auto strt = std::ranges::find(batch.records, kRecordStarter, &RawSaveRecord::type);
        const auto core = std::ranges::find(batch.records, kRecordCore, &RawSaveRecord::type);
        POE_CHECK(strt != batch.records.end() && core != batch.records.end());
        SkyrimPoE::Runtime::PersistentState restored;
        POE_CHECK(ReadCoreRecord(*core, restored));
        POE_CHECK(ReadStarterRecord(*strt, restored.starterGrantedIds, &restored.starterInstances));
        POE_CHECK(restored.starterGrantedIds == t.state.starterGrantedIds && restored.starterInstances == t.state.starterInstances);
        POE_CHECK(NextStarterChoice(restored) == NextStarterChoice(t.state));
        if (strt->version == 2) {
            strt->bytes.pop_back();
            POE_CHECK(DecideSave(batch, false, gen1).disposition == SaveDisposition::Preserve);
        }
    };
    roundTrip();
    const auto menu = t.Menu();
    POE_CHECK(!menu.empty() && t.Claim(menu[0]).ok);
    roundTrip();
    const auto links = t.Menu(1);
    POE_CHECK(!links.empty() && t.Link(links[0]).ok);
    t.state.exileLevel = 2;
    roundTrip();
    const auto second = t.Menu();
    POE_CHECK(!second.empty() && t.Claim(second[0]).ok);
    roundTrip();
    auto broken = t.state;
    broken.starterInstances[1] = broken.starterInstances[0];
    POE_CHECK(!ValidStarterSequence(broken));
    broken = t.state;
    broken.exileLevel = 1;
    POE_CHECK(!ValidStarterSequence(broken));
    broken = t.state;
    broken.starterGrantedIds[1] = "gem.Spark";
    POE_CHECK(!ValidStarterSequence(broken));
    t.state.starterGrantedIds = { "future.Unknown" };
    t.state.starterInstances.clear();
    POE_CHECK(t.Menu().empty() && NextStarterChoice(t.state) == 0);
    roundTrip();
}

POE_TEST("Bow comparison uses live 0.5 support math, exchanges tracked and plain gems without minting copies")
{
    BowEdit edit;
    const auto menu = edit.Menu();
    POE_CHECK(!menu.revision.empty() && menu.current == 0);
    POE_CHECK(menu.options[0].arrows == 1 && menu.options[0].pierces == 0);
    POE_CHECK(menu.options[1].arrows == 3 && menu.options[1].pierces == 0);
    POE_CHECK_NEAR(menu.options[1].first, 0.52, 1e-6);
    POE_CHECK_NEAR(menu.options[2].first, 1.00, 1e-6);
    POE_CHECK_NEAR(menu.options[2].afterPierce, 0.80, 1e-6);
    POE_CHECK(menu.options[3].arrows == 3 && menu.options[3].pierces == 1);
    POE_CHECK_NEAR(menu.options[3].afterPierce, 0.416, 1e-6);
    POE_CHECK(edit.Apply(1).ok);
    POE_CHECK(!edit.Apply(1, menu.revision).ok && !edit.Apply(1).ok);
    POE_CHECK(edit.inv.takes == 1 && edit.nextId == 1000);
    POE_CHECK(edit.Apply(2).ok && edit.Menu().current == 2);
    POE_CHECK(edit.slots[0].gem.socketedGems[0].instanceId == 12);
    POE_CHECK(edit.Apply(3).ok && edit.inv.items.empty());
    POE_CHECK(edit.slots[0].gem.socketedGems[1].instanceId == 999);
    POE_CHECK(edit.Apply(0).ok && edit.inv.items.size() == 2);
    POE_CHECK(edit.nextId == 1000 && edit.slots[0].gem.socketedGems.empty());
}

POE_TEST("Bow edit rejects stale source, binding, generation, other root, missing gem, family and capacity")
{
    BowEdit edit;
    auto& slot = edit.slots[0];
    const auto quoted = edit.Menu().revision;
    POE_CHECK(!edit.Apply(2, CompareBowSupports(slot, edit.Bag(), BowPack(), nullptr, 18).revision).ok);
    ++slot.gem.instanceId;
    POE_CHECK(!edit.Apply(1, quoted).ok);
    --slot.gem.instanceId;
    edit.inv.items[2].instanceId++;
    POE_CHECK(!edit.Apply(2, quoted).ok);
    edit.inv.items.erase(2);
    POE_CHECK(!edit.Apply(3).ok && !edit.Menu().options[2].reason.empty());
    slot.gem.gemId = "gem.IceShot";
    POE_CHECK(!edit.Apply(1, quoted).ok && edit.Menu().revision.empty());
    slot.gem.gemId = kBowKey;
    slot.gem.socketedGems = { Gem(kBowSupports[0], 93), Gem(kBowSupports[0], 94) };
    POE_CHECK(edit.Menu().revision.empty() && !edit.Apply(0).ok);
    slot.gem.socketedGems = { Gem("sup.Multishot2", 83) };
    POE_CHECK(!edit.Apply(1).ok);
    slot.gem.socketedGems = { Gem("sup.Fork", 81), Gem("sup.Chain1", 82) };
    POE_CHECK(!edit.Apply(1).ok && !edit.Apply(9).ok);
    POE_CHECK(edit.inv.takes == 0 && edit.inv.returns == 0);
    slot.gem.socketedGems.pop_back();
    POE_CHECK(edit.Apply(1).ok && edit.Apply(0).ok);
    POE_CHECK(slot.gem.socketedGems.size() == 1 && slot.gem.socketedGems.front().instanceId == 81);
}

POE_TEST("Bow support rollback keeps every instance in exactly one place on interrupted additions or returns")
{
    BowEdit edit;
    auto& children = edit.slots[0].gem.socketedGems;
    edit.inv.failTake = 2;
    POE_CHECK(!edit.Apply(3).ok && children.empty());
    POE_CHECK(edit.inv.items.size() == 2 && edit.nextId == 1000);
    POE_CHECK(edit.Apply(1).ok && children.front().instanceId == 999);
    edit.inv.failTake = edit.inv.takes + 1;
    POE_CHECK(!edit.Apply(2).ok && children.front().instanceId == 999);
    POE_CHECK(edit.inv.items.size() == 1 && edit.Apply(3).ok);
    edit.inv.failReturn = edit.inv.returns + 2;
    POE_CHECK(!edit.Apply(0).ok && edit.inv.items.empty());
    POE_CHECK(children.size() == 2 && children[0].instanceId == 999 && children[1].instanceId == 12);
    edit.inv.failReturn = edit.inv.returns + 2;
    edit.inv.failTake = edit.inv.takes + 1;
    const auto partial = edit.Apply(0);
    POE_CHECK(!partial.ok && partial.partialSlotMutation);
    POE_CHECK(children.size() == 1 && children.front().instanceId == 999);
    POE_CHECK(edit.inv.items.size() == 1 && edit.inv.items.begin()->second.instanceId == 12);
}

POE_TEST("Bow exchange recovers from a failed removal callback and preserves progress if recovery itself throws")
{
    BowEdit edit;
    POE_CHECK(edit.Apply(2).ok);
    edit.inv.throwTake = edit.inv.takes + 1;
    const auto failure = edit.Apply(1);
    POE_CHECK(!failure.ok && !failure.partialSlotMutation && edit.Menu().current == 2);
    POE_CHECK(edit.slots[0].gem.socketedGems.front().instanceId == 12);
    edit.inv.failTake = edit.inv.takes + 1;
    edit.inv.throwTake = edit.inv.takes + 2;
    const auto partial = edit.Apply(1);
    POE_CHECK(!partial.ok && partial.partialSlotMutation && edit.Menu().current == 0);
    POE_CHECK(edit.inv.items.size() == 2);
}

POE_TEST("P4b5 aimed first arrow can engage a neutral actor but every secondary arrow protects the player and non-hostiles")
{
    POE_CHECK(!SuppressBowActorHit(BowFlightKind::Primary, false, false, false));
    for (const auto kind : { BowFlightKind::Volley, BowFlightKind::Pierce, BowFlightKind::Fork, BowFlightKind::Chain }) {
        POE_CHECK(SuppressBowActorHit(kind, true, true, false));
        POE_CHECK(SuppressBowActorHit(kind, false, false, false));
        POE_CHECK(SuppressBowActorHit(kind, false, true, true));
        POE_CHECK(!SuppressBowActorHit(kind, false, true, false));
    }
}

POE_TEST("P4b5 arrow exit uses impact direction and the crossed part of the actor bounds")
{
    using Vec = std::array<float, 3>;
    const Vec launch{0, 1, 0}, falling{0, 3, -4}, forward{1, 0, 0};
    const auto direction = BowImpactDirection(falling, forward, launch);
    POE_CHECK_NEAR(direction[1], 0.6, 1e-6);
    POE_CHECK_NEAR(direction[2], -0.8, 1e-6);
    POE_CHECK(BowImpactDirection({}, forward, launch) == forward);
    POE_CHECK(BowImpactDirection({}, {}, launch) == launch);
    POE_CHECK(BowImpactDirection({}, {}, {}) == Vec{});
    const Vec minimum{-20, -10, 0}, maximum{20, 10, 100};
    POE_CHECK_NEAR(BowExitDistance({-20, 0, 20}, forward, minimum, maximum), 40.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({10, 0, 20}, forward, minimum, maximum), 10.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({20, 0, 20}, forward, minimum, maximum), 0.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({20, 10, 200}, forward, minimum, maximum), 0.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({-200, 0, 20}, forward, minimum, maximum, 10), 0.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({-22, 0, 20}, forward, minimum, maximum, 10), 42.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({0, 0, 80}, {0, 0, -1}, minimum, maximum), 80.0, 1e-6);
}

POE_TEST("P4b5 pierce fork chain consume independent budgets and retain original projectile data")
{
    BowArrowFlight primary{ .power = 0.6f, .remainingPierce = 1, .remainingChain = 1, .pierceChancePct = 25.0, .canFork = true };
    primary.source.weaponDamage = 20.0f;
    const auto pierce = NextBowFlight(primary, 40, 99.0);
    POE_CHECK(pierce && pierce->kind == BowFlightKind::Pierce && pierce->piercedEnemies == 1 && !pierce->forked);
    POE_CHECK(pierce->remainingPierce == 0 && pierce->remainingChain == 1 && pierce->pierceChancePct == 25.0);
    POE_CHECK(!NextBowFlight(*pierce, 40, 0.0));
    const auto chance = NextBowFlight(*pierce, 50, 24.99);
    POE_CHECK(chance && chance->kind == BowFlightKind::Pierce && chance->pierceChancePct == 0.0);
    POE_CHECK(primary.piercedEnemies == 0 && pierce->piercedEnemies == 1 && chance->piercedEnemies == 2);
    const auto retry = RetryBowFlightPastActor(*chance, 50);
    POE_CHECK(retry && retry->piercedEnemies == 2);
    auto noFork = *chance;
    noFork.canFork = false;
    const auto continued = NextBowFlight(noFork, 60, 0.0);
    POE_CHECK(continued && continued->kind == BowFlightKind::Chain && continued->piercedEnemies == 2);
    const auto fork = NextBowFlight(*pierce, 50, 25.0);
    POE_CHECK(fork && fork->kind == BowFlightKind::Fork && fork->piercedEnemies == 0 && fork->forked && !fork->canFork);
    const auto chain = NextBowFlight(*fork, 60, 0.0);
    POE_CHECK(chain && chain->kind == BowFlightKind::Chain && chain->forked && chain->piercedEnemies == 0);
    POE_CHECK(chain->remainingChain == 0 && chain->power == primary.power && chain->source.weaponDamage == primary.source.weaponDamage);
    POE_CHECK((chain->alreadyHit == std::vector<std::uint32_t>{ 40, 50, 60 }));
    POE_CHECK(!NextBowFlight(*chain, 70, 0.0));
    POE_CHECK(primary.alreadyHit.empty() && primary.remainingPierce == 1);
}

POE_TEST("Passive projectile bonuses reach a linked bow shot and roll per hit, not once per arrow")
{
    PassiveStatTotals p;
    p.choiceRules = true;
    p.projectilePierceChancePct = 40.0;
    p.additionalProjectiles = 1.0;
    p.additionalProjectileChancePct = 50.0;
    p.bowExtraArrowChancePct = 100.0;
    p.bowExtraPierce = 1;
    p.additionalForkProjectileChancePct = 30.0;
    p.additionalChainChancePct = 100.0;
    const auto shotWith = [&](bool bolt, bool lightning, double roll) {
        BowShotSnapshot shot;
        shot.supports.additionalProjectiles = 2;
        shot.AddPassiveProjectiles(p, bolt, lightning, [roll] { return roll; });
        return shot;
    };
    const auto bow = shotWith(false, false, 0.49);
    POE_CHECK(bow.supports.additionalProjectiles == 4 && shotWith(false, false, 0.5).supports.additionalProjectiles == 5);
    POE_CHECK(bow.supports.pierceCount == 1 && bow.supports.chainCount == 0);
    POE_CHECK(bow.pierceEachHitPct == 40.0 && bow.extraForkChancePct == 30.0);
    const auto bolt = shotWith(true, true, 0.49);
    POE_CHECK(bolt.supports.additionalProjectiles == 3 && bolt.supports.pierceCount == 0 && bolt.supports.chainCount == 1);

    // 0.5 비교판은 활 전용 패시브만 받는다.
    p.choiceRules = false;
    const auto old = shotWith(false, true, 0.0);
    POE_CHECK(old.supports.additionalProjectiles == 3 && old.supports.pierceCount == 1 && old.supports.chainCount == 0);
    POE_CHECK(old.pierceEachHitPct == 0.0 && old.extraForkChancePct == 0.0);

    // 패시브의 확률은 맞을 때마다 다시 굴린다. 보조의 확률(50%)은 한 번 쓰면 사라진다.
    BowArrowFlight flight{ .pierceChancePct = 50.0, .pierceEachHitPct = 40.0 };
    POE_CHECK(!NextBowFlight(flight, 1, 70.0));  // 1 - 0.5 * 0.6 = 70%
    auto next = NextBowFlight(flight, 1, 69.99);
    for (std::uint32_t enemy = 2; enemy < 6; ++enemy) {
        POE_CHECK(next && next->kind == BowFlightKind::Pierce && next->piercedEnemies == enemy - 1);
        POE_CHECK(!NextBowFlight(*next, enemy, 40.0));
        next = NextBowFlight(*next, enemy, 39.99);
    }
}

POE_TEST("Support and passive area for bow effects add up before the root")
{
    StatSnapshot stats;
    stats.gemGeneration = 1;
    stats.poe2Passives = stats.passiveAilments.choiceRules = true;
    stats.globalAreaIncPct = 30.0;
    stats.attackOnlyAreaIncPct = 20.0;
    NativeAttackAugmentStats supports;
    POE_CHECK_NEAR(supports.AttackRadiusMultiplier(stats), std::sqrt(1.5), 1e-9);
    supports.areaIncPct = 50.0;
    supports.areaMoreMult = 0.8;
    POE_CHECK_NEAR(supports.AttackRadiusMultiplier(stats), std::sqrt(2.0 * 0.8), 1e-9);
}

POE_TEST("P4b5 a relaunch can pass an already hit body once without consuming another projectile support")
{
    for (const auto kind : {BowFlightKind::Primary, BowFlightKind::Volley, BowFlightKind::Pierce, BowFlightKind::Fork, BowFlightKind::Chain}) {
        BowArrowFlight flight{ .power = 0.6f, .remainingChain = 1, .alreadyHit = {42}, .kind = kind };
        POE_CHECK(!RetryBowFlightPastActor(flight, 90));
        const auto retry = RetryBowFlightPastActor(flight, 42);
        if (kind == BowFlightKind::Primary || kind == BowFlightKind::Volley) {
            POE_CHECK(!retry);
            continue;
        }
        POE_CHECK(retry && retry->kind == kind && retry->power == flight.power);
        POE_CHECK(retry->remainingChain == flight.remainingChain && retry->alreadyHit == flight.alreadyHit);
        POE_CHECK(!RetryBowFlightPastActor(*retry, 42));
        const auto next = NextBowFlight(*retry, 90, 100.0);
        POE_CHECK(next && !next->retriedBody && next->remainingChain == 0);
        POE_CHECK(RetryBowFlightPastActor(*next, 90));
    }
}

POE_TEST("P4b5 bow release routes native and S7 roots with equipment and requirements")
{
    POE_CHECK(ParseAttackBindingId(kBowKey) == NativeAttackKind::BowShot);
    POE_CHECK(FormatAttackBindingId(NativeAttackKind::BowShot) == kBowKey);
    POE_CHECK(IsNativeAttackId(kBowKey) && IsNativeBindingId(kBowKey) && !IsNativeSpellId(kBowKey));
    POE_CHECK(!IsNativeAttackId("attack:bow") && !IsNativeAttackId("attack:Bow "));
    const std::unordered_set<std::string> expectedTypes{ "Attack", "RangedAttack", "Projectile", "Bow" };
    POE_CHECK(InferNativeAttackSkillTypes(NativeAttackKind::BowShot) == expectedTypes);

    constexpr auto release = SkillInputSlot::BowRelease;
    SkyrimPoE::Runtime::PersistentState state;
    auto& slots = state.slots;
    slots[0] = { .slotIndex = 0, .occupied = true, .gem = Gem(kBowKey, 1, 2) };
    auto resolved = ResolveInput(state.inputAssignments, slots, release, { SkyrimWeaponKind::Bow }, {}, BowPack());
    POE_CHECK(resolved.source == InputSource::Default && resolved.slotIndex == 0);
    constexpr std::array<std::string_view, 4> roots{ kBowKey, "gem.LightningArrow", "gem.IceShot", "gem.PoisonBurstArrow" };
    for (const auto root : roots) {
        slots[1] = { .slotIndex = 1, .occupied = true, .gem = Gem(root, 2, 2) };
        for (std::size_t i = 0; i < kSkillInputCount; ++i) {
            const auto input = static_cast<SkillInputSlot>(i);
            POE_CHECK(CanAssignGemToInput(input, root, &BowPack()) == (input == release || IsComboInput(input)));
        }
        POE_CHECK(AssignInput(state.inputAssignments, slots, release, 1, {}, &BowPack()).ok);
        resolved = ResolveInput(state.inputAssignments, slots, release, { SkyrimWeaponKind::Bow }, {}, BowPack());
        POE_CHECK(resolved.source == InputSource::Assigned && resolved.slotIndex == 1);
        POE_CHECK(resolved.disabledReason == InputDisabledReason::None && resolved.gemId == root);
        for (const auto wrong : { SkyrimWeaponKind::NotAWeapon, SkyrimWeaponKind::OneHandSword, SkyrimWeaponKind::Crossbow }) {
            resolved = ResolveInput(state.inputAssignments, slots, release, { wrong }, {}, BowPack());
            POE_CHECK(resolved.disabledReason == InputDisabledReason::WeaponMismatch);
        }
        resolved = ResolveInput(state.inputAssignments, slots, release, { SkyrimWeaponKind::Bow },
            [](const SkillSlot&) { return InputReadiness::RequirementNotMet; }, BowPack());
        POE_CHECK(resolved.disabledReason == InputDisabledReason::RequirementNotMet);
    }
}

POE_TEST("P4b5 CORE v4 persists a bow release root and rejects corrupt or misplaced bows")
{
    const SaveGeneration gen1{ "poe2", 1, "0.5", "1234567890abcdef", "0.1.0" };
    const SaveGeneration gen0{ "poe1", 0, "3.30", "1234567890abcdef", "0.1.0" };
    Snapshot save;
    save.state.tree.generation = 1;
    auto& slot = save.state.slots[2];
    slot = { .slotIndex = 2, .occupied = true, .gem = Gem(kBowKey, 1, 2) };
    slot.gem.socketedGems.push_back(Gem("sup.Fork", 2));
    POE_CHECK(AssignInput(save.state.inputAssignments, save.state.slots, SkillInputSlot::BowRelease, 2).ok);
    auto batch = WriteBowSave(save, gen1);
    POE_CHECK(batch.complete && DecideSave(batch, false, gen1).disposition == SaveDisposition::Normal);
    auto core = std::ranges::find(batch.records, kRecordCore, &RawSaveRecord::type);
    POE_CHECK(core != batch.records.end() && core->version == kCoreVersion);
    SkyrimPoE::Runtime::PersistentState restored;
    POE_CHECK(ReadCoreRecord(*core, restored));
    POE_CHECK(restored.slots[2].gem.gemId == kBowKey && restored.slots[2].gem.socketedGems[0].gemId == "sup.Fork");
    POE_CHECK(restored.inputAssignments == save.state.inputAssignments && SanitizeInputAssignments(restored).empty());
    const auto key = std::ranges::search(core->bytes, kBowKey);
    POE_CHECK(!key.empty());
    *std::prev(key.end()) = 'W';
    POE_CHECK(!ReadCoreRecord(*core, restored));
    POE_CHECK(DecideSave(batch, false, gen1).disposition == SaveDisposition::Preserve);
    slot.gem.socketedGems.clear();
    POE_CHECK(!WriteBowSave(save, gen0).complete);
    slot.gem.level = 0;
    POE_CHECK(!WriteBowSave(save, gen1).complete);
    slot.gem = Gem("gem.CastOnCriticalStrike", 1, 2);
    slot.gem.socketedGems.push_back(Gem(kBowKey, 2));
    POE_CHECK(!WriteBowSave(save, gen1).complete);
    slot = {};
    save.tracked.push_back({ { 0x14, 1 }, false, Gem(kBowKey, 2) });
    POE_CHECK(!WriteBowSave(save, gen1).complete);
}

POE_TEST("P4b5 bow support compatibility and application distinguish elemental effect damage")
{
    SkillSlot slot{ .occupied = true, .gem = Gem(kBowKey, 1, 5) };
    for (const auto support : { "sup.Brutality1", "sup.Multishot1", "sup.Fork", "sup.Pierce1",
             "sup.Chain1", "sup.PinpointCritical", "sup.ColdPenetration" }) {
        POE_CHECK(GemTransaction::EvaluateSupportForSlot(slot, support, BowPack(), 1, true).ok);
    }
    POE_CHECK(!GemTransaction::EvaluateSupportForSlot(slot, "sup.HeavySwing", BowPack(), 1, true).ok);
    slot.gem.socketedGems = { Gem("sup.Brutality1", 2), Gem("sup.Multishot1", 3), Gem("sup.Chain1", 4),
        Gem("sup.Fork", 5), Gem("sup.Pierce1", 6) };
    auto augment = ComputeNativeAttackAugment(slot, BowPack(), 1);
    POE_CHECK(std::ranges::all_of(augment.supportRows, &NativeSupportEvalRow::applied));
    POE_CHECK(augment.additionalProjectiles == 2 && augment.chainCount == 1 && augment.forkEnabled);
    POE_CHECK(augment.pierceCount == 1 && augment.pierceChancePct == 0.0);
    POE_CHECK(augment.dealNoElemental && augment.dealNoChaos);
    POE_CHECK(ComputeNativeAttackAugment(slot, BowPack(), 0).supportRows.empty());
    slot.gem.socketedGems = { Gem("sup.ColdPenetration", 2), Gem("sup.PinpointCritical", 3) };
    augment = ComputeNativeAttackAugment(slot, BowPack(), 1);
    POE_CHECK(!augment.supportRows[0].applied && !augment.supportRows[0].reason.empty());
    POE_CHECK(!augment.supportRows[1].applied && !augment.supportRows[1].reason.empty());
    POE_CHECK(augment.critChanceMult == 1.0 && augment.critBonusMult == 1.0);
    slot.gem.gemId = "gem.IceShot";
    augment = ComputeNativeAttackAugment(slot, BowPack(), 1);
    POE_CHECK(augment.supportRows[0].applied && augment.penetrationPct[static_cast<std::size_t>(DamageType::Cold)] > 0.0);
    POE_CHECK(augment.supportRows[1].applied && augment.critChanceMult > 1.0 && augment.critBonusMult < 1.0);
    slot.gem.gemId = "gem.LightningArrow";
    POE_CHECK(!ComputeNativeAttackAugment(slot, BowPack(), 1).supportRows[0].applied);
    slot.gem.socketedGems = { Gem("sup.Chain1", 2), Gem("sup.Chain1", 3) };
    const auto once = ComputeNativeAttackAugment(slot, BowPack());
    POE_CHECK(once.chainCount == 1 && once.supportRows[0].applied && !once.supportRows[1].applied);
    POE_CHECK(once.costMult == BowPack().FindGem("sup.Chain1", 1)->GetLevel(1)->costMultiplier);
    const auto disabled = ComputeNativeAttackAugment(slot, BowPack(), 1, [](std::string_view) { return false; });
    POE_CHECK(disabled.chainCount == 0 && disabled.hitDamageMult == 1.0 && disabled.costMult == 1.0);
    const auto* iceLevel = BowPack().FindGem("gem.IceShot", 1)->GetLevel(kMaxGemLevel);
    POE_CHECK(iceLevel && iceLevel->reqDex > 0);
    StatSnapshot requirements;
    requirements.exileLevel = iceLevel->levelRequirement;
    requirements.str = iceLevel->reqStr;
    requirements.intel = iceLevel->reqInt;
    requirements.dex = iceLevel->reqDex;
    POE_CHECK(MeetsGemRequirements(*iceLevel, requirements));
    --requirements.dex;
    POE_CHECK(!MeetsGemRequirements(*iceLevel, requirements));
}

POE_TEST("P4b5 linked bow critical uses the attack snapshot with and without Pinpoint Critical")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.baseWeaponCritChancePct = 10.0;
    input.passives.poe2 = true;
    input.passives.incAttackCritChancePct = 30.0;
    input.passives.attackCritBonusIncPct = 25.0;
    input.passives.fullLifeCritBonusMult = 1.2;
    input.passives.weapons[static_cast<std::size_t>(PassiveWeapon::TwoHand)].critChanceIncPct = 20.0;
    auto& main = input.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
    main.isWeapon = main.isTwoHanded = true;
    input.mainWeaponTag = "Bow";
    auto& slot = input.slots[0];
    slot = { .occupied = true, .gem = Gem("gem.IceShot", 1, 1) };
    Layer2Input combat;
    combat.charges = { 3, 3, 3 };  // PoE2 충전은 들고만 있으면 효과가 없다
    combat.fullLife = true;
    Config config;
    config.enforceGemRequirements = false;
    StatEngine engine;
    engine.SetLayer1(input);
    engine.SetLayer2(combat);
    POE_CHECK(engine.RebuildIfDirty(BowPack(), config));
    BowShotSnapshot shot;
    shot.stats = engine.GetSnapshot();
    POE_CHECK(!ResolveBowCriticalHit(shot, 0.0).critical);
    POE_CHECK(BowImpactCritical(shot, true).critical && BowImpactCritical(shot, true).damageMult == 1.0);
    shot.gemStats = ResolveBowGemStats(BowPack(), slot.gem.gemId, 1);
    const auto& skill = shot.stats->slotStats[0];
    const double chance = skill.EffectiveCritChancePct();
    const double bonus = skill.EffectiveCritDamageBonusPct();
    POE_CHECK_NEAR(chance, 15.0, 1e-6);
    POE_CHECK_NEAR(shot.stats->bowBaseCritChancePct, chance, 1e-6);
    POE_CHECK_NEAR(shot.stats->bowCritBonusPct, bonus, 1e-6);
    const auto normalCrit = ResolveBowCriticalHit(shot, chance - 0.01);
    POE_CHECK(normalCrit.critical && !ResolveBowCriticalHit(shot, chance).critical);
    POE_CHECK_NEAR(normalCrit.damageMult, 1.0 + bonus / 100.0, 1e-6);
    for (const auto root : { "gem.LightningArrow", "gem.IceShot", "gem.PoisonBurstArrow" }) {
        slot.gem.gemId = root;
        shot.gemStats = ResolveBowGemStats(BowPack(), slot.gem.gemId, 1);
        slot.gem.socketedGems = { Gem("sup.PinpointCritical", 2) };
        shot.supports = ComputeNativeAttackAugment(slot, BowPack());
        const double boostedChance = chance * 1.6;
        const auto crit = ResolveBowCriticalHit(shot, boostedChance - 0.01);
        POE_CHECK(crit.critical);
        POE_CHECK_NEAR(crit.damageMult, 1.0 + bonus * 0.7 / 100.0, 1e-6);
        shot.criticalHit = crit;
        POE_CHECK(BowImpactCritical(shot, true).critical && BowImpactCritical(shot, true).damageMult == 1.0);
        POE_CHECK(BowImpactCritical(shot, false).critical && BowImpactCritical(shot, false).damageMult == crit.damageMult);
        const auto ordinary = ResolveBowCriticalHit(shot, boostedChance);
        POE_CHECK(!ordinary.critical && ordinary.damageMult == 1.0);
    }

    input.passives.resoluteTechnique = true;
    engine.SetLayer1(input);
    POE_CHECK(engine.RebuildIfDirty(BowPack(), config));
    shot.stats = engine.GetSnapshot();
    const auto noCrit = ResolveBowCriticalHit(shot, 0.0);
    POE_CHECK(!noCrit.critical && noCrit.damageMult == 1.0);
}

POE_TEST("Hailstorm uses crossbow and two-hand critical bonuses exactly once")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.baseWeaponCritChancePct = 10.0;
    input.passives.poe2 = true;
    input.passives.choiceRules = true;
    input.mainWeaponTag = "Crossbow";
    auto& hand = input.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
    hand.isWeapon = hand.isTwoHanded = true;
    StatEngine engine;
    const auto readStats = [&] {
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(BowPack(), Config{}));
        return engine.GetSnapshot();
    };
    const auto base = readStats();
    input.passives.weapons[static_cast<std::size_t>(PassiveWeapon::TwoHand)].critBonusIncPct = 20;
    input.passives.weapons[static_cast<std::size_t>(PassiveWeapon::Bow)].critBonusIncPct = 90;
    input.passives.weapons[static_cast<std::size_t>(PassiveWeapon::Crossbow)].critBonusIncPct = 15;
    auto stats = readStats();
    POE_CHECK(base->bowCritBonusPct > 0);
    POE_CHECK_NEAR(stats->bowCritBonusPct, base->bowCritBonusPct * 1.35, 1e-6);
    BowShotSnapshot shot;
    shot.stats = stats;
    shot.gemStats = BowGemStats{.effect = BowGemEffect::Hailstorm, .effectElementFraction = 0.8};
    shot.weaponHit.byType = {0.75, 0.25};
    POE_CHECK(!ResolveBowCriticalHit(shot, 15).critical && ResolveBowCriticalHit(shot, 15, 1).critical);
    const auto packet = BowSecondaryHitPacket(*shot.gemStats, 100, {}, shot.weaponHit);
    POE_CHECK(packet.byType[static_cast<std::size_t>(DamageType::Physical)].Average() == 15);
    POE_CHECK(packet.byType[static_cast<std::size_t>(DamageType::Cold)].Average() == 60);
    POE_CHECK(packet.byType[static_cast<std::size_t>(DamageType::Fire)].Average() == 25);
}
