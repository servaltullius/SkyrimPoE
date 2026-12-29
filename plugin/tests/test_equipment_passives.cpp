#include "test_harness.h"
#include "core/EquipmentPassives.h"
#include "core/Gen1Charms.h"
#include "core/GuardPassives.h"
#include "core/HeraldCore.h"
#include "core/PassiveTree.h"
#include "core/StatEngine.h"
#include "core/Totems.h"

#include <array>
#include <cmath>
#include <filesystem>
#include <string>

namespace
{
    using namespace SkyrimPoE::Core;

    const DataPack& EquipmentPack()
    {
        static const auto pack = [] {
            DataPack data;
            POE_CHECK(data.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
            return data;
        }();
        return pack;
    }

    PassiveStatTotals ParseEquipment(std::initializer_list<std::string_view> lines)
    {
        PassiveStatTotals p;
        p.poe2 = p.choiceRules = true;
        for (auto line : lines) POE_CHECK(PassiveStatParser::ParsePoe2Line(line, p));
        return p;
    }

    auto EquipmentSnapshot(const Layer1Input& input, const Layer2Input& state = {})
    {
        StatEngine engine;
        engine.SetLayer1(input);
        engine.SetLayer2(state);
        POE_CHECK(engine.RebuildIfDirty(EquipmentPack(), {}));
        return engine.GetSnapshot();
    }
}

// Called by the unit suite with Iron Ward and by the 1.0 package check with War Banner.
void CheckPersistentReservation(const DataPack& pack, const std::string& buff)
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.enforceGemReadiness = false;
    input.passives.poe2 = input.passives.choiceRules = true;
    input.slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = buff, .level = 1 } };
    input.slots[1] = { .slotIndex = 1, .occupied = true,
        .gem = { .instanceId = 2, .gemId = "gem.CastOnCriticalStrike", .level = 1 } };
    input.slots[2] = { .slotIndex = 2, .occupied = true,
        .gem = { .instanceId = 3, .gemId = "gem.CastOnElementalAilment", .level = 1 } };
    input.activeAuraMask = 7;
    Config config;
    config.enforceGemRequirements = false;
    config.spiritBase = 215;
    StatEngine engine;
    const auto check = [&](bool discount) {
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->slotStats[0].spiritCost == (discount ? 15u : 30u));
        POE_CHECK(snap->slotStats[1].spiritCost == 100 && snap->slotStats[2].spiritCost == 100);
        POE_CHECK(snap->requestedSpirit == (discount ? 215u : 230u));
        POE_CHECK(snap->reservedSpirit == (discount ? 215u : 130u));
        POE_CHECK(snap->effectiveActiveAuraMask == (discount ? 7 : 3));
        const auto preview = engine.PreviewSpiritToggle(2, input.activeAuraMask, pack, config);
        POE_CHECK(preview.canReserve && preview.RequestFitsSpirit() == discount);
        POE_CHECK(preview.requestedSpirit == snap->requestedSpirit && preview.reservedSpirit == snap->reservedSpirit);
    };
    check(false);
    input.passives = ParseEquipment({"Persistent Buffs have 50% less Reservation"});
    check(true);
    input.passives = ParseEquipment({});
    check(false);
}

POE_TEST("Equipment: persistent buff discounts exclude both trigger meta gems")
{
    CheckPersistentReservation(EquipmentPack(), "gem.IronWard");
}

POE_TEST("Equipment: a totem's shared maximum resistances are never copied as fire-only modifiers")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.passives = ParseEquipment({
        "Modifiers to Maximum Fire Resistance also grant Maximum Cold and Lightning Resistance",
        "+1% to Maximum Elemental Resistances while you have a Totem"});
    const auto& rules = input.passives.totems;
    TotemState totems;
    TotemPlacement place{};
    place.kind = TotemKind::Artillery;
    place.owner = 0x14;
    place.source = 0x200;
    place.ownerMaxLife = 400;
    place.mana = 10;
    place.freeSpirit = 600;
    place.validGround = true;
    const auto plan = totems.Prepare(rules, place);
    POE_CHECK(plan);
    const auto id = totems.Commit(plan->token, rules, place, true);
    POE_CHECK(id);
    StatEngine engine;
    engine.SetLayer1(input);
    const auto check = [&](double expected) {
        engine.SetTotemState(totems.Presence({}, 100));
        POE_CHECK(engine.RebuildIfDirty(EquipmentPack(), {}));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->maxFireResist == expected);
        POE_CHECK(snap->maxColdResist == expected);
        POE_CHECK(snap->maxLightningResist == expected);
    };
    check(76);
    POE_CHECK(PassiveStatParser::ParsePoe2Line("+2% to Maximum Fire Resistance", input.passives));
    engine.SetLayer1(input);
    check(78);
    totems.Advance(rules, rules.Duration());
    POE_CHECK(!totems.Find(id));
    check(77);
}

