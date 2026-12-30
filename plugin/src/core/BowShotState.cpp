#include "core/BowShotState.h"
#include "core/Gen1SpellDelivery.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace SkyrimPoE::Core
{
    bool SuppressBowActorHit(BowFlightKind kind, bool targetIsPlayer, bool hostileEnemy, bool alreadyHit) noexcept
    {
        return alreadyHit || (kind != BowFlightKind::Primary && (targetIsPlayer || !hostileEnemy));
    }

    std::array<float, 3> BowImpactDirection(const std::array<float, 3>& velocity,
        const std::array<float, 3>& hitDirection, const std::array<float, 3>& launchDirection) noexcept
    {
        for (const auto& vector : { velocity, hitDirection, launchDirection }) {
            const float length = std::hypot(vector[0], vector[1], vector[2]);
            if (std::isfinite(length) && length > 0.0f) {
                return { vector[0] / length, vector[1] / length, vector[2] / length };
            }
        }
        return {};
    }

    float BowExitDistance(const std::array<float, 3>& localImpact, const std::array<float, 3>& localDirection,
        const std::array<float, 3>& min, const std::array<float, 3>& max, float contactMargin) noexcept
    {
        float entry = 0.0f;
        float exit = std::numeric_limits<float>::infinity();
        for (std::size_t i = 0; i < localImpact.size(); ++i) {
            const float direction = localDirection[i];
            if (direction == 0.0f) {
                if (localImpact[i] < min[i] || localImpact[i] > max[i]) return 0.0f;
                continue;
            }
            const float first = (min[i] - localImpact[i]) / direction;
            const float second = (max[i] - localImpact[i]) / direction;
            entry = std::max(entry, std::min(first, second));
            exit = std::min(exit, std::max(first, second));
        }
        // 적중 뒤 주 갱신까지 액터가 멀어졌으면 그 새 위치까지 건너뛰지 않는다.
        return std::isfinite(exit) && entry <= contactMargin && entry <= exit ? exit : 0.0f;
    }

    BowCriticalHit ResolveBowCriticalHit(const BowShotSnapshot& shot, double rollPct, double distanceScale) noexcept
    {
        if (!shot.gemStats || !shot.stats || shot.stats->resoluteTechnique) return {};
        const double chance = std::clamp((shot.stats->bowBaseCritChancePct +
            shot.stats->bowWeaponBaseCritChancePct * (distanceScale + shot.supports.supportDamage.linkedCritIncPct / 100.0)) *
            shot.supports.critChanceMult, 0.0, 100.0);
        if (!(rollPct >= 0.0 && rollPct < chance)) return {};
        const double bonus = std::max(0.0, shot.stats->bowCritBonusPct * shot.supports.critBonusMult);
        auto target = shot.stats->bowTargetCritical;
        target.baseBonusPct *= shot.supports.critBonusMult;
        return { true, 1.0 + bonus / 100.0, target };
    }

    BowCriticalHit BowCriticalAt(const BowShotSnapshot& shot, double travelledSkyrim) noexcept
    {
        return shot.aimedRoll >= 0 ? ResolveBowCriticalHit(shot, shot.aimedRoll, ProjectileDistanceScale(travelledSkyrim)) :
            shot.criticalHit;
    }

    BowCriticalHit BowImpactCritical(const BowShotSnapshot& shot, bool engineCritical) noexcept
    {
        // 엔진 치명 피해는 HitData에 들어 있다. 젬 치명 배율을 또 곱하지 않는다.
        if (engineCritical || !shot.gemStats) {
            return { engineCritical, 1.0, engineCritical && shot.stats ?
                EngineWeaponTargetCritical(*shot.stats, true, shot.weapon.critDamageBonusPct) : TargetCriticalBonus{} };
        }
        return shot.criticalHit;
    }

    double BowSupportScale(const NativeAttackAugmentStats& aug, bool forked, bool pierced) noexcept
    {
        return aug.physicalDamageMult * aug.hitDamageMult * aug.attackSpeedMult *
            ProjectileHitDamageMultiplier(aug.forkedDamageMult, aug.piercedEnemyDamageMult, forked, pierced);
    }

    double BowHitScale(const BowArrowHit& hit, double critMult) noexcept
    {
        return critMult * hit.shot->attackDamageMult * hit.shot->weaponHit.Damage() *
            BowSupportScale(hit.shot->supports, hit.flight.forked, hit.flight.piercedEnemies != 0);
    }

    double BowRecordedDamage(const BowArrowHit& hit, double critMult) noexcept
    {
        const auto& stats = hit.shot->stats;
        return hit.flight.DrawnWeaponDamage() * BowHitScale(hit, critMult) *
            (stats && stats->poe2Passives ? stats->NativeAttackFactor(false, false, hit.flight.travel.Total() / 100.0) : 1.0);
    }

    std::optional<SnipeExplosion> PlanSnipeExplosion(const BowArrowHit& hit, double directDamage,
        double radiusMultiplier) noexcept
    {
        if (!hit.shot || !hit.applyEffects || hit.suppressed || !hit.shot->perfectSnipe ||
            !hit.shot->gemStats || !hit.shot->gemStats->snipe || !(directDamage > 0.0)) return {};
        const auto& gem = *hit.shot->gemStats;
        const auto& burst = hit.consumedFreeze ? gem.snipe->frozen : gem.snipe->normal;
        // 직격은 이미 공격 속도·당김·치명타·투사체 보정을 받았다. 공격 피해 계수만 해당 폭발로 바꾼다.
        const auto damage = directDamage * burst.attackDamageMult / gem.attackDamageMult * hit.shot->supports.areaDamageMult;
        const auto radius = burst.radiusSkyrim * radiusMultiplier;
        if (!std::isfinite(damage) || !(damage > 0.0) || !std::isfinite(radius) || !(radius > 0.0)) return {};
        return SnipeExplosion{damage, radius, burst.coldFraction};
    }

    double BowAfterChainDamageMult(const BowArrowHit& hit, unsigned lightningBeamHop) noexcept
    {
        // Chains consume the last continuation budget, so every later hop still has Chain kind.
        const bool afterChain = hit.flight.kind == BowFlightKind::Chain || lightningBeamHop > 0;
        return afterChain ? hit.shot->supports.afterChainDamageMult : 1.0;
    }

    std::optional<BowArrowFlight> NextBowFlight(const BowArrowFlight& parent, std::uint32_t targetId, double pierceRollPct)
    {
        if (!targetId || std::ranges::find(parent.alreadyHit, targetId) != parent.alreadyHit.end()) return std::nullopt;
        auto child = parent;
        child.retriedBody = false;
        if (child.remainingPierce > 0) {
            --child.remainingPierce;
            child.kind = BowFlightKind::Pierce;
            ++child.piercedEnemies;
        } else {
            // 둘 가운데 하나라도 성공하면 관통한다. 난수 하나로 두 확률을 함께 판정한다.
            const bool pierce = pierceRollPct < 100.0 - (100.0 - child.pierceChancePct) * (100.0 - child.pierceEachHitPct) / 100.0;
            child.pierceChancePct = 0.0;
            if (pierce) {
                child.kind = BowFlightKind::Pierce;
                ++child.piercedEnemies;
            } else if (child.canFork) {
                child.kind = BowFlightKind::Fork;
                child.canFork = false;
                child.forked = true;
                child.piercedEnemies = 0;
            } else if (child.remainingChain > 0) {
                child.kind = BowFlightKind::Chain;
                --child.remainingChain;
            } else {
                return std::nullopt;
            }
        }
        child.alreadyHit.push_back(targetId);
        return child;
    }

    std::optional<BowArrowFlight> RetryBowFlightPastActor(const BowArrowFlight& flight, std::uint32_t targetId)
    {
        if (!IsBowRelaunch(flight.kind) || flight.retriedBody ||
            std::ranges::find(flight.alreadyHit, targetId) == flight.alreadyHit.end()) return std::nullopt;
        auto retry = flight;
        retry.retriedBody = true;
        return retry;
    }

    BowShotSnapshot RepeatedBowShot(const BowShotSnapshot& shot, double critRollPct)
    {
        auto repeated = shot;
        repeated.repeats = false;
        repeated.repeatedShot = true;
        repeated.cost = {};
        repeated.criticalHit = ResolveBowCriticalHit(repeated, critRollPct);
        return repeated;
    }

    void BowShotState::PublishResources(double magicka, double health) noexcept
    {
        pools_.magicka = std::isfinite(magicka) ? std::max(0.0, magicka) : 0.0;
        pools_.health = std::isfinite(health) ? std::max(0.0, health) : 0.0;
    }

    SkillResourceCost BowShotState::AvailableResources(std::uint64_t exclude) const noexcept
    {
        auto available = pools_;
        for (const auto& [id, shot] : shots_) {
            if (id != exclude && shot.payment != Payment::Paid) {
                available.magicka -= shot.snapshot->cost.magicka;
                available.health -= shot.snapshot->cost.health;
            }
        }
        return { std::max(0.0, available.magicka), std::max(0.0, available.health) };
    }

    std::optional<SkillResourceCost> BowShotState::PayMirage(std::uint64_t shotId) noexcept
    {
        auto it = shots_.find(shotId);
        if (it == shots_.end() || !it->second.snapshot->mirage || it->second.payment != Payment::Due) return {};
        auto& shot = it->second;
        const auto cost = shot.snapshot->cost;
        const auto available = AvailableResources(shotId);
        if (!cost.CanPayMagicka(available.magicka) || !cost.CanPayHealth(available.health)) {
            CancelUnpaid(shotId);
            return {};
        }
        pools_.magicka = std::max(0.0, pools_.magicka - cost.magicka);
        pools_.health -= cost.health;
        shot.payment = Payment::Paid;
        if (shot.snapshot->rain) shot.snapshot->rain->paid = true;
        return cost;
    }

    std::uint64_t BowShotState::Begin(BowShotSnapshot snapshot, double now)
    {
        if (snapshot.nativeShot && snapshot.unlinkedBow && snapshot.repeatedShot && snapshot.prepared &&
            snapshot.prepared->repeats && snapshot.stats && snapshot.weaponId && snapshot.ammoId &&
            !snapshot.mirage && snapshot.cost.magicka == 0 && snapshot.cost.health == 0 && std::isfinite(now)) {
            Expire(now);
            return RegisterShot(std::move(snapshot), now);
        }
        if (!std::isfinite(now) || snapshot.nativeShot || !snapshot.input.slotIndex ||
            *snapshot.input.slotIndex >= kSkillSlotCount || snapshot.input.disabledReason != InputDisabledReason::None ||
            snapshot.input.gemId.empty() || snapshot.weaponId == 0 || snapshot.level == 0 ||
            !std::isfinite(snapshot.cost.magicka) || snapshot.cost.magicka < 0.0 ||
            !std::isfinite(snapshot.cost.health) || snapshot.cost.health < 0.0) {
            return 0;
        }
        Expire(now);
        const auto available = AvailableResources();
        if (!snapshot.cost.CanPayMagicka(available.magicka) || !snapshot.cost.CanPayHealth(available.health)) return 0;

        // A single load fires the central bolt and all pellets. Failed launches and
        // unpaid replacements leave the load intact. Mirage uses its own magazine.
        const bool incendiary = !snapshot.repeatedShot && !snapshot.mirage && snapshot.gemStats &&
            snapshot.gemStats->effect == BowGemEffect::IncendiaryShot;
        if (incendiary) {
            if ((pendingMagazine_ && shots_.contains(pendingMagazine_)) ||
                !magazine_.Select(snapshot.magazineWeapon ? snapshot.magazineWeapon : snapshot.weaponId,
                    snapshot.input.instanceId, 1, snapshot.weapon.additionalBolts, snapshot.ReloadSeconds()) ||
                !magazine_.Current().CanFire()) return 0;
        } else if (!snapshot.repeatedShot && !pendingMagazine_) {
            magazine_.Deactivate();
        }
        const auto id = RegisterShot(std::move(snapshot), now);
        if (incendiary) pendingMagazine_ = id;
        return id;
    }

    namespace
    {
        std::optional<BowShotSnapshot> NativeSnapshot(std::uint32_t weapon, std::uint32_t ammo,
            std::shared_ptr<const StatSnapshot> stats, const WeaponLocalStats& local)
        {
            if (!weapon || !ammo || !stats || stats->gemGeneration != 1 || !stats->poe2Passives) return std::nullopt;
            BowShotSnapshot shot;
            shot.nativeShot = true;
            shot.weaponId = weapon;
            shot.ammoId = ammo;
            shot.stats = std::move(stats);
            shot.weapon = local;
            shot.weaponHit = shot.stats->NativeWeaponHit(shot.weapon, false);
            shot.supports.pierceCount = shot.weapon.pierceBolt ? 1 : 0;
            return shot;
        }
    }

    std::uint64_t BowShotState::BeginNative(std::uint32_t weapon, std::uint32_t ammo,
        std::shared_ptr<const StatSnapshot> stats, double now, bool matchedWeapon,
        bool basicBow, std::uint64_t generation, std::uint64_t run)
    {
        if (!std::isfinite(now) || !stats) return 0;
        const auto local = matchedWeapon ? stats->weaponLocal[static_cast<std::size_t>(AttackHand::Main)] : WeaponLocalStats{};
        auto shot = NativeSnapshot(weapon, ammo, stats, local);
        if (!shot) return 0;
        shot->unlinkedBow = basicBow;
        shot->releaseGeneration = generation;
        shot->releaseRun = run;
        Expire(now);
        return RegisterShot(std::move(*shot), now);
    }

    bool BowShotState::MakeNative(std::uint64_t shotId, Shot& shot)
    {
        if (shot.snapshot->mirage) return false;  // Only a manual release can fall back to a native shot.
        auto native = NativeSnapshot(shot.snapshot->weaponId, shot.snapshot->ammoId, shot.snapshot->stats, shot.snapshot->weapon);
        if (!native) return false;
        for (auto& [handle, arrow] : arrows_) {
            if (arrow.shotId != shotId) continue;
            arrow.flight.remainingPierce = native->supports.pierceCount;
            arrow.flight.remainingChain = 0;
            arrow.flight.pierceChancePct = arrow.flight.pierceEachHitPct = 0.0;
            arrow.flight.canFork = false;
        }
        native->empowerment = shot.snapshot->empowerment;
        shot.snapshot = std::make_shared<const BowShotSnapshot>(std::move(*native));
        return true;
    }

    std::uint64_t BowShotState::RegisterShot(BowShotSnapshot snapshot, double now)
    {
        ++nextShot_;
        if (!nextShot_) ++nextShot_;
        shots_.emplace(nextShot_, Shot{ std::make_shared<const BowShotSnapshot>(std::move(snapshot)), now + kLifetimeSec });
        return nextShot_;
    }

    std::shared_ptr<const BowShotSnapshot> BowShotState::FindShot(std::uint64_t shotId, double now) const noexcept
    {
        const auto it = shots_.find(shotId);
        if (it == shots_.end() || !(now < it->second.expiresAt)) return {};
        return it->second.snapshot;
    }

    CrossbowMagazine::Status BowShotState::MagazineStatus(std::uint64_t weapon, std::uint64_t instance,
        unsigned capacity, bool& pending) const noexcept
    {
        pending = false;
        if (const auto it = shots_.find(pendingMagazine_); it != shots_.end()) {
            const auto& shot = *it->second.snapshot;
            const auto source = shot.magazineWeapon ? shot.magazineWeapon : shot.weaponId;
            pending = weapon == source && instance == shot.input.instanceId && !shot.nativeShot;
        }
        return magazine_.Inspect(weapon, instance, capacity);
    }

    BowShotReport* BowShotState::ReportFor(std::uint64_t shotId) noexcept
    {
        auto& report = reports_[shotId % kRecentShots];
        return shotId && report.shotId == shotId ? &report : nullptr;
    }

    BowShotReport BowShotState::LatestReport(std::uint64_t binding) const noexcept
    {
        BowShotReport latest;
        for (const auto& report : reports_) {
            if (report.shotId > latest.shotId && (!binding || report.binding == binding)) latest = report;
        }
        return latest;
    }

    void BowShotState::FinishVolley(std::uint64_t shotId, double now) noexcept
    {
        if (auto* report = ReportFor(shotId); report && report->volleyPending) {
            report->volleyPending = false;
            report->changedAt = now;
        }
    }

    bool BowShotState::AttachArrow(std::uint64_t shotId, std::uint32_t handle, BowArrowFlight flight, double now,
        WarcryEmpowerment (*takeAttack)(), bool (*prepare)(BowShotSnapshot&))
    {
        if (!handle || !shotId) return false;
        const auto shot = shots_.find(shotId);
        if (shot == shots_.end() || !(now < shot->second.expiresAt)) return false;
        const auto previous = arrows_.find(handle);
        if (previous != arrows_.end() && previous->second.shotId == shotId) return false;

        const auto kind = flight.kind;
        const bool retry = flight.retriedBody;
        arrows_.insert_or_assign(handle, Arrow{ shotId, std::move(flight) });
        if (shot->second.payment == Payment::Reserved) {
            shot->second.payment = Payment::Due;
            // 실제 발사에 성공한 첫 화살만 공격 횟수를 쓴다. 파생 화살과 반복은 이 값을 물려받는다.
            if (!shot->second.snapshot->repeatedShot) {
                const auto bonus = takeAttack ? takeAttack() : WarcryEmpowerment{};
                std::shared_ptr<BowShotSnapshot> empowered;
                if (prepare && shot->second.snapshot->CanPrepare()) {
                    auto copy = std::make_shared<BowShotSnapshot>(*shot->second.snapshot);
                    if (prepare(*copy)) empowered = std::move(copy);
                }
                if (empowered || bonus.chaosPct || bonus.firePct) {
                    if (!empowered) empowered = std::make_shared<BowShotSnapshot>(*shot->second.snapshot);
                    if (bonus.chaosPct || bonus.firePct) empowered->empowerment = bonus;
                    shot->second.launchOwner = std::move(shot->second.snapshot);
                    shot->second.snapshot = std::move(empowered);
                }
            }
        }

        const auto& snapshot = *shot->second.snapshot;
        if (!snapshot.nativeShot && ParseAttackBindingId(snapshot.input.gemId) == NativeAttackKind::BowShot && !retry) {
            // 미리 잡은 비용이나 발사 요청은 세지 않는다. 늦게 복귀한 이전 발사도 새 기록을 덮을 수 없다.
            auto& report = reports_[shotId % kRecentShots];
            if (kind == BowFlightKind::Primary && report.shotId < shotId) {
                report = { .shotId = shotId, .binding = snapshot.input.instanceId,
                    .slot = *snapshot.input.slotIndex, .plannedExtra = snapshot.supports.additionalProjectiles,
                    .volleyPending = snapshot.supports.additionalProjectiles != 0 };
                for (const auto& row : snapshot.supports.supportRows) {
                    if (!row.applied) continue;
                    report.multishot |= row.gemId == "sup.Multishot1";
                    report.pierce |= row.gemId == "sup.Pierce1";
                }
            }
            if (report.shotId == shotId) {
                if (kind == BowFlightKind::Primary) ++report.primary;
                if (kind == BowFlightKind::Volley) ++report.extra;
                if (kind == BowFlightKind::Pierce) ++report.pierces;
                report.changedAt = now;
            }
        }
        return true;
    }

    void BowShotState::ForgetUnbound(std::uint32_t handle, std::uint64_t epoch) noexcept
    {
        if (epoch == epoch_) arrows_.erase(handle);
    }

    void BowShotState::CancelUnpaid(std::uint64_t shotId) noexcept
    {
        const auto it = shots_.find(shotId);
        if (it == shots_.end() || it->second.payment == Payment::Paid || MakeNative(shotId, it->second)) return;
        shots_.erase(it);
        std::erase_if(arrows_, [shotId](const auto& entry) { return entry.second.shotId == shotId; });
    }

    void BowShotState::FinishLaunch(std::uint64_t shotId) noexcept
    {
        const auto it = shots_.find(shotId);
        if (it != shots_.end() && it->second.payment == Payment::Reserved) {
            if (shotId == pendingMagazine_) pendingMagazine_ = 0;
            shots_.erase(it);
        }
    }

    bool BowShotState::TracksArrow(std::uint32_t handle, double now) const noexcept
    {
        const auto arrow = arrows_.find(handle);
        return arrow != arrows_.end() && FindShot(arrow->second.shotId, now) != nullptr;
    }

    bool BowShotState::OwnsChild(std::uint64_t shotId, std::uint32_t handle, double now) const noexcept
    {
        const auto it = arrows_.find(handle);
        return it != arrows_.end() && it->second.shotId == shotId && IsBowRelaunch(it->second.flight.kind) &&
            FindShot(shotId, now) != nullptr;
    }

    SkillResourceCost BowShotState::TakeCommittedCost(
        std::vector<std::shared_ptr<const BowShotSnapshot>>* rainReleases, bool (*commitGrenade)(BowShotSnapshot&))
    {
        auto remaining = pools_;
        SkillResourceCost debit;
        const auto allocate = [&](Shot& shot) {
            SkillResourceCost cost{
                std::min(shot.snapshot->cost.magicka, remaining.magicka),
                std::min(shot.snapshot->cost.health, std::max(0.0, remaining.health - 1.0))
            };
            remaining.magicka -= cost.magicka;
            remaining.health -= cost.health;
            if (shot.payment == Payment::Due) {
                if (rainReleases && shot.snapshot->rain) rainReleases->push_back(shot.snapshot);
                shot.payment = Payment::Paid;
                debit.magicka += cost.magicka;
                debit.health += cost.health;
            }
        };
        // 이미 낸 강화 피해의 비용을 먼저 받는다. A에서 예약만 한 채 실패하는 발사가 지급을 밀어내지 않는다.
        for (auto& [id, shot] : shots_) {
            // A marker has only selected a point or target. Its damage is still pending.
            if (shot.applied && !shot.snapshot->mirage && !shot.snapshot->MarksOnly() && shot.payment == Payment::Due) allocate(shot);
        }
        bool cancelled = false;
        for (auto it = shots_.begin(); it != shots_.end();) {
            auto& shot = it->second;
            if (shot.payment != Payment::Paid) {
                const auto cost = shot.snapshot->cost;
                // A clone settles synchronously. Never rescue an abandoned launch with a delayed
                // debit or the manual input's native-arrow fallback.
                bool payable = !shot.snapshot->mirage && cost.CanPayMagicka(remaining.magicka) && cost.CanPayHealth(remaining.health);
                // A grenade's extra projectiles launch after settlement. Spend charges now,
                // in release order, so an underfunded or failed shot consumes none.
                if (payable && commitGrenade && shot.payment == Payment::Due && !shot.snapshot->repeatedShot &&
                    shot.snapshot->gemStats && shot.snapshot->gemStats->effect == BowGemEffect::OilGrenade) {
                    auto paid = std::make_shared<BowShotSnapshot>(*shot.snapshot);
                    payable = commitGrenade(*paid);
                    if (payable) shot.snapshot = std::move(paid);
                }
                if (!payable && !MakeNative(it->first, shot)) {
                    it = shots_.erase(it);
                    cancelled = true;
                    continue;
                }
                allocate(shot);
            }
            ++it;
        }
        if (pendingMagazine_) {
            const auto pending = shots_.find(pendingMagazine_);
            if (pending == shots_.end() || pending->second.snapshot->nativeShot) pendingMagazine_ = 0;
            else if (pending->second.payment == Payment::Paid) {
                (void)magazine_.Fire();
                pendingMagazine_ = 0;
            }
        }
        if (cancelled) {
            std::erase_if(arrows_, [&](const auto& entry) { return !shots_.contains(entry.second.shotId); });
        }
        pools_.magicka = std::max(0.0, pools_.magicka - debit.magicka);
        pools_.health = std::max(0.0, pools_.health - debit.health);
        return debit;
    }

    bool BowShotState::Intercept(std::uint32_t handle, double now, const std::array<float, 3>& at, Interceptor capture)
    {
        const auto found = arrows_.find(handle);
        if (!capture || found == arrows_.end()) return false;
        auto& arrow = found->second;
        if (arrow.hitTaken || arrow.effectsTaken || arrow.stoppedOnActor || arrow.flight.kind == BowFlightKind::Chain) return false;
        const auto shot = FindShot(arrow.shotId, now);
        if (!shot || shot->tornadoCopy || shot->rain || (shot->gemStats &&
            (shot->gemStats->effect == BowGemEffect::TornadoShot || shot->gemStats->effect == BowGemEffect::OilGrenade))) return false;
        if (!capture(arrow.shotId, *shot, arrow.flight, at)) return false;
        arrow.stoppedOnActor = true;
        return true;
    }

    std::optional<BowArrowHit> BowShotState::TakeImpact(std::uint32_t handle, double now, ImpactSource source,
        std::uint32_t targetId, bool targetIsPlayer, bool isHostile, bool playerOwned)
    {
        const auto it = arrows_.find(handle);
        if (it == arrows_.end()) return std::nullopt;
        auto& arrow = it->second;
        const auto shot = shots_.find(arrow.shotId);
        if (shot == shots_.end() || !(now < shot->second.expiresAt)) return std::nullopt;
        const auto& snapshot = shot->second.snapshot;
        const bool actor = source != ImpactSource::Terrain;
        const bool repeated = actor && std::ranges::find(arrow.flight.alreadyHit, targetId) != arrow.flight.alreadyHit.end();
        const bool suppressed = arrow.stoppedOnActor || (snapshot->mirage && shot->second.payment != Payment::Paid) ||
            (snapshot->rain && (arrow.effectsTaken || shot->second.applied)) ||
            (snapshot->PlacesField() && arrow.effectsTaken) ||
            (source == ImpactSource::Contact && snapshot->nativeShot && IsBowRelaunch(arrow.flight.kind) && !playerOwned) ||
            (actor && SuppressBowActorHit(arrow.flight.kind, targetIsPlayer, isHostile, repeated));
        if (source == ImpactSource::Contact || suppressed) {
            if (!actor) return std::nullopt;
            BowArrowHit contact{ arrow.shotId, snapshot, arrow.flight, false, {}, suppressed };
            if (source == ImpactSource::Contact && suppressed && !arrow.stoppedOnActor) {
                contact.retryPastActor = repeated && IsBowRelaunch(arrow.flight.kind) &&
                    !arrow.flight.retriedBody && !arrow.hitTaken && !arrow.effectsTaken;
                // 원래 AddImpact에서 비적대 표적이 적대화돼도 그 충돌에서 소진된 화살은 피해를 주지 않는다.
                arrow.stoppedOnActor = true;
            }
            return contact;
        }
        if (source == ImpactSource::Prediction || (actor ? arrow.hitTaken : arrow.effectsTaken)) return std::nullopt;
        if (!actor && (!snapshot->gemStats || !BowGemUsesTerrainImpact(snapshot->gemStats->effect) ||
            (snapshot->gemStats->snipe && !snapshot->perfectSnipe))) return std::nullopt;
        BowArrowHit result{ arrow.shotId, snapshot, arrow.flight, !arrow.effectsTaken, snapshot->criticalHit };
        if (actor) {
            arrow.hitTaken = true;
            if (result.applyEffects && snapshot->perfectSnipe && isHostile && !targetIsPlayer && targetId) {
                auto& visited = shot->second.snipeTargets;
                if (std::ranges::find(visited, targetId) == visited.end()) {
                    visited.push_back(targetId);
                    result.canConsumeFreeze = true;
                }
            }
            if (auto* report = snapshot->nativeShot ? nullptr : ReportFor(arrow.shotId)) {
                ++report->hits;
                report->changedAt = now;
            }
        }
        arrow.effectsTaken = true;
        shot->second.applied = true;
        return result;
    }

    std::optional<BowArrowHit> BowShotState::TakeActorHit(std::uint32_t handle, double now,
        std::uint32_t targetId, bool targetIsPlayer, bool isHostile, bool predicted)
    {
        return TakeImpact(handle, now, predicted ? ImpactSource::Prediction : ImpactSource::HitData,
            targetId, targetIsPlayer, isHostile);
    }

    std::optional<BowArrowHit> BowShotState::InspectContact(std::uint32_t handle, double now,
        std::uint32_t targetId, bool targetIsPlayer, bool isHostile, bool playerOwned)
    {
        return TakeImpact(handle, now, ImpactSource::Contact, targetId, targetIsPlayer, isHostile, playerOwned);
    }

    std::optional<BowArrowHit> BowShotState::TakeTerrainImpact(std::uint32_t handle, double now)
    {
        return TakeImpact(handle, now, ImpactSource::Terrain, 0, false, false);
    }

    void BowShotState::Expire(double now)
    {
        // 날아간 화살의 적중 기한이 지나도 그 발사의 비용은 다음 주 틱에서 정산한다.
        std::erase_if(shots_, [&](const auto& entry) {
            return now >= entry.second.expiresAt && entry.second.payment != Payment::Due;
        });
        std::erase_if(arrows_, [&](const auto& entry) { return !FindShot(entry.second.shotId, now); });
    }

    void BowShotState::Reset() noexcept
    {
        shots_.clear();
        arrows_.clear();
        reports_ = {};
        magazine_.Reset();
        pendingMagazine_ = 0;
        ++epoch_;
        pools_ = {};
    }
}
