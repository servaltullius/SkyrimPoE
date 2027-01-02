#pragma once

#include "core/SoundCues.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

// 켜 두는 버프(정신력 젬)를 켰을 때와 버프가 일할 때 화면에 보이는 것. 피해나 효과와 무관한 연출이다.
namespace SkyrimPoE::Core
{
    // 모델이 다 사라질 때까지의 시간. 모델과 같아야 한다(tools/vfx/build_vfx_nifs.py --check).
    inline constexpr float kAuraOnSec = 1.3f;
    inline constexpr float kMetaFlashSec = 0.45f;
    inline constexpr float kIronNovaSec = 2.4f;
    inline constexpr float kArcticBurstSec = 1.0f;
    inline constexpr float kRenewalSec = 1.5f;
    inline constexpr float kBannerPlantSec = 1.4f;
    inline constexpr float kMarkBurstSec = 0.8f;
    inline constexpr float kOfferingRaiseSec = 1.2f;
    inline constexpr float kOfferingBreakSec = 1.3f;
    inline constexpr float kTailwindSec = 1.2f;
    inline constexpr float kFragmentShotSec = 0.7f;
    inline constexpr float kFragmentShatterSec = 0.9f;
    // 새 스킬(결정 581)
    inline constexpr float kEviscerateSec = 0.6f;
    inline constexpr float kEngageRiposteSec = 1.1f;
    inline constexpr float kSandBurstSec = 1.3f;
    inline constexpr float kShockAweSec = 0.9f;
    inline constexpr float kRendDashSec = 1.1f;
    inline constexpr float kHeraldBloodSec = 1.6f;
    inline constexpr float kSmokeScreenSec = 1.9f;
    inline constexpr float kEclipseOnSec = 2.0f;
    inline constexpr float kDaggerDashSec = 0.7f;
    inline constexpr float kLeapLaunchSec = 0.9f;
    inline constexpr float kLeapLandSec = 2.4f;
    inline constexpr float kIntimidateSec = 1.2f;
    inline constexpr float kBarrageReadySec = 0.6f;
    inline constexpr float kGasBurstSec = 1.5f;
    inline constexpr float kSnipeReadySec = 0.6f;
    inline constexpr float kSnipeBurstSec = 0.9f;
    inline constexpr float kIceMarkBurstSec = 1.0f;
    inline constexpr float kFrostPulseSec = 0.85f;
    inline constexpr float kFrostBombBurstSec = 2.6f;
    inline constexpr float kCurseHitSec = 0.9f;
    inline constexpr float kWindDanceSec = 1.0f;
    inline constexpr float kGhostDanceSec = 1.4f;
    inline constexpr float kFrostBurstSec = 1.6f;
    inline constexpr float kFrostCrustSec = 1.5f;
    inline constexpr float kIceRubbleSec = 2.0f;
    inline constexpr float kDartPuffSec = 0.7f;
    inline constexpr float kWallBreakSec = 1.9f;
    inline constexpr float kArcHitSec = 1.3f;
    inline constexpr float kCometBurstSec = 2.8f;
    inline constexpr float kRendBladesSec = 1.3f;
    inline constexpr float kRendCrackSec = 1.5f;
    inline constexpr float kEarthBurstSec = 1.7f;
    inline constexpr float kShockRingSec = 0.8f;
    inline constexpr float kFireCrySec = 1.3f;
    inline constexpr float kFireStreakSec = 0.45f;
    inline constexpr float kBreakerHitSec = 0.9f;
    inline constexpr float kArmourShatterSec = 1.1f;
    inline constexpr float kEvisOpenSec = 0.6f;
    inline constexpr float kEvisMarkSec = 1.0f;
    inline constexpr float kEvisGlintSec = 0.24f;
    inline constexpr float kEvisFinishSec = 1.2f;
    inline constexpr float kEvisPoolSec = 5.0f;
    inline constexpr float kEvisGoreSec = 0.7f;
    inline constexpr float kEvisBloomSec = 1.4f;
    inline constexpr float kEvisDashSec = 0.2f;
    inline constexpr float kEvisGhostSec = 0.36f;
    inline constexpr float kEvisBurstSec = 0.8f;
    inline constexpr float kEvisDustSec = 1.1f;
    inline constexpr float kEvisStepSec = 0.9f;
    inline constexpr float kKnifeHitSec = 0.45f;
    inline constexpr float kHitMarkSec = 0.6f;
    inline constexpr float kFireballBurstSec = 1.0f;
    inline constexpr float kBlastLightSec = 0.8f;
    // 폭발이 비추는 빛이 age초 뒤에 얼마나 남았는가(1에서 0). 불덩이가 흰 동안은 그대로 밝고, 연기가 불을 덮는 만큼 식는다.
    [[nodiscard]] inline float BlastLightLeft(float age)
    {
        constexpr float kHoldSec = 0.18f;
        if (!(age < kBlastLightSec)) return 0.0f;
        const float left = std::min(1.0f, (kBlastLightSec - age) / (kBlastLightSec - kHoldSec));
        // 끝까지 완만하게 0으로 간다. 세기가 0.2만 남은 채 꺼져도 밤에는 스위치를 내린 것처럼 보인다.
        return std::pow(left, 1.15f);
    }
    inline constexpr float kFireballHandSec = 1.1f;
    inline constexpr float kFireballFeetSec = 1.0f;
    inline constexpr float kFireboltHitSec = 0.8f;
    inline constexpr float kFireballFizzleSec = 0.9f;
    inline constexpr float kCometSurgeSec = 1.1f;
    inline constexpr float kCometHandSec = 0.8f;
    inline constexpr float kFireballTrail = 168.0f;  // 화염구 꼬리의 길이. 모델은 꼬리를 접어 두고 날아간 만큼 편다.
    inline constexpr float kFireballBody = 80.0f;    // 머리 뒤의 불길은 이만큼 날면 다 펴진다.
    inline constexpr float kKnifeThrowSec = 0.3f;
    inline constexpr float kShadowBurstSec = 0.9f;
    inline constexpr float kShadeRiseSec = 0.9f;
    inline constexpr float kShadeDashSec = 0.5f;
    inline constexpr float kWeaponCutSec = 0.3f;
    inline constexpr float kSpendSec = 0.7f;
    inline constexpr float kGloryReadySec = 1.5f;
    inline constexpr float kShadowSlashSec = 0.75f;
    inline constexpr float kEchoSlashSec = 0.9f;
    inline constexpr float kAvatarRiseSec = 1.5f;
    inline constexpr float kWhisperLinkSec = 0.5f;
    inline constexpr float kMirageShotSec = 0.7f;
    inline constexpr float kFrostNockSec = 0.8f;
    inline constexpr float kWolfRiseSec = 1.0f;
    inline constexpr float kArrowStreakSec = 0.35f;
    inline constexpr float kBoltStreakSec = 0.4f;
    inline constexpr float kBoltLaunchSec = 0.55f;
    inline constexpr float kIcePuffSec = 0.9f;
    inline constexpr float kOilSplashSec = 0.9f;

