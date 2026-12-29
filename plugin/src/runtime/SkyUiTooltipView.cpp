#include "PCH.h"
#include "runtime/TooltipProbe.h"

#include "core/ContentFeatures.h"
#include "core/Types.h"
#include "runtime/SaveLoad.h"
#include "runtime/UiHost.h"
#include "runtime/UserSettingsStore.h"
#include "runtime/SkyUiTooltip.h"
#include "runtime/GridProvider.h"
#include "core/StatEngine.h"

namespace SkyrimPoE::Runtime::SkyUiTooltip
{
    using namespace TooltipProbe;
    namespace
    {
        using json = nlohmann::json;
        using Core::TooltipProbe::RequestId;
        using Clock = std::chrono::steady_clock;
        constexpr auto kView = UiHost::View::Tooltip;
        constexpr auto kPoll = std::chrono::milliseconds(100);
        constexpr auto kReadyLimit = std::chrono::seconds(10);
        constexpr auto kMeasureLimit = std::chrono::seconds(2);
        constexpr auto kCreateRetryDelay = std::chrono::milliseconds(250);
        constexpr std::array kMenus{Menu::Inventory, Menu::Container, Menu::Barter, Menu::Gift};

        struct Reply
        {
            RequestId id;
            double width = 0;
            double height = 0;
            double device = 0;
            double ui = 0;
            double combined = 0;
            double cssWidth = 0;
            double cssHeight = 0;
            json observation;
            std::vector<double> lineHeights;
            Clock::time_point received;
        };

        struct Pending
        {
            RequestId id;
            Clock::time_point sent;
        };

        std::atomic<bool> enabled = false;
        Core::Config settings;
        bool popup = false;
        using Core::SkyTooltip::Side;
        using Core::TooltipProbe::PixelRect;
        Core::SkyTooltip::CardContent card;
        Core::SkyTooltip::CardContent visibleCard;
        std::size_t omitted{};
        double maxPixelWidth{};
        bool minimumCard{};
        bool waitForStableGeometry{};
        std::optional<PixelRect> lastSent;
        Side previousSide = Side::None;
        RequestId displayed{};
        json applied;
        json expectedPlacement;
        std::uint32_t measureSerial{};
        std::optional<Reply> heldReply;
        bool observe{};
        bool holdNextMeasurement = false;
        unsigned discarded = 0;
        struct Timer
        {
            double total{}, maximum{};
            unsigned count{};
            void add(double ms)
            {
                total += ms;
                maximum = std::max(maximum, ms);
                ++count;
            }
            std::string report() const
            {
                return std::format("{:.3f}/{:.3f}", total / std::max(1u, count), maximum);
            }
        };
        Core::SkyTooltip::Geometry lastGeometry;
        Core::SkyTooltip::Geometry measuredGeometry;
        double movieScaleX{}, movieScaleY{};
        bool mouseDriven{};
        std::array<Timer, 9> times;
        Clock::time_point reportSince{};
        json UiScale()
        {
            const auto user = UserSettingsStore::Get();
            return {{"auto", user->autoScale}, {"multiplier", user->scaleMultiplier}};
        }

        double Milliseconds(Clock::duration d)
        {
            return std::chrono::duration<double, std::milli>(d).count();
        }

        bool disabledForWorld = false;
        bool permanentlyDisabled = false;
        Clock::time_point nextCreate{};
        // Magelight loads pages only once its renderer runs in a loaded world, so the first DOM
        // deadline starts at the first in-world tick that waits for it, not when the view was made.
        Clock::time_point domWaitStart{};
        std::uint32_t viewDomBase{};
        std::atomic<bool> worldReady = false;
        std::atomic<std::uint32_t> world = 1;
        std::atomic<bool> displayResized = false;
        std::atomic<bool> viewShown = false;
        std::atomic<bool> blankViewShown = false;
        bool wakeMasked = false;  // viewMutex
        std::atomic<std::uint32_t> publishedChallenge = 0;
        std::mutex viewMutex;
        std::mutex replyMutex;
        std::vector<Reply> replies;
        std::atomic<bool> repliesQueued = false;

