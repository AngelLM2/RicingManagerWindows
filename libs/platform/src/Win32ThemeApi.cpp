#include "ThemeManagerCom.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/FileSystem.hpp"
#include "rmw/platform/Settling.hpp"
#include "rmw/platform/Win32Ports.hpp"
#include "rmw/platform/WinError.hpp"

#include <windows.h>

#include <shlobj.h>
#include <wil/com.h>
#include <wil/resource.h>

#include <oleauto.h>
#include <shlwapi.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <thread>
#include <vector>

namespace rmw::platform
{
namespace
{

using namespace detail;

constexpr std::uintmax_t kMaxThemeBytes = 1u << 20;
constexpr std::wstring_view kPersonalize = LR"(Software\Microsoft\Windows\CurrentVersion\Themes\Personalize)";
constexpr std::wstring_view kDwm = LR"(Software\Microsoft\Windows\DWM)";
constexpr std::wstring_view kThemesKey = LR"(Software\Microsoft\Windows\CurrentVersion\Themes)";

bool equalsIgnoreCase(std::wstring_view a, std::wstring_view b) noexcept
{
    return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()),
                                TRUE) == CSTR_EQUAL;
}

std::wstring_view trim(std::wstring_view text) noexcept
{
    while (!text.empty() && (text.front() == L' ' || text.front() == L'\t'))
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == L' ' || text.back() == L'\t' || text.back() == L'\r'))
    {
        text.remove_suffix(1);
    }
    return text;
}

struct ThemeFile
{
    std::wstring text;
    bool utf16 = false;
};

Result<ThemeFile> readThemeFile(const std::filesystem::path& path)
{
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec || size > kMaxThemeBytes)
    {
        return fail(ErrorCode::InvalidData, "cannot read the active theme file");
    }
    std::ifstream in(path, std::ios::binary);
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (!in.read(bytes.data(), static_cast<std::streamsize>(bytes.size())))
    {
        return fail(ErrorCode::Io, "cannot read the active theme file");
    }

    ThemeFile file;
    if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF &&
        static_cast<unsigned char>(bytes[1]) == 0xFE)
    {
        file.utf16 = true;
        file.text.assign(reinterpret_cast<const wchar_t*>(bytes.data() + 2),
                         (bytes.size() - 2) / sizeof(wchar_t));
        return file;
    }
    std::string_view body = bytes;
    UINT codePage = CP_ACP;
    if (body.starts_with("\xEF\xBB\xBF"))
    {
        body.remove_prefix(3);
        codePage = CP_UTF8;
    }
    const int chars =
        MultiByteToWideChar(codePage, 0, body.data(), static_cast<int>(body.size()), nullptr, 0);
    file.text.resize(static_cast<std::size_t>(chars));
    MultiByteToWideChar(codePage, 0, body.data(), static_cast<int>(body.size()), file.text.data(), chars);
    return file;
}

// Same encoding as the base when possible; UTF-16 when ANSI would lose characters.
std::vector<std::byte> encodeThemeFile(const std::wstring& text, bool preferUtf16)
{
    if (!preferUtf16)
    {
        BOOL lossy = FALSE;
        const int bytes = WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, text.data(),
                                              static_cast<int>(text.size()), nullptr, 0, nullptr, &lossy);
        if (lossy == FALSE && bytes >= 0)
        {
            std::vector<std::byte> out(static_cast<std::size_t>(bytes));
            WideCharToMultiByte(CP_ACP, WC_NO_BEST_FIT_CHARS, text.data(), static_cast<int>(text.size()),
                                reinterpret_cast<char*>(out.data()), bytes, nullptr, nullptr);
            return out;
        }
    }
    std::vector<std::byte> out(2 + text.size() * sizeof(wchar_t));
    out[0] = std::byte{0xFF};
    out[1] = std::byte{0xFE};
    std::memcpy(out.data() + 2, text.data(), text.size() * sizeof(wchar_t));
    return out;
}

std::wstring expand(const std::wstring& text)
{
    const DWORD needed = ExpandEnvironmentStringsW(text.c_str(), nullptr, 0);
    if (needed == 0)
    {
        return text;
    }
    std::wstring out(needed, L'\0');
    const DWORD written = ExpandEnvironmentStringsW(text.c_str(), out.data(), needed);
    out.resize(written > 0 ? written - 1 : 0);
    return out;
}

std::filesystem::path windowsDirectory()
{
    std::array<wchar_t, MAX_PATH> buffer{};
    const UINT length = GetWindowsDirectoryW(buffer.data(), static_cast<UINT>(buffer.size()));
    return {std::wstring(buffer.data(), length)};
}

std::optional<std::wstring> readString(std::wstring_view key, const wchar_t* name)
{
    std::array<wchar_t, 1024> buffer{};
    auto size = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, std::wstring(key).c_str(), name,
                     RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, buffer.data(),
                     &size) != ERROR_SUCCESS)
    {
        return std::nullopt;
    }
    return std::wstring(buffer.data());
}

std::optional<DWORD> readDword(std::wstring_view key, const wchar_t* name)
{
    DWORD value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, std::wstring(key).c_str(), name, RRF_RT_REG_DWORD, nullptr, &value,
                     &size) != ERROR_SUCCESS)
    {
        return std::nullopt;
    }
    return value;
}

