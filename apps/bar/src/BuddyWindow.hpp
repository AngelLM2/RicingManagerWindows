#pragma once

#include "BuddyVoice.hpp"
#include "DotPointer.hpp"

#include "rmw/bar/BuddyMind.hpp"
#include "rmw/domain/Color.hpp"
#include "rmw/domain/Settings.hpp"
#include "rmw/model/Model.hpp"
#include "rmw/providers/Volume.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <thread>
#include <utility>

namespace rmw::barapp
{

// The animal of the mouse, on the screen: a small window over everything that no click ever touches. It is
// the pointer (its paw on the dot that takes the arrow's place, DotPointer.hpp), or runs after the arrow. It
// hears the mouse alone (MouseEar), and leaves while a game or a video fills the screen, with Windows' arrow
// back. Running it is drawn with the screen; sitting, some times a second; asleep, a few.
class BuddyWindow
{
public:
    // `greets`: it was asked for just now, and says hello.
    // `folder`: the bar's, for what the core puts back after a bar that ended badly.
    BuddyWindow(domain::BuddySettings settings, domain::Color scarf, bool greets,
                std::filesystem::path folder);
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
    void bringModel(); // the person's own, on a thread of its own
    void put();                                                 // where the hand is now, as it is drawn
    [[nodiscard]] std::pair<long, long> place() const noexcept; // its window's corner
    void point();                                               // Windows' pointers, as they should be now
    void leave(); // for a while: another app has the whole screen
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
    bool m_pointerSeen = false;   // this PC has a pointer that shows
    bool m_pointerHidden = false; // ... and an app hides it now (a text being written)
    float m_screenZoom = 1.0F;    // pixels to a logical one
    float m_dotZoom = 0.0F;       // what the dot was made for; 0: it is to be made
    long m_drawnX = 0;            // the pointer, when it was drawn last
    long m_drawnY = 0;
    std::filesystem::path m_companions; // before the dot, which takes the folder
    DotPointer m_dot;
    std::chrono::steady_clock::time_point m_last;
    std::chrono::steady_clock::time_point m_looked; // for a full-screen app
    std::chrono::steady_clock::time_point m_waited; // for the pointer that says something loads

    // Their own model, when it is one: nothing until it is read.
    std::optional<model::Model> m_model;
    model::Life m_life;
    model::Painter m_painter;
    std::jthread m_reader;
    bool m_unread = false; // it could not be read: the plain arrow stays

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
