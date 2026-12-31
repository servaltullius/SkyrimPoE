#include "PCH.h"
#include "runtime/SettingsMenu.h"

#include "runtime/GridProvider.h"
#include "runtime/UiBridge.h"
#include "runtime/UserSettingsStore.h"

#include <fstream>

// 프레임워크 헤더는 <windows.h>를 포함한다. CommonLib(PCH) 다음, 이 파일 안에서만 쓴다.
#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif
#pragma warning(push, 0)
#pragma warning(disable : 4996)
#include "../external/SKSEMenuFramework/SKSEMenuFramework.h"
#pragma warning(pop)

namespace SkyrimPoE::Runtime::SettingsMenu
{
    namespace
    {
        namespace Im = ImGuiMCP;
        namespace Store = UserSettingsStore;
        using Core::HudWhen;
        using Core::PanelAction;

        constexpr auto kFrameworkIni = "Data/SKSE/Plugins/SKSEMenuFramework.ini";
        constexpr std::uint32_t kEscapeKey = 0x01;
        constexpr int kNoCapture = -1;
        constexpr Im::ImVec4 kWarnColor{ 1.0f, 0.72f, 0.42f, 1.0f };
        constexpr Im::ImVec4 kNoteColor{ 0.72f, 0.76f, 0.78f, 1.0f };

        std::atomic_bool g_installed{ false };
        std::atomic_bool g_layoutRequested{ false };
        std::atomic_int g_capture{ kNoCapture };  // 새 키를 기다리는 단축키(PanelAction)
        std::atomic<std::uint64_t> g_keysDrawnAt{ 0 };  // "단축키" 쪽을 마지막으로 그린 때(ms)

        // 단축키를 바꾼 결과. 입력 쪽에서 적고 그리는 쪽에서 읽는다.
        struct KeyNotice
        {
            std::string ko;
            std::string en;
        };
        std::mutex g_noticeMutex;
        KeyNotice g_notice;

        std::uint64_t NowMs()
        {
            return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
        }

        // 다른 쪽으로 옮겼거나 메뉴를 닫았으면 "단축키" 쪽이 더는 그려지지 않는다. 그때는 키를 받지 않는다.
        bool KeysPageLeft() { return NowMs() - g_keysDrawnAt.load(std::memory_order_acquire) > 500; }

        void SetNotice(KeyNotice notice)
        {
            const std::scoped_lock lock(g_noticeMutex);
            g_notice = std::move(notice);
        }

        // 프레임워크 글꼴에 한글이 없으면(EnableKorean = false) 네모로 보이므로 영어로 쓴다.
        bool FontHasKorean()
        {
            auto* font = Im::GetFont();
            return font && Im::ImFontManger::FindGlyphNoFallback(font, 0xAC00) != nullptr;
        }

