#pragma once

#include "rmw/bar/Geometry.hpp"
#include "rmw/domain/Rice.hpp"

#include <span>

// Where the desktop's widgets go. Physical pixels, like the bars' (Geometry.hpp).
namespace rmw::bar
{

struct DeskExtent
{
    double width = 0.0; // logical pixels
    double height = 0.0;
};

// Small is a square; medium two of them side by side, with the space between; large two rows of that.
[[nodiscard]] DeskExtent deskExtent(domain::DeskSize size) noexcept;
inline constexpr double kDeskGap = 16.0;    // between two widgets
inline constexpr double kDeskMargin = 32.0; // from the edges of the screen, where they stop by themselves

// The widget in `work`, its monitor's work area: at its place, pushed back inside when it would be cut.
[[nodiscard]] Rect deskRect(const domain::DeskWidget& widget, const Rect& work, double scale) noexcept;

// The place that puts it at `rect`: measured from the corner, side or middle it is nearest to.
struct DeskPlace
{
    domain::DeskAnchor anchor = domain::DeskAnchor::TopLeft;
    std::int32_t x = 0;
    std::int32_t y = 0;

    friend bool operator==(const DeskPlace&, const DeskPlace&) = default;
};
[[nodiscard]] DeskPlace deskPlaceOf(const Rect& rect, const Rect& work, double scale) noexcept;

// A widget being moved stops at the lines the others make: their edges, the space next to them, the screen's
// margins. `rect`, moved by at most a few pixels.
[[nodiscard]] Rect snapped(const Rect& rect, std::span<const Rect> others, const Rect& work,
                           double scale) noexcept;

// Where a new one of that size fits: the first free place from the top right corner down, then to the left;
// the middle of the screen when it is full.
[[nodiscard]] Rect freeDeskRect(domain::DeskSize size, std::span<const Rect> others, const Rect& work,
                                double scale) noexcept;

} // namespace rmw::bar
