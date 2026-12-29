#include "test_harness.h"

#include "core/AllyPassives.h"
#include "core/EnergyShield.h"
#include "core/KillTracker.h"
#include "core/PeriodicGlory.h"
#include "core/SkillBuffs.h"

#include <memory>

using namespace SkyrimPoE::Core;

namespace
{
    void AddAlly(PassiveStatTotals& p, std::string_view line)
    {
        p.poe2 = p.choiceRules = true;
        if (!PassiveStatParser::ParsePoe2Line(line, p))
            SkyrimPoE::Tests::Fail("ParsePoe2Line", __FILE__, __LINE__, std::string(line));
    }

    std::unique_ptr<StatSnapshot> GlorySlots()
    {
        auto stats = std::make_unique<StatSnapshot>();
        stats->passiveAilments.choiceRules = true;
        auto& slots = stats->slotStats;
        slots[0].gemId = kWarBannerGemId;
        slots[0].gemInstanceId = 1;
        slots[0].gloryCost = 20;
        slots[0].auraActive = true;
        slots[1].gemId = "gem.NotABanner";
        slots[1].gemInstanceId = 2;
        slots[1].gloryCost = 20;
        return stats;
    }
}

POE_TEST("1.0 own summons and non-summoned followers have separate additive damage pools")
{
    PassiveStatTotals p;
    POE_CHECK(IsOwnedMinion(true, false, true));
    POE_CHECK(IsOwnedMinion(false, true, true));
    POE_CHECK(!IsOwnedMinion(false, false, true));
    POE_CHECK(!IsOwnedMinion(true, false, false));
    POE_CHECK(!IsOwnedMinion(false, true, false));
    POE_CHECK(!ParseAllyPassive("minions deal 10% increased damage", p, false));
    AddAlly(p, "Minions deal 10% increased Damage");
    AddAlly(p, "Minions deal 16% increased Damage");
    AddAlly(p, "Companions deal 12% increased Damage");
    AddAlly(p, "Minions deal 30% increased Damage if you've Hit Recently");
    AddAlly(p, "Companions deal 60% increased damage against Immobilised enemies");
    AddAlly(p, "5% increased Attack Damage for each Minion in your Presence, up to a maximum of 80%");
    p.allyPresenceDamageIncPct = 7;
    POE_CHECK(AllyDamageIncrease(p, false, false, true, true) == 0);
    POE_CHECK(AllyDamageIncrease(p, true, true, true, true) == 33);
    POE_CHECK(AllyDamageIncrease(p, false, true, true, false) == 19);
    POE_CHECK(AllyDamageIncrease(p, false, true, false, true) == 72);
    AllyObservations now;
    now.hitRecently = true;
    now.nearbyMinions = 17;
    auto active = p;
    ApplyAllyObservations(active, now);
    POE_CHECK(AllyDamageIncrease(active, true, false, false, true) == 56);
    POE_CHECK(AllyDamageIncrease(active, false, true, true, true) == 79);
    POE_CHECK(active.incAttackDamagePct == 80);
    POE_CHECK(!ParseAllyPassive("minions deal 10% increased damage", p, true));
    POE_CHECK(!ParseAllyPassive("minions deal 10% increased damage against bosses", p, false));
    POE_CHECK(!ParseAllyPassive("minions deal nan% increased damage", p, false));
    PassiveStatTotals merged;
    merged.Merge(p);
    POE_CHECK(PassiveStatParser::Describe(merged) == PassiveStatParser::Describe(p));
    merged.Merge(p);
    POE_CHECK(merged.allies.minionDamageIncPct == 52 && merged.allies.companionDamageIncPct == 24);
}

