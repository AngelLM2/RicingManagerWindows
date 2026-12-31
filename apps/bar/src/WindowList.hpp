#pragma once

#include "AppFaces.hpp"
#include "Widgets.hpp"

#include "rmw/providers/Windows.hpp"

#include <slint.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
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
        std::wstring identity;               // providers::appIdentity
        std::shared_ptr<const AppFace> face; // its app's; never null
        bool attention = false;              // it asked to be looked at (a flashing taskbar button)
        std::uint64_t used = 0;              // the larger, the later it was in front
        std::chrono::steady_clock::time_point since;
    };

    static WindowTracker& instance();
    ~WindowTracker();
    WindowTracker(const WindowTracker&) = delete;
    WindowTracker& operator=(const WindowTracker&) = delete;
    WindowTracker(WindowTracker&&) = delete;
    WindowTracker& operator=(WindowTracker&&) = delete;

    [[nodiscard]] std::size_t subscribe(std::function<void()> changed);
    void unsubscribe(std::size_t id);

    // Oldest first, like the taskbar; a window keeps its place while its virtual desktop is away.
    [[nodiscard]] const std::vector<Entry>& windows() const noexcept { return m_windows; }
    [[nodiscard]] const Entry* find(void* window) const noexcept;
    // The one in front, or the one a dialog in front belongs to. While something of ours is open in front (Start,
    // the tray's panel): the one before.
    [[nodiscard]] void* foreground() const noexcept { return m_foreground; }

    // Windows tells the shell's helpers that a window flashes (HSHELL_FLASH; BarApp hears it).
    void asksForAttention(void* window);
    // Called when one starts to.
    void setOnAttention(std::function<void()> asked) { m_onAttention = std::move(asked); }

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
    void refresh(bool facesToo = false);
    void tell();

    std::unique_ptr<providers::WindowEventHooks> m_hooks;
    std::vector<Entry> m_windows;
    std::map<void*, std::uint64_t> m_places; // a window's place in line, also while it is not shown
    std::uint64_t m_nextPlace = 1;
    std::uint64_t m_uses = 0;
    void* m_foreground = nullptr;
    std::map<std::size_t, std::function<void()>> m_subscribers;
    std::size_t m_nextSubscriber = 1;
    std::function<void()> m_onAttention;
    bool m_scheduled = false;
    bool m_lookAgain = false; // at the new ones, once they have said who they are
};

// The "windows" widget: a tile per window with its app's icon; the one in front has the app's name too
// (labels = false: not). The window's title is the tip; the right button opens its menu, the middle one its
// app once more. icons = "line": our line icons, with the one in front on the accent.
[[nodiscard]] std::unique_ptr<Provider> makeWindowListProvider(const bar::Slot& slot,
                                                               const Instance& instance);

} // namespace rmw::barapp
