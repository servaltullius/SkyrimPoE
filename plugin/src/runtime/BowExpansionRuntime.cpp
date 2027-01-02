#include "PCH.h"
#include "runtime/BowExpansionRuntime.h"

#include "core/DamageConversion.h"
#include "core/ElementalFields.h"
#include "core/MapSystem.h"
#include "core/RulesPack.h"
#include "core/BuffShow.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/BowGemRuntime.h"
#include "runtime/BowMirageRuntime.h"
#include "runtime/FieldScene.h"
#include "runtime/ModelEffects.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillCues.h"
#include "runtime/SoundEffects.h"
#include "runtime/SkillCombo.h"

#include <numbers>
#include <random>

namespace SkyrimPoE::Runtime::BowExpansionRuntime
{
    namespace
    {
        using Effect = Core::BowGemEffect;
        using Shot = Core::BowShotSnapshot;
        using Point = RE::NiPoint3;
        using Id = RE::FormID;
        constexpr double kPulse = 0.25;

        struct Field
        {
            FieldScene scene;
            std::shared_ptr<const Shot> shot;
            Core::BowCriticalHit critical;
            Point at;
            double damage{}, travel{}, age{}, nextPulse{}, nextVisual{};
            float radius{};
            unsigned captures{};
            std::uint64_t serial{};
            bool burning{}, justStarted{true};
            [[nodiscard]] Effect Kind() const { return shot->gemStats->effect; }
            [[nodiscard]] const Core::BowFieldStats& Values() const { return *shot->gemStats->field; }
            [[nodiscard]] float Radius() const { return radius * static_cast<float>(Values().RadiusFactor(age)); }
        };
        struct Contact { Point at; float radius; std::uint64_t generation; };
        struct Pulse { Field field; bool visual{}, lit{}; double seconds{}; };
        struct Debuff
        {
            RE::ActorHandle actor;
            double slow{}, exposure{}, oilTime{}, hinderTime{}, igniteBase{};
            bool oiled{};
        };
        struct Nova
        {
            std::uint64_t id;
            Core::BowArrowFlight flight;
            Field field;
        };
        struct Shards
        {
            FieldScene scene;
            Shot shot;
            Core::BowCriticalHit critical;
            Point center;
            Core::PreparedBow ice;
            double damage{};
        };
        struct State : Core::BowResources
        {
            std::optional<FieldScene> scene;
            std::vector<Field> fields;
            std::vector<Contact> fire;
            std::unordered_map<Id, Debuff> debuffs;
            std::vector<Shards> shards;
            std::vector<Nova> novas;
            std::unordered_set<std::uint32_t> tracked;
        };
        State g;
        EffectCounts g_counts;  // Same main-thread lifetime as BowGemRuntime::Counts.
        std::mutex guard;
        const Core::DataPack* pack{};
        const Core::Config* config{};
        bool enabled{};

        std::array<float, 3> XYZ(const Point& p) { return {p.x, p.y, p.z}; }

        RE::TESObjectWEAP* Bow(RE::PlayerCharacter* player)
        {
            auto* held = player ? player->GetEquippedObject(false) : nullptr;
            auto* weapon = held ? held->As<RE::TESObjectWEAP>() : nullptr;
            return weapon && weapon->IsBow() ? weapon : nullptr;
        }

        bool Valid(const Shot& shot, const FieldScene& scene)
        {
            return shot.stats && shot.releaseGeneration == scene.generation && shot.releaseRun == scene.run;
        }

        // Never enter the engine or another runtime's lock while holding guard.
        void EnterScene(const std::optional<FieldScene>& scene, Core::BowSession session,
            std::vector<RE::ActorHandle>& refresh)
        {
            if (g.scene == scene && g.session == session) return;
            for (const auto& [id, d] : g.debuffs) if (d.slow > 0) refresh.push_back(d.actor);
            g.Enter(session);
            g.scene = scene;
            g.fields.clear();
            g.fire.clear();
            g.debuffs.clear();
            g.shards.clear();
            g.novas.clear();
            g.tracked.clear();
        }

        void Refresh(const std::vector<RE::ActorHandle>& changed)
        {
            for (const auto& handle : changed) {
                const auto actor = handle.get();
                if (actor) AilmentRuntime::RefreshFieldSpeed(actor.get());
            }
        }

