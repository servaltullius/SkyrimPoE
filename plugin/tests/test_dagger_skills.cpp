#include "test_harness.h"

#include "core/DaggerSkills.h"
#include "core/GemForms.h"
#include "core/Impale.h"
#include "core/InputAssignment.h"
#include "core/PeriodicGlory.h"
#include "core/PowerSkills.h"
#include "core/SkillSystem.h"

#include <array>
#include <limits>
#include <memory>

using namespace SkyrimPoE::Core;
namespace D = SkyrimPoE::Core::DaggerSkills;

namespace
{
    constexpr D::Skill::Eclipse eclipse{ 3, 2, 1, 100, 0.2, 100, 25 };
    constexpr std::array ids{ "gem.Shroud", "gem.WhirlingBlades", "gem.BladeOfNight", "gem.ShadowAssault",
        "gem.EtherealKnives", "gem.BladeVortex", "gem.Eclipse", "gem.GrimBargain" };
}

POE_TEST("Dagger powers require actual daggers and Eclipse allows a broader martial set")
{
    using enum SkyrimWeaponKind;
    POE_CHECK(D::Identify("gem.ShroudX") == D::Kind::None);
    POE_CHECK(!D::Allows(D::Kind::None, { OneHandDagger }));
    for (unsigned i = 0; i < 6; ++i) {
        const auto kind = D::Identify(ids[i]);
        POE_CHECK(D::Allows(kind, { OneHandDagger }));
        for (const auto off : { OneHandDagger, HandToHand, NotAWeapon })
            POE_CHECK(D::Allows(kind, { OneHandDagger }, { off }));
        for (const auto off : { OneHandSword, OneHandAxe, OneHandMace, Staff })
            POE_CHECK(!D::Allows(kind, { OneHandDagger }, { off }));
        for (const auto wrong : { HandToHand, OneHandSword, Staff, Bow, Crossbow, NotAWeapon })
            POE_CHECK(!D::Allows(kind, { wrong }));
    }
    POE_CHECK(!D::InPair({ OneHandSword }, { OneHandDagger }));
    POE_CHECK(!D::InPair({ OneHandDagger }, { OneHandAxe }));
    POE_CHECK(D::InPair({ OneHandDagger }, { OneHandDagger }));
    POE_CHECK(D::Allows(D::Kind::Eclipse, { HandToHand }));
    POE_CHECK(D::Allows(D::Kind::Eclipse, { Bow }));
    POE_CHECK(!D::Allows(D::Kind::Eclipse, { Staff }));
    POE_CHECK(D::Allows(D::Kind::Bargain, { NotAWeapon }));
}

POE_TEST("A boosted dagger strike echoes each player step twice regardless of hand and victim count")
{
    using enum D::Kind;
    using Step = D::StrikeStep;
    POE_CHECK(Step::Count(Night, false) == 1 && Step::Count(Night, true) == 1);
    POE_CHECK(Step::Count(Assault, false) == 3 && Step::Count(Assault, true) == 1);
    for (const auto other : { Shroud, Whirl, Knives, Vortex, Eclipse, Bargain, None }) {
        POE_CHECK(!Step::Count(other, true));
        POE_CHECK(!Step::At(other, true, true, true, 0).spirits);
    }
    for (const bool dual : { false, true }) {
        const auto basic = Step::At(Night, false, dual, false, 0);
        POE_CHECK(!basic.both && !basic.spirits && !basic.final && !basic.echoShades);
        for (const auto kind : { Night, Assault }) {
            const auto ambush = Step::At(kind, true, dual, true, 0);
            POE_CHECK(ambush.both == dual && ambush.final == (kind == Assault));
            POE_CHECK(ambush.echoShades && ambush.spirits == 2);
            POE_CHECK(!Step::At(kind, true, dual, true, 1).spirits);
        }
        unsigned spirits{}, contacts{};
        for (unsigned i = 0; i < Step::Count(Assault, false); ++i) {
            const auto step = Step::At(Assault, false, dual, true, i);
            POE_CHECK(step.final == (i == 2) && !step.echoShades);
            POE_CHECK(step.both == (dual && i != 1));
            POE_CHECK(step.spirits == 2);
            spirits += step.spirits;
            const unsigned hands = step.both ? 2 : 1;
            contacts += 4 * hands * (1 + step.spirits);  // Four targets within each sweep.
            POE_CHECK(1 + step.spirits * Step::kEchoDamage == 2);
        }
        POE_CHECK(spirits == 6 && contacts == (dual ? 60u : 36u));
        POE_CHECK(!Step::At(Assault, false, dual, true, 3).spirits);
    }
}

