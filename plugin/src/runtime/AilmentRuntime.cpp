#include "PCH.h"
#include "runtime/RallyRuntime.h"
#include "runtime/BodyLook.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/Gen1CharmRuntime.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/DaggerSkillRuntime.h"
#include "runtime/SwordSkillRuntime.h"
#include "runtime/SpiritRuntime.h"
#include "runtime/TotemRuntime.h"
#include "runtime/BloodLossRuntime.h"
#include "runtime/RunicWardRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/FormIds.h"
#include "runtime/ElementalFieldRuntime.h"
#include "runtime/FieldSpellRuntime.h"
#include "runtime/BowExpansionRuntime.h"
#include "runtime/FieldScene.h"
#include "runtime/RetinueRuntime.h"
#include "runtime/HitReaction.h"
#include "runtime/InfusionRuntime.h"
#include "runtime/MetaRuntime.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/SandDiskRuntime.h"
#include "runtime/SkillBuffRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SkillCues.h"
#include "runtime/SoundEffects.h"

#include "core/BowGemStats.h"
#include "core/ContentFeatures.h"
#include "core/DamageConversion.h"
#include "core/EnergyShield.h"
#include "core/Impale.h"
#include "core/RulesPack.h"
#include "core/SkillSystem.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <mutex>
#include <random>
#include <ranges>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include "core/GearCombat.h"
#include <utility>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        constexpr double kDoTTickIntervalSec = 0.25;
        constexpr double kDeadAilmentGraceSec = 3.0;  // Q-3: DeathListener 사망 확정 람다 전 상태 유예
        constexpr float kBerekProlifRadius = 450.0f;

        std::uint32_t AdditionalPoisonStacks(const Core::StatSnapshot* snapshot) noexcept
        {
            if (!snapshot || !snapshot->poe2Passives || !snapshot->passiveAilments.choiceRules) return 0;
            const auto& p = snapshot->passiveAilments;
            return p.storm.ExtraPoisons(p.additionalPoisonStacks);
        }

        struct PlayerActiveAilments : Core::PlayerColdState
        {
            double igniteRemainingSec = 0.0;
            double igniteDpsSkyrim = 0.0;
            double bleedRemainingSec = 0.0;
            double bleedDpsSkyrim = 0.0;
            double shockRemainingSec = 0.0;
            double shockMult = 1.0;
            Core::BlindEffect sharedBlind;
        };

        Core::StatEngine* g_statEngine = nullptr;
        Core::CharmSystem* g_charmSystem = nullptr;
        const Core::DataPack* g_dataPack = nullptr;
        const Core::Config* g_config = nullptr;

        std::mutex g_mutex;
        struct AilmentRollForTest
        {
            RE::FormID targetId = 0;
            Core::AilmentKind kind = Core::AilmentKind::Count;
        };
        std::atomic<AilmentRollForTest> g_ailmentRollForTest{};
        std::atomic<RE::FormID> g_passiveRollTargetForTest{};
        Core::AilmentSystem g_ailments;
        struct Ground
        {
            RE::NiPoint3 center;
            float radius;
            RE::FormID place;
            std::uint64_t generation, run;
            Core::JaggedGroundTime time{};
            float magnitude = 1.0f;
        };
        std::vector<Ground> g_ground;
        constexpr double kConsecratedGroundDurationSec = 4.0;
        constexpr double kConsecratedGroundLifeRegenFraction = 0.05;
        constexpr double kConsecratedGroundRadius = 25.0 * Core::kPoe2ToSkyrimDistanceScale;
        struct ConsecratedGround
        {
            RE::NiPoint3 center;
            RE::FormID place;
            std::uint64_t generation, run;
            double remainingSec = kConsecratedGroundDurationSec;
        };
        std::vector<ConsecratedGround> g_consecratedGround;
        // 점화·얼음 지대. 표에 적용 주기가 없어 0.5초마다 적용한다(결정 507 잠정).
        constexpr double kElementalGroundIntervalSec = 0.5;
        constexpr double kChilledGroundLingerSec = 1.0;
        constexpr std::size_t kMaxElementalGrounds = 48;
        constexpr std::size_t kMaxElementalGroundVfx = 24;
        constexpr double kGroundFadeSec = 0.5;  // 끝나기 전 이만큼 동안 연출을 줄인다
        struct ElementalGround
        {
            RE::NiPoint3 center;
            float radius;
            RE::FormID place;
            std::uint64_t generation, run;
            double remainingSec;
            Core::DamagePacket asThough;  // 점화 지대가 준 것으로 치는 피해. 얼음 지대는 비어 있다.
            bool generatesMetaEnergy = false;
            std::uint64_t id = 0;  // 화면 연출의 이름표
            [[nodiscard]] bool Ignites() const noexcept { return asThough.TotalAverage() > 0.0; }
            [[nodiscard]] double Ignition(bool chaosContributes) const noexcept
            {
                const auto average = [this](Core::DamageType type) { return asThough.byType[static_cast<std::size_t>(type)].Average(); };
                return Core::IgnitionDamage(average(Core::DamageType::Fire), average(Core::DamageType::Chaos), chaosContributes);
            }
        };
        std::vector<ElementalGround> g_elementalGround;
        std::uint64_t g_nextElementalGroundId = 0;
        double g_elementalGroundAccumSec = 0.0;
        std::unordered_map<RE::FormID, float> g_slowed;
        // The final tick may remove the wound before the synchronous death callback.
        thread_local RE::FormID t_bleedingActor{};
        struct BleedTick
        {
            RE::FormID previous = t_bleedingActor;
            explicit BleedTick(RE::FormID actor) { t_bleedingActor = actor; }
            ~BleedTick() { t_bleedingActor = previous; }
        };
        std::uint64_t g_groundEpoch{};

        RE::FormID GroundPlace(RE::Actor* actor)
        {
            const auto* cell = actor ? actor->GetParentCell() : nullptr;
            if (!cell) return 0;
            if (!cell->IsExteriorCell()) return cell->GetFormID();
            const auto* world = actor->GetWorldspace();
            return world ? world->GetFormID() : 0;
        }

        void ClearGroundLocked()
        {
            ++g_groundEpoch;
            g_ground.clear();
            g_consecratedGround.clear();
            g_elementalGround.clear();
            g_slowed.clear();
        }
        std::unordered_map<RE::FormID, float> g_appliedSpeedDelta;  // 음수 델타 추적(원복 보장)
        std::unordered_map<RE::FormID, double> g_deadGraceElapsed;  // Q-3: 사망 직후 상태이상 유예 타이머
        PlayerActiveAilments g_playerAilments{};                    // C-22, N-3: 적->플레이어 상태이상
        double g_tickAccumSec = 0.0;
        double g_ailmentTimeSec = 0.0;
        Core::Unravelling g_unravelling;
        std::vector<RE::FormID> g_snipeThaws;
        double g_playerAdvancedThroughSec = 0.0;
        double g_pendingPlayerIgnite = 0.0;
        double g_pendingPlayerBleed = 0.0;

        bool IsMoving(RE::Actor* actor)
        {
            const auto* state = actor ? actor->AsActorState() : nullptr;
            return state && (state->IsSprinting() || state->IsRunning() || state->IsWalking());
        }

        void AdvancePlayerAilments(bool moving)
        {
            const double elapsed = g_ailmentTimeSec - g_playerAdvancedThroughSec;
            g_playerAdvancedThroughSec = g_ailmentTimeSec;
            auto& ailments = g_playerAilments;
            const double bleedMultiplier = moving ? Core::ActiveRuleValues().bleed.movingOrAggravatedMultiplier : 1.0;
            g_pendingPlayerIgnite += ailments.igniteDpsSkyrim * std::min(elapsed, ailments.igniteRemainingSec);
            g_pendingPlayerBleed += ailments.bleedDpsSkyrim * bleedMultiplier * std::min(elapsed, ailments.bleedRemainingSec);
            ailments.AdvanceCold(elapsed);
            ailments.igniteRemainingSec = std::max(0.0, ailments.igniteRemainingSec - elapsed);
            ailments.bleedRemainingSec = std::max(0.0, ailments.bleedRemainingSec - elapsed);
            ailments.shockRemainingSec = std::max(0.0, ailments.shockRemainingSec - elapsed);
        }

        std::mt19937_64& AilmentRng()
        {
            static thread_local std::mt19937_64 rng(static_cast<std::uint64_t>(
                std::chrono::steady_clock::now().time_since_epoch().count()) ^ 0xA113E47ULL);
            return rng;
        }

        unsigned PickChaosAilment(unsigned count)
        {
            return std::uniform_int_distribution<unsigned>(0u, count - 1u)(AilmentRng());
        }

        void ApplyTrackedSpeedDelta(RE::Actor* actor, float desiredDelta)
        {
            if (!actor || actor->IsPlayerRef()) {
                return;  // 플레이어 SpeedMult는 절대 건드리지 않음(결정/검수 안전 규칙)
            }
            const auto fid = actor->GetFormID();
            float prevDelta = 0.0f;
            {
                std::scoped_lock lk(g_mutex);
                if (MapDeviceRuntime::IsUninstallCleanupActive()) {
                    return;
                }
                if (const auto it = g_appliedSpeedDelta.find(fid); it != g_appliedSpeedDelta.end()) {
                    prevDelta = it->second;
                }
                if (std::abs(desiredDelta - prevDelta) < 0.5f) {
                    return;
                }
                if (std::abs(desiredDelta) < 0.5f) {
                    g_appliedSpeedDelta.erase(fid);
                } else {
                    g_appliedSpeedDelta[fid] = desiredDelta;
                }
            }

            if (auto* av = actor->AsActorValueOwner()) {
                const float diff = desiredDelta - prevDelta;
                av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kSpeedMult, diff);
                // Havok 이동 속도 즉시 반영을 위한 CarryWeight 0.01 미세 펄스
                av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight, 0.01f);
                av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight, -0.01f);
            }
        }

        void RevertTrackedSpeedByFormId(RE::FormID fid)
        {
            float prevDelta = 0.0f;
            {
                std::scoped_lock lk(g_mutex);
                const auto it = g_appliedSpeedDelta.find(fid);
                if (it == g_appliedSpeedDelta.end()) {
                    return;
                }
                prevDelta = it->second;
                g_appliedSpeedDelta.erase(it);
            }
            if (std::abs(prevDelta) < 0.01f) {
                return;
            }
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(fid);
            if (!actor) {
                // 재검수 R-9: 지금 찾을 수 없는 액터(셀 언로드 등)의 원복을 버리면 세이브에 감속이 영구히 남는다. 맡겨서 다시 시도한다.
                SaveLoad::DeferSpeedRevert(fid, prevDelta);
                return;
            }
            if (actor->IsPlayerRef() || actor->IsDeleted()) {
                return;
            }
            auto* av = actor->AsActorValueOwner();
            if (!av) {
                SaveLoad::DeferSpeedRevert(fid, prevDelta);
                return;
            }
            av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kSpeedMult, -prevDelta);
            av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight, 0.01f);
            av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kCarryWeight, -0.01f);
        }

        // 걸린 상태 이상을 몸에 보인다. 갱신마다 조금씩 이어 붙이므로 상태가 끝나면 저절로 사라진다.
        void ShowAilments(RE::Actor* actor)
        {
            using BodyLook::Look;
            constexpr float kHoldSec = 0.25f;
            bool frozen{}, chilled{}, shocked{}, burning{};
            {
                std::scoped_lock lk(g_mutex);
                const auto id = actor->GetFormID();
                const auto* state = g_ailments.GetState(id);
                if (!state) return;
                frozen = g_ailments.IsFrozen(id);
                chilled = state->chillRemaining > 0.0;
                shocked = state->shockRemaining > 0.0;
                burning = state->igniteRemaining > 0.0;
            }
            if (frozen) BodyLook::Wear(actor, Look::Frozen, kHoldSec);
            else if (chilled) BodyLook::Wear(actor, Look::Frost, kHoldSec);
            if (shocked) BodyLook::Wear(actor, Look::Shock, kHoldSec);
            if (burning) BodyLook::Wear(actor, Look::Fire, kHoldSec);
        }

        void SyncActorSpeedFromAilment(RE::Actor* actor)
        {
            if (!actor || actor->IsPlayerRef()) return;
            const auto fid = actor->GetFormID();
            const auto* values = actor->AsActorValueOwner();
            if (!values) return;
            const float currentSpeed = values->GetActorValue(RE::ActorValue::kSpeedMult);
            const float fieldSlow = static_cast<float>(std::clamp(std::max(FieldSpellRuntime::SlowRatio(fid),
                BowExpansionRuntime::SlowRatio(fid)), 0.0, 1.0));
            float desired = 0.0f;
            {
                std::scoped_lock lk(g_mutex);
                const auto* state = g_ailments.GetState(fid);
                desired = g_ailments.IsFrozen(fid) ? -95.0f : -static_cast<float>(100.0 * g_ailments.ChillSlowRatio(fid));
                if (fieldSlow > 0) {
                    const auto it = g_appliedSpeedDelta.find(fid);
                    const float ours = it == g_appliedSpeedDelta.end() ? 0 : it->second;
                    desired = std::min(desired, -std::max(0.0f, currentSpeed - ours) * fieldSlow);
                }
                if (state) {
                    const bool pinned = state->poise[static_cast<std::size_t>(Core::PoiseKind::Pin)].activeRemaining > 0;
                    if (pinned || state->debuffs.maimSeconds || state->debuffs.hinderSeconds) {
                        const auto previous = g_appliedSpeedDelta.find(fid);
                        const float ours = previous == g_appliedSpeedDelta.end() ? 0 : previous->second;
                        const float baseline = std::max(0.0f, currentSpeed - ours);
                        desired = std::min(desired, -baseline * (pinned ? 1.0f : 0.30f));
                    }
                }
                if (const auto slow = g_slowed.find(fid); slow != g_slowed.end()) {
                    const auto it = g_appliedSpeedDelta.find(fid);
                    const float ours = it == g_appliedSpeedDelta.end() ? 0 : it->second;
                    desired = std::min(desired, Core::GroundSpeedDelta(0, currentSpeed, ours) * slow->second);
                }
            }
            ApplyTrackedSpeedDelta(actor, desired);
        }

        void TickGround(double elapsed)
        {
            std::uint64_t epoch;
            {
                std::scoped_lock lock(g_mutex);
                if (g_ground.empty() && g_slowed.empty()) return;
                epoch = g_groundEpoch;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto place = GroundPlace(player);
            const auto gen = CombatHooks::CombatGeneration();
            const auto run = MapDeviceRuntime::GetActiveRunId();
            const bool active = place && !player->IsDead() && player->Is3DLoaded() &&
                !MapDeviceRuntime::IsDeathEscapeInFlight() && !MapDeviceRuntime::IsUninstallCleanupActive() &&
                (!run || MapDeviceRuntime::IsRunRewardable(run));
            std::vector<Ground> zones;
            {
                std::scoped_lock lock(g_mutex);
                if (epoch != g_groundEpoch) return;
                std::erase_if(g_ground, [&](Ground& z) {
                    return !active || z.place != place || z.generation != gen || z.run != run || !z.time.Advance(elapsed);
                });
                zones = g_ground;
            }
            std::unordered_map<RE::FormID, float> inside;
            std::unordered_set<RE::FormID> refresh;
            for (const auto& z : zones)
                for (const auto& enemy : SkillExecution::CollectHostileTargets(player, z.center, z.radius))
                    if (enemy && GroundPlace(enemy.get()) == place && !enemy->IsDead() && enemy->Is3DLoaded() &&
                        !TotemRuntime::IsTotem(enemy.get())) {
                        const auto id = enemy->GetFormID();
                        inside[id] = std::max(inside[id], z.magnitude);
                        refresh.insert(id);
                    }
            {
                std::scoped_lock lock(g_mutex);
                if (epoch != g_groundEpoch || gen != CombatHooks::CombatGeneration()) return;
                for (const auto& entry : g_slowed) refresh.insert(entry.first);
                g_slowed.swap(inside);
            }
            for (const auto id : refresh) {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!actor || actor->IsDead() || !actor->Is3DLoaded() || actor->IsDisabled() || actor->IsDeleted())
                    RevertTrackedSpeedByFormId(id);
                else
                    SyncActorSpeedFromAilment(actor);
            }
        }

        [[nodiscard]] bool ValidGroundActor(RE::Actor* actor)
        {
            return actor && !actor->IsDead() && actor->Is3DLoaded() && !actor->IsDisabled() && !actor->IsDeleted();
        }

        // 지대가 유효한 장면이면 플레이어의 자리 ID, 아니면 0
        [[nodiscard]] RE::FormID ActiveGroundPlace(RE::PlayerCharacter* player)
        {
            const auto run = MapDeviceRuntime::GetActiveRunId();
            if (!ValidGroundActor(player) || MapDeviceRuntime::IsDeathEscapeInFlight() ||
                MapDeviceRuntime::IsUninstallCleanupActive() || (run && !MapDeviceRuntime::IsRunRewardable(run))) return 0;
            return GroundPlace(player);
        }

        // 풀림이 지금 고른 상태 이상. 패시브가 없으면 None이다.
        Core::ChaosAilment UnravellingCycle(const Core::StatSnapshot& stats)
        {
            if (!stats.passiveAilments.choiceRules || !stats.passiveAilments.unravelling) return Core::ChaosAilment::None;
            std::scoped_lock lock(g_mutex);
            return g_unravelling.Advance(true, 0.0, PickChaosAilment);
        }

        void AddElementalGround(ElementalGround zone)
        {
            if (!std::isfinite(zone.radius) || zone.radius <= 0.0f || !std::isfinite(zone.remainingSec) || zone.remainingSec <= 0.0 ||
                !std::isfinite(zone.center.x) || !std::isfinite(zone.center.y) || !std::isfinite(zone.center.z)) return;
            zone.place = ActiveGroundPlace(RE::PlayerCharacter::GetSingleton());
            if (!zone.place) return;
            zone.run = MapDeviceRuntime::GetActiveRunId();
            std::scoped_lock lock(g_mutex);
            if (zone.generation != CombatHooks::CombatGeneration()) return;
            if (g_elementalGround.size() >= kMaxElementalGrounds) g_elementalGround.erase(g_elementalGround.begin());
            zone.id = ++g_nextElementalGroundId;
            g_elementalGround.push_back(std::move(zone));
        }

        // 구형 번개처럼 촘촘히 남는 지대를 모두 그리면 빛이 겹쳐 하얗게 뭉친다. 먼저 생긴 것부터 그리고,
        // 이미 그린 같은 종류의 지대가 거의 덮는 자리는 건너뛴다. 덮던 지대가 줄어들기 시작하면 그다음 것이 이어받는다.
        void DrawElementalGround(std::span<const ElementalGround> zones, const RE::NiPoint3& viewer)
        {
            std::vector<const ElementalGround*> drawn;
            for (const auto& zone : zones) {
                if (drawn.size() >= kMaxElementalGroundVfx) return;
                if (zone.center.GetDistance(viewer) > 3000.0f) continue;
                if (std::ranges::any_of(drawn, [&](const ElementalGround* other) {
                        return other->remainingSec > kGroundFadeSec && other->Ignites() == zone.Ignites() &&
                            zone.radius <= other->radius * 1.1f &&
                            zone.center.GetDistance(other->center) < other->radius * 0.65f;
                    })) continue;
                ModelEffects::Hold(ModelEffects::Owner::Ground, zone.id,
                    zone.Ignites() ? ModelEffects::kGroundIgnited : ModelEffects::kGroundChilled, zone.center,
                    zone.radius / ModelEffects::kModelRadius * static_cast<float>(std::clamp(zone.remainingSec / kGroundFadeSec, 0.05, 1.0)));
                SoundEffects::Hold(zone.Ignites() ? Core::SoundCue::GroundFire : Core::SoundCue::GroundCold, zone.center);
                drawn.push_back(&zone);
            }
        }

        void TickElementalGround(double elapsed)
        {
            {
                std::scoped_lock lock(g_mutex);
                if (g_elementalGround.empty()) {
                    g_elementalGroundAccumSec = 0.0;
                    return;
                }
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto place = ActiveGroundPlace(player);
            const auto generation = CombatHooks::CombatGeneration();
            const auto run = MapDeviceRuntime::GetActiveRunId();
            std::vector<ElementalGround> zones;
            {
                std::scoped_lock lock(g_mutex);
                std::erase_if(g_elementalGround, [&](ElementalGround& zone) {
                    zone.remainingSec -= elapsed;
                    return !place || zone.place != place || zone.generation != generation || zone.run != run || zone.remainingSec <= 0.0;
                });
                zones = g_elementalGround;
                g_elementalGroundAccumSec += elapsed;
            }
            if (zones.empty()) return;
            DrawElementalGround(zones, player->GetPosition());
            if (g_elementalGroundAccumSec < kElementalGroundIntervalSec) return;
            g_elementalGroundAccumSec = 0.0;

            struct Standing
            {
                RE::NiPointer<RE::Actor> actor;
                const ElementalGround* fire = nullptr;
                bool chilled = false;
            };
            Core::HitAilmentInput ignition;
            if (const auto stats = g_statEngine->GetSnapshot()) ignition.SetChaosAilments(stats->passiveAilments, true, UnravellingCycle(*stats));
            std::unordered_map<RE::FormID, Standing> inside;
            for (const auto& zone : zones) {
                for (const auto& enemy : SkillExecution::CollectHostileTargets(player, zone.center, zone.radius)) {
                    if (!ValidGroundActor(enemy.get()) || GroundPlace(enemy.get()) != place || TotemRuntime::IsTotem(enemy.get())) continue;
                    auto& standing = inside[enemy->GetFormID()];
                    standing.actor = enemy;
                    if (!zone.Ignites()) standing.chilled = true;
                    else if (!standing.fire || standing.fire->Ignition(ignition.chaosContributesToIgnite) <
                        zone.Ignition(ignition.chaosContributesToIgnite)) standing.fire = &zone;
                }
            }
            for (const auto& [id, standing] : inside) {
                Core::SkillAilmentModifiers ground;
                ground.skipHeavyStun = true;
                ground.ignitedGround = standing.fire != nullptr;
                ground.chilledGroundSeconds = standing.chilled ? kChilledGroundLingerSec : 0.0;
                (void)AilmentRuntime::ApplyPlayerHitAilments(standing.actor.get(),
                    standing.fire ? standing.fire->asThough : Core::DamagePacket{}, false, AilmentRuntime::HitKind::Spell,
                    0.0, false, 0.0, 0.0, 0.0, standing.fire != nullptr, 0.0, ground, nullptr,
                    standing.fire && standing.fire->generatesMetaEnergy, {}, generation);
            }
        }

        void TickConsecratedGround(double elapsed, const Core::StatSnapshot* stats)
        {
            std::uint64_t epoch;
            {
                std::scoped_lock lock(g_mutex);
                if (g_consecratedGround.empty()) return;
                epoch = g_groundEpoch;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto place = GroundPlace(player);
            const auto generation = CombatHooks::CombatGeneration();
            const auto run = MapDeviceRuntime::GetActiveRunId();
            const bool active = place && ValidGroundActor(player) &&
                !MapDeviceRuntime::IsDeathEscapeInFlight() && !MapDeviceRuntime::IsUninstallCleanupActive() &&
                (!run || MapDeviceRuntime::IsRunRewardable(run));
            std::vector<std::pair<RE::NiPoint3, double>> zones;
            {
                std::scoped_lock lock(g_mutex);
                if (epoch != g_groundEpoch || generation != CombatHooks::CombatGeneration()) return;
                std::erase_if(g_consecratedGround, [&](ConsecratedGround& zone) {
                    if (!active || zone.place != place || zone.generation != generation || zone.run != run) return true;
                    const double duration = std::min(zone.remainingSec, elapsed);
                    zones.emplace_back(zone.center, duration);
                    zone.remainingSec -= duration;
                    return zone.remainingSec <= 0.0;
                });
            }
            if (zones.empty()) return;

            const auto apply = [&](RE::Actor* actor) {
                if (!ValidGroundActor(actor) || TotemRuntime::IsTotem(actor) || GroundPlace(actor) != place ||
                    !SkillExecution::IsAllyOfPlayer(player, actor)) return;
                const auto position = actor->GetPosition();
                double duration = 0.0;
                for (const auto& [center, seconds] : zones) {
                    if (position.GetDistance(center) <= kConsecratedGroundRadius) {
                        duration = std::max(duration, seconds);
                    }
                }
                if (duration <= 0.0) return;
                {
                    std::scoped_lock lock(g_mutex);
                    if (epoch != g_groundEpoch || generation != CombatHooks::CombatGeneration()) return;
                }
                auto* values = actor->AsActorValueOwner();
                if (!values) return;

                constexpr auto health = RE::ActorValue::kHealth;
                const double maximumLife = actor->GetActorValueMax(health);
                const double currentLife = values->GetActorValue(health);
                const double fraction = kConsecratedGroundLifeRegenFraction * duration;
                if (actor == player) {
                    if (!stats || !stats->poe2Passives) return;
                    auto& es = Core::GetPlayerEnergyShield();
                    const double maximumEs = stats->excessLifeRegenToEs ? es.Snapshot().max : 0.0;
                    const auto recovery = Core::ConvertLifeRegeneration(stats->poeMaxLife * fraction,
                        currentLife, maximumLife, maximumEs, *stats);
                    if (recovery.life > 0.0) values->RestoreActorValue(health, static_cast<float>(recovery.life));
                    if (recovery.energyShield > 0.0) es.Recover(recovery.energyShield);
                } else {
                    const double recovery = std::min(maximumLife * fraction, maximumLife - currentLife);
                    if (recovery > 0.0) values->RestoreActorValue(health, static_cast<float>(recovery));
                }
            };
            apply(player);
            if (const auto* lists = RE::ProcessLists::GetSingleton()) {
                for (const auto& handle : lists->highActorHandles) {
                    const auto actor = handle.get();
                    if (actor && actor.get() != player) apply(actor.get());
                }
            }
        }
    }

    void AilmentRuntime::CreateJaggedGround(RE::Actor* target, float radius, std::uint64_t generation)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto place = GroundPlace(target);
        if (!place || place != GroundPlace(player) || !std::isfinite(radius) || radius <= 0 ||
            TotemRuntime::IsTotem(target) || SkillExecution::IsAllyOfPlayer(player, target)) return;
        Ground zone{target->GetPosition(), radius, place, generation, MapDeviceRuntime::GetActiveRunId()};
        const auto snapshot = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        if (snapshot && snapshot->passiveAilments.choiceRules) {
            const auto& s = snapshot->passiveAilments.storm;
            zone.time.remaining *= 1.0 + s.jaggedDuration / 100.0;
            zone.magnitude = static_cast<float>(1.0 + s.jaggedMagnitude / 100.0);
        }
        std::scoped_lock lock(g_mutex);
        if (generation == CombatHooks::CombatGeneration()) g_ground.push_back(zone);
    }

    void AilmentRuntime::CreateConsecratedGround(RE::Actor* target, std::uint64_t generation)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!ValidGroundActor(player) || !target || !target->Is3DLoaded() ||
            target->IsDisabled() || target->IsDeleted()) return;
        const auto place = GroundPlace(target);
        if (!place || place != GroundPlace(player) || MapDeviceRuntime::IsDeathEscapeInFlight() ||
            MapDeviceRuntime::IsUninstallCleanupActive()) return;
        const auto run = MapDeviceRuntime::GetActiveRunId();
        if (run && !MapDeviceRuntime::IsRunRewardable(run)) return;
        const auto center = target->GetPosition();
        if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z)) return;
        std::scoped_lock lock(g_mutex);
        if (generation == CombatHooks::CombatGeneration()) {
            g_consecratedGround.push_back({center, place, generation, run});
        }
    }

    bool AilmentRuntime::OnConsecratedGround(RE::Actor* actor)
    {
        const auto place = GroundPlace(actor);
        if (!place) return false;
        const auto position = actor->GetPosition();
        std::scoped_lock lock(g_mutex);
        return std::ranges::any_of(g_consecratedGround, [&](const ConsecratedGround& zone) {
            return zone.place == place && zone.generation == CombatHooks::CombatGeneration() &&
                position.GetDistance(zone.center) <= kConsecratedGroundRadius;
        });
    }

    void AilmentRuntime::RefreshFieldSpeed(RE::Actor* actor)
    {
        if (actor && !actor->IsPlayerRef()) SyncActorSpeedFromAilment(actor);
    }

    AilmentRuntime::Surface AilmentRuntime::OverlappingGround(const RE::NiPoint3& center, float radius, std::uint64_t generation)
    {
        Surface result{};
        const auto scene = FieldScene::Current();
        if (!scene || scene->generation != generation) return result;
        const auto place = GroundPlace(RE::PlayerCharacter::GetSingleton());
        std::scoped_lock lock(g_mutex);
        for (const auto& zone : g_elementalGround) {
            if (zone.generation != generation || zone.place != place || zone.run != scene->run ||
                zone.remainingSec <= 0 || zone.center.GetDistance(center) > radius + zone.radius) continue;
            if (!zone.Ignites()) result.cold = true;
            else if (zone.asThough.TotalAverage() > result.fire.TotalAverage()) result.fire = zone.asThough;
        }
        return result;
    }

    void AilmentRuntime::CreateIgnitedGround(const RE::NiPoint3& center, float radius, double seconds,
        const Core::DamagePacket& asThough, bool generatesMetaEnergy, std::uint64_t generation)
    {
        if (asThough.TotalAverage() > 0.0) {
            AddElementalGround({ center, radius, 0, generation, 0, seconds, asThough, generatesMetaEnergy });
            if (seconds > 0 && radius > 0 && generation == CombatHooks::CombatGeneration())
                BowExpansionRuntime::IgniteArea(center, radius, generation);
        }
    }

    void AilmentRuntime::CreateChilledGround(const RE::NiPoint3& center, float radius, double seconds, std::uint64_t generation)
    {
        AddElementalGround({ center, radius, 0, generation, 0, seconds, {} });
    }

    void AilmentRuntime::Initialize(
        Core::StatEngine* statEngine,
        Core::CharmSystem* charmSystem,
        const Core::DataPack* dataPack,
        const Core::Config* config)
    {
        g_statEngine = statEngine;
        g_charmSystem = charmSystem;
        g_dataPack = dataPack;
        g_config = config;
    }

    void AilmentRuntime::Tick(double deltaSec, bool gamePaused)
    {
        if (gamePaused || !std::isfinite(deltaSec) || deltaSec <= 0.0 || !g_dataPack || !g_config || !g_statEngine) {
            return;
        }
        const auto currentStats = g_statEngine->GetSnapshot();
        RefreshChoiceEffects(currentStats.get());
        TickGround(deltaSec);
        TickElementalGround(deltaSec);
        double step;
        double now;
        TickConsecratedGround(deltaSec, currentStats.get());
        {
            std::scoped_lock lk(g_mutex);
            g_unravelling.Advance(currentStats && currentStats->passiveAilments.choiceRules &&
                currentStats->passiveAilments.unravelling, deltaSec, PickChaosAilment);
            g_playerAilments.sharedBlind.Advance(deltaSec);
            g_ailmentTimeSec += deltaSec;
            g_tickAccumSec += deltaSec;
            if (g_tickAccumSec < kDoTTickIntervalSec) {
                return;
            }
            now = g_ailmentTimeSec;
            step = g_tickAccumSec;
            g_tickAccumSec = 0.0;
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead()) {
            return;
        }

        const bool playerMoving = IsMoving(player);
        const auto playerStats = g_statEngine->GetSnapshot();
        double playerIgniteSkyrim;
        double playerBleedSkyrim;
        double playerStaminaDrain;
        {
            std::scoped_lock lk(g_mutex);
            if (playerStats && playerStats->bleedImmune &&
                (playerStats->chaosInoculation || playerStats->passiveAilments.bleedImmune)) {
                g_playerAilments.bleedRemainingSec = 0.0;
                g_playerAilments.bleedDpsSkyrim = 0.0;
                g_pendingPlayerBleed = 0.0;
            }
            if (playerStats && playerStats->passiveAilments.choiceRules) {
                const auto& s = playerStats->passiveAilments.storm;
                if (s.Immune(Core::AilmentKind::Ignite))
                    g_playerAilments.igniteRemainingSec = g_playerAilments.igniteDpsSkyrim = g_pendingPlayerIgnite = 0;
                if (s.Immune(Core::AilmentKind::Shock)) {
                    g_playerAilments.shockRemainingSec = 0;
                    g_playerAilments.shockMult = 1.0;
                }
                if (s.Immune(Core::AilmentKind::Chill)) g_playerAilments.ClearChill();
            }
            AdvancePlayerAilments(playerMoving);
            playerIgniteSkyrim = std::exchange(g_pendingPlayerIgnite, 0.0);
            playerBleedSkyrim = std::exchange(g_pendingPlayerBleed, 0.0);
            playerStaminaDrain = std::exchange(g_playerAilments.pendingStaminaDrain, 0.0);
        }
        if ((playerIgniteSkyrim > 0.0 || playerBleedSkyrim > 0.0 || playerStaminaDrain > 0.0) && !player->IsInKillMove()) {
            if (auto* pav = player->AsActorValueOwner()) {
                // DPS는 피격 방어·편향 후, 난이도 적용 전의 타격 피해에서 계산한다.
                // 마법 지속 피해와 같이 ES와 MoM에 난이도를 넘기고 남은 생명 피해에 한 번 적용한다.
                const double difficulty = SkillExecution::GetDifficultyMultiplier(true);
                auto& es = Core::GetPlayerEnergyShield();
                if (playerStats) {
                    playerIgniteSkyrim *= playerStats->passiveAilments.DamageTakenFactor();
                    playerBleedSkyrim *= playerStats->passiveAilments.DamageTakenFactor();
                }
                const double igniteBypass = playerStats ? Core::PlayerDamageBypassingEnergyShield(playerIgniteSkyrim, *playerStats) : 0.0;
                const auto ignite = es.AbsorbDamage(playerIgniteSkyrim - igniteBypass, difficulty, false, Core::AilmentKind::Ignite);
                const auto bleed = es.AbsorbDamage(playerBleedSkyrim, difficulty, false, Core::AilmentKind::Bleed);
                const double rawAfterEs = igniteBypass + ignite.remainingRawDamage + bleed.remainingRawDamage;
                const double rawAfterMom = ApplyPlayerDotMindOverMatter(rawAfterEs, difficulty, player);
                if (rawAfterMom > 0.0) {
                    const double curHp = static_cast<double>(pav->GetActorValue(RE::ActorValue::kHealth));
                    const double remaining = playerStats ? PassiveRuntime::SpendOverflow(*playerStats, player, rawAfterMom * difficulty)
                                                         : rawAfterMom * difficulty;
                    const double afterWard = playerStats ? RunicWardRuntime::Protect(*playerStats, player, remaining,
                        1.0, CombatHooks::CombatGeneration()) : remaining;
                    const double safeDmg = std::min(afterWard, std::max(0.0, curHp - 1.0));
                    if (safeDmg > 0.0) {
                        pav->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth,
                            -static_cast<float>(safeDmg));
                    }
                }
                if (playerStaminaDrain > 0.0) {
                    const double curStam = static_cast<double>(pav->GetActorValue(RE::ActorValue::kStamina));
                    const double safeDrain = std::min(playerStaminaDrain, std::max(0.0, curStam));
                    if (safeDrain > 0.0) {
                        pav->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kStamina,
                            -static_cast<float>(safeDrain));
                    }
                }
            }
        }

        std::vector<RE::FormID> ids;
        {
            std::scoped_lock lk(g_mutex);
            ids = g_ailments.ActiveActorIds();
            // 지대·방벽의 감속만 남은 적은 상태 이상 목록에 없다. 핸들이 사라져도 아래 원복·재시도 경로를 탄다.
            for (const auto& [id, delta] : g_appliedSpeedDelta)
                if (delta != 0 && !g_ailments.GetState(id)) ids.push_back(id);
            // 동결이 마지막 상태였으면 이미 목록에서 빠졌다. 속도 원복을 위해 한 번은 더 방문한다.
            for (const auto id : g_snipeThaws)
                if (std::ranges::find(ids, id) == ids.end()) ids.push_back(id);
            g_snipeThaws.clear();
        }
        if (auto& impales = Core::ActiveEnemyImpales(); impales.Active()) {
            const auto impaledIds = impales.ActorIds();
            ids.insert(ids.end(), impaledIds.begin(), impaledIds.end());
            std::ranges::sort(ids);
            ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
        }
        if (ids.empty()) {
            return;
        }

        const auto snap = g_statEngine->GetSnapshot();
        const std::uint32_t exileLevel = snap ? snap->exileLevel : 1u;
        const auto additionalPoisonStacks = AdditionalPoisonStacks(snap.get());

        for (const auto fid : ids) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(fid);
            if (!actor || !actor->Is3DLoaded() || actor->IsDeleted() || actor->IsDisabled()) {
                RevertTrackedSpeedByFormId(fid);
                Core::ActiveEnemyImpales().Remove(fid);
                std::scoped_lock lk(g_mutex);
                g_ailments.RemoveActor(fid);
                g_deadGraceElapsed.erase(fid);
                continue;
            }
            if (actor->IsDead()) {
                Core::ActiveEnemyImpales().Remove(fid);
                // Q-3: 사망 직후에는 감속만 즉시 원복하고, DeathListener의 Herald of Ice / Berek's Respite가
                // 상태를 읽을 수 있도록 최대 3초 유예한 뒤 정리한다.
                RevertTrackedSpeedByFormId(fid);
                std::scoped_lock lk(g_mutex);
                if (!g_ailments.GetState(fid)) continue;
                double& elapsed = g_deadGraceElapsed[fid];
                elapsed += step;
                if (elapsed >= kDeadAilmentGraceSec) {
                    g_ailments.RemoveActor(fid);
                    g_deadGraceElapsed.erase(fid);
                }
                continue;
            }

            const bool isMoving = IsMoving(actor);

            Core::AilmentTickDamage dot{};
            {
                std::scoped_lock lk(g_mutex);
                dot = g_ailments.TickActorAt(fid, now, isMoving, additionalPoisonStacks);
            }

            SyncActorSpeedFromAilment(actor);
            ShowAilments(actor);

            const auto dealDot = [&](double damage, Core::DamageType type, bool bypass, double coveredFraction) {
                (void)SkillExecution::DealDirectSkillDamage(actor, damage, type, false, bypass, true,
                    std::nullopt, nullptr, nullptr, nullptr, true, nullptr, SkillExecution::Origin::Other, coveredFraction);
            };
            if (dot.firePoeDamage > 0.0) {
                const double skDmg = Core::ConvertOffenseHit(dot.firePoeDamage, exileLevel, *g_dataPack, *g_config);
                dealDot(skDmg, Core::DamageType::Fire, false, dot.holyFire / dot.firePoeDamage);
            }
            if (dot.physPoeDamage > 0.0 && !actor->IsDead()) {
                const double skDmg = Core::ConvertOffenseHit(dot.physPoeDamage, exileLevel, *g_dataPack, *g_config);
                const bool bypassesEs = snap && snap->poe2Passives && Core::ActiveRuleValues().energyShield.bleedBypasses;
                const BleedTick bleeding(fid);
                dealDot(skDmg, Core::DamageType::Physical, bypassesEs, dot.holyBleed / dot.physPoeDamage);
            }
            if (dot.chaosPoeDamage > 0.0 && !actor->IsDead()) {
                const double skDmg = Core::ConvertOffenseHit(dot.chaosPoeDamage, exileLevel, *g_dataPack, *g_config);
                const bool bypassesEs = !snap || !snap->poe2Passives || Core::ActiveRuleValues().energyShield.poisonBypasses;
                dealDot(skDmg, Core::DamageType::Chaos, bypassesEs, dot.holyPoison / dot.chaosPoeDamage);
            }
            if (dot.minionPoisonPoe > 0.0 && !actor->IsDead()) {
                const double skDmg = Core::ConvertOffenseHit(dot.minionPoisonPoe, exileLevel, *g_dataPack, *g_config);
                const bool bypassesEs = !snap || !snap->poe2Passives || Core::ActiveRuleValues().energyShield.poisonBypasses;
                // Same proxy attribution as the swarm's direct hit. No player kill or chaos-link proc.
                const RetinueRuntime::CompanionDamage scope;
                (void)SkillExecution::DealDirectSkillDamage(actor, skDmg, Core::DamageType::Chaos, false, bypassesEs, true,
                    std::nullopt, nullptr, nullptr, nullptr, false, nullptr, SkillExecution::Origin::Totem,
                    dot.holyMinionPoison / dot.minionPoisonPoe);
            }
            if (dot.chaosIgnitePoeDamage > 0.0 && !actor->IsDead()) {
                const double skDmg = Core::ConvertOffenseHit(dot.chaosIgnitePoeDamage, exileLevel, *g_dataPack, *g_config);
                dealDot(skDmg, Core::DamageType::Chaos, false, dot.holyChaosIgnite / dot.chaosIgnitePoeDamage);
            }
        }
    }

    AilmentRuntime::SpellHit RollSpellHit(const Core::TriggeredSpellCast& cast,
        double damageRoll01, double critRoll01, double damageMultiplier,
        Core::TargetAilmentHitDamage& targetHit) noexcept
    {
        AilmentRuntime::SpellHit hit;
        if (!g_dataPack || !g_config) {
            return hit;
        }
        hit.skyrimDamagePerPoe = Core::ConvertOffenseHit(1.0, cast.exileLevel, *g_dataPack, *g_config);
        const auto rollDamage = [&](const Core::TriggeredSpellCast& source) {
            hit.skyrimDamage = Core::SkillSystem::RollTriggeredSpellSkyrimDamage(
                source, *g_dataPack, *g_config, damageRoll01, critRoll01, hit.isCrit) * damageMultiplier;
            const double critMultiplier = hit.isCrit ? std::max(1.0, source.critMultiplierPct / 100.0) : 1.0;
            static_cast<Core::DamagePacket&>(hit.poeDamage) =
                Core::RollSpellDamagePacket(source.poeBaseHitDamage, damageRoll01, critMultiplier * damageMultiplier);
            if (hit.isCrit) hit.targetCritical = source.targetCritical;
            targetHit = source.targetAilmentHitDamage;
            if (targetHit.HasModifiers()) {
                targetHit.basis =
                    Core::RollSpellDamagePacket(source.targetAilmentHitDamage.basis, damageRoll01, critMultiplier * damageMultiplier);
            }
        };
        if (Core::HasRandomElementExtra(cast.poeBaseHitDamage) ||
            Core::HasRandomElementExtra(cast.targetAilmentHitDamage.basis)) {
            std::uniform_int_distribution<std::size_t> element(0, 2);
            auto resolved = cast;
            const auto chosen = element(AilmentRng());
            resolved.poeBaseHitDamage = Core::ResolveRandomElementExtra(cast.poeBaseHitDamage, chosen);
            resolved.targetAilmentHitDamage.basis = Core::ResolveRandomElementExtra(cast.targetAilmentHitDamage.basis, chosen);
            rollDamage(resolved);
            const auto& ranges = hit.poeDamage.byType;
            const auto dominant = std::ranges::max_element(ranges, {}, &Core::DamageRange::Average);
            hit.resolvedDominantType = static_cast<Core::DamageType>(dominant - ranges.begin());
        } else {
            rollDamage(cast);
        }
        const auto* gem = g_dataPack->FindGem(cast.gemId, SaveLoad::WorldGemGeneration());
        hit.poeDamage.fireSpell = gem && gem->kind == Core::GemKind::Spell && gem->skillTypes.contains("Fire");
        hit.poeDamage.projectileAilmentChanceIncPct = cast.projectileAilmentChanceIncPct;
        hit.igniteChancePct = cast.igniteChancePct;
        hit.starforgeShock = cast.starforgeShock;
        return hit;
    }

    AilmentRuntime::SpellHit AilmentRuntime::RollSpellHit(const Core::TriggeredSpellCast& cast,
        double damageRoll01, double critRoll01, double damageMultiplier) noexcept
    {
        Core::TargetAilmentHitDamage ignored;
        return Runtime::RollSpellHit(cast, damageRoll01, critRoll01, damageMultiplier, ignored);
    }

    namespace
    {
        // Read the same pre-hit state for ordinary damage and the critical bonus.
        // Armour loss from this hit is accumulated later in ApplyPlayerHitAilments.
        Core::PassiveObservations HitTarget(RE::Actor* target, const Core::TargetCriticalBonus& critical,
            const Core::ConditionalPassives* conditions = nullptr, bool checkOpening = false,
            const Core::PassiveFlags* preHitLife = nullptr)
        {
            Core::PassiveFlags life;
            checkOpening |= critical.openingPct != 0.0;
            if (preHitLife) life = *preHitLife;
            else if (conditions || critical.lowLifePct || checkOpening) life = PassiveRuntime::TargetLife(target, checkOpening);
            if (conditions || critical.fullyBrokenPct)
                return PassiveRuntime::Target(target, life, conditions && conditions->needsTargetTraits);
            Core::PassiveObservations observed;
            observed.flags = life;
            return observed;
        }

        [[nodiscard]] double MarkOn(const RE::Actor* target, const Core::TargetCriticalBonus& critical)
        {
            return critical.markEffect > 0.0 ? SkillBuffRuntime::MarkCritBonusPct(target->GetFormID()) : 0.0;
        }
    }

    double TargetCriticalFactor(RE::Actor* target, const Core::TargetCriticalBonus& bonus,
        const Core::PassiveFlags* preHitLife)
    {
        if (!target || !bonus.Active()) return 1.0;
        const auto* actor = bonus.stunnedPct ? target->AsActorState() : nullptr;
        const bool staggered = actor && actor->IsStaggered();
        const auto observations = HitTarget(target, bonus, nullptr, false, preHitLife);
        const auto id = target->GetFormID();
        const double mark = MarkOn(target, bonus);
        const std::scoped_lock lock(g_mutex);
        return bonus.Factor(staggered, observations.flags, g_ailments.GetState(id), mark);
    }

    bool ResolveTargetAilmentHit(RE::Actor* target, Core::DamagePacket& packet,
        const Core::TargetAilmentHitDamage& modifiers, Core::DamagePacket& ailmentDamage,
        const Core::TargetCriticalBonus& critical, const Core::PassiveFlags* preHitLife)
    {
        if (!target || (!critical.Active() && !modifiers.HasModifiers() &&
            std::ranges::none_of(packet.targetAilmentExtra, [](const auto& range) { return range.max > 0.0; }))) {
            ailmentDamage = packet;
            return false;
        }
        const auto actorId = target->GetFormID();
        const auto* actor = critical.stunnedPct ? target->AsActorState() : nullptr;
        const bool staggered = actor && actor->IsStaggered();
        const auto observations = HitTarget(target, critical, modifiers.conditional.get(),
            modifiers.openingBlowDamageIncPct != 0.0, preHitLife);
        const double mark = MarkOn(target, critical);
        const std::scoped_lock lock(g_mutex);
        const auto* state = g_ailments.GetState(actorId);
        const bool changed = Core::ResolveTargetAilmentHit(packet, modifiers, state, ailmentDamage, observations);
        return Core::ApplyTargetCritical(packet, ailmentDamage, critical, staggered, observations.flags, state, mark) || changed;
    }

    NativeHitDamage ResolveNativeHit(RE::Actor* target, const Core::DamagePacket& base, const Core::StatSnapshot& stats,
        const Core::NativeHitKind& kind, bool isFireSpell, bool mace, bool noElemental, bool noChaos,
        const Core::TargetCriticalBonus& critical, const Core::PassiveFlags* preHitLife,
        Core::TargetAilmentHitDamage* capture)
    {
        NativeHitDamage out{ .hit = base };
        Core::TargetAilmentHitDamage targetHit;
        Core::ApplyNativeHitBonuses(out.hit, stats, kind, isFireSpell, mace, targetHit);
        if (Core::HasRandomElementExtra(out.hit) || Core::HasRandomElementExtra(targetHit.basis)) {
            const auto chosen = std::uniform_int_distribution<std::size_t>(0, out.hit.randomElementExtra.size() - 1)(AilmentRng());
            out.hit = Core::ResolveRandomElementExtra(out.hit, chosen);
            targetHit.basis = Core::ResolveRandomElementExtra(targetHit.basis, chosen);
        }
        Core::FilterDamagePacket(out.hit, noElemental, noChaos);
        Core::FilterDamagePacket(targetHit.basis, noElemental, noChaos);
        out.beforeTarget = out.hit;
        // Repeated strikes share this roll, not the first victim's condition flags.
        if (capture) *capture = targetHit;
        if (kind.area) {
            out.aftershockOpeningExtra = targetHit.AftershockOpeningExtra();
            out.aftershockDistance = Core::MeleeDistanceDamage::From(targetHit);
        }
        Core::PassiveFlags life;
        if (target && targetHit.openingLife > 0.0) {
            if (!preHitLife) {
                life = PassiveRuntime::TargetLife(target, true);
                preHitLife = &life;
            }
            if (Core::IsOpening(*preHitLife)) out.openingLife = targetHit.openingLife;
        }
        (void)ResolveTargetAilmentHit(target, out.hit, targetHit, out.ailments, critical, preHitLife);
        // A delayed aftershock must evaluate the new victim, so keep beforeTarget unscaled.
        if (target && kind.attack && kind.supportDamage.closeCombatPct > 0.0) {
            if (const auto* player = RE::PlayerCharacter::GetSingleton()) {
                const auto at = player->GetPosition();
                const auto to = target->GetPosition();
                const auto metres = Core::CloseCombatDistanceMetres(kind.supportDamage, {at.x, at.y, at.z}, {to.x, to.y, to.z});
                kind.supportDamage.ApplyCloseCombat(metres, out.hit, out.ailments);
            }
        }
        return out;
    }

    bool AilmentRuntime::ResolveTargetAilmentExtra(RE::Actor* target, Core::DamagePacket& packet)
    {
        Core::DamagePacket ignored;
        return ResolveTargetAilmentHit(target, packet, {}, ignored);
    }

    void AilmentRuntime::ApplyTotemBuildup(RE::Actor* target, Core::DamageType type, double dealtSkyrim,
        const Core::TotemShot& shot, const Core::StatSnapshot& stats, std::uint64_t generation)
    {
        if (!target || !stats.poe2Passives || !stats.passiveAilments.choiceRules || !g_dataPack ||
            !std::isfinite(dealtSkyrim) || dealtSkyrim <= 0 || shot.damageOverTime || type >= Core::DamageType::Count ||
            target->IsDeleted() || target->IsDead() || TotemRuntime::IsTotem(target) ||
            SkillExecution::IsAllyOfPlayer(RE::PlayerCharacter::GetSingleton(), target)) return;

        const auto id = target->GetFormID();
        const auto map = MapDeviceRuntime::GetMapKillContext(id, 0);
        const auto level = map.rewardMonsterLevel ? map.rewardMonsterLevel : stats.exileLevel;
        const double hit = Core::MapSystem::EstimateVanillaHitPoe(dealtSkyrim, stats.exileLevel, *g_dataPack);
        auto in = Core::TotemBuildupInput(type, hit, shot, &stats.passiveAilments.storm);
        in.targetPoiseThresholdPoe = Core::MapSystem::PoiseThreshold(level);
        in.isMapBoss = map.isBoss;
        in.isBossOrDragon = SkillExecution::IsBossOrDragon(target);
        if (const auto profile = MonsterRuntime::GetProfileCopy(id)) in.targetRarity = profile->rarity;
        const bool moving = IsMoving(target);
        Core::AilmentApplyResult result;
        {
            std::scoped_lock lock(g_mutex);
            if (generation != CombatHooks::CombatGeneration() || MapDeviceRuntime::IsUninstallCleanupActive()) return;
            result = g_ailments.ApplyHitAilmentsAt(id, in, g_ailmentTimeSec, moving);
        }
        // No player hit, rage, mark, recovery, meta or kill events for a turret.
        if (result.appliedHeavyStun) HitReaction::OnHeavyStun(target);
        if (result.appliedFreeze) {
            SyncActorSpeedFromAilment(target);
            if (!result.appliedHeavyStun && target->Is3DLoaded() && !target->IsDead()) {
                target->SetGraphVariableFloat("staggerMagnitude", 0.5f);
                (void)target->NotifyAnimationGraph("staggerStart");
            }
        }
    }

    Core::AilmentApplyResult AilmentRuntime::ApplyPlayerHitAilments(
        RE::Actor* target, const SpellDamage& damage, bool isCrit, HitKind kind,
        double igniteChancePct, bool starforgeShock, bool generatesMetaEnergy, Core::PassiveFlags preHitLife)
    {
        return ApplyPlayerHitAilments(target, damage, isCrit, kind, igniteChancePct, starforgeShock, 0.0,
            0.0, 0.0, damage.fireSpell, damage.projectileAilmentChanceIncPct, damage.skillAilments,
            &damage.skillPenetrationPct, generatesMetaEnergy, preHitLife);
    }

    Core::AilmentApplyResult AilmentRuntime::ApplyPlayerHitAilments(
        RE::Actor* target,
        const Core::DamagePacket& poeDamage,
        bool isCrit,
        HitKind hitKind,
        double igniteChancePct,
        bool starforgeShock,
        double bleedChancePct,
        double poisonChancePct,
        double shockChancePct,
        bool fireSpell,
        double projectileAilmentChanceIncPct,
        const Core::SkillAilmentModifiers& skillAilments,
        const Core::DamageTypeValues* skillPenetrationPct,
        bool generatesMetaEnergy, Core::PassiveFlags preHitLife, std::uint64_t generation,
        std::shared_ptr<const Core::StatSnapshot> launchStats)
    {
        Core::AilmentApplyResult res{};
        if (MapDeviceRuntime::IsUninstallCleanupActive() ||
            !target || target->IsDeleted() || target->IsPlayerRef() || !g_dataPack || !g_statEngine ||
            TotemRuntime::IsTotem(target) || TotemRuntime::IsDealingDamage()) {
            return res;
        }
        const auto liveStats = g_statEngine->GetSnapshot();
        const auto snap = launchStats ? std::move(launchStats) : liveStats;
        Core::StormPassives launchStorm{};
        const std::uint32_t exileLevel = snap ? snap->exileLevel : 1u;
        const auto targetId = target->GetFormID();
        const auto mapActor = MapDeviceRuntime::GetMapKillContext(targetId, 0);
        const auto monsterLevel = mapActor.rewardMonsterLevel != 0 ? mapActor.rewardMonsterLevel : exileLevel;
        const auto profile = MonsterRuntime::GetProfileCopy(targetId);
        const bool moving = IsMoving(target);

        std::uniform_real_distribution<double> u01(0.0, 1.0);
        Core::HitAilmentInput in{};
        in.skill = skillAilments;
        if (const auto wounds = DaggerSkillRuntime::PoisonFactor(targetId, generation); wounds > 1.0)
            in.skill.poisonEffectMorePct = wounds * (100.0 + in.skill.poisonEffectMorePct) - 100.0;
        if (BowExpansionRuntime::CoveredInOil(target->GetFormID()))
            in.skill.igniteChanceMorePct = 3.0 * (100.0 + in.skill.igniteChanceMorePct) - 100.0;
        // Damage and duration belong to the shot. The stack limit belongs to the
        // current character, even when a rain arrow was released before a refund.
        in.additionalPoisonStacks = AdditionalPoisonStacks(liveStats.get());
        in.ailmentChanceIncPct = projectileAilmentChanceIncPct;
        in.physHitPoe = poeDamage.byType[static_cast<std::size_t>(Core::DamageType::Physical)].Average();
        in.fireHitPoe = poeDamage.byType[static_cast<std::size_t>(Core::DamageType::Fire)].Average();
        in.coldHitPoe = poeDamage.byType[static_cast<std::size_t>(Core::DamageType::Cold)].Average();
        in.lightningHitPoe = poeDamage.byType[static_cast<std::size_t>(Core::DamageType::Lightning)].Average();
        in.chaosHitPoe = poeDamage.byType[static_cast<std::size_t>(Core::DamageType::Chaos)].Average();
        // 결정 237: 맞은 피해 전체가 PoE2 강한 기절 누적에 들어간다(유형별 가중은 미확인이라 넣지 않음).
        in.heavyStunHitPoe = skillAilments.skipHeavyStun ? 0.0 : poeDamage.TotalAverage();
        in.targetAilmentThresholdPoe = Core::MapSystem::AilmentThreshold(monsterLevel);
        in.targetPoiseThresholdPoe = Core::MapSystem::PoiseThreshold(monsterLevel);
        if (snap && snap->spirit.presenceRange > 0.0 && !DaggerSkillRuntime::Hidden()) {
            const auto* owner = RE::PlayerCharacter::GetSingleton();
            if (owner && owner->GetPosition().GetDistance(target->GetPosition()) <= snap->spirit.presenceRange) {
                in.targetAilmentThresholdPoe *= snap->spirit.ailmentFactor;
                in.elementalPoiseFactor = snap->spirit.ailmentFactor;
                in.stunThresholdFactor = snap->spirit.stunFactor;
            }
        }
        in.isCrit = isCrit;
        in.isMapBoss = mapActor.isBoss;
        in.isBossOrDragon = SkillExecution::IsDragonActor(target) || SkillExecution::HasLocationBossRefType(target);
        if (profile) {
            in.targetRarity = profile->rarity;
        }
        if (snap) {
            in.SetChaosAilments(snap->passiveAilments, fireSpell, UnravellingCycle(*snap));
        }
        if (snap && snap->poe2Passives) {
            Core::MonsterHitResistance freezeDefence;
            freezeDefence.poe2 = true;
            freezeDefence.penetrationPct = snap->penetrationPct;
            if (hitKind == HitKind::Attack) {
                freezeDefence.penetrationPct[static_cast<std::size_t>(Core::DamageType::Cold)] += snap->attackElementalPenetrationPct;
            }
            if (skillPenetrationPct) {
                for (const auto type : { Core::DamageType::Cold, Core::DamageType::Chaos }) {
                    const auto index = static_cast<std::size_t>(type);
                    freezeDefence.penetrationPct[index] += (*skillPenetrationPct)[index];
                }
            }
            if (mapActor.runId != 0) {
                Core::MapModSummary mapMods;
                if (MapDeviceRuntime::GetMapActorScaling(targetId, &mapMods).runId == mapActor.runId) {
                    freezeDefence.mapElementalPct = mapMods.monsterElemResPct;
                    freezeDefence.mapChaosPct = mapMods.monsterChaosResPct;
                }
            }
            ElementalFieldRuntime::ApplyResistance(targetId, freezeDefence, generation, target);
            auto resistances = profile.value_or(Core::MonsterProfile{});
            resistances.rarity = Core::MonsterRarity::Normal;
            in.coldDamageAfterResistanceMultiplier =
                Core::MonsterModSystem::IncomingDamageMultiplier(resistances, Core::DamageType::Cold, freezeDefence);
            if (in.chaosContributesToFreeze && in.chaosHitPoe > 0.0) {
                in.chaosDamageAfterResistanceMultiplier =
                    Core::MonsterModSystem::IncomingDamageMultiplier(resistances, Core::DamageType::Chaos, freezeDefence);
            }
        } else if (profile) {
            auto resistances = *profile;
            // Reuse the cold-resistance adjustment without the general rarity damage reduction.
            resistances.rarity = Core::MonsterRarity::Normal;
            in.coldDamageAfterResistanceMultiplier =
                Core::MonsterModSystem::IncomingDamageMultiplier(resistances, Core::DamageType::Cold);
        }
        if ((!snap || !snap->poe2Passives) && in.coldHitPoe > 0.0 && mapActor.runId != 0) {
            Core::MapModSummary mapMods;
            if (MapDeviceRuntime::GetMapActorScaling(targetId, &mapMods).runId == mapActor.runId) {
                in.coldDamageAfterResistanceMultiplier *= std::max(0.25, 1.0 - mapMods.monsterElemResPct / 100.0);
            }
        }
        in.starforgeShock = starforgeShock || (snap && snap->starforgeShock);
        // N-1: 패시브/전역 상태이상 확률을 스킬·타격 개별 확률에 자동 합산
        // 공격·주문 한정 확률은 해당 적중에만 더한다.
        const bool isAttack = (hitKind == HitKind::Attack);
        const bool isSpell = hitKind == HitKind::Spell;
        if (snap) {
            const auto& p = snap->passiveAilments;
            in.aggravatesBleed = p.alwaysAggravateBleed;
            in.bleedBaseDuration = p.bleedBaseDuration;
            in.bleedMagnitudeMult = p.bleedMagnitudeMult * SwordSkillRuntime::BleedMultiplier(*snap);
            if (snap->poe2Passives && !skillAilments.skipHeavyStun && poeDamage.TotalAverage() > 0) {
                in.attackHit = isAttack;
                in.otherHit = hitKind == HitKind::Other;
                in.debuffPassives = &p;
                const double weaponStun = isAttack && !skillAilments.nonWeaponNonMelee
                    ? snap->weaponLocal[static_cast<std::size_t>(skillAilments.hand)].stunBuildupIncPct : 0.0;
                in.stunBuildupIncPct = skillAilments.StunBuildupIncrease(p, isAttack, weaponStun, snap->mainHandMace);
                if (isCrit) in.heavyStunHitPoe *= p.critStunBuildupMore;
                // PoB Data/StatDescriptions/stat_descriptions.lua: all_projectile_damage_can_pin.
                const double pinBase = skillAilments.projectile && p.projectilePin ? poeDamage.TotalAverage() :
                    isCrit && isSpell && p.pinPhysicalSpellCrit ? in.physHitPoe : 0.0;
                in.pinHitPoe = pinBase * std::max(0.0, 1.0 + p.pinBuildupIncPct / 100.0);
                in.pinDurationIncPct = p.pinDurationIncPct;
                in.maimChancePct = isAttack ? p.attackMaimChancePct : 0;
                if (p.blindChancePct || (isAttack && p.attackBlindChancePct)) in.blindRoll = u01(AilmentRng());
                in.dazeChancePct = p.dazeChancePct;
                if (isSpell && p.spellHinderChancePct) in.hinderRoll = u01(AilmentRng());
                if (isAttack && p.incisionChancePct) in.incisionRoll = u01(AilmentRng());
                if (isAttack && p.tenIncisionChancePct) in.tenIncisionRoll = u01(AilmentRng());
            }
            const double immobilisation = p.immobilisationBuildupIncPct;
            in.freezeBuildupIncPct = p.incFreezeBuildupPct + immobilisation;
            in.stunBuildupIncPct += immobilisation;
            in.pinHitPoe *= std::max(0.0, 1.0 + immobilisation / 100.0);
            in.electrocuteHitPoe *= std::max(0.0, 1.0 + immobilisation / 100.0);
            in.flammabilityIncPct = p.flammabilityIncPct;
            in.ailmentChanceIncPct += p.incAilmentChancePct;
            in.ailmentMagnitudeIncPct = p.incAilmentMagnitudePct;
            in.modifiers = p.ailments;
            if (snap->poe2Passives && p.choiceRules) {
                in.storm = &p.storm;
                if (snap != liveStats) {
                    // A projectile may outlive a refund. Keep its source stats, but
                    // never restore the owner's old layer limit when it lands.
                    launchStorm = p.storm;
                    const auto* active = liveStats && liveStats->passiveAilments.choiceRules ?
                        &liveStats->passiveAilments.storm : nullptr;
                    launchStorm.chill = active ? active->chill : 0;
                    launchStorm.shock = active ? active->shock : 0;
                    in.storm = &launchStorm;
                }
                const auto& s = p.storm;
                if (isAttack && !skillAilments.nonWeaponNonMelee) {
                    const bool oneHand = skillAilments.hand == Core::AttackHand::Off ? s.offOneHanded :
                        skillAilments.hand == Core::AttackHand::Both ? s.mainOneHanded && s.offOneHanded : s.mainOneHanded;
                    if (oneHand) in.ailmentChanceIncPct += s.oneHandChance;
                }
                if (s.beastDuration && target->HasKeywordString("ActorTypeAnimal"))
                    for (auto& mod : in.modifiers) mod.durationIncPct += s.beastDuration;
            }
            if (isCrit) {
                using enum Core::AilmentKind;
                for (const auto kind : { Ignite, Bleed, Poison })
                    in.modifiers[static_cast<std::size_t>(kind)].magnitudeIncPct += p.critDamagingAilmentMagnitudeIncPct;
                for (const auto kind : { Chill, Shock })
                    in.modifiers[static_cast<std::size_t>(kind)].magnitudeIncPct += p.critNonDamagingAilmentMagnitudeIncPct;
                in.modifiers[static_cast<std::size_t>(Bleed)].magnitudeIncPct += p.critBleedMagnitudeIncPct;
                in.modifiers[static_cast<std::size_t>(Shock)].magnitudeIncPct += p.critShockMagnitudeIncPct;
            }
        }
        in.igniteChancePct = igniteChancePct +
            (snap ? snap->igniteChancePct + (isAttack ? snap->attackIgniteChancePct : 0.0) : 0.0);
        in.shockChancePct = shockChancePct + (snap ? snap->shockChancePct : 0.0);
        in.bleedChancePct = bleedChancePct + (snap ? snap->BleedChanceForHitPct(isAttack) +
            (isCrit && isAttack ? snap->passiveAilments.critAttackBleedChancePct : 0.0) : 0.0);
        in.poisonChancePct = poisonChancePct +
            (snap ? snap->poisonChancePct + (isAttack ? snap->attackPoisonChancePct : isSpell ? snap->spellPoisonChancePct : 0.0) : 0.0);
        in.igniteRoll01 = u01(AilmentRng());
        in.shockRoll01 = u01(AilmentRng());
        in.bleedRoll01 = u01(AilmentRng());
        in.poisonRoll01 = u01(AilmentRng());
        if (const auto test = g_ailmentRollForTest.load(std::memory_order_relaxed);
            test.targetId != 0 && test.targetId == targetId && generatesMetaEnergy && SaveLoad::IsTestSessionOpen()) {
            if (test.kind == Core::AilmentKind::Ignite) {
                in.igniteRoll01 = 0.0;
            } else if (test.kind == Core::AilmentKind::Shock) {
                in.shockRoll01 = 0.0;
            } else if (test.kind == Core::AilmentKind::Poison) {
                in.poisonRoll01 = 0.0;
            }
        }

        const auto groups = snap ? snap->passiveAilments.conditional : nullptr;
        auto observations = groups && groups->hasTargetAilments ? PassiveRuntime::Target(target, preHitLife, groups->needsTargetTraits) : Core::PassiveObservations{};
        const bool enemy = snap && (snap->poe2Passives || snap->gemGeneration == 1) &&
            !SkillExecution::IsAllyOfPlayer(RE::PlayerCharacter::GetSingleton(), target);
        if (snap && snap->passiveAilments.blindImmuneAtFullLife && snap->passiveAilments.shareBlindOnHit) {
            if (auto* owner = RE::PlayerCharacter::GetSingleton()) {
                const double maximum = owner->GetActorValueMax(RE::ActorValue::kHealth);
                const double current = owner->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
                in.playerOnFullLife = maximum > 0.0 && Core::GetPlayerLifeConditions(current, maximum, maximum, *snap).fullLife;
            }
        }
        const bool canBreakArmour = snap && snap->poe2Passives && !skillAilments.skipHeavyStun &&
            !skillAilments.cannotBreakArmour && enemy && !target->IsDead();
        const auto breakLevel = canBreakArmour && mapActor.rewardMonsterLevel == 0 ? target->GetLevel() : mapActor.rewardMonsterLevel;
        const auto mark = enemy && snap->gemGeneration == 1 && !in.skill.neverFreeze &&
            (in.coldHitPoe > 0 || (in.chaosContributesToFreeze && in.chaosHitPoe > 0)) ?
            SkillBuffRuntime::BeforeFreeze(targetId) : Core::FreezeMarkHit{};
        in.skill.freezeBuildupMorePct = mark.CombinedMore(in.skill.freezeBuildupMorePct);
        if (enemy && snap->gemGeneration == 1)
            FieldSpellRuntime::Drench(target, in.skill.freezeBuildupMorePct, in.skill.shockChanceMorePct);
        bool wasFrozenBefore = false;
        bool maimedByArmourBreak = false;
        bool fullBreak = false;
        {
            std::scoped_lock lk(g_mutex);
            if (MapDeviceRuntime::IsUninstallCleanupActive() || generation != CombatHooks::CombatGeneration()) {
                return res;
            }
            g_ailments.AdvanceActorTo(targetId, g_ailmentTimeSec, moving);
            if (groups && groups->hasTargetAilments) {
                Core::ApplyTargetAilmentChance(in, *groups, observations, g_ailments.GetState(targetId));
            }
            if (in.dazeChancePct > 0) in.dazeRoll = u01(AilmentRng());
            if (in.maimChancePct > 0) in.maimRoll = u01(AilmentRng());
            if (g_passiveRollTargetForTest.load(std::memory_order_relaxed) == targetId && SaveLoad::IsTestSessionOpen()) {
                in.dazeRoll = in.blindRoll = in.hinderRoll = in.maimRoll = in.incisionRoll = in.tenIncisionRoll = 0.0;
            }
            wasFrozenBefore = g_ailments.IsFrozen(targetId);
            bool hadAilment = false;
            if (snap && snap->poe2Passives && snap->passiveAilments.armourBreakAgainstAilmentsIncPct != 0) {
                if (const auto* previous = g_ailments.GetState(targetId)) {
                    hadAilment = previous->chillRemaining > 0 || previous->shockRemaining > 0 ||
                        previous->igniteRemaining > 0 || previous->bleedRemaining > 0 || previous->activePoisonCount > 0 ||
                        wasFrozenBefore || previous->poise[static_cast<std::size_t>(Core::PoiseKind::Electrocute)].activeRemaining > 0;
                }
            }
            in.targetIsEnemy = enemy;
            in.jaggedGround = g_slowed.contains(targetId);
            if (in.jaggedGround && in.storm && in.storm->jaggedBleedChance > 0)
                in.jaggedBleedRoll = u01(AilmentRng());
            res = g_ailments.ApplyHitAilmentsAt(targetId, in, g_ailmentTimeSec, moving);
            if (res.sharedBlind.seconds > 0.0) g_playerAilments.sharedBlind = res.sharedBlind;
            if (canBreakArmour) {
                const auto& p = snap->passiveAilments;
                // Only a break already present before this hit can be sundered.
                if (p.choiceRules && isAttack && !skillAilments.nonWeaponNonMelee && !skillAilments.projectile &&
                    skillAilments.weaponSunderChancePct > 0.0) {
                    Core::ActiveEnemyArmourBreaks().TrySunder(targetId, generation,
                        skillAilments.weaponSunderChancePct, std::uniform_real_distribution<double>(0, 100)(AilmentRng()));
                }
                const double hitBreak = skillAilments.HitArmourBreak(p, isAttack, poeDamage.TotalAverage());
                const double eventBreakPct = (res.appliedHeavyStun ? p.armourBreakOnStunPct : 0.0) +
                    (res.appliedPin ? p.armourBreakOnPinPct : 0.0);
                if (hitBreak > 0 || eventBreakPct > 0) {
                    const double threshold = Core::EnemyArmourBreakThreshold(breakLevel);
                    const double increase = p.ArmourBreakIncrease(hadAilment, in.isCrit) + skillAilments.skillArmourBreakIncPct;
                    // Game KeywordPopups: ArmourBreak gives triple break against normal and double against magic targets.
                    const double rarityFactor = in.isMapBoss || in.isBossOrDragon ? 1.0 :
                        in.targetRarity == Core::MonsterRarity::Normal ? 3.0 : in.targetRarity == Core::MonsterRarity::Magic ? 2.0 : 1.0;
                    const double amount = (hitBreak + threshold * eventBreakPct / 100.0) *
                        std::max(0.0, 1.0 + increase / 100.0) * rarityFactor;
                    fullBreak = Core::ActiveEnemyArmourBreaks().Accumulate(targetId, generation, threshold, amount, p);
                    if (fullBreak) SkillCues::Shatter(*target);
                    if (fullBreak && p.maimOnFullyBreakingArmour) {
                        g_ailments.ApplyMaim(targetId, g_ailmentTimeSec, moving);
                        maimedByArmourBreak = true;
                    }
                }
            }
        }
        if (snap && snap->gemGeneration == 1 && enemy &&
            poeDamage.TotalAverage() > 0) {
            if (res.appliedFreeze && !wasFrozenBefore && mark.serial)
                SkillBuffRuntime::OnFreeze(target, mark, generation);
            using enum Core::PassiveCondition;
            if (in.storm && !skillAilments.IsGround() && isAttack && skillAilments.projectile)
                PassiveRuntime::Record(ProjectileAttackHit, generation);
            if (in.storm && (res.appliedIgnite || res.appliedFreeze))
                PassiveRuntime::RecordStormAilments(targetId, res.appliedIgnite, res.appliedFreeze, generation);
            if (res.appliedChill) PassiveRuntime::Record(ChillEnemy, generation);
            if (fullBreak) SpiritRuntime::OnFullBreak(*snap, in.targetRarity, in.isMapBoss || in.isBossOrDragon, generation);
            if (res.appliedShock) {
                PassiveRuntime::Record(ShockEnemy, generation);
                SwordSkillRuntime::OnShock(target, *snap, generation);
            }
            if (res.appliedIgnite) {
                PassiveRuntime::Record(IgniteEnemy, generation);
                BowExpansionRuntime::OnIgnite(target, generation);
                RallyRuntime::OnIgnite(target, *snap, generation);
            }
            if (res.appliedHeavyStun) PassiveRuntime::Record(StunEnemy, generation);
            if (res.appliedPin) PassiveRuntime::RecordPin(targetId, generation);
            if (res.appliedHeavyStun && skillAilments.twoHandMelee) PassiveRuntime::Record(TwoHandStun, generation);
            if (res.appliedBleed || res.appliedPoison || res.appliedIgnite) PassiveRuntime::Record(InflictedDamaging, generation);
            const bool unique = in.isMapBoss || in.isBossOrDragon;
            if (res.appliedHeavyStun) {
                PassiveRuntime::RecordHeavyStun(*snap, skillAilments.heavyStunCharges,
                    in.targetRarity >= Core::MonsterRarity::Rare, unique, generation);
                SandDiskRuntime::OnHeavyStun(target, *snap, generation);
            }
            if ((res.appliedFreeze && !wasFrozenBefore) || res.appliedPin) PassiveRuntime::RecordImmobilise(*snap, generation);
            if (snap->passiveAilments.choiceRules && ((res.appliedFreeze && !wasFrozenBefore) ||
                res.appliedPin || res.appliedHeavyStun || res.appliedElectrocute))
                RunicWardRuntime::OnEnemy(target, false, generation);
            InfusionRuntime::OnAilments(target, *snap, res.appliedIgnite, res.appliedFreeze && !wasFrozenBefore,
                res.appliedShock, generation);
            if (snap->rageParameters.maximum > 0) {
                const auto& p = snap->passiveAilments;
                const double gain = (skillAilments.rageMeleeHit ? p.ragePerMeleeHit + skillAilments.rageSupport : 0.0) +
                    (skillAilments.rageAxeHit ? p.ragePerMeleeAxeHit : 0.0) +
                    (res.appliedIgnite ? p.rageOnIgnite : 0.0);
                PassiveRuntime::RecordRageHit(*snap, gain, false, generation);
            }
        }
        if (enemy && res.appliedShock && in.storm && in.storm->spreadShock > 0 &&
            u01(AilmentRng()) * 100.0 < in.storm->spreadShock) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            constexpr float radius = static_cast<float>(15.0 * Core::kPoe2ToSkyrimDistanceScale);
            if (player) {
                const auto place = GroundPlace(target);
                for (const auto& other : SkillExecution::CollectHostileTargets(player, target->GetPosition(), radius)) {
                    if (!other || !place || other->GetFormID() == targetId || GroundPlace(other.get()) != place ||
                        other->IsDead() || !other->Is3DLoaded() || TotemRuntime::IsTotem(other.get())) continue;
                    const bool otherMoving = IsMoving(other.get());
                    std::scoped_lock lock(g_mutex);
                    if (generation != CombatHooks::CombatGeneration()) break;
                    g_ailments.ApplySpreadShockAt(other->GetFormID(), res.shock, g_ailmentTimeSec, otherMoving);
                }
            }
        }
        if (!target->IsDead() && (res.appliedChill || res.appliedFreeze || res.appliedPin || res.appliedMovementSlow || maimedByArmourBreak)) {
            SyncActorSpeedFromAilment(target);
        }
        // 결정 237: 강한 기절이 찬 순간에만 참이므로(AddPoiseBuildup) 걸려 있는 동안 반복되지 않는다.
        if (res.appliedHeavyStun) {
            if (snap && snap->poe2Passives && snap->passiveAilments.heavyStunRareRecoveryPct > 0 &&
                (in.targetRarity >= Core::MonsterRarity::Rare || in.isMapBoss || in.isBossOrDragon)) {
                if (auto* player = RE::PlayerCharacter::GetSingleton(); player && !player->IsDead()) {
                    player->AsActorValueOwner()->RestoreActorValue(RE::ActorValue::kHealth, static_cast<float>(
                        player->GetActorValueMax(RE::ActorValue::kHealth) * snap->passiveAilments.heavyStunRareRecoveryPct / 100.0));
                }
            }
            HitReaction::OnHeavyStun(target);
        }
        // 빙결이 시작될 때 경직 1회 유발(SpeedMult -95와 함께 적용).
        if (((res.appliedFreeze && !wasFrozenBefore) || res.appliedPin) && target->Is3DLoaded() && !target->IsDead()) {
            target->SetGraphVariableFloat("staggerMagnitude", 0.5f);
            (void)target->NotifyAnimationGraph("staggerStart");
        }
        if (generatesMetaEnergy) {
            // P4b-3 원소 상태 이상 시 시전: 점화·감전과 새로 시작한 동결만 에너지 사건으로 넘긴다.
            MetaRuntime::ReportAilments(target, res.appliedIgnite, res.igniteTotalPoe, res.appliedShock,
                res.appliedFreeze && !wasFrozenBefore);
        }
        return res;
    }

    AilmentRuntime::PlayerAilmentOutcome AilmentRuntime::TryApplyEnemyAilmentToPlayer(
        Core::AilmentKind kind,
        double skyrimHitDamage,
        std::optional<std::uint64_t> combatGeneration)
    {
        PlayerAilmentOutcome out{};
        if (MapDeviceRuntime::IsUninstallCleanupActive()) {
            return out;
        }
        const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const bool gen1 = Gen1CharmRuntime::System() != nullptr;
        // 검수 Major 3: 같은 프레임 직전 타격에서 이미 켜진 정화의 참 면역도 실시간 반영
        // 결정 362: 참이 꺼진 패키지에서는 참 면역·발동을 보지 않는다(core 게이트와 이중 방어).
        const bool charmsEnabled = Core::ActiveContentFeatures().charms;
        const auto liveCharm = (charmsEnabled && g_charmSystem && g_config && g_config->enableCharms)
            ? g_charmSystem->ComputeActiveBonuses()
            : Core::CharmActiveBonuses{};
        const bool freezeImmune = (snap && (gen1 ? snap->gen1CannotBeFrozenBeforeCharms : snap->cannotBeFrozen)) ||
            liveCharm.freezeImmune;
        const bool bleedImmune = (snap && (gen1 ? snap->gen1BleedImmuneBeforeCharms : snap->bleedImmune)) ||
            liveCharm.bleedImmune;
        if (snap && snap->elementalAilmentImmune &&
            (kind == Core::AilmentKind::Ignite || kind == Core::AilmentKind::Chill ||
             kind == Core::AilmentKind::Freeze || kind == Core::AilmentKind::Shock)) {
            return out;
        }
        if ((kind == Core::AilmentKind::Freeze || (!gen1 && kind == Core::AilmentKind::Chill)) && freezeImmune) {
            return out;
        }
        if (kind == Core::AilmentKind::Bleed && bleedImmune) {
            return out;
        }
        // C-22, N-3: 면역/참에 막히지 않았으면 실제 플레이어 측 상태이상 부여
        const double safeHit = (std::isfinite(skyrimHitDamage) && skyrimHitDamage > 0.0) ? skyrimHitDamage : 10.0;
        const auto& rules = Core::ActiveRuleValues();
        static const Core::PassiveStatTotals noPassives;
        const auto& passives = snap ? snap->passiveAilments : noPassives;
        if (passives.choiceRules && passives.storm.Immune(kind)) return out;
        double specificDurationReduction = 0.0;
        switch (kind) {
        case Core::AilmentKind::Chill: specificDurationReduction = passives.storm.incomingChillDurationRedPct; break;
        case Core::AilmentKind::Ignite: specificDurationReduction = passives.incomingIgniteDurationRedPct; break;
        case Core::AilmentKind::Bleed: specificDurationReduction = passives.incomingBleedDurationRedPct; break;
        case Core::AilmentKind::Freeze: specificDurationReduction = passives.incomingFreezeDurationRedPct; break;
        case Core::AilmentKind::Shock: specificDurationReduction = passives.incomingShockDurationRedPct; break;
        default: break;
        }
        const double durationMultiplier = std::max(0.0, 1.0 -
            (passives.reducedIncomingAilmentDurationPct + specificDurationReduction) / 100.0) /
            std::max(1.0, 1.0 + passives.debuffExpiryFasterPct / 100.0);
        const double chillEffect = std::max(0.0, 1.0 - (passives.incomingChillEffectRedPct +
            passives.incomingNonDamagingAilmentEffectRedPct + passives.incomingSlowPotencyRedPct) / 100.0);
        bool gen1CharmTriggered = false;
        bool gen1SlowTriggered = false;
        // 여러 피격 스레드가 같은 면역을 동시에 비활성으로 읽고 각자 발동하지 않게, 면역 읽기와 발동을 한 잠금으로 묶는다.
        // 잠금 순서: 이 잠금 → 호신부 게시·호신부·상태·스탯 엔진. g_mutex는 이 블록 밖에서 잡는다.
        static std::mutex s_gen1CharmAilmentMutex;
        std::unique_lock gen1CharmLock(s_gen1CharmAilmentMutex, std::defer_lock);
        if (gen1) {
            gen1CharmLock.lock();
            // 현재 플레이어에게 적용하는 중독 경로는 없다.
            if (kind == Core::AilmentKind::Poison || kind == Core::AilmentKind::Count || durationMultiplier <= 0.0) {
                return out;
            }
            const auto bonuses = Gen1CharmRuntime::ActiveBonuses();
            const bool slow = kind == Core::AilmentKind::Chill || kind == Core::AilmentKind::Freeze;
            if ((slow && bonuses.ignoreSlows) ||
                (kind == Core::AilmentKind::Freeze && bonuses.freezeImmune) ||
                (kind == Core::AilmentKind::Bleed && bonuses.bleedImmune) ||
                (kind == Core::AilmentKind::Ignite && bonuses.igniteImmune) ||
                (kind == Core::AilmentKind::Shock && bonuses.shockImmune)) {
                return out;
            }
            using Trigger = Core::Gen1CharmTrigger;
            switch (kind) {
                case Core::AilmentKind::Freeze: gen1CharmTriggered = Gen1CharmRuntime::TryTrigger(Trigger::Freeze, combatGeneration); break;
                case Core::AilmentKind::Bleed: gen1CharmTriggered = Gen1CharmRuntime::TryTrigger(Trigger::Bleed, combatGeneration); break;
                case Core::AilmentKind::Ignite: gen1CharmTriggered = Gen1CharmRuntime::TryTrigger(Trigger::Ignite, combatGeneration); break;
                case Core::AilmentKind::Shock: gen1CharmTriggered = Gen1CharmRuntime::TryTrigger(Trigger::Shock, combatGeneration); break;
                default: break;
            }
            // 결정 390: 우리 냉각·빙결도 감속 발동 신호다. 은은 새 적용만 차단한다.
            // 해동이 이미 빙결을 막았으면 은의 충전은 쓰지 않는다.
            gen1SlowTriggered = slow && !gen1CharmTriggered && Gen1CharmRuntime::TryTrigger(Trigger::Slow, combatGeneration);
            gen1CharmLock.unlock();
        }
        const bool moving = IsMoving(RE::PlayerCharacter::GetSingleton());
        {
            std::scoped_lock lk(g_mutex);
            if (MapDeviceRuntime::IsUninstallCleanupActive()) {
                return out;
            }
            AdvancePlayerAilments(moving);
            if (gen1CharmTriggered || gen1SlowTriggered) {
                if (gen1CharmTriggered) {
                    switch (kind) {
                        case Core::AilmentKind::Freeze: g_playerAilments.freezeRemainingSec = g_playerAilments.chillRemainingSec = 0.0; break;
                        case Core::AilmentKind::Bleed:
                            g_playerAilments.bleedRemainingSec = 0.0;
                            g_playerAilments.bleedDpsSkyrim = 0.0;
                            break;
                        case Core::AilmentKind::Ignite:
                            g_playerAilments.igniteRemainingSec = 0.0;
                            g_playerAilments.igniteDpsSkyrim = 0.0;
                            break;
                        case Core::AilmentKind::Shock:
                            g_playerAilments.shockRemainingSec = 0.0;
                            g_playerAilments.shockMult = 1.0;
                            break;
                        default: break;
                    }
                }
                return out;
            }
            if (charmsEnabled && g_charmSystem && g_config && g_charmSystem->TryTriggerOnAilment(kind, g_config->enableCharms)) {
                out.purifyingCharmTriggered = true;
                // 정화의 참 발동 시 남아 있던 동결과 출혈도 즉시 정화한다(C-22).
                g_playerAilments.bleedRemainingSec = 0.0;
                g_playerAilments.bleedDpsSkyrim = 0.0;
                g_playerAilments.freezeRemainingSec = g_playerAilments.chillRemainingSec = 0.0;
                return out;
            }
            switch (kind) {
                case Core::AilmentKind::Ignite: {
                    const double reduction = snap ? snap->passiveAilments.reducedIncomingIgniteMagnitudePct : 0.0;
                    const double dps = std::clamp(safeHit * 0.25, 1.0, 25.0) * std::max(0.0, 1.0 - reduction / 100.0);
                    if (dps >= g_playerAilments.igniteDpsSkyrim || g_playerAilments.igniteRemainingSec <= 0.0) {
                        g_playerAilments.igniteDpsSkyrim = dps;
                        g_playerAilments.igniteRemainingSec = rules.ignite.durationSeconds * durationMultiplier;
                    }
                    break;
                }
                case Core::AilmentKind::Bleed: {
                    const double dps = std::clamp(safeHit * 0.20, 1.0, 20.0) *
                        std::max(0.0, 1.0 - passives.incomingBleedMagnitudeRedPct / 100.0);
                    if (dps >= g_playerAilments.bleedDpsSkyrim || g_playerAilments.bleedRemainingSec <= 0.0) {
                        g_playerAilments.bleedDpsSkyrim = dps;
                        g_playerAilments.bleedRemainingSec = rules.bleed.playerDurationSeconds * durationMultiplier;
                    }
                    break;
                }
                case Core::AilmentKind::Shock: {
                    const double reduction = passives.reducedIncomingShockMagnitudePct + passives.incomingNonDamagingAilmentEffectRedPct;
                    g_playerAilments.shockMult = 1.0 +
                        rules.shock.effectPercent / 100.0 * std::max(0.0, 1.0 - reduction / 100.0);
                    g_playerAilments.shockRemainingSec = rules.shock.playerDurationSeconds * durationMultiplier;
                    break;
                }
                case Core::AilmentKind::Chill:
                case Core::AilmentKind::Freeze: {
                    const double seconds = kind == Core::AilmentKind::Freeze ?
                        rules.freeze.playerDurationSeconds : rules.chill.playerDurationSeconds;
                    g_playerAilments.ApplyCold(kind, seconds * durationMultiplier, chillEffect,
                        passives.choiceRules && passives.storm.Immune(Core::AilmentKind::Chill));
                    break;
                }
                default:
                    break;
            }
        }
        out.ailmentApplied = true;
        return out;
    }

    double AilmentRuntime::PlayerShockDamageMultiplier() noexcept
    {
        std::scoped_lock lk(g_mutex);
        return (g_playerAilments.shockRemainingSec > g_ailmentTimeSec - g_playerAdvancedThroughSec) ? g_playerAilments.shockMult : 1.0;
    }

    AilmentRuntime::PlayerAilmentTimers AilmentRuntime::GetPlayerAilmentTimers() noexcept
    {
        std::scoped_lock lk(g_mutex);
        const double elapsed = g_ailmentTimeSec - g_playerAdvancedThroughSec;
        return {
            std::max(0.0, g_playerAilments.igniteRemainingSec - elapsed),
            std::max(0.0, g_playerAilments.bleedRemainingSec - elapsed),
            std::max(0.0, g_playerAilments.shockRemainingSec - elapsed),
            std::max(0.0, g_playerAilments.chillRemainingSec - elapsed),
            std::max(0.0, g_playerAilments.freezeRemainingSec - elapsed),
            g_playerAilments.chillEffectMultiplier
        };
    }

    double AilmentRuntime::ShockDamageMultiplier(RE::FormID actorId) noexcept
    {
        std::scoped_lock lk(g_mutex);
        return g_ailments.ShockDamageMultiplier(actorId);
    }

    void AilmentRuntime::IntimidateWhenHit(RE::Actor* enemy, const Core::PassiveStatTotals& passives, std::uint64_t generation)
    {
        // Caller has resolved avoidance and filtered allies, self and damage over time.
        if (!passives.choiceRules || passives.intimidateWhenHitSeconds <= 0.0 || !enemy || enemy->IsDead()) return;
        const auto id = enemy->GetFormID();
        const bool moving = IsMoving(enemy);
        std::scoped_lock lock(g_mutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        g_ailments.IntimidateWhenHit(id, g_ailmentTimeSec, passives, moving);
    }

    void AilmentRuntime::DazeOnBlock(RE::Actor* attacker, const Core::PassiveStatTotals& passives, std::uint64_t generation)
    {
        if (!attacker || attacker->IsDead() || attacker->IsPlayerRef() ||
            SkillExecution::IsAllyOfPlayer(RE::PlayerCharacter::GetSingleton(), attacker)) return;
        if (std::uniform_real_distribution<double>(0, 100)(AilmentRng()) >= passives.shieldBlockDazeChancePct) return;
        const bool moving = IsMoving(attacker);
        const auto attackerId = attacker->GetFormID();
        std::scoped_lock lock(g_mutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        g_ailments.DazeOnBlock(attackerId, g_ailmentTimeSec, passives, moving);
    }

    void AilmentRuntime::WitherOnEntry(RE::Actor* actor, const Core::PassiveStatTotals& passives)
    {
        const bool moving = IsMoving(actor);
        std::scoped_lock lock(g_mutex);
        g_ailments.WitherOnEntry(actor->GetFormID(), g_ailmentTimeSec, passives, moving);
    }

    Core::EnemyDebuffs AilmentRuntime::Debuffs(RE::FormID actorId)
    {
        Core::EnemyDebuffs result;
        {
            std::scoped_lock lock(g_mutex);
            if (const auto* state = g_ailments.GetState(actorId)) result = state->debuffs;
        }
        DaggerSkillRuntime::ApplyBlind(actorId, result);
        return result;
    }

    double AilmentRuntime::EnemyAccuracyFactor(RE::FormID actorId) noexcept
    {
        return Debuffs(actorId).AccuracyFactor();
    }

    double AilmentRuntime::PlayerEvasion(const Core::StatSnapshot& stats) noexcept
    {
        if (!stats.poe2Passives || !stats.passiveAilments.choiceRules || !stats.passiveAilments.shareBlindOnHit)
            return stats.evasion;
        std::scoped_lock lock(g_mutex);
        return stats.evasion * g_playerAilments.sharedBlind.Factor();
    }

    bool AilmentRuntime::IsFrozen(RE::FormID actorId) noexcept
    {
        std::scoped_lock lk(g_mutex);
        return g_ailments.IsFrozen(actorId);
    }

    bool AilmentRuntime::IsIgnited(RE::FormID actorId) noexcept
    {
        std::scoped_lock lk(g_mutex);
        const auto* state = g_ailments.GetState(actorId);
        return state && state->igniteRemaining > 0.0;
    }

    bool AilmentRuntime::IsChilledOrFrozen(RE::FormID actorId) noexcept
    {
        std::scoped_lock lk(g_mutex);
        return g_ailments.IsChilledOrFrozen(actorId);
    }

    double AilmentRuntime::ChillSlowRatio(RE::FormID actorId) noexcept
    {
        std::scoped_lock lk(g_mutex);
        return g_ailments.ChillSlowRatio(actorId);
    }

    bool AilmentRuntime::IsApplyingBleed(RE::FormID actor) noexcept
    {
        return actor && t_bleedingActor == actor;
    }

    std::optional<Core::ActorAilmentState> AilmentRuntime::GetStateCopy(RE::FormID actorId)
    {
        std::scoped_lock lk(g_mutex);
        if (const auto* st = g_ailments.GetState(actorId)) {
            return *st;
        }
        return std::nullopt;
    }

    void AilmentRuntime::OnActorKilled(RE::FormID actorId, RE::Actor* victim, bool playerHasBerekProlif)
    {
        BloodLossRuntime::Forget(actorId);
        const RE::FormID fid = (actorId != 0) ? actorId : (victim ? victim->GetFormID() : 0);
        if (fid == 0) return;
        Core::ActiveEnemyArmourBreaks().Remove(fid);
        Core::ActiveEnemyImpales().Remove(fid);

        // Codex 지적 12: 시체 핸들이 만료돼 victim이 없어도 FormID로 원복을 시도한다.
        // 찾지 못하면 RevertTrackedSpeedByFormId가 맡겨서(SaveLoad::DeferSpeedRevert) 다시 시도한다.
        RevertTrackedSpeedByFormId(fid);

        std::optional<Core::ActorAilmentState> prevState;
        {
            std::scoped_lock lk(g_mutex);
            if (const auto* st = g_ailments.GetState(fid)) {
                prevState = *st;
            }
            g_ailments.RemoveActor(fid);
            g_deadGraceElapsed.erase(fid);
        }

        // Berek's Respite: 점화·감전 적 처치 시 반경 450u 내 적대 대상에게 동일 점화·감전 전파
        if (victim && playerHasBerekProlif && prevState.has_value() &&
            (prevState->igniteRemaining > 0.0 || prevState->shockRemaining > 0.0)) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (player) {
                const auto generation = CombatHooks::CombatGeneration();
                const auto nearby = SkillExecution::CollectHostileTargets(player, victim->GetPosition(), kBerekProlifRadius);
                for (const auto& other : nearby) {
                    if (!other || other->GetFormID() == fid || TotemRuntime::IsTotem(other.get())) continue;
                    const bool moving = IsMoving(other.get());
                    const auto id = other->GetFormID();
                    {
                        std::scoped_lock lk(g_mutex);
                        g_ailments.ProliferateIgniteAndShock(id, prevState->igniteDps, prevState->igniteRemaining,
                            prevState->strongestShock, prevState->shockRemaining, false, g_ailmentTimeSec, moving,
                            prevState->igniteDealsChaos, prevState->layeredShock, prevState->shockEpoch);
                    }
                    if (prevState->igniteDps > 0 && prevState->igniteRemaining > 0)
                        PassiveRuntime::RecordStormAilments(id, true, false, generation);
                }
            }
        }
    }

    double AilmentRuntime::VanillaHitDamageScale(std::uint32_t exileLevel) noexcept
    {
        return g_dataPack && g_config ? Core::MapSystem::VanillaHitDamageScale(exileLevel, *g_dataPack, *g_config) : 1.0;
    }

    std::size_t AilmentRuntime::ApplyIgniteAround(const RE::NiPoint3& origin, float radius, double poeIgniteDps, double durationSec,
        RE::FormID excludeId)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !std::isfinite(poeIgniteDps) || poeIgniteDps <= 0.0 || durationSec <= 0.0 ||
            MapDeviceRuntime::IsUninstallCleanupActive()) {
            return 0;
        }
        std::size_t applied = 0;
        const auto generation = CombatHooks::CombatGeneration();
        for (const auto& other : SkillExecution::CollectHostileTargets(player, origin, radius)) {
            if (!other || other->GetFormID() == excludeId || other->IsDead() || TotemRuntime::IsTotem(other.get())) {
                continue;
            }
            const bool moving = IsMoving(other.get());
            {
                std::scoped_lock lk(g_mutex);
                g_ailments.ProliferateIgniteAndShock(other->GetFormID(), poeIgniteDps, durationSec, 0.0, 0.0, false,
                    g_ailmentTimeSec, moving, false);
            }
            PassiveRuntime::RecordStormAilments(other->GetFormID(), true, false, generation);
            MetaRuntime::ReportAilments(other.get(), true, poeIgniteDps * durationSec, false, false);  // 결정 397: 메타 에너지도 낸다
            ++applied;
        }
        return applied;
    }

    bool AilmentRuntime::ApplySwarmPoison(RE::Actor* target, double physicalPoe, std::uint64_t generation)
    {
        if (!target || target->IsDead() || TotemRuntime::IsTotem(target) || !std::isfinite(physicalPoe) ||
            physicalPoe <= 0 || MapDeviceRuntime::IsUninstallCleanupActive()) return false;
        const auto id = target->GetFormID();
        const auto moving = IsMoving(target);
        std::scoped_lock lock(g_mutex);
        if (generation != CombatHooks::CombatGeneration()) return false;
        // Minion base damage is already expressed in PoE units and gets no player ailment passives.
        return g_ailments.ApplyMinionPoisonAt(id, physicalPoe, 2.0, g_ailmentTimeSec, moving);
    }

    bool AilmentRuntime::ApplyBowPoison(RE::Actor* target, double physicalAndChaosPoe, double durationSec,
        const Core::StatSnapshot& snapshot, bool gasCloud)
    {
        if (!target || target->IsDead() || MapDeviceRuntime::IsUninstallCleanupActive()) return false;
        const bool moving = IsMoving(target);
        if (TotemRuntime::IsTotem(target)) return false;
        const auto& passive = snapshot.passiveAilments;
        const auto current = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        physicalAndChaosPoe *= VanillaHitDamageScale(snapshot.exileLevel);  // 화살 피해는 원본 적중의 단위로 온다.
        auto mods = passive.ailments[static_cast<std::size_t>(Core::AilmentKind::Poison)];
        if (passive.choiceRules && passive.storm.beastDuration && target->HasKeywordString("ActorTypeAnimal"))
            mods.durationIncPct += passive.storm.beastDuration;
        const auto id = target->GetFormID();
        std::scoped_lock lock(g_mutex);
        return g_ailments.ApplyPoisonWithoutHitAt(id, physicalAndChaosPoe, durationSec, mods, passive.incAilmentMagnitudePct,
            g_ailmentTimeSec, moving, AdditionalPoisonStacks(current.get()), passive.choiceRules ? &passive.storm : nullptr,
            g_slowed.contains(id), gasCloud);
    }

    bool AilmentRuntime::ApplySpreadShock(RE::Actor* target, const Core::AilmentInstance& shock)
    {
        if (!target || target->IsDead() || MapDeviceRuntime::IsUninstallCleanupActive() || TotemRuntime::IsTotem(target)) return false;
        const bool moving = IsMoving(target);
        std::scoped_lock lock(g_mutex);
        return g_ailments.ApplySpreadShockAt(target->GetFormID(), shock, g_ailmentTimeSec, moving);
    }

    std::vector<Core::AilmentInstance> AilmentRuntime::CapturePoisonsForSpread(RE::Actor* target)
    {
        if (!target || MapDeviceRuntime::IsUninstallCleanupActive()) return {};
        const bool moving = IsMoving(target);
        std::scoped_lock lock(g_mutex);
        return g_ailments.CapturePoisonsForSpread(target->GetFormID(), g_ailmentTimeSec, moving);
    }

    void AilmentRuntime::SpreadChaosIgnite(RE::Actor* target, double dps, double seconds, std::uint64_t generation)
    {
        if (!target || target->IsDead() || !(dps > 0 && seconds > 0) || !std::isfinite(dps + seconds) ||
            generation != CombatHooks::CombatGeneration() || MapDeviceRuntime::IsUninstallCleanupActive()) return;
        const auto id = target->GetFormID();
        const auto moving = IsMoving(target);
        {
            std::scoped_lock lock(g_mutex);
            g_ailments.ProliferateIgniteAndShock(id, dps, seconds, 0, 0, false, g_ailmentTimeSec, moving, true);
        }
        PassiveRuntime::RecordStormAilments(id, true, false, generation);
    }

    std::vector<RE::NiPointer<RE::Actor>> AilmentRuntime::SpreadPoisonsAround(const RE::NiPoint3& origin, float radius, RE::FormID victimId,
        std::span<const Core::AilmentInstance> poisons, unsigned enemiesPerPoison, double hinderChancePct,
        double hinderDurationIncPct, const FieldScene* scene)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || MapDeviceRuntime::IsUninstallCleanupActive()) return {};
        const auto current = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const auto additionalPoisonStacks = AdditionalPoisonStacks(current.get());
        if (scene && *scene != FieldScene::Current()) return {};
        auto nearby = scene ? scene->Collect(origin, radius) : SkillExecution::CollectHostileTargets(player, origin, radius);
        std::erase_if(nearby, [&](const auto& target) { return target->GetFormID() == victimId || TotemRuntime::IsTotem(target.get()); });
        std::ranges::sort(nearby, {}, [&](const auto& target) { return target->GetPosition().GetSquaredDistance(origin); });
        std::vector<Core::AilmentSystem::PoisonSpreadTarget> targets;
        targets.reserve(nearby.size());
        for (const auto& target : nearby) targets.push_back({ target->GetFormID(), IsMoving(target.get()) });
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        std::vector<std::uint32_t> poisoned;
        {
            std::scoped_lock lock(g_mutex);
            poisoned = g_ailments.SpreadPoisonsAt(poisons, targets, enemiesPerPoison, hinderChancePct,
                [&] { return unit(AilmentRng()); }, hinderDurationIncPct, g_ailmentTimeSec, additionalPoisonStacks);
        }
        std::erase_if(nearby, [&](const auto& target) { return !std::ranges::contains(poisoned, target->GetFormID()); });
        for (const auto& target : nearby) SyncActorSpeedFromAilment(target.get());
        return nearby;
    }

    void AilmentRuntime::OnActorReset(RE::FormID actorId)
    {
        BloodLossRuntime::Forget(actorId);
        Core::ActiveEnemyArmourBreaks().Remove(actorId);
        Core::ActiveEnemyImpales().Remove(actorId);
        RevertTrackedSpeedByFormId(actorId);
        std::scoped_lock lk(g_mutex);
        g_ailments.RemoveActor(actorId);
        g_slowed.erase(actorId);
        g_deadGraceElapsed.erase(actorId);
    }

    bool AilmentRuntime::HasElementalAilment(RE::FormID actorId, Core::AilmentKind kind) noexcept
    {
        std::scoped_lock lk(g_mutex);
        return g_ailments.HasElementalAilment(actorId, kind, g_ailmentTimeSec);
    }

    std::optional<Core::AilmentKind> AilmentRuntime::ConsumableAilment(RE::FormID actorId) noexcept
    {
        std::scoped_lock lk(g_mutex);
        return g_ailments.ConsumableAilment(actorId, g_ailmentTimeSec);
    }

    bool AilmentRuntime::ConsumeSnipeFreeze(RE::Actor* target, std::uint64_t generation)
    {
        if (!target || target->IsPlayerRef() || target->IsDead() || target->IsDeleted()) return false;
        const auto id = target->GetFormID();
        const auto profile = MonsterRuntime::GetProfileCopy(id);
        const bool keep = SkillExecution::IsBossOrDragon(target) || (profile && profile->rarity >= Core::MonsterRarity::Rare);
        const bool moving = IsMoving(target);
        std::scoped_lock lk(g_mutex);
        if (generation != CombatHooks::CombatGeneration() || MapDeviceRuntime::IsUninstallCleanupActive() ||
            !g_ailments.ConsumeAilment(id, Core::AilmentKind::Freeze, g_ailmentTimeSec, moving, keep)) return false;
        if (!keep) g_snipeThaws.push_back(id);
        return true;
    }

    bool AilmentRuntime::ConsumeAilment(RE::Actor* target, Core::AilmentKind kind)
    {
        if (!target || target->IsPlayerRef()) return false;
        const auto id = target->GetFormID();
        const auto profile = MonsterRuntime::GetProfileCopy(id);
        const bool keep = kind == Core::AilmentKind::Freeze && (SkillExecution::IsBossOrDragon(target) ||
            (profile && profile->rarity >= Core::MonsterRarity::Rare));
        const bool moving = IsMoving(target);
        const auto stats = kind == Core::AilmentKind::Shock && g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const double chance = stats && stats->passiveAilments.choiceRules ? stats->passiveAilments.storm.reapplyShock : 0.0;
        {
            std::scoped_lock lk(g_mutex);
            const bool repeat = chance > 0 && g_ailments.HasElementalAilment(id, kind, g_ailmentTimeSec) &&
                std::uniform_real_distribution<double>(0.0, 100.0)(AilmentRng()) < chance;
            if (!g_ailments.ConsumeAilment(id, kind, g_ailmentTimeSec, moving, keep, repeat)) return false;
        }
        SyncActorSpeedFromAilment(target);
        return true;
    }

    void AilmentRuntime::ForceFreezeForTest(RE::FormID targetId, double durationSec)
    {
        std::scoped_lock lk(g_mutex);
        g_ailments.ForceFreezeForTest(targetId, g_ailmentTimeSec, durationSec);
    }

    void AilmentRuntime::ForceShockForTest(RE::FormID targetId, double durationSec)
    {
        std::scoped_lock lk(g_mutex);
        g_ailments.ProliferateIgniteAndShock(targetId, 0.0, 0.0, 0.2, durationSec, false, g_ailmentTimeSec, false, false);
    }

    void AilmentRuntime::ForceIgniteForTest(RE::FormID targetId, double damagePerSecPoe, double durationSec)
    {
        std::scoped_lock lk(g_mutex);
        g_ailments.ProliferateIgniteAndShock(targetId, damagePerSecPoe, durationSec, 0.0, 0.0, false, g_ailmentTimeSec, false, false);
    }

    void AilmentRuntime::SetPassiveRollTargetForTest(RE::FormID targetId) noexcept
    {
        g_passiveRollTargetForTest.store(targetId, std::memory_order_relaxed);
    }

    void AilmentRuntime::SetAilmentRollTargetForTest(RE::FormID targetId, Core::AilmentKind kind) noexcept
    {
        g_ailmentRollForTest.store({ targetId, kind }, std::memory_order_relaxed);
    }

    bool AilmentRuntime::OnJaggedGround(RE::FormID actorId) noexcept
    {
        std::scoped_lock lock(g_mutex);
        return g_slowed.contains(actorId);
    }

    void AilmentRuntime::ClearPlayerDamagingAilments(bool igniteOnly) noexcept
    {
        std::scoped_lock lock(g_mutex);
        g_playerAilments.igniteRemainingSec = g_playerAilments.igniteDpsSkyrim = g_pendingPlayerIgnite = 0;
        if (!igniteOnly)
            g_playerAilments.bleedRemainingSec = g_playerAilments.bleedDpsSkyrim = g_pendingPlayerBleed = 0;
    }

    void AilmentRuntime::ClearPlayerAilments() noexcept
    {
        std::scoped_lock lk(g_mutex);
        g_playerAilments = PlayerActiveAilments{};
        g_playerAdvancedThroughSec = g_ailmentTimeSec;
        g_pendingPlayerIgnite = 0.0;
        g_pendingPlayerBleed = 0.0;
        g_playerAilments.pendingStaminaDrain = 0.0;
    }

    bool AilmentRuntime::ClearPlayerElementalAilments() noexcept
    {
        std::scoped_lock lk(g_mutex);
        const bool any = g_playerAilments.igniteRemainingSec > 0.0 || g_playerAilments.shockRemainingSec > 0.0 ||
                         g_playerAilments.freezeRemainingSec > 0.0 || g_playerAilments.chillRemainingSec > 0.0;
        g_playerAilments.igniteRemainingSec = 0.0;
        g_playerAilments.igniteDpsSkyrim = 0.0;
        g_playerAilments.shockRemainingSec = 0.0;
        g_playerAilments.shockMult = 1.0;
        g_playerAilments.freezeRemainingSec = g_playerAilments.chillRemainingSec = 0.0;
        g_pendingPlayerIgnite = 0.0;
        g_playerAilments.pendingStaminaDrain = 0.0;
        return any;
    }

    void AilmentRuntime::RevertAllTrackedSpeedsNow()
    {
        const auto generation = CombatHooks::CombatGeneration();
        Core::ActiveEnemyArmourBreaks().Clear(generation);
        Core::ActiveEnemyImpales().Clear(generation);
        PassiveRuntime::ClearCombatResources(g_statEngine);
        std::vector<RE::FormID> fids;
        {
            std::scoped_lock lk(g_mutex);
            ClearGroundLocked();
            fids.reserve(g_appliedSpeedDelta.size());
            for (const auto& [fid, _] : g_appliedSpeedDelta) {
                fids.push_back(fid);
            }
        }
        for (const auto fid : fids) {
            RevertTrackedSpeedByFormId(fid);
        }
        std::scoped_lock lk(g_mutex);
        g_ailments.ClearAll();
        g_snipeThaws.clear();
        g_deadGraceElapsed.clear();
    }

    std::vector<std::pair<RE::FormID, float>> AilmentRuntime::TakeActiveSpeedDeltasForSave()
    {
        std::scoped_lock lk(g_mutex);
        std::vector<std::pair<RE::FormID, float>> out;
        out.reserve(g_appliedSpeedDelta.size());
        for (const auto& [fid, delta] : g_appliedSpeedDelta) {
            if (fid != 0 && std::isfinite(delta) && std::abs(delta) >= 0.01f) {
                out.emplace_back(fid, delta);
            }
        }
        return out;
    }

    void AilmentRuntime::RefreshChoiceEffects(const Core::StatSnapshot* stats)
    {
        std::vector<RE::FormID> refresh;
        {
            std::scoped_lock lock(g_mutex);
            const auto* p = stats && stats->passiveAilments.choiceRules ? &stats->passiveAilments : nullptr;
            if (!p || !p->unravelling) g_unravelling = {};
            if (!p || !p->shareBlindOnHit) g_playerAilments.sharedBlind = {};
            if (p && p->storm.Immune(Core::AilmentKind::Chill)) g_playerAilments.ClearChill();
            if (g_ailments.RefreshStormLayers(p ? &p->storm : nullptr) && stats)
                refresh = g_ailments.ActiveActorIds();
        }
        // A refund can happen in a paused menu. Update the original speed delta
        // now, outside the ailment lock, preserving stronger freeze, pin or ground.
        for (const auto id : refresh) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            if (actor && !actor->IsDead() && actor->Is3DLoaded() && !actor->IsDisabled() && !actor->IsDeleted())
                SyncActorSpeedFromAilment(actor);
        }
    }

    void AilmentRuntime::ResetOnRevert()
    {
        const auto generation = CombatHooks::CombatGeneration();
        Core::ActiveEnemyArmourBreaks().Clear(generation);
        Core::ActiveEnemyImpales().Clear(generation);
        SetPassiveRollTargetForTest(0);
        g_ailmentRollForTest.store({}, std::memory_order_relaxed);
        // 검수 C1: SKSE OnRevert 콜백은 순수 메모리 정리만 수행(엔진 LookupByID/ModActorValue 절대 금지)
        std::scoped_lock lk(g_mutex);
        ClearGroundLocked();
        g_appliedSpeedDelta.clear();
        g_deadGraceElapsed.clear();
        g_playerAilments = PlayerActiveAilments{};
        g_playerAdvancedThroughSec = g_ailmentTimeSec;
        g_pendingPlayerIgnite = 0.0;
        g_pendingPlayerBleed = 0.0;
        g_playerAilments.pendingStaminaDrain = 0.0;
        g_ailments.ClearAll();
        g_snipeThaws.clear();
        g_tickAccumSec = 0.0;
        g_ailmentTimeSec = 0.0;
        g_unravelling = {};
        g_playerAdvancedThroughSec = 0.0;
    }
}
