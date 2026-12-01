#include "test_harness.h"

#include "core/PassiveStatParser.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>

namespace
{
    using Json = nlohmann::json;

    const Json& AffixSelection()
    {
        static const auto selection = [] {
            std::ifstream input(std::filesystem::path(POE_TEST_DATA_DIR) / "poe2" / "item-affixes.json", std::ios::binary);
            POE_CHECK(input.good());
            return Json::parse(input);
        }();
        return selection;
    }

    std::set<std::string> SplitKeys(const std::string& text)
    {
        std::set<std::string> keys;
        std::size_t start = 0;
        while (start <= text.size()) {
            const auto end = std::min(text.find(',', start), text.size());
            if (end > start) {
                keys.insert(text.substr(start, end - start));
            }
            start = end + 1;
        }
        return keys;
    }
}

// Plan 4.3: a global line is "implemented" only when the one C++ stat parser (the same path the
// passive tree uses) reads its example sentence into exactly the stat keys the selection records.
POE_TEST("P5 implemented global affix lines parse to their statKey")
{
    std::size_t checked = 0;
    for (const auto& row : AffixSelection().at("entries")) {
        if (row.at("status") != "implemented" || row.at("scope") != "global" ||
            row.at("statKey") == "item.charmSlots") {
            continue;
        }
        const auto example = row.at("example").get<std::string>();
        SkyrimPoE::Core::PassiveStatTotals totals;
        const bool parsed = SkyrimPoE::Core::PassiveStatParser::ParsePoe2Line(example, totals);
        std::set<std::string> described;
        for (const auto& [key, value] : SkyrimPoE::Core::PassiveStatParser::Describe(totals)) {
            described.insert(key);
        }
        const auto expected = SplitKeys(row.at("statKey").get<std::string>());
        if (!parsed || described != expected) {
            SkyrimPoE::Tests::Fail("global affix line parses to its statKey", __FILE__, __LINE__, example);
        }
        ++checked;
    }
    POE_CHECK(checked == 99);  // 100 global implemented rows minus the charm slot line (item.charmSlots)
}

// Local lines are applied to the item's own base values in P5-2; until then the selection only
// names them. Each must be a local.* key so the runtime cannot mistake them for global stats.
POE_TEST("P5 local affix selection rows use local stat keys")
{
    std::size_t local = 0;
    for (const auto& row : AffixSelection().at("entries")) {
        if (row.at("status") != "implemented" || row.at("scope") != "local") {
            continue;
        }
        for (const auto& key : SplitKeys(row.at("statKey").get<std::string>())) {
            POE_CHECK(key.starts_with("local."));
        }
        ++local;
    }
    POE_CHECK(local == 20);
}
