#include "test_harness.h"

#include "core/NativeBinding.h"
#include "core/StatEngine.h"

#include <filesystem>
#include <memory>

using namespace SkyrimPoE::Core;

// 결정 411: PoE2 충전. 게임 표 keywordpopups의 Charges와 젬 4종(지속되는 충격 I·II, 전투 격분, 충전 제어).
namespace
{
    constexpr auto kEndurance = Index(ChargeKind::Endurance);
    constexpr auto kFrenzy = Index(ChargeKind::Frenzy);
    constexpr auto kPower = Index(ChargeKind::Power);

    const DataPack& ChargePack()
    {
        static const auto pack = [] {
            DataPack data;
            std::string error;
            if (!data.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json", &error))
                throw std::runtime_error(error);
            return data;
        }();
        return pack;
    }

    struct ChargeEngine
    {
        std::unique_ptr<Layer1Input> input = std::make_unique<Layer1Input>();
        StatEngine engine;
        Config config;

        explicit ChargeEngine(const std::vector<std::string>& lines = {}, std::vector<std::string> buffs = {})
        {
            config.enforceGemRequirements = false;
            input->gemGeneration = 1;
            input->enforceGemReadiness = false;
            input->passives.poe2 = true;
            input->passives.flatSpirit = 200.0;
            input->flatEnergyShield = 100.0;
            input->slots[0] = { .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Spark", .level = 1 } };
            for (std::size_t i = 0; i < buffs.size(); ++i) {
                const auto slot = static_cast<std::uint8_t>(i + 1);
                input->slots[slot] = { .slotIndex = slot, .occupied = true, .gem = { .instanceId = slot + 1u, .gemId = buffs[i], .level = 1 } };
                input->activeAuraMask |= static_cast<std::uint16_t>(1u << slot);
            }
            for (const auto& line : lines)
                if (!PassiveStatParser::ParsePoe2Line(line, input->passives)) SkyrimPoE::Tests::Fail("ParsePoe2Line", __FILE__, __LINE__, line);
            engine.SetLayer1(*input);
        }

        std::shared_ptr<const StatSnapshot> With(PerCharge<std::uint8_t> charges, const PassiveObservations& recent = {})
        {
            engine.UpdateLayer2([&](Layer2Input& layer) { layer.charges = charges; layer.passiveConditions = recent; });
            (void)engine.RebuildIfDirty(ChargePack(), config);
            return engine.GetSnapshot();
        }
    };

    constexpr auto kNever = [] { return 99.9; };
    constexpr auto kAlways = [] { return 0.0; };
}

POE_TEST("Sword chains spend each charge once and gate the converted charge, including Combat Frenzy")
{
    ChargeParameters rules;
    ChargePool pool;
    rules.combatFrenzySeconds = 2;
    POE_CHECK(pool.GainFromCombatFrenzy(rules, kNever, true) == ChargeKind::Count);
    POE_CHECK(pool.GainFromCombatFrenzy(rules, kNever, false) == ChargeKind::Frenzy);
    POE_CHECK(pool.Gain(ChargeKind::Frenzy, 2, rules, kNever) == ChargeKind::Frenzy);
    rules.keepChancePct = 100;
    POE_CHECK(pool.ConsumeAll(ChargeKind::Frenzy, rules, kNever) == 3);
    POE_CHECK(pool.Counts()[kFrenzy] == 3);
    rules.keepChancePct = 0;
    POE_CHECK(pool.ConsumeAll(ChargeKind::Frenzy, rules, kAlways) == 3);
    POE_CHECK(pool.ConsumeAll(ChargeKind::Frenzy, rules, kAlways) == 0);
    rules.gain[kEndurance] = ChargeKind::Frenzy;
    rules.gain[kFrenzy] = ChargeKind::Power;
    POE_CHECK(pool.Gain(ChargeKind::Endurance, 2, rules, kNever, 0, true) == ChargeKind::Count);
    POE_CHECK(pool.Gain(ChargeKind::Frenzy, 1, rules, kNever, 0, true) == ChargeKind::Power);
    (void)pool.Advance(2.0, rules, kNever);
    POE_CHECK(pool.GainFromCombatFrenzy(rules, kNever, true) == ChargeKind::Power);
    POE_CHECK((pool.Counts() == PerCharge<std::uint8_t>{ 0, 0, 2 }));
}

POE_TEST("Charges last fifteen seconds, refresh as a stack and stop at their maximum")
{
    const ChargeParameters rules;
    ChargePool pool;
    POE_CHECK(pool.Gain(ChargeKind::Endurance, 1, rules, kNever) == ChargeKind::Endurance);
    (void)pool.Advance(10.0, rules, kNever);
    (void)pool.Gain(ChargeKind::Endurance, 1, rules, kNever);
    (void)pool.Advance(14.9, rules, kNever);
    POE_CHECK(pool.Counts()[kEndurance] == 2);
    (void)pool.Advance(0.2, rules, kNever);
    POE_CHECK(pool.Counts()[kEndurance] == 0);
    (void)pool.Gain(ChargeKind::Power, 9, rules, kNever);
    POE_CHECK((pool.Counts() == PerCharge<std::uint8_t>{ 0, 0, 3 }));
}

POE_TEST("Charge Regulation ends the same way whether time passes in one update or in many")
{
    ChargeParameters rules;
    rules.regulationSeconds = 10.0;
    for (const double seconds : { 9.9, 10.0, 14.9, 15.0, 16.0, 25.0, 45.0 }) {
        const auto run = [&](int steps) {
            ChargePool pool;
            (void)pool.Gain(ChargeKind::Power, 2, rules, kNever);
            unsigned consumed = 0;
            for (int i = 0; i < steps; ++i) consumed += pool.Advance(seconds / steps, rules, kNever)[kPower];
            return std::pair{ consumed, pool.Counts()[kPower] };
        };
        const auto expected = std::pair{ seconds >= 10.0 ? 1u : 0u, static_cast<std::uint8_t>(seconds >= 15.0 ? 0 : seconds >= 10.0 ? 1 : 2) };
        POE_CHECK(run(1) == expected);
        POE_CHECK(run(4) == expected);
        POE_CHECK(run(64) == expected);
    }
}

POE_TEST("Charge Regulation loses to an expiry at the same moment however the last quarter second is divided")
{
    ChargeParameters rules;
    rules.regulationSeconds = 10.0;
    const auto run = [&](std::initializer_list<double> last) {
        ChargePool pool;
        (void)pool.Gain(ChargeKind::Power, 1, rules, kNever);
        for (int i = 0; i < 20; ++i) (void)pool.Advance(0.25, rules, kNever);
        (void)pool.Gain(ChargeKind::Power, 1, rules, kNever);  // 두 번째 주기와 만료가 모두 20초다
        for (int i = 0; i < 59; ++i) (void)pool.Advance(0.25, rules, kNever);
        POE_CHECK(pool.Counts()[kPower] == 1);
        unsigned consumed = 0;
        for (const double seconds : last) consumed += pool.Advance(seconds, rules, kNever)[kPower];
        POE_CHECK(pool.Counts()[kPower] == 0);
        return consumed;
    };
    POE_CHECK(run({ 0.25 }) == 0);
    POE_CHECK(run({ 0.045, 0.205 }) == 0);
    POE_CHECK(run({ 0.1, 0.1, 0.05 }) == 0);
}

POE_TEST("Charges follow the tree: duration, extra charges, filling, keeping and Resonance")
{
    const auto stats = ChargeEngine({ "20% increased Frenzy Charge Duration", "15% increased Endurance, Frenzy and Power Charge Duration",
        "10% chance when you gain a Frenzy Charge to gain an additional Frenzy Charge",
        "2% chance that if you would gain Power Charges, you instead gain up to your maximum number of Power Charges",
        "+2 to Maximum Frenzy Charges", "Skills have 10% chance to not remove Charges but still count as consuming them" }).With({});
    auto rules = stats->chargeRules;
    POE_CHECK_NEAR(rules.passives[kFrenzy].durationIncPct, 35.0, 1e-9);
    POE_CHECK(rules.maximum[kFrenzy] == 5 && rules.maximum[kPower] == 3);

    ChargePool pool;
    (void)pool.Gain(ChargeKind::Frenzy, 1, rules, [] { return 9.9; });
    (void)pool.Gain(ChargeKind::Power, 1, rules, [] { return 1.9; });
    POE_CHECK((pool.Counts() == PerCharge<std::uint8_t>{ 0, 2, 3 }));
    (void)pool.Advance(20.0, rules, kNever);
    POE_CHECK((pool.Counts() == PerCharge<std::uint8_t>{ 0, 2, 0 }));
    POE_CHECK(pool.Consume(ChargeKind::Frenzy, rules, [] { return 9.9; }) && pool.Counts()[kFrenzy] == 2);
    POE_CHECK(pool.Consume(ChargeKind::Frenzy, rules, [] { return 10.0; }) && pool.Counts()[kFrenzy] == 1);

    rules.gain = { ChargeKind::Frenzy, ChargeKind::Power, ChargeKind::Endurance };
    POE_CHECK(pool.Gain(ChargeKind::Frenzy, 1, rules, kNever) == ChargeKind::Power);
}

POE_TEST("Charges gems read their levels and reserve Spirit")
{
    ChargeEngine on({}, { "gem.CombatFrenzy", "gem.ChargeRegulation" });
    const auto stats = on.With({});
    POE_CHECK(stats->reservedSpirit == 60);
    POE_CHECK_NEAR(stats->chargeRules.combatFrenzySeconds, 8.0, 1e-9);
    POE_CHECK_NEAR(stats->chargeRules.regulationSeconds, 10.0, 1e-9);
    const auto off = ChargeEngine().With({});
    POE_CHECK(off->chargeRules.combatFrenzySeconds == 0.0 && off->chargeRules.regulationSeconds == 0.0);

    ChargePool pool;
    POE_CHECK(pool.GainFromCombatFrenzy(off->chargeRules, kNever) == ChargeKind::Count);
    POE_CHECK(pool.GainFromCombatFrenzy(stats->chargeRules, kNever) == ChargeKind::Frenzy);
    POE_CHECK(pool.GainFromCombatFrenzy(stats->chargeRules, kNever) == ChargeKind::Count);
    (void)pool.Advance(8.0, off->chargeRules, kNever);
    (void)pool.Gain(ChargeKind::Endurance, 1, stats->chargeRules, kNever);
    POE_CHECK(pool.GainFromCombatFrenzy(stats->chargeRules, kNever) == ChargeKind::Frenzy);
    POE_CHECK((pool.Advance(9.9, stats->chargeRules, kNever) == PerCharge<unsigned>{}));
    POE_CHECK((pool.Advance(0.1, stats->chargeRules, kNever) == PerCharge<unsigned>{ 1, 1, 0 }));
    POE_CHECK((pool.Counts() == PerCharge<std::uint8_t>{ 0, 1, 0 }));
}

POE_TEST("Charges are regulated ten seconds after each kind is gained")
{
    ChargeParameters rules;
    rules.regulationSeconds = 10.0;
    ChargePool pool;
    const auto elapse = [&](double seconds) { return pool.Advance(seconds, rules, kNever); };
    (void)elapse(9.5);  // 충전이 없던 시간은 세지 않는다
    (void)pool.Gain(ChargeKind::Frenzy, 1, rules, kNever);
    (void)elapse(6.0);
    (void)pool.Gain(ChargeKind::Endurance, 1, rules, kNever);
    (void)pool.Gain(ChargeKind::Frenzy, 1, rules, kNever);  // 더 얻어도 주기는 이어진다
    POE_CHECK((elapse(4.0) == PerCharge<unsigned>{ 0, 1, 0 }));
    POE_CHECK((elapse(5.75) == PerCharge<unsigned>{}));
    POE_CHECK((elapse(0.25) == PerCharge<unsigned>{ 1, 0, 0 }));
    // 다른 방법으로 다 쓰고 바로 다시 얻으면 처음부터 센다.
    POE_CHECK(pool.Consume(ChargeKind::Frenzy, rules, kNever) && pool.Counts()[kFrenzy] == 0);
    (void)pool.Gain(ChargeKind::Frenzy, 1, rules, kNever);
    POE_CHECK((elapse(9.75) == PerCharge<unsigned>{}));
    POE_CHECK((elapse(0.25) == PerCharge<unsigned>{ 0, 1, 0 }));
}

POE_TEST("Charges give nothing by themselves but Charge Regulation grants its buffs")
{
    const PerCharge<std::uint8_t> full{ 3, 3, 3 };
    ChargeEngine plain;
    const auto none = plain.With({});
    const auto held = plain.With(full);
    const auto& idle = none->slotStats[0];
    POE_CHECK(held->slotStats[0].baseHitDamage.TotalAverage() == idle.baseHitDamage.TotalAverage());
    POE_CHECK(held->slotStats[0].castSpeedMult == idle.castSpeedMult && held->slotStats[0].EffectiveCritChancePct() == idle.EffectiveCritChancePct());
    POE_CHECK(held->physDamageReduction == none->physDamageReduction && held->poeMaxEnergyShield == none->poeMaxEnergyShield);

    ChargeEngine regulated({}, { "gem.ChargeRegulation" });
    POE_CHECK(regulated.With({})->poeMaxEnergyShield == none->poeMaxEnergyShield);
    const auto buffed = regulated.With(full);
    POE_CHECK_NEAR(buffed->slotStats[0].castSpeedMult / idle.castSpeedMult, 1.20, 1e-6);
    POE_CHECK_NEAR(buffed->slotStats[0].EffectiveCritChancePct() / idle.EffectiveCritChancePct(), 1.20, 1e-6);
    POE_CHECK_NEAR(buffed->nativeHits.spellCritChanceMoreMult, 1.20, 1e-9);
    POE_CHECK_NEAR(buffed->NativeAttackFactor(true) / none->NativeAttackFactor(true), 1.20, 1e-6);
    POE_CHECK_NEAR(buffed->poeMaxEnergyShield / none->poeMaxEnergyShield, 1.15, 1e-6);
}

POE_TEST("Charges come from heavy stuns made with Enduring Impact")
{
    const auto support = [](const char* id) {
        return SummarizeGen1SupportEffect(*ChargePack().FindGem(id, 1)->GetLevel(1)).heavyStunCharges;
    };
    POE_CHECK(support("sup.EnduringImpact1").chancePct == 30.0 && support("sup.EnduringImpact1").uniqueCount == 1.0);
    POE_CHECK(support("sup.EnduringImpact2").chancePct == 30.0 && support("sup.EnduringImpact2").uniqueCount == 3.0);

    SkillSlot slot{ .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = "attack:MeleeStrike", .level = 1, .socketCount = 2 } };
    slot.gem.socketedGems = { { .instanceId = 2, .gemId = "sup.EnduringImpact2", .level = 1 } };
    POE_CHECK(ComputeNativeAttackAugment(slot, ChargePack()).heavyStunCharges.uniqueCount == 3.0);
    slot.gem.gemId = "spell:Skyrim.esm|01C789";
    POE_CHECK(ComputeNativeSpellAugment(slot, { .hasDamage = true, .isProjectile = true, .isRepeatable = true }, ChargePack(), nullptr, false, 1)
        .heavyStunCharges.uniqueCount == 3.0);
    POE_CHECK(ChargeEngine({ "Gain an Endurance Charge when you Heavy Stun a Rare or Unique Enemy" }).With({})->passiveAilments.enduranceOnRareHeavyStun == 1);
}

POE_TEST("P3 1.0 charge windows refresh per type and do not multiply or extend Recently")
{
    using PC = PassiveCondition;
    constexpr auto fire = "18% increased Fire Damage if you've consumed an Endurance Charge in the past 8 seconds";
    constexpr auto crit = "20% increased Critical Damage Bonus if you've consumed a Power Charge in the past 8 seconds";
    constexpr auto speed = "5% increased Skill Speed if you've consumed a Frenzy Charge in the past 8 seconds";
    PassiveStatTotals old;
    for (auto line : { fire, crit, speed }) POE_CHECK(!PassiveStatParser::ParsePoe2Line(line, old));
    POE_CHECK(!old.conditional);

    ChargeEngine fixture;
    auto& p = fixture.input->passives;
    p.choiceRules = true;
    fixture.input->armour = 100;
    POE_CHECK(!PassiveStatParser::ParsePoe2Line("10% increased Damage if you've consumed a Power Charge in the past 9 seconds", p));
    for (auto line : { fire, crit, speed,
            "10% increased Armour if you've consumed an Endurance Charge in the past 8 seconds",
            "Gain 15% of Damage as Extra Fire Damage if you've consumed an Endurance Charge in the past 8 seconds",
            "25% increased Damage if you've consumed a Frenzy Charge in the past 8 seconds",
            "20% increased maximum Energy Shield if you've consumed a Power Charge Recently" })
        POE_CHECK(PassiveStatParser::ParsePoe2Line(line, p));
    POE_CHECK(p.conditional && p.conditional->groups.size() == 4);
    fixture.engine.SetLayer1(*fixture.input);
    PassiveEventHistory history;
    const auto sample = [&](double dt) {
        fixture.engine.SetPassiveConditions(history.Advance(dt));
        (void)fixture.engine.RebuildIfDirty(ChargePack(), fixture.config);
        return fixture.engine.GetSnapshot();
    };
    const auto base = sample(0);
    const auto check = [&](double dt, bool endurance, bool frenzy, bool power, bool recent) {
        const auto snap = sample(dt);
        const auto& stats = snap->passiveAilments;
        POE_CHECK(stats.incFireDamagePct == (endurance ? 18 : 0));
        POE_CHECK_NEAR(snap->armour, base->armour * (endurance ? 1.10 : 1.0), 1e-6);
        const auto fireHit = snap->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].max;
        POE_CHECK((fireHit > 0.0) == endurance);
        POE_CHECK(stats.incGlobalDamagePct == (frenzy ? 25 : 0));
        POE_CHECK(stats.incAttackSpeedPct == (frenzy ? 5 : 0));
        POE_CHECK_NEAR(snap->slotStats[0].castSpeedMult, base->slotStats[0].castSpeedMult * (frenzy ? 1.05 : 1.0), 1e-6);
        POE_CHECK(stats.globalCritBonusIncPct == (power ? 20 : 0));
        POE_CHECK_NEAR(snap->poeMaxEnergyShield, base->poeMaxEnergyShield * (recent ? 1.20 : 1.0), 1e-6);
    };
    history.Record(PC::GainedPower);
    check(0, false, false, false, false);
    history.Record(PC::ConsumedPower);
    history.Record(PC::ConsumedFrenzy);
    history.Record(PC::ConsumedEndurance);
    history.Record(PC::ConsumedEndurance);
    check(3.875, true, true, true, true);
    check(0.125, true, true, true, false);
    history.Record(PC::ConsumedEndurance);
    check(0.125, true, true, true, false);
    check(3.75, true, true, true, false);
    check(0.125, true, false, false, false);
    check(0.125, true, false, false, false);
    check(3.875, false, false, false, false);
    history.Record(PC::ConsumedFrenzy);
    check(0, false, true, false, false);
    history = {};  // same transient state reset as PassiveRuntime::Reset on load
    check(0, false, false, false, false);
}

