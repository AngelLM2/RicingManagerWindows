#include "rmw/bar/Plan.hpp"

#include "rmw/bar/Lock.hpp"
#include "rmw/base/Limits.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/domain/Identifiers.hpp"
#include "rmw/domain/PathRules.hpp"
#include "rmw/json/Json.hpp"
#include "rmw/json/Value.hpp"

#include <algorithm>
#include <format>
#include <initializer_list>

namespace rmw::bar
{
namespace
{

using json::Json;

Json colorJson(const std::optional<domain::ColorRef>& color)
{
    if (!color)
    {
        return nullptr;
    }
    const auto* resolved = std::get_if<domain::Color>(&color->value);
    return resolved != nullptr ? Json(resolved->toHex()) : Json(nullptr);
}

template <typename E>
std::optional<E> enumFromName(std::string_view name, std::initializer_list<E> values)
{
    for (const E value : values)
    {
        if (domain::toString(value) == name)
        {
            return value;
        }
    }
    return std::nullopt;
}

Json widgetsJson(std::span<const domain::DeskWidget> list)
{
    Json widgets = Json::array();
    for (const auto& widget : list)
    {
        Json one = {{"kind", widget.kind},
                    {"monitor", widget.monitor.toString()},
                    {"anchor", domain::toString(widget.anchor)},
                    {"x", widget.x},
                    {"y", widget.y},
                    {"size", domain::toString(widget.size)},
                    {"style", domain::toString(widget.style)},
                    {"tint", colorJson(widget.tint)},
                    {"foreground", colorJson(widget.foreground)},
                    {"accent", colorJson(widget.accent)},
                    {"settings", json::fromValue(widget.settings)}};
        if (widget.width)
        {
            one["width"] = *widget.width;
        }
        if (widget.height)
        {
            one["height"] = *widget.height;
        }
        widgets.push_back(std::move(one));
    }
    return widgets;
}

// Reads a plan written by the core; still checked like input (a bad plan must not crash the bar).
class PlanReader
{
public:
    Result<domain::BarConfig> bar(const Json& json, const std::string& path)
    {
        if (!json.is_object())
        {
            return bad(path, "expected an object");
        }
        domain::BarConfig bar;
        auto monitor = domain::MonitorSelector::parse(json::stringOr(json, "monitor", "all"));
        if (!monitor)
        {
            return bad(path + ".monitor", monitor.error().message());
        }
        bar.monitor = std::move(*monitor);
        const auto position = enumFromName<domain::BarPosition>(
            json::stringOr(json, "position", ""), {domain::BarPosition::Top, domain::BarPosition::Bottom,
                                                   domain::BarPosition::Left, domain::BarPosition::Right});
        const auto mode = enumFromName<domain::BarMode>(json::stringOr(json, "mode", ""),
                                                        {domain::BarMode::Reserve, domain::BarMode::Float});
        if (!position || !mode)
        {
            return bad(path, "unknown position or mode");
        }
        bar.position = *position;
        bar.mode = *mode;
        const auto thickness = json::intOr(json, "thickness", 0);
        const auto radius = json::intOr(json, "radius", 0);
        if (thickness < 16 || thickness > 512 || radius < 0 || radius > 256)
        {
            return bad(path, "thickness or radius out of range");
        }
        bar.thickness = static_cast<std::uint32_t>(thickness);
        bar.radius = static_cast<std::uint32_t>(radius);

        const Json length = json::memberOr(json, "length", Json::object());
        bar.length.percent = json::boolOr(length, "percent", true);
        bar.length.fit = json::boolOr(length, "fit", false);
        const Json lengthValue = json::memberOr(length, "value", Json());
        if (!lengthValue.is_number())
        {
            return bad(path + ".length", "expected a number");
        }
        bar.length.value = lengthValue.get<double>();
        if (bar.length.percent ? (bar.length.value < 1 || bar.length.value > 100)
                               : (bar.length.value < 16 || bar.length.value > 16'384))
        {
            return bad(path + ".length", "out of range");
        }

        const Json margin = json::memberOr(json, "margin", Json::array());
        if (!margin.is_array() || margin.size() != 4)
        {
            return bad(path + ".margin", "expected 4 numbers");
        }
        for (std::size_t i = 0; i < 4; ++i)
        {
            if (!margin[i].is_number_integer() || margin[i].get<std::int64_t>() < 0 ||
                margin[i].get<std::int64_t>() > 1'024)
            {
                return bad(path + ".margin", "margins are integers from 0 to 1024");
            }
            bar.margin[i] = margin[i].get<std::uint32_t>();
        }

        // (A plan of before 3.2 has none: in the middle, as every bar was.)
        const Json place = json::memberOr(json, "place", Json());
        bar.place = place.is_number() ? std::clamp(place.get<double>(), 0.0, 100.0) : 50.0;

        const Json background = json::memberOr(json, "background", Json::object());
        const auto kind = enumFromName<domain::BarBackground::Kind>(
            json::stringOr(background, "kind", ""),
            {domain::BarBackground::Kind::Solid, domain::BarBackground::Kind::Transparent,
             domain::BarBackground::Kind::Acrylic, domain::BarBackground::Kind::Mica,
             domain::BarBackground::Kind::Crystal, domain::BarBackground::Kind::Smoke,
             domain::BarBackground::Kind::Metal, domain::BarBackground::Kind::Pearl,
             domain::BarBackground::Kind::Aero});
        if (!kind)
        {
            return bad(path + ".background", "unknown kind");
        }
        bar.background.kind = *kind;
        auto tint = color(background, "tint", path + ".background.tint");
        auto foreground = color(json, "foreground", path + ".foreground");
        if (!tint || !foreground)
        {
            return std::unexpected(!tint ? tint.error() : foreground.error());
        }
        bar.background.tint = *tint;
        bar.foreground = *foreground;
        const Json opacity = json::memberOr(background, "opacity", Json());
        if (opacity.is_number())
        {
            bar.background.opacity = std::clamp(opacity.get<double>(), 0.0, 1.0);
        }
        bar.autohide = json::boolOr(json, "autohide", false);
        bar.hideNativeTaskbar = json::boolOr(json, "hideNativeTaskbar", false);

        for (auto [key, zone] :
             {std::pair{"left", &bar.left}, std::pair{"center", &bar.center}, std::pair{"right", &bar.right}})
        {
            auto items = this->items(json::memberOr(json, key, Json::array()), path + "." + key);
            if (!items)
            {
                return std::unexpected(std::move(items.error()));
            }
            *zone = std::move(*items);
        }
        return bar;
    }

    Result<domain::DeskWidget> widget(const Json& json, const std::string& path)
    {
        if (!json.is_object())
        {
            return bad(path, "expected an object");
        }
        domain::DeskWidget out;
        out.kind = json::stringOr(json, "kind", "");
        const auto known = domain::deskWidgetKinds();
        if (std::ranges::find(known, std::string_view(out.kind)) == known.end())
        {
            return bad(path, "unknown kind");
        }
        auto monitor = domain::MonitorSelector::parse(json::stringOr(json, "monitor", "primary"));
        const auto anchor = domain::deskAnchorFromName(json::stringOr(json, "anchor", ""));
        const auto size = domain::deskSizeFromName(json::stringOr(json, "size", ""));
        const auto style = domain::deskStyleFromName(json::stringOr(json, "style", ""));
        if (!monitor || !anchor || !size || !style)
        {
            return bad(path, "invalid monitor, anchor, size or style");
        }
        out.monitor = std::move(*monitor);
        out.anchor = *anchor;
        out.size = *size;
        out.style = *style;
        constexpr std::int64_t kFar = 10'000;
        out.x = static_cast<std::int32_t>(std::clamp<std::int64_t>(json::intOr(json, "x", 0), -kFar, kFar));
        out.y = static_cast<std::int32_t>(std::clamp<std::int64_t>(json::intOr(json, "y", 0), -kFar, kFar));
        const auto side = [&](const char* key) -> std::optional<std::int32_t> {
            const std::int64_t length = json::intOr(json, key, 0);
            return length > 0 ? std::optional(static_cast<std::int32_t>(std::min(length, kFar)))
                              : std::nullopt;
        };
        out.width = side("width");
        out.height = side("height");
        if (auto done = colors(
                json, path, {{"tint", &out.tint}, {"foreground", &out.foreground}, {"accent", &out.accent}});
            !done)
        {
            return std::unexpected(std::move(done.error()));
        }
        auto settings = json::toValue(json::memberOr(json, "settings", Json()), 0);
        if (!settings)
        {
            return bad(path, settings.error().message());
        }
        out.settings = std::move(*settings);
        return out;
    }

    Result<domain::PetConfig> pet(const Json& json)
    {
        domain::PetConfig out;
        out.kind = json::stringOr(json, "kind", "");
        out.coat = json::stringOr(json, "coat", "");
        const auto kinds = domain::petKinds();
        if (std::ranges::find(kinds, std::string_view(out.kind)) == kinds.end() ||
            !domain::petWears(out.kind, out.coat))
        {
            return bad("pet", "unknown kind or coat");
        }
        out.size = domain::deskSizeFromName(json::stringOr(json, "size", "")).value_or(out.size);
        if (auto done = colors(json, "pet", {{"color", &out.color}}); !done)
        {
            return std::unexpected(std::move(done.error()));
        }
        return out;
    }

    Result<domain::IslandConfig> island(const Json& json)
    {
        domain::IslandConfig out;
        auto monitor = domain::MonitorSelector::parse(json::stringOr(json, "monitor", "primary"));
        const Json shows = json::memberOr(json, "shows", Json::array());
        const auto tabs = domain::islandTabs();
        if (!monitor || !shows.is_array() || shows.size() > tabs.size())
        {
            return bad("island", "invalid monitor or tabs");
        }
        out.monitor = std::move(*monitor);
        const auto shape = domain::islandShapeFromName(json::stringOr(json, "shape", "notch"));
        if (!shape)
        {
            return bad("island", "unknown shape");
        }
        out.shape = *shape;
        for (const auto& tab : shows)
        {
            if (!tab.is_string() ||
                std::ranges::find(tabs, std::string_view(tab.get<std::string>())) == tabs.end())
            {
                return bad("island", "unknown tab");
            }
            out.shows.push_back(tab.get<std::string>());
        }
        if (auto done =
                colors(json, "island",
                       {{"tint", &out.tint}, {"foreground", &out.foreground}, {"accent", &out.accent}});
            !done)
        {
            return std::unexpected(std::move(done.error()));
        }
        return out;
    }

    Result<LockPlan> lock(const Json& json)
    {
        LockPlan out;
        const Json widgets = json::memberOr(json, "widgets", Json::array());
        const auto kinds = domain::lockWidgetKinds();
        if (!widgets.is_array() || widgets.empty() || widgets.size() > kinds.size())
        {
            return bad("lock", "expected a short list of widgets");
        }
        for (const auto& entry : widgets)
        {
            auto read = widget(entry, "lock");
            if (!read)
            {
                return std::unexpected(std::move(read.error()));
            }
            if (std::ranges::find(kinds, std::string_view(read->kind)) == kinds.end())
            {
                return bad("lock", "a widget that is not for the lock screen");
            }
            out.widgets.push_back(std::move(*read));
        }
        out.side = json::stringOr(json, "side", "right") == "left" ? domain::LockSide::Left
                                                                   : domain::LockSide::Right;
        const Json places = json::memberOr(json, "places", Json::array());
        const auto part = [](const Json& entry, std::string_view key) {
            const Json value = json::memberOr(entry, key, Json());
            return value.is_number() ? std::clamp(value.get<double>(), 0.0, 1.0) : 0.5;
        };
        for (const auto& entry : places.is_array() && places.size() <= kinds.size() ? places : Json::array())
        {
            const std::string kind = json::stringOr(entry, "kind", "");
            if (std::ranges::find(kinds, std::string_view(kind)) != kinds.end())
            {
                out.places.push_back({kind, part(entry, "x"), part(entry, "y")});
            }
        }
        auto picture = utf8To16(json::stringOr(json, "picture", ""));
        if (!picture)
        {
            return bad("lock", "invalid picture");
        }
        out.picture = std::filesystem::path(std::move(*picture));
        if (!out.picture.empty() && !out.picture.is_absolute())
        {
            return bad("lock", "the picture must be an absolute path");
        }
        out.source = json::stringOr(json, "source", "");
        out.turn = json::intOr(json, "turn", 0);
        return out;
    }

private:
    static Result<void> colors(
        const Json& json, const std::string& path,
        std::initializer_list<std::pair<std::string_view, std::optional<domain::ColorRef>*>> wanted)
    {
        for (const auto& [key, into] : wanted)
        {
            auto read = color(json, key, path);
            if (!read)
            {
                return std::unexpected(std::move(read.error()));
            }
            *into = std::move(*read);
        }
        return {};
    }

    static Error badError(const std::string& path, std::string_view what)
    {
        return {ErrorCode::InvalidData, std::format("bar plan: {}: {}", path, what)};
    }

    static std::unexpected<Error> bad(const std::string& path, std::string_view what)
    {
        return std::unexpected(badError(path, what));
    }

    static Result<std::optional<domain::ColorRef>> color(const Json& object, std::string_view key,
                                                         const std::string& path)
    {
        const Json value = json::memberOr(object, key, Json());
        if (value.is_null())
        {
            return std::optional<domain::ColorRef>{};
        }
        auto parsed = value.is_string() ? domain::Color::parse(value.get<std::string>())
                                        : Result<domain::Color>(fail(ErrorCode::InvalidData, "not a color"));
        if (!parsed)
        {
            return bad(path, R"(expected "#RRGGBB" or "#RRGGBBAA")");
        }
        return std::optional<domain::ColorRef>(domain::ColorRef{*parsed});
    }

    static Result<std::vector<domain::BarItem>> items(const Json& array, const std::string& path)
    {
        if (!array.is_array() || array.size() > limits::kBarMaxItemsPerZone)
        {
            return bad(path, "expected a list of at most 32 items");
        }
        std::vector<domain::BarItem> items;
        for (const auto& entry : array)
        {
            const std::string id = json::stringOr(entry, "id", "");
            if (id.empty() || id.size() > 128)
            {
                return bad(path, "every item needs an id");
            }
            auto config = json::toValue(json::memberOr(entry, "config", Json()), 0);
            if (!config)
            {
                return bad(path, config.error().message());
            }
            items.push_back({id, std::move(*config)});
        }
        return items;
    }
};

} // namespace

Result<Plan> planFromRice(const domain::Rice& rice, std::optional<domain::Color> accent)
{
    Plan plan;
    plan.riceName = rice.meta.name;
    plan.start.ours = domain::opensOurStart(rice);
    if (rice.start)
    {
        plan.start.pinned = rice.start->pinned;
    }
    if (rice.appearance && rice.appearance->accent)
    {
        accent = rice.appearance->accent;
    }
    const auto resolve = [&](std::optional<domain::ColorRef>& color) -> Result<void> {
        if (!color || !color->isPalette())
        {
            return {};
        }
        const auto& name = std::get<std::string>(color->value);
        const auto entry =
            std::ranges::find_if(rice.palette, [&](const domain::PaletteEntry& e) { return e.name == name; });
        if (entry == rice.palette.end())
        {
            if (name == "accent" && accent)
            {
                color->value = *accent;
                return {};
            }
            color.reset(); // from a skin: this rice has no such color
            return {};
        }
        color->value = entry->color;
        return {};
    };
    for (const domain::BarConfig& config : rice.bars)
    {
        // Its style fills what the bar (and its skin, applied by the core) leaves out.
        domain::BarConfig bar = domain::withStyle(config);
        if (auto tint = resolve(bar.background.tint); !tint)
        {
            return std::unexpected(std::move(tint.error()));
        }
        if (auto foreground = resolve(bar.foreground); !foreground)
        {
            return std::unexpected(std::move(foreground.error()));
        }
        plan.bars.push_back(std::move(bar));
    }
    const auto resolved =
        [&](std::initializer_list<std::optional<domain::ColorRef>*> colors) -> Result<void> {
        for (auto* color : colors)
        {
            if (auto done = resolve(*color); !done)
            {
                return done;
            }
        }
        return {};
    };
    plan.none = rice.none;
    plan.widgets = rice.widgets;
    for (auto& widget : plan.widgets)
    {
        if (auto done = resolved({&widget.tint, &widget.foreground, &widget.accent}); !done)
        {
            return std::unexpected(std::move(done.error()));
        }
    }
    plan.pet = rice.pet;
    if (plan.pet)
    {
        if (auto done = resolved({&plan.pet->color}); !done)
        {
            return std::unexpected(std::move(done.error()));
        }
    }
    plan.island = rice.island;
    if (plan.island)
    {
        if (auto done = resolved({&plan.island->tint, &plan.island->foreground, &plan.island->accent}); !done)
        {
            return std::unexpected(std::move(done.error()));
        }
    }
    if (accent && rice.findPalette("accent") == nullptr)
    {
        plan.palette.push_back({"accent", *accent});
    }
    plan.palette.insert(plan.palette.end(), rice.palette.begin(), rice.palette.end());
    return plan;
}

std::optional<LockPlan> lockFromRice(const domain::Rice& rice, std::optional<domain::Color> accent)
{
    if (!rice.lockscreen || rice.lockscreen->widgets.empty())
    {
        return std::nullopt;
    }
    if (rice.appearance && rice.appearance->accent)
    {
        accent = rice.appearance->accent;
    }
    if (const auto* own = rice.findPalette("accent"))
    {
        accent = own->color;
    }
    const auto resolved =
        [&](const std::optional<domain::ColorRef>& color) -> std::optional<domain::ColorRef> {
        if (!color || !color->isPalette())
        {
            return color;
        }
        const auto& name = std::get<std::string>(color->value);
        if (const auto* entry = rice.findPalette(name))
        {
            return domain::ColorRef{entry->color};
        }
        if (name == "accent" && accent)
        {
            return domain::ColorRef{*accent};
        }
        return std::nullopt;
    };
    LockPlan lock;
    lock.side = rice.lockscreen->side;
    lock.places = rice.lockscreen->places;
    for (const std::string& kind : rice.lockscreen->widgets)
    {
        domain::DeskWidget widget;
        widget.kind = kind;
        widget.size = lockSize(kind);
        const auto same = std::ranges::find(rice.widgets, kind, &domain::DeskWidget::kind);
        const auto like = same != rice.widgets.end() ? same : rice.widgets.begin();
        if (like != rice.widgets.end())
        {
            widget.style = like->style;
            widget.tint = resolved(like->tint);
            widget.foreground = resolved(like->foreground);
            widget.accent = resolved(like->accent);
        }
        if (same != rice.widgets.end())
        {
            widget.settings = same->settings;
        }
        if (!widget.accent && accent)
        {
            widget.accent = domain::ColorRef{*accent};
        }
        // A photo has its card there: loose prints are for the desktop.
        if (kind == "photos" && widget.style == domain::DeskStyle::Clear)
        {
            widget.style = domain::DeskStyle::Glass;
        }
        lock.widgets.push_back(std::move(widget));
    }
    return lock;
}

void addAppIcons(Plan& plan, const domain::Rice& rice, const std::filesystem::path& riceFolder)
{
    plan.appIcons.clear();
    if (!rice.icons)
    {
        return;
    }
    for (const auto& [program, file] : rice.icons->apps)
    {
        auto relative = utf8To16(file);
        if (relative)
        {
            plan.appIcons.push_back({program, (riceFolder / *relative).lexically_normal()});
        }
    }
}

std::string toJson(const Plan& plan)
{
    Json bars = Json::array();
    for (const auto& bar : plan.bars)
    {
        Json zones = Json::object();
        for (auto [key, zone] :
             {std::pair{"left", &bar.left}, std::pair{"center", &bar.center}, std::pair{"right", &bar.right}})
        {
            Json items = Json::array();
            for (const auto& item : *zone)
            {
                items.push_back({{"id", item.id}, {"config", json::fromValue(item.config)}});
            }
            zones[key] = std::move(items);
        }
        bars.push_back(
            {{"monitor", bar.monitor.toString()},
             {"position", domain::toString(bar.position)},
             {"mode", domain::toString(bar.mode)},
             {"thickness", bar.thickness},
             {"length",
              {{"percent", bar.length.percent}, {"value", bar.length.value}, {"fit", bar.length.fit}}},
             {"place", bar.place},
             {"margin", bar.margin},
             {"radius", bar.radius},
             {"background",
              {{"kind", domain::toString(bar.background.kind)},
               {"tint", colorJson(bar.background.tint)},
               {"opacity", bar.background.opacity ? Json(*bar.background.opacity) : Json(nullptr)}}},
             {"foreground", colorJson(bar.foreground)},
             {"autohide", bar.autohide},
             {"hideNativeTaskbar", bar.hideNativeTaskbar},
             {"left", zones["left"]},
             {"center", zones["center"]},
             {"right", zones["right"]}});
    }
    Json plugins = Json::array();
    for (const auto& plugin : plan.plugins)
    {
        plugins.push_back(
            {{"id", plugin.id}, {"folder", utf16To8Lossy(plugin.folder.native())}, {"dev", plugin.dev},
             {"stamp", plugin.stamp}});
    }
    Json appIcons = Json::array();
    for (const auto& icon : plan.appIcons)
    {
        appIcons.push_back({{"program", icon.program}, {"file", utf16To8Lossy(icon.file.native())}});
    }
    Json lock;
    if (plan.lock)
    {
        Json places = Json::array();
        for (const auto& place : plan.lock->places)
        {
            places.push_back({{"kind", place.kind}, {"x", place.x}, {"y", place.y}});
        }
        lock = {{"widgets", widgetsJson(plan.lock->widgets)},
                {"places", std::move(places)},
                {"side", std::string(domain::toString(plan.lock->side))},
                {"picture", utf16To8Lossy(plan.lock->picture.native())},
                {"source", plan.lock->source},
                {"turn", plan.lock->turn}};
    }
    Json pet;
    if (plan.pet)
    {
        pet = {{"kind", plan.pet->kind},
               {"coat", plan.pet->coat},
               {"color", colorJson(plan.pet->color)},
               {"size", domain::toString(plan.pet->size)}};
    }
    Json island;
    if (plan.island)
    {
        island = {{"monitor", plan.island->monitor.toString()},
                  {"shape", std::string(domain::toString(plan.island->shape))},
                  {"shows", plan.island->shows},
                  {"tint", colorJson(plan.island->tint)},
                  {"foreground", colorJson(plan.island->foreground)},
                  {"accent", colorJson(plan.island->accent)}};
    }
    Json palette = Json::array();
    for (const auto& entry : plan.palette)
    {
        palette.push_back({{"name", entry.name}, {"color", entry.color.toHex()}});
    }
    return json::dumpPretty({{"version", kPlanVersion},
                             {"rice", plan.riceName},
                             {"riceFolder", utf16To8Lossy(plan.riceFolder.native())},
                             {"riceStamp", plan.riceStamp},
                             {"barsOff", plan.barsOff},
                             {"widgets", widgetsJson(plan.widgets)},
                             {"pet", std::move(pet)},
                             {"island", std::move(island)},
                             {"lock", std::move(lock)},
                             {"buddy", plan.buddy ? buddyToJson(*plan.buddy) : Json(nullptr)},
                             {"panels", {{"ours", plan.ourPanels}}},
                             {"update", plan.update ? noticeToJson(*plan.update) : Json(nullptr)},
                             {"palette", std::move(palette)},
                             {"off", plan.off},
                             {"ownFiles", plan.ownFiles},
                             {"sources",
                              {{"bars", plan.sources.bars},
                               {"widgets", plan.sources.widgets},
                               {"pet", plan.sources.pet},
                               {"island", plan.sources.island}}},
                             {"start",
                              {{"ours", plan.start.ours},
                               {"winKey", plan.start.winKey},
                               {"pinned", plan.start.pinned},
                               {"language", plan.start.language},
                               {"button", domain::toString(plan.start.button)}}},
                             {"bars", std::move(bars)},
                             {"plugins", std::move(plugins)},
                             {"appIcons", std::move(appIcons)}});
}

namespace
{

// What is not as it should be is left out: nothing of a look depends on it.
StudyNow studyFrom(const Json& read)
{
    StudyNow study;
    const std::string phase = json::stringOr(read, "phase", "idle");
    study.phase = phase == "focus" || phase == "rest" || phase == "long-rest" ? phase : "idle";
    study.held = json::boolOr(read, "held", false);
    study.waits = json::boolOr(read, "waits", false);
    study.ends = json::intOr(read, "ends", 0);
    study.left = json::intOr(read, "left", 0);
    study.whole = std::clamp<std::int64_t>(json::intOr(read, "whole", 0), 0, 86'400);
    study.round = static_cast<int>(std::clamp<std::int64_t>(json::intOr(read, "round", 0), 0, 12));
    study.rounds = static_cast<int>(std::clamp<std::int64_t>(json::intOr(read, "rounds", 4), 1, 12));
    study.subject = json::stringOr(read, "subject", "");
    study.today = json::intOr(read, "today", 0);
    study.all = std::max<std::int64_t>(0, json::intOr(read, "all", 0));
    study.since = json::intOr(read, "since", 0);
    study.goal = json::intOr(read, "goal", 0);
    study.streak = static_cast<int>(std::clamp<std::int64_t>(json::intOr(read, "streak", 0), 0, 100'000));
    const Json week = json::memberOr(read, "week", Json::array());
    for (std::size_t i = 0; week.is_array() && i < week.size() && i < study.week.size(); ++i)
    {
        study.week[i] = week[i].is_number_integer() ? week[i].get<std::int64_t>() : 0;
    }
    const Json subjects = json::memberOr(read, "subjects", Json::array());
    for (const Json& one : subjects.is_array() ? subjects : Json::array())
    {
        constexpr std::size_t kMost = 40;
        if (!one.is_object() || study.subjects.size() >= kMost)
        {
            continue;
        }
        const auto color = domain::Color::parse(json::stringOr(one, "color", ""));
        study.subjects.push_back(
            {json::stringOr(one, "id", ""), json::stringOr(one, "name", ""), color ? *color : domain::Color{}});
    }
    return study;
}

} // namespace

Result<Plan> planFromJson(std::string_view text)
{
    auto parsed = json::parse(text, {.maxBytes = limits::kManifestMaxBytes});
    if (!parsed)
    {
        return std::unexpected(std::move(parsed.error()).withContext("bar plan"));
    }
    const Json& root = *parsed;
    if (!root.is_object() || json::intOr(root, "version", 0) != kPlanVersion)
    {
        return fail(ErrorCode::Unsupported, std::format("bar plan: expected version {}", kPlanVersion));
    }
    const Json bars = json::memberOr(root, "bars", Json());
    if (!bars.is_array() || bars.size() > limits::kRiceMaxBars)
    {
        return fail(ErrorCode::InvalidData, "bar plan: expected a list of at most 16 bars");
    }
    Plan plan;
    plan.riceName = json::stringOr(root, "rice", "");
    plan.ownFiles = json::boolOr(root, "ownFiles", false);
    const Json start = json::memberOr(root, "start", Json::object());
    plan.start.ours = json::boolOr(start, "ours", false);
    plan.start.winKey = json::boolOr(start, "winKey", false);
    plan.start.language = json::stringOr(start, "language", "en") == "pt-BR" ? "pt-BR" : "en";
    plan.start.button =
        domain::startButtonFromName(json::stringOr(start, "button", "")).value_or(plan.start.button);
    plan.ourPanels = json::boolOr(json::memberOr(root, "panels", Json::object()), "ours", true);
    const Json pinned = json::memberOr(start, "pinned", Json::array());
    if (!pinned.is_array() || pinned.size() > limits::kStartMaxPinned)
    {
        return fail(ErrorCode::InvalidData, "bar plan: start: expected a short list of pinned apps");
    }
    for (const auto& id : pinned)
    {
        if (!id.is_string() || id.get<std::string>().empty() || id.get<std::string>().size() > 256)
        {
            return fail(ErrorCode::InvalidData, "bar plan: start: invalid pinned app");
        }
        plan.start.pinned.push_back(id.get<std::string>());
    }
    plan.barsOff = json::boolOr(root, "barsOff", false);
    if (const Json off = json::memberOr(root, "off", Json::array()); off.is_array())
    {
        for (const auto& part : off)
        {
            if (part.is_string() &&
                std::ranges::find(planParts(), part.get<std::string>()) != planParts().end())
            {
                plan.off.push_back(part.get<std::string>());
            }
        }
    }
    const Json sources = json::memberOr(root, "sources", Json::object());
    plan.sources = {json::stringOr(sources, "bars", ""), json::stringOr(sources, "widgets", ""),
                    json::stringOr(sources, "pet", ""), json::stringOr(sources, "island", "")};
    plan.riceStamp = json::stringOr(root, "riceStamp", "");
    if (auto folder = utf8To16(json::stringOr(root, "riceFolder", "")); folder && !folder->empty())
    {
        plan.riceFolder = std::filesystem::path(std::move(*folder));
        if (!plan.riceFolder.is_absolute())
        {
            return fail(ErrorCode::InvalidData, "bar plan: riceFolder must be absolute");
        }
    }
    PlanReader reader;
    const Json widgets = json::memberOr(root, "widgets", Json::array());
    if (!widgets.is_array() || widgets.size() > limits::kRiceMaxWidgets)
    {
        return fail(ErrorCode::InvalidData, "bar plan: widgets: expected a short list");
    }
    for (std::size_t i = 0; i < widgets.size(); ++i)
    {
        auto widget = reader.widget(widgets[i], std::format("widgets[{}]", i));
        if (!widget)
        {
            return std::unexpected(std::move(widget.error()));
        }
        plan.widgets.push_back(std::move(*widget));
    }
    if (const Json pet = json::memberOr(root, "pet", Json()); pet.is_object())
    {
        auto read = reader.pet(pet);
        if (!read)
        {
            return std::unexpected(std::move(read.error()));
        }
        plan.pet = std::move(*read);
    }
    if (const Json island = json::memberOr(root, "island", Json()); island.is_object())
    {
        auto read = reader.island(island);
        if (!read)
        {
            return std::unexpected(std::move(read.error()));
        }
        plan.island = std::move(*read);
    }
    if (const Json update = json::memberOr(root, "update", Json()); update.is_object())
    {
        // (A version and nothing else: it goes in an address.)
        if (auto version = domain::SemVer::parse(json::stringOr(update, "version", "")))
        {
            plan.update = UpdateNotice{version->toString(), json::boolOr(update, "arrived", false),
                                       json::boolOr(update, "itself", false)};
        }
    }
    if (const Json study = json::memberOr(root, "study", Json()); study.is_object())
    {
        plan.study = studyFrom(study);
    }
    if (const Json buddy = json::memberOr(root, "buddy", Json()); buddy.is_object())
    {
        domain::BuddySettings read;
        read.kind = json::stringOr(buddy, "kind", "");
        read.coat = json::stringOr(buddy, "coat", "");
        read.model = json::stringOr(buddy, "model", "");
        read.turn = static_cast<int>(std::clamp<std::int64_t>(json::intOr(buddy, "turn", 0), 0, 3));
        read.grown = static_cast<int>(std::clamp<std::int64_t>(json::intOr(buddy, "grown", 100), 50, 160));
        read.high = static_cast<int>(std::clamp<std::int64_t>(json::intOr(buddy, "high", 0), 0, 40));
        if (read.kind == domain::kOwnBuddy && !domain::isModelName(read.model))
        {
            read.kind.clear();
        }
        read.size = domain::deskSizeFromName(json::stringOr(buddy, "size", "")).value_or(read.size);
        read.volume =
            static_cast<int>(std::clamp<std::int64_t>(json::intOr(buddy, "volume", read.volume), 0, 100));
        read.scarf = json::boolOr(buddy, "scarf", true);
        read.pointer = json::boolOr(buddy, "pointer", true);
        if (std::ranges::find(domain::buddyKinds(), read.kind) != domain::buddyKinds().end())
        {
            plan.buddy = std::move(read);
        }
    }
    if (const Json lock = json::memberOr(root, "lock", Json()); lock.is_object())
    {
        auto read = reader.lock(lock);
        if (!read)
        {
            return std::unexpected(std::move(read.error()));
        }
        plan.lock = std::move(*read);
    }
    const Json palette = json::memberOr(root, "palette", Json::array());
    if (!palette.is_array() || palette.size() > limits::kPaletteMaxColors + 1)
    {
        return fail(ErrorCode::InvalidData, "bar plan: palette: expected a short list");
    }
    for (const auto& entry : palette)
    {
        auto color = domain::Color::parse(json::stringOr(entry, "color", ""));
        if (!color)
        {
            return fail(ErrorCode::InvalidData, "bar plan: palette: expected colors");
        }
        plan.palette.push_back({json::stringOr(entry, "name", ""), *color});
    }
    for (std::size_t i = 0; i < bars.size(); ++i)
    {
        auto bar = reader.bar(bars[i], std::format("bars[{}]", i));
        if (!bar)
        {
            return std::unexpected(std::move(bar.error()));
        }
        plan.bars.push_back(std::move(*bar));
    }
    const Json plugins = json::memberOr(root, "plugins", Json::array());
    if (!plugins.is_array() || plugins.size() > limits::kRiceMaxPluginRequirements)
    {
        return fail(ErrorCode::InvalidData, "bar plan: plugins: expected a short list");
    }
    for (const auto& entry : plugins)
    {
        PlanPlugin plugin;
        plugin.id = json::stringOr(entry, "id", "");
        auto folder = utf8To16(json::stringOr(entry, "folder", ""));
        if (!domain::isValidPackageId(plugin.id) || !folder || folder->empty())
        {
            return fail(ErrorCode::InvalidData, "bar plan: plugins: invalid entry");
        }
        plugin.folder = std::filesystem::path(std::move(*folder));
        plugin.dev = json::boolOr(entry, "dev", false);
        plugin.stamp = json::stringOr(entry, "stamp", "");
        if (!plugin.folder.is_absolute())
        {
            return fail(ErrorCode::InvalidData, "bar plan: plugins: the folder must be absolute");
        }
        plan.plugins.push_back(std::move(plugin));
    }
    const Json appIcons = json::memberOr(root, "appIcons", Json::array());
    if (!appIcons.is_array() || appIcons.size() > limits::kRiceMaxIconApps)
    {
        return fail(ErrorCode::InvalidData, "bar plan: appIcons: expected a short list");
    }
    for (const auto& entry : appIcons)
    {
        PlanAppIcon icon;
        icon.program = json::stringOr(entry, "program", "");
        auto file = utf8To16(json::stringOr(entry, "file", ""));
        if (!domain::isValidProgramName(icon.program) || !file || file->empty())
        {
            return fail(ErrorCode::InvalidData, "bar plan: appIcons: invalid entry");
        }
        icon.file = std::filesystem::path(std::move(*file));
        if (!icon.file.is_absolute() || !domain::hasExtension(utf16To8Lossy(icon.file.native()), {"ico"}))
        {
            return fail(ErrorCode::InvalidData, "bar plan: appIcons: expected an absolute .ico");
        }
        plan.appIcons.push_back(std::move(icon));
    }
    return plan;
}

Json studyToJson(const StudyNow& study)
{
    Json subjects = Json::array();
    for (const StudySubject& one : study.subjects)
    {
        subjects.push_back({{"id", one.id}, {"name", one.name}, {"color", one.color.toHex()}});
    }
    return {{"phase", study.phase},   {"held", study.held},       {"waits", study.waits},
            {"ends", study.ends},     {"left", study.left},       {"whole", study.whole},
            {"round", study.round},   {"rounds", study.rounds},   {"subject", study.subject},
            {"today", study.today},   {"all", study.all},         {"since", study.since},     {"goal", study.goal},
            {"streak", study.streak}, {"week", study.week},       {"subjects", std::move(subjects)}};
}

Json noticeToJson(const UpdateNotice& notice)
{
    return {{"version", notice.version}, {"arrived", notice.arrived}, {"itself", notice.itself}};
}

Json buddyToJson(const domain::BuddySettings& buddy)
{
    return {{"kind", buddy.kind},     {"coat", buddy.coat},   {"size", domain::toString(buddy.size)},
            {"volume", buddy.volume}, {"scarf", buddy.scarf}, {"pointer", buddy.pointer},
            {"model", buddy.model},   {"turn", buddy.turn},   {"grown", buddy.grown},
            {"high", buddy.high}};
}

Plan after(const Plan& before, Plan next, const std::filesystem::path& folder)
{
    const std::string from = utf16To8Lossy(folder.native());
    next.riceFolder = folder;
    const auto part = [&](bool has, std::string PlanSources::* source, auto&& keep) {
        if (has)
        {
            next.sources.*source = from;
        }
        else if (!(before.sources.*source).empty() && before.sources.*source != from)
        {
            next.sources.*source = before.sources.*source;
            keep();
        }
        else
        {
            (next.sources.*source).clear();
        }
    };
    part(!next.bars.empty(), &PlanSources::bars, [&] {
        next.bars = before.bars;
        next.plugins = before.plugins;
        next.appIcons = before.appIcons;
        next.start = before.start;
    });
    const auto none = [&](std::string_view name) {
        return std::ranges::find(next.none, name) != next.none.end();
    };
    part(!next.widgets.empty() || none("widgets"), &PlanSources::widgets,
         [&] { next.widgets = before.widgets; });
    part(next.pet.has_value() || none("pet"), &PlanSources::pet, [&] { next.pet = before.pet; });
    part(next.island.has_value() || none("island"), &PlanSources::island,
         [&] { next.island = before.island; });
    next.barsOff = before.barsOff;
    next.off = before.off;
    next.lock = before.lock;
    next.buddy = before.buddy;
    next.update = before.update;
    return next;
}

std::span<const std::string_view> planParts() noexcept
{
    static constexpr auto kParts =
        std::to_array<std::string_view>({"bar", "widgets", "pet", "island"});
    return kParts;
}

bool Plan::isOff(std::string_view part) const noexcept
{
    return std::ranges::find(off, part) != off.end();
}

bool isEmpty(const Plan& plan) noexcept
{
    return (plan.bars.empty() || plan.barsOff || plan.isOff("bar")) &&
           (plan.widgets.empty() || plan.isOff("widgets")) && (!plan.pet || plan.isOff("pet")) &&
           (!plan.island || plan.isOff("island")) && !plan.lock && !plan.buddy && !plan.update;
}

bool hasLook(const Plan& plan) noexcept
{
    return !plan.bars.empty() || !plan.widgets.empty() || plan.pet || plan.island || plan.lock;
}

bool hidesNativeTaskbar(const Plan& plan) noexcept
{
    return !plan.barsOff && !plan.isOff("bar") &&
           std::ranges::any_of(plan.bars, [](const domain::BarConfig& bar) { return bar.hideNativeTaskbar; });
}

} // namespace rmw::bar
