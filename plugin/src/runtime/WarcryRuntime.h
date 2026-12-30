#pragma once

#include "core/Warcries.h"

namespace SkyrimPoE::Core { class StatEngine; struct StatSnapshot; }

namespace SkyrimPoE::Runtime::WarcryRuntime
{
    void Initialize(Core::StatEngine* engine, const Core::DataPack* pack, const Core::Config* config);
    void Reset();
    void Tick(double dt);
    struct View
    {
        unsigned remaining{}, enemies{};
        double seconds{};  // 적에게 남은 가장 긴 효과. 강화만 남았으면 0.
    };
    [[nodiscard]] View GetView(bool infernal);
    [[nodiscard]] std::string WhyNotReady(std::uint8_t slot, const Core::StatSnapshot& stats);
    [[nodiscard]] bool CanBypassCooldown(const Core::StatSnapshot& stats, std::uint8_t slot);
    [[nodiscard]] std::string Use(std::uint8_t slot, const Core::StatSnapshot& stats, bool bypassCooldown = false);

    // 타격 훅과 사망 사건에서도 호출한다. 게임 상태를 바꾸는 일은 주 갱신으로 미룬다.
    [[nodiscard]] Core::WarcryEmpowerment TakeAttack(bool melee, std::uint64_t generation);
    [[nodiscard]] bool IsLinkActive(std::uint64_t generation) noexcept;
    void OnChaosDamage(RE::Actor* target, double chaosLossSkyrim, std::uint64_t generation);
    void OnDeath(RE::Actor* actor, std::uint64_t generation);
}
