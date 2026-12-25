// P4b-3 P3-1·P3-3: 메타 젬 2종과 버프 3종을 ready로 켜면서 미준비 사유였던 효과 키가 코드에서 실제로 읽히는지,
// 그리고 준비 상태 관문을 켠 채(enforceGemReadiness=true) Spirit 예약 규칙이 맞는지 확인한다.
#include "test_harness.h"

#include "core/DataPack.h"
#include "core/GemForms.h"
#include "core/MetaBuffCore.h"
#include "core/StatEngine.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace SkyrimPoE::Core;

namespace
{
    constexpr std::string_view kCoC = "gem.CastOnCriticalStrike";
    constexpr std::string_view kCoEA = "gem.CastOnElementalAilment";

    nlohmann::json LoadGen1CoreJson()
    {
        const auto path = std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json";
        std::ifstream input(path, std::ios::binary);
        if (!input.is_open()) {
            throw std::runtime_error("cannot open " + path.string());
        }
        return nlohmann::json::parse(input);
    }

    DataPack LoadPack(const nlohmann::json& core)
    {
        DataPack pack;
        std::string error;
        if (!pack.LoadFromJsonString(core.dump(), &error)) {
            throw std::runtime_error(error);
        }
        return pack;
    }

    nlohmann::json& FirstStatSet(nlohmann::json& core, std::string_view gemId, std::string_view grantedEffectId)
    {
        for (auto& effect : core.at("gems").at(std::string(gemId)).at("effects")) {
            if (effect.at("grantedEffectId").get<std::string>() == grantedEffectId) {
                return effect.at("statSets").at(0);
            }
        }
        throw std::runtime_error("no effect " + std::string(grantedEffectId));
    }

    // 값 없는 플래그 스탯만 지운다(값이 있는 스탯을 지우면 뒤 스탯의 값 위치가 밀린다).
    void RemoveFlagStat(nlohmann::json& statSet, std::string_view key)
    {
        auto& names = statSet.at("stats");
        const auto it = std::find_if(names.begin(), names.end(), [&](const nlohmann::json& name) {
            return name.is_string() && name.get<std::string>() == key;
        });
        if (it == names.end()) {
            throw std::runtime_error("no stat " + std::string(key));
        }
        const auto index = static_cast<std::size_t>(std::distance(names.begin(), it));
        for (const auto& [_, row] : statSet.at("levels").items()) {
            if (index < row.at("values").size()) {
                throw std::runtime_error("stat has a level value: " + std::string(key));
            }
        }
        names.erase(it);
    }

    void RemoveBaseFlag(nlohmann::json& statSet, std::string_view flag)
    {
        auto& flags = statSet.at("baseFlags");
        if (!flags.is_object() || flags.erase(std::string(flag)) != 1) {
            throw std::runtime_error("no base flag " + std::string(flag));
        }
    }

    std::shared_ptr<const StatSnapshot> Compute(const DataPack& pack, const Layer1Input& input)
    {
        Config config;
        config.enforceGemRequirements = false;
        config.spiritBase = 100;
        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        return engine.GetSnapshot();
    }

    Layer1Input SingleGem(std::string_view gemId, std::uint8_t level)
    {
        Layer1Input input;
        input.gemGeneration = 1;
        input.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = std::string(gemId), .level = level, .socketCount = 2 } };
        return input;
    }

    void Place(Layer1Input& input, std::size_t slot, std::string_view gemId, std::uint64_t instanceId)
    {
        input.slots[slot] = { .slotIndex = static_cast<std::uint8_t>(slot), .occupied = true,
            .gem = { .instanceId = instanceId, .gemId = std::string(gemId), .level = 1, .socketCount = 2 } };
    }

    constexpr std::uint16_t Bit(std::size_t slot) noexcept
    {
        return static_cast<std::uint16_t>(1u << slot);
    }
}

POE_TEST("P4b-3 ready: the five meta and buff gems are ready and runtime-executable in generation one")
{
    for (const std::string_view id : { kCoC, kCoEA, std::string_view{ "gem.IronWard" },
             std::string_view{ "gem.ArcticArmour" }, std::string_view{ "gem.TimeOfNeed" } }) {
        const auto* key = GemForms::FindContent(id);
        POE_CHECK(key != nullptr && key->ready);
        POE_CHECK(GemForms::AllowsExecution(1, id));
    }
}

