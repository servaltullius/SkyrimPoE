#include "test_harness.h"
#include "core/ArrowRain.h"
#include "core/WeaponClass.h"
#include "core/BowGemStats.h"
#include "core/CleanupVerification.h"
#include "core/RulesPack.h"

#include <fstream>
#include <nlohmann/json.hpp>
#include <numbers>

using namespace SkyrimPoE::Core;

POE_TEST("P4b5 rain gear uses the actual Rain and Bow attack types")
{
    constexpr RangedProjectileModifiers gear{.bowRainIncreasedPct = 50.0, .rainAdditionalCount = 1,
        .mergingDoubleChancePct = 20.0};
    int rolls = 0;
    const auto roll = [&rolls] { ++rolls; return 0.0; };
    const std::unordered_set<std::string> rainOfArrows{"Attack", "Rain", "Bow", "ProjectileNumber"};
    const std::unordered_set<std::string> rainOfSteel{"Attack", "Rain", "ProjectileNumber"};
    const std::unordered_set<std::string> lightningArrow{"Attack", "Bow", "Projectile", "CanBecomeArrowRain"};
    const std::unordered_set<std::string> basicCrossbow{"Attack", "Projectile", "ProjectilesFromUser"};
    POE_CHECK(RollRangedProjectileCount(rainOfArrows, 4, false, gear, roll) == 7);
    POE_CHECK(RollRangedProjectileCount(rainOfArrows, 3, false, {.bowRainIncreasedPct = 50.0}, roll) == 4);
    POE_CHECK(RollRangedProjectileCount(rainOfSteel, 4, false, gear, roll) == 5);
    POE_CHECK(RollRangedProjectileCount(lightningArrow, 4, false, gear, roll) == 4);
    POE_CHECK(RollRangedProjectileCount(basicCrossbow, 4, false, gear, roll) == 4);
    POE_CHECK(RollRangedProjectileCount(rainOfArrows, 4, true, gear, roll) == 4);
    POE_CHECK(RollRangedProjectileCount(rainOfArrows, 0, false, gear, roll) == 0);
    POE_CHECK(RollRangedProjectileCount(rainOfArrows, 15, false, gear, roll) == kMaxCastProjectiles);
    POE_CHECK(rolls == 0);
}

POE_TEST("P4b5 merging rolls once per shot on the firing effect and doubles the projectile count")
{
    constexpr RangedProjectileModifiers gear{.mergingDoubleChancePct = 20.0};
    const std::unordered_set<std::string> fragmentationRounds{"Attack", "Projectile", "Merging"};
    const std::unordered_set<std::string> loadFragmentationRounds{"Attack", "CrossbowAmmoSkill"};
    int rolls = 0;
    double random = 0.19;
    const auto roll = [&] { ++rolls; return random; };
    POE_CHECK(RollRangedProjectileCount(loadFragmentationRounds, 5, false, gear, roll) == 5);
    POE_CHECK(RollRangedProjectileCount(fragmentationRounds, 5, true, gear, roll) == 5);
    POE_CHECK(rolls == 0);
    POE_CHECK(RollRangedProjectileCount(fragmentationRounds, 5, false, gear, roll) == 10);
    POE_CHECK(rolls == 1);
    random = 0.20;
    POE_CHECK(RollRangedProjectileCount(fragmentationRounds, 5, false, gear, roll) == 5);
    POE_CHECK(rolls == 2);
    POE_CHECK(RollRangedProjectileCount(fragmentationRounds, 9, false,
        {.mergingDoubleChancePct = 100.0}, roll) == 18);
    POE_CHECK(rolls == 2);
    random = 0.149;
    for (const auto base : {8, 10, 16, 255}) {
        POE_CHECK(RollRangedProjectileCount(fragmentationRounds, static_cast<std::uint8_t>(base), false,
            {.mergingDoubleChancePct = 15.0}, roll) == base * 2);
    }
    POE_CHECK(rolls == 6);
    random = 0.15;
    POE_CHECK(RollRangedProjectileCount(fragmentationRounds, 10, false,
        {.mergingDoubleChancePct = 15.0}, roll) == 10);
}