bool registryShows(const ports::ThemeLook& look)
{
    const auto apps = readDword(kPersonalize, L"AppsUseLightTheme");
    const auto system = readDword(kPersonalize, L"SystemUsesLightTheme");
    const auto colorization = readDword(kDwm, L"ColorizationColor");
    return apps == (look.appsLight ? 1u : 0u) && system == (look.systemLight ? 1u : 0u) && colorization &&
           (*colorization & 0x00FFFFFF) == (look.colorizationArgb & 0x00FFFFFF);
}

// DWM's own copy of the accent (0xAABBGGRR; apps and our bar read it). Windows writes it a moment after the
// theme, and now and then never does: the color of the rice before stays there. Only that is put right: an
// accent that was apart from the theme's color before is the person's.
struct AccentCopy
{
    std::optional<DWORD> accent = readDword(kDwm, L"AccentColor");
    std::optional<DWORD> color = readDword(kDwm, L"ColorizationColor");

    static DWORD of(DWORD argb) noexcept
    {
        const DWORD rgb = argb & 0x00FFFFFFU;
        return 0xFF000000U | ((rgb & 0xFFU) << 16U) | (rgb & 0xFF00U) | (rgb >> 16U);
    }

    void follow(const ports::ThemeLook& look) const
    {
        if (registryShows(look))
        {
            become(of(look.colorizationArgb));
        }
    }

    // Back to a theme of the person's: Windows itself says what color that one has.
    void followTheme() const
    {
        const auto shown = readDword(kDwm, L"ColorizationColor");
        if (shown && accent && color && *accent == of(*color))
        {
            become(of(*shown));
        }
    }

    void become(DWORD wanted) const
    {
        const auto now = readDword(kDwm, L"AccentColor");
        if (!accent || !color || now != accent || now == wanted || of(*color) == wanted)
        {
            return;
        }
        RegSetKeyValueW(HKEY_CURRENT_USER, std::wstring(kDwm).c_str(), L"AccentColor", REG_DWORD, &wanted,
                        sizeof(wanted));
        log::info("theme: Windows kept the old accent for its windows ({:08X}); now {:08X}", *now, wanted);
        SendNotifyMessageW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                           reinterpret_cast<LPARAM>(L"ImmersiveColorSet"));
    }
};

// What we wait for and what Windows shows, for the message when it never comes.
std::string lookDifference(const ports::ThemeLook& look)
{
    const auto shown = [](std::optional<DWORD> value) {
        return value ? std::format("{:X}", *value) : std::string("none");
    };
    return std::format("wanted apps={} system={} color={:06X}; Windows shows apps={} system={} color={}",
                       look.appsLight ? 1 : 0, look.systemLight ? 1 : 0, look.colorizationArgb & 0x00FFFFFF,
                       shown(readDword(kPersonalize, L"AppsUseLightTheme")),
                       shown(readDword(kPersonalize, L"SystemUsesLightTheme")),
                       shown(readDword(kDwm, L"ColorizationColor")));
}

// The fidelity suite takes the legacy manager's path on purpose (the one a theme that does not show
// takes): RMW_TEST_THEME_LEGACY=1 in the core's environment.
bool legacyForTests() noexcept
{
    std::array<wchar_t, 4> value{};
    return GetEnvironmentVariableW(L"RMW_TEST_THEME_LEGACY", value.data(),
                                   static_cast<DWORD>(value.size())) == 1 &&
           value[0] == L'1';
}

// Fresh manager (it re-reads the Themes folders), find ours by name, apply it by index.
HRESULT applyByIndex(std::wstring_view displayName)
{
    if (legacyForTests())
    {
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    }
    wil::com_ptr_nothrow<IThemeManager2> manager;
    HRESULT hr = CoCreateInstance(kClsidThemeManager2, nullptr, CLSCTX_ALL, __uuidof(IThemeManager2),
                                  manager.put_void());
    if (FAILED(hr))
    {
        return hr;
    }
    hr = manager->Init(0);
    if (FAILED(hr))
    {
        return hr;
    }
    int count = 0;
    hr = manager->GetThemeCount(&count);
    if (FAILED(hr))
    {
        return hr;
    }
    for (int i = 0; i < count; ++i)
    {
        wil::com_ptr_nothrow<ITheme> theme;
        wil::unique_bstr name;
        if (SUCCEEDED(manager->GetTheme(i, theme.put())) && theme &&
            SUCCEEDED(theme->get_DisplayName(name.put())) && name && displayName == name.get())
        {
            return manager->SetCurrentTheme(nullptr, i, 1, kApplyOnlyLook, 0);
        }
    }
    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
}

HRESULT applyLegacy(const std::filesystem::path& path)
{
    wil::com_ptr_nothrow<ILegacyThemeManager> legacy;
    const HRESULT hr = CoCreateInstance(kClsidLegacyThemeManager, nullptr, CLSCTX_ALL,
                                        __uuidof(ILegacyThemeManager), legacy.put_void());
    if (FAILED(hr))
    {
        return hr;
    }
    const wil::unique_bstr bstr(SysAllocString(path.c_str()));
    return bstr ? legacy->ApplyTheme(bstr.get()) : E_OUTOFMEMORY;
}

