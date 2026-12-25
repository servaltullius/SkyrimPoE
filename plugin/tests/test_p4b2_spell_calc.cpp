#include "test_harness.h"

#include "core/DataPack.h"
#include "core/MetaBuffCore.h"
#include "core/StatEngine.h"
#include "core/Types.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace SkyrimPoE::Core;

namespace
{
    nlohmann::json LoadJsonFile(const std::filesystem::path& path)
    {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) {
            throw std::runtime_error("Failed to open JSON file: " + path.string());
        }
        return nlohmann::json::parse(ifs);
    }

    DataPack LoadPack(std::uint32_t generation)
    {
        DataPack pack;
        std::string err;
        const auto packPath = std::filesystem::path(POE_TEST_DATA_DIR) /
            "packs" / (generation == 0 ? "gen0" : "gen1") / "core.json";
        if (!pack.LoadFromFile(packPath, &err)) {
            throw std::runtime_error("Failed to load core.json: " + err);
        }
        return pack;
    }

    nlohmann::json LoadP4bAnswers()
    {
        return LoadJsonFile(std::filesystem::path(POE_TEST_DATA_DIR) / "poe2" / "answers" / "p4b.json");
    }

    void CheckNearWithCase(
        const std::string& caseId,
        const std::string& key,
        double actual,
        double expected,
        double tol)
    {
        if (!std::isfinite(actual) || !std::isfinite(expected) || std::abs(actual - expected) > tol) {
            std::ostringstream oss;
            oss << "[" << caseId << "] key=" << key
                << " actual=" << actual << " expected=" << expected << " tol=" << tol;
            ::SkyrimPoE::Tests::Fail("CheckNearWithCase", __FILE__, __LINE__, oss.str());
        }
    }

    void CheckBoolWithCase(
        const std::string& caseId,
        const std::string& key,
        bool actual,
        bool expected)
    {
        if (actual != expected) {
            std::ostringstream oss;
            oss << "[" << caseId << "] key=" << key
                << " actual=" << (actual ? "true" : "false")
                << " expected=" << (expected ? "true" : "false");
            ::SkyrimPoE::Tests::Fail("CheckBoolWithCase", __FILE__, __LINE__, oss.str());
        }
    }

    void CheckCondWithCase(
        const std::string& caseId,
        const std::string& detail,
        bool cond)
    {
        if (!cond) {
            std::ostringstream oss;
            oss << "[" << caseId << "] " << detail;
            ::SkyrimPoE::Tests::Fail("CheckCondWithCase", __FILE__, __LINE__, oss.str());
        }
    }

    std::shared_ptr<const StatSnapshot> ComputeGen1SpellSnapshot(
        const DataPack& pack,
        const std::string& activeId,
        std::uint8_t level,
        const std::vector<std::string>& supportIds = {})
    {
        Config config;
        config.enforceGemRequirements = false;

        GemInstance gem;
        gem.instanceId = 1;
        gem.gemId = activeId;
        gem.level = level;
        gem.socketCount = static_cast<std::uint8_t>(std::max<std::size_t>(2, supportIds.size()));
        std::uint64_t nextSupId = 10;
        for (const auto& sid : supportIds) {
            gem.socketedGems.push_back(GemInstance{
                .instanceId = nextSupId++,
                .gemId = sid,
                .level = 1,
                .socketCount = 0
            });
        }

        Layer1Input l1;
        l1.gemGeneration = 1;
        l1.enforceGemReadiness = false;
        l1.slots[0] = { .slotIndex = 0, .occupied = true, .gem = std::move(gem) };

        StatEngine engine;
        engine.SetLayer1(l1);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        return engine.GetSnapshot();
    }
}

