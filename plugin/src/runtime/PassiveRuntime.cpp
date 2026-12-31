#include "PCH.h"
#include "core/DamageConversion.h"
#include "core/RulesPack.h"
#include "core/DefensiveLife.h"
#include "core/PeriodicGlory.h"
#include "runtime/RallyRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/CycloneRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/InfusionRuntime.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/ModState.h"
#include "runtime/NativeAttackRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillBuffRuntime.h"
#include "runtime/ElementalFieldRuntime.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/SwordSkillRuntime.h"
#include "runtime/CrushRuntime.h"
#include "runtime/DaggerSkillRuntime.h"
#include "runtime/SpiritRuntime.h"
#include "runtime/RetinueRuntime.h"
#include "runtime/SkillExecution.h"
#include "runtime/SkillCues.h"
#include "runtime/TotemRuntime.h"
#include "runtime/SkillMotion.h"

#include <random>

namespace SkyrimPoE::Runtime::PassiveRuntime
{
    namespace
    {
        using PC = Core::PassiveCondition;
        std::mutex historyMutex;
        Core::PassiveEventHistory history;
        Core::RagePool rage;
        std::uint16_t publishedRage = 0;
        Core::ChargePool charges;

        double RollPercent()
        {
            thread_local std::mt19937 rng{std::random_device{}()};
            return std::uniform_real_distribution<double>(0.0, 100.0)(rng);
        }

        // historyMutex를 쥔 채 부른다.
        void NoteGained(Core::ChargeKind kind)
        {
            if (kind == Core::ChargeKind::Power) history.Record(PC::GainedPower);
        }
        Core::TimedRecovery recovery;
        Core::DelayedLifeLoss delayedLoss;
        Core::LifeOverflow overflow;
        Core::PeriodicGlory glory;

        double LeechAtCurrentLife(const Core::StatSnapshot& stats, double amount)
        {
            if (!(amount > 0.0) || !stats.passiveAilments.HasAbundance()) return amount;
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* av = player ? player->AsActorValueOwner() : nullptr;
            if (!av) return 0.0;
            const double maximum = player->GetActorValueMax(RE::ActorValue::kHealth);
            const double current = av->GetActorValue(RE::ActorValue::kHealth);
            return maximum > 0.0 && current > 0.0
                ? Core::LifeOverflow::LeechAmount(amount, current >= maximum) : 0.0;
        }

        Core::RecoveryAmounts pendingInstantRecovery{};
        constexpr double kNearbyInterval = 0.25;
        std::atomic_bool resetNearby{true};
        // Only the main update and AutoTest access the scan cache.
        Core::PassiveObservations nearby;
        NearbySample lastScan;
        unsigned rareWithinPresence{};
        bool observedAllies{};
        double untilScan = 0.0;

        // historyMutex를 쥔 채 부른다. 소모로 얻는 회복은 주 갱신에서 준다. 충전을 쓰는 길은 모두 여기를 지난다.
        void QueueConsumptionRecovery(const Core::StatSnapshot& stats, const Core::PerCharge<unsigned>& consumed)
        {
            const auto& p = stats.passiveAilments;
            using Core::ChargeKind;
            pendingInstantRecovery[0] += stats.poeMaxLife * p.lifePerEnduranceConsumedPct / 100.0 * consumed[Index(ChargeKind::Endurance)];
            if (!stats.bloodMagic)
                pendingInstantRecovery[1] += stats.poeMaxMana * p.manaOnPowerConsumedPct / 100.0 * consumed[Index(ChargeKind::Power)];
            if (consumed[Index(ChargeKind::Endurance)]) SkillCues::Spend(SkillCues::Spent::Endurance);
            if (consumed[Index(ChargeKind::Frenzy)]) SkillCues::Spend(SkillCues::Spent::Frenzy);
            if (consumed[Index(ChargeKind::Power)]) SkillCues::Spend(SkillCues::Spent::Power);
        }

