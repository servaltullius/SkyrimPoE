#include "PCH.h"
#include "runtime/TotemRuntime.h"
#include "core/DamageConversion.h"

#include "core/StatEngine.h"
#include "core/TotemCommands.h"
#include "core/TotemSave.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BowShotRuntime.h"
#include "runtime/ProxySpellRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/HitImpact.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModState.h"
#include "runtime/NativeSpellRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/TotemWorld.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <optional>
#include <random>
#include <utility>

namespace SkyrimPoE::Runtime::TotemRuntime
{
    namespace
    {
        using namespace Core;
        using Point = RE::NiPoint3;
        using ActorPtr = RE::NiPointer<RE::Actor>;
        using ID = RE::FormID;
        constexpr float kUnitsPerMetre = static_cast<float>(10.0 * Core::kPoe2ToSkyrimDistanceScale);
        struct Binding
        {
            std::uint64_t id{};
            ID actor{}, cell{};
        };
        struct Placement
        {
            TotemPlan plan;
            TotemPlacement request;
            ID cell{};
            double left{};
        };

        // All game calls (including retirement, spawning, AV changes and damage)
        // happen outside the state lock. Hooks can enter during those calls.
        std::mutex g_mutex;
        TotemState g_state;
        TotemPassives g_passives;
        TotemCommands g_commands;
        std::vector<Binding> g_bindings;
        std::uint64_t g_run{};
        struct Aim { Point origin, direction; std::uint8_t selected{}; };
        std::optional<Aim> g_requested;
        std::optional<Placement> g_placing;
        std::optional<TotemWorldSave> g_restore;
        double g_restoreElapsed{};
        std::uint64_t g_generation{};
        std::uint8_t g_selection{};
        double g_searchIn{};
        thread_local unsigned g_dealing{};

        struct TotemDamageScope
        {
            TotemDamageScope() { ++g_dealing; }
            ~TotemDamageScope() { --g_dealing; }
        };

        TotemPosition Pos(Point p) noexcept { return {p.x, p.y, p.z}; }
        Point World(TotemPosition p) noexcept { return {p.x, p.y, p.z}; }
        ID Cell(RE::Actor* actor)
        {
            auto* cell = actor ? actor->GetParentCell() : nullptr;
            if (!cell) return 0;
            if (cell->IsInteriorCell()) return cell->GetFormID();
            auto* world = actor->GetWorldspace();
            return world ? world->GetFormID() : 0;
        }
        double Budget(const StatSnapshot& stats)
        {
            const double auras = std::max(0.0, double(stats.reservedSpirit) - double(stats.totemReservedSpirit));
            return std::max(0.0, double(stats.maxSpirit) - auras);
        }

        double Roll()
        {
            thread_local std::mt19937 rng{std::random_device{}()};
            return std::uniform_real_distribution<double>(0.0, 100.0)(rng);
        }

        // Helpers ending in Locked must not call the game or enqueue work.
        Binding* LookupLocked(std::uint64_t id)
        {
            for (auto& b : g_bindings)
                if (b.id == id) return &b;
            return nullptr;
        }

        void ClearLocked()
        {
            g_state.Reset();
            g_passives = {};
            g_generation = 0;
            g_run = 0;
            g_placing.reset();
            g_requested.reset();
            g_bindings.clear();
            g_searchIn = 0;
            g_restoreElapsed = 0;
            g_commands.Reset();
        }

        // RetireById only enqueues a validated dynamic ID. Actual engine calls
        // occur in TotemWorld::Tick after both locks have been released.
        void DismissLocked()
        {
            for (const auto& b : g_bindings) if (b.actor) TotemWorld::RetireById(b.actor);
            if (g_restore) {
                for (auto id : g_restore->refs) if (id) TotemWorld::RetireById(id);
                for (auto id : g_restore->pending) TotemWorld::RetireById(id);
                g_restore.reset();
            }
            ClearLocked();
        }

        // A zero-life grace period keeps its slot at the saved position.
        void Cleanup()
        {
            std::lock_guard lock(g_mutex);
            std::erase_if(g_bindings, [&](Binding& b) {
                const auto* e = g_state.Find(b.id);
                if (b.actor && (!e || !e->Alive()))
                    TotemWorld::RetireById(std::exchange(b.actor, 0u));
                return e == nullptr;
            });
        }

        void SyncPower(RE::PlayerCharacter* player, bool enabled)
        {
            auto* power = TotemWorld::Power();
            if (!power || !player) return;
            const bool known = player->HasSpell(power);
            if (enabled && !known) player->AddSpell(power);
            if (!enabled && known) player->RemoveSpell(power);
        }

