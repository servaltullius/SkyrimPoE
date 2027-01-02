#include "PCH.h"
#include "runtime/SpiritRuntime.h"
#include "runtime/RallyRuntime.h"
#include "runtime/NativeAttackRuntime.h"
#include "core/RulesPack.h"
#include "core/EquipmentPassives.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/BladePillarRuntime.h"
#include "runtime/CrushRuntime.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/BowShotRuntime.h"
#include "runtime/CameraShake.h"

#include "core/BowEnchantmentHits.h"
#include "core/DamageConversion.h"
#include "core/DataPack.h"
#include "core/GemForms.h"
#include "core/HeraldCore.h"
#include "core/StatEngine.h"
#include "core/InputAssignment.h"
#include "core/NativeBinding.h"
#include "core/NativeStrikeBoost.h"
#include "runtime/FieldScene.h"
#include "runtime/ModelEffects.h"
#include "core/GearCombat.h"
#include "core/MapSystem.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/MeleeReachRuntime.h"
#include "core/SaveRecordFormat.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FormIds.h"
#include "runtime/ModState.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillBuffRuntime.h"
#include "runtime/SwordSkillRuntime.h"
#include "runtime/SwordActionRuntime.h"
#include "runtime/WarcryRuntime.h"
#include "core/WarcrySwing.h"
#include "core/ColdBow.h"
#include "core/SwordSkills.h"
#include "runtime/SkillExecution.h"
#include "runtime/SkillCombo.h"

#include <array>
#include <atomic>
#include <cmath>
#include <chrono>
#include <mutex>
#include <optional>
#include <random>
#include <ranges>
#include <unordered_map>
#include <vector>

