#include "PCH.h"
#include "runtime/UiHost.h"

// Magelight 헤더는 <windows.h>를 포함한다. CommonLib(PCH) 다음, 이 파일 안에서만 쓴다.
#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#    define NOMINMAX
#endif
#include "runtime/magelight/MagelightUI_API.h"

#include <atomic>
#include <chrono>
#include <filesystem>

namespace SkyrimPoE::Runtime::UiHost
{
    namespace
    {
        namespace ML = MAGELIGHT_API;

        // 결정 311: Magelight UI 1.10.0 이상. 이보다 새 판에서 생긴 함수는 부르지 않는다(헤더 README 참고).
        constexpr std::uint32_t kMinHostMajor = 1;
        constexpr std::uint32_t kMinHostMinor = 10;
        constexpr std::uint32_t kMinHostPatch = 0;
        constexpr auto kMinHostText = "1.10.0";
        constexpr auto kModId = "SkyrimPoE";
        constexpr auto kDisplayName = "Skyrim PoE";
        constexpr auto kViewName = "panel";

        const ML::MagelightApi4* g_api = nullptr;
        ML::ModId g_mod = 0;
        std::atomic<ML::ViewId> g_view{ 0 };
        std::atomic<AcquireStatus> g_status{ AcquireStatus::Absent };
        bool g_acquireTried = false;
        Callbacks g_callbacks{};
        std::string g_hostVersionText;  // 낮은 판이라 g_api를 비운 뒤에도 안내에 쓴다
        std::atomic_bool g_renderDead{ false };
        std::atomic_bool g_pageLoadFailed{ false };
        // 마지막으로 해제를 요청한 때. 패널이 닫혔는데 UI 모드가 남은 경우의 회수(ReleaseStrayUiMode)를 너무 자주 하지 않게 한다.
        std::atomic<std::int64_t> g_lastReleaseMs{ 0 };

        std::int64_t NowMs() noexcept
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        // 아직 결과(UIModeEntered/Refused)가 오지 않은 우리 UI 모드 요청 수. 요청 하나에 결과 하나가 오고(Reclaim도
        // "switched" Entered로 확인됨), 거둔 요청은 결과가 오지 않는다. 불(bool)로 두면 닫았다 바로 다시 열 때
        // 앞 요청의 늦은 Entered가 새 요청까지 끝난 것으로 만들어, 뒤따른 늦은 Exited에 새 패널이 닫혔다(검수 지적).
        std::atomic<int> g_pendingEntries{ 0 };

        void SettleOnePendingEntry() noexcept
        {
            int current = g_pendingEntries.load(std::memory_order_acquire);
            while (current > 0 &&
                   !g_pendingEntries.compare_exchange_weak(current, current - 1, std::memory_order_acq_rel)) {
            }
        }

        const char* ResultName(ML::Result r) noexcept
        {
            switch (r) {
                case ML::Result::Ok:              return "Ok";
                case ML::Result::HostAbsent:      return "HostAbsent";
                case ML::Result::HostTooOld:      return "HostTooOld";
                case ML::Result::NotReady:        return "NotReady";
                case ML::Result::RenderDead:      return "RenderDead";
                case ML::Result::InvalidView:     return "InvalidView";
                case ML::Result::InvalidMod:      return "InvalidMod";
                case ML::Result::FileNotFound:    return "FileNotFound";
                case ML::Result::Busy:            return "Busy";
                case ML::Result::Denied:          return "Denied";
                case ML::Result::Unsupported:     return "Unsupported";
                case ML::Result::InvalidArgument: return "InvalidArgument";
                case ML::Result::Internal:        return "Internal";
            }
            return "Unknown";
        }

        std::string LastError()
        {
            if (!g_api || g_mod == 0) {
                return {};
            }
            const char* msg = g_api->GetLastErrorMessage(g_mod);
            return msg ? std::string(msg) : std::string{};
        }

