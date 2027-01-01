#include "FilesWindow.hpp"

#include "Carry.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"

#include <shellapi.h>
#include <shlobj.h>
#include <wil/com.h>

#include <commctrl.h>
#include <dbt.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <format>
#include <set>
#include <thread>
#include <utility>

namespace rmw::files
{
namespace
{

using namespace std::chrono_literals;

constexpr float kDragFrom = 6;        // pixels before a press is a drag
constexpr std::size_t kOpenMost = 15; // files opened at once, as in Windows
constexpr std::uint64_t kTypingPause = 900;
constexpr float kPlaceIcon = 48;
constexpr float kRecentIcon = 88;
constexpr float kRecentWidth = 132;
constexpr float kRecentHeight = 99;
constexpr float kThumbCorner = 12;

std::string text(const slint::SharedString& value)
{
    return std::string(std::string_view(value));
}

std::string_view keyText(std::u8string_view code)
{
    return {reinterpret_cast<const char*>(code.data()), code.size()};
}

template <class Row>
void setRows(slint::VectorModel<Row>& model, std::vector<Row> rows)
{
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        if (i >= model.row_count())
        {
            model.push_back(rows[i]);
        }
        else if (const auto old = model.row_data(i); !old || !(*old == rows[i]))
        {
            model.set_row_data(i, rows[i]);
        }
    }
    while (model.row_count() > rows.size())
    {
        model.erase(model.row_count() - 1);
    }
}

} // namespace

// ---- a folder that changes ----------------------------------------------------------------------

FolderWatch::FolderWatch(const std::wstring& folder, std::function<void()> changed)
{
    m_stop->create(wil::EventOptions::ManualReset);
    std::thread([stop = m_stop, folder, changed = std::move(changed)] {
        const wil::unique_hfind_change change(FindFirstChangeNotificationW(
            longPath(folder).c_str(), FALSE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_SIZE |
                FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_ATTRIBUTES));
        if (!change || !*stop)
        {
            return; // no news from there (some shares): F5 is left
        }
        const std::array<HANDLE, 2> handles{stop->get(), change.get()};
        while (WaitForMultipleObjects(2, handles.data(), FALSE, INFINITE) == WAIT_OBJECT_0 + 1)
        {
            // Files come many at a time (a download, a zip): once for what happens in this while.
            if (WaitForSingleObject(stop->get(), 180) == WAIT_OBJECT_0)
            {
                return;
            }
            FindNextChangeNotification(change.get());
            changed();
        }
    }).detach();
}

FolderWatch::~FolderWatch()
{
    if (*m_stop)
    {
        m_stop->SetEvent();
    }
}

// ---- the window ---------------------------------------------------------------------------------

struct FilesWindow::Access
{
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id,
                                 DWORD_PTR data)
    {
        auto* const self = reinterpret_cast<FilesWindow*>(data); // NOLINT(performance-no-int-to-ptr)
        const auto next = [&] { return DefSubclassProc(window, message, wParam, lParam); };
        if (message == WM_NCDESTROY)
        {
            unregisterDrop(window);
            RemoveWindowSubclass(window, &proc, id);
            self->m_attached = false;
            return next();
        }
        try
        {
            const auto answer = self->message(window, message, wParam, lParam, next);
            return answer ? *answer : next();
        }
        catch (const std::exception& e)
        {
            log::error("files: {}", e.what());
            return next();
        }
    }
};

std::shared_ptr<FilesWindow> FilesWindow::create(FilesApp& app)
{
    auto window = std::make_shared<FilesWindow>(app);
    window->bind();
    return window;
}

FilesWindow::FilesWindow(FilesApp& app)
    : m_app(app)
    , m_ui(FilesUi::create())
    , m_frame(
          [this] {
              return settingsapp::Caption{m_ui->get_caption_height(), m_ui->get_brand_end(),
                                          m_ui->get_drag_from(), m_ui->get_drag_to(),
                                          m_ui->get_maximize_at()};
          },
          [this](bool hot) { m_ui->set_maximize_hot(hot); })
    , m_options(folderOptions())
{
    const auto& files = m_ui->global<Files>();
    files.set_cells(m_cells);
    files.set_recent(m_recent);
    files.set_places(m_places);
    files.set_drives(m_disks);
    files.set_as_list(app.habits().asList);
    files.set_sort(static_cast<int>(app.habits().sort));
    files.set_descending(app.habits().descending);
    m_ui->set_look(app.look());
    m_ui->global<Theme>().set_motion(settingsapp::windowsAnimates());
}

FilesWindow::~FilesWindow()
{
    m_search.request_stop();
    if (HWND window = m_attached ? handle() : nullptr)
    {
        unregisterDrop(window);
        RemoveWindowSubclass(window, &Access::proc, 1);
    }
    m_app.pictures().forget(this);
}

HWND FilesWindow::handle() const
{
    return static_cast<HWND>(m_ui->window().win32_hwnd());
}

bool FilesWindow::isMinimized() const
{
    HWND window = handle();
    return window != nullptr && IsIconic(window) != FALSE;
}

void FilesWindow::bind()
{
    const auto& files = m_ui->global<Files>();
    files.on_go([this](const slint::SharedString& path) { go(utf8To16Lossy(text(path))); });
    files.on_go_typed([this](const slint::SharedString& typed) {
        const std::wstring words = utf8To16Lossy(text(typed));
        if (words.find_first_not_of(L' ') == std::wstring::npos)
        {
            return;
        }
        if (const auto path = plainPath(words))
        {
            go(*path);
        }
        else
        {
            notice("not-a-path", text(typed), true);
        }
    });
    const auto step = [this](bool back) {
        const std::wstring from = m_trail.here();
        if (back ? m_trail.back() : m_trail.forward())
        {
            // Back to the folder above: the one it comes from is chosen.
            const auto parent = parentOf(from);
            arrive(parent && samePath(*parent, m_trail.here()) ? nameOf(from) : std::wstring());
        }
    };
    files.on_back([step] { step(true); });
    files.on_forward([step] { step(false); });
    files.on_up([this] { up(); });
    files.on_refresh([this] { act("refresh"); });
    files.on_open_recent([this](const slint::SharedString& path) { openFile(utf8To16Lossy(text(path))); });
    files.on_act([this](const slint::SharedString& id) { act(text(id)); });
    files.on_sort_by([this](int by) {
        const auto wanted = static_cast<SortBy>(std::clamp(by, 0, 3));
        // The same again turns it around; the newest and the largest come first.
        sortBy(wanted, wanted == m_app.habits().sort ? !m_app.habits().descending
                                                     : wanted == SortBy::Date || wanted == SortBy::Size);
    });
    files.on_show_as_list([this](bool list) {
        m_app.habits().asList = list;
        m_ui->global<Files>().set_as_list(list);
        m_app.keepHabits();
        m_cells->clear();
        m_cellPictures.clear();
        if (const auto current = m_selection.current())
        {
            reveal(*current, false);
        }
        showCells();
    });
    files.on_filter([this](const slint::SharedString& typed) {
        m_typed = text(typed);
        if (m_found)
        {
            leaveSearch();
        }
        else if (!m_trail.here().empty())
        {
            filterAgain(false);
        }
    });
    files.on_search([this](const slint::SharedString& typed) { search(text(typed)); });
    files.on_stop_search([this] { stopSearch(); });
    files.on_layout([this] {
        showCrumbs();
        showCells();
    });
    files.on_pressed([this](float x, float y, bool control, bool shift, bool right) {
        pressed(x, y, control, shift, right);
    });
    files.on_moved([this](float x, float y) { moved(x, y); });
    files.on_released([this](float x, float y) { released(x, y); });
    files.on_cancelled([this] {
        m_press.down = false;
        m_banding = false;
        m_bandTimer.stop();
        m_ui->global<Files>().set_banding(false);
    });
    files.on_left([this] { m_ui->global<Files>().set_hovered(-1); });
    files.on_double_clicked([this](float x, float y) {
        if (const auto index = cells().hit(x, y))
        {
            openIndex(*index);
        }
    });
    files.on_open_index([this](int index) {
        if (index >= 0)
        {
            openIndex(static_cast<std::size_t>(index));
        }
    });
    files.on_key([this](const slint::SharedString& typed, bool control, bool shift, bool alt) {
        return key(std::string_view(typed), control, shift, alt);
    });
    files.on_renamed([this](const slint::SharedString& name, bool left) { renamed(text(name), left); });
    files.on_rename_typed(
        [this](const slint::SharedString&) { m_ui->global<Files>().set_rename_problem({}); });
    files.on_rename_cancelled([this] {
        m_renaming = -1;
        m_ui->global<Files>().set_renaming(-1);
        m_ui->invoke_take_keys();
    });
    files.on_menu_away([this] { m_ui->global<Files>().set_menu_open(false); });
    files.on_sort_menu([this](float x, float y) { sortMenu(x, y); });
    files.on_undo([this] { act("undo"); });
    files.on_notice_away([this] { notice("", {}, false); });
    files.on_minimize([this] { ShowWindow(handle(), SW_MINIMIZE); });
    files.on_maximize(
        [this] { ShowWindow(handle(), IsZoomed(handle()) != FALSE ? SW_RESTORE : SW_MAXIMIZE); });
    files.on_close([this] { PostMessageW(handle(), WM_CLOSE, 0, 0); });

    m_ui->window().on_close_requested([this] {
        m_gone = true;
        m_watch.reset();
        m_search.request_stop();
        // Not from inside of its own event: it is what would be taken apart.
        slint::invoke_from_event_loop([&app = m_app, self = shared_from_this()] { app.closed(self.get()); });
        return slint::CloseRequestResponse::HideWindow;
    });
}

