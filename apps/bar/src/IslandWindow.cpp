#include "IslandWindow.hpp"

#include "MenuWindow.hpp"
#include "SlintPlatform.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>
#include <utility>

namespace rmw::barapp
{
namespace
{

constexpr const wchar_t* kClassName = L"RicingManagerWindows.Island";
constexpr double kMargin = 28.0; // around it, for its shadow and its swing
constexpr double kRoom = 14.0;   // between the line it hangs from and the lowest it hangs
constexpr double kShade = 0.42;
constexpr double kStiffness = 340.0; // of the spring
constexpr double kDamping = 31.0;    // a hair under what would stop it dead

} // namespace

struct IslandWindow::Access
{
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<IslandWindow*>( // NOLINT(performance-no-int-to-ptr)
            GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self == nullptr)
        {
            return DefWindowProcW(hwnd, message, wParam, lParam);
        }
        try
        {
            return self->handle(message, wParam, lParam);
        }
        catch (const std::exception& e)
        {
            log::error("island: window message {}: {}", message, e.what());
            return 0;
        }
    }
};

IslandWindow::IslandWindow()
{
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &Access::proc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    RegisterClassExW(&windowClass); // fails harmlessly when it already exists
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE,
                                kClassName, L"Ricing Manager island", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (hwnd == nullptr)
    {
        log::error("island: CreateWindowEx failed ({})", GetLastError());
        return;
    }
    m_window = hwnd;
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
}

IslandWindow::~IslandWindow()
{
    m_events = {};
    if (auto* loop = Win32Platform::current())
    {
        loop->cancelFrame(this);
    }
    release();
    if (m_window != nullptr)
    {
        SetWindowLongPtrW(static_cast<HWND>(m_window), GWLP_USERDATA, 0);
        DestroyWindow(static_cast<HWND>(m_window));
    }
}

slint::PhysicalSize IslandWindow::size()
{
    return slint::PhysicalSize(
        {static_cast<std::uint32_t>(m_wide) * m_factor, static_cast<std::uint32_t>(m_tall) * m_factor});
}

void IslandWindow::set_visible(bool visible)
{
    m_visible = visible;
    if (!visible && m_window != nullptr)
    {
        ShowWindow(static_cast<HWND>(m_window), SW_HIDE);
    }
}

void IslandWindow::request_redraw()
{
    if (m_painting)
    {
        return;
    }
    m_drawPending = true;
    wantFrame();
}

void IslandWindow::wantFrame()
{
    if (!m_visible || !m_shown || m_bits == nullptr)
    {
        return;
    }
    if (auto* loop = Win32Platform::current())
    {
        loop->nextFrame(this, [this] { frame(); });
    }
}

void IslandWindow::placeAt(std::int32_t middle, std::int32_t line, double scale, double width, double height)
{
    const auto pixels = [&](double length) { return static_cast<std::int32_t>(std::lround(length * scale)); };
    const std::int32_t wide = pixels(width);
    const std::int32_t tall = pixels(height);
    const bool same = m_dc != nullptr && wide == m_wide && tall == m_tall && scale == m_scale;
    m_middle = middle;
    m_line = line;
    if (!same)
    {
        m_scale = scale;
        m_factor = scale < 1.75 ? 2 : 1; // from 175% on, the pixels are small enough
        m_wide = wide;
        m_tall = tall;
        m_margin = pixels(kMargin);
        m_room = pixels(kRoom);
        m_card.resize(static_cast<std::uint32_t>(wide), static_cast<std::uint32_t>(tall), m_factor);
        m_outerWidth = static_cast<std::uint32_t>(wide + (2 * m_margin));
        m_outerHeight = static_cast<std::uint32_t>(m_room + tall + m_margin);
        release();
        BITMAPINFO bitmap{};
        bitmap.bmiHeader.biSize = sizeof(bitmap.bmiHeader);
        bitmap.bmiHeader.biWidth = static_cast<LONG>(m_outerWidth);
        bitmap.bmiHeader.biHeight = -static_cast<LONG>(m_outerHeight); // top-down
        bitmap.bmiHeader.biPlanes = 1;
        bitmap.bmiHeader.biBitCount = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP section = CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, &m_bits, nullptr, 0);
        if (dc == nullptr || section == nullptr)
        {
            log::error("island: cannot create a {}x{} surface", m_outerWidth, m_outerHeight);
            if (section != nullptr)
            {
                DeleteObject(section);
            }
            if (dc != nullptr)
            {
                DeleteDC(dc);
            }
            m_bits = nullptr;
            return;
        }
        m_old = SelectObject(dc, section);
        m_dc = dc;
        m_bitmap = section;
        m_whole = true;
        window().dispatch_scale_factor_change_event(static_cast<float>(scale * m_factor));
        window().dispatch_resize_event(
            slint::LogicalSize({static_cast<float>(width), static_cast<float>(height)}));
    }
    m_drawPending = true;
    wantFrame();
}

