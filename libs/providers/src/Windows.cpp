#include "rmw/providers/Windows.hpp"

#include "rmw/base/Utf.hpp"

#include <windows.h>

#include <appmodel.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wil/com.h>
#include <wil/resource.h>

#include <initguid.h> // PKEY_AppUserModel_ID, defined here
#include <knownfolders.h>
#include <propkey.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cwctype>
#include <mutex>
#include <filesystem>
#include <span>

namespace rmw::providers
{
namespace
{

constexpr int kMaxTitle = 256;

std::atomic<void (*)()> g_changed{nullptr}; // WinEvent callbacks carry no context

// The rice's program icons (setAppIconFiles).
struct AppIconFiles
{
    std::mutex mutex;
    std::map<std::wstring, std::wstring> byProgram;
};

AppIconFiles& appIconFiles()
{
    static AppIconFiles files;
    return files;
}

// The path of the executable a window belongs to.
std::wstring executableOf(HWND hwnd)
{
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    const wil::unique_handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!process)
    {
        return {};
    }
    std::wstring path(MAX_PATH, L'\0');
    auto length = static_cast<DWORD>(path.size());
    if (QueryFullProcessImageNameW(process.get(), 0, path.data(), &length) == FALSE)
    {
        return {};
    }
    path.resize(length);
    return path;
}

// The rice's icon file for an app, or "": an identity's last part names the program
// ("C:\...\firefox.exe", "{GUID}\Mozilla Firefox\firefox.exe").
std::wstring iconFileOf(const std::wstring& identity)
{
    auto& files = appIconFiles();
    const std::scoped_lock lock(files.mutex);
    if (files.byProgram.empty())
    {
        return {};
    }
    const auto slash = identity.find_last_of(L"\\/");
    std::wstring program = identity.substr(slash == std::wstring::npos ? 0 : slash + 1);
    std::ranges::transform(program, program.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    const auto found = files.byProgram.find(program);
    return found != files.byProgram.end() ? found->second : std::wstring();
}

bool isPath(const std::wstring& identity) noexcept
{
    return identity.size() > 2 && identity[1] == L':';
}

// A path is a file; anything else is an AppUserModelID, listed in shell:AppsFolder. Null when there is none.
wil::com_ptr_nothrow<IShellItem> shellItemOf(const std::wstring& identity)
{
    wil::com_ptr_nothrow<IShellItem> item;
    const HRESULT found =
        isPath(identity) ? SHCreateItemFromParsingName(identity.c_str(), nullptr, IID_PPV_ARGS(item.put()))
                         : SHCreateItemInKnownFolder(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, identity.c_str(),
                                                     IID_PPV_ARGS(item.put()));
    if (FAILED(found))
    {
        item.reset();
    }
    return item;
}

// As shell:AppsFolder (Start) names it, in the user's language.
std::string listedName(const std::wstring& appId)
{
    wil::unique_cotaskmem_string name;
    const auto item = shellItemOf(appId);
    return item && SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY, &name)) && name ? utf16To8Lossy(name.get())
                                                                                      : std::string();
}

void CALLBACK onEvent(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG child, DWORD, DWORD)
{
    if (object != OBJID_WINDOW || child != CHILDID_SELF || window == nullptr)
    {
        return;
    }
    // A destroyed window has no ancestor anymore; anything else must be top-level.
    if (event != EVENT_OBJECT_DESTROY && GetAncestor(window, GA_ROOT) != window)
    {
        return;
    }
    if (auto* changed = g_changed.load())
    {
        changed();
    }
}

} // namespace

bool isTaskbarWindow(void* handle)
{
    const auto window = static_cast<HWND>(handle);
    if (IsWindowVisible(window) == FALSE || GetAncestor(window, GA_ROOT) != window)
    {
        return false;
    }
    const auto extended = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE));
    if ((extended & WS_EX_APPWINDOW) == 0 &&
        (GetWindow(window, GW_OWNER) != nullptr || (extended & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) != 0))
    {
        return false;
    }
    // Cloaked: on another virtual desktop, or a suspended store app.
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0)
    {
        return false;
    }
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    return process != GetCurrentProcessId() && GetWindowTextLengthW(window) > 0;
}

