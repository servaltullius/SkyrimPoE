#include "test_harness.h"

#include "core/Config.h"
#include "core/HitImpact.h"
#include "core/UserSettings.h"

#include <algorithm>
#include <cmath>
#include <limits>

using namespace SkyrimPoE::Core;

namespace
{
    constexpr float kFrame = 1.0f / 60.0f;

    constexpr float kSeen = 0.1f;  // 이보다 작게 남은 꺾임은 눈에 띄지 않는다

    float Size(const HitJolt& jolt) { return std::hypot(jolt.X(), jolt.Y()); }
}

POE_TEST("A hit pushes the body away once and it settles without swinging back (decision 581)")
{
    HitJolt jolt;
    POE_CHECK(!jolt.Moving());
    jolt.Kick(0.6f, 0.8f, 1.0f);
    POE_CHECK(jolt.Moving() && Size(jolt) == 0.0f);

    constexpr float kFine = 0.001f;
    float peak = 0.0f, peakAt = 0.0f, still = 0.0f;
    for (float t = kFine; t < 1.0f && jolt.Moving(); t += kFine) {
        jolt.Step(kFine);
        POE_CHECK(jolt.X() >= 0.0f && jolt.Y() >= 0.0f);  // 되튀지 않는다
        if (Size(jolt) > peak) {
            peak = Size(jolt);
            peakAt = t;
        }
        if (Size(jolt) > kSeen) still = t;
    }
    POE_CHECK(!jolt.Moving());
    POE_CHECK_NEAR(peak, 1.0, 0.01);
    POE_CHECK_NEAR(peakAt, HitJolt::kPeakSec, 0.003);
    POE_CHECK_NEAR(jolt.X() / jolt.Y(), 0.75, 0.01);
    POE_CHECK(still > 0.3f && still < 0.45f);
}

POE_TEST("The jolt does not depend on the frame rate")
{
    const auto after = [](int steps, float seconds) {
        HitJolt jolt;
        jolt.Kick(1.0f, 0.0f, 0.8f);
        for (int i = 0; i < steps; ++i) jolt.Step(seconds / static_cast<float>(steps));
        return jolt.X();
    };
    for (const float seconds : { 0.03f, 0.1f, 0.2f }) POE_CHECK_NEAR(after(1, seconds), after(24, seconds), 1e-4);
}

POE_TEST("The head and the arms stay behind the chest and then swing past it (decision 581)")
{
    HitBend bend;
    POE_CHECK(!bend.Moving() && bend.LagX() == 0.0f);
    bend.Kick(1.0f, 0.0f, 1.0f);
    constexpr float kFine = 0.001f;
    float behind = 0.0f, past = 0.0f, behindAt = 0.0f, pastAt = 0.0f, chest = 0.0f, still = 0.0f;
    for (float t = kFine; t < 1.5f && bend.Moving(); t += kFine) {
        bend.Step(kFine);
        chest = std::max(chest, bend.Chest().X());
        if (bend.LagX() < behind) { behind = bend.LagX(); behindAt = t; }
        if (bend.LagX() > past) { past = bend.LagX(); pastAt = t; }
        if (std::max(bend.Chest().X(), bend.Chest().X() + bend.LagX()) > kSeen) still = t;
    }
    POE_CHECK_NEAR(chest, 1.0, 0.01);
    POE_CHECK(behind < -0.3f && past > 0.3f);
    POE_CHECK(behindAt < HitJolt::kPeakSec && pastAt > HitBend::kFollowSec);
    POE_CHECK(still < 0.95f && !bend.Moving());

    HitBend whirl;  // 회오리처럼 연달아 맞아도 머리와 팔이 멀리 가지 않는다
    for (int frame = 0; frame < 120; ++frame) {
        if (frame % 2 == 0) whirl.Kick(1.0f, 0.0f, 1.0f);
        whirl.Step(kFrame);
        POE_CHECK(std::abs(whirl.LagX()) <= HitJolt::kMost + 1e-4f);
    }
}

POE_TEST("A body thrown back by a blast is still getting up when the fire clears (decision 593)")
{
    constexpr float kFireSec = 0.6f, kFine = 0.001f;
    const auto lean = [](bool blast, float seconds) {
        HitBend bend;
        bend.Kick(1.0f, 0.0f, 1.0f, blast);
        for (float t = 0.0f; t < seconds; t += kFine) bend.Step(kFine);
        return bend.Chest().X();
    };
    POE_CHECK(lean(false, kFireSec) < 0.1f);
    POE_CHECK(lean(true, kFireSec) > 0.75f);
    POE_CHECK(lean(true, 2.0f) < 0.1f);

    HitBend bend;  // 폭발 뒤에 맞은 여느 타격은 다시 빠르게 돌아온다
    bend.Kick(1.0f, 0.0f, 1.0f, true);
    for (float t = 0.0f; t < 0.2f; t += kFine) bend.Step(kFine);
    bend.Kick(1.0f, 0.0f, 0.5f);
    for (float t = 0.0f; t < 0.6f; t += kFine) bend.Step(kFine);
    POE_CHECK(bend.Chest().X() < 0.1f);
}

