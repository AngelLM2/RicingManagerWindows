#include "Water.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace rmw::barapp
{
namespace
{

struct Point
{
    double x = 0.0;
    double y = 0.0;
};

constexpr int kSteps = 22; // of each curve
constexpr double kGrid = 24.0;

void curve(std::vector<Point>& out, Point a, Point b, Point c, Point d)
{
    for (int i = 1; i <= kSteps; ++i)
    {
        const double t = static_cast<double>(i) / kSteps;
        const double u = 1.0 - t;
        const double wa = u * u * u;
        const double wb = 3.0 * u * u * t;
        const double wc = 3.0 * u * t * t;
        const double wd = t * t * t;
        out.push_back({(wa * a.x) + (wb * b.x) + (wc * c.x) + (wd * d.x),
                       (wa * a.y) + (wb * b.y) + (wc * c.y) + (wd * d.y)});
    }
}

// Around `middle`, from one angle to another.
void arc(std::vector<Point>& out, Point middle, double radius, double from, double to)
{
    for (int i = 1; i <= kSteps; ++i)
    {
        const double angle = from + ((to - from) * i / kSteps);
        out.push_back({middle.x + (radius * std::cos(angle)), middle.y + (radius * std::sin(angle))});
    }
}

// The left half of each outline, from the top of the middle line down to its foot; the right one is its
// mirror. The same curves as icons/heart-full.svg and icons/drop-full.svg.
std::vector<Point> outlineOf(WaterVessel::Kind kind)
{
    std::vector<Point> out;
    if (kind == WaterVessel::Kind::Drop)
    {
        out.push_back({12.0, 3.5});
        curve(out, {12.0, 3.5}, {8.4, 7.7}, {6.0, 10.7}, {6.0, 13.8});
        arc(out, {12.0, 13.8}, 6.0, std::numbers::pi, std::numbers::pi / 2.0);
        return out;
    }
    constexpr Point kDip{12.0, 5.7};
    constexpr Point kSide{3.1, 9.3};
    constexpr double kLobe = 5.2;
    // The middle of the lobe: as far from both.
    const Point half{(kDip.x + kSide.x) / 2.0, (kDip.y + kSide.y) / 2.0};
    const double dx = kSide.x - kDip.x;
    const double dy = kSide.y - kDip.y;
    const double chord = std::sqrt((dx * dx) + (dy * dy));
    const double off = std::sqrt(std::max(0.0, (kLobe * kLobe) - (chord * chord / 4.0)));
    const Point middle{half.x - (dy / chord * off), half.y + (dx / chord * off)};
    const Point lobe =
        middle.y > half.y ? middle : Point{(2.0 * half.x) - middle.x, (2.0 * half.y) - middle.y};
    double from = std::atan2(kDip.y - lobe.y, kDip.x - lobe.x);
    double to = std::atan2(kSide.y - lobe.y, kSide.x - lobe.x);
    if (to > from)
    {
        to -= 2.0 * std::numbers::pi; // over the top
    }
    out.push_back(kDip);
    arc(out, lobe, kLobe, from, to);
    curve(out, kSide, {3.1, 13.3}, {6.0, 16.7}, {12.0, 20.9});
    return out;
}

double fromPiece(Point p, Point a, Point b) noexcept
{
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double long2 = (dx * dx) + (dy * dy);
    const double t =
        long2 > 0.0 ? std::clamp((((p.x - a.x) * dx) + ((p.y - a.y) * dy)) / long2, 0.0, 1.0) : 0.0;
    const double ax = p.x - (a.x + (dx * t));
    const double ay = p.y - (a.y + (dy * t));
    return (ax * ax) + (ay * ay);
}

struct Paint
{
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
    double a = 0.0; // premultiplied

    void over(const domain::Color& color, double light, double share) noexcept
    {
        const auto toned = [&](std::uint8_t c) {
            return light >= 0.0 ? c + ((255.0 - c) * light) : c * (1.0 + light);
        };
        const double rest = 1.0 - share;
        r = (r * rest) + (toned(color.r) * share);
        g = (g * rest) + (toned(color.g) * share);
        b = (b * rest) + (toned(color.b) * share);
        a = (a * rest) + share;
    }
};

} // namespace

WaterVessel::WaterVessel(Kind kind, int side)
    : m_kind(kind)
    , m_side(std::max(side, 8))
{
    const std::vector<Point> outline = outlineOf(kind);
    const double unit = kGrid / m_side;
    m_inside.assign(static_cast<std::size_t>(m_side) * static_cast<std::size_t>(m_side), -1000.0F);
    for (int y = 0; y < m_side; ++y)
    {
        const double py = (y + 0.5) * unit;
        // Where this row goes into the left half and out of it again.
        for (int x = 0; x < (m_side + 1) / 2; ++x)
        {
            const Point p{(x + 0.5) * unit, py};
            double nearest = 1e9;
            bool inside = false;
            for (std::size_t i = 0; i + 1 < outline.size(); ++i)
            {
                const Point a = outline[i];
                const Point b = outline[i + 1];
                nearest = std::min(nearest, fromPiece(p, a, b));
                // A ray to the left: odd crossings on this side mean it is between the edge and the middle.
                if ((a.y > p.y) != (b.y > p.y) && p.x > a.x + ((b.x - a.x) * (p.y - a.y) / (b.y - a.y)))
                {
                    inside = !inside;
                }
            }
            const double away = std::sqrt(nearest) / unit;
            const auto value = static_cast<float>(inside ? away : -away);
            const auto row = static_cast<std::size_t>(y) * static_cast<std::size_t>(m_side);
            m_inside[row + static_cast<std::size_t>(x)] = value;
            m_inside[row + static_cast<std::size_t>(m_side - 1 - x)] = value;
        }
    }
}

providers::IconPixels WaterVessel::with(double part, double phase, double swing, const domain::Color& water,
                                        const domain::Color& glass) const
{
    providers::IconPixels out{m_side, m_side, {}};
    out.rgba.assign(m_inside.size() * 4, 0);
    const bool heart = m_kind == Kind::Heart;
    const double top = (heart ? 4.05 : 3.5) / kGrid * m_side;
    const double foot = (heart ? 20.9 : 19.8) / kGrid * m_side;
    part = std::clamp(part, 0.0, 1.0);
    const double swell = m_side * 0.020 * std::clamp(swing, 0.0, 1.5);
    // Full it goes over the top, empty it is gone.
    const double level = foot + (m_side * 0.03) - (part * (foot - top + (m_side * 0.06)));
    const double rim = std::max(1.5, m_side * 0.016);
    std::vector<double> front(static_cast<std::size_t>(m_side));
    std::vector<double> back(static_cast<std::size_t>(m_side));
    for (int x = 0; x < m_side; ++x)
    {
        const double along = static_cast<double>(x) / m_side * 2.0 * std::numbers::pi;
        const auto at = static_cast<std::size_t>(x);
        front[at] = level + (swell * std::sin((along * 1.35) + phase)) +
                    (swell * 0.35 * std::sin((along * 3.1) - (phase * 1.4)));
        back[at] =
            level - (swell * 0.55) - (m_side * 0.012) + (swell * std::sin((along * 1.2) - phase + 2.1));
    }
    for (int y = 0; y < m_side; ++y)
    {
        const double down = (y + 0.5 - top) / (foot - top);
        for (int x = 0; x < m_side; ++x)
        {
            const std::size_t at = (static_cast<std::size_t>(y) * static_cast<std::size_t>(m_side)) +
                                   static_cast<std::size_t>(x);
            const double inside = m_inside[at];
            const double solid = std::clamp(inside + 0.5, 0.0, 1.0);
            if (solid <= 0.0)
            {
                continue;
            }
            Paint paint;
            // The glass, brighter at its edge.
            const double edge = std::clamp(1.0 - (inside / rim), 0.0, 1.0);
            paint.over(glass, 0.0, 0.11 + (0.20 * edge));
            const auto column = static_cast<std::size_t>(x);
            if (part > 0.0)
            {
                const double behind = std::clamp(y + 1.0 - back[column], 0.0, 1.0);
                paint.over(water, 0.18, 0.42 * behind);
                const double before = std::clamp(y + 1.0 - front[column], 0.0, 1.0);
                if (before > 0.0)
                {
                    // Lighter where the light comes in, deeper below; and a bright line along its surface.
                    const double under = std::clamp((y - front[column]) / (m_side * 0.018), 0.0, 1.0);
                    const double light =
                        (0.20 * (1.0 - under)) + 0.12 - (0.30 * std::clamp(down, 0.0, 1.0)) + (0.16 * edge);
                    paint.over(water, light, before);
                }
            }
            // The light on the glass, up on the left.
            const double sx = ((x + 0.5) / m_side) - (heart ? 0.300 : 0.405);
            const double sy = ((y + 0.5) / m_side) - (heart ? 0.315 : 0.520);
            const double along = (sx * 0.80) - (sy * 0.60);
            const double across = (sx * 0.60) + (sy * 0.80);
            const double spot = ((along * along) / (0.085 * 0.085)) + ((across * across) / (0.034 * 0.034));
            paint.over({255, 255, 255, 255}, 0.0, 0.38 * std::clamp((1.25 - spot) * 1.2, 0.0, 1.0));
            const double back1 = paint.a > 0.0 ? 1.0 / paint.a : 0.0;
            const auto channel = [](double value) {
                return static_cast<std::uint8_t>(std::clamp(value + 0.5, 0.0, 255.0));
            };
            out.rgba[at * 4] = channel(paint.r * back1);
            out.rgba[(at * 4) + 1] = channel(paint.g * back1);
            out.rgba[(at * 4) + 2] = channel(paint.b * back1);
            out.rgba[(at * 4) + 3] = channel(paint.a * solid * 255.0);
        }
    }
    return out;
}

} // namespace rmw::barapp
