#include "test_harness.h"

#include "core/Config.h"
#include "core/UserSettings.h"

#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <tuple>

using namespace SkyrimPoE::Core;
using json = nlohmann::json;

namespace
{
    HudPlacement& At(UserSettings& settings, HudPiece piece) { return settings.hud[static_cast<std::size_t>(piece)]; }

    UserSettings Changed()
    {
        auto settings = DefaultUserSettings({});
        settings.keys[static_cast<std::size_t>(PanelAction::Skills)] = 0x31;
        settings.keys[static_cast<std::size_t>(PanelAction::Maps)] = 0;
        settings.keys[static_cast<std::size_t>(PanelAction::Layout)] = 0x44;
        At(settings, HudPiece::Charge) = { 120.5, 900.0, 1.3, HudWhen::On };
        At(settings, HudPiece::Xp).when = HudWhen::Need;
        settings.autoScale = false;
        settings.scaleMultiplier = 1.25;
        settings.critEnergyNormalMult = 4.5;
        settings.flurryCamera = CameraStyle::Wide;
        settings.hitImpact = false;
        settings.hitJolt = false;
        return settings;
    }
}

POE_TEST("User settings start from the INI keys and the minimal HUD")
{
    Config config;
    config.gearPanelKey = 0x22;
    config.layoutKey = 0x44;
    config.uiAutoScale = false;
    config.uiScaleMultiplier = 1.4;
    config.critEnergyNormalMult = 7.0;
    config.flurryCamera = CameraStyle::Cuts;
    const auto settings = DefaultUserSettings(config);
    POE_CHECK(settings.Key(PanelAction::Skills) == 0x25 && settings.Key(PanelAction::Tree) == 0x26);
    POE_CHECK(settings.Key(PanelAction::Gear) == 0x22 && settings.Key(PanelAction::Maps) == 0x16);
    POE_CHECK(settings.Key(PanelAction::Layout) == 0x44);
    POE_CHECK(!settings.autoScale && settings.scaleMultiplier == 1.4);
    POE_CHECK(settings.critEnergyNormalMult == 7.0);
    POE_CHECK(settings.flurryCamera == CameraStyle::Cuts && DefaultUserSettings({}).flurryCamera == CameraStyle::Film);
    for (const auto* bad : { R"({"version":1,"combat":{"flurryCamera":1}})", R"({"version":1,"combat":{"flurryCamera":"zoom"}})" }) {
        const auto kept = ParseUserSettings(bad, settings);
        POE_CHECK(kept.warnings.size() == 1 && kept.settings.flurryCamera == CameraStyle::Cuts);
    }
    POE_CHECK(MatchingPreset(settings.hud) == HudPreset::Minimal);
    for (std::size_t i = 0; i < kHudPieceCount; ++i) {
        const auto piece = static_cast<HudPiece>(i);
        const bool off = piece == HudPiece::Xp || piece == HudPiece::Shot;
        POE_CHECK(settings.hud[i].when == (off ? HudWhen::Off : HudWhen::Need));
    }
}

POE_TEST("User settings survive a save and load and store only what differs")
{
    const auto defaults = DefaultUserSettings({});
    const auto changed = Changed();
    const auto text = SerializeUserSettings(changed, defaults);
    const auto loaded = ParseUserSettings(text, defaults);
    POE_CHECK(loaded.warnings.empty());
    POE_CHECK(loaded.settings == changed);

    const auto root = json::parse(text);
    POE_CHECK(root["keys"].size() == 3 && !root["keys"].contains("tree"));
    POE_CHECK(root["hud"].size() == 2 && root["hud"].contains("charge") && root["hud"].contains("xp"));
    POE_CHECK(root["combat"] == json({ { "critEnergyNormalMult", 4.5 }, { "flurryCamera", "wide" }, { "hitImpact", false }, { "hitJolt", false } }));
    POE_CHECK(json::parse(SerializeUserSettings(defaults, defaults)) == json({ { "version", 1 } }));

    // 저장하지 않은 단축키는 나중에 바뀐 INI를 따른다
    Config later;
    later.treePanelKey = 0x19;
    POE_CHECK(ParseUserSettings(text, DefaultUserSettings(later)).settings.Key(PanelAction::Tree) == 0x19);
}

