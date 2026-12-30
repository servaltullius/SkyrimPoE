#pragma once

// 장비 탭에 보이는 그림(결정 571): 게임이 가진 장비 3D를 인벤토리와 같은 방식으로 화면 밖에 그려 찍는다.
// 모든 함수는 메인 스레드에서만 부른다.

#include <optional>
#include <string>
#include <vector>

namespace SkyrimPoE::Runtime::GearPictures
{
    // 찍기를 맡을 메뉴의 이름. 패널은 이 메뉴가 열려도 닫히지 않는다.
    inline constexpr std::string_view kMenuName = "SkyrimPoEGearPictures";

    void Install();
    // 가진 장비를 먼저 찍을 순서로 알린다. 이미 찍은 것은 다시 찍지 않는다.
    void SetOwned(std::vector<RE::FormID> forms);
    // 페이지가 지금 보이는 장비를 알린다. 보관 한도보다 많이 가졌어도 이것부터 찍는다.
    void SetShown(std::vector<RE::FormID> forms);
    // visible이면(장비 탭이 보이면) 남은 것을 찍고, 아니면 멈춘다.
    void Tick(bool visible);
    // 페이지에 새로 알릴 것이 있으면 JSON을 준다: { live, ready: { 폼 ID: { big, small } }, failed: [폼 ID] }
    [[nodiscard]] std::optional<std::string> TakeUpdate();
    // 페이지를 새로 열었거나 다시 불러왔으면 다음 TakeUpdate가 전부 다시 준다.
    void ResendAll();
}
