#include "rmw/settings/Theme.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <optional>
#include <ranges>
#include <string_view>

namespace rmw::settings
{
namespace
{

using domain::Color;

constexpr Color kBlack{0, 0, 0};
constexpr Color kWhite{255, 255, 255};
constexpr double kEdgePixels = 1920.0; // a length in pixels, on the monitor the previews stand for

double luminance(const Color& color) noexcept
{
    const auto channel = [](std::uint8_t value) {
        const double v = value / 255.0;
        return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return (0.2126 * channel(color.r)) + (0.7152 * channel(color.g)) + (0.0722 * channel(color.b));
}

// 0 (a gray) to 1: how much color there is in it.
double chroma(const Color& color) noexcept
{
    const auto [low, high] = std::minmax({color.r, color.g, color.b});
    return (high - low) / 255.0;
}

// Its place on the color wheel, in degrees.
double hue(const Color& color) noexcept
{
    const double r = color.r / 255.0;
    const double g = color.g / 255.0;
    const double b = color.b / 255.0;
    const double high = std::max({r, g, b});
    const double span = high - std::min({r, g, b});
    if (span <= 0.0)
    {
        return 0.0;
    }
    const double sixth = high == r   ? std::fmod(((g - b) / span) + 6.0, 6.0)
                         : high == g ? ((b - r) / span) + 2.0
                                     : ((r - g) / span) + 4.0;
    return sixth * 60.0;
}

double hueDistance(const Color& a, const Color& b) noexcept
{
    const double apart = std::abs(hue(a) - hue(b));
    return std::min(apart, 360.0 - apart);
}

Color opaque(Color color) noexcept
{
    color.a = 255;
    return color;
}

// The first of `names` the palette has and `fits` takes.
template <typename Fits>
std::optional<Color> named(const domain::Rice& rice, std::initializer_list<std::string_view> names,
                           const Fits& fits)
{
    for (const auto name : names)
    {
        if (const auto* entry = rice.findPalette(name); entry != nullptr && fits(opaque(entry->color)))
        {
            return opaque(entry->color);
        }
    }
    return std::nullopt;
}

// `color` moved toward `toward` until it reads on every one of `grounds`.
Color readable(const Color& color, const Color& toward, std::initializer_list<Color> grounds, double wanted)
{
    const auto reads = [&](const Color& c) {
        return std::ranges::all_of(grounds,
                                   [&](const Color& ground) { return contrast(c, ground) >= wanted; });
    };
    for (int step = 0; step <= 20; ++step)
    {
        if (const Color c = mixed(color, toward, step / 20.0); reads(c))
        {
            return c;
        }
    }
    return toward;
}

bool isDark(const domain::Rice& rice, bool darkNow)
{
    if (rice.appearance && rice.appearance->mode)
    {
        switch (*rice.appearance->mode)
        {
        case domain::ThemeMode::Light:
        case domain::ThemeMode::Mixed: // the window is an app
            return false;
        case domain::ThemeMode::Dark:
            return true;
        case domain::ThemeMode::System:
        case domain::ThemeMode::Schedule:
            return darkNow;
        }
    }
    // It leaves the mode alone: its own base says which one it was made for.
    const auto base = named(rice, {"base", "background", "bg"}, [](const Color&) { return true; });
    return base ? luminance(*base) < 0.3 : darkNow;
}

Color accentOf(const domain::Rice& rice)
{
    if (rice.appearance && rice.appearance->accent)
    {
        return opaque(*rice.appearance->accent);
    }
    if (const auto* entry = rice.findPalette("accent"); entry != nullptr)
    {
        return opaque(entry->color);
    }
    const auto most = std::ranges::max_element(rice.palette, {},
                                               [](const domain::PaletteEntry& e) { return chroma(e.color); });
    return most != rice.palette.end() && chroma(most->color) > 0.15 ? opaque(most->color) : Theme{}.accent;
}

// The next color of the palette that is not one of `used` (nor a gray); without one, the accent turned.
Color another(const domain::Rice& rice, std::initializer_list<Color> used)
{
    for (const double apart : {40.0, 18.0})
    {
        for (const auto& entry : rice.palette)
        {
            const Color color = opaque(entry.color);
            if (chroma(color) > 0.2 &&
                std::ranges::all_of(used, [&](const Color& u) { return hueDistance(u, color) >= apart; }))
            {
                return color;
            }
        }
    }
    const Color first = *used.begin();
    return used.size() == 1 ? Color{first.b, first.r, first.g} : Color{first.g, first.b, first.r};
}

// The palette's red; without one, a plain red.
Color redOf(const domain::Rice& rice)
{
    constexpr Color kRed{0xE5, 0x48, 0x4D};
    const auto red = std::ranges::find_if(rice.palette, [&](const auto& entry) {
        return chroma(entry.color) > 0.35 && hueDistance(entry.color, kRed) < 16.0;
    });
    return red == rice.palette.end() ? kRed : opaque(red->color);
}

Color resolve(const std::optional<domain::ColorRef>& ref, const domain::Rice& rice, const Color& accent,
              const Color& otherwise)
{
    if (!ref)
    {
        return otherwise;
    }
    if (const auto* color = std::get_if<Color>(&ref->value))
    {
        return opaque(*color);
    }
    const auto& name = std::get<std::string>(ref->value);
    const auto* entry = rice.findPalette(name);
    return entry != nullptr ? opaque(entry->color) : name == "accent" ? accent : otherwise;
}

std::vector<std::string> idsOf(const std::vector<domain::BarItem>& items)
{
    std::vector<std::string> ids;
    ids.reserve(items.size());
    std::ranges::transform(items, std::back_inserter(ids), &domain::BarItem::id);
    return ids;
}

} // namespace

double contrast(const Color& a, const Color& b) noexcept
{
    const auto [low, high] =
        std::minmax({luminance(a), luminance(b)}); // a list: values, not references to them
    return (high + 0.05) / (low + 0.05);
}

Color mixed(const Color& color, const Color& other, double part) noexcept
{
    const auto channel = [part](std::uint8_t from, std::uint8_t to) {
        return static_cast<std::uint8_t>(std::clamp(std::lround(from + ((to - from) * part)), 0L, 255L));
    };
    return {channel(color.r, other.r), channel(color.g, other.g), channel(color.b, other.b), 255};
}

Theme themeOf(const domain::Rice& rice, bool darkNow)
{
    Theme theme;
    theme.dark = isDark(rice, darkNow);
    const Color accent = accentOf(rice);
    const Color strongest = theme.dark ? kWhite : kBlack; // where text goes when it must read better

    // A background of the right side; a rice of the other mode (a schedule) gets a tint of its accent.
    const auto ground = [&](const Color& c) { return theme.dark ? luminance(c) < 0.06 : luminance(c) > 0.7; };
    theme.background = named(rice, {"base", "background", "bg", "mantle", "crust"}, ground)
                           .value_or(theme.dark ? mixed({0x14, 0x15, 0x1C}, accent, 0.06)
                                                : mixed({0xFA, 0xF9, 0xF7}, accent, 0.05));

    theme.ink = readable(named(rice, {"text", "foreground", "fg", "ink"},
                               [&](const Color& c) { return contrast(c, theme.background) >= 3.0; })
                             .value_or(mixed(strongest, accent, 0.1)),
                         strongest, {theme.background}, kInkContrast);
    theme.panel =
        named(rice, {"surface", "panel", "surface0"},
              [&](const Color& c) {
                  const double apart = contrast(c, theme.background);
                  return apart > 1.02 && apart < 1.6 && contrast(c, theme.ink) >= kTextContrast + 1.0;
              })
            .value_or(theme.dark ? mixed(theme.background, theme.ink, 0.07)
                                 : mixed(theme.background, kWhite, 0.65));
    if (contrast(theme.panel, theme.background) < 1.02)
    {
        theme.panel = mixed(theme.background, theme.ink, 0.045); // nothing is lighter than a white base
    }
    theme.ink = readable(theme.ink, strongest, {theme.background, theme.panel}, kInkContrast);
    theme.line = mixed(theme.panel, theme.ink, theme.dark ? 0.15 : 0.16);
    theme.dim = readable(mixed(theme.ink, theme.background, 0.36), theme.ink, {theme.background, theme.panel},
                         kTextContrast + 0.3);

    const auto colored = [&](const Color& c) {
        return readable(c, strongest, {theme.background, theme.panel}, kTextContrast);
    };
    theme.accent = colored(accent);
    theme.accent2 = colored(another(rice, {accent}));
    theme.accent3 = colored(another(rice, {accent, theme.accent2}));

    theme.alert = colored(redOf(rice));

    const Color deep = mixed(theme.accent, kBlack, 0.88);
    const Color pale = mixed(theme.accent, kWhite, 0.94);
    theme.onAccent = contrast(deep, theme.accent) >= contrast(pale, theme.accent) ? deep : pale;
    return theme;
}

BarSummary summaryOf(const domain::BarConfig& written, const domain::Rice& rice, const Theme& theme)
{
    const domain::BarConfig bar = domain::withStyle(written);
    BarSummary summary;
    summary.position = bar.position;
    summary.thickness = bar.thickness;
    summary.fit = bar.length.fit;
    summary.length =
        std::clamp(bar.length.percent ? bar.length.value / 100.0 : bar.length.value / kEdgePixels, 0.05, 1.0);
    summary.radius = bar.radius;
    // margin: top, right, bottom, left; position: Top, Bottom, Left, Right.
    constexpr std::array<std::size_t, 4> kEdgeOf{0, 2, 3, 1};
    summary.gap = bar.margin.at(kEdgeOf.at(static_cast<std::size_t>(bar.position)));
    summary.opacity = bar.background.kind == domain::BarBackground::Kind::Transparent
                          ? 0.0
                          : std::clamp(bar.background.opacity.value_or(1.0), 0.0, 1.0);
    summary.tint = resolve(bar.background.tint, rice, theme.accent,
                           theme.dark ? Color{0x1C, 0x1C, 0x20} : Color{0xF3, 0xF3, 0xF3});
    // What it is made of, as near as one color comes to it (apps/bar/src/Material.cpp).
    using Kind = domain::BarBackground::Kind;
    const auto madeOf = [&](const Color& own, double share, double opacity) {
        summary.tint = mixed(summary.tint, own, share);
        summary.opacity = opacity;
    };
    switch (bar.background.kind)
    {
    case Kind::Crystal:
        madeOf(kWhite, 0.2, 0.4);
        break;
    case Kind::Smoke:
        madeOf({9, 9, 13}, 0.74, 0.8);
        break;
    case Kind::Metal:
        madeOf({148, 150, 160}, 0.42, 1.0);
        break;
    case Kind::Pearl:
        madeOf({255, 252, 253}, 0.9, 1.0);
        break;
    case Kind::Aero:
        madeOf(kWhite, 0.18, bar.background.opacity.value_or(0.5));
        break;
    default:
        break;
    }
    const Color otherwise = luminance(summary.tint) < 0.3 ? kWhite : Color{0x1A, 0x1A, 0x1A};
    summary.ink = resolve(bar.foreground, rice, theme.accent, otherwise);
    if (bar.background.kind == Kind::Pearl && contrast(summary.ink, summary.tint) < 3.0)
    {
        summary.ink = otherwise; // light words on it are not read
    }
    summary.left = idsOf(bar.left);
    summary.center = idsOf(bar.center);
    summary.right = idsOf(bar.right);
    for (const auto* zone : {&bar.left, &bar.center, &bar.right})
    {
        for (const domain::BarItem& item : *zone)
        {
            const auto* icons =
                item.id == "dock" || item.id == "windows" ? item.config.find("icons") : nullptr;
            const auto* kind = icons != nullptr ? std::get_if<std::string>(&icons->data) : nullptr;
            summary.lines = summary.lines || (kind != nullptr && *kind == "line");
        }
    }
    return summary;
}

} // namespace rmw::settings