POE_TEST("Only stealth-safe dagger hits survive a fresh Shroud")
{
    using enum D::Kind;
    POE_CHECK(D::PreservesStealth(Shroud, false));
    POE_CHECK(D::PreservesStealth(Knives, false));
    for (const auto kind : { Night, Assault }) {
        POE_CHECK(!D::PreservesStealth(kind, false));
        POE_CHECK(D::PreservesStealth(kind, true));
    }
    for (const auto kind : { Whirl, Vortex, Eclipse, None })
        POE_CHECK(!D::PreservesStealth(kind, false));
}

POE_TEST("Stealth detection restarts outside range, with cover and after blinding")
{
    D::Detection cone;
    POE_CHECK(!cone.Advance(0.5, 3, 168, false, false, false, false, true));
    POE_CHECK_NEAR(cone.progress, 1.6 / 3, 1e-9);
    POE_CHECK(!cone.Advance(0.5, 3, 168, false, false, false, false, false));
    POE_CHECK(cone.progress == 0);
    POE_CHECK(!cone.Advance(0.5, 3, 168, false, false, false, false, true));
    POE_CHECK(!cone.Advance(0.5, 3, 168, false, false, true, false, true));
    POE_CHECK(cone.progress == 0);
    POE_CHECK(!cone.Advance(0.5, 5, 168, false, false, false, true, true));
    POE_CHECK(cone.Advance(0.01, 5, 168, false, true, false, true, true));
    POE_CHECK(!cone.Advance(0.01, 6, 168, false, true, false, true, true));
    POE_CHECK(!cone.Advance(0.01, 6, 168, true, true, true, true, true));
    POE_CHECK(!cone.Advance(0.25, 6, 168, true, false, false, false, true));
    POE_CHECK(cone.Advance(0.30, 6, 168, true, false, false, false, true));
    POE_CHECK(!cone.Advance(0.25, std::numeric_limits<double>::quiet_NaN(), 168, true, false, false, false, true));
    POE_CHECK(cone.progress == 0);
}

POE_TEST("A cached shade contact uses current stealth and never selects an occluded, expired or dead shade")
{
    std::array<D::Shade, 3> shades{ D::Shade{ 1, 5, 10 }, D::Shade{ 2, 5, 3 }, D::Shade{ 3, 5, 10 } };
    D::ShadeContact contact{ 2, { -1, 1, 3 } };
    POE_CHECK(contact.Redirect(shades, 3, true));
    POE_CHECK(!shades[1].Alive() && shades[0].life == 10 && shades[2].life == 10);
    POE_CHECK(!contact.Redirect(shades, 1, false));
    POE_CHECK(contact.Redirect(shades, 1, true) && shades[2].life == 9);
    shades[2].remaining = 0;
    POE_CHECK(!contact.Redirect(shades, 10, true));
    contact.metres[0] = 9;
    POE_CHECK(!contact.Redirect(shades, 10, true));
}

POE_TEST("Darkness reports the Eclipse grace period separately from its drain")
{
    D::Darkness dark;
    POE_CHECK(dark.DrainIn() == 0);
    POE_CHECK(dark.Gain(12) == 12 && dark.Start(eclipse));
    POE_CHECK(dark.DrainIn() == 3);
    POE_CHECK(dark.Advance(2.5) == 2.5 && dark.DrainIn() == 0.5);
    POE_CHECK(dark.Advance(1) == 1 && dark.DrainIn() == 0 && dark.Current() == 11);
    dark.End();
    POE_CHECK(dark.DrainIn() == 0);
}

