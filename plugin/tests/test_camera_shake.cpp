#include "test_harness.h"

#include "core/CameraShake.h"
#include "core/Config.h"

#include <array>
#include <limits>

using namespace SkyrimPoE::Core;

namespace
{
    constexpr std::array kAllShakes{ ShakeKind::IceNova, ShakeKind::CrossbowShot, ShakeKind::Aftershock,
        ShakeKind::BannerPlant };
}

POE_TEST("A camera shake is short, and a scale of zero turns every one off (decision 522)")
{
    for (const auto kind : kAllShakes) {
        const auto full = NextShake(kind, 1.0, 100.0f, {});
        POE_CHECK(full && full->seconds >= 0.05f && full->seconds <= 0.2f);
        POE_CHECK(!NextShake(kind, 0.0, 100.0f, {}));
        const auto half = NextShake(kind, 0.5, 100.0f, {});
        POE_CHECK(full && half);
        if (!full || !half) continue;
        POE_CHECK_NEAR(half->strength, full->strength * 0.5f, 1e-6);
        POE_CHECK_NEAR(half->seconds, full->seconds, 1e-6);
        const auto loudest = NextShake(kind, 2.0, 100.0f, {});
        POE_CHECK(loudest && loudest->strength <= 1.0f);
    }
}

POE_TEST("No skill shakes the camera as hard as a vanilla explosion, and repeated shots shake it least (decision 522)")
{
    // 기본 게임 화염구의 폭발(반경 240)이 끝까지 흔드는 세기. 이만큼 흔들자 사용자가 과하다고 했다(2026-12-29).
    constexpr float kVanillaExplosion = 0.24f;
    for (const auto kind : kAllShakes) {
        POE_CHECK(VisibleShake(ShakeOf(kind)) < kVanillaExplosion / 2.0f);
        if (kind != ShakeKind::CrossbowShot) {
            POE_CHECK(VisibleShake(ShakeOf(ShakeKind::CrossbowShot)) < VisibleShake(ShakeOf(kind)));
        }
    }
}

POE_TEST("A camera shake fades with distance and is skipped where it cannot be felt (decision 522)")
{
    POE_CHECK_NEAR(ShakeAtDistance(0.6f, 1200.0f), 0.6f, 1e-5);
    POE_CHECK_NEAR(ShakeAtDistance(0.6f, 1950.0f), 0.3f, 1e-5);
    POE_CHECK_NEAR(ShakeAtDistance(0.6f, 2700.0f), 0.0f, 1e-5);
    POE_CHECK_NEAR(ShakeAtDistance(0.05f, 300.0f), 0.05f, 1e-6);  // 안쪽 거리는 300보다 짧아지지 않는다
    POE_CHECK(NextShake(ShakeKind::IceNova, 1.0, 700.0f, {}).has_value());
    POE_CHECK(!NextShake(ShakeKind::IceNova, 1.0, 1000.0f, {}));
    POE_CHECK(!NextShake(ShakeKind::IceNova, 1.0, std::numeric_limits<float>::quiet_NaN(), {}));
}

POE_TEST("A new camera shake never cuts a stronger one short (decision 522)")
{
    // 게임이 건 긴 흔들림이 이어지는 동안에는 걸지 않고, 거의 끝났으면 건다.
    POE_CHECK(!NextShake(ShakeKind::IceNova, 1.0, 100.0f, { 1.0f, 1.0f }));
    POE_CHECK(NextShake(ShakeKind::IceNova, 1.0, 100.0f, { 1.0f, 0.02f }).has_value());
    // 여진 도중의 석궁은 여진을 끊지 않는다. 다 끝난 흔들림의 세기는 엔진에 남아 있어도 없는 것으로 본다.
    POE_CHECK(!NextShake(ShakeKind::CrossbowShot, 1.0, 100.0f, ShakeOf(ShakeKind::Aftershock)));
    POE_CHECK(NextShake(ShakeKind::CrossbowShot, 1.0, 100.0f, { 1.0f, 0.0f }).has_value());
    POE_CHECK(NextShake(ShakeKind::CrossbowShot, 1.0, 100.0f, { 1.0f, -0.01f }).has_value());
    // 한 순간에 여러 번 불려도 한 번만 건다. 멀리서 줄어든 것보다 가까운 것이 세면 가까운 것으로 바꾼다.
    const auto first = NextShake(ShakeKind::IceNova, 1.0, 100.0f, {});
    POE_CHECK(first && !NextShake(ShakeKind::IceNova, 1.0, 100.0f, *first));
    const CameraShake faded{ ShakeAtDistance(0.2f, 700.0f), 0.1f };
    POE_CHECK(NextShake(ShakeKind::IceNova, 1.0, 100.0f, faded).has_value());
}

POE_TEST("Camera INI section reads ShakeScale and rejects out-of-range values (decision 522)")
{
    POE_CHECK_NEAR(LoadConfigFromString("").config.cameraShakeScale, 1.0, 1e-12);
    for (const auto& [text, value] : { std::pair{ "0", 0.0 }, std::pair{ "0.5", 0.5 }, std::pair{ "2.0", 2.0 } }) {
        const auto parsed = LoadConfigFromString(std::string("[Camera]\nShakeScale = ") + text + "\n");
        POE_CHECK(parsed.warnings.empty());
        POE_CHECK_NEAR(parsed.config.cameraShakeScale, value, 1e-12);
    }
    for (const auto* text : { "-0.1", "2.1", "nan", "off" }) {
        const auto bad = LoadConfigFromString(std::string("[Camera]\nShakeScale = ") + text + "\n");
        POE_CHECK(bad.warnings.size() == 1);
        POE_CHECK_NEAR(bad.config.cameraShakeScale, 1.0, 1e-12);
    }
    POE_CHECK(LoadConfigFromString("[Camera]\nShake = 1\n").warnings.size() == 1);
}