        bool Restore(const TotemWorldSave& data, RE::PlayerCharacter* player, const TotemPassives& p,
                     double budget, std::uint64_t generation, double elapsed, StatEngine& engine)
        {
            const auto cell = Cell(player);
            std::array<TotemReference, kMaxTotems> status{};
            std::array<ActorPtr, kMaxTotems> actors{};
            for (unsigned i = 0; i < data.state.count && i < kMaxTotems; ++i) {
                const auto& e = data.state.entries[i];
                if (!cell || cell != data.cells[i]) {
                    status[i] = TotemReference::Invalid;
                    continue;
                }
                if (!e.Alive()) continue;  // A zero-life grace period has no actor.
                auto& actor = actors[i];
                actor = TotemWorld::Rebind(data.refs[i]);
                auto* parent = actor ? actor->GetParentCell() : nullptr;
                if (!actor || !parent || !parent->IsAttached() || !Cell(actor.get())) {
                    status[i] = TotemReference::Loading;
                } else if (Cell(actor.get()) != cell || actor->IsDisabled() || actor->IsDead()) {
                    status[i] = TotemReference::Invalid;
                }
            }
            const auto plan = PlanTotemLoad(data, status, elapsed);
            if (plan.claims.restoring) {
                engine.SetTotemState(plan.claims);
                return false;
            }
            TotemState loaded;
            std::array<std::uint64_t, kMaxTotems> assigned{};
            const bool valid = loaded.Restore(plan.candidates, p, player->GetFormID(), budget, &assigned);
            std::vector<Binding> links;
            links.reserve(kMaxTotems);
            auto retire = data.refs;
            for (unsigned j = 0; valid && j < plan.candidates.count; ++j) {
                const auto* e = loaded.Find(assigned[j]);
                if (!e) continue;
                const auto i = plan.original[j];
                if (e->Alive() && !TotemWorld::Maintain(actors[i].get(), World(e->position))) {
                    loaded.Remove(e->id);
                    continue;
                }
                links.push_back({e->id, e->Alive() ? data.refs[i] : 0u, cell});
                retire[i] = 0;
            }
            std::lock_guard lock(g_mutex);
            if (g_generation != generation || !g_restore) return false;
            for (const auto id : data.pending) TotemWorld::RestorePending(id);
            for (const auto id : retire) if (id) TotemWorld::RetireById(id);
            if (valid) g_state = std::move(loaded);
            g_bindings = std::move(links);
            g_restore.reset();
            return true;
        }

        void Maintain(ID cell, std::uint64_t generation)
        {
            std::array<Binding, kMaxTotems> active{};
            std::size_t size{};
            {
                std::lock_guard lock(g_mutex);
                for (const auto b : g_bindings) if (size < active.size()) active[size++] = b;
            }
            for (std::size_t i = 0; i < size; ++i) {
                const auto b = active[i];
                Point point{};
                {
                    std::lock_guard lock(g_mutex);
                    if (g_generation != generation) return;
                    if (b.cell != cell) {
                        g_state.Remove(b.id);
                        continue;
                    }
                    const auto* e = g_state.Find(b.id);
                    if (!e || !e->Alive()) continue;
                    point = World(e->position);
                }
                auto actor = TotemWorld::Rebind(b.actor);
                if (actor && Cell(actor.get()) == cell && TotemWorld::Maintain(actor.get(), point)) continue;
                std::lock_guard lock(g_mutex);
                if (g_generation == generation) g_state.Remove(b.id);
            }
            Cleanup();
        }

        RE::TESObjectWEAP* EquippedWeapon(RE::PlayerCharacter* player)
        {
            for (bool left : {false, true}) {
                auto* item = player->GetEquippedObject(left);
                if (auto* weapon = item ? item->As<RE::TESObjectWEAP>() : nullptr) return weapon;
            }
            return nullptr;
        }

        struct DamageSource
        {
            double base{};
            DamageType type{DamageType::Physical};
            double critFactor{1.0};
            DamageTypeValues penetration{};
            NativeHitKind spellKind{};
        };

