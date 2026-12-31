#include "PCH.h"
#include "runtime/BodyLook.h"
#include "runtime/DaggerSkillRuntime.h"

#include "core/AilmentSystem.h"
#include "core/Config.h"
#include "core/CycloneState.h"
#include "core/DaggerSkills.h"
#include "core/GemForms.h"
#include "core/Impale.h"
#include "core/SkillSystem.h"
#include "core/TotemCommands.h"
#include "core/BuffShow.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/CycloneRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/HitImpact.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/MetaRuntime.h"
#include "runtime/ModState.h"
#include "runtime/ModelEffects.h"
#include "runtime/HitReaction.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/RallyRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillBuffRuntime.h"
#include "runtime/SkillExecution.h"
#include "runtime/SoundEffects.h"
#include "runtime/SkillCues.h"
#include "runtime/SpiritRuntime.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/SkillMotion.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <format>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <random>
#include <unordered_map>
#include <utility>
#include <vector>

namespace SkyrimPoE::Runtime::DaggerSkillRuntime
{
    namespace
    {
        namespace D = Core::DaggerSkills;
        namespace G = ProjectileGeometry;
        namespace Fx = ModelEffects;
        using Kind = D::Kind;
        using Actor = RE::Actor;
        using Player = RE::PlayerCharacter;
        using Point = RE::NiPoint3;
        using ID = RE::FormID;
        using Epoch = std::uint64_t;
        using Stats = Core::StatSnapshot;
        using Slot = Core::ComputedSkillStats;
        using Packet = Core::DamagePacket;
        using Type = Core::DamageType;
        using Hand = Core::AttackHand;
        constexpr float kScale = static_cast<float>(Core::kPoe2ToSkyrimDistanceScale);
        constexpr float kMetre = kScale * 10;
        constexpr float kMinimumDash = ProjectileGeometry::kShortestDash;
        constexpr float kRad = std::numbers::pi_v<float> / 180;
        constexpr Epoch kArt = 0xDA66000000000000ULL;
        constexpr std::size_t kMaxFlights = 384;
        constexpr std::size_t kMaxAreaEvents = 256;

        const Core::DataPack* g_pack{};
        Core::StatEngine* g_engine{};
        const Core::Config* g_config{};
        Core::SkillSystem* g_skills{};
        std::atomic<std::uint32_t> g_thread{};

        struct Hands
        {
            ID right{}, left{};
            std::array<Core::InventoryItemKey, 2> keys{};
            Core::WeaponClassification main, off;
            bool operator==(const Hands&) const noexcept = default;
            bool Pair() const { return D::InPair(main, off); }
        };

        struct Cast
        {
            std::shared_ptr<const Stats> snapshot;
            D::Skill data;
            std::uint8_t index{};
            Hands hands;
            Core::WarcryEmpowerment bonus;
            D::Ambush ambush;
            double period{};
            bool spectral{}, ancestral{}, avatarFire{};
            const Slot& Skill() const { return snapshot->slotStats[index]; }
            float Radius(double base, bool boosted = false) const
            {
                const auto area = boosted ? Skill().ancestralAreaOfEffectMod : Skill().areaOfEffectMod;
                return static_cast<float>(Core::PobCalcRadius(base, area)) * kScale;
            }
        };

        struct Sequence
        {
            Cast cast;
            RE::ActorHandle target;
            Point from{}, aim{}, end{};
            std::optional<Point> focus;  // 겨눈 자리. 뒤로 뛰어 던져도 칼은 이리로 날아간다
            double time{};
            unsigned next{}, count{}, segments{}, completed{};
            unsigned swung{};  // 휘두르기 시작한 수. 맞는 것은 날이 닿은 뒤라 next가 늦게 따라온다
        };

        struct Flight
        {
            Cast cast;
            Point point{}, direction{};
            double speed{}, distance{};
            Point lead{};  // 던진 손에서 나온 것처럼 그림만 옮기는 거리. 판정은 조준한 길 그대로다
            double age{};
            Epoch serial{};
            Hand hand{};
            bool forked{}, chained{};
            unsigned chains{}, pierced{};
            std::vector<ID> struck;
        };

        struct Cloud
        {
            Cast cast;
            D::Orbit orbit;
            double angle{}, next{};
            bool channel{}, prepaid{};
        };

        struct Mark { Cast cast; RE::ActorHandle target; double until{}; };
        struct Remnant { Point point; double until{}; Epoch serial{}; bool twice{}; double rangeIncPct{}; };
        struct Corpse { RE::ActorHandle target; Point point; std::vector<Core::Impale> stacks; bool poisoned{}; double until{}; };
        struct Burst { Point point; double stored{}; bool spectral{}, poisoned{}; };
        struct Loss { ID id{}; Point point; };
        struct Exposure { double blind{}, engulfed{}, alert{}; bool unique{}; };
        struct Link { std::uint8_t slot{}; Epoch instance{}; D::Skill data; };

        // All game objects, casts and movement belong to the update thread. Engine
        // callbacks only post value events or consult the small locked combat view.
        // Do not call any engine, combat or UI functions while holding viewMutex.
        struct Scene
        {
            Epoch generation{}, run{};
            ID place{};
            std::atomic_bool hidden{}, interrupt{};
            std::atomic<Epoch> eclipse{}, activeBargain{}, criticalBargain{};
            std::atomic<unsigned> darknessCount{};
            std::mutex viewMutex;
            std::array<D::Shade, 3> shades{};
            std::array<Point, 3> locations{};
            std::unordered_map<ID, D::ShadeContact> attackers;
            std::unordered_map<ID, Exposure> exposure;
            std::unordered_map<ID, D::Wounds> wounds;
            double viewNow{};
            View view{};
            std::vector<Loss> losses;
            std::vector<Corpse> corpsesPending;
            std::vector<Burst> bursts;
            std::array<Epoch, Core::kSkillSlotCount> shrouds{}, refresh{};

            // Original weapon contacts can arrive off the main thread. Synchronise
            // the single expenditure with gains, but never hold this lock over a hook.
            std::mutex darknessMutex;
            D::Darkness darkness;
            D::WeaponContact contacts;
            double countExtraPct{};
            double now{}, critUntil{}, scanIn{}, lastScan{}, busy{};
            unsigned previousRage{};
            Epoch serial{}, hiddenBy{};
            std::vector<Link> covenants;
            std::optional<Link> bargain;
            std::shared_ptr<const Stats> current;
            std::unordered_map<ID, D::Detection> detection;
            std::unordered_map<ID, Mark> marks;
            std::vector<Corpse> corpses;
            std::vector<Remnant> remnants;
            std::optional<Sequence> action, pendingShroud;
            std::optional<Cloud> cloud;
            std::vector<Flight> flights;
            bool updating{};
        };
        std::atomic<std::shared_ptr<Scene>> g_scene;

        // A nested hit is not the same as the packet being resolved. Only suppress
        // extraction on that exact packet, not every hit caused by the current thread.
        struct Extraction { ID target{}; bool success{}, spectral{}, poisoned{}; };
        thread_local const Packet* g_noExtraction{};
        thread_local Extraction* g_extraction{};
        thread_local const PassiveRuntime::HitReport* g_quiet{};
        template<class T> struct Scope
        {
            T& field;
            T saved;
            Scope(T& value, T next) : field(value), saved(std::exchange(value, next)) {}
            ~Scope() { field = saved; }
        };

        double Roll()
        {
            static thread_local std::mt19937 rng{ std::random_device{}() };
            return std::uniform_real_distribution<double>(0, 1)(rng);
        }

        bool Active(Epoch generation)
        {
            return g_engine && g_pack && g_config && g_skills && g_pack->IsLoaded() && g_pack->Generation() == 1 &&
                SaveLoad::WorldGemGeneration() == 1 && ModState::AllowsGameplay() &&
                generation == CombatHooks::CombatGeneration() && !MapDeviceRuntime::IsUninstallCleanupActive() &&
                !MapDeviceRuntime::IsDeathEscapeInFlight();
        }

        bool Present(Actor* actor)
        {
            return actor && !actor->IsDead() && !actor->IsDisabled() && !actor->IsDeleted() && actor->Is3DLoaded();
        }

        bool Alive(Actor* actor)
        {
            return Present(actor) && !actor->IsInKillMove();
        }

        ID Place(Actor* actor)
        {
            auto* cell = actor ? actor->GetParentCell() : nullptr;
            if (!cell || !cell->IsAttached()) return 0;
            if (!cell->IsExteriorCell()) return cell->GetFormID();
            auto* world = actor->GetWorldspace();
            return world ? world->GetFormID() : 0;
        }

        Hands Held(Player* player)
        {
            Hands pair;
            pair.keys = EquipmentSync::GetCurrentHandKeys();
            pair.main = EquipmentSync::ClassifyHeldWeapon(player, false, &pair.right);
            pair.off = EquipmentSync::ClassifyHeldWeapon(player, true, &pair.left);
            return pair;
        }

        double Speed(Player* player)
        {
            auto* object = player->GetEquippedObject(false);
            auto* weapon = object ? object->As<RE::TESObjectWEAP>() : nullptr;
            const auto speed = weapon ? weapon->GetSpeed() : 1.0f;
            return std::isfinite(speed) && speed > 0.0f ? speed : 1.0;
        }

        bool Usable(const Slot& skill)
        {
            return skill.gemInstanceId && (!g_config->enforceGemRequirements || skill.requirementMet) &&
                Core::GemForms::AllowsExecution(1, skill.gemId);
        }

        bool Current(const Scene& scene, Player* player)
        {
            return g_scene.load().get() == &scene && Active(scene.generation) && Present(player) &&
                scene.place && Place(player) == scene.place && scene.run == MapDeviceRuntime::GetActiveRunId() &&
                (!scene.run || MapDeviceRuntime::IsRunRewardable(scene.run));
        }

        bool Equipped(const Cast& cast)
        {
            const auto stats = g_engine->GetSnapshot();
            if (!stats || stats->gemGeneration != 1) return false;
            const auto& skill = stats->slotStats[cast.index];
            return (cast.data.kind == Kind::Eclipse || stats->AttackHandsReady(false, cast.hands.Pair())) &&
                Usable(skill) && skill.gemInstanceId == cast.Skill().gemInstanceId &&
                skill.gemId == cast.Skill().gemId;
        }

        bool Valid(const Scene& scene, Player* player, const Cast& cast)
        {
            return Current(scene, player) && Held(player) == cast.hands && Equipped(cast);
        }

        bool Enemy(const Scene& scene, Player* player, Actor* target)
        {
            if (!Alive(target) || Place(target) != scene.place || !SkillExecution::CanDamageTarget(player, target, false)) return false;
            const auto owner = MapDeviceRuntime::GetMapActorScaling(target->GetFormID()).runId;
            return !owner || owner == scene.run;
        }

        bool Clear(Player* player, Point from, Point to)
        {
            const auto delta = to - from;
            const auto length = delta.Length();
            return std::isfinite(length) && (length < 1 || ProjectileRuntime::WallDistance(player, from, delta / length, length) >= length);
        }

