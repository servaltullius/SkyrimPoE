#include "test_harness.h"

#include "core/ContentFeatures.h"
#include "core/DataPack.h"
#include "core/Gen1MapDrops.h"
#include "core/MapTravel.h"
#include "core/MapSystem.h"

#include <array>
#include <filesystem>

using namespace SkyrimPoE::Core;

namespace
{
    struct Gen1MapTest
    {
        std::uint32_t previous = ActiveContentGeneration();
        Gen1MapTest() { SetActiveContentGeneration(1); }
        ~Gen1MapTest() { SetActiveContentGeneration(previous); }
    };

    ActiveMapState OpenNormal(std::size_t affixCount = 0)
    {
        return MapSystem::CreateNormalMapRun(1, kMinMapTier, std::vector<RolledAffix>(affixCount), 0, 0, {}, {});
    }
}

POE_TEST("P6b 3.1: area level, T1 denominator, T16 ratios and arena level 75")
{
    const Gen1MapTest generation;
    DataPack pack;
    std::string error;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "core.json", &error));
    struct Expected { std::uint8_t tier; std::uint32_t level; double life; double damage; };
    constexpr std::array rows{
        Expected{ 1, 65, 1.00, 1.00 }, Expected{ 4, 68, 1.26, 1.10 }, Expected{ 6, 70, 1.70, 1.17 },
        Expected{ 8, 72, 1.97, 1.24 }, Expected{ 11, 75, 2.84, 1.36 }, Expected{ 16, 80, 4.74, 1.57 }
    };
    for (const auto& row : rows) {
        POE_CHECK(MapSystem::MonsterLevelForTier(row.tier) == row.level);
        const auto run = MapSystem::CreateNormalMapRun(1, row.tier, {}, 0, 0, {}, {});
        POE_CHECK(MapSystem::RewardMonsterLevel(run) == row.level);
        const auto m = MapSystem::GetMapMonsterMultipliers(row.level, pack);
        POE_CHECK_NEAR(m.lifeMultiplier, row.life, 0.005);
        POE_CHECK_NEAR(m.damageMultiplier, row.damage, 0.005);
    }
    const auto t16 = MapSystem::GetMapMonsterMultipliers(80, pack);
    POE_CHECK_NEAR(t16.lifeMultiplier, 31065.0 / 6555.0, 1e-6);
    POE_CHECK_NEAR(t16.damageMultiplier, 333.78 / 212.36, 1e-6);
    POE_CHECK(MapSystem::AilmentThreshold(65) == 9649);
    POE_CHECK(MapSystem::PoiseThreshold(65) == 26703);
    constexpr std::uint32_t exileLevel = 48;
    POE_CHECK_NEAR(MapSystem::EstimateVanillaHitPoe(100.0, exileLevel, pack), pack.MonsterLife(exileLevel), 1e-9);

    auto arena = MapSystem::CreateArena4Run(1, 0, 0, {}, {});
    arena.tier = 1;
    arena.bossRefFormId = 123;
    MapActorRegistry actors;
    actors.Rebuild(arena, pack);
    POE_CHECK(MapSystem::RewardMonsterLevel(arena) == 75);
    const auto boss = actors.Find(arena.bossRefFormId);
    POE_CHECK(boss.has_value());
    POE_CHECK_NEAR(boss->lifeMultiplier, 2.84, 0.005);
    POE_CHECK_NEAR(boss->damageMultiplier, 1.36, 0.005);
    POE_CHECK(MapSystem::AtlasBonusIiqPct(0xffff) == 0.0 && MapSystem::AtlasBonusIirPct(0xffff) == 0.0);
    POE_CHECK(MapSystem::CountAtlasTierPoints(0xffff) == 16 && MapSystem::CountMilestonePassivePoints(0xf) == 8);
}

