#include "PCH.h"
#include "runtime/BloodLossRuntime.h"

#include "core/BloodLoss.h"
#include "core/SwordActions.h"
#include <algorithm>
#include "core/MapSystem.h"
#include "core/MonsterModSystem.h"
#include "core/StatEngine.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/WarcryRuntime.h"

namespace SkyrimPoE::Runtime
{
    namespace
    {
        Core::StatEngine* g_engine{};
        const Core::DataPack* g_pack{};

        struct Scene
        {
            std::uint64_t generation{};
            std::uint64_t run{};
            RE::FormID world{};
            bool operator==(const Scene&) const = default;
        };

        struct ActiveSkill
        {
            std::shared_ptr<const Core::StatSnapshot> snapshot;
            Core::BloodLossRules rules;
            Scene scene;
        };

        struct Entry
        {
            RE::ActorHandle handle;
            Scene scene;
            Core::BloodLossPool pool;
            std::uint64_t serial{};
            bool busy{};
        };

        struct HitKey
        {
            RE::FormID id{};
            RE::ActorHandle handle;
            RE::ObjectRefHandle source;
            std::array<float, 8> values{};
            bool operator==(const HitKey&) const = default;
        };

        struct QueuedHit
        {
            HitKey key;
            Scene scene;
            BloodLossRuntime::Damage damage;
            bool seenUpdate{};
        };

        std::mutex g_mutex;
        std::unordered_map<RE::FormID, Entry> g_entries;
        std::vector<QueuedHit> g_queued;
        std::uint64_t g_serial{};
        std::atomic<std::uint64_t> g_epoch{};
        thread_local BloodLossRuntime::Observation* g_current{};

        RE::FormID WorldOf(RE::Actor* actor)
        {
            auto* cell = actor ? actor->GetParentCell() : nullptr;
            if (!cell) return 0;
            if (!cell->IsExteriorCell()) return cell->GetFormID();
            const auto* world = actor->GetWorldspace();
            return world ? world->GetFormID() : 0;
        }

        std::optional<ActiveSkill> Current()
        {
            if (!g_engine || !g_pack) return {};
            const auto snapshot = g_engine->GetSnapshot();
            if (!snapshot) return {};
            const auto rules = Core::BloodLossRules::FromSnapshot(*snapshot);
            const bool track = snapshot->gemGeneration == 1 && snapshot->passiveAilments.choiceRules &&
                std::ranges::any_of(snapshot->slotStats, [](const auto& slot) {
                    using namespace Core::SwordSkills;
                    return slot.gemInstanceId && (slot.gemId == kActions[static_cast<std::size_t>(Action::Dash)] ||
                        (slot.auraActive && slot.gemId == kActions[static_cast<std::size_t>(Action::Herald)]));
                });
            if ((!rules && !track && !WarcryRuntime::IsLinkActive(CombatHooks::CombatGeneration())) ||
                !g_pack->IsLoaded() || SaveLoad::WorldGemGeneration() != 1 ||
                MapDeviceRuntime::IsUninstallCleanupActive() || MapDeviceRuntime::IsDeathEscapeInFlight()) return {};
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->IsDead() || !player->Is3DLoaded()) return {};
            const auto world = WorldOf(player);
            const auto run = MapDeviceRuntime::GetActiveRunId();
            if (!world || (run && !MapDeviceRuntime::IsRunRewardable(run))) return {};
            return ActiveSkill{ snapshot, rules.value_or(Core::BloodLossRules{}), { CombatHooks::CombatGeneration(), run, world } };
        }

        bool Valid(RE::Actor* target, RE::FormID id, const Scene& scene)
        {
            if (!target || target->GetFormID() != id || target->IsDeleted() || !target->Is3DLoaded() ||
                WorldOf(target) != scene.world ||
                SkillExecution::IsAllyOfPlayer(RE::PlayerCharacter::GetSingleton(), target)) return false;
            const auto run = MapDeviceRuntime::GetMapActorScaling(id).runId;
            return !run || run == scene.run;
        }