void FilesWindow::show(const std::wstring& folder)
{
    m_trail = Trail(folder);
    placesChanged();
    arrive({});
    m_ui->show();
    // The native window comes with the event loop (winit makes it there).
    m_setup.start(slint::TimerMode::Repeated, 15ms, [this] {
        if (HWND window = handle())
        {
            m_setup.stop();
            attach(window);
        }
    });
}

void FilesWindow::close()
{
    if (HWND window = handle())
    {
        PostMessageW(window, WM_CLOSE, 0, 0);
    }
}

void FilesWindow::attach(HWND window)
{
    m_attached = SetWindowSubclass(window, &Access::proc, 1, reinterpret_cast<DWORD_PTR>(this)) != FALSE;
    fitToMonitor(window);
    m_ui->set_own_frame(m_attached && m_frame.attach(window));
    wear(m_app.look());
    const std::weak_ptr<FilesWindow> weak = weak_from_this();
    const bool drops =
        registerDrop(window, {.at =
                                  [weak](POINT screen) {
                                      const auto self = weak.lock();
                                      return self ? self->dropAt(screen) : std::wstring();
                                  },
                              .left =
                                  [weak] {
                                      if (const auto self = weak.lock())
                                      {
                                          self->m_ui->global<Files>().set_target(-1);
                                          self->m_ui->global<Files>().set_target_here(false);
                                      }
                                  },
                              .dropped =
                                  [weak](std::vector<std::wstring> files, std::wstring folder, Drop what) {
                                      if (const auto self = weak.lock())
                                      {
                                          self->carry(std::move(files), std::move(folder),
                                                      what == Drop::Move   ? Act::Move
                                                      : what == Drop::Link ? Act::Link
                                                                           : Act::Copy);
                                      }
                                  }});
    if (!drops)
    {
        log::warn("files: nothing can be dropped on the window");
    }
    SetForegroundWindow(window);
    showCells(); // the scale is known now
    placesChanged();
}

