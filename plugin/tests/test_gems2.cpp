#include "test_harness.h"

#include "core/BowShotState.h"
#include "core/CleanupVerification.h"
#include "core/GemTransaction.h"
#include "core/Gen1ItemStats.h"
#include "core/Gen1SpellDelivery.h"
#include "core/HeraldCore.h"
#include "core/Linger.h"
#include "core/NativeBinding.h"
#include "core/RulesPack.h"
#include "core/StatEngine.h"
#include "core/StormCharge.h"
#include "core/WeaponClass.h"
#include "runtime/AutoTest.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <sstream>

using namespace SkyrimPoE::Core;

namespace
{
    const DataPack& Gems2Pack()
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

    SkillSlot Slot(std::string id, std::initializer_list<const char*> supports)
    {
        SkillSlot slot{ .occupied = true, .gem = { .instanceId = 1, .gemId = std::move(id), .socketCount = 5 } };
        std::uint64_t nextId = 2;
        for (const auto* support : supports) {
            slot.gem.socketedGems.push_back({ .instanceId = nextId++, .gemId = support });
        }
        return slot;
    }
}

POE_TEST("Gems2 grade II supports use native spell, bow, proxy spell and slam paths")
{
    const auto& pack = Gems2Pack();
    const auto spell = Slot(FormatSpellBindingId("Skyrim.esm", 0x12FDA),
        { "sup.Multishot2", "sup.Pierce2", "sup.RapidCasting2" });
    NativeSpellDescriptor projectile;
    projectile.hasDamage = true;
    projectile.isProjectile = true;
    projectile.isRepeatable = true;
    const auto native = ComputeNativeSpellAugment(spell, projectile, pack, nullptr, false);
    POE_CHECK(native.additionalProjectiles == 2 && native.pierceCount == 1 && native.pierceChancePct == 0.0);
    POE_CHECK_NEAR(native.damageMult, 0.75, 1e-9);
    POE_CHECK_NEAR(native.piercedEnemyDamageMult, 1.0, 1e-9);
    POE_CHECK_NEAR(native.castSpeedMult, 1.2 * 0.8, 1e-9);

    const auto bow = Slot("attack:Bow", { "sup.Multishot2", "sup.Pierce2" });
    const auto ranged = ComputeNativeAttackAugment(bow, pack);
    POE_CHECK(ranged.additionalProjectiles == 2 && ranged.pierceCount == 1 && ranged.pierceChancePct == 0.0);
    auto shot = std::make_shared<BowShotSnapshot>();
    shot->supports = ranged;
    BowArrowFlight flight;
    flight.remainingPierce = ranged.pierceCount;
    const auto next = NextBowFlight(flight, 1, 99.0);
    POE_CHECK(next && next->piercedEnemies == 1 && next->remainingPierce == 0);
    POE_CHECK(!NextBowFlight(*next, 2, 0.0));
    POE_CHECK_NEAR(BowHitScale({ 1, shot, flight, true }, 1.0), 0.75 * 0.8, 1e-9);
    POE_CHECK_NEAR(BowHitScale({ 1, shot, *next, true }, 1.0), 0.75 * 0.8, 1e-9);

    Layer1Input layer;
    layer.gemGeneration = 1;
    layer.slots[0] = Slot("gem.Fireball", { "sup.Multishot2", "sup.Pierce2", "sup.RapidCasting2" });
    layer.slots[1] = Slot("gem.Fireball", {});
    layer.slots[1].slotIndex = 1;
    Config config;
    config.enforceGemRequirements = false;
    StatEngine engine;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto snapshot = engine.GetSnapshot();
    const auto& supported = snapshot->slotStats[0];
    const auto& plain = snapshot->slotStats[1];
    const auto* delivery = supported.FindDamageSource(1);
    const auto* basic = plain.FindDamageSource(1);
    POE_CHECK(delivery && basic);
    POE_CHECK(delivery->projectileCount == basic->projectileCount + 2 && delivery->pierceCount == 1);
    POE_CHECK_NEAR(delivery->exactDamageMoreMult, basic->exactDamageMoreMult * 0.75, 1e-9);
    POE_CHECK_NEAR(supported.piercedEnemyDamageMult, 1.0, 1e-9);
    POE_CHECK_NEAR(supported.castTimeSec, plain.castTimeSec / (1.2 * 0.8), 1e-9);

    const auto slam = Slot("attack:MeleeSlam", { "sup.Aftershock2" });
    const auto melee = ComputeNativeAttackAugment(slam, pack);
    POE_CHECK_NEAR(melee.aftershockChancePct, 35.0, 1e-9);
    POE_CHECK_NEAR(ComputeNativeAttackAugment(Slot("attack:MeleeSlam", { "sup.Aftershock1" }), pack).aftershockChancePct,
        25.0, 1e-9);
}

POE_TEST("Gems2 grade I and II cannot share a skill socket group")
{
    const auto& pack = Gems2Pack();
    for (const auto& [root, gradeOne, gradeTwo] : {
        std::tuple{ "gem.Fireball", "sup.Multishot1", "sup.Multishot2" },
        std::tuple{ "gem.Fireball", "sup.Pierce1", "sup.Pierce2" },
        std::tuple{ "gem.Fireball", "sup.RapidCasting1", "sup.RapidCasting2" },
        std::tuple{ "attack:MeleeSlam", "sup.Aftershock1", "sup.Aftershock2" },
    }) {
        const auto empty = Slot(root, {});
        POE_CHECK(GemTransaction::EvaluateSupportForSlot(empty, gradeTwo, pack, 1, true).ok);
        POE_CHECK(!GemTransaction::EvaluateSupportForSlot(Slot(root, { gradeOne }), gradeTwo, pack, 1, true).ok);
        POE_CHECK(!GemTransaction::EvaluateSupportForSlot(Slot(root, { gradeTwo }), gradeOne, pack, 1, true).ok);
    }
}

