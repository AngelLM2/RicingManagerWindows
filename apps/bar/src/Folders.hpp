#pragma once

#include <filesystem>
#include <string>
#include <string_view>

// Who opens the folders the bar, the dock and our Start are asked for: Windows' Explorer, or rmw-files when
// the person chose it (settings.toml [files] use_ours).
namespace rmw::barapp::folders
{

// With each plan; `dataDirectory`: the one this bar belongs to. Any thread may ask after.
void choose(bool ours, const std::filesystem::path& dataDirectory);
[[nodiscard]] bool ours() noexcept;

// A folder, or any file (`who`: for the log); a file always opens as Windows opens it. "": the start page.
void open(const std::wstring& path, std::string who);
// An app of Start or the dock: Windows' Explorer by its name is a folder's window too.
void launch(std::string id, std::string who);

} // namespace rmw::barapp::folders
