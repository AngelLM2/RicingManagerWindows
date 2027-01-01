#include "Prints.hpp"

#include "rmw/bar/Desk.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace rmw::barapp
{
namespace
{

constexpr std::array<PrintPlace, 1> kSmall = {{{78.0, 76.0, 114.0, 132.0, 8.0, -4.5}}};
constexpr std::array<PrintPlace, 2> kMedium = {
    {{100.0, 77.0, 112.0, 130.0, 8.0, -6.0}, {222.0, 78.0, 114.0, 132.0, 8.0, 4.5}}};
constexpr std::array<PrintPlace, 2> kLarge = {
    {{118.0, 126.0, 196.0, 226.0, 12.0, -7.5}, {210.0, 198.0, 200.0, 230.0, 12.0, 5.5}}};

constexpr double kPaperCorner = 3.0;
constexpr double kShadowDown = 3.0;
constexpr double kShadowSoft = 11.0;
constexpr double kShadowDark = 0.34;

struct Tone
{
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
};

Tone between(const Tone& a, const Tone& b, double share) noexcept
{
    return {a.r + ((b.r - a.r) * share), a.g + ((b.g - a.g) * share), a.b + ((b.b - a.b) * share)};
}

// The photo at a point, between its pixels.
Tone photoAt(const providers::IconPixels& photo, double x, double y) noexcept
{
    const double fx = std::clamp(x - 0.5, 0.0, photo.width - 1.0);
    const double fy = std::clamp(y - 0.5, 0.0, photo.height - 1.0);
    const int left = static_cast<int>(fx);
    const int top = static_cast<int>(fy);
    const int right = std::min(left + 1, photo.width - 1);
    const int below = std::min(top + 1, photo.height - 1);
    const auto pixel = [&](int px, int py) {
        const auto at = ((static_cast<std::size_t>(py) * static_cast<std::size_t>(photo.width)) +
                         static_cast<std::size_t>(px)) *
                        4;
        return Tone{static_cast<double>(photo.rgba[at]), static_cast<double>(photo.rgba[at + 1]),
                    static_cast<double>(photo.rgba[at + 2])};
    };
    return between(between(pixel(left, top), pixel(right, top), fx - left),
                   between(pixel(left, below), pixel(right, below), fx - left), fy - top);
}

// How far a point is from a box with round corners around the middle; less than 0 inside.
double fromBox(double x, double y, double halfWidth, double halfHeight, double corner) noexcept
{
    const double dx = std::abs(x) - (halfWidth - corner);
    const double dy = std::abs(y) - (halfHeight - corner);
    const double outX = std::max(dx, 0.0);
    const double outY = std::max(dy, 0.0);
    return std::sqrt((outX * outX) + (outY * outY)) + std::min(std::max(dx, dy), 0.0) - corner;
}

} // namespace

std::span<const PrintPlace> printPlaces(domain::DeskSize size) noexcept
{
    switch (size)
    {
    case domain::DeskSize::Small:
        return kSmall;
    case domain::DeskSize::Large:
        return kLarge;
    case domain::DeskSize::Medium:
        break;
    }
    return kMedium;
}

std::vector<PrintPlace> printPlaces(domain::DeskSize size, double width, double height)
{
    const bar::DeskExtent own = bar::deskExtent(size);
    const double times = std::min(width / own.width, height / own.height);
    const double left = (width - (own.width * times)) / 2.0;
    const double top = (height - (own.height * times)) / 2.0;
    const auto places = printPlaces(size);
    std::vector<PrintPlace> out(places.begin(), places.end());
    for (PrintPlace& place : out)
    {
        place.x = left + (place.x * times);
        place.y = top + (place.y * times);
        place.width *= times;
        place.height *= times;
        place.border *= times;
    }
    return out;
}

providers::IconPixels layPrints(int width, int height, double scale, std::span<const PrintPlace> places,
                                std::span<const providers::IconPixels> photos, const domain::Color& empty)
{
    providers::IconPixels out{std::max(width, 0), std::max(height, 0), {}};
    const std::size_t count = static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height);
    // Premultiplied while they are laid.
    std::vector<float> sheet(count * 4, 0.0F);
    const Tone bare{static_cast<double>(empty.r), static_cast<double>(empty.g), static_cast<double>(empty.b)};
    for (std::size_t i = 0; i < places.size(); ++i)
    {
        const PrintPlace& place = places[i];
        const providers::IconPixels* photo =
            i < photos.size() && !photos[i].empty() && photos[i].width > 0 && photos[i].height > 0
                ? &photos[i]
                : nullptr;
        const double turn = place.degrees * std::numbers::pi / 180.0;
        const double cosine = std::cos(turn);
        const double sine = std::sin(turn);
        const double halfWidth = place.width / 2.0;
        const double halfHeight = place.height / 2.0;
        const double side = place.photoSide();
        const double photoMiddle = -halfHeight + place.border + (side / 2.0); // from the paper's
        const double reach =
            std::sqrt((halfWidth * halfWidth) + (halfHeight * halfHeight)) + kShadowSoft + kShadowDown;
        const auto bound = [&](double at, int most) {
            return std::clamp(static_cast<int>(std::floor(at * scale)), 0, most);
        };
        const int left = bound(place.x - reach, out.width);
        const int right = bound(place.x + reach + 1.0, out.width);
        const int top = bound(place.y - reach, out.height);
        const int bottom = bound(place.y + reach + 1.0, out.height);
        for (int y = top; y < bottom; ++y)
        {
            for (int x = left; x < right; ++x)
            {
                const double dx = ((x + 0.5) / scale) - place.x;
                const double dy = ((y + 0.5) / scale) - place.y;
                const auto turned = [&](double px, double py) {
                    return std::array{(px * cosine) + (py * sine), (py * cosine) - (px * sine)};
                };
                float* const pixel =
                    &sheet[((static_cast<std::size_t>(y) * static_cast<std::size_t>(out.width)) +
                            static_cast<std::size_t>(x)) *
                           4];
                const auto over = [&](const Tone& tone, double share) {
                    const auto rest = static_cast<float>(1.0 - share);
                    pixel[0] = (pixel[0] * rest) + static_cast<float>(tone.r * share);
                    pixel[1] = (pixel[1] * rest) + static_cast<float>(tone.g * share);
                    pixel[2] = (pixel[2] * rest) + static_cast<float>(tone.b * share);
                    pixel[3] = (pixel[3] * rest) + static_cast<float>(share);
                };
                const auto fallen = turned(dx, dy - kShadowDown);
                const double under =
                    fromBox(fallen[0], fallen[1], halfWidth, halfHeight, kPaperCorner) + (kShadowSoft * 0.25);
                const double shade = std::clamp(1.0 - (under / kShadowSoft), 0.0, 1.0);
                if (shade > 0.0)
                {
                    over({}, kShadowDark * shade * shade * std::min(1.0, 1.6 - (shade * 0.6)));
                }
                const auto at = turned(dx, dy);
                const double paper = fromBox(at[0], at[1], halfWidth, halfHeight, kPaperCorner);
                const double solid = std::clamp(0.5 - (paper * scale), 0.0, 1.0);
                if (solid <= 0.0)
                {
                    continue;
                }
                // Light falls on it from the upper left.
                const double light = 1.0 - (0.028 * ((at[0] / halfWidth) + (at[1] / halfHeight) + 2.0) / 2.0);
                Tone tone{252.0 * light, 250.0 * light, 245.0 * light};
                const double px = at[0];
                const double py = at[1] - photoMiddle;
                const double inside = std::clamp(
                    0.5 - ((std::max(std::abs(px), std::abs(py)) - (side / 2.0)) * scale), 0.0, 1.0);
                if (inside > 0.0)
                {
                    Tone shown = between(bare, {255.0, 255.0, 255.0},
                                         0.30 * std::clamp(0.5 - ((px + py) / (side * 2.0)), 0.0, 1.0));
                    if (photo != nullptr)
                    {
                        shown = photoAt(*photo, ((px / side) + 0.5) * photo->width,
                                        ((py / side) + 0.5) * photo->height);
                    }
                    // A thin line of shade where the paper goes over it.
                    const double rim = std::clamp(
                        1.0 - (((side / 2.0) - std::max(std::abs(px), std::abs(py))) / 1.2), 0.0, 1.0);
                    shown = between(shown, {}, 0.10 * rim);
                    tone = between(tone, shown, inside);
                }
                over(tone, solid);
            }
        }
    }
    out.rgba.resize(count * 4);
    for (std::size_t i = 0; i < count; ++i)
    {
        const float alpha = sheet[(i * 4) + 3];
        const float back = alpha > 0.0F ? 1.0F / alpha : 0.0F;
        for (std::size_t c = 0; c < 3; ++c)
        {
            out.rgba[(i * 4) + c] =
                static_cast<std::uint8_t>(std::clamp((sheet[(i * 4) + c] * back) + 0.5F, 0.0F, 255.0F));
        }
        out.rgba[(i * 4) + 3] = static_cast<std::uint8_t>(std::clamp((alpha * 255.0F) + 0.5F, 0.0F, 255.0F));
    }
    return out;
}

} // namespace rmw::barapp
