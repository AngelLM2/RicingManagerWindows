#include "FilesApp.hpp"

#include "Carry.hpp"
#include "FilesWindow.hpp"
#include "Shell.hpp"
#include "Trim.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/base/Utf.hpp"
#include "rmw/client/CoreClient.hpp"
#include "rmw/json/Json.hpp"
#include "rmw/json/Value.hpp"
#include "rmw/platform/FileSystem.hpp"
#include "rmw/settings/Model.hpp"

#include <shlobj.h>
#include <wil/com.h>

#include <commctrl.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <future>
#include <span>
#include <utility>

namespace rmw::files
{
namespace
{

namespace fs = std::filesystem;
using namespace std::chrono_literals;
using json::Json;

constexpr UINT kOutside = WM_APP + 1;
constexpr UINT kShellNote = WM_APP + 2;
constexpr std::size_t kDoneMost = 30;
constexpr std::uint64_t kHabitsMaxBytes = 64U << 10U;
constexpr std::size_t kLastFiles = 12;

slint::Color colorOf(const domain::Color& color)
{
    return slint::Color::from_argb_uint8(color.a, color.r, color.g, color.b);
}

// As the settings window wears it (SettingsApp.cpp, lookOf): each window has its own Look of the same theme.
Look lookOf(const settings::Theme& theme)
{
    Look look{};
    look.dark = theme.dark;
    look.bg = colorOf(theme.background);
    look.panel = colorOf(theme.panel).with_alpha(0.72F); // the color behind it shows through
    look.sheet = colorOf(theme.panel);
    look.line = colorOf(theme.line);
    look.ink = colorOf(theme.ink);
    look.dim = colorOf(theme.dim);
    look.accent = colorOf(theme.accent);
    look.on = colorOf(theme.onAccent);
    look.accent2 = colorOf(theme.accent2);
    look.accent3 = colorOf(theme.accent3);
    look.alert = colorOf(theme.alert);
    return look;
}

fs::path habitsFile(const fs::path& dataDirectory)
{
    return dataDirectory / L"files.json";
}

Json readHabits(const fs::path& dataDirectory)
{
    const auto bytes = platform::readFileLimited(habitsFile(dataDirectory), kHabitsMaxBytes);
    if (!bytes)
    {
        return Json::object();
    }
    auto parsed = json::parse(std::string_view(reinterpret_cast<const char*>(bytes->data()), bytes->size()),
                              {.maxBytes = kHabitsMaxBytes});
    return parsed && parsed->is_object() ? std::move(*parsed) : Json::object();
}

// The look that is on, as the core says it ("": none). Nothing when it does not run, or does not answer: it
// is not started for this.
Result<std::wstring> askedLook(const fs::path& dataDirectory, std::chrono::milliseconds patience)
{
    client::CoreClient core(dataDirectory);
    if (auto connected = core.connect(false); !connected)
    {
        return std::unexpected(std::move(connected.error()));
    }
    const auto status = core.call("status.get", Json::object(), patience);
    if (!status)
    {
        return std::unexpected(status.error());
    }
    return utf8To16Lossy(json::stringOr(json::memberOr(*status, "rice", Json::object()), "current", ""));
}

settings::Theme themeIn(const std::wstring& rice, bool dark)
{
    if (!rice.empty())
    {
        if (const auto loaded = settings::loadRice(rice))
        {
            return settings::themeOf(loaded->rice, dark);
        }
        else
        {
            log::warn("files: the look {} does not read: {}",
                      utf16To8Lossy(fs::path(rice).filename().native()), loaded.error().toString());
        }
    }
    return settings::themeOf({}, dark);
}

// The winit window its loop listens on counts as visible, and who asks a program to close may ask that one:
// closed, the loop would go deaf (SettingsApp.cpp tells the story). Asked there, all the windows close.
LRESULT CALLBACK loopProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR app)
{
    if (message == WM_CLOSE)
    {
        reinterpret_cast<FilesApp*>(app)->closeAll(); // NOLINT(performance-no-int-to-ptr)
        return 0;
    }
    return DefSubclassProc(window, message, wParam, lParam);
}

} // namespace

