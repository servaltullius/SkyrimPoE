#include "test_harness.h"

#include "core/SoundCues.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

using namespace SkyrimPoE::Core;

namespace
{
    std::size_t At(SoundCue cue) { return static_cast<std::size_t>(cue); }
}

POE_TEST("SoundCues_MatchTheSoundTableInOrder")
{
    std::ifstream file(std::filesystem::path(POE_TEST_DATA_DIR) / "sound/cues.json");
    const auto table = nlohmann::json::parse(file);
    POE_CHECK(table.at("cues").size() == kSoundCueCount);
    for (std::size_t i = 0; i < kSoundCueCount; ++i) {
        POE_CHECK(table["cues"][i].at("id").get<std::string>() == std::string(kSoundCueRules[i].id));
        POE_CHECK(table["cues"][i].value("loop", false) == IsLoop(static_cast<SoundCue>(i)));
    }
}

POE_TEST("SoundScheduler_PlaysOnceAndWaitsForTheDelay")
{
    SoundScheduler sounds;
    sounds.Play(SoundCue::Snap, { 1, 2, 3 });
    sounds.Play(SoundCue::Thunder, { 4, 5, 6 }, 0.1);
    const auto first = sounds.Advance(0.016, {});
    POE_CHECK(first.started.size() == std::size_t{ 1 });
    POE_CHECK(first.started[0].cue == SoundCue::Snap && first.started[0].at.y == 2.0f);
    POE_CHECK(sounds.Advance(0.05, {}).started.empty());
    const auto later = sounds.Advance(0.05, {});
    POE_CHECK(later.started.size() == std::size_t{ 1 });
    POE_CHECK(later.started[0].cue == SoundCue::Thunder);
    POE_CHECK(sounds.Advance(10.0, {}).started.empty());
}

POE_TEST("SoundScheduler_RapidLightningDoesNotSoundLikeGunfire")
{
    // 전기 줄기가 0.1초마다 튀어도 1초에 다섯 번보다 자주 울리지 않는다.
    SoundScheduler sounds;
    std::size_t heard = 0;
    for (int i = 0; i < 10; ++i) {
        sounds.Play(SoundCue::Beam, {});
        heard += sounds.Advance(0.1, {}).started.size();
    }
    POE_CHECK(heard >= 3 && heard <= 5);
}

POE_TEST("SoundScheduler_CrowdedCueKeepsTheNearestAndOthersStillPlay")
{
    SoundScheduler sounds;
    sounds.Play(SoundCue::ArrowHit, { 900, 0, 0 });
    sounds.Play(SoundCue::ArrowHit, { 100, 0, 0 });
    sounds.Play(SoundCue::ArrowFall, { 500, 0, 0 });
    const auto frame = sounds.Advance(0.016, {});
    POE_CHECK(frame.started.size() == std::size_t{ 2 });
    POE_CHECK(frame.started[0].cue == SoundCue::ArrowHit && frame.started[0].at.x == 100.0f);
    POE_CHECK(frame.started[1].cue == SoundCue::ArrowFall);
    // 간격이 지나기 전의 같은 소리는 버리고, 지난 뒤에는 다시 난다.
    sounds.Play(SoundCue::ArrowHit, {});
    POE_CHECK(sounds.Advance(0.016, {}).started.empty());
    POE_CHECK(sounds.Advance(0.10, {}).started.empty());
    sounds.Play(SoundCue::ArrowHit, {});
    POE_CHECK(sounds.Advance(0.016, {}).started.size() == std::size_t{ 1 });
}

POE_TEST("SoundScheduler_LoopFollowsTheNearestAndStopsWhenNotHeld")
{
    SoundScheduler sounds;
    sounds.Hold(SoundCue::GroundCold, { { 500, 0, 0 }, 1.0f });
    sounds.Hold(SoundCue::GroundCold, { { 50, 0, 0 }, 0.5f });
    sounds.Hold(SoundCue::IdleFire, { { 700, 0, 0 } });
    const auto frame = sounds.Advance(0.016, {});
    POE_CHECK(frame.held[At(SoundCue::GroundCold)] && frame.held[At(SoundCue::GroundCold)]->at.x == 50.0f);
    // 크기도 가까운 쪽의 것을 따른다.
    POE_CHECK(frame.held[At(SoundCue::GroundCold)]->volume == 0.5f);
    POE_CHECK(frame.held[At(SoundCue::IdleFire)]->volume == 1.0f);
    POE_CHECK(frame.held[At(SoundCue::IdleFire)] && !frame.held[At(SoundCue::GroundFire)]);
    POE_CHECK(!sounds.Advance(0.016, {}).held[At(SoundCue::GroundCold)].has_value());
}

// 한 번 재생으로 시작한 반복음은 아무도 멈추지 않아 끝없이 이어진다.
POE_TEST("SoundScheduler_LoopsAreOnlyHeldAndOthersOnlyPlayed")
{
    SoundScheduler sounds;
    sounds.Play(SoundCue::GroundFire, {});
    sounds.Hold(SoundCue::CastFire, {});
    const auto frame = sounds.Advance(0.016, {});
    POE_CHECK(frame.started.empty());
    POE_CHECK(!frame.held[At(SoundCue::CastFire)]);
}

POE_TEST("SoundScheduler_BoundsAndForgetsWaitingSounds")
{
    SoundScheduler sounds;
    for (std::size_t i = 0; i < 2 * SoundScheduler::kMaxPending; ++i) sounds.Play(i % 2 ? SoundCue::Beam : SoundCue::HailHit, {}, 1.0);
    POE_CHECK(sounds.Advance(2.0, {}).started.size() == std::size_t{ 2 });
    sounds.Play(SoundCue::Snap, {}, 1.0);
    sounds.Clear();
    POE_CHECK(sounds.Advance(2.0, {}).started.empty());
}
