// rmw-settings.exe — the settings and gallery of Ricing Manager (docs/04 M7):
//   rmw-settings [--data-dir <folder>]
// One window, one instance: starting it again brings the window to the front. A client of
// rmw-core (started when needed); closing the window ends the process and frees all it held.

#include "SettingsApp.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/platform/Process.hpp"
#include "rmw/platform/ProcessHardening.hpp"

#include <windows.h>

#include <shellapi.h>
#include <wil/com.h>
#include <wil/resource.h>

#include <objbase.h>

#include <array>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <thread>

namespace
{

using namespace rmw;

constexpr const wchar_t* kInstanceMutex = L"Local\\RicingManagerWindows.Settings";
constexpr const wchar_t* kShowEvent = L"Local\\RicingManagerWindows.Settings.Show";

void startFileLog(const std::filesystem::path& dataDirectory)
{
    log::RotatingFileOptions options;
    options.path = dataDirectory / L"logs" / L"settings.log";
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

// What follows `name` on the command line; "" when it is not there.
std::wstring argumentAfter(const wchar_t* commandLine, std::wstring_view name)
{
    int count = 0;
    const std::unique_ptr<LPWSTR, decltype(&LocalFree)> args(CommandLineToArgvW(commandLine, &count),
                                                             &LocalFree);
    for (int i = 0; args && i + 1 < count; ++i)
    {
        if (std::wstring_view(args.get()[i]) == name)
        {
            return args.get()[i + 1];
        }
    }
    return {};
}

// The page the window that is already open is asked for (--page of a second start): a few bytes both see.
constexpr const wchar_t* kPageMemory = L"Local\\RicingManagerWindows.Settings.Page";
constexpr std::size_t kPageBytes = 160; // "plugins:" and the id of one, too

void askForPage(std::wstring_view page)
{
    const wil::unique_handle memory(OpenFileMappingW(FILE_MAP_WRITE, FALSE, kPageMemory));
    if (page.empty() || page.size() >= kPageBytes || !memory)
    {
        return;
    }
    if (auto* const view = static_cast<char*>(MapViewOfFile(memory.get(), FILE_MAP_WRITE, 0, 0, kPageBytes)))
    {
        for (std::size_t i = 0; i <= page.size(); ++i)
        {
            view[i] = i < page.size() && page[i] < 128 ? static_cast<char>(page[i]) : '\0';
        }
        UnmapViewOfFile(view);
    }
}

// The page asked for since the last time, once.
std::string askedPage(HANDLE memory)
{
    std::string page;
    auto* const view = memory != nullptr
                           ? static_cast<char*>(MapViewOfFile(memory, FILE_MAP_WRITE, 0, 0, kPageBytes))
                           : nullptr;
    if (view != nullptr)
    {
        for (std::size_t i = 0; i + 1 < kPageBytes && view[i] != '\0'; ++i)
        {
            page.push_back(view[i]);
        }
        view[0] = '\0';
        UnmapViewOfFile(view);
    }
    return page;
}

std::filesystem::path dataDirectoryFrom(const wchar_t* commandLine)
{
    if (const std::wstring given = argumentAfter(commandLine, L"--data-dir"); !given.empty())
    {
        std::error_code ec;
        return std::filesystem::absolute(given, ec);
    }
    auto standard = platform::defaultDataDirectory();
    return standard ? *standard : std::filesystem::path();
}

// How long a closed window waits for the worker's task (a call the core takes minutes over, a large
// copy) before the process leaves without it.
constexpr std::chrono::seconds kWorkerPatience{3};

int run(HANDLE showEvent, HANDLE closeEvent, wil::unique_mutex_nothrow& instance)
{
    const auto dataDirectory = dataDirectoryFrom(GetCommandLineW());
    if (dataDirectory.empty())
    {
        return 1;
    }
    startFileLog(dataDirectory);
    // ADR-0007: the software renderer, chosen here (Slint's default renders on the GPU and costs
    // ~16 times the memory).
    SetEnvironmentVariableW(L"SLINT_BACKEND", L"winit-software");
    // File dialogs and the shell's thumbnails want a single-threaded apartment.
    const auto com = wil::CoInitializeEx_failfast(COINIT_APARTMENTTHREADED);

    settingsapp::SettingsApp app(dataDirectory);
    const wil::unique_handle page(
        CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, kPageBytes, kPageMemory));
    if (const std::wstring wanted = argumentAfter(GetCommandLineW(), L"--page"); !wanted.empty())
    {
        slint::invoke_from_event_loop([&app, name = utf16To8Lossy(wanted)] { app.openPage(name); });
    }
    std::jthread watcher;
    if (showEvent != nullptr && closeEvent != nullptr)
    {
        watcher =
            std::jthread([&app, showEvent, closeEvent, memory = page.get()](const std::stop_token& stop) {
                const std::array<HANDLE, 2> events = {showEvent, closeEvent};
                while (!stop.stop_requested())
                {
                    const DWORD signaled =
                        WaitForMultipleObjects(static_cast<DWORD>(events.size()), events.data(), FALSE, 250);
                    if (signaled == WAIT_OBJECT_0)
                    {
                        slint::invoke_from_event_loop([&app, name = askedPage(memory)] {
                            app.bringToFront();
                            if (!name.empty())
                            {
                                app.openPage(name);
                            }
                        });
                    }
                    else if (signaled == WAIT_OBJECT_0 + 1 && app.replacingCore())
                    {
                        // The core of another build this window asked to stop (v1.8.0's installer mixed a
                        // v1.7 window with a v1.8 core: every window closed itself at once).
                        log::info("settings: the core this window replaced closed it as it stopped; staying");
                    }
                    else if (signaled == WAIT_OBJECT_0 + 1)
                    {
                        app.closeForExit(); // at once: no call may start the core from here on
                        slint::invoke_from_event_loop([&app] { app.hideForExit(); });
                    }
                }
            });
    }
    log::info("settings: open");
    app.run();
    log::info("settings: closed");
    // The window is gone: starting rmw-settings again opens a new one at once. (v1.7 kept the
    // instance while the worker waited on an import, and a new start brought nothing to the front.)
    if (watcher.joinable())
    {
        watcher.request_stop();
        watcher.join();
    }
    instance.reset();
    if (!app.stop(kWorkerPatience))
    {
        // Its reply would come to no window: what the core was asked, the core finishes by itself.
        log::warn("settings: a task is still running; leaving without it");
    }
    // Nothing is left to save, and the rest of a normal exit can wait forever: the thumbnail thread may
    // be inside the shell (IShellItemImageFactory::GetImage on a video, a network folder) and ~Thumbnails
    // joined it, so a closed window left its process behind. Ended here, within the patience above.
    log::instance().flush();
    TerminateProcess(GetCurrentProcess(), 0);
    return 0;
}

} // namespace