        // 하위 비트의 열림 여부와 회차를 같이 게시한다.
        std::array<std::atomic<std::uint64_t>, kMenus.size()> menuState{};
        std::atomic<std::uint32_t> nextMenuEpoch = 0;
        std::optional<Menu> activeMenu;
        std::uint32_t activeMenuEpoch = 0;
        std::atomic<std::uint32_t> stackEpoch{};
        std::uint32_t lastStackEpoch{};
        bool lastPrismaOpen{};
        bool loggedIme = false;
        std::uint32_t lastWorld = 0;
        std::uint32_t seenDomEpoch = 0;
        Core::SkyTooltip::PageHandshake page;
        std::uint32_t content = 0;
        std::uint32_t measuredWorld = 0;
        Clock::time_point nextRead{};
        std::optional<Pending> pending;
        json measuredContent;
        json measurement;
        json lastBlockedStack;
#ifdef POE_TOOLTIP_TEST_HOOKS
        TestRecovery testRecovery;
#endif

        std::uint64_t NewMenuState(bool open)
        {
            return (static_cast<std::uint64_t>(++nextMenuEpoch) << 1) | static_cast<std::uint64_t>(open);
        }

        std::uint32_t MenuEpoch(Menu menu)
        {
            return static_cast<std::uint32_t>(menuState[static_cast<std::size_t>(menu)].load() >> 1);
        }