        bool CanAct(Player* player, bool cancel)
        {
            const auto* controls = RE::ControlMap::GetSingleton();
            const auto* state = player->AsActorState();
            return controls && controls->IsFightingControlsEnabled() && controls->IsMovementControlsEnabled() &&
                state && state->IsWeaponDrawn() && state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal &&
                !state->IsSwimming() && !state->IsBleedingOut() && !state->IsStaggered() &&
                state->GetKnockState() == RE::KNOCK_STATE_ENUM::kNormal &&
                !player->IsInKillMove() && !player->IsBlocking() && !player->IsOnMount() &&
                (SkillMotion::Gliding() || !player->IsInMidair()) &&
                !player->IsInRagdollState() && !player->IsStaggering() && (cancel || !CycloneRuntime::IsActive());
        }

        // Reject unloaded grid edges (loaded neighbours are fine), wide steps, ledges and gaps. The player may be
        // taller and wider than the centre-line aimed from the camera.
        std::optional<Point> Route(Player* player, Point from, Point dir, float length)
        {
            auto* cell = player->GetParentCell();
            const float height = std::max(140.0f, player->GetHeight() + 8.0f);
            if (!cell || !cell->GetbhkWorld() || !std::isfinite(height) || height > 240 ||
                !(length >= kMinimumDash && length <= 1000) || !(dir.Length() > 0.99f)) return {};
            const Point dest = from + dir * length;
            if (cell->IsExteriorCell()) {
                auto* tes = RE::TES::GetSingleton();
                const auto* next = tes ? tes->GetCell(dest) : nullptr;
                if (!next || !next->IsAttached()) return {};
            }
            float last = from.z;
            const auto samples = static_cast<unsigned>(std::ceil(length / 32.0f));
            for (unsigned i = 1; i <= samples; ++i) {
                auto at = from + dir * (length * static_cast<float>(i) / static_cast<float>(samples));
                at.z = last;
                const auto z = ProjectileRuntime::GroundZ(player, at);
                if (!D::Walkable(z, last)) return {};
                last = z;
            }
            const Point end{ dest.x, dest.y, last + 2 };
            if (!ProjectileRuntime::CanLand(player, end)) return {};
            for (const float w : { -30.0f, 0.0f, 30.0f }) {
                const Point side{ -dir.y * w, dir.x * w, 0 };
                for (const float h : { 12.0f, 65.0f, height }) {
                    const auto offset = side + Point{ 0, 0, h };
                    if (!Clear(player, from + offset, end + offset)) return {};
                }
                if (!Clear(player, end + side + Point{ 0, 0, 6 }, end + side + Point{ 0, 0, height })) return {};
            }
            return end;
        }

        std::optional<Point> Travel(Player* player, Point dir, float length)
        {
            for (const float share : { 1.0f, 0.66f, 0.33f }) {
                if (auto end = Route(player, player->GetPosition(), dir, share * length)) return end;
            }
            return {};
        }

        RE::NiPointer<Actor> Acquire(const Scene& scene, Player* player, Point origin, Point aim, float radius)
        {
            RE::NiPointer<Actor> chosen;
            float best = 0.50f;
            for (const auto& actor : SkillExecution::CollectHostileTargets(player, player->GetPosition(), radius)) {
                auto* target = actor.get();
                if (!Enemy(scene, player, target)) continue;
                const auto center = G::ActorAimCenter(target);
                const auto dir = G::NormalizeVec(center - origin);
                const float score = dir.Dot(aim) - center.GetDistance(origin) * 0.0001f;
                if (score > best && Clear(player, G::ActorAimCenter(player), center)) {
                    best = score;
                    chosen = actor;
                }
            }
            return chosen;
        }

        std::optional<D::Skill> Data(const Stats& stats, std::uint8_t index)
        {
            const auto& skill = stats.slotStats[index];
            const auto save = SaveLoad::GetStateCopy();
            const auto& stored = save.slots[index];
            if (!stored.occupied || stored.gem.instanceId != skill.gemInstanceId || stored.gem.gemId != skill.gemId ||
                !Usable(skill)) return {};
            const auto* def = g_pack->FindGem(skill.gemId, 1, stats.SkillQuality(stored.gem.quality));
            return def ? D::Skill::Read(*def, skill.level, stats.skillDurationMultiplier * skill.supportDamage.durationMult) :
                std::nullopt;
        }

        void ReleaseGlory(Scene& scene)
        {
            if (const auto instance = scene.eclipse.exchange(0)) PassiveRuntime::EndGloryEffect(instance);
        }

        void Bind(Scene& scene, const std::shared_ptr<const Stats>& stats)
        {
            if (stats == scene.current) return;
            std::array<Epoch, Core::kSkillSlotCount> shrouds{};
            scene.current = stats;
            scene.covenants.clear();
            scene.bargain.reset();
            for (std::uint8_t i = 0; i < stats->slotStats.size(); ++i) {
                const auto& skill = stats->slotStats[i];
                const auto kind = D::Identify(skill.gemId);
                if (kind == Kind::None || !Usable(skill)) continue;
                if (kind == Kind::Shroud) shrouds[i] = skill.gemInstanceId;
                if ((kind == Kind::Bargain && skill.auraActive) || kind == Kind::Eclipse) {
                    const auto data = Data(*stats, i);
                    if (!data) continue;
                    Link link{ i, skill.gemInstanceId, *data };
                    if (kind == Kind::Eclipse) scene.covenants.push_back(link);
                    else if (!scene.bargain || scene.bargain->data.countExtraPct < data->countExtraPct) scene.bargain = link;
                }
            }
            const auto active = scene.bargain ? scene.bargain->instance : 0;
            if (scene.activeBargain.exchange(active) != active) {
                scene.critUntil = 0;
                scene.criticalBargain.store(0);
            }
            const bool keepEclipse = std::ranges::find(scene.covenants, scene.eclipse.load(), &Link::instance) != scene.covenants.end();
            {
                std::scoped_lock lock(scene.darknessMutex);
                scene.countExtraPct = scene.bargain ? scene.bargain->data.countExtraPct : 0;
                if (!keepEclipse) scene.darkness.End();
            }
            if (!keepEclipse) ReleaseGlory(scene);
            if (scene.hiddenBy && std::ranges::find(shrouds, scene.hiddenBy) == shrouds.end()) scene.hidden.store(false);
            std::scoped_lock lock(scene.viewMutex);
            scene.shrouds = shrouds;
        }

        std::shared_ptr<Scene> Prepare(Player* player, const std::shared_ptr<const Stats>& stats)
        {
            auto scene = g_scene.load();
            if (scene && !Current(*scene, player)) {
                Reset();
                scene.reset();
            }
            if (!scene) {
                if (std::ranges::none_of(stats->slotStats, [](const Slot& slot) { return D::Identify(slot.gemId) != Kind::None; }))
                    return {};
                scene = std::make_shared<Scene>();
                scene->generation = CombatHooks::CombatGeneration();
                scene->place = Place(player);
                scene->run = MapDeviceRuntime::GetActiveRunId();
                if (!scene->place || (scene->run && !MapDeviceRuntime::IsRunRewardable(scene->run))) return {};
                scene->previousRage = PassiveRuntime::ReadTotemResources(scene->generation).rage;
                g_scene.store(scene);
            }
            if (!Current(*scene, player)) return {};
            Bind(*scene, stats);
            return scene;
        }

        D::Ambush SpendDarkness(Scene& scene)
        {
            std::scoped_lock lock(scene.darknessMutex);
            const auto result = scene.darkness.Spend(scene.hidden.exchange(false), scene.countExtraPct);
            scene.darknessCount.store(scene.darkness.Current());
            return result;
        }

        void Credit(Scene& scene, double amount, bool impale = false)
        {
            double gained{};
            unsigned count{};
            {
                std::scoped_lock lock(scene.darknessMutex);
                gained = impale ? scene.darkness.OnImpale(scene.now) : scene.darkness.Gain(amount);
                if (!(gained > 0)) return;
                count = scene.darkness.Current();
                scene.darknessCount.store(count);
            }
            const auto& stats = *scene.current;
            const unsigned maximum = stats.rageParameters.maximum;
            if (maximum && scene.previousRage + count > maximum) {
                scene.previousRage = maximum > count ? maximum - count : 0;
                PassiveRuntime::LimitRageForDarkness(scene.previousRage, scene.generation);
            }
            for (const auto& covenant : scene.covenants) {
                PassiveRuntime::GainGlory(stats, gained * covenant.data.eclipse.gloryPct / 100,
                    scene.generation, covenant.instance);
            }
        }

        double AdvanceDarkness(Scene& scene, double dt)
        {
            const auto rage = PassiveRuntime::ReadTotemResources(scene.generation).rage;
            bool eclipsed{};
            double underEclipse{};
            {
                std::scoped_lock lock(scene.darknessMutex);
                if (rage > scene.previousRage) scene.darkness.NewRage(rage, scene.current->rageParameters.maximum);
                scene.previousRage = rage;
                scene.contacts.Advance(dt);
                underEclipse = scene.darkness.Advance(dt);
                eclipsed = scene.darkness.Eclipsed();
                scene.darknessCount.store(scene.darkness.Current());
            }
            if (!eclipsed) ReleaseGlory(scene);
            const auto critical = scene.criticalBargain.exchange(0);
            if (scene.bargain && scene.bargain->instance == critical) scene.critUntil = scene.now + 4;
            if (scene.bargain && scene.now < scene.critUntil) {
                const double seconds = std::min(dt, scene.critUntil - scene.now);
                Credit(scene, seconds * scene.bargain->data.regenPerSec);
            }
            scene.now += dt;
            return underEclipse;
        }

        void NewShade(Scene& scene, Player* player, const Cast& cast, Point at)
        {
            const auto maxHealth = player->GetActorValueMax(RE::ActorValue::kHealth);
            const auto ratio = cast.snapshot->poeMaxLife > 0 && maxHealth > 0 ? maxHealth / cast.snapshot->poeMaxLife : 1.0;
            {
                std::scoped_lock lock(scene.viewMutex);
                const auto i = D::NextShade(scene.shades);
                scene.shades[i] = { ++scene.serial, cast.data.duration, cast.data.shadeLife * ratio };
                scene.locations[i] = at;
                scene.attackers.clear();
            }
            scene.scanIn = 0;
            Fx::Play(Fx::kShadeRise, at, player->GetScale(), Core::kShadeRiseSec);
            SoundEffects::Play(Core::SoundCue::ShadowBurst, at);
        }

        void Hold(Epoch key, const char* model, Point pos, float scale = 1, float yaw = 0)
        {
            Fx::Hold(Fx::Owner::Mark, kArt + key, model, pos, scale, yaw);
        }

        void Blinded(Scene& scene, ID id, double until, bool engulf)
        {
            std::scoped_lock lock(scene.viewMutex);
            auto& entry = scene.exposure[id];
            auto& end = engulf ? entry.engulfed : entry.blind;
            end = std::max(end, until);
        }

        bool IsPoisoned(ID id)
        {
            const auto state = AilmentRuntime::GetStateCopy(id);
            return state && state->activePoisonCount > 0;
        }