POE_TEST("Equipment: Adaptive Skin follows independent hit windows and never spreads through maximum fire resistance")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.passives = ParseEquipment({
        "Modifiers to Maximum Fire Resistance also grant Maximum Cold and Lightning Resistance",
        "+2% to Maximum Resistances of each Elemental Damage Type you have been Hit with Recently",
        "+1% to Maximum Fire Resistance"});
    StatEngine engine;
    engine.SetLayer1(input);
    RecentElements recent;
    const auto check = [&](double fire, double cold, double lightning) {
        engine.UpdateLayer2([&](Layer2Input& layer) { layer.recentElementHits = recent.Mask(); });
        POE_CHECK(engine.RebuildIfDirty(EquipmentPack(), {}));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->maxFireResist == fire);
        POE_CHECK(snap->maxColdResist == cold);
        POE_CHECK(snap->maxLightningResist == lightning);
    };
    check(76, 76, 76);
    recent.Record(DamageType::Fire);
    check(78, 76, 76);
    recent.Advance(1);
    recent.Record(DamageType::Cold);
    check(78, 78, 76);
    recent.Advance(1);
    recent.Record(DamageType::Lightning);
    check(78, 78, 78);
    recent.Advance(2);
    check(76, 78, 78);
    recent.Advance(1);
    check(76, 76, 78);
    recent.Advance(1);
    check(76, 76, 76);
}

POE_TEST("Equipment: local breakpoints do not read modifiers on the wearer and clear on unequip")
{
    Layer1Input input;
    input.gemGeneration = 1;
    auto& chest = input.equippedGear[static_cast<std::size_t>(EquipSlot::Body)];
    chest.occupied = true;
    chest.baseArmour = 100;
    chest.baseEnergyShield = 15;
    chest.baseEvasion = 39;
    chest.stats.flatSpirit = 30;
    input.passives = ParseEquipment({
        "+1 to Spirit for every 8 Item Energy Shield on Equipped Body Armour",
        "+1 to Spirit for every 20 Evasion Rating on Equipped Body Armour", "Cannot gain Spirit from Equipment",
        "+1 to Maximum Energy Shield per 12 Item Evasion on Equipped Body Armour",
        "Gain additional maximum Life equal to 100% of the Item Energy Shield on Equipped Body Armour",
        "50% more Armour from Equipped Body Armour"
    });
    input.passives.bodyEvasionIncPct = 100;
    const auto first = EquipmentSnapshot(input);
    POE_CHECK(first->passiveAilments.flatSpirit == 2);
    POE_CHECK(first->passiveAilments.flatEnergyShield == 3);
    POE_CHECK(first->passiveAilments.flatLife == 15);
    chest.stats.localFlatEnergyShield = 1;
    chest.stats.localFlatEvasion = 1;
    const auto next = EquipmentSnapshot(input);
    POE_CHECK(next->maxSpirit == first->maxSpirit + 2);
    chest.occupied = false;
    const auto bare = EquipmentSnapshot(input);
    POE_CHECK(first->maxSpirit == bare->maxSpirit + 2);
    POE_CHECK(first->armour == bare->armour + 150);
    POE_CHECK(!bare->passiveAilments.flatEnergyShield && !bare->passiveAilments.flatLife);
}

