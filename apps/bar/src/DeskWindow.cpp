#include "DeskWindow.hpp"

#include "DeskCard.hpp"
#include "MenuWindow.hpp"
#include "MouseEar.hpp"
#include "SlintPlatform.hpp"

#include "rmw/bar/Desk.hpp"
#include "rmw/base/Log.hpp"

#include <windows.h>

#include <dwmapi.h>

#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <span>
#include <utility>

namespace rmw::barapp
{
namespace
{

constexpr const wchar_t* kClassName = L"RicingManagerWindows.Widget";
constexpr double kFadeMs = 260.0;
constexpr int kDragFrom = 6; // logical pixels the mouse moves before a click becomes a drag
constexpr int kPullFrom = 3; // ... and before an edge that was clicked is being pulled

// The window the desktop's icons are in: the shell's own, or one of Explorer's over it (a WorkerW, once
// something is drawn behind the icons).
HWND iconsWindow() noexcept
{
    const HWND shell = GetShellWindow();
    if (shell == nullptr || FindWindowExW(shell, nullptr, L"SHELLDLL_DefView", nullptr) != nullptr)
    {
        return shell;
    }
    HWND worker = nullptr;
    while ((worker = FindWindowExW(nullptr, worker, L"WorkerW", nullptr)) != nullptr)
    {
        if (FindWindowExW(worker, nullptr, L"SHELLDLL_DefView", nullptr) != nullptr)
        {
            return worker;
        }
    }
    return shell;
}

bool isWidget(HWND window) noexcept
{
    std::array<wchar_t, 64> name{};
    GetClassNameW(window, name.data(), static_cast<int>(name.size()));
    return lstrcmpW(name.data(), kClassName) == 0;
}

const wchar_t* cursorOf(unsigned edges) noexcept
{
    using namespace bar;
    const bool left = (edges & DeskEdgeLeft) != 0;
    const bool right = (edges & DeskEdgeRight) != 0;
    const bool top = (edges & DeskEdgeTop) != 0;
    const bool bottom = (edges & DeskEdgeBottom) != 0;
    return (left && top) || (right && bottom)   ? IDC_SIZENWSE
           : (left && bottom) || (right && top) ? IDC_SIZENESW
           : left || right                      ? IDC_SIZEWE
           : top || bottom                      ? IDC_SIZENS
                                                : IDC_ARROW;
}

// Whether Windows sends the wheel to the window under the mouse ("scroll inactive windows when I hover over
// them"). Without it, it goes to the one with the keyboard, which a widget never is.
bool wheelFollowsTheMouse() noexcept
{
    constexpr UINT kGetWheelRouting = 0x201C; // SPI_GETMOUSEWHEELROUTING
    constexpr DWORD kMousePosition = 2;       // MOUSEWHEEL_ROUTING_MOUSE_POS
    DWORD routing = kMousePosition;
    return SystemParametersInfoW(kGetWheelRouting, 0, &routing, 0) == FALSE || routing == kMousePosition;
}

} // namespace

struct DeskWindow::Access
{
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const auto* create =
                reinterpret_cast<const CREATESTRUCTW*>(lParam); // NOLINT(performance-no-int-to-ptr)
            auto* creating = static_cast<DeskWindow*>(create->lpCreateParams);
            creating->m_window = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(creating));
        }
        auto* self = reinterpret_cast<DeskWindow*>( // NOLINT(performance-no-int-to-ptr)
            GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self == nullptr)
        {
            return DefWindowProcW(hwnd, message, wParam, lParam);
        }
        if (message == WM_NCDESTROY)
        {
            // Windows took it away: not by us.
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            self->m_window = nullptr;
            if (self->m_events.lost)
            {
                self->m_events.lost();
            }
            return DefWindowProcW(hwnd, message, wParam, lParam);
        }
        try
        {
            return self->handle(message, wParam, lParam);
        }
        catch (const std::exception& e)
        {
            log::error("widget window message {}: {}", message, e.what());
            return 0;
        }
    }
};

DeskWindow::DeskWindow()
{
    create();
}