        class AttackEvents final : public RE::BSTEventSink<SKSE::ActionEvent>
        {
            RE::BSEventNotifyControl ProcessEvent(const SKSE::ActionEvent* event,
                RE::BSTEventSource<SKSE::ActionEvent>*) override
            {
                const auto generation = CombatHooks::CombatGeneration();
                using Type = SKSE::ActionEvent::Type;
                if (event && event->actor && event->actor->IsPlayerRef() &&
                    (event->type == Type::kWeaponSwing || event->type == Type::kBowRelease) && ModState::AllowsGameplay()) {
                    DaggerSkillRuntime::OnWeaponUse(generation, event->type == Type::kBowRelease);
                    Record(PC::Attacked, generation);
                }
                // 함성은 스카이림의 용언이다. 포효 키로 쓰는 파워(우리 대리 파워 포함)는 주문이라 여기에 들지 않는다.
                if (event && event->actor && event->actor->IsPlayerRef() && event->type == Type::kVoiceFire &&
                    event->sourceForm && event->sourceForm->Is(RE::FormType::Shout) && ModState::AllowsGameplay()) {
                    DaggerSkillRuntime::OnOtherSkill(generation);
                    SkillBuffRuntime::OnWarcry(generation);
                    // Ordinary voice powers have no PoE gem radius. Use the four-metre warcry radius.
                    CrushRuntime::OnWarcry(40.0 * Core::kPoe2ToSkyrimDistanceScale);
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        AttackEvents attackEvents;
        bool SamePlace(RE::Actor* a, RE::Actor* b)
        {
            return a->GetParentCell() && (a->GetParentCell() == b->GetParentCell() ||
                (a->GetWorldspace() && a->GetWorldspace() == b->GetWorldspace()));
        }

        bool OwnMinion(RE::PlayerCharacter* player, RE::Actor* actor, bool choiceRules)
        {
            if (!choiceRules) return actor->IsSummonedByPlayer();
            // Reanimated bodies can be commanded without the summoned-creature process flag.
            const auto* state = actor->AsActorState();
            return Core::IsOwnedMinion(actor->IsSummoned(), state && state->IsReanimated(),
                actor->GetCommandingActor().get() == player);
        }

        bool RareOrUnique(RE::Actor* actor)
        {
            const auto profile = MonsterRuntime::GetProfileCopy(actor->GetFormID());
            return (profile && profile->rarity >= Core::MonsterRarity::Rare) || SkillExecution::IsBossOrDragon(actor);
        }

        std::unordered_set<RE::FormID> enemiesInWitherPresence;
        double PresenceRadius(const Core::PassiveStatTotals& stats)
        {
            // No target, even one at distance zero. Surrounded still uses its separate radius.
            if (DaggerSkillRuntime::Hidden()) return -1.0;
            return Core::PassiveRadius(Core::kPresenceRadiusBase, stats.presenceAreaIncPct, Core::kPoe2ToSkyrimDistanceScale);
        }

        void ObserveNearby(RE::PlayerCharacter* player, const Core::PassiveStatTotals& p, Core::PassiveObservations& obs, bool countBlind)
        {
            const auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) return;
            const double presence = PresenceRadius(p);
            const double surrounded = Core::PassiveRadius(Core::kSurroundedRadiusBase, p.surroundedAreaIncPct, Core::kPoe2ToSkyrimDistanceScale);
            const auto scanStart = std::chrono::steady_clock::now();
            std::unordered_set<RE::FormID> inside;
            Core::NearbyPassives counts{presence, surrounded};
            for (const auto& handle : lists->highActorHandles) {
                const auto ptr = handle.get();
                auto* actor = ptr.get();
                if (!actor || actor == player || actor->IsDead() || !actor->Is3DLoaded() ||
                    actor->IsDisabled() || actor->IsDeleted() || !SamePlace(actor, player)) continue;
                const double distance = actor->GetPosition().GetDistance(player->GetPosition());
                if (distance > std::max(presence, surrounded)) continue;
                if (SkillExecution::IsAllyOfPlayer(player, actor)) {
                    if (TotemRuntime::IsTotem(actor)) continue;
                    const bool minion = OwnMinion(player, actor, p.choiceRules);
                    counts.ObserveAlly(distance, actor->IsPlayerTeammate(), minion);
                    if (p.allies.attackPerMinionPct && minion && distance <= presence) ++obs.allies.nearbyMinions;
                } else if (actor->IsHostileToActor(player)) {
                    if (countBlind && distance <= presence && AilmentRuntime::Debuffs(actor->GetFormID()).blind.seconds > 0.0)
                        ++obs.blindedEnemies;
                    if (p.witherPresenceSeconds > 0 && distance <= presence) {
                        inside.insert(actor->GetFormID());
                        if (!enemiesInWitherPresence.contains(actor->GetFormID())) AilmentRuntime::WitherOnEntry(actor, p);
                    }
                    // One and two eligible enemies have different effects for Lead the Crusade.
                    const bool needRare = p.allies.gloryPerRare || !counts.rareEnemy || (p.choiceRules && counts.rareEnemies < 2);
                    counts.ObserveEnemy(distance, needRare && distance <= presence && RareOrUnique(actor));
                }
            }
            lastScan = { counts.hostiles, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - scanStart).count() };
            enemiesInWitherPresence.swap(inside);
            counts.Apply(obs);
            rareWithinPresence = counts.rareEnemies;
        }
    }

    NearbySample LastNearbySample() { return lastScan; }

    void InstallAttackListener()
    {
        if (auto* source = SKSE::GetActionEventSource()) source->AddEventSink(&attackEvents);
    }

    void RecordHit(const HitReport& hit)
    {
        if (SaveLoad::WorldGemGeneration() != 1) return;
        {
            std::scoped_lock lock(historyMutex);
            if (hit.generation != CombatHooks::CombatGeneration()) return;
            history.Record(PC::Hit);
            history.Record(hit.critical ? PC::Crit : PC::NonCrit);
            if (hit.openingLife > 0.0) pendingInstantRecovery[0] += hit.openingLife;
            if (hit.critical && hit.stats && hit.stats->passiveAilments.arcaneSurgeOnCritChancePct > 0.0 &&
                RollPercent() < hit.stats->passiveAilments.arcaneSurgeOnCritChancePct)
                history.GrantArcaneSurge();
        }
        // 징표와 깃발은 자기 상태를 따로 잠근다. 두 잠금을 겹쳐 쥐지 않는다.
        if (hit.target && hit.stats) SkillBuffRuntime::OnHit(hit);
    }

    void GainGlory(const Core::StatSnapshot& stats, double amount, std::uint64_t generation,
        std::uint64_t gemInstanceId, std::uint32_t enemy, Core::GlorySource source, const Core::StatSnapshot* atEvent)
    {
        std::scoped_lock lock(historyMutex);
        if (generation == CombatHooks::CombatGeneration()) (void)glory.Gain(stats, gemInstanceId, amount, enemy, source, atEvent);
    }

    bool SpendGlory(const Core::StatSnapshot& stats, std::uint64_t gemInstanceId, std::uint64_t generation,
        bool beginEffect, double retain40ChancePct)
    {
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return false;
        const auto keep = stats.passiveAilments.allies.keepGloryPct;
        const double roll = keep > 0.0 ? RollPercent() : 100.0;
        const bool partial = roll >= keep && retain40ChancePct > 0.0 && RollPercent() < retain40ChancePct;
        return glory.TrySpend(stats, gemInstanceId, roll, beginEffect, partial);
    }

    void EndGloryEffect(std::uint64_t gemInstanceId)
    {
        std::scoped_lock lock(historyMutex);
        glory.EndEffect(gemInstanceId);
    }

    TotemResources ReadTotemResources(std::uint64_t generation)
    {
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return {};
        const auto counts = charges.Counts();
        return { counts[Core::Index(Core::ChargeKind::Endurance)], counts[Core::Index(Core::ChargeKind::Power)],
            rage.Current(), counts[Core::Index(Core::ChargeKind::Frenzy)] };
    }