// Each monitor's picture and the fit, through IDesktopWallpaper (a theme's picture goes to every monitor:
// one SetWallpaper per monitor puts each back). Not while a slideshow runs: putting its current picture
// back would stop it.
class Wallpapers
{
public:
    static Wallpapers take()
    {
        Wallpapers kept;
        Win32WallpaperApi api;
        if (const auto slideshow = api.slideshow(); !slideshow || slideshow->active)
        {
            return kept;
        }
        const auto monitors = api.monitors();
        if (!monitors)
        {
            return kept;
        }
        for (const auto& monitor : *monitors)
        {
            if (auto file = api.wallpaper(monitor.devicePath); file && !file->empty())
            {
                kept.m_pictures.emplace_back(monitor.devicePath, std::move(*file));
            }
        }
        // One picture everywhere, the one Windows names: it goes back the way Settings sets it (per monitor,
        // Windows would name its cache, TranscodedWallpaper, as the picture).
        // (Windows may answer with that cache for a monitor even then: the name it has is the one to keep.)
        const std::string named = pictureNamed();
        const bool one = std::ranges::all_of(kept.m_pictures, [&](const auto& picture) {
            return sameText(picture.second, kept.m_pictures[0].second);
        });
        if (!kept.m_pictures.empty() && one && !named.empty() && !isCache(named) &&
            (sameText(named, kept.m_pictures[0].second) || isCache(kept.m_pictures[0].second)))
        {
            kept.m_everywhere = named;
        }
        if (const auto position = api.position())
        {
            kept.m_position = *position;
        }
        return kept;
    }

    // Set one monitor at a time: Windows names its own copy for the whole desktop, a moment later.
    void unname() { m_everywhere.clear(); }

    void putBack() const
    {
        if (m_pictures.empty())
        {
            return;
        }
        Win32WallpaperApi api;
        if (const auto slideshow = api.slideshow(); !slideshow || slideshow->active)
        {
            return; // one began since (the look's own): its page is not ours to turn
        }
        bool changed = false;
        const bool moved = (!m_everywhere.empty() && !sameText(pictureNamed(), m_everywhere)) ||
                           std::ranges::any_of(m_pictures, [&](const auto& picture) {
                               const auto now = api.wallpaper(picture.first);
                               return now && !sameText(*now, picture.second);
                           });
        if (moved && !m_everywhere.empty() && api.setDesktopWallpaper(m_everywhere))
        {
            changed = true;
        }
        else if (moved)
        {
            for (const auto& [device, file] : m_pictures)
            {
                const auto now = api.wallpaper(device);
                if (now && !sameText(*now, file) && api.setWallpaper(device, file))
                {
                    changed = true;
                }
            }
        }
        if (const auto now = api.position();
            m_position && now && *now != *m_position && api.setPosition(*m_position))
        {
            changed = true;
        }
        if (changed)
        {
            log::info("theme: the wallpaper a theme apply changed is back");
        }
    }

private:
    static bool sameText(const std::string& a, const std::string& b)
    {
        const auto left = utf8To16Lossy(a);
        const auto right = utf8To16Lossy(b);
        return equalsIgnoreCase(left, right);
    }

    // The picture Windows names for the whole desktop.
    static std::string pictureNamed()
    {
        const auto named = readString(LR"(Control Panel\Desktop)", L"WallPaper");
        return named ? utf16To8Lossy(*named) : std::string();
    }

    // Windows' own copy of the picture (TranscodedWallpaper, Transcoded_000...): never one to go back to.
    static bool isCache(const std::string& file)
    {
        const std::wstring name = std::filesystem::path(utf8To16Lossy(file)).filename().native();
        return name.size() >= 10 && equalsIgnoreCase(std::wstring_view(name).substr(0, 10), L"Transcoded");
    }

    std::vector<std::pair<std::string, std::string>> m_pictures; // device path, picture
    std::string m_everywhere; // one picture on every monitor: its name ("" when they differ)
    std::optional<ports::WallpaperPosition> m_position;
};

// What a theme apply may change that is not the look, kept before it and put back after. The legacy theme
// manager applies a whole theme file: the fidelity suite (v1.9) saw it turn "No sounds" into Windows'
// sounds and, with a theme of Windows' as the base, the person's picture into Windows'. Kept: every value
// of Control Panel\Cursors (the pointers, their scheme, their size) and the pointer style of Accessibility
// (size, type, color); the wallpaper and the screen saver; the sound scheme and every event's sound; the
// desktop icons shown and their pictures; the accent on the taskbar; Settings' recent colors (every apply
// adds its accent to them) and the theme to come back to after high contrast; the desktop's color behind the
// picture (the wallpaper's).
class Kept
{
public:
    static Kept take()
    {
        Kept kept;
        for (const auto& spec : kKeys)
        {
            const std::span<const std::wstring_view> names(spec.names.data(), spec.count);
            kept.m_keys.push_back(read(std::wstring(spec.path), {names.begin(), names.end()}, spec.refresh));
        }
        for (auto& path : soundEvents())
        {
            kept.m_keys.push_back(read(std::move(path), {}, Refresh::None));
        }
        kept.m_wallpapers = Wallpapers::take();
        return kept;
    }

    // Put back now, and again while Explorer finishes the apply (it writes some of these late). A second
    // theme of the same change has the values there were before the first.
    static std::shared_ptr<Kept> now()
    {
        static std::weak_ptr<Kept> last;
        auto kept = last.lock();
        if (!kept)
        {
            kept = std::make_shared<Kept>(take());
            last = kept;
        }
        return kept;
    }
    static void putBackSettled(const std::shared_ptr<Kept>& kept, std::function<void()> done)
    {
        kept->putBack();
        Settling::instance().add({.name = "theme",
                                  .look = [kept] { kept->putBack(); },
                                  .changed = [kept](std::string_view module,
                                                    Settling::Fields fields) { kept->renew(module, fields); },
                                  .done = std::move(done)});
    }

