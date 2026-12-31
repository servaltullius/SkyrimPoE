#include "test_harness.h"

#include "core/CameraHold.h"
#include "core/Config.h"
#include "core/SlowMoment.h"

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
        return { { x - 200 * forward[0], y - 200 * forward[1], 120 - 200 * forward[2] }, TurnOf(aim), 200 };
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
    const CameraPose held{ { 0, -800, 450 }, TurnOf({ 0, 0.5f }), 800 };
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

POE_TEST("The camera backs away round the player it shows (decision 581)")
{
    // 같은 몸을 보는 두 카메라 사이에서는 그 몸이 언제나 화면 한가운데에 있다. 자리와 각도를 따로 섞으면 위아래로 벗어났다가 돌아온다.
    const CameraPoint body{ 40, -25, 120 };
    const auto look = [&](CameraAim aim, float reach) {
        const auto forward = ForwardOf(aim);
        return CameraPose{ { body[0] - reach * forward[0], body[1] - reach * forward[1], body[2] - reach * forward[2] }, TurnOf(aim), reach };
    };
    const auto close = look({ 0.3f, 0.02f }, 180), wide = look({ 0.3f, 0.75f }, 900);
    float last = 0;
    for (int i = 0; i <= 20; ++i) {
        const auto shown = Blend(close, wide, i / 20.0);
        const auto forward = SightOf(shown.turn);
        const CameraPoint to{ body[0] - shown.at[0], body[1] - shown.at[1], body[2] - shown.at[2] };
        const float distance = std::hypot(to[0], to[1], to[2]);
        POE_CHECK((to[0] * forward[0] + to[1] * forward[1] + to[2] * forward[2]) / distance > 0.9999f);
        POE_CHECK(distance > last);
        last = distance;
    }
    POE_CHECK(Apart(Blend(close, wide, 0), close) < 1e-2f && Apart(Blend(close, wide, 1), wide) < 1e-2f);
}

