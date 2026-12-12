#include "PCH.h"
#include "runtime/BowGemRuntime.h"
#include "runtime/BladePillarRuntime.h"

#include "core/DamageConversion.h"
#include "core/MapSystem.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/BowProjectileRuntime.h"
#include "runtime/FormIds.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/MetaRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"

#include <algorithm>
#include <numbers>
#include <random>
#include <unordered_set>

namespace SkyrimPoE::Runtime::BowGemRuntime
{
    namespace
    {
        BowGemEffectCount g_counts;  // 적중 처리와 AutoTest 모두 주 스레드
        std::weak_ptr<Core::BowShardGroup> g_probeGroup;
        RE::NiPoint3 g_probeForward{};
        double g_minYaw{}, g_maxYaw{};

        struct PendingStormcallerBolt
        {
            std::shared_ptr<const Core::BowShotSnapshot> shot;
            RE::ActorHandle attachment;
            RE::NiPoint3 origin, attachmentOffset;
            Core::BowLaunchSource source;
            std::uint64_t mapRun;
            double dueAt;
            double damage;
            Core::BowCriticalHit critical;
            double travel;
        };
        std::mutex g_stormcallerMutex;
        std::vector<PendingStormcallerBolt> g_stormcallerBolts;
        std::uint64_t g_stormcallerEpoch = 0;
        double g_stormcallerTime = 0.0;

        // 활 젬은 늘 스킬 칸에 연결돼 있어 2차 효과도 패시브의 증가를 받는다(결정 410). target이 없으면 대상 조건은 뺀다.
        NativeHitDamage NativeDamage(const Core::BowShotSnapshot& shot, RE::Actor* target, const Core::DamagePacket& base,
            const Core::StatSnapshot& snapshot, const Core::TargetCriticalBonus& critical = {})
        {
            if (!snapshot.poe2Passives) return { base, base, base.TotalAverage() };
            const bool area = shot.gemStats->effect == Core::BowGemEffect::PoisonBurst ||
                              shot.gemStats->effect == Core::BowGemEffect::StormcallerBolt;
            return ResolveNativeHit(target, base, snapshot, { .attack = true, .projectile = true, .area = area }, false, false,
                shot.supports.dealNoElemental, shot.supports.dealNoChaos, critical);
        }

