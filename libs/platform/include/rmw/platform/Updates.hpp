#pragma once

#include "rmw/base/Error.hpp"
#include "rmw/platform/Process.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

// What Windows has to do with a new version of the app (ADR-0031): bringing it, starting its setup, and
// whether this is a good moment.
namespace rmw::platform
{

struct HttpTarget
{
    bool secure = true;
    std::wstring host;
    std::uint16_t port = 443;
    std::wstring path;
};
// Asked of the first address and of each one a redirect points to: where it leads, or nothing when we do not
// go there.
using HttpGate = std::function<std::optional<HttpTarget>(std::string_view url)>;

// A small text (more than `maxBytes` is an error).
[[nodiscard]] Result<std::string> httpRead(std::string_view url, const HttpGate& gate, std::size_t maxBytes);
// Into `target`, a new file, removed when anything fails. Returns its SHA-256.
[[nodiscard]] Result<std::string> httpDownload(std::string_view url, const HttpGate& gate,
                                               const std::filesystem::path& target, std::uint64_t maxBytes);

[[nodiscard]] Result<std::string> sha256OfFile(const std::filesystem::path& file, std::uint64_t maxBytes);
// Starts `file` when its SHA-256 is this one (InvalidData otherwise). Nobody can write to it between the look
// and the start. It outlives us.
[[nodiscard]] Result<ChildProcess> startVerified(const std::filesystem::path& file,
                                                 std::string_view sha256Hex, std::uint64_t maxBytes,
                                                 const std::wstring& arguments);

// Windows says the connection is paid by what it carries (or it does not say: false).
[[nodiscard]] bool meteredConnection() noexcept;

struct PersonState
{
    std::chrono::seconds idle{0}; // since the last key or movement of the mouse
    bool fullScreen = false;      // a game, a film, a presentation
    bool lowBattery = false;      // on battery, and not much of it
};
[[nodiscard]] PersonState personState() noexcept;

} // namespace rmw::platform
