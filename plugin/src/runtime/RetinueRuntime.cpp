#include "PCH.h"
#include "runtime/RetinueRuntime.h"
#include "runtime/DaggerSkillRuntime.h"

#include "core/AllyPassives.h"
#include "core/BuffShow.h"
#include "core/Config.h"
#include "core/DamageConversion.h"
#include "core/GemForms.h"
#include "core/Gen1SpellDelivery.h"
#include "core/MapSystem.h"
#include "core/PassiveConditions.h"
#include "core/PowerSkills.h"
#include "core/RetinueSkills.h"
#include "core/RulesPack.h"
#include "core/SkillSystem.h"
#include "core/StatEngine.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/CompanionActors.h"
#include "runtime/CrushRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FieldScene.h"
#include "runtime/MetaRuntime.h"
#include "runtime/ModState.h"
#include "runtime/ModelEffects.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/NativeAttackRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/RallyRuntime.h"
#include "runtime/SkillBuffRuntime.h"
#include "runtime/SkillCues.h"
#include "runtime/SoundEffects.h"
#include "runtime/SwordActionRuntime.h"
#include "runtime/WarcryRuntime.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>
#include <mutex>
#include <random>
#include <unordered_map>
#include <vector>

namespace SkyrimPoE::Runtime::RetinueRuntime
{
    namespace
    {
        namespace R = Core::Retinue;
        using Kind = R::Kind;
        using ID = std::uint64_t;
        using Point = RE::NiPoint3;
        using Player = RE::PlayerCharacter;
        using Actor = RE::Actor;
        using Stats = Core::StatSnapshot;
        using Cue = Core::SoundCue;
        using Owner = ModelEffects::Owner;

        constexpr float kScale = static_cast<float>(Core::kPoe2ToSkyrimDistanceScale);
        constexpr float kSearch = 100 * kScale;
        constexpr float kDash = 40 * kScale;  // Skyrim short, ground-checked lunge, not a persistent race change.
        const Point kChest{ 0, 0, 55 };
        // The arm or the jaws start this long before the blow. The wind-up never slows the attack rate.
        constexpr double kCastWindup = 0.25;
        constexpr double kBiteWindup = 0.55;
        constexpr double kWolfLeapSec = 0.32;
        constexpr double kSacrificedBonesSec = 1.4;
        const Core::DataPack* g_pack{};
        const Core::Config* g_config{};
        Core::StatEngine* g_engine{};
        Core::SkillSystem* g_skills{};
        thread_local bool g_dealing{};

        struct Source
        {
            ID gem{};
            std::uint8_t slot{};
            R::Skill skill{};
            std::optional<Core::GemInstance> mark;
            R::SlamSupports supports;
        };

        struct PaidPounce
        {
            std::shared_ptr<const Stats> stats;
            Source source;
            R::Hands hands;
            R::Slam slam;
            Core::WarcryEmpowerment bonus;
        };
        using Leap = std::shared_ptr<const PaidPounce>;

        struct Body
        {
            ID id{}, gem{};
            Kind kind{};
            Point at{}, facing{};
            std::shared_ptr<R::Health> hp;
            double next{}, leapReady{}, expires{}, commandDue{};
            Point commandAt{};
            std::shared_ptr<const Stats> commandStats;
            R::Skill commandSkill;
            std::uint8_t commandSlot{};
            double strike{};      // when the blow already under way lands
            double land{};        // when the wolf comes down from its leap
            double bonesUntil{};  // remains that no skill can use any more
            bool fallen{}, corpse{};
            bool confirmedHit{};
            unsigned postIndex{};
            double checkPost{};
        };

        struct Mark : R::PredatorMark
        {
            RE::ActorHandle handle;
            R::Skill skill;
        };

        // Health, the mark and the last published collision positions are shared
        // with damage callbacks. No engine calls or damage dispatch under this lock.
        struct Guard
        {
            std::shared_ptr<R::Health> hp;
            Kind kind;
            Point at;
        };

        struct Inbox
        {
            std::mutex lock;
            std::vector<Guard> guards;
            Mark mark{};
            ID generation{};
            double incomingScale{};
            unsigned nearby{};
            Point player{};
            struct Spawn { ID gem{}; unsigned count{}; Point at{}; };
            std::optional<Spawn> spawn;
        };

        struct Session
        {
            FieldScene scene;
            ID serial{};
            bool dispatching{};
            std::optional<ID> snapshotVersion;
            double now{}, sinceThink{};
            std::unordered_map<ID, Source> sources;
            std::unordered_map<ID, double> nextSwarm;
            std::vector<Body> bodies;
            R::Revivals revivals;
            struct Strike { Leap paid; double when{}; RE::ActorHandle target; R::MarkTrigger trigger; };
            std::vector<Strike> marks;
            struct Jump
            {
                Leap paid;
                Point from{}, to{}, facing{};
                double start{}, land{};
            };
            std::optional<Jump> jump;
            double nextJump{};
            struct Echo
            {
                Leap paid;
                Point center{};
                double when{}, radius{};
            };
            std::vector<Echo> echoes;
            struct Ground { ID gem{}, id{}; Point at{}; float radius{}; double until{}, pulse{}; };
            std::vector<Ground> grounds;
            std::vector<RE::ActorHandle> usedCorpses;
            Inbox inbox;
        };

        // Damage dispatch can synchronously run game callbacks. Do not let a
        // nested power invalidate a live iterator into bodies, sources or marks.
        struct Dispatch
        {
            Session& session;
            explicit Dispatch(Session& s) : session(s) { session.dispatching = true; }
            ~Dispatch() { session.dispatching = false; }
        };

        // Tick and powers run on the game thread. Reset swaps out the session,
        // so events already in flight can never write into the next world.
        std::atomic<std::shared_ptr<Session>> g_session;
        std::atomic<std::uint32_t> g_thread{};

        bool Current(const Session& s)
        {
            return g_session.load().get() == &s && CombatHooks::CombatGeneration() == s.scene.generation &&
                ModState::AllowsGameplay() && FieldScene::Current() == s.scene;
        }

        double Roll()
        {
            static thread_local std::mt19937 rng{ std::random_device{}() };
            return std::uniform_real_distribution<double>(0, 1)(rng);
        }

        bool Visible(Point from, Point to)
        {
            auto* player = Player::GetSingleton();
            if (!player || !player->GetParentCell() || !player->GetParentCell()->GetbhkWorld()) return false;
            const auto delta = to - from;
            const float length = delta.Length();
            return std::isfinite(length) && (length <= 1 ||
                ProjectileRuntime::WallDistance(player, from, delta / length, length) >= length);
        }

        double Presence(const Stats& stats)
        {
            return Core::PassiveRadius(Core::kPresenceRadiusBase, stats.passiveAilments.presenceAreaIncPct, kScale);
        }

        bool Alive(Session& s, const Body& b)
        {
            std::scoped_lock lock(s.inbox.lock);
            return b.hp->Alive();
        }

        Source* Find(Session& s, ID gem)
        {
            const auto it = s.sources.find(gem);
            return it == s.sources.end() ? nullptr : &it->second;
        }

        Body* Mage(Session& s, ID gem)
        {
            for (auto& b : s.bodies)
                if (b.kind == Kind::Mage && (!gem || b.gem == gem) && Alive(s, b) && !b.commandDue) return &b;
            return nullptr;
        }

        Body* FallenMage(Session& s, Point from)
        {
            Body* nearest{};
            float distance = kSearch;
            for (auto& b : s.bodies) {
                if (b.kind != Kind::Mage || !b.corpse || !b.fallen) continue;
                const auto gap = from.GetDistance(b.at);
                if (gap <= distance && Visible(from + kChest, b.at + kChest)) {
                    nearest = &b;
                    distance = gap;
                }
            }
            return nearest;
        }

        void Spawn(Session& s, const Source& source, Point at)
        {
            const auto& skill = source.skill;
            Body body;
            body.id = ++s.serial;
            body.kind = skill.kind;
            body.gem = source.gem;
            body.at = at;
            body.hp = std::make_shared<R::Health>(R::Health{ skill.life, skill.shield });
            body.next = s.now + skill.attack.seconds;
            if (body.kind == Kind::Spike) body.expires = s.now + skill.duration;
            if (body.kind == Kind::Mage && s.revivals.Waiting(body.gem)) {
                // Toggling the reservation cannot bypass sacrifice or produce a second corpse.
                body.fallen = true;
                body.hp->life = body.hp->shield = 0;
            }
            s.bodies.push_back(std::move(body));
        }