std::string windowTitle(void* window)
{
    std::array<wchar_t, kMaxTitle> text{};
    const int length = GetWindowTextW(static_cast<HWND>(window), text.data(), static_cast<int>(text.size()));
    return utf16To8Lossy(std::wstring_view(text.data(), static_cast<std::size_t>(std::max(0, length))));
}

std::string windowApp(void* window)
{
    return utf16To8Lossy(std::filesystem::path(executableOf(static_cast<HWND>(window))).filename().native());
}

std::vector<void*> taskbarWindows()
{
    std::vector<void*> windows;
    EnumWindows(
        [](HWND window, LPARAM list) -> BOOL {
            if (isTaskbarWindow(window))
            {
                // NOLINTNEXTLINE(performance-no-int-to-ptr): EnumWindows hands our pointer back
                reinterpret_cast<std::vector<void*>*>(list)->push_back(window);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&windows));
    return windows;
}

void* ownerWindow(void* window)
{
    HWND owner = GetAncestor(static_cast<HWND>(window), GA_ROOTOWNER);
    return owner != nullptr ? owner : window;
}

void activateWindow(void* handle)
{
    const auto window = static_cast<HWND>(handle);
    if (IsWindow(window) == FALSE)
    {
        return;
    }
    const HWND front = GetForegroundWindow();
    if ((window == front || (front != nullptr && ownerWindow(front) == window)) && IsIconic(window) == FALSE)
    {
        ShowWindowAsync(window, SW_MINIMIZE);
        return;
    }
    focusWindow(handle);
}

void focusWindow(void* handle)
{
    const auto window = static_cast<HWND>(handle);
    if (IsWindow(window) == FALSE)
    {
        return;
    }
    if (IsIconic(window) != FALSE)
    {
        ShowWindowAsync(window, SW_RESTORE);
    }
    // With a dialog open, the app's own window takes no input: the dialog is what comes forward.
    const HWND popup = GetLastActivePopup(window);
    const HWND target = popup != nullptr && IsWindowVisible(popup) != FALSE && IsWindowEnabled(popup) != FALSE
                            ? popup
                            : window;
    // After a click on the bar Windows lets us hand the foreground over; if it still refuses
    // (the foreground lock), do what Alt+Tab does.
    if (SetForegroundWindow(target) == FALSE)
    {
        SwitchToThisWindow(target, TRUE);
    }
}

void minimizeWindow(void* handle)
{
    if (IsWindow(static_cast<HWND>(handle)) != FALSE)
    {
        ShowWindowAsync(static_cast<HWND>(handle), SW_MINIMIZE);
    }
}

void closeWindow(void* handle)
{
    if (IsWindow(static_cast<HWND>(handle)) != FALSE)
    {
        PostMessageW(static_cast<HWND>(handle), WM_CLOSE, 0, 0);
    }
}

IconPixels shrinkPixels(const IconPixels& pixels, int side)
{
    const auto sourceWidth = static_cast<std::size_t>(std::max(pixels.width, 0));
    const auto sourceHeight = static_cast<std::size_t>(std::max(pixels.height, 0));
    if (side <= 0 || sourceWidth == 0 || sourceHeight == 0 || pixels.rgba.size() < sourceWidth * sourceHeight * 4 ||
        (pixels.width <= side && pixels.height <= side))
    {
        return pixels;
    }
    const double scale = static_cast<double>(side) / std::max(pixels.width, pixels.height);
    const int width = std::max(1, static_cast<int>(std::lround(pixels.width * scale)));
    const int height = std::max(1, static_cast<int>(std::lround(pixels.height * scale)));
    const double stepX = static_cast<double>(pixels.width) / width;
    const double stepY = static_cast<double>(pixels.height) / height;
    IconPixels out;
    out.width = width;
    out.height = height;
    out.rgba.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    for (int y = 0; y < height; ++y)
    {
        const double top = y * stepY;
        const double bottom = top + stepY;
        for (int x = 0; x < width; ++x)
        {
            const double left = x * stepX;
            const double right = left + stepX;
            // The colors weighed by their alpha (premultiplied): a transparent pixel's color counts for nothing.
            std::array<double, 3> color{};
            double alpha = 0.0;
            double area = 0.0;
            const auto lastY = std::min(static_cast<std::size_t>(std::ceil(bottom)), sourceHeight);
            const auto lastX = std::min(static_cast<std::size_t>(std::ceil(right)), sourceWidth);
            for (auto sy = static_cast<std::size_t>(top); sy < lastY; ++sy)
            {
                const double rowWeight =
                    std::min(bottom, static_cast<double>(sy) + 1.0) - std::max(top, static_cast<double>(sy));
                for (auto sx = static_cast<std::size_t>(left); sx < lastX; ++sx)
                {
                    const double weight =
                        rowWeight * (std::min(right, static_cast<double>(sx) + 1.0) - std::max(left, static_cast<double>(sx)));
                    const std::size_t at = ((sy * sourceWidth) + sx) * 4;
                    const double opaque = pixels.rgba[at + 3] / 255.0 * weight;
                    for (std::size_t c = 0; c < color.size(); ++c)
                    {
                        color[c] += pixels.rgba[at + c] * opaque;
                    }
                    alpha += opaque;
                    area += weight;
                }
            }
            const std::size_t to = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                                    static_cast<std::size_t>(x)) * 4;
            for (std::size_t c = 0; c < color.size(); ++c)
            {
                out.rgba[to + c] =
                    alpha > 0.0 ? static_cast<std::uint8_t>(std::clamp(std::lround(color[c] / alpha), 0L, 255L)) : 0;
            }
            out.rgba[to + 3] =
                area > 0.0 ? static_cast<std::uint8_t>(std::clamp(std::lround(alpha / area * 255.0), 0L, 255L)) : 0;
        }
    }
    return out;
}

