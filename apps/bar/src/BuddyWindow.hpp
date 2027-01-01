#pragma once

#include "BuddyVoice.hpp"

#include "rmw/bar/BuddyMind.hpp"
#include "rmw/domain/Color.hpp"
#include "rmw/domain/Settings.hpp"
#include "rmw/providers/Volume.hpp"

#include <chrono>
#include <cstdint>
#include <memory>

namespace rmw::barapp
{

// The companion of the mouse, on the screen: a small window over everything that no click ever touches. It
// hears the mouse alone (MouseEar), and hides while a game or a video fills the screen. Running it is drawn
// with the screen; sitting, some times a second; asleep, a few.
class BuddyWindow
{
public:
    // `greets`: it was asked for just now, and says hello.
    BuddyWindow(domain::BuddySettings settings, domain::Color scarf, bool greets);
    ~BuddyWindow();
    BuddyWindow(const BuddyWindow&) = delete;
    BuddyWindow& operator=(const BuddyWindow&) = delete;
    BuddyWindow(BuddyWindow&&) = delete;
    BuddyWindow& operator=(BuddyWindow&&) = delete;

    void wear(const domain::BuddySettings& settings, domain::Color scarf);

private:
    struct Access;

    std::intptr_t handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam);
    void tick();
    void wake(); // the next tick, soon
    void look(); // where the pointer is, and on which monitor
    void speak();
    void draw();
    void release() noexcept;

    domain::BuddySettings m_settings;
    domain::Color m_scarf;
    bar::buddy::Kind m_kind = bar::buddy::Kind::Cat;
    bar::buddy::Mind m_mind;
    BuddyVoice m_voice;
    std::size_t m_ear = 0;
    void* m_window = nullptr;  // HWND
    void* m_monitor = nullptr; // HMONITOR, the pointer's
    float m_zoom = 1.0F;       // pixels to the unit
    bool m_framed = false;     // the next frame of the screen was asked for
    bool m_away = false;
    bool m_shown = false;
    std::chrono::steady_clock::time_point m_last;
    std::chrono::steady_clock::time_point m_looked; // for a full-screen app
    std::chrono::steady_clock::time_point m_waited; // for the pointer that says something loads

    bar::buddy::Picture m_picture;
    void* m_dc = nullptr;     // HDC
    void* m_bitmap = nullptr; // HBITMAP
    void* m_old = nullptr;    // HGDIOBJ
    void* m_bits = nullptr;
    int m_width = 0;
    int m_height = 0;

    std::shared_ptr<BuddyWindow*> m_self; // for what comes from other threads; empty once it is gone
    std::unique_ptr<providers::VolumeWatcher> m_volume; // last: stops before the rest goes
};

} // namespace rmw::barapp
