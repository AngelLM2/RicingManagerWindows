#pragma once

#include "Widgets.hpp"

#include <memory>

namespace rmw::barapp
{

// The "dock" widget (M10): the rice's pinned apps, then every other app with a window open, one
// icon per app (its windows together). A click opens a pinned app that has no window, brings the
// app's last used window forward, or goes to its next one; the middle button opens the app once more, the
// right one its menu (its windows, pin, close). The one in front has its name (labels = false: not), a pinned
// one that is not running is faint. icons = "line": our line icons, not the apps' own.
// `{ id = "dock", pinned = ["Microsoft.WindowsTerminal_8wekyb3d8bbwe!App", ...] }`: the ids
// `rmw apps` lists; only apps the Start menu lists are ever opened.
[[nodiscard]] std::unique_ptr<Provider> makeDockProvider(const bar::Slot& slot, const Instance& instance);

} // namespace rmw::barapp
