#pragma once

#include "rmw/bar/Geometry.hpp"
#include "rmw/domain/Rice.hpp"

#include <cstdint>
#include <span>
#include <string_view>

// Where the desktop's widgets go. Physical pixels, like the bars' (Geometry.hpp).
namespace rmw::bar
{

struct DeskExtent
{
    double width = 0.0; // logical pixels
    double height = 0.0;

    friend bool operator==(const DeskExtent&, const DeskExtent&) = default;
};

// Small is a square; medium two of them side by side, with the space between; large two rows of that.
[[nodiscard]] DeskExtent deskExtent(domain::DeskSize size) noexcept;
// As far as the person stretched it, within what its kind allows; the size's own when nobody did.
[[nodiscard]] DeskExtent deskExtent(const domain::DeskWidget& widget) noexcept;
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

// How small and how large a kind may be stretched. (Never more than its monitor's work area either.)
struct DeskLimits
{
    DeskExtent least;
    DeskExtent most;
    bool square = false;
};
[[nodiscard]] DeskLimits deskLimits(std::string_view kind) noexcept;
// A list of rows, or words: stretched, it shows more of them, as large as they were.
[[nodiscard]] bool deskIsList(std::string_view kind) noexcept;

// How a kind is laid out in that much room: as which of the three sizes, and how many times larger.
struct DeskFit
{
    domain::DeskSize layout = domain::DeskSize::Medium;
    double zoom = 1.0;
};
[[nodiscard]] DeskFit deskFit(std::string_view kind, const DeskExtent& extent) noexcept;
// Which of the three it is nearest to: for what knows only those.
[[nodiscard]] domain::DeskSize nearestDeskSize(const DeskExtent& extent) noexcept;

// The edges in the hand while a widget is stretched: one, or the two of a corner.
enum DeskEdge : std::uint8_t
{
    DeskEdgeLeft = 1,
    DeskEdgeTop = 2,
    DeskEdgeRight = 4,
    DeskEdgeBottom = 8,
};
inline constexpr double kDeskEdgeBand = 8.0; // logical pixels from an edge inward where it can be taken
inline constexpr double kDeskCornerBand = 18.0;
// The ones at that point (`x`, `y`: of the screen, as `rect`); 0: none.
[[nodiscard]] unsigned deskEdgesAt(const Rect& rect, std::int32_t x, std::int32_t y, double scale) noexcept;

// `from` with those edges pulled by `dx`, `dy`: the opposite ones stay where they are. It stops at the lines
// the others make and at the three sizes, and at what `kind` allows.
[[nodiscard]] Rect stretched(const Rect& from, unsigned edges, std::int32_t dx, std::int32_t dy,
                             std::string_view kind, std::span<const Rect> others, const Rect& work,
                             double scale) noexcept;
// Writes that the widget is as large as `rect`: one of the three sizes when it is exactly that.
void setDeskExtent(domain::DeskWidget& widget, const Rect& rect, double scale) noexcept;

// Where a new one of that size fits: the first free place from the top right corner down, then to the left;
// the middle of the screen when it is full.
[[nodiscard]] Rect freeDeskRect(domain::DeskSize size, std::span<const Rect> others, const Rect& work,
                                double scale) noexcept;

} // namespace rmw::bar
