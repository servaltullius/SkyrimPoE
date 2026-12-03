#include "PCH.h"
#include "runtime/BowGemRuntime.h"

#include "core/DamageConversion.h"
#include "core/MapSystem.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/FormIds.h"
#include "runtime/MetaRuntime.h"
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

        void ConvertPassives(Core::DamagePacket& damage, const Core::StatSnapshot& snapshot)
        {
            if (snapshot.poe2Passives) {
                Core::ConvertGlobalHitDamage(damage, snapshot.passiveAilments, false);
                if (snapshot.passiveAilments.dealOnlyFire) Core::RestrictToFire(damage);
            }
        }

        bool ElementalHit(const Core::BowShotSnapshot& shot, RE::Actor* target, double skyrimDamage, bool critical,
            const Core::DataPack& pack, const Core::StatSnapshot& snapshot)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!SkillExecution::CanDamageTarget(player, target, false)) return false;
            auto damage = Core::BowSecondaryHitPacket(*shot.gemStats, skyrimDamage, shot.supports);
            ConvertPassives(damage, snapshot);
            const auto strongest = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
            const auto dominant = static_cast<Core::DamageType>(strongest - damage.byType.begin());
            if (!SkillExecution::DealDirectSkillDamage(target, damage.TotalAverage(), dominant, false, false, false,
                    Core::PhysicalDamageFraction(damage), &damage, &shot.supports.penetrationPct, &snapshot)) return false;
            // 실제 추가 공격은 전령의 무기 결정타에서 제외되며 원소 상태 이상 에너지는 만든다.
            const double poeDamage = Core::MapSystem::EstimateVanillaHitPoe(skyrimDamage, snapshot.exileLevel, pack);
            auto ailmentDamage = Core::BowSecondaryHitPacket(*shot.gemStats, poeDamage, shot.supports);
            ConvertPassives(ailmentDamage, snapshot);
            AilmentRuntime::ApplyPlayerHitAilments(target, ailmentDamage, critical, AilmentRuntime::HitKind::Attack,
                0.0, false, 0.0, 0.0, 0.0, false, shot.projectileAilmentChanceIncPct, {}, &shot.supports.penetrationPct, true);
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
            double skyrimDamage, bool critical, const Core::DataPack& pack, const Core::StatSnapshot& snapshot)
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
                for (unsigned hop = 0; ; ++hop) {
                    const auto to = ProjectileGeometry::ActorAimCenter(current.get());
                    ProjectileRuntime::DrawArcBolt(from, to);
                    if (ElementalHit(shot, current.get(), skyrimDamage, critical, pack, snapshot) && SaveLoad::IsTestSessionOpen()) {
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
            LightningBeams(shot, directTarget, point, scaledSkyrimDamage, hit.critical, pack, snapshot);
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
                if (ProjectileRuntime::LaunchBowIceShard(hit, group, directTarget, point, dir, 1.0 + speed(engine), scaledSkyrimDamage) &&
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
            auto packet = Core::BowPrimaryAilmentPacket(stats, poe, shot.supports);
            ConvertPassives(packet, snapshot);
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
        }
    }

    void ApplyShardHit(const Core::BowShotSnapshot& shot, RE::Actor* target, double scaledSkyrimDamage, bool critical,
        const Core::DataPack& pack, const Core::StatSnapshot& snapshot)
    {
        if (ElementalHit(shot, target, scaledSkyrimDamage, critical, pack, snapshot) && SaveLoad::IsTestSessionOpen()) ++g_counts.shardHits;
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
