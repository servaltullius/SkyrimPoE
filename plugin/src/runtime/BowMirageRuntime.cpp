#include "PCH.h"
#include "runtime/BowMirageRuntime.h"

#include "core/HailReserve.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/ModelEffects.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SoundEffects.h"

#include <atomic>
#include <cmath>
#include <random>

namespace SkyrimPoE::Runtime::BowMirageRuntime
{
    namespace
    {
        constexpr std::uint64_t kShape = 1ULL << 62;  // 신기루의 모습. 몸에 두르는 상태의 번호와 겹치지 않는다
        constexpr float kSight = 2400;  // 신기루가 적을 찾는 거리. 이 안에 적이 있을 때만 나타난다

        struct Mirage
        {
            Core::MirageTrigger clock;
            FieldScene scene;
            std::uint64_t linked{};
            RE::NiPoint3 origin, feet;
            float yaw{};  // 겨누는 쪽
            std::uint32_t shots{};  // 쏠 때마다 시위와 팔의 모델을 새로 튼다
            Core::MirageStats data;
            Core::SkillSlot skill;
            Core::CrossbowMagazine magazine;
            Core::HailReserve hail;
            Core::GrenadeCharges grenades;
            double chargeTime{};
        };
        const Core::DataPack* pack{};
        const Core::Config* config{};
        std::mutex guard;
        Mirage mirage;
        std::atomic<bool> g_testSprint{ false };

        double Roll()
        {
            static thread_local std::mt19937 generator{std::random_device{}()};
            return std::uniform_real_distribution<double>{}(generator);
        }

        // The trigger gem owns one skill and its supports as siblings. Build a temporary
        // attack slot so supports follow the same applicability and cost rules as S7.
        bool Resolve(Mirage& current, const Core::StatSnapshot& stats, std::uint8_t index, bool crossbow)
        {
            const auto saved = SaveLoad::GetStateCopy();
            const auto& slot = saved.slots[index];
            const auto& parent = slot.gem;
            if (!slot.occupied) return false;
            auto attack = Core::MirageAttackSlot(parent, index, *pack, stats, config->enforceGemRequirements);
            if (!attack || pack->FiresBolts(attack->gem.gemId) != crossbow) return false;
            auto data = Core::ReadMirageStats(*pack, parent, stats.requiredAttributeSkillLevels, stats.SkillQuality(parent.quality));
            if (!data) return false;
            const auto& supports = stats.slotStats[index].supportDamage;
            data->duration *= stats.skillDurationMultiplier * supports.durationMult;
            data->cooldown /= std::max(0.1, 1.0 + (stats.passiveAilments.cooldownRecoveryIncPct + supports.cooldownRecoveryIncPct) / 100.0);
            current.skill = std::move(*attack);
            current.data = *data;
            return true;
        }