        void RecoverImpales(Scene& scene, Actor* target)
        {
            auto stacks = Core::ActiveEnemyImpales().TakeCorpse(target->GetFormID(), scene.generation);
            if (stacks.empty()) return;
            Corpse corpse{ target->GetHandle(), target->GetPosition(), std::move(stacks), IsPoisoned(target->GetFormID()) };
            std::scoped_lock lock(scene.viewMutex);
            if (scene.corpsesPending.size() < kMaxAreaEvents) scene.corpsesPending.push_back(std::move(corpse));
        }

        bool Impale(Scene& scene, const Cast& cast, Actor* target, double physical)
        {
            const auto id = target->GetFormID();
            // The second stat set of Ethereal Knives has its own base multiplier
            // and does not inherit the first set's +100% impale magnitude.
            if (!Core::ActiveEnemyImpales().ApplyDagger(id, scene.generation, physical,
                    cast.spectral ? 0.0 : cast.data.impaleMorePct, cast.spectral)) return false;
            if (const auto it = scene.marks.find(id); it != scene.marks.end() && it->second.until > scene.now &&
                it->second.target.get().get() == target) Credit(scene, 1, true);
            if (target->IsDead()) RecoverImpales(scene, target);
            return true;
        }

        enum class Part { Strike, Grasp, Shroud, Knife, Extract, Blade, Echo, Dash };

        void AddChaos(Packet& packet, double percent)
        {
            if (!(percent > 0)) return;
            const double amount = packet.TotalAverage() * percent / 100;
            auto& chaos = packet.byType[static_cast<std::size_t>(Type::Chaos)];
            chaos.min += amount;
            chaos.max += amount;
        }

        bool Hit(Scene& scene, Player* player, const Cast& cast, Actor* target, Part part, Hand hand = Hand::Main,
            double factor = 1.0, const D::Orbit::Blade* blade = nullptr)
        {
            if (!Valid(scene, player, cast) || !Enemy(scene, player, target)) return false;
            const auto& stats = *cast.snapshot;
            const auto& skill = cast.Skill();
            const bool projectile = part == Part::Knife;
            const bool melee = part == Part::Strike || part == Part::Shroud || part == Part::Echo || part == Part::Dash;
            const bool noHit = projectile && cast.spectral;
            const bool boosted = cast.ancestral && (part == Part::Strike || part == Part::Echo);
            auto [damage, conditions, gain] = skill.AttackDamage(boosted, boosted && cast.avatarFire);
            gain.Apply(cast.bonus, damage, conditions, skill.dealNoElemental, skill.dealNoChaos);
            const auto forced = CombatHooks::GetTestCritOverride();
            const bool critical = forced == 1 || (forced < 0 && !stats.resoluteTechnique && 100 * Roll() < skill.EffectiveCritChancePct());
            if (Core::HasRandomElementExtra(damage) || Core::HasRandomElementExtra(conditions.basis)) {
                const auto chosen = static_cast<std::size_t>(Roll() * 3.0);
                damage = Core::ResolveRandomElementExtra(damage, chosen);
                conditions.basis = Core::ResolveRandomElementExtra(conditions.basis, chosen);
            }
            const auto life = PassiveRuntime::TargetLife(target, conditions.NeedsOpening(critical ? skill.targetCritical.openingPct : 0));
            Packet ailments;
            (void)ResolveTargetAilmentHit(target, damage, conditions, ailments,
                critical ? skill.targetCritical : Core::TargetCriticalBonus{}, &life);
            skill.supportDamage.ApplyCloseCombat(player->GetPosition().GetDistance(target->GetPosition()) / kMetre, damage, ailments);
            factor *= critical ? std::max(1.0, skill.critMultiplierPct / 100) : 1.0;
            if (noHit) factor *= cast.data.spectralFactor;
            if (part != Part::Grasp) factor *= cast.ambush.Damage();
            for (std::size_t i = 0; i < damage.byType.size(); ++i) {
                const double roll = forced >= 0 ? 0.5 : Roll();
                for (auto* packet : { &damage, &ailments }) {
                    auto& range = packet->byType[i];
                    const double value = std::max(0.0, std::lerp(range.min, range.max, roll)) * factor;
                    range = { value, value };
                }
            }
            if (!skill.dealNoChaos && !stats.passiveAilments.dealOnlyFire) {
                const auto extra = blade && blade->spectral ? cast.data.bladeSpectralPct : cast.data.extraChaosPct;
                AddChaos(damage, extra);
                AddChaos(ailments, extra);
            }
            const auto poe = damage.TotalAverage();
            const double amount = Core::ConvertOffenseHit(poe, stats.exileLevel, *g_pack, *g_config);
            if (!(poe > 0 && amount > 0 && std::isfinite(amount))) return false;
            const auto fraction = Core::PhysicalDamageFraction(damage);
            if (noHit) return Impale(scene, cast, target, amount * fraction);
            const auto strongest = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
            const auto type = static_cast<Type>(strongest - damage.byType.begin());
            const auto* penetration = skill.elementalPenetration ? &skill.penetrationPct : nullptr;
            const auto id = target->GetFormID();
            double dealt{}, physical{};
            Extraction extraction{ id };
            {
                Scope<const Packet*> suppress(g_noExtraction, projectile || part == Part::Blade ? &damage : nullptr);
                Scope<Extraction*> capture(g_extraction, part == Part::Extract ? &extraction : nullptr);
                if (!SkillExecution::DealDirectSkillDamage(target, amount, type, false, false, false, fraction, &damage,
                        penetration, &stats, part == Part::Strike, &dealt,
                        part == Part::Strike ? SkillExecution::Blow(hand == Hand::Off) : SkillExecution::Origin::SecondaryAttack,
                        std::nullopt, &physical)) return false;
            }
            // 던진 칼은 엔진의 투사체가 아니므로 적중 이벤트와 움찔을 우리가 낸다.
            if (part == Part::Knife) HitReaction::OnSkillHit(target, dealt * SkillExecution::GetDifficultyMultiplier(false), nullptr, false, true);
            if (!Current(scene, player)) return false;
            if (projectile) (void)Impale(scene, cast, target, amount * fraction);
            if (part == Part::Extract && extraction.success && scene.cloud)
                (void)scene.cloud->orbit.Create(cast.data, extraction.spectral, extraction.poisoned);
            if ((part == Part::Strike || part == Part::Echo) && cast.data.kind == Kind::Night) {
                const double until = scene.now + cast.data.duration;
                scene.marks.insert_or_assign(id, Mark{ cast, target->GetHandle(), until });
                Blinded(scene, id, until, true);
            }
            PassiveRuntime::HitReport report{ target, critical, true, &stats, scene.generation,
                Core::IsOpening(life) ? conditions.openingLife : 0.0 };
            {
                const bool secondary = part == Part::Grasp || part == Part::Dash;
                Scope<const PassiveRuntime::HitReport*> quiet(g_quiet,
                    D::PreservesStealth(cast.data.kind, secondary) ? &report : nullptr);
                PassiveRuntime::RecordHit(report);
            }
            Core::SkillAilmentModifiers mods;
            mods.hand = hand;
            mods.projectile = projectile;
            mods.rageMeleeHit = melee;
            if (melee) {
                mods.rageSupport = skill.supportDamage.rageMeleeHit;
                RallyRuntime::OnMeleeHit(target, cast.bonus, part != Part::Shroud);
            }
            mods.poisonChancePct = skill.supportPoisonChancePct;
            mods.heavyStunCharges = skill.supportHeavyStunCharges;
            mods.cannotPoison = skill.dealNoChaos;
            mods.stunBuildupMorePct = cast.data.stunMorePct;
            mods.poisonEffectMorePct = blade && blade->poisoned ? cast.data.bladePoisonPct : 0.0;
            mods.damageDealtPoe = dealt * poe / amount;
            if (melee) PassiveRuntime::Record(Core::PassiveCondition::MeleeHit, scene.generation);
            PassiveRuntime::RecordAttackRecovery(stats, hand, physical * poe / amount, scene.generation);
            (void)AilmentRuntime::ApplyPlayerHitAilments(target, ailments, critical, AilmentRuntime::HitKind::Attack,
                skill.igniteChancePct, stats.starforgeShock, 0, 0, 0, false, projectile ? skill.projectileAilmentChanceIncPct : 0.0,
                mods, penetration, true, life, scene.generation, cast.snapshot);
            if (critical && Current(scene, player)) {
                if (Core::HasElementalHitDamage(damage)) CombatHooks::NotifyPlayerElementalCrit();
                MetaRuntime::ReportCrit(target, poe, false);
            }
            return true;
        }

        void Erupt(Scene& scene, Player* player, const Burst& burst)
        {
            if (!burst.spectral && !burst.poisoned) return;
            Packet packet;
            const double chaos = burst.spectral ? 0.60 * burst.stored : 0;
            const double physical = burst.poisoned ? 0.20 * burst.stored : 0;
            packet.byType[static_cast<std::size_t>(Type::Physical)] = { physical, physical };
            packet.byType[static_cast<std::size_t>(Type::Chaos)] = { chaos, chaos };
            const auto radius = 1.5f * kMetre;
            if (burst.poisoned) Fx::Play(Fx::kPlagueSplash, burst.point, radius / Fx::kModelRadius, 0.4f);
            else Fx::Play(Fx::kShadowBurst, burst.point, radius / Fx::kModelRadius, Core::kShadowBurstSec);
            SoundEffects::Play(burst.poisoned ? Core::SoundCue::PoisonBurst : Core::SoundCue::ShadowBurst, burst.point);
            for (const auto& actor : SkillExecution::CollectHostileTargets(player, burst.point, radius)) {
                auto* target = actor.get();
                if (!Current(scene, player) || !Enemy(scene, player, target) ||
                    !Clear(player, burst.point + Point{ 0, 0, 55 }, G::ActorAimCenter(target))) continue;
                Scope<const Packet*> suppress(g_noExtraction, &packet);
                if (!SkillExecution::DealDirectSkillDamage(target, chaos + physical, chaos ? Type::Chaos : Type::Physical,
                        false, false, false, Core::PhysicalDamageFraction(packet), &packet, nullptr, scene.current.get(),
                        false, nullptr, SkillExecution::Origin::SecondaryAttack)) continue;
                scene.hidden.store(false);
                if (burst.poisoned && Alive(target)) {
                    const auto id = target->GetFormID();
                    std::scoped_lock lock(scene.viewMutex);
                    scene.wounds[id].Add(scene.now);
                }
            }
        }

