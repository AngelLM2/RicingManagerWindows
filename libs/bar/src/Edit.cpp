#include "rmw/bar/Edit.hpp"

#include <algorithm>
#include <array>

namespace rmw::bar
{
namespace
{

using domain::BarConfig;
using domain::BarItem;

constexpr std::array kZones = {&BarConfig::left, &BarConfig::center, &BarConfig::right};

bool isApps(std::string_view id) noexcept
{
    return id == "dock" || id == "windows";
}

// What a widget of the bar before was told goes to the one like it in the new bar, unless that one says
// otherwise.
void inherit(BarItem& item, const BarConfig& from)
{
    for (const auto zone : kZones)
    {
        for (const BarItem& other : from.*zone)
        {
            const auto* told = other.config.table();
            if (told == nullptr || (other.id != item.id && !(isApps(other.id) && isApps(item.id))))
            {
                continue;
            }
            if (item.config.table() == nullptr)
            {
                item.config = domain::Value{domain::Value::Table{}};
            }
            auto& own = std::get<domain::Value::Table>(item.config.data);
            for (const domain::ValueMember& member : *told)
            {
                // How the apps look belongs to the bar's shape: a thin one draws them, a thick one shows
                // them.
                if (isApps(item.id) && other.id != item.id && member.key != "pinned")
                {
                    continue;
                }
                if (std::ranges::find(own, member.key, &domain::ValueMember::key) == own.end())
                {
                    own.push_back(member);
                }
            }
            if (own.empty())
            {
                item.config = {};
            }
            return;
        }
    }
}

} // namespace

std::optional<domain::ColorRef> named(const std::optional<domain::ColorRef>& color,
                                      std::span<const domain::PaletteEntry> palette)
{
    const auto* exact = color ? std::get_if<domain::Color>(&color->value) : nullptr;
    if (exact == nullptr)
    {
        return color;
    }
    const auto entry = std::ranges::find(palette, *exact, &domain::PaletteEntry::color);
    return entry == palette.end() ? color : domain::ColorRef{entry->name};
}

void writeChange(BarConfig& raw, const BarConfig& before, const BarConfig& now,
                 std::span<const std::string> keys, std::span<const domain::PaletteEntry> palette)
{
    const bool all = raw.keys.empty() && raw.skin.empty() && !raw.style; // a bar that writes everything
    for (const std::string& key : keys)
    {
        const bool own = all || std::ranges::find(raw.keys, key) != raw.keys.end();
        bool writes = true;
        if (key == "position")
        {
            raw.position = now.position;
        }
        else if (key == "mode")
        {
            raw.mode = now.mode;
        }
        else if (key == "thickness")
        {
            raw.thickness = now.thickness;
        }
        else if (key == "length")
        {
            raw.length = now.length;
        }
        else if (key == "margin")
        {
            raw.margin = now.margin;
        }
        else if (key == "radius")
        {
            raw.radius = now.radius;
        }
        else if (key == "background")
        {
            if (!own)
            {
                raw.background = before.background; // its skin's or its style's until now
                raw.background.tint = named(before.background.tint, palette);
            }
            raw.background.kind = now.background.kind;
            raw.background.opacity = now.background.opacity;
            if (now.background.tint != before.background.tint)
            {
                raw.background.tint = named(now.background.tint, palette);
            }
        }
        else if (key == "foreground")
        {
            if (now.foreground != before.foreground)
            {
                raw.foreground = named(now.foreground, palette);
            }
            else if (!own)
            {
                continue;
            }
            writes = raw.foreground.has_value();
        }
        else if (key == "autohide")
        {
            raw.autohide = now.autohide;
        }
        else if (key == "left" || key == "center" || key == "right")
        {
            const auto zone = key == "left" ? kZones[0] : key == "center" ? kZones[1] : kZones[2];
            raw.*zone = now.*zone;
        }
        else
        {
            continue;
        }
        if (!all && writes && !own)
        {
            raw.keys.push_back(key);
        }
        else if (!all && !writes)
        {
            std::erase(raw.keys, key);
        }
    }
}

BarConfig inStyle(const BarConfig& bar, domain::BarStyle style)
{
    BarConfig out = domain::barStyle(style);
    out.monitor = bar.monitor;
    out.hideNativeTaskbar = bar.hideNativeTaskbar;
    out.foreground = bar.foreground;
    out.background.tint = bar.background.tint;
    if (bar.background.opacity)
    {
        out.background.opacity = bar.background.opacity;
    }
    for (const auto zone : kZones)
    {
        for (BarItem& item : out.*zone)
        {
            inherit(item, bar);
        }
    }
    return out;
}

void writeStyle(BarConfig& raw, const BarConfig& shown, domain::BarStyle style,
                std::span<const domain::PaletteEntry> palette)
{
    const BarConfig ready = domain::barStyle(style);
    const domain::MonitorSelector monitor = raw.monitor;
    raw = inStyle(shown, style);
    raw.monitor = monitor;
    raw.style = style;
    raw.background.tint = named(raw.background.tint, palette);
    raw.foreground = named(raw.foreground, palette);
    // The style writes the rest.
    raw.keys.clear();
    if (raw.background.tint || raw.background.opacity != ready.background.opacity)
    {
        raw.keys.emplace_back("background");
    }
    if (raw.foreground)
    {
        raw.keys.emplace_back("foreground");
    }
    if (raw.hideNativeTaskbar != ready.hideNativeTaskbar)
    {
        raw.keys.emplace_back("hide_native_taskbar");
    }
    constexpr std::array kNames = {"left", "center", "right"};
    for (std::size_t i = 0; i < kZones.size(); ++i)
    {
        const auto& own = raw.*kZones[i];
        const auto& theirs = ready.*kZones[i];
        const bool same = std::ranges::equal(own, theirs, [](const BarItem& a, const BarItem& b) {
            return a.id == b.id && a.config == b.config;
        });
        if (!same)
        {
            raw.keys.emplace_back(kNames[i]);
        }
    }
}

} // namespace rmw::bar
