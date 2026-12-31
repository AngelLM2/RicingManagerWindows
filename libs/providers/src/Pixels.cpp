#include "rmw/providers/Windows.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

// Pictures made larger and smaller. Nothing but arithmetic: compiled as such (rmw_add_pixels).
namespace rmw::providers
{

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
    const int width = std::max(1, static_cast<int>(std::lround(pixels.width * scale)));
    const int height = std::max(1, static_cast<int>(std::lround(pixels.height * scale)));
    const double stepX = static_cast<double>(pixels.width) / width;
    const double stepY = static_cast<double>(pixels.height) / height;
    IconPixels out;
    out.width = width;
    out.height = height;
    out.rgba.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    for (int y = 0; y < height; ++y)
    {
        const double top = y * stepY;
        const double bottom = top + stepY;
        for (int x = 0; x < width; ++x)
        {
            const double left = x * stepX;
            const double right = left + stepX;
            // The colors weighed by their alpha (premultiplied): a transparent pixel's color counts for
            // nothing.
            std::array<double, 3> color{};
            double alpha = 0.0;
            double area = 0.0;
            const auto lastY = std::min(static_cast<std::size_t>(std::ceil(bottom)), sourceHeight);
            const auto lastX = std::min(static_cast<std::size_t>(std::ceil(right)), sourceWidth);
            for (auto sy = static_cast<std::size_t>(top); sy < lastY; ++sy)
            {
                const double rowWeight =
                    std::min(bottom, static_cast<double>(sy) + 1.0) - std::max(top, static_cast<double>(sy));
                for (auto sx = static_cast<std::size_t>(left); sx < lastX; ++sx)
                {
                    const double weight = rowWeight * (std::min(right, static_cast<double>(sx) + 1.0) -
                                                       std::max(left, static_cast<double>(sx)));
                    const std::size_t at = ((sy * sourceWidth) + sx) * 4;
                    const double opaque = pixels.rgba[at + 3] / 255.0 * weight;
                    for (std::size_t c = 0; c < color.size(); ++c)
                    {
                        color[c] += pixels.rgba[at + c] * opaque;
                    }
                    alpha += opaque;
                    area += weight;
                }
            }
            const std::size_t to = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                                    static_cast<std::size_t>(x)) *
                                   4;
            for (std::size_t c = 0; c < color.size(); ++c)
            {
                out.rgba[to + c] =
                    alpha > 0.0
                        ? static_cast<std::uint8_t>(std::clamp(std::lround(color[c] / alpha), 0L, 255L))
                        : 0;
            }
            out.rgba[to + 3] =
                area > 0.0
                    ? static_cast<std::uint8_t>(std::clamp(std::lround(alpha / area * 255.0), 0L, 255L))
                    : 0;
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
    for (int y = 0; y < out.height; ++y)
    {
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
            const double sx = ((x + 0.5) / scale) - 0.5;
            const double sy = ((y + 0.5) / scale) - 0.5;
            const int x0 = static_cast<int>(std::floor(sx));
            const int y0 = static_cast<int>(std::floor(sy));
            std::array<double, 3> color{};
            double alpha = 0.0;
            for (int j = 0; j < 2; ++j)
            {
                for (int i = 0; i < 2; ++i)
                {
                    const double weight =
                        (i == 0 ? 1.0 - (sx - x0) : sx - x0) * (j == 0 ? 1.0 - (sy - y0) : sy - y0);
                    const double solid = sample(x0 + i, y0 + j, 3) / 255.0 * weight;
                    alpha += solid;
                    for (std::size_t c = 0; c < color.size(); ++c)
                    {
                        color[c] += sample(x0 + i, y0 + j, c) * solid;
                    }
                }
            }
            for (std::size_t c = 0; c < color.size(); ++c)
            {
                out.rgba[to + c] =
                    alpha > 0.0
                        ? static_cast<std::uint8_t>(std::clamp(std::lround(color[c] / alpha), 0L, 255L))
                        : 0;
            }
            out.rgba[to + 3] = static_cast<std::uint8_t>(std::clamp(std::lround(alpha * 255.0), 0L, 255L));
        }
    }
    return out;
}

} // namespace rmw::providers
