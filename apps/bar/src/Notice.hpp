#pragma once

#include "PanelLook.hpp"

#include "rmw/bar/Plan.hpp"

#include <slint.h>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>

namespace rmw::barapp
{

// What is said once, in a corner of the main monitor, without taking the focus: a new version waits, or has
// just come. It waits for somebody to be there and for no game or film to fill the screen, and goes after a
// while that nobody touches it. UI thread.
class Notice
{
public:
    struct Events
    {
        std::function<PanelLook()> look;
        std::function<void()> install;
        // Nobody wants it now: said again another day.
        std::function<void()> later;
    };

    explicit Notice(Events events);
    ~Notice();
    Notice(const Notice&) = delete;
    Notice& operator=(const Notice&) = delete;
    Notice(Notice&&) = delete;
    Notice& operator=(Notice&&) = delete;

    // What the plan says now: nothing takes it away.
    void tell(const std::optional<bar::UpdateNotice>& notice);

private:
    [[nodiscard]] bool ensure();
    void look(); // whether it may show, or has for long enough
    void show();
    void hide();

    Events m_events;
    std::optional<bar::UpdateNotice> m_notice;
    std::optional<bar::UpdateNotice> m_answered; // the plan says it for a moment more
    Ui m_instance;
    MenuWindow* m_window = nullptr; // the instance's
    bar::Rect m_rect;
    std::chrono::steady_clock::duration m_seen{};
    std::chrono::steady_clock::time_point m_looked;
    slint::Timer m_timer;
};

} // namespace rmw::barapp
