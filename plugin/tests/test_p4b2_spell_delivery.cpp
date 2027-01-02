#include "test_harness.h"

#include "core/AilmentSystem.h"
#include "core/DataPack.h"
#include "core/Gen1SpellDelivery.h"
#include "core/RulesPack.h"
#include "core/SkillSystem.h"
#include "core/StatEngine.h"
#include "core/Types.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using namespace SkyrimPoE::Core;

namespace
{
    DataPack LoadGen1Pack()
    {
        DataPack pack;
        std::string err;
        const auto packPath = std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "core.json";
        if (!pack.LoadFromFile(packPath, &err)) {
            throw std::runtime_error("Failed to load gen1 core.json: " + err);
        }
        return pack;
    }

    const DataPack& Gen1Pack()
    {
        static const DataPack pack = LoadGen1Pack();
        return pack;
    }

    struct Gen1Fixture
    {
        Layer1Input l1;
        std::shared_ptr<const StatSnapshot> snap;

        [[nodiscard]] const ComputedSkillStats& Stats() const { return snap->slotStats[0]; }
    };

    Gen1Fixture ComputeGen1(const std::string& activeId, std::uint8_t level, const std::vector<std::string>& supportIds = {},
        bool resoluteTechnique = false, const PassiveStatTotals* passives = nullptr)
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
            gem.socketedGems.push_back(GemInstance{ .instanceId = nextSupId++, .gemId = sid, .level = 1, .socketCount = 0 });
        }

        Gen1Fixture fx;
        fx.l1.gemGeneration = 1;
        fx.l1.enforceGemReadiness = false;
        if (passives) {
            fx.l1.passives = *passives;
        }
        fx.l1.passives.resoluteTechnique = resoluteTechnique;
        fx.l1.slots[0] = { .slotIndex = 0, .occupied = true, .gem = std::move(gem) };

        StatEngine engine;
        engine.SetLayer1(fx.l1);
        POE_CHECK(engine.RebuildIfDirty(Gen1Pack(), config));
        fx.snap = engine.GetSnapshot();
        return fx;
    }

    TriggeredSpellCast Gen1HandCast(const ComputedSkillStats& stats)
    {
        TriggeredSpellCast cast;
        cast.gemId = stats.gemId;
        cast.isHandCast = true;
        cast.poeBaseHitDamage = stats.baseHitDamage;
        cast.effectiveCritChancePct = stats.EffectiveCritChancePct();
        cast.spellRepeatCount = stats.spellRepeatCount;
        cast.projectileCount = stats.projectileCount;
        cast.chainCount = stats.chainCount;
        cast.projectilePierceChancePct = stats.projectilePierceChancePct;
        FillGen1CastData(cast, stats, 1);
        return cast;
    }

    Gen1CastSource KnockbackSource()
    {
        Gen1CastSource src;
        src.globalKnockback = true;
        src.knockbackMorePctAtMinDist = 50.0;
        src.knockbackMorePctAtMaxDist = -90.0;
        src.knockbackDistanceLimitSkyrim = 200.0;
        return src;
    }
}

POE_TEST("P4b-2 delivery: execution kind comes from the generated content table, not gem names")
{
    POE_CHECK(Gen1DeliveryForContent("gem.Spark") == Gen1DeliveryKind::Projectile);
    POE_CHECK(Gen1DeliveryForContent("gem.Fireball") == Gen1DeliveryKind::Projectile);
    POE_CHECK(Gen1DeliveryForContent("gem.FrostBolt") == Gen1DeliveryKind::Projectile);
    POE_CHECK(Gen1DeliveryForContent("gem.FrostDarts") == Gen1DeliveryKind::Projectile);
    POE_CHECK(Gen1DeliveryForContent("gem.BallLightning") == Gen1DeliveryKind::Projectile);
    POE_CHECK(Gen1DeliveryForContent("gem.Arc") == Gen1DeliveryKind::InstantChain);
    POE_CHECK(Gen1DeliveryForContent("gem.IceNova") == Gen1DeliveryKind::Nova);
    POE_CHECK(Gen1DeliveryForContent("sup.Fork") == Gen1DeliveryKind::None);
    POE_CHECK(Gen1DeliveryForContent("gem.Archmage") == Gen1DeliveryKind::None);
    POE_CHECK(Gen1DeliveryForContent("Fireball") == Gen1DeliveryKind::None);
    POE_CHECK(Gen1DeliveryForContent("") == Gen1DeliveryKind::None);
}

POE_TEST("P4b-2 delivery: cast data copies every damage source with per-source crit, penetration and seals")
{
    // 화염구: 주 피해원 + 투사체 충돌 폭발. 치명타는 피해원별, 반경·사거리는 ×10.
    const auto fb = ComputeGen1("gem.Fireball", 1);
    const auto fbCast = Gen1HandCast(fb.Stats());
    POE_CHECK(fbCast.gen1.active);
    POE_CHECK(fbCast.gen1.sources.size() == fb.Stats().damageSources.size());
    POE_CHECK(fbCast.gen1.sources.size() == 2);
    const auto* fbPrimary = FindGen1Source(fbCast.gen1, DamageSourceRole::Primary);
    const auto* fbImpact = FindGen1Source(fbCast.gen1, DamageSourceRole::OnProjectileImpact);
    POE_CHECK(fbPrimary != nullptr && fbImpact != nullptr);
    POE_CHECK(FindGen1Source(fbCast.gen1, DamageSourceRole::OnTerrainCollision) == nullptr);
    POE_CHECK_NEAR(fbPrimary->effectiveCritChancePct, fb.Stats().EffectiveCritChancePctFor(fb.Stats().damageSources[0]), 1e-9);
    POE_CHECK_NEAR(fbPrimary->effectiveCritChancePct, 7.0, 1e-9);
    POE_CHECK_NEAR(fbCast.effectiveCritChancePct, fbPrimary->effectiveCritChancePct, 1e-9);
    POE_CHECK_NEAR(fbImpact->radiusSkyrim, 170.0, 1e-9);
    POE_CHECK_NEAR(fbPrimary->maxRangeSkyrim, 1200.0, 1e-9);
    const auto fireIdx = static_cast<std::size_t>(DamageType::Fire);
    POE_CHECK_NEAR(fbPrimary->hitDamage.byType[fireIdx].min, 8.0, 1e-9);
    POE_CHECK_NEAR(fbPrimary->hitDamage.byType[fireIdx].max, 12.0, 1e-9);
    // 주 피해원 값은 기존 필드와 같다.
    POE_CHECK_NEAR(fbCast.poeBaseHitDamage.TotalAverage(), fbPrimary->hitDamage.TotalAverage(), 1e-9);

    // 제어된 파괴: 치명타 불가가 모든 피해원과 시전 치명타 확률에 반영된다.
    const auto cd = ComputeGen1("gem.Fireball", 1, { "sup.ControlledDestruction" });
    const auto cdCast = Gen1HandCast(cd.Stats());
    POE_CHECK(cd.Stats().cannotCrit);
    for (const auto& src : cdCast.gen1.sources) {
        POE_CHECK(src.effectiveCritChancePct == 0.0);
    }
    POE_CHECK(cdCast.effectiveCritChancePct == 0.0);

    // Resolute Technique(기본 치명타 0): 계산 엔진의 피해원 기본 치명타도 스킬과 같은 규칙이라 모든 피해원이 0이다.
    const auto rt = ComputeGen1("gem.Fireball", 1, {}, true);
    POE_CHECK(rt.Stats().EffectiveCritChancePct() == 0.0);
    POE_CHECK(rt.Stats().damageSources[1].baseCritChancePct == 0.0);
    POE_CHECK(rt.Stats().EffectiveCritChancePctFor(rt.Stats().damageSources[1]) == 0.0);
    const auto rtCast = Gen1HandCast(rt.Stats());
    for (const auto& src : rtCast.gen1.sources) {
        POE_CHECK(src.effectiveCritChancePct == 0.0);
    }

    // 스킬별 냉기 관통
    const auto pen = ComputeGen1("gem.FrostBolt", 1, { "sup.ColdPenetration" });
    const auto penCast = Gen1HandCast(pen.Stats());
    POE_CHECK_NEAR(penCast.gen1.penetrationPct[static_cast<std::size_t>(DamageType::Cold)], 30.0, 1e-9);
    POE_CHECK_NEAR(penCast.gen1.penetrationPct[fireIdx], 0.0, 1e-9);

    // 주문 메아리: 손 시전은 gen1.echoCascades로 실행하고 세대 0식 반복 수는 0, 발동 주문은 메아리 없음.
    const auto echo = ComputeGen1("gem.IceNova", 1, { "sup.SpellEcho" });
    POE_CHECK(echo.Stats().spellRepeatCount > 0);
    const auto echoCast = Gen1HandCast(echo.Stats());
    POE_CHECK(echoCast.gen1.echoCascades == 1);
    POE_CHECK(echoCast.spellRepeatCount == 0);
    const auto* novaSrc = FindGen1Source(echoCast.gen1, DamageSourceRole::Primary);
    POE_CHECK(novaSrc != nullptr && novaSrc->echoedRadiusSkyrim > novaSrc->radiusSkyrim);
    TriggeredSpellCast triggered;
    triggered.isHandCast = false;
    FillGen1CastData(triggered, echo.Stats(), 1);
    POE_CHECK(triggered.gen1.active && triggered.gen1.echoCascades == 0);

    // 봉인: 최대 2개, 깬 봉인당 1회 반복, 간격 = 시전 시간의 200%, 반복 피해 −50%.
    const auto sealed = ComputeGen1("gem.BallLightning", 1, { "sup.Unleash" });
    const auto sealedCast = Gen1HandCast(sealed.Stats());
    POE_CHECK(sealedCast.gen1.isSealedSkill);
    POE_CHECK(sealedCast.gen1.maxSeals == 2);
    POE_CHECK(sealedCast.gen1.repeatsPerBrokenSeal == 1);
    POE_CHECK_NEAR(sealedCast.gen1.sealGainIntervalSec, sealed.Stats().baseCastTimeSec * 2.0, 1e-9);
    POE_CHECK_NEAR(sealedCast.gen1.repeatUseDamageMult, 0.5, 1e-9);
    const auto* blSrc = FindGen1Source(sealedCast.gen1, DamageSourceRole::Primary);
    POE_CHECK(blSrc != nullptr);
    POE_CHECK_NEAR(blSrc->repeatHitDamage.TotalAverage(), blSrc->hitDamage.TotalAverage() * 0.5, 1e-9);

    // 세대 0 시전은 그대로(세대 1 값 없음)
    TriggeredSpellCast gen0;
    gen0.isHandCast = true;
    gen0.spellRepeatCount = 2;
    FillGen1CastData(gen0, fb.Stats(), 0);
    POE_CHECK(!gen0.gen1.active && gen0.gen1.sources.empty() && gen0.spellRepeatCount == 2);
}

