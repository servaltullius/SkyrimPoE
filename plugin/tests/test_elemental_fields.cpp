#include "test_harness.h"

#include "core/ElementalFields.h"
#include "core/Gen1SpellDelivery.h"
#include "core/SkillSystem.h"

#include <limits>

using namespace SkyrimPoE::Core;

POE_TEST("Elemental fields share S3 delivery with Ice Nova but use ground targeting")
{
    for (const auto* id : { "gem.FrostBomb", "gem.ElementalWeakness" }) {
        POE_CHECK(Gen1DeliveryForContent(id) == Gen1DeliveryKind::Nova);
        POE_CHECK(IsElementalField(id));
    }
    POE_CHECK(Gen1DeliveryForContent("gem.IceNova") == Gen1DeliveryKind::Nova);
    POE_CHECK(!IsElementalField("gem.IceNova"));
    POE_CHECK(!IsElementalField("gem.FrostBolt"));
}

POE_TEST("Field admission rejects unavailable scenes before spending and permits replacement at capacity")
{
    const ElementalField bomb{ .bomb = true, .limit = 1 };
    const ElementalField curse{};
    POE_CHECK(PlanFieldPlacement(bomb, std::nullopt) == FieldPlacement::Reject);
    POE_CHECK(PlanFieldPlacement(curse, std::nullopt) == FieldPlacement::Reject);
    POE_CHECK(PlanFieldPlacement(bomb, FieldOccupancy{}) == FieldPlacement::Append);
    POE_CHECK(PlanFieldPlacement(curse, FieldOccupancy{ 63, 1 }) == FieldPlacement::Append);
    POE_CHECK(PlanFieldPlacement(curse, FieldOccupancy{ 64, 1 }) == FieldPlacement::Reject);
    POE_CHECK(PlanFieldPlacement(bomb, FieldOccupancy{ 64, 0 }) == FieldPlacement::Reject);
    POE_CHECK(PlanFieldPlacement(bomb, FieldOccupancy{ 64, 1 }) == FieldPlacement::ReplaceBomb);
    POE_CHECK(PlanFieldPlacement(bomb, FieldOccupancy{ 1, 1 }) == FieldPlacement::ReplaceBomb);
}

POE_TEST("Frost Bomb pulses, late frames and curse activation do not detonate twice")
{
    const ElementalField bomb{ .bomb = true, .delay = 4, .duration = 8 };
    FieldTimer timer;
    POE_CHECK(!timer.Advance(bomb, -1).pulses);
    POE_CHECK(!timer.Advance(bomb, std::numeric_limits<double>::quiet_NaN()).finish);
    POE_CHECK(timer.Advance(bomb, 0.24).pulses == 0);
    POE_CHECK(timer.Advance(bomb, 0.01).pulses == 1);
    const auto late = timer.Advance(bomb, 4);
    POE_CHECK(late.pulses == 14 && late.finish && late.overflow == 0.25);
    POE_CHECK(!timer.Advance(bomb, 4).finish);
    FieldTimer one;
    POE_CHECK(one.Advance(bomb, 4).pulses == 15);
    const ElementalField curse{ .delay = 1.5, .duration = 8 };
    FieldTimer delay;
    POE_CHECK(!delay.Advance(curse, 1.49).finish);
    const auto ready = delay.Advance(curse, 0.01);
    POE_CHECK(ready.finish && !ready.pulses);
    POE_CHECK(!delay.Advance(curse, 0.1).finish);
}

POE_TEST("Exposure increments before rarity, curses refresh separately, other resistances survive")
{
    const ElementalField bomb{ .bomb = true, .duration = 8, .maximumLevel = 20, .initialPct = 30, .incrementPct = 2, .capPct = 50 };
    const ElementalField curse{ .duration = 9, .initialPct = 40 };
    POE_CHECK(bomb.CanAffect(20) && !bomb.CanAffect(21) && curse.CanAffect(101));
    ElementalDebuffs state;
    state.Apply(bomb, 1, MonsterRarity::Rare, false);
    POE_CHECK_NEAR(state.exposure.reduction, 21.0, 1e-9);
    state.Apply(bomb, 2, MonsterRarity::Rare, false);
    POE_CHECK_NEAR(state.exposure.reduction, 23.8, 1e-9);
    state.Apply(bomb, 18, MonsterRarity::Rare, false);
    POE_CHECK_NEAR(state.exposure.reduction, 35.0, 1e-9);
    state.Apply(curse, 1, MonsterRarity::Magic, false);
    POE_CHECK_NEAR(state.curse.reduction, 34.0, 1e-9);
    state.Advance(3);
    state.Apply(curse, 1, MonsterRarity::Rare, true);
    POE_CHECK_NEAR(state.curse.reduction, 20.0, 1e-9);
    MonsterHitResistance resistance;
    state.AddTo(resistance);
    POE_CHECK(resistance.resistanceReductionPct[1] == 0);
    resistance.poe2 = true;
    resistance.resistanceReductionPct[1] = 5;
    state.AddTo(resistance);
    POE_CHECK(resistance.resistanceReductionPct[0] == 0 && resistance.resistanceReductionPct[4] == 0);
    POE_CHECK_NEAR(resistance.resistanceReductionPct[1], 60, 1e-9);
    POE_CHECK_NEAR(resistance.resistanceReductionPct[2], 55, 1e-9);
    POE_CHECK_NEAR(resistance.resistanceReductionPct[3], 55, 1e-9);
    resistance.isDamageOverTime = true;
    POE_CHECK_NEAR(MonsterModSystem::IncomingDamageMultiplier({}, DamageType::Fire, resistance), 1.60, 1e-9);
    state.Advance(5);
    POE_CHECK(state.exposure.reduction == 0 && state.curse.remaining == 4);
    state.Advance(4);
    POE_CHECK(state.Empty());
    state.Apply(bomb, 1, MonsterRarity::Normal, false);
    POE_CHECK(state.exposure.reduction == 30);
}

