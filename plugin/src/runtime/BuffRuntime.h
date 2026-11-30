#pragma once

#include "core/Types.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace RE { class Actor; }

namespace SkyrimPoE::Core
{
    class DataPack;
    class StatEngine;
    struct Config;
}

namespace SkyrimPoE::Runtime
{
    // 세대 1 버프(결정 303·306). 피격 훅은 사건을 쌓고, 주 갱신에서 반응을 적용한다.
    class BuffRuntime
    {
    public:
        static constexpr std::string_view kIronWardGemId = "gem.IronWard";

        static void Initialize(Core::StatEngine* statEngine, const Core::DataPack* dataPack, const Core::Config* config);
        static void Tick(double deltaSec, bool gamePaused);
        static void ResetOnRevert();

        // 임의 스레드. 회피·막기와 원거리 분류는 피격 훅에서 끝낸다.
        static void ReportPhysicalMitigated(double poeMitigated);
        static void ReportMeleeHitOnPlayer(RE::Actor* attacker);

        [[nodiscard]] static bool CanReleaseIronWard(std::uint8_t slot);
        // 대리 파워의 시전 큐에서 호출하는 주 갱신 스레드 전용 실행.
        [[nodiscard]] static bool ReleaseIronWard(std::uint8_t slot);

        static void SetTestAllowUnready(bool allow) noexcept;
        [[nodiscard]] static bool AllowsTestUnready() noexcept;

        struct SlotView
        {
            std::string_view gemId;
            bool active = false;
            double storedDamagePoe = 0.0;
            double maxStoredDamagePoe = 0.0;
            std::uint32_t stages = 0;
            std::uint32_t maxStages = 0;
            double nextRecoverySec = 0.0;
            std::uint64_t releases = 0;
            std::uint64_t bursts = 0;
            std::uint64_t recoveries = 0;
        };
        [[nodiscard]] static std::array<SlotView, Core::kSkillSlotCount> GetBuffViews();
    };
}
