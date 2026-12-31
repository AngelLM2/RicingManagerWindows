#include "rmw/platform/NativeTaskbar.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>

namespace rmw::platform
{
namespace
{

std::atomic<NativeTaskbarHider*> g_hider{nullptr}; // WinEvent callbacks carry no context

std::vector<HWND> taskbarWindows()
{
    std::vector<HWND> windows;
    if (auto* const primary = static_cast<HWND>(nativeTrayWindow()))
    {
        windows.push_back(primary);
    }
    EnumWindows(
        [](HWND window, LPARAM list) -> BOOL {
            wchar_t name[64] = {}; // NOLINT(modernize-avoid-c-arrays): GetClassName's buffer
            if (GetClassNameW(window, name, static_cast<int>(std::size(name))) > 0 &&
                lstrcmpW(name, L"Shell_SecondaryTrayWnd") == 0)
            {
                // NOLINTNEXTLINE(performance-no-int-to-ptr): EnumWindows hands our pointer back
                reinterpret_cast<std::vector<HWND>*>(list)->push_back(window);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&windows));
    return windows;
}

} // namespace

void* nativeTrayWindow() noexcept
{
    // Top-level windows of that class, front to back: ours (if any) comes first.
    for (HWND window = FindWindowExW(nullptr, nullptr, L"Shell_TrayWnd", nullptr); window != nullptr;
         window = FindWindowExW(nullptr, window, L"Shell_TrayWnd", nullptr))
    {
        if (GetPropW(window, kTraySpyProperty) == nullptr)
        {
            return window;
        }
    }
    return nullptr;
}

void askAppsForTrayIcons() noexcept
{
    struct Invitation
    {
        UINT message = 0;
        DWORD self = 0;

        void ask(HWND window) const noexcept
        {
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            if (pid != 0 && pid != self)
            {
                PostMessageW(window, message, 0, 0);
            }
        }
    };
    const Invitation invitation{RegisterWindowMessageW(L"TaskbarCreated"), GetCurrentProcessId()};
    if (invitation.message == 0)
    {
        return;
    }
    EnumWindows(
        [](HWND window, LPARAM param) -> BOOL {
            reinterpret_cast<const Invitation*>(param)->ask(window); // NOLINT(performance-no-int-to-ptr)
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&invitation));
    for (HWND window = FindWindowExW(HWND_MESSAGE, nullptr, nullptr, nullptr); window != nullptr;
         window = FindWindowExW(HWND_MESSAGE, window, nullptr, nullptr))
    {
        invitation.ask(window);
    }
}

int hiddenTaskbarDepth(void* monitor) noexcept
{
    try
    {
        for (auto* const window : taskbarWindows())
        {
            RECT rect{};
            if (IsWindowVisible(window) == FALSE && GetWindowRect(window, &rect) != FALSE &&
                MonitorFromRect(&rect, MONITOR_DEFAULTTONEAREST) == static_cast<HMONITOR>(monitor))
            {
                return static_cast<int>(std::min(rect.right - rect.left, rect.bottom - rect.top));
            }
        }
    }
    catch (...) // NOLINT(bugprone-empty-catch): only the list's allocation could fail: as if there were none
    {
    }
    return 0;
}

std::vector<void*> hiddenNativeTaskbars()
{
    std::vector<void*> hidden;
    for (auto* const window : taskbarWindows())
    {
        if (IsWindowVisible(window) == FALSE)
        {
            hidden.push_back(window);
        }
    }
    return hidden;
}

void showNativeTaskbars() noexcept
{
    try
    {
        for (auto* const window : taskbarWindows())
        {
            ShowWindowAsync(window, SW_SHOWNA);
        }
    }
    catch (...)
    {
        // never throws: only the list's allocation could fail, and then there is nothing to show
    }
}

struct NativeTaskbarHider::Access
{
    static void CALLBACK onShow(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG, DWORD, DWORD)
    {
        if (object != OBJID_WINDOW)
        {
            return;
        }
        if (auto* hider = g_hider.load())
        {
            hider->rehide(window);
        }
    }
};

NativeTaskbarHider::~NativeTaskbarHider()
{
    show();
}

void NativeTaskbarHider::hide(std::vector<void*> monitors)
{
    m_monitors = std::move(monitors);
    if (m_monitors.empty())
    {
        show();
        return;
    }
    // Only what changes: shown and hidden again, the taskbar flashed at every change of the bar.
    std::vector<void*> hidden;
    DWORD explorer = 0;
    for (auto* const window : taskbarWindows())
    {
        if (explorer == 0)
        {
            GetWindowThreadProcessId(window, &explorer);
        }
        if (ours(window))
        {
            ShowWindowAsync(window, SW_HIDE);
            hidden.push_back(window);
        }
        else if (std::ranges::find(m_hidden, static_cast<void*>(window)) != m_hidden.end())
        {
            ShowWindowAsync(window, SW_SHOWNA);
        }
    }
    m_hidden = std::move(hidden);
    g_hider = this;
    if (m_hook != nullptr && explorer == m_explorer)
    {
        return;
    }
    if (m_hook != nullptr)
    {
        UnhookWinEvent(static_cast<HWINEVENTHOOK>(m_hook));
        m_hook = nullptr;
    }
    if (explorer == 0)
    {
        return; // no Explorer: it says TaskbarCreated when it comes, and we are called again
    }
    m_explorer = explorer;
    m_hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, &Access::onShow, explorer, 0,
                             WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    if (m_hook == nullptr)
    {
        log::warn("native taskbar: cannot watch it ({}); it may come back until the bar restarts",
                  GetLastError());
    }
}

bool NativeTaskbarHider::ours(void* window) const noexcept
{
    auto* const monitor = MonitorFromWindow(static_cast<HWND>(window), MONITOR_DEFAULTTONEAREST);
    return std::ranges::find(m_monitors, static_cast<void*>(monitor)) != m_monitors.end();
}

void NativeTaskbarHider::rehide(void* window) noexcept
{
    const auto known = std::ranges::find(m_hidden, window);
    if (known == m_hidden.end())
    {
        // A monitor just plugged in gets a taskbar of its own a moment later.
        std::array<wchar_t, 64> name{};
        if (GetClassNameW(static_cast<HWND>(window), name.data(), static_cast<int>(name.size())) == 0 ||
            lstrcmpW(name.data(), L"Shell_SecondaryTrayWnd") != 0 || !ours(window))
        {
            return;
        }
        try
        {
            m_hidden.push_back(window);
        }
        catch (...) // out of memory: it stays shown
        {
            return;
        }
    }
    ShowWindowAsync(static_cast<HWND>(window), SW_HIDE);
}

void NativeTaskbarHider::show() noexcept
{
    if (m_hook != nullptr)
    {
        UnhookWinEvent(static_cast<HWINEVENTHOOK>(m_hook));
        m_hook = nullptr;
    }
    m_explorer = 0;
    NativeTaskbarHider* self = this;
    g_hider.compare_exchange_strong(self, nullptr);
    for (void* window : m_hidden)
    {
        ShowWindowAsync(static_cast<HWND>(window), SW_SHOWNA);
    }
    m_hidden.clear();
}

} // namespace rmw::platform
