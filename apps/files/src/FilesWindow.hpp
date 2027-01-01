#pragma once

#include "FilesApp.hpp"
#include "Frame.hpp"
#include "Work.hpp"

#include "rmw/files/Model.hpp"

#include <windows.h>

#include <wil/resource.h>

#include <app.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace rmw::files
{

// Says when something changes in a folder, a moment after it did (many things change at once).
class FolderWatch
{
public:
    FolderWatch(const std::wstring& folder, std::function<void()> changed); // `changed`: on its own thread
    ~FolderWatch();
    FolderWatch(const FolderWatch&) = delete;
    FolderWatch& operator=(const FolderWatch&) = delete;
    FolderWatch(FolderWatch&&) = delete;
    FolderWatch& operator=(FolderWatch&&) = delete;

private:
    // Its thread has one too, and is never waited for: a share that does not answer would hold the window.
    std::shared_ptr<wil::unique_event_nothrow> m_stop = std::make_shared<wil::unique_event_nothrow>();
};

// One window: where it is, what it shows, what is chosen in it. On the UI's thread.
class FilesWindow : public std::enable_shared_from_this<FilesWindow>
{
public:
    [[nodiscard]] static std::shared_ptr<FilesWindow> create(FilesApp& app);
    explicit FilesWindow(FilesApp& app);
    ~FilesWindow();
    FilesWindow(const FilesWindow&) = delete;
    FilesWindow& operator=(const FilesWindow&) = delete;
    FilesWindow(FilesWindow&&) = delete;
    FilesWindow& operator=(FilesWindow&&) = delete;

    void show(const std::wstring& folder);
    void close();
    [[nodiscard]] bool isMinimized() const;

    void wear(const Look& look);
    void placesChanged();
    void iconsChanged();
    void showCells(); // what is in sight, as it is now
    void refresh();
    void workDone(const Order& order, const Outcome& outcome);
    void notice(std::string_view what, const std::string& detail, bool bad, bool undo = false);

private:
    struct Access;
    struct Press
    {
        bool down = false;
        bool right = false;
        bool control = false;
        bool shift = false;
        bool alone = false; // one of several chosen: it stays alone when the button goes up with no drag
        float x = 0;
        float y = 0;
        std::optional<std::size_t> index;
    };

    void bind();
    void attach(HWND window);
    void fitToMonitor(HWND window);
    void repaintAll();
    [[nodiscard]] std::optional<LRESULT> message(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                                 const std::function<LRESULT()>& next);
    [[nodiscard]] HWND handle() const;

    // ---- where ----
    void go(const std::wstring& path);         // remembered for "back"
    void arrive(const std::wstring& chosenBy); // at m_trail.here(); that name is chosen in it
    void list(bool again);
    void listed(std::uint64_t turn, bool again, Listing listing);
    void up();
    void showWhere();
    void showCrumbs();
    void showHome();
    void search(const std::string& typed);
    void stopSearch();
    void leaveSearch();

    // ---- what ----
    void show(std::vector<Entry> entries, bool keep); // in order already
    void filterAgain(bool keep);
    void sortBy(SortBy by, bool descending);
    void showCounts();
    void reveal(std::size_t index, bool softly);
    [[nodiscard]] Cells cells() const;
    [[nodiscard]] std::wstring pathOf(std::size_t index) const;
    [[nodiscard]] std::vector<std::wstring> chosenPaths() const;
    [[nodiscard]] std::string nameShown(const Entry& entry) const;
    [[nodiscard]] Pictures::Want wantOf(const std::wstring& path, const Entry& entry, float icon, float width,
                                        float height) const;

    // ---- the hand and the keys ----
    void pressed(float x, float y, bool control, bool shift, bool right);
    void moved(float x, float y);
    void released(float x, float y);
    void followBand();
    bool key(std::string_view text, bool control, bool shift, bool alt);
    void type(std::string_view text);
    void drag();
    [[nodiscard]] std::wstring dropAt(POINT screen);

    // ---- acts ----
    void act(std::string_view id);
    void openIndex(std::size_t index);
    void openChosen();
    void openFile(const std::wstring& path);
    void remove(bool forGood);
    void paste();
    void carry(std::vector<std::wstring> files, std::wstring folder, Act what);
    void newFolder();
    void rename(std::size_t index);
    void renamed(const std::string& text, bool left);
    void properties();
    void menuAt(float x, float y);
    void sortMenu(float x, float y);
    void openMenu(std::vector<MenuRow> rows, float x, float y);
    [[nodiscard]] std::string what(const std::vector<std::wstring>& files) const;

    FilesApp& m_app;
    slint::ComponentHandle<FilesUi> m_ui;
    settingsapp::Frame m_frame;
    slint::Timer m_setup;
    slint::Timer m_noticeAway;
    slint::Timer m_slow; // a folder that takes long
    slint::Timer m_bandTimer;
    bool m_attached = false;
    bool m_repaintQueued = false;
    bool m_sizing = false;
    bool m_gone = false;

    Trail m_trail;
    FolderOptions m_options;
    std::uint64_t m_turn = 0;     // of the list being read: an older answer is nobody's
    bool m_reading = false;       // one is on its way
    bool m_readAgain = false;     // and something changed meanwhile
    std::wstring m_shown;         // the folder m_entries are of ("" none)
    std::vector<Entry> m_all;     // everything in it
    std::vector<Entry> m_entries; // what shows: what the search box lets through
    std::string m_typed;          // in the search box
    bool m_found = false;         // m_entries come from a search below m_shown
    std::stop_source m_search;
    std::uint64_t m_searchTurn = 0;
    Selection m_selection;
    std::vector<std::wstring> m_pick; // chosen once the list has them
    std::wstring m_renameNext;        // a new folder: named as soon as it shows
    std::unique_ptr<FolderWatch> m_watch;

    std::shared_ptr<slint::VectorModel<Cell>> m_cells = std::make_shared<slint::VectorModel<Cell>>();
    std::vector<std::wstring> m_cellPictures; // the key of each one's picture, once it has it
    std::shared_ptr<slint::VectorModel<Recent>> m_recent = std::make_shared<slint::VectorModel<Recent>>();
    std::shared_ptr<slint::VectorModel<Place>> m_places = std::make_shared<slint::VectorModel<Place>>();
    std::shared_ptr<slint::VectorModel<Place>> m_disks = std::make_shared<slint::VectorModel<Place>>();

    Press m_press;
    bool m_banding = false;
    float m_bandX = 0;
    float m_bandY = 0;
    bool m_dragging = false;
    int m_renaming = -1;
    std::string m_typing; // letters that jump
    std::uint64_t m_typedAt = 0;
};

} // namespace rmw::files