        // Reading a bound attack spell must never cast it through the player's
        // hands. Skip control-only effects, persistent fields and concentration.
        std::optional<DamageSource> BoundDamage(RE::SpellItem* spell, bool roll)
        {
            const auto binding = NativeSpellRuntime::FindBoundSpell(spell);
            if (!binding || !binding->aug.valid || !binding->desc.hasDamage || !binding->desc.isRepeatable ||
                binding->desc.hasCloak || binding->desc.hasHazard || binding->desc.delivery == NativeDelivery::Self)
                return std::nullopt;
            double magnitude{};
            for (const auto* effect : spell->effects) {
                auto* base = effect ? effect->baseEffect : nullptr;
                if (base && base->IsDetrimental() && base->data.primaryAV == RE::ActorValue::kHealth &&
                    effect->GetDuration() == 0)
                    magnitude += std::abs(effect->GetMagnitude());
            }
            const auto& aug = binding->aug;
            const auto& desc = binding->desc;
            magnitude *= aug.damageMult;
            if (!std::isfinite(magnitude) || magnitude <= 0.0) return std::nullopt;
            const auto type = desc.isFire ? DamageType::Fire : desc.isCold ? DamageType::Cold :
                desc.isLightning ? DamageType::Lightning : desc.isChaos ? DamageType::Chaos : DamageType::Physical;
            const bool critical = roll && !aug.cannotCrit && Roll() < aug.critChancePct;
            return DamageSource{magnitude, type, critical ? 1.0 + aug.critDamageBonusPct / 100.0 : 1.0, aug.penetrationPct, aug.hitKind};
        }

        ID EquippedSpell(RE::PlayerCharacter* player)
        {
            for (bool left : {false, true}) {
                auto* item = player->GetEquippedObject(left);
                auto* spell = item ? item->As<RE::SpellItem>() : nullptr;
                if (spell && BoundDamage(spell, false)) return spell->GetFormID();
            }
            return 0;
        }

        // Preserve the installed skill source even if the player changes weapons.
        // An unarmed placement uses the power as a stable, resolvable fallback.
        void Resources(TotemPlacement& req, RE::PlayerCharacter* player,
                       const StatSnapshot& stats, std::uint64_t generation)
        {
            const auto charges = PassiveRuntime::ReadTotemResources(generation);
            req.endurance = charges.endurance;
            req.power = charges.power;
            req.mana = CombatHooks::SpendableMagicka(*player->AsActorValueOwner());
            req.ownerMaxLife = player->GetActorValueMax(RE::ActorValue::kHealth);
            req.distanceMetres = player->GetPosition().GetDistance(World(req.position)) / kUnitsPerMetre;
            req.freeSpirit = Budget(stats);
        }

        // 까닭을 알리지 않으면 누른 것이 먹지 않은 것처럼 보인다. 알림도 게임 호출이라 상태 잠금 밖에서 부른다.
        void Refuse(std::string_view why)
        {
            SKSE::log::info("TotemRuntime: placement refused: {}", why);
            RE::SendHUDMessage::ShowHUDMessage(std::string(why).c_str());
        }

        constexpr std::string_view RefusalText(TotemRefusal why) noexcept
        {
            switch (why) {
            case TotemRefusal::Mana: return POE_MOD_TITLE ": 매지카가 부족합니다.";
            case TotemRefusal::Charges: return POE_MOD_TITLE ": 토템을 설치할 충전이 부족합니다.";
            case TotemRefusal::Spirit: return POE_MOD_TITLE ": 토템을 설치할 정신력이 부족합니다.";
            default: return POE_MOD_TITLE ": 지금은 토템을 설치할 수 없습니다.";
            }
        }

        void Request(Aim aim, RE::PlayerCharacter* player, const StatSnapshot& stats,
                     const TotemPassives& p, std::uint64_t generation)
        {
            auto* weapon = EquippedWeapon(player);
            const bool crossbow = weapon && weapon->IsCrossbow();
            const auto kind = aim.selected ? static_cast<TotemKind>(aim.selected - 1) :
                (crossbow ? TotemKind::Siege : TotemKind::Artillery);
            const auto cell = Cell(player);
            TotemPlacement req{};
            req.kind = kind;
            req.owner = player->GetFormID();
            req.source = kind == TotemKind::Spell ? EquippedSpell(player) :
                (weapon ? weapon->GetFormID() : TotemWorld::Power()->GetFormID());
            Point ground{};
            if (!cell) return;
            if (!req.source) return Refuse(POE_MOD_TITLE ": 주문 토템은 손에 든 단발 공격 주문을 연결해야 합니다.");
            if (!ProjectileRuntime::FindTotemGround(
                    aim.origin, aim.direction, static_cast<float>(p.PlacementRange() * kUnitsPerMetre), ground))
                return Refuse(std::format(POE_MOD_TITLE ": {:.0f}m 안의 평평한 땅을 겨누세요.", p.PlacementRange()));
            req.validGround = true;
            req.position = Pos(ground);
            Resources(req, player, stats, generation);
            TotemRefusal why{};
            {
                std::lock_guard lock(g_mutex);
                if (generation != g_generation || g_placing) return;
                req.freeSpirit = std::max(0.0, req.freeSpirit - g_state.ReservedSpirit());
                if (const auto plan = g_state.Prepare(p, req, &why))
                    g_placing = Placement{*plan, req, cell, plan->seconds};
            }
            if (why != TotemRefusal::None) Refuse(RefusalText(why));
        }

