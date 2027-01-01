#pragma once

#include <cstddef>
#include <functional>

namespace rmw::barapp
{

// What the mouse did, wherever it is: over any window of any app.
struct MouseNews
{
    enum class Button : unsigned char
    {
        None,
        Left,
        Right,
        Middle,
        Other,
    };
    Button pressed = Button::None;
    Button released = Button::None;
    float wheel = 0.0F; // notches, away from the hand
    bool moved = false; // where to: GetCursorPos
};

// Raw input, not a hook: Windows tells us after the fact, and a busy bar never holds the mouse back. A
// process has one listener alone for it, so all of ours share this one. UI thread. Nothing of the keyboard.
class MouseEar
{
public:
    static MouseEar& instance();
    MouseEar(const MouseEar&) = delete;
    MouseEar& operator=(const MouseEar&) = delete;
    MouseEar(MouseEar&&) = delete;
    MouseEar& operator=(MouseEar&&) = delete;

    // 0 when the mouse cannot be heard. `moves`: every movement too (they come by the thousand).
    [[nodiscard]] std::size_t subscribe(std::function<void(const MouseNews&)> heard, bool moves);
    void unsubscribe(std::size_t id);

private:
    struct Access;
    MouseEar() = default;
    ~MouseEar() = default;
    void listen(bool on);
};

} // namespace rmw::barapp
