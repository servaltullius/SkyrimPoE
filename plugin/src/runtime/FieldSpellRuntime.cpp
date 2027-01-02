#include "PCH.h"
#include "runtime/FieldSpellRuntime.h"

#include "core/BuffShow.h"
#include "core/DamageConversion.h"
#include "core/MapSystem.h"
#include "core/SkillSystem.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BladePillarRuntime.h"
#include "runtime/CastShow.h"
#include "runtime/FieldScene.h"
#include "runtime/InfusionRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillMotion.h"
#include "runtime/SkillCues.h"
#include "runtime/SoundEffects.h"
#include "runtime/SwordActionRuntime.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace SkyrimPoE::Runtime::FieldSpellRuntime
{
    namespace
    {
        using Kind = Core::FieldKind;
        using Type = Core::DamageType;
        using Infusion = Core::InfusionKind;
        using CastData = Core::TriggeredSpellCast;
        using Point = RE::NiPoint3;
        using Actor = RE::NiPointer<RE::Actor>;
        using Handle = RE::ActorHandle;
        using Id = RE::FormID;
        constexpr std::size_t kFieldLimit = 64;
        constexpr double kUpdate = 0.10;
        constexpr double kDotStep = 0.25;
        constexpr auto kVisual = ModelEffects::Owner::FieldSpell;
        // 지대의 연출 번호(visual * 32 + 조각)와 겹치지 않게, 몸에 두르는 연출은 윗자리로 나눈다.
        constexpr std::uint64_t kOnBody = std::uint64_t{ 1 } << 62, kOnBodyVine = std::uint64_t{ 1 } << 61, kOvergrowth = std::uint64_t{ 1 } << 57;
        constexpr std::uint64_t kOnSelf = std::uint64_t{ 1 } << 60;

        struct Infection : Core::Contagion
        {
            std::uint64_t instance{};  // 사망 전파와 시체 재사용도 적용한 원래 젬을 따라간다.
        };
        struct Status
        {
            Handle actor;
            std::optional<Infection> infection;
            Core::WitherStacks wither;
            double magnitude{}, reducedDamage{};
            double wet{}, shock{}, freeze{};
            double slow{}, slowRemaining{};
        };
        struct Spread
        {
            Id dead{};
            Point at;
            Infection infection;
            std::optional<Core::ElementalField> curse;
            std::vector<Core::AilmentInstance> poisons;
            double chaosIgnite{}, igniteTime{};
        };
        struct Seed
        {
            Id target{};
            Handle actor;
            double remaining{};
            Point at;
            double total{};  // 터지는 데 필요한 피해 전부
        };
        struct Carrier { Handle body; Infection infection; };
        struct Transfer { Carrier source; Handle target; bool minion{}; };
        // arrives는 바닥의 덩굴이 그 적의 발밑에 닿는 때, until은 마지막 덩굴이 풀리는 때(주문을 쓴 뒤의 초)
        struct Vine { Handle actor; std::vector<double> expiry; double arrives{}, until{}; };
        constexpr double kClimbSec = 0.35;  // 몸을 타고 오르거나 땅으로 내려가는 시간
        // 이번 장에 덩굴이 감은 적과 덜 올라온 정도. 덩굴밭이 겹치면 가장 많이 올라온 쪽을 그린다. 주 갱신에서만 쓴다.
        std::unordered_map<Id, float> g_bound;
        struct Crystal { Point at; double life{}; std::unordered_set<std::uint64_t> shots; };
        struct Zone
        {
            Core::FieldSpell rules;
            CastData cast;
            ElementalFieldRuntime::Detonate explode{};
            Core::FieldClock clock;
            Core::StormTargetWindow rain;
            Point at, direction;
            double dotTime{}, controlTime{}, groundTime{};
            std::uint64_t visual{}, token{};
            AilmentRuntime::Surface surface;
            std::unordered_map<Id, double> blocked;
            std::unordered_map<Id, Vine> vines;
            std::vector<Crystal> crystals;
            std::vector<std::pair<Handle, Point>> pressed;  // 방벽의 결정에 걸려 밀려나는 적과 그 결정
            std::vector<Point> floor;  // 덩굴이 지나간 바닥. 100유닛마다 하나. 연출에만 쓴다
            double quietUntil{};  // 불덩이 소리를 다시 내는 때
            bool fire{}, cold{}, lightning{};
            bool overgrown{};  // 비에 젖어 더 자란 덩굴
            double fed{};      // 살아있는 폭탄이 삼킨 피해의 비율
            Point chest;       // 그 폭탄을 품은 가슴
            unsigned requested{};
            bool done{};
        };
        struct Tempest
        {
            std::uint64_t instance{};
            Point center;
            Core::FieldSpell rules;
            Core::TempestCost cost;
            double cooldown{}, remaining{};
            bool inside{};
            std::uint64_t serial{};
        };
        struct AuraClock { std::uint64_t instance{}; double next{}; };
        struct Contact { Point at; double radius{}, damage{}; bool shatter{}; Point from{}; std::uint64_t shot{}; };
        struct Shover { std::uint64_t wall{}; std::chrono::steady_clock::time_point until; };
        struct State
        {
            FieldScene scene;
            std::unordered_map<Id, Shover> shovers;  // 적을 미는 방벽. 주 갱신만 쓴다
            std::unordered_map<Id, Status> status;
            std::vector<Spread> spreads;
            std::vector<Carrier> carriers;
            std::vector<Transfer> transfers;
            std::vector<Contact> contacts;
            std::vector<std::shared_ptr<Zone>> zones;
            std::unordered_map<std::uint64_t, Seed> seeds;
            Tempest tempest;
            std::uint64_t lastPlacement{};
            std::array<std::uint64_t, kFieldLimit> damaged{};
            std::size_t nextDamage{};
            AuraClock wither, conflux;
            std::uint64_t curseAura{};
            Type element{ Type::Count };
            double more{}, auraNext{};
        };
        Core::StatEngine* g_engine{};
        Core::SkillSystem* g_skills{};
        const Core::DataPack* g_pack{};
        const Core::Config* g_config{};
        // 지속 지대는 주 갱신만 수정한다. 피해 훅과 사망 이벤트는 짧은 잠금 아래 값·핸들만 교환한다.
        std::mutex g_lock;
        State g_state;
        std::atomic<std::uint64_t> g_epoch{};
        std::uint64_t g_nextVisual{};

        double Roll()
        {
            thread_local std::mt19937 rng(std::random_device{}());
            return std::uniform_real_distribution<double>(0.0, 1.0)(rng);
        }

        Point Direction(Point vector)
        {
            const auto len = std::hypot(vector.x, vector.y);
            return len > 0.001f ? Point{ vector.x / len, vector.y / len, 0 } : Point{ 0, 1, 0 };
        }

        Point Floor(Point p)
        {
            const auto z = ProjectileRuntime::GroundZ(RE::PlayerCharacter::GetSingleton(), p);
            if (std::isfinite(z)) p.z = z;
            return p;
        }

        bool Current(const FieldScene& scene, std::uint64_t epoch)
        {
            return epoch == g_epoch.load() && scene == FieldScene::Current();
        }

        Status& TargetLocked(Id id, Handle handle)
        {
            auto& status = g_state.status[id];
            if (status.actor != handle) {
                status = {};
                status.actor = handle;
            }
            return status;
        }

        const Core::ComputedSkillStats* Find(const Core::StatSnapshot& stats, std::uint64_t id)
        {
            for (const auto& slot : stats.slotStats) if (slot.gemInstanceId == id) return &slot;
            const auto it = stats.triggeredSpellStats.find(id);
            return it == stats.triggeredSpellStats.end() ? nullptr : &it->second;
        }

        const Core::GemInstance* Find(const auto& slots, std::uint64_t id)
        {
            for (const auto& slot : slots) {
                if (!slot.occupied) continue;
                if (slot.gem.instanceId == id) return &slot.gem;
                for (const auto& child : slot.gem.socketedGems)
                    if (child.instanceId == id) return &child;
            }
            return nullptr;
        }

        unsigned Level(RE::Actor* actor)
        {
            const auto map = MapDeviceRuntime::GetMapKillContext(actor->GetFormID(), 0);
            return map.rewardMonsterLevel ? map.rewardMonsterLevel : actor->GetLevel();
        }

        Actor Aim(const FieldScene& scene, const Point& origin, const Point& dir)
        {
            auto target = ProjectileRuntime::FindAimed(ProjectileRuntime::AimedAt::Enemy, origin, dir);
            return target && scene.Eligible(target.get()) && target->GetHandle() ? target : Actor{};
        }

        bool HasRoomLocked(const FieldScene& scene, const Core::FieldSpell& field)
        {
            if (scene != g_state.scene) return true;
            if (field.kind == Kind::Tempest) return !g_state.tempest.inside;
            if (field.kind == Kind::Contagion || g_state.zones.size() < kFieldLimit) return true;
            if (field.kind == Kind::Wall || field.kind == Kind::Comet) return false;
            return std::ranges::count_if(g_state.zones, [&](const auto& z) { return z->rules.kind == field.kind; }) >=
                static_cast<std::ptrdiff_t>(field.limit);
        }

        // 장면이 바뀔 때도 기존 감속 장부를 통해 복원한다. 로드·해제 중에는 AilmentRuntime 자체 정리가 맡는다.
        void Refresh(const std::vector<Handle>& actors)
        {
            for (const auto& handle : actors) {
                const auto actor = handle.get();
                if (actor && !actor->IsDeleted()) AilmentRuntime::RefreshFieldSpeed(actor.get());
            }
        }

        void ChangeScene(const FieldScene& scene)
        {
            std::vector<Handle> restore;
            Tempest ended;
            {
                std::scoped_lock lock(g_lock);
                if (g_state.scene == scene) return;
                if (g_state.tempest.inside && g_state.scene.generation == CombatHooks::CombatGeneration())
                    ended = g_state.tempest;
                for (const auto& [id, s] : g_state.status) if (s.slow > 0) restore.push_back(s.actor);
                ++g_epoch;
                g_state = {};
                g_state.scene = scene;
            }
            if (ended.instance && g_skills) g_skills->StartCooldown(ended.instance, ended.cooldown);
            Refresh(restore);
        }

        void Slow(const FieldScene& scene, RE::Actor* actor, double ratio, double seconds)
        {
            const auto id = actor->GetFormID();
            const auto handle = actor->GetHandle();
            if (!handle || !(seconds > 0)) return;
            bool changed{};
            {
                std::scoped_lock lock(g_lock);
                if (scene != g_state.scene) return;
                auto& state = TargetLocked(id, handle);
                const auto value = std::clamp(ratio, 0.0, 1.0);
                if (value < state.slow && state.slowRemaining > 0) return;
                changed = value != state.slow;
                state.slow = value;
                state.slowRemaining = seconds;
            }
            if (changed) AilmentRuntime::RefreshFieldSpeed(actor);
        }

        // HP 또는 보호막이 실제로 줄어든 경우만 받는다. 적이 없어도 시전에 성공하는 지대와 구분한다.
        // 일반 플레이에서는 잠금·할당하지 않는다. 시험에서는 최근 서로 다른 젬만 한정해 기억한다.
        void RecordDamage(std::uint64_t instance, std::uint64_t epoch)
        {
            if (!instance || !SaveLoad::IsTestSessionOpen()) return;
            std::scoped_lock lock(g_lock);
            if (epoch != g_epoch.load() || g_state.scene.generation != CombatHooks::CombatGeneration()) return;
            auto& ids = g_state.damaged;
            if (std::ranges::find(ids, instance) == ids.end())
                ids[g_state.nextDamage++ % ids.size()] = instance;
        }

        void Infect(const FieldScene& scene, RE::Actor* actor, const Core::FieldSpell& rules, unsigned hops,
            std::uint64_t instance)
        {
            if (!scene.Eligible(actor)) return;
            const auto id = actor->GetFormID();
            const auto handle = actor->GetHandle();
            if (!handle) return;
            {
                std::scoped_lock lock(g_lock);
                if (scene != g_state.scene) return;
                auto& current = TargetLocked(id, handle).infection;
                auto incoming = current.value_or(Infection{});
                if (!incoming.Reapply(rules, hops)) return;
                incoming.instance = instance;
                current = incoming;
            }
            ModelEffects::Play(ModelEffects::kDespairHit, ModelEffects::BodyCenter(*actor), actor->GetScale(), Core::kCurseHitSec);
        }

        void SpreadFrom(const FieldScene& scene, const Spread& death, double dt, std::uint64_t epoch)
        {
            const auto& rules = death.infection.rules;
            auto curse = death.curse;
            if (curse) curse->duration -= dt;
            bool heard = false;
            for (const auto& target : scene.Collect(death.at, rules.radius)) {
                if (!Current(scene, epoch)) return;
                if (target->GetFormID() == death.dead) continue;
                if (!std::exchange(heard, true)) SoundEffects::Play(Core::SoundCue::Contagion, death.at);
                Infect(scene, target.get(), rules, death.infection.hops + 1, death.infection.instance);
                if (curse && curse->duration > 0) ElementalFieldRuntime::ApplyCurse(scene, target.get(), *curse);
                if (death.chaosIgnite > 0)
                    AilmentRuntime::SpreadChaosIgnite(target.get(), death.chaosIgnite, death.igniteTime, scene.generation);
                ProjectileRuntime::DrawPlagueStream(death.at, *target);
            }
            if (!death.poisons.empty() && Current(scene, epoch))
                (void)AilmentRuntime::SpreadPoisonsAround(death.at, static_cast<float>(rules.radius), death.dead,
                    death.poisons, rules.poisonTargets, 0, 0, &scene);
        }

        void Dot(RE::Actor* target, double poe, Type type, const Core::StatSnapshot& stats,
            std::uint64_t instance, std::uint64_t epoch)
        {
            if (!(poe > 0) || stats.passiveAilments.cannotDealDamageOverTime) return;
            const auto skyrim = Core::ConvertOffenseHit(poe, stats.exileLevel, *g_pack, *g_config);
            if (SkillExecution::DealDirectSkillDamage(target, skyrim, type, false, false, true,
                    std::nullopt, nullptr, nullptr, nullptr, false))
                RecordDamage(instance, epoch);
        }

        void PulseAuras(const FieldScene& scene, const Core::StatSnapshot& stats, double dt, std::uint64_t epoch);

        void UpdateStatus(const FieldScene& scene, double dt, const Core::StatSnapshot& stats, std::uint64_t epoch)
        {
            struct Tick { Handle actor; double damage; Id id; bool ended; std::uint64_t instance; };
            std::vector<Tick> dots;
            std::vector<std::pair<Handle, double>> decay;
            std::vector<Handle> infected, soaked;
            std::vector<Handle> restore;
            std::vector<Spread> spreads;
            std::vector<Transfer> transfers;
            {
                std::scoped_lock lock(g_lock);
                if (epoch != g_epoch.load()) return;
                spreads.swap(g_state.spreads);
                transfers.swap(g_state.transfers);
                for (auto& [id, s] : g_state.status) {
                    s.wither.Advance(dt);
                    s.wet = std::max(0.0, s.wet - dt);
                    if (s.wet > 0) soaked.push_back(s.actor);
                    if (s.slow > 0 && (s.slowRemaining -= dt) <= 0) {
                        restore.push_back(s.actor);
                        s.slow = 0;
                    }
                    if (!s.infection) continue;
                    auto& dot = *s.infection;
                    if (dot.remaining <= 0) {
                        s.infection.reset();
                        continue;
                    }
                    if (dot.Advance(dt, kDotStep)) {
                        dots.push_back({ s.actor, std::exchange(dot.pendingDamage, 0.0), id, dot.remaining <= 0, dot.instance });
                    }
                    if (dot.remaining > 0) infected.push_back(s.actor);
                    if (const auto fraction = dot.DecayFraction(); fraction > 0) decay.emplace_back(s.actor, fraction);
                }
                std::erase_if(g_state.status, [](const auto& entry) {
                    const auto& s = entry.second;
                    return !s.infection && s.wet <= 0 && s.slow <= 0 && s.wither.Count() == 0;
                });
            }
            Refresh(restore);
            if (!Current(scene, epoch)) return;
            // 이전 중첩 만료 후, 이번 프레임의 피해 전에 현재 장착과 범위를 반영한다.
            PulseAuras(scene, stats, dt, epoch);
            // 전염이 이어지는 동안 몸에 연기를 두른다. 떼로 걸리면 앞의 몇에게만 그린다.
            constexpr std::size_t kSmoking = 14;
            for (std::size_t i = 0; i < std::min(infected.size(), kSmoking); ++i) {
                const auto actor = infected[i].get();
                if (!actor || !scene.Eligible(actor.get())) continue;
                ModelEffects::Hold(kVisual, kOnBody | actor->GetFormID(), ModelEffects::kContagion, ModelEffects::BodyFeet(*actor), actor->GetScale());
            }
            for (std::size_t i = 0; i < std::min(soaked.size(), kSmoking); ++i) {
                const auto actor = soaked[i].get();
                if (actor && scene.Eligible(actor.get())) SkillCues::Cover(SkillCues::Coat::Water, *actor);
            }
            // keywordpopups.Decay: 자체 피해·저항 변화 없이 누적만 표시한다. 전염이 끝나면 Hold도 끝난다.
            for (const auto& [handle, fraction] : decay) {
                if (!Current(scene, epoch)) return;
                const auto actor = handle.get();
                if (!actor || !scene.Eligible(actor.get())) continue;
                ModelEffects::Hold(kVisual, (std::uint64_t{ 1 } << 63) | actor->GetFormID(), ModelEffects::kDecayCoat,
                    ModelEffects::BodyCenter(*actor), actor->GetScale() * static_cast<float>(0.35 + 0.65 * fraction));
            }
            for (const auto& death : spreads) if (Current(scene, epoch)) SpreadFrom(scene, death, dt, epoch);
            for (const auto& hit : transfers) {
                if (!Current(scene, epoch)) return;
                const auto target = hit.target.get();
                if (!target || !scene.Eligible(target.get())) continue;
                if (hit.minion) {
                    const auto actor = hit.source.body.get();
                    if (!actor || actor->IsDeleted() || actor->IsDead() || FieldScene::World(actor.get()) != scene.world ||
                        !actor->IsCommandedActor() || actor->GetCommandingActor().get() != RE::PlayerCharacter::GetSingleton()) continue;
                    const auto* state = actor->AsActorState();
                    if (!state || !state->IsReanimated()) continue;
                }
                Infect(scene, target.get(), hit.source.infection.rules, hit.source.infection.hops, hit.source.infection.instance);
            }
            for (const auto& tick : dots) {
                if (!Current(scene, epoch)) return;
                const auto actor = tick.actor.get();
                if (actor && scene.Eligible(actor.get())) Dot(actor.get(), tick.damage, Type::Chaos, stats, tick.instance, epoch);
                if (tick.ended) {
                    // 마지막 틱의 동기 사망은 전파한다. 그 뒤 들어오는 별도 적중에는 남기지 않는다.
                    std::scoped_lock lock(g_lock);
                    if (epoch != g_epoch.load()) return;
                    const auto it = g_state.status.find(tick.id);
                    if (it != g_state.status.end() && it->second.actor == tick.actor &&
                        it->second.infection && it->second.infection->remaining <= 0)
                        it->second.infection.reset();
                }
            }
        }

        void PulseAuras(const FieldScene& scene, const Core::StatSnapshot& stats, double dt, std::uint64_t epoch)
        {
            bool present{};
            std::uint64_t blasphemy{};
            for (const auto& slot : stats.slotStats) {
                if (!slot.auraActive || Core::FieldKindOf(slot.gemId) < Kind::Blasphemy) continue;
                present = true;
                if (Core::FieldKindOf(slot.gemId) == Kind::Blasphemy) blasphemy = slot.gemInstanceId;
            }
            double step{};
            bool changedAura{};
            Type favoured{ Type::Count };
            {
                std::scoped_lock lock(g_lock);
                if (epoch != g_epoch.load()) return;
                if (present) favoured = g_state.element;
                changedAura = std::exchange(g_state.curseAura, blasphemy) != blasphemy;
                if (!present) {
                    g_state.wither = {};
                    g_state.conflux = {};
                    g_state.element = Type::Count;
                    g_state.auraNext = 0;
                } else {
                    g_state.auraNext += dt;
                    if (changedAura || g_state.auraNext >= kUpdate) step = std::max(1e-6, std::exchange(g_state.auraNext, 0.0));
                }
            }
            // 원소 융합이 지금 키우는 원소를 허리 둘레에 띄운다. 몸을 따라가야 하므로 갱신마다 옮긴다.
            if (favoured != Type::Count) {
                const auto* player = RE::PlayerCharacter::GetSingleton();
                ModelEffects::Hold(kVisual, kOnSelf, favoured == Type::Cold ? ModelEffects::kConfluxCold :
                    favoured == Type::Lightning ? ModelEffects::kConfluxLightning : ModelEffects::kConfluxFire,
                    player->GetPosition() + Point{ 0, 0, 60.0f * player->GetScale() }, player->GetScale());
            }
            if (changedAura && !blasphemy) ElementalFieldRuntime::RefreshCurseAura(scene, {}, nullptr);
            if (!present || !step) return;
            const auto state = SaveLoad::GetStateCopy();
            const auto at = RE::PlayerCharacter::GetSingleton()->GetPosition();
            bool withering{}, conflux{};
            std::optional<Core::ElementalField> projection;
            for (std::size_t i = 0; i < stats.slotStats.size(); ++i) {
                const auto& slot = stats.slotStats[i];
                if (!slot.auraActive || Core::FieldKindOf(slot.gemId) < Kind::Blasphemy || !state.slots[i].occupied) continue;
                const auto& gem = state.slots[i].gem;
                const auto rules = Core::ReadFieldSpell(*g_pack, gem, stats, slot);
                if (!rules || !Current(scene, epoch)) continue;
                const auto& s = *rules;
                if (s.kind == Kind::Blasphemy) {
                    const auto sockets = std::min<std::size_t>(gem.socketCount, gem.socketedGems.size());
                    for (std::size_t j = 0; j < sockets; ++j) {
                        const auto& child = gem.socketedGems[j];
                        if (!Core::IsFieldCurse(child.gemId)) continue;
                        const auto it = stats.triggeredSpellStats.find(child.instanceId);
                        if (it == stats.triggeredSpellStats.end()) continue;
                        const auto& spell = it->second;
                        auto curse = Core::PrepareElementalField(*g_pack, stats, spell, child, Core::BuildGen1CastData(spell));
                        if (!curse) continue;
                        curse->initialPct *= s.curseFactor;
                        curse->radius += s.radius * spell.areaMult;
                        curse->aura = true;
                        projection = *curse;
                        break;
                    }
                } else if (s.kind == Kind::Withering && !withering) {
                    withering = true;
                    double next{};
                    {
                        std::scoped_lock lock(g_lock);
                        if (epoch != g_epoch.load()) return;
                        auto& pulse = g_state.wither;
                        if (pulse.instance != gem.instanceId) pulse = { gem.instanceId, s.period };
                        next = pulse.next - step;
                        pulse.next = next > 0 ? next : s.period + std::fmod(next, s.period);
                    }
                    if (next > 0) continue;
                    std::vector<Actor> withered;
                    for (const auto& actor : scene.Collect(at, s.radius)) {
                        const auto id = actor->GetFormID();
                        const auto handle = actor->GetHandle();
                        if (!handle) continue;
                        std::scoped_lock lock(g_lock);
                        if (epoch != g_epoch.load()) return;
                        auto& affected = TargetLocked(id, handle);
                        affected.magnitude = stats.passiveAilments.witherMagnitudeIncPct;
                        affected.reducedDamage = stats.passiveAilments.witherEnemyDamageReductionPct;
                        for (double late = std::fmod(-next, s.period); late <= -next + 1e-9 && late < s.duration; late += s.period)
                            affected.wither.Apply(s.duration - late);
                        withered.push_back(actor);
                    }
                    for (std::size_t j = 0; j < std::min<std::size_t>(withered.size(), 8); ++j)
                        ModelEffects::Play(ModelEffects::kDespairHit, ModelEffects::BodyCenter(*withered[j]), withered[j]->GetScale() * 0.6f, Core::kCurseHitSec);
                } else if (s.kind == Kind::Conflux && !conflux) {
                    conflux = true;
                    bool changed{};
                    Type element;
                    {
                        std::scoped_lock lock(g_lock);
                        if (epoch != g_epoch.load()) return;
                        auto& cycle = g_state.conflux;
                        if (cycle.instance != gem.instanceId) cycle = { gem.instanceId, 0 };
                        if ((cycle.next -= step) <= 0) {
                            cycle.next = s.duration + std::fmod(cycle.next, s.duration);
                            // 같은 원소가 연속해서 뽑힐 수도 있다.
                            g_state.element = static_cast<Type>(1u + static_cast<unsigned>(Roll() * 3.0));
                            changed = true;
                        }
                        g_state.more = s.confluxMorePct;
                        element = g_state.element;
                    }
                    if (changed) ModelEffects::PlayOnPlayer(element == Type::Cold ? ModelEffects::kSnapCold :
                        element == Type::Lightning ? ModelEffects::kSnapLightning : ModelEffects::kSnapFire, 42.0f, 0.55f, 1.0f);
                }
            }
            if (blasphemy && Current(scene, epoch))
                ElementalFieldRuntime::RefreshCurseAura(scene, at, projection ? &*projection : nullptr);
            std::scoped_lock lock(g_lock);
            if (epoch != g_epoch.load()) return;
            if (!withering) g_state.wither = {};
            if (!conflux) {
                g_state.conflux = {};
                g_state.element = Type::Count;
            }
        }

        bool InsideTempest(const Tempest& tempest, RE::PlayerCharacter* player)
        {
            return player && tempest.inside && player->GetPosition().GetDistance(tempest.center) <= tempest.rules.radius;
        }

        bool TempestSlot(const Core::ComputedSkillStats* slot)
        {
            return slot && Core::FieldKindOf(slot->gemId) == Kind::Tempest && g_config &&
                (!g_config->enforceGemRequirements || slot->requirementMet);
        }

        Core::TempestCost::Payment TempestPayment(const Core::StatSnapshot& stats, const Core::ComputedSkillStats& slot,
            RE::PlayerCharacter* player, const Core::TempestCost& cost = {}, double seconds = 0)
        {
            auto* av = player ? player->AsActorValueOwner() : nullptr;
            if (!av || !TempestSlot(&slot)) return { .expiredFor = seconds };
            const auto health = slot.lifePercentPerMinute > 0 ?
                av->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(stats, player) : 0.0;
            return cost.Settle(stats, slot, CombatHooks::GetBaseSkyrimMaxMagicka(player),
                av->GetPermanentActorValue(RE::ActorValue::kHealth), CombatHooks::SpendableMagicka(*av), health, seconds);
        }

        void UpdateTempest(const FieldScene& scene, const Core::StatSnapshot& stats, double dt, std::uint64_t epoch)
        {
            Tempest buff;
            {
                std::scoped_lock lock(g_lock);
                if (!g_state.tempest.instance) return;
                buff = g_state.tempest;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* av = player ? player->AsActorValueOwner() : nullptr;
            const auto* slot = Find(stats, buff.instance);
            const bool valid = TempestSlot(slot);
            double elapsed = buff.inside ? 0.0 : dt;
            if (buff.inside && valid && av && InsideTempest(buff, player)) {
                const auto payment = TempestPayment(stats, *slot, player, buff.cost, dt);
                if (!Current(scene, epoch)) return;
                if (payment.mana > 0) CombatHooks::SpendMagicka(*av, payment.mana);
                if (payment.life > 0 && Current(scene, epoch)) {
                    const auto owed = PassiveRuntime::SpendOverflow(stats, player, payment.life, scene.generation);
                    if (owed > 0) av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage,
                        RE::ActorValue::kHealth, -static_cast<float>(owed));
                }
                if (!Current(scene, epoch)) return;
                if (payment.active) {
                    // skill_cooldown_does_not_tick. 유지 중에는 대기 시간을 회복하지 않는다.
                    if (g_skills) g_skills->StartCooldown(buff.instance, buff.cooldown);
                    ModelEffects::Hold(kVisual, 0, ModelEffects::kManaTempest, buff.center,
                        static_cast<float>(buff.rules.radius / ModelEffects::kModelRadius));
                    return;
                }
                elapsed = payment.expiredFor;
            }
            const bool ended = buff.inside;
            {
                std::scoped_lock lock(g_lock);
                if (epoch != g_epoch.load() || g_state.tempest.instance != buff.instance) return;
                auto& current = g_state.tempest;
                current.inside = false;
                current.remaining = (ended ? buff.rules.linger : current.remaining) - elapsed;
                if (!valid || current.remaining <= 0) current = {};
            }
            if (ended && g_skills) {
                if (buff.cooldown > elapsed) g_skills->StartCooldown(buff.instance, buff.cooldown - elapsed);
                else g_skills->ResetCooldown(buff.instance);
            }
        }

        // statSetIndex는 1부터 시작한다. 주입으로 추가되는 피해원은 기본 피해원의 자리를 덮지 않는다.
        const Core::Gen1CastSource* Source(const CastData& cast, unsigned index)
        {
            const auto find = [index](const auto& sources) -> const Core::Gen1CastSource* {
                for (const auto& src : sources) if (src.statSetIndex == index) return &src;
                return nullptr;
            };
            if (const auto* src = find(cast.gen1.sources)) return src;
            return cast.gen1.infusion ? find(cast.gen1.infusion->sources) : nullptr;
        }

        CastData WithSource(const CastData& original, Core::Gen1CastSource source, double radius, double factor = 1.0)
        {
            auto copy = Core::Gen1SourceHitCast(original, source);
            source.role = Core::DamageSourceRole::Primary;
            if (radius > 0) source.radiusSkyrim = radius;
            copy.gen1.sources.push_back(std::move(source));
            if (factor != 1.0) Core::ScaleGen1Cast(copy.gen1, std::max(0.0, factor), 1.0);
            return copy;
        }

        void Blast(Zone& z, const Point& at, const FieldScene& scene, const Core::Gen1CastSource* src,
            double radius, double factor = 1.0)
        {
            if (!src || !z.explode || !Current(scene, z.token)) return;
            const auto cast = WithSource(z.cast, *src, radius, factor);
            if (Current(scene, z.token) && z.explode(cast, at, scene, z.rules.kind == Kind::Firestorm ? &z.rain : nullptr))
                RecordDamage(z.cast.spellInstanceId, z.token);
        }

        bool Hit(const CastData& cast, RE::Actor* actor, std::uint64_t epoch)
        {
            if (!ProjectileRuntime::HitFieldTarget(cast, actor)) return false;
            RecordDamage(cast.spellInstanceId, epoch);
            return true;
        }

        // 기존 밀치기와 같은 엔진 경로를 쓴다. 당기는 힘은 적을 기준으로 중심을 반대편에 둔다.
        void Push(RE::Actor* actor, const Point& from, double magnitude)
        {
            if (!actor || actor->IsInKillMove() || actor->IsInRagdollState() || !actor->Is3DLoaded() || actor->IsDead() ||
                (!actor->IsPlayerRef() && SkillExecution::IsBossOrDragon(actor))) return;
            auto* process = actor->GetActorRuntimeData().currentProcess;
            if (process && magnitude > 0) process->KnockExplosion(actor, from, static_cast<float>(magnitude));
        }

        constexpr float kOrbHeight = 95.0f;   // 폭풍 보주가 떠 있는 높이. 번개도 여기서 나간다
        constexpr float kVineStep = 100.0f;  // 덩굴 모델 하나의 길이
        constexpr double kVineSpeed = 850.0;

        void Draw(const Zone& z)
        {
            const auto& r = z.rules;
            const auto hold = [&](const char* model, Point at, float scale, std::uint64_t index = 0, float yaw = 0.0f, const Core::FloorNormal& up = {}) {
                ModelEffects::Hold(kVisual, z.visual * 32 + index, model, at, scale, yaw, up);
            };
            // 모델의 +Y가 향할 방향
            const auto yawTo = [](const Point& way) { return std::atan2(-way.x, way.y); };
            const float scale = static_cast<float>(r.radius / ModelEffects::kModelRadius);
            switch (r.kind) {
            case Kind::Tornado:
                hold(ModelEffects::kTornado, z.at, scale);
                SoundEffects::Hold(Core::SoundCue::TornadoLoop, z.at);
                // 삼킨 지면의 원소가 바람에 섞인다.
                if (z.surface.fire.TotalAverage() > 0) hold(ModelEffects::kTornadoFire, z.at, scale, 1);
                if (z.surface.cold) hold(ModelEffects::kTornadoCold, z.at, scale, 2);
                break;
            case Kind::Comet:
                hold(z.cast.gen1.infused ? ModelEffects::kCometFallFire : ModelEffects::kCometFall,
                    z.at + Point{ 0, 0, static_cast<float>(950 * (r.delay - z.clock.elapsed)) }, 1.0f);
                break;
            case Kind::Orb:
                hold(ModelEffects::kStormOrb, z.at + Point{ 0, 0, kOrbHeight }, 1.0f);
                hold(ModelEffects::kStormGround, z.at, scale, 1);
                break;
            case Kind::Wall:
                for (std::size_t i = 0; i < z.crystals.size(); ++i) {
                    if (z.crystals[i].life <= 0) continue;
                    const Point buried{ 0, 0, Core::OfferingBuried(z.clock.elapsed - r.delay) };
                    hold(ModelEffects::kIceWall[(z.visual + i * 2) % std::size(ModelEffects::kIceWall)], z.crystals[i].at - buried, 1.0f, i, yawTo(z.direction));
                    // 번개 주입을 머금은 벽은 군데군데 번개가 튄다.
                    if (z.lightning && i % 3 == 1) hold(ModelEffects::kStormSpark, z.crystals[i].at + Point{ 0, 0, 92 }, 1.0f, 24 + i / 3);
                }
                break;
            // 삼킨 피해만큼 부푼다.
            case Kind::LivingBomb: hold(ModelEffects::kLivingBomb, z.chest, 0.8f + 0.5f * static_cast<float>(z.fed)); break;
            case Kind::Thunderstorm: hold(ModelEffects::kRainfall, z.at, scale); break;
            case Kind::Entangle:
                for (std::size_t i = 0; i + 1 < z.floor.size() && i < 32; ++i) {
                    // 비탈을 따라 눕히고, 한 토막씩 앞뒤를 바꿔 같은 모양이 되풀이되지 않게 한다.
                    const bool back = i % 2 != 0;
                    const auto& from = z.floor[back ? i + 1 : i];
                    const auto delta = z.floor[back ? i : i + 1] - from;
                    const auto reach = Core::ReachTo(delta.x, delta.y, delta.z);
                    if (!reach) continue;
                    const auto length = static_cast<float>(reach->length / kVineStep);
                    hold(ModelEffects::kVine, from, length, i, yawTo(delta), reach->up);
                    // 비에 젖으면 뿌리 위로 굵은 줄기와 꽃이 솟는다.
                    if (z.overgrown)
                        ModelEffects::Hold(kVisual, kOvergrowth | (z.visual * 32 + i), ModelEffects::kVineOver, from, length, yawTo(delta), reach->up);
                }
                for (const auto& [id, vine] : z.vines) {
                    const auto actor = vine.actor.get();
                    if (!actor || actor->IsDead() || !actor->Is3DLoaded()) continue;
                    // 바닥의 덩굴이 닿은 뒤에 땅에서 올라와 감고, 풀리면 땅으로 내려간다.
                    const auto climbed = std::clamp((z.clock.elapsed - vine.arrives) / kClimbSec, 0.0, 1.0);
                    const auto sunk = std::clamp((z.clock.elapsed - vine.until) / kClimbSec, 0.0, 1.0);
                    if (climbed <= 0.0 || sunk >= 1.0) continue;
                    const auto left = static_cast<float>(std::min(1.0, (1.0 - climbed) * (1.0 - climbed) + sunk * sunk));
                    const auto [bound, fresh] = g_bound.try_emplace(id, left);
                    if (!fresh) bound->second = std::min(bound->second, left);
                }
                break;
            default: break;
            }
        }

        // 적마다 감긴 모양과 방향이 다르다.
        void DrawBound()
        {
            constexpr float kTall = 118.0f, kTurn = 2.4f;
            for (const auto& [id, left] : g_bound) {
                const auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!actor) continue;
                ModelEffects::Hold(kVisual, kOnBodyVine | id, ModelEffects::kVineBind[id % std::size(ModelEffects::kVineBind)],
                    ModelEffects::BodyFeet(*actor) - Point{ 0, 0, kTall * left * actor->GetScale() }, actor->GetScale(), kTurn * static_cast<float>(id % 17));
            }
        }

        void Tornado(Zone& z, const FieldScene& scene, const Core::StatSnapshot& stats, double active)
        {
            auto& s = z.rules;
            z.dotTime += active;
            z.controlTime += active;
            z.groundTime += active;
            const bool dot = z.dotTime >= kDotStep || z.clock.elapsed >= s.duration;
            if (z.controlTime < s.period && !dot) return;
            const auto movement = std::exchange(z.controlTime, 0.0);
            const bool surface = z.groundTime >= 0.5;
            if (surface) z.groundTime = 0;
            const auto seconds = dot ? std::exchange(z.dotTime, 0.0) : 0;
            const auto overlapping = AilmentRuntime::OverlappingGround(z.at, static_cast<float>(s.radius), scene.generation);
            if (overlapping.fire.TotalAverage() > z.surface.fire.TotalAverage()) z.surface.fire = overlapping.fire;
            z.surface.cold |= overlapping.cold;
            auto targets = scene.Collect(z.at, s.radius);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!targets.empty()) {
                const auto nearest = std::ranges::min_element(targets, {}, [&](const auto& a) {
                    return z.at.GetSquaredDistance(a->GetPosition());
                });
                const auto delta = (*nearest)->GetPosition() - z.at;
                const auto distance = std::min(delta.Length(), static_cast<float>(movement * 180.0 * (1 + s.movePct / 100.0)));
                const auto dir = Direction(delta);
                const auto next = z.at + dir * distance;
                const auto floor = ProjectileRuntime::GroundZ(player, next);
                if (std::isfinite(floor) && std::abs(floor - z.at.z) < 60 && ProjectileRuntime::WallDistance(player,
                    z.at + Point{ 0, 0, 48 }, dir, distance) >= distance) z.at = { next.x, next.y, floor };
            }
            const auto area = stats.nativeHits.IncreasedPct(Core::NativeHitKind{ .area = true });
            for (const auto& target : targets) {
                if (!Current(scene, z.token)) return;
                const auto id = target->GetFormID();
                const auto at = target->GetPosition();
                const auto distance = z.at.GetDistance(at);
                Slow(scene, target.get(), (s.slowPct / 100.0) * std::min(1.0, distance / s.radius), s.period + 0.10);
                if (distance > 65 && z.blocked[id] <= z.clock.elapsed) {
                    const auto away = Direction(at - z.at);
                    const auto clear = ProjectileRuntime::WallDistance(player, z.at + Point{ 0, 0, 42 }, away, distance);
                    if (clear >= distance - 32) Push(target.get(), at + away * 55.0f, s.pullPct / 100.0);
                    z.blocked[id] = z.clock.elapsed + (clear >= distance - 32 ? 0.30 : s.failedPullCooldown);
                }
                if (surface && (z.surface.cold || z.surface.fire.TotalAverage() > 0)) {
                    Core::SkillAilmentModifiers ground;
                    ground.skipHeavyStun = true;
                    ground.ignitedGround = z.surface.fire.TotalAverage() > 0;
                    ground.chilledGroundSeconds = z.surface.cold ? 1.0 : 0;
                    (void)AilmentRuntime::ApplyPlayerHitAilments(target.get(), z.surface.fire, false, AilmentRuntime::HitKind::Spell,
                        0, false, 0, 0, 0, ground.ignitedGround, 0, ground, nullptr, false, {}, scene.generation);
                }
                if (!dot) continue;
                Dot(target.get(), seconds * s.dotPerSec, Type::Physical, stats, z.cast.spellInstanceId, z.token);
                if (stats.dealNoElemental) continue;
                for (auto element : { Type::Cold, Type::Fire }) {
                    if (element == Type::Cold ? !z.surface.cold : z.surface.fire.TotalAverage() <= 0) continue;
                    if (!Current(scene, z.token) || !scene.Eligible(target.get())) break;
                    Dot(target.get(), seconds * s.elementalPerSec * std::max(0.0, 1.0 +
                        area[static_cast<std::size_t>(element)] / 100.0), element, stats, z.cast.spellInstanceId, z.token);
                }
            }
        }

        void Entangle(Zone& z, const FieldScene& scene, bool wet)
        {
            const auto& s = z.rules;
            const auto* vine = Source(z.cast, 2);
            if (!vine) return;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto length = std::min(static_cast<float>(s.radius),
                ProjectileRuntime::WallDistance(player, z.at + Point{ 0, 0, 35 }, z.direction, static_cast<float>(s.radius)));
            const auto reach = std::min(length, static_cast<float>(z.clock.elapsed * kVineSpeed));
            // 덩굴 연출이 따라갈 바닥. 뻗은 만큼만 잰다.
            while (z.floor.size() < static_cast<std::size_t>(reach / kVineStep) + 1)
                z.floor.push_back(Floor(z.at + z.direction * (kVineStep * static_cast<float>(z.floor.size()))));
            auto targets = scene.Collect(z.at + z.direction * (reach * 0.5f), reach * 0.5 + std::max(s.secondaryRadius, vine->radiusSkyrim));
            const auto lash = WithSource(z.cast, *vine, vine->radiusSkyrim);
            for (const auto& target : targets) {
                if (!Current(scene, z.token)) return;
                const auto id = target->GetFormID();
                const auto pos = target->GetPosition();
                const auto delta = pos - z.at;
                const auto along = std::clamp(delta.x * z.direction.x + delta.y * z.direction.y, 0.0f, reach);
                const auto nearest = Floor(z.at + z.direction * along);
                const auto distance = nearest.GetDistance(pos);
                if (distance <= s.secondaryRadius && !z.blocked.contains(id)) {
                    z.blocked[id] = s.duration;
                    (void)Hit(z.cast, target.get(), z.token);
                }
                if (distance > vine->radiusSkyrim || !scene.Eligible(target.get())) continue;
                auto& current = z.vines[id];
                const auto handle = target->GetHandle();
                if (handle != current.actor)
                    current = { handle, {}, std::max(z.clock.elapsed, (delta.x * z.direction.x + delta.y * z.direction.y) / kVineSpeed) };
                std::erase_if(current.expiry, [&](double expiry) { return expiry <= z.clock.elapsed; });
                // 다 내려간 덩굴은 처음처럼 다시 올라온다.
                if (z.clock.elapsed > current.until + kClimbSec) current.arrives = std::max(current.arrives, z.clock.elapsed);
                if (current.expiry.size() < s.vines + (wet ? s.extraVines : 0)) {
                    current.until = z.clock.elapsed + s.vineDuration;
                    current.expiry.push_back(current.until);
                    (void)Hit(lash, target.get(), z.token);
                }
                if (!target->IsDead()) Slow(scene, target.get(), s.vineSlowPct * current.expiry.size() / 100.0, s.period + 0.08);
            }
        }

        void Orb(Zone& z, const FieldScene& scene)
        {
            const auto& s = z.rules;
            const auto* primary = Core::FindGen1Source(z.cast.gen1, Core::DamageSourceRole::Primary);
            if (!primary || z.clock.fired >= s.strikes) return;
            Point from = z.at + Point{ 0, 0, kOrbHeight };
            std::unordered_set<Id> struck;
            for (unsigned link = 0; link <= primary->chainCount && Current(scene, z.token); ++link) {
                auto nearby = scene.Collect(from, link ? s.chainRange : s.radius);
                std::erase_if(nearby, [&](const auto& target) { return struck.contains(target->GetFormID()); });
                if (nearby.empty()) break;
                const auto best = std::ranges::min_element(nearby, {}, [&](const auto& target) {
                    return target->GetPosition().GetSquaredDistance(from);
                });
                auto* target = best->get();
                struck.insert(target->GetFormID());
                const auto to = ModelEffects::BodyCenter(*target);
                ProjectileRuntime::DrawArcBolt(from, to);
                BladePillarRuntime::OnLightningBeam(from, to);
                (void)Hit(z.cast, target, z.token);
                from = to;
            }
            if (!struck.empty()) ++z.clock.fired;
        }

        void Storm(Zone& z, const FieldScene& scene)
        {
            const auto& s = z.rules;
            if (s.kind == Kind::Thunderstorm) {
                auto enemies = scene.Collect(z.at, s.radius);
                for (const auto& actor : enemies) {
                    if (s.maxTargetLevel && Level(actor.get()) > s.maxTargetLevel) continue;
                    const auto id = actor->GetFormID();
                    const auto handle = actor->GetHandle();
                    if (!handle) continue;
                    std::scoped_lock lock(g_lock);
                    if (z.token != g_epoch.load()) return;
                    auto& state = TargetLocked(id, handle);
                    state.wet = s.secondaryDuration;
                    state.freeze = s.freezeMorePct;
                    state.shock = s.shockMorePct;
                }
                std::erase_if(enemies, [&](const auto& a) { return !z.rain.Ready(a->GetFormID()); });
                if (enemies.empty()) return;
                const auto& selected = enemies[static_cast<std::size_t>(Roll() * enemies.size()) % enemies.size()];
                const auto point = selected->GetPosition();
                ProjectileRuntime::DrawSkyBolt(point, static_cast<float>(s.secondaryRadius));
                for (const auto& actor : scene.Collect(point, s.secondaryRadius)) {
                    if (!Current(scene, z.token)) return;
                    if (z.rain.Ready(actor->GetFormID()) && Hit(z.cast, actor.get(), z.token))
                        z.rain.Record(actor->GetFormID());
                }
                return;
            }
            const auto drop = [&](unsigned index) {
                const auto* src = Source(z.cast, index);
                if (!src) return;
                const auto angle = Roll() * 6.283185307179586;
                const auto distance = std::sqrt(Roll()) * s.secondaryRadius;
                const auto at = Floor(z.at + Point{ static_cast<float>(distance * std::cos(angle)),
                    static_cast<float>(distance * std::sin(angle)), 0 });
                // 불과 냉기는 한쪽 하늘에서 비스듬히 내리꽂힌다. 번개는 제 벼락을 쓴다.
                if (index == 3) ProjectileRuntime::DrawSkyBolt(at, static_cast<float>(src->radiusSkyrim));
                // 화염 주입을 쓴 폭풍은 불덩이가 더 크다.
                else ModelEffects::Play(index == 2 ? ModelEffects::kFrostStreak : ModelEffects::kFireStreak, at,
                    index == 1 && z.fire ? 1.45f : 1.0f, Core::kFireStreakSec, z.direction);
                // 번개는 벼락을 그릴 때 천둥이 난다.
                if (index == 2) SoundEffects::Play(Core::SoundCue::HailHit, at);
                // 불덩이마다 고르게 소리를 내면 총을 연사하는 것처럼 들린다. 쉬는 시간을 매번 다르게 둔다.
                if (index == 1 && z.clock.elapsed >= z.quietUntil) {
                    z.quietUntil = z.clock.elapsed + 0.12 + 0.24 * Roll();
                    SoundEffects::Play(Core::SoundCue::FirestormHit, at);
                }
                if (index == 1) ProjectileRuntime::DrawLinger(Core::LingerKind::Fire, at, static_cast<float>(src->radiusSkyrim));
                Blast(z, at, scene, src, src->radiusSkyrim, z.fire ? 1 + s.fireDamagePct / 100.0 : 1.0);
            };
            drop(1);
            if (z.cold) drop(2);
            if (z.lightning) drop(3);
        }


        // 결정이 솟은 선에 선 적을 가까운 쪽으로 밀어낸다. 그대로 두면 몸이 얼음 속에 박힌다.
        // 나란한 두 방벽 사이에 낀 적은 먼저 민 쪽만 민다. 둘이 번갈아 밀면 제자리에서 떤다.
        void Shove(RE::Actor& actor, const Point& ice, const Point& way, double dt, std::uint64_t wall)
        {
            constexpr float kHalfCrystal = 50.0f;
            const auto at = actor.GetPosition();
            const auto delta = at - ice;
            if (std::abs(delta.x * way.y - delta.y * way.x) > kHalfCrystal || actor.IsInKillMove()) return;
            const auto step = static_cast<float>(Core::WallShove(delta.x * way.x + delta.y * way.y, dt));
            if (step == 0.0f) return;
            const auto now = std::chrono::steady_clock::now();
            auto& shover = g_state.shovers[actor.GetFormID()];
            if (shover.wall != wall && now < shover.until) return;
            shover = { wall, now + std::chrono::milliseconds(400) };
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto to = at + way * step;
            to.z = ProjectileRuntime::GroundZ(player, to);
            constexpr float kBody = 25.0f;
            const float reach = std::abs(step) + kBody;
            if (std::isfinite(to.z) && std::abs(to.z - at.z) <= 16.0f &&
                ProjectileRuntime::WallDistance(player, at + Point{ 0, 0, 50 }, way * (step < 0 ? -1.0f : 1.0f), reach) >= reach) actor.SetPosition(to, true);
        }

        void Wall(Zone& z, const FieldScene& scene, const std::vector<Contact>& hits)
        {
            const auto& s = z.rules;
            if (z.crystals.empty()) {
                const auto count = std::clamp(static_cast<int>(std::ceil(s.wallLength / 72.0)), 1, 24);
                const auto step = static_cast<float>(s.wallLength / count);
                const Point side{ -z.direction.y, z.direction.x, 0 };
                auto* player = RE::PlayerCharacter::GetSingleton();
                for (int i = 0; i < count; ++i) {
                    const auto offset = (static_cast<float>(i) + 0.5f - 0.5f * count) * step;
                    const auto at = z.at + side * offset;
                    const auto floor = ProjectileRuntime::GroundZ(player, at);
                    if (!std::isfinite(floor) || std::abs(floor - at.z) > 80) continue;
                    if (ProjectileRuntime::WallDistance(player, z.at + Point{ 0, 0, 40 },
                        side * (offset < 0 ? -1.0f : 1.0f), std::abs(offset)) < std::abs(offset)) continue;
                    z.crystals.push_back({ Point{ at.x, at.y, floor }, s.crystalLife, {} });
                    ProjectileRuntime::DrawFrostFloor(ProjectileRuntime::FrostFloor::Crust, Point{ at.x, at.y, floor + 24.0f }, z.direction, 55.0f);
                }
            }
            const auto nearby = scene.Collect(z.at, s.wallLength * 0.5 + 100);
            z.pressed.clear();
            std::erase_if(g_state.shovers, [now = std::chrono::steady_clock::now()](const auto& entry) { return now >= entry.second.until; });
            for (auto& ice : z.crystals) {
                if (ice.life <= 0) continue;
                if (!Current(scene, z.token)) return;
                for (const auto& hit : hits) {
                    if (hit.shot) {
                        const auto a = hit.from - ice.at;
                        const auto b = hit.at - ice.at;
                        if (!Core::CrossesCrystal({ a.x, a.y, a.z }, { b.x, b.y, b.z }) ||
                            !ice.shots.insert(hit.shot).second) continue;
                    } else if (ice.at.GetDistance(hit.at) > hit.radius + 35) continue;
                    ice.life -= hit.shatter ? ice.life : hit.damage;
                }
                const bool manual = ice.life <= 0;
                for (const auto& actor : nearby) {
                    if (!scene.Eligible(actor.get()) || ice.at.GetDistance(actor->GetPosition()) > 80) continue;
                    if (SkillExecution::IsBossOrDragon(actor.get()) || actor->GetHeight() >= 170 || actor->IsInRagdollState())
                        ice.life = 0;
                    else if (ice.life > 0) {
                        const auto handle = actor->GetHandle();
                        const auto known = std::ranges::find(z.pressed, handle, &std::pair<Handle, Point>::first);
                        if (known == z.pressed.end()) z.pressed.emplace_back(handle, ice.at);
                        else if (actor->GetPosition().GetDistance(ice.at) < actor->GetPosition().GetDistance(known->second)) known->second = ice.at;
                        Slow(scene, actor.get(), 1.0, 0.2);
                    }
                }
                if (ice.life > 0) continue;
                const auto factor = s.CrystalMultiplier(z.clock.elapsed, manual);
                ModelEffects::Play(ModelEffects::kWallBreak, ice.at, 1.0f, Core::kWallBreakSec, z.direction);
                SoundEffects::Play(Core::SoundCue::WallBreak, ice.at);
                Blast(z, ice.at, scene, Source(z.cast, 1), s.radius, factor);
                if (z.lightning) {
                    const auto* extra = Source(z.cast, 2);
                    Blast(z, ice.at, scene, extra, s.secondaryRadius, factor);
                }
            }
            z.done = std::ranges::none_of(z.crystals, [](const auto& c) { return c.life > 0; });
        }

        void AdvanceSeed(Zone& z, const FieldScene& scene)
        {
            Seed seed;
            {
                std::scoped_lock lock(g_lock);
                auto it = g_state.seeds.find(z.visual);
                if (it == g_state.seeds.end()) { z.done = true; return; }
                seed = it->second;
                if (seed.remaining <= 0) g_state.seeds.erase(it);
            }
            if (seed.remaining > 0) {
                const auto actor = seed.actor.get();
                if (!actor || !scene.Eligible(actor.get())) { z.done = true; return; }
                z.at = actor->GetPosition();
                z.chest = ModelEffects::BodyCenter(*actor);
                z.fed = seed.total > 0 ? std::clamp(1.0 - seed.remaining / seed.total, 0.0, 1.0) : 0.0;
                return;
            }
            z.done = true;
            SoundEffects::Play(Core::SoundCue::BombBurst, seed.at);
            Blast(z, seed.at, scene, Source(z.cast, 1), z.rules.radius);
            if (Current(scene, z.token)) InfusionRuntime::LeaveRemnants(Infusion::Fire, 1, seed.at, scene.generation, true,
                z.cast.gen1.additionalRemnantChancePct, z.cast.gen1.remnantPickupRangeIncPct);
        }

        void Advance(Zone& z, const FieldScene& scene, const Core::StatSnapshot& stats, double dt, bool wet,
            const std::vector<Contact>& hits)
        {
            auto& s = z.rules;
            if (s.kind == Kind::Entangle && wet && !std::exchange(z.overgrown, wet)) SoundEffects::Play(Core::SoundCue::VineBind, z.at);
            z.overgrown = wet;
            const double rate = wet && s.kind == Kind::Entangle ? std::max(0.01, 1 + s.overgrownRatePct / 100.0) : 1.0;
            const auto active = z.clock.Advance(dt * rate, s.duration);
            switch (s.kind) {
            case Kind::Comet:
                if (z.clock.elapsed >= s.delay) {
                    z.done = true;
                    const auto size = static_cast<float>(s.radius / ModelEffects::kModelRadius);
                    ModelEffects::Play(ModelEffects::kCometBurst, z.at, size, Core::kCometBurstSec);
                    SoundEffects::Play(Core::SoundCue::NovaCold, z.at);
                    // 화염 주입을 소모한 혜성은 얼음과 함께 불길을 터뜨린다.
                    if (z.cast.gen1.infused) {
                        ModelEffects::Play(ModelEffects::kSnapFire, z.at, size * 0.8f, 1.0f);
                        ModelEffects::Play(ModelEffects::kFireEmbers, z.at, size, Core::kFireEmbersSec);
                        SoundEffects::Play(Core::SoundCue::FireBurst, z.at);
                    }
                    Blast(z, z.at, scene, Core::FindGen1Source(z.cast.gen1, Core::DamageSourceRole::Primary), s.radius);
                }
                break;
            case Kind::Tornado: Tornado(z, scene, stats, active); break;
            case Kind::Entangle:
                if (z.clock.elapsed >= z.clock.next) {
                    z.clock.next = z.clock.elapsed + s.period * rate;
                    Entangle(z, scene, wet);
                }
                break;
            case Kind::Orb: {
                unsigned requests;
                {
                    // 원본 주문 손 시전 훅은 다른 스레드에서도 보주에 요청을 넣는다.
                    std::scoped_lock lock(g_lock);
                    requests = std::exchange(z.requested, 0u);
                }
                const bool answers = requests > 0;
                if (z.clock.elapsed >= z.clock.next) {
                    z.clock.next = z.clock.elapsed + s.period;
                    ++requests;
                }
                // 플레이어의 번개에 대답할 때는 보주가 번쩍인다.
                if (answers) ModelEffects::Play(ModelEffects::kArcHit, z.at + Point{ 0, 0, kOrbHeight }, 1.4f, Core::kArcHitSec, z.direction);
                while (requests-- > 0 && z.clock.fired < s.strikes) Orb(z, scene);
                // 한도에 따른 교체는 만료가 아니다. 지속시간·발사 횟수를 다 썼을 때만 남긴다.
                if (s.OrbExpired(z.clock.elapsed, z.clock.fired)) {
                    z.done = true;
                    ModelEffects::Play(ModelEffects::kSnapLightning, z.at, 0.45f, 1.0f);
                    SoundEffects::Play(Core::SoundCue::StormCharge, z.at);
                    if (Current(scene, z.token)) InfusionRuntime::LeaveRemnants(Infusion::Lightning, 1, z.at, scene.generation, true,
                        z.cast.gen1.additionalRemnantChancePct, z.cast.gen1.remnantPickupRangeIncPct);
                }
                break;
            }
            case Kind::Thunderstorm:
            case Kind::Firestorm:
                for (int i = 0; i < 8 && z.clock.next <= z.clock.elapsed + 1e-9; ++i) {
                    z.rain.when = z.clock.next;
                    z.rain.delay = s.kind == Kind::Firestorm ? s.delay : s.prevention;
                    if (!z.clock.Due(s.StormInterval(z.fire, Roll() * 2 - 1), s.duration)) break;
                    if (!Current(scene, z.token)) return;
                    Storm(z, scene);
                }
                break;
            case Kind::LivingBomb: AdvanceSeed(z, scene); break;
            case Kind::Wall:
                if (s.CrystalActive(z.clock.elapsed) && (!hits.empty() || z.clock.elapsed >= z.clock.next)) {
                    z.clock.next = z.clock.elapsed + kUpdate;
                    Wall(z, scene, hits);
                }
                if (!Current(scene, z.token)) return;
                if (!s.CrystalActive(z.clock.elapsed)) z.pressed.clear();
                for (const auto& [handle, ice] : z.pressed)
                    if (const auto actor = handle.get(); actor && actor->Is3DLoaded() && !actor->IsDead()) Shove(*actor, ice, z.direction, dt, z.visual);
                break;
            default: break;
            }
            if (z.clock.elapsed >= s.duration) z.done = true;
            if (!z.done && Current(scene, z.token)) Draw(z);
        }

        void Place(std::shared_ptr<Zone> zone, std::optional<Seed> seed)
        {
            const auto& s = zone->rules;
            auto& zones = g_state.zones;
            if (s.kind != Kind::Wall && s.kind != Kind::Comet) {
                const auto same = [kind = s.kind](const auto& z) { return z->rules.kind == kind; };
                if (std::ranges::count_if(zones, same) >= static_cast<std::ptrdiff_t>(s.limit)) {
                    auto previous = std::ranges::find_if(zones, same);
                    g_state.seeds.erase((*previous)->visual);
                    zones.erase(previous);
                }
            }
            zone->visual = ++g_nextVisual;
            if (seed) g_state.seeds[zone->visual] = *seed;
            zones.push_back(std::move(zone));
        }

        void Infuse(Zone& zone, const FieldScene& scene)
        {
            if (!zone.cast.gen1.infusion) return;
            auto& s = zone.rules;
            const auto keep = zone.cast.gen1.infusion->keepChancePct;
            if (s.kind == Kind::Wall) {
                if (Source(zone.cast, 2) && s.secondaryRadius > 0) {
                    zone.lightning = InfusionRuntime::Consume(Infusion::Lightning, keep, scene.generation).has_value();
                }
            } else if (s.kind == Kind::Firestorm) {
                zone.fire = InfusionRuntime::Consume(Infusion::Fire, keep, scene.generation).has_value();
                if (zone.fire) s.secondaryRadius += s.fireRadiusBonus;
                if (Source(zone.cast, 2))
                    zone.cold = InfusionRuntime::Consume(Infusion::Cold, keep, scene.generation).has_value();
                if (Source(zone.cast, 3))
                    zone.lightning = InfusionRuntime::Consume(Infusion::Lightning, keep, scene.generation).has_value();
            }
        }

    }

    void Initialize(Core::StatEngine* engine, const Core::DataPack* pack, const Core::Config* config)
    {
        g_engine = engine;
        g_pack = pack;
        g_config = config;
    }

    void BindCosts(Core::SkillSystem* skills) { g_skills = skills; }

    void Reset()
    {
        std::scoped_lock lock(g_lock);
        ++g_epoch;
        g_state = {};
    }

    bool Ready(const Core::StatSnapshot& stats, const Core::ComputedSkillStats& slot, const Core::GemInstance& gem,
        const Point& origin, const Point& dir)
    {
        const auto scene = FieldScene::Current();
        if (!scene || !g_pack || !g_config) return false;
        const auto field = Core::ReadFieldSpell(*g_pack, gem, stats, slot);
        if (!field || !Core::IsPlacedSpell(field->kind)) return false;
        if ((field->kind == Kind::Contagion || field->kind == Kind::LivingBomb) && !Aim(*scene, origin, dir)) return false;
        if (field->kind == Kind::Tempest && !TempestPayment(stats, slot, RE::PlayerCharacter::GetSingleton()).active)
            return false;
        if (field->kind == Kind::Entangle && !slot.FindDamageSource(2)) return false;
        std::scoped_lock lock(g_lock);
        return HasRoomLocked(*scene, *field);
    }

    bool Cast(const CastData& cast, const Point& at, ElementalFieldRuntime::Detonate explode,
        const Point& origin, const Point& dir)
    {
        const auto stats = g_engine ? g_engine->GetSnapshot() : nullptr;
        const auto scene = FieldScene::Current();
        if (!scene || !stats || !g_pack || !g_config || !cast.gen1.active || !cast.spellInstanceId || !explode) return false;
        const auto state = SaveLoad::GetStateCopy();
        const auto* slot = Find(*stats, cast.spellInstanceId);
        const auto* gem = Find(state.slots, cast.spellInstanceId);
        if (!slot || !gem || gem->gemId != cast.gemId) return false;
        auto rules = Core::ReadFieldSpell(*g_pack, *gem, *stats, *slot);
        if (!rules || !Core::IsPlacedSpell(rules->kind)) return false;
        auto& s = *rules;
        const auto* primary = Core::FindGen1Source(cast.gen1, Core::DamageSourceRole::Primary);
        if (!primary) return false;
        if (s.kind != Kind::Tempest && primary->radiusSkyrim > 0) {
            const auto scale = primary->radiusSkyrim / s.radius;
            s.secondaryRadius *= scale;
            s.fireRadiusBonus *= scale;
            s.radius = primary->radiusSkyrim;
        }
        ChangeScene(*scene);
        const auto epoch = g_epoch.load();
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto feet = player->GetPosition();
        std::optional<Seed> seed;
        if (s.kind == Kind::Contagion || s.kind == Kind::LivingBomb) {
            Actor target;
            if (cast.isHandCast && cast.gen1.repeatKind == Core::Gen1RepeatKind::None) target = Aim(*scene, origin, dir);
            else {
                auto nearby = scene->Collect(at, std::max(100.0, s.radius));
                const auto nearest = std::ranges::min_element(nearby, {}, [&](const auto& a) {
                    return at.GetSquaredDistance(a->GetPosition());
                });
                if (nearest != nearby.end()) target = *nearest;
            }
            if (!target || !target->GetHandle() || !Current(*scene, epoch)) return false;
            const auto point = target->GetPosition();
            if (s.kind == Kind::Contagion) {
                Infect(*scene, target.get(), s, 0, cast.spellInstanceId);
                if (s.extraTargets) {
                    auto nearby = scene->Collect(point, s.radius);
                    std::ranges::sort(nearby, {}, [&](const auto& a) { return point.GetSquaredDistance(a->GetPosition()); });
                    unsigned left = s.extraTargets;
                    for (const auto& other : nearby) {
                        if (!left || !Current(*scene, epoch)) break;
                        if (other.get() == target.get()) continue;
                        Infect(*scene, other.get(), s, 0, cast.spellInstanceId);
                        --left;
                    }
                }
                SoundEffects::Play(Core::SoundCue::Contagion, point);
                return true;
            }
            const auto level = MapDeviceRuntime::GetMapKillContext(target->GetFormID(), 0).rewardMonsterLevel;
            const auto threshold = Core::MapSystem::AilmentThreshold(level ? level : stats->exileLevel) * s.thresholdPct / 100.0;
            const auto damage = Core::ConvertOffenseHit(threshold, stats->exileLevel, *g_pack, *g_config);
            if (!(damage > 0)) return false;
            seed = Seed{ target->GetFormID(), target->GetHandle(), damage, point, damage };
        }
        if (s.kind == Kind::Tempest) {
            if (!TempestPayment(*stats, *slot, player).active || !Current(*scene, epoch)) return false;
            {
                std::scoped_lock lock(g_lock);
                if (epoch != g_epoch.load() || g_state.tempest.inside) return false;
                g_state.tempest = { cast.spellInstanceId, feet, s, {}, cast.cooldownAppliedSec, 0, true, ++g_nextVisual };
            }
            SoundEffects::Play(Core::SoundCue::ManaTempest, feet);
            return true;
        }
        auto z = std::make_shared<Zone>();
        z->cast = cast;
        z->at = seed ? seed->at : at;
        z->direction = Direction(dir);
        z->rules = s;
        z->token = epoch;
        z->explode = explode;
        if (s.kind == Kind::Orb) {
            const auto distance = std::clamp(static_cast<double>(feet.GetDistance(at)), s.radius * s.nearFraction, s.radius * s.farFraction);
            const auto reach = ProjectileRuntime::WallDistance(player, feet + Point{ 0, 0, 64 }, z->direction, static_cast<float>(distance));
            z->at = Floor(feet + z->direction * std::min(static_cast<float>(distance), std::max(0.0f, reach - 12.0f)));
        }
        if (s.kind == Kind::Entangle) z->at = feet;
        if (s.kind == Kind::Wall) z->clock.next = s.delay;
        if (s.kind == Kind::Firestorm) z->clock.next = s.firstFall;
        if (s.kind == Kind::LivingBomb) {
            // 점화 DPS만 증폭한다. 기존 faster 보정의 지속시간 단축은 같은 비율로 되돌린다.
            for (auto& src : z->cast.gen1.sources) {
                const auto gain = 1.0 + s.igniteMorePct / 100.0;
                src.ailments.igniteFasterMult *= gain;
                src.ailments.igniteDurationMult *= gain;
            }
        }
        {
            std::scoped_lock lock(g_lock);
            if (epoch != g_epoch.load() || !HasRoomLocked(*scene, s)) return false;
        }
        Infuse(*z, *scene);
        if (!Current(*scene, epoch)) return false;
        {
            std::scoped_lock lock(g_lock);
            if (epoch != g_epoch.load() || !HasRoomLocked(*scene, s)) return false;
            Place(z, seed);
            g_state.lastPlacement = cast.spellInstanceId;
            if (s.kind == Kind::Entangle && s.limit > 1 && Roll() * 100 < s.extraFissurePct &&
                HasRoomLocked(*scene, s)) {
                auto extra = std::make_shared<Zone>(*z);
                extra->direction = Direction(z->direction + Point{ -z->direction.y, z->direction.x, 0 } * 0.36f);
                Place(std::move(extra), {});
            }
        }
        if (s.kind == Kind::Comet && cast.isHandCast && cast.gen1.repeatKind == Core::Gen1RepeatKind::None &&
            feet.GetDistance(at) < s.backstepRange && SwordSkillRuntime::Actions::MayMove(false)) {
            // 근거리 혜성은 착지점과 어깨 높이의 통로가 확보될 때만 뒤로 물러난다.
            const auto landing = SwordSkillRuntime::Actions::Route(feet, z->direction * -1.0f, 128.0f);
            if (landing && Current(*scene, epoch)) {
                player->SetPosition(*landing, true);
                SkillMotion::Trail(feet, 0.20);
            }
        }
        const auto cue = s.kind == Kind::Orb || s.kind == Kind::Thunderstorm ? Core::SoundCue::CastLightning :
            s.kind == Kind::Comet ? Core::SoundCue::CastCold :
            s.kind == Kind::Wall ? Core::SoundCue::WallRise :
            s.kind == Kind::LivingBomb || s.kind == Kind::Firestorm ? Core::SoundCue::CastFire :
            s.kind == Kind::Tornado ? Core::SoundCue::TornadoStart :
            s.kind == Kind::Entangle ? Core::SoundCue::VineBind : Core::SoundCue::OfferingRaise;
        // 손으로 부른 혜성의 시전은 손에서 보이고 들린다. 메아리는 손을 쓰지 않는다.
        const auto palm = s.kind == Kind::Comet && cast.isHandCast && cast.gen1.repeatKind == Core::Gen1RepeatKind::None ?
            CastShow::PalmOf(*player, cast.castHands) : std::nullopt;
        SoundEffects::Play(cue, palm.value_or(z->at));
        if (s.kind == Kind::Comet) SoundEffects::Play(Core::SoundCue::CometFall, z->at);
        for (const auto hand : std::array<std::uint8_t, 2>{ 1, 2 }) {
            if (!palm || (cast.castHands & hand) == 0) continue;
            if (const auto at = CastShow::PalmOf(*player, hand))
                ModelEffects::Play(ModelEffects::kCometHand, *at, CastShow::InFirstPerson() ? 0.5f : 1.0f, Core::kCometHandSec, z->at - feet);
        }
        return true;
    }

    void Empower(CastData& cast, const Core::ComputedSkillStats& slot)
    {
        if (!cast.gen1.active || cast.gen1.repeatKind != Core::Gen1RepeatKind::None) return;
        if (cast.isHandCast && Core::FieldKindOf(cast.gemId) == Kind::Comet && g_pack && g_engine) {
            const auto state = SaveLoad::GetStateCopy();
            const auto* gem = Find(state.slots, cast.spellInstanceId);
            const auto stats = g_engine->GetSnapshot();
            if (gem && stats) {
                const auto s = Core::ReadFieldSpell(*g_pack, *gem, *stats, slot);
                if (s && Roll() * 100 < s->extraEchoPct && cast.gen1.echoCascades < 8) ++cast.gen1.echoCascades;
            }
        }
        if (!(cast.skyrimMagickaCost > 0) || Core::FieldKindOf(cast.gemId) == Kind::Tempest) return;
        Tempest tempest;
        FieldScene scene;
        {
            std::scoped_lock lock(g_lock);
            if (!g_state.tempest.instance) return;
            tempest = g_state.tempest;
            scene = g_state.scene;
        }
        const auto stats = g_engine ? g_engine->GetSnapshot() : nullptr;
        if (!stats || stats->gemGeneration != 1 || !TempestSlot(Find(*stats, tempest.instance)) ||
            scene != FieldScene::Current() ||
            (!InsideTempest(tempest, RE::PlayerCharacter::GetSingleton()) &&
                (tempest.inside ? tempest.rules.linger : tempest.remaining) <= 0)) return;
        Core::EmpowerWithTempest(cast, slot.dealNoElemental ? 0 : tempest.rules.lightningGainPct, tempest.rules.splits);
    }

    Core::NativeFieldCast CaptureNative(std::uint64_t generation, std::uint64_t binding, double mana, bool lightning)
    {
        Core::NativeFieldCast result;
        const auto stats = g_engine ? g_engine->GetSnapshot() : nullptr;
        if (!binding || !(mana > 0) || !stats || stats->gemGeneration != 1 || !stats->poe2Passives) return {};
        const auto scene = FieldScene::Current();
        if (!scene || scene->generation != generation) return {};
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto feet = player->GetPosition();
        std::scoped_lock lock(g_lock);
        if (g_state.scene != *scene) return {};
        result.mana = mana;
        result.bonus = { generation, g_epoch.load(), binding };
        const auto& buff = g_state.tempest;
        if (buff.instance && TempestSlot(Find(*stats, buff.instance))) {
            const bool inside = buff.inside && feet.GetDistance(buff.center) <= buff.rules.radius;
            if (inside) result.tempest = buff.serial;
            if (inside || (buff.inside ? buff.rules.linger : buff.remaining) > 0) {
                result.bonus.lightningPct = buff.rules.lightningGainPct;
                result.bonus.splits = std::min(8u, buff.rules.splits);
            }
        }
        if (lightning) for (const auto& zone : g_state.zones) {
            if (zone->rules.kind == Kind::Orb) {
                result.orb = zone->visual;  // OrbOfStormsPlayer: 한도 1. 뒤늦게 놓인 다른 보주에 넘기지 않는다.
                break;
            }
        }
        return result;
    }

    Core::NativeTempest CommitNative(Core::NativeFieldCast& cast, std::uint64_t binding, const Point& origin)
    {
        if (!(cast.mana > 0)) return {};
        const auto scene = FieldScene::Current();
        if (!scene) return {};
        std::scoped_lock lock(g_lock);
        if (*scene != g_state.scene || !cast.Take(scene->generation, g_epoch.load(), binding)) return {};
        auto& buff = g_state.tempest;
        if (cast.tempest && buff.inside && cast.tempest == buff.serial)
            buff.cost.Add(cast.mana, buff.rules.drainAddedPct);
        if (cast.orb) for (const auto& z : g_state.zones)
            if (z->visual == cast.orb && origin.GetDistance(z->at) <= z->rules.secondaryRadius)
                z->requested = std::min(z->requested + 1u, z->rules.strikes);
        return cast.bonus.lightningPct > 0 ? cast.bonus : Core::NativeTempest{};
    }

    bool ValidNative(const Core::NativeTempest& bonus, std::uint64_t binding)
    {
        if (!bonus.binding) return false;
        const auto scene = FieldScene::Current();
        if (!scene) return false;
        std::scoped_lock lock(g_lock);
        return g_state.scene == *scene && bonus.Matches(scene->generation, g_epoch.load(), binding);
    }

    void ObserveCast(const CastData& live, const Point& origin, const Point&)
    {
        if (!g_pack || !live.gen1.active || live.gen1.repeatKind != Core::Gen1RepeatKind::None) return;
        const auto* def = g_pack->FindGem(live.gemId, 1);
        const auto lightning = def && def->skillTypes.contains("Lightning") && live.gemId != "gem.OrbOfStorms";
        const auto scene = FieldScene::Current();
        if (!scene) return;
        const auto feet = RE::PlayerCharacter::GetSingleton()->GetPosition();
        std::scoped_lock lock(g_lock);
        if (g_state.scene != *scene) return;
        if (g_state.tempest.inside && g_state.tempest.instance != live.spellInstanceId &&
            feet.GetDistance(g_state.tempest.center) <= g_state.tempest.rules.radius)
            g_state.tempest.cost.Add(live.skyrimMagickaCost, g_state.tempest.rules.drainAddedPct);
        for (const auto& z : g_state.zones) {
            if (lightning && z->rules.kind == Kind::Orb && origin.GetDistance(z->at) <= z->rules.secondaryRadius)
                z->requested = std::min(z->requested + 1u, z->rules.strikes);
        }
    }

    // 시전 위치와 실제 적중 위치는 다를 수 있다. 결정 자체의 폭발은 연쇄 파괴를 일으키지 않는다.
    void ContactArea(const CastData& live, const Point& at, double radius, double damage)
    {
        if (!live.gen1.active || live.gemId == "gem.FrostWall" || (!(damage > 0) && !live.gen1.ailmentBlast)) return;
        const auto scene = FieldScene::Current();
        if (!scene) return;
        std::scoped_lock lock(g_lock);
        if (g_state.scene != *scene || g_state.contacts.size() >= 64) return;
        if (std::ranges::any_of(g_state.zones, [](const auto& z) { return z->rules.kind == Kind::Wall; }))
            g_state.contacts.push_back({ at, radius, damage, live.gen1.ailmentBlast.has_value() });
    }

    // A wall or seed can detonate before the next frame of the showcase.
    bool PlacedForTest(std::uint64_t instance)
    {
        std::scoped_lock lock(g_lock);
        return instance && g_state.scene.generation == CombatHooks::CombatGeneration() &&
            (g_state.lastPlacement == instance || (g_state.tempest.instance == instance && g_state.tempest.inside));
    }

    bool OvergrownForTest()
    {
        std::scoped_lock lock(g_lock);
        return std::ranges::any_of(g_state.zones, [](const auto& zone) { return zone->overgrown && !zone->done; });
    }

    bool DamagedForTest(std::uint64_t instance)
    {
        if (!instance || !SaveLoad::IsTestSessionOpen()) return false;
        const auto scene = FieldScene::Current();
        if (!scene) return false;
        std::scoped_lock lock(g_lock);
        return *scene == g_state.scene &&
            std::ranges::find(g_state.damaged, instance) != g_state.damaged.end();
    }

    bool HasWalls()
    {
        std::scoped_lock lock(g_lock);
        return std::ranges::any_of(g_state.zones, [](const auto& z) { return z->rules.kind == Kind::Wall; });
    }

    void ProjectilePath(std::uint64_t shot, const Point& from, const Point& to, double damage)
    {
        if (!shot || !(damage > 0)) return;
        const auto scene = FieldScene::Current();
        if (!scene) return;
        std::scoped_lock lock(g_lock);
        if (g_state.scene == *scene && g_state.contacts.size() < 256)
            g_state.contacts.push_back({ to, 0, damage, false, from, shot });
    }

    void ObservedHit(RE::Actor* actor, double skyrimDamage, std::uint64_t generation)
    {
        if (!actor || !(skyrimDamage > 0) || !std::isfinite(skyrimDamage)) return;
        const auto id = actor->GetFormID();
        const auto handle = actor->GetHandle();
        const auto at = actor->GetPosition();
        std::scoped_lock lock(g_lock);
        if (generation != g_state.scene.generation) return;
        for (auto& [visual, seed] : g_state.seeds) {
            if (seed.target != id || seed.actor != handle || seed.remaining <= 0) continue;
            seed.remaining -= skyrimDamage;
            seed.at = at;
        }
    }

    void ReturnedHit(RE::Actor* actor, double skyrimDamage, std::uint64_t generation)
    {
        if (!actor || !(skyrimDamage > 0) || !std::isfinite(skyrimDamage)) return;
        const auto id = actor->GetFormID();
        const auto handle = actor->GetHandle();
        std::scoped_lock lock(g_lock);
        if (generation != g_state.scene.generation) return;
        for (auto& [visual, seed] : g_state.seeds)
            if (seed.target == id && seed.actor == handle) seed.remaining += skyrimDamage;
    }

    void Died(RE::Actor* actor, std::uint64_t generation, const std::optional<Core::ElementalField>& curse)
    {
        if (!actor) return;
        const auto id = actor->GetFormID();
        const auto handle = actor->GetHandle();
        const auto point = actor->GetPosition();
        const auto epoch = g_epoch.load();
        std::optional<Infection> infection;
        {
            std::scoped_lock lock(g_lock);
            if (generation != g_state.scene.generation) return;
            for (auto& [visual, seed] : g_state.seeds) {
                if (seed.target == id && seed.actor == handle) {
                    seed.remaining = 0;
                    seed.at = point;
                }
            }
            const auto it = g_state.status.find(id);
            if (it == g_state.status.end() || it->second.actor != handle) return;
            infection = it->second.infection;
            g_state.status.erase(it);
            if (infection && handle) {
                auto& bodies = g_state.carriers;
                std::erase_if(bodies, [&](const auto& c) { return c.body == handle; });
                if (bodies.size() >= 128) bodies.erase(bodies.begin());
                bodies.push_back({ handle, *infection });
            }
        }
        if (!infection) return;
        // 사망 시작·완료가 모두 와도 위에서 한 번만 꺼낸다. 직접 피해의 재진입 중에는 전파하지 않는다.
        auto poisons = AilmentRuntime::CapturePoisonsForSpread(actor);
        const auto other = AilmentRuntime::GetStateCopy(id);
        std::scoped_lock lock(g_lock);
        if (epoch == g_epoch.load() && g_state.spreads.size() < 256)
            g_state.spreads.push_back({ id, point, *infection, curse, std::move(poisons),
                other && other->igniteDealsChaos ? other->igniteDps : 0.0, other ? other->igniteRemaining : 0.0 });
    }

    // 피격 훅에서 게임 상태를 바꾸지 않는다. 같은 장면의 실제 시체 핸들이 일치할 때만 다음 틱에 넘긴다.
    static void QueueTransfer(const Handle& corpse, RE::Actor* target, std::uint64_t generation, bool minion)
    {
        if (!corpse || !target || target->IsPlayerRef()) return;
        const auto handle = target->GetHandle();
        if (!handle || handle == corpse) return;
        std::scoped_lock lock(g_lock);
        if (generation != g_state.scene.generation || g_state.transfers.size() >= 128) return;
        const auto it = std::ranges::find(g_state.carriers, corpse, &Carrier::body);
        if (it != g_state.carriers.end()) g_state.transfers.push_back({ *it, handle, minion });
    }

    void FromMinion(RE::Actor* attacker, RE::Actor* target, std::uint64_t generation)
    {
        if (attacker) QueueTransfer(attacker->GetHandle(), target, generation, true);
    }

    void FromCorpse(const Handle& corpse, RE::Actor* target, std::uint64_t generation)
    {
        QueueTransfer(corpse, target, generation, false);
    }

    void Defence(Id id, Core::MonsterHitResistance& resistance, std::uint64_t generation, RE::Actor* actor)
    {
        if (generation != CombatHooks::CombatGeneration()) return;
        const auto handle = actor ? actor->GetHandle() : Handle{};
        std::scoped_lock lock(g_lock);
        if (generation != g_state.scene.generation) return;
        if (g_state.element < Type::Count && !resistance.fromTotem)
            resistance.outgoingMorePct[static_cast<std::size_t>(g_state.element)] = g_state.more;
        const auto it = g_state.status.find(id);
        if (it == g_state.status.end() || (actor && it->second.actor != handle)) return;
        const auto& state = it->second;
        resistance.witheredDotTakenPct = state.wither.TakenPct(state.magnitude, resistance.witheredDotTakenPct);
    }

    void Drench(RE::Actor* actor, double& freezeMore, double& shockMore)
    {
        if (!actor) return;
        const auto id = actor->GetFormID();
        const auto handle = actor->GetHandle();
        std::scoped_lock lock(g_lock);
        if (g_state.scene.generation != CombatHooks::CombatGeneration()) return;
        const auto it = g_state.status.find(id);
        if (it == g_state.status.end() || it->second.actor != handle || it->second.wet <= 0) return;
        freezeMore = (100 + freezeMore) * (1 + it->second.freeze / 100.0) - 100;
        shockMore = (100 + shockMore) * (1 + it->second.shock / 100.0) - 100;
    }

    double SlowRatio(Id id)
    {
        std::scoped_lock lock(g_lock);
        if (g_state.scene.generation != CombatHooks::CombatGeneration()) return 0;
        const auto it = g_state.status.find(id);
        return it != g_state.status.end() ? it->second.slow : 0.0;
    }

    double WitherDamageReduction(Id id)
    {
        std::scoped_lock lock(g_lock);
        if (g_state.scene.generation != CombatHooks::CombatGeneration()) return 0;
        const auto it = g_state.status.find(id);
        return it != g_state.status.end() && it->second.wither.Count() ? it->second.reducedDamage : 0;
    }

    void Tick(double dt)
    {
        const auto stats = g_engine ? g_engine->GetSnapshot() : nullptr;
        if (!stats || stats->gemGeneration != 1 || !g_pack || !g_config) {
            ChangeScene({});
            return;
        }
        if (std::ranges::none_of(stats->slotStats, [](const auto& slot) {
                return slot.auraActive && Core::FieldKindOf(slot.gemId) >= Kind::Blasphemy;
            })) {
            std::scoped_lock lock(g_lock);
            if (g_state.zones.empty() && g_state.spreads.empty() && g_state.status.empty() && g_state.carriers.empty() &&
                g_state.transfers.empty() && !g_state.tempest.instance && !g_state.conflux.instance &&
                !g_state.wither.instance && !g_state.curseAura) return;
        }
        const auto scene = FieldScene::Current();
        ChangeScene(scene.value_or(FieldScene{}));
        if (!scene) return;
        const auto epoch = g_epoch.load();
        std::vector<std::shared_ptr<Zone>> zones;
        std::vector<Contact> contacts;
        {
            std::scoped_lock lock(g_lock);
            zones = g_state.zones;
            contacts.swap(g_state.contacts);
        }
        UpdateTempest(*scene, *stats, dt, epoch);
        if (!Current(*scene, epoch)) return;
        UpdateStatus(*scene, dt, *stats, epoch);
        if (!Current(*scene, epoch)) return;
        g_bound.clear();
        for (const auto& zone : zones) {
            if (!Current(*scene, epoch) || zone->token != epoch) return;
            const bool wet = zone->rules.kind == Kind::Entangle && std::ranges::any_of(zones, [&](const auto& rain) {
                if (rain->rules.kind != Kind::Thunderstorm || rain->done) return false;
                const auto delta = rain->at - zone->at;
                const auto along = std::clamp(delta.x * zone->direction.x + delta.y * zone->direction.y, 0.0f,
                    static_cast<float>(zone->rules.radius));
                return rain->at.GetDistance(zone->at + zone->direction * along) <= rain->rules.radius + zone->rules.secondaryRadius;
            });
            Advance(*zone, *scene, *stats, dt, wet, contacts);
        }
        DrawBound();
        std::scoped_lock lock(g_lock);
        if (epoch != g_epoch.load()) return;
        std::erase_if(g_state.zones, [](const auto& zone) {
            if (zone->done) g_state.seeds.erase(zone->visual);
            return zone->done;
        });
    }
}

namespace SkyrimPoE::Runtime::ElementalFieldRuntime
{
    void OnSpellCast(const Core::TriggeredSpellCast& cast, const RE::NiPoint3& origin, const RE::NiPoint3& center)
    {
        FieldSpellRuntime::ObserveCast(cast, origin, center);
    }
}
