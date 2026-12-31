#pragma once

#include "Panel.hpp"

#include "rmw/bar/Geometry.hpp"
#include "rmw/domain/Color.hpp"
#include "rmw/providers/Windows.hpp"

#include <cstdint>
#include <vector>

namespace rmw::barapp
{

// What goes with the mouse, or shows a place, while something is dragged: a rounded card over everything,
// which the mouse goes through. Drawn once; moving it costs nothing.
class GhostWindow
{
public:
    GhostWindow();
    ~GhostWindow();
    GhostWindow(const GhostWindow&) = delete;
    GhostWindow& operator=(const GhostWindow&) = delete;
    GhostWindow(GhostWindow&&) = delete;
    GhostWindow& operator=(GhostWindow&&) = delete;

    // A card of `width` x `height` physical pixels in `ground`, with `picture` in its middle.
    void draw(int width, int height, double radius, const domain::Color& ground, double opacity,
              const providers::IconPixels& picture = {});
    // Its middle there (physical pixels).
    void moveTo(std::int32_t x, std::int32_t y);
    // Over that part of the screen, whose size it was drawn in.
    void cover(const bar::Rect& rect);
    void hide();
    [[nodiscard]] bool shown() const noexcept { return m_shown; }

private:
    void put(std::int32_t left, std::int32_t top);

    void* m_window = nullptr; // HWND
    PanelFrame m_frame;
    int m_margin = 0;
    std::vector<std::uint32_t> m_pixels;
    bool m_drawn = false;
    bool m_shown = false;
};

} // namespace rmw::barapp