// NOLINTNEXTLINE(misc-use-internal-linkage): process entry point
int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    // One window: started again, it brings the running one to the front and is gone at once (no
    // exit work: it started nothing, and the DLLs' teardown has nothing to do for it).
    wil::unique_mutex_nothrow instance(CreateMutexW(nullptr, FALSE, kInstanceMutex));
    const bool first = instance && GetLastError() != ERROR_ALREADY_EXISTS;
    const wil::unique_event_nothrow show(CreateEventW(nullptr, FALSE, FALSE, kShowEvent));
    const wil::unique_event_nothrow close(CreateEventW(nullptr, FALSE, FALSE, rmw::platform::kSettingsCloseEvent));
    if (!first)
    {
        AllowSetForegroundWindow(ASFW_ANY);
        askForPage(argumentAfter(GetCommandLineW(), L"--page"));
        if (show)
        {
            SetEvent(show.get());
        }
        TerminateProcess(GetCurrentProcess(), 0);
        return 0;
    }
    if (auto hardened = rmw::platform::hardenProcess(); !hardened)
    {
        rmw::log::warn("hardening: {}", hardened.error().toString());
    }
    try
    {
        return run(show.get(), close.get(), instance);
    }
    catch (const std::exception& e)
    {
        rmw::log::error("settings: fatal: {}", e.what());
    }
    catch (...)
    {
        rmw::log::error("settings: fatal: unknown exception");
    }
    return 1;
}