    // A module of ours wrote these fields after the theme: that is how they stay.
    void renew(std::string_view module, Settling::Fields fields)
    {
        const auto wrote = [&](std::string_view field) {
            return std::ranges::find(fields, field) != fields.end();
        };
        const auto its = [&](const Key& key) {
            if (module == "cursors")
            {
                return key.refresh == Refresh::Cursors;
            }
            if (module == "appearance")
            {
                return key.names.size() == 1 && key.names[0] == L"ColorPrevalence" &&
                       wrote("accentOnTaskbar");
            }
            return module == "tweaks" || (module == "icons" && key.refresh == Refresh::DesktopIcons) ||
                   (module == "sounds" && key.path.starts_with(L"AppEvents"));
        };
        // (The color around the pictures alone leaves them.)
        const bool pictures =
            module == "wallpaper" && std::ranges::any_of(fields, [](const std::string& field) {
                return field != "background" && field != "backgroundType";
            });
        for (Key& key : m_keys)
        {
            if (its(key))
            {
                const bool left = key.left;
                key = read(key.path, key.names, key.refresh);
                key.left = left;
            }
            // Windows names a new picture in its own time, and the color is looked after where it is set.
            const bool name = key.names.size() == 3 && key.names[0] == L"WallPaper";
            key.left = key.left || (name && pictures) ||
                       (key.refresh == Refresh::DesktopColor && module == "wallpaper" && wrote("background"));
        }
        if (pictures)
        {
            m_wallpapers = Wallpapers::take();
            m_wallpapers.unname();
        }
    }

    // Writes back what changed, deletes what appeared; what Windows holds in memory is told again.
    void putBack() const
    {
        bool cursors = false;
        bool saver = false;
        bool icons = false;
        bool desktopColor = false;
        std::optional<DWORD> size;
        for (const Key& before : m_keys)
        {
            if (before.left)
            {
                continue;
            }
            const Key now = read(before.path, before.names, before.refresh);
            if (before.values.empty() && now.values.empty())
            {
                continue; // nothing there before or now: a key that is not there is never made (the system
                          // suite)
            }
            HKEY handle = nullptr;
            if (RegCreateKeyExW(HKEY_CURRENT_USER, before.path.c_str(), 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                                &handle, nullptr) != ERROR_SUCCESS)
            {
                continue;
            }
            bool changed = false;
            for (const auto& value : before.values)
            {
                const auto there = std::ranges::find(now.values, value.name, &Value::name);
                if (there == now.values.end() || there->type != value.type || there->data != value.data)
                {
                    RegSetValueExW(handle, value.name.c_str(), 0, value.type, value.data.data(),
                                   static_cast<DWORD>(value.data.size()));
                    changed = true;
                    if (before.refresh == Refresh::Cursors && value.name == L"CursorBaseSize" &&
                        value.type == REG_DWORD && value.data.size() == sizeof(DWORD))
                    {
                        DWORD pixels = 0;
                        std::memcpy(&pixels, value.data.data(), sizeof(pixels));
                        size = pixels;
                    }
                }
            }
            for (const auto& value : now.values)
            {
                if (std::ranges::find(before.values, value.name, &Value::name) == before.values.end())
                {
                    RegDeleteValueW(handle, value.name.c_str());
                    changed = true;
                }
            }
            RegCloseKey(handle);
            cursors = cursors || (changed && before.refresh == Refresh::Cursors);
            saver = saver || (changed && before.refresh == Refresh::ScreenSaver);
            icons = icons || (changed && before.refresh == Refresh::DesktopIcons);
            desktopColor = desktopColor || (changed && before.refresh == Refresh::DesktopColor);
        }
        if (cursors)
        {
            SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0);
            if (size)
            {
                constexpr UINT kSetCursorBaseSize = 0x2029; // SPI_SETCURSORBASESIZE
                SystemParametersInfoW(kSetCursorBaseSize, 0,
                                      reinterpret_cast<PVOID>(
                                          static_cast<UINT_PTR>(*size)), // NOLINT(performance-no-int-to-ptr)
                                      0);
            }
            log::info("theme: the pointers a theme apply changed are back");
        }
        if (saver)
        {
            // Windows keeps the screen saver's switch and wait in memory too.
            const auto text = [](const wchar_t* name) {
                return readString(LR"(Control Panel\Desktop)", name).value_or(L"");
            };
            const bool active = text(L"ScreenSaveActive") == L"1";
            const UINT seconds =
                static_cast<UINT>(std::wcstoul(text(L"ScreenSaveTimeOut").c_str(), nullptr, 10));
            SystemParametersInfoW(SPI_SETSCREENSAVEACTIVE, active ? TRUE : FALSE, nullptr, SPIF_SENDCHANGE);
            if (seconds > 0)
            {
                SystemParametersInfoW(SPI_SETSCREENSAVETIMEOUT, seconds, nullptr, SPIF_SENDCHANGE);
            }
            log::info("theme: the screen saver a theme apply changed is back");
        }
        if (icons)
        {
            SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, nullptr, nullptr);
            log::info("theme: the desktop icons a theme apply changed are back");
        }
        if (desktopColor)
        {
            // Windows keeps it in memory too ("R G B" in the registry).
            unsigned red = 0;
            unsigned green = 0;
            unsigned blue = 0;
            const auto text = readString(LR"(Control Panel\Colors)", L"Background").value_or(L"");
            if (swscanf_s(text.c_str(), L"%u %u %u", &red, &green, &blue) == 3 && red < 256 && green < 256 &&
                blue < 256)
            {
                const INT element = COLOR_DESKTOP;
                const COLORREF color = RGB(red, green, blue);
                SetSysColors(1, &element, &color);
            }
            log::info("theme: the desktop color a theme apply changed is back");
        }
        m_wallpapers.putBack();
    }