POE_TEST("P4b5 Ice Shot discards subthreshold chill but builds freeze before and after the chill threshold")
{
    DataPack pack;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
    const auto gem = ResolveBowGemStats(pack, "gem.IceShot", 1);
    POE_CHECK(gem);
    // Thresholds of 100 isolate the level-one gem's 80% cold conversion, 50% more chill and 25% more freeze.
    AilmentSystem ailments;
    HitAilmentInput hit;
    hit.targetAilmentThresholdPoe = hit.targetPoiseThresholdPoe = 100.0;
    hit.skill = BowPrimaryAilmentModifiers(gem, {});
    hit.coldDamageAfterResistanceMultiplier = 0.5;
    const auto apply = [&](std::uint32_t id, double damage) {
        const auto packet = BowPrimaryAilmentPacket(*gem, damage, {});
        hit.coldHitPoe = packet.byType[static_cast<std::size_t>(DamageType::Cold)].Average();
        return ailments.ApplyHitAilmentsAt(id, hit, 0.0, false);
    };
    POE_CHECK(!apply(1, 24.9).appliedChill);
    const auto* below = ailments.GetState(1);
    POE_CHECK(below && below->chillRemaining == 0.0);
    const auto freeze = static_cast<std::size_t>(PoiseKind::Freeze);
    POE_CHECK_NEAR(below->poise[freeze].ratio, 24.9 * 0.8 * 0.5 * 1.25 * 2.1 / 100.0, 1e-9);
    const auto at = apply(2, 25.0);
    POE_CHECK(at.appliedChill && !at.appliedFreeze);
    const auto* threshold = ailments.GetState(2);
    POE_CHECK(threshold);
    POE_CHECK_NEAR(threshold->chillRatio, 0.30, 1e-9);
    POE_CHECK_NEAR(threshold->poise[freeze].ratio, 0.2625, 1e-9);
    const auto large = apply(3, 100.0);
    POE_CHECK(large.appliedChill && large.appliedFreeze);
    POE_CHECK_NEAR(ailments.GetState(3)->chillRatio, 0.50, 1e-9);
}

POE_TEST("P4b5 a frost bow keeps buildup between four-second shots and uses actual maximum life")
{
    const auto& rules = ActiveRuleValues();
    HitAilmentInput hit;
    hit.targetPoiseThresholdPoe = rules.levelTables.At(rules.levelTables.poiseThreshold, 1);
    hit.skill = kWeaponElementModifiers;
    hit.coldDamageAfterResistanceMultiplier = 0.5;
    AilmentSystem ailments;
    constexpr auto freeze = static_cast<std::size_t>(PoiseKind::Freeze);
    const auto shoot = [&](std::uint32_t target, double maximum, double time) {
        hit.coldHitPoe = WeaponElementHitPoe(DamageType::Cold, 8.0, maximum, 1);
        return ailments.ApplyHitAilmentsAt(target, hit, time, false).appliedFreeze;
    };
    for (unsigned shot = 0; shot < 6; ++shot) {
        POE_CHECK(!shoot(1, 120.0, 4.1 * shot));
        POE_CHECK_NEAR(ailments.GetState(1)->poise[freeze].ratio, 0.07 * (shot + 1), 1e-9);
    }
    // 원소 몫·50% 냉기 저항은 그대로 두고 최대 생명만 줄이면 한 발의 누적량이 7%에서 28%로 오른다.
    POE_CHECK(!shoot(1, 30.0, 24.6));
    POE_CHECK(!shoot(1, 30.0, 28.7));
    POE_CHECK(shoot(1, 30.0, 32.8));
    POE_CHECK(!shoot(2, 120.0, 0.0));
    (void)ailments.TickActorAt(2, 8.0, false);
    POE_CHECK_NEAR(ailments.GetState(2)->poise[freeze].ratio, 0.07, 1e-9);
    (void)ailments.TickActorAt(2, 9.0, false);
    POE_CHECK_NEAR(ailments.GetState(2)->poise[freeze].ratio, 0.02, 1e-9);
}

POE_TEST("P4b5 a gem elemental share consumes only that enchantment ailment roll")
{
    DataPack pack;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
    for (const auto& [id, element] : { std::pair{"gem.LightningArrow", DamageType::Lightning},
                                      std::pair{"gem.IceShot", DamageType::Cold} }) {
        const auto gem = ResolveBowGemStats(pack, id, 1);
        POE_CHECK(gem);
        const auto other = element == DamageType::Cold ? DamageType::Lightning : DamageType::Cold;
        const auto coverage = WeaponAilmentElements::FromHit(BowPrimaryAilmentPacket(*gem, 100.0, {}));
        POE_CHECK(coverage.Includes(element) && !coverage.Includes(other));
        NativeAttackAugmentStats brutality;
        brutality.dealNoElemental = true;
        POE_CHECK(!WeaponAilmentElements::FromHit(BowPrimaryAilmentPacket(*gem, 100.0, brutality)).Includes(element));
    }
}

