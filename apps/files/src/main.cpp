// rmw-files.exe — the person's files, in the applied look:
//   rmw-files [--data-dir <folder>] [<folder>]
// One process for all its windows: started again, it asks the running one for another window and is gone.
// With its last window the process ends. It never touches Windows' own Explorer, nor who opens folders.

#include "FilesApp.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Process.hpp"

#include <windows.h>

#include <shellapi.h>
#include <wil/resource.h>

#include <ole2.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace
{

using namespace rmw;

constexpr const wchar_t* kInstanceMutex = L"Local\\RicingManagerWindows.Files";

void startFileLog(const std::filesystem::path& dataDirectory)
{
    log::RotatingFileOptions options;
    options.path = dataDirectory / L"logs" / L"files.log";
    if (auto sink = log::makeRotatingFileSink(std::move(options)))
    {
        log::instance().addSink(std::move(*sink));
    }
    wchar_t* raw = nullptr;
    std::size_t length = 0;
    const errno_t found = _wdupenv_s(&raw, &length, L"USERPROFILE");
    const std::unique_ptr<wchar_t, decltype(&std::free)> profile(raw, &std::free);
    if (found == 0 && profile)
    {
        log::instance().addRedaction(utf16To8Lossy(profile.get()), "%USERPROFILE%");
    }
    log::instance().setLevel(log::Level::Info);
}

struct Asked
{
    std::filesystem::path dataDirectory;
    std::wstring folder; // "": the start page
};

Asked askedFor(const wchar_t* commandLine)
{
    Asked asked;
    int count = 0;
    const std::unique_ptr<LPWSTR, decltype(&LocalFree)> args(CommandLineToArgvW(commandLine, &count),
                                                             &LocalFree);
    for (int i = 1; args && i < count; ++i)
    {
        const std::wstring_view word(args.get()[i]);
        if (word == L"--data-dir" && i + 1 < count)
        {
            std::error_code ec;
            asked.dataDirectory = std::filesystem::absolute(args.get()[++i], ec);
        }
        else if (!word.starts_with(L"--"))
        {
            asked.folder = word;
        }
    }
    if (asked.dataDirectory.empty())
    {
        if (auto standard = platform::defaultDataDirectory())
        {
            asked.dataDirectory = *standard;
        }
    }
    if (!asked.folder.empty() && !files::plainPath(asked.folder))
    {
        // From a console: a folder by its name, from where it is.
        std::error_code ec;
        if (const auto full = std::filesystem::absolute(asked.folder, ec);
            !ec && asked.folder.find(L':') == std::wstring::npos && !asked.folder.starts_with(L"\\\\"))
        {
            asked.folder = full.native();
        }
    }
    asked.folder.resize(std::min(asked.folder.size(), files::kPathMaxChars));
    return asked;
}

// The running one opens the window. False: it did not answer (it was closing).
bool askTheOther(const std::wstring& folder)
{
    for (int i = 0; i < 30; ++i)
    {
        if (HWND window = FindWindowExW(HWND_MESSAGE, nullptr, files::kMessageWindowClass, nullptr))
        {
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            AllowSetForegroundWindow(pid);
            COPYDATASTRUCT data{};
            data.dwData = files::kOpenMessage;
            data.cbData = static_cast<DWORD>(folder.size() * sizeof(wchar_t));
            data.lpData = const_cast<wchar_t*>(
                folder.data()); // NOLINT(cppcoreguidelines-pro-type-const-cast): only read
            DWORD_PTR answer = 0;
            if (SendMessageTimeoutW(window, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data), SMTO_ABORTIFHUNG,
                                    3'000, &answer) != 0 &&
                answer == TRUE)
            {
                return true;
            }
        }
        Sleep(100);
    }
    return false;
}

int run(const Asked& asked, wil::unique_mutex_nothrow& instance)
{
    startFileLog(asked.dataDirectory);
    // ADR-0007: the software renderer, chosen here (Slint's default renders on the GPU and costs ~16 times
    // the memory).
    SetEnvironmentVariableW(L"SLINT_BACKEND", L"winit-software");
    // The clipboard and dragging want OLE, in a single-threaded apartment.
    if (FAILED(OleInitialize(nullptr)))
    {
        log::error("files: no OLE");
        return 1;
    }
    files::FilesApp app(asked.dataDirectory);
    app.open(asked.folder);
    app.run();
    log::info("files: closed");
    instance.reset(); // started from here on, another one opens at once
    // Nothing is left to save, and a shell extension or a disk that does not answer could hold a normal exit
    // forever (as rmw-settings tells).
    log::instance().flush();
    TerminateProcess(GetCurrentProcess(), 0);
    return 0;
}

} // namespace

// NOLINTNEXTLINE(misc-use-internal-linkage): process entry point
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    // DLLs by name come from System32 only. (Not the strict handles of the other programs: what extends the
    // shell, other people's code, is loaded here as in every window that shows files.)
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    try
    {
        const Asked asked = askedFor(GetCommandLineW());
        if (asked.dataDirectory.empty())
        {
            return 1;
        }
        wil::unique_mutex_nothrow instance(CreateMutexW(nullptr, FALSE, kInstanceMutex));
        if (instance && GetLastError() == ERROR_ALREADY_EXISTS && askTheOther(asked.folder))
        {
            TerminateProcess(GetCurrentProcess(), 0);
            return 0;
        }
        return run(asked, instance);
    }
    catch (const std::exception& e)
    {
        rmw::log::error("files: fatal: {}", e.what());
    }
    catch (...)
    {
        rmw::log::error("files: fatal: unknown exception");
    }
    return 1;
}
