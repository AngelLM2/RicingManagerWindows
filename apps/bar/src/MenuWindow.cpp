#include "MenuWindow.hpp"

#include "BarWindow.hpp"
#include "SlintPlatform.hpp"
#include "Tooltip.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace rmw::barapp
{
namespace
{

constexpr const wchar_t* kMenuClass = L"RicingManagerWindows.Start";
constexpr const wchar_t* kTipClass = L"RicingManagerWindows.Tip";
constexpr double kOpenMs = 170.0;
constexpr double kCloseMs = 110.0;
constexpr double kRise = 14.0;       // logical pixels it comes from the bar's side
constexpr double kMenuShadow = 22.0; // logical pixels around it
constexpr double kTipShadow = 10.0;
constexpr WORD kMaskKey = 0xE8; // unassigned: pressing it changes nothing anywhere (WinKeyHook.cpp)

// UI thread only.
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
bool g_wantsWindow = false; // the platform's next window is a menu's
MenuWindow::Kind g_wantedKind = MenuWindow::Kind::Menu;
MenuWindow* g_created = nullptr;
std::vector<MenuWindow*> g_open; // the menus on the screen, the last opened last
std::uint64_t g_press = 0;       // how many times a button went down while we looked
std::function<void()> g_changed; // one opened, closed or changed its size
// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)

bool animationsWanted() noexcept
{
    BOOL enabled = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) == FALSE || enabled != FALSE;
}

bool contains(const bar::Rect& rect, std::int32_t x, std::int32_t y) noexcept
{
    return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
}

// UTF-8 of one UTF-32 character.
slint::SharedString textOf(char32_t c)
{
    std::string out;
    const auto code = static_cast<std::uint32_t>(c);
    if (code < 0x80)
    {
        out += static_cast<char>(code);
    }
    else if (code < 0x800)
    {
        out += static_cast<char>(0xC0U | (code >> 6U));
        out += static_cast<char>(0x80U | (code & 0x3FU));
    }
    else if (code < 0x10000)
    {
        out += static_cast<char>(0xE0U | (code >> 12U));
        out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
        out += static_cast<char>(0x80U | (code & 0x3FU));
    }
    else
    {
        out += static_cast<char>(0xF0U | (code >> 18U));
        out += static_cast<char>(0x80U | ((code >> 12U) & 0x3FU));
        out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
        out += static_cast<char>(0x80U | (code & 0x3FU));
    }
    return {std::string_view(out)};
}

slint::SharedString textOf(std::u8string_view code)
{
    return {std::string_view(reinterpret_cast<const char*>(code.data()), code.size())};
}

// The keys Slint knows by name (the rest come as characters, from WM_CHAR).
std::optional<slint::SharedString> namedKey(std::uintptr_t virtualKey)
{
    namespace keys = slint::platform::key_codes;
    switch (virtualKey)
    {
    case VK_BACK:
        return textOf(keys::Backspace);
    case VK_TAB:
        return GetKeyState(VK_SHIFT) < 0 ? textOf(keys::Backtab) : textOf(keys::Tab);
    case VK_RETURN:
        return textOf(keys::Return);
    case VK_ESCAPE:
        return textOf(keys::Escape);
    case VK_DELETE:
        return textOf(keys::Delete);
    case VK_SHIFT:
        return textOf(keys::Shift);
    case VK_CONTROL:
        return textOf(keys::Control);
    case VK_MENU:
        return textOf(keys::Alt);
    case VK_UP:
        return textOf(keys::UpArrow);
    case VK_DOWN:
        return textOf(keys::DownArrow);
    case VK_LEFT:
        return textOf(keys::LeftArrow);
    case VK_RIGHT:
        return textOf(keys::RightArrow);
    case VK_HOME:
        return textOf(keys::Home);
    case VK_END:
        return textOf(keys::End);
    default:
        return std::nullopt;
    }
}

} // namespace

