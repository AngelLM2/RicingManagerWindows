#pragma once

#include "rmw/domain/Rice.hpp"

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string_view>

namespace rmw::barapp
{

// Changes made on the screen go into the rice's own file: read again, changed, written whole (as the settings
// window does). One after another, on a thread of its own; the core sees the file change and tells everyone.
// `how` runs on that thread: it holds nothing of the screen's.
void editRice(std::filesystem::path folder, std::function<void(domain::Rice&)> how);

// Whether a plan made from the text `stamp` marks (bar::Plan::riceStamp) of the rice in `folder` is from
// before the last change made here: the screen is ahead of it, and another one is on its way.
[[nodiscard]] bool olderThanEdits(const std::filesystem::path& folder, std::string_view stamp);
// In how long to look at such a plan again, if none newer comes.
[[nodiscard]] std::chrono::milliseconds editsSettleIn();

// Every change asked for is on the disk (before the process leaves). Waits a little.
void finishRiceEdits();

// The bar `raw`, as its file writes it, made to hold by itself what `shown` (its style and skin applied) puts
// in its three zones: what is on the screen is what is changed.
void ownZones(domain::BarConfig& raw, const domain::BarConfig& shown);

} // namespace rmw::barapp
