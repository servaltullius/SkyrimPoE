#include "core/FragmentShot.h"

#include <cmath>
#include <numbers>

namespace SkyrimPoE::Core
{
    void FragmentMerge::Add(const BowArrowHit& hit, std::uint32_t target, bool aimed, double now)
    {
        const double damage = hit.shot && target ? BowRecordedDamage(hit, 1.0) : 0.0;
        if (!(damage > 0.0) || !std::isfinite(damage)) return;
        auto same = std::ranges::find_if(pending_, [&](const MergedFragments& merged) {
            return merged.hit.shotId == hit.shotId && merged.target == target && now - merged.since < kWindowSec;
        });
        if (same == pending_.end()) same = pending_.insert(same, { .hit = hit, .target = target, .since = now });
        same->aimed |= aimed;
        same->damage += damage;
        const double hitDamage = damage * BowAfterChainDamageMult(hit);
        same->hitDamage += hitDamage;
        if (same->hitDamage > 0.0) same->piercedEnemies += (hit.flight.piercedEnemies - same->piercedEnemies) * hitDamage / same->hitDamage;
        ++same->count;
        if (!hit.continued && hit.shot->gemStats && hit.shot->gemStats->effect == BowGemEffect::IncendiaryShot) {
            auto& cone = same->cone;
            ++cone.count;
            cone.damage += damage;
            cone.hitDamage += hitDamage;
            cone.x += damage * hit.flight.source.direction[0];
            cone.y += damage * hit.flight.source.direction[1];
        }
    }

    std::vector<MergedFragments> FragmentMerge::TakeDue(double now)
    {
        std::vector<MergedFragments> due;
        std::erase_if(pending_, [&](MergedFragments& merged) {
            if (now - merged.since < kWindowSec) return false;
            due.push_back(std::move(merged));
            return true;
        });
        return due;
    }

    ReachPoint ScatterFragment(const ReachPoint& direction, double normalYaw, double normalPitch, double yawDegrees) noexcept
    {
        const double kYawDeviation = yawDegrees * std::numbers::pi / 180.0;
        constexpr double kPitchDeviation = 1.5 * std::numbers::pi / 180.0;
        // 정규분포의 꼬리가 옆이나 땅으로 새지 않게 표준편차의 세 배에서 자른다.
        const auto angle = [](double normal, double deviation) {
            return std::isfinite(normal) ? std::clamp(normal, -3.0, 3.0) * deviation : 0.0;
        };
        const double yaw = std::atan2(direction.x, direction.y) + angle(normalYaw, kYawDeviation);
        const double pitch = std::asin(std::clamp(direction.z, -1.0, 1.0)) + angle(normalPitch, kPitchDeviation);
        return { std::cos(pitch) * std::sin(yaw), std::cos(pitch) * std::cos(yaw), std::sin(pitch) };
    }

    BowArrowHit FreezeShatterHit(const BowArrowHit& fragment)
    {
        auto shot = std::make_shared<BowShotSnapshot>(*fragment.shot);
        auto& gem = *shot->gemStats;
        // Preserve a mirrored attack's damage penalty. Its speed changes the interval instead.
        const double mirroredScale = shot->mirage && gem.attackDamageMult > 0 ? shot->attackDamageMult / gem.attackDamageMult : 1.0;
        gem.effect = BowGemEffect::FreezeShatter;
        gem.attackDamageMult = gem.fragments->shatterDamageMult;
        gem.effectElementFraction = 1.0;
        gem.radiusSkyrim = gem.fragments->shatterRadiusSkyrim;
        shot->attackDamageMult = shot->mirage ? gem.attackDamageMult * mirroredScale : gem.DamageAtEngineSpeed();
        auto hit = fragment;
        hit.shot = std::move(shot);
        // 폭발도 투사체 피해지만 날려 보낸 것이 아니라(projectiles_are_not_fired) 갈래와 관통이 붙인 증감을 받지 않는다.
        hit.flight.forked = false;
        hit.flight.piercedEnemies = 0;
        hit.flight.kind = BowFlightKind::Primary;
        return hit;
    }
}