        double Shoot(Mirage& current, RE::PlayerCharacter* player, RE::TESObjectWEAP* weapon,
            const std::shared_ptr<const Core::StatSnapshot>& stats, std::uint64_t epoch)
        {
            constexpr double retry = 0.20;
            auto* ammo = player->GetCurrentAmmo();
            const bool bolt = weapon->IsCrossbow();
            if (!ammo || ammo->IsBolt() != bolt || !ammo->GetRuntimeData().data.projectile) return retry;
            const auto& item = current.skill.gem;
            const auto* def = pack->FindGem(item.gemId, 1);
            if (!def) return retry;
            Core::BowShotSnapshot shot;
            shot.gemStats = Core::ResolveBowGemStats(*pack, item.gemId, item.level, stats->requiredAttributeSkillLevels,
                stats->SkillQuality(item.quality));
            if (!shot.gemStats || shot.gemStats->UsesCrossbow() != bolt) return retry;
            auto& gem = *shot.gemStats;
            shot.input = {current.skill.slotIndex, Core::InputSource::Default, Core::InputDisabledReason::None,
                item.gemId, item.instanceId};
            shot.releaseGeneration = current.scene.generation;
            shot.releaseRun = current.scene.run;
            shot.mirage = true;
            shot.repeatedShot = true; // Cannot consume the player's empowered attacks, repeat or consume charges.
            shot.weaponId = weapon->GetFormID();
            shot.ammoId = ammo->GetFormID();
            shot.level = def->CalculationLevel(item.level, stats->requiredAttributeSkillLevels);
            shot.stats = stats;
            double intervalSpeed{};
            shot.supports = Core::MirageAttackSupports(current.skill, *pack, *stats, config->enforceGemRequirements, &intervalSpeed);
            shot.supports.supportDamage.closeCombatOrigin = std::array{current.origin.x, current.origin.y, current.origin.z};
            const auto& equipped = stats->weaponLocal[static_cast<std::size_t>(Core::AttackHand::Main)];
            if (EquipmentSync::MatchesRangedEffects(player, shot.weaponId, equipped)) shot.weapon = equipped;
            shot.weaponHit = stats->NativeWeaponHit(shot.weapon, true);
            const auto& p = stats->passiveAilments;
            shot.AddPassiveProjectiles(p, bolt, def->skillTypes.contains("Lightning"), Roll);
            shot.projectileAilmentChanceIncPct = stats->bowProjectileAilmentChanceIncPct;
            // Automated shots have no manual perfect-timing bonus. Attack speed sets the interval.
            shot.attackDamageMult = gem.attackDamageMult * current.data.damageMult;
            const auto speed = std::max(0.1, weapon->GetSpeed() * gem.attackSpeedMult * intervalSpeed *
                stats->NativeHits(false).AttackSpeedFactor(false));
            if (bolt) gem.effectAilments.blackfireBolt = shot.weapon.blackfire;
            if (gem.fragments) {
                if (!current.magazine.Select(shot.weaponId, item.instanceId, 1, shot.weapon.additionalBolts,
                        shot.ReloadSeconds()) || !current.magazine.Current().CanFire()) return retry;
                const Core::RangedProjectileModifiers merging{.mergingDoubleChancePct = shot.weapon.mergingDoubleChancePct};
                shot.fragments = Core::RollRangedProjectileCount(def->skillTypes,
                    static_cast<std::uint8_t>(gem.count + shot.supports.additionalProjectiles), false, merging, Roll);
                shot.supports.additionalProjectiles = 0;
                shot.supports.pierceCount = static_cast<std::uint8_t>(std::min<unsigned>(Core::kMaxPierceCount,
                    shot.supports.pierceCount + gem.fragments->pierce + (shot.weapon.pierceBolt ? 1u : 0u)));
            }
            auto& grenades = current.grenades;
            double recharge{};
            if (gem.effect == Core::BowGemEffect::OilGrenade) {
                recharge = gem.field->Recharge(p.cooldownRecoveryIncPct + shot.supports.supportDamage.cooldownRecoveryIncPct);
                auto budget = grenades;
                const auto used = budget.SpendVolley(1u + shot.supports.additionalProjectiles, recharge);
                if (!used) return retry;
                shot.supports.additionalProjectiles = static_cast<std::uint8_t>(used - 1);
            }
            if (gem.IsRain()) {
                shot.rain = std::make_shared<Core::RainRelease>();
                shot.rain->generation = shot.releaseGeneration;
                shot.rain->run = shot.releaseRun;
                if (gem.IsHail()) {
                    const Core::HailSource reserve{item.instanceId, current.scene.generation, current.scene.run, shot.weaponId, {},
                        gem.count + shot.weapon.additionalBolts, shot.weapon.reloadMs ? shot.weapon.reloadMs : 800u,
                        shot.weapon.rainAdditionalCount};
                    current.hail.Advance(reserve, current.chargeTime);
                    current.chargeTime = 0;
                    if (!current.hail.Ready()) return retry;
                    shot.rain->loadedBolts = current.hail.Ready();
                    shot.rain->extraRain = reserve.extraRain;
                } else {
                    shot.rain->bowRainIncreasedPct = shot.weapon.bowRainIncreasedPct;
                }
            }
            shot.RollPassiveFork(p.weaponNodes.forkChancePct, [] { return 100.0 * Roll(); });
            const double roll = Roll() * 100;
            if (bolt && shot.weapon.aimedShot) shot.aimedRoll = roll;
            shot.criticalHit = Core::ResolveBowCriticalHit(shot, roll);

            auto flight = Core::InitialBowFlight(shot, 1);
            auto& source = flight.source;
            source.origin = {current.origin.x, current.origin.y, current.origin.z};
            source.ammoId = shot.ammoId;
            source.projectileBaseId = ammo->GetRuntimeData().data.projectile->GetFormID();
            source.cellId = player->GetParentCell()->GetFormID();
            source.worldspaceId = player->GetParentCell()->IsExteriorCell() ? current.scene.world : 0;
            source.weaponDamage = std::max(1.0f, weapon->GetAttackDamage() + ammo->GetRuntimeData().data.damage);
            source.range = Core::ArrowRange(shot.weapon.projectileRangeIncPct);
            source.speedMultiplier = static_cast<float>(std::max(0.1, 1.0 + (p.projectileSpeedIncPct +
                (bolt ? p.boltSpeedIncPct : 0.0)) / 100.0));
            float nearest = kSight;
            bool aimed{};
            for (const auto& target : current.scene.Collect(current.origin, nearest)) {
                const auto center = ProjectileGeometry::ActorAimCenter(target.get());
                const auto length = center.GetDistance(current.origin);
                if (!(length < nearest && length > 1)) continue;
                const auto dir = ProjectileGeometry::NormalizeVec(center - current.origin);
                if (ProjectileRuntime::WallDistance(player, current.origin, dir, length) + 1 < length) continue;
                nearest = length;
                source.direction = {dir.x, dir.y, dir.z};
                aimed = true;
            }
            if (!aimed) return retry;
            current.yaw = std::atan2(-source.direction[0], source.direction[1]);
            const auto launched = BowCombatRuntime::LaunchDerived(shot, flight, epoch);
            if (!launched) return retry;
            ++current.shots;
            if (recharge > 0) (void)grenades.SpendVolley(launched, recharge);
            if (gem.IsHail()) {
                (void)current.hail.Reserve(item.instanceId);
                current.hail.Settle(true);
                ModelEffects::Play(ModelEffects::kHailVolley, current.origin, 1.0f, 0.55f,
                    { source.direction[0], source.direction[1], source.direction[2] });
            }
            if (gem.fragments) (void)current.magazine.Fire();
            else SoundEffects::Play(bolt ? Core::SoundCue::VolleyHail : Core::SoundCue::VolleyArrows, current.origin);
            return std::max({0.20, 1.0 / speed, current.magazine.Current().reloadRemaining,
                grenades.Available() ? 0.0 : grenades.remaining});
        }
    }