POE_TEST("Charges consumed recently switch their passives on for four seconds")
{
    ChargeEngine engine({ "20% increased maximum Energy Shield if you've consumed a Power Charge Recently",
        "3% increased Fire Damage per Endurance Charge consumed Recently", "Gain 2% of Damage as Extra Fire Damage per Endurance Charge consumed Recently" });
    PassiveEventHistory history;
    const auto before = engine.With({}, history.Advance(0.0));
    history.Record(PassiveCondition::ConsumedPower);
    history.Record(PassiveCondition::ConsumedEndurance);
    history.Record(PassiveCondition::ConsumedEndurance);
    const auto active = engine.With({}, history.Advance(3.9));
    POE_CHECK_NEAR(active->poeMaxEnergyShield / before->poeMaxEnergyShield, 1.20, 1e-6);
    POE_CHECK_NEAR(active->passiveAilments.incFireDamagePct - before->passiveAilments.incFireDamagePct, 6.0, 1e-9);
    POE_CHECK(active->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Fire)].max > 0.0);
    const auto after = engine.With({}, history.Advance(0.2));
    POE_CHECK_NEAR(after->poeMaxEnergyShield, before->poeMaxEnergyShield, 1e-9);
    POE_CHECK_NEAR(after->passiveAilments.incFireDamagePct, before->passiveAilments.incFireDamagePct, 1e-9);
}

