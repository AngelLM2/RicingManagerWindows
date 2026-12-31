#include "Trim.hpp"

#include <windows.h>

namespace rmw::barapp
{

void giveBackMemory() noexcept
{
    HEAP_OPTIMIZE_RESOURCES_INFORMATION all{};
    all.Version = HEAP_OPTIMIZE_RESOURCES_CURRENT_VERSION;
    HeapSetInformation(nullptr, HeapOptimizeResources, &all, sizeof(all));
    HeapCompact(GetProcessHeap(), 0);
}

} // namespace rmw::barapp