        bool Ready(const Stats& stats)
        {
            return g_pack && g_engine && g_config && g_pack->Generation() == 1 && stats.gemGeneration == 1 &&
                stats.passiveAilments.choiceRules && ModState::AllowsGameplay() && SaveLoad::WorldGemGeneration() == 1;
        }

        bool Equipped(const Core::ComputedSkillStats& skill)
        {
            return skill.gemInstanceId && (!g_config->enforceGemRequirements || skill.requirementMet) &&
                Core::GemForms::AllowsExecution(1, skill.gemId);
        }

        std::optional<Source> Read(const Stats& stats, std::uint8_t slot, const Core::SkillSlot& saved)
        {
            const auto& item = saved.gem;
            const auto& active = stats.slotStats[slot];
            if (!saved.occupied || item.instanceId != active.gemInstanceId || active.gemId != item.gemId || !Equipped(active))
                return {};
            if ((active.gemId == R::kMage || active.gemId == R::kSwarm) && !active.auraActive) return {};
            const auto* def = g_pack->FindGem(item.gemId, 1, stats.SkillQuality(item.quality));
            auto skill = def ? R::Skill::Read(*def, active.level) : std::nullopt;
            if (!skill) return {};
            const auto& p = stats.passiveAilments;
            const auto& support = active.supportDamage;
            const auto radius = [&](double r) { return Core::PobCalcRadius(r, active.areaOfEffectMod) * kScale; };
            // Pounce selects its normal or boosted area after the attack is paid.
            if (skill->kind != Kind::Wolf) skill->radius = radius(skill->radius);
            skill->stormRadius = radius(skill->stormRadius);
            skill->leapRadius = radius(skill->leapRadius);
            skill->reach *= kScale;
            skill->speed *= kScale;
            skill->chainDistance *= kScale;
            skill->duration *= support.durationMult * (stats.skillDurationMultiplier +
                (skill->kind == Kind::Spike ? p.allies.offeringDurationIncPct :
                 skill->kind == Kind::Wolf ? p.allies.markDurationIncPct : 0) / 100);
            skill->stormDuration *= support.durationMult * stats.skillDurationMultiplier;
            if (skill->kind == Kind::Spike) {
                const auto factor = std::max(0.0, 1 + p.offeringEffectIncPct / 100);
                skill->damageInc *= factor;
                skill->speedInc *= factor;
            } else if (skill->kind == Kind::Swarm) {
                skill->interval /= std::max(.1, 1 + (p.cooldownRecoveryIncPct + support.cooldownRecoveryIncPct) / 100);
            }
            if (skill->kind == Kind::Wolf || skill->kind == Kind::Swarm)
                skill->limit += static_cast<unsigned>(std::clamp(p.temporaryMinionLimit, 0.0, 255.0));
            Source result{ item.instanceId, slot, *skill, {}, {} };
            if (skill->kind == Kind::Wolf) {
                result.supports = R::SlamSupports::Read(saved, *g_pack, g_config->enforceGemRequirements ? &stats : nullptr);
                for (const auto& child : item.socketedGems) {
                    if (!Core::IsMarkPower(Core::PowerKindOf(child.gemId))) continue;
                    // An unusable socket is still a socket. It must never turn into a free Predator's Mark.
                    result.mark = child;
                    break;
                }
            }
            return result;
        }

        void Sync(Session& s, const Stats& stats)
        {
            if (s.snapshotVersion == stats.version) return;
            s.snapshotVersion = stats.version;
            const auto saved = SaveLoad::GetStateCopy();
            s.sources.clear();
            for (std::size_t i = 0; i < stats.slotStats.size(); ++i) {
                const auto& id = stats.slotStats[i].gemId;
                if (id != R::kSwarm && id != R::kMage && id != R::kOffering && id != R::kPounce) continue;
                if (auto src = Read(stats, static_cast<std::uint8_t>(i), saved.slots[i]))
                    s.sources.emplace(src->gem, std::move(*src));
            }
            std::erase_if(s.nextSwarm, [&](const auto& kv) { return !s.sources.contains(kv.first); });
            std::unordered_map<ID, unsigned> counts;
            std::erase_if(s.bodies, [&](const Body& b) {
                const auto* src = Find(s, b.gem);
                return !src || src->skill.kind != b.kind || ++counts[b.gem] > src->skill.limit;
            });
            for (const auto& [id, src] : s.sources) {
                if (src.skill.kind == Kind::Mage && !counts[id]) Spawn(s, src, Player::GetSingleton()->GetPosition());
            }
        }

        unsigned Rank(Actor* actor)
        {
            if (SkillExecution::IsBossOrDragon(actor) || MapDeviceRuntime::GetMapKillContext(actor->GetFormID(), 0).isBoss)
                return 3;
            const auto profile = MonsterRuntime::GetProfileCopy(actor->GetFormID());
            return profile ? static_cast<unsigned>(profile->rarity) : 0;
        }

        const R::Skill* Offering(Session& s, Point at)
        {
            for (const auto& body : s.bodies) {
                if (body.kind != Kind::Spike || body.expires <= s.now || !Alive(s, body)) continue;
                const auto* source = Find(s, body.gem);
                if (source && body.at.GetDistance(at) <= source->skill.radius) return &source->skill;
            }
            return nullptr;
        }

        void Shock(Actor* target, double more, double poe, unsigned level)
        {
            const auto& rules = Core::ActiveRuleValues().shock;
            if (Roll() * 100 >= Core::ThresholdAilmentChance(poe, Core::MapSystem::AilmentThreshold(level),
                rules.chanceMultiplier, 0, 0, 1 + more / 100)) return;
            Core::AilmentInstance instance{};
            instance.magnitude = rules.effectPercent / 100;
            instance.remaining = instance.originalDuration = rules.enemyDurationSeconds;
            (void)AilmentRuntime::ApplySpreadShock(target, instance);
        }

        bool Hit(Session& s, const Stats& stats, const Body& body, Actor* target, R::CompanionHit mode = R::CompanionHit::Basic)
        {
            const bool command = mode == R::CompanionHit::Storm;
            if (!Current(s) || !s.scene.Eligible(target) || !Alive(s, body)) return false;
            const auto* src = Find(s, body.gem);
            if (!src) return false;
            const auto& skill = command ? body.commandSkill : src->skill;
            const auto& computed = stats.slotStats[command ? body.commandSlot : src->slot];
            const auto* spike = Offering(s, body.at);
            const bool lightning = body.kind == Kind::Mage;
            const auto type = lightning ? Core::DamageType::Lightning : Core::DamageType::Physical;
            const bool nearby = !DaggerSkillRuntime::Hidden() &&
                body.at.GetDistance(Player::GetSingleton()->GetPosition()) <= Presence(stats);
            const auto increase = Core::AllyDamageIncrease(stats.passiveAilments, true, false, nearby, false) +
                (spike ? spike->damageInc : 0) + computed.supportDamage.linkedDamageIncPct;
            // A mage casts spells. Swarms and wolves make attacks at their own location.
            const auto banner = lightning ? 1.0 : Core::BannerDamageFactor(
                SkillBuffRuntime::AllyBannerBuff(Player::GetSingleton(), stats, &body.at), stats.passiveAilments);
            const auto poe = skill.RollHit(mode, Roll(), Roll(), computed.supportAreaDamageMult) *
                std::max(0.0, 1 + increase / 100) * computed.supportDamage.Factor(type) * banner;
            const double amount = Core::ConvertOffenseHit(poe, stats.exileLevel, *g_pack, *g_config);
            if (!(amount > 0 && std::isfinite(amount)) || computed.dealNoDamage || (lightning && computed.dealNoElemental)) return false;
            const auto id = target->GetFormID();
            const auto map = MapDeviceRuntime::GetMapKillContext(id, 0);
            const auto level = map.rewardMonsterLevel ? map.rewardMonsterLevel : stats.exileLevel;
            double dealt{};
            // The same non-player direct damage route used by detached totem
            // shots suppresses player hit/kill, blood loss and leech callbacks.
            Core::DamagePacket packet;
            packet.byType[static_cast<std::size_t>(type)] = { poe, poe };
            const CompanionDamage scope;
            if (!SkillExecution::DealDirectSkillDamage(target, amount, type, false, false, false,
                    lightning ? 0.0 : 1.0, &packet, nullptr, nullptr, true, &dealt, SkillExecution::Origin::Totem) ||
                !Current(s)) return false;
            if (!s.scene.Eligible(target)) return dealt > 0;
            if (lightning) {
                Shock(target, command ? 0.0 : skill.shockMore, dealt * poe / amount, level);
            } else if (body.kind == Kind::Swarm) {
                if (!computed.dealNoChaos) (void)AilmentRuntime::ApplySwarmPoison(target, poe, s.scene.generation);
                static const Core::PassiveStatTotals neutral{};
                if (Core::ActiveEnemyArmourBreaks().Accumulate(id, s.scene.generation,
                        Core::EnemyArmourBreakThreshold(level), skill.armourBreak, neutral)) SkillCues::Shatter(*target);
            }
            return dealt > 0;
        }

