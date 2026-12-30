#include "test_harness.h"

#include "core/HeadTrackingHold.h"

#include <optional>
#include <vector>

using SkyrimPoE::Core::HeadTrackingHold;

namespace
{
    constexpr float kGraphGain = 0.015f;

    // 머리 추적 모드와 플레이어를 흉내 낸다.
    struct FakePlayer
    {
        bool grants = true;
        std::optional<float> gain = kGraphGain;
        bool headTracking = true;
        int requests = 0;
        int releases = 0;
        std::vector<float> written;

        bool Request() { ++requests; return grants; }
        void Release() { ++releases; }
        void StopHead() { headTracking = false; }
        std::optional<float> Gain() const { return gain; }
        void SetGain(float value) { gain = value; written.push_back(value); }
    };
}

POE_TEST("Head tracking hold stops the head and restores the graph value it changed")
{
    FakePlayer player;
    HeadTrackingHold hold;
    hold.Hold(player);
    POE_CHECK(!player.headTracking);
    POE_CHECK(player.gain == HeadTrackingHold::kReleaseGain);

    hold.Release(player);
    POE_CHECK(player.gain == kGraphGain);
    POE_CHECK(player.releases == 1);
}

POE_TEST("Head tracking hold changes nothing when the other mod refuses control")
{
    FakePlayer player{ .grants = false };
    HeadTrackingHold hold;
    hold.Hold(player);
    POE_CHECK(player.requests == 1);
    POE_CHECK(player.headTracking);
    POE_CHECK(player.written.empty());

    hold.Release(player);
    POE_CHECK(player.releases == 0);
    POE_CHECK(player.written.empty());

    // 다음 회전에서 허락받으면 처음처럼 멈추고 되돌린다.
    player.grants = true;
    hold.Hold(player);
    POE_CHECK(!player.headTracking);
    POE_CHECK(player.gain == HeadTrackingHold::kReleaseGain);
    hold.Release(player);
    POE_CHECK(player.gain == kGraphGain);
    POE_CHECK(player.releases == 1);
}

POE_TEST("Head tracking hold survives repeated calls and a refusal while it already holds")
{
    FakePlayer player;
    HeadTrackingHold hold;
    hold.Release(player);
    POE_CHECK(player.releases == 0);
    POE_CHECK(player.written.empty());

    hold.Hold(player);
    hold.Hold(player);
    player.grants = false;
    hold.Hold(player);
    hold.Release(player);
    hold.Release(player);
    POE_CHECK(player.releases == 1);
    POE_CHECK(player.gain == kGraphGain);
    POE_CHECK(player.written.size() == 2);
}

POE_TEST("Head tracking hold leaves a graph that already releases the head fast enough")
{
    FakePlayer player{ .gain = 0.5f };
    HeadTrackingHold hold;
    hold.Hold(player);
    POE_CHECK(!player.headTracking);
    hold.Release(player);
    POE_CHECK(player.written.empty());

    FakePlayer noVariable{ .gain = std::nullopt };
    hold.Hold(noVariable);
    hold.Release(noVariable);
    POE_CHECK(noVariable.written.empty());
    POE_CHECK(noVariable.releases == 1);
}
