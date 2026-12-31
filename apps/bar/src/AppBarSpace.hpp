#pragma once

#include "rmw/bar/Geometry.hpp"

#include <cstdint>
#include <functional>

namespace rmw::barapp
{

// The place a bar holds on its monitor — an app bar, in Windows' words — by a hidden window of its own. A bar
// made again (another widget, another order) takes it over from the one before it: the work area does not
// change, and no maximized window moves twice.
class AppBarSpace
{
public:
    explicit AppBarSpace(void* monitor); // HMONITOR
    ~AppBarSpace();                      // gives everything back
    AppBarSpace(const AppBarSpace&) = delete;
    AppBarSpace& operator=(const AppBarSpace&) = delete;
    AppBarSpace(AppBarSpace&&) = delete;
    AppBarSpace& operator=(AppBarSpace&&) = delete;

    // The bar it belongs to now hears what the shell says to its app bars (ABN_*).
    void setOnNotified(std::function<void(unsigned what, std::intptr_t parameter)> notified)
    {
        m_notified = std::move(notified);
    }

    // Among the shell's app bars: every bar is one, so that it hears of fullscreen apps. False while Explorer
    // does not take it.
    bool enroll();
    [[nodiscard]] bool enrolled() const noexcept { return m_enrolled; }
    // Asks for `wanted` along the edge (ABE_*); what the shell grants, with the depth asked for.
    bar::Rect take(unsigned edge, const bar::Rect& wanted);

    [[nodiscard]] void* window() const noexcept { return m_window; } // HWND
    [[nodiscard]] void* monitor() const noexcept { return m_monitor; }
    // What was granted last; empty when nothing was asked.
    [[nodiscard]] const bar::Rect& granted() const noexcept { return m_granted; }
    // The work area was set by us (Explorer left the strip in it): announced when it is given back.
    [[nodiscard]] bool claimed() const noexcept { return m_claimed; }
    void claim() noexcept { m_claimed = true; }

private:
    struct Access;

    void* m_monitor;
    void* m_window = nullptr;
    bool m_enrolled = false;
    bool m_claimed = false;
    bar::Rect m_granted;
    std::function<void(unsigned, std::intptr_t)> m_notified;
};

} // namespace rmw::barapp
