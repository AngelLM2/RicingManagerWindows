#pragma once

#include "rmw/files/Model.hpp"

#include <windows.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// What changes files. All of it is Windows' own IFileOperation: its questions when a name is taken, its UAC,
// its progress and its Recycle Bin. Never on the UI's thread, in a single-threaded apartment.
namespace rmw::files
{

enum class Act : std::uint8_t
{
    Copy,
    Move,
    Link,      // a shortcut to each
    Recycle,   // to the Recycle Bin
    Erase,     // for good: Windows asks first, always
    Rename,    // the one file there is, to `name`
    NewFolder, // `name`, in `folder`
    Undo,      // `done`, back
};

// What was done, for undoing it: where each thing was and where it is.
struct Done
{
    Act act = Act::Copy;
    std::vector<std::pair<std::wstring, std::wstring>> items; // from, to
    std::vector<std::vector<std::uint8_t>> recycled; // Recycle: each one in the Recycle Bin (an ID list)
    // Something with that name was there before (replaced, or a folder put together with another): taking it
    // back would take that too.
    bool mixed = false;

    [[nodiscard]] bool empty() const noexcept { return items.empty(); }
    [[nodiscard]] bool canUndo() const noexcept
    {
        return !items.empty() && !mixed && act != Act::Erase && act != Act::Undo &&
               (act != Act::Recycle || recycled.size() == items.size());
    }
};

struct Order
{
    Act act = Act::Copy;
    std::vector<std::wstring> files;
    std::wstring folder; // where they go
    std::wstring name;
    Done done;            // Undo
    HWND owner = nullptr; // the window Windows' questions are over
};

struct Outcome
{
    Done done;              // what was carried out, all of it or not
    bool failed = false;    // something was not, and nobody chose so
    bool cancelled = false; // the person said no
    long result = 0;        // the HRESULT, for the log
};

[[nodiscard]] Outcome carryOut(const Order& order);

} // namespace rmw::files