        // 왼쪽 목록의 이름은 글꼴이 만들어지기 전에 정해야 해서 프레임워크 설정을 직접 본다.
        bool FrameworkEnablesKorean()
        {
            std::ifstream in(kFrameworkIni);
            for (std::string line; std::getline(in, line);) {
                std::erase_if(line, [](unsigned char c) { return std::isspace(c) != 0; });
                std::ranges::transform(line, line.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (line.starts_with("enablekorean=")) {
                    return line.ends_with("=true") || line.ends_with("=1");
                }
            }
            return false;
        }

        struct Language
        {
            bool korean = FontHasKorean();
            const char* operator()(const char* ko, const char* en) const noexcept { return korean ? ko : en; }
        };

        void Note(const char* text)
        {
            Im::PushStyleColor(Im::ImGuiCol_Text, kNoteColor);
            Im::TextWrapped("%s", text);
            Im::PopStyleColor();
        }

        void Warn(const char* text)
        {
            Im::PushStyleColor(Im::ImGuiCol_Text, kWarnColor);
            Im::TextWrapped("%s", text);
            Im::PopStyleColor();
        }

        // 줄 이름 바로 옆에 조작이 오게 칸을 내용만큼만 잡는다. 남는 너비는 표 오른쪽에 비워 둔다.
        bool BeginRows(const char* id, int columns)
        {
            const float gap = Im::GetFontSize() * 0.75f;
            Im::PushStyleVar(Im::ImGuiStyleVar_CellPadding, Im::ImVec2{ gap, Im::GetStyle()->CellPadding.y });
            const bool open = Im::BeginTable(id, columns,
                Im::ImGuiTableFlags_SizingFixedFit | Im::ImGuiTableFlags_RowBg | Im::ImGuiTableFlags_NoHostExtendX);
            if (!open) Im::PopStyleVar();
            return open;
        }

        void EndRows()
        {
            Im::EndTable();
            Im::PopStyleVar();
        }

        void WriteFailureNote(const Language& t)
        {
            if (Store::LastWriteFailed()) {
                Warn(t("설정 파일(Data/SKSE/Plugins/SkyrimPoE_User.json)을 쓰지 못했습니다. 게임을 끄면 이번에 바꾼 값이 사라집니다.",
                    "Could not write Data/SKSE/Plugins/SkyrimPoE_User.json. Changes will be lost when you quit."));
            }
        }

        void SetKey(PanelAction action, std::uint32_t key)
        {
            Store::Update([&](Core::UserSettings& s) { s.keys[static_cast<std::size_t>(action)] = key; });
            // Grid 툴팁은 줄을 미리 만들어 두므로 장비 탭의 키 이름을 다시 쓰게 한다.
            GridProvider::Invalidate();
        }

        // 이 키를 쓰는 스카이림 조작의 이름. 한 키에 조작이 여럿일 수 있다(GetUserEventName은 하나일 때만 답한다).
        // 한국어 이름은 게임의 조작 설정 화면에 나오는 것이고, 번역이 없으면 원래 이름을 쓴다.
        KeyNotice GameUses(std::uint32_t key)
        {
            KeyNotice names;
            const auto* controls = RE::ControlMap::GetSingleton();
            const auto* context = controls ? controls->controlMap[RE::ControlMap::InputContextID::kGameplay] : nullptr;
            if (!context) {
                return names;
            }
            for (const auto& mapping : context->deviceMappings[RE::INPUT_DEVICE::kKeyboard]) {
                if (mapping.inputKey != key || mapping.eventID.empty()) {
                    continue;
                }
                const std::string name{ mapping.eventID.c_str() };
                std::string translated;
                if (!SKSE::Translation::Translate("$" + name, translated)) translated = name;
                names.ko += (names.ko.empty() ? "'" : ", '") + translated + "'";
                names.en += (names.en.empty() ? "'" : ", '") + name + "'";
            }
            return names;
        }

        // 게임 입력 스레드. 새 키를 기다리는 동안 누른 첫 키를 받아 삼킨다.
        bool __stdcall OnInput(RE::InputEvent* event)
        {
            const int waiting = g_capture.load(std::memory_order_acquire);
            if (waiting == kNoCapture || !event) {
                return false;
            }
            // Esc나 메뉴 열기 키로 메뉴가 닫히거나 다른 쪽으로 옮기면 그만둔다.
            if (!IsBlockingInput() || KeysPageLeft()) {
                g_capture.store(kNoCapture, std::memory_order_release);
                return false;
            }
            const auto* button = event->AsButtonEvent();
            if (!button || button->GetDevice() != RE::INPUT_DEVICE::kKeyboard || !button->IsDown()) {
                return false;
            }
            const auto key = button->GetIDCode();
            const auto action = static_cast<PanelAction>(waiting);
            g_capture.store(kNoCapture, std::memory_order_release);
            if (key == kEscapeKey) {
                return true;
            }
            const auto& info = Core::PanelActions()[static_cast<std::size_t>(waiting)];
            const auto label = Store::KeyLabel(key);
            if (!Core::IsBindableKey(key) || label.empty()) {
                SetNotice({ "그 키는 쓸 수 없습니다. 다른 키를 고르세요.", "That key cannot be used. Pick another one." });
                return true;
            }
            if (const auto owner = Core::KeyOwner(*Store::Get(), key, action)) {
                const auto& other = Core::PanelActions()[static_cast<std::size_t>(*owner)];
                SetNotice({ std::format("{} 키는 '{}'에 쓰고 있어 바꾸지 않았습니다. 그쪽 키를 먼저 바꾸거나 지우세요.", label, other.nameKo),
                    std::format("{} is already used for '{}'. Change or clear that one first.", label, other.nameEn) });
                return true;
            }
            SetKey(action, key);
            const auto gameUses = GameUses(key);
            if (gameUses.ko.empty()) {
                SetNotice({ std::format("'{}' 키를 {}(으)로 바꿨습니다.", info.nameKo, label),
                    std::format("'{}' is now {}.", info.nameEn, label) });
            } else {
                SetNotice({ std::format("'{}' 키를 {}(으)로 바꿨습니다. 스카이림의 {}에도 쓰는 키라 함께 눌립니다.", info.nameKo, label, gameUses.ko),
                    std::format("'{}' is now {}. Skyrim also uses this key for {}, so both will react.", info.nameEn, label, gameUses.en) });
            }
            return true;
        }

        void __stdcall RenderKeys()
        {
            const Language t;
            const auto settings = Store::Get();
            const auto defaults = Store::Defaults();
            if (KeysPageLeft()) g_capture.store(kNoCapture, std::memory_order_release);
            g_keysDrawnAt.store(NowMs(), std::memory_order_release);
            const int waiting = g_capture.load(std::memory_order_acquire);

            Note(t("패널을 바로 여는 키입니다. 패널 안에서는 같은 키로 탭을 옮기고, 보고 있는 탭의 키를 다시 누르면 닫힙니다.",
                "These keys open the panel. Inside it, the same keys switch tabs, and the key of the current tab closes it."));
            // 키를 받는 동안 단추가 밀리지 않게 키 칸은 안내 글과 지금 키 가운데 가장 넓은 것에 맞춘다.
            const char* const prompt = t("쓸 키를 누르세요", "Press a key");
            float keyWidth = Im::CalcTextSize(prompt).x;
            for (const auto key : settings->keys) {
                keyWidth = std::max(keyWidth, Im::CalcTextSize(Store::KeyLabel(key).c_str()).x);
            }
            if (BeginRows("keys", 3)) {
                Im::TableSetupColumn("name");
                Im::TableSetupColumn("key", Im::ImGuiTableColumnFlags_WidthFixed, keyWidth);
                Im::TableSetupColumn("edit");
                for (std::size_t i = 0; i < Core::kPanelActionCount; ++i) {
                    const auto& info = Core::PanelActions()[i];
                    Im::PushID(static_cast<int>(i));
                    Im::TableNextRow();
                    Im::TableNextColumn();
                    Im::AlignTextToFramePadding();
                    Im::TextUnformatted(t(info.nameKo, info.nameEn));
                    Im::TableNextColumn();
                    Im::AlignTextToFramePadding();
                    const auto label = Store::KeyLabel(settings->keys[i]);
                    const bool capturing = waiting == static_cast<int>(i);
                    if (capturing) {
                        Im::TextColored(kWarnColor, "%s", prompt);
                    } else {
                        Im::TextUnformatted(label.empty() ? t("없음", "None") : label.c_str());
                    }
                    Im::TableNextColumn();
                    if (capturing) {
                        if (Im::Button(t("그만두기", "Cancel"))) g_capture.store(kNoCapture, std::memory_order_release);
                    } else {
                        if (Im::Button(t("바꾸기", "Change"))) {
                            SetNotice({});
                            g_capture.store(static_cast<int>(i), std::memory_order_release);
                        }
                        Im::SameLine();
                        Im::BeginDisabled(settings->keys[i] == 0);
                        if (Im::Button(t("지우기", "Clear"))) {
                            SetNotice({});
                            SetKey(static_cast<PanelAction>(i), 0);
                        }
                        Im::EndDisabled();
                    }
                    Im::PopID();
                }
                EndRows();
            }
            {
                const std::scoped_lock lock(g_noticeMutex);
                if (!g_notice.ko.empty()) Warn(t(g_notice.ko.c_str(), g_notice.en.c_str()));
            }
            WriteFailureNote(t);
            Im::BeginDisabled(settings->keys == defaults->keys);
            if (Im::Button(t("단축키를 모두 처음대로", "Reset all hotkeys"))) {
                g_capture.store(kNoCapture, std::memory_order_release);
                SetNotice({});
                Store::Update([&](Core::UserSettings& s) { s.keys = defaults->keys; });
                GridProvider::Invalidate();
            }
            Im::EndDisabled();
        }

        // 끄는 동안에는 막대만 움직이고, 놓을 때 한 번 저장한다. 놓은 값이 있으면 돌려준다.
        // 막대에는 값에 shown을 곱해 보이고, 놓은 값은 보이는 단위의 step에 맞춘다.
        std::optional<double> Slider(const char* id, double current, double low, double high, double step, double shown, const char* format)
        {
            static Im::ImGuiID editing = 0;
            static float edited = 0.0f;
            const auto self = Im::GetID(id);
            float value = editing == self ? edited : static_cast<float>(current * shown);
            Im::SetNextItemWidth(Im::GetFontSize() * 9.0f);
            if (Im::SliderFloat(id, &value, static_cast<float>(low * shown), static_cast<float>(high * shown), format,
                    Im::ImGuiSliderFlags_AlwaysClamp)) {
                editing = self;
                edited = value;
            }
            if (Im::IsItemDeactivatedAfterEdit()) {
                editing = 0;
                return std::clamp(std::round(value / step) * step / shown, low, high);
            }
            if (editing == self && !Im::IsItemActive()) editing = 0;
            return std::nullopt;
        }

        std::optional<double> PercentSlider(const char* id, double current, double low, double high)
        {
            return Slider(id, current, low, high, 5.0, 100.0, "%.0f%%");
        }

        void __stdcall RenderDisplay()
        {
            const Language t;
            const auto settings = Store::Get();
            const auto defaults = Store::Defaults();

            Im::SeparatorText(t("게임 중 표시", "On-screen display"));
            const auto preset = Core::MatchingPreset(settings->hud);
            const auto choose = [&](const char* label, Core::HudPreset value) {
                if (Im::RadioButton(label, preset == value) && preset != value) {
                    Store::Update([&](Core::UserSettings& s) { Core::ApplyHudPreset(s.hud, value); });
                }
            };
            choose(t("최소", "Minimal"), Core::HudPreset::Minimal);
            Im::SameLine();
            choose(t("보통", "Normal"), Core::HudPreset::Need);
            Im::SameLine();
            choose(t("모두", "Everything"), Core::HudPreset::All);

            if (BeginRows("pieces", 4)) {
                for (std::size_t i = 0; i < Core::kHudPieceCount; ++i) {
                    const auto& info = Core::HudPieces()[i];
                    const auto& placement = settings->hud[i];
                    const auto change = [&](auto&& edit) {
                        Store::Update([&](Core::UserSettings& s) { edit(s.hud[i]); });
                    };
                    Im::PushID(static_cast<int>(i));
                    Im::TableNextRow();
                    Im::TableNextColumn();
                    Im::TextUnformatted(t(info.nameKo, info.nameEn));
                    Im::TextColored(kNoteColor, "%s", placement.when == HudWhen::Need ? t(info.needKo, info.needEn)
                        : placement.when == HudWhen::On ? t(info.onKo, info.onEn) : t("보이지 않습니다", "Hidden"));
                    Im::TableNextColumn();
                    const auto when = [&](const char* label, HudWhen value) {
                        if (Im::RadioButton(label, placement.when == value) && placement.when != value) {
                            change([&](Core::HudPlacement& p) { p.when = value; });
                        }
                    };
                    when(t("끔", "Off"), HudWhen::Off);
                    Im::SameLine();
                    when(t("필요할 때", "When needed"), HudWhen::Need);
                    Im::SameLine();
                    when(t("늘", "Always"), HudWhen::On);
                    Im::TableNextColumn();
                    if (const auto scale = PercentSlider("##scale", placement.scale, Core::kHudMinScale, Core::kHudMaxScale)) {
                        change([&](Core::HudPlacement& p) { p.scale = *scale; });
                    }
                    Im::TableNextColumn();
                    const bool moved = placement.x != info.home.x || placement.y != info.home.y || placement.scale != info.home.scale;
                    Im::BeginDisabled(!moved);
                    if (Im::Button(t("처음 자리로", "Reset place"))) {
                        change([&](Core::HudPlacement& p) { p.x = info.home.x; p.y = info.home.y; p.scale = info.home.scale; });
                    }
                    Im::EndDisabled();
                    Im::PopID();
                }
                EndRows();
            }

            // HUD가 보이는 동안에만 배치 화면을 열 수 있다(게임 안이고 다른 메뉴가 없을 때).
            const bool canOpen = UiBridge::IsHudShown();
            const bool requested = g_layoutRequested.load(std::memory_order_acquire);
            Im::BeginDisabled(!canOpen || requested);
            if (Im::Button(t("화면 배치 열기", "Open the layout screen"))) {
                g_layoutRequested.store(true, std::memory_order_release);
                // 3.24판부터 있는 함수다. 없으면 사용자가 메뉴를 닫을 때 열린다.
                if (const auto close = GetMenuFrameworkFunction<bool (*)()>("CloseMainMenu")) close();
            }
            Im::EndDisabled();
            Im::SameLine();
            Im::AlignTextToFramePadding();
            Im::TextUnformatted(requested ? t("이 메뉴를 닫으면 화면 배치가 열립니다.", "Close this menu to open the layout screen.")
                : canOpen ? t("표시를 끌어서 옮깁니다.", "Drag the displays to move them.")
                          : t("게임을 불러온 뒤, 다른 메뉴를 닫고 여세요.", "Load a game and close other menus first."));

            Im::SeparatorText(t("화면 크기", "Interface size"));
            bool automatic = settings->autoScale;
            if (Im::Checkbox(t("해상도가 높으면 자동으로 키우기", "Enlarge automatically on high resolutions"), &automatic)) {
                Store::Update([&](Core::UserSettings& s) { s.autoScale = automatic; });
            }
            if (const auto scale = PercentSlider(t("패널과 표시 전체 크기", "Size of the panel and displays"),
                    settings->scaleMultiplier, Core::kUiMinMultiplier, Core::kUiMaxMultiplier)) {
                Store::Update([&](Core::UserSettings& s) { s.scaleMultiplier = *scale; });
            }

            WriteFailureNote(t);
            Im::BeginDisabled(settings->hud == defaults->hud && settings->autoScale == defaults->autoScale &&
                settings->scaleMultiplier == defaults->scaleMultiplier);
            if (Im::Button(t("화면 표시를 모두 처음대로", "Reset all display settings"))) {
                Store::Update([&](Core::UserSettings& s) {
                    s.hud = defaults->hud;
                    s.autoScale = defaults->autoScale;
                    s.scaleMultiplier = defaults->scaleMultiplier;
                });
            }
            Im::EndDisabled();
        }

        void __stdcall RenderCombat()
        {
            const Language t;
            const auto settings = Store::Get();
            const auto defaults = Store::Defaults();

            Im::SeparatorText(t("치명타 시 시전", "Cast on Critical"));
            if (const auto mult = Slider(t("일반 적에게서 얻는 에너지", "Energy from normal enemies"), settings->critEnergyNormalMult,
                    Core::kMinCritEnergyMult, Core::kMaxCritEnergyMult, 0.5, 1.0, t("%.1f배", "%.1fx"))) {
                Store::Update([&](Core::UserSettings& s) { s.critEnergyNormalMult = *mult; });
            }
            Note(t("보스와 드래곤이 아닌 적을 치명타로 맞힐 때 차는 에너지에 곱합니다. 올리면 담은 주문이 더 자주 나갑니다. 1배는 원작과 같은 식이고, 20배면 일반 적에게서도 보스만큼 찹니다.",
                "Multiplies the energy gained from critical hits on enemies other than bosses and dragons. Higher values cast the socketed spells more often. 1x is the original formula, and 20x gives as much energy as a boss."));
            Note(t("보스와 드래곤에게서 얻는 에너지와 주문의 매지카 비용은 바뀌지 않습니다. 바꾸면 바로 쓰입니다.",
                "Energy from bosses and dragons and the magicka cost of the spells stay the same. Changes apply at once."));

            Im::SeparatorText(t("맞은 적", "Enemies you hit"));
            bool impact = settings->hitImpact;
            if (Im::Checkbox(t("스킬에 맞은 자리에서 피와 타격음 내기", "Blood and impact sounds from skill hits"), &impact)) {
                Store::Update([&](Core::UserSettings& s) { s.hitImpact = impact; });
            }
            bool jolt = settings->hitJolt;
            if (Im::Checkbox(t("스킬에 맞은 적의 몸이 밀리기", "Enemies jolt when a skill hits"), &jolt)) {
                Store::Update([&](Core::UserSettings& s) { s.hitJolt = jolt; });
            }
            Note(t("피와 소리는 평타와 같은 것을 씁니다. 몸이 밀려도 적의 공격은 끊기지 않습니다.",
                "Blood and sounds are the same as for normal attacks. The jolt does not interrupt enemy attacks."));

            Im::SeparatorText(t("카메라", "Camera"));
            Im::TextUnformatted(t("내장 적출 동안의 카메라", "Camera during Eviscerate"));
            const auto view = [&](const char* label, Core::CameraStyle value) {
                if (Im::RadioButton(label, settings->flurryCamera == value) && settings->flurryCamera != value) {
                    Store::Update([&](Core::UserSettings& s) { s.flurryCamera = value; });
                }
            };
            view(t("영화처럼", "Cinematic"), Core::CameraStyle::Film);
            Im::SameLine();
            view(t("장면 바꾸기", "Cuts"), Core::CameraStyle::Cuts);
            Im::SameLine();
            view(t("넓게 세우기", "Wide"), Core::CameraStyle::Wide);
            Im::SameLine();
            view(t("끔", "Off"), Core::CameraStyle::Follow);
            Note(t("적에게서 적으로 순간이동하는 동안 카메라가 따라다니지 않고 싸움터를 넓게 비춥니다. 영화처럼과 장면 바꾸기는 마지막 적을 벨 때 시간을 잠깐 늦추며 다가섭니다. 움직이면 바로 원래 카메라로 돌아옵니다. 1인칭에서는 그동안 3인칭으로 바뀝니다.",
                "The camera shows the whole fight instead of following each teleport. Cinematic and Cuts also slow time and move in close when you cut down the last enemy. Moving returns the normal camera at once. In first person, the view switches to third person for that time."));

            WriteFailureNote(t);
            Im::BeginDisabled(settings->critEnergyNormalMult == defaults->critEnergyNormalMult && settings->flurryCamera == defaults->flurryCamera &&
                settings->hitImpact == defaults->hitImpact && settings->hitJolt == defaults->hitJolt);
            if (Im::Button(t("전투 설정을 처음대로", "Reset combat settings"))) {
                Store::Update([&](Core::UserSettings& s) {
                    s.critEnergyNormalMult = defaults->critEnergyNormalMult;
                    s.flurryCamera = defaults->flurryCamera;
                    s.hitImpact = defaults->hitImpact;
                    s.hitJolt = defaults->hitJolt;
                });
            }
            Im::EndDisabled();
        }
    }