    bool SpendTotemCharges(const Core::StatSnapshot& stats, unsigned endurance, unsigned power, std::uint64_t generation)
    {
        if (!stats.passiveAilments.choiceRules || MapDeviceRuntime::IsUninstallCleanupActive()) return false;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return false;
        using enum Core::ChargeKind;
        const auto available = charges.Counts();
        if (available[Core::Index(Endurance)] < endurance || available[Core::Index(Power)] < power) return false;
        for (const auto kind : { Endurance, Power }) {
            const auto requested = kind == Endurance ? endurance : power;
            for (unsigned i = 0; i < requested; ++i) {
                (void)charges.Consume(kind, stats.chargeRules, RollPercent);
                history.Record(kind == Endurance ? PC::ConsumedEndurance : PC::ConsumedPower);
            }
        }
        QueueConsumptionRecovery(stats, { endurance, 0, power });
        return true;
    }

    void LimitRageForDarkness(unsigned maxRage, std::uint64_t generation)
    {
        std::scoped_lock lock(historyMutex);
        if (generation == CombatHooks::CombatGeneration()) rage.LimitForDarkness(maxRage);
    }

    void GainRage(const Core::StatSnapshot& stats, double amount, std::uint64_t generation)
    {
        if (!stats.passiveAilments.choiceRules || MapDeviceRuntime::IsUninstallCleanupActive()) return;
        std::scoped_lock lock(historyMutex);
        if (generation == CombatHooks::CombatGeneration()) rage.GainFromEvent(amount, stats.rageParameters);
    }

    void SetBannerPlanted(const Core::StatSnapshot& stats, std::uint64_t gemInstanceId, bool planted, double expiredCost)
    {
        std::scoped_lock lock(historyMutex);
        glory.SetActive(stats, gemInstanceId, planted, true);
        if (!planted && expiredCost > 0.0) glory.RefundBanner(stats, gemInstanceId, expiredCost);
    }

    unsigned ConsumeSwordFrenzy(const Core::StatSnapshot& stats, std::uint64_t generation)
    {
        if (stats.gemGeneration != 1 || MapDeviceRuntime::IsUninstallCleanupActive()) return 0;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return 0;
        const unsigned n = charges.ConsumeAll(Core::ChargeKind::Frenzy, stats.chargeRules, RollPercent);
        if (n) {
            history.Record(PC::ConsumedFrenzy);
            QueueConsumptionRecovery(stats, { 0, n, 0 });
        }
        return n;
    }

    void GainCharge(const Core::StatSnapshot& stats, Core::ChargeKind kind, unsigned amount, std::uint64_t generation)
    {
        if (amount == 0) return;
        std::scoped_lock lock(historyMutex);
        if (generation == CombatHooks::CombatGeneration())
            NoteGained(charges.Gain(kind, amount, stats.chargeRules, RollPercent, 0.0, SwordSkillRuntime::BlocksFrenzy(generation)));
    }

    void TryGrantOnslaught(const Core::StatSnapshot& stats, std::uint64_t generation)
    {
        const double chance = stats.passiveAilments.onslaughtOnAxeKillChancePct;
        if (chance <= 0.0) return;
        static thread_local std::mt19937 rng{std::random_device{}()};
        if (std::uniform_real_distribution<double>(0.0, 100.0)(rng) < chance) {
            std::scoped_lock lock(historyMutex);
            if (generation != CombatHooks::CombatGeneration()) return;
            history.GrantOnslaught();
        }
    }

    void RecordSpell(std::string spell, std::uint64_t generation, bool nonInstant)
    {
        if (SaveLoad::WorldGemGeneration() != 1 || spell.empty()) return;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        history.RecordSpell(std::move(spell), nonInstant);
    }

    void Record(PC event, std::uint64_t generation)
    {
        if (SaveLoad::WorldGemGeneration() != 1) return;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        history.Record(event);
    }

    void RecordStormAilments(std::uint32_t actor, bool ignite, bool freeze, std::uint64_t generation)
    {
        std::scoped_lock lock(historyMutex);
        if (generation == CombatHooks::CombatGeneration()) history.RecordStormAilments(actor, ignite, freeze);
    }

    void RecordPin(std::uint32_t actor, std::uint64_t generation)
    {
        std::scoped_lock lock(historyMutex);
        if (generation == CombatHooks::CombatGeneration()) history.RecordPin(actor);
    }

    void RecordIncomingHit(RE::PlayerCharacter* player, const Core::StatSnapshot& stats, RE::FormID attacker, std::uint64_t generation)
    {
        if (SaveLoad::WorldGemGeneration() != 1) return;
        // The caller has already excluded allies, self, DoT, evades and fully blocked hits.
        // Sample current life before damage, not the previous frame's Layer2 flag.
        bool activate = false;
        if (player && stats.passiveAilments.HasPainAttunementOnHit()) {
            const auto* av = player->AsActorValueOwner();
            const auto current = av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
            if (current > 0.0f) {
                const auto maximum = player->GetActorValueMax(RE::ActorValue::kHealth);
                activate = Core::GetPlayerLifeConditions(current, maximum, maximum, stats).lowLife;
            }
        }
        DaggerSkillRuntime::OnIncoming(generation);
        SkillBuffRuntime::OnIncomingHit(stats, attacker, generation);
        std::scoped_lock lock(historyMutex);
        if (generation == CombatHooks::CombatGeneration()) history.RecordIncomingHit(activate);
    }

    bool PainAttunementActive(std::uint64_t generation)
    {
        std::scoped_lock lock(historyMutex);
        return generation == CombatHooks::CombatGeneration() && history.PainAttunementActive();
    }

    void RecordRageHit(const Core::StatSnapshot& stats, double gain, bool tookDamage, std::uint64_t generation)
    {
        if (stats.rageParameters.maximum == 0 || (!tookDamage && gain <= 0) ||
            SaveLoad::WorldGemGeneration() != 1 || MapDeviceRuntime::IsUninstallCleanupActive()) return;
        bool fill = false;
        if (gain > 0.0 && stats.passiveAilments.rageFillChancePct > 0.0) {
            thread_local std::mt19937 rng(std::random_device{}());
            fill = std::uniform_real_distribution<double>(0.0, 100.0)(rng) < stats.passiveAilments.rageFillChancePct;
        }
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        if (tookDamage) rage.DelayLoss(stats.rageParameters);
        rage.GainFromHit(gain, fill, stats.rageParameters);
    }