        void Coat(RE::Actor* actor, const Field& field)
        {
            const bool oil = field.Kind() == Effect::OilGrenade;
            const Id id = actor->GetFormID();
            const auto handle = actor->GetHandle();
            if (!handle) return;
            double exposure{};
            if (oil) {
                const auto profile = MonsterRuntime::GetProfileCopy(id);
                exposure = field.Values().exposure * Core::ElementalDebuffs::RarityFactor(
                    profile ? profile->rarity : Core::MonsterRarity::Normal, SkillExecution::IsBossOrDragon(actor));
            }
            const auto base = oil && !field.shot->supports.dealNoElemental ? Core::MapSystem::EstimateVanillaHitPoe(
                field.damage * field.Values().igniteMult, field.shot->stats->exileLevel, *pack) : 0;
            const auto burn = oil && field.burning ? AilmentRuntime::GetStateCopy(id) : std::nullopt;
            bool changed{};
            {
                std::scoped_lock lock(guard);
                if (g.scene != field.scene) return;
                auto& state = g.debuffs[id];
                if (state.actor != handle) state = {handle};
                const auto old = state.slow;
                if (oil) {
                    state.exposure = std::max(state.exposure, exposure);
                    state.oiled = !field.burning;
                    state.igniteBase = std::max(state.igniteBase, base);
                    // Direct splash coats the enemy. Walking across oil grants the debuff only while inside.
                    state.oilTime = field.burning ? std::max(2 * kPulse, burn ? burn->igniteRemaining : 0.0) :
                        std::max(state.oilTime, field.justStarted ? field.Values().duration : 2 * kPulse);
                } else state.hinderTime = 4;
                state.slow = std::max(state.oiled ? field.Values().slow : 0.0, state.hinderTime > 0 ? 0.30 : 0.0);
                if (state.oiled && !oil) state.slow = std::max(state.slow, old);
                changed = old != state.slow;
            }
            if (changed) AilmentRuntime::RefreshFieldSpeed(actor);
        }

        // A coated enemy can carry oil beyond the original patch. Keep exposure
        // through ignition, and restore movement immediately once the oil burns.
        void IgniteCoated(const FieldScene& scene, const std::vector<Contact>& contacts,
            const std::vector<std::pair<Id, RE::ActorHandle>>& coated)
        {
            for (const auto& [id, handle] : coated) {
                const auto actor = handle.get();
                if (!actor || !scene.Eligible(actor.get())) continue;
                const auto at = actor->GetPosition();
                if (!std::ranges::any_of(contacts, [&](const auto& fire) {
                    return fire.generation == scene.generation && fire.at.GetDistance(at) <= fire.radius + 1;
                })) continue;
                const auto ignite = AilmentRuntime::GetStateCopy(id);
                const auto& rule = Core::ActiveRuleValues().ignite;
                double base{};
                {
                    std::scoped_lock lock(guard);
                    const auto found = g.debuffs.find(id);
                    if (found == g.debuffs.end() || found->second.actor != handle || !found->second.oiled || g.scene != scene) continue;
                    auto& d = found->second;
                    base = d.igniteBase;
                    d.oiled = false;
                    d.slow = d.hinderTime > 0 ? 0.30 : 0;
                    d.oilTime = std::max(rule.durationSeconds, ignite ? ignite->igniteRemaining : 0.0);
                }
                if (base > 0) AilmentRuntime::ApplyIgniteAround(at, 1.0f, base * rule.damagePercentPerMinute / 6000.0, rule.durationSeconds, 0);
                AilmentRuntime::RefreshFieldSpeed(actor.get());
            }
        }

        void IgniteOil(const Field& field)
        {
            const auto& shot = *field.shot;
            if (shot.supports.dealNoElemental) return;
            const auto damage = Core::MapSystem::EstimateVanillaHitPoe(field.damage * field.Values().igniteMult,
                shot.stats->exileLevel, *pack);
            Core::DamagePacket fire{};
            fire.byType[static_cast<std::size_t>(Core::DamageType::Fire)] = {damage, damage};
            AilmentRuntime::CreateIgnitedGround(field.at, field.Radius(), field.Values().duration - field.age,
                fire, true, field.scene.generation);
            if (SaveLoad::IsTestSessionOpen() && damage > 0 && field.age < field.Values().duration &&
                AilmentRuntime::OverlappingGround(field.at, 0, field.scene.generation).fire.TotalAverage() > 0)
                ++g_counts.oilIgnitions;
            SoundEffects::Play(Core::SoundCue::OilIgnite, field.at);
        }

