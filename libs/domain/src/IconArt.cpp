#include "rmw/domain/IconArt.hpp"

#include "CursorPaint.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <numbers>
#include <optional>
#include <utility>

namespace rmw::domain
{
namespace
{

using cursor::Path;
using cursor::Point;
using cursor::polygonDistance;
using cursor::segmentDistance;

constexpr double kPi = std::numbers::pi;
constexpr double kGrid = 64.0; // everything is drawn in 64 x 64 units
constexpr Color kWhite{255, 255, 255, 255};
constexpr Color kBlack{0, 0, 0, 255};

// How far a point is from a shape; less than 0 inside.
using Shape = std::function<double(Point)>;

double smooth(double from, double to, double at)
{
    const double t = std::clamp((at - from) / (to - from), 0.0, 1.0);
    return t * t * (3.0 - (2.0 * t));
}

Color mixed(const Color& a, const Color& b, double share)
{
    share = std::clamp(share, 0.0, 1.0);
    const auto channel = [share](std::uint8_t from, std::uint8_t to) {
        return static_cast<std::uint8_t>(std::lround(from + ((to - from) * share)));
    };
    return {channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), channel(a.a, b.a)};
}

Color faded(Color color, double share)
{
    color.a = static_cast<std::uint8_t>(std::lround(color.a * std::clamp(share, 0.0, 1.0)));
    return color;
}

double brightness(const Color& color)
{
    return ((0.299 * color.r) + (0.587 * color.g) + (0.114 * color.b)) / 255.0;
}

// ---- shapes
// ---------------------------------------------------------------------------------------------------

Shape box(double left, double top, double right, double bottom, double round)
{
    return [=](Point p) {
        const double x = std::abs(p.x - ((left + right) / 2.0)) - ((right - left) / 2.0) + round;
        const double y = std::abs(p.y - ((top + bottom) / 2.0)) - ((bottom - top) / 2.0) + round;
        return std::hypot(std::max(x, 0.0), std::max(y, 0.0)) + std::min(std::max(x, y), 0.0) - round;
    };
}

Shape disc(double x, double y, double radius)
{
    return [=](Point p) { return std::hypot(p.x - x, p.y - y) - radius; };
}

Shape polygon(Path points, double round = 0.0)
{
    return [points = std::move(points), round](Point p) { return polygonDistance(p, points) - round; };
}

Shape stroke(std::vector<Path> lines, double thick)
{
    return [lines = std::move(lines), thick](Point p) {
        double nearest = 1e9;
        for (const Path& line : lines)
        {
            for (std::size_t i = 1; i < line.size(); ++i)
            {
                nearest = std::min(nearest, segmentDistance(p, line[i - 1], line[i]));
            }
        }
        return nearest - (thick / 2.0);
    };
}

Shape both(Shape a, Shape b)
{
    return [a = std::move(a), b = std::move(b)](Point p) { return std::min(a(p), b(p)); };
}

Shape common(Shape a, Shape b)
{
    return [a = std::move(a), b = std::move(b)](Point p) { return std::max(a(p), b(p)); };
}

Shape without(Shape a, Shape b)
{
    return [a = std::move(a), b = std::move(b)](Point p) { return std::max(a(p), -b(p)); };
}

Shape edgeOf(Shape shape, double thick)
{
    return [shape = std::move(shape), thick](Point p) { return std::abs(shape(p)) - (thick / 2.0); };
}

Shape grown(Shape shape, double by)
{
    return [shape = std::move(shape), by](Point p) { return shape(p) - by; };
}

// ---- what is drawn
// --------------------------------------------------------------------------------------------

enum class Role : std::uint8_t
{
    Back,   // behind: a folder's back, a stand
    Paper,  // a sheet that looks out
    Front,  // the body one sees
    Screen, // glass in it
    Detail, // small things on the body, in the second color
    Glyph,  // the sign on it
};

struct Part
{
    Role role;
    Shape shape;
    double top = 0.0; // the height it goes over, for what goes from light to dark
    double bottom = kGrid;
};

using Drawing = std::vector<Part>; // from the back to the front

Shape folderBack()
{
    return both(box(5, 9, 29, 26, 4.5), box(5, 14.5, 59, 50, 5.0));
}

Drawing folder()
{
    return {{Role::Back, folderBack(), 9, 50},
            {Role::Paper, box(10, 13, 54, 40, 2.6), 13, 40},
            {Role::Front, box(4, 21, 60, 55, 5.5), 21, 55}};
}

// Around 32, 38, some 18 units tall: the middle of a folder's front.
Shape signOf(IconSubject subject)
{
    const auto lines = [](std::vector<Path> all, double thick = 3.0) {
        return stroke(std::move(all), thick);
    };
    switch (subject)
    {
    case IconSubject::Desktop:
        return both(edgeOf(box(22.5, 29.5, 41.5, 42, 1.8), 2.8),
                    lines({{{28, 47}, {36, 47}}, {{32, 42.5}, {32, 46.5}}}, 2.8));
    case IconSubject::Documents:
        return lines({{{24.5, 32}, {39.5, 32}}, {{24.5, 38.2}, {39.5, 38.2}}, {{24.5, 44.4}, {33.5, 44.4}}},
                     3.1);
    case IconSubject::Downloads:
        return lines({{{32, 28.5}, {32, 41}}, {{26, 35.8}, {32, 41.6}, {38, 35.8}}, {{24.6, 47}, {39.4, 47}}},
                     3.2);
    case IconSubject::Pictures:
        return both(disc(26.5, 32.2, 2.9),
                    polygon({{21.5, 46.2}, {29.2, 37.2}, {33, 41}, {37, 34.8}, {42.8, 46.2}}, 1.1));
    case IconSubject::Music:
        return both(
            both(disc(26.6, 44.2, 3.6), disc(38.4, 42.2, 3.6)),
            lines({{{29.2, 44}, {29.2, 31.6}, {41, 29.4}, {41, 42}}, {{29.2, 34.6}, {41, 32.4}}}, 2.5));
    case IconSubject::Videos:
        return polygon({{27.6, 31.2}, {27.6, 44.8}, {39.4, 38}}, 1.9);
    case IconSubject::UserFiles:
        return both(disc(32, 33, 4.7), common(disc(32, 49, 9.4), box(20, 40, 44, 47.6, 0.8)));
    default:
        break;
    }
    return [](Point) { return 1e9; };
}

Drawing drawingOf(IconSubject subject)
{
    switch (subject)
    {
    case IconSubject::ThisPc:
        return {{Role::Back,
                 both(polygon({{26, 43}, {38, 43}, {40, 53}, {24, 53}}, 0.6), box(18, 51, 46, 56, 2.5)), 43,
                 56},
                {Role::Front, box(4, 9, 60, 46, 5.0), 9, 46},
                {Role::Screen, box(8.4, 13.2, 55.6, 41.2, 2.4), 13, 41}};
    case IconSubject::RecycleBin:
    case IconSubject::RecycleBinFull: {
        const Shape body = polygon({{16.5, 20}, {47.5, 20}, {43.6, 54}, {20.4, 54}}, 3.0);
        Drawing out;
        if (subject == IconSubject::RecycleBinFull)
        {
            // Balls of paper over its rim.
            out.push_back({Role::Paper,
                           polygon({{17, 19}, {15, 11}, {21, 6.5}, {28, 9.4}, {30, 18}, {24, 22}}, 1.0), 6,
                           22});
            out.push_back({Role::Paper,
                           polygon({{35, 20}, {34, 11.5}, {41, 7.5}, {48, 12}, {47, 20}, {41, 22.5}}, 1.0), 7,
                           23});
            out.push_back({Role::Paper,
                           polygon({{25, 21}, {24.4, 13}, {31.5, 9}, {38.6, 13.6}, {38, 21}, {31, 23}}, 1.0),
                           9, 23});
        }
        out.push_back({Role::Front, body, 17, 57});
        out.push_back(
            {Role::Detail,
             stroke({{{25.4, 27.5}, {26.8, 47.5}}, {{32, 27.5}, {32, 47.5}}, {{38.6, 27.5}, {37.2, 47.5}}},
                    2.6),
             27, 48});
        if (subject == IconSubject::RecycleBin)
        {
            out.push_back({Role::Back,
                           both(box(11, 12.5, 53, 19.5, 3.2), edgeOf(box(25.5, 7.4, 38.5, 16, 2.6), 2.8)), 7,
                           20});
        }
        return out;
    }
    case IconSubject::Network: {
        const Shape globe = disc(32, 31, 24.5);
        const auto half = [](double wide) {
            Path out;
            for (int i = 0; i <= 26; ++i)
            {
                const double at = -kPi / 2.0 + (kPi * i / 26.0);
                out.push_back({32 + (wide * std::cos(at)), 31 + (24.5 * std::sin(at))});
            }
            return out;
        };
        return {{Role::Front, globe, 6, 56},
                {Role::Detail,
                 common(stroke({half(10.5),
                                half(-10.5),
                                {{8, 31}, {56, 31}},
                                {{11.6, 19}, {52.4, 19}},
                                {{11.6, 43}, {52.4, 43}}},
                               2.3),
                        globe),
                 6, 56}};
    }
    case IconSubject::ControlPanel:
        return {{Role::Front, box(6, 9, 58, 55, 7.5), 9, 55},
                {Role::Detail,
                 stroke({{{15, 21}, {49, 21}}, {{15, 32}, {49, 32}}, {{15, 43}, {49, 43}}}, 3.0), 19, 45},
                {Role::Glyph, both(both(disc(39, 21, 5.0), disc(24, 32, 5.0)), disc(35, 43, 5.0)), 16, 48}};
    case IconSubject::Drive:
        return {{Role::Back, polygon({{14, 18}, {50, 18}, {57, 33}, {7, 33}}, 3.0), 15, 36},
                {Role::Front, box(4, 30, 60, 49, 5.0), 30, 49},
                {Role::Detail, stroke({{{12, 39.5}, {32, 39.5}}}, 3.0), 36, 43},
                {Role::Glyph, disc(51, 39.5, 3.0), 36, 43}};
    default: {
        Drawing out = folder();
        if (subject != IconSubject::Folder)
        {
            out.push_back({Role::Glyph, signOf(subject), 28, 48});
        }
        return out;
    }
    }
}

// ---- pixels
// ---------------------------------------------------------------------------------------------------

class Sheet
{
public:
    explicit Sheet(int side)
        : m_side(side)
        , m_unit(kGrid / side)
        , m_pixels(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * 4)
    {
    }

