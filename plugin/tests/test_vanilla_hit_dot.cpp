#include "test_harness.h"

#include "core/AilmentSystem.h"
#include "core/DamageConversion.h"
#include "core/DataPack.h"
#include "core/MapSystem.h"
#include "core/RulesPack.h"

#include <filesystem>
#include <stdexcept>
#include <string>

using namespace SkyrimPoE::Core;

namespace
{
    constexpr std::uint32_t kTarget = 7;
    constexpr double kRawHit = 40.0;

    DataPack LoadCore(int generation)
    {
        DataPack pack;
        std::string error;
        const auto path = std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / ("gen" + std::to_string(generation)) / "core.json";
        if (!pack.LoadFromFile(path, &error)) throw std::runtime_error(error);
        return pack;
    }

    // 원본 적중 하나가 점화, 출혈, 중독을 모두 거는 입력. AilmentRuntime이 만드는 것과 같은 단위다.
    HitAilmentInput VanillaHit(std::uint32_t level, const DataPack& pack, const Config& config)
    {
        const double poe = MapSystem::EstimateVanillaHitPoe(kRawHit, level, pack);
        HitAilmentInput in;
        in.physHitPoe = poe;
        in.fireHitPoe = poe;
        in.heavyStunHitPoe = poe;
        in.targetAilmentThresholdPoe = MapSystem::AilmentThreshold(level);
        in.targetPoiseThresholdPoe = MapSystem::PoiseThreshold(level);
        in.skill.alwaysIgnite = true;
        in.bleedChancePct = in.poisonChancePct = 100.0;
        in.skill.damageOverTimeScale = MapSystem::VanillaHitDamageScale(level, pack, config);
        return in;
    }
}

POE_TEST("Decision 553: a vanilla hit deals the PoE share of its own damage over time at every level")
{
    const auto& rules = ActiveRuleValues();
    const auto share = [](double percentPerMinute, double seconds) { return percentPerMinute / 6000.0 * seconds; };
    const double ignite = share(rules.ignite.damagePercentPerMinute, rules.ignite.durationSeconds);
    const double bleed = share(rules.bleed.damagePercentPerMinute, rules.bleed.durationSeconds);
    const double poison = share(rules.poison.damagePercentPerMinute, rules.poison.durationSeconds);
    for (const int generation : { 0, 1 }) {
        const auto pack = LoadCore(generation);
        for (const double rollback : { 0.0, 0.5, 1.0 }) {
            Config config;
            config.offenseRollback = rollback;
            for (std::uint32_t level = 1; level <= 100; ++level) {
                AilmentSystem ailments;
                const auto applied = ailments.ApplyHitAilments(kTarget, VanillaHit(level, pack, config));
                POE_CHECK(applied.appliedIgnite && applied.appliedBleed && applied.appliedPoison);
                const auto dot = ailments.TickActor(kTarget, 60.0, false);
                POE_CHECK_NEAR(ConvertOffenseHit(dot.firePoeDamage, level, pack, config), kRawHit * ignite, 1e-6);
                POE_CHECK_NEAR(ConvertOffenseHit(dot.physPoeDamage, level, pack, config), kRawHit * bleed, 1e-6);
                POE_CHECK_NEAR(ConvertOffenseHit(dot.chaosPoeDamage, level, pack, config), kRawHit * poison, 1e-6);
            }
        }
    }
}

POE_TEST("Decision 553: the scale changes neither chances, buildup nor meta energy")
{
    const auto pack = LoadCore(1);
    const Config config;
    for (const std::uint32_t level : { 1u, 30u, 65u, 100u }) {
        auto scaled = VanillaHit(level, pack, config);
        auto plain = scaled;
        plain.skill.damageOverTimeScale = 1.0;
        AilmentSystem a, b;
        const auto left = a.ApplyHitAilments(kTarget, scaled);
        const auto right = b.ApplyHitAilments(kTarget, plain);
        POE_CHECK(left.igniteTotalPoe > 0.0);
        POE_CHECK_NEAR(left.igniteTotalPoe, right.igniteTotalPoe, 1e-9);
        POE_CHECK_NEAR(a.FlammabilityChancePercent(kTarget), b.FlammabilityChancePercent(kTarget), 1e-9);
        const auto stun = static_cast<std::size_t>(PoiseKind::HeavyStun);
        POE_CHECK_NEAR(a.GetState(kTarget)->poise[stun].ratio, b.GetState(kTarget)->poise[stun].ratio, 1e-9);
    }
}

POE_TEST("Ignite energy counts the damage the ignite will really deal")
{
    const auto pack = LoadCore(1);
    const Config config;
    for (const double magnitude : { 0.0, 60.0 }) {
        for (const double faster : { 0.0, 50.0 }) {
            for (const bool blackfire : { false, true }) {
                auto in = VanillaHit(30, pack, config);
                in.bleedChancePct = in.poisonChancePct = 0.0;
                auto& mods = in.modifiers[static_cast<std::size_t>(AilmentKind::Ignite)];
                mods.magnitudeIncPct = magnitude;
                mods.damageFasterPct = faster;
                in.skill.blackfireBolt = blackfire;
                AilmentSystem ailments;
                const auto applied = ailments.ApplyHitAilments(kTarget, in);
                POE_CHECK(applied.appliedIgnite);
                const auto dot = ailments.TickActor(kTarget, 60.0, false);
                const double dealt = dot.firePoeDamage + dot.chaosPoeDamage;
                POE_CHECK(dealt > 0.0);
                POE_CHECK_NEAR(applied.igniteTotalPoe * in.skill.damageOverTimeScale, dealt, 1e-6);
            }
        }
    }
}

POE_TEST("Decision 553: a vanilla hit replaces a full set of ignites and bleeds only when a skill of the same damage would")
{
    const auto pack = LoadCore(1);
    const Config config;
    for (const std::uint32_t level : { 1u, 30u, 90u }) {
        const auto vanilla = VanillaHit(level, pack, config);
        const double scale = vanilla.skill.damageOverTimeScale;
        auto skill = vanilla;
        skill.skill.damageOverTimeScale = 1.0;
        skill.physHitPoe = skill.fireHitPoe = vanilla.fireHitPoe * scale;
        for (const double strength : { 0.5, 2.0 }) {
            auto earlier = skill;
            earlier.physHitPoe = earlier.fireHitPoe = skill.fireHitPoe * strength;
            AilmentSystem a, b;
            for (int i = 0; i < 16; ++i) {
                (void)a.ApplyHitAilments(kTarget, earlier);
                (void)b.ApplyHitAilments(kTarget, earlier);
            }
            const auto left = a.ApplyHitAilments(kTarget, vanilla);
            const auto right = b.ApplyHitAilments(kTarget, skill);
            POE_CHECK(left.appliedIgnite == right.appliedIgnite && left.appliedBleed == right.appliedBleed);
            POE_CHECK(left.appliedIgnite == (strength < 1.0) && left.appliedBleed == (strength < 1.0));
        }
    }
}

POE_TEST("Decision 553: a vanilla hit leeches from the damage a skill would need to deal the same hit")
{
    for (const int generation : { 0, 1 }) {
        const auto pack = LoadCore(generation);
        const Config config;
        for (std::uint32_t level = 1; level <= 100; ++level) {
            const double poe = MapSystem::EstimateVanillaHitPoe(kRawHit, level, pack) *
                MapSystem::VanillaHitDamageScale(level, pack, config);
            POE_CHECK_NEAR(ConvertOffenseHit(poe, level, pack, config), kRawHit, 1e-6);
        }
    }
}
