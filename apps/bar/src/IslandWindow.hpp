#pragma once

#include "Panel.hpp"

#include "rmw/bar/Geometry.hpp"

#include <slint-platform.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>

namespace rmw::barapp
{

// The window of the island: over everything at the top of the screen, as large as the island gets, and clear
// (to the mouse too) wherever the island is not at the moment. It goes from one shape to the next as if on a
// spring.
class IslandWindow final : public slint::platform::WindowAdapter
{
public:
    // Logical pixels.
    struct Shape
    {
        double width = 0.0;
        double height = 0.0;
        double radius = 0.0;
        double top = 0.0;  // from the line it hangs from; less than 0: behind it
        double open = 0.0; // 0..1, for what is drawn in it
        double ears = 0.0; // cut out of the edge: how round it runs into it

        friend bool operator==(const Shape&, const Shape&) = default;
    };
    struct Events
    {
        std::function<void(double open)> opening; // on the way from a shape to another
        std::function<void(bool over)> hovered;
        std::function<void()> pressed;
        std::function<void()> context; // a right click
    };

    IslandWindow();
    ~IslandWindow() override;
    IslandWindow(const IslandWindow&) = delete;
    IslandWindow& operator=(const IslandWindow&) = delete;
    IslandWindow(IslandWindow&&) = delete;
    IslandWindow& operator=(IslandWindow&&) = delete;

    // WindowAdapter
    slint::platform::AbstractRenderer& renderer() override { return m_renderer; }
    slint::PhysicalSize size() override;
    void set_visible(bool visible) override;
    void request_redraw() override;

    void setEvents(Events events) { m_events = std::move(events); }
    // `middle`, `line`: where it hangs from, physical pixels; `width` x `height`: all of it, logical.
    void placeAt(std::int32_t middle, std::int32_t line, double scale, double width, double height);
    void shapeTo(const Shape& shape);
    // Out of sight at once (a game fills the screen), and back.
    void showUp(bool shown);
    void raise(); // over whatever came to the front
    [[nodiscard]] void* hwnd() const noexcept { return m_window; }
    // Where it is, or will be when it stops: physical pixels of the screen.
    [[nodiscard]] bar::Rect rect() const noexcept;
    [[nodiscard]] double scale() const noexcept { return m_scale; }
    [[nodiscard]] std::uint32_t factor() const noexcept { return m_factor; }
    [[nodiscard]] bool over() const noexcept { return m_over; }

private:
    struct Access;
    using Values = std::array<double, 6>; // a Shape's

    std::intptr_t handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam);
    void frame();
    void wantFrame();
    [[nodiscard]] bool step(double seconds);
    void draw();
    void present();
    void release() noexcept;
    [[nodiscard]] slint::LogicalPosition logical(std::intptr_t parameter) const;

    void* m_window = nullptr; // HWND
    slint::platform::SoftwareRenderer m_renderer{
        slint::platform::SoftwareRenderer::RepaintBufferType::ReusedBuffer};
    CropFrame m_card;
    Events m_events;
    std::int32_t m_middle = 0;
    std::int32_t m_line = 0;
    double m_scale = 1.0;
    std::uint32_t m_factor = 1;
    std::int32_t m_wide = 0; // all of it, physical pixels
    std::int32_t m_tall = 0;
    std::int32_t m_margin = 0;
    std::int32_t m_room = 0; // over it, for where it hangs

    Values m_now{};
    Values m_speed{};
    Values m_to{};
    bool m_shaped = false;
    std::chrono::steady_clock::time_point m_moved;
    bool m_moving = false;

    bool m_visible = false; // as Slint has it
    bool m_shown = false;   // on the screen
    bool m_painting = false;
    bool m_drawPending = false;
    bool m_whole = true;
    bool m_trackingMouse = false;
    bool m_over = false;
    bool m_pressed = false;

    std::uint32_t m_outerWidth = 0;
    std::uint32_t m_outerHeight = 0;
    std::uint32_t m_rows = 0; // that hold something of it, from above
    bool m_known = false;     // Windows has all of it: only what changes is given
    void* m_dc = nullptr;     // HDC
    void* m_bitmap = nullptr; // HBITMAP
    void* m_old = nullptr;    // HGDIOBJ
    void* m_bits = nullptr;
};

} // namespace rmw::barapp
