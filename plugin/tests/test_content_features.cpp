#include "test_harness.h"

#include "core/CharmSystem.h"
#include "core/Config.h"
#include "core/ContentFeatures.h"
#include "core/DataPack.h"
#include "core/ItemData.h"
#include "core/ItemFormatter.h"
#include "core/StatEngine.h"

#include <filesystem>
#include <string>

using namespace SkyrimPoE::Core;

namespace
{
    // 시험이 바꾼 설치 세대를 끝나면 세대 0으로 되돌린다(다른 시험은 세대 0을 가정).
    struct ScopedGeneration
    {
        explicit ScopedGeneration(std::uint32_t generation) { SetActiveContentGeneration(generation); }
        ~ScopedGeneration() { SetActiveContentGeneration(0); }
    };

    const auto kGen1Items = std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "items.json";

    const DataPack& Gen1CorePack()
    {
        static const auto pack = [] {
            DataPack loaded;
            POE_CHECK(loaded.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
            return loaded;
        }();
        return pack;
    }

    Layer1Input Gen1AttackInput()
    {
        Layer1Input input;
        input.exileLevel = 10;
        input.gemGeneration = 1;
        input.enforceGemReadiness = false;
        input.slots[0] = { .slotIndex = 0, .occupied = true, .gem = {
            .instanceId = 1, .gemId = "gem.Earthquake", .level = 1 } };
        return input;
    }
}

POE_TEST("ContentFeatures: generation 1 enables maps and drops without monster promotion or map crafting")
{
    const auto legacy = ContentFeaturesFor(0);
    POE_CHECK(legacy.itemDrops && legacy.identification && legacy.crafting && legacy.equipmentStats &&
              legacy.mapDrops && legacy.poe1DualWieldBonus && legacy.mapEntry && legacy.charms &&
              legacy.monsterPromotion && legacy.jewelSocketing && legacy.starterCurrency && legacy.virtualSlots);
    const auto poe2 = ContentFeaturesFor(1);
    POE_CHECK(poe2.itemDrops && poe2.identification && poe2.equipmentStats && poe2.crafting);
    POE_CHECK(poe2.virtualSlots && poe2.charms && poe2.mapDrops && !poe2.poe1DualWieldBonus && poe2.mapEntry &&
              !poe2.monsterPromotion && poe2.jewelSocketing && !poe2.starterCurrency);
    // 세대 1 화폐·쥬얼러 명령은 제작을 따른다(P5-3). PoE1 오브·쥬얼러 명령은 런타임이 세대 1에서 따로 거절한다.
    for (const auto* command : { "gearIdentifyToken", "gearIdentifyUnique", "gearIdentifyJewel", "gearApplyGen1Currency", "gearApplyGen1Jeweller" }) {
        POE_CHECK(AllowsGearCommand(legacy, command) && AllowsGearCommand(poe2, command));
    }
    // 결정 385: P5-4에서 세대 1 가상 반지2·벨트 장착을 연다.
    for (const auto* command : { "gearEquipRing2", "gearEquipBelt" }) {
        POE_CHECK(AllowsGearCommand(legacy, command) && AllowsGearCommand(poe2, command));
    }
    for (const auto* command : { "gearUnequipRing2", "gearUnequipBelt", "gearUnequipCharm" }) {
        POE_CHECK(AllowsGearCommand(legacy, command) && AllowsGearCommand(poe2, command));
    }
    POE_CHECK(AllowsGearCommand(legacy, "gearEquipCharm") && AllowsGearCommand(poe2, "gearEquipGen1Charm"));
    POE_CHECK(ActiveContentGeneration() == 0);
    {
        const ScopedGeneration generation(1);
        POE_CHECK(ActiveContentGeneration() == 1 && ActiveContentFeatures().crafting && ActiveContentFeatures().virtualSlots);
    }
    POE_CHECK(ActiveContentFeatures().crafting && ActiveContentFeatures().virtualSlots);
}

POE_TEST("ContentFeatures: charm equip follows charms and identification follows its own flag (decisions 362, 370)")
{
    // 제작은 켜고 참만 끈 묶음(P5-3 뒤, P5-4 앞): 참 장착만 막히고 회수와 제작 명령은 그대로.
    auto craftingOnly = ContentFeaturesFor(0);
    craftingOnly.charms = false;
    POE_CHECK(!AllowsGearCommand(craftingOnly, "gearEquipCharm"));
    POE_CHECK(!AllowsGearCommand(craftingOnly, "gearEquipGen1Charm"));
    POE_CHECK(AllowsGearCommand(craftingOnly, "gearUnequipCharm"));
    POE_CHECK(AllowsGearCommand(craftingOnly, "gearUnequipGen1Charm"));
    for (const auto* command : { "gearApplyOrb", "gearApplyJeweller", "gearEquipRing2", "gearEquipBelt",
             "gearIdentifyToken", "gearIdentifyUnique", "gearIdentifyJewel" }) {
        POE_CHECK(AllowsGearCommand(craftingOnly, command));
    }

    // 참만 켠 경우: 제작이 꺼져 있어도 참 장착은 열린다.
    auto charmsOnly = ContentFeaturesFor(1);
    charmsOnly.crafting = false;
    charmsOnly.charms = true;
    POE_CHECK(AllowsGearCommand(charmsOnly, "gearEquipCharm"));
    POE_CHECK(AllowsGearCommand(charmsOnly, "gearEquipGen1Charm"));
    POE_CHECK(!AllowsGearCommand(charmsOnly, "gearApplyOrb"));

    // 감정만 켠 경우(세대 1 P5-2): 감정은 되고 제작 명령은 모두 막히며, 가상 칸·참 회수는 늘 허용.
    ContentFeatures identifyOnly = ContentFeaturesFor(0);
    identifyOnly.crafting = false;
    identifyOnly.charms = false;
    identifyOnly.identification = true;
    POE_CHECK(AllowsGearCommand(identifyOnly, "gearIdentifyToken"));
    POE_CHECK(AllowsGearCommand(identifyOnly, "gearIdentifyUnique"));
    for (const auto* command : { "gearApplyOrb", "gearApplyJeweller", "gearEquipRing2", "gearEquipBelt",
             "gearEquipCharm", "gearSomethingNew" }) {
        POE_CHECK(!AllowsGearCommand(identifyOnly, command));
    }
    for (const auto* command : { "gearUnequipRing2", "gearUnequipBelt", "gearUnequipCharm" }) {
        POE_CHECK(AllowsGearCommand(identifyOnly, command));
    }

    // 감정을 끄면 제작이 켜져 있어도 감정 명령은 막힌다.
    auto noIdentify = ContentFeaturesFor(0);
    noIdentify.identification = false;
    POE_CHECK(!AllowsGearCommand(noIdentify, "gearIdentifyToken"));
    POE_CHECK(!AllowsGearCommand(noIdentify, "gearIdentifyUnique"));
    POE_CHECK(AllowsGearCommand(noIdentify, "gearApplyOrb"));
    // 지도 아이템 제작: 제작 + (지도 드롭 또는 입장). 실행과 UI 표시가 이 판정 하나를 쓴다.
    POE_CHECK(AllowsMapItemCrafting(ContentFeaturesFor(0)));
    POE_CHECK(!AllowsMapItemCrafting(ContentFeaturesFor(1)));
    auto craftingNoMaps = ContentFeaturesFor(0);
    craftingNoMaps.mapDrops = false;
    craftingNoMaps.mapEntry = false;
    POE_CHECK(!AllowsMapItemCrafting(craftingNoMaps));
    craftingNoMaps.mapEntry = true;
    POE_CHECK(AllowsMapItemCrafting(craftingNoMaps));
    craftingNoMaps.mapDrops = true;
    craftingNoMaps.mapEntry = false;
    POE_CHECK(AllowsMapItemCrafting(craftingNoMaps));  // 지도 드롭만 켜도 허용
    auto mapsNoCrafting = ContentFeaturesFor(0);
    mapsNoCrafting.crafting = false;
    POE_CHECK(!AllowsMapItemCrafting(mapsNoCrafting));
    static_assert(AllowsGearCommand(ContentFeaturesFor(1), "gearEquipGen1Charm"));
    static_assert(AllowsGearCommand(ContentFeaturesFor(1), "gearIdentifyToken"));
}

POE_TEST("ItemData: accepts generation-1 v4 metadata and leaves contents to Gen1ItemPack")
{
    ItemData items;
    std::string error;
    POE_CHECK(items.LoadFromFile(kGen1Items, &error));
    POE_CHECK(items.IsLoaded() && !items.HasItemContent() && items.Generation() == 1);
    POE_CHECK(items.AllAffixes().empty() && items.AllCurrencies().empty() && items.AllUniques().empty());

    for (const auto* invalid : {
             R"({"meta":{"schema":"skyrimpoe.items","schemaVersion":3,"game":"poe2","contentGeneration":1}})",
             R"({"meta":{"schema":"skyrimpoe.items","schemaVersion":2,"game":"poe2","contentGeneration":1}})",
             R"({"meta":{"schema":"skyrimpoe.items","schemaVersion":4.0,"game":"poe2","contentGeneration":1}})",
             R"({"meta":{"schema":"skyrimpoe.items","schemaVersion":4,"game":"poe1","contentGeneration":1}})",
         }) {
        ItemData other;
        error.clear();
        POE_CHECK(!other.LoadFromJsonString(invalid, &error));
        POE_CHECK(error.find("세대 1 items.json") != std::string::npos);
        POE_CHECK(!other.IsLoaded());
    }

    // 세대 0 팩은 그대로 아이템 내용이 있다.
    ItemData legacy;
    POE_CHECK(legacy.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen0" / "items.json", &error));
    POE_CHECK(legacy.IsLoaded() && legacy.HasItemContent() && legacy.Generation() == 0);
}

POE_TEST("CharmSystem: disabled charms neither trigger, recharge nor grant bonuses")
{
    CharmSystem charms;
    std::array<CharmSlotState, kMaxCharmSlots> slots{};
    slots[0] = CharmSlotState{ true, CharmKind::Ruby, 20.0 };
    slots[1] = CharmSlotState{ true, CharmKind::Bastion, 40.0 };
    charms.SetSlots(slots, 2);
    POE_CHECK(charms.TryTriggerOnIncomingDamage(DamageType::Fire, true));  // 세대 0: 켜진 루비
    {
        auto features = ActiveContentFeatures();
        features.charms = false;
        const ScopedContentFeaturesForTest disabled(features);
        POE_CHECK(!charms.TryTriggerOnLowLife(0.1, true));
        POE_CHECK(!charms.TryTriggerOnAilment(AilmentKind::Freeze, true));
        charms.OnKillRecharge(MonsterRarity::Rare, true, false);
        POE_CHECK_NEAR(charms.Slots()[0].charges, 0.0, 1e-9);  // 발동으로 쓴 20이 충전되지 않음
        POE_CHECK_NEAR(charms.Slots()[1].charges, 40.0, 1e-9);
        const auto bonuses = charms.ComputeActiveBonuses();  // 이미 켜진 루비도 효과 없음
        POE_CHECK_NEAR(bonuses.fireResist, 0.0, 1e-9);
        POE_CHECK_NEAR(bonuses.maxFireResist, 0.0, 1e-9);
    }
    POE_CHECK_NEAR(charms.ComputeActiveBonuses().fireResist, 25.0, 1e-9);
}

POE_TEST("StatEngine: dual-wield block follows the input generation while both weapons stay active")
{
    DataPack pack;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen0" / "core.json"));
    const Config config;
    Layer1Input l1;
    l1.exileLevel = 10;
    l1.className = "Scion";
    for (const auto slot : { EquipSlot::MainHand, EquipSlot::OffHand }) {
        auto& weapon = l1.equippedGear[static_cast<std::size_t>(slot)];
        weapon.occupied = true;
        weapon.isWeapon = true;
    }

    const auto blockFor = [&](std::uint32_t generation) {
        const ScopedGeneration oppositePackage(generation == 0 ? 1 : 0);
        l1.gemGeneration = generation;
        StatEngine engine;
        engine.SetLayer1(l1);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto snapshot = engine.GetSnapshot();
        POE_CHECK(snapshot->gearSlotActive[static_cast<std::size_t>(EquipSlot::MainHand)]);
        POE_CHECK(snapshot->gearSlotActive[static_cast<std::size_t>(EquipSlot::OffHand)]);
        return snapshot->attackBlockChance;
    };
    POE_CHECK_NEAR(blockFor(0), 20.0, 1e-9);
    POE_CHECK_NEAR(blockFor(1), 0.0, 1e-9);
}

POE_TEST("StatEngine: generation 1 applies Layer2 charm resists, immunities and item rarity")
{
    const auto& pack = Gen1CorePack();
    const auto input = Gen1AttackInput();
    const Config config;
    StatEngine engine;
    engine.SetLayer1(input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto baseline = engine.GetSnapshot();

    Layer2Input layer;
    auto& charm = layer.charmBonuses;
    charm.fireResist = 25;
    charm.coldResist = 25;
    charm.lightningResist = 25;
    charm.chaosResist = 18;
    charm.freezeImmune = true;
    charm.bleedImmune = true;
    charm.poisonImmune = true;
    charm.igniteImmune = true;
    charm.shockImmune = true;
    charm.cannotBeStunned = true;
    charm.ignoreSlows = true;
    charm.itemRarityPct = 15;
    engine.SetLayer2(layer);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto active = engine.GetSnapshot();
    POE_CHECK_NEAR(active->fireResist - baseline->fireResist, 25, 1e-9);
    POE_CHECK_NEAR(active->coldResist - baseline->coldResist, 25, 1e-9);
    POE_CHECK_NEAR(active->lightningResist - baseline->lightningResist, 25, 1e-9);
    POE_CHECK_NEAR(active->chaosResist - baseline->chaosResist, 18, 1e-9);
    POE_CHECK(active->cannotBeFrozen && active->bleedImmune && active->poisonImmune &&
              active->igniteImmune && active->shockImmune && active->cannotBeStunned && active->ignoreSlows);
    POE_CHECK_NEAR(active->itemRarityPct - baseline->itemRarityPct, 15, 1e-9);

    auto effective = *active;
    ApplyGen1CharmBonuses(effective, charm);
    POE_CHECK_NEAR(effective.itemRarityPct, active->itemRarityPct, 1e-9);
    ApplyGen1CharmBonuses(effective, {});
    POE_CHECK_NEAR(effective.fireResist, baseline->fireResist, 1e-9);
    POE_CHECK_NEAR(effective.itemRarityPct, baseline->itemRarityPct, 1e-9);
    POE_CHECK(!effective.cannotBeFrozen && !effective.bleedImmune && !effective.poisonImmune &&
              !effective.igniteImmune && !effective.shockImmune && !effective.cannotBeStunned && !effective.ignoreSlows);
}

POE_TEST("StatEngine: a generation-1 weapon attack uses the unarmed base until weapon data exists (decision 244)")
{
    const auto& pack = Gen1CorePack();
    const Config config;
    const auto l1 = Gen1AttackInput();
    const auto physicalFor = [&](bool withWeapon) {
        auto input = l1;
        auto& weapon = input.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
        weapon.occupied = withWeapon;
        weapon.isWeapon = withWeapon;  // 세대 1 장비 동기화처럼 수치는 0, 장착 사실만 있음
        weapon.baseWeaponAttackRate = 0;
        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        return engine.GetSnapshot()->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Physical)].Average();
    };
    const auto unarmed = physicalFor(false);
    POE_CHECK(unarmed > 0.0);
    POE_CHECK_NEAR(physicalFor(true), unarmed, 1e-9);
}

POE_TEST("CharmSystem: gate stats count trigger entries, trigger rejections, and recharge rejections (decision 259)")
{
    CharmSystem charms;
    std::array<CharmSlotState, kMaxCharmSlots> slots{};
    slots[0] = CharmSlotState{ true, CharmKind::Ruby, 40.0 };
    slots[1] = CharmSlotState{ true, CharmKind::Purifying, 40.0 };
    slots[2] = CharmSlotState{ true, CharmKind::Bastion, 40.0 };
    charms.SetSlots(slots, 3);

    const auto s0 = charms.GetGateStatsForTest();
    POE_CHECK(s0.triggerEntries == 0 && s0.triggerGateRejections == 0 && s0.rechargeGateRejections == 0);

    // 세대 0: 입구 카운터 증가, 게이트 거절 0.
    POE_CHECK(charms.TryTriggerOnIncomingDamage(DamageType::Fire, true));
    charms.OnKillRecharge(MonsterRarity::Normal, false, false);
    const auto s1 = charms.GetGateStatsForTest();
    POE_CHECK(s1.triggerEntries == 1 && s1.triggerGateRejections == 0 && s1.rechargeGateRejections == 0);

    // 참 기능을 끄면 세 TryTriggerOn* 입구와 게이트 거절, 처치 충전 거절 모두 증가.
    {
        auto features = ActiveContentFeatures();
        features.charms = false;
        const ScopedContentFeaturesForTest disabled(features);
        POE_CHECK(!charms.TryTriggerOnIncomingDamage(DamageType::Fire, true));
        POE_CHECK(!charms.TryTriggerOnAilment(AilmentKind::Freeze, true));
        POE_CHECK(!charms.TryTriggerOnLowLife(0.2, true));
        charms.OnKillRecharge(MonsterRarity::Rare, true, false);
        const auto s2 = charms.GetGateStatsForTest();
        POE_CHECK(s2.triggerEntries == 4 && s2.triggerGateRejections == 3 && s2.rechargeGateRejections == 1);
    }

    // 열린 칸이 0이면 입구 카운터도 늘지 않는다.
    charms.SetUnlockedSlots(0);
    POE_CHECK(!charms.TryTriggerOnLowLife(0.1, true));
    POE_CHECK(charms.GetGateStatsForTest().triggerEntries == 4);
}

POE_TEST("EquipmentSync/StatEngine/ItemFormatter: generation-1 zeroed weapon keeps 0.00 attack rate and no dual-wield speed bonus")
{
    const auto& pack = Gen1CorePack();
    ItemData emptyItems;
    std::string err;
    POE_CHECK(emptyItems.LoadFromFile(kGen1Items, &err));
    const Config config;

    const auto base = Gen1AttackInput();

    // 세대 1 장비 동기화(EquipmentSync::BuildSlotInput)가 만드는 0화 무기 입력.
    EquippedSlotInput gen1Weapon;
    gen1Weapon.occupied = true;
    gen1Weapon.isWeapon = true;
    gen1Weapon.baseWeaponPhysMin = 0.0;
    gen1Weapon.baseWeaponPhysMax = 0.0;
    gen1Weapon.baseWeaponCritChancePct = 0.0;
    gen1Weapon.baseWeaponAttackRate = 0.0;

    // ItemFormatter: baseWeaponAttackRate=0일 때 0.1로 올리지 않고 0으로 표시(FormatNumber는 소수 끝 0 생략).
    const auto card = ItemFormatter::FormatItem(nullptr, "Iron Sword", EquipSlot::MainHand, gen1Weapon, true, emptyItems);
    bool sawZeroAps = false;
    bool sawClampedAps = false;
    for (const auto& line : card.baseStatLines) {
        if (line.ends_with("초당 공격: 0")) sawZeroAps = true;
        if (line.find("초당 공격: 0.1") != std::string::npos) sawClampedAps = true;
    }
    POE_CHECK(sawZeroAps && !sawClampedAps);

    // 세대 1에서는 쌍수·한손·맨손 모두 공격 속도 배율과 기본 피해가 같다(쌍수 ×1.10 없음).
    const auto runSnap = [&](bool mainW, bool offW) {
        auto input = base;
        if (mainW) input.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)] = gen1Weapon;
        if (offW) input.equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)] = gen1Weapon;
        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        return engine.GetSnapshot();
    };
    const auto unarmed = runSnap(false, false);
    const auto oneHand = runSnap(true, false);
    const auto dual = runSnap(true, true);
    POE_CHECK_NEAR(oneHand->slotStats[0].attackSpeedMult, unarmed->slotStats[0].attackSpeedMult, 1e-9);
    POE_CHECK_NEAR(dual->slotStats[0].attackSpeedMult, unarmed->slotStats[0].attackSpeedMult, 1e-9);
    const auto physical = static_cast<std::size_t>(DamageType::Physical);
    const auto unarmedDamage = unarmed->slotStats[0].baseHitDamage.byType[physical].Average();
    POE_CHECK_NEAR(oneHand->slotStats[0].baseHitDamage.byType[physical].Average(), unarmedDamage, 1e-9);
    POE_CHECK_NEAR(dual->slotStats[0].baseHitDamage.byType[physical].Average(), unarmedDamage, 1e-9);
    POE_CHECK_NEAR(dual->attackBlockChance, 0.0, 1e-9);
}