        using Actors = std::vector<RE::NiPointer<Actor>>;

        Actor* Nearest(Session& s, const Actors& pool, Point from, double range,
            const std::vector<RE::FormID>& skip = {})
        {
            Actor* best{};
            for (const auto& a : pool) {
                const auto d = a->GetPosition().GetDistance(from);
                if (d > range || std::ranges::find(skip, a->GetFormID()) != skip.end() ||
                    !s.scene.Eligible(a.get()) || !Visible(from + kChest, ProjectileGeometry::ActorAimCenter(a.get()))) continue;
                best = a.get();
                range = d;
            }
            return best;
        }

        void Chain(Session& s, const Stats& stats, Body& body, Actor* target, const Actors& pool)
        {
            const auto& src = s.sources.at(body.gem);
            const auto& skill = src.skill;
            const auto count = std::max<unsigned>(skill.chains, stats.slotStats[src.slot].chainCount);
            std::vector<RE::FormID> hit;
            Point at = CompanionActors::Hand(body.id).value_or(body.at + Point{ 0, 0, 100 });
            for (unsigned i = 0; target && i <= count && Current(s); ++i) {
                const auto end = ProjectileGeometry::ActorAimCenter(target);
                const auto feet = target->GetPosition();
                hit.push_back(target->GetFormID());
                ProjectileRuntime::DrawArcBolt(at, end);
                if (Hit(s, stats, body, target)) body.confirmedHit = true;
                at = end;
                target = i == count ? nullptr : Nearest(s, pool, feet, skill.chainDistance, hit);
            }
        }

        void Area(Session& s, const Stats& stats, const Body& body, Point at, double radius, R::CompanionHit mode)
        {
            for (const auto& a : s.scene.Collect(at, radius)) {
                if (!Current(s)) return;
                if (Visible(at + kChest, ProjectileGeometry::ActorAimCenter(a.get()))) Hit(s, stats, body, a.get(), mode);
            }
        }

        bool Step(Body& b, Point destination, double distance)
        {
            auto delta = destination - b.at;
            delta.z = 0;
            const auto length = delta.Length();
            if (!(length > 1)) return false;
            b.facing = delta / length;
            auto next = b.at + b.facing * static_cast<float>(std::min<double>(distance, length));
            next.z = ProjectileRuntime::GroundZ(Player::GetSingleton(), next);
            if (!std::isfinite(next.z) || std::abs(next.z - b.at.z) > 65 ||
                !Visible(b.at + kChest, next + kChest)) return false;
            b.at = next;
            return true;
        }

        void Show(const Body& b, double now)
        {
            if (b.fallen && !b.corpse && now >= b.bonesUntil) return;
            auto at = b.at;
            const auto* model = ModelEffects::kSkeletalStormMage;
            if (b.kind == Kind::Mage || b.kind == Kind::Wolf) {
                const auto shape = b.kind == Kind::Mage ? CompanionActors::Shape::StormMage : CompanionActors::Shape::Wolf;
                if (CompanionActors::Hold(b.id, { shape, at, b.facing, b.fallen })) return;
            }
            // The carved models only stand in where a real body could not be placed.
            if (b.fallen) model = ModelEffects::kStormScar;
            else if (b.kind == Kind::Wolf) model = ModelEffects::kPounceWolf;
            else if (b.kind == Kind::Spike) model = ModelEffects::kPainOfferingSpike;
            else if (b.kind == Kind::Swarm) {
                model = ModelEffects::kRavenousSwarm;
                at.z += 55.0f + 5 * static_cast<float>(std::sin(4 * now + static_cast<double>(b.id)));
            }
            ModelEffects::Hold(Owner::Retinue, b.id, model, at, b.fallen ? .5f : 1.0f,
                -std::atan2(b.facing.x, b.facing.y));
        }

        void StrikeStorm(Session& s, Body& b)
        {
            b.commandDue = 0;
            const auto paid = std::exchange(b.commandStats, nullptr);
            if (!paid) return;
            const auto& skill = b.commandSkill;
            const auto radius = static_cast<float>(skill.stormRadius);
            ProjectileRuntime::DrawSkyBolt(b.commandAt, radius);
            SoundEffects::Play(Cue::Thunder, b.commandAt);
            Area(s, *paid, b, b.commandAt, radius, R::CompanionHit::Storm);
            s.grounds.push_back({ b.gem, ++s.serial, b.commandAt, radius, s.now + skill.stormDuration, s.now });
        }

        void Grounds(Session& s)
        {
            std::erase_if(s.grounds, [&](const auto& g) { return g.until <= s.now || !Find(s, g.gem); });
            for (auto& g : s.grounds) {
                ModelEffects::Hold(Owner::Retinue, g.id, ModelEffects::kStormScar, g.at, g.radius / ModelEffects::kModelRadius);
                if (g.pulse > s.now) continue;
                g.pulse = s.now + .2;
                for (const auto& a : s.scene.Collect(g.at, g.radius)) {
                    if (!Visible(g.at + kChest, ProjectileGeometry::ActorAimCenter(a.get()))) continue;
                    Core::AilmentInstance shock{};
                    shock.magnitude = Core::ActiveRuleValues().shock.effectPercent / 100;
                    shock.remaining = shock.originalDuration = std::min(.25, g.until - s.now);
                    (void)AilmentRuntime::ApplySpreadShock(a.get(), shock);
                }
            }
        }

        bool MageSpotFree(const Session& s, const Body& mage, Point position, Point player)
        {
            const auto clear = [&](Point other) {
                const auto d = position - other;
                return R::MageFormation::Clear(d.x, d.y, d.z);
            };
            if (!clear(player)) return false;
            for (const auto& other : s.bodies) {
                if (other.id == mage.id || (other.kind != Kind::Mage && other.kind != Kind::Spike) ||
                    (other.fallen && !other.corpse)) continue;
                if (!clear(other.at)) return false;
            }
            return true;
        }

        // A mage can be born within casting range. Give it a free post before
        // target selection, including on revival or after catching up. Never
        // move a casting mage, the body used by its command, or an offering.
        void SeparateMage(const Session& s, Body& b, Point player)
        {
            if (s.now < b.checkPost || MageSpotFree(s, b, b.at, player)) return;
            const auto yaw = Player::GetSingleton()->GetAngleZ();
            const Point forward{ std::sin(yaw), std::cos(yaw), 0 };
            const Point right{ forward.y, -forward.x, 0 };
            // Bound terrain work in a blocked passage. Retry where we left
            // off instead of forcing a position past a wall or a ledge.
            b.checkPost = s.now + .35;
            for (unsigned tries = 0; tries < 2; ++tries) {
                const auto post = R::MageFormation::Post(b.id, b.postIndex++);
                const auto delta = forward * post.forward + right * post.side;
                const auto distance = delta.Length();
                if (!(distance > 0) || !MageSpotFree(s, b, b.at + delta, player) ||
                    !Visible(b.at + kChest, b.at + delta + kChest)) continue;
                const auto landing = SwordSkillRuntime::Actions::Route(b.at, delta / distance, distance);
                if (!landing || !MageSpotFree(s, b, *landing, player) ||
                    !Visible(player + kChest, *landing + kChest)) continue;
                b.at = *landing;
                b.postIndex = 0;
                break;
            }
        }