POE_TEST("Gems2 Poison adds one hit roll and respects guaranteed poison and Brutality")
{
    const auto& pack = Gems2Pack();
    const auto attack = Slot("attack:MeleeStrike", { "sup.Poison1" });
    const auto melee = ComputeNativeAttackAugment(attack, pack);
    POE_CHECK_NEAR(melee.poisonChancePct, 40.0, 1e-9);
    POE_CHECK_NEAR(melee.costMult, 1.2, 1e-9);
    const auto bow = Slot("attack:Bow", { "sup.Poison1" });
    const auto ranged = ComputeNativeAttackAugment(bow, pack);
    POE_CHECK_NEAR(ranged.poisonChancePct, 40.0, 1e-9);
    POE_CHECK_NEAR(ranged.costMult, 1.2, 1e-9);

    NativeSpellDescriptor damage;
    damage.hasDamage = true;
    damage.isRepeatable = true;  // Fire-and-forget spells pay the support surcharge.
    const auto spell = Slot(FormatSpellBindingId("Skyrim.esm", 0x12FDA), { "sup.Poison1" });
    const auto native = ComputeNativeSpellAugment(spell, damage, pack, nullptr, false);
    POE_CHECK_NEAR(native.poisonChancePct, 40.0, 1e-9);
    POE_CHECK_NEAR(native.manaCostMult, 1.2, 1e-9);

    Layer1Input layer;
    layer.gemGeneration = 1;
    layer.slots[0] = Slot("gem.Fireball", { "sup.Poison1" });
    Config config;
    config.enforceGemRequirements = false;
    StatEngine engine;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto cast = BuildGen1CastData(engine.GetSnapshot()->slotStats[0]);
    POE_CHECK(!cast.sources.empty());
    for (const auto& source : cast.sources) {
        POE_CHECK_NEAR(source.ailments.poisonChancePct, 40.0, 1e-9);
    }

    AilmentSystem ailments;
    HitAilmentInput hit;
    hit.skill = BowPrimaryAilmentModifiers(std::nullopt, ranged);
    hit.physHitPoe = 100.0;
    hit.poisonRoll01 = 0.39;
    POE_CHECK(ailments.ApplyHitAilmentsAt(1, hit, 1.0, false).appliedPoison);
    hit.poisonRoll01 = 0.40;
    POE_CHECK(!ailments.ApplyHitAilmentsAt(2, hit, 1.0, false).appliedPoison);
    hit.poisonChancePct = 10.0;
    POE_CHECK(ailments.ApplyHitAilmentsAt(2, hit, 1.0, false).appliedPoison);
    hit.poisonRoll01 = 0;
    hit.physHitPoe = 0.0;
    hit.lightningHitPoe = 100.0;
    POE_CHECK(!ailments.ApplyHitAilmentsAt(3, hit, 1.0, false).appliedPoison);
    hit.physHitPoe = 100.0;
    const auto guaranteed = ResolveBowGemStats(pack, "gem.PoisonBurstArrow", 1);
    POE_CHECK(guaranteed);
    hit.skill = BowPrimaryAilmentModifiers(guaranteed, ranged);
    POE_CHECK(!ailments.ApplyHitAilmentsAt(4, hit, 1.0, false).appliedPoison);
    POE_CHECK(ailments.ApplyPoisonWithoutHitAt(4, hit.physHitPoe, guaranteed->poisonDurationSec, {}, 0, 1.0, false));
    const auto brutal = ComputeNativeAttackAugment(Slot("attack:Bow", { "sup.Brutality1", "sup.Poison1" }), pack);
    hit.skill = BowPrimaryAilmentModifiers(std::nullopt, brutal);
    POE_CHECK(brutal.dealNoChaos && !ailments.ApplyHitAilmentsAt(5, hit, 1.0, false).appliedPoison);
}

POE_TEST("Client 1.0 weapon critical chance raises the base of the weapon")
{
    std::ifstream stream(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/items.json", std::ios::binary);
    auto packJson = nlohmann::json::parse(stream);
    packJson.at("affixes").push_back({
        { "id", "affix.LocalIncreasedCriticalStrikeChance6" }, { "domain", "equipment" }, { "type", "suffix" }, { "level", 73 }, { "tier", 6 },
        { "group", "CriticalStrikeChanceIncrease" }, { "nameEn", "of Unmaking" }, { "nameKo", "of Unmaking" }, { "rollable", true },
        { "addTags", nlohmann::json::array() }, { "weightKey", { "weapon", "default" } }, { "weightVal", { 1, 0 } },
        { "lines", { { { "template", "#% increased Critical Hit Chance" }, { "ranges", { { 57, 66 } } }, { "scope", "local" },
            { "statKey", "local.incCritChancePct" }, { "text", "(57-66)% increased Critical Hit Chance" } } } },
    });
    Gen1ItemPack pack;
    std::string error;
    POE_CHECK(pack.LoadFromJsonString(packJson.dump(), &error));
    Gen1ItemRecord record;
    record.baseId = "base.Tribal_Bow";
    record.itemLevel = 80;
    const Gen1EquipmentCategory category{ Gen1ItemFamily::Bow, std::nullopt };
    const auto plain = ComputeGen1ItemStats(pack, category, 80, &record);
    record.rarity = Gen1Rarity::Rare;
    record.affixes.push_back({ .affixId = "affix.LocalIncreasedCriticalStrikeChance6", .type = Gen1AffixType::Suffix, .values = { 60.0 } });
    const auto sharp = ComputeGen1ItemStats(pack, category, 80, &record);
    POE_CHECK(plain && sharp);
    const double base = plain->local.weapon.critChance;
    POE_CHECK(base > 0.0);
    POE_CHECK_NEAR(sharp->local.weapon.critChance, base * 1.6, 0.006);
    POE_CHECK_NEAR(sharp->local.weaponLocal.hit.critChancePct, base * 0.6, 0.006);
}

POE_TEST("1.0 Tribal Bow raises the shared poison cap at the observed equipment boundary")
{
    constexpr std::string_view text = "Targets can be affected by +1 of your Poisons at the same time";
    PassiveStatTotals tree;
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(text, tree));
    POE_CHECK(tree.additionalPoisonStacks == 0.0);

    const std::filesystem::path itemsFile = std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/items.json";
    std::ifstream stream(itemsFile, std::ios::binary);
    POE_CHECK(stream.good());
    auto packJson = nlohmann::json::parse(stream);
    auto& bases = packJson.at("bases");
    const auto bow = std::find_if(bases.begin(), bases.end(), [](const auto& base) {
        return base.at("id") == "base.Tribal_Bow";
    });
    POE_CHECK(bow != bases.end() && bow->at("implicitLines").empty());
    Gen1ItemRecord record;
    record.baseId = "base.Tribal_Bow";
    record.itemLevel = 30;
    const Gen1EquipmentCategory category{ Gen1ItemFamily::Bow, std::nullopt };
    Gen1ItemPack baseline;
    POE_CHECK(baseline.LoadFromJsonString(packJson.dump()));
    const auto legacyItem = ComputeGen1ItemStats(baseline, category, 30, &record);
    POE_CHECK(legacyItem && legacyItem->global.additionalPoisonStacks == 0.0);
    bow->at("implicitLines").push_back({
        { "scope", "global" }, { "statKey", "additionalPoisonStacks" },
        { "template", "Targets can be affected by +# of your Poisons at the same time" },
        { "text", std::string(text) }, { "ranges", {{1, 1}} },
    });
    Gen1ItemPack trial;
    POE_CHECK(trial.LoadFromJsonString(packJson.dump()));
    record.implicitValues = {1};
    const auto item = ComputeGen1ItemStats(trial, category, 30, &record);
    POE_CHECK(item);
    PassiveStatTotals equipped;
    equipped.Merge(item->global);
    POE_CHECK(equipped.additionalPoisonStacks == 1.0);
    const auto bonus = static_cast<std::uint32_t>(equipped.additionalPoisonStacks);
    const auto& rules = ActiveRuleValues();
    POE_CHECK(rules.poison.baseMaxStacks == 1);
    const auto damageRatio = rules.poison.damagePercentPerMinute / 6000.0;
    const auto duration = rules.poison.durationSeconds;

    AilmentSystem ailments;
    HitAilmentInput hit;
    hit.physHitPoe = 100;
    hit.poisonChancePct = 100;
    hit.additionalPoisonStacks = bonus;
    POE_CHECK(ailments.ApplyHitAilmentsAt(1, hit, 0, false).appliedPoison);
    POE_CHECK(ailments.ApplyPoisonWithoutHitAt(1, 70, duration, {}, 0, 0, false, bonus));
    POE_CHECK(ailments.ApplyPoisonWithoutHitAt(1, 40, duration, {}, 0, 0, false, bonus));
    POE_CHECK(ailments.GetState(1)->activePoisonCount == 2);
    // Removing the bow never changes damage already accrued. Weaker poisons remain in the normal buffer.
    POE_CHECK_NEAR(ailments.TickActorAt(1, 0.25, false, 0).chaosPoeDamage, 170 * damageRatio * 0.25, 1e-9);
    POE_CHECK(ailments.GetState(1)->activePoisonCount == 1);
    POE_CHECK_NEAR(ailments.TickActorAt(1, 0.50, false, bonus).chaosPoeDamage, 100 * damageRatio * 0.25, 1e-9);
    POE_CHECK(ailments.GetState(1)->activePoisonCount == 2);
    POE_CHECK_NEAR(ailments.TickActorAt(1, 0.75, false, bonus).chaosPoeDamage, 170 * damageRatio * 0.25, 1e-9);

    // A spread poison shares the recipient's current cap with other poisons.
    const auto captured = ailments.CapturePoisonsForSpread(1, 0.75, false);
    POE_CHECK(captured.size() == 3 && captured[0].magnitude > captured[1].magnitude && captured[1].magnitude > captured[2].magnitude);
    const auto* source = &captured.front();
    POE_CHECK(ailments.ApplyPoisonWithoutHitAt(2, 70, duration, {}, 0, 0.75, false));
    POE_CHECK(ailments.ApplySpreadPoisonAt(2, *source, 0, 1, 0, 0.75, false, bonus));
    POE_CHECK(ailments.GetState(2)->activePoisonCount == 2);
    POE_CHECK_NEAR(ailments.TickActorAt(2, 1.00, false).chaosPoeDamage, 170 * damageRatio * 0.25, 1e-9);

    // Both packs keep the base cap when there is no additional equipment bonus.
    hit.additionalPoisonStacks.reset();
    POE_CHECK(ailments.ApplyHitAilmentsAt(3, hit, 0, false).appliedPoison);
    POE_CHECK(ailments.ApplyPoisonWithoutHitAt(3, 70, duration, {}, 0, 0, false));
    POE_CHECK(ailments.GetState(3)->activePoisonCount == 1);
    POE_CHECK_NEAR(ailments.TickActorAt(3, 0.25, false).chaosPoeDamage, 100 * damageRatio * 0.25, 1e-9);
}

