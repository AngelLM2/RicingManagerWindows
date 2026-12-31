#include "TilerApp.hpp"

#include "AdminChoice.hpp"

#include "rmw/base/Log.hpp"
#include "rmw/platform/FileSystem.hpp"

#include <windows.h>

#include <windowsx.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <format>
#include <utility>

namespace rmw::tilerapp
{
namespace
{

using domain::TilingCommand;

constexpr UINT_PTR kLayoutTimer = 1;
constexpr UINT_PTR kSettleTimer = 2;
constexpr UINT_PTR kSaveTimer = 3;
constexpr UINT_PTR kPlanTimer = 4;
constexpr UINT_PTR kMonitorTimer = 5;
constexpr UINT_PTR kFocusTimer = 6;
constexpr UINT_PTR kAdoptTimer = 7;
constexpr UINT_PTR kHandTimer = 8;
constexpr UINT_PTR kCheckFocusTimer = 9;
constexpr UINT_PTR kUnbornTimer = 10;
constexpr UINT kAnimationDone = WM_APP + 31; // the Animator: every move is over
// A window that shows is tiled when it is still there a moment later: one shown for an instant (a splash,
// a system popup) moved every window twice (v1.7, seen in the Sandbox as a jolt in workspace switches: it
// lasted 18 ms). Short, so a window that opens is not seen for long where its app put it.
constexpr UINT kAdoptDelayMs = 60;
constexpr UINT kAdoptTickMs = 20;
constexpr std::uint64_t kUnbornMs = 80; // how long we look at where its app puts a new window before it shows
constexpr std::uint64_t kSwitchCalmMs = 400; // after our own switch, a window coming to the front is its echo
constexpr UINT kSettleDelayMs = 200;
constexpr UINT kAfterAnimationMs = 60;
constexpr std::int32_t kSlideMin = 8; // closer than this to its place: a window just goes there
constexpr auto kSwitchDuration = std::chrono::milliseconds(220);
constexpr auto kMoveDuration = std::chrono::milliseconds(260); // most of the way in the first third
constexpr UINT kHandTickMs = USER_TIMER_MINIMUM;               // while a window is in the hand
constexpr std::int32_t kPulled = 2;                            // pixels an edge moves to count as pulled
constexpr UINT kCheckFocusMs = 160; // Windows gives the focus to another window first, when there is one
constexpr UINT kFocusAgainMs = 60;
constexpr int kFocusTries = 3;
constexpr int kSettleRounds = 3;
constexpr UINT kAnswerMs = 50;     // an app that takes longer than this to answer is busy
constexpr UINT kFocusDelayMs = 30; // after the shows: a window still hidden takes no focus
constexpr DWORD kBeatMs = 250;
constexpr std::uint64_t kAreaCheckMs = 2000;
constexpr std::uint64_t kMaxPlanBytes = std::uint64_t{256} << 10;

TilerApp* g_app = nullptr; // the one app of this process (the WinEvent callback has no context)

std::optional<tiling::Direction> directionOf(TilingCommand command) noexcept
{
    switch (command)
    {
    case TilingCommand::FocusLeft:
    case TilingCommand::MoveLeft:
        return tiling::Direction::Left;
    case TilingCommand::FocusRight:
    case TilingCommand::MoveRight:
        return tiling::Direction::Right;
    case TilingCommand::FocusUp:
    case TilingCommand::MoveUp:
        return tiling::Direction::Up;
    case TilingCommand::FocusDown:
    case TilingCommand::MoveDown:
        return tiling::Direction::Down;
    default:
        return std::nullopt;
    }
}

bool nearly(const tiling::Rect& a, const tiling::Rect& b) noexcept
{
    return std::abs(a.left - b.left) <= 1 && std::abs(a.top - b.top) <= 1 &&
           std::abs(a.right - b.right) <= 1 && std::abs(a.bottom - b.bottom) <= 1;
}

std::uint32_t colorref(const domain::Color& color) noexcept
{
    return static_cast<std::uint32_t>(RGB(color.r, color.g, color.b));
}

struct FollowerSearch
{
    HWND owner = nullptr;
    std::vector<tiling::WindowId> found;
};

BOOL CALLBACK collectFollower(HWND window, LPARAM context)
{
    auto& search = *reinterpret_cast<FollowerSearch*>(context); // NOLINT(performance-no-int-to-ptr)
    // Its dialogs (they have a title bar); never a tooltip, a menu or a list that drops down, which
    // came back as ghosts when shown again later.
    const auto style = static_cast<DWORD>(GetWindowLongPtrW(window, GWL_STYLE));
    if (GetWindow(window, GW_OWNER) == search.owner && IsWindowVisible(window) != FALSE &&
        (style & WS_CAPTION) == WS_CAPTION)
    {
        search.found.push_back(idOf(window));
    }
    return TRUE;
}

BOOL CALLBACK collectWindow(HWND window, LPARAM context)
{
    reinterpret_cast<std::vector<HWND>*>(context)->push_back(window); // NOLINT(performance-no-int-to-ptr)
    return TRUE;
}

} // namespace

struct TilerApp::Access
{
    static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (g_app != nullptr && g_app->m_window == window)
        {
            return g_app->handle(message, wParam, lParam);
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    static void CALLBACK onEvent(HWINEVENTHOOK /*hook*/, DWORD event, HWND window, LONG object, LONG child,
                                 DWORD /*thread*/, DWORD /*time*/)
    {
        if (g_app != nullptr && window != nullptr && object == OBJID_WINDOW && child == CHILDID_SELF)
        {
            g_app->onEvent(event, window);
        }
    }
};

TilerApp::TilerApp(std::filesystem::path planFile, platform::Heartbeat& heartbeat, void* core,
                   Options options)
    : m_planFile(std::move(planFile))
    , m_windowsFile(m_planFile.parent_path() / L"windows.json")
    , m_heartbeat(&heartbeat)
    , m_core(core)
    , m_options(options)
    , m_window(makeControlWindow())
    , m_shared(options.elevated)
    , m_animator(std::make_unique<Animator>(m_window, kAnimationDone))
{
    g_app = this;
    // A tiler that ended badly left its windows hidden or out of place: back first. Those of an admin app
    // wait (in the file) for a tiler that may move them.
    m_waiting = putBackFromFile(m_windowsFile);
    if (m_options.elevated && m_window != nullptr)
    {
        // The bars (not elevated) ask for a workspace; the core asks it to leave.
        ChangeWindowMessageFilterEx(static_cast<HWND>(m_window), tiling::kGoToMessage, MSGFLT_ALLOW, nullptr);
        ChangeWindowMessageFilterEx(static_cast<HWND>(m_window), WM_CLOSE, MSGFLT_ALLOW, nullptr);
    }

    const std::array<std::pair<DWORD, DWORD>, 4> ranges = {{
        {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
        {EVENT_SYSTEM_MOVESIZESTART, EVENT_SYSTEM_MINIMIZEEND},
        {EVENT_OBJECT_CREATE, EVENT_OBJECT_HIDE},
        {EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED},
    }};
    for (const auto& [first, last] : ranges)
    {
        if (HWINEVENTHOOK hook = SetWinEventHook(first, last, nullptr, &Access::onEvent, 0, 0,
                                                 WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS))
        {
            m_hooks.push_back(hook);
        }
    }
    m_planWatch = FindFirstChangeNotificationW(m_planFile.parent_path().c_str(), FALSE,
                                               FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE);
    if (m_planWatch == INVALID_HANDLE_VALUE)
    {
        m_planWatch = nullptr;
    }
}

TilerApp::~TilerApp()
{
    try
    {
        stop();
    }
    catch (...) // NOLINT(bugprone-empty-catch): the hooks and the window must still go below
    {
    }
    m_animator.reset();
    m_keys.reset();
    for (void* hook : m_hooks)
    {
        UnhookWinEvent(static_cast<HWINEVENTHOOK>(hook));
    }
    if (m_planWatch != nullptr)
    {
        FindCloseChangeNotification(m_planWatch);
    }
    m_virtual.reset();
    if (m_window != nullptr)
    {
        DestroyWindow(static_cast<HWND>(m_window));
    }
    g_app = nullptr;
}

void* TilerApp::makeControlWindow()
{
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = &Access::windowProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = tiling::kControlClass;
    RegisterClassExW(&windowClass);
    // Top-level (not message-only): it hears the session end and the monitors change.
    return CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, tiling::kControlClass,
                           L"Ricing Manager tiler", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                           GetModuleHandleW(nullptr), nullptr);
}

TilerApp::Ending TilerApp::run()
{
    if (m_window == nullptr)
    {
        log::error("tiler: no control window ({})", GetLastError());
        return Ending::Failed;
    }
    if (!readPlan())
    {
        std::error_code ec;
        if (!std::filesystem::exists(m_planFile, ec))
        {
            log::info("tiler: no plan; nothing to do");
            return Ending::Done;
        }
        // There, but not readable yet (being written): read again on its next change, or in a moment.
        log::warn("tiler: the plan cannot be read yet; trying again");
        SetTimer(static_cast<HWND>(m_window), kPlanTimer, 500, nullptr);
    }
    log::info("tiler: running{}", m_options.elevated ? " as administrator" : "");
    while (!m_quit)
    {
        std::array<HANDLE, 3> handles{};
        DWORD count = 0;
        if (m_core != nullptr)
        {
            handles[count++] = m_core;
        }
        if (m_planWatch != nullptr)
        {
            handles[count++] = m_planWatch;
        }
        if (m_virtual && m_virtual->changed() != nullptr)
        {
            handles[count++] = m_virtual->changed();
        }
        const DWORD woke =
            MsgWaitForMultipleObjectsEx(count, handles.data(), kBeatMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        m_heartbeat->beat();
        // A bar that ends without a word gives its strip back silently: the work areas are
        // compared now and then (a few microseconds).
        if (const auto now = GetTickCount64(); now - m_lastAreaCheck >= kAreaCheckMs)
        {
            m_lastAreaCheck = now;
            if (m_desktop && monitorsNow() != m_monitors)
            {
                syncMonitors();
            }
        }
        if (woke < WAIT_OBJECT_0 + count) // WAIT_OBJECT_0 is 0
        {
            HANDLE signaled = handles[woke - WAIT_OBJECT_0];
            if (signaled == m_core)
            {
                log::info("tiler: the core is gone; every window goes back");
                break;
            }
            if (signaled == m_planWatch)
            {
                FindNextChangeNotification(m_planWatch);
                SetTimer(static_cast<HWND>(m_window), kPlanTimer, 100, nullptr);
            }
            else if (m_virtual && signaled == m_virtual->changed())
            {
                m_virtual->rearm();
                syncDesktops();
            }
        }
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE)
        {
            if (message.message == WM_QUIT)
            {
                m_quit = true;
                break;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    stop();
    // Windows' own look back on every window now (~Looks would, after the file was last written): the
    // file then lists nothing, and is gone unless an admin app's windows wait in it.
    m_looks.reset();
    save();
    log::info("tiler: stopped");
    return m_ending;
}

std::intptr_t TilerApp::handle(std::uint32_t message, std::uintptr_t wParam, std::intptr_t lParam)
{
    HWND self = static_cast<HWND>(m_window);
    switch (message)
    {
    case WM_TIMER:
        switch (wParam)
        {
        case kLayoutTimer:
            KillTimer(self, kLayoutTimer);
            layout();
            break;
        case kSettleTimer:
            settle();
            break;
        case kSaveTimer:
            KillTimer(self, kSaveTimer);
            save();
            break;
        case kPlanTimer:
            KillTimer(self, kPlanTimer);
            if (!readPlan())
            {
                std::error_code ec;
                if (std::filesystem::exists(m_planFile, ec))
                {
                    SetTimer(self, kPlanTimer, 500, nullptr); // there but unreadable for now
                    break;
                }
                log::info("tiler: the plan is gone; every window goes back");
                m_quit = true;
            }
            break;
        case kMonitorTimer:
            KillTimer(self, kMonitorTimer);
            syncMonitors();
            break;
        case kAdoptTimer: {
            // Each window when its own wait is over: popups showing all the time (a player's controls,
            // tooltips) never put off a window that opened.
            const std::uint64_t now = GetTickCount64();
            std::vector<tiling::WindowId> due;
            for (auto it = m_appearing.begin(); it != m_appearing.end();)
            {
                if (now - it->second >= kAdoptDelayMs)
                {
                    due.push_back(it->first);
                    it = m_appearing.erase(it);
                }
                else
                {
                    ++it;
                }
            }
            if (m_appearing.empty())
            {
                KillTimer(self, kAdoptTimer);
                m_adoptTimer = false;
            }
            for (const tiling::WindowId id : due)
            {
                if (IsWindow(static_cast<HWND>(windowOf(id))) != FALSE)
                {
                    adopt(windowOf(id)); // checks again that it is an app window, shown
                }
            }
            break;
        }
        case kFocusTimer:
            KillTimer(self, kFocusTimer);
            // Like a Mac: never a window of another desktop (Windows would go back to that desktop to
            // show it — a switch right after another one bounced back).
            if (m_pendingFocus && IsWindow(static_cast<HWND>(windowOf(*m_pendingFocus))) != FALSE &&
                onShownDesktop(windowOf(*m_pendingFocus)))
            {
                focus(windowOf(*m_pendingFocus));
                // A window still on its way in (its app is slow to show it) takes no focus, and what the
                // person types then goes nowhere: once more in a moment.
                if (foreground() != windowOf(*m_pendingFocus) && --m_focusTries > 0)
                {
                    SetTimer(self, kFocusTimer, kFocusAgainMs, nullptr);
                    break;
                }
            }
            m_pendingFocus.reset();
            break;
        case kUnbornTimer: {
            const std::uint64_t now = GetTickCount64();
            std::vector<tiling::WindowId> young;
            for (const auto& [id, unborn] : m_unborn)
            {
                if (now - unborn.since <= kUnbornMs)
                {
                    young.push_back(id);
                }
            }
            for (const tiling::WindowId id : young)
            {
                prepareUnborn(id);
            }
            if (young.empty())
            {
                KillTimer(self, kUnbornTimer);
            }
            return 0;
        }
        case kHandTimer:
            followHand();
            break;
        case kCheckFocusTimer:
            KillTimer(self, kCheckFocusTimer);
            checkFocus();
            break;
        default:
            break;
        }
        return 0;
    case kAnimationDone:
        // Whatever an app did meanwhile (a size of its own, a late answer) is looked at now.
        m_settleRounds = kSettleRounds;
        SetTimer(self, kSettleTimer, kAfterAnimationMs, nullptr);
        return 0;
    case KeyHook::kCommandMessage: {
        const auto which = static_cast<std::uint32_t>(wParam) & ~KeyHook::kAnswerWanted;
        const int slides = which < domain::kTilingCommandCount
                               ? command(static_cast<TilingCommand>(which), static_cast<int>(lParam))
                               : 0;
        // Until the answer, the hook keeps the shortcut's modifiers down (see KeyHook).
        if ((static_cast<std::uint32_t>(wParam) & KeyHook::kAnswerWanted) != 0 && m_keys)
        {
            m_keys->answer(slides);
        }
        else
        {
            VirtualDesktops::slide(slides > 0, std::abs(slides));
        }
        return 0;
    }
    case tiling::kGoToMessage: {
        const int x = GET_X_LPARAM(lParam);
        const int y = GET_Y_LPARAM(lParam);
        const int workspace = static_cast<int>(wParam) - 1;
        if (mac() && m_virtual)
        {
            VirtualDesktops::goTo(workspace, m_virtual->read()); // as Windows has it now (see Workspace)
            return 0;
        }
        for (std::size_t i = 0; i < m_monitors.size(); ++i)
        {
            if (m_monitors[i].bounds.contains(x, y))
            {
                goTo(i, workspace);
                break;
            }
        }
        return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        SetTimer(self, kMonitorTimer, 200, nullptr);
        return 0;
    case WM_SETTINGCHANGE:
        // A bar took or gave back its strip (Explorer does not always say SPI_SETWORKAREA).
        SetTimer(self, kMonitorTimer, 100, nullptr);
        return 0;
    case WM_QUERYENDSESSION:
        // Apps asking "save your work?" must be seen: every window back now.
        stop();
        return TRUE;
    case WM_ENDSESSION:
        if (wParam != FALSE)
        {
            m_quit = true;
        }
        else if (!m_paused && m_plan && m_plan->settings.enabled)
        {
            start(); // the shutdown was cancelled: tiling again
        }
        return 0;
    case WM_CLOSE:
        m_quit = true;
        return 0;
    default:
        return DefWindowProcW(self, message, wParam, lParam);
    }
}

bool TilerApp::readPlan()
{
    std::error_code ec;
    if (!std::filesystem::exists(m_planFile, ec))
    {
        return false;
    }
    auto bytes = platform::readFileLimited(m_planFile, kMaxPlanBytes);
    if (!bytes)
    {
        return m_plan.has_value(); // being rewritten, maybe: the next change reads it again
    }
    std::string text(reinterpret_cast<const char*>(bytes->data()), bytes->size());
    if (text == m_planText)
    {
        return true;
    }
    auto plan = tiling::parsePlan(text);
    if (!plan)
    {
        log::warn("tiler: {}", plan.error().toString());
        return m_plan.has_value();
    }
    m_planText = std::move(text);
    applyPlan(std::move(*plan));
    return true;
}

void TilerApp::applyPlan(tiling::Plan plan)
{
    const std::optional<tiling::Plan> old = std::move(m_plan);
    const domain::TilingSettings& now = m_plan.emplace(std::move(plan)).settings;
    // Advanced mode (admin apps' windows too): an elevated copy does the work, or stops doing it. Before
    // the look: painting every window to reset it a moment later made them flicker.
    if ((!now.enabled || !now.runAsAdmin) && m_options.adminDeclined && !m_options.elevated &&
        !m_options.elevatedCopy)
    {
        // Turned off: a "no" from before does not hold when it is turned on again (see AdminChoice).
        m_options.adminDeclined = false;
        forgetAdminDeclined(m_planFile);
    }
    if (now.enabled && now.runAsAdmin && !m_options.elevated && !m_options.adminDeclined)
    {
        m_ending = Ending::BeAdmin;
        m_quit = true;
        return;
    }
    if ((!now.enabled || !now.runAsAdmin) && m_options.elevatedCopy)
    {
        m_ending = Ending::BePlain;
        m_quit = true;
        return;
    }
    m_looks.set(m_plan->look);
    scheduleSave(); // what is painted now
    if (now.enabled && (!old || !old->settings.enabled))
    {
        m_paused = false; // turned on in the settings: a Toggle from before does not keep it off
    }
    // The keyboard is watched only while tiling: the window look alone hears no key.
    if (now.enabled && !m_keys)
    {
        m_keys = std::make_unique<KeyHook>(m_window);
    }
    else if (!now.enabled)
    {
        m_keys.reset();
    }
    if (m_keys)
    {
        m_keys->setKeys(hookKeys(), mac());
    }
    if (!now.enabled)
    {
        stop(); // the look alone: every window back where it was
        return;
    }
    if (!old || !old->settings.enabled || old->settings.mode != now.mode)
    {
        stop();
        if (mac() && !m_virtual)
        {
            m_virtual = VirtualDesktops::create();
        }
        if (!m_paused)
        {
            start();
        }
        return;
    }
    if (!m_desktop)
    {
        publish();
        return;
    }
    if (!mac() && old->settings.workspaces != now.workspaces)
    {
        apply(m_desktop->setWorkspaceCount(now.workspaces));
    }
    if (old->settings.layout != now.layout)
    {
        m_desktop->setLayout(now.layout);
    }
    else if (old->settings.own != now.own || old->settings.masterPercent != now.masterPercent)
    {
        m_desktop->straighten(); // what was just chosen is what one sees, not what was pulled before
    }
    m_bordered.reset(); // the color may have changed: paint it again
    updateBorder(foreground());
    scheduleLayout();
    publish();
}

std::vector<domain::TilingKey> TilerApp::hookKeys() const
{
    std::vector<domain::TilingKey> keys =
        m_plan && m_plan->settings.enabled ? m_plan->settings.keys : std::vector<domain::TilingKey>{};
    if (m_paused)
    {
        // Off for now: every key is the apps' again, but the one that turns it back on.
        std::erase_if(keys,
                      [](const domain::TilingKey& key) { return key.command != TilingCommand::Toggle; });
        return keys;
    }
    if (mac())
    {
        // Windows' own Ctrl+Win+arrows already slide: let them through. Sending a window to another
        // desktop is not something Windows lets a program do: that key stays the app's.
        std::erase_if(keys, [](const domain::TilingKey& key) {
            const bool native = key.keys.modifiers == (MOD_CONTROL | MOD_WIN) &&
                                (key.keys.virtualKey == VK_LEFT || key.keys.virtualKey == VK_RIGHT);
            return key.command == TilingCommand::SendToWorkspace ||
                   (native && (key.command == TilingCommand::WorkspacePrevious ||
                               key.command == TilingCommand::WorkspaceNext));
        });
    }
    return keys;
}

bool TilerApp::mac() const noexcept
{
    return m_plan && m_plan->settings.enabled && m_plan->settings.mode == domain::TilingMode::Mac;
}

void TilerApp::start()
{
    if (!m_plan || !m_plan->settings.enabled || m_desktop)
    {
        return;
    }
    int workspaces = m_plan->settings.workspaces;
    const domain::TilingMode mode = m_plan->settings.mode;
    if (mac() && m_virtual)
    {
        m_virtualState = m_virtual->read();
        workspaces =
            static_cast<int>(std::min<std::size_t>(m_virtualState.desktops.size(), domain::kMaxWorkspaces));
    }
    m_desktop = std::make_unique<tiling::Desktop>(workspaces, m_plan->settings.layout);
    m_monitors = monitorsNow();
    m_desktop->setMonitors(m_monitors);
    if (mac())
    {
        for (std::size_t m = 0; m < m_desktop->monitorCount(); ++m)
        {
            m_desktop->goTo(m, std::min(m_virtualState.current, workspaces - 1));
        }
    }
    // Bottom to top: the window in front is the newest (and keeps the focus).
    std::vector<HWND> windows;
    EnumWindows(&collectWindow, reinterpret_cast<LPARAM>(&windows));
    for (auto it = windows.rbegin(); it != windows.rend(); ++it)
    {
        adopt(*it);
    }
    // They were on the screen already: they slide to their places. (The maximized ones have no way there.)
    std::erase_if(m_fresh,
                  [](tiling::WindowId id) { return IsZoomed(static_cast<HWND>(windowOf(id))) == FALSE; });
    updateBorder(foreground());
    layout();
    publish();
    log::info("tiler: {} window(s) on {} monitor(s), {} style", m_desktop->all().size(), m_monitors.size(),
              domain::toString(mode));
}

void TilerApp::stop()
{
    if (!m_desktop)
    {
        return;
    }
    if (m_animator)
    {
        m_animator->cancelAll(); // a frame after this would take a window from where it goes back to
    }
    std::vector<tiling::Original> windows;
    windows.reserve(m_originals.size());
    for (auto [id, original] : m_originals)
    {
        original.hidden = m_hidden.contains(id);
        windows.push_back(original);
    }
    if (const auto left = putBack(windows); !left.empty())
    {
        log::warn("tiler: {} window(s) of apps running as administrator could not be put back", left.size());
    }
    if (m_bordered)
    {
        setBorder(windowOf(*m_bordered), m_looks.border());
    }
    // Putting them back gave them Windows' border: the look's again.
    for (const auto& original : windows)
    {
        m_looks.paint(windowOf(original.window), true);
    }
    m_originals.clear();
    m_hidden.clear();
    m_followers.clear();
    m_targets.clear();
    m_minimums.clear();
    m_bordered.reset();
    m_pendingFocus.reset();
    m_desktop.reset();
    m_dragFrom.clear();
    m_hand.reset();
    m_hint.hide();
    KillTimer(static_cast<HWND>(m_window), kHandTimer);
    m_fresh.clear();
    m_touched.clear();
    m_unborn.clear();
    KillTimer(static_cast<HWND>(m_window), kUnbornTimer);
    save(); // only what waits for an elevated tiler is left: the file goes, or keeps just those
    publish();
}

void TilerApp::remember(tiling::WindowId id, Window window)
{
    if (!m_originals.contains(id))
    {
        tiling::Original original = originalOf(window);
        if (const auto unborn = m_unborn.find(id); unborn != m_unborn.end() && unborn->second.slot)
        {
            // Where it is now is our doing, unless its app put it somewhere else since.
            constexpr std::int32_t kOurs = 16;
            const tiling::Rect frame = frameOf(window);
            const tiling::Rect& slot = *unborn->second.slot;
            const bool ours =
                std::abs(frame.left - slot.left) <= kOurs && std::abs(frame.top - slot.top) <= kOurs &&
                std::abs(frame.right - slot.right) <= kOurs && std::abs(frame.bottom - slot.bottom) <= kOurs;
            if (ours || original.maximized)
            {
                original.rect = unborn->second.original.rect;
            }
        }
        m_originals.emplace(id, original);
        scheduleSave();
    }
}

void TilerApp::adopt(Window window)
{
    if (!m_desktop || !m_plan)
    {
        return;
    }
    const tiling::WindowId id = idOf(window);
    if (m_desktop->find(id) || !isAppWindow(window) || isOurs(window) || !canMove(window))
    {
        return;
    }
    const tiling::WindowFacts facts = factsOf(window);
    const domain::TilingRule* rule = tiling::matchRule(m_plan->settings.rules, facts);
    const bool ignored = rule != nullptr && rule->action == domain::TilingRuleAction::Ignore;
    const bool floating =
        (rule != nullptr && rule->action == domain::TilingRuleAction::Float) || !isResizable(window);
    if (const auto early = m_originals.find(id);
        (ignored || floating) && early != m_originals.end() && early->second.placed)
    {
        // Placed as it opened, before its title said that a rule leaves it alone: back where it was.
        [[maybe_unused]] const auto left = putBack(std::span(&early->second, 1));
        m_originals.erase(early);
        scheduleSave();
    }
    if (ignored)
    {
        return;
    }
    std::optional<int> workspace;
    if (mac())
    {
        if (!m_virtual)
        {
            return;
        }
        workspace = m_virtual->desktopOf(window, m_virtualState);
        if (!workspace || *workspace >= m_desktop->workspaceCount())
        {
            syncDesktops(); // a desktop made a moment ago, maybe: read them again
            workspace = m_virtual->desktopOf(window, m_virtualState);
        }
        // On no desktop of the list: shown on every one (pinned), so with the one shown now.
        workspace = workspace.value_or(m_virtualState.current);
        if (*workspace >= m_desktop->workspaceCount())
        {
            return; // beyond the ninth
        }
    }
    else if (rule != nullptr && rule->action == domain::TilingRuleAction::Workspace)
    {
        workspace = rule->workspace - 1;
    }
    if (!floating)
    {
        remember(id, window); // before anything moves it
        m_fresh.insert(id);   // layout() puts it straight in its place, a maximized one too
    }
    tiling::Change change = m_desktop->add(id, monitorIndex(m_monitors, window), workspace, floating);
    if (const auto added = m_desktop->find(id))
    {
        log::info("tiler: window {:#x} ({}, {}) joins workspace {}{}", id, facts.app, facts.windowClass,
                  added->workspace + 1, floating ? " (floating)" : "");
    }
    if (const auto joined = m_desktop->find(id); m_hand && joined == m_hand->place)
    {
        m_hand->before.add(id, floating); // while an edge is held: there is room for this one too
    }
    change.focus.reset(); // a window that opens has the focus it has
    apply(std::move(change));
    scheduleLayout();
    publish();
}

std::optional<tiling::Rect> TilerApp::slotFor(Window window) const
{
    if (!m_desktop || !m_plan || mac() || isOurs(window) || !canMove(window) || !isResizable(window) ||
        isFullscreen(window) || tiling::matchRule(m_plan->settings.rules, factsOf(window)) != nullptr)
    {
        return std::nullopt; // it may float, or belong somewhere else: adopt() sees to it
    }
    const std::size_t monitor = monitorIndex(m_monitors, window);
    if (monitor >= m_desktop->monitorCount())
    {
        return std::nullopt;
    }
    tiling::Workspace trial = m_desktop->activeWorkspace(monitor);
    if (trial.layout() == tiling::LayoutKind::Floating)
    {
        return std::nullopt;
    }
    const tiling::WindowId id = idOf(window);
    trial.add(id);
    for (const auto& [other, slot] : trial.placements(m_desktop->area(monitor), options(monitor)))
    {
        if (other == id)
        {
            return slot;
        }
    }
    return std::nullopt;
}

void TilerApp::placeEarly(Window window)
{
    const tiling::WindowId id = idOf(window);
    const std::optional<tiling::Rect> slot = isAppWindow(window) ? slotFor(window) : std::nullopt;
    if (!slot)
    {
        return;
    }
    remember(id, window);
    if (IsZoomed(static_cast<HWND>(window)) != FALSE)
    {
        restoreInto(window, *slot);
    }
    else
    {
        place(window, *slot);
    }
}

void TilerApp::onBorn(Window window)
{
    if (mac() || !isAppWindowToBe(window))
    {
        return;
    }
    const tiling::WindowId id = idOf(window);
    Unborn unborn;
    unborn.since = GetTickCount64();
    m_unborn.insert_or_assign(id, unborn);
    // With more than one monitor, not before its app has said which one: it would open on another.
    if (m_monitors.size() < 2)
    {
        prepareUnborn(id);
    }
    SetTimer(static_cast<HWND>(m_window), kUnbornTimer, USER_TIMER_MINIMUM, nullptr);
}

void TilerApp::prepareUnborn(tiling::WindowId id)
{
    const auto it = m_unborn.find(id);
    Window window = windowOf(id);
    if (it == m_unborn.end() || !isAppWindowToBe(window))
    {
        return;
    }
    Unborn& unborn = it->second;
    const tiling::Original now = originalOf(window);
    if (unborn.seen == now.rect)
    {
        return; // not moved since: what we asked is on its way, or done
    }
    const bool asked = unborn.slot.has_value();
    unborn.seen = now.rect;
    if (asked && std::abs(now.rect.top - unborn.slot->top) <= kSlideMin &&
        std::abs(now.rect.left - unborn.slot->left) <= 2 * kSlideMin)
    {
        return; // there
    }
    // A rule that names a title: the title may not be written yet, and it would be moved for nothing.
    const tiling::WindowFacts facts = factsOf(window);
    for (domain::TilingRule rule : m_plan->settings.rules)
    {
        if (rule.title.empty())
        {
            continue;
        }
        rule.title.clear();
        if ((rule.app.empty() && rule.windowClass.empty()) ||
            tiling::matchRule(std::span(&rule, 1), facts) != nullptr)
        {
            return;
        }
    }
    if (const auto slot = slotFor(window))
    {
        unborn.original = now;
        unborn.slot = slot;
        placeUnseen(window, *slot);
    }
}

void TilerApp::forget(Window window, bool gone)
{
    const tiling::WindowId id = idOf(window);
    m_fresh.erase(id);
    m_touched.erase(id);
    if (m_hand && m_hand->window == id)
    {
        letGoOfHand();
    }
    else if (m_hand)
    {
        m_hand->before.remove(id, !gone);
    }
    if (gone)
    {
        m_originals.erase(id);
        m_unborn.erase(id);
        m_followers.erase(id);
        m_minimums.erase(id); // its handle may name another window later
        m_appearing.erase(id);
        m_dragFrom.erase(id);
        m_hidden.erase(id); // a dialog hidden with its window (not in the model) closed meanwhile
    }
    m_animator->cancel(id);
    if (!m_desktop || !m_desktop->remove(id, !gone))
    {
        return;
    }
    SetTimer(static_cast<HWND>(m_window), kCheckFocusTimer, kCheckFocusMs, nullptr);
    log::info("tiler: window {:#x} leaves{}", id, gone ? " (closed)" : "");
    m_hidden.erase(id);
    m_targets.erase(id);
    if (m_bordered == id)
    {
        m_bordered.reset();
    }
    scheduleLayout();
    scheduleSave();
    publish();
}

void TilerApp::apply(tiling::Change change)
{
    if (mac())
    {
        // Windows shows and hides the virtual desktops' windows itself.
        change.hide.clear();
        change.show.clear();
    }
    // The new ones first, then the old ones go: no flash of the empty desktop in between.
    for (const tiling::WindowId id : change.show)
    {
        m_hidden.erase(id);
        if (auto it = m_originals.find(id); it != m_originals.end() && !it->second.placed)
        {
            m_originals.erase(it);
        }
        show(windowOf(id));
        showFollowers(id);
    }
    for (const tiling::WindowId id : change.hide)
    {
        Window window = windowOf(id);
        if (!m_originals.contains(id))
        {
            tiling::Original original = originalOf(window);
            original.placed = false; // a floating window: hidden, never moved
            m_originals.emplace(id, original);
        }
        m_hidden.insert(id);
        m_insets[id] = insetsOf(window); // still shown: measurable
        hideFollowers(id);
        hide(window);
    }
    if (!change.hide.empty() || !change.show.empty())
    {
        save(); // now: a crash right after must find them
    }
    if (change.focus)
    {
        m_pendingFocus = change.focus;
        m_focusTries = kFocusTries;
        SetTimer(static_cast<HWND>(m_window), kFocusTimer, change.show.empty() ? 0 : kFocusDelayMs, nullptr);
    }
}

void TilerApp::hideFollowers(tiling::WindowId owner)
{
    FollowerSearch search{static_cast<HWND>(windowOf(owner)), {}};
    EnumWindows(&collectFollower, reinterpret_cast<LPARAM>(&search));
    for (const tiling::WindowId follower : search.found)
    {
        if (!m_originals.contains(follower))
        {
            tiling::Original original = originalOf(windowOf(follower));
            original.placed = false;
            m_originals.emplace(follower, original);
        }
        m_hidden.insert(follower);
        hide(windowOf(follower));
    }
    if (!search.found.empty())
    {
        m_followers[owner] = std::move(search.found);
    }
}

void TilerApp::showFollowers(tiling::WindowId owner)
{
    const auto it = m_followers.find(owner);
    if (it == m_followers.end())
    {
        return;
    }
    for (const tiling::WindowId follower : it->second)
    {
        m_hidden.erase(follower);
        m_originals.erase(follower);
        if (IsWindow(static_cast<HWND>(windowOf(follower))) != FALSE)
        {
            show(windowOf(follower));
        }
    }
    m_followers.erase(it);
}

void TilerApp::scheduleLayout()
{
    SetTimer(static_cast<HWND>(m_window), kLayoutTimer, 0, nullptr);
}

void TilerApp::layout()
{
    m_targets.clear();
    m_refused.clear();
    if (!m_desktop || !m_plan)
    {
        return;
    }
    const bool animate = animations();
    std::vector<Animator::Move> moves;
    for (std::size_t m = 0; m < m_desktop->monitorCount(); ++m)
    {
        if (m_hand && m_hand->pulled && m == m_hand->place.monitor)
        {
            continue; // they follow the edge the person holds (followHand); the layout comes when it is let
                      // go of
        }
        const tiling::Rect& area = m_desktop->area(m);
        for (const auto& [id, slot] : m_desktop->activeWorkspace(m).placements(area, options(m)))
        {
            Window window = windowOf(id);
            HWND w = static_cast<HWND>(window);
            const bool fresh = m_fresh.contains(id);
            if (IsWindow(w) == FALSE || (IsZoomed(w) != FALSE && !fresh) || IsIconic(w) != FALSE ||
                isFullscreen(window) || m_dragFrom.contains(id))
            {
                continue; // maximized, full screen or held by the person: theirs until they let it go
            }
            remember(id, window);
            const tiling::Rect rect = targetOf(id, slot, area);
            m_targets[id] = rect;
            m_touched.insert(id);
            if (IsZoomed(w) != FALSE)
            {
                restoreInto(window, rect); // its app opened it maximized: straight into its place
                continue;
            }
            // Shown in place a moment ago and maybe not shown yet: no visible frame to measure, and a move
            // now would put it off by its borders. settle() looks at it once it shows.
            if (m_justShown.contains(id))
            {
                continue;
            }
            if (const auto going = m_animator->destination(id))
            {
                if (nearly(*going, rect))
                {
                    continue; // on its way there already
                }
                m_animator->cancel(id); // its place changed on the way: from where it is now
            }
            const tiling::Rect frame = frameOf(window);
            if (nearly(frame, rect))
            {
                continue;
            }
            // One that has just come appears in its place; the others make room for it, all their edges
            // together.
            if (animate && !fresh && IsWindowVisible(w) != FALSE &&
                (std::abs(frame.left - rect.left) > kSlideMin || std::abs(frame.top - rect.top) > kSlideMin ||
                 std::abs(frame.right - rect.right) > kSlideMin ||
                 std::abs(frame.bottom - rect.bottom) > kSlideMin))
            {
                moves.push_back({window, frame, rect, insetsOf(window)});
            }
            else
            {
                place(window, rect);
            }
        }
    }
    m_justShown.clear();
    m_fresh.clear();
    m_animator->start(moves, kMoveDuration);
    m_settleRounds = kSettleRounds;
    SetTimer(static_cast<HWND>(m_window), kSettleTimer, kSettleDelayMs, nullptr);
}

tiling::Rect TilerApp::targetOf(tiling::WindowId id, const tiling::Rect& slot, const tiling::Rect& area) const
{
    const auto minimum = m_minimums.find(id);
    return minimum != m_minimums.end() ? tiling::fitted(slot, minimum->second, area) : slot;
}

bool TilerApp::learnMinimum(tiling::WindowId id, const tiling::Rect& frame, const tiling::Rect& slot)
{
    constexpr std::int32_t kSlack = 2;
    if (std::abs(frame.left - slot.left) > kSlack || std::abs(frame.top - slot.top) > kSlack)
    {
        return false; // not where it was put (yet): nothing to learn
    }
    const bool wider = frame.width() > slot.width() + kSlack;
    const bool taller = frame.height() > slot.height() + kSlack;
    if (!wider && !taller)
    {
        return false;
    }
    tiling::Size& minimum = m_minimums[id];
    const tiling::Size before = minimum;
    if (wider)
    {
        minimum.width = std::max(minimum.width, frame.width());
    }
    if (taller)
    {
        minimum.height = std::max(minimum.height, frame.height());
    }
    if (minimum != before)
    {
        log::info("tiler: window {:#x} keeps at least {}x{}; the others make room", id, minimum.width,
                  minimum.height);
        scheduleLayout();
    }
    return true; // never placed again into a slot it refuses (it would refuse at every round)
}

bool TilerApp::animations() const noexcept
{
    return m_plan && m_plan->settings.animations && windowsAnimates();
}

bool TilerApp::onShownDesktop(Window window) const
{
    if (!mac() || !m_virtual)
    {
        return true; // our own workspaces: a window shown is on the screen
    }
    const VirtualDesktops::State now = m_virtual->read();
    const auto desktop = m_virtual->desktopOf(window, now);
    return !desktop || *desktop == now.current; // unknown (pinned to every desktop): fine
}

void TilerApp::placeComing(std::span<const tiling::WindowId> coming, int side)
{
    if (!m_desktop || !m_plan || coming.empty())
    {
        return;
    }
    const bool animate = side != 0 && animations();
    std::vector<Animator::Move> moves;
    for (std::size_t m = 0; m < m_desktop->monitorCount(); ++m)
    {
        const tiling::Rect& area = m_desktop->area(m);
        // Like Hyprland's workspaces, but a short way: the next monitor sees no window pass.
        const std::int32_t offset = side * std::clamp(area.width() / 12, 48, 160);
        for (const auto& [id, slot] : m_desktop->activeWorkspace(m).placements(area, options(m)))
        {
            const auto insets = m_insets.find(id);
            if (std::ranges::find(coming, id) == coming.end() || insets == m_insets.end())
            {
                continue;
            }
            HWND w = static_cast<HWND>(windowOf(id));
            if (IsWindow(w) == FALSE || IsZoomed(w) != FALSE || IsIconic(w) != FALSE ||
                isFullscreen(windowOf(id)))
            {
                continue;
            }
            const tiling::Rect rect = targetOf(id, slot, area);
            if (animate)
            {
                const tiling::Rect from{rect.left + offset, rect.top, rect.right + offset, rect.bottom};
                showInPlace(windowOf(id), from, insets->second);
                moves.push_back({windowOf(id), from, rect, insets->second});
            }
            else
            {
                showInPlace(windowOf(id), rect, insets->second);
            }
            m_justShown.insert(id);
        }
    }
    m_animator->start(moves, kSwitchDuration);
}

void TilerApp::settle()
{
    // Apps that answer late, or change their size when their DPI changes: placed once more. One that is
    // in its place but larger keeps a size of its own: the others make room for it.
    if (m_hand && m_hand->pulled)
    {
        return; // looked at when the edge is let go of
    }
    std::vector<tiling::WindowId> gone;
    for (const auto& [id, rect] : m_targets)
    {
        Window window = windowOf(id);
        HWND w = static_cast<HWND>(window);
        if (IsWindow(w) == FALSE || IsZoomed(w) != FALSE || IsIconic(w) != FALSE || m_animator->moving(id) ||
            isFullscreen(window) || m_dragFrom.contains(id))
        {
            continue;
        }
        if (IsWindowVisible(w) == FALSE && !m_hidden.contains(id))
        {
            gone.push_back(id); // the app hid it while we were showing it (its hide came first): not a slot
            continue;
        }
        const tiling::Rect frame = frameOf(window);
        // An app still busy has not looked at its new place yet: the size it has now says nothing of it. Only
        // one that answers and refused twice keeps a size of its own.
        DWORD_PTR answer = 0;
        const bool answers =
            nearly(frame, rect) ||
            SendMessageTimeoutW(w, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, kAnswerMs, &answer) != 0;
        if (nearly(frame, rect) || (answers && !m_refused.insert(id).second && learnMinimum(id, frame, rect)))
        {
            if (m_touched.erase(id) > 0)
            {
                refresh(window); // where it stays: drawn whole, and awake
            }
            continue;
        }
        place(window, rect);
    }
    for (const tiling::WindowId id : gone)
    {
        forget(windowOf(id), false);
    }
    if (--m_settleRounds <= 0)
    {
        KillTimer(static_cast<HWND>(m_window), kSettleTimer);
    }
}

tiling::LayoutOptions TilerApp::options(std::size_t monitor) const
{
    const double scale = monitor < m_monitors.size() ? m_monitors[monitor].scale : 1.0;
    tiling::LayoutOptions out =
        m_plan ? tiling::layoutOptions(m_plan->settings, scale) : tiling::LayoutOptions{};
    out.minimums = &m_minimums;
    return out;
}

std::size_t TilerApp::currentMonitor() const
{
    if (m_desktop)
    {
        if (const auto place = m_desktop->find(idOf(foreground())))
        {
            return place->monitor;
        }
    }
    return monitorIndex(m_monitors, nullptr); // the one under the mouse
}

void TilerApp::onEvent(std::uint32_t event, Window window)
{
    // The painted ones are kept in windows.json too: a tiler ended badly cannot take its look off them.
    if (event == EVENT_OBJECT_SHOW || event == EVENT_OBJECT_UNCLOAKED || event == EVENT_SYSTEM_FOREGROUND)
    {
        if (m_looks.paint(window))
        {
            scheduleSave();
        }
    }
    else if (event == EVENT_OBJECT_DESTROY)
    {
        if (m_looks.forget(window))
        {
            scheduleSave();
        }
    }
    if (!m_desktop)
    {
        return;
    }
    const tiling::WindowId id = idOf(window);
    switch (event)
    {
    case EVENT_SYSTEM_FOREGROUND:
        onForeground(window);
        break;
    case EVENT_OBJECT_CREATE:
        onBorn(window);
        break;
    case EVENT_OBJECT_SHOW:
    case EVENT_OBJECT_UNCLOAKED:
    case EVENT_SYSTEM_MINIMIZEEND:
        // Only top-level windows can be tiled: the rest (a control, a tooltip's parts) is not even waited
        // for.
        if (!m_desktop->find(id) && GetAncestor(static_cast<HWND>(window), GA_ROOT) == window &&
            !m_appearing.contains(id))
        {
            placeEarly(window);
            m_unborn.erase(id);
            m_appearing.emplace(id, GetTickCount64());
            if (!std::exchange(m_adoptTimer, true))
            {
                SetTimer(static_cast<HWND>(m_window), kAdoptTimer, kAdoptTickMs, nullptr);
            }
        }
        break;
    case EVENT_OBJECT_HIDE:
        // Ours (another workspace), or shown again since: not the app hiding it.
        if (!m_hidden.contains(id) && IsWindowVisible(static_cast<HWND>(window)) == FALSE)
        {
            forget(window, false);
        }
        break;
    case EVENT_OBJECT_CLOAKED:
        // Mac style: on another virtual desktop now, still ours. Linux style: the app went away.
        if (!mac() && !m_hidden.contains(id))
        {
            forget(window, false);
        }
        break;
    case EVENT_SYSTEM_MINIMIZESTART:
        forget(window, false);
        break;
    case EVENT_OBJECT_DESTROY:
        forget(window, true);
        break;
    case EVENT_SYSTEM_MOVESIZESTART:
        m_animator->cancel(id); // the person has it now: nothing moves it meanwhile
        m_dragFrom[id] = frameOf(window);
        takeInHand(id, window);
        break;
    case EVENT_SYSTEM_MOVESIZEEND:
        onMoved(window);
        break;
    default:
        break;
    }
}

void TilerApp::onForeground(Window window)
{
    const tiling::WindowId id = idOf(window);
    auto place = m_desktop->find(id);
    if (!place)
    {
        adopt(window);
        place = m_desktop->find(id);
    }
    if (place)
    {
        tiling::Workspace& workspace = m_desktop->workspace(*place);
        const bool opens = workspace.layout() == tiling::LayoutKind::Accordion && workspace.focused() != id;
        workspace.focus(id);
        if (opens)
        {
            scheduleLayout();
        }
        // An app brought a window of a workspace not shown to the front: that workspace comes. Not right
        // after our own switch: a window we were hiding took the front for an instant (Windows gives it to
        // the next window as the focused one hides) and the switch bounced back.
        if (!mac() && !m_desktop->shown(id) && IsWindowVisible(static_cast<HWND>(window)) != FALSE &&
            GetTickCount64() - m_switchedAt > kSwitchCalmMs)
        {
            log::info("tiler: window {:#x} of workspace {} came to the front; going there", id,
                      place->workspace + 1);
            goTo(place->monitor, place->workspace);
        }
    }
    updateBorder(window);
}

void TilerApp::onMoved(Window window)
{
    const tiling::WindowId id = idOf(window);
    const auto from = m_dragFrom.find(id);
    std::optional<tiling::Rect> before;
    if (from != m_dragFrom.end())
    {
        before = from->second;
        m_dragFrom.erase(from);
    }
    // It went somewhere: not one that Esc put back, nor one whose edge was only clicked, however far the
    // cursor is.
    const tiling::Rect after = frameOf(window);
    const bool moved = before && (std::abs(after.left - before->left) > kSlideMin ||
                                  std::abs(after.top - before->top) > kSlideMin);
    const bool held = m_hand && m_hand->window == id;
    const auto landing = moved && held && !m_hand->pulled ? landingNow() : std::nullopt;
    letGoOfHand();
    const auto place = m_desktop->find(id);
    if (!place || m_desktop->workspace(*place).floating(id))
    {
        return;
    }
    // Its size changed: an edge was pulled, not the window (the cursor may well be over the neighbour, which
    // a move would swap it with). Those beside it have followed already; the arrangement stays that way.
    if (before && tiling::resized(*before, after, kPulled))
    {
        m_desktop->workspace(*place).resize(id, *before, after, m_desktop->area(place->monitor),
                                            options(place->monitor));
        scheduleLayout();
        return;
    }
    // (One that was maximized, or on a workspace where nothing is placed, was not in our hand: it goes with
    // the cursor all the same.)
    const std::size_t monitor = landing          ? landing->monitor
                                : moved && !held ? monitorIndex(m_monitors, nullptr)
                                                 : place->monitor;
    if (monitor != place->monitor && monitor < m_desktop->monitorCount())
    {
        m_minimums.erase(id); // in pixels of the scale it had
        tiling::Change change = m_desktop->moveToMonitor(id, monitor);
        change.focus.reset();
        apply(std::move(change));
    }
    // Beside the window it was let go of over, or in its place, trading. Anywhere else: back to its own.
    if (landing && landing->target)
    {
        if (const auto now = m_desktop->find(id))
        {
            tiling::Workspace& workspace = m_desktop->workspace(*now);
            if (landing->side)
            {
                workspace.dock(id, *landing->target, *landing->side, m_desktop->area(now->monitor),
                               options(now->monitor));
            }
            else
            {
                workspace.exchange(id, *landing->target);
            }
        }
    }
    scheduleLayout();
    publish();
}

void TilerApp::letGoOfHand()
{
    m_hand.reset();
    m_hint.hide();
    KillTimer(static_cast<HWND>(m_window), kHandTimer);
}

void TilerApp::takeInHand(tiling::WindowId id, Window window)
{
    letGoOfHand();
    const auto place = m_desktop->find(id);
    if (!place || !m_desktop->shown(id) || m_desktop->workspace(*place).floating(id) ||
        m_desktop->workspace(*place).layout() == tiling::LayoutKind::Floating ||
        IsZoomed(static_cast<HWND>(window)) != FALSE)
    {
        return;
    }
    m_hand = Hand{id, m_desktop->workspace(*place), *place, false, {}};
    SetTimer(static_cast<HWND>(m_window), kHandTimer, kHandTickMs, nullptr);
}

void TilerApp::followHand()
{
    const auto from = m_hand ? m_dragFrom.find(m_hand->window) : m_dragFrom.end();
    if (!m_hand || from == m_dragFrom.end() || !m_desktop ||
        m_hand->place.monitor >= m_desktop->monitorCount() || !m_desktop->shown(m_hand->window))
    {
        letGoOfHand(); // (its workspace may have left the screen meanwhile)
        return;
    }
    const tiling::Rect now = frameOf(windowOf(m_hand->window));
    if (tiling::resized(from->second, now, kPulled))
    {
        m_hand->pulled = true;
    }
    if (m_hand->pulled)
    {
        // From how it was when it was taken, every time: going back leaves nothing behind.
        m_hint.hide();
        const tiling::Rect& area = m_desktop->area(m_hand->place.monitor);
        const tiling::LayoutOptions how = options(m_hand->place.monitor);
        tiling::Workspace trial = m_hand->before;
        trial.resize(m_hand->window, from->second, now, area, how);
        for (const auto& [id, slot] : trial.placements(area, how))
        {
            HWND w = static_cast<HWND>(windowOf(id));
            if (id == m_hand->window || IsWindow(w) == FALSE || IsZoomed(w) != FALSE ||
                IsIconic(w) != FALSE || isFullscreen(w))
            {
                continue;
            }
            const tiling::Rect rect = targetOf(id, slot, area);
            m_animator->cancel(id);
            const tiling::Rect frame = frameOf(w);
            if (nearly(frame, rect))
            {
                continue;
            }
            const Insets around = insetsOf(w);
            if (m_hand->paces[id].ready(w, {rect.left - around.left, rect.top - around.top,
                                            rect.right + around.right, rect.bottom + around.bottom}))
            {
                place(w, rect);
                m_touched.insert(id);
            }
        }
        return;
    }
    if (std::abs(now.left - from->second.left) <= kSlideMin &&
        std::abs(now.top - from->second.top) <= kSlideMin)
    {
        return; // not on its way anywhere yet
    }
    if (const auto landing = landingNow())
    {
        m_hint.show(landing->at, windowOf(m_hand->window), colorref(m_plan->border), animations());
        m_hint.step();
    }
    else
    {
        m_hint.hide();
    }
}

std::optional<TilerApp::Landing> TilerApp::landingNow() const
{
    if (!m_hand || !m_desktop || !m_plan || !m_desktop->shown(m_hand->window))
    {
        return std::nullopt;
    }
    const tiling::WindowId id = m_hand->window;
    POINT cursor{};
    GetCursorPos(&cursor);
    Landing out;
    out.monitor = monitorIndex(m_monitors, nullptr);
    if (out.monitor >= m_desktop->monitorCount())
    {
        return std::nullopt;
    }
    const tiling::Rect& area = m_desktop->area(out.monitor);
    const tiling::LayoutOptions how = options(out.monitor);
    const bool elsewhere = out.monitor != m_hand->place.monitor;
    tiling::Workspace trial =
        std::as_const(*m_desktop)
            .workspace({out.monitor, elsewhere ? m_desktop->active(out.monitor) : m_hand->place.workspace});
    for (const auto& [other, rect] : trial.placements(area, how))
    {
        if (rect.contains(cursor.x, cursor.y) && trial.layout() != tiling::LayoutKind::Monocle)
        {
            if (other == id)
            {
                return std::nullopt; // over its own place
            }
            out.target = other;
            out.at = tiling::landing(rect, cursor.x, cursor.y, out.side);
            break;
        }
    }
    if (!out.target && !elsewhere)
    {
        return std::nullopt; // over a gap, or a bar: back to its place
    }
    // Where it would really be, with everyone else in the places they would have.
    if (elsewhere)
    {
        trial.add(id);
    }
    const bool lands = !out.target || (out.side ? trial.dock(id, *out.target, *out.side, area, how)
                                                : trial.exchange(id, *out.target));
    if (!lands && out.side)
    {
        out.side.reset(); // this layout keeps its shape: they trade places
        trial.exchange(id, *out.target);
    }
    for (const auto& [other, rect] : trial.placements(area, how))
    {
        if (other == id)
        {
            out.at = rect;
        }
    }
    return out;
}

void TilerApp::checkFocus()
{
    HWND const front = GetForegroundWindow();
    if (!m_desktop || m_hand || m_pendingFocus || m_desktop->monitorCount() == 0 ||
        (front != nullptr && IsWindowVisible(front) != FALSE && IsIconic(front) == FALSE))
    {
        return; // someone has it (the desktop and the bars too: the person went there)
    }
    if (const auto last = m_desktop->activeWorkspace(currentMonitor()).focused();
        last && IsWindowVisible(static_cast<HWND>(windowOf(*last))) != FALSE &&
        onShownDesktop(windowOf(*last)))
    {
        focus(windowOf(*last));
    }
}

int TilerApp::command(TilingCommand command, int number)
{
    log::info("tiler: {}{}", domain::toString(command),
              number != 0 ? std::format(" {}", number) : std::string());
    if (m_desktop && m_desktop->monitorCount() == 0)
    {
        return 0; // no screen at all (all off, a remote session starting): nothing to move or show
    }
    if (command == TilingCommand::Toggle)
    {
        m_paused = m_desktop != nullptr;
        if (m_paused)
        {
            log::info("tiler: off for now; every window back");
            stop();
        }
        else
        {
            start();
        }
        if (m_keys)
        {
            m_keys->setKeys(hookKeys(), mac());
        }
        publish();
        return 0;
    }
    if (!m_desktop)
    {
        return 0;
    }
    if (const auto direction = directionOf(command))
    {
        if (command == TilingCommand::MoveLeft || command == TilingCommand::MoveRight ||
            command == TilingCommand::MoveUp || command == TilingCommand::MoveDown)
        {
            moveToward(*direction);
        }
        else
        {
            focusToward(*direction);
        }
        return 0;
    }
    auto* const window = foreground();
    const tiling::WindowId id = idOf(window);
    const auto place = m_desktop->find(id);
    const std::size_t monitor = place ? place->monitor : currentMonitor();
    int slides = 0;
    switch (command)
    {
    case TilingCommand::WorkspacePrevious:
    case TilingCommand::WorkspaceNext: {
        const bool next = command == TilingCommand::WorkspaceNext;
        if (mac())
        {
            slides = next ? 1 : -1;
            break;
        }
        const int count = m_desktop->workspaceCount();
        goTo(monitor, (m_desktop->active(monitor) + (next ? 1 : count - 1)) % count, next ? 1 : -1);
        break;
    }
    case TilingCommand::Workspace:
        // A new switch: the focus the last one was going to give is not wanted anymore.
        m_pendingFocus.reset();
        KillTimer(static_cast<HWND>(m_window), kFocusTimer);
        if (mac())
        {
            // As Windows has it now: a switch a moment ago may not have reached us yet, and a stale
            // "current" sends no keys at all. (A copy: syncDesktops() still sees the change.)
            slides = VirtualDesktops::slidesTo(number - 1, m_virtual ? m_virtual->read() : m_virtualState);
        }
        else
        {
            goTo(monitor, number - 1);
        }
        break;
    case TilingCommand::SendToWorkspace:
        if (mac())
        {
            if (!std::exchange(m_toldMacSend, true))
            {
                log::info("tiler: Windows does not let a program move another app's window to another "
                          "virtual desktop; use Win+Tab");
            }
        }
        else if (place)
        {
            apply(m_desktop->sendTo(id, number - 1));
            scheduleLayout();
            publish();
        }
        break;
    case TilingCommand::Float:
        if (place)
        {
            tiling::Workspace& workspace = m_desktop->workspace(*place);
            workspace.toggleFloating(id);
            if (!workspace.floating(id))
            {
                remember(id, window);
            }
            scheduleLayout();
        }
        break;
    case TilingCommand::Fullscreen:
        m_desktop->activeWorkspace(monitor).toggleMonocle();
        scheduleLayout();
        publish();
        break;
    case TilingCommand::NextLayout:
        m_desktop->activeWorkspace(monitor).cycleLayout();
        scheduleLayout();
        publish();
        break;
    case TilingCommand::Promote:
        if (place)
        {
            m_desktop->workspace(*place).promote(id);
            scheduleLayout();
        }
        break;
    default:
        break;
    }
    return slides;
}

void TilerApp::focusToward(tiling::Direction direction)
{
    const tiling::WindowId id = idOf(foreground());
    const auto place = m_desktop->find(id);
    const std::size_t monitor = place ? place->monitor : currentMonitor();
    if (place && m_desktop->shown(id))
    {
        const tiling::Workspace& workspace = m_desktop->workspace(*place);
        if (const auto next = workspace.neighborOf(id, direction, m_desktop->area(monitor), options(monitor)))
        {
            focus(windowOf(*next));
            return;
        }
    }
    // Past the last window: the monitor that way (or, from a window not ours, this monitor's).
    const auto other = place ? m_desktop->monitorToward(monitor, direction) : std::optional(monitor);
    if (!other)
    {
        return;
    }
    if (const auto focused = m_desktop->activeWorkspace(*other).focused())
    {
        focus(windowOf(*focused));
    }
    else
    {
        // Nothing there: the mouse goes, so the next window opens on it.
        const tiling::Rect& area = m_desktop->area(*other);
        SetCursorPos((area.left + area.right) / 2, (area.top + area.bottom) / 2);
    }
}

void TilerApp::moveToward(tiling::Direction direction)
{
    const tiling::WindowId id = idOf(foreground());
    const auto place = m_desktop->find(id);
    if (!place || !m_desktop->shown(id) || m_desktop->workspace(*place).floating(id))
    {
        return;
    }
    tiling::Workspace& workspace = m_desktop->workspace(*place);
    if (!workspace.exchange(id, direction, m_desktop->area(place->monitor), options(place->monitor)))
    {
        if (const auto other = m_desktop->monitorToward(place->monitor, direction))
        {
            m_minimums.erase(id); // in pixels of the scale it had
            tiling::Change change = m_desktop->moveToMonitor(id, *other);
            change.focus.reset();
            apply(std::move(change));
        }
    }
    scheduleLayout();
    publish();
}

void TilerApp::goTo(std::size_t monitor, int workspace, int side)
{
    if (!m_desktop)
    {
        return;
    }
    if (side == 0 && monitor < m_desktop->monitorCount())
    {
        const int now = m_desktop->active(monitor);
        side = workspace > now ? 1 : workspace < now ? -1 : 0; // a higher number is to the right
    }
    tiling::Change change = m_desktop->goTo(monitor, workspace);
    m_switchedAt = GetTickCount64();
    if (!mac())
    {
        // In their slots and on top before the old ones go (v1.6: they showed under the old ones, where
        // they had been, and moved after: a cascade and a jolt at every switch). With animations, they
        // slide in from the side the workspace is on.
        placeComing(change.show, side);
    }
    apply(std::move(change));
    layout(); // whatever is not in its place yet (a window that came from another monitor)
    publish();
}

void TilerApp::syncMonitors()
{
    if (!m_desktop)
    {
        return;
    }
    m_monitors = monitorsNow();
    m_minimums.clear(); // in pixels of the scales there were
    apply(m_desktop->setMonitors(m_monitors));
    if (mac())
    {
        // Windows shows one virtual desktop on every monitor, a new one too.
        for (std::size_t m = 0; m < m_desktop->monitorCount(); ++m)
        {
            m_desktop->goTo(m, std::min(m_virtualState.current, m_desktop->workspaceCount() - 1));
        }
    }
    scheduleLayout();
    publish();
}

void TilerApp::syncDesktops()
{
    if (!m_desktop || !m_virtual || !mac())
    {
        return;
    }
    const VirtualDesktops::State before = m_virtualState;
    m_virtualState = m_virtual->read();
    const int count =
        static_cast<int>(std::min<std::size_t>(m_virtualState.desktops.size(), domain::kMaxWorkspaces));
    if (m_virtualState.desktops.size() != before.desktops.size() || m_virtualState.current != before.current)
    {
        log::info("tiler: {} virtual desktop(s), number {} shown", m_virtualState.desktops.size(),
                  m_virtualState.current + 1);
    }
    m_desktop->setWorkspaceCount(count);
    // Windows moved to another desktop with Win+Tab: they follow.
    for (const tiling::WindowId id : m_desktop->all())
    {
        const auto desktop = m_virtual->desktopOf(windowOf(id), m_virtualState);
        const auto place = m_desktop->find(id);
        if (desktop && place && *desktop != place->workspace && *desktop < count)
        {
            m_desktop->sendTo(id, *desktop);
        }
    }
    for (std::size_t m = 0; m < m_desktop->monitorCount(); ++m)
    {
        m_desktop->goTo(m, std::min(m_virtualState.current, count - 1));
    }
    scheduleLayout();
    publish();
}

void TilerApp::updateBorder(Window focused)
{
    const tiling::WindowId id = idOf(focused);
    std::optional<std::uint32_t> color;
    if (m_plan && m_plan->settings.border && m_desktop && m_desktop->find(id))
    {
        color = colorref(m_plan->border);
    }
    if (m_bordered && (!color || *m_bordered != id))
    {
        setBorder(windowOf(*m_bordered), m_looks.border()); // the look's border, or Windows'
        m_bordered.reset();
    }
    if (color && m_bordered != id)
    {
        setBorder(focused, color);
        m_bordered = id;
    }
}

void TilerApp::scheduleSave()
{
    SetTimer(static_cast<HWND>(m_window), kSaveTimer, 300, nullptr);
}

void TilerApp::save()
{
    std::error_code ec;
    // An admin app's windows a past tiler hid stay listed until a tiler that may move them puts them back.
    std::erase_if(m_waiting, [](const tiling::Original& original) {
        return IsWindow(static_cast<HWND>(windowOf(original.window))) == FALSE;
    });
    auto painted = m_looks.painted();
    if (painted && painted->windows.empty())
    {
        painted.reset();
    }
    if (m_originals.empty() && m_waiting.empty() && !painted)
    {
        std::filesystem::remove(m_windowsFile, ec);
        return;
    }
    std::vector<tiling::Original> windows;
    windows.reserve(m_originals.size() + m_waiting.size());
    for (auto [id, original] : m_originals)
    {
        original.hidden = m_hidden.contains(id);
        windows.push_back(original);
    }
    for (const auto& waiting : m_waiting)
    {
        if (!m_originals.contains(waiting.window))
        {
            windows.push_back(waiting);
        }
    }
    const std::string text = tiling::toJson(windows, painted);
    const auto* bytes = reinterpret_cast<const std::byte*>(text.data());
    // Not flushed to the disk: it is written at every switch, and a crash of the tiler (what it is for)
    // leaves it in Windows' cache all the same.
    if (auto written = platform::writeFileAtomic(m_windowsFile, std::span(bytes, text.size()),
                                                 platform::Durability::Cached);
        !written)
    {
        log::warn("tiler: cannot keep the list of windows to put back: {}", written.error().toString());
    }
}

void TilerApp::publish()
{
    m_shared.write([this](tiling::SharedState& state) {
        state.mode = static_cast<std::uint8_t>(m_plan ? m_plan->settings.mode : domain::TilingMode::Linux);
        state.paused = m_desktop ? 0 : 1;
        state.workspaces = m_desktop ? static_cast<std::uint32_t>(m_desktop->workspaceCount()) : 0;
        const std::size_t count =
            m_desktop ? std::min(m_desktop->monitorCount(), tiling::kMaxSharedMonitors) : 0;
        state.monitorCount = static_cast<std::uint32_t>(count);
        for (std::size_t m = 0; m < count; ++m)
        {
            tiling::SharedMonitor& out = state.monitors.at(m);
            const tiling::Rect bounds = m < m_monitors.size() ? m_monitors[m].bounds : tiling::Rect{};
            out.left = bounds.left;
            out.top = bounds.top;
            out.right = bounds.right;
            out.bottom = bounds.bottom;
            out.occupied = m_desktop->occupied(m);
            out.active = static_cast<std::uint8_t>(m_desktop->active(m));
            out.layout = static_cast<std::uint8_t>(m_desktop->activeWorkspace(m).layout());
        }
    });
}

} // namespace rmw::tilerapp