        void Complete(Placement placement, RE::PlayerCharacter* player,
                      const StatSnapshot& stats, const TotemPassives& p, std::uint64_t generation)
        {
            auto& req = placement.request;
            const auto& plan = placement.plan;
            ID replacing{};
            auto valid = [&]() {
                if (Cell(player) != placement.cell || player->IsDead() ||
                    (req.kind == TotemKind::Spell && EquippedSpell(player) != req.source)) return false;
                Resources(req, player, stats, generation);
                std::lock_guard lock(g_mutex);
                if (g_generation != generation) return false;
                req.freeSpirit = std::max(0.0, req.freeSpirit - g_state.ReservedSpirit());
                const auto active = g_state.Revalidate(plan.token, p, req);
                if (!active || !HasTotemSpace(g_state.Active(), req.position, active->replaceId)) return false;
                const auto* link = LookupLocked(active->replaceId);
                replacing = link ? link->actor : 0;
                return true;
            };
            auto cancel = [&]() {
                std::lock_guard lock(g_mutex);
                if (g_generation == generation) g_state.Cancel(plan.token);
            };
            const auto point = World(req.position);
            if (!valid()) {
                cancel();
                Refuse(POE_MOD_TITLE ": 다른 토템과 너무 가깝거나 설치하는 사이 조건이 바뀌었습니다.");
                return;
            }
            if (const auto why = ProjectileRuntime::TotemGroundProblem(player, point, replacing); !why.empty()) {
                cancel();
                Refuse(why);
                return;
            }
            auto actor = TotemWorld::Spawn(player, point);
            if (!actor || !valid()) {
                if (actor) TotemWorld::Retire(actor.get());
                cancel();
                return;
            }
            const auto form = actor->GetFormID();
            std::uint64_t placed{};
            {
                // The charge transaction only touches the passive resource ledger.
                // Recheck the plan after Spawn: the spawn callback may have caused a hit.
                std::lock_guard lock(g_mutex);
                if (g_generation == generation) {
                    const auto finalPlan = g_state.Revalidate(plan.token, p, req);
                    const bool pay = finalPlan && HasTotemSpace(g_state.Active(), req.position, finalPlan->replaceId) &&
                        ((!plan.endurance && !plan.power) || PassiveRuntime::SpendTotemCharges(
                            stats, plan.endurance, plan.power, generation));
                    placed = g_state.Commit(plan.token, p, req, pay);
                    if (placed) g_bindings.push_back({placed, form, placement.cell});
                }
            }
            if (!placed) {
                TotemWorld::Retire(actor.get());
                return;
            }
            if (plan.mana > 0.0)
                CombatHooks::SpendMagicka(*player->AsActorValueOwner(), plan.mana);
            if (p.rageOnPlace > 0) PassiveRuntime::GainRage(stats, p.rageOnPlace, generation);
            Cleanup();
        }

        std::optional<DamageSource> ShotDamage(const TotemShot& shot)
        {
            if (shot.kind == TotemKind::Spell)
                return BoundDamage(RE::TESForm::LookupByID<RE::SpellItem>(shot.source), true);
            auto* weapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(shot.source);
            const double raw = weapon ? std::max(1.0, static_cast<double>(weapon->GetAttackDamage())) : 10.0;
            auto type = DamageType::Physical;
            if (shot.kind == TotemKind::Effigy) type = DamageType::Chaos;
            if (shot.kind == TotemKind::Mortar) type = DamageType::Fire;
            const bool critical = !shot.damageOverTime && Roll() < 5.0;
            return DamageSource{raw, type, critical ? 2.0 + shot.critBonusIncPct / 100.0 : 1.0};
        }

