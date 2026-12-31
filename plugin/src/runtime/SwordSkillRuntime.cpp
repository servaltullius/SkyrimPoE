#include "PCH.h"
#include "runtime/SwordSkillRuntime.h"

#include "core/Config.h"
#include "core/DamageConversion.h"
#include "core/GemForms.h"
#include "core/NativeBinding.h"
#include "core/PowerSkills.h"
#include "core/SwordSkills.h"
#include "core/SwordActions.h"
#include "core/BuffShow.h"
#include "runtime/SwordActionRuntime.h"
#include "runtime/RallyRuntime.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BodyLook.h"
#include "runtime/CameraHold.h"
#include "runtime/CycloneRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FieldScene.h"
#include "runtime/HitImpact.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/MetaRuntime.h"
#include "runtime/ModState.h"
#include "runtime/ModelEffects.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/NativeAttackRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SoundEffects.h"
#include "runtime/SkillCues.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/SkillMotion.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <random>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace SkyrimPoE::Runtime::SwordSkillRuntime
{
    namespace
    {
        namespace Sword = Core::SwordSkills;
        using Delivery = Sword::Delivery;
        using Input = Core::SkillInputSlot;
        using Point = RE::NiPoint3;
        using Actor = RE::Actor;
        using Player = RE::PlayerCharacter;
        using Stats = Core::StatSnapshot;
        using ID = RE::FormID;
        using Epoch = std::uint64_t;
        constexpr float kScale = static_cast<float>(Core::kPoe2ToSkyrimDistanceScale);

        const Core::DataPack* g_pack{};
        Core::StatEngine* g_engine{};
        const Core::Config* g_config{};
        std::atomic<std::uint32_t> g_thread{};
        std::atomic<Epoch> g_epoch{};
        std::atomic<bool> g_flickering{};
        std::mutex g_mutex;
        double g_time{};
        std::unordered_map<ID, Sword::Parry> g_parried;
        // Read the immutable 1.0.1 rows once. OnHit can run for every victim in a crowd.
        std::array<std::optional<Sword::Sandblast>, 41> g_glory{};
        Sword::SwingHistory g_swings;

        struct Cast
        {
            std::shared_ptr<const Stats> snapshot;
            Epoch generation{}, run{};
            ID place{}, weapon{};
            std::uint8_t slot{};
            bool left{};
            ID otherSword{};
            std::array<Core::InventoryItemKey, 2> keys{};
            Core::WarcryEmpowerment bonus;
            Epoch serial{};
            bool ancestral{}, avatarFire{};
            [[nodiscard]] const Core::ComputedSkillStats& Skill() const { return snapshot->slotStats[slot]; }
            // A conditional melee strike can benefit from the avatar and
            // ancestral passives even though it cannot be echoed.
            [[nodiscard]] bool Boosted() const { return ancestral || avatarFire; }
            [[nodiscard]] double AreaMod() const
            {
                return Boosted() ? Skill().ancestralAreaOfEffectMod : Skill().areaOfEffectMod;
            }
        };

        struct Contact
        {
            Cast cast;
            RE::ActorHandle target;
            Point center{}, from{};
            double knockback{}, explosion{}, radius{};
            bool secondHand{};
            double secondHandFactor{ 1.0 };
            Core::NativeHitOrder order{};
        };

        struct Chain
        {
            Cast cast;
            Sword::Sequence sequence;
            ID previous{};
            Core::MonsterRarity rarity{};
            bool unique{};
            Point lastPosition{};
            bool checkFirst{ true }, firstKilled{};
            Core::NativeHitOrder order{};
            Point opening{};     // 첫 타격을 맞은 적의 자리
            Point zone{};        // 화면에 그리는 범위의 한가운데와 반경. 실제 범위를 부드럽게 좇는다
            float zoneRadius{};
            unsigned charges{};  // 그 타격에 쓴 격분 충전. 많을수록 크게 벤다
            bool travels{};      // 시작할 때 범위 안에 벨 적이 있었다
            std::unordered_map<ID, unsigned> cuts;  // 적마다 벤 횟수. 덜 벤 적에게 먼저 간다
        };

        struct Storm
        {
            Cast cast;
            Sword::Sandblast vortex;
        };

        std::uint64_t g_lastStrike{};  // 검 젬이 승인한 실제 첫 타격. 원본 무기 피해만으로는 시연을 통과하지 않는다.
        std::vector<Contact> g_contacts;
        std::shared_ptr<Chain> g_chain;
        std::shared_ptr<Storm> g_storm;

        bool MainThread() { return g_thread.load() == REX::W32::GetCurrentThreadId(); }

        bool Active(Epoch generation)
        {
            return g_engine && g_pack && g_config && g_pack->IsLoaded() && g_pack->Generation() == 1 &&
                SaveLoad::WorldGemGeneration() == 1 && ModState::AllowsGameplay() &&
                generation == CombatHooks::CombatGeneration() && !MapDeviceRuntime::IsUninstallCleanupActive() &&
                !MapDeviceRuntime::IsDeathEscapeInFlight();
        }

        bool Usable(const Core::ComputedSkillStats& skill)
        {
            return skill.gemInstanceId && (!g_config->enforceGemRequirements || skill.requirementMet) &&
                Core::GemForms::AllowsExecution(1, skill.gemId);
        }

        ID Place(Actor* actor)
        {
            const auto* cell = actor ? actor->GetParentCell() : nullptr;
            if (!cell) return 0;
            if (!cell->IsExteriorCell()) return cell->GetFormID();
            const auto* world = actor->GetWorldspace();
            return world ? world->GetFormID() : 0;
        }

        bool Present(Actor* actor)
        {
            return actor && !actor->IsDead() && !actor->IsDeleted() && !actor->IsDisabled() && actor->Is3DLoaded();
        }

        bool Alive(Actor* actor)
        {
            return Present(actor) && !actor->IsInKillMove();
        }

        bool Eligible(Player* player, Actor* actor, Delivery delivery)
        {
            if (!SkillExecution::CanDamageTarget(player, actor, Sword::Direct(delivery))) return false;
            const auto place = Place(player);
            if (!place || place != Place(actor)) return false;
            const auto owner = MapDeviceRuntime::GetMapActorScaling(actor->GetFormID()).runId;
            return !owner || owner == MapDeviceRuntime::GetActiveRunId();
        }

        Sword::Blade HeldBlade(Player* player, bool left)
        {
            Sword::Blade held;
            held.weapon = EquipmentSync::ClassifyHeldWeapon(player, left, &held.form);
            return held;
        }

        bool CanMove(Player* player, bool allowBlock = false)
        {
            const auto* controls = RE::ControlMap::GetSingleton();
            const auto* state = player->AsActorState();
            return controls && controls->IsFightingControlsEnabled() && controls->IsMovementControlsEnabled() &&
                state && state->IsWeaponDrawn() && state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal &&
                !state->IsSwimming() && !state->IsBleedingOut() && !state->IsStaggered() &&
                state->GetKnockState() == RE::KNOCK_STATE_ENUM::kNormal &&
                (allowBlock || !player->IsBlocking()) && !player->IsOnMount() && !player->IsInMidair() &&
                !player->IsInRagdollState() && !player->IsStaggering() && !CycloneRuntime::IsActive();
        }

        Core::MonsterRarity Rarity(Actor* actor)
        {
            const auto profile = MonsterRuntime::GetProfileCopy(actor->GetFormID());
            return profile ? profile->rarity : Core::MonsterRarity::Normal;
        }

        bool Current(const Cast& cast, Player* player)
        {
            if (!Active(cast.generation) || !Alive(player) || !cast.place || Place(player) != cast.place ||
                cast.run != MapDeviceRuntime::GetActiveRunId() || (cast.run && !MapDeviceRuntime::IsRunRewardable(cast.run))) return false;
            const auto held = HeldBlade(player, cast.left);
            if (!held.Valid() || held.form != cast.weapon || cast.keys != EquipmentSync::GetCurrentHandKeys() ||
                held.PairedForm(HeldBlade(player, !cast.left)) != cast.otherSword) return false;
            const auto current = g_engine->GetSnapshot();
            if (!current || current->gemGeneration != 1 || !current->AttackHandsReady(cast.left, cast.otherSword != 0))
                return false;
            const auto& slot = current->slotStats[cast.slot];
            return slot.gemInstanceId == cast.Skill().gemInstanceId && slot.gemId == cast.Skill().gemId && Usable(slot);
        }

        std::optional<std::uint8_t> Selected(const PersistentState& state, bool power, Core::WeaponClassification weapon)
        {
            const auto resolve = [&](Input key) {
                return Core::ResolveInput(state.inputAssignments, state.slots, key, weapon,
                    [](const Core::SkillSlot& s) { return Core::GemForms::AllowsExecution(1, s.gem.gemId)
                        ? Core::InputReadiness::Ready : Core::InputReadiness::NotReady; }, *g_pack);
            };
            const auto chosen = resolve(power ? Input::PowerAttack : Input::NormalAttack);
            if (!chosen.slotIndex || chosen.disabledReason != Core::InputDisabledReason::None ||
                chosen.gemId != (power ? Sword::kEviscerate : Sword::kEngage)) return {};
            if (power) {
                const auto hold = resolve(Input::PowerAttackHold);
                if (hold.slotIndex && hold.disabledReason == Core::InputDisabledReason::None) return {};
            }
            return chosen.slotIndex;
        }

        const Core::SkillEffectDefinition* Definition(const Core::SkillSlot& slot, const Stats& stats, std::uint8_t index)
        {
            const auto& skill = stats.slotStats[index];
            if (!slot.occupied || slot.gem.instanceId != skill.gemInstanceId || slot.gem.gemId != skill.gemId || !Usable(skill)) return nullptr;
            return g_pack->FindGem(skill.gemId, 1, stats.SkillQuality(slot.gem.quality));
        }

        void Pay(RE::ActorValueOwner* av, Player* player, const Stats& stats, Core::SkillResourceCost cost)
        {
            if (cost.health > 0) {
                const double hp = PassiveRuntime::SpendOverflow(stats, player, cost.health);
                if (hp > 0) av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, -static_cast<float>(hp));
            }
            if (cost.magicka > 0) CombatHooks::SpendMagicka(*av, cost.magicka);
        }

        void CancelChain()
        {
            g_chain.reset();
            g_flickering.store(false);
        }

        void EndStormLocked()
        {
            if (!g_storm) return;
            PassiveRuntime::EndGloryEffect(g_storm->cast.Skill().gemInstanceId);
            g_storm.reset();
        }

        void ClearSwingStateLocked()
        {
            g_swings.Reset();
            CancelChain();
            g_lastStrike = 0;
            g_contacts.clear();
            g_parried.clear();
            EndStormLocked();
            g_time = 0;
        }

        void ClearLocked(Epoch generation)
        {
            ClearSwingStateLocked();
            Actions::Reset();
            g_epoch.store(generation);
        }

        bool SameSwingLocked(Epoch generation, Epoch serial)
        {
            return serial == g_swings.Revision() && generation == g_epoch.load() && generation == CombatHooks::CombatGeneration();
        }

        bool Pursuing(const Cast& cast)
        {
            std::scoped_lock lock(g_mutex);
            return g_chain && &g_chain->cast == &cast && SameSwingLocked(cast.generation, cast.serial);
        }

        double ParryFactor(ID actor, Sword::Blade blade)
        {
            std::scoped_lock lock(g_mutex);
            const auto it = g_parried.find(actor);
            return it != g_parried.end() ? it->second.Multiplier(g_time, blade) : 1.0;
        }

        bool Clear(Player* player, Point from, Point to)
        {
            const auto delta = to - from;
            const float length = delta.Length();
            if (!std::isfinite(length)) return false;
            return length <= 1 || ProjectileRuntime::WallDistance(player, from, delta / length, length) >= length;
        }

        std::optional<Point> Corridor(Player* player, Point from, Point dir, float travel)
        {
            if (!player || !player->GetParentCell() || !player->GetParentCell()->GetbhkWorld() ||
                !std::isfinite(travel) || !(travel > 0) || !std::isfinite(dir.Length())) return {};
            const Point side{ -dir.y, dir.x, 0 };
            const float height = std::max(140.0f, player->GetHeight() + 8.0f);
            if (!std::isfinite(height) || height > 240 || travel < ProjectileGeometry::kShortestDash || travel > 2400) return {};
            const auto dest = from + dir * travel;
            float prev = from.z;
            const auto steps = static_cast<unsigned>(std::ceil(travel / 32.0f));
            for (unsigned i = 1; i <= steps; ++i) {
                const auto sample = from + dir * (travel * static_cast<float>(i) / static_cast<float>(steps));
                const float z = ProjectileRuntime::GroundZ(player, sample);
                if (!Sword::Walkable(z, from.z, prev)) return {};
                prev = z;
            }
            Point landing{ dest.x, dest.y, prev + 2 };
            if (!ProjectileRuntime::CanLand(player, landing)) return {};
            for (float width : { -30.0f, 0.0f, 30.0f }) {
                const auto shoulder = side * width;
                for (float h : { 12.0f, 65.0f, height }) {
                    const auto offset = shoulder + Point{ 0, 0, h };
                    if (!Clear(player, from + offset, landing + offset)) return {};
                }
                const auto foot = landing + shoulder + Point{ 0, 0, 6 };
                if (!Clear(player, foot, foot + Point{ 0, 0, height })) return {};
            }
            return landing;
        }

        // Stay in the current space. Exterior cells share one, so an enemy across a cell
        // border is reachable. Check a continuous corridor at foot, torso and head
        // height, then the centre and eight edges of the landing footprint. A ray miss
        // below the route is never a fallback to the target's Z coordinate.
        std::optional<Point> Landing(Player* player, Actor* target, Delivery delivery)
        {
            if (!Eligible(player, target, delivery) || !player->GetParentCell() || FieldScene::World(player) != FieldScene::World(target) ||
                !player->GetParentCell()->GetbhkWorld()) return {};
            auto from = player->GetPosition();
            const auto at = target->GetPosition();
            Point delta{ at.x - from.x, at.y - from.y, 0 };
            const float distance = delta.Length();
            if (!std::isfinite(distance) || std::abs(at.z - from.z) > 40 ||
                !Clear(player, ProjectileGeometry::ActorAimCenter(player), ProjectileGeometry::ActorAimCenter(target))) return {};
            if (distance <= 165) return from;  // Already in reach. Do not move the player for a stationary combo.
            const float travel = ProjectileGeometry::ApproachDistance(from, target, distance);
            if (travel < ProjectileGeometry::kShortestDash) return from;
            return Corridor(player, from, delta / distance, travel);
        }

        // 내장 적출의 연타는 벨 때마다 자리를 옮긴다. 칼이 이미 닿는 적이라도 그 적을 스쳐 지나 뒤쪽에 서고,
        // 뒤가 막혔으면 옆자리를 찾는다. 설 곳이 없을 때만 다가서거나 제자리에서 벤다.
        std::optional<Point> Beside(Player* player, Actor* target, unsigned strikes)
        {
            const auto reach = Landing(player, target, Delivery::Pursuit);
            if (!reach) return {};
            const auto from = player->GetPosition();
            const auto at = target->GetPosition();
            const float ahead = std::hypot(at.x - from.x, at.y - from.y) > 1.0f ?
                std::atan2(at.y - from.y, at.x - from.x) : std::atan2(std::cos(player->GetAngleZ()), std::sin(player->GetAngleZ()));
            const float hand = strikes % 2 ? 1.0f : -1.0f;
            for (const float turn : { 0.4f, -0.4f, 1.1f, -1.1f, 1.8f, -1.8f }) {
                const Point out{ std::cos(ahead + turn * hand), std::sin(ahead + turn * hand), 0 };
                float gap = 96.0f;
                while (gap < 150.0f && ProjectileGeometry::DistanceToBody(at + out * gap, target) < Core::kTotemRadius + 8.0f) gap += 9.0f;
                Point way = at + out * gap - from;
                way.z = 0;
                const float travel = way.Length();
                if (travel < ProjectileGeometry::kShortestDash) continue;
                const auto spot = Corridor(player, from, way / travel, travel);
                if (spot && std::abs(spot->z - at.z) <= 40.0f && spot->GetDistance(at) <= 160.0f &&
                    Clear(player, *spot + Point{ 0, 0, 65 }, ProjectileGeometry::ActorAimCenter(target))) return spot;
            }
            return reach;
        }

        // Follow the normal computed attack path for derived hits. Their damage already
        // includes the gem's primary multiplier, equipment, conversions and supports.
        // Do not send them back through the graph or charge the player again.
        bool Hit(const Cast& cast, Player* player, Actor* target, double factor, Delivery delivery, bool other = false)
        {
            if (!Current(cast, player) || !Eligible(player, target, delivery)) return false;
            const auto& skill = cast.Skill();
            const auto& stats = *cast.snapshot;
            auto [damage, conditions, gain] = skill.AttackDamage(cast.Boosted(), cast.avatarFire);
            gain.Apply(cast.bonus, damage, conditions, skill.dealNoElemental, skill.dealNoChaos);
            static thread_local std::mt19937 rng{ std::random_device{}() };
            std::uniform_real_distribution<double> unit(0, 1);
            const auto forced = CombatHooks::GetTestCritOverride();
            const bool critical = forced == 1 || (forced < 0 && !stats.resoluteTechnique && unit(rng) * 100 < skill.EffectiveCritChancePct());
            if (Core::HasRandomElementExtra(damage) || Core::HasRandomElementExtra(conditions.basis)) {
                const auto chosen = std::uniform_int_distribution<std::size_t>(0, 2)(rng);
                damage = Core::ResolveRandomElementExtra(damage, chosen);
                conditions.basis = Core::ResolveRandomElementExtra(conditions.basis, chosen);
            }
            const auto life = PassiveRuntime::TargetLife(target, conditions.NeedsOpening(critical ? skill.targetCritical.openingPct : 0.0));
            const double crit = critical ? std::max(1.0, skill.critMultiplierPct / 100) : 1.0;
            std::shared_ptr<Sword::EchoBasis> repeat;
            if (cast.ancestral && delivery == Delivery::Direct && skill.gemId == Sword::kEngage) {
                repeat = std::make_shared<Sword::EchoBasis>();
                repeat->beforeTarget = damage;
                repeat->conditions = conditions;
                if (critical) repeat->critical = skill.targetCritical;
                repeat->support = skill.supportDamage;
                repeat->rolls.emplace();
                repeat->hitScale = repeat->ailmentScale = factor * crit;
                repeat->checkParry = true;
            }
            Core::DamagePacket ailments;
            (void)ResolveTargetAilmentHit(target, damage, conditions, ailments,
                critical ? skill.targetCritical : Core::TargetCriticalBonus{}, &life);
            const double metres = player->GetPosition().GetDistance(target->GetPosition()) / (10 * kScale);
            skill.supportDamage.ApplyCloseCombat(metres, damage, ailments);
            factor *= ParryFactor(target->GetFormID(), HeldBlade(player, cast.left)) * crit;
            for (std::size_t i = 0; i < damage.byType.size(); ++i) {
                const auto roll = forced >= 0 ? 0.5 : unit(rng);
                if (repeat) (*repeat->rolls)[i] = roll;
                for (auto* packet : { &damage, &ailments }) {
                    auto& range = packet->byType[i];
                    const auto value = std::max(0.0, std::lerp(range.min, range.max, roll)) * factor;
                    range = { value, value };
                }
            }
            const double poe = damage.TotalAverage();
            const double amount = Core::ConvertOffenseHit(poe, stats.exileLevel, *g_pack, *g_config);
            if (!(poe > 0 && amount > 0 && std::isfinite(amount))) return false;
            const auto strongest = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
            const auto type = static_cast<Core::DamageType>(strongest - damage.byType.begin());
            const auto* penetration = skill.elementalPenetration ? &skill.penetrationPct : nullptr;
            double dealt{}, physical{};
            if (delivery == Delivery::Pursuit && !Pursuing(cast)) return false;
            if (!SkillExecution::DealDirectSkillDamage(target, amount, type, Sword::Direct(delivery), false, false,
                    Core::PhysicalDamageFraction(damage), &damage, penetration, &stats, delivery != Delivery::Area, &dealt,
                    delivery == Delivery::Area ? SkillExecution::Origin::SecondaryAttack : SkillExecution::Blow(cast.left != other),
                    std::nullopt, &physical) ||
                cast.generation != CombatHooks::CombatGeneration()) return false;
            if (delivery != Delivery::Area) RallyRuntime::OnMeleeHit(target, cast.bonus, true);
            PassiveRuntime::RecordHit({ target, critical, true, &stats, cast.generation,
                Core::IsOpening(life) ? conditions.openingLife : 0.0 });
            Core::SkillAilmentModifiers mods;
            mods.hand = (cast.left != other) ? Core::AttackHand::Off : Core::AttackHand::Main;
            const auto& local = stats.weaponLocal[static_cast<std::size_t>(mods.hand)];
            mods.weaponArmourBreak = local.flatArmourBreak;
            mods.weaponSunderChancePct = local.sunderChancePct;
            if (mods.hand == Core::AttackHand::Off) mods.offHandMace = false;
            mods.rageMeleeHit = true;
            mods.rageSupport = skill.supportDamage.rageMeleeHit;
            mods.twoHandMelee = stats.twoHandMelee;
            mods.poisonChancePct = skill.supportPoisonChancePct;
            mods.heavyStunCharges = skill.supportHeavyStunCharges;
            mods.cannotPoison = skill.dealNoChaos;
            mods.damageDealtPoe = dealt * poe / amount;
            // A pursuit may share the latest swing revision. Only Engage's opposite hand
            // can complete a missed initial thrust for an ancestral repeat.
            const auto thrust = delivery == Delivery::Direct && skill.gemId == Sword::kEngage ? cast.serial : 0;
            Actions::DerivedContact(target, cast.generation, amount, damage, critical, delivery != Delivery::Area,
                thrust, &mods, std::move(repeat));
            PassiveRuntime::Record(Core::PassiveCondition::MeleeHit, cast.generation);
            PassiveRuntime::RecordAttackRecovery(stats, mods.hand, physical * poe / amount, cast.generation);
            (void)AilmentRuntime::ApplyPlayerHitAilments(target, ailments, critical,
                AilmentRuntime::HitKind::Attack, skill.igniteChancePct, stats.starforgeShock, 0, 0, 0,
                false, 0, mods, penetration, true, life, cast.generation);
            if (critical) {
                if (Core::HasElementalHitDamage(damage)) CombatHooks::NotifyPlayerElementalCrit();
                MetaRuntime::ReportCrit(target, poe, false);
            }
            return true;
        }

        void Area(const Cast& cast, Player* player, Point center, float radius, double factor, bool paired)
        {
            if (!Current(cast, player) || !player->GetParentCell()->GetbhkWorld()) return;
            const Point raised = center + Point{ 0, 0, 55 };
            for (const auto& actor : SkillExecution::CollectHostileTargets(player, center, radius)) {
                if (!Eligible(player, actor.get(), Delivery::Area) || !Clear(player, raised, ProjectileGeometry::ActorAimCenter(actor.get()))) continue;
                if (Hit(cast, player, actor.get(), factor, Delivery::Area) && paired)
                    Hit(cast, player, actor.get(), factor, Delivery::Area, true);
            }
        }

        void ResolveContact(const Contact& contact, Player* player)
        {
            const auto& cast = contact.cast;
            if (!Current(cast, player)) return;
            const auto target = contact.target.get();
            if (contact.secondHand) Hit(cast, player, target.get(), contact.secondHandFactor, Delivery::Direct, true);
            if (!Current(cast, player)) return;
            if (contact.knockback > 0 && Eligible(player, target.get(), Delivery::Direct) && !target->IsInRagdollState() &&
                !SkillExecution::IsBossOrDragon(target.get()) && target->GetPosition().GetDistance(contact.center) <= 100) {
                auto* process = target->GetActorRuntimeData().currentProcess;
                if (process) process->KnockExplosion(target.get(), contact.from,
                    static_cast<float>(Core::kGen1KnockbackBaseMagnitude * contact.knockback));
            }
            if (contact.explosion > 0) {
                const auto radius = static_cast<float>(contact.radius);
                ModelEffects::Play(ModelEffects::kEngageRiposte, contact.center, radius / ModelEffects::kModelRadius,
                    Core::kEngageRiposteSec, contact.center - contact.from);
                SoundEffects::Play(Core::SoundCue::EngageRiposte, contact.center);
                Area(cast, player, contact.center, radius, contact.explosion, false);
            }
        }

        // 원작에서는 이 연타에 죽은 적이 토막 난다. 스카이림의 몸은 목만 자를 수 있다.
        // 이름 있는 인물과 사람 모양이 아닌 적은 그대로 두고, 게임의 유혈 끄기 설정을 따른다.
        void Behead(Actor& victim)
        {
            const auto* base = victim.GetActorBase();
            if (!HitImpact::GoreAllowed() || !base || base->IsUnique() || victim.IsChild() ||
                !victim.HasKeywordString("ActorTypeNPC")) return;
            const auto* tasks = SKSE::GetTaskInterface();
            if (!tasks) return;
            // 죽음을 처리하는 도중에 몸을 바꾸지 않는다.
            tasks->AddTask([handle = victim.GetHandle()] {
                const auto body = handle.get();
                if (body && body->IsDead() && body->Is3DLoaded() && !body->IsInKillMove()) (void)body->Decapitate();
            });
        }

        // 연타로 죽은 적. 칼자국과 다르게 보여야 다음 적으로 넘어간 까닭을 안다.
        void ShowKill(const Point& at, const Point& blow)
        {
            ModelEffects::Play(ModelEffects::kEvisFinish, at + Point{ 0, 0, 78 }, 1.0f, Core::kEvisFinishSec, blow);
            SoundEffects::Play(Core::SoundCue::EvisFinish, at);
        }

        void ShowOpening(const Chain& chain, Player& player)
        {
            const auto from = player.GetPosition();
            const auto scale = std::min(1.5f, 1.0f + 0.08f * static_cast<float>(chain.charges));
            ModelEffects::Play(ModelEffects::kEvisOpen, from + Point{ 0, 0, ModelEffects::ChestHeight(player) }, scale,
                Core::kEvisOpenSec, chain.opening - from);
            ModelEffects::Play(ModelEffects::kEvisDust, from, 0.65f * scale, Core::kEvisDustSec, chain.opening - from);
            SoundEffects::Play(Core::SoundCue::EvisOpen, from);
            BodyLook::Wear(&player, BodyLook::Look::BladeDash, 0.12f);
            if (!chain.firstKilled) return;
            ShowKill(chain.opening, chain.opening - from);
            if (auto* victim = RE::TESForm::LookupByID<Actor>(chain.previous); victim && !chain.unique) Behead(*victim);
        }

        // 다음 적을 찾는 범위. 처치할 때마다 넓어지는 것이 보인다.
        void ShowZone(Chain& chain, const Point& at, float radius, double dt)
        {
            const bool first = !(chain.zoneRadius > 0);
            const auto part = first ? 1.0f : static_cast<float>(std::min(1.0, dt / 0.12));
            chain.zone = first ? at : chain.zone + (at - chain.zone) * part;
            chain.zoneRadius += (radius - chain.zoneRadius) * part;
            ModelEffects::Hold(ModelEffects::Owner::Cyclone, 0x45564953, ModelEffects::kEvisZone, chain.zone,
                chain.zoneRadius / ModelEffects::kModelRadius);
        }

        // 연타를 끝까지 한 뒤 칼을 거둔다. 도중에 끊긴 연타에는 넣지 않는다.
        void ShowEnding(Player& player)
        {
            const auto at = player.GetPosition();
            const auto yaw = player.GetAngleZ();
            ModelEffects::Play(ModelEffects::kEvisDust, at, player.GetScale(), Core::kEvisDustSec, { std::sin(yaw), std::cos(yaw), 0 });
            SoundEffects::Play(Core::SoundCue::EvisEnd, at);
            BodyLook::Wear(&player, BodyLook::Look::BladeEnd, 0.10f);
            SkillMotion::Play(Core::SkillMotion::Gird, 0.7, Core::kGirdDrawn);  // 검을 옆으로 뿌려 거둔다
        }

        bool Continue(Chain& chain, Player* player, double dt)
        {
            const auto& cast = chain.cast;
            auto& seq = chain.sequence;
            if (!Pursuing(cast) || !Current(cast, player) || !CanMove(player) || !seq.remaining ||
                chain.lastPosition.GetDistance(player->GetPosition()) > 140) return false;
            const auto from = player->GetPosition();
            const float radius = static_cast<float>(Core::PobCalcRadius(seq.Radius(), cast.AreaMod())) * kScale;
            const bool first = !(chain.zoneRadius > 0);
            ShowZone(chain, from, radius, dt);
            // 옮겨 갈 적이 없으면 연타가 바로 끝난다. 그때는 카메라를 건드리지 않는다.
            if (first) chain.travels = !SkillExecution::CollectHostileTargets(player, from, radius).empty();
            if (chain.travels) CameraHold::Keep(*player, radius, dt);
            if (!seq.Due(dt)) return true;
            auto targets = SkillExecution::CollectHostileTargets(player, from, radius);
            std::erase_if(targets, [&](const auto& t) {
                return !t || !std::isfinite(t->GetPosition().GetDistance(from));
            });
            std::ranges::sort(targets, {}, [&](const auto& t) {
                const auto cut = chain.cuts.find(t->GetFormID());
                return std::tuple{ cut == chain.cuts.end() ? 0u : cut->second, t->GetFormID() == chain.previous,
                    t->GetPosition().GetDistance(from) };
            });
            for (const auto& t : targets) {
                auto* actor = t.get();
                const auto point = Beside(player, actor, seq.strikes);
                if (!point || !Eligible(player, actor, Delivery::Pursuit) || !Current(cast, player)) continue;
                const auto rarity = Rarity(actor);
                const bool unique = SkillExecution::IsBossOrDragon(actor);
                const auto direction = actor->GetPosition() - *point;
                if (!Pursuing(cast)) return false;
                if (point->GetDistance(from) > 1.0f) {
                    player->SetPosition(*point, true);
                    if (!Current(cast, player) || point->GetDistance(player->GetPosition()) > 16 ||
                        !Eligible(player, actor, Delivery::Pursuit) ||
                        actor->GetPosition().GetDistance(player->GetPosition()) > 160) return false;
                }
                if (!Pursuing(cast)) return false;
                const bool leapt = point->GetDistance(from) > 1.0f;
                // 다음 타격 전에 몸이 적 앞에 서 있는 순간이 있어야 순간이동으로 보인다.
                if (leapt) {
                    SkillMotion::Trail(from, std::min(0.08, 0.45 * seq.interval));
                    BodyLook::Wear(player, BodyLook::Look::BladeDash, 0.05f);
                }
                // The strong attack that opened the chain may still have its second blade to land.
                SkillMotion::Strike(seq.interval, direction, seq.strikes > 1);
                chain.lastPosition = player->GetPosition();
                chain.previous = actor->GetFormID();
                ++chain.cuts[chain.previous];
                const double scale = seq.NextDamage();
                if (!Hit(cast, player, actor, scale, Delivery::Pursuit)) return false;
                if (cast.otherSword && !actor->IsDead()) Hit(cast, player, actor, scale, Delivery::Pursuit, true);
                seq.Strike();
                const bool killed = actor->IsDead();
                if (killed) seq.Kill(rarity, unique);
                // Every cut leans another way, so that a flurry does not read as one repeated mark.
                constexpr std::array kTilts{ 0.55f, -0.75f, 0.15f, -0.40f, 0.95f, -0.20f };
                const float tilt = kTilts[seq.strikes % kTilts.size()];
                const float flat = std::max(1.0f, std::hypot(direction.x, direction.y));
                ModelEffects::Play(ModelEffects::kEviscerate, chain.lastPosition + Point{ 0, 0, ModelEffects::ChestHeight(*player) },
                    1.0f, Core::kEviscerateSec, direction,
                    { direction.y / flat * std::sin(tilt), -direction.x / flat * std::sin(tilt), std::cos(tilt) });
                SoundEffects::Play(Core::SoundCue::Eviscerate, chain.lastPosition);
                if (leapt) {
                    const Point chest{ 0, 0, ModelEffects::ChestHeight(*player) };
                    ModelEffects::PlayAlong(ModelEffects::kEvisDash, from + chest, chain.lastPosition + chest, 200.0f,
                        Core::kEvisDashSec, 0.0f);
                    ModelEffects::Play(ModelEffects::kEvisStep, from, player->GetScale(), Core::kEvisStepSec, chain.lastPosition - from);
                }
                if (killed) {
                    ShowKill(actor->GetPosition(), direction);
                    if (!unique) Behead(*actor);
                }
                return seq.remaining != 0;
            }
            return false;
        }

        std::optional<Sword::Sandblast> ReadStorm(const Stats& stats, std::uint8_t index)
        {
            const auto& skill = stats.slotStats[index];
            const auto state = SaveLoad::GetStateCopy();
            const auto* def = Definition(state.slots[index], stats, index);
            if (!def || skill.gemId != Sword::kSandblast || !(skill.baseHitDamage.TotalAverage() > 0)) return {};
            return Sword::Sandblast::Read(*def, skill.level, skill.areaOfEffectMod,
                stats.skillDurationMultiplier * skill.supportDamage.durationMult);
        }

        void Pulse(Storm& storm, Player* player, const Sword::Sandblast& values, unsigned pulses)
        {
            const auto& cast = storm.cast;
            const auto at = player->GetPosition();
            const auto radius = static_cast<float>(values.disk.RadiusSkyrim(values.disk.elapsedMs));
            if (!(radius > 0) || !std::isfinite(radius)) return;
            ModelEffects::Hold(ModelEffects::Owner::Cyclone, 0x53414E44, ModelEffects::kSandDisc,
                at, radius / ModelEffects::kModelRadius);
            SoundEffects::Hold(Core::SoundCue::SandLoop, at);
            for (unsigned i = 0; i < pulses; ++i)
                Area(cast, player, at, radius, values.disk.attackMultiplier, cast.otherSword != 0);
        }
    }

    void Initialize(const Core::DataPack* pack, Core::StatEngine* engine, const Core::Config* config)
    {
        Reset();
        g_pack = pack;
        g_engine = engine;
        g_config = config;
        Actions::Initialize(pack, engine, config);
        g_glory = {};
        if (pack && pack->Generation() == 1) {
            if (const auto* def = pack->FindGem(std::string(Sword::kSandblast), 1))
                for (const auto& [level, row] : def->levels)
                    if (level < g_glory.size()) g_glory[level] = Sword::Sandblast::Read(*def, level, 1, 1);
        }
    }

    std::uint64_t LastStrikeForTest()
    {
        std::scoped_lock lock(g_mutex);
        return g_lastStrike;
    }

    void Reset()
    {
        std::scoped_lock lock(g_mutex);
        ClearLocked(0);
    }

    double StormSeconds(std::uint64_t instance)
    {
        std::scoped_lock lock(g_mutex);
        if (!g_storm || !instance || g_storm->cast.generation != CombatHooks::CombatGeneration() ||
            g_storm->cast.Skill().gemInstanceId != instance) return 0.0;
        const auto& disk = g_storm->vortex.disk;
        return std::max(0.0, disk.durationMs - disk.elapsedMs) / 1000.0;
    }

    bool BlocksFrenzy(Epoch generation) noexcept
    {
        return g_flickering.load() && g_epoch.load() == generation;
    }

    void OnAttackStart(bool power, bool leftHand, bool enginePair, Epoch generation,
        Core::WeaponClassification weapon, ID weaponForm)
    {
        if (!Active(generation)) return;
        Sword::SwingHistory::Ticket start;
        {
            std::scoped_lock lock(g_mutex);
            if (generation != CombatHooks::CombatGeneration()) return;
            if (g_epoch.load() != generation) ClearLocked(generation);
            start = g_swings.Begin(leftHand, power, enginePair);
            Actions::BeginSwing(leftHand, power, enginePair);
            CancelChain();
        }
        // This graph callback can run off-thread. Use the caller's weapon snapshot,
        // then require the same hand and form at the real native contact.
        const Sword::Blade blade{ weapon, weaponForm };
        if (!blade.Valid()) return;
        const auto stats = g_engine->GetSnapshot();
        const auto id = power ? Sword::kEviscerate : Sword::kEngage;
        if (!stats || stats->gemGeneration != 1 ||
            !std::ranges::any_of(stats->slotStats, [&](const auto& s) { return s.gemId == id; })) return;
        const auto state = SaveLoad::GetStateCopy();
        const auto slot = Selected(state, power, weapon);
        if (!slot) return;
        std::scoped_lock lock(g_mutex);
        if (generation == g_epoch.load() && generation == CombatHooks::CombatGeneration())
            g_swings.Arm(start, state.slots[*slot].gem.instanceId, g_time, blade);
    }

    void OnBlock(Actor* attacker, const RE::HitData& hit, Epoch generation)
    {
        using F = RE::HitData::Flag;
        if (!MainThread() || !attacker || !Active(generation) || !hit.flags.any(F::kBlocked, F::kBlockWithWeapon) ||
            hit.flags.any(F::kBash, F::kPredictDamage, F::kExplosion) || hit.sourceRef.native_handle() ||
            (hit.weapon ? !hit.weapon->IsMelee() : !hit.flags.any(F::kMeleeAttack))) return;
        const auto stats = g_engine->GetSnapshot();
        if (!stats || stats->gemGeneration != 1 || !std::ranges::any_of(stats->slotStats,
                [](const auto& s) {
                    const auto kind = Sword::ActionOf(s.gemId);
                    return (s.gemId == Sword::kEngage || kind == Sword::Action::Gladiator ||
                        kind == Sword::Action::Bloodied) && Usable(s);
                })) return;
        auto* player = Player::GetSingleton();
        if (!Alive(player) || !Eligible(player, attacker, Delivery::Direct)) return;
        auto blade = HeldBlade(player, false);
        if (!blade.Valid()) blade = HeldBlade(player, true);
        if (!blade.Valid()) return;
        const auto state = SaveLoad::GetStateCopy();
        const auto index = Selected(state, false, blade.weapon);
        bool enabled = index && Definition(state.slots[*index], *stats, *index);
        for (std::uint8_t i = 0; !enabled && i < stats->slotStats.size(); ++i) {
            const auto action = Sword::ActionOf(stats->slotStats[i].gemId);
            if (action == Sword::Action::Bloodied || (action == Sword::Action::Gladiator &&
                    blade.PairedForm(HeldBlade(player, true))))
                enabled = Definition(state.slots[i], *stats, i) != nullptr;
        }
        if (!enabled) return;
        const auto id = attacker->GetFormID();
        std::scoped_lock lock(g_mutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        if (g_epoch.load() != generation) ClearLocked(generation);
        // 이미 표식이 있는 적을 다시 흘려보내면 시간만 늘린다. 소리는 표식이 새로 생길 때만 낸다.
        if (!g_parried.contains(id)) SoundEffects::Play(Core::SoundCue::ParryOpen, attacker->GetPosition());
        g_parried[id].Apply(g_time, blade);
    }

    void OnKill(std::uint32_t actorId, Epoch generation, Actor* actor)
    {
        if (actor && generation == CombatHooks::CombatGeneration()) Actions::Death(actor, generation);
        std::scoped_lock lock(g_mutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        g_parried.erase(actorId);
        if (g_chain && g_chain->checkFirst && g_chain->cast.generation == generation && g_chain->previous == actorId)
            g_chain->firstKilled = true;
    }

    double OnMeleeHit(Actor* target, const RE::HitData& hit, bool,
        Core::SkillAilmentModifiers& modifiers, NativeAttackRuntime::AttackLink& link,
        const Stats& stats, Epoch generation, const Core::WarcryEmpowerment& bonus)
    {
        using F = RE::HitData::Flag;
        if (!MainThread() || !Active(generation) || g_epoch.load() != generation || stats.gemGeneration != 1 ||
            !target || !hit.weapon ||
            hit.flags.any(F::kBash, F::kExplosion, F::kPredictDamage) || hit.sourceRef.native_handle() ||
            !hit.weapon->IsMelee() || !(hit.totalDamage > 0) || !std::isfinite(hit.totalDamage)) return 1;
        const bool left = hit.flags.any(F::kLeftHand);
        const bool power = hit.flags.any(F::kPowerAttack);
        std::optional<Sword::SwingHistory::Ticket> swing;
        bool anyParry{}, pairArmed{};
        {
            std::scoped_lock lock(g_mutex);
            swing = g_swings.Pending(left, power, g_time);
            anyParry = !g_parried.empty();
            if (!swing) {
                const auto other = g_swings.Pending(!left, power, g_time);
                pairArmed = other && other->enginePair;
            }
        }
        if (!link.hitOrder.Tracked())
            link.hitOrder = Actions::HitOrder(left, power, swing.has_value() || pairArmed, stats);
        if (!anyParry && !swing) return 1;
        auto* player = Player::GetSingleton();
        if (!Alive(player) || player->GetEquippedObject(left) != hit.weapon) return 1;
        const auto blade = HeldBlade(player, left);
        if (!blade.Valid() || blade.form != hit.weapon->GetFormID() || !Eligible(player, target, Delivery::Direct)) return 1;
        const auto id = target->GetFormID();
        const double parry = ParryFactor(id, blade);
        if (!swing || link.connected || CycloneRuntime::IsActive() || (power && !CanMove(player))) return parry;
        const char* event = hit.attackData ? hit.attackData->event.c_str() : nullptr;
        const bool dualHit = event && std::string_view(event).contains("DualWield");
        if (left && dualHit) return parry;
        const auto serial = swing->revision;
        const auto state = SaveLoad::GetStateCopy();
        const auto index = Selected(state, power, blade.weapon);
        if (!index) return parry;
        const auto& slot = state.slots[*index];
        const auto& skill = stats.slotStats[*index];
        const auto* def = Definition(slot, stats, *index);
        if (!def || !(skill.baseHitDamage.TotalAverage() > 0)) return parry;
        const Cast cast{ g_engine->GetSnapshot(), generation, MapDeviceRuntime::GetActiveRunId(), Place(player),
            blade.form, *index, left, blade.PairedForm(HeldBlade(player, !left)), EquipmentSync::GetCurrentHandKeys(),
            bonus, serial, false, RallyRuntime::AncestralActive(generation) };
        if (cast.snapshot.get() != &stats || !Current(cast, player)) return parry;
        {
            std::scoped_lock lock(g_mutex);
            if (!SameSwingLocked(generation, serial) ||
                !g_swings.Try(*swing, skill.gemInstanceId, g_time, blade)) return parry;
        }
        auto* av = player->AsActorValueOwner();
        if (!av) return parry;
        const auto cost = Core::ComputeSkillResourceCost(skill, stats, CombatHooks::GetBaseSkyrimMaxMagicka(player),
            av->GetPermanentActorValue(RE::ActorValue::kHealth));
        if (!cost.CanPayMagicka(CombatHooks::SpendableMagicka(*av)) ||
            !cost.CanPayHealth(av->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(stats, player))) return parry;

        double attack{};
        Contact contact{ cast, target->GetHandle(), target->GetPosition(), player->GetPosition() };
        // Only the native first hit can already include both hands. Follow-up
        // strikes are ours and still use the equipped pair.
        contact.secondHand = swing->AddOtherBlade(cast.otherSword, dualHit);
        contact.order = link.hitOrder;
        if (power) {
            const auto data = Sword::Eviscerate::Read(*def, skill.level);
            const double rate = skill.attackSpeedMult * hit.weapon->GetSpeed();
            auto chain = std::make_shared<Chain>();
            if (!data || !chain->sequence.Start(*data, data->minimum, rate) ||
                !Landing(player, target, Delivery::Direct)) return parry;
            chain->cast = cast;
            chain->order = contact.order;
            chain->previous = id;
            chain->cuts[id] = 1;
            chain->rarity = Rarity(target);
            chain->unique = SkillExecution::IsBossOrDragon(target);
            chain->lastPosition = contact.from;
            if (!Current(cast, player) || !CanMove(player) || !Eligible(player, target, Delivery::Direct)) return parry;
            // Commit the spend and publish together. ConsumeSwordFrenzy only updates
            // history under historyMutex. Its reverse check (BlocksFrenzy) is atomic.
            std::scoped_lock lock(g_mutex);
            if (!SameSwingLocked(generation, serial) || !g_swings.CanCommit(*swing)) return parry;
            const unsigned charges = PassiveRuntime::ConsumeSwordFrenzy(stats, generation);
            if (!chain->sequence.Start(*data, charges, rate) || !SameSwingLocked(generation, serial) ||
                !g_swings.Commit(*swing)) return parry;
            attack = data->attack;
            g_lastStrike = skill.gemInstanceId;
            chain->charges = charges;
            chain->opening = contact.center;
            g_chain = std::move(chain);
            g_flickering.store(true);
            if (contact.secondHand) g_contacts.push_back(contact);
        } else {
            const auto data = Sword::Engage::Read(*def, skill.level);
            if (!data) return parry;
            contact.secondHandFactor = cast.otherSword ? data->dualDamage : 1.0;
            contact.knockback = data->push * (cast.otherSword ? data->dualPush : 1.0);
            attack = data->attack * contact.secondHandFactor;
            {
                std::scoped_lock lock(g_mutex);
                if (!SameSwingLocked(generation, serial) || !g_swings.Commit(*swing)) return parry;
                CancelChain();  // A previous power hit could have arrived after this strike began.
                g_lastStrike = skill.gemInstanceId;
                modifiers.stunBuildupMorePct = data->stunMore;
                const auto found = g_parried.find(id);
                if (found != g_parried.end() && found->second.Consume(g_time, blade)) {
                    contact.explosion = data->explosion / data->attack;
                }
            }
            // Only a committed swing can spend the boost. Keep SpiritRuntime's
            // mutex outside g_mutex, then publish both hands with one decision.
            contact.cast.ancestral = Actions::Strike(*index, left, power, serial, id, generation, bonus, parry > 1);
            contact.radius = Core::PobCalcRadius(data->radius, contact.cast.AreaMod()) * kScale;
            {
                std::scoped_lock lock(g_mutex);
                if (generation == g_epoch.load() && generation == CombatHooks::CombatGeneration())
                    g_contacts.push_back(contact);
            }
            if (contact.explosion > 0)
                PassiveRuntime::GainCharge(stats, Core::ChargeKind::Frenzy, data->charges, generation);
        }
        Pay(av, player, stats, cost);
        // Keep the conditional power identified for Echoing Strikes, even
        // though the conditional skill cannot spend an ancestral echo.
        if (power) (void)Actions::Strike(*index, left, power, serial, id, generation, bonus, parry > 1);
        Core::NativeAttackAugmentStats aug;
        aug.supportDamage = skill.supportDamage;
        aug.attackSpeedMult = std::max(0.1, 1.0 + skill.supportDamage.attackSpeedIncPct / 100);
        Core::ApplyLinkedAttackBonuses(aug, slot, *g_pack, stats, true, left);
        link.connected = true;
        link.slam = !power;  // Area damage on Engage only. Eviscerate's area is the target search.
        link.supportDamage = aug.supportDamage;
        link.nativeAncestralFire = cast.avatarFire;
        if (contact.cast.Boosted())
            link.supportDamage.linkedDamageIncPct += stats.passiveAilments.weaponNodes.ancestralDamagePct;
        link.physicalDamageMult = skill.swordPhysicalMult;
        link.noElemental = skill.dealNoElemental;
        link.noChaos = skill.dealNoChaos;
        link.penetrationPct = skill.penetrationPct;
        modifiers.poisonChancePct = skill.supportPoisonChancePct;
        modifiers.cannotPoison = skill.dealNoChaos;
        modifiers.heavyStunCharges = skill.supportHeavyStunCharges;
        modifiers.rageSupport = skill.supportDamage.rageMeleeHit;
        return parry * attack * skill.swordHitMult * (power ? 1.0 : skill.swordSpeedMult * aug.attackSpeedMult);
    }

    void OnHit(const PassiveRuntime::HitReport& hit)
    {
        if (!hit.attack || !hit.target || !hit.stats || hit.stats->gemGeneration != 1 || !Active(hit.generation)) return;
        const auto current = g_engine->GetSnapshot();
        if (!current || current->gemGeneration != 1) return;
        for (const auto& skill : current->slotStats) {
            if (skill.gemId != Sword::kSandblast || skill.gloryCost <= 0 || !Usable(skill)) continue;
            const auto id = hit.target->GetFormID();
            if (!SkillExecution::WasHostileOnFirstHit(id)) return;
            // Quality changes the disk duration only, not the Glory per hit.
            if (skill.level >= g_glory.size()) continue;
            const auto& data = g_glory[skill.level];
            if (!data || data->cost != skill.gloryCost) continue;
            const double gain = data->Glory(Rarity(hit.target), SkillExecution::IsBossOrDragon(hit.target));
            PassiveRuntime::GainGlory(*current, gain, hit.generation, skill.gemInstanceId, id, Core::GlorySource::Skill, hit.stats);
        }
    }

    bool AttachDisk(double radiusPoe, Epoch generation)
    {
        std::scoped_lock lock(g_mutex);
        if (!g_storm || g_storm->cast.generation != generation || generation != CombatHooks::CombatGeneration() ||
            g_storm->vortex.disk.Expired() || !(radiusPoe > 0) || !std::isfinite(radiusPoe)) return false;
        // At the cap the extra disk cannot be absorbed. Leave its independent trigger intact.
        return g_storm->vortex.Extend(radiusPoe);
    }

    bool Actions::Guarded(ID target, Epoch generation, bool consume, bool left)
    {
        if (!MainThread() || generation != CombatHooks::CombatGeneration()) return false;
        const auto blade = HeldBlade(Player::GetSingleton(), left);
        std::scoped_lock lock(g_mutex);
        const auto it = g_parried.find(target);
        if (g_epoch.load() != generation || it == g_parried.end()) return false;
        return consume ? it->second.Consume(g_time, blade) : it->second.Multiplier(g_time, blade) > 1.0;
    }

    bool Actions::PendingPairedEngage(Epoch generation)
    {
        std::scoped_lock lock(g_mutex);
        if (g_epoch.load() != generation || generation != CombatHooks::CombatGeneration()) return false;
        const auto pending = g_swings.Pending(false, false, g_time);
        return pending && pending->enginePair;
    }

    bool Actions::MayMove(bool allowBlock)
    {
        auto* player = Player::GetSingleton();
        return MainThread() && Alive(player) && CanMove(player, allowBlock);
    }

    std::optional<Point> Actions::Route(Point from, Point direction, float travel)
    {
        return Corridor(Player::GetSingleton(), from, direction, travel);
    }

    std::optional<Point> Actions::Reach(Point from, Point direction, float travel)
    {
        for (const float share : { 1.0f, 0.8f, 0.6f, 0.4f }) {
            if (travel * share < ProjectileGeometry::kShortestDash) break;
            if (const auto to = Route(from, direction, travel * share)) return to;
        }
        return {};
    }

    void Actions::InterruptSequence(Epoch generation)
    {
        std::scoped_lock lock(g_mutex);
        if (generation != g_epoch.load() || generation != CombatHooks::CombatGeneration()) return;
        g_swings.Reset();
        CancelChain();
    }

    std::string WhyNotReady(std::uint8_t slot, const Stats& stats)
    {
        if (slot < stats.slotStats.size() && Sword::ActionOf(stats.slotStats[slot].gemId) != Sword::Action::None)
            return Actions::WhyNotReady(slot, stats);
        if (slot >= stats.slotStats.size() || !Active(CombatHooks::CombatGeneration()) || stats.gemGeneration != 1)
            return "SkyrimPoE: 지금은 모래돌풍을 쓸 수 없습니다.";
        const auto& skill = stats.slotStats[slot];
        if (skill.gemId != Sword::kSandblast || !Usable(skill) || !(skill.gloryCost > 0))
            return "SkyrimPoE: 모래돌풍의 사용 조건을 확인하세요.";
        auto* player = Player::GetSingleton();
        if (!Alive(player) || !HeldBlade(player, false).Valid()) return "SkyrimPoE: 검을 장착하세요.";
        if (!stats.AttackHandsReady(false, HeldBlade(player, false).PairedForm(HeldBlade(player, true)) != 0))
            return "SkyrimPoE: 장착한 검의 요구치를 확인하세요.";
        const double glory = PassiveRuntime::GloryForSkill(skill.gemInstanceId);
        if (glory < skill.gloryCost)
            return std::format("SkyrimPoE: 모래돌풍의 영광이 부족합니다 ({:.0f}/{:.0f}).", std::floor(glory), skill.gloryCost);
        return {};
    }

    std::string Use(std::uint8_t slot, const Stats& stats, const Point& origin, const Point& dir)
    {
        if (slot < stats.slotStats.size() && Sword::ActionOf(stats.slotStats[slot].gemId) != Sword::Action::None)
            return Actions::Use(slot, stats, origin, dir);
        if (auto why = WhyNotReady(slot, stats); !why.empty()) return why;
        const auto generation = CombatHooks::CombatGeneration();
        auto* player = Player::GetSingleton();
        auto data = ReadStorm(stats, slot);
        auto storm = std::make_shared<Storm>();
        auto& cast = storm->cast;
        const auto blade = HeldBlade(player, false);
        cast = { g_engine->GetSnapshot(), generation, MapDeviceRuntime::GetActiveRunId(), Place(player),
            blade.form, slot, false, blade.PairedForm(HeldBlade(player, true)), EquipmentSync::GetCurrentHandKeys(), {} };
        if (!data || cast.snapshot.get() != &stats || !blade.Valid() ||
            !Current(cast, player) || data->cost != cast.Skill().gloryCost) return "SkyrimPoE: 모래돌풍 준비가 바뀌었습니다.";
        // Sandblast is a conditional melee strike. Its paid disk captures
        // conversion once. Extending that disk cannot change its original attack.
        cast.avatarFire = RallyRuntime::AncestralActive(generation);
        data->disk.areaMultiplier = cast.AreaMod();
        storm->vortex = *data;
        const double radius = data->disk.RadiusSkyrim(0) / kScale;
        std::shared_ptr<Storm> previous;
        {
            std::scoped_lock lock(g_mutex);
            if (generation != CombatHooks::CombatGeneration()) return "SkyrimPoE: 모래돌풍 준비가 바뀌었습니다.";
            if (g_epoch.load() != generation) ClearLocked(generation);
            previous = g_storm;
        }
        const bool extend = previous && Current(previous->cast, player);
        {
            std::scoped_lock lock(g_mutex);
            if (g_storm != previous || generation != g_epoch.load() || generation != CombatHooks::CombatGeneration())
                return "SkyrimPoE: 모래돌풍 준비가 바뀌었습니다.";
            if (extend) {
                auto next = previous->vortex;
                if (!next.Extend(radius)) return "SkyrimPoE: 모래 원반을 더 연장할 수 없습니다.";
                // A second use can spend a retained balance, but cannot gain new Glory yet.
                if (!PassiveRuntime::SpendGlory(stats, cast.Skill().gemInstanceId, generation))
                    return "SkyrimPoE: 모래돌풍의 영광이 부족합니다.";
                previous->vortex = next;
            } else {
                EndStormLocked();
                if (!PassiveRuntime::SpendGlory(stats, cast.Skill().gemInstanceId, generation, true))
                    return "SkyrimPoE: 모래돌풍의 영광이 부족합니다.";
                cast.bonus = WarcryRuntime::TakeAttack(true, generation);
                g_storm = std::move(storm);
            }
        }
        ModelEffects::Play(ModelEffects::kSandBurst, player->GetPosition(),
            static_cast<float>(radius * kScale) / ModelEffects::kModelRadius, Core::kSandBurstSec);
        SoundEffects::Play(Core::SoundCue::SandBurst, player->GetPosition());
        return {};
    }

    void Tick(double dt)
    {
        g_thread.store(REX::W32::GetCurrentThreadId());
        if (!(dt > 0) || !std::isfinite(dt)) return;
        const auto generation = CombatHooks::CombatGeneration();
        auto* player = Player::GetSingleton();
        if (!Active(generation) || !Present(player)) {
            Reset();
            return;
        }
        // A finisher interrupts the original swing sequence. Persistent attack buffs
        // and a queued Herald burst for the victim still advance on their own clocks.
        const bool finishing = player->IsInKillMove();
        std::shared_ptr<Chain> chain;
        std::shared_ptr<Storm> storm;
        std::vector<Contact> contacts;
        std::vector<ID> parried;
        {
            std::scoped_lock lock(g_mutex);
            if (generation != CombatHooks::CombatGeneration()) return;
            if (g_epoch.load() != generation) ClearLocked(generation);
            if (finishing) ClearSwingStateLocked();
            g_time += dt;
            std::erase_if(g_parried, [](const auto& entry) { return !entry.second.Active(g_time); });
            parried.reserve(g_parried.size());
            for (const auto& entry : g_parried) parried.push_back(entry.first);
            // Keep only this swing's delayed effects here. Other contacts and
            // persistent buffs must still advance if the queue ran out of time.
            std::erase_if(g_contacts, [&](const Contact& contact) {
                if (!contact.order.Ready()) return false;
                contacts.push_back(contact);
                return true;
            });
            if (g_chain && g_chain->order.Ready()) chain = g_chain;
            storm = g_storm;
        }
        // 흘려보낸 적의 머리 위에 반격할 수 있다는 표식을 띄운다. 교전, 피 묻은 칼날, 검투사의 기량이 함께 쓴다.
        for (const auto id : parried)
            if (auto* actor = RE::TESForm::LookupByID<Actor>(id)) SkillCues::Mark(SkillCues::Sign::Parry, *actor);
        // Damage, death and graph events can synchronously re-enter this module.
        Actions::Tick(dt);
        for (const auto& contact : contacts) ResolveContact(contact, player);
        if (chain) {
            bool opened{};
            {
                std::scoped_lock lock(g_mutex);
                if (g_chain != chain || !SameSwingLocked(generation, chain->cast.serial)) chain.reset();
                else if (chain->checkFirst) {
                    if (chain->firstKilled) chain->sequence.Kill(chain->rarity, chain->unique);
                    chain->checkFirst = false;
                    opened = true;
                }
            }
            if (opened) ShowOpening(*chain, *player);
            if (chain && !Continue(*chain, player, dt)) {
                if (chain->sequence.strikes > 1 && Current(chain->cast, player) && CanMove(player)) ShowEnding(*player);
                std::scoped_lock lock(g_mutex);
                if (g_chain == chain) CancelChain();
            }
        }
        if (storm) {
            const bool active = Current(storm->cast, player);
            Sword::Sandblast values;
            unsigned pulses{};
            {
                std::scoped_lock lock(g_mutex);
                if (storm != g_storm) return;
                if (!active) {
                    EndStormLocked();
                    return;
                }
                pulses = storm->vortex.disk.Advance(dt).count;
                values = storm->vortex;
            }
            // The final batched hits still belong to the active disk.
            Pulse(*storm, player, values, pulses);
            if (values.disk.Expired()) {
                std::scoped_lock lock(g_mutex);
                if (g_storm == storm) EndStormLocked();
            }
        }
    }
}