        void Grasp(Scene& scene, Player* player, const Cast& cast, Point at)
        {
            if (!Valid(scene, player, cast)) return;
            const auto radius = cast.Radius(cast.data.graspRadius);
            Fx::Play(Fx::kShadowBurst, at, radius / Fx::kModelRadius, Core::kShadowBurstSec);
            SoundEffects::Play(Core::SoundCue::ShadowBurst, at);
            for (const auto& actor : SkillExecution::CollectHostileTargets(player, at, radius)) {
                if (Enemy(scene, player, actor.get()) && Clear(player, at + Point{ 0, 0, 55 }, G::ActorAimCenter(actor.get())))
                    (void)Hit(scene, player, cast, actor.get(), Part::Grasp, Hand::Main, cast.data.graspFactor);
            }
            const auto& support = cast.Skill().supportDamage;
            const unsigned count = Core::RemnantCount(scene.current->passiveAilments.remnantExtraChancePct,
                support.additionalRemnantChancePct, 100 * Roll());
            for (unsigned i = 0; i < count && scene.remnants.size() < kMaxAreaEvents; ++i)
                scene.remnants.push_back({ at, scene.now + cast.data.remnantSeconds, ++scene.serial,
                    100 * Roll() < scene.current->passiveAilments.remnantDoubleChancePct, support.remnantPickupRangeIncPct });
        }

        void Events(Scene& scene, Player* player)
        {
            std::vector<Loss> losses;
            std::vector<Burst> bursts;
            std::vector<Corpse> corpses;
            std::array<Epoch, Core::kSkillSlotCount> refresh{};
            {
                std::scoped_lock lock(scene.viewMutex);
                losses.swap(scene.losses);
                bursts.swap(scene.bursts);
                corpses.swap(scene.corpsesPending);
                refresh.swap(scene.refresh);
            }
            for (std::size_t i = 0; i < refresh.size(); ++i) {
                if (refresh[i] && refresh[i] == scene.shrouds[i] && Current(scene, player))
                    g_skills->ResetCooldown(refresh[i]);
            }
            for (auto& corpse : corpses) {
                if (scene.corpses.size() >= kMaxAreaEvents) break;
                corpse.until = scene.now + 30;
                scene.corpses.push_back(std::move(corpse));
            }
            std::erase_if(scene.corpses, [&](const Corpse& corpse) {
                const auto actor = corpse.target.get();
                return scene.now >= corpse.until || corpse.stacks.empty() || !actor || !actor->IsDead() ||
                    actor->IsDeleted() || actor->IsDisabled() || Place(actor.get()) != scene.place;
            });
            for (const auto& burst : bursts) {
                if (!Current(scene, player)) return;
                Erupt(scene, player, burst);
            }
            for (auto it = scene.marks.begin(); it != scene.marks.end();) {
                const auto id = it->first;
                const auto& mark = it->second;
                const auto dead = std::ranges::find(losses, id, &Loss::id);
                const auto target = mark.target.get();
                const auto ailment = AilmentRuntime::GetStateCopy(id);
                const bool active = mark.until > scene.now && Equipped(mark.cast);
                if (active && dead == losses.end() && Alive(target.get()) && Place(target.get()) == scene.place &&
                    !(ailment && ailment->Immobilised())) {
                    SkillCues::Mark(SkillCues::Sign::Grasp, *target);
                    ++it;
                    continue;
                }
                {
                    std::scoped_lock lock(scene.viewMutex);
                    if (const auto entry = scene.exposure.find(id); entry != scene.exposure.end()) entry->second.engulfed = 0;
                }
                if (active && (dead != losses.end() || (target && (target->IsDead() || (ailment && ailment->Immobilised())))))
                    Grasp(scene, player, mark.cast, dead != losses.end() ? dead->point : target->GetPosition());
                it = scene.marks.erase(it);
            }
            std::erase_if(scene.remnants, [&](const Remnant& drop) {
                if (drop.until <= scene.now) return true;
                const double reach = kMetre * std::max(0.0, 1 +
                    (scene.current->passiveAilments.remnantRangeIncPct + drop.rangeIncPct) / 100);
                if (player->GetPosition().GetDistance(drop.point) <= reach &&
                    Clear(player, G::ActorAimCenter(player), drop.point + Point{ 0, 0, 48 })) {
                    Credit(scene, drop.twice ? 6 : 3);
                    PassiveRuntime::Record(Core::PassiveCondition::CollectedRemnant, scene.generation);
                    SoundEffects::Play(Core::SoundCue::CollectMana, drop.point);
                    return true;
                }
                Hold(drop.serial, Fx::kRemnantNight, drop.point + Point{ 0, 0, 26 }, 0.8f);
                return false;
            });
        }

        using Clones = std::array<std::pair<D::Shade, Point>, 3>;

        Clones ClonesAt(Scene& scene, double seconds = 0)
        {
            Clones result;
            std::scoped_lock lock(scene.viewMutex);
            scene.viewNow = scene.now;
            std::erase_if(scene.exposure, [&](const auto& entry) {
                const auto& e = entry.second;
                return std::max({ e.alert, e.blind, e.engulfed }) <= scene.now;
            });
            std::erase_if(scene.wounds, [&](const auto& entry) { return entry.second.Factor(scene.now) <= 1; });
            for (unsigned i = 0; i < result.size(); ++i) {
                auto& shade = scene.shades[i];
                shade.remaining = std::max(0.0, shade.remaining - seconds);
                result[i] = { shade, scene.locations[i] };
            }
            return result;
        }

        // A shade is a transient combat decoy, never a spawned persistent reference.
        // Only attacks made by a nearby hostile with a clear line can be intercepted.
        void Perception(Scene& scene, Player* player, double dt, double frozen)
        {
            const auto clones = ClonesAt(scene, std::max(0.0, dt - frozen));
            bool alive = false;
            for (const auto& [shade, at] : clones) {
                if (!shade.Alive()) continue;
                alive = true;
                Hold(shade.serial, Fx::kSmokeCloak, at, 1.1f);
                Hold(0x200000000ULL + shade.serial, Fx::kSignGrasp, at + Point{ 0, 0, 118 }, 0.6f);
            }
            const bool hidden = scene.hidden.load();
            if (hidden) Hold(0x300000000ULL, Fx::kSmokeCloak, player->GetPosition(), player->GetScale());
            if (scene.eclipse.load()) Hold(0x700000000ULL, Fx::kEclipseSun, player->GetPosition(), player->GetScale());
            if (!hidden) scene.detection.clear();
            if (!hidden && !alive) return;
            const bool sprint = hidden && player->AsActorState() && player->AsActorState()->IsSprinting();
            scene.scanIn -= dt;
            if (scene.scanIn > 0 && !sprint) return;
            const double elapsed = std::clamp(scene.now - scene.lastScan, 0.0, 0.5);
            scene.lastScan = scene.now;
            scene.scanIn = 0.1;
            const auto here = player->GetPosition();
            std::unordered_map<ID, D::Detection> detections;
            std::unordered_map<ID, D::ShadeContact> attackers;
            for (const auto& actor : SkillExecution::CollectHostileTargets(player, here, 20 * kMetre)) {
                auto* target = actor.get();
                if (!Enemy(scene, player, target)) continue;
                const auto id = target->GetFormID();
                const auto center = G::ActorAimCenter(target);
                const auto distance = G::DistanceToBody(here, target);
                if (alive) {
                    auto& distances = attackers[id];
                    distances.playerDistance = distance / kMetre;
                    for (unsigned i = 0; i < clones.size(); ++i) {
                        const auto& [shade, at] = clones[i];
                        const auto gap = G::DistanceToBody(at, target);
                        if (shade.Alive() && gap <= distance + (hidden ? 6 * kMetre : 0) &&
                            Clear(player, center, at + Point{ 0, 0, 68 })) distances.metres[i] = gap / kMetre;
                    }
                }
                if (!hidden) continue;
                const bool unique = SkillExecution::IsBossOrDragon(target);
                const bool blind = AilmentRuntime::Debuffs(id).blind.Factor() < 1;
                bool alert{};
                {
                    std::scoped_lock lock(scene.viewMutex);
                    const auto it = scene.exposure.find(id);
                    alert = it != scene.exposure.end() && it->second.alert > scene.now;
                }
                auto cone = scene.detection[id];
                const bool detected = cone.Advance(elapsed, distance / kMetre, target->GetHeight(), unique,
                    alert, blind, sprint, true);
                if (!(cone.progress > 0) || !Clear(player, center, G::ActorAimCenter(player))) continue;
                detections.emplace(id, cone);
                // 들키기에 가까울수록 눈이 커진다.
                SkillCues::Mark(SkillCues::Sign::Sense, *target, 0.7f + 0.9f * static_cast<float>(cone.progress));
                if (detected) scene.hidden.store(false);
            }
            scene.detection.swap(detections);
            std::scoped_lock lock(scene.viewMutex);
            scene.attackers.swap(attackers);
        }

        void Shroud(Scene& scene, Player* player, const Sequence& action)
        {
            const auto& cast = action.cast;
            const auto at = action.from;
            const auto inner = cast.Radius(cast.data.radius);
            const auto outer = cast.Radius(cast.data.secondaryRadius);
            Fx::Play(Fx::kSmokeScreen, at, inner / Fx::kModelRadius, Core::kSmokeScreenSec);
            SoundEffects::Play(Core::SoundCue::SmokeScreen, at);
            for (const auto& actor : SkillExecution::CollectHostileTargets(player, at, std::max(outer, 14 * kMetre))) {
                auto* target = actor.get();
                if (!Enemy(scene, player, target)) continue;
                const auto id = target->GetFormID();
                const bool unique = SkillExecution::IsBossOrDragon(target);
                const auto distance = G::DistanceToBody(at, target);
                const bool inRange = distance <= (unique ? outer : inner) &&
                    Clear(player, at + Point{ 0, 0, 65 }, G::ActorAimCenter(target));
                {
                    std::scoped_lock lock(scene.viewMutex);
                    auto& status = scene.exposure[id];
                    if (inRange && !(unique && status.alert > scene.now)) status.blind = scene.now + 4;
                    status.alert = scene.now + 8;
                    status.unique = unique;
                }
                if (inRange && distance <= inner) (void)Hit(scene, player, cast, target, Part::Shroud);
            }
        }

        Point AimOf(Scene& scene, Player* player, const Sequence& action)
        {
            const auto locked = action.target.get();
            const auto direction = Enemy(scene, player, locked.get()) ? locked->GetPosition() - player->GetPosition() : action.aim;
            return G::NormalizeVec({ direction.x, direction.y, 0 });
        }

        void Swing(Scene& scene, Player* player, const Sequence& action, unsigned step)
        {
            const auto& cast = action.cast;
            const bool night = cast.data.kind == Kind::Night;
            SkillMotion::Strike(cast.period, AimOf(scene, player, action), step > 0, night ? Core::SkillMotion::Flurry : Core::SkillMotion::Stabs,
                night ? -1 : static_cast<int>(step), !night && step + 1 == action.count);
        }

