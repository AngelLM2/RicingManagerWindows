#include "Pictures.hpp"

#include <initializer_list>
#include <utility>

namespace rmw::art
{
namespace
{

constexpr Color kWhite = hex(0xFFFFFF);

constexpr RoundRect kSheet{0, 0, kWide, kHigh, 0};

void sky(Canvas& canvas, Color top, Color bottom)
{
    canvas.fill(kSheet, {{0, 0}, {0, kHigh}, {{0, top}, {1, bottom}}});
}

// A piece of paper over what is under it.
void sheet(Canvas& canvas, const Shape& shape, const Paint& paint, float blur, Color shade)
{
    canvas.shadow(shape, blur, shade);
    canvas.fill(shape, paint);
}

// A closed curve around `center`: `radius` gives its distance at an angle.
template <class Radius>
Polygon around(Point center, const Radius& radius, int points = 360)
{
    Polygon shape;
    shape.reserve(static_cast<std::size_t>(points));
    for (int i = 0; i < points; ++i)
    {
        const float angle = kTau * static_cast<float>(i) / static_cast<float>(points);
        const float r = radius(angle);
        shape.push_back({center.x + (r * std::cos(angle)), center.y + (r * std::sin(angle))});
    }
    return shape;
}

// Everything under the line `height(x)`.
template <class Height>
Polygon under(const Height& height)
{
    Polygon shape{{-40, kHigh + 60}};
    for (float x = -40; x <= kWide + 40; x += 6)
    {
        shape.push_back({x, height(x)});
    }
    shape.push_back({kWide + 40, kHigh + 60});
    return shape;
}

// 1 when open; shut for a moment around each time of `blinks` (in the loop's 0..1).
float openness(float t, std::initializer_list<float> blinks)
{
    constexpr float kHalf = 0.011F; // of the loop: an eighth of a second each way in 12 s
    float open = 1;
    for (const float at : blinks)
    {
        const float away = std::abs(t - at) / kHalf;
        open = std::min(open, away >= 1 ? 1.0F : 0.5F - (0.5F * std::cos(kPi * away)));
    }
    return open;
}

// Two eyes looking straight ahead, moved by `look`.
void eyes(Canvas& canvas, Point center, float apart, float width, float height, float open, Point look, Color color)
{
    const float tall = std::max(width * 0.2F, height * open);
    for (const float side : {-1.0F, 1.0F})
    {
        canvas.fill(RoundRect{center.x + look.x + (side * apart / 2) - (width / 2), center.y + look.y - (tall / 2), width, tall,
                              std::min(width, tall) / 2},
                    flat(color));
    }
}

// 0 to 1 and back, with soft ends, between `from` and `to` of the loop.
float moment(float t, float from, float to)
{
    constexpr float kEase = 0.03F;
    const auto smooth = [](float x) {
        x = std::clamp(x, 0.0F, 1.0F);
        return x * x * (3 - (2 * x));
    };
    return smooth((t - from) / kEase) * smooth((to - t) / kEase);
}

} // namespace

void drawTokyo(Canvas& canvas, float t)
{
    sky(canvas, hex(0x12131C), hex(0x1C1E2E));
    const Point center{kWide * 0.70F, kHigh * 1.02F};
    constexpr std::array kRadii{1180.0F, 960.0F, 760.0F, 580.0F, 420.0F, 280.0F, 160.0F};
    constexpr std::array kColors{hex(0x1B1D2C), hex(0x252A45), hex(0x34406F), hex(0x4F68B4),
                                 hex(0x7AA2F7), hex(0xB9A6FA), hex(0xF3C6E4)};
    for (std::size_t i = 0; i < kRadii.size(); ++i)
    {
        // One breath goes out from the moon, ring by ring.
        const float r = kRadii[i] * (1 + (0.018F * std::sin((kTau * t) + (static_cast<float>(i) * 0.7F))));
        const Color c = kColors[i];
        const Ellipse ring{center, r, r};
        sheet(canvas, ring,
              {{center.x - (r * 0.5F), center.y - r},
               {center.x + (r * 0.7F), center.y + (r * 0.1F)},
               {{0, mix(c, kWhite, 0.10F)}, {0.55F, c}, {1, mix(c, hex(0x0E0F18), i < 4 ? 0.5F : 0.12F)}}},
              34, hex(0x07080E, 0.55F));
    }
}

void drawDiva(Canvas& canvas, float t)
{
    canvas.fill(kSheet, flat(hex(0x0B1026)));
    constexpr std::array kColors{hex(0x101738), hex(0x173A5E), hex(0x1E8C93), hex(0x2CD5C4), hex(0x6F8BEB),
                                 hex(0x7B5CFF), hex(0xC04FD0), hex(0xFF4FA3), hex(0x5A1F5C), hex(0x141030)};
    for (std::size_t i = 0; i < kColors.size(); ++i)
    {
        const auto n = static_cast<float>(i);
        const float left = kWide * (-0.02F + (0.104F * n));
        Polygon fold;
        for (float y = -40; y <= kHigh + 60; y += 6)
        {
            const float down = y / kHigh;
            const float sway = 26 * down * std::sin((kTau * t) - (down * 2.2F) + (n * 0.5F));
            fold.push_back({left + (130 * std::sin((down * 2.6F) + (n * 0.32F))) + (70 * std::sin((down * 5) + (n * 0.5F))) + sway, y});
        }
        fold.push_back({kWide + 400, kHigh + 60});
        fold.push_back({kWide + 400, -40});
        const Color c = kColors[i];
        sheet(canvas, fold,
              {{left - 60, 0}, {left + 330, 150}, {{0, mix(c, kWhite, 0.16F)}, {0.45F, c}, {1, mix(c, hex(0x080B1E), 0.62F)}}}, 34,
              hex(0x050713, 0.6F));
    }
    canvas.fill(kSheet, {{0, kHigh * 0.45F}, {0, kHigh}, {{0, hex(0x0B1026, 0)}, {1, hex(0x0B1026, 0.62F)}}});
}

void drawSakura(Canvas& canvas, float /*t*/)
{
    sky(canvas, hex(0xFBEDE6), hex(0xFAF4ED));
    canvas.fill(Ellipse{{kWide * 0.68F, kHigh * 0.40F}, 210, 210},
                {{0, kHigh * 0.2F}, {0, kHigh * 0.6F}, {{0, hex(0xF2B5AC)}, {1, hex(0xD7827E)}}});
    constexpr std::array kColors{hex(0xF6DCD5), hex(0xEBBFBB), hex(0xD99A9C), hex(0xB9788E), hex(0x8D6A92), hex(0x5F5A84)};
    for (std::size_t i = 0; i < kColors.size(); ++i)
    {
        const auto n = static_cast<float>(i);
        const float top = kHigh * (0.50F + (0.095F * n));
        const Color c = kColors[i];
        sheet(canvas, under([&](float x) {
                  const float along = x / kWide;
                  return top - (kHigh * (0.085F - (0.006F * n)) * std::sin((along * 3.6F) + (n * 1.25F))) -
                         (kHigh * 0.03F * std::sin((along * 7.5F) + (n * 2.1F)));
              }),
              {{0, top - 110}, {0, top + 190}, {{0, mix(c, kWhite, 0.28F)}, {0.5F, c}, {1, mix(c, hex(0x5F5A84), 0.18F)}}}, 18,
              hex(0x6B4A66, 0.22F));
    }
}

void drawMocha(Canvas& canvas, float /*t*/)
{
    sky(canvas, hex(0x1A1A29), hex(0x2A2840));
    struct Hill
    {
        float x;
        float width;
        float top;
        Color color;
    };
    constexpr std::array kHills{Hill{-60, 760, 520, hex(0x54507A)},  Hill{1290, 760, 440, hex(0x6B5D93)},
                                Hill{330, 900, 650, hex(0x94E2D5)},  Hill{1010, 1100, 720, hex(0xFAB387)},
                                Hill{560, 860, 560, hex(0xCBA6F7)},  Hill{-160, 860, 800, hex(0xF5C2E7)}};
    for (const Hill& hill : kHills)
    {
        const Color c = hill.color;
        sheet(canvas, RoundRect{hill.x, hill.top, hill.width, 900, 300},
              {{0, hill.top}, {0, hill.top + 620}, {{0, mix(c, kWhite, 0.18F)}, {0.35F, c}, {1, mix(c, hex(0x1E1E2E), 0.35F)}}}, 34,
              hex(0x0C0C16, 0.5F));
    }
    eyes(canvas, {1070, 754}, 190, 64, 128, 1, {}, hex(0x1E1E2E));
}

void drawBlink(Canvas& canvas, float t)
{
    sky(canvas, hex(0x3A3A44), hex(0x1E1E24));
    struct One
    {
        float x;
        float width;
        float top;
        float eye;         // the width of an eye; the rest follows
        float breath;      // when it breathes in
        std::array<float, 3> blinks;
        float glance;      // how far it looks aside, at its moment
        float from;
        float to;
    };
    constexpr std::array kOnes{
        One{1500, 520, 560, 34, 0.1F, {0.12F, 0.47F, 0.80F}, -26, 0.30F, 0.55F},
        One{70, 460, 590, 30, 0.6F, {0.22F, 0.58F, 0.93F}, 24, 0.33F, 0.52F},
        One{1262, 380, 750, 26, 0.35F, {0.08F, 0.40F, 0.72F}, -18, 0.62F, 0.78F},
        One{322, 420, 740, 28, 0.85F, {0.31F, 0.35F, 0.88F}, 22, 0.60F, 0.80F},
        One{690, 640, 470, 52, 0.0F, {0.05F, 0.50F, 0.54F}, 0, 0, 0},
    };
    for (const One& one : kOnes)
    {
        const float top = one.top + (7 * std::sin(kTau * (t + one.breath)));
        const float radius = one.width * 0.36F;
        sheet(canvas, RoundRect{one.x, top, one.width, 900, radius},
              {{0, top}, {0, top + 420}, {{0, hex(0x1D1D23)}, {0.2F, hex(0x121216)}, {1, hex(0x08080A)}}}, 40, hex(0x000000, 0.55F));
        eyes(canvas, {one.x + (one.width / 2), top + (one.width * 0.34F)}, one.eye * 3.1F, one.eye, one.eye * 2.1F,
             openness(t, {one.blinks[0], one.blinks[1], one.blinks[2]}), {one.glance * moment(t, one.from, one.to), 0}, hex(0xF7F7FA));
    }
}

void drawFjord(Canvas& canvas, float /*t*/)
{
    sky(canvas, hex(0x3B4860), hex(0x8FB6CC));
    canvas.fill(Ellipse{{1330, 330}, 128, 128}, {{0, 200}, {0, 460}, {{0, hex(0xF7F9FC)}, {1, hex(0xD8E6EE)}}});
    struct Peak
    {
        float x;
        float y;
        float left;  // how far its feet go
        float right;
        float fold;  // where the lit side ends, at the foot
    };
    struct Range
    {
        Color color;
        std::vector<Peak> peaks;
    };
    const std::array<Range, 4> ranges{
        Range{hex(0x88B4CC), {{260, 470, 620, 560, -60}, {900, 520, 520, 560, 40}, {1700, 440, 640, 520, -80}}},
        Range{hex(0x6890B4), {{560, 540, 620, 640, 70}, {1330, 590, 560, 560, -50}, {-20, 640, 500, 560, 40}, {1960, 620, 520, 400, -60}}},
        Range{hex(0x4A6A92), {{180, 660, 560, 640, 50}, {980, 640, 620, 640, -90}, {1640, 690, 560, 600, 60}}},
        Range{hex(0x2E3F5C), {{620, 830, 760, 700, -70}, {1380, 800, 760, 860, 90}, {-80, 860, 500, 620, 30}}},
    };
    for (const Range& range : ranges)
    {
        const Color c = range.color;
        for (const Peak& peak : range.peaks)
        {
            const Point top{peak.x, peak.y};
            const float foot = kHigh + 60;
            const Paint lit{{0, peak.y}, {0, kHigh}, {{0, mix(c, hex(0xB9DCF0), 0.42F)}, {0.6F, mix(c, hex(0xB9DCF0), 0.08F)}, {1, c}}};
            const Paint dark{{0, peak.y}, {0, kHigh}, {{0, mix(c, hex(0x1D2636), 0.12F)}, {1, mix(c, hex(0x1D2636), 0.34F)}}};
            sheet(canvas, Polygon{top, {peak.x + peak.right, foot}, {peak.x - peak.left, foot}}, lit, 30, hex(0x18202E, 0.35F));
            // The side away from the light, with one fold in it.
            const float half = peak.y + ((foot - peak.y) * 0.42F);
            canvas.fill(Polygon{top, {peak.x + peak.right, foot}, {peak.x + peak.fold, foot}, {peak.x + (peak.fold * 0.2F) + 46, half},
                                {peak.x - 26, peak.y + ((half - peak.y) * 0.55F)}},
                        dark);
        }
    }
}

void drawMatcha(Canvas& canvas, float /*t*/)
{
    sky(canvas, hex(0xF6F5E7), hex(0xEDF0D8));
    constexpr std::array kColors{hex(0xE3E9C8), hex(0xCEDBA8), hex(0xB3C985), hex(0x93B265), hex(0x74984C), hex(0x567B3A), hex(0x3E6130)};
    // Two fields, each step smaller and a little off the one under it.
    struct Field
    {
        Point center;
        Point drift;
        float radius;
        float turn;
    };
    for (const Field& field : {Field{{1760, 1010}, {16, 22}, 1010, 0.6F}, Field{{120, 1120}, {-12, 18}, 1000, 2.1F}})
    {
        for (std::size_t i = 0; i < kColors.size(); ++i)
        {
            const auto n = static_cast<float>(i);
            const float size = field.radius * (1 - (0.128F * n));
            const Point center{field.center.x + (field.drift.x * n), field.center.y + (field.drift.y * n)};
            const Color c = kColors[i];
            sheet(canvas, around(center, [&](float angle) {
                      return size * (1 + (0.085F * std::sin((angle * 3) + field.turn + (n * 0.22F))) +
                                     (0.04F * std::sin((angle * 5) - (n * 0.35F))));
                  }),
                  {{center.x - size, center.y - size}, {center.x + (size * 0.4F), center.y}, {{0, mix(c, kWhite, 0.24F)}, {1, c}}}, 20,
                  hex(0x3B4A22, 0.24F));
        }
    }
    // The cup, from above.
    const Point cup{930, 430};
    sheet(canvas, Ellipse{cup, 190, 190}, {{cup.x - 140, cup.y - 190}, {cup.x + 140, cup.y + 190}, {{0, hex(0xFFFFFF)}, {1, hex(0xE6E5D6)}}}, 34,
          hex(0x3B4A22, 0.34F));
    canvas.fill(Ellipse{cup, 162, 162}, {{cup.x - 110, cup.y - 160}, {cup.x + 110, cup.y + 160}, {{0, hex(0x4F7234)}, {1, hex(0x7FA653)}}});
    canvas.fill(Ellipse{{cup.x + 4, cup.y + 7}, 152, 152},
                {{cup.x - 110, cup.y - 150}, {cup.x + 110, cup.y + 150}, {{0, hex(0x86AD58)}, {1, hex(0xA6C772)}}});
    eyes(canvas, cup, 78, 22, 46, 1, {}, hex(0x36502A));
}

void drawEmber(Canvas& canvas, float t)
{
    sky(canvas, hex(0x1D2021), hex(0x2B2522));
    constexpr std::array kColors{hex(0x4A2B25), hex(0x8F2F24), hex(0xD8402F), hex(0xFE8019), hex(0xFABD2F), hex(0xF3DFA2)};
    constexpr int kCount = 15;
    constexpr float kEach = kWide / kCount;
    for (int i = 0; i < kCount; ++i)
    {
        const auto n = static_cast<float>(i);
        const float along = n / (kCount - 1);
        // A long wave across, and each one's own rise and fall.
        const float height = 330 + (250 * std::sin((along * 4.4F) - 0.9F)) + (95 * std::sin((along * 11) + 0.6F)) +
                             (46 * std::sin((kTau * t) + (n * 0.75F)));
        const float top = kHigh - std::max(130.0F, height);
        const Color c = ramp(kColors, 0.08F + (0.84F * (0.5F + (0.5F * std::sin((along * 4.4F) - 0.9F)))));
        sheet(canvas, RoundRect{kEach * n, top, kEach + 1, kHigh + 200 - top, kEach / 2},
              {{0, top}, {0, top + 640}, {{0, mix(c, kWhite, 0.18F)}, {0.25F, c}, {1, mix(c, hex(0x5A1A12), 0.78F)}}}, 26,
              hex(0x0E0B0A, 0.5F));
    }
}

void drawLilac(Canvas& canvas, float /*t*/)
{
    sky(canvas, hex(0xFBF9FF), hex(0xEFEAFB));
    const Point center{1290, 590};
    const auto petals = [&](int count, float length, float width, float turn, std::span<const Color> colors) {
        for (int i = 0; i < count; ++i)
        {
            const float part = static_cast<float>(i) / static_cast<float>(count);
            const float angle = (kTau * part) + turn;
            const Point axis{std::cos(angle), std::sin(angle)};
            Polygon petal;
            for (int k = 0; k < 120; ++k)
            {
                const float a = kTau * static_cast<float>(k) / 120;
                // Narrow at the middle of the flower, round at the tip.
                const float along = length * (0.5F + (0.5F * std::cos(a)));
                const float side = (width / 2) * std::sin(a) * std::pow(0.12F + (0.88F * along / length), 0.7F);
                petal.push_back({center.x + (axis.x * along) - (axis.y * side), center.y + (axis.y * along) + (axis.x * side)});
            }
            const Color c = ramp(colors, 0.5F - (0.5F * std::cos(kTau * part)));
            sheet(canvas, petal,
                  {center, {center.x + (axis.x * length), center.y + (axis.y * length)}, {{0.1F, mix(c, hex(0x8A5FD0), 0.34F)}, {1, mix(c, kWhite, 0.30F)}}},
                  24, hex(0x4A3A8C, 0.26F));
        }
    };
    constexpr std::array kOuter{hex(0xC9B8F5), hex(0xA78BEA), hex(0xE7A9DC)};
    constexpr std::array kInner{hex(0xF3B4C6), hex(0xFFD0B5), hex(0xB79CF2)};
    petals(11, 760, 400, 0.2F, kOuter);
    petals(9, 430, 270, 0.55F, kInner);
    sheet(canvas, Ellipse{center, 104, 104}, {{center.x - 70, center.y - 100}, {center.x + 70, center.y + 100}, {{0, hex(0xFFF6E3)}, {1, hex(0xFFD98F)}}}, 22,
          hex(0x4A3A8C, 0.32F));
    eyes(canvas, center, 58, 17, 36, 1, {}, hex(0x3C3266));
}

void drawFace(Canvas& canvas, Point at, float size)
{
    const float unit = size / 96;
    // A rim, so the tile shows on a black taskbar too.
    const float rim = 1.8F * unit;
    for (const auto& [off, color] : {std::pair{0.0F, hex(0x3C3C46)}, std::pair{rim, hex(0x07080D)}})
    {
        const float dome = (54 * unit) - (2 * off);
        for (const float x : {0.0F, 42.0F})
        {
            canvas.fill(RoundRect{at.x + (x * unit) + off, at.y + (2 * unit) + off, dome, dome, dome / 2}, flat(color));
        }
        // Under the domes: straight sides, then round feet.
        canvas.fill(RoundRect{at.x + off, at.y + (29 * unit), size - (2 * off), 42 * unit, 0}, flat(color));
        canvas.fill(RoundRect{at.x + off, at.y + (48 * unit), size - (2 * off), (46 * unit) - off, (23 * unit) - off}, flat(color));
    }
    // (Each alone: one of them is the star Mira.)
    eyes(canvas, {at.x + (27 * unit), at.y + (53 * unit)}, 0, 17 * unit, 41 * unit, 1, {}, kWhite);
    eyes(canvas, {at.x + (69 * unit), at.y + (53 * unit)}, 0, 17 * unit, 41 * unit, 1, {}, hex(0xFF9450));
}

} // namespace rmw::art
