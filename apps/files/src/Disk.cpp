#include "Disk.hpp"

#include "rmw/base/Utf.hpp"

#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>
#include <wil/com.h>
#include <wil/resource.h>

#include <knownfolders.h>
#include <shlwapi.h>

#include <algorithm>
#include <array>
#include <deque>
#include <format>
#include <string_view>
#include <utility>

namespace rmw::files
{
namespace
{

std::uint64_t timeOf(const FILETIME& time) noexcept
{
    return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32U) | time.dwLowDateTime;
}

std::string problemOf(DWORD error)
{
    switch (error)
    {
    case ERROR_ACCESS_DENIED:
        return "denied";
    case ERROR_PATH_NOT_FOUND:
    case ERROR_FILE_NOT_FOUND:
    case ERROR_INVALID_DRIVE:
    case ERROR_DIRECTORY:
        return "gone";
    case ERROR_NOT_READY:
        return "no-disk";
    case ERROR_BAD_NETPATH:
    case ERROR_BAD_NET_NAME:
    case ERROR_NETWORK_UNREACHABLE:
    case ERROR_HOST_UNREACHABLE:
    case ERROR_UNEXP_NET_ERR:
        return "no-network";
    default:
        return "other";
    }
}

// Each thing in `folder`, until `each` says no. What FindFirstFile answered when it could not start.
template <class Each>
DWORD eachIn(const std::wstring& folder, Each each)
{
    WIN32_FIND_DATAW data{};
    const wil::unique_hfind find(FindFirstFileExW(longPath(joined(folder, L"*")).c_str(), FindExInfoBasic,
                                                  &data, FindExSearchNameMatch, nullptr,
                                                  FIND_FIRST_EX_LARGE_FETCH));
    if (!find)
    {
        const DWORD error = GetLastError();
        // An empty disk has not even "." in it.
        return error == ERROR_FILE_NOT_FOUND && isFolder(folder) ? ERROR_SUCCESS : error;
    }
    do
    {
        const std::wstring_view name(data.cFileName);
        if (name != L"." && name != L".." && !each(data))
        {
            break;
        }
    } while (FindNextFileW(find.get(), &data) != FALSE);
    return ERROR_SUCCESS;
}

bool shows(const WIN32_FIND_DATAW& data, const FolderOptions& options) noexcept
{
    const bool hidden = (data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
    const bool system = (data.dwFileAttributes & FILE_ATTRIBUTE_SYSTEM) != 0;
    return !hidden || (options.hidden && (!system || options.system));
}

Entry entryOf(const WIN32_FIND_DATAW& data, std::wstring under)
{
    Entry entry;
    entry.name = data.cFileName;
    entry.under = std::move(under);
    entry.folder = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    entry.hidden = (data.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) != 0;
    // How the shell marks a folder that has a desktop.ini to read.
    entry.dressed = entry.folder &&
                    (data.dwFileAttributes &
                     (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT)) != 0;
    entry.size =
        entry.folder ? 0 : (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32U) | data.nFileSizeLow;
    entry.modified = timeOf(data.ftLastWriteTime);
    return entry;
}

std::wstring known(const KNOWNFOLDERID& id)
{
    wil::unique_cotaskmem_string path;
    return SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &path)) && path
               ? std::wstring(path.get())
               : std::wstring();
}

// Where a shortcut leads, as it is written in it: nothing is looked for, and no window opens.
std::wstring targetOf(const std::wstring& shortcut)
{
    const auto link = wil::CoCreateInstanceNoThrow<IShellLinkW>(CLSID_ShellLink);
    const auto file = link ? link.try_query<IPersistFile>() : nullptr;
    std::array<wchar_t, 2048> path{};
    if (!file || FAILED(file->Load(shortcut.c_str(), STGM_READ | STGM_SHARE_DENY_NONE)) ||
        link->GetPath(path.data(), static_cast<int>(path.size()), nullptr, 0) != S_OK)
    {
        return {};
    }
    return path.data();
}

} // namespace

FolderOptions folderOptions()
{
    SHELLSTATEW state{};
    SHGetSetSettings(&state, SSF_SHOWALLOBJECTS | SSF_SHOWEXTENSIONS | SSF_SHOWSUPERHIDDEN, FALSE);
    return {.hidden = state.fShowAllObjects != FALSE,
            .system = state.fShowSuperHidden != FALSE,
            .extensions = state.fShowExtensions != FALSE};
}

std::wstring longPath(const std::wstring& path)
{
    if (path.size() < MAX_PATH - 12)
    {
        return path;
    }
    return path.starts_with(L"\\\\") ? L"\\\\?\\UNC" + path.substr(1) : L"\\\\?\\" + path;
}