    void RecordHeavyStun(const Core::StatSnapshot& stats, const Core::HeavyStunCharges& support, bool rare, bool unique,
        std::uint64_t generation)
    {
        if (stats.gemGeneration != 1 || MapDeviceRuntime::IsUninstallCleanupActive()) return;
        unsigned amount = unique ? static_cast<unsigned>(support.uniqueCount) : support.chancePct > 0.0 && RollPercent() < support.chancePct;
        if (rare || unique) amount += static_cast<unsigned>(stats.passiveAilments.enduranceOnRareHeavyStun);
        if (amount == 0) return;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        NoteGained(charges.Gain(Core::ChargeKind::Endurance, amount, stats.chargeRules, RollPercent, 0.0, SwordSkillRuntime::BlocksFrenzy(generation)));
    }

    bool ResolveDeflection(const Core::StatSnapshot& stats, bool natural, std::uint64_t generation)
    {
        const auto& passives = stats.passiveAilments;
        if (!passives.choiceRules || (!natural && !passives.HasFeint()) ||
            MapDeviceRuntime::IsUninstallCleanupActive()) return natural;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return natural;
        const auto result = history.ResolveDeflection(natural, passives.HasFeint());
        if (result.grantFrenzy)
            NoteGained(charges.Gain(Core::ChargeKind::Frenzy, 1, stats.chargeRules, RollPercent, 0.0, SwordSkillRuntime::BlocksFrenzy(generation)));
        return result.deflected;
    }

    void RecordImmobilise(const Core::StatSnapshot& stats, std::uint64_t generation)
    {
        if (stats.chargeRules.combatFrenzySeconds <= 0.0 || MapDeviceRuntime::IsUninstallCleanupActive()) return;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        NoteGained(charges.GainFromCombatFrenzy(stats.chargeRules, RollPercent, SwordSkillRuntime::BlocksFrenzy(generation)));
    }

    bool ConsumeRainFrenzy(const Core::StatSnapshot& stats, std::uint64_t generation)
    {
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration() ||
            !charges.Consume(Core::ChargeKind::Frenzy, stats.chargeRules, RollPercent)) return false;
        history.Record(PC::ConsumedFrenzy);
        QueueConsumptionRecovery(stats, { 0, 1, 0 });
        return true;
    }

    void RecordInfusionConsumed(const Core::StatSnapshot& stats, std::uint64_t generation)
    {
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        history.Record(PC::ConsumedInfusion);
        if (stats.infusionRules.powerChargeOnConsume)
            NoteGained(charges.Gain(Core::ChargeKind::Power, 1, stats.chargeRules, RollPercent, 0.0, SwordSkillRuntime::BlocksFrenzy(generation)));
    }

    double ConsumePowerForSpell(const Core::StatSnapshot& stats, SpellSource source)
    {
        const double more = stats.passiveAilments.powerChargeSpellMorePct;
        if (more <= 0.0) return 1.0;
        std::scoped_lock lock(historyMutex);
        if (!charges.Consume(Core::ChargeKind::Power, stats.chargeRules, RollPercent)) return 1.0;
        if (source == SpellSource::Proxy) history.RecordProxyPowerConsumption();
        else history.Record(PC::ConsumedPower);
        QueueConsumptionRecovery(stats, { 0, 0, 1 });
        return 1.0 + more / 100.0;
    }

    void QueueInstantRecovery(double lifePoe, double manaPoe, std::uint64_t generation)
    {
        if (!(lifePoe > 0.0 || manaPoe > 0.0)) return;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        pendingInstantRecovery[0] += lifePoe;
        pendingInstantRecovery[1] += manaPoe;
    }

    double OverflowLife(const Core::StatSnapshot& stats, RE::PlayerCharacter* player)
    {
        if (!player || !stats.passiveAilments.HasAbundance()) return 0.0;
        const double maximum = player->GetActorValueMax(RE::ActorValue::kHealth);
        std::scoped_lock lock(historyMutex);
        return overflow.Current(maximum);
    }

    double GloryForSkill(std::uint64_t gemId)
    {
        std::scoped_lock lock(historyMutex);
        return glory.Current(gemId);
    }

    void DiscardOverflow()
    {
        std::scoped_lock lock(historyMutex);
        overflow = {};
    }

    double SpendOverflow(const Core::StatSnapshot& stats, RE::PlayerCharacter* player, double amount, std::uint64_t generation)
    {
        if (!player || !(amount > 0.0) || !stats.passiveAilments.HasAbundance()) return amount;
        const double maximum = player->GetActorValueMax(RE::ActorValue::kHealth);
        std::scoped_lock lock(historyMutex);
        return generation == CombatHooks::CombatGeneration() ? overflow.Spend(amount, maximum) : amount;
    }

    double ResolveLifeLoss(const Core::StatSnapshot& stats, RE::PlayerCharacter* player,
        double raw, double difficulty, bool isHit, std::uint64_t generation)
    {
        if (!player || !(raw > 0.0) || !(difficulty > 0.0) || !std::isfinite(raw * difficulty)) return raw;
        const auto& p = stats.passiveAilments;
        if (p.HasAbundance()) return SpendOverflow(stats, player, raw * difficulty, generation) / difficulty;
        if (!isHit || !stats.rage || !p.HasRestraint()) return raw;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return raw;
        return delayedLoss.Split(raw * difficulty, stats.rage, isHit) / difficulty;
    }

