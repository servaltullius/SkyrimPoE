#include "test_harness.h"

#include "core/ElementalFields.h"
#include "core/FieldSpells.h"
#include "core/ManaOverflow.h"
#include "core/NativeBinding.h"
#include "core/SkillSystem.h"

#include <limits>
#include <memory>

using namespace SkyrimPoE::Core;

POE_TEST("Chaos curse replaces one elemental curse and spreads the unscaled remainder only")
{
    ElementalDebuffs state;
    const ElementalField elemental{ .duration = 9, .initialPct = 45 };
    const ElementalField chaos{ .duration = 8, .maximumLevel = 20, .initialPct = 35, .chaosCurse = true };
    state.Apply(elemental, 1, MonsterRarity::Normal, false);
    state.Apply(chaos, 1, MonsterRarity::Rare, false);
    state.Advance(2);
    MonsterHitResistance r;
    r.poe2 = true;
    state.AddTo(r, 15);
    POE_CHECK(r.resistanceReductionPct[1] == 15 && r.resistanceReductionPct[3] == 15);
    POE_CHECK_NEAR(r.resistanceReductionPct[4], 24.5, 1e-8);
    auto spread = state.SpreadingCurse();
    POE_CHECK(spread && spread->chaosCurse && spread->duration == 6 && spread->initialPct == 35);
    POE_CHECK(spread->CanAffect(20) && !spread->CanAffect(21));
    ElementalDebuffs other;
    other.Apply(*spread, 1, MonsterRarity::Normal, true);
    POE_CHECK(other.curse.reduction == 17.5);
    auto aura = elemental;
    aura.aura = true;
    state.Apply(aura, 1, MonsterRarity::Normal, false);
    POE_CHECK(state.chaosCurse && !state.aura);
    state.Advance(6);
    state.Apply(aura, 1, MonsterRarity::Normal, false);
    POE_CHECK(!state.chaosCurse && state.aura && !state.SpreadingCurse());
    ElementalField exposure{ .bomb = true, .duration = 2, .initialPct = 30, .capPct = 50 };
    state.Apply(exposure, 1, MonsterRarity::Normal, false);
    r.resistanceReductionPct.fill(0);
    state.AddTo(r, 20);
    POE_CHECK(r.resistanceReductionPct[1] == 75 && r.resistanceReductionPct[2] == 75 && r.resistanceReductionPct[4] == 0);
}

POE_TEST("Blasphemy lasts through slow updates and leaving its area keeps exposure and manual curses")
{
    ElementalDebuffs state;
    ElementalField aura{ .duration = 8, .initialPct = 17.5, .chaosCurse = true, .aura = true };
    state.Apply(aura, 1, MonsterRarity::Rare, false);
    state.Advance(12);
    POE_CHECK_NEAR(state.curse.reduction, 12.25, 1e-8);
    POE_CHECK(state.aura && !state.SpreadingCurse());
    state.Apply({ .bomb = true, .duration = 8, .initialPct = 30, .capPct = 50 }, 1, MonsterRarity::Normal, false);
    state.RemoveAura();
    POE_CHECK(!state.aura && !state.chaosCurse && !state.curse.remaining && state.exposure.remaining == 8);
    state.Apply(aura, 1, MonsterRarity::Normal, false);
    state.Apply({ .duration = 5, .initialPct = 35 }, 1, MonsterRarity::Normal, false);
    state.RemoveAura();
    state.Advance(3);
    const auto spread = state.SpreadingCurse();
    POE_CHECK(spread && !spread->chaosCurse && spread->duration == 2 && state.curse.reduction == 35);
    state.Advance(5);
    POE_CHECK(state.Empty() && !state.SpreadingCurse());
}

