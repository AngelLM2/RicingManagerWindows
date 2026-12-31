#include "Paint.hpp"

#include <array>
#include <atomic>
#include <numbers>
#include <thread>

namespace rmw::paint
{
namespace
{

constexpr float kTau = 2.0F * std::numbers::pi_v<float>;

std::uint32_t hashed(std::int32_t x, std::int32_t y, std::uint32_t seed) noexcept
{
    std::uint32_t h = (static_cast<std::uint32_t>(x) * 0x9E3779B1U) ^
                      (static_cast<std::uint32_t>(y) * 0x85EBCA77U) ^ (seed * 0xC2B2AE3DU);
    h ^= h >> 15U;
    h *= 0x2C1B3C6DU;
    h ^= h >> 12U;
    h *= 0x297A2D39U;
    h ^= h >> 15U;
    return h;
}

float lengthOf(float x, float y) noexcept
{
    return std::sqrt((x * x) + (y * y));
}

// Rows shared among the threads there are.
void rows(int from, int to, const std::function<void(int)>& work)
{
    const unsigned many = std::clamp(std::thread::hardware_concurrency(), 1U, 16U);
    std::atomic<int> next{from};
    const auto run = [&] {
        for (int y = next.fetch_add(4); y < to; y = next.fetch_add(4))
        {
            for (int i = y; i < std::min(y + 4, to); ++i)
            {
                work(i);
            }
        }
    };
    std::vector<std::thread> threads;
    for (unsigned i = 1; i < many; ++i)
    {
        threads.emplace_back(run);
    }
    run();
    for (std::thread& thread : threads)
    {
        thread.join();
    }
}

float lightOf(Rgb c) noexcept
{
    return (c.r * 0.30F) + (c.g * 0.59F) + (c.b * 0.11F);
}

} // namespace

Rgb ramp(std::span<const Tone> tones, float t) noexcept
{
    if (tones.empty())
    {
        return {};
    }
    if (t <= tones.front().at)
    {
        return tones.front().color;
    }
    for (std::size_t i = 1; i < tones.size(); ++i)
    {
        if (t <= tones[i].at)
        {
            const float part = (t - tones[i - 1].at) / std::max(1e-6F, tones[i].at - tones[i - 1].at);
            return mix(tones[i - 1].color, tones[i].color, part * part * (3.0F - (2.0F * part)));
        }
    }
    return tones.back().color;
}

float chance(std::int32_t x, std::int32_t y, std::uint32_t seed) noexcept
{
    return static_cast<float>(hashed(x, y, seed) >> 8U) / 16'777'216.0F;
}

float noise(float x, float y, std::uint32_t seed) noexcept
{
    const float fx = std::floor(x);
    const float fy = std::floor(y);
    const auto ix = static_cast<std::int32_t>(fx);
    const auto iy = static_cast<std::int32_t>(fy);
    const float dx = x - fx;
    const float dy = y - fy;
    const auto corner = [&](std::int32_t cx, std::int32_t cy) {
        // A slope of its own at each crossing.
        const std::uint32_t h = hashed(ix + cx, iy + cy, seed) & 7U;
        constexpr std::array<At, 8> kSlopes = {{{1.0F, 0.0F},
                                                {0.7071F, 0.7071F},
                                                {0.0F, 1.0F},
                                                {-0.7071F, 0.7071F},
                                                {-1.0F, 0.0F},
                                                {-0.7071F, -0.7071F},
                                                {0.0F, -1.0F},
                                                {0.7071F, -0.7071F}}};
        const At slope = kSlopes[h];
        return (slope.x * (dx - static_cast<float>(cx))) + (slope.y * (dy - static_cast<float>(cy)));
    };
    const auto fade = [](float t) { return t * t * t * ((t * ((t * 6.0F) - 15.0F)) + 10.0F); };
    const float u = fade(dx);
    const float v = fade(dy);
    return lerp(lerp(corner(0, 0), corner(1, 0), u), lerp(corner(0, 1), corner(1, 1), u), v) * 1.55F;
}

float cloudy(float x, float y, int octaves, std::uint32_t seed) noexcept
{
    float sum = 0.0F;
    float share = 0.5F;
    for (int i = 0; i < octaves; ++i)
    {
        sum += noise(x, y, seed + static_cast<std::uint32_t>(i) * 17U) * share;
        const float turned = (x * 1.616F) + (y * 1.212F);
        y = (y * 1.616F) - (x * 1.212F);
        x = turned;
        share *= 0.5F;
    }
    return sum;
}

float folded(float x, float y, int octaves, std::uint32_t seed) noexcept
{
    float sum = 0.0F;
    float share = 0.5F;
    float whole = 0.0F;
    for (int i = 0; i < octaves; ++i)
    {
        const float n = 1.0F - std::abs(noise(x, y, seed + static_cast<std::uint32_t>(i) * 31U));
        sum += n * n * share;
        whole += share;
        const float turned = (x * 1.616F) + (y * 1.212F);
        y = (y * 1.616F) - (x * 1.212F);
        x = turned;
        share *= 0.5F;
    }
    return sum / whole;
}

float Dice::roll() noexcept
{
    m_state = (m_state * 6'364'136'223'846'793'005ULL) + 1'442'695'040'888'963'407ULL;
    return static_cast<float>(m_state >> 40U) / 16'777'216.0F;
}

// ---- the sheet
// -------------------------------------------------------------------------------------------

Sheet::Sheet(int width, int height)
    : m_width(std::max(width, 16))
    , m_height(std::max(height, 9))
    , m_pixels(static_cast<std::size_t>(m_width) * static_cast<std::size_t>(m_height))
{
}

Rgb Sheet::at(float x, float y) const noexcept
{
    const float fx =
        std::clamp((x * static_cast<float>(m_height)) - 0.5F, 0.0F, static_cast<float>(m_width - 1));
    const float fy =
        std::clamp((y * static_cast<float>(m_height)) - 0.5F, 0.0F, static_cast<float>(m_height - 1));
    const int x0 = static_cast<int>(fx);
    const int y0 = static_cast<int>(fy);
    const auto x1 = static_cast<std::size_t>(std::min(x0 + 1, m_width - 1));
    const auto above = row(y0);
    const auto below = row(std::min(y0 + 1, m_height - 1));
    const float px = fx - static_cast<float>(x0);
    const auto from = static_cast<std::size_t>(x0);
    return mix(mix(above[from], above[x1], px), mix(below[from], below[x1], px), fy - static_cast<float>(y0));
}

void Sheet::each(const Brush& brush, float left, float top, float right, float bottom)
{
    const auto high = static_cast<float>(m_height);
    const int x0 = std::clamp(static_cast<int>(std::floor(left * high)), 0, m_width);
    const int x1 = std::clamp(static_cast<int>(std::ceil(right * high)), 0, m_width);
    const int y0 = std::clamp(static_cast<int>(std::floor(top * high)), 0, m_height);
    const int y1 = std::clamp(static_cast<int>(std::ceil(bottom * high)), 0, m_height);
    if (x0 >= x1)
    {
        return;
    }
    const auto stroke = [&](int y) {
        const auto line = row(y);
        const float at = (static_cast<float>(y) + 0.5F) / high;
        for (int x = x0; x < x1; ++x)
        {
            brush({(static_cast<float>(x) + 0.5F) / high, at}, line[static_cast<std::size_t>(x)]);
        }
    };
    constexpr int kWorthThreads = 60'000; // pixels: a star is painted before a thread would begin
    if ((x1 - x0) * (y1 - y0) < kWorthThreads)
    {
        for (int y = y0; y < y1; ++y)
        {
            stroke(y);
        }
        return;
    }
    rows(y0, y1, stroke);
}

// ---- shapes
// ----------------------------------------------------------------------------------------------

float fromCircle(At p, At middle, float radius) noexcept
{
    return lengthOf(p.x - middle.x, p.y - middle.y) - radius;
}

float fromEllipse(At p, At middle, float rx, float ry) noexcept
{
    const float x = (p.x - middle.x) / rx;
    const float y = (p.y - middle.y) / ry;
    const float k = lengthOf(x, y);
    const float slope = lengthOf(x / rx, y / ry);
    return slope > 0.0F ? k * (k - 1.0F) / slope : -std::min(rx, ry);
}

float fromBox(At p, At middle, float halfWidth, float halfHeight, float corner) noexcept
{
    const float dx = std::abs(p.x - middle.x) - halfWidth + corner;
    const float dy = std::abs(p.y - middle.y) - halfHeight + corner;
    return lengthOf(std::max(dx, 0.0F), std::max(dy, 0.0F)) + std::min(std::max(dx, dy), 0.0F) - corner;
}

float fromStroke(At p, At a, At b, float ra, float rb) noexcept
{
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float t =
        clamp01((((p.x - a.x) * dx) + ((p.y - a.y) * dy)) / std::max(1e-9F, (dx * dx) + (dy * dy)));
    return lengthOf(p.x - a.x - (dx * t), p.y - a.y - (dy * t)) - lerp(ra, rb, t);
}

float fromPolygon(At p, std::span<const At> corners) noexcept
{
    float nearest = 1e9F;
    bool inside = false;
    for (std::size_t i = 0, j = corners.size() - 1; i < corners.size(); j = i++)
    {
        const At a = corners[i];
        const At b = corners[j];
        const float dx = b.x - a.x;
        const float dy = b.y - a.y;
        const float t =
            clamp01((((p.x - a.x) * dx) + ((p.y - a.y) * dy)) / std::max(1e-12F, (dx * dx) + (dy * dy)));
        const float ax = p.x - a.x - (dx * t);
        const float ay = p.y - a.y - (dy * t);
        nearest = std::min(nearest, (ax * ax) + (ay * ay));
        if ((a.y > p.y) != (b.y > p.y) && p.x < ((b.x - a.x) * (p.y - a.y) / (b.y - a.y)) + a.x)
        {
            inside = !inside;
        }
    }
    return inside ? -std::sqrt(nearest) : std::sqrt(nearest);
}

// ---- clouds
// ----------------------------------------------------------------------------------------------

std::vector<Puff> heap(At at, float width, float height, int many, std::uint32_t seed)
{
    Dice dice(seed);
    std::vector<Puff> puffs;
    for (int i = 0; i < many; ++i)
    {
        // More of them low and in the middle; the higher, the smaller.
        const float up = dice.roll() * dice.roll();
        const float room = 1.0F - (up * 0.72F);
        const float side = (dice.roll() + dice.roll() - 1.0F) * room;
        const float r =
            lerp(0.34F, 0.13F, up) * dice.between(0.6F, 1.1F) * height * (1.0F - (0.45F * std::abs(side)));
        puffs.push_back({at.x + (side * width * 0.5F), at.y - (up * height * 0.86F) - (r * 0.25F), r});
    }
    return puffs;
}

void paintClouds(Sheet& sheet, std::span<const Puff> puffs, const CloudLook& look)
{
    if (puffs.empty())
    {
        return;
    }
    float left = 1e9F;
    float right = -1e9F;
    float top = 1e9F;
    float bottom = -1e9F;
    float largest = 0.0F;
    for (const Puff& puff : puffs)
    {
        left = std::min(left, puff.x - (puff.r * 1.6F));
        right = std::max(right, puff.x + (puff.r * 1.6F));
        top = std::min(top, puff.y - (puff.r * 1.6F));
        bottom = std::max(bottom, puff.y + (puff.r * 1.6F));
        largest = std::max(largest, puff.r);
    }
    // The balls near each part of it: most of a cloud is far from any one.
    const float cell = std::max(largest * 0.5F, 0.01F);
    const int across = static_cast<int>(std::ceil((right - left) / cell)) + 1;
    const int down = static_cast<int>(std::ceil((bottom - top) / cell)) + 1;
    std::vector<std::vector<Puff>> near(static_cast<std::size_t>(across) * static_cast<std::size_t>(down));
    for (const Puff& puff : puffs)
    {
        const float reach = puff.r * 1.55F;
        const auto index = [&](float x, float from, int most) {
            return std::clamp(static_cast<int>((x - from) / cell), 0, most - 1);
        };
        for (int y = index(puff.y - reach, top, down); y <= index(puff.y + reach, top, down); ++y)
        {
            for (int x = index(puff.x - reach, left, across); x <= index(puff.x + reach, left, across); ++x)
            {
                near[(static_cast<std::size_t>(y) * static_cast<std::size_t>(across)) +
                     static_cast<std::size_t>(x)]
                    .push_back(puff);
            }
        }
    }
    const float sunLength = std::sqrt((look.sun.x * look.sun.x) + (look.sun.y * look.sun.y) + 0.30F);
    const float sunX = look.sun.x / sunLength;
    const float sunY = look.sun.y / sunLength;
    const float sunZ = std::sqrt(0.30F) / sunLength;
    sheet.each(
        [&](At p, Rgb& color) {
            // Torn: every place is taken from a little beside it.
            const float torn = 0.030F * look.ragged;
            const float wx = cloudy(p.x * 7.0F, p.y * 7.0F, 5, look.seed) * torn * 1.2F;
            const float wy = cloudy((p.x * 7.0F) + 31.7F, (p.y * 7.0F) - 12.3F, 5, look.seed + 5U) * torn;
            const float fine = folded(p.x * 26.0F, p.y * 26.0F, 3, look.seed + 9U);
            const At q{p.x + wx, p.y + wy};
            const int cx = std::clamp(static_cast<int>((p.x - left) / cell), 0, across - 1);
            const int cy = std::clamp(static_cast<int>((p.y - top) / cell), 0, down - 1);
            float front = -1e9F;
            float nx = 0.0F;
            float ny = 0.0F;
            float nz = 1.0F;
            float edge = 1e9F;
            for (const Puff& puff : near[(static_cast<std::size_t>(cy) * static_cast<std::size_t>(across)) +
                                         static_cast<std::size_t>(cx)])
            {
                const float r = puff.r * (0.93F + (0.16F * fine));
                const float dx = q.x - puff.x;
                const float dy = q.y - puff.y;
                const float away = lengthOf(dx, dy);
                edge = std::min(edge, away - r);
                if (away < r)
                {
                    const float z = std::sqrt((r * r) - (away * away));
                    const float depth = z + (puff.y * 0.35F); // the lower ones are nearer
                    if (depth > front)
                    {
                        front = depth;
                        nx = dx / r;
                        ny = dy / r;
                        nz = z / r;
                    }
                }
            }
            const float solid = smooth(0.0035F, -0.0055F, edge);
            if (solid <= 0.0F)
            {
                return;
            }
            float lit = (nx * sunX) + (ny * sunY) + (nz * sunZ);
            lit += (fine - 0.55F) * 0.42F;
            lit += cloudy(p.x * 5.0F, p.y * 5.0F, 3, look.seed + 21U) * 0.25F;
            lit += look.heavy * (0.45F - (1.25F * clamp01((p.y - top) / (bottom - top))));
            // Three tones with soft borders, as a painter mixes them.
            Rgb tone = mix(look.shade, look.middle, smooth(-0.32F, 0.22F, lit));
            tone = mix(tone, look.light, smooth(0.26F, 0.72F, lit));
            color = mix(color, tone, solid * (1.0F - look.thin));
        },
        left, top, right, bottom);
}

// ---- lights
// ----------------------------------------------------------------------------------------------

void glow(Sheet& sheet, At at, float reach, Rgb color, float strength)
{
    sheet.each(
        [&](At p, Rgb& c) {
            const float away = lengthOf(p.x - at.x, p.y - at.y) / reach;
            if (away < 1.0F)
            {
                const float k = 1.0F - away;
                c = screen(c, color, strength * k * k * (0.35F + (0.65F * k * k)));
            }
        },
        at.x - reach, at.y - reach, at.x + reach, at.y + reach);
}

void paintStars(Sheet& sheet, const Sheet& sky, float floor, int many, std::uint32_t seed, float bright)
{
    Dice dice(seed);
    for (int i = 0; i < many; ++i)
    {
        const float up = dice.roll();
        const At at{dice.roll() * sheet.wide(), up * up * floor * 0.45F + (up * floor * 0.55F)};
        const float rare = dice.roll();
        const float size = rare > 0.985F ? 0.0020F : rare > 0.90F ? 0.0012F : 0.00068F;
        const float strength = bright * dice.between(0.35F, 1.0F) * smooth(floor, floor * 0.45F, at.y);
        const float warm = dice.roll();
        const Rgb color = warm > 0.8F   ? Rgb{1.0F, 0.86F, 0.74F}
                          : warm < 0.3F ? Rgb{0.74F, 0.86F, 1.0F}
                                        : Rgb{1.0F, 1.0F, 1.0F};
        const Rgb seen = sheet.at(at.x, at.y);
        const Rgb wanted = sky.at(at.x, at.y);
        if (std::abs(seen.r - wanted.r) + std::abs(seen.g - wanted.g) + std::abs(seen.b - wanted.b) > 0.16F)
        {
            continue;
        }
        const float reach = std::max(size * 3.2F, sheet.pixel() * 1.6F);
        const bool crossed = rare > 0.985F;
        sheet.each(
            [&](At p, Rgb& c) {
                const float dx = std::abs(p.x - at.x);
                const float dy = std::abs(p.y - at.y);
                const float away = lengthOf(dx, dy);
                float k = std::exp(-(away * away) / (size * size));
                if (crossed)
                {
                    k = std::max(k, 0.55F * std::exp(-(dx / (size * 3.4F)) - (dy / (size * 0.22F))));
                    k = std::max(k, 0.55F * std::exp(-(dy / (size * 3.4F)) - (dx / (size * 0.22F))));
                }
                c = screen(c, color, k * strength);
            },
            at.x - (reach * 2.5F), at.y - (reach * 2.5F), at.x + (reach * 2.5F), at.y + (reach * 2.5F));
    }
}

void paintRain(Sheet& sheet, int many, float slant, Rgb color, float strength, std::uint32_t seed)
{
    Dice dice(seed);
    for (int i = 0; i < many; ++i)
    {
        const float near = dice.roll();
        const At a{dice.between(-0.1F, sheet.wide() + 0.1F), dice.between(-0.05F, 1.0F)};
        const float length = lerp(0.018F, 0.070F, near * near);
        const At b{a.x + (slant * length), a.y + length};
        const float thick = std::max(lerp(0.00022F, 0.00075F, near), sheet.pixel() * 0.35F);
        const float k = strength * lerp(0.25F, 0.8F, dice.roll());
        sheet.each(
            [&](At p, Rgb& c) {
                const float away = fromStroke(p, a, b, thick * 0.4F, thick);
                c = screen(c, color,
                           k * std::exp(-std::max(away, 0.0F) / (thick * 0.8F)) * smooth(a.y, b.y, p.y));
            },
            std::min(a.x, b.x) - 0.003F, a.y, std::max(a.x, b.x) + 0.003F, b.y + 0.002F);
    }
}

// ---- trees and cats
// --------------------------------------------------------------------------------------

void paintFir(Sheet& sheet, At foot, float height, const TreeLook& look, std::uint32_t seed)
{
    // Boughs from the top down, each wider than the last, hanging at their ends.
    Dice dice(seed);
    struct Bough
    {
        At from;
        At to;
        float thick;
        float up; // 0 the foot .. 1 the top
        bool sunny;
    };
    std::vector<Bough> boughs;
    const int many = 26;
    const float lean = dice.between(-0.02F, 0.02F) * height;
    for (int i = 0; i < many; ++i)
    {
        const float up = 1.0F - ((static_cast<float>(i) + 0.6F) / static_cast<float>(many)); // of the crown
        const float y = foot.y - (height * (0.10F + (0.90F * up)));
        const float x = foot.x + (lean * up);
        const float reach = height * 0.24F * std::pow(1.0F - up, 0.82F);
        for (const float side : {-1.0F, 1.0F})
        {
            const float length = reach * dice.between(0.72F, 1.12F);
            boughs.push_back({{x, y},
                              {x + (side * length), y + (length * dice.between(0.34F, 0.58F))},
                              height * lerp(0.020F, 0.007F, up) * dice.between(0.8F, 1.25F),
                              up,
                              side * look.sun.x > 0.0F});
        }
    }
    const float half = height * 0.30F;
    const float pixel = sheet.pixel();
    sheet.each(
        [&](At p, Rgb& color) {
            float solid = cover(fromStroke(p, foot, {foot.x + lean, foot.y - (height * 0.97F)},
                                           height * 0.013F, height * 0.002F),
                                pixel);
            float lit = 0.12F;
            float snowed = 0.0F;
            const float needles = noise(p.x * 210.0F / std::max(height, 0.05F) * 0.35F,
                                        p.y * 120.0F / std::max(height, 0.05F) * 0.35F, seed) *
                                  0.010F * height;
            for (const Bough& bough : boughs)
            {
                if (p.y < bough.from.y - (height * 0.05F) || p.y > bough.to.y + (height * 0.06F))
                {
                    continue;
                }
                const float torn = needles * std::min(1.0F, bough.thick / (0.020F * height));
                const float away = fromStroke({p.x, p.y + (torn * 1.6F)}, bough.from, bough.to,
                                              bough.thick * 1.25F, bough.thick * 0.35F) +
                                   torn;
                const float here = cover(away, pixel * 1.3F);
                if (here > 0.0F)
                {
                    solid = std::max(solid, here);
                    // Its upper side catches the light (and the snow).
                    const float along = clamp01((p.x - bough.from.x) / (bough.to.x - bough.from.x));
                    const float axis = lerp(bough.from.y, bough.to.y, along);
                    const float over = smooth(bough.thick * 0.5F, -bough.thick * 0.9F, p.y - axis);
                    lit = std::max(lit * 0.6F, over * (bough.sunny ? 1.0F : 0.42F));
                    snowed = std::max(snowed * 0.5F,
                                      smooth(bough.thick * 0.30F, -bough.thick * 0.35F, p.y - axis));
                }
            }
            if (solid <= 0.0F)
            {
                return;
            }
            Rgb tone = mix(look.dark, look.lit, lit * 0.85F);
            if (look.snow > 0.0F)
            {
                tone = mix(tone, mix(look.snowShade, look.snowLit, lit), snowed * look.snow);
            }
            color = mix(color, tone, solid);
        },
        foot.x - half, foot.y - (height * 1.02F), foot.x + half, foot.y + (height * 0.02F));
}

void paintCat(Sheet& sheet, At foot, float size, Rgb dark, Rgb rim, At sun, float look)
{
    const float s = size;
    const At head{foot.x + (look * s * 0.06F), foot.y - (s * 0.74F)};
    const auto distance = [&](At p) {
        // The body: a drop, wide below.
        float away = fromEllipse(p, {foot.x, foot.y - (s * 0.24F)}, s * 0.27F, s * 0.25F);
        const auto blend = [](float a, float b, float k) {
            const float h = clamp01(0.5F + (0.5F * (b - a) / k));
            return lerp(b, a, h) - (k * h * (1.0F - h));
        };
        away = blend(away,
                     fromStroke(p, {foot.x, foot.y - (s * 0.30F)},
                                {foot.x + (look * s * 0.04F), foot.y - (s * 0.62F)}, s * 0.21F, s * 0.115F),
                     s * 0.10F);
        away = blend(away, fromEllipse(p, head, s * 0.185F, s * 0.155F), s * 0.035F);
        for (const float side : {-1.0F, 1.0F})
        {
            const std::array<At, 3> ear = {{{head.x + (side * s * 0.170F), head.y - (s * 0.045F)},
                                            {head.x + (side * s * 0.155F), head.y - (s * 0.265F)},
                                            {head.x + (side * s * 0.030F), head.y - (s * 0.130F)}}};
            away = std::min(away, fromPolygon(p, ear) - (s * 0.012F));
        }
        // The tail, around its side.
        At before{foot.x + (s * 0.20F), foot.y - (s * 0.05F)};
        for (int i = 1; i <= 8; ++i)
        {
            const float t = static_cast<float>(i) / 8.0F;
            const At now{foot.x + (s * (0.20F + (0.34F * t))),
                         foot.y - (s * (0.05F + (0.16F * std::sin(t * 2.6F) * t)))};
            away = std::min(
                away, fromStroke(p, before, now, s * lerp(0.050F, 0.036F, t), s * lerp(0.046F, 0.030F, t)));
            before = now;
        }
        return std::min(away, p.y > foot.y ? 1.0F : away);
    };
    const float reach = s * 0.75F;
    const float pixel = sheet.pixel();
    const float sunLength = std::max(1e-6F, lengthOf(sun.x, sun.y));
    sheet.each(
        [&](At p, Rgb& color) {
            const float away = distance(p);
            const float solid = cover(away, pixel);
            if (solid <= 0.0F)
            {
                return;
            }
            // A line of light where its edge faces it.
            const float toward =
                distance({p.x + (sun.x / sunLength * s * 0.035F), p.y + (sun.y / sunLength * s * 0.035F)});
            const float edge = smooth(-s * 0.012F, s * 0.022F, toward);
            color = mix(color, mix(dark, rim, edge), solid);
        },
        foot.x - reach, foot.y - (s * 1.15F), foot.x + reach, foot.y + (s * 0.03F));
}

// ---- the last touches
// -------------------------------------------------------------------------------------

namespace
{

// A running mean, three times: as good as a Gaussian.
void soften(std::vector<Rgb>& pixels, int width, int height, int reach)
{
    std::vector<Rgb> other(pixels.size());
    const auto line = [reach](const Rgb* from, Rgb* to, int count, std::ptrdiff_t step) {
        Rgb sum;
        const auto at = [&](int i) { return from[std::clamp(i, 0, count - 1) * step]; };
        for (int i = -reach; i <= reach; ++i)
        {
            sum = sum + at(i);
        }
        const float share = 1.0F / static_cast<float>((2 * reach) + 1);
        for (int i = 0; i < count; ++i)
        {
            to[i * step] = sum * share;
            sum = sum + at(i + reach + 1) + (at(i - reach) * -1.0F);
        }
    };
    for (int pass = 0; pass < 3; ++pass)
    {
        rows(0, height, [&](int y) {
            const std::ptrdiff_t from = static_cast<std::ptrdiff_t>(y) * width;
            line(pixels.data() + from, other.data() + from, width, 1);
        });
        rows(0, width, [&](int x) { line(other.data() + x, pixels.data() + x, height, width); });
    }
}

} // namespace

void bloom(Sheet& sheet, float from, float reach, float strength)
{
    // Of a quarter of the size: it is soft anyway.
    constexpr int kLess = 4;
    const int width = std::max(1, sheet.width() / kLess);
    const int height = std::max(1, sheet.height() / kLess);
    std::vector<Rgb> bright(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    rows(0, height, [&](int y) {
        for (int x = 0; x < width; ++x)
        {
            Rgb sum;
            for (int j = 0; j < kLess; ++j)
            {
                const auto line = sheet.row(std::min((y * kLess) + j, sheet.height() - 1));
                for (int i = 0; i < kLess; ++i)
                {
                    sum = sum + line[static_cast<std::size_t>(std::min((x * kLess) + i, sheet.width() - 1))];
                }
            }
            sum = sum * (1.0F / (kLess * kLess));
            const float over = smooth(from, 1.0F, lightOf(sum));
            bright[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                   static_cast<std::size_t>(x)] = sum * over;
        }
    });
    soften(bright, width, height,
           std::max(1, static_cast<int>(std::lround(reach * static_cast<float>(height) * 0.5F))));
    sheet.each([&](At p, Rgb& color) {
        const float fx =
            std::clamp((p.x * static_cast<float>(height)) - 0.5F, 0.0F, static_cast<float>(width - 1));
        const float fy =
            std::clamp((p.y * static_cast<float>(height)) - 0.5F, 0.0F, static_cast<float>(height - 1));
        const int x0 = static_cast<int>(fx);
        const int y0 = static_cast<int>(fy);
        const auto pixel = [&](int x, int y) {
            return bright[(static_cast<std::size_t>(std::min(y, height - 1)) *
                           static_cast<std::size_t>(width)) +
                          static_cast<std::size_t>(std::min(x, width - 1))];
        };
        const float px = fx - static_cast<float>(x0);
        const float py = fy - static_cast<float>(y0);
        color = screen(color,
                       mix(mix(pixel(x0, y0), pixel(x0 + 1, y0), px),
                           mix(pixel(x0, y0 + 1), pixel(x0 + 1, y0 + 1), px), py),
                       strength);
    });
}

void brushed(Sheet& sheet, float size)
{
    // Of the eight slices around a pixel, the calmest ones say its color (Kuwahara's filter, with soft
    // slices): what is fine goes, and what is an edge stays.
    const int reach =
        std::clamp(static_cast<int>(std::lround(size * static_cast<float>(sheet.height()))), 1, 12);
    struct Sample
    {
        int x;
        int y;
        std::array<float, 8> share;
    };
    std::vector<Sample> samples;
    for (int y = -reach; y <= reach; ++y)
    {
        for (int x = -reach; x <= reach; ++x)
        {
            const float away =
                lengthOf(static_cast<float>(x), static_cast<float>(y)) / static_cast<float>(reach);
            if (away > 1.0F)
            {
                continue;
            }
            Sample sample{x, y, {}};
            const float fall = std::exp(-1.6F * away * away);
            const float angle = std::atan2(static_cast<float>(y), static_cast<float>(x));
            for (std::size_t k = 0; k < 8; ++k)
            {
                float apart = std::abs(angle - (static_cast<float>(k) * kTau / 8.0F));
                apart = std::min(apart, std::abs(apart - kTau));
                const float slice = clamp01(1.0F - (apart / (kTau / 8.0F)));
                sample.share[k] = x == 0 && y == 0 ? 0.125F : fall * slice;
            }
            samples.push_back(sample);
        }
    }
    const Sheet from = sheet;
    const int width = sheet.width();
    const int height = sheet.height();
    rows(0, height, [&](int y) {
        const auto out = sheet.row(y);
        for (int x = 0; x < width; ++x)
        {
            std::array<Rgb, 8> sum{};
            std::array<float, 8> square{};
            std::array<float, 8> weight{};
            for (const Sample& sample : samples)
            {
                const Rgb c = from.row(
                    std::clamp(y + sample.y, 0,
                               height - 1))[static_cast<std::size_t>(std::clamp(x + sample.x, 0, width - 1))];
                const float light = lightOf(c);
                for (std::size_t k = 0; k < 8; ++k)
                {
                    const float share = sample.share[k];
                    if (share > 0.0F)
                    {
                        sum[k] = sum[k] + (c * share);
                        square[k] += light * light * share;
                        weight[k] += share;
                    }
                }
            }
            Rgb color;
            float whole = 0.0F;
            for (std::size_t k = 0; k < 8; ++k)
            {
                const Rgb mean = sum[k] * (1.0F / weight[k]);
                const float light = lightOf(mean);
                const float spread = std::max(0.0F, (square[k] / weight[k]) - (light * light));
                const float calm = 1.0F / (1.0F + std::pow(spread * 4000.0F, 3.0F));
                color = color + (mean * calm);
                whole += calm;
            }
            out[static_cast<std::size_t>(x)] =
                whole > 1e-9F ? color * (1.0F / whole) : from.row(y)[static_cast<std::size_t>(x)];
        }
    });
}

void finish(Sheet& sheet, float vignette, float vivid, float grain)
{
    const float wide = sheet.wide();
    const auto high = static_cast<float>(sheet.height());
    sheet.each([&](At p, Rgb& color) {
        const float light = lightOf(color);
        color = {light + ((color.r - light) * vivid), light + ((color.g - light) * vivid),
                 light + ((color.b - light) * vivid)};
        const float dx = (p.x / wide) - 0.5F;
        const float dy = p.y - 0.5F;
        const float corner = 1.0F - (vignette * smooth(0.18F, 0.62F, (dx * dx * 1.1F) + (dy * dy)));
        // The paper's own.
        const float paper =
            (noise(p.x * 420.0F, p.y * 420.0F, 77U) * 0.5F) +
            (chance(static_cast<std::int32_t>(p.x * high), static_cast<std::int32_t>(p.y * high), 5U) - 0.5F);
        const float k = corner * (1.0F + (paper * grain));
        color = {clamp01(color.r * k), clamp01(color.g * k), clamp01(color.b * k)};
    });
}

} // namespace rmw::paint