POE_TEST("1.0 banner, mark, offering, temporary summons and stealth keep independent modifiers")
{
    PassiveStatTotals p;
    AddAlly(p, "Banner Skills have 25% increased Duration");
    AddAlly(p, "Banner Skills have 12% increased Area of Effect");
    AddAlly(p, "Banner Skills have 15% increased Aura Magnitudes");
    AddAlly(p, "Banner Buffs linger on you for 2 seconds after you leave the Area");
    AddAlly(p, "Recover 8% of maximum Life when you place a Banner");
    AddAlly(p, "Recover 8% of maximum Mana when you place a Banner");
    AddAlly(p, "Remove all Damaging Ailments on you when you place a Banner");
    AddAlly(p, "Remove Ignite when you Warcry");
    AddAlly(p, "10% increased Effect of your Mark Skills");
    AddAlly(p, "Mark Skills have 25% increased Skill Effect Duration");
    AddAlly(p, "60% increased Mana Cost Efficiency of Marks");
    AddAlly(p, "4% increased Movement Speed if you've used a Mark Recently");
    AddAlly(p, "Offering Skills have 15% increased Buff effect");
    AddAlly(p, "Offering Skills have 30% increased Duration");
    AddAlly(p, "40% increased Mana Regeneration rate while in Stealth");
    AddAlly(p, "3% increased Movement Speed while in Stealth");
    AddAlly(p, "-1 second to Energy Shield Recharge Delay when you enter Stealth");
    AddAlly(p, "Temporary Minion Skills have +2 to Limit of Minions summoned");
    const auto& a = p.allies;
    POE_CHECK(a.UsesStealth() && a.UsesObservations());
    POE_CHECK(a.bannerCleanse && a.warcryCleanse && a.bannerLifePct == 8 && a.bannerManaPct == 8);
    POE_CHECK(a.bannerAreaIncPct == 12 && a.bannerDurationIncPct == 25);
    POE_CHECK_NEAR(BannerEffect(p), 1.15, 1e-8);
    POE_CHECK(a.markDurationIncPct == 25 && p.markEffectIncPct == 10 && a.markManaEfficiencyPct == 60);
    POE_CHECK(a.offeringDurationIncPct == 30 && p.offeringEffectIncPct == 15);
    const double linger = BannerLingerRemaining(0, a.bannerLingerSeconds, true, 0.1);
    POE_CHECK(linger == 2 && BannerLingerRemaining(linger, 2, false, 1.75) == 0.25);
    POE_CHECK(BannerLingerRemaining(linger, 2, false, 2) == 0 && BannerLingerRemaining(linger, 0, false, 0) == 0);
    POE_CHECK(SummonLimitBonus(p.temporaryMinionLimit, true, 0) == 2);
    POE_CHECK(SummonLimitBonus(p.temporaryMinionLimit, false, 0) == 0);
    POE_CHECK(SummonLimitBonus(p.temporaryMinionLimit, false, 1) == 1);
    AllyObservations obs;
    obs.hidden = obs.usedMarkRecently = true;
    ApplyAllyObservations(p, obs);
    POE_CHECK(p.incMovementSpeedPct == 7 && p.incManaRegenPct == 40 && a.stealthRechargeSeconds == 1);
}

POE_TEST("1.0 stealth advances one recharge only; placement and kill Rage bypass the hit cooldown")
{
    EnergyShieldPool es;
    es.Configure();
    es.ResetFull(100.0);
    (void)es.AbsorbDamage(80, 1, false);
    const double delay = es.Snapshot().rechargeDelay;
    POE_CHECK(delay > 1.0);
    es.ReduceRechargeDelay(1);
    POE_CHECK(!es.Tick(delay - 1.0, false));
    POE_CHECK(es.Tick(0.1, false));
    POE_CHECK(!es.Tick(0.1, false));
    (void)es.AbsorbDamage(5, 1, false);
    POE_CHECK(es.Snapshot().timeSinceLastHit == 0);
    es.ReduceRechargeDelay(100.0);
    POE_CHECK(es.Snapshot().timeSinceLastHit == delay);
    POE_CHECK(es.Tick(0.1, false));
    RagePool rage;
    const RageParameters limits{ 30, 2, 10, 0 };
    rage.GainFromHit(2, false, limits);
    rage.GainFromEvent(3, limits);
    rage.GainFromHit(2, false, limits);
    POE_CHECK(rage.Current() == 5);
    rage.GainFromEvent(40, limits);
    POE_CHECK(rage.Current() == 30);
}