POE_TEST("Withering Presence stacks expire independently and count the existing passive against ten")
{
    WitherStacks w;
    w.Apply(6);
    w.Advance(1.8);
    w.Apply(6);
    POE_CHECK(w.Count() == 2 && w.TakenPct(0, 5) == 15);
    w.Advance(4.2);
    POE_CHECK(w.Count() == 1);
    for (int i = 0; i < 24; ++i) w.Apply(6);
    POE_CHECK(w.Count() == 10 && w.TakenPct(0, 5) == 50 && w.TakenPct(20, 0) == 60);
    w.Advance(6);
    POE_CHECK(!w.Count() && w.TakenPct(0, 5) == 5);
    MonsterHitResistance resist;
    resist.poe2 = true;
    resist.witheredDotTakenPct = 25;
    resist.outgoingMorePct[1] = 40;
    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Fire, resist), 1.4, 1e-8);
    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Chaos, resist), 1, 1e-8);
    resist.isDamageOverTime = true;
    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Fire, resist), 1.75, 1e-8);
    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Physical, resist), 1.25, 1e-8);
    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Chaos, resist), 1.25, 1e-8);
    resist.witheringDisintegration = true;
    POE_CHECK(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Chaos, resist) == 0);
    POE_CHECK(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Fire, resist) == 0);
    resist.isDamageOverTime = false;
    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Chaos, resist), 1.25, 1e-8);
    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Fire, resist), 1.4, 1e-8);
    resist.isDamageOverTime = true;
    resist.witheringDisintegration = false;
    resist.poe2 = false;
    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Fire, resist), 1, 1e-8);
}

POE_TEST("Field clock includes delayed hits before expiration and handles skipped frames")
{
    FieldClock clock{ .next = 0.5 };
    POE_CHECK(!clock.Advance(std::numeric_limits<double>::quiet_NaN(), 6));
    POE_CHECK(!clock.Due(0.2, 6));
    POE_CHECK_NEAR(clock.Advance(6.5, 6), 6, 1e-8);
    while (clock.Due(0.2, 6)) {}
    POE_CHECK(clock.fired == 28);
    POE_CHECK(!clock.Advance(1, 6) && !clock.Due(0.2, 6));
    FieldSpell storm;
    storm.period = 0.35;
    storm.variance = 0.15;
    POE_CHECK_NEAR(storm.StormInterval(false, -1), 0.2, 1e-8);
    POE_CHECK_NEAR(storm.StormInterval(false, 1), 0.5, 1e-8);
}

POE_TEST("Contagion retains accrued damage through a stronger spread and expires once")
{
    FieldSpell skill;
    skill.duration = 5;
    skill.dotPerSec = 10;
    skill.decayPerSec = 2;
    skill.spreadMorePct = 100;
    skill.spreadCapPct = 300;
    Contagion infection;
    POE_CHECK(infection.Reapply(skill, 0));
    POE_CHECK(!infection.Advance(0.125, 0.25));
    POE_CHECK(infection.Reapply(skill, 1));
    POE_CHECK(infection.Advance(0.125, 0.25));
    POE_CHECK(infection.pendingDamage == 3.75 && infection.decay == 0.5);
    POE_CHECK_NEAR(infection.DecayFraction(), 0.05, 1e-8);
    infection.pendingDamage = 0;
    POE_CHECK(!infection.Reapply(skill, 0) && infection.remaining == 4.875);
    POE_CHECK(infection.Advance(8, 0.25));
    POE_CHECK(infection.pendingDamage == 97.5 && !infection.remaining && infection.decay == 10.25);
    POE_CHECK(infection.DecayFraction() == 0);
    infection.pendingDamage = 0;
    POE_CHECK(!infection.Advance(1, 0.25) && !infection.pendingDamage);
    POE_CHECK(infection.Reapply(skill, 0) && infection.Magnitude() == 10);
    POE_CHECK(infection.decay == 0 && infection.DecayFraction() == 0);
    POE_CHECK(infection.Reapply(skill, 12) && infection.Magnitude() == 40);
}

