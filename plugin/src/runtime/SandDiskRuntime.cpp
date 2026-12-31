#include "PCH.h"
#include "runtime/SpiritRuntime.h"
#include "runtime/SandDiskRuntime.h"

#include "runtime/GrantedAttack.h"
#include "core/SandDisk.h"
#include "core/StatEngine.h"
#include "runtime/CombatHooks.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SwordSkillRuntime.h"
#include "runtime/WarcryRuntime.h"

namespace SkyrimPoE::Runtime
{
    namespace
    {
        Core::StatEngine* g_engine = nullptr;
        const Core::DataPack* g_pack = nullptr;
        const Core::Config* g_config = nullptr;

        // As in ProjectileRuntime, exterior cells share coordinates within a worldspace.
        struct World
        {
            RE::FormID id{};
            bool exterior{};
            bool operator==(const World&) const = default;
        };

        World WorldOf(RE::Actor* actor)
        {
            const auto* cell = actor ? actor->GetParentCell() : nullptr;
            if (!cell) return {};
            if (!cell->IsExteriorCell()) return { cell->GetFormID(), false };
            const auto* space = actor->GetWorldspace();
            return space ? World{ space->GetFormID(), true } : World{};
        }

        struct PendingDisk
        {
            Core::SandDisk disk;
            RE::NiPoint3 origin;
            World world;
            std::uint64_t generation;
            std::uint64_t run;
            std::shared_ptr<const Core::StatSnapshot> attack;
            Core::WarcryEmpowerment bonus;
        };

        std::mutex g_mutex;
        std::atomic<std::uint64_t> g_epoch{ 0 };
        std::vector<PendingDisk> g_disks;
        SandDiskRuntime::Probe g_probe;

        bool CanAct(RE::PlayerCharacter* player)
        {
            return player && !player->IsDead() && player->Is3DLoaded() && g_engine && g_pack &&
                g_config && g_pack->IsLoaded() && SaveLoad::WorldGemGeneration() == 1 &&
                !MapDeviceRuntime::IsUninstallCleanupActive() && !MapDeviceRuntime::IsDeathEscapeInFlight();
        }

        bool StillActive(const PendingDisk& pending, RE::PlayerCharacter* player, std::uint64_t epoch)
        {
            if (epoch != g_epoch.load() || pending.generation != CombatHooks::CombatGeneration() ||
                !CanAct(player) || pending.world != WorldOf(player) || pending.run != MapDeviceRuntime::GetActiveRunId() ||
                (pending.run && !MapDeviceRuntime::IsRunRewardable(pending.run))) return false;
            const auto current = g_engine->GetSnapshot();
            return current && (current == pending.attack || Core::SandDisk::FromSnapshot(*current).has_value());
        }

        void Hit(const PendingDisk& pending, RE::Actor* target)
        {
            const double dealt = DealGrantedAttack(GrantedHit::SandDisk, target, *pending.attack,
                *g_pack, *g_config, pending.generation, pending.disk.attackMultiplier, pending.bonus);
            if (dealt > 0.0 && SaveLoad::IsTestSessionOpen()) {
                std::scoped_lock lock(g_mutex);
                if (g_probe.target == target->GetFormID()) {
                    ++g_probe.hits;
                    g_probe.dealt += dealt;
                }
            }
        }
    }

    void SandDiskRuntime::Initialize(Core::StatEngine* engine, const Core::DataPack* pack, const Core::Config* config)
    {
        Reset();
        g_engine = engine;
        g_pack = pack;
        g_config = config;
    }

    void SandDiskRuntime::OnHeavyStun(RE::Actor* target, const Core::StatSnapshot& snapshot, std::uint64_t generation)
    {
        const auto epoch = g_epoch.load();
        const auto disk = Core::SandDisk::FromSnapshot(snapshot);
        if (!disk || generation != CombatHooks::CombatGeneration()) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!CanAct(player) || !target || target->IsDeleted() || target->IsDead() || !target->Is3DLoaded() ||
            SkillExecution::IsAllyOfPlayer(player, target)) return;
        const auto world = WorldOf(target);
        if (!world.id || world != WorldOf(player)) return;
        const auto run = MapDeviceRuntime::GetActiveRunId();
        if (run && !MapDeviceRuntime::IsRunRewardable(run)) return;
        const auto attack = g_engine->GetSnapshot();
        if (attack.get() != &snapshot || !(attack->grantedAttackBase.TotalAverage() > 0.0)) return;
        // TARGETABLE_GROUND + sand_disks_do_not_move. Keep the impact point, never the actor pointer.
        const auto origin = target->GetPosition();
        if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z)) return;
        if (epoch != g_epoch.load() ||
            SwordSkillRuntime::AttachDisk(disk->RadiusSkyrim(0) / Core::kPoe2ToSkyrimDistanceScale, generation)) return;
        std::scoped_lock lock(g_mutex);
        if (epoch == g_epoch.load() && generation == CombatHooks::CombatGeneration()) {
            // One triggered attack covers every pulse and enemy. A disk that only extends
            // Sandblast was handled above and reuses that cast's empowerment.
            g_disks.push_back({ *disk, origin, world, generation, run, attack,
                WarcryRuntime::TakeAttack(false, generation) });
            if (g_probe.target == target->GetFormID()) ++g_probe.created;
        }
    }

    void SandDiskRuntime::Update(double deltaSeconds)
    {
        std::uint64_t epoch;
        std::vector<PendingDisk> active;
        {
            std::scoped_lock lock(g_mutex);
            epoch = g_epoch.load();
            active.swap(g_disks);
        }
        if (active.empty()) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!CanAct(player)) return;
        // Actor damage can synchronously dispatch other events. Do not hold g_mutex across game calls.
        for (auto& pending : active) {
            if (!StillActive(pending, player, epoch)) {
                pending.attack.reset();
                continue;
            }
            const auto pulses = pending.disk.Advance(deltaSeconds);
            for (std::uint32_t i = 0; i < pulses.count; ++i) {
                const auto age = (pulses.first + i) * pending.disk.intervalMs;
                const auto radius = static_cast<float>(pending.disk.RadiusSkyrim(age));
                if (!(radius > 0.0f) || !std::isfinite(radius)) continue;
                for (const auto& target : SkillExecution::CollectHostileTargets(player, pending.origin, radius)) {
                    if (!StillActive(pending, player, epoch)) return;
                    if (WorldOf(target.get()) != pending.world) continue;
                    Hit(pending, target.get());
                }
            }
        }
        std::erase_if(active, [](const PendingDisk& pending) {
            return !pending.attack || pending.disk.Expired();
        });
        std::scoped_lock lock(g_mutex);
        if (epoch != g_epoch.load()) return;
        if (g_disks.empty()) g_disks.swap(active);
        else for (auto& pending : active) g_disks.push_back(std::move(pending));
    }

    void SandDiskRuntime::ObserveForTest(std::uint32_t target)
    {
        std::scoped_lock lock(g_mutex);
        g_probe = { target };
    }

    SandDiskRuntime::Probe SandDiskRuntime::ReadForTest()
    {
        std::scoped_lock lock(g_mutex);
        auto out = g_probe;
        out.remaining = static_cast<std::uint32_t>(g_disks.size());
        return out;
    }

    void SandDiskRuntime::Reset()
    {
        std::scoped_lock lock(g_mutex);
        ++g_epoch;
        g_disks.clear();
        g_probe = {};
    }
}