POE_TEST("Gems2 Brutality alone blocks passive poison on physical spell hits")
{
    const auto& pack = Gems2Pack();
    Config config;
    config.enforceGemRequirements = false;
    Layer1Input layer;
    layer.gemGeneration = 1;
    layer.passives.poe2 = true;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("20% chance to Poison on Hit", layer.passives));
    StatEngine engine;
    AilmentSystem ailments;
    for (const bool brutality : { false, true }) {
        layer.slots[0] = brutality ? Slot("gem.Fireball", { "sup.Brutality1" }) : Slot("gem.Fireball", {});
        engine.SetLayer1(layer);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto snap = engine.GetSnapshot();
        const auto cast = BuildGen1CastData(snap->slotStats[0]);
        POE_CHECK(!cast.sources.empty());
        const auto& source = cast.sources.front();
        POE_CHECK_NEAR(source.ailments.poisonChancePct, 0.0, 1e-9);
        POE_CHECK_NEAR(snap->poisonChancePct, 20.0, 1e-9);
        HitAilmentInput hit;
        hit.physHitPoe = 100.0;
        hit.poisonChancePct = snap->poisonChancePct;
        hit.poisonRoll01 = 0.0;
        hit.skill = source.ailments;
        POE_CHECK(ailments.ApplyHitAilmentsAt(brutality ? 2 : 1, hit, 1.0, false).appliedPoison == !brutality);
    }
}

POE_TEST("Gems2 Stormcaller charge ends with the bolt whatever the wait is")
{
    // 기본 1.5초, 지속시간 증가와 감소. 빛이 커지는 구간은 언제나 번개 직전의 같은 길이다.
    for (const double wait : { 1.5, 2.4, 1.0 }) {
        POE_CHECK(!(StormCharge{ wait, kStormChargeSec + 0.01 }.Swelling()));
        POE_CHECK((StormCharge{ wait, kStormChargeSec - 0.01 }.Swelling()));
        POE_CHECK_NEAR((StormCharge{ wait, wait }.SparkScale()), 0.7, 1e-6);
        POE_CHECK_NEAR((StormCharge{ wait, wait / 2 }.SparkScale()), 0.85, 1e-6);
        POE_CHECK_NEAR((StormCharge{ wait, 0.0 }.SparkScale()), 1.0, 1e-6);
    }
    // 소리보다 짧게 기다리면 박히자마자 난다.
    POE_CHECK(!(StormCharge{ 1.5, 1.5 }.Audible()));
    POE_CHECK((StormCharge{ 1.0, 1.0 }.Audible()));
    POE_CHECK_NEAR((StormCharge{ 0.0, 0.0 }.SparkScale()), 1.0, 1e-6);
}