        // 호스트 이벤트. GameThread로 등록했지만 SKSE 작업 스레드에서 올 수 있으므로(설계-현황 4장 주 갱신 자리 측정)
        // 여기서는 원자값과 콜백(원자 플래그·큐 적재만 하는 것)만 다룬다.
        void OnHostEvent(const ML::EventData* ev, void*)
        {
            if (!ev) {
                return;
            }
            const auto view = g_view.load(std::memory_order_acquire);
            switch (ev->type) {
                case ML::Event::ViewDomReady:
                case ML::Event::ViewReloaded:
                    if (view != 0 && ev->view == view && g_callbacks.onDomReady) {
                        g_callbacks.onDomReady();
                    }
                    break;
                case ML::Event::ViewLoadFailed:
                    if (view != 0 && ev->view == view) {
                        g_pageLoadFailed.store(true, std::memory_order_release);
                        SKSE::log::error("UiHost: page load failed: {}", ev->detail ? ev->detail : "");
                    }
                    break;
                case ML::Event::UIModeEntered:
                    if (view != 0 && ev->view == view) {
                        SettleOnePendingEntry();
                        if (g_callbacks.onUiModeEntered) {
                            g_callbacks.onUiModeEntered();
                        }
                    }
                    break;
                case ML::Event::UIModeExited:
                    if (view != 0 && ev->view == view && g_callbacks.onUiModeExited) {
                        g_callbacks.onUiModeExited();
                    }
                    break;
                case ML::Event::UIModeRefused:
                    if (view != 0 && ev->view == view) {
                        SettleOnePendingEntry();
                        SKSE::log::warn("UiHost: UI mode refused: {}", ev->detail ? ev->detail : "");
                        if (g_callbacks.onUiModeRefused) {
                            g_callbacks.onUiModeRefused();
                        }
                    }
                    break;
                case ML::Event::FocusDenied:
                    SKSE::log::info("UiHost: '{}' asked for UI mode while the panel holds it.", ev->detail ? ev->detail : "");
                    break;
                case ML::Event::RenderDead:
                    // 이 세션 동안 오버레이가 꺼졌다. 남은 요청 셈을 비우고 뷰를 다시 만들지 않는다.
                    g_renderDead.store(true, std::memory_order_release);
                    g_pendingEntries.store(0, std::memory_order_release);
                    SKSE::log::error("UiHost: Magelight disabled its overlay for this session (render fault).");
                    break;
                default:
                    break;
            }
        }

        void OnPageCommand(ML::ViewId, const char* argument, void*)
        {
            // 렌더(페이지) 스레드. 콜백은 인자를 복사해 CommandQueue에 맡긴다.
            if (argument && g_callbacks.onCommand) {
                g_callbacks.onCommand(argument);
            }
        }
    }

    AcquireStatus Acquire(const Callbacks& callbacks)
    {
        if (g_mod != 0) {
            return AcquireStatus::Ready;
        }
        if (g_acquireTried) {
            return g_status.load(std::memory_order_acquire);
        }
        g_acquireTried = true;
        g_callbacks = callbacks;

        g_api = ML::RequestApi4();
        if (!g_api) {
            g_status.store(AcquireStatus::Absent, std::memory_order_release);
            SKSE::log::error("UiHost: Magelight UI not found (Magelight.dll / API v4). Install Magelight UI {} or newer.",
                kMinHostText);
            return AcquireStatus::Absent;
        }
        g_hostVersionText = g_api->hostVersion ? std::string(g_api->hostVersion) : std::string("?");
        const auto minHost = ML::PackVersion(kMinHostMajor, kMinHostMinor, kMinHostPatch);
        if (g_api->hostVersionNumber < minHost) {
            g_status.store(AcquireStatus::TooOld, std::memory_order_release);
            SKSE::log::error("UiHost: Magelight UI {} is older than the required {}.",
                g_api->hostVersion ? g_api->hostVersion : "?", kMinHostText);
            g_api = nullptr;
            return AcquireStatus::TooOld;
        }

        ML::ModDesc desc{};
        desc.size = sizeof(desc);
        desc.modId = kModId;
        desc.displayName = kDisplayName;
        desc.modVersion = 0;
        desc.minHostVersion = minHost;
        desc.callbackThread = ML::CallbackThread::GameThread;
        desc.onEvent = &OnHostEvent;
        desc.onLog = nullptr;
        desc.user = nullptr;
        desc.sessionName = nullptr;  // 이 모드만의 저장소
        const auto result = g_api->RegisterMod(&desc, &g_mod);
        if (result != ML::Result::Ok || g_mod == 0) {
            g_status.store(result == ML::Result::HostTooOld ? AcquireStatus::TooOld : AcquireStatus::Failed,
                std::memory_order_release);
            SKSE::log::error("UiHost: Magelight RegisterMod('{}') failed: {}.", kModId, ResultName(result));
            g_mod = 0;
            g_api = nullptr;
            return g_status.load(std::memory_order_acquire);
        }
        g_status.store(AcquireStatus::Ready, std::memory_order_release);
        SKSE::log::info("UiHost: registered with Magelight UI {} (gpu={}, pageThread={}).",
            g_api->hostVersion ? g_api->hostVersion : "?", g_api->IsGpuAccelerated(),
            g_api->QueryCapability("pagethread"));
        return AcquireStatus::Ready;
    }

