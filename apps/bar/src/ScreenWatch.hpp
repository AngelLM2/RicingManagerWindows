#pragma once

#include <slint.h>

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>
#include <vector>

namespace rmw::barapp
{

// What of Windows' own is over the desktop.
enum class Switcher : std::uint8_t
{
    None,
    AltTab,   // the window switcher
    TaskView, // Win+Tab: every window and desktop
};

// By the class of the window in front, and whether Alt is held (the two share a window on Windows 11).
[[nodiscard]] Switcher switcherOf(std::wstring_view windowClass, bool altHeld) noexcept;

// A game or a video fills that monitor (HMONITOR), over everything of ours.
[[nodiscard]] bool fullscreenOn(void* monitor) noexcept;

// When the bars get out of Windows' way: its window switcher and Task View (a bar at the top of the screen
// lies over them), and a window dragged to the top edge, where Windows 11 opens its snap layouts. WinEvent
// hooks out of context, and a timer only while one of them is there. UI thread; one per process.
class ScreenWatch
{
public:
    struct State
    {
        Switcher switcher = Switcher::None;
        bool dragging = false; // a window is being moved, with the mouse at...
        std::int32_t x = 0;
        std::int32_t y = 0;
    };
    // `changed`: whenever it may matter; `front`: the window in front changed, or one was put away or brought
    // back.
    ScreenWatch(std::function<void(const State&)> changed, std::function<void()> front);
    ~ScreenWatch();
    ScreenWatch(const ScreenWatch&) = delete;
    ScreenWatch& operator=(const ScreenWatch&) = delete;
    ScreenWatch(ScreenWatch&&) = delete;
    ScreenWatch& operator=(ScreenWatch&&) = delete;

private:
    struct Access;
    void look();

    std::function<void(const State&)> m_changed;
    std::function<void()> m_front;
    std::vector<void*> m_hooks; // HWINEVENTHOOK
    State m_state;
    std::chrono::steady_clock::time_point m_since; // the switcher is there
    slint::Timer m_timer;
};

} // namespace rmw::barapp