void CheckDevFieldSpells(const SkyrimPoE::Core::DataPack& pack);

void CheckDevElementalFields(const SkyrimPoE::Core::DataPack& pack)
{
    CheckDevFieldSpells(pack);
    POE_CHECK(!ReadElementalField(pack, kFrostBombId, 0));
    POE_CHECK(!ReadElementalField(pack, "gem.IceNova", 1));
    const auto frost = ReadElementalField(pack, kFrostBombId, 1);
    const auto cold20 = ReadElementalField(pack, kFrostBombId, 20, {}, 20);
    POE_CHECK(frost && cold20);
    POE_CHECK(frost->radius == 240 && frost->delay == 4 && frost->duration == 8 && frost->limit == 1);
    POE_CHECK(frost->initialPct == 30 && frost->incrementPct == 2 && frost->capPct == 50 && frost->chillMorePct == 300);
    POE_CHECK(frost->maximumLevel == 20 && cold20->maximumLevel == 100 && cold20->radius == 310 && cold20->capPct == 60);
    const auto curse = ReadElementalField(pack, kElementalWeaknessId, 1);
    const auto curse20 = ReadElementalField(pack, kElementalWeaknessId, 20, {}, 20);
    POE_CHECK(curse && curse20 && curse->initialPct == 40 && curse->radius == 150 && curse->delay == 1.5);
    POE_CHECK(curse->duration == 8 && curse->maximumLevel == 20 && curse20->duration == 9 && curse20->radius == 310);
    POE_CHECK(curse20->CanAffect(120));
    POE_CHECK_NEAR(curse20->initialPct, 64.9, 1e-9);
    const auto curse21 = ReadElementalField(pack, kElementalWeaknessId, 20, { 0, 0, 1 });
    POE_CHECK(curse21 && curse21->initialPct == 60 && curse21->duration == 9.2);
    Layer1Input layer;
    layer.gemGeneration = 1;
    layer.slots[0] = SkillSlot{ .occupied = true, .gem = { .instanceId = 11, .gemId = "gem.FrostBomb" } };
    layer.slots[1] = SkillSlot{ .occupied = true, .gem = { .instanceId = 12, .gemId = "gem.ElementalWeakness" } };
    Config config;
    config.enforceGemRequirements = false;
    StatEngine engine;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto stats = engine.GetSnapshot();
    SkillSystem system;
    const auto& bombSlot = stats->slotStats[0];
    const auto& bombGem = layer.slots[0].gem;
    auto delivery = BuildGen1CastData(bombSlot);
    const auto ready = PrepareElementalField(pack, *stats, bombSlot, bombGem, delivery);
    POE_CHECK(ready && ready->bomb && ready->radius == 240);
    auto stale = bombGem;
    ++stale.instanceId;
    POE_CHECK(!PrepareElementalField(pack, *stats, bombSlot, stale, delivery));
    POE_CHECK(!PrepareElementalField(pack, *stats, bombSlot, bombGem, {}));
    delivery.sources.clear();
    POE_CHECK(!PrepareElementalField(pack, *stats, bombSlot, bombGem, delivery));
    POE_CHECK(system.RemainingCooldown(11) == 0);
    POE_CHECK(!system.TryBuildHandCastSpell(0, *stats, layer.slots, 0, 100, pack, config));
    POE_CHECK(system.RemainingCooldown(11) == 0);
    const auto cast = system.TryBuildHandCastSpell(0, *stats, layer.slots, 10000, 100, pack, config);
    POE_CHECK(cast && cast->gen1.active && cast->skyrimMagickaCost > 0 && cast->poeBaseHitDamage.TotalAverage() > 0);
    const auto* source = FindGen1Source(cast->gen1, DamageSourceRole::Primary);
    POE_CHECK(source && source->radiusSkyrim == 240 && source->effectiveCritChancePct == 13);
    auto repeated = cast->gen1;
    ScaleGen1Cast(repeated, 1.5, 1.15);
    const auto scaled = PrepareElementalField(pack, *stats, bombSlot, bombGem, repeated);
    POE_CHECK(scaled);
    POE_CHECK_NEAR(scaled->radius, 276, 1e-8);
    POE_CHECK(system.RemainingCooldown(11) == 6);
    POE_CHECK(!system.TryBuildHandCastSpell(0, *stats, layer.slots, 10000, 100, pack, config));
    const auto hex = system.TryBuildHandCastSpell(1, *stats, layer.slots, 10000, 100, pack, config);
    POE_CHECK(hex && hex->gen1.active && hex->poeBaseHitDamage.TotalAverage() == 0 && hex->skyrimMagickaCost > 0);
    const auto preparedHex = PrepareElementalField(pack, *stats, stats->slotStats[1], layer.slots[1].gem, hex->gen1);
    POE_CHECK(preparedHex && !preparedHex->bomb && preparedHex->radius == 150);
    POE_CHECK(system.RemainingCooldown(12) == 0);
}
