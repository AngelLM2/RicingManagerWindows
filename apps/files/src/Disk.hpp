#pragma once

#include "rmw/files/Model.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

// What rmw-files reads of the disk and of Windows: a folder's list, the person's own folders, the disks, the
// last files. Everything here may take as long as the disk does: never on the UI's thread.
namespace rmw::files
{

// The person's own choices in Windows' folder options.
struct FolderOptions
{
    bool hidden = false;     // hidden files show
    bool system = false;     // and the protected ones of Windows
    bool extensions = false; // names come with their ".txt"
};
[[nodiscard]] FolderOptions folderOptions();

// `path` with the prefix Windows wants for a long one.
[[nodiscard]] std::wstring longPath(const std::wstring& path);
[[nodiscard]] bool isFolder(const std::wstring& path);
[[nodiscard]] bool isThere(const std::wstring& path);

struct Listing
{
    std::vector<Entry> entries;
    std::string problem; // why it could not be read, as Words.problem says it; "": it was
};
[[nodiscard]] Listing listFolder(const std::wstring& folder, const FolderOptions& options);

struct SearchResult
{
    bool stoppedAtLimit = false;
};
// Everything `filter` matches below `folder`, a few at a time. Links to other folders are not followed.
SearchResult searchBelow(const std::wstring& folder, const Filter& filter, const FolderOptions& options,
                         const std::stop_token& stop, const std::function<void(std::vector<Entry>)>& found);

struct KnownPlace
{
    std::string what; // "desktop", "downloads"... (Words.place)
    std::wstring path;
};
[[nodiscard]] std::vector<KnownPlace> knownPlaces();

struct Disk
{
    std::wstring path; // "C:\"
    std::wstring name; // "Windows (C:)"
    std::uint64_t free = 0;
    std::uint64_t whole = 0; // 0: not known
};
[[nodiscard]] std::vector<Disk> disks();

struct LastFile
{
    std::wstring path;
    std::uint64_t opened = 0; // a FILETIME
};
// What the person opened last, as Windows keeps it. Only files on this PC's own disks that are still there.
[[nodiscard]] std::vector<LastFile> lastFiles(std::size_t most);

// The folder a shortcut leads to; nothing when it leads to anything else.
[[nodiscard]] std::optional<std::wstring> folderOfShortcut(const std::wstring& shortcut);

// "31/12/2026 14:20", as the person's Windows writes dates.
[[nodiscard]] std::string dateText(std::uint64_t time);
[[nodiscard]] char decimalComma();

} // namespace rmw::files
