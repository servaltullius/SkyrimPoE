#include "test_harness.h"

#include "core/DamageConversion.h"
#include "core/MonsterModSystem.h"
#include "core/PowerSkills.h"
#include "core/SkillSystem.h"
#include "core/Warcries.h"
#include "core/WarcrySwing.h"

#include <limits>

using namespace SkyrimPoE::Core;

POE_TEST("Proxy approval is bound to both the original gem instance and power")
{
    const ApprovedGemCast cry{ 42, PowerKind::InfernalCry };
    const ApprovedGemCast spell{ 10, PowerKind::None };
    POE_CHECK(cry.Matches(42, "gem.InfernalCry", 42, "gem.InfernalCry"));
    POE_CHECK(!cry.Matches(43, "gem.InfernalCry", 43, "gem.InfernalCry"));
    POE_CHECK(!cry.Matches(42, "gem.Sandblast", 42, "gem.Sandblast"));
    POE_CHECK(!cry.Matches(43, "gem.Sandblast", 42, "gem.InfernalCry"));
    POE_CHECK(!cry.Matches(42, "gem.InfernalCry", 44, "gem.InfernalCry"));
    POE_CHECK(!cry.Matches(0, "", 0, ""));
    POE_CHECK(spell.Matches(10, "gem.FrostBomb", 10, "gem.FrostBomb"));
    POE_CHECK(!spell.Matches(11, "gem.ElementalWeakness", 10, "gem.FrostBomb"));
    POE_CHECK(!spell.Matches(10, "gem.FrostBomb", 10, "gem.ElementalWeakness"));
}

POE_TEST("One warcry use per real melee swing, including empty first contact and invalidated inputs")
{
    unsigned taken{};
    const auto take = [&] { ++taken; return WarcryEmpowerment{ 30, 12 }; };
    WarcrySwing swing(11, 3, 4.0, 3.0);
    POE_CHECK(swing.Contact(12, 3, 4.1, take).firePct == 0);
    POE_CHECK(swing.Contact(11, 2, 4.1, take).firePct == 0);
    POE_CHECK(swing.Contact(11, 3, 3.9, take).firePct == 0);
    POE_CHECK(swing.Contact(11, 3, 7.1, take).firePct == 0);
    POE_CHECK(swing.Contact(11, 3, std::numeric_limits<double>::quiet_NaN(), take).firePct == 0 && taken == 0);
    POE_CHECK(swing.Contact(11, 3, 4.0, take).firePct == 30);
    POE_CHECK(swing.Contact(11, 3, 5.5, take).chaosPct == 12 && taken == 1);
    POE_CHECK(swing.Contact(11, 4, 5.6, take).chaosPct == 0 && taken == 1);
    WarcrySwing empty(11, 3, 6.0, 3.0);
    POE_CHECK(empty.Contact(11, 3, 6.2, [] { return WarcryEmpowerment{}; }).chaosPct == 0);
    POE_CHECK(empty.Contact(11, 3, 6.3, take).chaosPct == 0 && taken == 1);
}

POE_TEST("A dual melee swing shares one warcry charge in either hit order with hand-specific forms")
{
    for (bool leftFirst : { false, true }) {
        for (std::uint32_t other : { 11u, 22u }) {
            unsigned taken{};
            const auto take = [&] { ++taken; return WarcryEmpowerment{ 30, 12 }; };
            WarcrySwing pair(11, 3, 4.0, 3.0, other);
            POE_CHECK(pair.Contact(42, 3, 4.1, take, true).firePct == 0 && taken == 0);
            if (other != 11u) {
                POE_CHECK(pair.Contact(other, 3, 4.1, take, false).firePct == 0);
                POE_CHECK(pair.Contact(11, 3, 4.1, take, true).firePct == 0 && taken == 0);
            }
            POE_CHECK(pair.Contact(leftFirst ? other : 11u, 3, 4.2, take, leftFirst).firePct == 30 && taken == 1);
            POE_CHECK(pair.Contact(leftFirst ? 11u : other, 3, 4.3, take, !leftFirst).chaosPct == 12 && taken == 1);
            POE_CHECK(pair.Contact(other, 3, 4.4, take, true).firePct == 30 && taken == 1);
            POE_CHECK(pair.Contact(other, 3, 7.1, take, true).firePct == 0);
            POE_CHECK(pair.Contact(11, 4, 4.2, take, false).firePct == 0 && taken == 1);
        }
    }
}

