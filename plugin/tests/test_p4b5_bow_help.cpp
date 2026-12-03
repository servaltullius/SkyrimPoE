#include "test_harness.h"
#include "core/DataPack.h"
#include "core/GemHelp.h"

using namespace SkyrimPoE::Core;

POE_TEST("P4b5 bow details show rank-specific damage, cost and secondary effects in Korean")
{
    DataPack pack;
    std::string error;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json", &error));
    const auto help = [&](const char* id, std::uint8_t level) {
        const auto* gem = pack.FindGem(id, 1);
        POE_CHECK(gem != nullptr);
        return BuildGemHelpText(*gem, level);
    };
    const auto lightning = help("gem.LightningArrow", 20);
    POE_CHECK(lightning.contains("225%") && lightning.contains("3.2m") && lightning.contains("4명") &&
        lightning.contains("2번") && lightning.contains("PoE 마나 40"));
    const auto ice = help("gem.IceShot", 1);
    POE_CHECK(ice.contains("85.5%") && ice.contains("8개") && ice.contains("4.5m") && ice.contains("PoE 마나 6"));
    const auto poison = help("gem.PoisonBurstArrow", 20);
    POE_CHECK(poison.contains("274%") && poison.contains("2.4m") && poison.contains("3초") && poison.contains("PoE 마나 38"));
    const auto multishot = help("sup.Multishot1", 1);
    POE_CHECK(multishot.contains("2발") && multishot.contains("화살 피해에 반영"));
    const auto brutality = help("sup.Brutality1", 1);
    POE_CHECK(brutality.contains("중독이 막힙니다") && brutality.contains("마법부여"));
}