POE_TEST("1.0 direct kills keep bleed rewards separate from a single explosion roll per claimed life")
{
    PassiveStatTotals p;
    AddAlly(p, "10% chance for Enemies you Kill to Explode, dealing 100% of their maximum Life as Physical Damage");
    AddAlly(p, "Chance is doubled against Undead and Demons");
    AddAlly(p, "Recover 3% of maximum Life on Killing a Bleeding Enemy");
    AddAlly(p, "Gain 3 Rage when you kill a Bleeding Enemy");
    const auto& g = p.guardNodes;
    POE_CHECK(g.ExplosionChance(false) == 10 && g.ExplosionChance(true) == 20 && g.explosionLifePct == 100);
    POE_CHECK(g.bleedingKillLifePct == 3 && g.bleedingKillRage == 3);
    POE_CHECK(p.lifeRecoveryOnKillPct == 0);

    Config config;
    KillTracker tracker;
    constexpr std::uint32_t id = 0x1011;
    const auto claim = [&] { return tracker.OnDeathConfirm(id, 10, 10, false, false, 10, config, false, 0, 1); };
    tracker.RecordFirstHitHostility(id, true, true);
    const auto firstLife = tracker.GetActorRecordSnapshot(id).lifeGeneration;
    {
        const KillTracker::DirectHitScope hit(&tracker, id);
        tracker.OnDeathStart(id, false, false, false);
        POE_CHECK(claim().awarded);
    }
    POE_CHECK(!claim().awarded);
    const auto confirmed = tracker.GetActorRecordSnapshot(id);
    POE_CHECK(confirmed.rewardClaimed && confirmed.lifeGeneration == firstLife);
    tracker.RecordFirstHitHostility(id, true, true);
    POE_CHECK(tracker.GetActorRecordSnapshot(id).lifeGeneration != firstLife);
    tracker.ConfirmDamageContribution(id, 1);
    POE_CHECK(claim().awarded);
    tracker.ClearOnRevert();
    POE_CHECK(!tracker.GetActorRecordSnapshot(id).found && !claim().awarded);
}

POE_TEST("1.0 Glory generation respects source, distinct clocks, double storage, actual costs and banner-only refund")
{
    auto stats = GlorySlots();
    auto& p = stats->passiveAilments;
    AddAlly(p, "20% increased Glory generation");
    AddAlly(p, "15% increased Glory generation for Banner Skills");
    AddAlly(p, "Skills can store up to double their maximum Glory");
    AddAlly(p, "Banners gain 5 Glory per second");
    AddAlly(p, "Skills gain 1 Glory every 2 seconds for each Rare or Unique monster in your Presence");
    AddAlly(p, "When a Banner expires, recover 15% of the Glory required for that Banner");
    stats->totemBonuses.gloryIncPct = 5;
    p.periodicGlory = 1;
    PeriodicGlory balance, batch;
    balance.Advance(*stats, 1, 3);
    POE_CHECK_NEAR(balance.Current(1), 7, 1e-9);
    POE_CHECK(balance.Current(2) == 0);
    balance.Advance(*stats, 1, 3);
    batch.Advance(*stats, 2, 3);
    POE_CHECK_NEAR(balance.Current(1), 19.6, 1e-9);
    POE_CHECK_NEAR(balance.Current(1), batch.Current(1), 1e-9);
    POE_CHECK(balance.Current(2) == 5 && batch.Current(2) == 5);
    POE_CHECK(balance.Gain(*stats, 0, 4) == 2);
    POE_CHECK_NEAR(balance.Current(1), 25.2, 1e-9);
    POE_CHECK(balance.Current(2) == 10);
    POE_CHECK(balance.Gain(*stats, 1, 50) == 1 && balance.Current(1) == 40);
    POE_CHECK(balance.TrySpend(*stats, 1) && balance.Current(1) == 20);
    POE_CHECK(balance.TrySpend(*stats, 1) && balance.Current(1) == 0);
    balance.RefundBanner(*stats, 1, 20);
    balance.RefundBanner(*stats, 2, 20);
    POE_CHECK(balance.Current(1) == 3 && balance.Current(2) == 10);
    POE_CHECK(balance.Gain(*stats, 1, 50) == 1);
    p.allies.doubleGloryCapacity = 0;
    balance.Advance(*stats, 0);
    POE_CHECK(balance.Current(1) == 20);
}

