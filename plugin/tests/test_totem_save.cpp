#include "test_harness.h"

#include "core/TotemSave.h"
#include "core/SaveGeneration.h"
#include "core/Types.h"

#include <bit>
#include <limits>

namespace
{
    using namespace SkyrimPoE::Core;

    constexpr std::uint32_t kActor = 0xFF000123;
    constexpr std::uint32_t kCleanup = 0xFF000456;
    constexpr std::uint32_t kCell = 0x101;
    constexpr std::uint32_t kLinkedSpell = 0x01001600;
    constexpr auto Identity = [](std::uint32_t id, std::uint32_t& result) {
        result = id;
        return true;
    };

    TotemWorldSave ExampleTotemWorld()
    {
        TotemPassives p{};
        p.enabled = true;
        p.extraLimit = 1;
        p.deathDelay = 6;
        TotemPlacement req{};
        req.validGround = true;
        req.owner = 0x14;
        req.ownerMaxLife = 400;
        req.mana = 10;
        req.position = { 1, -2, 3 };
        req.source = kLinkedSpell;
        req.power = 2;
        req.endurance = 1;
        req.kind = TotemKind::Spell;
        TotemState state;
        auto plan = state.Prepare(p, req);
        POE_CHECK(plan);
        const auto caster = state.Commit(plan->token, p, req, true);
        POE_CHECK(caster && state.Fire(p, caster, 0, true));
        req.source = 0;
        req.kind = TotemKind::Artillery;
        plan = state.Prepare(p, req);
        POE_CHECK(plan);
        const auto second = state.Commit(plan->token, p, req, true);
        POE_CHECK(second && state.Hit(p, second, 200, DamageType::Physical) == 100);
        state.Advance(p, 0.25);
        p.doubled = p.freePlacement = p.reserve = true;
        state.Reconcile(p, 150);
        TotemWorldSave world{};
        world.state = state.Save();
        world.cells[0] = world.cells[1] = kCell;
        world.refs[0] = kActor;
        world.pending.push_back(kCleanup);
        world.selection = 7;
        return world;
    }

    POE_TEST("TTMS: active, last stand, paid charges, selection and deletion backlog round trip")
    {
        const auto world = ExampleTotemWorld();
        const auto record = WriteTotemRecord(world);
        POE_CHECK(record && record->type == kRecordTotems && record->version == 1);
        SaveRecordBatch batch{ { *record } };
        TotemWorldSave loaded;
        POE_CHECK(ReadTotemRecord(batch, true, Identity, loaded));
        POE_CHECK(WriteTotemRecord(loaded) == record);
        POE_CHECK(loaded.state.count == 2 && loaded.selection == 7 && loaded.state.recentSeconds == 3.75);
        const auto& cast = loaded.state.entries[0];
        POE_CHECK(cast.mana == 24 && cast.life == 100 && cast.age == 0.25 && cast.cooldown == 0.75);
        POE_CHECK(cast.paidPower == 2 && cast.paidEndurance == 1 && cast.spirit == 75 && cast.placementMana == 10);
        POE_CHECK(cast.source == kLinkedSpell && cast.position.y == -2 && loaded.refs[0] == kActor);
        POE_CHECK(!loaded.refs[1] && loaded.state.entries[1].grace == 5.75 && loaded.state.entries[1].remaining == 7.75);
        POE_CHECK(loaded.pending == world.pending);
        POE_CHECK(!ReadTotemRecord(batch, false, Identity, loaded) && !loaded.state.count);
        POE_CHECK(ReadTotemRecord({}, false, {}, loaded) && loaded.selection == 0);
        POE_CHECK(ReadTotemRecord({}, true, {}, loaded) && loaded.pending.empty());
        POE_CHECK(WriteTotemRecord({}).has_value());
    }

