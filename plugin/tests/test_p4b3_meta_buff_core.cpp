#include "test_harness.h"

#include "core/DataPack.h"
#include "core/MetaBuffCore.h"
#include "core/Types.h"
#include "core/UserSettings.h"

#include <nlohmann/json.hpp>

#include <array>
#include <filesystem>
#include <fstream>
#include <limits>

using namespace SkyrimPoE::Core;

namespace
{
    constexpr auto kNaN = std::numeric_limits<double>::quiet_NaN();
    constexpr ArcticArmourHit kMeleeHit{ .isMelee = true };

    DataPack LoadGen1Pack()
    {
        const auto path = std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json";
        DataPack pack;
        std::string error;
        if (!pack.LoadFromFile(path, &error)) {
            throw std::runtime_error(error);
        }
        return pack;
    }

    nlohmann::json LoadAnswers()
    {
        const auto path = std::filesystem::path(POE_TEST_DATA_DIR) / "poe2/answers/p4b.json";
        std::ifstream input(path, std::ios::binary);
        POE_CHECK(input.is_open());
        return nlohmann::json::parse(input);
    }

    void CheckAnswer(const nlohmann::json& entry, const char* key, double actual)
    {
        const double expected = entry.at("expected").at(key).get<double>();
        const double tolerance = entry.at("tolerance").get<double>();
        if (!std::isfinite(actual) || std::abs(actual - expected) > tolerance) {
            std::ostringstream detail;
            detail << entry.at("id").get<std::string>() << ' ' << key
                << " actual=" << actual << ", expected=" << expected << ", tolerance=" << tolerance;
            SkyrimPoE::Tests::Fail("CheckAnswer", __FILE__, __LINE__, detail.str());
        }
    }
}

POE_TEST("P4b-3 meta energy matches the independent ratio and native maximum answers")
{
    const auto pack = LoadGen1Pack();
    const auto answers = LoadAnswers();
    const auto coc = ReadMetaGemValues(pack, "gem.CastOnCriticalStrike", 1).value();
    const auto coea = ReadMetaGemValues(pack, "gem.CastOnElementalAilment", 1).value();
    std::size_t nativeCases = 0;
    std::size_t ratioCases = 0;
    for (const auto& entry : answers.at("metaEnergy")) {
        const auto& input = entry.at("input");
        if (input.contains("chargeTimesSeconds")) {
            const auto times = input.at("chargeTimesSeconds").get<std::vector<double>>();
            CheckAnswer(entry, "maxEnergy", ComputeNativeMetaMaxEnergy(coc, times));
            CheckAnswer(entry, "maxEnergy", ComputeNativeMetaMaxEnergy(coea, times));
            ++nativeCases;
        } else if (input.contains("metaGemId")) {
            const auto values = ReadMetaGemValues(pack, input.at("metaGemId").get<std::string>(),
                input.value("level", std::uint8_t{1})).value();
            if (input.contains("hiddenSupportEffectId")) {
                CheckAnswer(entry, "damageMorePercent", values.triggeredDamageMorePercent);
                continue;
            }
            CheckAnswer(entry, "energyGeneratedIncreasedPercent", values.energyGeneratedIncreasedPercent);
            if (!input.contains("trigger")) {
                continue;
            }

            const auto name = input.at("trigger").get<std::string>();
            MetaEnergyTrigger trigger;
            double centienergy;
            if (name == "crit") {
                trigger = MetaEnergyTrigger::CriticalHit;
                centienergy = values.criticalHitCentienergyPerPower;
            } else if (name == "ignite") {
                trigger = MetaEnergyTrigger::Ignite;
                centienergy = values.igniteCentienergyPerPower;
            } else if (name == "shock") {
                trigger = MetaEnergyTrigger::Shock;
                centienergy = values.shockCentienergyPerPower;
            } else {
                POE_CHECK(name == "freeze");
                trigger = MetaEnergyTrigger::Freeze;
                centienergy = values.freezeCentienergyPerPower;
            }
            const auto power = input.at("monsterPower").get<unsigned>();
            const bool isBossOrDragon = power == 20;
            POE_CHECK(MetaMonsterPower(isBossOrDragon) == power);
            CheckAnswer(entry, "baseCentienergyPerPower", centienergy);
            CheckAnswer(entry, "baseEnergyPerPower", centienergy / 100.0);
            CheckAnswer(entry, "energyGained", ComputeMetaEnergyGain(values, trigger, isBossOrDragon,
                input.value("damagePoe", 1.0), input.value("ailmentThresholdPoe", 1.0), 1.0));
            ratioCases += input.contains("ailmentThresholdPoe");
        } else {
            CheckAnswer(entry, "msPerEnergy", coc.millisecondsPerEnergy);
            CheckAnswer(entry, "msPerEnergy", coea.millisecondsPerEnergy);
        }
    }
    POE_CHECK(nativeCases == 6);
    POE_CHECK(ratioCases == 8);
}

