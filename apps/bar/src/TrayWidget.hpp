#pragma once

#include "Widgets.hpp"

#include <memory>

namespace rmw::barapp
{

// The "tray" widget: the system tray's icons (TrayHost). Settings:
//   show = "panel" (default): a chevron that opens a panel with the apps in the background
//        = "promoted": the icons Windows shows on its taskbar ("Other system tray icons" in Settings) in the
//          bar, the others in the panel
//        = "all": every icon in the bar.
[[nodiscard]] std::unique_ptr<Provider> makeTrayProvider(const bar::Slot& slot, const Instance& instance);

} // namespace rmw::barapp