        void Apply(const Pulse& pulse)
        {
            const auto& field = pulse.field;
            if (FieldScene::Current() != field.scene) return;
            const auto& shot = *field.shot;
            const auto& values = field.Values();
            const auto radius = field.Radius();
            const auto kind = field.Kind();
            const bool gas = kind == Effect::GasArrow;
            const bool tornado = kind == Effect::TornadoShot;
            // The fire may have been created before this cloud landed or before it grew into it.
            if (!tornado && !field.burning &&
                AilmentRuntime::OverlappingGround(field.at, radius, field.scene.generation).fire.TotalAverage() > 0)
                IgniteArea(field.at, 0, field.scene.generation);
            if (pulse.visual) {
                if (gas) {
                    if (field.justStarted) ProjectileRuntime::DrawPoisonBurst(field.at, radius);
                }
                if (field.justStarted && tornado) SoundEffects::Play(Core::SoundCue::TornadoStart, field.at);
                if (field.justStarted && kind == Effect::OilGrenade)
                    ModelEffects::Play(ModelEffects::kOilSplash, field.at, radius / ModelEffects::kModelRadius, Core::kOilSplashSec);
            }
            if (pulse.lit && !gas) IgniteOil(field);
            if (pulse.lit && gas) {
                ModelEffects::Play(ModelEffects::kGasBurst, field.at, radius / ModelEffects::kModelRadius, Core::kGasBurstSec);
                SoundEffects::Play(Core::SoundCue::GasBurst, field.at);
                IgniteArea(field.at, radius, field.scene.generation);
            }
            auto targets = field.scene.Collect(field.at, radius);
            for (const auto& enemy : targets) {
                auto* target = enemy.get();
                if (field.justStarted && BowGemRuntime::SecondaryHit(shot, target, field.damage, field.critical, *pack,
                    *shot.stats, field.travel) && target->IsDead()) continue;
                if (gas) {
                    const auto base = field.damage / shot.gemStats->attackDamageMult;
                    if (pulse.lit) {
                        auto blast = shot;
                        blast.gemStats->effectElementFraction = 1;
                        BowGemRuntime::SecondaryHit(blast, target, base * values.explosionDamage, field.critical, *pack,
                            *shot.stats, field.travel);
                    } else if (!shot.supports.dealNoChaos) {
                        const auto poison = BowGemRuntime::GasPoisonBase(shot, target, base * values.gasDamage, *pack);
                        if (AilmentRuntime::ApplyBowPoison(target, poison, Core::ActiveRuleValues().poison.durationSeconds,
                                *shot.stats, true) && SaveLoad::IsTestSessionOpen()) {
                            if (shot.mirage) ++g_counts.mirageGasPoisons;
                            else ++g_counts.gasPoisons;
                        }
                    }
                    if (!pulse.lit && AilmentRuntime::IsIgnited(target->GetFormID()))
                        OnIgnite(target, field.scene.generation);
                    continue;
                }
                Coat(target, field);
                if (tornado) {
                    const auto dps = Core::ConvertOffenseDps(values.physicalPerSecond, shot.stats->exileLevel, *pack, *config);
                    const double factor = shot.supports.areaDamageMult * shot.supports.physicalDamageMult *
                        (shot.attackDamageMult / shot.gemStats->DamageAtEngineSpeed());
                    SkillExecution::DealDirectSkillDamage(target, dps * pulse.seconds * factor,
                        Core::DamageType::Physical, false, false, true);
                } else if (!field.burning && AilmentRuntime::IsIgnited(target->GetFormID())) {
                    OnIgnite(target, field.scene.generation);
                }
            }
        }

        void ExplodeIce(const Shards& burst)
        {
            if (FieldScene::Current() != burst.scene) return;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto& shot = burst.shot;
            const auto& ice = burst.ice;
            const auto radius = static_cast<float>(ice.radius);
            for (unsigned i = 0; i < ice.fragments; ++i) {
                // Spiral scattering gives different ranges to simultaneous fragments.
                const float angle = static_cast<float>(i * 2.39996323);
                Point dir{std::cos(angle), std::sin(angle), 0};
                auto origin = burst.center;
                origin.z += 40.0f;
                const auto reach = static_cast<float>(std::lerp(ice.minRange, ice.maxRange, (i + 0.5) / ice.fragments));
                const float open = ProjectileRuntime::WallDistance(player, origin, dir, reach);
                auto at = origin + dir * std::max(0.0f, open - 2);
                at.z = ProjectileRuntime::GroundZ(player, at);
                if (!std::isfinite(at.z)) continue;
                ModelEffects::Play(ModelEffects::kFragmentShatter, at, radius / ModelEffects::kModelRadius, 0.75f);
                ProjectileRuntime::DrawFrostFloor(ProjectileRuntime::FrostFloor::Rubble, at, dir, radius);
                if (SaveLoad::IsTestSessionOpen()) ++g_counts.iceExplosions;
                for (const auto& target : burst.scene.Collect(at, radius)) {
                    if (BowGemRuntime::SecondaryHit(shot, target.get(), burst.damage, burst.critical, *pack, *shot.stats, reach) &&
                        SaveLoad::IsTestSessionOpen()) ++g_counts.iceHits;
                }
            }
            SoundEffects::Play(Core::SoundCue::FragmentShatter, burst.center);
        }