POE_TEST("Gems2 Stormcaller reads both stat sets and commits terrain and actor arrows once")
{
    const auto& pack = Gems2Pack();
    const auto level1 = ResolveBowGemStats(pack, "gem.StormcallerArrow", 1);
    const auto level20 = ResolveBowGemStats(pack, "gem.StormcallerArrow", 20);
    POE_CHECK(level1 && level1->stormcallerBolt && level20 && level20->stormcallerBolt);
    POE_CHECK(level1->effect == BowGemEffect::StormcallerBolt);
    POE_CHECK_NEAR(level1->attackDamageMult, 0.20, 1e-9);
    POE_CHECK_NEAR(level1->attackSpeedMult, 0.80, 1e-9);
    POE_CHECK_NEAR(level1->stormcallerBolt->delaySec, 1.5, 1e-9);
    POE_CHECK_NEAR(level1->stormcallerBolt->attackDamageMult, 0.90, 1e-9);
    POE_CHECK_NEAR(level1->radiusSkyrim, 150.0, 1e-9);
    POE_CHECK_NEAR(level1->stormcallerBolt->shockRadiusSkyrim, 150.0, 1e-9);
    POE_CHECK_NEAR(level20->stormcallerBolt->attackDamageMult, 2.81, 1e-9);
    POE_CHECK_NEAR(level20->radiusSkyrim, 240.0, 1e-9);
    POE_CHECK_NEAR(level20->stormcallerBolt->shockRadiusSkyrim, 300.0, 1e-9);
    POE_CHECK_NEAR(level1->primaryElementFraction, 0.8, 1e-9);
    POE_CHECK_NEAR(level1->effectElementFraction, 1.0, 1e-9);
    POE_CHECK_NEAR(level1->manaCost, 7.0, 1e-9);
    POE_CHECK_NEAR(level20->manaCost, 50.0, 1e-9);

    BowShotSnapshot shot;
    shot.input = { std::uint8_t{0}, InputSource::Assigned, InputDisabledReason::None, "gem.StormcallerArrow", 1 };
    shot.weaponId = 0x123;
    shot.gemStats = level1;
    shot.cost.magicka = 7.0;
    BowShotState state;
    state.PublishResources(100.0, 100.0);
    const auto volley = state.Begin(shot, 0.0);
    POE_CHECK(volley && state.AttachArrow(volley, 1, {}, 0.0) && state.AttachArrow(volley, 2, {}, 0.0));
    state.FinishLaunch(volley);
    const auto terrain = state.TakeTerrainImpact(1, 0.1);
    POE_CHECK(terrain && terrain->applyEffects);
    POE_CHECK(!state.TakeTerrainImpact(1, 0.1));
    const auto actor = state.TakeActorHit(2, 0.1, 3, false, true);
    POE_CHECK(actor && actor->applyEffects);
    POE_CHECK(!state.TakeActorHit(2, 0.1, 3, false, true));
    POE_CHECK_NEAR(state.TakeCommittedCost().magicka, 7.0, 1e-9);
    POE_CHECK_NEAR(state.TakeCommittedCost().magicka, 0.0, 1e-9);
    state.Reset();
    POE_CHECK(!state.TakeTerrainImpact(2, 0.1));
}

POE_TEST("Gems2 Stormcaller shock roll uses bolt chance and damage and spreads the new shock")
{
    const auto gem = ResolveBowGemStats(Gems2Pack(), "gem.StormcallerArrow", 1);
    POE_CHECK(gem && gem->stormcallerBolt);
    const auto modifiers = gem->effectAilments;
    POE_CHECK_NEAR(modifiers.shockChanceMorePct, 500.0, 1e-9);
    POE_CHECK_NEAR(modifiers.shockDamageMorePct, 50.0, 1e-9);
    const auto& shock = ActiveRuleValues().shock;
    const double threshold = 100.0;
    const double lightning = 1.0;
    const double withBolt = ThresholdAilmentChance(lightning * 1.5, threshold, shock.chanceMultiplier, 0.0, 0.0, 6.0);
    const double chanceOnly = ThresholdAilmentChance(lightning, threshold, shock.chanceMultiplier, 0.0, 0.0, 6.0);
    POE_CHECK(withBolt > chanceOnly && withBolt < 100.0);
    HitAilmentInput in;
    in.lightningHitPoe = lightning;
    in.targetAilmentThresholdPoe = threshold;
    in.shockRoll01 = (withBolt + chanceOnly) / 200.0;
    in.skill = modifiers;
    AilmentSystem ailments;
    const auto result = ailments.ApplyHitAilmentsAt(1, in, 1.0, false);
    POE_CHECK(result.appliedShock && result.shock.remaining > 0.0);
    in.skill.shockDamageMorePct = 0.0;
    POE_CHECK(!ailments.ApplyHitAilmentsAt(2, in, 1.0, false).appliedShock);
    POE_CHECK(ailments.ApplySpreadShockAt(2, result.shock, 1.0, false));
    POE_CHECK_NEAR(ailments.ShockDamageMultiplier(2), ailments.ShockDamageMultiplier(1), 1e-9);
    (void)ailments.TickActorAt(2, 1.0 + result.shock.remaining + 0.01, false);
    POE_CHECK_NEAR(ailments.ShockDamageMultiplier(2), 1.0, 1e-9);
}

POE_TEST("Gems2 Plague spreads on poisoned player kills and reserves Spirit with an eligible weapon")
{
    const auto& pack = Gems2Pack();
    const ActiveHeralds plague{ .plagueLevel = 1 };
    POE_CHECK(!EvaluateHeraldKill({ .source = KillSource::WeaponHit }, plague, pack).plague);
    const KillEvent poisonKill{ .source = KillSource::WeaponHit, .victimPoisoned = true };
    POE_CHECK(!EvaluateHeraldKill(poisonKill, {}, pack).plague);
    const auto result = EvaluateHeraldKill(poisonKill, plague, pack);
    const auto level20 = EvaluateHeraldKill(poisonKill, { .plagueLevel = 20 }, pack);
    POE_CHECK(result.plague && level20.plague);
    POE_CHECK(result.plague->radius == 15.0 && result.plague->hinderChancePct == 10.0);
    POE_CHECK(level20.plague->radius == 18.0 && level20.plague->hinderChancePct == 29.0);
    POE_CHECK(result.plague->enemiesPerPoison == 0 && level20.plague->enemiesPerPoison == 0);

    Config config;
    config.enforceGemRequirements = false;
    config.spiritBase = 100;
    Layer1Input layer;
    layer.gemGeneration = 1;
    layer.activeAuraMask = 1;
    layer.slots[0] = Slot("gem.HeraldOfPlague", {});
    layer.mainHandPoeTypes = PoeWeaponTypes(SkyrimWeaponKind::OneHandSword);
    POE_CHECK(GemTransaction::EvaluateSupportForSlot(layer.slots[0], "sup.DeadlyHerald", pack, 1, false).ok);
    StatEngine engine;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    auto snap = engine.GetSnapshot();
    POE_CHECK(snap->reservedSpirit == 30 && snap->poe2HeraldActive && snap->poe2HeraldPlagueActive);
    layer.slots[0] = Slot("gem.HeraldOfPlague", { "sup.DeadlyHerald" });
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    snap = engine.GetSnapshot();
    POE_CHECK(snap->reservedSpirit == 50 && snap->slotStats[0].auraActive && snap->slotStats[0].dealNoDamage);
    layer.mainHandPoeTypes = PoeWeaponTypes(SkyrimWeaponKind::NotAWeapon);
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    snap = engine.GetSnapshot();
    POE_CHECK(snap->reservedSpirit == 0 && snap->requestedSpirit == 50 && !snap->poe2HeraldActive);
    POE_CHECK(snap->weaponBlockedAuraMask == 1 && !snap->slotStats[0].auraActive);
    layer.activeAuraMask = 0;
    layer.mainHandPoeTypes = PoeWeaponTypes(SkyrimWeaponKind::OneHandSword);
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    POE_CHECK(engine.GetSnapshot()->requestedSpirit == 0);
}