    AcquireStatus Status() noexcept
    {
        return g_status.load(std::memory_order_acquire);
    }

    std::string HostVersion()
    {
        return g_hostVersionText;
    }

    const char* MinHostVersionText() noexcept
    {
        return kMinHostText;
    }

    bool CreateMainView(const std::string& absHtmlPathUtf8)
    {
        if (!g_api || g_mod == 0 || g_renderDead.load(std::memory_order_acquire)) {
            return false;
        }
        if (ViewUsable()) {
            return true;
        }
        ML::ViewDesc desc{};
        desc.size = sizeof(desc);
        desc.name = kViewName;
        desc.htmlPath = absHtmlPathUtf8.c_str();
        desc.anchor = ML::Anchor::TopLeft;
        desc.fullscreen = true;
        desc.clickThrough = false;
        desc.startVisible = false;
        desc.layer = ML::Layer::Panel;
        desc.uiScale = 0.0f;   // 1.0. 배율은 지금처럼 페이지의 CSS transform이 맡는다(결정 311).
        desc.onDomReady = nullptr;  // ViewDomReady 이벤트로 받는다
        ML::ViewId view = 0;
        const auto result = g_api->CreateViewEx(g_mod, &desc, &view);
        if (result != ML::Result::Ok || view == 0) {
            SKSE::log::error("UiHost: CreateViewEx('{}') failed: {} ({}).", absHtmlPathUtf8, ResultName(result), LastError());
            return false;
        }
        // 페이지 명령(닫기 포함)을 받지 못하는 뷰는 쓰지 않는다. 지우고 다음 시도에 다시 만든다.
        if (const auto r = g_api->RegisterJSListenerEx(view, "poeCommand", &OnPageCommand, nullptr); r != ML::Result::Ok) {
            SKSE::log::error("UiHost: RegisterJSListenerEx(poeCommand) failed: {} ({}).", ResultName(r), LastError());
            (void)g_api->DestroyView(view);
            return false;
        }
        // 새 뷰: 예전 뷰의 남은 요청 셈과 실패 표시는 이 뷰와 상관없다.
        g_pendingEntries.store(0, std::memory_order_release);
        g_pageLoadFailed.store(false, std::memory_order_release);
        g_view.store(view, std::memory_order_release);
        // Esc는 페이지가 받아 선택 창 → 검색칸 → 패널 순으로 닫는다(결정 311). PageUp(호스트 토글 키)은 늘 UI 모드를 끝낸다.
        if (const auto r = g_api->SetEscapeCapture(view, true); r != ML::Result::Ok) {
            SKSE::log::warn("UiHost: SetEscapeCapture failed: {}.", ResultName(r));
        }
        // HUD만 보일 때는 빈 곳의 포인터를 아래(다른 모드 화면)로 넘긴다. 패널의 배경막은 요소라 그대로 받는다.
        if (const auto r = g_api->SetViewHitTest(view, ML::kHitTestContent); r != ML::Result::Ok) {
            SKSE::log::warn("UiHost: SetViewHitTest failed: {}.", ResultName(r));
        }
        SKSE::log::info("UiHost: created panel view {} ('{}').", view, absHtmlPathUtf8);
        return true;
    }

    bool ViewUsable() noexcept
    {
        const auto view = g_view.load(std::memory_order_acquire);
        return g_api && view != 0 && g_api->IsViewValid(view);
    }

    std::uint64_t ViewIdForLog() noexcept
    {
        return g_view.load(std::memory_order_acquire);
    }

    void Show(bool show)
    {
        if (ViewUsable()) {
            g_api->ShowView(g_view.load(std::memory_order_acquire), show);
        }
    }

    void Call(const char* function, const char* argument)
    {
        if (ViewUsable() && function) {
            g_api->InteropCall(g_view.load(std::memory_order_acquire), function, argument ? argument : "");
        }
    }

