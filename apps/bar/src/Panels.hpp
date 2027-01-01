#pragma once

#include "Widgets.hpp"

namespace rmw::barapp
{

// What a widget of the bar opens.
enum class PanelPage : std::uint8_t
{
    Internet,
    Sound,
    Battery,
    Calendar,
};

// The person's choice (settings.toml [panels] ours). Set by BarApp.
void setOurPanels(bool ours) noexcept;
[[nodiscard]] bool ourPanels() noexcept;

// A click on a widget of `bar`. False: Windows' own is wanted, or ours cannot be made.
[[nodiscard]] bool openPanel(PanelPage page, const Instance& bar);
// Before the platform goes.
void shutdownPanels();

} // namespace rmw::barapp
