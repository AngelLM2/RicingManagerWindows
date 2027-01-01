#pragma once

#include "BuiltUi.hpp"
#include "Panel.hpp"

#include "rmw/bar/Geometry.hpp"
#include "rmw/domain/Rice.hpp"

#include <slint-interpreter.h>
#include <slint-platform.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace rmw::barapp
{

// Where a menu shows, and how.
struct MenuPlace
{
    bar::Rect rect;     // the panel, physical pixels (its shadow falls outside)
    double scale = 1.0; // the monitor's
    domain::BarPosition from = domain::BarPosition::Bottom; // the edge its bar is on: it comes out of there
    double radius = 14.0;                                   // logical pixels
    double opacity = 1.0;
};

// The window of what opens from the bar: Ricing Manager's Start menu (M11), the tray's panel, the menus of a
// right click and the tips. Slint draws it at twice its size below 175% (its text and pictures come out
// smooth, as the bar's), in one opaque pass; its round corners, its shadow and the way it fades in are ours
// (Panel.hpp).
//
// A menu, unlike the bar, takes the focus (to type a search) and goes away with it, with Esc, or when a mouse
// button goes down anywhere else. A tip takes nothing: the mouse goes through it.
class MenuWindow final : public slint::platform::WindowAdapter
{
public:
    enum class Kind : std::uint8_t
    {
        Menu,
        Tip,
        Card, // something said in a corner: it is pressed like a menu, and takes no focus from anybody
    };

    explicit MenuWindow(Kind kind);
    ~MenuWindow() override;
    MenuWindow(const MenuWindow&) = delete;
    MenuWindow& operator=(const MenuWindow&) = delete;
    MenuWindow(MenuWindow&&) = delete;
    MenuWindow& operator=(MenuWindow&&) = delete;

    // WindowAdapter
    slint::platform::AbstractRenderer& renderer() override { return m_renderer; }
    slint::PhysicalSize size() override;
    void set_visible(bool visible) override;
    void request_redraw() override;

    // Shows it, in front; a menu takes the focus. `bar`: the bar it opens from (HWND), which stays out, if it
    // hides by itself, for as long as the menu is open.
    void showAt(const MenuPlace& place, void* bar = nullptr);
    // It is open and what it shows changed size.
    void moveTo(const bar::Rect& rect);
    // Before its size is asked: rows of a list are made only when something walks through them (the mouse
    // does; a menu whose rows nobody had seen was as high as its edges).
    void settle();
    // `giveBack`: the focus goes to who had it (not when the click that closes the menu gives it to another).
    void hide(bool giveBack = true);
    // Draws a frame of that size unseen: the first open is then as quick as the others.
    void warmUp(const MenuPlace& place);
    // Closed for a while: its drawing (7 MB for Start) is given back to Windows. The next open makes it
    // again.
    void letGo();
    // That happened since it was last asked: Slint has to be told that nothing of what it painted is there.
    [[nodiscard]] bool wasLetGo() noexcept { return std::exchange(m_letGo, false); }
    [[nodiscard]] bool shown() const noexcept { return m_shown; }
    [[nodiscard]] void* hwnd() const noexcept { return m_window; }

    // A mouse button went down on a bar, at that point of the screen: every menu that is not there closes.
    // (Anywhere else, the menus hear it themselves.)
    static void pressed(std::int32_t x, std::int32_t y);
    // A menu is open, and that window (HWND) is not one: no tip for what is there.
    [[nodiscard]] static bool openAwayFrom(const void* window) noexcept;
    // The panel of the menu that covers that part of the screen (the one that reaches highest, of several).
    [[nodiscard]] static std::optional<bar::Rect> panelOver(const bar::Rect& part) noexcept;
    // Called when a menu opens, changes its size or closes: what stands behind them moves out of the way.
    static void setOnChange(std::function<void()> changed);
    // The button that is down now (or just went up) closed it: that click, on the button that opens it, means
    // "close".
    [[nodiscard]] bool closedByThisClick() const noexcept;

    // What is pressed on the screen that is ours (a bar, a widget, another menu) leaves it open: it is about
    // them.
    void setStaysOverOurs(bool stays) noexcept { m_staysOverOurs = stays; }
    // The same, for as long as this says so: a menu of one of its rows is open.
    void setStaysWhile(std::function<bool()> stays) { m_staysWhile = std::move(stays); }
    // The bar it opened from was made again: that one stays out now.
    void attachTo(void* bar);

    // Called when it hides, by itself or not: the menu resets its search.
    void setOnHidden(std::function<void()> hidden) { m_onHidden = std::move(hidden); }

private:
    struct Access;

    std::intptr_t handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam);
    void resize(const MenuPlace& place);
    void draw();
    void present();
    void frame();
    void wantFrame();
    void releaseTarget() noexcept;
    void takeFocus();
    void mouseLeft();
    static void listen(bool on); // mouse buttons anywhere

    void key(std::uintptr_t virtualKey, bool down);
    [[nodiscard]] slint::LogicalPosition logical(std::int32_t x, std::int32_t y) const;
    [[nodiscard]] double eased() const noexcept;

    Kind m_kind;
    void* m_window = nullptr; // HWND
    slint::platform::SoftwareRenderer m_renderer{
        slint::platform::SoftwareRenderer::RepaintBufferType::ReusedBuffer};
    PanelFrame m_panel;
    PanelShape m_shape;
    std::function<void()> m_onHidden;
    MenuPlace m_place;
    std::uint32_t m_factor = 1;
    void* m_bar = nullptr;    // HWND: held while open
    void* m_before = nullptr; // HWND: who had the focus
    bool m_staysOverOurs = false;
    std::function<bool()> m_staysWhile;
    [[nodiscard]] bool staysOverOurs() const { return m_staysOverOurs || (m_staysWhile && m_staysWhile()); }
    bool m_shown = false;    // open, or opening
    bool m_onScreen = false; // ... or still fading out
    bool m_drawPending = false;
    bool m_whole = true; // the next frame is worked out whole, shadow and all
    bool m_letGo = false;
    bool m_leavePending = false; // Slint still has to hear that the mouse went
    bool m_trackingMouse = false;
    double m_seen = 0.0;                           // 0 gone .. 1 there
    std::chrono::steady_clock::time_point m_moved; // the last step of that
    std::uint64_t m_closedBy = 0;                  // the press that closed it
    char16_t m_highSurrogate = 0;                  // the first half of a character typed in two WM_CHARs

    void* m_dc = nullptr;     // HDC
    void* m_bitmap = nullptr; // HBITMAP
    void* m_old = nullptr;    // HGDIOBJ
    void* m_bits = nullptr;
};

// A component in a MenuWindow, prepared and not shown.
struct Menu
{
    Ui instance;
    MenuWindow* window = nullptr; // the instance's
};

// The panel of that name (BuiltUi.hpp), opaque to its corners. Nothing, and the reason in the log, when that
// fails.
[[nodiscard]] Menu makeMenu(std::string_view screen, MenuWindow::Kind kind = MenuWindow::Kind::Menu);
// The same around a panel made by `made`.
[[nodiscard]] Menu makeMenu(const std::function<Ui()>& made, MenuWindow::Kind kind = MenuWindow::Kind::Menu);

// While a menu is being made, the window Slint asks the platform for is its (BarApp::createAdapter).
[[nodiscard]] bool menuWantsWindow() noexcept;
[[nodiscard]] std::unique_ptr<slint::platform::WindowAdapter> makeMenuWindow();

// A length property of a panel ("want-width"), in physical pixels.
[[nodiscard]] std::int32_t pixelsOf(const BuiltUi& instance, const char* property, double scale);

} // namespace rmw::barapp
