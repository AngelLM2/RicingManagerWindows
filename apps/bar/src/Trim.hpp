#pragma once

#include <string_view>

namespace rmw::barapp
{

// What was let go of (the look before, a closed menu) goes back to Windows: the heap keeps its pages
// otherwise, and a bar that had been larger stayed as heavy. A few milliseconds: for a quiet moment.
void giveBackMemory() noexcept;

// Writes what this process holds of the memory for itself to the log, at the steps that take the most.
void logMemory(std::string_view step) noexcept;

} // namespace rmw::barapp