struct MenuWindow::Access
{
    static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const auto* create =
                reinterpret_cast<const CREATESTRUCTW*>(lParam); // NOLINT(performance-no-int-to-ptr)
            auto* creating = static_cast<MenuWindow*>(create->lpCreateParams);
            creating->m_window = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(creating));
        }
        auto* self = reinterpret_cast<MenuWindow*>( // NOLINT(performance-no-int-to-ptr)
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
            log::error("menu message {}: {}", message, e.what());
            return 0;
        }
    }

    static bool isOurs(HWND window)
    {
        DWORD process = 0;
        return window != nullptr && GetWindowThreadProcessId(window, &process) != 0 &&
               process == GetCurrentProcessId();
    }

    // A button went down at that point (screen): the menus that are not there close.
    static void closeOutside(std::int32_t x, std::int32_t y, bool onBar)
    {
        ++g_press;
        const auto open = g_open; // each one leaves the list as it closes
        const bool ours = isOurs(WindowFromPoint({x, y}));
        for (MenuWindow* menu : open)
        {
            if (!contains(menu->m_place.rect, x, y) && !(ours && menu->staysOverOurs()))
            {
                menu->m_closedBy = g_press;
                menu->hide(onBar); // a bar never takes the focus; another window does, by itself
            }
        }
    }
};

MenuWindow::MenuWindow(Kind kind)
    : m_kind(kind)
{
    const bool tip = kind == Kind::Tip;
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &Access::proc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = tip ? kTipClass : kMenuClass;
    RegisterClassExW(&windowClass); // fails harmlessly when it already exists
    // Off Alt+Tab and the taskbar, above other windows. A menu takes the focus (the search); a tip lets even
    // the mouse through.
    const DWORD style =
        WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | (tip ? WS_EX_NOACTIVATE | WS_EX_TRANSPARENT : 0UL);
    CreateWindowExW(style, windowClass.lpszClassName, tip ? L"Tip" : L"Start", WS_POPUP, 0, 0, 0, 0, nullptr,
                    nullptr, GetModuleHandleW(nullptr), this);
    if (m_window == nullptr)
    {
        log::error("menu: CreateWindowEx failed ({})", GetLastError());
    }
}

MenuWindow::~MenuWindow()
{
    if (std::erase(g_open, this) > 0)
    {
        BarWindow::hold(m_bar, false);
        if (g_open.empty())
        {
            listen(false);
        }
    }
    if (auto* loop = Win32Platform::current())
    {
        loop->cancelFrame(this);
    }
    releaseTarget();
    if (m_window != nullptr)
    {
        SetWindowLongPtrW(static_cast<HWND>(m_window), GWLP_USERDATA, 0);
        DestroyWindow(static_cast<HWND>(m_window));
    }
}

slint::PhysicalSize MenuWindow::size()
{
    // What Slint draws: the panel's pixels, supersampled.
    return slint::PhysicalSize({static_cast<std::uint32_t>(m_place.rect.width()) * m_factor,
                                static_cast<std::uint32_t>(m_place.rect.height()) * m_factor});
}

void MenuWindow::set_visible(bool /*visible*/)
{
    // Shown and hidden by showAt() and hide(): Slint's show() at creation only prepares it.
}

void MenuWindow::request_redraw()
{
    m_drawPending = true;
    if (m_onScreen)
    {
        wantFrame();
    }
}

void MenuWindow::wantFrame()
{
    if (auto* loop = Win32Platform::current())
    {
        loop->nextFrame(this, [this] { frame(); });
    }
}

double MenuWindow::eased() const noexcept
{
    const double rest = 1.0 - m_seen;
    return m_shown ? 1.0 - (rest * rest * rest) : m_seen;
}

void MenuWindow::resize(const MenuPlace& place)
{
    const auto pixels = [&](double length) {
        return static_cast<std::int32_t>(std::lround(length * place.scale));
    };
    PanelShape shape;
    shape.margin = pixels(m_kind == Kind::Tip ? kTipShadow : kMenuShadow);
    shape.radius = place.radius * place.scale;
    shape.opacity = place.opacity;
    shape.shadow = m_kind == Kind::Tip ? 0.30 : 0.42;
    const std::uint32_t factor = place.scale < 1.75 ? 2 : 1; // from 175% on, the pixels are small enough
    const bool sameSize = !m_panel.empty() && place.rect.width() == m_place.rect.width() &&
                          place.rect.height() == m_place.rect.height() && factor == m_factor &&
                          shape == m_shape && m_dc != nullptr;
    const bool sameScale = place.scale == m_place.scale && factor == m_factor;
    m_place = place;
    if (sameSize)
    {
        return;
    }
    m_factor = factor;
    m_shape = shape;
    m_whole = true;
    m_panel.resize(static_cast<std::uint32_t>(place.rect.width()),
                   static_cast<std::uint32_t>(place.rect.height()), factor, shape);
    releaseTarget();
    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize = sizeof(bitmap.bmiHeader);
    bitmap.bmiHeader.biWidth = static_cast<LONG>(m_panel.outerWidth());
    bitmap.bmiHeader.biHeight = -static_cast<LONG>(m_panel.outerHeight()); // top-down
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    bitmap.bmiHeader.biCompression = BI_RGB;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP section = CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, &m_bits, nullptr, 0);
    if (dc == nullptr || section == nullptr)
    {
        log::error("menu: cannot create a {}x{} surface", m_panel.outerWidth(), m_panel.outerHeight());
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
    if (!sameScale)
    {
        window().dispatch_scale_factor_change_event(static_cast<float>(place.scale * factor));
    }
    window().dispatch_resize_event(
        slint::LogicalSize({static_cast<float>(place.rect.width() / place.scale),
                            static_cast<float>(place.rect.height() / place.scale)}));
}