POE_TEST("Equipment: a herald explosion counts its own connected red and blue supports")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.enforceGemReadiness = false;
    input.passives = ParseEquipment({ "Skills deal 20% increased Damage per Connected Red Support Gem",
        "Skills have 20% increased Critical Hit Chance per Connected Blue Support Gem", "50% increased Critical Hit Chance" });
    input.passives.heraldDamageIncPct = 30;
    input.passives.heraldBaseCritPct = 10;
    input.slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.HeraldOfIce", .level = 1 } };
    const auto bare = EquipmentSnapshot(input);
    input.slots[0].gem.socketedGems = { { .instanceId = 2, .gemId = "sup.HeavySwing", .level = 1 },
        { .instanceId = 3, .gemId = "sup.Brutality1", .level = 1 }, { .instanceId = 4, .gemId = "sup.SpellEcho", .level = 1 } };
    const auto colours = CountSupportColours(input.slots[0], EquipmentPack());
    POE_CHECK(colours.red > 0 && colours.blue > 0);
    const auto linked = EquipmentSnapshot(input);
    for (const bool connected : { false, true }) {
        const auto increase = [&](const StatSnapshot& s) { return HeraldIncreasePct(DamageType::Cold, s, s.slotStats[0].supportDamage, connected); };
        POE_CHECK_NEAR(increase(*linked) - increase(*bare), 20.0 * colours.red, 1e-9);
    }
    const auto& slot = linked->slotStats[0];
    POE_CHECK_NEAR(HeraldCritChancePct(*bare, &bare->slotStats[0]), 15.0, 1e-9);
    POE_CHECK_NEAR(HeraldCritChancePct(*linked, &slot), 10.0 * (1.5 + 0.2 * colours.blue) * slot.critChanceMoreMult, 1e-9);
    POE_CHECK_NEAR(HeraldCritChancePct(*linked, nullptr), 15.0, 1e-9);

    // 함께 얻는 물리 피해도 같은 증가를 받는다.
    SupportDamage support;
    support.gainAsPhysicalPct = 25;
    const auto physical = [&] {
        return HeraldAttackDamage(DamageType::Cold, 100, 1.0, 1.0, *linked, support, true, false).byType[0].Average();
    };
    const double before = physical();
    support.linkedDamageIncPct = 40;
    POE_CHECK_NEAR(physical() - before, 25 * 0.4, 1e-9);
}

POE_TEST("Equipment: support colours count actual sockets and only a single winning colour")
{
    const auto& pack = EquipmentPack();
    SkillSlot slot;
    slot.occupied = true;
    slot.gem.socketedGems = { { .gemId = "sup.Fork" }, { .gemId = "sup.SpellEcho" } };
    POE_CHECK(CountSupportColours(slot, pack).Dominant() == 0);
    slot.gem.socketedGems.push_back({ .gemId = "gem.Spark", .socketedGems = { { .gemId = "sup.Unleash" } } });
    POE_CHECK(CountSupportColours(slot, pack).Dominant() == 3);
    slot.occupied = false;
    POE_CHECK(CountSupportColours(slot, pack).blue == 0);
    Layer1Input input;
    input.gemGeneration = 1;
    input.passives = ParseEquipment({"+1% to Maximum Cold Resistance per 3 Blue Support Gems Socketed"});
    const auto original = EquipmentSnapshot(input);
    slot.occupied = true;
    input.slots[0] = slot;
    input.slots[1].occupied = true;
    input.slots[1].gem.socketedGems = { { .gemId = "sup.SpellEcho" } };
    const auto blue = EquipmentSnapshot(input);
    POE_CHECK(blue->maxColdResist == original->maxColdResist + 1);
    POE_CHECK(blue->passiveAilments.storm.dominantSupportColour == 3);
    input.slots[1].occupied = false;
    POE_CHECK(EquipmentSnapshot(input)->maxColdResist == original->maxColdResist);
}

