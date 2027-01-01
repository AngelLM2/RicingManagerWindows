#pragma once

#include "rmw/base/Error.hpp"
#include "rmw/domain/Value.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// rmw-bar <-> rmw-plugin-host (docs/12 §3: the bar never runs plugin code; it gets values and sends
// clicks). Framed JSON over a pipe the core names (the bar serves it). Every message is checked on
// arrival like any input: the host runs code we did not write.
namespace rmw::bar::bridge
{

inline constexpr int kVersion = 2; // 2: panels

struct Hello
{
    int version = kVersion;
};

struct InstanceInfo
{
    std::string key;    // "<bar>/<slot>": "0/w3"
    std::string plugin; // the plugin id
    domain::Value config;

    friend bool operator==(const InstanceInfo&, const InstanceInfo&) = default;
};

// bar -> host: every plugin widget the bars show now (after each rebuild).
struct Instances
{
    std::vector<InstanceInfo> list;
};

// host -> bar: new values for some properties of one widget.
struct Set
{
    std::string key;
    domain::Value properties; // a table
};

// bar -> host: a widget callback fired, or one of its panel.
struct Event
{
    std::string key;
    std::string callback;
    domain::Value::Array arguments;
    bool panel = false;
};

// host -> bar: the panel of that widget opens with these values, gets new ones, or closes.
// bar -> host: it closed (Close alone).
struct Panel
{
    enum class What : std::uint8_t
    {
        Open,
        Set,
        Close,
    };
    std::string key;
    What what = What::Open;
    domain::Value properties; // a table
};

// host -> bar: something only the bar can do (it got the click, so Windows lets it bring a window
// forward): "window.activate", "window.focus", "window.minimize", "window.close" with
// { id = <window> }; "settings" with { plugin = <id> }: its place in Ricing Manager's window.
struct Action
{
    std::string name;
    domain::Value arguments;
};

// host -> bar: the providers only the bar has ("tray": it owns the tray window) that plugins
// watch now. An empty list stops them.
struct Watch
{
    std::vector<std::string> providers;
};

// bar -> host: a value of a provider the host asked for (Watch), whenever it changes.
struct Provide
{
    std::string name;
    domain::Value value;
};

// The providers a Watch may name.
[[nodiscard]] bool isBarProvider(std::string_view name) noexcept;

using Message = std::variant<Hello, Instances, Set, Event, Panel, Action, Watch, Provide>;

[[nodiscard]] std::string encode(const Message& message);
// The JSON limits apply; unknown kinds and wrong shapes are errors.
[[nodiscard]] Result<Message> decode(std::string_view text);

} // namespace rmw::bar::bridge