POE_TEST("A held camera resumes from where it is and lets go at once when dropped (decision 581)")
{
    CameraHold hold;
    const auto live = Behind(0, 0, 0);
    const CameraPose held{ { 0, -900, 500 }, TurnOf({ 0, 0.5f }), 900 };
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

POE_TEST("The held view fits the enemies in reach and avoids walls behind the player (decision 581)")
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

POE_TEST("A leap toward the held camera keeps the feet in the picture (decision 581)")
{
    constexpr float kChest = 78.0f;
    // 화면에서 발이 놓이는 높이. 1이 화면의 맨 아래다.
    const auto foot = [](float distance, float pitch, float half, float toward) {
        const CameraAim aim{ 0.0f, pitch };
        const auto forward = ForwardOf(aim);
        const float y = forward[1] * distance - toward, z = forward[2] * distance - kChest;  // 카메라에서 발까지
        return -(y * std::sin(pitch) + z * std::cos(pitch)) / (y * forward[1] + z * forward[2]) / half;
    };
    for (const float distance : { 600.0f, 930.0f, 1150.0f }) {
        for (const float pitch : { 0.12f, 0.35f, 0.52f, 0.95f }) {
            for (const float half : { 0.36f, 0.47f }) {
                const float reach = NearReach(distance, pitch, half, kChest);
                POE_CHECK(reach > 0.0f && reach < distance);
                POE_CHECK_NEAR(foot(distance, pitch, half, reach), 0.84, 0.01);
            }
        }
    }
    const CameraAim aim{ 1.1f, 0.52f };
    const auto away = [&](float toward, float side) {
        return CameraPoint{ -std::sin(aim.yaw) * toward + std::cos(aim.yaw) * side, -std::cos(aim.yaw) * toward - std::sin(aim.yaw) * side, 0 };
    };
    POE_CHECK_NEAR(Nearer({}, away(300, 80), aim.yaw), 300.0, 0.01);
    const float behind = Leash({}, away(-400, 0), aim, 930, 0.36f, kChest), ahead = Leash({}, away(400, 0), aim, 930, 0.36f, kChest);
    POE_CHECK_NEAR(behind, 0.36 * 930, 0.01);
    POE_CHECK(ahead < behind);
    POE_CHECK_NEAR(ahead, NearReach(930, aim.pitch, 0.36f, kChest), 0.01);
    POE_CHECK(Leash({}, away(400, 0), aim, 150, 0.36f, kChest) >= 0.2f * 150);  // 좁은 방에서도 뛸 때마다 따라다니지는 않는다
}

POE_TEST("The gliding camera sees who stands along its way, not only at its end (decision 581)")
{
    const auto pose = [](CameraPoint center, CameraAim aim, float distance) {
        const auto forward = ForwardOf(aim);
        return CameraPose{ { center[0] - forward[0] * distance, center[1] - forward[1] * distance, center[2] - forward[2] * distance }, TurnOf(aim), distance };
    };
    const auto wide = pose({ 0, 0, 78 }, { 0, 0.52f }, 930);
    const auto straight = pose({ 0, 100, 78 }, { 0, -0.10f }, 326), aside = pose({ 0, 100, 78 }, { 0.35f, -0.10f }, 326);
    const CameraPoint chest{ 0, -396, 90 };
    const auto apart = [&](const CameraPose& at) { return std::hypot(at.at[0] - chest[0], at.at[1] - chest[1], at.at[2] - chest[2]); };
    POE_CHECK(apart(straight) > 120 && apart(wide) > 120);
    POE_CHECK(Passing(wide, straight, chest) < 45);
    POE_CHECK(Passing(wide, aside, chest) > 90);
}

POE_TEST("The film camera drifts too slowly to notice and never turns far (decision 581)")
{
    const CameraAim wide{ 2.9f, 0.52f };
    auto last = ShotAt(CameraStyle::Film, wide, -1.0f, 0.0);
    POE_CHECK(last.aim.yaw == wide.yaw && last.distance == 1.0f);
    for (double t = kFrame; t < 12; t += kFrame) {
        const auto now = ShotAt(CameraStyle::Film, wide, -1.0f, t);
        POE_CHECK(now.aim.pitch == wide.pitch);
        POE_CHECK(now.aim.yaw <= last.aim.yaw && last.aim.yaw - now.aim.yaw < 0.2f * static_cast<float>(kFrame));
        POE_CHECK(now.distance <= last.distance && now.distance > 0.8f);
        last = now;
    }
    POE_CHECK(wide.yaw - last.aim.yaw > 0.3f && wide.yaw - last.aim.yaw <= CameraDrift::kMost);
    const auto still = ShotAt(CameraStyle::Wide, wide, 1.0f, 5.0);
    POE_CHECK(still.aim.yaw == wide.yaw && still.distance == 1.0f);
}

POE_TEST("The closing shot shows the front of the body from a little below without spinning round it (decision 581)")
{
    const float pi = std::numbers::pi_v<float>;
    for (const float yaw : { -3.0f, 0.0f, 1.4f }) {
        for (const float facing : { -2.5f, 0.0f, 0.9f, 3.1f }) {
            for (const float side : { -1.0f, 1.0f }) {
                const auto aim = CloseAim({ yaw, 0.5f }, facing, side * kCloseAside);
                POE_CHECK(aim.pitch < 0 && aim.pitch > -0.2f);
                POE_CHECK(std::abs(aim.yaw - yaw) <= kCloseTurnMost + 1e-4f);
                // 조금만 돌면 되는 자리에서는 캐릭터의 앞쪽 옆까지 간다.
                const auto front = CloseAim({ facing + pi + side * 0.2f, 0.5f }, facing, side * kCloseAside);
                POE_CHECK_NEAR(std::cos(front.yaw - facing), -std::cos(kCloseAside), 1e-3);
            }
        }
    }
    POE_CHECK(CloseDistance(kUsualHalfHeight) < 0.6f * HoldDistance(300, kUsualHalfHeight));
}

POE_TEST("The camera never lunges when something blocks its way back, and moves out again (decision 581)")
{
    float distance = 900.0f;
    for (int i = 0; i < 4; ++i) {
        const float next = EaseDistance(distance, 80.0f, kFrame, true);
        POE_CHECK(next < distance && distance - next < 41.0f);
        POE_CHECK(distance - EaseDistance(distance, 80.0f, kFrame) < 11.0f);  // 열린 곳에서는 천천히 다가선다
        distance = next;
    }
    // 0.5초 안에는 벽 앞으로 들어온다.
    for (int i = 0; i < 26; ++i) distance = EaseDistance(distance, 80.0f, kFrame, true);
    POE_CHECK(distance < 100.0f);
    for (int i = 0; i < 180; ++i) {
        const float next = EaseDistance(distance, 900.0f, kFrame);
        POE_CHECK(next - distance < 11.0f);
        distance = next;
    }
    POE_CHECK_NEAR(distance, 900.0, 2.0);
    POE_CHECK(EaseDistance(300.0f, 900.0f, 0.0) == 300.0f);
}

POE_TEST("Only a body between the camera and the player is in the way of the closing shot (decision 581)")
{
    const float pi = std::numbers::pi_v<float>;
    for (const float yaw : { 0.0f, 1.1f, -2.6f, pi }) {
        const CameraPoint eye{ 40, -70, 60 };
        const auto at = [&](float ahead, float aside) {
            return CameraPoint{ eye[0] + ahead * std::sin(yaw) + aside * std::cos(yaw), eye[1] + ahead * std::cos(yaw) - aside * std::sin(yaw), 0 };
        };
        POE_CHECK(InTheWay(eye, yaw, 300, at(120, 0)) > 0.9f);
        POE_CHECK(InTheWay(eye, yaw, 300, at(120, 60)) > InTheWay(eye, yaw, 300, at(120, 90)));
        POE_CHECK(InTheWay(eye, yaw, 300, at(120, 200)) == 0.0f);
        POE_CHECK(InTheWay(eye, yaw, 300, at(290, 40)) == 0.0f);   // 방금 벤 적은 캐릭터 곁에 있다
        POE_CHECK(InTheWay(eye, yaw, 300, at(-100, 0)) == 0.0f);
    }
}

POE_TEST("The closing shot sets the player and the fallen enemy side by side (decision 581)")
{
    const float pi = std::numbers::pi_v<float>;
    for (const float yaw : { 0.0f, 1.1f, -2.6f, pi }) {
        const CameraPoint player{ 500, -300, 80 };
        const auto at = [&](const CameraPoint& from, float ahead, float aside) {
            return CameraPoint{ from[0] + ahead * std::sin(yaw) + aside * std::cos(yaw), from[1] + ahead * std::cos(yaw) - aside * std::sin(yaw), from[2] };
        };
        for (const float side : { -1.0f, 1.0f }) {
            const auto fallen = at(player, -40, side * 90);
            const auto middle = BetweenThem(player, fallen, yaw);
            const auto eye = at(middle, -250, 0);
            POE_CHECK_NEAR(std::hypot(middle[0] - player[0], middle[1] - player[1]), 27.0, 0.1);
            POE_CHECK(OutOfFrame(eye, yaw, fallen) == 0.0f);
            POE_CHECK(std::hypot(BetweenThem(player, at(player, 0, side * 900), yaw)[0] - player[0], 0.0f) <= kCloseShift + 0.1f);
        }
        const auto eye = at(player, -250, 0);
        POE_CHECK(OutOfFrame(eye, yaw, at(player, -60, 4)) > 0.8f);    // 캐릭터를 가린다
        POE_CHECK(OutOfFrame(eye, yaw, at(player, 0, 260)) == 1.0f);   // 화면 밖이다
        POE_CHECK(OutOfFrame(eye, yaw, at(player, -300, 30)) == 1.0f); // 카메라 뒤다
    }
}

POE_TEST("The camera glides into the closing shot, holds it and returns in the time asked for (decision 581)")
{
    CameraHold hold;
    const CameraPoint body{ 0, 0, 80 };
    const auto look = [&](CameraAim aim, float reach) {
        const auto forward = ForwardOf(aim);
        return CameraPose{ { body[0] - reach * forward[0], body[1] - reach * forward[1], body[2] - reach * forward[2] }, TurnOf(aim), reach };
    };
    const auto live = look({ 0.0f, 0.1f }, 200), wide = look({ 0.2f, 0.5f }, 700), close = look({ 1.0f, -0.1f }, 250);
    hold.Start(live);
    for (int i = 0; i < 30; ++i) { hold.Keep(wide); (void)hold.Advance(kFrame, live); }
    auto last = wide;
    hold.Glide(CameraHold::kCloseSec);
    POE_CHECK(!hold.Settled());
    float turned = 0;
    double seconds = 0;
    while (!hold.Settled() && seconds < 3) {
        hold.Keep(close);
        const auto shown = hold.Advance(kFrame, live).value_or(live);
        turned = std::max(turned, Between(shown, last));
        last = shown;
        seconds += kFrame;
    }
    POE_CHECK_NEAR(seconds, CameraHold::kCloseSec, 2 * kFrame);
    POE_CHECK(Apart(last, close) < 1.0f && turned < 0.07f);
    // 0초면 다음 장에 바로 그 자리다.
    hold.Glide(0.0);
    hold.Keep(wide);
    POE_CHECK(Apart(hold.Advance(kFrame, live).value_or(live), wide) < 1e-2f);
    hold.Release(0.7);
    POE_CHECK(hold.Leaving());
    seconds = 0;
    while (hold.Active() && seconds < 3) {
        (void)hold.Advance(kFrame, live);
        seconds += kFrame;
    }
    POE_CHECK_NEAR(seconds, 0.7, 2 * kFrame);
}

POE_TEST("Slow moments bend time briefly and always give it back (decision 581)")
{
    SlowMoment moment;
    POE_CHECK(!moment.Active() && moment.Advance(kFrame) == 1.0f);
    moment.Start(0.28f, 0.34);
    double real = 0, game = 0;
    float low = 1;
    while (moment.Active() && real < 5) {
        const float scale = moment.Advance(kFrame);
        POE_CHECK(scale >= 0.28f - 1e-4f && scale <= 1.0f);
        low = std::min(low, scale);
        real += kFrame;
        game += kFrame * scale;
    }
    POE_CHECK_NEAR(low, 0.28, 1e-3);
    POE_CHECK_NEAR(real, SlowMoment::kInSec + 0.34 + SlowMoment::kOutSec, 2 * kFrame);
    POE_CHECK(game < 0.55 * real && moment.Advance(kFrame) == 1.0f);

    // 다른 모드가 이미 늦춰 둔 때에는 그 빠르기에서 시작한다.
    moment.Start(0.28f, 0.1, 0.6f);
    POE_CHECK_NEAR(moment.Advance(0.0), 0.6, 1e-4);
    while (moment.Active()) (void)moment.Advance(kFrame);

    // 다른 모드가 늦춘 채로 두고 있으면 끝난 뒤에 그 빠르기로 돌아간다.
    moment.Start(0.28f, 0.1, 0.6f, 0.6f);
    float back = 0;
    while (moment.Active()) {
        back = moment.Advance(kFrame);
        POE_CHECK(back <= 0.6f + 1e-4f);
    }
    POE_CHECK_NEAR(back, 0.6, 1e-4);
    POE_CHECK(moment.Advance(kFrame) == 1.0f);

    // 되돌아오던 도중에 다시 늦추거나 그만둬도 빠르기가 튀지 않는다.
    moment.Start(0.3f, 0.1);
    float last = 1;
    for (double t = 0; t < 0.2; t += kFrame) last = moment.Advance(kFrame);
    moment.Start(0.3f, 0.1);
    POE_CHECK(std::abs(moment.Advance(0.0) - last) < 1e-4f);
    for (double t = 0; t < 0.06; t += kFrame) last = moment.Advance(kFrame);
    moment.Stop();
    POE_CHECK(std::abs(moment.Advance(0.0) - last) < 1e-4f);
    for (double t = 0; t < SlowMoment::kOutSec + kFrame; t += kFrame) last = moment.Advance(kFrame);
    POE_CHECK(last == 1.0f && !moment.Active());
    // 게임이 멈춘 동안에는 그대로 있는다.
    moment.Start(0.5f, 0.2);
    (void)moment.Advance(0.1);
    last = moment.Scale();
    for (int i = 0; i < 100; ++i) POE_CHECK(moment.Advance(0.0) == last);
}

POE_TEST("Camera INI section reads FlurryCamera (decision 581)")
{
    POE_CHECK(LoadConfigFromString("").config.flurryCamera == CameraStyle::Film);
    for (std::size_t i = 0; i < kCameraStyleNames.size(); ++i) {
        const auto read = LoadConfigFromString("[Camera]\nFlurryCamera = " + std::string(kCameraStyleNames[i]) + "\n");
        POE_CHECK(read.warnings.empty() && read.config.flurryCamera == static_cast<CameraStyle>(i));
        POE_CHECK(CameraStyleOf(NameOf(static_cast<CameraStyle>(i))) == static_cast<CameraStyle>(i));
    }
    const auto bad = LoadConfigFromString("[Camera]\nFlurryCamera = 3\n");
    POE_CHECK(bad.warnings.size() == 1 && bad.config.flurryCamera == CameraStyle::Film);
}
