#include "PCH.h"
#include "runtime/ElementalFieldRuntime.h"

#include "core/SkillSystem.h"
#include "core/BuffShow.h"
#include "runtime/FieldScene.h"
#include "runtime/FieldSpellRuntime.h"
#include "runtime/BowExpansionRuntime.h"
#include "runtime/InfusionRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/SoundEffects.h"

#include <cmath>
#include <mutex>
#include <unordered_map>

namespace SkyrimPoE::Runtime::ElementalFieldRuntime
{
    namespace
    {
        struct Pending
        {
            Core::ElementalField field;
            Core::FieldTimer timer;
            RE::NiPoint3 at;
            std::shared_ptr<const Core::TriggeredSpellCast> cast;
            Detonate explode{};
            std::uint64_t visual{};
        };
        struct Affected
        {
            RE::ActorHandle actor;
            Core::ElementalDebuffs debuffs;
        };
        struct State
        {
            FieldScene scene;
            std::vector<Pending> pending;
            std::unordered_map<RE::FormID, Affected> affected;
        };
        Core::StatEngine* g_engine{};
        const Core::DataPack* g_pack{};
        std::mutex g_lock;
        State g_state;
        std::atomic<std::uint64_t> g_epoch{};
        std::uint64_t g_nextVisual{};

        void Hold(const Pending& pending)
        {
            const float scale = static_cast<float>(pending.field.radius) / ModelEffects::kModelRadius;
            if (pending.field.bomb) {
                ModelEffects::Hold(ModelEffects::Owner::ElementalField, pending.visual, ModelEffects::kFrostBomb, pending.at, 1.0f);
            } else {
                ModelEffects::Hold(ModelEffects::Owner::ElementalField, pending.visual,
                    pending.field.chaosCurse ? ModelEffects::kDespairCircle : ModelEffects::kWeaknessCircle, pending.at, scale);
            }
        }

        const Core::ComputedSkillStats* FindStats(const Core::StatSnapshot& snapshot, std::uint64_t id)
        {
            for (const auto& slot : snapshot.slotStats) if (slot.gemInstanceId == id) return &slot;
            const auto it = snapshot.triggeredSpellStats.find(id);
            return it != snapshot.triggeredSpellStats.end() ? &it->second : nullptr;
        }

        std::optional<Core::ElementalField> Read(const Core::TriggeredSpellCast& live)
        {
            const auto stats = g_engine ? g_engine->GetSnapshot() : nullptr;
            if (!stats || stats->gemGeneration != 1 || !g_pack || !live.spellInstanceId) return {};
            const auto* slot = FindStats(*stats, live.spellInstanceId);
            if (!slot || slot->gemId != live.gemId) return {};
            const auto state = SaveLoad::GetStateCopy();
            const Core::GemInstance* gem = nullptr;
            for (const auto& item : state.slots) {
                if (!item.occupied) continue;
                if (item.gem.instanceId == live.spellInstanceId) gem = &item.gem;
                for (const auto& child : item.gem.socketedGems)
                    if (child.instanceId == live.spellInstanceId) gem = &child;
            }
            if (!gem || gem->gemId != live.gemId) return {};
            return Core::PrepareElementalField(*g_pack, *stats, *slot, *gem, live.gen1);
        }

        bool IsBomb(const Pending& p) { return p.field.bomb; }

        Core::FieldPlacement PlanLocked(const Core::ElementalField& field,
            const std::optional<FieldScene>& scene, std::uint64_t epoch)
        {
            std::optional<Core::FieldOccupancy> occupancy;
            if (scene && epoch == g_epoch.load() && scene->generation == CombatHooks::CombatGeneration()) {
                auto& current = occupancy.emplace();
                if (g_state.scene == *scene) {
                    current.pending = g_state.pending.size();
                    current.bombs = static_cast<std::size_t>(std::ranges::count_if(g_state.pending, IsBomb));
                }
            }
            return Core::PlanFieldPlacement(field, occupancy);
        }