POE_TEST("P4b-2 effective stats merge constantStats, honor levelValuesIncludeConstants, and classify infusion statSets")
{
    POE_CHECK_NEAR(kPoe2ToSkyrimDistanceScale, 10.0, 1e-12);

    const auto pack1 = LoadPack(1);

    // 1. Spark: 상수(base_skill_effect_duration=2000)가 실효 스탯에 합쳐지고, 기본 투사체·피해는 불변
    const auto* spark = pack1.FindGem("gem.Spark", 1);
    POE_CHECK(spark != nullptr && spark->statSets.size() == 2);
    POE_CHECK(!spark->statSets[0].levelValuesIncludeConstants);
    POE_CHECK_NEAR(spark->GetLevel(1)->GetStat("base_skill_effect_duration"), 2000.0, 1e-9);
    POE_CHECK_NEAR(spark->GetLevel(1)->GetStat("base_number_of_projectiles"), 4.0, 1e-9);
    POE_CHECK_NEAR(spark->GetLevel(20)->GetStat("base_number_of_projectiles"), 9.0, 1e-9);
    POE_CHECK_NEAR(spark->statSets[0].GetEffectiveStat(1, "base_skill_effect_duration"), 2000.0, 1e-9);

    // 2. FrostDarts: 상수(base_number_of_projectiles=3)가 레벨 1·20 실효 스탯에 반영됨
    const auto* frostDarts = pack1.FindGem("gem.FrostDarts", 1);
    POE_CHECK(frostDarts != nullptr && frostDarts->statSets.size() == 3);
    POE_CHECK_NEAR(frostDarts->GetLevel(1)->GetStat("base_number_of_projectiles"), 3.0, 1e-9);
    POE_CHECK_NEAR(frostDarts->GetLevel(20)->GetStat("base_number_of_projectiles"), 3.0, 1e-9);

    // 3. Cyclone: levelValuesIncludeConstants=true이므로 상수(15)를 두 번 더하지 않는다
    const auto* cyclone = pack1.FindGem("gem.Cyclone", 1);
    POE_CHECK(cyclone != nullptr && !cyclone->statSets.empty());
    POE_CHECK(cyclone->statSets[0].levelValuesIncludeConstants);
    const double cycRawVal = cyclone->statSets[0].GetLevel(1)->GetStat("cyclone_area_of_effect_+%_per_additional_melee_range");
    POE_CHECK_NEAR(cyclone->statSets[0].GetEffectiveStat(1, "cyclone_area_of_effect_+%_per_additional_melee_range"),
        cycRawVal, 1e-9);
    POE_CHECK_NEAR(cyclone->GetLevel(1)->GetStat("cyclone_area_of_effect_+%_per_additional_melee_range"),
        cycRawVal, 1e-9);

    // 4. 같은 키가 레벨과 상수 양쪽에 있고 levelValuesIncludeConstants=false이면 합산한다(Earthquake ss2)
    const auto* eq = pack1.FindGem("gem.Earthquake", 1);
    POE_CHECK(eq != nullptr && eq->statSets.size() == 2);
    const auto& eqSs2 = eq->statSets[1];
    POE_CHECK(!eqSs2.levelValuesIncludeConstants);
    const double eqLvRadius = eqSs2.GetLevel(1)->GetStat("active_skill_base_area_of_effect_radius");
    const double eqConstRadius = eqSs2.GetConstantStat("active_skill_base_area_of_effect_radius");
    POE_CHECK(eqConstRadius > 0.0);
    POE_CHECK_NEAR(eqSs2.GetEffectiveStat(1, "active_skill_base_area_of_effect_radius"),
        eqLvRadius + eqConstRadius, 1e-9);

    // 5. 조건 문자열 기반 주입(Infusion / Infused) 판별 및 피해원 역할 분류 고정
    POE_CHECK(!IsInfusionStatSetCondition(""));
    POE_CHECK(!IsInfusionStatSetCondition("On projectile impact"));
    POE_CHECK(!IsInfusionStatSetCondition("On terrain collision"));
    POE_CHECK(!IsInfusionStatSetCondition(
        "Projectiles hitting Chilled or Frozen targets create chunks that deal damage on ground impact"));
    POE_CHECK(IsInfusionStatSetCondition("If the explosion consumes a Fire Infusion"));
    POE_CHECK(IsInfusionStatSetCondition("Projectiles lodged in enemies after consuming a Cold Infusion explode"));
    POE_CHECK(IsInfusionStatSetCondition("After a Fire-Infused orb dissipates"));
    POE_CHECK(IsInfusionStatSetCondition("Along the path of a Fire-Infused orb"));
    POE_CHECK(IsInfusionStatSetCondition("Consuming a Cold Infusion leaves Chilled Ground"));
    POE_CHECK(IsInfusionStatSetCondition("Consuming a Cold Infusion"));

    POE_CHECK(ClassifyStatSetRole(1, "") == DamageSourceRole::Primary);
    POE_CHECK(ClassifyStatSetRole(2, "On projectile impact") == DamageSourceRole::OnProjectileImpact);
    POE_CHECK(ClassifyStatSetRole(2, "On terrain collision") == DamageSourceRole::OnTerrainCollision);
    POE_CHECK(ClassifyStatSetRole(3,
        "Projectiles hitting Chilled or Frozen targets create chunks that deal damage on ground impact")
        == DamageSourceRole::OnChilledOrFrozenHit);

    // 6. 실제 스냅숏 damageSources에서 주입 statSet이 빠지고 비주입 statSet만 역할별로 남는지 확인
    const auto fbSnap = ComputeGen1SpellSnapshot(pack1, "gem.Fireball", 20);
    POE_CHECK(fbSnap->slotStats[0].damageSources.size() == 2);
    POE_CHECK(fbSnap->slotStats[0].damageSources[0].statSetIndex == 1 &&
              fbSnap->slotStats[0].damageSources[0].role == DamageSourceRole::Primary);
    POE_CHECK(fbSnap->slotStats[0].damageSources[1].statSetIndex == 2 &&
              fbSnap->slotStats[0].damageSources[1].role == DamageSourceRole::OnProjectileImpact);
    POE_CHECK(fbSnap->slotStats[0].FindDamageSource(3) == nullptr);

    const auto fdSnap = ComputeGen1SpellSnapshot(pack1, "gem.FrostDarts", 20);
    POE_CHECK(fdSnap->slotStats[0].damageSources.size() == 2);
    POE_CHECK(fdSnap->slotStats[0].damageSources[0].statSetIndex == 1 &&
              fdSnap->slotStats[0].damageSources[0].role == DamageSourceRole::Primary);
    POE_CHECK(fdSnap->slotStats[0].damageSources[1].statSetIndex == 3 &&
              fdSnap->slotStats[0].damageSources[1].role == DamageSourceRole::OnChilledOrFrozenHit);
    POE_CHECK(fdSnap->slotStats[0].FindDamageSource(2) == nullptr);

    const auto fboltSnap = ComputeGen1SpellSnapshot(pack1, "gem.FrostBolt", 20);
    POE_CHECK(fboltSnap->slotStats[0].damageSources.size() == 2);
    POE_CHECK(fboltSnap->slotStats[0].damageSources[1].role == DamageSourceRole::OnTerrainCollision);

    const auto blSnap = ComputeGen1SpellSnapshot(pack1, "gem.BallLightning", 20);
    POE_CHECK(blSnap->slotStats[0].damageSources.size() == 1 &&
              blSnap->slotStats[0].damageSources[0].statSetIndex == 1);

    const auto novaSnap = ComputeGen1SpellSnapshot(pack1, "gem.IceNova", 20);
    POE_CHECK(novaSnap->slotStats[0].damageSources.size() == 1 &&
              novaSnap->slotStats[0].damageSources[0].statSetIndex == 1);

    const auto sparkSnap = ComputeGen1SpellSnapshot(pack1, "gem.Spark", 1);
    POE_CHECK(sparkSnap->slotStats[0].damageSources.size() == 1 &&
              sparkSnap->slotStats[0].damageSources[0].statSetIndex == 1 &&
              sparkSnap->slotStats[0].damageSources[0].durationMs == 2000u);
}