void FilesWindow::fitToMonitor(HWND window)
{
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    RECT frame{};
    if (GetWindowRect(window, &frame) == FALSE ||
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor) == FALSE)
    {
        return;
    }
    const RECT& work = monitor.rcWork;
    const int workWidth = work.right - work.left;
    const int workHeight = work.bottom - work.top;
    const int width = std::min<int>(frame.right - frame.left, workWidth * 96 / 100);
    const int height = std::min<int>(frame.bottom - frame.top, workHeight * 94 / 100);
    // In the middle; the next ones a little further down each, so that none hides another.
    static int turn = 0;
    const int shift = (turn++ % 6) * MulDiv(30, static_cast<int>(GetDpiForWindow(window)), 96);
    const int left = std::min<int>(work.left + ((workWidth - width) / 2) + shift, work.right - width);
    const int top = std::min<int>(work.top + ((workHeight - height) / 2) + shift, work.bottom - height);
    SetWindowPos(window, nullptr, left, top, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

void FilesWindow::repaintAll()
{
    if (std::exchange(m_repaintQueued, true))
    {
        return;
    }
    // Not from inside the window procedure: Slint takes it from its own loop.
    slint::invoke_from_event_loop([weak = weak_from_this()] {
        if (const auto self = weak.lock())
        {
            self->m_repaintQueued = false;
            self->m_ui->set_repaint(!self->m_ui->get_repaint());
        }
    });
}

std::optional<LRESULT> FilesWindow::message(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
                                            const std::function<LRESULT()>& next)
{
    const auto later = [this](auto work) {
        slint::invoke_from_event_loop([weak = weak_from_this(), work] {
            if (const auto self = weak.lock(); self && !self->m_gone)
            {
                work(*self);
            }
        });
    };
    switch (message)
    {
    case WM_ENTERSIZEMOVE:
        m_sizing = true;
        break;
    case WM_EXITSIZEMOVE:
        m_sizing = false;
        repaintAll();
        break;
    case WM_WINDOWPOSCHANGED: {
        const auto* position =
            reinterpret_cast<const WINDOWPOS*>(lParam); // NOLINT(performance-no-int-to-ptr)
        if (!m_sizing && position != nullptr &&
            ((position->flags & SWP_NOMOVE) == 0 || (position->flags & SWP_SHOWWINDOW) != 0))
        {
            repaintAll();
        }
        break;
    }
    case WM_SIZE:
        if (wParam == SIZE_RESTORED || wParam == SIZE_MAXIMIZED)
        {
            const UINT dpi = GetDpiForWindow(window);
            const bool narrow = LOWORD(lParam) * 96 / static_cast<int>(dpi == 0 ? 96 : dpi) < 1000;
            later([narrow, full = wParam == SIZE_MAXIMIZED](FilesWindow& self) {
                self.m_ui->set_narrow(narrow);
                self.m_ui->set_fills_screen(full);
                self.showCells(); // it may come back from the taskbar, where it held none
            });
            repaintAll();
        }
        else if (wParam == SIZE_MINIMIZED)
        {
            later([](FilesWindow& self) {
                self.m_cells->clear();
                self.m_cellPictures.clear();
                self.m_recent->clear();
                self.m_app.outOfSight();
            });
        }
        break;
    case WM_DPICHANGED:
        later([](FilesWindow& self) { self.iconsChanged(); });
        repaintAll();
        break;
    case WM_DISPLAYCHANGE:
    case WM_SHOWWINDOW:
        repaintAll();
        break;
    case WM_ACTIVATE:
        repaintAll();
        if (LOWORD(wParam) != WA_INACTIVE)
        {
            m_app.lookAgain();
        }
        else
        {
            later([](FilesWindow& self) { self.m_ui->global<Files>().set_menu_open(false); });
        }
        break;
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        later(
            [](FilesWindow& self) { self.m_ui->global<Theme>().set_motion(settingsapp::windowsAnimates()); });
        m_app.lookAgain();
        break;
    case WM_DEVICECHANGE:
        if (wParam == DBT_DEVNODES_CHANGED || wParam == DBT_DEVICEARRIVAL ||
            wParam == DBT_DEVICEREMOVECOMPLETE)
        {
            m_app.readPlaces();
        }
        break;
    case WM_PAINT: {
        // Windows asks for an area (uncovered, shown again), and the renderer draws only what it knows
        // changed.
        RECT update{};
        if (GetUpdateRect(window, &update, FALSE) != FALSE)
        {
            repaintAll();
        }
        break;
    }
    case WM_XBUTTONUP: {
        const bool back = HIWORD(wParam) == XBUTTON1;
        later([back](FilesWindow& self) {
            const auto& files = self.m_ui->global<Files>();
            back ? files.invoke_back() : files.invoke_forward();
        });
        break;
    }
    default:
        break;
    }
    return m_frame.handle(window, message, wParam, lParam, next);
}

void FilesWindow::wear(const Look& look)
{
    m_ui->set_look(look);
    const auto rgb = [](const slint::Color& color) { return RGB(color.red(), color.green(), color.blue()); };
    settingsapp::colorFrame(handle(), look.dark, rgb(look.bg), rgb(look.line));
}

void FilesWindow::notice(std::string_view what, const std::string& detail, bool bad, bool undo)
{
    const auto& files = m_ui->global<Files>();
    files.set_notice(shared(what));
    files.set_notice_detail(shared(detail));
    files.set_notice_bad(bad);
    files.set_notice_undo(undo);
    if (what.empty())
    {
        m_noticeAway.stop();
        return;
    }
    m_noticeAway.start(slint::TimerMode::SingleShot, bad || undo ? 9s : 4s,
                       [this] { notice("", {}, false); });
}

// ---- where it is --------------------------------------------------------------------------------

void FilesWindow::go(const std::wstring& path)
{
    if (path == L"bin")
    {
        // The bin has rules of its own (what was where, emptying it): Windows' window of it.
        m_app.aside([] {
            ShellExecuteW(nullptr, L"open", L"shell:RecycleBinFolder", nullptr, nullptr, SW_SHOWNORMAL);
        });
        return;
    }
    m_trail.go(path);
    arrive({});
}

void FilesWindow::up()
{
    const std::wstring from = m_trail.here();
    if (from.empty())
    {
        return;
    }
    m_trail.go(parentOf(from).value_or(L"")); // above a disk, the start page
    arrive(nameOf(from));
}

void FilesWindow::arrive(const std::wstring& chosenBy)
{
    const auto& files = m_ui->global<Files>();
    stopSearch();
    m_found = false;
    files.set_found(false);
    files.set_found_all(false);
    m_typed.clear();
    m_ui->invoke_empty_search();
    m_renaming = -1;
    files.set_renaming(-1);
    files.set_menu_open(false);
    m_renameNext.clear();
    m_pick.clear();
    if (!chosenBy.empty())
    {
        m_pick.push_back(chosenBy);
    }
    showWhere();
    m_watch.reset();
    if (m_trail.here().empty())
    {
        ++m_turn;
        m_reading = false;
        m_slow.stop();
        files.set_loading(false);
        files.set_problem({});
        m_shown.clear();
        m_all.clear();
        show({}, false);
        showHome();
        m_app.readPlaces(); // how full the disks are, and the last files, as they are now
        return;
    }
    list(false);
    // One that can be taken out is not held open: it could not be ejected.
    const std::wstring& here = m_trail.here();
    if (GetDriveTypeW(here.substr(0, 3).c_str()) != DRIVE_REMOVABLE)
    {
        m_watch = std::make_unique<FolderWatch>(here, [weak = weak_from_this()] {
            slint::invoke_from_event_loop([weak] {
                if (const auto self = weak.lock())
                {
                    self->refresh();
                }
            });
        });
    }
}

void FilesWindow::list(bool again)
{
    m_reading = true;
    m_readAgain = false;
    const std::uint64_t turn = ++m_turn;
    if (!again)
    {
        m_options = folderOptions();
        // Most folders are there at once. One that is not says so, in place of what was before.
        m_slow.start(slint::TimerMode::SingleShot, 250ms, [this] {
            m_shown.clear();
            m_all.clear();
            show({}, false);
            m_ui->global<Files>().set_problem({});
            m_ui->global<Files>().set_loading(true);
        });
    }
    m_app.aside(
        [weak = weak_from_this(), turn, again, folder = m_trail.here(), options = m_options,
         habits = m_app.habits()] {
            Listing listing = listFolder(folder, options);
            arrange(listing.entries, habits.sort, habits.descending);
            slint::invoke_from_event_loop([weak, turn, again, listing = std::move(listing)]() mutable {
                if (const auto self = weak.lock(); self && turn == self->m_turn)
                {
                    self->listed(turn, again, std::move(listing));
                }
            });
        },
        false);
}

void FilesWindow::refresh()
{
    if (m_gone || m_trail.here().empty() || m_found)
    {
        return;
    }
    if (m_reading)
    {
        m_readAgain = true; // once it is there: it may have been read before this
        return;
    }
    list(true);
}

void FilesWindow::listed(std::uint64_t, bool again, Listing listing)
{
    const auto& files = m_ui->global<Files>();
    m_reading = false;
    m_slow.stop();
    files.set_loading(false);
    files.set_problem(shared(listing.problem));
    const bool same = again && samePath(m_shown, m_trail.here());
    m_shown = m_trail.here();
    m_all = std::move(listing.entries);
    filterAgain(same);
    if (m_readAgain)
    {
        list(true);
    }
}

void FilesWindow::filterAgain(bool keep)
{
    const Filter filter(utf8To16Lossy(m_typed));
    std::vector<Entry> entries;
    if (filter.empty())
    {
        entries = m_all;
    }
    else
    {
        std::ranges::copy_if(m_all, std::back_inserter(entries),
                             [&](const Entry& entry) { return filter.matches(entry.name); });
    }
    m_ui->global<Files>().set_found(!filter.empty());
    show(std::move(entries), keep);
}

void FilesWindow::show(std::vector<Entry> entries, bool keep)
{
    // What was chosen is found again by its name.
    std::vector<std::wstring> names;
    std::wstring current;
    if (keep && !m_found)
    {
        for (const std::size_t index : m_selection.all())
        {
            names.push_back(m_entries[index].name);
        }
        if (const auto at = m_selection.current(); at && *at < m_entries.size())
        {
            current = m_entries[*at].name;
        }
    }
    std::wstring renaming;
    if (m_renaming >= 0 && static_cast<std::size_t>(m_renaming) < m_entries.size())
    {
        renaming = m_entries[static_cast<std::size_t>(m_renaming)].name;
    }
    m_entries = std::move(entries);
    m_selection.reset(m_entries.size());
    const auto& files = m_ui->global<Files>();
    files.set_hovered(-1);
    files.set_target(-1);
    files.set_count(static_cast<int>(m_entries.size()));
    if (!keep)
    {
        m_ui->invoke_scroll_to(0, false);
    }

    // What is new and wanted; until the list has it, what was chosen stays so.
    std::set<std::wstring> wanted;
    for (const std::wstring& name : m_pick)
    {
        wanted.insert(pathKey(name));
    }
    std::set<std::wstring> before;
    for (const std::wstring& name : names)
    {
        before.insert(pathKey(name));
    }
    std::vector<std::size_t> still;
    std::vector<std::size_t> indices;
    std::optional<std::size_t> at;
    std::optional<std::size_t> named;
    int stillRenaming = -1;
    for (std::size_t i = 0; i < m_entries.size(); ++i)
    {
        const std::wstring& name = m_entries[i].name;
        if (!wanted.empty() && wanted.contains(pathKey(name)))
        {
            indices.push_back(i);
        }
        if (!before.empty() && before.contains(pathKey(name)))
        {
            still.push_back(i);
        }
        if (!current.empty() && name == current)
        {
            at = i;
        }
        if (!m_renameNext.empty() && samePath(name, m_renameNext))
        {
            named = i;
        }
        if (!renaming.empty() && name == renaming)
        {
            stillRenaming = static_cast<int>(i);
        }
    }
    const bool picking = !indices.empty();
    if (!picking)
    {
        indices = std::move(still);
    }
    if (at)
    {
        m_selection.move(*at, true, false); // the keyboard, before the others are chosen
    }
    if (!indices.empty())
    {
        m_selection.choose(indices);
        if (at && !picking)
        {
            m_selection.move(*at, true, false);
        }
        if (picking)
        {
            m_pick.clear();
            reveal(indices.front(), false);
        }
    }
    m_renaming = stillRenaming;
    files.set_renaming(stillRenaming);
    showCells();
    if (named)
    {
        m_renameNext.clear();
        rename(*named);
    }
}

void FilesWindow::showWhere()
{
    const auto& files = m_ui->global<Files>();
    const std::wstring& here = m_trail.here();
    files.set_here(shared(here));
    files.set_can_back(m_trail.canBack());
    files.set_can_forward(m_trail.canForward());
    files.set_can_up(!here.empty());
    std::string what = here.empty() ? "home" : "";
    std::wstring title;
    for (const KnownPlace& place : m_app.places().known)
    {
        if (samePath(place.path, here))
        {
            what = place.what;
        }
    }
    if (what.empty())
    {
        title = nameOf(here);
        for (const Disk& disk : m_app.places().disks)
        {
            title = samePath(disk.path, here) ? disk.name : title;
        }
    }
    files.set_what(shared(what));
    files.set_title(shared(title));
    m_ui->set_caption(title.empty() ? m_ui->global<Words>().invoke_place(shared(what)) : shared(title));
    showCrumbs();
}

void FilesWindow::showCrumbs()
{
    std::vector<rmw::files::Crumb> crumbs = crumbsOf(m_trail.here());
    // As many of the last ones as fit; "…" leads to the first that does not. (A letter takes some 8 pixels.)
    const float room = m_ui->get_path_room();
    const auto wide = [](const std::wstring& name) {
        return std::min(220.0F, (static_cast<float>(name.size()) * 7.8F) + 18) + 14;
    };
    float taken = 0;
    std::size_t first = crumbs.size();
    while (first > 0 && (taken + wide(crumbs[first - 1].name) + (first > 1 ? wide(L"…") : 0) <= room ||
                         first == crumbs.size()))
    {
        taken += wide(crumbs[--first].name);
    }
    if (first > 0 && !crumbs.empty())
    {
        crumbs[first - 1].name = L"…";
        crumbs.erase(crumbs.begin(), crumbs.begin() + static_cast<std::ptrdiff_t>(first - 1));
    }
    std::vector<::Crumb> rows;
    for (const auto& crumb : crumbs)
    {
        rows.push_back({shared(crumb.name), shared(crumb.path)});
    }
    const auto& files = m_ui->global<Files>();
    const auto shown = files.get_crumbs();
    bool same = shown && shown->row_count() == rows.size();
    for (std::size_t i = 0; same && i < rows.size(); ++i)
    {
        same = shown->row_data(i) == rows[i];
    }
    if (!same)
    {
        files.set_crumbs(std::make_shared<slint::VectorModel<::Crumb>>(std::move(rows)));
    }
}

// ---- the start page and the places at the side --------------------------------------------------

void FilesWindow::placesChanged()
{
    const Places& places = m_app.places();
    const char comma = decimalComma();
    Pictures& pictures = m_app.pictures();
    const float scale = m_ui->window().scale_factor();
    const bool home = m_trail.here().empty();
    pictures.asking(nullptr);
    const auto iconOf = [&](const std::wstring& path) -> slint::Image {
        if (!home || path.empty() || !m_attached)
        {
            return {};
        }
        Pictures::Want want;
        want.path = path;
        want.kind = Kind::Folder;
        want.dressed = true;
        want.icon = static_cast<int>(std::lround(kPlaceIcon * scale));
        const auto made = pictures.of(Pictures::keyOf(want), want);
        return made ? made->image : slint::Image();
    };
    std::vector<Place> rows{{.path = {}, .what = "home", .used = -1}};
    for (const KnownPlace& place : places.known)
    {
        rows.push_back(
            {.path = shared(place.path), .what = shared(place.what), .icon = iconOf(place.path), .used = -1});
    }
    rows.push_back({.path = "bin", .what = "bin", .used = -1});
    setRows(*m_places, std::move(rows));
    std::vector<Place> disks;
    for (const Disk& disk : places.disks)
    {
        disks.push_back({.path = shared(disk.path),
                         .what = "drive",
                         .name = shared(disk.name),
                         .icon = iconOf(disk.path),
                         .used = disk.whole == 0
                                     ? -1.0F
                                     : static_cast<float>(1.0 - (static_cast<double>(disk.free) /
                                                                 static_cast<double>(disk.whole))),
                         .room = shared(sizeText(disk.free, comma)),
                         .whole = shared(sizeText(disk.whole, comma))});
    }
    setRows(*m_disks, std::move(disks));
    showHome();
    showWhere(); // its name may be known only now
}

void FilesWindow::showHome()
{
    if (!m_trail.here().empty() || m_found)
    {
        setRows(*m_recent, {});
        return;
    }
    Pictures& pictures = m_app.pictures();
    pictures.asking(nullptr);
    std::vector<Recent> rows;
    for (const LastFile& file : m_app.places().last)
    {
        Entry entry;
        entry.name = nameOf(file.path);
        entry.modified = file.opened;
        Recent row{};
        row.name = shared(nameShown(entry));
        row.path = shared(file.path);
        row.when = shared(dateText(file.opened));
        if (m_attached)
        {
            const auto want = wantOf(file.path, entry, kRecentIcon, kRecentWidth, kRecentHeight);
            if (const auto made = pictures.of(Pictures::keyOf(want), want))
            {
                row.icon = made->image;
                row.has_icon = true;
                row.thumbnail = made->thumbnail;
            }
        }
        rows.push_back(std::move(row));
    }
    setRows(*m_recent, std::move(rows));
}

void FilesWindow::iconsChanged()
{
    m_cells->clear();
    m_cellPictures.clear();
    placesChanged();
    showCells();
}

// ---- searching ----------------------------------------------------------------------------------

void FilesWindow::search(const std::string& typed)
{
    const Filter filter(utf8To16Lossy(typed));
    if (filter.empty())
    {
        return;
    }
    stopSearch();
    std::wstring root = m_trail.here();
    if (root.empty())
    {
        // From the start page: in the person's own folder.
        wil::unique_cotaskmem_string profile;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_Profile, KF_FLAG_DEFAULT, nullptr, &profile)))
        {
            return;
        }
        root = profile.get();
    }
    const auto& files = m_ui->global<Files>();
    ++m_turn; // a list on its way is not wanted now
    m_reading = false;
    m_slow.stop();
    m_found = true;
    m_shown = root;
    files.set_found(true);
    files.set_found_all(false);
    files.set_loading(false);
    files.set_problem({});
    files.set_searching(true);
    show({}, false);
    setRows(*m_recent, {});
    m_ui->invoke_take_keys();

    m_search = std::stop_source();
    const std::uint64_t turn = ++m_searchTurn;
    const auto tell = [weak = weak_from_this(), turn](auto work) {
        slint::invoke_from_event_loop([weak, turn, work = std::move(work)]() mutable {
            if (const auto self = weak.lock(); self && self->m_found && turn == self->m_searchTurn)
            {
                work(*self);
            }
        });
    };
    m_app.aside(
        [tell, root, filter, options = m_options, stop = m_search.get_token()] {
            const SearchResult result =
                searchBelow(root, filter, options, stop, [&](std::vector<Entry> batch) {
                    tell([batch = std::move(batch)](FilesWindow& self) mutable {
                        std::ranges::move(batch, std::back_inserter(self.m_entries));
                        self.m_selection.grow(self.m_entries.size());
                        self.m_ui->global<Files>().set_count(static_cast<int>(self.m_entries.size()));
                        self.showCells();
                    });
                });
            tell([result](FilesWindow& self) {
                self.m_ui->global<Files>().set_searching(false);
                self.m_ui->global<Files>().set_found_all(result.stoppedAtLimit);
            });
        },
        false);
}

