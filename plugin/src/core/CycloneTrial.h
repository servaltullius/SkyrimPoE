#pragma once

#include <chrono>
#include <cstdint>

namespace SkyrimPoE::Core
{
    [[nodiscard]] inline constexpr double CycloneTrialManaPerSecond(std::uint32_t manaPerMinute) noexcept
    {
        return static_cast<double>(manaPerMinute) / 60.0;
    }

    // Elapsed time belongs to the channel, not an individual frame. This is the
    // unrounded rate from the client table before speed modifiers or resource ticks.
    [[nodiscard]] inline constexpr double CycloneTrialCumulativeMana(
        std::uint32_t manaPerMinute, std::chrono::milliseconds elapsed) noexcept
    {
        if (elapsed <= std::chrono::milliseconds::zero()) {
            return 0.0;
        }
        return static_cast<double>(manaPerMinute) * static_cast<double>(elapsed.count()) / 60'000.0;
    }

    [[nodiscard]] inline constexpr double CycloneTrialManaBetween(std::uint32_t manaPerMinute,
        std::chrono::milliseconds begin, std::chrono::milliseconds end) noexcept
    {
        if (begin < std::chrono::milliseconds::zero()) {
            begin = std::chrono::milliseconds::zero();
        }
        return end > begin ? CycloneTrialCumulativeMana(manaPerMinute, end - begin) : 0.0;
    }
}