POE_TEST("Weapon swings and releases consume darkness even on a miss, and only the matching contact gets its bonus")
{
    D::Darkness dark;
    D::WeaponContact contacts;
    POE_CHECK(dark.Gain(20) == 20);
    contacts.Begin(dark.Spend(true, 0), true);
    POE_CHECK(dark.Current() == 0);
    contacts.Begin({}, false);
    POE_CHECK(contacts.Take(false) == 1.0 && !contacts.Take(false));
    contacts.Advance(1.5);
    POE_CHECK(contacts.Take(true) == 1.4 && !contacts.Take(true));
    contacts.Begin({ true, 20 }, false);
    contacts.Advance(1);
    POE_CHECK(!contacts.Take(false));
    contacts.Begin({ true, 20 }, true);
    contacts.Begin({}, true);
    POE_CHECK(contacts.Take(true) == 1.0);
    contacts.Begin({ true, 20 }, true);
    contacts.Advance(3.0);
    POE_CHECK(!contacts.Take(true));
}

POE_TEST("Shroud resets one cooldown by instance and stealth pauses all recovery")
{
    SkillSystem skills;
    skills.StartCooldown(5, 9);
    skills.StartCooldown(6, 3);
    skills.TickCooldowns(1, true);
    POE_CHECK(skills.RemainingCooldown(5) == 9);
    skills.ResetCooldown(5);
    POE_CHECK(skills.RemainingCooldown(5) == 0);
    POE_CHECK(skills.RemainingCooldown(6) == 3);
    skills.TickCooldowns(0.5, false);
    POE_CHECK(skills.RemainingCooldown(6) == 2.5);
}

POE_TEST("Shades take one hit at a time and replace the oldest surviving decoy")
{
    std::array<D::Shade, 3> shades{ D::Shade{ 7, 6, 40 }, D::Shade{ 4, 3, 20 }, D::Shade{ 9, 3, 60 } };
    POE_CHECK(D::NextShade(shades) == 1);
    POE_CHECK(!shades[0].Intercept(-2));
    POE_CHECK(!shades[0].Intercept(std::numeric_limits<double>::infinity()));
    POE_CHECK(shades[0].Intercept(39));
    POE_CHECK(shades[0].Intercept(10));
    POE_CHECK(!shades[0].Intercept(1));
    POE_CHECK(!shades[0].Alive() && D::NextShade(shades) == 0);
    shades[2].remaining = 0;
    POE_CHECK(!shades[2].Intercept(15));
}

POE_TEST("Darkness expends once on ambush, caps gains and yields room for new Rage")
{
    D::Darkness dark;
    POE_CHECK(!dark.Start(eclipse));
    POE_CHECK(dark.Gain(31) == 30);
    POE_CHECK(dark.Gain(10) == 0);
    POE_CHECK(!dark.Spend(false, 30).hidden && dark.Current() == 30);
    dark.NewRage(5, 30);
    const auto ambush = dark.Spend(true, 20);
    POE_CHECK(ambush.hidden && ambush.expended == 30 && dark.Current() == 0);
    POE_CHECK_NEAR(ambush.Damage(), 1.6, 1e-12);
    POE_CHECK(dark.Spend(true, 20).expended == 0);
    POE_CHECK(dark.Gain(3.5) == 3.5);
    POE_CHECK(dark.Gain(-1) == 0 && dark.Gain(std::numeric_limits<double>::quiet_NaN()) == 0);
    POE_CHECK(dark.Advance(30) == 0 && dark.Current() == 3);
    POE_CHECK(dark.Advance(1.5) == 0 && dark.Current() == 2);
    dark.NewRage(30, 30);
    POE_CHECK(dark.Current() == 0);
}

POE_TEST("Engulfed impales use a sliding 50 per second limit across attacks")
{
    D::Darkness dark;
    for (unsigned i = 0; i < 50; ++i) {
        POE_CHECK(dark.OnImpale(1.25) == 1);
        POE_CHECK(dark.Spend(true, 0).expended == 1);
    }
    POE_CHECK(dark.OnImpale(2.24) == 0);
    POE_CHECK(dark.OnImpale(2.25) == 1);
    POE_CHECK(dark.OnImpale(-1) == 0);
}

