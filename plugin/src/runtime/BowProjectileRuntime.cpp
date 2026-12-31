#include "PCH.h"
#include "runtime/BowProjectileRuntime.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/BowShotRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/SkillExecution.h"

#include <random>

namespace SkyrimPoE::Runtime::BowProjectileRuntime
{
    namespace
    {
        using namespace ProjectileGeometry;

        RE::FormID Id(const RE::TESForm* form) noexcept { return form ? form->GetFormID() : 0; }
        RE::NiPoint3 Point(const std::array<float, 3>& p) noexcept { return { p[0], p[1], p[2] }; }

        struct ShotCause
        {
            std::weak_ptr<const Core::BowShotSnapshot> shot;
            RE::NiPointer<RE::ActorCause> cause;
        };
        struct ShooterRestore
        {
            std::uint64_t shotId;
            RE::ProjectileHandle arrow;
            RE::ActorHandle temporaryShooter;
            float launchAge, launchDistance;
            RE::NiPoint3 launchPosition;
        };
        std::mutex g_restoreMutex;
        std::unordered_map<std::uint64_t, ShotCause> g_causes;
        std::vector<ShooterRestore> g_restores;

        bool SamePlace(const Core::BowLaunchSource& source, RE::TESObjectREFR* ref)
        {
            const auto* cell = ref ? ref->GetParentCell() : nullptr;
            if (!cell || !source.cellId) return false;
            if (source.worldspaceId && cell->IsExteriorCell()) {
                return Id(cell->GetRuntimeData().worldSpace) == source.worldspaceId;
            }
            return cell->GetFormID() == source.cellId;
        }

        bool Launch(std::uint64_t shotId, const Core::BowShotSnapshot& shot, Core::BowArrowFlight flight,
            const RE::NiPoint3& origin, const RE::NiPoint3& direction,
            RE::PlayerCharacter* player, RE::Actor* passThrough = nullptr, RE::Actor* aimTarget = nullptr, bool settleMirage = false)
        {
            auto& source = flight.source;
            auto* base = RE::TESForm::LookupByID<RE::BGSProjectile>(source.projectileBaseId);
            auto* ammo = RE::TESForm::LookupByID<RE::TESAmmo>(source.ammoId);
            auto* weapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(shot.weaponId);
            if (!base || !ammo || !weapon || !SamePlace(source, player)) return false;

            const auto dir = NormalizeVec(direction);
            const RE::Projectile::ProjectileRot angles{
                -std::asin(std::clamp(dir.z, -1.0f, 1.0f)), std::atan2(dir.x, dir.y) };
            const auto epoch = BowCombatRuntime::Epoch();
            RE::Projectile::LaunchData data(base, passThrough ? passThrough : static_cast<RE::Actor*>(player), origin, angles);
            // AE 44108의 당김 기록은 소진하지 않게 빈 weaponSource로 만들고 복귀 직후 원본 무기를 복원한다.
            // 결정 298: 첫 갱신의 사수→발사점 충돌 검사가 방금 맞은 적을 제외해야 한다.
            data.ammoSource = ammo;
            data.enchantItem = RE::TESForm::LookupByID<RE::EnchantmentItem>(source.enchantmentId);
            data.poison = RE::TESForm::LookupByID<RE::AlchemyItem>(source.poisonId);
            data.useOrigin = true;
            data.autoAim = false;
            data.power = flight.power;
            data.scale = source.scale;
            // 결정 291. 자동 조준은 끄고, 첫 갱신부터 TDM이 집어 갈 빈 desiredTarget을 남기지 않는다.
            data.desiredTarget = aimTarget ? aimTarget : player;
            RE::ProjectileHandle handle;
            // TESObjectWEAP::Fire를 거치지 않아 탄약·독을 다시 소비하거나 새 발사 입력을 만들지 않는다.
            RE::Projectile::Launch(&handle, data);
            const auto projectile = handle.get();
            if (!projectile) return false;
            auto* arrow = projectile->As<RE::ArrowProjectile>();
            if (!arrow) {
                projectile->Kill();
                return false;
            }
            auto& arrowData = arrow->GetArrowRuntimeData();
            if (!arrowData.enchantItem) arrowData.enchantItem = data.enchantItem;
            if (!arrowData.poison) arrowData.poison = data.poison;
            auto& runtime = projectile->GetProjectileRuntimeData();
            runtime.weaponSource = weapon;
            runtime.power = flight.power;
            runtime.weaponDamage = source.weaponDamage;
            ApplySpeedMultiplier(*projectile, source.speedMultiplier);
            if (source.range > 0.0f) runtime.range = std::max(1.0f, source.range - static_cast<float>(flight.travel.Total()));
            const float launchAge = runtime.livingTime, launchDistance = runtime.distanceMoved;
            const auto launchPosition = projectile->GetPosition();
            source.origin = { origin.x, origin.y, origin.z };
            source.direction = { dir.x, dir.y, dir.z };
            if (!BowShotRuntime::AttachChild(shotId, handle.native_handle(), std::move(flight)) ||
                (settleMirage && !BowCombatRuntime::PayMirage(shotId))) {
                projectile->Kill();
                return false;
            }
            if (passThrough) {
                const auto temporaryShooter = passThrough->GetHandle();
                std::scoped_lock lock(g_restoreMutex);
                if (epoch == BowCombatRuntime::Epoch())
                    g_restores.push_back({shotId, handle, temporaryShooter, launchAge, launchDistance, launchPosition});
            }
            return true;
        }
    }

