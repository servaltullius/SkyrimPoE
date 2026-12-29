#include "test_harness.h"

#include "core/PassiveStatParser.h"
#include "core/Totems.h"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace
{
    using namespace SkyrimPoE::Core;
    using TK = TotemKind;

    TotemPassives Rules(bool bond = false)
    {
        TotemPassives p{};
        p.enabled = true;
        p.doubled = p.freePlacement = p.reserve = bond;
        return p;
    }

    TotemPlacement Ground(TK kind = TK::Artillery, float x = 0)
    {
        TotemPlacement r{};
        r.kind = kind;
        r.owner = 0x14;
        r.source = 0x200;
        r.position.x = x;
        r.ownerMaxLife = 400;
        r.mana = 10;
        r.freeSpirit = 600;
        r.endurance = 3;
        r.validGround = true;
        return r;
    }

    std::uint64_t Place(TotemState& state, const TotemPassives& p, TotemPlacement req = Ground())
    {
        const auto plan = state.Prepare(p, req);
        POE_CHECK(plan);
        const auto id = state.Commit(plan->token, p, req, true);
        POE_CHECK(id && state.Find(id));
        return id;
    }

    TotemPassives ReadTotems(const std::vector<std::string>& lines, bool keystone = false)
    {
        PassiveStatTotals totals{};
        totals.choiceRules = true;
        POE_CHECK(ValidTotemNode(lines, keystone));
        for (const auto& line : lines) POE_CHECK(PassiveStatParser::ParsePoe2Line(line, totals, keystone));
        return totals.totems;
    }

    POE_TEST("Totem tree: complete paths activate once and partial paths cannot lend a missing price")
    {
        PassiveTreeData tree;
        POE_CHECK(tree.LoadFromJsonString(R"({
            "meta":{"contentGeneration":1,"gameVersion":"1.0-preview"},
            "classes":[{"id":0,"contentId":"cls.Start","startNodeId":1,"startNeighbors":[12054]}],
            "nodes":[
                {"id":1,"k":5},{"id":12054,"k":0,"adj":[37523],"stats":["20% increased Totem Damage"]},
                {"id":37523,"k":1,"adj":[12054],"stats":["+1 to maximum number of Summoned Totems",
                 "Skills used by Totems have 30% more Skill Speed","Totems only use Skills when you fire an Attack Projectile"]},
                {"id":45202,"k":2,"stats":["Your Totem Limit is doubled","No Charge requirement for placing Totems","Totems reserve 75 Spirit each"]},
                {"id":39411,"k":1,"stats":["+1 to maximum number of Summoned Totems",
                 "Trigger Ancestral Spirits when you Summon a Totem","Grants Skill: Ancestral Spirits"]},
                {"id":51001,"k":1,"stats":["+1 to maximum number of Summoned Totems","Skills used by Totems have 30% more Skill Speed"]},
                {"id":51002,"k":1,"stats":["Totems only use Skills when you fire an Attack Projectile"]},
                {"id":51003,"k":2,"stats":["Your Totem Limit is doubled","Totems reserve 75 Spirit each"]},
                {"id":51004,"k":2,"stats":["No Charge requirement for placing Totems"]},
                {"id":51005,"k":0,"deferred":true,"stats":["15% increased Totem Damage"]}
            ]})"));
        PassiveTreeState treeState{};
        treeState.classSelected = true;
        treeState.allocatedNodes = { 39411, 51001, 51002, 51003, 51004, 51005 };
        POE_CHECK(!PassiveStatParser::AggregateTree(tree, treeState).totems.enabled);
        treeState.allocatedNodes = { 12054, 37523, 39411, 45202, 51005 };
        const auto parsed = PassiveStatParser::AggregateTree(tree, treeState);
        POE_CHECK(parsed.totems.enabled && parsed.totems.manual && parsed.totems.Bond());
        POE_CHECK(parsed.totems.damagePct == 20 && parsed.totems.Limit(TK::Artillery) == 4);
        POE_CHECK_NEAR(parsed.totems.Interval(TK::Siege), 1.0 / 1.3, 1e-12);
        treeState.allocatedNodes = { 12054 };
        POE_CHECK(PassiveStatParser::AggregateTree(tree, treeState).totems.Limit(TK::Artillery) == 1);
        treeState.allocatedNodes.clear();
        POE_CHECK(!PassiveStatParser::AggregateTree(tree, treeState).totems.enabled);

        PassiveStatTotals old{};
        POE_CHECK(!ParseTotemPassive("20% increased Totem Damage", old));
        POE_CHECK(!old.totems.enabled);
        old.choiceRules = true;
        POE_CHECK(!ParseTotemPassive("20% increased Totem Damage while Ignited", old));
        POE_CHECK(!ParseTotemPassive("Your Totem Limit is doubled", old));
        POE_CHECK(!ParseTotemPassive("Totems reserve 74 Spirit each", old, true));
        POE_CHECK(!ParseTotemPassive("Totems reserve 75 Spirit each", old, false));
        POE_CHECK(!old.totems.enabled);
    }

    POE_TEST("Totem placement: costed ground, two kinds of charge, no token reuse or rushed retarget")
    {
        TotemState state;
        auto p = Rules();
        auto req = Ground(TK::Warrior);
        req.endurance = 2;
        POE_CHECK(!state.Prepare(p, req));
        req.endurance = 3;
        req.mana = 9;
        POE_CHECK(!state.Prepare(p, req));
        req.mana = 10;
        req.distanceMetres = 8.01;
        POE_CHECK(!state.Prepare(p, req));
        req.distanceMetres = 8;
        auto plan = state.Prepare(p, req);
        POE_CHECK(plan && plan->mana == 10 && plan->endurance == 3 && !plan->power && !plan->spirit);
        POE_CHECK_NEAR(plan->seconds, 0.6, 1e-12);
        state.Cancel(plan->token);
        POE_CHECK(!state.Commit(plan->token, p, req, true));
        req.kind = TK::Spell;
        req.power = 2;
        req.endurance = 0;
        POE_CHECK(!state.Prepare(p, req));
        req.endurance = 3;
        req.source = 0;
        POE_CHECK(!state.Prepare(p, req));
        req.source = 0x123;
        plan = state.Prepare(p, req);
        POE_CHECK(plan && plan->power == 2 && plan->endurance == 1);
        auto other = req;
        other.position.x = 1;
        POE_CHECK(!state.CanCommit(plan->token, p, other));
        other = req;
        other.power = 1;
        POE_CHECK(!state.CanCommit(plan->token, p, other));
        const auto id = state.Commit(plan->token, p, req, true);
        POE_CHECK(id && state.Find(id)->paidPower == 2 && state.Find(id)->paidEndurance == 1);
        POE_CHECK(!state.Commit(plan->token, p, req, true));
        POE_CHECK(state.Active().size() == 1);
        req.validGround = false;
        POE_CHECK(!state.Prepare(p, req) && state.Find(id));
        req.validGround = true;
        req.position.x = std::numeric_limits<float>::quiet_NaN();
        POE_CHECK(!state.Prepare(p, req) && state.Find(id));
    }

    POE_TEST("Totem placement tells the player which resource is missing")
    {
        TotemState state;
        auto why = TotemRefusal::Other;
        auto req = Ground(TK::Warrior);
        POE_CHECK(state.Prepare(Rules(), req, &why) && why == TotemRefusal::None);
        req.endurance = 2;
        POE_CHECK(!state.Prepare(Rules(), req, &why) && why == TotemRefusal::Charges);
        req.mana = 9;
        POE_CHECK(!state.Prepare(Rules(), req, &why) && why == TotemRefusal::Mana);
        req.freeSpirit = 74;
        POE_CHECK(!state.Prepare(Rules(true), req, &why) && why == TotemRefusal::Spirit);
        req.freeSpirit = 75;
        POE_CHECK(state.Prepare(Rules(true), req, &why) && why == TotemRefusal::None);
        req.validGround = false;
        POE_CHECK(!state.Prepare(Rules(true), req, &why) && why == TotemRefusal::Other);
    }

    POE_TEST("Ancestral Bond: 74/75/149/150, failed swaps, refund once, revert to base limit")
    {
        auto p = ReadTotems({ "Your Totem Limit is doubled", "No Charge requirement for placing Totems",
                              "Totems reserve 75 Spirit each" }, true);
        TotemState state;
        auto req = Ground(TK::Warrior);
        req.endurance = 0;
        req.mana = 0;
        POE_CHECK(p.Limit(TK::Warrior) == 2);
        for (const auto budget : { 74u, 75u, 149u, 150u }) {
            state.Reset();
            for (int i = 0; i < 2; ++i) {
                req.freeSpirit = budget - state.ReservedSpirit();
                auto plan = state.Prepare(p, req);
                if (req.freeSpirit < 75) {
                    POE_CHECK(!plan);
                    break;
                }
                POE_CHECK(plan && !plan->mana && !plan->endurance && !plan->power && plan->spirit == 75);
                POE_CHECK(state.Commit(plan->token, p, req, true));
            }
            POE_CHECK(state.Active().size() == budget / 75 && state.ReservedSpirit() == (budget / 75) * 75);
        }
        const auto old = state.Active()[0].id;
        const auto keep = state.Active()[1].id;
        state.Advance(p, 1);
        req.freeSpirit = 0;
        const auto first = state.Prepare(p, req);
        POE_CHECK(first && first->replaceId == old);
        POE_CHECK(!state.Commit(first->token, p, req, false));
        POE_CHECK(state.Find(old)->remaining == 7 && state.ReservedSpirit() == 150);
        const auto stale = state.Prepare(p, req);
        const auto current = state.Prepare(p, req);
        POE_CHECK(stale && current && !state.Commit(stale->token, p, req, true));
        const auto fresh = state.Commit(current->token, p, req, true);
        POE_CHECK(fresh && state.Find(keep) && !state.Find(old));
        POE_CHECK(!state.Remove(old) && state.ReservedSpirit() == 150);
        auto noBond = Rules();
        state.Reconcile(noBond, 0);
        POE_CHECK(state.Active().size() == 1 && state.Find(fresh) && state.ReservedSpirit() == 0);
        state.Reconcile({}, 150);
        POE_CHECK(state.Active().empty() && !state.Prepare({}, req));
    }

    POE_TEST("Totem directed shots: one paid pulse per ready totem, even when logs repeat a shot")
    {
        TotemState state;
        auto p = ReadTotems({ "+1 to maximum number of Summoned Totems", "Skills used by Totems have 30% more Skill Speed",
                               "Totems only use Skills when you fire an Attack Projectile" });
        p.Merge(ReadTotems({ "20% increased Totem Damage" }));
        const auto a = Place(state, p);
        const auto b = Place(state, p, Ground(TK::Siege));
        state.Advance(p, 2);
        POE_CHECK(!state.Fire(p, a, 0, true) && !state.Fire(p, b, 0, true));
        POE_CHECK(state.Find(a)->mana == 30);
        const auto shot = state.Fire(p, a, 41, true);
        POE_CHECK(shot && state.Fire(p, b, 41, true));
        POE_CHECK_NEAR(shot->damageFactor, 0.48, 1e-12);
        POE_CHECK(!state.Fire(p, a, 42, true));
        state.Advance(p, 1.0 / 1.3);
        POE_CHECK(!state.Fire(p, a, 41, true) && !state.Fire(p, a, 42, true));
        POE_CHECK(!state.Fire(p, a, 43, false) && !state.Fire(p, a, 43, true));
        POE_CHECK(state.Find(a)->mana == 24 && state.Fire(p, a, 44, true));
        POE_CHECK(state.Find(a)->mana == 18);
        auto saved = state.Save();
        POE_CHECK(state.Restore(saved, p, 0x14, 0));
        POE_CHECK(!state.Remove(a) && !state.Fire(p, b, 45, true));
        POE_CHECK(state.Active()[0].mana == 18);
        POE_CHECK_NEAR(state.Active()[0].cooldown, 1.0 / 1.3, 1e-12);
    }

    POE_TEST("Totem operating mana remains independent of free placement, including Oracle's longer last stand")
    {
        for (bool efficient : { false, true }) {
            TotemState state;
            auto p = Rules(true);
            if (efficient) p.Merge(ReadTotems({ "+1 to maximum number of Summoned Totems",
                "Totems die 6 seconds after their Life is reduced to 0", "50% increased Cost Efficiency of Skills used by Totems" }));
            const auto id = Place(state, p);
            POE_CHECK(!state.Fire(p, id, 1, true));
            for (int i = 0; i < 8; ++i) {
                POE_CHECK(state.Fire(p, id, 0, true).has_value() == (i < (efficient ? 7 : 5)));
                if (i != 7) state.Advance(p, 1);
            }
            POE_CHECK(state.Find(id)->mana == (efficient ? 2 : 0));
            POE_CHECK(state.ReservedSpirit() == 75);
            state.Advance(p, 1);
            POE_CHECK(!state.Remove(id) && state.ReservedSpirit() == 0);
        }
        const auto p = ReadTotems({ "8% increased Mana Cost Efficiency of Skills used by Totems",
            "12% increased Mana Cost Efficiency of Skills used by Totems" });
        POE_CHECK_NEAR(p.SkillCost(), 5, 1e-12);
    }

    POE_TEST("Totem guard: nearest living only, no second mitigation, no expiry extension on death/restore")
    {
        auto p = Rules(true);
        p.deathDelay = 6;
        p.regenPct = 2;
        p.redirectPct = 38;
        p.physicalReductionPct = 20;
        TotemState state;
        const auto far = Place(state, p, Ground(TK::Artillery, 5));
        const auto near = Place(state, p, Ground(TK::Siege, 1));
        POE_CHECK(state.Redirect(p, {}, 100, false) == 0);
        POE_CHECK(state.Redirect(p, {}, 100) == 38 && state.Find(near)->life == 62);
        POE_CHECK(state.Hit(p, near, 100, DamageType::Physical, 25, 24.99) == 0);
        POE_CHECK(state.Hit(p, near, 75, DamageType::Physical, 25, 25) == 60);
        state.Advance(p, 1.5);
        POE_CHECK(state.Find(near)->life == 5 && state.Redirect(p, {}, 100) == 5);
        POE_CHECK(state.Find(near)->grace == 6 && state.Find(far)->life == 100);
        POE_CHECK(state.Redirect(p, {}, 100) == 38 && state.Find(far)->life == 62);
        state.Advance(p, 1);
        POE_CHECK(state.Find(near)->life == 0 && state.Find(near)->grace == 5);
        POE_CHECK(state.Fire(p, near, 0, true));
        POE_CHECK(!state.Hit(p, near, 100, DamageType::Physical) && state.Find(near)->grace == 5);
        const auto save = state.Save();
        for (int i = 0; i < 2; ++i) {
            POE_CHECK(state.Restore(save, p, 0x14, 150));
            POE_CHECK(state.Active().size() == 2 && state.ReservedSpirit() == 150);
            const auto dead = state.Active()[1];
            POE_CHECK(dead.grace == 5 && dead.life == 0 && dead.cooldown == 1 && dead.mana == 24);
            POE_CHECK(!state.Remove(near));
            state.Advance(p, 5);
            POE_CHECK(!state.Remove(dead.id) && state.ReservedSpirit() == 75);
        }
        state.Reset();
        auto late = Place(state, p);
        state.Advance(p, 7);
        POE_CHECK(state.Hit(p, late, 200, DamageType::Physical) == 100);
        POE_CHECK(state.Find(late)->grace == 1);
        state.Advance(p, 1);
        POE_CHECK(!state.Remove(late) && state.ReservedSpirit() == 0);
        auto corrupt = save;
        corrupt.entries[1].id = corrupt.entries[0].id;
        POE_CHECK(!state.Restore(corrupt, p, 0x14, 150));
        POE_CHECK(state.Active().empty());
        corrupt = save;
        corrupt.entries[0].mana = std::numeric_limits<double>::quiet_NaN();
        POE_CHECK(!state.Restore(corrupt, p, 0x14, 150));
        POE_CHECK(!state.Restore(save, p, 0x15, 150));
        POE_CHECK(state.Restore(save, p, 0x14, 149) && state.ReservedSpirit() == 75);
        POE_CHECK(state.Restore(state.Save(), p, 0x14, 74) && state.Active().empty());
    }

    POE_TEST("Limited placement cannot spend a dedicated ballista or melee slot on a spell")
    {
        auto p = Rules();
        p.extraMelee = p.extraBallista = 1;
        POE_CHECK(p.Limit(TK::Warrior) == 2 && p.Limit(TK::Shockwave) == 2 && p.Limit(TK::Spell) == 1);
        POE_CHECK(p.Limit(TK::Mortar) == 2);
        TotemState state;
        const auto mortar = Place(state, p, Ground(TK::Mortar));
        const auto shock = Place(state, p, Ground(TK::Shockwave));
        const auto spell = Place(state, p, Ground(TK::Spell));
        const auto effigy = Place(state, p, Ground(TK::Effigy));
        POE_CHECK(!state.Find(spell) && state.Find(mortar) && state.Find(shock) && state.Find(effigy));
        p.extraMelee = p.extraBallista = 0;
        state.Reconcile(p, 0);
        POE_CHECK(state.Active().size() == 1 && state.Find(effigy));
    }

    POE_TEST("Seven Embankment auras: 4m inclusive, no repeats, proximity stacks counted separately")
    {
        auto p = Rules(true);
        p.extraLimit = 3;
        p.embankments = true;
        p.nearbyAttackDamagePct = p.nearbyArmourEvasionPct = 10;
        TotemState state;
        for (auto k : { TK::Artillery, TK::Siege, TK::Mortar, TK::Shockwave, TK::Warrior, TK::Effigy, TK::Spell, TK::Artillery })
            Place(state, p, Ground(k, 400));
        const auto a = state.OwnerBonuses(p, {}, 100);
        POE_CHECK(a.attackSpeedPct == 20 && a.castSpeedPct == 20 && a.immobilisedMorePct == 25);
        POE_CHECK(a.fireGainPct == 25 && a.areaPct == 30 && a.gloryIncPct == 40);
        POE_CHECK(a.dotIncPct == 40 && a.critChanceIncPct == 50 && a.attackDamagePct == 80 && a.armourEvasionPct == 80);
        const TotemPosition outside{ -0.1f, 0, 0 };
        POE_CHECK(state.OwnerBonuses(p, outside, 100) == TotemOwnerBonuses{});
        POE_CHECK(state.OwnerBonuses(p, outside, 100, 5).attackDamagePct == 80);
        POE_CHECK(state.OwnerBonuses(p, outside, 100, 5).attackSpeedPct == 0);
        POE_CHECK(state.Remove(state.Active()[0].id));
        POE_CHECK(state.OwnerBonuses(p, {}, 100).attackSpeedPct == 20);
        POE_CHECK(state.Remove(state.Active().back().id));
        POE_CHECK(state.OwnerBonuses(p, {}, 100).attackSpeedPct == 0);
        POE_CHECK(state.OwnerBonuses(p, {}, 100).immobilisedMorePct == 25);
        state.Advance(p, 8);
        POE_CHECK(state.OwnerBonuses(p, {}, 100) == TotemOwnerBonuses{});
    }

    POE_TEST("Totem recent protection, elemental cap, player bonuses, and delayed expiry are separate")
    {
        auto p = ReadTotems({ "Your Totems cannot die if they have been Summoned Recently",
            "+10% to Chaos Resistance while you have a Totem", "8% increased Attack and Cast Speed if you've summoned a Totem Recently",
            "Gain 10% of Damage as Extra Lightning Damage while you have a Totem",
            "25% of Armour also applies to Elemental Damage while you have a Totem",
            "50% reduced duration of Chill inflicted on you while you have a Totem",
            "Hits against you have 50% reduced Critical Damage Bonus while you have a Totem",
            "Totems gain +3% to all Maximum Elemental Resistances", "16% increased Totem Life" });
        p.elementalResist = 50;
        TotemState state;
        auto id = Place(state, p);
        POE_CHECK_NEAR(state.Find(id)->life, 116, 1e-9);
        POE_CHECK_NEAR(state.Hit(p, id, 100, DamageType::Lightning), 22, 1e-9);
        POE_CHECK_NEAR(state.Hit(p, id, 100, DamageType::Chaos), 80, 1e-9);
        state.Hit(p, id, 500, DamageType::Physical);
        POE_CHECK(state.Find(id)->life == 1);
        auto bonus = state.OwnerBonuses(p, {}, 100);
        PassiveStatTotals totals;
        bonus.Apply(totals);
        POE_CHECK(totals.chaosResist == 10 && totals.incAttackSpeedPct == 8 && totals.incCastSpeedPct == 8);
        POE_CHECK(totals.armourAppliesPct[0] == 0 && totals.armourAppliesPct[1] == 25 && totals.armourAppliesPct[4] == 0);
        POE_CHECK(totals.extraDamage.gain[0][3] == 10 && totals.extraDamage.gain[1][3] == 10);
        POE_CHECK(totals.storm.incomingChillDurationRedPct == 50 && totals.reducedIncomingCritBonusPct == 50);
        POE_CHECK(state.Remove(id));
        POE_CHECK(state.OwnerBonuses(p, {}, 100).attackSpeedPct == 8 && state.OwnerBonuses(p, {}, 100).chaosResist == 0);
        id = Place(state, p);
        state.Advance(p, 4);
        POE_CHECK(state.OwnerBonuses(p, {}, 100).attackSpeedPct == 0 && state.OwnerBonuses(p, {}, 100).chaosResist == 10);
        state.Hit(p, id, 500, DamageType::Physical);
        POE_CHECK(!state.Find(id));
    }

    POE_TEST("Totem families: attacks, cast intervals, rage, blast area, critical and kill eligibility")
    {
        auto p = ReadTotems({ "Gain 3 Rage when you summon a Totem", "Every Rage also grants 1% increased Totem Damage",
            "Every Rage also grants 1% increased Totem Stun Buildup", "15% increased Ballista damage",
            "Attacks used by Ballistas have 10% increased Attack Speed", "50% increased Ballista Immobilisation buildup",
            "30% increased Ballista Critical Damage Bonus", "Spells Cast by Totems have 6% increased Cast Speed",
            "Attacks used by Totems have 4% increased Attack Speed", "20% increased Area of Effect for Skills used by Totems",
            "20% increased Totem Placement range", "20% increased Totem Placement speed", "20% increased Totem Duration",
            "Enemies killed by your Melee Totems have a 10% chance to Explode, dealing 25% of their maximum Life as Fire Damage" });
        POE_CHECK_NEAR(p.PlacementRange(), 9.6, 1e-9);
        POE_CHECK_NEAR(p.PlacementTime(), 0.5, 1e-9);
        POE_CHECK_NEAR(p.Duration(), 9.6, 1e-9);
        POE_CHECK_NEAR(p.Interval(TK::Mortar), 1 / 1.14, 1e-9);
        POE_CHECK_NEAR(p.Interval(TK::Warrior), 1 / 1.04, 1e-9);
        POE_CHECK_NEAR(p.Interval(TK::Spell), 1 / 1.06, 1e-9);
        POE_CHECK(p.rageOnPlace == 3);
        TotemState state;
        auto shot = state.Fire(p, Place(state, p, Ground(TK::Mortar)), 0, true, 10);
        POE_CHECK(shot && shot->immobilisationIncPct == 50 && shot->critBonusIncPct == 30);
        POE_CHECK(shot->stunIncPct == 10 && !shot->explosionChancePct);
        POE_CHECK_NEAR(shot->damageFactor, 0.50, 1e-9);
        POE_CHECK_NEAR(shot->radiusMetres, 2 * std::sqrt(1.2), 1e-9);
        shot = state.Fire(p, Place(state, p, Ground(TK::Shockwave)), 0, true, 10);
        POE_CHECK(shot && shot->explosionChancePct == 10 && shot->explosionLifePct == 25);
        POE_CHECK(!shot->critBonusIncPct && !shot->immobilisationIncPct);
        POE_CHECK_NEAR(shot->damageFactor, 0.44, 1e-9);
        shot = state.Fire(p, Place(state, p, Ground(TK::Effigy)), 0, true);
        POE_CHECK(shot && shot->damageOverTime && shot->source == 0x200 && !shot->explosionChancePct);
    }

    POE_TEST("Totem restore keeps the correct actor association when a middle expiry and a later refund compact slots")
    {
        auto p = Rules(true);
        p.extraLimit = 1;
        p.deathDelay = 6;
        TotemState state;
        const auto first = Place(state, p, Ground(TK::Siege, 1));
        const auto middle = Place(state, p, Ground(TK::Shockwave, 2));
        const auto last = Place(state, p, Ground(TK::Artillery, 3));
        POE_CHECK(state.Hit(p, middle, 100, DamageType::Physical) == 100);
        const auto saved = state.Save();
        std::array<std::uint64_t, kMaxTotems> keys{};
        p.deathDelay = 0;
        POE_CHECK(state.Restore(saved, p, 0x14, 225, &keys));
        POE_CHECK(keys[0] && !keys[1] && keys[2] && !keys[3]);
        POE_CHECK(state.Find(keys[0])->position.x == 1 && state.Find(keys[2])->position.x == 3);
        POE_CHECK(!state.Remove(first) && !state.Remove(middle) && !state.Remove(last));
        const auto oldLast = keys[2];
        POE_CHECK(state.Restore(saved, p, 0x14, 75, &keys));
        POE_CHECK(!keys[0] && !keys[1] && keys[2] && keys[2] != oldLast);
        POE_CHECK(!state.Find(oldLast) && state.Find(keys[2])->kind == TK::Artillery);
        POE_CHECK(!state.Restore(saved, p, 0x99, 75, &keys));
        POE_CHECK(!keys[0] && !keys[1] && !keys[2]);
    }
}

