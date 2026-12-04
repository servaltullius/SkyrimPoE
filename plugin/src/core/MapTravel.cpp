#include "core/MapTravel.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    bool IsMapEntry(MapTravelKind kind) noexcept
    {
        return kind == MapTravelKind::OpenMap || kind == MapTravelKind::OpenArena || kind == MapTravelKind::Reenter;
    }

    MapSpawnDisableWaitResult AdvanceMapSpawnDisableWait(
        double elapsedSec, double deltaSec, std::size_t remaining) noexcept
    {
        if (std::isfinite(deltaSec) && deltaSec > 0.0) {
            elapsedSec += deltaSec;
        }
        if (remaining == 0) {
            return { elapsedSec, MapSpawnDisableWaitOutcome::Ready };
        }
        if (elapsedSec >= kMapSpawnDisableWaitTimeoutSec) {
            return { elapsedSec, MapSpawnDisableWaitOutcome::TimedOut };
        }
        return { elapsedSec, MapSpawnDisableWaitOutcome::Waiting };
    }

    bool HasArrived(const MapTravelRequest& request, const MapTravelObservation& player) noexcept
    {
        if (player.loading || !player.loaded3D || (request.requireOutsidePack && (player.cell == 0 || player.inPackCell))) {
            return false;
        }
        const auto& target = request.target;
        if (IsMapEntry(request.kind)) {
            if (target.cell == 0 || player.cell != target.cell) {
                return false;
            }
        } else if (target.worldspace == 0) {
            return target.cell != 0 && player.cell == target.cell;
        } else if (player.worldspace != target.worldspace) {
            return false;
        }

        double distanceSquared = 0.0;
        for (std::size_t axis = 0; axis < target.position.size(); ++axis) {
            const double offset = static_cast<double>(player.position[axis]) - target.position[axis];
            distanceSquared += offset * offset;
        }
        return distanceSquared <= request.arrivalRadius * request.arrivalRadius;
    }

    bool HasFallenBelowMap(const MapTravelObservation& player, double navmeshMinZ, double margin) noexcept
    {
        const double z = player.position[2];
        return player.inPackCell && std::isfinite(z) && z < navmeshMinZ - margin;
    }

    std::optional<MapExitZoneHit> FindExitZoneHit(
        const MapTravelObservation& player, std::span<const MapAutoExit> exits, double radius) noexcept
    {
        if (!player.inPackCell || !std::isfinite(radius) || radius <= 0.0 ||
            !std::ranges::all_of(player.position, [](float axis) { return std::isfinite(axis); })) {
            return std::nullopt;
        }
        std::optional<MapExitZoneHit> nearest;
        for (std::size_t i = 0; i < exits.size(); ++i) {
            const double dx = static_cast<double>(player.position[0]) - exits[i].position[0];
            const double dy = static_cast<double>(player.position[1]) - exits[i].position[1];
            const double dz = static_cast<double>(player.position[2]) - exits[i].position[2];
            const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (std::isfinite(distance) && distance < radius && (!nearest || distance < nearest->distance)) {
                nearest = MapExitZoneHit{ i, distance };
            }
        }
        return nearest;
    }

    std::uint32_t NextExitZoneLatch(
        std::uint32_t latchedCell, const MapTravelObservation& player, bool inZone, bool releaseOutsideZone) noexcept
    {
        if (!player.inPackCell || player.cell == 0) {
            return 0;
        }
        if (inZone) {
            return player.cell;
        }
        return !releaseOutsideZone && latchedCell == player.cell ? latchedCell : 0;
    }

    bool MapTravel::TryStart(MapTravelRequest request) noexcept
    {
        if (current_) {
            return false;
        }
        current_ = request;
        return true;
    }

    void MapTravel::MergeDeathReturn() noexcept
    {
        if (current_ && current_->kind == MapTravelKind::Return) {
            current_->kind = MapTravelKind::DeathEscape;
        }
    }

    MapTravelOutcome MapTravel::Tick(const MapTravelObservation& player, double deltaSec, bool paused) noexcept
    {
        if (!current_ || player.loading) {
            return MapTravelOutcome::Waiting;
        }
        auto& request = *current_;
        if (HasArrived(request, player)) {
            Clear();
            return MapTravelOutcome::Arrived;
        }
        if (!paused && std::isfinite(deltaSec) && deltaSec > 0.0) {
            request.elapsedSec += deltaSec;
        }
        if (request.elapsedSec < request.timeoutSec) {
            return MapTravelOutcome::Waiting;
        }
        if (!IsMapEntry(request.kind)) {
            if (request.attempts < request.maxAttempts) {
                ++request.attempts;
                request.elapsedSec = 0.0;
                return MapTravelOutcome::Retry;
            }
            if (request.fallback) {
                request.target = *request.fallback;
                request.fallback.reset();
                ++request.attempts;
                request.elapsedSec = 0.0;
                return MapTravelOutcome::Fallback;
            }
        }
        Clear();
        return MapTravelOutcome::Failed;
    }

    MapEntryAccess CheckMapEntryAccess(
        std::uint32_t activeCell, std::uint32_t permittedCell, const MapTravelObservation& player) noexcept
    {
        if (permittedCell != activeCell ||
            (!player.loading && player.cell != 0 && player.cell != permittedCell)) {
            permittedCell = 0;
        }
        const bool inActiveMap = permittedCell != 0 && player.cell == permittedCell;
        return { permittedCell, inActiveMap, player.inPackCell && !inActiveMap };
    }
}
