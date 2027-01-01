#include "rmw/settings/PluginShelf.hpp"

#include "rmw/settings/Model.hpp"

#include "rmw/domain/Color.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <iterator>
#include <utility>

namespace rmw::settings
{
namespace
{

using domain::BarItem;
using domain::Value;

constexpr std::array<Zone, 3> kZones = {Zone::Left, Zone::Center, Zone::Right};

template <class Number>
std::optional<Number> numberIn(std::string_view text)
{
    Number number{};
    const auto [end, problem] = std::from_chars(text.data(), text.data() + text.size(), number);
    return problem == std::errc{} && end == text.data() + text.size() ? std::optional(number) : std::nullopt;
}

bool fits(const domain::ConfigField& field, double number) noexcept
{
    // ("nan" and "inf" read as numbers, and NaN passes every min and max.)
    return std::isfinite(number) && (!field.min || number >= *field.min) && (!field.max || number <= *field.max);
}

} // namespace

std::string_view pluginTrouble(std::string_view reason) noexcept
{
    struct Sign
    {
        std::string_view words;
        std::string_view key;
    };
    // In this order: a callback that ran long also says where it was.
    constexpr auto kSigns = std::to_array<Sign>({
        {"memory", "memory"},
        {"ran longer", "slow"},
        {"hung", "slow"},
        {"plugin API", "version"},
        {"needs Ricing Manager", "version"},
        {"compile", "drawing"},
        {".slint", "drawing"},
        {"widget.", "drawing"},
        {"plugin.toml", "files"},
        {"cannot find", "files"},
        {"not found", "files"},
        {"open", "files"},
    });
    if (reason.empty())
    {
        return {};
    }
    const auto found =
        std::ranges::find_if(kSigns, [&](const Sign& sign) { return reason.find(sign.words) != std::string_view::npos; });
    return found == kSigns.end() ? "error" : found->key;
}

std::vector<std::size_t> barsWith(const domain::Rice& rice, std::string_view plugin)
{
    std::vector<std::size_t> found;
    for (std::size_t i = 0; i < rice.bars.size(); ++i)
    {
        const domain::BarConfig shown = domain::withStyle(rice.bars[i]);
        if (std::ranges::any_of(std::array{&shown.left, &shown.center, &shown.right}, [&](const auto* zone) {
                return std::ranges::find(*zone, plugin, &BarItem::id) != zone->end();
            }))
        {
            found.push_back(i);
        }
    }
    return found;
}

bool putOnBar(domain::Rice& rice, std::string_view plugin, std::size_t bar)
{
    if (bar >= rice.bars.size())
    {
        return false;
    }
    const auto shown = barsWith(rice, plugin);
    if (std::ranges::find(shown, bar) == shown.end())
    {
        domain::BarConfig& config = rice.bars[bar];
        const Zone zone = domain::withStyle(config).right.empty() ? Zone::Center : Zone::Right;
        addItem(config, zone, std::string(plugin));
        auto& items = zoneOf(config, zone);
        if (items.empty() || items.back().id != plugin)
        {
            return false; // the zone is full
        }
        if (const auto hour = std::ranges::find(items, "clock", &BarItem::id); hour != items.end())
        {
            std::rotate(hour, std::prev(items.end()), items.end()); // from the end to before the clock
        }
    }
    if (std::ranges::none_of(rice.pluginRequirements, [&](const auto& asked) { return asked.id == plugin; }))
    {
        rice.pluginRequirements.push_back({std::string(plugin), {}});
    }
    return true;
}

void takeOffBar(domain::Rice& rice, std::string_view plugin, std::size_t bar)
{
    if (bar < rice.bars.size())
    {
        for (const Zone zone : kZones)
        {
            for (;;)
            {
                const domain::BarConfig shown = domain::withStyle(rice.bars[bar]);
                const auto& items = zone == Zone::Left     ? shown.left
                                    : zone == Zone::Center ? shown.center
                                                           : shown.right;
                const auto at = std::ranges::find(items, plugin, &BarItem::id);
                if (at == items.end())
                {
                    break;
                }
                removeItem(rice.bars[bar], zone, static_cast<std::size_t>(at - items.begin()));
            }
        }
    }
    if (barsWith(rice, plugin).empty())
    {
        std::erase_if(rice.pluginRequirements, [&](const auto& asked) { return asked.id == plugin; });
    }
}

Value pluginSetting(const domain::Rice& rice, std::string_view plugin, const domain::ConfigField& field)
{
    for (const auto& bar : rice.bars)
    {
        for (const auto* zone : {&bar.left, &bar.center, &bar.right})
        {
            const auto item = std::ranges::find(*zone, plugin, &BarItem::id);
            const Value* own = item != zone->end() ? item->config.find(field.key) : nullptr;
            if (own != nullptr)
            {
                return *own;
            }
        }
    }
    const auto known = std::ranges::find(rice.pluginSettings, plugin, &domain::PluginSettings::id);
    const Value* set = known != rice.pluginSettings.end() ? known->config.find(field.key) : nullptr;
    return set != nullptr ? *set : field.defaultValue;
}

std::string settingText(const Value& value)
{
    if (const auto* on = std::get_if<bool>(&value.data))
    {
        return *on ? "true" : "false";
    }
    if (const auto* whole = std::get_if<std::int64_t>(&value.data))
    {
        return std::to_string(*whole);
    }
    if (const auto* number = std::get_if<double>(&value.data))
    {
        return std::format("{}", *number);
    }
    if (const auto* text = std::get_if<std::string>(&value.data))
    {
        return *text;
    }
    // A place, by its name.
    const Value* name = value.find("name");
    const auto* text = name != nullptr ? std::get_if<std::string>(&name->data) : nullptr;
    return text != nullptr ? *text : std::string();
}

std::optional<Value> settingFrom(const domain::ConfigField& field, std::string_view text)
{
    using T = domain::ConfigType;
    switch (field.type)
    {
    case T::Bool:
        return Value{text == "true"};
    case T::Int: {
        const auto number = numberIn<std::int64_t>(text);
        return number && fits(field, static_cast<double>(*number)) ? std::optional(Value{*number}) : std::nullopt;
    }
    case T::Float: {
        std::string plain(text);
        if (std::ranges::count(plain, ',') == 1 && plain.find('.') == std::string::npos)
        {
            std::ranges::replace(plain, ',', '.');
        }
        const auto number = numberIn<double>(plain);
        return number && fits(field, *number) ? std::optional(Value{*number}) : std::nullopt;
    }
    case T::Color:
        return text.starts_with("palette.") || domain::Color::parse(text) ? std::optional(Value{std::string(text)})
                                                                         : std::nullopt;
    case T::Choice:
        return std::ranges::find(field.choices, text) != field.choices.end()
                   ? std::optional(Value{std::string(text)})
                   : std::nullopt;
    case T::String:
        return text.size() <= field.maxLength ? std::optional(Value{std::string(text)}) : std::nullopt;
    case T::Place:
        break; // chosen from a list, not typed
    }
    return std::nullopt;
}

void setPluginSetting(domain::Rice& rice, std::string_view plugin, std::string_view key, Value value)
{
    for (auto& bar : rice.bars)
    {
        for (auto* zone : {&bar.left, &bar.center, &bar.right})
        {
            for (BarItem& item : *zone)
            {
                if (auto* own = std::get_if<Value::Table>(&item.config.data); own != nullptr && item.id == plugin)
                {
                    std::erase_if(*own, [&](const domain::ValueMember& member) { return member.key == key; });
                }
            }
        }
    }
    auto known = std::ranges::find(rice.pluginSettings, plugin, &domain::PluginSettings::id);
    if (known == rice.pluginSettings.end())
    {
        rice.pluginSettings.push_back({std::string(plugin), Value{Value::Table{}}});
        known = rice.pluginSettings.end() - 1;
    }
    if (known->config.table() == nullptr)
    {
        known->config.data = Value::Table{};
    }
    auto& table = std::get<Value::Table>(known->config.data);
    if (const auto member = std::ranges::find(table, key, &domain::ValueMember::key); member != table.end())
    {
        member->value = std::move(value);
        return;
    }
    table.push_back({std::string(key), std::move(value)});
    std::ranges::sort(table, {}, &domain::ValueMember::key); // as TOML reads them back
}

} // namespace rmw::settings