POE_TEST("Frost Wall applies the early monster penalty only to existing crystals")
{
    FieldSpell wall;
    wall.delay = 0.15;
    wall.duration = 8;
    wall.earlyDamagePct = -80;
    POE_CHECK(!wall.CrystalActive(0.149) && !wall.CrystalMultiplier(0.149, true));
    POE_CHECK_NEAR(wall.CrystalMultiplier(0.15, false), 0.2, 1e-8);
    POE_CHECK_NEAR(wall.CrystalMultiplier(0.649, false), 0.2, 1e-8);
    POE_CHECK(wall.CrystalMultiplier(0.15, true) == 1 && wall.CrystalMultiplier(0.65, false) == 1);
    POE_CHECK(!wall.CrystalActive(8) && !wall.CrystalMultiplier(8, true));
}

POE_TEST("Frost Wall tracks fast projectile segments including side, top and depth boundaries")
{
    POE_CHECK(CrossesCrystal({ -120, 0, 80 }, { 140, 0, 80 }));
    POE_CHECK(CrossesCrystal({ 140, 35, 105 }, { -120, 35, 105 }));
    POE_CHECK(CrossesCrystal({ 0, 0, 120 }, { 0, 0, -100 }));
    POE_CHECK(!CrossesCrystal({ -120, 36, 80 }, { 140, 36, 80 }));
    POE_CHECK(!CrossesCrystal({ 0, 0, 120 }, { 0, 0, 106 }));
    for (const double start : { -57.0, -26.0, -10.0, 0.0, 40.0 }) {
        double across = start;
        int steps = 0;
        for (; WallShove(across, 1.0 / 60) != 0 && steps < 60; ++steps) across += WallShove(across, 1.0 / 60);
        POE_CHECK_NEAR(across, start < -25 ? -58.0 : 58.0, 1e-6);
        POE_CHECK(steps <= 13);
    }
    POE_CHECK(WallShove(58, 1) == 0 && WallShove(-300, 1) == 0 && WallShove(0, 0) == 0);
    POE_CHECK(!CrossesCrystal({ 0, 0, -5 }, { 0, 0, -2 }));
}

POE_TEST("Storm prevention belongs to each victim and each scheduled impact")
{
    StormTargetWindow rain;
    rain.when = 0.50;
    rain.delay = 0.15;
    POE_CHECK(rain.Ready(41));
    rain.Record(41);
    POE_CHECK(!rain.Ready(41) && rain.Ready(42));
    rain.when = 0.60;
    POE_CHECK(!rain.Ready(41));
    rain.when = 0.65;
    POE_CHECK(rain.Ready(41));
}

POE_TEST("Mana Tempest settles mixed resources only to depletion and never spends the last life")
{
    auto stats = std::make_unique<StatSnapshot>();
    stats->gemGeneration = 1;
    stats->poeMaxMana = 600;
    stats->expectedPoeMana = 200;
    stats->poeMaxLife = 1200;
    auto& slot = stats->slotStats[0];
    slot.gemId = "gem.ManaTempest";
    slot.manaPercentPerMinute = 60;
    TempestCost cost;
    const auto pay = [&](double mana, double life, double seconds) {
        return cost.Settle(*stats, slot, 100, 500, mana, life, seconds);
    };
    POE_CHECK_NEAR(pay(300, 500, 1).mana, 3, 1e-8);
    cost.Add(10, 30);
    cost.Add(5, 30);
    POE_CHECK_NEAR(pay(300, 500, 2).mana, 15, 1e-8);
    POE_CHECK(!pay(0, 500, 0).active && pay(0.01, 500, 0).active);
    const auto exact = pay(15, 500, 2);
    POE_CHECK(!exact.active && !exact.expiredFor && exact.mana == 15);
    slot.manaPercentPerMinute = slot.lifePercentPerMinute = 30;
    const auto mixed = pay(50, 3.5, 3);
    POE_CHECK(!mixed.active && mixed.mana == 6 && mixed.life == 2.5 && mixed.expiredFor == 2);
    const auto low = pay(3, 100, 1);
    POE_CHECK(!low.active && low.mana == 3 && low.life == 1.25 && low.expiredFor == 0.5);
    POE_CHECK(!pay(50, 1, 0).active && !pay(50, 1, 1).mana);
    cost = {};
    stats->bloodMagic = true;
    stats->poeMaxMana = 0;
    slot.manaPercentPerMinute = 0;
    slot.lifePercentPerMinute = 36;
    const auto blood = pay(0, 500, 2);
    POE_CHECK(blood.active && !blood.mana && blood.life == 6);
    stats->gemGeneration = 0;
    POE_CHECK(!pay(0, 500, 2).active && !pay(0, 500, 2).life);
}

