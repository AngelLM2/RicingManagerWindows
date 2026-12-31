#include "Scenes.hpp"

#include <array>
#include <cmath>
#include <numbers>
#include <tuple>
#include <utility>
#include <vector>

// A morning as screens dreamed of around 2007: clean water, glass towers, grass with dew on it and bubbles
// that carry the whole landscape in them. Smooth, with no strokes of a brush.
namespace rmw::paint
{
namespace
{

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kShore = 0.640F; // where the lake begins

float lengthOf(float x, float y) noexcept
{
    return std::sqrt((x * x) + (y * y));
}

float bump(float x) noexcept
{
    return std::exp(-x * x);
}

// The sky, with the light of a sun that is just outside, and veils of light across it.
void paintSky(Sheet& sheet, At sun)
{
    constexpr std::array<Tone, 6> kSky = {{{0.00F, hex(0x0A57BE)},
                                           {0.18F, hex(0x1B80E0)},
                                           {0.36F, hex(0x4DB2F6)},
                                           {0.52F, hex(0x9ADCFC)},
                                           {0.62F, hex(0xDDF6FF)},
                                           {0.70F, hex(0xF6FFF4)}}};
    const float wide = sheet.wide();
    sheet.each([&](At p, Rgb& color) {
        color = ramp(kSky, p.y);
        const float dx = p.x - sun.x;
        const float dy = p.y - sun.y;
        const float away = lengthOf(dx, dy);
        // Rays, soft.
        const float turn = std::atan2(dy, dx);
        const float rays =
            smooth(-0.1F, 0.7F, noise(turn * 9.0F, 0.5F, 11U) + (0.5F * noise(turn * 23.0F, 2.5F, 12U)));
        color = screen(color, hex(0xFFFBE4), rays * 0.20F * smooth(1.35F, 0.10F, away));
        color = screen(color, hex(0xFFF8DC), 0.95F * std::exp(-away * 5.2F));
        // Veils: wide curves of light, bright along one side.
        struct Veil
        {
            float height, swing, slow, start, broad, strength;
            Rgb color;
        };
        const std::array<Veil, 4> veils = {{{0.250F, 0.115F, 2.1F, 0.4F, 0.105F, 0.42F, {0.60F, 0.95F, 1.0F}},
                                            {0.330F, 0.090F, 1.7F, 1.7F, 0.080F, 0.34F, {0.72F, 1.0F, 0.78F}},
                                            {0.165F, 0.075F, 2.6F, 3.1F, 0.070F, 0.26F, {0.85F, 0.96F, 1.0F}},
                                            {0.420F, 0.060F, 1.4F, 0.2F, 0.060F, 0.30F, {1.0F, 1.0F, 1.0F}}}};
        for (const Veil& veil : veils)
        {
            const float line =
                veil.height + (veil.swing * std::sin((p.x * veil.slow) + veil.start)) +
                (veil.swing * 0.35F * std::sin((p.x * veil.slow * 2.3F) + (veil.start * 2.0F)));
            const float below = (p.y - line) / veil.broad;
            const float body = below > 0.0F ? std::exp(-below * 2.4F) : 0.0F;
            const float edge = bump((p.y - line) / 0.0016F);
            const float ends =
                0.35F +
                (0.65F * smooth(0.0F, 1.0F, 0.5F + (0.5F * std::sin((p.x / wide * 5.0F) + veil.start))));
            color = screen(color, veil.color, ((body * 0.75F) + (edge * 0.55F)) * veil.strength * ends);
        }
    });
}

// Towers of glass on the far shore, and wind turbines; they are in the water too.
void paintCity(Sheet& sheet, float middle)
{
    struct Tower
    {
        float at, half, high, round;
    };
    constexpr std::array<Tower, 11> kTowers = {{{-0.250F, 0.013F, 0.060F, 1.0F},
                                                {-0.205F, 0.017F, 0.100F, 0.5F},
                                                {-0.165F, 0.012F, 0.074F, 1.0F},
                                                {-0.118F, 0.020F, 0.148F, 1.0F},
                                                {-0.072F, 0.014F, 0.108F, 0.4F},
                                                {-0.026F, 0.023F, 0.196F, 1.0F},
                                                {0.022F, 0.015F, 0.126F, 0.5F},
                                                {0.062F, 0.018F, 0.160F, 1.0F},
                                                {0.106F, 0.013F, 0.088F, 0.4F},
                                                {0.146F, 0.018F, 0.112F, 1.0F},
                                                {0.196F, 0.012F, 0.062F, 1.0F}}};
    for (const Tower& tower : kTowers)
    {
        const float x = middle + tower.at;
        const float top = kShore - tower.high;
        sheet.each(
            [&](At p, Rgb& color) {
                const float across = (p.x - x) / tower.half;
                // A rounded head, or one cut aslant.
                const float cap = tower.round > 0.9F
                                      ? top + (tower.half * 1.6F *
                                               (1.0F - std::sqrt(std::max(0.0F, 1.0F - (across * across)))))
                                      : top + ((across + 1.0F) * tower.half * tower.round);
                const float away =
                    std::max(std::max(std::abs(p.x - x) - tower.half, cap - p.y), p.y - kShore);
                const float solid = cover(away, sheet.pixel());
                if (solid <= 0.0F)
                {
                    return;
                }
                const float down = (p.y - top) / tower.high;
                Rgb glass = mix(hex(0x5FC4F2), hex(0xD2F4FF), smooth(0.0F, 1.0F, down));
                glass = mix(glass, hex(0x2E8FD6),
                            0.42F * smooth(0.1F, 0.95F, across)); // the side away from the sun
                const float floors = smooth(0.30F, 0.50F, std::abs(std::fmod(p.y * 170.0F, 1.0F) - 0.5F));
                glass = mix(glass, hex(0xF4FDFF), floors * 0.20F);
                glass = screen(glass, {1.0F, 1.0F, 1.0F},
                               0.62F * bump((across + 0.52F) / 0.20F)); // a stripe of light
                glass = mix(glass, hex(0xE4F9FF), 0.30F);               // air
                color = mix(color, glass, solid * 0.94F);
            },
            x - tower.half - 0.002F, top - 0.002F, x + tower.half + 0.002F, kShore + 0.002F);
    }
    for (const auto& [at, high, turn] : {std::tuple{-0.420F, 0.088F, 0.35F},
                                         {-0.350F, 0.066F, 1.10F},
                                         {0.330F, 0.092F, 0.75F},
                                         {0.405F, 0.070F, 0.10F}})
    {
        const At hub{middle + at, kShore - high};
        sheet.each(
            [&](At p, Rgb& color) {
                float away = fromStroke(p, {hub.x, kShore}, hub, 0.0017F, 0.0009F);
                for (int k = 0; k < 3; ++k)
                {
                    const float angle = turn + (static_cast<float>(k) * 2.0F * kPi / 3.0F);
                    away = std::min(away, fromStroke(p, hub,
                                                     {hub.x + (std::cos(angle) * high * 0.46F),
                                                      hub.y + (std::sin(angle) * high * 0.46F)},
                                                     0.0016F, 0.0004F));
                }
                color = mix(color, hex(0xFFFFFF), cover(away, sheet.pixel()) * 0.95F);
            },
            hub.x - (high * 0.5F), hub.y - (high * 0.5F), hub.x + (high * 0.5F), kShore + 0.002F);
    }
}

// The lake: what is over it upside down, broken by small waves, and light dancing on it.
void paintWater(Sheet& sheet, At sun)
{
    const Sheet over = sheet;
    sheet.each(
        [&](At p, Rgb& color) {
            const float solid = cover(kShore - p.y, sheet.pixel());
            if (solid <= 0.0F)
            {
                return;
            }
            const float down = p.y - kShore;
            const float near = clamp01(down / 0.36F);
            const float wave = cloudy(p.x * lerp(34.0F, 9.0F, near), p.y * lerp(420.0F, 74.0F, near), 4, 21U);
            const Rgb above = over.at(p.x + (wave * lerp(0.003F, 0.030F, near)),
                                      kShore - (down * 1.35F) - 0.001F + (wave * lerp(0.004F, 0.024F, near)));
            Rgb water = mix(hex(0x63D2F0), hex(0x0E7FC4), smooth(0.0F, 0.9F, near));
            water = mix(water, hex(0x12B8B0), 0.30F * smooth(0.25F, 1.0F, near));
            Rgb out = mix(water, above, lerp(0.74F, 0.34F, near));
            // Light in the crests, more of it under the sun.
            const float crest = smooth(0.16F, 0.52F, wave);
            const float path = bump((p.x - sun.x) / (0.24F + (down * 0.9F)));
            out = screen(out, {1.0F, 1.0F, 0.96F}, crest * (0.16F + (0.70F * path)));
            // A net of light, close by.
            const float net = std::pow(1.0F - folded(p.x * 11.0F, p.y * 30.0F, 3, 23U), 5.0F);
            out = screen(out, hex(0xD8FFF6), net * 0.34F * smooth(0.30F, 0.95F, near));
            color = mix(color, out, solid);
        },
        0.0F, kShore - 0.002F, 100.0F, 1.0F);
    // The far shore: a bright line.
    sheet.each(
        [&](At p, Rgb& color) {
            color = screen(color, {1.0F, 1.0F, 1.0F}, 0.55F * bump((p.y - kShore) / 0.0016F));
        },
        0.0F, kShore - 0.008F, 100.0F, kShore + 0.008F);
}

struct Hill
{
    float foot, high, at, broad;
    Rgb lit, shade;
    float close; // 0 far .. 1 near
    std::uint32_t seed;
};

float topOf(const Hill& hill, float x)
{
    const float away = (x - hill.at) / hill.broad;
    return hill.foot - (hill.high * bump(away)) +
           (0.004F * hill.close * cloudy(x * 2.6F, 1.0F, 2, hill.seed));
}

// Grass so even it shines, as glass would, with its blades seen near us.
void paintHill(Sheet& sheet, const Hill& hill)
{
    const float wide = sheet.wide();
    sheet.each(
        [&](At p, Rgb& color) {
            const float tuft = hill.close > 0.2F
                                   ? folded(p.x * lerp(210.0F, 88.0F, hill.close), 0.4F, 2, hill.seed + 5U) *
                                         lerp(0.0016F, 0.013F, hill.close * hill.close)
                                   : 0.0F;
            const float top = topOf(hill, p.x) - tuft;
            const float solid = cover(top - p.y, sheet.pixel() * 1.2F);
            if (solid <= 0.0F)
            {
                return;
            }
            const float down = p.y - top;
            const float slope = (topOf(hill, p.x + 0.02F) - topOf(hill, p.x - 0.02F)) * 11.0F;
            const float blades = cloudy((p.x * lerp(90.0F, 40.0F, hill.close)) + (p.y * 10.0F),
                                        p.y * lerp(120.0F, 34.0F, hill.close), 4, hill.seed + 9U);
            const float lit = 0.70F + (slope * 0.75F) - (down * 1.9F) + (blades * 0.42F * hill.close);
            Rgb tone = mix(hill.shade, hill.lit, smooth(0.0F, 1.0F, lit));
            // The crest is lit through, and a soft sheen lies under it.
            tone = screen(tone, hex(0xF4FF9C), 0.60F * std::exp(-down * lerp(80.0F, 34.0F, hill.close)));
            tone = screen(tone, hex(0xE8FFC0),
                          0.20F * bump((down - 0.055F) / 0.030F) * (1.0F - (0.5F * hill.close)));
            tone = mix(tone, hex(0xC8F2FF), lerp(0.42F, 0.0F, std::sqrt(hill.close)));
            color = mix(color, tone, solid);
        },
        0.0F, 0.45F, wide, 1.0F);
}

// A bubble: the landscape upside down in it, colors of a soap skin along its edge, a window's light on it.
void paintBubble(Sheet& sheet, const Sheet& behind, At at, float r, float turn, float strength = 1.0F)
{
    sheet.each(
        [&](At p, Rgb& color) {
            const float x = (p.x - at.x) / r;
            const float y = (p.y - at.y) / r;
            const float d = lengthOf(x, y);
            const float solid = cover((d - 1.0F) * r, sheet.pixel()) * strength;
            if (solid <= 0.0F)
            {
                return;
            }
            const float bulge = std::sqrt(std::max(0.0F, 1.0F - (d * d))); // 1 in the middle, 0 at the edge
            // What is behind, bent; near the edge it is all of the landscape, the other way up.
            const float bend = 1.0F - (0.42F * (1.0F - bulge));
            const Rgb through = behind.at(at.x + (x * r * bend), at.y + (y * r * bend));
            const Rgb turned = behind.at(at.x - (x * r * 3.4F), at.y - (y * r * 3.4F));
            const float rim = smooth(0.62F, 1.0F, d);
            Rgb out = mix(through, turned, 0.12F + (0.50F * rim));
            out = mix(out, {1.0F, 1.0F, 1.0F}, 0.05F);
            // The skin: its color goes around with the thickness.
            const float skin =
                (std::atan2(y, x) / kPi) + (d * 1.6F) + (0.35F * cloudy(x * 1.7F, y * 1.7F, 3, 31U)) + turn;
            const Rgb rainbow{0.5F + (0.5F * std::cos(2.0F * kPi * skin)),
                              0.5F + (0.5F * std::cos(2.0F * kPi * (skin - 0.33F))),
                              0.5F + (0.5F * std::cos(2.0F * kPi * (skin - 0.67F)))};
            out = screen(out, rainbow, 0.62F * std::pow(rim, 1.6F));
            // The edge: a thin line of light, brighter below, where light gathers.
            out =
                screen(out, {0.92F, 1.0F, 1.0F}, 0.85F * bump((d - 0.972F) / 0.020F) * (0.55F + (0.45F * y)));
            out = screen(out, {0.95F, 1.0F, 0.95F},
                         0.70F * smooth(0.55F, 0.98F, d) * smooth(0.10F, 0.95F, y) *
                             smooth(0.0F, 0.8F, 1.0F - std::abs(x)));
            // Above, a bent window; across from it, its echo; and one spark.
            const float wx = (x + 0.06F) / 0.60F;
            const float wy = (y + 0.60F + (0.26F * x * x)) / 0.20F;
            const float pane =
                smooth(1.0F, 0.72F, std::pow(std::abs(wx), 2.6F) + std::pow(std::abs(wy), 2.6F));
            out = screen(out, {1.0F, 1.0F, 1.0F}, pane * lerp(0.86F, 0.30F, clamp01((wy + 1.0F) / 2.0F)));
            out = screen(out, {1.0F, 1.0F, 1.0F},
                         0.95F * smooth(0.085F, 0.035F, lengthOf((x + 0.58F) * 0.9F, (y + 0.36F))));
            out = screen(out, {1.0F, 1.0F, 1.0F},
                         0.50F * smooth(0.14F, 0.05F, lengthOf(x - 0.46F, (y - 0.56F) * 1.4F)));
            color = mix(color, out, solid);
        },
        at.x - (r * 1.02F), at.y - (r * 1.02F), at.x + (r * 1.02F), at.y + (r * 1.02F));
    // The light it leaves around it.
    glow(sheet, at, r * 1.7F, hex(0xD6F6FF), 0.10F * strength);
}

// A drop of dew: a small lens on a blade.
void paintDrop(Sheet& sheet, const Sheet& behind, At at, float r)
{
    sheet.each(
        [&](At p, Rgb& color) {
            const float x = (p.x - at.x) / r;
            const float y = (p.y - at.y) / r;
            const float d = lengthOf(x, y);
            const float solid = cover((d - 1.0F) * r, sheet.pixel());
            Rgb out = behind.at(at.x - (x * r * 6.0F), at.y - 0.10F - (y * r * 9.0F));
            out = mix(out, hex(0x1F7A2A), 0.32F * smooth(0.2F, -0.9F, y));
            out = screen(out, hex(0xF2FFD8), 0.72F * smooth(0.0F, 0.95F, y) * smooth(1.05F, 0.4F, d));
            out = screen(out, {1.0F, 1.0F, 1.0F}, smooth(0.30F, 0.14F, lengthOf(x + 0.34F, y + 0.42F)));
            color = mix(color, out, solid);
            // Its shade, and the light that goes through it.
        },
        at.x - r, at.y - r, at.x + r, at.y + r);
}

// Long blades in front of all, bent by their own weight.
void paintBlades(Sheet& sheet, std::uint32_t seed)
{
    const float wide = sheet.wide();
    Dice dice(seed);
    struct Blade
    {
        At root, bend, tip;
        float thick;
        Rgb lit, shade;
    };
    std::vector<Blade> blades;
    for (int i = 0; i < 330; ++i)
    {
        // Few in the middle, many at the sides: the middle belongs to what is on the screen.
        const float side = dice.roll();
        const float x = side < 0.5F ? std::pow(dice.roll(), 1.7F) * wide * 0.46F
                                    : wide - (std::pow(dice.roll(), 1.7F) * wide * 0.46F);
        const float edge = std::abs((x / wide) - 0.5F) * 2.0F;
        const float high = lerp(0.030F, 0.150F, edge * edge) * dice.between(0.55F, 1.25F);
        const float lean = dice.between(-0.75F, 0.75F) * high;
        const float warm = dice.roll();
        blades.push_back({{x, 1.02F},
                          {x + (lean * 0.25F), 1.02F - (high * 0.75F)},
                          {x + lean, 1.02F - high - 0.01F},
                          dice.between(0.0022F, 0.0052F),
                          mix(hex(0xB6F03C), hex(0x7FDB2E), warm),
                          mix(hex(0x2E9A34), hex(0x157A3C), warm)});
    }
    for (const Blade& blade : blades)
    {
        const float left = std::min({blade.root.x, blade.bend.x, blade.tip.x}) - 0.01F;
        const float right = std::max({blade.root.x, blade.bend.x, blade.tip.x}) + 0.01F;
        const float top = std::min(blade.tip.y, blade.bend.y) - 0.01F;
        sheet.each(
            [&](At p, Rgb& color) {
                float away = 1.0F;
                float along = 0.0F;
                float across = 0.0F;
                At before = blade.root;
                constexpr int kParts = 9;
                for (int k = 1; k <= kParts; ++k)
                {
                    const float t = static_cast<float>(k) / kParts;
                    const float u = 1.0F - t;
                    const At next{
                        (u * u * blade.root.x) + (2.0F * u * t * blade.bend.x) + (t * t * blade.tip.x),
                        (u * u * blade.root.y) + (2.0F * u * t * blade.bend.y) + (t * t * blade.tip.y)};
                    const float ra =
                        blade.thick * std::sqrt(1.0F - ((static_cast<float>(k) - 1.0F) / kParts));
                    const float rb = blade.thick * std::sqrt(std::max(0.0F, 1.0F - t));
                    const float here = fromStroke(p, before, next, ra, rb);
                    if (here < away)
                    {
                        away = here;
                        along = t;
                        across = (p.x - lerp(before.x, next.x, 0.5F)) / std::max(ra, 0.0004F);
                    }
                    before = next;
                }
                const float solid = cover(away, sheet.pixel());
                if (solid > 0.0F)
                {
                    Rgb tone = mix(blade.shade, blade.lit,
                                   smooth(0.0F, 0.9F, along) * 0.75F + (across < 0.0F ? 0.25F : 0.0F));
                    tone = screen(tone, hex(0xF6FFB8), 0.30F * smooth(0.5F, 1.0F, along));
                    color = mix(color, tone, solid);
                }
            },
            left, top, right, 1.0F);
    }
}

} // namespace

void paintAeroMorning(Sheet& sheet)
{
    const float wide = sheet.wide();
    const At sun{wide * 0.335F, 0.015F};
    paintSky(sheet, sun);
    CloudLook bank{hex(0xFFFFFF), hex(0xE2F5FF), hex(0x9CD2F4), {-0.45F, -0.85F}, 0.7F, 0.10F, 0.45F, 41U};
    std::vector<Puff> clouds;
    for (int i = 0; i < 8; ++i)
    {
        const auto one = heap({wide * (0.04F + (0.135F * static_cast<float>(i))), kShore + 0.010F}, 0.32F,
                              0.075F + (0.055F * chance(i, 3, 7U)), 24, 44U + static_cast<std::uint32_t>(i));
        clouds.insert(clouds.end(), one.begin(), one.end());
    }
    paintClouds(sheet, clouds, bank);
    CloudLook high{hex(0xFFFFFF), hex(0xEFFAFF), hex(0xB4DEF8), {-0.45F, -0.85F}, 0.8F, 0.12F, 0.50F, 47U};
    paintClouds(sheet, heap({wide * 0.800F, 0.265F}, 0.34F, 0.100F, 40, 61U), high);
    paintClouds(sheet, heap({wide * 0.115F, 0.330F}, 0.24F, 0.070F, 28, 62U), high);
    paintCity(sheet, wide * 0.500F);
    paintWater(sheet, sun);

    // Hills at both sides; ours comes up from the right.
    const std::array<Hill, 5> hills = {
        {{0.835F, 0.211F, wide * 0.02F, 0.40F, hex(0x9BE05A), hex(0x3FAE62), 0.05F, 91U},
         {0.800F, 0.180F, wide * 1.00F, 0.42F, hex(0x9BE05A), hex(0x3FAE62), 0.05F, 92U},
         {0.935F, 0.260F, wide * -0.02F, 0.50F, hex(0xA2E83C), hex(0x2F9E42), 0.30F, 93U},
         {0.900F, 0.215F, wide * 1.03F, 0.56F, hex(0xA2E83C), hex(0x2F9E42), 0.34F, 94U},
         {1.040F, 0.205F, wide * 0.76F, 0.66F, hex(0xB2EE3A), hex(0x239038), 0.85F, 95U}}};
    for (std::size_t i = 0; i + 1 < hills.size(); ++i)
    {
        paintHill(sheet, hills[i]);
    }
    // Round trees on the near ones, as smooth as the rest.
    for (const auto& [at, hill, size] : {std::tuple{0.085F, std::size_t{2}, 0.082F},
                                         {0.140F, std::size_t{2}, 0.056F},
                                         {0.925F, std::size_t{3}, 0.094F},
                                         {0.868F, std::size_t{3}, 0.062F}})
    {
        const float x = wide * at;
        const At foot{x, topOf(hills[hill], x) + 0.006F};
        const At crown{x, foot.y - (size * 1.05F)};
        const float s = size;
        sheet.each(
            [&](At p, Rgb& color) {
                color = mix(color, mix(hex(0xB98A58), hex(0x6E4A34), smooth(-0.004F, 0.006F, p.x - foot.x)),
                            cover(fromStroke(p, foot, {foot.x, foot.y - (s * 0.6F)}, s * 0.070F, s * 0.045F),
                                  sheet.pixel()));
                const float lumps =
                    0.055F * std::sin((std::atan2(p.y - crown.y, p.x - crown.x) * 7.0F) + (at * 40.0F));
                const float d =
                    lengthOf(p.x - crown.x, (p.y - crown.y) * 1.02F) / (s * (0.66F + lumps * 0.6F));
                const float solid = cover((d - 1.0F) * s * 0.66F, sheet.pixel());
                const float lit = smooth(
                    1.25F, 0.0F, lengthOf(((p.x - crown.x) / s) + 0.26F, ((p.y - crown.y) / s) + 0.34F));
                Rgb tone = mix(hex(0x1F8A3C), hex(0xA6EA3E), lit);
                tone = screen(tone, hex(0xF2FFC4),
                              0.55F * smooth(0.30F, 0.05F,
                                             lengthOf(((p.x - crown.x) / s) + 0.24F,
                                                      (((p.y - crown.y) / s) + 0.36F) * 1.8F)));
                tone = screen(tone, hex(0xC8FFB0),
                              0.28F * smooth(0.78F, 1.0F, d) * smooth(0.0F, 0.6F, (p.y - crown.y) / s));
                color = mix(color, tone, solid);
            },
            x - s, foot.y - (s * 2.0F), x + s, foot.y + 0.01F);
    }
    paintHill(sheet, hills.back());

    // Who looks at the bubbles.
    const float cx = wide * 0.628F;
    paintCat(sheet, {cx, topOf(hills.back(), cx) + 0.005F}, 0.092F, hex(0x23324E), hex(0xE8FFF4),
             {-0.5F, -0.85F}, -0.45F);

    // Daisies.
    Dice dice(171U);
    for (int i = 0; i < 120; ++i)
    {
        const float fx = dice.roll() * wide;
        const float from = topOf(hills.back(), fx) + 0.012F;
        const At at{fx, lerp(from, 1.0F, std::pow(dice.roll(), 0.8F))};
        const float near = clamp01((at.y - 0.80F) / 0.20F);
        const float r = lerp(0.0018F, 0.0088F, near) * dice.between(0.75F, 1.15F);
        const float turn = dice.roll() * 6.0F;
        sheet.each(
            [&](At p, Rgb& color) {
                const float dx = p.x - at.x;
                const float dy = (p.y - at.y) * 1.45F;
                const float away = lengthOf(dx, dy);
                const float petals = r * (0.80F + (0.22F * std::cos((std::atan2(dy, dx) * 9.0F) + turn)));
                color = mix(color, mix(hex(0xFFFFFF), hex(0xCFE6F2), smooth(-r, r, dy)),
                            cover(away - petals, sheet.pixel()));
                color = mix(color, mix(hex(0xFFE24A), hex(0xF5A81C), smooth(-r * 0.3F, r * 0.3F, dy)),
                            cover(away - (r * 0.30F), sheet.pixel()));
            },
            at.x - (r * 1.2F), at.y - r, at.x + (r * 1.2F), at.y + r);
    }
    paintBlades(sheet, 77U);
    {
        const Sheet before = sheet;
        Dice drops(311U);
        for (int i = 0; i < 90; ++i)
        {
            const float side = drops.roll();
            const float x = side < 0.5F ? std::pow(drops.roll(), 1.5F) * wide * 0.45F
                                        : wide - (std::pow(drops.roll(), 1.5F) * wide * 0.45F);
            const float edge = std::abs((x / wide) - 0.5F) * 2.0F;
            paintDrop(sheet, before, {x, 1.0F - (lerp(0.01F, 0.11F, edge * edge) * drops.roll())},
                      drops.between(0.0022F, 0.0068F));
        }
    }

    // The bubbles: the large ones at the sides of the middle, the small ones rising from the lake.
    const Sheet landscape = sheet;
    for (const auto& [x, y, r, turn] : {std::tuple{0.455F, 0.385F, 0.088F, 0.10F},
                                        {0.548F, 0.560F, 0.046F, 0.45F},
                                        {0.395F, 0.610F, 0.033F, 0.70F},
                                        {0.585F, 0.255F, 0.030F, 0.25F},
                                        {0.340F, 0.265F, 0.040F, 0.85F},
                                        {0.505F, 0.180F, 0.018F, 0.35F},
                                        {0.655F, 0.420F, 0.022F, 0.60F},
                                        {0.300F, 0.480F, 0.019F, 0.15F},
                                        {0.430F, 0.735F, 0.017F, 0.95F},
                                        {0.700F, 0.175F, 0.024F, 0.05F},
                                        {0.265F, 0.140F, 0.015F, 0.50F},
                                        {0.500F, 0.690F, 0.011F, 0.30F},
                                        {0.365F, 0.400F, 0.010F, 0.55F},
                                        {0.615F, 0.590F, 0.010F, 0.75F},
                                        {0.225F, 0.590F, 0.026F, 0.20F},
                                        {0.785F, 0.520F, 0.031F, 0.40F}})
    {
        paintBubble(sheet, landscape, {wide * x, y}, r, turn);
    }
    // The sun in the lens: a few pale rounds along its line.
    for (const auto& [t, r, k] : {std::tuple{0.55F, 0.045F, 0.07F},
                                  {0.80F, 0.022F, 0.09F},
                                  {1.25F, 0.070F, 0.05F},
                                  {1.45F, 0.030F, 0.08F}})
    {
        const At at{lerp(sun.x, wide * 0.5F, t), lerp(sun.y, 0.5F, t)};
        const float radius = r;
        const float strength = k;
        sheet.each(
            [&](At p, Rgb& color) {
                color = screen(color, hex(0xDFFFE8),
                               strength * cover(fromCircle(p, at, radius), sheet.pixel() * 3.0F));
            },
            at.x - radius - 0.01F, at.y - radius - 0.01F, at.x + radius + 0.01F, at.y + radius + 0.01F);
    }
    bloom(sheet, 0.86F, 0.028F, 0.22F);
    finish(sheet, 0.06F, 1.10F, 0.0F);
}

} // namespace rmw::paint