    void Initialize(const Core::DataPack* source, const Core::Config* options)
    {
        pack = source;
        config = options;
    }

    void SetSprintForTest(bool sprinting) noexcept { g_testSprint.store(sprinting, std::memory_order_relaxed); }

    Core::MirageTrigger Status(std::uint64_t instance)
    {
        std::scoped_lock lock(guard);
        return mirage.clock.source == instance ? mirage.clock : Core::MirageTrigger{};
    }

    void Reset()
    {
        std::scoped_lock lock(guard);
        mirage = {};
    }

    void Tick(double seconds, const std::shared_ptr<const Core::StatSnapshot>& stats, std::uint64_t epoch, const FieldScene& scene)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* state = player ? player->AsActorState() : nullptr;
        auto* held = player ? player->GetEquippedObject(false) : nullptr;
        auto* weapon = held ? held->As<RE::TESObjectWEAP>() : nullptr;
        const bool valid = scene.world && stats && stats->gemGeneration == 1 && state && !player->IsDead() &&
            weapon && (weapon->IsBow() || weapon->IsCrossbow()) && player->GetParentCell();
        // A jump, a fall or a kill move only holds the mirage up. It keeps its place and its time runs on.
        const bool steady = valid && state->IsWeaponDrawn() && state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal &&
            !player->IsOnMount() && !player->IsInKillMove() && !player->IsInRagdollState() && !player->IsInMidair();
        std::optional<std::uint8_t> index;
        if (valid) {
            for (std::uint8_t i = 0; i < stats->slotStats.size(); ++i) {
                const auto& slot = stats->slotStats[i];
                if (slot.auraActive && slot.gemId == "gem.ProjectedMirage" && slot.gemInstanceId) { index = i; break; }
            }
        }
        Mirage current;
        {
            std::scoped_lock lock(guard);
            if (epoch != BowCombatRuntime::Epoch()) return;
            if (mirage.scene != scene) {
                auto clock = mirage.clock;
                clock.LeaveWorld(mirage.scene.generation == scene.generation && mirage.scene.run == scene.run);
                mirage = {};
                mirage.scene = scene;
                mirage.clock = clock;
            }
            if (!index && !mirage.clock.source && mirage.clock.cooldown <= 0) return;
            current = mirage;
        }
        const bool sprint = valid && (state->IsSprinting() || (g_testSprint.load(std::memory_order_relaxed) && SaveLoad::IsTestSessionOpen()));
        const auto key = index ? stats->slotStats[*index].gemInstanceId : 0;
        const auto equipped = index ? weapon->GetFormID() : 0;
        const bool edge = steady && key && !current.clock.wasSprinting && sprint;
        const bool due = steady && current.clock.remaining > 0 && current.clock.untilNext <= seconds;
        if (index && (edge || due) && !Resolve(current, *stats, *index, weapon->IsCrossbow())) index.reset();
        const bool targets = index && edge && !scene.Collect(player->GetPosition(), kSight).empty();
        bool spawned = false;
        if (index && !steady) current.clock.Wait(key, equipped, sprint, seconds);
        else spawned = current.clock.Step(index ? key : 0, index ? equipped : 0, sprint, seconds, current.data, targets);
        if (edge && !spawned && SaveLoad::IsTestSessionOpen())
            SKSE::log::info("Mirage: 질주했지만 나타나지 않음(연결한 공격 {}, 가까운 적 {}, 재사용 {:.1f}초, 지속 {:.1f}초).",
                index.has_value(), targets, current.clock.cooldown, current.data.duration);
        if (spawned) {
            current.magazine.Reset();
            current.grenades = {};
            current.hail = {};
            current.chargeTime = 0;
            current.linked = current.skill.gem.instanceId;
            current.feet = player->GetPosition();
            current.origin = current.feet;
            current.origin.z += player->GetHeight() * 0.9f;
            current.yaw = -player->GetAngleZ();
            ModelEffects::Play(ModelEffects::kCycloneWind, current.feet, 0.6f, 0.7f);
            SoundEffects::Play(Core::SoundCue::GhostDance, current.feet);
        }
        if (!spawned && current.clock.remaining > 0) {
            current.magazine.Advance(seconds);
            current.grenades.Advance(seconds);
            current.chargeTime += seconds;
        }
        if (index && steady && current.clock.remaining > 0 && current.clock.untilNext <= 0) {
            if (current.linked != current.skill.gem.instanceId) current.clock.remaining = 0;
            else current.clock.untilNext = Shoot(current, player, weapon, stats, epoch);
        }
        if (current.clock.remaining > 0) {
            ModelEffects::Hold(ModelEffects::Owner::Status, kShape, ModelEffects::kMirageArcher, current.feet, player->GetScale(), current.yaw);
            ModelEffects::Hold(ModelEffects::Owner::Status, kShape + 1 + current.shots % 4, ModelEffects::kMirageShot, current.feet, player->GetScale(), current.yaw);
        }
        std::scoped_lock lock(guard);
        if (epoch == BowCombatRuntime::Epoch()) mirage = std::move(current);
    }
}