        void Combo(Scene& scene, Player* player, const Sequence& action, unsigned step)
        {
            const auto& cast = action.cast;
            const bool night = cast.data.kind == Kind::Night;
            const auto stage = D::StrikeStep::At(cast.data.kind, cast.ambush.hidden, cast.hands.Pair(), cast.ancestral, step);
            const auto at = player->GetPosition();
            const auto aim = AimOf(scene, player, action);
            const float reach = cast.Radius(14 + (night ? (cast.ambush.hidden ? cast.data.secondaryRadius : cast.data.radius) : 2),
                cast.ancestral);
            const double factor = night && stage.both ? cast.data.dualHitMult : 1;
            const auto sweep = [&](Point from, bool echo, bool shade = false) {
                if (!Valid(scene, player, cast)) return;
                const auto modifier = echo ? D::StrikeStep::kEchoDamage : 1.0;
                const Point waist{ 0, 0, 66 };
                if (shade || (cast.ambush.hidden && !echo)) Fx::Play(Fx::kShadowSlash, from + waist, reach / Fx::kModelRadius, Core::kShadowSlashSec, aim);
                else if (echo) Fx::Play(Fx::kEchoSlash, from + waist, reach / Fx::kModelRadius, Core::kEchoSlashSec, aim);
                else Fx::Play(Fx::kDaggerCut, from + waist, reach / Fx::kModelRadius, Core::kWeaponCutSec, aim);
                for (const auto& actor : SkillExecution::CollectHostileTargets(player, from, reach)) {
                    auto* target = actor.get();
                    if (!Enemy(scene, player, target)) continue;
                    auto delta = target->GetPosition() - from;
                    delta.z = 0;
                    if ((delta.Length() > 48 && G::NormalizeVec(delta).Dot(aim) < (cast.ambush.hidden ? 0.0f : 0.42f)) ||
                        !Clear(player, from + Point{ 0, 0, 68 }, G::ActorAimCenter(target))) continue;
                    const auto kind = echo ? Part::Echo : Part::Strike;
                    (void)Hit(scene, player, cast, target, kind, Hand::Main, factor * modifier);
                    if (stage.both) (void)Hit(scene, player, cast, target, kind, Hand::Off, factor * modifier);
                }
            };
            SoundEffects::Play(cast.ambush.hidden ? Core::SoundCue::ShadowStrike : Core::SoundCue::DaggerSlash, at);
            if (stage.spirits) SoundEffects::Play(Core::SoundCue::EchoStrike, at);
            sweep(at, false);
            // Echo the whole step, not each enemy or hand hit by the step.
            for (unsigned i = 0; i < stage.spirits && Valid(scene, player, cast); ++i) {
                const float side = i ? 1.0f : -1.0f;
                auto echo = at + Point{ aim.y * side * 34, -aim.x * side * 34, 0 };
                if (!Clear(player, G::ActorAimCenter(player), echo + Point{ 0, 0, 65 })) echo = at;
                sweep(echo, true);
            }
            if (stage.echoShades && Valid(scene, player, cast)) {
                for (const auto& [shade, where] : ClonesAt(scene)) {
                    if (shade.Alive()) sweep(where, true, true);
                }
            }
            if (!stage.final || !Valid(scene, player, cast)) return;
            NewShade(scene, player, cast, at);
            // The last strike calls every living shade to the target. Each checks its
            // own swept line once, and comes to rest at the far end of its dash.
            const auto clones = ClonesAt(scene);
            const float span = static_cast<float>(cast.data.secondaryRadius) * kScale;
            const auto center = at + aim * std::min(120.0f, reach);
            for (unsigned i = 0; i < clones.size(); ++i) {
                const auto& shade = clones[i].first;
                if (!shade.Alive()) continue;
                const auto dir = G::RotateYaw(aim, (static_cast<float>(i) - 1.0f) * 0.55f);
                auto from = center - dir * 100.0f;
                if (!Clear(player, at + Point{ 0, 0, 65 }, from + Point{ 0, 0, 65 })) from = at;
                const auto length = ProjectileRuntime::WallDistance(player, from + Point{ 0, 0, 65 }, dir, span);
                if (!(length > 0 && length <= span)) continue;
                const auto to = from + dir * length;
                Fx::Play(Fx::kShadeDash, from + Point{ 0, 0, 65 }, length / Fx::kModelRadius, Core::kShadeDashSec, dir);
                {
                    std::scoped_lock lock(scene.viewMutex);
                    if (!scene.shades[i].Alive() || scene.shades[i].serial != shade.serial) continue;
                    scene.locations[i] = to;
                    scene.attackers.clear();
                    scene.scanIn = 0;
                }
                for (const auto& actor : SkillExecution::CollectHostileTargets(player, from, length + 50)) {
                    auto* target = actor.get();
                    if (!Enemy(scene, player, target)) continue;
                    const auto closest = from + dir * std::clamp((target->GetPosition() - from).Dot(dir), 0.0f, length);
                    if (G::DistanceToBody(closest, target) > 50 || !Clear(player, from + Point{ 0, 0, 65 }, G::ActorAimCenter(target))) continue;
                    (void)Hit(scene, player, cast, target, Part::Dash, Hand::Main, cast.data.shadeFactor);
                    if (cast.hands.Pair()) (void)Hit(scene, player, cast, target, Part::Dash, Hand::Off, cast.data.shadeFactor);
                }
            }
        }

        // 무기를 쥔 손의 자리. 3인칭의 몸이 없으면 비어 있다.
        std::optional<Point> GripOf(Player* player, Hand hand)
        {
            const auto* camera = RE::PlayerCamera::GetSingleton();
            auto* root = camera && !camera->IsInFirstPerson() ? player->Get3D(false) : nullptr;
            const auto* grip = root ? root->GetObjectByName(hand == Hand::Off ? "SHIELD" : "WEAPON") : nullptr;
            return grip ? std::optional{ grip->world.translate } : std::nullopt;
        }

        void Launch(Scene& scene, Player* player, const Sequence& action, unsigned shot)
        {
            if (scene.flights.size() >= kMaxFlights) return;
            const auto& cast = action.cast;
            const auto& skill = cast.Skill();
            const auto& data = cast.data;
            const double fan = cast.spectral ? data.spectralFanDegrees : data.fanDegrees;
            const double angle = D::DirectionDegrees(data.kind, shot, action.count, fan);
            Flight flight;
            flight.cast = cast;
            flight.serial = ++scene.serial;
            flight.point = G::ActorAimCenter(player);
            const auto aim = action.focus ? G::NormalizeVec(*action.focus - flight.point) : action.aim;
            flight.direction = G::RotateYaw(aim, static_cast<float>(angle) * kRad);
            flight.speed = 18.5 * kMetre * skill.projectileSpeedMult * (cast.spectral ? data.spectralSpeedMult : 1);
            flight.hand = cast.hands.Pair() && (shot % 2) ? Hand::Off : Hand::Main;
            flight.chains = skill.chainCount + (100 * Roll() < skill.additionalChainChancePct ? 1u : 0u);
            if (data.kind == Kind::Knives)
                if (const auto grip = GripOf(player, flight.hand)) flight.lead = *grip - flight.point;
            if (flight.speed > 0 && std::isfinite(flight.speed)) scene.flights.push_back(std::move(flight));
        }

        // 조준선이 닿는 자리. 땅을 겨누면 그 위 허리 높이로 본다. 발밑을 겨눈 칼이 던지자마자 땅에 박히지 않는다.
        Point Focus(const Point& origin, const Point& aim)
        {
            Point end;
            if (const auto actor = ProjectileRuntime::TraceTotemShot(origin, aim, 24 * kMetre, end)) return G::ActorAimCenter(actor.get());
            return aim.z < 0.0f ? end + Point{ 0, 0, 55 } : end;
        }

        // 단검 투척의 동작 길이와, 뛴 채로 팔을 뿌려 칼이 손을 떠나는 때. 다음 공격보다 늦게 던지지는 않는다.
        // 칼날 선회는 몸이 돌기 시작한 뒤에 첫 칼이 나간다.
        constexpr double kWhirlLead = 0.07;
        double ThrowSec(const Cast& cast) { return std::clamp(cast.period, 0.5, 0.8); }
        double ThrowAt(const Cast& cast)
        {
            return std::min(cast.period * 0.5, Core::ContactSec(ThrowSec(cast), Core::kHopContact, Core::kHopRising));
        }

        void Perform(Scene& scene, Player* player, double dt)
        {
            if (!scene.action) return;
            auto& action = *scene.action;
            const auto& cast = action.cast;
            const auto kind = cast.data.kind;
            if (!Valid(scene, player, cast) || !CanAct(player, false)) {
                scene.action.reset();
                return;
            }
            action.time += dt;
            if (kind == Kind::Whirl || kind == Kind::Knives) {
                // Distribute the spiral over the dash. A late frame still launches
                // each due knife from the part of the path it actually traversed.
                const bool whirl = kind == Kind::Whirl;
                const double lead = whirl ? std::min(cast.period * 0.25, kWhirlLead) : ThrowAt(cast);
                if (action.time < lead) return;
                const double progress = whirl ? std::min(1.0, (action.time - lead) / (cast.period - lead)) : 1.0;
                const auto due = std::min(action.count, std::max(1u, static_cast<unsigned>(std::ceil(progress * action.count))));
                if (action.next == 0) {
                    // 어둠이나 은신을 쓴 던지기는 칼이 늘거나 세진다. 몸에서 어둠이 터져 나온다.
                    const bool dark = cast.spectral || cast.ambush.hidden || cast.ambush.expended > 0;
                    if (dark) {
                        if (whirl) Fx::PlayOnPlayer(Fx::kShadowSlash, 66.0f, 1.0f, Core::kShadowSlashSec, action.aim);
                        SoundEffects::Play(Core::SoundCue::ShadowBurst, player->GetPosition());
                    }
                    if (!whirl) {
                        auto sweep = G::ActorAimCenter(player);
                        if (const auto grip = GripOf(player, Hand::Main)) sweep.z = grip->z;  // 팔이 지나간 높이에 호를 그린다
                        Fx::Play(dark ? Fx::kKnifeThrowShadow : Fx::kKnifeThrow, sweep, player->GetScale(), Core::kKnifeThrowSec, action.aim);
                    }
                    SoundEffects::Play(whirl ? Core::SoundCue::WhirlingDaggers : Core::SoundCue::KnifeThrow, player->GetPosition());
                }
                if (whirl) Hold(0x600000000ULL, Fx::kWhirlingDaggers, G::ActorAimCenter(player), player->GetScale());
                while (action.next < due && Current(scene, player)) {
                    if (action.segments) {
                        const auto segment = ((action.next + 1) * action.segments + action.count / 2) / action.count;
                        if (segment > action.completed) {
                            // Movement input stays live during the dash. Keep any sidestep and
                            // add only what is still missing along the dash line.
                            const auto here = player->GetPosition();
                            Point line = action.end - action.from;
                            line.z = 0;
                            const auto length = line.Length();
                            const auto along = (here - action.from).Dot(line) / length;
                            const auto advance = static_cast<float>(D::DashAdvance(length, action.segments, segment, along));
                            if (advance <= 0) action.completed = segment;
                            else if (advance >= kMinimumDash) {
                                const auto landing = Route(player, here, line / length, advance);
                                if (!landing) action.segments = 0;
                                else {
                                    SkillMotion::Glide(*landing, cast.period / action.segments);
                                    action.completed = segment;
                                }
                            }
                        }
                    }
                    Launch(scene, player, action, action.next++);
                }
            } else {
                while (action.swung < action.count && action.time >= action.swung * cast.period)
                    Swing(scene, player, action, action.swung++);
                const double contact = Core::ContactSec(Core::MotionClock::CutSec(cast.period), Core::kCutContact);
                while (action.next < action.count && action.time >= action.next * cast.period + contact && Current(scene, player)) {
                    Combo(scene, player, action, action.next);
                    ++action.next;
                }
            }
            if (action.next >= action.count) scene.action.reset();
        }

