#include "rmw/bar/Edit.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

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

domain::Value::Array appsOf(const BarItem& dock)
{
    const auto* pinned = dock.config.find("pinned");
    const auto* list = pinned != nullptr ? std::get_if<domain::Value::Array>(&pinned->data) : nullptr;
    return list != nullptr ? *list : domain::Value::Array{};
}

// Told to the widget, over what it was told; nullptr: not told any more.
void tellItem(BarItem& item, std::string_view key, const domain::Value* value)
{
    if (item.config.table() == nullptr)
    {
        if (value == nullptr)
        {
            return;
        }
        item.config = domain::Value{domain::Value::Table{}};
    }
    auto& table = std::get<domain::Value::Table>(item.config.data);
    std::erase_if(table, [key](const domain::ValueMember& member) { return member.key == key; });
    if (value != nullptr)
    {
        table.push_back({std::string(key), *value});
    }
    if (table.empty())
    {
        item.config = {};
    }
}

bool isOpenApps(const domain::Value& app)
{
    const auto* id = std::get_if<std::string>(&app.data);
    return id != nullptr && *id == kOpenApps;
}

// Every app of the bar's docks in the first one: what another shape of the bar takes over.
BarConfig inOneDock(BarConfig bar)
{
    BarItem* first = nullptr;
    domain::Value::Array all;
    for (const auto zone : kZones)
    {
        auto& items = bar.*zone;
        for (auto item = items.begin(); item != items.end();)
        {
            if (item->id != "dock")
            {
                ++item;
                continue;
            }
            for (auto& app : appsOf(*item))
            {
                if (std::ranges::find(all, app) == all.end())
                {
                    all.push_back(std::move(app));
                }
            }
            // (Erasing never moves an earlier one: `first` stays good.)
            if (first == nullptr)
            {
                first = &*item;
                ++item;
            }
            else
            {
                item = items.erase(item);
            }
        }
    }
    if (first != nullptr)
    {
        const domain::Value list{std::move(all)};
        tellItem(*first, "pinned", std::get<domain::Value::Array>(list.data).empty() ? nullptr : &list);
        tellItem(*first, "others", nullptr);
    }
    return bar;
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
        else if (key == "place")
        {
            raw.place = now.place;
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
    const BarConfig told = inOneDock(bar);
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
            inherit(item, told);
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

bool showsOthers(const BarItem& dock)
{
    const auto* others = dock.config.find("others");
    const auto* on = others != nullptr ? std::get_if<bool>(&others->data) : nullptr;
    return on == nullptr || *on;
}

DockPins pinsOf(const BarItem& dock)
{
    DockPins pins;
    bool marked = false;
    for (const auto& app : appsOf(dock))
    {
        if (isOpenApps(app))
        {
            pins.before = std::exchange(marked, true) ? pins.before : pins.ids.size();
            continue;
        }
        if (const auto* id = std::get_if<std::string>(&app.data);
            id != nullptr && !id->empty() && std::ranges::find(pins.ids, *id) == pins.ids.end())
        {
            pins.ids.push_back(*id);
        }
    }
    if (!marked)
    {
        pins.before = pins.ids.size();
    }
    return pins;
}

void setPins(BarItem& dock, const DockPins& pins)
{
    domain::Value::Array list;
    for (std::size_t i = 0; i < pins.ids.size(); ++i)
    {
        if (i == pins.before)
        {
            list.push_back(domain::Value{std::string(kOpenApps)});
        }
        list.push_back(domain::Value{pins.ids[i]});
    }
    const domain::Value all{std::move(list)};
    tellItem(dock, "pinned", pins.ids.empty() ? nullptr : &all);
}

BarConfig withoutPins(BarConfig bar)
{
    for (const auto zone : kZones)
    {
        for (BarItem& item : bar.*zone)
        {
            if (item.id == "dock")
            {
                tellItem(item, "pinned", nullptr);
            }
        }
    }
    return bar;
}

Tiles tilesOf(const BarConfig& bar)
{
    Tiles tiles;
    std::size_t docks = 0;
    for (std::size_t zone = 0; zone < tiles.size(); ++zone)
    {
        for (const BarItem& item : bar.*kZones[zone])
        {
            if (item.id != "dock")
            {
                tiles[zone].push_back({item, 0, {}, false});
                continue;
            }
            const std::size_t dock = docks++;
            const DockPins pins = pinsOf(item);
            for (std::size_t i = 0; i <= pins.ids.size(); ++i)
            {
                if (i == pins.before && showsOthers(item))
                {
                    tiles[zone].push_back({item, dock, {}, true});
                }
                if (i < pins.ids.size())
                {
                    tiles[zone].push_back({item, dock, pins.ids[i], false});
                }
            }
        }
    }
    return tiles;
}

void gather(BarConfig& bar, const Tiles& tiles)
{
    for (std::size_t zone = 0; zone < tiles.size(); ++zone)
    {
        std::vector<BarItem> items;
        for (std::size_t i = 0; i < tiles[zone].size();)
        {
            const Tile& tile = tiles[zone][i];
            if (tile.item.id != "dock")
            {
                items.push_back(tile.item);
                ++i;
                continue;
            }
            // The apps side by side, once each, in the order they stand.
            BarItem dock = tile.item;
            DockPins pins;
            bool others = false;
            for (; i < tiles[zone].size() && tiles[zone][i].item.id == "dock"; ++i)
            {
                const Tile& app = tiles[zone][i];
                if (app.rest && !std::exchange(others, true))
                {
                    pins.before = pins.ids.size();
                }
                if (!app.app.empty() && std::ranges::find(pins.ids, app.app) == pins.ids.end())
                {
                    pins.ids.push_back(app.app);
                }
            }
            if (!others)
            {
                pins.before = pins.ids.size();
            }
            const domain::Value no{false};
            setPins(dock, pins);
            tellItem(dock, "others", others ? nullptr : &no);
            items.push_back(std::move(dock));
        }
        bar.*kZones[zone] = std::move(items);
    }
}

Stretch stretched(Grip grip, const Span& was, double low, double high, double edge, double by, double content,
                  double least, double scale)
{
    const double reach = 9.0 * scale;
    const double room = std::max(high - low, 1.0);
    const double middle = (low + high) / 2.0;
    double from = was.from;
    double to = was.to;
    if (grip == Grip::Whole)
    {
        const double long_ = to - from;
        from = std::clamp(from + by, low, std::max(low, high - long_));
        if (std::abs(from + (long_ / 2.0) - middle) < reach)
        {
            from = middle - (long_ / 2.0);
        }
        else if (from - low < reach)
        {
            from = low;
        }
        else if (high - (from + long_) < reach)
        {
            from = high - long_;
        }
        to = from + long_;
    }
    else
    {
        const bool centered = std::abs(((from + to) / 2.0) - middle) < 2.0 * scale;
        double longer = grip == Grip::End ? by : -by;
        const double most = centered ? room : grip == Grip::End ? high - from : to - low;
        double length =
            std::clamp((to - from) + (centered ? 2.0 * longer : longer), std::min(least, most), most);
        if (std::abs(length - content) < reach && content <= most)
        {
            length = content;
        }
        else if (most - length < reach)
        {
            length = most;
        }
        if (centered)
        {
            from = middle - (length / 2.0);
            to = from + length;
        }
        else if (grip == Grip::End)
        {
            to = from + length;
        }
        else
        {
            from = to - length;
        }
    }
    const double length = to - from;
    Stretch out;
    out.length.fit = grip != Grip::Whole && std::abs(length - content) < 0.5;
    out.length.percent = true;
    // (A share of the whole edge, its margins too, as the bar's length is read.)
    out.length.value = out.length.fit || room - length < 1.0
                           ? 100.0
                           : std::clamp(std::round(length / std::max(edge, 1.0) * 1000.0) / 10.0, 1.0, 100.0);
    const double left = room - length;
    out.place = left < 1.0 ? 50.0 : std::clamp(std::round((from - low) / left * 1000.0) / 10.0, 0.0, 100.0);
    return out;
}

} // namespace rmw::bar