POE_TEST("Equipment: highest attribute cannot bypass a level gate and cold bonuses require a tagged skill")
{
    StatSnapshot snap;
    snap.exileLevel = 20;
    snap.str = 80;
    snap.intel = snap.dex = 5;
    GemLevelData row;
    row.levelRequirement = 20;
    row.reqDex = 80;
    row.reqInt = 60;
    POE_CHECK(!MeetsGemRequirements(row, snap));
    snap.highestGemAttribute = true;
    POE_CHECK(MeetsGemRequirements(row, snap));
    ++row.levelRequirement;
    POE_CHECK(!MeetsGemRequirements(row, snap));
    SkillLevelBonuses levels;
    levels.cold = 1;
    const auto& pack = EquipmentPack();
    const auto* cold = pack.FindGem("gem.FrostBolt", 1);
    const auto* lightning = pack.FindGem("gem.Spark", 1);
    POE_CHECK(cold && lightning);
    POE_CHECK(cold->CalculationLevel(1, levels) == 2);
    POE_CHECK(lightning->CalculationLevel(1, levels) == 1);
}

POE_TEST("Equipment: copied companion bonuses retain the immobilised target requirement")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.passives = ParseEquipment({"Increases and Reductions to Companion Damage also apply to you",
        "Companions deal 60% increased Damage against Immobilised Enemies", "Companions deal 20% increased Damage"});
    const auto snap = EquipmentSnapshot(input);
    const auto& p = snap->passiveAilments;
    POE_CHECK(p.incGlobalDamagePct == 20);
    POE_CHECK(p.conditional && p.conditional->hasTargetDamage);
    POE_CHECK(p.conditional->groups.at({PassiveCondition::TargetImmobilised}).incGlobalDamagePct == 60);
    POE_CHECK(!input.passives.conditional);
}

POE_TEST("Equipment: caps and shared resistance sources are applied only once")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.passives = ParseEquipment({ "Modifiers to Maximum Fire Resistance also grant Maximum Cold and Lightning Resistance",
        "Modifiers to Fire Resistance also grant Cold and Lightning Resistance at 50% of their value",
        "+10% to all Elemental Resistances", "+20% to Fire Resistance",
        "+1% to all Maximum Elemental Resistances", "+2% to Maximum Fire Resistance" });
    const auto snap = EquipmentSnapshot(input);
    POE_CHECK(snap->fireResist - snap->coldResist == 10);
    POE_CHECK(snap->coldResist == snap->lightningResist);
    POE_CHECK(snap->maxFireResist == snap->maxColdResist);
    POE_CHECK(snap->maxColdResist == snap->maxLightningResist);
}

POE_TEST("Equipment: replacement regeneration keeps the bypass and removes inherent regeneration")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.passives = ParseEquipment({ "10% of Damage taken bypasses Energy Shield", "No inherent Mana Regeneration",
        "Regenerate Mana equal to 6% of maximum Life per second" });
    const auto snap = EquipmentSnapshot(input);
    POE_CHECK(snap->nativeManaRegenMult == 0.0);
    POE_CHECK(snap->passiveAilments.energyShieldBypassPct == 10.0);
    POE_CHECK(std::abs(snap->manaRegenPerSec - snap->poeMaxLife * 0.06) < 1e-6);
    input.passives.percentManaRegen = 2;
    POE_CHECK(EquipmentSnapshot(input)->manaRegenPerSec == snap->manaRegenPerSec);
    input.passives.bloodMagic = true;
    POE_CHECK(EquipmentSnapshot(input)->manaRegenPerSec == 0);
    PassiveStatTotals legacy;
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("Regenerate Mana equal to 6% of maximum Life per second", legacy));
}

