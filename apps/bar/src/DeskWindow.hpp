#pragma once

#include "Panel.hpp"
#include "Surface.hpp"

#include "rmw/bar/Geometry.hpp"

#include <slint-platform.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <vector>

namespace rmw::barapp
{

// The window of a widget of the desktop: over the wallpaper and its icons, under every other window; "show
// the desktop" (Win+D) leaves it there. It does not belong to the desktop, though that would keep it in its
// place: windows of two programs that belong to each other share one queue for the mouse and the keyboard,
// and with Explorer busy the bar, its menus and the island heard nothing either. It takes its place again
// instead (settle()). Drawn as the menus are (Panel.hpp), or, a clear one, as the bars (Surface.hpp).
// Dragged, it moves: a click is only a click while the mouse stays.
class DeskWindow final : public slint::platform::WindowAdapter
{
public:
    struct Events
    {
        // Being dragged to `rect` (physical pixels): where it goes instead (it stops at the others' lines).
        std::function<bar::Rect(const bar::Rect& rect)> moving;
        std::function<void(const bar::Rect& rect)> moved; // let go of there
        std::function<void(bool held)> held;
        std::function<void()> context; // a right click
        std::function<void()> lost;    // Windows took the window away (Explorer restarted)
    };

    DeskWindow();
    ~DeskWindow() override;
    DeskWindow(const DeskWindow&) = delete;
    DeskWindow& operator=(const DeskWindow&) = delete;
    DeskWindow(DeskWindow&&) = delete;
    DeskWindow& operator=(DeskWindow&&) = delete;

    // WindowAdapter
    slint::platform::AbstractRenderer& renderer() override { return m_renderer; }
    slint::PhysicalSize size() override;
    void set_visible(bool visible) override;
    void request_redraw() override;

    void setEvents(Events events) { m_events = std::move(events); }
    // `radius`: logical pixels; `clear`: no ground, `matte` switches what it is drawn over.
    void placeAt(const bar::Rect& rect, double scale, double radius, bool clear, Surface::Matte matte = {});
    void setLocked(bool locked) noexcept { m_locked = locked; }
    // Fades in, or out; what moves in it stands still while it is gone.
    void showUp(bool shown);
    // Right over the desktop's icons, wherever Windows has them now. Nothing when it is there already.
    void settle();
    [[nodiscard]] const bar::Rect& rect() const noexcept { return m_rect; }
    // The person has it in the hand: nobody else moves it.
    [[nodiscard]] bool inHand() const noexcept { return m_pressed; }
    [[nodiscard]] double scale() const noexcept { return m_scale; }
    // How many pixels Slint draws for a logical one.
    [[nodiscard]] double drawnScale() const noexcept { return m_scale * m_factor; }
    [[nodiscard]] void* hwnd() const noexcept { return m_window; }

private:
    struct Access;

    void create();
    std::intptr_t handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam);
    void frame();
    void wantFrame();
    void draw();
    void present();
    void release() noexcept;
    void drag(std::int32_t x, std::int32_t y); // of the screen
    [[nodiscard]] slint::LogicalPosition logical(std::intptr_t parameter) const;

    Events m_events;
    void* m_window = nullptr; // HWND
    slint::platform::SoftwareRenderer m_renderer{
        slint::platform::SoftwareRenderer::RepaintBufferType::NewBuffer};
    PanelFrame m_panel;
    Surface m_surface;
    Surface::Matte m_matte;
    PanelShape m_shape;
    bar::Rect m_rect;
    double m_scale = 1.0;
    std::uint32_t m_factor = 1;
    bool m_clear = false;
    bool m_visible = false;
    bool m_painting = false;
    bool m_drawPending = false;
    bool m_locked = false;
    bool m_trackingMouse = false;

    double m_seen = 0.0; // 0 gone .. 1 there
    double m_target = 0.0;
    std::chrono::steady_clock::time_point m_moved;

    bool m_settling = false; // the one change of its place among the windows that goes through
    bool m_pressed = false;
    bool m_dragging = false;
    std::int32_t m_pressX = 0; // of the screen
    std::int32_t m_pressY = 0;
    bar::Rect m_from; // where it was then

    std::vector<std::uint32_t> m_clearPixels;
    void* m_dc = nullptr;     // HDC
    void* m_bitmap = nullptr; // HBITMAP
    void* m_old = nullptr;    // HGDIOBJ
    void* m_bits = nullptr;
    std::uint32_t m_outerWidth = 0;
    std::uint32_t m_outerHeight = 0;
};

} // namespace rmw::barapp