    void ApplySpeedMultiplier(RE::Projectile& projectile, float multiplier)
    {
        if (multiplier == 1.0f) return;
        auto& runtime = projectile.GetProjectileRuntimeData();
        runtime.speedMult *= multiplier;
        runtime.linearVelocity = runtime.linearVelocity * multiplier;
        runtime.velocity = runtime.velocity * multiplier;
    }

    Core::BowArrowFlight CaptureFirst(std::uint64_t shotId, const Core::BowShotSnapshot& shot,
        const RE::Projectile::LaunchData& data, RE::Projectile& projectile)
    {
        const auto& rt = projectile.GetProjectileRuntimeData();
        auto flight = Core::InitialBowFlight(shot, rt.power);
        // Actor::GetActorCause()만으로는 이 발사에 쓰인 공격 원인을 보장할 수 없다.
        // 엔진이 원본 플레이어 화살에 넣은 원인을 보유해 자식에게 같은 참조를 복원한다.
        if ((flight.remainingPierce || flight.pierceChancePct > 0 || flight.pierceEachHitPct > 0 || flight.canFork || flight.remainingChain) && rt.actorCause) {
            const auto epoch = BowCombatRuntime::Epoch();
            const auto owner = BowCombatRuntime::Find(shotId);
            const auto cause = rt.actorCause;
            if (owner && data.shooter && cause->actor.native_handle() == data.shooter->GetHandle().native_handle()) {
                ShotCause original{owner, cause};
                std::scoped_lock lock(g_restoreMutex);
                if (epoch == BowCombatRuntime::Epoch()) g_causes.try_emplace(shotId, std::move(original));
            }
        }
        auto& source = flight.source;
        source.projectileBaseId = Id(data.projectileBase);
        source.ammoId = Id(data.ammoSource);
        const auto* arrow = projectile.As<RE::ArrowProjectile>();
        const auto* effects = arrow ? &arrow->GetArrowRuntimeData() : nullptr;
        source.enchantmentId = Id(effects && effects->enchantItem ? effects->enchantItem : data.enchantItem);
        source.poisonId = Id(effects && effects->poison ? effects->poison : data.poison);
        source.baseEnchantmentId = Id(data.weaponSource ? data.weaponSource->formEnchanting : nullptr);
        source.cellId = Id(data.parentCell);
        if (data.parentCell && data.parentCell->IsExteriorCell()) {
            source.worldspaceId = Id(data.parentCell->GetRuntimeData().worldSpace);
        }
        source.weaponDamage = rt.weaponDamage;
        source.scale = data.scale;
        const auto horizontal = std::cos(data.angleX);
        source.origin = { data.origin.x, data.origin.y, data.origin.z };
        source.direction = { horizontal * std::sin(data.angleZ), horizontal * std::cos(data.angleZ), -std::sin(data.angleX) };
        return flight;
    }

