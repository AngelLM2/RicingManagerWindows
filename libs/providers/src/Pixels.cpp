#include "rmw/providers/Windows.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

// Pictures made larger and smaller. Nothing but arithmetic: compiled as such (rmw_add_pixels).
namespace rmw::providers
{

namespace
{

// The pixels of the large picture that one of the small one covers, along one side, and how much of each.
struct Cover
{
    std::size_t first = 0;
    std::size_t count = 0;
    std::size_t shares = 0; // where theirs begin
};
struct Covers
{
    std::vector<Cover> of;
    std::vector<float> shares; // of one cover: 1 together
};

Covers coversOf(std::size_t large, std::size_t few)
{
    Covers covers;
    covers.of.reserve(few);
    const double step = static_cast<double>(large) / static_cast<double>(few);
    for (std::size_t i = 0; i < few; ++i)
    {
        const double from = static_cast<double>(i) * step;
        const double to = from + step;
        const auto first = std::min(static_cast<std::size_t>(from), large - 1);
        const auto last = std::max(std::min(static_cast<std::size_t>(std::ceil(to)), large), first + 1);
        covers.of.push_back({first, last - first, covers.shares.size()});
        for (std::size_t at = first; at < last; ++at)
        {
            const double share =
                std::min(to, static_cast<double>(at) + 1.0) - std::max(from, static_cast<double>(at));
            covers.shares.push_back(static_cast<float>(std::max(share, 0.0) / step));
        }
    }
    return covers;
}

} // namespace

IconPixels shrinkPixels(const IconPixels& pixels, int side)
{
    const auto sourceWidth = static_cast<std::size_t>(std::max(pixels.width, 0));
    const auto sourceHeight = static_cast<std::size_t>(std::max(pixels.height, 0));
    if (side <= 0 || sourceWidth == 0 || sourceHeight == 0 ||
        pixels.rgba.size() < sourceWidth * sourceHeight * 4 ||
        (pixels.width <= side && pixels.height <= side))
    {
        return pixels;
    }
    const double scale = static_cast<double>(side) / std::max(pixels.width, pixels.height);
    IconPixels out;
    out.width = std::max(1, static_cast<int>(std::lround(pixels.width * scale)));
    out.height = std::max(1, static_cast<int>(std::lround(pixels.height * scale)));
    const auto width = static_cast<std::size_t>(out.width);
    const auto height = static_cast<std::size_t>(out.height);
    out.rgba.resize(width * height * 4);
    const Covers across = coversOf(sourceWidth, width);
    const Covers down = coversOf(sourceHeight, height);
    // A row of the large picture as wide as the small one, its colors weighed by their alpha (premultiplied):
    // a transparent pixel's color counts for nothing. Two rows of the small one may share it.
    std::vector<float> line(width * 4);
    std::size_t lined = sourceHeight;
    const auto narrow = [&](std::size_t row) {
        if (std::exchange(lined, row) == row)
        {
            return;
        }
        const std::uint8_t* const from = pixels.rgba.data() + (row * sourceWidth * 4);
        for (std::size_t x = 0; x < width; ++x)
        {
            const Cover& cover = across.of[x];
            std::array<float, 4> sum{};
            for (std::size_t i = 0; i < cover.count; ++i)
            {
                const std::uint8_t* const pixel = from + ((cover.first + i) * 4);
                const float solid = static_cast<float>(pixel[3]) / 255.0F * across.shares[cover.shares + i];
                sum[0] += static_cast<float>(pixel[0]) * solid;
                sum[1] += static_cast<float>(pixel[1]) * solid;
                sum[2] += static_cast<float>(pixel[2]) * solid;
                sum[3] += solid;
            }
            std::ranges::copy(sum, line.begin() + static_cast<std::ptrdiff_t>(x * 4));
        }
    };
    std::vector<float> total(width * 4);
    for (std::size_t y = 0; y < height; ++y)
    {
        std::ranges::fill(total, 0.0F);
        const Cover& cover = down.of[y];
        for (std::size_t i = 0; i < cover.count; ++i)
        {
            narrow(cover.first + i);
            const float share = down.shares[cover.shares + i];
            for (std::size_t at = 0; at < total.size(); ++at)
            {
                total[at] += line[at] * share;
            }
        }
        std::uint8_t* const to = out.rgba.data() + (y * width * 4);
        for (std::size_t at = 0; at < total.size(); at += 4)
        {
            const float alpha = total[at + 3];
            if (alpha <= 0.0F)
            {
                continue; // quite clear, as it was made
            }
            for (std::size_t c = 0; c < 3; ++c)
            {
                to[at + c] = static_cast<std::uint8_t>(std::min((total[at + c] / alpha) + 0.5F, 255.0F));
            }
            to[at + 3] = static_cast<std::uint8_t>(std::min((alpha * 255.0F) + 0.5F, 255.0F));
        }
    }
    return out;
}

IconPixels fitPixels(const IconPixels& pixels, int side)
{
    const int longer = std::max(pixels.width, pixels.height);
    const auto count = static_cast<std::size_t>(std::max(pixels.width, 0)) *
                       static_cast<std::size_t>(std::max(pixels.height, 0));
    if (side <= 0 || longer <= 0 || longer == side || pixels.rgba.size() < count * 4)
    {
        return pixels;
    }
    if (longer > side)
    {
        return shrinkPixels(pixels, side);
    }
    const bool whole = side % longer == 0;
    const double scale = static_cast<double>(side) / longer;
    IconPixels out;
    out.width = std::max(1, static_cast<int>(std::lround(pixels.width * scale)));
    out.height = std::max(1, static_cast<int>(std::lround(pixels.height * scale)));
    out.rgba.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4);
    const auto sample = [&](int x, int y, std::size_t channel) {
        x = std::clamp(x, 0, pixels.width - 1);
        y = std::clamp(y, 0, pixels.height - 1);
        const auto at = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(pixels.width)) +
                         static_cast<std::size_t>(x)) *
                        4;
        return static_cast<double>(pixels.rgba[at + channel]);
    };
    // Where each column falls: the same in every row.
    struct Column
    {
        std::size_t left = 0;
        std::size_t right = 0;
        float share = 0.0F; // of the one at the right
    };
    std::vector<Column> columns;
    if (!whole)
    {
        columns.reserve(static_cast<std::size_t>(out.width));
        for (int x = 0; x < out.width; ++x)
        {
            const double sx = ((x + 0.5) / scale) - 0.5;
            const int x0 = static_cast<int>(std::floor(sx));
            const auto at = [&](int column) {
                return static_cast<std::size_t>(std::clamp(column, 0, pixels.width - 1)) * 4;
            };
            columns.push_back({at(x0), at(x0 + 1), static_cast<float>(sx - x0)});
        }
    }
    for (int y = 0; y < out.height; ++y)
    {
        // The two rows it falls between.
        const double sy = ((y + 0.5) / scale) - 0.5;
        const int y0 = static_cast<int>(std::floor(sy));
        const auto down = static_cast<float>(sy - y0);
        const auto rowAt = [&](int row) {
            return pixels.rgba.data() + (static_cast<std::size_t>(std::clamp(row, 0, pixels.height - 1)) *
                                         static_cast<std::size_t>(pixels.width) * 4);
        };
        const std::uint8_t* const above = rowAt(y0);
        const std::uint8_t* const below = rowAt(y0 + 1);
        for (int x = 0; x < out.width; ++x)
        {
            const auto to = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(out.width)) +
                             static_cast<std::size_t>(x)) *
                            4;
            if (whole)
            {
                for (std::size_t c = 0; c < 4; ++c)
                {
                    out.rgba[to + c] = static_cast<std::uint8_t>(
                        sample(static_cast<int>(x / scale), static_cast<int>(y / scale), c));
                }
                continue;
            }
            // Between the four nearest, their colors weighed by how solid they are.
            const Column& column = columns[static_cast<std::size_t>(x)];
            const std::array<const std::uint8_t*, 4> near4{above + column.left, above + column.right,
                                                           below + column.left, below + column.right};
            std::array<float, 4> weights{(1.0F - column.share) * (1.0F - down), column.share * (1.0F - down),
                                         (1.0F - column.share) * down, column.share * down};
            float alpha = 1.0F;
            if ((near4[0][3] & near4[1][3] & near4[2][3] & near4[3][3]) != 255) // most pictures are all solid
            {
                alpha = 0.0F;
                for (std::size_t i = 0; i < weights.size(); ++i)
                {
                    weights[i] *= static_cast<float>(near4[i][3]) / 255.0F;
                    alpha += weights[i];
                }
            }
            if (alpha <= 0.0F)
            {
                continue; // quite clear, as it was made
            }
            for (std::size_t c = 0; c < 3; ++c)
            {
                float color = 0.5F;
                for (std::size_t i = 0; i < weights.size(); ++i)
                {
                    color += static_cast<float>(near4[i][c]) * weights[i] / alpha;
                }
                out.rgba[to + c] = static_cast<std::uint8_t>(std::min(color, 255.0F));
            }
            out.rgba[to + 3] = static_cast<std::uint8_t>(std::min((alpha * 255.0F) + 0.5F, 255.0F));
        }
    }
    return out;
}

