#pragma once

#include <filesystem>
#include <string_view>

namespace rmw::barapp
{

// Asks the core for something through the command line (`rmw <words> --wait`), which waits for its turn in
// our place. False when it did not start.
[[nodiscard]] bool askCore(const std::filesystem::path& dataDirectory, std::wstring_view words);

} // namespace rmw::barapp