POE_TEST("StatEngine: disabling equipment stats removes all local weapon values from the attack")
{
    auto input = Gen1AttackInput();
    input.passives.addedAttackFireMin = 3.0;
    input.passives.addedAttackFireMax = 6.0;
    constexpr auto main = static_cast<std::size_t>(EquipSlot::MainHand);
    const auto compute = [&](ContentFeatures features) {
        StatEngine engine(features);
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(Gen1CorePack(), Config{}));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->gearSlotActive[main] == input.equippedGear[main].occupied);
        return snap->slotStats[0];
    };

    auto features = ContentFeaturesFor(input.gemGeneration);
    const auto unarmed = compute(features);
    auto& weapon = input.equippedGear[main];
    weapon.occupied = true;
    weapon.isWeapon = true;
    weapon.baseWeaponPhysMin = 60.0;
    weapon.baseWeaponPhysMax = 100.0;
    weapon.baseWeaponCritChancePct = 12.0;
    weapon.baseWeaponAttackRate = 1.5;
    weapon.stats.localFlatFireMin = 10.0;
    weapon.stats.localFlatFireMax = 20.0;
    weapon.stats.localFlatColdMin = 12.0;
    weapon.stats.localFlatColdMax = 22.0;
    weapon.stats.localFlatLightningMin = 14.0;
    weapon.stats.localFlatLightningMax = 24.0;
    weapon.stats.localFlatChaosMin = 16.0;
    weapon.stats.localFlatChaosMax = 26.0;
    weapon.stats.localIncAttackSpeedPct = 30.0;
    input.gen1WeaponLocal[main].critDamageBonusPct = 25.0;
    const auto enabled = compute(features);

    features.equipmentStats = false;
    const auto disabled = compute(features);
    POE_CHECK(enabled.baseCritChancePct > unarmed.baseCritChancePct);
    POE_CHECK(enabled.critMultiplierPct > unarmed.critMultiplierPct);
    POE_CHECK(enabled.attackSpeedMult > unarmed.attackSpeedMult);
    POE_CHECK_NEAR(disabled.baseCritChancePct, unarmed.baseCritChancePct, 1e-9);
    POE_CHECK_NEAR(disabled.critMultiplierPct, unarmed.critMultiplierPct, 1e-9);
    POE_CHECK_NEAR(disabled.attackSpeedMult, unarmed.attackSpeedMult, 1e-9);
    for (std::size_t i = 0; i < unarmed.baseHitDamage.byType.size(); ++i) {
        POE_CHECK(enabled.baseHitDamage.byType[i].min > unarmed.baseHitDamage.byType[i].min);
        POE_CHECK(enabled.baseHitDamage.byType[i].max > unarmed.baseHitDamage.byType[i].max);
        POE_CHECK_NEAR(disabled.baseHitDamage.byType[i].min, unarmed.baseHitDamage.byType[i].min, 1e-9);
        POE_CHECK_NEAR(disabled.baseHitDamage.byType[i].max, unarmed.baseHitDamage.byType[i].max, 1e-9);
    }
}

POE_TEST("StatEngine: a generation-one two-handed weapon classification prevents dual-wield passives")
{
    auto input = Gen1AttackInput();
    input.passives.dualWieldAttackSpeedIncPct = 25.0;
    auto& mainHand = input.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
    auto& offHand = input.equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)];
    mainHand.occupied = mainHand.isWeapon = true;
    offHand.occupied = offHand.isWeapon = true;

    const auto speedFor = [&](bool mainTwoHanded, bool offTwoHanded) {
        mainHand.isTwoHanded = mainTwoHanded;
        offHand.isTwoHanded = offTwoHanded;
        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(Gen1CorePack(), Config{}));
        return engine.GetSnapshot()->slotStats[0].attackSpeedMult;
    };
    const auto mainStaff = speedFor(true, false);
    POE_CHECK(mainStaff > 0.0);
    POE_CHECK_NEAR(speedFor(false, true), mainStaff, 1e-9);
    POE_CHECK_NEAR(speedFor(false, false), mainStaff * 1.25, 1e-9);
}