    [[nodiscard]] double unit() const noexcept { return m_unit; }

    // `colorAt`: the color of each point.
    template <class ColorAt>
    void fill(const Shape& shape, ColorAt colorAt)
    {
        each([&](int x, int y, Point at) {
            const double cover = std::clamp(0.5 - (shape(at) / m_unit), 0.0, 1.0);
            if (cover > 0.0)
            {
                put(x, y, colorAt(at), cover);
            }
        });
    }

    // Soft, `reach` units around it.
    void shadow(const Shape& shape, const Color& color, double down, double reach, double strength)
    {
        each([&](int x, int y, Point at) {
            const double away = shape({at.x, at.y - down});
            const double cover = strength * (1.0 - smooth(-reach * 0.4, reach, away));
            if (cover > 0.004)
            {
                put(x, y, color, cover);
            }
        });
    }

    [[nodiscard]] std::vector<std::uint8_t> take() { return std::move(m_pixels); }

    void put(int x, int y, const Color& color, double cover)
    {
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

private:
    template <class Do>
    void each(Do act)
    {
        for (int y = 0; y < m_side; ++y)
        {
            for (int x = 0; x < m_side; ++x)
            {
                act(x, y, Point{(x + 0.5) * m_unit, (y + 0.5) * m_unit});
            }
        }
    }

    int m_side;
    double m_unit;
    std::vector<std::uint8_t> m_pixels;
};

// A color that goes from `top` to `bottom` over the part's height.
auto falling(const Part& part, Color top, Color bottom)
{
    return
        [=, from = part.top, to = part.bottom](Point p) { return mixed(top, bottom, smooth(from, to, p.y)); };
}

// ---- the packs
// ------------------------------------------------------------------------------------------------

// Glass with the light of a window on it, as things were around 2007.
void paintAero(Sheet& sheet, const Drawing& drawing, const IconColors& c, IconSubject subject)
{
    // (Darker, and a little to the blue of a shadow, whatever its hue.)
    const Color deep = mixed(mixed(c.main, kBlack, 0.5), {0, 34, 92, 255}, 0.3);
    const Color light = mixed(c.main, kWhite, 0.62);
    const Color bright = mixed(mixed(c.main, kWhite, 0.5), {150, 246, 255, 255}, 0.25);
    for (const Part& part : drawing)
    {
        sheet.shadow(part.shape, {0, 24, 60, 255}, 1.6, 3.4, part.role == Role::Glyph ? 0.0 : 0.34);
    }
    for (const Part& part : drawing)
    {
        const double height = part.bottom - part.top;
        switch (part.role)
        {
        case Role::Back:
            sheet.fill(part.shape, falling(part, mixed(c.main, kWhite, 0.3), deep));
            sheet.fill(edgeOf(grown(part.shape, -0.5), 1.0), falling(part, mixed(light, kWhite, 0.4), deep));
            break;
        case Role::Paper:
            sheet.fill(part.shape, falling(part, kWhite, {214, 236, 250, 255}));
            sheet.fill(edgeOf(grown(part.shape, -0.35), 0.7),
                       [&](Point) { return Color{120, 160, 196, 150}; });
            break;
        case Role::Front: {
            // Darkest in the middle, lit from below, and a sheet of light on its upper half.
            const double middle = part.top + (height * 0.46);
            sheet.fill(part.shape, [&](Point p) {
                const double low = smooth(middle, part.bottom + 2.0, p.y);
                const double side = 1.0 - std::min(1.0, std::abs(p.x - 32.0) / 34.0);
                return p.y < middle ? mixed(mixed(c.main, kWhite, 0.24), mixed(c.main, deep, 0.3),
                                            smooth(part.top, middle, p.y))
                                    : mixed(mixed(c.main, deep, 0.42), bright, low * (0.35 + (0.65 * side)));
            });
            const Shape shine = common(grown(part.shape, -1.5), [middle](Point p) {
                return p.y - (middle - 1.0 - (((p.x - 32.0) * (p.x - 32.0)) / 420.0)); // its lower edge bends
            });
            sheet.fill(shine,
                       [&](Point p) { return faded(kWhite, 0.78 - (0.5 * smooth(part.top, middle, p.y))); });
            sheet.fill(edgeOf(grown(part.shape, -0.55), 1.1), falling(part, mixed(c.main, deep, 0.35), deep));
            sheet.fill(common(edgeOf(grown(part.shape, -1.7), 0.9), grown(part.shape, -1.0)),
                       falling(part, faded(kWhite, 0.85), faded(bright, 0.75)));
            break;
        }
        case Role::Screen:
            if (subject == IconSubject::ThisPc)
            {
                // A sky over a green hill.
                sheet.fill(part.shape, [&](Point p) {
                    const double hill = 31.5 - (6.0 * std::sin((p.x - 6.0) / 17.0));
                    return p.y > hill
                               ? mixed(mixed(c.second, kWhite, 0.25), mixed(c.second, {0, 70, 20, 255}, 0.35),
                                       smooth(hill, 42.0, p.y))
                               : mixed({58, 158, 236, 255}, {214, 246, 255, 255}, smooth(13.0, 34.0, p.y));
                });
            }
            else
            {
                sheet.fill(part.shape, falling(part, deep, bright));
            }
            sheet.fill(common(part.shape, [](Point p) { return p.y - (30.0 - (p.x * 0.24)); }),
                       [](Point) { return Color{255, 255, 255, 78}; });
            sheet.fill(edgeOf(part.shape, 0.9), [&](Point) { return faded(deep, 0.8); });
            break;
        case Role::Detail:
            sheet.fill(part.shape, [](Point) { return Color{255, 255, 255, 205}; });
            break;
        case Role::Glyph:
            sheet.shadow(part.shape, deep, 0.9, 1.9, 0.75);
            sheet.fill(part.shape, falling(part, kWhite, {226, 246, 255, 255}));
            break;
        }
    }
}

// Two tones, round and calm.
void paintSoft(Sheet& sheet, const Drawing& drawing, const IconColors& c)
{
    const Color back = mixed(c.main, kBlack, 0.24);
    const bool pale = brightness(c.main) > 0.66;
    const Color sign = pale ? mixed(c.main, {30, 20, 50, 255}, 0.66) : mixed(c.main, kWhite, 0.9);
    for (const Part& part : drawing)
    {
        switch (part.role)
        {
        case Role::Back:
            sheet.fill(part.shape, [&](Point) { return back; });
            break;
        case Role::Paper:
            sheet.fill(part.shape, falling(part, kWhite, {226, 227, 238, 255}));
            sheet.fill(edgeOf(grown(part.shape, -0.5), 1.0), [&](Point) { return faded(back, 0.35); });
            break;
        case Role::Front:
            sheet.shadow(part.shape, mixed(back, kBlack, 0.4), -0.6, 2.4, 0.26);
            sheet.fill(part.shape, falling(part, mixed(c.main, kWhite, 0.2), c.main));
            break;
        case Role::Screen:
            sheet.fill(part.shape, falling(part, mixed(c.second, kWhite, 0.22), c.second));
            break;
        case Role::Detail:
            sheet.fill(part.shape, [&](Point) { return faded(sign, 0.55); });
            break;
        case Role::Glyph:
            sheet.fill(part.shape, [&](Point) { return sign; });
            break;
        }
    }
}

// Only its lines, over a breath of color.
void paintLine(Sheet& sheet, const Drawing& drawing, const IconColors& c)
{
    // Read on a white folder window and on a black one.
    const Color line = brightness(c.main) > 0.62 ? mixed(c.main, kBlack, 0.3) : c.main;
    const Color other = brightness(c.second) > 0.62 ? mixed(c.second, kBlack, 0.26) : c.second;
    const double thick = std::max(3.2, sheet.unit() * 1.25);
    // One line around all of it, and where its parts meet.
    for (const Part& part : drawing)
    {
        if (part.role == Role::Front || part.role == Role::Back)
        {
            sheet.fill(part.shape, [&](Point) { return faded(line, part.role == Role::Front ? 0.2 : 0.1); });
        }
    }
    for (const Part& part : drawing)
    {
        switch (part.role)
        {
        case Role::Back: {
            // What the body covers of it is not seen.
            Shape seen = edgeOf(grown(part.shape, -thick / 2.0), thick);
            for (const Part& front : drawing)
            {
                if (front.role == Role::Front)
                {
                    seen = without(seen, grown(front.shape, -0.4));
                }
            }
            sheet.fill(seen, [&](Point) { return line; });
            break;
        }
        case Role::Paper:
            if (drawing.front().role == Role::Paper) // the paper in a full bin
            {
                Shape seen = edgeOf(grown(part.shape, -1.2), 2.4);
                for (const Part& front : drawing)
                {
                    if (front.role == Role::Front)
                    {
                        seen = without(seen, front.shape);
                    }
                }
                sheet.fill(seen, [&](Point) { return other; });
            }
            break;
        case Role::Front:
            sheet.fill(edgeOf(grown(part.shape, -thick / 2.0), thick), [&](Point) { return line; });
            break;
        case Role::Screen:
            sheet.fill(grown(part.shape, -3.6), [&](Point) { return faded(other, 0.85); });
            break;
        case Role::Detail:
            sheet.fill(part.shape, [&](Point) { return faded(line, 0.9); });
            break;
        case Role::Glyph:
            sheet.fill(part.shape, [&](Point) { return other; });
            break;
        }
    }
}

// Cut out of paper, one sheet over the other.
void paintPaper(Sheet& sheet, const Drawing& drawing, const IconColors& c)
{
    const Color main = mixed(c.main, {255, 250, 240, 255}, 0.36);
    const Color back = mixed(mixed(c.main, kBlack, 0.16), {255, 250, 240, 255}, 0.2);
    const Color sign =
        brightness(main) > 0.55 ? mixed(c.main, {40, 26, 40, 255}, 0.7) : Color{255, 251, 242, 255};
    const Color ink{60, 40, 50, 255};
    for (const Part& part : drawing)
    {
        if (part.role != Role::Detail)
        {
            sheet.shadow(part.shape, ink, part.role == Role::Glyph ? 0.8 : 1.5,
                         part.role == Role::Glyph ? 1.4 : 2.8, part.role == Role::Glyph ? 0.2 : 0.36);
        }
        // The cut edge catches the light.
        const Color color = part.role == Role::Back     ? back
                            : part.role == Role::Paper  ? Color{255, 252, 244, 255}
                            : part.role == Role::Front  ? main
                            : part.role == Role::Screen ? mixed(c.second, {255, 250, 240, 255}, 0.3)
                            : part.role == Role::Detail ? faded(sign, 0.5)
                                                        : sign;
        // A grain, the same every time.
        sheet.fill(part.shape, [&](Point p) {
            const double grain = std::sin((p.x * 12.9898) + (p.y * 78.233)) * 43758.5453;
            return mixed(color, kWhite, (grain - std::floor(grain)) * 0.06);
        });
        if (part.role == Role::Front || part.role == Role::Back)
        {
            sheet.fill(
                common(edgeOf(grown(part.shape, -0.6), 1.2), [&](Point p) { return p.y - (part.top + 7.0); }),
                [](Point) { return Color{255, 255, 255, 120}; });
        }
    }
}

// Dark, with light in its edges.
void paintNeon(Sheet& sheet, const Drawing& drawing, const IconColors& c)
{
    const Color night = mixed({14, 12, 28, 255}, c.main, 0.12);
    const Color light = mixed(c.main, kWhite, 0.24);
    const Color other = mixed(c.second, kWhite, 0.24);
    const double thick = std::max(2.3, sheet.unit() * 1.1);
    const auto lit = [&](const Shape& shape, const Color& color, double strength) {
        sheet.shadow(shape, color, 0.0, 5.0, 0.5 * strength);
        sheet.fill(shape, [&](Point) { return mixed(color, kWhite, 0.38); });
    };
    for (const Part& part : drawing)
    {
        switch (part.role)
        {
        case Role::Back:
            sheet.fill(part.shape, falling(part, mixed(night, c.main, 0.3), night));
            lit(edgeOf(grown(part.shape, -thick / 2.0), thick * 0.8), faded(light, 0.72), 0.5);
            break;
        case Role::Paper:
            sheet.fill(part.shape, falling(part, mixed(night, light, 0.72), mixed(night, light, 0.4)));
            break;
        case Role::Front:
            sheet.fill(part.shape, falling(part, mixed(night, c.main, 0.22), night));
            lit(edgeOf(grown(part.shape, -thick / 2.0), thick), light, 1.0);
            break;
        case Role::Screen:
            sheet.fill(grown(part.shape, -2.4), falling(part, faded(other, 0.75), faded(c.main, 0.5)));
            break;
        case Role::Detail:
            sheet.fill(part.shape, [&](Point) { return faded(light, 0.75); });
            break;
        case Role::Glyph:
            lit(part.shape, other, 1.0);
            break;
        }
    }
}

// In squares one can count, with a dark line around, as in old games.
std::vector<std::uint8_t> paintPixels(const Drawing& drawing, const IconColors& c, int side)
{
    // As many cells as make whole pixels: 16 when it is small, up to 32.
    const int cells = side < 32                       ? std::min(side, 20)
                      : side % 32 == 0 || side >= 128 ? 32
                      : side % 24 == 0                ? 24
                                                      : 20;
    const int cell = std::max(1, side / cells);
    const int margin = (side - (cell * cells)) / 2;
    const double unit = kGrid / cells;
    const Color line = mixed(c.main, {20, 14, 34, 255}, 0.78);
    std::vector<int> what(static_cast<std::size_t>(cells) * static_cast<std::size_t>(cells), -1);
    const auto at = [&](int x, int y) {
        return x < 0 || y < 0 || x >= cells || y >= cells
                   ? -1
                   : what[(static_cast<std::size_t>(y) * static_cast<std::size_t>(cells)) +
                          static_cast<std::size_t>(x)];
    };
    for (int y = 0; y < cells; ++y)
    {
        for (int x = 0; x < cells; ++x)
        {
            // Inside the line it gets around it.
            const Point p{(x + 0.5) * unit, (y + 0.5) * unit};
            for (std::size_t i = 0; i < drawing.size(); ++i)
            {
                const bool body = drawing[i].role == Role::Front || drawing[i].role == Role::Back ||
                                  drawing[i].role == Role::Paper;
                if (drawing[i].shape(p) < (body ? -0.45 * unit : 0.12 * unit))
                {
                    what[(static_cast<std::size_t>(y) * static_cast<std::size_t>(cells)) +
                         static_cast<std::size_t>(x)] = static_cast<int>(i);
                }
            }
        }
    }
    Sheet sheet(side);
    const auto block = [&](int x, int y, const Color& color) {
        for (int v = 0; v < cell; ++v)
        {
            for (int u = 0; u < cell; ++u)
            {
                sheet.put(margin + (x * cell) + u, margin + (y * cell) + v, color, 1.0);
            }
        }
    };
    for (int y = 0; y < cells; ++y)
    {
        for (int x = 0; x < cells; ++x)
        {
            const int here = at(x, y);
            if (here < 0)
            {
                if (at(x - 1, y) >= 0 || at(x + 1, y) >= 0 || at(x, y - 1) >= 0 || at(x, y + 1) >= 0)
                {
                    block(x, y, line);
                }
                continue;
            }
            const Part& part = drawing[static_cast<std::size_t>(here)];
            // Lit from above: the first row of a part is lighter, the last one darker.
            const bool lit = at(x, y - 1) != here;
            const bool dark = at(x, y + 1) != here;
            const auto toned = [&](const Color& color) {
                return lit ? mixed(color, kWhite, 0.42) : dark ? mixed(color, line, 0.3) : color;
            };
            switch (part.role)
            {
            case Role::Back:
                block(x, y, toned(mixed(c.main, kBlack, 0.2)));
                break;
            case Role::Paper:
                block(x, y, toned({238, 236, 246, 255}));
                break;
            case Role::Front:
                block(x, y, toned(c.main));
                break;
            case Role::Screen:
                block(x, y, lit ? mixed(c.second, kWhite, 0.5) : c.second);
                break;
            case Role::Detail:
                block(x, y, mixed(c.main, line, 0.45));
                break;
            case Role::Glyph:
                block(x, y, brightness(c.main) > 0.7 ? line : kWhite);
                break;
            }
        }
    }
    return sheet.take();
}

// ---- the file
// -------------------------------------------------------------------------------------------------

constexpr std::array<int, 10> kSizes = {16, 20, 24, 32, 40, 48, 64, 96, 128, 256};

void word(std::vector<std::byte>& out, std::uint32_t value, int bytes)
{
    for (int i = 0; i < bytes; ++i)
    {
        out.push_back(static_cast<std::byte>((value >> (8U * static_cast<unsigned>(i))) & 0xFFU));
    }
}

} // namespace

IconSubject subjectOf(DesktopIcon icon) noexcept
{
    switch (icon)
    {
    case DesktopIcon::ThisPc:
        return IconSubject::ThisPc;
    case DesktopIcon::RecycleBin:
        return IconSubject::RecycleBin;
    case DesktopIcon::RecycleBinFull:
        return IconSubject::RecycleBinFull;
    case DesktopIcon::Network:
        return IconSubject::Network;
    case DesktopIcon::UserFiles:
        return IconSubject::UserFiles;
    case DesktopIcon::ControlPanel:
        break;
    }
    return IconSubject::ControlPanel;
}

IconSubject subjectOf(UserFolder folder) noexcept
{
    switch (folder)
    {
    case UserFolder::Desktop:
        return IconSubject::Desktop;
    case UserFolder::Documents:
        return IconSubject::Documents;
    case UserFolder::Downloads:
        return IconSubject::Downloads;
    case UserFolder::Pictures:
        return IconSubject::Pictures;
    case UserFolder::Music:
        return IconSubject::Music;
    case UserFolder::Videos:
        break;
    }
    return IconSubject::Videos;
}

IconSubject subjectOf(MachineIcon icon) noexcept
{
    return icon == MachineIcon::Folder ? IconSubject::Folder : IconSubject::Drive;
}

std::span<const IconPack> iconPacks() noexcept
{
    static constexpr std::array kPacks = {IconPack::Aero,  IconPack::Soft, IconPack::Line,
                                          IconPack::Paper, IconPack::Neon, IconPack::Pixel};
    return kPacks;
}

IconColors iconColorsOf(const Rice& rice)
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
    IconColors colors;
    const IconsConfig config = rice.icons.value_or(IconsConfig{});
    const std::optional<Color> accent = rice.appearance && rice.appearance->accent
                                            ? rice.appearance->accent
                                            : resolved(ColorRef{std::string("accent")});
    colors.main = resolved(config.color).value_or(accent.value_or(colors.main));
    if (const auto second = resolved(config.second))
    {
        colors.second = *second;
        return colors;
    }
    // Of the palette, the one that is farthest from it in hue and still a color: not a ground, not an ink.
    const auto spread = [](const Color& c) { return std::max({c.r, c.g, c.b}) - std::min({c.r, c.g, c.b}); };
    double farthest = 0.0;
    for (const PaletteEntry& entry : rice.palette)
    {
        const double apart = std::hypot(entry.color.r - colors.main.r, entry.color.g - colors.main.g,
                                        entry.color.b - colors.main.b);
        if (spread(entry.color) > 70 && brightness(entry.color) > 0.35 && apart > farthest)
        {
            farthest = apart;
            colors.second = entry.color;
        }
    }
    if (farthest == 0.0 && (config.color || accent))
    {
        colors.second = mixed(colors.main, kWhite, 0.45);
    }
    colors.main.a = 255;
    colors.second.a = 255;
    return colors;
}

