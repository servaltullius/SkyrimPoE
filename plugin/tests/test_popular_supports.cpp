#include "test_harness.h"

#include "core/DamageConversion.h"
#include "core/GemTransaction.h"
#include "core/NativeBinding.h"
#include "core/PopularSupports.h"
#include "core/SkillSystem.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <memory>

using namespace SkyrimPoE::Core;

namespace
{
    SkillSlot Linked(const char* id, std::initializer_list<const char*> supports = {})
    {
        SkillSlot slot{ .occupied = true, .gem = { .instanceId = 1, .gemId = id, .socketCount = 5 } };
        std::uint64_t next = 2;
        for (const auto* support : supports)
            slot.gem.socketedGems.push_back({ .instanceId = next++, .gemId = support, .socketCount = 0 });
        return slot;
    }

    std::shared_ptr<const StatSnapshot> Calculate(const DataPack& pack, const SkillSlot& slot)
    {
        Layer1Input input;
        input.gemGeneration = 1;
        input.passives.poe2 = true;
        input.passives.cooldownRecoveryIncPct = 20;
        input.passives.skillDurationIncPct = 20;
        input.passives.incAttackSpeedPct = 50;
        input.slots[0] = slot;
        Config config;
        config.enforceGemRequirements = false;
        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        return engine.GetSnapshot();
    }
}

POE_TEST("Close Combat uses hit distance for every victim, including the ailment basis")
{
    SupportDamage support;
    POE_CHECK(support.CloseCombatMultiplier(0.0) == 1.0);
    GemLevelData level;
    level.stats["support_close_combat_attack_damage_+%_final_from_distance"] = 30;
    support.Include(level);
    POE_CHECK(support.Active());
    POE_CHECK_NEAR(support.CloseCombatMultiplier(0.0), 1.30, 1e-9);
    POE_CHECK_NEAR(support.CloseCombatMultiplier(1.0), 1.30, 1e-9);
    POE_CHECK_NEAR(support.CloseCombatMultiplier(2.25), 1.15, 1e-9);
    POE_CHECK_NEAR(support.CloseCombatMultiplier(3.5), 1.0, 1e-9);
    POE_CHECK_NEAR(support.CloseCombatMultiplier(100.0), 1.0, 1e-9);
    POE_CHECK(support.CloseCombatMultiplier(-1.0) == 1.0);
    POE_CHECK(support.CloseCombatMultiplier(std::numeric_limits<double>::quiet_NaN()) == 1.0);
    DamagePacket hit, ailment;
    hit.byType[0] = { 20, 60 };
    ailment.byType[1] = { 5, 15 };
    support.ApplyCloseCombat(2.25, hit, ailment);
    POE_CHECK_NEAR(hit.TotalAverage(), 46.0, 1e-9);
    POE_CHECK_NEAR(ailment.TotalAverage(), 11.5, 1e-9);
}

POE_TEST("Grade II support values combine with existing modifiers and affect elemental damage only")
{
    GemLevelData level;
    level.stats = { { "support_more_duration_skill_effect_duration_+%_final", 35 },
        { "support_cooldown_reduction_cooldown_recovery_+%", 40 }, { "attack_speed_+%", 20 },
        { "support_attack_skills_elemental_damage_+%_final", 25 }, { "base_skill_area_of_effect_+%", 45 } };
    SupportDamage support;
    support.Include(level);
    POE_CHECK_NEAR(support.durationMult, 1.35, 1e-9);
    POE_CHECK(support.cooldownRecoveryIncPct == 40 && support.attackSpeedIncPct == 20);
    POE_CHECK(SummarizeGen1SupportEffect(level).areaOfEffectIncPct == 45);
    for (const auto type : { DamageType::Physical, DamageType::Chaos }) POE_CHECK(support.Factor(type) == 1.0);
    for (const auto type : { DamageType::Fire, DamageType::Cold, DamageType::Lightning })
        POE_CHECK_NEAR(support.Factor(type), 1.25, 1e-9);
    GemLevelData steel;
    steel.stats["support_steel_infusion_elemental_damage_+%_final"] = -20;
    support.Include(steel);
    POE_CHECK_NEAR(support.Factor(DamageType::Fire), 1.0, 1e-9);
}

POE_TEST("0.5 native Slam keeps the original aftershock radius and area support price")
{
    DataPack pack;
    std::string error;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json", &error));
    POE_CHECK(pack.FindGem("sup.MagnifiedArea2", 1) == nullptr);
    const auto slam = Linked("attack:MeleeSlam", { "sup.Aftershock1", "sup.MagnifiedArea1" });
    const auto area = ComputeNativeAttackAugment(slam, pack);
    POE_CHECK(area.supportRows.size() == 2 && area.supportRows[0].applied && area.supportRows[1].applied);
    POE_CHECK(area.areaIncPct == 0 && area.areaMult == 1 && area.aftershockChancePct == 25);
    POE_CHECK_NEAR(area.costMult, 1.30, 1e-9);
    POE_CHECK(ComputeNativeAttackAugment(slam, pack, 0).supportRows.empty());
}

