#pragma once

#include <span>
#include <string_view>

// The bar's look, inside the program (cmake/RmwEmbed.cmake writes the .cpp from apps/bar/ui). The widgets
// themselves are builtinSources() (WidgetKinds.hpp).
namespace rmw::barapp
{

// The tray's panel (apps/bar/ui/tray-panel.slint): it goes after builtinSources(), whose pieces it uses.
[[nodiscard]] std::string_view trayPanelSource() noexcept;

// Onest (OFL), the font of the bar and of the settings window.
[[nodiscard]] std::span<const unsigned char> barFont() noexcept;

} // namespace rmw::barapp
