#pragma once

#include "Glass.hpp"

#include "rmw/bar/Geometry.hpp"

#include <slint.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace rmw::barapp
{

// The wallpaper behind our glass, blurred once for each monitor. Asked of Windows and read from its file on a
// thread of its own; until it comes, there is none. One per process, UI thread.
class Backdrop
{
public:
    static Backdrop& instance();
    Backdrop(const Backdrop&) = delete;
    Backdrop& operator=(const Backdrop&) = delete;
    Backdrop(Backdrop&&) = delete;
    Backdrop& operator=(Backdrop&&) = delete;

    // The wallpaper may have changed: read again. Subscribers hear when it did.
    void refresh();
    [[nodiscard]] std::size_t subscribe(std::function<void()> changed);
    void unsubscribe(std::size_t id);

    [[nodiscard]] bool ready() const noexcept { return !m_views.empty(); }
    // What is behind that part of the screen, `width` x `height` pixels; an empty picture when nobody knows.
    [[nodiscard]] slint::Image behind(const bar::Rect& part, int width, int height) const;
    // The same, a pixel for each of the screen's, 0xFFRRGGBB: for a window drawn by hand (the bar).
    [[nodiscard]] std::vector<std::uint32_t> pixelsBehind(const bar::Rect& part) const;
    [[nodiscard]] std::optional<domain::Color> colorBehind(const bar::Rect& part) const;
    // The colors of the main monitor's wallpaper, to choose from.
    [[nodiscard]] const std::vector<domain::Color>& colors() const noexcept { return m_colors; }
    void shutdown();

private:
    struct View
    {
        bar::Rect screen;
        GlassPicture glass;
    };
    struct Answer
    {
        std::vector<View> views;
        std::vector<domain::Color> colors;
    };

    Backdrop() = default;
    ~Backdrop() = default;
    [[nodiscard]] static Answer read();
    [[nodiscard]] const View* viewOf(const bar::Rect& part) const noexcept;

    std::vector<View> m_views;
    std::vector<domain::Color> m_colors;
    std::map<std::size_t, std::function<void()>> m_subscribers;
    std::size_t m_next = 1;
    bool m_reading = false;
    bool m_again = false; // asked while it was reading
    bool m_gone = false;
};

} // namespace rmw::barapp