POE_TEST("P4b-2 delivery: the ready Spark hand-cast builder fills generation-one data")
{
    const auto spark = ComputeGen1("gem.Spark", 1);
    Config config;
    config.enforceGemRequirements = false;
    SkillSystem skills;
    const auto cast = skills.TryBuildHandCastSpell(0, *spark.snap, spark.l1.slots, 1e9, 100.0, Gen1Pack(), config, 1e6, 1e6);
    POE_CHECK(cast.has_value());
    POE_CHECK(cast->gen1.active);
    POE_CHECK(cast->gen1.sources.size() == 1);
    POE_CHECK(cast->projectileCount == cast->gen1.sources[0].projectileCount);
    POE_CHECK(cast->gen1.sources[0].durationMs == 2000u);
    POE_CHECK_NEAR(cast->effectiveCritChancePct, cast->gen1.sources[0].effectiveCritChancePct, 1e-12);

    const auto view = Gen1SourceHitCast(*cast, cast->gen1.sources[0]);
    POE_CHECK(view.gen1.sources.empty());
    POE_CHECK_NEAR(view.poeBaseHitDamage.TotalAverage(), cast->gen1.sources[0].hitDamage.TotalAverage(), 1e-12);
    POE_CHECK(view.gemId == cast->gemId && view.exileLevel == cast->exileLevel);
}

POE_TEST("P4b-2 delivery: projectile plans come from source roles and values")
{
    const auto fb = Gen1HandCast(ComputeGen1("gem.Fireball", 1).Stats());
    const auto fbPlan = MakeGen1ProjectilePlan(fb.gen1);
    POE_CHECK(fbPlan.primary >= 0 && fbPlan.impactExplosion >= 0 && fbPlan.terrainExplosion < 0);
    POE_CHECK(!fbPlan.passesThroughEnemies && !fbPlan.pulsesInArea);
    POE_CHECK_NEAR(fbPlan.maxRangeSkyrim, 1200.0, 1e-9);
    // 갱신 사이에 사거리를 14 넘어 부딪힌 것은 1200에서 이미 꺼졌다. 딱 1200에서 부딪힌 것은 맞힌다.
    POE_CHECK_NEAR(Gen1RangeOvershoot(20.0, 34.0), 14.0, 1e-12);
    POE_CHECK(Gen1RangeOvershoot(20.0, 20.0) == 0.0 && Gen1RangeOvershoot(20.0, 5.0) == 0.0);

    const auto bolt = Gen1HandCast(ComputeGen1("gem.FrostBolt", 1).Stats());
    const auto boltPlan = MakeGen1ProjectilePlan(bolt.gen1);
    POE_CHECK(boltPlan.terrainExplosion >= 0 && boltPlan.impactExplosion < 0);
    POE_CHECK(boltPlan.passesThroughEnemies && !boltPlan.pulsesInArea);
    POE_CHECK_NEAR(boltPlan.lifetimeSec, 4.0, 1e-9);
    POE_CHECK_NEAR(bolt.gen1.sources[static_cast<std::size_t>(boltPlan.terrainExplosion)].radiusSkyrim, 240.0, 1e-9);

    const auto darts = Gen1HandCast(ComputeGen1("gem.FrostDarts", 1).Stats());
    const auto dartsPlan = MakeGen1ProjectilePlan(darts.gen1);
    POE_CHECK(dartsPlan.chilledHitChunks >= 0);
    const auto& chunk = darts.gen1.sources[static_cast<std::size_t>(dartsPlan.chilledHitChunks)];
    POE_CHECK(darts.projectileCount == 3);
    POE_CHECK(chunk.projectileCount == 2 && chunk.numberOfProjectilesCannotBeModified);
    POE_CHECK_NEAR(chunk.mortarMinDistanceSkyrim, 50.0, 1e-9);
    POE_CHECK_NEAR(chunk.mortarMaxDistanceSkyrim, 170.0, 1e-9);
    POE_CHECK_NEAR(chunk.radiusSkyrim, 80.0, 1e-9);
    POE_CHECK(darts.gen1.sources[static_cast<std::size_t>(dartsPlan.primary)].ailments.neverFreezeOrChill);

    const auto ball = Gen1HandCast(ComputeGen1("gem.BallLightning", 1).Stats());
    const auto ballPlan = MakeGen1ProjectilePlan(ball.gen1);
    POE_CHECK(ballPlan.pulsesInArea && ballPlan.passesThroughEnemies && ballPlan.impactExplosion < 0);
    POE_CHECK(ball.gen1.sources[0].hitFrequencyMs == 200u);
    POE_CHECK_NEAR(ball.gen1.sources[0].radiusSkyrim, 180.0, 1e-9);
    // 정답표의 구형 번개 주 피해원에는 지속도 사거리도 없다(런타임은 핸들 무효화와 추적 상한으로 끝냄).
    POE_CHECK(ballPlan.lifetimeSec == 0.0 && ballPlan.maxRangeSkyrim == 0.0);

    const auto spark = Gen1HandCast(ComputeGen1("gem.Spark", 1).Stats());
    const auto sparkPlan = MakeGen1ProjectilePlan(spark.gen1);
    POE_CHECK(!sparkPlan.pulsesInArea && !sparkPlan.passesThroughEnemies && sparkPlan.impactExplosion < 0);
    POE_CHECK_NEAR(sparkPlan.lifetimeSec, 2.0, 1e-9);

    Gen1CastData empty;
    POE_CHECK(MakeGen1ProjectilePlan(empty).primary < 0);
}

