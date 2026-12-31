#pragma once

#include "rmw/domain/Color.hpp"
#include "rmw/providers/Windows.hpp"

#include <slint-platform.h>

#include <memory>
#include <string_view>

namespace rmw::barapp
{

// One of our line icons (apps/bar/ui/icons) as pixels, `side` across, in that color: for what is drawn
// without Slint (a widget in the hand).
[[nodiscard]] providers::IconPixels lineIconPixels(std::string_view icon, int side,
                                                   const domain::Color& color);

// While it draws one, the window Slint asks for is no window at all.
[[nodiscard]] bool offscreenWantsWindow() noexcept;
[[nodiscard]] std::unique_ptr<slint::platform::WindowAdapter> makeOffscreenWindow();

} // namespace rmw::barapp