void IslandWindow::release() noexcept
{
    m_known = false;
    m_rows = std::numeric_limits<std::uint32_t>::max();
    if (m_dc != nullptr)
    {
        SelectObject(static_cast<HDC>(m_dc), static_cast<HGDIOBJ>(m_old));
        DeleteDC(static_cast<HDC>(m_dc));
        m_dc = nullptr;
    }
    if (m_bitmap != nullptr)
    {
        DeleteObject(static_cast<HBITMAP>(m_bitmap));
        m_bitmap = nullptr;
    }
    m_bits = nullptr;
}

void IslandWindow::shapeTo(const Shape& shape)
{
    const Values to = {shape.width, shape.height, shape.radius, shape.top, shape.open, shape.ears};
    if (m_shaped && to == m_to)
    {
        return;
    }
    m_to = to;
    BOOL animations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
    const bool first = !std::exchange(m_shaped, true);
    if (first)
    {
        // It comes down from behind the edge.
        m_now = to;
        m_now[3] = -shape.height - 4.0;
        m_speed = {};
    }
    if (animations == FALSE || (!m_shown && !first))
    {
        m_now = m_to;
        m_speed = {};
        if (m_events.opening)
        {
            m_events.opening(m_now[4]);
        }
    }
    if (!std::exchange(m_moving, true))
    {
        m_moved = std::chrono::steady_clock::now();
    }
    wantFrame();
}

