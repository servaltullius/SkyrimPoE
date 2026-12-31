#include "PCH.h"
#include "runtime/BowGemRuntime.h"
#include "runtime/BowExpansionRuntime.h"
#include "runtime/ColdBowRuntime.h"
#include "runtime/BladePillarRuntime.h"

#include "core/DamageConversion.h"
#include "core/ArrowRain.h"
#include <unordered_map>
#include <deque>
#include "core/MapSystem.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/FragmentRuntime.h"
#include "runtime/BowProjectileRuntime.h"
#include "runtime/FormIds.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/MetaRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SoundEffects.h"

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
            std::uint64_t id;
            double waitSec;
            bool chargeHeard{};

            // 맞은 적을 따라다닌다. 적이 사라졌으면 맞은 자리다.
            [[nodiscard]] RE::NiPoint3 Position() const
            {
                const auto actor = attachment.get();
                return actor && BowCombatRuntime::SamePlace(actor.get(), source) ? actor->GetPosition() + attachmentOffset : origin;
            }
        };
        std::mutex g_stormcallerMutex;
        std::vector<PendingStormcallerBolt> g_stormcallerBolts;
        std::uint64_t g_stormcallerEpoch = 0;
        std::uint64_t g_nextStormcallerId = 0;
        double g_stormcallerTime = 0.0;

        struct PendingRain
        {
            Core::ArrowRainPlan plan;
            std::shared_ptr<const Core::BowShotSnapshot> shot;
            Core::BowLaunchSource source;
            Core::BowCriticalHit critical;
            double damage{}, travel{}, started{};
            double replacedAt = std::numeric_limits<double>::infinity();
            float height{};
            struct Drop { Core::ArrowRainImpact impact; bool visual{}; };
            std::vector<Drop> drops;
            unsigned next{}, nextVisual{};
            std::unordered_map<RE::FormID, double> lastHit;
        };
        // Only the main tick advances a rain. Reset drops ownership under the queue lock.
        std::shared_ptr<PendingRain> g_rain;
        std::vector<std::shared_ptr<PendingRain>> g_hailstorms;
        std::deque<std::shared_ptr<PendingRain>> g_waitingRains;

        bool RainActive(const Core::RainRelease& release)
        {
            return release.paid && release.generation == CombatHooks::CombatGeneration() &&
                !MapDeviceRuntime::IsDeathEscapeInFlight() && !MapDeviceRuntime::IsUninstallCleanupActive() &&
                release.run == MapDeviceRuntime::GetActiveRunId() &&
                (!release.run || MapDeviceRuntime::IsRunRewardable(release.run));
        }

        // 활 젬은 늘 스킬 칸에 연결돼 있어 2차 효과도 패시브의 증가를 받는다(결정 410). target이 없으면 대상 조건은 뺀다.
        NativeHitDamage NativeDamage(const Core::BowShotSnapshot& shot, RE::Actor* target, const Core::DamagePacket& base,
            const Core::StatSnapshot& snapshot, const Core::TargetCriticalBonus& critical = {}, double piercedEnemies = 0.0)
        {
            if (!snapshot.poe2Passives) return { base, base, base.TotalAverage() };
            const bool area = shot.rain || shot.PlacesField() || shot.gemStats->coneImpact ||
                              shot.gemStats->effect == Core::BowGemEffect::PoisonBurst ||
                              shot.gemStats->effect == Core::BowGemEffect::StormcallerBolt ||
                              shot.gemStats->effect == Core::BowGemEffect::FreezeShatter || shot.gemStats->snipe.has_value();
            auto support = shot.supports.supportDamage;
            if (shot.rain && shot.rain->paid && shot.rain->frenzy) {
                const auto& p = snapshot.passiveAilments.weaponNodes;
                support.frenzyFirePct = p.frenzyFirePct;
                support.frenzyColdPct = p.frenzyColdPct;
                support.frenzyLightningPct = p.frenzyLightningPct;
            }
            return ResolveNativeHit(target, base, snapshot, { .attack = true, .projectile = true, .area = area,
                .channelling = shot.gemStats->snipe.has_value(), .piercedEnemies = piercedEnemies,
                .supportDamage = support, .warcry = shot.empowerment.value_or(Core::WarcryEmpowerment{}) }, false, false,
                shot.supports.dealNoElemental, shot.supports.dealNoChaos, critical);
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

        void LightningBeams(const Core::BowArrowHit& hit, RE::Actor* direct, const RE::NiPoint3& point,
            double skyrimDamage, const Core::DataPack& pack, const Core::StatSnapshot& snapshot)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto& shot = *hit.shot;
            const auto& stats = *shot.gemStats;
            const float radius = static_cast<float>(stats.radiusSkyrim * shot.supports.AttackRadiusMultiplier(snapshot));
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
                    if (SecondaryHit(shot, current.get(), skyrimDamage, hit.criticalHit, pack, snapshot,
                            distance, Core::BowAfterChainDamageMult(hit, hop)) && SaveLoad::IsTestSessionOpen()) {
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

        void AdvanceOneRain(RE::PlayerCharacter*, const Core::DataPack&, const std::shared_ptr<PendingRain>&, double);

        void AdvanceRain(RE::PlayerCharacter* player, const Core::DataPack& pack)
        {
            std::vector<std::shared_ptr<PendingRain>> due;
            double now;
            {
                std::scoped_lock lock(g_stormcallerMutex);
                // Replace only when the next rain actually begins. Rapid shooting
                // must not restart the 1.2s delay of every earlier paid release.
                while (!g_waitingRains.empty()) {
                    const auto& next = g_waitingRains.front();
                    if (next->started + next->plan.firstImpactDelaySec > g_stormcallerTime) break;
                    // A tick can straddle the final impact before replacement.
                    // Drain the old rain up to the exclusive cutoff, even across multiple swaps.
                    if (g_rain) due.push_back(g_rain);
                    g_rain = next;
                    g_waitingRains.pop_front();
                }
                for (const auto& waiting : g_waitingRains) {
                    if (waiting->started + waiting->plan.firstImpactDelaySec > g_stormcallerTime + waiting->plan.fallSec) break;
                    due.push_back(waiting);
                }
                if (g_rain) due.push_back(g_rain);
                due.insert(due.end(), g_hailstorms.begin(), g_hailstorms.end());
                now = g_stormcallerTime;
            }
            for (const auto& rain : due) {
                AdvanceOneRain(player, pack, rain, now - rain->started);
            }
        }

        void AdvanceOneRain(RE::PlayerCharacter* player, const Core::DataPack& pack,
            const std::shared_ptr<PendingRain>& rain, double elapsed)
        {
            const auto& plan = rain->plan;
            const auto& shot = *rain->shot;
            const auto valid = [&] {
                return !player->IsDead() && RainActive(*shot.rain) &&
                    BowCombatRuntime::SamePlace(player, rain->source);
            };
            while (valid() && rain->nextVisual < rain->drops.size()) {
                auto& cue = rain->drops[rain->nextVisual];
                const auto lead = cue.impact.offsetSec - elapsed;
                if (lead > plan.fallSec || rain->started + cue.impact.offsetSec >= rain->replacedAt) break;
                ++rain->nextVisual;
                if (lead < plan.fallSec - 0.10) continue;
                const auto& pos = cue.impact.position;
                const RE::NiPoint3 at{static_cast<float>(pos.x), static_cast<float>(pos.y), rain->height};
                // Every arrow of a rain comes in from the side it was shot from.
                const auto& bow = rain->source.origin;
                const RE::NiPoint3 forward{static_cast<float>(plan.center.x) - bow[0], static_cast<float>(plan.center.y) - bow[1], 0.0f};
                cue.visual = plan.outward ? ModelEffects::Play(ModelEffects::kHailstorm, at, 1.0f, 2.4f, forward) :
                    ModelEffects::Play(ModelEffects::kArrowRain, at, 1.0f, 2.05f, forward);
                SoundEffects::Play(plan.outward ? Core::SoundCue::HailFall : Core::SoundCue::ArrowFall, at);
            }
            while (valid() && rain->next < rain->drops.size()) {
                const auto& cue = rain->drops[rain->next];
                const auto* drop = &cue.impact;
                if (rain->started + drop->offsetSec >= rain->replacedAt) break;
                if (elapsed < drop->offsetSec) return;
                ++rain->next;
                if (SaveLoad::IsTestSessionOpen()) {
                    ++g_counts.rainArrows;
                    if (cue.visual) ++g_counts.rainArrowsDrawn;
                }
                const RE::NiPoint3 at{static_cast<float>(drop->position.x),
                    static_cast<float>(drop->position.y), rain->height};
                const float radius = static_cast<float>(plan.impactRadiusSkyrim);
                SoundEffects::Play(plan.outward ? Core::SoundCue::HailHit : Core::SoundCue::ArrowHit, at);
                if (!cue.visual) SkillExecution::SpawnHarmlessVfx(at, plan.outward ? FormIds::kVfxIceNova : FormIds::kVfxSlamBurst, {}, radius / 140.0f);
                for (const auto& enemy : SkillExecution::CollectHostileTargets(player, at, radius)) {
                    if (!valid()) break;
                    if (!enemy || !BowCombatRuntime::SamePlace(enemy.get(), rain->source)) continue;
                    const auto id = enemy->GetFormID();
                    const auto last = rain->lastHit.find(id);
                    if (last != rain->lastHit.end() &&
                        drop->offsetSec - last->second + 1e-9 < plan.minimumTargetHitIntervalSec) continue;
                    if (SecondaryHit(shot, enemy.get(), rain->damage, rain->critical, pack, *shot.stats,
                            rain->travel, 1.0)) rain->lastHit[id] = drop->offsetSec;
                }
            }
            std::scoped_lock lock(g_stormcallerMutex);
            if (g_rain == rain) g_rain.reset();
            else if (plan.outward) std::erase(g_hailstorms, rain);
            else std::erase(g_waitingRains, rain);
        }

        // 아직 떨어지지 않은 번개마다 충전 연출을 잇는다. g_stormcallerMutex를 잡은 채 부른다.
        void DrawStormcallerCharges()
        {
            // 땅에 박힌 화살은 빛이 바닥에 반쯤 묻히지 않게 조금 띄운다.
            constexpr float kGroundLift = 12.0f;
            for (auto& bolt : g_stormcallerBolts) {
                const Core::StormCharge charge{ bolt.waitSec, bolt.dueAt - g_stormcallerTime };
                auto at = bolt.Position();
                if (!bolt.attachment) at.z += kGroundLift;
                ProjectileRuntime::DrawStormCharge(bolt.id, at, charge);
                if (!bolt.chargeHeard && charge.Audible()) {
                    bolt.chargeHeard = true;
                    SoundEffects::Play(SoundEffects::SoundCue::StormCharge, at);
                }
            }
        }

        void ResolveStormcallerBolt(RE::PlayerCharacter* player, const PendingStormcallerBolt& pending, const Core::DataPack& pack)
        {
            const auto& shot = *pending.shot;
            const auto& stats = *shot.gemStats;
            const auto& bolt = *stats.stormcallerBolt;
            const auto origin = pending.Position();
            const double radiusMult = shot.supports.AttackRadiusMultiplier(*shot.stats);
            const float radius = static_cast<float>(stats.radiusSkyrim * radiusMult);
            ProjectileRuntime::DrawSkyBolt(origin, radius);
            ProjectileRuntime::DrawLinger(Core::LingerKind::Storm, origin, radius);

            const bool testing = SaveLoad::IsTestSessionOpen();
            if (testing) ++g_counts.stormcallerBolts;
            const auto targets = NearestUnvisited(player, origin, radius, {});
            std::unordered_set<RE::FormID> shocked;
            Core::AilmentInstance strongest;
            for (const auto& target : targets) {
                Core::AilmentInstance applied;
                if (SecondaryHit(shot, target.get(), pending.damage, pending.critical, pack, *shot.stats,
                        pending.travel, 1.0, &applied) && testing) {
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
            const float spreadRadius = static_cast<float>(bolt.shockRadiusSkyrim * radiusMult);
            // 감전이 옮겨 가는 적에게 줄기를 잇는다. 떼로 옮으면 가까운 몇에게만 그린다.
            unsigned drawn{};
            for (const auto& target : NearestUnvisited(player, origin, spreadRadius, shocked)) {
                if (!AilmentRuntime::ApplySpreadShock(target.get(), strongest)) continue;
                if (testing) ++g_counts.stormcallerShocksSpread;
                if (drawn++ < 5)
                    ProjectileRuntime::DrawArcBolt(origin + RE::NiPoint3{ 0.0f, 0.0f, 40.0f }, ProjectileGeometry::ActorAimCenter(target.get()));
            }
        }
    }

    double GasPoisonBase(const Core::BowShotSnapshot& shot, RE::Actor* target, double skyrimDamage, const Core::DataPack& pack)
    {
        const auto poe = Core::MapSystem::EstimateVanillaHitPoe(skyrimDamage, shot.stats->exileLevel, pack);
        const auto packet = NativeDamage(shot, target,
            Core::BowSecondaryHitPacket(*shot.gemStats, poe, shot.supports, shot.weaponHit), *shot.stats).ailments;
        return packet.byType[static_cast<std::size_t>(Core::DamageType::Physical)].Average() +
               packet.byType[static_cast<std::size_t>(Core::DamageType::Chaos)].Average();
    }

    bool SecondaryHit(const Core::BowShotSnapshot& shot, RE::Actor* target, double skyrimDamage, const Core::BowCriticalHit& roll,
        const Core::DataPack& pack, const Core::StatSnapshot& snapshot, double travel, double hitDamageMult,
        Core::AilmentInstance* shock, bool aimed, double piercedEnemies)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!SkillExecution::CanDamageTarget(player, target, aimed)) return false;
        const bool critical = roll.critical;
        const auto generation = CombatHooks::CombatGeneration();
        const auto native = NativeDamage(shot, target, Core::BowSecondaryHitPacket(*shot.gemStats, skyrimDamage, shot.supports, shot.weaponHit),
            snapshot, roll.targetBonus, piercedEnemies);
        const auto& damage = native.hit;
        const auto strongest = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
        const auto dominant = static_cast<Core::DamageType>(strongest - damage.byType.begin());
        const auto life = PassiveRuntime::TargetLife(target);
        double dealt = 0.0, physicalDealt = 0.0;
        const auto hitDamage = damage.TotalAverage() * hitDamageMult *
            Core::ProjectileHitFactor(snapshot.passiveAilments.Proximity(), travel);
        if (!SkillExecution::DealDirectSkillDamage(target, hitDamage, dominant, aimed, false, false,
                Core::PhysicalDamageFraction(damage), &damage, &shot.supports.penetrationPct, &snapshot, true, &dealt,
                SkillExecution::Origin::SecondaryAttack, std::nullopt, &physicalDealt)) return false;
        PassiveRuntime::RecordHit({ target, critical, true, &snapshot, generation, native.openingLife });
        // 추가 공격은 무기 결정타를 반복하지 않지만 1.0 재의 전령 초과 처치에는 해당한다.
        auto ailmentDamage = native.ailments;
        const double poePerPoint = Core::MapSystem::EstimateVanillaHitPoe(1.0, snapshot.exileLevel, pack);
        for (auto& range : ailmentDamage.byType) { range.min *= poePerPoint; range.max *= poePerPoint; }
        auto modifiers = shot.gemStats->effectAilments;
        modifiers.poisonChancePct = shot.supports.poisonChancePct;
        modifiers.heavyStunCharges = shot.supports.heavyStunCharges;
        modifiers.cannotPoison = shot.supports.dealNoChaos;
        modifiers.projectile = true;
        modifiers.damageOverTimeScale = AilmentRuntime::VanillaHitDamageScale(snapshot.exileLevel);
        modifiers.damageDealtPoe = dealt * poePerPoint;
        PassiveRuntime::RecordAttackRecovery(snapshot, modifiers.hand, physicalDealt * poePerPoint * modifiers.damageOverTimeScale);
        const auto ailments = AilmentRuntime::ApplyPlayerHitAilments(target, ailmentDamage, critical, AilmentRuntime::HitKind::Attack,
            0.0, false, 0.0, 0.0, 0.0, false, shot.projectileAilmentChanceIncPct, modifiers, &shot.supports.penetrationPct, true, life,
            generation, shot.stats);
        if (shot.prepared && shot.prepared->ice) BowExpansionRuntime::IceHit(shot, target, skyrimDamage, roll);
        if (shock && ailments.appliedShock) *shock = ailments.shock;
        if (critical) MetaRuntime::ReportCrit(target, ailmentDamage.TotalAverage(), false);
        return true;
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
        if (directTarget && shot.prepared && shot.prepared->ice)
            BowExpansionRuntime::IceHit(shot, directTarget, scaledSkyrimDamage, hit.criticalHit);
        ProjectileRuntime::DrawBowHit(hit, point, direction, directTarget != nullptr);
        switch (stats.effect) {
        case Core::BowGemEffect::OilGrenade:
        case Core::BowGemEffect::GasArrow:
        case Core::BowGemEffect::TornadoShot:
            break; // the release was handled at the ground contact
        case Core::BowGemEffect::IncendiaryShot:
            if (directTarget) FragmentRuntime::Land(hit, directTarget->GetFormID(), true);
            else if (!shot.supports.dealNoElemental && shot.releaseRun == MapDeviceRuntime::GetActiveRunId())
                BowExpansionRuntime::IgniteArea(point, 0, shot.releaseGeneration);
            break;
        case Core::BowGemEffect::Snipe:
            ColdBowRuntime::Explode(hit, directTarget, point, scaledSkyrimDamage, pack);
            break;
        case Core::BowGemEffect::Fragments:
            if (directTarget) FragmentRuntime::Land(hit, directTarget->GetFormID(), true);
            break;
        case Core::BowGemEffect::FreezeShatter:
            break;
        case Core::BowGemEffect::Hailstorm:
        case Core::BowGemEffect::ArrowRain: {
            if (!shot.rain || !RainActive(*shot.rain) || !std::isfinite(point.z)) break;
            const auto plan = stats.IsHail() ? Core::MakeHailPlan({point.x, point.y}, shot.rain->loadedBolts,
                shot.supports.additionalProjectiles + shot.rain->extraRain,
                shot.supports.AttackRadiusMultiplier(snapshot)) : Core::MakeArrowRainPlan({
                .center = {point.x, point.y}, .baseArrows = stats.count,
                .additionalArrows = shot.supports.additionalProjectiles,
                .increasedArrowCountPct = shot.rain->bowRainIncreasedPct,
                .consumedFrenzy = shot.rain->frenzy,
                .projectileSpeedMultiplier = std::max(0.1, 1.0 +
                    (snapshot.passiveAilments.projectileSpeedIncPct + stats.arrowSpeedIncPct) / 100.0),
                .radiusMultiplier = shot.supports.AttackRadiusMultiplier(snapshot),
                .doubleFrenzyBenefit = shot.rain->doubledFrenzy });
            if (!plan) break;
            auto rain = std::make_shared<PendingRain>();
            rain->plan = *plan;
            static std::mt19937 rng{std::random_device{}()};
            std::uniform_real_distribution<double> unit;
            rain->drops.reserve(plan->arrowCount);
            for (unsigned i = 0; i < plan->arrowCount; ++i) {
                const auto impact = plan->ImpactAt(i, unit(rng), unit(rng));
                if (!impact) break;
                rain->drops.push_back({*impact});
            }
            rain->shot = hit.shot;
            rain->source = hit.flight.source;
            rain->critical = hit.criticalHit;
            rain->damage = scaledSkyrimDamage * shot.supports.areaDamageMult;
            rain->travel = hit.flight.travel.Total();
            rain->height = directTarget ? directTarget->GetPosition().z : point.z;
            std::scoped_lock lock(g_stormcallerMutex);
            if (shot.rain->generation != CombatHooks::CombatGeneration()) break;
            rain->started = g_stormcallerTime;
            if (stats.IsHail()) g_hailstorms.push_back(std::move(rain));
            else {
                auto& previous = g_waitingRains.empty() ? g_rain : g_waitingRains.back();
                if (previous) previous->replacedAt = rain->started + plan->firstImpactDelaySec;
                g_waitingRains.push_back(std::move(rain));
            }
            break;
        }
        case Core::BowGemEffect::LightningBeams:
            LightningBeams(hit, directTarget, point, scaledSkyrimDamage, pack, snapshot);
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
            const float radius = static_cast<float>(stats.radiusSkyrim * shot.supports.AttackRadiusMultiplier(snapshot));
            ProjectileRuntime::DrawPoisonBurst(point, radius);
            const double poe = Core::MapSystem::EstimateVanillaHitPoe(scaledSkyrimDamage * shot.supports.areaDamageMult,
                snapshot.exileLevel, pack);
            const auto packet = NativeDamage(shot, nullptr, Core::BowPrimaryAilmentPacket(stats, poe, shot.supports, shot.weaponHit), snapshot).ailments;
            const double base = (packet.byType[static_cast<std::size_t>(Core::DamageType::Physical)].Average() +
                                 packet.byType[static_cast<std::size_t>(Core::DamageType::Chaos)].Average()) *
                                std::max(0.0, 1.0 + stats.effectAilments.poisonEffectMorePct / 100.0);
            auto applyPoison = [&](RE::Actor* actor) {
                // 폭발의 기초 피해는 공통이지만 근접 전투 보조의 거리는 맞은 적마다 다르다.
                const auto& support = shot.supports.supportDamage;
                double proximity = 1.0;
                if (support.closeCombatPct > 0.0) {
                    const auto at = player->GetPosition();
                    const auto to = actor->GetPosition();
                    proximity = support.CloseCombatMultiplier(Core::CloseCombatDistanceMetres(support,
                        {at.x, at.y, at.z}, {to.x, to.y, to.z}));
                }
                if (AilmentRuntime::ApplyBowPoison(actor, base * proximity, stats.poisonDurationSec * support.durationMult, snapshot) &&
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
            const double duration = bolt.delaySec * shot.supports.supportDamage.durationMult * std::max(0.0, 1.0 + snapshot.passiveAilments.skillDurationIncPct / 100.0);
            const double damage = scaledSkyrimDamage * bolt.attackDamageMult / stats.attackDamageMult * shot.supports.areaDamageMult;
            std::scoped_lock lock(g_stormcallerMutex);
            g_stormcallerBolts.push_back({ hit.shot, directTarget ? directTarget->GetHandle() : RE::ActorHandle{},
                point, directTarget ? point - directTarget->GetPosition() : RE::NiPoint3{},
                hit.flight.source, run, g_stormcallerTime + duration, damage, hit.criticalHit, hit.flight.travel.Total(),
                g_nextStormcallerId++, duration });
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
            DrawStormcallerCharges();
        }
        for (const auto& bolt : due) ProjectileRuntime::EndStormCharge(bolt.id);
        AdvanceRain(player, pack);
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
        g_waitingRains.clear();
        g_hailstorms.clear();
        g_rain.reset();
    }

    void ApplyShardHit(const Core::BowShotSnapshot& shot, RE::Actor* target, double scaledSkyrimDamage, const Core::BowCriticalHit& critical,
        const Core::DataPack& pack, const Core::StatSnapshot& snapshot, double distance)
    {
        if (SecondaryHit(shot, target, scaledSkyrimDamage, critical, pack, snapshot, distance, 1.0) &&
            SaveLoad::IsTestSessionOpen()) ++g_counts.shardHits;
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
