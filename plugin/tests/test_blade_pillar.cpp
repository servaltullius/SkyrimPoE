#include "test_harness.h"
#include "core/BladePillar.h"
#include "core/Config.h"
#include "core/DataPack.h"
#include "core/StatEngine.h"

#include <limits>
#include <memory>

namespace
{
    using namespace SkyrimPoE::Core;

    GrantedSkillPlan PillarPlan()
    {
        GrantedSkillPlan plan;
        plan.id = BladePillarRules::kSkill;
        plan.activation = "builtIn";
        plan.sources.push_back(BladePillarRules::kSource);
        plan.cooldownMs = 500;
        plan.storedUses = 5;
        plan.weaponRequirement = "Any Martial Weapon and Unarmed";
        plan.enabled = true;
        auto& first = plan.statSets.emplace_back();
        first.id = plan.id;
        first.baseMultiplier = -7000;
        first.stats = {
            { "base_skill_effect_duration", 8000 }, { "base_secondary_skill_effect_duration", 4000 },
            { "active_skill_base_area_of_effect_radius", 10 }, { "base_maximum_number_of_blade_pillars_allowed", 12 },
            { "skill_specific_stat_description_mode", 1 }, { "is_area_damage", 1 }, { "triggerable_in_any_set", 1 },
            { "display_statset_hide_usage_stats", 1 }, { "is_buried_blade_stat_set", 1 },
            { "weaponmaster_trigger_buried_blade_on_slam", 1 }
        };
        auto& zap = plan.statSets.emplace_back();
        zap.id = "TriggeredBladePillarZapPlayer";
        zap.baseMultiplier = -8800;
        zap.stats = {
            { "blade_pillar_number_of_beams_to_create", 3 }, { "active_skill_base_area_of_effect_radius", 35 },
            { "active_skill_base_physical_damage_%_to_convert_to_lightning", 100 },
            { "blade_pillar_beam_frequency_ms", 800 }, { "is_source_of_chaining_lightning_damage", 1 },
            { "attack_is_not_melee_override", 1 }
        };
        return plan;
    }
}

POE_TEST("Pillar presence counts live blades once, stacks per blade, and ends without deleting Rage")
{
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->exileLevel = 90;
    input->grantedSkills.push_back(PillarPlan());
    auto& p = input->passives;
    p.poe2 = true;
    constexpr std::string_view limit = "+3 to Buried Blade Limit";
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(limit, p));
    p.choiceRules = true;
    for (const std::string_view line : {
             "+3 to Buried Blade Limit",
             "Gain 1 Rage on Melee Hit while a Buried Blade is in your Presence",
             "12% increased Damage while a Buried Blade is in your Presence",
             "35% increased Damage while at least 5 Buried Blades are in your Presence",
             "35% increased Lightning Damage while at least 5 Buried Blades are in your Presence",
             "2% increased Rage effect per Buried Blade in your Presence",
             "2% increased Magnitude of Shock you inflict per Buried Blade in your Presence" }) {
        POE_CHECK(PassiveStatParser::ParsePoe2Line(line, p));
    }
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("+0.5 to Buried Blade Limit", p));
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("Gain 1% to Buried Blade Limit", p));
    POE_CHECK(!PassiveStatParser::ParsePoe2Line(
        "35% increased Damage while at least 3 Buried Blades are in your Presence", p));
    POE_CHECK(p.buriedBladeLimitBonus == 3);
    POE_CHECK(BladePillarRules::ActiveLimit(-1) == 12);
    POE_CHECK(BladePillarRules::ActiveLimit(std::numeric_limits<double>::infinity()) == 12);

    auto engine = std::make_unique<StatEngine>();
    DataPack pack;
    Config cfg;
    engine->SetLayer1(*input);
    engine->SetRage(30);
    const auto check = [&](unsigned observed, unsigned expected, double factor = 1.0) {
        engine->SetNearbyBlades(observed);
        POE_CHECK(engine->RebuildIfDirty(pack, cfg));
        const auto snap = engine->GetSnapshot();
        const auto& active = snap->passiveAilments;
        POE_CHECK(snap->nearbyBlades == expected);
        POE_CHECK(active.incGlobalDamagePct == (expected >= 5 ? 47 : expected ? 12 : 0));
        POE_CHECK(active.incLightningDamagePct == (expected >= 5 ? 35 : 0));
        POE_CHECK(active.ragePerMeleeHit == (expected ? 1 : 0));
        const auto shock = static_cast<std::size_t>(AilmentKind::Shock);
        POE_CHECK(active.ailments[shock].magnitudeIncPct == 2 * expected);
        POE_CHECK(snap->rage == 30);
        POE_CHECK_NEAR(snap->RageDamageFactor(), 1.0 + 0.30 * (1.0 + 0.02 * expected) * factor, 1e-9);
        engine->SetNearbyBlades(observed);
        POE_CHECK(!engine->RebuildIfDirty(pack, cfg));
    };
    check(0, 0);
    check(1, 1);
    check(4, 4);
    check(5, 5);
    check(16, 15);
    const auto rules = BladePillarRules::FromSnapshot(*engine->GetSnapshot());
    POE_CHECK(rules && rules->activeLimit == 15);
    p.buriedBladeLimitBonus = 5;
    p.delayHitLifeLoss = p.lessRageEffect = true;
    engine->SetLayer1(*input);
    check(18, 17, 0.70);
    check(0, 0, 0.70);
    p.delayHitLifeLoss = p.lessRageEffect = false;
    input->grantedSkills.front().enabled = false;
    engine->SetLayer1(*input);
    check(5, 0);
    input->grantedSkills.clear();
    engine->SetLayer1(*input);
    check(5, 0);
}

