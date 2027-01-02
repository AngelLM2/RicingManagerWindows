#pragma once

#include "BuiltUi.hpp"
#include "WidgetKinds.hpp"

#include "rmw/bar/Source.hpp"
#include "rmw/domain/Settings.hpp"
#include "rmw/providers/Windows.hpp"

#include <slint-interpreter.h>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::barapp
{

using Instance = Ui; // a bar

// Each widget is a .slint component (WidgetKinds.hpp) plus a provider that feeds it; plugins (M4) bring
// their own components and their data comes from the plugin host.

// Feeds one slot of a bar: sets its properties, answers its callbacks, keeps its timers.
class Provider
{
public:
    virtual ~Provider() = default;
    Provider() = default;
    Provider(const Provider&) = delete;
    Provider& operator=(const Provider&) = delete;
    Provider(Provider&&) = delete;
    Provider& operator=(Provider&&) = delete;
};

// What the Start button does first (M11): opens Mira's Start when the rice uses it (true),
// else Windows' opens. Set by BarApp; empty: Windows'.
void setStartOpener(std::function<bool()> opener);

// The words of the bar's own panels: Portuguese or English, the app's choice (the plan's). Set by BarApp.
void setPortuguese(bool on) noexcept;
[[nodiscard]] bool portuguese() noexcept;
// What the Start button shows: the person's choice, for every look that asks for nothing else. Set by BarApp.
void setStartButton(domain::StartButton button) noexcept;
// Whether it is the little one with two eyes: then it is in the island too.
[[nodiscard]] bool characterShown() noexcept;

// Changes a widget's settings where they come from, in the rice's file (a dock's pinned apps): `zone` and
// `index` are its bar::Slot's. Set by BarApp.
using ItemEdit = std::function<void(domain::BarItem&)>;
void setItemEditor(
    std::function<void(const Instance&, std::size_t zone, std::size_t index, ItemEdit)> editor);
void editItem(const Instance& instance, std::size_t zone, std::size_t index, ItemEdit how);
// Gives a widget's setting that value, among the ones it has.
void setSetting(domain::BarItem& item, std::string_view key, domain::Value value);

// nullptr for a widget that needs nothing.
[[nodiscard]] std::unique_ptr<Provider> makeProvider(const bar::Slot& slot, const Instance& instance);

// A widget's settings from the rice (`{ id = "clock", format = "%H:%M" }`), with a fallback when
// absent or of another type.
[[nodiscard]] std::string settingString(const domain::BarItem& item, std::string_view key,
                                        std::string_view fallback);
// The first of `count` apps the bar has no room for, as its "+N" tile says it; `count` when it says none.
[[nodiscard]] std::size_t firstHidden(std::span<const slint::interpreter::Value> arguments, std::size_t count);
[[nodiscard]] bool settingBool(const domain::BarItem& item, std::string_view key, bool fallback);

// Onest, for everything this process draws: the first window Slint gives us takes it for all.
void useBarFont(slint::Window& window);

// Icon pixels (rmw::providers::iconPixels) as a Slint image; empty pixels give an empty image.
[[nodiscard]] slint::Image imageFromPixels(const providers::IconPixels& pixels);

// Brings `model` to `rows`, row by row; `keys` names its rows now and becomes `next` (the rows' names, in the
// order of `rows`). A row that stays keeps its item, and with it a hover or an animation going on, and
// gets the new data; one that comes is inserted where it goes (and grows in, v1.8); one that goes is
// removed. Replacing the whole model made every button pop up again at every title change. When those that
// stay changed order, each row gets what is there now.
template <typename Key>
void syncRows(slint::VectorModel<slint::interpreter::Value>& model, std::vector<Key>& keys,
              std::vector<Key> next, const std::vector<slint::interpreter::Value>& rows)
{
    for (std::size_t i = keys.size(); i-- > 0;)
    {
        if (std::ranges::find(next, keys[i]) == next.end())
        {
            model.erase(i);
            keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(i));
        }
    }
    std::vector<Key> staying;
    for (const Key& key : next)
    {
        if (std::ranges::find(keys, key) != keys.end())
        {
            staying.push_back(key);
        }
    }
    keys = std::move(staying);
    for (std::size_t j = 0; j < next.size() && j < rows.size(); ++j)
    {
        if (j < keys.size() && keys[j] == next[j])
        {
            model.set_row_data(j, rows[j]);
        }
        else
        {
            model.insert(j, rows[j]);
            keys.insert(keys.begin() + static_cast<std::ptrdiff_t>(j), next[j]);
        }
    }
}

// "%H:%M" with a safe, small set of conversions (a rice is untrusted: no strftime, whose invalid
// conversions end the process): %H %I %M %S %p %d %m %y %Y, and the user's language for %a %A
// %b %B. Anything else is kept as written.
[[nodiscard]] std::string formatClock(std::string_view format);

} // namespace rmw::barapp
