#include "Tooltip.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"

#include <algorithm>
#include <chrono>
#include <memory>
#include <utility>

// The tooltips look like the rest of Windows (comctl32 6).
#pragma comment(                                                                                             \
    linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' "                   \
            "version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace rmw::barapp
{
namespace
{

constexpr auto kTipDelay = std::chrono::milliseconds(450);
constexpr int kTipGap = 12;
constexpr int kTipMaxWidth = 400;

} // namespace

Tooltip& Tooltip::instance()
{
    static Tooltip tip;
    return tip;
}

void Tooltip::rest(std::function<std::string()> text, std::function<void()> shown)
{
    if (!m_timer)
    {
        m_timer = std::make_unique<slint::Timer>();
    }
    m_timer->start(slint::TimerMode::SingleShot, kTipDelay,
                   [this, text = std::move(text), shown = std::move(shown)] {
                       const std::string words = text();
                       POINT cursor{};
                       GetCursorPos(&cursor);
                       if (!words.empty() && show(words, cursor) && shown)
                       {
                           shown();
                       }
                   });
}

bool Tooltip::show(const std::string& text, POINT at)
{
    if (!ensure())
    {
        return false;
    }
    m_text = utf8To16Lossy(text);
    m_tool.lpszText = m_text.data();
    SendMessageW(m_window, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&m_tool));
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &monitor);
    // Shown far from the cursor first: its size is only known once it is up. Over the cursor
    // it would take the mouse from the bar (which would close it, and open it again...).
    SendMessageW(m_window, TTM_TRACKPOSITION, 0, MAKELPARAM(monitor.rcMonitor.left, monitor.rcMonitor.top));
    SendMessageW(m_window, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&m_tool));
    RECT shown{};
    GetWindowRect(m_window, &shown);
    const int width = shown.right - shown.left;
    const int height = shown.bottom - shown.top;
    const bool lowerHalf = at.y > (monitor.rcMonitor.top + monitor.rcMonitor.bottom) / 2;
    const int x = std::clamp(static_cast<int>(at.x) - (width / 2), static_cast<int>(monitor.rcMonitor.left),
                             std::max(static_cast<int>(monitor.rcMonitor.left),
                                      static_cast<int>(monitor.rcMonitor.right) - width));
    const int y =
        lowerHalf ? static_cast<int>(at.y) - height - kTipGap : static_cast<int>(at.y) + kTipGap + 8;
    SendMessageW(m_window, TTM_TRACKPOSITION, 0, MAKELPARAM(x, y));
    return true;
}

void Tooltip::hide()
{
    if (m_timer)
    {
        m_timer->stop();
    }
    if (m_window != nullptr)
    {
        SendMessageW(m_window, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&m_tool));
    }
}

void Tooltip::shutdown()
{
    hide();
    m_timer.reset();
}

bool Tooltip::ensure()
{
    if (m_window != nullptr)
    {
        return true;
    }
    INITCOMMONCONTROLSEX controls{};
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx(&controls);
    m_window =
        CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                        WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                        CW_USEDEFAULT, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (m_window == nullptr)
    {
        log::warn("bar: cannot create the tooltip window ({})", GetLastError());
        return false;
    }
    m_tool.cbSize = sizeof(m_tool);
    m_tool.uFlags = TTF_TRACK | TTF_ABSOLUTE;
    m_tool.lpszText = m_text.data();
    SendMessageW(m_window, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&m_tool));
    SendMessageW(m_window, TTM_SETMAXTIPWIDTH, 0, kTipMaxWidth); // tips may have several lines
    return true;
}

} // namespace rmw::barapp