void FilesWindow::stopSearch()
{
    m_search.request_stop();
    m_ui->global<Files>().set_searching(false);
}

void FilesWindow::leaveSearch()
{
    const std::string typed = m_typed;
    stopSearch();
    ++m_searchTurn;
    m_found = false;
    m_ui->global<Files>().set_found(false);
    m_ui->global<Files>().set_found_all(false);
    m_entries.clear();
    if (m_trail.here().empty())
    {
        m_shown.clear();
        show({}, false);
        placesChanged();
        return;
    }
    list(false);
}

// ---- what it shows ------------------------------------------------------------------------------

Cells FilesWindow::cells() const
{
    return {.count = m_entries.size(),
            .columns = static_cast<std::size_t>(std::max(1, m_ui->get_cells_columns())),
            .left = m_ui->get_cells_left(),
            .top = m_ui->get_cells_above(),
            .width = std::max(1.0F, m_ui->get_cells_width()),
            .height = std::max(1.0F, m_ui->get_cells_height()),
            .gap = m_ui->get_cells_gap()};
}

std::wstring FilesWindow::pathOf(std::size_t index) const
{
    const Entry& entry = m_entries[index];
    return joined(joined(m_shown, entry.under), entry.name);
}

std::vector<std::wstring> FilesWindow::chosenPaths() const
{
    std::vector<std::wstring> paths;
    for (const std::size_t index : m_selection.all())
    {
        paths.push_back(pathOf(index));
    }
    return paths;
}

