#pragma once

#include "core/PowerSkills.h"
#include "core/ColdBow.h"
#include "core/Types.h"
#include "runtime/PassiveRuntime.h"

#include <array>
#include <cstdint>
#include <string>

namespace SkyrimPoE::Core
{
    namespace Retinue { struct PredatorMark; }
    class DataPack;
    class StatEngine;
    struct StatSnapshot;
}

// 세 종류의 깃발, 저격수의 징표, 영혼 공물, 순풍의 상태를 가진다(결정 549). 능력치에 거는 값은 갱신마다 StatEngine에 넘긴다.
// 사건 함수(On*)는 어느 스레드에서나 부를 수 있고, 나머지는 주 갱신 스레드에서만 부른다.
namespace SkyrimPoE::Runtime::SkillBuffRuntime
{
    void Initialize(Core::StatEngine* engine, const Core::DataPack* pack);
    void Reset();
    void Tick(double dt);
    void ObserveAllyBuffs(Core::AllyObservations& obs);

    void OnHit(const PassiveRuntime::HitReport& hit);
    void OnIncomingHit(const Core::StatSnapshot& stats, RE::FormID attacker, std::uint64_t generation);
    // 플레이어가 처치 보상의 자격이 있는 적을 죽였을 때 부른다.
    void OnKill(std::uint64_t generation);
    void OnShroud(const Core::StatSnapshot& stats, std::uint64_t generation);
    void OnWarcry(std::uint64_t generation);

    // 이 적의 징표가 치명타 피해 보너스에 더하는 값. 징표가 없으면 0.
    void OnPredatorMark(const Core::Retinue::PredatorMark& mark, const Core::StatSnapshot& stats,
        std::uint64_t generation);
    [[nodiscard]] bool TriggerMark(RE::Actor* target, const Core::GemInstance& child, const Core::StatSnapshot& stats,
        std::uint64_t generation);
    [[nodiscard]] bool IsMarked(RE::FormID actor);
    [[nodiscard]] Core::FreezeMarkHit BeforeFreeze(RE::FormID actor);
    void OnFreeze(RE::Actor* target, Core::FreezeMarkHit hit, std::uint64_t generation);
    [[nodiscard]] double MarkCritBonusPct(RE::FormID actor);
    // 깃발의 범위 안에 있는 동료의 공격 피해 배율. 깃발이 없거나 밖이면 1.
    // Virtual minions use their own position within the player's cell.
    [[nodiscard]] Core::BannerBuff AllyBannerBuff(RE::Actor* ally, const Core::StatSnapshot& stats,
        const RE::NiPoint3* at = nullptr);
    [[nodiscard]] double AllyBannerDefences(RE::Actor* ally, const Core::StatSnapshot& stats);
    [[nodiscard]] double AllyBannerFactor(RE::Actor* ally, const Core::StatSnapshot& stats);

    // 포효 키를 누를 때마다 부르는 가벼운 확인. 쓸 수 있으면 빈 문자열이고, 아니면 알림에 쓸 까닭이다.
    [[nodiscard]] std::string WhyNotReady(Core::PowerKind kind, std::uint8_t slot, const Core::StatSnapshot& stats);
    // 실행한다. 비용과 재사용 대기는 부르는 쪽이 성공한 뒤에 낸다. 실패하면 까닭을 돌려준다.
    [[nodiscard]] std::string Use(Core::PowerKind kind, std::uint8_t slot, const Core::StatSnapshot& stats,
        const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir);

    struct BannerView
    {
        std::uint64_t gem{};
        double seconds{}, radius{};
        bool inside{};
        double lingerSeconds{};
    };

    struct View
    {
        std::uint8_t tailwind = 0;
        std::uint64_t bannerGem = 0;
        double bannerSeconds = 0.0;
        double bannerRadius = 0.0;
        bool insideBanner = false;
        double bannerLingerSeconds = 0.0;
        std::uint64_t offeringGem = 0;
        double offeringSeconds = 0.0;
        RE::FormID offeringMinion = 0;
        std::vector<Core::MarkState::Mark> marks;
        double coldSeconds{}, coldGainPct{};
        std::array<BannerView, Core::kBannerIds.size()> banners{};
        [[nodiscard]] BannerView BannerFor(std::uint64_t gem) const noexcept
        {
            for (const auto& banner : banners) if (banner.gem == gem) return banner;
            return {};
        }
    };
    [[nodiscard]] View GetView();
}
