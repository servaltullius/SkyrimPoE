#include "test_harness.h"

#include "core/DataPack.h"
#include "core/BowGemStats.h"
#include "core/NativeBinding.h"
#include "core/StatEngine.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>

using namespace SkyrimPoE::Core;

POE_TEST("P4b5 bow gem levels and supports match the independent PoB answers")
{
    const std::filesystem::path dataDir(POE_TEST_DATA_DIR);
    DataPack pack;
    std::string error;
    POE_CHECK(pack.LoadFromFile(dataDir / "packs/gen1/core.json", &error));
    std::ifstream input(dataDir / "poe2/answers/p4b5.json", std::ios::binary);
    POE_CHECK(input.is_open());
    const auto answers = nlohmann::json::parse(input);
    for (const auto& row : answers.at("bowGem")) {
        const auto id = row.at("input").at("gemId").get<std::string>();
        const auto level = row.at("input").at("level").get<std::uint8_t>();
        const auto& expected = row.at("expected");
        const auto tolerance = row.at("tolerance").get<double>();
        const auto* gem = pack.FindGem(id, 1);
        POE_CHECK(gem && gem->GetLevel(level) && gem->FindStatSet(1) && gem->FindStatSet(2));
        const auto* data = gem->GetLevel(level);
        POE_CHECK_NEAR(data->manaCost, expected.at("manaCost").get<double>(), tolerance);
        POE_CHECK_NEAR(data->baseMultiplier, expected.at("attackDamageMult").get<double>(), tolerance);
        POE_CHECK_NEAR(1.0 + data->attackSpeedMultiplier / 100.0, expected.at("attackSpeedMult").get<double>(), tolerance);
        const auto runtime = ResolveBowGemStats(pack, id, level);
        POE_CHECK(runtime);
        POE_CHECK_NEAR(runtime->DamageAtEngineSpeed(), expected.at("engineHitDamageMult").get<double>(), tolerance);
        const auto& main = *gem->FindStatSet(1);
        const auto& effect = *gem->FindStatSet(2);
        const auto verify = [&](const SkillStatSetDefinition& set, const char* key, const char* answer) {
            POE_CHECK(set.HasEffectiveStat(level, key));
            POE_CHECK_NEAR(set.GetEffectiveStat(level, key), expected.at(answer).get<double>(), tolerance);
        };
        if (id == "gem.LightningArrow") {
            verify(main, "active_skill_base_physical_damage_%_to_convert_to_lightning", "physicalConversionPct");
            verify(effect, "active_skill_base_physical_damage_%_to_convert_to_lightning", "effectConversionPct");
            verify(main, "lightning_arrow_maximum_number_of_extra_targets", "additionalTargets");
            verify(effect, "lightning_arrow_maximum_number_of_extra_targets", "effectAdditionalTargets");
            verify(main, "active_skill_base_area_of_effect_radius", "radius");
            verify(effect, "active_skill_base_area_of_effect_radius", "effectRadius");
            verify(effect, "number_of_chains", "beamChainCount");
            POE_CHECK((main.GetEffectiveStat(level, "base_projectiles_cannot_chain") != 0.0) == expected.at("arrowCannotChain").get<bool>());
        } else if (id == "gem.IceShot") {
            verify(main, "active_skill_base_physical_damage_%_to_convert_to_cold", "physicalConversionPct");
            verify(effect, "active_skill_base_physical_damage_%_to_convert_to_cold", "effectConversionPct");
            verify(effect, "base_number_of_projectiles", "shards");
            verify(effect, "projectile_spread_radius", "spreadRadius");
            verify(effect, "total_projectile_spread_angle_override", "spreadAngleRaw");
            verify(effect, "active_skill_projectile_speed_+%_variation_final", "speedVariationPct");
            POE_CHECK_NEAR(1.0 + main.GetEffectiveStat(level, "active_skill_chill_effect_+%_final") / 100.0,
                expected.at("chillEffectMult").get<double>(), tolerance);
            POE_CHECK_NEAR(1.0 + main.GetEffectiveStat(level, "active_skill_hit_damage_freeze_multiplier_+%_final") / 100.0,
                expected.at("freezeBuildupMult").get<double>(), tolerance);
        } else {
            POE_CHECK(id == "gem.PoisonBurstArrow");
            verify(effect, "active_skill_base_area_of_effect_radius", "radius");
            POE_CHECK_NEAR(effect.GetEffectiveStat(level, "base_skill_effect_duration") / 1000.0,
                expected.at("durationSec").get<double>(), tolerance);
            POE_CHECK((effect.GetEffectiveStat(level, "display_statset_no_hit_damage") != 0.0) == expected.at("noHitDamage").get<bool>());
            POE_CHECK((effect.GetEffectiveStat(level, "display_skill_poisons_without_hit") != 0.0) == expected.at("poisonsWithoutHit").get<bool>());
            POE_CHECK((effect.GetEffectiveStat(level, "poison_duration_is_skill_duration") != 0.0) == expected.at("useSkillDuration").get<bool>());
        }
    }
    for (const auto& row : answers.at("bowSupport")) {
        const auto id = row.at("input").at("gemId").get<std::string>();
        const auto& expected = row.at("expected");
        const auto tolerance = row.at("tolerance").get<double>();
        SkillSlot slot{ .occupied = true };
        slot.gem.gemId = "attack:Bow";
        slot.gem.socketedGems.push_back({ .gemId = id, .level = 1 });
        const auto stats = ComputeNativeAttackAugment(slot, pack, 1);
        POE_CHECK(stats.supportRows.size() == 1);
        const auto* support = pack.FindGem(id, 1);
        POE_CHECK(support && support->GetLevel(1));
        POE_CHECK_NEAR(support->GetLevel(1)->costMultiplier, expected.at("costMult").get<double>(), tolerance);
        if (expected.contains("critChanceMult")) {
            const auto raw = SummarizeGen1SupportEffect(*support->GetLevel(1));
            POE_CHECK_NEAR(raw.critChanceMult, expected.at("critChanceMult").get<double>(), tolerance);
            POE_CHECK_NEAR(raw.critDamageBonusMult, expected.at("critBonusMult").get<double>(), tolerance);
            POE_CHECK(!stats.supportRows.front().applied && stats.costMult == 1.0);
            POE_CHECK(stats.critChanceMult == 1.0 && stats.critBonusMult == 1.0);
            continue;
        }
        if (expected.contains("penetrationPct")) {
            // 원본 활 화살엔 PoE 원소 피해가 없어 붙지 않는다(결정 402). 원천 값과 미적용을 각각 확인한다.
            const auto raw = SummarizeGen1SupportEffect(*support->GetLevel(1));
            POE_CHECK_NEAR(*std::ranges::max_element(raw.penetrationPct), expected.at("penetrationPct").get<double>(), tolerance);
            POE_CHECK(!stats.supportRows.front().applied);
            POE_CHECK(stats.costMult == 1.0);
            POE_CHECK(std::ranges::all_of(stats.penetrationPct, [](double pct) { return pct == 0.0; }));
            continue;
        }
        POE_CHECK(stats.supportRows.front().applied);
        POE_CHECK_NEAR(stats.costMult, expected.at("costMult").get<double>(), tolerance);
        POE_CHECK_NEAR(stats.physicalDamageMult, expected.value("physicalDamageMult", 1.0), tolerance);
        POE_CHECK_NEAR(stats.hitDamageMult, expected.value("hitDamageMult", 1.0), tolerance);
        POE_CHECK_NEAR(stats.attackSpeedMult, expected.value("attackSpeedMult", 1.0), tolerance);
        POE_CHECK_NEAR(stats.critChanceMult, expected.value("critChanceMult", 1.0), tolerance);
        POE_CHECK_NEAR(stats.critBonusMult, expected.value("critBonusMult", 1.0), tolerance);
        POE_CHECK_NEAR(stats.forkedDamageMult, expected.value("forkedDamageMult", 1.0), tolerance);
        POE_CHECK_NEAR(stats.piercedEnemyDamageMult, expected.value("piercedEnemyDamageMult", 1.0), tolerance);
        POE_CHECK_NEAR(100.0 * stats.pierceCount + stats.pierceChancePct, expected.value("pierceChancePct", 0.0), tolerance);
        POE_CHECK(stats.forkEnabled == expected.value("forkEnabled", false));
        POE_CHECK(stats.dealNoElemental == expected.value("dealNoElemental", false));
        POE_CHECK(stats.dealNoChaos == expected.value("dealNoChaos", false));
        POE_CHECK(stats.additionalProjectiles == expected.value("additionalProjectiles", 0));
        POE_CHECK(stats.chainCount == expected.value("chainCount", 0));
    }
}
