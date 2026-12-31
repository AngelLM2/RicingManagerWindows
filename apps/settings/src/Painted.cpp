#include "Painted.hpp"

#include "Glass.hpp"
#include "Material.hpp"
#include "Panel.hpp"
#include "Pictures.hpp"

#include "rmw/providers/Windows.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

namespace rmw::settingsapp
{
namespace
{

constexpr std::size_t kKept = 48;
constexpr int kFewPixels = 96; // of the wallpaper behind glass: nothing of what is lost shows

providers::IconPixels pixelsOf(const slint::Image& image)
{
    const auto buffer = image.to_rgba8();
    if (!buffer)
    {
        return {};
    }
    providers::IconPixels out{static_cast<int>(buffer->width()), static_cast<int>(buffer->height()), {}};
    out.rgba.resize(static_cast<std::size_t>(buffer->width()) * buffer->height() * 4);
    std::memcpy(out.rgba.data(), buffer->begin(), out.rgba.size());
    return out;
}

slint::Image imageOf(const providers::IconPixels& pixels)
{
    if (pixels.empty())
    {
        return {};
    }
    slint::SharedPixelBuffer<slint::Rgba8Pixel> out(static_cast<std::uint32_t>(pixels.width),
                                                    static_cast<std::uint32_t>(pixels.height));
    std::memcpy(out.begin(), pixels.rgba.data(), pixels.rgba.size());
    return slint::Image(out);
}

barapp::SmallPicture fewOf(const slint::Image& wallpaper)
{
    const providers::IconPixels few = providers::shrinkPixels(pixelsOf(wallpaper), kFewPixels);
    barapp::SmallPicture out{few.width, few.height, {}};
    out.rgb.reserve(few.rgba.size() / 4 * 3);
    for (std::size_t i = 0; i + 3 < few.rgba.size(); i += 4)
    {
        out.rgb.insert(out.rgb.end(), {few.rgba[i], few.rgba[i + 1], few.rgba[i + 2]});
    }
    return out;
}

} // namespace

Painted::Painted() = default;
Painted::~Painted() = default;

slint::Image Painted::fitted(const slint::Image& source, int width, int height, int radius, bool named)
{
    width = std::clamp(width, 0, 8'192);
    height = std::clamp(height, 0, 8'192);
    if (width == 0 || height == 0 || source.size().width == 0)
    {
        return {};
    }
    const auto known = std::ranges::find_if(m_cuts, [&](const Cut& cut) {
        return cut.width == width && cut.height == height && cut.radius == radius && cut.named == named &&
               cut.source == source;
    });
    if (known != m_cuts.end())
    {
        const Cut cut = *known;
        m_cuts.erase(known);
        m_cuts.push_front(cut);
        return cut.picture;
    }
    providers::IconPixels pixels = barapp::cropped(pixelsOf(source), width, height);
    if (named)
    {
        for (int y = pixels.height * 48 / 100; y < pixels.height; ++y)
        {
            const double down = std::max(0.0, ((static_cast<double>(y) / pixels.height) - 0.48) / 0.52);
            const double left = 1.0 - (0.68 * down * std::sqrt(down));
            const auto from = static_cast<std::size_t>(y) * static_cast<std::size_t>(pixels.width) * 4;
            for (std::size_t i = from; i < from + (static_cast<std::size_t>(pixels.width) * 4); ++i)
            {
                pixels.rgba[i] =
                    i % 4 == 3 ? pixels.rgba[i] : static_cast<std::uint8_t>(pixels.rgba[i] * left);
            }
        }
    }
    barapp::roundCorners(pixels, radius);
    m_cuts.push_front({source, width, height, radius, named, imageOf(pixels)});
    if (m_cuts.size() > kKept)
    {
        m_cuts.pop_back();
    }
    return m_cuts.front().picture;
}

int Painted::wear(const slint::Image& wallpaper, const domain::Color& ground, bool dark)
{
    const barapp::SmallPicture few = wallpaper.size().width > 0 ? fewOf(wallpaper) : barapp::SmallPicture{};
    m_panes.push_front(
        {++m_number, std::make_unique<barapp::GlassPicture>(few, 7.0), ground, dark, 0, 0, {}});
    if (m_panes.size() > 2)
    {
        m_panes.pop_back();
    }
    return m_number;
}

slint::Image Painted::glass(int width, int height, int number)
{
    width = std::clamp(width, 0, 4'096);
    height = std::clamp(height, 0, 4'096);
    const auto pane = std::ranges::find(m_panes, number, &Pane::number);
    if (pane == m_panes.end() || width == 0 || height == 0)
    {
        return {};
    }
    if (pane->width == width && pane->height == height)
    {
        return pane->picture;
    }
    const std::array<float, 3> ground{static_cast<float>(pane->ground.r), static_cast<float>(pane->ground.g),
                                      static_cast<float>(pane->ground.b)};
    std::vector<float> rgb = pane->behind->through({}, width, height);
    if (rgb.empty())
    {
        rgb.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3);
        for (std::size_t i = 0; i < rgb.size(); ++i)
        {
            rgb[i] = ground[i % 3];
        }
    }
    // The words on it are read whatever the wallpaper: it is only a breath of its color, darker over a dark
    // ground and lighter over a light one.
    const float share = pane->dark ? 0.72F : 0.76F;
    float* pixel = rgb.data();
    for (int y = 0; y < height; ++y)
    {
        const float down = static_cast<float>(y) / static_cast<float>(height);
        const float sheen = down < 0.35F ? (1.0F - (down / 0.35F)) * (1.0F - (down / 0.35F)) * 0.045F : 0.0F;
        for (int x = 0; x < width; ++x)
        {
            for (std::size_t c = 0; c < 3; ++c, ++pixel)
            {
                const float behind = pane->dark ? *pixel * 0.62F : *pixel + ((255.0F - *pixel) * 0.42F);
                const float shown = behind + ((ground[c] - behind) * share);
                *pixel = shown + ((255.0F - shown) * sheen);
            }
        }
    }
    pane->width = width;
    pane->height = height;
    pane->picture = barapp::smoothPicture(rgb, width, height);
    return pane->picture;
}

std::vector<slint::Image> Painted::samples(const slint::Image& wallpaper, const domain::Color& tint,
                                           double scale)
{
    const int width = std::max(8, static_cast<int>(std::lround(40.0 * scale)));
    const int height = std::max(8, static_cast<int>(std::lround(32.0 * scale)));
    const barapp::GlassPicture behind(wallpaper.size().width > 0 ? fewOf(wallpaper) : barapp::SmallPicture{},
                                      2.0);
    // Not the whole wallpaper in a drop: where its colors change.
    const barapp::GlassRect part{0.30, 0.25, 0.70, 0.80};
    std::vector<slint::Image> out;
    for (const barapp::Material material :
         {barapp::Material::Glass, barapp::Material::Crystal, barapp::Material::Smoke,
          barapp::Material::Metal, barapp::Material::Pearl, barapp::Material::Aero, barapp::Material::Solid})
    {
        const barapp::Finish finish{material, tint,
                                    material == barapp::Material::Crystal ? barapp::kCrystalShare : 0.5,
                                    11.0 * scale, scale};
        const domain::Color whole = behind.empty() ? tint : behind.mean(part);
        std::vector<float> rgb = behind.through(part, width, height);
        while (rgb.size() < static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 3)
        {
            rgb.insert(rgb.end(), {static_cast<float>(whole.r), static_cast<float>(whole.g),
                                   static_cast<float>(whole.b)});
        }
        barapp::lay(rgb, width, height, finish, whole);
        providers::IconPixels pixels = pixelsOf(barapp::smoothPicture(rgb, width, height));
        barapp::roundCorners(pixels, 11.0 * scale);
        out.push_back(imageOf(pixels));
    }
    return out;
}

} // namespace rmw::settingsapp
