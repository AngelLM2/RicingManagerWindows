#include "ScreenWatch.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <utility>

namespace rmw::barapp
{
namespace
{

using namespace std::chrono_literals;

constexpr auto kLookEvery = 50ms;
constexpr auto kSwitcherSettles = 130ms; // a quick Alt+Tab is over before the bar would have moved

ScreenWatch* g_watch =
    nullptr; // NOLINT(cppcoreguidelines-avoid-non-const-global-variables): UI thread; hooks carry no context

} // namespace

struct ScreenWatch::Access
{
    static void CALLBACK onEvent(HWINEVENTHOOK, DWORD event, HWND, LONG object, LONG, DWORD, DWORD)
    {
        if (g_watch == nullptr || (event == EVENT_SYSTEM_FOREGROUND && object != OBJID_WINDOW))
        {
            return;
        }
        if (event == EVENT_SYSTEM_MOVESIZESTART || event == EVENT_SYSTEM_MOVESIZEEND)
        {
            g_watch->m_state.dragging = event == EVENT_SYSTEM_MOVESIZESTART;
        }
        else
        {
            g_watch->m_front(); // another in front, or one put away or brought back
        }
        g_watch->look();
    }
};

Switcher switcherOf(std::wstring_view windowClass, bool altHeld) noexcept
{
    constexpr std::array<std::wstring_view, 3> kSwitchers = {
        L"XamlExplorerHostIslandWindow", // Windows 11: both
        L"MultitaskingViewFrame",        // Windows 10: both
        L"TaskSwitcherWnd",              // the old Alt+Tab
    };
    for (const std::wstring_view name : kSwitchers)
    {
        if (windowClass == name)
        {
            return altHeld || name == kSwitchers.back() ? Switcher::AltTab : Switcher::TaskView;
        }
    }
    return Switcher::None;
}

bool fullscreenOn(void* monitor) noexcept
{
    const HWND front = GetForegroundWindow();
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    RECT rect{};
    if (front == nullptr || IsZoomed(front) != FALSE ||
        MonitorFromWindow(front, MONITOR_DEFAULTTONULL) != monitor ||
        GetMonitorInfoW(static_cast<HMONITOR>(monitor), &info) == FALSE ||
        GetWindowRect(front, &rect) == FALSE)
    {
        return false;
    }
    // The desktop and Windows' own switcher cover the monitor too.
    std::array<wchar_t, 64> name{};
    GetClassNameW(front, name.data(), static_cast<int>(name.size()));
    const std::wstring_view kind(name.data());
    constexpr std::array<std::wstring_view, 6> kNotApps = {L"Progman",
                                                           L"WorkerW",
                                                           L"XamlExplorerHostIslandWindow",
                                                           L"MultitaskingViewFrame",
                                                           L"Windows.UI.Core.CoreWindow",
                                                           L"ForegroundStaging"};
    return std::ranges::find(kNotApps, kind) == kNotApps.end() && rect.left <= info.rcMonitor.left &&
           rect.top <= info.rcMonitor.top && rect.right >= info.rcMonitor.right &&
           rect.bottom >= info.rcMonitor.bottom;
}

ScreenWatch::ScreenWatch(std::function<void(const State&)> changed, std::function<void()> front)
    : m_changed(std::move(changed))
    , m_front(std::move(front))
{
    g_watch = this;
    constexpr std::array<std::pair<DWORD, DWORD>, 3> kEvents = {{
        {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
        {EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MOVESIZEEND},
        {EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
    }};
    for (const auto& [first, last] : kEvents)
    {
        if (HWINEVENTHOOK hook = SetWinEventHook(first, last, nullptr, &Access::onEvent, 0, 0,
                                                 WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS))
        {
            m_hooks.push_back(hook);
        }
    }
}

ScreenWatch::~ScreenWatch()
{
    m_timer.stop();
    for (void* hook : m_hooks)
    {
        UnhookWinEvent(static_cast<HWINEVENTHOOK>(hook));
    }
    g_watch = nullptr;
}

void ScreenWatch::look()
{
    std::array<wchar_t, 64> name{};
    const HWND front = GetForegroundWindow();
    if (front != nullptr)
    {
        GetClassNameW(front, name.data(), static_cast<int>(name.size()));
    }
    const auto now = std::chrono::steady_clock::now();
    const Switcher there = switcherOf(name.data(), GetAsyncKeyState(VK_MENU) < 0);
    if (there == Switcher::None)
    {
        m_since = {};
    }
    else if (m_since == std::chrono::steady_clock::time_point{})
    {
        m_since = now;
    }
    // What it was when it came: letting go of Alt does not turn the switcher into Task View.
    if (there == Switcher::None)
    {
        m_state.switcher = Switcher::None;
    }
    else if (m_state.switcher == Switcher::None && now - m_since >= kSwitcherSettles)
    {
        m_state.switcher = there;
    }
    if (m_state.dragging && GetAsyncKeyState(VK_LBUTTON) >= 0 && GetAsyncKeyState(VK_RBUTTON) >= 0)
    {
        m_state.dragging = false; // the end of it went unheard
    }
    POINT cursor{};
    GetCursorPos(&cursor);
    m_state.x = cursor.x;
    m_state.y = cursor.y;
    m_changed(m_state);
    if (there != Switcher::None || m_state.dragging)
    {
        if (!m_timer.running())
        {
            m_timer.start(slint::TimerMode::Repeated, kLookEvery, [this] { look(); });
        }
    }
    else
    {
        m_timer.stop();
    }
}

} // namespace rmw::barapp