std::vector<std::uint8_t> drawIconPicture(IconPack pack, const IconColors& colors, IconSubject subject,
                                          int side)
{
    side = std::clamp(side, 8, 512);
    const Drawing drawing = drawingOf(subject);
    if (pack == IconPack::Pixel)
    {
        return paintPixels(drawing, colors, side);
    }
    Sheet sheet(side);
    switch (pack)
    {
    case IconPack::Aero:
        paintAero(sheet, drawing, colors, subject);
        break;
    case IconPack::Soft:
        paintSoft(sheet, drawing, colors);
        break;
    case IconPack::Line:
        paintLine(sheet, drawing, colors);
        break;
    case IconPack::Paper:
        paintPaper(sheet, drawing, colors);
        break;
    case IconPack::Neon:
        paintNeon(sheet, drawing, colors);
        break;
    case IconPack::Pixel:
        break;
    }
    return sheet.take();
}

std::vector<std::byte> drawIconFile(IconPack pack, const IconColors& colors, IconSubject subject)
{
    std::vector<std::byte> file;
    word(file, 0, 2);
    word(file, 1, 2);
    word(file, static_cast<std::uint32_t>(kSizes.size()), 2);
    const auto maskBytes = [](int side) { return ((side + 31) / 32) * 4 * side; };
    std::uint32_t offset = 6 + (16 * static_cast<std::uint32_t>(kSizes.size()));
    for (const int side : kSizes)
    {
        const auto bytes = static_cast<std::uint32_t>(40 + (side * side * 4) + maskBytes(side));
        word(file, static_cast<std::uint32_t>(side) & 0xFFU, 1); // 256 is written 0
        word(file, static_cast<std::uint32_t>(side) & 0xFFU, 1);
        word(file, 0, 2);
        word(file, 1, 2);
        word(file, 32, 2);
        word(file, bytes, 4);
        word(file, offset, 4);
        offset += bytes;
    }
    file.reserve(offset);
    for (const int side : kSizes)
    {
        const auto pixels = drawIconPicture(pack, colors, subject, side);
        word(file, 40, 4);
        word(file, static_cast<std::uint32_t>(side), 4);
        word(file, static_cast<std::uint32_t>(side * 2), 4); // the picture and its mask
        word(file, 1, 2);
        word(file, 32, 2);
        for (int i = 0; i < 6; ++i)
        {
            word(file, 0, 4);
        }
        for (int y = side - 1; y >= 0; --y)
        {
            for (int x = 0; x < side; ++x)
            {
                const std::uint8_t* const p =
                    &pixels[((static_cast<std::size_t>(y) * static_cast<std::size_t>(side)) +
                             static_cast<std::size_t>(x)) *
                            4];
                file.push_back(static_cast<std::byte>(p[2]));
                file.push_back(static_cast<std::byte>(p[1]));
                file.push_back(static_cast<std::byte>(p[0]));
                file.push_back(static_cast<std::byte>(p[3]));
            }
        }
        file.insert(file.end(), static_cast<std::size_t>(maskBytes(side)), std::byte{0});
    }
    return file;
}

} // namespace rmw::domain
