#include "test_harness.h"

#include "core/ContentFeatures.h"
#include "core/Gen1Charms.h"

#include <array>
#include <filesystem>
#include <iterator>
#include <limits>

using namespace SkyrimPoE::Core;

namespace
{
    using CharmSlot = Gen1GearRecord::CharmSlot;

    const Gen1ItemPack& CharmPack()
    {
        static const auto pack = [] {
            Gen1ItemPack loaded;
            std::string error;
            if (!loaded.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/items.json", &error)) {
                throw std::runtime_error(error);
            }
            return loaded;
        }();
        return pack;
    }

    // 이 작업의 기준 스냅숏에는 세대 0 설치에서만 charms 플래그가 켜져 있다.
    struct ScopedGeneration
    {
        explicit ScopedGeneration(std::uint32_t generation) { SetActiveContentGeneration(generation); }
        ~ScopedGeneration() { SetActiveContentGeneration(0); }
    };
}

POE_TEST("P5 charms: equip starts empty and kill recharge respects each cap")
{
    const ScopedGeneration generation(0);
    Gen1CharmSystem charms(&CharmPack());
    charms.SetUnlockedSlots(2);
    POE_CHECK(!charms.EquipCharm(2, "charm.Ruby"));
    POE_CHECK(!charms.EquipCharm(0, "charm.Unknown"));
    POE_CHECK(charms.EquipCharm(0, "charm.Thawing"));
    POE_CHECK(charms.EquipCharm(1, "charm.Golden"));
    auto slots = charms.SlotViews();
    POE_CHECK(slots[0].charges == 0.0 && slots[0].chargesMax == 40);
    POE_CHECK(slots[1].charges == 0.0 && slots[1].chargesMax == 80);

    charms.OnKillRecharge(MonsterRarity::Normal, false, false);
    POE_CHECK(charms.SlotViews()[0].charges == 2.0);
    charms.OnKillRecharge(MonsterRarity::Magic, false, false);
    POE_CHECK(charms.SlotViews()[0].charges == 6.0);
    charms.OnKillRecharge(MonsterRarity::Rare, false, false);
    POE_CHECK(charms.SlotViews()[0].charges == 14.0);
    charms.OnKillRecharge(MonsterRarity::Normal, true, false);
    POE_CHECK(charms.SlotViews()[0].charges == 29.0);
    charms.OnKillRecharge(MonsterRarity::Magic, false, true);
    slots = charms.SlotViews();
    POE_CHECK(slots[0].charges == 40.0 && slots[1].charges == 44.0);
    for (int i = 0; i < 3; ++i) {
        charms.OnKillRecharge(MonsterRarity::Rare, true, true);
    }
    slots = charms.SlotViews();
    POE_CHECK(slots[0].charges == 40.0 && slots[1].charges == 80.0);
    POE_CHECK(charms.EquipCharm(0, "charm.Thawing"));
    POE_CHECK(charms.SlotViews()[0].charges == 0.0);
}

POE_TEST("P5 charms: trigger consumes once, tracks duration and can fire again after expiry")
{
    const ScopedGeneration generation(0);
    Gen1CharmSystem charms(&CharmPack());
    const std::array low{ CharmSlot{ 0, "charm.Ruby", 19.75 } };
    charms.SetSlots(low, 1);
    POE_CHECK(!charms.TryTrigger(Gen1CharmTrigger::FireHit));
    POE_CHECK(charms.Slots()[0].charges == 19.75);
    POE_CHECK(charms.ComputeActiveBonuses().activeGen1CharmIds.empty());

    const std::array full{ CharmSlot{ 0, "charm.Ruby", 40.0 } };
    charms.SetSlots(full, 1);
    POE_CHECK(charms.TryTrigger(Gen1CharmTrigger::FireHit));
    const auto view = charms.SlotViews()[0];
    POE_CHECK(view.charmId == "charm.Ruby" && view.charges == 20.0 && view.remainingSec == 4.0);
    POE_CHECK(!charms.TryTrigger(Gen1CharmTrigger::FireHit));
    POE_CHECK(charms.SlotViews()[0].charges == 20.0);

    POE_CHECK(!charms.Tick(10.0, true));
    POE_CHECK(!charms.Tick(std::numeric_limits<double>::quiet_NaN(), false));
    POE_CHECK(!charms.Tick(-1.0, false));
    POE_CHECK(charms.SlotViews()[0].remainingSec == 4.0);
    POE_CHECK(!charms.Tick(1.5, false));
    POE_CHECK(charms.SlotViews()[0].remainingSec == 2.5);
    POE_CHECK(charms.Tick(2.5, false));
    POE_CHECK(charms.ComputeActiveBonuses().fireResist == 0.0);
    POE_CHECK(charms.SlotViews()[0].remainingSec == 0.0);
    POE_CHECK(!charms.Tick(1.0, false));
    POE_CHECK(charms.TryTrigger(Gen1CharmTrigger::FireHit));
    POE_CHECK(charms.SlotViews()[0].charges == 0.0);
}

