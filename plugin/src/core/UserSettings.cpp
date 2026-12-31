#include "core/UserSettings.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <nlohmann/json.hpp>
#include <utility>

namespace SkyrimPoE::Core
{
    namespace
    {
        using json = nlohmann::json;

        constexpr int kFileVersion = 1;
        constexpr std::uint32_t kEscapeKey = 0x01;
        constexpr std::array<std::string_view, 3> kWhenNames = { "off", "need", "on" };

        constexpr std::array<PanelActionInfo, kPanelActionCount> kActions = { {
            { "skills", "스킬 및 젬", "Skills and gems" },
            { "tree", "패시브 트리", "Passive tree" },
            { "gear", "장비·제작", "Gear and crafting" },
            { "maps", "지도 장치", "Map device" },
            { "layout", "화면 배치", "Screen layout" },
        } };

        constexpr std::array<HudPieceInfo, kHudPieceCount> kPieces = { {
            { "charge", "충전과 주입", "Charges and infusions",
                "가지고 있을 때. 처음 얻으면 이름도 3초", "While you have any. New ones show a name for 3 s",
                "늘 보입니다", "Always",
                { 960, 964, 1.0, HudWhen::Need } },
            { "shield", "내 에너지 보호막", "Your energy shield",
                "줄어들었을 때", "While it is below full",
                "보호막이 있으면 늘 보입니다", "Whenever you have a shield",
                { 960, 1008, 1.0, HudWhen::Need } },
            { "foe", "적의 에너지 보호막", "Enemy energy shield",
                "보호막이 있는 적과 싸울 때", "While you fight an enemy with a shield",
                "보호막이 있는 적을 볼 때마다", "Whenever you look at an enemy with a shield",
                { 960, 134, 1.0, HudWhen::Need } },
            { "charm", "호신부", "Charms",
                "발동해 있는 동안", "While one is active",
                "찬 호신부의 충전을 늘 보입니다", "Always, with charges",
                { 960, 912, 1.0, HudWhen::Need } },
            { "level", "레벨 상승", "Level up",
                "오른 뒤 4초", "For 4 s after a level",
                "늘 보입니다", "Always",
                { 960, 196, 1.0, HudWhen::Need } },
            { "map", "지도", "Map",
                "들어갈 때와 바뀔 때 4초", "For 4 s on entry and on changes",
                "지도를 연 동안 늘 보입니다", "While a map is open",
                { 1720, 56, 1.0, HudWhen::Need } },
            { "xp", "경험치", "Experience",
                "얻은 뒤 2초", "For 2 s after a gain",
                "늘 보입니다", "Always",
                { 960, 1050, 1.0, HudWhen::Off } },
            { "shot", "최근 활 발사", "Last bow shot",
                "쏘거나 맞힌 뒤 2초", "For 2 s after a shot or a hit",
                "마지막 발사를 늘 보입니다", "Always shows the last shot",
                { 1090, 580, 1.0, HudWhen::Off } },
        } };

        bool ReadNumber(const json& value, double low, double high, double& out)
        {
            if (!value.is_number()) {
                return false;
            }
            const double number = value.get<double>();
            if (!std::isfinite(number) || number < low || number > high) {
                return false;
            }
            out = number;
            return true;
        }

        bool ReadPlacement(const json& value, HudPlacement& placement)
        {
            if (!value.is_object()) {
                return false;
            }
            HudPlacement read = placement;
            for (const auto& [key, field] : value.items()) {
                if (key == "x") {
                    if (!ReadNumber(field, 0.0, kHudRefWidth, read.x)) return false;
                } else if (key == "y") {
                    if (!ReadNumber(field, 0.0, kHudRefHeight, read.y)) return false;
                } else if (key == "scale") {
                    if (!ReadNumber(field, kHudMinScale, kHudMaxScale, read.scale)) return false;
                } else if (key == "when") {
                    const auto found = field.is_string()
                        ? std::ranges::find(kWhenNames, field.get_ref<const std::string&>()) : kWhenNames.end();
                    if (found == kWhenNames.end()) return false;
                    read.when = static_cast<HudWhen>(found - kWhenNames.begin());
                } else {
                    return false;
                }
            }
            placement = read;
            return true;
        }

        json PlacementJson(const HudPlacement& placement)
        {
            return { { "x", placement.x }, { "y", placement.y }, { "scale", placement.scale },
                { "when", kWhenNames[static_cast<std::size_t>(placement.when)] } };
        }