POE_TEST("P6b 3.2.1-3: free reentry, exact death transaction, final failure and retry")
{
    const Gen1MapTest generation;
    constexpr std::array expected{ 5, 5, 4, 3, 2, 1, 0, 0, 0 };
    for (std::size_t i = 0; i < expected.size(); ++i) {
        POE_CHECK(OpenNormal(i).revivesRemaining == expected[i]);
    }
    auto run = OpenNormal(5);
    run.bossRefFormId = 123;
    POE_CHECK(MapSystem::TryConsumePortalForReenter(run));
    POE_CHECK(run.revivesRemaining == 1);
    POE_CHECK(!MapSystem::AcceptGen1Death(run, false, false));
    POE_CHECK(run.revivesRemaining == 1 && !run.deathReturnInProgress);
    POE_CHECK(MapSystem::AcceptGen1Death(run, true, false));
    POE_CHECK(!MapSystem::AcceptGen1Death(run, true, false));
    POE_CHECK(run.revivesRemaining == 0 && run.deathReturnInProgress && !run.failed);
    POE_CHECK(!MapSystem::ShouldRefuseExitZoneReturn(run, false));
    MapSystem::ConfirmGen1Departure(run, false);
    POE_CHECK(run.bossRecoveryPending && !MapSystem::ShouldEndOnReturn(run));
    POE_CHECK(!run.deathReturnInProgress && MapSystem::TryConsumePortalForReenter(run));
    POE_CHECK(MapSystem::AcceptGen1Death(run, true, false));
    POE_CHECK(run.revivesRemaining == 0 && run.failed && run.active);
    // 도착에 실패하면 무적만 풀고 실패와 이미 지불한 부활은 유지한다.
    run.deathReturnInProgress = false;
    POE_CHECK(!MapSystem::TryConsumePortalForReenter(run));
    POE_CHECK(MapSystem::ShouldEndOnReturn(run));
    POE_CHECK(!MapSystem::ShouldRefuseExitZoneReturn(run, false));
    MapSystem::ConfirmGen1Departure(run, false);
    POE_CHECK(run.failed && !run.bossRecoveryPending);

    auto abandoned = OpenNormal();
    MapSystem::ConfirmGen1Departure(abandoned, true);
    POE_CHECK(MapSystem::ShouldEndOnReturn(abandoned) && !MapSystem::TryConsumePortalForReenter(abandoned));
    auto inactive = OpenNormal();
    inactive.active = false;
    POE_CHECK(!MapSystem::TryConsumePortalForReenter(inactive) && !MapSystem::AcceptGen1Death(inactive, true, false));
}

POE_TEST("P6b 3.2.4: departure arms recovery, live reacquired boss only; death order and timeout")
{
    const Gen1MapTest generation;
    auto run = OpenNormal();
    MapSystem::ConfirmGen1Departure(run, false);
    POE_CHECK(!run.bossRecoveryPending);
    run.bossRefFormId = 123;
    POE_CHECK(!MapSystem::CanRecoverGen1Boss(run, true, true, false, false));
    MapSystem::ConfirmGen1Departure(run, false);
    POE_CHECK(run.revivesRemaining == 5 && run.bossRecoveryPending);
    POE_CHECK(!MapSystem::CanRecoverGen1Boss(run, false, true, false, false));
    POE_CHECK(!MapSystem::CanRecoverGen1Boss(run, true, false, false, false));
    POE_CHECK(!MapSystem::CanRecoverGen1Boss(run, true, true, true, false));
    POE_CHECK(!MapSystem::CanRecoverGen1Boss(run, true, true, false, true));
    POE_CHECK(MapSystem::CanRecoverGen1Boss(run, true, true, false, false));
    for (const bool arena : { false, true }) {
        for (const bool bossFirst : { false, true }) {
            auto dying = arena ? MapSystem::CreateArena4Run(2, 0, 0, {}, {}) : OpenNormal(6);
            POE_CHECK(MapSystem::AcceptGen1Death(dying, true, bossFirst));
            POE_CHECK(dying.failed != bossFirst);
            const auto monster = MapSystem::JudgeBossKill(false, false, dying.failed, false);
            POE_CHECK(MapSystem::IsMapKillRewardEligible(true, monster.rewardBlocked, monster.runFailed) == bossFirst);
            const auto judgement = MapSystem::JudgeBossKill(bossFirst, false, dying.failed, true);
            POE_CHECK(MapSystem::IsMapKillRewardEligible(true, judgement.rewardBlocked, judgement.runFailed) == bossFirst);
            POE_CHECK(!MapSystem::IsMapKillRewardEligible(false, judgement.rewardBlocked, judgement.runFailed));
            // 보상 처리기의 실제 처치 확정 뒤 귀환한다.
            dying.bossKilled = bossFirst;
            MapSystem::ConfirmGen1Departure(dying, false);
            POE_CHECK(MapSystem::ShouldEndOnReturn(dying) && !dying.bossRecoveryPending);
        }
    }
    for (const bool processed : { false, true }) {
        auto cleared = OpenNormal();
        cleared.bossKilled = processed;
        POE_CHECK(MapSystem::AcceptGen1Death(cleared, true, !processed));
        POE_CHECK(cleared.revivesRemaining == 5 && !cleared.failed);
        // 10초를 넘겨도 처치나 포기를 합성하지 않는다.
        POE_CHECK(!MapSystem::ShouldDeferReturnForBossDeath(processed, !processed, false, !processed, 10.0));
        MapSystem::ConfirmGen1Departure(cleared, false);
        POE_CHECK(MapSystem::ShouldEndOnReturn(cleared) == processed);
        POE_CHECK(!cleared.endRequested && !cleared.failed && cleared.bossKilled == processed);
    }
    POE_CHECK(MapSystem::ShouldDeferReturnForBossDeath(false, true, false, true, 9.99));
    POE_CHECK(!MapSystem::ShouldDeferReturnForBossDeath(false, true, false, true, 10.0));
}