private:
    enum class Refresh : std::uint8_t
    {
        None,
        Cursors,
        ScreenSaver,
        DesktopIcons,
        DesktopColor,
    };
    struct Value
    {
        std::wstring name;
        DWORD type = 0;
        std::vector<BYTE> data;
    };
    struct Key
    {
        std::wstring path;
        std::vector<std::wstring_view> names; // none: every value of the key
        Refresh refresh = Refresh::None;
        std::vector<Value> values;
        bool left = false; // not looked after anymore
    };
    struct Spec
    {
        std::wstring_view path;
        std::array<std::wstring_view, 4> names; // `count` of them; none: every value of the key
        std::size_t count = 0;
        Refresh refresh = Refresh::None;
    };
    static constexpr std::array<Spec, 17> kKeys = {{
        {LR"(Control Panel\Cursors)", {}, 0, Refresh::Cursors},
        {LR"(Software\Microsoft\Accessibility)",
         {L"CursorSize", L"CursorType", L"CursorColor"},
         3,
         Refresh::Cursors},
        {LR"(Control Panel\Desktop)", {L"WallPaper", L"WallpaperStyle", L"TileWallpaper"}, 3, Refresh::None},
        {LR"(Control Panel\Colors)", {L"Background"}, 1, Refresh::DesktopColor},
        {LR"(Control Panel\Desktop)",
         {L"SCRNSAVE.EXE", L"ScreenSaveActive", L"ScreenSaveTimeOut", L"ScreenSaverIsSecure"},
         4,
         Refresh::ScreenSaver},
        {LR"(AppEvents\Schemes)", {}, 0, Refresh::None},
        {LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons\NewStartPanel)",
         {},
         0,
         Refresh::DesktopIcons},
        {LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\HideDesktopIcons\ClassicStartMenu)",
         {},
         0,
         Refresh::DesktopIcons},
        // The desktop icons' pictures (This PC, the user's files, Network, Recycle Bin, Control Panel).
        {LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\CLSID\{20D04FE0-3AEA-1069-A2D8-08002B30309D}\DefaultIcon)",
         {},
         0,
         Refresh::DesktopIcons},
        {LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\CLSID\{59031a47-3f72-44a7-89c5-5595fe6b30ee}\DefaultIcon)",
         {},
         0,
         Refresh::DesktopIcons},
        {LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\CLSID\{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}\DefaultIcon)",
         {},
         0,
         Refresh::DesktopIcons},
        {LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\CLSID\{645FF040-5081-101B-9F08-00AA002F954E}\DefaultIcon)",
         {},
         0,
         Refresh::DesktopIcons},
        {LR"(Software\Microsoft\Windows\CurrentVersion\Explorer\CLSID\{5399E694-6CE5-4D6C-8FCE-1D8870FDCBA0}\DefaultIcon)",
         {},
         0,
         Refresh::DesktopIcons},
        // The accent on Start and the taskbar: Windows 11 25H2 turns it off by itself with a light theme, and
        // a dark one does not bring it back.
        {LR"(Software\Microsoft\Windows\CurrentVersion\Themes\Personalize)",
         {L"ColorPrevalence"},
         1,
         Refresh::None},
        {LR"(Software\Microsoft\Windows\CurrentVersion\Themes\History\Colors)", {}, 0, Refresh::None},
        {LR"(Software\Microsoft\Windows\CurrentVersion\Themes\History)", {L"AutoColor"}, 1, Refresh::None},
        // The theme Windows goes back to after high contrast: the user's, never a theme of ours.
        {LR"(Software\Microsoft\Windows\CurrentVersion\Themes)",
         {L"Pre-High Contrast Scheme"},
         1,
         Refresh::None},
    }};

    // Every event's sound: AppEvents\Schemes\Apps\<app>\<event>\.Current.
    static std::vector<std::wstring> soundEvents()
    {
        std::vector<std::wstring> paths;
        const std::wstring apps = LR"(AppEvents\Schemes\Apps)";
        const auto subkeys = [](const std::wstring& path) {
            std::vector<std::wstring> names;
            HKEY handle = nullptr;
            if (RegOpenKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, KEY_ENUMERATE_SUB_KEYS, &handle) !=
                ERROR_SUCCESS)
            {
                return names;
            }
            for (DWORD i = 0; i < 512; ++i)
            {
                std::array<wchar_t, 256> name{};
                auto size = static_cast<DWORD>(name.size());
                if (RegEnumKeyExW(handle, i, name.data(), &size, nullptr, nullptr, nullptr, nullptr) !=
                    ERROR_SUCCESS)
                {
                    break;
                }
                names.emplace_back(name.data(), size);
            }
            RegCloseKey(handle);
            return names;
        };
        for (const auto& app : subkeys(apps))
        {
            const std::wstring appKey = std::format(L"{}\\{}", apps, app);
            for (const auto& event : subkeys(appKey))
            {
                paths.push_back(std::format(L"{}\\{}\\.Current", appKey, event));
            }
        }
        return paths;
    }

    static Key read(std::wstring path, std::vector<std::wstring_view> names, Refresh refresh)
    {
        Key key{std::move(path), std::move(names), refresh, {}, false};
        HKEY handle = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, key.path.c_str(), 0, KEY_QUERY_VALUE, &handle) != ERROR_SUCCESS)
        {
            return key;
        }
        for (DWORD i = 0; i < 256; ++i)
        {
            std::array<wchar_t, 256> name{};
            auto nameSize = static_cast<DWORD>(name.size());
            std::vector<BYTE> data(4096);
            auto dataSize = static_cast<DWORD>(data.size());
            DWORD type = 0;
            if (RegEnumValueW(handle, i, name.data(), &nameSize, nullptr, &type, data.data(), &dataSize) !=
                ERROR_SUCCESS)
            {
                break;
            }
            const std::wstring valueName(name.data(), nameSize);
            if (!key.names.empty() && std::ranges::find(key.names, valueName) == key.names.end())
            {
                continue;
            }
            data.resize(dataSize);
            key.values.push_back({valueName, type, std::move(data)});
        }
        RegCloseKey(handle);
        return key;
    }

    std::vector<Key> m_keys;
    Wallpapers m_wallpapers;
};

