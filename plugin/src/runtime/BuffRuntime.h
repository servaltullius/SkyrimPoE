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

        // 이 젬이 버프 3종(철의 수호·한기의 방어구·긴요한 시기) 가운데 하나인지(UI가 뷰가 늦을 때 로딩 상태를 고르는 데 쓴다).
        [[nodiscard]] static bool IsBuffGemId(std::string_view gemId) noexcept;

        static void SetTestAllowUnready(bool allow) noexcept;
        [[nodiscard]] static bool AllowsTestUnready() noexcept;

        struct TickProbeForTest
        {
            struct Slot
            {
                std::uint64_t recreations = 0;
                std::uint64_t activeChanges = 0;
                std::uint64_t inactiveTicks = 0;
                double advancedSec = 0.0;
            };
            std::array<Slot, Core::kSkillSlotCount> slots{};
            std::uint64_t pausedTicks = 0;
            std::uint64_t deadTicks = 0;
            std::uint64_t unloadedTicks = 0;
            std::uint64_t unavailableTicks = 0;
            double observedSec = 0.0;
            double pausedSec = 0.0;
        };
        // 주 갱신 스레드에서만 기록하고 읽는다.
        static void SetTickProbeForTest(bool enabled) noexcept;
        [[nodiscard]] static TickProbeForTest GetTickProbeForTest() noexcept;

        enum class BuffKind : std::uint8_t { None, IronWard, ArcticArmour, TimeOfNeed };

        // 주 갱신 스레드에서 읽는 표시용 사본. gemId는 버프 젬 ID 정적 상수를 가리킨다.
        struct SlotView
        {
            std::string_view gemId;
            std::uint64_t instanceId = 0;  // 이 값을 계산한 때의 젬과 레벨
            std::uint8_t level = 0;
            BuffKind kind = BuffKind::None;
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
