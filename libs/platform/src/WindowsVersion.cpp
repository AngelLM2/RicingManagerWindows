#include "rmw/platform/WindowsVersion.hpp"

#include <windows.h>

#include <array>

namespace rmw::platform
{

std::uint32_t windowsBuild() noexcept
{
    static const std::uint32_t build = [] {
        // GetVersionEx answers what the manifest declares; ntdll says what runs.
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        const auto getVersion =
            ntdll != nullptr
                // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): its contract
                ? reinterpret_cast<RtlGetVersionFn>(GetProcAddress(ntdll, "RtlGetVersion"))
                : nullptr;
        OSVERSIONINFOW info{};
        info.dwOSVersionInfoSize = sizeof(info);
        return getVersion != nullptr && getVersion(&info) == 0
                   ? static_cast<std::uint32_t>(info.dwBuildNumber)
                   : 0U;
    }();
    return build;
}

bool isWindows11() noexcept
{
    static const bool eleven = [] {
        constexpr std::uint32_t kFirstBuild = 22000;
        std::array<wchar_t, 4> value{};
        const bool pretend = GetEnvironmentVariableW(L"RMW_TEST_WINDOWS_10", value.data(),
                                                     static_cast<DWORD>(value.size())) == 1 &&
                             value[0] == L'1';
        return !pretend && windowsBuild() >= kFirstBuild;
    }();
    return eleven;
}

} // namespace rmw::platform