std::string FilesWindow::nameShown(const Entry& entry) const
{
    const std::wstring extension = entry.folder ? std::wstring() : extensionOf(entry.name);
    // As Windows: a shortcut never shows its ".lnk", the others when the person asked for it.
    const bool whole =
        extension.empty() || (m_options.extensions && extension != L".lnk" && extension != L".url");
    return utf16To8Lossy(whole
                             ? std::wstring_view(entry.name)
                             : std::wstring_view(entry.name).substr(0, entry.name.size() - extension.size()));
}

Pictures::Want FilesWindow::wantOf(const std::wstring& path, const Entry& entry, float icon, float width,
                                   float height) const
{
    const float scale = m_ui->window().scale_factor();
    const auto pixels = [&](float logical) { return static_cast<int>(std::lround(logical * scale)); };
    Pictures::Want want;
    want.path = path;
    want.stamp = entry.modified;
    want.kind = kindOf(entry.name, entry.folder);
    want.dressed = entry.dressed;
    want.icon = pixels(icon);
    want.width = pixels(width);
    want.height = pixels(height);
    want.corner = pixels(width > 60 ? kThumbCorner : 5.0F);
    return want;
}

void FilesWindow::showCells()
{
    if (m_gone || !m_attached || isMinimized())
    {
        return;
    }
    Pictures& pictures = m_app.pictures();
    if (m_trail.here().empty() && !m_found)
    {
        // The start page: the icons that came meanwhile.
        placesChanged();
        return;
    }
    const Cells where = cells();
    const float seen = m_ui->get_view_seen();
    const auto [first, count] = where.shown(seen, m_ui->get_view_height());
    // Each thing has a place of its own among as many as show: scrolling changes only the rows that come in.
    std::size_t spots = m_cells->row_count();
    if (count > spots)
    {
        const std::size_t wanted = (count + where.columns - 1) / where.columns * where.columns;
        for (; spots < wanted; ++spots)
        {
            m_cells->push_back(Cell{});
        }
        m_cellPictures.assign(spots, {});
    }
    const char comma = decimalComma();
    const float icon = m_ui->get_icon_side();
    const float width = m_ui->get_thumb_width();
    const float height = m_ui->get_thumb_height();
    pictures.forget(this); // what scrolled away is not waited for
    pictures.asking(this);
    std::vector<bool> used(spots, false);
    for (std::size_t index = first; index < first + count; ++index)
    {
        const std::size_t spot = index % spots;
        used[spot] = true;
        const Entry& entry = m_entries[index];
        const std::wstring path = pathOf(index);
        const auto old = m_cells->row_data(spot);
        const auto want = wantOf(path, entry, icon, width, height);
        std::wstring key = Pictures::keyOf(want);
        Cell cell{};
        cell.there = true;
        cell.index = static_cast<int>(index);
        cell.name = shared(nameShown(entry));
        cell.date = shared(dateText(entry.modified));
        cell.size = entry.folder ? slint::SharedString() : shared(sizeText(entry.size, comma));
        cell.under = shared(entry.under);
        cell.video = want.kind == Kind::Video;
        cell.chosen = m_selection.has(index);
        cell.current = m_selection.current() == index;
        cell.faint = entry.hidden || m_app.isCut(path);
        if (old && old->has_icon && m_cellPictures[spot] == key)
        {
            cell.icon = old->icon;
            cell.has_icon = true;
            cell.thumbnail = old->thumbnail;
        }
        else if (const auto made = pictures.of(key, want))
        {
            cell.icon = made->image;
            cell.has_icon = true;
            cell.thumbnail = made->thumbnail;
            m_cellPictures[spot] = std::move(key);
        }
        else if (old && old->has_icon && old->there && old->name == cell.name && old->index == cell.index)
        {
            // The same file, changed: its old picture until the new one is there.
            cell.icon = old->icon;
            cell.has_icon = true;
            cell.thumbnail = old->thumbnail;
        }
        if (!old || !(*old == cell))
        {
            m_cells->set_row_data(spot, cell);
        }
    }
    for (std::size_t spot = 0; spot < spots; ++spot)
    {
        if (!used[spot])
        {
            if (const auto old = m_cells->row_data(spot); old && old->there)
            {
                m_cells->set_row_data(spot, Cell{});
                m_cellPictures[spot].clear();
            }
        }
    }
    showCounts();
}

void FilesWindow::showCounts()
{
    const auto& files = m_ui->global<Files>();
    files.set_chosen(static_cast<int>(m_selection.count()));
    std::uint64_t size = 0;
    for (const std::size_t index : m_selection.all())
    {
        size += m_entries[index].size;
    }
    files.set_chosen_size(size == 0 ? slint::SharedString() : shared(sizeText(size, decimalComma())));
}

void FilesWindow::sortBy(SortBy by, bool descending)
{
    m_app.habits().sort = by;
    m_app.habits().descending = descending;
    m_app.keepHabits();
    const auto& files = m_ui->global<Files>();
    files.set_sort(static_cast<int>(by));
    files.set_descending(descending);
    if (m_found)
    {
        auto entries = m_entries;
        arrange(entries, by, descending);
        show(std::move(entries), false);
        return;
    }
    arrange(m_all, by, descending);
    filterAgain(true);
    m_ui->invoke_scroll_to(0, false);
}

void FilesWindow::reveal(std::size_t index, bool softly)
{
    m_ui->invoke_scroll_to(cells().reveal(index, m_ui->get_view_seen(), m_ui->get_view_height()), softly);
}

// ---- the hand -----------------------------------------------------------------------------------

void FilesWindow::pressed(float x, float y, bool control, bool shift, bool right)
{
    m_ui->global<Files>().set_menu_open(false);
    const auto index = cells().hit(x, y);
    m_press = {
        .down = true, .right = right, .control = control, .shift = shift, .x = x, .y = y, .index = index};
    if (!index)
    {
        if (!control && !shift)
        {
            m_selection.clear();
        }
    }
    else if (right)
    {
        if (!m_selection.has(*index))
        {
            m_selection.click(*index, false, false);
        }
    }
    else if (m_selection.has(*index) && !control && !shift)
    {
        // One of those chosen: all of them may be about to be carried.
        m_press.alone = m_selection.count() > 1;
    }
    else
    {
        m_selection.click(*index, control, shift);
    }
    showCells();
}

void FilesWindow::moved(float x, float y)
{
    const auto& files = m_ui->global<Files>();
    if (!m_press.down)
    {
        const auto index = cells().hit(x, y);
        const int hovered = index ? static_cast<int>(*index) : -1;
        if (files.get_hovered() != hovered)
        {
            files.set_hovered(hovered);
        }
        return;
    }
    if (m_banding)
    {
        m_bandX = x;
        m_bandY = y;
        followBand();
        return;
    }
    if (m_press.right || std::hypot(x - m_press.x, y - m_press.y) < kDragFrom)
    {
        return;
    }
    if (m_press.index)
    {
        m_press.down = false;
        m_app.outside([weak = weak_from_this()] {
            if (const auto self = weak.lock())
            {
                self->drag();
            }
        });
        return;
    }
    m_banding = true;
    m_bandX = x;
    m_bandY = y;
    m_selection.startBand(m_press.control || m_press.shift);
    files.set_hovered(-1);
    files.set_banding(true);
    followBand();
    // Held beyond an edge, what is there comes in.
    m_bandTimer.start(slint::TimerMode::Repeated, 16ms, [this] {
        const float seen = m_ui->get_view_seen();
        const float height = m_ui->get_view_height();
        const float over = m_bandY < seen            ? m_bandY - seen
                           : m_bandY > seen + height ? m_bandY - seen - height
                                                     : 0.0F;
        const float most = std::max(0.0F, cells().total() - height);
        const float to = std::clamp(seen + std::clamp(over * 0.3F, -40.0F, 40.0F), 0.0F, most);
        if (over != 0 && to != seen)
        {
            m_bandY += to - seen;
            m_ui->invoke_scroll_to(to, false);
            followBand();
        }
    });
}