POE_TEST("1.0 infusions: each spell reads what it consumes and the effects that exist only then")
{
    using Kind = InfusionKind;
    using Role = DamageSourceRole;
    const auto pack = LoadPack(1);
    const auto infusionOf = [&](const char* gem, std::uint8_t level) {
        const auto snap = ComputeGen1SpellSnapshot(pack, gem, level);
        POE_CHECK(snap->slotStats[0].infusion.has_value());
        return *snap->slotStats[0].infusion;
    };
    const auto near = [](double actual, double poe) { return std::abs(actual - poe * kPoe2ToSkyrimDistanceScale) < 1e-6; };

    const auto arc = infusionOf("gem.Arc", 1);
    POE_CHECK(arc.kind == Kind::Lightning && arc.sources.empty());
    POE_CHECK(arc.damageMorePct == 200.0 && arc.additionalChains == 6);

    for (const auto [level, count] : { std::pair{ 1, 12 }, std::pair{ 20, 16 } }) {
        const auto spark = infusionOf("gem.Spark", static_cast<std::uint8_t>(level));
        POE_CHECK(spark.kind == Kind::Cold && spark.sources.size() == 1);
        const auto& source = spark.sources[0];
        POE_CHECK(source.role == Role::InfusedCast && source.isProjectile && source.projectilesNova);
        POE_CHECK(source.projectileCount == count && source.hitDamage.TotalAverage() > 0.0);
    }

    const auto fireball = infusionOf("gem.Fireball", 1);
    POE_CHECK(fireball.kind == Kind::Fire && fireball.sources.size() == 1);
    POE_CHECK(fireball.sources[0].role == Role::InfusedFirebolts && fireball.sources[0].projectileCount == 12);
    POE_CHECK(fireball.sources[0].igniteChanceMorePct == 100.0);
    // 화염 화살은 화염구의 절반만 날아가고(120 - 60) 투사체 추가를 받지 않는다.
    POE_CHECK(fireball.sources[0].maxRangePoe == 60.0 && fireball.sources[0].numberOfProjectilesCannotBeModified);

    const auto nova = infusionOf("gem.IceNova", 1);
    POE_CHECK(nova.kind == Kind::Cold && nova.sources.size() == 1);
    POE_CHECK(nova.sources[0].role == Role::InfusedCast && nova.sources[0].leavesChilledGround);
    POE_CHECK(near(nova.sources[0].radiusSkyrim, 48.0) && nova.sources[0].durationMs == 8000u);

    const auto darts = infusionOf("gem.FrostDarts", 1);
    POE_CHECK(darts.kind == Kind::Cold && darts.sources.size() == 1 && darts.lodgedExplosionChunks == 3);
    POE_CHECK(darts.sources[0].role == Role::InfusedLodged && near(darts.sources[0].radiusSkyrim, 18.0));
    POE_CHECK(darts.sources[0].neverFreezeOrChill);

    const auto ball = infusionOf("gem.BallLightning", 1);
    POE_CHECK(ball.kind == Kind::Fire && ball.sources.size() == 2);
    POE_CHECK(ball.sources[0].role == Role::InfusedDissipation && near(ball.sources[0].radiusSkyrim, 26.0));
    POE_CHECK(ball.sources[1].role == Role::InfusedPathGround && near(ball.sources[1].radiusSkyrim, 9.0));
    POE_CHECK(ball.sources[1].durationMs == 4000u);
    POE_CHECK_NEAR(ball.pathGroundIntervalSec, 0.35, 1e-9);
    POE_CHECK(ball.speedChangePctPerSecond == -25.0);

    // 주입을 쓰지 않는 주문과 세대 0에는 값이 없다.
    POE_CHECK(!ComputeGen1SpellSnapshot(pack, "gem.FrostBolt", 1)->slotStats[0].infusion);
}