void MenuWindow::settle()
{
    window().dispatch_pointer_move_event(slint::LogicalPosition({0.0F, 0.0F}));
    window().dispatch_pointer_exit_event();
}

void MenuWindow::releaseTarget() noexcept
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

void MenuWindow::draw()
{
    m_drawPending = false;
    if (m_bits == nullptr || m_panel.empty())
    {
        return;
    }
    // Only what changed since the last time is drawn again (ReusedBuffer): a button under the mouse costs a
    // button, not the menu.
    const auto region = m_renderer.render(m_panel.drawn(), m_panel.stride());
    const auto origin = region.bounding_box_origin();
    const auto extent = region.bounding_box_size();
    const std::span out(static_cast<std::uint32_t*>(m_bits),
                        std::size_t{m_panel.outerWidth()} * m_panel.outerHeight());
    if (std::exchange(m_whole, false) || origin.x < 0 || origin.y < 0)
    {
        m_panel.composeAll(out);
        return;
    }
    m_panel.compose(out, {static_cast<std::uint32_t>(origin.x), static_cast<std::uint32_t>(origin.y),
                          extent.width, extent.height});
}

void MenuWindow::present()
{
    const auto hwnd = static_cast<HWND>(m_window);
    const double there = eased();
    const auto away = static_cast<LONG>(
        std::lround((m_shown && m_kind == Kind::Menu ? 1.0 - there : 0.0) * kRise * m_place.scale));
    POINT position{m_place.rect.left - m_shape.margin, m_place.rect.top - m_shape.margin};
    switch (m_place.from)
    {
    case domain::BarPosition::Bottom:
        position.y += away;
        break;
    case domain::BarPosition::Top:
        position.y -= away;
        break;
    case domain::BarPosition::Left:
        position.x -= away;
        break;
    case domain::BarPosition::Right:
        position.x += away;
        break;
    }
    const auto alpha = static_cast<BYTE>(std::lround(std::clamp(there, 0.0, 1.0) * 255.0));
    BLENDFUNCTION blend{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
    SIZE extent{static_cast<LONG>(m_panel.outerWidth()), static_cast<LONG>(m_panel.outerHeight())};
    POINT origin{0, 0};
    UpdateLayeredWindow(hwnd, nullptr, &position, &extent, static_cast<HDC>(m_dc), &origin, 0, &blend,
                        ULW_ALPHA);
}

void MenuWindow::frame()
{
    if (!m_onScreen)
    {
        return;
    }
    const auto now = std::chrono::steady_clock::now();
    const double passed = std::chrono::duration<double, std::milli>(now - m_moved).count();
    m_moved = now;
    const double target = m_shown ? 1.0 : 0.0;
    const bool moving = m_seen != target;
    if (moving)
    {
        m_seen = m_shown ? std::min(1.0, m_seen + (passed / kOpenMs))
                         : std::max(0.0, m_seen - (passed / kCloseMs));
    }
    if (!m_shown && m_seen <= 0.0)
    {
        m_onScreen = false;
        ShowWindow(static_cast<HWND>(m_window), SW_HIDE);
        mouseLeft();
        return;
    }
    const bool redraw = m_drawPending || window().has_active_animations();
    if (redraw)
    {
        draw();
    }
    if (redraw || moving)
    {
        present();
    }
    if (m_seen != target || m_drawPending || window().has_active_animations())
    {
        wantFrame();
    }
}

void MenuWindow::showAt(const MenuPlace& place, void* bar)
{
    const auto hwnd = static_cast<HWND>(m_window);
    if (hwnd == nullptr || place.rect.empty())
    {
        return;
    }
    mouseLeft();
    resize(place);
    const bool wasOpen = m_shown;
    m_shown = true;
    m_moved = std::chrono::steady_clock::now();
    if (!animationsWanted())
    {
        m_seen = 1.0;
    }
    draw(); // before it shows: no frame of the last time it was open
    m_onScreen = true;
    present();
    if (!wasOpen && m_kind == Kind::Menu)
    {
        Tooltip::instance().hide(); // the tip of what was clicked went over the menu's last row
        m_before = GetForegroundWindow();
        m_bar = bar;
        BarWindow::hold(m_bar, true);
        g_open.push_back(this);
        listen(true);
    }
    if (m_kind == Kind::Menu && g_changed)
    {
        g_changed();
    }
    SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | (m_kind == Kind::Tip ? SWP_NOACTIVATE : 0U));
    if (m_kind == Kind::Menu)
    {
        takeFocus();
    }
    wantFrame();
}

