#pragma once

#include "core/BowShotState.h"
#include "core/Config.h"

#include <string_view>

namespace SkyrimPoE::Runtime::BowCombatRuntime
{
    void Initialize(const Core::DataPack* pack, const Core::StatEngine* engine, const Core::Config* config);
    double ActionMovementFactor();
    void ClearRainMotion();
    void Reset();
    void Tick(double deltaSec, bool paused);
    std::uint64_t Epoch() noexcept;
    std::shared_ptr<const Core::StatSnapshot> Snapshot();
    struct HailView { unsigned loaded{}, capacity{}, reloadMs{}, extra{}; };
    HailView HailStatus(std::uint64_t gem);
    struct SkillView
    {
        bool known{}, pending{};
        unsigned loaded{}, capacity{};
        double remainingSec{}, activeSec{};
        bool sprinting{};
    };
    // remainingSec is the next grenade charge, full clip reload or next mirage trigger.
    [[nodiscard]] SkillView SkillStatus(std::string_view gemId, std::uint64_t instance);
    Core::BowShotReport LatestReport(std::uint64_t binding = 0);
    std::uint64_t Begin(std::uint32_t weapon, std::uint32_t ammo, std::uint64_t epoch, bool bolt = false);
    void ForgetUnbound(std::uint32_t handle, std::uint64_t epoch);
    void Finish(std::uint64_t shot);
    std::shared_ptr<const Core::BowShotSnapshot> Find(std::uint64_t shot);
    bool OwnsChild(std::uint64_t shot, std::uint32_t handle);
    bool Attach(std::uint64_t shot, std::uint32_t handle, Core::BowArrowFlight flight, bool volley);
    std::optional<Core::BowArrowHit> TakeHit(std::uint32_t handle, std::uint32_t targetId,
        bool targetIsPlayer, bool isHostile, std::uint64_t epoch, bool predicted);
    std::optional<Core::BowArrowHit> InspectContact(std::uint32_t handle, std::uint32_t targetId,
        bool targetIsPlayer, bool isHostile, std::uint64_t epoch, bool playerOwned);
    void Impact(const Core::BowArrowHit& hit, RE::Actor* target, const RE::NiPoint3& point,
        const RE::NiPoint3& direction, double scaledDamage, std::uint64_t epoch);
    void Terrain(std::uint32_t handle, const RE::NiPoint3& point, std::uint64_t epoch, double engineDistance, bool enemy = false);
    bool Intercept(std::uint32_t handle, const RE::NiPoint3& point, std::uint64_t epoch);
    [[nodiscard]] bool PayMirage(std::uint64_t shot);
    unsigned LaunchDerived(Core::BowShotSnapshot shot, const Core::BowArrowFlight& flight, std::uint64_t epoch);
    double DamageScale(Core::BowArrowHit& hit, bool& critical);
    // 발사한 곳과 같은 장소인지. 야외는 셀이 달라도 같은 월드면 참이다.
    [[nodiscard]] bool SamePlace(const RE::TESObjectREFR* ref, const Core::BowLaunchSource& source);
    Core::InputReadiness Readiness(const Core::SkillSlot& slot, const Core::StatSnapshot* stats);
    struct CostView
    {
        Core::SkillResourceCost cost;
        bool known = false, insufficientMagicka = false, insufficientHealth = false;
    };
    CostView DescribeCost(const std::optional<Core::BowGemStats>& gem, const Core::NativeAttackAugmentStats& supports,
        const Core::StatSnapshot* stats, bool mirage = false);
}
