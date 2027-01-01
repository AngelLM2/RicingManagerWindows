#pragma once

#include "BuiltUi.hpp"
#include "Widgets.hpp"

#include "rmw/bar/Plan.hpp"
#include "rmw/bar/Source.hpp"
#include "rmw/bar/WidgetSource.hpp"
#include "rmw/domain/PluginManifest.hpp"
#include "rmw/providers/Windows.hpp"

#include <slint-interpreter.h>

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::barapp
{

// One plugin's widget, ready to compile into a bar: its manifest's [widget], its .slint checked
// and renamed (rmw::bar::checkWidgetSource), and the kind the generator places.
struct PluginWidget
{
    std::string id;
    std::filesystem::path folder;
    bool dev = false;
    domain::PluginWidget manifest;
    std::optional<domain::PluginWidget> panel; // what it may open (PluginPanel.hpp)
    bar::CheckedWidgetSource checked;
    bar::WidgetKind kind;

    // What `kind` points into.
    std::vector<std::string> types;
    std::vector<bar::WidgetProperty> properties;
    std::vector<std::string> callbackText;
    std::vector<std::string_view> callbacks;
};

// A list a widget shows, followed by it: a row that changes is changed where it is, so that what is under the
// mouse stays there (made again at each update, they dropped every click that was halfway).
struct PluginRows
{
    std::shared_ptr<slint::VectorModel<slint::interpreter::Value>> model;
    std::vector<domain::Value> shown;
};

// What a callback of Slint's was given, for the plugin host.
[[nodiscard]] domain::Value::Array valuesOf(std::span<const slint::interpreter::Value> arguments);
// Whether a value names a picture that is not a file: a window's icon ("window:"), one of the tray ("tray:").
[[nodiscard]] bool namesImage(const domain::Value& value, std::string_view scheme);

// An icon of the tray as it is seen over what `ink` is read on: one that is all white, or all black, and would
// not be, takes that color (Windows' own network, sound and USB, on a light bar). Any other as it is.
[[nodiscard]] providers::IconPixels seenOver(const providers::IconPixels& icon, slint::Color ink);

// The plugin widgets the plan names. Loaded again on every rebuild (a plugin being written shows
// its last saved state). A plugin whose files do not pass the checks is left out, with the reason
// in the log; the bar shows the rest.
class PluginWidgets
{
public:
    void load(const std::vector<bar::PlanPlugin>& plugins);
    // Why the ones that were left out are not there, by plugin (for the window, and the log).
    [[nodiscard]] const std::map<std::string, std::string>& problems() const noexcept { return m_problems; }
    // The panel of `widget`, read and checked as it was.
    [[nodiscard]] static Result<std::unique_ptr<PluginWidget>> panelOf(const PluginWidget& widget);
    // New values on `ui`, whose properties are "<prefix>-<name>". `again`: also the pictures that did not
    // change their names.
    void apply(const BuiltUi& ui, const PluginWidget& widget, std::string_view prefix,
               const domain::Value::Table& values, std::map<std::string, PluginRows, std::less<>>& rows,
               bool again = false);

    [[nodiscard]] const PluginWidget* find(std::string_view id) const;
    [[nodiscard]] const std::vector<std::unique_ptr<PluginWidget>>& all() const noexcept { return m_widgets; }
    // The built-in kinds followed by the plugins'.
    [[nodiscard]] std::vector<bar::WidgetKind> kinds() const;
    // std-widgets imports first, then the built-in sources, then every plugin's.
    [[nodiscard]] std::string sources(std::string_view builtin) const;
    // The same with only `widget` of the plugins: the source to try it alone.
    [[nodiscard]] static std::string sourcesWith(const PluginWidget& widget, std::string_view builtin);
    // Where `id`'s source starts in a generated bar source: the line before its first line (0 when
    // it is not there).
    [[nodiscard]] static std::size_t lineBefore(std::string_view generated, std::string_view id);
    // Leaves a widget out (Slint refused it); pointers to the others stay valid.
    void remove(std::string_view id, std::string why);

    // A property value from the plugin host, as Slint wants it. Images are files of the plugin
    // (checked again here) or "window:<id>" (that window's icon); a bad value is an error.
    [[nodiscard]] Result<slint::interpreter::Value> convert(const PluginWidget& widget,
                                                            const domain::WidgetTypeRef& type,
                                                            const domain::Value& value);

private:
    [[nodiscard]] static Result<std::unique_ptr<PluginWidget>>
    make(const bar::PlanPlugin& plugin, const domain::PluginWidget& declared, std::string prefix);
    [[nodiscard]] Result<slint::interpreter::Value> convertItem(const PluginWidget& widget,
                                                                const domain::WidgetTypeRef& type,
                                                                const domain::Value& value);
    [[nodiscard]] Result<slint::interpreter::Value> convertScalar(const PluginWidget& widget,
                                                                  domain::WidgetType type,
                                                                  const domain::Value& value);
    [[nodiscard]] Result<slint::Image> image(const PluginWidget& widget, std::string_view source);

    std::vector<std::unique_ptr<PluginWidget>> m_widgets;
    std::map<std::string, std::string> m_problems;
    std::map<std::filesystem::path, slint::Image> m_images; // loaded files, by final path
    slint::Color m_ink; // what is read on the bar the values are for: an icon in one tone is drawn in it
};

} // namespace rmw::barapp