        void LaunchNova(const Nova& nova, std::uint64_t epoch)
        {
            const auto source = BowCombatRuntime::Find(nova.id);
            if (!source || source->tornadoCopy || FieldScene::Current() != nova.field.scene) return;
            auto shot = Core::RepeatedBowShot(*source, 100);
            if (source->nativeShot) {
                shot.nativeShot = false;
                shot.input.slotIndex = 0;
                shot.input.gemId = Core::FormatAttackBindingId(Core::NativeAttackKind::BowShot);
                shot.releaseGeneration = nova.field.scene.generation;
                shot.releaseRun = nova.field.scene.run;
            }
            const auto& values = nova.field.Values();
            // 회오리가 화살을 삼켜 사방으로 내쏜다.
            ModelEffects::Play(ModelEffects::kWindDance, nova.field.at + Point{ 0, 0, 50 }, 0.8f, Core::kWindDanceSec);
            SoundEffects::Play(Core::SoundCue::Tailwind, nova.field.at);
            shot.tornadoCopy = true;
            shot.mirage = false;
            shot.criticalHit = source->criticalHit;
            shot.attackDamageMult *= values.copyMult;
            shot.supports.additionalProjectiles = 0;
            if (shot.fragments) shot.fragments = 1;
            auto flight = nova.flight;
            flight.kind = Core::BowFlightKind::Primary;
            flight.travel = {};
            flight.source.range = static_cast<float>(values.novaRange);
            auto center = nova.field.at;
            center.z += 70;
            flight.source.origin = XYZ(center);
            auto forward = Point{flight.source.direction[0], flight.source.direction[1], 0};
            if (forward.x == 0 && forward.y == 0) forward.y = 1;
            forward = ProjectileGeometry::NormalizeVec(forward);
            for (unsigned i = 0; i < values.copies; ++i) {
                flight.source.direction = XYZ(ProjectileGeometry::RotateYaw(forward,
                    static_cast<float>(2 * std::numbers::pi * i / values.copies)));
                const auto launched = BowCombatRuntime::LaunchDerived(shot, flight, epoch);
                if (launched && SaveLoad::IsTestSessionOpen()) g_counts.tornadoCopies += launched;
            }
        }
    }

    EffectCounts Counts() noexcept { return g_counts; }

    void RecordBarrageRepeat() noexcept
    {
        if (SaveLoad::IsTestSessionOpen()) ++g_counts.barrageRepeats;
    }

    void Initialize(const Core::DataPack* source, const Core::Config* options)
    {
        pack = source;
        config = options;
        enabled = pack && config && pack->Generation() == 1 && pack->FindGem("gem.GasArrow", 1);
        BowMirageRuntime::Initialize(source, options);
    }

    void Reset()
    {
        {
            std::scoped_lock lock(guard);
            g = {};
        }
        BowMirageRuntime::Reset();
    }

    std::string WhyNotReady(std::uint8_t index, const Core::StatSnapshot& stats)
    {
        if (!enabled || stats.gemGeneration != 1 || index >= stats.slotStats.size() || !FieldScene::Current())
            return POE_MOD_TITLE ": 지금은 활을 강화할 수 없습니다.";
        const auto& slot = stats.slotStats[index];
        if (!slot.gemInstanceId || (slot.gemId != "gem.Barrage" && slot.gemId != "gem.IceTippedArrows"))
            return POE_MOD_TITLE ": 장착한 활 강화 젬을 확인하세요.";
        if (!Bow(RE::PlayerCharacter::GetSingleton())) return POE_MOD_TITLE ": 활을 장착하세요.";
        return {};
    }

    bool CanBypassCooldown(const Core::StatSnapshot& stats, std::uint8_t index)
    {
        return stats.gemGeneration == 1 && index < stats.slotStats.size() &&
            stats.slotStats[index].gemId == "gem.IceTippedArrows" &&
            PassiveRuntime::ReadTotemResources(CombatHooks::CombatGeneration()).frenzy > 0;
    }

