#include "test_harness.h"

#include "core/ManaOverflow.h"
#include "core/SkillSystem.h"

#include <limits>

using namespace SkyrimPoE::Core;

POE_TEST("Mana remnants restore the normal pool first and limit overflow to half the live maximum")
{
    ManaOverflow pool;
    POE_CHECK(pool.Recover(75, 100, 20, 200, 1.5) == 15);
    POE_CHECK(pool.Extra() == 0);
    POE_CHECK(pool.Recover(90, 100, 40, 200, 1.5) == 10);
    POE_CHECK(pool.Extra() == 20 && pool.Available(100) == 120);
    POE_CHECK(pool.Recover(100, 100, 80, 200, 1.5) == 0);
    POE_CHECK(pool.Extra() == 50 && pool.Available(100) == 150);
    const SkillResourceCost exact{ .magicka = 150 };
    const SkillResourceCost shortByOne{ .magicka = 151 };
    POE_CHECK(exact.CanPayMagicka(pool.Available(100)));
    POE_CHECK(!shortByOne.CanPayMagicka(pool.Available(100)));
    POE_CHECK(pool.Refill(80, 80) == 0 && pool.Extra() == 40);
    pool.ClearExtra();
    POE_CHECK(pool.Available(80) == 80 && !pool.HasReserved());
}

POE_TEST("A native pool above its new maximum already occupies part of the overflow allowance")
{
    ManaOverflow pool;
    POE_CHECK(pool.Recover(150, 150, 150, 150, 1) == 0 && pool.Extra() == 75);
    POE_CHECK(pool.Refill(125, 100) == 0 && pool.Available(125) == 150);
    POE_CHECK(pool.Recover(125, 100, 100, 100, 1) == 0 && pool.Extra() == 25);
    POE_CHECK(pool.Refill(155, 100) == 0 && pool.Extra() == 0);
    POE_CHECK(pool.Recover(155, 100, 200, 100, 1) == 0 && pool.Extra() == 0);
    POE_CHECK(pool.Available(155) == 155);
}

POE_TEST("Reentrant settlement leaves reservations intact until the outstanding debit completes")
{
    ManaOverflow pool;
    const auto debit = pool.BeginSpend(40);
    pool.Reserve(55);
    POE_CHECK(pool.Available(100) == 5 && !pool.BeginSettlement(100));
    POE_CHECK(!pool.BeginSettlement(60) && pool.HasReserved());
    pool.EndSpend(debit);
    POE_CHECK(pool.Available(60) == 5);
    const auto settled = pool.BeginSettlement(60);
    POE_CHECK(settled == 55);
    pool.EndSpend(settled);
    POE_CHECK(!pool.HasReserved() && pool.Available(5) == 5);
}

POE_TEST("Mana overflow cannot fund both Mind over Matter and an immediate skill")
{
    ManaOverflow pool;
    POE_CHECK(pool.Recover(100, 100, 50, 100, 1) == 0);
    const auto absorbed = AbsorbWithMindOverMatter(120, 1, 0.5, pool.Available(100));
    POE_CHECK(absorbed.absorbedMagicka == 60);
    pool.Reserve(absorbed.absorbedMagicka);
    POE_CHECK(pool.HasReserved() && pool.Extra() == 0 && pool.Available(100) == 90);
    const auto debit = pool.BeginSpend(70);
    POE_CHECK(debit == 70 && pool.Available(100) == 20);
    pool.EndSpend(debit);
    POE_CHECK(pool.Available(30) == 20);
    const auto charge = pool.BeginSettlement(30);
    POE_CHECK(charge == 10 && pool.Available(30) == 20);
    POE_CHECK(pool.BeginSettlement(30) == 0);
    pool.EndSpend(charge);
    POE_CHECK(pool.Available(20) == 20 && !pool.HasReserved());
}

POE_TEST("An engine mana debit refills once and native support surcharge uses overflow once")
{
    ManaOverflow pool;
    POE_CHECK(pool.Recover(100, 100, 40, 100, 1) == 0);
    // The engine already spent the 30 base. The 50% support reserves only the extra 15.
    pool.Reserve(15);
    POE_CHECK(pool.Available(70) == 95 && !pool.HasReserved());
    POE_CHECK(pool.Refill(70, 100) == 25 && pool.Extra() == 0);
    POE_CHECK(pool.Refill(95, 100) == 0 && pool.Available(95) == 95);
    POE_CHECK(pool.Recover(95, 100, 30, 100, 1) == 5);
    POE_CHECK(pool.BeginSpend(16) == 0 && pool.Extra() == 9);
    const auto mixed = pool.BeginSpend(25);
    POE_CHECK(mixed == 16 && pool.Extra() == 0 && pool.Available(100) == 84);
    pool.EndSpend(mixed);
    POE_CHECK(pool.Available(84) == 84);
}

POE_TEST("Invalid gains cannot mint overflow and clearing overflow preserves native debts")
{
    ManaOverflow pool;
    const auto nan = std::numeric_limits<double>::quiet_NaN();
    POE_CHECK(pool.Recover(100, 100, 1, 0, 1) == 0);
    POE_CHECK(pool.Recover(100, 100, 1, 100, 0) == 0);
    POE_CHECK(pool.Recover(100, 100, nan, 100, 1) == 0);
    POE_CHECK(pool.Recover(100, 100, -10, 100, 1) == 0);
    POE_CHECK(pool.Recover(100, 0, 30, 100, 1) == 0);
    POE_CHECK(pool.Extra() == 0 && pool.Available(nan) == 0);
    pool.Reserve(35);
    pool.Reserve(nan);
    pool.ClearExtra();
    POE_CHECK(pool.Available(20) == 0 && pool.HasReserved());
    const auto debit = pool.BeginSettlement(20);
    POE_CHECK(debit == 20);
    pool.EndSpend(debit);
    POE_CHECK(!pool.HasReserved());
}

void CheckDevManaOverflow(const DataPack& pack)
{
    const auto* base = pack.FindGem("gem.ManaRemnants", 1);
    const auto* quality = pack.FindGem("gem.ManaRemnants", 1, 20);
    POE_CHECK(base && quality && base->GetCalculationRow(1) && base->GetCalculationRow(20) && quality->GetCalculationRow(20));
    constexpr auto gain = "mana_remnants_mana_gain_per_globe";
    const auto first = base->GetCalculationRow(1)->GetStat(gain);
    POE_CHECK(first == 28 && base->GetCalculationRow(20)->GetStat(gain) == 281);
    POE_CHECK(quality->GetCalculationRow(20)->GetStat(gain) == 321);
    ManaOverflow pool;
    POE_CHECK(pool.Recover(115, 120, first, 240, 1) == 5);
    POE_CHECK(pool.Available(120) == 129);
}
