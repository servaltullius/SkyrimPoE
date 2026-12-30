#include "test_harness.h"

#include "core/CameraHold.h"
#include "core/Config.h"

#include <numbers>

using namespace SkyrimPoE::Core;

namespace
{
    float Apart(const CameraPose& a, const CameraPose& b)
    {
        return std::hypot(a.at[0] - b.at[0], a.at[1] - b.at[1], a.at[2] - b.at[2]);
    }

    float Between(const CameraPose& a, const CameraPose& b)
    {
        const auto x = ForwardOf(AimOf(a.turn)), y = ForwardOf(AimOf(b.turn));
        return std::acos(std::clamp(x[0] * y[0] + x[1] * y[1] + x[2] * y[2], -1.0f, 1.0f));
    }

    CameraPose Behind(float x, float y, float yaw)
    {
        const CameraAim aim{ yaw, 0.1f };
        const auto forward = ForwardOf(aim);
        return { { x - 200 * forward[0], y - 200 * forward[1], 120 - 200 * forward[2] }, TurnOf(aim) };
    }

    constexpr double kFrame = 1.0 / 60;
}

POE_TEST("Camera turns keep the game's heading and look-down angle (decision 581)")
{
    for (const float yaw : { -3.0f, -1.2f, 0.0f, 0.7f, 2.9f }) {
        for (const float pitch : { -0.6f, 0.0f, 0.5f, 1.0f }) {
            const auto aim = AimOf(TurnOf({ yaw, pitch }));
            POE_CHECK_NEAR(aim.yaw, yaw, 1e-3);
            POE_CHECK_NEAR(aim.pitch, pitch, 1e-3);
        }
    }
    // 북을 보면 +y, 동을 보면 +x, 숙이면 아래다.
    POE_CHECK_NEAR(ForwardOf({ 0, 0 })[1], 1.0, 1e-6);
    POE_CHECK_NEAR(ForwardOf({ std::numbers::pi_v<float> / 2, 0 })[0], 1.0, 1e-6);
    POE_CHECK(ForwardOf({ 0, 0.5f })[2] < 0);
}

POE_TEST("A held camera stands still while the player leaps and returns without a jump (decision 581)")
{
    CameraHold hold;
    POE_CHECK(!hold.Active() && !hold.Advance(kFrame, Behind(0, 0, 0)));
    const auto start = Behind(0, 0, 0);
    const CameraPose held{ { 0, -800, 450 }, TurnOf({ 0, 0.5f }) };
    hold.Start(start);
    auto last = start;
    float most = 0, turned = 0, still = 0;
    // 0.1초마다 300유닛씩 뛰어다니며 몸도 돈다. 엔진의 카메라는 그대로 따라다닌다.
    for (int i = 0; i < 90; ++i) {
        hold.Keep(held);
        const auto live = Behind(i / 6 % 2 ? 300.0f : -300.0f, 100.0f * (i / 6 % 3), 0.9f * (i / 6 % 4));
        const bool settled = hold.Settled();
        const auto shown = hold.Advance(kFrame, live);
        POE_CHECK(shown.has_value());
        if (!shown) return;
        if (settled) still = std::max(still, Apart(*shown, last));
        most = std::max(most, Apart(*shown, last));
        turned = std::max(turned, Between(*shown, last));
        last = *shown;
    }
    POE_CHECK(hold.Settled());
    POE_CHECK_NEAR(still, 0.0, 1e-3);
    POE_CHECK(most < 110.0f);
    POE_CHECK_NEAR(Apart(last, held), 0.0, 1e-3);

    // 스킬이 끝나면 잠깐 머물렀다가 살아 있는 카메라로 돌아간다.
    const auto live = Behind(260, 140, 0.4f);
    double lingered = 0, seconds = 0;
    float step = 0;
    while (hold.Active() && seconds < 5) {
        const auto shown = hold.Advance(kFrame, live);
        seconds += kFrame;
        const auto now = shown ? *shown : live;
        step = std::max(step, Apart(now, last));
        turned = std::max(turned, Between(now, last));
        if (Apart(now, held) < 1e-3f) lingered = seconds;
        last = now;
    }
    POE_CHECK(lingered >= CameraHold::kLingerSec - 2 * kFrame);
    POE_CHECK(seconds <= CameraHold::kLingerSec + CameraHold::kOutSec + 3 * kFrame);
    POE_CHECK(step < 60.0f && turned < 0.1f);
    POE_CHECK_NEAR(Apart(last, live), 0.0, 1e-3);
}

