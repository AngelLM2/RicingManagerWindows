#pragma once

#include "rmw/providers/Windows.hpp"

#include <string>
#include <string_view>

// How an app looks in the bar (ADR-0028): a line icon of ours for the ones everybody knows, its own icon in
// one color for the rest, so a bar keeps to the rice's colors. No Windows here: the tests run it as it is.
namespace rmw::barapp
{

// The line icon ("term", "web", "files"...) for a program ("chrome.exe") or a Store app (its
// AppUserModelID); "" for one we have none for.
[[nodiscard]] std::string_view lineIconOf(std::string_view program, std::wstring_view identity) noexcept;

// The icon in one color, for Slint to dye: white, and as solid as each point stands out. A picture that
// fills its square (or its circle) gives what is drawn on it; a shape alone keeps its shading.
[[nodiscard]] providers::IconPixels oneColor(const providers::IconPixels& icon);

// A name to read in the bar: "chrome.exe" and "Google Chrome.exe" lose what no person says.
[[nodiscard]] std::string tidyAppName(std::string_view name);

} // namespace rmw::barapp