POE_TEST("P4b-2 delivery: forked and pierced hit multipliers use only hit-time supports")
{
    auto forked = Gen1HandCast(ComputeGen1("gem.Spark", 1, { "sup.Fork", "sup.Pierce1" }).Stats());
    POE_CHECK_NEAR(Gen1HitDamageMultiplier(forked.gen1, false), 1.0, 1e-12);
    POE_CHECK_NEAR(Gen1HitDamageMultiplier(forked.gen1, true), 0.7, 1e-12);
    forked.gen1.piercedEnemies = 1;
    POE_CHECK_NEAR(Gen1HitDamageMultiplier(forked.gen1, false), 0.8, 1e-12);
    POE_CHECK_NEAR(Gen1HitDamageMultiplier(forked.gen1, true), 0.56, 1e-12);

    // 연쇄 보조의 −30%는 기본 피해에 이미 곱해져 있어 적중 시점에는 곱하지 않는다.
    auto chained = Gen1HandCast(ComputeGen1("gem.Spark", 1, { "sup.Chain1" }).Stats());
    chained.gen1.piercedEnemies = 2;
    POE_CHECK_NEAR(Gen1HitDamageMultiplier(chained.gen1, true), 1.0, 1e-12);
}

POE_TEST("1.0 Ice Nova: one critical roll can be an Opening Blow against only some of its targets")
{
    PassiveStatTotals p;
    p.poe2 = p.choiceRules = true;
    p.openingBlowDamageIncPct = 48;
    p.incGlobalDamagePct = 50;
    p.critBonusVsFullyBrokenPct = 40;
    const auto fx = ComputeGen1("gem.IceNova", 1, {}, false, &p);
    const auto cast = Gen1HandCast(fx.Stats());
    const auto& source = cast.gen1.sources.front();
    const auto impact = Gen1SourceHitCast(cast, source);
    auto mods = impact.targetAilmentHitDamage;
    POE_CHECK(!source.isProjectile && mods.HasModifiers() && mods.openingBlowDamageIncPct == 48);
    mods.basis = RollSpellDamagePacket(mods.basis, 0.5, 2.0);
    const auto rolled = RollSpellDamagePacket(impact.poeBaseHitDamage, 0.5, 2.0);
    POE_CHECK(mods.basis.TotalAverage() > 0);
    POE_CHECK_NEAR(rolled.TotalAverage(), mods.basis.TotalAverage() * 1.5, 1e-9);
    const auto critical = TargetCriticalBonus::From(p, 100, 0);
    for (double life : {90.0, 89.0, 92.0}) {
        PassiveObservations obs;
        obs.Set(PassiveCondition::TargetOpeningBlow, IsOpeningBlow(life, 100, MonsterRarity::Rare, false));
        obs.Set(PassiveCondition::TargetFullyBroken, true);
        auto hit = rolled;
        DamagePacket ailments;
        POE_CHECK(ResolveTargetAilmentHit(hit, mods, nullptr, ailments, obs) == (life >= 90));
        POE_CHECK(ApplyTargetCritical(hit, ailments, critical, false, obs.flags, nullptr));
        const double expected = life >= 90 ? 1.98 : 1.5;
        POE_CHECK_NEAR(hit.TotalAverage(), mods.basis.TotalAverage() * expected * 1.2, 1e-9);
        POE_CHECK_NEAR(ailments.TotalAverage(), rolled.TotalAverage() * 1.2, 1e-9);
    }
}

POE_TEST("1.0 Spark: pierce increases the hit per prior enemy and Pierce I applies once")
{
    PassiveStatTotals p;
    p.poe2 = p.choiceRules = true;
    p.projectileHitDamagePerPiercePct = 20;
    const auto fx = ComputeGen1("gem.Spark", 1, { "sup.Pierce1" }, false, &p);
    auto cast = Gen1HandCast(fx.Stats());
    const auto& source = cast.gen1.sources.front();
    POE_CHECK(source.isProjectile && source.targetAilmentHitDamage.basis.TotalAverage() > 0);
    for (unsigned n : { 0u, 1u, 2u }) {
        cast.gen1.piercedEnemies = n;
        const auto impact = Gen1SourceHitCast(cast, source);
        const auto scale = Gen1HitDamageMultiplier(cast.gen1, false);
        POE_CHECK_NEAR(scale, n ? 0.8 : 1.0, 1e-12);
        auto hit = RollSpellDamagePacket(impact.poeBaseHitDamage, 0.5, scale);
        const auto before = hit.TotalAverage();
        auto mods = impact.targetAilmentHitDamage;
        mods.basis = RollSpellDamagePacket(mods.basis, 0.5, scale);
        DamagePacket ailments;
        POE_CHECK(ResolveTargetAilmentHit(hit, mods, nullptr, ailments) == (n > 0));
        POE_CHECK_NEAR(hit.TotalAverage(), before + mods.basis.TotalAverage() * 0.2 * n, 1e-9);
        POE_CHECK_NEAR(ailments.TotalAverage(), before, 1e-9);
    }
    POE_CHECK(source.targetAilmentHitDamage.piercedEnemies == 0);
}