std::optional<bar::Rect> MenuWindow::panelOver(const bar::Rect& part) noexcept
{
    std::optional<bar::Rect> over;
    for (const MenuWindow* menu : g_open)
    {
        const bar::Rect& panel = menu->m_place.rect;
        if (panel.left < part.right && part.left < panel.right && panel.top < part.bottom &&
            part.top < panel.bottom && (!over || panel.top < over->top))
        {
            over = panel;
        }
    }
    return over;
}

void MenuWindow::setOnChange(std::function<void()> changed)
{
    g_changed = std::move(changed);
}

bool MenuWindow::openAwayFrom(const void* window) noexcept
{
    return !g_open.empty() &&
           std::ranges::none_of(g_open, [&](const MenuWindow* menu) { return menu->m_window == window; });
}

void MenuWindow::attachTo(void* bar)
{
    if (m_shown && bar != m_bar)
    {
        BarWindow::hold(m_bar, false); // nothing when it is gone
        m_bar = bar;
        BarWindow::hold(m_bar, true);
    }
}

void MenuWindow::moveTo(const bar::Rect& rect)
{
    if (!m_shown || rect.empty() || rect == m_place.rect)
    {
        return;
    }
    MenuPlace place = m_place;
    place.rect = rect;
    resize(place);
    draw();
    present();
    wantFrame();
    if (m_kind == Kind::Menu && g_changed)
    {
        g_changed();
    }
}