    POE_TEST("TTMS: each kind remains writable after Bond changes, during paid cooldown, grace and retirement")
    {
        for (unsigned i = 0; i < static_cast<unsigned>(TotemKind::Count); ++i) {
            for (const bool freeAtPlacement : {false, true}) {
                TotemPassives p{};
                p.enabled = true;
                p.doubled = p.freePlacement = p.reserve = freeAtPlacement;
                p.durationPct = 30;
                p.deathDelay = 6;
                TotemPlacement req{};
                req.kind = static_cast<TotemKind>(i);
                req.validGround = true;
                req.owner = 0x14;
                req.source = kLinkedSpell;
                req.ownerMaxLife = 400;
                req.freeSpirit = 75;
                req.mana = freeAtPlacement ? 0 : 10;
                req.power = freeAtPlacement ? 0 : 2;
                req.endurance = freeAtPlacement ? 0 : 3;
                TotemState state;
                const auto plan = state.Prepare(p, req);
                POE_CHECK(plan);
                const auto id = state.Commit(plan->token, p, req, true);
                POE_CHECK(id && state.Fire(p, id, 0, true));
                const auto check = [&](bool alive) {
                    TotemWorldSave world{};
                    world.selection = static_cast<std::uint8_t>(i + 1);
                    world.state = state.Save();
                    if (world.state.count) {
                        world.cells[0] = kCell;
                        const auto& e = world.state.entries[0];
                        POE_CHECK(e.Alive() == alive && e.mana == 24);
                        POE_CHECK(e.placementMana == (freeAtPlacement ? 0 : 10));
                        POE_CHECK(e.spirit == (p.Bond() ? 75u : 0u));
                    }
                    if (alive) world.refs[0] = kActor;
                    else world.pending.push_back(kActor);
                    const auto record = WriteTotemRecord(world);
                    POE_CHECK(record);
                    TotemWorldSave decoded;
                    POE_CHECK(ReadTotemRecord({{*record}}, true, Identity, decoded));
                    POE_CHECK(WriteTotemRecord(decoded) == record);
                };
                check(true);
                p.doubled = p.freePlacement = p.reserve = !freeAtPlacement;
                state.Reconcile(p, 75);
                state.Advance(p, 0.25);
                check(true);
                POE_CHECK(state.Hit(p, id, 1000, DamageType::Physical) == 100);
                POE_CHECK(state.Find(id) && state.Find(id)->grace == 6);
                check(false);
                state.Advance(p, 6);
                POE_CHECK(!state.Find(id) && state.ReservedSpirit() == 0);
                check(false);
            }
        }
    }

    POE_TEST("TTMS: reject malformed records, duplicate actors, invalid state and damaged co-save")
    {
        auto world = ExampleTotemWorld();
        auto record = WriteTotemRecord(world).value();
        TotemWorldSave loaded;
        POE_CHECK(!ReadTotemRecord({ { record, record } }, true, Identity, loaded));
        POE_CHECK(!ReadTotemRecord({ { record }, false }, true, Identity, loaded));
        ++record.version;
        POE_CHECK(!ReadTotemRecord({ { record } }, true, Identity, loaded));
        --record.version;
        record.bytes[3] ^= 1;
        POE_CHECK(!ReadTotemRecord({ { record } }, true, Identity, loaded));
        record.bytes[3] ^= 1;
        record.bytes.resize(record.bytes.size() - 4);
        record.bytes.push_back(0);
        const auto crc = std::bit_cast<std::array<std::uint8_t, 4>>(SaveRecordCrc32(record.bytes));
        record.bytes.insert(record.bytes.end(), crc.begin(), crc.end());
        POE_CHECK(!ReadTotemRecord({ { record } }, true, Identity, loaded));
        for (std::size_t n = record.bytes.size(); n > 0; --n) {
            record.bytes.pop_back();
            POE_CHECK(!ReadTotemRecord({ { record } }, true, Identity, loaded));
        }
        world.selection = 8;
        POE_CHECK(!WriteTotemRecord(world));
        world.selection = 1;
        world.pending[0] = kActor;
        POE_CHECK(!WriteTotemRecord(world));
        world.pending[0] = 0x14;
        POE_CHECK(!WriteTotemRecord(world));
        world.pending.clear();
        world.refs[1] = kCleanup;
        POE_CHECK(!WriteTotemRecord(world));
        world.refs[1] = 0;
        world.refs[0] = 0;
        POE_CHECK(!WriteTotemRecord(world));
        world.refs[0] = kActor;
        world.state.entries[0].paidPower = 0;
        POE_CHECK(!WriteTotemRecord(world));
        world.state.entries[0].paidPower = 2;
        world.state.entries[0].remaining = std::numeric_limits<double>::infinity();
        POE_CHECK(!WriteTotemRecord(world));
        world.state.count = static_cast<std::uint32_t>(kMaxTotems) + 1;
        POE_CHECK(!WriteTotemRecord(world));
    }