void FilesWindow::followBand()
{
    const Cells where = cells();
    const float bottom = std::max(where.total(), m_ui->get_view_height());
    const float x = std::clamp(m_bandX, 0.0F, m_ui->get_view_width());
    const float y = std::clamp(m_bandY, 0.0F, bottom);
    const Box band{.x = std::min(x, m_press.x),
                   .y = std::min(y, m_press.y),
                   .width = std::abs(x - m_press.x),
                   .height = std::abs(y - m_press.y)};
    const auto& files = m_ui->global<Files>();
    files.set_band_x(band.x);
    files.set_band_y(band.y);
    files.set_band_width(band.width);
    files.set_band_height(band.height);
    m_selection.band(where.covered(band));
    showCells();
}

void FilesWindow::released(float x, float y)
{
    const Press press = std::exchange(m_press, {});
    if (std::exchange(m_banding, false))
    {
        m_bandTimer.stop();
        m_ui->global<Files>().set_banding(false);
        return;
    }
    if (!press.down)
    {
        return;
    }
    if (press.right)
    {
        menuAt(m_ui->get_view_x() + x, m_ui->get_view_y() + y - m_ui->get_view_seen());
        return;
    }
    if (press.alone && press.index)
    {
        m_selection.click(*press.index, false, false);
        showCells();
    }
}

void FilesWindow::drag()
{
    const auto paths = chosenPaths();
    HWND window = handle();
    if (paths.empty() || window == nullptr || m_dragging)
    {
        return;
    }
    m_dragging = true;
    m_ui->global<Files>().set_hovered(-1);
    ReleaseCapture();
    dragOut(window, paths);
    m_dragging = false;
    // The button went up where winit did not hear it: for it, it is still down.
    POINT at{};
    GetCursorPos(&at);
    ScreenToClient(window, &at);
    PostMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(at.x, at.y));
}

std::wstring FilesWindow::dropAt(POINT screen)
{
    const auto& files = m_ui->global<Files>();
    const std::wstring& here = m_trail.here();
    HWND window = handle();
    int target = -1;
    std::wstring folder;
    if (window != nullptr && ScreenToClient(window, &screen) != FALSE && !here.empty() &&
        samePath(here, m_shown))
    {
        const float scale = m_ui->window().scale_factor();
        const float x = (static_cast<float>(screen.x) / scale) - m_ui->get_view_x();
        const float y = (static_cast<float>(screen.y) / scale) - m_ui->get_view_y();
        const float height = m_ui->get_view_height();
        if (x >= 0 && x < m_ui->get_view_width() && y >= 0 && y < height)
        {
            // Near an edge, what is beyond it comes in.
            constexpr float kEdge = 36;
            const float seen = m_ui->get_view_seen();
            const float push = y < kEdge ? y - kEdge : y > height - kEdge ? y - height + kEdge : 0.0F;
            if (const float most = std::max(0.0F, cells().total() - height); push != 0 && most > 0)
            {
                m_ui->invoke_scroll_to(std::clamp(seen + (push * 0.4F), 0.0F, most), false);
            }
            const auto index = cells().hit(x, y + seen);
            if (index && m_entries[*index].folder && !(m_dragging && m_selection.has(*index)))
            {
                target = static_cast<int>(*index);
                folder = pathOf(*index);
            }
            else if (!m_found && files.get_problem().empty())
            {
                folder = here;
            }
        }
    }
    files.set_target(target);
    files.set_target_here(target < 0 && !folder.empty() && !m_dragging);
    return folder;
}

// ---- the keys -----------------------------------------------------------------------------------

bool FilesWindow::key(std::string_view text, bool control, bool shift, bool alt)
{
    namespace codes = slint::platform::key_codes;
    const auto is = [&](std::u8string_view code) { return text == keyText(code); };
    const auto& files = m_ui->global<Files>();
    if (alt)
    {
        if (is(codes::LeftArrow))
        {
            files.invoke_back();
        }
        else if (is(codes::RightArrow))
        {
            files.invoke_forward();
        }
        else if (is(codes::UpArrow))
        {
            up();
        }
        else if (is(codes::Return))
        {
            properties();
        }
        else
        {
            return false;
        }
        return true;
    }
    if (control)
    {
        const std::string letter = utf16To8Lossy(folded(utf8To16Lossy(text)));
        constexpr std::array<std::pair<std::string_view, std::string_view>, 9> kActs{{{"a", "select-all"},
                                                                                      {"c", "copy"},
                                                                                      {"x", "cut"},
                                                                                      {"v", "paste"},
                                                                                      {"z", "undo"},
                                                                                      {"n", "window"},
                                                                                      {"w", "close"},
                                                                                      {"l", "path"},
                                                                                      {"f", "search"}}};
        for (const auto& [name, id] : kActs)
        {
            if (letter == name)
            {
                act(letter == "n" && shift ? "new-folder" : id);
                return true;
            }
        }
    }
    if (is(codes::F2))
    {
        act("rename");
        return true;
    }
    if (is(codes::F3))
    {
        act("search");
        return true;
    }
    if (is(codes::F4))
    {
        act("path");
        return true;
    }
    if (is(codes::F5))
    {
        act("refresh");
        return true;
    }
    if (is(codes::Backspace))
    {
        files.invoke_back();
        return true;
    }
    if (is(codes::Delete))
    {
        remove(shift);
        return true;
    }
    if (is(codes::Return))
    {
        openChosen();
        return true;
    }
    if (is(codes::Escape))
    {
        if (m_ui->global<Files>().get_searching())
        {
            stopSearch();
        }
        else if (m_found || !m_typed.empty())
        {
            m_ui->invoke_empty_search();
            files.invoke_filter({});
        }
        else
        {
            m_selection.clear();
            showCells();
        }
        return true;
    }
    if (is(codes::Menu) || (shift && is(codes::F10)))
    {
        // Beside what is chosen, as the key of the menu does.
        const auto at = m_selection.current();
        const Box box =
            at && m_selection.has(*at) ? cells().at(*at) : Box{.x = 20, .y = m_ui->get_view_seen() + 20};
        menuAt(m_ui->get_view_x() + box.x + (box.width / 2),
               m_ui->get_view_y() + box.y + (box.height / 2) - m_ui->get_view_seen());
        return true;
    }
    if (m_entries.empty())
    {
        return false;
    }
    constexpr std::array<std::pair<std::u8string_view, Step>, 8> kSteps{{{codes::LeftArrow, Step::Left},
                                                                         {codes::RightArrow, Step::Right},
                                                                         {codes::UpArrow, Step::Up},
                                                                         {codes::DownArrow, Step::Down},
                                                                         {codes::PageUp, Step::PageUp},
                                                                         {codes::PageDown, Step::PageDown},
                                                                         {codes::Home, Step::First},
                                                                         {codes::End, Step::Last}}};
    for (const auto& [code, step] : kSteps)
    {
        if (is(code))
        {
            const Cells where = cells();
            const auto page = static_cast<std::size_t>(m_ui->get_view_height() / where.height);
            const std::size_t to = stepped(where, m_selection.current(), step, page);
            m_selection.move(to, control, shift);
            reveal(to, false);
            showCells();
            return true;
        }
    }
    if (text == " " && m_typing.empty())
    {
        if (const auto at = m_selection.current())
        {
            m_selection.click(*at, control, false);
            showCells();
        }
        return true;
    }
    if (!control && !text.empty() && static_cast<unsigned char>(text[0]) >= 0x20 && text[0] != 0x7F &&
        !text.starts_with("\xEF\x9C")) // U+F700...: the keys that are no letters
    {
        type(text);
        return true;
    }
    return false;
}

void FilesWindow::type(std::string_view text)
{
    const std::uint64_t now = GetTickCount64();
    if (now - m_typedAt > kTypingPause)
    {
        m_typing.clear();
    }
    m_typedAt = now;
    const bool again = m_typing == text; // the same letter once more: the next one with it
    if (!again)
    {
        m_typing += text;
    }
    const std::size_t from =
        m_selection.current().value_or(0) + (again || m_typing.size() == text.size() ? 1 : 0);
    if (const auto to = jumpTo(m_entries, utf8To16Lossy(m_typing), from))
    {
        m_selection.move(*to, false, false);
        reveal(*to, false);
        showCells();
    }
}

