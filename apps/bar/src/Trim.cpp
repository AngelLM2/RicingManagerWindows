#include "Trim.hpp"

#include "rmw/base/Log.hpp"

#include <windows.h>

#include <psapi.h>

namespace rmw::barapp
{

void giveBackMemory() noexcept
{
    HEAP_OPTIMIZE_RESOURCES_INFORMATION all{};
    all.Version = HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION;
    HeapSetInformation(nullptr, HeapOptimizeResources, &all, sizeof(all));
    HeapCompact(GetProcessHeap(), 0);
}

void logMemory(std::string_view step) noexcept
{
    PROCESS_MEMORY_COUNTERS_EX now{};
    now.cb = sizeof(now);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): how this one is asked for
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&now),
                                sizeof(now)) != FALSE)
    {
        log::info("memory: {} KB after {}", now.PrivateUsage / 1024, step);
    }
}

} // namespace rmw::barapp
