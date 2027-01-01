#pragma once

#include "Disk.hpp"
#include "Pictures.hpp"
#include "Work.hpp"

#include "rmw/settings/Theme.hpp"

#include <windows.h>

#include <wil/resource.h>

#include <app.h>

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace rmw::files
{

class FilesWindow;

// How the person left the windows, for the next one.
struct Habits
{
    bool asList = false;
    SortBy sort = SortBy::Name;
    bool descending = false;
};

// The places at the side and on the start page.
struct Places
{
    std::vector<KnownPlace> known;
    std::vector<Disk> disks;
    std::vector<LastFile> last;
};

inline constexpr const wchar_t* kMessageWindowClass = L"RicingManagerWindows.Files";
// WM_COPYDATA to that window: a folder's path, in UTF-16 ("": the start page), from another rmw-files.
inline constexpr ULONG_PTR kOpenMessage = 0x524D5746; // "RMWF"

[[nodiscard]] slint::SharedString shared(std::wstring_view text);
[[nodiscard]] slint::SharedString shared(std::string_view text);

// The process: its windows, and what they share (the look, the pictures, what was done). Everything but the
// constructor's own thread and the operations runs on the UI's.
class FilesApp
{
public:
    explicit FilesApp(std::filesystem::path dataDirectory);
    ~FilesApp();
    FilesApp(const FilesApp&) = delete;
    FilesApp& operator=(const FilesApp&) = delete;
    FilesApp(FilesApp&&) = delete;
    FilesApp& operator=(FilesApp&&) = delete;

    void open(const std::wstring& folder); // another window; "": the start page
    void run();
    void closeAll();
    void closed(const FilesWindow* window);

    [[nodiscard]] Pictures& pictures() noexcept { return m_pictures; }
    [[nodiscard]] const Look& look() const noexcept { return m_look; }
    [[nodiscard]] const Places& places() const noexcept { return m_places; }
    [[nodiscard]] Habits& habits() noexcept { return m_habits; }
    void keepHabits();
    // The look may have changed: looked at now, and a moment later (Windows tells before all of it is done).
    void lookAgain();
    void readPlaces();
    void iconsChanged();
    // A window went to the taskbar: with no other in sight, nothing that can be made again is held.
    void outOfSight();
    // A moment after the last thing was done, what is free goes back to Windows.
    void rest();

    // Runs on this thread, but not inside of the event Slint or winit is telling of: what opens a loop of its
    // own (dragging, a dialog) would leave the windows still.
    void outside(std::function<void()> work);
    // On a thread of its own, in the apartment the shell wants. The process stays until it is done, if it
    // `matters`.
    void aside(std::function<void()> work, bool matters = true);
    void carryOut(Order order, std::weak_ptr<FilesWindow> who);
    [[nodiscard]] bool canUndo() const noexcept { return !m_done.empty(); }
    void undo(const std::weak_ptr<FilesWindow>& who, HWND owner);

    // What was cut and waits to be pasted: drawn faint.
    void cut(const std::vector<std::wstring>& files);
    [[nodiscard]] bool isCut(const std::wstring& path) const;

private:
    struct Access;
    void finished(const Order& order, Outcome outcome, const std::weak_ptr<FilesWindow>& who);
    void leaveIfDone();
    void watchLook(const std::stop_token& stop);
    void firstLook(); // before the first window: it is born in the look, never in another for a moment
    void wear(const settings::Theme& theme);
    void clipboardChanged();
    [[nodiscard]] bool speaksPortuguese() const;
    template <class Each>
    void eachWindow(Each each);

    std::filesystem::path m_dataDirectory;
    Habits m_habits;
    Look m_look;
    Places m_places;
    bool m_readingPlaces = false;
    std::vector<std::shared_ptr<FilesWindow>> m_windows;
    std::vector<Done> m_done; // the last one last
    std::set<std::wstring> m_cut;
    slint::Timer m_resting;
    int m_busy = 0; // operations going on
    bool m_running = false;

    wil::unique_hwnd m_messages;
    ULONG m_shellNotes = 0;
    std::deque<std::function<void()>> m_outside;

    std::mutex m_lookMutex;
    std::condition_variable_any m_lookWake;
    int m_lookAsked = 1;
    std::wstring m_lastRice; // files.json: the look when the core does not run
    Pictures m_pictures;
    std::jthread m_lookThread; // last: stops first
};

} // namespace rmw::files