POE_TEST("P5 charms: duplicate charms use the first charged open slot in slot order")
{
    const ScopedGeneration generation(0);
    Gen1CharmSystem charms(&CharmPack());
    const std::array slots{ CharmSlot{ 1, "charm.Ruby", 40.0 }, CharmSlot{ 0, "charm.Ruby", 20.0 } };
    charms.SetSlots(slots, 2);
    POE_CHECK(charms.TryTrigger(Gen1CharmTrigger::FireHit));
    auto views = charms.SlotViews();
    POE_CHECK(views[0].charges == 0.0 && views[1].charges == 40.0);
    POE_CHECK(views[0].remainingSec == 4.0 && views[1].remainingSec == 4.0);
    POE_CHECK((charms.ActiveEffects() == std::vector{ Gen1CharmSystem::ActiveEffect{ "charm.Ruby", 25.0, 4.0 } }));
    POE_CHECK(!charms.TryTrigger(Gen1CharmTrigger::FireHit));
    POE_CHECK(charms.SlotViews()[1].charges == 40.0);
    POE_CHECK(charms.Tick(4.0, false));
    POE_CHECK(charms.TryTrigger(Gen1CharmTrigger::FireHit));
    views = charms.SlotViews();
    POE_CHECK(views[0].charges == 0.0 && views[1].charges == 20.0);
}

POE_TEST("P5 charms: locked slots keep their saved charges until unlocked")
{
    const ScopedGeneration generation(0);
    Gen1CharmSystem charms(&CharmPack());
    const std::array slots{ CharmSlot{ 2, "charm.Stone", 20.0 } };
    charms.SetSlots(slots, 1);
    POE_CHECK(!charms.TryTrigger(Gen1CharmTrigger::Stun));
    charms.OnKillRecharge(MonsterRarity::Normal, false, false);
    auto views = charms.SlotViews();
    POE_CHECK(views[0].unlocked && !views[1].unlocked && !views[2].unlocked);
    POE_CHECK(views[2].charmId == "charm.Stone" && views[2].charges == 20.0);

    charms.SetUnlockedSlots(4);
    POE_CHECK(charms.SlotViews()[2].unlocked);
    POE_CHECK(!charms.EquipCharm(3, "charm.Stone"));
    charms.OnKillRecharge(MonsterRarity::Normal, false, false);
    POE_CHECK(charms.TryTrigger(Gen1CharmTrigger::Stun));
    POE_CHECK(charms.SlotViews()[2].charges == 2.0);
}