POE_TEST("Warcry power minimum, cap, endurance bypass and non-stacking empowerment")
{
    const WarcrySkill cry{ .infernal = true, .gainPct = 30, .powerPerUse = 10, .powerCap = 50 };
    POE_CHECK(cry.EmpowerCount(0) == 0 && cry.EmpowerCount(1) == 1 && cry.EmpowerCount(10) == 1);
    POE_CHECK(cry.EmpowerCount(19) == 1 && cry.EmpowerCount(20) == 2 && cry.EmpowerCount(49) == 4);
    POE_CHECK(cry.EmpowerCount(50) == 5 && cry.EmpowerCount(1000) == 5);
    POE_CHECK(cry.CanBypass(1) && !cry.CanBypass(0) && !WarcrySkill{}.CanBypass(3));
    WarcryCharges fire;
    fire.Replace(cry, MonsterPower(MonsterRarity::Normal, true));
    POE_CHECK(fire.Take(false) == 0 && fire.remaining == 2);
    POE_CHECK(fire.Take(true) == 30 && fire.remaining == 1);
    fire.Replace(cry, 1);
    POE_CHECK(fire.Take(true) == 30 && fire.Take(true) == 0);
    WarcryEmpowerment empowerment{ 30, 50 };
    DamagePacket damage;
    damage.byType[0] = { 40, 80 };
    damage.byType[1] = { 20, 20 };
    auto blocked = damage;
    empowerment.Apply(blocked, true, true);
    POE_CHECK(blocked.TotalAverage() == 80);
    empowerment.Apply(damage);
    POE_CHECK(damage.byType[1].min == 38 && damage.byType[1].max == 50);
    POE_CHECK(damage.byType[4].min == 30 && damage.byType[4].max == 50);
    ConvertCombust(damage, 10, 5);
    POE_CHECK(damage.byType[0].Average() == 0 && damage.byType[4].Average() == 40);
    POE_CHECK_NEAR(damage.byType[1].Average(), 156, 1e-9);
}