POE_TEST("P4b-2 delivery: pierce budget does not double count support pierce chance")
{
    // 실제 계산값: Spark + Pierce I(100%)은 확정 1번 관통, 한 번 굴림·적중마다 굴림 없음
    const auto pierced = ComputeGen1("gem.Spark", 1, { "sup.Pierce1" });
    const auto piercedCast = Gen1HandCast(pierced.Stats());
    POE_CHECK_NEAR(piercedCast.gen1.supportPierceChancePct, 100.0, 1e-9);
    POE_CHECK(piercedCast.gen1.sources[0].pierceCount == 1);
    POE_CHECK_NEAR(pierced.Stats().projectilePierceChancePct, 100.0, 1e-9);  // 같은 확률이 시전 확률에도 들어 있음
    auto real = MakeGen1PierceBudget(piercedCast.gen1.sources[0], piercedCast.gen1.supportPierceChancePct,
        piercedCast.projectilePierceChancePct);
    POE_CHECK(!real.alwaysPierce && real.guaranteed == 1);
    POE_CHECK(real.oneTimeChancePct == 0.0 && real.perHitChancePct == 0.0);
    const auto zero = [] { return 0.0; };
    POE_CHECK(RollGen1Pierce(real, zero));
    POE_CHECK(!RollGen1Pierce(real, zero));

    // 서리 화살은 모든 적 관통
    const auto bolt = Gen1HandCast(ComputeGen1("gem.FrostBolt", 1).Stats());
    auto boltBudget = MakeGen1PierceBudget(bolt.gen1.sources[0], bolt.gen1.supportPierceChancePct, bolt.projectilePierceChancePct);
    POE_CHECK(boltBudget.alwaysPierce);

    Gen1CastSource primary;
    primary.pierceCount = 1;  // Pierce I: llround(100/100)
    auto budget = MakeGen1PierceBudget(primary, 100.0, 100.0);
    POE_CHECK(budget.guaranteed == 1 && budget.oneTimeChancePct == 0.0 && budget.perHitChancePct == 0.0);
    const auto never = [] { return 0.0; };  // 굴림이 0이면 확률 > 0은 성공
    POE_CHECK(RollGen1Pierce(budget, never));
    POE_CHECK(!RollGen1Pierce(budget, never));  // 무한 관통이 되지 않는다

    // 150%: 확정 1 + 50% 한 번
    primary.pierceCount = 2;  // llround(1.5) = 2
    budget = MakeGen1PierceBudget(primary, 150.0, 150.0);
    POE_CHECK(budget.guaranteed == 1);
    POE_CHECK_NEAR(budget.oneTimeChancePct, 50.0, 1e-12);
    const auto high = [] { return 0.9; };
    POE_CHECK(RollGen1Pierce(budget, high));   // 확정
    POE_CHECK(!RollGen1Pierce(budget, high));  // 50% 실패
    POE_CHECK(budget.oneTimeChancePct == 0.0);

    // 패시브 확률(지원 밖)은 적중마다 굴린다.
    primary.pierceCount = 0;
    budget = MakeGen1PierceBudget(primary, 0.0, 30.0);
    POE_CHECK(budget.guaranteed == 0 && budget.perHitChancePct == 30.0);
    const auto low = [] { return 0.1; };
    POE_CHECK(RollGen1Pierce(budget, low) && RollGen1Pierce(budget, low));
    POE_CHECK(!RollGen1Pierce(budget, high));

    primary.alwaysPierce = true;
    budget = MakeGen1PierceBudget(primary, 0.0, 0.0);
    for (int i = 0; i < 50; ++i) {
        POE_CHECK(RollGen1Pierce(budget, high));
    }
}

POE_TEST("P4b-2 delivery: ice chunk landing uses injected random direction and mortar distance")
{
    const double g = kGen1MortarGravityUnitsPerSec2;
    const auto a = Gen1MortarLandingFor(50.0, 170.0, 0.25, 0.5, g);
    POE_CHECK_NEAR(a.ArcLength(), 126.2572932166, 1e-6);
    POE_CHECK_NEAR(a.distance, 110.0, 1e-9);
    POE_CHECK_NEAR(a.offsetX, 0.0, 1e-9);
    POE_CHECK_NEAR(a.offsetY, 110.0, 1e-9);
    // 45° 포물선: v = √(R·g)이면 사거리 v²/g = R, 비행 시간 √2·v/g
    POE_CHECK_NEAR(a.launchSpeed * a.launchSpeed / g, 110.0, 1e-9);
    POE_CHECK_NEAR(a.flightSec, std::clamp(std::numbers::sqrt2 * std::sqrt(110.0 * g) / g,
        kGen1MortarMinFlightSec, kGen1MortarMaxFlightSec), 1e-9);

    const auto lo = Gen1MortarLandingFor(50.0, 170.0, 0.0, 0.0, g);
    POE_CHECK_NEAR(lo.distance, 50.0, 1e-9);
    POE_CHECK_NEAR(lo.offsetX, 50.0, 1e-9);
    POE_CHECK_NEAR(lo.offsetY, 0.0, 1e-9);
    const auto hi = Gen1MortarLandingFor(170.0, 50.0, 0.5, 1.0, g);  // 뒤집힌 범위도 [50, 170]
    POE_CHECK_NEAR(hi.distance, 170.0, 1e-9);
    POE_CHECK_NEAR(hi.offsetX, -170.0, 1e-6);
    for (double r = 0.0; r <= 1.0; r += 0.125) {
        const auto l = Gen1MortarLandingFor(50.0, 170.0, r, r, g);
        POE_CHECK(l.distance >= 50.0 - 1e-9 && l.distance <= 170.0 + 1e-9);
        POE_CHECK_NEAR(std::hypot(l.offsetX, l.offsetY), l.distance, 1e-9);
        POE_CHECK(l.flightSec >= kGen1MortarMinFlightSec && l.flightSec <= kGen1MortarMaxFlightSec);
    }
    const auto noGravity = Gen1MortarLandingFor(50.0, 170.0, 0.5, 0.5, 0.0);
    POE_CHECK_NEAR(noGravity.flightSec, kGen1MortarMaxFlightSec, 1e-12);
    POE_CHECK_NEAR(noGravity.launchSpeed, 0.0, 1e-12);
}

POE_TEST("P4b-2 delivery: ball lightning pulse timer counts periodic hits")
{
    auto s = AdvanceGen1Pulse(0.0, 150.0, 200);
    POE_CHECK(s.pulses == 0);
    POE_CHECK_NEAR(s.remainderMs, 150.0, 1e-9);
    s = AdvanceGen1Pulse(s.remainderMs, 60.0, 200);
    POE_CHECK(s.pulses == 1);
    POE_CHECK_NEAR(s.remainderMs, 10.0, 1e-9);
    s = AdvanceGen1Pulse(10.0, 590.0, 200);
    POE_CHECK(s.pulses == 3);
    POE_CHECK_NEAR(s.remainderMs, 0.0, 1e-9);
    // 1초 동안 200ms 주기면 5번(상한 안에서 나눠 받을 때)
    double acc = 0.0;
    std::uint32_t total = 0;
    for (int i = 0; i < 40; ++i) {
        const auto step = AdvanceGen1Pulse(acc, 25.0, 200);
        total += step.pulses;
        acc = step.remainderMs;
    }
    POE_CHECK(total == 5);
    // 끊김 뒤 몰아치기는 상한에서 자르고 밀린 몫은 버린다.
    s = AdvanceGen1Pulse(0.0, 5000.0, 200);
    POE_CHECK(s.pulses == kGen1MaxPulsesPerStep);
    POE_CHECK(s.remainderMs == 0.0);
    POE_CHECK(AdvanceGen1Pulse(0.0, 1000.0, 0).pulses == 0);
}

POE_TEST("P4b-2 delivery: seal state gains one seal per interval up to the maximum and breaks all on cast")
{
    Gen1SealState seals;
    seals.Advance(1.5, 2.0, 2);
    POE_CHECK(seals.Seals() == 0);
    POE_CHECK_NEAR(seals.ProgressSec(), 1.5, 1e-12);
    seals.Advance(0.6, 2.0, 2);
    POE_CHECK(seals.Seals() == 1);
    POE_CHECK_NEAR(seals.ProgressSec(), 0.1, 1e-9);
    seals.Advance(5.0, 2.0, 2);
    POE_CHECK(seals.Seals() == 2);
    POE_CHECK(seals.ProgressSec() == 0.0);  // 최대면 진행이 쌓이지 않는다
    seals.Advance(10.0, 2.0, 2);
    POE_CHECK(seals.Seals() == 2);

    const auto broken = seals.BreakAll();
    POE_CHECK(broken == 2);
    POE_CHECK(seals.Seals() == 0 && seals.ProgressSec() == 0.0);
    POE_CHECK(Gen1SealRepeatCount(broken, 1) == 2);
    POE_CHECK(Gen1SealRepeatCount(broken, 3) == 6);
    POE_CHECK(Gen1SealRepeatCount(0, 3) == 0);

    // 간격 0·음수·NaN, 최대 0이면 쌓이지 않는다.
    seals.Advance(100.0, 0.0, 2);
    seals.Advance(100.0, -1.0, 2);
    seals.Advance(100.0, std::nan(""), 2);
    seals.Advance(100.0, 2.0, 0);
    POE_CHECK(seals.Seals() == 0);
    POE_CHECK(seals.BreakAll() == 0);

    // 최대치가 줄면 넘친 봉인을 버린다.
    seals.Advance(10.0, 1.0, 3);
    POE_CHECK(seals.Seals() == 3);
    seals.Advance(0.1, 1.0, 1);
    POE_CHECK(seals.Seals() == 1);
}

