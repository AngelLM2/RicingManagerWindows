#include "rmw/domain/CursorArt.hpp"

#include "CursorPaint.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace rmw::domain
{
namespace
{

using namespace cursor;

// ---- painting --------------------------------------------------------------------------------------------

// What the pointers of a style are made of.
enum class Finish
{
    Plain, // a color and a line around it
    Neon,  // a lit tube around dark glass
    Candy, // one color that becomes another, with a shine
    Glass, // seen through, with a bright rim
};

// A pen over the grid with the pointer's colors.
class Pen
{
public:
    Pen(Painter& painter, const CursorColors& colors, double line, double round, Finish finish)
        : m_painter(&painter)
        , m_colors(&colors)
        , m_line(line)
        , m_round(round)
        , m_finish(finish)
    {
    }

    // Anything solid: `distance` is to the middle of the line around it, less than 0 inside.
    template <class Distance>
    void body(const Color& inside, Distance distance) const
    {
        const double half = m_line / 2.0;
        const auto shifted = [&](double by) { return [&, by](Point p) { return distance(p) + by; }; };
        // The light comes from the upper left: a thin part of it along the edges on that side.
        const auto shine = [&](double inset, double width) {
            return [&, inset, width](Point p) {
                return std::max(distance(p) + inset, -(distance({p.x - width, p.y - width}) + inset));
            };
        };
        switch (m_finish)
        {
        case Finish::Neon: {
            const auto edge = [&](Point p) { return std::abs(distance(p) + 0.4); };
            m_painter->glow(inside, edge, 3.4, 0.62);
            m_painter->paint(faded(mixed(m_colors->outline, kBlack, 0.35), 0.8), shifted(0.4));
            m_painter->glow(inside, edge, 2.0, 0.4);
            m_painter->paint(inside, [&](Point p) { return edge(p) - 0.95; });
            m_painter->paint(mixed(inside, kWhite, 0.78), [&](Point p) { return edge(p) - 0.36; });
            return;
        }
        case Finish::Candy: {
            m_painter->glow(
                kBlack, [&](Point p) { return distance({p.x - 0.5, p.y - 1.1}) - half; }, 1.7, 0.34);
            m_painter->paint(m_colors->outline, shifted(-half));
            const Color other =
                inside == m_colors->accent ? mixed(m_colors->accent, m_colors->fill, 0.7) : m_colors->accent;
            m_painter->shade([&](Point p) { return mixed(inside, other, (p.x + p.y - 11.0) / 34.0); },
                             shifted(half));
            m_painter->paint(faded(kWhite, 0.5), shine(half + 0.75, 1.0));
            return;
        }
        case Finish::Glass: {
            m_painter->glow(
                kBlack, [&](Point p) { return distance({p.x - 0.4, p.y - 1.0}) - half; }, 2.2, 0.36);
            m_painter->paint(faded(mixed(m_colors->outline, kBlack, 0.3), 0.55), shifted(-half));
            m_painter->shade(
                [&](Point p) {
                    const double down = std::clamp((p.x + p.y - 8.0) / 34.0, 0.0, 1.0);
                    return faded(mixed(mixed(inside, kWhite, 0.55), inside, down), 0.92 - (0.3 * down));
                },
                shifted(half * 0.4));
            m_painter->paint(faded(mixed(inside, kWhite, 0.86), 0.95),
                             [&](Point p) { return std::abs(distance(p) + (half * 0.4) + 0.5) - 0.5; });
            m_painter->paint(faded(kWhite, 0.62), shine(half + 1.3, 1.3));
            return;
        }
        case Finish::Plain:
            m_painter->paint(m_colors->outline, shifted(-half));
            m_painter->paint(inside, shifted(half));
            return;
        }
    }

    // A filled shape with its line around it; `round` makes its corners so.
    void shape(const Path& path, const Color& inside, double round) const
    {
        body(inside, [&](Point p) { return polygonDistance(p, path) - round; });
    }
    void shape(const Path& path, const Color& inside) const { shape(path, inside, m_round); }

    // Strokes, all their lines under all of them.
    void strokes(std::span<const std::pair<Point, Point>> lines, double width, const Color& color) const
    {
        line(color, width, [&](Point p) {
            double least = 1e18;
            for (const auto& [a, b] : lines)
            {
                least = std::min(least, segmentDistanceSquared(p, a, b));
            }
            return std::sqrt(least);
        });
    }
    void disc(Point center, double radius, const Color& color, bool lined) const
    {
        const auto away = [&](Point p) { return distanceTo(p, center) - radius; };
        if (lined)
        {
            body(color, away);
            return;
        }
        m_painter->paint(color, away);
    }
    void ring(Point center, double radius, double width, const Color& color) const
    {
        line(color, width, [&](Point p) { return std::abs(distanceTo(p, center) - radius); });
    }
    // A part of a ring, with round ends; angles in turns.
    void part(Point center, double radius, double width, double from, double sweep, const Color& color) const
    {
        Path path;
        arc(path, center, radius, from * 2.0 * kPi, (from + sweep) * 2.0 * kPi, 24);
        const auto away = [&](Point p) { return lineDistance(p, path) - (width / 2.0); };
        if (m_finish == Finish::Neon)
        {
            m_painter->glow(color, away, 2.2, 0.6);
        }
        m_painter->paint(color, away);
        if (m_finish == Finish::Neon)
        {
            m_painter->paint(mixed(color, kWhite, 0.78), [&](Point p) { return away(p) + (width * 0.32); });
        }
    }
    // Something thin: `nearest` is to its middle.
    template <class Nearest>
    void line(const Color& color, double width, Nearest nearest) const
    {
        if (m_finish == Finish::Neon)
        {
            const auto away = [&](Point p) { return nearest(p) - (width / 2.0); };
            m_painter->glow(color, away, 3.0, 0.62);
            m_painter->paint(faded(mixed(m_colors->outline, kBlack, 0.35), 0.8),
                             [&](Point p) { return away(p) - 0.7; });
            m_painter->paint(color, away);
            m_painter->paint(mixed(color, kWhite, 0.78), [&](Point p) { return nearest(p) - (width * 0.2); });
            return;
        }
        body(color, [&](Point p) { return nearest(p) - (width / 2.0) - (m_line / 2.0); });
    }

    [[nodiscard]] Finish finish() const noexcept { return m_finish; }

private:
    Painter* m_painter;
    const CursorColors* m_colors;
    double m_line;
    double m_round;
    Finish m_finish;
};

// ---- the pointers ----------------------------------------------------------------------------------------

struct Form
{
    double line;  // around everything
    double round; // corners
    double thick; // of what is drawn with strokes
    Finish finish = Finish::Plain;
};

constexpr Form formOf(CursorStyle style) noexcept
{
    switch (style)
    {
    case CursorStyle::Classic:
        return {1.6, 0.0, 2.0};
    case CursorStyle::Soft:
    case CursorStyle::Heart:
        return {1.7, 1.5, 2.8};
    case CursorStyle::Neon:
        return {1.7, 1.5, 2.4, Finish::Neon};
    case CursorStyle::Candy:
        return {1.7, 1.5, 3.0, Finish::Candy};
    case CursorStyle::Glass:
        return {1.5, 1.5, 3.0, Finish::Glass};
    case CursorStyle::Dot:
    case CursorStyle::Cat:
    case CursorStyle::Magic:
    case CursorStyle::Rocket:
        return {1.6, 1.5, 2.8};
    case CursorStyle::Sword:
        return {1.2, 0.0, 2.4}; // small pixels: a line of one of them
    case CursorStyle::Pixel:
        break;
    }
    return {2.0, 0.0, 2.8}; // two cells inside, one around
}

// A heart whose point is at the origin, looking up from it; 2 wide.
Path heart()
{
    Path path = {{0.0, 0.0}};
    curve(path, {-0.55, -0.55}, {-1.0, -0.85}, {-1.0, -1.32});
    curve(path, {-1.0, -1.76}, {-0.74, -2.0}, {-0.48, -2.0});
    curve(path, {-0.24, -2.0}, {-0.06, -1.8}, {0.0, -1.44});
    curve(path, {0.06, -1.8}, {0.24, -2.0}, {0.48, -2.0});
    curve(path, {0.74, -2.0}, {1.0, -1.76}, {1.0, -1.32});
    curve(path, {1.0, -0.85}, {0.55, -0.55}, {0.0, 0.0});
    return path;
}

Path arrow(CursorStyle style)
{
    if (style == CursorStyle::Classic)
    {
        return {{3, 2}, {3, 23}, {8.2, 18.5}, {12, 26.5}, {15.5, 25}, {11.8, 17}, {18.5, 17}};
    }
    if (style == CursorStyle::Heart)
    {
        // The point of the heart is the point of the pointer.
        return moved(turned(heart(), 135.0, {0, 0}), 9.4, {0, 0}, {4.6, 3.6});
    }
    return {{4.9, 3.9}, {4.9, 21.6}, {9.7, 17.3}, {16.9, 16.8}};
}

Path hand()
{
    // The index finger up, three folded ones, the thumb.
    Path path;
    arc(path, {12, 4.5}, 2.0, kPi, 2.0 * kPi);
    path.push_back({14, 12.6});
    arc(path, {16, 13.4}, 2.0, kPi * 1.1, kPi * 1.95);
    arc(path, {20, 14.3}, 2.0, kPi * 1.1, kPi * 1.95);
    arc(path, {24, 15.8}, 2.0, kPi * 1.1, 2.0 * kPi);
    path.push_back({26, 22});
    curve(path, {26, 27}, {23, 30}, {18, 30});
    path.push_back({15, 30});
    curve(path, {11, 30}, {9, 28}, {7, 24});
    path.push_back({4, 18.8});
    arc(path, {5.75, 17.6}, 2.0, kPi * 0.8, kPi * 1.8);
    path.push_back({10, 19});
    return path;
}

// A classic arrow and a cat's paw, cell by cell: K line, F fill, A accent.
constexpr std::array<std::string_view, 16> kPixelArrow = {
    "KK..............", "KFK.............", "KFFK............", "KFFFK...........",
    "KFFFFK..........", "KFFFFFK.........", "KFFFFFFK........", "KFFFFFFFK.......",
    "KFFFFFKKKK......", "KFFKFFK.........", "KFK.KFFK........", "KK..KFFK........",
    "K....KFFK.......", ".....KFFK.......", "......KK........", "................"};
constexpr std::array<std::string_view, 16> kPixelPaw = {
    "....KK..KK......", "...KAAKKAAK.....", "...KAAKKAAK.....", ".KKKAAKKAAKKK...",
    "KAAKKKFFKKKAAK..", "KAAKFFFFFFKAAK..", "KAAKFFFFFFKAAK..", ".KKFFAAAAFFKK...",
    "..KFAAAAAAFK....", ".KFFAAAAAAFFK...", ".KFFAAAAAAFFK...", ".KFFFAAAAFFFK...",
    ".KFFFFFFFFFFK...", "..KFFFFFFFFK....", "...KKKKKKKK.....", "................"};

void cells(Painter& painter, std::span<const std::string_view, 16> rows, const CursorColors& colors)
{
    const int cell = std::max(1, painter.side() / 16);
    for (int y = 0; y < 16; ++y)
    {
        for (int x = 0; x < 16; ++x)
        {
            const char letter = rows[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)];
            if (letter != '.')
            {
                painter.cell(x, y, cell,
                             letter == 'K'   ? colors.outline
                             : letter == 'A' ? colors.accent
                                             : colors.fill);
            }
        }
    }
}

// ---- pointers that are things ----------------------------------------------------------------------------

// Drawn along an axis: u away from the tip, v across it.
struct Axis
{
    Point tip;
    double degrees = 45.0;
    double scale = 1.0;

    [[nodiscard]] Point at(double u, double v) const
    {
        return turned(Point{tip.x + (u * scale), tip.y + (v * scale)}, degrees, tip);
    }
    [[nodiscard]] Path path(std::span<const Point> points) const
    {
        Path out;
        for (const Point& p : points)
        {
            out.push_back(at(p.x, p.y));
        }
        return out;
    }
    [[nodiscard]] Point local(Point p) const
    {
        const Point back = turned(p, -degrees, tip);
        return {(back.x - tip.x) / scale, (back.y - tip.y) / scale};
    }
};

// The other half of a shape that is the same on both sides of its axis.
Path mirrored(Path half)
{
    for (std::size_t i = half.size(); i-- > 0;)
    {
        if (half[i].y != 0.0)
        {
            half.push_back({half[i].x, -half[i].y});
        }
    }
    return half;
}

void drawSword(Painter& painter, const Pen& pen, const CursorColors& colors, const Axis& axis)
{
    const Color light = mixed(colors.fill, kWhite, 0.55);
    const Color dark = mixed(colors.fill, kBlack, 0.3);
    const Color grip = mixed(colors.accent, kBlack, 0.55);
    pen.shape(axis.path(mirrored({{23.0, 1.7}, {31.4, 1.7}})), grip, 0.0);
    for (const double u : {25.4, 27.8, 30.2})
    {
        painter.paint(mixed(grip, kWhite, 0.4), [&](Point p) {
            return segmentDistance(p, axis.at(u, -1.0), axis.at(u + 0.9, 1.0)) - 0.4;
        });
    }
    pen.disc(axis.at(33.4, 0.0), 2.5 * axis.scale, colors.accent, true);
    const Path blade = axis.path(mirrored({{0.0, 0.0}, {4.2, 2.6}, {21.4, 2.6}}));
    pen.shape(blade, colors.fill, 0.0);
    // One side of it in the light, the other in the shade, and the groove between them.
    painter.paint(light,
                  [&](Point p) { return std::max(polygonDistance(p, blade) + 0.6, axis.local(p).y + 0.55); });
    painter.paint(dark,
                  [&](Point p) { return std::max(polygonDistance(p, blade) + 0.6, 0.75 - axis.local(p).y); });
    pen.shape(
        axis.path(mirrored({{19.8, 7.4}, {22.6, 7.4}, {23.6, 5.4}, {23.6, 0.0}, {20.6, 0.0}, {20.6, 5.0}})),
        colors.accent, 0.0);
    painter.paint(mixed(colors.accent, kWhite, 0.55), [&](Point p) {
        return segmentDistance(p, axis.at(21.5, -5.6), axis.at(21.5, 5.6)) - 0.45;
    });
}

// Sand that falls; at the end it is turned over.
void drawHourglass(Painter& painter, const Pen& pen, const CursorColors& colors, double turn)
{
    constexpr double kTurning = 10.0 / 12.0; // the last two frames
    const double fallen = std::min(turn / kTurning, 1.0);
    const double angle = turn > kTurning - 0.01 ? (((turn - kTurning) * 12.0) + 1.0) * 60.0 : 0.0;
    const Point center{16, 16};
    const Path glass = turned(Path{{9.6, 6},
                                   {22.4, 6},
                                   {22.4, 10},
                                   {17.6, 16},
                                   {22.4, 22},
                                   {22.4, 26},
                                   {9.6, 26},
                                   {9.6, 22},
                                   {14.4, 16},
                                   {9.6, 10}},
                              angle);
    pen.shape(glass, mixed(colors.fill, kWhite, 0.72), 0.0);
    const Color sand = colors.accent;
    painter.paint(sand, [&](Point p) {
        const Point at = turned(p, -angle, center);
        const double inside = polygonDistance(p, glass) + 1.2;
        const double above = std::max(7.6 + (8.4 * fallen) - at.y, at.y - 16.0); // what is left over the neck
        const double below = 25.0 - (7.0 * fallen) + (std::abs(at.x - 16.0) * 0.35) - at.y;
        return std::max(inside, std::min(above, below));
    });
    if (fallen > 0.02 && fallen < 1.0)
    {
        painter.paint(sand, [&](Point p) { return segmentDistance(p, {16, 15}, {16, 25}) - 0.55; });
    }
    for (const double y : {4.4, 27.6})
    {
        const Path plate =
            turned(Path{{7.6, y - 1.5}, {24.4, y - 1.5}, {24.4, y + 1.5}, {7.6, y + 1.5}}, angle);
        pen.shape(plate, colors.accent, 0.0);
    }
}

// A cat's paw that reaches out, its cushions to be seen.
void drawPaw(Painter& painter, const Pen& pen, const CursorColors& colors, const Axis& axis)
{
    constexpr Point kPalm{9.4, 0.0};
    std::array<Point, 4> toes;
    for (std::size_t i = 0; i < toes.size(); ++i)
    {
        const double at = (180.0 + (std::array{-54.0, -18.5, 18.5, 54.0}[i])) * kPi / 180.0;
        toes[i] = {kPalm.x + (6.4 * std::cos(at)), kPalm.y + (6.4 * std::sin(at))};
    }
    pen.body(colors.fill, [&](Point p) {
        const Point at = axis.local(p);
        double least = std::min(distanceTo(at, kPalm) - 5.9, segmentDistance(at, {11, 0}, {31, 0}) - 4.5);
        for (const Point& toe : toes)
        {
            least = std::min(least, distanceTo(at, toe) - 2.85);
        }
        return least * axis.scale;
    });
    // Stripes on the arm.
    for (const double u : {19.0, 22.6, 26.2})
    {
        painter.paint(mixed(colors.fill, colors.outline, 0.32), [&](Point p) {
            const Point at = axis.local(p);
            return std::max(segmentDistance(at, {u, 1.2}, {u - 0.9, 5.0}) - 0.75, std::abs(at.y) - 3.6) *
                   axis.scale;
        });
    }
    painter.paint(colors.accent, [&](Point p) {
        const Point at = axis.local(p);
        double least = std::min({distanceTo(at, {9.4, 0}) - 2.2, distanceTo(at, {11.3, -1.9}) - 1.75,
                                 distanceTo(at, {11.3, 1.9}) - 1.75});
        for (const Point& toe : toes)
        {
            least = std::min(least, distanceTo(at, {toe.x + 0.2, toe.y * 0.97}) - 1.35);
        }
        return least * axis.scale;
    });
}

// It runs on the spot.
void drawRunningCat(Painter& painter, const Pen& pen, const CursorColors& colors, double turn)
{
    const double step = turn * 4.0 * kPi; // two strides a turn
    const double hop = std::sin(step + 0.6) * 0.8;
    const auto leg = [&](Point hip, double swing) {
        const double knee = swing * 0.9;
        const Point middle{hip.x + (3.6 * std::sin(knee)), hip.y + (3.6 * std::cos(knee))};
        const double foot = swing - (swing > 0.0 ? 0.1 : 0.75);
        return std::array{hip, middle,
                          Point{middle.x + (3.4 * std::sin(foot)), middle.y + (3.4 * std::cos(foot))}};
    };
    const std::array legs = {leg({9.0, 19.4 + hop}, 0.95 * std::sin(step)),
                             leg({11.0, 19.6 + hop}, 0.95 * std::sin(step + 0.7)),
                             leg({18.4, 19.4 + hop}, 0.95 * std::sin(step + 2.9)),
                             leg({20.2, 19.0 + hop}, 0.95 * std::sin(step + 3.6))};
    Path tail = {{7.6, 17.0 + hop}};
    curve(tail, {4.0, 16.6 + hop}, {3.6, 12.4 + std::sin(step)}, {1.9, 9.4 + (2.0 * std::sin(step))});
    const Point head{23.0, 12.6 + (hop * 0.6)};
    const Path rightEar = {
        {head.x + 0.4, head.y - 3.2}, {head.x + 3.6, head.y - 7.6}, {head.x + 4.6, head.y - 1.8}};
    const Path leftEar = {
        {head.x - 4.3, head.y - 1.4}, {head.x - 3.6, head.y - 7.4}, {head.x - 0.2, head.y - 3.6}};
    pen.body(colors.fill, [&](Point p) {
        double least = std::min({segmentDistance(p, {9.6, 17.2 + hop}, {19.4, 16.6 + hop}) - 4.0,
                                 distanceTo(p, head) - 5.0, polygonDistance(p, rightEar) - 0.5,
                                 polygonDistance(p, leftEar) - 0.5, lineDistance(p, tail) - 1.4});
        for (const auto& bones : legs)
        {
            least = std::min(least, lineDistance(p, bones) - 1.5);
        }
        return least;
    });
    painter.paint(colors.accent, [&](Point p) { return polygonDistance(p, rightEar) + 0.9; });
    const Color stripe = mixed(colors.fill, colors.outline, 0.32);
    for (const double x : {10.4, 13.4, 16.2})
    {
        painter.paint(stripe, [&](Point p) {
            return segmentDistance(p, {x, 14.4 + hop}, {x - 0.5, 17.0 + hop}) - 0.6;
        });
    }
    for (const double x : {head.x + 0.6, head.x + 3.4})
    {
        painter.paint(colors.outline, [&](Point p) { return distanceTo(p, {x, head.y + 0.2}) - 0.85; });
    }
    painter.paint(colors.accent, [&](Point p) { return distanceTo(p, {head.x + 2.3, head.y + 2.0}) - 0.75; });
}

void drawSparkle(Painter& painter, const Color& color, Point center, double size)
{
    if (size > 0.2)
    {
        painter.paint(color, [&, path = star(center, size, size * 0.24, 4, 0)](Point p) {
            return polygonDistance(p, path) - 0.12;
        });
    }
}

// A star at the end of a stick.
void drawWand(Painter& painter, const Pen& pen, const CursorColors& colors, const Axis& axis)
{
    const std::array<std::pair<Point, Point>, 1> stick = {{{axis.at(13, 0), axis.at(33.4, 0)}}};
    pen.strokes(stick, 2.7 * axis.scale, colors.accent);
    painter.paint(mixed(colors.accent, kWhite, 0.75), [&](Point p) {
        return segmentDistance(p, axis.at(30.6, 0), axis.at(33.4, 0)) - (1.35 * axis.scale);
    });
    const Path shape = star(axis.at(8.6, 0), 7.7 * axis.scale, 3.9 * axis.scale, 5, axis.degrees - 90.0);
    pen.shape(shape, colors.fill, 0.9 * axis.scale);
    const Point shine = axis.at(8.2, 0);
    painter.paint(faded(mixed(colors.fill, kWhite, 0.85), 0.9), [&](Point p) {
        return distanceTo(p, {shine.x - 1.2, shine.y - 1.2}) - (1.5 * axis.scale);
    });
}

void drawRocket(Painter& painter, const Pen& pen, const CursorColors& colors, const Axis& axis, double flame)
{
    constexpr Color kFire{255, 138, 46, 255};
    constexpr Color kHeart{255, 226, 110, 255};
    const double line = 0.8;
    painter.paint(kFire, [&, path = axis.path(mirrored({{23, 2.9}, {26, 2.6}, {24.0 + (8.4 * flame), 0.0}}))](
                             Point p) { return polygonDistance(p, path) - 0.6; });
    painter.paint(kHeart,
                  [&, path = axis.path(mirrored({{23, 1.5}, {25, 1.3}, {24.0 + (4.6 * flame), 0.0}}))](
                      Point p) { return polygonDistance(p, path) - 0.3; });
    for (const double side : {-1.0, 1.0})
    {
        const std::array fin = {Point{14.6, 3.6 * side}, Point{19.4, 8.6 * side}, Point{25.4, 9.0 * side},
                                Point{22.6, 3.0 * side}};
        pen.shape(axis.path(fin), colors.accent, 0.5 * axis.scale);
    }
    Path half = {{0.0, 0.0}};
    curve(half, {3.6, 0.7}, {8.0, 4.0}, {12.4, 4.8});
    half.push_back({19.0, 4.7});
    half.push_back({23.4, 3.1});
    const Path hull = axis.path(mirrored(half));
    pen.shape(hull, colors.fill, 0.2);
    painter.paint(colors.accent,
                  [&](Point p) { return std::max(polygonDistance(p, hull) + line, axis.local(p).x - 6.4); });
    // The side away from the light.
    painter.paint(faded(colors.outline, 0.2),
                  [&](Point p) { return std::max(polygonDistance(p, hull) + line, 1.9 - axis.local(p).y); });
    pen.disc(axis.at(12.4, 0), 2.6 * axis.scale, mixed(colors.accent, kWhite, 0.72), true);
}

// A planet, its ring, and a moon that goes around it.
void drawPlanet(Painter& painter, const Pen& pen, const CursorColors& colors, double turn)
{
    const Point center{16, 16};
    const double angle = turn * 2.0 * kPi;
    const Point moon =
        turned(Point{16 + (12.6 * std::cos(angle)), 16 + (4.6 * std::sin(angle))}, -22, center);
    const auto ring = [&](Point p) {
        const Point at = turned(p, 22, center);
        const double x = (at.x - 16) / 12.6;
        const double y = (at.y - 16) / 4.6;
        const double from = lengthOf(x, y);
        // How far, near enough, from an ellipse.
        return from < 1e-6 ? 4.6 : std::abs(from - 1.0) * from / lengthOf(x / 12.6, y / 4.6);
    };
    const auto front = [&](Point p) { return turned(p, 22, center).y >= 16.0; };
    const auto half = [&](bool before) {
        painter.paint(colors.outline, [&](Point p) { return front(p) == before ? ring(p) - 1.9 : 9.0; });
        painter.paint(colors.accent, [&](Point p) { return front(p) == before ? ring(p) - 0.95 : 9.0; });
    };
    const bool behind = std::sin(angle) < 0.0;
    half(false);
    if (behind)
    {
        pen.disc(moon, 2.5, mixed(colors.accent, kWhite, 0.7), true);
    }
    pen.disc(center, 7.6, colors.fill, true);
    for (const double y : {12.2, 18.6})
    {
        painter.paint(mixed(colors.fill, colors.outline, 0.24), [&](Point p) {
            const Point at = turned(p, 22, center);
            return std::max(distanceTo(p, center) - 6.8, std::abs(at.y - y) - 1.0);
        });
    }
    half(true);
    if (!behind)
    {
        pen.disc(moon, 2.5, mixed(colors.accent, kWhite, 0.7), true);
    }
}

// A round spot one sees through, as a finger's.
void drawDot(Painter& painter, const CursorColors& colors, double radius, bool pressed)
{
    const Point center{16, 16};
    const auto away = [&](Point p) { return distanceTo(p, center) - radius; };
    painter.glow(kBlack, [&](Point p) { return distanceTo(p, {16, 16.8}) - radius; }, 2.4, 0.32);
    painter.paint(faded(pressed ? colors.accent : colors.fill, pressed ? 0.5 : 0.62), away);
    painter.paint(faded(colors.outline, 0.6), [&](Point p) { return std::abs(away(p) - 0.2) - 0.45; });
    painter.paint(faded(mixed(colors.fill, kWhite, 0.7), 0.9),
                  [&](Point p) { return std::abs(away(p) + 0.75) - 0.5; });
    painter.paint(colors.outline, [&](Point p) { return distanceTo(p, center) - 2.7; });
    painter.paint(pressed ? colors.fill : colors.accent,
                  [&](Point p) { return distanceTo(p, center) - 1.9; });
}

// Where the pointer points, in the grid.
Point hotspotOf(CursorStyle style, CursorRole role)
{
    const bool pixel = style == CursorStyle::Pixel;
    const Point tip = pixel                                                         ? Point{0.5, 0.5}
                      : style == CursorStyle::Classic                               ? Point{3, 2}
                      : style == CursorStyle::Heart                                 ? Point{4, 3}
                      : style == CursorStyle::Sword                                 ? Point{1.5, 1.5}
                      : style == CursorStyle::Dot                                   ? Point{16, 16}
                      : style == CursorStyle::Cat                                   ? Point{4, 4}
                      : style == CursorStyle::Magic || style == CursorStyle::Rocket ? Point{3, 3}
                                                                                    : Point{3.6, 2.6};
    switch (role)
    {
    case CursorRole::Normal:
    case CursorRole::Help:
    case CursorRole::Working:
    case CursorRole::Location:
    case CursorRole::Person:
        return tip;
    case CursorRole::Handwriting:
        return {4, 28};
    case CursorRole::Alternate:
        return {16, 3};
    case CursorRole::Link:
        // The things stand up; the rest have a hand.
        return pixel                                                      ? Point{14, 6}
               : style == CursorStyle::Heart || style == CursorStyle::Dot ? tip
               : style == CursorStyle::Cat || style == CursorStyle::Magic || style == CursorStyle::Rocket
                   ? Point{16, 2.5}
                   : Point{12, 3};
    default:
        return {16, 16};
    }
}

void drawRole(Painter& painter, CursorStyle style, const CursorColors& colors, CursorRole role, double turn)
{
    const Form form = formOf(style);
    const Pen pen(painter, colors, form.line, form.round, form.finish);
    const bool pixel = style == CursorStyle::Pixel;
    const auto pointer = [&](double scale, const Color& inside) {
        if (pixel)
        {
            cells(painter, kPixelArrow, {inside, colors.outline, colors.accent});
            return;
        }
        switch (style)
        {
        case CursorStyle::Sword:
            drawSword(painter, pen, colors, {{1.2, 1.2}, 45, scale});
            return;
        case CursorStyle::Dot:
            drawDot(painter, colors, 7.4, false);
            return;
        case CursorStyle::Cat:
            drawPaw(painter, pen, colors, {{4.4, 4.4}, 45, scale});
            return;
        case CursorStyle::Magic:
            drawWand(painter, pen, colors, {{2.8, 2.8}, 45, scale});
            drawSparkle(painter, colors.accent, {21.5, 5.5}, 3.4);
            drawSparkle(painter, colors.accent, {5.0, 21.5}, 2.7);
            return;
        case CursorStyle::Rocket:
            drawRocket(painter, pen, colors, {{2.8, 2.8}, 45, scale * 1.08},
                       0.9 + (0.25 * std::sin(turn * 4.0 * kPi)));
            return;
        default:
            break;
        }
        const Path path = arrow(style);
        pen.shape(scale == 1.0 ? path : moved(path, scale, path.front(), path.front()), inside,
                  style == CursorStyle::Classic ? 0.0 : 1.35);
    };
    const auto spinner = [&](Point center, double radius, double width) {
        pen.ring(center, radius, width,
                 form.finish == Finish::Neon ? mixed(colors.fill, colors.outline, 0.6) : colors.fill);
        pen.part(center, radius, width, turn, 0.32, colors.accent);
    };
    // A double arrow along x, turned.
    const auto twoWay = [&](double degrees) {
        const Path path = style == CursorStyle::Classic || pixel || style == CursorStyle::Sword
                              ? Path{{4, 16},  {10, 10}, {10, 14}, {22, 14}, {22, 10},
                                     {28, 16}, {22, 22}, {22, 18}, {10, 18}, {10, 22}}
                              : Path{{5.5, 16},  {10.4, 11.4}, {10.4, 15}, {21.6, 15}, {21.6, 11.4},
                                     {26.5, 16}, {21.6, 20.6}, {21.6, 17}, {10.4, 17}, {10.4, 20.6}};
        pen.shape(turned(path, degrees), colors.fill, pixel ? 0.0 : form.round * 0.8);
    };
    const auto small = [&] { return pixel ? 1.0 : 0.86; };
    switch (role)
    {
    case CursorRole::Normal:
        pointer(1.0, colors.fill);
        break;
    case CursorRole::Help: {
        pointer(small(), colors.fill);
        pen.disc({24, 22}, 7.4, colors.accent, true);
        // A question mark: a hook and its dot.
        const Color ink = form.finish == Finish::Neon ? mixed(colors.accent, kWhite, 0.8) : colors.outline;
        if (pixel)
        {
            for (const auto& [x, y] : {std::pair{11, 9}, {12, 9}, {13, 10}, {12, 11}, {12, 13}})
            {
                painter.cell(x, y, 1, ink);
            }
            break;
        }
        pen.part({24, 20}, 2.3, 1.7, 0.5, 0.62, ink);
        painter.paint(ink, [](Point p) { return segmentDistance(p, {24.35, 22.2}, {24.0, 23.4}) - 0.85; });
        painter.paint(ink, [](Point p) { return distanceTo(p, {24.0, 25.9}) - 1.05; });
        break;
    }
    case CursorRole::Working:
        pointer(small(), colors.fill);
        spinner({23.5, 23.5}, 5.0, 2.6);
        break;
    case CursorRole::Busy:
        if (style == CursorStyle::Heart)
        {
            const double beat = 1.0 + (0.12 * std::sin(turn * 2.0 * kPi));
            pen.shape(moved(heart(), 10.5 * beat, {0, -0.95}, {16, 16}), colors.accent, 0.8);
            break;
        }
        if (style == CursorStyle::Sword)
        {
            drawHourglass(painter, pen, colors, turn);
            break;
        }
        if (style == CursorStyle::Cat)
        {
            drawRunningCat(painter, pen, colors, turn);
            break;
        }
        if (style == CursorStyle::Rocket)
        {
            drawPlanet(painter, pen, colors, turn);
            break;
        }
        if (style == CursorStyle::Magic)
        {
            pen.shape(star({16, 16}, 9.4 + (0.5 * std::sin(turn * 2.0 * kPi)), 4.7, 5, 72.0 * turn),
                      colors.fill, 1.0);
            for (int i = 0; i < 3; ++i)
            {
                const double at = (turn + (i / 3.0)) * 2.0 * kPi;
                drawSparkle(painter, colors.accent, {16 + (12.6 * std::cos(at)), 16 + (12.6 * std::sin(at))},
                            2.6 + (0.9 * std::sin((turn * 4.0 * kPi) + (i * 2.1))));
            }
            break;
        }
        spinner({16, 16}, 9.6, 4.2);
        break;
    case CursorRole::Precision: {
        const std::array<std::pair<Point, Point>, 4> lines = {
            {{{16, 4}, {16, 11.5}}, {{16, 20.5}, {16, 28}}, {{4, 16}, {11.5, 16}}, {{20.5, 16}, {28, 16}}}};
        pen.strokes(lines, form.thick * 0.8, colors.fill);
        pen.disc({16, 16}, 1.7, colors.accent, false);
        break;
    }
    case CursorRole::Text: {
        const std::array<std::pair<Point, Point>, 3> lines = {
            {{{16, 6}, {16, 26}}, {{12.5, 5}, {19.5, 5}}, {{12.5, 27}, {19.5, 27}}}};
        const std::span all(lines);
        // The round spot becomes a round bar.
        pen.strokes(style == CursorStyle::Dot ? all.first(1) : all, form.thick * 0.85, colors.fill);
        break;
    }
    case CursorRole::Handwriting:
        pen.shape({{4.6, 27.4}, {6.6, 21}, {22, 5.6}, {26.4, 10}, {11, 25.4}}, colors.fill, form.round * 0.6);
        pen.shape({{4.6, 27.4}, {6.6, 21}, {11, 25.4}}, colors.accent, form.round * 0.6);
        break;
    case CursorRole::Unavailable: {
        const auto sign = [](Point p) {
            return std::min(std::abs(distanceTo(p, {16, 16}) - 10.6),
                            segmentDistance(p, {8.8, 23.2}, {23.2, 8.8}));
        };
        pen.line(colors.accent, 3.2, sign);
        break;
    }
    case CursorRole::Vertical:
        twoWay(90);
        break;
    case CursorRole::Horizontal:
        twoWay(0);
        break;
    case CursorRole::Diagonal1:
        twoWay(45);
        break;
    case CursorRole::Diagonal2:
        twoWay(-45);
        break;
    case CursorRole::Move:
        pen.shape({{16, 3},  {20.6, 7.6},  {17.6, 7.6},  {17.6, 14.4}, {24.4, 14.4}, {24.4, 11.4},
                   {29, 16}, {24.4, 20.6}, {24.4, 17.6}, {17.6, 17.6}, {17.6, 24.4}, {20.6, 24.4},
                   {16, 29}, {11.4, 24.4}, {14.4, 24.4}, {14.4, 17.6}, {7.6, 17.6},  {7.6, 20.6},
                   {3, 16},  {7.6, 11.4},  {7.6, 14.4},  {14.4, 14.4}, {14.4, 7.6},  {11.4, 7.6}},
                  colors.fill, pixel ? 1.0 : form.round * 0.5);
        break;
    case CursorRole::Alternate:
        pen.shape({{16, 4}, {24, 13}, {18.6, 13}, {18.6, 27}, {13.4, 27}, {13.4, 13}, {8, 13}}, colors.fill,
                  pixel ? 0.0 : form.round * 0.7);
        break;
    case CursorRole::Link:
        if (pixel)
        {
            cells(painter, kPixelPaw, colors);
        }
        else if (style == CursorStyle::Dot)
        {
            drawDot(painter, colors, 10.6, true);
        }
        else if (style == CursorStyle::Cat)
        {
            drawPaw(painter, pen, colors, {{16, 2.6}, 90, 1.12});
        }
        else if (style == CursorStyle::Magic)
        {
            drawWand(painter, pen, colors, {{16, 2.2}, 90, 0.92});
            for (const auto& [at, size] : {std::pair{Point{5.6, 7.0}, 3.4},
                                           {{26.4, 7.6}, 3.8},
                                           {{8.4, 19.4}, 2.6},
                                           {{24.0, 20.4}, 2.8}})
            {
                drawSparkle(painter, colors.accent, at, size);
            }
        }
        else if (style == CursorStyle::Rocket)
        {
            drawRocket(painter, pen, colors, {{16, 1.8}, 90, 0.94}, 1.1);
        }
        else if (style == CursorStyle::Heart)
        {
            pointer(1.0, colors.accent);
        }
        else
        {
            pen.shape(hand(), colors.fill, form.round * 0.25);
            const Color fold = form.finish == Finish::Neon    ? colors.fill
                               : form.finish == Finish::Glass ? faded(mixed(colors.fill, kWhite, 0.86), 0.9)
                                                              : colors.outline;
            const std::array<std::pair<Point, Point>, 2> folds = {
                {{{18, 15.6}, {18, 19}}, {{22, 16.6}, {22, 19.4}}}};
            for (const auto& [a, b] : folds)
            {
                painter.paint(fold, [&](Point p) { return segmentDistance(p, a, b) - 0.6; });
            }
            if (style == CursorStyle::Sword)
            {
                // A glove of plates.
                pen.shape({{8.6, 26.4}, {23.4, 26.4}, {22.4, 31}, {9.6, 31}}, colors.accent, 0.0);
                for (const double y : {7.4, 10.8})
                {
                    painter.paint(colors.outline,
                                  [&](Point p) { return segmentDistance(p, {10.8, y}, {13.2, y}) - 0.5; });
                }
            }
        }
        break;
    case CursorRole::Location: {
        pointer(small(), colors.fill);
        Path pin = {{24, 29.4}};
        curve(pin, {20.4, 25}, {18.4, 22.4}, {18.4, 19.8});
        arc(pin, {24, 19.8}, 5.6, kPi, 2.0 * kPi, 16);
        curve(pin, {29.6, 22.4}, {27.6, 25}, {24, 29.4});
        pen.shape(pin, colors.accent, 0.0);
        pen.disc({24, 19.8}, 2.1, colors.fill, false);
        break;
    }
    case CursorRole::Person: {
        pointer(small(), colors.fill);
        Path body = {{17.8, 29.6}};
        curve(body, {17.8, 25}, {20.2, 23}, {24, 23});
        curve(body, {27.8, 23}, {30.2, 25}, {30.2, 29.6});
        pen.shape(body, colors.accent, 0.0);
        pen.disc({24, 18}, 3.9, colors.accent, true);
        break;
    }
    }
}

std::vector<std::uint8_t> pixelsOf(CursorStyle style, const CursorColors& colors, CursorRole role, int side,
                                   double turn)
{
    if (style != CursorStyle::Pixel && style != CursorStyle::Sword)
    {
        Painter painter(side, false);
        drawRole(painter, style, colors, role, turn);
        return painter.take();
    }
    // Drawn small, and each of its pixels made a square: in the middle of what is left over. The sword has
    // finer ones, a pixel of the screen each while it is small.
    const int count = style == CursorStyle::Pixel ? 16 : side < 64 ? side : side / 2;
    Painter painter(count, true);
    drawRole(painter, style, colors, role, turn);
    const std::vector<std::uint8_t> drawn = painter.take();
    const int cell = std::max(1, side / count);
    std::vector<std::uint8_t> out(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * 4);
    for (int y = 0; y < std::min(side, count * cell); ++y)
    {
        for (int x = 0; x < std::min(side, count * cell); ++x)
        {
            const std::size_t from =
                ((static_cast<std::size_t>(y / cell) * count) + static_cast<std::size_t>(x / cell)) * 4;
            const std::size_t to = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(side)) +
                                    static_cast<std::size_t>(x)) *
                                   4;
            std::copy_n(drawn.begin() + static_cast<std::ptrdiff_t>(from), 4,
                        out.begin() + static_cast<std::ptrdiff_t>(to));
        }
    }
    return out;
}