POE_TEST("Regulation starts the four and eight second windows on the consumption tick")
{
    using enum PassiveCondition;
    ChargePool pool;
    ChargeParameters rules;
    rules.regulationSeconds = 10;
    PassiveEventHistory history;
    for (auto kind : {ChargeKind::Endurance, ChargeKind::Frenzy, ChargeKind::Power})
        (void)pool.Gain(kind, 1, rules, kNever);

    constexpr double dt = 0.0625;
    for (int tick = 1; tick <= 288; ++tick) {
        const auto consumed = pool.Advance(dt, rules, kNever);
        const auto obs = history.Advance(dt, 0, true, consumed);
        if (tick < 160) {
            POE_CHECK(!obs.Matches({ConsumedPower, 8}) && obs.recentEnduranceConsumed == 0);
            continue;
        }
        POE_CHECK(pool.Counts()[kEndurance] == 0);
        for (auto event : {ConsumedEndurance, ConsumedFrenzy, ConsumedPower}) {
            POE_CHECK_NEAR(obs.ages[static_cast<std::size_t>(event)], (tick - 160) * dt, 0);
            POE_CHECK(obs.Matches({event, 8}) == (tick < 288));
        }
        POE_CHECK(obs.recentEnduranceConsumed == (tick < 224 ? 1u : 0u));
    }
}