POE_TEST("Blade pillars require a complete source and verified cooldown, limit, conversion and cost")
{
    StatSnapshot snapshot;
    snapshot.grantedSkills.push_back(PillarPlan());
    POE_CHECK(!BladePillarRules::FromSnapshot(snapshot));
    snapshot.gemGeneration = 1;
    snapshot.poe2Passives = snapshot.passiveAilments.choiceRules = true;
    snapshot.passiveAilments.cooldownRecoveryIncPct = 25;
    const auto rules = BladePillarRules::FromSnapshot(snapshot);
    POE_CHECK(rules && rules->recoveryMs == 400 && rules->frequencyMs == 800);
    POE_CHECK_NEAR(rules->eruptionMultiplier, 0.30, 1e-9);
    POE_CHECK_NEAR(rules->zapMultiplier, 0.12, 1e-9);
    POE_CHECK(rules->eruptionRadius == 100 && rules->zapRadius == 350);
    snapshot.attackOnlyAreaIncPct = 300;
    snapshot.skillDurationMultiplier = 1.25;
    const auto scaled = BladePillarRules::FromSnapshot(snapshot);
    POE_CHECK(scaled && scaled->zapRadius == 700 && scaled->durationMs == 10000 && scaled->chargeMs == 5000);
    auto& plan = snapshot.grantedSkills.front();
    plan.storedUses = 0;
    POE_CHECK(!BladePillarRules::FromSnapshot(snapshot));
    plan = PillarPlan();
    plan.statSets[1].stats["active_skill_base_physical_damage_%_to_convert_to_lightning"] = 99;
    POE_CHECK(!BladePillarRules::FromSnapshot(snapshot));
    plan = PillarPlan();
    plan.costs.push_back({ "Mana", 1 });
    POE_CHECK(!BladePillarRules::FromSnapshot(snapshot));
    plan = PillarPlan();
    plan.sources[0].effectId = 49529;
    POE_CHECK(!BladePillarRules::FromSnapshot(snapshot));
}

POE_TEST("Skill duration reaches skills that grant nothing from the tree")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.passives.poe2 = input.passives.choiceRules = true;
    input.passives.skillDurationIncPct = 40;
    StatEngine engine;
    engine.SetLayer1(input);
    DataPack pack;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
    POE_CHECK(engine.RebuildIfDirty(pack, {}));
    const auto snap = engine.GetSnapshot();
    POE_CHECK(snap->grantedSkills.empty());
    POE_CHECK_NEAR(snap->skillDurationMultiplier, 1.4, 1e-9);
}

POE_TEST("Blade pillars use Slam area in square metres and recover uses without banking excess")
{
    POE_CHECK(BladePillarRules::Count(89) == 0 && BladePillarRules::Count(90) == 1);
    POE_CHECK(BladePillarRules::Count(140) == 2 && BladePillarRules::Count(159) == 3);
    POE_CHECK(BladePillarRules::Count(200) == 5 && BladePillarRules::Count(500) == 5);
    POE_CHECK(BladePillarRules::Count(std::numeric_limits<double>::quiet_NaN()) == 0);
    BladePillarUses uses;
    POE_CHECK(uses.Spend(140) == 2);
    POE_CHECK(uses.Spend(400) == 3 && uses.Spend(200) == 0);
    uses.Advance(499, 500);
    POE_CHECK(uses.available == 0);
    uses.Advance(1, 500);
    POE_CHECK(uses.Spend(140) == 1);
    uses.Advance(3000, 500);
    POE_CHECK(uses.available == 5 && uses.partial == 0);
    POE_CHECK(uses.Spend(200) == 5 && uses.Spend(200) == 0);
}

POE_TEST("Charged blades pulse on schedule, respect lifetime and never convert additional elemental damage twice")
{
    const auto rules = *BladePillarRules::FromPlan(PillarPlan(), 1.0, 1.0, 1.0);
    BladePillarTime p;
    POE_CHECK(p.Advance(1000, rules) == 0);
    p.Charge(rules);
    POE_CHECK(p.Advance(799, rules) == 0);
    p.Charge(rules);
    POE_CHECK(p.Advance(1, rules) == 1);
    POE_CHECK(p.Advance(4000, rules) == 4);
    POE_CHECK(p.Advance(200, rules) == 0);
    p.Charge(rules);
    POE_CHECK(p.Advance(4000, rules) == 2 && p.ageMs == 8000);
    p.Charge(rules);
    POE_CHECK(p.Advance(1000, rules) == 0);
    DamagePacket d;
    auto& phys = d.byType[static_cast<std::size_t>(DamageType::Physical)];
    auto& lightning = d.byType[static_cast<std::size_t>(DamageType::Lightning)];
    phys = { 10, 20 };
    lightning = { 3, 5 };
    BladePillarRules::ConvertZap(d);
    BladePillarRules::ConvertZap(d);
    POE_CHECK(phys.max == 0 && lightning.min == 13 && lightning.max == 25);
}
