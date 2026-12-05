#include "test_harness.h"
#include "core/BowGemStats.h"
#include "core/CleanupVerification.h"
#include "core/RulesPack.h"

#include <fstream>
#include <nlohmann/json.hpp>
#include <numbers>

using namespace SkyrimPoE::Core;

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
