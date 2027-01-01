#pragma once

#include "ControlPanel.hpp"

#include <optional>

namespace rmw::barapp
{

// Made-up networks, radios, light and battery, for the pictures and the tests on machines that have none.
// Only when whoever started the bar wrote RMW_TEST_PANELS=laptop (or "denied", "off") in its environment:
// nothing in the app, a rice or the settings does.
[[nodiscard]] std::optional<ControlPanel::Ports> samplePorts();

} // namespace rmw::barapp