        bool ElementalHit(const Core::BowShotSnapshot& shot, RE::Actor* target, double skyrimDamage, const Core::BowCriticalHit& roll,
            const Core::DataPack& pack, const Core::StatSnapshot& snapshot, double travel, Core::AilmentInstance* shock = nullptr)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!SkillExecution::CanDamageTarget(player, target, false)) return false;
            const bool critical = roll.critical;
            const auto native = NativeDamage(shot, target, Core::BowSecondaryHitPacket(*shot.gemStats, skyrimDamage, shot.supports),
                snapshot, roll.targetBonus);
            const auto& damage = native.hit;
            const auto strongest = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
            const auto dominant = static_cast<Core::DamageType>(strongest - damage.byType.begin());
            const auto life = PassiveRuntime::TargetLife(target);
            double dealt = 0.0;
            const auto hitDamage = damage.TotalAverage() * Core::ProjectileHitFactor(snapshot.passiveAilments.Proximity(), travel);
            if (!SkillExecution::DealDirectSkillDamage(target, hitDamage, dominant, false, false, false,
                    Core::PhysicalDamageFraction(damage), &damage, &shot.supports.penetrationPct, &snapshot, true, &dealt)) return false;
            PassiveRuntime::RecordHit(critical, &snapshot);
            // 실제 추가 공격은 전령의 무기 결정타에서 제외되며 원소 상태 이상 에너지는 만든다.
            auto ailmentDamage = native.ailments;
            const double poePerPoint = Core::MapSystem::EstimateVanillaHitPoe(1.0, snapshot.exileLevel, pack);
            for (auto& range : ailmentDamage.byType) { range.min *= poePerPoint; range.max *= poePerPoint; }
            auto modifiers = shot.gemStats->stormcallerBolt ?
                shot.gemStats->stormcallerBolt->ailments : Core::SkillAilmentModifiers{};
            modifiers.poisonChancePct = shot.supports.poisonChancePct;
            modifiers.heavyStunCharges = shot.supports.heavyStunCharges;
            modifiers.cannotPoison = shot.supports.dealNoChaos;
            modifiers.projectile = true;
            modifiers.damageDealtPoe = dealt * poePerPoint;
            PassiveRuntime::RecordAttackRecovery(snapshot, modifiers.hand, dealt * poePerPoint * Core::PhysicalDamageFraction(damage));
            const auto ailments = AilmentRuntime::ApplyPlayerHitAilments(target, ailmentDamage, critical, AilmentRuntime::HitKind::Attack,
                0.0, false, 0.0, 0.0, 0.0, false, shot.projectileAilmentChanceIncPct, modifiers, &shot.supports.penetrationPct, true, life);
            if (shock && ailments.appliedShock) *shock = ailments.shock;
            if (critical) MetaRuntime::ReportCrit(target, ailmentDamage.TotalAverage(), false);
            return true;
        }

        std::vector<RE::NiPointer<RE::Actor>> NearestUnvisited(RE::PlayerCharacter* player, const RE::NiPoint3& from,
            float radius, const std::unordered_set<RE::FormID>& visited)
        {
            std::vector<RE::NiPointer<RE::Actor>> candidates;
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists || !player || !(radius > 0.0f)) return candidates;
            const auto* cell = player->GetParentCell();
            const auto* world = player->GetWorldspace();
            // 번개 줄기는 공중에서 몸통으로 연결된다. 지면 효과용 발밑 높이 제한은 적용하지 않는다.
            for (const auto& handle : lists->highActorHandles) {
                auto actor = handle.get();
                if (!actor || visited.contains(actor->GetFormID()) ||
                    (actor->GetParentCell() != cell && (!world || actor->GetWorldspace() != world)) ||
                    ProjectileGeometry::ActorAimCenter(actor.get()).GetDistance(from) > radius ||
                    !SkillExecution::CanDamageTarget(player, actor.get(), false)) continue;
                candidates.push_back(std::move(actor));
            }
            std::ranges::sort(candidates, {}, [&](const auto& actor) {
                return std::pair{ ProjectileGeometry::ActorAimCenter(actor.get()).GetDistance(from), actor->GetFormID() };
            });
            return candidates;
        }

        void LightningBeams(const Core::BowShotSnapshot& shot, RE::Actor* direct, const RE::NiPoint3& point,
            double skyrimDamage, const Core::BowCriticalHit& critical, const Core::DataPack& pack, const Core::StatSnapshot& snapshot)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto& stats = *shot.gemStats;
            const float radius = static_cast<float>(stats.radiusSkyrim * shot.supports.areaMult);
            std::unordered_set<RE::FormID> visited;
            if (direct) visited.insert(direct->GetFormID());
            auto roots = NearestUnvisited(player, point, radius, visited);
            if (roots.size() > stats.count) roots.resize(stats.count);
            // 각 줄기의 첫 표적을 먼저 확보해 앞 줄기의 연쇄가 다른 줄기의 첫 표적을 빼앗지 않게 한다.
            for (const auto& root : roots) visited.insert(root->GetFormID());
            for (auto current : roots) {
                auto from = point;
                double distance = 0.0;
                for (unsigned hop = 0; ; ++hop) {
                    const auto to = ProjectileGeometry::ActorAimCenter(current.get());
                    distance += to.GetDistance(from);
                    ProjectileRuntime::DrawArcBolt(from, to);
                    BladePillarRuntime::OnLightningBeam(from, to);
                    if (ElementalHit(shot, current.get(), skyrimDamage, critical, pack, snapshot, distance) && SaveLoad::IsTestSessionOpen()) {
                        ++g_counts.lightningHits;
                    }
                    if (hop >= stats.beamChains + shot.supports.chainCount) break;
                    auto next = NearestUnvisited(player, to, radius, visited);
                    if (next.empty()) break;
                    current = next.front();
                    visited.insert(current->GetFormID());
                    from = to;
                }
            }
        }

        void ResolveStormcallerBolt(RE::PlayerCharacter* player, const PendingStormcallerBolt& pending, const Core::DataPack& pack)
        {
            const auto& shot = *pending.shot;
            const auto& stats = *shot.gemStats;
            const auto& bolt = *stats.stormcallerBolt;
            auto origin = pending.origin;
            if (const auto actor = pending.attachment.get(); actor && BowCombatRuntime::SamePlace(actor.get(), pending.source)) {
                origin = actor->GetPosition() + pending.attachmentOffset;
            }
            constexpr float kBoltVisualHeight = 200.0f;
            ProjectileRuntime::DrawArcBolt(origin + RE::NiPoint3{0.0f, 0.0f, kBoltVisualHeight}, origin);

            const bool testing = SaveLoad::IsTestSessionOpen();
            if (testing) ++g_counts.stormcallerBolts;
            const float radius = static_cast<float>(stats.radiusSkyrim * shot.supports.areaMult);
            const auto targets = NearestUnvisited(player, origin, radius, {});
            std::unordered_set<RE::FormID> shocked;
            Core::AilmentInstance strongest;
            for (const auto& target : targets) {
                Core::AilmentInstance applied;
                if (ElementalHit(shot, target.get(), pending.damage, pending.critical, pack, *shot.stats, pending.travel, &applied) && testing) {
                    ++g_counts.stormcallerHits;
                }
                if (applied.remaining > 0.0) {
                    shocked.insert(target->GetFormID());
                    if (std::pair{applied.magnitude, applied.remaining} > std::pair{strongest.magnitude, strongest.remaining}) {
                        strongest = applied;
                    }
                }
            }
            if (shocked.empty()) return;
            const float spreadRadius = static_cast<float>(bolt.shockRadiusSkyrim * shot.supports.areaMult);
            for (const auto& target : NearestUnvisited(player, origin, spreadRadius, shocked)) {
                if (AilmentRuntime::ApplySpreadShock(target.get(), strongest) && testing) ++g_counts.stormcallerShocksSpread;
            }
        }
    }

    void ApplyImpact(const Core::BowArrowHit& hit, RE::Actor* directTarget, const RE::NiPoint3& point,
        const RE::NiPoint3& direction, double scaledSkyrimDamage, const Core::DataPack& pack,
        const Core::StatSnapshot& snapshot)
    {
        if (!hit.applyEffects || !hit.shot || !hit.shot->gemStats || !(scaledSkyrimDamage > 0.0)) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead() || (directTarget && SkillExecution::IsAllyOfPlayer(player, directTarget))) return;
        const auto& shot = *hit.shot;
        const auto& stats = *shot.gemStats;
        switch (stats.effect) {
        case Core::BowGemEffect::LightningBeams:
            LightningBeams(shot, directTarget, point, scaledSkyrimDamage, hit.criticalHit, pack, snapshot);
            break;
        case Core::BowGemEffect::IceShards: {
            if (!directTarget) break;
            static std::mt19937 engine(std::random_device{}());
            std::uniform_real_distribution<double> speed(-stats.shardSpeedVariation, stats.shardSpeedVariation);
            const unsigned count = stats.count + shot.supports.additionalProjectiles;
            const auto group = std::make_shared<Core::BowShardGroup>(directTarget->GetFormID());
            if (SaveLoad::IsTestSessionOpen()) {
                g_probeGroup = group;
                g_probeForward = direction;
                g_counts.shardDirections = 0;
                g_counts.shardSpreadDeg = 0.0;
            }
            for (unsigned i = 0; i < count; ++i) {
                const auto dir = ProjectileGeometry::RotateYaw(direction, static_cast<float>(Core::IceShardYaw(stats, i, count)));
                // 맞은 지점에는 박힌 화살이 아직 남아 있을 수 있어 파편이 거기에 막힌다. 적의 몸 밖에서 내보낸다.
                const auto origin = BowProjectileRuntime::ExitPoint(directTarget, point, dir);
                if (ProjectileRuntime::LaunchBowIceShard(hit, group, directTarget, origin, dir, 1.0 + speed(engine), scaledSkyrimDamage) &&
                    SaveLoad::IsTestSessionOpen()) ++g_counts.shardsLaunched;
            }
            break;
        }
        case Core::BowGemEffect::PoisonBurst: {
            if (!directTarget || shot.supports.dealNoChaos) break;
            const float radius = static_cast<float>(stats.radiusSkyrim * shot.supports.areaMult);
            // 이미 쓰는 여진 지면 연출은 반경 140 기준이다.
            constexpr float kBurstModelRadius = 140.0f;
            SkillExecution::SpawnHarmlessVfx(point, FormIds::kVfxSlamBurst, {}, radius / kBurstModelRadius);
            const double poe = Core::MapSystem::EstimateVanillaHitPoe(scaledSkyrimDamage * shot.supports.areaDamageMult,
                snapshot.exileLevel, pack);
            const auto packet = NativeDamage(shot, nullptr, Core::BowPrimaryAilmentPacket(stats, poe, shot.supports), snapshot).ailments;
            const double base = packet.byType[static_cast<std::size_t>(Core::DamageType::Physical)].Average() +
                                packet.byType[static_cast<std::size_t>(Core::DamageType::Chaos)].Average();
            auto applyPoison = [&](RE::Actor* actor) {
                if (AilmentRuntime::ApplyBowPoison(actor, base, stats.poisonDurationSec, snapshot) &&
                    SaveLoad::IsTestSessionOpen()) ++g_counts.poisonApplications;
            };
            // 활이 맞은 적은 대형 액터 발밑 원점이 범위 밖에 있어도 폭발에 닿았다.
            if (SkillExecution::CanDamageTarget(player, directTarget, false)) applyPoison(directTarget);
            for (const auto& enemy : SkillExecution::CollectHostileTargets(player, point, radius)) {
                if (enemy.get() != directTarget) applyPoison(enemy.get());
            }
            break;
        }
        case Core::BowGemEffect::StormcallerBolt: {
            if (!stats.stormcallerBolt || !shot.stats) break;
            const auto& bolt = *stats.stormcallerBolt;
            const auto run = directTarget ? MapDeviceRuntime::GetMapActorScaling(directTarget->GetFormID()).runId : 0;
            const double duration = bolt.delaySec * std::max(0.0, 1.0 + snapshot.passiveAilments.skillDurationIncPct / 100.0);
            const double damage = scaledSkyrimDamage * bolt.attackDamageMult / stats.attackDamageMult * shot.supports.areaDamageMult;
            std::scoped_lock lock(g_stormcallerMutex);
            g_stormcallerBolts.push_back({ hit.shot, directTarget ? directTarget->GetHandle() : RE::ActorHandle{},
                point, directTarget ? point - directTarget->GetPosition() : RE::NiPoint3{},
                hit.flight.source, run, g_stormcallerTime + duration, damage, hit.criticalHit, hit.flight.travel.Total() });
            break;
        }
        }
    }

    void TickStormcallerBolts(RE::PlayerCharacter* player, double deltaSec, const Core::DataPack& pack)
    {
        std::vector<PendingStormcallerBolt> due;
        std::uint64_t epoch;
        {
            std::scoped_lock lock(g_stormcallerMutex);
            epoch = g_stormcallerEpoch;
            g_stormcallerTime += deltaSec;
            std::erase_if(g_stormcallerBolts, [&](const auto& bolt) {
                if (player->IsDead() || !BowCombatRuntime::SamePlace(player, bolt.source)) return true;
                if (bolt.dueAt > g_stormcallerTime) return false;
                due.push_back(bolt);
                return true;
            });
        }
        for (const auto& bolt : due) {
            {
                std::scoped_lock lock(g_stormcallerMutex);
                if (epoch != g_stormcallerEpoch) return;
            }
            if (MapDeviceRuntime::IsUninstallCleanupActive()) return;
            if (bolt.mapRun && !MapDeviceRuntime::IsRunRewardable(bolt.mapRun)) continue;
            ResolveStormcallerBolt(player, bolt, pack);
        }
    }

    void ResetStormcallerBolts()
    {
        std::scoped_lock lock(g_stormcallerMutex);
        ++g_stormcallerEpoch;
        g_stormcallerTime = 0.0;
        g_stormcallerBolts.clear();
    }

    void ApplyShardHit(const Core::BowShotSnapshot& shot, RE::Actor* target, double scaledSkyrimDamage, const Core::BowCriticalHit& critical,
        const Core::DataPack& pack, const Core::StatSnapshot& snapshot, double distance)
    {
        if (ElementalHit(shot, target, scaledSkyrimDamage, critical, pack, snapshot, distance) && SaveLoad::IsTestSessionOpen()) ++g_counts.shardHits;
    }

    BowGemEffectCount Counts() noexcept { return g_counts; }

    bool RecordShardDirection(const std::shared_ptr<Core::BowShardGroup>& group, const RE::NiPoint3& displacement) noexcept
    {
        if (g_probeGroup.lock() != group) return true;
        // 입사선에 대한 실제 수평 변위의 방위각. 생성 프레임의 위치 반올림은 제외한다.
        constexpr float kMinHorizontalTravel = 1.0f;
        if (std::hypot(displacement.x, displacement.y) < kMinHorizontalTravel) return false;
        const double yaw = std::atan2(displacement.x * g_probeForward.y - displacement.y * g_probeForward.x,
            displacement.x * g_probeForward.x + displacement.y * g_probeForward.y);
        if (g_counts.shardDirections == 0) g_minYaw = g_maxYaw = yaw;
        g_minYaw = std::min(g_minYaw, yaw);
        g_maxYaw = std::max(g_maxYaw, yaw);
        ++g_counts.shardDirections;
        g_counts.shardSpreadDeg = (g_maxYaw - g_minYaw) * 180.0 / std::numbers::pi;
        return true;
    }
}
