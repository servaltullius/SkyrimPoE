#include "PCH.h"
#include "runtime/RallyRuntime.h"
#include "runtime/ProxySpellRuntime.h"
#include "runtime/TotemRuntime.h"
#include "runtime/TotemWorld.h"
#include "runtime/Addresses.h"
#include "runtime/PassiveRuntime.h"
#include "core/CastClock.h"
#include "core/PowerSkills.h"
#include "core/WeaponPassives.h"
#include "runtime/BuffRuntime.h"
#include "runtime/CastShow.h"
#include "runtime/CombatHooks.h"
#include "runtime/CycloneRuntime.h"
#include "runtime/ElementalFieldRuntime.h"
#include "runtime/FieldSpellRuntime.h"
#include "runtime/FormIds.h"
#include "runtime/HandThrow.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/NativeSpellRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillBuffRuntime.h"
#include "runtime/SwordSkillRuntime.h"
#include "runtime/CrushRuntime.h"
#include "runtime/DaggerSkillRuntime.h"
#include "runtime/BowExpansionRuntime.h"
#include "runtime/SpiritRuntime.h"
#include "runtime/RetinueRuntime.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/SkillExecution.h"
#include "runtime/UiBridge.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <mutex>
#include <unordered_map>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        // The approval and execution paths must price the same action. A maintained attack
        // pays on the first impact and on each later tick, a hammer is paid only when thrown.
        bool PayOnce(Core::PowerKind kind, const Core::ComputedSkillStats& slot)
        {
            if (kind == Core::PowerKind::Crush &&
                (slot.gemId == "gem.ResonatingShield" || CrushRuntime::CanRecall(slot.gemInstanceId))) return false;
            if (kind == Core::PowerKind::Dagger && slot.gemId == "gem.BladeVortex") return false;
            return Core::PowerCostsMana(kind);
        }

        bool CanBypass(Core::PowerKind kind, const Core::StatSnapshot& stats, std::uint8_t slot)
        {
            using enum Core::PowerKind;
            if (Core::IsWarcryPower(kind)) return WarcryRuntime::CanBypassCooldown(stats, slot);
            if (kind == Rally) return RallyRuntime::CanBypassCooldown(stats, slot);
            if (kind == Barrage || kind == IceTippedArrows) return BowExpansionRuntime::CanBypassCooldown(stats, slot);
            return (kind == Crush || kind == Dagger) && !PayOnce(kind, stats.slotStats[slot]);
        }

        std::string CheckPower(Core::PowerKind kind, std::uint8_t index, const Core::StatSnapshot& snap)
        {
            using enum Core::PowerKind;
            switch (kind) {
            case SwordAction: case Sandblast: return SwordSkillRuntime::WhyNotReady(index, snap);
            case Dagger: return DaggerSkillRuntime::WhyNotReady(index, snap);
            case Crush: return CrushRuntime::WhyNotReady(index, snap);
            case Barrage: case IceTippedArrows: return BowExpansionRuntime::WhyNotReady(index, snap);
            case InfernalCry: case WhispersOfTheDamned: return WarcryRuntime::WhyNotReady(index, snap);
            case Rally: return RallyRuntime::WhyNotReady(index, snap);
            case Recovery: return SpiritRuntime::WhyNotReady(index, snap);
            case Retinue: return RetinueRuntime::WhyNotReady(index, snap);
            default: return SkillBuffRuntime::WhyNotReady(kind, index, snap);
            }
        }

        std::string UsePower(Core::PowerKind kind, std::uint8_t index, const Core::StatSnapshot& snap,
            bool bypass, const RE::NiPoint3& origin, const RE::NiPoint3& dir)
        {
            using enum Core::PowerKind;
            switch (kind) {
            case SwordAction: case Sandblast: return SwordSkillRuntime::Use(index, snap, origin, dir);
            case Dagger: return DaggerSkillRuntime::Use(index, snap, origin, dir);
            case Crush: return CrushRuntime::Use(index, snap, origin, dir);
            case Barrage: case IceTippedArrows: return BowExpansionRuntime::Use(index, snap, bypass);
            case InfernalCry: case WhispersOfTheDamned: return WarcryRuntime::Use(index, snap, bypass);
            case Rally: return RallyRuntime::Use(index, snap, bypass);
            case Recovery: return SpiritRuntime::Use(index, snap);
            case Retinue: return RetinueRuntime::Use(index, snap, origin, dir);
            default: return SkillBuffRuntime::Use(kind, index, snap, origin, dir);
            }
        }

        struct ProxySlotBinding
        {
            RE::SpellItem* proxySpell = nullptr;
            RE::SpellItem* proxyPower = nullptr;
            std::atomic<std::uint64_t> lastToastMs{ 0 };
            std::atomic<bool> isSpellActive{ false };
            std::atomic<bool> isPowerActive{ false };
            std::atomic<double> castWindupSec{ 0.325 };
            std::atomic<double> castIntervalSec{ 0.65 };
        };

        // 검수 M2: 캐스터(왼손/오른손/포효) 단위로 CheckCast 승인을 분리해 양손 동시 시전 경합과 2초 조준 타임아웃 불발을 방지
        struct PendingCastAuth
        {
            std::uint8_t slotIdx = 0;
            Core::PowerKind power = Core::PowerKind::None;  // None이면 손으로 쓰는 주문
            bool dualCast = false;
            std::uint64_t timestampMs = 0;
            std::uint64_t generation = 0;
            bool placement = false;
            std::optional<Core::ApprovedGemCast> gem;
        };

        // 손마다 하나씩 준비하고 쏘는 주문. 자리는 HandBits의 값이다(왼손 1, 오른손 2, 그 밖의 자리 0).
        constexpr std::size_t kOtherHand = 0, kLeftHand = 1, kRightHand = 2;
        struct HandShot
        {
            Core::CastClock clock;
            bool held = false;     // 앞의 갱신에 이 손의 주문을 누르고 있었다
            bool engine = false;   // 그때 엔진도 시전하고 있었다
            bool pressed = false;  // 엔진이 시전을 알렸고 아직 준비를 시작하지 않았다
            bool refused = false;  // 쏘지 못했고 그 버튼을 아직 떼지 않았다. 뗄 때까지 다시 해 보지 않는다
            // 누르거나 준비하는 동안만 뜻이 있다.
            std::uint8_t slot = 0;
            bool dualCast = false;
            std::uint64_t generation = 0;
            std::optional<Core::ApprovedGemCast> gem;  // 그때의 젬. 쏠 때까지 바뀌면 쏘지 않는다.
        };

        Core::CommandQueue* g_queue = nullptr;
        Core::StatEngine* g_statEngine = nullptr;
        Core::SkillSystem* g_skillSystem = nullptr;
        const Core::DataPack* g_dataPack = nullptr;
        const Core::Config* g_config = nullptr;

        std::array<ProxySlotBinding, Core::kSkillSlotCount> g_bindings{};
        std::mutex g_authMutex;
        std::unordered_map<const RE::MagicCaster*, PendingCastAuth> g_pendingAuthByCaster;
        std::array<HandShot, 3> g_shots;
        double g_unpausedClockSec = 0.0;
        std::atomic<std::uint64_t> g_handCastCount{ 0 };
        std::atomic<std::uint64_t> g_dualCastCount{ 0 };
        std::atomic<std::uint64_t> g_guardActivationCount{ 0 };
        std::array<std::atomic<std::uint64_t>, Core::kSkillSlotCount> g_powerUses{}, g_slotCasts{}, g_castInstances{};
        std::atomic<std::uint64_t> g_dllMagickaChargeCount{ 0 };
        std::atomic<double> g_lastDllMagickaCharge{ 0.0 };
        std::atomic<std::uint8_t> g_lastDllMagickaChargeSlot{ 0 };
        bool g_hooksInstalled = false;
        double g_lastSyncedGuardArmour = 0.0;
        std::uint64_t g_lastSyncedSnapVersion = 0;
        bool g_lastSyncedTestIronWard = false;

        std::uint64_t NowMs() noexcept
        {
            return static_cast<std::uint64_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count());
        }

        std::string ResolveGemDisplayName(std::string_view gemId, std::string_view fallbackName)
        {
            // C-25: 하드코딩 대신 lang/*.json(UiBridge) 우선 조회, 없으면 DataPack 이름/ID 폴백
            const std::string localized = UiBridge::GetGemDisplayName(gemId);
            if (!localized.empty() && localized != gemId) {
                return localized;
            }
            if (!fallbackName.empty()) {
                return std::string(fallbackName);
            }
            return std::string(gemId);
        }

        // 주어진 MagicItem이 우리 18개 대리 레코드 중 하나인지 판별
        bool MatchProxyForm(const RE::MagicItem* item, std::uint8_t& outSlot, bool& outIsPower) noexcept
        {
            if (!item) return false;
            for (std::size_t i = 0; i < Core::kSkillSlotCount; ++i) {
                if (g_bindings[i].proxySpell == item) {
                    outSlot = static_cast<std::uint8_t>(i);
                    outIsPower = false;
                    return true;
                }
                if (g_bindings[i].proxyPower == item) {
                    outSlot = static_cast<std::uint8_t>(i);
                    outIsPower = true;
                    return true;
                }
            }
            return false;
        }

        bool IsPlayerCaster(RE::MagicCaster* caster) noexcept
        {
            if (!caster) return false;
            auto* player = RE::PlayerCharacter::GetSingleton();
            return player && caster->GetCasterAsActor() == player;
        }

        // TriggeredSpellCast::castHands. 파워나 다른 자리의 시전은 0이다.
        std::uint8_t HandBits(const RE::MagicCaster* caster, bool dualCast)
        {
            if (dualCast) return 3;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return 0;
            if (caster == player->GetMagicCaster(RE::MagicSystem::CastingSource::kLeftHand)) return 1;
            return caster == player->GetMagicCaster(RE::MagicSystem::CastingSource::kRightHand) ? 2 : 0;
        }

        // 누른 순간의 젬이 아직 그 칸에 있고 계산도 그 젬의 것인가(세대 1).
        bool StillEquipped(std::uint8_t slotIdx, const Core::ApprovedGemCast& approved)
        {
            const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            if (!snap || snap->gemGeneration != 1 || SaveLoad::WorldGemGeneration() != 1 ||
                slotIdx >= snap->slotStats.size() || MapDeviceRuntime::IsDeathEscapeInFlight()) return false;
            const auto state = SaveLoad::GetStateCopy();
            if (slotIdx >= state.slots.size()) return false;
            const auto& saved = state.slots[slotIdx];
            const auto& computed = snap->slotStats[slotIdx];
            return saved.occupied && approved.Matches(saved.gem.instanceId, saved.gem.gemId, computed.gemInstanceId, computed.gemId);
        }

        // 이 칸의 주문이 겨눠야 하는 것을 겨누고 있는가. 알릴 까닭이 있으면 refusal에 적는다.
        bool HasTarget(const Core::StatSnapshot& snap, const Core::SkillSlot& saved, std::uint8_t slotIdx,
            const RE::NiPoint3& origin, const RE::NiPoint3& dir, std::string& refusal)
        {
            if (snap.gemGeneration == 1 && Core::IsElementalField(saved.gem.gemId) &&
                (!std::isfinite(origin.x + origin.y + origin.z) || !std::isfinite(dir.x + dir.y + dir.z) ||
                    !ElementalFieldRuntime::CanHandCast(snap, slotIdx, saved, origin, dir))) return false;
            // 돌발은 터뜨릴 대상이 있어야 쓸 수 있다.
            if (slotIdx < snap.slotStats.size() && snap.slotStats[slotIdx].ailmentBlast && !ProjectileRuntime::HasBlastTarget(origin, dir)) {
                refusal = "동결·감전·점화된 적이나 서리 구체를 겨눠야 합니다.";
                return false;
            }
            return true;
        }

        void MaybeQueueCooldownNotice(std::uint64_t generation, std::uint8_t slotIdx, std::string msg)
        {
            // 메뉴 질의(MagicMenu/FavoritesMenu 등) 중에는 토스트 완전 억제 + 슬롯별 1초 스로틀
            auto* ui = RE::UI::GetSingleton();
            if (!ui || ui->GameIsPaused() || !g_queue) {
                return;
            }
            const auto now = NowMs();
            const auto prev = g_bindings[slotIdx].lastToastMs.load(std::memory_order_relaxed);
            if (now < prev + 1000ULL) {
                return;
            }
            g_bindings[slotIdx].lastToastMs.store(now, std::memory_order_relaxed);
            SKSE::log::info("ProxySpellRuntime: slot {} not cast: {}", slotIdx + 1, msg);
            g_queue->EnqueueForGeneration(generation, [m = std::move(msg)]() {
                RE::SendHUDMessage::ShowHUDMessage(m.c_str());
            });
        }

        void SyncGuardArmourToLayer2(double bonusArmour)
        {
            if (std::abs(bonusArmour - g_lastSyncedGuardArmour) < 1e-4) {
                return;
            }
            g_lastSyncedGuardArmour = bonusArmour;
            if (g_statEngine) {
                g_statEngine->UpdateLayer2([bonusArmour](Core::Layer2Input& l2) {
                    l2.moltenShellBonusArmour = bonusArmour;
                });
            }
        }

        double ReadDualCastMagickaMultiplier(bool dualCast)
        {
            if (!dualCast) return 1.0;
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* value = settings ? settings->GetSetting("fMagicDualCastingCostMult") : nullptr;
            return value && value->GetType() == RE::Setting::Type::kFloat ? value->GetFloat() : 1.0;
        }

        // 시험 진단용 시전 추적. AutoTest가 켜고 끈다(일반 플레이에서는 꺼져 있어 기록하지 않음).
        std::atomic<bool> g_castTrace{ false };

        struct CheckCastHook
        {
            static constexpr std::size_t kIndex = 0x0A;

            static bool Thunk(
                RE::MagicCaster* caster,
                RE::MagicItem* spell,
                bool dualCast,
                float* alchStrength,
                RE::MagicSystem::CannotCastReason* reason,
                bool useBaseValueForCost)
            {
                const bool result = Decide(caster, spell, dualCast, alchStrength, reason, useBaseValueForCost);
                if (g_castTrace.load(std::memory_order_relaxed) && IsPlayerCaster(caster)) {
                    SKSE::log::info("ProxySpellRuntime trace: CheckCast spell=0x{:08X} dual={} result={} reason={}",
                        spell ? spell->GetFormID() : 0u, dualCast, result,
                        reason ? static_cast<std::uint32_t>(*reason) : 0xFFFFFFFFu);
                }
                return result;
            }

            static bool Decide(
                RE::MagicCaster* caster,
                RE::MagicItem* spell,
                bool dualCast,
                float* alchStrength,
                RE::MagicSystem::CannotCastReason* reason,
                bool useBaseValueForCost)
            {
                const auto generation = g_queue ? g_queue->CurrentGeneration() : 0;
                const bool origOk = original(caster, spell, dualCast, alchStrength, reason, useBaseValueForCost);
                if (!origOk || MapDeviceRuntime::IsUninstallCleanupActive() || !IsPlayerCaster(caster)) {
                    return origOk;
                }

                std::uint8_t slotIdx = 0;
                bool isPower = false;
                if (spell && spell == TotemWorld::Power()) {
                    auto* ui = RE::UI::GetSingleton();
                    if (ui && ui->GameIsPaused()) return origOk;
                    const bool ready = TotemRuntime::CanPlace();
                    std::scoped_lock lk(g_authMutex);
                    if (!ready || !g_queue || generation != g_queue->CurrentGeneration()) {
                        g_pendingAuthByCaster.erase(caster);
                        if (reason) *reason = RE::MagicSystem::CannotCastReason::kPowerUsed;
                        return false;
                    }
                    g_pendingAuthByCaster[caster] = PendingCastAuth{0, Core::PowerKind::None, false, NowMs(), generation, true};
                    return true;
                }
                if (!MatchProxyForm(spell, slotIdx, isPower)) {
                    return NativeSpellRuntime::OnNativeCheckCast(caster, spell, dualCast, reason);
                }

                if (!g_statEngine || !g_skillSystem || !g_config) {
                    return origOk;
                }
                const auto snap = g_statEngine->GetSnapshot();
                if (!snap) {
                    return origOk;
                }
                const auto& slotStat = snap->slotStats[slotIdx];
                const auto gemGeneration = SaveLoad::WorldGemGeneration();
                if (snap->gemGeneration != gemGeneration) {
                    if (reason) *reason = RE::MagicSystem::CannotCastReason::kPowerUsed;
                    return false;
                }
                const bool testIronWard = gemGeneration == 1 && isPower && BuffRuntime::AllowsTestUnready() &&
                    BuffRuntime::GetBuffViews()[slotIdx].gemId == BuffRuntime::kIronWardGemId;
                const auto power = !isPower ? Core::PowerKind::None : testIronWard ? Core::PowerKind::IronWard :
                    gemGeneration == 1 ? Core::PowerKindOf(slotStat.gemId) : Core::PowerKind::Guard;
                if (gemGeneration != 0 && !testIronWard) {
                    const auto use = Core::GemForms::ClassifyUse(gemGeneration, slotStat.gemId);
                    if (!use.execute || (isPower ? power == Core::PowerKind::None :
                            !ProjectileRuntime::HasSpellDelivery(gemGeneration, slotStat.gemId))) {
                        if (reason) *reason = RE::MagicSystem::CannotCastReason::kPowerUsed;
                        MaybeQueueCooldownNotice(generation, slotIdx, use.execute
                            ? "이 젬의 실행기가 연결되지 않았습니다."
                            : std::string(Core::GemForms::UseReasonText(use.reason)));
                        return false;
                    }
                }
                const bool slotActive = isPower
                    ? g_bindings[slotIdx].isPowerActive.load(std::memory_order_acquire)
                    : g_bindings[slotIdx].isSpellActive.load(std::memory_order_acquire);
                if (!slotActive || (!testIronWard && slotStat.gemId.empty())) {
                    if (reason) *reason = RE::MagicSystem::CannotCastReason::kPowerUsed;
                    return false;
                }

                // 요구치 미달 차단
                if (g_config->enforceGemRequirements && !slotStat.requirementMet) {
                    if (reason) *reason = RE::MagicSystem::CannotCastReason::kPowerUsed;
                    MaybeQueueCooldownNotice(generation, slotIdx, POE_MOD_TITLE ": 스킬 젬 요구치를 충족하지 못했습니다.");
                    return false;
                }

                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* av = player ? player->AsActorValueOwner() : nullptr;

                if (power == Core::PowerKind::IronWard) {
                    if (!BuffRuntime::CanReleaseIronWard(slotIdx)) {
                        if (reason) *reason = RE::MagicSystem::CannotCastReason::kPowerUsed;
                        MaybeQueueCooldownNotice(generation, slotIdx, POE_MOD_TITLE ": 철의 수호에 방출할 피해가 없습니다.");
                        return false;
                    }
                } else if (power == Core::PowerKind::Guard) {
                    const auto gs = g_skillSystem->GuardSnapshot();
                    if (gs.active) {
                        if (reason) *reason = RE::MagicSystem::CannotCastReason::kPowerUsed;
                        MaybeQueueCooldownNotice(generation, slotIdx, POE_MOD_TITLE ": 용암 방패가 이미 활성 중입니다.");
                        return false;
                    }
                    if (gs.cooldownRemainingSec > 0.0) {
                        if (reason) *reason = RE::MagicSystem::CannotCastReason::kPowerUsed;
                        MaybeQueueCooldownNotice(generation, slotIdx,
                            std::format(POE_MOD_TITLE ": 용암 방패 재사용 대기 ({:.1f}초)", gs.cooldownRemainingSec));
                        return false;
                    }
                } else {
                    const double remCd = g_skillSystem->RemainingCooldown(slotStat.gemInstanceId);
                    if (remCd > 0.0 && !CanBypass(power, *snap, slotIdx)) {
                        if (reason) *reason = RE::MagicSystem::CannotCastReason::kPowerUsed;
                        MaybeQueueCooldownNotice(generation, slotIdx,
                            std::format(POE_MOD_TITLE ": 스킬 재사용 대기 ({:.1f}초)", remCd));
                        return false;
                    }
                    auto why = CheckPower(power, slotIdx, *snap);
                    if (!why.empty()) {
                        if (reason) *reason = RE::MagicSystem::CannotCastReason::kPowerUsed;
                        MaybeQueueCooldownNotice(generation, slotIdx, std::move(why));
                        return false;
                    }
                }

                if (av && (!isPower || PayOnce(power, slotStat))) {
                    const double maxHp = av->GetPermanentActorValue(RE::ActorValue::kHealth);
                    const double baseMaxMag = CombatHooks::GetBaseSkyrimMaxMagicka(player);
                    const auto costs = Core::ComputeSkillResourceCost(slotStat, *snap, baseMaxMag, maxHp,
                        ReadDualCastMagickaMultiplier(dualCast && !isPower));
                    if (!costs.CanPayHealth(av->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(*snap, player))) {
                        if (reason) *reason = RE::MagicSystem::CannotCastReason::kMagicka;
                        MaybeQueueCooldownNotice(generation, slotIdx, POE_MOD_TITLE ": 생명력이 부족합니다.");
                        return false;
                    }
                    if (!costs.CanPayMagicka(CombatHooks::SpendableMagicka(*av))) {
                        if (reason) *reason = RE::MagicSystem::CannotCastReason::kMagicka;
                        MaybeQueueCooldownNotice(generation, slotIdx, POE_MOD_TITLE ": 매지카가 부족합니다.");
                        return false;
                    }
                }

                // 결정 90 + 검수 M2 + C-24: 메뉴 일시정지 질의에서는 승인을 기록하지 않고, 실제 게임 중 캐스터별 승인·이중시전 여부 기록
                auto* ui = RE::UI::GetSingleton();
                if (!ui || !ui->GameIsPaused()) {
                    std::scoped_lock lk(g_authMutex);
                    if (g_queue && generation == g_queue->CurrentGeneration() &&
                        !MapDeviceRuntime::IsUninstallCleanupActive()) {
                        PendingCastAuth auth{ slotIdx, power, dualCast, NowMs(), generation };
                        if (gemGeneration == 1 && !testIronWard)
                            auth.gem = Core::ApprovedGemCast{ slotStat.gemInstanceId, power };
                        g_pendingAuthByCaster[caster] = auth;
                    }
                }
                return true;
            }

            static inline REL::Relocation<decltype(Thunk)> original;
        };

        struct SpellCastHook
        {
            static constexpr std::size_t kIndex = 0x09;

            static void Thunk(RE::MagicCaster* caster, bool doCast, std::uint32_t arg2, RE::MagicItem* spell)
            {
                const auto generation = g_queue ? g_queue->CurrentGeneration() : 0;
                // 검수: original() 내부에서 kDualCasting 플래그가 지워질 수 있으므로 호출 전 상태를 보존한다.
                const bool wasDualCasting = caster && caster->GetIsDualCasting();
                NativeSpellRuntime::HandCast handCast(doCast && g_queue && IsPlayerCaster(caster) ? caster : nullptr,
                    spell, wasDualCasting, generation);
                original(caster, doCast, arg2, spell);
                handCast.released = true;
                if (g_castTrace.load(std::memory_order_relaxed) && IsPlayerCaster(caster)) {
                    SKSE::log::info("ProxySpellRuntime trace: SpellCast spell=0x{:08X} doCast={} arg2={}",
                        spell ? spell->GetFormID() : 0u, doCast, arg2);
                }
                if (!doCast || !g_queue || MapDeviceRuntime::IsUninstallCleanupActive() || !IsPlayerCaster(caster)) {
                    return;
                }

                std::uint8_t slotIdx = 0;
                const bool placement = spell && spell == TotemWorld::Power();
                bool isPower = placement;
                if (!placement && !MatchProxyForm(spell, slotIdx, isPower)) {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (player && spell && spell->GetSpellType() == RE::MagicSystem::SpellType::kSpell &&
                        (caster == player->GetMagicCaster(RE::MagicSystem::CastingSource::kLeftHand) ||
                         caster == player->GetMagicCaster(RE::MagicSystem::CastingSource::kRightHand))) {
                        const bool manual = !NativeSpellRuntime::IsInNativeAugmentLaunch();
                        PassiveRuntime::RecordSpell(std::to_string(spell->GetFormID()), generation,
                            spell->GetChargeTime() > 0.0f && manual);
                        if (manual && generation == CombatHooks::CombatGeneration())
                            DaggerSkillRuntime::OnOtherSkill(generation);
                    }
                    if (generation == g_queue->CurrentGeneration())
                        NativeSpellRuntime::OnNativeSpellCast(caster, spell, wasDualCasting);
                    return;
                }
                if (isPower) {
                    // 재사용 대기는 젬이 정한다. 엔진의 하급 파워 대기 3초를 두면 거절된 뒤에도 다음 누름이 말없이 무시된다.
                    static const REL::Relocation<void(RE::Actor*, RE::MagicItem*)> removeCooldown{ REL::ID(Addresses::kAeRemovePowerCooldownId) };
                    removeCooldown(RE::PlayerCharacter::GetSingleton(), spell);
                }

                // 결정 90 + 검수 M2 + C-24: 동일 캐스터의 CheckCast 통과 승인·이중시전 소비(최대 30초 차징 유지 허용)
                constexpr std::uint64_t kMaxChargeHoldMs = 30000ULL;
                bool authorized = false;
                std::optional<Core::ApprovedGemCast> approved;
                auto power = Core::PowerKind::None;
                bool dualCast = false;
                {
                    std::scoped_lock lk(g_authMutex);
                    const auto it = g_pendingAuthByCaster.find(caster);
                    if (it != g_pendingAuthByCaster.end() && it->second.generation == generation) {
                        const auto now = NowMs();
                        if (it->second.placement == placement && it->second.slotIdx == slotIdx &&
                            (placement || (it->second.power != Core::PowerKind::None) == isPower) &&
                            now <= it->second.timestampMs + kMaxChargeHoldMs) {
                            authorized = true;
                            power = it->second.power;
                            dualCast = it->second.dualCast;
                            approved = it->second.gem;
                        }
                        g_pendingAuthByCaster.erase(it);
                    }
                }
                if (g_castTrace.load(std::memory_order_relaxed)) {
                    SKSE::log::info("ProxySpellRuntime trace: SpellCast slot={} power={} authorized={}", slotIdx + 1, isPower, authorized);
                }
                if (!authorized) {
                    return;
                }

                // 손 주문은 Tick이 누른 순간부터 준비하고 쏜다(결정 590). 엔진은 누르고 0.5초쯤 지나 여기에 온다.
                // 그래서 누른 것을 Tick이 볼 수 없는 시전(다른 모드의 바로 시전, 시험)만 여기서 시작한다.
                if (!isPower) {
                    std::scoped_lock lk(g_authMutex);
                    auto& shot = g_shots[HandBits(caster, false)];
                    if (g_castTrace.load(std::memory_order_relaxed)) shot.clock = {};  // 바로 시전하는 시험은 간격을 건너뛴다
                    if (!shot.refused && shot.clock.Ready(g_unpausedClockSec)) {
                        shot.pressed = true;
                        shot.slot = slotIdx;
                        shot.dualCast = dualCast;
                        shot.generation = generation;
                        shot.gem = approved;
                    }
                    return;
                }

                // C-24: 누른 순간의 조준 원점과 방향을 캡처해 주 갱신 이연 실행으로 전달
                RE::NiPoint3 capturedOrigin{};
                RE::NiPoint3 capturedDir{};
                bool hasAim = false;
                if (auto* pl = RE::PlayerCharacter::GetSingleton()) {
                    ProjectileRuntime::ComputePlayerAim(pl, capturedOrigin, capturedDir);
                    hasAim = true;
                }

                g_queue->EnqueueForGeneration(generation, [slotIdx, power, capturedOrigin, capturedDir, hasAim, placement, approved]() {
                    if (approved && !StillEquipped(slotIdx, *approved)) return;
                    if (placement) {
                        if (hasAim) TotemRuntime::BeginPlacement(capturedOrigin, capturedDir);
                    } else if (power == Core::PowerKind::IronWard) {
                        (void)BuffRuntime::ReleaseIronWard(slotIdx);
                    } else if (power == Core::PowerKind::Guard) {
                        (void)ProxySpellRuntime::ExecuteGuardPowerSlot(slotIdx);
                    } else if (power != Core::PowerKind::None) {
                        (void)ProxySpellRuntime::ExecuteSkillPowerSlot(slotIdx, capturedOrigin, capturedDir);
                    }
                });
            }

            static inline REL::Relocation<decltype(Thunk)> original;
        };

        template <class Base, class Result, class... Args>
        auto MemberFnToThunk(Result (Base::*)(Args...)) -> Result (*)(Base*, Args...);
        static_assert(std::is_same_v<decltype(&CheckCastHook::Thunk), decltype(MemberFnToThunk(&RE::MagicCaster::CheckCast))>);
        static_assert(std::is_same_v<decltype(&SpellCastHook::Thunk), decltype(MemberFnToThunk(&RE::MagicCaster::SpellCast))>);
    }

    // 대리 주문·파워에는 효과가 하나 있어야 한다. 2026-11-25까지의 ESP는 효과 항목(EFID)에 데이터(EFIT)가 없어 엔진이 그 효과를
    // 버렸고, 그래서 MagicItem::GetCostliestEffectItem()이 null이었다(AE 1.6.1170 디컴파일: 효과 목록이 비면 null).
    // 이 값을 확인하지 않고 읽는 다른 모드(DynamicMagicModificationFramework의 RequestCast 훅)는 손 시전 때 튕겼다.
    // ESP에 EFIT(크기·범위·지속 0)를 넣어 고쳤고, 여기서는 그것이 실제로 불러와졌는지만 확인한다.
    namespace
    {
        // 방향 C 빠른 시전(2026-11-30 검수): 플레이어가 연결한 원본 주문을 충전하는 동안만 시간 증분을 키운다.
        // SE·AE 빌드(VR 끔, CMakeLists)라 ActorMagicCaster::Update는 vtable 0x1D.
        struct CasterUpdateHook
        {
            static constexpr std::size_t kIndex = 0x1D;

            static void Thunk(RE::ActorMagicCaster* self, float delta)
            {
                original(self, NativeSpellRuntime::ScaleChargeDelta(self, delta));
            }

            static inline REL::Relocation<decltype(Thunk)> original;
        };
    }

    void ProxySpellRuntime::SetCastTraceForTest(bool enabled)
    {
        g_castTrace.store(enabled, std::memory_order_relaxed);
        if (enabled) {
            std::scoped_lock lk(g_authMutex);
            g_shots = {};
        }
        SKSE::log::info("ProxySpellRuntime trace: {}.", enabled ? "on" : "off");
    }

    void ProxySpellRuntime::EnsureProxyCostliestEffects()
    {
        std::size_t missing = 0;
        for (std::size_t i = 0; i < Core::kSkillSlotCount; ++i) {
            for (auto* spell : { g_bindings[i].proxySpell, g_bindings[i].proxyPower }) {
                if (spell && !spell->GetCostliestEffectItem()) {
                    ++missing;
                }
            }
        }
        if (missing > 0) {
            SKSE::log::warn("ProxySpellRuntime: {} proxy spells/powers have no costliest effect (old ESP without EFIT?); "
                "mods that read it without a null check (e.g. DynamicMagicModificationFramework) may crash on hand casts.", missing);
        } else {
            SKSE::log::info("ProxySpellRuntime: every proxy spell/power has a costliest effect.");
        }
    }
    bool ProxySpellRuntime::Install(
        Core::CommandQueue* queue,
        Core::StatEngine* statEngine,
        Core::SkillSystem* skillSystem,
        const Core::DataPack* dataPack,
        const Core::Config* config)
    {
        g_queue = queue;
        g_statEngine = statEngine;
        g_skillSystem = skillSystem;
        FieldSpellRuntime::BindCosts(skillSystem);
        g_dataPack = dataPack;
        g_config = config;

        for (std::size_t i = 0; i < Core::kSkillSlotCount; ++i) {
            g_bindings[i].proxySpell = FormIds::Lookup<RE::SpellItem>(FormIds::kProxySpells[i]);
            g_bindings[i].proxyPower = FormIds::Lookup<RE::SpellItem>(FormIds::kProxyPowers[i]);
        }
        EnsureProxyCostliestEffects();

        if (!g_hooksInstalled) {
            REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_ActorMagicCaster[0] };
            CheckCastHook::original = vtable.write_vfunc(CheckCastHook::kIndex, CheckCastHook::Thunk);
            SpellCastHook::original = vtable.write_vfunc(SpellCastHook::kIndex, SpellCastHook::Thunk);
            CasterUpdateHook::original = vtable.write_vfunc(CasterUpdateHook::kIndex, CasterUpdateHook::Thunk);
            g_hooksInstalled = true;
            SKSE::log::info("ProxySpellRuntime: installed ActorMagicCaster CheckCast(0x0A) + SpellCast(0x09) + Update(0x1D) hooks.");
        }
        return true;
    }

    bool ProxySpellRuntime::HooksInstalled() noexcept
    {
        return g_hooksInstalled;
    }

    bool ProxySpellRuntime::UsesPowerProxy(const Core::SkillEffectDefinition& def, std::uint32_t gemGeneration) noexcept
    {
        return Core::PowerKindOf(def, gemGeneration) != Core::PowerKind::None;
    }

    void ProxySpellRuntime::SyncProxySpellsFromState()
    {
        if (MapDeviceRuntime::IsUninstallCleanupActive()) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !g_dataPack || !g_config || !g_statEngine) {
            return;
        }

        const auto st = SaveLoad::GetStateCopy();
        const auto snap = g_statEngine->GetSnapshot();
        if (!snap || snap->gemGeneration != SaveLoad::WorldGemGeneration()) {
            return;
        }
        const bool gen1 = snap->gemGeneration == 1;
        const bool testIronWard = gen1 && BuffRuntime::AllowsTestUnready();
        const auto findExecutableGem = [&](const Core::SkillSlot& slot) -> const Core::SkillEffectDefinition* {
            const auto& id = slot.gem.gemId;
            if (!slot.occupied || (!Core::GemForms::AllowsExecution(snap->gemGeneration, id) &&
                !(testIronWard && id == BuffRuntime::kIronWardGemId))) {
                return nullptr;
            }
            return g_dataPack->FindGem(id, snap->gemGeneration);
        };
        const auto wantsPower = [gemGeneration = snap->gemGeneration](const Core::SkillEffectDefinition& def) {
            return ProxySpellRuntime::UsesPowerProxy(def, gemGeneration);
        };

        // 결정 91(C-25): 같은 이름의 대리 주문이 2개 이상이면 2번째부터 "[2]", "[3]" 접미사 부착
        std::unordered_map<std::string, int> spellNameCounts;
        for (std::size_t i = 0; i < Core::kSkillSlotCount; ++i) {
            const auto* def = findExecutableGem(st.slots[i]);
            if (!def) continue;
            if (def->kind == Core::GemKind::Spell || wantsPower(*def)) {
                ++spellNameCounts[def->id];
            }
        }
        std::unordered_map<std::string, int> spellNameOrdinal;

        for (std::size_t i = 0; i < Core::kSkillSlotCount; ++i) {
            auto* sp = g_bindings[i].proxySpell;
            auto* pw = g_bindings[i].proxyPower;
            const auto* def = findExecutableGem(st.slots[i]);
            const auto& sstat = snap->slotStats[i];

            const bool wantSpell = def && (def->kind == Core::GemKind::Spell);
            const bool wantPower = def && wantsPower(*def);

            if (sp) {
                if (wantSpell) {
                    const int ord = ++spellNameOrdinal[def->id];
                    std::string dispName = std::string("PoE: ") + ResolveGemDisplayName(def->id, def->name);
                    if (spellNameCounts[def->id] > 1 && ord >= 2) {
                        dispName += std::format(" [{}]", ord);
                    }
                    sp->fullName = dispName.c_str();

                    // 비용은 쏘는 순간에 ExecuteHandCastSlot이 낸다. 준비를 시작하면 엔진은 제 시전을 접으므로 비용을 맡길 수 없다.
                    sp->data.costOverride = 0;
                    sp->data.flags.set(RE::SpellItem::SpellFlag::kCostOverride);
                    const auto timing = Core::CastTimingFor(def->id, def->castTime, sstat.castSpeedMult);
                    g_bindings[i].castWindupSec.store(timing.windup, std::memory_order_release);
                    g_bindings[i].castIntervalSec.store(timing.interval, std::memory_order_release);
                    // 집중형(Concentration) 대리 주문은 엔진의 준비 시간을 쓰지 않는다. 준비와 간격은 Core::CastClock이 잰다.
                    sp->data.chargeTime = 0.0f;

                    if (!player->HasSpell(sp)) {
                        player->AddSpell(sp);
                    }
                    g_bindings[i].isSpellActive.store(true, std::memory_order_release);
                } else {
                    sp->fullName = std::format("PoE 주문 칸 {}", i + 1).c_str();
                    sp->data.costOverride = 10;
                    sp->data.chargeTime = 0.0f;
                    g_bindings[i].castIntervalSec.store(0.65, std::memory_order_release);
                    if (player->HasSpell(sp)) {
                        player->RemoveSpell(sp);
                    }
                    g_bindings[i].isSpellActive.store(false, std::memory_order_release);
                }
            }

            if (pw) {
                if (wantPower) {
                    const int ord = ++spellNameOrdinal[def->id];
                    std::string dispName = std::string("PoE: ") + ResolveGemDisplayName(def->id, def->name);
                    if (spellNameCounts[def->id] > 1 && ord >= 2) {
                        dispName += std::format(" [{}]", ord);
                    }
                    pw->fullName = dispName.c_str();
                    pw->data.costOverride = 0;
                    pw->data.flags.set(RE::SpellItem::SpellFlag::kCostOverride);
                    if (!player->HasSpell(pw)) {
                        player->AddSpell(pw);
                    }
                    g_bindings[i].isPowerActive.store(true, std::memory_order_release);
                } else {
                    pw->fullName = std::format("PoE 파워 칸 {}", i + 1).c_str();
                    pw->data.costOverride = 0;
                    if (player->HasSpell(pw)) {
                        player->RemoveSpell(pw);
                    }
                    g_bindings[i].isPowerActive.store(false, std::memory_order_release);
                }
            }
        }
    }

    bool ProxySpellRuntime::ExecuteHandCastSlot(
        std::uint8_t slotIndex,
        const RE::NiPoint3* capturedOrigin,
        const RE::NiPoint3* capturedDir,
        bool dualCast,
        std::uint8_t castHands)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (MapDeviceRuntime::IsUninstallCleanupActive() ||
            !player || player->IsDead() || !g_statEngine || !g_skillSystem || !g_dataPack || !g_config) {
            return false;
        }
        const auto st = SaveLoad::GetStateCopy();
        const auto snap = g_statEngine->GetSnapshot();
        if (!snap) return false;

        const auto gemGeneration = SaveLoad::WorldGemGeneration();
        if (snap->gemGeneration != gemGeneration || slotIndex >= st.slots.size()) return false;
        const auto& saved = st.slots[slotIndex];
        if (gemGeneration != 0) {
            const auto& id = saved.gem.gemId;
            if (!Core::GemForms::AllowsExecution(gemGeneration, id) || !ProjectileRuntime::HasSpellDelivery(gemGeneration, id)) {
                return false;
            }
            if (Core::Gen1DeliveryForContent(id) == Core::Gen1DeliveryKind::Projectile && !ProjectileRuntime::HasProjectileRoom()) {
                return false;  // 한 발도 나가지 못할 시전에 비용을 받지 않는다
            }
        }

        RE::NiPoint3 origin{}, dir{};
        if (capturedOrigin && capturedDir) {
            origin = *capturedOrigin;
            dir = *capturedDir;
        } else {
            ProjectileRuntime::ComputePlayerAim(player, origin, dir);
        }
        // TryBuildHandCastSpell은 성공 즉시 재사용 대기를 시작하고 마나를 낸다. 준비하는 동안 겨눌 것이 없어졌으면 그 전에 막는다.
        if (std::string refusal; !HasTarget(*snap, saved, slotIndex, origin, dir, refusal)) {
            if (!refusal.empty()) RE::SendHUDMessage::ShowHUDMessage(refusal.c_str());
            return false;
        }

        auto* av = player->AsActorValueOwner();
        if (!av) return false;
        const double curMag = CombatHooks::SpendableMagicka(*av);
        const double baseMaxMag = CombatHooks::GetBaseSkyrimMaxMagicka(player);
        const double curHp = av->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(*snap, player);
        const double maxHp = std::max(1.0, static_cast<double>(av->GetPermanentActorValue(RE::ActorValue::kHealth)));

        const double manaMultiplier = ReadDualCastMagickaMultiplier(dualCast);
        auto castOpt = g_skillSystem->TryBuildHandCastSpell(
            slotIndex, *snap, st.slots, curMag, baseMaxMag, *g_dataPack, *g_config, curHp, maxHp, manaMultiplier);
        if (!castOpt.has_value()) {
            return false;
        }

        castOpt->castHands = castHands;
        const auto* usedSpell = g_dataPack->FindGem(castOpt->gemId, snap->gemGeneration);
        const auto castGeneration = CombatHooks::CombatGeneration();
        const bool deferRecord = Core::DeferProxySpellRecord(snap->passiveAilments.choiceRules,
            usedSpell ? usedSpell->castTime : 0.0);
        if (!deferRecord) PassiveRuntime::RecordSpell(castOpt->gemId, castGeneration);
        if (const double power = PassiveRuntime::ConsumePowerForSpell(*snap, PassiveRuntime::SpellSource::Proxy); power != 1.0)
            Core::ScaleGen1Cast(castOpt->gen1, power, 1.0);
        // C-24: 이중 시전은 매지카를 더 내는 만큼 피해 1.5배·범위 1.15배다
        if (dualCast) {
            constexpr double kDualCastDamageMult = 1.5;
            Core::DamageTypeValues multipliers;
            multipliers.fill(kDualCastDamageMult);
            Core::ScaleDamagePacket(castOpt->poeBaseHitDamage, multipliers);
            Core::ScaleDamagePacket(castOpt->targetAilmentHitDamage.basis, multipliers);
            castOpt->areaMult *= 1.15;
            // 세대 1은 피해원별 피해·반경으로 실행하므로 같은 배율을 피해원에도 곱한다.
            Core::ScaleGen1Cast(castOpt->gen1, kDualCastDamageMult, 1.15);
        }

        if (castOpt->skyrimHealthCost > 0.0) {
            const double cost = PassiveRuntime::SpendOverflow(*snap, player, castOpt->skyrimHealthCost);
            if (cost > 0.0) av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage,
                RE::ActorValue::kHealth, -static_cast<float>(cost));
        }
        if (castOpt->skyrimMagickaCost > 0.0) {
            const float charged = static_cast<float>(castOpt->skyrimMagickaCost);
            CombatHooks::SpendMagicka(*av, castOpt->skyrimMagickaCost);
            g_lastDllMagickaCharge.store(static_cast<double>(charged), std::memory_order_relaxed);
            g_lastDllMagickaChargeSlot.store(slotIndex, std::memory_order_relaxed);
            g_dllMagickaChargeCount.fetch_add(1, std::memory_order_release);
        }

        if (gemGeneration == 1) FieldSpellRuntime::Empower(*castOpt, snap->slotStats[slotIndex]);
        if (ProjectileRuntime::LaunchSpellDelivery(*castOpt, origin, dir)) {
            if (deferRecord) PassiveRuntime::RecordSpell(castOpt->gemId, castGeneration, true);
            if (snap->gemGeneration == 1 && (!usedSpell || !usedSpell->skillTypes.contains("DoesNotBreakStealth")))
                DaggerSkillRuntime::OnOtherSkill(castGeneration);
            if (SaveLoad::IsTestSessionOpen() && slotIndex < g_slotCasts.size()) {
                g_castInstances[slotIndex].store(saved.gem.instanceId, std::memory_order_relaxed);
                g_slotCasts[slotIndex].fetch_add(1, std::memory_order_release);
            }
            g_handCastCount.fetch_add(1, std::memory_order_relaxed);
            if (dualCast) g_dualCastCount.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        return false;
    }

    bool ProxySpellRuntime::ExecuteGuardPowerSlot(std::uint8_t slotIndex)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (MapDeviceRuntime::IsUninstallCleanupActive() ||
            !player || player->IsDead() || !g_statEngine || !g_skillSystem || !g_dataPack || !g_config) {
            return false;
        }
        const auto st = SaveLoad::GetStateCopy();
        const auto snap = g_statEngine->GetSnapshot();
        if (!snap) return false;

        const auto gemGeneration = SaveLoad::WorldGemGeneration();
        if (snap->gemGeneration != gemGeneration) return false;
        if (gemGeneration != 0 && (slotIndex >= st.slots.size() ||
            !Core::GemForms::AllowsExecution(gemGeneration, st.slots[slotIndex].gem.gemId))) {
            return false;
        }

        auto* av = player->AsActorValueOwner();
        if (!av) return false;
        const double curMag = CombatHooks::SpendableMagicka(*av);
        const double baseMaxMag = CombatHooks::GetBaseSkyrimMaxMagicka(player);
        const double curHp = av->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(*snap, player);
        const double maxHp = std::max(1.0, static_cast<double>(av->GetPermanentActorValue(RE::ActorValue::kHealth)));
        const double baseMaxHp = std::max(50.0, maxHp - st.appliedHealthDelta);

        const auto act = g_skillSystem->TryActivateMoltenShell(
            slotIndex, *snap, st.slots, curMag, baseMaxMag, baseMaxHp, *g_dataPack, *g_config, curHp, maxHp);
        if (!act.ok) {
            return false;
        }

        if (act.skyrimHealthCost > 0.0) {
            const double cost = PassiveRuntime::SpendOverflow(*snap, player, act.skyrimHealthCost);
            if (cost > 0.0) av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage,
                RE::ActorValue::kHealth, -static_cast<float>(cost));
        }
        if (act.skyrimMagickaCost > 0.0) {
            CombatHooks::SpendMagicka(*av, act.skyrimMagickaCost);
        }

        SyncGuardArmourToLayer2(act.bonusFlatArmour);
        SkillExecution::SpawnHarmlessVfx(player->GetPosition(), FormIds::kVfxFireBurst);
        g_guardActivationCount.fetch_add(1, std::memory_order_relaxed);
        return true;
    }

    std::optional<std::uint8_t> ProxySpellRuntime::PowerSlotOf(const RE::TESForm* power) noexcept
    {
        for (std::size_t i = 0; power && i < g_bindings.size(); ++i)
            if (g_bindings[i].proxyPower == power) return static_cast<std::uint8_t>(i);
        return std::nullopt;
    }

    std::string ProxySpellRuntime::GemName(std::string_view gemId)
    {
        const auto* def = g_dataPack ? g_dataPack->FindGem(std::string(gemId), SaveLoad::WorldGemGeneration()) : nullptr;
        return ResolveGemDisplayName(gemId, def ? std::string_view(def->name) : gemId);
    }

    bool ProxySpellRuntime::UsePowerSlot(std::uint8_t slotIndex)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        if (!player || !snap || slotIndex >= snap->slotStats.size()) return false;
        const auto kind = Core::PowerKindOf(snap->slotStats[slotIndex].gemId);
        if (kind == Core::PowerKind::None) return false;
        if (kind == Core::PowerKind::IronWard) return BuffRuntime::ReleaseIronWard(slotIndex);
        const auto& stats = snap->slotStats[slotIndex];
        // 재사용 대기가 남았으면 남은 시간을 알리는 쪽이 먼저다.
        if (g_skillSystem && g_skillSystem->RemainingCooldown(stats.gemInstanceId) <= 0.0) {
            if (const auto why = CheckPower(kind, slotIndex, *snap); !why.empty()) {
                RE::SendHUDMessage::ShowHUDMessage(why.c_str());
                return false;
            }
        }
        RE::NiPoint3 origin{}, dir{};
        ProjectileRuntime::ComputePlayerAim(player, origin, dir);
        return ExecuteSkillPowerSlot(slotIndex, origin, dir);
    }

    bool ProxySpellRuntime::ExecuteSkillPowerSlot(std::uint8_t slotIndex, const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* av = player ? player->AsActorValueOwner() : nullptr;
        const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        if (!av || player->IsDead() || !snap || !g_skillSystem || slotIndex >= snap->slotStats.size() ||
            snap->gemGeneration != 1 || SaveLoad::WorldGemGeneration() != 1 || MapDeviceRuntime::IsUninstallCleanupActive()) return false;
        const auto& stats = snap->slotStats[slotIndex];
        const auto kind = Core::PowerKindOf(stats.gemId);
        if (kind == Core::PowerKind::None || !Core::GemForms::AllowsExecution(1, stats.gemId)) return false;
        const auto refuse = [slotIndex](const std::string& why) {
            SKSE::log::info("ProxySpellRuntime: power in slot {} refused: {}", slotIndex + 1, why);
            RE::SendHUDMessage::ShowHUDMessage(why.c_str());
            return false;
        };

        // 확인한 뒤 실행까지 사이에 자원이 줄었을 수 있어 여기서 다시 본다.
        if (g_config && g_config->enforceGemRequirements && !stats.requirementMet)
            return refuse(POE_MOD_TITLE ": 스킬 젬 요구치를 충족하지 못했습니다.");
        const double left = g_skillSystem->RemainingCooldown(stats.gemInstanceId);
        const bool bypass = left > 0.0 && CanBypass(kind, *snap, slotIndex);
        if (left > 0.0 && !bypass)
            return refuse(std::format(POE_MOD_TITLE ": 스킬 재사용 대기 ({:.1f}초)", left));
        Core::SkillResourceCost cost;
        const bool pay = PayOnce(kind, stats);
        if (pay) {
            cost = Core::ComputeSkillResourceCost(stats, *snap, CombatHooks::GetBaseSkyrimMaxMagicka(player),
                av->GetPermanentActorValue(RE::ActorValue::kHealth));
            if (!cost.CanPayHealth(av->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(*snap, player)))
                return refuse(POE_MOD_TITLE ": 생명력이 부족합니다.");
            if (!cost.CanPayMagicka(CombatHooks::SpendableMagicka(*av))) return refuse(POE_MOD_TITLE ": 매지카가 부족합니다.");
        }
        const auto generation = CombatHooks::CombatGeneration();
        const auto why = UsePower(kind, slotIndex, *snap, bypass, aimOrigin, aimDir);
        if (!why.empty()) return refuse(why);
        if (cost.health > 0.0) {
            const double owed = PassiveRuntime::SpendOverflow(*snap, player, cost.health);
            if (owed > 0.0) av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, -static_cast<float>(owed));
        }
        if (cost.magicka > 0.0)
            CombatHooks::SpendMagicka(*av, cost.magicka);
        const auto* action = g_dataPack ? g_dataPack->FindGem(stats.gemId, 1) : nullptr;
        if (kind != Core::PowerKind::Dagger && !Core::IsMarkPower(kind) && kind != Core::PowerKind::Recovery &&
            (!action || !action->skillTypes.contains("DoesNotBreakStealth"))) DaggerSkillRuntime::OnOtherSkill(generation);
        // Convalescence starts recovery at the end of its effect. Forge Hammer starts it on recall.
        if (kind != Core::PowerKind::Recovery && stats.gemId != "gem.ForgeHammer" && (pay || (kind != Core::PowerKind::Crush && kind != Core::PowerKind::Dagger))) {
            const double seconds = kind == Core::PowerKind::Barrage ?
                BowExpansionRuntime::BarrageCooldown(stats.cooldownSec) : stats.cooldownSec;
            g_skillSystem->StartCooldown(stats.gemInstanceId, seconds);
        }
        if (SaveLoad::IsTestSessionOpen()) g_powerUses[slotIndex].fetch_add(1, std::memory_order_relaxed);
        return true;
    }

    namespace
    {
        // 이 칸의 주문을 left초 뒤에 쏠 수 있는가. 쏠 수 없고 알릴 까닭이 있으면 refusal에 적는다.
        bool CanShoot(RE::PlayerCharacter& player, const Core::StatSnapshot& snap, std::uint8_t slotIdx, bool dualCast, double left,
            std::string& refusal)
        {
            const auto gemGeneration = SaveLoad::WorldGemGeneration();
            if (snap.gemGeneration != gemGeneration || !g_bindings[slotIdx].isSpellActive.load(std::memory_order_acquire)) return false;
            const auto& stats = snap.slotStats[slotIdx];
            if (stats.gemId.empty()) return false;
            if (gemGeneration != 0 && (!Core::GemForms::ClassifyUse(gemGeneration, stats.gemId).execute ||
                !ProjectileRuntime::HasSpellDelivery(gemGeneration, stats.gemId))) return false;
            if (g_config->enforceGemRequirements && !stats.requirementMet) {
                refusal = POE_MOD_TITLE ": 스킬 젬 요구치를 충족하지 못했습니다.";
                return false;
            }
            if (const double cooldown = g_skillSystem->RemainingCooldown(stats.gemInstanceId); cooldown > std::max(0.0, left)) {
                refusal = std::format(POE_MOD_TITLE ": 스킬 재사용 대기 ({:.1f}초)", cooldown);
                return false;
            }
            auto* av = player.AsActorValueOwner();
            if (!av) return false;
            const auto cost = Core::ComputeSkillResourceCost(stats, snap, CombatHooks::GetBaseSkyrimMaxMagicka(&player),
                av->GetPermanentActorValue(RE::ActorValue::kHealth), ReadDualCastMagickaMultiplier(dualCast));
            if (!cost.CanPayHealth(av->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(snap, &player))) {
                refusal = POE_MOD_TITLE ": 생명력이 부족합니다.";
                return false;
            }
            if (!cost.CanPayMagicka(CombatHooks::SpendableMagicka(*av))) {
                refusal = POE_MOD_TITLE ": 매지카가 부족합니다.";
                return false;
            }
            return true;
        }

        // 누른 손이 비틀거리거나, 무기를 넣거나, 다른 주문을 들었다.
        bool Broken(const RE::PlayerCharacter& player, std::size_t hand, const HandShot& shot)
        {
            if (shot.generation != g_queue->CurrentGeneration() || player.IsStaggering()) return true;
            if (hand == kOtherHand) return false;
            const auto* state = player.AsActorState();
            if (!state || !state->IsWeaponDrawn()) return true;
            // 모아 쓰는 시전은 두 손이 모두 그 주문을 들고 있어야 한다.
            const auto holds = [&](bool left) { return player.GetEquippedObject(left) == g_bindings[shot.slot].proxySpell; };
            return shot.dualCast ? !holds(true) || !holds(false) : !holds(hand == kLeftHand);
        }

        struct Press
        {
            std::optional<std::uint8_t> slot;  // 이 손으로 누르고 있는 우리 주문의 칸
            bool engine = false;               // 엔진이 시전하고 있다
        };

        // 이 손으로 우리 주문을 누르고 있는가. 엔진은 누른 순간에 단계를 kNone에서 올리고 손 드는 동작이 끝나야 kCasting으로 간다.
        // 우리가 준비를 시작하며 팔을 들면 엔진은 두 손의 시전을 모두 접고 다른 손을 새로 눌러도 시전하지 않는다.
        // 그래서 누르기 시작한 뒤나 다른 손이 우리 주문을 쓰는 동안(busy)에는 버튼을 본다.
        Press PressOf(const RE::PlayerCharacter& player, const RE::MagicCaster& caster, bool left, bool test, const HandShot& before, bool busy)
        {
            if (before.refused && CycloneRuntime::AttackButtonHeld(left)) return {};
            using State = RE::MagicCaster::State;
            const auto slotOf = [](const RE::TESForm* spell) -> std::optional<std::uint8_t> {
                std::uint8_t slot = 0;
                bool isPower = false;
                if (!spell || !MatchProxyForm(spell->As<RE::MagicItem>(), slot, isPower) || isPower) return std::nullopt;
                return slot;
            };
            const auto state = caster.state.get();
            const auto* equipped = player.GetEquippedObject(left);
            Press out;
            if (test ? state == State::kCasting : state != State::kNone && state <= State::kCasting)
                out.slot = slotOf(caster.currentSpell ? caster.currentSpell : equipped);
            out.engine = out.slot.has_value();
            if (out.slot || test || !(before.held || busy) || !CycloneRuntime::AttackButtonHeld(left)) return out;
            // 게임을 멈추지 않는 메뉴를 누르는 버튼은 시전이 아니다.
            const auto* controls = RE::ControlMap::GetSingleton();
            const auto* contexts = controls ? &controls->GetRuntimeData().contextPriorityStack : nullptr;
            if (!contexts || contexts->empty() || contexts->back() != RE::UserEvents::INPUT_CONTEXT_ID::kGameplay) return out;
            const auto* body = player.AsActorState();
            if (const auto slot = slotOf(equipped); (!before.held || slot == before.slot) && body && body->IsWeaponDrawn()) out.slot = slot;
            return out;
        }

        // 두 손에 같은 주문을 들었을 때 이중 시전 퍽이 모아 쓰게 해 주는가
        bool CanDualCast(RE::PlayerCharacter& player, std::uint8_t slot)
        {
            float can = 0.0f;
            RE::BGSEntryPoint::HandleEntryPoint(RE::BGSEntryPoint::ENTRY_POINT::kCanDualCastSpell, &player, g_bindings[slot].proxySpell, &can);
            return can > 0.0f;
        }

        // 손마다 준비를 시작하고, 팔을 움직이고, 때가 되면 쏜다. 누르고 있으면 시전 시간마다 되풀이한다.
        void TickHandCasts()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* ui = RE::UI::GetSingleton();
            const auto snap = g_statEngine->GetSnapshot();
            if (!player || !snap || (ui && ui->GameIsPaused())) return;
            const auto change = [](std::size_t hand, auto&& what) {
                std::scoped_lock lk(g_authMutex);
                what(g_shots[hand], g_unpausedClockSec);
            };
            const auto armOf = [](std::size_t hand) { return hand == kLeftHand ? HandThrow::Hand::Left : HandThrow::Hand::Right; };
            const auto stop = [&](std::size_t hand) {
                change(hand, [](HandShot& live, double now) {
                    live.pressed = false;
                    live.clock.Cancel(now);
                });
                if (hand != kOtherHand) HandThrow::Drop(armOf(hand));
                CastShow::End(hand);
            };
            const auto* controls = RE::ControlMap::GetSingleton();
            if (!player->Is3DLoaded() || player->IsDead() || player->IsInKillMove() || player->IsInRagdollState() ||
                (controls && !controls->IsFightingControlsEnabled())) {
                for (const auto hand : { kRightHand, kLeftHand, kOtherHand }) {
                    change(hand, [](HandShot& live, double) { live.held = false; });
                    stop(hand);
                }
                HandThrow::Drop(HandThrow::Hand::Both);
                HandThrow::Unpose(*player);
                return;
            }

            const bool test = g_castTrace.load(std::memory_order_relaxed);
            std::array<RE::MagicCaster*, 3> casters{};
            std::array<Press, 3> presses;
            std::array<HandShot, 3> befores;
            for (const auto hand : { kRightHand, kLeftHand }) {
                casters[hand] = player->GetMagicCaster(hand == kLeftHand ?
                    RE::MagicSystem::CastingSource::kLeftHand : RE::MagicSystem::CastingSource::kRightHand);
                change(hand, [&](const HandShot& live, double) { befores[hand] = live; });
                if (casters[hand]) presses[hand] = PressOf(*player, *casters[hand], hand == kLeftHand, test, befores[hand], befores[hand].clock.Winding());
            }
            for (const auto hand : { kRightHand, kLeftHand }) {
                const auto& before = befores[hand];
                const auto other = hand == kLeftHand ? kRightHand : kLeftHand;
                if (casters[hand] && !presses[hand].slot && (presses[other].slot || befores[other].clock.Winding()))
                    presses[hand] = PressOf(*player, *casters[hand], hand == kLeftHand, test, before, true);
                const auto& press = presses[hand];
                // 엔진은 제 시전을 끝내면서 팔을 내린다. 우리 시전은 이어지므로 다시 든다.
                if (before.engine && !press.engine) {
                    HandThrow::LetGo(armOf(hand));
                    HandThrow::LetGo(HandThrow::Hand::Both);
                }
                change(hand, [&](HandShot& live, double) {
                    live.held = press.slot.has_value();
                    live.refused = live.refused && CycloneRuntime::AttackButtonHeld(hand == kLeftHand);
                    live.engine = press.engine;
                    if (press.slot && !live.pressed && !live.clock.Winding()) live.slot = *press.slot;
                });
            }
            // 비틀거리면 준비가 끊기고, 계속 누르고 있으면 몸을 가눈 뒤에 다시 준비한다.
            const bool staggering = player->IsStaggering();
            const auto& right = presses[kRightHand].slot;
            const auto& left = presses[kLeftHand].slot;
            const bool dualNow = !staggering && right && right == left &&
                (casters[kRightHand]->GetIsDualCasting() || CanDualCast(*player, *right));
            if (dualNow) {
                // 두 손을 꼭 같은 때에 누르지 않아도 쏘기 전에 모으면 이중 시전이다. 먼저 시작한 손의 준비를 잇고 오른손이 맡는다.
                bool moved = false;
                {
                    std::scoped_lock lk(g_authMutex);
                    auto& lead = g_shots[kRightHand];
                    auto& other = g_shots[kLeftHand];
                    moved = other.clock.Winding() && !lead.clock.Winding() && !lead.pressed;
                    if (moved) std::swap(lead, other);
                    if (lead.clock.Winding()) lead.dualCast = true;
                }
                // 이미 나온 냉기와 소리를 처음부터 되풀이하지 않게 어디까지 보였는지도 함께 옮긴다.
                if (moved) CastShow::Move(kLeftHand, kRightHand);
            }

            bool rightIsDual = false;
            for (const auto hand : { kRightHand, kLeftHand, kOtherHand }) {
                const bool holding = presses[hand].slot && !staggering;
                HandShot shot;
                double now = 0.0;
                const auto read = [&] { change(hand, [&](const HandShot& live, double clock) { shot = live; now = clock; }); };
                read();
                if ((shot.pressed || shot.clock.Winding()) && Broken(*player, hand, shot)) {
                    stop(hand);
                    read();
                }
                // 눌렀다 바로 놓아도 시작한 시전은 끝까지 간다.
                const bool begun = shot.pressed || shot.clock.Winding();
                const bool dualCast = begun ? shot.dualCast : dualNow;
                if ((!begun && !holding) || (hand == kLeftHand && rightIsDual)) {
                    stop(hand);
                    continue;
                }
                if (hand == kRightHand) rightIsDual = dualCast;
                const std::uint8_t slotIdx = begun ? shot.slot : *presses[hand].slot;
                const auto hands = hand != kOtherHand && dualCast ? std::uint8_t{ 3 } : static_cast<std::uint8_t>(hand);
                const auto arm = hand == kRightHand && dualCast ? HandThrow::Hand::Both : armOf(hand);
                if (arm == HandThrow::Hand::Both) HandThrow::Drop(HandThrow::Hand::Right);

                const Core::CastTiming timing{ test ? 0.0 : g_bindings[slotIdx].castWindupSec.load(std::memory_order_acquire),
                    g_bindings[slotIdx].castIntervalSec.load(std::memory_order_acquire) };
                const double next = shot.clock.NextShot(now, timing.windup);
                std::string refusal;
                bool able = CanShoot(*player, *snap, slotIdx, dualCast, next - now, refusal);
                const bool starting = shot.clock.Ready(now);
                RE::NiPoint3 origin{}, dir{};
                if (starting || shot.clock.Due(now)) ProjectileRuntime::ComputePlayerAim(player, origin, dir);
                if (able && starting) {
                    // 겨눌 것이 없으면 준비도 시작하지 않는다.
                    const auto state = SaveLoad::GetStateCopy();
                    able = slotIdx < state.slots.size() && HasTarget(*snap, state.slots[slotIdx], slotIdx, origin, dir, refusal);
                }
                if (starting && able) {
                    change(hand, [&](HandShot& live, double at) {
                        (void)live.clock.Begin(at, timing);
                        live.pressed = false;
                        if (begun) return;
                        live.slot = slotIdx;
                        live.dualCast = dualCast;
                        live.generation = g_queue->CurrentGeneration();
                        live.gem.reset();
                        if (snap->gemGeneration == 1)
                            live.gem = Core::ApprovedGemCast{ snap->slotStats[slotIdx].gemInstanceId, Core::PowerKind::None };
                    });
                    read();
                }

                // 이 시전에 쓰는 손마다 엔진의 시전을 끝낸다.
                const auto endEngineCast = [&] {
                    bool ended = false;
                    for (const auto used : { kRightHand, kLeftHand }) {
                        if (!presses[used].engine || (used != hand && !(dualCast && hand != kOtherHand))) continue;
                        casters[used]->InterruptCast(false);
                        ended = true;
                    }
                    return ended;
                };
                // 엔진의 시전 동작이 우리 팔을 덮지 않게 준비를 시작할 때 끝내고, 팔은 다음 갱신부터 든다.
                const bool settling = starting && able && !test && endEngineCast();
                // 나가지 않을 시전에는 팔을 내지르지 않는다.
                if (hand != kOtherHand && !settling) {
                    if (!able) HandThrow::Drop(arm);
                    else HandThrow::Follow(*player, arm, now, shot.clock.NextShot(now, timing.windup), shot.clock.Serial(), shot.clock.Winding());
                }
                if (able && shot.clock.Winding())
                    CastShow::Follow(*player, hand, hands, snap->slotStats[slotIdx].gemId, shot.clock.Serial(), shot.clock.Progress(now));
                else
                    CastShow::End(hand);
                const bool due = shot.clock.Due(now);
                if (!due && (able || !starting)) continue;

                CastShow::End(hand);
                if (due && able && (!shot.gem || StillEquipped(slotIdx, *shot.gem)) &&
                    ProxySpellRuntime::ExecuteHandCastSlot(slotIdx, &origin, &dir, dualCast, hands)) {
                    std::scoped_lock lk(g_authMutex);
                    g_shots[hand].clock.Released();
                    // 모아 쓴 시전은 두 손의 시간을 함께 쓴다.
                    if (arm == HandThrow::Hand::Both) g_shots[kLeftHand].clock = g_shots[kRightHand].clock;
                    continue;
                }
                if (!refusal.empty()) MaybeQueueCooldownNotice(g_queue->CurrentGeneration(), slotIdx, std::move(refusal));
                // 쏠 수 없으면 누르던 것을 놓은 것으로 친다. 다시 누르면 다시 해 본다.
                (void)endEngineCast();
                for (const auto used : { kRightHand, kLeftHand })
                    if (used == hand || (dualCast && hand != kOtherHand)) change(used, [](HandShot& live, double) { live.held = false, live.refused = true; });
                change(hand, [](HandShot& live, double at) {
                    live.pressed = false;
                    live.clock.Refused(at);
                });
            }
            if (!rightIsDual) HandThrow::Drop(HandThrow::Hand::Both);
            // 누르고 있는 원본 주문의 손은 엔진이 맡는다.
            const auto engineCasts = [&](std::size_t hand) {
                return casters[hand] && !presses[hand].slot && casters[hand]->state != RE::MagicCaster::State::kNone;
            };
            double now = 0.0;
            change(kRightHand, [&](const HandShot&, double clock) { now = clock; });
            HandThrow::Pose(*player, now, engineCasts(kRightHand), engineCasts(kLeftHand));
        }
    }

    void ProxySpellRuntime::Tick(double deltaSec, bool gamePaused)
    {
        if (!gamePaused && std::isfinite(deltaSec) && deltaSec > 0.0) {
            std::scoped_lock lk(g_authMutex);
            auto& right = g_shots[kRightHand];
            auto& left = g_shots[kLeftHand];
            // 모아 쓰는 시전은 두 손이 하나를 쏘므로 늦추지 않는다.
            if (!(right.dualCast && right.clock.Busy(g_unpausedClockSec))) Core::ShareCasting(right.clock, left.clock, g_unpausedClockSec, deltaSec);
            g_unpausedClockSec += deltaSec;
        }

        // 검수 M1: StatSnapshot::version 변화 감지 시 대리 주문 18종(습득/제거/비용/시전간격/[칸 N]) 자동 동기화
        if (!gamePaused && g_statEngine) {
            const bool testIronWard = SaveLoad::WorldGemGeneration() == 1 && BuffRuntime::AllowsTestUnready();
            if (const auto snap = g_statEngine->GetSnapshot();
                snap && (snap->version != g_lastSyncedSnapVersion || testIronWard != g_lastSyncedTestIronWard)) {
                g_lastSyncedSnapVersion = snap->version;
                g_lastSyncedTestIronWard = testIronWard;
                SyncProxySpellsFromState();
            }
        }

        if (!gamePaused && !MapDeviceRuntime::IsUninstallCleanupActive() && g_queue && g_statEngine && g_skillSystem && g_config) TickHandCasts();

        if (!g_skillSystem) return;
        const auto tickRes = g_skillSystem->TickGuardShield(deltaSec, gamePaused);
        const auto gs = g_skillSystem->GuardSnapshot();
        SyncGuardArmourToLayer2(gs.active ? gs.bonusFlatArmour : 0.0);

        if (tickRes.expiredNow && tickRes.reflectedFireSkyrim > 0.0) {
            if (auto* player = RE::PlayerCharacter::GetSingleton(); player && !player->IsDead()) {
                (void)SkillExecution::ExecuteAoESpell(
                    player->GetPosition(), 320.0f, tickRes.reflectedFireSkyrim,
                    FormIds::kVfxFireBurst, Core::DamageType::Fire);
            }
        }
    }

    std::uint64_t ProxySpellRuntime::HandCastCount() noexcept
    {
        return g_handCastCount.load(std::memory_order_relaxed);
    }

    std::uint64_t ProxySpellRuntime::DualCastCountForTest() noexcept { return g_dualCastCount.load(std::memory_order_relaxed); }

    std::uint64_t ProxySpellRuntime::HandCastsForTest(std::uint8_t slot, std::uint64_t instance) noexcept
    {
        if (!instance || slot >= g_slotCasts.size()) return 0;
        const auto n = g_slotCasts[slot].load(std::memory_order_acquire);
        return g_castInstances[slot].load(std::memory_order_relaxed) == instance ? n : 0;
    }

    std::uint64_t ProxySpellRuntime::PowerUseCountForTest(std::uint8_t slot) noexcept
    {
        return slot < g_powerUses.size() ? g_powerUses[slot].load(std::memory_order_relaxed) : 0;
    }

    std::uint64_t ProxySpellRuntime::GuardActivationCount() noexcept
    {
        return g_guardActivationCount.load(std::memory_order_relaxed);
    }

    double ProxySpellRuntime::EffectiveCastIntervalSec(std::uint8_t slotIndex) noexcept
    {
        if (slotIndex >= Core::kSkillSlotCount) {
            return 0.65;
        }
        return g_bindings[slotIndex].castIntervalSec.load(std::memory_order_acquire);
    }

    ProxySpellRuntime::MagickaChargeDiagnostics ProxySpellRuntime::GetMagickaChargeDiagnostics() noexcept
    {
        const auto count = g_dllMagickaChargeCount.load(std::memory_order_acquire);
        return {
            count,
            g_lastDllMagickaCharge.load(std::memory_order_relaxed),
            g_lastDllMagickaChargeSlot.load(std::memory_order_relaxed)
        };
    }

    void ProxySpellRuntime::ResetOnRevert()
    {
        {
            std::scoped_lock lk(g_authMutex);
            g_pendingAuthByCaster.clear();
            g_shots = {};
            g_unpausedClockSec = 0.0;
            HandThrow::Clear();
        }
        for (auto& b : g_bindings) {
            b.lastToastMs.store(0, std::memory_order_relaxed);
            b.isSpellActive.store(false, std::memory_order_relaxed);
            b.isPowerActive.store(false, std::memory_order_relaxed);
            b.castIntervalSec.store(0.65, std::memory_order_release);
        }
        g_lastSyncedSnapVersion = 0;
        g_lastSyncedTestIronWard = false;
        SyncGuardArmourToLayer2(0.0);
    }

    void ProxySpellRuntime::RemoveAllProxySpells(RE::PlayerCharacter* player)
    {
        TotemRuntime::RemoveAll(player);
        if (!player) {
            return;
        }
        for (std::size_t i = 0; i < Core::kSkillSlotCount; ++i) {
            if (auto* sp = FormIds::Lookup<RE::SpellItem>(FormIds::kProxySpells[i])) {
                if (player->HasSpell(sp)) {
                    player->RemoveSpell(sp);
                }
            }
            if (auto* pw = FormIds::Lookup<RE::SpellItem>(FormIds::kProxyPowers[i])) {
                if (player->HasSpell(pw)) {
                    player->RemoveSpell(pw);
                }
            }
            g_bindings[i].isSpellActive.store(false, std::memory_order_release);
            g_bindings[i].isPowerActive.store(false, std::memory_order_release);
        }
        SyncGuardArmourToLayer2(0.0);
    }
}