POE_TEST("Warcry gains share converted inputs with supports, then use the destination damage type")
{
    auto stats = std::make_unique<StatSnapshot>();
    auto& p = stats->passiveAilments;
    p.poe2 = true;
    p.hitDamageIncAgainstFrozenPct = 25;
    constexpr auto physical = static_cast<std::size_t>(DamageType::Physical);
    constexpr auto fire = static_cast<std::size_t>(DamageType::Fire);
    constexpr auto cold = static_cast<std::size_t>(DamageType::Cold);
    constexpr auto chaos = static_cast<std::size_t>(DamageType::Chaos);
    const WarcryEmpowerment bonus{ 30, 50 };
    SupportDamage support;
    support.elementalMult = 1.25;
    support.gainAsPhysicalPct = 20;
    NativeHitKind kind{ .attack = true, .melee = true, .supportDamage = support, .warcry = bonus };
    DamagePacket base;
    base.byType[physical] = { 100, 100 };
    TargetAilmentHitDamage target;
    auto hit = base;
    ApplyNativeHitBonuses(hit, *stats, kind, false, false, target);
    POE_CHECK_NEAR(hit.byType[physical].Average(), 120, 1e-9);
    POE_CHECK_NEAR(hit.byType[fire].Average(), 37.5, 1e-9);
    POE_CHECK_NEAR(hit.byType[chaos].Average(), 50, 1e-9);
    POE_CHECK_NEAR(target.basis.byType[fire].Average(), 37.5, 1e-9);

    base = {};
    base.byType[cold] = { 80, 120 };
    hit = base;
    ApplyNativeHitBonuses(hit, *stats, kind, false, false, target);
    POE_CHECK_NEAR(hit.byType[cold].Average(), 125, 1e-9);
    POE_CHECK_NEAR(hit.byType[chaos].Average(), 50, 1e-9);
    POE_CHECK_NEAR(hit.byType[fire].Average(), 37.5, 1e-9);
    POE_CHECK_NEAR(hit.byType[physical].Average(), 20, 1e-9);

    // A precomputed Cyclone/Sword packet must match the normal simultaneous gain path,
    // including the separate, pre-increase basis used for frozen enemies.
    DamageTypeValues inc{}, more{};
    inc[fire] = 60;
    inc[chaos] = 30;
    more.fill(1);
    more[fire] = 1.5;
    more[chaos] = 0.7;
    auto extra = p.extraDamage;
    extra.attackGain[fire] = 8;
    extra.attackGain[chaos] = 11;
    WarcryGainBasis gain;
    auto delayed = base;
    TargetAilmentHitDamage before;
    ConvertPassiveHitDamage(delayed, p, false, extra, inc, more, true, &before, false, support, &gain);
    const auto plain = delayed;
    const auto plainBefore = before;
    gain.Apply(bonus, delayed, before);
    auto expected = base;
    extra.attackGain[fire] += bonus.firePct;
    extra.attackGain[chaos] += bonus.chaosPct;
    ConvertPassiveHitDamage(expected, p, false, extra, inc, more, true, &target, false, support);
    for (std::size_t n = 0; n < expected.byType.size(); ++n) {
        POE_CHECK_NEAR(delayed.byType[n].min, expected.byType[n].min, 1e-9);
        POE_CHECK_NEAR(delayed.byType[n].max, expected.byType[n].max, 1e-9);
        POE_CHECK_NEAR(before.basis.byType[n].min, target.basis.byType[n].min, 1e-9);
        POE_CHECK_NEAR(before.basis.byType[n].max, target.basis.byType[n].max, 1e-9);
    }
    delayed = plain;
    before = plainBefore;
    gain.Apply(bonus, delayed, before, true, true);
    POE_CHECK_NEAR(delayed.TotalAverage(), plain.TotalAverage(), 1e-9);
    POE_CHECK_NEAR(before.basis.TotalAverage(), plainBefore.basis.TotalAverage(), 1e-9);
    p.dealOnlyFire = true;
    hit = base;
    ApplyNativeHitBonuses(hit, *stats, kind, false, false, target);
    POE_CHECK_NEAR(hit.byType[chaos].Average(), 0, 1e-9);
    POE_CHECK_NEAR(hit.byType[fire].Average(), 37.5, 1e-9);
}

POE_TEST("Whispers loss is linear in victims, excludes the origin and cannot feed back")
{
    const WarcrySkill whispers{ .sharePct = 25, .perTargetPct = -10, .minShareModifierPct = -50 };
    POE_CHECK(whispers.SharedFraction(1) == 0);
    POE_CHECK_NEAR(whispers.SharedFraction(2), 0.20, 1e-9);
    POE_CHECK_NEAR(whispers.SharedFraction(5), 0.125, 1e-9);
    POE_CHECK_NEAR(whispers.SharedFraction(20), 0.125, 1e-9);
    LinkedLoss link;
    LinkedLoss::Member first, second, third;
    const auto share = whispers.SharedFraction(3);
    link.Add(first, 100, share);
    link.Add(first, 100, share);
    link.Add(second, 40, share);
    link.Add(third, std::numeric_limits<double>::infinity(), share);
    POE_CHECK_NEAR(first.Due(link), 7, 1e-9);
    POE_CHECK_NEAR(second.Due(link), 35, 1e-9);
    POE_CHECK_NEAR(third.Due(link), 42, 1e-9);
    third.exempt = link.total;
    POE_CHECK(third.Due(link) == 0);
    link.Add(third, 100, share);
    POE_CHECK(third.Due(link) == 0);
}

