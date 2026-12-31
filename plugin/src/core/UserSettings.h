#pragma once

#include "core/Types.h"

#include <array>
#include <cstdint>
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// 게임 안에서 바꾸는 설정(결정 555·556·572): 패널 단축키, 게임 중 표시(HUD)의 조각 배치, 화면 배율, 전투 배율.
// INI가 처음 값이고, 사용자가 처음 값과 다르게 바꾼 것만 따로 된 파일에 남긴다. 스카이림 API를 쓰지 않는다.
namespace SkyrimPoE::Core
{
    enum class PanelAction : std::uint8_t { Skills, Tree, Gear, Maps, Layout };
    inline constexpr std::size_t kPanelActionCount = 5;

    enum class HudPiece : std::uint8_t { Charge, Shield, Foe, Charm, Level, Map, Xp, Shot };
    inline constexpr std::size_t kHudPieceCount = 8;

    enum class HudWhen : std::uint8_t { Off, Need, On };
    enum class HudPreset : std::uint8_t { Minimal, Need, All };

    inline constexpr double kHudRefWidth = 1920.0;
    inline constexpr double kHudRefHeight = 1080.0;
    inline constexpr double kHudMinScale = 0.6;
    inline constexpr double kHudMaxScale = 2.0;
    inline constexpr double kUiMinMultiplier = 0.5;
    inline constexpr double kUiMaxMultiplier = 3.0;
    inline constexpr double kMinCritEnergyMult = 1.0;   // 원작 식 그대로
    inline constexpr double kMaxCritEnergyMult = 20.0;  // 보스와 같은 에너지

    // x, y는 1920×1080에서 본 조각 가운데의 자리다. 다른 화면에서는 가로와 세로에 비례해 옮긴다.
    struct HudPlacement
    {
        double x = 0.0;
        double y = 0.0;
        double scale = 1.0;
        HudWhen when = HudWhen::Need;

        [[nodiscard]] bool operator==(const HudPlacement&) const noexcept = default;
    };

    using HudLayout = std::array<HudPlacement, kHudPieceCount>;

    struct PanelActionInfo
    {
        std::string_view id;
        const char* nameKo;
        const char* nameEn;
    };

    struct HudPieceInfo
    {
        std::string_view id;
        const char* nameKo;
        const char* nameEn;
        const char* needKo;  // "필요할 때"가 언제인지
        const char* needEn;
        const char* onKo;    // "늘"이 언제인지
        const char* onEn;
        HudPlacement home;
    };

    [[nodiscard]] const std::array<PanelActionInfo, kPanelActionCount>& PanelActions() noexcept;
    [[nodiscard]] const std::array<HudPieceInfo, kHudPieceCount>& HudPieces() noexcept;

    struct UserSettings
    {
        std::array<std::uint32_t, kPanelActionCount> keys{};  // DirectInput 스캔 코드, 0은 없음
        HudLayout hud{};
        bool autoScale = true;
        double scaleMultiplier = 1.0;
        double critEnergyNormalMult = 1.0;  // 치명타 시 시전이 일반 적에게서 얻는 에너지의 배율
        CameraStyle flurryCamera = CameraStyle::Film;  // 내장 적출의 연타 동안 카메라를 두는 방식
        bool hitImpact = true;              // 스킬에 맞은 적의 피와 타격음
        bool hitJolt = true;                // 스킬에 맞은 적의 몸이 밀린다

        [[nodiscard]] std::uint32_t Key(PanelAction action) const noexcept { return keys[static_cast<std::size_t>(action)]; }
        [[nodiscard]] bool operator==(const UserSettings&) const noexcept = default;
    };

    [[nodiscard]] UserSettings DefaultUserSettings(const Config& config);

    // 0(없음)은 여기서 묻지 않는다. Esc는 패널을 닫는 키라 쓸 수 없다.
    [[nodiscard]] bool IsBindableKey(std::uint32_t key) noexcept;
    // 이 키를 이미 쓰는 다른 동작
    [[nodiscard]] std::optional<PanelAction> KeyOwner(
        const UserSettings& settings, std::uint32_t key, PanelAction except) noexcept;

    [[nodiscard]] HudWhen PresetWhen(HudPreset preset, HudPiece piece) noexcept;
    void ApplyHudPreset(HudLayout& layout, HudPreset preset) noexcept;
    [[nodiscard]] std::optional<HudPreset> MatchingPreset(const HudLayout& layout) noexcept;

    // 화면(HUD 뷰와 화면 배치)에 보내는 배치. 이름과 설명, 처음 자리까지 담는다.
    [[nodiscard]] nlohmann::json HudLayoutJson(const UserSettings& settings);
    // { "charge": { "x": .., "y": .., "scale": .., "when": ".." }, … } 꼴을 읽는다. 없는 조각과 값은 그대로 둔다.
    // 하나라도 틀리면 layout을 바꾸지 않고 error에 이유를 적는다.
    [[nodiscard]] bool ReadHudLayout(const nlohmann::json& pieces, HudLayout& layout, std::string& error);

    struct UserSettingsLoadResult
    {
        UserSettings settings;
        std::vector<std::string> warnings;
    };

    // 읽지 못한 값은 처음 값으로 두고 경고를 남긴다. 나중에 바뀐 INI의 키가 사용자가 고른 키와 겹치면 INI 쪽 키를 비운다.
    [[nodiscard]] UserSettingsLoadResult ParseUserSettings(std::string_view text, const UserSettings& defaults);
    // 처음 값과 다른 것만 적는다.
    [[nodiscard]] std::string SerializeUserSettings(const UserSettings& settings, const UserSettings& defaults);
}