POE_TEST("P4b-2 p4b.json spellHit (45 cases) match StatEngine damageSources")
{
    const auto pack1 = LoadPack(1);
    const auto answers = LoadP4bAnswers();
    const auto& cases = answers.at("spellHit");
    POE_CHECK(cases.is_array() && cases.size() == 45);

    std::size_t checkedCases = 0;
    for (const auto& entry : cases) {
        const auto caseId = entry.at("id").get<std::string>();
        const auto& inp = entry.at("input");
        const auto& exp = entry.at("expected");
        const double tol = std::max(entry.value("tolerance", 0.0), 1e-9);

        const auto gemId = inp.at("gemId").get<std::string>();
        const auto ssIdx = inp.at("statSetIndex").get<std::uint32_t>();
        const auto expectedLabel = inp.at("statSetLabel").get<std::string>();
        const auto level = static_cast<std::uint8_t>(inp.at("level").get<int>());

        const auto snap = ComputeGen1SpellSnapshot(pack1, gemId, level);
        const auto& skill = snap->slotStats[0];
        const auto* src = skill.FindDamageSource(ssIdx);
        CheckCondWithCase(caseId, "missing damageSource for statSetIndex", src != nullptr);
        if (!src) {
            continue;
        }
        CheckCondWithCase(caseId, "label mismatch: " + src->label + " vs " + expectedLabel,
            src->label == expectedLabel);

        std::size_t handledKeys = 0;
        for (const auto& [key, val] : exp.items()) {
            if (key == "fireDamageMin") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Fire)].min, val.get<double>(), tol);
                CheckNearWithCase(caseId, key + "(hit)", src->hitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].min, val.get<double>(), tol);
            } else if (key == "fireDamageMax") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Fire)].max, val.get<double>(), tol);
                CheckNearWithCase(caseId, key + "(hit)", src->hitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].max, val.get<double>(), tol);
            } else if (key == "coldDamageMin") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Cold)].min, val.get<double>(), tol);
                CheckNearWithCase(caseId, key + "(hit)", src->hitDamage.byType[static_cast<std::size_t>(DamageType::Cold)].min, val.get<double>(), tol);
            } else if (key == "coldDamageMax") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Cold)].max, val.get<double>(), tol);
                CheckNearWithCase(caseId, key + "(hit)", src->hitDamage.byType[static_cast<std::size_t>(DamageType::Cold)].max, val.get<double>(), tol);
            } else if (key == "lightningDamageMin") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].min, val.get<double>(), tol);
                CheckNearWithCase(caseId, key + "(hit)", src->hitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].min, val.get<double>(), tol);
            } else if (key == "lightningDamageMax") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].max, val.get<double>(), tol);
                CheckNearWithCase(caseId, key + "(hit)", src->hitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].max, val.get<double>(), tol);
            } else if (key == "baseCritChancePercent") {
                CheckNearWithCase(caseId, key, src->baseCritChancePct, val.get<double>(), tol);
            } else if (key == "castTimeSeconds") {
                CheckNearWithCase(caseId, key, src->castTimeSec, val.get<double>(), tol);
                CheckNearWithCase(caseId, key + "(skill)", skill.castTimeSec, val.get<double>(), tol);
            } else if (key == "projectileCount") {
                CheckCondWithCase(caseId, "expected isProjectile=true", src->isProjectile);
                CheckNearWithCase(caseId, key, static_cast<double>(src->projectileCount), val.get<double>(), tol);
            } else if (key == "chainCount") {
                CheckNearWithCase(caseId, key, static_cast<double>(src->chainCount), val.get<double>(), tol);
            } else if (key == "alwaysPierce") {
                CheckBoolWithCase(caseId, key, src->alwaysPierce, val.get<bool>());
            } else if (key == "isAreaDamage") {
                CheckBoolWithCase(caseId, key, src->isAreaDamage, val.get<bool>());
            } else if (key == "baseRadiusPoe") {
                CheckNearWithCase(caseId, key, src->baseRadiusPoe, val.get<double>(), tol);
            } else if (key == "baseRadiusSkyrim") {
                CheckNearWithCase(caseId, key, src->baseRadiusSkyrim, val.get<double>(), tol);
            } else if (key == "maxRangePoe") {
                CheckNearWithCase(caseId, key, src->maxRangePoe, val.get<double>(), tol);
            } else if (key == "maxRangeSkyrim") {
                CheckNearWithCase(caseId, key, src->maxRangeSkyrim, val.get<double>(), tol);
            } else if (key == "durationMs") {
                CheckNearWithCase(caseId, key, static_cast<double>(src->durationMs), val.get<double>(), tol);
            } else if (key == "hitFrequencyMs") {
                CheckNearWithCase(caseId, key, static_cast<double>(src->hitFrequencyMs), val.get<double>(), tol);
            } else if (key == "chillEffectMorePercent") {
                CheckNearWithCase(caseId, key, src->chillEffectMorePct, val.get<double>(), tol);
            } else if (key == "freezeBuildupMorePercent") {
                CheckNearWithCase(caseId, key, src->freezeBuildupMorePct, val.get<double>(), tol);
            } else if (key == "shockChanceMorePercent") {
                CheckNearWithCase(caseId, key, src->shockChanceMorePct, val.get<double>(), tol);
            } else if (key == "shockEffectIncreasedPercent") {
                CheckNearWithCase(caseId, key, src->shockEffectIncPct, val.get<double>(), tol);
            } else if (key == "globalKnockback") {
                CheckBoolWithCase(caseId, key, src->globalKnockback, val.get<bool>());
            } else if (key == "knockbackMorePercentAtMinDistance") {
                CheckNearWithCase(caseId, key, src->knockbackMorePctAtMinDist, val.get<double>(), tol);
            } else if (key == "knockbackMorePercentAtMaxDistance") {
                CheckNearWithCase(caseId, key, src->knockbackMorePctAtMaxDist, val.get<double>(), tol);
            } else if (key == "knockbackDistanceLimitPoe") {
                CheckNearWithCase(caseId, key, src->knockbackDistanceLimitPoe, val.get<double>(), tol);
            } else if (key == "knockbackDistanceLimitSkyrim") {
                CheckNearWithCase(caseId, key, src->knockbackDistanceLimitSkyrim, val.get<double>(), tol);
            } else if (key == "mortarMinDistancePoe") {
                CheckNearWithCase(caseId, key, src->mortarMinDistancePoe, val.get<double>(), tol);
            } else if (key == "mortarMinDistanceSkyrim") {
                CheckNearWithCase(caseId, key, src->mortarMinDistanceSkyrim, val.get<double>(), tol);
            } else if (key == "mortarMaxDistancePoe") {
                CheckNearWithCase(caseId, key, src->mortarMaxDistancePoe, val.get<double>(), tol);
            } else if (key == "mortarMaxDistanceSkyrim") {
                CheckNearWithCase(caseId, key, src->mortarMaxDistanceSkyrim, val.get<double>(), tol);
            } else if (key == "neverFreezeOrChill") {
                CheckBoolWithCase(caseId, key, src->neverFreezeOrChill, val.get<bool>());
            } else if (key == "randomProjectileDirection") {
                CheckBoolWithCase(caseId, key, src->randomProjectileDirection, val.get<bool>());
            } else if (key == "numberOfProjectilesCannotBeModified") {
                CheckBoolWithCase(caseId, key, src->numberOfProjectilesCannotBeModified, val.get<bool>());
            } else {
                CheckCondWithCase(caseId, "unhandled spellHit expected key: " + key, false);
            }
            ++handledKeys;
        }
        CheckCondWithCase(caseId, "handledKeys != exp.size()", handledKeys == exp.size());
        ++checkedCases;
    }
    POE_CHECK(checkedCases == 45);
}