    static void ApplyLifeLoss(RE::PlayerCharacter* player, const Core::StatSnapshot& stats, double loss,
        std::uint64_t generation)
    {
        if (!player || player->IsDead() || player->IsInKillMove() || !(loss > 0.0)) return;
        // This can be lethal. It is not another hit, spell or DoT. Do not roll
        // deflection, reapply difficulty, trigger recoup, or feed it back to ES.
        loss = SpendOverflow(stats, player, loss, generation);
        if (!(loss > 0.0) || generation != CombatHooks::CombatGeneration()) return;
        auto* values = player->AsActorValueOwner();
        if (!values) return;
        if (MapDeviceRuntime::IsPlayerInActiveMapCell() && MapDeviceRuntime::TryInterceptLethalHitFromHook(
                values->GetActorValue(RE::ActorValue::kHealth), loss, generation, 0)) return;
        values->DamageActorValue(RE::ActorValue::kHealth, static_cast<float>(loss));
    }

    void TickDelayedLifeLoss(RE::PlayerCharacter* player, const Core::StatSnapshot& stats, double dt)
    {
        if (!player || !stats.passiveAilments.choiceRules || !(dt > 0.0) || player->IsInKillMove()) return;
        const auto generation = CombatHooks::CombatGeneration();
        double loss;
        {
            std::scoped_lock lock(historyMutex);
            if (!delayedLoss.Active() || generation != CombatHooks::CombatGeneration()) return;
            loss = delayedLoss.Advance(dt);
        }
        ApplyLifeLoss(player, stats, loss, generation);
    }

    void ClearCombatResources(Core::StatEngine* engine, bool playerDied)
    {
        NativeAttackRuntime::ClearReckoning();
        InfusionRuntime::Reset();
        SkillBuffRuntime::Reset();
        ElementalFieldRuntime::Reset();
        WarcryRuntime::Reset();
        SwordSkillRuntime::Reset();
        CrushRuntime::Reset();
        DaggerSkillRuntime::Reset();
        SpiritRuntime::Reset(playerDied);
        RallyRuntime::Reset();
        RetinueRuntime::Reset();
        SkillMotion::Reset();
        {
            std::scoped_lock lock(historyMutex);
            history = {};
            rage = {};
            charges = {};
            recovery = {};
            delayedLoss = {};
            overflow = {};
            glory = {};
            pendingInstantRecovery = {};
            resetNearby.store(true);
        }
        if (engine) {
            engine->SetRage(0);
            engine->SetCharges({});
            engine->SetPassiveConditions({});
        }
    }

    void RecordFlame(const Core::StatSnapshot& stats, double lifePct, double manaPct, std::uint64_t generation)
    {
        if (!stats.poe2Passives || !stats.passiveAilments.choiceRules || MapDeviceRuntime::IsUninstallCleanupActive()) return;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        history.Record(PC::CollectedRemnant);
        recovery.AddFlame(Core::RecoveryResource::Life, stats.poeMaxLife * lifePct / 100.0 *
            std::max(0.0, 1.0 + stats.passiveAilments.lifeLeechRateIncPct / 100.0));
        if (!stats.bloodMagic) recovery.AddFlame(Core::RecoveryResource::Mana, stats.poeMaxMana * manaPct / 100.0);
    }

    void ClearFlames()
    {
        std::scoped_lock lock(historyMutex);
        recovery.ClearFlames();
    }

    void RecordLifeLeech(const Core::StatSnapshot& stats, double amountPoe, std::uint64_t generation)
    {
        if (!stats.poe2Passives || !(amountPoe > 0.0) || MapDeviceRuntime::IsUninstallCleanupActive()) return;
        amountPoe = LeechAtCurrentLife(stats, amountPoe);
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        recovery.AddLeech(Core::RecoveryResource::Life, amountPoe, stats.poeMaxLife,
            std::max(0.0, 1.0 + stats.passiveAilments.lifeLeechRateIncPct / 100.0));
    }

    void RecordAttackRecovery(const Core::StatSnapshot& stats, Core::AttackHand hand, double physicalPoe, std::uint64_t generation)
    {
        if (!stats.poe2Passives || MapDeviceRuntime::IsUninstallCleanupActive()) return;
        using enum Core::RecoveryResource;
        const auto& p = stats.passiveAilments;
        const auto& weapon = stats.weaponLocal[static_cast<std::size_t>(hand)];
        const double life = LeechAtCurrentLife(stats, physicalPoe * (p.attackLifeLeechPct + weapon.lifeLeechPct) / 100.0);
        const double mana = stats.bloodMagic ? 0.0 : physicalPoe * (p.attackManaLeechPct + weapon.manaLeechPct) / 100.0;
        const double perHit = p.lifePerAttackHit + weapon.lifePerHit;
        if (life <= 0.0 && mana <= 0.0 && perHit <= 0.0) return;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        recovery.AddLeech(Life, life, stats.poeMaxLife, std::max(0.0, 1.0 + p.lifeLeechRateIncPct / 100.0));
        recovery.AddLeech(Mana, mana, stats.poeMaxMana, 1.0, p.choiceRules ? p.manaLeechFasterPct : 0.0);
        pendingInstantRecovery[0] += perHit;
    }