        void Act(Session& s, const Stats& stats, Body& b, const Actors& nearby, Point player, double dt)
        {
            const auto& source = s.sources.at(b.gem);
            const auto& skill = source.skill;
            if (b.fallen || b.kind == Kind::Spike || !Alive(s, b)) return;
            if (b.commandDue > 0) {
                if (s.now >= b.commandDue) StrikeStorm(s, b);
                else ModelEffects::Hold(Owner::Retinue, b.id | (ID{ 1 } << 62), ModelEffects::kStormCharge,
                        b.commandAt, static_cast<float>(b.commandSkill.stormRadius) / ModelEffects::kModelRadius);
                return;
            }
            if (b.land > 0) {
                if (s.now < b.land) return;
                b.land = 0;
                ModelEffects::Play(ModelEffects::kSlamAfter, b.at, static_cast<float>(skill.leapRadius) / 100, .45f);
                SoundEffects::Play(Cue::LeapLand, b.at);
                Area(s, stats, b, b.at, skill.leapRadius, R::CompanionHit::Leap);
                return;
            }
            if (b.at.GetDistance(player) > kSearch || !Visible(player + kChest, b.at + kChest))
                b.at = player;
            if (b.kind == Kind::Mage) SeparateMage(s, b, player);
            const auto banner = SkillBuffRuntime::AllyBannerBuff(Player::GetSingleton(), stats, &b.at);
            const auto magnitude = Core::BannerEffect(stats.passiveAilments);
            const double step = skill.speed * dt * banner.Movement(magnitude);
            auto* enemy = Nearest(s, nearby, b.at, b.kind == Kind::Mage ? skill.reach : kSearch);
            if (!enemy) {
                b.strike = 0;
                // Keep a checked post when the player turns. Do not walk
                // back through another mage while standing guard.
                if (b.kind == Kind::Mage && b.at.GetDistance(player) < 200) return;
                // Fan out without warping a companion across a wall.
                const auto yaw = Player::GetSingleton()->GetAngleZ() + (b.id % 2 ? .65f : -.65f);
                const auto radius = 95.0f + static_cast<float>(b.id % 4) * 28;
                const auto guard = player + Point{ std::sin(yaw), std::cos(yaw), 0 } * radius;
                if (guard.GetDistance(b.at) > 30) Step(b, guard, step);
                return;
            }
            const auto target = enemy->GetPosition();
            const auto distance = b.at.GetDistance(target);
            const auto* spike = Offering(s, b.at);
            // 고통의 공물이 북돋우는 소환수
            if (spike) ModelEffects::Hold(Owner::Retinue, b.id | (ID{ 1 } << 60), ModelEffects::kRageAura, b.at, 0.9f);
            const auto& support = stats.slotStats[source.slot].supportDamage;
            const auto speed = std::max(.1, 1 + ((spike ? spike->speedInc : 0) + support.linkedSpeedIncPct +
                (b.kind == Kind::Mage ? 0 : support.attackSpeedIncPct + banner.attackSpeedIncPct * magnitude)) / 100);
            const auto period = skill.attack.seconds / speed;
            b.facing = target - b.at;
            const auto reach = skill.reach + (b.kind == Kind::Swarm ? 20.0 : 0.0);
            if (b.kind == Kind::Wolf && s.now >= b.leapReady && distance > reach && s.now >= b.next) {
                b.leapReady = s.now + skill.leapCooldown;
                b.next = s.now + period + skill.leapDelay;
                b.strike = 0;
                if (Step(b, target, distance)) {
                    b.land = s.now + kWolfLeapSec;
                    CompanionActors::Leap(b.id, kWolfLeapSec);
                }
                return;
            }
            if (distance > reach) {
                b.strike = 0;
                Step(b, target, step);
                return;
            }
            const auto windup = std::min(b.kind == Kind::Mage ? kCastWindup : b.kind == Kind::Wolf ? kBiteWindup : 0.0, period * .5);
            if (!(b.strike > 0)) {
                if (s.now < b.next - windup) return;
                b.strike = std::max(b.next, s.now + windup);
                if (b.kind == Kind::Mage) CompanionActors::Cast(b.id, b.strike - s.now);
                else if (b.kind == Kind::Wolf) CompanionActors::Bite(b.id);
            }
            if (s.now < b.strike) return;
            b.strike = 0;
            b.next = s.now + period;
            if (b.kind == Kind::Mage) Chain(s, stats, b, enemy, nearby);
            else {
                if (b.kind == Kind::Swarm)
                    ModelEffects::Play(ModelEffects::kPlagueSplash, target + kChest, .4f, .3f);
                else ModelEffects::Play(ModelEffects::kSlamAfter, target, .45f, .3f, b.facing);
                if (Hit(s, stats, b, enemy)) b.confirmedHit = true;
            }
        }

        void HandleDeaths(Session& s, double dt)
        {
            const auto wave = s.revivals.Advance(dt);
            for (auto& b : s.bodies) {
                const auto& skill = s.sources.at(b.gem).skill;
                if (b.fallen) {
                    if (!wave) continue;
                    b.hp = std::make_shared<R::Health>(R::Health{ skill.life, skill.shield });
                    b.fallen = b.corpse = false;
                    b.confirmedHit = false;
                    b.checkPost = 0;
                    b.next = s.now + skill.attack.seconds;
                    ModelEffects::Play(ModelEffects::kMetaFlash, b.at + kChest, 1, .5f);
                } else if (b.kind == Kind::Mage && !Alive(s, b)) {
                    b.fallen = b.corpse = true;
                    b.commandDue = b.strike = 0;
                    b.commandStats.reset();
                    s.revivals.Lost(skill.reviveSec, b.gem);
                    ModelEffects::Play(ModelEffects::kBoltImpact, b.at, .6f, .45f);
                }
            }
            std::erase_if(s.bodies, [&](const Body& b) {
                if (b.kind == Kind::Mage || (Alive(s, b) && (!b.expires || b.expires > s.now))) return false;
                if (b.kind == Kind::Spike) {
                    ModelEffects::Play(ModelEffects::kOfferingBreak, b.at, 1, .6f);
                    SoundEffects::Play(Cue::OfferingBreak, b.at);
                }
                return true;
            });
        }

        void Summon(Session& s, const Actors& nearby, Point player)
        {
            std::optional<Inbox::Spawn> wolves;
            {
                std::scoped_lock lock(s.inbox.lock);
                wolves = std::exchange(s.inbox.spawn, std::nullopt);
            }
            if (wolves) {
                const auto* src = Find(s, wolves->gem);
                if (src && src->skill.kind == Kind::Wolf && !src->mark) {
                    unsigned count = static_cast<unsigned>(std::ranges::count(s.bodies, wolves->gem, &Body::gem));
                    for (unsigned i = 0; i < wolves->count && count < src->skill.limit; ++i, ++count)
                        Spawn(s, *src, wolves->at);
                    ModelEffects::Play(ModelEffects::kWolfRise, wolves->at, 1.5f, Core::kWolfRiseSec);
                    SoundEffects::Play(Cue::MarkActivate, wolves->at);
                }
            }
            for (const auto& [id, src] : s.sources) {
                if (src.skill.kind != Kind::Swarm || s.nextSwarm[id] > s.now ||
                    std::ranges::count(s.bodies, id, &Body::gem) >= static_cast<std::ptrdiff_t>(src.skill.limit)) continue;
                if (!Nearest(s, nearby, player, src.skill.radius)) continue;
                Spawn(s, src, player);
                s.nextSwarm[id] = s.now + src.skill.interval;
            }
        }

        R::Hands Held(Player* player)
        {
            R::Hands hands;
            (void)EquipmentSync::ClassifyHeldWeapon(player, false, &hands.forms[0]);
            (void)EquipmentSync::ClassifyHeldWeapon(player, true, &hands.forms[1]);
            hands.keys = EquipmentSync::GetCurrentHandKeys();
            return hands;
        }

        bool Compatible(Player* player);

        const Source* LiveLeap(Session& s, const PaidPounce& paid)
        {
            auto* player = Player::GetSingleton();
            const auto* src = Find(s, paid.source.gem);
            if (!src || src->slot != paid.source.slot || src->skill.kind != Kind::Wolf ||
                !Current(s) || !Compatible(player) || Held(player) != paid.hands) return nullptr;
            return src;
        }

