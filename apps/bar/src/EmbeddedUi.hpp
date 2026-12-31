#pragma once

#include <span>
#include <string_view>

// The bar's look, inside the program (cmake/RmwEmbed.cmake writes the .cpp from apps/bar/ui). The widgets
// themselves are builtinSources() (WidgetKinds.hpp). Each source below is whole: with the pieces it is drawn
// with before it, ready for Slint's interpreter, which gives back its last component.
namespace rmw::barapp
{

// apps/bar/ui/<name>.slint after base.slint: "popup", "tip", "start". "" for an unknown one.
[[nodiscard]] std::string_view uiSource(std::string_view name);

// The tray's panel (apps/bar/ui/tray-panel.slint), after the widgets, whose buttons it uses.
[[nodiscard]] std::string_view trayPanelSource();

// The Start menu (apps/bar/ui/start.slint); the tests draw it without a window.
[[nodiscard]] std::string_view startMenuSource();

// Onest (OFL), the font of the bar and of the settings window.
[[nodiscard]] std::span<const unsigned char> barFont() noexcept;

} // namespace rmw::barapp
