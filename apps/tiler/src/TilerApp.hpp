#pragma once

#include "Animator.hpp"
#include "DropHint.hpp"
#include "KeyHook.hpp"
#include "Looks.hpp"
#include "SharedBlock.hpp"
#include "VirtualDesktops.hpp"
#include "WindowOps.hpp"

#include "rmw/platform/Supervisor.hpp"
#include "rmw/tiling/Desktop.hpp"
#include "rmw/tiling/Plan.hpp"
#include "rmw/tiling/Shared.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace rmw::tilerapp
{

// rmw-tiler's window thread (M13): it follows the plan file, hears what windows do (WinEvents, out
// of context), keeps rmw::tiling's model of every monitor's workspaces and puts the windows where
// the model says. Whatever ends it — the plan gone, the core gone, the session ending, Toggle — every
// window goes back where it was; a crash leaves <data>\tiler\windows.json for whoever comes next.
class TilerApp
{
public:
    // Why run() ended.
    enum class Ending : std::uint8_t
    {
        Done,    // the plan went, the core went, the session ended: every window is back
        Failed,  // it could not even start
        BeAdmin, // the plan asks for advanced mode: an elevated copy takes over
        BePlain, // (the elevated copy) the plan no longer asks for it: the plain one takes over
    };

    struct Options
    {
        bool elevated = false;      // this process runs as administrator
        bool adminDeclined = false; // the person said no to the UAC prompt: no asking again for now
        bool elevatedCopy = false;  // started elevated by a plain tiler (advanced mode)
    };

    // `core`: what ends it — the core's process, or (the elevated copy) the plain tiler's — or null
    // when started by hand.
    TilerApp(std::filesystem::path planFile, platform::Heartbeat& heartbeat, void* core, Options options);
    ~TilerApp();
    TilerApp(const TilerApp&) = delete;
    TilerApp& operator=(const TilerApp&) = delete;
    TilerApp(TilerApp&&) = delete;
    TilerApp& operator=(TilerApp&&) = delete;

    // Until the plan goes away, the core ends, the session ends or advanced mode changes.
    [[nodiscard]] Ending run();

private:
    struct Access;

    [[nodiscard]] static void* makeControlWindow();
    std::intptr_t handle(std::uint32_t message, std::uintptr_t wParam, std::intptr_t lParam);
    void onEvent(std::uint32_t event, Window window);
    void onForeground(Window window);
    void onMoved(Window window);

    // False when there is no plan (anymore).
    bool readPlan();
    void applyPlan(tiling::Plan plan);
    [[nodiscard]] std::vector<domain::TilingKey> hookKeys() const;
    void start(); // every window there is joins
    void stop();  // every window back; nothing is ours
    void adopt(Window window);
    // A window that has just shown, into the place it will have, before it is known to stay: nobody sees it
    // where its app put it. The others make room when it joins (adopt).
    void placeEarly(Window window);
    // Sooner still: one that has just been made, and is not shown yet. Most apps take a moment between the
    // two.
    void onBorn(Window window);
    void prepareUnborn(tiling::WindowId id);
    // The place it would get if it joined now; none if it would not be placed.
    [[nodiscard]] std::optional<tiling::Rect> slotFor(Window window) const;
    // `gone`: it closed. Otherwise it may come back (minimized, hidden by its app), and finds its place.
    void forget(Window window, bool gone);
    void remember(tiling::WindowId id, Window window);
    void apply(tiling::Change change);
    void hideFollowers(tiling::WindowId owner);
    void showFollowers(tiling::WindowId owner);

    void scheduleLayout();
    void layout();
    void settle();
    // In Mac mode, whether `window` is on the virtual desktop shown now (focusing one on another desktop
    // makes Windows go there).
    [[nodiscard]] bool onShownDesktop(Window window) const;
    // The windows a workspace switch brings, shown in their slots and above the ones that go; with
    // animations, from `side` (+1: they come from the right, -1: from the left, 0: in place).
    void placeComing(std::span<const tiling::WindowId> coming, int side);
    // A window larger than its slot although it is at its place: the app keeps a smallest size of its own.
    // Remembered (true), so the next layout gives it room.
    bool learnMinimum(tiling::WindowId id, const tiling::Rect& frame, const tiling::Rect& slot);
    // Where a window goes: its slot, grown to the size the app keeps, inside the monitor's area.
    [[nodiscard]] tiling::Rect targetOf(tiling::WindowId id, const tiling::Rect& slot,
                                        const tiling::Rect& area) const;
    [[nodiscard]] bool animations() const noexcept;
    // The Ctrl+Win+arrow slides it wants sent (Mac style; negative: to the left), for KeyHook::answer.
    int command(domain::TilingCommand command, int number);
    // The person has a window in the hand: pulled by an edge, those beside it follow at once; carried, a
    // sheet shows where it will land.
    void takeInHand(tiling::WindowId id, Window window);
    void followHand();
    struct Landing
    {
        std::size_t monitor = 0;
        std::optional<tiling::WindowId> target; // the window there; none: the monitor is empty
        std::optional<tiling::Direction> side;  // beside it; none: they trade places
        tiling::Rect at;                        // the place it gets
    };
    [[nodiscard]] std::optional<Landing> landingNow() const;
    void letGoOfHand();
    // Nobody we know has the keyboard (the window that had it went away): the last one in focus here gets it.
    void checkFocus();
    void focusToward(tiling::Direction direction);
    void moveToward(tiling::Direction direction);
    // `side`: where the windows come from (see placeComing); 0 works it out from the numbers.
    void goTo(std::size_t monitor, int workspace, int side = 0);
    void syncMonitors();
    void syncDesktops(); // the Mac style: Windows' virtual desktops changed
    void updateBorder(Window focused);
    void scheduleSave();
    void save();
    void publish();
    [[nodiscard]] std::size_t currentMonitor() const;
    [[nodiscard]] tiling::LayoutOptions options(std::size_t monitor) const;
    [[nodiscard]] bool mac() const noexcept;

    std::filesystem::path m_planFile;
    std::filesystem::path m_windowsFile;
    platform::Heartbeat* m_heartbeat;
    void* m_core;
    Options m_options;
    Ending m_ending = Ending::Done;
    void* m_window = nullptr; // the control window (hidden, top-level: it hears the session end)
    SharedBlock m_shared;     // what the bars read
    void* m_planWatch = nullptr;
    std::string m_planText;
    std::optional<tiling::Plan> m_plan;
    std::unique_ptr<tiling::Desktop> m_desktop; // null while off (Toggle) or before the start
    std::vector<tiling::Monitor> m_monitors;
    std::map<tiling::WindowId, tiling::Original> m_originals;              // what goes back
    std::set<tiling::WindowId> m_hidden;                                   // hidden by us
    std::map<tiling::WindowId, std::vector<tiling::WindowId>> m_followers; // dialogs hidden with them
    std::map<tiling::WindowId, tiling::Rect> m_targets;                    // where the shown ones go
    std::map<tiling::WindowId, Insets> m_insets; // the hidden ones' borders, read as they hid
    std::set<tiling::WindowId> m_justShown;      // shown in place this moment: settle() looks at them
    std::optional<tiling::WindowId> m_bordered;
    std::optional<tiling::WindowId> m_pendingFocus;
    // Shown a moment ago (when, GetTickCount64): tiled if still there kAdoptDelayMs later.
    std::map<tiling::WindowId, std::uint64_t> m_appearing;
    bool m_adoptTimer = false;
    // Made a moment ago and not shown yet.
    struct Unborn
    {
        tiling::Original original; // where its app had it
        std::optional<tiling::Rect> slot;
        std::optional<tiling::Rect> seen; // where it was when we last looked
        std::uint64_t since = 0;          // GetTickCount64
    };
    std::map<tiling::WindowId, Unborn> m_unborn;
    std::vector<tiling::Original> m_waiting; // an admin app's windows a past tiler hid: kept in the file
    std::map<tiling::WindowId, tiling::Rect> m_dragFrom; // where a window was when the person took it
    // The tiled one in the hand now.
    struct Hand
    {
        tiling::WindowId window = 0;
        tiling::Workspace before; // its workspace as it was
        tiling::Place place;
        bool pulled = false;                    // by an edge
        std::map<tiling::WindowId, Pace> paces; // of the ones that follow
    };
    std::optional<Hand> m_hand;
    DropHint m_hint;
    std::set<tiling::WindowId> m_fresh;   // joined since the last layout: they go to their place, not slide
    std::set<tiling::WindowId> m_touched; // moved, and not drawn again yet
    int m_focusTries = 0;
    std::uint64_t m_switchedAt = 0;       // our last workspace switch (GetTickCount64)
    tiling::MinimumSizes m_minimums;      // what each app refused to go under (learnMinimum)
    std::set<tiling::WindowId> m_refused; // not in its place in a round of settle(), although its app answers
    std::unique_ptr<Animator> m_animator; // windows sliding to their places
    std::unique_ptr<KeyHook> m_keys;
    Looks m_looks; // the rice's [windows] (M14): with tiling or alone
    std::unique_ptr<VirtualDesktops> m_virtual;
    VirtualDesktops::State m_virtualState;
    std::vector<void*> m_hooks; // HWINEVENTHOOK
    bool m_paused = false;
    bool m_quit = false;
    int m_settleRounds = 0;
    std::uint64_t m_lastAreaCheck = 0; // GetTickCount64
    bool m_toldMacSend = false;
};

} // namespace rmw::tilerapp