POE_TEST("Fast hits keep the body moving within the limit")
{
    HitJolt jolt;
    float most = 0.0f;
    int moving = 0;
    for (int frame = 0; frame < 120; ++frame) {
        if (frame % 2 == 0) jolt.Kick(1.0f, 0.0f, 1.0f);  // 회오리처럼 거의 매 갱신 맞는다
        jolt.Step(kFrame);
        most = std::max(most, Size(jolt));
        moving += jolt.Moving();
    }
    POE_CHECK(moving == 120);
    POE_CHECK(most <= HitJolt::kMost + 1e-4f);

    HitJolt flurry;
    int pushes = 0;
    float before = 0.0f;
    bool rising = false;
    for (int frame = 0; frame < 60; ++frame) {
        if (frame % 8 == 0) flurry.Kick(1.0f, 0.0f, 0.6f);  // 내장 적출의 간격. 타격마다 따로 밀린다
        flurry.Step(kFrame);
        const bool up = flurry.X() > before;
        pushes += up && !rising;
        rising = up;
        before = flurry.X();
    }
    POE_CHECK(pushes == 8);
}

POE_TEST("Bad input leaves the body where it is")
{
    constexpr float nan = std::numeric_limits<float>::quiet_NaN();
    HitJolt jolt;
    jolt.Kick(nan, 0.0f, 1.0f);
    jolt.Kick(1.0f, 0.0f, nan);
    jolt.Kick(1.0f, 0.0f, 0.0f);
    jolt.Kick(1.0f, 0.0f, -1.0f);
    POE_CHECK(!jolt.Moving());
    jolt.Kick(1.0f, 0.0f, 1.0f);
    jolt.Step(nan);
    jolt.Step(-1.0f);
    POE_CHECK(jolt.X() == 0.0f && jolt.Moving());
}

POE_TEST("Even a light hit shows and a tenth of the life is the strongest push")
{
    POE_CHECK(JoltStrength(0.0) == 0.0f && JoltStrength(-1.0) == 0.0f);
    POE_CHECK(JoltStrength(std::numeric_limits<double>::quiet_NaN()) == 0.0f);
    POE_CHECK(JoltStrength(0.001) >= 0.6f);
    POE_CHECK(JoltStrength(0.05) > JoltStrength(0.01));
    POE_CHECK_NEAR(JoltStrength(0.10), 1.0, 1e-6);
    POE_CHECK_NEAR(JoltStrength(5.0), 1.0, 1e-6);
}

POE_TEST("Every hit leaves a mark that fits its damage and the body")
{
    using enum HitMark;
    for (const auto type : { DamageType::Physical, DamageType::Fire, DamageType::Cold, DamageType::Lightning, DamageType::Chaos }) {
        for (const bool physical : { false, true }) {
            for (const bool bleeds : { false, true }) {
                for (const bool blunt : { false, true }) {
                    const auto marks = MarksFor(type, physical, bleeds, blunt);
                    POE_CHECK(marks.body || marks.element);
                    POE_CHECK(marks.element.has_value() == (type != DamageType::Physical));
                    const bool blood = marks.body == Cut || marks.body == Crush;
                    POE_CHECK(blood == (physical && bleeds));
                }
            }
        }
    }
    POE_CHECK((MarksFor(DamageType::Physical, true, true, false) == HitMarks{ .body = Cut }));
    POE_CHECK((MarksFor(DamageType::Physical, true, true, true) == HitMarks{ .body = Crush }));
    POE_CHECK((MarksFor(DamageType::Physical, true, false, true) == HitMarks{ .body = Hard }));
    POE_CHECK((MarksFor(DamageType::Lightning, true, true, false) == HitMarks{ .body = Cut, .element = Lightning }));
    POE_CHECK((MarksFor(DamageType::Cold, true, false, false) == HitMarks{ .element = Cold }));
    POE_CHECK((MarksFor(DamageType::Fire, false, true, false) == HitMarks{ .element = Fire }));
    POE_CHECK(MarkScale(0.0) == 0.0f && MarkScale(std::numeric_limits<double>::quiet_NaN()) == 0.0f);
    POE_CHECK(MarkScale(0.001) >= 0.85f && MarkScale(0.05) > MarkScale(0.01));
    POE_CHECK_NEAR(MarkScale(3.0), 1.2, 1e-6);
}

POE_TEST("Hit impact settings read the INI and the user file")
{
    const auto defaults = LoadConfigFromString("").config;
    POE_CHECK(defaults.hitImpact && defaults.hitJolt);
    const auto off = LoadConfigFromString("[Reactions]\nSkillHitImpact = false\nSkillHitJolt = false\n");
    POE_CHECK(off.warnings.empty() && !off.config.hitImpact && !off.config.hitJolt);
    const auto start = DefaultUserSettings(off.config);
    POE_CHECK(!start.hitImpact && !start.hitJolt);
    const auto bad = LoadConfigFromString("[Reactions]\nSkillHitImpact = maybe\n");
    POE_CHECK(bad.warnings.size() == 1 && bad.config.hitImpact);

    const auto user = ParseUserSettings(R"({"version":1,"combat":{"hitImpact":false,"hitJolt":3}})", DefaultUserSettings(defaults));
    POE_CHECK(!user.settings.hitImpact && user.settings.hitJolt && user.warnings.size() == 1);
}
