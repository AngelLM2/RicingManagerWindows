#pragma once

#include "Pet.hpp"

#include "rmw/bar/Geometry.hpp"

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>

namespace rmw::barapp
{

// What the pet stands on now.
struct PetGround
{
    PetMind::Ledge ledge; // physical pixels of the screen
    double scale = 1.0;
    void* monitor = nullptr; // HMONITOR
};

// The pet on the screen: a small window with nothing of itself but the pet, over the others. A click pets it,
// a drag lifts it, a right click opens its menu. While it sits or sleeps it is drawn a few times a second;
// away (behind a fullscreen app) not at all. A menu that opens over it is one more thing to climb: it stands
// on top of it until that closes.
class PetWindow
{
public:
    struct Host
    {
        std::function<PetGround()> ground; // asked all the time: the bar moves, grows and hides
        std::function<void()> menu;
    };

    PetWindow(domain::PetConfig pet, Host host);
    ~PetWindow();
    PetWindow(const PetWindow&) = delete;
    PetWindow& operator=(const PetWindow&) = delete;
    PetWindow(PetWindow&&) = delete;
    PetWindow& operator=(PetWindow&&) = delete;

    // Another coat, another color.
    void wear(const domain::PetConfig& pet);
    void nap();
    // Something it stands behind of, or on, opened or closed.
    void look() { wake(); }
    // The room it takes where it is, on its feet: its own menu leaves that in sight.
    [[nodiscard]] bar::Rect standing() const { return standingAt(m_mind.y()); }

private:
    struct Access;

    std::intptr_t handle(unsigned message, std::uintptr_t wParam, std::intptr_t lParam);
    void tick();
    // On top of the menu that is over it, if one is. False: there is no room up there.
    [[nodiscard]] bool climb();
    [[nodiscard]] bar::Rect standingAt(double floor) const;
    void wake(); // the next tick, soon
    void draw();
    void release() noexcept;

    domain::PetConfig m_pet;
    Host m_host;
    PetMind m_mind;
    void* m_window = nullptr; // HWND
    PetGround m_ground;
    std::chrono::steady_clock::time_point m_last;
    std::chrono::steady_clock::time_point m_looked; // for a fullscreen app
    bool m_away = false;
    bool m_shown = false;
    bool m_onMenu = false; // up there, and drawn over it

    providers::IconPixels m_drawn; // what the window shows
    std::int32_t m_left = 0;
    std::int32_t m_top = 0;
    void* m_dc = nullptr;     // HDC
    void* m_bitmap = nullptr; // HBITMAP
    void* m_old = nullptr;    // HGDIOBJ
    void* m_bits = nullptr;
    int m_width = 0; // of the bitmap
    int m_height = 0;

    bool m_pressed = false;
    bool m_dragged = false;
    std::int32_t m_pressX = 0;
    std::int32_t m_pressY = 0;
    double m_gripX = 0.0; // from the mouse to its feet
    double m_gripY = 0.0;
    struct Trace
    {
        std::chrono::steady_clock::time_point at;
        std::int32_t x = 0;
        std::int32_t y = 0;
    };
    std::deque<Trace> m_trace; // the last moments of the mouse: how fast it is let go of
};

} // namespace rmw::barapp