        void Deal(RE::PlayerCharacter* player, RE::Actor* actor, RE::Actor* target,
                  const TotemShot& shot, const DamageSource& source, const StatSnapshot& stats,
                  std::uint64_t generation)
        {
            if (generation != CombatHooks::CombatGeneration()) return;
            const auto maxLife = std::max(0.0f, target->AsActorValueOwner()->GetPermanentActorValue(RE::ActorValue::kHealth));
            if (shot.damageOverTime && stats.passiveAilments.dealOnlyFire && source.type != DamageType::Fire) return;
            const auto factor = shot.damageOverTime ? shot.damageFactor : TotemShot::baseFactor;
            auto packet = NativeSpellBasePacket(source.type, source.base * factor * source.critFactor);
            if (!shot.damageOverTime) {
                auto kind = source.spellKind;
                kind.totemDamageIncPct = shot.increasedDamagePct;
                if (shot.kind != TotemKind::Spell) {
                    kind.attack = true;
                    kind.melee = IsMeleeTotem(shot.kind);
                    kind.projectile = IsBallista(shot.kind);
                    kind.area = shot.radiusMetres > 0;
                }
                TargetAilmentHitDamage conditional{};
                ApplyNativeHitBonuses(packet, stats, kind, !kind.attack && source.type == DamageType::Fire, false, conditional);
                if (HasRandomElementExtra(packet)) {
                    const auto element = static_cast<std::size_t>(Roll() * 0.03);
                    packet = ResolveRandomElementExtra(packet, element);
                    conditional.basis = ResolveRandomElementExtra(conditional.basis, element);
                }
                // Only the melee hit distance belongs to this totem. It does not
                // inherit the owner's direct-hit or opening-blow state.
                if (kind.melee) {
                    const auto distance = MeleeDistanceDamage::From(conditional);
                    (void)distance.Apply(packet, World(shot.origin).GetDistance(target->GetPosition()) / kUnitsPerMetre, false);
                }
            }
            const auto amount = packet.TotalAverage();
            if (!(amount > 0.0) || !std::isfinite(amount)) return;
            double dealt{};
            if (!SkillExecution::DealDirectSkillDamage(target, amount, source.type, false, false,
                    shot.damageOverTime, std::nullopt, &packet, &source.penetration, &stats, false,
                    &dealt, SkillExecution::Origin::Totem, std::nullopt, nullptr, actor)) return;
            if (!target->IsDead() && target->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth) > 0) {
                if (!shot.damageOverTime && dealt > 0)
                    AilmentRuntime::ApplyTotemBuildup(target, source.type, dealt, shot, stats, generation);
                return;
            }
            if (shot.explosionChancePct <= 0.0 || Roll() >= shot.explosionChancePct || maxLife <= 0.0) return;
            const auto point = target->GetPosition();
            const auto centre = point + Point{0, 0, 32};
            for (auto& nearby : SkillExecution::CollectHostileTargets(player, point, 4.0f * kUnitsPerMetre)) {
                auto* other = nearby.get();
                if (!other || other == target || TotemWorld::IsTotem(other)) continue;
                Point contact{};
                if (!ProjectileRuntime::HasTotemSight(centre, ProjectileRuntime::TotemAimPoint(other), other, contact))
                    continue;
                // No recursion, second explosion or player-on-kill events.
                (void)SkillExecution::DealDirectSkillDamage(other, maxLife * shot.explosionLifePct / 100.0,
                    DamageType::Fire, false, false, false, std::nullopt, nullptr, nullptr,
                    &stats, false, nullptr, SkillExecution::Origin::Totem, std::nullopt, nullptr, actor);
            }
        }

        struct AimResult
        {
            Point muzzle{}, impact{};
            ActorPtr target{};
        };