    POE_TEST("TTMS: remapping drops lost actors without reserving them and never deletes a reused live form")
    {
        const SaveRecordBatch batch{ { WriteTotemRecord(ExampleTotemWorld()).value() } };
        TotemWorldSave loaded;
        auto missing = [](std::uint32_t absent) {
            return [absent](std::uint32_t id, std::uint32_t& out) {
                out = id == 0x14 ? id : id + 0x100;
                return id != absent;
            };
        };
        POE_CHECK(ReadTotemRecord(batch, true, missing(kCleanup), loaded));
        POE_CHECK(loaded.state.count == 2 && loaded.refs[0] == kActor + 0x100 && loaded.pending.empty());
        POE_CHECK(loaded.cells[0] == kCell + 0x100 && loaded.state.entries[0].source == kLinkedSpell + 0x100);
        POE_CHECK(ReadTotemRecord(batch, true, missing(kActor), loaded));
        POE_CHECK(loaded.state.count == 1 && !loaded.refs[0] && loaded.state.entries[0].life == 0);
        POE_CHECK(loaded.pending.size() == 1 && loaded.pending[0] == kCleanup + 0x100);
        POE_CHECK(ReadTotemRecord(batch, true, missing(kLinkedSpell), loaded));
        POE_CHECK(loaded.state.count == 1 && loaded.pending.size() == 2 && loaded.pending[0] == kActor + 0x100);
        POE_CHECK(ReadTotemRecord(batch, true, missing(kCell), loaded));
        POE_CHECK(loaded.state.count == 0 && loaded.pending.size() == 2);
        const auto collide = [](std::uint32_t id, std::uint32_t& out) {
            out = id == kCleanup ? kActor : id;
            return true;
        };
        POE_CHECK(!ReadTotemRecord(batch, true, collide, loaded) && loaded.pending.empty() && !loaded.state.count);
    }

    POE_TEST("TTMS: delayed actor reserves spirit, grants no bonuses, and rebinds the original slot")
    {
        auto world = ExampleTotemWorld();
        TotemPassives p{};
        p.enabled = p.reserve = p.doubled = p.freePlacement = p.embankments = true;
        p.deathDelay = 6;
        p.whilePresent.lifeRegenPct = 5;
        p.recentSpeedPct = 8;
        std::array<TotemReference, kMaxTotems> refs{};
        refs[0] = TotemReference::Loading;
        const auto original = WriteTotemRecord(world);
        for (const auto time : {0.0, 0.25, 0.9999}) {
            auto wait = PlanTotemLoad(world, refs, time);
            POE_CHECK(wait.claims.restoring && wait.claims.count == 2);
            POE_CHECK(wait.claims.Reconcile(p, 150) == 150 && wait.claims.ReservedSpirit(p) == 150);
            POE_CHECK(wait.claims.Bonuses(p) == TotemOwnerBonuses{});
            POE_CHECK(wait.claims.Reconcile(p, 75) == 150 && wait.claims.ReservedSpirit(p) == 75);
        }
        refs[0] = TotemReference::Ready;
        const auto loaded = PlanTotemLoad(world, refs, 0.75);
        POE_CHECK(!loaded.claims.restoring && loaded.candidates.count == 2);
        POE_CHECK(loaded.original[0] == 0 && loaded.original[1] == 1);
        TotemState active;
        POE_CHECK(active.Restore(loaded.candidates, p, 0x14, 150));
        POE_CHECK(active.ReservedSpirit() == 150 && active.Active()[0].mana == 24);
        POE_CHECK(active.Active()[0].cooldown == 0.75 && active.Active()[1].grace == 5.75);
        POE_CHECK(active.Presence({}, 1).Bonuses(p).lifeRegenPct == 5);
        POE_CHECK(WriteTotemRecord(world) == original);
    }

    POE_TEST("TTMS: timeout or wrong world cannot evict an older valid actor before spirit reconciliation")
    {
        auto world = ExampleTotemWorld();
        world.state.entries[1] = world.state.entries[0];
        ++world.state.entries[1].id;
        world.refs[1] = kActor + 1;
        POE_CHECK(WriteTotemRecord(world).has_value());
        TotemPassives p{};
        p.enabled = p.doubled = p.freePlacement = p.reserve = true;
        std::array<TotemReference, kMaxTotems> refs{};
        refs[1] = TotemReference::Loading;
        for (const auto elapsed : {1.0, 1.05, std::numeric_limits<double>::quiet_NaN()}) {
            const auto loaded = PlanTotemLoad(world, refs, elapsed);
            POE_CHECK(!loaded.claims.restoring && loaded.candidates.count == 1);
            TotemState active;
            POE_CHECK(active.Restore(loaded.candidates, p, 0x14, 75));
            POE_CHECK(active.ReservedSpirit() == 75 && world.refs[loaded.original[0]] == kActor);
        }
        refs[0] = TotemReference::Invalid;
        refs[1] = TotemReference::Ready;
        const auto one = PlanTotemLoad(world, refs, 0);
        POE_CHECK(one.candidates.count == 1 && one.original[0] == 1);
        refs[1] = TotemReference::Invalid;
        POE_CHECK(PlanTotemLoad(world, refs, 0).candidates.count == 0);
    }
}