POE_TEST("P4b-2 p4b.json supportEffect (14 cases) match SummarizeGen1SupportEffect")
{
    const auto pack1 = LoadPack(1);
    const auto answers = LoadP4bAnswers();
    const auto& cases = answers.at("supportEffect");
    POE_CHECK(cases.is_array() && cases.size() == 14);

    std::size_t checkedCases = 0;
    for (const auto& entry : cases) {
        const auto caseId = entry.at("id").get<std::string>();
        const auto& inp = entry.at("input");
        const auto& exp = entry.at("expected");
        const double tol = std::max(entry.value("tolerance", 0.0), 1e-9);

        const auto supId = inp.at("supportId").get<std::string>();
        const auto level = static_cast<std::uint8_t>(inp.at("level").get<int>());
        const auto* supDef = pack1.FindGem(supId, 1);
        CheckCondWithCase(caseId, "support not found: " + supId, supDef != nullptr && supDef->isSupport);
        const auto* supLv = supDef->GetLevel(level);
        CheckCondWithCase(caseId, "support level missing", supLv != nullptr);

        const auto s = SummarizeGen1SupportEffect(*supLv);

        std::size_t handledKeys = 0;
        for (const auto& [key, val] : exp.items()) {
            if (key == "projectilesFork") {
                CheckBoolWithCase(caseId, key, s.projectilesFork, val.get<bool>());
            } else if (key == "forkedProjectileDamageMorePercent") {
                CheckNearWithCase(caseId, key, s.forkedProjectileDamageMorePct, val.get<double>(), tol);
            } else if (key == "forkedProjectileDamageMultiplier") {
                CheckNearWithCase(caseId, key, s.forkedProjectileDamageMult, val.get<double>(), tol);
            } else if (key == "additionalChains") {
                CheckNearWithCase(caseId, key, static_cast<double>(s.additionalChains), val.get<double>(), tol);
            } else if (key == "hitDamageMorePercent") {
                CheckNearWithCase(caseId, key, s.hitDamageMorePct, val.get<double>(), tol);
            } else if (key == "hitDamageMultiplier") {
                CheckNearWithCase(caseId, key, s.hitDamageMult, val.get<double>(), tol);
            } else if (key == "pierceChancePercent") {
                CheckNearWithCase(caseId, key, s.pierceChancePct, val.get<double>(), tol);
            } else if (key == "pierceCount") {
                CheckNearWithCase(caseId, key, s.pierceCount, val.get<double>(), tol);
            } else if (key == "piercedEnemyDamageMorePercent") {
                CheckNearWithCase(caseId, key, s.piercedEnemyDamageMorePct, val.get<double>(), tol);
            } else if (key == "piercedEnemyDamageMultiplier") {
                CheckNearWithCase(caseId, key, s.piercedEnemyDamageMult, val.get<double>(), tol);
            } else if (key == "additionalProjectiles") {
                CheckNearWithCase(caseId, key, static_cast<double>(s.additionalProjectiles), val.get<double>(), tol);
            } else if (key == "damageMorePercent") {
                CheckNearWithCase(caseId, key, s.damageMorePct, val.get<double>(), tol);
            } else if (key == "damageMultiplier") {
                CheckNearWithCase(caseId, key, s.damageMult, val.get<double>(), tol);
            } else if (key == "skillSpeedMorePercent") {
                CheckNearWithCase(caseId, key, s.skillSpeedMorePct, val.get<double>(), tol);
            } else if (key == "skillSpeedMultiplier") {
                CheckNearWithCase(caseId, key, s.skillSpeedMult, val.get<double>(), tol);
            } else if (key == "echoCascades") {
                CheckNearWithCase(caseId, key, static_cast<double>(s.echoCascades), val.get<double>(), tol);
            } else if (key == "echoedAreaOfEffectIncreasedPercent") {
                CheckNearWithCase(caseId, key, s.echoedAreaOfEffectIncPct, val.get<double>(), tol);
            } else if (key == "castSpeedMorePercent") {
                CheckNearWithCase(caseId, key, s.castSpeedMorePct, val.get<double>(), tol);
            } else if (key == "castSpeedMultiplier") {
                CheckNearWithCase(caseId, key, s.castSpeedMult, val.get<double>(), tol);
            } else if (key == "isSealedSkill") {
                CheckBoolWithCase(caseId, key, s.isSealedSkill, val.get<bool>());
            } else if (key == "maxSeals") {
                CheckNearWithCase(caseId, key, static_cast<double>(s.maxSeals), val.get<double>(), tol);
            } else if (key == "sealGainIntervalPercentOfCastTime") {
                CheckNearWithCase(caseId, key, s.sealGainIntervalPctOfCastTime, val.get<double>(), tol);
            } else if (key == "repeatsPerBrokenSeal") {
                CheckNearWithCase(caseId, key, static_cast<double>(s.repeatsPerBrokenSeal), val.get<double>(), tol);
            } else if (key == "repeatUseDamageMorePercent") {
                CheckNearWithCase(caseId, key, s.repeatUseDamageMorePct, val.get<double>(), tol);
            } else if (key == "repeatUseDamageMultiplier") {
                CheckNearWithCase(caseId, key, s.repeatUseDamageMult, val.get<double>(), tol);
            } else if (key == "cannotCrit") {
                CheckBoolWithCase(caseId, key, s.cannotCrit, val.get<bool>());
            } else if (key == "spellHitDamageMorePercent") {
                CheckNearWithCase(caseId, key, s.spellHitDamageMorePct, val.get<double>(), tol);
            } else if (key == "spellHitDamageMultiplier") {
                CheckNearWithCase(caseId, key, s.spellHitDamageMult, val.get<double>(), tol);
            } else if (key == "areaOfEffectIncreasedPercent") {
                CheckNearWithCase(caseId, key, s.areaOfEffectIncPct, val.get<double>(), tol);
            } else if (key == "areaOfEffectMorePercent") {
                CheckNearWithCase(caseId, key, s.areaOfEffectMorePct, val.get<double>(), tol);
            } else if (key == "areaOfEffectMultiplier") {
                CheckNearWithCase(caseId, key, s.areaOfEffectMult, val.get<double>(), tol);
            } else if (key == "areaDamageMorePercent") {
                CheckNearWithCase(caseId, key, s.areaDamageMorePct, val.get<double>(), tol);
            } else if (key == "areaDamageMultiplier") {
                CheckNearWithCase(caseId, key, s.areaDamageMult, val.get<double>(), tol);
            } else if (key == "critChanceMorePercent") {
                CheckNearWithCase(caseId, key, s.critChanceMorePct, val.get<double>(), tol);
            } else if (key == "critChanceMultiplier") {
                CheckNearWithCase(caseId, key, s.critChanceMult, val.get<double>(), tol);
            } else if (key == "critDamageBonusMorePercent") {
                CheckNearWithCase(caseId, key, s.critDamageBonusMorePct, val.get<double>(), tol);
            } else if (key == "critDamageBonusMultiplier") {
                CheckNearWithCase(caseId, key, s.critDamageBonusMult, val.get<double>(), tol);
            } else if (key == "firePenetrationPercent") {
                CheckNearWithCase(caseId, key, s.penetrationPct[static_cast<std::size_t>(DamageType::Fire)], val.get<double>(), tol);
            } else if (key == "coldPenetrationPercent") {
                CheckNearWithCase(caseId, key, s.penetrationPct[static_cast<std::size_t>(DamageType::Cold)], val.get<double>(), tol);
            } else if (key == "lightningPenetrationPercent") {
                CheckNearWithCase(caseId, key, s.penetrationPct[static_cast<std::size_t>(DamageType::Lightning)], val.get<double>(), tol);
            } else if (key == "castSpeedIncreasedPercent") {
                CheckNearWithCase(caseId, key, s.castSpeedIncPct, val.get<double>(), tol);
            } else {
                CheckCondWithCase(caseId, "unhandled supportEffect expected key: " + key, false);
            }
            ++handledKeys;
        }
        CheckCondWithCase(caseId, "handledKeys != exp.size()", handledKeys == exp.size());
        ++checkedCases;
    }
    POE_CHECK(checkedCases == 14);
}