IconPixels fitPixels(const IconPixels& pixels, int side)
{
    const int longer = std::max(pixels.width, pixels.height);
    const auto count = static_cast<std::size_t>(std::max(pixels.width, 0)) *
                       static_cast<std::size_t>(std::max(pixels.height, 0));
    if (side <= 0 || longer <= 0 || longer == side || pixels.rgba.size() < count * 4)
    {
        return pixels;
    }
    if (longer > side)
    {
        return shrinkPixels(pixels, side);
    }
    const bool whole = side % longer == 0;
    const double scale = static_cast<double>(side) / longer;
    IconPixels out;
    out.width = std::max(1, static_cast<int>(std::lround(pixels.width * scale)));
    out.height = std::max(1, static_cast<int>(std::lround(pixels.height * scale)));
    out.rgba.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4);
    const auto sample = [&](int x, int y, std::size_t channel) {
        x = std::clamp(x, 0, pixels.width - 1);
        y = std::clamp(y, 0, pixels.height - 1);
        const auto at = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(pixels.width)) +
                         static_cast<std::size_t>(x)) *
                        4;
        return static_cast<double>(pixels.rgba[at + channel]);
    };
    for (int y = 0; y < out.height; ++y)
    {
        for (int x = 0; x < out.width; ++x)
        {
            const auto to = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(out.width)) +
                             static_cast<std::size_t>(x)) *
                            4;
            if (whole)
            {
                for (std::size_t c = 0; c < 4; ++c)
                {
                    out.rgba[to + c] = static_cast<std::uint8_t>(
                        sample(static_cast<int>(x / scale), static_cast<int>(y / scale), c));
                }
                continue;
            }
            // Between the four nearest, their colors weighed by how solid they are.
            const double sx = ((x + 0.5) / scale) - 0.5;
            const double sy = ((y + 0.5) / scale) - 0.5;
            const int x0 = static_cast<int>(std::floor(sx));
            const int y0 = static_cast<int>(std::floor(sy));
            std::array<double, 3> color{};
            double alpha = 0.0;
            for (int j = 0; j < 2; ++j)
            {
                for (int i = 0; i < 2; ++i)
                {
                    const double weight =
                        (i == 0 ? 1.0 - (sx - x0) : sx - x0) * (j == 0 ? 1.0 - (sy - y0) : sy - y0);
                    const double solid = sample(x0 + i, y0 + j, 3) / 255.0 * weight;
                    alpha += solid;
                    for (std::size_t c = 0; c < color.size(); ++c)
                    {
                        color[c] += sample(x0 + i, y0 + j, c) * solid;
                    }
                }
            }
            for (std::size_t c = 0; c < color.size(); ++c)
            {
                out.rgba[to + c] =
                    alpha > 0.0
                        ? static_cast<std::uint8_t>(std::clamp(std::lround(color[c] / alpha), 0L, 255L))
                        : 0;
            }
            out.rgba[to + 3] = static_cast<std::uint8_t>(std::clamp(std::lround(alpha * 255.0), 0L, 255L));
        }
    }
    return out;
}