POE_TEST("Hand casts notify a matching field once and only the projectile damage crosses into repeats")
{
    using Cast = NativeFieldCast;
    POE_CHECK(Cast::PaidMana(true, true, true, 10, 2.5, 1.2) == 30);
    POE_CHECK(Cast::PaidMana(true, true, true, 10, 1, 0.6) == 10);
    POE_CHECK(Cast::PaidMana(true, true, true, 10, 1, 1.01) == 10);
    POE_CHECK(!Cast::PaidMana(false, true, true, 10, 2.5, 1.2));
    POE_CHECK(!Cast::PaidMana(true, false, true, 10, 2.5, 1.2));
    POE_CHECK(!Cast::PaidMana(true, true, false, 10, 2.5, 1.2));
    POE_CHECK(!Cast::PaidMana(true, true, true, 0, 1, 1.2));
    POE_CHECK(!Cast::PaidMana(true, true, true, std::numeric_limits<double>::infinity(), 1, 2));
    POE_CHECK(!Cast::PaidMana(true, true, true, 10, 1, std::numeric_limits<double>::infinity()));
    Cast cast{ .bonus = { 77, 3, 101, 40, 2 }, .mana = 30, .tempest = 8, .orb = 9 };
    POE_CHECK(!cast.Take(78, 3, 101) && !cast.Take(77, 4, 101) && !cast.Take(77, 3, 102));
    TempestCost cost;
    for (int i = 0; i < 4; ++i) if (cast.Take(77, 3, 101)) cost.Add(cast.mana, 30);
    POE_CHECK(cost.additionalPerSecond == 9 && cast.consumed);
    auto missile = cast.bonus;
    POE_CHECK(missile.Matches(77, 3, 101) && !missile.Matches(77, 4, 101) && !missile.Matches(77, 3, 102));
    DamagePacket hit;
    hit.byType[0] = { 10, 20 };
    hit.byType[3] = { 5, 10 };
    AddTempestLightning(hit, missile.lightningPct);
    POE_CHECK(hit.byType[0].min == 10 && hit.byType[3].min == 11 && hit.byType[3].max == 22);
    Cast orbOnly{ .bonus = { 77, 3, 101 }, .mana = 10, .orb = 99 };
    POE_CHECK(orbOnly.Take(77, 3, 101) && !orbOnly.bonus.Matches(77, 3, 101));
    Cast linger{ .bonus = { 77, 3, 101, 40, 2 }, .mana = 20 };
    POE_CHECK(linger.Take(77, 3, 101) && !linger.tempest && !linger.orb);
}

POE_TEST("Mana Tempest empowers paid casts once")
{
    TriggeredSpellCast cast;
    cast.gen1.active = true;
    auto& src = cast.gen1.sources.emplace_back();
    src.isProjectile = true;
    src.projectileCount = 1;
    src.hitDamage.byType[1] = { 10, 20 };
    src.hitDamage.byType[3] = { 5, 10 };
    src.targetAilmentHitDamage.basis = src.hitDamage;
    src.repeatHitDamage = src.hitDamage;
    EmpowerWithTempest(cast, 40, 2);
    POE_CHECK(cast.gen1.tempestSplits == 0 && src.projectileCount == 1 && src.hitDamage.byType[3].min == 5);
    cast.skyrimMagickaCost = 20;
    src.chainCount = 3;
    EmpowerWithTempest(cast, 40, 2);
    POE_CHECK(cast.gen1.tempestSplits == 2 && src.projectileCount == 1 && src.chainCount == 3);
    POE_CHECK(src.hitDamage.byType[3].min == 11 && src.hitDamage.byType[3].max == 22);
    POE_CHECK(src.repeatHitDamage.byType[3].min == 11 && src.targetAilmentHitDamage.basis.byType[3].min == 11);
}