POE_TEST("P4b5 Brutality prevents poison from the physical bow hit while preserving bleed")
{
    AilmentSystem ailments;
    HitAilmentInput in;
    in.physHitPoe = 100.0;
    in.bleedChancePct = in.poisonChancePct = 100.0;
    const auto unlinked = ailments.ApplyHitAilmentsAt(1, in, 0.0, false);
    POE_CHECK(unlinked.appliedPoison && unlinked.appliedBleed);
    NativeAttackAugmentStats brutality;
    brutality.dealNoChaos = true;
    in.skill = BowPrimaryAilmentModifiers(std::nullopt, brutality);
    const auto linked = ailments.ApplyHitAilmentsAt(2, in, 0.0, false);
    POE_CHECK(!linked.appliedPoison && linked.appliedBleed);
}

POE_TEST("P4b5 loading a P4b4 starter ledger grants only the three new bow gems once")
{
    const std::vector<std::string> bowIds{ "gem.LightningArrow", "gem.IceShot", "gem.PoisonBurstArrow" };
    std::vector<std::string> previous;
    for (const auto& entry : kGen1StarterExpectations) {
        if (entry.localFormId < 0x00093Au && std::ranges::find(bowIds, entry.contentId) == bowIds.end()) {
            previous.emplace_back(entry.contentId);
        }
    }
    POE_CHECK(previous.size() == 36);
    std::vector<std::string> delivered;
    auto grant = [&](const GemForms::StarterContentItem& item) -> std::optional<std::int32_t> {
        delivered.emplace_back(item.contentId);
        return 1;
    };
    const auto currentStarters = GemForms::ReadyStarterContent(1);
    std::vector starters(currentStarters.begin(), currentStarters.end());
    // 이 시험은 P4b-5 당시의 39종 지급표를 재현한다.
    std::erase_if(starters, [](const auto& item) { return item.localFormId >= 0x00093Au; });
    const auto first = GemForms::ApplyStarterGrant(1, starters, true, previous, grant);
    POE_CHECK(first.GrantedCount() == bowIds.size() && delivered == bowIds);
    const auto second = GemForms::ApplyStarterGrant(1, starters, true, previous, grant);
    POE_CHECK(second.GrantedCount() == 0 && previous.size() == 39 && delivered == bowIds);
}

POE_TEST("P4b5 ice shards from one impact share hit targets and expire by flight time or distance")
{
    BowShardGroup first(1);
    POE_CHECK(!first.Claim(1));
    POE_CHECK(first.Claim(2));
    POE_CHECK(!first.Claim(2));
    POE_CHECK(first.Claim(3));
    BowShardGroup second(1);
    POE_CHECK(second.Claim(2));
    BowShardLimits limits{ 100.0, 2.0 };
    POE_CHECK(!limits.Exceeded(100.0, 2.0));
    POE_CHECK(limits.Exceeded(101.0, 1.0));
    POE_CHECK(limits.Exceeded(50.0, 2.01));
}