        std::optional<AimResult> AimShot(RE::PlayerCharacter* player, const TotemShot& shot,
                                         const TotemCommand* command)
        {
            const auto centre = World(shot.origin);
            const auto muzzle = centre + Point{0.0f, 0.0f, 44.0f};
            const auto range = static_cast<float>(shot.rangeMetres * kUnitsPerMetre);
            if (command) {
                auto from = World(command->origin);
                auto dir = World(command->direction);
                // Follow the actual release, not the camera direction one frame later.
                // A miss still fires. Don't lock onto an enemy beside the arrow.
                Point end{};
                auto target = ProjectileRuntime::TraceTotemShot(from, dir,
                    TotemTraceReach(Pos(from), Pos(muzzle), range), end);
                const auto diff = end - muzzle;
                if (diff.Length() > range) {
                    end = muzzle + diff * (range / diff.Length());
                    target.reset();
                }
                if (target && (TotemWorld::IsTotem(target.get()) ||
                    !SkillExecution::CanDamageTarget(player, target.get(), false))) target.reset();
                if (shot.kind == TotemKind::Shockwave)
                    return AimResult{muzzle, centre, {}};
                Point contact{};
                if (!ProjectileRuntime::HasTotemSight(muzzle, end, target.get(), contact)) {
                    target.reset();
                    end = contact;
                }
                return AimResult{muzzle, end, std::move(target)};
            }
            // Only an automatic shot needs to acquire a target.
            ActorPtr best{};
            Point end{};
            float nearest = range;
            for (auto& candidate : SkillExecution::CollectHostileTargets(player, centre, range)) {
                auto* target = candidate.get();
                if (!target || TotemWorld::IsTotem(target)) continue;
                const auto distance = centre.GetDistance(target->GetPosition());
                if (distance > nearest) continue;
                const auto aim = ProjectileRuntime::TotemAimPoint(target);
                Point contact{};
                if (!ProjectileRuntime::HasTotemSight(muzzle, aim, target, contact)) continue;
                nearest = distance;
                best = candidate;
                end = aim;
            }
            if (!best) return std::nullopt;
            if (shot.kind == TotemKind::Shockwave)
                return AimResult{muzzle, centre, {}};
            return AimResult{muzzle, end, std::move(best)};
        }

