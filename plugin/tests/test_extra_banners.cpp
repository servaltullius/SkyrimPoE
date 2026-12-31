#include "test_harness.h"

#include "core/Config.h"
#include "core/DamageConversion.h"
#include "core/InputAssignment.h"
#include "core/PeriodicGlory.h"
#include "core/PowerSkills.h"
#include "core/StatEngine.h"

#include <memory>

using namespace SkyrimPoE::Core;

POE_TEST("Banner clocks leave and re-enter separately and distinguish natural expiry from cancellation")
{
    using Result = BannerClock::Result;
    BannerClock war{ 10 }, defiance{ 10 }, dread{ 10 };
    POE_CHECK(war.Advance(1, true, true, 2) == Result::Active && war.inside && war.linger == 2);
    POE_CHECK(defiance.Advance(2, true, false, 2) == Result::Active && !defiance.inside && defiance.linger == 0);
    POE_CHECK(dread.Advance(2, true, true, 2) == Result::Active && dread.inside);
    POE_CHECK(war.Advance(1, true, false, 2) == Result::Active && !war.inside && war.linger == 1);
    POE_CHECK(war.Advance(1, true, true, 2) == Result::Active && war.linger == 2);
    POE_CHECK(war.Advance(2, true, false, 2) == Result::Active && war.linger == 0);
    POE_CHECK(dread.Advance(8, false, true, 2) == Result::Cancelled);
    POE_CHECK(dread.linger == 0 && !dread.inside && dread.remaining == 0);
    POE_CHECK(defiance.Advance(8, true, true, 2) == Result::Expired);
    POE_CHECK(defiance.Advance(1, true, true, 2) == Result::Cancelled);
    POE_CHECK(war.remaining == 5 && war.elapsed == 5);
}

POE_TEST("Each banner has an independent enemy interval, spending balance and expiry refund")
{
    auto stats = std::make_unique<StatSnapshot>();
    auto& p = stats->passiveAilments;
    p.choiceRules = true;
    p.allies.bannerRefundPct = 30;
    for (std::size_t i = 0; i < kBannerIds.size(); ++i) {
        auto& slot = stats->slotStats[i];
        slot.gemId = kBannerIds[i];
        slot.gemInstanceId = i + 1;
        slot.gloryCost = 100;
        slot.auraActive = true;
    }
    PeriodicGlory pool;
    for (unsigned i = 1; i <= 3; ++i) {
        POE_CHECK(pool.Gain(*stats, i, 50, 777) == 1);
        POE_CHECK(pool.Gain(*stats, i, 50, 777) == 0);
        POE_CHECK(!pool.TrySpend(*stats, i));
    }
    pool.Advance(*stats, 0.5);
    for (unsigned i = 1; i <= 3; ++i) {
        POE_CHECK(pool.Gain(*stats, i, 50, 777) == 1);
        POE_CHECK(pool.TrySpend(*stats, i));
        pool.SetActive(*stats, i, true, true);
    }
    POE_CHECK(pool.Gain(*stats, 0, 7) == 3);
    pool.SetActive(*stats, 2, false, true);
    pool.RefundBanner(*stats, 2, 100);
    POE_CHECK(pool.Current(1) == 7 && pool.Current(2) == 37 && pool.Current(3) == 7);
    stats->slotStats[2].gloryCost = 0;
    pool.RefundBanner(*stats, 3, 100);
    POE_CHECK(pool.Current(3) == 0 && pool.Current(1) == 7);
}

POE_TEST("Allied banner armour uses aura magnitude once and does not inherit the player's local coverage")
{
    BannerBuff ally{};
    const BannerBuff defiance{ .armourEvasionMorePct = 30, .movementIncPct = 30 };
    ally.Include(BannerBuff{ .attackDamageMorePct = 25 });
    ally.Include(BannerBuff{ .maximumElementalResistancePct = 4 });
    POE_CHECK(ally.Defences(1.25) == 1);
    ally.Include(defiance);
    ally.Include(defiance);
    POE_CHECK_NEAR(ally.Defences(1.25), 1.375, 1e-12);
    POE_CHECK_NEAR(ally.Defences(1), 1.30, 1e-12);
    POE_CHECK(ally.Defences(-1) == 1);
    POE_CHECK_NEAR(ally.Movement(1.25), 1.375, 1e-12);
    POE_CHECK(ally.Movement(-1) == 1 && BannerBuff{}.Movement(1) == 1);
    PassiveStatTotals p{};
    p.auraMagnitudeIncPct = 10;
    p.bannerAuraMagnitudeIncPct = 15;
    POE_CHECK_NEAR(BannerDamageFactor(ally, p), 1.3125, 1e-12);
    POE_CHECK_NEAR(ally.Movement(BannerEffect(p)), 1.375, 1e-12);
}

