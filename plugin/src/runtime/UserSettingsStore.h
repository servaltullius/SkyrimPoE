#pragma once

#include "core/UserSettings.h"

#include <functional>
#include <memory>
#include <string>

// 게임 안에서 바꾼 설정(결정 556)을 들고 있다가 파일에 남긴다.
// 읽기는 어느 스레드에서나 잠금 없이 스냅숏을 받는다. 바꾸기는 Update 하나로만 한다.
namespace SkyrimPoE::Runtime::UserSettingsStore
{
    using Snapshot = std::shared_ptr<const Core::UserSettings>;

    inline constexpr auto kPath = "Data/SKSE/Plugins/SkyrimPoE_User.json";

    // INI를 읽은 뒤 한 번 부른다. 사용자 파일이 없으면 INI 값 그대로다.
    void Load(const Core::Config& config);
    [[nodiscard]] Snapshot Get() noexcept;       // Load 전에는 단축키가 없는 빈 설정
    [[nodiscard]] Snapshot Defaults() noexcept;  // INI가 정한 처음 값

    // 바꾼 값은 바로 쓰이고 파일에도 적힌다. 파일을 쓰지 못하면 false(값은 게임을 끌 때까지 유지).
    bool Update(const std::function<void(Core::UserSettings&)>& change);
    [[nodiscard]] bool LastWriteFailed() noexcept;

    // 화면에 보일 키 이름(예: "L"). 0이거나 이름이 없으면 빈 글이다.
    [[nodiscard]] std::string KeyLabel(std::uint32_t key);
    [[nodiscard]] std::string KeyLabel(Core::PanelAction action);
}
