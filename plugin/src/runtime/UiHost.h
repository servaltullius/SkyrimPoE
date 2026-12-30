#pragma once

// UI 호스트(Magelight UI) 경계(결정 309·311).
// Magelight 헤더는 <windows.h>를 끌어오므로 UiHost.cpp 한 곳에만 두고, 나머지는 이 얇은 함수들만 쓴다.
// 호스트 콜백(이벤트·JS 수신·DOM 준비)은 게임 메인 스레드가 아닐 수 있다. 여기에 넘기는 콜백은
// 원자 플래그를 세우거나 CommandQueue에 맡기는 일만 해야 한다.

#include <cstdint>
#include <string>
#include <string_view>

namespace SkyrimPoE::Runtime::UiHost
{
    enum class AcquireStatus : std::uint8_t
    {
        Ready,    // 모드 등록 완료
        Absent,   // Magelight.dll 없음
        TooOld,   // 요구 판보다 낮음
        Failed,   // 등록 거절(로그에 사유)
    };

    enum class UiModeRequest : std::uint8_t
    {
        Queued,   // 들어가기 예약됨(UiModeEntered/Refused가 뒤따름)
        Busy,     // 다른 모드의 화면이 UI 모드를 쥐고 있음
        Failed,
    };

    // 결정 311: 패널 뷰(패널 레이어, 열 때만 보임)와 HUD 뷰(HUD 레이어, 클릭이 지나감).
    enum class View : std::uint8_t
    {
        Panel = 0,
        Hud = 1,
        Tooltip = 2,
    };

    struct Callbacks
    {
        void (*onDomReady)(View view) = nullptr;      // 그 뷰의 페이지 DOM 준비(다시 불러온 뒤 포함)
        void (*onCommand)(const char* json) = nullptr;  // 페이지 → DLL 명령(인자는 호출 동안만 유효)
        void (*onUiModeEntered)() = nullptr;
        void (*onUiModeExited)() = nullptr;           // 어느 길로든(Esc, 토글 키, 불러오기 경계, 해제) UI 모드가 이 뷰를 떠남
        void (*onUiModeRefused)() = nullptr;
        void (*onTooltipReply)(const char* json) = nullptr;
        void (*onTooltipResize)() = nullptr;
    };

    // 처음 한 번 부른다(kDataLoaded 무렵). 이미 등록됐으면 Ready.
    AcquireStatus Acquire(const Callbacks& callbacks);
    [[nodiscard]] AcquireStatus Status() noexcept;
    [[nodiscard]] std::string HostVersion();
    [[nodiscard]] const char* MinHostVersionText() noexcept;

    // 전체 화면 패널 뷰와 HUD 뷰를 만든다(둘 다 숨김 시작, 이미 있는 뷰는 그대로). 하나라도 실패하면 false, 사유는 로그에.
    bool CreateViews(const std::string& panelPathUtf8, const std::string& hudPathUtf8);
    enum class TooltipCreation { Created, Retry, MissingPage };
    TooltipCreation CreateTooltipView(const std::string& pathUtf8, bool popup);
    void DestroyTooltipView();
    [[nodiscard]] std::uint32_t TooltipDomEpoch() noexcept;
    bool MaskTooltipView(bool masked);
    [[nodiscard]] bool ViewUsable(View which) noexcept;
    [[nodiscard]] bool ViewUsable() noexcept;  // 두 뷰 모두
    [[nodiscard]] std::uint64_t ViewIdForLog(View which) noexcept;

#ifdef POE_TOOLTIP_TEST_HOOKS
    void SetTestFailure(std::string_view view);
    bool TestPageResponds(View which);
    void RemoveTooltipPageHandlersForTest();
#endif
    void Show(View which, bool show);
    // 그 뷰 페이지의 window.<function>(argument)를 부른다. 인자는 JSON 문자열 그대로.
    void Call(View which, const char* function, const char* argument);

    // 게임 장치로 만든 텍스처를 페이지의 그림으로 등록한다(결정 571). 색은 알파를 미리 곱한 sRGB 바이트다.
    // Magelight가 GPU로 그리지 않으면 등록할 수 없다.
    struct PageImage
    {
        std::uint32_t id{ 0 };  // 0 = 실패
        std::string url;
    };
    [[nodiscard]] bool CanAddPageImages() noexcept;
    [[nodiscard]] PageImage AddPageImage(const std::string& name, void* shaderResourceView, std::uint32_t width, std::uint32_t height);
    // 페이지가 더 쓰지 않을 때만 부른다.
    void RemovePageImage(std::uint32_t id);

    // 패널 열기: 게임을 멈추는 UI 모드를 요청한다(아직 실행되지 않은 자기 해제가 있으면 되찾는다).
    UiModeRequest RequestUiMode();
    // 패널 닫기: 들어가기 전이면 요청을 거두고, 들어갔으면(또는 Reclaim으로 유지 중이면) 놓는다.
    void ReleaseUiMode();
    // 패널이 닫혔는데 이 뷰가 UI 모드를 쥐고 남은 경우 놓는다(Tick의 안전망). 놓기를 요청했으면 true.
    bool ReleaseStrayUiMode();
    [[nodiscard]] bool RenderDead() noexcept;      // Magelight가 이 세션 동안 오버레이를 껐음
    [[nodiscard]] bool PageLoadFailed(View which) noexcept;  // 그 뷰의 지금 페이지를 불러오지 못했음
    [[nodiscard]] bool UiModeEntryPending() noexcept; // 요청했지만 아직 들어가지(또는 거절되지) 않았는가
    [[nodiscard]] bool OwnsUiMode() noexcept;        // UI 모드 주인이 이 모드인가(뷰 무관)
    [[nodiscard]] bool ViewHoldsUiMode() noexcept;   // UI 모드를 쥔 뷰가 이 뷰인가
    [[nodiscard]] bool OtherUiModeActive() noexcept; // 다른 모드가 UI 모드를 쥐고 있는가

    // 호스트가 띄우는 메뉴(UI 모드 동안의 MagelightFocus 등)인가. 패널 자동 닫기에서 뺀다.
    [[nodiscard]] bool IsHostMenuName(std::string_view menuName) noexcept;

    // Data/Magelight/SkyrimPoE/views/panel/<fileName>의 절대 경로(UTF-8). 실행 파일 위치에서 구한다.
    [[nodiscard]] std::string ResolvePagePath(std::wstring_view fileName);
}
