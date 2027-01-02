#include "PCH.h"
#include "core/GearCombat.h"
#include "runtime/HitImpact.h"
#include "runtime/SpiritRuntime.h"
#include "runtime/RallyRuntime.h"
#include "runtime/RetinueRuntime.h"
#include "runtime/FieldSpellRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/RunicWardRuntime.h"
#include "core/ContentFeatures.h"
#include "core/BowEnchantmentHits.h"
#include "core/RulesPack.h"
#include "core/ManaOverflow.h"
#include "core/SaveRecordFormat.h"
#include "runtime/CombatHooks.h"
#include "runtime/DaggerSkillRuntime.h"
#include "runtime/Addresses.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BloodLossRuntime.h"
#include "runtime/EvasiveBuffRuntime.h"
#include "runtime/SwordSkillRuntime.h"
#include "runtime/CrushRuntime.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/BuffRuntime.h"
#include "runtime/CallHook.h"
#include "runtime/CycloneRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FormIds.h"
#include "runtime/Gen1CharmRuntime.h"
#include "runtime/MeleeProbe.h"
#include "runtime/NativeAttackRuntime.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/BowShotRuntime.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModState.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/MetaRuntime.h"
#include "runtime/NativeSpellRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SkillBuffRuntime.h"
#include "runtime/TotemRuntime.h"
#include "runtime/TotemWorld.h"
#include "runtime/UiBridge.h"

