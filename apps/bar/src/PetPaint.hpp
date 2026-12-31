#pragma once

#include "rmw/domain/Color.hpp"
#include "rmw/providers/Windows.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

// What the pets are painted on.
namespace rmw::barapp
{

class PetCanvas
{
public:
    PetCanvas(int width, int height)
    {
        pixels.width = width;
        pixels.height = height;
        pixels.rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
    }

    // Over what is there; `cover` 0..1.
    void put(int x, int y, const domain::Color& color, double cover)
    {
        if (x < 0 || y < 0 || x >= pixels.width || y >= pixels.height || cover <= 0.0)
        {
            return;
        }
        std::uint8_t* const to =
            &pixels.rgba[((static_cast<std::size_t>(y) * static_cast<std::size_t>(pixels.width)) +
                          static_cast<std::size_t>(x)) *
                         4];
        const double above = std::min(cover, 1.0) * color.a / 255.0;
        const double below = to[3] / 255.0;
        const double alpha = above + (below * (1.0 - above));
        const auto mix = [&](std::uint8_t over, std::uint8_t under) {
            return static_cast<std::uint8_t>(
                std::lround(((over * above) + (under * below * (1.0 - above))) / alpha));
        };
        to[0] = mix(color.r, to[0]);
        to[1] = mix(color.g, to[1]);
        to[2] = mix(color.b, to[2]);
        to[3] = static_cast<std::uint8_t>(std::lround(alpha * 255.0));
    }

    void block(int x, int y, int side, const domain::Color& color, double cover = 1.0)
    {
        for (int row = 0; row < side; ++row)
        {
            for (int column = 0; column < side; ++column)
            {
                put(x + column, y + row, color, cover);
            }
        }
    }

    // An ellipse, smooth at its edge. Pixels.
    void oval(double x, double y, double radiusX, double radiusY, const domain::Color& color,
              double cover = 1.0)
    {
        if (radiusX <= 0.0 || radiusY <= 0.0)
        {
            return;
        }
        constexpr int kSamples = 4;
        for (int row = static_cast<int>(std::floor(y - radiusY));
             row <= static_cast<int>(std::ceil(y + radiusY)); ++row)
        {
            for (int column = static_cast<int>(std::floor(x - radiusX));
                 column <= static_cast<int>(std::ceil(x + radiusX)); ++column)
            {
                int inside = 0;
                for (int sample = 0; sample < kSamples * kSamples; ++sample)
                {
                    const double dx = (column + (((sample % kSamples) + 0.5) / kSamples) - x) / radiusX;
                    const double dy = (row + (((sample / kSamples) + 0.5) / kSamples) - y) / radiusY;
                    inside += (dx * dx) + (dy * dy) <= 1.0 ? 1 : 0;
                }
                put(column, row, color, cover * inside / (kSamples * kSamples));
            }
        }
    }

    providers::IconPixels pixels;
};

} // namespace rmw::barapp
