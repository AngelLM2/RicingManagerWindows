#include "AskCore.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/platform/Pipe.hpp"

#include <windows.h>

#include <format>
#include <string>

namespace rmw::barapp
{

bool askCore(const std::filesystem::path& dataDirectory, std::wstring_view words)
{
    const auto self = platform::currentExecutable();
    if (!self)
    {
        return false;
    }
    std::wstring line =
        std::format(LR"("{}" {} --wait --data-dir "{}")", (self->parent_path() / L"rmw.exe").native(), words,
                    dataDirectory.native());
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                       &startup, &process) == FALSE)
    {
        log::warn("bar: rmw.exe does not start ({})", GetLastError());
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

} // namespace rmw::barapp
