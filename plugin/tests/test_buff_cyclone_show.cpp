#include "test_harness.h"

#include "core/BuffShow.h"
#include "core/CycloneShow.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <limits>

using namespace SkyrimPoE::Core;

POE_TEST("BuffShow_EveryPersistentGemHasALook")
{
    std::ifstream file(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/gems.json");
    const auto pack = nlohmann::json::parse(file);
    int persistent = 0;
    for (const auto& [id, gem] : pack.at("gems").items()) {
        const auto& tags = gem.at("tags");
        if (std::ranges::find(tags, "persistent") == tags.end() || std::ranges::find(tags, "support") != tags.end()) continue;
        ++persistent;
        POE_CHECK(AuraTintOf(gem.at("contentId").get<std::string>()).has_value());
    }
    POE_CHECK(persistent == 12);
    POE_CHECK(!AuraTintOf("gem.IceNova") && !AuraTintOf("IronWard"));
}

POE_TEST("BuffShow_HeldModelsArriveAndLeaveWithoutAJump")
{
    // 끝없이 반복되는 모델을 자리와 크기로만 움직인다. 처음에는 멀리 있고, 정한 시간이 지나면 제자리에 멈춘다.
    POE_CHECK(BannerDrop(0.0) == 70.0f && BannerDrop(0.10) == 0.0f && BannerDrop(9.0) == 0.0f);
    POE_CHECK(OfferingBuried(0.0) == 170.0f && OfferingBuried(0.16) == 0.0f && OfferingBuried(6.0) == 0.0f);
    POE_CHECK(MarkScale(0.0, 8.0) == 1.9f && MarkScale(0.22, 7.0) == 1.0f && MarkScale(8.0, 0.0) == 0.0f);
    for (double t = 0.0; t < 0.3; t += 0.01) {
        POE_CHECK(BannerDrop(t + 0.01) <= BannerDrop(t) && OfferingBuried(t + 0.01) <= OfferingBuried(t));
        POE_CHECK(MarkScale(t + 0.01, 8.0) <= MarkScale(t, 8.0) && MarkScale(5.0, t) <= MarkScale(5.0, t + 0.01));
    }
    // 시간이 다한 깃대는 서 있다가 끝에 다 묻힌다. 모델의 키는 200이다.
    POE_CHECK(BannerSunk(10.0) == 0.0f && BannerSunk(kBannerLeaveSec) == 0.0f && BannerSunk(0.0) > 200.0f && BannerSunk(0.1) > BannerSunk(0.2));
    // 소모되는 징표는 떠 있던 높이에서 내려온다. 너무 작거나 큰 몸에서만 한도에 걸린다.
    for (const float hung : { 56.0f, 84.0f, 154.0f }) POE_CHECK_NEAR(MarkBurstScale(hung) * kMarkFall, hung, 1e-3);
    POE_CHECK(MarkBurstScale(0.0f) == 0.6f && MarkBurstScale(900.0f) == 2.4f);
    // 깃대는 박히는 순간이 가장 빠르고, 말뚝은 땅을 뚫는 순간이 가장 빠르다.
    POE_CHECK(BannerDrop(0.08) - BannerDrop(0.10) > BannerDrop(0.0) - BannerDrop(0.02));
    POE_CHECK(OfferingBuried(0.0) - OfferingBuried(0.02) > OfferingBuried(0.14) - OfferingBuried(0.16));
}

POE_TEST("BuffShow_ShardsGrowFromTheFirstDropToFull")
{
    POE_CHECK(ShardSetsFor(0, 300) == 0 && ShardSetsFor(1, 300) == 1);
    POE_CHECK(ShardSetsFor(100, 300) == 1 && ShardSetsFor(101, 300) == 2);
    POE_CHECK(ShardSetsFor(300, 300) == 3 && ShardSetsFor(400, 300) == 3);
    POE_CHECK(ShardSetsFor(1, 1) == 3 && ShardSetsFor(5, 0) == 0);
    POE_CHECK(IsStrongRelease(240, 300) && !IsStrongRelease(200, 300) && !IsStrongRelease(0, 0));
}

POE_TEST("BuffSwitchWatch_ShowsOnlyWhatWasJustSwitchedOn")
{
    BuffSwitchWatch watch;
    // 불러왔을 때 이미 켜져 있던 버프와, 스탯이 자리 잡으며 늦게 켜진 버프는 보이지 않는다.
    watch.Observe({ { 1, AuraTint::Silver } });
    POE_CHECK(!watch.Advance(1.0));
    watch.Observe({ { 1, AuraTint::Silver }, { 2, AuraTint::Fire } });
    POE_CHECK(!watch.Advance(BuffSwitchWatch::kQuietSec));

    watch.Observe({ { 1, AuraTint::Silver }, { 2, AuraTint::Fire }, { 3, AuraTint::Cold }, { 4, AuraTint::Gold }, { 5, AuraTint::Cold } });
    POE_CHECK(watch.Advance(0.016) == AuraTint::Cold);
    POE_CHECK(!watch.Advance(0.016));
    POE_CHECK(watch.Advance(BuffSwitchWatch::kApartSec) == AuraTint::Gold);
    POE_CHECK(!watch.Advance(5.0));

    // 칸만 옮기면 같은 버프다. 껐다 켜면 다시 보인다.
    watch.Observe({ { 4, AuraTint::Gold }, { 1, AuraTint::Silver } });
    POE_CHECK(!watch.Advance(1.0));
    watch.Observe({ { 4, AuraTint::Gold }, { 1, AuraTint::Silver }, { 2, AuraTint::Fire } });
    POE_CHECK(watch.Advance(0.016) == AuraTint::Fire);

    watch.Reset();
    watch.Observe({ { 9, AuraTint::Blue } });
    POE_CHECK(!watch.Advance(10.0));
}

POE_TEST("CycloneShow_TrailTakesTheStrongestElement")
{
    DamagePacket hit;
    const auto set = [&](DamageType type, double damage) { hit.byType[static_cast<std::size_t>(type)] = { damage, damage }; };
    set(DamageType::Physical, 100);
    POE_CHECK(!TrailElement(hit));
    POE_CHECK(!TrailElement({}));
    set(DamageType::Fire, 10);
    POE_CHECK(!TrailElement(hit));
    set(DamageType::Cold, 40);
    POE_CHECK(TrailElement(hit) == DamageType::Cold);
    set(DamageType::Lightning, 60);
    POE_CHECK(TrailElement(hit) == DamageType::Lightning);
}

POE_TEST("CycloneShow_TrailStartsAtTheBlade")
{
    // 북쪽을 보면 오른손 칼은 동쪽(+X)이다. 동쪽을 보면 오른쪽은 남쪽이다.
    const BladeTip right{};
    POE_CHECK_NEAR(TrailYaw(0.0, 0.0, right), 0.0, 1e-9);
    POE_CHECK_NEAR(TrailYaw(0.0, std::numbers::pi / 2, right), -std::numbers::pi / 2, 1e-9);
    // 몸이 반시계 방향으로 돌면 궤적도 같은 쪽으로 돈다.
    POE_CHECK_NEAR(TrailYaw(0.5, 0.0, right), 0.5, 1e-9);
    POE_CHECK(BladeCount(CycloneStance::Dual) == 2 && BladeCount(CycloneStance::Heavy) == 1);
}

POE_TEST("CycloneShow_TipReadFromTheBodyIsWhereTheTrailStarts")
{
    // 몸의 앞 왼쪽에 있는 칼끝을 서쪽을 보며 90도 돈 몸에서 읽는다. 월드 좌표를 따로 계산해 견준다.
    const BladeTip tip = TipAt(-30.0, 60.0, 92.0);
    POE_CHECK_NEAR(tip.height, 92.0, 1e-9);
    POE_CHECK_NEAR(tip.reach, std::hypot(30.0, 60.0), 1e-9);
    const double spin = std::numbers::pi / 2, heading = -std::numbers::pi / 2;
    const auto turn = [](double x, double y, double by) { return std::pair{ x * std::cos(by) - y * std::sin(by), x * std::sin(by) + y * std::cos(by) }; };
    const auto [bx, by] = turn(-30.0, 60.0, spin);
    const auto [wx, wy] = turn(bx, by, -heading);  // 게임의 heading은 시계 방향이다
    const double yaw = TrailYaw(spin, heading, tip);
    POE_CHECK_NEAR(tip.reach * std::cos(yaw), wx, 1e-9);
    POE_CHECK_NEAR(tip.reach * std::sin(yaw), wy, 1e-9);
}

POE_TEST("CycloneShow_BladeLengthFollowsTheWeaponInHand")
{
    // 단검, 전투망치, 대검은 잰 길이를 쓴다. 비었거나 칼일 수 없는 구는 무기 종류의 길이로 되돌린다.
    POE_CHECK_NEAR(MeasuredBladeLength(12.0, 21.0, CycloneStance::OneHand), 33.0, 1e-9);
    POE_CHECK_NEAR(MeasuredBladeLength(4.0, 50.0, CycloneStance::Heavy), 54.0, 1e-9);
    POE_CHECK_NEAR(MeasuredBladeLength(40.0, 60.0, CycloneStance::Greatsword), 100.0, 1e-9);
    POE_CHECK_NEAR(MeasuredBladeLength(0.0, 0.0, CycloneStance::Dual), 70.0, 1e-9);
    POE_CHECK_NEAR(MeasuredBladeLength(30.0, 400.0, CycloneStance::Heavy), 100.0, 1e-9);
    POE_CHECK_NEAR(MeasuredBladeLength(std::numeric_limits<double>::quiet_NaN(), 30.0, CycloneStance::OneHand), 70.0, 1e-9);
}

POE_TEST("TipPath_RingLiesOnThePathAtAnyFrameRate")
{
    // 몸에서 비껴난 가운데를 두고 비스듬히 도는 칼끝. 머리 위로 넘기는 양손검이 이렇게 지나간다.
    const TrailPoint center{ 12.0, -20.0, 120.0 };
    const double radius = 110.0, tilt = 0.3;
    const auto at = [&](double angle) {
        const double x = radius * std::cos(angle), y = radius * std::sin(angle);
        return TrailPoint{ center.x + x * std::cos(tilt), center.y + y, center.z - x * std::sin(tilt) };
    };
    for (const double step : { 0.09, 0.5, 1.4, 2.4 }) {  // 한 프레임에 돈 각도
        TipPath path;
        POE_CHECK(!path.Ring());
        double angle = 0.0;
        for (; angle < 9.0; angle += step) path.Add(at(angle));
        const auto ring = path.Ring();
        POE_CHECK(ring.has_value());
        POE_CHECK_NEAR(ring->radius, radius, 1e-6);
        POE_CHECK_NEAR(ring->center.x, center.x, 1e-6);
        POE_CHECK_NEAR(ring->center.y, center.y, 1e-6);
        POE_CHECK_NEAR(ring->center.z, center.z, 1e-6);
        POE_CHECK_NEAR(ring->up.x, std::sin(tilt), 1e-6);
        POE_CHECK_NEAR(ring->up.z, std::cos(tilt), 1e-6);
        // 모델의 +X가 마지막 칼끝을 가리킨다.
        const auto facing = ModelFacing(-std::sin(ring->yaw), std::cos(ring->yaw), ring->up);
        const auto tip = at(angle - step);
        POE_CHECK_NEAR(ring->center.x + facing[0][0] * radius, tip.x, 1e-3);
        POE_CHECK_NEAR(ring->center.y + facing[1][0] * radius, tip.y, 1e-3);
        POE_CHECK_NEAR(ring->center.z + facing[2][0] * radius, tip.z, 1e-3);
        path.Clear();
        POE_CHECK(!path.Ring());
    }
}

POE_TEST("TipPath_NoRingUntilTheBladeHasSwept")
{
    const auto drawn = [](auto&& at, int count) {
        TipPath path;
        for (int i = 0; i < count; ++i) path.Add(at(i));
        return path.Ring();
    };
    const auto circle = [](double step) { return [step](int i) { return TrailPoint{ 100.0 * std::cos(step * i), 100.0 * std::sin(step * i), 90.0 }; }; };
    POE_CHECK(!drawn(circle(0.1), 12));  // 지나온 길이 아직 짧다
    POE_CHECK(drawn(circle(0.1), 40).has_value());
    POE_CHECK(!drawn(circle(-0.1), 40));  // 몸과 반대로 도는 칼은 궤적의 모양과 맞지 않는다
    POE_CHECK(!drawn([](int i) { return TrailPoint{ 10.0 * i, 0.0, 90.0 }; }, 60));                      // 곧게 지나갔다
    POE_CHECK(!drawn([](int i) { return TrailPoint{ 0.0, 80.0 * std::cos(0.1 * i), 80.0 * std::sin(0.1 * i) }; }, 60));  // 세로로 돌았다
    POE_CHECK(!drawn([](int) { return TrailPoint{ 50.0, 0.0, std::numeric_limits<double>::quiet_NaN() }; }, 60));
}

POE_TEST("CycloneShow_EveryStanceHasATipToFallBackOn")
{
    for (const auto stance : { CycloneStance::OneHand, CycloneStance::Dual, CycloneStance::Greatsword, CycloneStance::Heavy }) {
        const auto tips = BladeTipsOf(stance);
        for (std::size_t blade = 0; blade < BladeCount(stance); ++blade) POE_CHECK(tips[blade].reach > 60.0 && tips[blade].height > 60.0);
    }
}

POE_TEST("BladeSweep_WhooshesOncePerTurnAtAnyFrameRate")
{
    for (const double step : { 0.05, 0.4, 2.9 }) {
        BladeSweep sweep;
        int whooshes = 0;
        double turned = 0.0;
        POE_CHECK(!sweep.TrailVisible());
        while (turned < 10.0 * CycloneSpin::kFullTurn) {
            whooshes += sweep.Turn(step);
            turned += step;
        }
        POE_CHECK(whooshes == 10 || whooshes == 11);
        POE_CHECK(sweep.TrailVisible());
        sweep.Reset();
        POE_CHECK(!sweep.TrailVisible() && !sweep.Turn(0.0));
    }
}

POE_TEST("BlastLight_IsBrightestAtTheBurstAndOnlyCools")
{
    POE_CHECK(BlastLightLeft(0.0f) == 1.0f);
    float before = 1.0f;
    for (float age = 0.0f; age < kBlastLightSec; age += 0.01f) {
        const float left = BlastLightLeft(age);
        POE_CHECK(left > 0.0f && left <= before);
        before = left;
    }
    POE_CHECK(before < 0.05f);
    POE_CHECK(BlastLightLeft(kBlastLightSec) == 0.0f && BlastLightLeft(9.0f) == 0.0f);
    POE_CHECK(BlastLightLeft(std::numeric_limits<float>::quiet_NaN()) == 0.0f);
}