POE_TEST("P4b-3 buff pack values and damage match the independent PoB answers")
{
    const auto pack = LoadGen1Pack();
    const auto answers = LoadAnswers();
    std::size_t seen = 0;
    for (const auto& entry : answers.at("buffs")) {
        const auto& input = entry.at("input");
        const auto gemId = input.at("gemId").get<std::string>();
        const auto level = input.at("level").get<std::uint8_t>();
        if (gemId == "gem.IronWard") {
            const auto values = ReadIronWardValues(pack, level).value();
            if (input.contains("mitigatedPhysicalDamagePoe")) {
                IronWardState ward;
                ward.Store(values, input.at("mitigatedPhysicalDamagePoe").get<double>());
                const auto nova = ward.Release(values).value();
                CheckAnswer(entry, "damagePoe", nova.damagePoe);
                CheckAnswer(entry, "chargePercent", nova.chargePercent);
                CheckAnswer(entry, "areaMultiplier", nova.areaMultiplier);
                POE_CHECK(!ward.Release(values));
            } else {
                CheckAnswer(entry, "maxStoredDamagePoe", values.maxStoredDamagePoe);
                CheckAnswer(entry, "gainsPercent", values.gainsPercent);
                CheckAnswer(entry, "areaMorePercentPerChargePercent", values.areaMorePercentPerChargePercent);
            }
        } else if (gemId == "gem.ArcticArmour") {
            const auto values = ReadArcticArmourValues(pack, level).value();
            if (input.contains("stages")) {
                const auto stages = input.at("stages").get<std::uint32_t>();
                ArcticArmourState armour;
                armour.Advance(values, values.stageIntervalMs / 1000.0 * stages);
                POE_CHECK(armour.Stages() == stages);
                const auto burst = armour.OnHit(values, kMeleeHit).value();
                CheckAnswer(entry, "minColdDamagePoe", burst.minColdDamagePoe);
                CheckAnswer(entry, "maxColdDamagePoe", burst.maxColdDamagePoe);
                POE_CHECK(armour.Stages() == stages - 1);
            } else {
                CheckAnswer(entry, "stageIntervalMs", values.stageIntervalMs);
                CheckAnswer(entry, "maxStages", values.maxStages);
                CheckAnswer(entry, "minColdPerStagePoe", values.minColdPerStagePoe);
                CheckAnswer(entry, "maxColdPerStagePoe", values.maxColdPerStagePoe);
                CheckAnswer(entry, "cooldownSeconds", values.cooldownSeconds);
                CheckAnswer(entry, "critChancePercent", values.critChancePercent);
                CheckAnswer(entry, "chillMorePercent", values.chillMorePercent);
                CheckAnswer(entry, "freezeBuildupMorePercent", values.freezeBuildupMorePercent);
            }
        } else {
            POE_CHECK(gemId == "gem.TimeOfNeed");
            const auto values = ReadTimeOfNeedValues(pack, level).value();
            TimeOfNeedState blessing;
            const double interval = ComputeTimeOfNeedIntervalSeconds(values, 0.0);
            const auto pulse = blessing.Advance(values, 0.0, interval);
            POE_CHECK(pulse.activations == 1);
            CheckAnswer(entry, "intervalMs", values.intervalMs);
            CheckAnswer(entry, "lifePerActivationPoe", pulse.lifePerActivationPoe);
        }
        ++seen;
    }
    POE_CHECK(seen == 64);
}

POE_TEST("P4b-3 level readers reject missing gems and out-of-range levels")
{
    const auto pack = LoadGen1Pack();
    const DataPack emptyPack;
    POE_CHECK(!ReadMetaGemValues(emptyPack, "gem.CastOnCriticalStrike", 1));
    POE_CHECK(!ReadIronWardValues(emptyPack, 1));
    POE_CHECK(!ReadArcticArmourValues(emptyPack, 1));
    POE_CHECK(!ReadTimeOfNeedValues(emptyPack, 1));
    POE_CHECK(!ReadMetaGemValues(pack, "gem.Spark", 1));
    for (const std::uint8_t level : {std::uint8_t{0}, std::uint8_t{21}}) {
        POE_CHECK(!ReadMetaGemValues(pack, "gem.CastOnCriticalStrike", level));
        POE_CHECK(!ReadMetaGemValues(pack, "gem.CastOnElementalAilment", level));
        POE_CHECK(!ReadIronWardValues(pack, level));
        POE_CHECK(!ReadArcticArmourValues(pack, level));
        POE_CHECK(!ReadTimeOfNeedValues(pack, level));
    }
}

