#pragma once

#include "runtime/BuffRuntime.h"

namespace RE { class PlayerCharacter; }
namespace SkyrimPoE::Core { struct StatSnapshot; }

namespace SkyrimPoE::Runtime
{
    class EvasiveBuffRuntime
    {
    public:
        // 피격 훅은 같은 프레임의 두 번째 공격에도 남은 단계만 적용한다.
        [[nodiscard]] static double PlayerEvasion(const Core::StatSnapshot& snap);
        [[nodiscard]] static double DeflectionRating(const Core::StatSnapshot& snap);
        static void OnHit(const Core::StatSnapshot& snap, std::uint64_t generation);
        static void OnMagicHit(const Core::StatSnapshot& snap, std::uint64_t generation,
            std::uint32_t casterId, std::uint32_t spellId, std::uint32_t effectId);

        // 세대 1 주 갱신 스레드. 피해·연출과 보호막 재생은 여기서만 처리한다.
        static void Tick(double dt, RE::PlayerCharacter& player, const Core::StatSnapshot& snap,
            Core::StatEngine& engine, const Core::DataPack& pack, const Core::Config& config);
        static void Reset(Core::StatEngine* engine);
        static void FillView(BuffRuntime::SlotView& view);
    };
}