POE_TEST("P6b 3.2.5: arena cannot reenter; portal, abandon and forced departures fail until boss dies")
{
    const Gen1MapTest generation;
    for (const bool abandon : { false, true }) {
        auto arena = MapSystem::CreateArena4Run(1, 0, 0, {}, {});
        POE_CHECK(arena.revivesRemaining == 0 && !MapSystem::TryConsumePortalForReenter(arena));
        POE_CHECK(MapSystem::ShouldRefuseExitZoneReturn(arena, false));
        POE_CHECK(!MapSystem::ShouldRefuseExitZoneReturn(arena, true));
        MapSystem::ConfirmGen1Departure(arena, abandon);
        POE_CHECK(arena.failed && MapSystem::ShouldEndOnReturn(arena) && !arena.bossRecoveryPending);
    }
    auto cleared = MapSystem::CreateArena4Run(1, 0, 0, {}, {});
    cleared.bossKilled = true;
    POE_CHECK(!MapSystem::ShouldRefuseExitZoneReturn(cleared, false));
    MapSystem::ConfirmGen1Departure(cleared, false);
    POE_CHECK(!cleared.failed && MapSystem::ShouldEndOnReturn(cleared));
}

POE_TEST("P6b 3.4: clean T11 tribute, repeat after actual delivery, never guaranteed after fourth milestone")
{
    Gen1MapDropContext boss{ .inMap = true, .tier = 10, .isBoss = true, .rewardEligible = true };
    POE_CHECK(Gen1TributeChance(boss, false, 0) == 0.0);
    boss.tier = 11;
    AtlasState atlas;
    atlas.firstTributeGiven = true;
    for (int attempt = 0; attempt < 2; ++attempt) {
        POE_CHECK(Gen1TributeChance(boss, atlas.firstT11TributeGiven, 7) == 1.0);
    }
    POE_CHECK(Gen1TributeChance(boss, false, 0xf) == 0.5);
    atlas.firstT11TributeGiven = true;
    POE_CHECK(Gen1TributeChance(boss, atlas.firstT11TributeGiven, 7) == 0.5);
    boss.rewardEligible = false;
    POE_CHECK(Gen1TributeChance(boss, false, 0) == 0.0);
    boss.rewardEligible = true;
    boss.isArena = true;
    POE_CHECK(Gen1TributeChance(boss, false, 0) == 0.0);
    boss.isArena = false;
    boss.isBoss = false;
    POE_CHECK(Gen1TributeChance(boss, false, 0) == 0.0);
    boss.inMap = false;
    boss.isBoss = true;
    POE_CHECK(Gen1TributeChance(boss, false, 0) == 0.0);
}

POE_TEST("P6b 3.5: boss tier uses one roll, rare bosses cannot double dip, no lower tiers or arena stones")
{
    std::mt19937_64 rng{ 37 };
    Gen1MapDropContext kill{ .inMap = true, .tier = 1, .effectiveMonsterLevel = 80, .isBoss = true,
        .rarity = MonsterRarity::Rare, .rewardEligible = true };
    for (unsigned tier = 1; tier <= 16; ++tier) {
        kill.tier = static_cast<std::uint8_t>(tier);
        kill.isBoss = true;
        const auto boss = Gen1WaystoneRoll(kill);
        if (tier != 16) {
            POE_CHECK_NEAR(boss.chance, (60.0 - (tier - 1) * 45.0 / 14.0) / 100.0, 1e-12);
        }
        POE_CHECK(boss.successTier == (tier == 16 ? 16 : tier + 1) && boss.fallbackTier == tier);
        auto expectedRng = rng;
        if (tier != 16) {
            (void)std::uniform_real_distribution<double>{}(expectedRng);
        }
        const auto dropped = RollGen1Waystone(kill, rng);
        POE_CHECK((dropped == tier || dropped == boss.successTier) && rng == expectedRng);
        kill.isBoss = false;
        const auto rare = Gen1WaystoneRoll(kill);
        POE_CHECK_NEAR(rare.chance, (8.0 - (tier - 1) * 4.0 / 15.0) / 100.0, 1e-12);
        POE_CHECK(rare.successTier == tier && rare.fallbackTier == 0);
    }
    kill.tier = 8;
    kill.isBoss = true;
    POE_CHECK_NEAR(Gen1WaystoneRoll(kill).chance, 0.375, 1e-12);
    kill.waystoneDropMultiplier = 10.0;
    POE_CHECK(Gen1WaystoneRoll(kill).chance == 0.90);
    kill.isBoss = false;
    POE_CHECK(Gen1WaystoneRoll(kill).chance == 0.25);
    kill.waystoneDropMultiplier = 1.0;
    for (const auto rarity : { MonsterRarity::Normal, MonsterRarity::Magic }) {
        kill.rarity = rarity;
        POE_CHECK(RollGen1Waystone(kill, rng) == 0);
    }
    kill.isArena = true;
    kill.rarity = MonsterRarity::Rare;
    for (const bool boss : { false, true }) {
        kill.isBoss = boss;
        POE_CHECK(RollGen1Waystone(kill, rng) == 0);
        kill.tier = 0;
        POE_CHECK(RollGen1Waystone(kill, rng) == 0);
    }
    kill.isArena = false;
    kill.tier = 11;
    kill.rewardEligible = false;
    POE_CHECK(RollGen1Waystone(kill, rng) == 0);
}