POE_TEST("User settings keep the default for every value they cannot use")
{
    const auto defaults = DefaultUserSettings({});
    for (const char* text : { "", "[]", "{", R"({"keys":{"skills":49}})", R"({"version":2,"keys":{"skills":49}})" }) {
        const auto loaded = ParseUserSettings(text, defaults);
        POE_CHECK(loaded.settings == defaults && loaded.warnings.size() == 1);
    }
    const auto loaded = ParseUserSettings(R"({"version":1,
        "keys":{"skills":1,"tree":256,"gear":"O","maps":-1,"jump":57,"layout":68},
        "hud":{"charge":{"x":-5},"shield":{"scale":9},"foe":{"when":"sometimes"},"map":{"y":1e999},
               "level":7,"xp":{"when":"on","color":"red"},"pet":{"x":1},"shot":{"when":"need"}},
        "scale":{"auto":"yes","multiplier":9}})", defaults);
    auto expected = defaults;
    expected.keys[static_cast<std::size_t>(PanelAction::Layout)] = 68;
    At(expected, HudPiece::Shot).when = HudWhen::Need;
    // 1e999는 JSON 수로 읽히지 않으므로 파일 전체가 처음 값이 된다
    POE_CHECK(loaded.settings == defaults && loaded.warnings.size() == 1);

    const auto finite = ParseUserSettings(R"({"version":1,
        "keys":{"skills":1,"tree":256,"gear":"O","maps":-1,"jump":57,"layout":68},
        "hud":{"charge":{"x":-5},"shield":{"scale":9},"foe":{"when":"sometimes"},"map":{"y":1081},
               "level":7,"xp":{"when":"on","color":"red"},"pet":{"x":1},"shot":{"when":"need"}},
        "scale":{"auto":"yes","multiplier":9}})", defaults);
    POE_CHECK(finite.settings == expected);
    POE_CHECK(finite.warnings.size() == 14);

    const auto sections = ParseUserSettings(R"({"version":1,"keys":[],"hud":"none","scale":7,"combat":10})", defaults);
    POE_CHECK(sections.settings == defaults && sections.warnings.size() == 4);
}

POE_TEST("The Cast on Critical energy multiplier takes 1 to 20 and nothing else")
{
    const auto defaults = DefaultUserSettings({});
    POE_CHECK(defaults.critEnergyNormalMult == 10.0);
    for (const char* good : { "1", "2.5", "20" }) {
        const auto ini = LoadConfigFromString("[Meta]\nCritEnergyNormalMult = " + std::string(good) + "\n");
        const auto user = ParseUserSettings(R"({"version":1,"combat":{"critEnergyNormalMult":)" + std::string(good) + "}}", defaults);
        POE_CHECK(ini.warnings.empty() && ini.config.critEnergyNormalMult == std::stod(good));
        POE_CHECK(user.warnings.empty() && user.settings.critEnergyNormalMult == std::stod(good));
    }
    for (const char* bad : { "0", "0.99", "20.5", "-3", "\"many\"" }) {
        const auto ini = LoadConfigFromString("[Meta]\nCritEnergyNormalMult = " + std::string(bad) + "\n");
        const auto user = ParseUserSettings(R"({"version":1,"combat":{"critEnergyNormalMult":)" + std::string(bad) + "}}", defaults);
        POE_CHECK(ini.warnings.size() == 1 && ini.config.critEnergyNormalMult == 10.0);
        POE_CHECK(user.warnings.size() == 1 && user.settings == defaults);
    }
    POE_CHECK(LoadConfigFromString("[Meta]\nCritEnergyMult = 5\n").warnings.size() == 1);
}

POE_TEST("A hotkey cannot be Escape and one key opens one thing")
{
    const auto settings = DefaultUserSettings({});
    POE_CHECK(!IsBindableKey(0) && !IsBindableKey(0x01) && !IsBindableKey(0x100));
    POE_CHECK(IsBindableKey(0x02) && IsBindableKey(0xD2));
    POE_CHECK(KeyOwner(settings, 0x26, PanelAction::Skills) == PanelAction::Tree);
    POE_CHECK(!KeyOwner(settings, 0x26, PanelAction::Tree));
    POE_CHECK(!KeyOwner(settings, 0x31, PanelAction::Tree));
    // 지운 키(0)끼리는 겹치지 않는다
    POE_CHECK(!KeyOwner(settings, 0, PanelAction::Skills));
}