IconPixels iconPixels(void* handle, int size)
{
    constexpr int kMaxSide = 64;
    auto* const icon = static_cast<HICON>(handle);
    if (icon == nullptr)
    {
        return {};
    }
    if (size <= 0)
    {
        ICONINFO info{};
        if (GetIconInfo(icon, &info) == FALSE)
        {
            return {};
        }
        const wil::unique_hbitmap color(info.hbmColor);
        const wil::unique_hbitmap mask(info.hbmMask);
        BITMAP bitmap{};
        // A monochrome icon has only a mask, twice as tall as wide: the width is the side.
        if (GetObjectW(color ? color.get() : mask.get(), sizeof(bitmap), &bitmap) == 0)
        {
            return {};
        }
        size = bitmap.bmWidth;
    }
    size = std::clamp(size, 1, kMaxSide);

    BITMAPINFO bitmapInfo{};
    bitmapInfo.bmiHeader.biSize = sizeof(bitmapInfo.bmiHeader);
    bitmapInfo.bmiHeader.biWidth = size;
    bitmapInfo.bmiHeader.biHeight = -size; // top-down
    bitmapInfo.bmiHeader.biPlanes = 1;
    bitmapInfo.bmiHeader.biBitCount = 32;
    bitmapInfo.bmiHeader.biCompression = BI_RGB;
    const wil::unique_hdc dc(CreateCompatibleDC(nullptr));
    void* colorBits = nullptr;
    void* maskBits = nullptr;
    const wil::unique_hbitmap color(
        CreateDIBSection(dc.get(), &bitmapInfo, DIB_RGB_COLORS, &colorBits, nullptr, 0));
    const wil::unique_hbitmap mask(
        CreateDIBSection(dc.get(), &bitmapInfo, DIB_RGB_COLORS, &maskBits, nullptr, 0));
    if (!dc || !color || !mask)
    {
        return {};
    }
    HGDIOBJ old = SelectObject(dc.get(), color.get());
    const bool drawn = DrawIconEx(dc.get(), 0, 0, icon, size, size, 0, nullptr, DI_NORMAL) != FALSE;
    SelectObject(dc.get(), mask.get());
    DrawIconEx(dc.get(), 0, 0, icon, size, size, 0, nullptr, DI_MASK); // white = transparent
    SelectObject(dc.get(), old);
    if (!drawn)
    {
        return {};
    }

    const auto pixelCount = static_cast<std::size_t>(size) * static_cast<std::size_t>(size);
    const std::span pixels(static_cast<const std::uint32_t*>(colorBits), pixelCount);
    const std::span maskPixels(static_cast<const std::uint32_t*>(maskBits), pixelCount);
    // Old icons have no alpha channel (it stays 0): their mask says what is drawn.
    const bool alpha = std::ranges::any_of(pixels, [](std::uint32_t p) { return (p >> 24) != 0; });
    IconPixels out;
    out.width = size;
    out.height = size;
    out.rgba.resize(pixelCount * 4);
    for (std::size_t i = 0; i < pixelCount; ++i)
    {
        const std::uint32_t p = pixels[i];
        std::uint32_t a = p >> 24;
        if (!alpha)
        {
            a = (maskPixels[i] & 0x00FFFFFFU) != 0 ? 0U : 255U;
        }
        std::uint32_t r = (p >> 16) & 0xFFU;
        std::uint32_t g = (p >> 8) & 0xFFU;
        std::uint32_t b = p & 0xFFU;
        if (alpha && a != 0 && a != 255) // GDI wrote premultiplied color
        {
            r = std::min(255U, r * 255U / a);
            g = std::min(255U, g * 255U / a);
            b = std::min(255U, b * 255U / a);
        }
        out.rgba[(i * 4) + 0] = static_cast<std::uint8_t>(r);
        out.rgba[(i * 4) + 1] = static_cast<std::uint8_t>(g);
        out.rgba[(i * 4) + 2] = static_cast<std::uint8_t>(b);
        out.rgba[(i * 4) + 3] = static_cast<std::uint8_t>(a);
    }
    return out;
}

