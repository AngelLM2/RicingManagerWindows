#include "Scenes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <numbers>
#include <tuple>
#include <vector>

namespace rmw::paint
{
namespace
{

float lengthOf(float x, float y) noexcept
{
    return std::sqrt((x * x) + (y * y));
}

// ---- a lake by moonlight
// -----------------------------------------------------------------------------------

void paintLake(Sheet& sheet)
{
    const float wide = sheet.wide();
    constexpr float kShore = 0.605F; // where the water begins
    const At moon{wide * 0.655F, 0.235F};
    constexpr float kMoon = 0.060F;

    // The sky, from the deep of the night to what is left of the day.
    constexpr std::array<Tone, 6> kSky = {{{0.00F, hex(0x0A1033)},
                                           {0.20F, hex(0x18205A)},
                                           {0.36F, hex(0x3A3484)},
                                           {0.48F, hex(0x7C4F9C)},
                                           {0.56F, hex(0xC9749F)},
                                           {0.61F, hex(0xF5A79A)}}};
    sheet.each([&](At p, Rgb& color) {
        color = ramp(kSky, p.y + (cloudy(p.x * 1.6F, p.y * 3.0F, 4, 3U) * 0.018F));
        // The river of stars.
        const float across = (p.y - 0.06F) - ((wide * 0.62F - p.x) * 0.42F);
        const float river = std::exp(-across * across / 0.010F);
        const float dust = 0.55F + (0.9F * cloudy(p.x * 5.0F, p.y * 7.0F, 5, 11U));
        color = screen(color, hex(0x8FA0F0), river * clamp01(dust) * 0.36F * smooth(0.46F, 0.12F, p.y));
        color = mix(color, hex(0x0D1238),
                    river * smooth(0.10F, 0.45F, cloudy((p.x * 6.0F) + 9.0F, p.y * 9.0F, 5, 19U)) * 0.35F *
                        smooth(0.4F, 0.1F, p.y));
    });
    // Shooting by, once.
    sheet.each(
        [&](At p, Rgb& color) {
            const At a{wide * 0.235F, 0.115F};
            const At b{wide * 0.335F, 0.185F};
            const float along = clamp01((((p.x - a.x) * (b.x - a.x)) + ((p.y - a.y) * (b.y - a.y))) /
                                        (((b.x - a.x) * (b.x - a.x)) + ((b.y - a.y) * (b.y - a.y))));
            const float away = fromStroke(p, a, b, 0.0001F, 0.0013F);
            color = screen(color, {0.9F, 0.95F, 1.0F},
                           std::exp(-std::max(away, 0.0F) / 0.0011F) * along * along * 0.9F);
        },
        wide * 0.2F, 0.08F, wide * 0.36F, 0.22F);

    const Sheet sky = sheet;

    // The moon, and the light around it.
    glow(sheet, moon, 0.62F, hex(0x8C8CE8), 0.42F);
    glow(sheet, moon, 0.24F, hex(0xFFE7D0), 0.50F);
    sheet.each(
        [&](At p, Rgb& color) {
            const float away = fromCircle(p, moon, kMoon);
            const float solid = cover(away, sheet.pixel());
            if (solid > 0.0F)
            {
                const At q{(p.x - moon.x) / kMoon, (p.y - moon.y) / kMoon};
                const float seas =
                    smooth(0.05F, 0.42F, cloudy((q.x * 1.25F) + 4.0F, (q.y * 1.25F) + 1.7F, 4, 41U));
                const float round = 1.0F - (0.12F * ((q.x * q.x) + (q.y * q.y)));
                color = mix(color, mix(hex(0xFFF6E2), hex(0xE3CDC8), seas * 0.62F) * round, solid);
            }
        },
        moon.x - 0.07F, moon.y - 0.07F, moon.x + 0.07F, moon.y + 0.07F);

    // Long clouds near the ground, lit from above.
    sheet.each(
        [&](At p, Rgb& color) {
            for (int i = 0; i < 3; ++i)
            {
                const float y = 0.405F + (static_cast<float>(i) * 0.062F);
                const float n =
                    cloudy((p.x * (1.5F + (static_cast<float>(i) * 0.5F))) + (static_cast<float>(i) * 9.3F),
                           p.y * 12.0F, 5, 61U + static_cast<std::uint32_t>(i));
                const float thick = 0.030F * smooth(-0.12F, 0.50F, n);
                const float from = (p.y - y - (n * 0.012F)) / std::max(thick, 1e-4F);
                const float solid = smooth(1.0F, 0.2F, std::abs(from)) * smooth(-0.05F, 0.18F, n);
                const float nearMoon = std::exp(-lengthOf(p.x - moon.x, (p.y - moon.y) * 1.3F) * 2.4F);
                const Rgb lit = mix(hex(0xE79BB0), hex(0xFFE2CC), nearMoon);
                const Rgb shade = mix(hex(0x5B4690), hex(0xA76AA0), static_cast<float>(i) * 0.4F);
                color = mix(color, mix(lit, shade, smooth(-0.9F, 0.55F, from)), solid * 0.78F);
            }
        },
        0.0F, 0.36F, wide, 0.60F);

    // Mountains behind mountains, the far ones already the color of the air.
    struct Range
    {
        float foot, high, rough;
        Rgb lit, shade;
        float haze;
        std::uint32_t seed;
    };
    const std::array<Range, 4> ranges = {
        {{0.600F, 0.230F, 1.15F, hex(0xCFA9D8), hex(0x6D5AA8), 0.46F, 101U},
         {0.605F, 0.165F, 1.90F, hex(0x9A86C8), hex(0x48408C), 0.30F, 137U},
         {0.607F, 0.105F, 3.10F, hex(0x5C5AA0), hex(0x2A2A66), 0.18F, 151U},
         {0.609F, 0.052F, 6.20F, hex(0x2C3270), hex(0x151A47), 0.05F, 173U}}};
    for (const Range& range : ranges)
    {
        const auto ridge = [&](float x) {
            const float slow = 0.62F + (0.55F * cloudy(x * range.rough * 0.8F, 1.3F, 3, range.seed));
            const float crest = folded(x * range.rough * 1.9F, 0.7F, 6, range.seed + 1U);
            return range.foot - (range.high * slow * (0.28F + (0.90F * crest)));
        };
        sheet.each(
            [&](At p, Rgb& color) {
                const float top = ridge(p.x);
                const float solid = cover(top - p.y, sheet.pixel() * 1.2F);
                if (solid <= 0.0F)
                {
                    return;
                }
                // Its slopes: ribs that run down from the crest, one side to the moon.
                const float down = p.y - top;
                const float rib = folded((p.x + (down * 0.55F)) * range.rough * 9.0F,
                                         down * range.rough * 3.6F, 4, range.seed + 7U) -
                                  folded(((p.x + 0.004F) + (down * 0.55F)) * range.rough * 9.0F,
                                         down * range.rough * 3.6F, 4, range.seed + 7U);
                const float side = (ridge(p.x + 0.006F) - ridge(p.x - 0.006F)) * 34.0F;
                const float lit =
                    smooth(-0.55F, 0.60F, (rib * 7.5F) + (side * (p.x < moon.x ? 0.5F : -0.5F)) + 0.02F);
                Rgb tone = mix(range.shade, range.lit, lit);
                // Snow holds on the highest of the far ones.
                const float snow =
                    smooth(0.055F, 0.0F, down + (cloudy(p.x * 22.0F, p.y * 22.0F, 3, 9U) * 0.030F)) *
                    smooth(0.44F, 0.38F, top);
                tone = mix(tone, mix(hex(0x9E92D6), hex(0xFFF0E6), lit), snow);
                const float mist =
                    clamp01((range.haze * 0.4F) +
                            smooth(range.high * 0.95F, 0.0F, range.foot - p.y) * (range.haze + 0.18F));
                tone = mix(tone, hex(0xE59AAE), mist);
                color = mix(color, tone, solid);
            },
            0.0F, 0.2F, wide, kShore + 0.01F);
    }
    // Firs along the far shore.
    sheet.each(
        [&](At p, Rgb& color) {
            const float n = folded(p.x * 60.0F, 0.0F, 2, 211U);
            const float tall = 0.012F + (0.020F * smooth(-0.3F, 0.5F, cloudy(p.x * 3.0F, 5.0F, 3, 212U)) * n);
            color = mix(color, hex(0x10143C), cover(kShore - tall - p.y, sheet.pixel() * 1.5F));
        },
        0.0F, 0.55F, wide, kShore + 0.004F);
    // Mist over the water.
    sheet.each(
        [&](At p, Rgb& color) {
            const float n = cloudy(p.x * 2.4F, p.y * 26.0F, 5, 221U);
            const float k = std::exp(-std::pow((p.y - 0.596F) / 0.026F, 2.0F)) * (0.55F + (0.6F * n));
            color = mix(color, hex(0xF0B4BE), clamp01(k) * 0.62F);
        },
        0.0F, 0.52F, wide, 0.68F);

    // The lake: all of that upside down, broken by small waves, bluer the nearer it is.
    const Sheet above = sheet;
    sheet.each(
        [&](At p, Rgb& color) {
            const float near = (p.y - kShore) / (1.0F - kShore);
            const float wave =
                cloudy(p.x * lerp(16.0F, 5.0F, near), p.y * lerp(190.0F, 46.0F, near), 4, 301U);
            const float slow = cloudy(p.x * 2.2F, p.y * 24.0F, 3, 307U);
            const float x = p.x + (((wave * 0.018F) + (slow * 0.016F)) * lerp(0.35F, 1.4F, near));
            const float y = kShore - ((p.y - kShore) * 1.02F) + (wave * 0.050F * lerp(0.25F, 1.0F, near));
            Rgb seen = above.at(x, std::min(y, kShore - 0.002F));
            seen = mix(seen, hex(0x1B2A78), lerp(0.16F, 0.62F, near));
            seen = seen * lerp(0.95F, 0.70F, near);
            // The crests of the waves take the light of the sky.
            seen = screen(seen, hex(0x8D8BE0), smooth(0.24F, 0.55F, wave) * 0.22F);
            // The moon's road.
            const float off = std::abs(p.x - moon.x + (slow * 0.02F));
            const float road = std::exp(-off * off / lerp(0.0016F, 0.022F, near));
            const float shards =
                smooth(0.02F, 0.34F,
                       cloudy(p.x * lerp(34.0F, 11.0F, near), p.y * lerp(330.0F, 100.0F, near), 3, 311U));
            seen = screen(seen, hex(0xFFE3C8), road * shards * lerp(0.95F, 0.62F, near));
            color = seen;
        },
        0.0F, kShore, wide, 1.0F);
    // Where the land ends, a line of light.
    sheet.each(
        [&](At p, Rgb& color) {
            color = screen(color, hex(0xFFD0C4), std::exp(-std::abs(p.y - kShore) / 0.0022F) * 0.30F);
        },
        0.0F, kShore - 0.02F, wide, kShore + 0.02F);

    // This side of it: a bank with firs at both ends, a landing stage, and who came to see the moon.
    const Rgb ink = hex(0x070A24);
    const auto bank = [&](float x) {
        const float left = smooth(wide * 0.40F, 0.0F, x);
        const float right = smooth(wide * 0.78F, wide, x);
        return 1.02F - (0.150F * left * left) - (0.175F * right * right) +
               (cloudy(x * 6.0F, 2.0F, 4, 401U) * 0.010F);
    };
    const TreeLook firs{ink, hex(0x2B3C86), {0.7F, -0.8F}};
    const std::array<std::array<float, 3>, 13> trees = {{{0.020F, 0.93F, 0.64F},
                                                         {0.105F, 0.90F, 0.47F},
                                                         {0.185F, 0.915F, 0.55F},
                                                         {0.262F, 0.925F, 0.33F},
                                                         {0.330F, 0.945F, 0.24F},
                                                         {0.405F, 0.965F, 0.16F},
                                                         {0.985F, 0.90F, 0.62F},
                                                         {0.930F, 0.915F, 0.42F},
                                                         {0.875F, 0.935F, 0.30F},
                                                         {0.835F, 0.955F, 0.19F},
                                                         {0.055F, 0.98F, 0.40F},
                                                         {0.965F, 0.985F, 0.38F},
                                                         {0.225F, 0.985F, 0.27F}}};
    std::uint32_t seed = 500U;
    for (const auto& tree : trees)
    {
        const float x = tree[0] < 0.5F ? tree[0] : tree[0] * wide;
        paintFir(sheet, {x, tree[1]}, tree[2], firs, ++seed);
    }
    sheet.each(
        [&](At p, Rgb& color) {
            // Grass on its edge.
            const float blades = folded(p.x * 150.0F, 0.4F, 2, 409U) * 0.020F *
                                 (0.4F + chance(static_cast<std::int32_t>(p.x * 300.0F), 3, 9U));
            const float top = bank(p.x) - blades;
            const float solid = cover(top - p.y, sheet.pixel() * 1.5F);
            const float lit = smooth(0.022F, 0.0F, p.y - top) * 0.55F;
            color = mix(color, mix(ink, hex(0x38489A), lit), solid);
        },
        0.0F, 0.78F, wide, 1.0F);
    // The stage: boards going out from the bank over the water, on posts, and a lantern at its end.
    const At near1{wide * 0.120F, 1.005F};
    const At far1{wide * 0.4500F, 0.8780F};
    const At far2{wide * 0.4780F, 0.8860F};
    const At near2{wide * 0.232F, 1.005F};
    const std::array<At, 4> boards = {{near1, far1, far2, near2}};
    for (const float along : {0.30F, 0.62F, 0.985F})
    {
        const At foot{lerp(near2.x, far2.x, along) - 0.004F, lerp(near2.y, far2.y, along)};
        const float thick = lerp(0.0052F, 0.0030F, along);
        sheet.each(
            [&](At p, Rgb& color) {
                color = mix(color, ink,
                            cover(fromBox(p, {foot.x, foot.y + 0.030F}, thick, 0.034F), sheet.pixel()));
            },
            foot.x - 0.02F, foot.y - 0.01F, foot.x + 0.02F, foot.y + 0.07F);
    }
    const At lantern{wide * 0.4705F, 0.8050F};
    sheet.each(
        [&](At p, Rgb& color) {
            const float solid = cover(fromPolygon(p, boards), sheet.pixel());
            // How far along it is: the seams come closer and closer.
            const float along = clamp01((near1.y - p.y) / (near1.y - far1.y));
            const float seam = std::abs(std::fmod(std::pow(along, 1.35F) * 26.0F, 1.0F) - 0.5F) * 2.0F;
            const float board = chance(static_cast<std::int32_t>(std::pow(along, 1.35F) * 26.0F), 7, 77U);
            Rgb wood = mix(hex(0x34387E), hex(0x5E5FB2),
                           (board * 0.6F) + (0.35F * cloudy(p.x * 40.0F, p.y * 9.0F, 3, 78U)));
            wood = mix(wood, hex(0x14173F), smooth(0.80F, 0.98F, seam) * 0.9F);
            const float warm = std::exp(-lengthOf(p.x - lantern.x, (p.y - 0.885F) * 2.6F) * 13.0F);
            wood = screen(wood, hex(0xFFB066), warm * 0.75F);
            color = mix(color, wood, solid);
            // Its thick front.
            const float under = p.y - lerp(near2.y, far2.y, clamp01((p.x - near2.x) / (far2.x - near2.x)));
            const float front = smooth(-0.0005F, 0.0005F, under) * smooth(0.0085F, 0.0075F, under) *
                                smooth(near2.x - 0.002F, near2.x, p.x) * smooth(far2.x + 0.001F, far2.x, p.x);
            color = mix(color, hex(0x10123A), front);
        },
        wide * 0.10F, 0.86F, wide * 0.49F, 1.0F);
    // The lantern's light on the water.
    sheet.each(
        [&](At p, Rgb& color) {
            const float shards = smooth(0.0F, 0.32F, cloudy(p.x * 26.0F, p.y * 190.0F, 3, 331U));
            const float off = (p.x - lantern.x - 0.012F) / 0.020F;
            color = screen(color, hex(0xFF9E55),
                           shards * std::exp(-off * off) * smooth(0.89F, 0.905F, p.y) *
                               smooth(1.0F, 0.91F, p.y) * 0.85F);
        },
        lantern.x - 0.05F, 0.89F, lantern.x + 0.08F, 1.0F);
    sheet.each(
        [&](At p, Rgb& color) {
            float away =
                fromStroke(p, {lantern.x + 0.012F, 0.884F}, {lantern.x + 0.012F, 0.782F}, 0.0018F, 0.0015F);
            away = std::min(away, fromStroke(p, {lantern.x + 0.012F, 0.784F}, {lantern.x - 0.001F, 0.788F},
                                             0.0013F, 0.0011F));
            away = std::min(away, fromBox(p, {lantern.x, 0.7935F}, 0.0052F, 0.0014F, 0.001F));
            away = std::min(away, fromBox(p, {lantern.x, 0.8145F}, 0.0050F, 0.0013F, 0.001F));
            color = mix(color, ink, cover(away, sheet.pixel()));
            color = mix(color, hex(0xFFE3A8),
                        cover(fromBox(p, {lantern.x, 0.8040F}, 0.0040F, 0.0090F, 0.002F), sheet.pixel()));
        },
        lantern.x - 0.02F, 0.77F, lantern.x + 0.02F, 0.89F);
    glow(sheet, {lantern.x, 0.804F}, 0.115F, hex(0xFFA552), 0.62F);
    paintCat(sheet, {wide * 0.4360F, 0.8905F}, 0.078F, hex(0x090B26), hex(0xFFC79A), {0.7F, -0.6F}, 0.4F);

    bloom(sheet, 0.62F, 0.05F, 0.34F);
    brushed(sheet, 0.0034F);
    Sheet still = sky;
    brushed(still, 0.0034F);
    paintStars(sheet, still, 0.50F, 1100, 5U, 1.0F);
    finish(sheet, 0.34F, 1.08F, 0.022F);
}

// ---- a city in the rain
// ------------------------------------------------------------------------------------

struct Tower
{
    float left, right, top;
    float haze; // 0 near .. 1 far
    std::uint32_t seed;
};

// A building and its windows, some of them awake.
void paintTower(Sheet& sheet, const Tower& tower, Rgb wall, Rgb air, float foot, float windowHigh,
                float awake)
{
    const float width = tower.right - tower.left;
    const float cell = windowHigh * 1.75F;
    const float cellWide = windowHigh * lerp(1.0F, 1.9F, chance(3, 1, tower.seed));
    const int columns = std::max(2, static_cast<int>(width / cellWide));
    const float each = width / static_cast<float>(columns);
    constexpr std::array<Rgb, 6> kLights = {
        {hex(0xFFD58A), hex(0xFFB868), hex(0xFFE9B8), hex(0x9FE8FF), hex(0xFF9AC0), hex(0xFFDFA0)}};
    sheet.each(
        [&](At p, Rgb& color) {
            const float solid =
                cover(std::max({tower.left - p.x, p.x - tower.right, tower.top - p.y}), sheet.pixel());
            if (solid <= 0.0F)
            {
                return;
            }
            const float side = (p.x - tower.left) / width;
            Rgb tone = mix(wall * 1.18F, wall * 0.80F, side) *
                       (0.93F + (0.14F * noise(p.x * 60.0F, p.y * 20.0F, tower.seed)));
            tone = mix(tone, air, tower.haze * lerp(0.75F, 1.0F, smooth(tower.top, foot, p.y)));
            const int column = std::clamp(static_cast<int>((p.x - tower.left) / each), 0, columns - 1);
            const float down = p.y - tower.top - (cell * 0.7F);
            const int floor = static_cast<int>(std::floor(down / cell));
            if (floor >= 0)
            {
                const float wx =
                    std::abs(((p.x - tower.left) / each) - static_cast<float>(column) - 0.5F) * each;
                const float wy = std::abs((down / cell) - static_cast<float>(floor) - 0.5F) * cell;
                const float pane =
                    cover(std::max(wx - (each * 0.33F), wy - (windowHigh * 0.5F)), sheet.pixel());
                const float luck = chance(column, floor, tower.seed);
                // Whole floors sleep, and whole rows are up.
                const float mood = 0.5F + (0.9F * noise(static_cast<float>(column) * 0.35F,
                                                        static_cast<float>(floor) * 0.55F, tower.seed + 3U));
                const bool up = luck < awake * mood;
                const Rgb light =
                    kLights[static_cast<std::size_t>(chance(column, floor, tower.seed + 9U) * 5.99F)];
                const float strong = 0.55F + (0.45F * chance(floor, column, tower.seed + 4U));
                // Curtains, and somebody's lamp lower down.
                const float inside =
                    0.80F + (0.30F * smooth(-0.5F, 0.5F, (down / cell) - static_cast<float>(floor) - 0.5F));
                const Rgb glass = up ? light * (strong * inside) : mix(wall * 0.62F, hex(0x5A6BB8), 0.18F);
                tone = mix(tone, mix(glass, air, tower.haze * (up ? 0.45F : 1.0F)), pane);
            }
            color = mix(color, tone, solid);
        },
        tower.left - 0.002F, tower.top - 0.002F, tower.right + 0.002F, foot);
}

// A tube of neon along a line, and its light.
void paintNeon(Sheet& sheet, std::span<const At> line, float thick, Rgb color, bool closed = false)
{
    float left = 1e9F;
    float right = -1e9F;
    float top = 1e9F;
    float bottom = -1e9F;
    for (const At& p : line)
    {
        left = std::min(left, p.x);
        right = std::max(right, p.x);
        top = std::min(top, p.y);
        bottom = std::max(bottom, p.y);
    }
    const float reach = thick * 22.0F;
    sheet.each(
        [&](At p, Rgb& c) {
            float away = 1e9F;
            for (std::size_t i = 1; i < line.size(); ++i)
            {
                away = std::min(away, fromStroke(p, line[i - 1], line[i], thick, thick));
            }
            if (closed)
            {
                away = std::min(away, fromStroke(p, line.back(), line.front(), thick, thick));
            }
            c = screen(c, color, 0.55F * std::exp(-std::max(away, 0.0F) / (thick * 4.5F)));
            c = mix(c, mix(color, {1.0F, 1.0F, 1.0F}, 0.62F), cover(away, sheet.pixel()));
        },
        left - reach, top - reach, right + reach, bottom + reach);
}

void paintCity(Sheet& sheet)
{
    const float wide = sheet.wide();
    const Rgb air = hex(0x8B4C94);
    constexpr std::array<Tone, 5> kSky = {{{0.0F, hex(0x141238)},
                                           {0.24F, hex(0x2A2160)},
                                           {0.46F, hex(0x5A3480)},
                                           {0.62F, hex(0xA4568F)},
                                           {0.76F, hex(0xD9758F)}}};
    constexpr float kFoot = 0.800F; // the edge of this roof
    sheet.each([&](At p, Rgb& color) {
        color = ramp(kSky, p.y);
        // Low clouds with the city's light under them.
        const float n = cloudy(p.x * 1.7F, (p.y * 5.0F) + 2.0F, 6, 71U);
        const float thick = smooth(-0.18F, 0.42F, n);
        const float under = cloudy(p.x * 1.7F, ((p.y + 0.018F) * 5.0F) + 2.0F, 6, 71U) - n;
        const Rgb cloud = mix(hex(0x241C56), hex(0xB4619A), clamp01((under * 3.2F) + (p.y * 0.95F)));
        color = mix(color, cloud, thick * 0.72F * smooth(0.72F, 0.30F, p.y));
    });
    // Far away, only shapes in the haze; nearer and nearer, walls and windows.
    Dice dice(31U);
    struct Row
    {
        float haze, top, spread, narrow, broad, window, awake;
        Rgb wall;
    };
    const std::array<Row, 4> layers = {
        {{0.80F, 0.36F, 0.16F, 0.030F, 0.075F, 0.0052F, 0.42F, hex(0x5C3E86)},
         {0.56F, 0.34F, 0.22F, 0.055F, 0.110F, 0.0075F, 0.50F, hex(0x41316F)},
         {0.30F, 0.42F, 0.20F, 0.085F, 0.160F, 0.0105F, 0.56F, hex(0x2C2558)},
         {0.08F, 0.50F, 0.17F, 0.130F, 0.230F, 0.0150F, 0.50F, hex(0x1D1A44)}}};
    std::vector<Tower> near;
    for (const Row& row : layers)
    {
        for (float x = -0.04F; x < wide + 0.04F;)
        {
            const float w = dice.between(row.narrow, row.broad);
            const float middle =
                std::abs(((x + (w * 0.5F)) / wide) - 0.5F) * 2.0F; // lower in the middle: a view
            const Tower tower{x, x + w,
                              row.top + (dice.roll() * row.spread) +
                                  ((1.0F - middle) * 0.13F * (1.0F - row.haze)),
                              row.haze, static_cast<std::uint32_t>(dice.roll() * 100'000.0F)};
            paintTower(sheet, tower, row.wall, air, kFoot + 0.02F, row.window, row.awake);
            // On its roof: a tank, a mast with its red light.
            if (dice.roll() > 0.55F && row.haze < 0.7F)
            {
                const float mx = lerp(tower.left, tower.right, dice.between(0.25F, 0.75F));
                const float high = dice.between(0.02F, 0.055F);
                const Rgb tone = mix(row.wall, air, row.haze);
                sheet.each(
                    [&](At p, Rgb& c) {
                        c = mix(
                            c, tone,
                            cover(fromStroke(p, {mx, tower.top}, {mx, tower.top - high}, 0.0014F, 0.0006F),
                                  sheet.pixel()));
                    },
                    mx - 0.01F, tower.top - high - 0.01F, mx + 0.01F, tower.top + 0.005F);
                glow(sheet, {mx, tower.top - high}, 0.020F, hex(0xFF4A5A), 0.85F);
            }
            x += w + (row.haze < 0.2F ? dice.between(-0.004F, 0.020F) : 0.0F);
            if (row.haze < 0.2F)
            {
                near.push_back(tower);
            }
        }
        // Mist in the streets between this row and the next.
        sheet.each(
            [&](At p, Rgb& c) {
                c = mix(c, mix(air, hex(0xF08FA0), 0.35F),
                        smooth(0.44F, kFoot, p.y) * row.haze * 0.42F *
                            (0.75F + (0.5F * cloudy(p.x * 3.0F, p.y * 6.0F, 4, 83U))));
            },
            0.0F, 0.4F, wide, kFoot + 0.02F);
    }
    // Signs: a cat's, a cup's, bars of light.
    const auto sign = [&](float x, float y, float s, std::initializer_list<At> points, Rgb color,
                          bool closed) {
        std::vector<At> line;
        for (const At& p : points)
        {
            line.push_back({x + (p.x * s), y + (p.y * s)});
        }
        paintNeon(sheet, line, 0.0019F, color, closed);
    };
    const float cat = wide * 0.780F;
    sheet.each(
        [&](At p, Rgb& c) {
            c = mix(c, hex(0x120F30),
                    cover(fromBox(p, {cat, 0.612F}, 0.066F, 0.056F, 0.010F), sheet.pixel()) * 0.92F);
        },
        cat - 0.08F, 0.54F, cat + 0.08F, 0.69F);
    sign(cat, 0.616F, 0.042F,
         {{-0.80F, -0.05F},
          {-0.74F, -0.92F},
          {-0.30F, -0.55F},
          {0.30F, -0.55F},
          {0.74F, -0.92F},
          {0.80F, -0.05F},
          {0.62F, 0.45F},
          {0.0F, 0.72F},
          {-0.62F, 0.45F}},
         hex(0xFF5FA8), true);
    sign(cat, 0.616F, 0.042F, {{-0.38F, -0.10F}, {-0.30F, -0.02F}, {-0.22F, -0.10F}}, hex(0x7CF0FF), false);
    sign(cat, 0.616F, 0.042F, {{0.22F, -0.10F}, {0.30F, -0.02F}, {0.38F, -0.10F}}, hex(0x7CF0FF), false);
    sign(cat, 0.616F, 0.042F, {{-0.12F, 0.22F}, {0.0F, 0.32F}, {0.12F, 0.22F}}, hex(0xFFE08A), false);
    const float cup = wide * 0.215F;
    sheet.each(
        [&](At p, Rgb& c) {
            c = mix(c, hex(0x120F30),
                    cover(fromBox(p, {cup, 0.605F}, 0.030F, 0.082F, 0.007F), sheet.pixel()) * 0.92F);
        },
        cup - 0.05F, 0.50F, cup + 0.05F, 0.70F);
    sign(cup, 0.575F, 0.030F, {{-0.55F, -0.35F}, {0.45F, -0.35F}, {0.36F, 0.45F}, {-0.46F, 0.45F}},
         hex(0xFFC46A), true);
    sign(cup, 0.575F, 0.030F, {{0.45F, -0.20F}, {0.74F, -0.10F}, {0.62F, 0.22F}, {0.40F, 0.20F}},
         hex(0xFFC46A), false);
    sign(cup, 0.575F, 0.030F, {{-0.25F, -0.62F}, {-0.15F, -0.85F}, {-0.27F, -1.08F}}, hex(0xFFF0DC), false);
    sign(cup, 0.575F, 0.030F, {{0.12F, -0.62F}, {0.22F, -0.85F}, {0.10F, -1.08F}}, hex(0xFFF0DC), false);
    for (int i = 0; i < 4; ++i)
    {
        const float y = 0.616F + (static_cast<float>(i) * 0.0155F);
        sign(cup, y, 0.030F, {{-0.55F, 0.0F}, {i % 2 == 0 ? 0.55F : 0.15F, 0.0F}},
             i % 2 == 0 ? hex(0x6FE3FF) : hex(0xFF6FB4), false);
    }
    for (const auto& [x, from, to, color] : {std::tuple{wide * 0.352F, 0.60F, 0.715F, hex(0x59E8FF)},
                                             {wide * 0.640F, 0.585F, 0.700F, hex(0xB07CFF)},
                                             {wide * 0.925F, 0.560F, 0.700F, hex(0xFFB45A)}})
    {
        const std::array<At, 2> line = {{{x, from}, {x, to}}};
        paintNeon(sheet, line, 0.0024F, color);
    }

    // This roof: wet, with all of it upside down in the water that stands on it.
    const Sheet above = sheet;
    sheet.each(
        [&](At p, Rgb& color) {
            const float near2 = (p.y - kFoot) / (1.0F - kFoot);
            const Rgb floor = mix(hex(0x2A2356), hex(0x120F30), near2) *
                              (0.9F + (0.25F * cloudy(p.x * 24.0F, p.y * 60.0F, 4, 91U)));
            const float pool = smooth(-0.16F, 0.10F, cloudy(p.x * 3.4F, p.y * 16.0F, 4, 95U));
            // Smeared down, as light is on wet ground.
            Rgb seen;
            float whole = 0.0F;
            for (int i = 0; i < 7; ++i)
            {
                const float t = static_cast<float>(i) / 6.0F;
                const float wave =
                    cloudy(p.x * 42.0F, (p.y * 120.0F) + (t * 3.0F), 2, 97U) * lerp(0.010F, 0.0028F, pool);
                seen = seen +
                       above.at(p.x + wave,
                                kFoot - ((p.y - kFoot) * (1.15F + (t * lerp(1.5F, 0.35F, pool)))) - 0.012F);
                whole += 1.0F;
            }
            seen = seen * (1.0F / whole);
            color = mix(floor, screen(floor * 0.5F, seen, 0.92F), lerp(0.34F, 0.86F, pool));
        },
        0.0F, kFoot, wide, 1.0F);
    // Rings where drops fall in it.
    for (int i = 0; i < 70; ++i)
    {
        const At at{dice.roll() * wide, lerp(kFoot + 0.03F, 0.995F, dice.roll())};
        const float r = lerp(0.004F, 0.020F, (at.y - kFoot) / (1.0F - kFoot)) * dice.between(0.6F, 1.3F);
        sheet.each(
            [&](At p, Rgb& c) {
                const float ring = std::abs(lengthOf(p.x - at.x, (p.y - at.y) * 3.4F) - r);
                c = screen(c, hex(0xC9B8FF), 0.38F * std::exp(-ring / 0.0011F));
            },
            at.x - (r * 1.6F), at.y - (r * 0.6F), at.x + (r * 1.6F), at.y + (r * 0.6F));
    }
    // The wall at its edge, wet on top, and who lives here, dry under an umbrella.
    const Rgb ink = hex(0x0D0B28);
    sheet.each(
        [&](At p, Rgb& color) {
            const float solid = cover(std::max(0.772F - p.y, p.y - 0.826F), sheet.pixel());
            const float top = smooth(0.0085F, 0.0F, p.y - 0.772F);
            const float drip =
                smooth(0.62F, 0.9F, folded(p.x * 26.0F, p.y * 2.0F, 2, 107U)) * smooth(0.826F, 0.78F, p.y);
            Rgb tone = mix(hex(0x231D4C), ink, smooth(0.775F, 0.826F, p.y));
            tone = screen(tone, above.at(p.x + (cloudy(p.x * 30.0F, 1.0F, 2, 109U) * 0.01F), 0.66F),
                          (top * 0.72F) + (drip * 0.16F));
            color = mix(color, tone, solid);
        },
        0.0F, 0.76F, wide, 0.84F);
    const At seat{wide * 0.468F, 0.7745F};
    const At hub{seat.x + 0.030F, seat.y - 0.150F};
    // The far half of the umbrella, the cat, and the near half over it.
    paintCat(sheet, seat, 0.098F, hex(0x0C0A24), hex(0xFF8FC0), {0.8F, -0.35F}, 0.5F);
    sheet.each(
        [&](At p, Rgb& color) {
            const At a{hub.x + 0.004F, hub.y - 0.018F};
            const At b{hub.x - 0.012F, seat.y + 0.002F};
            color = mix(color, hex(0xD9D3FF), cover(fromStroke(p, a, b, 0.0014F, 0.0014F), sheet.pixel()));
            // Its cloth: eight panels, light through the thin of it.
            const float r = 0.116F;
            const float dx = (p.x - hub.x) / r;
            const float dy = (p.y - hub.y - 0.034F) / (r * 0.78F);
            const float scallop = 0.045F * std::abs(std::sin((dx + 1.0F) * 1.5F * std::numbers::pi_v<float>));
            const float away = std::max(lengthOf(dx, dy) - 1.0F, dy + scallop) * r * 0.8F;
            const float solid = cover(away, sheet.pixel());
            if (solid > 0.0F)
            {
                const float rib = std::abs(
                    std::fmod(std::abs(std::asin(std::clamp(
                                           dx / std::max(0.05F, std::sqrt(std::max(0.0F, 1.0F - (dy * dy)))),
                                           -1.0F, 1.0F)) /
                                       1.05F) +
                                  0.5F,
                              1.0F) -
                    0.5F);
                const float lit = smooth(-0.9F, 0.7F, dx - (dy * 0.9F));
                Rgb cloth = mix(hex(0x8E2A6A), hex(0xFF7DB4), lit);
                cloth = mix(cloth, hex(0x5C1B52), smooth(0.055F, 0.0F, rib) * 0.75F);
                cloth = screen(cloth, hex(0xFFE0F0), smooth(-0.10F, -0.02F, dy + scallop) * 0.25F);
                color = mix(color, cloth, solid * 0.94F);
            }
            color = mix(color, hex(0xD9D3FF),
                        cover(fromStroke(p, {hub.x, hub.y - 0.055F}, {hub.x + 0.002F, hub.y - 0.070F},
                                         0.0014F, 0.0010F),
                              sheet.pixel()));
        },
        hub.x - 0.14F, hub.y - 0.08F, hub.x + 0.14F, seat.y + 0.01F);
    // Plants in pots, for company.
    for (const auto& [x, s, seed] : {std::tuple{wide * 0.075F, 0.115F, 700U},
                                     {wide * 0.135F, 0.075F, 710U},
                                     {wide * 0.905F, 0.100F, 720U},
                                     {wide * 0.955F, 0.135F, 730U}})
    {
        sheet.each(
            [&](At p, Rgb& color) {
                float away = 1e9F;
                Dice leaves(seed);
                float lit = 0.0F;
                for (int i = 0; i < 15; ++i)
                {
                    const float turn = leaves.between(-1.25F, 1.25F);
                    const float length = s * leaves.between(0.45F, 1.0F);
                    const At foot{x + (turn * s * 0.10F), 0.775F - (s * 0.26F)};
                    const At bend{foot.x + (turn * length * 0.45F), foot.y - (length * 0.62F)};
                    const At tip{bend.x + (turn * length * 0.42F),
                                 bend.y - (length * (0.30F - (0.34F * std::abs(turn))))};
                    const float leaf = std::min(fromStroke(p, foot, bend, s * 0.010F, s * 0.040F),
                                                fromStroke(p, bend, tip, s * 0.040F, s * 0.004F));
                    if (leaf < away)
                    {
                        away = leaf;
                        lit = smooth(0.0F, -s * 0.03F, leaf) * (turn > 0.0F ? 0.8F : 0.35F);
                    }
                }
                color = mix(color, mix(hex(0x15183E), hex(0x3E5C96), lit), cover(away, sheet.pixel()));
                const std::array<At, 4> pot = {{{x - (s * 0.20F), 0.775F - (s * 0.30F)},
                                                {x + (s * 0.20F), 0.775F - (s * 0.30F)},
                                                {x + (s * 0.14F), 0.775F},
                                                {x - (s * 0.14F), 0.775F}}};
                color =
                    mix(color, mix(hex(0x5A2C5C), hex(0x24153C), smooth(x - (s * 0.1F), x + (s * 0.2F), p.x)),
                        cover(fromPolygon(p, pot), sheet.pixel()));
            },
            x - (s * 1.4F), 0.775F - (s * 1.5F), x + (s * 1.4F), 0.78F);
    }
    bloom(sheet, 0.60F, 0.045F, 0.52F);
    brushed(sheet, 0.0028F);
    paintRain(sheet, 1500, -0.16F, hex(0xC8C2FF), 0.42F, 44U);
    finish(sheet, 0.36F, 1.10F, 0.020F);
}

// ---- the first snow
// ----------------------------------------------------------------------------------------

void paintSnow(Sheet& sheet)
{
    const float wide = sheet.wide();
    constexpr std::array<Tone, 5> kSky = {{{0.0F, hex(0x061633)},
                                           {0.25F, hex(0x0B2A57)},
                                           {0.45F, hex(0x1D4E86)},
                                           {0.60F, hex(0x4C86B0)},
                                           {0.70F, hex(0x9CC4D0)}}};
    sheet.each(
        [&](At p, Rgb& color) { color = ramp(kSky, p.y + (cloudy(p.x * 1.3F, p.y * 2.0F, 3, 6U) * 0.03F)); });
    // The northern lights: curtains that hang and fold.
    sheet.each(
        [&](At p, Rgb& color) {
            for (int i = 0; i < 3; ++i)
            {
                const float at = static_cast<float>(i);
                const float fold = (cloudy((p.x * 0.9F) + (at * 4.1F), 0.5F + at, 4, 201U) * 0.20F) +
                                   (std::sin((p.x * 3.1F) + (at * 1.9F)) * 0.035F);
                const float foot = 0.335F + (at * 0.055F) + fold;
                const float up = foot - p.y;
                const float rays = 0.45F + (0.75F * folded((p.x * 21.0F) + (up * 2.0F), at, 3,
                                                           207U + static_cast<std::uint32_t>(i)));
                const float k = smooth(-0.012F, 0.022F, up) *
                                std::exp(-std::max(up, 0.0F) * lerp(8.0F, 5.2F, at * 0.5F)) * rays;
                const Rgb tone = mix(hex(0x5CFFC2), mix(hex(0x5AB8FF), hex(0xB27CFF), at * 0.5F),
                                     smooth(0.02F, 0.24F, up));
                color = screen(color, tone, clamp01(k) * lerp(0.62F, 0.40F, at * 0.5F));
            }
        },
        0.0F, 0.0F, wide, 0.62F);
    const Sheet sky = sheet;
    // Mountains under snow.
    for (int i = 0; i < 3; ++i)
    {
        const float at = static_cast<float>(i);
        const float foot = 0.70F + (at * 0.020F);
        const float high = lerp(0.285F, 0.120F, at * 0.5F);
        const float rough = lerp(1.25F, 3.2F, at * 0.5F);
        const std::uint32_t seed = 301U + (static_cast<std::uint32_t>(i) * 40U);
        const auto ridge = [&](float x) {
            return foot - (high * (0.62F + (0.5F * cloudy(x * rough, 1.7F, 3, seed))) *
                           (0.32F + (0.85F * folded(x * rough * 1.7F, 0.4F, 6, seed + 1U))));
        };
        sheet.each(
            [&](At p, Rgb& color) {
                const float top = ridge(p.x);
                const float solid = cover(top - p.y, sheet.pixel() * 1.2F);
                if (solid <= 0.0F)
                {
                    return;
                }
                const float down = p.y - top;
                const float rib =
                    folded((p.x - (down * 0.5F)) * rough * 8.0F, down * rough * 3.5F, 4, seed + 7U) -
                    folded(((p.x + 0.004F) - (down * 0.5F)) * rough * 8.0F, down * rough * 3.5F, 4,
                           seed + 7U);
                const float lit = smooth(-0.5F, 0.6F, rib * 8.0F);
                Rgb tone = mix(mix(hex(0x3E6E9E), hex(0x2B4F85), at * 0.5F),
                               mix(hex(0xCDE9EE), hex(0x8FB8D8), at * 0.5F), lit);
                tone = mix(tone, hex(0x1B3767),
                           smooth(0.05F, 0.30F,
                                  cloudy(p.x * 30.0F, p.y * 16.0F, 4, seed + 11U) -
                                      (0.7F * smooth(high * 0.8F, 0.0F, down))) *
                               0.65F);
                tone = mix(
                    tone, hex(0x9CC4D0),
                    clamp01(lerp(0.34F, 0.10F, at * 0.5F) + (smooth(high * 0.8F, 0.0F, foot - p.y) * 0.45F)));
                color = mix(color, tone, solid);
            },
            0.0F, 0.3F, wide, foot + 0.04F);
    }
    // A wood at the foot of them, in its own mist.
    for (int row = 0; row < 3; ++row)
    {
        Dice dice(401U + static_cast<std::uint32_t>(row));
        const float at = static_cast<float>(row);
        const TreeLook far{mix(hex(0x3F6B92), hex(0x16355F), at * 0.5F),
                           mix(hex(0x6C97B4), hex(0x2F5C86), at * 0.5F),
                           {-0.4F, -0.9F},
                           0.75F,
                           mix(hex(0xBFDCE4), hex(0xCFE6F2), at * 0.5F),
                           mix(hex(0x6F9ABA), hex(0x4A78A8), at * 0.5F)};
        for (float x = -0.02F; x < wide + 0.03F;
             x += dice.between(0.020F, 0.046F) * lerp(0.8F, 1.5F, at * 0.5F))
        {
            const float clearing = smooth(0.10F, 0.34F, std::abs(x - (wide * 0.60F)));
            // One roll after another: the order arguments are worked out in is each compiler's own.
            const float down = dice.between(-0.006F, 0.006F);
            const float tall = dice.between(0.060F, 0.115F);
            const float which = dice.roll();
            paintFir(sheet, {x, 0.725F + (at * 0.017F) + down},
                     tall * lerp(0.8F, 1.55F, at * 0.5F) * lerp(0.62F, 1.0F, clearing), far,
                     static_cast<std::uint32_t>(which * 90'000.0F));
        }
        sheet.each(
            [&](At p, Rgb& c) {
                c = mix(c, hex(0xA9CBD6),
                        std::exp(-std::pow((p.y - 0.735F) / 0.030F, 2.0F)) * lerp(0.55F, 0.20F, at * 0.5F) *
                            (0.8F + (0.5F * cloudy(p.x * 3.0F, p.y * 20.0F, 4, 431U))));
            },
            0.0F, 0.64F, wide, 0.82F);
    }
    // Snow all the way here, blue where it is in shade.
    const auto drift = [&](float x) {
        return 0.752F + (0.020F * std::sin((x * 2.3F) + 0.4F)) + (0.018F * cloudy(x * 1.6F, 0.2F, 3, 501U));
    };
    const At house{wide * 0.640F, 0.790F};
    sheet.each(
        [&](At p, Rgb& color) {
            const float top = drift(p.x);
            const float solid = cover(top - p.y, sheet.pixel() * 1.5F);
            if (solid <= 0.0F)
            {
                return;
            }
            const float near = clamp01((p.y - top) / (1.0F - top));
            // Long soft drifts, one behind the other.
            const float far = 1.0F / (0.22F + near);
            const float n = cloudy((p.x * 0.55F * far) + 3.0F, 2.2F * far, 3, 507U);
            const float slope =
                cloudy(((p.x + 0.02F) * 0.55F * far) + 3.0F, 2.2F / (0.22F + near + 0.016F), 3, 507U) - n;
            Rgb tone = mix(hex(0x6A9CC8), hex(0xD3EAF2), smooth(-0.16F, 0.14F, slope + (0.10F * n)));
            tone = mix(tone, hex(0x2F5C98), smooth(0.15F, 1.0F, near) * 0.42F);
            // The windows' light lies on it.
            const float warm =
                std::exp(-lengthOf((p.x - house.x + 0.02F) * 0.9F, (p.y - house.y - 0.045F) * 3.0F) * 7.0F);
            tone = screen(mix(tone, hex(0xFFB468), warm * 0.45F), hex(0xFF9E4A), warm * 0.45F);
            // Sparks of frost.
            tone = screen(tone, {1.0F, 1.0F, 1.0F},
                          chance(static_cast<std::int32_t>(p.x * 540.0F),
                                 static_cast<std::int32_t>(p.y * 540.0F), 511U) > 0.9985F
                              ? 0.55F
                              : 0.0F);
            color = mix(color, tone, solid);
        },
        0.0F, 0.70F, wide, 1.0F);
    // A path to the door, trodden by small feet.
    for (int i = 0; i < 34; ++i)
    {
        const float t = static_cast<float>(i) / 33.0F;
        const At at{lerp(house.x - 0.012F, wide * 0.360F, t * t * 0.9F + (t * 0.1F)) +
                        (0.055F * std::sin(t * 5.0F) * t) +
                        (i % 2 == 0 ? 0.004F : -0.004F) * (1.0F + (t * 2.6F)),
                    lerp(house.y + 0.020F, 1.01F, std::pow(t, 0.92F))};
        const float s = lerp(0.0016F, 0.0062F, t);
        sheet.each(
            [&](At p, Rgb& c) {
                c = mix(c, hex(0x2A5190), cover(fromEllipse(p, at, s, s * 0.62F), sheet.pixel()) * 0.75F);
            },
            at.x - 0.01F, at.y - 0.01F, at.x + 0.01F, at.y + 0.01F);
    }

    // The cabin.
    const float h = 0.105F; // of its walls
    const float w = 0.115F; // half as wide
    const At base{house.x, house.y + 0.012F};
    const float eaves = base.y - h;
    sheet.each(
        [&](At p, Rgb& color) {
            // Walls of logs.
            const float wall = fromBox(p, {base.x, base.y - (h * 0.5F)}, w, h * 0.5F);
            const float log = std::abs(std::fmod((p.y - eaves) / 0.0125F, 1.0F) - 0.5F);
            Rgb wood = mix(hex(0x6B3F35), hex(0x3A2230), smooth(0.20F, 0.5F, log));
            wood = mix(wood, hex(0x2A2038), smooth(base.x - w, base.x + w, p.x) * 0.55F);
            color = mix(color, wood, cover(wall, sheet.pixel()));
            const std::array<At, 3> gable = {
                {{base.x - w, eaves}, {base.x + w, eaves}, {base.x, eaves - 0.094F}}};
            const float plank = std::abs(std::fmod((p.x - base.x + 1.0F) / 0.014F, 1.0F) - 0.5F);
            color = mix(color, mix(hex(0x5A3430), hex(0x33203A), smooth(0.32F, 0.5F, plank)),
                        cover(fromPolygon(p, gable), sheet.pixel()));
            // The chimney.
            const At stack{base.x + (w * 0.52F), eaves - 0.085F};
            color =
                mix(color, mix(hex(0x6A5563), hex(0x3A3250), smooth(stack.x - 0.01F, stack.x + 0.012F, p.x)),
                    cover(fromBox(p, stack, 0.0125F, 0.044F), sheet.pixel()));
            color =
                mix(color, hex(0xE4F2F6),
                    cover(fromBox(p, {stack.x, stack.y - 0.046F}, 0.0165F, 0.0060F, 0.005F), sheet.pixel()));
            // Snow thick on the roof.
            const float lumps = cloudy(p.x * 34.0F, 0.3F, 3, 601U) * 0.0026F;
            const At top{base.x, eaves - 0.128F};
            const std::array<At, 6> under = {{{base.x - w - 0.026F, eaves + 0.012F},
                                              {top.x, top.y + 0.010F},
                                              {base.x + w + 0.026F, eaves + 0.012F},
                                              {base.x + w + 0.020F, eaves + 0.022F},
                                              {top.x, top.y + 0.036F},
                                              {base.x - w - 0.020F, eaves + 0.022F}}};
            color = mix(color, hex(0x33203A), cover(fromPolygon(p, under), sheet.pixel()));
            const std::array<At, 6> white = {{{base.x - w - 0.030F, eaves + 0.000F},
                                              top,
                                              {base.x + w + 0.030F, eaves + 0.000F},
                                              {base.x + w + 0.028F, eaves + 0.010F},
                                              {top.x, top.y + 0.023F},
                                              {base.x - w - 0.028F, eaves + 0.010F}}};
            const float roof = fromPolygon({p.x, p.y + lumps}, white) - 0.0050F;
            const float thick = smooth(0.0F, -0.013F, roof);
            const Rgb sunny = mix(hex(0xF4FCFD), hex(0xB4D7E6), thick);
            const Rgb shady = mix(hex(0xB3D4E6), hex(0x5E92C2), thick);
            color = mix(color, mix(sunny, shady, smooth(-0.006F, 0.006F, p.x - top.x)),
                        cover(roof, sheet.pixel()));
            // The door and the windows, warm.
            const auto window = [&](At at, float hw, float hh) {
                const float pane = fromBox(p, at, hw, hh, 0.0015F);
                color = mix(color, hex(0x2A1826), cover(pane - 0.0036F, sheet.pixel()));
                const Rgb light =
                    mix(hex(0xFFF0B8), hex(0xFFA54A),
                        clamp01(lengthOf((p.x - at.x) / hw, (p.y - at.y + (hh * 0.3F)) / hh) * 0.75F));
                color = mix(color, light, cover(pane, sheet.pixel()));
                color =
                    mix(color, hex(0x3A2230),
                        cover(std::min(std::abs(p.x - at.x), std::abs(p.y - at.y)) - 0.0011F, sheet.pixel()) *
                            cover(pane, sheet.pixel()));
                color = mix(color, hex(0xEAF5F8),
                            cover(fromBox(p, {at.x, at.y + hh + 0.0040F}, hw + 0.0055F, 0.0030F, 0.0028F),
                                  sheet.pixel()));
            };
            window({base.x - 0.066F, base.y - 0.056F}, 0.0215F, 0.0200F);
            window({base.x + 0.068F, base.y - 0.056F}, 0.0215F, 0.0200F);
            window({base.x, eaves - 0.036F}, 0.0110F, 0.0130F);
            const float door = fromBox(p, {base.x, base.y - 0.036F}, 0.0180F, 0.036F, 0.002F);
            color = mix(color, hex(0x2A1826), cover(door - 0.0030F, sheet.pixel()));
            color = mix(color, hex(0x9C4038), cover(door, sheet.pixel()));
            color = mix(
                color, hex(0x3F8A5A),
                cover(std::abs(fromCircle(p, {base.x, base.y - 0.050F}, 0.0072F)) - 0.0022F, sheet.pixel()));
            color = mix(color, hex(0xFF5A5A),
                        cover(fromCircle(p, {base.x, base.y - 0.0425F}, 0.0022F), sheet.pixel()));
        },
        base.x - 0.17F, eaves - 0.16F, base.x + 0.17F, base.y + 0.01F);
    // Smoke going up, slowly.
    sheet.each(
        [&](At p, Rgb& color) {
            const float up = (eaves - 0.140F) - p.y;
            if (up < 0.0F)
            {
                return;
            }
            const float path =
                base.x + (w * 0.52F) + (up * 0.42F) + (cloudy(p.y * 7.0F, 2.0F, 2, 611U) * up * 0.35F);
            const float broad = 0.007F + (up * 0.15F);
            const float n = cloudy(p.x * 16.0F, p.y * 13.0F, 4, 613U);
            const float k = std::exp(-std::pow((p.x - path) / broad, 2.0F)) * smooth(0.36F, 0.03F, up) *
                            clamp01(0.62F + n);
            color = mix(color, mix(hex(0xF4D9C4), hex(0xBFD9E4), smooth(0.0F, 0.10F, up)), k * 0.62F);
        },
        base.x - 0.05F, 0.22F, base.x + 0.36F, eaves - 0.12F);
    // Somebody waits at the window.
    paintCat(sheet, {base.x - 0.0610F, base.y - 0.0365F}, 0.0270F, hex(0x2A1420), hex(0xFFD48A),
             {0.0F, -1.0F}, -0.4F);
    glow(sheet, {base.x - 0.066F, base.y - 0.056F}, 0.12F, hex(0xFFA04A), 0.42F);
    glow(sheet, {base.x + 0.068F, base.y - 0.056F}, 0.12F, hex(0xFFA04A), 0.42F);
    // A lamp by the path.
    const At lamp{wide * 0.500F, 0.720F};
    sheet.each(
        [&](At p, Rgb& color) {
            color = mix(color, hex(0x14284C),
                        cover(fromStroke(p, {lamp.x, lamp.y + 0.010F}, {lamp.x, 0.853F}, 0.0018F, 0.0024F),
                              sheet.pixel()));
            color = mix(color, hex(0x14284C),
                        cover(fromBox(p, {lamp.x, lamp.y}, 0.0068F, 0.0110F, 0.002F), sheet.pixel()));
            color = mix(color, hex(0xFFE9B0),
                        cover(fromBox(p, {lamp.x, lamp.y}, 0.0046F, 0.0082F, 0.0015F), sheet.pixel()));
            color =
                mix(color, hex(0xEAF5F8),
                    cover(fromBox(p, {lamp.x, lamp.y - 0.0135F}, 0.0092F, 0.0034F, 0.0032F), sheet.pixel()));
        },
        lamp.x - 0.02F, lamp.y - 0.03F, lamp.x + 0.02F, 0.87F);
    glow(sheet, lamp, 0.15F, hex(0xFFB45A), 0.60F);

    // Firs on this side, heavy with it.
    const TreeLook firs{hex(0x0C2347), hex(0x23508A), {0.5F, -0.8F}, 1.0F, hex(0xE4F3F8), hex(0x5E90C0)};
    std::uint32_t seed = 900U;
    for (const auto& tree : {std::array{0.030F, 0.985F, 0.80F},
                             {0.135F, 1.00F, 0.60F},
                             {0.235F, 0.965F, 0.42F},
                             {0.330F, 0.930F, 0.27F},
                             {wide - 0.035F, 1.00F, 0.86F},
                             {wide - 0.155F, 0.985F, 0.55F},
                             {wide - 0.255F, 0.950F, 0.35F},
                             {wide - 0.330F, 0.915F, 0.22F}})
    {
        paintFir(sheet, {tree[0], tree[1]}, tree[2], firs, ++seed);
    }
    sheet.each(
        [&](At p, Rgb& color) {
            const float left = smooth(0.62F, 0.0F, p.x);
            const float right = smooth(wide - 0.50F, wide, p.x);
            const float top =
                1.02F - (0.085F * left) - (0.075F * right) + (cloudy(p.x * 5.0F, 3.0F, 3, 621U) * 0.012F);
            const float solid = cover(top - p.y, sheet.pixel() * 1.5F);
            color = mix(color, mix(hex(0xB9DAE8), hex(0x3F6FA8), smooth(0.0F, 0.075F, p.y - top)), solid);
        },
        0.0F, 0.88F, wide, 1.0F);

    bloom(sheet, 0.66F, 0.045F, 0.34F);
    brushed(sheet, 0.0032F);
    Sheet still = sky;
    brushed(still, 0.0032F);
    paintStars(sheet, still, 0.46F, 620, 8U, 0.85F);
    // The flakes that are in the air already.
    Dice dice(77U);
    for (int i = 0; i < 420; ++i)
    {
        const float near = dice.roll();
        const At at{dice.roll() * wide, dice.roll()};
        const float r = lerp(0.0008F, 0.0036F, near * near * near);
        const float k = lerp(0.75F, 0.42F, near) * dice.between(0.5F, 1.0F);
        sheet.each(
            [&](At p, Rgb& c) {
                c = screen(c, {0.94F, 0.98F, 1.0F},
                           k * smooth(1.0F, 0.35F, lengthOf(p.x - at.x, p.y - at.y) / r));
            },
            at.x - r, at.y - r, at.x + r, at.y + r);
    }
    finish(sheet, 0.30F, 1.06F, 0.020F);
}

// ---- a hill in summer
// ---------------------------------------------------------------------------------------

void paintHill(Sheet& sheet)
{
    const float wide = sheet.wide();
    constexpr std::array<Tone, 5> kSky = {{{0.0F, hex(0x1E78D6)},
                                           {0.25F, hex(0x4AA3EC)},
                                           {0.48F, hex(0x8ECDF6)},
                                           {0.64F, hex(0xCDEBF8)},
                                           {0.75F, hex(0xF6F3E4)}}};
    sheet.each([&](At p, Rgb& color) {
        color = ramp(kSky, p.y);
        const float n = cloudy((p.x * 1.5F) + 2.0F, p.y * 7.5F, 6, 21U);
        color = mix(color, hex(0xFFFFFF),
                    smooth(0.10F, 0.60F, n) * smooth(0.50F, 0.05F, p.y) * 0.42F); // high, thin ones
    });
    // Great clouds standing on the horizon.
    const At sun{0.62F, -0.78F};
    CloudLook far{hex(0xFFFFFF), hex(0xE3F0FA), hex(0xA9CBE8), sun, 0.8F, 0.18F, 0.45F, 31U};
    std::vector<Puff> bank;
    for (int i = 0; i < 9; ++i)
    {
        const auto one = heap({wide * (0.03F + (0.12F * static_cast<float>(i))), 0.655F}, 0.34F,
                              0.115F + (0.05F * chance(i, 1, 5U)), 22, 40U + static_cast<std::uint32_t>(i));
        bank.insert(bank.end(), one.begin(), one.end());
    }
    paintClouds(sheet, bank, far);
    CloudLook great{hex(0xFFFDF6), hex(0xDCE8F6), hex(0x86ABDD), sun, 1.1F, 0.0F, 0.75F, 33U};
    std::vector<Puff> tower = heap({wide * 0.235F, 0.660F}, 0.66F, 0.46F, 120, 51U);
    const auto shoulder = heap({wide * 0.400F, 0.665F}, 0.50F, 0.26F, 60, 52U);
    tower.insert(tower.end(), shoulder.begin(), shoulder.end());
    const auto foot = heap({wide * 0.070F, 0.665F}, 0.40F, 0.22F, 46, 53U);
    tower.insert(tower.end(), foot.begin(), foot.end());
    paintClouds(sheet, tower, great);
    CloudLook lone{hex(0xFFFEFA), hex(0xEAF3FB), hex(0xA6C6EA), sun, 1.2F, 0.05F, 0.60F, 35U};
    paintClouds(sheet, heap({wide * 0.565F, 0.250F}, 0.30F, 0.090F, 34, 61U), lone);
    paintClouds(sheet, heap({wide * 0.440F, 0.130F}, 0.15F, 0.045F, 18, 62U), lone);

    // The sea far below, islands on it, a sail.
    sheet.each(
        [&](At p, Rgb& color) {
            const float near = (p.y - 0.640F) / 0.12F;
            Rgb sea = mix(hex(0x7CC6EA), hex(0x2F8FD0), clamp01(near));
            const float glint = smooth(0.18F, 0.45F, cloudy(p.x * 30.0F, p.y * 330.0F, 3, 71U));
            sea = screen(sea, {1.0F, 1.0F, 1.0F},
                         glint * 0.42F * std::exp(-std::pow((p.x - (wide * 0.62F)) / 0.42F, 2.0F)));
            color = mix(color, sea, cover(0.640F - p.y, sheet.pixel()));
        },
        0.0F, 0.63F, wide, 0.80F);
    for (const auto& [x, w, h2, seed] : {std::tuple{wide * 0.505F, 0.12F, 0.026F, 81U},
                                         {wide * 0.600F, 0.07F, 0.016F, 82U},
                                         {wide * 0.150F, 0.16F, 0.030F, 83U}})
    {
        sheet.each(
            [&](At p, Rgb& color) {
                const float across = (p.x - x) / w;
                const float top = 0.642F - (h2 * std::max(0.0F, 1.0F - (across * across)) *
                                            (0.75F + (0.6F * folded(p.x * 14.0F, 0.3F, 4, seed))));
                const float lit =
                    smooth(-0.3F, 0.4F, cloudy(p.x * 40.0F, p.y * 60.0F, 3, seed) + (across * 0.4F));
                color = mix(color, mix(mix(hex(0x5E9BC0), hex(0x9CC8B8), lit), hex(0xCDEBF8), 0.30F),
                            std::abs(across) < 1.0F ? cover(std::max(top - p.y, p.y - 0.6425F), sheet.pixel())
                                                    : 0.0F);
            },
            x - w, 0.59F, x + w, 0.65F);
    }
    const At sail{wide * 0.690F, 0.668F};
    sheet.each(
        [&](At p, Rgb& color) {
            const std::array<At, 3> cloth = {
                {{sail.x, sail.y - 0.030F}, {sail.x + 0.015F, sail.y - 0.004F}, {sail.x, sail.y - 0.004F}}};
            const std::array<At, 3> jib = {{{sail.x - 0.0015F, sail.y - 0.025F},
                                            {sail.x - 0.010F, sail.y - 0.004F},
                                            {sail.x - 0.0015F, sail.y - 0.004F}}};
            color = mix(color, {1.0F, 1.0F, 1.0F},
                        std::max(cover(fromPolygon(p, cloth), sheet.pixel()),
                                 cover(fromPolygon(p, jib), sheet.pixel())));
            color = mix(color, hex(0xC25546),
                        cover(fromStroke(p, {sail.x - 0.010F, sail.y - 0.001F},
                                         {sail.x + 0.013F, sail.y - 0.001F}, 0.0018F, 0.0014F),
                              sheet.pixel()));
        },
        sail.x - 0.03F, sail.y - 0.04F, sail.x + 0.03F, sail.y + 0.01F);

    // Hills coming down to it, each with its own green; the clouds' shade passes over them.
    struct Hill
    {
        float base, high, at, broad;
        Rgb lit, shade;
        std::uint32_t seed;
    };
    const std::array<Hill, 4> hills = {{{0.735F, 0.075F, 0.12F, 0.30F, hex(0x9BCB8A), hex(0x5E9E86), 91U},
                                        {0.765F, 0.085F, 0.93F, 0.34F, hex(0x93CC6C), hex(0x4C9468), 92U},
                                        {0.810F, 0.080F, 0.38F, 0.36F, hex(0x9BD25E), hex(0x458C52), 93U},
                                        {0.980F, 0.215F, 0.74F, 0.46F, hex(0xA9DA58), hex(0x3C8548), 94U}}};
    const auto topOf = [&](const Hill& hill, float x) {
        const float away = ((x / wide) - hill.at) / hill.broad;
        return hill.base - (hill.high * std::exp(-away * away)) +
               (0.010F * cloudy(x * 3.0F, 1.0F, 3, hill.seed));
    };
    for (std::size_t i = 0; i < hills.size(); ++i)
    {
        const Hill& hill = hills[i];
        const float at = static_cast<float>(i) / 3.0F;
        sheet.each(
            [&](At p, Rgb& color) {
                const float blade = folded(p.x * lerp(120.0F, 90.0F, at), 0.4F, 2, hill.seed + 5U) *
                                    lerp(0.0015F, 0.012F, at * at);
                const float top = topOf(hill, p.x) - blade;
                const float solid = cover(top - p.y, sheet.pixel() * 1.3F);
                if (solid <= 0.0F)
                {
                    return;
                }
                const float down = p.y - top;
                const float slope = (topOf(hill, p.x + 0.02F) - topOf(hill, p.x - 0.02F)) * 9.0F;
                // Grass lying with the wind: long thin strokes.
                const float grass = cloudy((p.x * lerp(60.0F, 26.0F, at)) + (p.y * 18.0F),
                                           p.y * lerp(150.0F, 58.0F, at) - (p.x * 12.0F), 4, hill.seed + 9U);
                const float shade = smooth(-0.05F, 0.30F, cloudy((p.x * 1.7F) + 0.4F, p.y * 4.0F, 3, 99U));
                float lit = 0.62F - (slope * 0.8F) + (grass * 0.55F) - (shade * 0.55F) - (down * 0.35F);
                Rgb tone = mix(hill.shade, hill.lit, smooth(0.0F, 1.0F, lit));
                tone = mix(tone, hex(0xF2F7A0), smooth(0.75F, 1.15F, lit) * 0.35F);
                tone = mix(tone, hex(0xBFE3EE), lerp(0.42F, 0.0F, std::sqrt(at)));
                color = mix(color, tone, solid);
            },
            0.0F, 0.6F, wide, 1.0F);
        if (i == 1)
        {
            // A white house with a red roof, and a windmill, on the second one.
            const float hx = wide * 0.850F;
            const float hy = topOf(hill, hx) + 0.010F;
            sheet.each(
                [&](At p, Rgb& color) {
                    color = mix(color, mix(hex(0xFFFDF4), hex(0xC9D6E6), smooth(hx, hx + 0.026F, p.x)),
                                cover(fromBox(p, {hx, hy - 0.013F}, 0.022F, 0.014F), sheet.pixel()));
                    const std::array<At, 4> roof = {{{hx - 0.026F, hy - 0.026F},
                                                     {hx - 0.016F, hy - 0.043F},
                                                     {hx + 0.017F, hy - 0.043F},
                                                     {hx + 0.027F, hy - 0.026F}}};
                    color = mix(color, mix(hex(0xEE7358), hex(0xB34A48), smooth(hx - 0.02F, hx + 0.03F, p.x)),
                                cover(fromPolygon(p, roof), sheet.pixel()));
                    for (const float dx : {-0.012F, 0.008F})
                    {
                        color =
                            mix(color, hex(0x5E86B0),
                                cover(fromBox(p, {hx + dx, hy - 0.014F}, 0.0034F, 0.0044F), sheet.pixel()));
                    }
                    const float mx = hx + 0.070F;
                    const float my = topOf(hill, mx) + 0.010F;
                    const std::array<At, 4> mill = {{{mx - 0.0095F, my},
                                                     {mx - 0.0060F, my - 0.052F},
                                                     {mx + 0.0060F, my - 0.052F},
                                                     {mx + 0.0095F, my}}};
                    color =
                        mix(color, mix(hex(0xFFFDF4), hex(0xBFCFE2), smooth(mx - 0.004F, mx + 0.008F, p.x)),
                            cover(fromPolygon(p, mill), sheet.pixel()));
                    const std::array<At, 3> cap = {
                        {{mx - 0.0080F, my - 0.051F}, {mx, my - 0.064F}, {mx + 0.0080F, my - 0.051F}}};
                    color = mix(color, hex(0xD9604E), cover(fromPolygon(p, cap), sheet.pixel()));
                    const At hub{mx - 0.001F, my - 0.052F};
                    for (int k = 0; k < 4; ++k)
                    {
                        const float turn = (static_cast<float>(k) * std::numbers::pi_v<float> / 2.0F) + 0.42F;
                        const At tip{hub.x + (std::cos(turn) * 0.034F), hub.y + (std::sin(turn) * 0.034F)};
                        const At start{hub.x + (std::cos(turn) * 0.009F), hub.y + (std::sin(turn) * 0.009F)};
                        color = mix(color, hex(0x8A6A5A),
                                    cover(fromStroke(p, hub, tip, 0.0008F, 0.0006F), sheet.pixel()));
                        color =
                            mix(color, hex(0xFFF6E6),
                                cover(fromStroke(p, start, tip, 0.0028F, 0.0030F), sheet.pixel()) * 0.92F);
                    }
                },
                hx - 0.04F, hy - 0.12F, hx + 0.12F, hy + 0.012F);
        }
    }

    // The tree on this one: a trunk, and leaves in heaps as the clouds are.
    const Hill& ours = hills.back();
    const At root{wide * 0.795F, topOf(ours, wide * 0.795F) + 0.030F};
    const float s = 0.62F;
    CloudLook behind{hex(0x5FA652), hex(0x3A8450), hex(0x1F5A48), sun, 1.25F, 0.0F, 0.30F, 121U};
    std::vector<Puff> leaves;
    const auto clump = [&](float dx, float dy, float w, float h2, int many, std::uint32_t seed) {
        const auto one = heap({root.x + (dx * s), root.y - (dy * s)}, w * s, h2 * s, many, seed);
        leaves.insert(leaves.end(), one.begin(), one.end());
    };
    clump(-0.22F, 0.62F, 0.62F, 0.26F, 44, 131U);
    clump(0.24F, 0.66F, 0.60F, 0.28F, 44, 132U);
    clump(0.02F, 0.74F, 0.70F, 0.30F, 50, 133U);
    paintClouds(sheet, leaves, behind);
    sheet.each(
        [&](At p, Rgb& color) {
            const float bark = cloudy(p.x * 90.0F, p.y * 16.0F, 4, 141U) * 0.0035F;
            float away = fromStroke({p.x + bark, p.y}, {root.x, root.y},
                                    {root.x + (0.012F * s), root.y - (0.30F * s)}, 0.050F * s, 0.034F * s);
            away = std::min(away,
                            fromStroke({p.x + bark, p.y}, {root.x + (0.010F * s), root.y - (0.28F * s)},
                                       {root.x - (0.20F * s), root.y - (0.60F * s)}, 0.030F * s, 0.012F * s));
            away = std::min(away,
                            fromStroke({p.x + bark, p.y}, {root.x + (0.012F * s), root.y - (0.28F * s)},
                                       {root.x + (0.21F * s), root.y - (0.64F * s)}, 0.030F * s, 0.012F * s));
            away = std::min(away,
                            fromStroke({p.x + bark, p.y}, {root.x + (0.012F * s), root.y - (0.30F * s)},
                                       {root.x + (0.02F * s), root.y - (0.78F * s)}, 0.026F * s, 0.012F * s));
            for (const float side : {-1.0F, 1.0F})
            {
                away = std::min(away, fromStroke(p, {root.x + (side * 0.02F * s), root.y - (0.04F * s)},
                                                 {root.x + (side * 0.105F * s), root.y + (0.020F * s)},
                                                 0.034F * s, 0.006F * s));
            }
            const float lit =
                smooth(-0.02F, 0.05F, (p.x - root.x) + (0.05F * cloudy(p.x * 70.0F, p.y * 22.0F, 3, 143U)));
            // It goes into the grass.
            const float grass = topOf(ours, p.x) + 0.016F - (folded(p.x * 170.0F, 0.7F, 2, 147U) * 0.016F);
            color = mix(color, mix(hex(0x4A3340), hex(0xA9785A), lit),
                        cover(away, sheet.pixel()) * smooth(grass + 0.001F, grass - 0.001F, p.y));
        },
        root.x - (0.3F * s), root.y - (0.8F * s), root.x + (0.3F * s), root.y + 0.03F);
    leaves.clear();
    clump(-0.36F, 0.52F, 0.44F, 0.23F, 40, 151U);
    clump(0.38F, 0.55F, 0.46F, 0.25F, 42, 152U);
    clump(-0.05F, 0.78F, 0.66F, 0.29F, 70, 163U);
    clump(0.12F, 0.60F, 0.38F, 0.20F, 30, 154U);
    paintClouds(sheet, leaves, {hex(0xC6EA62), hex(0x6DB84E), hex(0x2C7A4C), sun, 1.35F, 0.0F, 0.45F, 157U});
    // Its shade on the grass, with the sun coming through it.
    sheet.each(
        [&](At p, Rgb& color) {
            const float away = lengthOf((p.x - root.x + 0.12F) / 0.40F, (p.y - root.y - 0.030F) / 0.055F);
            const float holes = smooth(0.12F, 0.34F, cloudy(p.x * 26.0F, p.y * 70.0F, 3, 161U));
            const float solid = cover(topOf(ours, p.x) - p.y, sheet.pixel());
            color = mix(color, color * 0.55F + hex(0x0A2A40) * 0.28F,
                        smooth(1.0F, 0.55F, away) * (1.0F - (holes * 0.85F)) * solid * 0.80F);
        },
        root.x - 0.56F, root.y - 0.05F, root.x + 0.32F, root.y + 0.10F);
    // A swing under the bough, and who sits by it.
    const float rope = root.x - (0.27F * s);
    const float seat = topOf(ours, rope) - 0.022F;
    sheet.each(
        [&](At p, Rgb& color) {
            const float lines = std::min(
                fromStroke(p, {rope - 0.014F, root.y - (0.55F * s)}, {rope - 0.016F, seat}, 0.0009F, 0.0009F),
                fromStroke(p, {rope + 0.018F, root.y - (0.56F * s)}, {rope + 0.018F, seat}, 0.0009F,
                           0.0009F));
            color = mix(color, hex(0xE8D2A8), cover(lines, sheet.pixel()));
            color = mix(color, hex(0x8C5A44),
                        cover(fromBox(p, {rope + 0.001F, seat}, 0.0235F, 0.0032F, 0.001F), sheet.pixel()));
        },
        rope - 0.04F, root.y - (0.6F * s), rope + 0.04F, seat + 0.01F);
    const float cx = wide * 0.560F;
    paintCat(sheet, {cx, topOf(ours, cx) + 0.004F}, 0.088F, hex(0x3A2E4A), hex(0xFFF0C8), {0.6F, -0.8F},
             -0.55F);
    // Flowers in the grass.
    Dice dice(171U);
    constexpr std::array<Rgb, 5> kFlowers = {
        {hex(0xFFFFFF), hex(0xFFE066), hex(0xFF9EC0), hex(0xFFFFFF), hex(0xC7A0FF)}};
    for (int i = 0; i < 420; ++i)
    {
        const float fx = dice.roll() * wide;
        const float from = topOf(ours, fx) + 0.006F;
        const float down = dice.roll();
        const At at{fx, lerp(from, 1.01F, std::pow(down, 0.7F))};
        const float near = (at.y - 0.76F) / 0.24F;
        const float r = lerp(0.0012F, 0.0052F, clamp01(near)) * dice.between(0.6F, 1.15F);
        const Rgb tone = kFlowers[static_cast<std::size_t>(
            cloudy(fx * 2.0F, at.y * 3.0F, 2, 173U) > 0.05F ? dice.roll() * 4.99F : dice.roll() * 1.99F)];
        sheet.each(
            [&](At p, Rgb& color) {
                const float dx = p.x - at.x;
                const float dy = (p.y - at.y) * 1.35F;
                const float away = lengthOf(dx, dy);
                const float petals =
                    r * (0.72F + (0.34F * std::cos((std::atan2(dy, dx) * 5.0F) + fx * 30.0F)));
                color = mix(color, tone, cover(away - petals, sheet.pixel()));
                color = mix(color, hex(0xFFC23C),
                            cover(away - (r * 0.28F), sheet.pixel()) * (r > 0.002F ? 1.0F : 0.0F));
            },
            at.x - (r * 1.3F), at.y - (r * 1.3F), at.x + (r * 1.3F), at.y + (r * 1.3F));
    }
    // Birds, far.
    for (int i = 0; i < 6; ++i)
    {
        const At at{wide * (0.545F + (0.020F * static_cast<float>(i)) + (0.006F * dice.roll())),
                    0.345F + (0.020F * dice.roll()) - (0.006F * static_cast<float>(i % 3))};
        const float r = dice.between(0.006F, 0.010F);
        sheet.each(
            [&](At p, Rgb& color) {
                const float away =
                    std::min(fromStroke(p, {at.x - r, at.y - (r * 0.32F)}, at, 0.0004F, 0.0010F),
                             fromStroke(p, at, {at.x + r, at.y - (r * 0.42F)}, 0.0010F, 0.0004F));
                color = mix(color, hex(0x4C6C98), cover(away, sheet.pixel()) * 0.85F);
            },
            at.x - 0.012F, at.y - 0.01F, at.x + 0.012F, at.y + 0.004F);
    }
    glow(sheet, {wide * 0.98F, 0.02F}, 0.75F, hex(0xFFF3C4), 0.42F);
    bloom(sheet, 0.86F, 0.03F, 0.16F);
    brushed(sheet, 0.0032F);
    finish(sheet, 0.14F, 1.06F, 0.016F);
}

// ---- the last train of the day
// -------------------------------------------------------------------------------

void paintStation(Sheet& sheet)
{
    const float wide = sheet.wide();
    constexpr float kSea = 0.600F;     // the horizon
    const At far{wide * 0.430F, kSea}; // where the rails go
    const At sun{wide * 0.235F, 0.530F};
    constexpr std::array<Tone, 6> kSky = {{{0.0F, hex(0x2B3C86)},
                                           {0.18F, hex(0x5B5CA8)},
                                           {0.34F, hex(0xB177AE)},
                                           {0.46F, hex(0xF0958F)},
                                           {0.55F, hex(0xFFC07E)},
                                           {0.62F, hex(0xFFE3A6)}}};
    sheet.each([&](At p, Rgb& color) {
        color = ramp(kSky, p.y + (cloudy(p.x * 1.1F, p.y * 2.0F, 3, 11U) * 0.025F));
        const float n = cloudy((p.x * 1.2F) + 5.0F, p.y * 9.0F, 6, 13U);
        const float under = cloudy((p.x * 1.2F) + 5.0F, (p.y + 0.012F) * 9.0F, 6, 13U) - n;
        color = mix(color, mix(hex(0x6B5AA2), hex(0xFFC9A8), clamp01(0.45F + (under * 5.0F))),
                    smooth(0.02F, 0.46F, n) * smooth(0.52F, 0.10F, p.y) * 0.72F);
    });
    glow(sheet, sun, 0.80F, hex(0xFFB05E), 0.46F);
    glow(sheet, sun, 0.26F, hex(0xFFF0C0), 0.70F);
    sheet.each(
        [&](At p, Rgb& c) {
            c = mix(c, hex(0xFFFBE4), cover(fromCircle(p, sun, 0.036F), sheet.pixel() * 2.0F));
        },
        sun.x - 0.05F, sun.y - 0.05F, sun.x + 0.05F, sun.y + 0.05F);
    const At light{-0.72F, 0.15F};
    // A thunderhead far over the sea, on fire on one side.
    std::vector<Puff> tower = heap({wide * 0.690F, 0.610F}, 0.60F, 0.47F, 120, 21U);
    const auto more = heap({wide * 0.860F, 0.615F}, 0.56F, 0.27F, 60, 22U);
    tower.insert(tower.end(), more.begin(), more.end());
    const auto less = heap({wide * 0.530F, 0.612F}, 0.34F, 0.15F, 36, 23U);
    tower.insert(tower.end(), less.begin(), less.end());
    paintClouds(sheet, tower, {hex(0xFFE3B8), hex(0xF29A9C), hex(0x7A62A8), light, 1.1F, 0.0F, 0.55F, 25U});
    std::vector<Puff> low;
    for (int i = 0; i < 8; ++i)
    {
        const auto one = heap({wide * (0.02F + (0.135F * static_cast<float>(i))), 0.612F}, 0.26F,
                              0.060F + (0.03F * chance(i, 2, 7U)), 16, 60U + static_cast<std::uint32_t>(i));
        low.insert(low.end(), one.begin(), one.end());
    }
    paintClouds(sheet, low, {hex(0xFFDDB0), hex(0xF0A79C), hex(0xA07BB0), light, 0.9F, 0.18F, 0.40F, 27U});

    // The sea, and the sun's road on it.
    const Sheet above = sheet;
    sheet.each(
        [&](At p, Rgb& color) {
            const float near = clamp01((p.y - kSea) / 0.30F);
            const float wave = cloudy(p.x * lerp(26.0F, 9.0F, near), p.y * lerp(260.0F, 90.0F, near), 4, 31U);
            Rgb sea = mix(above.at(p.x + (wave * 0.012F), kSea - ((p.y - kSea) * 0.85F) + (wave * 0.018F)),
                          hex(0x4A4E98), lerp(0.30F, 0.62F, near));
            const float off = (p.x - sun.x) / lerp(0.045F, 0.17F, near);
            const float shards =
                smooth(-0.05F, 0.28F,
                       cloudy(p.x * lerp(44.0F, 16.0F, near), p.y * lerp(420.0F, 150.0F, near), 3, 33U));
            sea = screen(sea, hex(0xFFD58E), std::exp(-off * off) * shards * 0.95F);
            color = mix(color, sea, cover(kSea - p.y, sheet.pixel()));
        },
        0.0F, kSea - 0.002F, wide, 0.92F);
    // A cape with its lighthouse.
    sheet.each(
        [&](At p, Rgb& color) {
            const float across = (p.x - (wide * 0.075F)) / 0.20F;
            const float top = kSea + 0.003F -
                              (0.050F * std::max(0.0F, 1.0F - (across * across)) *
                               (0.7F + (0.5F * folded(p.x * 11.0F, 0.2F, 4, 41U))));
            color =
                mix(color, mix(hex(0x5D4A86), hex(0xB9708E), smooth(0.0F, 1.0F, across)),
                    std::abs(across) < 1.0F ? cover(std::max(top - p.y, p.y - kSea - 0.004F), sheet.pixel())
                                            : 0.0F);
            const float lx = wide * 0.090F;
            const float ly = kSea - 0.044F;
            const std::array<At, 4> house = {{{lx - 0.0055F, ly + 0.004F},
                                              {lx - 0.0036F, ly - 0.040F},
                                              {lx + 0.0036F, ly - 0.040F},
                                              {lx + 0.0055F, ly + 0.004F}}};
            color = mix(color, mix(hex(0xB99AC0), hex(0xFFE9CF), smooth(lx - 0.003F, lx + 0.004F, p.x)),
                        cover(fromPolygon(p, house), sheet.pixel()));
            color = mix(color, hex(0xFFF3B0),
                        cover(fromBox(p, {lx, ly - 0.044F}, 0.0026F, 0.0034F), sheet.pixel()));
            color = mix(color, hex(0x7A3E64),
                        cover(fromBox(p, {lx, ly - 0.049F}, 0.0042F, 0.0018F, 0.001F), sheet.pixel()));
        },
        0.0F, 0.48F, 0.40F, kSea + 0.01F);
    glow(sheet, {wide * 0.090F, kSea - 0.088F}, 0.05F, hex(0xFFF0A0), 0.7F);

    // One stands on the platform; the line lies lower, on the left of it, and beyond it the sea. Lengths are
    // of the place itself: a point of the ground is seen `eye` over its depth below the horizon.
    constexpr float kEye = 0.165F;   // over the platform
    constexpr float kLow = 0.275F;   // over the rails
    constexpr float kEdge = -0.075F; // where the platform ends
    const auto onGround = [&](At p, float eye) {
        return At{(p.x - far.x) * eye / std::max(1e-4F, p.y - kSea), eye / std::max(1e-4F, p.y - kSea)};
    };
    const auto seen = [&](float x, float depth, float eye) {
        return At{far.x + (x / depth), kSea + (eye / depth)};
    };
    sheet.each(
        [&](At p, Rgb& color) {
            const At g = onGround(p, kLow);
            const float left = -1.20F + (0.06F * noise(g.y * 1.7F, 0.3F, 51U));
            const float blades = cloudy(p.x * 46.0F, p.y * 30.0F, 4, 53U);
            if (g.x < left - 0.42F + (blades * 0.12F))
            {
                return;
            }
            // Grass on the slope to the sea.
            Rgb tone = mix(hex(0x3E3A6A), hex(0xEDB070),
                           smooth(-0.25F, 0.55F, blades + (0.35F * smooth(left, left - 0.35F, g.x))));
            const float bed = smooth(left, left + 0.08F, g.x);
            const float near = clamp01(5.0F / g.y);
            const float stones = noise(g.x * 30.0F, g.y * 30.0F, 57U) * near;
            tone = mix(tone, mix(hex(0x54456E), hex(0xBE8F94), clamp01(0.45F + (stones * 0.55F))), bed);
            // Sleepers, close and closer.
            const float sleeper = smooth(0.30F, 0.22F, std::abs(std::fmod(g.y * 2.5F, 1.0F) - 0.5F)) *
                                  smooth(0.40F, 0.38F, std::abs(g.x + 0.665F));
            tone = mix(tone, hex(0x46304A), sleeper * 0.85F * clamp01(9.0F / g.y));
            for (const float at : {-0.90F, -0.43F})
            {
                const float rail = std::abs(g.x - at);
                tone = mix(tone, hex(0x35294A), smooth(0.034F, 0.026F, rail) * 0.8F);
                tone = mix(tone, mix(hex(0xFFE6BC), hex(0xEDA48E), clamp01(1.7F - (g.y * 0.14F))),
                           smooth(0.016F, 0.010F, rail));
            }
            // In the shade of the platform.
            tone = mix(tone, tone * 0.62F, smooth(-0.30F, -0.14F, g.x) * 0.8F);
            color = mix(color, mix(tone, hex(0xFFC890), clamp01(g.y / 26.0F) * 0.55F),
                        cover(kSea - p.y + 0.0015F, sheet.pixel()));
        },
        0.0F, kSea, wide, 1.0F);
    // The train that is leaving, small already.
    const At train = seen(-0.665F, 11.5F, kLow);
    const float size = 0.0235F;
    sheet.each(
        [&](At p, Rgb& color) {
            const At c{train.x, train.y - (size * 1.02F)};
            color = mix(color,
                        mix(hex(0xFFDCA4), hex(0xC4627A), smooth(c.x - size * 0.6F, c.x + size * 0.6F, p.x)),
                        cover(fromBox(p, c, size * 0.76F, size * 0.94F, size * 0.22F), sheet.pixel()));
            color = mix(color, hex(0x3A2C4E),
                        cover(fromBox(p, {train.x, train.y - (size * 0.10F)}, size * 0.66F, size * 0.13F),
                              sheet.pixel()));
            color =
                mix(color, hex(0x46386E),
                    cover(fromBox(p, {c.x, c.y - (size * 0.32F)}, size * 0.59F, size * 0.31F, size * 0.08F),
                          sheet.pixel()));
            color =
                mix(color, hex(0xFFF2C4),
                    cover(fromBox(p, {c.x, c.y - (size * 0.32F)}, size * 0.52F, size * 0.24F, size * 0.05F),
                          sheet.pixel()) *
                        0.75F);
            for (const float side : {-0.47F, 0.47F})
            {
                color = mix(color, hex(0xFF5A4E),
                            cover(fromCircle(p, {c.x + (side * size), c.y + (size * 0.50F)}, size * 0.10F),
                                  sheet.pixel()));
            }
        },
        train.x - 0.04F, train.y - 0.06F, train.x + 0.04F, train.y + 0.01F);
    for (const float side : {-0.47F, 0.47F})
    {
        glow(sheet, {train.x + (side * size), train.y - (size * 0.52F)}, 0.024F, hex(0xFF5A4E), 0.75F);
    }

    // Poles along it, and the wires they carry.
    std::vector<At> arms;
    for (const float depth : {1.55F, 2.35F, 3.6F, 5.6F, 8.6F, 13.0F, 20.0F})
    {
        const At foot = seen(-1.12F, depth, kLow);
        const float scale = 1.0F / depth;
        const At head{foot.x, foot.y - (scale * 1.13F)};
        const float thick = scale * 0.0105F;
        const Rgb tone = mix(hex(0x33284E), hex(0xE59A84), clamp01(depth / 24.0F));
        sheet.each(
            [&](At p, Rgb& color) {
                float away = fromStroke(p, foot, head, thick * 1.15F, thick * 0.80F);
                away = std::min(away, fromStroke(p, {head.x - (scale * 0.05F), head.y + (scale * 0.07F)},
                                                 {head.x + (scale * 0.46F), head.y + (scale * 0.07F)},
                                                 thick * 0.55F, thick * 0.45F));
                away = std::min(away, fromStroke(p, {head.x, head.y + (scale * 0.24F)},
                                                 {head.x + (scale * 0.34F), head.y + (scale * 0.07F)},
                                                 thick * 0.35F, thick * 0.35F));
                away = std::min(away, fromStroke(p, {head.x + (scale * 0.42F), head.y + (scale * 0.07F)},
                                                 {head.x + (scale * 0.42F), head.y + (scale * 0.105F)},
                                                 thick * 0.4F, thick * 0.4F));
                const float lit = smooth(thick * 0.1F, -thick * 0.7F, p.x - foot.x);
                color = mix(color, mix(tone, hex(0xFFB98A), lit * 0.55F), cover(away, sheet.pixel()));
            },
            foot.x - (scale * 0.1F), head.y - 0.01F, foot.x + (scale * 0.5F), foot.y + 0.002F);
        arms.push_back({head.x + (scale * 0.42F), head.y + (scale * 0.105F)});
        arms.push_back({head.x - (scale * 0.04F), head.y + (scale * 0.055F)});
    }
    // From the nearest pole they go on over one's head.
    arms.insert(arms.begin(),
                {At{arms[0].x - 0.62F, arms[0].y - 0.42F}, At{arms[1].x - 0.62F, arms[1].y - 0.42F}});
    for (std::size_t i = 2; i < arms.size(); ++i)
    {
        const At a = arms[i - 2];
        const At b = arms[i];
        const float sag = std::abs(a.y - b.y) * 0.07F;
        At before = a;
        for (int k = 1; k <= 14; ++k)
        {
            const float t = static_cast<float>(k) / 14.0F;
            const At now{lerp(a.x, b.x, t), lerp(a.y, b.y, t) + (sag * 4.0F * t * (1.0F - t))};
            sheet.each(
                [&](At p, Rgb& c) {
                    c = mix(c, hex(0x3A2C54),
                            cover(fromStroke(p, before, now, 0.0009F, 0.0008F), sheet.pixel()) * 0.85F);
                },
                std::min(before.x, now.x) - 0.002F, std::min(before.y, now.y) - 0.002F,
                std::max(before.x, now.x) + 0.002F, std::max(before.y, now.y) + 0.002F);
            before = now;
        }
    }

    // The platform: its edge, the yellow line, its slabs, and long shadows away from the sun.
    sheet.each(
        [&](At p, Rgb& color) {
            const At g = onGround(p, kEye);
            const float solid = cover((far.x + (kEdge / kEye * (p.y - kSea))) - p.x, sheet.pixel() * 1.5F);
            if (solid <= 0.0F || g.y > 60.0F)
            {
                return;
            }
            const float near = clamp01(3.4F / g.y);
            const float slabs = std::min(std::abs(std::fmod((g.x + 9.0F) * 5.2F, 1.0F) - 0.5F),
                                         std::abs(std::fmod(g.y * 5.2F, 1.0F) - 0.5F));
            Rgb tone =
                mix(hex(0xA57C92), hex(0xF3B896),
                    clamp01(0.62F + (0.30F * noise(g.x * 7.0F, g.y * 7.0F, 71U) * near) - (g.x * 0.55F)));
            tone = mix(tone, hex(0x6E5078), smooth(0.040F, 0.018F, slabs) * 0.42F * near);
            tone = mix(tone, hex(0xFCE6CC), smooth(kEdge + 0.030F, kEdge + 0.026F, g.x) * 0.80F);
            const float yellow = smooth(0.030F, 0.027F, std::abs(g.x - kEdge - 0.105F));
            const float studs = smooth(0.34F, 0.20F,
                                       lengthOf(std::fmod((g.x + 9.0F) * 48.0F, 1.0F) - 0.5F,
                                                std::fmod(g.y * 48.0F, 1.0F) - 0.5F)) *
                                near;
            tone = mix(tone, mix(hex(0xE8A63E), hex(0xFFDF86), studs), yellow * 0.94F);
            // The roof's shade.
            tone = mix(tone, mix(tone * 0.60F, hex(0x4A3A70), 0.25F),
                       smooth(0.115F, 0.150F, g.x + (0.02F * noise(g.y * 3.0F, 0.5F, 75U))) * 0.80F);
            color = mix(color, mix(tone, hex(0xFFC890), clamp01(g.y / 16.0F) * 0.5F), solid);
        },
        0.0F, kSea + 0.001F, wide, 1.0F);

    // Its roof on posts, a bench, and who has nowhere to be.
    const Rgb ink = hex(0x2E2346);
    const At eaves0 = seen(0.115F, 0.24F, kEye - 0.62F);
    const At eaves1 = seen(0.115F, 5.0F, kEye - 0.62F);
    const At back1 = seen(0.62F, 5.0F, kEye - 0.62F);
    const At back0 = seen(0.62F, 0.24F, kEye - 0.62F);
    const std::array<At, 4> under = {{eaves0, eaves1, back1, back0}};
    sheet.each(
        [&](At p, Rgb& color) {
            const float solid = cover(fromPolygon(p, under), sheet.pixel());
            if (solid > 0.0F)
            {
                const float depth = (kEye - 0.62F) / std::min(-1e-4F, p.y - kSea);
                const float beam = std::abs(std::fmod(depth * 3.4F, 1.0F) - 0.5F);
                const float board = std::abs(std::fmod(((p.x - far.x) * depth * 15.0F) + 9.0F, 1.0F) - 0.5F);
                Rgb tone = mix(hex(0x5B3E62), hex(0x8E5A6C), smooth(0.05F, 0.5F, board));
                tone = mix(tone, ink, smooth(0.16F, 0.10F, beam) * 0.85F);
                tone = mix(tone, hex(0xFFB07C), smooth(0.26F, 0.115F, (p.x - far.x) * depth) * 0.45F);
                color = mix(color, mix(tone, hex(0xF2A68C), clamp01(depth / 7.0F) * 0.5F), solid);
            }
            color = mix(color, mix(hex(0xF0A07E), ink, 0.35F),
                        cover(fromStroke(p, eaves0, eaves1, 0.022F, 0.0016F), sheet.pixel()));
        },
        far.x, 0.0F, wide, kSea);
    for (const float depth : {0.44F, 0.72F, 1.15F, 1.85F, 3.0F})
    {
        const At foot = seen(0.335F, depth, kEye);
        const At head = seen(0.335F, depth, kEye - 0.62F);
        const float scale = 1.0F / depth;
        sheet.each(
            [&](At p, Rgb& color) {
                float away = fromStroke(p, foot, head, scale * 0.0095F, scale * 0.0095F);
                away = std::min(away, fromStroke(p, {foot.x, head.y + (scale * 0.13F)},
                                                 {foot.x - (scale * 0.12F), head.y + (scale * 0.005F)},
                                                 scale * 0.0055F, scale * 0.0055F));
                away = std::min(away, fromStroke(p, {foot.x, head.y + (scale * 0.13F)},
                                                 {foot.x + (scale * 0.12F), head.y + (scale * 0.005F)},
                                                 scale * 0.0055F, scale * 0.0055F));
                away = std::min(away, fromBox(p, {foot.x, foot.y - (scale * 0.018F)}, scale * 0.017F,
                                              scale * 0.018F, scale * 0.004F));
                const float lit = smooth(scale * 0.003F, -scale * 0.008F, p.x - foot.x);
                color = mix(color,
                            mix(mix(ink, hex(0xB0707C), clamp01(depth / 5.0F)), hex(0xF59C7E), lit * 0.65F),
                            cover(away, sheet.pixel()));
                const float shade = smooth(1.0F, 0.6F,
                                           lengthOf((p.x - foot.x - (scale * 0.055F)) / (scale * 0.075F),
                                                    (p.y - foot.y) / (scale * 0.008F)));
                color =
                    mix(color, color * 0.70F, shade * 0.5F * smooth(foot.x, foot.x + (scale * 0.01F), p.x));
            },
            foot.x - (scale * 0.14F), std::max(0.0F, head.y - 0.02F), foot.x + (scale * 0.14F),
            foot.y + (scale * 0.01F));
    }
    const At bench{wide * 0.665F, 0.925F};
    sheet.each(
        [&](At p, Rgb& color) {
            // Its shadow runs away from the sun.
            color =
                mix(color, color * 0.60F,
                    smooth(1.0F, 0.5F,
                           lengthOf((p.x - bench.x - 0.035F) / 0.18F, (p.y - bench.y - 0.002F) / 0.014F)) *
                        0.7F);
            float away = fromBox(p, {bench.x, bench.y - 0.052F}, 0.115F, 0.0055F, 0.002F);
            const float back = std::min(fromBox(p, {bench.x, bench.y - 0.094F}, 0.115F, 0.0070F, 0.002F),
                                        fromBox(p, {bench.x, bench.y - 0.116F}, 0.115F, 0.0070F, 0.002F));
            for (const float dx : {-0.098F, 0.098F})
            {
                away = std::min(away, fromBox(p, {bench.x + dx, bench.y - 0.028F}, 0.0045F, 0.028F));
                away =
                    std::min(away, fromStroke(p, {bench.x + dx, bench.y - 0.050F},
                                              {bench.x + dx + 0.004F, bench.y - 0.124F}, 0.0036F, 0.0032F));
            }
            color = mix(
                color,
                mix(hex(0x4A3350), hex(0xD98A6C), smooth(0.004F, -0.004F, p.y - bench.y + 0.0545F) * 0.8F),
                cover(away, sheet.pixel()));
            color =
                mix(color, mix(hex(0x6B4460), hex(0xF0A67C), smooth(bench.x + 0.10F, bench.x - 0.13F, p.x)),
                    cover(back, sheet.pixel()));
        },
        bench.x - 0.20F, bench.y - 0.14F, bench.x + 0.24F, bench.y + 0.03F);
    paintCat(sheet, {bench.x - 0.040F, bench.y - 0.0560F}, 0.094F, hex(0x241A3A), hex(0xFFC08A),
             {-0.9F, -0.25F}, -0.8F);
    // Somebody forgot a small red case.
    sheet.each(
        [&](At p, Rgb& color) {
            const At at{bench.x + 0.055F, bench.y - 0.0745F};
            color = mix(color, mix(hex(0xF2745E), hex(0x9C3A54), smooth(at.x - 0.02F, at.x + 0.022F, p.x)),
                        cover(fromBox(p, at, 0.0225F, 0.0165F, 0.003F), sheet.pixel()));
            color = mix(color, hex(0xFFD9A0),
                        cover(std::abs(p.x - at.x + 0.010F) - 0.0012F, sheet.pixel()) *
                            cover(fromBox(p, at, 0.0225F, 0.0165F, 0.003F), sheet.pixel()));
            color =
                mix(color, hex(0x5A2A48),
                    cover(std::abs(fromBox(p, {at.x, at.y - 0.0180F}, 0.0070F, 0.0045F, 0.002F)) - 0.0010F,
                          sheet.pixel()) *
                        smooth(at.y - 0.0155F, at.y - 0.0165F, p.y));
        },
        bench.x + 0.02F, bench.y - 0.11F, bench.x + 0.09F, bench.y - 0.05F);
    const At lamp{wide * 0.600F, 0.440F};
    sheet.each(
        [&](At p, Rgb& color) {
            color = mix(color, ink,
                        cover(fromStroke(p, {lamp.x, 0.250F}, {lamp.x, lamp.y - 0.018F}, 0.0012F, 0.0012F),
                              sheet.pixel()));
            const std::array<At, 4> shade = {{{lamp.x - 0.026F, lamp.y},
                                              {lamp.x - 0.007F, lamp.y - 0.020F},
                                              {lamp.x + 0.007F, lamp.y - 0.020F},
                                              {lamp.x + 0.026F, lamp.y}}};
            color = mix(color, hex(0x3F7A78), cover(fromPolygon(p, shade), sheet.pixel()));
            color = mix(color, hex(0xFFF2C0),
                        cover(fromEllipse(p, {lamp.x, lamp.y + 0.001F}, 0.0125F, 0.0060F), sheet.pixel()));
        },
        lamp.x - 0.04F, 0.24F, lamp.x + 0.04F, lamp.y + 0.02F);
    glow(sheet, lamp, 0.19F, hex(0xFFC777), 0.52F);
    // Birds going home.
    Dice dice(91U);
    for (int i = 0; i < 9; ++i)
    {
        const float k = static_cast<float>(i);
        const At at{(wide * 0.300F) + (std::abs(k - 4.0F) * 0.013F) + (k * 0.004F),
                    0.225F + (0.011F * (k - 4.0F)) + (0.003F * dice.roll())};
        const float r = dice.between(0.0075F, 0.0105F);
        sheet.each(
            [&](At p, Rgb& color) {
                const float away = std::min(
                    fromStroke(p, {at.x - r, at.y - (r * dice.between(0.32F, 0.32F))}, at, 0.0004F, 0.0011F),
                    fromStroke(p, at, {at.x + r, at.y - (r * 0.40F)}, 0.0011F, 0.0004F));
                color = mix(color, hex(0x3A2C5C), cover(away, sheet.pixel()) * 0.9F);
            },
            at.x - 0.014F, at.y - 0.01F, at.x + 0.014F, at.y + 0.004F);
    }
    bloom(sheet, 0.74F, 0.05F, 0.36F);
    brushed(sheet, 0.0030F);
    finish(sheet, 0.26F, 1.07F, 0.018F);
}

// ---- a wood in the morning
// ----------------------------------------------------------------------------------

void paintWood(Sheet& sheet)
{
    const float wide = sheet.wide();
    const At sun{wide * 0.330F, 0.075F};
    constexpr std::array<Tone, 5> kAir = {{{0.0F, hex(0xE9F7D8)},
                                           {0.22F, hex(0xBFE8C8)},
                                           {0.45F, hex(0x7CC4B0)},
                                           {0.68F, hex(0x4A9C98)},
                                           {0.85F, hex(0x2C6E78)}}};
    sheet.each([&](At p, Rgb& color) {
        const float away = lengthOf((p.x - sun.x) * 0.72F, p.y - sun.y);
        color = ramp(kAir, away * 1.02F + (cloudy(p.x * 3.0F, p.y * 3.0F, 4, 3U) * 0.05F));
    });
    glow(sheet, sun, 0.75F, hex(0xFFF7CC), 0.60F);
    // Trunks behind trunks, each row darker and nearer; the leaves of each hang over the one behind.
    struct Row
    {
        float foot, thick, gap;
        Rgb dark, lit;
        float haze;
        std::uint32_t seed;
    };
    const std::array<Row, 5> layers = {{{0.690F, 0.0060F, 0.040F, hex(0x6FB3A8), hex(0xA8DCC0), 0.55F, 11U},
                                        {0.715F, 0.0110F, 0.070F, hex(0x4C9390), hex(0x93CFAE), 0.36F, 23U},
                                        {0.750F, 0.0190F, 0.120F, hex(0x2F6C72), hex(0x7DBE94), 0.20F, 37U},
                                        {0.805F, 0.0330F, 0.225F, hex(0x1B4A56), hex(0x62A67C), 0.08F, 41U},
                                        {0.930F, 0.0640F, 0.620F, hex(0x0E2C3A), hex(0x3F7F64), 0.00F, 59U}}};
    for (std::size_t i = 0; i < layers.size(); ++i)
    {
        const Row& row = layers[i];
        Dice dice(row.seed);
        // Its ground first.
        const auto ground = [&](float x) {
            return row.foot - (0.022F * cloudy((x * 1.8F) + static_cast<float>(i), 0.7F, 3, row.seed)) -
                   (0.030F * smooth(0.30F, 0.95F, std::abs((x / wide) - 0.46F) * 2.0F));
        };
        sheet.each(
            [&](At p, Rgb& color) {
                const float fern =
                    folded(p.x * lerp(110.0F, 34.0F, static_cast<float>(i) / 4.0F), 0.4F, 3, row.seed + 3U) *
                    lerp(0.012F, 0.052F, static_cast<float>(i) / 4.0F);
                const float top = ground(p.x) - fern;
                const float solid = cover(top - p.y, sheet.pixel() * 1.4F);
                const float n =
                    cloudy(p.x * lerp(50.0F, 15.0F, static_cast<float>(i) / 4.0F),
                           p.y * lerp(90.0F, 28.0F, static_cast<float>(i) / 4.0F), 4, row.seed + 5U);
                Rgb tone = mix(row.dark, row.lit,
                               clamp01(0.25F + (n * 0.85F) + smooth(0.045F, 0.0F, p.y - top) * 0.35F));
                tone = mix(tone, hex(0xD3F0C8), row.haze * 0.8F);
                color = mix(color, tone, solid);
            },
            0.0F, 0.5F, wide, 1.0F);
        for (float x = -0.03F + (dice.roll() * row.gap); x < wide + 0.05F;
             x += row.gap * dice.between(0.55F, 1.55F))
        {
            // The middle stays open: that is where the light is.
            const float middle = std::abs((x / wide) - 0.40F);
            if (middle < 0.055F * static_cast<float>(i + 1U))
            {
                continue;
            }
            const float thick = row.thick * dice.between(0.75F, 1.35F);
            const float lean = dice.between(-0.05F, 0.05F);
            const At foot{x, ground(x) + (thick * 0.5F)};
            const std::uint32_t seed = static_cast<std::uint32_t>(dice.roll() * 90'000.0F);
            sheet.each(
                [&](At p, Rgb& color) {
                    const float up = (foot.y - p.y) / foot.y;
                    if (up < -0.02F)
                    {
                        return;
                    }
                    const float axis = foot.x + (lean * up) + (0.010F * std::sin((up * 4.0F) + x * 9.0F));
                    const float flare = 1.0F + (1.5F * std::exp(-std::max(up, 0.0F) * 20.0F));
                    const float half = thick * lerp(1.0F, 0.62F, clamp01(up)) * flare;
                    const float rough = cloudy(p.x * 60.0F, p.y * 9.0F, 3, seed) * thick * 0.28F;
                    const float away = std::abs(p.x - axis) - half + rough;
                    // Its roots go into the ferns.
                    const float ferns =
                        foot.y + (thick * 0.10F) -
                        (folded(p.x * 70.0F, 0.9F, 3, seed + 6U) * (0.010F + (thick * 0.75F)));
                    const float solid =
                        cover(away, sheet.pixel() * 1.2F) * smooth(ferns + 0.002F, ferns - 0.002F, p.y);
                    if (solid <= 0.0F)
                    {
                        return;
                    }
                    const float side = (axis - p.x) / half * (x > sun.x ? 1.0F : -1.0F);
                    const float bark =
                        cloudy(p.x * 130.0F / (1.0F + (thick * 20.0F)), p.y * 16.0F, 4, seed + 1U);
                    const float moss = smooth(0.30F, 0.0F, up) *
                                       smooth(-0.1F, 0.35F, cloudy(p.x * 40.0F, p.y * 30.0F, 3, seed + 2U));
                    Rgb tone = mix(row.dark, row.lit, clamp01(smooth(0.15F, 1.0F, side) + (bark * 0.35F)));
                    tone = mix(tone, mix(hex(0x4FA05A), hex(0xB6E07A), smooth(0.0F, 1.0F, side)),
                               moss * 0.55F * (1.0F - row.haze));
                    tone = mix(tone, hex(0xD3F0C8), row.haze);
                    color = mix(color, tone, solid);
                },
                x - (thick * 3.2F) - 0.06F, 0.0F, x + (thick * 3.2F) + 0.06F, foot.y + 0.01F);
        }
        // Leaves above.
        std::vector<Puff> crown;
        const float high = lerp(0.12F, 0.27F, static_cast<float>(i) / 4.0F);
        for (float x = -0.1F; x < wide + 0.2F; x += high * 0.62F)
        {
            const float open = smooth(0.05F, 0.42F, std::abs((x / wide) - 0.37F));
            const auto one = heap({x, lerp(-0.13F, 0.20F + (0.035F * static_cast<float>(i)), open) +
                                          (0.08F * noise(x * 3.0F, static_cast<float>(i), 61U))},
                                  high * 1.9F, high, 20, static_cast<std::uint32_t>(dice.roll() * 90'000.0F));
            crown.insert(crown.end(), one.begin(), one.end());
        }
        CloudLook leaves{mix(mix(row.lit, hex(0xE6F58E), 0.55F), hex(0xD3F0C8), row.haze),
                         mix(mix(row.lit, row.dark, 0.35F), hex(0xD3F0C8), row.haze),
                         mix(row.dark, hex(0xD3F0C8), row.haze * 0.8F),
                         {-0.2F, -0.9F},
                         1.7F,
                         0.04F,
                         0.15F,
                         71U + static_cast<std::uint32_t>(i)};
        paintClouds(sheet, crown, leaves);
        // Morning mist lies between this row and the next.
        sheet.each(
            [&](At p, Rgb& c) {
                c = mix(c, hex(0xDDF5DC),
                        std::exp(-std::pow((p.y - row.foot + 0.03F) / 0.085F, 2.0F)) *
                            lerp(0.42F, 0.0F, static_cast<float>(i) / 3.4F) *
                            clamp01(0.7F + (0.7F * cloudy(p.x * 2.6F, p.y * 9.0F, 4,
                                                          81U + static_cast<std::uint32_t>(i)))));
            },
            0.0F, 0.4F, wide, 0.95F);
    }
    // The sun's rays coming down through it all.
    sheet.each([&](At p, Rgb& color) {
        const float dx = p.x - sun.x;
        const float dy = p.y - sun.y + 0.16F;
        const float turn = std::atan2(dx, dy);
        const float rays = smooth(
            0.02F, 0.52F, cloudy(turn * 7.0F, 3.0F, 3, 91U) + (0.35F * noise(turn * 24.0F, 1.0F, 93U)));
        const float away = lengthOf(dx, dy);
        color = screen(color, hex(0xFFF6C4),
                       rays * smooth(1.05F, 0.15F, away) * smooth(1.25F, 0.35F, std::abs(turn)) * 0.46F);
    });
    // A brook, from the light to here.
    const auto brook = [&](float y) {
        const float t = clamp01((y - 0.735F) / 0.265F);
        return At{(wide * 0.405F) + (0.055F * std::sin((t * 5.2F) + 0.4F) * t) + (t * t * 0.10F),
                  0.150F * std::pow(t, 1.7F)};
    };
    const Sheet above = sheet;
    sheet.each(
        [&](At p, Rgb& color) {
            const At at = brook(p.y);
            const float bank = cloudy(p.x * 18.0F, p.y * 26.0F, 3, 101U) * at.y * 0.35F;
            const float away = std::abs(p.x - at.x) - at.y + bank;
            const float solid = cover(away, sheet.pixel() * 2.0F);
            if (solid <= 0.0F)
            {
                return;
            }
            const float wave = cloudy(p.x * 26.0F, p.y * 80.0F, 3, 103U);
            Rgb water = mix(above.at(p.x + (wave * 0.015F), std::max(0.05F, 1.32F - p.y + (wave * 0.03F))),
                            hex(0x2F7F88), 0.38F);
            water = screen(water, hex(0xF6FFE0), smooth(0.16F, 0.42F, wave) * 0.55F);
            water = mix(water, hex(0x1B4A56), smooth(-0.012F, 0.0F, away) * 0.5F);
            color = mix(color, water, solid);
        },
        0.0F, 0.735F, wide, 1.0F);
    // Stones, with moss on them, and on the largest one of ours.
    const auto stone = [&](At at, float w, float h, std::uint32_t seed) {
        sheet.each(
            [&](At p, Rgb& color) {
                const float rough = cloudy(p.x * 26.0F, p.y * 26.0F, 4, seed) * h * 0.22F;
                const float away = fromEllipse(p, at, w, h) + rough;
                const float solid =
                    cover(std::max(away, p.y - at.y - (h * 0.62F) +
                                             (folded(p.x * 80.0F, 0.3F, 3, seed + 4U) * h * 0.42F)),
                          sheet.pixel() * 1.3F);
                const float up = (at.y - p.y) / h;
                const float lit = smooth(-0.4F, 1.0F,
                                         up - ((p.x - at.x) / w * 0.45F) +
                                             (cloudy(p.x * 50.0F, p.y * 50.0F, 3, seed + 1U) * 0.4F));
                Rgb tone = mix(hex(0x22424C), hex(0x9DB8A8), lit);
                tone =
                    mix(tone, mix(hex(0x2F7A4A), hex(0xC2EA7A), lit),
                        smooth(0.05F, 0.55F, up + (cloudy(p.x * 34.0F, p.y * 34.0F, 3, seed + 2U) * 0.5F)) *
                            0.9F);
                color = mix(color, tone, solid);
            },
            at.x - (w * 1.3F), at.y - (h * 1.4F), at.x + (w * 1.3F), at.y + (h * 0.7F));
    };
    stone({wide * 0.350F, 0.835F}, 0.030F, 0.020F, 111U);
    stone({wide * 0.445F, 0.865F}, 0.042F, 0.027F, 113U);
    stone({wide * 0.310F, 0.925F}, 0.060F, 0.036F, 117U);
    stone({wide * 0.585F, 0.940F}, 0.155F, 0.075F, 119U);
    stone({wide * 0.690F, 0.985F}, 0.085F, 0.050F, 121U);
    paintCat(sheet, {wide * 0.575F, 0.876F}, 0.110F, hex(0x10222C), hex(0xF6FFC0), {-0.7F, -0.8F}, -0.6F);
    // Mushrooms that glow a little, where it is dark.
    Dice dice(131U);
    for (int i = 0; i < 26; ++i)
    {
        const bool left = i % 2 == 0;
        const At at{left ? dice.between(0.02F, wide * 0.20F) : dice.between(wide * 0.76F, wide * 0.99F),
                    dice.between(0.87F, 0.985F)};
        const float s = dice.between(0.008F, 0.020F);
        const Rgb cap = dice.roll() > 0.4F ? hex(0x9BFFE4) : hex(0xFFC4E2);
        sheet.each(
            [&](At p, Rgb& color) {
                color = mix(color, hex(0xE7F6E6),
                            cover(fromStroke(p, at, {at.x + (s * 0.1F), at.y - s}, s * 0.13F, s * 0.10F),
                                  sheet.pixel()));
                const float hat =
                    std::max(fromEllipse(p, {at.x + (s * 0.1F), at.y - s}, s * 0.62F, s * 0.50F),
                             p.y - at.y + (s * 0.92F));
                color = mix(
                    color,
                    mix(cap, {1.0F, 1.0F, 1.0F}, smooth(at.y - (s * 1.1F), at.y - (s * 1.5F), p.y) * 0.6F),
                    cover(hat, sheet.pixel()));
            },
            at.x - s, at.y - (s * 1.7F), at.x + s, at.y + (s * 0.2F));
        glow(sheet, {at.x + (s * 0.1F), at.y - (s * 1.1F)}, s * 4.2F, cap, 0.42F);
    }
    bloom(sheet, 0.72F, 0.05F, 0.30F);
    brushed(sheet, 0.0034F);
    // What floats in the light.
    for (int i = 0; i < 160; ++i)
    {
        const float side = dice.between(-1.0F, 1.0F);
        const float far = dice.roll();
        const At at{(wide * 0.36F) + (side * far * wide * 0.5F), dice.between(0.12F, 0.93F)};
        const float r = dice.between(0.0009F, 0.0030F);
        const float k = dice.between(0.35F, 0.95F);
        sheet.each(
            [&](At p, Rgb& c) {
                c = screen(c, hex(0xFFF9C0),
                           k * std::exp(-std::pow(lengthOf(p.x - at.x, p.y - at.y) / r, 2.0F)));
            },
            at.x - (r * 2.5F), at.y - (r * 2.5F), at.x + (r * 2.5F), at.y + (r * 2.5F));
    }
    finish(sheet, 0.36F, 1.06F, 0.018F);
}

constexpr std::array<Scene, 7> kScenes = {{{"moonlit-lake", paintLake},
                                           {"neon-rain", paintCity},
                                           {"first-snow", paintSnow},
                                           {"summer-hill", paintHill},
                                           {"aero-morning", paintAeroMorning},
                                           {"last-train", paintStation},
                                           {"quiet-wood", paintWood}}};

} // namespace

std::span<const Scene> scenes() noexcept
{
    return kScenes;
}

} // namespace rmw::paint