POE_TEST("P4b-2 p4b.json supportApplied (27 cases) match StatEngine calculations")
{
    const auto pack1 = LoadPack(1);
    const auto answers = LoadP4bAnswers();
    const auto& cases = answers.at("supportApplied");
    POE_CHECK(cases.is_array() && cases.size() == 27);

    std::size_t checkedCases = 0;
    for (const auto& entry : cases) {
        const auto caseId = entry.at("id").get<std::string>();
        const auto& inp = entry.at("input");
        const auto& exp = entry.at("expected");
        const double tol = std::max(entry.value("tolerance", 0.0), 1e-9);

        const auto activeId = inp.at("activeId").get<std::string>();
        const auto ssIdx = inp.at("statSetIndex").get<std::uint32_t>();
        const auto expectedLabel = inp.at("statSetLabel").get<std::string>();
        const auto level = static_cast<std::uint8_t>(inp.at("level").get<int>());
        const auto supportIds = inp.at("supportIds").get<std::vector<std::string>>();

        const auto snap = ComputeGen1SpellSnapshot(pack1, activeId, level, supportIds);
        const auto& skill = snap->slotStats[0];
        const auto* src = skill.FindDamageSource(ssIdx);
        CheckCondWithCase(caseId, "missing damageSource for statSetIndex", src != nullptr);
        if (!src) {
            continue;
        }
        CheckCondWithCase(caseId, "label mismatch: " + src->label + " vs " + expectedLabel,
            src->label == expectedLabel);

        // 관통 사례에서 어느 원소 관통을 테스트하는지 판별(저항 50/20/0 대조용)
        double activePenPct = 0.0;
        if (exp.contains("firePenetrationPercent")) {
            activePenPct = skill.penetrationPct[static_cast<std::size_t>(DamageType::Fire)];
        } else if (exp.contains("coldPenetrationPercent")) {
            activePenPct = skill.penetrationPct[static_cast<std::size_t>(DamageType::Cold)];
        } else if (exp.contains("lightningPenetrationPercent")) {
            activePenPct = skill.penetrationPct[static_cast<std::size_t>(DamageType::Lightning)];
        }

        std::size_t handledKeys = 0;
        for (const auto& [key, val] : exp.items()) {
            if (key == "projectileCount") {
                CheckNearWithCase(caseId, key, static_cast<double>(src->projectileCount), val.get<double>(), tol);
            } else if (key == "numberOfProjectilesCannotBeModified") {
                CheckBoolWithCase(caseId, key, src->numberOfProjectilesCannotBeModified, val.get<bool>());
            } else if (key == "chainCount") {
                CheckNearWithCase(caseId, key, static_cast<double>(src->chainCount), val.get<double>(), tol);
            } else if (key == "projectilesFork") {
                CheckBoolWithCase(caseId, key, skill.forkEnabled, val.get<bool>());
            } else if (key == "forkCountMax") {
                CheckNearWithCase(caseId, key, static_cast<double>(skill.forkCountMax), val.get<double>(), tol);
            } else if (key == "forkedProjectileDamageMorePercent") {
                CheckNearWithCase(caseId, key, skill.forkedProjectileDamageMorePct, val.get<double>(), tol);
            } else if (key == "forkedProjectileDamageMultiplier") {
                CheckNearWithCase(caseId, key, skill.forkedProjectileDamageMult, val.get<double>(), tol);
            } else if (key == "alwaysPierce") {
                CheckBoolWithCase(caseId, key, src->alwaysPierce, val.get<bool>());
            } else if (key == "pierceChancePercent") {
                CheckNearWithCase(caseId, key, skill.supportPierceChancePct, val.get<double>(), tol);
            } else if (key == "pierceCount") {
                CheckNearWithCase(caseId, key, static_cast<double>(src->pierceCount), val.get<double>(), tol);
            } else if (key == "piercedEnemyDamageMorePercent") {
                CheckNearWithCase(caseId, key, skill.piercedEnemyDamageMorePct, val.get<double>(), tol);
            } else if (key == "piercedEnemyDamageMultiplier") {
                CheckNearWithCase(caseId, key, skill.piercedEnemyDamageMult, val.get<double>(), tol);
            } else if (key == "baseRadiusPoe") {
                CheckNearWithCase(caseId, key, src->baseRadiusPoe, val.get<double>(), tol);
            } else if (key == "areaOfEffectMod") {
                CheckNearWithCase(caseId, key, src->areaOfEffectMod, val.get<double>(), tol);
            } else if (key == "exactAreaOfEffectMod") {
                CheckNearWithCase(caseId, key, src->exactAreaOfEffectMod, val.get<double>(), tol);
            } else if (key == "radiusPoe") {
                CheckNearWithCase(caseId, key, src->radiusPoe, val.get<double>(), tol);
            } else if (key == "radiusSkyrim") {
                CheckNearWithCase(caseId, key, src->radiusSkyrim, val.get<double>(), tol);
            } else if (key == "echoedAreaOfEffectIncreasedPercent") {
                CheckNearWithCase(caseId, key, skill.echoedAreaOfEffectIncPct, val.get<double>(), tol);
            } else if (key == "echoedAreaOfEffectMod") {
                CheckNearWithCase(caseId, key, src->echoedAreaOfEffectMod, val.get<double>(), tol);
            } else if (key == "echoedRadiusPoe") {
                CheckNearWithCase(caseId, key, src->echoedRadiusPoe, val.get<double>(), tol);
            } else if (key == "echoedRadiusSkyrim") {
                CheckNearWithCase(caseId, key, src->echoedRadiusSkyrim, val.get<double>(), tol);
            } else if (key == "baseCastTimeSeconds") {
                CheckNearWithCase(caseId, key, skill.baseCastTimeSec, val.get<double>(), tol);
            } else if (key == "castSpeedMod") {
                CheckNearWithCase(caseId, key, skill.castSpeedMult, val.get<double>(), tol);
            } else if (key == "castTimeSeconds") {
                CheckNearWithCase(caseId, key, skill.castTimeSec, val.get<double>(), tol);
            } else if (key == "exactCastSpeedMod") {
                CheckNearWithCase(caseId, key, skill.exactCastSpeedMult, val.get<double>(), tol);
            } else if (key == "exactCastTimeSeconds") {
                CheckNearWithCase(caseId, key, skill.exactCastTimeSec, val.get<double>(), tol);
            } else if (key == "echoCascades") {
                CheckNearWithCase(caseId, key, static_cast<double>(skill.echoCascades), val.get<double>(), tol);
            } else if (key == "totalRepeats") {
                CheckNearWithCase(caseId, key, static_cast<double>(skill.totalRepeats), val.get<double>(), tol);
            } else if (key == "isSealedSkill") {
                CheckBoolWithCase(caseId, key, skill.isSealedSkill, val.get<bool>());
            } else if (key == "maxSeals") {
                CheckNearWithCase(caseId, key, static_cast<double>(skill.maxSeals), val.get<double>(), tol);
            } else if (key == "repeatsPerBrokenSeal") {
                CheckNearWithCase(caseId, key, static_cast<double>(skill.repeatsPerBrokenSeal), val.get<double>(), tol);
            } else if (key == "sealGainIntervalPercentOfCastTime") {
                CheckNearWithCase(caseId, key, skill.sealGainIntervalPctOfCastTime, val.get<double>(), tol);
            } else if (key == "sealGainIntervalSeconds") {
                CheckNearWithCase(caseId, key, skill.sealGainIntervalSec, val.get<double>(), tol);
            } else if (key == "timeToMaxSealsSeconds") {
                CheckNearWithCase(caseId, key, skill.timeToMaxSealsSec, val.get<double>(), tol);
            } else if (key == "repeatUseDamageMorePercent") {
                CheckNearWithCase(caseId, key, skill.repeatUseDamageMorePct, val.get<double>(), tol);
            } else if (key == "repeatUseDamageMultiplier") {
                CheckNearWithCase(caseId, key, skill.repeatUseDamageMult, val.get<double>(), tol);
            } else if (key == "damageMoreMultiplier") {
                CheckNearWithCase(caseId, key, src->damageMoreMult, val.get<double>(), tol);
            } else if (key == "exactDamageMoreMultiplier") {
                CheckNearWithCase(caseId, key, src->exactDamageMoreMult, val.get<double>(), tol);
            } else if (key == "baseFireDamageMin") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Fire)].min, val.get<double>(), tol);
            } else if (key == "baseFireDamageMax") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Fire)].max, val.get<double>(), tol);
            } else if (key == "baseColdDamageMin") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Cold)].min, val.get<double>(), tol);
            } else if (key == "baseColdDamageMax") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Cold)].max, val.get<double>(), tol);
            } else if (key == "baseLightningDamageMin") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].min, val.get<double>(), tol);
            } else if (key == "baseLightningDamageMax") {
                CheckNearWithCase(caseId, key, src->baseDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].max, val.get<double>(), tol);
            } else if (key == "fireDamageMin") {
                CheckNearWithCase(caseId, key, src->hitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].min, val.get<double>(), tol);
            } else if (key == "fireDamageMax") {
                CheckNearWithCase(caseId, key, src->hitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].max, val.get<double>(), tol);
            } else if (key == "coldDamageMin") {
                CheckNearWithCase(caseId, key, src->hitDamage.byType[static_cast<std::size_t>(DamageType::Cold)].min, val.get<double>(), tol);
            } else if (key == "coldDamageMax") {
                CheckNearWithCase(caseId, key, src->hitDamage.byType[static_cast<std::size_t>(DamageType::Cold)].max, val.get<double>(), tol);
            } else if (key == "lightningDamageMin") {
                CheckNearWithCase(caseId, key, src->hitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].min, val.get<double>(), tol);
            } else if (key == "lightningDamageMax") {
                CheckNearWithCase(caseId, key, src->hitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].max, val.get<double>(), tol);
            } else if (key == "pobRoundedFireDamageMin") {
                CheckNearWithCase(caseId, key, src->pobRoundedHitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].min, val.get<double>(), tol);
            } else if (key == "pobRoundedFireDamageMax") {
                CheckNearWithCase(caseId, key, src->pobRoundedHitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].max, val.get<double>(), tol);
            } else if (key == "pobRoundedColdDamageMin") {
                CheckNearWithCase(caseId, key, src->pobRoundedHitDamage.byType[static_cast<std::size_t>(DamageType::Cold)].min, val.get<double>(), tol);
            } else if (key == "pobRoundedColdDamageMax") {
                CheckNearWithCase(caseId, key, src->pobRoundedHitDamage.byType[static_cast<std::size_t>(DamageType::Cold)].max, val.get<double>(), tol);
            } else if (key == "pobRoundedLightningDamageMin") {
                CheckNearWithCase(caseId, key, src->pobRoundedHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].min, val.get<double>(), tol);
            } else if (key == "pobRoundedLightningDamageMax") {
                CheckNearWithCase(caseId, key, src->pobRoundedHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].max, val.get<double>(), tol);
            } else if (key == "repeatFireDamageMin") {
                CheckNearWithCase(caseId, key, src->repeatHitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].min, val.get<double>(), tol);
            } else if (key == "repeatFireDamageMax") {
                CheckNearWithCase(caseId, key, src->repeatHitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].max, val.get<double>(), tol);
            } else if (key == "repeatLightningDamageMin") {
                CheckNearWithCase(caseId, key, src->repeatHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].min, val.get<double>(), tol);
            } else if (key == "repeatLightningDamageMax") {
                CheckNearWithCase(caseId, key, src->repeatHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)].max, val.get<double>(), tol);
            } else if (key == "cannotCrit") {
                CheckBoolWithCase(caseId, key, skill.cannotCrit, val.get<bool>());
            } else if (key == "baseCritChancePercent") {
                CheckNearWithCase(caseId, key, src->baseCritChancePct, val.get<double>(), tol);
            } else if (key == "effectiveCritChancePercent") {
                CheckNearWithCase(caseId, key, skill.EffectiveCritChancePctFor(*src), val.get<double>(), tol);
                if (ssIdx == 1) {
                    CheckNearWithCase(caseId, key + "(skill)", skill.EffectiveCritChancePct(), val.get<double>(), tol);
                }
            } else if (key == "baseCritDamageBonusPercent") {
                CheckNearWithCase(caseId, key, skill.baseCritDamageBonusPct, val.get<double>(), tol);
            } else if (key == "effectiveCritDamageBonusPercent") {
                CheckNearWithCase(caseId, key, skill.EffectiveCritDamageBonusPct(), val.get<double>(), tol);
            } else if (key == "effectiveCritMultiplier") {
                CheckNearWithCase(caseId, key, skill.EffectiveCritMultiplier(), val.get<double>(), tol);
            } else if (key == "firePenetrationPercent") {
                CheckNearWithCase(caseId, key, skill.penetrationPct[static_cast<std::size_t>(DamageType::Fire)], val.get<double>(), tol);
            } else if (key == "coldPenetrationPercent") {
                CheckNearWithCase(caseId, key, skill.penetrationPct[static_cast<std::size_t>(DamageType::Cold)], val.get<double>(), tol);
            } else if (key == "lightningPenetrationPercent") {
                CheckNearWithCase(caseId, key, skill.penetrationPct[static_cast<std::size_t>(DamageType::Lightning)], val.get<double>(), tol);
            } else if (key == "effectiveEnemyResistAt50") {
                CheckNearWithCase(caseId, key, PobPenetrationEffectiveResist(50.0, activePenPct), val.get<double>(), tol);
            } else if (key == "effectiveEnemyResistAt20") {
                CheckNearWithCase(caseId, key, PobPenetrationEffectiveResist(20.0, activePenPct), val.get<double>(), tol);
            } else if (key == "effectiveEnemyResistAt0") {
                CheckNearWithCase(caseId, key, PobPenetrationEffectiveResist(0.0, activePenPct), val.get<double>(), tol);
            } else {
                CheckCondWithCase(caseId, "unhandled supportApplied expected key: " + key, false);
            }
            ++handledKeys;
        }
        CheckCondWithCase(caseId, "handledKeys != exp.size()", handledKeys == exp.size());
        ++checkedCases;
    }
    POE_CHECK(checkedCases == 27);
}