POE_TEST("P4b5 bow impact uses level-specific primary and secondary damage sources")
{
    const std::filesystem::path dataDir(POE_TEST_DATA_DIR);
    DataPack pack;
    POE_CHECK(pack.LoadFromFile(dataDir / "packs/gen1/core.json"));
    POE_CHECK(!ResolveBowGemStats(pack, "attack:Bow", 1));
    POE_CHECK(!ResolveBowGemStats(pack, "gem.IceShot", 0));
    POE_CHECK(!ResolveBowGemStats(pack, "gem.IceShot", 21));
    std::ifstream input(dataDir / "poe2/answers/p4b5.json", std::ios::binary);
    const auto answers = nlohmann::json::parse(input);
    NativeAttackAugmentStats supports;
    NativeAttackAugmentStats brutality;
    brutality.dealNoElemental = true;
    for (const auto& row : answers.at("bowGem")) {
        const auto& expected = row.at("expected");
        const auto stats = ResolveBowGemStats(pack, row.at("input").at("gemId"), row.at("input").at("level"));
        POE_CHECK(stats);
        POE_CHECK_NEAR(stats->attackDamageMult, expected.at("attackDamageMult").get<double>(), 1e-9);
        POE_CHECK_NEAR(stats->manaCost, expected.at("manaCost").get<double>(), 1e-9);
        if (stats->effect == BowGemEffect::PoisonBurst) {
            POE_CHECK_NEAR(stats->radiusSkyrim, expected.at("radius").get<double>() * kPoe2ToSkyrimDistanceScale, 1e-9);
            POE_CHECK_NEAR(stats->poisonDurationSec, expected.at("durationSec").get<double>(), 1e-9);
            continue;
        }
        const bool isIce = stats->effect == BowGemEffect::IceShards;
        const auto element = static_cast<std::size_t>(isIce ? DamageType::Cold : DamageType::Lightning);
        const auto primary = BowPrimaryAilmentPacket(*stats, 100.0, supports);
        const auto secondary = BowSecondaryHitPacket(*stats, 100.0, supports);
        POE_CHECK_NEAR(primary.byType[element].Average(), expected.at("physicalConversionPct").get<double>(), 1e-9);
        POE_CHECK_NEAR(secondary.byType[element].Average(), expected.at("effectConversionPct").get<double>(), 1e-9);
        POE_CHECK_NEAR(primary.TotalAverage(), 100.0, 1e-9);
        POE_CHECK_NEAR(BowSecondaryHitPacket(*stats, 100.0, brutality).TotalAverage(), 0.0, 1e-9);
        if (isIce) {
            POE_CHECK_NEAR(1.0 + stats->primaryAilments.chillEffectMorePct / 100.0, expected.at("chillEffectMult").get<double>(), 1e-9);
            POE_CHECK_NEAR(1.0 + stats->primaryAilments.freezeBuildupMorePct / 100.0, expected.at("freezeBuildupMult").get<double>(), 1e-9);
            POE_CHECK(stats->count == expected.at("shards").get<unsigned>());
            POE_CHECK_NEAR(stats->radiusSkyrim, expected.at("spreadRadius").get<double>() * kPoe2ToSkyrimDistanceScale, 1e-9);
            POE_CHECK_NEAR(stats->shardSpeedVariation * 100.0, expected.at("speedVariationPct").get<double>(), 1e-9);
            POE_CHECK(expected.at("spreadAngleRaw").get<double>() == 300.0);
            POE_CHECK_NEAR(stats->shardSpreadRadians * 180.0 / std::numbers::pi, 30.0, 1e-9);
            POE_CHECK_NEAR(IceShardYaw(*stats, 0, stats->count), -IceShardYaw(*stats, stats->count - 1, stats->count), 1e-9);
            POE_CHECK_NEAR(IceShardYaw(*stats, stats->count - 1, stats->count) - IceShardYaw(*stats, 0, stats->count),
                stats->shardSpreadRadians, 1e-9);
        } else {
            POE_CHECK(stats->count == expected.at("additionalTargets").get<unsigned>());
            POE_CHECK(stats->beamChains == expected.at("beamChainCount").get<unsigned>());
            POE_CHECK(stats->arrowCannotChain && stats->primaryAilments.IsNeutral());
            POE_CHECK_NEAR(stats->radiusSkyrim, expected.at("radius").get<double>() * kPoe2ToSkyrimDistanceScale, 1e-9);
        }
    }
}

POE_TEST("P4b5 poison burst applies only poison and uses the source damage and skill duration")
{
    std::ifstream input(std::filesystem::path(POE_TEST_DATA_DIR) / "poe2/answers/p4b5.json", std::ios::binary);
    const auto row = nlohmann::json::parse(input).at("poison").at(0);
    const double base = row.at("input").at("physicalDamage").get<double>() + row.at("input").at("chaosDamage").get<double>();
    const double dps = row.at("expected").at("baseDps");
    DataPack pack;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
    const auto stats = ResolveBowGemStats(pack, "gem.PoisonBurstArrow", 1);
    POE_CHECK(stats);
    AilmentSystem ailments;
    POE_CHECK(ailments.ApplyPoisonWithoutHitAt(5, base, stats->poisonDurationSec, {}, 0.0, 0.0, false));
    const auto* state = ailments.GetState(5);
    POE_CHECK(state && state->activePoisonCount == 1 && state->bleedRemaining == 0.0);
    for (const auto& poise : state->poise) POE_CHECK(poise.IsEmpty());
    POE_CHECK_NEAR(ailments.TickActorAt(5, 1.0, false).chaosPoeDamage, dps, 1e-9);
    POE_CHECK_NEAR(ailments.TickActorAt(5, 20.0, false).chaosPoeDamage, dps * (stats->poisonDurationSec - 1.0), 1e-9);
    POE_CHECK(!ailments.GetState(5));
    POE_CHECK(!ailments.ApplyPoisonWithoutHitAt(5, 0.0, stats->poisonDurationSec, {}, 0.0, 0.0, false));
    PassiveAilmentStats mods{ .magnitudeIncPct = 25.0, .damageFasterPct = 100.0 };
    POE_CHECK(ailments.ApplyPoisonWithoutHitAt(5, base, stats->poisonDurationSec, mods, 25.0, 0.0, false));
    POE_CHECK_NEAR(ailments.TickActorAt(5, 20.0, false).chaosPoeDamage, dps * stats->poisonDurationSec * 1.5, 1e-9);
}