POE_TEST("Chaos loss uses only mitigated chaos, never extra ES consumption, overkill or decimation")
{
    MonsterProfile target;
    target.currentEsSkyrim = 20;
    DamagePacket split;
    split.byType[0] = { 60, 60 };
    split.byType[4] = { 40, 40 };
    MonsterHitResistance res;
    res.poe2 = true;
    res.hitTypes = &split;
    res.mapChaosPct = 25;
    auto impact = MonsterModSystem::ApplyPlayerHitToMonster(target, 100, DamageType::Physical, false, res);
    POE_CHECK(impact.chaosAbsorbedByEs == 10 && impact.chaosHealthDamage == 20 && impact.ChaosDealt() == 30);
    POE_CHECK(impact.PhysicalDealt() == 60 && impact.remainingHealthDamage == 80);
    impact.decimation = 100;
    POE_CHECK_NEAR(impact.ChaosLoss(500, 0.5), 15, 1e-9);
    POE_CHECK_NEAR(impact.ChaosLoss(20, 0.5), 10, 1e-9);
    impact.ClampHealthDamage(40);
    POE_CHECK(impact.chaosHealthDamage == 10 && impact.physicalHealthDamage == 30 && impact.decimation == 0);
    POE_CHECK_NEAR(impact.ChaosLoss(0, 1.0), 10, 1e-9);
    target.currentEsSkyrim = 200;
    res.hitTypes = nullptr;
    const auto shield = MonsterModSystem::ApplyPlayerHitToMonster(target, 100, DamageType::Chaos, false, res);
    POE_CHECK(shield.remainingHealthDamage == 0 && shield.ChaosDealt() == 75 && shield.ChaosLoss(0, 1) == 75);
}

void CheckDevWarcries(const SkyrimPoE::Core::DataPack& pack)
{
    POE_CHECK(!ReadWarcry(pack, kInfernalCryId, 0) && !ReadWarcry(pack, "gem.WarBanner", 1));
    const auto cry = ReadWarcry(pack, kInfernalCryId, 1);
    const auto cry20 = ReadWarcry(pack, kInfernalCryId, 20, {}, 20);
    POE_CHECK(cry && cry20 && cry->infernal && cry->radius == 400 && cry->duration == 8);
    POE_CHECK(cry->gainPct == 30 && cry20->gainPct == 59 && cry->explosionDelay == 0.2);
    POE_CHECK(cry->explosionRadius == 160 && cry->fireMorePerPower == 10 && cry->explosionMultiplier == 0.5);
    POE_CHECK_NEAR(cry20->explosionMultiplier, 1.81, 1e-9);
    const auto cry21 = ReadWarcry(pack, kInfernalCryId, 20, { 1, 0, 0 });
    POE_CHECK(cry21 && cry21->gainPct == 50);
    POE_CHECK_NEAR(cry21->explosionMultiplier, 1.93, 1e-9);
    const auto whispers = ReadWarcry(pack, kWhispersId, 1);
    const auto whispers20 = ReadWarcry(pack, kWhispersId, 20, {}, 20);
    POE_CHECK(whispers && whispers20 && !whispers->infernal && whispers->radius == 600);
    POE_CHECK(whispers->gainPct == 30 && whispers20->gainPct == 59);
    POE_CHECK(whispers->duration == 6.1 && whispers20->duration == 8);
    const auto linked21 = ReadWarcry(pack, kWhispersId, 20, { 0, 1, 1 });
    POE_CHECK(linked21 && linked21->gainPct == 50 && linked21->duration == 8.05);
    POE_CHECK_NEAR(whispers->SharedFraction(3), 0.175, 1e-9);
    POE_CHECK(whispers->EmpowerCount(500) == 5 && cry->EmpowerCount(20) == 2);
    Layer1Input layer;
    layer.gemGeneration = 1;
    layer.slots[0] = SkillSlot{ .occupied = true, .gem = { .instanceId = 13, .gemId = std::string(kInfernalCryId) } };
    layer.slots[1] = SkillSlot{ .occupied = true, .gem = { .instanceId = 14, .gemId = std::string(kWhispersId) } };
    StatEngine engine;
    engine.SetLayer1(layer);
    Config config;
    config.enforceGemRequirements = false;
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto stats = engine.GetSnapshot();
    POE_CHECK(stats->grantedSkills.empty() && stats->grantedAttackBase.TotalAverage() > 0);
    POE_CHECK(stats->slotStats[0].cooldownSec == 8 && stats->slotStats[1].cooldownSec == 6);
    for (unsigned i : { 0u, 1u }) {
        const auto& s = stats->slotStats[i];
        POE_CHECK(s.kind == GemKind::Power && PowerCostsMana(PowerKindOf(s.gemId)));
        const auto cost = ComputeSkillResourceCost(s, *stats, 100, 100);
        POE_CHECK(cost.magicka > 0 && !cost.CanPayMagicka(0) && cost.CanPayMagicka(cost.magicka));
    }
}