        void ResolveMark(Session& s, Session::Strike& pending, const Stats& live)
        {
            const auto& paid = *pending.paid;
            const auto& src = paid.source;
            const auto* current = LiveLeap(s, paid);
            auto* player = Player::GetSingleton();
            auto* av = player ? player->AsActorValueOwner() : nullptr;
            const auto target = pending.target.get();
            if (!current || !av || !target || !s.scene.Eligible(target.get())) return;
            const auto socket = current->mark ? current->mark->instanceId : 0;
            const auto& snapshot = *paid.stats;
            if (src.mark) {
                // Resolve the socket selected on the paid attack, not a replacement in the same slot.
                // A failed mark leaves the slam intact and does not roll a free wolf mark.
                const auto& child = *src.mark;
                const auto before = snapshot.triggeredSpellStats.find(child.instanceId);
                const auto now = live.triggeredSpellStats.find(child.instanceId);
                if (!g_skills || !child.instanceId || before == snapshot.triggeredSpellStats.end() ||
                    now == live.triggeredSpellStats.end() || before->second.gemId != child.gemId ||
                    now->second.gemId != child.gemId || !Equipped(now->second)) return;
                const auto& skill = before->second;
                const auto cost = Core::ComputeSkillResourceCost(skill, snapshot, CombatHooks::GetBaseSkyrimMaxMagicka(player),
                    av->GetPermanentActorValue(RE::ActorValue::kHealth));
                const auto life = av->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(live, player);
                const auto cooldown = g_skills->RemainingCooldown(child.instanceId);
                if (pending.trigger.Resolve(true, socket, Equipped(skill), cooldown, cost,
                        CombatHooks::SpendableMagicka(*av), life) != R::MarkAction::Socket) return;
                if (!SkillBuffRuntime::TriggerMark(target.get(), child, snapshot, s.scene.generation)) return;
                if (!Current(s)) return;
                g_skills->StartCooldown(child.instanceId, skill.cooldownSec);
                if (cost.health > 0.0) {
                    const double owed = PassiveRuntime::SpendOverflow(live, player, cost.health);
                    if (owed > 0) av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth,
                        -static_cast<float>(owed));
                }
                if (cost.magicka > 0.0) CombatHooks::SpendMagicka(*av, cost.magicka);
                return;
            }
            if (pending.trigger.Resolve(true, socket, true, 0, {}, 0, 0) != R::MarkAction::Predator) return;
            const auto rank = Rank(target.get());
            const auto count = 1u + (rank == 3 ? src.skill.extraUnique : rank == 2 ? src.skill.extraRare : 0u);
            const auto id = target->GetFormID();
            const Mark applied{ { id, src.gem, count, s.now + src.skill.duration, 0 }, pending.target, src.skill };
            SkillBuffRuntime::OnPredatorMark(applied, snapshot, s.scene.generation);
            {
                std::scoped_lock lock(s.inbox.lock);
                s.inbox.mark = applied;
            }
            SoundEffects::Play(Cue::MarkCast, target->GetPosition());
        }

        void Marks(Session& s, const Stats& stats, Point player)
        {
            for (auto& pending : s.marks) {
                if (pending.when > s.now) {
                    const auto* current = LiveLeap(s, *pending.paid);
                    if (!current || (current->mark ? current->mark->instanceId : 0) != pending.trigger.socket)
                        pending.when = 0;
                    continue;
                }
                ResolveMark(s, pending, stats);
            }
            std::erase_if(s.marks, [&](const auto& m) { return m.when <= s.now; });
            Mark mark;
            {
                std::scoped_lock lock(s.inbox.lock);
                mark = s.inbox.mark;
            }
            if (!mark.id) return;
            const auto* src = Find(s, mark.gem);
            const auto target = mark.handle.get();
            const auto valid = src && !src->mark && mark.expires > s.now && target && s.scene.Eligible(target.get());
            if (valid) {
                const auto at = target->GetPosition();
                SkillCues::Mark(SkillCues::Sign::Prey, *target, 1.3f);
                // Count the victim's enemies, not its allies. Include player-owned
                // bodies within presence and Skyrim allies under the same rule.
                const auto radius = Presence(stats);
                unsigned count = player.GetDistance(at) <= radius ? 1u : 0u;
                for (const auto& b : s.bodies)
                    if (Alive(s, b) && b.at.GetDistance(at) <= radius) ++count;
                if (const auto* lists = RE::ProcessLists::GetSingleton()) {
                    for (const auto& handle : lists->highActorHandles) {
                        const auto a = handle.get();
                        if (a && !a->IsPlayerRef() && !a->IsDead() && a->Is3DLoaded() && !a->IsDeleted() &&
                            !TotemWorld::IsCompanion(a.get()) &&  // already counted as one of the bodies above
                            FieldScene::World(a.get()) == s.scene.world && a->GetPosition().GetDistance(at) <= radius &&
                            SkillExecution::IsAllyOfPlayer(Player::GetSingleton(), a.get())) ++count;
                    }
                }
                mark.taken = mark.skill.MarkIncrease(count);
            }
            std::scoped_lock lock(s.inbox.lock);
            if (s.inbox.mark.id == mark.id) s.inbox.mark = valid ? mark : Mark{};
        }

        bool PounceHit(Session& s, Actor* enemy, const PaidPounce& paid, Point center)
        {
            const auto& bonus = paid.bonus;
            if (!Current(s) || !s.scene.Eligible(enemy)) return false;
            const auto& stats = *paid.stats;
            const auto& skill = stats.slotStats[paid.source.slot];
            const auto life = PassiveRuntime::TargetLife(enemy, true);
            const auto epoch = s.scene.generation;
            const auto forced = CombatHooks::GetTestCritOverride();
            const bool crit = forced == 1 || (forced < 0 && !stats.resoluteTechnique && !skill.cannotCrit &&
                Roll() * 100 < skill.EffectiveCritChancePct());
            auto [damage, condition, gain] = skill.AttackDamage(paid.slam.boosted, paid.slam.avatarFire);
            gain.Apply(bonus, damage, condition, skill.dealNoElemental, skill.dealNoChaos);
            if (Core::HasRandomElementExtra(damage) || Core::HasRandomElementExtra(condition.basis)) {
                const auto element = static_cast<std::size_t>(Roll() * 3);
                damage = Core::ResolveRandomElementExtra(damage, element);
                condition.basis = Core::ResolveRandomElementExtra(condition.basis, element);
            }
            Core::DamagePacket ailments;
            (void)ResolveTargetAilmentHit(enemy, damage, condition, ailments,
                crit ? skill.targetCritical : Core::TargetCriticalBonus{}, &life);
            const auto metres = center.GetDistance(enemy->GetPosition()) / (10 * kScale);
            skill.supportDamage.ApplyCloseCombat(metres, damage, ailments);
            const auto factor = (crit ? std::max(1.0, skill.critMultiplierPct / 100) : 1.0) * paid.slam.damage;
            for (std::size_t i = 0; i < damage.byType.size(); ++i) {
                const auto roll = forced >= 0 ? .5 : Roll();
                for (auto* packet : { &damage, &ailments }) {
                    auto& part = packet->byType[i];
                    const auto value = std::max(0.0, std::lerp(part.min, part.max, roll)) * factor;
                    part = { value, value };
                }
            }
            const auto strongest = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
            const auto type = static_cast<Core::DamageType>(strongest - damage.byType.begin());
            const double poe = damage.TotalAverage();
            const double amount = Core::ConvertOffenseHit(poe, stats.exileLevel, *g_pack, *g_config);
            const auto* pen = skill.elementalPenetration ? &skill.penetrationPct : nullptr;
            double dealt{}, physical{};
            if (!(poe > 0 && amount > 0 && std::isfinite(amount)) ||
                !SkillExecution::DealDirectSkillDamage(enemy, amount, type, false, false, false,
                    Core::PhysicalDamageFraction(damage), &damage, pen, &stats, true, &dealt,
                    SkillExecution::Origin::SecondaryAttack, std::nullopt, &physical) || !Current(s)) return false;
            RallyRuntime::OnMeleeHit(enemy, bonus, false);
            Core::SkillAilmentModifiers mods;
            mods.hand = Core::AttackHand::Main;
            mods.rageMeleeHit = true;
            mods.rageSupport = skill.supportDamage.rageMeleeHit;
            mods.twoHandMelee = stats.twoHandMelee;
            mods.poisonChancePct = skill.supportPoisonChancePct;
            mods.heavyStunCharges = skill.supportHeavyStunCharges;
            mods.cannotPoison = skill.dealNoChaos;
            mods.damageDealtPoe = dealt * poe / amount;
            const auto& local = stats.weaponLocal[static_cast<std::size_t>(mods.hand)];
            mods.weaponSunderChancePct = local.sunderChancePct;
            mods.weaponArmourBreak = local.flatArmourBreak;
            PassiveRuntime::RecordHit({ enemy, crit, true, &stats, epoch, Core::IsOpening(life) ? condition.openingLife : 0 });
            PassiveRuntime::Record(Core::PassiveCondition::MeleeHit, epoch);
            PassiveRuntime::RecordAttackRecovery(stats, mods.hand, physical * poe / amount, epoch);
            (void)AilmentRuntime::ApplyPlayerHitAilments(enemy, ailments, crit, AilmentRuntime::HitKind::Attack,
                skill.igniteChancePct, stats.starforgeShock, 0, 0, 0, false, 0, mods, pen, true, life, epoch, paid.stats);
            if (crit) {
                if (Core::HasElementalHitDamage(damage)) CombatHooks::NotifyPlayerElementalCrit();
                MetaRuntime::ReportCrit(enemy, poe, false);
            }
            if (s.scene.Eligible(enemy) && !enemy->IsInKillMove() && !enemy->IsInRagdollState() &&
                !SkillExecution::IsBossOrDragon(enemy)) {
                if (auto* process = enemy->GetActorRuntimeData().currentProcess) {
                    if (center.GetDistance(enemy->GetPosition()) < 5) center.y -= 20;
                    process->KnockExplosion(enemy, center, static_cast<float>(Core::kGen1KnockbackBaseMagnitude));
                }
            }
            return true;
        }