POE_TEST("1.0 Rain of Arrows keeps its actual volley size and separate impact timestamps")
{
    POE_CHECK(std::abs(RainMovementFactor(0.4, 0.8, 0) - 0.3) < 1e-8);
    POE_CHECK(std::abs(RainMovementFactor(0, 0.8, 15) - 0.405) < 1e-8);
    POE_CHECK(std::abs(RainMovementFactor(0.6, 0.8, 10) - 0.69) < 1e-8);
    POE_CHECK(RainMovementFactor(0.8, 0.8, 15) == 1.0);
    POE_CHECK(RainMovementFactor(0.65, 0.6, 0) == 1.0);
    POE_CHECK(std::abs(RainMovementFactor(0.65, 0.8, 0) - 0.70) < 1e-8);
    WeaponLocalStats alloy10, alloy15;
    alloy10.skillMovementPenaltyReductionPct = 10;
    alloy15.skillMovementPenaltyReductionPct = 15;
    POE_CHECK(alloy10 != alloy15);
    POE_CHECK(std::abs(RainMovementFactor(0, 0.6, alloy10.skillMovementPenaltyReductionPct) - 0.37) < 1e-8);
    const auto plain = MakeArrowRainPlan({.baseArrows = 30});
    POE_CHECK(plain && plain->arrowCount == 30);
    static_assert(ArrowRainPlan::kMaximumActiveRains == 1);
    POE_CHECK_NEAR(plain->rainRadiusSkyrim, 360.0, 1e-9);
    POE_CHECK_NEAR(plain->impactRadiusSkyrim, 70.0, 1e-9);
    POE_CHECK_NEAR(plain->firstImpactDelaySec, 1.2, 1e-9);
    POE_CHECK_NEAR(plain->impactIntervalSec, 0.08, 1e-9);
    POE_CHECK_NEAR(plain->minimumTargetHitIntervalSec, 0.12, 1e-9);
    // An arrow already in the air has to land before the next rain can take over.
    POE_CHECK(plain->fallSec > 0.0 && plain->fallSec < plain->firstImpactDelaySec);
    const auto last = plain->ImpactAt(29, 1.0, 0.0);
    POE_CHECK(last);
    POE_CHECK_NEAR(last->offsetSec, 3.52, 1e-9);
    POE_CHECK(!plain->ImpactAt(30, 0.5, 0.5));
    POE_CHECK(!plain->ImpactAt(0, -0.1, 0.5));

    const auto modified = MakeArrowRainPlan({.center = {130.0, 250.0}, .baseArrows = 39,
        .additionalArrows = 2, .increasedArrowCountPct = 50.0, .consumedFrenzy = true,
        .projectileSpeedMultiplier = 2.0, .radiusMultiplier = 1.5});
    POE_CHECK(modified && modified->arrowCount == 153);
    POE_CHECK_NEAR(modified->rainRadiusSkyrim, 540.0, 1e-9);
    POE_CHECK_NEAR(modified->impactRadiusSkyrim, 105.0, 1e-9);
    POE_CHECK_NEAR(modified->minimumTargetHitIntervalSec, 0.12, 1e-9);
    const auto center = modified->ImpactAt(0, 0.0, 0.9);
    const auto offset = modified->ImpactAt(1, 0.25, 0.25);
    POE_CHECK(center && offset);
    POE_CHECK_NEAR(center->position.x, 130.0, 1e-9);
    POE_CHECK_NEAR(center->position.y, 250.0, 1e-9);
    POE_CHECK_NEAR(center->offsetSec, 1.2, 1e-9);
    POE_CHECK_NEAR(offset->position.x, 130.0, 1e-9);
    POE_CHECK_NEAR(offset->position.y, 520.0, 1e-9);
    POE_CHECK_NEAR(offset->offsetSec, 1.24, 1e-9);
    POE_CHECK(!MakeArrowRainPlan({.baseArrows = 30, .projectileSpeedMultiplier = 0.0}));
}