slint::SharedString shared(std::wstring_view text)
{
    return shared(std::string_view(utf16To8Lossy(text)));
}

slint::SharedString shared(std::string_view text)
{
    return {text};
}

struct FilesApp::Access
{
    static LRESULT CALLBACK proc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            const auto* create =
                reinterpret_cast<const CREATESTRUCTW*>(lParam); // NOLINT(performance-no-int-to-ptr)
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
            return TRUE;
        }
        // NOLINTNEXTLINE(performance-no-int-to-ptr): what WM_NCCREATE put there
        auto* const app = reinterpret_cast<FilesApp*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        try
        {
            if (app != nullptr && app->m_running)
            {
                if (const auto answer = handle(*app, message, lParam))
                {
                    return *answer;
                }
            }
        }
        catch (const std::exception& e)
        {
            log::error("files: {}", e.what());
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    static std::optional<LRESULT> handle(FilesApp& app, UINT message, LPARAM lParam)
    {
        switch (message)
        {
        case kOutside:
            while (!app.m_outside.empty())
            {
                const auto work = std::move(app.m_outside.front());
                app.m_outside.pop_front();
                work();
            }
            return 0;
        case kShellNote:
            if (lParam == SHCNE_ASSOCCHANGED)
            {
                app.iconsChanged();
                app.lookAgain(); // a look that goes on says this too
            }
            else
            {
                app.readPlaces(); // a disk came or went
            }
            return 0;
        case WM_CLIPBOARDUPDATE:
            app.clipboardChanged();
            return 0;
        case WM_COPYDATA: {
            const auto* data =
                reinterpret_cast<const COPYDATASTRUCT*>(lParam); // NOLINT(performance-no-int-to-ptr)
            if (data == nullptr || data->dwData != kOpenMessage ||
                data->cbData > kPathMaxChars * sizeof(wchar_t) || data->cbData % sizeof(wchar_t) != 0)
            {
                return 0;
            }
            std::wstring folder(data->cbData / sizeof(wchar_t), L'\0');
            if (!folder.empty())
            {
                std::memcpy(folder.data(), data->lpData, data->cbData);
            }
            slint::invoke_from_event_loop([&app, folder = std::move(folder)] { app.open(folder); });
            return TRUE;
        }
        default:
            return std::nullopt;
        }
    }
};

template <class Each>
void FilesApp::eachWindow(Each each)
{
    const auto windows = m_windows; // one may close meanwhile
    for (const auto& window : windows)
    {
        each(*window);
    }
}

FilesApp::FilesApp(fs::path dataDirectory)
    : m_dataDirectory(std::move(dataDirectory))
    , m_look(lookOf(settings::themeOf({}, settingsapp::windowsUsesDarkApps())))
    , m_pictures([this] {
        eachWindow([](FilesWindow& window) { window.showCells(); });
        rest();
    })
{
    const Json habits = readHabits(m_dataDirectory);
    m_habits.asList = json::boolOr(habits, "list", false);
    m_habits.sort = static_cast<SortBy>(std::clamp<std::int64_t>(json::intOr(habits, "sort", 0), 0, 3));
    m_habits.descending = json::boolOr(habits, "descending", false);
    m_lastRice = utf8To16Lossy(json::stringOr(habits, "rice", ""));

    WNDCLASSEXW type{};
    type.cbSize = sizeof(type);
    type.lpfnWndProc = &Access::proc;
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpszClassName = kMessageWindowClass;
    RegisterClassExW(&type);
    m_messages.reset(CreateWindowExW(0, kMessageWindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                     type.hInstance, this));
    if (!m_messages)
    {
        log::warn("files: no window for messages ({})", GetLastError());
        return;
    }
    // A program of a lower integrity does not get to open windows here (UIPI stops it already).
    AddClipboardFormatListener(m_messages.get());
    SHChangeNotifyEntry everywhere{};
    everywhere.fRecursive = TRUE;
    wil::unique_cotaskmem_ptr<ITEMIDLIST> desktop;
    if (SUCCEEDED(SHGetKnownFolderIDList(FOLDERID_Desktop, 0, nullptr, wil::out_param(desktop))))
    {
        const ITEMIDLIST root{};
        everywhere.pidl = &root;
        m_shellNotes = SHChangeNotifyRegister(m_messages.get(), SHCNRF_ShellLevel,
                                              SHCNE_ASSOCCHANGED | SHCNE_DRIVEADD | SHCNE_DRIVEREMOVED |
                                                  SHCNE_MEDIAINSERTED | SHCNE_MEDIAREMOVED,
                                              kShellNote, 1, &everywhere);
    }
}