    RE::NiPoint3 ExitPoint(RE::Actor* actor, const RE::NiPoint3& hit, const RE::NiPoint3& direction)
    {
        const float yaw = actor->GetAngleZ();
        const float c = std::cos(yaw), s = std::sin(yaw);
        const auto local = [c, s](const RE::NiPoint3& p) -> std::array<float, 3> {
            return { c * p.x - s * p.y, s * p.x + c * p.y, p.z };
        };
        const float scale = actor->GetBaseHeight();
        const auto lo = actor->GetBoundMin() * scale;
        const auto hi = actor->GetBoundMax() * scale;
        const float distance = Core::BowExitDistance(local(hit - actor->GetPosition()), local(direction),
            {lo.x, lo.y, lo.z}, {hi.x, hi.y, hi.z}, kNativeRelaunchMargin);
        return hit + direction * (distance + kNativeRelaunchMargin);
    }

    static unsigned LaunchSpread(std::uint64_t shotId, const Core::BowShotSnapshot& shot, const Core::BowArrowFlight& primary,
        const RE::NiPoint3& moved, int first)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead() || primary.kind != Core::BowFlightKind::Primary) return 0;
        unsigned launched = 0;
        auto flight = primary;
        flight.kind = Core::BowFlightKind::Volley;
        const auto dir = Point(primary.source.direction);
        const auto origin = Point(primary.source.origin) + moved;
        // Rain already adds its extra arrows to the resolved footprint.
        const int extra = shot.rain ? 0 : shot.supports.additionalProjectiles;
        for (int i = first; i <= extra; ++i) {
            const auto ring = static_cast<float>((i + 1) / 2);
            const auto angle = (i % 2 ? -ring : ring) * kSpreadStepRad;
            const bool firstMirage = shot.mirage && i == 0;
            if (Launch(shotId, shot, flight, origin, RotateYaw(dir, angle), player, nullptr, nullptr, firstMirage))
                ++launched;
            else if (firstMirage) break;
        }
        return launched;
    }

    void LaunchVolley(std::uint64_t shotId, const Core::BowShotSnapshot& shot, const Core::BowArrowFlight& primary)
    {
        LaunchSpread(shotId, shot, primary, {}, 1);
    }

    unsigned LaunchRepeat(std::uint64_t shotId, const Core::BowShotSnapshot& shot, const Core::BowArrowFlight& primary,
        const RE::NiPoint3& moved)
    {
        return LaunchSpread(shotId, shot, primary, moved, 0);
    }

    bool Relaunch(const Core::BowArrowHit& hit, RE::Actor* hitActor, const RE::NiPoint3& hitPosition,
        const RE::NiPoint3& impactDirection)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!hit.shot || !hitActor || !player || player->IsDead() || !SamePlace(hit.flight.source, player) ||
            !SamePlace(hit.flight.source, hitActor) || SkillExecution::IsAllyOfPlayer(player, hitActor)) return false;
        static thread_local std::mt19937 random(std::random_device{}());
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        const auto flight = Core::NextBowFlight(hit.flight, hitActor->GetFormID(), unit(random) * 100.0);
        if (!flight) return false;
        if (VecLen(impactDirection) == 0.0f) return false;
        const auto travel = NormalizeVec(impactDirection);
        bool continued = false;
        const auto launchChild = [&](const RE::NiPoint3& direction, RE::Actor* aimTarget = nullptr) {
            auto child = *flight;
            const auto exit = ExitPoint(hitActor, hitPosition, direction);
            child.travel.Relaunch(exit.GetDistance(hitPosition));
            continued |= Launch(hit.shotId, *hit.shot, std::move(child), exit, direction, player, hitActor, aimTarget);
        };
        if (flight->kind == Core::BowFlightKind::Pierce) {
            launchChild(travel);
        } else if (flight->kind == Core::BowFlightKind::Fork) {
            const auto count = Core::RollForkedProjectileCount(hit.shot->extraForkChancePct, [&] { return unit(random); });
            for (std::size_t i = 0; i < count; ++i) launchChild(RotateYaw(travel, kForkYaws[i]));
        } else if (flight->kind == Core::BowFlightKind::Chain) {
            RE::NiPointer<RE::Actor> nearest;
            float bestDistance = kChainSearchRadius;
            for (const auto& target : SkillExecution::CollectHostileTargets(player, hitPosition, kChainSearchRadius)) {
                if (!target || std::ranges::find(flight->alreadyHit, target->GetFormID()) != flight->alreadyHit.end()) continue;
                const float distance = ActorAimCenter(target.get()).GetDistance(hitPosition);
                if (distance < bestDistance) {
                    nearest = target;
                    bestDistance = distance;
                }
            }
            if (nearest) {
                launchChild(NormalizeVec(ActorAimCenter(nearest.get()) - hitPosition), nearest.get());
            }
        }
        return continued;
    }

    void RetryPastActor(const Core::BowArrowHit& hit, RE::Actor* hitActor, const RE::NiPoint3& hitPosition,
        const RE::NiPoint3& impactDirection)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead() || !hitActor || !hit.shot ||
            !SamePlace(hit.flight.source, player) || !SamePlace(hit.flight.source, hitActor) || VecLen(impactDirection) == 0.0f) return;
        auto retry = Core::RetryBowFlightPastActor(hit.flight, hitActor->GetFormID());
        if (!retry) return;
        const auto direction = NormalizeVec(impactDirection);
        const auto start = Point(hit.flight.source.origin);
        auto exit = ExitPoint(hitActor, hitPosition, direction);
        // 첫 충돌 좌표가 원래 발사점 뒤에 있을 수 있다. 같은 궤적의 재시도는 원래 발사점보다도 앞에서 시작한다.
        const float advance = (exit - start).Dot(direction);
        if (advance < kNativeRelaunchMargin) exit += direction * (kNativeRelaunchMargin - advance);
        // No hit was resolved for this retry. Ignore a spurious contact behind the launch point.
        retry->travel.Relaunch(exit.GetDistance(start));
        Launch(hit.shotId, *hit.shot, std::move(*retry), exit, direction, player, hitActor);
    }

    void RestoreShooters()
    {
        const auto epoch = BowCombatRuntime::Epoch();
        std::vector<ShooterRestore> candidates;
        std::vector<RE::NiPointer<RE::ActorCause>> expiredCauses;
        {
            std::scoped_lock lock(g_restoreMutex);
            for (auto it = g_causes.begin(); it != g_causes.end();) {
                if (it->second.shot.expired()) {
                    expiredCauses.push_back(std::move(it->second.cause));
                    it = g_causes.erase(it);
                } else {
                    ++it;
                }
            }
            candidates.swap(g_restores);
        }
        if (candidates.empty()) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return;
        const auto playerHandle = player->GetHandle();
        std::erase_if(candidates, [&](const ShooterRestore& c) {
            if (epoch != BowCombatRuntime::Epoch() || !BowCombatRuntime::OwnsChild(c.shotId, c.arrow.native_handle())) return true;
            const auto arrow = c.arrow.get();
            if (!arrow || !arrow->Is(RE::FormType::ProjectileArrow)) return true;
            auto& rt = arrow->GetProjectileRuntimeData();
            if (rt.flags.any(RE::Projectile::Flags::kDestroyed)) return true;
            if (rt.livingTime <= c.launchAge && rt.distanceMoved <= c.launchDistance &&
                arrow->GetPosition() == c.launchPosition) return false;
            const auto before = rt.shooter;
            if (before.native_handle() != c.temporaryShooter.native_handle() && before.native_handle() != playerHandle.native_handle())
                return true;
            RE::NiPointer<RE::ActorCause> cause;
            {
                std::scoped_lock lock(g_restoreMutex);
                const auto it = g_causes.find(c.shotId);
                if (it != g_causes.end()) cause = it->second.cause;
            }
            if (!cause) cause.reset(player->GetActorCause());
            if (epoch != BowCombatRuntime::Epoch()) return true;
            if (!rt.desiredTarget) rt.desiredTarget = playerHandle;
            rt.shooter = playerHandle;
            if (cause && cause->actor.native_handle() == playerHandle.native_handle()) rt.actorCause = cause;
            const bool restored = rt.shooter.native_handle() == playerHandle.native_handle() &&
                rt.actorCause && rt.actorCause->actor.native_handle() == playerHandle.native_handle();
            if (restored || before.native_handle() != playerHandle.native_handle()) {
                BowShotRuntime::RecordShooterRestore(c.arrow.native_handle(), Id(before.get().get()), Id(rt.shooter.get().get()),
                    rt.actorCause ? Id(rt.actorCause->actor.get().get()) : 0);
            }
            return restored;
        });
        if (!candidates.empty()) {
            std::scoped_lock lock(g_restoreMutex);
            if (epoch == BowCombatRuntime::Epoch()) g_restores.insert(g_restores.end(), candidates.begin(), candidates.end());
        }
    }

    void Reset()
    {
        decltype(g_causes) expiredCauses;
        std::scoped_lock lock(g_restoreMutex);
        g_restores.clear();
        expiredCauses.swap(g_causes);
    }

}