POE_TEST("P5 charms: all twelve PoE2 triggers apply their own pack effects")
{
    const ScopedGeneration generation(0);
    const auto& pack = CharmPack();
    struct ExpectedEffect
    {
        const char* id;
        Gen1CharmTrigger trigger;
        bool CharmActiveBonuses::*flag = nullptr;
        double CharmActiveBonuses::*stat = nullptr;
        double value = 0.0;
    };
    constexpr ExpectedEffect expected[]{
        { "charm.Thawing", Gen1CharmTrigger::Freeze, &CharmActiveBonuses::freezeImmune },
        { "charm.Staunching", Gen1CharmTrigger::Bleed, &CharmActiveBonuses::bleedImmune },
        { "charm.Antidote", Gen1CharmTrigger::Poison, &CharmActiveBonuses::poisonImmune },
        { "charm.Dousing", Gen1CharmTrigger::Ignite, &CharmActiveBonuses::igniteImmune },
        { "charm.Grounding", Gen1CharmTrigger::Shock, &CharmActiveBonuses::shockImmune },
        { "charm.Stone", Gen1CharmTrigger::Stun, &CharmActiveBonuses::cannotBeStunned },
        { "charm.Silver", Gen1CharmTrigger::Slow, &CharmActiveBonuses::ignoreSlows },
        { "charm.Ruby", Gen1CharmTrigger::FireHit, nullptr, &CharmActiveBonuses::fireResist, 25.0 },
        { "charm.Sapphire", Gen1CharmTrigger::ColdHit, nullptr, &CharmActiveBonuses::coldResist, 25.0 },
        { "charm.Topaz", Gen1CharmTrigger::LightningHit, nullptr, &CharmActiveBonuses::lightningResist, 25.0 },
        { "charm.Amethyst", Gen1CharmTrigger::ChaosHit, nullptr, &CharmActiveBonuses::chaosResist, 18.0 },
        { "charm.Golden", Gen1CharmTrigger::RareOrUniqueKill, nullptr, &CharmActiveBonuses::itemRarityPct, 15.0 },
    };
    POE_CHECK(pack.Charms().size() == std::size(expected));

    Gen1CharmSystem charms(&pack);
    for (const auto& effect : expected) {
        const auto* definition = pack.FindCharm(effect.id);
        POE_CHECK(definition);
        const std::array slots{ CharmSlot{ 0, effect.id, static_cast<double>(definition->chargesMax) } };
        charms.SetSlots(slots, 1);
        POE_CHECK(charms.TryTrigger(effect.trigger));
        const auto view = charms.SlotViews()[0];
        POE_CHECK(view.charges == definition->chargesMax - definition->chargesUsed);
        POE_CHECK(view.remainingSec == definition->durationSec);

        const auto bonuses = charms.ComputeActiveBonuses();
        POE_CHECK(bonuses.activeGen1CharmIds.size() == 1 && bonuses.activeGen1CharmIds[0] == effect.id);
        POE_CHECK(bonuses.activeMask == 0);
        for (const auto& candidate : expected) {
            if (candidate.flag) {
                POE_CHECK(bonuses.*(candidate.flag) == (&candidate == &effect));
            }
            if (candidate.stat) {
                const double value = &candidate == &effect ? effect.value : 0.0;
                POE_CHECK(bonuses.*(candidate.stat) == value);
            }
        }
        POE_CHECK(charms.Tick(definition->durationSec, false));
    }
}

POE_TEST("P5 charms: the charms gate rejects trigger and recharge and hides active bonuses")
{
    const ScopedGeneration generation(1);
    Gen1CharmSystem charms(&CharmPack());
    const std::array slots{ CharmSlot{ 0, "charm.Ruby", 40.0 }, CharmSlot{ 1, "charm.Stone", 20.0 } };
    charms.SetSlots(slots, 2);
    POE_CHECK(charms.TryTrigger(Gen1CharmTrigger::FireHit));
    POE_CHECK(charms.ComputeActiveBonuses().fireResist == 25.0);
    {
        auto features = ActiveContentFeatures();
        features.charms = false;
        const ScopedContentFeaturesForTest disabled(features);
        POE_CHECK(!ActiveContentFeatures().charms);
        POE_CHECK(!charms.TryTrigger(Gen1CharmTrigger::Stun));
        charms.OnKillRecharge(MonsterRarity::Rare, true, false);
        const auto views = charms.SlotViews();
        POE_CHECK(views[0].charges == 20.0 && views[1].charges == 20.0);
        const auto bonuses = charms.ComputeActiveBonuses();
        POE_CHECK(bonuses.activeGen1CharmIds.empty());
        POE_CHECK(bonuses.fireResist == 0.0 && !bonuses.cannotBeStunned);
        const auto stats = charms.GetGateStatsForTest();
        POE_CHECK(stats.triggerEntries == 2 && stats.triggerGateRejections == 1 && stats.rechargeGateRejections == 1);
    }
    POE_CHECK(charms.ComputeActiveBonuses().fireResist == 25.0);
    charms.SetUnlockedSlots(0);
    POE_CHECK(!charms.TryTrigger(Gen1CharmTrigger::Stun));
    POE_CHECK(charms.GetGateStatsForTest().triggerEntries == 2);
}