FilesApp::~FilesApp()
{
    if (m_shellNotes != 0)
    {
        SHChangeNotifyDeregister(m_shellNotes);
    }
}

bool FilesApp::speaksPortuguese() const
{
    std::string language;
    if (const auto settings = settings::loadSettings(m_dataDirectory, {}))
    {
        language = settings->language;
    }
    else if (const auto bytes = platform::readFileLimited(settings::settingsFile(m_dataDirectory), 1U << 20U))
    {
        // Something else in it does not read here (a plugin's action, which only the core knows).
        const std::string_view text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
        language = text.find("language = \"pt-BR\"") != std::string_view::npos ? domain::kLanguagePortuguese
                   : text.find("language = \"en\"") != std::string_view::npos  ? domain::kLanguageEnglish
                                                                               : std::string_view();
    }
    return language == domain::kLanguagePortuguese ||
           (language.empty() && settingsapp::windowsSpeaksPortuguese());
}

void FilesApp::open(const std::wstring& folder)
{
    std::wstring there;
    std::string problem;
    if (!folder.empty())
    {
        // What another program asked for, or the command line: a plain path, or the start page and why.
        if (const auto path = plainPath(folder))
        {
            there = *path;
        }
        else
        {
            problem = "not-a-path";
            log::warn("files: asked for something that is not a folder's path");
        }
    }
    if (!m_lookThread.joinable())
    {
        firstLook();
    }
    auto window = FilesWindow::create(*this);
    if (m_windows.empty())
    {
        slint::select_bundled_translation(speaksPortuguese() ? "pt_BR" : "");
    }
    m_windows.push_back(window);
    if (!m_lookThread.joinable())
    {
        // Not before there is a window: Slint starts on the thread that first asks something of it, and when
        // it was this one, the process ended there.
        m_lookThread = std::jthread([this](const std::stop_token& stop) { watchLook(stop); });
    }
    window->show(there);
    if (!problem.empty())
    {
        window->notice(problem, utf16To8Lossy(folder.substr(0, 120)), true);
    }
    log::info("files: window {} open", m_windows.size());
    readPlaces();
    lookAgain();
}

