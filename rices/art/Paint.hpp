#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

// Painting by the pixel: what the painted sceneries (Scenes.cpp) are made with. Light, mist, clouds, water,
// and at the end the strokes of a brush. No Windows here: RiceArt.cpp writes what comes out, and so does
// tools/preview.
//
// Places are in heights of the sheet: x goes from 0 to its width over its height, y from 0 (above) to 1.
namespace rmw::paint
{

struct Rgb
{
    float r = 0.0F;
    float g = 0.0F;
    float b = 0.0F;
};

constexpr Rgb hex(std::uint32_t rgb) noexcept
{
    return {static_cast<float>((rgb >> 16U) & 0xFFU) / 255.0F,
            static_cast<float>((rgb >> 8U) & 0xFFU) / 255.0F, static_cast<float>(rgb & 0xFFU) / 255.0F};
}
constexpr Rgb operator*(Rgb c, float k) noexcept
{
    return {c.r * k, c.g * k, c.b * k};
}
constexpr Rgb operator+(Rgb a, Rgb b) noexcept
{
    return {a.r + b.r, a.g + b.g, a.b + b.b};
}
constexpr Rgb mix(Rgb a, Rgb b, float t) noexcept
{
    return {a.r + ((b.r - a.r) * t), a.g + ((b.g - a.g) * t), a.b + ((b.b - a.b) * t)};
}
// Light over a color: it never goes past white.
constexpr Rgb screen(Rgb c, Rgb light, float k = 1.0F) noexcept
{
    return {1.0F - ((1.0F - c.r) * (1.0F - (light.r * k))), 1.0F - ((1.0F - c.g) * (1.0F - (light.g * k))),
            1.0F - ((1.0F - c.b) * (1.0F - (light.b * k)))};
}

constexpr float clamp01(float x) noexcept
{
    return x < 0.0F ? 0.0F : x > 1.0F ? 1.0F : x;
}
constexpr float lerp(float a, float b, float t) noexcept
{
    return a + ((b - a) * t);
}
// 0 at `from`, 1 at `to` (which may be the lesser), smooth between.
constexpr float smooth(float from, float to, float x) noexcept
{
    const float t = clamp01((x - from) / (to - from));
    return t * t * (3.0F - (2.0F * t));
}

struct Tone
{
    float at = 0.0F;
    Rgb color;
};
// The color `t` along the stops, which go up.
[[nodiscard]] Rgb ramp(std::span<const Tone> tones, float t) noexcept;

// ---- chance: the same numbers every time ---------------------------------------------------------------

[[nodiscard]] float chance(std::int32_t x, std::int32_t y, std::uint32_t seed) noexcept; // 0..1
[[nodiscard]] float noise(float x, float y, std::uint32_t seed) noexcept;                // -1..1, smooth
// Noise over finer noise, about -1..1.
[[nodiscard]] float cloudy(float x, float y, int octaves, std::uint32_t seed) noexcept;
// Its folds, 0..1: crests of mountains, veins, lobes.
[[nodiscard]] float folded(float x, float y, int octaves, std::uint32_t seed) noexcept;

class Dice
{
public:
    explicit Dice(std::uint32_t seed) noexcept
        : m_state((std::uint64_t{seed} << 1U) | 1U)
    {
    }
    [[nodiscard]] float roll() noexcept; // 0..1
    [[nodiscard]] float between(float a, float b) noexcept { return a + ((b - a) * roll()); }

private:
    std::uint64_t m_state;
};

// ---- the sheet -------------------------------------------------------------------------------------------

struct At
{
    float x = 0.0F;
    float y = 0.0F;
};

class Sheet
{
public:
    Sheet(int width, int height);