// Called by the 1.0 rules-pack test with the actual generated client catalog.
void CheckDevPopularSupports(const SkyrimPoE::Core::DataPack& pack)
{
    const auto accepts = [&](const char* parent, const char* support) {
        return GemTransaction::EvaluateSupportForSlot(Linked(parent), support, pack, 1, true).ok;
    };
    for (const auto* id : { "attack:MeleeStrike", "attack:MeleeSlam", "attack:Bow", "gem.LightningArrow",
             "gem.IceShot", "gem.RainOfArrows", "gem.HailstormRounds", "gem.FragmentationRounds", "gem.Snipe" }) {
        const auto slot = Linked(id, { "sup.RapidAttacks2", "sup.ElementalArmament2", "sup.CloseCombat2" });
        for (const auto& gem : slot.gem.socketedGems) POE_CHECK(accepts(id, gem.gemId.c_str()));
        auto aug = ComputeNativeAttackAugment(slot, pack);
        POE_CHECK(aug.supportRows.size() == 3 && std::ranges::all_of(aug.supportRows, &NativeSupportEvalRow::applied));
        POE_CHECK_NEAR(aug.costMult, 1.44, 1e-9);
        POE_CHECK_NEAR(aug.attackSpeedMult, 1.2, 1e-9);
        POE_CHECK_NEAR(aug.supportDamage.elementalMult, 1.25, 1e-9);
        POE_CHECK_NEAR(aug.supportDamage.CloseCombatMultiplier(1.0), 1.30, 1e-9);
        auto stats = std::make_unique<StatSnapshot>();
        stats->nativeHits.attackSpeedIncPct = 50;
        ApplyLinkedAttackBonuses(aug, slot, pack, *stats, false);
        POE_CHECK_NEAR(aug.attackSpeedMult * stats->nativeHits.AttackSpeedFactor(false), 1.70, 1e-9);
    }
    for (const auto* id : { "gem.Cyclone", "gem.Engage", "gem.Eviscerate", "gem.Sandblast",
             "gem.HeraldOfIce", "gem.HeraldOfThunder", "gem.HeraldOfAsh", "gem.WindDancer", "gem.InfernalCry" }) {
        POE_CHECK(accepts(id, "sup.CloseCombat2") && accepts(id, "sup.ElementalArmament2"));
        POE_CHECK(accepts(id, "sup.MagnifiedArea2"));
    }
    for (const auto* id : { "gem.HeraldOfIce", "gem.WindDancer", "gem.Sandblast", "gem.InfernalCry", "gem.Spark" })
        POE_CHECK(!accepts(id, "sup.RapidAttacks2"));
    POE_CHECK(!accepts("gem.FrostBomb", "sup.CloseCombat2") && !accepts("gem.Fireball", "sup.ElementalArmament2"));
    POE_CHECK(!pack.CanSupportApplyToTypes("sup.CloseCombat2", { "Attack", "Melee" }, nullptr, 1));
    POE_CHECK(!pack.CanSupportApplyToTypes("sup.ElementalArmament2", { "Hit", "Spell" }, nullptr, 1));
    POE_CHECK(!accepts("gem.IceShot", "sup.MagnifiedArea2") && !accepts("attack:MeleeStrike", "sup.MagnifiedArea2"));
    POE_CHECK(accepts("gem.IronWard", "sup.MagnifiedArea2"));
    POE_CHECK(!accepts("gem.Spark", "sup.CooldownRecovery2") && !accepts("gem.Cyclone", "sup.ProlongedDuration2"));
    for (const auto* id : { "gem.TimeOfNeed", "gem.ArcticArmour", "gem.GhostDance", "gem.WindDancer",
             "gem.SnipersMark", "gem.FreezingMark", "gem.FrostBomb", "gem.InfernalCry", "gem.WhispersOfTheDamned" })
        POE_CHECK(accepts(id, "sup.CooldownRecovery2"));
    const auto first = ComputeNativeAttackAugment(Linked("attack:MeleeSlam",
        { "sup.Aftershock1", "sup.MagnifiedArea1" }), pack);
    POE_CHECK(first.supportRows.size() == 2 && first.supportRows[0].applied && first.supportRows[1].applied);
    POE_CHECK_NEAR(first.areaMult, std::sqrt(1.35), 1e-9);
    const auto slam = Linked("attack:MeleeSlam", { "sup.MagnifiedArea2", "sup.MagnifiedArea1" });
    const auto area = ComputeNativeAttackAugment(slam, pack);
    POE_CHECK(area.supportRows.size() == 2 && area.supportRows[0].applied && !area.supportRows[1].applied);
    auto novice = std::make_unique<StatSnapshot>();
    novice->exileLevel = 0;
    const auto low = ComputeNativeAttackAugment(slam, pack, 1, {}, novice.get());
    POE_CHECK(low.supportRows.size() == 2 && !low.supportRows[0].applied && low.supportRows[1].applied);
    POE_CHECK_NEAR(low.areaMult, std::sqrt(1.35), 1e-9);
    POE_CHECK_NEAR(area.areaMult, std::sqrt(1.45), 1e-9);
    POE_CHECK_NEAR(area.costMult, 1.30, 1e-9);
    POE_CHECK(!GemTransaction::EvaluateSupportForSlot(Linked("gem.Fireball", { "sup.MagnifiedArea1" }),
        "sup.MagnifiedArea2", pack, 1, true).ok);

    const auto native = Linked("spell:Skyrim.esm|012345", { "sup.MagnifiedArea2" });
    NativeSpellDescriptor description;
    description.isArea = true;
    const auto types = InferNativeSpellSkillTypes(description);
    const auto blocked = GemTransaction::EvaluateSupportForSlot(Linked("spell:Skyrim.esm|012345"),
        "sup.MagnifiedArea2", pack, 1, true, {}, &types);
    const auto spell = ComputeNativeSpellAugment(native, description, pack, nullptr, false);
    POE_CHECK(!blocked.ok && spell.supportRows.size() == 1 && !spell.supportRows[0].applied);
    POE_CHECK(blocked.reason == spell.supportRows[0].reason && spell.areaMult == 1.0);
    POE_CHECK(GemTransaction::EvaluateSupportForSlot(Linked("spell:Skyrim.esm|012345"),
        "sup.MagnifiedArea1", pack, 1, true, {}, &types).ok);
    const auto meta = Linked("gem.CastOnCriticalStrike", { "spell:Skyrim.esm|012345", "sup.MagnifiedArea2" });
    POE_CHECK(!GemTransaction::EvaluateMetaSocketSupport(meta.gem, 1, pack, 1,
        [&](std::string_view) { return types; }).hasTarget);

    const auto spark = Calculate(pack, Linked("gem.Spark", { "sup.ProlongedDuration2" }));
    const auto* source = spark->slotStats[0].FindDamageSource(1);
    POE_CHECK(source && source->durationMs == 3240);
    POE_CHECK_NEAR(spark->slotStats[0].poeManaCost, 6.0, 1e-9);
    const auto bomb = Calculate(pack, Linked("gem.FrostBomb",
        { "sup.CooldownRecovery2", "sup.ProlongedDuration2", "sup.MagnifiedArea2" }));
    POE_CHECK_NEAR(bomb->slotStats[0].cooldownSec, 6.0 / 1.6, 1e-9);
    POE_CHECK_NEAR(bomb->slotStats[0].supportDamage.durationMult, 1.35, 1e-9);
    POE_CHECK_NEAR(bomb->slotStats[0].areaMult, std::sqrt(1.45), 1e-9);
    const auto mark = Calculate(pack, Linked("gem.SnipersMark", { "sup.CooldownRecovery2", "sup.ProlongedDuration2" }));
    POE_CHECK_NEAR(mark->slotStats[0].cooldownSec, 6.0 / 1.6, 1e-9);
    POE_CHECK_NEAR(mark->slotStats[0].supportDamage.durationMult, 1.35, 1e-9);
    const auto wind = Calculate(pack, Linked("gem.WindDancer",
        { "sup.CooldownRecovery2", "sup.MagnifiedArea2", "sup.CloseCombat2", "sup.ElementalArmament2" }));
    const auto& gale = wind->slotStats[0];
    POE_CHECK(gale.supportDamage.cooldownRecoveryIncPct == 40 && gale.supportDamage.closeCombatPct == 30);
    POE_CHECK_NEAR(gale.supportDamage.elementalMult, 1.25, 1e-9);
    POE_CHECK_NEAR(gale.areaMult, std::sqrt(1.45), 1e-9);
    const auto cyclone = Calculate(pack, Linked("gem.Cyclone", { "sup.RapidAttacks2" }));
    const auto& spin = cyclone->slotStats[0];
    POE_CHECK(spin.channelBaseSpeed > 0 && spin.CostPerSecond());
    POE_CHECK_NEAR(spin.attackSpeedMult, spin.channelBaseSpeed * 1.70, 1e-9);
    POE_CHECK_NEAR(CycloneRateMultiplier(spin, 1.0), 1.70, 1e-9);
}
