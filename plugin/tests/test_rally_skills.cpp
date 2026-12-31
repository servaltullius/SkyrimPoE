#include "test_harness.h"
#include "core/PowerSkills.h"
#include "core/RallySkills.h"

#include <limits>

using namespace SkyrimPoE::Core;

POE_TEST("Rally grants independent per-attack budgets and never turns a slam into a strike")
{
    RallyAction old{ 2, true };
    RallyAction next{ 1, true };
    const auto slam = old.Hit(false, true);
    POE_CHECK(slam.shockwave && !slam.mortar);
    const auto first = next.Hit(true, true);
    POE_CHECK(first.shockwave && first.mortar);
    const auto cooled = old.Hit(true, false);
    POE_CHECK(cooled.shockwave && !cooled.mortar);
    const auto later = old.Hit(true, true);
    POE_CHECK(!later.shockwave && later.mortar);
    const auto duplicate = old.Hit(true, true);
    POE_CHECK(!duplicate.shockwave && !duplicate.mortar);
    POE_CHECK(!next.Hit(true, true).mortar);
    RallyAction inactive;
    POE_CHECK(!inactive.Hit(true, true).shockwave && !inactive.Hit(true, true).mortar);
}

POE_TEST("Volcanic Steps preserve movement across frame boundaries and skip discontinuities")
{
    RallySteps steps;
    POE_CHECK(steps.Advance(99, 120).count == 0);
    const auto first = steps.Advance(261, 120);
    POE_CHECK(first.count == 3 && first.first == 21 && steps.remainder == 0);
    POE_CHECK(steps.Advance(10, 120).count == 0);
    POE_CHECK(steps.Advance(5000, 120).count == 0 && steps.remainder == 0);
    POE_CHECK(steps.Advance(119, 120).count == 0);
    POE_CHECK(steps.Advance(std::numeric_limits<double>::quiet_NaN(), 120).count == 0);
    POE_CHECK(steps.Advance(45, 0).count == 0);
    POE_CHECK(steps.Advance(120, 120).count == 1);
}

void CheckDevRallySkills(const SkyrimPoE::Core::DataPack& pack)
{
    const auto read = [&](std::string_view id, std::uint8_t level, std::uint8_t quality = 0) {
        const auto* gem = pack.FindGem(std::string(id), 1, quality);
        POE_CHECK(gem && PowerKindOf(id) == PowerKind::Rally);
        const auto skill = RallySkill::Read(*gem, level);
        POE_CHECK(skill);
        return *skill;
    };
    for (std::uint8_t level = 1; level <= 40; ++level) {
        POE_CHECK(!read(kIntimidateId, level).Ancestral());
        POE_CHECK(read(kAncestralCryId, level).Ancestral());
    }
    const auto first = read(kIntimidateId, 1);
    POE_CHECK(first.cry.EmpowerCount(0) == 0 && first.cry.EmpowerCount(1) == 1);
    POE_CHECK(first.cry.EmpowerCount(19) == 1 && first.cry.EmpowerCount(20) == 2);
    POE_CHECK(first.cry.EmpowerCount(80) == 5 && first.limit == 5 && first.waveAttack == 0.40);
    POE_CHECK(first.cry.duration == 8 && first.cry.radius == 400 && first.waveRadius == 140);
    const auto high = read(kIntimidateId, 20, 20);
    POE_CHECK(high.waveAttack == 1.45 && high.limit == 7 && high.waveStunMore == 100 && high.waveRadius == 170);
    const auto cry = read(kAncestralCryId, 1);
    POE_CHECK(cry.Duration(0) == 8 && cry.Duration(3) == 20 && cry.glory == 100 && cry.gloryPerPower == 1);
    POE_CHECK(cry.waveAttack == 0.60 && cry.waveRadius == 120 && cry.waveStep == 120 && cry.waveOffset == 20);
    POE_CHECK(cry.mortarCooldown == 0.4 && cry.mortarAttack == 0.8 && cry.mortarRadius == 80);
    POE_CHECK(cry.projectiles == 3 && cry.minimum == 50 && cry.maximum == 150 && cry.additionalStrikes == 2);
    const auto quality = read(kAncestralCryId, 20, 20);
    POE_CHECK_NEAR(quality.Duration(3), 24.8, 1e-8);
    POE_CHECK(quality.mortarAttack == 2.11 && quality.waveAttack == 2.45);
    const auto* other = pack.FindGem("gem.InfernalCry", 1);
    POE_CHECK(other && !RallySkill::Read(*other, 1));
}
