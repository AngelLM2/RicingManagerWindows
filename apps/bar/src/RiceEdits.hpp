#pragma once

#include "rmw/domain/Rice.hpp"

#include <filesystem>
#include <functional>

namespace rmw::barapp
{

// Changes made on the screen go into the rice's own file: read again, changed, written whole (as the settings
// window does). One after another, on a thread of its own; the core sees the file change and tells everyone.
// `how` runs on that thread: it holds nothing of the screen's.
void editRice(std::filesystem::path folder, std::function<void(domain::Rice&)> how);

// Every change asked for is on the disk (before the process leaves). Waits a little.
void finishRiceEdits();

// The bar `raw`, as its file writes it, made to hold by itself what `shown` (its style and skin applied) puts in
// its three zones: what is on the screen is what is changed.
void ownZones(domain::BarConfig& raw, const domain::BarConfig& shown);

} // namespace rmw::barapp
