#include "runtime/MetaRuntime.h"
#include "runtime/PassiveRuntime.h"

#include "core/BuffShow.h"
#include "core/GemForms.h"
#include "core/GemTransaction.h"
#include "core/MapSystem.h"
#include "core/MetaBuffCore.h"
#include "runtime/CombatHooks.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/NativeSpellRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SoundEffects.h"
#include "runtime/UserSettingsStore.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <mutex>
#include <random>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        enum class EnergyKind : std::uint8_t { Crit, Ignite, Shock, Freeze };

        struct EnergyEvent
        {
            EnergyKind kind = EnergyKind::Crit;
            RE::ActorHandle target;
            double damage = 0.0;
            bool vanillaRaw = false;
        };

        struct ChildPlan
        {
            std::size_t socketIndex = 0;
            std::string bindingId;
            RE::SpellItem* spell = nullptr;
            Core::NativeSpellDescriptor desc{};
            Core::NativeMetaDelivery delivery = Core::NativeMetaDelivery::Unverified;
            Core::NativeSpellAugmentStats aug{};
            double damageScale = 1.0;
            bool learned = false;  // 계획할 때 플레이어가 이 주문을 익혔는지(바뀌면 다시 계획)
            bool valid = false;
            std::string reason;
        };

        struct SlotState
        {
            bool isMeta = false;
            std::string gemId;
            std::string gemSignature;
            std::string signature;
            std::uint64_t planSnapVersion = 0;
            bool active = false;
            std::optional<Core::MetaGemValues> values;
            std::vector<ChildPlan> children;
            double maxEnergy = 0.0;
            Core::MetaEnergyState energy;
            std::uint32_t triggers = 0;
            std::uint32_t skippedForMagicka = 0;
        };

        struct MetaFiredEntry
        {
            const RE::MagicItem* spell = nullptr;
            Core::NativeSpellAugmentStats aug{};
            std::chrono::steady_clock::time_point at{};
        };

        Core::CommandQueue* g_queue = nullptr;
        Core::StatEngine* g_statEngine = nullptr;
        const Core::DataPack* g_dataPack = nullptr;
        const Core::Config* g_config = nullptr;

        std::mutex g_eventMutex;
        std::vector<EnergyEvent> g_events;
        constexpr std::size_t kMaxPendingEvents = 512;

        std::array<SlotState, Core::kSkillSlotCount> g_slots;  // 주 갱신 스레드 전용
        double g_syncTimer = 0.0;
        constexpr double kSyncIntervalSec = 0.25;
        std::uint32_t g_fireLogCount = 0;

        std::mutex g_firedMutex;
        std::vector<MetaFiredEntry> g_fired;
        // 투사체 비행·위험 지대 틱까지 덮는다. 같은 주문을 다른 메타가 다시 발동하면 새 항목이 앞선다.
        constexpr auto kMetaFiredWindow = std::chrono::seconds(8);

        std::mutex g_viewMutex;
        std::array<MetaRuntime::SlotView, Core::kSkillSlotCount> g_views;

        std::atomic<bool> g_testAllowUnready{ false };

        Core::MetaEnergyTrigger ToTrigger(EnergyKind kind) noexcept
        {
            switch (kind) {
            case EnergyKind::Crit: return Core::MetaEnergyTrigger::CriticalHit;
            case EnergyKind::Ignite: return Core::MetaEnergyTrigger::Ignite;
            case EnergyKind::Shock: return Core::MetaEnergyTrigger::Shock;
            case EnergyKind::Freeze: return Core::MetaEnergyTrigger::Freeze;
            }
            return Core::MetaEnergyTrigger::CriticalHit;
        }

        void PushEvent(EnergyEvent ev)
        {
            std::scoped_lock lk(g_eventMutex);
            if (g_events.size() < kMaxPendingEvents) {
                g_events.push_back(std::move(ev));
            }
        }

        Core::NativeSpellTypesLookup NativeTypesLookup()
        {
            return [](std::string_view bindingId) -> std::optional<std::unordered_set<std::string>> {
                if (const auto desc = NativeSpellRuntime::DescribeBindingId(bindingId)) {
                    return Core::InferNativeSpellSkillTypes(*desc);
                }
                return std::nullopt;
            };
        }

        // 메타 안 원본 주문 하나의 계획: 그 주문에 적용되는 메타의 보조만 꽂은 가상 칸으로 보조 계산을 낸다.
        ChildPlan PlanChild(RE::PlayerCharacter* player, const Core::SkillSlot& metaSlot, std::size_t childIndex,
            const Core::MetaGemValues& values, const Core::StatSnapshot* snap, std::uint32_t gemGen)
        {
            ChildPlan plan;
            const auto& meta = metaSlot.gem;
            const auto& child = meta.socketedGems[childIndex];
            plan.socketIndex = childIndex;
            plan.bindingId = child.gemId;
            plan.spell = NativeSpellRuntime::ResolveBindingSpell(child.gemId);
            if (!plan.spell) {
                plan.reason = "로드 순서에서 주문을 찾을 수 없음";
                return plan;
            }
            plan.desc = NativeSpellRuntime::DescribeSpell(plan.spell);
            plan.delivery = Core::ClassifyNativeMetaDelivery(plan.desc);
            plan.learned = player && player->HasSpell(plan.spell);
            if (!plan.learned) {
                plan.reason = "익히지 않은 주문";
                return plan;
            }
            if (!plan.desc.isRepeatable) {
                plan.reason = "집중 주문은 발동할 수 없음";
                return plan;
            }
            if (plan.delivery == Core::NativeMetaDelivery::Unverified) {
                // 확인하지 않은 갈래는 막아 둔다(결정 305).
                plan.reason = "아직 발동할 수 없는 주문(지면 대상·대상 지정·접촉·망토)";
                return plan;
            }

            Core::SkillSlot virtualSlot{};
            virtualSlot.slotIndex = metaSlot.slotIndex;
            virtualSlot.occupied = true;
            virtualSlot.gem.gemId = child.gemId;
            virtualSlot.gem.level = 1;
            virtualSlot.gem.socketCount = meta.socketCount;
            const auto lookup = NativeTypesLookup();
            for (std::size_t s = 0; s < meta.socketedGems.size(); ++s) {
                const auto status = Core::GemTransaction::EvaluateMetaSocketSupport(meta, s, *g_dataPack, gemGen, lookup);
                if (std::ranges::find(status.appliedSpellSocketIndices, childIndex) != status.appliedSpellSocketIndices.end()) {
                    virtualSlot.gem.socketedGems.push_back(meta.socketedGems[s]);
                }
            }
            plan.aug = Core::ComputeNativeSpellAugment(
                virtualSlot, plan.desc, *g_dataPack, snap, g_config && g_config->enforceGemRequirements, gemGen,
                Core::NativeSpellPayment::Meta);
            if (!plan.aug.valid) {
                plan.reason = "보조 계산 실패";
                return plan;
            }
            // 치명타 시 시전의 담긴 주문 피해 감소(CoC −20%, 원소 상태 이상 시 시전은 0)
            plan.damageScale = std::clamp(plan.aug.damageMult * (1.0 + values.triggeredDamageMorePercent / 100.0), 0.01, 10.0);
            plan.valid = true;
            return plan;
        }

        void PublishViews()
        {
            std::array<MetaRuntime::SlotView, Core::kSkillSlotCount> views{};
            for (std::size_t i = 0; i < g_slots.size(); ++i) {
                const auto& s = g_slots[i];
                auto& v = views[i];
                v.isMeta = s.isMeta;
                v.active = s.active;
                v.gemId = s.gemId;
                v.gemSignature = s.gemSignature;
                v.energy = s.energy.DisplayEnergy();
                v.maxEnergy = s.maxEnergy;
                v.triggers = s.triggers;
                v.skippedForMagicka = s.skippedForMagicka;
                v.valuesLoaded = s.values.has_value();
                for (const auto& c : s.children) {
                    v.children.push_back(MetaRuntime::ChildView{ c.socketIndex, c.bindingId, c.valid, c.reason,
                        c.desc.baseChargeTime, c.damageScale, c.aug.manaCostMult });
                }
            }
            std::scoped_lock lk(g_viewMutex);
            g_views = std::move(views);
        }

        void SyncSlots()
        {
            const auto gemGen = SaveLoad::WorldGemGeneration();
            const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (gemGen < 1 || !snap || !g_dataPack || !player) {
                for (auto& s : g_slots) {
                    s = SlotState{};
                }
                return;
            }
            const auto state = SaveLoad::GetStateCopy();
            // 미준비 우회는 시험 세션이 열려 있는 동안만 쓴다(시험이 중간에 끊겨 플래그가 남아도 실제 플레이에 새지 않게).
            const bool allowUnready = g_testAllowUnready.load(std::memory_order_acquire) && SaveLoad::IsTestSessionOpen();
            for (std::size_t i = 0; i < g_slots.size(); ++i) {
                auto& s = g_slots[i];
                const auto& slot = state.slots[i];
                const auto* def = slot.occupied ? g_dataPack->FindGem(slot.gem.gemId, gemGen) : nullptr;
                if (!def || def->kind != Core::GemKind::Trigger || Core::GemForms::HoldsSkillGem(def->id)) {
                    s = SlotState{};
                    continue;
                }
                const bool ready = Core::GemForms::AllowsExecution(gemGen, slot.gem.gemId);
                const auto bit = static_cast<std::uint16_t>(1u << i);
                // 켜짐: Spirit을 예약해 실제로 적용된 칸. 시험 세션의 미준비 우회는 요청한 켜기로 본다.
                const bool active = ready ? (snap->effectiveActiveAuraMask & bit) != 0
                                          : (allowUnready && (state.activeAuraMask & bit) != 0);
                s.gemSignature = Core::MakeMetaEnergySignature(slot.gem);
                const auto signature = s.gemSignature + ':' +
                    std::to_string(def->CalculationLevel(slot.gem.level, snap->requiredAttributeSkillLevels));
                if (!s.isMeta || s.signature != signature || s.active != active) {
                    // 담긴 것·켜기·레벨이 바뀌면 에너지를 0으로(계획 4.5)
                    s.energy.Reset();
                }
                s.isMeta = true;
                s.gemId = slot.gem.gemId;
                s.active = active;
                // 담긴 주문을 익히거나 잊으면 스탯 사본이 그대로여도 다시 계획한다.
                const bool learnedChanged = std::ranges::any_of(s.children, [player](const ChildPlan& c) {
                    return c.spell && c.learned != player->HasSpell(c.spell);
                });
                if (s.signature != signature || s.planSnapVersion != snap->version || learnedChanged) {
                    s.signature = signature;
                    s.planSnapVersion = snap->version;
                    s.values = Core::ReadMetaGemValues(*g_dataPack, slot.gem.gemId, slot.gem.level,
                        snap->requiredAttributeSkillLevels, snap->SkillQuality(slot.gem.quality));
                    s.children.clear();
                    std::vector<double> chargeTimes;
                    if (s.values) {
                        for (std::size_t c = 0; c < slot.gem.socketedGems.size(); ++c) {
                            if (!Core::IsNativeSpellId(slot.gem.socketedGems[c].gemId)) {
                                continue;  // 보조(또는 예전 세이브의 수제 주문, 결정 299로 발동하지 않음)
                            }
                            auto plan = PlanChild(player, slot, c, *s.values, snap.get(), gemGen);
                            if (plan.valid) {
                                chargeTimes.push_back(plan.desc.baseChargeTime);
                            }
                            s.children.push_back(std::move(plan));
                        }
                    }
                    s.maxEnergy = s.values ? Core::ComputeNativeMetaMaxEnergy(*s.values, chargeTimes) : 0.0;
                }
            }
        }

        void RegisterFired(const ChildPlan& plan)
        {
            const auto now = std::chrono::steady_clock::now();
            std::scoped_lock lk(g_firedMutex);
            std::erase_if(g_fired, [now](const MetaFiredEntry& e) { return now - e.at > kMetaFiredWindow; });
            const auto add = [&](const RE::MagicItem* spell) {
                std::erase_if(g_fired, [spell](const MetaFiredEntry& e) { return e.spell == spell; });
                if (g_fired.size() < 64) {
                    g_fired.push_back({ spell, plan.aug, now });
                }
            };
            add(plan.spell);
            for (const auto* derived : NativeSpellRuntime::DerivedSpellsOf(plan.spell)) {
                add(derived);
            }
        }

        constexpr double kFlashApartSec = 0.15;
        double g_sinceFlashSec = kFlashApartSec;

        void FireMeta(std::size_t slotIndex, RE::Actor* cause)
        {
            auto& s = g_slots[slotIndex];
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* av = player ? player->AsActorValueOwner() : nullptr;
            if (!player || !av || player->IsDead() || !player->Is3DLoaded()) {
                return;
            }
            std::vector<const ChildPlan*> plans;
            std::vector<double> costs;
            for (const auto& c : s.children) {
                if (c.valid && c.spell) {
                    plans.push_back(&c);
                    costs.push_back(static_cast<double>(c.spell->CalculateMagickaCost(player)) * std::max(0.0, c.aug.manaCostMult));
                }
            }
            if (plans.empty()) {
                return;
            }
            const auto resolved = Core::ResolveMetaMagickaCosts(CombatHooks::SpendableMagicka(*av), costs);

            RE::NiPoint3 origin{};
            RE::NiPoint3 aimDir{};
            ProjectileRuntime::ComputePlayerAim(player, origin, aimDir);
            if (cause && cause->Is3DLoaded() && !cause->IsDead()) {
                // F5: 원인 적 쪽으로 쏜다(가슴 높이 근사)
                auto to = cause->GetPosition();
                to.z += std::max(40.0f, cause->GetHeight() * 0.6f);
                const auto d = to - origin;
                const float len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
                if (len > 1.0f) {
                    aimDir = { d.x / len, d.y / len, d.z / len };
                }
            }

            std::uint32_t cast = 0;
            for (std::size_t k = 0; k < plans.size(); ++k) {
                const auto& plan = *plans[k];
                if (!resolved.castBySocket[k]) {
                    ++s.skippedForMagicka;
                    continue;
                }
                if (costs[k] > 0.0) {
                    CombatHooks::SpendMagicka(*av, costs[k]);
                }
                RegisterFired(plan);
                if (plan.delivery == Core::NativeMetaDelivery::AimedProjectile) {
                    const auto count = static_cast<std::uint8_t>(
                        std::clamp<int>(1 + static_cast<int>(plan.aug.additionalProjectiles), 1, 13));
                    PassiveRuntime::Record(Core::PassiveCondition::Trigger);
                    ProjectileRuntime::LaunchNativeSpellVolley(plan.spell, plan.aug, origin, aimDir, count, false, false,
                        static_cast<float>(plan.damageScale), true);
                } else if (auto* caster = player->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant)) {
                    PassiveRuntime::Record(Core::PassiveCondition::Trigger);
                    caster->CastSpellImmediate(plan.spell, false, player, static_cast<float>(plan.damageScale), false, 0.0f, player);
                }
                ++cast;
            }
            ++s.triggers;
            // 한꺼번에 몰린 발동은 한 번만 보인다. 겹치면 밝기만 쌓인다.
            if (cast > 0 && g_sinceFlashSec >= kFlashApartSec) {
                g_sinceFlashSec = 0.0;
                const float chest = ModelEffects::ChestHeight(*player);
                ModelEffects::PlayOnPlayer(ModelEffects::kMetaFlash, chest, player->GetScale(), Core::kMetaFlashSec);
                SoundEffects::Play(Core::SoundCue::MetaTrigger, player->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, chest });
            }
            if (g_fireLogCount < 40) {
                ++g_fireLogCount;
                SKSE::log::info("MetaRuntime: 칸 {} {} 발동 {}/{}개(매지카 부족 {}), 남은 매지카 {:.1f}.", slotIndex + 1, s.gemId,
                    cast, plans.size(), plans.size() - cast, resolved.remainingMagicka);
            }
        }

        void ProcessEvents(std::vector<EnergyEvent>& events)
        {
            const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            if (!snap || !g_dataPack) {
                return;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const RE::FormID cellId = player && player->GetParentCell() ? player->GetParentCell()->GetFormID() : 0;
            const double critNormalMult = UserSettingsStore::Get()->critEnergyNormalMult;
            for (const auto& ev : events) {
                const auto ptr = ev.target.get();
                auto* target = ptr.get();
                if (!target) {
                    continue;
                }
                const bool boss = SkillExecution::IsBossOrDragon(target);
                const auto mapActor = MapDeviceRuntime::GetMapKillContext(target->GetFormID(), cellId);
                const auto monsterLevel = mapActor.rewardMonsterLevel != 0 ? mapActor.rewardMonsterLevel : snap->exileLevel;
                const double threshold = Core::MapSystem::AilmentThreshold(monsterLevel);
                const double damagePoe = ev.vanillaRaw
                    ? Core::MapSystem::EstimateVanillaHitPoe(ev.damage, snap->exileLevel, *g_dataPack)
                    : ev.damage;
                for (std::size_t i = 0; i < g_slots.size(); ++i) {
                    auto& s = g_slots[i];
                    if (!s.isMeta || !s.active || !s.values || s.maxEnergy <= 0.0) {
                        continue;
                    }
                    const auto& passives = snap->passiveAilments;
                    const double gain = Core::ComputeMetaEnergyGain(*s.values, ToTrigger(ev.kind), boss, damagePoe, threshold, critNormalMult) *
                        std::max(0.0, 1.0 + passives.metaEnergyGainIncPct / 100.0);
                    if (gain > 0.0 && s.energy.AddEnergy(gain, s.maxEnergy)) {
                        const double spent = s.maxEnergy;
                        FireMeta(i, target);
                        if (passives.metaHalfEnergyRefundChancePct > 0.0) {
                            static thread_local std::mt19937 rng{std::random_device{}()};
                            if (std::uniform_real_distribution<double>(0.0, 100.0)(rng) < passives.metaHalfEnergyRefundChancePct)
                                s.energy.RefundHalfSpent(spent);
                        }
                    }
                }
            }
        }
    }

    void MetaRuntime::Initialize(
        Core::CommandQueue* queue,
        Core::StatEngine* statEngine,
        const Core::DataPack* dataPack,
        const Core::Config* config)
    {
        g_queue = queue;
        g_statEngine = statEngine;
        g_dataPack = dataPack;
        g_config = config;
    }

    void MetaRuntime::ReportCrit(RE::Actor* target, double damage, bool vanillaRaw)
    {
        if (!target || target->IsPlayerRef() || !(damage > 0.0) || !std::isfinite(damage)) {
            return;
        }
        PushEvent({ EnergyKind::Crit, target->GetHandle(), damage, vanillaRaw });
    }

    void MetaRuntime::ReportAilments(RE::Actor* target, bool ignite, double igniteTotalPoe, bool shock, bool freeze)
    {
        if (!target || target->IsPlayerRef()) {
            return;
        }
        const auto handle = target->GetHandle();
        if (ignite && igniteTotalPoe > 0.0 && std::isfinite(igniteTotalPoe)) {
            PushEvent({ EnergyKind::Ignite, handle, igniteTotalPoe, false });
        }
        if (shock) {
            PushEvent({ EnergyKind::Shock, handle, 0.0, false });
        }
        if (freeze) {
            PushEvent({ EnergyKind::Freeze, handle, 0.0, false });
        }
    }

    void MetaRuntime::Tick(double deltaSec, bool gamePaused)
    {
        if (gamePaused || MapDeviceRuntime::IsUninstallCleanupActive()) {
            return;
        }
        std::vector<EnergyEvent> events;
        {
            std::scoped_lock lk(g_eventMutex);
            events.swap(g_events);
        }
        g_syncTimer += deltaSec;
        g_sinceFlashSec += deltaSec;
        if (g_syncTimer >= kSyncIntervalSec || !events.empty()) {
            g_syncTimer = 0.0;
            SyncSlots();
            if (!events.empty()) {
                ProcessEvents(events);
            }
            PublishViews();
        }
    }

    void MetaRuntime::ResetOnRevert()
    {
        {
            std::scoped_lock lk(g_eventMutex);
            g_events.clear();
        }
        for (auto& s : g_slots) {
            s = SlotState{};
        }
        {
            std::scoped_lock lk(g_firedMutex);
            g_fired.clear();
        }
        g_syncTimer = 0.0;
        PublishViews();
    }

    std::optional<Core::NativeSpellAugmentStats> MetaRuntime::FindMetaFiredAug(const RE::MagicItem* spell)
    {
        if (!spell) {
            return std::nullopt;
        }
        const auto now = std::chrono::steady_clock::now();
        std::scoped_lock lk(g_firedMutex);
        for (auto it = g_fired.rbegin(); it != g_fired.rend(); ++it) {
            if (it->spell == spell && now - it->at <= kMetaFiredWindow) {
                return it->aug;
            }
        }
        return std::nullopt;
    }

    std::array<MetaRuntime::SlotView, Core::kSkillSlotCount> MetaRuntime::GetSlotViews()
    {
        std::scoped_lock lk(g_viewMutex);
        return g_views;
    }

    void MetaRuntime::SetTestAllowUnready(bool allow) noexcept
    {
        g_testAllowUnready.store(allow, std::memory_order_release);
    }
}