    std::string Use(std::uint8_t index, const Core::StatSnapshot& stats, bool bypassCooldown)
    {
        if (auto why = WhyNotReady(index, stats); !why.empty()) return why;
        const auto scene = FieldScene::Current();
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* weapon = Bow(player);
        if (!scene || !weapon || BowCombatRuntime::Snapshot().get() != &stats)
            return POE_MOD_TITLE ": 활 사용 조건이 바뀌었습니다.";
        const auto& slot = stats.slotStats[index];
        const auto saved = SaveLoad::GetStateCopy();
        const auto& item = saved.slots[index];
        if (!item.occupied || item.gem.instanceId != slot.gemInstanceId || item.gem.gemId != slot.gemId)
            return POE_MOD_TITLE ": 활 강화 젬이 바뀌었습니다.";
        auto skill = Core::ReadPreparedBow(*pack, item.gem, stats.requiredAttributeSkillLevels, stats.SkillQuality(item.gem.quality));
        if (!skill) return POE_MOD_TITLE ": 활 강화 젬의 수치를 읽을 수 없습니다.";
        const bool barrage = slot.gemId == "gem.Barrage";
        auto speed = std::max(0.1, weapon->GetSpeed() * stats.NativeHits(false).AttackSpeedFactor(false));
        if (barrage) {
            const auto input = Core::ResolveBowRelease(SkillCombo::Chosen(saved.inputAssignments), saved.slots, false,
                player->IsSneaking() && !SkillCombo::Claims(Core::SkillInputSlot::BowRelease),
                [&](const auto& attack) { return BowCombatRuntime::Readiness(attack, &stats); }, *pack);
            if (input.slotIndex && input.disabledReason == Core::InputDisabledReason::None) {
                const auto& attack = saved.slots[*input.slotIndex];
                const auto gem = Core::ResolveBowGemStats(*pack, attack.gem.gemId, attack.gem.level,
                    stats.requiredAttributeSkillLevels, stats.SkillQuality(attack.gem.quality));
                if ((gem && gem->repeatable) || Core::ParseAttackBindingId(attack.gem.gemId) == Core::NativeAttackKind::BowShot) {
                    auto local = Core::ComputeNativeAttackAugment(attack, *pack, 1, {}, config->enforceGemRequirements ? &stats : nullptr);
                    Core::ApplyLinkedAttackBonuses(local, attack, *pack, stats, false);
                    speed = std::max(0.1, speed * (gem ? gem->attackSpeedMult : 1.0) * local.attackSpeedMult);
                }
            }
        }
        const auto recovery = std::max(0.1, 1.0 + (stats.passiveAilments.cooldownRecoveryIncPct +
            slot.supportDamage.cooldownRecoveryIncPct) / 100.0);
        skill->duration *= stats.skillDurationMultiplier * slot.supportDamage.durationMult;
        skill->radius *= slot.areaMult;
        skill->triggerCooldown /= recovery;
        unsigned spent{};
        if (barrage) {
            spent = PassiveRuntime::ConsumeSwordFrenzy(stats, scene->generation);
            skill->repeats = std::min(32u, skill->repeats + spent * skill->perFrenzy);
        } else if (bypassCooldown && !PassiveRuntime::ConsumeRainFrenzy(stats, scene->generation)) {
            return POE_MOD_TITLE ": 격분 충전이 부족합니다.";
        }
        std::vector<RE::ActorHandle> refresh;
        {
            std::scoped_lock lock(guard);
            EnterScene(scene, {scene->generation, scene->run}, refresh);
            if (barrage) {
                g.power.barrage = *skill;
                g.barrageID = item.gem.instanceId;
                g.cooldown = skill->Cooldown(slot.cooldownSec * recovery, 1 / speed) / recovery;
            } else {
                g.power.ice = *skill;
                g.iceID = item.gem.instanceId;
            }
        }
        Refresh(refresh);
        // 연발 사격은 쓴 격분만큼 크게 펼쳐진다. 얼음촉 화살은 시위에 얼음이 맺힌다.
        const auto yaw = player->GetAngleZ();
        const auto more = 1.0f + 0.1f * static_cast<float>(std::min(spent, 6u));
        ModelEffects::PlayOnPlayer(barrage ? ModelEffects::kBarrageReady : ModelEffects::kFrostNock, ModelEffects::ChestHeight(*player),
            more * player->GetScale(), barrage ? Core::kBarrageReadySec : Core::kFrostNockSec, { std::sin(yaw), std::cos(yaw), 0.0f });
        SoundEffects::Play(barrage ? Core::SoundCue::BarrageReady : Core::SoundCue::FrostNock, player->GetPosition());
        return {};
    }

    double BarrageCooldown(double minimum)
    {
        std::scoped_lock lock(guard);
        return std::max(minimum, g.cooldown);
    }

    Core::GrenadeCharges GrenadeStatus(std::uint64_t gem)
    {
        std::scoped_lock lock(guard);
        const auto it = g.grenades.find(gem);
        return it == g.grenades.end() ? Core::GrenadeCharges{} : it->second;
    }

    bool CanThrow(std::uint64_t gem)
    {
        return gem && GrenadeStatus(gem).Available();
    }

    bool CommitGrenade(Shot& shot)
    {
        if (!enabled || !shot.stats || !shot.gemStats || !shot.gemStats->field || !shot.input.instanceId) return false;
        std::scoped_lock lock(guard);
        if (!g.scene || !Valid(shot, *g.scene)) return false;
        const auto rate = shot.stats->passiveAilments.cooldownRecoveryIncPct +
            shot.supports.supportDamage.cooldownRecoveryIncPct;
        const auto used = g.grenades[shot.input.instanceId].SpendVolley(
            1u + shot.supports.additionalProjectiles, shot.gemStats->field->Recharge(rate));
        if (!used) return false;
        shot.supports.additionalProjectiles = static_cast<std::uint8_t>(used - 1);
        return true;
    }

    bool Prepare(Shot& shot)
    {
        if (!enabled || !shot.stats) return false;
        std::scoped_lock lock(guard);
        return g.scene && Valid(shot, *g.scene) && shot.ApplyPrepared(g.power);
    }

    void Track(std::uint32_t handle)
    {
        if (!enabled) return;
        std::scoped_lock lock(guard);
        if (std::ranges::any_of(g.fields, [](const auto& field) { return field.Kind() == Effect::TornadoShot; }))
            g.tracked.insert(handle);
    }

    bool Capture(std::uint64_t id, const Shot& shot, const Core::BowArrowFlight& flight, const std::array<float, 3>& at)
    {
        if (!enabled) return false;
        std::scoped_lock lock(guard);
        if (!g.scene || (!shot.nativeShot && !Valid(shot, *g.scene))) return false;
        Field* first{};
        double t = 2;
        for (auto& field : g.fields) {
            if (field.Kind() != Effect::TornadoShot || field.age < 0 || field.captures >= field.Values().maxCaptures) continue;
            auto center = field.at;
            center.z += 70;
            const auto entry = Core::TornadoEntry(flight.source.origin, at, XYZ(center), field.Values().captureRadius);
            if (entry && *entry < t) { first = &field; t = *entry; }
        }
        if (!first) return false;
        ++first->captures;
        g.novas.push_back({id, flight, *first});
        return true;
    }