POE_TEST("Gems2 a spread poison keeps its strength and does not revisit targets")
{
    AilmentSystem ailments;
    POE_CHECK(ailments.CapturePoisonsForSpread(1, 1.0, false).empty());
    POE_CHECK(ailments.ApplyPoisonWithoutHitAt(1, 70.0, 5.0, {}, 0.0, 1.0, false));
    POE_CHECK(ailments.ApplyPoisonWithoutHitAt(1, 100.0, 2.0, {}, 0.0, 1.0, false));
    const auto captured = ailments.CapturePoisonsForSpread(1, 1.5, false);
    POE_CHECK(captured.size() == 2);
    const auto* source = &captured.front();
    POE_CHECK_NEAR(source->remaining, 1.5, 1e-9);
    POE_CHECK_NEAR(source->originalDuration, 2.0, 1e-9);
    POE_CHECK(ailments.ApplySpreadPoisonAt(2, *source, 10.0, 0.09, 0.0, 1.5, false));
    POE_CHECK(ailments.ApplySpreadPoisonAt(3, *source, 10.0, 0.10, 0.0, 1.5, false));
    POE_CHECK_NEAR(ailments.GetState(2)->debuffs.hinderSeconds, 4.0, 1e-9);
    POE_CHECK_NEAR(ailments.GetState(3)->debuffs.hinderSeconds, 0.0, 1e-9);
    const auto again = ailments.CapturePoisonsForSpread(2, 1.5, false);
    POE_CHECK(again.size() == 1 && again.front().magnitude == source->magnitude);
    const auto* next = &again.front();
    POE_CHECK(!ailments.ApplySpreadPoisonAt(1, *next, 100.0, 0.0, 0.0, 1.5, false));
    POE_CHECK(!ailments.ApplySpreadPoisonAt(3, *next, 100.0, 0.0, 0.0, 1.5, false));
    POE_CHECK(ailments.ApplySpreadPoisonAt(4, *next, 100.0, 0.0, 0.0, 1.5, false));
    const auto dealt = ailments.TickActorAt(2, 3.51, false);
    POE_CHECK_NEAR(dealt.chaosPoeDamage, 2.0 * source->magnitude, 1e-9);
}

POE_TEST("Gems2 Plague spreads the strongest poison to everyone in 0.5 and each poison to a limited number in 1.0")
{
    const std::vector<AilmentSystem::PoisonSpreadTarget> targets{ { 2 }, { 3 }, { 4 }, { 5 }, { 6 } };
    const auto poisons = [](AilmentSystem& ailments, std::uint32_t actorId) {
        return ailments.CapturePoisonsForSpread(actorId, 1.5, false).size();
    };
    const auto spread = [&](AilmentSystem& ailments, unsigned enemiesPerPoison) {
        POE_CHECK(ailments.ApplyPoisonWithoutHitAt(1, 70.0, 5.0, {}, 0.0, 1.0, false));
        POE_CHECK(ailments.ApplyPoisonWithoutHitAt(1, 100.0, 2.0, {}, 0.0, 1.0, false));
        return ailments.SpreadPoisonsAt(ailments.CapturePoisonsForSpread(1, 1.5, false), targets, enemiesPerPoison,
            10.0, [] { return 0.09; }, 0.0, 1.5);
    };
    AilmentSystem old;
    POE_CHECK(spread(old, 0) == (std::vector<std::uint32_t>{ 2, 3, 4, 5, 6 }));
    for (std::uint32_t actorId = 2; actorId <= 6; ++actorId) POE_CHECK(poisons(old, actorId) == 1);

    AilmentSystem ailments;
    POE_CHECK(spread(ailments, 3) == (std::vector<std::uint32_t>{ 2, 3, 4 }));
    for (std::uint32_t actorId = 2; actorId <= 4; ++actorId) {
        POE_CHECK(poisons(ailments, actorId) == 2);
        POE_CHECK_NEAR(ailments.GetState(actorId)->debuffs.hinderSeconds, 4.0, 1e-9);
    }
    POE_CHECK(poisons(ailments, 5) == 0 && poisons(ailments, 6) == 0);
    // The next kill skips the enemies each poison has already reached, and stops when none are left.
    const std::vector<AilmentSystem::PoisonSpreadTarget> around{ { 1 }, { 3 }, { 4 }, { 5 }, { 6 } };
    const auto next = ailments.SpreadPoisonsAt(ailments.CapturePoisonsForSpread(2, 1.5, false), around, 3,
        0.0, [] { return 1.0; }, 0.0, 1.5);
    POE_CHECK(next == (std::vector<std::uint32_t>{ 5, 6 }));
    POE_CHECK(poisons(ailments, 3) == 2 && poisons(ailments, 5) == 2 && poisons(ailments, 6) == 2);
}

POE_TEST("Gems2 an existing starter ledger receives every later gem exactly once")
{
    std::vector<std::string> granted;
    for (const auto& row : kGen1StarterExpectations) {
        if (row.localFormId < 0x00093Au) granted.emplace_back(row.contentId);
    }
    POE_CHECK(granted.size() == 39);
    std::vector<std::string> delivered;
    const auto give = [&](const GemForms::StarterContentItem& row) -> std::optional<std::int32_t> {
        delivered.emplace_back(row.contentId);
        return 1;
    };
    const auto ready = GemForms::ReadyStarterContent(1);
    POE_CHECK(GemForms::ApplyStarterGrant(1, ready, true, granted, give).GrantedCount() == 11);
    POE_CHECK(delivered == (std::vector<std::string>{ "sup.Multishot2", "sup.Pierce2", "sup.Aftershock2",
        "sup.RapidCasting2", "gem.StormcallerArrow", "sup.Poison1", "gem.HeraldOfPlague",
        "sup.EnduringImpact1", "sup.EnduringImpact2", "gem.CombatFrenzy", "gem.ChargeRegulation" }));
    POE_CHECK(GemForms::ApplyStarterGrant(1, ready, true, granted, give).GrantedCount() == 0);
    POE_CHECK(granted.size() == 50 && delivered.size() == 11);
}