POE_TEST("P6b 3.2.3: a lethal hit joins the same return attempt")
{
    MapTravel travel;
    const Gen1MapTest generation;
    auto run = OpenNormal(5);
    const MapTravelTarget origin{ .cell = 42 };
    POE_CHECK(travel.TryStart({ MapTravelKind::Return, origin, 20.0, true, {}, 2, 10.0 }));
    POE_CHECK(travel.Tick({}, 3.0, false) == MapTravelOutcome::Waiting);
    POE_CHECK(MapSystem::AcceptGen1Death(run, true, false));
    POE_CHECK(run.deathReturnInProgress && run.revivesRemaining == 0 && !run.failed);
    POE_CHECK(!MapSystem::AcceptGen1Death(run, true, false));
    travel.MergeDeathReturn();
    travel.MergeDeathReturn();
    POE_CHECK(travel.Current()->kind == MapTravelKind::DeathEscape);
    POE_CHECK(travel.Current()->target.cell == 42 && travel.Current()->elapsedSec == 3.0);
    POE_CHECK(travel.Tick({}, 7.0, false) == MapTravelOutcome::Retry);
    const MapTravelObservation outside{ .cell = 42, .loaded3D = true };
    POE_CHECK(travel.Tick(outside, 0.1, false) == MapTravelOutcome::Arrived);
    POE_CHECK(!travel.Current());
    MapSystem::ConfirmGen1Departure(run, false);
    POE_CHECK(!run.deathReturnInProgress && run.revivesRemaining == 0 && !run.failed && !run.endRequested);
}

POE_TEST("P6b 3.5.2: unreachable corpse or disabled loot preserve only guaranteed map rewards")
{
    std::mt19937_64 rng{ 457 };
    Gen1MapDropContext boss{ .inMap = true, .tier = 11, .isBoss = true, .rewardEligible = true };
    const double firstChance = Gen1TributeChance(boss, false, 7);
    const auto first = RollGen1MapRewards(boss, firstChance, false, rng);
    POE_CHECK((first.waystoneTier == 11 || first.waystoneTier == 12) && first.tribute);
    const double repeatChance = Gen1TributeChance(boss, true, 7);
    for (int i = 0; i < 32; ++i) {
        const auto next = RollGen1MapRewards(boss, repeatChance, false, rng);
        POE_CHECK((next.waystoneTier == 11 || next.waystoneTier == 12) && !next.tribute);
    }
    boss.isBoss = false;
    boss.rarity = MonsterRarity::Rare;
    POE_CHECK(RollGen1MapRewards(boss, 0, false, rng).waystoneTier == 0);
    // 팩 셀에 들어온 미등록 액터의 사망은 지역 정보를 잃어 오픈월드 드래곤으로 바뀌지 않는다.
    boss.tier = 0;
    boss.isDragon = true;
    boss.effectiveMonsterLevel = 80;
    POE_CHECK(RollGen1MapRewards(boss, 0, true, rng).waystoneTier == 0);
}

POE_TEST("P6b 3.5.2: open-world T1 level gate applies to bosses, dragons and rare monsters")
{
    for (const auto level : { 57u, 58u }) {
        Gen1MapDropContext kill{ .effectiveMonsterLevel = level, .rewardEligible = true };
        for (const auto rarity : { MonsterRarity::Normal, MonsterRarity::Magic, MonsterRarity::Rare }) {
            kill.rarity = rarity;
            for (const bool boss : { false, true }) {
                kill.isBoss = boss;
                for (const bool dragon : { false, true }) {
                    kill.isDragon = dragon;
                    const auto drop = Gen1WaystoneRoll(kill);
                    const double expected = level == 57 ? 0.0 : (boss || dragon) ? 0.35 :
                        rarity == MonsterRarity::Rare ? 0.12 : 0.0;
                    POE_CHECK(drop.chance == expected && drop.fallbackTier == 0);
                    POE_CHECK(drop.successTier == (expected > 0.0 ? 1 : 0));
                }
            }
        }
    }
}
