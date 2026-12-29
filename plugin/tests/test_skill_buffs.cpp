#include "test_harness.h"
#include "core/AilmentSystem.h"
#include "core/Config.h"
#include "core/DamageConversion.h"
#include "core/DataPack.h"
#include "core/PowerSkills.h"
#include "core/RulesPack.h"
#include "core/ReachGeometry.h"
#include "core/SkillBuffs.h"
#include "core/StatEngine.h"

#include <cmath>
#include <functional>
#include <limits>
#include <memory>

using namespace SkyrimPoE::Core;

namespace
{
    bool Near(double a, double b, double tolerance = 1e-9) { return std::abs(a - b) <= tolerance; }

    std::shared_ptr<const StatSnapshot> Snapshot(const std::function<void(Layer1Input&)>& setup = {},
        const SkillBuffs& buffs = {})
    {
        static const auto pack = [] {
            auto loaded = std::make_unique<DataPack>();
            POE_CHECK(loaded->LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json"));
            return loaded;
        }();
        auto input = std::make_unique<Layer1Input>();
        input->gemGeneration = 1;
        input->exileLevel = 80;
        input->passives.poe2 = input->passives.choiceRules = true;
        if (setup) setup(*input);
        StatEngine engine;
        engine.SetLayer1(*input);
        engine.SetSkillBuffs(buffs);
        POE_CHECK(engine.RebuildIfDirty(*pack, Config{}));
        // 같은 값을 다시 넣으면 다시 계산하지 않는다.
        engine.SetSkillBuffs(buffs);
        POE_CHECK(!engine.RebuildIfDirty(*pack, Config{}));
        return engine.GetSnapshot();
    }
}

POE_TEST("Tailwind stacks to ten, ignores bad amounts and is lost all at once")
{
    Tailwind wind;
    wind.Gain(1);
    POE_CHECK(wind.Stacks() == 1);
    for (const double bad : { 0.0, -3.0, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity() }) wind.Gain(bad);
    POE_CHECK(wind.Stacks() == 1);
    for (int i = 0; i < 20; ++i) wind.Gain(1);
    POE_CHECK(wind.Stacks() == Tailwind::kMaximum);
    wind.Lose();
    POE_CHECK(wind.Stacks() == 0);
}

POE_TEST("Stealth counts once on entry and not again while enemies are still on alert")
{
    StealthEntry stealth;
    POE_CHECK(!stealth.Advance(false, 0.1));
    POE_CHECK(stealth.Advance(true, 0.1));
    POE_CHECK(!stealth.Advance(true, 60.0));   // 계속 숨어 있는 동안은 새로 들어간 것이 아니다
    POE_CHECK(!stealth.Advance(false, 0.1));
    POE_CHECK(stealth.Advance(true, 0.1));     // 경계가 끝난 뒤의 은신
    POE_CHECK(!stealth.Advance(false, 0.1));
    POE_CHECK(!stealth.Advance(true, 0.1));    // 곧바로 다시 앉은 것은 세지 않는다
    POE_CHECK(!stealth.Advance(true, StealthEntry::kRearmSeconds));
    POE_CHECK(!stealth.Advance(false, 0.1));
    POE_CHECK(stealth.Advance(true, 0.1));
}

POE_TEST("Marks hold one per enemy, drop the oldest past the limit and are consumed once")
{
    MarkState marks;
    marks.Apply(1, 8.0, 20, 1);
    marks.Apply(2, 8.0, 20, 1);
    POE_CHECK(marks.CritBonusPct(1) == 0 && marks.CritBonusPct(2) == 20 && marks.All().size() == 1);
    marks.Apply(1, 8.0, 20, 2);
    marks.Advance(5.0);
    marks.Apply(2, 8.0, 30, 2);                // 다시 걸면 시간과 값을 새로 쓴다
    POE_CHECK(marks.All().size() == 2 && marks.CritBonusPct(1) == 20 && marks.CritBonusPct(2) == 30);  // 저마다 제 값을 가진다
    marks.Advance(4.0);
    POE_CHECK(marks.CritBonusPct(1) == 0 && marks.CritBonusPct(2) == 30);
    POE_CHECK(marks.Consume(2) && !marks.Consume(2) && marks.All().empty() && marks.CritBonusPct(2) == 0);
    marks.Apply(3, 8.0, 20, 0);
    marks.Apply(0, 8.0, 20, 1);
    marks.Apply(3, std::numeric_limits<double>::infinity(), 20, 1);
    POE_CHECK(marks.All().empty());
}

POE_TEST("Mark charges and monster power follow the enemy's rarity")
{
    using enum MonsterRarity;
    POE_CHECK(MarkFrenzyCharges(Normal, false) == 1 && MarkFrenzyCharges(Magic, false) == 1 && MarkFrenzyCharges(Rare, false) == 2);
    POE_CHECK(MonsterPower(Normal, false) == 1 && MonsterPower(Magic, false) == 2 && MonsterPower(Rare, false) == 5);
    for (const auto rarity : { Normal, Magic, Rare }) {
        POE_CHECK(MarkFrenzyCharges(rarity, true) == 3 && MonsterPower(rarity, true) == 20);
    }
}

POE_TEST("Only marks, offerings and the guard spend mana among power gems")
{
    POE_CHECK(PowerKindOf("gem.IronWard") == PowerKind::IronWard && PowerKindOf("gem.WarBanner") == PowerKind::Banner);
    POE_CHECK(PowerKindOf("gem.SnipersMark") == PowerKind::Mark && PowerKindOf("gem.SoulOffering") == PowerKind::Offering);
    POE_CHECK(PowerKindOf("gem.Arc") == PowerKind::None && PowerKindOf("") == PowerKind::None);
    POE_CHECK(PowerCostsMana(PowerKind::Mark) && PowerCostsMana(PowerKind::Offering) && PowerCostsMana(PowerKind::Guard));
    POE_CHECK(!PowerCostsMana(PowerKind::Banner) && !PowerCostsMana(PowerKind::IronWard) && !PowerCostsMana(PowerKind::None));
}

POE_TEST("The temporary summon bonus never raises the permanent summon count")
{
    POE_CHECK(SummonLimitBonus(2, true, 0) == 2);
    POE_CHECK(SummonLimitBonus(2, false, 0) == 0);
    POE_CHECK(SummonLimitBonus(2, false, 1) == 1);
    POE_CHECK(SummonLimitBonus(2, false, 5) == 2);
    POE_CHECK(SummonLimitBonus(0, true, 5) == 0 && SummonLimitBonus(-1, true, 5) == 0);
}

POE_TEST("Tempering reaches the extra maximum quality only at the legendary grade")
{
    POE_CHECK(TemperQualityPct(20, 1.0) == 0 && TemperQualityPct(20, 0.5) == 0);
    POE_CHECK(Near(TemperQualityPct(20, 1.3), 10) && Near(TemperQualityPct(20, 1.6), 20) && Near(TemperQualityPct(20, 3.0), 20));
    POE_CHECK(TemperQualityPct(0, 1.6) == 0 && TemperQualityPct(20, std::numeric_limits<double>::quiet_NaN()) == 0);
}

POE_TEST("A longer reach hits bodies crossed between two updates and nothing outside the arc")
{
    const ReachBody body{ { 100, 0, 0 }, 24, 120 };
    // 왼쪽에서 오른쪽으로 크게 휘둘러, 두 갱신 어느 쪽에서도 적에 닿아 있지 않다.
    const ReachSegment left{ { 60, -80, 80 }, { 75, -100, 80 } }, right{ { 60, 80, 80 }, { 75, 100, 80 } };
    const ReachSegment reaching{ { 90, 80, 80 }, { 115, 100, 80 } };
    POE_CHECK(SweptReachHits({ { 90, -80, 80 }, { 115, -100, 80 } }, reaching, body));
    POE_CHECK(!SweptReachHits(left, right, { { 160, 0, 0 }, 24, 120 }));
    POE_CHECK(!SweptReachHits(left, right, { { 100, 0, 300 }, 24, 120 }));                      // 머리 위의 적
    POE_CHECK(SweptReachHits({ { 100, 0, 200 }, { 100, 0, 90 } }, { { 100, 0, 200 }, { 100, 0, 90 } }, body));  // 내리꽂은 끝
    POE_CHECK(!SweptReachHits({ { 100, 0, 200 }, { 100, 0, 130 } }, { { 100, 0, 200 }, { 100, 0, 130 } }, body));
    POE_CHECK(!SweptReachHits(left, right, { { 100, 0, 0 }, 0, 120 }));
    // 두께가 있는 무기는 그만큼 멀리, 위아래로도 닿는다.
    const ReachSegment shortOf{ { 40, 0, 80 }, { 60, 0, 80 } }, above{ { 100, 0, 150 }, { 100, 0, 130 } };
    POE_CHECK(!SweptReachHits(shortOf, shortOf, body) && !SweptReachHits(shortOf, shortOf, Widened(body, 15)));
    POE_CHECK(SweptReachHits(shortOf, shortOf, Widened(body, 17)));
    POE_CHECK(!SweptReachHits(above, above, Widened(body, 9)) && SweptReachHits(above, above, Widened(body, 11)));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    POE_CHECK(!SweptReachHits({ { nan, 0, 0 }, { 0, 0, 0 } }, right, body));
}

POE_TEST("Accuracy effects amplify attack damage by the hit chance they would add in PoE2")
{
    const auto plain = Snapshot();
    POE_CHECK(plain->AccuracyDamageFactor() == 1.0 && plain->AttackDamageFactor() == 1.0);
    const auto intel = [](Layer1Input& input) { input.passives.accuracyFromIntelligence = 1; input.passives.flatInt += 200; };
    const auto robe = Snapshot(intel);
    POE_CHECK(Near(robe->accuracy - robe->accuracyBeforeBuffs, robe->intel));
    const double expected = PlayerHitChance(robe->accuracy, robe->enemyEvasion) /
        PlayerHitChance(robe->accuracyBeforeBuffs, robe->enemyEvasion);
    POE_CHECK(expected > 1.05 && Near(robe->AccuracyDamageFactor(), expected));
    // 멀수록 정확도가 모자라 같은 정확도의 값어치가 커진다.
    POE_CHECK(robe->AccuracyDamageFactor(6.0) > robe->AccuracyDamageFactor(2.0));
    POE_CHECK(Near(robe->AccuracyDamageFactor(2.0), robe->AccuracyDamageFactor()));
    POE_CHECK(Near(robe->AccuracyDamageFactor(9.0), robe->AccuracyDamageFactor(500.0)));
    // 이미 늘 명중하는 캐릭터에게는 정확도를 더해도 피해가 늘지 않는다.
    const auto sure = Snapshot([&](Layer1Input& input) { intel(input); input.passives.flatDex += 2000; });
    POE_CHECK(sure->AccuracyDamageFactor() == 1.0);
    POE_CHECK(PlayerHitChance(0, 100) == ActiveRuleValues().hit.minPercent / 100.0 && PlayerHitChance(0, 0) == 1.0);
}

POE_TEST("Skill buffs feed speed, evasion, spell damage, attack damage and marked criticals")
{
    const auto plain = Snapshot();
    SkillBuffs buffs;
    buffs.tailwind = 4;
    const auto wind = Snapshot({}, buffs);
    POE_CHECK(wind->tailwind == 4 && Near(wind->incMovementSpeedPct - plain->incMovementSpeedPct, 4));
    POE_CHECK(Near(wind->nativeHits.attackSpeedIncPct - plain->nativeHits.attackSpeedIncPct, 8));
    POE_CHECK(Near(wind->nativeHits.castSpeedIncPct - plain->nativeHits.castSpeedIncPct, 8));
    POE_CHECK(Near(wind->evasion / plain->evasion, 1.4) && Near(wind->deflectReductionBonusPct, 4));
    buffs.tailwind = 200;
    POE_CHECK(Snapshot({}, buffs)->tailwind == Tailwind::kMaximum);

    buffs = {};
    buffs.offeringSpellDamageIncPct = 40;
    POE_CHECK(Near(Snapshot({}, buffs)->passiveAilments.incSpellDamagePct, 40));
    POE_CHECK(Near(Snapshot([](Layer1Input& input) { input.passives.offeringEffectIncPct = 25; }, buffs)
        ->passiveAilments.incSpellDamagePct, 50));

    buffs = {};
    buffs.banner = { 25, 50, 25 };
    const auto banner = Snapshot({}, buffs);
    POE_CHECK(Near(banner->bannerDamageMult, 1.25) && Near(banner->accuracy / banner->accuracyBeforeBuffs, 1.5));
    POE_CHECK(Near(banner->nativeHits.attackSpeedIncPct - plain->nativeHits.attackSpeedIncPct, 25));
    POE_CHECK(Near(banner->AttackDamageFactor(), 1.25 * banner->AccuracyDamageFactor()) && banner->AccuracyDamageFactor() > 1.0);
    const auto heroic = Snapshot([](Layer1Input& input) {
        input.passives.bannerAuraMagnitudeIncPct = 12;
        input.passives.auraMagnitudeIncPct = 8;
    }, buffs);
    POE_CHECK(Near(heroic->bannerDamageMult, 1.30) && Near(heroic->accuracy / heroic->accuracyBeforeBuffs, 1.6));

    buffs = {};
    buffs.marks = true;
    const auto marked = Snapshot([](Layer1Input& input) { input.passives.markEffectIncPct = 20; }, buffs);
    const auto bonus = TargetCriticalBonus::From(marked->passiveAilments, 100, 50);
    POE_CHECK(bonus.Active() && bonus.Factor(false, {}, nullptr) == 1.0);
    POE_CHECK(Near(bonus.Factor(false, {}, nullptr, 40.0), (250.0 + 48.0) / 250.0));
    POE_CHECK(Near(bonus.Factor(false, {}, nullptr, 20.0), (250.0 + 24.0) / 250.0));
}

POE_TEST("Weapon quality from tempering amplifies physical weapon damage in both paths")
{
    const auto bow = [](double quality) {
        return [quality](Layer1Input& input) {
            constexpr auto main = static_cast<std::size_t>(EquipSlot::MainHand);
            auto& gear = input.equippedGear[main];
            gear.occupied = gear.isWeapon = gear.isTwoHanded = true;
            gear.baseWeaponPhysMin = 50;
            gear.baseWeaponPhysMax = 100;
            gear.baseWeaponAttackRate = 1.2;
            input.mainWeaponTag = "Bow";
            input.gen1WeaponLocal[main].temperQualityPct = quality;
            GrantedSkillPlan plan;
            plan.id = "Test";
            input.grantedSkills.push_back(plan);
        };
    };
    const auto plain = Snapshot(bow(0)), tempered = Snapshot(bow(20));
    const auto native = [](const auto& snap, AttackHand hand) {
        return snap->NativeWeaponHit(snap->weaponLocal[static_cast<std::size_t>(hand)], true).Damage();
    };
    POE_CHECK(Near(native(tempered, AttackHand::Main) / native(plain, AttackHand::Main), 1.2));
    POE_CHECK(Near(native(tempered, AttackHand::Off) / native(plain, AttackHand::Off), 1.0));
    const auto phys = [](const auto& snap) { return snap->grantedAttackBase.byType[0].min; };
    POE_CHECK(phys(plain) == 0 || Near(phys(tempered) / phys(plain), 1.2));
}