// ---- files -----------------------------------------------------------------------------------------------

constexpr std::array<int, 4> kSizes = {32, 48, 64, 96};
constexpr std::array<int, 3> kMovingSizes = {32, 48, 64};
constexpr int kFrames = 12;

void put8(std::vector<std::byte>& out, std::uint32_t v)
{
    out.push_back(static_cast<std::byte>(v & 0xFFU));
}

void put16(std::vector<std::byte>& out, std::uint32_t v)
{
    put8(out, v);
    put8(out, v >> 8U);
}

void put32(std::vector<std::byte>& out, std::uint32_t v)
{
    put16(out, v);
    put16(out, v >> 16U);
}

void putTag(std::vector<std::byte>& out, std::string_view tag)
{
    for (const char c : tag)
    {
        put8(out, static_cast<std::uint8_t>(c));
    }
}

// A .cur: one 32-bit bitmap for each size, with its mask (set where nothing is drawn).
std::vector<std::byte> stillFile(CursorStyle style, const CursorColors& colors, CursorRole role,
                                 std::span<const int> sizes, double turn)
{
    const Point hotspot = hotspotOf(style, role);
    std::vector<std::vector<std::byte>> images;
    for (const int size : sizes)
    {
        const auto pixels = pixelsOf(style, colors, role, size, turn);
        const auto side = static_cast<std::uint32_t>(size);
        const std::uint32_t maskRow = ((side + 31U) / 32U) * 4U;
        std::vector<std::byte> image;
        put32(image, 40);
        put32(image, side);
        put32(image, side * 2U);
        put16(image, 1);
        put16(image, 32);
        put32(image, 0);
        put32(image, (side * side * 4U) + (maskRow * side));
        for (int i = 0; i < 4; ++i)
        {
            put32(image, 0);
        }
        for (std::uint32_t y = side; y-- > 0;) // bottom-up
        {
            for (std::uint32_t x = 0; x < side; ++x)
            {
                const std::size_t at = ((std::size_t{y} * side) + x) * 4;
                put8(image, pixels[at + 2]);
                put8(image, pixels[at + 1]);
                put8(image, pixels[at]);
                put8(image, pixels[at + 3]);
            }
        }
        for (std::uint32_t y = side; y-- > 0;)
        {
            std::vector<std::uint8_t> mask(maskRow);
            for (std::uint32_t x = 0; x < side; ++x)
            {
                if (pixels[(((std::size_t{y} * side) + x) * 4) + 3] == 0)
                {
                    mask[x / 8U] = static_cast<std::uint8_t>(mask[x / 8U] | (0x80U >> (x % 8U)));
                }
            }
            for (const std::uint8_t bits : mask)
            {
                put8(image, bits);
            }
        }
        images.push_back(std::move(image));
    }
    std::vector<std::byte> out;
    put16(out, 0);
    put16(out, 2); // cursors
    put16(out, static_cast<std::uint32_t>(images.size()));
    auto offset = static_cast<std::uint32_t>(6 + (16 * images.size()));
    for (std::size_t i = 0; i < images.size(); ++i)
    {
        const auto at = [&](double grid) {
            return static_cast<std::uint32_t>(
                std::clamp(std::floor(grid * sizes[i] / 32.0), 0.0, sizes[i] - 1.0));
        };
        put8(out, static_cast<std::uint32_t>(sizes[i]));
        put8(out, static_cast<std::uint32_t>(sizes[i]));
        put16(out, 0);
        put16(out, at(hotspot.x));
        put16(out, at(hotspot.y));
        put32(out, static_cast<std::uint32_t>(images[i].size()));
        put32(out, offset);
        offset += static_cast<std::uint32_t>(images[i].size());
    }
    for (const auto& image : images)
    {
        out.insert(out.end(), image.begin(), image.end());
    }
    return out;
}