        void Pulse(const FieldScene& scene, const Pending& p, unsigned count, std::uint64_t epoch, double late = 0)
        {
            auto field = p.field;
            field.duration -= late;
            if (!count || !(field.duration > 0)) return;
            for (const auto& actor : scene.Collect(p.at, field.radius)) {
                const auto id = actor->GetFormID();
                const auto map = MapDeviceRuntime::GetMapKillContext(id, 0);
                if (!field.CanAffect(map.rewardMonsterLevel ? map.rewardMonsterLevel : actor->GetLevel())) continue;
                const auto handle = actor->GetHandle();
                if (!handle) continue;
                const auto profile = MonsterRuntime::GetProfileCopy(id);
                const auto rarity = profile ? profile->rarity : Core::MonsterRarity::Normal;
                const bool unique = SkillExecution::IsBossOrDragon(actor.get());
                {
                    std::scoped_lock lock(g_lock);
                    if (epoch != g_epoch.load() || g_state.scene != scene) return;
                    auto& current = g_state.affected[id];
                    if (current.actor != handle) current = { handle, {} };
                    current.debuffs.Apply(field, count, rarity, unique);
                }
                if (!field.bomb) ModelEffects::Play(field.chaosCurse ? ModelEffects::kDespairHit : ModelEffects::kWeaknessHit,
                    actor->GetPosition() + RE::NiPoint3{ 0, 0, ModelEffects::ChestHeight(*actor) }, actor->GetScale(), Core::kCurseHitSec);
            }
        }
    }

    void ApplyCurse(const FieldScene& scene, RE::Actor* actor, const Core::ElementalField& curse)
    {
        if (!actor || curse.bomb || !scene.Eligible(actor)) return;
        const auto epoch = g_epoch.load();
        const auto id = actor->GetFormID();
        const auto map = MapDeviceRuntime::GetMapKillContext(id, 0);
        if (!curse.CanAffect(map.rewardMonsterLevel ? map.rewardMonsterLevel : actor->GetLevel())) return;
        const auto handle = actor->GetHandle();
        if (!handle) return;
        const auto profile = MonsterRuntime::GetProfileCopy(id);
        const bool unique = SkillExecution::IsBossOrDragon(actor);
        std::scoped_lock lock(g_lock);
        if (epoch != g_epoch.load() || scene.generation != CombatHooks::CombatGeneration()) return;
        if (g_state.scene != scene) {
            g_state = {};
            g_state.scene = scene;
        }
        auto& current = g_state.affected[id];
        if (current.actor != handle) current = { handle, {} };
        current.debuffs.Apply(curse, 1, profile ? profile->rarity : Core::MonsterRarity::Normal, unique);
    }

    void RefreshCurseAura(const FieldScene& scene, const RE::NiPoint3& at, const Core::ElementalField* curse)
    {
        const auto epoch = g_epoch.load();
        struct Target { RE::FormID id; RE::ActorHandle actor; Core::MonsterRarity rarity; bool unique; };
        std::vector<Target> targets;
        if (curse && curse->aura && !curse->bomb) {
            for (const auto& actor : scene.Collect(at, curse->radius)) {
                const auto id = actor->GetFormID();
                const auto map = MapDeviceRuntime::GetMapKillContext(id, 0);
                if (!curse->CanAffect(map.rewardMonsterLevel ? map.rewardMonsterLevel : actor->GetLevel())) continue;
                const auto handle = actor->GetHandle();
                if (!handle) continue;
                const auto profile = MonsterRuntime::GetProfileCopy(id);
                targets.push_back({ id, handle, profile ? profile->rarity : Core::MonsterRarity::Normal,
                    SkillExecution::IsBossOrDragon(actor.get()) });
            }
        }
        if (scene != FieldScene::Current()) return;
        std::scoped_lock lock(g_lock);
        if (epoch != g_epoch.load() || scene.generation != CombatHooks::CombatGeneration()) return;
        if (g_state.scene != scene) {
            if (targets.empty()) return;
            g_state = {};
            g_state.scene = scene;
        }
        // 같은 잠금 안에서 나간 적만 해제한다. 수동 저주와 노출은 유지한다.
        for (auto& [id, entry] : g_state.affected) entry.debuffs.RemoveAura();
        for (const auto& target : targets) {
            auto& current = g_state.affected[target.id];
            if (current.actor != target.actor) current = { target.actor, {} };
            current.debuffs.Apply(*curse, 1, target.rarity, target.unique);
        }
        std::erase_if(g_state.affected, [](const auto& entry) { return entry.second.debuffs.Empty(); });
    }