        // 한 키는 한 동작만 연다. 사용자가 고른 키를 남기고, 둘 다 골랐거나 둘 다 처음 값이면 앞 동작을 남긴다.
        void DropSharedKeys(UserSettings& settings, const UserSettings& defaults, std::vector<std::string>& warnings)
        {
            auto& keys = settings.keys;
            for (std::size_t later = 1; later < keys.size(); ++later) {
                for (std::size_t first = 0; first < later; ++first) {
                    if (keys[later] == 0 || keys[first] != keys[later]) {
                        continue;
                    }
                    const bool keepLater = keys[first] == defaults.keys[first] && keys[later] != defaults.keys[later];
                    const auto [kept, dropped] = keepLater ? std::pair{ later, first } : std::pair{ first, later };
                    warnings.push_back("Cleared the '" + std::string(kActions[dropped].id) + "' key because '" +
                        std::string(kActions[kept].id) + "' uses the same one.");
                    keys[dropped] = 0;
                }
            }
        }

        template <class Infos>
        std::optional<std::size_t> IndexOf(const Infos& infos, std::string_view id)
        {
            const auto found = std::ranges::find(infos, id, &Infos::value_type::id);
            if (found == infos.end()) {
                return std::nullopt;
            }
            return static_cast<std::size_t>(found - infos.begin());
        }
    }

    const std::array<PanelActionInfo, kPanelActionCount>& PanelActions() noexcept { return kActions; }
    const std::array<HudPieceInfo, kHudPieceCount>& HudPieces() noexcept { return kPieces; }

    UserSettings DefaultUserSettings(const Config& config)
    {
        UserSettings settings;
        settings.keys = { config.panelKey, config.treePanelKey, config.gearPanelKey, config.mapPanelKey, config.layoutKey };
        for (std::size_t i = 0; i < kHudPieceCount; ++i) {
            settings.hud[i] = kPieces[i].home;
        }
        settings.autoScale = config.uiAutoScale;
        settings.scaleMultiplier = config.uiScaleMultiplier;
        settings.critEnergyNormalMult = config.critEnergyNormalMult;
        settings.flurryCamera = config.flurryCamera;
        settings.hitImpact = config.hitImpact;
        settings.hitJolt = config.hitJolt;
        return settings;
    }

    bool IsBindableKey(std::uint32_t key) noexcept
    {
        return key != 0 && key != kEscapeKey && key <= 0xFF;
    }

    std::optional<PanelAction> KeyOwner(const UserSettings& settings, std::uint32_t key, PanelAction except) noexcept
    {
        for (std::size_t i = 0; key != 0 && i < kPanelActionCount; ++i) {
            const auto action = static_cast<PanelAction>(i);
            if (action != except && settings.keys[i] == key) {
                return action;
            }
        }
        return std::nullopt;
    }

    HudWhen PresetWhen(HudPreset preset, HudPiece piece) noexcept
    {
        switch (preset) {
            case HudPreset::Need: return HudWhen::Need;
            case HudPreset::All: return HudWhen::On;
            default: return kPieces[static_cast<std::size_t>(piece)].home.when;
        }
    }

    void ApplyHudPreset(HudLayout& layout, HudPreset preset) noexcept
    {
        for (std::size_t i = 0; i < kHudPieceCount; ++i) {
            layout[i].when = PresetWhen(preset, static_cast<HudPiece>(i));
        }
    }

    std::optional<HudPreset> MatchingPreset(const HudLayout& layout) noexcept
    {
        for (const auto preset : { HudPreset::Minimal, HudPreset::Need, HudPreset::All }) {
            HudLayout candidate = layout;
            ApplyHudPreset(candidate, preset);
            if (candidate == layout) {
                return preset;
            }
        }
        return std::nullopt;
    }

    json HudLayoutJson(const UserSettings& settings)
    {
        json pieces = json::array();
        for (std::size_t i = 0; i < kHudPieceCount; ++i) {
            json piece = PlacementJson(settings.hud[i]);
            piece["id"] = kPieces[i].id;
            piece["name"] = kPieces[i].nameKo;
            piece["need"] = kPieces[i].needKo;
            piece["on"] = kPieces[i].onKo;
            piece["home"] = PlacementJson(kPieces[i].home);
            pieces.push_back(std::move(piece));
        }
        return { { "pieces", std::move(pieces) },
            { "uiScale", { { "auto", settings.autoScale }, { "multiplier", settings.scaleMultiplier } } } };
    }

    bool ReadHudLayout(const json& pieces, HudLayout& layout, std::string& error)
    {
        if (!pieces.is_object()) {
            error = "pieces is not an object";
            return false;
        }
        HudLayout read = layout;
        for (const auto& [id, value] : pieces.items()) {
            const auto index = IndexOf(kPieces, id);
            if (!index || !ReadPlacement(value, read[*index])) {
                error = "invalid HUD piece '" + id + "'";
                return false;
            }
        }
        layout = read;
        return true;
    }