// An .ani: RIFF "ACON", its header, and a .cur for each frame.
std::vector<std::byte> movingFile(CursorStyle style, const CursorColors& colors, CursorRole role)
{
    std::vector<std::byte> frames;
    putTag(frames, "fram");
    for (int i = 0; i < kFrames; ++i)
    {
        const auto frame = stillFile(style, colors, role, kMovingSizes, static_cast<double>(i) / kFrames);
        putTag(frames, "icon");
        put32(frames, static_cast<std::uint32_t>(frame.size()));
        frames.insert(frames.end(), frame.begin(), frame.end());
        if (frame.size() % 2 != 0)
        {
            put8(frames, 0);
        }
    }
    std::vector<std::byte> body;
    putTag(body, "ACON");
    putTag(body, "anih");
    put32(body, 36);
    put32(body, 36);
    put32(body, kFrames);
    put32(body, kFrames); // steps
    for (int i = 0; i < 4; ++i)
    {
        put32(body, 0);
    }
    put32(body, 4); // sixtieths of a second a step
    put32(body, 1); // the frames are icons
    putTag(body, "LIST");
    put32(body, static_cast<std::uint32_t>(frames.size()));
    body.insert(body.end(), frames.begin(), frames.end());
    std::vector<std::byte> out;
    putTag(out, "RIFF");
    put32(out, static_cast<std::uint32_t>(body.size()));
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

bool moves(CursorRole role) noexcept
{
    return role == CursorRole::Working || role == CursorRole::Busy;
}

} // namespace