POE_TEST("P5 charms: GEAR slots round-trip with their indices, identities and fractional charges")
{
    const ScopedGeneration generation(0);
    const std::vector<CharmSlot> slots{
        { 0, "charm.Ruby", 3.75 }, { 1, "charm.Former", 7.25 }, { 2, "charm.Golden", 41.5 },
    };
    Gen1GearRecord gear;
    gear.charms = slots;
    std::vector<std::uint8_t> bytes;
    POE_CHECK(WriteGen1GearRecord(gear, bytes));

    Gen1GearRecord restored;
    POE_CHECK(ReadGen1GearRecord(bytes, restored));
    Gen1CharmSystem charms(&CharmPack());
    charms.SetSlots(restored.charms, 2);
    POE_CHECK(charms.Slots() == slots);
    charms.OnKillRecharge(MonsterRarity::Normal, false, false);
    const auto views = charms.SlotViews();
    POE_CHECK(views[0].charges == 5.75);
    POE_CHECK(views[1].charges == 7.25 && views[1].chargesMax == 0);
    POE_CHECK(views[2].charges == 41.5 && !views[2].unlocked);
    POE_CHECK(charms.UnequipCharm(2));
    POE_CHECK(!charms.UnequipCharm(2));
}

POE_TEST("P5 charms: equipment changes preserve active buffs and revert clears slots and timers")
{
    const ScopedGeneration generation(0);
    Gen1CharmSystem charms(&CharmPack());
    const std::array slots{ CharmSlot{ 0, "charm.Ruby", 40.0 }, CharmSlot{ 1, "charm.Stone", 40.0 } };
    charms.SetSlots(slots, 2);
    POE_CHECK(charms.TryTrigger(Gen1CharmTrigger::FireHit));
    POE_CHECK(charms.TryTrigger(Gen1CharmTrigger::Stun));
    POE_CHECK(charms.UnequipCharm(0));
    // 화면에 보일 효과는 칸에서 뺀 호신부도 담고, 수치는 실제로 걸린 만큼이며 시간은 느려진 만큼 길다
    PassiveStatTotals passives;
    passives.charmEffectIncPct = 20.0;
    passives.buffExpirySlowerPct = 50.0;
    charms.SetPassives(passives);
    const auto effects = charms.ActiveEffects();
    POE_CHECK(effects.size() == 2 && effects[0].charmId == "charm.Ruby" && effects[0].value == charms.ComputeActiveBonuses().fireResist);
    POE_CHECK(effects[0].value == 30.0 && effects[0].remainingSec == 8.0);
    charms.SetPassives({});
    const auto active = charms.ComputeActiveBonuses();
    POE_CHECK(active.activeGen1CharmIds.size() == 2 && active.fireResist == 25.0 && active.cannotBeStunned);
    POE_CHECK(charms.Tick(3.0, false));
    const auto afterExpiry = charms.ComputeActiveBonuses();
    POE_CHECK(afterExpiry.activeGen1CharmIds.size() == 1 && afterExpiry.fireResist == 25.0 && !afterExpiry.cannotBeStunned);

    charms.ResetOnRevert();
    POE_CHECK(charms.Slots().empty());
    POE_CHECK(!charms.SlotViews()[0].unlocked);
    POE_CHECK(charms.ComputeActiveBonuses().activeGen1CharmIds.empty());
    POE_CHECK(!charms.Tick(1.0, false));
}