    UserSettingsLoadResult ParseUserSettings(std::string_view text, const UserSettings& defaults)
    {
        UserSettingsLoadResult result{ defaults, {} };
        const json root = json::parse(text, nullptr, false);
        if (!root.is_object() || root.value("version", json{}) != kFileVersion) {
            result.warnings.emplace_back("User settings file is not a version 1 object; using the INI values.");
            return result;
        }
        auto& settings = result.settings;
        const auto section = [&](const char* name) -> const json* {
            const auto found = root.find(name);
            if (found == root.end()) {
                return nullptr;
            }
            if (!found->is_object()) {
                result.warnings.push_back("Ignored user section '" + std::string(name) + "'.");
                return nullptr;
            }
            return &*found;
        };
        if (const auto* keys = section("keys")) {
            for (const auto& [id, value] : keys->items()) {
                const auto index = IndexOf(kActions, id);
                const auto key = value.is_number_unsigned() ? value.get<std::uint64_t>() : 0x100u;
                if (!index || key > 0xFF || (key != 0 && !IsBindableKey(static_cast<std::uint32_t>(key)))) {
                    result.warnings.push_back("Ignored user key '" + id + "'.");
                    continue;
                }
                settings.keys[*index] = static_cast<std::uint32_t>(key);
            }
        }
        DropSharedKeys(settings, defaults, result.warnings);
        if (const auto* hud = section("hud")) {
            for (const auto& [id, value] : hud->items()) {
                const auto index = IndexOf(kPieces, id);
                if (!index || !ReadPlacement(value, settings.hud[*index])) {
                    result.warnings.push_back("Ignored user HUD piece '" + id + "'.");
                }
            }
        }
        if (const auto* scale = section("scale")) {
            if (const auto field = scale->find("auto"); field != scale->end()) {
                if (field->is_boolean()) settings.autoScale = field->get<bool>();
                else result.warnings.emplace_back("Ignored user scale 'auto'.");
            }
            if (const auto field = scale->find("multiplier"); field != scale->end() &&
                !ReadNumber(*field, kUiMinMultiplier, kUiMaxMultiplier, settings.scaleMultiplier)) {
                result.warnings.emplace_back("Ignored user scale 'multiplier'.");
            }
        }
        if (const auto* combat = section("combat")) {
            if (const auto field = combat->find("critEnergyNormalMult"); field != combat->end() &&
                !ReadNumber(*field, kMinCritEnergyMult, kMaxCritEnergyMult, settings.critEnergyNormalMult)) {
                result.warnings.emplace_back("Ignored user combat 'critEnergyNormalMult'.");
            }
            const auto flag = [&](const char* name, bool& value) {
                const auto field = combat->find(name);
                if (field == combat->end()) return;
                if (field->is_boolean()) value = field->get<bool>();
                else result.warnings.push_back(std::format("Ignored user combat '{}'.", name));
            };
            if (const auto field = combat->find("flurryCamera"); field != combat->end()) {
                const auto style = field->is_string() ? CameraStyleOf(field->get_ref<const std::string&>()) : std::nullopt;
                if (style) settings.flurryCamera = *style;
                else result.warnings.emplace_back("Ignored user combat 'flurryCamera'.");
            }
            flag("hitImpact", settings.hitImpact);
            flag("hitJolt", settings.hitJolt);
        }
        return result;
    }

    std::string SerializeUserSettings(const UserSettings& settings, const UserSettings& defaults)
    {
        json root{ { "version", kFileVersion } };
        for (std::size_t i = 0; i < kPanelActionCount; ++i) {
            if (settings.keys[i] != defaults.keys[i]) {
                root["keys"][std::string(kActions[i].id)] = settings.keys[i];
            }
        }
        for (std::size_t i = 0; i < kHudPieceCount; ++i) {
            if (settings.hud[i] != defaults.hud[i]) {
                root["hud"][std::string(kPieces[i].id)] = PlacementJson(settings.hud[i]);
            }
        }
        if (settings.autoScale != defaults.autoScale) {
            root["scale"]["auto"] = settings.autoScale;
        }
        if (settings.scaleMultiplier != defaults.scaleMultiplier) {
            root["scale"]["multiplier"] = settings.scaleMultiplier;
        }
        if (settings.critEnergyNormalMult != defaults.critEnergyNormalMult) {
            root["combat"]["critEnergyNormalMult"] = settings.critEnergyNormalMult;
        }
        if (settings.flurryCamera != defaults.flurryCamera) {
            root["combat"]["flurryCamera"] = NameOf(settings.flurryCamera);
        }
        if (settings.hitImpact != defaults.hitImpact) {
            root["combat"]["hitImpact"] = settings.hitImpact;
        }
        if (settings.hitJolt != defaults.hitJolt) {
            root["combat"]["hitJolt"] = settings.hitJolt;
        }
        return root.dump(2) + "\n";
    }
}
