#include "GhostWindow.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace rmw::barapp
{
namespace
{

constexpr const wchar_t* kClassName = L"RicingManagerWindows.Ghost";

} // namespace

GhostWindow::GhostWindow()
{
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &DefWindowProcW;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = kClassName;
    RegisterClassExW(&windowClass); // fails harmlessly when it already exists
    m_window = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT, kClassName,
        L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (m_window == nullptr)
    {
        log::error("bar: no window for what is dragged ({})", GetLastError());
    }
}

GhostWindow::~GhostWindow()
{
    if (m_window != nullptr)
    {
        DestroyWindow(static_cast<HWND>(m_window));
    }
}

void GhostWindow::draw(int width, int height, double radius, const domain::Color& ground, double opacity,
                       const providers::IconPixels& picture)
{
    width = std::max(width, 1);
    height = std::max(height, 1);
    m_margin = std::clamp(std::min(width, height) / 3, 6, 18);
    m_frame.resize(static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1,
                   {.margin = m_margin, .radius = radius, .opacity = opacity, .shadow = 0.4});
    const auto drawn = m_frame.drawn();
    std::ranges::fill(drawn, slint::Rgb8Pixel{ground.r, ground.g, ground.b});
    const int left = (width - picture.width) / 2;
    const int top = (height - picture.height) / 2;
    for (int y = std::max(0, -top); y < std::min(picture.height, height - top) && !picture.empty(); ++y)
    {
        for (int x = std::max(0, -left); x < std::min(picture.width, width - left); ++x)
        {
            const std::size_t from =
                ((static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width)) +
                 static_cast<std::size_t>(x)) *
                4;
            const unsigned alpha = picture.rgba[from + 3];
            auto& to = drawn[(static_cast<std::size_t>(top + y) * static_cast<std::size_t>(width)) +
                             static_cast<std::size_t>(left + x)];
            const auto over = [alpha](std::uint8_t above, std::uint8_t below) {
                return static_cast<std::uint8_t>(((above * alpha) + (below * (255U - alpha)) + 127U) / 255U);
            };
            to = {over(picture.rgba[from], to.r), over(picture.rgba[from + 1], to.g),
                  over(picture.rgba[from + 2], to.b)};
        }
    }
    m_pixels.assign(std::size_t{m_frame.outerWidth()} * m_frame.outerHeight(), 0);
    m_frame.composeAll(m_pixels);
    m_drawn = false; // with its next place
}

void GhostWindow::put(std::int32_t left, std::int32_t top)
{
    const auto hwnd = static_cast<HWND>(m_window);
    if (hwnd == nullptr || m_pixels.empty())
    {
        return;
    }
    POINT position{left - m_margin, top - m_margin};
    if (!m_drawn)
    {
        const auto width = static_cast<LONG>(m_frame.outerWidth());
        const auto height = static_cast<LONG>(m_frame.outerHeight());
        BITMAPINFO bitmap{};
        bitmap.bmiHeader.biSize = sizeof(bitmap.bmiHeader);
        bitmap.bmiHeader.biWidth = width;
        bitmap.bmiHeader.biHeight = -height; // top-down
        bitmap.bmiHeader.biPlanes = 1;
        bitmap.bmiHeader.biBitCount = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        HDC dc = CreateCompatibleDC(nullptr);
        void* bits = nullptr;
        HBITMAP section = CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (dc != nullptr && section != nullptr)
        {
            std::memcpy(bits, m_pixels.data(), m_pixels.size() * sizeof(std::uint32_t));
            HGDIOBJ old = SelectObject(dc, section);
            SIZE extent{width, height};
            POINT origin{0, 0};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
            UpdateLayeredWindow(hwnd, nullptr, &position, &extent, dc, &origin, 0, &blend, ULW_ALPHA);
            SelectObject(dc, old);
            m_drawn = true;
        }
        if (section != nullptr)
        {
            DeleteObject(section);
        }
        if (dc != nullptr)
        {
            DeleteDC(dc);
        }
    }
    SetWindowPos(hwnd, HWND_TOPMOST, position.x, position.y, 0, 0,
                 SWP_NOSIZE | SWP_NOACTIVATE | (m_shown ? 0U : SWP_SHOWWINDOW));
    m_shown = true;
}

void GhostWindow::moveTo(std::int32_t x, std::int32_t y)
{
    put(x - (static_cast<std::int32_t>(m_frame.outerWidth()) / 2) + m_margin,
        y - (static_cast<std::int32_t>(m_frame.outerHeight()) / 2) + m_margin);
}

void GhostWindow::cover(const bar::Rect& rect)
{
    put(rect.left, rect.top);
}

void GhostWindow::hide()
{
    if (m_shown && m_window != nullptr)
    {
        ShowWindow(static_cast<HWND>(m_window), SW_HIDE);
    }
    m_shown = false;
}

} // namespace rmw::barapp
