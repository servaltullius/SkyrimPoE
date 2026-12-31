#include "PCH.h"
#include "runtime/FragmentRuntime.h"

#include "core/BuffShow.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/BowGemRuntime.h"
#include "runtime/BowExpansionRuntime.h"
#include "runtime/CameraShake.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SkillExecution.h"
#include "runtime/SoundEffects.h"

#include <cmath>
#include <random>

namespace SkyrimPoE::Runtime::FragmentRuntime
{
    namespace
    {
        std::mutex g_mutex;
        std::vector<Core::Fragment> g_fragments;
        Core::FragmentMerge g_merge;
        Counts g_counts;
        double g_now = 0.0;

        std::mt19937& Random()
        {
            static thread_local std::mt19937 random{ std::random_device{}() };
            return random;
        }
        RE::NiPoint3 ToNi(const Core::ReachPoint& p) noexcept
        {
            return { static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z) };
        }
        Core::ReachPoint FromNi(const RE::NiPoint3& p) noexcept { return { p.x, p.y, p.z }; }

        std::vector<Core::FragmentTarget> NearbyTargets(RE::PlayerCharacter* player)
        {
            std::vector<Core::FragmentTarget> targets;
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) return targets;
            const auto* cell = player->GetParentCell();
            const auto* world = player->GetWorldspace();
            for (const auto& handle : lists->highActorHandles) {
                const auto actor = handle.get();
                if (!actor || (actor->GetParentCell() != cell && (!world || actor->GetWorldspace() != world)) ||
                    !SkillExecution::CanDamageTarget(player, actor.get(), true)) continue;
                targets.push_back({ actor->GetFormID(), ProjectileGeometry::BodyCylinder(actor.get()), actor->IsHostileToActor(player) });
            }
            return targets;
        }

        double RangeLeft(const Core::BowArrowFlight& flight) noexcept
        {
            const double range = flight.source.range > 0.0f ? flight.source.range : Core::kArrowReach;
            return std::max(0.0, range - flight.travel.Total());
        }

        void Aim(RE::PlayerCharacter* player, Core::Fragment& fragment, const Core::ReachPoint& direction)
        {
            fragment.direction = direction;
            fragment.flight.source.direction = { static_cast<float>(direction.x), static_cast<float>(direction.y),
                static_cast<float>(direction.z) };
            fragment.reach = ProjectileRuntime::WallDistance(player, ToNi(fragment.at), ToNi(direction),
                static_cast<float>(RangeLeft(fragment.flight)));
        }

        // 갈래와 연쇄. 닿은 곳에서 새 방향으로 다시 날아간다.
        void Branch(RE::PlayerCharacter* player, const Core::Fragment& parent, const Core::FragmentContact& contact,
            std::span<const Core::FragmentTarget> targets, std::vector<Core::Fragment>& out)
        {
            auto child = parent;
            child.flight = *contact.branch;
            child.at = contact.at;
            const auto launch = [&](const RE::NiPoint3& direction) {
                Aim(player, child, FromNi(direction));
                out.push_back(child);
            };
            if (child.flight.kind == Core::BowFlightKind::Fork) {
                const auto direction = ToNi(parent.direction);
                const auto count = Core::RollForkedProjectileCount(parent.shot->extraForkChancePct,
                    [] { return std::uniform_real_distribution<double>(0.0, 1.0)(Random()); });
                for (std::size_t i = 0; i < count; ++i) launch(ProjectileGeometry::RotateYaw(direction, ProjectileGeometry::kForkYaws[i]));
                return;
            }
            const auto from = ToNi(contact.at);
            float nearest = ProjectileGeometry::kChainSearchRadius;
            std::optional<RE::NiPoint3> to;
            for (const auto& target : targets) {
                if (!target.hostile || std::ranges::find(child.flight.alreadyHit, target.id) != child.flight.alreadyHit.end()) continue;
                auto center = ToNi(target.body.feet);
                center.z += static_cast<float>(target.body.height * 0.5);
                if (const float distance = center.GetDistance(from); distance > 1.0f && distance < nearest) {
                    nearest = distance;
                    to = center;
                }
            }
            if (to) launch(ProjectileGeometry::NormalizeVec(*to - from));
        }

        void Shatter(RE::PlayerCharacter* player, const Core::MergedFragments& merged, const Core::BowCriticalHit& critical,
            RE::Actor* frozen, const Core::DataPack& pack)
        {
            const auto burst = Core::FreezeShatterHit(merged.hit);
            const auto& shot = *burst.shot;
            const float radius = static_cast<float>(shot.gemStats->radiusSkyrim * shot.supports.AttackRadiusMultiplier(*shot.stats));
            const auto center = ProjectileGeometry::ActorAimCenter(frozen);
            ModelEffects::Play(ModelEffects::kFragmentShatter, center, radius / ModelEffects::kModelRadius, Core::kFragmentShatterSec);
            ProjectileRuntime::DrawFrostFloor(ProjectileRuntime::FrostFloor::Rubble, center, center - player->GetPosition(), radius);
            SoundEffects::Play(Core::SoundCue::FragmentShatter, center);
            const double damage = Core::BowRecordedDamage(burst, critical.damageMult) * shot.supports.areaDamageMult;
            unsigned hits = 0;
            for (const auto& enemy : SkillExecution::CollectHostileTargets(player, frozen->GetPosition(), radius)) {
                if (enemy && BowGemRuntime::SecondaryHit(shot, enemy.get(), damage, critical, pack, *shot.stats,
                        burst.flight.travel.Total())) ++hits;
            }
            std::scoped_lock lock(g_mutex);
            ++g_counts.shatters;
            g_counts.shatterHits += hits;
        }

        void Strike(RE::PlayerCharacter* player, const Core::MergedFragments& merged, const Core::DataPack& pack)
        {
            const RE::NiPointer<RE::Actor> target{ RE::TESForm::LookupByID<RE::Actor>(merged.target) };
            if (!target || !BowCombatRuntime::SamePlace(target.get(), merged.hit.flight.source)) return;
            if (const auto run = MapDeviceRuntime::GetMapActorScaling(merged.target).runId;
                run && !MapDeviceRuntime::IsRunRewardable(run)) return;
            const auto& shot = *merged.hit.shot;
            const double travel = merged.hit.flight.travel.Total();
            const auto critical = Core::BowCriticalAt(shot, travel);
            if (shot.gemStats->effect == Core::BowGemEffect::IncendiaryShot) {
                BowExpansionRuntime::Incendiary(target.get(), merged, critical);
                return;
            }
            const bool frozen = AilmentRuntime::IsFrozen(merged.target);
            if (!BowGemRuntime::SecondaryHit(shot, target.get(), merged.damage * critical.damageMult, critical, pack, *shot.stats,
                    travel, merged.hitDamage / merged.damage, nullptr, merged.aimed, merged.piercedEnemies)) return;
            {
                std::scoped_lock lock(g_mutex);
                ++g_counts.hits;
                g_counts.largest = std::max(g_counts.largest, merged.count);
            }
            // 동결된 적에게 주는 피해 증가를 먼저 받고 나서 동결을 소모한다.
            if (frozen && (target->IsDead() || AilmentRuntime::ConsumeAilment(target.get(), Core::AilmentKind::Freeze)))
                Shatter(player, merged, critical, target.get(), pack);
        }
    }

    void Launch(std::uint64_t shotId, const std::shared_ptr<const Core::BowShotSnapshot>& shot, const Core::BowArrowFlight& bolt)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto* base = RE::TESForm::LookupByID<RE::BGSProjectile>(bolt.source.projectileBaseId);
        if (!player || player->IsDead() || !base || !shot || !shot->gemStats || !shot->gemStats->fragments) return;
        const auto& from = bolt.source.origin;
        const auto& ahead = bolt.source.direction;
        const RE::NiPoint3 origin{ from[0], from[1], from[2] }, forward{ ahead[0], ahead[1], ahead[2] };

        Core::Fragment fragment{ .shotId = shotId, .shot = shot, .flight = bolt, .at = FromNi(origin) };
        fragment.flight.kind = Core::BowFlightKind::Volley;
        Aim(player, fragment, FromNi(forward));
        const auto targets = NearbyTargets(player);
        const auto aimed = Core::FirstContact(fragment.at, fragment.direction, fragment.reach, targets, [](const auto&) { return true; });
        if (aimed.target) fragment.aimed = aimed.target->id;

        std::normal_distribution<double> scatter;
        const double variation = std::clamp(shot->gemStats->fragments->speedVariation, 0.0, 0.9);
        std::uniform_real_distribution<double> speed{ 1.0 - variation, 1.0 + variation };
        std::vector<Core::Fragment> launched;
        for (unsigned i = 1; i < shot->fragments; ++i) {
            auto piece = fragment;
            piece.speed = base->data.speed * bolt.source.speedMultiplier * speed(Random());
            Aim(player, piece, Core::ScatterFragment(fragment.direction, scatter(Random()), scatter(Random()),
                shot->gemStats->fragments->yawDeviation));
            launched.push_back(std::move(piece));
        }
        // 모델은 수평으로 앞을 보므로, 위아래로 겨눈 만큼 up을 눕힌다.
        const float flat = std::hypot(forward.x, forward.y);
        const Core::FloorNormal up = flat > 0.01f ?
            Core::FloorNormal{ -forward.x / flat * forward.z, -forward.y / flat * forward.z, flat } : Core::FloorNormal{};
        ModelEffects::Play(ModelEffects::kFragmentShot, origin, 1.0f, Core::kFragmentShotSec, forward, up);
        SoundEffects::Play(Core::SoundCue::FragmentShot, origin);
        if (!shot->mirage) CameraShake::Play(Core::ShakeKind::CrossbowShot, origin);
        std::scoped_lock lock(g_mutex);
        g_counts.launched += static_cast<unsigned>(launched.size());
        std::ranges::move(launched, std::back_inserter(g_fragments));
    }

    void Land(const Core::BowArrowHit& hit, RE::FormID target, bool aimed)
    {
        std::scoped_lock lock(g_mutex);
        g_merge.Add(hit, target, aimed, g_now);
        ++g_counts.landed;
    }

    void Tick(RE::PlayerCharacter* player, double deltaSec, const Core::DataPack& pack)
    {
        std::vector<Core::Fragment> flying;
        {
            std::scoped_lock lock(g_mutex);
            g_now += deltaSec;
            flying.swap(g_fragments);
        }
        if (player->IsDead()) {
            Reset();
            return;
        }
        const auto epoch = BowCombatRuntime::Epoch();
        std::erase_if(flying, [&](const Core::Fragment& f) { return !BowCombatRuntime::SamePlace(player, f.flight.source); });
        if (!flying.empty()) {
            const auto targets = NearbyTargets(player);
            const auto roll = [] { return std::uniform_real_distribution<double>(0.0, 100.0)(Random()); };
            std::vector<Core::Fragment> next;
            std::vector<Core::FragmentContact> contacts;
            for (auto& fragment : flying) {
                contacts.clear();
                const bool flies = Core::AdvanceFragment(fragment, deltaSec, targets, roll, contacts);
                for (const auto& contact : contacts) {
                    const auto before = next.size();
                    if (contact.branch) Branch(player, fragment, contact, targets, next);
                    Land({ .shotId = fragment.shotId, .shot = fragment.shot, .flight = contact.flight, .applyEffects = true,
                            .continued = contact.pierced || next.size() != before },
                        contact.target, contact.target == fragment.aimed);
                }
                if (flies) next.push_back(std::move(fragment));
            }
            flying = std::move(next);
        }
        std::vector<Core::MergedFragments> due;
        {
            std::scoped_lock lock(g_mutex);
            if (epoch != BowCombatRuntime::Epoch()) return;
            std::ranges::move(flying, std::back_inserter(g_fragments));
            due = g_merge.TakeDue(g_now);
        }
        for (const auto& merged : due) {
            if (epoch != BowCombatRuntime::Epoch()) return;
            Strike(player, merged, pack);
        }
    }

    void Reset()
    {
        std::scoped_lock lock(g_mutex);
        g_fragments.clear();
        g_merge.Clear();
    }

    Counts GetCounts()
    {
        std::scoped_lock lock(g_mutex);
        return g_counts;
    }
}