        bool Compatible(Player* player)
        {
            if (!player) return false;
            const auto held = EquipmentSync::ClassifyHeldWeapon(player, false).kind;
            if (held == Core::SkyrimWeaponKind::HandToHand)
                return EquipmentSync::ClassifyHeldWeapon(player, true).kind == Core::SkyrimWeaponKind::HandToHand;
            return held >= Core::SkyrimWeaponKind::OneHandSword && held <= Core::SkyrimWeaponKind::TwoHandAxe;
        }

        std::string Pounce(Session& s, const Source& src, const Stats& stats, Point origin, Point dir)
        {
            auto* player = Player::GetSingleton();
            const auto& skill = stats.slotStats[src.slot];
            if (!Compatible(player) || !SwordSkillRuntime::Actions::MayMove(false))
                return POE_MOD_TITLE ": 이동할 수 있을 때 양손을 비우거나 근접 무기를 들고 급습하세요.";
            if (!(skill.baseHitDamage.TotalAverage() > 0) || skill.dealNoDamage)
                return POE_MOD_TITLE ": 급습의 공격 피해를 계산할 수 없습니다.";
            const auto from = player->GetPosition();
            Point forward{ dir.x, dir.y, 0 };
            if (!(forward.Length() > .01f)) return POE_MOD_TITLE ": 착지할 방향을 바라보세요.";
            forward = forward / forward.Length();
            Point aimed{};
            float distance = kDash;
            if (ProjectileRuntime::FindTotemGround(origin, dir, kDash, aimed)) {
                const auto amount = (aimed - from).Dot(forward);
                if (amount > 0) distance = std::min(amount, kDash);
            }
            // Boxed in, the leap goes straight up and slams where the player stands.
            const auto to = SwordSkillRuntime::Actions::Reach(from, forward, distance).value_or(from);
            if (!Current(s)) return POE_MOD_TITLE ": 급습이 취소되었습니다.";
            const auto hands = Held(player);
            const auto gear = EquipmentSync::GetCurrentGearSnapshot();
            const auto snapshot = g_engine->GetSnapshot();
            const bool pairedForm = gear[0].isTwoHanded && hands.forms[1] == hands.forms[0];
            if (snapshot.get() != &stats || hands.forms[0] != gear[0].baseFormId ||
                (!pairedForm && hands.forms[1] != (gear[1].isWeapon ? gear[1].baseFormId : 0)))
                return POE_MOD_TITLE ": 무기 변경을 마친 뒤 급습하세요.";
            const auto local = std::max(.1, 1 + gear[0].stats.localIncAttackSpeedPct / 100);
            const auto period = src.skill.PounceTime(gear[0].baseWeaponAttackRate, skill.attackSpeedMult / local);
            if (!(period > 0 && std::isfinite(period))) return POE_MOD_TITLE ": 급습의 공격 속도를 확인할 수 없습니다.";
            if (s.jump || s.now < s.nextJump) return POE_MOD_TITLE ": 이전 급습이 끝나기를 기다리세요.";
            // Match the slam contact point. Animate the wolf, then recheck
            // the whole corridor before moving Skyrim's player once.
            // Resolve paid supports and the cry once, after every rejection check.
            // The landing and all aftershocks share this attack even if supports change mid-flight.
            const auto held = EquipmentSync::ClassifyHeldWeapon(player, false);
            const bool mace = held.kind == Core::SkyrimWeaponKind::OneHandMace || held.isWarhammer;
            const auto bonus = WarcryRuntime::TakeAttack(true, s.scene.generation);
            const auto sequence = NativeAttackRuntime::TakeSlamBoost(stats, s.scene.generation, false, src.supports.boostInterval);
            const auto slam = R::Slam::Resolve(src.supports, stats, sequence, mace, RallyRuntime::AncestralActive(s.scene.generation),
                bonus.firePct > 0 || bonus.chaosPct > 0, Roll() * 100);
            auto paid = std::make_shared<const PaidPounce>(PaidPounce{ snapshot, src, hands, slam, bonus });
            s.jump = Session::Jump{ std::move(paid), from, to, forward, s.now, s.now + period * .65 };
            s.nextJump = s.now + period;
            return {};
        }

        void Landing(Session& s)
        {
            if (!s.jump) return;
            const auto action = *s.jump;
            s.jump.reset();
            auto* player = Player::GetSingleton();
            if (!LiveLeap(s, *action.paid) || !SwordSkillRuntime::Actions::MayMove(false)) return;
            const auto from = player->GetPosition();
            if (s.now < action.land) {
                const auto t = static_cast<float>((s.now - action.start) / (action.land - action.start));
                auto at = from + (action.to - from) * t;
                at.z += 4 * t * (1 - t) * 85;
                ModelEffects::Hold(Owner::Retinue, ID{ 1 } << 61, ModelEffects::kPounceSpirit, at, 1.25f,
                    -std::atan2(action.facing.x, action.facing.y));
                s.jump = action;
                return;
            }
            auto forward = action.to - from;
            forward.z = 0;
            // The cost is paid at takeoff. Walking off or an enemy stepping onto the spot
            // shortens the leap. With no room left the slam lands where the player stands.
            const auto length = std::min(forward.Length(), kDash);
            forward = length >= ProjectileGeometry::kShortestDash ? forward / forward.Length() : action.facing;
            const auto to = SwordSkillRuntime::Actions::Reach(from, forward, length);
            const auto& src = action.paid->source;
            if (to) player->SetPosition(*to, true);
            if (!Current(s)) return;
            const auto center = player->GetPosition();
            const auto& slam = action.paid->slam;
            const auto& skill = action.paid->stats->slotStats[src.slot];
            const auto radius = slam.Radius(src.skill.radius, skill) * kScale;
            const auto shockRadius = slam.Radius(src.skill.radius, skill, true) * kScale;
            ModelEffects::Drop(Owner::Retinue, ID{ 1 } << 61);
            for (unsigned i = 0; i < slam.echoes; ++i)
                s.echoes.push_back({ action.paid, center, s.now + .3 * (i + 1), shockRadius });
            if (slam.directional) {
                const Point side{ forward.y, -forward.x, 0 };
                for (const auto offset : R::Slam::kDirections) {
                    auto at = center + forward * (offset.forward * kScale) + side * (offset.side * kScale);
                    at.z = ProjectileRuntime::GroundZ(player, at);
                    if (std::isfinite(at.z) && Visible(center + kChest, at + kChest))
                        s.echoes.push_back({ action.paid, at, s.now + .3, shockRadius });
                }
            }
            ModelEffects::Play(ModelEffects::kSlamAfter, center, static_cast<float>(radius) / 100, .6f);
            SoundEffects::Play(Cue::GroundBreak, center);
            PassiveRuntime::Record(Core::PassiveCondition::Attacked, s.scene.generation);
            CrushRuntime::OnSlam(player, radius);
            RE::ActorHandle selected;
            unsigned highest{};
            float nearest = std::numeric_limits<float>::infinity();
            for (const auto& a : s.scene.Collect(center, radius)) {
                if (!Visible(center + kChest, ProjectileGeometry::ActorAimCenter(a.get()))) continue;
                const auto d = center.GetDistance(a->GetPosition());
                const auto rank = Rank(a.get());
                if (!PounceHit(s, a.get(), *action.paid, center) || !s.scene.Eligible(a.get())) continue;
                if (rank > highest || (rank == highest && d < nearest)) {
                    selected = a->GetHandle();
                    highest = rank;
                    nearest = d;
                }
            }
            if (!Current(s)) return;
            if (selected.get()) {
                const auto child = src.mark ? src.mark->instanceId : 0;
                s.marks.push_back({ action.paid, s.now + src.skill.markDelay, selected, { child } });
            }
            for (auto& body : s.bodies) {
                if (body.kind != Kind::Wolf || !Alive(s, body) || !Current(s)) continue;
                const auto& own = s.sources.at(body.gem).skill;
                body.leapReady = body.next = s.now;
                if (!Visible(body.at + kChest, center + kChest)) continue;
                body.at = center;
                body.facing = forward;
                body.next += own.leapDelay + own.attack.seconds;
                body.leapReady += own.leapCooldown;
                body.strike = 0;
                // Act deals the leap's damage where and when the wolf comes down.
                body.land = s.now + kWolfLeapSec;
                CompanionActors::Leap(body.id, kWolfLeapSec);
            }
        }

