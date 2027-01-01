#pragma once

#include "Widgets.hpp"

#include "rmw/bar/Edit.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::barapp
{

// The "dock" widget (M10): the rice's pinned apps, then every other app with a window open, one
// icon per app (its windows together). A click opens a pinned app that has no window, brings the
// app's last used window forward, or goes to its next one; the middle button opens the app once more, the
// right one its menu (its windows, pin, close). The one in front has its name (labels = false: not), a pinned
// one that is not running is faint. icons = "line": our line icons, not the apps' own.
// `{ id = "dock", pinned = ["Microsoft.WindowsTerminal_8wekyb3d8bbwe!App", ...] }`: the ids
// `rmw apps` lists; only apps the Start menu lists are ever opened. An icon is carried to either side of any
// other (bar::Shelf); a "*" among the pinned ones is where the other open apps stand. `others = false`: only
// its own apps, and then the bar's other docks leave those to it (an app the person put by itself somewhere
// on the bar).
[[nodiscard]] std::unique_ptr<Provider> makeDockProvider(const bar::Slot& slot, const Instance& instance);

// What the dock at `prefix` shows now: its pinned apps by their ids, in order, how many more there are and
// how many of the pinned ones come before those, and which one is in front (it has its name beside it). For
// the bar's editor, which moves them one by one.
struct DockShows
{
    std::vector<std::string> pinned;
    std::size_t others = 0;
    std::size_t before = 0;
    int current = -1;
};
[[nodiscard]] DockShows dockShows(const Instance& instance, std::string_view prefix);
// The dock at `prefix` has these from now on: what changed in the rice, without a new bar.
void dockWears(const Instance& instance, std::string_view prefix, const bar::DockPins& pins);
// While the bar is edited, the open apps stand together in every dock: there they are one piece.
void docksTogether(bool on);
// An app's name, as its icon in some dock has it; "": not known.
[[nodiscard]] std::string dockAppName(std::string_view id);

} // namespace rmw::barapp