        bool ExitBody(Flight& flight, Player* player, Actor* target)
        {
            // Move to the first free ray sample without piercing a wall behind the target.
            const auto old = flight.point;
            float offset = 8;
            while (offset < 200 && G::DistanceToBody(old + flight.direction * offset, target) < 8) offset += 12;
            flight.point = old + flight.direction * offset;
            flight.distance += offset;
            return Clear(player, old, flight.point);
        }

        bool Advance(Scene& scene, Player* player, Flight& shot, double dt)
        {
            if (!Valid(scene, player, shot.cast)) return false;
            const auto& skill = shot.cast.Skill();
            const auto travel = static_cast<float>(std::min(shot.speed * dt, 24 * kMetre - shot.distance));
            if (!(travel > 0) || !std::isfinite(travel)) return false;
            const auto start = shot.point;
            Point end;
            auto actor = ProjectileRuntime::TraceTotemShot(start, shot.direction, travel, end);
            const auto actual = start.GetDistance(end);
            shot.distance += actual;
            shot.point = end;
            if (!actor) return actual + 0.1f >= travel && shot.distance < 24 * kMetre;
            const auto id = actor->GetFormID();
            if (!Enemy(scene, player, actor.get()) || std::ranges::find(shot.struck, id) != shot.struck.end() ||
                shot.struck.size() >= 24) return false;
            shot.struck.push_back(id);
            const auto factor = (shot.forked ? skill.forkedProjectileDamageMult : 1) *
                (shot.chained ? skill.afterChainDamageMult : 1) * (shot.pierced ? skill.piercedEnemyDamageMult : 1);
            {
                const HitImpact::Contact contact{ *actor, end };
                (void)Hit(scene, player, shot.cast, actor.get(), Part::Knife, shot.hand, factor);
            }
            Fx::Play(shot.cast.spectral ? Fx::kKnifeHitShadow : Fx::kKnifeHit, end, 0.85f, Core::kKnifeHitSec, shot.direction);
            if (skill.alwaysPierce || shot.pierced < skill.pierceCount ||
                100 * Roll() < skill.projectilePierceChancePct + skill.supportPierceChancePct) {
                ++shot.pierced;
                return ExitBody(shot, player, actor.get());
            }
            if (!shot.forked && skill.forkEnabled) {
                const unsigned forks = 100 * Roll() < skill.additionalForkProjectileChancePct ? 3 : 2;
                for (unsigned i = 0; i < forks && scene.flights.size() < kMaxFlights; ++i) {
                    auto next = shot;
                    next.serial = ++scene.serial;
                    next.forked = true;
                    next.direction = G::RotateYaw(shot.direction, G::kForkYaws[i]);
                    if (ExitBody(next, player, actor.get())) scene.flights.push_back(std::move(next));
                }
                return false;
            }
            if (!shot.chains) return false;
            RE::NiPointer<Actor> closest;
            float distance = G::kChainSearchRadius;
            for (const auto& other : SkillExecution::CollectHostileTargets(player, end, distance)) {
                if (!Enemy(scene, player, other.get()) ||
                    std::ranges::find(shot.struck, other->GetFormID()) != shot.struck.end()) continue;
                const auto point = G::ActorAimCenter(other.get());
                const auto gap = point.GetDistance(end);
                if (gap < distance && Clear(player, end, point)) {
                    distance = gap;
                    closest = other;
                }
            }
            if (!closest) return false;
            shot.direction = G::NormalizeVec(G::ActorAimCenter(closest.get()) - end);
            shot.chained = true;
            --shot.chains;
            return ExitBody(shot, player, actor.get());
        }

        void AdvanceFlights(Scene& scene, Player* player, double dt)
        {
            if (scene.flights.empty()) return;
            constexpr double kLeadSec = 0.08;  // 손에서 떠난 칼이 조준한 길에 드는 시간
            std::vector<Flight> flights;
            flights.swap(scene.flights);
            scene.flights.reserve(flights.size());
            for (auto& shot : flights) {
                if (!Advance(scene, player, shot, dt) || scene.flights.size() >= kMaxFlights) {
                    Fx::Drop(Fx::Owner::Mark, kArt + shot.serial);  // 그대로 두면 멎은 칼이 허공에 떠 있다
                    continue;
                }
                shot.age += dt;
                const auto shown = shot.point + shot.lead * static_cast<float>(std::max(0.0, 1.0 - shot.age / kLeadSec));
                Hold(shot.serial, shot.cast.spectral ? Fx::kKnifeShadow : Fx::kVortexBlade, shown, 0.8f,
                    std::atan2(-shot.direction.x, shot.direction.y));
                scene.flights.push_back(std::move(shot));
            }
        }

        std::string PayPeriod(Player* player, const Cast& cast, bool pay)
        {
            const auto& skill = cast.Skill();
            auto* av = player->AsActorValueOwner();
            if (!av || !skill.CostPerSecond()) return POE_MOD_TITLE ": 칼날 소용돌이의 집중 비용을 확인할 수 없습니다.";
            const auto& stats = *cast.snapshot;
            const auto cost = Core::ComputeCycloneCycleCost(skill, stats, CombatHooks::GetBaseSkyrimMaxMagicka(player),
                av->GetPermanentActorValue(RE::ActorValue::kHealth), Speed(player));
            if (!cost.CanPayHealth(av->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(stats, player)))
                return POE_MOD_TITLE ": 생명력이 부족합니다.";
            if (!cost.CanPayMagicka(CombatHooks::SpendableMagicka(*av))) return POE_MOD_TITLE ": 매지카가 부족합니다.";
            if (pay) {
                if (cost.health > 0) {
                    const auto owed = PassiveRuntime::SpendOverflow(stats, player, cost.health);
                    if (owed > 0) av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, -static_cast<float>(owed));
                }
                if (cost.magicka > 0)
                    CombatHooks::SpendMagicka(*av, cost.magicka);
            }
            return {};
        }

        void Pull(Scene& scene, Player* player, Cloud& cloud)
        {
            auto& cast = cloud.cast;
            const auto at = player->GetPosition();
            const auto radius = cast.Radius(cast.data.range);
            auto& impales = Core::ActiveEnemyImpales();
            if (impales.Active()) {
                for (const auto& actor : SkillExecution::CollectHostileTargets(player, at, radius)) {
                    if (!impales.Contains(actor->GetFormID(), scene.generation) ||
                        !Enemy(scene, player, actor.get()) || !Clear(player, G::ActorAimCenter(player), G::ActorAimCenter(actor.get()))) continue;
                    (void)Hit(scene, player, cast, actor.get(), Part::Extract);
                }
            }
            for (auto& corpse : scene.corpses) {
                const auto actor = corpse.target.get();
                if (!actor || !actor->IsDead() || corpse.stacks.empty() || !actor->Is3DLoaded()) continue;
                corpse.point = actor->GetPosition();
                if (corpse.point.GetDistance(at) > radius || !Clear(player, G::ActorAimCenter(player), G::ActorAimCenter(actor.get()))) continue;
                const auto strongest = corpse.stacks.back();
                corpse.stacks.pop_back();
                (void)cloud.orbit.Create(cast.data, strongest.spectral, corpse.poisoned);
                Erupt(scene, player, { corpse.point, strongest.damage, strongest.spectral, corpse.poisoned });
            }
        }

        void Vortex(Scene& scene, Player* player, double dt)
        {
            if (!scene.cloud) return;
            auto& cloud = *scene.cloud;
            auto& cast = cloud.cast;
            if (!Valid(scene, player, cast)) {
                scene.cloud.reset();
                return;
            }
            if (cloud.channel && !CanAct(player, false)) cloud.channel = false;
            // A cry empowers the uses it was spent on. Leftover blades keep none.
            if (!cloud.channel) cast.bonus = {};
            // Stopping the channel returns the equipped blade. Extracted blades last until their durability is used up.
            cloud.next -= dt;
            if (cloud.channel && cloud.next <= 0) {
                if (!cloud.prepaid) {
                    cast.snapshot = scene.current;
                    cast.period = Core::CycloneStateMachine::ComputeCyclePeriod(Speed(player), cast.Skill().attackSpeedMult);
                    if (const auto why = PayPeriod(player, cast, true); !why.empty()) {
                        RE::SendHUDMessage::ShowHUDMessage(why.c_str());
                        cloud.channel = false;
                        cast.bonus = {};
                    } else cast.bonus = WarcryRuntime::TakeAttack(false, scene.generation);
                }
                if (cloud.channel) {
                    cloud.prepaid = false;
                    cloud.next = std::max(0.0, cloud.next + cast.period);
                    Pull(scene, player, cloud);
                }
            }
            if (!cloud.channel && !cloud.orbit.Count()) {
                scene.cloud.reset();
                return;
            }
            const auto here = player->GetPosition();
            const auto radius = cast.Radius(cast.data.secondaryRadius);
            const auto size = cast.Radius(cast.data.radius);
            const auto end = cloud.angle + std::min(dt, 1.0) * cast.data.bladeDegreesPerSec;
            // 뽑아낸 칼날을 하나씩 제자리에 그린다. 내구도가 다한 칼날은 사라져 남은 수가 보인다.
            for (unsigned i = 0; i < cast.data.maxBlades; ++i) {
                if (!(cloud.orbit.blades[i].durability > 0)) continue;
                const auto angle = static_cast<float>((cloud.angle + 360.0 * i / cast.data.maxBlades) * kRad);
                Hold(0x410000000ULL + i, Fx::kVortexBlade, here + Point{ std::sin(angle) * radius, std::cos(angle) * radius, 62 },
                    1.0f, -angle - std::numbers::pi_v<float> / 2);
            }
            if (cloud.channel) {
                Hold(0x400000001ULL, Fx::kCycloneSteel.lowTurning, here, radius / Fx::kModelRadius);
                SoundEffects::Hold(Core::SoundCue::CycloneLoop, here);
            }
            for (const auto& actor : SkillExecution::CollectHostileTargets(player, here, radius + size)) {
                auto* target = actor.get();
                if (!Enemy(scene, player, target) || !Clear(player, G::ActorAimCenter(player), G::ActorAimCenter(target))) continue;
                const auto delta = target->GetPosition() - here;
                const double angle = std::atan2(delta.x, delta.y) / kRad;
                const auto profile = MonsterRuntime::GetProfileCopy(target->GetFormID());
                const double cost = SkillExecution::IsBossOrDragon(target) || (profile && profile->rarity == Core::MonsterRarity::Rare) ?
                    1.0 : cast.data.bladeNormalCost;
                const auto cross = [&](double offset, D::Orbit::Blade* blade) {
                    const auto count = D::Contacts(cloud.angle + offset, end + offset, angle);
                    for (unsigned i = 0; i < count && Alive(target); ++i) {
                        if (Hit(scene, player, cast, target, Part::Blade, Hand::Main, 1, blade) && blade && blade->Use(cost) &&
                            blade->durability <= 0) break;
                    }
                };
                if (cloud.channel) cross(0, nullptr);
                for (unsigned i = 0; i < cast.data.maxBlades && Alive(target); ++i) {
                    auto& blade = cloud.orbit.blades[i];
                    if (blade.durability > 0) cross(360.0 * i / cast.data.maxBlades, &blade);
                }
            }
            cloud.angle = std::fmod(end, 360.0);
        }

