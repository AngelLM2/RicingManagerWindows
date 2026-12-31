#pragma once

#include "rmw/domain/Color.hpp"
#include "rmw/domain/Rice.hpp"

#include <cstdint>
#include <optional>
#include <span>

// What the widgets and the bar are made of: how much of the wallpaper shows through, and how light falls on
// it. Pixels only: the tests and tools/preview use it as it is.
namespace rmw::barapp
{

enum class Material : std::uint8_t
{
    Glass,   // the wallpaper through frosted glass, in the look's color
    Crystal, // clear, with bright edges and a gleam across
    Smoke,   // dark glass
    Metal,   // brushed
    Pearl,   // light, with a shimmer of pink, cream and blue
    Aero,    // glossy glass: a window's light on its upper part, and light gathered below
    Solid,   // the color alone
};

struct Finish
{
    Material material = Material::Glass;
    domain::Color tint;
    double share = 0.55;  // of the tint, over what shows through glass; crystal needs little
    double radius = 26.0; // of its corners, pixels
    double scale = 1.0;   // pixels to a logical one: how thick its edge is

    friend bool operator==(const Finish&, const Finish&) = default;
};

[[nodiscard]] constexpr bool showsThrough(Material material) noexcept
{
    return material == Material::Glass || material == Material::Crystal || material == Material::Smoke ||
           material == Material::Aero;
}

// Its color on the whole over what is behind it: what the words on it are read against.
[[nodiscard]] domain::Color groundOf(const Finish& finish, const domain::Color& behind) noexcept;

// The same with as much more of its color as it takes for `ink` to be read on it over `behind`: crystal over
// snow is no place for white words.
[[nodiscard]] Finish readable(Finish finish, const domain::Color& behind, const domain::Color& ink) noexcept;
inline constexpr double kCrystalShare = 0.12;

// `rgb`: what is behind it, three floats (0..255) for each of `width` x `height` pixels, which become what it
// looks like. `behind`: the color of that on the whole.
void lay(std::span<float> rgb, int width, int height, const Finish& finish, const domain::Color& behind);

// None: that one has no ground.
[[nodiscard]] std::optional<Material> materialOf(domain::DeskStyle style) noexcept;
[[nodiscard]] std::optional<Material> materialOf(domain::BarBackground::Kind kind) noexcept;

} // namespace rmw::barapp
