#include "test_harness.h"

#include "core/RunicWard.h"
#include "core/StatEngine.h"

#include <filesystem>
#include <limits>

namespace
{
    using namespace SkyrimPoE::Core;
    GrantedSkillPlan Remnants()
    {
        GrantedSkillPlan plan;
        plan.id = RunicWardRules::kRemnantSkill;
        plan.level = 20;
        plan.activation = "persistent";
        plan.castTimeMs = 1000;
        plan.sources.push_back(RunicWardRules::kRemnants);
        auto& set = plan.statSets.emplace_back();
        set.id = plan.id;
        set.stats = {
            { "ward_remnants_chance_to_spawn_orb_on_killing_enemy_%", 25 },
            { "ward_remnants_chance_to_spawn_remnant_on_immobilise_%", 50 },
            { "ward_remnants_spawn_remnant_on_immobilise_cooldown_ms", 3000 },
            { "base_remnant_duration_ms", 8000 },
            { "ward_remnants_gain_per_globe", 205 },
            { "skill_is_infilitrator_stolen_kalguuran_skill", 1 },
            { "base_deal_no_damage_over_time", 1 },
            { "skill_desired_amount_override", 1 }
        };
        return plan;
    }
}

POE_TEST("Runic Ward protects fatal damage only and leaves one PoE life, including exact exhaustion")
{
    RunicWard ward;
    ward.SetMaximum(100);
    POE_CHECK(ward.Amount() == 0);
    POE_CHECK(!ward.Advance(10) && ward.Amount() == 50);
    POE_CHECK(ward.Protect(80, 79.9) == 79.9 && ward.Amount() == 50);
    POE_CHECK(ward.Protect(80, 80) == 79 && ward.Amount() == 49);
    POE_CHECK(ward.Protect(80, 128) == 79 && ward.Amount() == 0);
    POE_CHECK(ward.Protect(80, 80) == 80);
    ward.Recover(50.99);
    POE_CHECK(ward.Protect(80, 130) == 80 && ward.Amount() == 0);
    ward.Recover(5);
    POE_CHECK(ward.Protect(1, 4) == 0 && ward.Amount() == 1);
    POE_CHECK(ward.Protect(0, 100) == 100 && ward.Amount() == 1);
    POE_CHECK(ward.Protect(20, 100) == 99 && ward.Amount() == 0);
}

POE_TEST("Runic Ward keeps the character above the health at which a map counts as failed")
{
    constexpr double line = 1.0, health = 40.0;  // 게임 생명
    for (const double ratio : { 0.5, 1.0, 2.0, 2.175 }) {
        const auto take = [&](double ward, double damage) {
            RunicWard pool;
            pool.SetMaximum(1000);
            pool.Recover(ward);
            const double left = health - pool.Protect(health * ratio, damage * ratio, line * ratio) / ratio;
            return std::pair{ left, pool.Amount() };
        };
        // 수호가 충분하면 사망선 위로 PoE 생명 1이 남는다.
        for (const double damage : { health - line, health, health * 3 }) {
            const auto [left, ward] = take(500, damage);
            POE_CHECK(left > line);
            POE_CHECK_NEAR(left, line + 1 / ratio, 1e-9);
            POE_CHECK_NEAR(ward, 500 - (damage - health + left) * ratio, 1e-9);
        }
        // 모자라면 죽는다. 사망선 위에 남는 피해에는 수호를 쓰지 않는다.
        const auto [dead, spent] = take(1, health * 3);
        POE_CHECK(dead <= line && spent == 0);
        const auto [alive, kept] = take(500, health - line - 0.01);
        POE_CHECK(alive > line && kept == 500);
    }
}

POE_TEST("Runic Ward that exactly covers the cost keeps the character alive after unit conversion")
{
    constexpr double ratio = 870.0 / 400.0, line = 1.0, health = 81.0;
    const auto left = [&](double ward) {
        RunicWard pool;
        pool.SetMaximum(1000);
        pool.Recover(ward);
        const double result = health - pool.Protect(health * ratio, 120.0 * ratio, line * ratio) / ratio;
        POE_CHECK(pool.Amount() >= 0 && pool.Amount() <= 1);
        return result;
    };
    POE_CHECK_NEAR(left(88.0), line + 1 / ratio, 1e-9);
    POE_CHECK_NEAR(left(88.001), line + 1 / ratio, 1e-9);
    POE_CHECK(left(87.999) <= line);
}

POE_TEST("Leylines drain instead of regenerating. Remnants overflow, equipment changes never refill")
{
    RunicWard ward;
    ward.SetMaximum(100);
    POE_CHECK(!ward.Advance(30) && ward.Amount() == 100);
    POE_CHECK(!ward.Advance(0.5, 5582.0 / 60.0));
    POE_CHECK_NEAR(ward.Amount(), 100 - 5582.0 / 120, 1e-10);
    POE_CHECK(ward.Advance(1, 5582.0 / 60.0) && ward.Amount() == 0);
    POE_CHECK(!ward.Advance(1) && ward.Amount() == 5);
    ward.Recover(205);
    POE_CHECK(ward.Amount() == 150);
    POE_CHECK(!ward.Advance(10) && ward.Amount() == 150);
    ward.SetMaximum(200);
    POE_CHECK(ward.Amount() == 150);
    ward.SetMaximum(50);
    POE_CHECK(ward.Amount() == 75);
    ward.SetMaximum(0);
    ward.SetMaximum(100);
    ward.Recover(std::numeric_limits<double>::quiet_NaN());
    POE_CHECK(ward.Amount() == 0);
}