POE_TEST("P4b-2 delivery: echo and seal repeats are planned in order with echoed radius and repeat damage")
{
    const auto plan = PlanGen1Repeats(1, 2);
    POE_CHECK(plan.size() == 3);
    POE_CHECK(plan[0].kind == Gen1RepeatKind::Echo && plan[1].kind == Gen1RepeatKind::Seal && plan[2].kind == Gen1RepeatKind::Seal);
    POE_CHECK_NEAR(plan[0].delaySec, kGen1RepeatIntervalSec, 1e-12);
    POE_CHECK_NEAR(plan[2].delaySec, kGen1RepeatIntervalSec * 3.0, 1e-12);
    POE_CHECK(PlanGen1Repeats(0, 0).empty());

    const auto echo = Gen1HandCast(ComputeGen1("gem.IceNova", 1, { "sup.SpellEcho" }).Stats());
    auto echoed = echo.gen1;
    ApplyGen1EchoRadius(echoed);
    POE_CHECK_NEAR(echoed.sources[0].radiusSkyrim, echo.gen1.sources[0].echoedRadiusSkyrim, 1e-12);
    POE_CHECK(echoed.sources[0].radiusSkyrim > echo.gen1.sources[0].radiusSkyrim);

    Gen1CastSource noEcho;
    noEcho.radiusSkyrim = 320.0;
    POE_CHECK_NEAR(Gen1EchoRadius(noEcho), 320.0, 1e-12);

    const auto sealed = Gen1HandCast(ComputeGen1("gem.BallLightning", 1, { "sup.Unleash" }).Stats());
    auto repeat = sealed.gen1;
    ApplyGen1RepeatDamage(repeat);
    POE_CHECK_NEAR(repeat.sources[0].hitDamage.TotalAverage(), sealed.gen1.sources[0].hitDamage.TotalAverage() * 0.5, 1e-9);

    auto dual = sealed.gen1;
    ScaleGen1Cast(dual, 1.5, 1.15);
    POE_CHECK_NEAR(dual.sources[0].hitDamage.TotalAverage(), sealed.gen1.sources[0].hitDamage.TotalAverage() * 1.5, 1e-9);
    POE_CHECK_NEAR(dual.sources[0].repeatHitDamage.TotalAverage(), sealed.gen1.sources[0].repeatHitDamage.TotalAverage() * 1.5, 1e-9);
    POE_CHECK_NEAR(dual.sources[0].radiusSkyrim, sealed.gen1.sources[0].radiusSkyrim * 1.15, 1e-9);
}

POE_TEST("P4b-2 delivery: knockback strength interpolates between the near and far bonuses")
{
    const auto src = KnockbackSource();
    const double base = kGen1KnockbackBaseMagnitude;
    POE_CHECK_NEAR(Gen1KnockbackMagnitude(src, 0.0), base * 1.5, 1e-12);
    POE_CHECK_NEAR(Gen1KnockbackMagnitude(src, 100.0), base * 0.8, 1e-12);
    POE_CHECK_NEAR(Gen1KnockbackMagnitude(src, 200.0), base * 0.1, 1e-12);
    POE_CHECK_NEAR(Gen1KnockbackMagnitude(src, 500.0), base * 0.1, 1e-12);
    POE_CHECK_NEAR(Gen1KnockbackMagnitude(src, -5.0), base * 1.5, 1e-12);
    POE_CHECK_NEAR(Gen1KnockbackMagnitude(src, 100.0, 10.0), 8.0, 1e-12);

    Gen1CastSource none;
    POE_CHECK(Gen1KnockbackMagnitude(none, 0.0) == 0.0);

    // 얼음 노바 계산 결과의 밀치기 값(정답표: +50%, −90%, 한도 20 → 200)
    const auto nova = Gen1HandCast(ComputeGen1("gem.IceNova", 1).Stats());
    const auto& novaSrc = nova.gen1.sources[0];
    POE_CHECK(novaSrc.globalKnockback);
    POE_CHECK_NEAR(novaSrc.knockbackDistanceLimitSkyrim, 200.0, 1e-9);
    POE_CHECK_NEAR(Gen1KnockbackMagnitude(novaSrc, 0.0), base * 1.5, 1e-9);
    POE_CHECK_NEAR(novaSrc.radiusSkyrim, 320.0, 1e-9);
    POE_CHECK_NEAR(novaSrc.ailments.chillEffectMorePct, 100.0, 1e-9);
    POE_CHECK_NEAR(novaSrc.ailments.freezeBuildupMorePct, 100.0, 1e-9);
}

POE_TEST("P4b-2 delivery: skill ailment modifiers reach chill, freeze and shock; neutral defaults change nothing")
{
    const auto& rules = ActiveRuleValues();

    // 냉각 효과 MORE +100%: 하한(30%) 아래 20%가 40%가 되어 걸린다(상한 50% 안).
    {
        AilmentSystem plain;
        AilmentSystem more;
        HitAilmentInput hit;
        hit.targetAilmentThresholdPoe = 100.0;
        const double rawPct = (rules.chill.minPercent + rules.chill.maxPercent) / 2.0 / 2.0;
        POE_CHECK(rawPct < rules.chill.minPercent && rawPct * 2.0 <= rules.chill.maxPercent);
        hit.coldHitPoe = rawPct * hit.targetAilmentThresholdPoe / rules.chill.effectMultiplier;
        hit.targetFreezeImmune = true;
        POE_CHECK(!plain.ApplyHitAilments(1, hit).appliedChill);
        hit.skill.chillEffectMorePct = 100.0;
        POE_CHECK(more.ApplyHitAilments(1, hit).appliedChill);
        POE_CHECK_NEAR(more.ChillSlowRatio(1), rawPct * 2.0 / 100.0, 1e-9);
    }

    // 냉각·동결 불가: 큰 냉기 피해에도 냉각·동결 없음
    {
        AilmentSystem plain;
        AilmentSystem never;
        HitAilmentInput hit;
        hit.targetAilmentThresholdPoe = 100.0;
        hit.targetPoiseThresholdPoe = 100.0;
        hit.coldHitPoe = 100000.0;
        const auto a = plain.ApplyHitAilments(1, hit);
        POE_CHECK(a.appliedChill && a.appliedFreeze);
        hit.skill.neverFreezeOrChill = true;
        const auto b = never.ApplyHitAilments(1, hit);
        POE_CHECK(!b.appliedChill && !b.appliedFreeze);
        POE_CHECK(!never.IsChilledOrFrozen(1));
    }

    // 동결 누적 MORE +100%: 동결에 필요한 최소 냉기 피해가 절반
    {
        const auto minColdToFreeze = [](double morePct) {
            for (double cold = 1.0; cold < 1000.0; cold += 1.0) {
                AilmentSystem system;
                HitAilmentInput hit;
                hit.targetAilmentThresholdPoe = 1e9;  // 냉각 없음
                hit.targetPoiseThresholdPoe = 100.0;
                hit.coldHitPoe = cold;
                hit.skill.freezeBuildupMorePct = morePct;
                if (system.ApplyHitAilments(1, hit).appliedFreeze) {
                    return cold;
                }
            }
            return 0.0;
        };
        const double plain = minColdToFreeze(0.0);
        const double doubled = minColdToFreeze(100.0);
        POE_CHECK(plain > 2.0 && doubled > 0.0);
        POE_CHECK(std::abs(doubled * 2.0 - plain) <= 2.0);
    }

    // 감전 확률 MORE +375%: 10% 확률이 47.5%가 되어 0.15 굴림이 통과
    {
        AilmentSystem plain;
        AilmentSystem more;
        HitAilmentInput hit;
        hit.targetAilmentThresholdPoe = 100.0;
        hit.lightningHitPoe = 10.0 * hit.targetAilmentThresholdPoe / rules.shock.chanceMultiplier;
        hit.shockRoll01 = 0.15;
        POE_CHECK_NEAR(ThresholdAilmentChance(hit.lightningHitPoe, 100.0, rules.shock.chanceMultiplier), 10.0, 1e-9);
        POE_CHECK(!plain.ApplyHitAilments(1, hit).appliedShock);
        hit.skill.shockChanceMorePct = 375.0;
        POE_CHECK(more.ApplyHitAilments(1, hit).appliedShock);
    }

    // 감전 효과 +50%
    {
        AilmentSystem plain;
        AilmentSystem more;
        HitAilmentInput hit;
        hit.targetAilmentThresholdPoe = 100.0;
        hit.lightningHitPoe = 100.0;
        hit.shockRoll01 = 0.0;
        POE_CHECK(plain.ApplyHitAilments(1, hit).appliedShock);
        hit.skill.shockEffectIncPct = 50.0;
        POE_CHECK(more.ApplyHitAilments(1, hit).appliedShock);
        POE_CHECK_NEAR(more.ShockDamageMultiplier(1) - 1.0, (plain.ShockDamageMultiplier(1) - 1.0) * 1.5, 1e-9);
    }

    POE_CHECK(SkillAilmentModifiers{}.IsNeutral());
}

