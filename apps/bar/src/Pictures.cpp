#include "Pictures.hpp"

#include "Panel.hpp"

#include "rmw/base/Log.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace rmw::barapp
{

providers::IconPixels cropped(const providers::IconPixels& picture, int width, int height)
{
    if (picture.empty() || picture.width <= 0 || picture.height <= 0 || width <= 0 || height <= 0)
    {
        return {};
    }
    const double wanted = static_cast<double>(width) / height;
    int cutWidth = picture.width;
    int cutHeight = picture.height;
    if (static_cast<double>(picture.width) / picture.height > wanted)
    {
        cutWidth = std::max(1, static_cast<int>(std::lround(picture.height * wanted)));
    }
    else
    {
        cutHeight = std::max(1, static_cast<int>(std::lround(picture.width / wanted)));
    }
    const int left = (picture.width - cutWidth) / 2;
    const int top = (picture.height - cutHeight) / 2;
    providers::IconPixels cut{cutWidth, cutHeight, {}};
    cut.rgba.reserve(static_cast<std::size_t>(cutWidth) * static_cast<std::size_t>(cutHeight) * 4);
    for (int y = 0; y < cutHeight; ++y)
    {
        const auto from =
            picture.rgba.begin() + ((static_cast<std::ptrdiff_t>(top + y) * picture.width) + left) * 4;
        cut.rgba.insert(cut.rgba.end(), from, from + (static_cast<std::ptrdiff_t>(cutWidth) * 4));
    }
    return providers::fitPixels(cut, std::max(width, height));
}

void roundCorners(providers::IconPixels& picture, double radius)
{
    // Only the corners: all the rest is whole.
    const int corner = static_cast<int>(std::ceil(std::max(radius, 0.0))) + 1;
    for (int y = 0; y < picture.height; ++y)
    {
        if (y == corner)
        {
            y = std::max(y, picture.height - corner);
        }
        for (int x = 0; x < picture.width; ++x)
        {
            if (x == corner)
            {
                x = std::max(x, picture.width - corner);
            }
            const double solid = roundedCover(x, y, picture.width, picture.height, radius);
            if (solid < 1.0)
            {
                auto& alpha =
                    picture.rgba[(((static_cast<std::size_t>(y) * static_cast<std::size_t>(picture.width)) +
                                   static_cast<std::size_t>(x)) *
                                  4) +
                                 3];
                alpha = static_cast<std::uint8_t>(std::lround(alpha * solid));
            }
        }
    }
}

providers::IconPixels moonPicture(int side, double age)
{
    side = std::max(side, 8);
    providers::IconPixels out{side, side, {}};
    out.rgba.resize(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * 4);
    // The seas one sees from here: where, how large, how dark.
    struct Sea
    {
        double x, y, size, dark;
    };
    constexpr std::array<Sea, 9> kSeas = {{{-0.30, -0.42, 0.30, 0.20},
                                           {0.24, -0.38, 0.20, 0.22},
                                           {0.40, -0.12, 0.22, 0.20},
                                           {0.66, -0.26, 0.10, 0.20},
                                           {0.60, 0.10, 0.17, 0.16},
                                           {0.38, 0.20, 0.12, 0.15},
                                           {-0.55, -0.02, 0.30, 0.17},
                                           {-0.18, 0.36, 0.20, 0.15},
                                           {-0.48, 0.44, 0.12, 0.17}}};
    const double middle = side / 2.0;
    const double r = middle - 1.0;
    // The edge of the light: half an ellipse that goes across as the moon ages.
    const double edge = std::cos(age * 2.0 * std::numbers::pi);
    for (int y = 0; y < side; ++y)
    {
        for (int x = 0; x < side; ++x)
        {
            const double nx = (x + 0.5 - middle) / r;
            const double ny = (y + 0.5 - middle) / r;
            const double rim = std::hypot(nx, ny);
            const double solid = std::clamp((1.0 - rim) * r + 0.5, 0.0, 1.0);
            if (solid <= 0.0)
            {
                continue;
            }
            double grey = 0.93 - (0.10 * rim * rim);
            for (const Sea& sea : kSeas)
            {
                const double away = std::hypot(nx - sea.x, ny - sea.y) / sea.size;
                grey -= sea.dark * std::clamp(1.35 - away, 0.0, 1.0) * 0.8;
            }
            // Tycho, and its rays.
            const double tycho = std::hypot(nx + 0.06, ny - 0.70);
            grey += 0.10 * std::exp(-tycho * tycho * 160.0);
            // Which side of that edge: waxing it is lit from the right, waning from the left (seen from the
            // north).
            const double half = std::sqrt(std::max(0.0, 1.0 - (ny * ny)));
            const double line = edge * half;
            const double inLight = age < 0.5 ? nx - line : -line - nx;
            const double lit = std::clamp((inLight * r / std::max(1.5, side * 0.035)) + 0.5, 0.0, 1.0);
            const double light = 0.13 + (0.87 * lit);
            const auto at = ((static_cast<std::size_t>(y) * static_cast<std::size_t>(side)) +
                             static_cast<std::size_t>(x)) *
                            4;
            const auto channel = [&](double tone) {
                return static_cast<std::uint8_t>(
                    std::clamp(std::lround(grey * light * tone * 255.0), 0L, 255L));
            };
            out.rgba[at] = channel(1.0);
            out.rgba[at + 1] = channel(0.985);
            out.rgba[at + 2] = channel(lit > 0.5 ? 0.94 : 1.15);
            out.rgba[at + 3] = static_cast<std::uint8_t>(std::lround(solid * 255.0));
        }
    }
    return out;
}

} // namespace rmw::barapp
