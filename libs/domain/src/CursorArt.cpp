#include "rmw/domain/CursorArt.hpp"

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

// ---- shapes ----------------------------------------------------------------------------------------------
//
// Everything is drawn in a grid of 32 x 32 units, by how far each point is from it: smooth at any size.

struct Point
{
    double x = 0.0;
    double y = 0.0;
};

constexpr double kPi = std::numbers::pi;

double segmentDistance(Point p, Point a, Point b)
{
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double length = (dx * dx) + (dy * dy);
    const double along =
        length > 0.0 ? std::clamp((((p.x - a.x) * dx) + ((p.y - a.y) * dy)) / length, 0.0, 1.0) : 0.0;
    return std::hypot(p.x - a.x - (along * dx), p.y - a.y - (along * dy));
}

// Less than 0 inside.
double polygonDistance(Point p, std::span<const Point> points)
{
    double nearest = 1e9;
    bool inside = false;
    for (std::size_t i = 0, j = points.size() - 1; i < points.size(); j = i++)
    {
        const Point& a = points[j];
        const Point& b = points[i];
        nearest = std::min(nearest, segmentDistance(p, a, b));
        if ((a.y > p.y) != (b.y > p.y) && p.x < (((a.x - b.x) * (p.y - b.y)) / (a.y - b.y)) + b.x)
        {
            inside = !inside;
        }
    }
    return inside ? -nearest : nearest;
}

using Path = std::vector<Point>;

void arc(Path& path, Point center, double radius, double from, double to, int steps = 10)
{
    for (int i = 0; i <= steps; ++i)
    {
        const double at = from + ((to - from) * i / steps);
        path.push_back({center.x + (radius * std::cos(at)), center.y + (radius * std::sin(at))});
    }
}

void curve(Path& path, Point b, Point c, Point d, int steps = 12)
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

Path turned(Path path, double degrees, Point around = {16, 16})
{
    const double angle = degrees * kPi / 180.0;
    for (Point& p : path)
    {
        const double x = p.x - around.x;
        const double y = p.y - around.y;
        p = {around.x + (x * std::cos(angle)) - (y * std::sin(angle)),
             around.y + (x * std::sin(angle)) + (y * std::cos(angle))};
    }
    return path;
}

Path moved(Path path, double scale, Point from, Point to)
{
    for (Point& p : path)
    {
        p = {to.x + ((p.x - from.x) * scale), to.y + ((p.y - from.y) * scale)};
    }
    return path;
}