POE_TEST("1.0 infusions: spending one swaps or adds damage sources and leaves the unspent cast alone")
{
    using Role = DamageSourceRole;
    const auto arcFx = ComputeGen1("gem.Arc", 1);
    const auto arc = Gen1HandCast(arcFx.Stats());
    POE_CHECK(arc.gen1.infusion && !arc.gen1.infused && !arc.gen1.infusion->ConsumedByExplosion());
    auto spentArc = arc;
    ApplyInfusion(spentArc);
    POE_CHECK(!spentArc.gen1.infusion && spentArc.gen1.infused);
    POE_CHECK_NEAR(spentArc.poeBaseHitDamage.TotalAverage(), arc.poeBaseHitDamage.TotalAverage() * 3.0, 1e-9);
    POE_CHECK_NEAR(spentArc.gen1.sources[0].hitDamage.TotalAverage(), arc.gen1.sources[0].hitDamage.TotalAverage() * 3.0, 1e-9);
    POE_CHECK(spentArc.chainCount == arc.chainCount + 6);
    // 이미 쓴 시전에 다시 불러도 두 번 붙지 않는다.
    const auto chains = spentArc.chainCount;
    ApplyInfusion(spentArc);
    POE_CHECK(spentArc.chainCount == chains);

    const auto sparkFx = ComputeGen1("gem.Spark", 1);
    auto spark = Gen1HandCast(sparkFx.Stats());
    const auto plainCount = spark.projectileCount;
    ApplyInfusion(spark);
    POE_CHECK(spark.gen1.sources.size() == 1 && spark.gen1.sources[0].role == Role::Primary);
    POE_CHECK(spark.gen1.sources[0].projectilesNova && spark.projectileCount == 12 && plainCount < 12);

    const auto novaFx = ComputeGen1("gem.IceNova", 1);
    auto nova = Gen1HandCast(novaFx.Stats());
    const auto plainRadius = nova.gen1.sources[0].radiusSkyrim;
    ApplyInfusion(nova);
    POE_CHECK(nova.gen1.sources.size() == 1 && nova.gen1.sources[0].leavesChilledGround);
    POE_CHECK_NEAR(nova.gen1.sources[0].radiusSkyrim, plainRadius * 1.5, 1e-6);

    const auto dartsFx = ComputeGen1("gem.FrostDarts", 1);
    auto darts = Gen1HandCast(dartsFx.Stats());
    POE_CHECK(MakeGen1ProjectilePlan(darts.gen1).lodgedExplosion < 0);
    ApplyInfusion(darts);
    const auto dartPlan = MakeGen1ProjectilePlan(darts.gen1);
    POE_CHECK(dartPlan.lodgedExplosion >= 0 && dartPlan.chilledHitChunks >= 0 && darts.gen1.infused->lodgedExplosionChunks == 3);

    const auto ballFx = ComputeGen1("gem.BallLightning", 1);
    auto ball = Gen1HandCast(ballFx.Stats());
    POE_CHECK(MakeGen1ProjectilePlan(ball.gen1).dissipationExplosion < 0);
    ApplyInfusion(ball);
    const auto ballPlan = MakeGen1ProjectilePlan(ball.gen1);
    POE_CHECK(ballPlan.dissipationExplosion >= 0 && ballPlan.pathGround >= 0);
    POE_CHECK(!MakeInfusedFirebolts(ball));
}

POE_TEST("1.0 infusions: a Fireball explosion sends out a fresh ring of firebolts and repeats keep their own damage")
{
    const auto fx = ComputeGen1("gem.Fireball", 1, { "sup.SpellEcho" });
    auto cast = Gen1HandCast(fx.Stats());
    POE_CHECK(cast.gen1.infusion && cast.gen1.infusion->ConsumedByExplosion());
    cast.gen1.piercedEnemies = 2;
    cast.gen1.chained = true;
    const auto bolts = MakeInfusedFirebolts(cast);
    POE_CHECK(bolts.has_value());
    POE_CHECK(bolts->gen1.sources.size() == 1 && bolts->projectileCount == 12);
    POE_CHECK(bolts->gen1.sources[0].projectilesNova && bolts->gen1.sources[0].role == DamageSourceRole::Primary);
    POE_CHECK_NEAR(bolts->poeBaseHitDamage.TotalAverage(), cast.gen1.infusion->sources[0].hitDamage.TotalAverage(), 1e-9);
    // 화살은 다시 폭발하거나 주입을 쓰거나 메아리치지 않는다.
    const auto plan = MakeGen1ProjectilePlan(bolts->gen1);
    POE_CHECK(plan.impactExplosion < 0 && !bolts->gen1.infusion && bolts->gen1.echoCascades == 0);
    POE_CHECK(bolts->gen1.piercedEnemies == 0 && !bolts->gen1.chained);

    // 원형 발사는 겹치는 방향 없이 한 바퀴를 고르게 나눈다.
    for (std::uint32_t i = 0; i < 12; ++i) {
        const double turn = std::remainder(Gen1NovaYaw(i + 1, 13) - Gen1NovaYaw(i, 13), 2.0 * 3.14159265358979323846);
        POE_CHECK_NEAR(std::abs(turn), 2.0 * 3.14159265358979323846 / 13.0, 1e-9);
    }
    POE_CHECK_NEAR(Gen1NovaYaw(0, 12), 0.0, 1e-12);
    // 초당 -25%는 갱신 간격을 어떻게 나눠도 1초 뒤 0.75배다.
    double factor = 1.0;
    for (int i = 0; i < 60; ++i) factor *= Gen1SpeedStepFactor(-25.0, 1.0 / 60.0);
    POE_CHECK_NEAR(factor, 0.75, 1e-9);
    POE_CHECK_NEAR(Gen1SpeedStepFactor(-25.0, 1.0), 0.75, 1e-12);
    POE_CHECK(Gen1SpeedStepFactor(0.0, 1.0) == 1.0);
}