namespace SkyrimPoE::Runtime::NativeAttackRuntime
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        // 강공격 비용 추가 차감을 기다리는 시간. 엔진은 적중 무렵(시작 뒤 1초 안팎) 기력을 깎는다(R0 실측).
        constexpr double kCostWatchSec = 3.0;
        // 기력이 이만큼 이상 줄어야 엔진 차감으로 본다(재생·반올림 흔들림 무시).
        constexpr float kMinEngineDrop = 0.5f;
        constexpr float kEchoRadius = 165.0f;  // Same target search as the sword strike echoes.

        const Core::DataPack* g_pack = nullptr;
        Core::StatEngine* g_statEngine = nullptr;
        const Core::Config* g_config = nullptr;

        // 전령: 대상별 마지막 플레이어 피해(결정타 출처), 천둥 대기, 전령 효과 실행 중 표시.
        constexpr double kWeaponElementWindowSec = 1.0;  // 마법부여 효과는 그 적중 바로 뒤에 온다
        constexpr double kKillSourceWindowSec = 6.0;   // 마지막 피해가 이보다 오래면 출처를 모름(그 밖). 킬무브가 끝날 때까지 남긴다
        constexpr float kPoeUnitToSkyrim = static_cast<float>(Core::kPoe2ToSkyrimDistanceScale);  // 결정 284
        struct LastPlayerDamage
        {
            double at = 0.0;
            Core::KillSource source = Core::KillSource::Other;
            double engineDamage = 0.0;  // 무기 적중의 엔진 피해(보조 배율 뒤)
            double healthDamage = 0.0;
            double lifeBefore = 0.0;
            bool axe = false;
            bool connected = false;
        };
        // 마법부여 원소 판정(결정 400)을 기다리는 무기 적중. 쌍수·연속 타격을 가르려고 적중마다 무기와 함께 남긴다.
        struct ElementHit
        {
            double at = 0.0;
            RE::FormID weapon = 0;
            double healthDamage = 0.0;
            bool coldTaken = false;
            bool lightningTaken = false;
            Core::WeaponAilmentElements skillElements{};
            Core::NativeHitOrder order{};
        };
        std::unordered_map<RE::FormID, std::vector<ElementHit>> g_elementHits;  // g_mutex로 지킨다
        Core::BowEnchantmentHits g_bowEnchantmentHits;  // 같은 잠금. 근접의 순서 기반 기록과 분리한다.
        std::unordered_map<RE::FormID, LastPlayerDamage> g_lastDamage;  // g_mutex로 지킨다
        Core::ThunderState g_thunder;                                   // g_mutex로 지킨다
        std::uint64_t g_thunderCheckedVersion = 0;                      // 주 갱신만 쓴다
        thread_local bool t_heraldEffect = false;
        struct HeraldEffectScope
        {
            HeraldEffectScope() noexcept { t_heraldEffect = true; }
            ~HeraldEffectScope() noexcept { t_heraldEffect = false; }
        };

        constexpr double kAttackLatchLifetimeSec = 3.0;
        struct HandLatch
        {
            Core::AttackLatch latch{ kAttackLatchLifetimeSec };
            std::shared_ptr<Core::WarcrySwing> warcry;
            Core::NativePair pair{};
            double powerUntil = -1.0;
            std::uint64_t attackId = 0;
            bool unaffordable = false;  // 강공격 비용을 낼 수 없어 이 공격은 원래 공격
            bool ancestral = false;
            bool ancestralFire{};
            bool directional{};
            unsigned reckoning{};
            std::shared_ptr<Core::StrikeSplash> splash{};
            bool holyChecked{}, holyBoosted{};
            double strikeUntil{};
            RE::FormID strikeWeapon{};
            std::uint64_t strikeGeneration{};
            bool aftershockRolled = false;  // 이 강공격의 여진을 이미 굴림(공격마다 한 번)
        };

        // 여진(결정 394): 때린 자리에서 이 시간 뒤 터진다. 반경은 몰려오는 강타 첫 강타와 같은 14(1.4m).
        constexpr double kAftershockDelaySec = 0.3;
        constexpr double kAftershockRadiusPoe = 14.0;
        struct Aftershock
        {
            double dueAt = 0.0;
            RE::NiPoint3 origin;
            float damage = 0.0f;
            float radius = 0.0f;
            RE::FormID place = 0;  // 예약한 공간(실내면 셀, 실외면 월드). 문을 지나 공간이 바뀌면 버린다
            Core::TargetCriticalBonus critical;
            double openingExtra = 0.0;
            double openingLife = 0.0;
            std::optional<Core::DamageTypeValues> penetration;
            std::optional<Core::DamagePacket> types;
            Core::MeleeDistanceDamage distance{};
            double closeCombatPct{};
        };
        struct Splash
        {
            RE::NiPoint3 center;
            RE::FormID place, primary;
            AttackLink link;
            Core::DamagePacket damage;
            bool critical, mace, offHand;
            std::shared_ptr<const Core::StatSnapshot> stats;
            std::uint64_t generation, run;
        };
        std::vector<Splash> g_splashes;
        Core::SlamSequence g_slams;
        Core::NativeStrikeBoost g_strikes{};
        Core::Reckoning g_reckoning;
        Core::HolyflameCooldown g_holy;
        Core::IncomingSpellHits g_incoming;
        std::vector<Aftershock> g_aftershocks;  // g_mutex로 지킨다
        // 천둥의 전령 번개: 적중 처리 도중에 예약해 다음 주 갱신에서 낸다(결정 121).
        struct ThunderBolt
        {
            RE::ActorHandle target;
            double damage = 0.0;
            double radiusPoe = 0.0;
            bool connected = false;
            std::shared_ptr<const Core::StatSnapshot> stats;
            std::size_t slot = 0;
        };
        std::vector<ThunderBolt> g_bolts;  // g_mutex로 지킨다
        // 배율 계산과 적중 기록은 같은 적중 안에서 같은 스레드로 이어진다. 배율 쪽이 굴린 여진 반경을 기록 쪽이 피해와 함께 예약한다.
        struct PendingAftershock
        {
            RE::FormID targetId = 0;
            float radius = 0.0f;
            unsigned count = 0;
            bool directional = false;
            Core::TargetCriticalBonus critical;
            std::optional<Core::DamageTypeValues> penetration;
            double closeCombatPct{};
        };
        thread_local PendingAftershock t_aftershock;
        std::atomic<bool> g_aftershockAlwaysForTest{ false };
        std::atomic<double> g_aftershockRollForTest{ -1.0 };
        // 멈춤(메뉴) 시간을 뺀 놀이 시간(초). 이 파일의 모든 시한이 이 시계를 쓴다. 주 갱신만 올린다.
        std::atomic<double> g_playSec{ 0.0 };
        double g_lastTickSec = 0.0;           // 주 갱신만 쓴다(실제 시계)
        std::optional<double> g_lastBoostAt;  // 마지막 조상 강화. g_mutex로 지킨다

        struct PendingCost
        {
            double startedAt = 0.0;
            float lastStamina = 0.0f;  // 앞 갱신의 기력(엔진이 깎은 양은 한 갱신 사이의 차이로 잰다)
            double costMult = 1.0;
            RE::FormID weaponForm = 0;
            bool unaffordable = false;
            bool left{};
            std::uint64_t generation{};
            Core::NativePowerRefund refund{};
            std::uint64_t sequence{};
        };

        std::mutex g_mutex;
        // [0 오른손·1 왼손][0 일격·1 내려찍기]. 따로 두어 늦게 온 강공격 적중이 다음 일반 공격 시작에 확정분을 잃지 않는다.
        std::array<std::array<HandLatch, 2>, 2> g_hands{};
        // g_mutex protects the hand tokens. Resolve the action once, but
        // still use the hitting hand's crit, weapon and recovery stats.
        bool SharesMain(bool choiceRules, bool left, bool power, RE::FormID weapon, std::uint64_t generation)
        {
            const auto& main = g_hands[0][power];
            return main.pair.SharesMain(choiceRules, left, weapon, generation,
                main.warcry && main.warcry == g_hands[1][power].warcry);
        }

        std::optional<PendingCost> g_pending;
        std::uint64_t g_costSequence{};
        std::unordered_map<RE::FormID, float> g_engineCostByWeapon;  // 무기별로 마지막에 잰 엔진 강공격 기력
        DiagnosticsForTest g_diag;  // g_mutex로 지킨다
        TriggerCounts g_counts;     // g_mutex로 지킨다

        double NowSec()
        {
            return g_playSec.load(std::memory_order_acquire);
        }

        bool Gen1Active()
        {
            return g_pack && g_pack->IsLoaded() && g_pack->Generation() == 1 && SaveLoad::WorldGemGeneration() == 1 &&
                ModState::AllowsGameplay();
        }

        // 그 입력으로 지금 풀리는 칸이 원본 공격 칸이면 돌려준다.
        std::optional<Core::ResolvedInput> ResolveAttack(const PersistentState& state, Core::SkillInputSlot input,
            Core::WeaponClassification weapon)
        {
            if (!g_pack) {
                return std::nullopt;
            }
            const auto resolved = Core::ResolveInput(SkillCombo::Chosen(state.inputAssignments), state.slots, input, weapon,
                [](const Core::SkillSlot&) { return Core::InputReadiness::Ready; }, *g_pack);
            if (!resolved.slotIndex || resolved.disabledReason != Core::InputDisabledReason::None ||
                !Core::IsNativeAttackId(resolved.gemId)) {
                return std::nullopt;
            }
            return resolved;
        }

        Core::NativeAttackAugmentStats AugmentFor(const PersistentState& state, std::uint8_t slotIndex,
            const Core::StatSnapshot* requirements)
        {
            return Core::ComputeNativeAttackAugment(state.slots[slotIndex], *g_pack, 1, {},
                g_config && g_config->enforceGemRequirements ? requirements : nullptr);
        }

        RE::FormID PlaceOf(const RE::TESObjectREFR* ref)
        {
            const auto* world = ref ? ref->GetWorldspace() : nullptr;
            const auto* cell = ref ? ref->GetParentCell() : nullptr;
            return world ? world->GetFormID() : cell ? cell->GetFormID() : 0;
        }

        double RandomPercent()
        {
            thread_local std::mt19937 rng{ std::random_device{}() };
            return std::uniform_real_distribution<double>(0.0, 100.0)(rng);
        }

        bool RollPercent(double pct)
        {
            return RandomPercent() < pct;
        }

        // 근접 적중 하나의 결과를 진단에 남긴다.
        void NoteHit(double multiplier, Core::SkillInputSlot input, int slot, Core::SupportDamage support)
        {
            std::scoped_lock lock(g_mutex);
            ++(std::abs(multiplier - 1.0) > 1e-9 || support.Active() ? g_diag.boostedHits : g_diag.plainHits);
            g_diag.lastSupportDamage = support;
            g_diag.lastMultiplier = multiplier;
            g_diag.lastInput = static_cast<int>(input);
            g_diag.lastSlot = slot;
            if (SaveLoad::IsTestSessionOpen()) g_diag.hitSlots.push_back(slot);
        }

        // 세대 1 사이클론 칸이 강공격 누르기를 맡고 있는지(내려찍기 칸보다 앞섬, 결정 398).
        bool CycloneTakesPowerAttack(const PersistentState& state, Core::WeaponClassification weapon)
        {
            const auto resolved = Core::ResolveInput(state.inputAssignments, state.slots, Core::SkillInputSlot::PowerAttackHold, weapon,
                [](const Core::SkillSlot& slot) {
                    return Core::GemForms::AllowsExecution(1, slot.gem.gemId) ? Core::InputReadiness::Ready : Core::InputReadiness::NotReady;
                }, *g_pack);
            return resolved.slotIndex && resolved.disabledReason == Core::InputDisabledReason::None;
        }

        double HeraldDamageFactor(const Core::StatSnapshot* snap, Core::DamageType type, bool connected,
            bool* critical = nullptr, double* openingDelta = nullptr, const Core::ComputedSkillStats* slot = nullptr, double* rolledCrit = nullptr);
        bool UsesUnifiedPenetration()
        {
            const auto* support = g_pack ? g_pack->FindGem("sup.ColdPenetration", 1) : nullptr;
            const auto* row = support ? support->GetLevel(1) : nullptr;
            return row && row->GetStat("base_penetrate_elemental_resistances_%") > 0;
        }

        bool HeraldBurst(const RE::NiPoint3& origin, double radiusPoe, double damage, RE::FormID vfx, Core::DamageType type,
            const Core::StatSnapshot& stats, const Core::ComputedSkillStats& slot, bool connected);
        std::uint64_t ThunderSource(const PersistentState& state, const Core::StatSnapshot* snap);
        void KeepReservedThunder();
    }

    void Initialize(const Core::DataPack* pack, Core::StatEngine* statEngine, const Core::Config* config)
    {
        g_pack = pack;
        g_statEngine = statEngine;
        g_config = config;
    }

    Core::SlamSequence::Result TakeSlamBoost(const Core::StatSnapshot& stats,
        std::uint64_t generation, bool fissure, double supportInterval)
    {
        if (stats.gemGeneration != 1 || !stats.passiveAilments.choiceRules) return {};
        std::scoped_lock lock(g_mutex);
        if (generation != CombatHooks::CombatGeneration()) return {};
        auto result = g_slams.Use(stats.passiveAilments.weaponNodes, generation, true, fissure);
        if (Core::SlamSequence::TryBoost(g_lastBoostAt, NowSec(), supportInterval)) result.ancestral = true;
        if (result.ancestral) {
            ++g_diag.boostedSlams;
            ++g_counts.ancestral;
        }
        return result;
    }

    void GainReckoning(double amount, std::uint64_t generation, std::uint32_t caster,
        std::uint32_t spell, std::uint32_t effect)
    {
        if (amount <= 0 || MapDeviceRuntime::IsDeathEscapeInFlight()) return;
        std::scoped_lock lock(g_mutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        if (caster && spell && !g_incoming.First(caster, spell, effect, NowSec())) return;
        g_reckoning.Gain(amount, generation);
    }

    void ClearReckoning()
    {
        std::scoped_lock lock(g_mutex);
        g_reckoning = {};
        g_slams = {};
        g_incoming = {};
        g_holy = {};
        for (auto& hands : g_hands) {
            hands[0].reckoning = 0;
            hands[0].splash.reset();
            hands[0].strikeWeapon = 0;
            for (auto& hand : hands) hand.warcry.reset();
        }
        g_splashes.clear();
        g_strikes = {};
        if (g_pending && g_pending->costMult < 1.0) g_pending.reset();
    }

    void ConvertStrikeToPower(bool left)
    {
        std::scoped_lock lock(g_mutex);
        auto& strike = g_hands[left ? 1 : 0][0];
        if (NowSec() <= strike.strikeUntil)
            g_reckoning.ConvertToPower(strike.reckoning, strike.strikeGeneration, CombatHooks::CombatGeneration());
        strike.strikeWeapon = 0;
        strike.warcry.reset();
        strike.splash.reset();
    }

    Core::WarcryEmpowerment MeleeWarcry(const RE::HitData& hit, std::uint64_t generation)
    {
        if (!hit.weapon || generation != CombatHooks::CombatGeneration()) return {};
        const bool left = hit.flags.any(RE::HitData::Flag::kLeftHand);
        std::shared_ptr<Core::WarcrySwing> swing;
        {
            std::scoped_lock lock(g_mutex);
            swing = g_hands[left][hit.flags.any(RE::HitData::Flag::kPowerAttack)].warcry;
        }
        return swing ? swing->Contact(hit.weapon->GetFormID(), generation, NowSec(),
            [generation] { return WarcryRuntime::TakeAttack(true, generation); }, left) : Core::WarcryEmpowerment{};
    }

    void OnPlayerGraphEvent(std::string_view eventName)
    {
        if (!Gen1Active() || eventName.size() < 11) {
            return;
        }
        const auto lower = [&](std::string_view prefix) {
            return eventName.size() >= prefix.size() &&
                std::equal(prefix.begin(), prefix.end(), eventName.begin(), [](char a, char b) {
                    return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
                });
        };
        const bool power = lower("attackPowerStart");
        const bool normal = !power && lower("attackStart");
        if (!power && !normal) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return;
        }
        const bool enginePair = eventName.contains("DualWield");
        const bool leftHand = !enginePair && eventName.contains("LeftHand");
        RE::FormID weaponForm = 0;
        const auto generation = CombatHooks::CombatGeneration();
        if (power) ConvertStrikeToPower(leftHand);
        const auto weapon = EquipmentSync::ClassifyHeldWeapon(player, leftHand, &weaponForm);
        RE::FormID pairedLeft = 0;
        if (enginePair && !Core::IsMeleeWeapon(EquipmentSync::ClassifyHeldWeapon(player, true, &pairedLeft).kind))
            pairedLeft = 0;
        const auto input = power ? Core::SkillInputSlot::PowerAttack : Core::SkillInputSlot::NormalAttack;
        SkillCombo::OnAttack(input);
        SwordSkillRuntime::OnAttackStart(power, leftHand, enginePair, generation, weapon, weaponForm);
        const auto state = SaveLoad::GetStateCopy();
        const auto resolved = ResolveAttack(state, input, weapon);
        const double now = NowSec();

        bool unaffordable = false;
        double boostIntervalSec = 0.0;
        std::optional<PendingCost> pending;
        const auto snap = power && g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const bool fromCry = resolved && power && weaponForm && Core::IsMeleeWeapon(weapon.kind) &&
            RallyRuntime::AncestralActive(generation);
        if (resolved && power) {
            const auto aug = AugmentFor(state, *resolved->slotIndex, snap.get());
            boostIntervalSec = aug.ancestralBoostIntervalSec;
            if (aug.costMult > 1.0 + 1e-9 || (weaponForm && aug.costMult >= 0 && aug.costMult < 1.0 - 1e-9)) {
                // A discount never needs the actor's stamina on this graph
                // thread. The main tick samples both sides of the transition.
                const auto* values = aug.costMult > 1.0 ? player->AsActorValueOwner() : nullptr;
                const float stamina = values ? values->GetActorValue(RE::ActorValue::kStamina) : 0.0f;
                float estimate = 0.0f;
                {
                    std::scoped_lock lock(g_mutex);
                    if (const auto it = g_engineCostByWeapon.find(weaponForm); it != g_engineCostByWeapon.end()) {
                        estimate = it->second;
                    }
                }
                // 처음 쓰는 무기는 엔진 비용을 아직 재지 않았으므로 통과시키고 이번 차감으로 잰다.
                unaffordable = aug.costMult > 1.0 && estimate > 0.0f &&
                    stamina + 1e-3f < static_cast<float>(estimate * aug.costMult);
                pending = PendingCost{ now, stamina, aug.costMult, weaponForm, unaffordable, leftHand, generation };
            }
        }

        std::scoped_lock lock(g_mutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        auto& hand = g_hands[leftHand ? 1 : 0][power ? 1 : 0];
        hand.ancestralFire = fromCry && !unaffordable;
        hand.pair = { pairedLeft, generation };
        hand.warcry = weaponForm && Core::IsMeleeWeapon(weapon.kind) ?
            std::make_shared<Core::WarcrySwing>(weaponForm, generation, now, kAttackLatchLifetimeSec, pairedLeft) : nullptr;
        if (enginePair) {
            // 한 동작의 양손 적중이 비용·여진·선대 강화를 각각 다시 소비하지 않도록 토큰만 공유한다.
            if (power) g_hands[1][0].warcry.reset();
            g_hands[1][power] = {};
            if (pairedLeft) g_hands[1][power].warcry = hand.warcry;
        }
        hand.powerUntil = power && Core::IsMeleeWeapon(weapon.kind) ? now + kAttackLatchLifetimeSec : -1.0;
        hand.aftershockRolled = false;
        hand.directional = false;
        hand.strikeGeneration = generation;
        hand.strikeWeapon = weaponForm;
        if (normal) {
            hand.splash.reset();
            hand.strikeUntil = now + kAttackLatchLifetimeSec;
            hand.holyChecked = hand.holyBoosted = false;
            hand.reckoning = weaponForm && Core::IsMeleeWeapon(weapon.kind) ?
                g_reckoning.UseStrike(hand.strikeGeneration) : 0;
        }
        if (resolved) {
            hand.attackId = hand.latch.Begin(input, *resolved, weapon, now);
            hand.unaffordable = unaffordable;
            // 전쟁의 주먹: 주기가 찬 뒤 처음 쓰는 강공격에 붙는다(빗나가도 쓴 것). 비용을 못 낸 공격은 쓰지 않는다.
            const auto fromTree = snap && snap->passiveAilments.choiceRules ?
                g_slams.Use(snap->passiveAilments.weaponNodes, CombatHooks::CombatGeneration(),
                    power && !unaffordable && Core::IsMeleeWeapon(weapon.kind)) : Core::SlamSequence::Result{};
            const bool fromSupport = !unaffordable &&
                Core::SlamSequence::TryBoost(g_lastBoostAt, now, boostIntervalSec);
            hand.ancestral = fromSupport || fromTree.ancestral || hand.ancestralFire;
            hand.directional = fromTree.aftershocks;
            if (hand.ancestral) {
                ++g_diag.boostedSlams;
                ++g_counts.ancestral;
            }
        } else {
            hand.latch.End(hand.attackId);
            hand.attackId = 0;
            hand.unaffordable = false;
            hand.ancestral = false;
        }
        if (power) {
            if (pending) pending->sequence = ++g_costSequence;
            g_pending = pending;  // 취소한 앞 강공격의 비용 감시가 이 강공격에 남지 않게 빈 값으로도 덮는다
        } else if (g_pending && g_pending->costMult < 1.0) {
            g_pending.reset();  // A later regular attack is never evidence of this debit.
        }
    }

    double MeleeCritInc(const RE::HitData& hit, const Core::StatSnapshot& stats)
    {
        const auto bonus = stats.passiveAilments.equipment.critPerBluePct;
        if (!bonus || !Gen1Active() || !hit.weapon || hit.flags.any(RE::HitData::Flag::kBash)) return 0.0;
        const bool power = hit.flags.any(RE::HitData::Flag::kPowerAttack);
        const auto state = SaveLoad::GetStateCopy();
        const auto input = power ? Core::SkillInputSlot::PowerAttack : Core::SkillInputSlot::NormalAttack;
        // Match the latched attack, including the cost fallback and mid-swing slot changes.
        {
            std::scoped_lock lock(g_mutex);
            const bool left = hit.flags.any(RE::HitData::Flag::kLeftHand);
            const bool paired = SharesMain(stats.passiveAilments.choiceRules, left, power, hit.weapon->GetFormID(),
                CombatHooks::CombatGeneration());
            auto& hand = g_hands[left && !paired][power];
            if (const auto link = hand.latch.Get(hand.attackId, NowSec()); link && link->input == input) {
                if (power && hand.unaffordable) return 0.0;
                const auto& slot = state.slots[link->slotIndex];
                if (!slot.occupied || slot.gem.instanceId != link->instanceId || !Core::IsNativeAttackId(slot.gem.gemId)) return 0.0;
                return Core::CountSupportColours(slot, *g_pack).blue * bonus;
            }
        }
        const auto resolved = ResolveAttack(state, input, EquipmentSync::ClassifyWeapon(hit.weapon));
        if (!resolved) return 0;
        return Core::CountSupportColours(state.slots[*resolved->slotIndex], *g_pack).blue * bonus;
    }

    double PlayerWeaponHitMultiplier(RE::Actor* target, const RE::HitData& hit, bool critical, Core::SkillAilmentModifiers* modifiers, AttackLink* link,
        std::optional<std::uint64_t> generation)
    {
        t_aftershock = {};
        const auto epoch = generation.value_or(CombatHooks::CombatGeneration());
        // 무기로 밀치기(배시)는 일반·강공격이 아니다.
        if (!Gen1Active() || !target || !hit.weapon || hit.flags.any(RE::HitData::Flag::kBash)) {
            return 1.0;
        }
        const bool leftHand = hit.flags.any(RE::HitData::Flag::kLeftHand);
        // 지금 든 무기가 아니라 맞힌 무기로 본다(화살이 날아가는 사이 근접 무기로 바꿀 수 있음).
        const auto weapon = EquipmentSync::ClassifyWeapon(hit.weapon);
        if (!Core::IsMeleeWeapon(weapon.kind)) {
            return 1.0;  // 활·석궁은 P4b-5
        }
        if (modifiers) modifiers->twoHandMelee = Core::IsTwoHanded(weapon.kind);
        const auto input = hit.flags.any(RE::HitData::Flag::kPowerAttack) ? Core::SkillInputSlot::PowerAttack
                                                                            : Core::SkillInputSlot::NormalAttack;
        const auto state = SaveLoad::GetStateCopy();
        std::optional<std::uint8_t> slotIndex;
        std::uint64_t instanceId = 0;
        bool ancestral = false;
        bool nativeFire{}, echo{}, latchedStrike{};
        bool rollAftershock = false;
        bool directional = false;
        unsigned stacks = 0;
        std::shared_ptr<Core::StrikeSplash> firstSplash;
        Core::NativeHitOrder nativeOrder;
        const auto snapshot = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const auto* strikeStats = input == Core::SkillInputSlot::NormalAttack ? snapshot.get() : nullptr;
        bool ownerLeft = leftHand;
        auto* wielder = RE::PlayerCharacter::GetSingleton();
        const bool direct = link && strikeStats && strikeStats->passiveAilments.choiceRules &&
            hit.totalDamage > 0 && !hit.flags.any(RE::HitData::Flag::kTimedBash, RE::HitData::Flag::kExplosion,
                RE::HitData::Flag::kPredictDamage) && SkillExecution::CanDamageTarget(wielder, target, true);
        const bool held = wielder && !hit.sourceRef.native_handle() &&
            wielder->GetEquippedObject(leftHand) == hit.weapon && epoch == CombatHooks::CombatGeneration();
        const bool candidate = direct && held;
        const bool cry = candidate && RallyRuntime::AncestralActive(epoch);
        const bool holy = modifiers && strikeStats && strikeStats->passiveAilments.choiceRules &&
            strikeStats->weaponLocal[leftHand ? 1 : 0].holyflame && hit.totalDamage > 0 && wielder &&
            wielder->GetEquippedObject(leftHand) == hit.weapon && !target->IsDead() &&
            !hit.flags.any(RE::HitData::Flag::kTimedBash, RE::HitData::Flag::kExplosion) &&
            !SkillExecution::IsAllyOfPlayer(wielder, target);
        {
            std::scoped_lock lock(g_mutex);
            const bool power = input == Core::SkillInputSlot::PowerAttack;
            const bool paired = held && snapshot && SharesMain(snapshot->passiveAilments.choiceRules,
                leftHand, power, hit.weapon->GetFormID(), epoch);
            ownerLeft = leftHand && !paired;
            auto& hand = g_hands[ownerLeft][power];
            const double now = NowSec();
            const auto latched = hand.latch.Get(hand.attackId, now);
            if (input == Core::SkillInputSlot::NormalAttack && hand.strikeGeneration == epoch &&
                now <= hand.strikeUntil && (paired || hand.strikeWeapon == hit.weapon->GetFormID())) {
                // The same direct hit may be reported before or after the first
                // target is queued. Keep collecting exclusions on the same swing.
                latchedStrike = candidate && latched && latched->input == input &&
                    latched->gemId == "attack:MeleeStrike";
                const bool mayEcho = latchedStrike && (cry ||
                    std::ranges::any_of(state.slots[latched->slotIndex].gem.socketedGems,
                        [](const auto& gem) { return gem.gemId == "sup.AncestralCall2"; }));
                if (direct && (hand.splash || hand.reckoning || mayEcho || strikeStats->passiveAilments.weaponNodes.strikeSplash > 0)) {
                    if (!hand.splash) hand.splash = std::make_shared<Core::StrikeSplash>(epoch, mayEcho);
                    if (candidate) nativeOrder = hand.splash->Order();
                    if (hand.splash->Observe(target->GetFormID(), epoch)) {
                        firstSplash = hand.splash;
                        if (latchedStrike) hand.ancestralFire = cry;
                        stacks = std::exchange(hand.reckoning, 0u);
                    }
                }
                if (latchedStrike) {
                    nativeFire = hand.ancestralFire;
                    ancestral = hand.ancestral;
                }
                if (holy) {
                    if (!std::exchange(hand.holyChecked, true))
                        hand.holyBoosted = g_holy.TryBoost(now, epoch);
                    modifiers->holyflameStrike = hand.holyBoosted;
                }
            }
            if (input == Core::SkillInputSlot::PowerAttack && now <= hand.powerUntil)
                rollAftershock = !std::exchange(hand.aftershockRolled, true);
            if (latched && latched->input == input) {
                if (input == Core::SkillInputSlot::PowerAttack && hand.unaffordable) {
                    ++g_diag.plainHits;  // 강공격 비용을 낼 수 없던 공격은 원래 공격
                    return 1.0;
                }
                slotIndex = latched->slotIndex;
                instanceId = latched->instanceId;
                if (input == Core::SkillInputSlot::PowerAttack) {
                    const bool matching = hand.strikeGeneration == epoch && (paired || hand.strikeWeapon == hit.weapon->GetFormID());
                    nativeFire = hand.ancestralFire && matching;
                    ancestral = hand.ancestral && (!hand.ancestralFire || matching);
                    directional = hand.directional;
                }
            }
        }
        if (!slotIndex) {
            // 확정분이 없거나 분류가 다르면(강공격으로 바뀐 직후 등) 적중 쪽으로 다시 푼다.
            if (const auto resolved = ResolveAttack(state, input, weapon)) {
                slotIndex = resolved->slotIndex;
                instanceId = resolved->instanceId;
            }
        }
        const auto* slot = slotIndex ? &state.slots[*slotIndex] : nullptr;
        // 공격 도중 칸을 바꿔도 패시브 여진은 첫 강공격 적중에서 굴린다.
        const bool useSupports = slot && slot->occupied && slot->gem.instanceId == instanceId && Core::IsNativeAttackId(slot->gem.gemId);
        auto aug = useSupports ? AugmentFor(state, *slotIndex, snapshot.get()) : Core::NativeAttackAugmentStats{};
        if (useSupports && snapshot) {
            Core::ApplyLinkedAttackBonuses(aug, *slot, *g_pack, *snapshot, true, leftHand);
            if (firstSplash && latchedStrike && slotIndex) {
                std::scoped_lock lock(g_mutex);
                auto& hand = g_hands[ownerLeft][0];
                if (hand.splash == firstSplash && epoch == CombatHooks::CombatGeneration()) {
                    echo = g_strikes.Take(epoch, instanceId, aug.supportDamage.ancestralStrikeIntervalSec, nativeFire);
                    hand.ancestral = ancestral = echo;
                    if (echo) ++g_counts.ancestral;
                }
            }
            if (ancestral) {
                if (input == Core::SkillInputSlot::PowerAttack) {
                    aug.ancestralBoostDamageMult = 1.3;
                    aug.ancestralBoostAreaIncPct = 25.0;
                }
                aug.supportDamage.linkedDamageIncPct += snapshot->passiveAilments.weaponNodes.ancestralDamagePct;
            }
        } else {
            ancestral = directional = nativeFire = false;
        }
        if (modifiers) {
            if (modifiers->holyflameStrike) AilmentRuntime::CreateConsecratedGround(target, epoch);
            modifiers->poisonChancePct = aug.poisonChancePct;
            modifiers->heavyStunCharges = aug.heavyStunCharges;
            modifiers->rageSupport = aug.supportDamage.rageMeleeHit;
            modifiers->cannotPoison = aug.dealNoChaos;
        }
        if (link) {
            *link = { useSupports, input == Core::SkillInputSlot::PowerAttack, aug.dealNoElemental, aug.dealNoChaos, aug.penetrationPct, aug.supportDamage };
            link->physicalDamageMult = aug.physicalDamageMult;
            link->nativeAncestralFire = nativeFire;
            link->ancestralEcho = echo;
            link->hitOrder = std::move(nativeOrder);
        }
        const auto splash = snapshot && snapshot->passiveAilments.choiceRules ?
            snapshot->passiveAilments.weaponNodes.StrikeSplashMultiplier(
                input == Core::SkillInputSlot::NormalAttack && useSupports, stacks) : 0.0;
        if (link && firstSplash && (splash > 0.0 || echo)) {
            link->splash = std::move(firstSplash);
            const auto radius = Core::PobCalcRadius(15, snapshot->AttackAreaMultiplier(0) * (1.0 + 0.2 * stacks));
            link->splashRadius = static_cast<float>(radius) * kPoeUnitToSkyrim;
            link->splashDamageMult = radius > 0 ? splash : 0.0;
            if (echo) {
                if (link->splashDamageMult <= 0) link->splashRadius = kEchoRadius;
                if (weapon.kind == Core::SkyrimWeaponKind::OneHandSword || weapon.kind == Core::SkyrimWeaponKind::TwoHandSword)
                    link->echoSword = hit.weapon->GetFormID();
            }
            if (modifiers) link->splashModifiers = *modifiers;
        }
        if (rollAftershock) {
            const auto slamArea = useSupports && snapshot ? snapshot->passiveAilments.weaponNodes.SlamArea(ancestral) : 0.0;
            const double ancestralArea = ancestral ? aug.ancestralBoostAreaIncPct : 0.0;
            const double swordArea = snapshot && (weapon.kind == Core::SkyrimWeaponKind::OneHandSword ||
                weapon.kind == Core::SkyrimWeaponKind::TwoHandSword) ? snapshot->passiveAilments.swordAreaIncPct : 0.0;
            // The linked power attack is the native Slam (321). It has no engine AoE radius.
            // Use the existing 1.4m baseline (394), without aftershock-only modifiers.
            if (useSupports && snapshot && snapshot->passiveAilments.choiceRules) {
                const double radius = Core::PobCalcRadius(kAftershockRadiusPoe, snapshot->AttackAreaMultiplier(swordArea + slamArea + aug.areaIncPct)) *
                    kPoeUnitToSkyrim * (1.0 + ancestralArea / 100.0);
                BladePillarRuntime::OnSlam(target, radius);
                CrushRuntime::OnSlam(target, radius);
                const double chance = snapshot->passiveAilments.slamJaggedGroundChancePct;
                if (chance > 0 && RollPercent(chance))
                    AilmentRuntime::CreateJaggedGround(target, static_cast<float>(radius), epoch);
            }
            const bool mace = weapon.isWarhammer || weapon.kind == Core::SkyrimWeaponKind::OneHandMace;
            const bool forced = g_aftershockAlwaysForTest.load(std::memory_order_acquire);
            const double fixedRoll = g_aftershockRollForTest.load(std::memory_order_acquire);
            unsigned count = 0;
            if (snapshot && snapshot->passiveAilments.choiceRules) {
                const auto& p = snapshot->passiveAilments;
                const bool empowered = useSupports && ancestral;
                if (aug.aftershockChancePct > 0 || p.aftershockChancePct > 0 || (mace && p.maceAftershockChancePct > 0) ||
                    (empowered && p.empoweredSlamAftershockChancePct > 0)) {
                    const double roll = forced ? 0.0 : fixedRoll >= 0.0 ? fixedRoll : RandomPercent();
                    count = Core::SlamAftershockCount(p, mace, aug.aftershockChancePct, roll, empowered);
                }
            } else {
                const double extraChance = snapshot ? snapshot->passiveAilments.aftershockChancePct +
                    (mace ? snapshot->passiveAilments.maceAftershockChancePct : 0.0) : 0.0;
                const bool supportAftershock = aug.aftershockChancePct > 0.0 &&
                    (forced || (fixedRoll >= 0.0 ? fixedRoll < aug.aftershockChancePct : RollPercent(aug.aftershockChancePct)));
                const bool extraAftershock = extraChance > 0.0 && (forced || RollPercent(extraChance));
                count = static_cast<unsigned>(supportAftershock) + static_cast<unsigned>(extraAftershock);
            }
            if (count > 0 || directional) {
                const double area = snapshot ? snapshot->AttackAreaMultiplier(
                    snapshot->passiveAilments.aftershockAreaIncPct + swordArea + slamArea + aug.areaIncPct) : aug.areaMult * aug.areaMult;
                const double radius = kAftershockRadiusPoe * (1.0 + ancestralArea / 100.0) * std::sqrt(area);
                // 여진은 원래 공격의 치명타를 공유하되, 대상 조건은 폭발 때 각 적에게서 읽는다.
                t_aftershock = { target->GetFormID(), static_cast<float>(radius) * kPoeUnitToSkyrim, count, directional,
                    critical && useSupports && snapshot ? Core::EngineWeaponTargetCritical(*snapshot, false,
                        snapshot->weaponLocal[leftHand ? 1 : 0].critDamageBonusPct) : Core::TargetCriticalBonus{},
                    UsesUnifiedPenetration() ? std::optional{ aug.penetrationPct } : std::nullopt, aug.supportDamage.closeCombatPct };
            }
        }
        if (input == Core::SkillInputSlot::PowerAttack) {
            std::scoped_lock lock(g_mutex);
            g_diag.lastSlamBoosted = ancestral;
        }
        const int reportedSlot = slotIndex ? static_cast<int>(*slotIndex) : -1;
        // 결정 393: 공격 속도 감소는 피해로 환산한다.
        const double multiplier = aug.attackSpeedMult * (ancestral ? aug.ancestralBoostDamageMult : 1.0);
        NoteHit(aug.physicalDamageMult * multiplier, input, reportedSlot, aug.supportDamage);
        return multiplier;
    }

    void QueueSplash(RE::Actor* primary, const AttackLink& link, const Core::DamagePacket& attackDamage, bool critical,
        bool mace, bool offHand, std::shared_ptr<const Core::StatSnapshot> stats, std::uint64_t generation)
    {
        if (!stats || !primary || !link.splash || link.splashRadius <= 0 || attackDamage.TotalAverage() <= 0) return;
        Splash hit{primary->GetPosition(), PlaceOf(primary), primary->GetFormID(), link, attackDamage,
            critical, mace, offHand, std::move(stats), generation, MapDeviceRuntime::GetActiveRunId()};
        // Keep the unscaled strike. Passive splash and ancestral echoes have
        // different target sets and coefficients, but share one queued swing.
        std::scoped_lock lock(g_mutex);
        if (generation == CombatHooks::CombatGeneration() && link.splash->Queue(hit.primary, generation))
            g_splashes.push_back(std::move(hit));
    }

    static void ApplySplash(const Splash& s)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead() || !s.place || PlaceOf(player) != s.place || !g_pack ||
            s.generation != CombatHooks::CombatGeneration() || MapDeviceRuntime::IsDeathEscapeInFlight() ||
            s.run != MapDeviceRuntime::GetActiveRunId() || (s.run && !MapDeviceRuntime::IsRunRewardable(s.run))) return;
        const auto& snap = *s.stats;
        const auto bonus = s.critical ? Core::EngineWeaponTargetCritical(snap, false,
            snap.weaponLocal[s.offHand ? 1 : 0].critDamageBonusPct) : Core::TargetCriticalBonus{};
        const auto apply = [&](const RE::NiPointer<RE::Actor>& enemy, bool echo) {
            if (s.generation != CombatHooks::CombatGeneration() || PlaceOf(enemy.get()) != s.place) return;
            const auto life = PassiveRuntime::TargetLife(enemy.get(), true);
            auto base = s.damage;
            const auto factor = echo ? Core::NativeStrikeBoost::echoDamage : s.link.splashDamageMult;
            if (factor != 1.0) {
                Core::DamageTypeValues factors;
                factors.fill(factor);
                Core::ScaleDamagePacket(base, factors);
            }
            if (s.link.splashModifiers.holyflameStrike) Core::ConvertHolyflame(base);
            else if (s.link.nativeAncestralFire) Core::ConvertCombust(base, 0.0, 0);
            NativeHitDamage hit;
            if (s.link.connected) {
                hit = ResolveNativeHit(enemy.get(), base, snap, {.attack = true, .melee = true, .area = !echo,
                    .offHand = s.offHand, .supportDamage = s.link.supportDamage, .warcry = s.link.warcry,
                    .physicalMore = s.link.physicalDamageMult }, false, s.mace,
                    s.link.noElemental, s.link.noChaos, bonus, &life);
            } else {
                Core::ConvertGlobalHitDamage(base, snap.passiveAilments, false);
                s.link.warcry.Apply(base, snap.dealNoElemental, snap.passiveAilments.dealOnlyFire);
                if (snap.passiveAilments.dealOnlyFire) Core::RestrictToFire(base);
                hit.hit = hit.ailments = base;
            }
            const auto& packet = hit.hit;
            const auto strongest = std::ranges::max_element(packet.byType, {}, &Core::DamageRange::Average);
            const auto type = static_cast<Core::DamageType>(strongest - packet.byType.begin());
            double dealt{}, physical{};
            if (!SkillExecution::DealDirectSkillDamage(enemy.get(), packet.TotalAverage(), type, false, false, false,
                    Core::PhysicalDamageFraction(packet), &packet, &s.link.penetrationPct, &snap, true, &dealt,
                    SkillExecution::Origin::SecondaryAttack, std::nullopt, &physical) ||
                s.generation != CombatHooks::CombatGeneration()) return;
            PassiveRuntime::RecordHit({ enemy.get(), s.critical, true, &snap, s.generation, hit.openingLife });
            const double scale = Core::MapSystem::EstimateVanillaHitPoe(1.0, snap.exileLevel, *g_pack);
            for (auto& range : hit.ailments.byType) { range.min *= scale; range.max *= scale; }
            auto mods = s.link.splashModifiers;
            mods.hand = s.offHand ? Core::AttackHand::Off : Core::AttackHand::Main;
            if (s.offHand) mods.offHandMace = s.mace;
            const auto& local = snap.weaponLocal[static_cast<std::size_t>(mods.hand)];
            mods.damageOverTimeScale = AilmentRuntime::VanillaHitDamageScale(snap.exileLevel);
            mods.damageDealtPoe = dealt * scale;
            mods.weaponArmourBreak = local.flatArmourBreak;
            mods.weaponSunderChancePct = local.sunderChancePct;
            if (echo) {
                mods.rageMeleeHit = true;
                mods.damageDealtPoe = dealt * scale * mods.damageOverTimeScale;
                if (s.link.echoSword) {
                    const auto* sword = player->GetEquippedObject(s.offHand);
                    if (sword && sword->GetFormID() == s.link.echoSword)
                        SwordSkillRuntime::Actions::DerivedContact(enemy.get(), s.generation,
                            packet.TotalAverage(), packet, s.critical, true, 0);
                }
                RallyRuntime::OnMeleeHit(enemy.get(), s.link.warcry, true);
                PassiveRuntime::Record(Core::PassiveCondition::MeleeHit, s.generation);
                PassiveRuntime::RecordAttackRecovery(snap, mods.hand, physical * scale * mods.damageOverTimeScale, s.generation);
                ModelEffects::Play(ModelEffects::kCycloneSteel.lowEnding,
                    enemy->GetPosition() + RE::NiPoint3{ 0, 0, 48 }, 0.9f, 0.2f);
            }
            (void)AilmentRuntime::ApplyPlayerHitAilments(enemy.get(), hit.ailments, s.critical,
                AilmentRuntime::HitKind::Attack, 0.0, snap.starforgeShock, 0, 0, 0, false, 0.0, mods,
                &s.link.penetrationPct, true, life, s.generation, echo ? s.stats : nullptr);
        };
        if (s.link.splashDamageMult > 0) {
            for (const auto& enemy : SkillExecution::CollectHostileTargets(player, s.center, s.link.splashRadius)) {
                if (enemy && PlaceOf(enemy.get()) == s.place && s.link.splash->TakeSecondary(enemy->GetFormID()))
                    apply(enemy, false);
            }
        }
        if (!s.link.ancestralEcho) return;
        const auto scene = FieldScene::Current();
        if (!scene || scene->generation != s.generation || scene->run != s.run ||
            !player->GetParentCell() || !player->GetParentCell()->GetbhkWorld()) return;
        // As for sword echoes, prefer nearby alternatives, then the primary.
        // An isolated surviving enemy can receive both hits. Neither hit
        // re-enters the engine attack hook or consumes another attack.
        auto targets = scene->Collect(s.center, kEchoRadius);
        const auto from = s.center + RE::NiPoint3{ 0, 0, 48 };
        std::erase_if(targets, [&](const auto& t) {
            const auto delta = t->GetPosition() + RE::NiPoint3{ 0, 0, 48 } - from;
            const float length = delta.Length();
            return !std::isfinite(length) || (length > 1 &&
                !(ProjectileRuntime::WallDistance(player, from, delta / length, length) >= length));
        });
        std::ranges::sort(targets, {}, [&](const auto& t) {
            return std::pair{ t->GetFormID() == s.primary, t->GetPosition().GetDistance(s.center) };
        });
        for (unsigned i = 0; i < Core::NativeStrikeBoost::echoCount && !targets.empty(); ++i) {
            if (scene != FieldScene::Current()) return;
            const auto& target = targets[i % targets.size()];
            if (scene->Eligible(target.get())) apply(target, true);
        }
    }

    void Tick(bool gamePaused)
    {
        const double wall = std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
        const double previous = std::exchange(g_lastTickSec, wall);
        const double elapsed = previous > 0.0 ? wall - previous : 0.0;
        if (gamePaused) {
            return;
        }
        // 로딩·멈칫한 긴 공백은 놀이 시간으로 세지 않는다.
        const double now = NowSec() + std::clamp(elapsed, 0.0, 0.25);
        g_playSec.store(now, std::memory_order_release);

        std::vector<Splash> splashes;
        std::vector<Aftershock> due;
        std::vector<ThunderBolt> bolts;
        {
            std::scoped_lock lock(g_mutex);
            g_strikes.gate.Advance(std::clamp(elapsed, 0.0, 0.25));
            splashes.swap(g_splashes);
            bolts.swap(g_bolts);
            g_bowEnchantmentHits.Expire(now, BowCombatRuntime::Epoch());
            std::erase_if(g_aftershocks, [&](const Aftershock& a) {
                if (a.dueAt > now) {
                    return false;
                }
                due.push_back(a);
                return true;
            });
        }
        // Query Precision outside g_mutex. Its active capsule can hit another
        // primary on the next frame (including an extended MeleeReach contact).
        const bool colliding = !splashes.empty() && MeleeReachRuntime::HasActiveCollision();
        for (auto& splash : splashes) {
            {
                std::scoped_lock lock(g_mutex);
                if (splash.generation != CombatHooks::CombatGeneration()) continue;
                if (!splash.link.hitOrder.Ready()) {
                    g_splashes.push_back(std::move(splash));
                    continue;
                }
                const bool active = colliding && std::ranges::any_of(g_hands, [&](const auto& hands) {
                    return hands[0].splash == splash.link.splash && now <= hands[0].strikeUntil;
                });
                if (!splash.link.splash->Finish(active)) {
                    if (active) g_splashes.push_back(std::move(splash));
                    continue;
                }
            }
            ApplySplash(splash);
        }
        for (const auto& bolt : bolts) {
            if (const auto victim = bolt.target.get()) {
                const auto at = victim->GetPosition();
                if (HeraldBurst(at, bolt.radiusPoe, bolt.damage, 0, Core::DamageType::Lightning, *bolt.stats,
                        bolt.stats->slotStats[bolt.slot], bolt.connected))
                    ProjectileRuntime::DrawSkyBolt(at, static_cast<float>(bolt.radiusPoe) * kPoeUnitToSkyrim);
            }
        }
        KeepReservedThunder();
        if (!due.empty()) {
            // '화염 피해만 준다' 패시브면 원래 타격도 화염으로 바뀌므로 여진도 화염으로 준다.
            const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            const auto type = snap && snap->passiveAilments.dealOnlyFire ? Core::DamageType::Fire : Core::DamageType::Physical;
            const auto place = PlaceOf(RE::PlayerCharacter::GetSingleton());
            for (const auto& a : due) {
                if (a.place != place) {
                    continue;
                }
                // 연출 모델은 반경 140에 맞춰져 있다. 조상 강화로 넓어진 여진은 그만큼 크게 보인다.
                SkillExecution::SpawnHarmlessVfx(a.origin, FormIds::kVfxSlamBurst, {},
                    a.radius / (static_cast<float>(kAftershockRadiusPoe) * kPoeUnitToSkyrim));
                ProjectileRuntime::DrawLinger(Core::LingerKind::Slam, a.origin, static_cast<float>(a.radius));
                CameraShake::Play(Core::ShakeKind::Aftershock, a.origin);
                const auto hits = SkillExecution::ExecuteAoESpell(a.origin, a.radius, a.damage, 0, type, a.critical,
                    a.openingExtra, a.openingLife, a.penetration ? &*a.penetration : nullptr, a.penetration ? snap.get() : nullptr, {},
                    a.types ? &*a.types : nullptr, a.distance.Active() ? &a.distance : nullptr, a.closeCombatPct);
                std::scoped_lock lock(g_mutex);
                ++g_diag.aftershocks;
                ++g_counts.aftershock;
                g_diag.aftershockTargets = hits;
                g_diag.aftershockDamage = a.damage;
                g_diag.aftershockRadius = a.radius;
            }
        }

        PendingCost observed;
        {
            std::scoped_lock lock(g_mutex);
            if (!g_pending) return;
            observed = *g_pending;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* values = player ? player->AsActorValueOwner() : nullptr;
        const auto* actorState = player ? player->AsActorState() : nullptr;
        if (!values || !actorState) {
            return;
        }
        const float stamina = values->GetActorValue(RE::ActorValue::kStamina);
        // 엔진은 공격 상태가 적중(kHit)으로 넘어갈 때 강공격 기력을 깎는다(R0 실측: 상태 2 → 3과 같은 프레임).
        const auto attackState = actorState->GetAttackState();
        const bool engineCharged = attackState == RE::ATTACK_STATE_ENUM::kHit ||
            attackState == RE::ATTACK_STATE_ENUM::kNextAttack || attackState == RE::ATTACK_STATE_ENUM::kFollowThrough;
        const bool discount = observed.costMult < 1.0;
        auto* held = discount ? player->GetEquippedObject(observed.left) : nullptr;
        const bool sameAttack = !discount || (held && held->GetFormID() == observed.weaponForm &&
            Gen1Active() && !player->IsDead());
        float extra = 0.0f;
        {
            std::scoped_lock lock(g_mutex);
            if (!g_pending || g_pending->sequence != observed.sequence) return;
            auto& pending = *g_pending;
            if (!sameAttack || pending.generation != CombatHooks::CombatGeneration() || now - pending.startedAt > kCostWatchSec) {
                g_pending.reset();
                return;
            }
            const float before = std::exchange(pending.lastStamina, stamina);
            const float engineCost = before - stamina;
            if (discount) {
                using State = RE::ATTACK_STATE_ENUM;
                if (attackState == State::kSwing) {
                    pending.refund.swing = true;
                    return;
                }
                if (!pending.refund.swing && (attackState == State::kDraw || attackState == State::kNone)) return;
                // Never credit a subsequent stamina loss (sprint, bash, or the
                // next swing) if the actual contact frame showed no debit.
                const auto it = g_engineCostByWeapon.find(pending.weaponForm);
                const double known = it != g_engineCostByWeapon.end() ? it->second : 0.0;
                extra = -static_cast<float>(pending.refund.AtContact(before, stamina, pending.costMult, known,
                    attackState == State::kHit));
                if (!(extra < 0)) {
                    g_pending.reset();
                    return;
                }
            }
            if (!engineCharged || engineCost < kMinEngineDrop) {
                return;
            }
            if (stamina > kMinEngineDrop) {
                g_engineCostByWeapon[pending.weaponForm] = engineCost;  // 바닥까지 깎인 값은 실제 비용보다 작아 기록하지 않는다
            }
            g_diag.lastEngineCost = engineCost;
            g_diag.lastExtraStamina = 0.0f;
            if (pending.unaffordable) {
                ++g_diag.unaffordableAttacks;
            } else {
                if (!discount)
                    extra = std::clamp(static_cast<float>(engineCost * (pending.costMult - 1.0)), 0.0f, std::max(0.0f, stamina));
                g_diag.lastExtraStamina = extra;
            }
            g_pending.reset();
        }
        if (observed.generation != CombatHooks::CombatGeneration()) return;
        if (extra > 0.0f) values->DamageActorValue(RE::ActorValue::kStamina, extra);
        else if (extra < 0.0f) values->RestoreActorValue(RE::ActorValue::kStamina, -extra);
    }

    void Reset()
    {
        std::scoped_lock lock(g_mutex);
        g_hands = {};
        g_holy = {};
        g_reckoning = {};
        g_slams = {};
        g_incoming = {};
        g_pending.reset();
        g_aftershocks.clear();
        g_splashes.clear();
        g_strikes = {};
        g_bolts.clear();
        g_lastBoostAt.reset();
        g_engineCostByWeapon.clear();
        g_lastDamage.clear();
        g_elementHits.clear();
        g_bowEnchantmentHits = {};
        g_thunder.Reset();
        g_counts = {};
    }

    double AncestralWait(std::uint64_t binding)
    {
        std::scoped_lock lock(g_mutex);
        return g_strikes.Remaining(CombatHooks::CombatGeneration(), binding);
    }

    TriggerCounts GetTriggerCounts()
    {
        std::scoped_lock lock(g_mutex);
        return g_counts;
    }

    namespace
    {
        Core::ActiveHeralds ActiveHeraldsFor(const PersistentState& st, const Core::StatSnapshot* snap,
            Core::WeaponClassification weapon)
        {
            Core::ActiveHeralds active;
            if (snap) active.requiredAttributeSkillLevels = snap->requiredAttributeSkillLevels;
            const auto poeTypes = Core::PoeWeaponTypes(weapon.kind, weapon.isWarhammer);
            for (std::size_t i = 0; i < st.slots.size(); ++i) {
                const auto& slot = st.slots[i];
                if (!slot.occupied || ((st.activeAuraMask >> i) & 1u) == 0) {
                    continue;
                }
                const auto& id = slot.gem.gemId;
                std::optional<int>* level = id == "gem.HeraldOfIce" ? &active.iceLevel
                    : id == "gem.HeraldOfAsh" ? &active.ashLevel
                    : id == "gem.HeraldOfThunder" ? &active.thunderLevel
                    : id == "gem.HeraldOfPlague" ? &active.plagueLevel : nullptr;
                if (!level) {
                    continue;
                }
                // Spirit 예약이 된(오라가 켜진) 칸만.
                if (!(snap && snap->slotStats[i].auraActive)) {
                    continue;
                }
                // 전령은 무기 14종(맨손 없음)이 필요하다. 무기를 벗으면 꺼진다(R5).
                const auto* def = g_pack->FindGem(id, 1);
                if (!def || !Core::MeetsWeaponRequirement(def->weaponTypes, poeTypes)) {
                    continue;
                }
                *level = std::max<int>(1, slot.gem.level);
                (level == &active.iceLevel ? active.iceQuality : level == &active.ashLevel ? active.ashQuality
                    : level == &active.thunderLevel ? active.thunderQuality : active.plagueQuality) = snap->SkillQuality(slot.gem.quality);
                if (level == &active.ashLevel) active.ashSlot = i;
                if (level == &active.iceLevel) active.iceSlot = i;
                if (level == &active.thunderLevel) active.thunderSlot = i;
                // 역병의 전령은 정신력 가산만 받으며 원래 중독의 강도를 복제한다.
                if (level == &active.plagueLevel) continue;
                const bool deadly = std::ranges::any_of(slot.gem.socketedGems,
                    [](const Core::GemInstance& g) { return g.gemId == "sup.DeadlyHerald"; });
                (id == "gem.HeraldOfIce" ? active.iceDeadly : id == "gem.HeraldOfAsh" ? active.ashDeadly : active.thunderDeadly) = deadly;
            }
            return active;
        }

        double HeraldDamageFactor(const Core::StatSnapshot* snap, Core::DamageType type, bool connected,
            bool* critical, double* openingDelta, const Core::ComputedSkillStats* slot, double* rolledCrit)
        {
            if (!snap || !snap->poe2Passives) return 1.0;
            const double increased = Core::HeraldIncreasePct(type, *snap, slot ? slot->supportDamage : Core::SupportDamage{}, connected);
            double critFactor = 1.0;
            if (const double chance = critical ? Core::HeraldCritChancePct(*snap, slot) : 0.0; chance > 0.0 && RollPercent(chance)) {
                critFactor += Core::ActiveRuleValues().critical.playerBonusPercent / 100.0 *
                    (slot ? slot->critDamageBonusMoreMult : 1.0);
                *critical = true;
            }
            if (rolledCrit) *rolledCrit = critFactor;
            if (openingDelta && connected)
                *openingDelta = critFactor * Core::HitIncreaseDelta(increased, snap->passiveAilments.OpeningBlowIncrease());
            return std::max(0.0, 1.0 + increased / 100.0) * critFactor;
        }

        void DrawAshBurst(const RE::NiPoint3& origin, float radius)
        {
            SkillExecution::SpawnAreaVfx(origin, FormIds::kVfxFireBurst, radius);
            ProjectileRuntime::DrawLinger(Core::LingerKind::HeraldAsh, origin, radius);
        }

        double HeraldProximity(const Core::SupportDamage& support, RE::Actor* target)
        {
            if (support.closeCombatPct <= 0.0) return 1.0;
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player ? support.CloseCombatMultiplier(
                player->GetPosition().GetDistance(target->GetPosition()) / (10.0 * kPoeUnitToSkyrim)) : 1.0;
        }

        void AshAttackBurst(const Core::HeraldKillResult::AshAttack& attack, const Core::StatSnapshot& snap,
            const Core::ComputedSkillStats& slot, const RE::NiPoint3& origin, RE::FormID killed, bool connected)
        {
            // The recorded overkill already includes difficulty. Direct damage applies it again.
            const double difficulty = SkillExecution::GetDifficultyMultiplier(false);
            const double scale = Core::ConvertOffenseHit(1.0, snap.exileLevel, *g_pack, *g_config);
            if (!(difficulty > 0 && scale > 0) || slot.dealNoElemental) return;
            const auto radius = attack.radius * slot.areaMult;
            const auto generation = CombatHooks::CombatGeneration();
            bool critical = false;
            double openingExtra = 0.0;
            double rolledCrit = 1.0;
            const auto factor = HeraldDamageFactor(&snap, Core::DamageType::Fire, connected, &critical, &openingExtra, &slot, &rolledCrit);
            const double base = attack.fireDamage / difficulty * slot.supportAreaDamageMult;
            const auto bonus = critical ? Core::TargetCriticalBonus::From(snap.passiveAilments,
                Core::ActiveRuleValues().critical.playerBonusPercent, 0.0, slot.critDamageBonusMoreMult) : Core::TargetCriticalBonus{};
            HeraldEffectScope scope;
            DrawAshBurst(origin, static_cast<float>(radius) * kPoeUnitToSkyrim);
            std::size_t ignited = 0;
            bool hit = false;
            for (const auto& actor : SkillExecution::CollectHostileTargets(RE::PlayerCharacter::GetSingleton(),
                     origin, static_cast<float>(radius) * kPoeUnitToSkyrim)) {
                if (!actor || actor->GetFormID() == killed || actor->IsDead()) continue;
                const auto life = PassiveRuntime::TargetLife(actor.get(), true);
                const bool opening = Core::IsOpening(life);
                const double targetBase = base * TargetCriticalFactor(actor.get(), bonus, &life) *
                    HeraldProximity(slot.supportDamage, actor.get());
                auto packet = Core::HeraldAttackDamage(Core::DamageType::Fire, targetBase / scale,
                    factor + (opening ? openingExtra : 0.0), rolledCrit, snap, slot.supportDamage, connected, opening);
                if (!SkillExecution::DealDirectSkillDamage(actor.get(), packet.TotalAverage() * scale, Core::DamageType::Fire, false,
                        false, false, Core::PhysicalDamageFraction(packet), &packet, &slot.penetrationPct, &snap)) continue;
                hit = true;
                SkillBuffRuntime::OnHit({ .target = actor.get(), .critical = critical, .stats = &snap, .generation = generation });
                Core::SkillAilmentModifiers mods;
                // Opening damage affects the direct hit only.
                if (opening) packet = Core::HeraldAttackDamage(Core::DamageType::Fire, targetBase / scale,
                    factor, rolledCrit, snap, slot.supportDamage, connected, false);
                mods.nonWeaponNonMelee = true;
                mods.alwaysIgnite = true;
                mods.heavyStunCharges = slot.supportHeavyStunCharges;
                mods.poisonChancePct = slot.supportPoisonChancePct;
                mods.cannotPoison = slot.dealNoChaos;
                const auto applied = AilmentRuntime::ApplyPlayerHitAilments(actor.get(), packet, critical,
                    AilmentRuntime::HitKind::Attack, 0.0, snap.starforgeShock, 0, 0, 0, false, 0.0, mods,
                    &slot.penetrationPct, true, life, generation);
                if (applied.appliedIgnite) ++ignited;
                if (opening && connected) PassiveRuntime::QueueInstantRecovery(snap.passiveAilments.OpeningLifeGain(), 0.0, generation);
            }
            if (hit) PassiveRuntime::RecordHit({ .critical = critical, .stats = &snap, .generation = generation });
            std::scoped_lock lock(g_mutex);
            ++g_diag.ashIgnites;
            ++g_counts.ash;
            g_diag.ashTargets = ignited;
            g_diag.ashOriginX = origin.x;
            g_diag.ashOriginY = origin.y;
        }

        void PruneLastDamageLocked(double now)
        {
            if (g_lastDamage.size() < 256) {
                return;
            }
            std::erase_if(g_lastDamage, [&](const auto& kv) { return now - kv.second.at > kKillSourceWindowSec; });
        }

        // 얼음·천둥의 전령의 폭발(주 갱신 스레드). 공격 적중이라 상태 이상과 칸의 보조를 재의 전령처럼 받는다. 이 처치는 역병의 전령만 부를 수 있다.
        bool HeraldBurst(const RE::NiPoint3& origin, double radiusPoe, double damage, RE::FormID vfx,
            Core::DamageType type, const Core::StatSnapshot& stats, const Core::ComputedSkillStats& slot, bool connected)
        {
            if (slot.dealNoElemental) return false;
            bool critical = false;
            double openingExtra = 0.0;
            double rolledCrit = 1.0;
            const double factor = HeraldDamageFactor(&stats, type, connected, &critical, &openingExtra, &slot, &rolledCrit);
            const double base = damage * slot.supportAreaDamageMult;
            const auto& support = slot.supportDamage;
            if (!(base > 0.0) || !(factor > 0.0 || openingExtra > 0.0 || support.gainAsPhysicalPct > 0.0)) return false;

            HeraldEffectScope scope;
            const float radius = static_cast<float>(radiusPoe) * kPoeUnitToSkyrim;
            SkillExecution::SpawnAreaVfx(origin, vfx, radius);
            const auto bonus = critical ? Core::TargetCriticalBonus::From(stats.passiveAilments,
                Core::ActiveRuleValues().critical.playerBonusPercent, 0.0, slot.critDamageBonusMoreMult) : Core::TargetCriticalBonus{};
            // Attack classification belongs to the ruleset, independent of socket occupancy.
            const auto* penetration = UsesUnifiedPenetration() ? &slot.penetrationPct : nullptr;
            const auto* attack = penetration || support.Active() ? &stats : nullptr;
            const double poePerPoint = Core::MapSystem::EstimateVanillaHitPoe(1.0, stats.exileLevel, *g_pack);
            const auto generation = CombatHooks::CombatGeneration();
            bool hit = false;
            for (const auto& actor : SkillExecution::CollectHostileTargets(RE::PlayerCharacter::GetSingleton(), origin, radius)) {
                if (!actor || actor->IsDead()) continue;
                const auto life = PassiveRuntime::TargetLife(actor.get(), true);
                const bool opening = Core::IsOpening(life);
                const double targetBase = base * TargetCriticalFactor(actor.get(), bonus, &life) *
                    HeraldProximity(support, actor.get());
                auto packet = Core::HeraldAttackDamage(type, targetBase, factor + (opening ? openingExtra : 0.0), rolledCrit, stats, support, connected, opening);
                double dealt = 0.0;
                if (!SkillExecution::DealDirectSkillDamage(actor.get(), packet.TotalAverage(), type, false, false, false,
                        Core::PhysicalDamageFraction(packet), &packet, penetration, attack, true, &dealt)) continue;
                hit = true;
                SkillBuffRuntime::OnHit({ .target = actor.get(), .critical = critical, .stats = &stats, .generation = generation });
                // 첫 타격의 증가는 적중 피해에만 붙는다.
                if (opening) packet = Core::HeraldAttackDamage(type, targetBase, factor, rolledCrit, stats, support, connected, false);
                for (auto& range : packet.byType) { range.min *= poePerPoint; range.max *= poePerPoint; }
                Core::SkillAilmentModifiers mods;
                mods.nonWeaponNonMelee = true;
                mods.neverFreeze = type == Core::DamageType::Cold;
                mods.neverShock = type == Core::DamageType::Lightning;
                mods.heavyStunCharges = slot.supportHeavyStunCharges;
                mods.poisonChancePct = slot.supportPoisonChancePct;
                mods.cannotPoison = slot.dealNoChaos;
                mods.damageOverTimeScale = AilmentRuntime::VanillaHitDamageScale(stats.exileLevel);
                mods.damageDealtPoe = dealt * poePerPoint;
                (void)AilmentRuntime::ApplyPlayerHitAilments(actor.get(), packet, critical, AilmentRuntime::HitKind::Attack,
                    0.0, stats.starforgeShock, 0, 0, 0, false, 0.0, mods, penetration, true, life, generation);
                if (opening && connected) PassiveRuntime::QueueInstantRecovery(stats.passiveAilments.OpeningLifeGain(), 0.0, generation);
            }
            if (hit) PassiveRuntime::RecordHit({ .critical = critical, .stats = &stats, .generation = generation });
            return true;
        }

        // 지금 예약되어 켜진 천둥의 전령의 구성. 없으면 0이다. snap이 없으면 예약은 보지 않는다.
        std::uint64_t ThunderSource(const PersistentState& state, const Core::StatSnapshot* snap)
        {
            std::uint64_t source = 0;
            for (std::size_t i = 0; i < state.slots.size(); ++i) {
                const auto& slot = state.slots[i];
                if (slot.occupied && slot.gem.gemId == "gem.HeraldOfThunder" && ((state.activeAuraMask >> i) & 1u) != 0 &&
                    (!snap || snap->slotStats[i].auraActive))
                    source = Core::HeraldSource(slot.gem);
            }
            return source;
        }

        void KeepThunder(const PersistentState& state, const Core::StatSnapshot* snap)
        {
            const auto source = ThunderSource(state, snap);
            std::scoped_lock lock(g_mutex);
            g_thunder.KeepOnly(source);
            g_diag.thunderPending = g_thunder.RemainingHits();
        }

        // 정신력이 모자라 예약이 풀리면 계산이 새로 나온다. 그때만 본다.
        void KeepReservedThunder()
        {
            const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            if (!snap || snap->version == g_thunderCheckedVersion) return;
            g_thunderCheckedVersion = snap->version;
            {
                std::scoped_lock lock(g_mutex);
                if (g_thunder.RemainingHits() <= 0) return;
            }
            KeepThunder(SaveLoad::GetStateCopy(), snap.get());
        }
    }

    void SyncHeralds()
    {
        {
            std::scoped_lock lock(g_mutex);
            if (g_thunder.RemainingHits() <= 0) return;
        }
        KeepThunder(SaveLoad::GetStateCopy(), nullptr);
    }

    void NoteBowEnchantedArrow(std::uint32_t arrow, Core::SkyrimWeaponKind kind, std::uint32_t weapon,
        std::uint32_t enchantment, std::uint64_t epoch, std::optional<double> shotProjectileChance)
    {
        if (!enchantment || !Gen1Active()) return;
        if (!shotProjectileChance) {
            const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            shotProjectileChance = stats ? stats->bowProjectileAilmentChanceIncPct : 0.0;
        }
        std::scoped_lock lock(g_mutex);
        if (epoch != BowCombatRuntime::Epoch()) return;
        g_bowEnchantmentHits.Launch(arrow, kind, weapon, enchantment, epoch, NowSec() + Core::BowShotState::kLifetimeSec,
            *shotProjectileChance);
    }

    void NoteBowEnchantmentContact(std::uint32_t arrow, std::uint32_t target, std::uint32_t weapon,
        std::uint32_t enchantment, std::uint64_t epoch)
    {
        if (!enchantment || !Gen1Active()) return;
        {
            std::scoped_lock lock(g_mutex);
            if (epoch != BowCombatRuntime::Epoch() || !g_bowEnchantmentHits.Contact(arrow, target, weapon, enchantment, epoch, NowSec())) return;
        }
        if (SaveLoad::IsTestSessionOpen()) SKSE::log::info("BowEnchant C: 화살 {:08X} 대상 {:08X} 무기 {:08X} 마법부여 {:08X}", arrow, target, weapon, enchantment);
    }

    bool MatchBowEnchantment(std::uint32_t target, std::uint32_t weapon, std::uint32_t enchantment,
        Core::DamageType element, std::uint64_t epoch, const std::function<void(double, double)>& apply)
    {
        if (!Gen1Active()) return false;
        using Status = Core::BowEnchantmentHits::Status;
        Core::BowEnchantmentHits::Result result;
        {
            std::scoped_lock lock(g_mutex);
            if (epoch != BowCombatRuntime::Epoch()) return true;
            result = g_bowEnchantmentHits.Effect(target, weapon, enchantment, element, epoch, NowSec(), apply);
            if (result.delivery.apply) {
                ++g_diag.weaponElementHits;
                ++g_diag.weaponElementMatched;
                g_diag.weaponElementDamage = result.delivery.weaponDamage;
            }
        }
        if (SaveLoad::IsTestSessionOpen()) {
            SKSE::log::info("BowEnchant 효과: 화살 {:08X} 대상 {:08X} 효과측 무기 {:08X} 마법부여 {:08X} 원소 {} "
                "적중선행 {} 효과선행 {} 중복 {} 젬처리 {} 후보없음 {}", result.arrow, target, weapon, enchantment,
                static_cast<int>(element), result.status == Status::Matched, result.status == Status::WaitingForHit,
                result.status == Status::Duplicate, result.status == Status::Covered, result.status == Status::Unrelated);
        }
        if (result.status == Status::Unrelated) return false;
        if (result.delivery.apply) result.delivery.apply(result.delivery.weaponDamage, result.delivery.projectileChance);
        return true;
    }

    void NoteWeaponHit(RE::Actor* target, double engineDamage, double lifeBefore, double healthDamage,
        std::uint32_t elementWeapon, Core::WeaponAilmentElements skillElements, std::uint32_t arrowHandle, std::uint64_t bowEpoch, bool axeHit,
        bool connected, double aftershockDamage, double openingExtra, double openingLife, const Core::DamagePacket* hitTypes,
        const Core::MeleeDistanceDamage& distance, const Core::NativeHitOrder& hitOrder)
    {
        if (!Gen1Active() || !target) {
            return;
        }
        const double now = NowSec();
        const auto position = target->GetPosition();
        const auto place = PlaceOf(target);
        bool thunderWaiting = false;
        std::optional<Core::BowEnchantmentHits::Effects> bowEffects;
        {
            std::scoped_lock lock(g_mutex);
            PruneLastDamageLocked(now);
            g_lastDamage[target->GetFormID()] = { now, Core::KillSource::WeaponHit, engineDamage, healthDamage, lifeBefore, axeHit, connected };
            const auto expired = [now](const ElementHit& hit) { return now - hit.at > kWeaponElementWindowSec; };
            if (g_elementHits.size() >= 256) {
                std::erase_if(g_elementHits, [&](const auto& kv) { return std::ranges::all_of(kv.second, expired); });
            }
            const bool current = bowEpoch == BowCombatRuntime::Epoch();
            if (current && arrowHandle && BowShotRuntime::HooksInstalled())
                bowEffects = g_bowEnchantmentHits.Hit(arrowHandle, target->GetFormID(), elementWeapon, bowEpoch, now, healthDamage, skillElements);
            if (bowEffects) {
                for (const auto& effect : *bowEffects) {
                    if (!effect.apply) continue;
                    ++g_diag.weaponElementHits;
                    ++g_diag.weaponElementMatched;
                    g_diag.weaponElementDamage = effect.weaponDamage;
                }
            } else if (elementWeapon && current) {
                g_bowEnchantmentHits.OtherWeaponHit(target->GetFormID());
                auto& hits = g_elementHits[target->GetFormID()];
                std::erase_if(hits, expired);
                hits.push_back({ now, elementWeapon, healthDamage, false, false, skillElements, hitOrder });
            }
            if (const auto shock = std::exchange(t_aftershock, {}); shock.targetId == target->GetFormID() &&
                (aftershockDamage > 0.0 || openingExtra > 0.0 || distance.Active())) {
                const auto queueAt = [&](const RE::NiPoint3& center) {
                    g_aftershocks.push_back({ now + kAftershockDelaySec, center, static_cast<float>(aftershockDamage),
                        shock.radius, place, shock.critical, openingExtra, openingLife, shock.penetration,
                        hitTypes ? std::optional{ *hitTypes } : std::nullopt, distance, shock.closeCombatPct });
                };
                for (unsigned n = 0; n < shock.count; ++n) queueAt(position);
                if (shock.directional) {
                    if (const auto* player = RE::PlayerCharacter::GetSingleton()) {
                        const auto yaw = player->GetAngleZ();
                        // The three centres are fixed 2.8 metres away. Area changes only the hit radius.
                        constexpr float spacing = 28.0f * kPoeUnitToSkyrim;
                        const RE::NiPoint3 ahead{std::sin(yaw) * spacing, std::cos(yaw) * spacing, 0.0f};
                        const RE::NiPoint3 side{ahead.y, -ahead.x, 0.0f};
                        queueAt(position + ahead);
                        queueAt(position + side);
                        queueAt(position - side);
                    }
                }
            }
            thunderWaiting = g_thunder.RemainingHits() > 0;
        }
        if (bowEffects) {
            for (const auto& effect : *bowEffects)
                if (effect.apply) effect.apply(effect.weaponDamage, effect.projectileChance);
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!thunderWaiting || target->IsDead() || SkillExecution::IsAllyOfPlayer(player, target)) {
            return;
        }
        // 천둥: 감전 처치 뒤의 무기 적중마다 대기 하나를 써서 그 대상에 번개(처치한 적중은 처치 판정보다 먼저 와 새 대기를 쓰지 않음).
        // 그사이 전령을 껐으면 남은 대기를 버린다.
        const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const auto state = SaveLoad::GetStateCopy();
        const auto active = ActiveHeraldsFor(state, snap.get(), EquipmentSync::ClassifyHeldWeapon(player, false));
        std::scoped_lock lock(g_mutex);
        if (!active.thunderLevel) {
            g_thunder.Reset();
        } else {
            g_thunder.KeepOnly(ThunderSource(state, snap.get()));
            if (const auto bolt = g_thunder.OnWeaponHit(Core::KillSource::WeaponHit)) {
                ++g_diag.thunderBolts;
                g_bolts.push_back({ target->GetHandle(), engineDamage * bolt->attackDamageMultiplier * bolt->damageMultiplier,
                    Core::PobCalcRadius(bolt->radius, snap->slotStats[*active.thunderSlot].areaOfEffectMod), connected, snap, *active.thunderSlot });
            }
        }
        g_diag.thunderPending = g_thunder.RemainingHits();
    }

    std::optional<ElementContact> TakeWeaponHitForElement(std::uint32_t targetId, Core::DamageType element, std::uint32_t weaponId)
    {
        if (!Gen1Active() || (element != Core::DamageType::Cold && element != Core::DamageType::Lightning)) {
            return std::nullopt;
        }
        const double now = NowSec();
        std::scoped_lock lock(g_mutex);
        const auto it = g_elementHits.find(targetId);
        if (it == g_elementHits.end()) {
            return std::nullopt;
        }
        // 효과는 자기 적중 바로 뒤에 온다(ML10). 같은 무기 폼의 일반 검을 함께 들었을 때 그 적중을 쓰지 않게 최근 적중부터 짝짓는다.
        for (auto& hit : it->second | std::views::reverse) {
            bool& taken = element == Core::DamageType::Cold ? hit.coldTaken : hit.lightningTaken;
            if (now - hit.at > kWeaponElementWindowSec || (weaponId != 0 && hit.weapon != weaponId)) {
                continue;
            }
            // 같은 무기·표적의 최근 적중에 이미 이 원소가 있었다. 과거 적중에 다시 짝짓지 않는다.
            if (hit.skillElements.Includes(element)) return std::nullopt;
            if (taken) continue;
            taken = true;
            ++g_diag.weaponElementHits;
            g_diag.weaponElementMatched += weaponId != 0;
            g_diag.weaponElementDamage = hit.healthDamage * hit.skillElements.Left(element);
            return ElementContact{ g_diag.weaponElementDamage, hit.order };
        }
        return std::nullopt;
    }

    void NoteSecondaryAttack(RE::FormID targetId, double lifeBefore, double healthDamage)
    {
        if (!Gen1Active() || t_heraldEffect || !targetId || !(healthDamage > 0.0)) return;
        const double now = NowSec();
        std::scoped_lock lock(g_mutex);
        PruneLastDamageLocked(now);
        g_lastDamage[targetId] = { now, Core::KillSource::SecondaryAttack, 0.0, healthDamage, lifeBefore, false, true };
    }

    bool LastDamageWasLethal(RE::FormID targetId)
    {
        std::scoped_lock lock(g_mutex);
        const auto it = g_lastDamage.find(targetId);
        return it != g_lastDamage.end() && NowSec() - it->second.at <= kKillSourceWindowSec &&
            it->second.healthDamage > 0.0 && it->second.healthDamage >= it->second.lifeBefore;
    }

    void NoteOtherDamage(RE::FormID targetId, bool damageOverTime)
    {
        if (!Gen1Active() || targetId == 0) {
            return;
        }
        const double now = NowSec();
        const auto source = t_heraldEffect ? Core::KillSource::HeraldEffect
            : damageOverTime ? Core::KillSource::DamageOverTime : Core::KillSource::Spell;
        std::scoped_lock lock(g_mutex);
        PruneLastDamageLocked(now);
        auto& entry = g_lastDamage[targetId];
        entry = { now, source, 0.0, 0.0, 0.0 };
    }

    std::function<void()> PrepareKillEffects(RE::Actor* victim, bool killedByPlayer)
    {
        if (!Gen1Active() || !victim) {
            return {};
        }
        const RE::FormID victimId = victim->GetFormID();
        const double now = NowSec();
        std::optional<LastPlayerDamage> blow;
        {
            std::scoped_lock lock(g_mutex);
            if (const auto it = g_lastDamage.find(victimId); it != g_lastDamage.end()) {
                if (now - it->second.at <= kKillSourceWindowSec) {
                    blow = it->second;
                }
                g_lastDamage.erase(it);
            }
            g_diag.lastKillSource = static_cast<int>(blow ? blow->source : Core::KillSource::Other);
        }
        if (!killedByPlayer) return {};
        const auto killingBlow = blow.value_or(LastPlayerDamage{});
        const bool weaponKill = killingBlow.source == Core::KillSource::WeaponHit;
        const auto* values = victim->AsActorValueOwner();
        const auto deathStats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        auto poisons = deathStats && deathStats->poe2HeraldPlagueActive ?
            AilmentRuntime::CapturePoisonsForSpread(victim) : std::vector<Core::AilmentInstance>{};
        if (!weaponKill && killingBlow.source != Core::KillSource::SecondaryAttack && poisons.empty()) return {};
        const Core::KillEvent event{
            .source = killingBlow.source,
            .victimFrozen = weaponKill && AilmentRuntime::IsFrozen(victimId),
            .victimShocked = weaponKill && AilmentRuntime::ShockDamageMultiplier(victimId) > 1.0 + 1e-9,
            .killingBlowDamage = killingBlow.healthDamage,
            .lifeBeforeBlow = killingBlow.lifeBefore,
            .victimMaxLife = values ? static_cast<double>(values->GetPermanentActorValue(RE::ActorValue::kHealth)) : 0.0,
            .victimPoisoned = !poisons.empty(),
            .playerFinalBlow = killedByPlayer,
        };
        return [event, poisons = std::move(poisons), killingBlow, origin = victim->GetPosition(), victimId, place = PlaceOf(victim)]() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!place || PlaceOf(player) != place) return;
            const auto state = SaveLoad::GetStateCopy();
            const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            const auto active = ActiveHeraldsFor(state, snap.get(),
                EquipmentSync::ClassifyHeldWeapon(player, false));
            if (event.source == Core::KillSource::WeaponHit && killingBlow.axe && snap) PassiveRuntime::TryGrantOnslaught(*snap);
            const auto result = Core::EvaluateHeraldKill(event, active, *g_pack);
            if (result.ice) {
                const double damage = killingBlow.engineDamage * result.ice->attackDamageMultiplier * result.ice->damageMultiplier;
                const auto& slot = snap->slotStats[*active.iceSlot];
                const auto radius = Core::PobCalcRadius(result.ice->radius, slot.areaOfEffectMod);
                if (HeraldBurst(origin, radius, damage, FormIds::kVfxIceNova, Core::DamageType::Cold, *snap, slot, killingBlow.connected)) {
                    ProjectileRuntime::DrawLinger(Core::LingerKind::HeraldIce, origin, static_cast<float>(radius) * kPoeUnitToSkyrim);
                    std::scoped_lock lock(g_mutex);
                    ++g_diag.iceBursts;
                    ++g_counts.ice;
                }
            }
            if (result.ashAttack && snap && active.ashSlot && g_config) {
                AshAttackBurst(*result.ashAttack, *snap, snap->slotStats[*active.ashSlot], origin, victimId, killingBlow.connected);
            }
            if (result.ash && snap && g_config) {
                // 초과 피해는 난이도 배율까지 곱한 실제 생명 단위다. 점화 체계는 PoE 단위이고 틱마다 난이도 배율을 다시 곱하므로,
                // 주는 피해 환산(선형)과 난이도 배율의 역으로 되돌린다.
                const double skyrimPerPoe = Core::ConvertOffenseHit(1.0, snap->exileLevel, *g_pack, *g_config) *
                    SkillExecution::GetDifficultyMultiplier(false);
                if (skyrimPerPoe > 0.0) {
                    const double poeDps = result.ash->baseIgniteDamagePerSec * result.ash->damageMultiplier / skyrimPerPoe *
                        HeraldDamageFactor(snap.get(), Core::DamageType::Fire, false);
                    HeraldEffectScope scope;
                    const float radius = static_cast<float>(Core::HeraldRadius(snap.get(), result.ash->radius, Core::HeraldEffect::Ash)) *
                        kPoeUnitToSkyrim;
                    DrawAshBurst(origin, radius);
                    const auto ignited = AilmentRuntime::ApplyIgniteAround(origin, radius, poeDps, result.ash->durationSec, victimId);
                    std::scoped_lock lock(g_mutex);
                    ++g_diag.ashIgnites;
                    ++g_counts.ash;
                    g_diag.ashTargets = ignited;
                    g_diag.ashOriginX = origin.x;
                    g_diag.ashOriginY = origin.y;
                }
            }
            if (result.plague && snap) {
                const auto radius = Core::HeraldRadius(snap.get(), result.plague->radius, Core::HeraldEffect::Plague);
                for (const auto& poisoned : AilmentRuntime::SpreadPoisonsAround(origin, static_cast<float>(radius) * kPoeUnitToSkyrim, victimId,
                         poisons, result.plague->enemiesPerPoison, result.plague->hinderChancePct, snap->passiveAilments.hinderDurationIncPct))
                    ProjectileRuntime::DrawPlagueStream(origin, *poisoned);
                std::scoped_lock lock(g_mutex);
                ++g_counts.plague;
            }
            if (result.thunder) {
                std::scoped_lock lock(g_mutex);
                g_thunder.OnKill(result, ThunderSource(state, snap.get()));
                ++g_counts.thunder;
                g_diag.thunderPending = g_thunder.RemainingHits();
            }
        };
    }

    std::optional<AttackSlotView> DescribeAttackSlot(const PersistentState& state, std::size_t slotIndex,
        const Core::StatSnapshot* stats)
    {
        if (!Gen1Active() || slotIndex >= state.slots.size() || !state.slots[slotIndex].occupied) {
            return std::nullopt;
        }
        const auto& slot = state.slots[slotIndex];
        const auto kind = Core::ParseAttackBindingId(slot.gem.gemId);
        const bool bow = Core::SaveRecord::CanAssignGemToInput(Core::SkillInputSlot::BowRelease, slot.gem.gemId);
        const bool sword = slot.gem.gemId == Core::SwordSkills::kEngage || slot.gem.gemId == Core::SwordSkills::kEviscerate;
        if (!kind && !bow && !sword) return std::nullopt;
        AttackSlotView view;
        view.input = bow ? Core::SkillInputSlot::BowRelease :
            (kind == Core::NativeAttackKind::MeleeSlam || slot.gem.gemId == Core::SwordSkills::kEviscerate) ?
                Core::SkillInputSlot::PowerAttack : Core::SkillInputSlot::NormalAttack;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto weapon = EquipmentSync::ClassifyHeldWeapon(player, false);
        if (sword && weapon.kind != Core::SkyrimWeaponKind::OneHandSword && weapon.kind != Core::SkyrimWeaponKind::TwoHandSword) {
            const auto left = EquipmentSync::ClassifyHeldWeapon(player, true);
            if (left.kind == Core::SkyrimWeaponKind::OneHandSword) weapon = left;
        }
        const auto ready = [&](const Core::SkillSlot& candidate) {
            return bow ? BowCombatRuntime::Readiness(candidate, stats) : Core::InputReadiness::Ready;
        };
        auto resolved = Core::ResolveInput(state.inputAssignments, state.slots, view.input, weapon, ready, *g_pack);
        const bool crossbow = weapon.kind == Core::SkyrimWeaponKind::Crossbow;
        if (bow && (crossbow || weapon.kind == Core::SkyrimWeaponKind::Bow)) {
            auto sneak = Core::ResolveBowRelease(state.inputAssignments, state.slots, crossbow, true, ready, *g_pack);
            view.sneakSnipe = sneak.slotIndex == slotIndex && resolved.slotIndex != slotIndex;
            if (player && player->IsSneaking()) resolved = std::move(sneak);
        }
        view.resolvedSlot = resolved.slotIndex ? static_cast<int>(*resolved.slotIndex) : -1;
        view.resolved = view.resolvedSlot == static_cast<int>(slotIndex);
        view.assigned = state.inputAssignments[static_cast<std::size_t>(view.input)] == slotIndex;
        view.cycloneFirst = view.resolved && view.input == Core::SkillInputSlot::PowerAttack &&
            CycloneTakesPowerAttack(state, weapon);
        view.weaponMismatch = bow ? weapon.kind != (g_pack->FiresBolts(slot.gem.gemId) ?
            Core::SkyrimWeaponKind::Crossbow : Core::SkyrimWeaponKind::Bow) :
            view.resolved && resolved.disabledReason == Core::InputDisabledReason::WeaponMismatch;
        if (bow) view.readiness = BowCombatRuntime::Readiness(slot, stats);
        view.candidates = static_cast<int>(std::ranges::count_if(state.slots, [&](const Core::SkillSlot& slot) {
            return slot.occupied && Core::SaveRecord::CanAssignGemToInput(view.input, slot.gem.gemId, g_pack);
        }));
        return view;
    }

    void SetAftershockAlwaysForTest(bool always) noexcept
    {
        g_aftershockAlwaysForTest.store(always, std::memory_order_release);
    }

    void SetAftershockRollForTest(std::optional<double> rollPct) noexcept
    {
        g_aftershockRollForTest.store(rollPct.value_or(-1.0), std::memory_order_release);
    }

    DiagnosticsForTest GetDiagnosticsForTest()
    {
        std::scoped_lock lock(g_mutex);
        return g_diag;
    }

    void ResetDiagnosticsForTest()
    {
        std::scoped_lock lock(g_mutex);
        g_diag = {};
    }
}