POE_TEST("P4b-2 ModFlag.Area isolation, per-skill penetration isolation, and generation-zero invariance")
{
    const auto pack1 = LoadPack(1);
    const auto pack0 = LoadPack(0);
    Config config;
    config.enforceGemRequirements = false;

    // 1. Fireball + ConcentratedArea: Explosion(ss2, isAreaDamage=true)만 +30%, Projectile(ss1, isAreaDamage=false)은 1.0배
    {
        const auto snap = ComputeGen1SpellSnapshot(pack1, "gem.Fireball", 20, { "sup.ConcentratedArea" });
        const auto& skill = snap->slotStats[0];
        const auto* proj = skill.FindDamageSource(1);
        const auto* expl = skill.FindDamageSource(2);
        POE_CHECK(proj != nullptr && expl != nullptr);
        POE_CHECK(!proj->isAreaDamage && expl->isAreaDamage);
        POE_CHECK_NEAR(proj->damageMoreMult, 1.0, 1e-9);
        POE_CHECK_NEAR(expl->damageMoreMult, 1.3, 1e-9);
        POE_CHECK_NEAR(skill.baseHitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].min, 224.0, 1e-9);
        POE_CHECK_NEAR(expl->hitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].min, 291.2, 1e-9);
    }

    // 2. 스킬별 원소 관통은 해당 스킬 칸에만 붙고, 스냅숏 전역 관통이나 다른 스킬 칸으로 새지 않는다
    {
        Layer1Input l1;
        l1.gemGeneration = 1;
        l1.enforceGemReadiness = false;
        l1.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "gem.Fireball", .level = 20, .socketCount = 2,
                .socketedGems = { { .instanceId = 10, .gemId = "sup.FirePenetration1", .level = 1, .socketCount = 0 } } } };
        l1.slots[1] = { .slotIndex = 1, .occupied = true,
            .gem = { .instanceId = 2, .gemId = "gem.Arc", .level = 20, .socketCount = 2 } };

        StatEngine engine;
        engine.SetLayer1(l1);
        POE_CHECK(engine.RebuildIfDirty(pack1, config));
        const auto snap = engine.GetSnapshot();
        POE_CHECK_NEAR(snap->slotStats[0].penetrationPct[static_cast<std::size_t>(DamageType::Fire)], 30.0, 1e-9);
        POE_CHECK_NEAR(snap->slotStats[1].penetrationPct[static_cast<std::size_t>(DamageType::Fire)], 0.0, 1e-9);
        POE_CHECK_NEAR(snap->penetrationPct[static_cast<std::size_t>(DamageType::Fire)], 0.0, 1e-9);
    }

    // 3. 세대 0(PoE1) 경로는 PoE1 보조 키 처리·피해 계산이 그대로 유지되고 damageSources는 비어 있다
    {
        Layer1Input l0;
        l0.gemGeneration = 0;
        l0.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "Fireball", .level = 10, .socketCount = 4,
                .socketedGems = {
                    { .instanceId = 11, .gemId = "SupportGreaterMultipleProjectiles", .level = 10, .socketCount = 0 },
                    { .instanceId = 12, .gemId = "SupportFork", .level = 10, .socketCount = 0 },
                    { .instanceId = 13, .gemId = "SupportChain", .level = 10, .socketCount = 0 }
                } } };
        StatEngine engine;
        engine.SetLayer1(l0);
        POE_CHECK(engine.RebuildIfDirty(pack0, config));
        const auto snap = engine.GetSnapshot();
        const auto& fb0 = snap->slotStats[0];
        POE_CHECK(fb0.damageSources.empty());
        POE_CHECK(fb0.projectileCount == 5);
        POE_CHECK(fb0.forkEnabled);
        POE_CHECK(fb0.chainCount == 2);
        POE_CHECK(!fb0.cannotCrit);
        POE_CHECK(fb0.baseHitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].Average() > 0.0);
    }
}

