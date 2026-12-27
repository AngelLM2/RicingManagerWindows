#include "Frame.hpp"

#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

#include <array>
#include <utility>

namespace rmw::settingsapp
{
namespace
{

UINT dpiOf(HWND window)
{
    const UINT dpi = GetDpiForWindow(window);
    return dpi == 0 ? USER_DEFAULT_SCREEN_DPI : dpi;
}

// The border one grabs to size the window (it reaches out of the screen when maximized).
int borderOf(HWND window)
{
    const UINT dpi = dpiOf(window);
    return GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

// A maximized window covers a taskbar that hides itself: one pixel is left where it waits, or it could not
// be called back.
void leaveRoomForHiddenTaskbar(HWND window, RECT& client)
{
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) == FALSE)
    {
        return;
    }
    constexpr std::array<UINT, 4> kEdges{ABE_TOP, ABE_BOTTOM, ABE_LEFT, ABE_RIGHT};
    for (const UINT edge : kEdges)
    {
        APPBARDATA bar{};
        bar.cbSize = sizeof(bar);
        bar.uEdge = edge;
        bar.rc = monitor.rcMonitor;
        if (SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &bar) == 0)
        {
            continue;
        }
        switch (edge)
        {
        case ABE_TOP:
            ++client.top;
            break;
        case ABE_BOTTOM:
            --client.bottom;
            break;
        case ABE_LEFT:
            ++client.left;
            break;
        default:
            --client.right;
            break;
        }
    }
}

} // namespace

Frame::Frame(std::function<Caption()> caption, std::function<void(bool)> hot)
    : m_caption(std::move(caption))
    , m_hot(std::move(hot))
{
}

bool Frame::attach(HWND window)
{
    m_attached = true;
    // Its frame is asked for again, now without the caption.
    m_attached = SetWindowPos(window, nullptr, 0, 0, 0, 0,
                              SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED) != FALSE;
    return m_attached;
}

LRESULT Frame::hitTest(HWND window, POINT screen, LRESULT otherwise) const
{
    if (otherwise != HTCLIENT)
    {
        return otherwise; // the borders at the sides and below stay Windows'
    }
    POINT at = screen;
    RECT client{};
    if (ScreenToClient(window, &at) == FALSE || GetClientRect(window, &client) == FALSE)
    {
        return otherwise;
    }
    if (IsZoomed(window) == FALSE)
    {
        // The border above went with the caption: its place is the first pixels of the window.
        const int border = borderOf(window);
        if (at.y < border)
        {
            return at.x < border ? HTTOPLEFT : at.x >= client.right - border ? HTTOPRIGHT : HTTOP;
        }
    }
    const float scale = static_cast<float>(dpiOf(window)) / USER_DEFAULT_SCREEN_DPI;
    const float x = static_cast<float>(at.x) / scale;
    const float y = static_cast<float>(at.y) / scale;
    const Caption caption = m_caption();
    if (y >= caption.height)
    {
        return HTCLIENT;
    }
    if (x >= caption.maximizeAt && x < caption.maximizeAt + caption.buttonWidth)
    {
        return HTMAXBUTTON;
    }
    return x < caption.brandEnd || (x >= caption.dragFrom && x < caption.dragTo) ? HTCAPTION : HTCLIENT;
}

void Frame::setHot(bool hot)
{
    if (m_isHot != hot)
    {
        m_isHot = hot;
        m_hot(hot);
    }
}

std::optional<LRESULT> Frame::handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                     const std::function<LRESULT()>& next)
{
    if (!m_attached)
    {
        return std::nullopt;
    }
    switch (message)
    {
    case WM_NCCALCSIZE: {
        if (wParam == FALSE)
        {
            return std::nullopt;
        }
        auto& client = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam)->rgrc[0]; // NOLINT(performance-no-int-to-ptr)
        const LONG top = client.top;
        const LRESULT result = next(); // the borders at the sides and below
        if (result != 0)
        {
            return result;
        }
        client.top = top;
        if (IsZoomed(window) != FALSE)
        {
            client.top += borderOf(window);
            leaveRoomForHiddenTaskbar(window, client);
        }
        return 0;
    }
    case WM_DPICHANGED: {
        // winit makes the window as large as a caption asks for, and there is none: at every monitor of another
        // scale it would grow by one. The size Windows suggests is the right one.
        const RECT suggested = *reinterpret_cast<const RECT*>(lParam); // NOLINT(performance-no-int-to-ptr)
        const LRESULT result = next();
        if (IsZoomed(window) == FALSE)
        {
            SetWindowPos(window, nullptr, suggested.left, suggested.top, suggested.right - suggested.left,
                         suggested.bottom - suggested.top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return result;
    }
    case WM_NCHITTEST:
        return hitTest(window, {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)}, next());
    // Maximize is Windows' to point at (its layouts), so its clicks come here and not to Slint.
    case WM_NCMOUSEMOVE: {
        const bool over = wParam == HTMAXBUTTON;
        if (over && !m_isHot)
        {
            TRACKMOUSEEVENT track{};
            track.cbSize = sizeof(track);
            track.dwFlags = TME_LEAVE | TME_NONCLIENT;
            track.hwndTrack = window;
            TrackMouseEvent(&track);
        }
        setHot(over);
        return std::nullopt;
    }
    case WM_NCMOUSELEAVE:
        m_pressed = false;
        setHot(false);
        return std::nullopt;
    case WM_MOUSEMOVE:
        m_pressed = false;
        setHot(false);
        return std::nullopt;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        m_pressed = wParam == HTMAXBUTTON;
        return m_pressed ? std::optional<LRESULT>(0) : std::nullopt;
    case WM_NCLBUTTONUP:
        if (wParam == HTMAXBUTTON && std::exchange(m_pressed, false))
        {
            setHot(false);
            ShowWindow(window, IsZoomed(window) != FALSE ? SW_RESTORE : SW_MAXIMIZE);
            return 0;
        }
        return std::nullopt;
    default:
        return std::nullopt;
    }
}

void colorFrame(HWND window, bool dark, COLORREF caption, COLORREF border)
{
    if (window == nullptr)
    {
        return;
    }
    const BOOL darkMode = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &darkMode, sizeof(darkMode));
    DwmSetWindowAttribute(window, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    DwmSetWindowAttribute(window, DWMWA_BORDER_COLOR, &border, sizeof(border));
}

bool windowsAnimates()
{
    BOOL animates = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animates, 0) == FALSE || animates != FALSE;
}

} // namespace rmw::settingsapp