POE_TEST("P4b-3 ready: meta readers require the trigger model flags of both meta gems")
{
    const auto core = LoadGen1CoreJson();
    const auto pack = LoadPack(core);
    for (const auto id : { kCoC, kCoEA }) {
        POE_CHECK(ReadMetaGemValues(pack, std::string(id), 1).has_value());
        POE_CHECK(ReadMetaGemValues(pack, std::string(id), 20).has_value());
    }

    struct FlagCase
    {
        std::string_view gemId;
        std::string_view effectId;
        std::string_view key;
    };
    constexpr std::array cases{
        FlagCase{ kCoC, "MetaCastOnCritPlayer", "base_deal_no_damage" },
        FlagCase{ kCoEA, "MetaCastOnElementalAilmentPlayer", "base_deal_no_damage" },
        FlagCase{ kCoC, "MetaCastOnCritPlayer", "generic_ongoing_trigger_triggers_at_maximum_energy" },
        FlagCase{ kCoC, "MetaCastOnCritPlayer", "generic_ongoing_trigger_maximum_energy_is_total_of_socketed_skills" },
        FlagCase{ kCoC, "SupportMetaCastOnCritPlayer", "triggered_by_generic_ongoing_trigger" },
        FlagCase{ kCoC, "SupportMetaCastOnCritPlayer", "generic_ongoing_trigger_triggers_at_maximum_energy" },
        FlagCase{ kCoEA, "MetaCastOnElementalAilmentPlayer", "generic_ongoing_trigger_triggers_at_maximum_energy" },
        FlagCase{ kCoEA, "MetaCastOnElementalAilmentPlayer",
            "generic_ongoing_trigger_maximum_energy_is_total_of_socketed_skills" },
        FlagCase{ kCoEA, "SupportMetaCastOnElementalAilmentPlayer", "triggered_by_generic_ongoing_trigger" },
        FlagCase{ kCoEA, "SupportMetaCastOnElementalAilmentPlayer", "generic_ongoing_trigger_triggers_at_maximum_energy" },
    };
    for (const auto& c : cases) {
        auto mutated = core;
        RemoveFlagStat(FirstStatSet(mutated, c.gemId, c.effectId), c.key);
        const auto mutatedPack = LoadPack(mutated);
        // 그 젬만 읽지 않고, 다른 메타 젬은 그대로 읽는다.
        POE_CHECK(!ReadMetaGemValues(mutatedPack, std::string(c.gemId), 1).has_value());
        const auto other = c.gemId == kCoC ? kCoEA : kCoC;
        POE_CHECK(ReadMetaGemValues(mutatedPack, std::string(other), 1).has_value());
    }
}

POE_TEST("P4b-3 ready: meta gems, Iron Ward and Time of Need deal no damage of their own")
{
    const auto pack = LoadPack(LoadGen1CoreJson());
    for (const std::uint8_t level : { std::uint8_t{ 1 }, std::uint8_t{ 20 } }) {
        // 버프 칸은 스탯 엔진의 스킬 계산을 거치며, base_deal_no_damage가 타격 피해를 0으로 둔다.
        for (const std::string_view id : { std::string_view{ "gem.IronWard" }, std::string_view{ "gem.TimeOfNeed" } }) {
            const auto snap = Compute(pack, SingleGem(id, level));
            const auto& slot = snap->slotStats[0];
            POE_CHECK(slot.dealNoDamage);
            POE_CHECK(slot.baseHitDamage.TotalAverage() == 0.0);
            POE_CHECK(slot.damageSources.empty());
        }
        // 메타 젬 칸은 발동 젬 칸이라 피해 계산이 없다. 판독기는 base_deal_no_damage가 있을 때만 메타를 읽는다
        // (위 "trigger model flags" 시험).
        for (const auto id : { kCoC, kCoEA }) {
            const auto snap = Compute(pack, SingleGem(id, level));
            const auto& slot = snap->slotStats[0];
            POE_CHECK(slot.kind == GemKind::Trigger);
            POE_CHECK(slot.baseHitDamage.TotalAverage() == 0.0 && slot.damageSources.empty());
        }
    }
    // 피해를 주는 한기의 방어구는 이 스탯이 없어 막히지 않는다.
    POE_CHECK(!Compute(pack, SingleGem("gem.ArcticArmour", 1))->slotStats[0].dealNoDamage);
}

