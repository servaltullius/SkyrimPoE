#include "test_harness.h"

#include "core/BowGemStats.h"
#include "core/BowShotState.h"
#include "core/Gen1ItemRoll.h"
#include "core/Gen1ItemStats.h"
#include "core/NativeBinding.h"
#include "core/RulesPack.h"
#include "core/StatEngine.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <random>

using namespace SkyrimPoE::Core;

// 결정 554: 무기 옵션은 스카이림의 평타·강공격·활 피해에 배율로 들어간다.
namespace
{
    constexpr auto kPhysical = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto kFire = static_cast<std::size_t>(DamageType::Fire);
    constexpr auto kCold = static_cast<std::size_t>(DamageType::Cold);
    constexpr auto kMain = static_cast<std::size_t>(AttackHand::Main);
    constexpr std::array kFamilies{ Gen1ItemFamily::OneHandMelee, Gen1ItemFamily::TwoHandMelee,
        Gen1ItemFamily::Bow, Gen1ItemFamily::Crossbow };

    const Gen1ItemPack& Items()
    {
        static const auto pack = [] {
            Gen1ItemPack value;
            std::string error;
            if (!value.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/items.json", &error))
                throw std::runtime_error(error);
            return value;
        }();
        return pack;
    }

    const DataPack& Core()
    {
        static const auto pack = [] {
            DataPack value;
            std::string error;
            if (!value.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json", &error))
                throw std::runtime_error(error);
            return value;
        }();
        return pack;
    }

    double CurveAverage(Gen1ItemFamily family, std::uint32_t level)
    {
        const auto* point = Items().WeaponAt(family, level);
        POE_CHECK(point);
        return 0.5 * (point->weapon.physMin + point->weapon.physMax);
    }

    WeaponLocalStats LocalOf(Gen1ItemFamily family, std::string baseId, std::uint8_t itemLevel,
        std::vector<Gen1RolledAffix> affixes, std::uint32_t exileLevel)
    {
        Gen1ItemRecord item;
        item.baseId = std::move(baseId);
        item.itemLevel = itemLevel;
        item.rarity = affixes.empty() ? Gen1Rarity::Normal : Gen1Rarity::Rare;
        item.affixes = std::move(affixes);
        const auto stats = ComputeGen1ItemStats(Items(), { family, std::nullopt }, exileLevel, &item);
        POE_CHECK(stats && stats->baseId == item.baseId);
        return stats->local.weaponLocal;
    }

    Gen1RolledAffix Physical100() { return { "affix.LocalIncreasedPhysicalDamagePercent4", Gen1AffixType::Prefix, { 100 } }; }

    std::shared_ptr<const StatSnapshot> Build(const WeaponLocalStats& weapon, const std::function<void(Layer1Input&)>& change = {})
    {
        auto input = std::make_unique<Layer1Input>();
        input->gemGeneration = 1;
        input->passives.poe2 = true;
        input->mainWeaponTag = "OneHandMace";
        constexpr auto slot = static_cast<std::size_t>(EquipSlot::MainHand);
        auto& hand = input->equippedGear[slot];
        hand.occupied = hand.isWeapon = true;
        hand.baseWeaponPhysMin = 10;
        hand.baseWeaponPhysMax = 20;
        input->gen1WeaponLocal[slot] = weapon;
        if (change) change(*input);
        StatEngine engine;
        engine.SetLayer1(*input);
        POE_CHECK(engine.RebuildIfDirty(Core(), Config{}));
        return engine.GetSnapshot();
    }

    BowArrowHit HitOf(std::shared_ptr<const BowShotSnapshot> shot)
    {
        BowArrowFlight flight;
        flight.source.weaponDamage = 40.0f;
        return { 1, std::move(shot), flight, true };
    }
}

POE_TEST("A weapon without a record leaves the Skyrim hit as it is at every level")
{
    for (const auto family : kFamilies) {
        for (std::uint32_t level = 1; level <= 100; ++level) {
            const auto stats = ComputeGen1ItemStats(Items(), { family, std::nullopt }, level);
            POE_CHECK(stats);
            const auto& hit = stats->local.weaponLocal.hit;
            POE_CHECK_NEAR(hit.Damage(), 1.0, 1e-9);
            POE_CHECK_NEAR(hit.byType[kPhysical], 1.0, 1e-9);
            POE_CHECK(hit.critChancePct == 0.0 && !hit.HasElemental());
        }
    }
    const auto plain = LocalOf(Gen1ItemFamily::OneHandMelee, "base.Wooden_Club", 1, {}, 60);
    POE_CHECK(plain.hit.Damage() == 1.0 && plain.critDamageBonusPct == 0.0);
}

POE_TEST("Local weapon mods scale the Skyrim hit by what they add to the base")
{
    const auto torment = [](std::vector<Gen1RolledAffix> affixes) {
        return LocalOf(Gen1ItemFamily::OneHandMelee, "base.Torment_Club", 70, std::move(affixes), 1);
    };
    const double base = CurveAverage(Gen1ItemFamily::OneHandMelee, 70);
    POE_CHECK_NEAR(torment({ Physical100() }).hit.Damage(), 2.0, 1e-9);

    // 추가 물리는 증가를 함께 받고, 추가 원소는 받지 않는다.
    const Gen1RolledAffix fire{ "affix.LocalAddedFireDamage8", Gen1AffixType::Prefix, { 50, 80 } };
    const Gen1RolledAffix speed{ "affix.LocalIncreasedAttackSpeed5", Gen1AffixType::Suffix, { 18 } };
    const Gen1RolledAffix critical{ "affix.LocalCriticalStrikeChance4", Gen1AffixType::Suffix, { 3.5 } };
    const auto both = torment({ Physical100(), fire, speed, critical }).hit;
    POE_CHECK_NEAR(both.byType[kPhysical], 2.0, 1e-9);
    POE_CHECK_NEAR(both.byType[kFire], 65.0 / base, 1e-9);
    POE_CHECK_NEAR(both.speed, 1.18, 1e-9);
    POE_CHECK_NEAR(both.critChancePct, 3.5, 1e-9);
    POE_CHECK_NEAR(both.Damage(), (2.0 + 65.0 / base) * 1.18, 1e-9);

    const auto parts = both.Split(120.0);
    POE_CHECK_NEAR(parts.TotalAverage(), 120.0, 1e-9);
    POE_CHECK_NEAR(parts.byType[kFire].Average() / parts.byType[kPhysical].Average(), 65.0 / base / 2.0, 1e-9);
    POE_CHECK(both.Split(0.0).TotalAverage() == 0.0 && WeaponHitScale{ .byType = {} }.Split(10.0).TotalAverage() == 0.0);
}

POE_TEST("Flat damage on a weak base is measured against the base of its item level")
{
    const Gen1RolledAffix fire{ "affix.LocalAddedFireDamage8", Gen1AffixType::Prefix, { 50, 80 } };
    const auto weak = LocalOf(Gen1ItemFamily::OneHandMelee, "base.Wooden_Club", 82, { fire }, 1).hit;
    POE_CHECK_NEAR(weak.Damage(), 1.0 + 65.0 / CurveAverage(Gen1ItemFamily::OneHandMelee, 82), 1e-9);

    // 희귀 무기를 많이 굴려도 배율이 한 자리에 머문다.
    std::mt19937_64 rng{ 554 };
    for (const auto family : kFamilies) {
        for (const std::uint32_t level : { 1u, 5u, 20u, 40u, 60u, 82u, 100u }) {
            std::vector<double> scales;
            for (int i = 0; i < 400; ++i) {
                const auto item = IdentifyGen1Item(Items(), family, std::nullopt, level, Gen1Rarity::Rare, rng);
                POE_CHECK(item);
                const auto stats = ComputeGen1ItemStats(Items(), { family, std::nullopt }, 1, &*item);
                POE_CHECK(stats);
                scales.push_back(stats->local.weaponLocal.hit.Damage());
                POE_CHECK(scales.back() >= 1.0 - 1e-9 && scales.back() < 6.0);
            }
            std::ranges::sort(scales);
            POE_CHECK(scales[200] < 2.5 && scales[380] < 3.5);
        }
    }
}

POE_TEST("The best rolls on one crossbow stay near nine times, as they do against its own base")
{
    const auto best = LocalOf(Gen1ItemFamily::Crossbow, "base.Desolate_Crossbow", 82, {
        { "affix.LocalAddedPhysicalDamageTwoHand9", Gen1AffixType::Prefix, { 55, 94 } },
        { "affix.LocalIncreasedPhysicalDamagePercent8", Gen1AffixType::Prefix, { 179 } },
        { "affix.LocalAddedFireDamageTwoHand10", Gen1AffixType::Prefix, { 156, 236 } },
        { "affix.LocalIncreasedAttackSpeed5", Gen1AffixType::Suffix, { 19 } } }, 82).hit;
    const double base = CurveAverage(Gen1ItemFamily::Crossbow, 82);
    POE_CHECK_NEAR(best.Damage(), ((1.0 + 74.5 / base) * 2.79 + 196.0 / base) * 1.19, 1e-6);
    POE_CHECK(best.Damage() > 9.0 && best.Damage() < 9.3);
}

POE_TEST("Quality and flat damage from other gear reach only connected attacks")
{
    auto weapon = LocalOf(Gen1ItemFamily::OneHandMelee, "base.Wooden_Club", 1, {}, 70);
    weapon.temperQualityPct = 20;
    const double reference = CurveAverage(Gen1ItemFamily::OneHandMelee, 70);
    POE_CHECK_NEAR(weapon.hit.poePerEngine, reference, 1e-9);

    const auto stats = Build(weapon, [](Layer1Input& input) {
        auto& ring = input.equippedGear[static_cast<std::size_t>(EquipSlot::Ring1)];
        ring.occupied = true;
        ring.stats.flatAttackColdMin = 6;
        ring.stats.flatAttackColdMax = 10;
        input.passives.addedAttackColdMin = 1;
        input.passives.addedAttackColdMax = 3;
    });
    const auto& local = stats->weaponLocal[kMain];
    POE_CHECK_NEAR(stats->addedAttackDamage[kCold], 10.0, 1e-9);
    POE_CHECK(stats->NativeWeaponHit(local, false) == local.hit);
    POE_CHECK_NEAR(stats->NativeWeaponHit(local, false).Damage(), 1.0, 1e-9);
    const auto connected = stats->NativeWeaponHit(local, true);
    POE_CHECK_NEAR(connected.byType[kPhysical], 1.2, 1e-9);
    POE_CHECK_NEAR(connected.byType[kCold], 10.0 / reference, 1e-9);
    // 품질을 여기서 곱하므로 공격 배율에는 다시 들지 않는다.
    POE_CHECK_NEAR(stats->NativeAttackFactor(true), 1.0, 1e-9);
}

POE_TEST("A weapon whose requirements are not met hits like a plain Skyrim weapon")
{
    const auto weapon = LocalOf(Gen1ItemFamily::OneHandMelee, "base.Torment_Club", 70, { Physical100() }, 70);
    const auto met = Build(weapon);
    POE_CHECK_NEAR(met->NativeWeaponHit(met->weaponLocal[kMain], true).Damage(), 2.0, 1e-9);
    const auto unmet = Build(weapon, [](Layer1Input& input) {
        auto& hand = input.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
        hand.isCrafted = true;
        hand.reqStr = 10000;
        auto& ring = input.equippedGear[static_cast<std::size_t>(EquipSlot::Ring1)];
        ring.occupied = true;
        ring.stats.flatAttackColdMin = ring.stats.flatAttackColdMax = 50;
    });
    POE_CHECK(unmet->weaponLocal[kMain] == WeaponLocalStats{});
    POE_CHECK_NEAR(unmet->NativeWeaponHit(unmet->weaponLocal[kMain], true).Damage(), 1.0, 1e-9);
}

POE_TEST("Weapon critical mods raise the engine critical and add a roll when it misses")
{
    StatSnapshot stats;
    stats.bowWeaponBaseCritChancePct = 8.0;
    const double engine = ActiveRuleValues().critical.playerBonusPercent;
    const auto none = NativeWeaponCritical(stats, {}, nullptr);
    POE_CHECK(none.chancePct == 0.0 && none.engineDamageMult == 1.0);

    WeaponLocalStats weapon;
    weapon.critDamageBonusPct = 25;
    weapon.hit.critChancePct = 3;
    const auto plain = NativeWeaponCritical(stats, weapon, nullptr);
    POE_CHECK_NEAR(plain.chancePct, 3.0, 1e-9);
    POE_CHECK_NEAR(plain.engineDamageMult, (100.0 + engine + 25.0) / (100.0 + engine), 1e-9);
    POE_CHECK_NEAR(plain.addedDamageMult, 1.0 + (engine + 25.0) / 100.0, 1e-9);

    PassiveWeaponStats nodes;
    nodes.critChanceIncPct = 50;
    nodes.critBonusIncPct = 20;
    const auto boosted = NativeWeaponCritical(stats, weapon, &nodes, 100);
    POE_CHECK_NEAR(boosted.chancePct, 3.0 + 8.0 * 1.5, 1e-9);
    POE_CHECK_NEAR(boosted.addedDamageMult, 1.0 + (engine + 25.0) * 1.2 / 100.0, 1e-9);
    // 엔진 치명타든 더 굴린 치명타든 같은 크기의 치명타가 된다.
    POE_CHECK_NEAR(boosted.engineDamageMult * (1.0 + engine / 100.0), boosted.addedDamageMult, 1e-9);

    stats.resoluteTechnique = true;
    const auto never = NativeWeaponCritical(stats, weapon, &nodes, 100);
    POE_CHECK(never.chancePct == 0.0 && never.engineDamageMult == 1.0);
}

POE_TEST("Crossbow nodes increase only the shares they name")
{
    WeaponHitScale scale;
    scale.byType = { 0.75, 0.25 };
    scale.Increase(20, 30);
    POE_CHECK_NEAR(scale.byType[kPhysical], 0.75 * 1.5, 1e-9);
    POE_CHECK_NEAR(scale.byType[kFire], 0.25 * 1.2, 1e-9);
    scale.Increase(-300, 0);
    POE_CHECK(scale.Total() == 0.0);
}

POE_TEST("An arrow keeps the weapon mods it was shot with, once")
{
    auto stats = std::make_shared<StatSnapshot>();
    stats->gemGeneration = 1;
    stats->poe2Passives = true;
    BowShotState shots;
    // 옵션이 없는 활로 쏜 화살도 묶어 둔다. 쏜 뒤에 바꿔 든 무기의 치명타와 기절이 들어가지 않게 한다.
    const auto plain = shots.FindShot(shots.BeginNative(1, 2, stats, 0), 0);
    POE_CHECK(plain && plain->weaponHit.Damage() == 1.0);

    stats->weaponLocal[kMain] = LocalOf(Gen1ItemFamily::Bow, "base.Greatbow", 70, { Physical100(),
        { "affix.LocalAddedFireDamage8", Gen1AffixType::Prefix, { 50, 80 } } }, 70);
    const auto expected = stats->weaponLocal[kMain].hit;
    const auto id = shots.BeginNative(1, 2, stats, 0);
    const auto shot = shots.FindShot(id, 0);
    POE_CHECK(shot && shot->nativeShot && !shot->supports.pierceCount && !shot->input.slotIndex);
    stats->weaponLocal[kMain] = {};
    POE_CHECK(shot->weaponHit == expected);
    POE_CHECK_NEAR(BowHitScale(HitOf(shot), 1.0), expected.Damage(), 1e-9);

    stats->gemGeneration = 0;
    POE_CHECK(!shots.BeginNative(1, 2, stats, 0));
}

POE_TEST("Bow gems convert the physical share and leave the weapon's own elements")
{
    const auto lightning = ResolveBowGemStats(Core(), "gem.LightningArrow", 1);
    POE_CHECK(lightning && lightning->primaryElementFraction > 0.0);
    WeaponHitScale weapon;
    weapon.byType = { 1.5, 0.5 };
    const auto plain = BowPrimaryAilmentPacket(*lightning, 200.0, {});
    const auto packet = BowPrimaryAilmentPacket(*lightning, 200.0, {}, weapon);
    constexpr auto kLightning = static_cast<std::size_t>(DamageType::Lightning);
    POE_CHECK_NEAR(packet.TotalAverage(), 200.0, 1e-9);
    POE_CHECK_NEAR(packet.byType[kFire].Average(), 50.0, 1e-9);
    POE_CHECK_NEAR(packet.byType[kLightning].Average(), plain.byType[kLightning].Average() * 0.75, 1e-9);

    // 포악함은 번개 줄기에서 젬의 원소와 무기의 원소를 모두 막는다.
    NativeAttackAugmentStats brutality;
    brutality.dealNoElemental = true;
    const auto blocked = BowSecondaryHitPacket(*lightning, 200.0, brutality, weapon);
    POE_CHECK(blocked.byType[kFire].Average() == 0.0 && blocked.byType[kLightning].Average() == 0.0);
}

POE_TEST("A bow gem's arrow hits with the weapon's types after increases")
{
    const auto lightning = ResolveBowGemStats(Core(), "gem.LightningArrow", 1);
    POE_CHECK(lightning && lightning->primaryElementFraction > 0.0);
    constexpr auto kLightning = static_cast<std::size_t>(DamageType::Lightning);
    WeaponHitScale weapon;
    weapon.byType = { 1.0, 1.0 };
    const auto base = BowPrimaryAilmentPacket(*lightning, 200.0, {}, weapon);
    // 화염 증가 100%는 무기의 화염만 키우고, 화염 저항도 그만큼만 만난다.
    auto fire = base;
    fire.byType[kFire] = { 200.0, 200.0 };
    const auto hit = BowPrimaryHitPacket(fire, base, weapon.Split(200.0));
    POE_CHECK_NEAR(hit.byType[kPhysical].Average(), 100.0, 1e-9);
    POE_CHECK_NEAR(hit.byType[kFire].Average(), 200.0, 1e-9);
    POE_CHECK_NEAR(hit.byType[kLightning].Average(), 0.0, 1e-9);

    // 번개 증가는 전환한 몫의 크기를 키운 뒤 물리로 돌아온다. 무기의 번개는 번개로 남는다.
    weapon.byType = { 1.0, 0.0, 0.0, 1.0 };
    const auto mixed = BowPrimaryAilmentPacket(*lightning, 200.0, {}, weapon);
    auto shocked = mixed;
    shocked.byType[kLightning].min *= 2.0;
    shocked.byType[kLightning].max *= 2.0;
    const auto back = BowPrimaryHitPacket(shocked, mixed, weapon.Split(200.0));
    POE_CHECK_NEAR(back.byType[kLightning].Average(), 200.0, 1e-9);
    POE_CHECK_NEAR(back.TotalAverage(), shocked.TotalAverage(), 1e-9);
    POE_CHECK_NEAR(back.byType[kPhysical].Average(), 100.0 + 100.0 * lightning->primaryElementFraction, 1e-9);
}

POE_TEST("Supports that forbid a type remove only that type from the shown weapon damage")
{
    WeaponHitScale weapon;
    weapon.byType = { 1.0, 0.5, 0.25, 0.25, 0.5 };
    auto brutal = weapon;
    brutal.Block(true, false);
    POE_CHECK_NEAR(brutal.Damage(), 1.5, 1e-9);
    auto pure = weapon;
    pure.Block(false, true);
    POE_CHECK_NEAR(pure.Damage(), 2.0, 1e-9);
    weapon.Block(false, false);
    POE_CHECK_NEAR(weapon.Damage(), 2.5, 1e-9);
}