    [[nodiscard]] int width() const noexcept { return m_width; }
    [[nodiscard]] int height() const noexcept { return m_height; }
    [[nodiscard]] float wide() const noexcept
    {
        return static_cast<float>(m_width) / static_cast<float>(m_height);
    }
    [[nodiscard]] float pixel() const noexcept
    {
        return 1.0F / static_cast<float>(m_height);
    } // how long one is
    [[nodiscard]] std::span<Rgb> row(int y) noexcept
    {
        return std::span(m_pixels).subspan(static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width),
                                           static_cast<std::size_t>(m_width));
    }
    [[nodiscard]] std::span<const Rgb> row(int y) const noexcept
    {
        return std::span(m_pixels).subspan(static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width),
                                           static_cast<std::size_t>(m_width));
    }
    // Between its pixels; past its edges, the edge.
    [[nodiscard]] Rgb at(float x, float y) const noexcept;

    // Every pixel of a part of it (all of it, by default), on as many threads as there are.
    using Brush = std::function<void(At at, Rgb& color)>;
    void each(const Brush& brush, float left = 0.0F, float top = 0.0F, float right = 100.0F,
              float bottom = 1.0F);

private:
    int m_width;
    int m_height;
    std::vector<Rgb> m_pixels;
};

// ---- shapes: how far a point is from each; less than 0 inside
// -----------------------------------------------

[[nodiscard]] float fromCircle(At p, At middle, float radius) noexcept;
[[nodiscard]] float fromEllipse(At p, At middle, float rx, float ry) noexcept; // near enough
[[nodiscard]] float fromBox(At p, At middle, float halfWidth, float halfHeight, float corner = 0.0F) noexcept;
// A stroke from a to b, `ra` thick (half) at one end and `rb` at the other.
[[nodiscard]] float fromStroke(At p, At a, At b, float ra, float rb) noexcept;
[[nodiscard]] float fromPolygon(At p, std::span<const At> corners) noexcept;
// How much of a pixel a shape covers, for a distance.
[[nodiscard]] constexpr float cover(float distance, float pixel) noexcept
{
    return clamp01(0.5F - (distance / pixel));
}

// ---- what is in many of them
// ---------------------------------------------------------------------------------

// Clouds like heaps of balls, lit from one side.
struct Puff
{
    float x = 0.0F;
    float y = 0.0F;
    float r = 0.0F;
};
struct CloudLook
{
    Rgb light; // where the sun is on it
    Rgb middle;
    Rgb shade;
    At sun{-0.5F, -0.8F}; // the way to the light
    float ragged = 1.0F;  // how torn its edges are
    float thin = 0.0F;    // how much of the sky shows through, 0..1
    float heavy = 0.35F;  // how much darker it is at its foot
    std::uint32_t seed = 1;
};
void paintClouds(Sheet& sheet, std::span<const Puff> puffs, const CloudLook& look);
// A heap `width` wide with its foot at `at`: large balls below, small ones above.
[[nodiscard]] std::vector<Puff> heap(At at, float width, float height, int many, std::uint32_t seed);

// Only where the sheet still is `sky`: what stands before it has none. After the brush, which would wipe them
// away.
void paintStars(Sheet& sheet, const Sheet& sky, float floor, int many, std::uint32_t seed,
                float bright = 1.0F);
// Rain falling, seen against what is behind it.
void paintRain(Sheet& sheet, int many, float slant, Rgb color, float strength, std::uint32_t seed);
// Light around a place, fading within `reach`.
void glow(Sheet& sheet, At at, float reach, Rgb color, float strength);
// A firtree standing at `foot`.
struct TreeLook
{
    Rgb dark;
    Rgb lit;
    At sun{-0.6F, -0.8F};
    float snow = 0.0F; // 0..1
    Rgb snowLit{0.92F, 0.95F, 1.0F};
    Rgb snowShade{0.45F, 0.55F, 0.78F};
};
void paintFir(Sheet& sheet, At foot, float height, const TreeLook& look, std::uint32_t seed);
// One of our cats, sitting with its back to us, `size` tall; `look` -1 left .. 1 right.
void paintCat(Sheet& sheet, At foot, float size, Rgb dark, Rgb rim, At sun, float look = 0.0F);

// What is bright spills over what is around it.
void bloom(Sheet& sheet, float from, float reach, float strength);
// The strokes of a brush `size` wide (in heights): flat patches with clear edges, as gouache leaves them.
void brushed(Sheet& sheet, float size);
// Paper grain, darker corners, and a last touch on the colors.
void finish(Sheet& sheet, float vignette, float vivid, float grain);

} // namespace rmw::paint