POE_TEST("P4b-3 Arctic Armour burst is a gen1 cold spell damage source per stage (decision 306)")
{
    const auto pack1 = LoadPack(1);
    for (const std::uint8_t level : { std::uint8_t{ 1 }, std::uint8_t{ 20 } }) {
        const auto values = ReadArcticArmourValues(pack1, level);
        POE_CHECK(values.has_value());
        const auto snap = ComputeGen1SpellSnapshot(pack1, "gem.ArcticArmour", level);
        const auto* primary = snap->slotStats[0].FindDamageSource(1);
        POE_CHECK(primary != nullptr);
        if (!primary || !values) {
            continue;
        }
        const auto& cold = primary->baseDamage.byType[static_cast<std::size_t>(DamageType::Cold)];
        POE_CHECK(std::abs(cold.min - values->minColdPerStagePoe) < 1e-9);
        POE_CHECK(std::abs(cold.max - values->maxColdPerStagePoe) < 1e-9);
        POE_CHECK(primary->hitDamage.byType[static_cast<std::size_t>(DamageType::Cold)].Average() > 0.0);
        POE_CHECK(std::abs(primary->baseCritChancePct - values->critChancePercent) < 1e-9);
    }
    // 피해 스탯이 없는 버프(철의 수호·긴요한 시기)는 피해원을 만들지 않는다.
    POE_CHECK(ComputeGen1SpellSnapshot(pack1, "gem.TimeOfNeed", 1)->slotStats[0].damageSources.empty());
    POE_CHECK(ComputeGen1SpellSnapshot(pack1, "gem.IronWard", 1)->slotStats[0].damageSources.empty());
}