        void Publish(Scene& scene)
        {
            View view;
            if (scene.cloud) {
                view.vortexGem = scene.cloud->cast.Skill().gemInstanceId;
                view.channel = scene.cloud->channel ? view.vortexGem : 0;
                view.blades = scene.cloud->orbit.Count();
            }
            view.stealthGem = scene.hiddenBy;
            view.regenerationSeconds = scene.bargain ? std::max(0.0, scene.critUntil - scene.now) : 0.0;
            for (const auto& entry : scene.detection) view.detection = std::max(view.detection, entry.second.progress);
            {
                std::scoped_lock lock(scene.darknessMutex);
                view.drainIn = scene.darkness.DrainIn();
            }
            std::scoped_lock lock(scene.viewMutex);
            scene.view = view;
        }

        // The attack time already spent stays spent. Otherwise alternating with a weapon
        // swing or another skill would remove the attack speed limit.
        void Interrupt(Scene& scene)
        {
            scene.action.reset();
            if (scene.cloud) scene.cloud->channel = false;
            scene.interrupt.store(false);
        }

        std::string Start(Scene& scene, Player* player, Cast cast, Point origin, Point direction)
        {
            const auto& skill = cast.Skill();
            const auto kind = cast.data.kind;
            if (scene.interrupt.load()) Interrupt(scene);
            if (kind == Kind::Vortex && scene.cloud && scene.cloud->channel &&
                scene.cloud->cast.Skill().gemInstanceId == skill.gemInstanceId) {
                scene.cloud->channel = false;
                return {};
            }
            if (kind == Kind::Shroud && scene.pendingShroud) return POE_MOD_TITLE ": 이미 연막을 펼치는 중입니다.";
            if (kind != Kind::Shroud && (scene.busy > 0 || scene.action))
                return POE_MOD_TITLE ": 진행 중인 단검 공격이 끝나면 다시 사용하세요.";
            if (kind == Kind::Eclipse) {
                {
                    std::scoped_lock lock(scene.darknessMutex);
                    if (std::ranges::find(scene.covenants, skill.gemInstanceId, &Link::instance) == scene.covenants.end() ||
                        !scene.darkness.Start(cast.data.eclipse)) return POE_MOD_TITLE ": 일식을 시작하려면 어둠이 필요합니다.";
                }
                if (!PassiveRuntime::SpendGlory(*cast.snapshot, skill.gemInstanceId, scene.generation, true, cast.data.eclipse.retainPct)) {
                    std::scoped_lock lock(scene.darknessMutex);
                    scene.darkness.End();
                    return POE_MOD_TITLE ": 일식의 영광이 부족합니다.";
                }
                scene.eclipse.store(skill.gemInstanceId);
                if (!Current(scene, player)) {
                    ReleaseGlory(scene);
                    return POE_MOD_TITLE ": 일식 시전 중 장소가 바뀌었습니다.";
                }
                scene.hidden.store(false);
                Interrupt(scene);
                SkillMotion::Play(Core::SkillMotion::Raise, 1.0);
                Fx::PlayOnPlayer(Fx::kEclipseOn, 0.0f, player->GetScale(), Core::kEclipseOnSec);
                SoundEffects::Play(Core::SoundCue::Eclipse, player->GetPosition());
                return {};
            }
            const auto from = player->GetPosition();
            if (!CanAct(player, kind == Kind::Shroud) || !std::isfinite(direction.Length()) ||
                direction.Length() < 0.001f || !std::isfinite(origin.Length()) || skill.dealNoDamage ||
                !(skill.baseHitDamage.TotalAverage() > 0)) return POE_MOD_TITLE ": 지금은 단검 공격을 할 수 없습니다.";
            if (kind == Kind::Vortex) {
                cast.period = Core::CycloneStateMachine::ComputeCyclePeriod(Speed(player), skill.attackSpeedMult);
                if (auto why = PayPeriod(player, cast, true); !why.empty()) return why;
                if (!scene.cloud || scene.cloud->cast.Skill().gemInstanceId != skill.gemInstanceId ||
                    scene.cloud->cast.hands != cast.hands) scene.cloud.emplace();
                cast.ambush = SpendDarkness(scene);
                cast.bonus = WarcryRuntime::TakeAttack(false, scene.generation);
                scene.cloud->cast = std::move(cast);
                scene.cloud->prepaid = scene.cloud->channel = true;
                scene.cloud->next = 0;
                SkillMotion::Play(Core::SkillMotion::Gird, 0.7, 0.20);  // 두 팔을 가슴 앞에 모았다가 펼친다
                return {};
            }
            const bool ambush = scene.eclipse.load() || scene.hidden.load();
            const bool whirl = kind == Kind::Whirl;
            const bool knives = kind == Kind::Knives;
            const bool shroud = kind == Kind::Shroud;
            const bool melee = kind == Kind::Night || kind == Kind::Assault;
            const auto aim = G::NormalizeVec(direction);
            const auto flat = G::NormalizeVec({ direction.x, direction.y, 0 });
            cast.spectral = knives && ambush;
            Sequence action;
            action.from = from;
            action.aim = whirl ? flat : aim;
            std::optional<Point> end;
            if (shroud || whirl) {
                if (std::hypot(direction.x, direction.y) < 0.01f) return POE_MOD_TITLE ": 이동할 방향을 바라보세요.";
                // Surrounded or cornered, both still work where the player stands.
                end = Travel(player, flat, static_cast<float>(cast.data.range) * kScale);
            } else if (knives) {
                action.focus = Focus(origin, aim);
                if (!ambush && std::hypot(direction.x, direction.y) > 0.01f) end = Travel(player, flat * -1.0f, 1.8f * kMetre);
            } else if (melee) {
                // A failed aim check must not spend the support's cooldown.
                const bool ready = RallyRuntime::AncestralActive(scene.generation) ||
                    (skill.supportDamage.ancestralStrikeIntervalSec > 0 && SpiritRuntime::GetView(skill.gemInstanceId).strikeWait <= 0);
                const auto reach = ambush ? static_cast<float>(cast.data.range) * kScale :
                    cast.Radius(kind == Kind::Night ? 14 + cast.data.radius : 16, ready);
                const auto target = Acquire(scene, player, origin, aim, reach);
                if (!target) return POE_MOD_TITLE ": 단검 사거리 안의 적을 조준하세요.";
                action.target = target->GetHandle();
                auto delta = target->GetPosition() - from;
                delta.z = 0;
                if (ambush && delta.Length() > 165) {
                    const auto travel = G::ApproachDistance(from, target.get(), delta.Length());
                    if (travel >= kMinimumDash) end = Route(player, from, G::NormalizeVec(delta), travel);
                    if (!end && travel >= kMinimumDash) return POE_MOD_TITLE ": 매복할 곳까지 안전한 경로가 없습니다.";
                }
            }
            if (!Valid(scene, player, cast)) return POE_MOD_TITLE ": 단검 또는 젬이 바뀌었습니다.";
            if (shroud && CycloneRuntime::IsActive()) CycloneRuntime::StopNowOnMainThread(player);
            Interrupt(scene);
            if (!cast.spectral && !shroud) {
                cast.ambush = SpendDarkness(scene);
            }
            if (shroud) {
                // A kill queued before this cast cannot reset the next cooldown.
                {
                    std::scoped_lock lock(scene.viewMutex);
                    scene.refresh[cast.index] = 0;
                }
                scene.hiddenBy = skill.gemInstanceId;
                scene.detection.clear();
                scene.lastScan = scene.now;
                scene.hidden.store(true);
            }
            cast.period = D::AttackSeconds(kind, Speed(player), skill.attackSpeedMult);
            if (kind == Kind::Night && cast.ambush.hidden)
                cast.period = std::clamp(cast.period * (cast.hands.Pair() ? 1.30 : 1.0) / cast.data.ambushSpeedMult, 0.08, 5.0);
            cast.bonus = WarcryRuntime::TakeAttack(melee || shroud, scene.generation);
            if (melee) {
                cast.avatarFire = RallyRuntime::AncestralActive(scene.generation);
                cast.ancestral = SpiritRuntime::TakeAncestral(skill, scene.generation);
            }
            if (whirl || knives) {
                const auto count = skill.projectileCount + (100 * Roll() < skill.additionalProjectileChancePct ? 1u : 0u);
                action.count = cast.data.Count(cast.hands.Pair(), cast.ambush.expended, count);
            } else action.count = melee ? D::StrikeStep::Count(kind, cast.ambush.hidden) : 1;
            if (end) {
                if (whirl) {
                    action.end = *end;
                    action.segments = D::DashSegments(std::hypot(end->x - from.x, end->y - from.y), action.count, kMinimumDash);
                } else {
                    const auto way = G::NormalizeVec({ end->x - from.x, end->y - from.y, 0 });
                    Fx::Play(Fx::kDaggerDash, G::ActorAimCenter(player), player->GetScale(), Core::kDaggerDashSec, way);
                    constexpr double kSlide = 0.18, kHop = 0.30;
                    if (melee) {
                        // The combo measures its reach from where the player already stands.
                        player->SetPosition(*end, true);
                        SkillMotion::Trail(from, 0.12);
                        BodyLook::Wear(player, BodyLook::Look::ShadeDash, 0.08f);
                    } else if (shroud) SkillMotion::Glide(*end, kSlide, 0.0f, Core::Pace::Burst);
                    else SkillMotion::Glide(*end, kHop, 24.0f, Core::Pace::Surge);
                }
            }
            // The spin closes as the dash ends, and only the settling is left to blend.
            if (whirl) SkillMotion::Turn(Core::SkillMotion::Twirl, cast.period / Core::MotionClock::kShown, 0, 16.0f);
            else if (shroud) SkillMotion::Play(Core::SkillMotion::Throw, 0.7);
            else if (knives) SkillMotion::Play(Core::SkillMotion::Hop, ThrowSec(cast), Core::kHopRising);
            if (!melee) SkillMotion::Face(aim);
            // Shroud is a cancel. It never locks out the attack that should break stealth.
            scene.busy = shroud ? 0.0 : cast.period * (kind == Kind::Assault ? action.count : 1);
            action.cast = std::move(cast);
            if (shroud) {
                // The shade exists at dash time and survives a weapon change. Delay the
                // hit until the proxy has settled its costs and started the cooldown.
                // A follow-up attack in the same frame must not discard this hit.
                NewShade(scene, player, action.cast, action.from);
                SkillBuffRuntime::OnShroud(*action.cast.snapshot, scene.generation);
                scene.pendingShroud = std::move(action);
            } else scene.action = std::move(action);
            return {};
        }
    }

    void Initialize(const Core::DataPack* pack, Core::StatEngine* engine, const Core::Config* config, Core::SkillSystem* skills)
    {
        Reset();
        g_pack = pack;
        g_engine = engine;
        g_config = config;
        g_skills = skills;
        g_thread.store(REX::W32::GetCurrentThreadId());
    }

    void Reset()
    {
        if (auto scene = g_scene.exchange(nullptr)) ReleaseGlory(*scene);
    }

    void Tick(double dt)
    {
        g_thread.store(REX::W32::GetCurrentThreadId());
        if (!(dt > 0) || !std::isfinite(dt)) return;
        auto* player = Player::GetSingleton();
        // A living executioner still owns Darkness, Eclipse and previously launched skills.
        // CanAct stops new movement and channels. Enemy still excludes actors in a kill move.
        if (!Active(CombatHooks::CombatGeneration()) || !Present(player)) {
            Reset();
            return;
        }
        const auto stats = g_engine->GetSnapshot();
        if (!stats || stats->gemGeneration != 1) {
            Reset();
            return;
        }
        const auto scene = Prepare(player, stats);
        if (!scene || scene->updating) return;
        Scope<bool> updating(scene->updating, true);
        if (scene->interrupt.load()) Interrupt(*scene);
        scene->busy = std::max(0.0, scene->busy - dt);
        const auto frozen = AdvanceDarkness(*scene, dt);
        if (scene->pendingShroud) {
            const auto pending = std::move(*scene->pendingShroud);
            scene->pendingShroud.reset();
            if (Equipped(pending.cast)) Shroud(*scene, player, pending);
        }
        if (!Current(*scene, player)) return;
        Perception(*scene, player, dt, frozen);
        if (!Current(*scene, player)) return;
        Events(*scene, player);
        if (!Current(*scene, player)) return;
        Perform(*scene, player, dt);
        if (!Current(*scene, player)) return;
        AdvanceFlights(*scene, player, dt);
        if (Current(*scene, player)) {
            Vortex(*scene, player, dt);
            Publish(*scene);
        }
    }

    std::string WhyNotReady(std::uint8_t slot, const Stats& stats)
    {
        if (!Active(CombatHooks::CombatGeneration()) || stats.gemGeneration != 1 || slot >= stats.slotStats.size())
            return POE_MOD_TITLE ": 지금은 단검 스킬을 쓸 수 없습니다.";
        const auto& skill = stats.slotStats[slot];
        const auto kind = D::Identify(skill.gemId);
        auto* player = Player::GetSingleton();
        if (!Alive(player) || !Usable(skill) || kind == Kind::None || kind == Kind::Bargain)
            return POE_MOD_TITLE ": 단검 스킬의 젬과 사용 조건을 확인하세요.";
        const auto hands = Held(player);
        if (!D::Allows(kind, hands.main))
            return kind == Kind::Eclipse ? POE_MOD_TITLE ": 무술 무기 또는 맨손이 필요합니다." : POE_MOD_TITLE ": 오른손에 단검을 장착하세요.";
        if (!D::Allows(kind, hands.main, hands.off)) return POE_MOD_TITLE ": 왼손 무기도 단검으로 바꾸거나 해제하세요.";
        if (kind != Kind::Eclipse && !stats.AttackHandsReady(false, hands.Pair()))
            return POE_MOD_TITLE ": 장착한 단검의 요구치를 확인하세요.";
        if (kind == Kind::Eclipse) {
            const auto scene = g_scene.load();
            if (!scene || !scene->darknessCount.load()) return POE_MOD_TITLE ": 어둠이 필요합니다.";
            if (scene->eclipse.load()) return POE_MOD_TITLE ": 이미 일식이 진행 중입니다.";
            const auto glory = PassiveRuntime::GloryForSkill(skill.gemInstanceId);
            if (!(skill.gloryCost > 0 && glory >= skill.gloryCost))
                return std::format(POE_MOD_TITLE ": 일식의 영광이 부족합니다 ({:.0f}/{:.0f}).", std::floor(glory), skill.gloryCost);
        }
        return {};
    }

    std::string Use(std::uint8_t slot, const Stats& stats, const Point& origin, const Point& direction)
    {
        if (g_thread.load() != REX::W32::GetCurrentThreadId()) return POE_MOD_TITLE ": 다음 프레임에 다시 사용하세요.";
        if (auto why = WhyNotReady(slot, stats); !why.empty()) return why;
        auto* player = Player::GetSingleton();
        Cast cast;
        cast.snapshot = g_engine->GetSnapshot();
        cast.index = slot;
        cast.hands = Held(player);
        const auto data = Data(stats, slot);
        if (!data || cast.snapshot.get() != &stats) return POE_MOD_TITLE ": 단검 스킬 설정이 바뀌었습니다.";
        cast.data = *data;
        const auto scene = Prepare(player, cast.snapshot);
        if (!scene || scene->updating || !Valid(*scene, player, cast)) return POE_MOD_TITLE ": 단검 스킬을 준비 중입니다.";
        Scope<bool> updating(scene->updating, true);
        auto why = Start(*scene, player, std::move(cast), origin, direction);
        if (why.empty()) Publish(*scene);
        return why;
    }

    View GetView() noexcept
    {
        const auto scene = g_scene.load();
        if (!scene || scene->generation != CombatHooks::CombatGeneration()) return {};
        std::scoped_lock lock(scene->viewMutex);
        auto view = scene->view;
        if (scene->interrupt.load()) view.channel = 0;
        view.hidden = scene->hidden.load();
        if (!view.hidden) {
            view.stealthGem = 0;
            view.detection = 0;
        }
        view.eclipseGem = scene->eclipse.load();
        view.eclipsed = view.eclipseGem != 0;
        if (!view.eclipsed) view.drainIn = 0;
        view.darkness = scene->darknessCount.load();
        for (const auto& shade : scene->shades) {
            if (!shade.Alive()) continue;
            ++view.shades;
            view.shadeSeconds = std::max(view.shadeSeconds, shade.remaining);
        }
        return view;
    }

    bool Hidden() noexcept
    {
        const auto scene = g_scene.load();
        return scene && scene->generation == CombatHooks::CombatGeneration() && scene->hidden.load();
    }

    void OnWeaponUse(Epoch generation, bool projectile) noexcept
    {
        const auto scene = g_scene.load();
        if (!scene || scene->generation != generation || generation != CombatHooks::CombatGeneration()) return;
        scene->interrupt.store(true);
        std::scoped_lock lock(scene->darknessMutex);
        const auto ambush = scene->darkness.Spend(scene->hidden.exchange(false), scene->countExtraPct);
        scene->darknessCount.store(scene->darkness.Current());
        scene->contacts.Begin(ambush, projectile);
    }

    double WeaponAmbushFactor(Epoch generation, bool projectile) noexcept
    {
        const auto scene = g_scene.load();
        if (!scene || scene->generation != generation || generation != CombatHooks::CombatGeneration()) return 1.0;
        std::scoped_lock lock(scene->darknessMutex);
        if (const auto queued = scene->contacts.Take(projectile)) return *queued;
        // Some attack paths (e.g. Cyclone) have no corresponding SKSE weapon event.
        const auto ambush = scene->darkness.Spend(scene->hidden.exchange(false), scene->countExtraPct);
        scene->darknessCount.store(scene->darkness.Current());
        return ambush.Damage();
    }

    void OnHit(const PassiveRuntime::HitReport& hit)
    {
        const auto scene = g_scene.load();
        if (!scene || scene->generation != hit.generation) return;
        if (hit.critical) scene->criticalBargain.store(scene->activeBargain.load());
        if (g_quiet != &hit) scene->hidden.store(false);
    }

    void OnIncoming(Epoch generation)
    {
        const auto scene = g_scene.load();
        if (scene && generation == scene->generation) scene->hidden.store(false);
    }

    void OnIndirectHit(Epoch generation)
    {
        OnIncoming(generation);
    }

    void OnOtherSkill(Epoch generation)
    {
        const auto scene = g_scene.load();
        if (scene && generation == scene->generation) {
            scene->hidden.store(false);
            scene->interrupt.store(true);
        }
    }

    void OnDeath(Actor* target, bool playerKill, Epoch generation)
    {
        const auto scene = g_scene.load();
        if (!scene || scene->generation != generation || !target || Place(target) != scene->place) return;
        const auto id = target->GetFormID();
        const auto point = target->GetPosition();
        if (Core::ActiveEnemyImpales().Contains(id, generation)) RecoverImpales(*scene, target);
        const bool earned = playerKill && SkillExecution::WasHostileOnFirstHit(id);
        std::scoped_lock lock(scene->viewMutex);
        if (earned) scene->refresh = scene->shrouds;
        scene->attackers.erase(id);
        scene->exposure.erase(id);
        scene->wounds.erase(id);
        if (scene->losses.size() < kMaxAreaEvents) scene->losses.push_back({ id, point });
    }

    void ApplyBlind(ID id, Core::EnemyDebuffs& debuffs) noexcept
    {
        const auto scene = g_scene.load();
        if (!scene || scene->generation != CombatHooks::CombatGeneration()) return;
        std::scoped_lock lock(scene->viewMutex);
        const auto it = scene->exposure.find(id);
        if (it == scene->exposure.end()) return;
        const auto& status = it->second;
        const auto until = status.unique && status.alert > scene->viewNow ? status.blind : std::max(status.blind, status.engulfed);
        if (until > scene->viewNow && debuffs.blind.Factor() > 0.80) debuffs.blind = { until - scene->viewNow, 0.20 };
    }

    double PoisonFactor(ID id, Epoch generation) noexcept
    {
        const auto scene = g_scene.load();
        if (!scene || scene->generation != generation) return 1;
        std::scoped_lock lock(scene->viewMutex);
        const auto it = scene->wounds.find(id);
        return it != scene->wounds.end() ? it->second.Factor(scene->viewNow) : 1;
    }

    bool RedirectToShade(Actor* attacker, double incoming, Epoch generation)
    {
        const auto scene = g_scene.load();
        if (!scene || scene->generation != generation || !attacker) return false;
        const auto id = attacker->GetFormID();
        std::scoped_lock lock(scene->viewMutex);
        const auto it = scene->attackers.find(id);
        if (it == scene->attackers.end()) return false;
        return it->second.Redirect(scene->shades, incoming, scene->hidden.load());
    }

    bool SkipsExtraction(const Packet* packet) noexcept
    {
        return packet && g_noExtraction == packet;
    }

    void OnExtraction(Actor* target, double stored, bool spectral, Epoch generation)
    {
        const auto scene = g_scene.load();
        if (!target || !scene || scene->generation != generation || !(stored > 0) || !std::isfinite(stored)) return;
        const auto id = target->GetFormID();
        const bool poisoned = IsPoisoned(id);
        if (g_extraction && g_extraction->target == id && !g_extraction->success)
            *g_extraction = { id, true, spectral, poisoned };
        if (!spectral && !poisoned) return;
        const auto at = target->GetPosition();
        std::scoped_lock lock(scene->viewMutex);
        if (scene->bursts.size() < kMaxAreaEvents) scene->bursts.push_back({ at, stored, spectral, poisoned });
    }
}
