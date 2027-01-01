#pragma once

#include "rmw/bar/Geometry.hpp"
#include "rmw/domain/Rice.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The widgets of the lock screen: a column drawn into its picture (ADR-0032), out of the way of what Windows
// draws over it. Pixels of the picture, which is as large as the main monitor.
namespace rmw::bar
{

struct LockCanvas
{
    std::int32_t width = 0;
    std::int32_t height = 0;
    double scale = 1.0;    // the monitor's DPI / 96
    bool windows11 = true; // where Windows draws its clock

    friend bool operator==(const LockCanvas&, const LockCanvas&) = default;
};

// Where Windows draws, with room to spare: on 11 the clock at the top, in the middle; on 10 at the bottom
// left. On both, a strip along the bottom: the state of the network and the battery, the notifications,
// Windows' own widgets.
struct LockReserve
{
    Rect clock;
    Rect strip;
};
[[nodiscard]] LockReserve lockReserve(const LockCanvas& canvas) noexcept;

struct LockLayout
{
    double scale = 1.0;      // pixels to a logical one, for what is drawn in them
    std::vector<Rect> rects; // one for each widget, in order; the last ones may have no room and are not here
};
// A column at that side, in the middle of the height it has; two small ones share a line. As large as they
// can be, up to what is read from a chair.
[[nodiscard]] LockLayout lockPlaces(const LockCanvas& canvas, domain::LockSide side,
                                    std::span<const domain::DeskSize> sizes);

// The same with the ones somebody put where they wanted: there, or as near as Windows' clock, its strip and
// the other cards leave room. The ones with no place of their own are where the column has them. One rect for
// each, in order; empty: no room was left for it.
[[nodiscard]] LockLayout lockLayout(const LockCanvas& canvas, domain::LockSide side,
                                    std::span<const std::string> kinds,
                                    std::span<const domain::LockPlace> places);

// The size a widget of that kind has there: the ones that say little are small.
[[nodiscard]] domain::DeskSize lockSize(std::string_view kind) noexcept;

// Lays a drawn card (premultiplied, 0xAARRGGBB, `width` pixels a row) over a picture of three bytes a pixel
// (blue, green, red) with its corner at `left`, `top`; what falls outside is left out.
void layOver(std::span<std::uint8_t> bgr, std::int32_t pictureWidth, std::int32_t pictureHeight,
             std::span<const std::uint32_t> card, std::int32_t width, std::int32_t left,
             std::int32_t top) noexcept;

} // namespace rmw::bar
