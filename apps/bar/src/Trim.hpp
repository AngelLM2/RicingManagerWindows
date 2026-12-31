#pragma once

namespace rmw::barapp
{

// What was let go of (the look before, a closed menu) goes back to Windows: the heap keeps its pages otherwise, and
// a bar that had been larger stayed as heavy. A few milliseconds: for a quiet moment.
void giveBackMemory() noexcept;

} // namespace rmw::barapp