void MenuWindow::takeFocus()
{
    const auto hwnd = static_cast<HWND>(m_window);
    // This process just had the input (a click on its bar, or the keys the Win key hook sent), so Windows
    // lets it. When it does not all the same (an app that locks the foreground), a key of ours counts as
    // input.
    if (SetForegroundWindow(hwnd) == FALSE || GetForegroundWindow() != hwnd)
    {
        std::array<INPUT, 2> keys{};
        keys[0].type = INPUT_KEYBOARD;
        keys[0].ki.wVk = kMaskKey;
        keys[1] = keys[0];
        keys[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(static_cast<UINT>(keys.size()), keys.data(), sizeof(INPUT));
        SetForegroundWindow(hwnd);
        if (GetForegroundWindow() != hwnd)
        {
            log::warn("menu: Windows did not give it the focus; a click elsewhere closes it");
        }
    }
    SetFocus(hwnd);
    window().dispatch_window_active_changed_event(true);
}

void MenuWindow::warmUp(const MenuPlace& place)
{
    // A first frame drawn unseen: fonts, glyphs and layout are ready before the first open.
    if (place.rect.empty() || m_window == nullptr || m_shown)
    {
        return;
    }
    resize(place);
    draw();
}

void MenuWindow::letGo()
{
    if (m_shown || m_onScreen || m_panel.empty())
    {
        return;
    }
    m_panel = PanelFrame();
    releaseTarget();
    m_letGo = true;
}

void MenuWindow::hide(bool giveBack)
{
    if (!m_shown)
    {
        return;
    }
    m_shown = false;
    m_moved = std::chrono::steady_clock::now();
    if (m_kind == Kind::Menu)
    {
        std::erase(g_open, this);
        if (g_open.empty())
        {
            listen(false);
        }
        if (g_changed)
        {
            g_changed();
        }
        BarWindow::hold(m_bar, false);
        m_bar = nullptr;
        // The focus goes back at once, not when the last of it has faded.
        const auto before = static_cast<HWND>(m_before);
        m_before = nullptr;
        if (giveBack && GetForegroundWindow() == static_cast<HWND>(m_window) && IsWindow(before) != FALSE &&
            IsWindowVisible(before) != FALSE && IsIconic(before) == FALSE)
        {
            SetForegroundWindow(before);
        }
        window().dispatch_window_active_changed_event(false);
    }
    m_trackingMouse = false;
    m_leavePending = true;
    if (!animationsWanted())
    {
        m_seen = 0.0;
        m_onScreen = false;
        ShowWindow(static_cast<HWND>(m_window), SW_HIDE);
    }
    else
    {
        wantFrame();
    }
    if (m_onHidden)
    {
        m_onHidden();
    }
}

void MenuWindow::mouseLeft()
{
    // Nothing stays lit for the next time. Not from hide(): it often runs inside a click Slint is still
    // handing out.
    if (std::exchange(m_leavePending, false))
    {
        window().dispatch_pointer_exit_event();
    }
}

void MenuWindow::pressed(std::int32_t x, std::int32_t y)
{
    Access::closeOutside(x, y, true);
}

bool MenuWindow::closedByThisClick() const noexcept
{
    return m_closedBy != 0 && m_closedBy == g_press;
}

void MenuWindow::listen(bool on)
{
    // Raw input, not a hook: Windows tells us of every button after the fact, and a busy bar never holds the
    // mouse back.
    RAWINPUTDEVICE mouse{};
    mouse.usUsagePage = 0x01; // generic desktop
    mouse.usUsage = 0x02;     // mouse
    mouse.dwFlags = on ? RIDEV_INPUTSINK : RIDEV_REMOVE;
    mouse.hwndTarget = on ? static_cast<HWND>(m_window) : nullptr;
    if (RegisterRawInputDevices(&mouse, 1, sizeof(mouse)) == FALSE)
    {
        log::warn("menu: cannot hear the mouse ({}); it closes with the focus only", GetLastError());
    }
}

void MenuWindow::rawInput(std::intptr_t input)
{
    RAWINPUT raw{};
    UINT size = sizeof(raw);
    if (GetRawInputData(reinterpret_cast<HRAWINPUT>(input), // NOLINT(performance-no-int-to-ptr)
                        RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1) ||
        raw.header.dwType != RIM_TYPEMOUSE)
    {
        return;
    }
    constexpr USHORT kDown = RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN |
                             RI_MOUSE_MIDDLE_BUTTON_DOWN | RI_MOUSE_BUTTON_4_DOWN | RI_MOUSE_BUTTON_5_DOWN;
    if ((raw.data.mouse.usButtonFlags & kDown) == 0)
    {
        return;
    }
    POINT at{};
    GetCursorPos(&at);
    if (BarWindow::isBar(WindowFromPoint(at)))
    {
        return; // the bar tells us itself (pressed()): once for each press
    }
    Access::closeOutside(at.x, at.y, false);
}

slint::LogicalPosition MenuWindow::logical(std::int32_t x, std::int32_t y) const
{
    return slint::LogicalPosition({static_cast<float>((x - m_shape.margin) / m_place.scale),
                                   static_cast<float>((y - m_shape.margin) / m_place.scale)});
}

void MenuWindow::key(std::uintptr_t virtualKey, bool down)
{
    std::optional<slint::SharedString> text = namedKey(virtualKey);
    // Ctrl+letter (select all, copy, paste): the letter, with Control held (WM_CHAR gives a control code).
    if (!text && GetKeyState(VK_CONTROL) < 0 && virtualKey >= 'A' && virtualKey <= 'Z')
    {
        text = textOf(static_cast<char32_t>(virtualKey - 'A' + 'a'));
    }
    if (!text)
    {
        return;
    }
    if (down)
    {
        window().dispatch_key_press_event(*text);
    }
    else
    {
        window().dispatch_key_release_event(*text);
    }
}

std::intptr_t MenuWindow::handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam)
{
    const auto hwnd = static_cast<HWND>(m_window);
    const auto pointer = [&](std::intptr_t value) {
        return logical(GET_X_LPARAM(value), GET_Y_LPARAM(value));
    };
    if (!m_shown && ((message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) ||
                     (message >= WM_KEYFIRST && message <= WM_KEYLAST)))
    {
        return 0; // fading out: it takes nothing anymore
    }
    switch (message)
    {
    case WM_INPUT:
        rawInput(lParam);
        break; // DefWindowProc lets go of it
    case WM_NCHITTEST:
        return m_shown && contains(m_place.rect, GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)) ? HTCLIENT
                                                                                             : HTTRANSPARENT;
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && m_kind == Kind::Menu &&
            // Another menu of ours took it for a moment, and gives it back.
            !(staysOverOurs() &&
              Access::isOurs(reinterpret_cast<HWND>(lParam)))) // NOLINT(performance-no-int-to-ptr)
        {
            hide(false); // Alt+Tab, another window: like Windows' own Start
        }
        return 0;
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        key(wParam, true);
        return 0;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        key(wParam, false);
        return 0;
    case WM_CHAR: {
        const auto unit = static_cast<char16_t>(wParam);
        if (unit >= 0xD800 && unit <= 0xDBFF)
        {
            m_highSurrogate = unit;
            return 0;
        }
        char32_t c = unit;
        if (unit >= 0xDC00 && unit <= 0xDFFF && m_highSurrogate != 0)
        {
            c = 0x10000 + ((static_cast<char32_t>(m_highSurrogate) - 0xD800) << 10U) + (unit - 0xDC00);
        }
        m_highSurrogate = 0;
        if (c < 0x20 || c == 0x7F)
        {
            return 0; // Backspace, Enter, Esc, Ctrl+letters: came as keys
        }
        window().dispatch_key_press_event(textOf(c));
        window().dispatch_key_release_event(textOf(c));
        return 0;
    }
    case WM_MOUSEMOVE:
        if (!m_trackingMouse)
        {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            m_trackingMouse = TrackMouseEvent(&track) != FALSE;
        }
        window().dispatch_pointer_move_event(pointer(lParam));
        return 0;
    case WM_MOUSELEAVE:
        m_trackingMouse = false;
        window().dispatch_pointer_exit_event();
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        SetCapture(hwnd);
        window().dispatch_pointer_press_event(
            pointer(lParam), message == WM_LBUTTONDOWN   ? slint::PointerEventButton::Left
                             : message == WM_RBUTTONDOWN ? slint::PointerEventButton::Right
                                                         : slint::PointerEventButton::Middle);
        return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
        ReleaseCapture();
        window().dispatch_pointer_release_event(
            pointer(lParam), message == WM_LBUTTONUP   ? slint::PointerEventButton::Left
                             : message == WM_RBUTTONUP ? slint::PointerEventButton::Right
                                                       : slint::PointerEventButton::Middle);
        return 0;
    case WM_MOUSEWHEEL: {
        POINT at{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(hwnd, &at);
        const float notches = static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA;
        window().dispatch_pointer_scroll_event(logical(at.x, at.y), 0.0F, notches * 60.0F);
        return 0;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

Menu makeMenu(const std::string& source, std::string_view what, MenuWindow::Kind kind)
{
    slint::interpreter::ComponentCompiler compiler;
    auto definition = compiler.build_from_source(source, "menu.slint");
    if (!definition)
    {
        for (const auto& diagnostic : compiler.diagnostics())
        {
            log::error("{}: line {}: {}", what, diagnostic.line, std::string_view(diagnostic.message));
        }
        return {};
    }
    Menu menu;
    g_wantsWindow = true;
    g_wantedKind = kind;
    g_created = nullptr;
    menu.instance = definition->create();
    g_wantsWindow = false;
    menu.window = std::exchange(g_created, nullptr);
    if (menu.window == nullptr)
    {
        log::error("{}: no window", what);
        return {};
    }
    return menu;
}

bool menuWantsWindow() noexcept
{
    return g_wantsWindow;
}

std::unique_ptr<slint::platform::WindowAdapter> makeMenuWindow()
{
    auto window = std::make_unique<MenuWindow>(g_wantedKind);
    g_created = window.get();
    return window;
}

std::int32_t pixelsOf(const slint::interpreter::ComponentInstance& instance, const char* property,
                      double scale)
{
    const auto length = instance.get_property(property);
    return static_cast<std::int32_t>(std::lround((length ? length->to_number().value_or(0.0) : 0.0) * scale));
}

} // namespace rmw::barapp