POE_TEST("Eclipse ramps drain after grace, preserves shade time, and virtual expenditure costs no stacks")
{
    D::Darkness dark;
    POE_CHECK(dark.Gain(20) == 20 && dark.Start(eclipse));
    POE_CHECK(!dark.Start(eclipse));
    POE_CHECK(dark.Advance(3) == 3 && dark.Current() == 20);
    POE_CHECK(dark.Spend(false, 20).expended == 36 && dark.Current() == 20);
    POE_CHECK(dark.Gain(5) == 1);
    POE_CHECK(dark.Advance(1) == 1 && dark.Current() == 19);
    POE_CHECK(dark.Advance(2) == 2 && dark.Current() == 9);
    POE_CHECK_NEAR(dark.Advance(10), 1.1, 1e-8);
    POE_CHECK(!dark.Eclipsed() && !dark.Current());
    POE_CHECK(dark.Advance(0.1) == 0);
    auto bad = eclipse;
    bad.step = 0;
    POE_CHECK(dark.Gain(2) == 2 && !dark.Start(bad));
    POE_CHECK(dark.Start(eclipse));
    dark.NewRage(30, 30);
    POE_CHECK(!dark.Eclipsed());
}

POE_TEST("Eclipse handles a split frame and an offline time jump consistently")
{
    D::Darkness small, large;
    POE_CHECK(small.Gain(30) == 30 && large.Gain(30) == 30);
    POE_CHECK(small.Start(eclipse) && large.Start(eclipse));
    double total = 0;
    for (unsigned i = 0; i < 90; ++i) total += small.Advance(0.1);
    POE_CHECK_NEAR(total, large.Advance(1e9), 1e-8);
    POE_CHECK_NEAR(total, 8.0, 1e-8);
    POE_CHECK(!small.Eclipsed() && !large.Eclipsed());
}

POE_TEST("Typed dagger impales share 20 slots, prefer stronger hits and transfer corpse stacks once")
{
    EnemyImpales pool;
    pool.Clear(8);
    POE_CHECK(!pool.ApplyDagger(0, 8, 5, 20, true));
    POE_CHECK(!pool.ApplyDagger(44, 7, 1, 0, true));
    POE_CHECK(!pool.ApplyDagger(44, 8, 0, 0, false));
    POE_CHECK(!pool.ApplyDagger(44, 8, 1, -100, false));
    for (unsigned i = 1; i <= 20; ++i) POE_CHECK(pool.ApplyDagger(44, 8, 10 * i, 0, false));
    POE_CHECK(!pool.ApplyDagger(44, 8, 5, 0, true));
    POE_CHECK(pool.ApplyDagger(44, 8, 100, 200, true));
    POE_CHECK(pool.Contains(44, 8) && !pool.Contains(44, 9));
    POE_CHECK(pool.Extract(44, 7) == 0);
    const auto blade = pool.ExtractTyped(44, 8);
    POE_CHECK(blade.spectral && blade.damage == 90);
    POE_CHECK(pool.TakeCorpse(44, 7).empty());
    const auto corpse = pool.TakeCorpse(44, 8);
    POE_CHECK(corpse.size() == 19 && corpse.front().damage == 6 && corpse.back().damage == 60);
    POE_CHECK(!pool.Active() && pool.TakeCorpse(44, 8).empty());
    POE_CHECK(pool.ApplyDagger(44, 8, 12, 0, true));
    pool.Clear(9);
    POE_CHECK(!pool.Active() && pool.Extract(44, 9) == 0 && !pool.ApplyDagger(44, 8, 1, 0, true));
}

POE_TEST("Legacy spell impales keep the earlier 60 stack cap and ordinary extraction")
{
    EnemyImpales pool;
    for (unsigned i = 1; i <= 61; ++i) pool.ApplySpellHit(9, 2, 10 * i, 0, 100, 0);
    for (unsigned i = 61; i >= 2; --i) POE_CHECK_NEAR(pool.Extract(9, 2), 3 * i, 1e-9);
    POE_CHECK(!pool.Active());
}