POE_TEST("Only Cast on Critical against normal enemies takes the energy multiplier")
{
    const auto pack = LoadGen1Pack();
    const auto coc = ReadMetaGemValues(pack, "gem.CastOnCriticalStrike", 1).value();
    const auto coea = ReadMetaGemValues(pack, "gem.CastOnElementalAilment", 1).value();
    using enum MetaEnergyTrigger;
    // 임계값의 절반을 주는 치명타: 일반 적 0.5, 보스 10
    POE_CHECK(ComputeMetaEnergyGain(coc, CriticalHit, false, 50.0, 100.0, 1.0) == 0.5);
    POE_CHECK(ComputeMetaEnergyGain(coc, CriticalHit, false, 50.0, 100.0, 10.0) == 5.0);
    for (const double mult : { 1.0, 10.0, 20.0 }) {
        POE_CHECK(ComputeMetaEnergyGain(coc, CriticalHit, true, 50.0, 100.0, mult) == 10.0);
        POE_CHECK(ComputeMetaEnergyGain(coea, Ignite, false, 50.0, 100.0, mult) == 0.5);
        POE_CHECK(ComputeMetaEnergyGain(coea, Shock, false, 0.0, 0.0, mult) == 1.0);
        POE_CHECK(ComputeMetaEnergyGain(coea, Freeze, false, 0.0, 0.0, mult) == 10.0);
    }
    // 가장 크게 올려도 일반 적이 보스보다 많이 주지 않는다
    POE_CHECK(ComputeMetaEnergyGain(coc, CriticalHit, false, 50.0, 100.0, kMaxCritEnergyMult) ==
        ComputeMetaEnergyGain(coc, CriticalHit, true, 50.0, 100.0, kMaxCritEnergyMult));
}

POE_TEST("P4b-3 meta energy handles invalid hits, unrounded accumulation, trigger and reset")
{
    const auto pack = LoadGen1Pack();
    const auto coc = ReadMetaGemValues(pack, "gem.CastOnCriticalStrike", 1).value();
    const auto coea = ReadMetaGemValues(pack, "gem.CastOnElementalAilment", 1).value();
    for (const double invalid : {0.0, -1.0, kNaN}) {
        POE_CHECK(ComputeMetaEnergyGain(coc, MetaEnergyTrigger::CriticalHit, false, invalid, 100.0, 1.0) == 0.0);
        POE_CHECK(ComputeMetaEnergyGain(coea, MetaEnergyTrigger::Ignite, false, 100.0, invalid, 1.0) == 0.0);
    }
    POE_CHECK(ComputeMetaEnergyGain(coea, MetaEnergyTrigger::Shock, false, kNaN, 0.0, 1.0) == 1.0);
    POE_CHECK(ComputeMetaEnergyGain(coea, MetaEnergyTrigger::Freeze, true, kNaN, -1.0, 1.0) == 200.0);
    POE_CHECK(ComputeNativeMetaMaxEnergy(coc, {}) == 0.0);
    POE_CHECK(ComputeNativeMetaMaxEnergy(coc, std::array{kNaN, -0.5}) == 65.0);
    POE_CHECK(ComputeNativeMetaMaxEnergy({}, std::array{1.0}) == 0.0);

    MetaEnergyState energy;
    POE_CHECK(!energy.AddEnergy(5.0, 0.0));
    POE_CHECK(!energy.AddEnergy(0.009, 1.0));
    POE_CHECK(energy.DisplayEnergy() == 0.0);
    POE_CHECK(energy.Energy() == 0.009);
    POE_CHECK(!energy.AddEnergy(0.007, 1.0));
    POE_CHECK(energy.DisplayEnergy() == 0.01);
    for (const double invalid : {0.0, -1.0, kNaN}) {
        POE_CHECK(!energy.AddEnergy(invalid, 1.0));
    }
    POE_CHECK_NEAR(energy.Energy(), 0.016, 1e-12);
    POE_CHECK(energy.AddEnergy(5.0, 1.0));
    POE_CHECK(energy.Energy() == 0.0);
    POE_CHECK(!energy.AddEnergy(0.29, 1.0));
    POE_CHECK(energy.DisplayEnergy() == 0.29);
    energy.Reset();
    POE_CHECK(energy.Energy() == 0.0);
    POE_CHECK(!energy.AddEnergy(std::nextafter(0.07, 0.0), 1.0));
    POE_CHECK(energy.DisplayEnergy() == 0.06);
    energy.Reset();
    POE_CHECK(!energy.AddEnergy(0.25, 1.0));
    POE_CHECK(energy.AddEnergy(0.75, 1.0));
    POE_CHECK(!energy.AddEnergy(0.4, 1.0));
    POE_CHECK(!energy.AddEnergy(0.4, kNaN));
    POE_CHECK(energy.Energy() == 0.0);
}