POE_TEST("A held camera resumes from where it is and lets go at once when dropped (decision 581)")
{
    CameraHold hold;
    const auto live = Behind(0, 0, 0);
    const CameraPose held{ { 0, -900, 500 }, TurnOf({ 0, 0.5f }) };
    hold.Start(live);
    hold.Keep(held);
    for (int i = 0; i < 20; ++i) (void)hold.Advance(kFrame, live);
    auto last = held;
    while (!hold.Leaving()) (void)hold.Advance(kFrame, live);
    for (int i = 0; i < 10; ++i) last = hold.Advance(kFrame, live).value_or(live);
    // 돌아가던 도중에 다시 시작하면 보이던 자리에서 이어 간다.
    hold.Keep(held);
    const auto next = hold.Advance(kFrame, live);
    POE_CHECK(next && Apart(*next, last) < 20.0f && !hold.Leaving());
    hold.Drop();
    POE_CHECK(!hold.Active() && !hold.Advance(kFrame, live));
    // 게임이 멈춘 동안에는 움직이지 않는다.
    hold.Start(live);
    hold.Keep(held);
    const auto a = hold.Advance(0.0, live), b = hold.Advance(0.0, live);
    POE_CHECK(a && b && Apart(*a, live) < 1e-3f && Apart(*b, live) < 1e-3f);
}

POE_TEST("The held view fits the search area and avoids walls behind the player (decision 581)")
{
    const auto away = [](float radius) { return HoldDistance(radius, kUsualHalfHeight); };
    POE_CHECK(away(600) > 600 && away(600) < away(800));
    POE_CHECK(away(50) >= 500 && away(5000) <= 1150);
    // 다른 모드가 시야각을 좁혀도 화면에 담기는 넓이가 같다. 값을 읽지 못하면 기본 시야로 본다.
    POE_CHECK_NEAR(HoldDistance(600, 0.35f) * 0.35f, away(600) * kUsualHalfHeight, 0.1);
    POE_CHECK(HoldDistance(600, 0.01f) <= 1.5f * away(600) && HoldDistance(600, 5.0f) >= 0.7f * away(600));
    POE_CHECK_NEAR(HoldDistance(600, 0.0f), away(600), 1e-3);
    const float wanted = away(600);
    const float open = HoldPitch(0.1f, wanted, [&](float) { return wanted; });
    POE_CHECK(open > 0.5f && open < 0.55f);  // 트인 곳에서는 30도로 내려다본다
    // 천장이 낮으면 낮은 각도, 바로 뒤가 벽이면 높은 각도를 고른다.
    POE_CHECK(HoldPitch(0.1f, wanted, [&](float pitch) { return std::min(wanted, 150 / std::sin(pitch)); }) < 0.2f);
    POE_CHECK(HoldPitch(0.1f, wanted, [&](float pitch) { return std::min(wanted, 150 / std::cos(pitch)); }) > 1.0f);
}

POE_TEST("The held view follows only when the player leaves it far behind (decision 581)")
{
    CameraPoint center{ 0, 0, 0 };
    POE_CHECK(FollowSlowly(center, { 300, 0, 0 }, 350, kFrame) == center);
    float most = 0;
    for (int i = 0; i < 300; ++i) {
        const auto next = FollowSlowly(center, { 900, 0, 0 }, 350, kFrame);
        most = std::max(most, next[0] - center[0]);
        center = next;
    }
    POE_CHECK(most < 30.0f);
    POE_CHECK_NEAR(center[0], 550.0, 1.0);
}

POE_TEST("Camera INI section reads HoldDuringFlurry (decision 581)")
{
    POE_CHECK(LoadConfigFromString("").config.cameraHold);
    POE_CHECK(!LoadConfigFromString("[Camera]\nHoldDuringFlurry = false\n").config.cameraHold);
    POE_CHECK(LoadConfigFromString("[Camera]\nHoldDuringFlurry = true\n").config.cameraHold);
    const auto bad = LoadConfigFromString("[Camera]\nHoldDuringFlurry = 3\n");
    POE_CHECK(bad.warnings.size() == 1 && bad.config.cameraHold);
}