// "@%SystemRoot%\System32\themeui.dll,-2013" and the like: the name Settings shows.
std::wstring displayNameOf(const std::filesystem::path& file)
{
    auto theme = readThemeFile(file);
    if (!theme)
    {
        return {};
    }
    bool inTheme = false;
    for (std::size_t start = 0; start <= theme->text.size();)
    {
        const std::size_t end = theme->text.find(L'\n', start);
        const std::wstring_view line =
            trim(std::wstring_view(theme->text)
                     .substr(start, (end == std::wstring::npos ? theme->text.size() : end) - start));
        if (line.starts_with(L'['))
        {
            inTheme = equalsIgnoreCase(line, L"[Theme]");
        }
        else if (inTheme)
        {
            const auto equals = line.find(L'=');
            if (equals != std::wstring_view::npos &&
                equalsIgnoreCase(trim(line.substr(0, equals)), L"DisplayName"))
            {
                std::wstring value(trim(line.substr(equals + 1)));
                if (value.starts_with(L'@'))
                {
                    std::array<wchar_t, 512> resolved{};
                    if (SUCCEEDED(SHLoadIndirectString(value.c_str(), resolved.data(),
                                                       static_cast<UINT>(resolved.size()), nullptr)))
                    {
                        value = resolved.data();
                    }
                }
                return value;
            }
        }
        if (end == std::wstring::npos)
        {
            break;
        }
        start = end + 1;
    }
    return {};
}

struct ManagedTheme
{
    std::filesystem::path path;
    std::wstring_view displayName;
    std::filesystem::path other; // the previous turn's file: removed once this one shows
};

Result<ManagedTheme> writeManagedTheme(const ports::ThemeLook& look)
{
    wil::unique_cotaskmem_string localAppData;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, localAppData.put())))
    {
        return fail(ErrorCode::System, "cannot find %LOCALAPPDATA%");
    }
    const std::filesystem::path themes =
        std::filesystem::path(localAppData.get()) / L"Microsoft" / L"Windows" / L"Themes";
    std::error_code ec;
    std::filesystem::create_directories(themes, ec);
    const std::filesystem::path first = themes / L"RicingManager.theme";
    const std::filesystem::path second = themes / L"RicingManager-2.theme";

    // Base: the active theme, so cursors, sounds and wallpaper entries stay the user's.
    std::filesystem::path base;
    if (const auto current = readString(kThemesKey, L"CurrentTheme"))
    {
        base = expand(*current);
    }
    auto file =
        base.empty() ? Result<ThemeFile>(fail(ErrorCode::NotFound, "no active theme")) : readThemeFile(base);
    if (!file)
    {
        log::warn("theme: active theme unreadable ({}); using aero.theme", file.error().message());
        file = readThemeFile(windowsDirectory() / L"Resources" / L"Themes" / L"aero.theme");
        if (!file)
        {
            return std::unexpected(std::move(file.error()));
        }
    }
    // Whichever of the two is not the current theme.
    const bool firstIsCurrent = !base.empty() && equalsIgnoreCase(base.lexically_normal().native(),
                                                                  first.lexically_normal().native());
    ManagedTheme managed = firstIsCurrent ? ManagedTheme{second, kManagedThemeNameB, first}
                                          : ManagedTheme{first, kManagedThemeName, second};
    const std::wstring text = buildManagedTheme(file->text, look, managed.displayName);
    if (auto written = writeFileAtomic(managed.path, encodeThemeFile(text, file->utf16)); !written)
    {
        return std::unexpected(std::move(written.error()).withContext("write the managed theme"));
    }
    return managed;
}

} // namespace