    void Place(const Core::BowArrowHit& hit, const Point& point, bool enemy, double damage)
    {
        const auto scene = FieldScene::Current();
        if (!enabled || !scene || !hit.shot || !hit.shot->PlacesField() || !Valid(*hit.shot, *scene) ||
            hit.suppressed || !hit.applyEffects || !(damage > 0)) return;
        const auto& shot = *hit.shot;
        auto adjusted = std::make_shared<Shot>(shot);
        auto& values = *adjusted->gemStats->field;
        values.duration *= shot.stats->skillDurationMultiplier * shot.supports.supportDamage.durationMult;
        const auto area = shot.supports.AttackRadiusMultiplier(*shot.stats);
        values.captureRadius *= area;
        Field field{*scene, adjusted, hit.criticalHit, point, damage * shot.supports.areaDamageMult, hit.flight.travel.Total()};
        field.radius = static_cast<float>(shot.gemStats->radiusSkyrim * area);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!enemy && values.fuse > 0) {
            const auto* base = RE::TESForm::LookupByID<RE::BGSProjectile>(hit.flight.source.projectileBaseId);
            const auto speed = base ? base->data.speed * hit.flight.source.speedMultiplier : 0.0f;
            const auto remaining = std::max(0.0, values.fuse - (speed > 0 ? field.travel / speed : 0.0));
            field.age = -remaining;
            const auto& dir = hit.flight.source.direction;
            if (remaining > 0 && (dir[0] || dir[1])) {
                const auto forward = ProjectileGeometry::NormalizeVec({dir[0], dir[1], 0});
                auto from = point;
                from.z += 30;
                const auto range = static_cast<float>(std::min(100.0, 80 * remaining));
                const auto open = ProjectileRuntime::WallDistance(player, from, forward, range);
                auto bounced = from + forward * std::max(0.0f, open - 5);
                bounced.z = ProjectileRuntime::GroundZ(player, bounced);
                if (std::isfinite(bounced.z) && std::abs(bounced.z - point.z) < 120) field.at = bounced;
                ModelEffects::Play(ModelEffects::kLodgedDart, field.at, 1, static_cast<float>(remaining), forward);
            }
        }
        if (!std::isfinite(field.at.z) || !(field.radius > 0 && values.duration > 0)) return;
        std::scoped_lock lock(guard);
        if (g.scene != scene) return;
        if (values.limit) {
            const auto same = [&](const auto& f) { return f.Kind() == field.Kind(); };
            if (std::ranges::count_if(g.fields, same) >= static_cast<std::ptrdiff_t>(values.limit))
                g.fields.erase(std::ranges::find_if(g.fields, same));
        }
        static std::uint64_t serial = 0;  // guard를 쥐고 있을 때만 센다
        field.serial = ++serial;
        g.fields.push_back(std::move(field));
    }

    void IceHit(const Shot& shot, RE::Actor* target, double damage, const Core::BowCriticalHit& critical)
    {
        if (!target || !shot.prepared || !shot.prepared->ice || !(damage > 0)) return;
        const auto scene = FieldScene::Current();
        if (!scene || !Valid(shot, *scene)) return;
        const auto& ice = *shot.prepared->ice;
        Shards burst{*scene, shot, critical, target->GetPosition(), ice, damage * ice.damage / (shot.gemStats ? shot.gemStats->attackDamageMult : 1.0)};
        burst.shot.prepared.reset();
        burst.shot.gemStats = Core::BowGemStats{.effect = Effect::FreezeShatter, .attackDamageMult = ice.damage,
            .effectElementFraction = 1, .radiusSkyrim = ice.radius};
        burst.shot.rain.reset();
        const auto id = target->GetFormID();
        {
            std::scoped_lock lock(guard);
            if (g.scene != scene || g.triggerCooldown > 0 || !shot.prepared->Claim(id)) return;
            g.triggerCooldown = ice.triggerCooldown;
            g.shards.push_back(std::move(burst));
        }
        if (SaveLoad::IsTestSessionOpen()) ++g_counts.iceBursts;
        ModelEffects::Play(ModelEffects::kIceAfter, target->GetPosition(), 0.65f, static_cast<float>(ice.detonation));
    }

    void Incendiary(RE::Actor* target, const Core::MergedFragments& merged, const Core::BowCriticalHit& critical)
    {
        const auto scene = FieldScene::Current();
        if (!target || !scene || !merged.hit.shot || !Valid(*merged.hit.shot, *scene) || !(merged.damage > 0)) return;
        auto shot = *merged.hit.shot;
        auto& gem = *shot.gemStats;
        gem.SetPellets(merged.count, false);
        const auto& flight = merged.hit.flight;
        const auto at = target->GetPosition();
        const auto damage = merged.damage * critical.damageMult;
        const auto hitMult = merged.hitDamage / merged.damage;
        if (!BowGemRuntime::SecondaryHit(shot, target, damage, critical, *pack, *shot.stats,
            flight.travel.Total(), hitMult, nullptr, merged.aimed, merged.piercedEnemies)) return;
        if (SaveLoad::IsTestSessionOpen()) ++g_counts.incendiaryHits;
        if (!shot.supports.dealNoElemental) IgniteArea(at, 0, scene->generation);
        const auto& cone = merged.cone;
        if (!cone.count || !(cone.damage > 0)) return;
        gem.SetPellets(cone.count, true);
        auto forward = Point{static_cast<float>(cone.x), static_cast<float>(cone.y), 0};
        if (forward.x == 0 && forward.y == 0) forward.y = 1;
        forward = ProjectileGeometry::NormalizeVec(forward);
        const float radius = static_cast<float>(gem.radiusSkyrim * shot.supports.AttackRadiusMultiplier(*shot.stats));
        ModelEffects::Play(ModelEffects::kFireSmoke, at, radius / ModelEffects::kModelRadius, 0.6f, forward);
        SoundEffects::Play(Core::SoundCue::FireSpray, at);
        for (const auto& enemy : scene->Collect(at, radius)) {
            if (enemy.get() == target) continue;
            const auto offset = enemy->GetPosition() - at;
            const auto length = std::hypot(offset.x, offset.y);
            if ((offset.x * forward.x + offset.y * forward.y) < length * std::cos(gem.coneAngle * 0.5)) continue;
            BowGemRuntime::SecondaryHit(shot, enemy.get(), cone.damage * critical.damageMult * shot.supports.areaDamageMult,
                critical, *pack, *shot.stats, flight.travel.Total() + length, cone.hitDamage / cone.damage);
        }
    }

    void IgniteArea(const Point& point, float radius, std::uint64_t generation)
    {
        if (!enabled || !(radius >= 0)) return;
        std::scoped_lock lock(guard);
        if (g.scene && g.scene->generation == generation && (!g.fields.empty() || !g.debuffs.empty()))
            g.fire.push_back({point, radius, generation});
    }

    void OnIgnite(RE::Actor* target, std::uint64_t generation)
    {
        if (target) IgniteArea(target->GetPosition(), 0, generation);
    }

    double SlowRatio(Id target)
    {
        if (!enabled) return 0;
        std::scoped_lock lock(guard);
        const auto found = g.debuffs.find(target);
        return found == g.debuffs.end() ? 0 : found->second.slow;
    }

    double OilExposure(Id target)
    {
        if (!enabled) return 0;
        std::scoped_lock lock(guard);
        const auto found = g.debuffs.find(target);
        return found == g.debuffs.end() ? 0 : found->second.exposure;
    }

    bool CoveredInOil(Id target)
    {
        if (!enabled) return false;
        std::scoped_lock lock(guard);
        const auto found = g.debuffs.find(target);
        return found != g.debuffs.end() && found->second.oiled;
    }

    void Tick(double seconds, const std::shared_ptr<const Core::StatSnapshot>& stats, std::uint64_t epoch)
    {
        if (!enabled) return;
        const auto scene = FieldScene::Current();
        const auto location = scene.value_or(FieldScene{CombatHooks::CombatGeneration(), MapDeviceRuntime::GetActiveRunId(), 0});
        std::vector<Pulse> pulses;
        std::vector<Shards> bursts;
        std::vector<Nova> novas;
        std::vector<RE::ActorHandle> refresh;
        std::vector<std::uint32_t> arrows;
        std::vector<Contact> contacts;
        std::vector<std::pair<std::uint64_t, Contact>> clouds, twisters, pools;
        std::vector<std::pair<Id, RE::ActorHandle>> coated;
        std::vector<RE::ActorHandle> oily;
        {
            std::scoped_lock lock(guard);
            if (epoch != BowCombatRuntime::Epoch()) return;
            EnterScene(scene, {location.generation, location.run}, refresh);
            g.power.Advance(seconds);
            const auto unsocketed = [&](std::uint64_t id) {
                return stats && id && std::ranges::none_of(stats->slotStats, [&](const auto& slot) { return slot.gemInstanceId == id; });
            };
            if (unsocketed(g.barrageID)) { g.power.barrage = {}; g.barrageID = 0; }
            if (unsocketed(g.iceID)) { g.power.ice = {}; g.iceID = 0; }
            g.triggerCooldown = std::max(0.0, g.triggerCooldown - seconds);
            for (auto& [id, charges] : g.grenades) charges.Advance(seconds);
            std::erase_if(g.grenades, [](const auto& p) { return p.second.missing == 0; });
            for (auto& [id, d] : g.debuffs) {
                const auto old = d.slow;
                if ((d.oilTime -= seconds) <= 0) { d.exposure = 0; d.oiled = false; }
                d.hinderTime -= seconds;
                d.slow = std::max(d.oiled ? old : 0.0, d.hinderTime > 0 ? 0.30 : 0.0);
                if (old != d.slow) refresh.push_back(d.actor);
                if (d.oiled) oily.push_back(d.actor);
                if (d.oiled && !g.fire.empty()) coated.emplace_back(id, d.actor);
            }
            std::erase_if(g.debuffs, [](const auto& item) { return item.second.slow == 0 && item.second.exposure == 0; });
            std::erase_if(g.shards, [&](auto& burst) {
                if ((burst.ice.detonation -= seconds) > 0) return false;
                bursts.push_back(std::move(burst));
                return true;
            });
            std::erase_if(g.fields, [&](Field& field) {
                const auto duration = field.Values().duration;
                const auto kind = field.Kind();
                field.age += seconds;
                if (field.age < 0) return false;
                const bool tornado = kind == Effect::TornadoShot;
                const bool lit = !tornado && !field.burning && std::ranges::any_of(g.fire, [&](const auto& fire) {
                    return fire.generation == field.scene.generation && field.at.GetDistance(fire.at) <= field.Radius() + fire.radius;
                });
                field.burning |= lit;
                const bool ended = field.age >= duration || (tornado && field.captures >= field.Values().maxCaptures);
                if (lit || field.age >= field.nextPulse || ended) {
                    const bool visual = field.age >= field.nextVisual;
                    const auto dt = std::max(0.0, std::min(duration, field.age + kPulse) - field.nextPulse);
                    if (dt > 0 || lit || field.justStarted) pulses.push_back({field, visual, lit, dt});
                    field.justStarted = false;
                    field.nextPulse += dt;
                    if (visual) field.nextVisual = field.age + 1;
                }
                return ended || (lit && kind == Effect::GasArrow);
            });
            for (const auto& field : g.fields)
                if (field.age < 0) continue;
                else if (field.Kind() == Effect::GasArrow) clouds.push_back({ field.serial, { field.at, field.Radius(), 0 } });
                else if (field.Kind() == Effect::TornadoShot) twisters.push_back({ field.serial, { field.at, field.Radius(), 0 } });
                else if (!field.burning) pools.push_back({ field.serial, { field.at, field.Radius(), 0 } });
            contacts.swap(g.fire);
            novas.swap(g.novas);
            if (std::ranges::none_of(g.fields, [](const auto& f) { return f.Kind() == Effect::TornadoShot; }))
                g.tracked.clear();
            arrows.assign(g.tracked.begin(), g.tracked.end());
        }
        for (const auto& [serial, cloud] : clouds)  // 원소 지대의 번호와 겹치지 않게 맨 윗자리를 세운다
            ModelEffects::Hold(ModelEffects::Owner::FieldSpell, (1ULL << 63) | serial, ModelEffects::kGasCloud, cloud.at,
                cloud.radius / ModelEffects::kModelRadius);
        for (const auto& [serial, twister] : twisters) {
            ModelEffects::Hold(ModelEffects::Owner::FieldSpell, (1ULL << 59) | serial, ModelEffects::kTornado, twister.at,
                twister.radius / ModelEffects::kModelRadius);
            SoundEffects::Hold(Core::SoundCue::TornadoLoop, twister.at);
        }
        for (const auto& [serial, pool] : pools)
            ModelEffects::Hold(ModelEffects::Owner::FieldSpell, (1ULL << 58) | serial, ModelEffects::kOilPool, pool.at,
                pool.radius / ModelEffects::kModelRadius);
        // 기름이 묻은 적. 떼로 묻으면 앞의 몇에게만 그린다.
        constexpr std::size_t kMostOily = 14;
        for (std::size_t i = 0; i < std::min(oily.size(), kMostOily); ++i)
            if (const auto actor = oily[i].get(); actor && !actor->IsDead() && actor->Is3DLoaded())
                SkillCues::Cover(SkillCues::Coat::Oil, *actor);
        Refresh(refresh);
        if (epoch != BowCombatRuntime::Epoch()) return;
        if (!scene) {
            BowMirageRuntime::Tick(seconds, stats, epoch, location);
            return;
        }
        IgniteCoated(*scene, contacts, coated);
        for (const auto handle : arrows) {
            auto ref = RE::TESObjectREFR::LookupByHandle(handle);
            auto* arrow = ref ? ref->As<RE::ArrowProjectile>() : nullptr;
            if (arrow && !BowCombatRuntime::Intercept(handle, arrow->GetPosition(), epoch)) continue;
            if (arrow) arrow->Kill();
            std::scoped_lock lock(guard);
            g.tracked.erase(handle);
        }
        for (const auto& nova : novas) LaunchNova(nova, epoch);
        for (const auto& pulse : pulses) {
            if (epoch != BowCombatRuntime::Epoch()) return;
            Apply(pulse);
        }
        for (const auto& burst : bursts) {
            if (epoch != BowCombatRuntime::Epoch()) return;
            ExplodeIce(burst);
        }
        if (epoch == BowCombatRuntime::Epoch()) BowMirageRuntime::Tick(seconds, stats, epoch, *scene);
    }
}