    void Initialize(Core::StatEngine* engine, const Core::DataPack* pack, const Core::Config* config)
    {
        g_engine = engine;
        g_pack = pack;
        FieldSpellRuntime::Initialize(engine, pack, config);
        Reset();
    }

    void Reset()
    {
        FieldSpellRuntime::Reset();
        std::scoped_lock lock(g_lock);
        ++g_epoch;
        g_state = {};
    }

    bool CanHandCast(const Core::StatSnapshot& stats, std::uint8_t slotIndex, const Core::SkillSlot& saved,
        const RE::NiPoint3& origin, const RE::NiPoint3& dir)
    {
        const auto epoch = g_epoch.load();
        if (!saved.occupied || slotIndex >= stats.slotStats.size() || !g_pack || !g_engine ||
            g_engine->GetSnapshot().get() != &stats) return false;
        const auto& slot = stats.slotStats[slotIndex];
        if (Core::IsPlacedSpell(Core::FieldKindOf(saved.gem.gemId)))
            return FieldSpellRuntime::Ready(stats, slot, saved.gem, origin, dir);
        const auto field = Core::PrepareElementalField(*g_pack, stats, slot, saved.gem, Core::BuildGen1CastData(slot));
        if (!field) return false;
        const auto scene = FieldScene::Current();
        std::scoped_lock lock(g_lock);
        return PlanLocked(*field, scene, epoch) != Core::FieldPlacement::Reject;
    }

    bool Cast(const Core::TriggeredSpellCast& live, const RE::NiPoint3& center, Detonate detonate,
        const RE::NiPoint3& origin, const RE::NiPoint3& dir)
    {
        const auto epoch = g_epoch.load();
        const auto scene = FieldScene::Current();
        if (!scene || !Core::IsElementalField(live.gemId) || !std::isfinite(center.x + center.y + center.z)) return false;
        if (Core::IsPlacedSpell(Core::FieldKindOf(live.gemId)))
            return FieldSpellRuntime::Cast(live, center, detonate, origin, dir);
        const auto field = Read(live);
        if (!field || (field->bomb && !detonate)) return false;
        Pending pending{ *field, {}, center, {}, detonate };
        std::uint64_t replaced{};
        if (field->bomb) {
            auto copy = std::make_shared<Core::TriggeredSpellCast>(live);
            for (auto& source : copy->gen1.sources) {
                // 냉각 계산만 4배. 실제 피해와 동결 축적에는 곱하지 않는다.
                source.ailments.chillEffectMorePct =
                    (100.0 + source.ailments.chillEffectMorePct) * (1.0 + field->chillMorePct / 100.0) - 100.0;
            }
            pending.cast = std::move(copy);
        }
        {
            std::scoped_lock lock(g_lock);
            const auto plan = PlanLocked(*field, scene, epoch);
            if (plan == Core::FieldPlacement::Reject) return false;
            if (g_state.scene != *scene) {
                g_state = {};
                g_state.scene = *scene;
            }
            auto& queue = g_state.pending;
            if (plan == Core::FieldPlacement::ReplaceBomb) {
                const auto previous = std::ranges::find_if(queue, IsBomb);
                replaced = previous->visual;
                queue.erase(previous);
            }
            pending.visual = ++g_nextVisual;
            queue.push_back(pending);
        }
        if (replaced) ModelEffects::Drop(ModelEffects::Owner::ElementalField, replaced);
        Hold(pending);
        if (field->bomb) {
            Pulse(*scene, pending, 1, epoch);
            ModelEffects::Play(ModelEffects::kFrostPulse, center,
                static_cast<float>(field->radius) / ModelEffects::kModelRadius, Core::kFrostPulseSec);
            SoundEffects::Play(Core::SoundCue::CastCold, center);
        } else {
            SoundEffects::Play(field->chaosCurse ? Core::SoundCue::CurseDespair : Core::SoundCue::CurseWeakness, center);
        }
        return true;
    }