POE_TEST("Gems2 marker requires a protected p4b_save session")
{
    using SkyrimPoE::Runtime::AutoTestMarker::ParseMarker;
    std::istringstream valid("only=gems2\ntemp_save=gems2_probe\nquit=true\n");
    const auto parsed = ParseMarker(valid);
    POE_CHECK(parsed && parsed->gems2Only && parsed->UsesTestSession());
    POE_CHECK(parsed->baselineSave == "p4b_save" && parsed->EffectiveOutSave() == "gems2_probe_final");
    for (const auto* marker : { "only=gems2\nsave=other\nquit=true\n", "only=gems2\nquit=false\n",
        "only=gems2\nout_save=P4B_SAVE.ess\nquit=true\n", "only=passive3\nonly=gems2\nquit=true\n" }) {
        std::istringstream invalid(marker);
        POE_CHECK(!ParseMarker(invalid));
    }
}

POE_TEST("Showcase marker runs one group of scenes and rejects an unknown one")
{
    using SkyrimPoE::Runtime::AutoTestMarker::ParseMarker;
    using SkyrimPoE::Runtime::AutoTestMarker::ShowcaseScenes;
    std::istringstream gems("only=showcase\nscenes=gems\nout_save=showcase_probe\nquit=true\n");
    const auto parsed = ParseMarker(gems);
    POE_CHECK(parsed && parsed->showcaseScenes == ShowcaseScenes::Gems);
    POE_CHECK(parsed->UsesGemScenes());
    for (const auto& [name, scenes] : { std::pair{ "popular", ShowcaseScenes::Popular }, std::pair{ "conditions", ShowcaseScenes::Conditions }, std::pair{ "impacts", ShowcaseScenes::Impacts }, std::pair{ "eviscerate", ShowcaseScenes::Eviscerate }, std::pair{ "combo", ShowcaseScenes::Combo } }) {
        std::istringstream part(std::format("only=showcase\nscenes={}\nout_save=showcase_probe\nquit=true\n", name));
        const auto only = ParseMarker(part);
        POE_CHECK(only && only->showcaseScenes == scenes && only->UsesGemScenes());
    }
    std::istringstream skill("only=showcase\nscenes=skill\ngem=gem.Fireball\nout_save=showcase_probe\nquit=true\n");
    const auto one = ParseMarker(skill);
    POE_CHECK(one && one->showcaseScenes == ShowcaseScenes::Skill && one->showcaseGem == "gem.Fireball" && one->UsesGemScenes());
    std::istringstream coc("only=showcase\nscenes=coc\nout_save=showcase_probe\nquit=true\n");
    const auto measured = ParseMarker(coc);
    POE_CHECK(measured && measured->showcaseScenes == ShowcaseScenes::Coc);
    for (const auto* marker : { "only=showcase\nscenes=gem\nout_save=showcase_probe\nquit=true\n", "only=showcase\nscenes=skill\nout_save=showcase_probe\nquit=true\n", "only=gems2\nscenes=gems\nquit=true\n" }) {
        std::istringstream invalid(marker);
        POE_CHECK(!ParseMarker(invalid));
    }
}

POE_TEST("Gems2 non-weapon player kills spread Plague without modifying the Thunder storm")
{
    const auto& pack = Gems2Pack();
    const ActiveHeralds all{ .iceLevel = 1, .ashLevel = 1, .thunderLevel = 1, .plagueLevel = 1 };
    KillEvent event{ .source = KillSource::WeaponHit, .victimFrozen = true, .victimShocked = true,
        .killingBlowDamage = 50.0, .lifeBeforeBlow = 10.0, .victimMaxLife = 100.0, .victimPoisoned = true };
    const auto weaponKill = EvaluateHeraldKill(event, all, pack);
    POE_CHECK(weaponKill.ice && weaponKill.ash && weaponKill.thunder && weaponKill.plague);

    ThunderState thunder;
    thunder.OnKill(weaponKill, 1);
    const auto pending = thunder.RemainingHits();
    for (const auto source : { KillSource::Spell, KillSource::DamageOverTime, KillSource::HeraldEffect, KillSource::Other }) {
        event.source = source;
        event.playerFinalBlow = source == KillSource::Other;
        const auto result = EvaluateHeraldKill(event, all, pack);
        POE_CHECK(result.plague && !result.ice && !result.ash && !result.thunder);
        thunder.OnKill(result, 1);
        POE_CHECK(thunder.RemainingHits() == pending);
    }
    event.playerFinalBlow = false;
    POE_CHECK(!EvaluateHeraldKill(event, all, pack).plague);
}

POE_TEST("P3b4 active Gen1 charms grant movement speed and expiration removes it")
{
    const auto& pack = Gems2Pack();
    Layer1Input layer;
    layer.gemGeneration = 1;
    layer.passives.poe2 = true;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("10% increased Movement Speed while you have an active Charm", layer.passives));
    StatEngine engine;
    Config config;
    engine.SetLayer1(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const double baseline = engine.GetSnapshot()->incMovementSpeedPct;
    engine.UpdateLayer2([](Layer2Input& l2) { l2.charmBonuses.activeGen1CharmIds = { "charm.Ruby" }; });
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    POE_CHECK(engine.GetSnapshot()->gen1CharmActive);
    POE_CHECK_NEAR(engine.GetSnapshot()->incMovementSpeedPct, baseline + 10.0, 1e-9);
    engine.UpdateLayer2([](Layer2Input& l2) { l2.charmBonuses.activeGen1CharmIds.clear(); });
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    POE_CHECK_NEAR(engine.GetSnapshot()->incMovementSpeedPct, baseline, 1e-9);
}