void FilesApp::run()
{
    m_running = true;
    slint::invoke_from_event_loop([this] {
        EnumThreadWindows(
            GetCurrentThreadId(),
            [](HWND window, LPARAM app) -> BOOL {
                std::array<wchar_t, 64> name{};
                GetClassNameW(window, name.data(), static_cast<int>(name.size()));
                if (std::wstring_view(name.data()) == L"Winit Thread Event Target")
                {
                    SetWindowSubclass(window, &loopProc, 1, static_cast<DWORD_PTR>(app));
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(this));
    });
    slint::run_event_loop(slint::EventLoopMode::RunUntilQuit);
    m_running = false;
    OleFlushClipboard(); // what was copied stays there to paste, after this process
}

void FilesApp::closeAll()
{
    eachWindow([](FilesWindow& window) { window.close(); });
}

void FilesApp::closed(const FilesWindow* window)
{
    std::erase_if(m_windows, [&](const auto& one) { return one.get() == window; });
    rest();
    leaveIfDone();
}

void FilesApp::leaveIfDone()
{
    // A copy that is still going keeps the process, with Windows' own window of its progress.
    if (m_windows.empty() && m_busy == 0)
    {
        slint::quit_event_loop();
    }
}

void FilesApp::keepHabits()
{
    std::wstring rice;
    {
        const std::scoped_lock lock(m_lookMutex);
        rice = m_lastRice;
    }
    const std::string text = json::dumpPretty(Json{{"list", m_habits.asList},
                                                   {"sort", static_cast<int>(m_habits.sort)},
                                                   {"descending", m_habits.descending},
                                                   {"rice", utf16To8Lossy(rice)}});
    if (auto written = platform::writeFileAtomic(habitsFile(m_dataDirectory), std::as_bytes(std::span(text)),
                                                 platform::Durability::Cached);
        !written)
    {
        log::warn("files: cannot keep how the windows were left: {}", written.error().toString());
    }
}

// ---- the look -----------------------------------------------------------------------------------

void FilesApp::lookAgain()
{
    {
        const std::scoped_lock lock(m_lookMutex);
        m_lookAsked = 3;
    }
    m_lookWake.notify_one();
}

void FilesApp::wear(const settings::Theme& theme)
{
    m_look = lookOf(theme);
    eachWindow([&](FilesWindow& window) { window.wear(m_look); });
}

void FilesApp::firstLook()
{
    std::wstring rice;
    {
        const std::scoped_lock lock(m_lookMutex);
        rice = m_lastRice;
    }
    const bool known = !rice.empty();
    if (!known)
    {
        // Never told yet: the core says, if it does so soon. On a thread that is not waited for after that.
        auto answer = std::make_shared<std::promise<std::wstring>>();
        auto told = answer->get_future();
        std::thread([answer, folder = m_dataDirectory] {
            answer->set_value(askedLook(folder, 600ms).value_or(std::wstring()));
        }).detach();
        if (told.wait_for(700ms) == std::future_status::ready)
        {
            rice = told.get();
        }
    }
    m_look = lookOf(themeIn(rice, settingsapp::windowsUsesDarkApps()));
    log::info("files: born in the look {} ({})",
              rice.empty() ? "of none" : utf16To8Lossy(fs::path(rice).filename().native()),
              known ? "the last one known" : "as the core says");
}

void FilesApp::watchLook(const std::stop_token& stop)
{
    std::optional<settings::Theme> worn;
    std::wstring rice;
    fs::file_time_type written{};
    std::string silence; // why the core does not say, once
    bool dark = false;
    while (!stop.stop_requested())
    {
        std::wstring current;
        {
            std::unique_lock lock(m_lookMutex);
            if (!m_lookWake.wait(lock, stop, [this] { return m_lookAsked > 0; }))
            {
                return;
            }
            --m_lookAsked;
            current = m_lastRice;
        }
        if (auto asked = askedLook(m_dataDirectory, 5s))
        {
            current = std::move(*asked);
            silence.clear();
        }
        else if (std::string why = asked.error().toString(); why != silence)
        {
            log::info("files: the core does not say which look is on, so the last one known stays: {}", why);
            silence = std::move(why);
        }
        std::error_code ec;
        const auto changed = current.empty() ? fs::file_time_type{}
                                             : fs::last_write_time(fs::path(current) / L"rice.toml", ec);
        const bool darkNow = settingsapp::windowsUsesDarkApps();
        if (!worn || current != rice || changed != written || dark != darkNow)
        {
            rice = current;
            written = changed;
            dark = darkNow;
            if (const settings::Theme theme = themeIn(rice, dark); worn != theme)
            {
                worn = theme;
                log::info("files: wears the look {}",
                          rice.empty() ? "of none" : utf16To8Lossy(fs::path(rice).filename().native()));
                slint::invoke_from_event_loop([this, theme] { wear(theme); });
            }
            const std::scoped_lock lock(m_lookMutex);
            if (std::exchange(m_lastRice, current) != current)
            {
                slint::invoke_from_event_loop([this] { keepHabits(); });
            }
        }
        // Again a moment later: Windows tells of a change while the look is still going on.
        std::unique_lock lock(m_lookMutex);
        [[maybe_unused]] const bool woken = m_lookWake.wait_for(
            lock, stop, 1500ms, [this, asked = m_lookAsked] { return m_lookAsked > asked; });
    }
}

// ---- the places ---------------------------------------------------------------------------------

void FilesApp::readPlaces()
{
    if (std::exchange(m_readingPlaces, true))
    {
        return;
    }
    aside(
        [this] {
            Places places{.known = knownPlaces(), .disks = disks(), .last = lastFiles(kLastFiles)};
            slint::invoke_from_event_loop([this, places = std::move(places)]() mutable {
                m_readingPlaces = false;
                m_places = std::move(places);
                eachWindow([](FilesWindow& window) { window.placesChanged(); });
            });
        },
        false);
}

void FilesApp::iconsChanged()
{
    m_pictures.clear();
    eachWindow([](FilesWindow& window) { window.iconsChanged(); });
}

// ---- work ---------------------------------------------------------------------------------------

void FilesApp::outOfSight()
{
    if (std::ranges::all_of(m_windows, [](const auto& window) { return window->isMinimized(); }))
    {
        m_pictures.clear();
    }
    rest();
}

void FilesApp::rest()
{
    m_resting.start(slint::TimerMode::SingleShot, 2s, [] { barapp::giveBackMemory(); });
}

void FilesApp::outside(std::function<void()> work)
{
    m_outside.push_back(std::move(work));
    PostMessageW(m_messages.get(), kOutside, 0, 0);
}

void FilesApp::aside(std::function<void()> work, bool matters)
{
    m_busy += matters ? 1 : 0;
    const auto over = [this, matters] {
        m_busy -= matters ? 1 : 0;
        leaveIfDone();
    };
    try
    {
        std::thread([work = std::move(work), over] {
            {
                const HRESULT ole = OleInitialize(nullptr);
                try
                {
                    work();
                }
                catch (const std::exception& e)
                {
                    log::error("files: {}", e.what());
                }
                if (SUCCEEDED(ole))
                {
                    OleUninitialize();
                }
            }
            slint::invoke_from_event_loop(over);
        }).detach();
    }
    catch (const std::system_error& e)
    {
        log::error("files: no thread: {}", e.what());
        slint::invoke_from_event_loop(over);
    }
}

void FilesApp::carryOut(Order order, std::weak_ptr<FilesWindow> who)
{
    aside([this, order = std::move(order), who = std::move(who)] {
        Outcome outcome = files::carryOut(order);
        if (outcome.failed)
        {
            log::warn("files: act {} did not go well: {:#x}", static_cast<int>(order.act),
                      static_cast<unsigned long>(outcome.result));
        }
        slint::invoke_from_event_loop([this, order, outcome = std::move(outcome), who]() mutable {
            finished(order, std::move(outcome), who);
        });
    });
}

void FilesApp::finished(const Order& order, Outcome outcome, const std::weak_ptr<FilesWindow>& who)
{
    if (outcome.done.canUndo())
    {
        m_done.push_back(outcome.done);
        if (m_done.size() > kDoneMost)
        {
            m_done.erase(m_done.begin());
        }
    }
    eachWindow([&](FilesWindow& window) { window.refresh(); });
    if (const auto window = who.lock())
    {
        window->workDone(order, outcome);
    }
}

void FilesApp::undo(const std::weak_ptr<FilesWindow>& who, HWND owner)
{
    if (m_done.empty())
    {
        return;
    }
    Order order;
    order.act = Act::Undo;
    order.done = std::move(m_done.back());
    order.owner = owner;
    m_done.pop_back();
    carryOut(std::move(order), who);
}

// ---- what was cut -------------------------------------------------------------------------------

void FilesApp::cut(const std::vector<std::wstring>& files)
{
    m_cut.clear();
    for (const std::wstring& file : files)
    {
        m_cut.insert(pathKey(file));
    }
    eachWindow([](FilesWindow& window) { window.showCells(); });
}

bool FilesApp::isCut(const std::wstring& path) const
{
    return !m_cut.empty() && m_cut.contains(pathKey(path));
}

void FilesApp::clipboardChanged()
{
    if (!m_cut.empty() && !clipboardIsOurs())
    {
        cut({});
    }
}

} // namespace rmw::files