POE_TEST("1.0 ignited ground ignites only at 50% flammability and chilled ground slows without a hit")
{
    const auto& rules = ActiveRuleValues();
    AilmentSystem system;
    HitAilmentInput ground;
    ground.targetAilmentThresholdPoe = 100.0;
    ground.fireHitPoe = 20.0 * ground.targetAilmentThresholdPoe / rules.ignite.chanceMultiplier;  // 한 번에 인화성 20%
    ground.igniteRoll01 = 0.0;  // 굴림이면 바로 붙을 값이지만 지대는 굴리지 않는다.
    ground.skill.ignitedGround = true;
    POE_CHECK(!system.ApplyHitAilments(1, ground).appliedIgnite);
    POE_CHECK(!system.ApplyHitAilments(1, ground).appliedIgnite);
    const auto third = system.ApplyHitAilments(1, ground);
    POE_CHECK(third.appliedIgnite && third.igniteTotalPoe > 0.0);

    // The rest of the damage it deals as though is not a hit: it neither feeds other ailments nor triggers on-hit effects.
    PassiveStatTotals onHit;
    onHit.blindChancePct = onHit.spellHinderChancePct = 100.0;
    auto mixed = ground;
    mixed.physHitPoe = mixed.coldHitPoe = mixed.lightningHitPoe = mixed.chaosHitPoe = 100000.0;
    mixed.chaosContributesToFreeze = mixed.chaosContributesToShock = true;
    mixed.bleedChancePct = mixed.poisonChancePct = 100.0;
    mixed.shockRoll01 = mixed.bleedRoll01 = mixed.poisonRoll01 = 0.0;
    mixed.debuffPassives = &onHit;
    for (int i = 0; i < 3; ++i) {
        const auto applied = system.ApplyHitAilments(3, mixed);
        POE_CHECK(applied.appliedIgnite == (i == 2));
        if (applied.appliedIgnite) POE_CHECK_NEAR(applied.igniteTotalPoe, third.igniteTotalPoe, 1e-9);
        POE_CHECK(!applied.appliedChill && !applied.appliedFreeze && !applied.appliedShock && !applied.appliedBleed &&
            !applied.appliedPoison && !applied.appliedMovementSlow);
    }
    POE_CHECK(system.GetState(3)->debuffs.blind.seconds == 0.0 && system.GetState(3)->debuffs.hinderSeconds == 0.0);
    // The strongest ground is the one that ignites hardest, not the one with the most damage of other types.
    POE_CHECK(IgnitionDamage(100.0, 0.0, false) > IgnitionDamage(10.0, 100.0, false));
    POE_CHECK(IgnitionDamage(100.0, 0.0, true) < IgnitionDamage(10.0, 100.0, true));

    HitAilmentInput cold;
    cold.targetAilmentThresholdPoe = 100.0;
    cold.skill.chilledGroundSeconds = 1.0;
    const auto chill = system.ApplyHitAilments(2, cold);
    POE_CHECK(chill.appliedChill && !chill.appliedFreeze && !chill.appliedIgnite);
    POE_CHECK_NEAR(system.ChillSlowRatio(2), rules.chill.minPercent / 100.0, 1e-9);
    (void)system.TickActor(2, 1.1, false);
    POE_CHECK(system.ChillSlowRatio(2) == 0.0);
}

POE_TEST("1.0 Snap: a hit that never ailments leaves none, and consuming picks one ailment at a time")
{
    AilmentSystem system;
    HitAilmentInput hit;
    hit.targetAilmentThresholdPoe = 100.0;
    hit.fireHitPoe = hit.coldHitPoe = hit.lightningHitPoe = 100000.0;
    hit.igniteRoll01 = hit.shockRoll01 = 0.0;
    auto never = hit;
    never.skill.neverFreeze = never.skill.neverShock = never.skill.neverIgnite = true;
    const auto none = system.ApplyHitAilmentsAt(1, never, 0.0, false);
    POE_CHECK(!none.appliedFreeze && !none.appliedShock && !none.appliedIgnite && none.appliedChill);
    POE_CHECK(system.FlammabilityChancePercent(1) == 0.0 && !system.ConsumableAilment(1, 0.0));
    const auto all = system.ApplyHitAilmentsAt(2, hit, 0.0, false);
    POE_CHECK(all.appliedFreeze && all.appliedShock && all.appliedIgnite);
    // A rare or boss keeps its Freeze, so the same one can be consumed again.
    POE_CHECK(system.ConsumeAilment(2, AilmentKind::Freeze, 0.1, false, true) && system.IsFrozen(2));
    for (const auto kind : { AilmentKind::Freeze, AilmentKind::Shock, AilmentKind::Ignite }) {
        POE_CHECK(system.ConsumableAilment(2, 0.1) == kind);
        POE_CHECK(system.ConsumeAilment(2, kind, 0.1, false, false));
        POE_CHECK(!system.HasElementalAilment(2, kind, 0.1) && !system.ConsumeAilment(2, kind, 0.1, false, false));
    }
    POE_CHECK(!system.ConsumableAilment(2, 0.1));
    // An ailment that ran out before the blast is not there to consume.
    POE_CHECK(system.ApplyHitAilmentsAt(3, hit, 0.0, false).appliedShock);
    POE_CHECK(!system.ConsumeAilment(3, AilmentKind::Shock, 1000.0, false, false));
    // States advance every 0.25 s. A Freeze that ended since then is not a target, and the Shock behind it is.
    system.ForceFreezeForTest(4, 0.0, 0.05);
    system.ProliferateIgniteAndShock(4, 0.0, 0.0, 0.2, 5.0, false, 0.0);
    POE_CHECK(system.ConsumableAilment(4, 0.02) == AilmentKind::Freeze);
    POE_CHECK(!system.HasElementalAilment(4, AilmentKind::Freeze, 0.1));
    POE_CHECK(system.ConsumableAilment(4, 0.1) == AilmentKind::Shock);
    POE_CHECK(system.ConsumeAilment(4, AilmentKind::Shock, 0.1, false, false) && !system.ConsumableAilment(4, 0.1));
}

POE_TEST("P4b-2 delivery: seal gain interval uses the base cast time, not cast speed (PoB CalcOffence.lua:1142)")
{
    const auto plain = ComputeGen1("gem.BallLightning", 1, { "sup.Unleash" });
    const auto fast = ComputeGen1("gem.BallLightning", 1, { "sup.Unleash", "sup.RapidCasting1" });
    POE_CHECK(fast.Stats().isSealedSkill);
    POE_CHECK(fast.Stats().castTimeSec < fast.Stats().baseCastTimeSec - 1e-6);  // 빠른 시전은 시전 시간을 줄인다
    POE_CHECK_NEAR(fast.Stats().sealGainIntervalSec, fast.Stats().baseCastTimeSec * 2.0, 1e-9);
    POE_CHECK_NEAR(fast.Stats().sealGainIntervalSec, plain.Stats().sealGainIntervalSec, 1e-9);
    POE_CHECK_NEAR(fast.Stats().timeToMaxSealsSec, fast.Stats().sealGainIntervalSec * 2.0, 1e-9);
}

