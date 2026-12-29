#include "test_harness.h"

#include "core/PassiveStatParser.h"
#include "core/DamageConversion.h"
#include "core/NativeBinding.h"
#include "core/TotemCommands.h"
#include "core/TotemSave.h"

#include <algorithm>
#include <cmath>
#include <limits>

using namespace SkyrimPoE::Core;

namespace
{
    std::uint64_t Place(TotemState& state, const TotemPassives& p,
                        TotemKind kind = TotemKind::Artillery, double budget = 300.0)
    {
        TotemPlacement r{};
        r.kind = kind;
        r.owner = 0x14;
        r.source = 0x951;
        r.position = {0, 80, 10};
        r.distanceMetres = 1.5;
        r.ownerMaxLife = 400;
        r.mana = 10;
        r.freeSpirit = budget - state.ReservedSpirit();
        r.endurance = 3;
        r.validGround = true;
        const auto plan = state.Prepare(p, r);
        if (!plan) return 0;
        return state.Commit(plan->token, p, r, true);
    }
}

POE_TEST("only direct releases reach the ready totems at launch")
{
    TotemState s;
    TotemCommands mailbox;
    TotemPassives p{};
    p.enabled = true;
    p.manual = true;
    p.extraLimit = 1;
    auto old = Place(s, p);
    POE_CHECK(old != 0);
    const TotemPosition from{0,0,0}, direction{0,0,10};
    POE_CHECK(!mailbox.Push(s, p, 0, from, direction));
    POE_CHECK(!mailbox.Push(s, p, 1, from, from));
    POE_CHECK(!mailbox.Push(s, p, 2, {std::numeric_limits<float>::quiet_NaN(), 0, 0}, direction));
    POE_CHECK(mailbox.Push(s, p, 3, from, direction));
    POE_CHECK(!mailbox.Push(s, p, 3, from, direction));
    auto next = Place(s, p, TotemKind::Siege);
    POE_CHECK(next != 0);
    POE_CHECK(s.Active().size() == 2);
    POE_CHECK(mailbox.Pending().size() == 1);
    const auto cmd = mailbox.Pending().front();
    POE_CHECK(cmd.count == 1);
    POE_CHECK(cmd.ready[0] == old);
    POE_CHECK(cmd.direction.z == 1);
    POE_CHECK(s.Fire(p, old, cmd.shot, true));
    mailbox.Clear();
    POE_CHECK(!mailbox.Push(s, p, 3, from, direction));
    POE_CHECK(mailbox.Push(s, p, 4, from, direction));
    POE_CHECK(mailbox.Pending().front().count == 1);
    POE_CHECK(mailbox.Pending().front().ready[0] == next);
    POE_CHECK(s.Fire(p, next, 4, true));
    POE_CHECK(!mailbox.Push(s, p, 5, from, direction));
    s.Advance(p, 1.0);
    POE_CHECK(!mailbox.Push(s, p, 5, from, direction));
    mailbox.Clear();
    POE_CHECK(mailbox.Push(s, p, 6, from, direction));
    POE_CHECK(mailbox.Pending().front().count == 2);
    auto replacement = Place(s, p);
    POE_CHECK(replacement != 0);
    POE_CHECK(!s.Find(old));
    POE_CHECK(!s.Fire(p, old, 6, true));
    POE_CHECK(s.Find(replacement)->mana == 30.0);
    mailbox.Reset();
    POE_CHECK(mailbox.Pending().empty());
    p.manual = false;
    POE_CHECK(!mailbox.Push(s, p, 1, from, direction));
}

POE_TEST("detached totem save cannot replay an arrow from a previous world")
{
    TotemState state;
    TotemPassives p{};
    p.enabled = true;
    p.manual = true;
    const auto id = Place(state, p);
    POE_CHECK(id);
    TotemCommands commands;
    POE_CHECK(commands.Push(state, p, 51, {}, {2, 0, 0}));
    auto copy = state.Save();
    commands.Reset();
    state.Reset();
    POE_CHECK(state.Restore(copy, p, 0x14, 150));
    POE_CHECK(commands.Pending().empty());
    POE_CHECK(state.Active().front().mana == 30.0);
    POE_CHECK(commands.Push(state, p, 1, {}, {2, 0, 0}));
}