void IslandWindow::raise()
{
    if (m_window != nullptr && m_shown)
    {
        SetWindowPos(static_cast<HWND>(m_window), HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void IslandWindow::showUp(bool shown)
{
    if (m_shown == shown || m_window == nullptr)
    {
        return;
    }
    m_shown = shown;
    const auto hwnd = static_cast<HWND>(m_window);
    if (!shown)
    {
        ShowWindow(hwnd, SW_HIDE);
        return;
    }
    m_moved = std::chrono::steady_clock::now();
    m_moving = true;
    m_drawPending = true;
    wantFrame();
}

bar::Rect IslandWindow::rect() const noexcept
{
    const auto pixels = [this](double length) {
        return static_cast<std::int32_t>(std::lround(length * m_scale));
    };
    const std::int32_t half = pixels(m_to[0] / 2.0);
    const std::int32_t top = m_line + pixels(m_to[3]);
    return {m_middle - half, top, m_middle + half, top + pixels(m_to[1])};
}

bool IslandWindow::step(double seconds)
{
    constexpr double kStep = 1.0 / 240.0;
    seconds = std::min(seconds, 0.05); // the PC was busy: it goes on from where it was
    for (double left = seconds; left > 0.0; left -= kStep)
    {
        const double part = std::min(left, kStep);
        for (std::size_t i = 0; i < m_now.size(); ++i)
        {
            m_speed[i] += ((kStiffness * (m_to[i] - m_now[i])) - (kDamping * m_speed[i])) * part;
            m_now[i] += m_speed[i] * part;
        }
    }
    bool there = true;
    for (std::size_t i = 0; i < m_now.size(); ++i)
    {
        const double enough = i == 4 ? 0.002 : 0.12;
        there = there && std::abs(m_to[i] - m_now[i]) < enough && std::abs(m_speed[i]) < enough * 20.0;
    }
    if (there)
    {
        m_now = m_to;
        m_speed = {};
    }
    return !there;
}

void IslandWindow::frame()
{
    if (!m_visible || !m_shown || m_bits == nullptr)
    {
        return;
    }
    const bool moving = m_moving;
    if (moving)
    {
        const auto now = std::chrono::steady_clock::now();
        const double passed = std::chrono::duration<double>(now - std::exchange(m_moved, now)).count();
        m_moving = step(passed);
        if (m_events.opening)
        {
            m_events.opening(std::clamp(m_now[4], 0.0, 1.0));
        }
    }
    if (m_drawPending || window().has_active_animations())
    {
        draw();
        present();
    }
    else if (moving)
    {
        present();
    }
    const auto hwnd = static_cast<HWND>(m_window);
    if (IsWindowVisible(hwnd) == FALSE)
    {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    if (m_moving || m_drawPending || window().has_active_animations())
    {
        wantFrame();
    }
}

void IslandWindow::draw()
{
    m_drawPending = false;
    m_painting = true;
    const auto region = m_renderer.render(m_card.drawn(), m_card.stride());
    m_painting = false;
    const auto origin = region.bounding_box_origin();
    const auto extent = region.bounding_box_size();
    if (std::exchange(m_whole, false) || origin.x < 0 || origin.y < 0)
    {
        m_card.painted({0, 0, static_cast<std::uint32_t>(m_wide) * m_factor,
                        static_cast<std::uint32_t>(m_tall) * m_factor});
        return;
    }
    m_card.painted({static_cast<std::uint32_t>(origin.x), static_cast<std::uint32_t>(origin.y), extent.width,
                    extent.height});
}

void IslandWindow::present()
{
    CropFrame::Shape shape;
    const double wide = m_wide;
    shape.width = m_now[0] * m_scale;
    shape.left = (wide - shape.width) / 2.0;
    shape.height = std::max(0.0, m_now[1] * m_scale);
    shape.radius = std::max(0.0, m_now[2] * m_scale);
    shape.ears = std::max(0.0, m_now[5] * m_scale);
    // None for what is behind the edge; and a cut-out has one only once it opens.
    shape.shadow = kShade * std::clamp((m_now[1] + m_now[3]) / 16.0, 0.0, 1.0) *
                   (m_now[5] > 0.0 ? std::clamp(m_now[4], 0.0, 1.0) : 1.0);
    shape.spread = m_margin * 0.8;
    const auto top = static_cast<std::int32_t>(std::lround(m_now[3] * m_scale));
    // Only the rows it is on, or was on a moment ago: closed, it is a small part of its window.
    const double low = ((m_now[1] + m_now[3]) * m_scale) + (shape.spread * 1.5) + 3.0;
    const auto rows =
        static_cast<std::uint32_t>(std::clamp(std::ceil(low), 1.0, static_cast<double>(m_outerHeight)));
    const std::uint32_t touched = std::min(std::max(rows, std::exchange(m_rows, rows)), m_outerHeight);
    m_card.compose(std::span(static_cast<std::uint32_t*>(m_bits), std::size_t{m_outerWidth} * touched),
                   m_outerWidth, touched, m_margin, top, shape);
    POINT position{m_middle - (m_wide / 2) - m_margin, m_line};
    SIZE extent{static_cast<LONG>(m_outerWidth), static_cast<LONG>(m_outerHeight)};
    POINT origin{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    const RECT dirty{0, 0, extent.cx, static_cast<LONG>(touched)};
    UPDATELAYEREDWINDOWINFO info{};
    info.cbSize = sizeof(info);
    info.pptDst = &position;
    info.psize = &extent;
    info.hdcSrc = static_cast<HDC>(m_dc);
    info.pptSrc = &origin;
    info.pblend = &blend;
    info.dwFlags = ULW_ALPHA;
    info.prcDirty = m_known ? &dirty : nullptr;
    m_known = UpdateLayeredWindowIndirect(static_cast<HWND>(m_window), &info) != FALSE;
}

slint::LogicalPosition IslandWindow::logical(std::intptr_t parameter) const
{
    return slint::LogicalPosition({static_cast<float>((GET_X_LPARAM(parameter) - m_margin) / m_scale),
                                   static_cast<float>((GET_Y_LPARAM(parameter) / m_scale) - m_now[3])});
}

std::intptr_t IslandWindow::handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam)
{
    const auto hwnd = static_cast<HWND>(m_window);
    const auto hover = [this](bool over) {
        if (std::exchange(m_over, over) != over && m_events.hovered)
        {
            m_events.hovered(over);
        }
    };
    switch (message)
    {
    case WM_NCHITTEST: {
        // Its shadow is not part of it.
        POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        const double half = m_now[0] * m_scale / 2.0;
        const double top = m_line + (m_now[3] * m_scale);
        const bool inside =
            std::abs(at.x - m_middle) <= half && at.y >= top && at.y <= top + (m_now[1] * m_scale);
        return inside ? HTCLIENT : HTTRANSPARENT;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_MOUSEMOVE:
        if (!m_trackingMouse)
        {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            m_trackingMouse = TrackMouseEvent(&track) != FALSE;
        }
        hover(true);
        window().dispatch_pointer_move_event(logical(lParam));
        return 0;
    case WM_MOUSELEAVE:
        m_trackingMouse = false;
        window().dispatch_pointer_exit_event();
        hover(false);
        return 0;
    case WM_LBUTTONDOWN: {
        POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ClientToScreen(hwnd, &at);
        MenuWindow::pressed(at.x, at.y);
        m_pressed = true;
        SetCapture(hwnd);
        if (m_events.pressed)
        {
            m_events.pressed();
        }
        window().dispatch_pointer_press_event(logical(lParam), slint::PointerEventButton::Left);
        return 0;
    }
    case WM_LBUTTONUP:
        if (std::exchange(m_pressed, false))
        {
            ReleaseCapture();
            window().dispatch_pointer_release_event(logical(lParam), slint::PointerEventButton::Left);
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (std::exchange(m_pressed, false))
        {
            window().dispatch_pointer_exit_event();
        }
        return 0;
    case WM_RBUTTONUP:
        if (m_events.context)
        {
            m_events.context();
        }
        return 0;
    case WM_MOUSEWHEEL: {
        POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(hwnd, &at);
        const auto turned = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA * 60.0F;
        window().dispatch_pointer_scroll_event(logical(MAKELPARAM(at.x, at.y)), 0.0F, turned);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace rmw::barapp
