#include "runtime/BuffRuntime.h"

#include "core/BuffShow.h"
#include "core/DamageConversion.h"
#include "core/GemForms.h"
#include "core/Gen1SpellDelivery.h"
#include "core/MetaBuffCore.h"
#include "core/RulesPack.h"
#include "core/SkillSystem.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/EvasiveBuffRuntime.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SoundEffects.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <random>
#include <variant>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        constexpr std::string_view kArcticArmourGemId = "gem.ArcticArmour";
        constexpr std::string_view kTimeOfNeedGemId = "gem.TimeOfNeed";

        struct IronWard
        {
            Core::IronWardValues values;
            Core::IronWardState state;
            double baseRadiusSkyrim = 0.0;
            std::uint64_t releases = 0;
        };

        struct ArcticArmour
        {
            Core::ArcticArmourValues values;
            Core::ArcticArmourState state;
            std::uint64_t bursts = 0;
        };

        struct TimeOfNeed
        {
            Core::TimeOfNeedValues values;
            Core::TimeOfNeedState state;
            double elapsedSec = 0.0;  // 회복 타이머 표시용. 발동 횟수는 순수 계산의 반환값을 쓴다.
            double intervalSec = 0.0;  // 마지막 갱신의 회복 주기(재사용 대기 회복 속도 반영, 표시용)
            std::uint64_t recoveries = 0;
        };

        struct SlotState
        {
            std::string_view gemId;
            std::string signature;
            std::uint64_t instanceId = 0;
            std::uint8_t level = 0;
            std::uint8_t quality = 0;
            bool active = false;
            unsigned maxStages{};
            std::variant<std::monostate, IronWard, ArcticArmour, TimeOfNeed> buff;
        };

        Core::StatEngine* g_statEngine = nullptr;
        const Core::DataPack* g_dataPack = nullptr;
        const Core::Config* g_config = nullptr;
        std::atomic_bool g_testAllowUnready{ false };

        std::mutex g_eventMutex;
        double g_pendingMitigatedPoe = 0.0;
        std::vector<RE::ActorHandle> g_pendingMelee;
        constexpr std::size_t kMaxPendingMelee = 512;

        // 칸과 상태 기계는 주 갱신 스레드 전용이다.
        std::array<SlotState, Core::kSkillSlotCount> g_slots{};
        std::optional<BuffRuntime::TickProbeForTest> g_tickProbeForTest;
        std::optional<std::uint64_t> g_syncedSnapshotVersion;
        Core::BuffSwitchWatch g_switched;
        bool g_syncedAllowUnready = false;
        std::mutex g_viewMutex;
        std::array<BuffRuntime::SlotView, Core::kSkillSlotCount> g_views{};
        std::uint16_t g_canReleaseMask = 0;

        std::string BuffSignature(const Core::GemInstance& gem, const Core::StatSnapshot& snap)
        {
            auto signature = Core::MakeMetaEnergySignature(gem);
            if (const auto* def = g_dataPack->FindGem(gem.gemId, snap.gemGeneration)) {
                signature += ':' + std::to_string(def->CalculationLevel(gem.level, snap.requiredAttributeSkillLevels));
            }
            return signature;
        }

        void SyncSlots(const Core::StatSnapshot& snap, const PersistentState& state, bool allowUnready,
            BuffRuntime::TickProbeForTest* probe)
        {
            for (std::size_t i = 0; i < g_slots.size(); ++i) {
                auto& s = g_slots[i];
                const auto& slot = state.slots[i];
                const auto& id = slot.gem.gemId;
                if (!slot.occupied || !BuffRuntime::IsBuffGemId(id)) {
                    s = {};
                    continue;
                }
                const auto bit = static_cast<std::uint16_t>(1u << i);
                const bool ready = Core::GemForms::AllowsExecution(snap.gemGeneration, id);
                const bool active = ready ? (snap.effectiveActiveAuraMask & bit) != 0
                                          : allowUnready && (state.activeAuraMask & bit) != 0;
                auto signature = BuffSignature(slot.gem, snap);
                const auto quality = snap.SkillQuality(slot.gem.quality);
                if (s.signature == signature && s.instanceId == slot.gem.instanceId &&
                    s.quality == quality && s.active == active) {
                    continue;
                }
                if (probe) {
                    ++probe->slots[i].recreations;
                    if (s.instanceId == slot.gem.instanceId && s.active != active) {
                        ++probe->slots[i].activeChanges;
                    }
                }
                s = {};
                s.signature = std::move(signature);
                s.instanceId = slot.gem.instanceId;
                s.quality = quality;
                s.active = active;
                const auto level = s.level = slot.gem.level;
                if (id == BuffRuntime::kIronWardGemId) {
                    s.gemId = BuffRuntime::kIronWardGemId;
                    if (const auto values = Core::ReadIronWardValues(*g_dataPack, level, snap.requiredAttributeSkillLevels, quality)) {
                        s.buff = IronWard{ *values, {}, values->novaBaseRadiusPoe * Core::kPoe2ToSkyrimDistanceScale };
                    }
                } else if (id == kArcticArmourGemId) {
                    s.gemId = kArcticArmourGemId;
                    if (const auto values = Core::ReadArcticArmourValues(*g_dataPack, level, snap.requiredAttributeSkillLevels, quality)) {
                        s.buff = ArcticArmour{ *values, {} };
                    }
                } else if (id == Core::kWindDancerId || id == Core::kGhostDanceId) {
                    s.gemId = id == Core::kWindDancerId ? Core::kWindDancerId : Core::kGhostDanceId;
                    const auto& config = id == Core::kWindDancerId ? snap.windDancer : snap.ghostDance;
                    s.active = active && config && config->key.slot == i && config->key.instance == s.instanceId;
                    if (s.active) s.maxStages = config->maxStages;
                } else {
                    s.gemId = kTimeOfNeedGemId;
                    if (const auto values = Core::ReadTimeOfNeedValues(*g_dataPack, level, snap.requiredAttributeSkillLevels, quality)) {
                        s.buff = TimeOfNeed{ *values, {} };
                    }
                }
            }
            g_syncedSnapshotVersion = snap.version;
            g_syncedAllowUnready = allowUnready;
        }

        bool CanRelease(const SlotState& slot, const IronWard& ward)
        {
            return slot.active && ward.baseRadiusSkyrim > 0.0 && ward.state.StoredDamagePoe() > 0.0;
        }

        void PublishViews()
        {
            std::array<BuffRuntime::SlotView, Core::kSkillSlotCount> views{};
            std::uint16_t canReleaseMask = 0;
            for (std::size_t i = 0; i < g_slots.size(); ++i) {
                const auto& s = g_slots[i];
                auto& v = views[i];
                v.gemId = s.gemId;
                v.instanceId = s.instanceId;
                v.level = s.level;
                v.active = s.active;
                if (s.gemId == Core::kWindDancerId || s.gemId == Core::kGhostDanceId) {
                    v.maxStages = s.maxStages;
                    EvasiveBuffRuntime::FillView(v);
                } else if (const auto* ward = std::get_if<IronWard>(&s.buff)) {
                    v.kind = BuffRuntime::BuffKind::IronWard;
                    v.storedDamagePoe = ward->state.StoredDamagePoe();
                    v.maxStoredDamagePoe = ward->values.maxStoredDamagePoe;
                    v.releases = ward->releases;
                    if (CanRelease(s, *ward)) {
                        canReleaseMask |= static_cast<std::uint16_t>(1u << i);
                    }
                } else if (const auto* armour = std::get_if<ArcticArmour>(&s.buff)) {
                    v.kind = BuffRuntime::BuffKind::ArcticArmour;
                    v.stages = armour->state.Stages();
                    v.maxStages = armour->values.maxStages;
                    v.bursts = armour->bursts;
                } else if (const auto* need = std::get_if<TimeOfNeed>(&s.buff)) {
                    v.kind = BuffRuntime::BuffKind::TimeOfNeed;
                    if (s.active) {
                        v.nextRecoverySec = std::max(0.0, need->intervalSec - need->elapsedSec);
                    }
                    v.recoveries = need->recoveries;
                }
            }
            std::scoped_lock lock(g_viewMutex);
            g_views = views;
            g_canReleaseMask = canReleaseMask;
        }

        // 결정 306: 폭발 피해 = 소모 전 단계 수 × 단계당 피해. 단계당 피해는 스탯 엔진이 이 칸의 피해원으로 계산한 값
        // (패시브·장비·보조의 주문·냉기 피해 증가, 이 젬의 치명타 확률·피해)을 쓴다. 피해원이 없으면(미준비 젬을 시험에서
        // 우회해 스탯이 계산되지 않은 칸 등) 팩의 기본 수치로 낸다.
        void DealArcticBurst(RE::Actor* attacker, const Core::ArcticArmourBurst& burst, const Core::StatSnapshot& snap,
            std::size_t slotIndex)
        {
            const int critOverride = CombatHooks::GetTestCritOverride();
            static std::mt19937_64 rng(std::random_device{}());
            std::uniform_real_distribution<double> unit(0.0, 1.0);
            const double damageRoll = critOverride >= 0 ? 0.5 : unit(rng);
            const double critRoll = critOverride >= 0 ? (critOverride == 1 ? 0.0 : 1.0) : unit(rng);

            AilmentRuntime::SpellHit hit;
            Core::TargetAilmentHitDamage targetHit;
            const auto& stats = snap.slotStats[slotIndex];
            const auto data = Core::BuildGen1CastData(stats);
            const auto* source = stats.gemId == kArcticArmourGemId
                ? Core::FindGen1Source(data, Core::DamageSourceRole::Primary) : nullptr;
            if (source && burst.stages > 0 && source->hitDamage.TotalAverage() > 0.0) {
                Core::TriggeredSpellCast cast;
                cast.gemId = stats.gemId;
                cast.exileLevel = snap.exileLevel;
                cast.critMultiplierPct = stats.critMultiplierPct;
                cast.targetCritical = stats.targetCritical;
                cast.gen1 = data;
                auto view = Core::Gen1SourceHitCast(cast, *source);
                if (critOverride == 1 && view.effectiveCritChancePct <= 0.0) {
                    view.effectiveCritChancePct = 100.0;
                }
                Core::TargetAilmentHitDamage rolled;
                hit = RollSpellHit(view, damageRoll, critRoll, static_cast<double>(burst.stages), rolled);
                // Keep the existing burst's other target conditions unchanged.
                targetHit.openingLife = rolled.openingLife;
                if (rolled.openingBlowDamageIncPct != 0.0) {
                    targetHit.basis = rolled.basis;
                    targetHit.increasedPct = rolled.increasedPct;
                    targetHit.openingBlowDamageIncPct = rolled.openingBlowDamageIncPct;
                }
                hit.poeDamage.skillAilments = source->ailments;
                hit.poeDamage.skillAilments.projectile = source->isProjectile;
                hit.poeDamage.skillPenetrationPct = data.penetrationPct;
            } else {
                const bool crit = critOverride >= 0 ? critOverride == 1
                    : !snap.resoluteTechnique && critRoll * 100.0 < burst.critChancePercent;
                const auto& p = snap.passiveAilments;
                const double critBonusPct = p.elementalOverload ? 0.0 : std::max(0.0,
                    Core::ActiveRuleValues().critical.playerBonusPercent + p.globalCritMultiplierPct + p.spellCritMultiplierPct) *
                    std::max(0.0, 1.0 + (p.globalCritBonusIncPct + p.spellCritBonusIncPct) / 100.0);
                double damage = std::lerp(burst.minColdDamagePoe, burst.maxColdDamagePoe, damageRoll);
                if (crit) {
                    damage *= 1.0 + critBonusPct / 100.0;
                    hit.targetCritical = Core::TargetCriticalBonus::From(p,
                        Core::ActiveRuleValues().critical.playerBonusPercent + p.globalCritMultiplierPct + p.spellCritMultiplierPct,
                        p.globalCritBonusIncPct + p.spellCritBonusIncPct);
                }
                hit.poeDamage.byType[static_cast<std::size_t>(Core::DamageType::Cold)] = { damage, damage };
                targetHit.openingBlowDamageIncPct = p.OpeningBlowIncrease();
                targetHit.openingLife = p.OpeningLifeGain();
                if (targetHit.openingBlowDamageIncPct != 0.0) targetHit.basis = hit.poeDamage;
                hit.skyrimDamagePerPoe = Core::ConvertOffenseHit(1.0, snap.exileLevel, *g_dataPack, *g_config);
                hit.skyrimDamage = Core::ConvertOffenseHit(damage, snap.exileLevel, *g_dataPack, *g_config);
                hit.isCrit = crit;
            }
            // 젬 고유의 냉각 효과·동결 누적 더 많이(statSet 상수)는 피해원에 없으면 팩 값으로 채운다.
            auto& ailments = hit.poeDamage.skillAilments;
            if (ailments.chillEffectMorePct == 0.0) {
                ailments.chillEffectMorePct = burst.chillMorePercent;
            }
            if (ailments.freezeBuildupMorePct == 0.0) {
                ailments.freezeBuildupMorePct = burst.freezeBuildupMorePercent;
            }
            (void)DealSpellHit(attacker, hit, Core::DamageType::Cold, true, targetHit);
        }

        // 메뉴를 닫고 게임이 다시 흐를 때 새로 켠 버프를 보여 준다.
        void ObserveSwitches(const Core::StatSnapshot& snap, const PersistentState& state)
        {
            std::vector<Core::LitBuff> lit;
            for (std::size_t i = 0; i < Core::kSkillSlotCount; ++i) {
                const auto& slot = state.slots[i];
                if (!slot.occupied || (snap.effectiveActiveAuraMask & (1u << i)) == 0) continue;
                if (slot.gem.gemId == Core::kWindDancerId) lit.push_back({ slot.gem.instanceId, Core::AuraTint::Green });
                else if (slot.gem.gemId == Core::kGhostDanceId) lit.push_back({ slot.gem.instanceId, Core::AuraTint::Blue });
                else if (const auto tint = Core::AuraTintOf(slot.gem.gemId)) lit.push_back({ slot.gem.instanceId, *tint });
            }
            g_switched.Observe(std::move(lit));
        }

        void ShowSwitchedOn(const RE::PlayerCharacter& player, Core::AuraTint tint)
        {
            const auto index = static_cast<std::size_t>(tint);
            ModelEffects::PlayOnPlayer(ModelEffects::kAuraOn[index], 0.0f, player.GetScale(), Core::kAuraOnSec);
            SoundEffects::Play(static_cast<Core::SoundCue>(static_cast<std::size_t>(Core::SoundCue::AuraSilver) + index),
                player.GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, ModelEffects::ChestHeight(player) });
        }

        // 몸을 도는 파편
        void HoldShards(const RE::PlayerCharacter& player, ModelEffects::Owner owner, std::size_t slotIndex, const char* model, int sets)
        {
            const float body = player.GetScale();
            for (int n = 0; n < sets; ++n) {
                const auto& place = Core::kShardPlaces[static_cast<std::size_t>(n)];
                ModelEffects::Hold(owner, slotIndex * Core::kShardSets + n, model, player.GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, place.lift * body },
                    place.scale * body, place.yaw);
            }
        }

        void ShowArcticBurst(const RE::PlayerCharacter& player, const RE::Actor& attacker)
        {
            const float chest = ModelEffects::ChestHeight(player);
            ModelEffects::PlayOnPlayer(ModelEffects::kArcticBurst, chest, player.GetScale(), Core::kArcticBurstSec,
                attacker.GetPosition() - player.GetPosition());
            SoundEffects::Play(Core::SoundCue::ArcticShield, player.GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, chest });
        }

        void AdvanceTimeOfNeed(TimeOfNeed& need, double dt, RE::PlayerCharacter* player, const Core::StatSnapshot& snap,
            std::size_t slotIndex)
        {
            const double cooldownRecoveryIncPct = snap.passiveAilments.cooldownRecoveryIncPct +
                snap.slotStats[slotIndex].supportDamage.cooldownRecoveryIncPct;
            const auto pulse = need.state.Advance(need.values, cooldownRecoveryIncPct, dt);
            const double interval = Core::ComputeTimeOfNeedIntervalSeconds(need.values, cooldownRecoveryIncPct);
            need.intervalSec = interval;
            need.elapsedSec = std::clamp(need.elapsedSec + dt - static_cast<double>(pulse.activations) * interval,
                0.0, interval);
            if (pulse.activations == 0) {
                return;
            }
            // 한 갱신에서 여러 주기를 지났으면 회복량과 발동 횟수를 합친다.
            bool helped = false;  // 회복하거나 지운 것이 있을 때만 보여 준다
            const double poeRecovery = pulse.lifePerActivationPoe * static_cast<double>(pulse.activations);
            if (auto* av = player->AsActorValueOwner()) {
                const auto health = RE::ActorValue::kHealth;
                const double maxHealth = player->GetActorValueMax(health);
                const double recovery = Core::ConvertLifeRegeneration(
                    poeRecovery, av->GetActorValue(health), maxHealth, 0.0, snap).life;
                if (recovery > 0.0) {
                    helped = av->GetActorValue(health) < maxHealth - 0.5;
                    av->RestoreActorValue(health, static_cast<float>(recovery));
                }
            }
            helped |= AilmentRuntime::ClearPlayerElementalAilments();
            if (helped) {
                ModelEffects::PlayOnPlayer(ModelEffects::kRenewal, 0.0f, player->GetScale(), Core::kRenewalSec);
                SoundEffects::Play(Core::SoundCue::TimeOfNeed, player->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, ModelEffects::ChestHeight(*player) });
            }
            need.recoveries += pulse.activations;
        }
    }

    void BuffRuntime::Initialize(Core::StatEngine* statEngine, const Core::DataPack* dataPack, const Core::Config* config)
    {
        g_statEngine = statEngine;
        g_dataPack = dataPack;
        g_config = config;
    }

    void BuffRuntime::ReportPhysicalMitigated(double poeMitigated)
    {
        if (std::isfinite(poeMitigated) && poeMitigated > 0.0) {
            std::scoped_lock lock(g_eventMutex);
            g_pendingMitigatedPoe += poeMitigated;
        }
    }

    void BuffRuntime::ReportMeleeHitOnPlayer(RE::Actor* attacker)
    {
        if (attacker) {
            std::scoped_lock lock(g_eventMutex);
            if (g_pendingMelee.size() < kMaxPendingMelee) {
                g_pendingMelee.push_back(attacker->GetHandle());
            }
        }
    }

    void BuffRuntime::Tick(double deltaSec, bool gamePaused)
    {
        auto* probe = g_tickProbeForTest && SaveLoad::IsTestSessionOpen() ? &*g_tickProbeForTest : nullptr;
        double probeDt = 0.0;
        if (probe) {
            probeDt = std::isfinite(deltaSec) ? std::max(0.0, deltaSec) : 0.0;
            probe->observedSec += probeDt;
        }
        const bool unavailable = !g_statEngine || !g_dataPack || !g_config ||
            SaveLoad::WorldGemGeneration() != 1 || MapDeviceRuntime::IsUninstallCleanupActive();
        if (unavailable) EvasiveBuffRuntime::Reset(g_statEngine);
        if (gamePaused || unavailable) {
            if (probe) {
                if (gamePaused) {
                    ++probe->pausedTicks;
                    probe->pausedSec += probeDt;
                } else {
                    ++probe->unavailableTicks;
                }
            }
            return;
        }
        double mitigatedPoe;
        std::vector<RE::ActorHandle> melee;
        {
            std::scoped_lock lock(g_eventMutex);
            mitigatedPoe = std::exchange(g_pendingMitigatedPoe, 0.0);
            melee.swap(g_pendingMelee);
        }
        const auto snap = g_statEngine->GetSnapshot();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!snap || snap->gemGeneration != 1 || !player) {
            EvasiveBuffRuntime::Reset(g_statEngine);
            if (probe) {
                ++probe->unavailableTicks;
            }
            return;
        }
        const bool allowUnready = AllowsTestUnready();
        if (g_syncedSnapshotVersion != snap->version || g_syncedAllowUnready != allowUnready) {
            const auto state = SaveLoad::GetStateCopy();
            SyncSlots(*snap, state, allowUnready, probe);
            ObserveSwitches(*snap, state);
        }
        const bool dead = player->IsDead();
        if (!dead && player->Is3DLoaded()) {
            const double dt = std::isfinite(deltaSec) ? std::max(0.0, deltaSec) : 0.0;
            if (const auto tint = g_switched.Advance(dt)) ShowSwitchedOn(*player, *tint);
            EvasiveBuffRuntime::Tick(dt, *player, *snap, *g_statEngine, *g_dataPack, *g_config);
            for (std::size_t slotIndex = 0; slotIndex < g_slots.size(); ++slotIndex) {
                auto& s = g_slots[slotIndex];
                if (!s.active) {
                    if (probe) {
                        ++probe->slots[slotIndex].inactiveTicks;
                    }
                    continue;
                }
                if (auto* ward = std::get_if<IronWard>(&s.buff)) {
                    ward->state.Store(ward->values, mitigatedPoe);
                    HoldShards(*player, ModelEffects::Owner::IronWard, slotIndex, ModelEffects::kIronShards,
                        Core::ShardSetsFor(ward->state.StoredDamagePoe(), ward->values.maxStoredDamagePoe));
                } else if (auto* armour = std::get_if<ArcticArmour>(&s.buff)) {
                    if (probe) {
                        probe->slots[slotIndex].advancedSec += dt;
                    }
                    auto values = armour->values;
                    if (snap->passiveAilments.choiceRules && snap->slotStats[slotIndex].cooldownSec > 0.0)
                        values.cooldownSeconds = snap->slotStats[slotIndex].cooldownSec;
                    armour->state.Advance(values, dt);
                    for (const auto& handle : melee) {
                        const auto attacker = handle.get();
                        if (!attacker || attacker->IsDead()) {
                            continue;
                        }
                        if (const auto burst = armour->state.OnHit(values, { .isMelee = true })) {
                            ++armour->bursts;
                            ShowArcticBurst(*player, *attacker);
                            DealArcticBurst(attacker.get(), *burst, *snap, slotIndex);
                        }
                    }
                    HoldShards(*player, ModelEffects::Owner::ArcticArmour, slotIndex, ModelEffects::kArcticShards,
                        Core::ShardSetsFor(armour->state.Stages(), armour->values.maxStages));
                } else if (auto* need = std::get_if<TimeOfNeed>(&s.buff)) {
                    if (probe) {
                        probe->slots[slotIndex].advancedSec += dt;
                    }
                    AdvanceTimeOfNeed(*need, dt, player, *snap, slotIndex);
                } else if (probe && (s.gemId == Core::kWindDancerId || s.gemId == Core::kGhostDanceId)) {
                    probe->slots[slotIndex].advancedSec += dt;
                }
            }
        } else {
            EvasiveBuffRuntime::Reset(g_statEngine);
            if (probe) {
                if (dead) ++probe->deadTicks;
                else ++probe->unloadedTicks;
            }
        }
        PublishViews();
    }

    void BuffRuntime::ResetOnRevert()
    {
        {
            std::scoped_lock lock(g_eventMutex);
            g_pendingMitigatedPoe = 0.0;
            g_pendingMelee.clear();
        }
        EvasiveBuffRuntime::Reset(g_statEngine);
        g_slots = {};
        g_tickProbeForTest.reset();
        g_syncedSnapshotVersion.reset();
        g_switched.Reset();
        PublishViews();
    }

    bool BuffRuntime::CanReleaseIronWard(std::uint8_t slot)
    {
        if (slot >= Core::kSkillSlotCount) {
            return false;
        }
        std::scoped_lock lock(g_viewMutex);
        return (g_canReleaseMask & (1u << slot)) != 0;
    }

    bool BuffRuntime::ReleaseIronWard(std::uint8_t slot)
    {
        if (!g_statEngine || !g_config || !g_dataPack || slot >= g_slots.size() ||
            SaveLoad::WorldGemGeneration() != 1 || MapDeviceRuntime::IsUninstallCleanupActive()) {
            return false;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto snap = g_statEngine->GetSnapshot();
        if (!player || player->IsDead() || !player->Is3DLoaded() || !snap || snap->gemGeneration != 1) {
            return false;
        }
        // 명령 큐는 스탯 갱신보다 앞선다. 대기 중 칸 교체나 해제가 있었다면 충전을 쓰지 않는다.
        const auto state = SaveLoad::GetStateCopy();
        const auto& current = state.slots[slot];
        auto& s = g_slots[slot];
        auto* ward = std::get_if<IronWard>(&s.buff);
        if (!ward || !CanRelease(s, *ward) || !current.occupied || (state.activeAuraMask & (1u << slot)) == 0 ||
            (!Core::GemForms::AllowsExecution(1, kIronWardGemId) && !AllowsTestUnready()) ||
            current.gem.instanceId != s.instanceId || snap->SkillQuality(current.gem.quality) != s.quality ||
            BuffSignature(current.gem, *snap) != s.signature) {
            return false;
        }
        const bool strong = Core::IsStrongRelease(ward->state.StoredDamagePoe(), ward->values.maxStoredDamagePoe);
        const auto nova = ward->state.Release(ward->values);
        if (!nova) {
            return false;
        }
        const double damage = Core::ConvertOffenseHit(nova->damagePoe, snap->exileLevel, *g_dataPack, *g_config);
        const bool linkedArea = std::ranges::any_of(current.gem.socketedGems, [](const auto& support) {
            return support.gemId == "sup.MagnifiedArea2";
        });
        const double areaScale = linkedArea ? snap->slotStats[slot].areaMult : std::sqrt(snap->GlobalAreaMultiplier());
        const float radius = static_cast<float>(ward->baseRadiusSkyrim * nova->areaMultiplier * areaScale);
        for (std::uint64_t n = 0; n < Core::kShardSets; ++n) {
            ModelEffects::Drop(ModelEffects::Owner::IronWard, slot * std::uint64_t{ Core::kShardSets } + n);
        }
        ModelEffects::Play(ModelEffects::kIronNova, player->GetPosition(), radius / ModelEffects::kModelRadius, Core::kIronNovaSec);
        SoundEffects::Play(strong ? Core::SoundCue::IronNovaStrong : Core::SoundCue::IronNova,
            player->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, ModelEffects::ChestHeight(*player) });
        const double openingExtra = damage * snap->passiveAilments.OpeningBlowIncrease() / 100.0;
        Core::DamagePacket hit;
        hit.byType[static_cast<std::size_t>(Core::DamageType::Physical)] = { nova->damagePoe, nova->damagePoe };
        const auto applyAilments = [&](RE::Actor* target, Core::PassiveFlags life) {
            (void)AilmentRuntime::ApplyPlayerHitAilments(target, hit, false, AilmentRuntime::HitKind::Other,
                0.0, false, 0.0, 0.0, 0.0, false, 0.0,
                { .stunBuildupMorePct = ward->values.novaStunBuildupMorePercent }, nullptr, true, life);
        };
        (void)SkillExecution::ExecuteAoESpell(player->GetPosition(), radius, damage, 0, Core::DamageType::Physical, {},
            openingExtra, snap->passiveAilments.OpeningLifeGain(), nullptr, nullptr, applyAilments);
        ++ward->releases;
        PublishViews();
        return true;
    }

    bool BuffRuntime::IsBuffGemId(std::string_view gemId) noexcept
    {
        return gemId == kIronWardGemId || gemId == kArcticArmourGemId || gemId == kTimeOfNeedGemId ||
            gemId == Core::kWindDancerId || gemId == Core::kGhostDanceId;
    }

    void BuffRuntime::SetTestAllowUnready(bool allow) noexcept
    {
        g_testAllowUnready.store(allow, std::memory_order_release);
    }

    bool BuffRuntime::AllowsTestUnready() noexcept
    {
        return g_testAllowUnready.load(std::memory_order_acquire) && SaveLoad::IsTestSessionOpen();
    }

    void BuffRuntime::SetTickProbeForTest(bool enabled) noexcept
    {
        g_tickProbeForTest.reset();
        if (enabled && SaveLoad::IsTestSessionOpen()) {
            g_tickProbeForTest.emplace();
        }
    }

    BuffRuntime::TickProbeForTest BuffRuntime::GetTickProbeForTest() noexcept
    {
        return g_tickProbeForTest.value_or(TickProbeForTest{});
    }

    std::array<BuffRuntime::SlotView, Core::kSkillSlotCount> BuffRuntime::GetBuffViews()
    {
        std::scoped_lock lock(g_viewMutex);
        return g_views;
    }
}