POE_TEST("partial or changed costs cannot enable a benefit in the 1.0 bundle")
{
    const std::vector<std::pair<unsigned, std::vector<std::string>>> examples{
        {8143, {"+1 to Spirit for every 8 Item Energy Shield on Equipped Body Armour", "+1 to Spirit for every 20 Evasion Rating on Equipped Body Armour", "Cannot gain Spirit from Equipment"}},
        {12964, {"Aura Skills have 14% increased Magnitudes", "Your Aura Buffs do not affect Allies"}},
        {30904, {"Hit damage is taken from Mana before Life if your current Mana is higher than your current Life", "15% less maximum Life", "15% less maximum Mana"}},
        {32637, {"Defend with 200% of Armour", "Enemies have an Accuracy Penalty against you based on Distance", "Maximum Chance to Evade is 50%", "Maximum Physical Damage Reduction is 50%"}},
        {33570, {"10% of Damage taken bypasses Energy Shield", "No inherent Mana Regeneration", "Regenerate Mana equal to 6% of maximum Life per second"}},
        {37078, {"10% chance for Enemies you Kill to Explode, dealing 100% of their maximum Life as Physical Damage", "Chance is doubled against Undead and Demons"}},
        {63254, {"Evasion Rating from Equipped Helmet, Gloves and Boots is doubled", "Evasion Rating from Equipped Body Armour is halved"}},
        {63830, {"Enemies you Mark have 10% reduced Accuracy Rating", "Enemies you Mark take 10% increased Damage"}},
        {65173, {"Physical Damage Reduction from Armour is based on your combined Armour and Evasion Rating", "25% less Evasion Rating"}},
        {61985, {"Targets can be affected by two of your Chills at the same time", "Your Chills can Slow targets by up to a maximum of 35%", "25% less Magnitude of Chill you inflict"}},
        {2857, {"Targets can be affected by two of your Shocks at the same time", "25% less Magnitude of Shock you inflict"}},
    };
    for (const auto& [id, lines] : examples) {
        POE_CHECK(PassiveStatParser::ValidChoiceBundle(id, lines, false));
        for (auto i = 0u; i < lines.size(); ++i) {
            auto missing = lines;
            missing.erase(missing.begin() + i);
            POE_CHECK(!PassiveStatParser::ValidChoiceBundle(id, missing, false));
            auto changed = lines;
            changed[i] += " while on full Life";
            POE_CHECK(!PassiveStatParser::ValidChoiceBundle(id, changed, false));
        }
    }
    // A newly supported line must never unlock Vaal Pact, even on an old allocation.
    POE_CHECK(!PassiveStatParser::ValidChoiceBundle(33369, std::vector<std::string>{"10% increased maximum Life"}, true));
    POE_CHECK(!PassiveStatParser::ValidChoiceBundle(33369, std::vector<std::string>{"10% increased maximum Life"}, false));
}

POE_TEST("totem range starts at the turret and placement rejects occupied ground before payment")
{
    POE_CHECK(TotemTraceReach({0, 0, 0}, {600, 0, 0}, 800) == 1400);
    POE_CHECK(TotemTraceReach({0, 0, 0}, {600, 0, 0}, 200) == 800);
    TotemEntry old{};
    old.id = 9;
    old.life = 100;
    const auto occupied = std::span{&old, 1};
    POE_CHECK(!HasTotemSpace(occupied, {0, 0, 0}, 0));
    POE_CHECK(!HasTotemSpace(occupied, {87, 0, 0}, 2));
    POE_CHECK(HasTotemSpace(occupied, {88, 0, 0}, 0));
    POE_CHECK(HasTotemSpace(occupied, {0, 0, 0}, old.id));
    old.life = 0;
    POE_CHECK(HasTotemSpace(occupied, {0, 0, 0}, 0));
}