    // 서 있는 동안 반복되는 모델은 처음과 끝의 움직임을 스스로 낼 수 없다. 놓는 자리와 크기로 낸다.
    // 꽂히기 전 깃대의 높이. 점점 빨라져 땅에 박힌다. 박히는 순간에 충격 모델과 소리가 가장 세고 화면이 흔들린다.
    inline constexpr double kBannerLandSec = 0.10;
    [[nodiscard]] inline float BannerDrop(double elapsed) noexcept
    {
        constexpr double kFrom = 70.0;
        const double t = std::clamp(elapsed / kBannerLandSec, 0.0, 1.0);
        return static_cast<float>(kFrom * (1.0 - t * t));
    }
    // 시간이 다한 깃대가 땅으로 꺼진 깊이. 끝에는 깃대가 다 묻힌다.
    inline constexpr double kBannerLeaveSec = 0.45;
    [[nodiscard]] inline float BannerSunk(double remaining) noexcept
    {
        constexpr double kTall = 205.0;
        const double t = 1.0 - std::clamp(remaining / kBannerLeaveSec, 0.0, 1.0);
        return static_cast<float>(kTall * t * t);
    }
    // 다 솟기 전 말뚝이 땅에 묻힌 깊이. 튀어나와 느려지며 멈춘다. 깊이는 가장 긴 말뚝의 길이다.
    inline constexpr double kOfferingRiseSec = 0.16;
    [[nodiscard]] inline float OfferingBuried(double elapsed) noexcept
    {
        constexpr double kLongest = 170.0;
        const double left = 1.0 - std::clamp(elapsed / kOfferingRiseSec, 0.0, 1.0);
        return static_cast<float>(kLongest * left * left);
    }
    // 징표는 크게 나타나 조여들고, 시간이 다하면 오그라들어 사라진다.
    [[nodiscard]] inline float MarkScale(double elapsed, double remaining) noexcept
    {
        constexpr double kClosing = 0.22, kLeaving = 0.18, kWide = 0.9;
        const double left = 1.0 - std::clamp(elapsed / kClosing, 0.0, 1.0);
        return static_cast<float>((1.0 + kWide * left * left) * std::clamp(remaining / kLeaving, 0.0, 1.0));
    }
    // 소모되는 징표가 내려오기 시작하는 높이. 모델의 값이고, 떠 있던 자리에 맞추는 배율을 이것으로 구한다.
    inline constexpr float kMarkFall = 84.0f;
    [[nodiscard]] inline float MarkBurstScale(float hungAbove) noexcept { return std::clamp(hungAbove / kMarkFall, 0.6f, 2.4f); }