std::wstring buildManagedTheme(std::wstring_view baseTheme, const ports::ThemeLook& look,
                               std::wstring_view displayName)
{
    struct Setting
    {
        std::wstring_view section;
        std::wstring_view key;
        std::wstring value;
        bool done = false;
    };
    std::array<Setting, 4> settings = {{
        {L"Theme", L"DisplayName", std::wstring(displayName)},
        {L"VisualStyles", L"SystemMode", look.systemLight ? L"Light" : L"Dark"},
        {L"VisualStyles", L"AppMode", look.appsLight ? L"Light" : L"Dark"},
        {L"VisualStyles", L"ColorizationColor", std::format(L"0X{:08X}", look.colorizationArgb)},
    }};

    std::vector<std::wstring> lines;
    for (std::size_t start = 0; start <= baseTheme.size();)
    {
        const std::size_t end = baseTheme.find(L'\n', start);
        std::wstring_view line =
            baseTheme.substr(start, (end == std::wstring_view::npos ? baseTheme.size() : end) - start);
        if (line.ends_with(L'\r'))
        {
            line.remove_suffix(1);
        }
        lines.emplace_back(line);
        if (end == std::wstring_view::npos)
        {
            break;
        }
        start = end + 1;
    }
    while (!lines.empty() && trim(lines.back()).empty())
    {
        lines.pop_back();
    }

    // Replace existing keys; remember where each section ends to insert missing ones.
    std::wstring section;
    std::vector<std::pair<std::wstring, std::size_t>> sectionEnds; // section -> index after its last line
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        const std::wstring_view line = trim(lines[i]);
        if (line.starts_with(L'[') && line.ends_with(L']'))
        {
            section = std::wstring(line.substr(1, line.size() - 2));
            sectionEnds.emplace_back(section, i + 1);
            continue;
        }
        if (!line.empty() && !sectionEnds.empty())
        {
            sectionEnds.back().second = i + 1;
        }
        const auto equals = line.find(L'=');
        if (equals == std::wstring_view::npos)
        {
            continue;
        }
        const std::wstring_view key = trim(line.substr(0, equals));
        for (auto& setting : settings)
        {
            if (equalsIgnoreCase(section, setting.section) && equalsIgnoreCase(key, setting.key))
            {
                lines[i] = std::format(L"{}={}", setting.key, setting.value);
                setting.done = true;
            }
        }
    }

    // Insert missing keys at the end of their section (from the bottom, so indexes stay valid).
    for (auto it = sectionEnds.rbegin(); it != sectionEnds.rend(); ++it)
    {
        for (auto& setting : settings)
        {
            if (!setting.done && equalsIgnoreCase(it->first, setting.section))
            {
                lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(it->second),
                             std::format(L"{}={}", setting.key, setting.value));
                setting.done = true;
            }
        }
    }
    // Sections that do not exist at all.
    for (const std::wstring_view missing : {std::wstring_view(L"Theme"), std::wstring_view(L"VisualStyles")})
    {
        bool header = false;
        for (auto& setting : settings)
        {
            if (!setting.done && setting.section == missing)
            {
                if (!header)
                {
                    lines.emplace_back();
                    lines.push_back(std::format(L"[{}]", missing));
                    header = true;
                }
                lines.push_back(std::format(L"{}={}", setting.key, setting.value));
                setting.done = true;
            }
        }
    }

    std::wstring out;
    for (const auto& line : lines)
    {
        out += line;
        out += L"\r\n";
    }
    return out;
}

Result<void> Win32ThemeApi::applyLook(const ports::ThemeLook& look)
{
    // Windows sometimes takes a theme and keeps the old accent (seen right after Explorer
    // restarts, and switching from light to dark): a turn that does not show is applied again —
    // as the other turn's file, and the last time through the legacy manager. A theme shows in a
    // few hundred ms (S4: ~200 ms); one that has not after 1.2 s waits for the next try.
    constexpr int kTurns = 3;
    constexpr std::array<std::chrono::milliseconds, kTurns - 1> kTurnEnds = {std::chrono::milliseconds(1200),
                                                                             std::chrono::milliseconds(3000)};
    const auto kept = Kept::now();
    const AccentCopy accent{};
    const auto keep =
        wil::scope_exit([&] { Kept::putBackSettled(kept, [accent, look] { accent.follow(look); }); });
    const auto start = std::chrono::steady_clock::now();
    const auto deadline = start + m_wait;
    for (int turn = 1; turn <= kTurns; ++turn)
    {
        auto managed = writeManagedTheme(look);
        if (!managed)
        {
            return std::unexpected(std::move(managed.error()));
        }

        // A dedicated STA thread: the caller's apartment is unknown, and a COM call into Explorer
        // may block (the --apply-helper process timeout covers that case).
        HRESULT result = E_FAIL;
        std::thread worker([&] {
            const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            if (FAILED(init))
            {
                result = init;
                return;
            }
            result = turn < kTurns ? applyByIndex(managed->displayName) : HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
            if (result == HRESULT_FROM_WIN32(ERROR_NOT_FOUND))
            {
                if (turn < kTurns)
                {
                    log::warn("theme: managed theme not listed by IThemeManager2; using the legacy manager");
                }
                result = applyLegacy(managed->path);
            }
            CoUninitialize();
        });
        worker.join();
        if (FAILED(result))
        {
            return std::unexpected(hresultError(result, "apply the managed theme"));
        }

        const auto turnEnd = turn == kTurns
                                 ? deadline
                                 : std::min(deadline, start + kTurnEnds[static_cast<std::size_t>(turn - 1)]);
        while (!registryShows(look) && std::chrono::steady_clock::now() < turnEnd)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        if (registryShows(look))
        {
            if (turn > 1)
            {
                log::info("theme: shown on try {}", turn);
            }
            // The other turn's file goes: Settings lists one "Ricing Manager" theme, the current one.
            std::error_code ec;
            std::filesystem::remove(managed->other, ec);
            return {};
        }
        if (turn < kTurns)
        {
            log::warn("theme: not shown yet ({}); applying it again", lookDifference(look));
        }
    }
    return fail(ErrorCode::Timeout,
                std::format("Windows did not report the new theme in time ({})", lookDifference(look)));
}