POE_TEST("Festering Wounds refresh oldest at cap and expire individually after eight seconds")
{
    D::Wounds wounds;
    for (unsigned i = 0; i < 20; ++i) wounds.Add(1);
    wounds.Add(5);
    POE_CHECK_NEAR(wounds.Factor(8.99), 1.4, 1e-9);
    POE_CHECK_NEAR(wounds.Factor(9), 1.02, 1e-9);
    POE_CHECK(wounds.Factor(13) == 1);
}

POE_TEST("Blade Vortex segments use separate durability and compare swept angles across wrap")
{
    D::Skill data;
    data.maxBlades = 50;
    data.bladeDurability = 6;
    D::Orbit orbit;
    for (unsigned i = 0; i < 50; ++i) POE_CHECK(orbit.Create(data, i == 0, i == 0));
    POE_CHECK(orbit.Count() == 50 && !orbit.Create(data, false, false));
    auto& first = orbit.blades.front();
    POE_CHECK(first.spectral && first.poisoned);
    for (unsigned i = 0; i < 40; ++i) POE_CHECK(first.Use(0.15));
    POE_CHECK(!first.Use(1) && orbit.Count() == 49);
    POE_CHECK(orbit.Create(data, false, false));
    POE_CHECK(!first.spectral && !first.poisoned);
    POE_CHECK(orbit.Count() == 50);
    for (auto& blade : orbit.blades) POE_CHECK(blade.Use(data.bladeDurability));
    POE_CHECK(orbit.Count() == 0);
    POE_CHECK(D::Contacts(358, 360, 0) == 1);
    POE_CHECK(D::Contacts(360, 361, 0) == 0);
    POE_CHECK(D::Contacts(10, 550, 90) == 2);
    POE_CHECK(D::Contacts(10, 180, -90) == 0);
    POE_CHECK(D::Contacts(180, 540, -90) == 1);
}

POE_TEST("Knife volleys preserve 360 degree and tight fan angles, terrain fails closed")
{
    POE_CHECK(D::DirectionDegrees(D::Kind::Whirl, 19, 20, 0) == 342);
    POE_CHECK(D::DirectionDegrees(D::Kind::Knives, 0, 10, 60) == -30);
    POE_CHECK(D::DirectionDegrees(D::Kind::Knives, 9, 10, 20) == 10);
    POE_CHECK(D::DirectionDegrees(D::Kind::Knives, 0, 1, 20) == 0);
    POE_CHECK_NEAR(D::AttackSeconds(D::Kind::Whirl, 2, 2), 0.55, 1e-12);
    for (double travel : { 600.0, 396.0, 198.0, 68.0 }) {
        const auto steps = D::DashSegments(travel, 20, 68);
        POE_CHECK(steps > 0 && travel / steps >= 68);
    }
    POE_CHECK(D::DashSegments(67, 20, 68) == 0);
    POE_CHECK(D::DashSegments(600, 1, 68) == 1);
    // 이동 키로 앞서 간 만큼은 덜 옮기고, 이미 지난 구간은 옮기지 않는다.
    POE_CHECK_NEAR(D::DashAdvance(600, 5, 1, 0), 120, 1e-9);
    POE_CHECK_NEAR(D::DashAdvance(600, 5, 2, 200), 40, 1e-9);
    POE_CHECK(D::DashAdvance(600, 5, 2, 250) == 0);
    POE_CHECK_NEAR(D::DashAdvance(600, 5, 5, -900), 600, 1e-9);
    POE_CHECK(D::DashAdvance(600, 0, 1, 0) == 0 && D::DashAdvance(600, 5, 1, std::numeric_limits<double>::quiet_NaN()) == 0);
    POE_CHECK(D::Walkable(40, 0, 28));
    POE_CHECK(!D::Walkable(41, 0, 39));
    POE_CHECK(!D::Walkable(20, 0, 7));
    POE_CHECK(!D::Walkable(std::numeric_limits<double>::quiet_NaN(), 0, 0));
}

