#include "test_harness.h"
#include "core/GemForms.h"
#include "core/GemHelp.h"

#include <filesystem>

using namespace SkyrimPoE::Core;

POE_TEST("Equipment gem help reads the actual shot after the reservation without leaking support stats")
{
    SkillEffectDefinition gem;
    gem.helpText = "{count} / {radius/10} / {missing} / {@attack}";
    auto& main = gem.statSets.emplace_back();
    main.constantStats["count"] = 0;
    main.levels[1].baseMultiplier = 1.25;
    auto& skipped = gem.additionalEffects.emplace_back();
    skipped.isSupport = true;
    skipped.statSets.emplace_back().constantStats = { { "radius", 80 }, { "missing", 700 } };
    auto& proc = gem.additionalEffects.emplace_back().statSets.emplace_back();
    proc.constantStats = { { "count", 12 }, { "radius", 25 } };
    proc.levels[1].baseMultiplier = 4.5;
    proc.levels[40].stats["radius"] = 4;
    POE_CHECK(BuildGemHelpText(gem, 1) == "0 / 2.5 / ? / 125");
    POE_CHECK(BuildGemHelpText(gem, 40) == "0 / 2.9 / ? / 125");
    POE_CHECK(BuildGemHelpText(SkillEffectDefinition{}, 1).empty());
}

POE_TEST("The 0.5 pack retains old support text and cannot resolve development-only links")
{
    DataPack pack;
    std::string error;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json", &error));
    const auto* swing = pack.FindGem("sup.HeavySwing", 1);
    const auto* brutality = pack.FindGem("sup.Brutality1", 1);
    POE_CHECK(swing && brutality);
    POE_CHECK(BuildGemEffectText(*swing, 1) == "근접 물리 +35%, 공격 속도 -10%");
    POE_CHECK(BuildGemEffectText(*brutality, 1) == "물리 피해 +25%, 원소·카오스 피해 없음");
    POE_CHECK(BuildGemHelpText(*brutality, 1).contains("화살의 중독이 막힙니다"));
    for (const auto* id : { "gem.HeraldOfBlood", "gem.RendingDash", "gem.AncestralCry", "gem.Intimidate",
            "sup.Efficiency2", "sup.Rage3", "sup.AncestralCall2" }) POE_CHECK(!pack.FindGem(id, 1));
    POE_CHECK(!pack.CanSupportApply("sup.Rage3", "gem.Cyclone", nullptr, 1));
    POE_CHECK(!pack.CanSupportApply("sup.HeavySwing", "gem.BloodiedBlade", nullptr, 1));
}

void CheckDevGemHelp30(const SkyrimPoE::Core::DataPack& pack)
{
    const auto clean = [](const std::string& text) {
        return !text.empty() && text.find_first_of("{}?") == std::string::npos;
    };
    unsigned ready{}, supports{};
    for (const auto& [id, gem] : pack.AllGems()) {
        const auto use = GemForms::ClassifyUse(1, id);
        POE_CHECK(use.recognized && clean(gem.name) && gem.name != id);
        if (!use.socket) {
            POE_CHECK(!use.equip && !use.execute && use.reason == GemForms::GemUseReason::NotReady);
            continue;
        }
        ++ready;
        POE_CHECK(!gem.levels.empty());
        for (const auto& [level, row] : gem.levels) {
            const auto help = BuildGemHelpText(gem, level);
            POE_CHECK(clean(help));
            if (!gem.qualityHelpText.empty()) {
                const auto quality = BuildGemHelpText(gem, level, 20);
                POE_CHECK(quality.starts_with(help) && quality.size() > help.size() && clean(quality));
            }
            if (!gem.isSupport) continue;
            POE_CHECK(clean(BuildGemEffectText(gem, level)));
            if (row.costMultiplier > 1) POE_CHECK(help.contains("비용 ×"));
            if (row.spiritReservationAddition) POE_CHECK(help.contains("정신력 예약 +"));
        }
        if (gem.isSupport) {
            ++supports;
            POE_CHECK(!use.execute && !use.equip);
        }
    }
    POE_CHECK(ready >= 139 && supports >= 37);
    for (const auto* id : { "gem.Boneshatter", "gem.Earthquake", "gem.RollingSlam", "gem.MoltenBlast" })
        POE_CHECK(!GemForms::ClassifyUse(1, id).socket);
    const auto help = [&](const char* id, std::uint8_t level) {
        const auto* gem = pack.FindGem(id, 1);
        POE_CHECK(gem);
        return BuildGemHelpText(*gem, level);
    };
    POE_CHECK(help("gem.WarBanner", 1).contains("4.5m") && help("gem.WarBanner", 20).contains("6.1m"));
    POE_CHECK(help("gem.FragmentationRounds", 1).contains("10개") &&
        help("gem.FragmentationRounds", 20).contains("2m"));
    const auto accepts = [&](const char* support, const char* skill) {
        return pack.CanSupportApply(support, skill, nullptr, 1);
    };
    for (const auto* id : { "sup.AbundantRemnants2", "sup.HarmonicRemnants2" }) {
        POE_CHECK(accepts(id, "gem.SiphonElements") && accepts(id, "gem.ManaRemnants"));
        POE_CHECK(accepts(id, "gem.BladeOfNight") && !accepts(id, "gem.ShadowAssault"));
        POE_CHECK(!accepts(id, "gem.HeraldOfBlood"));
    }
    POE_CHECK(accepts("sup.Efficiency2", "gem.Comet") && !accepts("sup.Efficiency2", "gem.HeraldOfBlood"));
    POE_CHECK(accepts("sup.Rage3", "gem.BloodiedBlade") && !accepts("sup.Rage3", "gem.BladeConduit"));
    POE_CHECK(accepts("sup.AncestralCall2", "gem.Engage") && !accepts("sup.AncestralCall2", "gem.RendingDash"));
    POE_CHECK(accepts("sup.DeadlyHerald", "gem.HeraldOfBlood") && !accepts("sup.DeadlyHerald", "gem.SlicingWinds"));
    POE_CHECK(!accepts("sup.RapidAttacks2", "gem.HeraldOfBlood") && !accepts("sup.RapidAttacks2", "gem.Sandblast"));
    POE_CHECK(accepts("sup.CooldownRecovery2", "gem.Intimidate") && !accepts("sup.CooldownRecovery2", "gem.AncestralCry"));
    POE_CHECK(accepts("sup.ProlongedDuration2", "gem.AncestralCry") && !accepts("sup.ProlongedDuration2", "gem.Intimidate"));
}
