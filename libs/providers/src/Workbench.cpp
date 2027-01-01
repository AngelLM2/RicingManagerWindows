#include "rmw/providers/Workbench.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <wil/resource.h>

#include <objbase.h>

#include <exception>

namespace rmw::providers
{

void startWorker(std::string what, std::function<void()> run)
{
    // Detached: a call that hangs must not hold who asked for it when that one goes away.
    std::thread([what = std::move(what), run = std::move(run)]() mutable {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
        {
            return;
        }
        const auto leave = wil::scope_exit([] { CoUninitialize(); });
        try
        {
            run();
        }
        catch (const std::exception& e)
        {
            log::warn("{}: {}", what, e.what());
        }
        catch (...)
        {
            log::warn("{}: it stopped", what);
        }
        run = {}; // what it holds goes before COM does
    }).detach();
}

} // namespace rmw::providers