    void RecordRecoup(RE::PlayerCharacter* player, const Core::StatSnapshot& stats, const RecoupHit& hit, std::uint64_t generation)
    {
        if (!stats.poe2Passives || MapDeviceRuntime::IsUninstallCleanupActive()) return;
        using enum Core::RecoveryResource;
        const auto& p = stats.passiveAilments;
        const double lifePct = p.lifeRecoupPct + hit.physicalFraction * p.physicalLifeRecoupPct +
            hit.elementalFraction * p.elementalLifeRecoupPct + (hit.deflected ? p.deflectedLifeRecoupPct : 0.0);
        const double shieldPct = p.shieldRecoupPct + hit.elementalFraction * p.elementalShieldRecoupPct;
        const double prevented = hit.preventedPhysicalPoe * p.preventedPhysicalLifeRecoupPct / 100.0;
        if (lifePct <= 0.0 && shieldPct <= 0.0 && p.manaRecoupPct <= 0.0 && prevented <= 0.0) return;
        const double maximum = player->GetActorValueMax(RE::ActorValue::kHealth);
        const double damagePoe = maximum > 0.0 ? hit.effectiveDamage * stats.poeMaxLife / maximum : 0.0;
        const double speed = 1.0 + p.recoupSpeedIncPct / 100.0;
        if (speed <= 0.0) return;
        std::scoped_lock lock(historyMutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        const double duration = Core::kRecoupSeconds / speed;
        recovery.AddRecoup(Life, damagePoe * lifePct / 100.0, duration);
        if (!stats.bloodMagic) recovery.AddRecoup(Mana, damagePoe * p.manaRecoupPct / 100.0, duration);
        if (stats.poeMaxEnergyShield > 0) recovery.AddRecoup(EnergyShield, damagePoe * shieldPct / 100.0, duration);
        recovery.AddRecoup(Life, prevented, Core::kPreventedPhysicalRecoupSeconds / speed);
    }

    void RecordBlock(RE::PlayerCharacter* player, const Core::StatSnapshot& stats, Core::EnergyShieldPool* es, RE::Actor* attacker, std::uint64_t generation)
    {
        if (stats.gemGeneration != 1) return;
        const auto* left = player->GetEquippedObject(true);
        const auto* armour = left ? left->As<RE::TESObjectARMO>() : nullptr;
        const bool raised = armour && armour->IsShield() && player->IsBlocking();
        {
            std::scoped_lock lock(historyMutex);
            if (generation != CombatHooks::CombatGeneration()) return;
            history.RecordBlock(raised);
            pendingInstantRecovery[0] += stats.passiveAilments.lifeOnBlock;
            if (!stats.bloodMagic) pendingInstantRecovery[1] += stats.passiveAilments.manaOnBlock;
            if (es && stats.poeMaxEnergyShield > 0 && stats.passiveAilments.esOnBlock > 0)
                es->Recover(es->Snapshot().max * stats.passiveAilments.esOnBlock / stats.poeMaxEnergyShield);
        }
        if (raised && stats.passiveAilments.shieldBlockDazeChancePct > 0)
            AilmentRuntime::DazeOnBlock(attacker, stats.passiveAilments, generation);
    }

    void Reset(Core::EnergyShieldPool* es)
    {
        std::scoped_lock lock(historyMutex);
        if (es) es->Clear();
        history = {};
        rage = {};
        publishedRage = 0;
        charges = {};
        recovery = {};
        delayedLoss = {};
        overflow = {};
        glory = {};
        pendingInstantRecovery = {};
        resetNearby.store(true);
    }

    Core::PassiveFlags TargetLife(RE::Actor* actor, bool checkOpening)
    {
        const auto* av = actor ? actor->AsActorValueOwner() : nullptr;
        if (!av) return {};
        const auto current = av->GetActorValue(RE::ActorValue::kHealth);
        const auto maximum = actor->GetActorValueMax(RE::ActorValue::kHealth);
        auto flags = Core::TargetLifeFlags(current, maximum, Core::ActiveRuleValues().lowLifeFraction);
        if (checkOpening) {
            const auto profile = MonsterRuntime::GetProfileCopy(actor->GetFormID());
            const auto rarity = profile ? profile->rarity : Core::MonsterRarity::Normal;
            flags.set(static_cast<std::size_t>(PC::TargetOpeningBlow),
                Core::IsOpeningBlow(current, maximum, rarity, SkillExecution::IsBossOrDragon(actor)));
        }
        return flags;
    }

    double OpeningBlowExtra(RE::Actor* actor, double extra)
    {
        if (extra == 0.0) return 0.0;
        return TargetLife(actor, true)[static_cast<std::size_t>(PC::TargetOpeningBlow)] ? extra : 0.0;
    }

    Core::PassiveObservations Target(RE::Actor* actor, Core::PassiveFlags life, bool needsTraits)
    {
        Core::PassiveObservations obs;
        obs.flags = life;
        if (!actor) return obs;
        obs.Set(PC::TargetFullyBroken, Core::ActiveEnemyArmourBreaks().IsFullyBroken(
            actor->GetFormID(), CombatHooks::CombatGeneration()));
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            obs.Set(PC::TargetDistance, true);
            obs.targetDistanceMetres = actor->GetPosition().GetDistance(player->GetPosition()) /
                (10.0 * Core::kPoe2ToSkyrimDistanceScale);
        }
        if (!needsTraits) return obs;
        obs.Set(PC::TargetRare, RareOrUnique(actor));
        obs.Set(PC::TargetUnique, SkillExecution::IsBossOrDragon(actor) &&
            !SkillExecution::IsAllyOfPlayer(RE::PlayerCharacter::GetSingleton(), actor));
        obs.Set(PC::TargetUndead, actor->HasKeywordString("ActorTypeUndead"));
        obs.Set(PC::TargetDemon, actor->HasKeywordString("ActorTypeDaedra"));
        obs.Set(PC::TargetHumanoid, actor->HasKeywordString("ActorTypeNPC"));
        obs.Set(PC::TargetBeast, actor->HasKeywordString("ActorTypeAnimal"));
        return obs;
    }

    double AllyArmour(RE::PlayerCharacter* player, RE::Actor* target, const Core::StatSnapshot& snapshot)
    {
        const auto& p = snapshot.passiveAilments;
        if (!p.choiceRules || p.allyPresenceArmour <= 0 || !player || player->IsDead() || !target ||
            target == player || TotemRuntime::IsTotem(target) || !SkillExecution::IsAllyOfPlayer(player, target) ||
            !SamePlace(player, target) || target->GetPosition().GetDistance(player->GetPosition()) > PresenceRadius(p))
            return 0.0;
        return p.allyPresenceArmour * SkillBuffRuntime::AllyBannerDefences(target, snapshot);
    }