// ---- acts ---------------------------------------------------------------------------------------

std::string FilesWindow::what(const std::vector<std::wstring>& files) const
{
    return files.size() == 1 ? utf16To8Lossy(nameOf(files.front()))
                             : text(m_ui->global<Words>().invoke_items(static_cast<int>(files.size())));
}

void FilesWindow::act(std::string_view id)
{
    const auto paths = chosenPaths();
    const std::wstring& here = m_trail.here();
    if (id == "open")
    {
        openChosen();
    }
    else if (id == "open-window")
    {
        m_app.open(paths.empty() ? here : paths.front());
    }
    else if (id == "window")
    {
        m_app.open(here);
    }
    else if (id == "close")
    {
        close();
    }
    else if (id == "path")
    {
        m_ui->invoke_edit_path();
    }
    else if (id == "search")
    {
        m_ui->invoke_take_search();
    }
    else if (id == "open-with" && paths.size() == 1)
    {
        m_app.aside([path = paths.front(), owner = handle()] {
            const OPENASINFO info{path.c_str(), nullptr, OAIF_EXEC | OAIF_ALLOW_REGISTRATION};
            [[maybe_unused]] const HRESULT asked = SHOpenWithDialog(owner, &info);
        });
    }
    else if (id == "open-folder" && !paths.empty())
    {
        const std::wstring name = nameOf(paths.front());
        m_trail.go(parentOf(paths.front()).value_or(L""));
        arrive(name);
    }
    else if ((id == "cut" || id == "copy") && !paths.empty())
    {
        if (putOnClipboard(paths, id == "cut"))
        {
            m_app.cut(id == "cut" ? paths : std::vector<std::wstring>());
        }
        else
        {
            notice("not-copied", what(paths), true);
        }
    }
    else if (id == "paste")
    {
        paste();
    }
    else if (id == "copy-path" && !paths.empty())
    {
        std::wstring all;
        for (const std::wstring& path : paths)
        {
            all += (all.empty() ? L"\"" : L"\r\n\"") + path + L"\"";
        }
        if (putTextOnClipboard(all))
        {
            notice("path-copied", {}, false);
        }
    }
    else if (id == "rename" && m_selection.count() > 0)
    {
        rename(m_selection.all().front());
    }
    else if (id == "delete")
    {
        remove(false);
    }
    else if (id == "new-folder")
    {
        newFolder();
    }
    else if (id == "select-all")
    {
        m_selection.chooseAll();
        showCells();
    }
    else if (id == "undo")
    {
        m_app.undo(weak_from_this(), handle());
    }
    else if (id == "refresh")
    {
        m_options = folderOptions();
        m_app.readPlaces();
        refresh();
    }
    else if (id == "explorer")
    {
        // Windows' own window of it, asked for by name.
        m_app.aside([path = paths.empty() ? here : paths.front(), inside = paths.empty()] {
            const std::wstring words = (inside ? L"\"" : L"/select,\"") + path + L"\"";
            ShellExecuteW(nullptr, L"open", L"explorer.exe", words.c_str(), nullptr, SW_SHOWNORMAL);
        });
    }
    else if (id == "properties")
    {
        properties();
    }
    else if (id.starts_with("sort-"))
    {
        const auto& habits = m_app.habits();
        if (id == "sort-up" || id == "sort-down")
        {
            sortBy(habits.sort, id == "sort-down");
        }
        else
        {
            const auto by = static_cast<SortBy>(std::clamp(id.back() - '0', 0, 3));
            sortBy(by, by == SortBy::Date || by == SortBy::Size);
        }
    }
}

void FilesWindow::openIndex(std::size_t index)
{
    if (index >= m_entries.size())
    {
        return;
    }
    const std::wstring path = pathOf(index);
    if (m_entries[index].folder)
    {
        go(path);
        return;
    }
    openFile(path);
}

void FilesWindow::openChosen()
{
    const auto chosen = m_selection.all();
    if (chosen.size() == 1)
    {
        openIndex(chosen.front());
        return;
    }
    for (std::size_t i = 0; i < chosen.size() && i < kOpenMost; ++i)
    {
        if (m_entries[chosen[i]].folder)
        {
            m_app.open(pathOf(chosen[i]));
        }
        else
        {
            openFile(pathOf(chosen[i]));
        }
    }
}

void FilesWindow::openFile(const std::wstring& path)
{
    m_app.aside([weak = weak_from_this(), path, owner = handle()] {
        if (const auto folder = folderOfShortcut(path))
        {
            slint::invoke_from_event_loop([weak, folder = *folder] {
                if (const auto self = weak.lock())
                {
                    self->go(folder);
                }
            });
            return;
        }
        const std::wstring folder = parentOf(path).value_or(L"");
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        info.hwnd = owner;
        info.lpFile = path.c_str();
        info.lpDirectory = folder.c_str();
        info.nShow = SW_SHOWNORMAL;
        if (ShellExecuteExW(&info) != FALSE)
        {
            return;
        }
        const DWORD error = GetLastError();
        if (error == ERROR_CANCELLED)
        {
            return;
        }
        if (error == ERROR_NO_ASSOCIATION)
        {
            // No program for it yet: Windows asks which.
            const OPENASINFO ask{path.c_str(), nullptr, OAIF_EXEC | OAIF_ALLOW_REGISTRATION};
            if (SHOpenWithDialog(owner, &ask) != E_FAIL)
            {
                return;
            }
        }
        log::warn("files: a file did not open ({})", error);
        slint::invoke_from_event_loop([weak, name = utf16To8Lossy(nameOf(path))] {
            if (const auto self = weak.lock())
            {
                self->notice("not-opened", name, true);
            }
        });
    });
}

void FilesWindow::remove(bool forGood)
{
    auto paths = chosenPaths();
    if (paths.empty() || m_trail.here().empty())
    {
        return;
    }
    // For good only through Windows' own question (Work.cpp, Act::Erase).
    Order order;
    order.act = forGood ? Act::Erase : Act::Recycle;
    order.files = std::move(paths);
    order.owner = handle();
    m_app.carryOut(std::move(order), weak_from_this());
}

void FilesWindow::paste()
{
    const std::wstring& here = m_trail.here();
    if (here.empty() || m_found)
    {
        return;
    }
    OnClipboard clipboard = takeFromClipboard();
    if (clipboard.files.empty())
    {
        return;
    }
    if (clipboard.cut)
    {
        emptyClipboard(); // once: what was cut is not there to cut again
        m_app.cut({});
    }
    carry(std::move(clipboard.files), here, clipboard.cut ? Act::Move : Act::Copy);
}

void FilesWindow::carry(std::vector<std::wstring> files, std::wstring folder, Act what)
{
    if (what == Act::Move)
    {
        // What is there already has nowhere to go.
        std::erase_if(files, [&](const std::wstring& file) {
            const auto parent = parentOf(file);
            return parent && samePath(*parent, folder);
        });
    }
    if (files.empty())
    {
        return;
    }
    Order order;
    order.act = what;
    order.files = std::move(files);
    order.folder = std::move(folder);
    m_app.carryOut(std::move(order), weak_from_this());
}

void FilesWindow::newFolder()
{
    const std::wstring& here = m_trail.here();
    if (here.empty() || m_found)
    {
        return;
    }
    if (!m_typed.empty())
    {
        m_ui->invoke_empty_search(); // or it would not show
        m_ui->global<Files>().invoke_filter({});
    }
    const std::wstring wanted = utf8To16Lossy(text(m_ui->global<Words>().invoke_new_folder_name()));
    const auto taken = [&](const std::wstring& name) {
        return std::ranges::any_of(m_all, [&](const Entry& entry) { return samePath(entry.name, name); });
    };
    std::wstring name = wanted;
    for (int i = 2; taken(name); ++i)
    {
        name = std::format(L"{} ({})", wanted, i);
    }
    Order order;
    order.act = Act::NewFolder;
    order.folder = here;
    order.name = name;
    // No owner: as it ends, the keyboard would leave the window for a moment, and the next name being written
    // would be taken for left.
    m_app.carryOut(std::move(order), weak_from_this());
}

