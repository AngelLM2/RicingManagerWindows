#pragma once

#include "AppFaces.hpp"
#include "Widgets.hpp"

#include "rmw/providers/Windows.hpp"

#include <slint.h>

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace rmw::barapp
{

// The windows a taskbar shows (the Alt+Tab rules: visible, unowned or app windows, not tool
// windows, not cloaked — so not those of other virtual desktops), kept current by WinEvent hooks.
// The hooks are out of context: nothing of ours goes into other processes. One per process.
class WindowTracker
{
public:
    struct Entry
    {
        void* window = nullptr; // HWND
        std::string title;
        AppFace face; // its app's
        bool iconLoaded = false;
        bool appIcon = false; // the app's (the Shell's): a new title does not change it
    };

    static WindowTracker& instance();
    ~WindowTracker();
    WindowTracker(const WindowTracker&) = delete;
    WindowTracker& operator=(const WindowTracker&) = delete;
    WindowTracker(WindowTracker&&) = delete;
    WindowTracker& operator=(WindowTracker&&) = delete;

    [[nodiscard]] std::size_t subscribe(std::function<void()> changed);
    void unsubscribe(std::size_t id);

    // Oldest first, like the taskbar.
    [[nodiscard]] const std::vector<Entry>& windows() const noexcept { return m_windows; }
    [[nodiscard]] void* foreground() const noexcept { return m_foreground; }

    // Brings a window forward, or minimizes it when it already is in front (what a taskbar
    // button does).
    static void activate(void* window);

    // A window's icon as its app drew it (plugins show it).
    [[nodiscard]] static slint::Image iconOf(const Entry& entry);

    // The apps' icons are drawn again (the rice's program icons changed).
    void forgetIcons();

private:
    struct Access;
    WindowTracker();
    void schedule();
    void refresh();
    // The app's icon from the Shell (sharp at any scale); the window's own otherwise. `fromApp` says which.
    static AppFace faceFor(void* window, bool& fromApp);

    std::unique_ptr<providers::WindowEventHooks> m_hooks;
    std::vector<Entry> m_windows;
    void* m_foreground = nullptr;
    std::map<std::size_t, std::function<void()>> m_subscribers;
    std::size_t m_nextSubscriber = 1;
    bool m_scheduled = false;
};

// The "windows" widget: a tile per window with its app's icon; the one in front has the app's name too
// (labels = false: not). The window's title is the tip. icons = "color": the apps' own icons, not the line ones.
[[nodiscard]] std::unique_ptr<Provider> makeWindowListProvider(const bar::Slot& slot,
                                                               const Instance& instance);

} // namespace rmw::barapp
