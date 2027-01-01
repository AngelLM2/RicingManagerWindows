#pragma once

#include "rmw/base/Error.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// A picture in a file's bytes, opened by Windows (WIC): PNG or JPEG, from anywhere.
namespace rmw::platform
{

struct OpenedPicture
{
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint32_t> bgra; // not premultiplied, row by row, top first
};
// No larger than `enough` pixels a side (it is made smaller). Any thread; COM has to be up on it.
[[nodiscard]] Result<OpenedPicture> openPicture(std::span<const std::byte> file, std::uint32_t enough);

} // namespace rmw::platform