POE_TEST("P4b-3 ready: Iron Ward nova radius and area-hit flags come from the nova effect")
{
    const auto core = LoadGen1CoreJson();
    const auto pack = LoadPack(core);
    for (const std::uint8_t level : { std::uint8_t{ 1 }, std::uint8_t{ 20 } }) {
        const auto values = ReadIronWardValues(pack, level);
        POE_CHECK(values.has_value() && values->novaBaseRadiusPoe == 60.0 && values->novaStunBuildupMorePercent == 200.0);
    }

    const auto rejects = [&](auto&& mutate) {
        auto mutated = core;
        mutate(FirstStatSet(mutated, "gem.IronWard", "IronWardNovaPlayer"));
        return !ReadIronWardValues(LoadPack(mutated), 1).has_value();
    };
    POE_CHECK(rejects([](nlohmann::json& ss) { RemoveBaseFlag(ss, "hit"); }));
    POE_CHECK(rejects([](nlohmann::json& ss) { RemoveBaseFlag(ss, "area"); }));
    POE_CHECK(rejects([](nlohmann::json& ss) { RemoveFlagStat(ss, "is_area_damage"); }));
    POE_CHECK(rejects([](nlohmann::json& ss) {
        auto& constants = ss.at("constantStats");
        const auto before = constants.size();
        constants.erase(std::remove_if(constants.begin(), constants.end(), [](const nlohmann::json& entry) {
            return entry.at(0) == "active_skill_base_area_of_effect_radius";
        }), constants.end());
        if (constants.size() + 1 != before) {
            throw std::runtime_error("radius constant not found");
        }
    }));
}

POE_TEST("P4b-3 ready: Time of Need cooldown recovery applies to the blessing interval only with its flag")
{
    const auto core = LoadGen1CoreJson();
    const auto values = ReadTimeOfNeedValues(LoadPack(core), 1).value();
    POE_CHECK(values.cooldownRecoveryAppliesToInterval);
    POE_CHECK(ComputeTimeOfNeedIntervalSeconds(values, 100.0) == 5.0);

    auto mutated = core;
    RemoveFlagStat(FirstStatSet(mutated, "gem.TimeOfNeed", "TimeOfNeedPlayer"),
        "cooldown_recovery_modifiers_also_apply_to_repeat_interval");
    const auto fixed = ReadTimeOfNeedValues(LoadPack(mutated), 1).value();
    POE_CHECK(!fixed.cooldownRecoveryAppliesToInterval);
    POE_CHECK(ComputeTimeOfNeedIntervalSeconds(fixed, 100.0) == 10.0);
    POE_CHECK(ComputeTimeOfNeedIntervalSeconds(fixed, std::numeric_limits<double>::quiet_NaN()) == 0.0);
    TimeOfNeedState blessing;
    POE_CHECK(blessing.Advance(fixed, 100.0, 9.0).activations == 0);
    POE_CHECK(blessing.Advance(fixed, 100.0, 1.0).activations == 1);
}

POE_TEST("P4b-3 ready: Arctic Armour burst is spell damage through the statSet spell flag")
{
    const auto core = LoadGen1CoreJson();
    const auto pack = LoadPack(core);
    auto input = SingleGem("gem.ArcticArmour", 20);
    const auto plainSnap = Compute(pack, input);
    const auto* plain = plainSnap->slotStats[0].FindDamageSource(1);
    POE_CHECK(plain != nullptr);
    input.passives.incSpellDamagePct = 100.0;
    const auto boostedSnap = Compute(pack, input);
    const auto* boosted = boostedSnap->slotStats[0].FindDamageSource(1);
    POE_CHECK(boosted != nullptr);
    if (plain && boosted) {
        const double before = plain->hitDamage.TotalAverage();
        const double after = boosted->hitDamage.TotalAverage();
        if (!(before > 0.0 && std::abs(after / before - 2.0) < 1e-9)) {
            SkyrimPoE::Tests::Fail("Arctic spell increase", __FILE__, __LINE__,
                "before=" + std::to_string(before) + " after=" + std::to_string(after));
        }
    }

    auto mutated = core;
    RemoveBaseFlag(FirstStatSet(mutated, "gem.ArcticArmour", "ArcticArmourPlayer"), "spell");
    POE_CHECK(Compute(LoadPack(mutated), SingleGem("gem.ArcticArmour", 20))->slotStats[0].damageSources.empty());
}