POE_TEST("a totem combines its increases with the owner's hit before the independent 40 percent multiplier")
{
    TotemPassives p{};
    p.enabled = true;
    p.damagePct = 20;
    TotemState state;
    const auto id = Place(state, p);
    const auto shot = state.Preview(p, id, 0);
    POE_CHECK(shot);
    StatSnapshot stats;
    stats.nativeHits.attackIncPct[static_cast<std::size_t>(DamageType::Physical)] = 50;
    auto damage = NativeSpellBasePacket(DamageType::Physical, 100 * TotemShot::baseFactor);
    NativeHitKind kind{};
    kind.attack = kind.projectile = true;
    kind.totemDamageIncPct = shot->increasedDamagePct;
    TargetAilmentHitDamage target{};
    ApplyNativeHitBonuses(damage, stats, kind, false, false, target);
    POE_CHECK_NEAR(damage.TotalAverage(), 68, 1e-9);
    kind.totemDamageIncPct = 0;
    damage = NativeSpellBasePacket(DamageType::Physical, 100);
    ApplyNativeHitBonuses(damage, stats, kind, false, false, target);
    POE_CHECK_NEAR(damage.TotalAverage(), 150, 1e-9);
}

POE_TEST("a saved placement keeps exactly one Spirit charge across every capacity boundary")
{
    for (const bool manual : { false, true }) {
        TotemPassives p{};
        p.enabled = p.doubled = p.freePlacement = p.reserve = true;
        p.manual = manual;
        p.extraLimit = manual ? 1 : 0;
        const unsigned limit = manual ? 4u : 2u;
        for (const unsigned budget : { 0u, 74u, 75u, 76u, 149u, 150u, 224u, 225u, 299u, 300u, 375u }) {
            TotemState state;
            const unsigned capacity = std::min(limit, budget / 75);
            for (unsigned i = 0; i < 2 * limit + 1; ++i) {
                const auto before = state.Save();
                const auto id = Place(state, p, TotemKind::Artillery, budget);
                const bool replace = before.count == limit;
                const bool accepted = replace || before.count < capacity;
                POE_CHECK((id != 0) == accepted);
                POE_CHECK(state.Active().size() == std::min(i + 1, capacity));
                POE_CHECK(state.ReservedSpirit() == 75 * state.Active().size());
                POE_CHECK(state.ReservedSpirit() <= budget);
                for (unsigned j = 0; j < before.count; ++j) {
                    const auto* item = state.Find(before.entries[j].id);
                    if (replace && j == 0) {
                        POE_CHECK(!item);
                    } else {
                        POE_CHECK(item && item->remaining == before.entries[j].remaining);
                        POE_CHECK(item->life == before.entries[j].life && item->mana == before.entries[j].mana);
                    }
                }
                state.Advance(p, 0.125);
            }
            if (!capacity) continue;
            const auto first = state.Active().front().id;
            POE_CHECK(state.Fire(p, first, manual ? 1 : 0, true));
            state.Advance(p, 0.125);
            const auto saved = state.Save();
            for (unsigned loads = 0; loads < 2; ++loads) {
                const auto previous = state.Save();
                POE_CHECK(state.Restore(saved, p, 0x14, budget));
                POE_CHECK(state.Active().size() == capacity && state.ReservedSpirit() == capacity * 75);
                for (unsigned j = 0; j < capacity; ++j) {
                    POE_CHECK(!state.Remove(previous.entries[j].id));
                    const auto& item = state.Active()[j];
                    const auto& original = saved.entries[j];
                    POE_CHECK(item.remaining == original.remaining && item.life == original.life);
                    POE_CHECK(item.cooldown == original.cooldown && item.mana == original.mana);
                    POE_CHECK(item.source == original.source && item.owner == original.owner && item.spirit == 75);
                }
            }
            for (int next = static_cast<int>(capacity) - 1; next >= 0; --next) {
                // Spend the remainder on another reservation, then destroy/expire a stale actor.
                const auto oldest = state.Active().front().id;
                const auto freeBudget = static_cast<unsigned>(next + 1) * 75 - 1;
                state.Reconcile(p, freeBudget);
                POE_CHECK(state.Active().size() == static_cast<unsigned>(next));
                POE_CHECK(state.ReservedSpirit() == static_cast<unsigned>(next) * 75);
                POE_CHECK(!state.Remove(oldest));
                state.Reconcile(p, budget);
                POE_CHECK(state.ReservedSpirit() == static_cast<unsigned>(next) * 75);
            }
        }
    }
}
