#include "test_harness.h"

#include "core/AilmentSystem.h"
#include "core/DamageConversion.h"
#include "core/NativeBinding.h"
#include "core/StatEngine.h"

#include <filesystem>
#include <functional>

using namespace SkyrimPoE::Core;

// 결정 410: 스킬 칸에 연결한 원본 공격·주문은 PoE 스킬과 같은 피해 증가를 받는다.
namespace
{
    const DataPack& NativePack()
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

    std::shared_ptr<const StatSnapshot> Build(const std::vector<std::string>& lines,
        const std::function<void(Layer2Input&)>& combat = {})
    {
        auto input = std::make_unique<Layer1Input>();
        input->gemGeneration = 1;
        input->enforceGemReadiness = false;
        input->slots[0] = {.slotIndex = 0, .occupied = true, .gem = {.instanceId = 1, .gemId = "gem.Spark", .level = 1}};
        input->slots[1] = {.slotIndex = 1, .occupied = true, .gem = {.instanceId = 2, .gemId = "gem.Cyclone", .level = 1}};
        auto& mainHand = input->equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
        mainHand.occupied = mainHand.isWeapon = true;
        mainHand.baseWeaponPhysMin = 10.0;
        mainHand.baseWeaponPhysMax = 20.0;
        input->mainWeaponTag = "OneHandMace";
        input->passives.poe2 = true;
        for (const auto& line : lines) {
            if (!PassiveStatParser::ParsePoe2Line(line, input->passives))
                SkyrimPoE::Tests::Fail("ParsePoe2Line", __FILE__, __LINE__, line);
        }
        Config config;
        config.enforceGemRequirements = false;
        StatEngine engine;
        engine.SetLayer1(*input);
        if (combat) engine.UpdateLayer2(combat);
        POE_CHECK(engine.RebuildIfDirty(NativePack(), config));
        return engine.GetSnapshot();
    }

    double At(const DamageTypeValues& values, DamageType type) { return values[static_cast<std::size_t>(type)]; }

    NativeHitKind KindOf(std::string_view gemId, bool attack)
    {
        const auto& types = NativePack().FindGem(std::string(gemId), 1)->skillTypes;
        return { .attack = attack, .melee = attack && types.contains("Melee"), .projectile = types.contains("Projectile"),
            .area = types.contains("Area"), .channelling = types.contains("Channel") };
    }
}

POE_TEST("Native damage uses the same increases as the spell and attack skills")
{
    const std::vector<std::string> lines{
        "20% increased Damage", "30% increased Spell Damage", "50% increased Attack Damage", "15% increased Melee Damage",
        "12% increased Projectile Damage", "10% increased Lightning Damage", "8% increased Elemental Damage",
        "14% increased Physical Damage", "16% increased Damage with Maces", "18% increased Area Damage",
        "5% reduced Attack Speed", "7% increased Attack Speed with Maces",
    };
    const auto plain = Build({});
    const auto boosted = Build(lines);

    const auto spell = boosted->nativeHits.IncreasedPct(KindOf("gem.Spark", false));
    const double spellRatio = boosted->slotStats[0].baseHitDamage.TotalAverage() / plain->slotStats[0].baseHitDamage.TotalAverage();
    POE_CHECK(spellRatio > 1.5);
    POE_CHECK_NEAR(1.0 + At(spell, DamageType::Lightning) / 100.0, spellRatio, 1e-6);

    const auto attack = boosted->nativeHits.IncreasedPct(KindOf("gem.Cyclone", true));
    const double attackRatio = boosted->slotStats[1].baseHitDamage.TotalAverage() / plain->slotStats[1].baseHitDamage.TotalAverage();
    POE_CHECK_NEAR(1.0 + At(attack, DamageType::Physical) / 100.0, attackRatio, 1e-6);
    POE_CHECK(attackRatio > 1.8);
    POE_CHECK_NEAR(boosted->nativeHits.AttackSpeedFactor(true),
        boosted->slotStats[1].attackSpeedMult / plain->slotStats[1].attackSpeedMult, 1e-6);

    for (const auto& values : { plain->nativeHits.attackIncPct, plain->nativeHits.spellIncPct })
        for (const double value : values) POE_CHECK_NEAR(value, 0.0, 1e-9);
    POE_CHECK_NEAR(plain->nativeHits.AttackSpeedFactor(true), 1.0, 1e-9);
}

POE_TEST("Native damage keeps the drawbacks that come with a bonus")
{
    // Crushing Verdict와 Potent Incantation(PoB 0.5 트리)
    const auto verdict = Build({ "5% reduced Attack Speed", "50% increased Attack Damage" });
    POE_CHECK_NEAR(At(verdict->nativeHits.IncreasedPct({ .attack = true, .melee = true }), DamageType::Physical), 50.0, 1e-9);
    POE_CHECK_NEAR(verdict->nativeHits.AttackSpeedFactor(true), 0.95, 1e-9);

    const auto incantation = Build({ "30% increased Spell Damage", "5% reduced Cast Speed" });
    NativeSpellAugmentStats aug;
    aug.castSpeedIncPct = 20.0;
    aug.castSpeedMoreMult = 0.8;
    POE_CHECK_NEAR(NativeCastSpeedMult(aug, nullptr, DamageType::Fire), 1.2 * 0.8, 1e-9);
    POE_CHECK_NEAR(NativeCastSpeedMult(aug, incantation.get(), DamageType::Fire), 1.15 * 0.8, 1e-9);
}