bool isFolder(const std::wstring& path)
{
    const DWORD attributes = GetFileAttributesW(longPath(path).c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

bool isThere(const std::wstring& path)
{
    return GetFileAttributesW(longPath(path).c_str()) != INVALID_FILE_ATTRIBUTES;
}

Listing listFolder(const std::wstring& folder, const FolderOptions& options)
{
    Listing listing;
    const DWORD error = eachIn(folder, [&](const WIN32_FIND_DATAW& data) {
        if (shows(data, options))
        {
            listing.entries.push_back(entryOf(data, {}));
        }
        return listing.entries.size() < kFolderMaxEntries;
    });
    if (error != ERROR_SUCCESS)
    {
        listing.problem = problemOf(error);
    }
    return listing;
}

SearchResult searchBelow(const std::wstring& folder, const Filter& filter, const FolderOptions& options,
                         const std::stop_token& stop, const std::function<void(std::vector<Entry>)>& found)
{
    SearchResult result;
    std::deque<std::wstring> folders{std::wstring()}; // from `folder`; the near ones first
    std::vector<Entry> batch;
    std::size_t total = 0;
    std::size_t seen = 0;
    std::uint64_t told = GetTickCount64();
    while (!folders.empty() && !stop.stop_requested() && !result.stoppedAtLimit)
    {
        const std::wstring under = std::move(folders.front());
        folders.pop_front();
        eachIn(joined(folder, under), [&](const WIN32_FIND_DATAW& data) {
            if (!shows(data, options))
            {
                return !stop.stop_requested();
            }
            const DWORD attributes = data.dwFileAttributes;
            if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
                (attributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0)
            {
                folders.push_back(joined(under, data.cFileName));
            }
            if (filter.matches(data.cFileName))
            {
                batch.push_back(entryOf(data, under));
                ++total;
            }
            ++seen;
            result.stoppedAtLimit = total >= kSearchMaxFound || seen >= kSearchMaxSeen;
            return !result.stoppedAtLimit && !stop.stop_requested();
        });
        constexpr std::uint64_t kTellEvery = 200;
        if (const std::uint64_t now = GetTickCount64(); !batch.empty() && now - told > kTellEvery)
        {
            found(std::exchange(batch, {}));
            told = now;
        }
    }
    if (!batch.empty())
    {
        found(std::move(batch));
    }
    return result;
}

std::vector<KnownPlace> knownPlaces()
{
    std::vector<KnownPlace> places;
    const auto add = [&](std::string what, const KNOWNFOLDERID& id) {
        if (std::wstring path = known(id); !path.empty())
        {
            places.push_back({std::move(what), std::move(path)});
        }
    };
    add("desktop", FOLDERID_Desktop);
    add("downloads", FOLDERID_Downloads);
    add("documents", FOLDERID_Documents);
    add("pictures", FOLDERID_Pictures);
    add("music", FOLDERID_Music);
    add("videos", FOLDERID_Videos);
    return places;
}

std::vector<Disk> disks()
{
    std::vector<Disk> found;
    // A drive without a disk in it is asked too: no window of Windows about it.
    DWORD mode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &mode);
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
    {
        if ((drives & (1U << static_cast<unsigned>(i))) == 0)
        {
            continue;
        }
        Disk disk;
        disk.path = std::wstring(1, static_cast<wchar_t>(L'A' + i)) + L":\\";
        // The name the shell gives it: its label, or what it is, in Windows' language.
        SHFILEINFOW info{};
        disk.name = SHGetFileInfoW(disk.path.c_str(), 0, &info, sizeof(info), SHGFI_DISPLAYNAME) != 0
                        ? std::wstring(static_cast<const wchar_t*>(info.szDisplayName))
                        : disk.path.substr(0, 2);
        ULARGE_INTEGER free{};
        ULARGE_INTEGER whole{};
        if (GetDiskFreeSpaceExW(disk.path.c_str(), &free, &whole, nullptr) != FALSE)
        {
            disk.free = free.QuadPart;
            disk.whole = whole.QuadPart;
        }
        found.push_back(std::move(disk));
    }
    SetThreadErrorMode(mode, nullptr);
    return found;
}

std::vector<LastFile> lastFiles(std::size_t most)
{
    std::vector<LastFile> links;
    const std::wstring folder = known(FOLDERID_Recent);
    if (folder.empty())
    {
        return {};
    }
    eachIn(folder, [&](const WIN32_FIND_DATAW& data) {
        if (extensionOf(data.cFileName) == L".lnk")
        {
            links.push_back({joined(folder, data.cFileName), timeOf(data.ftLastWriteTime)});
        }
        return links.size() < 2'000;
    });
    std::ranges::sort(links, std::ranges::greater(), &LastFile::opened);
    std::vector<LastFile> files;
    for (const LastFile& link : links)
    {
        if (files.size() >= most)
        {
            break;
        }
        // A share that is off holds whoever asks for it for half a minute: only the PC's own disks.
        const auto path = plainPath(targetOf(link.path));
        if (path && !path->starts_with(L"\\\\") &&
            GetDriveTypeW(path->substr(0, 3).c_str()) != DRIVE_REMOTE && isThere(*path) && !isFolder(*path) &&
            std::ranges::none_of(files, [&](const LastFile& file) { return samePath(file.path, *path); }))
        {
            files.push_back({*path, link.opened});
        }
    }
    return files;
}

std::optional<std::wstring> folderOfShortcut(const std::wstring& shortcut)
{
    if (extensionOf(shortcut) != L".lnk")
    {
        return std::nullopt;
    }
    auto path = plainPath(targetOf(shortcut));
    return path && isFolder(*path) ? path : std::nullopt;
}

std::string dateText(std::uint64_t time)
{
    FILETIME file{};
    file.dwHighDateTime = static_cast<DWORD>(time >> 32U);
    file.dwLowDateTime = static_cast<DWORD>(time & 0xFFFFFFFFU);
    SYSTEMTIME universal{};
    SYSTEMTIME local{};
    std::array<wchar_t, 64> date{};
    std::array<wchar_t, 64> hour{};
    if (time == 0 || FileTimeToSystemTime(&file, &universal) == FALSE ||
        SystemTimeToTzSpecificLocalTime(nullptr, &universal, &local) == FALSE ||
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &local, nullptr, date.data(),
                        static_cast<int>(date.size()), nullptr) == 0 ||
        GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &local, nullptr, hour.data(),
                        static_cast<int>(hour.size())) == 0)
    {
        return {};
    }
    return utf16To8Lossy(date.data()) + "  " + utf16To8Lossy(hour.data());
}

char decimalComma()
{
    std::array<wchar_t, 8> mark{};
    GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SDECIMAL, mark.data(), static_cast<int>(mark.size()));
    return mark[0] == L',' ? ',' : '.';
}

} // namespace rmw::files