POE_TEST("Equipment: a second charm is free, distinct and cannot trigger a third")
{
    Gen1ItemPack pack;
    std::string error;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/items.json", &error));
    Gen1CharmSystem charms(&pack);
    using Slot = Gen1CharmSystem::CharmSlot;
    const std::array slots{ Slot{0, "charm.Ruby", 40.0}, Slot{1, "charm.Thawing", 0.0}, Slot{2, "charm.Golden", 80.0} };
    const auto p = ParseEquipment({"10% chance when a Charm is used to use another Charm without consuming Charges"});
    charms.SetSlots(slots, 3);
    charms.SetPassives(p);
    bool usedAnother = false;
    POE_CHECK(charms.TryTrigger(Gen1CharmTrigger::FireHit, 100.0, 9.99, &usedAnother));
    POE_CHECK(usedAnother);
    auto views = charms.SlotViews();
    POE_CHECK(views[0].charges == 20 && views[1].charges == 0 && views[1].remainingSec > 0.0);
    POE_CHECK(views[2].remainingSec == 0.0);
    charms.ResetOnRevert();
    charms.SetSlots(slots, 2);
    charms.SetPassives(p);
    POE_CHECK(charms.TryTrigger(Gen1CharmTrigger::FireHit, 100.0, 10.0, &usedAnother));
    POE_CHECK(!usedAnother);
    POE_CHECK(charms.SlotViews()[1].remainingSec == 0.0);
    POE_CHECK(charms.UnequipCharm(1));
    POE_CHECK(charms.ComputeActiveBonuses().emptyGen1CharmSlots == 1);
    Layer1Input input;
    input.gemGeneration = 1;
    input.passives = ParseEquipment({"+40 to Spirit for each of your empty Charm Slots"});
    Layer2Input state;
    state.charmBonuses = charms.ComputeActiveBonuses();
    const auto withEmptySlot = EquipmentSnapshot(input, state);
    charms.SetUnlockedSlots(1);
    POE_CHECK(charms.ComputeActiveBonuses().emptyGen1CharmSlots == 0);
    state.charmBonuses = charms.ComputeActiveBonuses();
    POE_CHECK(withEmptySlot->maxSpirit == EquipmentSnapshot(input, state)->maxSpirit + 40);
}

POE_TEST("Equipment: channelling avoids only the stagger left after the threshold check")
{
    StatSnapshot snap;
    snap.poeMaxLife = 100;
    snap.stunThreshold = 200;
    snap.passiveAilments = ParseEquipment({"50% chance to avoid being Stunned while Channelling"});
    POE_CHECK(snap.StaggerAvoidance() == 0.5);
    POE_CHECK(snap.StaggerAvoidance(true) == 0.75);
    snap.passiveAilments.choiceRules = false;
    POE_CHECK(snap.StaggerAvoidance(true) == 0.5);
}

POE_TEST("Equipment: Traveller's Wisdom requires its source during allocation, changes, load and refunds")
{
    PassiveTreeData data;
    POE_CHECK(data.LoadFromJsonString(R"({
        "meta":{"contentGeneration":1,"gameVersion":"1.0-preview"},
        "classes":[{"id":0,"contentId":"cls.Start","startNodeId":1,"startNeighbors":[11],
            "ascendancies":[{"id":"asc.Pathfinder","startNodeId":3}]}],
        "nodes":[{"id":1,"k":5},{"id":3,"k":6,"asc":"asc.Pathfinder","adj":[46454]},
            {"id":46454,"k":1,"asc":"asc.Pathfinder","adj":[3]},
            {"id":11,"k":7,"attrOptions":[{"id":26297,"name":"Strength","stats":["+5 to Strength"]}]}]
    })"));
    PassiveTreeState state;
    state.ascendancyMilestonesBitmask = 15;
    Config config;
    config.freePassiveRefund = true;
    POE_CHECK(PassiveTree::SelectClass(data, state, 0).ok);
    POE_CHECK(PassiveTree::SelectAscendancy(data, state, "asc.Pathfinder", config).ok);
    POE_CHECK(!PassiveTree::AllocatePath(data, state, {11}, 50, config, 0, {{11,65537}}).ok);
    POE_CHECK(PassiveTree::AllocatePath(data, state, {46454}, 50, config).ok);
    POE_CHECK(PassiveTree::AllocatePath(data, state, {11}, 50, config, 0, {{11,65537}}).ok);
    POE_CHECK(PassiveStatParser::AggregateTree(data, state).incGlobalDamagePct == 5);
    POE_CHECK(PassiveTree::ChangeAttribute(data, state, 11, 65538, 50, config).ok);
    POE_CHECK(PassiveStatParser::AggregateTree(data, state).incEnergyShieldPct == 5);
    POE_CHECK(PassiveTree::ChangeAttribute(data, state, 11, 65539, 50, config).ok);
    POE_CHECK(PassiveStatParser::AggregateTree(data, state).costEfficiencyPct == 5);
    POE_CHECK(PassiveTree::ValidateLoadedTree(data, state, 50, config, 0));
    POE_CHECK(!PassiveTree::RefundNode(data, state, 46454, 50, config).ok);
    POE_CHECK(!PassiveTree::RefundAll(data, state, true, 50, config).ok);
    POE_CHECK(PassiveTree::ChangeAttribute(data, state, 11, 26297, 50, config).ok);
    POE_CHECK(PassiveTree::RefundAll(data, state, true, 50, config).ok);
    POE_CHECK(!PassiveTree::ChangeAttribute(data, state, 11, 65537, 50, config).ok);
    state.attributeSelections[11] = 65537;
    POE_CHECK(!PassiveTree::ValidateLoadedTree(data, state, 50, config, 0));
}

