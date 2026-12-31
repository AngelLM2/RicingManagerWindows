#pragma once

#include "rmw/domain/Color.hpp"

#include <slint.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Looking at the wallpaper through frosted glass, and choosing colors from it. No Windows: the tests and
// tools/preview use it as it is (Backdrop.hpp finds the wallpaper).
namespace rmw::barapp
{

// A picture kept small: blurred, nothing of what was lost shows.
struct SmallPicture
{
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgb;

    [[nodiscard]] bool empty() const noexcept
    {
        return width <= 0 || height <= 0 ||
               rgb.size() < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3;
    }
};

// A part of the picture, in shares of its sides.
struct GlassRect
{
    double left = 0.0;
    double top = 0.0;
    double right = 1.0;
    double bottom = 1.0;
};

class GlassPicture
{
public:
    GlassPicture() = default;
    // `spread`: how far a color runs, in pixels of the small picture. A little more colorful than it was:
    // glass that only blurs looks dirty.
    GlassPicture(const SmallPicture& picture, double spread);

    [[nodiscard]] bool empty() const noexcept { return m_width == 0; }
    // What is behind `part`, `width` x `height` pixels: smooth, with no steps between its shades.
    [[nodiscard]] slint::Image behind(const GlassRect& part, int width, int height) const;
    // The same in numbers, three (0..255) for each pixel: for what is laid over it (Material.hpp).
    [[nodiscard]] std::vector<float> through(const GlassRect& part, int width, int height) const;
    // Its color on the whole.
    [[nodiscard]] domain::Color mean(const GlassRect& part) const;

private:
    int m_width = 0;
    int m_height = 0;
    std::vector<float> m_rgb;
};

// A picture out of such numbers.
[[nodiscard]] slint::Image smoothPicture(std::span<const float> rgb, int width, int height);

// What a bar of `width` x `height` pixels with corners of `radius` leaves clear shows the glass behind it.
// All of them premultiplied, 0xAARRGGBB; `behind` is opaque.
[[nodiscard]] std::vector<std::uint32_t> overGlass(std::span<const std::uint32_t> bar,
                                                   std::span<const std::uint32_t> behind, std::size_t width,
                                                   std::size_t height, double radius);

// How bright a color looks, 0..1 (WCAG's relative luminance), and how far two are from each other.
[[nodiscard]] double luminanceOf(const domain::Color& color) noexcept;
[[nodiscard]] double contrastOf(const domain::Color& a, const domain::Color& b) noexcept;
// `share` of the way from one to the other.
[[nodiscard]] domain::Color blend(const domain::Color& from, const domain::Color& to, double share) noexcept;
// The color that is read over `ground`: a very dark or a very light shade of it.
[[nodiscard]] domain::Color inkOver(const domain::Color& ground) noexcept;

// The color, moved towards `to` only as far as it takes to stand out that much from `from`.
[[nodiscard]] domain::Color standingOut(domain::Color color, const domain::Color& from,
                                        const domain::Color& to, double contrast) noexcept;

// The colors a picture is made of, the ones that catch the eye first: at most `count`, no two alike. What the
// person chooses the bar's and the widgets' colors from.
[[nodiscard]] std::vector<domain::Color> colorsOf(const SmallPicture& picture, std::size_t count);

} // namespace rmw::barapp