void CheckDevFieldSpells(const DataPack& pack)
{
    // 효율 II는 메타에 담긴 같은 원본 주문의 전액과 손 시전의 추가분을 서로 다르게 줄인다.
    {
        NativeSpellDescriptor desc;
        desc.bindingId = FormatSpellBindingId("Skyrim.esm", 0x01C789);
        desc.hasDamage = desc.isFire = desc.isRepeatable = true;
        SkillSlot slot;
        slot.occupied = true;
        slot.gem = { .instanceId = 90, .gemId = desc.bindingId, .socketCount = 3 };
        auto& supports = slot.gem.socketedGems;
        supports.push_back({ .instanceId = 91, .gemId = "sup.Efficiency2" });
        const auto calculate = [&](NativeSpellPayment payment = NativeSpellPayment::Hand) {
            return ComputeNativeSpellAugment(slot, desc, pack, nullptr, false, 1, payment);
        };
        const auto direct = calculate();
        const auto meta = calculate(NativeSpellPayment::Meta);
        POE_CHECK(direct.valid && direct.manaCostMult == 1 && direct.manaCostFloor);
        POE_CHECK(!direct.supportRows.front().applied && !direct.supportRows.front().reason.empty());
        POE_CHECK(meta.valid && meta.supportRows.front().applied && !meta.manaCostFloor);
        POE_CHECK_NEAR(meta.manaCostMult, 0.60, 1e-8);
        POE_CHECK(NativeFieldCast::PaidMana(true, true, true, 10, 2.5, direct.manaCostMult) == 25);
        supports.push_back({ .instanceId = 92, .gemId = "sup.SpellEcho" });
        const auto partial = calculate();
        POE_CHECK(partial.supportRows.front().applied && partial.manaCostFloor && partial.manaCostMult == 1);
        supports.push_back({ .instanceId = 93, .gemId = "sup.FirePenetration1" });
        const auto above = calculate();
        POE_CHECK(above.supportRows.front().applied && !above.manaCostFloor);
        POE_CHECK_NEAR(above.manaCostMult, 1.08, 1e-8);
        POE_CHECK_NEAR(NativeFieldCast::PaidMana(true, true, true, 10, 2.5, above.manaCostMult), 27, 1e-8);
        std::swap(supports.front(), supports.back());
        POE_CHECK_NEAR(calculate().manaCostMult, above.manaCostMult, 1e-8);
        desc.isRepeatable = false;
        const auto channel = calculate();
        POE_CHECK(channel.manaCostMult == 1 && channel.manaCostFloor && !channel.supportRows.back().applied);
        POE_CHECK(!NativeFieldCast::PaidMana(true, true, false, 10, 2.5, channel.manaCostMult));
    }
    const auto curse = ReadElementalField(pack, "gem.Despair", 1);
    const auto curse20 = ReadElementalField(pack, "gem.Despair", 20, {}, 20);
    POE_CHECK(curse && curse20 && curse->chaosCurse && curse->delay == 1.5 && curse->maximumLevel == 20);
    POE_CHECK(curse->initialPct == 35 && curse->duration == 8 && curse20->radius == 310 && curse20->duration == 9);
    POE_CHECK_NEAR(curse20->initialPct, 53.9, 1e-8);
    Config config;
    config.enforceGemRequirements = false;
    const auto read = [&](const char* id, std::uint8_t level = 1, std::uint8_t quality = 0) {
        auto input = std::make_unique<Layer1Input>();
        auto& layer = *input;
        layer.gemGeneration = 1;
        auto& saved = layer.slots[0];
        saved.occupied = true;
        saved.gem = { .instanceId = 73, .gemId = id, .level = level, .quality = quality };
        auto engine = std::make_unique<StatEngine>();
        engine->SetLayer1(layer);
        POE_CHECK(engine->RebuildIfDirty(pack, config));
        const auto stats = engine->GetSnapshot();
        const auto& slot = stats->slotStats[0];
        const auto rules = ReadFieldSpell(pack, saved.gem, *stats, slot);
        POE_CHECK(rules && rules->kind == FieldKindOf(id));
        if (IsPlacedSpell(rules->kind)) {
            POE_CHECK(IsElementalField(id) && Gen1DeliveryForContent(id) == Gen1DeliveryKind::Nova);
            SkillSystem skills;
            const auto cast = skills.TryBuildHandCastSpell(0, *stats, layer.slots, 10000, 100, pack, config);
            POE_CHECK(cast && cast->gen1.active && FindGen1Source(cast->gen1, DamageSourceRole::Primary));
            if (rules->kind == FieldKind::Tempest) {
                POE_CHECK(cast->skyrimMagickaCost == 0 && cast->cooldownAppliedSec == 1);
            } else POE_CHECK(cast->skyrimMagickaCost > 0);
            if (rules->kind == FieldKind::Firestorm || rules->kind == FieldKind::Wall || rules->kind == FieldKind::Comet) {
                POE_CHECK(cast->gen1.infusion);
                POE_CHECK(cast->gen1.infusion->sources.size() == (rules->kind == FieldKind::Firestorm ? 2u : 1u));
                if (rules->kind == FieldKind::Comet) {
                    auto enhanced = *cast;
                    ApplyInfusion(enhanced);
                    const auto* primary = FindGen1Source(enhanced.gen1, DamageSourceRole::Primary);
                    POE_CHECK(primary && primary->radiusSkyrim == 340 && primary->hitDamage.byType[1].min > 0 &&
                        primary->hitDamage.byType[2].min > 0);
                }
            }
            if (rules->kind == FieldKind::Entangle) POE_CHECK(slot.FindDamageSource(2));
        } else POE_CHECK(!IsElementalField(id));
        return *rules;
    };
    const auto contagion = read("gem.Contagion", 1, 20);
    POE_CHECK(contagion.duration == 5 && contagion.radius == 170 && contagion.extraTargets == 2 && contagion.poisonTargets == 3);
    POE_CHECK_NEAR(contagion.dotPerSec, 117.0 / 60, 1e-8);
    POE_CHECK_NEAR(contagion.decayPerSec, 58.0 / 60, 1e-8);
    POE_CHECK(contagion.SpreadMultiplier(0) == 1 && contagion.SpreadMultiplier(1) == 2 && contagion.SpreadMultiplier(5) == 4);
    const auto tornado = read("gem.Tornado", 1, 20);
    POE_CHECK(tornado.duration == 10 && tornado.radius == 300 && tornado.period == 0.05 && tornado.pullPct == 12);
    POE_CHECK(read("gem.Comet", 1, 20).extraEchoPct == 10);
    const auto entangle = read("gem.Entangle");
    POE_CHECK(entangle.limit == 4 && entangle.vines == 3 && entangle.extraVines == 3 && entangle.vineDuration == 1);
    const auto orb = read("gem.OrbOfStorms");
    POE_CHECK(orb.strikes == 6 && orb.period == 4 && orb.duration == 12 && orb.chainRange == 350);
    POE_CHECK(orb.limit == 1 && !orb.OrbExpired(11.9, 5) && orb.OrbExpired(12, 1) && orb.OrbExpired(4, 6));
    const auto wall = read("gem.FrostWall");
    POE_CHECK(wall.wallLength == 280 && wall.crystalLife == 36 && wall.delay == 0.15 && wall.secondaryRadius == 280);
    const auto thunder = read("gem.Thunderstorm", 1, 20);
    POE_CHECK(thunder.shockMorePct == 60 && thunder.freezeMorePct == 30 && thunder.prevention == 0.5);
    const auto seed = read("gem.LivingBomb", 1, 20);
    POE_CHECK(seed.igniteMorePct == 30 && seed.thresholdPct == 200 && seed.duration == 15);
    const auto fire = read("gem.Firestorm");
    POE_CHECK(fire.radius == 100 && fire.secondaryRadius == 300 && fire.fireRadiusBonus == 150 && fire.fireDamagePct == 100);
    POE_CHECK_NEAR(fire.StormInterval(true, 0), 0.1, 1e-8);
    const auto tempest = read("gem.ManaTempest", 20, 20);
    POE_CHECK(tempest.manaPercentPerMinute == 60 && tempest.lightningGainPct == 78 && tempest.linger == 4 && tempest.splits == 3);
    const auto blasphemy = read("gem.Blasphemy");
    POE_CHECK(blasphemy.curseFactor == 0.5 && blasphemy.radius == 100);
    const auto withering = read("gem.WitheringPresence", 1, 20);
    POE_CHECK(withering.duration == 7 && withering.period == 1.8);
    POE_CHECK(read("gem.ElementalConflux", 20, 20).confluxMorePct == 69);

    auto input = std::make_unique<Layer1Input>();
    auto engine = std::make_unique<StatEngine>();
    input->gemGeneration = 1;
    input->passives.poe2 = input->passives.choiceRules = true;
    input->passives.flatSpirit = 120;
    input->passives.flatInt = 200;
    input->exileLevel = 32;
    input->activeAuraMask = 1;
    config.enforceGemRequirements = true;
    auto& parent = input->slots[0];
    parent.occupied = true;
    parent.gem = { .instanceId = 1, .gemId = "gem.Blasphemy", .level = 1, .socketCount = 2 };
    parent.gem.socketedGems.push_back({ .instanceId = 2, .gemId = "gem.Despair", .level = 1 });
    const auto rebuild = [&] {
        engine->SetLayer1(*input);
        POE_CHECK(engine->RebuildIfDirty(pack, config));
        return engine->GetSnapshot();
    };
    POE_CHECK(pack.CanTriggerSocketSpell("gem.Blasphemy", "gem.Despair", 1));
    POE_CHECK(pack.CanTriggerSocketSpell("gem.Blasphemy", "gem.ElementalWeakness", 1));
    POE_CHECK(!pack.CanTriggerSocketSpell("gem.Blasphemy", "gem.Comet", 1));
    const auto active = rebuild();
    POE_CHECK(active->slotStats[0].auraActive && active->reservedSpirit == 60 && active->triggeredSpellStats.contains(2));
    const auto& child = active->triggeredSpellStats.at(2);
    const auto projected = PrepareElementalField(pack, *active, child, parent.gem.socketedGems.front(), BuildGen1CastData(child));
    POE_CHECK(projected && projected->chaosCurse && projected->initialPct * blasphemy.curseFactor == 17.5);
    input->exileLevel = 31;
    const auto below = rebuild();
    POE_CHECK(!below->reservedSpirit && !below->slotStats[0].auraActive && !below->triggeredSpellStats.contains(2));
    parent.gem.socketedGems.front().gemId = "gem.ElementalWeakness";
    const auto replacement = rebuild();
    POE_CHECK(replacement->reservedSpirit == 60 && replacement->triggeredSpellStats.at(2).gemId == "gem.ElementalWeakness");
    input->activeAuraMask = 0;
    const auto off = rebuild();
    POE_CHECK(!off->reservedSpirit && !off->triggeredSpellStats.contains(2));

    config.enforceGemRequirements = false;
    parent.gem = { .instanceId = 3, .gemId = "gem.ManaTempest", .level = 1, .socketCount = 2 };
    parent.gem.socketedGems.push_back({ .instanceId = 4, .gemId = "sup.Efficiency2", .level = 1 });
    const auto reduced = rebuild();
    const auto rules = ReadFieldSpell(pack, parent.gem, *reduced, reduced->slotStats[0]);
    POE_CHECK(rules && rules->manaPercentPerMinute == 36 && !rules->lifePercentPerMinute);
    ManaOverflow pool;
    POE_CHECK(!pool.Recover(100, 100, 50, 100, 1));
    const auto debit = TempestCost{}.Settle(*reduced, reduced->slotStats[0],
        100 * reduced->expectedPoeMana / reduced->poeMaxMana, 100, pool.Available(100), 100, 5);
    POE_CHECK(debit.active && !debit.life && !pool.BeginSpend(debit.mana));
    POE_CHECK_NEAR(pool.Extra(), 47, 1e-8);
}
