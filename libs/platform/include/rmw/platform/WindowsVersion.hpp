#pragma once

#include <cstdint>

namespace rmw::platform
{

// 19045 on Windows 10 22H2, 26200 on Windows 11 25H2; 0 when Windows does not say.
[[nodiscard]] std::uint32_t windowsBuild() noexcept;

// Windows 11 draws round corners, colored borders, Mica and centered taskbars; Windows 10 (and Server 2022,
// its sibling) does not. RMW_TEST_WINDOWS_10=1 in the environment says no: the tests walk Windows 10's paths
// on any Windows.
[[nodiscard]] bool isWindows11() noexcept;

} // namespace rmw::platform