    // 켤 때의 색과 소리. 순서는 SoundCue의 Aura*, 런타임의 모델 목록과 같다.
    enum class AuraTint : std::uint8_t { Silver, Blue, Cold, Fire, Lightning, Green, Plague, Gold, Elemental, Blood, Count };

    // 핏빛은 제 켜는 소리가 없다. 피가 터지는 소리를 함께 쓴다.
    [[nodiscard]] constexpr SoundCue AuraCue(AuraTint tint) noexcept
    {
        return tint == AuraTint::Blood ? SoundCue::BloodBurst
            : static_cast<SoundCue>(static_cast<std::size_t>(SoundCue::AuraSilver) + static_cast<std::size_t>(tint));
    }

    [[nodiscard]] constexpr std::optional<AuraTint> AuraTintOf(std::string_view gemId) noexcept
    {
        constexpr std::array kTints = std::to_array<std::pair<std::string_view, AuraTint>>({
            { "gem.IronWard", AuraTint::Silver }, { "gem.ChargeRegulation", AuraTint::Silver },
            { "gem.Archmage", AuraTint::Blue }, { "gem.CastOnCriticalStrike", AuraTint::Blue },
            { "gem.ArcticArmour", AuraTint::Cold }, { "gem.HeraldOfIce", AuraTint::Cold },
            { "gem.HeraldOfAsh", AuraTint::Fire }, { "gem.HeraldOfThunder", AuraTint::Lightning },
            { "gem.CombatFrenzy", AuraTint::Green }, { "gem.HeraldOfPlague", AuraTint::Plague },
            { "gem.TimeOfNeed", AuraTint::Gold }, { "gem.WarBanner", AuraTint::Gold }, { "gem.CastOnElementalAilment", AuraTint::Elemental },
            { "gem.WindDancer", AuraTint::Green }, { "gem.ProjectedMirage", AuraTint::Green },
            { "gem.GhostDance", AuraTint::Blue }, { "gem.ManaRemnants", AuraTint::Blue }, { "gem.Convalescence", AuraTint::Blue },
            { "gem.SiphonElements", AuraTint::Elemental }, { "gem.ElementalConflux", AuraTint::Elemental },
            { "gem.RavenousSwarm", AuraTint::Plague }, { "gem.Blasphemy", AuraTint::Plague }, { "gem.WitheringPresence", AuraTint::Plague },
            { "gem.ScavengedPlating", AuraTint::Silver }, { "gem.OverwhelmingPresence", AuraTint::Gold },
            { "gem.DefianceBanner", AuraTint::Gold }, { "gem.DreadBanner", AuraTint::Plague },
            { "gem.MagmaBarrier", AuraTint::Fire }, { "gem.SkeletalStormMage", AuraTint::Lightning },
            { "gem.HeraldOfBlood", AuraTint::Blood }, { "gem.Berserk", AuraTint::Blood }, { "gem.EternalRage", AuraTint::Blood },
            { "gem.GrimBargain", AuraTint::Blood },
        });
        for (const auto& [id, tint] : kTints) {
            if (id == gemId) return tint;
        }
        return std::nullopt;
    }