POE_TEST("1.0 delayed Glory uses launch modifiers with current capacity, inventory and use history")
{
    auto launch = GlorySlots();
    auto current = GlorySlots();
    launch->slotStats[0].gloryCost = current->slotStats[0].gloryCost = 100;
    launch->passiveAilments.allies.gloryIncPct = 20;
    launch->passiveAilments.allies.bannerGloryIncPct = 15;
    launch->totemBonuses.gloryIncPct = 5;
    auto& p = current->passiveAilments;
    p.allies.doubleGloryCapacity = 1;
    p.allies.penetrationPerUsePct = 20;
    p.allies.rageAfterGlory = 15;
    PeriodicGlory balance;
    POE_CHECK(PeriodicGlory::Capacity(*current, 100) == 200);
    POE_CHECK(PeriodicGlory::Capacity(*launch, 100) == 100);
    POE_CHECK(balance.Gain(*current, 1, 150) == 1);
    POE_CHECK(balance.TrySpend(*current, 1) && balance.Current(1) == 50);
    POE_CHECK(balance.Gain(*current, 1, 100) == 1 && balance.Current(1) == 150);
    POE_CHECK(balance.Gain(*current, 1, 10, 42, GlorySource::Skill, launch.get()) == 1);
    POE_CHECK_NEAR(balance.Current(1), 164, 1e-9);
    POE_CHECK(balance.Gain(*current, 1, 10, 42, GlorySource::Skill, launch.get()) == 0);
    POE_CHECK(balance.Gain(*current, 2, 4, 42, GlorySource::Struck, launch.get()) == 1);
    POE_CHECK_NEAR(balance.Current(2), 5, 1e-9);
    AllyObservations obs;
    balance.Observe(obs);
    POE_CHECK(obs.gloryUses == 1 && obs.gloryConsumed == 100 && obs.usedGloryWithin20s);
    current->slotStats[0].gemInstanceId = 3;
    POE_CHECK(balance.Gain(*current, 1, 50, 43, GlorySource::Skill, launch.get()) == 0);
    POE_CHECK(balance.Current(1) == 0 && balance.Current(3) == 0);
    p.allies = {};
    POE_CHECK(balance.Gain(*current, 3, 200, 44, GlorySource::Skill, launch.get()) == 1);
    POE_CHECK(balance.Current(3) == 100);
    balance.Observe(obs);
    POE_CHECK(obs.gloryUses == 0 && !obs.usedGloryWithin20s);
}

POE_TEST("1.0 Glory use and expenditure have distinct six- and twenty-second windows")
{
    auto stats = GlorySlots();
    auto& p = stats->passiveAilments;
    AddAlly(p, "Skills have a 15% chance to not consume Glory");
    AddAlly(p, "+15 maximum Rage if you've used a Skill that Requires Glory in the past 20 seconds");
    AddAlly(p, "Consuming Glory grants you 3% increased Attack damage per Glory consumed for 6 seconds, up to 60%");
    AddAlly(p, "Damage Penetrates 20% Elemental Resistances for each time you've used a Skill that Requires Glory in the past 6 seconds");
    PeriodicGlory balance;
    AllyObservations obs;
    POE_CHECK(!balance.TrySpend(*stats, 1, 0));
    balance.Observe(obs);
    POE_CHECK(!obs.usedGloryWithin20s && obs.gloryUses == 0);
    POE_CHECK(balance.Gain(*stats, 1, 20) == 1 && balance.TrySpend(*stats, 1, 14.9));
    balance.Observe(obs);
    POE_CHECK(obs.gloryUses == 1 && obs.gloryConsumed == 0 && balance.Current(1) == 20);
    balance.Advance(*stats, 1);
    POE_CHECK(balance.TrySpend(*stats, 1, 15.0) && balance.Current(1) == 0);
    balance.Observe(obs);
    POE_CHECK(obs.gloryUses == 2 && obs.gloryConsumed == 20);
    auto active = p;
    ApplyAllyObservations(active, obs);
    POE_CHECK(active.maximumRageBonus == 15 && active.incAttackDamagePct == 60);
    POE_CHECK(active.penetrationPct[static_cast<std::size_t>(DamageType::Lightning)] == 40);
    POE_CHECK(active.penetrationPct[static_cast<std::size_t>(DamageType::Chaos)] == 0);
    balance.Advance(*stats, 5);
    balance.Observe(obs);
    POE_CHECK(obs.gloryUses == 1 && obs.gloryConsumed == 20);
    balance.Advance(*stats, 1);
    balance.Observe(obs);
    POE_CHECK(obs.gloryUses == 0 && obs.gloryConsumed == 0 && obs.usedGloryWithin20s);
    balance.Advance(*stats, 14);
    balance.Observe(obs);
    POE_CHECK(!obs.usedGloryWithin20s);
    p.choiceRules = false;
    POE_CHECK(balance.Gain(*stats, 1, 20) == 0);
}