POE_TEST("Native damage adds an active charm once and leaves unconnected spells to the support gems")
{
    const std::vector<std::string> lines{ "40% increased Damage", "30% increased Damage while you have an active Charm" };
    POE_CHECK_NEAR(At(Build(lines)->nativeHits.IncreasedPct({}), DamageType::Fire), 40.0, 1e-9);
    const auto charm = Build(lines, [](Layer2Input& layer) { layer.charmBonuses.activeGen1CharmIds = { "charm.Ruby" }; });
    POE_CHECK_NEAR(At(charm->nativeHits.IncreasedPct({}), DamageType::Fire), 70.0, 1e-9);

    NativeSpellAugmentStats aug;
    const auto critical = Build({ "40% increased Critical Hit Chance for Spells", "20% increased Critical Damage Bonus" });
    POE_CHECK_NEAR(ResolveNativeSpellCritical(aug, nullptr).chancePct, aug.critChancePct, 1e-9);
    POE_CHECK_NEAR(ResolveNativeSpellCritical(aug, critical.get()).chancePct, aug.critChancePct * 1.4, 1e-9);
    POE_CHECK_NEAR(ResolveNativeSpellCritical(aug, critical.get()).bonusPct, aug.critDamageBonusPct * 1.2, 1e-9);
    aug.cannotCrit = true;
    POE_CHECK_NEAR(ResolveNativeSpellCritical(aug, critical.get()).chancePct, 0.0, 0.0);
}

POE_TEST("Native damage multiplies connected attacks by rage and onslaught")
{
    const std::vector<std::string> lines{ "Gain 1 Rage on Melee Hit", "10% increased Attack Speed" };
    POE_CHECK_NEAR(Build(lines)->NativeAttackFactor(true), 1.1, 1e-9);
    const auto stats = Build(lines, [](Layer2Input& layer) {
        layer.rage = 20;
        layer.passiveConditions.Set(PassiveCondition::Onslaught, true);
    });
    POE_CHECK(stats->rage == 20 && stats->onslaughtActive);
    POE_CHECK_NEAR(stats->NativeAttackFactor(true), 1.3 * 1.2, 1e-9);
}

POE_TEST("Heavy Swing follows conversion and only scales final physical damage including extra physical")
{
    const auto stats = Build({ "50% increased Damage with Hits against Chilled Enemies" });
    constexpr auto physical = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
    for (bool avatar : { false, true }) for (double extra : { 0.0, 25.0 }) for (double more : { 1.0, 1.35 }) {
        NativeHitKind kind{ .attack = true, .melee = true, .physicalMore = more };
        kind.supportDamage.gainAsPhysicalPct = extra;
        DamagePacket input;
        input.byType[physical] = { 100, 100 };
        if (avatar) ConvertCombust(input, 0.0, 0);
        auto damage = input;
        TargetAilmentHitDamage target;
        ApplyNativeHitBonuses(damage, *stats, kind, false, false, target);
        const double expectedPhysical = ((avatar ? 0.0 : 100.0) + extra) * more;
        for (const auto* packet : { &damage, &target.basis }) {
            POE_CHECK_NEAR(packet->byType[physical].Average(), expectedPhysical, 1e-9);
            POE_CHECK_NEAR(packet->byType[fire].Average(), avatar ? 100.0 : 0.0, 1e-9);
        }
        POE_CHECK_NEAR(NativeIncreaseMult(input, stats.get(), kind), damage.TotalAverage() / 100.0, 1e-9);
    }
}

POE_TEST("Native damage adds target conditions to the same sum and keeps hit-only damage out of ailments")
{
    const auto stats = Build({ "100% increased Attack Damage", "50% increased Damage with Hits against Chilled Enemies" });
    DamagePacket hit;
    hit.byType[0] = { 10.0, 10.0 };
    TargetAilmentHitDamage target;
    ApplyNativeHitBonuses(hit, *stats, { .attack = true, .melee = true }, false, false, target);
    POE_CHECK_NEAR(hit.TotalAverage(), 20.0, 1e-9);
    POE_CHECK(target.isAttack && target.isMelee && !target.isProjectile);

    ActorAilmentState chilled;
    chilled.chillRemaining = 1.0;
    DamagePacket ailments;
    auto plain = hit;
    (void)ResolveTargetAilmentHit(plain, target, nullptr, ailments, {});
    POE_CHECK_NEAR(plain.TotalAverage(), 20.0, 1e-9);
    (void)ResolveTargetAilmentHit(hit, target, &chilled, ailments, {});
    POE_CHECK_NEAR(hit.TotalAverage(), 25.0, 1e-9);
    POE_CHECK_NEAR(ailments.TotalAverage(), 20.0, 1e-9);
}