Result<void> Win32ThemeApi::nameCurrentTheme(const std::string& file)
{
    auto wide = utf8To16(file);
    if (!wide)
    {
        return std::unexpected(std::move(wide.error()));
    }
    const auto bytes = static_cast<DWORD>((wide->size() + 1) * sizeof(wchar_t));
    // Windows may still be writing these from the last apply: written again a moment later. The theme to
    // come back to after high contrast is Windows' to keep, but never one of ours: that would bring a
    // rice's look back.
    const auto ours = [](const std::wstring& path) {
        const std::wstring name = std::filesystem::path(path).filename().native();
        return name.size() >= 13 && equalsIgnoreCase(std::wstring_view(name).substr(0, 13), L"RicingManager");
    };
    for (int round = 0; round < 2; ++round)
    {
        if (const LSTATUS status = RegSetKeyValueW(HKEY_CURRENT_USER, std::wstring(kThemesKey).c_str(),
                                                   L"CurrentTheme", REG_SZ, wide->c_str(), bytes);
            status != ERROR_SUCCESS)
        {
            return std::unexpected(win32Error(static_cast<std::uint32_t>(status), "name the current theme"));
        }
        if (const auto highContrast = readString(kThemesKey, L"Pre-High Contrast Scheme");
            highContrast && ours(*highContrast))
        {
            RegSetKeyValueW(HKEY_CURRENT_USER, std::wstring(kThemesKey).c_str(), L"Pre-High Contrast Scheme",
                            REG_SZ, wide->c_str(), bytes);
        }
        if (round == 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
    }
    return {};
}

void Win32ThemeApi::forgetManagedThemes()
{
    wil::unique_cotaskmem_string localAppData;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, localAppData.put())))
    {
        return;
    }
    const std::filesystem::path themes =
        std::filesystem::path(localAppData.get()) / L"Microsoft" / L"Windows" / L"Themes";
    const std::wstring current = expand(readString(kThemesKey, L"CurrentTheme").value_or(L""));
    for (const auto* name : {L"RicingManager.theme", L"RicingManager-2.theme"})
    {
        const std::filesystem::path file = themes / name;
        if (equalsIgnoreCase(file.lexically_normal().native(),
                             std::filesystem::path(current).lexically_normal().native()))
        {
            return; // one of ours is the current theme after all: both stay
        }
    }
    std::error_code ec;
    std::filesystem::remove(themes / L"RicingManager.theme", ec);
    std::filesystem::remove(themes / L"RicingManager-2.theme", ec);
}

Result<bool> Win32ThemeApi::putBackThemeFile(const std::string& copy, const std::string& file)
{
    auto from = expandEnvironment(copy);
    if (!from)
    {
        return std::unexpected(std::move(from.error()));
    }
    auto to = expandEnvironment(file);
    if (!to)
    {
        return std::unexpected(std::move(to.error()));
    }
    constexpr std::uint64_t kThemeMaxBytes = 1024 * 1024; // a .theme is a few KB of text
    auto kept = readFileLimited(*from, kThemeMaxBytes);
    if (!kept)
    {
        return std::unexpected(std::move(kept.error()).withContext("read the copy of the theme"));
    }
    std::error_code ec;
    if (std::filesystem::is_regular_file(*to, ec))
    {
        if (auto now = readFileLimited(*to, kThemeMaxBytes); now && *now == *kept)
        {
            return false; // as the snapshot kept it (a theme saved under a name of its own)
        }
    }
    std::filesystem::create_directories(to->parent_path(), ec);
    if (auto written = writeFileAtomic(*to, *kept); !written)
    {
        return std::unexpected(std::move(written.error()).withContext("put the theme file back"));
    }
    log::info("theme: {} is back as it was when the snapshot was taken", file);
    return true;
}

Result<void> Win32ThemeApi::applyThemeFile(const std::string& file)
{
    auto wide = utf8To16(file);
    if (!wide)
    {
        return std::unexpected(std::move(wide.error()));
    }
    const std::filesystem::path path(expand(*wide));
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec))
    {
        return fail(ErrorCode::NotFound, std::format("the theme {} is gone", file));
    }
    const auto kept = Kept::now();
    const AccentCopy accent{};
    const auto keep =
        wil::scope_exit([&] { Kept::putBackSettled(kept, [accent] { accent.followTheme(); }); });
    const std::wstring name = displayNameOf(path);
    HRESULT result = E_FAIL;
    std::thread worker([&] {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(init))
        {
            result = init;
            return;
        }
        // The look only (Windows' list knows it by its name); else the whole file, the pointers kept.
        result = name.empty() ? HRESULT_FROM_WIN32(ERROR_NOT_FOUND) : applyByIndex(name);
        if (result == HRESULT_FROM_WIN32(ERROR_NOT_FOUND))
        {
            result = applyLegacy(path);
        }
        CoUninitialize();
    });
    worker.join();
    if (FAILED(result))
    {
        return std::unexpected(hresultError(result, "apply the theme again"));
    }
    // Windows takes it in the background: until it names the file as the current theme.
    const auto deadline = std::chrono::steady_clock::now() + m_wait;
    while (std::chrono::steady_clock::now() < deadline)
    {
        if (const auto current = readString(kThemesKey, L"CurrentTheme");
            current && equalsIgnoreCase(expand(*current), path.native()))
        {
            return {};
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    log::warn("theme: Windows does not name {} as the current theme yet", file);
    return {};
}

} // namespace rmw::platform
