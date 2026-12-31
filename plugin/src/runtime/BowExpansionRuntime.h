#pragma once

#include "core/BowShotState.h"
#include "core/Config.h"
#include "core/FragmentShot.h"

namespace SkyrimPoE::Runtime::BowExpansionRuntime
{
    // Main-thread test counters. Compare snapshots across an action, not the absolute totals.
    struct EffectCounts
    {
        unsigned gasPoisons{}, mirageGasPoisons{};
        unsigned tornadoCopies{}, barrageRepeats{};
        unsigned iceBursts{}, iceExplosions{}, iceHits{};  // Triggered groups, detonated fragments, confirmed hits.
        unsigned oilIgnitions{}, incendiaryHits{};
    };
    [[nodiscard]] EffectCounts Counts() noexcept;
    void RecordBarrageRepeat() noexcept;

    void Initialize(const Core::DataPack* pack, const Core::Config* config);
    void Reset();
    void Tick(double seconds, const std::shared_ptr<const Core::StatSnapshot>& stats, std::uint64_t epoch);
    [[nodiscard]] std::string WhyNotReady(std::uint8_t slot, const Core::StatSnapshot& stats);
    [[nodiscard]] bool CanBypassCooldown(const Core::StatSnapshot& stats, std::uint8_t slot);
    [[nodiscard]] std::string Use(std::uint8_t slot, const Core::StatSnapshot& stats, bool bypassCooldown = false);
    [[nodiscard]] double BarrageCooldown(double minimum);
    [[nodiscard]] bool CanThrow(std::uint64_t gem);
    [[nodiscard]] Core::GrenadeCharges GrenadeStatus(std::uint64_t gem);
    bool Prepare(Core::BowShotSnapshot& shot);
    bool CommitGrenade(Core::BowShotSnapshot& shot);
    void Place(const Core::BowArrowHit& hit, const RE::NiPoint3& point, bool enemy, double damage);
    void IceHit(const Core::BowShotSnapshot& shot, RE::Actor* target, double damage, const Core::BowCriticalHit& critical);
    void Incendiary(RE::Actor* target, const Core::MergedFragments& merged, const Core::BowCriticalHit& critical);
    void IgniteArea(const RE::NiPoint3& point, float radius, std::uint64_t generation);
    void OnIgnite(RE::Actor* target, std::uint64_t generation);
    [[nodiscard]] double SlowRatio(RE::FormID target);
    [[nodiscard]] double OilExposure(RE::FormID target);
    [[nodiscard]] bool CoveredInOil(RE::FormID target);
    void Track(std::uint32_t handle);
    bool Capture(std::uint64_t id, const Core::BowShotSnapshot& shot, const Core::BowArrowFlight& flight,
        const std::array<float, 3>& at);
}
