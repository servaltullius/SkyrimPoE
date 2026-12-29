#pragma once

// SKSE Menu Framework(넥서스 120352)에 거는 설정 메뉴(결정 556). 단축키, 게임 중 표시, 화면 배율을 바꾼다.
// 선택 연동이다. 프레임워크가 없으면 Install이 아무것도 하지 않고 나머지는 모두 false다.
namespace SkyrimPoE::Runtime::SettingsMenu
{
    void Install();  // kDataLoaded에서 한 번
    [[nodiscard]] bool IsInstalled() noexcept;

    // 프레임워크의 창이 열려 게임 입력을 막고 있는가
    [[nodiscard]] bool IsBlockingInput();

    // 메뉴에서 "화면 배치 열기"를 눌렀고 메뉴가 닫혔으면 한 번만 true다(주 갱신 스레드).
    [[nodiscard]] bool TakeLayoutRequest();
}
