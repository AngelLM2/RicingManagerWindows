#pragma once

#include "rmw/domain/Color.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

// What the pointers are painted with. Everything is drawn in a grid of 32 x 32 units, by how far each point
// is from it: smooth at any size.
namespace rmw::domain::cursor
{

struct Point
{
    double x = 0.0;
    double y = 0.0;
};

inline constexpr double kPi = std::numbers::pi;

// Not std::hypot, which minds overflows no point of a pointer comes near: Windows' takes ten times as long,
// and a set of pointers asks for tens of millions (a look took a second longer to apply).
[[nodiscard]] inline double lengthOf(double x, double y)
{
    return std::sqrt((x * x) + (y * y));
}

[[nodiscard]] inline double distanceTo(Point p, Point center)
{
    return lengthOf(p.x - center.x, p.y - center.y);
}

// Squared: of many, only the nearest one's root is taken.
[[nodiscard]] inline double segmentDistanceSquared(Point p, Point a, Point b)
{
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double length = (dx * dx) + (dy * dy);
    const double along =
        length > 0.0 ? std::clamp((((p.x - a.x) * dx) + ((p.y - a.y) * dy)) / length, 0.0, 1.0) : 0.0;
    const double x = p.x - a.x - (along * dx);
    const double y = p.y - a.y - (along * dy);
    return (x * x) + (y * y);
}

[[nodiscard]] inline double segmentDistance(Point p, Point a, Point b)
{
    return std::sqrt(segmentDistanceSquared(p, a, b));
}

using Path = std::vector<Point>;

// Less than 0 inside.
[[nodiscard]] inline double polygonDistance(Point p, std::span<const Point> points)
{
    double nearest = 1e18;
    bool inside = false;
    for (std::size_t i = 0, j = points.size() - 1; i < points.size(); j = i++)
    {
        const Point& a = points[j];
        const Point& b = points[i];
        nearest = std::min(nearest, segmentDistanceSquared(p, a, b));
        if ((a.y > p.y) != (b.y > p.y) && p.x < (((a.x - b.x) * (p.y - b.y)) / (a.y - b.y)) + b.x)
        {
            inside = !inside;
        }
    }
    return inside ? -std::sqrt(nearest) : std::sqrt(nearest);
}

// To a line through all its points, open at the ends.
[[nodiscard]] inline double lineDistance(Point p, std::span<const Point> points)
{
    double nearest = 1e18;
    for (std::size_t i = 1; i < points.size(); ++i)
    {
        nearest = std::min(nearest, segmentDistanceSquared(p, points[i - 1], points[i]));
    }
    return std::sqrt(nearest);
}

inline void arc(Path& path, Point center, double radius, double from, double to, int steps = 10)
{
    for (int i = 0; i <= steps; ++i)
    {
        const double at = from + ((to - from) * i / steps);
        path.push_back({center.x + (radius * std::cos(at)), center.y + (radius * std::sin(at))});
    }
}

inline void curve(Path& path, Point b, Point c, Point d, int steps = 12)
{
    const Point a = path.back();
    for (int i = 1; i <= steps; ++i)
    {
        const double t = static_cast<double>(i) / steps;
        const double u = 1.0 - t;
        const auto mix = [&](double p, double q, double r, double s) {
            return (u * u * u * p) + (3 * u * u * t * q) + (3 * u * t * t * r) + (t * t * t * s);
        };
        path.push_back({mix(a.x, b.x, c.x, d.x), mix(a.y, b.y, c.y, d.y)});
    }
}

[[nodiscard]] inline Point turned(Point p, double degrees, Point around)
{
    const double angle = degrees * kPi / 180.0;
    const double x = p.x - around.x;
    const double y = p.y - around.y;
    return {around.x + (x * std::cos(angle)) - (y * std::sin(angle)),
            around.y + (x * std::sin(angle)) + (y * std::cos(angle))};
}

[[nodiscard]] inline Path turned(Path path, double degrees, Point around = {16, 16})
{
    for (Point& p : path)
    {
        p = turned(p, degrees, around);
    }
    return path;
}

[[nodiscard]] inline Path moved(Path path, double scale, Point from, Point to)
{
    for (Point& p : path)
    {
        p = {to.x + ((p.x - from.x) * scale), to.y + ((p.y - from.y) * scale)};
    }
    return path;
}

// Star of `points` tips around `center`, the first one at `degrees` (0: up).
[[nodiscard]] inline Path star(Point center, double outer, double inner, int points, double degrees)
{
    Path path;
    for (int i = 0; i < points * 2; ++i)
    {
        const double at = ((degrees - 90.0) / 180.0 * kPi) + (kPi * i / points);
        const double radius = i % 2 == 0 ? outer : inner;
        path.push_back({center.x + (radius * std::cos(at)), center.y + (radius * std::sin(at))});
    }
    return path;
}

[[nodiscard]] inline Color mixed(const Color& from, const Color& to, double share)
{
    const auto channel = [share](std::uint8_t a, std::uint8_t b) {
        return static_cast<std::uint8_t>(std::lround(a + ((b - a) * std::clamp(share, 0.0, 1.0))));
    };
    return {channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b), channel(from.a, to.a)};
}