    double AllyDamageFactor(RE::PlayerCharacter* player, RE::Actor* actor, RE::Actor* target, const Core::StatSnapshot& snapshot, bool attack)
    {
        const auto& p = snapshot.passiveAilments;
        if (!snapshot.poe2Passives || !player || !actor || actor == player || !target || target == player ||
            !SamePlace(player, actor) || !SkillExecution::IsAllyOfPlayer(player, actor) ||
            SkillExecution::IsAllyOfPlayer(player, target) || TotemRuntime::IsTotem(actor)) return 1.0;
        const bool minion = OwnMinion(player, actor, p.choiceRules);
        const bool follower = !minion && actor->IsPlayerTeammate();
        if (!minion && !follower) return 1.0;
        const double banner = attack ? SkillBuffRuntime::AllyBannerFactor(actor, snapshot) : 1.0;
        const bool nearbyActor = p.allyPresenceDamageIncPct &&
            actor->GetPosition().GetDistance(player->GetPosition()) <= PresenceRadius(p);
        bool immobilised = false;
        if (follower && p.allies.companionDamageVsImmobilisedPct) {
            const auto state = AilmentRuntime::GetStateCopy(target->GetFormID());
            immobilised = state && std::ranges::any_of(state->poise, [](const auto& poise) { return poise.activeRemaining > 0.0; });
        }
        const double increased = Core::AllyDamageIncrease(p, minion, follower, nearbyActor, immobilised);
        return banner * std::max(0.0, 1.0 + increased / 100.0);
    }