    void Install()
    {
        if (IsInstalled()) {
            return;
        }
        if (!GetMenuFrameworkModule()) {
            SKSE::log::info("SettingsMenu: SKSE Menu Framework not loaded; hotkeys, display and combat settings come from SkyrimPoE_User.json if present, then the INI.");
            return;
        }
        const bool korean = FrameworkEnablesKorean();
        SKSEMenuFramework::SetSection("Skyrim PoE");
        SKSEMenuFramework::AddSectionItem(korean ? "단축키" : "Hotkeys", RenderKeys);
        SKSEMenuFramework::AddSectionItem(korean ? "화면 표시" : "Display", RenderDisplay);
        SKSEMenuFramework::AddSectionItem(korean ? "전투" : "Combat", RenderCombat);
        // 게임이 끝날 때까지 쓰는 입력 연결이라 놓지 않는다.
        static const auto* input = SKSEMenuFramework::AddInputEvent(OnInput);
        g_installed.store(input != nullptr, std::memory_order_release);
        SKSE::log::info("SettingsMenu: registered with SKSE Menu Framework {:.2f} (korean={}).",
            SKSEMenuFramework::GetMenuFrameworkVersion(), korean);
    }

    bool IsInstalled() noexcept { return g_installed.load(std::memory_order_acquire); }

    bool IsBlockingInput() { return IsInstalled() && SKSEMenuFramework::IsAnyBlockingWindowOpened(); }

    bool TakeLayoutRequest()
    {
        if (!g_layoutRequested.load(std::memory_order_acquire) || IsBlockingInput()) {
            return false;
        }
        g_layoutRequested.store(false, std::memory_order_release);
        return true;
    }
}
