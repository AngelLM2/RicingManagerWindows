#pragma once

#include "rmw/base/Error.hpp"
#include "rmw/domain/Settings.hpp"
#include "rmw/model/Model.hpp"

#include <filesystem>
#include <string_view>

// A companion of the person's own: a .glb in <data>\companion, read (rmw-bar) and looked at before it is taken
// (rmw-settings). The file may be from anywhere.
namespace rmw::barapp
{

[[nodiscard]] std::filesystem::path companionFolder(const std::filesystem::path& dataDirectory);
// Reads and checks it: some tenths of a second for a large one, so never on a window's thread.
[[nodiscard]] Result<model::Model> readModel(const std::filesystem::path& file);
[[nodiscard]] model::Fit fitOf(const domain::BuddySettings& settings) noexcept;

} // namespace rmw::barapp