    void Tick(double dt)
    {
        if (!(dt > 0) || !std::isfinite(dt)) return;
        const auto epoch = g_epoch.load();
        {
            std::scoped_lock lock(g_lock);
            // 직전 구간만 경과시킨다. 전염 대기열은 사망 때의 잔여 시간을 따로 정산한다.
            for (auto& [id, entry] : g_state.affected) entry.debuffs.Advance(dt);
            std::erase_if(g_state.affected, [](const auto& entry) { return entry.second.debuffs.Empty(); });
        }
        FieldSpellRuntime::Tick(dt);
        {
            std::scoped_lock lock(g_lock);
            if (epoch != g_epoch.load() || (g_state.pending.empty() && g_state.affected.empty())) return;
        }
        const auto scene = FieldScene::Current();
        const auto stats = g_engine ? g_engine->GetSnapshot() : nullptr;
        struct Work { Pending pending; Core::FieldTimer::Step step; };
        std::vector<Work> work;
        {
            std::scoped_lock lock(g_lock);
            if (epoch != g_epoch.load()) return;
            if (!stats || stats->gemGeneration != 1 || !scene || *scene != g_state.scene) {
                g_state = {};
                return;
            }
            work.reserve(g_state.pending.size());
            for (auto& p : g_state.pending) {
                const auto step = p.timer.Advance(p.field, dt);
                work.push_back({ p, step });
            }
            std::erase_if(g_state.pending, [](const auto& p) { return p.timer.elapsed >= p.field.delay; });
        }
        for (const auto& [p, step] : work) {
            if (epoch != g_epoch.load() || scene->generation != CombatHooks::CombatGeneration()) return;
            if (step.finish) ModelEffects::Drop(ModelEffects::Owner::ElementalField, p.visual);
            else Hold(p);
            if (!step.finish && !step.pulses) continue;
            if (scene != FieldScene::Current()) return;
            if (!p.field.bomb) {
                Pulse(*scene, p, 1, epoch, step.overflow);
                SoundEffects::Play(Core::SoundCue::MarkActivate, p.at);
                continue;
            }
            if (step.pulses) {
                Pulse(*scene, p, step.pulses, epoch, step.overflow);
                ModelEffects::Play(ModelEffects::kFrostPulse, p.at, static_cast<float>(p.field.radius) / ModelEffects::kModelRadius, Core::kFrostPulseSec);
                SoundEffects::Play(Core::SoundCue::FrostPulse, p.at);
            }
            if (step.finish && epoch == g_epoch.load() && p.explode(*p.cast, p.at, *scene, nullptr)) {
                ModelEffects::Play(ModelEffects::kFrostBombBurst, p.at, static_cast<float>(p.field.radius) / ModelEffects::kModelRadius,
                    Core::kFrostBombBurstSec);
                SoundEffects::Play(Core::SoundCue::FrostBomb, p.at);
                // infusions_have_infinite_pickup_range. 가득 찬 동안에는 폭발 지점에 남는다.
                if (epoch == g_epoch.load() && scene == FieldScene::Current())
                    InfusionRuntime::LeaveRemnants(Core::InfusionKind::Cold, 1, p.at, scene->generation, true,
                        p.cast->gen1.additionalRemnantChancePct, p.cast->gen1.remnantPickupRangeIncPct);
            }
        }
    }

    void ApplyResistance(RE::FormID actorId, Core::MonsterHitResistance& resistance, std::uint64_t generation, RE::Actor* actor)
    {
        if (!resistance.poe2) return;
        FieldSpellRuntime::Defence(actorId, resistance, generation, actor);
        const auto oil = BowExpansionRuntime::OilExposure(actorId);
        Affected effect;
        {
            std::scoped_lock lock(g_lock);
            const auto it = g_state.affected.find(actorId);
            if (generation == g_state.scene.generation && it != g_state.affected.end()) effect = it->second;
        }
        if (generation != CombatHooks::CombatGeneration()) return;
        if (actor && effect.actor && actor->GetHandle() != effect.actor) effect = {};
        effect.debuffs.AddTo(resistance, oil);
    }

    void OnDeath(RE::Actor* actor, std::uint64_t generation)
    {
        if (!actor) return;
        const auto id = actor->GetFormID();
        const auto handle = actor->GetHandle();
        std::optional<Core::ElementalField> curse;
        {
            std::scoped_lock lock(g_lock);
            if (generation == g_state.scene.generation) {
                const auto it = g_state.affected.find(id);
                if (it != g_state.affected.end() && it->second.actor == handle) {
                    curse = it->second.debuffs.SpreadingCurse();
                    g_state.affected.erase(it);
                }
            }
        }
        FieldSpellRuntime::Died(actor, generation, curse);
    }
}