    UiModeRequest RequestUiMode()
    {
        if (!ViewUsable()) {
            return UiModeRequest::Failed;
        }
        // Reclaim: 방금 닫으며 보낸 해제가 아직 실행되지 않았으면 그것을 거두고 UI 모드를 유지한다(다시 열기).
        // 셈은 요청 전에 올린다. 결과 이벤트가 요청 반환보다 먼저 오면 셈이 남아 굳기 때문이다.
        g_pendingEntries.fetch_add(1, std::memory_order_acq_rel);
        const auto result = g_api->RequestUIMode(g_view.load(std::memory_order_acquire),
            ML::kUIModeFlagPause | ML::kUIModeFlagReclaim);
        if (result == ML::Result::Ok) {
            return UiModeRequest::Queued;
        }
        SettleOnePendingEntry();
        if (result == ML::Result::Busy) {
            SKSE::log::info("UiHost: UI mode busy ({}).", LastError());
            return UiModeRequest::Busy;
        }
        SKSE::log::warn("UiHost: RequestUIMode failed: {} ({}).", ResultName(result), LastError());
        return UiModeRequest::Failed;
    }

    void ReleaseUiMode()
    {
        if (!g_api || g_mod == 0) {
            return;
        }
        if (g_pendingEntries.load(std::memory_order_acquire) > 0) {
            // 아직 들어가지 않은 요청이면 거둔다(그 요청의 결과는 오지 않음). Denied는 이미 실행됐다는 뜻이라
            // 결과가 곧 오므로 셈은 그대로 두고 아래에서 놓는다.
            // 거둔 뒤에도 놓기 검사로 내려간다. 닫았다 Reclaim으로 다시 연 요청을 거두면 UI 모드는 그대로 우리 것이다.
            if (g_api->CancelUIModeRequest(g_mod) == ML::Result::Ok) {
                SettleOnePendingEntry();
            }
        }
        if (g_api->GetUIModeOwner() == g_mod) {
            g_lastReleaseMs.store(NowMs(), std::memory_order_release);
            if (const auto r = g_api->ReleaseUIMode(g_mod); r != ML::Result::Ok) {
                SKSE::log::warn("UiHost: ReleaseUIMode failed: {} ({}).", ResultName(r), LastError());
            }
        }
    }

    bool ReleaseStrayUiMode()
    {
        // 패널은 닫혔는데 이 뷰가 UI 모드를 쥐고 있고 기다리는 요청도 없으면 놓는다. 해제는 다음 게임 스레드 작업에서
        // 돌므로 마지막 해제 요청 뒤 1초가 지나야 다시 요청한다.
        if (!g_api || g_mod == 0 || UiModeEntryPending() || !ViewHoldsUiMode()) {
            return false;
        }
        if (NowMs() - g_lastReleaseMs.load(std::memory_order_acquire) < 1000) {
            return false;
        }
        SKSE::log::warn("UiHost: the panel is closed but its view still holds UI mode; releasing it.");
        g_lastReleaseMs.store(NowMs(), std::memory_order_release);
        if (const auto r = g_api->ReleaseUIMode(g_mod); r != ML::Result::Ok) {
            SKSE::log::warn("UiHost: ReleaseUIMode failed: {} ({}).", ResultName(r), LastError());
        }
        return true;
    }

    bool RenderDead() noexcept
    {
        return g_renderDead.load(std::memory_order_acquire);
    }

    bool PageLoadFailed() noexcept
    {
        return g_pageLoadFailed.load(std::memory_order_acquire);
    }

    bool UiModeEntryPending() noexcept
    {
        return g_pendingEntries.load(std::memory_order_acquire) > 0;
    }

    bool OwnsUiMode() noexcept
    {
        return g_api && g_mod != 0 && g_api->GetUIModeOwner() == g_mod;
    }

    bool ViewHoldsUiMode() noexcept
    {
        const auto view = g_view.load(std::memory_order_acquire);
        return g_api && view != 0 && g_api->GetUIModeView() == view;
    }

    bool OtherUiModeActive() noexcept
    {
        if (!g_api) {
            return false;
        }
        const auto owner = g_api->GetUIModeOwner();
        return owner != 0 && owner != g_mod;
    }

    bool IsHostMenuName(std::string_view menuName) noexcept
    {
        return menuName.starts_with("Magelight");
    }

    std::string ResolvePagePath()
    {
        std::wstring buffer(MAX_PATH, L'\0');
        for (;;) {
            const DWORD len = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
            if (len == 0) {
                return {};
            }
            if (len < buffer.size()) {
                buffer.resize(len);
                break;
            }
            buffer.resize(buffer.size() * 2);
        }
        const auto path = std::filesystem::path(buffer).parent_path() / L"Data" / L"Magelight" / L"SkyrimPoE" /
            L"views" / L"panel" / L"index.html";
        const auto u8 = path.u8string();
        return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
    }
}