    // 몸을 도는 파편 묶음의 수. 조금이라도 모이면 하나, 가득 차면 셋이다.
    inline constexpr int kShardSets = 3;

    // 묶음마다의 자리. 늘 때마다 아래로, 그다음 바깥으로 넓어져 개수를 세지 않아도 얼마나 찼는지 보인다.
    // 눈높이까지 올리지 않는다. 1인칭에서 앞을 가린다.
    struct ShardPlace
    {
        float scale{};
        float lift{};  // 발밑에서 잰 높이
        float yaw{};
    };
    inline constexpr std::array<ShardPlace, kShardSets> kShardPlaces{ { { 1.0f, 0.0f, 0.0f }, { 0.92f, -14.0f, 2.1f }, { 1.3f, -26.0f, 4.2f } } };
    [[nodiscard]] inline int ShardSetsFor(double held, double most) noexcept
    {
        if (!(held > 0.0) || !(most > 0.0)) return 0;
        return static_cast<int>(std::clamp(std::ceil(held / most * kShardSets - 1e-6), 1.0, static_cast<double>(kShardSets)));
    }

    // 방출할 때 이만큼 차 있으면 센 소리를 낸다.
    [[nodiscard]] inline bool IsStrongRelease(double held, double most) noexcept { return most > 0.0 && held >= 0.8 * most; }

    struct LitBuff
    {
        std::uint64_t instanceId{};
        AuraTint tint{};
    };

    // 새로 켜진 버프를 가려 하나씩 보여 준다. 세이브를 불러왔을 때 이미 켜져 있던 버프는 보여 주지 않는다.
    class BuffSwitchWatch
    {
    public:
        static constexpr double kQuietSec = 2.0;  // 불러온 뒤 장비와 스탯이 자리 잡는 동안
        static constexpr double kApartSec = 0.3;  // 한꺼번에 켠 버프 사이의 간격

        // lit은 지금 켜져 있는 버프 전부다. 바뀌었을 때만 불러도 된다.
        void Observe(std::vector<LitBuff> lit)
        {
            if (quietSec_ <= 0.0) {
                for (const auto& buff : lit) {
                    const auto same = [&](const LitBuff& other) { return other.instanceId == buff.instanceId; };
                    // 같은 색은 한 번만 보인다. 두 번 겹쳐도 더 알 수 있는 것이 없다.
                    if (std::ranges::none_of(lit_, same) && std::ranges::find(waiting_, buff.tint) == waiting_.end()) {
                        waiting_.push_back(buff.tint);
                    }
                }
            }
            lit_ = std::move(lit);
        }

        // 게임 시간을 보내고, 지금 보여 줄 것이 있으면 돌려준다.
        [[nodiscard]] std::optional<AuraTint> Advance(double seconds)
        {
            quietSec_ = std::max(0.0, quietSec_ - seconds);
            apartSec_ = std::max(0.0, apartSec_ - seconds);
            if (waiting_.empty() || apartSec_ > 0.0) return std::nullopt;
            const auto next = waiting_.front();
            waiting_.erase(waiting_.begin());
            apartSec_ = kApartSec;
            return next;
        }

        void Reset() { *this = {}; }

    private:
        std::vector<LitBuff> lit_;
        std::vector<AuraTint> waiting_;
        double quietSec_ = kQuietSec;
        double apartSec_ = 0.0;
    };
}
