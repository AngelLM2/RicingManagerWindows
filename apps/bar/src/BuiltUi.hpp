#pragma once

#include "rmw/bar/Source.hpp"
#include "rmw/domain/Rice.hpp"

#include <slint-interpreter.h>

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace rmw::barapp
{

// One of our own screens (the bar, a widget of the desktop, the island, a menu), made into code when rmw-bar
// is built (cmake/RmwScreens.cmake) and spoken to by the names its .slint gives. Slint's interpreter, which
// never gives back what it compiled, is left for the bars that have a plugin's widget: they come as one of
// these too.
class BuiltUi
{
public:
    using Value = slint::interpreter::Value;
    using Rows = std::shared_ptr<slint::Model<Value>>;
    using Callback = std::function<Value(std::span<const Value>)>;

    BuiltUi() = default;
    virtual ~BuiltUi() = default;
    BuiltUi(const BuiltUi&) = delete;
    BuiltUi& operator=(const BuiltUi&) = delete;
    BuiltUi(BuiltUi&&) = delete;
    BuiltUi& operator=(BuiltUi&&) = delete;

    [[nodiscard]] virtual bool has(std::string_view name) const = 0;
    // False when it has nothing by that name (the log says so).
    // A list inside of a Value is taken as it is now.
    virtual bool set_property(std::string_view name, const Value& value) const = 0;
    // ... and this one is followed: what changes in `rows` changes on the screen.
    virtual bool set_rows(std::string_view name, const Rows& rows) const = 0;
    [[nodiscard]] virtual std::optional<Value> get_property(std::string_view name) const = 0;
    virtual bool set_callback(std::string_view name, Callback callback) const = 0;
    virtual bool invoke(std::string_view name) const = 0;
    // What comes to it from now on grows in (RmwMotion in base.slint).
    virtual void settle() {}
    virtual void show() = 0;
    virtual void hide() = 0;
    [[nodiscard]] virtual slint::Window& window() const = 0;
};
using Ui = std::shared_ptr<BuiltUi>;

// By the name of its file: "desk", "island", "popup"... Null for one there is not.
[[nodiscard]] Ui makeUi(std::string_view name);
// The bar with these widgets, all of them ours; each one's properties begin with its slot's prefix
// ("w3-text"), and "w3-at" and "w3-long" say where it is, a moment after it moved.
[[nodiscard]] Ui makeBarUi(const domain::BarConfig& bar, std::span<const bar::Slot> slots);
// A bar Slint's interpreter made.
[[nodiscard]] Ui interpretedUi(slint::ComponentHandle<slint::interpreter::ComponentInstance> instance);

} // namespace rmw::barapp
