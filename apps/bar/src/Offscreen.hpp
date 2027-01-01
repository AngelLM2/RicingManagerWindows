#pragma once

#include "BuiltUi.hpp"

#include "rmw/domain/Color.hpp"
#include "rmw/providers/Windows.hpp"

#include <slint-interpreter.h>
#include <slint-platform.h>

#include <cstddef>
#include <memory>
#include <span>
#include <string_view>
#include <utility>

namespace rmw::barapp
{

// One of our line icons (apps/bar/ui/icons) as pixels, `side` across, in that color: for what is drawn
// without Slint (a widget in the hand).
[[nodiscard]] providers::IconPixels lineIconPixels(std::string_view icon, int side,
                                                   const domain::Color& color);

// One of our screens (BuiltUi.hpp) on no monitor, for a picture of it. UI thread.
class OffscreenView
{
public:
    // Null when Slint gives no window for it.
    [[nodiscard]] static std::unique_ptr<OffscreenView> make(std::string_view screen);
    ~OffscreenView();
    OffscreenView(const OffscreenView&) = delete;
    OffscreenView& operator=(const OffscreenView&) = delete;
    OffscreenView(OffscreenView&&) = delete;
    OffscreenView& operator=(OffscreenView&&) = delete;

    [[nodiscard]] const Ui& instance() const noexcept { return m_instance; }
    [[nodiscard]] slint::Window& window() { return m_window->window(); }
    // As large as `width` x `height` pixels, `scale` of them to a logical one; draw() wants that many.
    void resize(int width, int height, double scale);
    void draw(std::span<slint::Rgb8Pixel> buffer, std::size_t stride);

private:
    OffscreenView(Ui instance, slint::platform::WindowAdapter* window)
        : m_instance(std::move(instance))
        , m_window(window)
    {
    }

    Ui m_instance;
    slint::platform::WindowAdapter* m_window; // Slint owns it
};

// While it draws one, the window Slint asks for is no window at all.
[[nodiscard]] bool offscreenWantsWindow() noexcept;
[[nodiscard]] std::unique_ptr<slint::platform::WindowAdapter> makeOffscreenWindow();

} // namespace rmw::barapp
