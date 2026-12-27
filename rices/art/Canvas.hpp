#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <variant>
#include <vector>

// What the pictures of the official rices are drawn with: flat shapes, gradients and soft shadows, on a
// sheet of 1920 x 1080 units whatever its size in pixels. No Windows here: Direct2D draws them in
// RiceArt.cpp, and anything else can (tools/preview).
namespace rmw::art
{

inline constexpr float kPi = std::numbers::pi_v<float>;
inline constexpr float kTau = 2.0F * kPi;
inline constexpr float kWide = 1920.0F;
inline constexpr float kHigh = 1080.0F;

struct Color
{
    float r = 0;
    float g = 0;
    float b = 0;
    float a = 1;
};

constexpr Color hex(std::uint32_t rgb, float alpha = 1.0F)
{
    return {static_cast<float>((rgb >> 16U) & 0xFFU) / 255.0F, static_cast<float>((rgb >> 8U) & 0xFFU) / 255.0F,
            static_cast<float>(rgb & 0xFFU) / 255.0F, alpha};
}

inline Color withAlpha(Color c, float alpha)
{
    c.a = alpha;
    return c;
}

inline Color mix(Color a, Color b, float t)
{
    return {a.r + ((b.r - a.r) * t), a.g + ((b.g - a.g) * t), a.b + ((b.b - a.b) * t), a.a + ((b.a - a.a) * t)};
}

// The color `t` (0..1) of the way along `colors`.
inline Color ramp(std::span<const Color> colors, float t)
{
    const float at = std::clamp(t, 0.0F, 1.0F) * static_cast<float>(colors.size() - 1);
    const std::size_t i = std::min(static_cast<std::size_t>(at), colors.size() - 2);
    return mix(colors[i], colors[i + 1], at - static_cast<float>(i));
}

struct Point
{
    float x = 0;
    float y = 0;
};

struct Ellipse
{
    Point center;
    float rx = 0;
    float ry = 0;
};

struct RoundRect
{
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;
    float radius = 0;
};

// Closed.
using Polygon = std::vector<Point>;
using Shape = std::variant<Ellipse, RoundRect, Polygon>;

// A gradient stop: where (0..1) and which color.
struct Stop
{
    float at = 0;
    Color color;
};

// A linear gradient (one stop: a flat color).
struct Paint
{
    Point from;
    Point to;
    std::vector<Stop> stops;
};

inline Paint flat(Color color)
{
    return {{}, {}, {{0, color}}};
}

class Canvas
{
public:
    Canvas() = default;
    virtual ~Canvas() = default;
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    Canvas(Canvas&&) = delete;
    Canvas& operator=(Canvas&&) = delete;

    virtual void fill(const Shape& shape, const Paint& paint) = 0;
    // `shape` in one color, blurred.
    virtual void shadow(const Shape& shape, float blur, Color color) = 0;
};

} // namespace rmw::art