// ---- painting --------------------------------------------------------------------------------------------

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

    template <class Distance>
    void paint(const Color& color, Distance distance)
    {
        for (int y = 0; y < m_side; ++y)
        {
            for (int x = 0; x < m_side; ++x)
            {
                const double away = distance(Point{(x + 0.5) * m_unit, (y + 0.5) * m_unit}) / m_unit;
                const double cover = m_hard ? (away <= 0.0 ? 1.0 : 0.0) : std::clamp(0.5 - away, 0.0, 1.0);
                if (cover > 0.0)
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

// A pen over the grid with the pointer's colors.
class Pen
{
public:
    Pen(Painter& painter, const CursorColors& colors, double line, double round)
        : m_painter(&painter)
        , m_colors(&colors)
        , m_line(line)
        , m_round(round)
    {
    }

    // A filled shape with its line around it; `round` makes its corners so.
    void shape(const Path& path, const Color& inside, double round) const
    {
        m_painter->paint(m_colors->outline,
                         [&](Point p) { return polygonDistance(p, path) - round - (m_line / 2.0); });
        m_painter->paint(inside, [&](Point p) { return polygonDistance(p, path) - round + (m_line / 2.0); });
    }
    void shape(const Path& path, const Color& inside) const { shape(path, inside, m_round); }

    // Strokes, all their lines under all of them.
    void strokes(std::span<const std::pair<Point, Point>> lines, double width, const Color& color) const
    {
        const auto nearest = [&](Point p) {
            double least = 1e9;
            for (const auto& [a, b] : lines)
            {
                least = std::min(least, segmentDistance(p, a, b));
            }
            return least;
        };
        m_painter->paint(m_colors->outline, [&](Point p) { return nearest(p) - (width / 2.0) - m_line; });
        m_painter->paint(color, [&](Point p) { return nearest(p) - (width / 2.0); });
    }
    void disc(Point center, double radius, const Color& color, bool lined) const
    {
        const auto away = [&](Point p) { return std::hypot(p.x - center.x, p.y - center.y); };
        if (lined)
        {
            m_painter->paint(m_colors->outline, [&](Point p) { return away(p) - radius - (m_line / 2.0); });
        }
        m_painter->paint(color, [&](Point p) { return away(p) - radius + (lined ? m_line / 2.0 : 0.0); });
    }
    void ring(Point center, double radius, double width, const Color& color) const
    {
        const auto away = [&](Point p) {
            return std::abs(std::hypot(p.x - center.x, p.y - center.y) - radius);
        };
        m_painter->paint(m_colors->outline, [&](Point p) { return away(p) - (width / 2.0) - m_line; });
        m_painter->paint(color, [&](Point p) { return away(p) - (width / 2.0); });
    }
    // A part of a ring, with round ends; angles in turns.
    void part(Point center, double radius, double width, double from, double sweep, const Color& color) const
    {
        Path path;
        arc(path, center, radius, from * 2.0 * kPi, (from + sweep) * 2.0 * kPi, 24);
        m_painter->paint(color, [&](Point p) {
            double least = 1e9;
            for (std::size_t i = 1; i < path.size(); ++i)
            {
                least = std::min(least, segmentDistance(p, path[i - 1], path[i]));
            }
            return least - (width / 2.0);
        });
    }

private:
    Painter* m_painter;
    const CursorColors* m_colors;
    double m_line;
    double m_round;
};

// ---- the pointers ----------------------------------------------------------------------------------------

struct Form
{
    double line;  // around everything
    double round; // corners
    double thick; // of what is drawn with strokes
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

// Where the pointer points, in the grid.
Point hotspotOf(CursorStyle style, CursorRole role)
{
    const bool pixel = style == CursorStyle::Pixel;
    const Point tip = pixel                           ? Point{0.5, 0.5}
                      : style == CursorStyle::Classic ? Point{3, 2}
                      : style == CursorStyle::Heart   ? Point{4, 3}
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
        return pixel ? Point{14, 6} : style == CursorStyle::Heart ? tip : Point{12, 3};
    default:
        return {16, 16};
    }
}

void drawRole(Painter& painter, CursorStyle style, const CursorColors& colors, CursorRole role, double turn)
{
    const Form form = formOf(style);
    const Pen pen(painter, colors, form.line, form.round);
    const bool pixel = style == CursorStyle::Pixel;
    const auto pointer = [&](double scale, const Color& inside) {
        if (pixel)
        {
            cells(painter, kPixelArrow, {inside, colors.outline, colors.accent});
            return;
        }
        const Path path = arrow(style);
        pen.shape(scale == 1.0 ? path : moved(path, scale, path.front(), path.front()), inside,
                  style == CursorStyle::Classic ? 0.0 : 1.35);
    };
    const auto spinner = [&](Point center, double radius, double width) {
        pen.ring(center, radius, width, colors.fill);
        pen.part(center, radius, width, turn, 0.32, colors.accent);
    };
    // A double arrow along x, turned.
    const auto twoWay = [&](double degrees) {
        const Path path = style == CursorStyle::Classic || pixel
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
        const Color ink = colors.outline;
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
        painter.paint(ink, [](Point p) { return std::hypot(p.x - 24.0, p.y - 25.9) - 1.05; });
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
        pen.strokes(lines, form.thick * 0.85, colors.fill);
        break;
    }
    case CursorRole::Handwriting:
        pen.shape({{4.6, 27.4}, {6.6, 21}, {22, 5.6}, {26.4, 10}, {11, 25.4}}, colors.fill, form.round * 0.6);
        pen.shape({{4.6, 27.4}, {6.6, 21}, {11, 25.4}}, colors.accent, form.round * 0.6);
        break;
    case CursorRole::Unavailable: {
        pen.ring({16, 16}, 10.6, 3.2, colors.accent);
        const std::array<std::pair<Point, Point>, 1> line = {{{{8.8, 23.2}, {23.2, 8.8}}}};
        pen.strokes(line, 3.2, colors.accent);
        pen.part({16, 16}, 10.6, 3.2, 0.0, 1.0, colors.accent); // over the line's own line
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
        else if (style == CursorStyle::Heart)
        {
            pointer(1.0, colors.accent);
        }
        else
        {
            pen.shape(hand(), colors.fill, form.round * 0.25);
            const std::array<std::pair<Point, Point>, 2> folds = {
                {{{18, 15.6}, {18, 19}}, {{22, 16.6}, {22, 19.4}}}};
            for (const auto& [a, b] : folds)
            {
                painter.paint(colors.outline, [&](Point p) { return segmentDistance(p, a, b) - 0.6; });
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
    if (style != CursorStyle::Pixel)
    {
        Painter painter(side, false);
        drawRole(painter, style, colors, role, turn);
        return painter.take();
    }
    // Drawn small, and each of its pixels made a square: in the middle of what is left over.
    constexpr int kCells = 16;
    Painter painter(kCells, true);
    drawRole(painter, style, colors, role, turn);
    const std::vector<std::uint8_t> drawn = painter.take();
    const int cell = std::max(1, side / kCells);
    std::vector<std::uint8_t> out(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * 4);
    for (int y = 0; y < std::min(side, kCells * cell); ++y)
    {
        for (int x = 0; x < std::min(side, kCells * cell); ++x)
        {
            const std::size_t from =
                ((static_cast<std::size_t>(y / cell) * kCells) + static_cast<std::size_t>(x / cell)) * 4;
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
    const auto mixed = [](const Color& from, const Color& to, double share) {
        const auto channel = [share](std::uint8_t a, std::uint8_t b) {
            return static_cast<std::uint8_t>(std::lround(a + ((b - a) * share)));
        };
        return Color{channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b), 255};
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
