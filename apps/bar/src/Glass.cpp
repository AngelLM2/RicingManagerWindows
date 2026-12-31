#include "Glass.hpp"

#include "Panel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace rmw::barapp
{
namespace
{

double linear(double channel) noexcept
{
    const double c = channel / 255.0;
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

double encoded(double c) noexcept
{
    c = std::clamp(c, 0.0, 1.0);
    return 255.0 * (c <= 0.0031308 ? 12.92 * c : (1.055 * std::pow(c, 1.0 / 2.4)) - 0.055);
}

// OKLab: distances in it are close to the ones the eye sees.
using Lab = std::array<double, 3>;

Lab labOf(double red, double green, double blue) noexcept
{
    const double r = linear(red);
    const double g = linear(green);
    const double b = linear(blue);
    const double l = std::cbrt((0.4122214708 * r) + (0.5363325363 * g) + (0.0514459929 * b));
    const double m = std::cbrt((0.2119034982 * r) + (0.6806995451 * g) + (0.1073969566 * b));
    const double s = std::cbrt((0.0883024619 * r) + (0.2817188376 * g) + (0.6299787005 * b));
    return {(0.2104542553 * l) + (0.7936177850 * m) - (0.0040720468 * s),
            (1.9779984951 * l) - (2.4285922050 * m) + (0.4505937099 * s),
            (0.0259040371 * l) + (0.7827717662 * m) - (0.8086757660 * s)};
}

domain::Color colorFrom(const Lab& lab) noexcept
{
    const double l = std::pow(lab[0] + (0.3963377774 * lab[1]) + (0.2158037573 * lab[2]), 3);
    const double m = std::pow(lab[0] - (0.1055613458 * lab[1]) - (0.0638541728 * lab[2]), 3);
    const double s = std::pow(lab[0] - (0.0894841775 * lab[1]) - (1.2914855480 * lab[2]), 3);
    const auto channel = [](double c) { return static_cast<std::uint8_t>(std::lround(encoded(c))); };
    return {channel((4.0767416621 * l) - (3.3077115913 * m) + (0.2309699292 * s)),
            channel((-1.2684380046 * l) + (2.6097574011 * m) - (0.3413193965 * s)),
            channel((-0.0041960863 * l) - (0.7034186147 * m) + (1.7076147010 * s)), 255};
}

double distance(const Lab& a, const Lab& b) noexcept
{
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

double chroma(const Lab& lab) noexcept
{
    return std::hypot(lab[1], lab[2]);
}

// One pass of a running mean along lines of `count` pixels, `step` floats apart; the edges repeat.
void smoothLine(const float* from, float* to, int count, std::ptrdiff_t step, int reach)
{
    for (int c = 0; c < 3; ++c)
    {
        const auto at = [&](int i) { return from[(std::clamp(i, 0, count - 1) * step) + c]; };
        double sum = 0.0;
        for (int i = -reach; i <= reach; ++i)
        {
            sum += at(i);
        }
        const double width = (2.0 * reach) + 1.0;
        for (int i = 0; i < count; ++i)
        {
            to[(i * step) + c] = static_cast<float>(sum / width);
            sum += at(i + reach + 1) - at(i - reach);
        }
    }
}

} // namespace

GlassPicture::GlassPicture(const SmallPicture& picture, double spread)
{
    if (picture.empty())
    {
        return;
    }
    m_width = picture.width;
    m_height = picture.height;
    m_rgb.resize(static_cast<std::size_t>(m_width) * static_cast<std::size_t>(m_height) * 3);
    for (std::size_t i = 0; i + 2 < m_rgb.size(); i += 3)
    {
        const double r = picture.rgb[i];
        const double g = picture.rgb[i + 1];
        const double b = picture.rgb[i + 2];
        const double grey = (0.2126 * r) + (0.7152 * g) + (0.0722 * b);
        constexpr double kVivid = 1.28;
        m_rgb[i] = static_cast<float>(std::clamp(grey + ((r - grey) * kVivid), 0.0, 255.0));
        m_rgb[i + 1] = static_cast<float>(std::clamp(grey + ((g - grey) * kVivid), 0.0, 255.0));
        m_rgb[i + 2] = static_cast<float>(std::clamp(grey + ((b - grey) * kVivid), 0.0, 255.0));
    }
    // Three running means are as good as a Gaussian.
    const int reach =
        std::clamp(static_cast<int>(std::lround(spread)), 1, std::max(1, std::min(m_width, m_height) / 2));
    std::vector<float> other(m_rgb.size());
    for (int pass = 0; pass < 3; ++pass)
    {
        for (int y = 0; y < m_height; ++y)
        {
            const std::ptrdiff_t row = static_cast<std::ptrdiff_t>(y) * m_width * 3;
            smoothLine(m_rgb.data() + row, other.data() + row, m_width, 3, reach);
        }
        for (int x = 0; x < m_width; ++x)
        {
            smoothLine(other.data() + (static_cast<std::ptrdiff_t>(x) * 3),
                       m_rgb.data() + (static_cast<std::ptrdiff_t>(x) * 3), m_height,
                       static_cast<std::ptrdiff_t>(m_width) * 3, reach);
        }
    }
}

slint::Image GlassPicture::behind(const GlassRect& part, int width, int height) const
{
    return smoothPicture(through(part, width, height), width, height);
}

std::vector<float> GlassPicture::through(const GlassRect& part, int width, int height) const
{
    std::vector<float> out;
    if (empty() || width <= 0 || height <= 0)
    {
        return out;
    }
    out.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
    float* pixel = out.data();
    for (int y = 0; y < height; ++y)
    {
        const double v = part.top + ((part.bottom - part.top) * (y + 0.5) / height);
        const double sy = std::clamp((v * m_height) - 0.5, 0.0, m_height - 1.0);
        const int y0 = static_cast<int>(sy);
        const int y1 = std::min(y0 + 1, m_height - 1);
        const auto fy = static_cast<float>(sy - y0);
        for (int x = 0; x < width; ++x)
        {
            const double u = part.left + ((part.right - part.left) * (x + 0.5) / width);
            const double sx = std::clamp((u * m_width) - 0.5, 0.0, m_width - 1.0);
            const int x0 = static_cast<int>(sx);
            const int x1 = std::min(x0 + 1, m_width - 1);
            const auto fx = static_cast<float>(sx - x0);
            const auto at = [&](int px, int py, int c) {
                return m_rgb[(((static_cast<std::size_t>(py) * static_cast<std::size_t>(m_width)) +
                               static_cast<std::size_t>(px)) *
                              3) +
                             static_cast<std::size_t>(c)];
            };
            for (int c = 0; c < 3; ++c, ++pixel)
            {
                const float top = at(x0, y0, c) + ((at(x1, y0, c) - at(x0, y0, c)) * fx);
                const float low = at(x0, y1, c) + ((at(x1, y1, c) - at(x0, y1, c)) * fx);
                *pixel = top + ((low - top) * fy);
            }
        }
    }
    return out;
}

slint::Image smoothPicture(std::span<const float> rgb, int width, int height)
{
    if (width <= 0 || height <= 0 ||
        rgb.size() < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3)
    {
        return {};
    }
    slint::SharedPixelBuffer<slint::Rgb8Pixel> out(static_cast<std::uint32_t>(width),
                                                   static_cast<std::uint32_t>(height));
    auto* pixel = out.begin();
    const float* from = rgb.data();
    // A pattern of small steps: 8 bits a channel are too few for so slow a change of color.
    constexpr std::array<std::array<float, 4>, 4> kBayer = {{{0.0F, 8.0F, 2.0F, 10.0F},
                                                             {12.0F, 4.0F, 14.0F, 6.0F},
                                                             {3.0F, 11.0F, 1.0F, 9.0F},
                                                             {15.0F, 7.0F, 13.0F, 5.0F}}};
    for (int y = 0; y < height; ++y)
    {
        for (int x = 0; x < width; ++x, ++pixel, from += 3)
        {
            const float dither =
                (kBayer[static_cast<std::size_t>(y % 4)][static_cast<std::size_t>(x % 4)] + 0.5F) / 16.0F;
            const auto channel = [&](float value) {
                return static_cast<std::uint8_t>(std::clamp(value + dither, 0.0F, 255.0F));
            };
            *pixel = {channel(from[0]), channel(from[1]), channel(from[2])};
        }
    }
    return slint::Image(out);
}

domain::Color GlassPicture::mean(const GlassRect& part) const
{
    if (empty())
    {
        return {0x40, 0x40, 0x48, 255};
    }
    const auto within = [](double share, int size) {
        return std::clamp(static_cast<int>(share * size), 0, size - 1);
    };
    const int left = within(part.left, m_width);
    const int right = std::max(left, within(part.right, m_width));
    const int top = within(part.top, m_height);
    const int bottom = std::max(top, within(part.bottom, m_height));
    std::array<double, 3> sum{};
    for (int y = top; y <= bottom; ++y)
    {
        for (int x = left; x <= right; ++x)
        {
            for (std::size_t c = 0; c < 3; ++c)
            {
                sum[c] += m_rgb[(((static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width)) +
                                  static_cast<std::size_t>(x)) *
                                 3) +
                                c];
            }
        }
    }
    const double count = (bottom - top + 1.0) * (right - left + 1.0);
    const auto channel = [&](std::size_t c) {
        return static_cast<std::uint8_t>(std::clamp(std::lround(sum[c] / count), 0L, 255L));
    };
    return {channel(0), channel(1), channel(2), 255};
}

std::vector<std::uint32_t> overGlass(std::span<const std::uint32_t> bar,
                                     std::span<const std::uint32_t> behind, std::size_t width,
                                     std::size_t height, double radius)
{
    std::vector<std::uint32_t> out(width * height);
    if (bar.size() < out.size() || behind.size() < out.size())
    {
        return out;
    }
    const auto corner = static_cast<std::size_t>(std::ceil(radius));
    for (std::size_t y = 0; y < height; ++y)
    {
        const bool cornerRow = y < corner || y + corner >= height;
        for (std::size_t x = 0; x < width; ++x)
        {
            const std::size_t at = (y * width) + x;
            const std::uint32_t over = bar[at];
            const std::uint32_t under = behind[at];
            std::uint32_t cover = 255;
            if (cornerRow && (x < corner || x + corner >= width))
            {
                cover = static_cast<std::uint32_t>(std::lround(
                    255.0 * roundedCover(static_cast<double>(x), static_cast<double>(y),
                                         static_cast<double>(width), static_cast<double>(height), radius)));
            }
            const std::uint32_t alpha = over >> 24U;
            const std::uint32_t rest = cover > alpha ? cover - alpha : 0;
            const auto channel = [&](unsigned shift) {
                return std::min<std::uint32_t>(255, ((over >> shift) & 0xFFU) +
                                                        ((((under >> shift) & 0xFFU) * rest) + 127U) / 255U);
            };
            out[at] = ((alpha + rest) << 24U) | (channel(16) << 16U) | (channel(8) << 8U) | channel(0);
        }
    }
    return out;
}

double luminanceOf(const domain::Color& color) noexcept
{
    return (0.2126 * linear(color.r)) + (0.7152 * linear(color.g)) + (0.0722 * linear(color.b));
}

double contrastOf(const domain::Color& a, const domain::Color& b) noexcept
{
    const double one = luminanceOf(a) + 0.05;
    const double other = luminanceOf(b) + 0.05;
    return std::max(one, other) / std::min(one, other);
}

domain::Color blend(const domain::Color& from, const domain::Color& to, double share) noexcept
{
    const auto channel = [share](std::uint8_t a, std::uint8_t b) {
        return static_cast<std::uint8_t>(std::clamp(std::lround(a + ((b - a) * share)), 0L, 255L));
    };
    return {channel(from.r, to.r), channel(from.g, to.g), channel(from.b, to.b), 255};
}

domain::Color inkOver(const domain::Color& ground) noexcept
{
    const domain::Color light = blend(ground, {255, 255, 255, 255}, 0.94);
    const domain::Color dark = blend(ground, {0, 0, 0, 255}, 0.86);
    return contrastOf(light, ground) >= contrastOf(dark, ground) * 0.85 ? light : dark;
}

domain::Color standingOut(domain::Color color, const domain::Color& from, const domain::Color& to,
                          double contrast) noexcept
{
    const domain::Color was = color;
    for (int step = 1; step <= 20 && contrastOf(color, from) < contrast; ++step)
    {
        color = blend(was, to, step * 0.05);
    }
    return color;
}

std::vector<domain::Color> colorsOf(const SmallPicture& picture, std::size_t count)
{
    if (picture.empty() || count == 0)
    {
        return {};
    }
    // A few thousand points say as much as all of them.
    const std::size_t total =
        static_cast<std::size_t>(picture.width) * static_cast<std::size_t>(picture.height);
    const std::size_t step = std::max<std::size_t>(1, total / 4096);
    std::vector<Lab> points;
    points.reserve((total / step) + 1);
    for (std::size_t i = 0; i < total; i += step)
    {
        points.push_back(labOf(picture.rgb[i * 3], picture.rgb[(i * 3) + 1], picture.rgb[(i * 3) + 2]));
    }
    // Groups of points around a middle, the first middles far from each other.
    constexpr std::size_t kGroups = 12;
    std::vector<Lab> middles{points[points.size() / 2]};
    while (middles.size() < std::min(kGroups, points.size()))
    {
        double farthest = -1.0;
        Lab next{};
        for (const Lab& point : points)
        {
            double nearest = 10.0;
            for (const Lab& middle : middles)
            {
                nearest = std::min(nearest, distance(point, middle));
            }
            if (nearest > farthest)
            {
                farthest = nearest;
                next = point;
            }
        }
        if (farthest < 0.02)
        {
            break; // nothing else in it
        }
        middles.push_back(next);
    }
    std::vector<double> weight(middles.size());
    for (int round = 0; round < 8; ++round)
    {
        std::vector<Lab> sum(middles.size(), Lab{});
        std::ranges::fill(weight, 0.0);
        for (const Lab& point : points)
        {
            std::size_t best = 0;
            for (std::size_t i = 1; i < middles.size(); ++i)
            {
                best = distance(point, middles[i]) < distance(point, middles[best]) ? i : best;
            }
            weight[best] += 1.0;
            for (std::size_t c = 0; c < 3; ++c)
            {
                sum[best][c] += point[c];
            }
        }
        for (std::size_t i = 0; i < middles.size(); ++i)
        {
            for (std::size_t c = 0; c < 3 && weight[i] > 0.0; ++c)
            {
                middles[i][c] = sum[i][c] / weight[i];
            }
        }
    }
    // Colorful ones first, by how much of the picture they are (a small bright flower counts, a speck does
    // not).
    std::vector<std::size_t> order(middles.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    const auto score = [&](std::size_t i) {
        const double share = weight[i] / static_cast<double>(points.size());
        return share < 0.002 ? 0.0 : (0.05 + chroma(middles[i])) * std::pow(share, 0.35);
    };
    std::ranges::sort(order, [&](std::size_t a, std::size_t b) { return score(a) > score(b); });
    std::vector<Lab> kept;
    std::vector<domain::Color> out;
    for (const std::size_t i : order)
    {
        if (out.size() >= count || score(i) <= 0.0)
        {
            break;
        }
        if (std::ranges::any_of(kept, [&](const Lab& other) { return distance(other, middles[i]) < 0.085; }))
        {
            continue;
        }
        kept.push_back(middles[i]);
        out.push_back(colorFrom(middles[i]));
    }
    return out;
}

} // namespace rmw::barapp