    void Tick(RE::PlayerCharacter* player, const Core::StatSnapshot& snapshot, Core::StatEngine& engine,
        Core::EnergyShieldPool* es, Core::PlayerLifeConditions life, double dt)
    {
        Core::PassiveObservations obs;
        std::uint16_t rageCount;
        const auto rageGeneration = CombatHooks::CombatGeneration();
        double rageLossFraction = 0.0;
        bool rageChanged;
        Core::PerCharge<std::uint8_t> chargeCounts;
        bool hasRecovery;
        Core::RecoveryAmounts instant{};
        const auto& p = snapshot.passiveAilments;
        if (resetNearby.exchange(false)) {
            untilScan = 0;
            nearby = {};
            enemiesInWitherPresence.clear();
            lastScan = {};
            rareWithinPresence = 0;
        }
        const bool countBlind = p.stolenSight || (p.conditional && p.conditional->groups.contains({PC::BlindedNearby}));
        if (p.allies.attackPerMinionPct || p.allies.gloryPerRare || countBlind || p.witherPresenceSeconds > 0 || (p.conditional && std::ranges::any_of(p.conditional->groups, [](const auto& entry) {
            return entry.first.kind >= PC::Companion && entry.first.kind <= PC::Surrounded;
        }))) {
            untilScan -= dt;
            if (untilScan <= 0) {
                nearby = {};
                rareWithinPresence = 0;
                ObserveNearby(player, p, nearby, countBlind);
                untilScan = kNearbyInterval;
            }
        } else {
            nearby = {};
            rareWithinPresence = 0;
            enemiesInWitherPresence.clear();
            untilScan = 0;
        }
        {
            std::scoped_lock lock(historyMutex);
            const auto consumed = charges.Advance(dt, snapshot.chargeRules, RollPercent);
            QueueConsumptionRecovery(snapshot, consumed);
            chargeCounts = charges.Counts();
            obs = history.Advance(dt, snapshot.passiveAilments.buffExpirySlowerPct,
                snapshot.passiveAilments.HasPainAttunementOnHit(), consumed);
            if (snapshot.spirit.lifeLossPerMinutePerRagePct > 0.0) {
                rageLossFraction = rage.ProtectedStackSeconds(dt, snapshot.rageParameters) *
                    snapshot.spirit.lifeLossPerMinutePerRagePct / 6000.0;
            }
            rageCount = rage.Advance(dt, snapshot.rageParameters);
            rageChanged = std::exchange(publishedRage, rageCount) != rageCount;
            if (!snapshot.passiveAilments.HasAbundance()) overflow = {};
            glory.Advance(snapshot, dt, rareWithinPresence);
            glory.Observe(obs.allies);
            if (glory.TakeReady()) SkillCues::GloryReady();
            hasRecovery = recovery.Active() || overflow.Active();
            instant = std::exchange(pendingInstantRecovery, {});
        }
        if (rageLossFraction > 0.0) {
            ApplyLifeLoss(player, snapshot, player->GetActorValueMax(RE::ActorValue::kHealth) * rageLossFraction, rageGeneration);
            if (player->IsDead() || CombatHooks::CombatGeneration() != rageGeneration) return;
        }
        if (rageChanged) engine.SetRage(rageCount);
        SkillCues::WearRage(rageCount, snapshot.rageParameters.maximum);
        engine.SetCharges(chargeCounts);
        const bool watchAllies = p.choiceRules && p.allies.UsesObservations();
        if (watchAllies) {
            obs.allies.nearbyMinions = nearby.allies.nearbyMinions + RetinueRuntime::NearbyMinions();
            obs.allies.hitRecently = p.allies.minionDamageOnRecentHitPct && obs.Matches({ PC::Hit, Core::kRecentlySeconds });
            SkillBuffRuntime::ObserveAllyBuffs(obs.allies);
        }
        // Publish a final empty observation on refund, even when no other condition requires polling.
        const bool clearAllies = std::exchange(observedAllies, watchAllies) && !watchAllies;
        const bool observesConditions = watchAllies || clearAllies || p.conditional || p.stolenSight || p.witherPresenceSeconds > 0.0 ||
            p.arcaneSurgeOnCritChancePct > 0.0 || p.onslaughtOnAxeKillChancePct > 0.0 ||
            snapshot.arcaneSurgeActive || snapshot.onslaughtActive;
        if (!observesConditions && !hasRecovery && instant[0] == 0.0 && instant[1] == 0.0) { untilScan = 0; enemiesInWitherPresence.clear(); return; }

        Core::RecoveryAmounts restored{};
        const bool abundance = p.HasAbundance();
        double lifeLeech = 0.0;
        const auto esState = es ? es->Snapshot() : Core::EnergyShieldState{};
        auto* av = player->AsActorValueOwner();
        const double maxHealth = player->GetActorValueMax(RE::ActorValue::kHealth);
        const double maxMana = player->GetActorValueMax(RE::ActorValue::kMagicka);
        double health = av->GetActorValue(RE::ActorValue::kHealth);
        double mana = av->GetActorValue(RE::ActorValue::kMagicka);
        using enum Core::RecoveryResource;
        if (hasRecovery) {
            std::scoped_lock lock(historyMutex);
            if (abundance ? overflow.Full(health, maxHealth) : health >= maxHealth) recovery.StopLeech(Life);
            if (mana >= maxMana || snapshot.bloodMagic) recovery.StopLeech(Mana);
            if (esState.current >= esState.max) recovery.StopLeech(EnergyShield);
            const auto& cap = Core::kLeechMaximumRate;
            restored = recovery.Advance(dt, { snapshot.poeMaxLife * cap[0] *
                std::max(0.0, 1.0 + p.maxLifeLeechRateIncPct / 100.0),
                snapshot.poeMaxMana * cap[1] * std::max(0.0, 1.0 + p.maxManaLeechRateIncPct / 100.0),
                snapshot.poeMaxEnergyShield * cap[2] }, &lifeLeech);
            obs.Set(PC::LeechingLife, recovery.IsLeeching(Life));
            obs.Set(PC::Leeching, recovery.IsLeeching(Life) || recovery.IsLeeching(Mana) || recovery.IsLeeching(EnergyShield));
        }
        const auto restoreActorValue = [&](RE::ActorValue value, double current, double maximum, double poeMaximum, double amount) {
            if (amount <= 0.0 || poeMaximum <= 0.0 || current >= maximum) return current;
            const double delta = std::min(maximum - current, amount * maximum / poeMaximum);
            av->RestoreActorValue(value, static_cast<float>(delta));
            return current + delta;
        };
        const double lifeFactor = std::max(0.0, 1.0 + p.incLifeRecoveryPct / 100.0);
        const double lifeAmount = (instant[0] + restored[0]) * lifeFactor;
        bool lifeAtLimit = false;
        if (abundance && snapshot.poeMaxLife > 0.0) {
            const double ratio = maxHealth / snapshot.poeMaxLife;
            double native;
            {
                std::scoped_lock lock(historyMutex);
                native = overflow.Recover(health, maxHealth, lifeAmount * ratio, lifeLeech * lifeFactor * ratio);
                lifeAtLimit = overflow.Full(health + native, maxHealth);
            }
            if (native > 0.0) av->RestoreActorValue(RE::ActorValue::kHealth, static_cast<float>(native));
            health += native;
        } else {
            health = restoreActorValue(RE::ActorValue::kHealth, health, maxHealth, snapshot.poeMaxLife, lifeAmount);
            lifeAtLimit = health >= maxHealth;
        }
        if (!snapshot.bloodMagic) {
            const double remnantRegen = p.choiceRules && dt > 0 ? snapshot.poeMaxMana * p.percentManaRegen / 100.0 *
                std::max(0.0, 1.0 + snapshot.incManaRegenPct / 100.0) * dt : 0.0;
            mana = restoreActorValue(RE::ActorValue::kMagicka, mana, maxMana,
                snapshot.poeMaxMana, (instant[1] + restored[1] + remnantRegen) * snapshot.manaRecoveryMult);
        }
        if (es && restored[2] > 0.0 && snapshot.poeMaxEnergyShield > 0.0) {
            es->Recover(restored[2] * esState.max / snapshot.poeMaxEnergyShield);
        }
        if ((obs.flags[static_cast<std::size_t>(PC::LeechingLife)] && lifeAtLimit) ||
            (p.choiceRules && hasRecovery && mana >= maxMana)) {
            std::scoped_lock lock(historyMutex);
            if (lifeAtLimit) recovery.StopLeech(Life);
            if (p.choiceRules && mana >= maxMana) recovery.StopLeech(Mana);
            obs.Set(PC::LeechingLife, recovery.IsLeeching(Life));
            obs.Set(PC::Leeching, recovery.IsLeeching(Life) || recovery.IsLeeching(Mana) || recovery.IsLeeching(EnergyShield));
        }
        if (!observesConditions) { untilScan = 0; enemiesInWitherPresence.clear(); return; }
        if (maxHealth > 0) obs.currentLife = snapshot.poeMaxLife * std::clamp(
            (health + OverflowLife(snapshot, player)) / maxHealth, 0.0, abundance ? 1.5 : 1.0);
        obs.Set(PC::FullLife, life.fullLife);
        obs.Set(PC::LowLife, life.lowLife);
        const double currentEs = es && restored[2] > 0.0 ? es->Snapshot().current : esState.current;
        Core::SetResourceConditions(obs, mana, maxMana, snapshot.bloodMagic, currentEs, esState.max);
        const auto ailments = AilmentRuntime::GetPlayerAilmentTimers();
        obs.Set(PC::DamagingAilment, ailments.ignite > 0 || ailments.bleed > 0);
        obs.Set(PC::Herald, snapshot.poe2HeraldActive);
        obs.Set(PC::Bleeding, ailments.bleed > 0);
        obs.Set(PC::Ignited, ailments.ignite > 0);
        obs.Set(PC::Shocked, ailments.shock > 0);
        obs.Set(PC::Chilled, ailments.chill > 0);
        obs.Set(PC::Frozen, ailments.freeze > 0);
        obs.Set(PC::Sprinting, player->AsActorState() && player->AsActorState()->IsSprinting());
        const auto* left = player->GetEquippedObject(true);
        const auto* armour = left ? left->As<RE::TESObjectARMO>() : nullptr;
        const auto* right = player->GetEquippedObject(false);
        const auto* leftWeapon = left ? left->As<RE::TESObjectWEAP>() : nullptr;
        const auto* rightWeapon = right ? right->As<RE::TESObjectWEAP>() : nullptr;
        obs.Set(PC::DualWield, leftWeapon && rightWeapon &&
            !EquipmentSync::IsTwoHandedWeapon(leftWeapon) && !EquipmentSync::IsTwoHandedWeapon(rightWeapon));
        obs.Set(PC::Shield, armour && armour->IsShield());
        obs.Set(PC::Channel, CycloneRuntime::IsActive());
        obs.flags |= nearby.flags;
        obs.blindedEnemies = nearby.blindedEnemies;
        engine.SetPassiveConditions(obs);
    }
}
