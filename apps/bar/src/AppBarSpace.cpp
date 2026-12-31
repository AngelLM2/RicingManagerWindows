#include "AppBarSpace.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <shellapi.h>

#include <algorithm>
#include <utility>

namespace rmw::barapp
{
namespace
{

constexpr const wchar_t* kClassName = L"RicingManagerWindows.BarSpace";
constexpr UINT kNotified = WM_APP + 10;

} // namespace

struct AppBarSpace::Access
{
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<AppBarSpace*>( // NOLINT(performance-no-int-to-ptr)
            GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self != nullptr && message == kNotified)
        {
            try
            {
                const auto notified = self->m_notified; // it may give the space to another bar
                if (notified)
                {
                    notified(static_cast<unsigned>(wParam), lParam);
                }
            }
            catch (const std::exception& e)
            {
                log::error("bar: app bar message {}: {}", wParam, e.what());
            }
            return 0;
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
};

AppBarSpace::AppBarSpace(void* monitor)
    : m_monitor(monitor)
{
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &Access::proc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = kClassName;
    RegisterClassExW(&windowClass); // fails harmlessly when it already exists
    HWND window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClassName, L"", WS_POPUP, 0, 0, 0, 0, nullptr,
                                  nullptr, GetModuleHandleW(nullptr), nullptr);
    if (window == nullptr)
    {
        log::error("bar: no window for its space ({})", GetLastError());
        return;
    }
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    m_window = window;
}

AppBarSpace::~AppBarSpace()
{
    const auto hwnd = static_cast<HWND>(m_window);
    if (hwnd != nullptr)
    {
        // First: giving the space back makes the shell (and our own broadcast) send messages to the app
        // bars, this one included, at once; one half torn down must take none of them.
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
    }
    if (m_enrolled)
    {
        APPBARDATA data{};
        data.cbSize = sizeof(data);
        data.hWnd = hwnd;
        SHAppBarMessage(ABM_REMOVE, &data); // gives the reserved space back
    }
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (m_claimed && GetMonitorInfoW(static_cast<HMONITOR>(m_monitor), &info) != FALSE)
    {
        // The strip we set aside ourselves goes back too; announced, so Explorer works the area out
        // again its own way.
        RECT area = info.rcWork;
        area.left = std::min(area.left, static_cast<LONG>(m_granted.left));
        area.top = std::min(area.top, static_cast<LONG>(m_granted.top));
        area.right = std::max(area.right, static_cast<LONG>(m_granted.right));
        area.bottom = std::max(area.bottom, static_cast<LONG>(m_granted.bottom));
        SystemParametersInfoW(SPI_SETWORKAREA, 0, &area, SPIF_SENDCHANGE);
    }
    if (hwnd != nullptr)
    {
        DestroyWindow(hwnd);
    }
}

bool AppBarSpace::enroll()
{
    if (!m_enrolled && m_window != nullptr)
    {
        APPBARDATA data{};
        data.cbSize = sizeof(data);
        data.hWnd = static_cast<HWND>(m_window);
        data.uCallbackMessage = kNotified;
        m_enrolled = SHAppBarMessage(ABM_NEW, &data) != FALSE;
    }
    return m_enrolled;
}

bar::Rect AppBarSpace::take(unsigned edge, const bar::Rect& wanted)
{
    APPBARDATA data{};
    data.cbSize = sizeof(data);
    data.hWnd = static_cast<HWND>(m_window);
    data.uEdge = edge;
    data.rc = {wanted.left, wanted.top, wanted.right, wanted.bottom};
    SHAppBarMessage(ABM_QUERYPOS, &data);
    // The system may move the strip inward (another bar on that edge): keep our depth.
    const LONG depth = edge == ABE_TOP || edge == ABE_BOTTOM ? wanted.height() : wanted.width();
    switch (edge)
    {
    case ABE_TOP:
        data.rc.bottom = data.rc.top + depth;
        break;
    case ABE_BOTTOM:
        data.rc.top = data.rc.bottom - depth;
        break;
    case ABE_LEFT:
        data.rc.right = data.rc.left + depth;
        break;
    default:
        data.rc.left = data.rc.right - depth;
        break;
    }
    SHAppBarMessage(ABM_SETPOS, &data);
    const bar::Rect granted{data.rc.left, data.rc.top, data.rc.right, data.rc.bottom};
    if (granted != m_granted)
    {
        log::info("bar: reserves {},{} {}x{} (asked {},{} {}x{})", granted.left, granted.top, granted.width(),
                  granted.height(), wanted.left, wanted.top, wanted.width(), wanted.height());
        m_granted = granted;
    }
    return granted;
}

} // namespace rmw::barapp