POE_TEST("Eclipse spends once with optional forty percent retention and blocks glory until its end")
{
    auto stats = std::make_unique<StatSnapshot>();
    stats->passiveAilments.choiceRules = true;
    auto& skill = stats->slotStats[0];
    skill.gemId = "gem.Eclipse";
    skill.gemInstanceId = 9;
    skill.gloryCost = 100;
    PeriodicGlory pool;
    POE_CHECK(pool.Gain(*stats, 9, 100) == 1);
    POE_CHECK(pool.TrySpend(*stats, 9, 100, true, true));
    POE_CHECK(pool.Current(9) == 40 && pool.Gain(*stats, 9, 60) == 0);
    pool.EndEffect(9);
    POE_CHECK(pool.Gain(*stats, 9, 60) == 1);
    POE_CHECK(pool.TrySpend(*stats, 9, 100, true, false));
    POE_CHECK(pool.Current(9) == 0);
}

void CheckDevDaggerSkills(const SkyrimPoE::Core::DataPack& pack)
{
    for (const auto* id : ids) {
        POE_CHECK(GemForms::AllowsExecution(1, id));
        const auto* def = pack.FindGem(id, 1);
        POE_CHECK(def && D::Identify(id) != D::Kind::None);
        for (std::uint8_t level = 1; level <= 40; ++level) {
            const auto skill = D::Skill::Read(*def, level);
            POE_CHECK(skill && skill->kind == D::Identify(id));
        }
        POE_CHECK(!D::Skill::Read(*def, 0));
        POE_CHECK(!D::Skill::Read(*def, 41));
        POE_CHECK(!D::Skill::Read(*def, 1, 0));
        POE_CHECK(!D::Skill::Read(*def, 1, std::numeric_limits<double>::infinity()));
    }
    auto read = [&](unsigned i, std::uint8_t quality) {
        const auto* def = pack.FindGem(ids[i], 1, quality);
        POE_CHECK(def);
        const auto data = D::Skill::Read(*def, 20);
        POE_CHECK(data);
        return *data;
    };
    const auto smoke = read(0, 20);
    POE_CHECK(smoke.radius == 25 && smoke.secondaryRadius == 80 && smoke.range == 45);
    POE_CHECK(smoke.stunMorePct == 300 && smoke.duration == 6);
    POE_CHECK_NEAR(smoke.shadeLife, 1747 * 1.2, 1e-9);
    const auto whirl = read(1, 20);
    POE_CHECK(whirl.projectiles == 25 && whirl.impaleMorePct == 200 && whirl.range == 60);
    POE_CHECK(whirl.Count(false, 0, 0) == 25 && whirl.Count(true, 30, 0) == 74);
    POE_CHECK(whirl.Count(true, 30, 27) == 76);
    const auto night = read(2, 20);
    POE_CHECK(night.range == 78 && night.radius == 5 && night.secondaryRadius == 12);
    POE_CHECK(night.duration == 6 && night.graspRadius == 18 && night.remnantSeconds == 12);
    POE_CHECK_NEAR(night.graspFactor, 1.02 / 1.72, 1e-8);
    POE_CHECK_NEAR(night.dualHitMult, 0.65, 1e-8);
    POE_CHECK_NEAR(night.ambushSpeedMult, 1.4, 1e-8);
    POE_CHECK(night.extraChaosPct == 20);
    const auto assault = read(3, 20);
    POE_CHECK(assault.shadeLife == 1533 && assault.range == 68 && assault.secondaryRadius == 60);
    POE_CHECK_NEAR(assault.shadeFactor, 2.81 / 1.25, 1e-8);
    POE_CHECK_NEAR(assault.duration, 7.2, 1e-8);
    const auto knives = read(4, 20);
    POE_CHECK(knives.projectiles == 15 && knives.impaleMorePct == 100);
    POE_CHECK(knives.Count(true, 30, 0) == 20 && knives.fanDegrees == 60 && knives.spectralFanDegrees == 20);
    POE_CHECK_NEAR(knives.spectralSpeedMult, 1.35, 1e-8);
    const auto vortex = read(5, 20);
    POE_CHECK(vortex.range == 60 && vortex.radius == 7 && vortex.secondaryRadius == 15);
    POE_CHECK(vortex.maxBlades == 50 && vortex.bladeDegreesPerSec == 540);
    POE_CHECK(vortex.bladeDurability == 11 && vortex.bladeSpectralPct == 50 && vortex.bladePoisonPct == 500);
    POE_CHECK_NEAR(vortex.bladeNormalCost, 0.15, 1e-8);
    const auto dusk = read(6, 20).eclipse;
    POE_CHECK(dusk.grace == 3 && dusk.retainPct == 25 && dusk.gloryPct == 100);
    POE_CHECK_NEAR(dusk.lossPerSec, 7.3, 1e-8);
    POE_CHECK_NEAR(dusk.gainMult, 0.2, 1e-8);
    POE_CHECK(read(7, 20).regenPerSec == 3 && read(7, 20).countExtraPct == 27);

    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->passives.poe2 = true;
    input->passives.choiceRules = true;
    input->passives.flatSpirit = 60;
    input->activeAuraMask = 1u << 7;
    input->mainWeaponTag = "Dagger";
    input->mainHandPoeTypes = PoeWeaponTypes(SkyrimWeaponKind::OneHandDagger, false);
    input->equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)] =
        { .occupied = true, .isWeapon = true, .baseWeaponPhysMin = 10, .baseWeaponPhysMax = 30, .baseWeaponAttackRate = 1 };
    auto assignments = MakeEmptyInputAssignments();
    for (unsigned i = 0; i < ids.size(); ++i) {
        input->slots[i] = { .occupied = true, .gem = { .instanceId = 100u + i, .gemId = ids[i], .level = 1 } };
        const auto key = SkillInputSlot::ShoutKey;
        if (i == 7) {
            POE_CHECK(!AssignInput(assignments, input->slots, key, i, {}, &pack).ok);
            continue;
        }
        POE_CHECK(PowerKindOf(ids[i]) == PowerKind::Dagger);
        POE_CHECK(AssignInput(assignments, input->slots, key, i, {}, &pack).ok);
        const auto select = [&](SkyrimWeaponKind kind) {
            return ResolveInput(assignments, input->slots, key, { kind }, {}, pack);
        };
        const auto selected = select(SkyrimWeaponKind::OneHandDagger);
        POE_CHECK(selected.slotIndex == i && selected.disabledReason == InputDisabledReason::None);
        if (i < 6) POE_CHECK(select(SkyrimWeaponKind::OneHandSword).disabledReason == InputDisabledReason::WeaponMismatch);
    }

    Config config;
    config.enforceGemRequirements = false;
    auto engine = std::make_unique<StatEngine>();
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    const auto snap = engine->GetSnapshot();
    for (unsigned i = 0; i < 6; ++i) {
        POE_CHECK(snap->slotStats[i].baseHitDamage.TotalAverage() > 0);
        POE_CHECK(snap->slotStats[i].poeManaCost > 0);
    }
    POE_CHECK(snap->slotStats[0].cooldownSec == 9);
    POE_CHECK(snap->slotStats[1].projectileCount == 20);
    POE_CHECK(snap->slotStats[4].projectileCount == 10);
    const auto& channel = snap->slotStats[5];
    POE_CHECK(channel.CostPerSecond() && channel.channelBaseSpeed == 2);
    POE_CHECK_NEAR(channel.poeManaCost, 242.0 / 60, 1e-8);
    const auto second = ComputeSkillResourceCost(channel, *snap, 100, 100);
    const auto cycle = ComputeCycloneCycleCost(channel, *snap, 100, 100, 1);
    POE_CHECK(second.magicka > 0);
    POE_CHECK_NEAR(cycle.magicka, second.magicka / 2, 1e-8);
    POE_CHECK(snap->slotStats[6].gloryCost == 100 && snap->slotStats[6].poeManaCost == 17);
    POE_CHECK(snap->slotStats[7].spiritCost == 60 && snap->slotStats[7].auraActive);

    // Compare with the same increase supplied unconditionally. Multiplying the
    // final hit by 1.08 instead would overstate both banner and support damage.
    auto& passives = input->passives;
    passives.incGlobalDamagePct = 100;
    passives.incPhysicalDamagePct = 50;
    passives.incFireDamagePct = 25;
    passives.weaponNodes.ancestralDamagePct = 8;
    passives.weaponNodes.ancestralAreaPct = 30;
    passives.weaponNodes.slamAreaPct = 15;  // A Strike is not a Slam.
    passives.attackAreaIncPct = 25;
    input->exileLevel = 90;
    for (unsigned i : { 2u, 3u }) {
        auto& sockets = input->slots[i].gem.socketedGems;
        sockets = { { .instanceId = 200 + i, .gemId = "sup.AncestralCall2" },
            { .instanceId = 210 + i, .gemId = "sup.MagnifiedArea2" },
            { .instanceId = 220 + i, .gemId = "sup.ConcentratedArea" } };
    }
    const auto rebuild = [&] {
        engine->SetLayer1(*input);
        POE_CHECK(engine->RebuildIfDirty(pack, config));
        return engine->GetSnapshot();
    };
    const auto before = rebuild();
    SkillBuffs buffs;
    buffs.banner.attackDamageMorePct = 25;
    engine->SetSkillBuffs(buffs);
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    const auto banner = engine->GetSnapshot();
    passives.incGlobalDamagePct += 8;
    passives.weaponNodes.ancestralDamagePct = 0;
    const auto reference = rebuild();
    constexpr auto physical = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
    for (unsigned i : { 2u, 3u }) {
        const auto& skill = banner->slotStats[i];
        POE_CHECK(skill.supportDamage.ancestralStrikeIntervalSec == 3);
        POE_CHECK_NEAR(skill.areaOfEffectMod, .85, 1e-9);
        POE_CHECK_NEAR(skill.ancestralAreaOfEffectMod, 1, 1e-9);
        const auto normal = skill.AttackDamage(false, false);
        const auto ally = skill.AttackDamage(true, false);
        const auto avatar = skill.AttackDamage(true, true);
        POE_CHECK_NEAR(normal.damage.TotalAverage(), skill.baseHitDamage.TotalAverage(), 1e-9);
        POE_CHECK_NEAR(normal.damage.TotalAverage(), before->slotStats[i].baseHitDamage.TotalAverage() * 1.25, 1e-9);
        POE_CHECK_NEAR(ally.damage.TotalAverage(), reference->slotStats[i].baseHitDamage.TotalAverage(), 1e-9);
        POE_CHECK(ally.damage.byType[physical].Average() > normal.damage.TotalAverage());
        POE_CHECK(ally.damage.byType[fire].Average() == 0 && avatar.damage.byType[physical].Average() == 0);
        POE_CHECK(avatar.damage.byType[fire].Average() > 0 && avatar.damage.TotalAverage() < ally.damage.TotalAverage());
    }
    auto& sockets = input->slots[2].gem.socketedGems;
    sockets.pop_back();
    const auto plain = rebuild();
    sockets.push_back({ .instanceId = 240, .gemId = "sup.Brutality1" });
    const auto linked = rebuild();
    const auto& bare = plain->slotStats[2];
    const auto& steel = linked->slotStats[2];
    const auto converted = steel.AttackDamage(true, true);
    const auto physicalBase = bare.baseHitDamage.byType[physical].Average();
    const auto fireBase = bare.AttackDamage(true, true).damage.byType[fire].Average();
    POE_CHECK(physicalBase > 0 && fireBase > 0 && !steel.dealNoElemental);
    POE_CHECK_NEAR(steel.AttackDamage(true, false).damage.TotalAverage(), physicalBase * 1.25, 1e-9);
    POE_CHECK_NEAR(converted.damage.byType[fire].Average(), fireBase * .5, 1e-9);
    POE_CHECK_NEAR(converted.damage.byType[physical].Average(), physicalBase * .25, 1e-9);
}