POE_TEST("Gem quality adds whole numbers to the stat sets it names and leaves the original gem alone")
{
    // 0.5 팩에도 품질 표가 있다. 화면과 저장에는 품질이 늘 0이라 쓰이지 않지만 계산 규칙은 같다.
    const auto& pack = Gems2Pack();
    const auto* arc = pack.FindGem("gem.Arc", 1);
    POE_CHECK(arc && arc == pack.FindGem("gem.Arc", 1, 0) && !arc->qualityStats.empty());
    const auto& line = arc->qualityStats.front();
    const auto chains = [&](std::uint8_t quality) {
        const auto* gem = pack.FindGem("gem.Arc", 1, quality);
        POE_CHECK(gem && gem->statSets.front().GetEffectiveStat(1, line.key) == gem->GetLevel(1)->GetStat(line.key));
        return gem->GetLevel(1)->GetStat(line.key);
    };
    const double base = chains(0);
    for (const int quality : { 1, 7, 10, 19, 20, 255 }) {
        const double added = std::floor(line.perQuality * quality + 1e-9);
        POE_CHECK_NEAR(line.At(static_cast<std::uint8_t>(quality)), added, 1e-9);
        POE_CHECK_NEAR(chains(static_cast<std::uint8_t>(quality)) - base, added, 1e-9);
    }
    POE_CHECK_NEAR(chains(0), base, 1e-9);
    POE_CHECK(pack.FindGem("gem.Arc", 1, 20) == pack.FindGem("gem.Arc", 1, 20) && !pack.FindGem("gem.Missing", 1, 20));

    // 순번을 적은 줄은 그 statSet에만 더한다.
    const auto* plain = pack.FindGem("gem.BallLightning", 1);
    const auto* ball = pack.FindGem("gem.BallLightning", 1, 20);
    POE_CHECK(plain && ball && !ball->qualityStats.empty() && ball->qualityStats.front().statSets == std::vector<std::size_t>{ 0 });
    const auto& radius = ball->qualityStats.front();
    for (std::size_t i = 0; i < ball->statSets.size(); ++i) {
        POE_CHECK_NEAR(ball->statSets[i].GetEffectiveStat(1, radius.key) - plain->statSets[i].GetEffectiveStat(1, radius.key),
            i == 0 ? radius.At(20) : 0.0, 1e-9);
    }
}

POE_TEST("Skill ailment modifiers lengthen shock, strengthen poison and build stun only for that hit")
{
    const auto apply = [](const SkillAilmentModifiers& skill) {
        HitAilmentInput in;
        in.lightningHitPoe = 1000.0;
        in.chaosHitPoe = 100.0;
        in.poisonChancePct = 100.0;
        in.shockRoll01 = in.poisonRoll01 = 0.0;
        in.targetAilmentThresholdPoe = 100.0;
        in.skill = skill;
        AilmentSystem ailments;
        const auto result = ailments.ApplyHitAilmentsAt(1, in, 1.0, false);
        POE_CHECK(result.appliedShock && result.appliedPoison);
        return std::pair{ result.shock.remaining, ailments.TickActorAt(1, 1.5, false).chaosPoeDamage };
    };
    const auto [shock, poison] = apply({});
    const auto longer = apply({ .shockDurationIncPct = 30.0 });
    const auto stronger = apply({ .poisonEffectMorePct = 10.0 });
    POE_CHECK(shock > 0.0 && poison > 0.0);
    POE_CHECK_NEAR(longer.first, shock * 1.3, 1e-9);
    POE_CHECK_NEAR(longer.second, poison, 1e-9);
    POE_CHECK_NEAR(stronger.first, shock, 1e-9);
    POE_CHECK_NEAR(stronger.second, poison * 1.1, 1e-9);

    const auto stuns = [](double more, double inc) {
        HitAilmentInput hit;
        hit.heavyStunHitPoe = 40.0 / ActiveRuleValues().heavyStun.damageScale;  // 규칙 배율을 곱하면 40
        hit.targetPoiseThresholdPoe = 100.0;
        hit.stunBuildupIncPct = inc;
        hit.skill.stunBuildupMorePct = more;
        AilmentSystem ailments;
        return ailments.ApplyHitAilments(1, hit).appliedHeavyStun;
    };
    // 누적 40은 한계 100을 못 채우지만 200% 증폭이면 120이 되어 채운다. 증가와는 곱한다(40 × 1.5 × 1.6 = 96, × 1.7 = 102).
    POE_CHECK(!stuns(0.0, 0.0) && stuns(200.0, 0.0));
    POE_CHECK(!stuns(60.0, 50.0) && stuns(70.0, 50.0));
}

POE_TEST("Damage against chilled enemies multiplies the hit but not the ailments it causes")
{
    constexpr auto cold = static_cast<std::size_t>(DamageType::Cold);
    TargetAilmentHitDamage target;
    POE_CHECK(!target.HasModifiers());
    target.againstChilledMorePct = 20.0;
    POE_CHECK(target.HasModifiers());
    ActorAilmentState enemy;
    for (const bool chilled : { false, true }) {
        enemy.chillRemaining = chilled ? 1.0 : 0.0;
        DamagePacket hit, ailments;
        hit.byType[cold] = { 40, 80 };
        POE_CHECK(ResolveTargetAilmentHit(hit, target, &enemy, ailments, {}) == chilled);
        POE_CHECK_NEAR(hit.byType[cold].min, chilled ? 48.0 : 40.0, 1e-9);
        POE_CHECK_NEAR(hit.byType[cold].max, chilled ? 96.0 : 80.0, 1e-9);
        POE_CHECK_NEAR(ailments.byType[cold].Average(), 60.0, 1e-9);
    }
}

POE_TEST("Gems2 what an explosion leaves behind does not pile up in one place")
{
    using enum LingerKind;
    POE_CHECK(LingerOf("gem.IceNova") == Ice && LingerOf("IceNova") == Ice);
    POE_CHECK(LingerOf("gem.Fireball") == Fireball && LingerOf("Fireball") == Fire);
    POE_CHECK(LingerOf("gem.FrostBolt") == Frost);
    POE_CHECK(!LingerOf("gem.Snap") && !LingerOf("ShockNova") && !LingerOf(""));

    LingerField field;
    POE_CHECK(field.Admit(Fire, 0, 0, 0, 170));
    POE_CHECK(!field.Admit(Fire, 40, 0, 0, 170));   // 같은 자리
    POE_CHECK(field.Admit(Fire, 170, 0, 0, 170));   // 옆자리
    POE_CHECK(field.Admit(Fire, 0, 0, 400, 170));   // 위층
    POE_CHECK(field.Admit(Frost, 0, 0, 0, 170));    // 다른 주문
    POE_CHECK(field.Admit(Fire, 0, 0, 0, 340));     // 훨씬 넓은 폭발
    field.Advance(TimingOf(Fire).clearSec + 0.01);
    POE_CHECK(field.Admit(Fire, 0, 0, 0, 170));     // 옅어진 뒤

    // 화염구의 연기는 폭발의 일부다. 함께 날아간 여러 발은 하나로 치고, 이어 쏜 것은 폭발마다 난다.
    POE_CHECK(field.Admit(Fireball, 0, 0, 0, 170) && !field.Admit(Fireball, 20, 0, 0, 170));
    field.Advance(0.6);
    POE_CHECK(field.Admit(Fireball, 0, 0, 0, 170));

    // 다 사라지면 자리를 비우고, 한꺼번에 많이 터져도 상한을 넘지 않는다.
    field.Advance(10.0);
    POE_CHECK(field.Alive() == 0);
    int drawn = 0;
    for (int i = 0; i < 40; ++i) drawn += field.Admit(Storm, i * 1000.0, 0, 0, 150);
    POE_CHECK(drawn == static_cast<int>(LingerField::kMaxOfKind));
    // 오래 남는 번개 자국이 많아도 전령의 여운은 그린다.
    POE_CHECK(field.Admit(HeraldIce, 0, 0, 0, 160) && field.Admit(HeraldAsh, 0, 0, 0, 120));
    for (int i = 0; i < 40; ++i) (void)field.Admit(Slam, i * 1000.0, 0, 0, 140);
    POE_CHECK(field.Alive() == LingerField::kMaxAlive);
    field.Clear();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    POE_CHECK(!field.Admit(Ice, 0, 0, 0, 0) && !field.Admit(Ice, nan, 0, 0, 320) && !field.Admit(Ice, 0, 0, 0, nan));
    for (const auto kind : { Ice, Fire, Frost, Slam, Storm, HeraldIce, HeraldAsh, Plague })
        POE_CHECK(TimingOf(kind).clearSec > 0.0 && TimingOf(kind).clearSec < TimingOf(kind).totalSec);
}