POE_TEST("Remnants of Kalguur checks the source, has independent kill rolls and a 3 second immobilisation cooldown")
{
    auto plan = Remnants();
    RunicWard ward;
    POE_CHECK(RunicWardRules::FromPlan(plan).has_value());
    auto rules = *RunicWardRules::FromPlan(plan);
    POE_CHECK(!ward.TrySpawn(rules, true, 0));
    plan.enabled = true;
    rules = *RunicWardRules::FromPlan(plan);
    POE_CHECK(!ward.TrySpawn(rules, false, 50));
    POE_CHECK(ward.TrySpawn(rules, false, 49.999));
    POE_CHECK(!ward.TrySpawn(rules, false, 0));
    POE_CHECK(!ward.TrySpawn(rules, true, 25));
    POE_CHECK(ward.TrySpawn(rules, true, 24.999));
    POE_CHECK(ward.TrySpawn(rules, true, 0));
    POE_CHECK(!ward.Advance(2.99) && !ward.TrySpawn(rules, false, 0));
    POE_CHECK(!ward.Advance(0.011) && ward.TrySpawn(rules, false, 0));
    POE_CHECK(!ward.TrySpawn(rules, true, -1));
    plan.reservation = 30;
    POE_CHECK(!RunicWardRules::FromPlan(plan));
    plan.reservation = 0;
    plan.sources.front() = RunicWardRules::kLeylines;
    POE_CHECK(!RunicWardRules::FromPlan(plan));
    plan = Remnants();
    plan.statSets.front().stats.erase("base_remnant_duration_ms");
    POE_CHECK(!RunicWardRules::FromPlan(plan));
}

POE_TEST("Leylines stay put across rescans, obey minimum separation and only reveal nearby sites")
{
    RunicWardRules rules;
    rules.source = RunicWardRules::kLeylines;
    rules.density = 0.006;
    rules.minimumSeparation = 2;
    rules.revealMetres = 15;
    POE_CHECK(NearbyLeylines(rules, 1, 0, 0).empty());
    rules.enabled = true;
    for (int i = -50; i <= 50; ++i) {
        const auto sites = NearbyLeylines(rules, 1, i, -i);
        POE_CHECK(!sites.empty() && sites.size() < 16);
        for (const auto& site : sites) {
            POE_CHECK(std::hypot(site.east - i, site.north + i) <= 15);
            const auto again = NearbyLeylines(rules, 1, site.east, site.north);
            unsigned same{};
            for (const auto& other : again) {
                if (other.x == site.x && other.y == site.y) {
                    POE_CHECK(site.east == other.east && site.north == other.north);
                    ++same;
                } else POE_CHECK(std::hypot(site.east - other.east, site.north - other.north) >= 2.0);
            }
            POE_CHECK(same == 1);
        }
    }
}

POE_TEST("Cadigan's Forge uses only the active body slot, both complete groups of five and the matching grant")
{
    POE_CHECK(RunicWardRules::Maximum(3, 2, 4, 0) == 1);
    POE_CHECK(RunicWardRules::Maximum(3, 1, 5, 0) == 2);
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->exileLevel = 90;
    input->passives.poe2 = input->passives.choiceRules = true;
    auto& body = input->equippedGear[static_cast<std::size_t>(EquipSlot::Body)];
    body.occupied = true;
    body.baseArmour = 45;
    body.stats.localFlatArmour = 5;
    body.stats.localIncArmourPct = 100;
    body.baseEvasion = 54;
    body.baseEnergyShield = 29;
    input->equippedGear[static_cast<std::size_t>(EquipSlot::Helmet)] = body;
    auto& p = input->passives;
    POE_CHECK(PassiveStatParser::ParsePoe2Line("5% increased maximum Runic Ward", p));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Remnants can be collected from 25% further away", p));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Remnants you create have 10% increased effect", p));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("5% chance to create an additional Remnant", p));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("15% chance for Remnants you create to grant their effects twice", p));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Regenerate 2% of maximum Life per second if you have collected a Remnant Recently", p));
    POE_CHECK(PassiveStatParser::ParsePoe2Line("Regenerate 2% of maximum Mana per second if you have collected a Remnant Recently", p));
    POE_CHECK(p.remnantRangeIncPct == 25 && p.remnantEffectIncPct == 10 &&
        p.remnantExtraChancePct == 5 && p.remnantDoubleChancePct == 15);
    auto engine = std::make_unique<StatEngine>();
    DataPack pack;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
    Config config;
    auto stats = [&] {
        engine->SetLayer1(*input);
        POE_CHECK(engine->RebuildIfDirty(pack, config));
        return engine->GetSnapshot();
    };
    POE_CHECK(stats()->maxRunicWard == 0);
    input->grantedSkills.push_back(Remnants());
    const auto first = stats();
    POE_CHECK(first->maxRunicWard == 42 && first->passiveAilments.percentLifeRegen == 0);
    POE_CHECK(RunicWardRules::FromSnapshot(*first) && !RunicWardRules::FromSnapshot(*first)->enabled);
    PassiveObservations obs;
    obs.ages[static_cast<std::size_t>(PassiveCondition::CollectedRemnant)] = 3.999;
    engine->SetPassiveConditions(obs);
    POE_CHECK(stats()->passiveAilments.percentLifeRegen == 2);
    POE_CHECK(stats()->passiveAilments.percentManaRegen == 2);
    obs.ages[static_cast<std::size_t>(PassiveCondition::CollectedRemnant)] = 4;
    engine->SetPassiveConditions(obs);
    POE_CHECK(stats()->passiveAilments.percentManaRegen == 0);
    body.occupied = false;
    POE_CHECK(stats()->maxRunicWard == 0);
    body.occupied = true;
    p.choiceRules = false;
    POE_CHECK(stats()->maxRunicWard == 0);
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("5% increased maximum Runic Ward", p));
}