POE_TEST("Keys from the files never leave two actions on one key")
{
    // INI 안에서 겹치면 앞의 것만 남고, Esc는 처음 값으로 돌아간다
    const auto ini = LoadConfigFromString("[UI]\nLayoutKey = 0x25\n[Maps]\nMapPanelKey = 1\n");
    POE_CHECK(ini.config.panelKey == 0x25 && ini.config.layoutKey == 0 && ini.config.mapPanelKey == 0x16);
    POE_CHECK(ini.warnings.size() == 2);

    const auto defaults = DefaultUserSettings({});
    // 사용자가 고른 키가 INI의 키와 겹치면 사용자의 것이 남는다(앞뒤 어느 쪽이든)
    for (const auto& [text, kept, cleared] : { std::tuple{ R"({"version":1,"keys":{"layout":37}})", PanelAction::Layout, PanelAction::Skills },
             std::tuple{ R"({"version":1,"keys":{"skills":38}})", PanelAction::Skills, PanelAction::Tree } }) {
        const auto loaded = ParseUserSettings(text, defaults);
        POE_CHECK(loaded.settings.Key(kept) != 0 && loaded.settings.Key(cleared) == 0 && loaded.warnings.size() == 1);
    }
    // 둘 다 사용자가 골랐으면 앞의 것이 남고, 지운 키끼리는 겹친 것이 아니다
    const auto both = ParseUserSettings(R"({"version":1,"keys":{"tree":49,"gear":49,"maps":0,"layout":0}})", defaults);
    POE_CHECK(both.settings.Key(PanelAction::Tree) == 49 && both.settings.Key(PanelAction::Gear) == 0 && both.warnings.size() == 1);
}

POE_TEST("HUD presets change when pieces show and leave their places alone")
{
    auto settings = Changed();
    const auto before = settings.hud;
    POE_CHECK(!MatchingPreset(settings.hud));
    for (const auto preset : { HudPreset::Minimal, HudPreset::Need, HudPreset::All }) {
        ApplyHudPreset(settings.hud, preset);
        POE_CHECK(MatchingPreset(settings.hud) == preset);
        for (std::size_t i = 0; i < kHudPieceCount; ++i) {
            POE_CHECK(settings.hud[i].x == before[i].x && settings.hud[i].y == before[i].y && settings.hud[i].scale == before[i].scale);
        }
    }
}

POE_TEST("A saved HUD layout is taken whole or not at all")
{
    auto layout = DefaultUserSettings({}).hud;
    const auto before = layout;
    std::string error;
    POE_CHECK(!ReadHudLayout(json::parse(R"({"charge":{"x":10,"y":20,"scale":1,"when":"on"},"foe":{"x":5000}})"), layout, error));
    POE_CHECK(layout == before && error.find("foe") != std::string::npos);
    POE_CHECK(!ReadHudLayout(json::array(), layout, error) && layout == before);
    POE_CHECK(ReadHudLayout(json::parse(R"({"charge":{"x":10,"y":20.5,"scale":0.6,"when":"on"}})"), layout, error));
    POE_CHECK((layout[0] == HudPlacement{ 10.0, 20.5, 0.6, HudWhen::On }));
    POE_CHECK(layout[1] == before[1]);
}

// 미리 보기와 브라우저 시험은 이 파일로 화면을 그린다. 조각의 이름이나 처음 자리를 바꾸면 함께 바꿔야 한다.
POE_TEST("The preview draws the same HUD layout as the game")
{
    std::ifstream in(std::filesystem::path(POE_TEST_DATA_DIR) / "../tools/ui-preview/hud-layout.json", std::ios::binary);
    const auto preview = json::parse(in, nullptr, false);
    const auto actual = HudLayoutJson(DefaultUserSettings({}));
    if (preview != actual) {
        SkyrimPoE::Tests::Fail("hud-layout.json == HudLayoutJson", __FILE__, __LINE__, actual.dump(2));
    }
}