POE_TEST("Gems2 poison streams point from the corpse to the chest of the next enemy")
{
    for (const auto& [dx, dy, dz] : { std::array{ 120.0, 0.0, 48.0 }, std::array{ -60.0, 80.0, 0.0 }, std::array{ 30.0, -40.0, 200.0 }, std::array{ -5.0, 3.0, -90.0 } }) {
        const auto reach = ReachTo(dx, dy, dz);
        POE_CHECK(reach.has_value());
        if (!reach) continue;
        const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
        POE_CHECK_NEAR(reach->length, length, 1e-9);
        POE_CHECK(reach->up.z > 0.0);  // 줄기가 뒤집히면 아래로 휜다
        const auto m = ModelFacing(reach->x, reach->y, reach->up);
        POE_CHECK_NEAR(m[0][1] * length, dx, 1e-3);
        POE_CHECK_NEAR(m[1][1] * length, dy, 1e-3);
        POE_CHECK_NEAR(m[2][1] * length, dz, 1e-3);
    }
    POE_CHECK(!ReachTo(0, 0, 80) && !ReachTo(0, 0, 0) && !ReachTo(std::numeric_limits<double>::quiet_NaN(), 0, 0));
}

POE_TEST("Gems2 a bolt between two points lies along them however it is rolled")
{
    for (const auto& [dx, dy, dz] : { std::array{ 200.0, 0.0, 0.0 }, std::array{ -60.0, 80.0, 45.0 }, std::array{ 0.0, 0.0, 300.0 }, std::array{ 0.0, 0.0, -90.0 }, std::array{ 3.0, -4.0, -250.0 } }) {
        const double length = std::sqrt(dx * dx + dy * dy + dz * dz);
        for (const double roll : { 0.0, 0.7, 2.0, 3.1, 5.5 }) {
            const auto m = ModelAlong(dx, dy, dz, roll);
            POE_CHECK(m.has_value());
            if (!m) continue;
            const auto& r = *m;
            POE_CHECK_NEAR(r[0][1] * length, dx, 1e-3);
            POE_CHECK_NEAR(r[1][1] * length, dy, 1e-3);
            POE_CHECK_NEAR(r[2][1] * length, dz, 1e-3);
            for (int a = 0; a < 3; ++a)
                for (int b = 0; b < 3; ++b) POE_CHECK_NEAR(r[0][a] * r[0][b] + r[1][a] * r[1][b] + r[2][a] * r[2][b], a == b ? 1.0 : 0.0, 1e-6);
            // 거울처럼 뒤집히면 모델의 겉면이 사라진다.
            const double det = r[0][0] * (r[1][1] * r[2][2] - r[1][2] * r[2][1]) - r[0][1] * (r[1][0] * r[2][2] - r[1][2] * r[2][0]) +
                r[0][2] * (r[1][0] * r[2][1] - r[1][1] * r[2][0]);
            POE_CHECK_NEAR(det, 1.0, 1e-6);
        }
    }
    POE_CHECK(!ModelAlong(0, 0, 0, 1.0) && !ModelAlong(std::numeric_limits<double>::infinity(), 0, 0, 0.0));
}

POE_TEST("Gems2 floor marks lie along the slope and keep their proportions")
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const auto flat = [](const FloorNormal& n) { return n.x == 0.0 && n.y == 0.0 && n.z == 1.0; };
    POE_CHECK(flat(FloorNormalOf(10, 10, 10, 10, 10, 80)));
    POE_CHECK(flat(FloorNormalOf(10, nan, nan, nan, 10, 80)));  // 바닥을 찾지 못한 쪽
    POE_CHECK(flat(FloorNormalOf(0, 60, 0, 0, 0, 80)));         // 턱
    // 동쪽으로 45도 오르막은 40도까지만 눕힌다.
    const auto steep = FloorNormalOf(0, 80, -80, 0, 0, 80);
    POE_CHECK_NEAR(-steep.x / steep.z, 0.84, 1e-9);

    const auto hill = FloorNormalOf(0, 40, -40, -16, 16, 80);  // 기울기 (0.5, -0.2)
    POE_CHECK_NEAR(-hill.x / hill.z, 0.5, 1e-9);
    POE_CHECK_NEAR(-hill.y / hill.z, -0.2, 1e-9);
    for (const double turn : { 0.0, 1.1, 2.7, 4.4 }) {
        const double x = std::sin(turn), y = std::cos(turn);
        const auto m = ModelFacing(x, y, hill);
        for (int a = 0; a < 3; ++a) {
            for (int b = 0; b < 3; ++b) POE_CHECK_NEAR(m[0][a] * m[0][b] + m[1][a] * m[1][b] + m[2][a] * m[2][b], a == b ? 1.0 : 0.0, 1e-6);
            // 바닥에 놓인 점은 비탈 위에 있어야 한다.
            if (a < 2) POE_CHECK_NEAR(m[2][a], 0.5 * m[0][a] - 0.2 * m[1][a], 1e-6);
        }
        POE_CHECK_NEAR(m[0][2], hill.x, 1e-6);
        const auto level = ModelFacing(x, y, {});
        POE_CHECK_NEAR(level[0][0], y, 1e-6);
        POE_CHECK_NEAR(level[1][0], -x, 1e-6);
        POE_CHECK_NEAR(level[0][1], x, 1e-6);
        POE_CHECK_NEAR(level[2][2], 1.0, 1e-6);
    }
}