POE_TEST("P4b-2 delivery: source crit follows the engine per-source rule (added base crit, no double counting)")
{
    // 패시브 추가 기본 치명타 +2%: 화염구 두 피해원 모두 7 + 2 = 9(한 번만 더함)
    PassiveStatTotals passives;
    passives.baseGlobalCritPct = 2.0;
    const auto fb = ComputeGen1("gem.Fireball", 1, {}, false, &passives);
    const auto& stats = fb.Stats();
    POE_CHECK_NEAR(stats.baseCritChancePct, 9.0, 1e-9);
    POE_CHECK_NEAR(stats.damageSources[0].baseCritChancePct, 9.0, 1e-9);
    POE_CHECK_NEAR(stats.damageSources[1].baseCritChancePct, 9.0, 1e-9);
    const auto cast = Gen1HandCast(stats);
    for (const auto& src : cast.gen1.sources) {
        POE_CHECK_NEAR(src.effectiveCritChancePct, stats.EffectiveCritChancePct(), 1e-9);
    }
    POE_CHECK_NEAR(cast.effectiveCritChancePct, stats.EffectiveCritChancePct(), 1e-9);

    // 주 피해원 치명타 0, 부 피해원 > 0: 스킬 치명타가 0이어도 부 피해원은 제 치명타를 쓴다(예전 조기 반환 없음).
    ComputedSkillStats synthetic;
    synthetic.critChanceIncPct = 50.0;
    synthetic.critChanceMoreMult = 1.2;
    synthetic.baseCritChancePct = 0.0;
    SkillDamageSource primary;
    primary.statSetIndex = 1;
    primary.role = DamageSourceRole::Primary;
    primary.baseCritChancePct = 0.0;
    SkillDamageSource impact;
    impact.statSetIndex = 2;
    impact.role = DamageSourceRole::OnProjectileImpact;
    impact.baseCritChancePct = 5.0;
    synthetic.damageSources = { primary, impact };
    POE_CHECK(synthetic.EffectiveCritChancePct() == 0.0);
    const auto data = BuildGen1CastData(synthetic);
    POE_CHECK(data.active && data.sources.size() == 2);
    POE_CHECK(data.sources[0].effectiveCritChancePct == 0.0);
    POE_CHECK_NEAR(data.sources[1].effectiveCritChancePct, 5.0 * 1.5 * 1.2, 1e-9);
    synthetic.cannotCrit = true;
    POE_CHECK(BuildGen1CastData(synthetic).sources[1].effectiveCritChancePct == 0.0);
}

POE_TEST("P4b-2 delivery: source duration includes increased skill effect duration (PoB calcSkillDuration)")
{
    PassiveStatTotals passives;
    passives.skillDurationIncPct = 50.0;
    const auto bolt = ComputeGen1("gem.FrostBolt", 1, {}, false, &passives);
    POE_CHECK(bolt.Stats().damageSources[0].durationMs == 6000u);
    POE_CHECK_NEAR(MakeGen1ProjectilePlan(Gen1HandCast(bolt.Stats()).gen1).lifetimeSec, 6.0, 1e-9);

    const auto plain = ComputeGen1("gem.FrostBolt", 1);
    POE_CHECK(plain.Stats().damageSources[0].durationMs == 4000u);

    passives.skillDurationIncPct = -150.0;  // 하한 0
    const auto none = ComputeGen1("gem.FrostBolt", 1, {}, false, &passives);
    POE_CHECK(none.Stats().damageSources[0].durationMs == 0u);

    // duration 플래그가 붙은 statSet(서리 화살·Spark 투사체)은 데이터 지속이 투사체 수명이 되고 지속 증가가 붙는다.
    for (const auto* gemId : { "gem.FrostBolt", "gem.Spark" }) {
        const auto* def = Gen1Pack().FindGem(gemId, 1);
        POE_CHECK(def != nullptr && !def->statSets.empty() && def->statSets[0].baseFlags.contains("duration"));
    }
    const auto spark = ComputeGen1("gem.Spark", 1);
    POE_CHECK(spark.Stats().damageSources[0].durationMs == 2000u);
    POE_CHECK_NEAR(MakeGen1ProjectilePlan(Gen1HandCast(spark.Stats()).gen1).lifetimeSec, 2.0, 1e-9);
    passives.skillDurationIncPct = 50.0;
    const auto longSpark = ComputeGen1("gem.Spark", 1, {}, false, &passives);
    POE_CHECK(longSpark.Stats().damageSources[0].durationMs == 3000u);
    POE_CHECK_NEAR(MakeGen1ProjectilePlan(Gen1HandCast(longSpark.Stats()).gen1).lifetimeSec, 3.0, 1e-9);
}

POE_TEST("P4b-2 delivery: statSet spell and projectile flags let spell and projectile damage increases reach each damage source")
{
    // statSet마다 spell 플래그가 있으면 그 피해원은 주문으로 계산되어 주문 피해 증가가 붙고,
    // projectile 플래그(또는 base_is_projectile)가 있으면 투사체 피해 증가도 붙는다(없는 얼음 노바는 그대로: 반대 대조).
    struct Case
    {
        const char* gemId;
        std::uint32_t statSet;
    };
    constexpr std::array cases{
        Case{ "gem.Fireball", 1 }, Case{ "gem.Fireball", 2 }, Case{ "gem.FrostBolt", 1 }, Case{ "gem.FrostBolt", 2 },
        Case{ "gem.FrostDarts", 1 }, Case{ "gem.FrostDarts", 3 }, Case{ "gem.BallLightning", 1 }, Case{ "gem.Arc", 1 },
        Case{ "gem.IceNova", 1 }, Case{ "gem.Spark", 1 },
    };
    PassiveStatTotals spellInc;
    spellInc.incSpellDamagePct = 50.0;
    PassiveStatTotals projectileInc;
    projectileInc.projectileDamageIncPct = 50.0;
    std::size_t projectileSources = 0;
    std::size_t nonProjectileSources = 0;
    for (const auto& c : cases) {
        const auto* def = Gen1Pack().FindGem(c.gemId, 1);
        POE_CHECK(def != nullptr);
        if (!def) {
            continue;
        }
        const auto ssIt = std::ranges::find(def->statSets, c.statSet, &SkillStatSetDefinition::index);
        POE_CHECK(ssIt != def->statSets.end());
        if (ssIt == def->statSets.end()) {
            continue;
        }
        POE_CHECK(ssIt->baseFlags.contains("spell"));
        const bool projectileFlag = ssIt->baseFlags.contains("projectile") || ssIt->GetEffectiveStat(1, "base_is_projectile") > 0.0;

        const auto plain = ComputeGen1(c.gemId, 1);
        const auto spell = ComputeGen1(c.gemId, 1, {}, false, &spellInc);
        const auto projectile = ComputeGen1(c.gemId, 1, {}, false, &projectileInc);
        // 지팡이의 증폭은 다른 증가와 더하지 않고 곱한다.
        auto staff = spellInc;
        staff.spellDamageMorePct = 99.0;
        const auto amplified = ComputeGen1(c.gemId, 1, {}, false, &staff);
        const auto* p = plain.Stats().FindDamageSource(c.statSet);
        const auto* sp = spell.Stats().FindDamageSource(c.statSet);
        const auto* pr = projectile.Stats().FindDamageSource(c.statSet);
        POE_CHECK(p != nullptr && sp != nullptr && pr != nullptr);
        if (!p || !sp || !pr) {
            continue;
        }
        POE_CHECK(p->hitDamage.TotalAverage() > 0.0);
        POE_CHECK_NEAR(sp->hitDamage.TotalAverage(), p->hitDamage.TotalAverage() * 1.5, 1e-9);
        const auto* am = amplified.Stats().FindDamageSource(c.statSet);
        POE_CHECK(am != nullptr);
        POE_CHECK_NEAR(am->hitDamage.TotalAverage(), sp->hitDamage.TotalAverage() * 1.99, 1e-9);
        POE_CHECK(p->isProjectile == projectileFlag);
        POE_CHECK_NEAR(pr->hitDamage.TotalAverage(), p->hitDamage.TotalAverage() * (projectileFlag ? 1.5 : 1.0), 1e-9);
        ++(projectileFlag ? projectileSources : nonProjectileSources);
    }
    POE_CHECK(projectileSources == 9 && nonProjectileSources == 1);
}