POE_TEST("placements recheck the live slot and keep their promised charge split")
{
    TotemState state;
    const auto p = Rules(true);
    for (const bool removeFirst : { false, true }) {
        for (const unsigned remaining : { 74u, 75u }) {
            state.Reset();
            const auto first = Place(state, p);
            state.Advance(p, 7.7);
            const auto second = Place(state, p, Ground(TK::Siege, 130));
            auto req = Ground(TK::Warrior, 260);
            req.freeSpirit = 0;
            req.endurance = 0;
            const auto plan = state.Prepare(p, req);
            POE_CHECK(plan && plan->replaceId == first);
            if (removeFirst) state.Advance(p, plan->seconds);
            else POE_CHECK(state.Remove(second));
            const auto keep = removeFirst ? second : first;
            POE_CHECK(state.Find(keep) && state.ReservedSpirit() == 75);
            req.freeSpirit = remaining;
            const auto checked = state.Revalidate(plan->token, p, req);
            POE_CHECK((checked && !checked->replaceId) == (remaining == 75));
            const auto next = state.Commit(plan->token, p, req, true);
            POE_CHECK((next != 0) == (remaining == 75));
            POE_CHECK(state.Find(keep) && state.ReservedSpirit() == (next ? 150u : 75u));
            POE_CHECK(!state.Remove(removeFirst ? first : second));
        }
    }
    state.Reset();
    const auto regular = Rules();
    auto spell = Ground(TK::Spell);
    spell.power = 2;
    spell.endurance = 1;
    auto plan = state.Prepare(regular, spell);
    POE_CHECK(plan && plan->power == 2 && plan->endurance == 1);
    ++spell.power;
    spell.endurance = 0;
    POE_CHECK(!state.CanCommit(plan->token, regular, spell));
    spell.endurance = 1;
    const auto id = state.Commit(plan->token, regular, spell, true);
    POE_CHECK(id && state.Find(id)->paidPower == 2 && state.Find(id)->paidEndurance == 1);
}

POE_TEST("a paid limit change cannot unexpectedly replace a different totem")
{
    TotemState state;
    auto p = Rules();
    p.extraBallista = 1;
    const auto a = Place(state, p, Ground(TK::Artillery));
    const auto b = Place(state, p, Ground(TK::Warrior, 120));
    auto req = Ground(TK::Spell, 240);
    const auto plan = state.Prepare(p, req);
    POE_CHECK(plan && plan->replaceId == b);
    p.extraBallista = 0;
    p.extraMelee = 1;
    POE_CHECK(!state.Commit(plan->token, p, req, true));
    POE_CHECK(state.Find(a) && state.Find(b) && state.Active().size() == 2);
}