POE_TEST("P4b-3 Spirit: ready buffs reserve 30 and meta gems 100, refused when the request exceeds maximum Spirit")
{
    const auto pack = LoadPack(LoadGen1CoreJson());
    Config config;
    config.enforceGemRequirements = false;
    config.spiritBase = 100;

    Layer1Input input;
    input.gemGeneration = 1;
    POE_CHECK(input.enforceGemReadiness);
    Place(input, 0, "gem.IronWard", 1);
    Place(input, 1, "gem.ArcticArmour", 2);
    Place(input, 2, kCoC, 3);
    Place(input, 3, "gem.TimeOfNeed", 4);
    Place(input, 4, kCoEA, 5);
    input.activeAuraMask = Bit(0) | Bit(1);

    StatEngine engine;
    engine.SetLayer1(input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto snap = engine.GetSnapshot();
    POE_CHECK(snap->maxSpirit == 100 && snap->reservedSpirit == 60 && snap->requestedSpirit == 60);
    POE_CHECK(snap->effectiveActiveAuraMask == (Bit(0) | Bit(1)));
    POE_CHECK(snap->slotStats[0].spiritCost == 30 && snap->slotStats[1].spiritCost == 30);
    POE_CHECK(snap->slotStats[2].spiritCost == 100 && snap->slotStats[4].spiritCost == 100);
    POE_CHECK(snap->slotStats[3].spiritCost == 30);

    // 가용 40: 메타 젬(100)은 거절, 긴요한 시기(30)는 허용.
    for (const std::size_t metaSlot : { std::size_t{ 2 }, std::size_t{ 4 } }) {
        const auto meta = engine.PreviewSpiritToggle(metaSlot, input.activeAuraMask | Bit(metaSlot), pack, config);
        POE_CHECK(meta.canReserve && meta.requestedSpirit == 160 && meta.maxSpirit == 100);
        POE_CHECK(!meta.RequestFitsSpirit());
    }
    const auto need = engine.PreviewSpiritToggle(3, input.activeAuraMask | Bit(3), pack, config);
    POE_CHECK(need.canReserve && need.RequestFitsSpirit() && need.requestedSpirit == 90 && need.reservedSpirit == 90);
}

POE_TEST("P4b-3 Spirit: shortage turns off the highest ready slot, keeps the request and restores it")
{
    const auto pack = LoadPack(LoadGen1CoreJson());
    Layer1Input input;
    input.gemGeneration = 1;
    Place(input, 0, "gem.IronWard", 1);
    Place(input, 1, "gem.ArcticArmour", 2);
    Place(input, 3, "gem.TimeOfNeed", 3);
    input.activeAuraMask = Bit(0) | Bit(1) | Bit(3);

    const auto full = Compute(pack, input);
    POE_CHECK(full->reservedSpirit == 90 && full->effectiveActiveAuraMask == input.activeAuraMask);

    // 최대 Spirit이 70이 되면 가장 높은 칸(3, 긴요한 시기)이 꺼지고 요청은 남는다.
    input.passives.incSpiritPct = -30.0;
    const auto tight = Compute(pack, input);
    POE_CHECK(tight->maxSpirit == 70 && tight->requestedSpirit == 90 && tight->reservedSpirit == 60);
    POE_CHECK(tight->effectiveActiveAuraMask == (Bit(0) | Bit(1)));
    POE_CHECK(tight->slotStats[0].auraActive && tight->slotStats[1].auraActive && !tight->slotStats[3].auraActive);

    // 40이 되면 칸 1도 꺼진다.
    input.passives.incSpiritPct = -60.0;
    const auto tighter = Compute(pack, input);
    POE_CHECK(tighter->maxSpirit == 40 && tighter->reservedSpirit == 30 && tighter->effectiveActiveAuraMask == Bit(0));

    // 되돌리면 꺼졌던 칸이 저절로 돌아온다.
    input.passives.incSpiritPct = 0.0;
    const auto restored = Compute(pack, input);
    POE_CHECK(restored->reservedSpirit == 90 && restored->effectiveActiveAuraMask == input.activeAuraMask);
}

POE_TEST("P4b-3 Spirit: two slots of the same ready meta gem reserve separately, a repeated buff reserves once")
{
    const auto pack = LoadPack(LoadGen1CoreJson());
    {
        Layer1Input input;
        input.gemGeneration = 1;
        Place(input, 2, kCoC, 1);
        Place(input, 5, kCoC, 2);
        input.activeAuraMask = Bit(2) | Bit(5);
        input.passives.flatSpirit = 100.0;  // 최대 200

        const auto both = Compute(pack, input);
        POE_CHECK(both->maxSpirit == 200 && both->reservedSpirit == 200);
        POE_CHECK(both->effectiveActiveAuraMask == input.activeAuraMask);

        // 최대 150이면 높은 칸(5)만 꺼진다.
        input.passives.flatSpirit = 50.0;
        const auto one = Compute(pack, input);
        POE_CHECK(one->maxSpirit == 150 && one->requestedSpirit == 200 && one->reservedSpirit == 100);
        POE_CHECK(one->effectiveActiveAuraMask == Bit(2));
    }
    {
        Layer1Input input;
        input.gemGeneration = 1;
        Place(input, 0, "gem.TimeOfNeed", 1);
        Place(input, 4, "gem.TimeOfNeed", 2);
        input.activeAuraMask = Bit(0) | Bit(4);
        const auto snap = Compute(pack, input);
        POE_CHECK(snap->requestedSpirit == 30 && snap->reservedSpirit == 30);
        POE_CHECK(std::popcount(snap->effectiveActiveAuraMask) == 1);
    }
}

POE_TEST("P5-3 equipment Spirit raises maximum Spirit and removing it applies the shortage rule")
{
    const auto pack = LoadPack(LoadGen1CoreJson());
    Layer1Input input;
    input.gemGeneration = 1;
    Place(input, 0, "gem.IronWard", 1);
    Place(input, 1, "gem.ArcticArmour", 2);
    Place(input, 5, kCoC, 3);
    input.activeAuraMask = Bit(0) | Bit(1) | Bit(5);

    // 장비 없이 최대 100: 메타(100)까지 190을 요청하면 가장 높은 칸(5)만 꺼진다.
    const auto bare = Compute(pack, input);
    POE_CHECK(bare->maxSpirit == 100 && bare->requestedSpirit == 160 && bare->reservedSpirit == 60);
    POE_CHECK(bare->effectiveActiveAuraMask == (Bit(0) | Bit(1)));

    // 몸통 장비의 Spirit +100(세대 1 장비 전역 줄)을 입으면 최대 200이 되어 모두 켜진다.
    constexpr auto body = static_cast<std::size_t>(EquipSlot::Body);
    input.equippedGear[body].occupied = true;
    input.equippedGear[body].isCrafted = true;
    input.gen1GearPassives[body].flatSpirit = 100.0;
    const auto worn = Compute(pack, input);
    POE_CHECK(worn->maxSpirit == 200 && worn->reservedSpirit == 160);
    POE_CHECK(worn->effectiveActiveAuraMask == input.activeAuraMask);

    // 벗으면(칸 비움) 다시 100이 되고 높은 칸이 꺼지며 요청은 남는다.
    input.equippedGear[body].occupied = false;
    const auto removed = Compute(pack, input);
    POE_CHECK(removed->maxSpirit == 100 && removed->requestedSpirit == 160 && removed->reservedSpirit == 60);
    POE_CHECK(removed->effectiveActiveAuraMask == (Bit(0) | Bit(1)));
    POE_CHECK((input.activeAuraMask & Bit(5)) != 0);
}