        void Aftershocks(Session& s)
        {
            if (s.echoes.empty()) return;
            std::erase_if(s.echoes, [&](const auto& echo) { return !LiveLeap(s, *echo.paid); });
            for (const auto& echo : s.echoes) {
                if (echo.when > s.now || !Current(s)) continue;
                ModelEffects::Play(ModelEffects::kSlamAfter, echo.center, static_cast<float>(echo.radius) / 100, .55f);
                for (const auto& a : s.scene.Collect(echo.center, echo.radius)) {
                    if (Visible(echo.center + kChest, ProjectileGeometry::ActorAimCenter(a.get())))
                        (void)PounceHit(s, a.get(), *echo.paid, echo.center);
                }
            }
            std::erase_if(s.echoes, [&](const auto& echo) { return echo.when <= s.now; });
        }

        // The reservation buys one reviving mage per active slot. A living
        // caster can use another mage's remains or a loaded dead Skyrim skeleton.
        RE::NiPointer<Actor> DeadSkeleton(Session& s, Point at)
        {
            RE::NiPointer<Actor> result;
            const auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) return result;
            std::erase_if(s.usedCorpses, [](const auto& h) { auto a = h.get(); return !a || !a->IsDead(); });
            double nearest = kSearch;
            for (const auto& handle : lists->highActorHandles) {
                const auto a = handle.get();
                if (!a || !a->IsDead() || a->IsDeleted() || a->IsDisabled() || !a->Is3DLoaded() || TotemWorld::IsTotem(a.get()) ||
                    FieldScene::World(a.get()) != s.scene.world || !a->HasKeywordString("ActorTypeUndead") ||
                    std::ranges::find(s.usedCorpses, handle) != s.usedCorpses.end()) continue;
                const auto* race = a->GetRace();
                const auto* editor = race ? race->GetFormEditorID() : nullptr;
                if (!editor || std::string_view(editor).find("Skeleton") == std::string_view::npos) continue;
                const auto d = a->GetPosition().GetDistance(at);
                if (d < nearest && Visible(at + kChest, a->GetPosition() + kChest)) {
                    result = a;
                    nearest = d;
                }
            }
            return result;
        }

        std::string Check(Session& s, const Stats& stats, std::uint8_t slot)
        {
            if (!Ready(stats) || !Current(s) || slot >= stats.slotStats.size())
                return POE_MOD_TITLE ": 지금은 소환 스킬을 사용할 수 없습니다.";
            const auto& row = stats.slotStats[slot];
            const auto* src = Find(s, row.gemInstanceId);
            if (!Equipped(row) || !src || src->slot != slot)
                return POE_MOD_TITLE ": 젬의 요구 사항과 정신력 점유를 확인하세요.";
            if (src->skill.kind == Kind::Wolf)
                return Compatible(Player::GetSingleton()) ? "" : POE_MOD_TITLE ": 양손을 비우거나 근접 무기를 드세요.";
            if (src->skill.kind == Kind::Spike)
                return Mage(s, 0) ? "" : POE_MOD_TITLE ": 공물로 바칠 살아 있는 해골이 없습니다.";
            if (src->skill.kind != Kind::Mage || !row.auraActive) return POE_MOD_TITLE ": 활성화된 해골 마법사가 필요합니다.";
            const auto* mage = Mage(s, src->gem);
            if (!mage) return POE_MOD_TITLE ": 이 해골이 부활하거나 명령을 마칠 때까지 기다리세요.";
            if (!FallenMage(s, mage->at) && !DeadSkeleton(s, mage->at)) return POE_MOD_TITLE ": 벼락을 내릴 해골 사체가 없습니다.";
            return {};
        }

        void Publish(Session& s, const Stats& stats, Point player, double dt)
        {
            const auto scale = Core::MapSystem::EstimateVanillaHitPoe(1, stats.exileLevel, *g_pack);
            const auto presence = DaggerSkillRuntime::Hidden() ? -1.0 : Presence(stats);
            std::scoped_lock lock(s.inbox.lock);
            auto& inbox = s.inbox;
            inbox.generation = s.scene.generation;
            inbox.player = player;
            inbox.incomingScale = scale;
            inbox.nearby = 0;
            inbox.guards.clear();
            for (const auto& b : s.bodies) {
                if (!b.hp->Alive()) continue;
                b.hp->Recover(s.sources.at(b.gem).skill, dt);
                if (b.at.GetDistance(player) <= presence) ++inbox.nearby;
                if (b.kind != Kind::Swarm) inbox.guards.push_back({ b.hp, b.kind, b.at });
            }
        }
    }

    void Initialize(const Core::DataPack* pack, Core::StatEngine* engine, const Core::Config* config, Core::SkillSystem* skills)
    {
        Reset();
        g_pack = pack;
        g_engine = engine;
        g_config = config;
        g_skills = skills;
    }

    void Reset()
    {
        g_session.store(nullptr);
    }

    bool IsDealingDamage() noexcept { return g_dealing; }
    CompanionDamage::CompanionDamage() noexcept : before(std::exchange(g_dealing, true)) {}
    CompanionDamage::~CompanionDamage() { g_dealing = before; }

    void ClearPredatorMark(std::uint32_t actor, ID generation)
    {
        const auto s = g_session.load();
        if (!s || generation != s->scene.generation) return;
        std::scoped_lock lock(s->inbox.lock);
        auto& mark = s->inbox.mark;
        mark.ReplacedBy(actor);
        if (!mark.id) mark = {};
    }

    bool HasPredatorMark(std::uint32_t actor) noexcept
    {
        const auto s = g_session.load();
        if (!s || s->scene.generation != CombatHooks::CombatGeneration()) return false;
        std::scoped_lock lock(s->inbox.lock);
        const auto& mark = s->inbox.mark;
        return actor ? mark.Matches(actor) : mark.id != 0;
    }

    double MarkedTakenPct(std::uint32_t actor) noexcept
    {
        const auto s = g_session.load();
        if (!s || !actor || s->scene.generation != CombatHooks::CombatGeneration()) return 0;
        std::scoped_lock lock(s->inbox.lock);
        return s->inbox.mark.id == actor ? s->inbox.mark.taken : 0;
    }

    unsigned NearbyMinions() noexcept
    {
        const auto s = g_session.load();
        if (!s || s->scene.generation != CombatHooks::CombatGeneration()) return 0;
        std::scoped_lock lock(s->inbox.lock);
        return s->inbox.nearby;
    }

    static bool InterceptHit(Actor* attacker, double incoming, ID generation, const R::Health* testMage)
    {
        const auto s = g_session.load();
        if (!s || !attacker || generation != s->scene.generation || generation != CombatHooks::CombatGeneration() ||
            !(incoming > 0 && std::isfinite(incoming))) return false;
        auto* player = Player::GetSingleton();
        if (!player || attacker == player || FieldScene::World(player) != s->scene.world ||
            FieldScene::World(attacker) != s->scene.world || !attacker->IsHostileToActor(player)) return false;
        const auto from = attacker->GetPosition();
        auto& inbox = s->inbox;
        std::scoped_lock lock(inbox.lock);
        if (inbox.generation != generation || !(inbox.incomingScale > 0)) return false;
        auto line = inbox.player - from;
        const auto rise = line.z;
        line.z = 0;
        const auto length = line.Length();
        if (!(length > 1 && std::isfinite(length))) return false;
        line = line / length;
        double best = 1;
        R::Health* first{};
        for (const auto& guard : inbox.guards) {
            if (!guard.hp->Alive()) continue;
            const auto delta = guard.at - from;
            const auto along = delta.Dot(line);
            const auto t = R::Interception(guard.kind, along, line.x * delta.y - line.y * delta.x,
                delta.z - rise * along / length, length);
            if (t && *t < best) {
                first = guard.hp.get();
                best = *t;
            }
        }
        if (!first || (testMage && first != testMage)) return false;
        // A showcase may supply lethal damage only after the ordinary
        // attacker, generation, world and first-interceptor checks.
        return first->Hit(testMage ? first->life + first->shield + 1.0 : incoming * inbox.incomingScale);
    }

    bool Intercept(Actor* attacker, double incoming, ID generation)
    {
        return InterceptHit(attacker, incoming, generation, nullptr);
    }

    void OnDeath(Actor* actor, ID generation)
    {
        const auto s = g_session.load();
        if (!s || !actor || generation != s->scene.generation) return;
        const auto handle = actor->GetHandle();
        const auto id = actor->GetFormID();
        const auto point = actor->GetPosition();
        auto& inbox = s->inbox;
        std::scoped_lock lock(inbox.lock);
        auto& mark = inbox.mark;
        if (!mark.id || mark.id != id || mark.handle != handle || generation != inbox.generation) return;
        inbox.spawn = Inbox::Spawn{ mark.gem, mark.wolves, point };
        mark = {};
    }

    void Tick(double dt)
    {
        g_thread.store(REX::W32::GetCurrentThreadId());
        if (!(dt > 0 && std::isfinite(dt))) return;
        const auto snapshot = g_engine ? g_engine->GetSnapshot() : nullptr;
        if (!snapshot || !Ready(*snapshot)) return Reset();
        const auto& stats = *snapshot;
        const bool present = std::ranges::any_of(stats.slotStats, [](const auto& slot) {
            const auto& id = slot.gemId;
            return id == R::kSwarm || id == R::kMage || id == R::kPounce || id == R::kOffering;
        });
        auto s = g_session.load();
        if (!present && (!s || (!s->revivals.deaths && s->usedCorpses.empty()))) {
            if (s) Reset();
            return;
        }
        const auto scene = FieldScene::Current();
        if (!scene) return Reset();
        if (!s || s->scene != *scene) {
            auto next = std::make_shared<Session>();
            next->scene = *scene;
            if (!g_session.compare_exchange_strong(s, next)) return;
            s = std::move(next);
        }
        if (s->dispatching) return;
        const Dispatch dispatch(*s);
        // Keep target scans and physics rays out of the render-rate loop.
        s->sinceThink += dt;
        if (s->sinceThink < .05 && s->snapshotVersion == stats.version) return;
        dt = std::exchange(s->sinceThink, 0.0);
        Sync(*s, stats);
        s->now += dt;
        Landing(*s);
        Aftershocks(*s);
        if (!Current(*s)) return;
        const auto player = Player::GetSingleton()->GetPosition();
        HandleDeaths(*s, dt);
        Marks(*s, stats, player);
        const auto enemies = s->bodies.empty() && s->nextSwarm.empty() &&
            std::ranges::none_of(s->sources, [](const auto& kv) { return kv.second.skill.kind == Kind::Swarm; })
            ? Actors{} : scene->Collect(player, kSearch);
        Summon(*s, enemies, player);
        for (auto& b : s->bodies) {
            if (!Current(*s)) return;
            Act(*s, stats, b, enemies, player, std::min(dt, .15));
            Show(b, s->now);
        }
        Grounds(*s);
        Publish(*s, stats, player, dt);
    }

    TrialView ViewForTest()
    {
        const auto s = g_session.load();
        if (!s || g_thread.load() != REX::W32::GetCurrentThreadId() || !SaveLoad::IsTestSessionOpen() ||
            !Current(*s) || s->dispatching) return {};
        TrialView result{};
        result.storms = static_cast<unsigned>(s->grounds.size());
        const auto player = Player::GetSingleton()->GetPosition();
        result.separated = true;
        std::scoped_lock lock(s->inbox.lock);
        for (const auto& body : s->bodies) {
            if (body.kind == Kind::Mage && body.fallen && body.corpse) ++result.corpses;
            if (!body.hp->Alive()) continue;
            if (body.kind == Kind::Mage) {
                ++result.mages;
                if (body.confirmedHit) ++result.attackingMages;
                if (!MageSpotFree(*s, body, body.at, player)) result.separated = false;
            }
            if (body.kind == Kind::Swarm) {
                ++result.swarms;
                if (body.confirmedHit) ++result.attackingSwarms;
            }
            if (body.kind == Kind::Spike) ++result.spikes;
        }
        return result;
    }

    bool HitMageForTest(std::uint64_t instance, Actor* attacker)
    {
        const auto s = g_session.load();
        if (!instance || !s || g_thread.load() != REX::W32::GetCurrentThreadId() ||
            !SaveLoad::IsTestSessionOpen() || !Current(*s) || s->dispatching) return false;
        auto* mage = Mage(*s, instance);
        if (!mage || !s->scene.Eligible(attacker)) return false;
        return InterceptHit(attacker, 1.0, s->scene.generation, mage->hp.get());
    }

    std::string WhyNotReady(std::uint8_t slot, const Stats& stats)
    {
        // The engine's availability query may arrive outside the world update.
        // Only inspect the immutable slot here. Recheck the live caster, target,
        // movement and mark socket in Use before allowing the caller to charge.
        if (!Ready(stats) || slot >= stats.slotStats.size() || !Equipped(stats.slotStats[slot]))
            return POE_MOD_TITLE ": 젬의 요구 사항을 확인하세요.";
        const auto& row = stats.slotStats[slot];
        if (row.gemId == R::kMage && !row.auraActive) return POE_MOD_TITLE ": 먼저 해골 폭풍 마법사를 활성화하세요.";
        return {};
    }

    std::string Use(std::uint8_t slot, const Stats& stats, const Point& origin, const Point& dir)
    {
        const auto s = g_session.load();
        if (!s || g_thread.load() != REX::W32::GetCurrentThreadId() || !Current(*s))
            return POE_MOD_TITLE ": 지금은 소환 스킬을 사용할 수 없습니다.";
        if (s->dispatching || g_engine->GetSnapshot().get() != &stats)
            return POE_MOD_TITLE ": 소환 상태를 갱신하는 중입니다.";
        const Dispatch dispatch(*s);
        Sync(*s, stats);
        if (auto why = Check(*s, stats, slot); !why.empty()) return why;
        const auto& src = s->sources.at(stats.slotStats[slot].gemInstanceId);
        if (src.skill.kind == Kind::Wolf) return Pounce(*s, src, stats, origin, dir);
        if (src.skill.kind == Kind::Spike) {
            Body* selected{};
            float best = -2;
            for (auto& b : s->bodies) {
                if (b.kind != Kind::Mage || !Alive(*s, b) || b.commandDue || !Visible(origin, b.at + kChest)) continue;
                const auto delta = b.at + kChest - origin;
                const auto score = delta.Dot(dir) / std::max(1.0f, delta.Length());
                if (score > best) {
                    best = score;
                    selected = &b;
                }
            }
            if (!selected) return POE_MOD_TITLE ": 시야 안에 공물로 바칠 해골이 없습니다.";
            const auto at = selected->at;
            {
                std::scoped_lock lock(s->inbox.lock);
                if (!selected->hp->Alive()) return POE_MOD_TITLE ": 이미 쓰러진 해골입니다.";
                selected->hp->life = selected->hp->shield = 0;
            }
            selected->fallen = true;
            selected->corpse = false;
            selected->strike = 0;
            selected->bonesUntil = s->now + kSacrificedBonesSec;
            s->revivals.Lost(s->sources.at(selected->gem).skill.reviveSec, selected->gem);
            std::erase_if(s->bodies, [](const auto& b) { return b.kind == Kind::Spike; });
            Spawn(*s, src, at);
            Publish(*s, stats, Player::GetSingleton()->GetPosition(), 0);
            ModelEffects::Play(ModelEffects::kOfferingRaise, at, 1, .55f);
            SoundEffects::Play(Cue::OfferingRaise, at);
            return {};
        }
        const auto snapshot = g_engine->GetSnapshot();
        if (snapshot.get() != &stats) return POE_MOD_TITLE ": 마법사의 설정이 바뀌었습니다.";
        auto* caster = Mage(*s, src.gem);
        if (!caster) return POE_MOD_TITLE ": 마법사가 명령을 수행할 수 없습니다.";
        auto* corpse = FallenMage(*s, caster->at);
        if (corpse) {
            caster->commandAt = corpse->at;
            corpse->corpse = false;
        } else {
            const auto body = DeadSkeleton(*s, caster->at);
            if (!body) return POE_MOD_TITLE ": 명령할 수 있는 해골 사체가 없습니다.";
            caster->commandAt = body->GetPosition();
            s->usedCorpses.push_back(body->GetHandle());
        }
        const auto* spike = Offering(*s, caster->at);
        caster->commandStats = snapshot;
        caster->commandSkill = src.skill;
        caster->commandSlot = src.slot;
        caster->commandDue = s->now + src.skill.storm.seconds / (1 + (spike ? spike->speedInc : 0) / 100);
        caster->next = caster->commandDue + src.skill.attack.seconds;
        caster->strike = 0;
        caster->facing = caster->commandAt - caster->at;
        // The bolt grinds the bones it falls on to dust.
        if (corpse) corpse->bonesUntil = caster->commandDue;
        CompanionActors::Cast(caster->id, caster->commandDue - s->now);
        SoundEffects::Play(Cue::StormCharge, caster->commandAt);
        return {};
    }
}