POE_TEST("Native damage display averages the increases over the damage types")
{
    const auto stats = Build({ "40% increased Lightning Damage" });
    DamagePacket half;
    half.byType[static_cast<std::size_t>(DamageType::Physical)] = { 1.0, 1.0 };
    half.byType[static_cast<std::size_t>(DamageType::Lightning)] = { 1.0, 1.0 };
    POE_CHECK_NEAR(NativeIncreaseMult(half, stats.get(), { .attack = true }), 1.2, 1e-9);
    POE_CHECK_NEAR(NativeIncreaseMult(half, nullptr, { .attack = true }), 1.0, 0.0);
    // 유형이 없는 원본 주문은 세 원소의 평균, 독 주문은 카오스의 증가를 받는다.
    POE_CHECK_NEAR(NativeIncreaseMult(NativeSpellBasePacket(DamageType::Count, 30.0), stats.get(), {}), 1.0 + 0.4 / 3.0, 1e-9);
    const auto chaos = Build({ "30% increased Chaos Damage" });
    const auto poison = NativeSpellElement({ .isChaos = true });
    POE_CHECK_NEAR(NativeIncreaseMult(NativeSpellBasePacket(poison, 30.0), chaos.get(), {}), 1.3, 1e-9);
}

POE_TEST("Native damage gives an off-hand hit the passives of the weapon in that hand")
{
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->enforceGemReadiness = false;
    input->passives.poe2 = true;
    for (const auto line : { "20% increased Damage with Swords", "30% increased Damage with Axes", "10% increased Attack Speed with Axes" })
        POE_CHECK(PassiveStatParser::ParsePoe2Line(line, input->passives));
    for (const auto slot : { EquipSlot::MainHand, EquipSlot::OffHand }) {
        auto& weapon = input->equippedGear[static_cast<std::size_t>(slot)];
        weapon.occupied = weapon.isWeapon = true;
        weapon.baseWeaponPhysMin = 5.0;
        weapon.baseWeaponPhysMax = 10.0;
        weapon.baseWeaponAttackRate = 1.4;
    }
    input->mainWeaponTag = "OneHandSword";
    input->offWeaponTag = "OneHandAxe";
    Config config;
    config.enforceGemRequirements = false;
    StatEngine engine;
    engine.SetLayer1(*input);
    POE_CHECK(engine.RebuildIfDirty(NativePack(), config));
    const auto stats = engine.GetSnapshot();
    const NativeHitKind main{ .attack = true, .melee = true }, off{ .attack = true, .melee = true, .offHand = true };
    POE_CHECK_NEAR(At(stats->NativeHits(false).IncreasedPct(main), DamageType::Physical), 20.0, 1e-9);
    POE_CHECK_NEAR(At(stats->NativeHits(true).IncreasedPct(off), DamageType::Physical), 30.0, 1e-9);
    POE_CHECK_NEAR(stats->NativeAttackFactor(true, false), 1.0, 1e-9);
    POE_CHECK_NEAR(stats->NativeAttackFactor(true, true), 1.1, 1e-9);
    DamagePacket hit;
    hit.byType[0] = { 10.0, 10.0 };
    TargetAilmentHitDamage target;
    auto offHit = hit;
    ApplyNativeHitBonuses(offHit, *stats, off, false, false, target);
    POE_CHECK_NEAR(offHit.TotalAverage(), 13.0, 1e-9);

    // 한 손만 들면 왼손 값은 오른손과 같다.
    input->equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)] = {};
    engine.SetLayer1(*input);
    POE_CHECK(engine.RebuildIfDirty(NativePack(), config));
    POE_CHECK_NEAR(At(engine.GetSnapshot()->NativeHits(true).IncreasedPct(off), DamageType::Physical), 20.0, 1e-9);

    // 왼손에만 무기를 들면 왼손 적중은 그 무기의 노드를 받는다.
    input->equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)] = input->equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
    input->equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)] = {};
    engine.SetLayer1(*input);
    POE_CHECK(engine.RebuildIfDirty(NativePack(), config));
    POE_CHECK_NEAR(At(engine.GetSnapshot()->NativeHits(true).IncreasedPct(off), DamageType::Physical), 30.0, 1e-9);
    POE_CHECK_NEAR(At(engine.GetSnapshot()->NativeHits(false).IncreasedPct(main), DamageType::Physical), 0.0, 1e-9);
}

POE_TEST("Native damage uses the support tags of a connected spell")
{
    const SkillSlot slot{ .slotIndex = 0, .occupied = true, .gem = { .instanceId = 1, .gemId = "spell:Skyrim.esm|01C789", .level = 1 } };
    const auto aug = ComputeNativeSpellAugment(slot, { .isProjectile = true, .isRepeatable = true }, NativePack(), nullptr, false, 1);
    POE_CHECK(aug.valid && aug.hitKind.projectile && !aug.hitKind.area && !aug.hitKind.channelling && !aug.hitKind.attack);
}