        double Health(RE::Actor* actor)
        {
            const auto* av = actor ? actor->AsActorValueOwner() : nullptr;
            return av ? av->GetActorValue(RE::ActorValue::kHealth) : std::numeric_limits<double>::quiet_NaN();
        }
    }

    void BloodLossRuntime::Initialize(Core::StatEngine* engine, const Core::DataPack* pack)
    {
        Reset();
        g_engine = engine;
        g_pack = pack;
    }

    double BloodLossRuntime::AmountForTest(std::uint32_t actorId)
    {
        std::scoped_lock lock(g_mutex);
        const auto it = g_entries.find(actorId);
        return it != g_entries.end() ? it->second.pool.Amount() : 0.0;
    }

    double BloodLossRuntime::AtDeath(RE::Actor* actor, std::uint64_t generation)
    {
        const auto active = Current();
        if (!actor || !active || generation != active->scene.generation) return 0;
        const auto id = actor->GetFormID();
        if (!Valid(actor, id, active->scene)) return 0;
        const auto handle = actor->GetHandle();
        const auto maximum = actor->GetActorValueMax(RE::ActorValue::kHealth);
        if (!std::isfinite(maximum) || maximum <= 0) return 0;
        std::scoped_lock lock(g_mutex);
        const auto it = g_entries.find(id);
        if (it == g_entries.end() || it->second.handle != handle || it->second.scene != active->scene) return 0;
        // Confirm runs after the health write but before the engine sends death.
        // Read the lethal portion without mutating the pool or paying kill leech twice.
        auto pool = it->second.pool;
        const auto* scope = g_current;
        if (scope && scope->id_ == id && scope->serial_ == it->second.serial &&
            scope->damage_.playerDamage && scope->lethal_ && scope->confirmedLoss_ > 0) {
            pool.Clamp(scope->before_, maximum);
            const double fraction = scope->damage_.physicalFraction *
                (scope->damage_.damageOverTime ? 1.0 : active->rules.physicalHitPct / 100);
            return std::min<double>(maximum, pool.Amount() + std::min(scope->before_, scope->confirmedLoss_) * fraction);
        }
        return pool.Amount();
    }

    double BloodLossRuntime::Consume(RE::Actor* actor, double percent, std::uint64_t generation)
    {
        const auto active = Current();
        if (!actor || !active || generation != active->scene.generation || !(percent > 0.0) || !std::isfinite(percent)) return 0;
        const auto id = actor->GetFormID();
        if (!Valid(actor, id, active->scene) || actor->IsDead()) return 0;
        const auto handle = actor->GetHandle();
        const auto maximum = actor->GetActorValueMax(RE::ActorValue::kHealth);
        const auto life = Health(actor);
        Core::BloodLossPool::Consumption spent;
        {
            std::scoped_lock lock(g_mutex);
            const auto it = g_entries.find(id);
            if (it == g_entries.end() || it->second.busy || it->second.handle != handle ||
                it->second.scene != active->scene || generation != CombatHooks::CombatGeneration()) return 0;
            auto& pool = it->second.pool;
            pool.Clamp(life, maximum);
            spent = pool.Consume(active->rules, pool.Amount() * percent / 100.0, life, maximum);
            if (!pool.Amount()) g_entries.erase(it);
        }
        if (spent.leech > 0) {
            const auto& stats = *active->snapshot;
            const double poe = Core::MapSystem::EstimateVanillaHitPoe(spent.leech, stats.exileLevel, *g_pack) *
                AilmentRuntime::VanillaHitDamageScale(stats.exileLevel);
            if (std::isfinite(poe)) PassiveRuntime::RecordLifeLeech(stats, poe, generation);
        }
        return spent.consumed;
    }

    void BloodLossRuntime::Reset()
    {
        std::scoped_lock lock(g_mutex);
        ++g_epoch;
        g_entries.clear();
        g_queued.clear();
    }

    void BloodLossRuntime::Forget(std::uint32_t actorId)
    {
        std::scoped_lock lock(g_mutex);
        g_entries.erase(actorId);
        std::erase_if(g_queued, [actorId](const auto& item) { return item.key.id == actorId; });
    }

    BloodLossRuntime::Damage::Damage(const Core::MonsterIncomingResult& result, bool dot,
        std::uint64_t combatGeneration, bool observeChaos) noexcept :
        generation(combatGeneration), damageOverTime(dot)
    {
        const double damage = result.remainingHealthDamage;
        if (damage > 0.0 && std::isfinite(damage) && std::isfinite(result.physicalHealthDamage)) {
            physicalFraction = std::clamp(result.physicalHealthDamage / damage, 0.0, 1.0);
            playerDamage = true;
            if (observeChaos && result.chaosHealthDamage > 0.0 && std::isfinite(result.chaosHealthDamage)) {
                chaosFraction = std::clamp(result.chaosHealthDamage / damage, 0.0, 1.0);
                maxHealthLoss = damage * SkillExecution::GetDifficultyMultiplier(false);
            }
        }
    }

    BloodLossRuntime::Damage BloodLossRuntime::RouteHit(RE::Actor* target, const RE::HitData* hit,
        bool taskQueue, Damage incoming) noexcept
    {
        if (!target || !hit || (!taskQueue && !incoming.playerDamage)) return incoming;
        try {
            const auto epoch = g_epoch.load();
            const auto active = Current();
            if (!active || !(hit->totalDamage > 0.0f) || hit->flags.any(RE::HitData::Flag::kPredictDamage) ||
                hit->aggressor.get().get() != RE::PlayerCharacter::GetSingleton()) return {};
            if (!taskQueue && !RE::TaskQueueInterface::ShouldUseTaskQueue()) return incoming;
            const auto id = target->GetFormID();
            if (!Valid(target, id, active->scene) || target->IsDead()) return {};
            const HitKey key{ id, target->GetHandle(), hit->sourceRef, {
                hit->totalDamage, hit->physicalDamage, hit->hitPosition.x, hit->hitPosition.y, hit->hitPosition.z,
                hit->hitDirection.x, hit->hitDirection.y, hit->hitDirection.z } };
            if (!key.handle) return {};
            std::scoped_lock lock(g_mutex);
            if (epoch != g_epoch.load()) return {};
            if (!taskQueue) {
                if (active->scene.generation == incoming.generation) g_queued.push_back({ key, active->scene, incoming });
                return {};
            }
            // An unsupported or superseded copy must never inherit the last weapon's damage type.
            const auto same = [&](const QueuedHit& q) { return q.key == key && q.scene == active->scene; };
            const auto it = std::ranges::find_if(g_queued, same);
            if (it == g_queued.end()) return incoming;
            const auto result = it->damage;
            if (std::ranges::any_of(g_queued, [&](const QueuedHit& q) {
                    return same(q) && (q.damage.physicalFraction != result.physicalFraction ||
                        q.damage.chaosFraction != result.chaosFraction || q.damage.maxHealthLoss != result.maxHealthLoss);
                })) {
                std::erase_if(g_queued, same);
                return {};
            }
            g_queued.erase(it);
            return result;
        } catch (...) {
            return {};
        }
    }

    BloodLossRuntime::Observation::Observation(RE::Actor* target, const Damage& damage) noexcept :
        damage_(damage)
    {
        try {
            if (!target || (!damage.playerDamage && (!g_current || SkillExecution::IsInPluginDirectDamage()))) return;
            const auto epoch = g_epoch.load();
            const auto active = Current();
            if (!active || (damage.playerDamage && damage.generation != active->scene.generation)) return;
            id_ = target->GetFormID();
            if (!id_ || !Valid(target, id_, active->scene)) return;
            handle_ = target->GetHandle();
            if (!handle_) return;
            previous_ = g_current;
            for (outer_ = previous_; outer_; outer_ = outer_->previous_) {
                if (outer_->id_ == id_ && outer_->handle_ == handle_) break;
            }
            before_ = Health(target);
            // A nested event inside KillImpl must leave the lethal sample to its enclosing
            // damage call, which checks actual death after the engine finishes.
            if (!(before_ > 0.0) || !std::isfinite(before_) || target->IsDead()) return;
            // A weapon hit can synchronously apply an enchantment to the same actor. Finish
            // the outer portion first, then exclude the inner HP change from its remainder.
            if (outer_) outer_->Sample(target, false);
            else if (!damage.playerDamage) return;
            std::scoped_lock lock(g_mutex);
            if (g_epoch.load() != epoch) return;
            if (outer_) {
                serial_ = outer_->serial_;
            } else {
                auto& entry = g_entries[id_];
                if (entry.handle != handle_ || entry.scene != active->scene)
                    entry = { handle_, active->scene };
                if (entry.busy) {
                    // Different threads observed overlapping writes. Discard uncertain credit.
                    g_entries.erase(id_);
                    return;
                }
                entry.busy = true;
                serial_ = entry.serial = ++g_serial;
            }
            g_current = this;
        } catch (...) {
            // An optional observation must never suppress the original engine call.
        }
    }

    void BloodLossRuntime::Observation::Confirm(RE::Actor* target, float healthDamage) noexcept
    {
        // HandleHealthDamage is entered after the health write, before the engine dispatches
        // death. The caller has independently identified the player as the damage source.
        auto* scope = g_current;
        if (!scope || !scope->damage_.playerDamage || !target || target->GetFormID() != scope->id_ ||
            !std::isfinite(healthDamage) || !(healthDamage < 0.0f)) return;
        scope->confirmedLoss_ -= healthDamage;
        scope->lethal_ = Health(target) <= 0.0;
    }

    void BloodLossRuntime::Observation::Sample(RE::Actor* target, bool finish)
    {
        const auto active = Current();
        const bool valid = active && Valid(target, id_, active->scene);
        const double after = valid ? Health(target) : 0.0;
        const double maximum = valid ? target->GetActorValueMax(RE::ActorValue::kHealth) : 0.0;
        const bool dead = valid && target->IsDead();
        double leech = 0.0;
        double chaos = 0.0;
        {
            std::scoped_lock lock(g_mutex);
            const auto it = g_entries.find(id_);
            if (it == g_entries.end() || it->second.serial != serial_) return;
            auto& entry = it->second;
            if (!valid || entry.scene != active->scene || !std::isfinite(after)) {
                g_entries.erase(it);
                return;
            }
            if (damage_.playerDamage && confirmedLoss_ > 0.0) {
                entry.pool.Clamp(before_, maximum);
                const double observedBefore = std::min(before_, std::max(0.0, after) + confirmedLoss_);
                if (damage_.chaosFraction > 0.0 && damage_.maxHealthLoss > 0.0) {
                    // Nested writes can split one hit. Clamp their sum before sharing, excluding an execution.
                    const double loss = std::clamp(observedBefore - std::max(0.0, after), 0.0, damage_.maxHealthLoss);
                    damage_.maxHealthLoss -= loss;
                    chaos = loss * damage_.chaosFraction;
                }
                leech = entry.pool.Record(active->rules, observedBefore, after, maximum,
                    damage_.physicalFraction, damage_.damageOverTime, dead && lethal_);
            } else {
                entry.pool.Clamp(after, maximum);
            }
            if (finish && !outer_) entry.busy = false;
            if (dead || after <= 0.0 || (!entry.busy && !entry.pool.Amount())) g_entries.erase(it);
        }
        before_ = after;
        confirmedLoss_ = 0.0;
        lethal_ = false;
        if (chaos > 0.0) WarcryRuntime::OnChaosDamage(target, chaos, damage_.generation);
        if (leech > 0.0) {
            const auto& stats = *active->snapshot;
            const double poe = Core::MapSystem::EstimateVanillaHitPoe(leech, stats.exileLevel, *g_pack) *
                AilmentRuntime::VanillaHitDamageScale(stats.exileLevel);
            if (std::isfinite(poe)) PassiveRuntime::RecordLifeLeech(stats, poe, active->scene.generation);
        }
    }

    BloodLossRuntime::Observation::~Observation() noexcept
    {
        if (g_current != this) return;
        g_current = previous_;
        try {
            const auto actor = handle_.get();
            Sample(actor.get(), true);
            if (outer_) outer_->before_ = before_;
        } catch (...) {
            BloodLossRuntime::Forget(id_);
        }
    }

    void BloodLossRuntime::Update()
    {
        // Never hold the tracking lock across game calls. A hit or reset between observation
        // and publication changes the serial or erases the entry, invalidating the sample.
        std::vector<std::pair<RE::FormID, Entry>> tracked;
        {
            std::scoped_lock lock(g_mutex);
            if (g_entries.empty() && g_queued.empty()) return;
            tracked.reserve(g_entries.size());
            for (const auto& item : g_entries)
                if (!item.second.busy) tracked.push_back(item);
        }
        const auto active = Current();
        {
            // Give a copied HitData one full update cycle to arrive, then discard unmatched
            // metadata. No time limit applies to Blood Loss on a live, tracked enemy.
            std::scoped_lock lock(g_mutex);
            std::erase_if(g_queued, [&](const auto& q) { return q.seenUpdate || !active || q.scene != active->scene; });
            for (auto& q : g_queued) q.seenUpdate = true;
        }
        for (const auto& [id, entry] : tracked) {
            const auto actor = entry.handle.get();
            const bool valid = active && active->scene == entry.scene &&
                Valid(actor.get(), id, entry.scene) && !actor->IsDead();
            const double life = valid ? Health(actor.get()) : 0.0;
            const double maximum = valid ? actor->GetActorValueMax(RE::ActorValue::kHealth) : 0.0;
            std::scoped_lock lock(g_mutex);
            const auto it = g_entries.find(id);
            if (it == g_entries.end() || it->second.serial != entry.serial) continue;
            it->second.pool.Clamp(life, maximum);
            if (!(life > 0.0) || !it->second.pool.Amount()) g_entries.erase(it);
        }
    }
}
