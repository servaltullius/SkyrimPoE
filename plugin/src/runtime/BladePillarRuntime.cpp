#include "PCH.h"
#include "runtime/RallyRuntime.h"
#include "runtime/DaggerSkillRuntime.h"
#include "runtime/BladePillarRuntime.h"
#include "runtime/SwordSkillRuntime.h"

#include "core/BladePillar.h"
#include "core/StatEngine.h"
#include "runtime/CombatHooks.h"
#include "runtime/FormIds.h"
#include "runtime/GrantedAttack.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/WarcryRuntime.h"

#include <numbers>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        using Rules = Core::BladePillarRules;
        Core::StatEngine* g_engine{};
        const Core::DataPack* g_pack{};
        const Core::Config* g_config{};
        struct Location
        {
            RE::FormID id{};
            bool exterior{};
            bool operator==(const Location&) const = default;
        };

        Location Place(RE::Actor* actor)
        {
            const auto* cell = actor ? actor->GetParentCell() : nullptr;
            if (!cell) return {};
            if (!cell->IsExteriorCell()) return { cell->GetFormID(), false };
            const auto* world = actor->GetWorldspace();
            return world ? Location{ world->GetFormID(), true } : Location{};
        }

        struct Pillar
        {
            RE::NiPoint3 position;
            Location world;
            std::uint64_t generation, run;
            std::shared_ptr<const Core::StatSnapshot> attack;
            Rules rules;
            Core::WarcryEmpowerment bonus;
            Core::BladePillarTime time{};
            bool pendingEruption = true;
        };

        std::mutex g_mutex;
        std::atomic<std::uint64_t> g_epoch{};
        std::vector<Pillar> g_pillars;
        Core::BladePillarUses g_uses;
        BladePillarRuntime::Probe g_probe;

        void TrimBlades(unsigned limit)
        {
            if (g_pillars.size() > limit) {
                g_pillars.erase(g_pillars.begin(), g_pillars.end() - limit);
            }
        }

        bool CanAct(RE::PlayerCharacter* player)
        {
            return player && !player->IsDead() && player->Is3DLoaded() && g_engine && g_pack &&
                g_config && g_pack->IsLoaded() && SaveLoad::WorldGemGeneration() == 1 &&
                !MapDeviceRuntime::IsUninstallCleanupActive() && !MapDeviceRuntime::IsDeathEscapeInFlight();
        }

        bool Current(const Pillar& p, RE::PlayerCharacter* player, std::uint64_t epoch)
        {
            return epoch == g_epoch.load() && p.generation == CombatHooks::CombatGeneration() &&
                CanAct(player) && p.world == Place(player) && p.run == MapDeviceRuntime::GetActiveRunId() &&
                (!p.run || MapDeviceRuntime::IsRunRewardable(p.run));
        }

        RE::NiPoint3 Tip(const Pillar& p) { return p.position + RE::NiPoint3{0.0f, 0.0f, 56.0f}; }

        bool Crosses(const RE::NiPoint3& from, const RE::NiPoint3& to, const Pillar& p)
        {
            // The existing spell and bow systems draw arc segments between actual contact centers.
            // Represent the hittable pillar as a short upright cylinder around its eruption.
            const auto dir = to - from;
            const auto delta = p.position - from;
            const float horizontal = dir.x * dir.x + dir.y * dir.y;
            const float t = horizontal > 0.001f ?
                std::clamp((dir.x * delta.x + dir.y * delta.y) / horizontal, 0.0f, 1.0f) : 0.0f;
            const auto diff = delta - dir * t;
            const double r = p.rules.eruptionRadius;
            return std::abs(diff.z + 56.0f) <= 90.0f && diff.x * diff.x + diff.y * diff.y <= r * r;
        }

        void Strike(RE::PlayerCharacter* player, const Pillar& p, bool zap, std::uint64_t epoch)
        {
            const auto radius = static_cast<float>(zap ? p.rules.zapRadius : p.rules.eruptionRadius);
            if (!zap) SkillExecution::SpawnHarmlessVfx(p.position, FormIds::kVfxSlamBurst, {}, radius / 140.0f);
            auto targets = SkillExecution::CollectHostileTargets(player, p.position, radius);
            std::erase_if(targets, [&](const auto& target) { return !target || Place(target.get()) != p.world; });
            if (zap) {
                std::ranges::sort(targets, {}, [&](const auto& target) {
                    return std::pair{ target->GetPosition().GetDistance(p.position), target->GetFormID() };
                });
                if (targets.size() > Rules::kTargets) targets.resize(Rules::kTargets);
            }
            for (const auto& target : targets) {
                if (!Current(p, player, epoch)) return;
                if (!SkillExecution::CanDamageTarget(player, target.get(), false)) continue;
                if (zap) ProjectileRuntime::DrawArcBolt(Tip(p), ProjectileGeometry::ActorAimCenter(target.get()));
                const auto dealt = DealGrantedAttack(zap ? GrantedHit::BladeZap : GrantedHit::BladeEruption,
                    target.get(), *p.attack, *g_pack, *g_config, p.generation,
                    zap ? p.rules.zapMultiplier : p.rules.eruptionMultiplier, p.bonus);
                if (dealt > 0 && !zap) RallyRuntime::OnMeleeHit(target.get(), p.bonus, false);
                if (dealt > 0 && SaveLoad::IsTestSessionOpen()) {
                    std::scoped_lock lock(g_mutex);
                    if (epoch == g_epoch.load() && g_probe.target == target->GetFormID()) {
                        if (zap) ++g_probe.zaps;
                        else ++g_probe.eruptions;
                        g_probe.damage += dealt;
                    }
                }
            }
        }
    }

    void BladePillarRuntime::Initialize(Core::StatEngine* engine, const Core::DataPack* pack, const Core::Config* config)
    {
        Reset();
        g_engine = engine;
        g_pack = pack;
        g_config = config;
    }

    void BladePillarRuntime::Reset()
    {
        {
            std::scoped_lock lock(g_mutex);
            ++g_epoch;
            g_pillars.clear();
            g_uses = {};
            g_probe = {};
        }
        if (g_engine) g_engine->SetNearbyBlades(0);
    }

    void BladePillarRuntime::OnSlam(RE::Actor* target, double radius)
    {
        const auto epoch = g_epoch.load();
        const auto generation = CombatHooks::CombatGeneration();
        const auto snapshot = g_engine ? g_engine->GetSnapshot() : nullptr;
        const auto rules = snapshot ? Rules::FromSnapshot(*snapshot) : std::nullopt;
        if (!rules || snapshot->grantedAttackBase.TotalAverage() <= 0 || !target || target->IsDeleted()) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!CanAct(player) || !target->Is3DLoaded() || SkillExecution::IsAllyOfPlayer(player, target)) return;
        const auto world = Place(target);
        const auto run = MapDeviceRuntime::GetActiveRunId();
        if (!world.id || Place(player) != world || (run && !MapDeviceRuntime::IsRunRewardable(run))) return;
        const auto center = target->GetPosition();
        if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z)) return;
        std::scoped_lock lock(g_mutex);
        if (g_epoch.load() != epoch || generation != CombatHooks::CombatGeneration()) return;
        const auto count = g_uses.Spend(radius);
        if (!count) return;
        // One trigger can create several blades. Only the eruption is a melee hit.
        const auto bonus = WarcryRuntime::TakeAttack(true, generation);
        for (unsigned i = 0; i < count; ++i) {
            // The first blade erupts on the contact. Space the rest within the slam.
            auto pos = center;
            if (i) {
                const auto angle = (i - 1) * 2.0 * std::numbers::pi / (count - 1);
                const double offset = std::min(radius * 0.6, rules->eruptionRadius * 0.85);
                pos.x += static_cast<float>(std::cos(angle) * offset);
                pos.y += static_cast<float>(std::sin(angle) * offset);
            }
            TrimBlades(rules->activeLimit - 1);
            g_pillars.push_back({ pos, world, generation, run, snapshot, *rules, bonus });
            if (g_probe.target) ++g_probe.created;
        }
    }

    void BladePillarRuntime::OnLightningBeam(const RE::NiPoint3& from, const RE::NiPoint3& to)
    {
        SwordSkillRuntime::OnLightningBeam(from, to);
        const auto generation = CombatHooks::CombatGeneration();
        const auto run = MapDeviceRuntime::GetActiveRunId();
        const auto world = Place(RE::PlayerCharacter::GetSingleton());
        std::scoped_lock lock(g_mutex);
        for (auto& p : g_pillars) {
            if (p.generation != generation || p.run != run || p.world != world || !Crosses(from, to, p)) continue;
            if (g_probe.target && p.time.ageMs >= p.time.chargedUntilMs) ++g_probe.charged;
            p.time.Charge(p.rules);
        }
    }

    void BladePillarRuntime::Update(double deltaSeconds)
    {
        if (!std::isfinite(deltaSeconds) || deltaSeconds <= 0.0) return;
        const auto epoch = g_epoch.load();
        {
            std::scoped_lock lock(g_mutex);
            if (g_pillars.empty() && g_uses.available == Rules::kUses) return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto snapshot = g_engine ? g_engine->GetSnapshot() : nullptr;
        const auto rules = snapshot ? Rules::FromSnapshot(*snapshot) : std::nullopt;
        if (!rules || !CanAct(player)) { Reset(); return; }
        const auto world = Place(player);
        const auto gen = CombatHooks::CombatGeneration();
        const auto run = MapDeviceRuntime::GetActiveRunId();
        const auto position = player->GetPosition();
        const double presence = DaggerSkillRuntime::Hidden() ? -1.0 : Core::PassiveRadius(Core::kPresenceRadiusBase,
            snapshot->passiveAilments.presenceAreaIncPct, Core::kPoe2ToSkyrimDistanceScale);
        unsigned nearby = 0;
        std::vector<std::pair<Pillar, bool>> pending;
        {
            std::scoped_lock lock(g_mutex);
            if (epoch != g_epoch.load()) return;
            g_uses.Advance(deltaSeconds * 1000, rules->recoveryMs);
            TrimBlades(rules->activeLimit);
            std::erase_if(g_pillars, [&](Pillar& p) {
                if (p.generation != gen || p.run != run || p.world != world) return true;
                if (std::exchange(p.pendingEruption, false)) pending.emplace_back(p, false);
                const auto pulses = p.time.Advance(deltaSeconds * 1000, p.rules);
                for (unsigned i = 0; i < pulses; ++i) pending.emplace_back(p, true);
                if (p.time.ageMs >= p.rules.durationMs) return true;
                if (p.position.GetDistance(position) <= presence) ++nearby;
                return false;
            });
        }
        if (epoch != g_epoch.load()) return;
        g_engine->SetNearbyBlades(nearby);
        // Never hold the pillar mutex across damage callbacks. A zap is not fed back into the
        // charging hook, so adjacent blades cannot sustain one another forever.
        for (const auto& [p, zap] : pending) {
            if (!Current(p, player, epoch)) return;
            Strike(player, p, zap, epoch);
        }
    }

    void BladePillarRuntime::ObserveForTest(std::uint32_t target)
    {
        std::scoped_lock lock(g_mutex);
        g_probe = { target };
    }

    BladePillarRuntime::Probe BladePillarRuntime::ReadForTest()
    {
        std::scoped_lock lock(g_mutex);
        auto result = g_probe;
        result.remaining = static_cast<std::uint32_t>(g_pillars.size());
        return result;
    }
}