POE_TEST("Proxy power consumption starts on the same tick as regulation without delaying native casts")
{
    using enum PassiveCondition;
    PassiveEventHistory proxy, regulation, native;
    constexpr double dt = 0.0625;
    native.Record(ConsumedPower);
    proxy.RecordProxyPowerConsumption();
    for (int tick = 0; tick <= 128; ++tick) {
        const auto a = proxy.Advance(dt);
        const auto b = regulation.Advance(dt, 0, true, {0, 0, tick == 0 ? 1u : 0u});
        const auto c = native.Advance(dt);
        for (int limit : {4, 8}) {
            const PassivePredicate window{ConsumedPower, static_cast<double>(limit)};
            POE_CHECK(a.Matches(window) == (tick * dt < limit));
            POE_CHECK(a.Matches(window) == b.Matches(window));
            POE_CHECK(c.Matches(window) == ((tick + 1) * dt < limit));
        }
    }
    proxy.RecordProxyPowerConsumption();
    proxy = {};
    POE_CHECK(!proxy.Advance(dt).Matches({ConsumedPower, 8}));
}

POE_TEST("Combat Frenzy may grant one more charge without changing other gains")
{
    ChargeParameters rules;
    rules.combatFrenzySeconds = 8.0;
    rules.combatFrenzyExtraChancePct = 10.0;
    ChargePool lucky, unlucky, other;
    (void)lucky.GainFromCombatFrenzy(rules, [] { return 9.9; });
    (void)unlucky.GainFromCombatFrenzy(rules, [] { return 10.0; });
    (void)other.Gain(ChargeKind::Frenzy, 1, rules, [] { return 0.0; });
    POE_CHECK(lucky.Counts()[kFrenzy] == 2 && unlucky.Counts()[kFrenzy] == 1 && other.Counts()[kFrenzy] == 1);
}