void DeskWindow::create()
{
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &Access::proc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = kClassName;
    RegisterClassExW(&windowClass); // fails harmlessly when it already exists
    CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED, kClassName, L"Mira widget",
                    WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), this);
    if (m_window == nullptr)
    {
        log::error("widget: CreateWindowEx failed ({})", GetLastError());
        return;
    }
    // A look at the desktop through the windows (the corner of the taskbar) shows it with them.
    const BOOL stays = TRUE;
    DwmSetWindowAttribute(static_cast<HWND>(m_window), DWMWA_EXCLUDED_FROM_PEEK, &stays, sizeof(stays));
}

bool DeskWindow::desktopInFront() noexcept
{
    const HWND front = GetForegroundWindow();
    return front != nullptr && (front == GetShellWindow() || front == iconsWindow());
}

bool DeskWindow::settle()
{
    const auto hwnd = static_cast<HWND>(m_window);
    const HWND icons = iconsWindow();
    if (hwnd == nullptr || icons == nullptr || IsWindowVisible(hwnd) == FALSE)
    {
        return true;
    }
    // There already: nothing that shows between it and them, but other widgets.
    constexpr int kFar = 200;
    HWND below = GetWindow(hwnd, GW_HWNDNEXT);
    for (int i = 0; i < kFar && below != nullptr && below != icons &&
                    (IsWindowVisible(below) == FALSE || isWidget(below));
         ++i)
    {
        below = GetWindow(below, GW_HWNDNEXT);
    }
    if (below == icons)
    {
        return true;
    }
    // Right after what is over the icons now. While the desktop is shown (Win+D) that is the last of the
    // windows that stay over all the others: HWND_TOP would say the same, but from a program that is not in
    // front Windows takes it for "under the one that is", and that is the desktop.
    const HWND above = GetWindow(icons, GW_HWNDPREV);
    m_settling = true;
    SetWindowPos(hwnd, above != nullptr ? above : HWND_TOP, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    m_settling = false;
    return false;
}

DeskWindow::~DeskWindow()
{
    m_events = {};
    hear(false);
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

slint::PhysicalSize DeskWindow::size()
{
    return slint::PhysicalSize({static_cast<std::uint32_t>(m_rect.width()) * m_factor,
                                static_cast<std::uint32_t>(m_rect.height()) * m_factor});
}

void DeskWindow::set_visible(bool visible)
{
    m_visible = visible;
    if (!visible && m_window != nullptr)
    {
        ShowWindow(static_cast<HWND>(m_window), SW_HIDE);
    }
}

void DeskWindow::request_redraw()
{
    if (m_painting)
    {
        return;
    }
    m_drawPending = true;
    if (m_visible && (m_seen > 0.0 || m_target > 0.0))
    {
        wantFrame();
    }
}

void DeskWindow::wantFrame()
{
    if (auto* loop = Win32Platform::current())
    {
        loop->nextFrame(this, [this] { frame(); });
    }
}

void DeskWindow::placeAt(const bar::Rect& rect, double scale, double radius, bool clear, double zoom,
                         Surface::Matte matte)
{
    if (m_window == nullptr || rect.empty())
    {
        return;
    }
    const auto pixels = [&](double length) { return static_cast<std::int32_t>(std::lround(length * scale)); };
    const std::uint32_t factor = scale < 1.75 ? 2 : 1; // from 175% on, the pixels are small enough
    PanelShape shape;
    shape.margin = clear ? 0 : pixels(kCardShadow);
    shape.radius = radius * scale;
    shape.shadow = kCardShadowDepth;
    const bool same = m_dc != nullptr && rect.width() == m_rect.width() && rect.height() == m_rect.height() &&
                      scale == m_scale && zoom == m_zoom && clear == m_clear && shape == m_shape;
    m_rect = rect;
    m_scale = scale;
    m_zoom = zoom;
    m_factor = factor;
    m_clear = clear;
    m_shape = shape;
    m_matte = std::move(matte);
    if (same)
    {
        present();
        return;
    }
    const auto width = static_cast<std::uint32_t>(rect.width());
    const auto height = static_cast<std::uint32_t>(rect.height());
    if (clear)
    {
        m_surface.resize(width, height, factor);
        m_outerWidth = width;
        m_outerHeight = height;
    }
    else
    {
        m_panel.resize(width, height, factor, shape);
        m_outerWidth = m_panel.outerWidth();
        m_outerHeight = m_panel.outerHeight();
    }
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
        log::error("widget: cannot create a {}x{} surface", m_outerWidth, m_outerHeight);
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
    window().dispatch_scale_factor_change_event(static_cast<float>(drawnScale()));
    window().dispatch_resize_event(slint::LogicalSize(
        {static_cast<float>(rect.width() / scale / zoom), static_cast<float>(rect.height() / scale / zoom)}));
    request_redraw();
}

void DeskWindow::release() noexcept
{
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

void DeskWindow::showUp(bool shown)
{
    m_target = shown ? 1.0 : 0.0;
    m_moved = std::chrono::steady_clock::now();
    BOOL animations = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) != FALSE && animations == FALSE)
    {
        m_seen = m_target;
    }
    m_drawPending = true;
    wantFrame();
}

void DeskWindow::draw()
{
    m_drawPending = false;
    if (m_bits == nullptr)
    {
        return;
    }
    const std::span out(static_cast<std::uint32_t*>(m_bits), std::size_t{m_outerWidth} * m_outerHeight);
    m_painting = true;
    if (m_clear)
    {
        m_surface.paint(
            [this](std::span<slint::Rgb8Pixel> buffer, std::size_t stride) {
                [[maybe_unused]] const auto region = m_renderer.render(buffer, stride);
            },
            true,
            [this](bool white) {
                if (m_matte)
                {
                    m_matte(white);
                }
            });
        const auto pixels = m_surface.pixels();
        // All of it feels the mouse, not only where something is drawn.
        std::ranges::transform(pixels, out.begin(),
                               [](std::uint32_t pixel) { return (pixel >> 24U) == 0 ? 0x01000000U : pixel; });
    }
    else
    {
        m_panel.wake();
        [[maybe_unused]] const auto region = m_renderer.render(m_panel.drawn(), m_panel.stride());
        m_panel.composeAll(out);
    }
    m_painting = false;
}

void DeskWindow::present()
{
    const auto hwnd = static_cast<HWND>(m_window);
    if (hwnd == nullptr || m_dc == nullptr)
    {
        return;
    }
    const double rest = 1.0 - m_seen;
    const double there = 1.0 - (rest * rest);
    POINT position{m_rect.left - m_shape.margin, m_rect.top - m_shape.margin};
    SIZE extent{static_cast<LONG>(m_outerWidth), static_cast<LONG>(m_outerHeight)};
    POINT origin{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>(std::lround(std::clamp(there, 0.0, 1.0) * 255.0)),
                        AC_SRC_ALPHA};
    UpdateLayeredWindow(hwnd, nullptr, &position, &extent, static_cast<HDC>(m_dc), &origin, 0, &blend,
                        ULW_ALPHA);
}

void DeskWindow::frame()
{
    if (!m_visible || m_window == nullptr)
    {
        return;
    }
    if (m_pulling)
    {
        pull();
    }
    const auto now = std::chrono::steady_clock::now();
    const double passed = std::chrono::duration<double, std::milli>(now - m_moved).count();
    m_moved = now;
    const bool fading = m_seen != m_target;
    if (fading)
    {
        m_seen = m_target > m_seen ? std::min(m_target, m_seen + (passed / kFadeMs))
                                   : std::max(m_target, m_seen - (passed / kFadeMs));
    }
    const auto hwnd = static_cast<HWND>(m_window);
    if (m_seen <= 0.0 && m_target <= 0.0)
    {
        ShowWindow(hwnd, SW_HIDE);
        return;
    }
    const bool redraw = m_drawPending || window().has_active_animations();
    if (redraw)
    {
        draw();
    }
    if (redraw || fading)
    {
        present();
    }
    if (IsWindowVisible(hwnd) == FALSE)
    {
        SetWindowPos(hwnd, HWND_BOTTOM, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        settle();
    }
    if (m_seen != m_target || m_drawPending || window().has_active_animations())
    {
        wantFrame();
    }
    else
    {
        // It is on the screen, and is drawn whole each time: a card that stands still needs no sheet of its
        // own.
        m_panel.rest();
        m_surface.rest();
    }
}

slint::LogicalPosition DeskWindow::logical(std::intptr_t parameter) const
{
    const double scale = m_scale * m_zoom;
    return slint::LogicalPosition({static_cast<float>((GET_X_LPARAM(parameter) - m_shape.margin) / scale),
                                   static_cast<float>((GET_Y_LPARAM(parameter) - m_shape.margin) / scale)});
}

void DeskWindow::touch(unsigned edges)
{
    if (edges == m_edges)
    {
        return;
    }
    if (m_edges == 0)
    {
        window().dispatch_pointer_exit_event(); // the edge is ours: nothing in the card is under the mouse
    }
    m_edges = edges;
    if (m_events.touched)
    {
        m_events.touched(edges);
    }
}

void DeskWindow::pulledTo(std::int32_t x, std::int32_t y)
{
    const auto least = static_cast<std::int32_t>(std::lround(kPullFrom * m_scale));
    m_pullX = x;
    m_pullY = y;
    if (!m_pulled && (std::abs(x - m_pressX) >= least || std::abs(y - m_pressY) >= least))
    {
        m_pulled = true;
        if (m_events.held)
        {
            m_events.held(true);
        }
    }
    m_pulling = m_pulled;
}

void DeskWindow::pull()
{
    m_pulling = false;
    if (m_events.stretching)
    {
        m_events.stretching(m_from, m_edges, m_pullX - m_pressX, m_pullY - m_pressY);
    }
}

void DeskWindow::hear(bool on)
{
    if (!on)
    {
        if (const std::size_t ear = std::exchange(m_ear, 0); ear != 0)
        {
            MouseEar::instance().unsubscribe(ear);
        }
        return;
    }
    if (m_ear != 0 || !m_scrolls || wheelFollowsTheMouse())
    {
        return;
    }
    m_ear = MouseEar::instance().subscribe(
        [this](const MouseNews& news) {
            POINT at{};
            if (news.wheel != 0.0F && GetCursorPos(&at) != FALSE &&
                WindowFromPoint(at) == static_cast<HWND>(m_window))
            {
                wheel(at.x, at.y, news.wheel);
            }
        },
        false);
}

void DeskWindow::wheel(std::int32_t x, std::int32_t y, float notches)
{
    if (m_pressed)
    {
        return;
    }
    POINT at{x, y};
    ScreenToClient(static_cast<HWND>(m_window), &at);
    window().dispatch_pointer_scroll_event(logical(MAKELPARAM(at.x, at.y)), 0.0F, notches * 60.0F);
}

// The button went up, or Windows took the mouse away.
void DeskWindow::letGo(bool released, std::intptr_t parameter)
{
    if (!std::exchange(m_pressed, false))
    {
        return;
    }
    const unsigned edges = m_edges;
    const bool dragged = std::exchange(m_dragging, false);
    const bool kept = std::exchange(m_keeps, false);
    const bool pulled = std::exchange(m_pulled, false);
    if (pulled && m_pulling)
    {
        pull(); // the last of it
    }
    if (released)
    {
        ReleaseCapture();
    }
    if (dragged || pulled)
    {
        if (m_events.held)
        {
            m_events.held(false);
        }
        if (dragged && m_events.moved)
        {
            m_events.moved(m_rect);
        }
        if (pulled && m_events.stretched)
        {
            m_events.stretched();
        }
        // It may have stopped before the mouse did.
        POINT at{};
        GetCursorPos(&at);
        touch(m_locked ? 0U : bar::deskEdgesAt(m_rect, at.x, at.y, m_scale));
    }
    else if (edges != 0 && !kept)
    {
        return; // an edge, clicked
    }
    else if (released)
    {
        window().dispatch_pointer_release_event(logical(parameter), slint::PointerEventButton::Left);
    }
    else
    {
        window().dispatch_pointer_exit_event();
    }
}

void DeskWindow::drag(std::int32_t x, std::int32_t y)
{
    const std::int32_t dx = x - m_pressX;
    const std::int32_t dy = y - m_pressY;
    if (!m_dragging)
    {
        const auto least = static_cast<std::int32_t>(std::lround(kDragFrom * m_scale));
        if (m_locked || (std::abs(dx) < least && std::abs(dy) < least))
        {
            return;
        }
        m_dragging = true;
        window().dispatch_pointer_exit_event(); // whatever was pressed in it is not anymore
        if (m_events.held)
        {
            m_events.held(true);
        }
    }
    bar::Rect to{m_from.left + dx, m_from.top + dy, m_from.right + dx, m_from.bottom + dy};
    if (m_events.moving)
    {
        to = m_events.moving(to);
    }
    m_rect = to;
    present();
}

std::intptr_t DeskWindow::handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam)
{
    const auto hwnd = static_cast<HWND>(m_window);
    const auto onScreen = [&] {
        POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ClientToScreen(hwnd, &at);
        return at;
    };
    switch (message)
    {
    case WM_WINDOWPOSCHANGING: {
        // Under every window, whatever Windows does with it: it shows at the bottom, and from there on
        // settle() alone moves it among them.
        auto* position = reinterpret_cast<WINDOWPOS*>(lParam); // NOLINT(performance-no-int-to-ptr)
        if (m_settling || (position->flags & SWP_NOZORDER) != 0)
        {
            return 0;
        }
        if (IsWindowVisible(hwnd) != FALSE)
        {
            position->flags |= SWP_NOZORDER;
        }
        else
        {
            position->hwndInsertAfter = HWND_BOTTOM;
        }
        return 0;
    }
    case WM_NCHITTEST: {
        const POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        const RECT card{m_rect.left, m_rect.top, m_rect.right, m_rect.bottom};
        return PtInRect(&card, at) != FALSE ? HTCLIENT : HTTRANSPARENT;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT && m_edges != 0)
        {
            SetCursor(LoadCursorW(nullptr, cursorOf(m_edges)));
            return TRUE;
        }
        break;
    case WM_MOUSEMOVE: {
        if (!m_trackingMouse)
        {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            m_trackingMouse = TrackMouseEvent(&track) != FALSE;
            hear(true);
        }
        const POINT at = onScreen();
        if (!m_pressed)
        {
            const unsigned edges = m_locked ? 0U : bar::deskEdgesAt(m_rect, at.x, at.y, m_scale);
            if (edges != m_edges)
            {
                touch(edges);
                // Windows asked for the pointer before it told us where it is.
                SetCursor(LoadCursorW(nullptr, cursorOf(edges)));
            }
        }
        else if (m_edges != 0)
        {
            pulledTo(at.x, at.y);
            wantFrame(); // however many of these come: as often as the screen is drawn
        }
        else if (!m_keeps)
        {
            drag(at.x, at.y);
        }
        if (!m_dragging && m_edges == 0)
        {
            window().dispatch_pointer_move_event(logical(lParam));
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        m_trackingMouse = false;
        hear(false);
        if (!m_pressed)
        {
            touch(0);
        }
        window().dispatch_pointer_exit_event();
        return 0;
    case WM_LBUTTONDOWN: {
        const POINT at = onScreen();
        MenuWindow::pressed(at.x, at.y);
        touch(m_locked ? 0U : bar::deskEdgesAt(m_rect, at.x, at.y, m_scale));
        if (m_edges != 0)
        {
            const auto now = static_cast<std::uint32_t>(GetMessageTime());
            const bool twice = m_edgePressed != 0 && now - m_edgePressed <= GetDoubleClickTime() &&
                               std::abs(at.x - m_pressX) <= GetSystemMetrics(SM_CXDOUBLECLK) &&
                               std::abs(at.y - m_pressY) <= GetSystemMetrics(SM_CYDOUBLECLK);
            m_edgePressed = twice ? 0 : std::max<std::uint32_t>(now, 1);
            if (twice)
            {
                if (m_events.classic)
                {
                    m_events.classic();
                }
                return 0;
            }
        }
        m_pressed = true;
        m_dragging = false;
        m_pulled = false;
        m_pulling = false;
        m_keeps = m_edges == 0 && m_events.keeps && m_events.keeps();
        m_pressX = at.x;
        m_pressY = at.y;
        m_from = m_rect;
        SetCapture(hwnd);
        if (m_edges == 0)
        {
            window().dispatch_pointer_press_event(logical(lParam), slint::PointerEventButton::Left);
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (m_pressed)
        {
            // Where the hand let go: after a quick move the button comes before the last of it is told.
            const DWORD at = GetMessagePos();
            if (m_edges != 0)
            {
                pulledTo(GET_X_LPARAM(at), GET_Y_LPARAM(at));
            }
            else if (!m_keeps)
            {
                drag(GET_X_LPARAM(at), GET_Y_LPARAM(at));
            }
        }
        letGo(true, lParam);
        return 0;
    case WM_CAPTURECHANGED:
        letGo(false, lParam);
        return 0;
    case WM_RBUTTONUP: {
        const POINT at = onScreen();
        MenuWindow::pressed(at.x, at.y);
        if (m_events.context)
        {
            m_events.context();
        }
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (m_ear == 0)
        {
            wheel(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam),
                  static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA);
        }
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

} // namespace rmw::barapp
