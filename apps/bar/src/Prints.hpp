#pragma once

#include "rmw/domain/Rice.hpp"
#include "rmw/providers/Windows.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <vector>

// Photos as prints left on the desktop: paper with a wider border below, each a little crooked, the last one
// on top. Pixels only: the tests and tools/preview use it as it is.
namespace rmw::barapp
{

// One print: logical pixels, from the corner of its widget.
struct PrintPlace
{
    double x = 0.0; // the middle of the paper
    double y = 0.0;
    double width = 0.0; // of the paper
    double height = 0.0;
    double border = 0.0;  // around the photo; there is more of it below
    double degrees = 0.0; // to the right

    [[nodiscard]] double photoSide() const noexcept { return width - (2.0 * border); } // a square
};

// Where a widget of that size has them, the one at the back first.
[[nodiscard]] std::span<const PrintPlace> printPlaces(domain::DeskSize size) noexcept;

// The same in a widget of `width` x `height`, laid out as one of that size: as large as they go, in the
// middle.
[[nodiscard]] std::vector<PrintPlace> printPlaces(domain::DeskSize size, double width, double height);

// All of them, on nothing. `photos`: for each place, square and as large as it is drawn; an empty one is a
// print with no picture yet, in `empty`'s color.
[[nodiscard]] providers::IconPixels layPrints(int width, int height, double scale,
                                              std::span<const PrintPlace> places,
                                              std::span<const providers::IconPixels> photos,
                                              const domain::Color& empty);

} // namespace rmw::barapp