void CheckDevExtraBanners(const SkyrimPoE::Core::DataPack& pack)
{
    POE_CHECK(!BannerIndex("gem.OtherBanner"));
    POE_CHECK(!ReadBannerSkill(pack, "gem.Shroud", 1));
    auto input = std::make_unique<Layer1Input>();
    input->gemGeneration = 1;
    input->exileLevel = 80;
    input->passives.poe2 = true;
    input->passives.choiceRules = true;
    input->passives.flatSpirit = 100;
    input->armour = 100;
    input->evasion = 100;
    input->activeAuraMask = 7;
    auto assignments = MakeEmptyInputAssignments();
    SkillBuffs buffs;
    for (std::size_t i = 0; i < kBannerIds.size(); ++i) {
        const auto id = kBannerIds[i];
        POE_CHECK(BannerIndex(id) == i);
        POE_CHECK(PowerKindOf(id) == PowerKind::Banner);
        POE_CHECK(!PowerCostsMana(PowerKindOf(id)));
        POE_CHECK(!ReadBannerSkill(pack, id, 0) && !ReadBannerSkill(pack, id, 21));
        const auto low = ReadBannerSkill(pack, id, 1);
        const auto high = ReadBannerSkill(pack, id, 20, {}, 20);
        POE_CHECK(low && high);
        POE_CHECK(low->radiusPoe == 45 && high->radiusPoe == 61 && low->durationSec == 10 && high->durationSec == 10);
        POE_CHECK(low->gloryCost == 100 && low->gloryPerPower == 1 && low->uniqueGloryMult == 0.5);
        POE_CHECK(low->buff == high->buff);
        if (i == 0) {
            const auto previous = ReadBannerSkill(pack, 1);
            POE_CHECK(previous && previous->buff == low->buff);
            POE_CHECK(low->buff == (BannerBuff{ .attackDamageMorePct = 25, .accuracyIncPct = 50, .attackSpeedIncPct = 25 }));
        } else if (i == 1) {
            POE_CHECK(low->buff == (BannerBuff{ .armourEvasionMorePct = 30, .movementIncPct = 30 }));
        } else {
            POE_CHECK(low->buff == (BannerBuff{ .ailmentThresholdMorePct = 60,
                .maximumElementalResistancePct = 4, .flaskChargesPerMinute = 30 }));
        }
        buffs.banner.Include(low->buff);
        const auto once = buffs;
        buffs.banner.Include(low->buff);
        POE_CHECK(once == buffs);
        input->slots[i] = { .occupied = true, .gem = { .instanceId = i + 1,
            .gemId = std::string(id), .level = 1, .quality = static_cast<std::uint8_t>(i == 0 ? 0 : 20) } };
        POE_CHECK(AssignInput(assignments, input->slots, SkillInputSlot::ShoutKey, i, {}, &pack).ok);
    }
    Config config;
    config.enforceGemRequirements = false;
    auto engine = std::make_unique<StatEngine>();
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    const auto base = engine->GetSnapshot();
    POE_CHECK(base->reservedSpirit == 84 && base->effectiveActiveAuraMask == 7);
    for (unsigned i = 0; i < 3; ++i) {
        POE_CHECK(base->slotStats[i].gloryCost == 100);
        POE_CHECK(base->slotStats[i].spiritCost == (i ? 27u : 30u));
    }
    engine->SetSkillBuffs(buffs);
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    const auto all = engine->GetSnapshot();
    POE_CHECK_NEAR(all->bannerDamageMult, 1.25, 1e-9);
    POE_CHECK_NEAR(all->spirit.bannerDefences, 1.3, 1e-9);
    POE_CHECK_NEAR(all->spirit.bannerAilmentThreshold, 1.6, 1e-9);
    for (auto element : { DamageType::Fire, DamageType::Cold, DamageType::Lightning }) {
        POE_CHECK(PlayerHitMeetsAilmentThreshold(6, 100, *base, element, 0));
        POE_CHECK(!PlayerHitMeetsAilmentThreshold(6, 100, *all, element, 0));
        POE_CHECK(PlayerHitMeetsAilmentThreshold(8, 100, *all, element, 0));
    }
    for (auto type : { DamageType::Physical, DamageType::Chaos })
        POE_CHECK(PlayerHitMeetsAilmentThreshold(6, 100, *all, type, 0));
    POE_CHECK(base->armour > 0 && base->evasion > 0);
    POE_CHECK_NEAR(all->armour, 1.30 * base->armour, 1e-6);
    POE_CHECK_NEAR(all->evasion, 1.30 * base->evasion, 1e-6);
    POE_CHECK_NEAR(all->incMovementSpeedPct - base->incMovementSpeedPct, 30, 1e-9);
    POE_CHECK_NEAR(all->maxFireResist - base->maxFireResist, 4, 1e-9);
    POE_CHECK_NEAR(all->maxColdResist - base->maxColdResist, 4, 1e-9);
    POE_CHECK_NEAR(all->maxLightningResist - base->maxLightningResist, 4, 1e-9);
    POE_CHECK_NEAR(all->maxChaosResist, base->maxChaosResist, 1e-9);
    input->passives.bannerAuraMagnitudeIncPct = 25;
    input->passives.maxFireResistBonus = 14;
    engine->SetLayer1(*input);
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    const auto boosted = engine->GetSnapshot();
    POE_CHECK_NEAR(boosted->bannerDamageMult, 1.3125, 1e-9);
    POE_CHECK_NEAR(boosted->spirit.bannerDefences, 1.375, 1e-9);
    POE_CHECK_NEAR(boosted->spirit.bannerAilmentThreshold, 1.75, 1e-9);
    POE_CHECK_NEAR(boosted->maxFireResist, 90, 1e-9);
    POE_CHECK_NEAR(boosted->maxColdResist - base->maxColdResist, 5, 1e-9);
    input->passives.bannerAuraMagnitudeIncPct = 0;
    input->passives.maxFireResistBonus = 0;
    input->activeAuraMask = 5;
    engine->SetLayer1(*input);
    engine->SetSkillBuffs({});
    POE_CHECK(engine->RebuildIfDirty(pack, config));
    const auto left = engine->GetSnapshot();
    POE_CHECK(left->reservedSpirit == 57 && !left->slotStats[1].gloryCost);
    POE_CHECK(left->slotStats[0].gloryCost == 100 && left->slotStats[2].gloryCost == 100);
    POE_CHECK_NEAR(left->bannerDamageMult, 1, 1e-9);
    POE_CHECK_NEAR(left->armour, base->armour, 1e-9);
    POE_CHECK_NEAR(left->maxFireResist, base->maxFireResist, 1e-9);
}