std::wstring appIdentity(void* window)
{
    auto* const hwnd = static_cast<HWND>(window);
    wil::com_ptr_nothrow<IPropertyStore> store;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(store.put()))))
    {
        wil::unique_prop_variant value;
        if (SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID, &value)) && value.vt == VT_LPWSTR &&
            value.pwszVal != nullptr && value.pwszVal[0] != L'\0')
        {
            return value.pwszVal;
        }
    }
    // A Store app's program whose window does not say (Terminal, run as administrator).
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (const wil::unique_handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)); process)
    {
        std::array<wchar_t, APPLICATION_USER_MODEL_ID_MAX_LENGTH + 1> id{};
        auto length = static_cast<UINT32>(id.size());
        if (GetApplicationUserModelId(process.get(), &length, id.data()) == ERROR_SUCCESS && id[0] != L'\0')
        {
            return id.data();
        }
    }
    return executableOf(hwnd);
}

std::string appName(const std::wstring& identity, void* window)
{
    if (!identity.empty() && !isPath(identity))
    {
        if (std::string name = listedName(identity); !name.empty())
        {
            return name;
        }
    }
    const std::wstring file = isPath(identity) ? identity
                              : window != nullptr ? executableOf(static_cast<HWND>(window))
                                                  : std::wstring();
    if (file.empty())
    {
        return {};
    }
    const std::filesystem::path path(file);
    if (lstrcmpiW(path.filename().c_str(), L"explorer.exe") == 0)
    {
        if (std::string name = listedName(L"Microsoft.Windows.Explorer"); !name.empty())
        {
            return name; // it calls itself "Windows Explorer"
        }
    }
    const auto item = shellItemOf(file);
    wil::com_ptr_nothrow<IShellItem2> details;
    wil::unique_cotaskmem_string description;
    if (item && SUCCEEDED(item->QueryInterface(IID_PPV_ARGS(details.put()))) &&
        SUCCEEDED(details->GetString(PKEY_FileDescription, &description)) && description && description.get()[0] != L'\0')
    {
        return utf16To8Lossy(description.get());
    }
    return utf16To8Lossy(path.filename().native());
}

bool hasAppIconFile(const std::wstring& identity)
{
    return !iconFileOf(identity).empty();
}

