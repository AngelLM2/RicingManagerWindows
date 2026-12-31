#pragma once

#include "WindowOps.hpp"

#include <cstdint>
#include <optional>

namespace rmw::tilerapp
{

// Where a window being dragged will land: a see-through sheet in the rice's color, right under the window in
// the person's hand. It glides from one place to the next.
class DropHint
{
public:
    DropHint() = default;
    ~DropHint();
    DropHint(const DropHint&) = delete;
    DropHint& operator=(const DropHint&) = delete;
    DropHint(DropHint&&) = delete;
    DropHint& operator=(DropHint&&) = delete;

    // `under`: the window in the hand. `glides`: from where it is now; otherwise it is there at once.
    void show(const tiling::Rect& at, Window under, std::uint32_t colorref, bool glides);
    void step(); // one more frame of its way
    void hide();
    [[nodiscard]] bool shown() const noexcept { return m_to.has_value(); }

private:
    bool ensure(std::uint32_t colorref);

    void* m_window = nullptr;
    void* m_brush = nullptr;
    std::uint32_t m_color = 0;
    std::optional<tiling::Rect> m_to;
    double m_left = 0.0; // where it is now
    double m_top = 0.0;
    double m_right = 0.0;
    double m_bottom = 0.0;
    double m_cover = 0.0; // 0..1
};

} // namespace rmw::tilerapp
