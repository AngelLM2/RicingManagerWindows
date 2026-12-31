#pragma once

#include "Glass.hpp"
#include "Material.hpp"

#include "rmw/bar/Geometry.hpp"

#include <slint.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace rmw::barapp
{

// What a card (or a bar) made like that looks like, `width` x `height` pixels, over that part of the picture
// behind it; over its own color while there is none (`glass` null).
[[nodiscard]] slint::Image groundOver(const GlassPicture* glass, const GlassRect& share, int width,
                                      int height, const Finish& finish);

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

    // The wallpaper may have changed: looked at again, and read when it did. Subscribers hear of it.
    void refresh();
    [[nodiscard]] std::size_t subscribe(std::function<void()> changed);
    void unsubscribe(std::size_t id);

    [[nodiscard]] bool ready() const noexcept { return !m_views.empty(); }
    // What is behind that part of the screen, `width` x `height` pixels; an empty picture when nobody knows.
    [[nodiscard]] slint::Image behind(const bar::Rect& part, int width, int height) const;
    // What a card (or a bar) made like that looks like there, `width` x `height` pixels: there always is one,
    // over its own color while nobody knows the wallpaper.
    [[nodiscard]] slint::Image ground(const bar::Rect& part, int width, int height,
                                      const Finish& finish) const;
    // The same, a pixel for each of the screen's, 0xFFRRGGBB: for a window drawn by hand (the bar).
    [[nodiscard]] std::vector<std::uint32_t> groundPixels(const bar::Rect& part, const Finish& finish) const;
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
        std::vector<View> views; // none: it is the one that was there
        std::vector<domain::Color> colors;
        std::wstring said;
    };
    struct Watch;

    Backdrop();
    ~Backdrop();
    [[nodiscard]] static Answer read(const std::wstring& last);
    [[nodiscard]] const View* viewOf(const bar::Rect& part) const noexcept;
    // Told of every change of the wallpaper, whoever makes it.
    void watch();

    std::unique_ptr<Watch> m_watch;
    std::uint64_t m_changes = 0;
    std::wstring m_said; // what was on the screens when it was read: files, places, sizes
    std::vector<View> m_views;
    std::vector<domain::Color> m_colors;
    std::map<std::size_t, std::function<void()>> m_subscribers;
    std::size_t m_next = 1;
    bool m_reading = false;
    bool m_again = false; // asked while it was reading
    bool m_gone = false;
};

} // namespace rmw::barapp
