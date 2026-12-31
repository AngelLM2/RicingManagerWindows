#include "DropHint.hpp"

#include <windows.h>

#include <dwmapi.h>

#include <cmath>

namespace rmw::tilerapp
{
namespace
{

constexpr const wchar_t* kClass = L"RicingManagerWindows.TilerHint";
constexpr double kMostCover = 92.0; // of 255
constexpr double kStep = 0.34;      // of what is left of its way, each frame

} // namespace

DropHint::~DropHint()
{
    if (m_window != nullptr)
    {
        DestroyWindow(static_cast<HWND>(m_window));
    }
    if (m_brush != nullptr)
    {
        DeleteObject(m_brush);
    }
}

bool DropHint::ensure(std::uint32_t color)
{
    if (m_window == nullptr)
    {
        WNDCLASSEXW windowClass{};
        windowClass.cbSize = sizeof(windowClass);
        windowClass.lpfnWndProc = &DefWindowProcW;
        windowClass.hInstance = GetModuleHandleW(nullptr);
        windowClass.lpszClassName = kClass;
        RegisterClassExW(&windowClass); // again: it is there already
        m_window =
            CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass,
                            L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (m_window == nullptr)
        {
            return false;
        }
        const DWM_WINDOW_CORNER_PREFERENCE round = DWMWCP_ROUND; // Windows 11; on 10 its corners are square
        DwmSetWindowAttribute(static_cast<HWND>(m_window), DWMWA_WINDOW_CORNER_PREFERENCE, &round,
                              sizeof(round));
        const BOOL still = TRUE; // it fades by itself
        DwmSetWindowAttribute(static_cast<HWND>(m_window), DWMWA_TRANSITIONS_FORCEDISABLED, &still,
                              sizeof(still));
    }
    if (m_brush == nullptr || color != m_color)
    {
        HBRUSH const brush = CreateSolidBrush(color);
        SetClassLongPtrW(static_cast<HWND>(m_window), GCLP_HBRBACKGROUND, reinterpret_cast<LONG_PTR>(brush));
        if (m_brush != nullptr)
        {
            DeleteObject(m_brush);
        }
        m_brush = brush;
        m_color = color;
        InvalidateRect(static_cast<HWND>(m_window), nullptr, TRUE);
    }
    return true;
}

void DropHint::show(const tiling::Rect& at, Window under, std::uint32_t colorref, bool glides)
{
    if (m_to == at || !ensure(colorref))
    {
        return;
    }
    const bool appears = !m_to;
    m_to = at;
    if (appears || !glides)
    {
        // It opens from the middle of its place.
        const double inset = glides ? 0.06 : 0.0;
        m_left = at.left + (at.width() * inset);
        m_top = at.top + (at.height() * inset);
        m_right = at.right - (at.width() * inset);
        m_bottom = at.bottom - (at.height() * inset);
        m_cover = glides ? 0.0 : 1.0;
    }
    SetLayeredWindowAttributes(static_cast<HWND>(m_window), 0,
                               static_cast<BYTE>(std::lround(m_cover * kMostCover)), LWA_ALPHA);
    SetWindowPos(static_cast<HWND>(m_window), static_cast<HWND>(under), std::lround(m_left),
                 std::lround(m_top), std::lround(m_right - m_left), std::lround(m_bottom - m_top),
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void DropHint::step()
{
    if (!m_to || m_window == nullptr)
    {
        return;
    }
    const auto nearer = [](double& value, double to) {
        const double left = to - value;
        value = std::abs(left) < 0.6 ? to : value + (left * kStep);
        return left != 0.0;
    };
    bool moved = nearer(m_left, m_to->left);
    moved = nearer(m_top, m_to->top) || moved;
    moved = nearer(m_right, m_to->right) || moved;
    moved = nearer(m_bottom, m_to->bottom) || moved;
    if (m_cover < 1.0)
    {
        m_cover = m_cover > 0.97 ? 1.0 : m_cover + ((1.0 - m_cover) * kStep);
        SetLayeredWindowAttributes(static_cast<HWND>(m_window), 0,
                                   static_cast<BYTE>(std::lround(m_cover * kMostCover)), LWA_ALPHA);
    }
    if (moved)
    {
        SetWindowPos(static_cast<HWND>(m_window), nullptr, std::lround(m_left), std::lround(m_top),
                     std::lround(m_right - m_left), std::lround(m_bottom - m_top),
                     SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER);
    }
}

void DropHint::hide()
{
    if (m_to && m_window != nullptr)
    {
        ShowWindow(static_cast<HWND>(m_window), SW_HIDE);
    }
    m_to.reset();
    m_cover = 0.0;
}

} // namespace rmw::tilerapp