namespace
{

double brightnessOf(const std::uint8_t* pixel) noexcept
{
    return (0.2126 * pixel[0]) + (0.7152 * pixel[1]) + (0.0722 * pixel[2]);
}

} // namespace

IconTone toneOf(const IconPixels& pixels)
{
    constexpr int kGray = 36; // that far apart, its channels are still a gray (icons are often warm or cold)
    constexpr double kLight = 160; // of 255
    constexpr double kDark = 84;
    constexpr double kNearly = 0.94; // of what is seen of it
    double all = 0.0;
    double light = 0.0;
    double dark = 0.0;
    for (std::size_t i = 0; i + 3 < pixels.rgba.size(); i += 4)
    {
        const std::uint8_t* const pixel = &pixels.rgba[i];
        const double seen = pixel[3] / 255.0;
        if (pixel[3] < 24)
        {
            continue;
        }
        all += seen;
        const auto [least, most] = std::minmax({pixel[0], pixel[1], pixel[2]});
        if (most - least > kGray)
        {
            continue;
        }
        const double brightness = brightnessOf(pixel);
        light += brightness >= kLight ? seen : 0.0;
        dark += brightness <= kDark ? seen : 0.0;
    }
    if (all <= 0.0)
    {
        return IconTone::Colored;
    }
    return light >= all * kNearly  ? IconTone::Light
           : dark >= all * kNearly ? IconTone::Dark
                                   : IconTone::Colored;
}

IconPixels shapeOf(const IconPixels& pixels, IconTone tone)
{
    IconPixels shape = pixels;
    if (tone == IconTone::Colored)
    {
        return shape;
    }
    const auto strength = [tone](const std::uint8_t* pixel) {
        const double brightness = brightnessOf(pixel);
        return tone == IconTone::Light ? brightness : 255.0 - brightness;
    };
    double most = 1.0;
    for (std::size_t i = 0; i + 3 < pixels.rgba.size(); i += 4)
    {
        most = pixels.rgba[i + 3] >= 24 ? std::max(most, strength(&pixels.rgba[i])) : most;
    }
    for (std::size_t i = 0; i + 3 < shape.rgba.size(); i += 4)
    {
        const double share = std::clamp(strength(&pixels.rgba[i]) / most, 0.0, 1.0);
        shape.rgba[i + 3] = static_cast<std::uint8_t>(std::lround(pixels.rgba[i + 3] * share));
        shape.rgba[i] = shape.rgba[i + 1] = shape.rgba[i + 2] = 0;
    }
    return shape;
}

} // namespace rmw::providers
