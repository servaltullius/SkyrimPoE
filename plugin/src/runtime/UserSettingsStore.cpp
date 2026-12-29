#include "PCH.h"
#include "runtime/UserSettingsStore.h"

#include <fstream>
#include <iterator>
#include <system_error>

namespace SkyrimPoE::Runtime::UserSettingsStore
{
    namespace
    {
        std::atomic<Snapshot> g_defaults{ std::make_shared<const Core::UserSettings>() };
        std::atomic<Snapshot> g_current{ g_defaults.load() };
        std::mutex g_writeMutex;  // 바꾸기와 파일 쓰기를 한 번에 하나로
        std::atomic_bool g_lastWriteFailed{ false };

        // 쓰는 도중에 게임이 꺼져도 앞 파일이 남게, 새 파일을 다 쓴 뒤 바꿔 끼운다.
        bool WriteFile(const std::string& text)
        {
            const std::filesystem::path path{ kPath };
            auto temp = path;
            temp += ".tmp";
            {
                std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                out << text;
                out.close();
                if (!out) {
                    SKSE::log::error("UserSettings: could not write '{}'.", temp.string());
                    return false;
                }
            }
            std::error_code error;
            std::filesystem::rename(temp, path, error);
            if (error) {
                SKSE::log::error("UserSettings: could not replace '{}' ({}).", kPath, error.message());
                std::error_code ignored;
                std::filesystem::remove(temp, ignored);
                return false;
            }
            return true;
        }
    }

    void Load(const Core::Config& config)
    {
        const std::scoped_lock lock(g_writeMutex);
        auto defaults = std::make_shared<const Core::UserSettings>(Core::DefaultUserSettings(config));
        g_defaults.store(defaults, std::memory_order_release);
        std::ifstream in(kPath, std::ios::binary);
        if (!in) {
            g_current.store(std::move(defaults), std::memory_order_release);
            return;
        }
        const std::string text{ std::istreambuf_iterator<char>(in), {} };
        auto loaded = Core::ParseUserSettings(text, *defaults);
        for (const auto& warning : loaded.warnings) {
            SKSE::log::warn("UserSettings: {}", warning);
        }
        SKSE::log::info("UserSettings: loaded '{}' (warnings={}).", kPath, loaded.warnings.size());
        g_current.store(std::make_shared<const Core::UserSettings>(std::move(loaded.settings)), std::memory_order_release);
    }

    Snapshot Get() noexcept { return g_current.load(std::memory_order_acquire); }
    Snapshot Defaults() noexcept { return g_defaults.load(std::memory_order_acquire); }
    bool LastWriteFailed() noexcept { return g_lastWriteFailed.load(std::memory_order_acquire); }

    bool Update(const std::function<void(Core::UserSettings&)>& change)
    {
        const std::scoped_lock lock(g_writeMutex);
        const auto before = Get();
        auto next = std::make_shared<Core::UserSettings>(*before);
        change(*next);
        if (*next == *before && !LastWriteFailed()) {
            return true;
        }
        const auto text = Core::SerializeUserSettings(*next, *Defaults());
        g_current.store(std::move(next), std::memory_order_release);
        const bool written = WriteFile(text);
        g_lastWriteFailed.store(!written, std::memory_order_release);
        return written;
    }

    std::string KeyLabel(std::uint32_t key)
    {
        if (key == 0) {
            return {};
        }
        // Skyrim uses DirectInput scan codes; the high bit denotes an extended key.
        // Windows names Num Lock with the extended bit and Pause without it.
        if (key == 0x45 || key == 0xC5) {
            key ^= 0x80;
        }
        const auto scan = ((key & 0x7f) << 16) | ((key & 0x80) << 17);
        wchar_t label[64]{};
        const auto length = REX::W32::GetKeyNameTextW(static_cast<std::int32_t>(scan), label, static_cast<std::int32_t>(std::size(label)));
        return length > 0 ? SKSE::stl::utf16_to_utf8(std::wstring_view(label, length)).value_or("") : std::string{};
    }

    std::string KeyLabel(Core::PanelAction action) { return KeyLabel(Get()->Key(action)); }
}