        class MenuSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
          public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* event,
                                                  RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (event) {
                    ++stackEpoch;
                    for (std::size_t i = 0; i < kMenus.size(); ++i) {
                        if (event->menuName == MenuName(kMenus[i])) menuState[i].store(NewMenuState(event->opening));
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        void Send(const char* function, const json& message)
        {
            const auto arg = message.dump(-1, ' ', false, json::error_handler_t::replace);
            UiHost::Call(kView, function, arg.c_str());
        }

        void HideView(bool keepAwake = false)
        {
            if (viewShown.exchange(false)) {
                UiHost::Call(kView, "poeTooltipHide", "{}");
                UiHost::Show(kView, false);
            } else if (blankViewShown && !keepAwake) {
                UiHost::Show(kView, false);
                blankViewShown = false;
            }
        }

        void Hide(bool keepAwake = false)
        {
            std::scoped_lock lock(viewMutex);
            HideView(keepAwake);
        }

        void HideBlankView()
        {
            if (blankViewShown.load()) Hide();
        }

        void Cancel()
        {
            pending.reset();
            lastSent.reset();
            displayed = {};
            applied = nullptr;
            expectedPlacement = nullptr;
            maxPixelWidth = 0;
            omitted = 0;
            minimumCard = false;
            waitForStableGeometry = false;
            measuredContent = nullptr;
            measurement = nullptr;
        }

        void InvalidatePage()
        {
            page.Invalidate();
            publishedChallenge.store(0);
        }

        unsigned RetryView(std::string_view reason)
        {
            const auto attempt = page.Retry();
#ifdef POE_TOOLTIP_TEST_HOOKS
            if (!attempt) testRecovery.disableReason = reason;
            else if (reason == "create") ++testRecovery.creationRetries;
#endif
            Record({{"kind", attempt ? "viewRetry" : "viewDisabledForWorld"}, {"reason", reason},
                    {"view", UiHost::ViewIdForLog(kView)}, {"world", world.load()}, {"attempt", attempt}});
            if (!attempt) {
                Hide();
                disabledForWorld = true;
            }
            return attempt;
        }

        void DiscardView(Clock::time_point now)
        {
            UiHost::DestroyTooltipView();
            wakeMasked = false;
            nextCreate = now + kCreateRetryDelay;
        }

        void RecreateView(std::string_view reason, Clock::time_point now)
        {
            Cancel();
            InvalidatePage();
            RetryView(reason);
            std::scoped_lock lock(viewMutex);
            HideView();
            DiscardView(now);
        }

        void WakeView(std::string_view reason, Clock::time_point now, std::uint32_t worldId)
        {
            Cancel();
            InvalidatePage();
            const auto attempt = RetryView(reason);
            if (!attempt) return;
            std::scoped_lock lock(viewMutex);
            if (!worldReady.load() || worldId != world.load()) return;
            if (!UiHost::MaskTooltipView(true)) {
                Record({{"kind", "viewWake"}, {"reason", reason}, {"view", UiHost::ViewIdForLog(kView)},
                        {"world", worldId}, {"attempt", attempt}, {"masked", false}});
                HideView();
                DiscardView(now);
                return;
            }
            wakeMasked = true;
            viewShown.store(false);
            // Keep any cached texture covered until the current page has content to display.
            UiHost::Call(kView, "poeTooltipHide", "{}");
            UiHost::Show(kView, true);
            blankViewShown = true;
#ifdef POE_TOOLTIP_TEST_HOOKS
            if (reason == "pageTimeout") ++testRecovery.helloWakes;
#endif
            Record({{"kind", "viewWake"}, {"reason", reason}, {"view", UiHost::ViewIdForLog(kView)},
                    {"dom", UiHost::TooltipDomEpoch()}, {"world", worldId}, {"attempt", attempt}});
        }

        bool ShowContent(std::unique_lock<std::mutex>& lock)
        {
            if (wakeMasked) {
                if (!UiHost::MaskTooltipView(false)) {
                    lock.unlock();
                    RecreateView("unmask", Clock::now());
                    return false;
                }
                wakeMasked = false;
            }
            const bool alreadyVisible = blankViewShown.exchange(false);
            if (!viewShown.exchange(true) && !alreadyVisible) UiHost::Show(kView, true);
            return true;
        }

        std::uint32_t Counter(const json& object, const char* key)
        {
            const auto it = object.find(key);
            if (it == object.end() || !it->is_number_unsigned()) return 0;
            const auto number = it->get<std::uint64_t>();
            return number <= std::numeric_limits<std::uint32_t>::max() ? static_cast<std::uint32_t>(number) : 0;
        }

        double Positive(const json& object, const char* key)
        {
            const auto it = object.find(key);
            if (it == object.end() || !it->is_number()) return 0;
            const auto number = it->get<double>();
            return std::isfinite(number) && number > 0 ? number : 0;
        }

        json Id(const RequestId& id)
        {
            return {{"world", id.world},
                    {"menu", id.menu},
                    {"page", id.page},
                    {"content", id.content},
                    {"measure", id.measure}};
        }

        struct TopMenuResult
        {
            std::optional<Menu> menu;
            json stack = json::array();
        };

        TopMenuResult TopMenu(bool prismaOpen, bool recordStack)
        {
            TopMenuResult result;
            auto* ui = RE::UI::GetSingleton();
            if (!ui) return result;
            const bool blocked = !ui->IsShowingMenus() || UiHost::OtherUiModeActive() || UiHost::ViewHoldsUiMode() ||
                                 GridProvider::ScreenOpen() || prismaOpen;
            std::vector<Core::SkyTooltip::MenuFlags> stack;
            using Flag = RE::IMenu::Flag;
            static_assert(Core::SkyTooltip::inputMask ==
                          (static_cast<unsigned>(Flag::kPausesGame) | static_cast<unsigned>(Flag::kModal) |
                           static_cast<unsigned>(Flag::kUsesMenuContext)));
            const RE::BSSpinLockGuard lock(ui->processMessagesLock);
            for (auto i = ui->menuStack.size(); i > 0; --i) {
                const auto* current = ui->menuStack[i - 1].get();
                if (!current) continue;
                const auto match = std::ranges::find_if(
                    ui->menuMap, [current](const auto& pair) { return pair.second.menu.get() == current; });
                const std::string name = match == ui->menuMap.end() ? "<unknown>" : match->first.c_str();
                auto& entry = stack.emplace_back(name, current->menuFlags.underlying(), UiHost::IsHostMenuName(name));
                if (!loggedIme && name == "SimpleImeMenu") {
                    loggedIme = true;
                    SKSE::log::info("[tooltip] SimpleImeMenu flags={} overlayByName={}", entry.flags,
                                    (entry.flags & Core::SkyTooltip::inputMask) != 0);
                }
            }
            if (!blocked) {
                const auto name = Core::SkyTooltip::InputMenu(stack);
                for (const auto kind : kMenus)
                    if (MenuName(kind) == name) result.menu = kind;
            }
            if (recordStack || !result.menu) {
                for (const auto& entry : stack)
                    result.stack.push_back({{"name", entry.name}, {"flags", entry.flags},
                                            {"passive", Core::SkyTooltip::IsOverlay(entry)}});
            }
            return result;
        }

        bool PublishPlacement(const Core::SkyTooltip::Placement& placement, RequestId id, Menu menu)
        {
            if (displayed == id && !Core::TooltipProbe::Moved(lastSent, placement.rect)) return true;
            std::unique_lock lock(viewMutex);
            if (world.load() != id.world || !worldReady.load() || id.page != page.ReadyPage() ||
                seenDomEpoch != UiHost::TooltipDomEpoch() ||
                id.menu != MenuEpoch(menu) || displayResized.load())
                return false;
            const auto rect = placement.rect;
            expectedPlacement = {rect.left, rect.top, rect.right, rect.bottom};
            Send("poeTooltipPlace", {{"id", Id(id)}, {"rect", expectedPlacement}, {"observe", observe}});
            if (!ShowContent(lock)) return false;
            displayed = id;
            lastSent = rect;
            previousSide = placement.side;
            page.ResetRetries();
            return true;
        }

        bool Draw(const Sample& sample, std::uint32_t worldId)
        {
            const auto drawing = TooltipProbe::Drawing(sample, page.ReadyPage(), seenDomEpoch, measurement, UiScale());
            std::unique_lock lock(viewMutex);
            if (!worldReady.load() || worldId != world.load() || seenDomEpoch != UiHost::TooltipDomEpoch() || !activeMenu ||
                activeMenuEpoch != MenuEpoch(*activeMenu))
                return false;
            Send("poeTooltipShow", drawing);
            return ShowContent(lock);
        }
    }

    void Install(const Core::Config& config)
    {
        if (!Core::SkyTooltip::NeedsView(Core::ActiveContentGeneration(), config)) return;
        settings = config;
#ifdef POE_TOOLTIP_TEST_HOOKS
        UiHost::SetTestFailure(settings.tooltipTestFailView);
#endif
        // UiBridge::Install이 SaveLoad::SetContentCheck보다 먼저 돌므로, 콘텐츠 검사가 먼저 정해 둔 세대를 본다.
        popup = config.tooltipDiagnostics && config.tooltipDiagnosticsLayer == Core::Config::TooltipLayer::Popup;
        static MenuSink sink;
        if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
        enabled.store(true);
    }

    void EnsureView()
    {
        const auto now = Clock::now();
        if (!enabled.load() || permanentlyDisabled || disabledForWorld || UiHost::RenderDead() ||
            UiHost::Status() != UiHost::AcquireStatus::Ready || UiHost::ViewUsable(kView) || now < nextCreate)
            return;
        if (UiHost::ViewIdForLog(kView)) {
            RecreateView("invalidView", now);
            return;
        }
        const auto path = UiHost::ResolvePagePath(L"tooltip.html");
        if (path.empty()) {
            SKSE::log::error("UiHost: tooltip page path could not be resolved.");
            permanentlyDisabled = true;
            return;
        }
        viewDomBase = UiHost::TooltipDomEpoch();
        switch (UiHost::CreateTooltipView(path, popup)) {
            case UiHost::TooltipCreation::Created:
                domWaitStart = {};
                nextCreate = {};
                break;
            case UiHost::TooltipCreation::Retry:
                RetryView("create");
                nextCreate = now + kCreateRetryDelay;
                break;
            case UiHost::TooltipCreation::MissingPage:
                permanentlyDisabled = true;
                break;
        }
    }

    void OnDisplayResized() noexcept
    {
        displayResized.store(true);
    }

    void OnPageReply(const char* argument)
    {
        const auto received = Clock::now();
        const std::string_view text(argument);
        if (text.size() > 65536) return;
        const auto data = json::parse(text, nullptr, false);
        if (!data.is_object()) return;
        Reply reply;
        reply.received = received;
        reply.id = {Counter(data, "world"), Counter(data, "menu"), Counter(data, "page"), Counter(data, "content"),
                    Counter(data, "measure")};
        if (!reply.id.page) return;
        if (data.contains("applied") && data["applied"] == true) {
            if (!reply.id.measure || !data.contains("text") || !data["text"].is_string() || !data.contains("rect") ||
                !data["rect"].is_array() || data["rect"].size() != 4 ||
                !std::ranges::all_of(data["rect"],
                                     [](const json& n) { return n.is_number() && std::isfinite(n.get<double>()); }) ||
                !data.contains("visible") || !data["visible"].is_boolean())
                return;
            reply.observation = {
                {"id", Id(reply.id)}, {"rect", data["rect"]}, {"text", data["text"]}, {"visible", data["visible"]}};
        } else if (data.contains("width")) {
            reply.width = Positive(data, "width");
            reply.height = Positive(data, "height");
            reply.device = Positive(data, "device");
            reply.ui = Positive(data, "ui");
            reply.combined = Positive(data, "combined");
            reply.cssWidth = Positive(data, "cssWidth");
            reply.cssHeight = Positive(data, "cssHeight");
            if (data.contains("lineHeights") && data["lineHeights"].is_array()) {
                // A line with empty text (a socketed gem with no name) measures zero, which is still a valid card;
                // only a negative or missing height is a broken reply.
                for (const auto& height : data["lineHeights"]) {
                    if (!height.is_number() || !(height.get<double>() >= 0)) return;
                    reply.lineHeights.push_back(height.get<double>());
                }
            }
            if (!reply.id.world || !reply.id.menu || !reply.id.content || !reply.id.measure || !reply.width ||
                !reply.height || !reply.device || !reply.ui || !reply.combined || !reply.cssWidth || !reply.cssHeight)
                return;
        } else if (reply.id.page != publishedChallenge.load() || reply.id.content || reply.id.world || reply.id.menu) {
            return;
        }
        std::scoped_lock lock(replyMutex);
        if (replies.size() < 64) {
            replies.push_back(std::move(reply));
            repliesQueued.store(true);
        }
    }

    nlohmann::json Applied()
    {
        return viewShown.load() && worldReady.load() && displayed.world == world.load() ? applied : json{};
    }
    void ObservePage()
    {
        observe = true;
    }
    void HoldNextMeasurement()
    {
        heldReply.reset();
        holdNextMeasurement = true;
    }
    bool HasHeldMeasurement()
    {
        return heldReply.has_value();
    }
    unsigned Discarded()
    {
        return discarded;
    }
    void ReleaseMeasurement()
    {
        holdNextMeasurement = false;
        if (!heldReply) return;
        std::scoped_lock lock(replyMutex);
        replies.push_back(std::move(*heldReply));
        heldReply.reset();
        repliesQueued.store(true);
    }
#ifdef POE_TOOLTIP_TEST_HOOKS
    std::string_view TestFailure()
    {
        return settings.tooltipTestFailView;
    }
    TestRecovery GetTestRecovery()
    {
        return testRecovery;
    }
    bool PageReady()
    {
        return page.ReadyPage() && seenDomEpoch == UiHost::TooltipDomEpoch();
    }
#endif
    bool Shown()
    {
        return viewShown.load();
    }

    void Suspend()
    {
        if (!enabled.load()) return;
        Hide();
        Cancel();
        if (!page.ReadyPage()) InvalidatePage();
        nextRead = {};
        activeMenu.reset();
        previousSide = Side::None;
        lastPrismaOpen = false;
        lastBlockedStack = nullptr;
        domWaitStart = {};
    }

    void ResetWorld()
    {
        if (!enabled.load()) return;
        {
            std::scoped_lock lock(viewMutex);
            worldReady.store(false);
            ++world;
            HideView();
        }
        std::scoped_lock lock(replyMutex);
        replies.clear();
        repliesQueued.store(false);
    }

    void WorldReady() noexcept
    {
        worldReady.store(true);
    }
    bool MeasurementObserved()
    {
        return measuredWorld && measuredWorld == world.load();
    }
    bool ViewAvailable()
    {
        return enabled.load() && !permanentlyDisabled && !disabledForWorld &&
               UiHost::ViewUsable(kView) && !UiHost::RenderDead();
    }

    bool DisabledForWorld()
    {
        return disabledForWorld;
    }

    void Tick(RE::Main* main)
    {
        if (!enabled.load() || permanentlyDisabled) return;
        if (UiHost::RenderDead()) {
            Suspend();
            permanentlyDisabled = true;
            return;
        }
        if (!worldReady.load() || (main && !main->gameActive)) {
            Suspend();
            return;
        }
        const auto now = Clock::now();
        const auto worldId = world.load();
        if (worldId != lastWorld) {
            Suspend();
            lastWorld = worldId;
            disabledForWorld = false;
            page.ResetRetries();
            nextCreate = {};
#ifdef POE_TOOLTIP_TEST_HOOKS
            testRecovery = {};
#endif
        }
        if (disabledForWorld) return;
        if (UiHost::PageLoadFailed(kView)) {
            RecreateView("pageLoadFailed", now);
            return;
        }
        if (!UiHost::ViewUsable(kView)) {
            EnsureView();
            return;
        }
        const auto epoch = UiHost::TooltipDomEpoch();
        const bool domReady = epoch != viewDomBase;
        if (domReady) domWaitStart = {};
        else if (domWaitStart == Clock::time_point{}) domWaitStart = now;
        if (Core::SkyTooltip::InitialDomTimedOut(domReady, domWaitStart, now, kReadyLimit)) {
            RecreateView("domTimeout", now);
            return;
        }
        if (epoch != seenDomEpoch) {
            Hide(true);
            Cancel();
            seenDomEpoch = epoch;
            InvalidatePage();
            nextRead = {};
        }
        if (displayResized.exchange(false)) {
            Hide(true);
            Cancel();
            nextRead = {};
        }

        auto* ui = RE::UI::GetSingleton();
        bool targetOpen = false;
        for (std::size_t i = 0; ui && i < kMenus.size(); ++i) {
            auto state = menuState[i].load();
            const bool open = ui->IsMenuOpen(MenuName(kMenus[i]));
            targetOpen |= open;
            if (open != ((state & 1) != 0)) menuState[i].compare_exchange_strong(state, NewMenuState(open));
        }
        if ((targetOpen || viewShown.load() || blankViewShown.load() || page.TimedOut(now)) && !CanShow()) {
            Suspend();
            return;
        }
        std::vector<Reply> batch;
        if (repliesQueued.load()) {
            std::scoped_lock lock(replyMutex);
            batch.swap(replies);
            repliesQueued.store(false);
        }
        for (const auto& reply : batch) {
            if (!reply.id.content && page.Accept(reply.id.page, reply.received)) {
                nextRead = {};
                Record({{"kind", "pageReady"}, {"view", UiHost::ViewIdForLog(kView)}, {"page", page.ReadyPage()}});
            }
        }
        if (page.TimedOut(now)) {
            Record({{"kind", "pageTimeout"}, {"view", UiHost::ViewIdForLog(kView)}, {"dom", epoch}});
            WakeView("pageTimeout", now, worldId);
            return;
        }
        if (const auto challenge = page.Begin(domReady ? epoch : 0, Clock::now(), kReadyLimit)) {
#ifdef POE_TOOLTIP_TEST_HOOKS
            if (settings.tooltipTestFailView == "tooltip-js") UiHost::RemoveTooltipPageHandlersForTest();
#endif
            publishedChallenge.store(challenge);
            Send("poeTooltipHello", {{"page", challenge}});
        }
        const auto readyPage = page.ReadyPage();

        const auto stackVersion = stackEpoch.load();
        const bool prismaOpen = targetOpen && ui->IsMenuOpen("PrismaUI_FocusMenu");
        const bool prismaChanged = std::exchange(lastPrismaOpen, prismaOpen) != prismaOpen;
        if (targetOpen && !Core::SkyTooltip::PollSelection(
                              targetOpen, !batch.empty(), stackVersion != lastStackEpoch || prismaChanged, now, nextRead)) {
            if (!prismaOpen && activeMenu && mouseDriven && lastSent && !measurement.is_null() &&
                (previousSide == Side::RowRight || previousSide == Side::RowLeft)) {
                lastGeometry.cursor = CurrentCursor(*activeMenu, movieScaleX, movieScaleY);
                const double width = measurement["size"][0], height = measurement["size"][1];
                const auto placement = Core::SkyTooltip::ChooseTooltipPlacement(lastGeometry, settings, previousSide,
                    width, height, measurement["combined"], minimumCard);
                if (width <= placement.availableWidth && height <= placement.availableHeight)
                    PublishPlacement(placement, displayed, *activeMenu);
            }
            return;
        }
        lastStackEpoch = stackVersion;
        if (!targetOpen && !activeMenu && batch.empty() && !viewShown.load() && lastBlockedStack.is_null()) {
            if (readyPage) HideBlankView();
            return;
        }
        const auto top = targetOpen || (settings.tooltipDiagnostics && viewShown.load())
                             ? TopMenu(prismaOpen, settings.tooltipDiagnostics) : TopMenuResult{};
        const auto& stack = top.stack;
        const auto menu = targetOpen ? top.menu : std::nullopt;
        if (!menu) {
            if (targetOpen && stack != lastBlockedStack) {
                lastBlockedStack = stack;
                Record({{"kind", "blocked"}, {"menuStack", stack}, {"world", worldId}});
            } else if (!targetOpen) {
                lastBlockedStack = nullptr;
            }
        } else {
            lastBlockedStack = nullptr;
        }
        const auto menuId = menu ? MenuEpoch(*menu) : 0;
        const bool freshMenu = activeMenu != menu || activeMenuEpoch != menuId;
        if (freshMenu) {
            if (settings.tooltipDiagnostics && viewShown.load() && !menu && !targetOpen)
                Record({{"kind", "menuClosed"}, {"menuStack", stack}});
            Hide(menu.has_value() || !readyPage);
            Cancel();
            previousSide = Side::None;
            activeMenu = menu;
            activeMenuEpoch = menuId;
            nextRead = {};
        }

        if (targetOpen) nextRead = now + kPoll;
        const auto readAt = Clock::now();
        auto sample = menu ? Capture(*menu, false, settings.tooltipDiagnostics) : Sample{};
        struct PollTiming
        {
            Clock::time_point started;
            bool active;
            bool changed{};
            ~PollTiming()
            {
                if (!active) return;
                const auto now = Clock::now();
                times[changed ? 7 : 6].add(Milliseconds(now - started));
                if (reportSince == Clock::time_point{}) reportSince = now;
                if (now - reportSince >= std::chrono::seconds(10)) {
                    SKSE::log::info("[tooltip] mean/max ms read={} describe={} roundtrip={} measuredToApply={} "
                                    "requestToApply={} place={} extrasLedger={} unchanged={} changed={}",
                                    times[0].report(), times[1].report(), times[2].report(), times[3].report(),
                                    times[8].report(), times[4].report(), times[5].report(), times[6].report(),
                                    times[7].report());
                    times = {};
                    reportSince = now;
                }
            }
        } timing{readAt, menu.has_value()};
        const auto formatAt = Clock::now();
        if (menu) {
            times[0].add(Milliseconds(formatAt - readAt) - sample.ledgerMs);
            times[5].add(sample.ledgerMs);
        }
        if (menu) {
            sample.data["menuEpoch"] = menuId;
            sample.data["world"] = worldId;
            sample.data["view"] = {
                {"id", UiHost::ViewIdForLog(kView)}, {"dom", epoch}, {"page", readyPage}, {"shown", viewShown.load()}};
            if (settings.tooltipDiagnostics) LogChanged(sample, freshMenu);
        }
        const bool selected = menu && sample.ready && sample.selected && !sample.modal &&
                              (!sample.data.value("hasEntry", false) || sample.data.at("marker").at("match") == true) &&
                              readyPage && worldId == world.load() && epoch == UiHost::TooltipDomEpoch() &&
                              menuId == MenuEpoch(*menu) && !displayResized.load();
        const auto geometry = selected ? SkyUiTooltip::Geometry(sample) : Core::SkyTooltip::Geometry{};
        const bool hasViewport = geometry.HasViewport();
        const auto formatted = hasViewport && settings.tooltipEnabled
                                   ? SkyUiTooltip::DescribeSelection(sample) : Core::SkyTooltip::CardContent{};
        const bool eligible = hasViewport && (!formatted.lines.empty() || settings.tooltipDiagnostics);
        if (menu) times[1].add(Milliseconds(Clock::now() - formatAt));
        json key;
        const auto resetFit = [&](bool moved) {
            Hide(true);
            Cancel();
            timing.changed = true;
            measuredContent = key;
            card = formatted;
            visibleCard = card;
            waitForStableGeometry = moved;
            ++content;
        };
        const auto needsRefit = [&] {
            const bool fitted = omitted || maxPixelWidth || minimumCard ||
                                card.hiddenExamples != visibleCard.hiddenExamples;
            return Core::SkyTooltip::NeedsRefit(fitted, measuredGeometry, geometry);
        };
        if (eligible) {
            waitForStableGeometry = waitForStableGeometry && Core::SkyTooltip::RegionsMoved(lastGeometry, geometry);
            lastGeometry = geometry;
            const auto& row = sample.data.at("row");
            key = {row.at("owner"), row.at("holder"), row.at("index"), row.at("form"),
                   sample.data.at("viewport").at("backbuffer")};
            if (key != measuredContent || formatted != card) resetFit(false);
            else if (!pending && needsRefit()) resetFit(true);
        } else {
            if (settings.tooltipDiagnostics && menu && viewShown.load())
                Record({{"kind", "hidden"}, {"modal", sample.modal}, {"menuStack", stack}});
            Cancel();
        }
        for (const auto& reply : batch) {
            if (!reply.id.content) continue;
            if (holdNextMeasurement && reply.observation.is_null() && !heldReply) {
                heldReply = reply;
                holdNextMeasurement = false;
                continue;
            }
            if (!reply.observation.is_null()) {
                if (eligible && reply.id == displayed && viewShown.load()) {
                    applied = reply.observation;
                    applied["expectedRect"] = expectedPlacement;
                    applied["row"] = sample.data.at("row").at("index");
                    applied["form"] = sample.data.at("row").at("form");
                    applied["owner"] = sample.data.at("row").at("owner").at("form");
                    applied["holder"] = sample.data.at("row").at("holder");
                }
                continue;
            }
            bool matches = eligible && pending && pending->id == reply.id && reply.received >= pending->sent &&
                           reply.received - pending->sent <= kMeasureLimit;
            if (matches && needsRefit()) {
                resetFit(true);
                matches = false;
            }
            json value{{"kind", matches ? "measure" : "discardedMeasure"},
                       {"id", Id(reply.id)},
                       {"size", {reply.width, reply.height}},
                       {"device", reply.device},
                       {"ui", reply.ui},
                       {"combined", reply.combined},
                       {"css", {reply.cssWidth, reply.cssHeight}}};
            if (matches) {
                const auto appliedAt = Clock::now();
                const auto rtt = Milliseconds(reply.received - pending->sent);
                const auto measuredToApply = Milliseconds(appliedAt - reply.received);
                const auto requestToApply = Milliseconds(appliedAt - pending->sent);
                value["rttMs"] = rtt;
                value["applyMs"] = requestToApply;
                value["measuredToApplyMs"] = measuredToApply;
                measurement = value;
                measurement["lineHeights"] = reply.lineHeights;
                times[2].add(rtt);
                times[3].add(measuredToApply);
                times[8].add(requestToApply);
                measuredWorld = worldId;
                pending.reset();
            }
            if (!matches) ++discarded;
            if (settings.tooltipDiagnostics) Record(value);
        }
        if (!eligible) {
            Hide(!readyPage);
            return;
        }
        if (pending && now - pending->sent > kMeasureLimit) {
            Record({{"kind", "measureTimeout"}, {"id", Id(pending->id)}});
            WakeView("measureTimeout", now, worldId);
            return;
        }
        const auto applyAt = Clock::now();
        if (settings.tooltipDiagnostics && !Draw(sample, worldId)) return;
        auto& visibleLines = visibleCard.lines;
        if (!measurement.is_null() && visibleLines.empty()) page.ResetRetries();
        if (!measurement.is_null() && !visibleLines.empty() && !waitForStableGeometry) {
            using enum Core::SkyTooltip::FitAction;
            const double width = measurement["size"][0], height = measurement["size"][1],
                         scale = measurement["combined"];
            mouseDriven = sample.data["isMouseDrivenNav"] == true;
            const auto& movieScale = sample.data["viewport"]["toBackbuffer"];
            movieScaleX = movieScale[0];
            movieScaleY = movieScale[1];
            auto placement = Core::SkyTooltip::ChooseTooltipPlacement(
                lastGeometry, settings, previousSide, width, height, scale, minimumCard);
            switch (Core::SkyTooltip::FitTooltip(placement, width, height, maxPixelWidth, visibleLines.size(), minimumCard)) {
                case Place:
                    if (!PublishPlacement(placement, {worldId, menuId, readyPage, content, measureSerial}, *menu))
                        return;
                    break;
                case Narrow:
                    maxPixelWidth = placement.availableWidth;
                    measurement = nullptr;
                    break;
                case Omit:
                    if (!Core::SkyTooltip::OmitLastExample(visibleCard)) {
                        auto heights = measurement["lineHeights"].get<std::vector<double>>();
                        double estimate = height;
                        do {
                            const auto remove = Core::SkyTooltip::NextLineToOmit(visibleLines);
                            visibleLines.erase(visibleLines.begin() + remove);
                            ++omitted;
                            if (remove >= heights.size()) break;
                            estimate -= heights[remove];
                            heights.erase(heights.begin() + remove);
                        } while (visibleLines.size() > 2 && estimate > placement.availableHeight);
                    }
                    if (visibleLines.size() > 2) {
                        measurement = nullptr;
                        break;
                    }
                    [[fallthrough]];
                case Minimum:
                    minimumCard = true;
                    maxPixelWidth = 0;
                    measurement = nullptr;
                    break;
            }
        }
        if (!pending && measurement.is_null()) {
            std::scoped_lock lock(viewMutex);
            if (!worldReady.load() || worldId != world.load() || epoch != UiHost::TooltipDomEpoch() ||
                menuId != MenuEpoch(*menu))
                return;
            pending = Pending{{worldId, menuId, readyPage, content, ++measureSerial}, Clock::now()};
            measuredGeometry = lastGeometry;
            auto pageLines = SkyUiTooltip::PageLines(visibleLines);
            if (omitted)
                pageLines.push_back({{"text", std::format("…외 {}줄", omitted)}, {"kind", 7}, {"separator", true}});
            Send("poeTooltipMeasure", {{"id", Id(pending->id)},
                                       {"uiScale", UiScale()},
                                       {"minimum", minimumCard},
                                       {"maxWidth", settings.tooltipMaxWidth},
                                       {"pixelWidth", maxPixelWidth},
                                       {"lines", pageLines},
                                       {"text", sample.data.at("row").at("name")}});
        }
        times[4].add(Milliseconds(Clock::now() - applyAt));
    }
}
