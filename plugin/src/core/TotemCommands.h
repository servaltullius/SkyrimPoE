#pragma once

#include "core/Totems.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace SkyrimPoE::Core
{
    // The bow's origin and the turret have different ranges. A ray past a
    // turret standing in front of the player must also reach its far edge.
    inline float TotemTraceReach(TotemPosition origin, TotemPosition muzzle, float range) noexcept
    {
        return static_cast<float>(std::hypot(origin.x - muzzle.x, origin.y - muzzle.y, origin.z - muzzle.z)) + range;
    }

    // The turret base extends 44 game units to each side. Grace has no collider.
    inline constexpr float kTotemRadius = 44.0f;
    inline bool HasTotemSpace(std::span<const TotemEntry> active, TotemPosition point, std::uint64_t replacing) noexcept
    {
        for (const auto& entry : active) {
            if (entry.id == replacing || !entry.Alive()) continue;
            const auto delta = entry.position;
            if (std::abs(delta.z - point.z) < 60.0f && std::hypot(delta.x - point.x, delta.y - point.y) < 2 * kTotemRadius)
                return false;
        }
        return true;
    }

    // Frame events never own actors. An arrow can only command the totems that were
    // ready at launch. A later placement, replacement or load must not join that volley.
    struct TotemCommand
    {
        std::uint64_t shot{};
        TotemPosition origin{}, direction{};
        std::array<std::uint64_t, kMaxTotems> ready{};
        std::size_t count{};
    };

    class TotemCommands
    {
    public:
        void Clear() noexcept { count_ = 0; }
        void Reset() noexcept { Clear(); last_ = 0; }

        bool Push(const TotemState& state, const TotemPassives& p, std::uint64_t shot,
                  TotemPosition origin, TotemPosition direction) noexcept
        {
            if (!p.enabled || !p.manual || shot <= last_) return false;
            last_ = shot;
            const auto finite = [](TotemPosition v) {
                return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
            };
            if (!finite(origin) || !finite(direction) || count_ == queue_.size()) return false;
            const auto len = std::hypot(direction.x, direction.y, direction.z);
            if (!(len > 0.0001) || !std::isfinite(len)) return false;
            auto& cmd = queue_[count_];
            cmd.shot = shot;
            cmd.origin = origin;
            cmd.direction = { static_cast<float>(direction.x / len), static_cast<float>(direction.y / len),
                              static_cast<float>(direction.z / len) };
            cmd.count = 0;
            for (const auto& e : state.Active())
                if (state.Preview(p, e.id, shot)) cmd.ready[cmd.count++] = e.id;
            if (!cmd.count) return false;
            ++count_;
            return true;
        }

        std::span<const TotemCommand> Pending() const noexcept { return {queue_.data(), count_}; }

    private:
        // This is a frame mailbox, not a delay queue. A second release before a tick
        // is rechecked against cooldown at delivery, including in slowed game time.
        std::array<TotemCommand, 8> queue_{};
        std::size_t count_{};
        std::uint64_t last_{};
    };
}
