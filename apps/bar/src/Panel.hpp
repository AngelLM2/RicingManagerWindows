#pragma once

#include <slint-platform.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// What floats on the screen (menus, tips, the desktop's widgets, the island): a rounded panel Slint draws
// opaque, in one pass, whose corners and shadow are worked out here. No Windows: the tests and
// tools/preview draw it anywhere.
namespace rmw::barapp
{

struct PanelShape
{
    std::int32_t margin = 0; // physical pixels around the panel: where its shadow falls
    double radius = 0.0;     // physical pixels
    double opacity = 1.0;    // of the panel, 0..1
    double shadow = 0.0;     // how dark the shadow is, 0..1

    friend bool operator==(const PanelShape&, const PanelShape&) = default;
};

// How much of the pixel at `x`, `y` a rounded rectangle of `width` x `height` covers, 0..1.
[[nodiscard]] double roundedCover(double x, double y, double width, double height, double radius) noexcept;

class PanelFrame
{
public:
    // `width` x `height`: the panel's pixels on the screen; Slint draws `factor` times that in each
    // direction.
    void resize(std::uint32_t width, std::uint32_t height, std::uint32_t factor, const PanelShape& shape);

    // Nothing to draw for a while, and it was composed: what it is drawn on goes back, and is there again
    // after wake(). Whoever draws only what changed cannot use this.
    void rest() noexcept { std::vector<slint::Rgb8Pixel>().swap(m_drawn); }
    void wake() { m_drawn.resize(std::size_t{m_width} * m_factor * m_height * m_factor); }
    // Where Slint draws: factor * width pixels a row.
    [[nodiscard]] std::span<slint::Rgb8Pixel> drawn() noexcept { return m_drawn; }
    [[nodiscard]] std::size_t stride() const noexcept { return std::size_t{m_width} * m_factor; }

    // The window's size: the panel and the margin around it.
    [[nodiscard]] std::uint32_t outerWidth() const noexcept { return m_width + (2 * m_margin); }
    [[nodiscard]] std::uint32_t outerHeight() const noexcept { return m_height + (2 * m_margin); }
    [[nodiscard]] std::uint32_t factor() const noexcept { return m_factor; }
    [[nodiscard]] bool empty() const noexcept { return m_drawn.empty(); }

    // The part of the frame to work out again, in drawn pixels (what Slint says it painted).
    struct Region
    {
        std::uint32_t x = 0;
        std::uint32_t y = 0;
        std::uint32_t width = 0;
        std::uint32_t height = 0;
    };
    // Writes the panel's pixels (premultiplied BGRA, outerWidth() a row, the whole window's) into `out`.
    void compose(std::span<std::uint32_t> out, const Region& region) const;
    // Everything: the panel and its shadow.
    void composeAll(std::span<std::uint32_t> out) const;

private:
    [[nodiscard]] double shadowAt(std::uint32_t x, std::uint32_t y) const noexcept;

    std::uint32_t m_width = 0;
    std::uint32_t m_height = 0;
    std::uint32_t m_factor = 1;
    std::uint32_t m_margin = 0;
    PanelShape m_shape;
    std::vector<slint::Rgb8Pixel> m_drawn;
    std::vector<float> m_shadowX; // the blur of a rectangle, one axis at a time (outer pixels)
    std::vector<float> m_shadowY;
};

// A card that changes shape as it goes (the island opening): Slint draws the whole of it, and each frame
// shows a rounded part of that, with a shadow of its own.
class CropFrame
{
public:
    struct Shape
    {
        double left = 0.0; // physical pixels of the whole; fractions show
        double top = 0.0;
        double width = 0.0;
        double height = 0.0;
        double radius = 0.0;
        double shadow = 0.0; // how dark, 0..1
        double spread = 0.0; // how far it falls, pixels
        double ears =
            0.0; // cut out of the edge over it: how round it runs into that; 0: round at the top too
        double edge = 0.0; // where that edge is, in what it is composed on

        friend bool operator==(const Shape&, const Shape&) = default;
    };

    void resize(std::uint32_t width, std::uint32_t height, std::uint32_t factor);
    [[nodiscard]] std::span<slint::Rgb8Pixel> drawn() noexcept { return m_drawn; }
    [[nodiscard]] std::size_t stride() const noexcept { return std::size_t{m_width} * m_factor; }
    // Slint painted that part of it (drawn pixels).
    void painted(const PanelFrame::Region& region);
    // Into a window of `width` x `height` (premultiplied BGRA, all of it), where the whole starts at `atX`,
    // `atY`.
    void compose(std::span<std::uint32_t> out, std::uint32_t width, std::uint32_t height, std::int32_t atX,
                 std::int32_t atY, const Shape& shape) const;

private:
    std::uint32_t m_width = 0;
    std::uint32_t m_height = 0;
    std::uint32_t m_factor = 1;
    std::vector<slint::Rgb8Pixel> m_drawn;
    std::vector<std::uint32_t> m_pixels; // at the screen's size
};

} // namespace rmw::barapp