POE_TEST("the paused panel projects totem capacity, aura toggles and refunds from one roster")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.enforceGemReadiness = false;
    input.passives = ParseEquipment({ "20% increased Totem Damage" });
    input.slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.IronWard", .level = 1 } };
    auto& p = input.passives.totems;
    p.extraLimit = 1;
    p.embankments = true;
    TotemState ledger;
    for (const auto kind : { TotemKind::Artillery, TotemKind::Siege }) {
        TotemPlacement req{};
        req.owner = 0x14;
        req.kind = kind;
        req.ownerMaxLife = 400;
        req.validGround = true;
        req.mana = 10;
        const auto plan = ledger.Prepare(p, req);
        POE_CHECK(plan && ledger.Commit(plan->token, p, req, true));
    }
    const auto& pack = EquipmentPack();
    StatEngine engine;
    Config config;
    config.enforceGemRequirements = false;
    engine.SetTotemState(ledger.Presence({}, 100));
    const auto update = [&](unsigned spirit) {
        config.spiritBase = spirit;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        POE_CHECK(!engine.RebuildIfDirty(pack, config));
        return engine.GetSnapshot();
    };
    auto stats = update(150);
    POE_CHECK(stats->reservedSpirit == 0 && stats->totemBonuses.attackSpeedPct == 20);
    POE_CHECK(stats->totemBonuses.immobilisedMorePct == 25);
    p.doubled = p.freePlacement = p.reserve = true;
    stats = update(150);
    POE_CHECK(stats->totemReservedSpirit == 150 && stats->reservedSpirit == 150);
    auto preview = engine.PreviewSpiritToggle(0, 1, pack, config);
    POE_CHECK(preview.requestedSpirit == 180 && !preview.RequestFitsSpirit());
    POE_CHECK(engine.GetSnapshot() == stats && ledger.ReservedSpirit() == 0);
    stats = update(180);
    preview = engine.PreviewSpiritToggle(0, 1, pack, config);
    POE_CHECK(preview.requestedSpirit == 180 && preview.reservedSpirit == 180 && preview.RequestFitsSpirit());
    input.activeAuraMask = 1;
    stats = update(180);
    POE_CHECK(stats->effectiveActiveAuraMask == 1 && stats->reservedSpirit == 180);
    stats = update(179);
    POE_CHECK(stats->effectiveActiveAuraMask == 1 && stats->totemReservedSpirit == 75 && stats->reservedSpirit == 105);
    POE_CHECK(stats->totemBonuses.attackSpeedPct == 0 && stats->totemBonuses.immobilisedMorePct == 25);
    input.activeAuraMask = 0;
    stats = update(149);
    POE_CHECK(stats->totemReservedSpirit == 75);
    preview = engine.PreviewSpiritToggle(0, 1, pack, config);
    POE_CHECK(preview.requestedSpirit == 105 && preview.RequestFitsSpirit());
    p.doubled = p.freePlacement = p.reserve = false;
    p.extraLimit = 0;
    stats = update(150);
    POE_CHECK(stats->reservedSpirit == 0 && stats->totemBonuses.attackSpeedPct == 0);
    POE_CHECK(stats->totemBonuses.immobilisedMorePct == 25);
    p.enabled = false;
    stats = update(150);
    POE_CHECK(stats->reservedSpirit == 0 && stats->totemBonuses == TotemOwnerBonuses{});
    POE_CHECK(ledger.Active().size() == 2 && ledger.Active()[0].remaining == 8);
}