std::span<const CursorStyle> cursorStyles() noexcept
{
    static constexpr auto kStyles = std::to_array<CursorStyle>({
        CursorStyle::Soft,
        CursorStyle::Neon,
        CursorStyle::Candy,
        CursorStyle::Glass,
        CursorStyle::Cat,
        CursorStyle::Sword,
        CursorStyle::Magic,
        CursorStyle::Rocket,
        CursorStyle::Heart,
        CursorStyle::Pixel,
        CursorStyle::Dot,
        CursorStyle::Classic,
    });
    return kStyles;
}

CursorColors cursorColorsOf(const Rice& rice)
{
    const auto resolved = [&](const std::optional<ColorRef>& ref) -> std::optional<Color> {
        if (!ref)
        {
            return std::nullopt;
        }
        if (const auto* color = std::get_if<Color>(&ref->value))
        {
            return *color;
        }
        const auto* entry = rice.findPalette(std::get<std::string>(ref->value));
        return entry != nullptr ? std::optional(entry->color) : std::nullopt;
    };
    const std::optional<Color> accent = rice.appearance && rice.appearance->accent
                                            ? rice.appearance->accent
                                            : resolved(ColorRef{std::string("accent")});
    const CursorConfig config = rice.cursors.value_or(CursorConfig{});
    CursorColors colors;
    colors.fill = resolved(config.fill).value_or(accent.value_or(colors.fill));
    const double bright =
        ((0.299 * colors.fill.r) + (0.587 * colors.fill.g) + (0.114 * colors.fill.b)) / 255.0;
    const Color dark{0, 0, 0, 255};
    const Color light{255, 255, 255, 255};
    colors.outline =
        resolved(config.outline)
            .value_or(bright > 0.42 ? mixed(colors.fill, dark, 0.82) : mixed(colors.fill, light, 0.92));
    colors.accent = resolved(config.accent)
                        .value_or(accent && *accent != colors.fill
                                      ? *accent
                                      : mixed(colors.fill, bright > 0.6 ? dark : light, 0.38));
    return colors;
}

std::vector<std::byte> drawCursorFile(CursorStyle style, const CursorColors& colors, CursorRole role)
{
    return moves(role) ? movingFile(style, colors, role) : stillFile(style, colors, role, kSizes, 0.0);
}

std::string_view cursorFileType(CursorRole role) noexcept
{
    return moves(role) ? "ani" : "cur";
}

std::vector<std::uint8_t> drawCursorPicture(CursorStyle style, const CursorColors& colors, CursorRole role,
                                            int side)
{
    return pixelsOf(style, colors, role, std::clamp(side, 8, 512), 0.1);
}

} // namespace rmw::domain