void setAppIconFiles(std::map<std::wstring, std::wstring> byProgram)
{
    auto& files = appIconFiles();
    const std::scoped_lock lock(files.mutex);
    files.byProgram = std::move(byProgram);
}

IconPixels appIconPixels(const std::wstring& given, int size)
{
    if (given.empty() || size <= 0)
    {
        return {};
    }
    // The rice's icon for the program, if it has one.
    std::wstring identity = iconFileOf(given);
    if (identity.empty())
    {
        identity = given;
    }
    const auto item = shellItemOf(identity);
    wil::com_ptr_nothrow<IShellItemImageFactory> factory;
    if (!item || FAILED(item->QueryInterface(IID_PPV_ARGS(factory.put()))))
    {
        return {};
    }
    wil::unique_hbitmap bitmap;
    if (FAILED(factory->GetImage({size, size}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, bitmap.put())))
    {
        return {};
    }
    BITMAP info{};
    if (GetObjectW(bitmap.get(), sizeof(info), &info) == 0 || info.bmWidth <= 0 || info.bmHeight <= 0 ||
        info.bmWidth > 256 || info.bmHeight > 256)
    {
        return {};
    }
    BITMAPINFO header{};
    header.bmiHeader.biSize = sizeof(header.bmiHeader);
    header.bmiHeader.biWidth = info.bmWidth;
    header.bmiHeader.biHeight = -info.bmHeight; // top-down
    header.bmiHeader.biPlanes = 1;
    header.bmiHeader.biBitCount = 32;
    header.bmiHeader.biCompression = BI_RGB;
    const auto count = static_cast<std::size_t>(info.bmWidth) * static_cast<std::size_t>(info.bmHeight);
    std::vector<std::uint32_t> bgra(count);
    const wil::unique_hdc_window screen(GetDC(nullptr));
    if (GetDIBits(screen.get(), bitmap.get(), 0, static_cast<UINT>(info.bmHeight), bgra.data(), &header,
                  DIB_RGB_COLORS) == 0)
    {
        return {};
    }
    // The Shell's bitmaps carry premultiplied alpha.
    IconPixels out;
    out.width = info.bmWidth;
    out.height = info.bmHeight;
    out.rgba.resize(count * 4);
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::uint32_t p = bgra[i];
        const std::uint32_t a = p >> 24;
        const auto straight = [a](std::uint32_t c) {
            return a == 0 || a == 255 ? c : std::min(255U, c * 255U / a);
        };
        out.rgba[(i * 4) + 0] = static_cast<std::uint8_t>(straight((p >> 16) & 0xFFU));
        out.rgba[(i * 4) + 1] = static_cast<std::uint8_t>(straight((p >> 8) & 0xFFU));
        out.rgba[(i * 4) + 2] = static_cast<std::uint8_t>(straight(p & 0xFFU));
        out.rgba[(i * 4) + 3] = static_cast<std::uint8_t>(a);
    }
    // "Bigger is fine" lets the Shell hand out its 256 px picture: kept at that size, 239 apps took the
    // bar past its memory limit.
    return shrinkPixels(out, size);
}

WindowEventHooks::WindowEventHooks(void (*changed)())
{
    g_changed = changed;
    const std::array<std::pair<DWORD, DWORD>, 5> ranges = {{
        {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
        {EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
        {EVENT_OBJECT_DESTROY, EVENT_OBJECT_HIDE},
        {EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE},
        {EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED},
    }};
    for (const auto& [first, last] : ranges)
    {
        if (HWINEVENTHOOK hook = SetWinEventHook(first, last, nullptr, &onEvent, 0, 0,
                                                 WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS))
        {
            m_hooks.push_back(hook);
        }
    }
}

WindowEventHooks::~WindowEventHooks()
{
    for (void* hook : m_hooks)
    {
        UnhookWinEvent(static_cast<HWINEVENTHOOK>(hook));
    }
    g_changed = nullptr;
}

} // namespace rmw::providers
