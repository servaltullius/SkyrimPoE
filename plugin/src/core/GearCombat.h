#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace SkyrimPoE::Core
{
    struct HolyflameCooldown
    {
        double ready{};
        std::uint64_t generation{};
        [[nodiscard]] bool TryBoost(double now, std::uint64_t epoch) noexcept
        {
            if (!std::isfinite(now) || (generation == epoch && now < ready)) return false;
            generation = epoch;
            ready = now + 8.0;
            return true;
        }
    };

    [[nodiscard]] inline bool LightHitStagger(float magnitude) noexcept
    {
        return magnitude > 0 && magnitude <= 0.5f;
    }

    struct Reckoning
    {
        unsigned stacks{};
        std::uint64_t generation{};

        void Gain(double amount, std::uint64_t current) noexcept
        {
            if (generation != current) *this = {0, current};
            if (std::isfinite(amount) && amount > 0)
                stacks = std::min(10u, stacks + static_cast<unsigned>(std::min(10.0, amount)));
        }

        void ConvertToPower(unsigned& reserved, std::uint64_t strikeGeneration, std::uint64_t current) noexcept
        {
            const auto restore = std::exchange(reserved, 0u);
            if (restore && strikeGeneration == current) Gain(restore, current);
        }

        unsigned UseStrike(std::uint64_t current) noexcept
        {
            return generation == current ? std::exchange(stacks, 0u) : 0;
        }
    };

    // As with native attack spells, group distinct effects of the same cast, not repeat hits.
    struct IncomingSpellHits
    {
        struct Hit
        {
            std::uint32_t caster, spell;
            double at;
            std::vector<std::uint32_t> effects;
        };
        std::vector<Hit> recent;

        bool First(std::uint32_t caster, std::uint32_t spell, std::uint32_t effect, double now)
        {
            std::erase_if(recent, [now](const Hit& h) { return now - h.at > 0.15; });
            for (auto& hit : recent) {
                if (hit.caster == caster && hit.spell == spell &&
                    std::ranges::find(hit.effects, effect) == hit.effects.end()) {
                    hit.effects.push_back(effect);
                    return false;
                }
            }
            recent.push_back({caster, spell, now, {effect}});
            return true;
        }
    };

    struct JaggedGroundTime
    {
        double remaining = 4.0;
        bool Advance(double elapsed) noexcept
        {
            remaining -= elapsed;
            return remaining > 1e-9;
        }
    };

    [[nodiscard]] inline float GroundSpeedDelta(float other, float current, float applied) noexcept
    {
        return std::min(other, -0.4f * std::max(0.0f, current - applied));
    }
}