void FilesWindow::rename(std::size_t index)
{
    if (index >= m_entries.size())
    {
        return;
    }
    m_selection.click(index, false, false);
    reveal(index, false);
    showCells();
    const Entry& entry = m_entries[index];
    const auto& files = m_ui->global<Files>();
    m_renaming = static_cast<int>(index);
    files.set_rename_problem({});
    files.set_rename_text(shared(entry.name));
    // Slint counts in bytes of UTF-8.
    const std::wstring_view stem =
        std::wstring_view(entry.name).substr(0, stemLength(entry.name, entry.folder));
    files.set_rename_stem(static_cast<int>(utf16To8Lossy(stem).size()));
    files.set_renaming(m_renaming);
}

void FilesWindow::renamed(const std::string& typed, bool left)
{
    if (m_renaming < 0 || static_cast<std::size_t>(m_renaming) >= m_entries.size())
    {
        return; // answered already: the box goes, and it is left as it goes
    }
    if (left && (GetForegroundWindow() != handle() || IsWindowEnabled(handle()) == FALSE))
    {
        return; // it is the window that was left, not the box: it goes on when the person comes back
    }
    const auto index = static_cast<std::size_t>(m_renaming);
    std::wstring name = utf8To16Lossy(typed);
    while (!name.empty() && name.front() == L' ')
    {
        name.erase(name.begin());
    }
    while (!name.empty() && name.back() == L' ')
    {
        name.pop_back();
    }
    const auto& files = m_ui->global<Files>();
    const auto over = [&] {
        m_renaming = -1;
        files.set_renaming(-1);
        if (!left)
        {
            m_ui->invoke_take_keys();
        }
    };
    const std::wstring old = m_entries[index].name;
    if (name == old)
    {
        over();
        return;
    }
    const std::wstring path = pathOf(index);
    const NameProblem problem = nameProblem(name);
    const bool there = problem == NameProblem::None && !samePath(name, old) &&
                       isThere(joined(parentOf(path).value_or(L""), name));
    if (problem != NameProblem::None || there)
    {
        if (left)
        {
            over(); // nobody is writing in it any more: the name stays
            return;
        }
        constexpr std::array<std::string_view, 6> kProblems{"",         "empty",  "character",
                                                            "reserved", "ending", "long"};
        files.set_rename_problem(
            {there ? std::string_view("there") : kProblems.at(static_cast<std::size_t>(problem))});
        return;
    }
    over();
    Order order;
    m_pick = {name}; // it stays chosen under the new one, whoever lists it first
    order.act = Act::Rename;
    order.files = {path};
    order.name = name;
    // No owner: as it ends, the keyboard would leave the window for a moment, and the next name being written
    // would be taken for left.
    m_app.carryOut(std::move(order), weak_from_this());
}

void FilesWindow::workDone(const Order& order, const Outcome& outcome)
{
    if (m_gone)
    {
        return;
    }
    if (order.act == Act::Rename && outcome.done.items.empty())
    {
        m_pick.clear();
    }
    // What is new here is chosen once the list has it.
    std::vector<std::wstring> made;
    for (const auto& [from, to] : outcome.done.items)
    {
        const auto parent = parentOf(to);
        if (parent && samePath(*parent, m_trail.here()))
        {
            made.push_back(nameOf(to));
        }
    }
    if (!made.empty() && !m_found)
    {
        m_pick = std::move(made);
        if (order.act == Act::NewFolder)
        {
            m_renameNext = m_pick.front();
        }
        refresh();
    }
    if (m_found && !outcome.done.items.empty())
    {
        // Found by a search: the list is not read again, so what became of each is told here.
        for (const auto& [from, to] : outcome.done.items)
        {
            const auto at = std::ranges::find_if(m_entries, [&](const Entry& entry) {
                return samePath(joined(joined(m_shown, entry.under), entry.name), from);
            });
            if (at == m_entries.end())
            {
                continue;
            }
            if (order.act == Act::Rename)
            {
                at->name = nameOf(to);
            }
            else if (order.act == Act::Recycle || order.act == Act::Erase || order.act == Act::Move)
            {
                m_entries.erase(at);
            }
        }
        m_selection.reset(m_entries.size());
        m_ui->global<Files>().set_count(static_cast<int>(m_entries.size()));
        showCells();
    }

    std::vector<std::wstring> about;
    for (const auto& [from, to] : outcome.done.items)
    {
        about.push_back(from.empty() ? to : from);
    }
    struct Say
    {
        std::string_view good;
        std::string_view bad;
    };
    const Say say = [&]() -> Say {
        switch (order.act)
        {
        case Act::Copy:
        case Act::Link:
            return {"copied", "not-copied"};
        case Act::Move:
            return {"moved", "not-moved"};
        case Act::Recycle:
            return {"deleted", "not-deleted"};
        case Act::Erase:
            return {"erased", "not-deleted"};
        case Act::Rename:
            return {"", "not-renamed"};
        case Act::NewFolder:
            return {"", "not-made"};
        case Act::Undo:
            return {"undone", "not-undone"};
        }
        return {};
    }();
    if (outcome.failed)
    {
        notice(say.bad, what(order.files), true);
    }
    else if (!say.good.empty() && (!about.empty() || (order.act == Act::Undo && !outcome.cancelled)))
    {
        // For good or not: a file too large for the bin is gone after Windows' question, and does not come
        // back.
        const bool gone = order.act == Act::Recycle && outcome.done.recycled.empty();
        notice(gone ? "erased" : say.good, what(about), false, outcome.done.canUndo() && !gone);
    }
}

void FilesWindow::properties()
{
    auto paths = chosenPaths();
    if (paths.empty() && !m_trail.here().empty())
    {
        paths.push_back(m_trail.here());
    }
    if (paths.empty())
    {
        return;
    }
    // Windows' own window, which lives on a thread the shell makes for it.
    m_app.outside([paths = std::move(paths), owner = handle()] {
        if (paths.size() == 1)
        {
            SHObjectProperties(owner, SHOP_FILEPATH, paths.front().c_str(), nullptr);
        }
        else if (const auto data = dataOf(paths))
        {
            SHMultiFileProperties(data.get(), 0);
        }
    });
}

// ---- the menus ----------------------------------------------------------------------------------

void FilesWindow::menuAt(float x, float y)
{
    const auto chosen = m_selection.all();
    const bool inFolder = !m_trail.here().empty() && !m_found;
    std::vector<MenuRow> rows;
    const auto add = [&](std::string_view id, bool enabled = true) {
        rows.push_back({shared(id), enabled, false});
    };
    if (chosen.empty())
    {
        if (!inFolder)
        {
            return;
        }
        add("new-folder");
        add("paste", clipboardHasFiles());
        add("undo", m_app.canUndo());
        add("");
        add("select-all", !m_entries.empty());
        add("refresh");
        add("");
        add("explorer");
        add("properties");
        openMenu(std::move(rows), x, y);
        return;
    }
    const bool one = chosen.size() == 1;
    const bool folder = one && m_entries[chosen.front()].folder;
    add("open");
    if (folder)
    {
        add("open-window");
    }
    else if (one)
    {
        add("open-with");
    }
    if (one && m_found)
    {
        add("open-folder");
    }
    add("");
    add("cut");
    add("copy");
    if (inFolder)
    {
        add("paste", clipboardHasFiles());
    }
    add("");
    add("rename", one);
    add("delete");
    add("copy-path");
    add("");
    if (one)
    {
        add("explorer");
    }
    add("properties");
    openMenu(std::move(rows), x, y);
}

void FilesWindow::sortMenu(float x, float y)
{
    const Habits& habits = m_app.habits();
    std::vector<MenuRow> rows;
    for (int i = 0; i < 4; ++i)
    {
        rows.push_back({shared(std::format("sort-{}", i)), true, static_cast<int>(habits.sort) == i});
    }
    rows.push_back({"", true, false});
    rows.push_back({"sort-up", true, !habits.descending});
    rows.push_back({"sort-down", true, habits.descending});
    openMenu(std::move(rows), x, y);
}

void FilesWindow::openMenu(std::vector<MenuRow> rows, float x, float y)
{
    const auto& files = m_ui->global<Files>();
    files.set_menu(std::make_shared<slint::VectorModel<MenuRow>>(std::move(rows)));
    files.set_menu_x(x);
    files.set_menu_y(y);
    files.set_menu_open(true);
    m_ui->invoke_take_menu();
}

} // namespace rmw::files
