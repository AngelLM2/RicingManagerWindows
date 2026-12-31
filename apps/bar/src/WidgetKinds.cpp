#include "WidgetKinds.hpp"

#include <array>

// The widgets of apps/bar/ui/widgets.slint: what a rice calls them, and what each one takes. No Windows
// here: tools/preview/BarPreview.cpp draws a bar with this table too.
namespace rmw::barapp
{
namespace
{

constexpr std::array<bar::WidgetProperty, 3> kClockProperties = {
    {{"text", "string"}, {"date", "string"}, {"parts", "[string]"}}};
constexpr std::array<bar::WidgetProperty, 4> kWindowsProperties = {
    {{"windows", "[RmwWindowItem]"}, {"current", "int"}, {"labels", "bool"}, {"filled", "bool"}}};
constexpr std::array<bar::WidgetProperty, 6> kStatusProperties = {{{"text", "string"},
                                                                   {"line", "string"},
                                                                   {"show-text", "bool"},
                                                                   {"shown", "bool"},
                                                                   {"level", "float"},
                                                                   {"charging", "bool"}}};
constexpr std::array<bar::WidgetProperty, 1> kDesktopsProperties = {{{"desktops", "[RmwDesktopItem]"}}};
constexpr std::array<bar::WidgetProperty, 1> kStartProperties = {{{"icon", "string"}}};
constexpr std::array<std::string_view, 1> kClicked = {"clicked"};
constexpr std::array<std::string_view, 2> kClockCallbacks = {"clicked", "hover(bool)"};
constexpr std::array<std::string_view, 3> kStatusCallbacks = {"clicked", "scrolled(int)", "hover(bool)"};
constexpr std::array<std::string_view, 4> kWindowsCallbacks = {"activate(int)", "hover(int, bool)",
                                                               "context(int)", "middle(int)"};
constexpr std::array<std::string_view, 1> kSelect = {"select(int)"};
constexpr std::array<bar::WidgetProperty, 6> kMediaProperties = {{{"title", "string"},
                                                                  {"cover", "image"},
                                                                  {"has-cover", "bool"},
                                                                  {"progress", "float"},
                                                                  {"playing", "bool"},
                                                                  {"shown", "bool"}}};
constexpr std::array<std::string_view, 4> kMediaCallbacks = {"toggle", "next", "previous", "hover(bool)"};
constexpr std::array<bar::WidgetProperty, 4> kTrayProperties = {
    {{"icons", "[RmwTrayItem]"}, {"hidden-count", "int"}, {"expanded", "bool"}, {"arrow", "string"}}};
constexpr std::array<std::string_view, 2> kTrayCallbacks = {"act(int, int)", "toggle"};
constexpr std::array<bar::WidgetProperty, 5> kDockProperties = {
    {{"apps", "[RmwDockItem]"}, {"current", "int"}, {"labels", "bool"}, {"filled", "bool"}, {"pins", "int"}}};
constexpr std::array<std::string_view, 5> kDockCallbacks = {"open(int)", "hover(int, bool)", "context(int)",
                                                            "middle(int)", "carried(int, int)"};
constexpr std::array<bar::WidgetProperty, 6> kTextProperties = {{{"text", "string"},
                                                                 {"glyph", "string"},
                                                                 {"glyph-font", "string"},
                                                                 {"tint", "color"},
                                                                 {"tinted", "bool"},
                                                                 {"clickable", "bool"}}};

// A built-in widget: it takes everything the bar hands out.
constexpr bar::WidgetKind builtin(std::string_view id, std::string_view component,
                                  std::span<const bar::WidgetProperty> properties,
                                  std::span<const std::string_view> callbacks, std::string_view vertical = {})
{
    return {.id = id,
            .component = component,
            .properties = properties,
            .callbacks = callbacks,
            .verticalComponent = vertical,
            .takesForeground = true,
            .takesVertical = true,
            .takesItemRadius = true,
            .takesAccent = true,
            .takesTile = true};
}

constexpr std::array<bar::WidgetKind, 17> kKinds = {
    builtin("tray", "RmwTray", kTrayProperties, kTrayCallbacks, "RmwTrayColumn"),
    builtin("media", "RmwMedia", kMediaProperties, kMediaCallbacks),
    builtin("start", "RmwStart", kStartProperties, kClicked),
    builtin("clock", "RmwClock", kClockProperties, kClockCallbacks),
    builtin("windows", "RmwWindows", kWindowsProperties, kWindowsCallbacks, "RmwWindowsColumn"),
    builtin("cpu", "RmwStatus", kStatusProperties, kStatusCallbacks),
    builtin("memory", "RmwStatus", kStatusProperties, kStatusCallbacks),
    builtin("network", "RmwStatus", kStatusProperties, kStatusCallbacks),
    builtin("battery", "RmwStatus", kStatusProperties, kStatusCallbacks),
    builtin("volume", "RmwStatus", kStatusProperties, kStatusCallbacks),
    builtin("notifications", "RmwBell", {}, kClicked),
    builtin("desktops", "RmwDesktops", kDesktopsProperties, kSelect, "RmwDesktopsColumn"),
    // The tiler's workspaces (M13) look like the desktops.
    builtin("workspaces", "RmwDesktops", kDesktopsProperties, kSelect, "RmwDesktopsColumn"),
    builtin("spacer", "RmwSpacer", {}, {}),
    builtin("separator", "RmwSeparator", {}, {}),
    builtin("text", "RmwText", kTextProperties, kClicked),
    builtin("dock", "RmwDock", kDockProperties, kDockCallbacks, "RmwDockColumn"),
};

} // namespace

std::span<const bar::WidgetKind> builtinKinds() noexcept
{
    return kKinds;
}

} // namespace rmw::barapp