POE_TEST("P4b-3 meta energy signature tracks socket configuration and level")
{
    GemInstance meta;
    meta.gemId = "gem.CastOnCriticalStrike";
    meta.socketedGems.resize(2);
    meta.socketedGems[0].gemId = "spell:Skyrim.esm|012FCC";
    meta.socketedGems[0].socketCount = 0;
    meta.socketedGems[1].gemId = "sup.RapidCasting1";
    const auto original = MakeMetaEnergySignature(meta);
    auto copy = meta;
    ++copy.xp;
    POE_CHECK(MakeMetaEnergySignature(copy) == original);
    ++copy.level;
    POE_CHECK(MakeMetaEnergySignature(copy) != original);
    copy = meta;
    copy.socketedGems[0].gemId = "spell:Skyrim.esm|01C789";
    POE_CHECK(MakeMetaEnergySignature(copy) != original);
    copy = meta;
    ++copy.socketedGems[1].level;
    POE_CHECK(MakeMetaEnergySignature(copy) != original);
    copy = meta;
    ++copy.socketedGems[1].socketCount;
    POE_CHECK(MakeMetaEnergySignature(copy) != original);
    copy = meta;
    std::swap(copy.socketedGems[0], copy.socketedGems[1]);
    POE_CHECK(MakeMetaEnergySignature(copy) != original);
    copy = meta;
    copy.socketedGems.pop_back();
    POE_CHECK(MakeMetaEnergySignature(copy) != original);
}

POE_TEST("P4b-3 magicka is spent in socket order and unaffordable spells are skipped")
{
    const std::array costs{35.0, 70.0, 25.0, 40.0, 0.0, -1.0, kNaN, 1.0};
    const auto result = ResolveMetaMagickaCosts(100.0, costs);
    const std::vector<bool> expected{true, false, true, true, true, false, false, false};
    POE_CHECK(result.castBySocket == expected);
    POE_CHECK(result.remainingMagicka == 0.0);
    POE_CHECK(ResolveMetaMagickaCosts(10.0, {}).remainingMagicka == 10.0);
    for (const double invalid : {-1.0, kNaN}) {
        const auto unavailable = ResolveMetaMagickaCosts(invalid, std::array{1.0, 0.0});
        POE_CHECK(!unavailable.castBySocket.at(0));
        POE_CHECK(unavailable.castBySocket.at(1));
        POE_CHECK(unavailable.remainingMagicka == 0.0);
    }
}

POE_TEST("P4b-3 Iron Ward ignores invalid mitigation and releases its capped storage once")
{
    const auto pack = LoadGen1Pack();
    const auto values = ReadIronWardValues(pack, 1).value();
    IronWardState ward;
    POE_CHECK(!ward.Release(values));
    POE_CHECK(!ward.Release({}));
    ward.Store({}, 500.0);
    for (const double invalid : {0.0, -1.0, kNaN}) {
        ward.Store(values, invalid);
    }
    POE_CHECK(ward.StoredDamagePoe() == 0.0);
    ward.Store(values, 30.0);
    ward.Store(values, 15.0);
    POE_CHECK(ward.StoredDamagePoe() == 45.0);
    ward.Store(values, 100.0);
    POE_CHECK(ward.StoredDamagePoe() == values.maxStoredDamagePoe);
    POE_CHECK(ward.Release(values).value().damagePoe == values.maxStoredDamagePoe);
    POE_CHECK(ward.StoredDamagePoe() == 0.0);
    POE_CHECK(!ward.Release(values));
}