#include <atomic>
#include <mutex>
#include <random>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        Core::CommandQueue* g_queue = nullptr;
        Core::StatEngine* g_statEngine = nullptr;
        Core::EnergyShieldPool* g_esPool = nullptr;
        Core::KillTracker* g_killTracker = nullptr;
        Core::SkillSystem* g_skillSystem = nullptr;
        Core::CharmSystem* g_charmSystem = nullptr;
        std::optional<Core::Gen1CharmSystem> g_gen1Charms;
        std::atomic_bool g_clearGen1CharmObservations{ false };
        bool g_playerWasStaggered = false;
        // 되돌리기·로딩·사망 뒤 첫 관찰 프레임은 기준만 잡는다. 이미 걸려 있던 비틀거림·감속을 새 신호로 보지 않게 한다.
        bool g_gen1ObservationNeedsBaseline = true;
        // 효과 포인터는 순회 밖에서 살아 있다는 보장이 없어(MagicTarget::VisitActiveEffects 주석) 기본 효과 폼과 고유 번호로 구별한다.
        using ActiveEffectIdentity = std::pair<RE::FormID, std::uint16_t>;
        // 세대 1 호신부 상태를 저장 사본과 스탯 엔진에 게시하는 순서를 하나로 묶는다. 피격 스레드와 주 스레드가 각자 읽은
        // 보너스를 늦게 써서 최신 값을 덮지 않도록, 잠금 안에서 다시 읽어 쓴다. 잠금 순서: 이 잠금 → 호신부 → 상태 → 스탯 엔진.
        std::mutex g_gen1CharmPublishMutex;
        std::vector<ActiveEffectIdentity> g_playerSeenSlows;
        double g_nativeSlowOffset = 0.0;
        const Core::DataPack* g_dataPack = nullptr;
        const Core::Config* g_config = nullptr;
        bool g_installed = false;
        std::atomic_bool g_allHooksInstalled{ false };
        std::atomic_bool g_physicalHitHooksInstalled{ false };
        std::atomic_bool g_totemHitHooksInstalled{ false };
        std::atomic<double> g_testArmourInjection{ 0.0 };
        std::atomic<int> g_testCritOverride{ -1 };
        std::atomic<RE::FormID> g_testArrowAttacker{ 0 };
        std::atomic<std::uint32_t> g_testArrowHits{ 0 };

        thread_local CycloneHitContext t_cycloneCtx{};
        thread_local std::mt19937 t_rng{ std::random_device{}() };

        // 폭발 비율(44004+0xC1 -> 43849+0x412는 동일 스레드 동기 호출이므로 thread_local로 관리해 스택 재사용 오염을 방지)
        thread_local const RE::HitData* t_lastExplHit = nullptr;
        thread_local float t_lastExplRatio = 1.0f;

        // 마법 효과별 스카이림 저항 배율 및 꼬리 판정 캐시(AddTarget::SetEffectiveness -> 35086).
        // ActiveEffect 풀 주소 재사용으로 인한 오적용을 막기 위해 (usUniqueID, spell, effect) 동일성 키를 함께 검증한다.
        std::mutex g_effectCacheMutex;
        struct EffectCacheEntry
        {
            std::uint16_t uniqueId = 0;
            const RE::MagicItem* spell = nullptr;
            const RE::Effect* effect = nullptr;
            bool hasSkyrimResist = false;
            float skyrimResistMult = 1.0f;
            bool hasHitRoll = false;
            bool spellEvaded = false;
            bool spellBlocked = false;
            bool spellDeflected = false;
            double hitPass = 1.0;  // 첫 타격이 막기·회피·편향을 지난 비율. 같은 효과의 꼬리 피해도 이만큼만 들어온다(결정 82·87)
            std::chrono::steady_clock::time_point seen{};

            [[nodiscard]] bool Matches(const RE::ActiveEffect* ae) const noexcept
            {
                return ae && uniqueId == ae->usUniqueID && spell == ae->spell && effect == ae->effect;
            }
        };
        std::unordered_map<const RE::ActiveEffect*, EffectCacheEntry> g_effectCache;

        // 끝난 효과의 기록만 버린다. 이어지는 효과는 피해를 줄 때마다 seen이 새로워진다. 통째로 비우면 막은 주문의 남은 화상이 모두 들어온다.
        void TrimEffectCacheLocked(std::chrono::steady_clock::time_point now)
        {
            if (g_effectCache.size() > 2048)
                std::erase_if(g_effectCache, [now](const auto& item) { return now - item.second.seen > std::chrono::minutes(1); });
        }

        // 주 갱신 스레드에서만 읽고 쓰는 동기화 기준값(스카이림 레벨업·장비 강화 변화도 감지)
        std::uint64_t g_lastSyncedSnapVersion = 0;
        double g_lastObservedPermHealth = -1.0;
        double g_lastObservedPermMagicka = -1.0;
        struct PlayerRateObservation
        {
            double speedMult = 0.0;
            double slowOffset = 0.0;
            double magickaRateMult = 0.0;
            double movementFactor = 1.0;
            double recoveryFactor = 1.0;
        };
        std::optional<PlayerRateObservation> g_lastPlayerRates;
        bool g_lastLowLife = false;
        bool g_lastFullLife = false;
        bool g_lastMainHandOneHandedMartial = false;
        bool g_lastOffHandOccupied = false;
        bool g_lastMoving = false;
        bool g_lastEoActive = false;
        double g_eoRemainingSec = 0.0;
        std::atomic_bool g_eoTriggered{ false };

        // 결정 119. 피해 훅과 즉시 결제가 예약·초과분을 함께 잠근다. AV 호출 중에는 잠금을 풀어 둔다.
        std::mutex g_magickaMutex;
        Core::ManaOverflow g_magicka;
        std::uint64_t g_magickaGeneration{};
        std::atomic<std::uint64_t> g_magickaRevision{};

        void CheckManaGenerationLocked()
        {
            const auto generation = CombatHooks::CombatGeneration();
            if (generation == g_magickaGeneration) return;
            g_magicka.ClearExtra();
            g_magickaGeneration = generation;
        }

        void FinishMagickaDebit(RE::ActorValueOwner& values, double debit)
        {
            if (!(debit > 0)) return;
            values.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kMagicka, -static_cast<float>(debit));
            std::scoped_lock lock(g_magickaMutex);
            g_magicka.EndSpend(debit);
            ++g_magickaRevision;
        }
        std::atomic<unsigned> g_elementHitFlags{};
        Core::RecentElements g_recentElements;  // main-thread durations, game time

        void NoteElement(Core::DamageType type, std::uint64_t generation)
        {
            if (type >= Core::DamageType::Fire && type <= Core::DamageType::Lightning &&
                generation == CombatHooks::CombatGeneration())
                g_elementHitFlags.fetch_or(1u << (static_cast<unsigned>(type) -
                    static_cast<unsigned>(Core::DamageType::Fire)), std::memory_order_relaxed);
        }

        void UpdateElements(double seconds, bool enabled)
        {
            const auto before = g_recentElements.Mask();
            const auto hits = g_elementHitFlags.exchange(0, std::memory_order_relaxed);
            if (!enabled) {
                g_recentElements = {};
            } else {
                g_recentElements.Advance(seconds);
                for (unsigned i = 0; i < 3; ++i)
                    if (hits & (1u << i))
                        g_recentElements.Record(static_cast<Core::DamageType>(static_cast<unsigned>(Core::DamageType::Fire) + i));
            }
            if (const auto active = g_recentElements.Mask(); before != active && g_statEngine)
                g_statEngine->UpdateLayer2([active](Core::Layer2Input& l2) { l2.recentElementHits = active; });
        }

        double IncomingDistance(RE::Actor* player, RE::Actor* source)
        {
            return source && player ? player->GetPosition().GetDistance(source->GetPosition()) /
                (10.0 * Core::kPoe2ToSkyrimDistanceScale) : 0.0;
        }

        double AccuracyFactor(const Core::StatSnapshot& stats, RE::Actor* source, double distance)
        {
            if (!stats.poe2Passives || !source) return 1.0;
            const auto& guards = stats.passiveAilments.guardNodes;
            const auto id = source->GetFormID();
            const bool marked = guards.markedAccuracyReductionPct > 0 && SkillBuffRuntime::IsMarked(id);
            return AilmentRuntime::EnemyAccuracyFactor(id) * guards.AttackAccuracy(distance, marked);
        }

        // 진단·자동 시험용: 플레이어->동료 실제 체력 피해 누적 횟수
        std::atomic<std::uint64_t> g_playerToTeammateHits{ 0 };
        std::atomic<std::uint64_t> g_mapPhysicalDeathClamps{ 0 };
        std::atomic<std::uint64_t> g_cursesReduced{ 0 };
        std::atomic<std::uint64_t> g_mapMagicDeathClamps{ 0 };
        std::atomic<std::uint64_t> g_mapPhysicalDeathRepeatClamps{ 0 };
        std::atomic<std::uint64_t> g_mapMagicDeathRepeatClamps{ 0 };

        // 자동 시험 전용 마법 피해 탐침(결정 297). 효과 갱신이 주 스레드가 아닐 수 있어 잠금으로 보호한다.
        std::mutex g_magicProbeMutex;
        std::atomic<bool> g_magicProbeActive{ false };
        std::atomic<bool> g_directHitProbeForTest{ false };
        std::unordered_map<RE::FormID, CombatHooks::MagicProbeResult> g_magicProbe;

        void RecordMagicProbeHit(RE::FormID targetId, const RE::ValueModifierEffect* effect, double raw) noexcept
        {
            if (targetId == 0 || !effect || !g_magicProbeActive.load(std::memory_order_acquire)) {
                return;
            }
            const RE::MagicItem* spell = effect->spell;
            std::scoped_lock lk(g_magicProbeMutex);
            const auto it = g_magicProbe.find(targetId);
            if (it == g_magicProbe.end()) {
                return;
            }
            auto& r = it->second;
            if (r.hits == 0) {
                r.firstRaw = raw;
            }
            ++r.hits;
            r.rawSum += raw;
            r.lastSpell = spell ? spell->GetFormID() : 0;
            if (r.rawHits.size() < 256) {
                try {
                    r.rawHits.push_back(raw);
                } catch (...) {
                }
            }
            if (r.samples.size() < 12) {
                const auto* item = effect->effect;
                CombatHooks::MagicProbeResult::EffectSample s;
                s.castingSource = static_cast<std::uint8_t>(effect->castingSource);
                s.elapsedSeconds = effect->elapsedSeconds;
                s.duration = effect->duration;
                s.uniqueId = effect->usUniqueID;
                // CombatHooks (A)와 같은 지속 피해 판정
                s.dot = item && item->effectItem.duration > 0 &&
                    (!spell || spell->GetCastingType() != RE::MagicSystem::CastingType::kConcentration);
                s.effectId = item && item->baseEffect ? item->baseEffect->GetFormID() : 0;
                s.raw = raw;
                try {
                    r.samples.push_back(s);
                } catch (...) {
                }
            }
        }

        // 효과가 여럿인 원본 주문(화염 폭풍 등)은 한 시전이 같은 대상에 직격 호출을 효과마다 낸다(2026-12-01 관찰).
        // 같은 (대상, 주문)의 직격이 짧은 창 안에 오고 아직 그 묶음에 없던 효과면 같은 시전으로 보고, 치명타를 공유하고
        // 피해를 합쳐 상태 이상·메타 에너지를 한 번만 판정한다. 이미 본 효과가 다시 오면(다른 투사체·반복·재시전) 새 적중이다.
        // 피해 훅은 여러 스레드에서 올 수 있다.
        struct NativeHitAccum
        {
            std::mutex mutex;
            std::once_flag sampleOpeningLife;
            Core::PassiveFlags openingLife;
            std::once_flag sampleCriticalTarget;
            double criticalFactor = 1.0;
            std::array<double, static_cast<std::size_t>(Core::DamageType::Count)> ailmentRaw{};  // 상태 이상용 스카이림 피해(유형별)
            double critRaw = 0.0;      // 치명타 에너지용 스카이림 피해(모든 유형)
            double dealtRaw = 0.0;
            bool recordedHit = false;
            bool projectile = false;
            bool queued = false;       // 주 갱신 큐에 처리 작업이 올라가 있음
            bool consumed = false;     // 처리 작업이 이미 값을 읽음(뒤늦은 효과는 새 묶음으로)
        };

        struct NativeHitGroup
        {
            RE::FormID target = 0;
            const RE::MagicItem* spell = nullptr;
            std::chrono::steady_clock::time_point at{};
            std::uint64_t generation = 0;
            bool crit = false;
            std::vector<RE::FormID> effects;
            std::shared_ptr<NativeHitAccum> accum;
        };

        struct NativeHitJoin
        {
            bool crit = false;
            std::shared_ptr<NativeHitAccum> accum;
        };

        std::mutex g_nativeHitMutex;
        std::vector<NativeHitGroup> g_nativeHitGroups;
        constexpr auto kNativeHitGroupWindow = std::chrono::milliseconds(150);
        constexpr std::size_t kMaxNativeHitGroups = 512;

        // forced: 시험 치명타 고정(-1 끔). chancePct는 치명타 불가면 0을 넘긴다.
        NativeHitJoin JoinNativeHitGroup(RE::FormID target, const RE::MagicItem* spell, RE::FormID effectId,
            double chancePct, int forced, std::uint64_t generation)
        {
            const auto now = std::chrono::steady_clock::now();
            std::scoped_lock lk(g_nativeHitMutex);
            if (generation != CombatHooks::CombatGeneration()) return {};
            std::erase_if(g_nativeHitGroups, [now, generation](const NativeHitGroup& group) {
                return group.generation != generation || now - group.at > kNativeHitGroupWindow;
            });
            for (auto& g : g_nativeHitGroups) {
                if (g.target == target && g.spell == spell && std::ranges::find(g.effects, effectId) == g.effects.end()) {
                    g.effects.push_back(effectId);
                    return { g.crit, g.accum };
                }
            }
            bool crit = false;
            if (forced >= 0) {
                crit = forced == 1;
            } else if (chancePct > 0.0) {
                thread_local std::mt19937_64 rng(0x504F4532ULL ^
                    static_cast<std::uint64_t>(now.time_since_epoch().count()));
                std::uniform_real_distribution<double> u01(0.0, 100.0);
                crit = u01(rng) < chancePct;
            }
            auto accum = std::make_shared<NativeHitAccum>();
            if (g_nativeHitGroups.size() < kMaxNativeHitGroups) {
                g_nativeHitGroups.push_back({ target, spell, now, generation, crit, { effectId }, accum });
            }
            return { crit, std::move(accum) };
        }

        void RecordNativeAilmentProbe(RE::FormID targetId, Core::DamageType element, double poe,
            const Core::AilmentApplyResult& res) noexcept
        {
            if (targetId == 0 || !g_magicProbeActive.load(std::memory_order_acquire)) {
                return;
            }
            std::scoped_lock lk(g_magicProbeMutex);
            const auto it = g_magicProbe.find(targetId);
            if (it == g_magicProbe.end()) {
                return;
            }
            auto& r = it->second;
            ++r.nativeAilmentCalls;
            r.nativeAilmentElement = static_cast<int>(element);
            r.nativeAilmentPoe = poe;
            r.nativeAppliedChill = r.nativeAppliedChill || res.appliedChill;
            r.nativeAppliedFreeze = r.nativeAppliedFreeze || res.appliedFreeze;
            r.nativeAppliedIgnite = r.nativeAppliedIgnite || res.appliedIgnite;
            r.nativeIgniteTotalPoe += res.igniteTotalPoe;  // MetaRuntime에 전달한 점화 총 피해
            r.nativeAppliedShock = r.nativeAppliedShock || res.appliedShock;
        }

        void RecordDirectHitForTest(RE::FormID targetId, const CombatHooks::MagicProbeResult::DirectHit& hit) noexcept
        {
            constexpr std::size_t kMaxDirectHits = 16;
            std::scoped_lock lk(g_magicProbeMutex);
            const auto it = g_magicProbe.find(targetId);
            if (it != g_magicProbe.end() && it->second.directHits.size() < kMaxDirectHits) {
                try {
                    it->second.directHits.push_back(hit);
                } catch (...) {
                }
            }
        }

        bool CanApplyCombatEffects(std::uint64_t generation) noexcept
        {
            return !MapDeviceRuntime::IsUninstallCleanupActive() &&
                (!g_queue || generation == g_queue->CurrentGeneration());
        }

        // 연결된 원본 주문 직격(결정 300)은 QueueBoundNativeHit이 맡는다. 여기는 무기 공격과 연결 안 된 바닐라 마법 효과다.
        void QueueVanillaHitAilments(Core::VanillaHitSource source, RE::Actor* target, double rawHitDmg,
            bool isHitCrit, const Core::StatSnapshot* snap, const Core::MonsterIncomingResult& result,
            std::uint64_t generation, const Core::DamagePacket* convertedHit = nullptr, bool generatesMetaEnergy = false,
            Core::SkillAilmentModifiers modifiers = {}, double projectileChance = 0.0,
            Core::DamageTypeValues penetration = {}, std::shared_ptr<const Core::StatSnapshot> launchStats = {},
            Core::NativeHitOrder::Ticket pendingAilments = {})
        {
            const bool anyAilmentChance = snap && (snap->BleedChanceForHitPct(true) > 0.0 || snap->poisonChancePct > 0.0 ||
                snap->attackPoisonChancePct > 0.0 || snap->attackIgniteChancePct > 0.0 ||
                snap->igniteChancePct > 0.0 || snap->shockChancePct > 0.0 || snap->starforgeShock);
            // 결정 237: 공격 타격은 PoE2 강한 기절 누적이 늘 있으므로 다른 상태 이상 확률이 없어도 예약한다(마법 효과는 그대로).
            if (!Core::CanInflictPoEAilments(source) || !g_queue || !snap ||
                (result.remainingHealthDamage <= 0.0 && result.absorbedByEs <= 0.0) ||
                (source != Core::VanillaHitSource::Attack && !anyAilmentChance)) {
                return;
            }
            // 아군(동료·소환)에게는 상태 이상·강한 기절을 걸지 않는다.
            if (const auto* player = RE::PlayerCharacter::GetSingleton(); !player || SkillExecution::IsAllyOfPlayer(player, target)) {
                return;
            }
            const RE::ActorHandle targetHandle = target->GetHandle();
            const std::uint32_t exileLevel = snap->exileLevel;
            const auto life = snap->passiveAilments.conditional && snap->passiveAilments.conditional->hasTargetAilments ?
                PassiveRuntime::TargetLife(target) : Core::PassiveFlags{};
            const auto runId = MapDeviceRuntime::GetMapActorScaling(target->GetFormID()).runId;
            const auto hit = convertedHit ? std::optional{ *convertedHit } : std::nullopt;
            modifiers.damageOverTimeScale = AilmentRuntime::VanillaHitDamageScale(exileLevel);
            if (g_dataPack && snap->poe2Passives && snap->passiveAilments.armourBreakHitPct > 0.0) {
                modifiers.damageDealtPoe = Core::MapSystem::EstimateVanillaHitPoe(
                    result.remainingHealthDamage + result.absorbedByEs, exileLevel, *g_dataPack);
            }
            g_queue->EnqueueForGeneration(generation, [targetHandle, rawHitDmg, isHitCrit, exileLevel, runId, hit,
                                                          generatesMetaEnergy, modifiers, projectileChance, penetration, life, generation, launchStats,
                                                          pendingAilments = std::move(pendingAilments)]() {
                (void)pendingAilments;  // Let this task finish before its sword follow-ups resolve target conditions.
                if (MapDeviceRuntime::IsUninstallCleanupActive() ||
                    (runId != 0 && !MapDeviceRuntime::IsRunRewardable(runId))) {
                    return;
                }
                auto ptr = targetHandle.get();
                auto* tgt = ptr.get();
                if (!tgt || !g_dataPack) {
                    return;
                }
                const double estPoeDamage = Core::MapSystem::EstimateVanillaHitPoe(rawHitDmg, exileLevel, *g_dataPack);
                Core::DamagePacket pkt{};
                if (hit) {
                    const double perPoint = estPoeDamage / rawHitDmg;
                    for (std::size_t i = 0; i < pkt.byType.size(); ++i) {
                        const double amount = hit->byType[i].Average() * perPoint;
                        pkt.byType[i] = { amount, amount };
                    }
                } else {
                    pkt.byType[static_cast<std::size_t>(Core::DamageType::Physical)] = { estPoeDamage, estPoeDamage };
                }
                (void)AilmentRuntime::ApplyPlayerHitAilments(tgt, pkt, isHitCrit, AilmentRuntime::HitKind::Attack, 0.0,
                    false, 0.0, 0.0, 0.0, false, projectileChance, modifiers, &penetration, generatesMetaEnergy, life, generation, launchStats);
            });
        }

        // 결정 400: 냉기·번개 마법부여가 피해를 준 무기 적중은 무기와 마법부여가 깎은 생명 전체(elementShare만큼)로 동결·감전을 판정한다.
        // 활은 C의 화살·무기·마법부여로 짝지어 원소 효과가 HitData보다 먼저 와도 기다린다.
        // 근접은 ML10의 순서대로 이미 일어난 무기 적중과 짝짓는다. 상태 이상은 양쪽 모두 주 갱신에서 건다.
        // 강한 기절은 무기 적중의 판정(QueueVanillaHitAilments)이 이미 쌓았으므로 다시 쌓지 않는다.
        void QueueWeaponEnchantmentAilment(RE::Actor* target, const RE::TESBoundObject* source, std::uint32_t enchantment,
            Core::DamageType element, double elementShare, const Core::StatSnapshot* snap,
            const Core::MonsterIncomingResult& result, std::uint64_t generation, std::uint64_t bowEpoch)
        {
            if (!g_queue || !snap || !(elementShare > 0.0) ||
                (result.remainingHealthDamage <= 0.0 && result.absorbedByEs <= 0.0)) {
                return;
            }
            if (const auto* player = RE::PlayerCharacter::GetSingleton(); !player || SkillExecution::IsAllyOfPlayer(player, target)) {
                return;
            }
            const auto weapon = source && source->IsWeapon() ? source->GetFormID() : 0;
            const auto targetId = target->GetFormID();
            const auto targetHandle = target->GetHandle();
            const auto exileLevel = snap->exileLevel;
            const auto life = snap->passiveAilments.conditional && snap->passiveAilments.conditional->hasTargetAilments ?
                PassiveRuntime::TargetLife(target) : Core::PassiveFlags{};
            const auto runId = MapDeviceRuntime::GetMapActorScaling(targetId).runId;
            const double magicDamage = std::max(0.0, result.remainingHealthDamage) * SkillExecution::GetDifficultyMultiplier(false);
            const double maxLife = target->GetActorValueMax(RE::ActorValue::kHealth);
            const auto apply = [=](double weaponDamage, double projectileChance, Core::NativeHitOrder order = {}) {
                const double lifeDamage = (weaponDamage + magicDamage) * elementShare;
                g_queue->EnqueueForGeneration(generation, [targetHandle, element, lifeDamage, maxLife, exileLevel, runId, projectileChance, life, generation,
                                                        pending = order.WaitForAilments()]() {
                    (void)pending;
                    const auto tgt = targetHandle.get();
                    if (!tgt || MapDeviceRuntime::IsUninstallCleanupActive() ||
                        (runId != 0 && !MapDeviceRuntime::IsRunRewardable(runId))) return;
                    // ApplyPlayerHitAilments가 문턱을 고르는 레벨과 같게 한다(지도에서는 지도 몬스터 레벨).
                    const auto mapLevel = MapDeviceRuntime::GetMapKillContext(tgt->GetFormID(), 0).rewardMonsterLevel;
                    const double poe = Core::WeaponElementHitPoe(element, lifeDamage, maxLife, mapLevel != 0 ? mapLevel : exileLevel);
                    Core::DamagePacket pkt{};
                    pkt.byType[static_cast<std::size_t>(element)] = { poe, poe };
                    (void)AilmentRuntime::ApplyPlayerHitAilments(tgt.get(), pkt, false, AilmentRuntime::HitKind::Attack, 0.0,
                        false, 0.0, 0.0, 0.0, false, projectileChance, Core::kWeaponElementModifiers, nullptr, true, life, generation);
                });
            };
            if (BowShotRuntime::HooksInstalled() &&
                NativeAttackRuntime::MatchBowEnchantment(targetId, weapon, enchantment, element, bowEpoch, apply)) return;
            if (const auto contact = NativeAttackRuntime::TakeWeaponHitForElement(targetId, element, weapon))
                apply(contact->damage, 0.0, contact->order);
        }

        // 결정 300·304: 연결된 원본 주문 직격 하나를 그 시전 묶음에 더한다. 묶음의 첫 직격이 주 갱신 큐에 처리 작업을 올리고,
        // 처리 작업은 그때까지 모인 피해로 원소 상태 이상(PoE2처럼 피해 비례라 확률 스탯이 없어도 판정)과 치명타 에너지를 한 번 낸다.
        // element: 이 효과의 원소(화염·냉기·번개만 상태 이상에 들어감). convertedHit: 패시브 전환을 거친 유형별 피해(스카이림 단위).
        // generatesMetaEnergy: 스킬 칸 연결의 직격만 참(메타가 발동한 적중은 깊이 1 차단).
        void QueueBoundNativeHit(const std::shared_ptr<NativeHitAccum>& groupAccum, RE::Actor* target, double rawHitDmg,
            Core::DamageType element, const Core::DamagePacket* convertedHit, bool isHitCrit,
            const Core::StatSnapshot* snap, const Core::MonsterIncomingResult& result, std::uint64_t generation,
            bool generatesMetaEnergy, const Core::NativeSpellAugmentStats& aug, bool projectile, double openingLife)
        {
            if (!groupAccum || !g_queue || !snap || !target || !(rawHitDmg > 0.0) || !std::isfinite(rawHitDmg) ||
                (result.remainingHealthDamage <= 0.0 && result.absorbedByEs <= 0.0)) {
                return;
            }
            // 아군(동료·소환)에게는 상태 이상을 걸지 않고 치명타 에너지도 만들지 않는다.
            if (const auto* player = RE::PlayerCharacter::GetSingleton(); !player || SkillExecution::IsAllyOfPlayer(player, target)) {
                return;
            }
            std::array<double, static_cast<std::size_t>(Core::DamageType::Count)> ailmentRaw{};
            if (convertedHit) {
                for (std::size_t i = 0; i < ailmentRaw.size(); ++i) {
                    ailmentRaw[i] = std::max(0.0, convertedHit->byType[i].Average());
                }
            } else {
                const auto type = element < Core::DamageType::Count ? element : Core::DamageType::Physical;
                ailmentRaw[static_cast<std::size_t>(type)] = rawHitDmg;
            }
            const double critRaw = isHitCrit && generatesMetaEnergy ? rawHitDmg : 0.0;
            const double dealtRaw = result.remainingHealthDamage + result.absorbedByEs;

            std::shared_ptr<NativeHitAccum> accum = groupAccum;
            bool enqueue = false;
            bool late = false;
            bool recordHit = false;
            {
                std::scoped_lock lk(accum->mutex);
                recordHit = !std::exchange(accum->recordedHit, true);
                late = accum->consumed;
                if (!late) {
                    for (std::size_t i = 0; i < ailmentRaw.size(); ++i) {
                        accum->ailmentRaw[i] += ailmentRaw[i];
                    }
                    accum->critRaw += critRaw;
                    accum->dealtRaw += dealtRaw;
                    accum->projectile |= projectile;
                    enqueue = !std::exchange(accum->queued, true);
                }
            }
            if (recordHit) PassiveRuntime::RecordHit({ target, isHitCrit, false, snap, generation, openingLife });
            if (late) {
                // 처리 작업이 이미 돈 뒤에 온 효과: 그 몫만 따로 처리한다.
                accum = std::make_shared<NativeHitAccum>();
                accum->ailmentRaw = ailmentRaw;
                accum->critRaw = critRaw;
                accum->dealtRaw = dealtRaw;
                accum->projectile = projectile;
                accum->queued = true;
                enqueue = true;
            }
            if (!enqueue) {
                return;
            }
            const RE::ActorHandle targetHandle = target->GetHandle();
            const std::uint32_t exileLevel = snap->exileLevel;
            const auto life = snap->passiveAilments.conditional && snap->passiveAilments.conditional->hasTargetAilments ?
                PassiveRuntime::TargetLife(target) : Core::PassiveFlags{};
            const auto runId = MapDeviceRuntime::GetMapActorScaling(target->GetFormID()).runId;
            g_queue->EnqueueForGeneration(generation, [accum, targetHandle, isHitCrit, exileLevel, runId, generatesMetaEnergy,
                                                        life, poisonChancePct = aug.poisonChancePct, cannotPoison = aug.cannotPoison,
                                                        heavyStunCharges = aug.heavyStunCharges, generation]() {
                std::array<double, static_cast<std::size_t>(Core::DamageType::Count)> raw{};
                double critRawTotal = 0.0;
                double dealtRawTotal = 0.0;
                bool projectileHit = false;
                {
                    std::scoped_lock lk(accum->mutex);
                    accum->consumed = true;
                    raw = accum->ailmentRaw;
                    critRawTotal = accum->critRaw;
                    dealtRawTotal = accum->dealtRaw;
                    projectileHit = accum->projectile;
                }
                if (MapDeviceRuntime::IsUninstallCleanupActive() ||
                    (runId != 0 && !MapDeviceRuntime::IsRunRewardable(runId))) {
                    return;
                }
                auto ptr = targetHandle.get();
                auto* tgt = ptr.get();
                if (!tgt || !g_dataPack) {
                    return;
                }
                double totalRaw = 0.0;
                std::size_t dominant = static_cast<std::size_t>(Core::DamageType::Count);
                for (std::size_t i = 0; i < raw.size(); ++i) {
                    totalRaw += raw[i];
                    if (raw[i] > 0.0 && (dominant == raw.size() || raw[i] > raw[dominant])) {
                        dominant = i;
                    }
                }
                if (totalRaw > 0.0) {
                    Core::SkillAilmentModifiers modifiers;
                    modifiers.poisonChancePct = poisonChancePct;
                    modifiers.heavyStunCharges = heavyStunCharges;
                    modifiers.cannotPoison = cannotPoison;
                    modifiers.projectile = projectileHit;
                    modifiers.damageOverTimeScale = AilmentRuntime::VanillaHitDamageScale(exileLevel);
                    if (const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr; stats && stats->poe2Passives) {
                        if (raw[0] > 0.0) MonsterRuntime::TryApplySpellImpale(tgt, *stats, raw[0], generation);
                        if (stats->passiveAilments.armourBreakHitPct > 0.0 || stats->passiveAilments.spellLifeLeechPct > 0.0) {
                            const double dealt = Core::MapSystem::EstimateVanillaHitPoe(dealtRawTotal, exileLevel, *g_dataPack);
                            modifiers.damageDealtPoe = dealt;
                            PassiveRuntime::RecordLifeLeech(*stats, dealt * modifiers.damageOverTimeScale *
                                stats->passiveAilments.spellLifeLeechPct / 100.0, generation);
                        }
                    }
                    const double estPoeDamage = Core::MapSystem::EstimateVanillaHitPoe(totalRaw, exileLevel, *g_dataPack);
                    const double perPoint = estPoeDamage / totalRaw;
                    Core::DamagePacket pkt{};
                    for (std::size_t i = 0; i < raw.size(); ++i) {
                        pkt.byType[i] = { raw[i] * perPoint, raw[i] * perPoint };
                    }
                    const auto ailmentRes = AilmentRuntime::ApplyPlayerHitAilments(tgt, pkt, isHitCrit,
                        AilmentRuntime::HitKind::Spell, 0.0, false, 0.0, 0.0, 0.0, false, 0.0, modifiers, nullptr, generatesMetaEnergy, life, generation);
                    RecordNativeAilmentProbe(tgt->GetFormID(), static_cast<Core::DamageType>(dominant), estPoeDamage, ailmentRes);
                }
                if (critRawTotal > 0.0) {
                    MetaRuntime::ReportCrit(tgt, critRawTotal, true);
                }
            });
        }

        double ApplyMindOverMatterIfActive(
            double rawAfterEs,
            double diffMult,
            const Core::StatSnapshot& snap,
            RE::PlayerCharacter* player,
            std::uint64_t generation, bool hit = false) noexcept
        {
            const auto& guard = snap.passiveAilments.guardNodes;
            if (rawAfterEs <= 0.0 || (snap.momRatio <= 0.0 && !(hit && guard.manaBeforeLife)) ||
                snap.bloodMagic || snap.poeMaxMana <= 0.0 || !player) {
                return rawAfterEs;
            }
            auto* avOwner = player->AsActorValueOwner();
            if (!avOwner) {
                return rawAfterEs;
            }
            // AV를 읽고 잠그는 사이 다른 결제가 끝났으면 다시 읽는다.
            const double life = avOwner->GetActorValue(RE::ActorValue::kHealth);
            for (;;) {
                if (!CanApplyCombatEffects(generation)) return rawAfterEs;
                const auto revision = g_magickaRevision.load();
                const double magicka = avOwner->GetActorValue(RE::ActorValue::kMagicka);
                std::scoped_lock lock(g_magickaMutex);
                if (revision != g_magickaRevision.load()) continue;
                CheckManaGenerationLocked();
                if (generation != g_magickaGeneration) return rawAfterEs;
                const auto availMagicka = g_magicka.Available(magicka);
                const auto ratio = guard.ManaShare(snap.momRatio, availMagicka, life, hit);
                const auto res = Core::AbsorbWithMindOverMatter(rawAfterEs, diffMult, ratio, availMagicka);
                g_magicka.Reserve(res.absorbedMagicka);
                return res.remainingRawDamage;
            }
        }

        [[nodiscard]] double RollUnit()
        {
            std::uniform_real_distribution<double> dist(0.0, 1.0);
            return dist(t_rng);
        }

        void PostHudNotice(std::uint64_t generation, const char* text)
        {
            if (!text || !g_queue) {
                return;
            }
            std::string msg(text);
            g_queue->EnqueueForGeneration(generation, [msg = std::move(msg)]() {
                RE::SendHUDMessage::ShowHUDMessage(msg.c_str());
            });
        }

        using CallHook::ReadRel32Target;
        using CallHook::WasRel32CallInstalled;

        void EnqueueCharmBonusSync(std::uint64_t generation, const char* toastMsg)
        {
            // 결정 362: 참이 꺼진 패키지에서는 발동 알림·보너스 동기화를 만들지 않는다(core 게이트와 이중 방어).
            if (!g_queue || !Core::ActiveContentFeatures().charms) {
                return;
            }
            std::string msg = toastMsg ? toastMsg : "";
            g_queue->EnqueueForGeneration(generation, [msg = std::move(msg)]() {
                if (MapDeviceRuntime::IsUninstallCleanupActive()) {
                    return;
                }
                if (g_statEngine && g_charmSystem) {
                    const auto bonuses = g_charmSystem->ComputeActiveBonuses();
                    g_statEngine->UpdateLayer2([bonuses](Core::Layer2Input& l2) {
                        l2.charmBonuses = bonuses;
                    });
                    SaveLoad::PersistCharmSlotsFromSystem();
                }
                if (!msg.empty() && !UiBridge::CanDrawHud()) {
                    RE::SendHUDMessage::ShowHUDMessage(msg.c_str());
                }
            });
        }

        // 검수 M6: 같은 프레임 연속 피격에서 Layer2 재빌드 전에 이미 켜진 참 보너스를 즉시 반영한다.
        void ApplyPendingCharmBonuses(Core::StatSnapshot& effectiveSnap)
        {
            if (Gen1CharmRuntime::System()) {
                Core::ApplyGen1CharmBonuses(effectiveSnap, Gen1CharmRuntime::ActiveBonuses());
                return;
            }
            if (!g_charmSystem || !g_config || !g_config->enableCharms || !Core::ActiveContentFeatures().charms) {
                return;
            }
            const auto live = g_charmSystem->ComputeActiveBonuses();
            const std::uint8_t missingMask = static_cast<std::uint8_t>(live.activeMask & ~effectiveSnap.activeCharmMask);
            if (missingMask == 0) {
                return;
            }
            auto has = [&](Core::CharmKind k) {
                return (missingMask & static_cast<std::uint8_t>(1u << static_cast<std::uint8_t>(k))) != 0;
            };
            const auto& resistance = Core::ActiveRuleValues().resistance;
            const double resistCap = resistance.capPercent;
            // 계산 전 스냅숏의 최대 저항은 NaN이다(StatEngine.h). 그때는 규칙의 기본 최대값에서 올린다.
            const auto raiseMax = [&](double current) {
                return std::min(resistCap, (std::isfinite(current) ? current : resistance.baseMaxPercent) + 2.0);
            };
            if (has(Core::CharmKind::Ruby)) {
                effectiveSnap.fireResist += 25.0;
                effectiveSnap.maxFireResist = raiseMax(effectiveSnap.maxFireResist);
            }
            if (has(Core::CharmKind::Sapphire)) {
                effectiveSnap.coldResist += 25.0;
                effectiveSnap.maxColdResist = raiseMax(effectiveSnap.maxColdResist);
            }
            if (has(Core::CharmKind::Topaz)) {
                effectiveSnap.lightningResist += 25.0;
                effectiveSnap.maxLightningResist = raiseMax(effectiveSnap.maxLightningResist);
            }
            if (has(Core::CharmKind::Amethyst)) {
                effectiveSnap.chaosResist += 25.0;
            }
            if (has(Core::CharmKind::Purifying)) {
                effectiveSnap.cannotBeFrozen = true;
                effectiveSnap.bleedImmune = true;
            }
            if (has(Core::CharmKind::Bastion)) {
                effectiveSnap.physDamageReduction = std::min(90.0, effectiveSnap.physDamageReduction + 15.0);
                effectiveSnap.armour += 600.0;
            }
            effectiveSnap.activeCharmMask |= missingMask;
        }

        void EnqueueMoltenShellBreakEffects(std::uint64_t generation, double reflectedFireSkyrim)
        {
            if (!g_queue) {
                return;
            }
            const auto runId = MapDeviceRuntime::GetActiveRunId();
            g_queue->EnqueueForGeneration(generation, [reflectedFireSkyrim, runId]() {
                if (MapDeviceRuntime::IsUninstallCleanupActive()) {
                    return;
                }
                if (g_statEngine) {
                    g_statEngine->UpdateLayer2([](Core::Layer2Input& l2) {
                        l2.moltenShellBonusArmour = 0.0;
                    });
                }
                if (reflectedFireSkyrim > 0.0 && MapDeviceRuntime::GetActiveRunId() == runId) {
                    if (auto* pl = RE::PlayerCharacter::GetSingleton()) {
                        // 검수 M4: 용암 방패 반사는 화염(Fire) 피해 및 만료 폭발과 동일한 320u 반경 적용
                        (void)SkillExecution::ExecuteAoESpell(
                            pl->GetPosition(), 320.0f, reflectedFireSkyrim, FormIds::kVfxFireBurst, Core::DamageType::Fire);
                    }
                }
            });
        }

        void TryTriggerBastionOnProjectedLowLife(
            std::uint64_t generation, RE::PlayerCharacter* player, double remainingRaw, double diffMult)
        {
            if (!CanApplyCombatEffects(generation) || !g_charmSystem || !g_config || !g_config->enableCharms ||
                !Core::ActiveContentFeatures().charms || !player || remainingRaw <= 0.0) {
                return;
            }
            auto* av = player->AsActorValueOwner();
            if (!av) {
                return;
            }
            const double maxHp = std::max(1.0, static_cast<double>(av->GetPermanentActorValue(RE::ActorValue::kHealth)));
            const double curHp = static_cast<double>(av->GetActorValue(RE::ActorValue::kHealth));
            const double projectedRatio = std::max(0.0, (curHp - remainingRaw * diffMult) / maxHp);
            if (CanApplyCombatEffects(generation) && g_charmSystem->TryTriggerOnLowLife(projectedRatio, true)) {
                EnqueueCharmBonusSync(generation, "[참] 수호의 참 자동 발동!");
            }
        }

        // ---- 1. HitData 적용(AE 38586) 8개 호출 자리 ----
        // A prediction, an absorbed blow or a hit by another NPC is not a hit
        // by our minions. Re-resolve handles after Skyrim's potentially lethal call.
        struct MinionHitObservation
        {
            RE::ActorHandle source{}, victim{};
            std::uint64_t generation{};
            float life{};

            void Watch(RE::PlayerCharacter* player, RE::Actor* attacker, RE::Actor* target, std::uint64_t epoch)
            {
                if (!attacker || !target || !player || target == player || target == attacker ||
                    attacker == player || target->IsDead()) return;
                const auto* state = attacker->AsActorState();
                if ((!attacker->IsSummoned() && (!state || !state->IsReanimated())) ||
                    attacker->GetCommandingActor().get() != player || SkillExecution::IsAllyOfPlayer(player, target))
                    return;
                const auto* av = target->AsActorValueOwner();
                if (!av || !((life = av->GetActorValue(RE::ActorValue::kHealth)) > 0.0f)) return;
                source = attacker->GetHandle();
                victim = target->GetHandle();
                generation = epoch;
            }
            void Confirm() const
            {
                if (!victim || generation != CombatHooks::CombatGeneration()) return;
                const auto target = victim.get();
                if (!target) return;
                const auto* av = target->AsActorValueOwner();
                if (!target->IsDead() && (!av || !(av->GetActorValue(RE::ActorValue::kHealth) < life))) return;
                DaggerSkillRuntime::OnIndirectHit(generation);
                if (const auto actor = source.get())
                    FieldSpellRuntime::FromMinion(actor.get(), target.get(), generation);
            }
        };

        void ProcessApplyHit(std::size_t siteIdx, RE::Actor* target, RE::HitData* hit,
            BloodLossRuntime::Damage& bloodLoss, MinionHitObservation* minion = nullptr)
        {
            const auto generation = CombatHooks::CombatGeneration();
            const auto bowEpoch = BowCombatRuntime::Epoch();
            // P4b-4 R0 탐침: 우리 수정 전의 엔진 값(무기·attackData·피해)을 남긴다.
            if (MeleeProbe::Active()) {
                MeleeProbe::RecordHit(siteIdx, target, hit);
            }
            if (!target || !hit || !g_statEngine || !g_dataPack || !g_config || !g_dataPack->IsLoaded()) {
                return;
            }
            if (MapDeviceRuntime::IsUninstallCleanupActive()) {
                return;
            }
            if (SkillExecution::IsInPluginDirectDamage()) {
                return;
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return;
            }
            const auto aggressor = hit->aggressor.get();
            if (TotemWorld::IsCompanion(aggressor.get())) {
                // 소환수의 몸은 무는 시늉만 한다. 피해는 소환수 규칙이 따로 준다.
                hit->totalDamage = 0.0f;
                hit->stagger = 0.0f;
                return;
            }
            if (TotemRuntime::IsTotem(target)) {
                if (hit->flags.any(RE::HitData::Flag::kPredictDamage)) return;
                if (aggressor && !SkillExecution::IsAllyOfPlayer(player, aggressor.get()))
                    TotemRuntime::Hit(target, hit->totalDamage, Core::DamageType::Physical, generation);
                hit->totalDamage = 0.0f;
                hit->stagger = 0.0f;
                return;
            }
            const auto sourceHandle = BowShotRuntime::HitSource(target, *hit, bowEpoch);
            const bool explosion = hit->flags.any(RE::HitData::Flag::kExplosion);
            std::optional<Core::BowArrowHit> bow;
            if (sourceHandle && BowShotRuntime::HooksInstalled() && !explosion && hit->totalDamage > 0.0f) {
                const bool self = target == player;
                const bool hostile = !SkillExecution::IsAllyOfPlayer(player, target) && target->IsHostileToActor(player);
                const bool speculative = hit->flags.any(RE::HitData::Flag::kPredictDamage, RE::HitData::Flag::kBash);
                // 첫 물리 갱신에 임시 사수인 채 맞으면 플레이어의 유효 적중을 소비하지 않는다(결정 298).
                bow = BowCombatRuntime::TakeHit(sourceHandle, target->GetFormID(), self, hostile, bowEpoch,
                    speculative || aggressor.get() != player);
            }
            const bool blockedArrow = bow && bow->suppressed;
            BowShotRuntime::RecordHitData(siteIdx, target, *hit, sourceHandle, blockedArrow);
            if (blockedArrow) {
                hit->totalDamage = 0.0f;
                return;
            }

            // Share the item's armour on physical hits, without changing any actor values.
            const auto mitigateAlly = [&](const Core::StatSnapshot& stats, double total, double physical) {
                if (!(physical > 0) || target == player) return total;
                const auto armour = PassiveRuntime::AllyArmour(player, target, stats);
                if (armour <= 0) return total;
                const double phys = std::min(physical, total);
                const auto poe = Core::EstimatePhysicalMitigationPoe(phys, stats.exileLevel, stats, *g_dataPack, *g_config).poeHit;
                return Core::AllyArmourDamage(total, phys, armour, poe);
            };
            if (siteIdx < 7 && aggressor.get() != player && hit->totalDamage > 0 &&
                !hit->flags.any(RE::HitData::Flag::kPredictDamage)) {
                if (const auto snapshot = g_statEngine->GetSnapshot()) {
                    if (minion && snapshot->gemGeneration == 1 && snapshot->passiveAilments.choiceRules)
                        minion->Watch(player, aggressor.get(), target, generation);
                    if (aggressor)
                        hit->totalDamage *= static_cast<float>(PassiveRuntime::AllyDamageFactor(player, aggressor.get(), target, *snapshot,
                            !hit->flags.any(RE::HitData::Flag::kExplosion)));
                    if (target != player && snapshot->passiveAilments.allyPresenceArmour > 0) {
                        const double area = siteIdx == 1 && t_lastExplHit == hit ? t_lastExplRatio : 1.0;
                        hit->totalDamage = static_cast<float>(mitigateAlly(*snapshot, hit->totalDamage,
                            hit->physicalDamage * area * std::clamp(1.0 - hit->percentBlocked, 0.0, 1.0)));
                    }
                }
            }

            // 6단계(검수 C-5): 동료/NPC가 4차 전직 결투장 보스를 타격해도 3페이즈 하한을 건너뛰지 못하도록 동기 클램프
            if (!target->IsPlayerRef() && (!aggressor || aggressor.get() != player) &&
                siteIdx < 7 && !hit->flags.any(RE::HitData::Flag::kPredictDamage) &&
                hit->totalDamage > 0.0f && MapDeviceRuntime::IsActiveArena4Boss(target->GetFormID())) {
                const double clamped = MapDeviceRuntime::FilterArena4BossIncomingDamage(
                    target, static_cast<double>(hit->totalDamage), 1.0, generation);
                hit->totalDamage = static_cast<float>(std::max(0.0, clamped));
                return;
            }

            // (A) 플레이어가 적을 공격하는 경로
            if (aggressor && aggressor.get() == player && !target->IsPlayerRef()) {
                const bool applyHere = siteIdx < 7 || bow.has_value();
                const auto arrowRef = bow ? RE::TESObjectREFR::LookupByHandle(sourceHandle) : nullptr;
                const auto* bowArrow = arrowRef ? arrowRef->As<RE::ArrowProjectile>() : nullptr;
                // 아래의 거리별 명중률·치명타·피해가 이번 구간까지 날아온 거리를 읽는다.
                if (bow) {
                    const auto& contact = hit->hitPosition;
                    bow->flight.FinishSegment({contact.x, contact.y, contact.z},
                        bowArrow ? bowArrow->GetProjectileRuntimeData().distanceMoved : -1.0);
                }
                const auto queueImpact = [&] {
                    const auto velocity = bowArrow ? bowArrow->GetProjectileRuntimeData().linearVelocity : RE::NiPoint3{};
                    const auto& d = hit->hitDirection;
                    const auto dir = Core::BowImpactDirection({velocity.x, velocity.y, velocity.z}, {d.x, d.y, d.z},
                        bow->flight.source.direction);
                    BowCombatRuntime::Impact(*bow, target, hit->hitPosition, {dir[0], dir[1], dir[2]}, hit->totalDamage, bowEpoch);
                };
                // Arrows and bolts retain launch stats and actual travel, without inheriting bow skill supports.
                const auto nativeShot = bow && bow->shot->nativeShot ? bow->shot : nullptr;
                const bool blackfire = nativeShot && nativeShot->weapon.blackfire;
                double aimedChanceInc = 0.0;
                if (nativeShot) {
                    if (nativeShot->unlinkedBow && nativeShot->repeatedShot)
                        hit->totalDamage *= static_cast<float>(nativeShot->attackDamageMult);
                    queueImpact();
                    if (nativeShot->weapon.aimedShot)
                        aimedChanceInc = 100.0 * Core::ProjectileDistanceScale(bow->flight.travel.Total());
                    bow.reset();
                }
                bool bowCritical = hit->flags.any(RE::HitData::Flag::kCritical);
                const RE::TESObjectWEAP* hitWeapon = hit->weapon;
                if (nativeShot && (!hitWeapon || hitWeapon->GetFormID() != nativeShot->weaponId))
                    hitWeapon = RE::TESForm::LookupByID<RE::TESObjectWEAP>(nativeShot->weaponId);
                if (!hitWeapon && sourceHandle && !bow && SaveLoad::WorldGemGeneration() == 1) {
                    const auto source = hit->sourceRef.get();
                    if (auto* arrow = source ? source->As<RE::ArrowProjectile>() : nullptr) {
                        hitWeapon = arrow->GetProjectileRuntimeData().weaponSource;
                    }
                }
                // M8: 모든 타격(사이클론·바닐라 근접·활·작업 큐 지연)에서 피해 전 첫 적대 스냅샷 선기록(결정 134, 140)
                const bool isRealHit = !hit->flags.any(RE::HitData::Flag::kPredictDamage);
                if (isRealHit) HitImpact::OnEngineHit(*target);
                const bool nonAllyContact = isRealHit && !SkillExecution::IsAllyOfPlayer(player, target);
                if (nonAllyContact) {
                    MonsterRuntime::NoteEngagedEnemy(target->GetFormID(), MonsterRuntime::EngagementSource::PlayerHit);  // 결정 185: 적 ES 표시의 마지막 교전 적
                }
                if (g_killTracker && isRealHit) {
                    g_killTracker->RecordFirstHitHostility(
                        target->GetFormID(), SkillExecution::IsHostileForFirstHitReward(target, player), !target->IsDead());
                }

                // M6: 사이클론 근접 타격 문맥 활성 시(38627+0x4A8) PoE 피해로 치환(결정 65, 66, 93)
                const bool isCycloneHit = siteIdx == 0 && t_cycloneCtx.active &&
                    (t_cycloneCtx.expectedTargetId == 0 || t_cycloneCtx.expectedTargetId == target->GetFormID());
                if (isCycloneHit) {
                    // 결정 66: physicalDamage가 0이면 (1 - percentBlocked)를 폴백 비율로 사용
                    const double engineRatio = (hit->physicalDamage > 1e-4f)
                        ? std::max(0.0, static_cast<double>(hit->totalDamage) / static_cast<double>(hit->physicalDamage))
                        : std::clamp(1.0 - static_cast<double>(hit->percentBlocked), 0.0, 1.0);
                    const double sneakMult = (hit->bonusHealthDamageMult > 0.0f)
                        ? static_cast<double>(hit->bonusHealthDamageMult)
                        : 1.0;
                    const double replaced = std::max(0.0, t_cycloneCtx.convertedSkyrimDamage * engineRatio * sneakMult);
                    hit->totalDamage = static_cast<float>(replaced);
                    hit->flags.set(RE::HitData::Flag::kIgnoreCritical);
                }

                // P4b-4 R2(결정 320·321·393·395): 스킬 칸에 연결한 원본 일반·강공격의 보조 배율을 엔진 무기 피해에 곱한다.
                Core::SkillAilmentModifiers modifiers;
                const bool weaponHit = !explosion && !hit->flags.any(RE::HitData::Flag::kBash);
                // 결정 410: 스킬 칸에 연결한 원본 공격만 패시브의 피해 증가를 받는다.
                NativeAttackRuntime::AttackLink link;
                bool swordStrike = false;
                if (bow) link = { true, false, bow->shot->supports.dealNoElemental, bow->shot->supports.dealNoChaos,
                    bow->shot->supports.elementalPenetration ? bow->shot->supports.penetrationPct : Core::DamageTypeValues{},
                    bow->shot->supports.supportDamage };
                bool deferFreezeConsumption = false;
                const double rawWeaponDamage = hit->totalDamage;
                Core::WeaponHitScale weaponScale;  // 때린 무기의 옵션이 주는 배율과 유형별 몫(결정 554)
                double weaponCritBonusPct = 0.0;
                if (!explosion && !isCycloneHit && applyHere && isRealHit && hit->totalDamage > 0.0f) {
                    const auto stats = bow ? bow->shot->stats : nativeShot ? nativeShot->stats : g_statEngine->GetSnapshot();
                    const bool poe2 = stats && stats->poe2Passives;
                    const bool leftHand = hit->flags.any(RE::HitData::Flag::kLeftHand);
                    // 능력치는 지금 든 무기의 것이다. 때린 무기가 그 손에 그대로 있을 때만 옵션을 쓴다.
                    const bool held = poe2 && weaponHit && !bow && !sourceHandle && hitWeapon &&
                        Core::IsMeleeWeapon(EquipmentSync::ClassifyWeapon(hitWeapon).kind) && player->GetEquippedObject(leftHand) == hitWeapon;
                    const auto weapon = bow ? bow->shot->weapon : nativeShot ? nativeShot->weapon :
                        held ? stats->weaponLocal[leftHand ? 1 : 0] : Core::WeaponLocalStats{};
                    // 석궁은 스킬 칸에 연결할 수 없어, 석궁 전용 노드만 예외로 늘 붙는다.
                    const bool crossbow = !bow && (nativeShot || sourceHandle) && hitWeapon && hitWeapon->IsCrossbow();
                    const auto* nodes = poe2 && (bow || crossbow) ? &stats->passiveAilments.weapons[static_cast<std::size_t>(
                        bow ? Core::PassiveWeapon::Bow : Core::PassiveWeapon::Crossbow)] : nullptr;
                    // A sword skill becomes linked only after its cost and landing checks. Reuse
                    // the same roll if it raises the chance, without granting a second crit roll.
                    std::optional<double> criticalRoll;
                    const auto applyCritical = [&](double linkedPct) {
                        const auto critical = Core::NativeWeaponCritical(*stats, weapon, nodes, aimedChanceInc,
                            linkedPct, held && stats->twoHandMelee);
                        if (bowCritical) {
                            hit->totalDamage *= static_cast<float>(critical.engineDamageMult);
                        } else if (critical.chancePct > 0.0 && (!bow || !bow->shot->gemStats)) {
                            const int forced = CombatHooks::GetTestCritOverride();
                            if (forced < 0 && !criticalRoll) criticalRoll = RollUnit() * 100.0;
                            if (forced >= 0 ? forced == 1 : *criticalRoll < critical.chancePct) {
                                bowCritical = true;
                                hit->totalDamage *= static_cast<float>(critical.addedDamageMult);
                            }
                        }
                    };
                    if (poe2) {
                        weaponCritBonusPct = weapon.critDamageBonusPct;
                        applyCritical(bow ? bow->shot->supports.supportDamage.linkedCritIncPct :
                            held ? NativeAttackRuntime::MeleeCritInc(*hit, *stats) : 0.0);
                    }
                    if (bow) {
                        weaponScale = bow->shot->weaponHit;
                        if (poe2) hit->totalDamage *= static_cast<float>(stats->NativeAttackFactor(false, false, bow->flight.travel.Total() / 100.0));
                        hit->totalDamage = static_cast<float>(hit->totalDamage * BowCombatRuntime::DamageScale(*bow, bowCritical));
                        // Preserve the original impact order except when the hit itself will consume Freeze.
                        deferFreezeConsumption = bow->canConsumeFreeze && hit->totalDamage > 0.0f && !bow->shot->MarksOnly();
                        if (!deferFreezeConsumption) queueImpact();
                        if (bow->shot->MarksOnly()) {
                            // The engine arrow only marks the spot. Falling arrows and merged fragments deal the damage.
                            hit->totalDamage = 0;
                            return;
                        }
                    } else {
                        double attack = NativeAttackRuntime::PlayerWeaponHitMultiplier(target, *hit, bowCritical, &modifiers, &link, generation);
                        if (held && attack > 0.0 && !target->IsDead() && !SkillExecution::IsAllyOfPlayer(player, target)) {
                            link.warcry = NativeAttackRuntime::MeleeWarcry(*hit, generation);
                            const bool nativeLinked = link.connected;
                            attack *= SwordSkillRuntime::OnMeleeHit(target, *hit, bowCritical, modifiers, link, *stats, generation, link.warcry);
                            swordStrike = !nativeLinked && link.connected;
                            if (!bowCritical && !nativeLinked && link.connected && link.supportDamage.linkedCritIncPct > 0.0)
                                applyCritical(link.supportDamage.linkedCritIncPct);
                        }
                        if (poe2 && link.connected) attack *= stats->NativeAttackFactor(true, leftHand);
                        if (nativeShot) weaponScale = nativeShot->weaponHit;
                        else if (held) weaponScale = stats->NativeWeaponHit(weapon, link.connected);
                        // On 1.0 melee hits, only physical damage left after conversion and gains
                        // receives Heavy Swing. Preserve the older weapon calculation otherwise.
                        if (!(poe2 && stats->passiveAilments.choiceRules && link.connected && hitWeapon && hitWeapon->IsMelee()))
                            weaponScale.byType[static_cast<std::size_t>(Core::DamageType::Physical)] *= std::exchange(link.physicalDamageMult, 1.0);
                        if (nodes) {
                            weaponScale.Increase(nodes->damageIncPct, nodes->physicalDamageIncPct);
                            weaponScale.speed *= std::max(0.1, 1.0 + nodes->speedIncPct / 100.0);
                        }
                        hit->totalDamage = static_cast<float>(hit->totalDamage * weaponScale.Damage() * attack);
                    }
                    if (!bow && sourceHandle && hitWeapon && hitWeapon->IsBow())
                        BowShotRuntime::RecordDamage(sourceHandle, target->GetFormID(), nullptr, rawWeaponDamage,
                            hit->totalDamage, bowCritical);
                }

                // 5단계(결정 163, 164) + 검수 C2: task_queue(siteIdx==7) 2중 적용 차단(siteIdx < 7)
                if (applyHere && isRealHit && hit->totalDamage > 0.0f) {
                    const auto current = g_statEngine->GetSnapshot();
                    const auto launchStats = bow ? bow->shot->stats : nativeShot ? nativeShot->stats : nullptr;
                    const auto* snap = launchStats ? launchStats.get() :
                        isCycloneHit && t_cycloneCtx.snapshot ? t_cycloneCtx.snapshot : current.get();
                    // Original weapon contacts are resolved here exactly once. The
                    // direct-damage powers snapshot their own ambush at activation.
                    if (weaponHit && snap && snap->gemGeneration == 1 && (hitWeapon || bow || nativeShot ||
                            isCycloneHit || !sourceHandle) && nonAllyContact && !target->IsDead()) {
                        hit->totalDamage *= static_cast<float>(DaggerSkillRuntime::WeaponAmbushFactor(generation,
                            bow || nativeShot || (hitWeapon && (hitWeapon->IsBow() || hitWeapon->IsCrossbow()))));
                    }
                    const bool connected = link.connected && snap && snap->poe2Passives;
                    if (const auto shot = bow ? bow->shot : nativeShot; shot && shot->empowerment)
                        link.warcry = *shot->empowerment;
                    // R4: 전령 효과 피해의 기반(결정 396)과 초과 피해 계산에 쓸, 우리 처리 전 엔진 피해와 적중 전 생명.
                    const double attackDamage = hit->totalDamage;
                    const auto* targetValues = target->AsActorValueOwner();
                    const double heraldLifeBefore =
                        targetValues ? static_cast<double>(targetValues->GetActorValue(RE::ActorValue::kHealth)) : 0.0;
                    // 상태이상 역산의 입력은 대상 쪽 증폭(감전·희귀 대상 추가 피해) 전 값이다.
                    // 지속 피해 틱이 DealDirectSkillDamage에서 같은 증폭을 다시 받으므로, 여기서 넣으면 두 번 곱해진다.
                    double baseHitDmg = attackDamage;
                    double physicalFraction = isCycloneHit ? t_cycloneCtx.physicalDamageFraction : 1.0;
                    const auto* hitTypes = isCycloneHit ? t_cycloneCtx.hitTypes : nullptr;
                    std::optional<Core::DamagePacket> convertedVanillaHit;
                    std::optional<Core::DamagePacket> weaponAilmentBasis;
                    const bool maceWeapon = hitWeapon && hit->flags.any(RE::HitData::Flag::kLeftHand) ?
                        hitWeapon->GetWeaponType() == RE::WEAPON_TYPE::kOneHandMace : snap && snap->mainHandMace;
                    const bool projectileWeapon = bow || nativeShot || (hitWeapon && (hitWeapon->IsBow() || hitWeapon->IsCrossbow()));
                    const bool plainMelee = snap && snap->poe2Passives && weaponHit && !sourceHandle &&
                        !projectileWeapon && !isCycloneHit && !swordStrike && hitWeapon && hitWeapon->IsMelee();
                    const bool avatarFire = (plainMelee || swordStrike) && !modifiers.holyflameStrike &&
                        (connected ? link.nativeAncestralFire : RallyRuntime::AncestralActive(generation));
                    double aftershockOpeningExtra = 0.0;
                    Core::MeleeDistanceDamage aftershockDistance;
                    double openingLife = 0.0;
                    double skillDamage = attackDamage;  // 여진과 치명타 에너지가 쓰는, 대상 조건을 더하기 전 적중 피해
                    std::optional<Core::DamagePacket> skillTypes;
                    std::optional<Core::TargetAilmentHitDamage> repeatConditions;
                    Core::TargetCriticalBonus repeatCritical;
                    if (connected) {
                        const bool convertsType = snap->passiveAilments.convertToFirePct > 0.0 || snap->passiveAilments.dealOnlyFire;
                        const auto* gem = bow && bow->shot->gemStats ? &*bow->shot->gemStats : nullptr;
                        Core::DamagePacket base;
                        if (gem) base = Core::BowPrimaryAilmentPacket(*gem, attackDamage, bow->shot->supports, weaponScale);
                        else base = bow ? bow->shot->WeaponPacket(weaponScale, attackDamage) : weaponScale.Split(attackDamage);
                        if (modifiers.holyflameStrike) Core::ConvertHolyflame(base);
                        else if (avatarFire) Core::ConvertCombust(base, 0.0, 0);
                        const auto crit = bow ? bow->criticalHit.targetBonus : bowCritical ?
                            Core::EngineWeaponTargetCritical(*snap, false, weaponCritBonusPct) : Core::TargetCriticalBonus{};
                        if (!projectileWeapon && weaponHit && hitWeapon && hitWeapon->IsMelee()) {
                            repeatConditions.emplace();
                            repeatCritical = crit;
                        }
                        auto native = ResolveNativeHit(target, base, *snap,
                            { .attack = true, .melee = !projectileWeapon, .projectile = projectileWeapon, .area = link.slam,
                              .channelling = gem && gem->snipe.has_value(),
                              .offHand = hit->flags.any(RE::HitData::Flag::kLeftHand),
                              .piercedEnemies = bow ? static_cast<double>(bow->flight.piercedEnemies) : 0.0,
                              .supportDamage = link.supportDamage, .warcry = link.warcry, .physicalMore = link.physicalDamageMult },
                            false, maceWeapon, link.noElemental, link.noChaos, crit, nullptr,
                            repeatConditions ? &*repeatConditions : nullptr);
                        skillDamage = native.beforeTarget.TotalAverage();
                        skillTypes = native.beforeTarget;
                        aftershockOpeningExtra = native.aftershockOpeningExtra;
                        aftershockDistance = native.aftershockDistance;
                        openingLife = native.openingLife;
                        if (gem && !convertsType) {
                            // 활 젬의 주 화살은 젬의 원소가 아니라 쏜 무기의 유형으로 맞는다.
                            native.hit = Core::BowPrimaryHitPacket(native.hit, base, bow->shot->WeaponPacket(weaponScale, attackDamage));
                        }
                        baseHitDmg = native.hit.TotalAverage();
                        convertedVanillaHit = native.hit;
                        weaponAilmentBasis = native.ailments;
                        physicalFraction = Core::PhysicalDamageFraction(*convertedVanillaHit);
                        hitTypes = &*convertedVanillaHit;
                    } else if (!isCycloneHit && snap && snap->poe2Passives &&
                        (avatarFire || modifiers.holyflameStrike || weaponScale.HasElemental() || (nativeShot && nativeShot->IceConversion() > 0) ||
                         link.warcry.firePct > 0 || link.warcry.chaosPct > 0 ||
                         snap->passiveAilments.convertToFirePct > 0.0 || snap->passiveAilments.dealOnlyFire)) {
                        convertedVanillaHit = nativeShot ? nativeShot->WeaponPacket(weaponScale, baseHitDmg) : weaponScale.Split(baseHitDmg);
                        modifiers.blackfireBolt = blackfire;
                        if (modifiers.holyflameStrike) Core::ConvertHolyflame(*convertedVanillaHit);
                        else if (avatarFire) Core::ConvertCombust(*convertedVanillaHit, 0.0, 0);
                        Core::ConvertGlobalHitDamage(*convertedVanillaHit, snap->passiveAilments, false);
                        link.warcry.Apply(*convertedVanillaHit, snap->dealNoElemental, snap->passiveAilments.dealOnlyFire);
                        if (snap->passiveAilments.dealOnlyFire) {
                            Core::RestrictToFire(*convertedVanillaHit);
                        }
                        baseHitDmg = convertedVanillaHit->TotalAverage();
                        physicalFraction = Core::PhysicalDamageFraction(*convertedVanillaHit);
                        hitTypes = &*convertedVanillaHit;
                    }
                    const double shockMultiplier = AilmentRuntime::ShockDamageMultiplier(target->GetFormID());
                    // Apply after deriving the ailment basis. Secondary projectiles use their own path.
                    const double proximity = connected && bow ?
                        Core::ProjectileHitFactor(snap->passiveAilments.Proximity(), bow->flight.travel.Total()) : 1.0;
                    const double chainedHit = bow ? baseHitDmg * Core::BowAfterChainDamageMult(*bow) : baseHitDmg;
                    if (bow) {
                        // Observe the actual change to the hit, excluding target-specific and proximity bonuses.
                        const double applied = baseHitDmg > 0.0 ? chainedHit / baseHitDmg : 1.0;
                        BowShotRuntime::RecordDamage(sourceHandle, target->GetFormID(), &*bow, rawWeaponDamage,
                            attackDamage * applied, bowCritical, skillDamage);
                    }
                    const double beforeArmourBreak = chainedHit * proximity * shockMultiplier;
                    double dmg = snap && snap->poe2Passives ? beforeArmourBreak :
                        CombatHooks::DamageWithEnemyArmourBreak(target, beforeArmourBreak, physicalFraction, false, generation);
                    if (snap && snap->incDamageVsRarePct > 0.0) {
                        if (const auto prof = MonsterRuntime::GetProfileCopy(target->GetFormID());
                            prof && prof->rarity == Core::MonsterRarity::Rare) {
                            dmg *= (1.0 + snap->incDamageVsRarePct / 100.0);
                        }
                    }
                    if (current && current->passiveAilments.allyPresenceArmour > 0 && target != player) {
                        const double physical = hitTypes ? dmg * physicalFraction :
                            std::min(dmg, static_cast<double>(hit->physicalDamage) * std::clamp(1.0 - hit->percentBlocked, 0.0, 1.0));
                        dmg = mitigateAlly(*current, dmg, physical);
                    }
                    const auto monRes = MonsterRuntime::ApplyPlayerHitToMonster(
                        target->GetFormID(), dmg, Core::DamageType::Physical, false,
                        target, SkillExecution::GetDifficultyMultiplier(false), generation,
                        hitTypes, false, true, snap, isCycloneHit ? &t_cycloneCtx.penetrationPct : &link.penetrationPct,
                        weaponHit, shockMultiplier);
                    // Snipe may consume Freeze for its burst. Resolve the direct hit against the frozen enemy first.
                    if (deferFreezeConsumption) queueImpact();
                    hit->totalDamage = static_cast<float>(std::max(0.0, monRes.EngineDamage()));
                    if (snap && snap->passiveAilments.choiceRules) {
                        // ES was already consumed. The copied engine hit may apply health damage later or never.
                        if (monRes.chaosAbsorbedByEs > 0.0)
                            WarcryRuntime::OnChaosDamage(target, monRes.ChaosLoss(0.0, SkillExecution::GetDifficultyMultiplier(false)), generation);
                        bloodLoss = { monRes, false, generation, true };
                    }
                    if (isCycloneHit && t_cycloneCtx.outDamageBeforeDifficulty) {
                        *t_cycloneCtx.outDamageBeforeDifficulty = monRes.remainingHealthDamage + monRes.absorbedByEs;
                    }
                    if (isCycloneHit && t_cycloneCtx.outPhysicalBeforeDifficulty)
                        *t_cycloneCtx.outPhysicalBeforeDifficulty = monRes.PhysicalDealt();
                    if (!isCycloneHit && !SkillExecution::IsAllyOfPlayer(player, target) &&
                        (monRes.remainingHealthDamage > 0 || monRes.absorbedByEs > 0)) {
                        PassiveRuntime::RecordHit({ target, bowCritical, true, snap, generation, openingLife });
                        if (snap && weaponHit && !sourceHandle && hitWeapon && hitWeapon->IsMelee()) {
                            RallyRuntime::OnMeleeHit(target, link.warcry,
                                swordStrike || !hit->flags.any(RE::HitData::Flag::kPowerAttack));
                        }
                    }
                    if (hit->flags.any(RE::HitData::Flag::kLeftHand)) modifiers.hand = Core::AttackHand::Off;
                    if (connected && weaponHit && !SkillExecution::IsAllyOfPlayer(player, target) &&
                        (monRes.remainingHealthDamage > 0 || monRes.absorbedByEs > 0))
                        PassiveRuntime::RecordAttackRecovery(*snap, modifiers.hand, Core::MapSystem::EstimateVanillaHitPoe(
                            monRes.PhysicalDealt(), snap->exileLevel, *g_dataPack) *
                            AilmentRuntime::VanillaHitDamageScale(snap->exileLevel), generation);
                    if (!explosion && !sourceHandle && (isCycloneHit || (hitWeapon && !hitWeapon->IsBow())) &&
                        !hit->flags.any(RE::HitData::Flag::kBash) && !SkillExecution::IsAllyOfPlayer(player, target) &&
                        (monRes.remainingHealthDamage > 0 || monRes.absorbedByEs > 0))
                        PassiveRuntime::Record(Core::PassiveCondition::MeleeHit, generation);
                    std::optional<Core::DamagePacket> ailments = weaponAilmentBasis ? weaponAilmentBasis : convertedVanillaHit;
                    Core::WeaponAilmentElements skillElements;
                    const bool gemShot = bow && bow->shot->gemStats;
                    if (gemShot && !connected)
                        ailments = Core::BowPrimaryAilmentPacket(*bow->shot->gemStats, attackDamage, bow->shot->supports, weaponScale);
                    if (ailments && (monRes.remainingHealthDamage > 0.0 || monRes.absorbedByEs > 0.0))
                        skillElements = gemShot ? Core::WeaponAilmentElements::FromHit(*ailments) : Core::WeaponAilmentElements::ShareOf(*ailments);
                    if (bow) modifiers = Core::BowPrimaryAilmentModifiers(bow->shot->gemStats, bow->shot->supports);
                    // Reserve this contact before publishing its splash. If the
                    // attack does not queue an ailment the local ticket just expires.
                    auto pendingAilments = link.hitOrder.WaitForAilments();
                    if (explosion || (!bow && !nativeShot && !isCycloneHit && (!hitWeapon || hit->flags.any(RE::HitData::Flag::kBash)))) {
                        NativeAttackRuntime::NoteOtherDamage(target->GetFormID(), false);  // 밀치기·폭발·함정은 무기 공격 적중이 아니다
                    } else {
                        // 엔진은 이 뒤에 난이도 배율을 곱해 생명을 깎는다(결정 53).
                        if (link.splashRadius > 0)
                            NativeAttackRuntime::QueueSplash(target, link, weaponScale.Split(attackDamage), bowCritical, maceWeapon,
                                hit->flags.any(RE::HitData::Flag::kLeftHand), current, generation);
                        // 전령의 기반은 물리 보조 배율까지 곱한 엔진 피해다(결정 396). 위에서 미뤄 둔 배율을 여기서 넣는다.
                        auto heraldScale = weaponScale;
                        heraldScale.byType[static_cast<std::size_t>(Core::DamageType::Physical)] *= link.physicalDamageMult;
                        const double heraldDamage = weaponScale.Damage() > 0.0 ? attackDamage * heraldScale.Damage() / weaponScale.Damage() : attackDamage;
                        NativeAttackRuntime::NoteWeaponHit(target, heraldDamage, heraldLifeBefore,
                            monRes.remainingHealthDamage * SkillExecution::GetDifficultyMultiplier(false),
                            bow ? bow->shot->weaponId : nativeShot ? nativeShot->weaponId : !isCycloneHit && hitWeapon ? hitWeapon->GetFormID() : 0, skillElements,
                            bow || (hitWeapon && hitWeapon->IsBow()) ? sourceHandle : 0, bowEpoch,
                            snap && snap->passiveAilments.onslaughtOnAxeKillChancePct > 0.0 &&
                                (isCycloneHit ? snap->mainHandAxe : hitWeapon && EquipmentSync::ClassifyWeapon(hitWeapon).IsAxe()),
                            connected, skillDamage, aftershockOpeningExtra,
                            connected && snap ? snap->passiveAilments.OpeningLifeGain() : 0.0, skillTypes ? &*skillTypes : hitTypes,
                            aftershockDistance, link.hitOrder);
                    }
                    if (monRes.absorbedByEs > 1e-4) {
                        // 검수 M3: 적 ES가 사이클론 타격을 100% 흡수해도 CoC·상태이상 발동 경로에 적중 전달
                        if (siteIdx == 0 && t_cycloneCtx.active && t_cycloneCtx.outAbsorbedByMonsterEs) {
                            *t_cycloneCtx.outAbsorbedByMonsterEs = true;
                        }
                        if (monRes.remainingHealthDamage <= 1e-4 && g_killTracker) {
                            // 적 ES가 100% 흡수해 체력 감소가 0이어도 KillTracker 처치 기여 확정(검수 설계)
                            g_killTracker->ConfirmDamageContribution(target->GetFormID(), monRes.absorbedByEs);
                        }
                    }

                    // N-1: 바닐라 근접·활 타격(사이클론 제외)의 상태 이상 경로.
                    if (!t_cycloneCtx.active) {
                        if (hitWeapon && hit->flags.any(RE::HitData::Flag::kLeftHand))
                            modifiers.offHandMace = hitWeapon->GetWeaponType() == RE::WEAPON_TYPE::kOneHandMace;
                        modifiers.projectile = bow || nativeShot || (sourceHandle && hitWeapon && (hitWeapon->IsBow() || hitWeapon->IsCrossbow()));
                        modifiers.rageMeleeHit = weaponHit && !sourceHandle && !projectileWeapon;
                        if (modifiers.rageMeleeHit && hitWeapon && snap && snap->passiveAilments.choiceRules) {
                            const auto& local = snap->weaponLocal[static_cast<std::size_t>(modifiers.hand)];
                            if ((local.flatArmourBreak > 0 || local.sunderChancePct > 0) &&
                                player->GetEquippedObject(modifiers.hand == Core::AttackHand::Off) == hitWeapon) {
                                modifiers.weaponArmourBreak = local.flatArmourBreak;
                                modifiers.weaponSunderChancePct = local.sunderChancePct;
                            }
                        }
                        if (modifiers.rageMeleeHit && hitWeapon && snap && snap->rageParameters.maximum > 0) {
                            modifiers.rageAxeHit = EquipmentSync::ClassifyWeapon(hitWeapon).IsAxe();
                        }
                        // Echoes inherit the confirmed hand, local weapon modifiers and the exact launch snapshot.
                        if (snap && snap == current.get() && !isCycloneHit && weaponHit && !sourceHandle &&
                            hitWeapon && hitWeapon->IsMelee() && !SkillExecution::IsAllyOfPlayer(player, target) &&
                            (monRes.remainingHealthDamage > 0 || monRes.absorbedByEs > 0)) {
                            SwordSkillRuntime::OnWeaponContact(target, *hit, *snap, generation,
                                baseHitDmg, baseHitDmg * physicalFraction, connected && skillTypes ? &*skillTypes : hitTypes,
                                bowCritical, link, modifiers, current, repeatConditions ? &*repeatConditions : nullptr, repeatCritical);
                        }
                        const auto& hitStats = pendingAilments && snap == current.get() ? current : launchStats;
                        QueueVanillaHitAilments(Core::VanillaHitSource::Attack, target, baseHitDmg, bowCritical,
                            snap, monRes, generation, ailments ? &*ailments : nullptr, true, modifiers,
                            bow ? bow->shot->projectileAilmentChanceIncPct : 0.0,
                            bow ? bow->shot->supports.penetrationPct : link.penetrationPct, hitStats, std::move(pendingAilments));
                        if (bow && bowCritical && !SkillExecution::IsAllyOfPlayer(player, target) &&
                            (monRes.remainingHealthDamage > 0.0 || monRes.absorbedByEs > 0.0)) {
                            MetaRuntime::ReportCrit(target, skillDamage, true);
                        }
                    }
                }
                return;
            }

            // 6단계(검수 C-2 + Minor #1): siteIdx==7(task_queue) 포함 탈출 진행 중 무효화 + 지연 치명타 가로채기
            if (target->IsPlayerRef() && siteIdx == 7) {
                if (MapDeviceRuntime::IsDeathEscapeInFlight()) {
                    if (hit->totalDamage > 0.0f && !hit->flags.any(RE::HitData::Flag::kPredictDamage)) {
                        g_mapPhysicalDeathClamps.fetch_add(1, std::memory_order_relaxed);
                        g_mapPhysicalDeathRepeatClamps.fetch_add(1, std::memory_order_relaxed);
                    }
                    hit->totalDamage = 0.0f;
                    return;
                }
                if (!target->IsDead() && !target->IsInKillMove() &&
                    !hit->flags.any(RE::HitData::Flag::kPredictDamage) &&
                    hit->totalDamage > 0.0f && MapDeviceRuntime::IsPlayerInActiveMapCell()) {
                    const double diffMult7 = SkillExecution::GetDifficultyMultiplier(true);
                    const auto* pav = player->AsActorValueOwner();
                    const double curHp = pav ? static_cast<double>(pav->GetActorValue(RE::ActorValue::kHealth)) : 100.0;
                    if (MapDeviceRuntime::TryInterceptLethalHitFromHook(curHp,
                            static_cast<double>(hit->totalDamage) * diffMult7, generation, aggressor ? aggressor->GetFormID() : 0)) {
                        g_mapPhysicalDeathClamps.fetch_add(1, std::memory_order_relaxed);
                        hit->totalDamage = 0.0f;
                    }
                }
                return;
            }

            // (B) 플레이어가 타격을 받는 경로(siteIdx 0..6; 7=task_queue는 위에서 탈출 가드 후 제외)
            if (target->IsPlayerRef() && siteIdx < 7) {
                if (target->IsDead() || target->IsInKillMove() || hit->flags.any(RE::HitData::Flag::kPredictDamage)) {
                    return;
                }
                if (MapDeviceRuntime::IsDeathEscapeInFlight()) {
                    if (hit->totalDamage > 0.0f) {
                        g_mapPhysicalDeathClamps.fetch_add(1, std::memory_order_relaxed);
                        g_mapPhysicalDeathRepeatClamps.fetch_add(1, std::memory_order_relaxed);
                    }
                    hit->totalDamage = 0.0f;
                    return;
                }

                float explRatio = 1.0f;
                if (siteIdx == 1) {  // explosion
                    if (t_lastExplHit == hit) {
                        explRatio = t_lastExplRatio;
                    }
                    t_lastExplHit = nullptr;
                    t_lastExplRatio = 1.0f;
                }

                double preBlock = (hit->physicalDamage > 1e-4f)
                    ? static_cast<double>(hit->physicalDamage) * static_cast<double>(explRatio) *
                          std::clamp(1.0 - static_cast<double>(hit->percentBlocked), 0.0, 1.0)
                    : static_cast<double>(hit->totalDamage);

                const auto snap = g_statEngine->GetSnapshot();
                if (!snap) {
                    return;
                }
                if (snap->gemGeneration == 1 && !explosion && !sourceHandle && aggressor && !aggressor->IsPlayerRef() &&
                    hit->flags.any(RE::HitData::Flag::kBlocked, RE::HitData::Flag::kBlockWithWeapon) &&
                    !SkillExecution::IsAllyOfPlayer(player, aggressor.get()) && CanApplyCombatEffects(generation))
                    SwordSkillRuntime::OnBlock(aggressor.get(), *hit, generation);
                if (snap->gemGeneration == 1 && !explosion && aggressor && !aggressor->IsPlayerRef() &&
                    hit->flags.any(RE::HitData::Flag::kBlocked) &&
                    !SkillExecution::IsAllyOfPlayer(player, aggressor.get()) && CanApplyCombatEffects(generation))
                    CrushRuntime::OnBlock(aggressor.get(), *hit, generation);
                // A successful Skyrim guard can absorb the entire hit before the separate PoE block roll.
                // Record only the active-block condition here, never grant on-block recovery twice.
                if (snap->poe2Passives && snap->passiveAilments.choiceRules &&
                    hit->flags.any(RE::HitData::Flag::kBlocked, RE::HitData::Flag::kBlockWithWeapon) &&
                    snap->passiveAilments.conditional &&
                    snap->passiveAilments.conditional->groups.contains({ Core::PassiveCondition::ShieldBlock, Core::kRecentlySeconds }))
                    PassiveRuntime::Record(Core::PassiveCondition::ShieldBlock, generation);
                Core::MonsterOutgoingModifier monOut{};
                bool critical = hit->flags.any(RE::HitData::Flag::kCritical);
                if (aggressor && !aggressor->IsPlayerRef()) {
                    monOut = MonsterRuntime::GetOutgoingModifier(aggressor->GetFormID());
                    preBlock *= monOut.damageMultiplier;
                    // N-2 + 6단계 지도 치명타 수치 반영: Deadly(치명) 몬스터 치명타 확률
                    if (monOut.isDeadly) {
                        const double critProb = monOut.DeadlyCritChance();
                        if (RollUnit() < critProb) {
                            preBlock *= Core::IncomingMonsterCritMultiplier(*snap, true);
                            critical = true;
                        }
                    }
                }
                // C-22, N-3: 플레이어가 적 감전 상태면 받는 피해 증폭
                preBlock *= AilmentRuntime::PlayerShockDamageMultiplier();

                if (!std::isfinite(preBlock) || preBlock <= 0.0) {
                    return;
                }

                // 1) PoE 회피 판정(결정 72, 170: 유배자 레벨 기준)
                const double acc = g_dataPack->MonsterAccuracy(snap->exileLevel);
                const auto distance = IncomingDistance(player, aggressor.get());
                if (!explosion && (DaggerSkillRuntime::RedirectToShade(aggressor.get(), preBlock, generation) ||
                    RetinueRuntime::Intercept(aggressor.get(), preBlock, generation))) {
                    hit->totalDamage = 0.0f;
                    PostHudNotice(generation, "공격 가로막음");
                    return;
                }
                if (snap->evasion > 0.0) {
                    const double hitChance = std::max(Core::EvasionHitChance(EvasiveBuffRuntime::PlayerEvasion(*snap),
                        acc * AccuracyFactor(*snap, aggressor.get(), distance)),
                        1.0 - snap->maximumEvadePct / 100.0);
                    if (RollUnit() >= hitChance && (!snap->unluckyEvade || RollUnit() >= hitChance)) {
                        hit->totalDamage = 0.0f;
                        PostHudNotice(generation, "회피");
                        return;
                    }
                }

                if (snap->poe2Passives && (snap->physicalThorns > 0 || snap->openingThornsExtra > 0) &&
                    !explosion && siteIdx != 1 && !sourceHandle &&
                    (!hit->weapon || (!hit->weapon->IsBow() && !hit->weapon->IsCrossbow()))) {
                    CombatHooks::QueueMeleeThorns(aggressor.get(), *snap, generation);
                }

                // 2) PoE 공격 막기 판정(결정 73)
                const bool blocked = (hit->flags.any(RE::HitData::Flag::kBlocked) && CrushRuntime::ActiveBlock(generation)) ||
                    (snap->attackBlockChance > 0.0 && RollUnit() * 100.0 < snap->attackBlockChance);
                const double blockPass = blocked ? Core::BlockedHitDamageFraction(*snap) : 1.0;
                if (blocked) {
                    PostHudNotice(generation, "막음");
                    if (blockPass == 0.0) {
                        PassiveRuntime::RecordBlock(player, *snap, g_esPool, aggressor.get(), generation);
                        hit->totalDamage = 0.0f;
                        return;
                    }
                }

                // 결정 185: 회피·막음을 지난 실제 피격만 적 ES 표시의 마지막 교전 적으로 기록한다(아군의 오발 제외).
                const bool enemyHit = aggressor && !aggressor->IsPlayerRef() && !SkillExecution::IsAllyOfPlayer(player, aggressor.get());
                if (enemyHit) {
                    if (preBlock > 0) {
                        if (siteIdx == 0 && hit->weapon && hit->percentBlocked == 0 && hit->totalDamage > 0 &&
                            snap->poe2Passives && snap->passiveAilments.choiceRules && snap->passiveAilments.avoidLightStun > 0 &&
                            !hit->flags.any(RE::HitData::Flag::kBash, RE::HitData::Flag::kTimedBash,
                                RE::HitData::Flag::kExplosion, RE::HitData::Flag::kBlocked, RE::HitData::Flag::kBlockWithWeapon) &&
                            Core::LightHitStagger(hit->stagger))
                            hit->stagger = 0;
                        PassiveRuntime::RecordIncomingHit(player, *snap, aggressor->GetFormID(), generation);
                        if (snap->passiveAilments.choiceRules)
                            NativeAttackRuntime::GainReckoning(snap->passiveAilments.reckoningWhenHit, generation);
                    }
                    MonsterRuntime::NoteEngagedEnemy(aggressor->GetFormID(), MonsterRuntime::EngagementSource::IncomingHit);
                }

                // 3) PoE 물리 방어 + N-2 적 추가 원소 피해 + 기대 방어 되돌림 환산 (결정 170: 유배자 레벨)
                Core::StatSnapshot effectiveSnap = *snap;
                ApplyPendingCharmBonuses(effectiveSnap);
                const bool gen1 = snap->gemGeneration == 1 && SaveLoad::WorldGemGeneration() == 1;
                if (gen1) {
                    const double injection = g_testArmourInjection.load(std::memory_order_relaxed);
                    if (injection != 0.0 && SaveLoad::IsTestSessionOpen()) {
                        effectiveSnap.armour += injection;
                    }
                }
                Core::PhysicalHitContext context{0.0, distance};
                if (g_esPool && effectiveSnap.passiveAilments.guardNodes.physicalEnergyShieldPct > 0) {
                    const auto pool = g_esPool->Snapshot();
                    if (pool.max > 0.0)
                        context.energyShieldPoe = effectiveSnap.poeMaxEnergyShield * std::clamp(pool.current / pool.max, 0.0, 1.0);
                }
                double postDefense = Core::ConvertDefensePhysicalHit(
                    preBlock, effectiveSnap.exileLevel, effectiveSnap, *g_dataPack, *g_config, context);
                // 6단계 지도 취약(Vulnerability) 모드: 플레이어 받는 물리 피해 +%
                if (effectiveSnap.inActiveMap && effectiveSnap.activeMapMods.playerPhysTakenIncPct > 0.0 && postDefense > 0.0) {
                    postDefense *= (1.0 + effectiveSnap.activeMapMods.playerPhysTakenIncPct / 100.0);
                }
                const double physicalPostDefense = postDefense;
                if (monOut.extraFireRatio > 0.0) {
                    postDefense += Core::ConvertDefenseResistDamage(
                        preBlock * monOut.extraFireRatio, Core::DamageType::Fire,
                        effectiveSnap.exileLevel, effectiveSnap, *g_dataPack, *g_config);
                }
                if (monOut.extraColdRatio > 0.0) {
                    postDefense += Core::ConvertDefenseResistDamage(
                        preBlock * monOut.extraColdRatio, Core::DamageType::Cold,
                        effectiveSnap.exileLevel, effectiveSnap, *g_dataPack, *g_config);
                }
                if (monOut.extraLightningRatio > 0.0) {
                    postDefense += Core::ConvertDefenseResistDamage(
                        preBlock * monOut.extraLightningRatio, Core::DamageType::Lightning,
                        effectiveSnap.exileLevel, effectiveSnap, *g_dataPack, *g_config);
                }

                if (!CanApplyCombatEffects(generation)) {
                    return;
                }
                const bool notifyMitigation = gen1 && !blocked && !hit->flags.any(RE::HitData::Flag::kBlocked, RE::HitData::Flag::kBlockWithWeapon);
                const auto mitigation = notifyMitigation || effectiveSnap.passiveAilments.preventedPhysicalLifeRecoupPct > 0.0 ?
                    Core::EstimatePhysicalMitigationPoe(preBlock, effectiveSnap.exileLevel, effectiveSnap, *g_dataPack, *g_config, context) :
                    Core::PhysicalMitigationPoe{};
                if (notifyMitigation) {
                    BuffRuntime::ReportPhysicalMitigated(mitigation.poeMitigated);
                    // 직접 공격 호출 자리에는 근접과 화살이 함께 들어온다(결정 68).
                    // 아군의 오타격은 한기의 방어구 단계를 쓰지 않는다(폭발 피해도 아군에게는 걸러진다).
                    if (siteIdx == 0 && aggressor && !SkillExecution::IsAllyOfPlayer(player, aggressor.get()) &&
                        (!hit->weapon || (!hit->weapon->IsBow() && !hit->weapon->IsCrossbow()))) {
                        BuffRuntime::ReportMeleeHitOnPlayer(aggressor.get());
                    }
                    const auto testArcher = g_testArrowAttacker.load(std::memory_order_acquire);
                    if (testArcher != 0 && siteIdx == 0 && aggressor && testArcher == aggressor->GetFormID() &&
                        !hit->flags.any(RE::HitData::Flag::kBash) && SaveLoad::IsTestSessionOpen()) {
                        // 버프 판정과 따로 피격을 확인한다. 무기 없이 들어온 화살도 조사한다.
                        const auto source = hit->sourceRef.get();
                        if ((source && source->GetFormType() == RE::FormType::ProjectileArrow) ||
                            (hit->weapon && (hit->weapon->IsBow() || hit->weapon->IsCrossbow()))) {
                            g_testArrowHits.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                }
                // 4) 편향 → 가드 → 에너지 실드 → MoM → 저체력 수호의 참
                const double diffMult = SkillExecution::GetDifficultyMultiplier(true);
                double remainingRaw = postDefense * blockPass;
                const double deflectChance = Core::DeflectionChance(EvasiveBuffRuntime::DeflectionRating(*snap), acc);
                const bool natural = !blocked && deflectChance > 0.0 &&
                    (RollUnit() < deflectChance || (snap->luckyDeflect && RollUnit() < deflectChance));
                const bool deflected = !blocked && remainingRaw > 0.0 && aggressor && !aggressor->IsPlayerRef()
                    ? PassiveRuntime::ResolveDeflection(*snap, natural, generation) : natural;
                if (deflected) {
                    remainingRaw *= 1.0 - Core::DeflectionReduction(*snap, critical);
                }
                if (enemyHit && remainingRaw > 0.0) {
                    if (snap->passiveAilments.guardNodes.recentElementMaxPct > 0) {
                        if (monOut.extraFireRatio > 0) NoteElement(Core::DamageType::Fire, generation);
                        if (monOut.extraColdRatio > 0) NoteElement(Core::DamageType::Cold, generation);
                        if (monOut.extraLightningRatio > 0) NoteElement(Core::DamageType::Lightning, generation);
                    }
                    AilmentRuntime::IntimidateWhenHit(aggressor.get(), snap->passiveAilments, generation);
                }

                // C-22, N-3: 방어와 편향을 지난 타격이 최대 체력의 5% 이상이면 출혈을 판정한다.
                if (!blocked && remainingRaw > 0.0 && !(deflected && snap->passiveAilments.deflectPreventsBleed)) {
                    const auto* pav = player->AsActorValueOwner();
                    const double pMaxHp = snap->poe2Passives ? player->GetActorValueMax(RE::ActorValue::kHealth) :
                        (pav ? pav->GetPermanentActorValue(RE::ActorValue::kHealth) : 100.0);
                    const bool meetsThreshold = effectiveSnap.passiveAilments.choiceRules
                        ? Core::PlayerHitMeetsAilmentThreshold(remainingRaw, pMaxHp, effectiveSnap, Core::DamageType::Physical,
                            g_esPool ? g_esPool->Snapshot().max : 0.0, player->GetActorValueMax(RE::ActorValue::kMagicka))
                        : Core::PlayerHitMeetsAilmentThreshold(remainingRaw, pMaxHp);
                    if (meetsThreshold && RollUnit() < 0.20) {
                        const auto ailOut = AilmentRuntime::TryApplyEnemyAilmentToPlayer(Core::AilmentKind::Bleed, remainingRaw, generation);
                        if (ailOut.purifyingCharmTriggered) {
                            EnqueueCharmBonusSync(generation, "[참] 정화의 참 자동 발동! (출혈 해제·면역)");
                        }
                    }
                }
                remainingRaw *= effectiveSnap.passiveAilments.DamageTakenFactor();
                if (g_skillSystem) {
                    const auto guard = g_skillSystem->AbsorbWithGuardShield(remainingRaw, diffMult, false);
                    remainingRaw = guard.remainingRawDamage;
                    if (guard.brokeNow) {
                        EnqueueMoltenShellBreakEffects(generation, guard.reflectedFireSkyrim);
                    }
                }
                remainingRaw = TotemRuntime::Redirect(player, effectiveSnap, remainingRaw, diffMult, generation);
                const double damageBeforePools = remainingRaw;
                if (g_esPool && CanApplyCombatEffects(generation)) {
                    const double bypass = Core::PlayerDamageBypassingEnergyShield(remainingRaw, effectiveSnap);
                    const auto absorb = g_esPool->AbsorbDamage(remainingRaw - bypass, diffMult, false);
                    remainingRaw = bypass + absorb.remainingRawDamage;
                }
                if (blocked) PassiveRuntime::RecordBlock(player, *snap, g_esPool, aggressor.get(), generation);
                remainingRaw = ApplyMindOverMatterIfActive(remainingRaw, diffMult, effectiveSnap, player, generation, true);
                remainingRaw = PassiveRuntime::ResolveLifeLoss(effectiveSnap, player, remainingRaw, diffMult, true, generation);
                remainingRaw = RunicWardRuntime::Protect(effectiveSnap, player, remainingRaw, diffMult, generation, MapDeviceRuntime::DeathHealthLine(generation));
                TryTriggerBastionOnProjectedLowLife(generation, player, remainingRaw, diffMult);

                // 6단계(검수 C-2): 지도·결투장 내부 치명타 가로채기(난이도 배율 diffMult 반영, 발동 시 피해 0.0f 클램프)
                if (remainingRaw > 0.0 && MapDeviceRuntime::IsPlayerInActiveMapCell()) {
                    const auto* pav = player->AsActorValueOwner();
                    const double curHp = pav ? static_cast<double>(pav->GetActorValue(RE::ActorValue::kHealth)) : 100.0;
                    if (MapDeviceRuntime::TryInterceptLethalHitFromHook(
                            curHp, remainingRaw * diffMult, generation, aggressor ? aggressor->GetFormID() : 0)) {
                        g_mapPhysicalDeathClamps.fetch_add(1, std::memory_order_relaxed);
                        hit->totalDamage = 0.0f;
                        return;
                    }
                }
                if (enemyHit && notifyMitigation && damageBeforePools > 0.0 && CanApplyCombatEffects(generation))
                    EvasiveBuffRuntime::OnHit(*snap, generation);
                if (damageBeforePools > 0 && aggressor && !aggressor->IsPlayerRef() &&
                    !SkillExecution::IsAllyOfPlayer(player, aggressor.get())) {
                    PassiveRuntime::RecordRageHit(effectiveSnap, effectiveSnap.passiveAilments.rageWhenHit, true, generation);
                }
                if (effectiveSnap.poe2Passives) {
                    const double physicalFraction = postDefense > 0.0 ? physicalPostDefense / postDefense : 0.0;
                    PassiveRuntime::RecordRecoup(player, effectiveSnap, { damageBeforePools * diffMult, physicalFraction,
                        1.0 - physicalFraction, mitigation.poeMitigated, deflected }, generation);
                }
                hit->totalDamage = static_cast<float>(std::max(0.0, remainingRaw));
            }
        }

        template <std::size_t SiteIdx>
        struct ApplyHitHook
        {
            static void Thunk(RE::Actor* target, RE::HitData* hit)
            {
                if constexpr (SiteIdx == 0) {
                    // 무기 스킬이 스스로 준 타격. 피해 계산은 끝나 있다(결정 581).
                    const auto strike = originalAddr.load(std::memory_order_acquire);
                    if (strike != 0 && SkillExecution::LandBlow(target, hit,
                            [&] { reinterpret_cast<void (*)(RE::Actor*, RE::HitData*)>(strike)(target, hit); })) return;
                }
                BloodLossRuntime::Damage bloodLoss;
                MinionHitObservation minion;
                try {
                    ProcessApplyHit(SiteIdx, target, hit, bloodLoss, &minion);
                } catch (...) {
                    minion = {};
                    bloodLoss = {};
                }
                MeleeProbe::RecordHitOut(SiteIdx, hit);
                const auto orig = originalAddr.load(std::memory_order_acquire);
                if (orig != 0) {
                    using Fn = void (*)(RE::Actor*, RE::HitData*);
                    const BloodLossRuntime::Observation observation(target,
                        BloodLossRuntime::RouteHit(target, hit, SiteIdx == 7, bloodLoss));
                    reinterpret_cast<Fn>(orig)(target, hit);
                    if (minion.victim) {
                        try { minion.Confirm(); } catch (...) {}
                    }
                }
            }

            static inline std::atomic<std::uintptr_t> originalAddr{ 0 };
        };

        template <std::size_t SiteIdx>
        bool InstallApplyHitSite()
        {
            const auto& spec = Addresses::kAeApplyHitSites[SiteIdx];
            const auto site = REL::ID(spec.id).address() + spec.offset;
            std::uintptr_t preTarget = 0;
            if (!ReadRel32Target(site, REL::ID(Addresses::kAeApplyHitId).address(), preTarget)) {
                SKSE::log::warn("CombatHooks: ApplyHit site '{}' (ID {}+0x{:X}) target mismatch or invalid E8; skipped.",
                    spec.name, spec.id, spec.offset);
                return false;
            }
            auto& trampoline = SKSE::GetTrampoline();
            if (trampoline.free_size() < 14) {
                SKSE::log::error("CombatHooks: insufficient trampoline space for ApplyHit '{}'.", spec.name);
                return false;
            }
            ApplyHitHook<SiteIdx>::originalAddr.store(preTarget, std::memory_order_release);
            const auto previous = trampoline.write_call<5>(site, ApplyHitHook<SiteIdx>::Thunk);
            ApplyHitHook<SiteIdx>::originalAddr.store(previous, std::memory_order_release);
            return WasRel32CallInstalled(site, previous);
        }

        // ---- 2. 폭발 비율 훅 (44004+0xC1 -> 44016) ----
        struct ExplosionStepsHook
        {
            static void Thunk(RE::HitData* hit)
            {
                const float totalBefore = hit ? hit->totalDamage : 0.0f;
                const auto orig = originalAddr.load(std::memory_order_acquire);
                if (orig != 0) {
                    using Fn = void (*)(RE::HitData*);
                    reinterpret_cast<Fn>(orig)(hit);
                }
                if (!hit) {
                    t_lastExplHit = nullptr;
                    t_lastExplRatio = 1.0f;
                    return;
                }
                const auto target = hit->target.get();
                if (target && target->IsPlayerRef()) {
                    t_lastExplHit = hit;
                    t_lastExplRatio = (totalBefore > 1e-4f)
                        ? std::clamp(hit->totalDamage / totalBefore, 0.0f, 10.0f)
                        : 1.0f;
                }
            }
            static inline std::atomic<std::uintptr_t> originalAddr{ 0 };
        };

        // ---- 3. AddTarget::SetEffectiveness (34547+0x656 -> 34052) ----
        // 플레이어나 동료에게 적이 건 저주에 남는 효과. 플레이어가 저주에 면역이면 0, 신성화 지대 안이면 절반이다.
        double CurseEffect(const RE::ActiveEffect& effect, RE::Actor* target)
        {
            if (!CombatHooks::IsCurse(*effect.spell, *effect.effect->baseEffect)) return 1.0;
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto caster = effect.GetCasterActor();
            if (!caster || SkillExecution::IsAllyOfPlayer(player, caster.get()) || !SkillExecution::IsAllyOfPlayer(player, target)) return 1.0;
            const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            if (target == player && stats && stats->passiveAilments.immuneToCurses > 0.0) return 0.0;
            const double ground = AilmentRuntime::OnConsecratedGround(target) ? 0.5 : 1.0;
            const auto reduction = target == player && stats ? stats->passiveAilments.guardNodes.curseReductionPct : 0.0;
            return ground * std::max(0.0, 1.0 - reduction / 100.0);
        }

        // 방어도, 저항, 공격 피해
        [[nodiscard]] bool IsCurseValue(RE::ActorValue value)
        {
            using Value = RE::ActorValue;
            constexpr std::array values{ Value::kDamageResist, Value::kResistFire, Value::kResistFrost, Value::kResistShock, Value::kResistMagic,
                Value::kPoisonResist, Value::kAttackDamageMult, Value::kMeleeDamage, Value::kUnarmedDamage };
            return std::ranges::contains(values, value);
        }

        // 저주를 left만큼만 남긴다. 한 효과가 능력치 둘을 깎으면 저주인 쪽만 줄인다.
        void WeakenCurse(RE::ActiveEffect& effect, double left)
        {
            constexpr float kBlockedSec = 0.1f;
            constexpr double kNearlyNone = 1e-4;
            const auto& data = effect.effect->baseEffect->data;
            auto* dual = data.archetype == RE::EffectArchetypes::ArchetypeID::kDualValueModifier ?
                skyrim_cast<RE::DualValueModifierEffect*>(&effect) : nullptr;
            const bool first = IsCurseValue(data.primaryAV), second = dual && IsCurseValue(data.secondaryAV);
            if (dual && second && !first) {
                dual->secondaryAVWeight *= static_cast<float>(left);
            } else if (dual && first && !second) {
                // 둘째 능력치는 크기 × 비중만큼 깎인다. 크기를 줄인 만큼 비중을 늘려 둘째는 그대로 둔다.
                const auto kept = static_cast<float>(std::max(left, kNearlyNone));
                effect.magnitude *= kept;
                dual->secondaryAVWeight /= kept;
            } else {
                effect.magnitude *= static_cast<float>(left);
                if (left <= 0.0) effect.duration = kBlockedSec;  // 막은 효과는 목록에서도 곧 사라진다
            }
        }

        struct SetEffectivenessHook
        {
            static void Thunk(RE::ActiveEffect* self, float effectiveness, bool flag)
            {
                double curse = 1.0;
                try {
                    if (!MapDeviceRuntime::IsUninstallCleanupActive() &&
                        self && self->spell && self->effect && self->effect->baseEffect &&
                        self->effect->baseEffect->IsDetrimental()) {
                        auto* target = self->GetTargetActor();
                        if (target) curse = CurseEffect(*self, target);
                        if (target && target->IsPlayerRef()) {
                            float resMult = 1.0f;
                            if (self->spell->GetSpellType() != RE::MagicSystem::SpellType::kAbility &&
                                !self->spell->IgnoresResistance()) {
                                if (auto* mt = target->AsMagicTarget()) {
                                    resMult = mt->CheckResistance(self->spell, self->effect, self->source);
                                }
                            }
                            const auto now = std::chrono::steady_clock::now();
                            std::scoped_lock lock(g_effectCacheMutex);
                            TrimEffectCacheLocked(now);
                            // 풀 주소 재사용 시 이전 효과의 판정이 남지 않도록 엔트리 전체를 새로 덮어쓴다.
                            EffectCacheEntry fresh;
                            fresh.uniqueId = self->usUniqueID;
                            fresh.spell = self->spell;
                            fresh.effect = self->effect;
                            fresh.hasSkyrimResist = true;
                            fresh.skyrimResistMult = resMult;
                            fresh.seen = now;
                            g_effectCache[self] = fresh;
                        } else if (target && !target->IsPlayerRef() && !TotemRuntime::IsTotem(target) && g_killTracker &&
                            self->effect->baseEffect && self->effect->baseEffect->IsDetrimental()) {
                            // Q-4: 바닐라 주문·마법부여 첫 피해 적용(35086)보다 앞선 SetEffectiveness에서 사전 적대 선기록
                            if (const auto caster = self->GetCasterActor(); caster && caster->IsPlayerRef()) {
                                g_killTracker->RecordFirstHitHostility(
                                    target->GetFormID(), SkillExecution::IsHostileForFirstHitReward(target, caster.get()),
                                    !target->IsDead());
                            }
                        }
                    }
                } catch (...) {
                }

                const auto orig = originalAddr.load(std::memory_order_acquire);
                if (orig != 0) {
                    using Fn = void (*)(RE::ActiveEffect*, float, bool);
                    reinterpret_cast<Fn>(orig)(self, effectiveness, flag);
                }
                if (curse < 1.0) {
                    WeakenCurse(*self, curse);
                    g_cursesReduced.fetch_add(1, std::memory_order_relaxed);
                }
            }
            static inline std::atomic<std::uintptr_t> originalAddr{ 0 };
        };

        // ---- 4. 받는 마법 피해 (ValueModifierEffect::ModifyActorValue, ID 35086) ----
        // 효과의 ActorValue 변경을 실행하는 자리다. AddTarget의 크기/저항 계산이나 HitData 예측과는 별개다.
        struct MagicDamageMapping
        {
            Core::DamageType type = Core::DamageType::Fire;
            bool useAverageElemental = false;
        };

        MagicDamageMapping ClassifyMagicDamage(const RE::EffectSetting* baseEffect) noexcept
        {
            if (!baseEffect) {
                return { Core::DamageType::Fire, true };
            }
            switch (baseEffect->data.resistVariable) {
                case RE::ActorValue::kResistFire:
                    return { Core::DamageType::Fire, false };
                case RE::ActorValue::kResistFrost:
                    return { Core::DamageType::Cold, false };
                case RE::ActorValue::kResistShock:
                    return { Core::DamageType::Lightning, false };
                case RE::ActorValue::kPoisonResist:
                case RE::ActorValue::kResistDisease:
                    return { Core::DamageType::Chaos, false };
                default:
                    return { Core::DamageType::Fire, true };
            }
        }

        float ProcessMagicModifyActorValue(
            RE::ValueModifierEffect* self,
            RE::Actor* actor,
            float value,
            RE::ActorValue av,
            BloodLossRuntime::Damage& bloodLoss, MinionHitObservation& minion)
        {
            const auto generation = CombatHooks::CombatGeneration();
            const auto bowEpoch = BowCombatRuntime::Epoch();
            if (!self || !actor || !(value < 0.0f)) {
                return value;
            }
            if (MapDeviceRuntime::IsUninstallCleanupActive()) {
                return value;
            }
            const auto actualAv = (av == RE::ActorValue::kNone) ? self->actorValue : av;
            // 결정 83: 냉기·전격의 지구력·매지카 몫은 건드리지 않고 체력 몫만 PoE 방어 적용
            if (actualAv != RE::ActorValue::kHealth) {
                return value;
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return value;
            }

            const auto* baseEffect = self->effect ? self->effect->baseEffect : nullptr;
            const bool recoversOnExpiry = baseEffect &&
                baseEffect->data.flags.all(RE::EffectSetting::EffectSettingData::Flag::kRecover);
            if (TotemRuntime::IsTotem(actor)) {
                const auto attacker = self->GetCasterActor();
                if (!recoversOnExpiry && baseEffect && baseEffect->IsDetrimental() &&
                    (!attacker || !SkillExecution::IsAllyOfPlayer(player, attacker.get())))
                    TotemRuntime::Hit(actor, -static_cast<double>(value), ClassifyMagicDamage(baseEffect).type, generation);
                return 0.0f;
            }

            if (baseEffect && baseEffect->IsDetrimental() && !recoversOnExpiry) {
                const auto caster = self->GetCasterActor();
                if (caster && caster.get() != player && g_statEngine) {
                    const auto stats = g_statEngine->GetSnapshot();
                    if (stats) value *= static_cast<float>(PassiveRuntime::AllyDamageFactor(player, caster.get(), actor, *stats, false));
                    if (stats && stats->gemGeneration == 1 && stats->passiveAilments.choiceRules && !actor->IsPlayerRef()) {
                        const bool channel = self->spell && self->spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
                        const bool poison = (self->spell && self->spell->GetSpellType() == RE::MagicSystem::SpellType::kPoison) ||
                            baseEffect->data.resistVariable == RE::ActorValue::kPoisonResist;
                        if (!Core::IsMagicDamageOverTime(true, channel, poison, self->effect->effectItem.duration > 0, self->elapsedSeconds))
                            minion.Watch(player, caster.get(), actor, generation);
                    }
                }
            }
            // (A) 플레이어가 적에게 거는 바닐라 주문·마법부여·독: 사전 적대 선기록 + C-23 승격 적 ES/감전/희귀 증폭 반영
            if (!actor->IsPlayerRef()) {
                const auto caster = self->GetCasterActor();
                if (caster.get() != player && self->spell && self->spell->GetSpellType() == RE::MagicSystem::SpellType::kEnchantment &&
                    self->elapsedSeconds <= Core::BowEnchantmentHits::kWindowSec && SaveLoad::IsTestSessionOpen()) {
                    SKSE::log::info("BowEnchant 엔진 비플레이어 효과: 대상 {:08X} caster {:08X} 출처 {:08X} 마법부여 {:08X}",
                        actor->GetFormID(), caster ? caster->GetFormID() : 0, self->source ? self->source->GetFormID() : 0, self->spell->GetFormID());
                }
                if (caster && caster.get() == player) {
                    const RE::FormID targetId = actor->GetFormID();
                    if (g_killTracker) {
                        g_killTracker->RecordFirstHitHostility(
                            targetId, SkillExecution::IsHostileForFirstHitReward(actor, player), !actor->IsDead());
                    }
                    // 결정 81·172: kRecover(만료 때 엔진이 원래 크기로 되돌리는 일시 체력 감소)는 피해가 아니므로
                    // 생명 배율·ES·희귀도 보정을 걸지 않는다. 걸 때만 줄이면 되돌릴 때 체력이 늘어난 채 남는다.
                    if (baseEffect && baseEffect->IsDetrimental() && !recoversOnExpiry) {
                        RecordMagicProbeHit(targetId, self, static_cast<double>(-value));
                        if (!SkillExecution::IsAllyOfPlayer(player, actor)) {
                            MonsterRuntime::NoteEngagedEnemy(targetId, MonsterRuntime::EngagementSource::PlayerMagic,
                                self->spell ? self->spell->GetFormID() : 0, baseEffect->GetFormID());  // 결정 185: 적 ES 표시의 마지막 교전 적
                        }
                        const auto mapping = ClassifyMagicDamage(baseEffect);
                        double magDmg = static_cast<double>(-value);
                        // 검수 Minor 8: 저항 변수가 없는 마법은 평소에는 특정 원소로 취급하지 않는다.
                        auto monDmgType = mapping.useAverageElemental ? Core::DamageType::Count : mapping.type;
                        const auto* spell = self->spell;
                        const bool concentration = spell &&
                            spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
                        const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
                        const bool choiceRules = snap && snap->passiveAilments.choiceRules;
                        const auto spellType = spell ? std::optional{ spell->GetSpellType() } : std::nullopt;
                        const bool poison = spellType == RE::MagicSystem::SpellType::kPoison ||
                            baseEffect->data.resistVariable == RE::ActorValue::kPoisonResist;
                        const bool dot = Core::IsMagicDamageOverTime(choiceRules, concentration, poison,
                            self->effect->effectItem.duration > 0, self->elapsedSeconds);
                        if (dot && choiceRules && snap->passiveAilments.HasWitheringDisintegration()) return 0.0f;
                        // 무기 마법부여는 무기 적중의 일부로 보고 결정타 출처를 덮어쓰지 않는다.
                        if (!spell || spell->GetSpellType() != RE::MagicSystem::SpellType::kEnchantment) {
                            NativeAttackRuntime::NoteOtherDamage(targetId, dot);
                        }
                        // P4b-3(2026-12-01 관찰): 직격은 효과 경과 시간 0인 첫 호출이다. 그 뒤 호출은 화상 틱이다
                        // (특기로 지속 시간이 붙어 레코드 지속 시간 0인 효과도 틱을 낸다). 집중 주문은 프레임마다 호출된다.
                        const bool directHit = !dot && !concentration && self->elapsedSeconds <= 0.0f;
                        // 메타가 즉시 시전·복제 발사한 적중은 시전 출처가 즉시(kInstant)다. 스킬 칸 배율을 다시 곱하지 않는다(F7).
                        // 즉시 출처는 촉발 반복(오른손 시전자 CSI)이나 망토·위험 지대 파생 피해에서도 올 수 있으므로(미확인),
                        // 메타 발동 기록이 있을 때만 메타 발동분으로 보고, 없으면 스킬 칸 연결을 찾는다.
                        const auto metaAug = self->castingSource == RE::MagicSystem::CastingSource::kInstant
                            ? MetaRuntime::FindMetaFiredAug(spell) : std::nullopt;
                        const bool metaFired = metaAug.has_value();
                        // 방향 C(결정 296, Q2=A): PoE 스킬 칸에 바인딩된 스카이림 원본 주문이면
                        // 원본 피해를 존중하면서 PoE 보조 젬 배율·치명타·원소 관통(MonsterRuntime 경유)을 적용한다.
                        // 망토·위험 지대의 피해는 파생 주문이 주므로 파생 주문 표로 원래 연결을 찾는다(F7).
                        bool nativeIsCrit = false;
                        bool boundNativeDirect = false;
                        Core::DamageTypeValues nativeSkillPen{};
                        bool hasNativeSkillPen = false;
                        // 메타 발동분은 발동할 때 보조 피해 배율과 메타 피해 감소를 power·효과 값에 실었으므로 여기서는 곱하지 않고,
                        // 그 메타 연결의 치명타·관통만 쓴다(F7). 스킬 칸 연결은 지금처럼 배율까지 여기서 곱한다.
                        const auto boundSpell = metaFired ? std::nullopt : NativeSpellRuntime::FindBoundSpellForDamage(spell);
                        std::shared_ptr<NativeHitAccum> nativeHitGroup;
                        const Core::NativeSpellAugmentStats* augPtr = boundSpell && boundSpell->aug.valid ? &boundSpell->aug
                            : (metaAug && metaAug->valid ? &*metaAug : nullptr);
                        const RE::MagicItem* critKeySpell = boundSpell ? static_cast<const RE::MagicItem*>(boundSpell->spell) : spell;
                        // 결정 410: 연결한 주문만 아래에서 패시브의 피해 증가를 받는다.
                        const bool connected = augPtr && snap && snap->poe2Passives;
                        if (augPtr) {
                            const auto& aug = *augPtr;
                            if (!metaFired) {
                                magDmg *= aug.damageMult;
                            }
                            if (snap && snap->poe2Passives) magDmg *= (1.0 + snap->passiveAilments.rageSpellDamageMorePct / 100.0) * (1.0 + snap->passiveAilments.spellDamageMorePct / 100.0);
                            boundNativeDirect = directHit;
                            // 치명타·관통은 직격과 집중 주문 호출에만(화상 틱 제외). 직격은 한 시전에 한 번만 굴린다.
                            const bool critEligible = directHit || concentration;
                            const int forced = critEligible ? CombatHooks::GetTestCritOverride() : -1;
                            const auto [critChance, critBonusPct] = Core::ResolveNativeSpellCritical(aug, snap.get());
                            if (directHit) {
                                // 같은 시전의 효과 묶음에 든다(치명타 공유, 상태 이상·에너지는 묶음으로 한 번).
                                auto join = JoinNativeHitGroup(targetId, critKeySpell, baseEffect->GetFormID(), critChance, forced, generation);
                                nativeHitGroup = std::move(join.accum);
                                if (join.crit) {
                                    nativeIsCrit = true;
                                    magDmg *= (1.0 + critBonusPct / 100.0);
                                    if (monDmgType == Core::DamageType::Fire ||
                                        monDmgType == Core::DamageType::Cold ||
                                        monDmgType == Core::DamageType::Lightning) {
                                        CombatHooks::NotifyPlayerElementalCrit();
                                    }
                                }
                            } else if (concentration && (forced >= 0 || critChance > 0.0)) {
                                bool crit = false;
                                if (forced >= 0) {
                                    crit = forced == 1;
                                } else {
                                    // 집중 주문은 지금처럼 호출마다 굴린다(피해 기대값 유지).
                                    thread_local std::mt19937_64 concRng(0x504F4533ULL ^
                                        static_cast<std::uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
                                    std::uniform_real_distribution<double> u01(0.0, 100.0);
                                    crit = u01(concRng) < critChance;
                                }
                                if (crit) {
                                    nativeIsCrit = true;
                                    magDmg *= (1.0 + critBonusPct / 100.0);
                                    if (monDmgType == Core::DamageType::Fire ||
                                        monDmgType == Core::DamageType::Cold ||
                                        monDmgType == Core::DamageType::Lightning) {
                                        CombatHooks::NotifyPlayerElementalCrit();
                                    }
                                }
                            }
                            if (critEligible) {
                                for (std::size_t dt = 0; dt < aug.penetrationPct.size(); ++dt) {
                                    if (aug.penetrationPct[dt] > 0.0) {
                                        nativeSkillPen[dt] = aug.penetrationPct[dt];
                                        hasNativeSkillPen = true;
                                    }
                                }
                            }
                        }
                        // 결정 300·304: 상태 이상 크기(와 메타 에너지)는 보조 배율·치명타를 곱한 완화 전 피해로 낸다.
                        const auto impact = directHit && !dot && !poison && snap && snap->passiveAilments.choiceRules
                            ? ProjectileRuntime::CurrentNativeImpact(spell) : ProjectileRuntime::NativeImpact{};
                        double nativeAilmentRaw = magDmg;
                        double openingLife = 0.0;
                        std::optional<Core::DamagePacket> convertedHit;
                        std::optional<Core::DamagePacket> connectedAilments;  // 적중 피해에만 붙는 증가를 뺀 상태 이상 기준
                        bool bypassEs = false;
                        if (snap && snap->poe2Passives) {
                            const auto& passives = snap->passiveAilments;
                            if (poison) {
                                monDmgType = Core::DamageType::Chaos;
                                bypassEs = Core::ActiveRuleValues().energyShield.poisonBypasses;
                            }
                            if (passives.dealOnlyFire && (dot || poison) && monDmgType != Core::DamageType::Fire) {
                                return 0.0f;
                            }
                            const bool isFireSpell = monDmgType == Core::DamageType::Fire &&
                                spellType == RE::MagicSystem::SpellType::kSpell;
                            if (connected) {
                                auto kind = augPtr->hitKind;
                                kind.triggered = metaFired;
                                if (kind.projectile && directHit && !poison && passives.choiceRules &&
                                    passives.projectileHitDamagePerPiercePct != 0.0) {
                                    kind.piercedEnemies = impact.piercedEnemies;
                                }
                                // Damage, critical bonus and recovery share the first effect's pre-hit life for this victim.
                                const Core::PassiveFlags* preHitLife = nullptr;
                                Core::PassiveFlags life;
                                if (!dot && !poison && passives.choiceRules && (passives.OpeningBlowIncrease() != 0.0 ||
                                    passives.OpeningLifeGain() > 0.0 || (nativeIsCrit && passives.critBonusOpeningPct != 0.0))) {
                                    if (nativeHitGroup) {
                                        std::call_once(nativeHitGroup->sampleOpeningLife, [&] {
                                            nativeHitGroup->openingLife = PassiveRuntime::TargetLife(actor, true);
                                        });
                                        preHitLife = &nativeHitGroup->openingLife;
                                    } else {
                                        life = PassiveRuntime::TargetLife(actor, true);
                                        preHitLife = &life;
                                    }
                                }
                                if (nativeIsCrit && !dot && !poison && passives.choiceRules) {
                                    const auto bonus = Core::NativeSpellTargetCritical(*augPtr, *snap);
                                    if (nativeHitGroup) {
                                        // All effects in a cast hitting this actor share its pre-hit state.
                                        std::call_once(nativeHitGroup->sampleCriticalTarget, [&] {
                                            nativeHitGroup->criticalFactor = TargetCriticalFactor(actor, bonus, preHitLife);
                                        });
                                        magDmg *= nativeHitGroup->criticalFactor;
                                    } else {
                                        magDmg *= TargetCriticalFactor(actor, bonus, preHitLife);
                                    }
                                }
                                auto base = Core::NativeSpellBasePacket(monDmgType, magDmg);
                                if (dot || poison) {  // 지속 피해와 독은 유형 전환과 적중 조건 없이 증가만 받는다
                                    const auto increased = snap->nativeHits.IncreasedPct(kind);
                                    magDmg = 0.0;
                                    for (std::size_t i = 0; i < base.byType.size(); ++i)
                                        magDmg += base.byType[i].Average() * std::max(0.0, 1.0 + increased[i] / 100.0) *
                                            kind.supportDamage.Factor(static_cast<Core::DamageType>(i));
                                    nativeAilmentRaw = magDmg;
                                } else {
                                    const bool empowered = directHit && boundSpell &&
                                        NativeSpellRuntime::EmpowerDirectHit(base, *boundSpell, spell, self->castingSource, impact.tempest);
                                    const auto native = ResolveNativeHit(actor, base, *snap, kind, isFireSpell, false, false,
                                        augPtr->cannotPoison && monDmgType != Core::DamageType::Chaos, {}, preHitLife);
                                    magDmg = native.hit.TotalAverage();
                                    nativeAilmentRaw = native.ailments.TotalAverage();
                                    openingLife = native.openingLife;
                                    if (monDmgType != Core::DamageType::Count || kind.supportDamage.Active() || empowered) {
                                        // Keep the same typed basis for mitigation, impale and ailments.
                                        convertedHit = native.hit;
                                        connectedAilments = native.ailments;
                                    }
                                }
                            } else if (!dot && !poison && (passives.convertToFirePct > 0.0 || passives.dealOnlyFire ||
                                (isFireSpell && passives.convertFireSpellToChaosPct > 0.0))) {
                                convertedHit.emplace();
                                const auto sourceType = monDmgType == Core::DamageType::Count
                                    ? Core::DamageType::Physical : monDmgType;
                                convertedHit->byType[static_cast<std::size_t>(sourceType)] = { magDmg, magDmg };
                                Core::ConvertGlobalHitDamage(*convertedHit, passives, isFireSpell);
                                if (passives.dealOnlyFire) {
                                    Core::RestrictToFire(*convertedHit);
                                }
                                magDmg = convertedHit->TotalAverage();
                            }
                        }
                        const double shockMult = AilmentRuntime::ShockDamageMultiplier(targetId);
                        magDmg *= shockMult * impact.chainHitFactor;
                        if (snap && snap->incDamageVsRarePct > 0.0) {
                            if (const auto prof = MonsterRuntime::GetProfileCopy(targetId);
                                prof && prof->rarity == Core::MonsterRarity::Rare) {
                                magDmg *= (1.0 + snap->incDamageVsRarePct / 100.0);
                            }
                        }
                        const auto hitRes = MonsterRuntime::ApplyPlayerHitToMonster(
                            targetId, magDmg, monDmgType, bypassEs,
                            actor, SkillExecution::GetDifficultyMultiplier(false), generation,
                            convertedHit ? &*convertedHit : nullptr, dot || bypassEs, false, snap.get(),
                            hasNativeSkillPen ? &nativeSkillPen : nullptr, false, shockMult);
                        if (choiceRules && !SkillExecution::IsInPluginDirectDamage()) {
                            if (hitRes.chaosAbsorbedByEs > 0.0)
                                WarcryRuntime::OnChaosDamage(actor, hitRes.ChaosLoss(0.0, SkillExecution::GetDifficultyMultiplier(false)), generation);
                            bloodLoss = { hitRes, dot || bypassEs, generation, true };
                        }
                        if (directHit && spell && g_directHitProbeForTest.load(std::memory_order_acquire) &&
                            SaveLoad::IsTestSessionOpen()) {
                            RecordDirectHitForTest(targetId, { spell->GetFormID(), self->castingSource,
                                nativeAilmentRaw, hitRes.remainingHealthDamage, nativeIsCrit });
                        }
                        if (hitRes.absorbedByEs > 0.0 && g_killTracker) {
                            g_killTracker->ConfirmDamageContribution(targetId, hitRes.absorbedByEs);
                        }
                        if (!boundNativeDirect && (directHit || concentration) &&
                            (!spell || spell->GetSpellType() != RE::MagicSystem::SpellType::kEnchantment) &&
                            (hitRes.remainingHealthDamage > 0 || hitRes.absorbedByEs > 0) &&
                            !SkillExecution::IsAllyOfPlayer(player, actor))
                            PassiveRuntime::RecordHit({ actor, nativeIsCrit, false, snap.get(), generation, openingLife });
                        if (boundNativeDirect) {
                            // 결정 300: 연결된 원본 주문의 직격은 원소 상태 이상을 건다(지속 피해·집중 틱 제외[잠정]).
                            // 메타 에너지: 스킬 칸 연결의 직격만 치명타·상태 이상 에너지를 만든다(메타 발동분은 깊이 1 차단).
                            QueueBoundNativeHit(nativeHitGroup, actor, nativeAilmentRaw, monDmgType,
                                connectedAilments ? &*connectedAilments : convertedHit ? &*convertedHit : nullptr,
                                nativeIsCrit, snap.get(), hitRes, generation, !metaFired,
                                *augPtr, baseEffect->data.projectileBase != nullptr, openingLife);
                        } else {
                            // 지속 시간이 있는 마법부여는 매 틱 여기로 오므로 적중 직후의 호출만 본다.
                            if (spell && spell->GetSpellType() == RE::MagicSystem::SpellType::kEnchantment &&
                                self->elapsedSeconds <= Core::BowEnchantmentHits::kWindowSec &&
                                (monDmgType == Core::DamageType::Cold || monDmgType == Core::DamageType::Lightning)) {
                                // 패시브가 원소를 화염으로 바꾸면 남은 몫만 쓴다.
                                const double share = convertedHit && nativeAilmentRaw > 0.0
                                    ? convertedHit->byType[static_cast<std::size_t>(monDmgType)].Average() / nativeAilmentRaw : 1.0;
                                QueueWeaponEnchantmentAilment(actor, self->source, spell->GetFormID(),
                                    monDmgType, share, snap.get(), hitRes, generation, bowEpoch);
                            }
                            QueueVanillaHitAilments(Core::VanillaHitSource::MagicEffect, actor,
                                magDmg, nativeIsCrit, snap.get(), hitRes, generation);
                        }
                        return -static_cast<float>(std::max(0.0, hitRes.EngineDamage()));
                    }
                } else if (!recoversOnExpiry && MapDeviceRuntime::IsActiveArena4Boss(actor->GetFormID())) {
                    // 6단계(검수 C-5): 동료/NPC 마법도 4차 전직 보스 페이즈 하한을 건너뛰지 못하도록 동기 클램프
                    const double clamped = MapDeviceRuntime::FilterArena4BossIncomingDamage(
                        actor, static_cast<double>(-value), 1.0, generation);
                    return -static_cast<float>(std::max(0.0, clamped));
                }
                return value;
            }

            // (B) 플레이어가 받는 마법 피해
            if (actor->IsDead() || actor->IsInKillMove() ||
                !g_statEngine || !g_dataPack || !g_config || !g_dataPack->IsLoaded()) {
                return value;
            }
            if (MapDeviceRuntime::IsDeathEscapeInFlight()) {
                if (self->spell && baseEffect && baseEffect->IsDetrimental() && !recoversOnExpiry) {
                    g_mapMagicDeathClamps.fetch_add(1, std::memory_order_relaxed);
                    g_mapMagicDeathRepeatClamps.fetch_add(1, std::memory_order_relaxed);
                }
                return 0.0f;
            }
            if (!self->spell || !baseEffect) {
                // 6단계(검수 C-2): 주문/효과 정보 없는 마법·환경 체력 피해라도 지도 내부 치명타면 사망 가로채기 적용
                if (MapDeviceRuntime::IsPlayerInActiveMapCell()) {
                    const double diffMultEnv = SkillExecution::GetDifficultyMultiplier(true);
                    const auto* pav = player->AsActorValueOwner();
                    const double curHp = pav ? static_cast<double>(pav->GetActorValue(RE::ActorValue::kHealth)) : 100.0;
                    const auto caster = self->GetCasterActor();
                    if (MapDeviceRuntime::TryInterceptLethalHitFromHook(curHp,
                            static_cast<double>(-value) * diffMultEnv, generation, caster ? caster->GetFormID() : 0)) {
                        return 0.0f;
                    }
                }
                // 결정 77: 그 외 환경 피해는 엔진 그대로 둔다
                return value;
            }
            // 결정 81: kRecover(일시 체력 증가 만료 되돌림)은 피해로 보지 않는다
            if (recoversOnExpiry) {
                return value;
            }
            if (!baseEffect->IsDetrimental()) {
                return value;
            }

            const auto snap = g_statEngine->GetSnapshot();
            if (!snap) {
                return value;
            }

            // 3단계 Chaos Inoculation: 카오스 피해(독·질병)는 저항·ES 계산 전에 즉시 0 단락(ES 재충전 타이머 미초기화)
            const auto mapping = ClassifyMagicDamage(baseEffect);
            const bool isChaos = (mapping.type == Core::DamageType::Chaos);
            if (isChaos && snap->chaosImmune) {
                return 0.0f;
            }

            // 1) AddTarget::SetEffectiveness에서 기록한 스카이림 저항 배율 r 복원(동일성 키 일치 시에만 신뢰, 결정 71·78)
            float skyrimRes = 1.0f;
            bool hasCachedRes = false;
            {
                std::scoped_lock lock(g_effectCacheMutex);
                if (const auto it = g_effectCache.find(self); it != g_effectCache.end()) {
                    if (it->second.Matches(self)) {
                        it->second.seen = std::chrono::steady_clock::now();
                        if (it->second.hasSkyrimResist) {
                            skyrimRes = it->second.skyrimResistMult;
                            hasCachedRes = true;
                        }
                    } else {
                        // 풀 주소가 새 효과에 재사용됐으므로 낡은 엔트리를 즉시 폐기한다.
                        g_effectCache.erase(it);
                    }
                }
            }
            if (!hasCachedRes) {
                if (self->spell->GetSpellType() != RE::MagicSystem::SpellType::kAbility &&
                    !self->spell->IgnoresResistance()) {
                    if (auto* mt = actor->AsMagicTarget()) {
                        skyrimRes = mt->CheckResistance(self->spell, self->effect, self->source);
                    }
                }
            }

            double preResistD = static_cast<double>(-value);
            if (std::isfinite(skyrimRes) && skyrimRes > 1e-4f && skyrimRes < 10.0f) {
                preResistD /= static_cast<double>(skyrimRes);
            }
            const auto caster = self->GetCasterActor();
            const bool isConcentration =
                (self->spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration);
            const bool poison = self->spell->GetSpellType() == RE::MagicSystem::SpellType::kPoison ||
                baseEffect->data.resistVariable == RE::ActorValue::kPoisonResist;
            const bool isHit = !Core::IsMagicDamageOverTime(snap->passiveAilments.choiceRules, isConcentration,
                poison, self->effect->effectItem.duration > 0, self->elapsedSeconds);
            bool critical = false;
            if (caster && !caster->IsPlayerRef()) {
                const auto monOut = MonsterRuntime::GetOutgoingModifier(caster->GetFormID());
                preResistD *= monOut.damageMultiplier;
                if (monOut.isDeadly) {
                    const double critProb = monOut.DeadlyCritChance();
                    if (RollUnit() < critProb) {
                        preResistD *= Core::IncomingMonsterCritMultiplier(*snap, isHit);
                        critical = true;
                    }
                }
            }
            // C-22, N-3: 플레이어 감전 상태 시 받는 마법 피해 증폭
            preResistD *= AilmentRuntime::PlayerShockDamageMultiplier();

            // 2) 타격 vs 지속 피해 분류 및 회피·주문 막기·편향
            bool recordPartialBlock = false;
            double deflectPass = 1.0;
            bool blocked = false;
            bool firstRoll = false;
            bool deflected = false;
            if (isHit) {
                const double accuracy = g_dataPack->MonsterAccuracy(snap->exileLevel);
                const double hitChance = caster && !caster->IsPlayerRef() && snap->evasion > 0.0
                    ? std::max(Core::EvasionHitChance(EvasiveBuffRuntime::PlayerEvasion(*snap),
                        accuracy * AccuracyFactor(*snap, caster.get(), IncomingDistance(player, caster.get()))),
                        1.0 - snap->maximumEvadePct / 100.0) : 1.0;
                // Skyrim의 주문 발사도 AV 효과의 projectileBase를 사용한다.
                const auto* projectile = baseEffect->data.projectileBase;
                if (!projectile) {
                    if (const auto* launchEffect = self->spell->GetAVEffect()) {
                        projectile = launchEffect->data.projectileBase;
                    }
                }
                const bool isProjectile = projectile &&
                    (projectile->IsMissile() || projectile->IsGrenade() || projectile->IsArrow());
                const double blockChance = Core::SpellHitBlockChance(*snap, isProjectile);
                const double deflectChance = Core::DeflectionChance(EvasiveBuffRuntime::DeflectionRating(*snap), accuracy);
                const double deflectReduction = Core::DeflectionReduction(*snap, critical);
                if (isConcentration) {
                    // 연속 시전은 기존 막기·편향과 같이 기대 통과율로 반영한다.
                    preResistD *= Core::ApplyRollBias(hitChance, snap->unluckyEvade, false);
                    deflectPass -= Core::ApplyRollBias(deflectChance, snap->luckyDeflect, false) * deflectReduction;
                    const double blockProbability = blockChance / 100.0;
                    deflectPass = (1.0 - blockProbability) * deflectPass +
                        blockProbability * Core::BlockedHitDamageFraction(*snap);
                } else {
                    bool evaded = false;
                    {
                        const auto now = std::chrono::steady_clock::now();
                        std::scoped_lock lock(g_effectCacheMutex);
                        TrimEffectCacheLocked(now);
                        auto& entry = g_effectCache[self];
                        if (!entry.Matches(self)) {
                            entry = EffectCacheEntry{};
                            entry.uniqueId = self->usUniqueID;
                            entry.spell = self->spell;
                            entry.effect = self->effect;
                        }
                        entry.seen = now;
                        if (!entry.hasHitRoll) {
                            entry.hasHitRoll = true;
                            entry.spellEvaded = (isProjectile && (DaggerSkillRuntime::RedirectToShade(
                                caster.get(), preResistD, generation) ||
                                RetinueRuntime::Intercept(caster.get(), preResistD, generation))) || (hitChance < 1.0 && RollUnit() >= hitChance &&
                                (!snap->unluckyEvade || RollUnit() >= hitChance));
                            entry.spellBlocked = !entry.spellEvaded && blockChance > 0.0 &&
                                RollUnit() * 100.0 < blockChance;
                            const bool eligible = !entry.spellEvaded && !entry.spellBlocked;
                            const bool natural = eligible && deflectChance > 0.0 &&
                                (RollUnit() < deflectChance || (snap->luckyDeflect && RollUnit() < deflectChance));
                            entry.spellDeflected = eligible && preResistD > 0.0 && caster && !caster->IsPlayerRef()
                                ? PassiveRuntime::ResolveDeflection(*snap, natural, generation) : natural;
                            entry.hitPass = entry.spellEvaded ? 0.0 :
                                (entry.spellBlocked ? Core::BlockedHitDamageFraction(*snap) : 1.0) - (entry.spellDeflected ? deflectReduction : 0.0);
                            firstRoll = true;
                        }
                        evaded = entry.spellEvaded;
                        blocked = entry.spellBlocked;
                        deflected = entry.spellDeflected;
                    }
                    if (evaded || blocked) {
                        if (firstRoll) {
                            recordPartialBlock = blocked;
                            PostHudNotice(generation, evaded ? "회피" : "막음");
                        }
                        if (evaded) return 0.0f;
                        deflectPass = Core::BlockedHitDamageFraction(*snap);
                        if (deflectPass == 0.0) {
                            if (recordPartialBlock) PassiveRuntime::RecordBlock(player, *snap, g_esPool, caster.get(), generation);
                            return 0.0f;
                        }
                    }
                    if (deflected) {
                        deflectPass -= deflectReduction;
                    }
                }
            } else {
                // 첫 호출이 즉발 타격이었던 효과의 꼬리다. 처음부터 지속 피해였던 효과에는 판정 기록이 없다.
                std::scoped_lock lock(g_effectCacheMutex);
                if (const auto it = g_effectCache.find(self);
                    it != g_effectCache.end() && it->second.Matches(self) && it->second.hasHitRoll) {
                    deflectPass = it->second.hitPass;
                    if (deflectPass == 0.0) return 0.0f;
                }
            }

            // 결정 185: 막음을 지난 해로운 마법을 적 ES 표시의 마지막 교전 적으로 기록한다(아군의 마법 제외).
            if (const auto hitCaster = self->GetCasterActor();
                hitCaster && !hitCaster->IsPlayerRef() && !SkillExecution::IsAllyOfPlayer(player, hitCaster.get())) {
                if (isHit && preResistD * deflectPass > 0) {
                    PassiveRuntime::RecordIncomingHit(player, *snap, hitCaster->GetFormID(), generation);
                    if (snap->passiveAilments.choiceRules &&
                        self->spell->GetSpellType() != RE::MagicSystem::SpellType::kEnchantment)
                        NativeAttackRuntime::GainReckoning(snap->passiveAilments.reckoningWhenHit, generation,
                            hitCaster->GetFormID(), self->spell->GetFormID(), baseEffect->GetFormID());
                    AilmentRuntime::IntimidateWhenHit(hitCaster.get(), snap->passiveAilments, generation);
                }
                MonsterRuntime::NoteEngagedEnemy(hitCaster->GetFormID(), MonsterRuntime::EngagementSource::IncomingMagic,
                    self->spell ? self->spell->GetFormID() : 0, baseEffect ? baseEffect->GetFormID() : 0);
            }

            // 2.5) 5단계(결정 162) + 검수 M5/M6: 원소·카오스 피격 시 참 자동 발동 + 정화의 참(냉기) + 같은 프레임 연속 피격 보정
            if (!CanApplyCombatEffects(generation)) {
                return value;
            }
            Core::StatSnapshot effectiveSnap = *snap;
            if (Gen1CharmRuntime::Enabled() && isHit && preResistD * deflectPass > 0.0 &&
                !mapping.useAverageElemental) {
                using Trigger = Core::Gen1CharmTrigger;
                switch (mapping.type) {
                    case Core::DamageType::Fire: Gen1CharmRuntime::TryTrigger(Trigger::FireHit, generation); break;
                    case Core::DamageType::Cold: Gen1CharmRuntime::TryTrigger(Trigger::ColdHit, generation); break;
                    case Core::DamageType::Lightning: Gen1CharmRuntime::TryTrigger(Trigger::LightningHit, generation); break;
                    case Core::DamageType::Chaos: Gen1CharmRuntime::TryTrigger(Trigger::ChaosHit, generation); break;
                    default: break;
                }
            }
            if (preResistD * deflectPass > 0.0 && CanApplyCombatEffects(generation) &&
                g_charmSystem && g_config->enableCharms && Core::ActiveContentFeatures().charms &&
                !mapping.useAverageElemental) {
                if (g_charmSystem->TryTriggerOnIncomingDamage(mapping.type, true)) {
                    switch (mapping.type) {
                        case Core::DamageType::Fire:
                            EnqueueCharmBonusSync(generation, "[참] 루비 참 자동 발동! (+25% 화염 저항)");
                            break;
                        case Core::DamageType::Cold:
                            EnqueueCharmBonusSync(generation, "[참] 사파이어 참 자동 발동! (+25% 냉기 저항)");
                            break;
                        case Core::DamageType::Lightning:
                            EnqueueCharmBonusSync(generation, "[참] 토파즈 참 자동 발동! (+25% 번개 저항)");
                            break;
                        case Core::DamageType::Chaos:
                            EnqueueCharmBonusSync(generation, "[참] 자수정 참 자동 발동! (+25% 카오스 저항)");
                            break;
                        default:
                            break;
                    }
                }
            }
            // 방금 켜진 참뿐 아니라 같은 프레임 직전 타격에서 켜진 참 보너스도 모두 즉시 반영(검수 M6)
            ApplyPendingCharmBonuses(effectiveSnap);

            // 3) PoE 저항 + PoE 3.30 인내 원소 피해 감소 + 유배자 레벨 기준 기대 저항 되돌림(결정 71, 74, 142, 170)
            double postDefense = 0.0;
            if (mapping.useAverageElemental) {
                Core::StatSnapshot avgSnap = effectiveSnap;
                avgSnap.fireResist = (effectiveSnap.fireResist + effectiveSnap.coldResist + effectiveSnap.lightningResist) / 3.0;
                avgSnap.maxFireResist = (effectiveSnap.maxFireResist + effectiveSnap.maxColdResist + effectiveSnap.maxLightningResist) / 3.0;
                avgSnap.armourAppliesPct[static_cast<std::size_t>(Core::DamageType::Fire)] =
                    (effectiveSnap.armourAppliesPct[static_cast<std::size_t>(Core::DamageType::Fire)] +
                     effectiveSnap.armourAppliesPct[static_cast<std::size_t>(Core::DamageType::Cold)] +
                     effectiveSnap.armourAppliesPct[static_cast<std::size_t>(Core::DamageType::Lightning)]) / 3.0;
                postDefense = Core::ConvertDefenseResistDamage(
                    preResistD, Core::DamageType::Fire, effectiveSnap.exileLevel, avgSnap, *g_dataPack, *g_config, isHit);
            } else {
                postDefense = Core::ConvertDefenseResistDamage(
                    preResistD, mapping.type, effectiveSnap.exileLevel, effectiveSnap, *g_dataPack, *g_config, isHit);
            }

            // 4) 편향 → 가드 → 에너지 실드 → MoM → 저체력 수호의 참
            if (!CanApplyCombatEffects(generation)) {
                return value;
            }
            const double diffMult = SkillExecution::GetDifficultyMultiplier(true);
            double finalRaw = postDefense * deflectPass;
            // C-22, N-3: 유효 원소 마법 타격(최대 체력의 5% 이상) 시 적->플레이어 상태이상(점화·냉각/빙결·감전) 적용
            // (정화의 참은 실제 동결/냉각이 발생할 유효 냉기 타격에서만 발동하여 충전 낭비 방지)
            if (isHit && !blocked && !mapping.useAverageElemental && finalRaw > 0.0) {
                if (snap->passiveAilments.guardNodes.recentElementMaxPct > 0)
                    NoteElement(mapping.type, generation);
                const auto* pav = player->AsActorValueOwner();
                const double pMaxHp = snap->poe2Passives ? player->GetActorValueMax(RE::ActorValue::kHealth) :
                    (pav ? pav->GetPermanentActorValue(RE::ActorValue::kHealth) : 100.0);
                const double maxEs = g_esPool ? g_esPool->Snapshot().max : 0.0;
                const double maxMana = effectiveSnap.passiveAilments.indomitableWill
                    ? player->GetActorValueMax(RE::ActorValue::kMagicka) : 0.0;
                if (Core::PlayerHitMeetsAilmentThreshold(finalRaw, pMaxHp, effectiveSnap, mapping.type, maxEs, maxMana)) {
                    if (mapping.type == Core::DamageType::Cold) {
                        const auto ailOut = AilmentRuntime::TryApplyEnemyAilmentToPlayer(Core::AilmentKind::Freeze, finalRaw, generation);
                        if (ailOut.purifyingCharmTriggered) {
                            EnqueueCharmBonusSync(generation, "[참] 정화의 참 자동 발동! (빙결·출혈 면역)");
                        }
                    } else if (mapping.type == Core::DamageType::Fire && RollUnit() < 0.25) {
                        (void)AilmentRuntime::TryApplyEnemyAilmentToPlayer(Core::AilmentKind::Ignite, finalRaw, generation);
                    } else if (mapping.type == Core::DamageType::Lightning && RollUnit() < 0.25) {
                        (void)AilmentRuntime::TryApplyEnemyAilmentToPlayer(Core::AilmentKind::Shock, finalRaw, generation);
                    }
                }
            }

            finalRaw *= effectiveSnap.passiveAilments.DamageTakenFactor();
            if (g_skillSystem) {
                const auto guard = g_skillSystem->AbsorbWithGuardShield(finalRaw, diffMult, !isHit);
                finalRaw = guard.remainingRawDamage;
                if (guard.brokeNow) {
                    EnqueueMoltenShellBreakEffects(generation, guard.reflectedFireSkyrim);
                }
            }
            if (isHit) finalRaw = TotemRuntime::Redirect(player, effectiveSnap, finalRaw, diffMult, generation);
            const double damageBeforePools = finalRaw;
            if (g_esPool && CanApplyCombatEffects(generation)) {
                const auto ailment = !isHit && baseEffect->data.resistVariable == RE::ActorValue::kPoisonResist
                    ? Core::AilmentKind::Poison : Core::AilmentKind::Count;
                const double bypass = Core::PlayerDamageBypassingEnergyShield(finalRaw, effectiveSnap);
                const auto absorb = g_esPool->AbsorbDamage(finalRaw - bypass, diffMult, isChaos,
                    Core::EnergyShieldBypassAilment(ailment, effectiveSnap.shavronneChaosEs));
                finalRaw = bypass + absorb.remainingRawDamage;
            }
            if (recordPartialBlock) PassiveRuntime::RecordBlock(player, *snap, g_esPool, caster.get(), generation);
            finalRaw = ApplyMindOverMatterIfActive(finalRaw, diffMult, effectiveSnap, player, generation, isHit);
            finalRaw = PassiveRuntime::ResolveLifeLoss(effectiveSnap, player, finalRaw, diffMult, isHit, generation);
            finalRaw = RunicWardRuntime::Protect(effectiveSnap, player, finalRaw, diffMult, generation, MapDeviceRuntime::DeathHealthLine(generation));
            TryTriggerBastionOnProjectedLowLife(generation, player, finalRaw, diffMult);

            // 6단계(검수 C-2): 지도·결투장 내부 치명 마법 피해 가로채기(diffMult 반영, 발동 시 0.0f 클램프)
            if (finalRaw > 0.0 && MapDeviceRuntime::IsPlayerInActiveMapCell()) {
                const auto* pav = player->AsActorValueOwner();
                const double curHp = pav ? static_cast<double>(pav->GetActorValue(RE::ActorValue::kHealth)) : 100.0;
                if (MapDeviceRuntime::TryInterceptLethalHitFromHook(
                        curHp, finalRaw * diffMult, generation, caster ? caster->GetFormID() : 0)) {
                    g_mapMagicDeathClamps.fetch_add(1, std::memory_order_relaxed);
                    return 0.0f;
                }
            }
            if (isHit && !isConcentration && firstRoll && !blocked && damageBeforePools > 0.0 && snap->gemGeneration == 1 &&
                caster && !caster->IsPlayerRef() && !SkillExecution::IsAllyOfPlayer(player, caster.get()) &&
                self->spell && self->spell->GetSpellType() != RE::MagicSystem::SpellType::kEnchantment &&
                CanApplyCombatEffects(generation))
                EvasiveBuffRuntime::OnMagicHit(*snap, generation, caster->GetFormID(), self->spell->GetFormID(), baseEffect->GetFormID());
            if (isHit && damageBeforePools > 0 && caster && !caster->IsPlayerRef() &&
                !SkillExecution::IsAllyOfPlayer(player, caster.get())) {
                PassiveRuntime::RecordRageHit(effectiveSnap, effectiveSnap.passiveAilments.rageWhenHit, true, generation);
            }
            if (isHit && effectiveSnap.poe2Passives && damageBeforePools > 0.0) {
                const bool elemental = mapping.useAverageElemental || (mapping.type >= Core::DamageType::Fire &&
                    mapping.type <= Core::DamageType::Lightning);
                PassiveRuntime::RecordRecoup(player, effectiveSnap, { damageBeforePools * diffMult,
                    mapping.type == Core::DamageType::Physical ? 1.0 : 0.0, elemental ? 1.0 : 0.0, 0.0, deflected }, generation);
            }
            return -static_cast<float>(std::max(0.0, finalRaw));
        }

        template <std::size_t Index>
        struct MagicModifyHook
        {
            static void Thunk(RE::ValueModifierEffect* self, RE::Actor* actor, float value, RE::ActorValue av)
            {
                float modified = value;
                BloodLossRuntime::Damage bloodLoss;
                MinionHitObservation minion;
                try {
                    modified = ProcessMagicModifyActorValue(self, actor, value, av, bloodLoss, minion);
                } catch (...) {
                    minion = {};
                    modified = value;
                    bloodLoss = {};
                }
                const auto orig = originalAddr.load(std::memory_order_acquire);
                if (orig != 0) {
                    using Fn = void (*)(RE::ValueModifierEffect*, RE::Actor*, float, RE::ActorValue);
                    const BloodLossRuntime::Observation observation(actor, bloodLoss);
                    reinterpret_cast<Fn>(orig)(self, actor, modified, av);
                    if (modified < 0 && minion.victim) {
                        try { minion.Confirm(); } catch (...) {}
                    }
                }
            }
            static inline std::atomic<std::uintptr_t> originalAddr{ 0 };
        };

        struct MagicVtableSpec
        {
            std::string_view name;
            REL::VariantID id;
        };

        constexpr std::array<MagicVtableSpec, 15> kMagicVtables = {{
            { "ValueModifierEffect",             RE::VTABLE_ValueModifierEffect[0] },
            { "AccumulatingValueModifierEffect", RE::VTABLE_AccumulatingValueModifierEffect[0] },
            { "PeakValueModifierEffect",         RE::VTABLE_PeakValueModifierEffect[0] },
            { "AbsorbEffect",                    RE::VTABLE_AbsorbEffect[0] },
            { "TargetValueModifierEffect",       RE::VTABLE_TargetValueModifierEffect[0] },
            { "DarknessEffect",                  RE::VTABLE_DarknessEffect[0] },
            { "InvisibilityEffect",              RE::VTABLE_InvisibilityEffect[0] },
            { "NightEyeEffect",                  RE::VTABLE_NightEyeEffect[0] },
            { "ParalysisEffect",                 RE::VTABLE_ParalysisEffect[0] },
            { "RallyEffect",                     RE::VTABLE_RallyEffect[0] },
            { "DemoralizeEffect",                RE::VTABLE_DemoralizeEffect[0] },
            { "TurnUndeadEffect",                RE::VTABLE_TurnUndeadEffect[0] },
            { "BanishEffect",                    RE::VTABLE_BanishEffect[0] },
            { "CalmEffect",                      RE::VTABLE_CalmEffect[0] },
            { "FrenzyEffect",                    RE::VTABLE_FrenzyEffect[0] },
        }};

        template <std::size_t I>
        bool InstallMagicVtable()
        {
            REL::Relocation<std::uintptr_t> vtable{ kMagicVtables[I].id };
            const auto slotAddr = vtable.address() + Addresses::kModifyActorValueVtableSlot * sizeof(std::uintptr_t);
            const auto currentTarget = *reinterpret_cast<const std::uintptr_t*>(slotAddr);
            if (currentTarget != REL::ID(Addresses::kAeModifyActorValueId).address()) {
                SKSE::log::warn("CombatHooks: magic vtable '{}' slot 0x20 points to 0x{:X} (expected 35086); chaining anyway.",
                    kMagicVtables[I].name, currentTarget);
            }
            MagicModifyHook<I>::originalAddr.store(currentTarget, std::memory_order_release);
            const auto prev = vtable.write_vfunc(Addresses::kModifyActorValueVtableSlot, MagicModifyHook<I>::Thunk);
            MagicModifyHook<I>::originalAddr.store(prev, std::memory_order_release);
            return prev != 0 &&
                *reinterpret_cast<const std::uintptr_t*>(slotAddr) == reinterpret_cast<std::uintptr_t>(MagicModifyHook<I>::Thunk);
        }

        template <std::size_t I>
        bool InstallMagicDirectCall()
        {
            constexpr std::size_t HookIdx = kMagicVtables.size() + I;
            const auto& spec = Addresses::kAeMagicDirectCalls[I];
            const auto site = REL::ID(spec.id).address() + spec.offset;
            std::uintptr_t preTarget = 0;
            if (!ReadRel32Target(site, REL::ID(Addresses::kAeModifyActorValueId).address(), preTarget)) {
                SKSE::log::warn("CombatHooks: magic direct call '{}' (ID {}+0x{:X}) target mismatch or invalid; skipped.",
                    spec.name, spec.id, spec.offset);
                return false;
            }
            auto& trampoline = SKSE::GetTrampoline();
            if (trampoline.free_size() < 14) {
                SKSE::log::error("CombatHooks: insufficient trampoline space for magic call '{}'.", spec.name);
                return false;
            }
            MagicModifyHook<HookIdx>::originalAddr.store(preTarget, std::memory_order_release);
            const auto prev = trampoline.write_call<5>(site, MagicModifyHook<HookIdx>::Thunk);
            MagicModifyHook<HookIdx>::originalAddr.store(prev, std::memory_order_release);
            return WasRel32CallInstalled(site, prev);
        }

        // ---- 5. 실제 체력 감소 기여 확정 (HandleHealthDamage, vtable 0x104) ----
        template <std::size_t Which>
        struct HandleHealthDamageHook
        {
            static void Thunk(RE::Actor* self, RE::Actor* attacker, float damage)
            {
                // 결정 140: HandleHealthDamage는 이미 체력이 실제로 깎인 뒤 음수 damage로 불리며,
                // orig 안에서 KillImpl/TESDeathEvent가 동기 발송될 수 있으므로 반드시 orig 호출 전에 기여를 확정한다.
                try {
                    if (!MapDeviceRuntime::IsUninstallCleanupActive() &&
                        self && !self->IsPlayerRef() && attacker && attacker->IsPlayerRef() && damage < 0.0f) {
                        BloodLossRuntime::Observation::Confirm(self, damage);
                        if (self->IsPlayerTeammate()) {
                            g_playerToTeammateHits.fetch_add(1, std::memory_order_relaxed);
                        }
                        if (g_killTracker) {
                            g_killTracker->ConfirmDamageContribution(self->GetFormID(), static_cast<double>(-damage));
                        }
                    }
                } catch (...) {
                }

                const auto orig = originalAddr.load(std::memory_order_acquire);
                if (orig != 0) {
                    using Fn = void (*)(RE::Actor*, RE::Actor*, float);
                    reinterpret_cast<Fn>(orig)(self, attacker, damage);
                }
            }
            static inline std::atomic<std::uintptr_t> originalAddr{ 0 };
        };

        template <std::size_t Which>
        bool InstallHandleHealthDamage(const REL::VariantID& vtableId)
        {
            REL::Relocation<std::uintptr_t> vtable{ vtableId };
            const auto slotAddr = vtable.address() + Addresses::kHandleHealthDamageVtableSlot * sizeof(std::uintptr_t);
            const auto current = *reinterpret_cast<const std::uintptr_t*>(slotAddr);
            HandleHealthDamageHook<Which>::originalAddr.store(current, std::memory_order_release);
            const auto prev = vtable.write_vfunc(Addresses::kHandleHealthDamageVtableSlot, HandleHealthDamageHook<Which>::Thunk);
            HandleHealthDamageHook<Which>::originalAddr.store(prev, std::memory_order_release);
            return prev != 0 &&
                *reinterpret_cast<const std::uintptr_t*>(slotAddr) == reinterpret_cast<std::uintptr_t>(HandleHealthDamageHook<Which>::Thunk);
        }

        template <std::size_t... Is>
        std::size_t InstallAllApplyHit(std::index_sequence<Is...>)
        {
            return (static_cast<std::size_t>(InstallApplyHitSite<Is>()) + ...);
        }

        template <std::size_t... Is>
        std::size_t InstallAllMagicVtables(std::index_sequence<Is...>)
        {
            return (static_cast<std::size_t>(InstallMagicVtable<Is>()) + ...);
        }

        template <std::size_t... Is>
        std::size_t InstallAllMagicCalls(std::index_sequence<Is...>)
        {
            return (static_cast<std::size_t>(InstallMagicDirectCall<Is>()) + ...);
        }
    }

    double AilmentRuntime::ApplyPlayerDotMindOverMatter(
        double rawAfterEs, double difficultyMultiplier, RE::PlayerCharacter* player) noexcept
    {
        const auto snapshot = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        if (!snapshot) {
            return rawAfterEs;
        }
        const auto generation = g_queue ? g_queue->CurrentGeneration() : 0;
        return ApplyMindOverMatterIfActive(rawAfterEs, difficultyMultiplier, *snapshot, player, generation);
    }

    ScopedCycloneHitContext::ScopedCycloneHitContext(
        double convertedSkyrimDamage,
        double physicalDamageFraction,
        bool isCrit,
        RE::FormID targetId,
        bool* outAbsorbedByMonsterEs,
        const Core::DamagePacket* hitTypes,
        const Core::StatSnapshot* snapshot,
        double* outDamageBeforeDifficulty, Core::DamageTypeValues penetrationPct,
        double* outPhysicalBeforeDifficulty) noexcept
        : previous_(t_cycloneCtx)
    {
        t_cycloneCtx.active = true;
        t_cycloneCtx.convertedSkyrimDamage = convertedSkyrimDamage;
        t_cycloneCtx.physicalDamageFraction = physicalDamageFraction;
        t_cycloneCtx.isCrit = isCrit;
        t_cycloneCtx.expectedTargetId = targetId;
        t_cycloneCtx.outAbsorbedByMonsterEs = outAbsorbedByMonsterEs;
        t_cycloneCtx.hitTypes = hitTypes;
        t_cycloneCtx.penetrationPct = penetrationPct;
        t_cycloneCtx.snapshot = snapshot;
        t_cycloneCtx.outDamageBeforeDifficulty = outDamageBeforeDifficulty;
        t_cycloneCtx.outPhysicalBeforeDifficulty = outPhysicalBeforeDifficulty;
    }

    ScopedCycloneHitContext::~ScopedCycloneHitContext() noexcept
    {
        t_cycloneCtx = previous_;
    }

    void Gen1CharmRuntime::Initialize(const Core::Gen1ItemPack* pack)
    {
        if (pack) {
            g_gen1Charms.emplace(pack);
        }
    }

    Core::Gen1CharmSystem* Gen1CharmRuntime::System() noexcept
    {
        return g_gen1Charms ? &*g_gen1Charms : nullptr;
    }

    bool Gen1CharmRuntime::Enabled() noexcept
    {
        return System() && g_config && g_config->enableCharms && Core::ActiveContentFeatures().charms;
    }

    Core::CharmActiveBonuses Gen1CharmRuntime::ActiveBonuses()
    {
        return Enabled() ? System()->ComputeActiveBonuses() : Core::CharmActiveBonuses{};
    }

    bool Gen1CharmRuntime::TryTrigger(Core::Gen1CharmTrigger trigger, std::optional<std::uint64_t> combatGeneration)
    {
        if (!Enabled()) {
            return false;
        }
        const auto generation = combatGeneration.value_or(g_queue ? g_queue->CurrentGeneration() : 0);
        // 피해 훅·상태 이상 경로는 주 스레드가 아닐 수 있어 저장 거래 잠금(g_txMutex)을 잡지 않는다. 그 잠금은 주 스레드가
        // 엔진 인벤토리 함수를 부르는 동안에도 쥐고 있어, 여기서 기다리면 피격 스레드가 멈추거나 엔진 잠금과 얽힐 수 있다.
        // 호신부 상태는 시스템 자체 잠금, 저장 상태 사본은 g_stateMutex로 지키고, 저장은 거래 안에서 시스템 칸을 직접 읽는다.
        if (!CanApplyCombatEffects(generation) || !ModState::AllowsGameplay()) {
            return false;
        }
        const auto before = ActiveBonuses();
        const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        if (snap) System()->SetPassives(snap->passiveAilments);
        const double freeRoll = snap && snap->passiveAilments.charmFreeUseChancePct > 0.0 ? RollUnit() * 100.0 : 100.0;
        const double anotherRoll = snap && snap->passiveAilments.choiceRules &&
            snap->passiveAilments.equipment.anotherCharmChancePct > 0.0 ? RollUnit() * 100.0 : 100.0;
        bool usedAnother = false;
        if (!System()->TryTrigger(trigger, freeRoll, anotherRoll, &usedAnother)) {
            return false;
        }
        const auto bonuses = PublishState();
        if (snap && !snap->bloodMagic && snap->passiveAilments.charmManaRecoveryPct > 0.0) {
            const double uses = usedAnother ? 2.0 : 1.0;
            PassiveRuntime::QueueInstantRecovery(0.0, uses * snap->poeMaxMana * snap->passiveAilments.charmManaRecoveryPct / 100.0, generation);
        }
        for (const auto& id : bonuses.activeGen1CharmIds) {
            if (std::ranges::find(before.activeGen1CharmIds, id) != before.activeGen1CharmIds.end()) {
                continue;
            }
            const auto* pack = EquipmentSync::Gen1Items();
            if (const auto* definition = pack ? pack->FindCharm(id) : nullptr; definition && g_queue) {
                g_queue->EnqueueForGeneration(generation, [name = definition->nameKo.value_or(definition->nameEn)]() {
                    if (!UiBridge::CanDrawHud()) {
                        RE::SendHUDMessage::ShowHUDMessage(std::format("[호신부] {} 발동!", name).c_str());
                    }
                });
            }
        }
        return true;
    }

    Core::CharmActiveBonuses Gen1CharmRuntime::PublishState()
    {
        std::scoped_lock lock(g_gen1CharmPublishMutex);
        SaveLoad::PersistCharmSlotsFromSystem();
        const auto bonuses = ActiveBonuses();
        if (g_statEngine) {
            g_statEngine->UpdateLayer2([&](Core::Layer2Input& layer) { layer.charmBonuses = bonuses; });
        }
        return bonuses;
    }

    void Gen1CharmRuntime::RechargeOnKill(Core::MonsterRarity rarity, bool isBoss, bool isDragon)
    {
        if (Enabled()) {
            SaveLoad::RunSerializedTransaction([&]() {
                System()->OnKillRecharge(rarity, isBoss, isDragon);
                SaveLoad::PersistCharmSlotsFromSystem();
            });
        }
    }

    void Gen1CharmRuntime::ResetOnRevert()
    {
        g_clearGen1CharmObservations.store(true, std::memory_order_release);
        if (auto* system = System()) {
            std::scoped_lock lock(g_gen1CharmPublishMutex);
            system->ResetOnRevert();
            if (g_statEngine) {
                g_statEngine->UpdateLayer2([](Core::Layer2Input& layer) { layer.charmBonuses = {}; });
            }
        }
    }

    void Gen1CharmRuntime::Tick(double deltaSec, bool gamePaused)
    {
        const auto snapshot = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const bool passives = snapshot && snapshot->poe2Passives;
        const bool charms = Enabled();
        if (gamePaused) return;
        g_nativeSlowOffset = 0.0;
        if (!charms && !passives) return;
        if (charms) SaveLoad::RunSerializedTransaction([&]() {
            const auto previousSlots = System()->UnlockedSlots();
            if (snapshot) System()->SetPassives(snapshot->passiveAilments);
            const bool slotsChanged = previousSlots != System()->UnlockedSlots();
            if (System()->Tick(deltaSec, gamePaused) || slotsChanged) {
                (void)PublishState();
            }
        });
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (g_clearGen1CharmObservations.exchange(false, std::memory_order_acq_rel) ||
            !player || !player->Is3DLoaded() || player->IsDead()) {
            g_playerWasStaggered = false;
            g_playerSeenSlows.clear();
            g_gen1ObservationNeedsBaseline = true;
            return;
        }
        const bool baseline = std::exchange(g_gen1ObservationNeedsBaseline, false);
        // 결정 389 근사: 스카이림 그래프가 비틀거림을 보고한 뒤에만 감지하고 중단할 수 있다.
        const auto* actorState = player->AsActorState();
        const bool staggered = actorState && actorState->IsStaggered();
        const bool started = staggered && !g_playerWasStaggered && !baseline;
        g_playerWasStaggered = staggered;
        const bool channelling = passives && started && snapshot->passiveAilments.choiceRules &&
            snapshot->passiveAilments.guardNodes.channelStunAvoidPct > 0.0 && CycloneRuntime::IsActive();
        const double avoidance = passives && started ? snapshot->StaggerAvoidance(channelling) : 0.0;
        const bool avoided = avoidance > 0.0 && RollUnit() < avoidance;
        if (started && !avoided) {
            if (passives) PassiveRuntime::Record(Core::PassiveCondition::Stunned);
            if (charms) TryTrigger(Core::Gen1CharmTrigger::Stun);
        }
        if (staggered && (avoided || (charms && ActiveBonuses().cannotBeStunned))) {
            player->NotifyAnimationGraph("staggerStop");
        }
        const double slowReduction = passives ? snapshot->passiveAilments.incomingSlowPotencyRedPct : 0.0;
        if (!charms && slowReduction <= 0.0) return;

        // 결정 390 근사: 감소형 SpeedMult 마법 효과를 탐지하고 그 효과만 해제한다.
        // 엔진의 감속을 한 프레임 늦게 감지할 수 있다. 감속 감소 보정은 PRAT의 기존 속도 델타에 합산한다.
        std::vector<ActiveEffectIdentity> currentSlows;
        double nativeSlowMagnitude = 0.0;
        auto* magicTarget = player->AsMagicTarget();
        const auto isSlow = [](RE::ActiveEffect* effect) {
            if (!effect || effect->flags.any(RE::ActiveEffect::Flag::kInactive, RE::ActiveEffect::Flag::kDispelled)) {
                return false;
            }
            const auto* base = effect->GetBaseObject();
            if (!base || base->data.primaryAV != RE::ActorValue::kSpeedMult || !base->IsDetrimental() ||
                !(std::abs(effect->GetMagnitude()) > 0.0f)) {
                return false;
            }
            // 일부 마법 모드는 전투 감속을 지속 시간 없는 능력으로 잠깐 붙였다 뗀다. 원본 키워드 MagicSlow가 있으면 감속으로 본다.
            constexpr RE::FormID kMagicSlowKeyword = 0x000B729E;  // Skyrim.esm
            if (base->HasKeywordID(kMagicSlowKeyword)) {
                return true;
            }
            // 그 밖의 능력·질병과 지속 없는 상시 효과는 감속 신호로 보지 않는다(다른 모드의 상시 감속, 과적 등을 지우지 않게).
            const auto* spell = effect->spell;
            return effect->duration > 0.0f && !(spell &&
                (spell->GetSpellType() == RE::MagicSystem::SpellType::kAbility ||
                 spell->GetSpellType() == RE::MagicSystem::SpellType::kDisease));
        };
        // 활성 효과 목록은 잠기지 않고 다른 스레드가 효과를 지울 수 있다. 콜백 안에서 끝내고 값만 꺼낸다.
        if (magicTarget) {
            magicTarget->VisitActiveEffects([&](RE::ActiveEffect* effect) {
                if (isSlow(effect)) {
                    const auto* base = effect->GetBaseObject();
                    if (charms) currentSlows.emplace_back(base->GetFormID(), effect->usUniqueID);
                    using Archetype = RE::EffectArchetypes::ArchetypeID;
                    const auto archetype = base->GetArchetype();
                    if (slowReduction > 0.0 && (archetype == Archetype::kValueModifier ||
                        archetype == Archetype::kPeakValueModifier || archetype == Archetype::kDualValueModifier)) {
                        const double magnitude = std::abs(effect->GetMagnitude());
                        if (std::isfinite(magnitude)) nativeSlowMagnitude += magnitude;
                    }
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
        }
        if (!baseline && std::ranges::any_of(currentSlows, [](const auto& identity) {
                return std::ranges::find(g_playerSeenSlows, identity) == g_playerSeenSlows.end();
            })) {
            TryTrigger(Core::Gen1CharmTrigger::Slow);
        }
        g_playerSeenSlows = std::move(currentSlows);
        const auto bonuses = ActiveBonuses();
        if (!bonuses.ignoreSlows) g_nativeSlowOffset = nativeSlowMagnitude * std::clamp(slowReduction / 100.0, 0.0, 1.0);
        if (magicTarget && bonuses.ignoreSlows && !g_playerSeenSlows.empty()) {
            // Dispel은 효과에 표시만 하므로 콜백 안에서 불러도 된다(포인터를 순회 밖으로 가져가지 않음).
            magicTarget->VisitActiveEffects([&](RE::ActiveEffect* effect) {
                if (isSlow(effect)) {
                    effect->Dispel(false);
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
        }
    }

    bool CombatHooks::Install(
        Core::CommandQueue* queue,
        Core::StatEngine* statEngine,
        Core::EnergyShieldPool* esPool,
        Core::KillTracker* killTracker,
        const Core::DataPack* dataPack,
        const Core::Config* config,
        Core::SkillSystem* skillSystem,
        Core::CharmSystem* charmSystem)
    {
        if (g_installed) {
            return true;
        }
        g_queue = queue;
        g_statEngine = statEngine;
        g_esPool = esPool;
        g_killTracker = killTracker;
        g_skillSystem = skillSystem;
        g_charmSystem = charmSystem;
        g_dataPack = dataPack;
        g_config = config;

        const auto ver = REL::Module::get().version();
        if (!Addresses::IsVerifiedRuntime(ver)) {
            SKSE::log::warn("CombatHooks: skipped on unverified runtime {}.", ver.string("."));
            return false;
        }

        if (g_esPool) {
            g_esPool->Configure();
        }

        const auto hitInstalled = InstallAllApplyHit(std::make_index_sequence<Addresses::kAeApplyHitSites.size()>{});
        g_physicalHitHooksInstalled.store(hitInstalled == Addresses::kAeApplyHitSites.size());

        bool explInstalled = false;
        {
            const auto site = REL::ID(Addresses::kAeExplosionStepsSite.id).address() + Addresses::kAeExplosionStepsSite.offset;
            std::uintptr_t preTarget = 0;
            if (ReadRel32Target(site, REL::ID(Addresses::kAeExplosionDamageStepsId).address(), preTarget) &&
                SKSE::GetTrampoline().free_size() >= 14) {
                ExplosionStepsHook::originalAddr.store(preTarget, std::memory_order_release);
                const auto prev = SKSE::GetTrampoline().write_call<5>(site, ExplosionStepsHook::Thunk);
                ExplosionStepsHook::originalAddr.store(prev, std::memory_order_release);
                explInstalled = WasRel32CallInstalled(site, prev);
            }
        }

        bool effInstalled = false;
        {
            const auto site = REL::ID(Addresses::kAeSetEffectivenessSite.id).address() + Addresses::kAeSetEffectivenessSite.offset;
            std::uintptr_t preTarget = 0;
            if (ReadRel32Target(site, REL::ID(Addresses::kAeSetEffectivenessId).address(), preTarget) &&
                SKSE::GetTrampoline().free_size() >= 14) {
                SetEffectivenessHook::originalAddr.store(preTarget, std::memory_order_release);
                const auto prev = SKSE::GetTrampoline().write_call<5>(site, SetEffectivenessHook::Thunk);
                SetEffectivenessHook::originalAddr.store(prev, std::memory_order_release);
                effInstalled = WasRel32CallInstalled(site, prev);
            }
        }

        const auto magicVtInstalled = InstallAllMagicVtables(std::make_index_sequence<kMagicVtables.size()>{});
        const auto magicCallInstalled = InstallAllMagicCalls(std::make_index_sequence<Addresses::kAeMagicDirectCalls.size()>{});

        const bool characterHealthInstalled = InstallHandleHealthDamage<0>(RE::VTABLE_Character[0]);
        const bool playerHealthInstalled = InstallHandleHealthDamage<1>(RE::VTABLE_PlayerCharacter[0]);

        SaveLoad::AddRevertCallback([]() {
            CombatHooks::SetArrowAttackerForTest(0);
            CombatHooks::SetTestCritOverride(-1);
            g_directHitProbeForTest.store(false, std::memory_order_release);
            {
                std::scoped_lock lock(g_effectCacheMutex);
                g_effectCache.clear();
            }
            g_lastSyncedSnapVersion = 0;
            g_lastObservedPermHealth = -1.0;
            g_lastObservedPermMagicka = -1.0;
            g_lastPlayerRates.reset();
            PassiveRuntime::Reset(g_esPool);
            g_lastLowLife = false;
            g_lastFullLife = false;
            g_lastMainHandOneHandedMartial = false;
            g_lastOffHandOccupied = false;
            g_lastMoving = false;
            g_lastEoActive = false;
            g_eoRemainingSec = 0.0;
            g_eoTriggered.store(false, std::memory_order_release);
            {
                std::scoped_lock lock(g_magickaMutex);
                g_magicka = {};
                ++g_magickaRevision;
            }
            UpdateElements(0.0, false);
        });

        PassiveRuntime::InstallAttackListener();
        g_installed = true;
        g_totemHitHooksInstalled.store(
            hitInstalled == Addresses::kAeApplyHitSites.size() && magicVtInstalled == kMagicVtables.size() &&
            magicCallInstalled == Addresses::kAeMagicDirectCalls.size(), std::memory_order_release);
        g_allHooksInstalled.store(
            hitInstalled == Addresses::kAeApplyHitSites.size() && explInstalled && effInstalled &&
            magicVtInstalled == kMagicVtables.size() && magicCallInstalled == Addresses::kAeMagicDirectCalls.size() &&
            characterHealthInstalled && playerHealthInstalled,
            std::memory_order_release);
        SKSE::log::info(
            "CombatHooks: installed ApplyHit={}/{}, ExplosionSteps={}, SetEffectiveness={}, MagicVtable={}/{}, MagicCalls={}/{}, HandleHealthDamage={}/2.",
            hitInstalled, Addresses::kAeApplyHitSites.size(),
            explInstalled, effInstalled,
            magicVtInstalled, kMagicVtables.size(),
            magicCallInstalled, Addresses::kAeMagicDirectCalls.size(),
            static_cast<unsigned>(characterHealthInstalled) + static_cast<unsigned>(playerHealthInstalled));
        return true;
    }

    std::uint64_t CombatHooks::CursesReduced() noexcept { return g_cursesReduced.load(std::memory_order_relaxed); }

    void CombatHooks::SetTestArmourInjection(double armour) noexcept
    {
        g_testArmourInjection.store(std::isfinite(armour) ? armour : 0.0, std::memory_order_relaxed);
    }

    bool CombatHooks::IsCurse(const RE::MagicItem& spell, const RE::EffectSetting& effect)
    {
        using Spell = RE::MagicSystem::SpellType;
        using Archetype = RE::EffectArchetypes::ArchetypeID;
        constexpr std::array spells{ Spell::kSpell, Spell::kPower, Spell::kLesserPower, Spell::kVoicePower, Spell::kStaffEnchantment, Spell::kScroll };
        constexpr std::array archetypes{ Archetype::kValueModifier, Archetype::kPeakValueModifier, Archetype::kDualValueModifier };
        return effect.IsDetrimental() && std::ranges::contains(spells, spell.GetSpellType()) && std::ranges::contains(archetypes, effect.data.archetype) &&
            (IsCurseValue(effect.data.primaryAV) || (effect.data.archetype == Archetype::kDualValueModifier && IsCurseValue(effect.data.secondaryAV)));
    }

    void CombatHooks::SetTestCritOverride(int overrideValue) noexcept
    {
        g_testCritOverride.store(overrideValue == 0 || overrideValue == 1 ? overrideValue : -1, std::memory_order_relaxed);
    }

    int CombatHooks::GetTestCritOverride() noexcept
    {
        const int forced = g_testCritOverride.load(std::memory_order_relaxed);
        return forced >= 0 && SaveLoad::WorldGemGeneration() == 1 && SaveLoad::IsTestSessionOpen() ? forced : -1;
    }

    void CombatHooks::SetArrowAttackerForTest(RE::FormID attackerId) noexcept
    {
        g_testArrowHits.store(0, std::memory_order_relaxed);
        g_testArrowAttacker.store(attackerId, std::memory_order_release);
    }

    std::uint32_t CombatHooks::GetArrowHitsForTest() noexcept
    {
        return g_testArrowHits.load(std::memory_order_relaxed);
    }

    bool CombatHooks::AreAllHooksInstalled() noexcept
    {
        return g_allHooksInstalled.load(std::memory_order_acquire);
    }

    bool CombatHooks::AreTotemHitHooksInstalled() noexcept { return g_totemHitHooksInstalled.load(std::memory_order_acquire); }

    bool CombatHooks::ArePhysicalHitHooksInstalled() noexcept { return g_physicalHitHooksInstalled.load(); }

    void CombatHooks::ModifyPlayerRateValues(RE::ActorValueOwner& values, float speedDelta, float magickaRateDelta)
    {
        using enum RE::ActorValue;
        constexpr auto temporary = RE::ACTOR_VALUE_MODIFIER::kTemporary;
        if (speedDelta != 0.0f) {
            values.ModActorValue(temporary, kSpeedMult, speedDelta);
            values.ModActorValue(temporary, kCarryWeight, 0.01f);
            values.ModActorValue(temporary, kCarryWeight, -0.01f);
        }
        if (magickaRateDelta != 0.0f) {
            values.ModActorValue(temporary, kMagickaRateMult, magickaRateDelta);
        }
    }

    void CombatHooks::ReserveMagicka(double amount) noexcept
    {
        std::scoped_lock lock(g_magickaMutex);
        CheckManaGenerationLocked();
        g_magicka.Reserve(amount);
    }

    bool CombatHooks::HasReservedMagicka() noexcept
    {
        std::scoped_lock lock(g_magickaMutex);
        return g_magicka.HasReserved();
    }

    double CombatHooks::SpendableMagicka(const RE::ActorValueOwner& values)
    {
        for (;;) {
            const auto revision = g_magickaRevision.load();
            const auto current = values.GetActorValue(RE::ActorValue::kMagicka);
            std::scoped_lock lock(g_magickaMutex);
            if (revision != g_magickaRevision.load()) continue;
            CheckManaGenerationLocked();
            return g_magicka.Available(current);
        }
    }

    void CombatHooks::SpendMagicka(RE::ActorValueOwner& values, double amount)
    {
        double debit;
        {
            std::scoped_lock lock(g_magickaMutex);
            CheckManaGenerationLocked();
            debit = g_magicka.BeginSpend(amount);
        }
        FinishMagickaDebit(values, debit);
    }

    double CombatHooks::RemnantMana() noexcept
    {
        std::scoped_lock lock(g_magickaMutex);
        CheckManaGenerationLocked();
        return g_magicka.Extra();
    }

    void CombatHooks::ClearRemnantMana() noexcept
    {
        std::scoped_lock lock(g_magickaMutex);
        g_magicka.ClearExtra();
    }

    void CombatHooks::GainRemnantMana(const Core::StatSnapshot& stats, double amountPoe, std::uint64_t generation)
    {
        if (stats.gemGeneration != 1 || stats.bloodMagic || !(stats.poeMaxMana > 0 && amountPoe > 0) ||
            !CanApplyCombatEffects(generation) || SaveLoad::WorldGemGeneration() != 1) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* av = player ? player->AsActorValueOwner() : nullptr;
        if (!av || player->IsDead()) return;
        SettleAbsorbedMagicka(*av);
        const auto current = av->GetActorValue(RE::ActorValue::kMagicka);
        const auto maximum = player->GetActorValueMax(RE::ActorValue::kMagicka);
        double restore;
        {
            std::scoped_lock lock(g_magickaMutex);
            CheckManaGenerationLocked();
            if (generation != g_magickaGeneration) return;
            restore = g_magicka.Recover(current, maximum, amountPoe, stats.poeMaxMana, stats.manaRecoveryMult);
        }
        if (restore > 0 && CanApplyCombatEffects(generation))
            av->RestoreActorValue(RE::ActorValue::kMagicka, static_cast<float>(restore));
    }

    void CombatHooks::SettleAbsorbedMagicka(RE::ActorValueOwner& values)
    {
        const auto current = values.GetActorValue(RE::ActorValue::kMagicka);
        double debit;
        {
            std::scoped_lock lock(g_magickaMutex);
            debit = g_magicka.BeginSettlement(current);
        }
        FinishMagickaDebit(values, debit);
    }

    void CombatHooks::TickPlayerPools(double deltaSec, bool gamePaused)
    {
        if (MapDeviceRuntime::IsUninstallCleanupActive()) {
            return;
        }
        Core::ActiveEnemyArmourBreaks().Advance(gamePaused ? 0.0 : deltaSec,
            g_queue ? g_queue->CurrentGeneration() : 0);
        Gen1CharmRuntime::Tick(deltaSec, gamePaused);
        NativeAttackRuntime::Tick(gamePaused);
        if (g_charmSystem && Core::ActiveContentFeatures().charms && g_charmSystem->Tick(deltaSec, gamePaused)) {
            if (g_statEngine) {
                const auto bonuses = g_charmSystem->ComputeActiveBonuses();
                g_statEngine->UpdateLayer2([bonuses](Core::Layer2Input& l2) {
                    l2.charmBonuses = bonuses;
                });
            }
        }

        if (gamePaused || !g_statEngine || !g_dataPack || !g_config || !g_dataPack->IsLoaded()) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded() || player->IsDead()) {
            if (player && player->IsDead()) {
                ClearRemnantMana();
                UpdateElements(0.0, false);
                PassiveRuntime::ClearCombatResources(g_statEngine, true);
                AilmentRuntime::RefreshChoiceEffects(nullptr);
            }
            return;
        }
        auto* avOwner = player->AsActorValueOwner();
        if (!avOwner) {
            return;
        }

        const auto snap = g_statEngine->GetSnapshot();
        if (!snap) {
            return;
        }

        UpdateElements(deltaSec, snap->passiveAilments.guardNodes.recentElementMaxPct > 0);
        if (g_esPool) {
            if (snap->version != g_lastSyncedSnapVersion) {
                g_esPool->Configure(snap->esRechargeDelayMult, snap->esRechargeRateMult, !snap->esCannotRecharge);
            }
            if (g_esPool->Tick(deltaSec, gamePaused)) PassiveRuntime::Record(Core::PassiveCondition::RechargeStart);
        }

        const auto syncPlayerRates = [&]() {
            constexpr double tolerance = 0.0001;
            double movementFactor = 1.0;
            double recoveryFactor = 1.0;
            const double slowOffset = snap->poe2Passives ? g_nativeSlowOffset : 0.0;
            if (snap->poe2Passives) {
                double movementSpeed = snap->incMovementSpeedPct;
                if (snap->incSprintingMovementSpeedPct != 0.0) {
                    if (const auto* state = player->AsActorState(); state && state->IsSprinting()) {
                        movementSpeed += snap->incSprintingMovementSpeedPct;
                    }
                }
                if (snap->incEsMovementSpeedPct != 0.0 && g_esPool && g_esPool->Snapshot().current > 0.0) {
                    movementSpeed += snap->incEsMovementSpeedPct;
                }
                movementFactor = std::max(0.0, 1.0 + movementSpeed / 100.0) *
                    std::clamp(1.0 - snap->armourMovementPenaltyPct / 100.0, 0.0, 1.0) *
                    BowCombatRuntime::ActionMovementFactor();
                recoveryFactor = snap->nativeManaRegenMult;
            } else if (g_lastPlayerRates && g_lastPlayerRates->movementFactor == 1.0 &&
                g_lastPlayerRates->recoveryFactor == 1.0) {
                return;
            }

            using enum RE::ActorValue;
            const double speed = avOwner->GetActorValue(kSpeedMult);
            const double magickaRate = avOwner->GetActorValue(kMagickaRateMult);
            if (!std::isfinite(speed) || !std::isfinite(magickaRate) ||
                (g_lastPlayerRates && movementFactor == g_lastPlayerRates->movementFactor &&
                 recoveryFactor == g_lastPlayerRates->recoveryFactor && slowOffset == g_lastPlayerRates->slowOffset &&
                 std::abs(speed - g_lastPlayerRates->speedMult) <= tolerance &&
                 std::abs(magickaRate - g_lastPlayerRates->magickaRateMult) <= tolerance)) {
                return;
            }

            SaveLoad::RunSerializedTransaction([&]() {
                const auto saved = SaveLoad::GetStateCopy();
                const auto result = Core::SaveRecord::ReconcilePlayerRates(speed, magickaRate,
                    { saved.appliedSpeedMultDelta, saved.appliedMagickaRateMultDelta }, movementFactor, recoveryFactor, slowOffset);
                if (result.changeSpeedMult != 0.0f || result.changeMagickaRateMult != 0.0f) {
                    ModifyPlayerRateValues(*avOwner, result.changeSpeedMult, result.changeMagickaRateMult);
                    SaveLoad::UpdateState([&](PersistentState& state) {
                        state.appliedSpeedMultDelta = result.applied.speedMult;
                        state.appliedMagickaRateMultDelta = result.applied.magickaRateMult;
                    });
                }
                // The loaded engine values already include the saved deltas. Reconcile only our difference.
                g_lastPlayerRates = PlayerRateObservation{
                    avOwner->GetActorValue(kSpeedMult), slowOffset, avOwner->GetActorValue(kMagickaRateMult),
                    movementFactor, recoveryFactor
                };
            });
        };

        // 3단계 Mind Over Matter: 피해 훅에서 누적한 매지카 흡수분을 주 갱신 스레드에서 안전하게 일괄 차감(결정 119)
        SettleAbsorbedMagicka(*avOwner);
        if (snap->gemGeneration != 1 || snap->bloodMagic || !(snap->poeMaxMana > 0)) {
            ClearRemnantMana();
        } else if (RemnantMana() > 0) {
            const auto current = avOwner->GetActorValue(RE::ActorValue::kMagicka);
            const auto maximum = player->GetActorValueMax(RE::ActorValue::kMagicka);
            double transfer;
            {
                std::scoped_lock lock(g_magickaMutex);
                CheckManaGenerationLocked();
                transfer = g_magicka.Refill(current, maximum);
            }
            if (transfer > 0) avOwner->RestoreActorValue(RE::ActorValue::kMagicka, static_cast<float>(transfer));
        }

        const double currentPermHealth = static_cast<double>(avOwner->GetPermanentActorValue(RE::ActorValue::kHealth));
        const double currentPermMagicka = static_cast<double>(avOwner->GetPermanentActorValue(RE::ActorValue::kMagicka));

        if (snap->passiveAilments.choiceRules) {
            PassiveRuntime::TickDelayedLifeLoss(player, *snap, deltaSec);
            if (player->IsDead()) return;
        }
        const double curHealth = static_cast<double>(avOwner->GetActorValue(RE::ActorValue::kHealth));
        const double currentMaxHealth = player->GetActorValueMax(RE::ActorValue::kHealth);
        const auto lifeConditions = Core::GetPlayerLifeConditions(curHealth, currentPermHealth, currentMaxHealth, *snap);
        if (snap->gemGeneration == 1)
            PassiveRuntime::Tick(player, *snap, *g_statEngine, g_esPool, lifeConditions, deltaSec);
        bool mainHandOneHandedMartial = false;
        bool offHandOccupied = false;
        bool moving = false;
        if (snap->poe2Passives) {
            const auto* mainHand = player->GetEquippedObject(false);
            const auto* weapon = mainHand ? mainHand->As<RE::TESObjectWEAP>() : nullptr;
            if (weapon) {
                const auto type = weapon->GetWeaponType();
                using enum RE::WEAPON_TYPE;
                mainHandOneHandedMartial = type == kOneHandSword || type == kOneHandDagger ||
                    type == kOneHandAxe || type == kOneHandMace;
            }
            offHandOccupied = player->GetEquippedObject(true) != nullptr;
            if (const auto* state = player->AsActorState()) {
                moving = state->IsSprinting() || state->IsRunning() || state->IsWalking();
            }
        }
        const auto applyRegeneration = [&]() {
            if (!snap->poe2Passives || !std::isfinite(deltaSec) || deltaSec <= 0.0) return;
            if (snap->passiveAilments.choiceRules && !snap->bloodMagic && snap->poeMaxMana > 0.0 &&
                snap->passiveAilments.equipment.manaFromLifePct > 0.0 && snap->manaRegenPerSec > 0.0) {
                const double maximum = player->GetActorValueMax(RE::ActorValue::kMagicka);
                const double missing = maximum - avOwner->GetActorValue(RE::ActorValue::kMagicka);
                const double amount = std::min(missing, snap->manaRegenPerSec * deltaSec * maximum / snap->poeMaxMana);
                if (amount > 0.0 && std::isfinite(amount)) {
                    avOwner->RestoreActorValue(RE::ActorValue::kMagicka, static_cast<float>(amount));
                }
            }
            if (snap->lifeRegenPerSec <= 0.0) return;
            const double maxEs = g_esPool && snap->excessLifeRegenToEs ? g_esPool->Snapshot().max : 0.0;
            const auto recovery = Core::ConvertLifeRegeneration(snap->lifeRegenPerSec * deltaSec,
                avOwner->GetActorValue(RE::ActorValue::kHealth), player->GetActorValueMax(RE::ActorValue::kHealth), maxEs, *snap);
            if (recovery.life > 0.0) {
                avOwner->RestoreActorValue(RE::ActorValue::kHealth, static_cast<float>(recovery.life));
            }
            if (g_esPool && recovery.energyShield > 0.0) {
                g_esPool->Recover(recovery.energyShield);
            }
        };
        if (g_eoTriggered.exchange(false, std::memory_order_acq_rel)) {
            g_eoRemainingSec = 8.0;
        } else if (g_eoRemainingSec > 0.0 && std::isfinite(deltaSec) && deltaSec > 0.0) {
            g_eoRemainingSec = std::max(0.0, g_eoRemainingSec - deltaSec);
        }
        const bool nowEoActive = (g_eoRemainingSec > 0.0);
        if (lifeConditions.lowLife != g_lastLowLife || lifeConditions.fullLife != g_lastFullLife ||
            mainHandOneHandedMartial != g_lastMainHandOneHandedMartial || offHandOccupied != g_lastOffHandOccupied ||
            moving != g_lastMoving || nowEoActive != g_lastEoActive) {
            g_lastLowLife = lifeConditions.lowLife;
            g_lastFullLife = lifeConditions.fullLife;
            g_lastMainHandOneHandedMartial = mainHandOneHandedMartial;
            g_lastOffHandOccupied = offHandOccupied;
            g_lastMoving = moving;
            g_lastEoActive = nowEoActive;
            g_statEngine->UpdateLayer2([=](Core::Layer2Input& l2) {
                l2.lowLife = lifeConditions.lowLife;
                l2.fullLife = lifeConditions.fullLife;
                l2.mainHandOneHandedMartial = mainHandOneHandedMartial;
                l2.offHandOccupied = offHandOccupied;
                l2.moving = moving;
                l2.elementalOverloadActive = nowEoActive;
            });
        }

        // 스탯 스냅샷 변경뿐 아니라 스카이림 레벨업·장비 강화로 영구 체력/매지카가 바뀐 경우도 즉시 재동기화한다(결정 70, 125).
        const bool snapChanged = (snap->version != g_lastSyncedSnapVersion);
        const bool permChanged = (g_lastObservedPermHealth < 0.0) ||
            (std::abs(currentPermHealth - g_lastObservedPermHealth) > 0.25) ||
            (std::abs(currentPermMagicka - g_lastObservedPermMagicka) > 0.25);

        if (!snapChanged && !permChanged) {
            applyRegeneration();
            syncPlayerRates();
            return;
        }

        const auto stateCopy = SaveLoad::GetStateCopy();
        double appliedHealth = stateCopy.appliedHealthDelta;
        double appliedMagicka = stateCopy.appliedMagickaDelta;
        bool deltasChanged = false;

        // 결정 67, 70: 기대 생명력 대비 배수로 최대 체력 보정(CI는 안전 하한 적용)
        const double baseSkyrimHealth = std::max(1.0, currentPermHealth - appliedHealth);
        const double targetHealth = Core::ComputeSkyrimMaxHealth(
            baseSkyrimHealth, snap->poeMaxLife, snap->expectedPoeLife, snap->chaosInoculation);
        const double desiredHealthDelta = targetHealth - baseSkyrimHealth;
        if (std::abs(desiredHealthDelta - appliedHealth) > 0.25) {
            const float diff = static_cast<float>(desiredHealthDelta - appliedHealth);
            // 음수 보정(예: 패시브 미배분 레벨업)이 저체력 플레이어를 즉사시키지 않도록 최소 체력 1.0 보장
            if (diff < 0.0f) {
                const float curHealthBeforeDiff = avOwner->GetActorValue(RE::ActorValue::kHealth);
                if (curHealthBeforeDiff > 0.0f && (curHealthBeforeDiff + diff) < 1.0f) {
                    const float compensate = std::min(-diff, 1.0f - (curHealthBeforeDiff + diff));
                    if (compensate > 0.0f) {
                        avOwner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, compensate);
                    }
                }
            }
            avOwner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kHealth, diff);
            appliedHealth += static_cast<double>(diff);
            deltasChanged = true;
        }

        // 결정 70, 85: 에너지 실드 최대치 동기화
        if (g_esPool) {
            const double targetMaxEs = Core::ComputeSkyrimMaxEnergyShield(
                baseSkyrimHealth, snap->poeMaxEnergyShield, snap->expectedPoeLife);
            g_esPool->SetMax(targetMaxEs, false);
        }

        // 결정 125, 144: 기대 마나 대비 배수로 최대 매지카 보정(Blood Magic/마나 0이면 원본 유지)
        const double baseSkyrimMagicka = std::max(1.0, currentPermMagicka - appliedMagicka);
        const auto manaRes = Core::ComputeMagickaScaling(
            baseSkyrimMagicka, snap->poeMaxMana, 0.0, snap->expectedPoeMana);
        const double desiredMagickaDelta = manaRes.skyrimMaxMagicka - baseSkyrimMagicka;
        if (std::abs(desiredMagickaDelta - appliedMagicka) > 0.25) {
            const float diff = static_cast<float>(desiredMagickaDelta - appliedMagicka);
            avOwner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kMagicka, diff);
            appliedMagicka += static_cast<double>(diff);
            deltasChanged = true;
        }

        if (deltasChanged) {
            SaveLoad::UpdateState([appliedHealth, appliedMagicka](PersistentState& st) {
                st.appliedHealthDelta = appliedHealth;
                st.appliedMagickaDelta = appliedMagicka;
            });
        }

        g_lastSyncedSnapVersion = snap->version;
        g_lastObservedPermHealth = static_cast<double>(avOwner->GetPermanentActorValue(RE::ActorValue::kHealth));
        g_lastObservedPermMagicka = static_cast<double>(avOwner->GetPermanentActorValue(RE::ActorValue::kMagicka));
        applyRegeneration();
        syncPlayerRates();
    }

    void CombatHooks::NotifyPlayerElementalCrit() noexcept
    {
        g_eoTriggered.store(true, std::memory_order_release);
    }

    double CombatHooks::GetBaseSkyrimMaxMagicka(RE::PlayerCharacter* player) noexcept
    {
        if (!player) {
            return 100.0;
        }
        auto* avOwner = player->AsActorValueOwner();
        if (!avOwner) {
            return 100.0;
        }
        const double perm = static_cast<double>(avOwner->GetPermanentActorValue(RE::ActorValue::kMagicka));
        const double appliedMagicka = SaveLoad::AppliedMagickaDelta();
        return std::max(1.0, perm - appliedMagicka);
    }

    std::uint64_t CombatHooks::GetPlayerToTeammateHitCount() noexcept
    {
        return g_playerToTeammateHits.load(std::memory_order_relaxed);
    }

    std::uint64_t CombatHooks::GetMapDeathDamageClampCount(bool magic) noexcept
    {
        return (magic ? g_mapMagicDeathClamps : g_mapPhysicalDeathClamps).load(std::memory_order_relaxed);
    }

    std::uint64_t CombatHooks::GetMapDeathRepeatClampCount(bool magic) noexcept
    {
        return (magic ? g_mapMagicDeathRepeatClamps : g_mapPhysicalDeathRepeatClamps).load(std::memory_order_relaxed);
    }

    void CombatHooks::SetMagicProbeTargetsForTest(std::vector<RE::FormID> targetIds, bool recordDirectHits)
    {
        std::scoped_lock lk(g_magicProbeMutex);
        g_magicProbe.clear();
        for (const auto id : targetIds) {
            if (id != 0) {
                g_magicProbe.emplace(id, MagicProbeResult{});
            }
        }
        g_magicProbeActive.store(!g_magicProbe.empty(), std::memory_order_release);
        g_directHitProbeForTest.store(recordDirectHits && !g_magicProbe.empty() && SaveLoad::IsTestSessionOpen(),
            std::memory_order_release);
    }

    void CombatHooks::ProcessWeaponHitForTest(RE::Actor* target, RE::HitData& hit)
    {
        BloodLossRuntime::Damage ignored;  // This probe never calls the original engine damage routine.
        if (SaveLoad::IsTestSessionOpen()) ProcessApplyHit(0, target, &hit, ignored);
    }

    CombatHooks::MagicProbeResult CombatHooks::GetMagicProbeForTest(RE::FormID targetId)
    {
        std::scoped_lock lk(g_magicProbeMutex);
        const auto it = g_magicProbe.find(targetId);
        return it != g_magicProbe.end() ? it->second : MagicProbeResult{};
    }

    void CombatHooks::QueueMeleeThorns(RE::Actor* attacker, const Core::StatSnapshot& snapshot, std::uint64_t generation)
    {
        if (!g_queue || !g_config || !g_dataPack || !attacker || attacker->IsPlayerRef() ||
            !snapshot.poe2Passives || (snapshot.physicalThorns <= 0 && snapshot.openingThornsExtra <= 0) ||
            SkillExecution::IsAllyOfPlayer(RE::PlayerCharacter::GetSingleton(), attacker)) return;
        const auto& passives = snapshot.passiveAilments;
        const double critChance = (passives.thornsBaseCritPct + passives.baseGlobalCritPct) *
            std::max(0.0, 1.0 + passives.incGlobalCritChancePct / 100.0);
        const bool criticalThorns = critChance > 0 && RollUnit() * 100.0 < critChance;
        const double bonus = Core::ActiveRuleValues().critical.playerBonusPercent *
            (1.0 + (passives.thornsCritBonusIncPct + passives.globalCritBonusIncPct) / 100.0);
        const double perPoe = Core::ConvertOffenseHit(1.0, snapshot.exileLevel, *g_dataPack, *g_config);
        if (!(perPoe > 0.0)) return;
        const double scale = perPoe * (criticalThorns ? 1.0 + bonus / 100.0 : 1.0);
        const double damage = snapshot.physicalThorns * scale;
        const double openingExtra = snapshot.openingThornsExtra * scale;
        const auto targetBonus = criticalThorns ? Core::TargetCriticalBonus::From(passives,
            Core::ActiveRuleValues().critical.playerBonusPercent, passives.thornsCritBonusIncPct + passives.globalCritBonusIncPct)
            : Core::TargetCriticalBonus{};
        g_queue->EnqueueForGeneration(generation, [handle = attacker->GetHandle(), damage, openingExtra, targetBonus,
            leechPerDamage = passives.thornsLifeLeechPct / (100.0 * perPoe), generation]() {
            if (const auto actor = handle.get(); actor && !actor->IsDead() && !MapDeviceRuntime::IsUninstallCleanupActive()) {
                double dealt = 0.0;
                const double hit = damage + PassiveRuntime::OpeningBlowExtra(actor.get(), openingExtra);
                if (hit > 0.0 && SkillExecution::DealDirectSkillDamage(actor.get(), hit * TargetCriticalFactor(actor.get(), targetBonus),
                    Core::DamageType::Physical, true, false, false, 1.0, nullptr, nullptr, nullptr, false,
                    leechPerDamage > 0.0 ? &dealt : nullptr) && dealt > 0.0) {
                    if (const auto current = g_statEngine ? g_statEngine->GetSnapshot() : nullptr) {
                        PassiveRuntime::RecordLifeLeech(*current, leechPerDamage * dealt, generation);
                    }
                }
            }
        });
    }

    double CombatHooks::DamageWithEnemyArmourBreak(RE::Actor* target, double damage,
        double physicalFraction, bool isDamageOverTime, std::optional<std::uint64_t> generation)
    {
        if (!target || target->IsPlayerRef() || physicalFraction <= 0.0 || isDamageOverTime) {
            return damage;
        }
        const auto hitGeneration = generation.value_or(g_queue ? g_queue->CurrentGeneration() : 0);
        if (!CanApplyCombatEffects(hitGeneration)) {
            return damage;
        }
        return Core::ActiveEnemyArmourBreaks().ApplyToDamage(target->GetHandle().native_handle(),
            hitGeneration, damage, physicalFraction, isDamageOverTime);
    }

    std::uint64_t CombatHooks::CombatGeneration() noexcept
    {
        return g_queue ? g_queue->CurrentGeneration() : 0;
    }
}