[[nodiscard]] inline Color faded(Color color, double alpha)
{
    color.a = static_cast<std::uint8_t>(std::lround(color.a * std::clamp(alpha, 0.0, 1.0)));
    return color;
}

inline constexpr Color kWhite{255, 255, 255, 255};
inline constexpr Color kBlack{0, 0, 0, 255};

class Painter
{
public:
    // `hard`: no shades between two colors (pixels one can count).
    Painter(int side, bool hard)
        : m_side(side)
        , m_unit(32.0 / side)
        , m_hard(hard)
        , m_pixels(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * 4)
    {
    }

    // `colorAt`: the color of each point.
    template <class ColorAt, class Distance>
    void shade(ColorAt colorAt, Distance distance)
    {
        for (int y = 0; y < m_side; ++y)
        {
            for (int x = 0; x < m_side; ++x)
            {
                const Point at{(x + 0.5) * m_unit, (y + 0.5) * m_unit};
                const double away = distance(at) / m_unit;
                const double cover = m_hard ? (away <= 0.0 ? 1.0 : 0.0) : std::clamp(0.5 - away, 0.0, 1.0);
                if (cover > 0.0)
                {
                    put(x, y, colorAt(at), cover);
                }
            }
        }
    }

    template <class Distance>
    void paint(const Color& color, Distance distance)
    {
        shade([&](Point) { return color; }, distance);
    }

    // Light around it (and in it, when `distance` is to its edge): it fades over `reach` units.
    template <class Distance>
    void glow(const Color& color, Distance distance, double reach, double strength)
    {
        for (int y = 0; y < m_side; ++y)
        {
            for (int x = 0; x < m_side; ++x)
            {
                const double away =
                    std::max(0.0, distance(Point{(x + 0.5) * m_unit, (y + 0.5) * m_unit})) / reach;
                const double cover = strength * std::exp(-away * away * 2.2);
                if (cover > 0.012)
                {
                    put(x, y, color, cover);
                }
            }
        }
    }

    // One cell of a picture drawn in cells of `cell` pixels.
    void cell(int x, int y, int cell, const Color& color)
    {
        for (int dy = 0; dy < cell; ++dy)
        {
            for (int dx = 0; dx < cell; ++dx)
            {
                put((x * cell) + dx, (y * cell) + dy, color, 1.0);
            }
        }
    }

    [[nodiscard]] std::vector<std::uint8_t> take() { return std::move(m_pixels); }
    [[nodiscard]] int side() const noexcept { return m_side; }
    [[nodiscard]] bool hard() const noexcept { return m_hard; }

private:
    void put(int x, int y, const Color& color, double cover)
    {
        if (x < 0 || y < 0 || x >= m_side || y >= m_side)
        {
            return;
        }
        std::uint8_t* const to = &m_pixels[((static_cast<std::size_t>(y) * static_cast<std::size_t>(m_side)) +
                                            static_cast<std::size_t>(x)) *
                                           4];
        const double above = cover * color.a / 255.0;
        const double below = to[3] / 255.0;
        const double alpha = above + (below * (1.0 - above));
        if (alpha <= 0.0)
        {
            return;
        }
        const auto mix = [&](std::uint8_t over, std::uint8_t under) {
            return static_cast<std::uint8_t>(
                std::lround(((over * above) + (under * below * (1.0 - above))) / alpha));
        };
        to[0] = mix(color.r, to[0]);
        to[1] = mix(color.g, to[1]);
        to[2] = mix(color.b, to[2]);
        to[3] = static_cast<std::uint8_t>(std::lround(alpha * 255.0));
    }

    int m_side;
    double m_unit;
    bool m_hard;
    std::vector<std::uint8_t> m_pixels;
};

} // namespace rmw::domain::cursor