POE_TEST("P4b-3 Arctic Armour carries time below its stage cap and filters hits during cooldown")
{
    const auto pack = LoadGen1Pack();
    const auto values = ReadArcticArmourValues(pack, 1).value();
    ArcticArmourState armour;
    POE_CHECK(!armour.OnHit(values, kMeleeHit));
    armour.Advance({}, 100.0);
    for (const double invalid : {0.0, -1.0, kNaN}) {
        armour.Advance(values, invalid);
    }
    POE_CHECK(armour.Stages() == 0);
    armour.Advance(values, 1.5);
    POE_CHECK(armour.Stages() == 1);
    armour.Advance(values, 1.0);
    POE_CHECK(armour.Stages() == values.maxStages);
    armour.Advance(values, 12.0);
    POE_CHECK(armour.Stages() == values.maxStages);
    POE_CHECK(!armour.OnHit(values, {}));
    POE_CHECK(!armour.OnHit(values, {.isMelee = true, .isBowOrCrossbow = true}));
    POE_CHECK(!armour.OnHit(values, {.isMelee = true, .blocked = true}));
    POE_CHECK(!armour.OnHit(values, {.isMelee = true, .evaded = true}));
    POE_CHECK(armour.Stages() == values.maxStages);
    const auto burst = armour.OnHit(values, kMeleeHit).value();
    POE_CHECK(burst.critChancePercent == values.critChancePercent);
    POE_CHECK(burst.chillMorePercent == values.chillMorePercent);
    POE_CHECK(burst.freezeBuildupMorePercent == values.freezeBuildupMorePercent);
    POE_CHECK(burst.stages == values.maxStages);
    POE_CHECK(burst.minColdDamagePoe == burst.stages * values.minColdPerStagePoe);
    POE_CHECK(!armour.OnHit(values, kMeleeHit));
    armour.Advance(values, 0.125);
    POE_CHECK(!armour.OnHit(values, kMeleeHit));
    armour.Advance(values, 0.125);
    POE_CHECK(armour.Stages() == 1);
    POE_CHECK(armour.OnHit(values, kMeleeHit).has_value());
    armour.Advance(values, 9.0);
    POE_CHECK(armour.Stages() == values.maxStages);
    POE_CHECK(armour.OnHit(values, kMeleeHit).has_value());
    for (int frame = 0; frame < 5; ++frame) {
        armour.Advance(values, 0.05);
    }
    POE_CHECK(armour.OnHit(values, kMeleeHit).has_value());
}

POE_TEST("P4b-3 Time of Need honours cooldown recovery and returns every elapsed pulse")
{
    const auto pack = LoadGen1Pack();
    const auto values = ReadTimeOfNeedValues(pack, 1).value();
    TimeOfNeedState blessing;
    POE_CHECK(ComputeTimeOfNeedIntervalSeconds(values, 100.0) == 5.0);
    POE_CHECK(ComputeTimeOfNeedIntervalSeconds(values, -50.0) == 20.0);
    POE_CHECK(ComputeTimeOfNeedIntervalSeconds({}, 0.0) == 0.0);
    for (const double invalidDt : {0.0, -1.0, kNaN}) {
        POE_CHECK(blessing.Advance(values, 100.0, invalidDt).activations == 0);
    }
    POE_CHECK(blessing.Advance(values, -100.0, 10.0).activations == 0);
    POE_CHECK(blessing.Advance(values, kNaN, 10.0).activations == 0);
    POE_CHECK(blessing.Advance(values, 100.0, 4.0).activations == 0);
    const auto pulses = blessing.Advance(values, 100.0, 13.0);
    POE_CHECK(pulses.activations == 3);
    POE_CHECK(pulses.lifePerActivationPoe == 17.0);
    POE_CHECK(blessing.Advance(values, 100.0, 3.0).activations == 1);

    TimeOfNeedState decimalBoundary;
    const TimeOfNeedValues fast{.intervalMs = 100.0, .lifePerActivationPoe = 1.0};
    POE_CHECK(decimalBoundary.Advance(fast, 0.0, 0.3).activations == 3);
    POE_CHECK(decimalBoundary.Advance(fast, 0.0, 0.001).activations == 0);
}

POE_TEST("P3b4 a half-energy refund lets the next meta trigger start halfway filled")
{
    MetaEnergyState energy;
    POE_CHECK(!energy.AddEnergy(9.0, 10.0));
    POE_CHECK(energy.AddEnergy(4.0, 10.0));
    energy.RefundHalfSpent(10.0);
    POE_CHECK_NEAR(energy.Energy(), 5.0, 1e-9);
    POE_CHECK(!energy.AddEnergy(4.0, 10.0));
    POE_CHECK(energy.AddEnergy(1.0, 10.0));
    POE_CHECK_NEAR(energy.Energy(), 0.0, 1e-9);
}
