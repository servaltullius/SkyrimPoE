#include "PCH.h"
#include "runtime/BowShotRuntime.h"
#include "core/WeaponPassives.h"
#include "runtime/TotemRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/BowProjectileRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModState.h"
#include "runtime/Addresses.h"
#include "runtime/CombatHooks.h"
#include "runtime/NativeAttackRuntime.h"
#include "runtime/SkillExecution.h"

#include <Windows.h>
#include <deque>

namespace SkyrimPoE::Runtime::BowShotRuntime
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        constexpr auto kLifetime = std::chrono::seconds(60);
        constexpr std::size_t kMaxArrows = 256;
        constexpr std::size_t kMaxEvents = 4096;

        struct Observation
        {
            Clock::time_point time;
            std::uint64_t sequence;
            Entry entry;
        };
        struct Arrow
        {
            Clock::time_point time;
            std::uint32_t handle;
            std::uint64_t shot;
            std::uint32_t actor, weapon;
            float power;
        };
        struct Shot
        {
            std::uint64_t session{}, number{};
            std::uint64_t bound{};
            std::uint32_t actor{}, weapon{}, boltAmmo{};
            bool volleyQueued{};
            Core::DirectShotToken direct;
            std::optional<std::uint64_t> epoch;
        };
        thread_local Shot g_shot;
        thread_local bool g_inLaunch{};
        std::atomic<std::uint64_t> g_directSequence{};
        struct ActorContact
        {
            std::uint64_t epoch{};
            std::uint32_t handle{}, target{}, shooter{}, weapon{};
        };
        thread_local ActorContact g_contact;
        struct ScopedShot
        {
            explicit ScopedShot(Shot shot) : previous(std::exchange(g_shot, shot)) {}
            ~ScopedShot() noexcept
            {
                const auto bound = std::exchange(g_shot, previous).bound;
                try { BowCombatRuntime::Finish(bound); } catch (...) {}
            }
            Shot previous;
        };

        std::atomic<std::uint64_t> g_session{}, g_nextShot{};
        std::mutex g_mutex;
        std::deque<Arrow> g_arrows;
        std::deque<Observation> g_events;
        Clock::time_point g_start;
        std::uint32_t g_mainThread{};
        std::uint64_t g_nextSession{}, g_sequence{};
        std::atomic<bool> g_installed{};

        std::uint64_t CurrentShot(std::uint64_t session) noexcept
        {
            return g_shot.session == session ? g_shot.number : 0;
        }

        std::uint32_t Id(const RE::TESForm* form) noexcept { return form ? form->GetFormID() : 0; }
        int WeaponType(const RE::TESObjectWEAP* weapon)
        {
            return weapon ? static_cast<int>(weapon->GetWeaponType()) : -1;
        }

        // 잠금 아래에서만 호출한다. 핸들·관찰은 시간을 넘겨 다시 조회되지 않는다.
        void Expire(Clock::time_point now)
        {
            while (!g_arrows.empty() && now - g_arrows.front().time >= kLifetime) g_arrows.pop_front();
            while (!g_events.empty() && now - g_events.front().time >= kLifetime) g_events.pop_front();
        }

        void Record(std::uint64_t session, Entry e, int weaponType = -1, int attackState = -1, int layer = -1) noexcept
        {
            try {
                std::scoped_lock lock(g_mutex);
                if (!session || session != g_session.load()) return;
                const auto sequence = ++g_sequence;
                const auto now = Clock::now();
                Expire(now);
                e.thread = REX::W32::GetCurrentThreadId();
                e.mainThread = e.thread == g_mainThread;
                const double ms = std::chrono::duration<double, std::milli>(now - g_start).count();
                const auto prefix = std::format("BowProbe {:.1f}ms 스레드 {}{} 발사 {}", ms, e.thread, e.mainThread ? "(주)" : "", e.shot);
                switch (e.kind) {
                case Kind::Draw:
                case Kind::Release:
                    SKSE::log::info("{} T1 {} 행위자 {:08X} 출처 {:08X}", prefix,
                        e.kind == Kind::Draw ? "kBowDraw" : "kBowRelease", e.actor, e.weapon);
                    break;
                case Kind::Graph:
                    SKSE::log::info("{} T2 그래프 {} 행위자 {:08X}", prefix, e.tag, e.actor);
                    break;
                case Kind::FireEnter:
                case Kind::FireExit:
                    SKSE::log::info("{} T3 A {} 행위자 {:08X} 무기 {:08X} 종류 {} 공격 상태 {}", prefix,
                        e.kind == Kind::FireEnter ? "진입" : "복귀", e.actor, e.weapon, weaponType, attackState);
                    break;
                case Kind::Launch:
                    if (e.handle) {
                        // 앞선 모드가 같은 핸들을 다시 돌려주면 가장 최근 발사만 그 화살을 소유한다.
                        std::erase_if(g_arrows, [&](const Arrow& arrow) { return arrow.handle == e.handle; });
                    }
                    if (e.shot && e.arrow) {
                        if (g_arrows.size() == kMaxArrows) g_arrows.pop_front();
                        g_arrows.push_back({ now, e.handle, e.shot, e.actor, e.weapon, e.power });
                    }
                    SKSE::log::info("{} T4 B 사수 {:08X} 무기 {:08X} 종류 {} 핸들 {:08X} 화살 {} power {:.6f} 지닌 피해 {:.3f} {}",
                        prefix, e.actor, e.weapon, weaponType, e.handle, e.arrow, e.power, e.rawDamage, e.tag);
                    break;
                case Kind::BowShot:
                    SKSE::log::info("{} T5 발사 알림 무기 {:08X} shotPower {:.6f}", prefix, e.weapon, e.power);
                    break;
                case Kind::Impact: {
                    const auto it = std::ranges::find(g_arrows, e.handle, &Arrow::handle);
                    if (it != g_arrows.end()) {
                        e.shot = it->shot;
                        e.actor = it->actor;
                        e.weapon = it->weapon;
                        e.power = it->power;
                        e.arrow = true;
                    }
                    const auto* kind = e.hit == Hit::Actor ? "액터" : e.hit == Hit::Terrain ? "지형" : "기타";
                    SKSE::log::info("BowProbe {:.1f}ms 스레드 {}{} T6 C 핸들 {:08X} 발사 {} 대상 {:08X} {} 레이어 {} 기록 일치 {} 엔진 사수 {:08X} actorCause {:08X} 지닌 피해 {:.3f}",
                        ms, e.thread, e.mainThread ? "(주)" : "", e.handle, e.shot, e.target, kind, layer, e.arrow,
                        e.shooter, e.actorCause, e.rawDamage);
                    break;
                }
                case Kind::ArrowDamage:
                    if (!e.shot) {
                        const auto arrow = std::ranges::find(g_arrows, e.handle, &Arrow::handle);
                        if (arrow != g_arrows.end()) e.power = arrow->power;
                    }
                    break;
                case Kind::Cost:
                case Kind::ChildLaunch: case Kind::RetryLaunch: break;
                case Kind::ShooterRestore:
                    SKSE::log::info("{} 화살 {:08X} 사수 복원 {:08X} → {:08X} actorCause {:08X}",
                        prefix, e.handle, e.actor, e.shooter, e.actorCause);
                    break;
                case Kind::HitData:
                    SKSE::log::info("{} HitData 자리 {} 대상 {:08X} 공격자 {:08X} sourceRef {:08X} 무기 {:08X} 원시 피해 {:.3f} flags {:X} 엔진 피해 차단 {}",
                        prefix, e.site, e.target, e.aggressor, e.sourceRef, e.weapon, e.rawDamage, e.flags, e.engineDamageBlocked);
                    break;
                case Kind::Gap: return;
                }
                if (g_events.size() == kMaxEvents) g_events.pop_front();
                g_events.push_back({ now, sequence, std::move(e) });
            } catch (...) {
                // 탐침의 메모리 할당·로그 실패가 원래 게임 호출을 건너뛰게 하지 않는다.
            }
        }

        // 계획 8.1 및 SE/AE 호출 바이트: RCX 무기, RDX 행위자, R8 탄약, R9 마법부여,
        // 다섯째 인자(호출 전 RSP+20h) 독. 두 호출자는 반환을 읽지 않는다.
        // 우리가 후크한 호출자(ArrowReleaseHandler)는 탄약을 늘 비워 넘기고, 원래 함수가 행위자의 현재 탄약으로 채운다.
        using Fire = void (*)(RE::TESObjectWEAP*, RE::Actor*, RE::TESAmmo*, RE::EnchantmentItem*, RE::AlchemyItem*);
        std::atomic<Fire> g_fire{};
        void FireHook(RE::TESObjectWEAP* weapon, RE::Actor* actor, RE::TESAmmo* ammo,
            RE::EnchantmentItem* enchantment, RE::AlchemyItem* poison)
        {
            const auto session = g_session.load();
            const auto previous = g_fire.load();
            Shot shot;
            shot.epoch = BowCombatRuntime::Epoch();
            try {
                const bool player = actor && actor->IsPlayerRef();
                shot.session = session;
                shot.number = session && player ? ++g_nextShot : 0;
                shot.actor = Id(actor);
                shot.weapon = Id(weapon);
                if (player && weapon && HooksInstalled()) {
                    auto* loaded = ammo ? ammo : actor->GetCurrentAmmo();
                    shot.direct.eligible = !g_shot.epoch && !g_inLaunch &&
                        (weapon->IsBow() || (weapon->IsCrossbow() && loaded && loaded->IsBolt() &&
                            actor->GetEquippedObject(false) == weapon));
                    if (weapon->IsBow()) {
                        shot.bound = BowCombatRuntime::Begin(shot.weapon, Id(loaded), *shot.epoch);
                    } else if (weapon->IsCrossbow() && actor->GetEquippedObject(false) == weapon && loaded && loaded->IsBolt()) {
                        shot.boltAmmo = Id(loaded);
                        shot.bound = BowCombatRuntime::Begin(shot.weapon, shot.boltAmmo, *shot.epoch, true);
                    }
                }
            } catch (...) {
                // 엔진 발사는 아래에서 정확히 한 번 호출한다.
            }
            const ScopedShot scope(shot);
            const auto observe = [&](Kind kind) noexcept {
                if (!session) return;
                try {
                    Record(session, { .kind = kind, .shot = shot.number, .actor = shot.actor, .weapon = shot.weapon },
                        WeaponType(weapon), actor ? static_cast<int>(actor->AsActorState()->GetAttackState()) : -1);
                } catch (...) {}
            };
            observe(Kind::FireEnter);
            previous(weapon, actor, ammo, enchantment, poison);
            observe(Kind::FireExit);
        }

        using Launch = decltype(&RE::Projectile::Launch);
        std::atomic<Launch> g_launch{};
        RE::ProjectileHandle* LaunchHook(RE::ProjectileHandle* out, RE::Projectile::LaunchData& data) noexcept
        {
            const auto session = g_session.load();
            const auto previous = g_launch.load();
            const auto epoch = g_shot.epoch.value_or(BowCombatRuntime::Epoch());
            struct LaunchScope
            {
                bool nested = std::exchange(g_inLaunch, true);
                ~LaunchScope() { g_inLaunch = nested; }
            } scope;
            auto* result = previous(out, data);
            if (!result || !*result) return result;
            try {
                Entry e{ .kind = Kind::Launch, .shot = CurrentShot(session), .actor = Id(data.shooter), .weapon = Id(data.weaponSource) };
                const auto bound = e.actor == g_shot.actor && e.weapon == g_shot.weapon &&
                    (!g_shot.boltAmmo || g_shot.boltAmmo == Id(data.ammoSource)) ? g_shot.bound : 0;
                e.handle = result->native_handle();
                const bool playerWeapon = data.shooter && data.shooter->IsPlayerRef() && data.weaponSource;
                if (!bound && !session && !playerWeapon) {
                    BowCombatRuntime::ForgetUnbound(e.handle, epoch);
                    return result;
                }
                if (const auto projectile = result->get()) {
                    e.arrow = projectile->Is(RE::FormType::ProjectileArrow);
                    auto& rt = projectile->GetProjectileRuntimeData();
                    const auto shot = bound && e.arrow ? BowCombatRuntime::Find(bound) : nullptr;
                    float speedMultiplier = 1.0f, range = 0.0f;
                    if (playerWeapon && e.arrow && HooksInstalled() && ModState::AllowsGameplay() &&
                        !MapDeviceRuntime::IsUninstallCleanupActive() && SaveLoad::WorldGemGeneration() == 1 &&
                        epoch == BowCombatRuntime::Epoch()) {
                        if (const auto snap = shot ? shot->stats : BowCombatRuntime::Snapshot(); snap && snap->poe2Passives) {
                            // The native arrow also leaves the bow if a link falls back to an
                            // ordinary shot. Neither payment nor the optional probe owns the signal.
                            if (snap->passiveAilments.choiceRules && g_shot.direct.Claim(e.arrow,
                                    e.actor == g_shot.actor && e.weapon == g_shot.weapon &&
                                    (!g_shot.boltAmmo || g_shot.boltAmmo == Id(data.ammoSource)), !scope.nested)) {
                                const auto xy = std::cos(data.angleX);
                                TotemRuntime::OnDirectShot(++g_directSequence, data.origin,
                                    {xy * std::sin(data.angleZ), xy * std::cos(data.angleZ), -std::sin(data.angleX)});
                            }
                            const auto& passives = snap->passiveAilments;
                            const double speedInc = passives.projectileSpeedIncPct +
                                (data.weaponSource->IsCrossbow() ? passives.boltSpeedIncPct : 0.0);
                            speedMultiplier = static_cast<float>(std::max(0.1, 1.0 + speedInc / 100.0));
                            BowProjectileRuntime::ApplySpeedMultiplier(*projectile, speedMultiplier);
                            const auto& local = snap->weaponLocal[static_cast<std::size_t>(Core::AttackHand::Main)];
                            if (local.projectileRangeIncPct != 0.0 && EquipmentSync::MatchesRangedEffects(
                                    RE::PlayerCharacter::GetSingleton(), Id(data.weaponSource), local)) {
                                range = Core::ArrowRange(local.projectileRangeIncPct);
                                rt.range = std::min(rt.range, range);
                            }
                        }
                    }
                    e.power = rt.power;
                    if (playerWeapon && e.arrow && HooksInstalled()) {
                        const auto* enchant = projectile->As<RE::ArrowProjectile>()->GetArrowRuntimeData().enchantItem;
                        if (!enchant) enchant = data.enchantItem ? data.enchantItem : data.weaponSource->formEnchanting;
                        if (enchant && (!shot || (!shot->rain && !shot->PlacesField()))) NativeAttackRuntime::NoteBowEnchantedArrow(e.handle,
                            Core::ToSkyrimWeaponKind(WeaponType(data.weaponSource)), e.weapon, Id(enchant), epoch,
                            shot && !shot->nativeShot ? std::optional{shot->projectileAilmentChanceIncPct} : std::nullopt);
                    }
                    if (session) {
                        e.bound = bound;
                        e.tag = std::format("등록한 발사 {} 묶임 {} 탄약 {:08X}", g_shot.bound, bound, Id(data.ammoSource));
                        e.rawDamage = static_cast<double>(rt.weaponDamage) * rt.power;
                        e.shooter = Id(rt.shooter.get().get());
                        e.actorCause = rt.actorCause ? Id(rt.actorCause->actor.get().get()) : 0;
                        e.origin = {data.origin.x, data.origin.y, data.origin.z};
                        const float xy = std::cos(data.angleX);
                        e.direction = {xy * std::sin(data.angleZ), xy * std::cos(data.angleZ), -std::sin(data.angleX)};
                    }
                    if (bound && e.arrow) {
                        if (shot) {
                            auto flight = BowProjectileRuntime::CaptureFirst(bound, *shot, data, *projectile);
                            flight.source.speedMultiplier = speedMultiplier;
                            flight.source.range = range;
                            const bool volley = !shot->rain && !g_shot.volleyQueued &&
                                (shot->supports.additionalProjectiles != 0 || shot->repeats || shot->fragments != 0 ||
                                    shot->CanPrepare());
                            if (BowCombatRuntime::Attach(bound, e.handle, std::move(flight), volley))
                                g_shot.volleyQueued |= volley;
                        }
                    } else {
                        BowCombatRuntime::ForgetUnbound(e.handle, epoch);
                    }
                }
                if (session) Record(session, std::move(e), WeaponType(data.weaponSource));
            } catch (...) {}  // noexcept 엔진 경계. 원래 호출이 반환한 핸들을 보존한다.
            return result;
        }
        static_assert(std::is_same_v<decltype(&LaunchHook), Launch>);

        template <typename Base, typename Result, typename... Args>
        auto MemberAsFunction(Result (Base::*)(Args...)) -> Result (*)(Base*, Args...);
        using Impact = decltype(MemberAsFunction(&RE::ArrowProjectile::AddImpact));
        std::atomic<Impact> g_impact{};
        Hit ClassifyImpact(RE::TESObjectREFR* target, RE::COL_LAYER layer)
        {
            if (target && target->IsActor()) return Hit::Actor;
            using enum RE::COL_LAYER;
            switch (layer) {
            case kStatic: case kAnimStatic: case kTransparent: case kClutter: case kWeapon:
            case kTrees: case kProps: case kTerrain: case kTrap: case kGround:
            case kDebrisSmall: case kDebrisLarge: case kTransparentSmall: case kInvisibleWall:
            case kTransparentSmallAnim: case kStairHelper: case kCollisionBox:
                return Hit::Terrain;
            case kUnidentified:
                if (const auto* base = target ? target->GetBaseObject() : nullptr;
                    base && base->Is(RE::FormType::Static, RE::FormType::MovableStatic, RE::FormType::Door,
                                     RE::FormType::Tree, RE::FormType::Furniture)) return Hit::Terrain;
                return Hit::Other;
            default: return Hit::Other;
            }
        }
        RE::Projectile::ImpactData* ImpactHook(RE::ArrowProjectile* self, RE::TESObjectREFR* target,
            const RE::NiPoint3& location, const RE::NiPoint3& velocity, RE::hkpCollidable* collidable,
            std::int32_t arg6, std::uint32_t arg7)
        {
            const auto session = g_session.load();
            const auto epoch = BowCombatRuntime::Epoch();
            const auto point = location;
            double engineDistance = -1.0;
            Entry e{ .kind = Kind::Impact };
            ActorContact contact{};
            std::optional<Core::BowArrowHit> child;
            RE::ActorHandle targetHandle;
            RE::NiPoint3 travel;
            auto layer = RE::COL_LAYER::kUnidentified;
            try {
                if (self) {
                    e.handle = self->GetHandle().native_handle();
                    layer = collidable ? collidable->GetCollisionLayer() : RE::COL_LAYER::kUnidentified;
                    e.hit = ClassifyImpact(target, layer);
                    if (e.handle && HooksInstalled()) BowCombatRuntime::Intercept(e.handle, point, epoch);
                    auto& rt = self->GetProjectileRuntimeData();
                    engineDistance = rt.distanceMoved;
                    if (e.hit == Hit::Actor) {
                        contact = {epoch, e.handle, Id(target), Id(rt.shooter.get().get()), Id(rt.weaponSource)};
                        auto* actor = target->As<RE::Actor>();
                        auto* player = RE::PlayerCharacter::GetSingleton();
                        if (player && actor && HooksInstalled()) {
                            const bool selfHit = actor == player;
                            const bool hostile = !SkillExecution::IsAllyOfPlayer(player, actor) && actor->IsHostileToActor(player);
                            // Latch premature bolt collisions until HitData too, including delayed damage.
                            const bool playerOwned = contact.shooter == Id(player) && rt.actorCause &&
                                rt.actorCause->actor.native_handle() == player->GetHandle().native_handle();
                            child = BowCombatRuntime::InspectContact(e.handle, contact.target, selfHit, hostile, epoch, playerOwned);
                            if (child && child->retryPastActor) {
                                targetHandle = actor->GetHandle();
                                // C 인자는 충돌의 역방향이다(BW10). 멈춘 화살도 실제 진행 방향을 보존한다.
                                const auto& v = rt.linearVelocity;
                                const auto d = Core::BowImpactDirection({v.x, v.y, v.z}, {-velocity.x, -velocity.y, -velocity.z},
                                    child->flight.source.direction);
                                travel = {d[0], d[1], d[2]};
                            }
                            if (child && (child->shot->rain || child->shot->PlacesField()) && !child->suppressed && playerOwned && !selfHit &&
                                !SkillExecution::IsAllyOfPlayer(player, actor)) {
                                // Treat the first contact like terrain before the engine applies
                                // block, armour, poison or enchantment to the targeting arrow.
                                auto center = point;
                                center.z = actor->GetPosition().z;
                                BowCombatRuntime::Terrain(e.handle, center, epoch, engineDistance, true);
                            }
                            if (child && (child->suppressed || child->shot->rain || child->shot->PlacesField())) {
                                // 엔진이 물리 HitData와 별도로 적용하는 마법부여·독도 이 파생 화살에서 끝낸다.
                                auto& arrow = self->GetArrowRuntimeData();
                                arrow.enchantItem = nullptr;
                                arrow.poison = nullptr;
                                rt.weaponDamage = 0.0f;
                            } else if (child || contact.shooter == Id(player)) {
                                auto* enchant = self->GetArrowRuntimeData().enchantItem;
                                if (!enchant && rt.weaponSource) enchant = rt.weaponSource->formEnchanting;
                                if (enchant) NativeAttackRuntime::NoteBowEnchantmentContact(e.handle, contact.target, contact.weapon,
                                    Id(enchant), epoch);
                            }
                        }
                    }
                    if (session) {
                        e.target = Id(target);
                        e.weapon = Id(rt.weaponSource);
                        e.rawDamage = static_cast<double>(rt.weaponDamage) * rt.power;
                        e.shooter = Id(rt.shooter.get().get());
                        e.actorCause = rt.actorCause ? Id(rt.actorCause->actor.get().get()) : 0;
                        e.origin = {point.x, point.y, point.z};
                        e.direction = {velocity.x, velocity.y, velocity.z};
                    }
                }
            } catch (...) {}
            const auto outer = std::exchange(g_contact, contact);
            const auto restore = SKSE::stl::scope_exit([&] { g_contact = outer; });
            auto* result = g_impact.load()(self, target, location, velocity, collidable, arg6, arg7);
            try {
                if (child && child->retryPastActor) {
                    const auto actor = targetHandle.get();
                    BowCombatRuntime::Impact(*child, actor.get(), point, travel, 0.0, epoch);
                }
                if (e.handle && e.hit == Hit::Terrain && HooksInstalled()) {
                    BowCombatRuntime::Terrain(e.handle, point, epoch, engineDistance);
                }
                if (e.handle && session) Record(session, std::move(e), -1, -1, static_cast<int>(layer));
            } catch (...) {}
            return result;
        }
        static_assert(std::is_same_v<decltype(&ImpactHook), Impact>);

        class Signals final : public RE::BSTEventSink<SKSE::ActionEvent>, public RE::BSTEventSink<RE::BSAnimationGraphEvent>,
                              public RE::BSTEventSink<RE::TESPlayerBowShotEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const SKSE::ActionEvent* e, RE::BSTEventSource<SKSE::ActionEvent>*) override
            {
                const auto session = g_session.load();
                using Type = SKSE::ActionEvent::Type;
                if (session && e && (e->type == Type::kBowDraw || e->type == Type::kBowRelease)) {
                    Record(session, { .kind = e->type == Type::kBowDraw ? Kind::Draw : Kind::Release,
                        .shot = CurrentShot(session), .actor = Id(e->actor), .weapon = Id(e->sourceForm) });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::BSAnimationGraphEvent* e, RE::BSTEventSource<RE::BSAnimationGraphEvent>*) override
            {
                const auto session = g_session.load();
                if (session && e && e->tag.c_str()) {
                    const auto& tag = e->tag;
                    if (tag == "bowDraw" || tag == "BowDrawn" || tag == "BowRelease" || tag == "arrowRelease") {
                        Record(session, { .kind = Kind::Graph, .shot = CurrentShot(session),
                            .actor = Id(e->holder), .tag = tag.c_str() });
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESPlayerBowShotEvent* e, RE::BSTEventSource<RE::TESPlayerBowShotEvent>*) override
            {
                const auto session = g_session.load();
                if (session && e) Record(session, { .kind = Kind::BowShot, .shot = CurrentShot(session),
                    .actor = Id(RE::PlayerCharacter::GetSingleton()), .weapon = e->weapon, .power = e->shotPower });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        Signals g_signals;

        std::string ModuleName(std::uintptr_t addr)
        {
            HMODULE module{};
            std::array<wchar_t, MAX_PATH> path{};
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(addr), &module) || !GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()))) {
                return "모듈 미식별";
            }
            const auto name = std::filesystem::path(path.data()).filename().u8string();
            return { name.begin(), name.end() };
        }

        void LogTarget(std::string_view name, std::uintptr_t address)
        {
            SKSE::log::info("BowProbe T7 {} 기존 대상 {:X} ({})", name, address, ModuleName(address));
            // SKSE의 간접 점프 릴레이는 DLL 밖에 있다. 기록만 한 단계 더 풀고 연결은 직접 대상으로 한다.
            std::array<std::uint8_t, 14> bytes{};
            SIZE_T read{};
            constexpr std::array<std::uint8_t, 6> relay{ 0xFF, 0x25, 0, 0, 0, 0 };
            if (ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), bytes.data(), bytes.size(), &read) &&
                read == bytes.size() && std::equal(relay.begin(), relay.end(), bytes.begin())) {
                std::uintptr_t target{};
                std::memcpy(&target, bytes.data() + relay.size(), sizeof(target));
                SKSE::log::info("BowProbe T7 {} 릴레이 대상 {:X} ({})", name, target, ModuleName(target));
            }
        }

        template <class F>
        bool HookCall(std::string_view name, std::uintptr_t site, std::atomic<F>& original, F hook)
        {
            const auto code = REL::Module::get().segment(REL::Segment::textx);
            if (site < code.address() || site + 5 > code.address() + code.size()) {
                SKSE::log::warn("BowProbe T7 {} 설치 생략: 호출 자리 {:X}가 코드 영역 밖", name, site);
                return false;
            }
            const auto* instruction = reinterpret_cast<const std::uint8_t*>(site);
            if (*instruction != 0xE8) {
                SKSE::log::warn("BowProbe T7 {} 설치 생략: {:X}의 첫 바이트 {:02X}, E8 필요", name, site, *instruction);
                return false;
            }
            std::int32_t displacement{};
            std::memcpy(&displacement, instruction + 1, sizeof(displacement));
            const auto target = site + 5 + displacement;
            if (const auto saved = original.load()) return target != reinterpret_cast<std::uintptr_t>(saved);
            LogTarget(name, target);
            auto& trampoline = SKSE::GetTrampoline();
            if (trampoline.free_size() < 14) {
                SKSE::log::warn("BowProbe T7 {} 설치 생략: 트램펄린 공간 부족", name);
                return false;
            }
            original.store(reinterpret_cast<F>(target));
            const auto previous = trampoline.write_call<5>(site, hook);
            if (!previous) return false;
            original.store(reinterpret_cast<F>(previous));
            std::memcpy(&displacement, instruction + 1, sizeof(displacement));
            return *instruction == 0xE8 && site + 5 + displacement != previous;
        }
    }

    void Install() try
    {
        const auto version = REL::Module::get().version();
        if (version != Addresses::kSupportedAeVersion && version != SKSE::RUNTIME_SSE_1_5_97) {
            SKSE::log::warn("BowProbe T7 활 훅 설치 생략: 확인되지 않은 실행 파일 {}", version.string("."));
            return;
        }
        const auto readSlot = [](const auto& id, std::size_t slot) {
            return reinterpret_cast<const std::uintptr_t*>(id.address())[slot];
        };
        LogTarget("ArrowReleaseHandler[1]", readSlot(RE::VTABLE_ArrowReleaseHandler[0], Addresses::kAnimationHandlerSlot));
        LogTarget("BowReleaseHandler[1]", readSlot(RE::VTABLE_BowReleaseHandler[0], Addresses::kAnimationHandlerSlot));
        const auto impact = readSlot(RE::VTABLE_ArrowProjectile[0], Addresses::kArrowAddImpactSlot);
        LogTarget("ArrowProjectile[BD]", impact);
        const bool a = HookCall("A ArrowReleaseHandler→Fire", Addresses::kArrowReleaseHandle.address() +
            Addresses::kArrowReleaseFireCall.offset(), g_fire, &FireHook);
        const bool b = HookCall("B Fire→Launch", Addresses::kWeaponFire.address() +
            Addresses::kWeaponFireLaunchCall.offset(), g_launch, &LaunchHook);
        if (impact && !g_impact.load()) {
            REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_ArrowProjectile[0] };
            g_impact.store(reinterpret_cast<Impact>(impact));
            g_impact.store(reinterpret_cast<Impact>(vtable.write_vfunc(Addresses::kArrowAddImpactSlot, &ImpactHook)));
        }
        const bool c = g_impact.load() && readSlot(RE::VTABLE_ArrowProjectile[0], Addresses::kArrowAddImpactSlot) ==
            reinterpret_cast<std::uintptr_t>(&ImpactHook);
        const bool damage = CombatHooks::ArePhysicalHitHooksInstalled();
        g_installed.store(Core::BowHooksAvailable(a, b, c, damage));
        SKSE::log::info("BowProbe T7 활 훅 설치 A {} B {} C {} 피해 {}", a, b, c, damage);
    }
    catch (...) {
        g_installed.store(false);
        SKSE::log::warn("활 훅을 설치하지 못했습니다. 일반 화살로 발사합니다.");
    }

    bool HooksInstalled() noexcept { return g_installed.load(); }

    static void ResetProbe()
    {
        std::scoped_lock lock(g_mutex);
        g_session.store(0);
        g_events.clear();
        g_arrows.clear();
    }

    void Reset()
    {
        ResetProbe();
        BowCombatRuntime::Reset();
    }

    bool AttachChild(std::uint64_t shot, std::uint32_t handle, Core::BowArrowFlight flight)
    {
        const auto kind = flight.kind;
        const auto power = flight.power;
        const auto origin = flight.source.origin;
        const auto direction = flight.source.direction;
        const auto drawnDamage = flight.DrawnWeaponDamage();
        const auto enchantment = flight.source.enchantmentId ? flight.source.enchantmentId : flight.source.baseEnchantmentId;
        const auto epoch = BowCombatRuntime::Epoch();
        const auto event = flight.retriedBody ? Kind::RetryLaunch : Kind::ChildLaunch;
        if (!BowCombatRuntime::Attach(shot, handle, std::move(flight), false)) return false;
        if (enchantment) {
            if (const auto snapshot = BowCombatRuntime::Find(shot); snapshot && !snapshot->nativeShot && !snapshot->PlacesField())
                NativeAttackRuntime::NoteBowEnchantedArrow(handle, Core::SkyrimWeaponKind::Bow, snapshot->weaponId,
                    enchantment, epoch, snapshot->projectileAilmentChanceIncPct);
        }
        if (const auto session = g_session.load()) {
            Entry e{ .kind = event, .shot = shot, .handle = handle, .arrow = true,
                .power = power, .rawDamage = drawnDamage, .flightKind = kind, .origin = origin, .direction = direction };
            if (auto ref = RE::TESObjectREFR::LookupByHandle(handle)) {
                if (auto* arrow = ref->As<RE::ArrowProjectile>()) {
                    const auto& rt = arrow->GetProjectileRuntimeData();
                    e.weapon = Id(rt.weaponSource);
                    e.shooter = Id(rt.shooter.get().get());
                    e.actorCause = rt.actorCause ? Id(rt.actorCause->actor.get().get()) : 0;
                }
            }
            Record(session, std::move(e));
        }
        return true;
    }

    void RecordDamage(std::uint32_t handle, std::uint32_t target, const Core::BowArrowHit* tracked,
        double raw, double scaled, bool critical, double typedDamage)
    {
        if (const auto session = g_session.load()) Record(session, { .kind = Kind::ArrowDamage,
            .shot = tracked ? tracked->shotId : 0, .handle = handle, .target = target, .arrow = true,
            .power = tracked ? tracked->flight.power : 0.0f, .rawDamage = raw, .scaledDamage = scaled, .typedDamage = typedDamage,
            .flightKind = tracked ? tracked->flight.kind : Core::BowFlightKind::Primary, .critical = critical });
    }

    void RecordCost(double amount)
    {
        if (const auto session = g_session.load()) Record(session, { .kind = Kind::Cost, .amount = amount });
    }

    void RecordShooterRestore(std::uint32_t handle, std::uint32_t before, std::uint32_t shooter, std::uint32_t actorCause)
    {
        if (const auto session = g_session.load()) Record(session, { .kind = Kind::ShooterRestore, .actor = before,
            .handle = handle, .shooter = shooter, .actorCause = actorCause });
    }

    std::uint32_t HitSource(RE::Actor* target, const RE::HitData& hit, std::uint64_t epoch) noexcept
    {
        if (const auto handle = hit.sourceRef.native_handle()) return handle;
        // 일부 엔진 호출은 sourceRef가 없다. 같은 스레드의 실제 AddImpact 안에서
        // 표적·사수·무기가 모두 일치한 직접 무기 적중에만 접촉 중인 화살을 쓴다.
        if (!g_contact.handle || g_contact.epoch != epoch || !target || Id(target) != g_contact.target ||
            !hit.weapon || Id(hit.weapon) != g_contact.weapon ||
            hit.flags.any(RE::HitData::Flag::kExplosion, RE::HitData::Flag::kBash, RE::HitData::Flag::kMeleeAttack))
            return 0;
        return Id(hit.aggressor.get().get()) == g_contact.shooter ? g_contact.handle : 0;
    }

    void RecordHitData(std::size_t site, RE::Actor* target, const RE::HitData& hit, std::uint32_t handle, bool blocked) noexcept
    {
        const auto session = g_session.load();
        if (!session) return;
        try {
            Record(session, { .kind = Kind::HitData, .weapon = Id(hit.weapon), .handle = handle,
                .target = Id(target), .rawDamage = hit.totalDamage, .engineDamageBlocked = blocked, .aggressor = Id(hit.aggressor.get().get()),
                .sourceRef = hit.sourceRef.native_handle(), .flags = hit.flags.underlying(), .site = static_cast<int>(site) });
        } catch (...) {}
    }

    void Begin(RE::PlayerCharacter* player)
    {
        ResetProbe();
        auto* actions = SKSE::GetActionEventSource();
        auto* events = RE::ScriptEventSourceHolder::GetSingleton();
        if (player) player->AddAnimationGraphEventSink(&g_signals);
        if (actions) actions->AddEventSink(&g_signals);
        if (events) events->AddEventSink<RE::TESPlayerBowShotEvent>(&g_signals);
        std::scoped_lock lock(g_mutex);
        g_start = Clock::now();
        g_mainThread = REX::W32::GetCurrentThreadId();
        g_session.store(++g_nextSession);
        SKSE::log::info("BowProbe 관찰 시작: 주 스레드 {} 신호원 T1 {} T2 {} T5 {}", g_mainThread,
            actions != nullptr, player != nullptr, events != nullptr);
    }

    void End(RE::PlayerCharacter* player)
    {
        ResetProbe();
        if (player) player->RemoveAnimationGraphEventSink(&g_signals);
        if (auto* source = SKSE::GetActionEventSource()) source->RemoveEventSink(&g_signals);
        if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) holder->RemoveEventSink<RE::TESPlayerBowShotEvent>(&g_signals);
    }

    std::uint64_t Cursor()
    {
        std::scoped_lock lock(g_mutex);
        return g_sequence;
    }

    std::vector<Entry> EventsSince(std::uint64_t cursor)
    {
        std::scoped_lock lock(g_mutex);
        Expire(Clock::now());
        std::vector<Entry> result;
        const auto first = std::ranges::upper_bound(g_events, cursor, {}, &Observation::sequence);
        for (auto it = first; it != g_events.end(); ++it) {
            if (it->sequence != cursor + 1) result.push_back({ .kind = Kind::Gap });
            result.push_back(it->entry);
            cursor = it->sequence;
        }
        if (cursor < g_sequence) result.push_back({ .kind = Kind::Gap });
        return result;
    }
}
