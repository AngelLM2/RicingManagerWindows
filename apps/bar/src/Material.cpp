#include "Material.hpp"

#include "Glass.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace rmw::barapp
{
namespace
{

constexpr domain::Color kWhite{255, 255, 255, 255};
constexpr double kTurn = 2.0 * std::numbers::pi;

// How light falls on a material, each 0..1.
struct Light
{
    double share = 0.0; // of the color over what is behind
    double flat = 0.0;  // how much of what is behind is only its color on the whole
    double lift = 0.0;  // everywhere
    double sheen = 0.0; // from above, down to the middle
    double edge = 0.0;  // the line around it, where it faces the light
    double faint = 0.0; // and elsewhere
    double glow = 0.0;  // inside that line
    double gleam = 0.0; // across it
    double gloss = 0.0; // on its upper part, down to a line
};

domain::Color colorOf(const Finish& finish) noexcept
{
    switch (finish.material)
    {
    case Material::Crystal:
        return blend(finish.tint, kWhite, 0.10);
    case Material::Smoke:
        return blend(finish.tint, {9, 9, 13, 255}, 0.74);
    case Material::Metal:
        return blend(finish.tint, {148, 150, 160, 255}, 0.42);
    case Material::Pearl:
        return blend(finish.tint, {255, 252, 253, 255}, 0.90);
    case Material::Aero:
        return blend(finish.tint, kWhite, 0.06);
    case Material::Glass:
    case Material::Solid:
        break;
    }
    return finish.tint;
}

Light lightOf(const Finish& finish) noexcept
{
    switch (finish.material)
    {
    case Material::Glass:
        return {std::clamp(finish.share, 0.0, 1.0), 0.0, 0.0, 0.11, 0.42, 0.11, 0.05, 0.0};
    case Material::Crystal:
        return {std::clamp(finish.share, 0.0, 1.0), 0.30, 0.04, 0.15, 0.92, 0.36, 0.15, 0.13};
    case Material::Smoke:
        return {0.74, 0.0, 0.0, 0.06, 0.30, 0.08, 0.03, 0.0};
    case Material::Metal:
        return {1.0, 0.0, 0.0, 0.08, 0.62, 0.20, 0.05, 0.0};
    case Material::Pearl:
        return {1.0, 0.0, 0.0, 0.0, 0.95, 0.60, 0.20, 0.0};
    case Material::Aero:
        return {std::clamp(finish.share, 0.0, 1.0), 0.0, 0.0, 0.0, 0.95, 0.46, 0.20, 0.0, 0.46};
    case Material::Solid:
        break;
    }
    return {1.0, 0.0, 0.0, 0.05, 0.20, 0.07, 0.0, 0.0};
}

// A number of its own for each pair, 0..1.
double chance(std::uint32_t a, std::uint32_t b) noexcept
{
    std::uint32_t h = (a * 0x9E3779B1U) ^ (b * 0x85EBCA77U);
    h ^= h >> 15U;
    h *= 0x2C1B3C6DU;
    h ^= h >> 12U;
    return static_cast<double>(h & 0xFFFFU) / 65535.0;
}

double bell(double x, double middle, double width) noexcept
{
    const double away = (x - middle) / width;
    return std::exp(-away * away);
}

} // namespace

domain::Color groundOf(const Finish& finish, const domain::Color& behind) noexcept
{
    const Light light = lightOf(finish);
    return blend(blend(behind, colorOf(finish), light.share), kWhite,
                 light.lift + (light.sheen * 0.2) + (light.gloss * 0.12));
}

Finish readable(Finish finish, const domain::Color& behind, const domain::Color& ink) noexcept
{
    constexpr double kRead = 3.6;
    if (finish.material != Material::Glass && finish.material != Material::Crystal &&
        finish.material != Material::Aero)
    {
        return finish; // the others are nearly all their own color
    }
    while (finish.share < 0.86 && contrastOf(ink, groundOf(finish, behind)) < kRead)
    {
        finish.share += 0.05;
    }
    return finish;
}

void lay(std::span<float> rgb, int width, int height, const Finish& finish, const domain::Color& behind)
{
    if (width <= 0 || height <= 0 ||
        rgb.size() < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3)
    {
        return;
    }
    const Light light = lightOf(finish);
    const domain::Color color = colorOf(finish);
    const std::array<double, 3> own{static_cast<double>(color.r), static_cast<double>(color.g),
                                    static_cast<double>(color.b)};
    const std::array<double, 3> whole{static_cast<double>(behind.r), static_cast<double>(behind.g),
                                      static_cast<double>(behind.b)};
    const double scale = std::max(finish.scale, 0.5);
    const double radius = std::clamp(finish.radius, 0.0, std::min(width, height) / 2.0);
    const double line = std::max(1.0, 1.15 * scale);
    const double deep = std::max(line * 2.0, 13.0 * scale); // how far in from the edge it glows
    const double along = width + (height * 0.8);
    // The gloss ends in a line, a little lower in the middle; a tall one has it only at its head.
    const double glossy = std::min(height * 0.48, 36.0 * scale);
    const domain::Color bright = blend(color, {226, 252, 255, 255}, 0.62);
    const std::array<double, 3> gathered{static_cast<double>(bright.r), static_cast<double>(bright.g),
                                         static_cast<double>(bright.b)};
    const bool metal = finish.material == Material::Metal;
    const bool pearl = finish.material == Material::Pearl;
    // The gleam across crystal, and the shimmer's two waves: looked up, not worked out for every pixel.
    std::vector<float> gleam;
    if (light.gleam > 0.0)
    {
        gleam.resize(static_cast<std::size_t>(std::ceil(along)) + 2);
        for (std::size_t i = 0; i < gleam.size(); ++i)
        {
            const double p = static_cast<double>(i) / along;
            gleam[i] =
                static_cast<float>(light.gleam * (bell(p, 0.27, 0.075) + (0.6 * bell(p, 0.43, 0.022))));
        }
    }
    constexpr std::size_t kWave = 1024;
    std::vector<float> wave;
    if (pearl)
    {
        for (std::size_t i = 0; i < kWave; ++i)
        {
            wave.push_back(
                static_cast<float>(0.5 + (0.5 * std::sin(static_cast<double>(i) / kWave * kTurn))));
        }
    }
    const auto waved = [&](double turns) {
        return static_cast<double>(
            wave[static_cast<std::size_t>((turns - std::floor(turns)) * kWave) % kWave]);
    };
    // The bands of light across brushed metal, for each step along it.
    std::vector<float> bands;
    if (metal)
    {
        bands.resize(static_cast<std::size_t>(std::ceil(along)) + 2);
        const double soft = 1.0 - (0.45 * luminanceOf(color)); // light metal shows a shade the more
        for (std::size_t i = 0; i < bands.size(); ++i)
        {
            const double p = static_cast<double>(i) / along;
            bands[i] = static_cast<float>(soft * ((0.15 * std::sin((p * kTurn * 1.15) + 0.9)) +
                                                  (0.06 * std::sin((p * kTurn * 2.7) + 2.2))));
        }
    }
    for (int y = 0; y < height; ++y)
    {
        const double v = (y + 0.5) / height;
        const double fromMiddleY = (y + 0.5) - (height / 2.0);
        const double cornerY = std::abs(fromMiddleY) - ((height / 2.0) - radius);
        const double above = v < 0.5 ? (1.0 - (v * 2.0)) * (1.0 - (v * 2.0)) : 0.0;
        const auto thread = static_cast<std::uint32_t>(static_cast<double>(y) / std::max(1.0, scale * 0.7));
        float* pixel = &rgb[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 3];
        for (int x = 0; x < width; ++x, pixel += 3)
        {
            const double fromMiddleX = (x + 0.5) - (width / 2.0);
            const double cornerX = std::abs(fromMiddleX) - ((width / 2.0) - radius);
            // White over it, and what it takes away.
            double white = light.lift + (light.sheen * above);
            double toned = 0.0;
            std::array<double, 3> base{};
            for (std::size_t c = 0; c < 3; ++c)
            {
                const double through = pixel[c] + ((whole[c] - pixel[c]) * light.flat);
                base[c] = through + ((own[c] - through) * light.share);
            }
            if (light.gloss > 0.0)
            {
                const double u = fromMiddleX / (width / 2.0); // -1..1
                const double ends = glossy * (0.84 + (0.16 * (1.0 - (u * u))));
                const double over = std::clamp(ends - (y + 0.5) + 0.5, 0.0, 1.0);
                white += over * light.gloss * (1.0 - (0.72 * std::clamp((y + 0.5) / ends, 0.0, 1.0)));
                // Light gathers at its foot.
                const double up = (height - y - 0.5) / std::min(height * 0.55, 34.0 * scale);
                const double foot = 0.42 * std::exp(-up * up * 1.6) * (0.45 + (0.55 * (1.0 - (u * u))));
                for (std::size_t c = 0; c < 3; ++c)
                {
                    base[c] += (gathered[c] - base[c]) * foot;
                }
            }
            if (light.gleam > 0.0)
            {
                white += gleam[static_cast<std::size_t>((x + 0.5) + ((y + 0.5) * 0.8))];
            }
            if (metal)
            {
                const double p = (x + 0.5) + ((height - y - 0.5) * 0.8);
                toned += bands[static_cast<std::size_t>(p)];
                // Threads of the brush: long ones, each a little lighter or darker.
                const double at = (x + 0.5) / (70.0 * scale);
                const auto piece = static_cast<std::uint32_t>(at);
                const double part = at - piece;
                const double here = chance(thread, piece);
                const double next = chance(thread, piece + 1);
                toned += ((here + ((next - here) * part)) - 0.5) * 0.075;
            }
            if (pearl)
            {
                const double u = (x + 0.5) / std::max(width, height);
                const double w = (y + 0.5) / std::max(width, height);
                const double one = waved((0.95 * u) + (0.55 * w) + (0.4 / kTurn));
                const double two = waved((0.55 * u) - (1.05 * w) + (2.4 / kTurn));
                constexpr std::array<double, 3> kPink{255.0, 211.0, 230.0};
                constexpr std::array<double, 3> kSky{208.0, 230.0, 255.0};
                constexpr std::array<double, 3> kCream{255.0, 241.0, 212.0};
                for (std::size_t c = 0; c < 3; ++c)
                {
                    base[c] += (kPink[c] - base[c]) * 0.55 * one * (1.0 - two);
                    base[c] += (kSky[c] - base[c]) * 0.55 * two * (1.0 - one);
                    base[c] += (kCream[c] - base[c]) * 0.45 * one * two;
                }
            }
            // Its edge: a line that is bright where it faces the light (up on the left), less so across from
            // it.
            double inside = 0.0;
            double faceX = 0.0;
            double faceY = 0.0;
            if (cornerX > 0.0 && cornerY > 0.0)
            {
                const double away = std::sqrt((cornerX * cornerX) + (cornerY * cornerY));
                inside = radius - away;
                faceX = away > 0.0 ? cornerX / away : 0.0;
                faceY = away > 0.0 ? cornerY / away : 0.0;
            }
            else
            {
                inside = radius - std::max(cornerX, cornerY);
                faceX = cornerX >= cornerY ? 1.0 : 0.0;
                faceY = cornerX >= cornerY ? 0.0 : 1.0;
            }
            if (inside < deep)
            {
                faceX = fromMiddleX < 0.0 ? -faceX : faceX;
                faceY = fromMiddleY < 0.0 ? -faceY : faceY;
                const double faces = -((faceX * 0.42) + (faceY * 0.91));
                const double lit = faces >= 0.0 ? faces : -faces * 0.45;
                const double strength = light.faint + ((light.edge - light.faint) * lit);
                const double on = std::clamp(1.0 - ((inside - line) / (line * 0.6)), 0.0, 1.0);
                const double glow = 1.0 - (std::max(inside, 0.0) / deep);
                white += (strength * on) + (light.glow * glow * glow * (0.4 + (0.6 * lit)));
                if (metal && faces < 0.0)
                {
                    toned += 0.22 * faces * glow * glow; // it turns away from the light below
                }
            }
            white = std::clamp(white, 0.0, 1.0);
            for (std::size_t c = 0; c < 3; ++c)
            {
                const double shown = std::clamp(base[c] * (1.0 + toned), 0.0, 255.0);
                pixel[c] = static_cast<float>(shown + ((255.0 - shown) * white));
            }
        }
    }
}

std::optional<Material> materialOf(domain::DeskStyle style) noexcept
{
    switch (style)
    {
    case domain::DeskStyle::Glass:
        return Material::Glass;
    case domain::DeskStyle::Crystal:
        return Material::Crystal;
    case domain::DeskStyle::Smoke:
        return Material::Smoke;
    case domain::DeskStyle::Metal:
        return Material::Metal;
    case domain::DeskStyle::Pearl:
        return Material::Pearl;
    case domain::DeskStyle::Aero:
        return Material::Aero;
    case domain::DeskStyle::Solid:
        return Material::Solid;
    case domain::DeskStyle::Clear:
        break;
    }
    return std::nullopt;
}

std::optional<Material> materialOf(domain::BarBackground::Kind kind) noexcept
{
    using Kind = domain::BarBackground::Kind;
    switch (kind)
    {
    case Kind::Acrylic:
    case Kind::Mica:
        return Material::Glass;
    case Kind::Crystal:
        return Material::Crystal;
    case Kind::Smoke:
        return Material::Smoke;
    case Kind::Metal:
        return Material::Metal;
    case Kind::Pearl:
        return Material::Pearl;
    case Kind::Aero:
        return Material::Aero;
    case Kind::Solid:
    case Kind::Transparent:
        break;
    }
    return std::nullopt;
}

} // namespace rmw::barapp