        void Shoot(RE::PlayerCharacter* player, const StatSnapshot& stats,
                   const TotemPassives& p,
                   std::uint64_t id, const TotemCommand* cmd, std::uint64_t generation)
        {
            const auto rage = PassiveRuntime::ReadTotemResources(generation).rage;
            const auto signal = cmd ? cmd->shot : 0;
            std::optional<TotemShot> shot;
            ID caster{};
            {
                std::lock_guard lock(g_mutex);
                if (g_generation != generation) return;
                shot = g_state.Preview(p, id, signal, rage);
                if (const auto* binding = LookupLocked(id)) caster = binding->actor;
            }
            if (!shot) return;
            auto actor = caster ? TotemWorld::Rebind(caster) : ActorPtr{};
            // The engine draws a new body a moment after it is placed. A shot fired before that seems to come from thin air.
            const bool shown = !actor || actor->Is3DLoaded();
            auto aim = shown ? AimShot(player, *shot, cmd) : std::nullopt;
            auto source = ShotDamage(*shot);
            {
                std::lock_guard lock(g_mutex);
                if (g_generation != generation) return;
                auto* binding = LookupLocked(id);
                if (!binding || binding->actor != caster) return;
                shot = g_state.Fire(p, id, signal, aim && source.has_value(), rage);
            }
            if (!aim || !source || !shot) return;

            TotemDamageScope scope;
            ProjectileRuntime::DrawTotemShot(aim->muzzle, aim->impact, shot->kind);
            auto damage = [&](RE::Actor* target) {
                if (!target || TotemWorld::IsTotem(target) ||
                    !SkillExecution::CanDamageTarget(player, target, false)) return;
                Deal(player, actor.get(), target, *shot, *source, stats, generation);
            };
            if (shot->radiusMetres <= 0.0) {
                std::optional<HitImpact::Contact> contact;
                if (aim->target) contact.emplace(*aim->target, aim->impact);
                damage(aim->target.get());
                return;
            }
            const float radius = static_cast<float>(shot->radiusMetres * kUnitsPerMetre);
            const auto origin = aim->impact + Point{0, 0, 16};
            for (auto& other : SkillExecution::CollectHostileTargets(player, aim->impact, radius)) {
                auto* target = other.get();
                if (!target) continue;
                Point contact{};
                if (ProjectileRuntime::HasTotemSight(origin, ProjectileRuntime::TotemAimPoint(target), target, contact))
                    damage(target);
            }
        }
    }

    bool IsTotem(RE::Actor* actor) noexcept { return TotemWorld::IsTotem(actor); }
    bool IsDealingDamage() noexcept { return g_dealing != 0; }

    std::uint8_t Selection() noexcept
    {
        std::lock_guard lock(g_mutex);
        return g_selection;
    }

    bool SetSelection(std::uint8_t value)
    {
        if (value > static_cast<unsigned>(TotemKind::Count)) return false;
        std::lock_guard lock(g_mutex);
        if (g_restore) return false;  // UiBridge checks the latest snapshot, including while paused.
        g_selection = value;
        return true;
    }

    bool Available(const StatSnapshot& stats) noexcept
    {
        const auto& p = stats.passiveAilments.totems;
        return stats.gemGeneration == 1 && stats.passiveAilments.choiceRules && p.enabled &&
            SaveLoad::WorldGemGeneration() == 1 && TotemWorld::Power() && TotemWorld::Base() &&
            ProxySpellRuntime::HooksInstalled() && CombatHooks::AreTotemHitHooksInstalled() &&
            (!p.manual || BowShotRuntime::HooksInstalled());
    }

    bool CanPlace() noexcept
    {
        std::lock_guard lock(g_mutex);
        return g_generation && g_passives.enabled && !g_requested && !g_placing && !g_restore &&
            TotemWorld::PendingCount() + kMaxTotems < kMaxPendingTotems;
    }

    void BeginPlacement(const Point& origin, const Point& direction)
    {
        std::lock_guard lock(g_mutex);
        if (g_generation && g_passives.enabled && !g_requested && !g_placing && !g_restore &&
            TotemWorld::PendingCount() + kMaxTotems < kMaxPendingTotems)
            g_requested = Aim{origin, direction, g_selection};
    }
    void OnDirectShot(std::uint64_t shotId, const Point& origin, const Point& direction) noexcept
    {
        if (IsDealingDamage()) return;
        std::lock_guard lock(g_mutex);
        if (g_generation && !g_restore)
            g_commands.Push(g_state, g_passives, shotId, Pos(origin), Pos(direction));
    }

    void Hit(RE::Actor* target, double damage, DamageType type, std::uint64_t generation)
    {
        if (!target || !(damage > 0.0) || !std::isfinite(damage)) return;
        const auto actor = target->GetFormID();
        std::lock_guard lock(g_mutex);
        if (g_generation != generation || !g_passives.enabled) return;
        for (const auto b : g_bindings) {
            if (b.actor != actor) continue;
            g_state.Hit(g_passives, b.id, damage, type);
            break;
        }
    }

    double Redirect(RE::PlayerCharacter* player, const StatSnapshot& stats, double raw, double difficulty,
                    std::uint64_t generation)
    {
        const auto& p = stats.passiveAilments.totems;
        if (!player || !(raw > 0.0) || !std::isfinite(raw) || !(difficulty > 0.0) ||
            !std::isfinite(difficulty) || !p.enabled || p.redirectPct <= 0.0) return raw;
        const auto point = Pos(player->GetPosition());
        std::lock_guard lock(g_mutex);
        if (generation != g_generation) return raw;
        const auto moved = g_state.Redirect(p, point, raw * difficulty);
        return std::max(0.0, raw - moved / difficulty);
    }

    TotemWorldSave Save()
    {
        TotemWorldSave out{};
        {
            std::lock_guard lock(g_mutex);
            if (g_restore) return *g_restore;
            out.selection = g_selection;
            out.state = g_state.Save();
            for (unsigned i = 0; i < out.state.count; ++i) {
                const auto& entry = out.state.entries[i];
                if (auto* b = LookupLocked(entry.id)) {
                    out.refs[i] = entry.Alive() ? b->actor : 0u;
                    out.cells[i] = b->cell;
                }
            }
            // A save may fall between a hit and the next frame's actor cleanup.
            for (const auto b : g_bindings) {
                const auto* e = g_state.Find(b.id);
                if (b.actor && (!e || !e->Alive())) out.pending.push_back(b.actor);
            }
            // Pending() takes only the retirement lock. Retirement never calls back
            // into the ledger with that lock held. Do not split this snapshot.
            const auto pending = TotemWorld::Pending();
            out.pending.insert(out.pending.end(), pending.begin(), pending.end());
            std::ranges::sort(out.pending);
            out.pending.erase(std::unique(out.pending.begin(), out.pending.end()), out.pending.end());
        }
        return out;
    }

    void StageLoad(TotemWorldSave data)
    {
        std::lock_guard lock(g_mutex);
        ClearLocked();
        g_selection = data.selection;
        g_restore = std::move(data);
    }

    void Reset()
    {
        {
            std::lock_guard lock(g_mutex);
            ClearLocked();
            g_restore.reset();
            g_selection = 0;
        }
        // Revert/load invalidates handles. Do not delete by stale FormID in another world.
        TotemWorld::Reset();
    }

    void RemoveAll(RE::PlayerCharacter* player)
    {
        {
            std::lock_guard lock(g_mutex);
            DismissLocked();
            g_selection = 0;
        }
        if (player) SyncPower(player, false);
    }

    void Tick(RE::PlayerCharacter* player, StatEngine& engine, double seconds, bool paused)
    {
        if (!player || !player->Is3DLoaded()) return;
        if (!paused) TotemWorld::Tick(seconds);
        const auto stats = engine.GetSnapshot();
        if (!stats) return;
        const auto generation = CombatHooks::CombatGeneration();
        const auto& p = stats->passiveAilments.totems;
        if (!ModState::AllowsGameplay() || stats->gemGeneration != SaveLoad::WorldGemGeneration()) return;
        if (paused) {
            // Tree changes are committed while the panel is open. Retain only
            // funded slots across successive refunds, without touching world objects,
            // advancing timers, or consuming an installation / arrow.
            if (stats->gemGeneration != 1 || !stats->passiveAilments.choiceRules) return;
            const auto position = Pos(player->GetPosition());
            TotemPresence kept{};
            {
                std::lock_guard lock(g_mutex);
                if (!g_generation || g_generation != generation || g_restore) return;
                if (!p.enabled) {
                    DismissLocked();
                    g_selection = 0;
                } else {
                    g_passives = p;
                    g_state.Reconcile(p, Budget(*stats));
                    kept = g_state.Presence(position, kUnitsPerMetre);
                }
            }
            engine.SetTotemState(kept);
            return;
        }
        if (!Available(*stats) || MapDeviceRuntime::IsUninstallCleanupActive()) {
            RemoveAll(player);
            engine.SetTotemState({});
            return;
        }
        const auto run = MapDeviceRuntime::GetActiveRunId();
        const bool stop = player->IsDead() || MapDeviceRuntime::IsDeathEscapeInFlight() ||
            (run && !MapDeviceRuntime::IsRunRewardable(run));
        if (stop) {
            {
                std::lock_guard lock(g_mutex);
                DismissLocked();  // retain the player's selected type between fights
            }
            engine.SetTotemState({});
            return;
        }
        if (!Cell(player)) return;
        SyncPower(player, true);

        std::optional<TotemWorldSave> restore;
        double elapsed{};
        std::optional<Aim> request;
        TotemCommands commands;
        {
            std::lock_guard lock(g_mutex);
            if (g_generation && g_generation != generation) ClearLocked();
            if (g_generation && g_run != run) DismissLocked();
            g_generation = generation;
            g_run = run;
            g_passives = p;
            restore = g_restore;  // Save() sees the original data until Restore commits.
            elapsed = g_restoreElapsed;
            if (restore && seconds > 0 && std::isfinite(seconds)) g_restoreElapsed += seconds;
            request = std::exchange(g_requested, std::nullopt);
            commands = g_commands;
            g_commands.Clear();
        }
        const auto budget = Budget(*stats);
        if (restore && !Restore(*restore, player, p, budget, generation, elapsed, engine)) return;
        Maintain(Cell(player), generation);
        {
            std::lock_guard lock(g_mutex);
            g_state.Reconcile(p, budget);
        }
        Cleanup();
        if (p.manual)
            for (const auto& cmd : commands.Pending())
                for (std::size_t i = 0; i < cmd.count; ++i)
                    Shoot(player, *stats, p, cmd.ready[i], &cmd, generation);

        const double dt = std::isfinite(seconds) ? std::max(0.0, seconds) : 0.0;
        std::optional<Placement> complete;
        std::array<std::uint64_t, kMaxTotems> automatic{};
        std::size_t count{};
        {
            std::lock_guard lock(g_mutex);
            if (g_generation != generation) return;
            g_state.Advance(p, dt);
            if (g_placing && (g_placing->left -= dt) <= 0.0)
                complete = std::exchange(g_placing, std::nullopt);
            g_searchIn = std::max(0.0, g_searchIn - dt);
            if (!p.manual && g_searchIn <= 0.0) {
                for (const auto& e : g_state.Active())
                    if (g_state.Preview(p, e.id, 0)) automatic[count++] = e.id;
                if (count) g_searchIn = 0.1;
            }
        }
        Cleanup();
        if (complete) Complete(*complete, player, *stats, p, generation);
        if (request) Request(*request, player, *stats, p, generation);
        for (std::size_t i = 0; i < count; ++i)
            Shoot(player, *stats, p, automatic[i], nullptr, generation);

        const auto position = Pos(player->GetPosition());
        TotemPresence presence{};
        {
            std::lock_guard lock(g_mutex);
            if (generation != g_generation) return;
            presence = g_state.Presence(position, kUnitsPerMetre);
        }
        engine.SetTotemState(presence);
    }
}
